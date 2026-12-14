extends SceneTree

# The Fremen starting-forces panel (scenes/game/fremen_setup.gd): one screen
# for the engine's setup.fremen_forces / setup.fremen_fedaykin questions.
#   godot --headless --path godot -s res://tests/fremen_setup_test.gd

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
	var panel = load("res://scenes/game/fremen_setup.gd").new()
	root.add_child(panel)
	await process_frame
	var answers: Array = []
	panel.submitted.connect(func(v): answers.append(v))
	var ctx := {"territory": "Sietch Tabr", "remaining": "10", "total": "10", "fedaykin": "3",
		"territories": "Sietch Tabr|False Wall South|False Wall West"}
	var first := {"topic": "setup.fremen_forces", "kind": "int", "int_min": 0, "int_max": 10, "context": ctx}
	_check(panel.handles(first), "handles the Fremen setup topics")
	panel.show_decision(first)
	_check(panel.visible and panel.is_placing(), "the first question opens the placement panel")
	_check(panel.places == ["Sietch Tabr", "False Wall South", "False Wall West"], "the three sietches")
	_check(panel.forces["Sietch Tabr"] + panel.forces["False Wall South"] + panel.forces["False Wall West"] == 10,
		"all 10 forces start placed")
	panel.add_force("Sietch Tabr")
	panel.add_force("Sietch Tabr")
	_check(panel.forces["Sietch Tabr"] == 6, "a board click adds a force (6)")
	_check(panel.forces["Sietch Tabr"] + panel.forces["False Wall South"] + panel.forces["False Wall West"] == 10,
		"and takes it from another place")
	panel.add_force("Arrakeen")
	_check(not panel.forces.has("Arrakeen"), "other places can't be clicked")
	panel.press_primary()
	_check(answers == ["6"], "Confirm answers the first question (%s)" % [answers])
	_check(not panel.is_placing(), "then the panel is done")
	# Later questions are answered from the plan, without showing anything.
	panel.show_decision({"topic": "setup.fremen_fedaykin", "kind": "int", "int_min": 0, "int_max": 3,
		"context": {"territory": "Sietch Tabr", "forces": "6"}})
	await process_frame
	panel.show_decision({"topic": "setup.fremen_forces", "kind": "int", "int_min": 0, "int_max": 4,
		"context": {"territory": "False Wall South", "remaining": "4"}})
	await process_frame
	_check(answers.size() == 3 and answers[1] == "1" and answers[2] == str(panel.forces["False Wall South"]),
		"the Fedaykin and the next sietch come from the plan (%s)" % [answers])
	print("fremen_setup_test: %d checks, %d failed" % [_checks, _failures])
	print("PASS" if _failures == 0 else "FAIL")
	quit(0 if _failures == 0 else 1)
