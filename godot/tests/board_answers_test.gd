extends SceneTree

# Answering on the board (#55): questions about places put their answers on
# the map, and a click on the board answers. CI has no skin, so clicks are
# driven through the map view's signals; the sector maths is checked on a
# hand-made board calibration.
#   godot --headless --path godot -s res://tests/board_answers_test.gd

const DuneSkin := preload("res://scripts/dune_skin.gd")

var _failures := 0
var _checks := 0
var router: Node

func _initialize() -> void:
	_run()

func _run() -> void:
	await process_frame   # autoloads join the tree after _initialize
	router = root.get_node("Router")
	router.transitions_enabled = false
	_check(await _test() == true, "board answer tests ran to completion")
	print("board_answers_test: %d checks, %d failed" % [_checks, _failures])
	print("PASS" if _failures == 0 else "FAIL")
	quit(0 if _failures == 0 else 1)

func _test() -> Variant:
	# Sector under a point: sector s is centred at base + step * s degrees.
	var skin = DuneSkin.new()
	skin.has_board = true
	skin.board_center = Vector2(500, 500)
	skin.board_radius = 400
	skin.sector_center_base_deg = 0.0
	skin.sector_step_deg = -20.0
	var at := func(deg: float, r: float) -> Vector2:
		return skin.board_center + Vector2(cos(deg_to_rad(deg)), sin(deg_to_rad(deg))) * r
	_check(skin.sector_at(at.call(-20.0, 200.0), [1, 2]) == 1, "a point in sector 1's wedge is sector 1")
	_check(skin.sector_at(at.call(-45.0, 300.0), [1, 2]) == 2, "a point in sector 2's wedge is sector 2")
	_check(skin.sector_at(at.call(-80.0, 300.0), [1, 2]) == -1, "a sector that isn't offered doesn't count")
	_check(skin.sector_at(at.call(-20.0, 450.0), [1, 2]) == -1, "outside the board is no sector")

	# Questions about places in a real game screen. (Shipping and moving have
	# their own panel: ship_move_test.gd.)
	router.go("game", {"seed": 42, "players": 6, "mode": "play", "faction": 0}, false)
	await _until(func(): return current_scene != null and current_scene.has_method("offer_on_board"), 60)
	var game = current_scene
	await _until(func(): return game.asking() != null and not game.territory_names().is_empty(), 600)
	var got: Array = []
	game.decision_panel.submitted.connect(func(v): got.append(v))
	var places := ["Arrakeen", "Carthag", "The Great Flat"]
	var ask := func(req: Dictionary):
		game.decision_panel.show_decision(req)
		game.offer_on_board(req)
	ask.call({"topic": "spice.worm_destination", "kind": "select", "options": places, "allow_back": true})
	_check(game.map_view.choices == places, "every option is offered on the board")
	game.map_view.territory_clicked.emit("No Such Place")
	_check(got.is_empty(), "a click elsewhere doesn't answer")
	game.map_view.territory_clicked.emit("Carthag")
	_check(got == ["Carthag"], "clicking a highlighted territory answers (%s)" % [got])
	ask.call({"topic": "spice.worm_destination", "kind": "select", "options": places, "allow_back": true})
	game.map_view.back_requested.emit()
	_check(got.back() == "<back>", "a right click goes back when the question allows it")
	ask.call({"topic": "some.sector", "kind": "select", "options": ["Sector 14", "Sector 15 (3 units)"],
		"context": {"territory": "The Great Flat"}})
	_check(game.map_view.sector_choices == [14, 15] and game.map_view.sector_territory == "The Great Flat", "a territory's sectors are offered")
	game.map_view.sector_clicked.emit(15)
	_check(got.back() == "Sector 15 (3 units)", "clicking a highlighted sector answers")
	ask.call({"topic": "", "kind": "select", "options": ["Shield", "Snooper"]})
	_check(game.map_view.choices.is_empty() and game.map_view.sector_choices.is_empty(), "a question about something else offers nothing")
	return true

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
