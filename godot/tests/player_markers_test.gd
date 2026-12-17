extends SceneTree

# Player markers around the board: each faction's marker beside its sector,
# numbered in turn order once the storm is placed.
#   godot --headless --path godot -s res://tests/player_markers_test.gd

var _failures := 0
var _checks := 0

func _initialize() -> void:
	_run()

func _check(ok: bool, what: String) -> void:
	_checks += 1
	if not ok:
		_failures += 1
		print("  FAIL: ", what)

func _run() -> void:
	await process_frame
	var router = root.get_node("Router")
	router.transitions_enabled = false
	router.go("game", {"seed": 42, "players": 6, "mode": "play", "faction": 0}, false)
	for i in 600:
		await process_frame
		if current_scene != null and current_scene.has_method("asking") and current_scene.asking() != null:
			break
	var game = current_scene
	var map = game.map_view
	_check(map.player_markers().size() == 6 and map.player_markers().all(func(m): return m.place == 0), "markers without numbers before the first storm")
	var seen := 0
	for i in 20000:
		if game.is_game_over():
			break
		if game.asking() != null:
			var snap: Dictionary = game._snapshot
			var storm := int(snap.storm.sector)
			if storm > 0 and seen < 60 and int(snap.game.turn) > 0 and str(snap.game.phase) != "STORM":
				seen += 1
				var markers: Array = map.player_markers()
				var away := markers.map(func(m):
					for p in snap.players:
						if p.faction_name == m.faction:
							return posmod(int(p.token_sector) - storm - 1, 18))
				var sorted := away.duplicate()
				sorted.sort()
				_check(away == sorted, "the storm reaches them in order (%s)" % [away])
				_check(markers.map(func(m): return m.place) == [1, 2, 3, 4, 5, 6], "numbered from the first player")
				var first: Label = game._spice_grid.get_child(0)
				_check(first.text.begins_with("1   " + markers[0].faction), "the side table starts with the first player (%s)" % first.text)
				for m in markers:
					_check(Rect2(Vector2.ZERO, map.size).grow(1).encloses(Rect2(m.at - Vector2(m.radius, m.radius), Vector2(m.radius, m.radius) * 2)), "the marker is on the map")
				_check(map._get_tooltip(markers[0].at).contains("first this turn"), "hovering says its place")
			game.answer_default()
		await process_frame
	_check(seen > 5, "several turns were checked (%d)" % seen)
	print("player_markers_test: %d checks, %d failed" % [_checks, _failures])
	print("PASS" if _failures == 0 else "FAIL")
	quit(0 if _failures == 0 else 1)
