extends SceneTree

# Board highlights (#72): engine events become highlights on the board
# (arrows, pulses, battle markers, the storm's sweep), the setting turns them
# off or speeds them up, and they never pile up.
#   godot --headless --path godot -s res://tests/board_highlights_test.gd

const MapView := preload("res://scripts/dune_map_view.gd")
# Loaded at run time: it uses the Settings autoload, which doesn't exist yet
# when a SceneTree script is compiled.
var BoardHighlights: GDScript

var _failures := 0
var _checks := 0

func _initialize() -> void:
	_run()

func _run() -> void:
	await process_frame   # autoloads join the tree after _initialize
	_check(await _test() == true, "board highlight tests ran to completion")
	print("board_highlights_test: %d checks, %d failed" % [_checks, _failures])
	print("PASS" if _failures == 0 else "FAIL")
	quit(0 if _failures == 0 else 1)

func _test() -> Variant:
	BoardHighlights = load("res://scripts/board_highlights.gd")
	var settings: Node = root.get_node("Settings")
	settings.path = "user://board_highlights_test.cfg"
	settings.reset_to_defaults()

	# A procedural map (CI has no skin) showing a real board.
	var session := DuneSession.new()
	_check(session.create(42, 6), "engine session starts")
	session.run_to_end()   # the board is set up when the game starts
	var snapshot: Dictionary = JSON.parse_string(session.get_snapshot())
	session.destroy()
	var map = MapView.new()
	map.size = Vector2(1000, 1000)
	root.add_child(map)
	map.set_snapshot(snapshot)
	var hl = BoardHighlights.new()
	hl.map = map
	map.add_child(hl)

	# Geometry the highlights draw with.
	_check(not map.territory_view_polygons("Arrakeen").is_empty(), "a territory has a shape on the board")
	var c: Vector2 = map.territory_center("Arrakeen")
	_check(Rect2(Vector2.ZERO, map.size).has_point(c), "a territory's centre is on the board (%s)" % c)
	_check(map.storm_wedge(5).size() > 3, "the storm has a wedge")
	# Family Atomics: the board shows the Shield Wall destroyed.
	_check(not map.shield_wall_destroyed(), "the Shield Wall stands")
	_check(not map.territory_view_polygons("Shield Wall").is_empty(), "the Shield Wall has a shape to mark")

	# Events become highlights.
	hl.show_event({"type": "UNITS_MOVED", "player_faction": "Fremen", "territory": "Arrakeen",
		"details": {"from": "Carthag"}})
	hl.show_event({"type": "UNITS_SHIPPED", "player_faction": "Emperor", "territory": "Carthag"})
	hl.show_event({"type": "SPICE_BLOWN", "territory": "The Great Flat"})
	hl.show_event({"type": "UNITS_KILLED", "message": "Shai-Hulud devours 3 forces in The Great Flat",
		"territory": "The Great Flat"})
	hl.show_event({"type": "STORM_MOVED", "details": {"from": "3", "to": "7"}})
	hl.show_event({"type": "BID_PLACED", "player_faction": "Emperor", "message": "Emperor bids 3"})
	var kinds: Array = hl.pending().map(func(h): return str(h.kind))
	_check(kinds == ["arrow", "pulse", "pulse", "pulse", "storm"],
		"moves draw arrows, shipments/spice/worms pulse, the storm sweeps; bids show nothing (%s)" % [kinds])
	_check(hl.pending()[0].from == "Carthag", "the arrow starts where the forces left")
	_check(hl.pending()[2].color == BoardHighlights.SPICE_GOLD and hl.pending()[3].color == BoardHighlights.WORM_RED,
		"spice is gold, the worm red")

	# A battle stays marked until its result, which names the winner.
	hl.clear()
	hl.show_event({"type": "BATTLE_STARTED", "territory": "Arrakeen",
		"details": {"attacker": "Harkonnen", "defender": "Atreides"}})
	_check(hl.pending()[0].label == "Harkonnen vs Atreides" and hl.pending()[0].open, "a battle is marked while it lasts")
	_check(hl.settled(), "an open battle marker doesn't hold the next question")
	hl.show_event({"type": "BATTLE_RESOLVED", "territory": "Arrakeen", "details": {"winner": "Atreides"}})
	_check(not hl.pending()[0].open and hl.pending()[0].label == "Atreides wins", "then shows who won")

	# Highlights play by themselves and go away; a long backlog plays at once.
	hl.clear()
	settings.set_value("ui", "board_highlights", "fast")
	for i in 20:
		hl.show_event({"type": "SPICE_BLOWN", "territory": "The Great Flat"})
	await process_frame
	await process_frame
	_check(hl._queue.is_empty(), "a long backlog starts at once instead of dragging on")
	var deadline := Time.get_ticks_msec() + 5000
	while hl.is_busy() and Time.get_ticks_msec() < deadline:
		await process_frame
	_check(not hl.is_busy(), "highlights fade out by themselves")

	# The game waits for highlights to settle before the next question; a
	# click skips them.
	settings.set_value("ui", "board_highlights", "normal")
	hl.show_event({"type": "SPICE_BLOWN", "territory": "The Great Flat"})
	hl.show_event({"type": "UNITS_SHIPPED", "player_faction": "Emperor", "territory": "Carthag"})
	_check(not hl.settled(), "queued highlights aren't settled")
	hl.skip()
	_check(hl.settled() and not hl.is_busy(), "skipping clears them")

	# Off means off, except a click on a log line.
	settings.set_value("ui", "board_highlights", "off")
	hl.show_event({"type": "SPICE_BLOWN", "territory": "The Great Flat"})
	_check(hl.pending().is_empty(), "the setting turns highlights off")
	hl.flash("Arrakeen")
	_check(hl.pending().size() == 1, "a log click still lights its territory")

	map.queue_free()
	settings.reset_to_defaults()
	return true

func _check(cond: bool, what: String) -> void:
	_checks += 1
	if not cond:
		_failures += 1
		print("  FAIL: " + what)
