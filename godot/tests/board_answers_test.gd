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

	# A real game as Atreides: answer place questions with board clicks.
	router.go("game", {"seed": 42, "players": 6, "mode": "play", "faction": 0}, false)
	await _until(func(): return current_scene != null and current_scene.has_method("offer_on_board"), 60)
	var game = current_scene
	var found := {"territory": 0, "sector": 0, "count_default": 0, "back": 0, "back_from": ""}
	var ok := await _until(func():
		if game.is_game_over():
			return true
		if game.asking() != game.decision_panel:
			if game.asking() != null:
				game.answer_default()
			return false
		var req: Dictionary = game.last_request
		var topic := str(req.get("topic", ""))
		var options: Array = req.get("options", [])
		# Back (#103): right-click the board once at a move destination; the
		# source question comes back.
		if found.back_from == "move.to":
			_check(topic in ["move.from", "move.from_sector"], "right-click went back to the source (%s)" % topic)
			found.back_from = "done"
		if topic in ["ship.to", "move.from"]:
			_check(not bool(req.get("allow_back", true)), "%s: the first question has no Back" % topic)
		elif topic == "move.to":
			_check(bool(req.get("allow_back", false)), "move.to can go back")
			if found.back == 0:
				found.back += 1
				found.back_from = "move.to"
				var before: int = game.decisions_made
				game.map_view.back_requested.emit()
				_check(game.decisions_made == before + 1, "a right-click on the board goes back")
				return false
		if topic in ["ship.to", "move.from", "move.to"]:
			_check(game.map_view.choices == options, "%s: every option is offered on the board" % topic)
			var before: int = game.decisions_made
			game.map_view.territory_clicked.emit("No Such Place")
			_check(game.decisions_made == before and game.asking() == game.decision_panel,
				"%s: a click elsewhere doesn't answer" % topic)
			# Vary the pick so some destinations span several sectors.
			game.map_view.territory_clicked.emit(str(options[(found.territory * 7 + 3) % options.size()]))
			_check(game.decisions_made == before + 1, "%s: clicking a highlighted territory answers" % topic)
			found.territory += 1
			return false
		if topic.ends_with("sector"):
			var sectors: Array = game.map_view.sector_choices
			_check(sectors.size() == options.size() and game.map_view.sector_territory == str(req.get("context", {}).get("territory", "")),
				"%s: the territory's sectors are offered" % topic)
			var before: int = game.decisions_made
			game.map_view.sector_clicked.emit(int(sectors[0]))
			_check(game.decisions_made == before + 1, "%s: clicking a highlighted sector answers" % topic)
			found.sector += 1
			return false
		if topic in ["ship.count", "move.count"] and found.count_default == 0:
			_check(game.decision_panel._int_slider.value == float(req.get("int_max", -1)),
				"%s: the slider starts at all forces" % topic)
			found.count_default += 1
		game.answer_default()
		return false, 20000)
	_check(ok, "the game reaches game over")
	_check(found.territory >= 3, "territory questions were answered on the board (%d)" % found.territory)
	_check(found.count_default == 1, "a force count was asked")
	_check(found.back_from == "done", "going back was tried")
	_check(found.sector > 0, "sector questions were answered on the board (%d)" % found.sector)
	_check(game.map_view.choices.is_empty() and game.map_view.sector_choices.is_empty(),
		"nothing stays highlighted once answered")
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
