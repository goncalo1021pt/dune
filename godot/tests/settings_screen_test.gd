extends SceneTree

# Headless tests for the Settings screen (#46).
#   godot --headless --path godot -s res://tests/settings_screen_test.gd
# Works on a scratch settings file, never the player's real one.

const TEST_CFG := "user://test_settings_screen.cfg"

var _failures := 0
var _checks := 0
var router: Node
var settings: Node

func _initialize() -> void:
	_run()

func _run() -> void:
	await process_frame   # autoloads join the tree after _initialize
	router = root.get_node("Router")
	settings = root.get_node("Settings")
	router.transitions_enabled = false
	DirAccess.remove_absolute(ProjectSettings.globalize_path(TEST_CFG))
	settings.load_from(TEST_CFG)
	# _test returns true at its very end; a script error inside it aborts it
	# early (returning null), which must count as a failure.
	_check(await _test() == true, "settings screen tests ran to completion")
	settings.load_from(settings.DEFAULT_PATH)
	DirAccess.remove_absolute(ProjectSettings.globalize_path(TEST_CFG))
	print("settings_screen_test: %d checks, %d failed" % [_checks, _failures])
	print("PASS" if _failures == 0 else "FAIL")
	quit(0 if _failures == 0 else 1)

func _test() -> Variant:
	# The main menu's Settings entry lights up now that the screen exists.
	_check(router.has_screen("settings"), "settings is a registered screen")
	router.go("main_menu", {}, false)
	await _wait_for("main_menu")
	var entry: Button = current_scene.get_button("settings")
	_check(not entry.disabled, "main menu Settings entry is enabled")
	entry.pressed.emit()
	_check(await _wait_for("settings"), "Settings entry opens the settings screen")
	_check(router.history_ids() == ["main_menu"], "menu is in the back stack")

	var screen = current_scene
	var tabs: TabContainer = screen.get_node("Panel/Box/Tabs")
	var titles := []
	for i in tabs.get_tab_count():
		titles.append(tabs.get_tab_title(i))
	_check(titles == ["Display", "Audio", "Gameplay", "Controls"], "tabs: %s" % [titles])

	# Controls write through to Settings.
	var mode: OptionButton = screen.get_control("display/fullscreen")
	_check(mode.selected == 0, "window mode shows Fullscreen by default")
	_select(mode, 1)
	_check(settings.get_value("display", "fullscreen") == false, "choosing Windowed saves fullscreen=false")
	_select(mode, 0)
	_check(settings.get_value("display", "fullscreen") == true, "choosing Fullscreen saves fullscreen=true")

	var vsync: CheckButton = screen.get_control("display/vsync")
	vsync.button_pressed = false
	_check(settings.get_value("display", "vsync") == false, "VSync toggle saves")

	var counts: CheckButton = screen.get_control("ui/show_opponent_counts")
	_check(counts != null and counts.button_pressed == false, "opponents' counts are hidden by default (the rules)")
	counts.button_pressed = true
	_check(settings.get_value("ui", "show_opponent_counts") == true, "the opponents' counts toggle saves")

	var ui_scale: HSlider = screen.get_control("display/ui_scale")
	_check(is_equal_approx(ui_scale.min_value, settings.UI_SCALE_MIN) and is_equal_approx(ui_scale.max_value, settings.UI_SCALE_MAX),
		"UI scale slider uses the allowed range")
	ui_scale.value = 1.1
	_check(is_equal_approx(settings.get_value("display", "ui_scale"), 1.1), "UI scale slider saves")

	var music: HSlider = screen.get_control("audio/music")
	music.value = 0.3
	_check(is_equal_approx(settings.get_value("audio", "music"), 0.3), "music slider saves")
	var bus := AudioServer.get_bus_index("Music")
	_check(is_equal_approx(AudioServer.get_bus_volume_db(bus), linear_to_db(0.3)), "music slider sets the bus volume")

	var skin: OptionButton = screen.get_control("ui/skin")
	_select(skin, 0)
	_check(settings.get_value("ui", "skin") == "<none>", "choosing Procedural map saves <none>")

	# Outside changes show up on the screen (no stale controls).
	settings.set_value("display", "fullscreen", false)
	_check(mode.selected == 1, "screen follows a fullscreen change made elsewhere")
	await _press_key(KEY_F11)
	_check(settings.get_value("display", "fullscreen") == true, "F11 toggles fullscreen")
	_check(mode.selected == 0, "screen follows F11")

	# Values survive a reload from disk.
	settings.load_from(TEST_CFG)
	_check(is_equal_approx(settings.get_value("audio", "music"), 0.3), "music volume persisted")
	_check(settings.get_value("ui", "skin") == "<none>", "skin choice persisted")

	# Reset restores defaults, on disk and on screen.
	screen.get_node("Panel/Box/Footer/Reset").pressed.emit()
	_check(settings.get_value("audio", "music") == 0.8, "reset restores the default music volume")
	_check(is_equal_approx(music.value, 0.8), "reset updates the slider")
	_check(vsync.button_pressed == true, "reset updates the VSync toggle")

	# Back and Esc both return to the menu.
	screen.get_node("Panel/Box/Footer/Back").pressed.emit()
	_check(await _wait_for("main_menu"), "Back returns to the main menu")
	current_scene.get_button("settings").pressed.emit()
	await _wait_for("settings")
	await _press_action("ui_cancel")
	_check(await _wait_for("main_menu"), "Esc returns to the main menu")

	# Opened with no history (e.g. directly), Back still lands on the menu.
	router.go("settings", {}, false)
	await _wait_for("settings")
	router.clear_history()
	current_scene.get_node("Panel/Box/Footer/Back").pressed.emit()
	_check(await _wait_for("main_menu"), "Back with no history goes to the main menu")
	return true

func _select(o: OptionButton, i: int) -> void:
	o.select(i)
	o.item_selected.emit(i)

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

func _press_key(code: Key) -> void:
	var ev := InputEventKey.new()
	ev.keycode = code
	ev.pressed = true
	root.push_input(ev)
	await process_frame

func _press_action(action: String) -> void:
	var ev := InputEventAction.new()
	ev.action = action
	ev.pressed = true
	root.push_input(ev)
	await process_frame
