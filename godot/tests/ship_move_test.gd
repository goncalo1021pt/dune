extends SceneTree

# Shipping and moving on one screen (scenes/game/ship_move_panel.gd, #154):
# places, sector and forces in any order, on the board or in the panel,
# confirmed once; the engine's later questions are answered from the plan.
# Ends with a real game played by clicking the board.
#   godot --headless --path godot -s res://tests/ship_move_test.gd

var _failures := 0
var _checks := 0
var _got: Array = []
var _under := -1   # the sector under the mouse, as the board would tell

func _initialize() -> void:
	_run()

func _check(ok: bool, what: String) -> void:
	_checks += 1
	if not ok:
		_failures += 1
		print("  FAIL: ", what)

func _run() -> void:
	await process_frame
	_check(await _test_panel() == true, "panel tests ran to completion")
	_check(await _test_game() == true, "game tests ran to completion")
	print("ship_move_test: %d checks, %d failed" % [_checks, _failures])
	print("PASS" if _failures == 0 else "FAIL")
	quit(0 if _failures == 0 else 1)

func _ask(topic: String, sheet := {}) -> Dictionary:
	return {"topic": topic, "actor_index": 0, "context": {"plan": JSON.stringify(sheet)} if not sheet.is_empty() else {}}

func _sectors(numbers: Array, storm := -1) -> Array:
	return numbers.map(func(n): return {"sector": n, "option": "Sector %d" % n, "in_storm": n == storm})

func _ship_sheet(modes := []) -> Dictionary:
	return {"kind": "ship", "spice": 8, "own_spice": 5, "karama": true, "reserves": {"normal": 6, "elite": 2}, "modes": modes,
		"targets": [
			{"name": "Arrakeen", "sectors": _sectors([10]), "costs": [0, 1, 2, 3, 4, 5, 6, 7, 8], "karama_costs": [0, 1, 1, 2, 2, 3, 3, 4, 4]},
			{"name": "The Great Flat", "sectors": _sectors([14, 15], 14), "costs": [0, 2, 4, 6, 8], "karama_costs": [0, 1, 2, 3, 4, 5, 6, 7, 8]}],
		"sources": [{"territory": "Carthag", "sector": 11, "option": "Sector 11 (3 units)", "normal": 3, "elite": 0}],
		"cross_targets": [{"name": "Arrakeen", "sectors": _sectors([10]), "costs": [0, 1, 1, 2]},
			{"name": "Carthag", "sectors": _sectors([11]), "costs": [0, 1, 1, 2]}],
		"return_costs": [0, 1, 1, 2]}

func _move_sheet() -> Dictionary:
	return {"kind": "move", "range": 1, "second": false,
		"sources": [
			{"territory": "A", "sector": 3, "option": "Sector 3 (4 units)", "normal": 4, "elite": 0, "to": ["B", "C"], "advisors": true},
			{"territory": "A", "sector": 4, "option": "Sector 4 (2 units)", "normal": 1, "elite": 1, "to": ["C"], "advisors": false},
			{"territory": "B", "sector": 5, "option": "Sector 5 (1 units)", "normal": 1, "elite": 0, "to": ["A", "C"], "advisors": false}],
		"targets": [{"name": "A", "sectors": _sectors([3, 4]), "advisor_choice": false},
			{"name": "B", "sectors": _sectors([5]), "advisor_choice": true}, {"name": "C", "sectors": _sectors([6, 7]), "advisor_choice": false}]}

