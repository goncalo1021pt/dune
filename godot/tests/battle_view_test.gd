extends SceneTree

# Battle screen (#56): battle questions get dedicated controls, the
# opponent's plan stays hidden until revealed, hot-seat sides don't see each
# other's choices, and the result waits for Continue. Ends with a real
# you-vs-AI game in which your battles are fought on the battle screen.
#   godot --headless --path godot -s res://tests/battle_view_test.gd

const BattleView := preload("res://scenes/game/battle_view.gd")

const FACTIONS := ["Atreides", "Harkonnen", "Fremen", "Emperor", "Spacing Guild", "Bene Gesserit"]

var _failures := 0
var _checks := 0
var router: Node

func _initialize() -> void:
	_run()

func _run() -> void:
	await process_frame   # autoloads join the tree after _initialize
	router = root.get_node("Router")
	router.transitions_enabled = false
	_check(await _test() == true, "battle view tests ran to completion")
	print("battle_view_test: %d checks, %d failed" % [_checks, _failures])
	print("PASS" if _failures == 0 else "FAIL")
	quit(0 if _failures == 0 else 1)

func _started(att := "Atreides", def := "Harkonnen") -> Dictionary:
	return {"type": "BATTLE_STARTED", "territory": "Arrakeen",
		"details": {"attacker": att, "defender": def, "attacker_forces": "10", "defender_forces": "6"}}

func _test() -> Variant:
	_check(BattleView.parse_leader_option("Duncan Idaho (power:2)") == {"name": "Duncan Idaho", "power": 2},
		"leader options parse into name and power")
	_check(BattleView.parse_leader_option("Cheap Hero (power:0)").name == "Cheap Hero", "Cheap Hero parses")

	var view = BattleView.new()
	view.size = Vector2(1100, 800)
	root.add_child(view)
	view.faction_names = FACTIONS
	view.you = "Atreides"
	view.start(_started(), "Atreides")
	await process_frame
	_check(view.is_open(), "a battle opens the view")
	_check(_texts(view).has("Battle for Arrakeen"), "the title names the territory")
	_check(_texts(view).has("?"), "the opponent's plan is hidden")

	# Leader: one button per option, answering with the option string.
	var got := [""]
	view.submitted.connect(func(v): got[0] = v)
	_check(view.handles({"topic": "battle.leader"}), "the view handles battle.leader")
	_check(not view.handles({"topic": "battle.casualties"}), "casualties stay in the side panel")
	_check(not view.handles({"topic": ""}), "untagged questions stay in the side panel")
	view.show_decision({"topic": "battle.leader", "kind": "select", "actor_index": 0,
		"options": ["Duncan Idaho (power:2)", "Lady Jessica (power:5)"]})
	var opts := _options(view)
	_check(opts == ["Duncan Idaho (power:2)", "Lady Jessica (power:5)"], "a leader button per option (%s)" % [opts])
	_press_option(view, "Lady Jessica (power:5)")
	_check(got[0] == "Lady Jessica (power:5)", "picking a leader submits its option")
	_check(_leaders(view).has("Lady Jessica"), "your chosen leader fills your slot")

	# Weapon with "No weapon".
	view.show_decision({"topic": "battle.weapon", "kind": "select", "actor_index": 0, "allow_none": true,
		"options": ["Crysknife", "Lasgun"]})
	_check(_options(view) == ["Crysknife", "Lasgun", ""], "card buttons plus No weapon (%s)" % [_options(view)])
	_press_option(view, "")
	_check(got[0] == "", "No weapon submits an empty value")

	# Dial: the wheel and Confirm.
	view.show_decision({"topic": "battle.dial", "kind": "int", "actor_index": 0, "int_min": 0, "int_max": 10})
	var wheel = _find(view, func(n): return n.name == "Wheel")
	_check(wheel != null and wheel.max_value == 10, "the dial shows a wheel up to the maximum")
	wheel.set_value(7)
	_check(wheel.value_at(wheel.size / 2.0 + Vector2(0, -50)) == 0, "the top of the wheel is 0")
	_check(wheel.value_at(wheel.size / 2.0 + Vector2(0, 50)) == 5, "the bottom of an 11-slice wheel is 5")
	_check(view.primary.text == "Confirm", "Confirm is the main action")
	view.press_primary()
	_check(got[0] == "7", "Confirm submits the dialled value (%s)" % got[0])

	# Reveal and result.
	view.handle_event({"type": "BATTLE_PLANS_REVEALED", "details": {
		"attacker": "Atreides", "defender": "Harkonnen",
		"attacker_leader": "Lady Jessica", "attacker_leader_power": "5", "attacker_weapon": "", "attacker_defense": "Shield", "attacker_dial": "7",
		"defender_leader": "Feyd-Rautha", "defender_leader_power": "6", "defender_weapon": "Crysknife", "defender_defense": "", "defender_dial": "3"}})
	_check(_leaders(view).has("Feyd-Rautha"), "the reveal shows the opponent's leader")
	_check(_cards(view).has("Crysknife"), "and the opponent's weapon")
	_check(not view.awaiting_continue(), "no Continue before the result")
	view.handle_event({"type": "BATTLE_RESOLVED", "message": "Atreides defeats Harkonnen in Arrakeen", "details": {
		"outcome": "normal", "winner": "Atreides", "loser": "Harkonnen", "attacker_value": "12", "defender_value": "9",
		"attacker_leader_killed": "0", "defender_leader_killed": "0"}})
	_check(view.headline() == "Victory!", "you won: Victory! (%s)" % view.headline())
	_check(view.awaiting_continue(), "the result waits for Continue")
	_check(_texts(view).any(func(t): return t.contains("12") and t.contains("9")), "the result shows both battle values")
	# A Harkonnen capture afterwards must not overwrite the result.
	view.handle_event({"type": "BATTLE_RESOLVED", "message": "[Harkonnen] Captures leader X", "details": {}})
	_check(view.headline() == "Victory!", "later battle-phase events don't replace the result")
	var finished := [false]
	var waiter := func():
		await view.finish()
		finished[0] = true
	waiter.call()
	await process_frame
	_check(not finished[0], "finish() waits while the result is shown")
	_check(view.primary.text == "Continue", "Continue is the main action")
	view.press_primary()
	await process_frame
	_check(finished[0] and not view.is_open(), "Continue closes the view")

	# Hot-seat: each side sees only its own choices.
	view.you = ""
	view.start(_started(), "Harkonnen")
	view.show_decision({"topic": "battle.leader", "kind": "select", "actor_index": 1,
		"options": ["Feyd-Rautha (power:6)"]})
	_press_option(view, "Feyd-Rautha (power:6)")
	view.show_decision({"topic": "battle.leader", "kind": "select", "actor_index": 0,
		"options": ["Duncan Idaho (power:2)"]})
	_check(view.viewer == "Atreides", "the asked faction's side is on the left")
	_check(not _leaders(view).has("Feyd-Rautha"), "Atreides doesn't see Harkonnen's leader before the reveal")
	view.handle_event({"type": "TRAITOR_REVEALED", "message": "Feyd-Rautha was a traitor working for Atreides!"})
	view.handle_event({"type": "BATTLE_RESOLVED", "details": {"outcome": "traitor", "winner": "Atreides",
		"loser": "Harkonnen", "traitor": "Feyd-Rautha", "reward": "6"}})
	view._req = {}
	view._render()
	_check(view.headline() == "Atreides wins", "hot-seat headline names the winner")
	_check(_texts(view).has("Feyd-Rautha was a traitor working for Atreides!"), "the traitor reveal is shown")
	view.queue_free()

	# A real game: you play Atreides against the AI, on the first seed of
	# these where the naive answers lead you into a battle; every battle
	# question reaches the battle screen and every battle result is
	# acknowledged.
	var stats := {"battle_questions": 0, "results": 0, "side_battle": 0}
	var done := false
	for seed in [42, 44, 41, 40, 43]:
		router.go("game", {"seed": seed, "players": 6, "mode": "play", "faction": 0}, false)
		await _until(func(): return current_scene != null and current_scene.has_method("results_params"), 60)
		var game = current_scene
		done = await _until(func():
			if game.is_game_over():
				return true
			var bv = game.battle_view
			if bv.is_open() and bv.primary != null:
				if bv.awaiting_continue():
					stats.results += 1
				else:
					stats.battle_questions += 1
				bv.press_primary()
			elif game.asking() != null:
				if game.asking() == game.decision_panel and str(game.last_request.get("topic", "")) in BattleView.TOPICS:
					stats.side_battle += 1
				game.answer_default()
			return false, 20000)
		if not done or stats.battle_questions > 0:
			break
	_check(done, "the game reaches game over")
	_check(stats.battle_questions > 0, "you fought on the battle screen (%d questions)" % stats.battle_questions)
	_check(stats.results > 0, "and read battle results (%d)" % stats.results)
	_check(stats.side_battle == 0, "no battle question went to the side panel (%d)" % stats.side_battle)
	return true

