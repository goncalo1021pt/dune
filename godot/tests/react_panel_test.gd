extends SceneTree

# The React button and its countdown (scenes/game/react_panel.gd, #157), and
# real games: in hot-seat the table is asked and nothing shows who holds a card.
#   godot --headless --path godot -s res://tests/react_panel_test.gd

var _failures := 0
var _checks := 0
var settings: Node

func _initialize() -> void:
	_run()

func _check(ok: bool, what: String) -> void:
	_checks += 1
	if not ok:
		_failures += 1
		print("  FAIL: ", what)

func _run() -> void:
	await process_frame
	settings = root.get_node("Settings")
	_check(await _test_panel() == true, "panel tests ran to completion")
	_check(await _test_games() == true, "game tests ran to completion")
	print("react_panel_test: %d checks, %d failed" % [_checks, _failures])
	print("PASS" if _failures == 0 else "FAIL")
	quit(0 if _failures == 0 else 1)

func _hold(how := "1") -> Dictionary:
	return {"topic": "react.karama_block", "kind": "yn", "actor_index": 0, "prompt": "Atreides, play Karama as Karama to block X?",
		"context": {"react": how, "card": "Karama", "action": "Bene Gesserit will use the Voice"}}

func _table() -> Dictionary:
	return {"topic": "react.window", "kind": "select", "actor_index": -1, "allow_none": true, "options": ["Harkonnen", "Emperor"],
		"context": {"react": "table", "action": "Atreides will use prescience"}}

func _test_panel() -> Variant:
	var panel = load("res://scenes/game/react_panel.gd").new()
	root.add_child(panel)
	await process_frame
	panel.faction_names = ["Atreides", "Harkonnen", "Emperor"]
	var got: Array = []
	panel.submitted.connect(func(v): got.append(v))
	settings.set_value("game", "reaction_time", 6, false)
	_check(panel.handles(_hold()) and not panel.handles({"topic": "battle.voice", "context": {}}), "it takes reactions only")

	# Time runs out: nothing is played.
	panel.show_decision(_hold())
	_check(panel.is_counting() and is_equal_approx(panel.seconds_left(), 6.0), "the countdown starts")
	_check(_metas(panel, "card") == ["Karama"] and _texts(panel).has("Bene Gesserit will use the Voice"), "the card, and what it could stop")
	panel.time_scale = 100000.0
	await _until(func(): return not got.is_empty())
	_check(got == ["n"] and not panel.visible, "when it runs out the game goes on (%s)" % [got])
	panel.time_scale = 1.0

	# React stops the clock; then play it or keep it.
	got.clear()
	panel.show_decision(_hold())
	panel.react()
	panel.time_scale = 100000.0
	for i in 5:
		await process_frame
	_check(got.is_empty() and not panel.is_counting(), "React stops the clock")
	_press(panel, "Play Karama")
	_check(got == ["y"], "then the card is played")
	panel.show_decision(_hold("asked"))
	_check(not panel.is_counting() and _button(panel, "Keep it") != null, "who already reacted has no countdown")
	_press(panel, "Keep it")
	_check(got == ["y", "n"], "and may still keep it")

	# The clock stands still while the game is held, paused or a card is read.
	got.clear()
	var held := [true]
	panel.held = func(): return held[0]
	panel.show_decision(_hold())
	for i in 5:
		await process_frame
	_check(got.is_empty(), "Pause holds the countdown")
	held[0] = false
	root.get_node("Inspector").show_card("Karama")
	for i in 5:
		await process_frame
	_check(got.is_empty(), "so does reading a card")
	root.get_node("Inspector").close()
	await _until(func(): return not got.is_empty())
	_check(got == ["n"], "then it goes on")

	# No limit, and the keys.
	got.clear()
	settings.set_value("game", "reaction_time", 0, false)
	panel.show_decision(_hold())
	_check(not panel.is_counting() and _button(panel, "React") != null, "without a limit there is no countdown")
	_key(panel, KEY_R)
	_check(_button(panel, "Play Karama") != null, "R reacts")
	panel.let_it_happen()
	panel.show_decision(_hold())
	_key(panel, KEY_SPACE)
	_check(got == ["n", "n"], "Space lets it happen")
	settings.set_value("game", "reaction_time", 6, false)

	# A table: everyone sees the same, then who reacts.
	got.clear()
	panel.time_scale = 1.0
	panel.show_decision(_table())
	_check(_metas(panel, "card").is_empty() and not _texts(panel).any(func(t): return t.contains("Karama")), "nothing says who could react")
	panel.react()
	_press(panel, "Emperor")
	_check(got == ["Emperor"], "whoever reacts is named")
	panel.show_decision(_table())
	panel.react()
	_press(panel, "Nobody")
	_check(got == ["Emperor", ""], "or nobody after all")
	panel.queue_free()
	return true

func _test_games() -> Variant:
	var router = root.get_node("Router")
	router.transitions_enabled = false
	for mode in ["hotseat", "play"]:
		var seen := {"table": 0, "card": 0, "side": 0}
		for seed in [42]:   # the Harkonnen start with Weather Control
			router.go("game", {"seed": seed, "players": 6, "mode": mode, "faction": 1, "rules": {"advanced_karama": true}}, false)
			await _until(func(): return current_scene != null and current_scene.has_method("asking") and current_scene.config.seed == seed and current_scene.config.mode == mode)
			var game = current_scene
			var done := await _until(func():
				if game.is_game_over():
					return true
				if game.asking() == null:
					return false
				var how := str(game.last_request.get("context", {}).get("react", ""))
				if how == "table":
					seen.table += 1
					if game.asking() != game.react or game.faction_panel.visible:
						seen.side += 1
				elif not how.is_empty():
					seen.card += 1
				if not how.is_empty() and game.asking() == game.react and seen.table % 7 == 3:
					game.react.react()
					var names: Array = game.last_request.get("options", [])
					if how == "table":
						game.react._answer(str(names[0]))
						return false
				game.answer_default()
				return false)
			_check(done, "%s: the game reaches game over" % mode)
			if mode == "play" and seen.card > 0:
				break
		if mode == "hotseat":
			_check(seen.table > 5 and seen.side == 0, "hot-seat asks the table, with nobody's hand on screen (%s)" % seen)
		else:
			_check(seen.table == 0 and seen.card > 0, "playing the AI, you are asked when you hold a card (%s)" % seen)
	return true

func _key(panel, code: Key) -> void:
	var ev := InputEventKey.new()
	ev.keycode = code
	ev.pressed = true
	panel._input(ev)

func _button(n: Node, text: String) -> Button:
	for b in n.find_children("*", "Button", true, false):
		if b.text.begins_with(text):
			return b
	return null

func _press(n: Node, text: String) -> void:
	var b := _button(n, text)
	_check(b != null, "a %s button" % text)
	if b != null:
		b.pressed.emit()

func _texts(n: Node) -> Array:
	return n.find_children("*", "Label", true, false).map(func(l): return l.text)

func _metas(n: Node, key: String) -> Array:
	return n.find_children("*", "", true, false).filter(func(c): return c.has_meta(key)).map(func(c): return c.get_meta(key))

func _until(cond: Callable, max_frames := 20000) -> bool:
	for i in max_frames:
		if cond.call():
			return true
		await process_frame
	return cond.call()
