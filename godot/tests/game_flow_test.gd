extends SceneTree

const GameRules := preload("res://scripts/game/game_rules.gd")

# End-to-end tests for the game flow (#45):
#   menu -> Game Setup -> Game -> Results -> menu, both modes, plus Pause.
#   godot --headless --path godot -s res://tests/game_flow_test.gd

var _failures := 0
var _checks := 0
var router: Node
var settings: Node
const TEST_CFG := "user://test_game_flow.cfg"

func _initialize() -> void:
	_run()

func _run() -> void:
	await process_frame   # autoloads join the tree after _initialize
	router = root.get_node("Router")
	router.transitions_enabled = false
	# Game Setup remembers the rules: keep that off the player's settings.
	settings = root.get_node("Settings")
	DirAccess.remove_absolute(ProjectSettings.globalize_path(TEST_CFG))
	settings.load_from(TEST_CFG)
	# _test returns true at its very end; a script error inside it aborts it
	# early (returning null), which must count as a failure.
	_check(await _test() == true, "game flow tests ran to completion")
	settings.load_from(settings.DEFAULT_PATH)
	DirAccess.remove_absolute(ProjectSettings.globalize_path(TEST_CFG))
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
	_check(cfg.players == 6 and cfg.factions.size() == 6 and cfg.mode == "play", "setup defaults: 6 factions, Play (%s)" % [cfg])
	# Random by default, drawn from the seed: the same seed gives the same faction.
	_check(cfg.faction >= 0 and cfg.faction < 6 and setup.get_config().faction == cfg.faction,
		"your faction is drawn from the seed")
	_check(cfg.seed >= 1, "setup picks a seed")

	# Watch an AI game: seed 42, 6 players (the engine's smoke baseline).
	setup.get_node("Panel/Box/Columns/Rows/SeedRow/Seed").value = 42
	var mode: OptionButton = setup.get_node("Panel/Box/Columns/Rows/Mode")
	# Any factions can play; yours is one of them (or Random).
	var faction_opt: OptionButton = setup.get_node("Panel/Box/Columns/Rows/Faction")
	setup.set_factions(["Fremen", "Spacing Guild", "Bene Gesserit"])
	_check(faction_opt.item_count == 4, "3 factions offer Random + 3 (%d)" % faction_opt.item_count)
	_check(setup.get_config().factions == ["Fremen", "Spacing Guild", "Bene Gesserit"]
		and setup.get_config().players == 3, "the ticked factions are the game's")
	setup.set_factions(["Fremen"])
	_check(setup.get_config().players >= 2, "at least two factions stay in")
	setup.set_factions(["Atreides", "Harkonnen", "Fremen", "Emperor", "Spacing Guild", "Bene Gesserit"])
	faction_opt.select(5)          # Spacing Guild (after Random)
	faction_opt.item_selected.emit(5)
	_check(setup.get_config().faction == 4, "the chosen faction's seat is in the config")
	mode.select(2)                 # watch
	mode.item_selected.emit(2)
	_check(not faction_opt.visible, "the faction picker hides outside Play mode")
	var chosen: Dictionary = setup.get_config()
	var rules: Dictionary = chosen.rules
	chosen.erase("rules")
	_check(chosen == {"seed": 42, "players": 6, "mode": "watch", "faction": 4,
		"factions": ["Atreides", "Harkonnen", "Fremen", "Emperor", "Spacing Guild", "Bene Gesserit"]},
		"setup config reflects the choices")
	_check(rules == GameRules.preset_values("basic"), "the rules start as the Basic game")
	# Advanced sets every implemented advanced rule; one change makes it Custom.
	var preset: OptionButton = setup.get_node("Panel/Box/Columns/Rules/Header/Preset")
	preset.select(1)
	preset.item_selected.emit(1)
	_check(setup.get_config().rules == GameRules.preset_values("advanced"), "Advanced picks the Advanced rules")
	_check(settings.get_value("game", "rules_preset") == "advanced", "the choice is remembered")
	setup._on_rule_changed("increased_spice_flow", false)
	_check(preset.selected == 2 and not setup.get_config().rules.increased_spice_flow, "changing a rule makes it Custom")
	var soon_disabled := true
	for key in setup._rule_controls:
		for r in GameRules.rules():
			if str(r.key) == key and not bool(r.implemented):
				soon_disabled = soon_disabled and setup._rule_controls[key].disabled
	_check(soon_disabled, "rules that aren't implemented yet can't be switched on")
	setup.get_node("Panel/Box/Footer/Start").pressed.emit()
	_check(await _wait_for("game"), "Start opens the game screen")
	var game = current_scene
	_check(game.config.seed == 42 and game.config.mode == "watch", "game received the setup config")
	_check(game.config.rules.fremen_storm_deck and not game.config.rules.increased_spice_flow,
		"game received the custom rules")
	_check(await _until(func(): return str(game._snapshot.get("rules_preset", "")) == "custom", 600),
		"the engine plays the custom rules")
	_check(await _until(func(): return game.is_game_over(), 600), "AI game reaches game over")
	var res: Dictionary = game.results_params()
	_check(not res.winner.is_empty(), "the game reports a winner (%s)" % res.winner)
	_check(res.spice.size() == 6, "results carry 6 factions' spice")
	_check(res.turns >= 1, "results carry the turn count (%d)" % res.turns)

	# Game over -> Results -> Play again (same setup, new seed).
	game.get_node("Layout/Side/Box/GameOver/Box/Results").pressed.emit()
	_check(await _wait_for("results"), "See results opens the results screen")
	var results = current_scene
	var expected_head: String = load("res://scenes/game/results.gd").headline(res.winners, "")
	_check(res.winners.has(res.winner), "the winner is among the winners (%s)" % [res.winners])
	_check(results.get_node("Panel/Box/Winner").text == expected_head,
		"results show the winners (%s)" % results.get_node("Panel/Box/Winner").text)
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
	router.go("game", {"seed": 7, "players": 3, "mode": "hotseat"}, false)
	await _wait_for("game")
	game = current_scene
	_check(await _until(func(): return game.asking() != null, 300), "interactive game asks a decision")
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

	# A full game as one faction against the AI (#53), always taking the
	# first option: every question must be addressed to your seat.
	var you := 2   # Fremen
	router.go("game", {"seed": 42, "players": 6, "mode": "play", "faction": you}, false)
	await _wait_for("game")
	game = current_scene
	var not_yours := [0]
	var done := await _until(func():
		if game.is_game_over():
			return true
		# Questions may be on the side panel, the battle screen (#56) or the
		# traitor choice; a battle result only needs Continue.
		var asked = game.asking()
		if asked != null:
			var result_only: bool = asked == game.battle_view and game.battle_view.awaiting_continue()
			if not result_only and int(game.last_request.get("actor_index", -1)) != you:
				not_yours[0] += 1
			game.answer_default()
		return false, 20000)
	_check(done, "a you-vs-AI game reaches game over (%d decisions)" % game.decisions_made)
	_check(game.decisions_made > 0, "you were asked decisions (%d)" % game.decisions_made)
	_check(not_yours[0] == 0, "every decision was yours (%d were not)" % not_yours[0])
	# The log shows everyone's actions (#85), not just yours.
	var log_text: String = game._log.get_parsed_text()
	_check(log_text.contains(" bids ") and log_text.contains(" passes"), "the log shows every bid and pass")
	# Board highlights (#72): what happened is shown on the board, and log
	# lines about a place link to it.
	_check(game.highlights.shown_count > 0, "the board highlighted what happened (%d)" % game.highlights.shown_count)
	_check("".join(game._log_lines).contains("[url="), "log lines about a territory are links")
	_check(log_text.contains("— Turn 2 —"), "turns are marked in the log")
	_check(not log_text.contains("Fremen Fremen"), "faction names aren't doubled")
	var Game := load("res://scenes/game/game.gd")
	_check(Game._format_event({"type": "BID_PLACED", "turn": 3.0, "phase": "BIDDING", "player_faction": "Emperor",
		"message": "Emperor bids 4"}) == "[color=#8f8778]T3 Bidding[/color]  [color=#d9a75b]Emperor[/color] bids 4",
		"a log line: turn, phase, highlighted faction")
	_check(Game._format_event({"type": "TREACHERY_CARD_PLAYED", "details": {"window": "BattlePlan"}}) == "",
		"battle cards aren't repeated after the plans line")
	# Secrets (#87): only the players in known_by read the private line.
	var won := {"type": "CARD_WON", "turn": 1.0, "phase": "BIDDING", "player_faction": "Harkonnen",
		"message": "Harkonnen wins card 2 for 5 spice", "private_message": "Harkonnen wins Lasgun for 5 spice",
		"known_by": [0.0, 1.0]}
	_check(Game._format_event(won, 2).contains("card 2") and not Game._format_event(won, 2).contains("Lasgun"),
		"Fremen see only that a card was won")
	_check(Game._format_event(won, 0).contains("Lasgun"), "Atreides (prescience) see which card")
	_check(Game._format_event(won, 1).contains("Lasgun"), "the winner sees which card")
	_check(not Game._format_event(won, Game.SEES_PUBLIC).contains("Lasgun"), "hot-seat shows only the public line")
	_check(Game._format_event(won, Game.SEES_ALL).contains("Lasgun"), "watching the AI shows everything")
	var vision := {"type": "FACTION_ABILITY_USED", "turn": 1.0, "phase": "STORM", "player_faction": "Fremen",
		"message": "", "private_message": "Fremen foresee the storm moving 5 sectors next turn", "known_by": [2.0]}
	_check(Game._format_event(vision, 0) == "", "a private vision is hidden from everyone else")
	_check(Game._format_event(vision, 2).contains("foresee"), "and shown to the Fremen")
	# In this real game you are Fremen: you read your own secrets, never Atreides' visions.
	_check(log_text.contains("Fremen receive "), "you see your starting card")
	# (Atreides' battle prescience is shared with their ally, #107, so only the
	# visions they keep to themselves are checked.)
	_check(not log_text.contains("Atreides foresee:") and not log_text.contains("Atreides foresee the next spice"),
		"you never see another faction's prescience")
	var seats: Array = game._snapshot.get("players", []).map(func(p): return bool(p.get("human", false)))
	_check(seats == [false, false, true, false, false, false], "the snapshot marks only your seat human (%s)" % [seats])
	var rp: Dictionary = game.results_params()
	_check(rp.you == "Fremen" and rp.faction == you, "results know who you are")
	game.show_results()
	_check(await _wait_for("results"), "and shows its results")
	var head: String = current_scene.get_node("Panel/Box/Winner").text
	_check(head.begins_with("You won") if rp.winners.has("Fremen") else (head.ends_with("win") or head.ends_with("wins") or head == "No winner"),
		"results headline speaks to you (%s)" % head)
	# Alliances (#73): allies win together.
	var R := load("res://scenes/game/results.gd")
	_check(R.headline(["Fremen", "Atreides"], "Fremen") == "You won with Atreides", "you win with your ally")
	_check(R.headline(["Harkonnen", "Spacing Guild"], "Fremen") == "Harkonnen and Spacing Guild win", "allies win together")
	_check(R.headline(["Emperor"], "") == "Emperor wins" and R.headline([], "Fremen") == "No winner", "single winner, no winner")
	_check(R.victory_type("Atreides and Fremen hold 4 strongholds and win together!", "Atreides").begins_with("Alliance victory"),
		"an alliance victory is named")
	_check(R.victory_type("SPECIAL VICTORY! Fremen wins because their plans to alter Dune succeeded: they hold the sietches and no invader holds Tuek's Sietch!", "Fremen").begins_with("Fremen special victory"),
		"the Fremen special victory is named")
	_check(current_scene.get_node("Panel/Box/Facts").text.contains("you played Fremen"), "results say which faction you played")
	await _press_action("ui_cancel")
	_check(await _wait_for("main_menu"), "Esc on results goes to the main menu")
	return true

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
