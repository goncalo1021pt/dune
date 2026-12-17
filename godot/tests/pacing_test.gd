extends SceneTree

# The paced game (#152): one action at a time, the same game as the instant
# one, and the clock's controls.
#   godot --headless --path godot -s res://tests/pacing_test.gd

const TEST_CFG := "user://test_pacing.cfg"
var _failures := 0
var _checks := 0
var router: Node
var settings: Node
var Pacing

func _initialize() -> void:
	_run()

func _run() -> void:
	await process_frame   # autoloads join the tree after _initialize
	router = root.get_node("Router")
	router.transitions_enabled = false
	settings = root.get_node("Settings")
	Pacing = load("res://scripts/game/pacing.gd")
	DirAccess.remove_absolute(ProjectSettings.globalize_path(TEST_CFG))
	settings.load_from(TEST_CFG)
	_check(await _test() == true, "pacing tests ran to completion")
	settings.load_from(settings.DEFAULT_PATH)
	DirAccess.remove_absolute(ProjectSettings.globalize_path(TEST_CFG))
	print("pacing_test: %d checks, %d failed" % [_checks, _failures])
	print("PASS" if _failures == 0 else "FAIL")
	quit(0 if _failures == 0 else 1)

func _test() -> Variant:
	_check(Pacing.seconds({"type": "UNITS_SHIPPED", "player_faction": "Fremen"}, "Fremen")
		< Pacing.seconds({"type": "UNITS_SHIPPED", "player_faction": "Emperor"}, "Fremen"), "your own actions take less time")
	_check(is_inf(Pacing.speed("instant")) and Pacing.speed("slow") < Pacing.speed("fast"), "speeds are in order")

	# The same game, instant and paced, ends the same and logs the same.
	for mode in ["play", "watch"]:
		var instant = await _play(mode, false)
		var paced = await _play(mode, true)
		_check(instant.log == paced.log, "%s: the paced log is the instant one (%d and %d lines)" % [mode, paced.log.size(), instant.log.size()])
		_check(instant.end == paced.end and not paced.end.is_empty(), "%s: with the same end (%s)" % [mode, paced.end.get("message", "")])
		_check(paced.together <= 1, "%s: never more than one action at a time (%d)" % [mode, paced.together])
		for title in ["Turn 1", "Storm", "Spice Blow", "CHOAM Charity", "Bidding", "Revival", "Shipment and Movement",
				"Battle", "Spice Collection", "Mentat Pause"]:
			_check(paced.banners.has(title), "%s: a banner announces %s" % [mode, title])
		_check(paced.bids > 0, "%s: the auction is on screen as others bid" % mode)
		for what in ["setup", "storm", "spice", "charity", "revival", "ship", "collection", "strongholds"]:
			_check(paced.stages.has(what), "%s: the table shows the %s" % [mode, what])
		_check(paced.spectated > 0, "%s: battles between AI players are on the battle screen" % mode)
		_check(paced.early == 0, "%s: a storm or Spice card is turned up before its effect (%d)" % [mode, paced.early])
		var unasked := paced.stages.get("next_card", 0) as int
		_check(unasked == 0 if mode == "play" else true, "the Harkonnen never see the Fremen's storm card")

	await _test_clock()
	return true