func _test_panel() -> Variant:
	var panel = load("res://scenes/game/ship_move_panel.gd").new()
	root.add_child(panel)
	await process_frame
	panel.submitted.connect(func(v): _got.append(v))
	var under := func(_t, _s): return _under
	_check(not panel.handles(_ask("ship.to")), "a question without a sheet or a plan goes to the side panel")
	_check(not panel.handles(_ask("bidding.bid", _ship_sheet())), "other topics aren't its business")

	# A shipment, clicked on the board.
	panel.show_decision(_ask("ship.to", _ship_sheet()))
	var d = panel.draft()
	_check(panel.board_choices() == ["Arrakeen", "The Great Flat"], "the board offers the destinations (%s)" % [panel.board_choices()])
	_check(panel.primary.disabled and panel._problem.text == "Choose where to", "nothing to confirm yet")
	panel.click_territory("Nowhere", under)
	_check(d.target.is_empty(), "a click elsewhere does nothing")
	panel.click_territory("Arrakeen", under)
	panel.click_territory("Arrakeen", under)
	panel.click_territory("Arrakeen", under)
	_check(d.total == 3 and d.cost() == 3, "each click ships one more force (%d)" % d.total)
	_check(panel.cost_text().contains("Costs 3 spice") and panel.cost_text().contains("3 from your ally"), "the cost follows (%s)" % panel.cost_text())
	panel.right_click()
	_check(d.total == 2, "a right click takes one off")
	d.set_total(99)
	_check(d.total == 8 and d.elite == 2, "all 8, so both elites go along")
	panel.click_territory("The Great Flat", under)
	_check(d.target.name == "The Great Flat" and d.total == 4, "changing the destination keeps what you can pay for (%d)" % d.total)
	_check(int(d.sector.sector) == 15, "a sector out of the storm first")
	_under = 14
	panel.click_territory("The Great Flat", under)
	_check(int(d.sector.sector) == 14 and d.total == 4, "a click in another sector moves the plan there")
	d.set_karama(true)
	_check(d.max_total() == 8, "a Karama makes more affordable")
	d.set_total(6)
	d.set_elite(1)
	d.set_karama(false)
	_check(d.total == 4 and d.elite == 1, "and without it the plan shrinks again")
	d.set_karama(true)
	_check(panel.planned_places() == [["The Great Flat", 14]], "the board shows the place")
	_check(_got.is_empty(), "nothing was answered on the way")
	panel.confirm()
	_check(_got == ["The Great Flat"] and not panel.visible, "Ship answers the first question (%s)" % [_got])
	for t in ["ship.karama", "ship.count", "elite.count", "ship.sector"]:
		_check(panel.handles(_ask(t)), "%s is answered from the plan" % t)
		panel.show_decision(_ask(t))
		_check(not panel.visible, "without showing anything")
		await process_frame
	_check(_got.slice(1) == ["y", "4", "1", "Sector 14"], "in full (%s)" % [_got])

	# Right-clicking everything away starts over; not shipping answers nothing.
	_got.clear()
	panel.show_decision(_ask("ship.to", _ship_sheet()))
	panel.click_territory("Arrakeen", under)
	panel.right_click()
	_check(panel.draft().target.is_empty() and panel.draft().total == 0, "taking the last force off clears the plan")
	panel.pass_turn()
	_check(_got == [""], "Don't ship skips")

	# The Guild's other shipments.
	_got.clear()
	var modes := [{"mode": "reserves", "option": "Normal"}, {"mode": "cross", "option": "Cross"}, {"mode": "return", "option": "Back"}]
	panel.show_decision(_ask("ship.type", _ship_sheet(modes)))
	d = panel.draft()
	d.set_mode("cross")
	panel.active = "from"
	panel.click_territory("Carthag", under)
	_check(d.total == 3 and panel.active == "to", "cross-shipping: the whole stack, then where to")
	_check(panel.board_choices() == ["Arrakeen"], "not to where it already is (%s)" % [panel.board_choices()])
	panel.click_territory("Arrakeen", under)
	_check(d.cost() == 2 and d.problem().is_empty(), "at the Guild's price")
	panel.confirm()
	for t in ["ship.from", "ship.count", "ship.to"]:
		panel.show_decision(_ask(t))
		await process_frame
	_check(_got == ["Cross", "Carthag", "3", "Arrakeen"], "its questions are answered (%s)" % [_got])
	panel.show_decision(_ask("ship.type", _ship_sheet(modes)))
	panel.draft().set_mode("return")
	_check(not panel.draft().needs_target(), "back to reserves needs no destination")

	# A move: origin and destination in any order.
	_got.clear()
	_under = 4
	panel.show_decision(_ask("move.from", _move_sheet()))
	d = panel.draft()
	_check(panel.board_choices() == ["A", "B"], "the board offers your stacks")
	panel.click_territory("A", under)
	_check(int(d.source.sector) == 4 and d.total == 2 and d.elite == 1, "the clicked stack, all of it")
	_check(panel.board_choices() == ["C"], "then only what it can reach")
	panel.active = "from"
	panel.click_territory("B", under)
	_check(d.source.territory == "B" and panel.board_choices() == ["A", "C"], "the stack can be changed")
	panel.click_territory("A", under)
	_check(d.target.name == "A", "a place with your own forces can be the destination")
	panel.show_decision(_ask("move.from", _move_sheet()))
	d = panel.draft()
	panel.active = "to"
	_under = -1
	panel.click_territory("B", under)
	_check(panel.active == "from" and panel.board_choices() == ["A"] and d.sources().size() == 1,
		"destination first: only stacks that reach it are offered (%s)" % [panel.board_choices()])
	panel.click_territory("A", under)
	_check(int(d.source.sector) == 3 and d.total == 4 and d.problem().is_empty(), "and the move is complete")
	_check(d.advisor_choice(), "advisors may choose to stay advisors there")
	d.stay_advisors = false
	panel.confirm()
	for t in ["move.from_sector", "move.to", "move.count", "move.advisors"]:
		panel.show_decision(_ask(t))
		await process_frame
	_check(_got == ["A", "Sector 3 (4 units)", "B", "4", "n"], "its questions are answered (%s)" % [_got])
	panel.queue_free()
	return true

