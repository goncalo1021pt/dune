extends SceneTree

# End-to-end tests for the game flow (#45):
#   menu -> Game Setup -> Game -> Results -> menu, both modes, plus Pause.
#   godot --headless --path godot -s res://tests/game_flow_test.gd

var _failures := 0
var _checks := 0
var router: Node

func _initialize() -> void:
	_run()

func _run() -> void:
	await process_frame   # autoloads join the tree after _initialize
	router = root.get_node("Router")
	router.transitions_enabled = false
	# _test returns true at its very end; a script error inside it aborts it
	# early (returning null), which must count as a failure.
	_check(await _test() == true, "game flow tests ran to completion")
	print("game_flow_test: %d checks, %d failed" % [_checks, _failures])
	print("PASS" if _failures == 0 else "FAIL")
	quit(0 if _failures == 0 else 1)

func _test() -> Variant:
	# Menu -> Local Game -> Game Setup.
	router.go("main_menu", {}, false)
	await _wait_for("main_menu")
	current_scene.get_button("local").pressed.emit()
	_check(await _wait_for("game_setup"), "Local Game opens Game Setup")
	var setup = current_scene
	var cfg: Dictionary = setup.get_config()
	_check(cfg.players == 6 and cfg.mode == "play", "setup defaults: 6 players, play (%s)" % [cfg])
	_check(cfg.seed >= 1, "setup picks a seed")

	# Watch an AI game: seed 42, 6 players (the engine's smoke baseline).
	setup.get_node("Panel/Box/Rows/SeedRow/Seed").value = 42
	var mode: OptionButton = setup.get_node("Panel/Box/Rows/Mode")
	mode.select(1)
	mode.item_selected.emit(1)
	_check(setup.get_config() == {"seed": 42, "players": 6, "mode": "watch"}, "setup config reflects the choices")
	setup.get_node("Panel/Box/Footer/Start").pressed.emit()
	_check(await _wait_for("game"), "Start opens the game screen")
	var game = current_scene
	_check(game.config.seed == 42 and game.config.mode == "watch", "game received the setup config")
	_check(await _until(func(): return game.is_game_over(), 600), "AI game reaches game over")
	var res: Dictionary = game.results_params()
	_check(not res.winner.is_empty(), "the game reports a winner (%s)" % res.winner)
	_check(res.spice.size() == 6, "results carry 6 factions' spice")
	_check(res.turns >= 1, "results carry the turn count (%d)" % res.turns)

	# Game over -> Results -> Play again (same setup, new seed).
	game.get_node("Layout/Side/Box/GameOver/Box/Results").pressed.emit()
	_check(await _wait_for("results"), "See results opens the results screen")
	var results = current_scene
	_check(results.get_node("Panel/Box/Winner").text == "%s wins" % res.winner, "results show the winner")
	_check(not results.get_node("Panel/Box/How").text.is_empty(), "results explain the victory type")
	_check(results.get_node("Panel/Box/Spice").get_child_count() == 12, "results list 6 spice rows")
	results.get_node("Panel/Box/Footer/Again").pressed.emit()
	_check(await _wait_for("game"), "Play again starts a new game")
	_check(current_scene.config.mode == "watch" and current_scene.config.players == 6, "Play again keeps the setup")
	_check(await _until(func(): return current_scene.is_game_over(), 600), "the replayed game finishes")
	current_scene.show_results()
	await _wait_for("results")
	current_scene.get_node("Panel/Box/Footer/Menu").pressed.emit()
	_check(await _wait_for("main_menu"), "Results -> Main menu")

	# Interactive game + pause overlay.
	router.go("game", {"seed": 7, "players": 3, "mode": "play"}, false)
	await _wait_for("game")
	game = current_scene
	_check(await _until(func(): return game.decision_panel.visible, 300), "interactive game asks a decision")
	var pause = game.pause
	await _press_action("ui_cancel")
	_check(pause.is_open() and paused, "Esc opens the pause menu and pauses the game")
	await _press_action("ui_cancel")
	_check(not pause.is_open() and not paused, "Esc again resumes")
	game.get_node("Layout/Side/Box/Header/Menu").pressed.emit()
	_check(pause.is_open(), "the Menu button opens the pause menu")
	pause.get_node("Center/Panel/Box/Settings").pressed.emit()
	await _frames(2)
	_check(pause.is_settings_open(), "Settings opens over the pause menu")
	await _press_action("ui_cancel")
	await _frames(2)
	_check(not pause.is_settings_open() and pause.is_open(), "Esc closes Settings back to the pause menu")
	pause.get_node("Center/Panel/Box/Quit").pressed.emit()
	_check(await _wait_for("main_menu"), "Quit to menu leaves the game")
	_check(not paused, "the tree is unpaused after quitting")
	await _frames(2)
	_check(not is_instance_valid(game), "the game screen was freed (session destroyed with it)")

	# A full interactive game, answered by always taking the first option.
	router.go("game", {"seed": 42, "players": 6, "mode": "play"}, false)
	await _wait_for("game")
	game = current_scene
	var done := await _until(func():
		if game.is_game_over():
			return true
		if game.decision_panel.visible:
			_answer_first(game.decision_panel)
		return false, 20000)
	_check(done, "a full interactive game reaches game over (%d decisions)" % game.decisions_made)
	_check(game.decisions_made > 100, "it took real decisions (%d)" % game.decisions_made)
	game.show_results()
	_check(await _wait_for("results"), "and shows its results")
	await _press_action("ui_cancel")
	_check(await _wait_for("main_menu"), "Esc on results goes to the main menu")
	return true

func _answer_first(panel: Control) -> void:
	var buttons: Array = []
	_find_buttons(panel, buttons)
	for b in buttons:
		if b.is_visible_in_tree() and not b.disabled:
			b.pressed.emit()
			return

func _find_buttons(n: Node, out: Array) -> void:
	for c in n.get_children():
		if c is Button:
			out.append(c)
		_find_buttons(c, out)

func _check(cond: bool, what: String) -> void:
	_checks += 1
	if not cond:
		_failures += 1
		printerr("  FAIL: ", what, " (screen: ", router.current_id, ")")

func _wait_for(id: String, max_frames := 60) -> bool:
	return await _until(func(): return router.current_id == id and current_scene != null and current_scene.is_node_ready(), max_frames)

func _until(cond: Callable, max_frames: int) -> bool:
	for i in max_frames:
		if cond.call():
			return true
		await process_frame
	return cond.call()

func _frames(n: int) -> void:
	for i in n:
		await process_frame

func _press_action(action: String) -> void:
	var ev := InputEventAction.new()
	ev.action = action
	ev.pressed = true
	root.push_input(ev)
	await process_frame