# --- Helpers ---

func _options(view) -> Array:
	var out := []
	for b in _all(view):
		if b is Button and b.has_meta("option") and b.is_visible_in_tree():
			out.append(b.get_meta("option"))
	return out

func _press_option(view, opt: String) -> void:
	for b in _all(view):
		if b is Button and b.has_meta("option") and b.get_meta("option") == opt:
			b.pressed.emit()
			return
	_check(false, "option %s exists" % opt)

func _texts(view) -> Array:
	return _all(view).filter(func(n): return n is Label and n.is_visible_in_tree()).map(func(n): return n.text)

func _leaders(view) -> Array:
	return _all(view).filter(func(n): return n.has_meta("leader") and not n.is_queued_for_deletion()).map(func(n): return n.get_meta("leader"))

func _cards(view) -> Array:
	return _all(view).filter(func(n): return n.has_meta("card") and not n.is_queued_for_deletion()).map(func(n): return n.get_meta("card"))

func _find(n: Node, pred: Callable) -> Node:
	for c in _all(n):
		if pred.call(c):
			return c
	return null

func _all(n: Node) -> Array:
	var out := []
	for c in n.get_children():
		out.append(c)
		out.append_array(_all(c))
	return out

func _check(cond: bool, what: String) -> void:
	_checks += 1
	if not cond:
		_failures += 1
		print("  FAIL: ", what)

func _until(cond: Callable, max_frames: int) -> bool:
	for i in max_frames:
		if cond.call():
			return true
		await process_frame
	return cond.call()