# Plays seed 42 answering the first choice, watching what is on screen.
func _play(mode: String, paced: bool) -> Dictionary:
	router.go("game", {"seed": 42, "players": 6, "mode": mode, "faction": 1, "paced": paced}, false)
	await _until(func(): return router.current_id == "game" and current_scene != null and current_scene.is_node_ready())
	var g = current_scene
	g.pace.time_scale = 1000.0
	var out := {"together": 0, "banners": {}, "bids": 0, "stages": {}, "early": 0, "spectated": 0}
	var turned := 0
	var lines := 0
	var deadline := Time.get_ticks_msec() + 120000
	while not g.is_game_over() and Time.get_ticks_msec() < deadline:
		if paced:
			out.together = maxi(out.together, g._log_lines.size() - lines)
			out.banners[g.moment.banner_text()] = true
			if g.bidding_view.visible and not g.bidding_view.is_asking() and not g.bidding_view.history.is_empty():
				out.bids += 1
			if g.battle_view.is_open() and g.battle_view.spectating:
				out.spectated += 1
			if g.stage.visible:
				out.stages[g.stage.kind] = true
				if g.stage.storm.has("next"):
					out.stages["next_card"] = 1
				# A Spice card just turned up: its line isn't in the log yet.
				if g.stage.kind == "spice" and g.stage.spice.size() != turned:
					turned = g.stage.spice.size()
					if g.moment.caption_text() == "" and turned > 0 and str(g._log_lines.back()).contains(g.stage.spice.back().text):
						out.early += 1
			else:
				turned = 0
		lines = g._log_lines.size()
		if g.asking() != null:
			g.answer_default()
			lines = g._log_lines.size()
		await process_frame
	_check(g.is_game_over(), "%s game (paced: %s) ends" % [mode, paced])
	out["log"] = g._log_lines.duplicate()
	out["end"] = g._game_end.duplicate()
	router.go("main_menu", {}, false)
	await _until(func(): return router.current_id == "main_menu")
	return out

func _test_clock() -> void:
	router.go("game", {"seed": 42, "players": 6, "mode": "watch", "paced": true}, false)
	await _until(func(): return router.current_id == "game" and current_scene != null and current_scene.is_node_ready())
	var g = current_scene
	await _until(func(): return g._log_lines.size() > 0)
	# Held: nothing happens; Next shows one action and holds again.
	g.pace.toggle_hold()
	g.pace.time_scale = 1000.0
	var n: int = g._log_lines.size()
	await _frames(20)
	_check(g._log_lines.size() == n, "Pause holds the game")
	g.pace.next()
	await _frames(20)
	_check(g._log_lines.size() == n + 1, "Next shows one more action and holds (%d, was %d)" % [g._log_lines.size(), n])
	# The clock stands still while the pause menu or a card is open.
	g.pause.open()
	g.pace.toggle_hold()
	await _frames(20)
	_check(g._log_lines.size() == n + 1, "the pause menu stops the clock")
	g.pause.resume()
	var inspector: Node = root.get_node("Inspector")
	inspector.show_card("Karama")
	n = g._log_lines.size()
	await _frames(20)
	_check(g._log_lines.size() <= n + 1, "so does reading a card")
	inspector.close()
	await _until(func(): return g._log_lines.size() > n + 3)
	_check(g._log_lines.size() > n + 3, "then the game goes on")
	# Skip ahead runs to the end when watching.
	g.pace.time_scale = 0.001
	await _frames(3)
	g.pace.skip_ahead()
	_check(await _until(func(): return g.is_game_over()), "Skip to the end ends a watched game")
	# In Play mode it stops at your next decision.
	router.go("game", {"seed": 42, "players": 6, "mode": "play", "faction": 1, "paced": true}, false)
	await _until(func(): return current_scene != g and current_scene != null and current_scene.is_node_ready())
	g = current_scene
	g.pace.time_scale = 0.001
	await _frames(3)
	_check(g.asking() == null, "the game starts by showing the setup")
	g.pace.skip_ahead()
	_check(await _until(func(): return g.asking() != null), "Skip ahead stops at your decision")
	_check(not g.pace.running_ahead(), "and goes back to normal speed")
	# The Instant setting never stops in between.
	settings.set_value("game", "speed", "instant")
	for i in 5:
		g.answer_default()
		_check(await _until(func(): return g.asking() != null or g.is_game_over()), "Instant goes straight to the next decision")
	settings.set_value("game", "speed", "normal")
	router.go("main_menu", {}, false)
	await _until(func(): return router.current_id == "main_menu")

func _until(cond: Callable, ms := 20000) -> bool:
	var deadline := Time.get_ticks_msec() + ms
	while Time.get_ticks_msec() < deadline:
		if cond.call():
			return true
		await process_frame
	return cond.call()

func _frames(n: int) -> void:
	for i in n:
		await process_frame

func _check(cond: bool, what: String) -> void:
	_checks += 1
	if not cond:
		_failures += 1
		printerr("  FAIL: ", what)
