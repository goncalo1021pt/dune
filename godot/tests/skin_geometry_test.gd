extends SceneTree

# Territory geometry in DuneSkin: hit-testing and highlight fills with holes
# (#70: hovering Habbanya Sietch highlighted Habbanya Ridge Flat).
#   godot --headless --path godot -s res://tests/skin_geometry_test.gd
# Uses synthetic outlines so it runs without the (gitignored) art packs; if
# an imported skin is installed it also checks the real Habbanya outlines.

const DuneSkin := preload("res://scripts/dune_skin.gd")

var _failures := 0
var _checks := 0

func _initialize() -> void:
	_run()

func _run() -> void:
	await process_frame
	_check(_test() == true, "skin geometry tests ran to completion")
	print("skin_geometry_test: %d checks, %d failed" % [_checks, _failures])
	print("PASS" if _failures == 0 else "FAIL")
	quit(0 if _failures == 0 else 1)

func _test() -> Variant:
	# "Flat" is a 100x100 square with a 20x20 hole; "Sietch" is exactly that
	# hole. Flat comes first, as Habbanya Ridge Flat does in the real data:
	# the old smallest-outline rule tied the hole with the sietch and the
	# first territory won, so this order reproduces #70.
	var hole := [40, 40, 60, 40, 60, 60, 40, 60]
	var skin = DuneSkin.new()
	skin._parse({
		"schema_version": 1, "name": "test",
		"territories": {
			"Flat": {"border_polygons": [[0, 0, 100, 0, 100, 100, 0, 100], hole], "sectors": {}},
			"Sietch": {"border_polygons": [hole], "sectors": {}},
			"Next door": {"border_polygons": [[100, 0, 150, 0, 150, 100, 100, 100]], "sectors": {}},
		},
	})
	_check(skin.territory_at(Vector2(50, 50)) == "Sietch", "a point in the sietch is the sietch (got %s)" % skin.territory_at(Vector2(50, 50)))
	_check(skin.territory_at(Vector2(10, 10)) == "Flat", "a point in the flat's ring is the flat")
	_check(skin.territory_at(Vector2(39, 50)) == "Flat", "just outside the hole is the flat")
	_check(skin.territory_at(Vector2(125, 50)) == "Next door", "an unrelated territory still hits")
	_check(skin.territory_at(Vector2(500, 500)) == "", "outside every territory is nothing")

	var flat_shapes: Array = skin.territories["Flat"].shapes
	_check(flat_shapes.size() == 1, "the flat has one outer shape (the second outline is a hole)")
	_check(flat_shapes[0].holes.size() == 1, "the flat has one hole")
	_check(is_equal_approx(flat_shapes[0].area, 10000.0 - 400.0), "the flat's area excludes its hole")
	_check(skin.territory_borders("Flat").size() == 2, "both outlines are kept for drawing edges")

	# The highlight fill covers the flat minus the hole, never the sietch.
	var fill: PackedVector2Array = skin.territory_fill_polygons("Flat")[0]
	var tris := Geometry2D.triangulate_polygon(fill)
	_check(not tris.is_empty(), "the bridged fill polygon triangulates")
	var covered := 0.0
	var covers_sietch := false
	for i in range(0, tris.size(), 3):
		var a := fill[tris[i]]
		var b := fill[tris[i + 1]]
		var c := fill[tris[i + 2]]
		covered += absf((b - a).cross(c - a)) * 0.5
		if Geometry2D.point_is_inside_triangle(Vector2(50, 50), a, b, c):
			covers_sietch = true
	_check(is_equal_approx(covered, 9600.0), "the fill covers exactly the flat minus the hole (%.1f)" % covered)
	_check(not covers_sietch, "the fill doesn't paint over the sietch")
	_check(skin.territory_fill_polygons("Sietch")[0].size() == 4, "a simple territory fills with its own outline")

	# Real data, when an imported skin is installed (not in CI).
	var real := DuneSkin.list_skin_files().filter(func(p): return p.begins_with("res://assets/"))
	if not real.is_empty():
		var rs = DuneSkin.load_from_file(real[0])
		var anchor = rs.force_anchor("Habbanya Sietch", 17)
		_check(rs.territory_at(anchor) == "Habbanya Sietch", "real skin: the Habbanya Sietch anchor hits the sietch (got %s)" % rs.territory_at(anchor))
		var rf = rs.force_anchor("Habbanya Ridge Flat", 17)
		_check(rs.territory_at(rf) == "Habbanya Ridge Flat", "real skin: the Ridge Flat anchor hits the flat")
		_check(rs.territories["Habbanya Ridge Flat"].shapes[0].holes.size() == 1, "real skin: Ridge Flat has the sietch as a hole")
	else:
		print("  (no imported skin installed; real-data checks skipped)")
	# The storm waits on Storm Start (sector 1) until the engine places it (#82).
	var view = load("res://scripts/dune_map_view.gd").new()
	view.set_snapshot({"storm": {"sector": 0}, "map": {"territories": []}, "players": []})
	_check(view.storm_position() == {"sector": 1, "placed": false}, "an unplaced storm sits on Storm Start")
	view.set_snapshot({"storm": {"sector": 7}, "map": {"territories": []}, "players": []})
	_check(view.storm_position() == {"sector": 7, "placed": true}, "a placed storm is where the engine says")
	view.free()
	return true

func _check(cond: bool, what: String) -> void:
	_checks += 1
	if not cond:
		_failures += 1
		printerr("  FAIL: ", what)
