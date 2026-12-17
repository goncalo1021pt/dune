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
	_check(BattleView.BattleWheel.num_text(0.5) == "½" and BattleView.BattleWheel.num_text(4.5) == "4½" and BattleView.BattleWheel.num_text(0) == "0", "half points read well")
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

	# The plan: one screen, every slot open until you submit (#153).
	var got: Array = []
	view.submitted.connect(func(v): got.append(v))
	_check(view.handles({"topic": "battle.leader"}), "the view handles battle.leader")
	_check(not view.handles({"topic": "battle.casualties"}), "casualties stay in the side panel")
	_check(not view.handles({"topic": ""}), "untagged questions stay in the side panel")
	view.show_decision(_ask("battle.leader", 0, _sheet()))
	_check(_options(view) == ["Duncan Idaho (power:2)", "Lady Jessica (power:5)"], "a leader button per option (%s)" % [_options(view)])
	_check(view.primary.disabled and view.primary.text == "Submit battle plan", "nothing to submit yet")
	_press_option(view, "Lady Jessica (power:5)")
	_check(_leaders(view).has("Lady Jessica"), "your chosen leader fills your slot")
	_check(view.active_slot == "weapon", "the next empty slot opens")
	_check(_options(view) == ["Crysknife", "Kulon", "Baliset", ""], "weapons, worthless cards and none (%s)" % [_options(view)])
	_press_option(view, "Kulon")
	_check(view.draft().cards == {"weapon": "Kulon", "defense": null}, "a worthless card in the weapon slot")
	# Changed my mind: the same card as a defense.
	_press_option(view, "Kulon")
	_check(view.draft().cards == {"weapon": null, "defense": "Kulon"}, "moves to the defense slot (%s)" % [view.draft().cards])
	_check(view.active_slot == "dial", "then the dial opens")
	_check(view.primary.disabled, "the dial must be set before submitting")
	_put(view, "weapon", "Crysknife")
	_put(view, "weapon", "Kulon")
	_check(view.draft().cards == {"weapon": "Kulon", "defense": null}, "a card that can't take the other's place goes back to hand (%s)" % [view.draft().cards])
	_put(view, "defense", "Baliset")
	_put(view, "defense", "Kulon")
	_check(view.draft().cards == {"weapon": "Baliset", "defense": "Kulon"}, "two cards that fit both slots swap (%s)" % [view.draft().cards])
	_put(view, "weapon", "")
	_check(view.draft().cards.weapon == "", "a slot can be emptied")
	_press_slot(view, "leader")
	_press_option(view, "Duncan Idaho (power:2)")
	_check(view.draft().leader.name == "Duncan Idaho", "the leader can be changed")

	# Spice and dial: advanced combat, half points.
	_press_slot(view, "dial")
	var wheel = _find(view, func(n): return n.name == "Wheel")
	_check(wheel != null and wheel.max_value == 10 and wheel.unit == 0.5, "without spice the dial goes to 5 in halves")
	wheel.set_value(7)
	_check(view.draft().dial == 7 and _has_text(view, "Battle strength 5½ = dial 3½ + leader 2"), "the total follows the wheel")
	_check(not view.primary.disabled, "the plan is complete")
	wheel.set_value(10)
	for b in _find(view, func(n): return n.name == "Spice").get_children():
		if b is Button and b.text == "Max":
			b.pressed.emit()
	_check(view.draft().spice == 2 and view.draft().dial == 14, "a full dial stays full with more spice (%d)" % view.draft().dial)
	var kh = _find(view, func(n): return n.name == "KwisatzHaderach")
	kh.button_pressed = true
	_check(_has_text(view, "Kwisatz Haderach 2"), "the Kwisatz Haderach counts in the total")
	_check(got.is_empty(), "nothing was submitted on the way")
	view.press_primary()
	_check(got == ["Duncan Idaho (power:2)"], "submitting answers the first question (%s)" % [got])
	for q in [_ask("battle.kwisatz_haderach", 0), _ask("battle.weapon", 0), _ask("battle.defense", 0), _ask("battle.spice", 0),
			_ask("battle.dial", 0, {}, {"half_steps": "1"})]:
		q["allow_none"] = true
		q["options"] = ["Crysknife", "Kulon", "Baliset"]
		view.show_decision(q)
		_check(view.primary == null, "%s shows nothing" % q.topic)
		await process_frame
	_check(got.slice(1) == ["y", "", "Kulon", "2", "14"], "the rest is answered from the plan (%s)" % [got])

	# The Voice: forbidden cards are shown blocked; an order must be obeyed.
	view.start(_started(), "Atreides")
	var sheet := _sheet()
	sheet.voice = "The Voice: you must play a worthless card"
	sheet.must_play = ["Kulon", "Baliset"]
	sheet.cards[0].weapon_blocked = "The Voice: blocked"
	view.show_decision(_ask("battle.leader", 0, sheet))
	_press_option(view, "Lady Jessica (power:5)")
	_check(_option_button(view, "Crysknife").disabled, "a forbidden card can't be chosen")
	_check(_option_button(view, "Crysknife").get_meta("note") == "The Voice: blocked", "and says why")
	view.draft().set_dial(4)
	_check(view.draft().problem() == sheet.voice, "the plan must obey the Voice")
	_press_option(view, "Baliset")
	_check(view.draft().problem().is_empty(), "a worthless card in either slot does")

	# Atreides prescience: one part is committed first, then locked.
	view.start(_started(), "Atreides")
	got.clear()
	sheet = _sheet()
	sheet.asks = "weapon"
	view.show_decision(_ask("battle.weapon", 0, sheet))
	_check(view.active_slot == "weapon" and view.primary.text == "Commit your weapon", "the weapon is asked first")
	_press_option(view, "Kulon")
	_press_slot(view, "leader")
	_press_option(view, "Lady Jessica (power:5)")
	view.press_primary()
	_check(got == ["Kulon"], "only the weapon is committed (%s)" % [got])
	sheet = _sheet()
	sheet.locked = {"weapon": "Kulon"}
	view.show_decision(_ask("battle.leader", 0, sheet))
	_check(view.draft().leader.name == "Lady Jessica", "the rest of the draft is kept")
	_check(_slot(view, "weapon").disabled, "the committed weapon is locked")
	_check(_option_button(view, "Kulon").disabled, "and can't also be the defense")

	# No leader left: no cards.
	view.start(_started(), "Atreides")
	sheet = _sheet()
	sheet.leaders = []
	view.show_decision(_ask("battle.dial", 0, sheet))
	_check(view.active_slot == "dial" and _slot(view, "weapon").disabled, "without a leader the card slots are closed")

	view.start(_started(), "Atreides")
	view.show_decision(_ask("battle.leader", 0, _sheet()))
	view.press_primary()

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
	var harkonnen := _sheet()
	harkonnen.leaders = [{"option": "Feyd-Rautha (power:6)", "name": "Feyd-Rautha", "power": 6, "captured": false, "blocked": ""}]
	view.show_decision(_ask("battle.leader", 1, harkonnen))
	_check(view.draft().leader.name == "Feyd-Rautha", "an only leader is already chosen")
	view.press_primary()
	view.show_decision(_ask("battle.leader", 0, _sheet()))
	_check(view.viewer == "Atreides", "the asked faction's side is on the left")
	_check(not _leaders(view).has("Feyd-Rautha"), "Atreides doesn't see Harkonnen's leader before the reveal")
	view.handle_event({"type": "TRAITOR_REVEALED", "message": "Feyd-Rautha was a traitor working for Atreides!"})
	view.handle_event({"type": "BATTLE_RESOLVED", "details": {"outcome": "traitor", "winner": "Atreides",
		"loser": "Harkonnen", "traitor": "Feyd-Rautha", "reward": "6"}})
	view._req = {}
	view._render()
	_check(view.headline() == "Atreides wins", "hot-seat headline names the winner")
	_check(_texts(view).has("Feyd-Rautha was a traitor working for Atreides!"), "the traitor reveal is shown")

	# A battle between others (#156): the same screen, without Continue.
	view.you = "Fremen"
	view.start(_started(), "Fremen", true)
	_check(view.viewer == "Atreides" and _texts(view).count("?") == 8, "both plans are hidden (%d)" % _texts(view).count("?"))
	view.note("Bene Gesserit use the Voice: Atreides must not play a shield")
	_check(_has_text(view, "use the Voice"), "what happens around it is shown")
	view.handle_event({"type": "BATTLE_RESOLVED", "details": {"outcome": "normal", "winner": "Harkonnen", "loser": "Atreides",
		"attacker_value": "3", "defender_value": "9"}})
	_check(view.headline() == "Harkonnen wins" and view.primary == null and not view.awaiting_continue(), "the result asks nothing")
	view.finish()
	_check(not view.is_open(), "and closes by itself")
	view.queue_free()

	# A real game: you play Atreides against the AI, on the first seed of
	# these where picking fights leads you into a battle; every battle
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
				if game.asking() == game.ship_move:
					_pick_a_fight(game)
				else:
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

