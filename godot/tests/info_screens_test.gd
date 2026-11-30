extends SceneTree

# Headless tests for How to Play and Credits (#47).
#   godot --headless --path godot -s res://tests/info_screens_test.gd

const ControlsInfo := preload("res://scripts/ui/controls_info.gd")

var _failures := 0
var _checks := 0
var router: Node

func _initialize() -> void:
	_run()

func _run() -> void:
	await process_frame   # autoloads join the tree after _initialize
	router = root.get_node("Router")
	router.transitions_enabled = false
	# _test returns true at its very end; a script error inside it aborts it
	# early (returning null), which must count as a failure.
	_check(await _test() == true, "info screen tests ran to completion")
	print("info_screens_test: %d checks, %d failed" % [_checks, _failures])
	print("PASS" if _failures == 0 else "FAIL")
	quit(0 if _failures == 0 else 1)

func _test() -> Variant:
	for id in ["how_to_play", "credits"]:
		_check(router.has_screen(id), "%s is a registered screen" % id)
		router.go("main_menu", {}, false)
		await _wait_for("main_menu")
		var entry: Button = current_scene.get_button(id)
		_check(not entry.disabled, "main menu %s entry is enabled" % id)
		entry.pressed.emit()
		_check(await _wait_for(id), "the %s entry opens its screen" % id)
		current_scene.get_node("Panel/Box/Footer/Back").pressed.emit()
		_check(await _wait_for("main_menu"), "%s: Back returns to the menu" % id)
		current_scene.get_button(id).pressed.emit()
		await _wait_for(id)
		await _press_action("ui_cancel")
		_check(await _wait_for("main_menu"), "%s: Esc returns to the menu" % id)

	# How to Play content.
	router.go("how_to_play", {}, false)
	await _wait_for("how_to_play")
	var htp = current_scene
	_check(htp.get_tab_titles() == ["Goal", "A turn", "The game screen", "Controls"],
		"How to Play tabs: %s" % [htp.get_tab_titles()])
	var tabs: TabContainer = htp.get_node("Panel/Box/Tabs")
	var goal: String = (tabs.get_child(0).get_child(0) as RichTextLabel).get_parsed_text()
	_check(goal.contains("three strongholds") and goal.contains("10 turns"), "Goal states the victory rule and turn limit")
	var turn: String = (tabs.get_child(1).get_child(0) as RichTextLabel).get_parsed_text()
	for i in htp.PHASES.size():
		_check(turn.contains("%d. %s" % [i + 1, htp.PHASES[i][0]]), "A turn lists phase %d (%s)" % [i + 1, htp.PHASES[i][0]])
	_check(htp.PHASES.size() == 9, "nine phases, like the engine")
	var htp_controls := _grid_first_column(tabs.get_child(3).get_child(0))
	_check(htp_controls == ControlsInfo.BINDINGS.map(func(b): return b[0]), "Controls tab shows the shared bindings")

	# Settings shows the same list (one source of truth).
	router.go("settings", {}, false)
	await _wait_for("settings")
	var st: TabContainer = current_scene.get_node("Panel/Box/Tabs")
	var settings_grid: GridContainer = st.get_child(3).get_child(0)
	var settings_controls: Array = []
	for i in range(0, settings_grid.get_child_count(), 2):
		var c = settings_grid.get_child(i)
		if c is Label and not c.text.is_empty():
			settings_controls.append(c.text)
	_check(settings_controls == ControlsInfo.BINDINGS.map(func(b): return b[0]), "Settings Controls tab shows the same bindings")

	# Credits content.
	router.go("credits", {}, false)
	await _wait_for("credits")
	var credits = current_scene
	var ct: String = credits.get_tab_text("Credits")
	_check(ct.contains("goncalo1021pt"), "Credits name the developer")
	_check(ct.contains("unofficial fan project"), "Credits carry the fan-project disclaimer")
	_check(ct.contains("Gale Force Nine") and ct.contains("Avalon Hill"), "Credits name the board game's publishers")
	_check(ct.contains("Godot Engine"), "Credits name Godot")
	var lt: String = credits.get_tab_text("Licenses")
	_check(lt.contains(Engine.get_license_text().strip_edges().split("\n")[0]), "Licenses include Godot's license text")
	_check(lt.contains("Godot Engine contributors") and lt.contains("godot-cpp"), "Licenses include godot-cpp's notice")
	_check(lt.contains("Niels Lohmann"), "Licenses include nlohmann/json's notice")
	var components: Array = Engine.get_copyright_info()
	_check(components.size() > 0 and lt.contains(str(components[0].name)), "Licenses list Godot's bundled components")
	return true

func _grid_first_column(grid: GridContainer) -> Array:
	var out := []
	for i in range(0, grid.get_child_count(), 2):
		out.append((grid.get_child(i) as Label).text)
	return out

func _check(cond: bool, what: String) -> void:
	_checks += 1
	if not cond:
		_failures += 1
		printerr("  FAIL: ", what, " (screen: ", router.current_id, ")")

func _wait_for(id: String, max_frames := 60) -> bool:
	for i in max_frames:
		if router.current_id == id and current_scene != null and current_scene.is_node_ready():
			return true
		await process_frame
	return router.current_id == id

func _press_action(action: String) -> void:
	var ev := InputEventAction.new()
	ev.action = action
	ev.pressed = true
	root.push_input(ev)
	await process_frame