# A real game as the Spacing Guild (every kind of shipment), planned by
# clicking the board; each confirmed plan is what the log says happened.
func _test_game() -> Variant:
	var router = root.get_node("Router")
	router.transitions_enabled = false
	var seen := {"ships": 0, "moves": 0, "logged": 0, "shown": 0}
	for seat in [4, 3]:
		router.go("game", {"seed": 42, "players": 6, "mode": "play", "faction": seat}, false)
		await _until(func(): return current_scene != null and current_scene.has_method("results_params") and current_scene.config.faction == seat, 60)
		var game = current_scene
		var expect := [""]
		var done := await _until(func():
			if not expect[0].is_empty() and (game.asking() != null or game.is_game_over()):
				if RegEx.create_from_string("\\[[^\\]]*\\]").sub("\n".join(game._log_lines), "", true).contains(expect[0]):
					seen.logged += 1
				else:
					print("  not in the log: ", expect[0])
				expect[0] = ""
			if game.is_game_over():
				return true
			var panel = game.ship_move
			if game.asking() != panel:
				if game.asking() != null:
					_check(not str(game.last_request.get("topic", "")).begins_with("move."), "every move question reaches the panel")
					game.answer_default()
				return false
			var d = panel.draft()
			for i in 2:
				var choices: Array = game.map_view.choices
				if not d.problem().is_empty() and not choices.is_empty():
					game.map_view.territory_clicked.emit(str(choices[(seen.ships * 5 + seen.moves * 3) % choices.size()]))
			if not d.problem().is_empty():
				panel.pass_turn()
				return false
			var planned := 0
			for t in game.map_view._snapshot.map.territories:
				for u in t.units:
					if u.get("planned", false):
						planned += int(u.normal) + int(u.elite)
			if planned == d.total:
				seen.shown += 1
			var moving: bool = d.mode == "move"
			expect[0] = "%s %s %d force" % [game.your_faction(), "moves" if moving else "ships", d.total]
			seen["moves" if moving else "ships"] += 1
			panel.confirm()
			return false, 20000)
		_check(done, "the game reaches game over")
		_check(game.map_view.choices.is_empty() and game.map_view.planned_places.is_empty(), "nothing stays highlighted")
	_check(seen.ships > 2 and seen.moves > 2, "shipped and moved from the board (%s)" % seen)
	_check(seen.shown == seen.ships + seen.moves, "the plan was drawn on the board each time (%s)" % seen)
	_check(seen.logged == seen.ships + seen.moves, "and happened as planned (%s)" % seen)
	return true

func _until(cond: Callable, max_frames: int) -> bool:
	for i in max_frames:
		if cond.call():
			return true
		await process_frame
	return cond.call()