# Ships or moves everything possible to where someone else is.
func _pick_a_fight(game) -> void:
	var d = game.ship_move.draft()
	var enemies := {}
	for t in game._snapshot.map.territories:
		for u in t.units:
			if int(u.faction_index) != 0 and t.name != "Polar Sink":
				enemies[t.name] = true
	for t in d.targets():
		if enemies.has(t.name) and d.target.is_empty():
			d.choose_target(t)
	if d.target.is_empty():
		game.ship_move.pass_turn()
		return
	d.set_total(d.max_total())
	game.ship_move.press_primary()

func _ask(topic: String, actor: int, sheet := {}, context := {}) -> Dictionary:
	var ctx: Dictionary = context.duplicate()
	if not sheet.is_empty():
		ctx["plan"] = JSON.stringify(sheet)
	var kind: String = {"battle.dial": "int", "battle.spice": "int", "battle.kwisatz_haderach": "yn"}.get(topic, "select")
	return {"topic": topic, "kind": kind, "actor_index": actor, "context": ctx,
		"options": sheet.get("leaders", []).map(func(l): return l.option) if topic == "battle.leader" else ["Kulon"]}

## Advanced combat, 5 forces and 2 spice, with the Kwisatz Haderach.
func _sheet() -> Dictionary:
	return {"asks": "plan", "voice": "", "locked": {},
		"leaders": [{"option": "Duncan Idaho (power:2)", "name": "Duncan Idaho", "power": 2, "captured": false, "blocked": ""},
			{"option": "Lady Jessica (power:5)", "name": "Lady Jessica", "power": 5, "captured": false, "blocked": ""}],
		"cards": [{"name": "Crysknife", "weapon": true, "defense": false, "weapon_blocked": "", "defense_blocked": ""},
			{"name": "Kulon", "weapon": true, "defense": true, "weapon_blocked": "", "defense_blocked": ""},
			{"name": "Baliset", "weapon": true, "defense": true, "weapon_blocked": "", "defense_blocked": ""}],
		"weapon_none": true, "defense_none": true, "must_play": [], "kwisatz_haderach": true,
		"dials": [{"max": 10, "step": 1}, {"max": 12, "step": 1}, {"max": 14, "step": 1}], "spice": 2, "forces": 5}

func _option_button(view, opt: String) -> Button:
	return _find(view, func(n): return n is Button and n.has_meta("option") and n.get_meta("option") == opt)

func _slot(view, slot: String) -> Button:
	return _find(view, func(n): return n is Button and n.has_meta("slot") and n.get_meta("slot") == slot)

func _press_slot(view, slot: String) -> void:
	_slot(view, slot).pressed.emit()

func _put(view, slot: String, option: String) -> void:
	_press_slot(view, slot)
	_press_option(view, option)

func _has_text(view, part: String) -> bool:
	return _texts(view).any(func(t): return t.contains(part))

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
