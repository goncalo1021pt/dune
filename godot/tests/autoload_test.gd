extends SceneTree

# Headless tests for the Settings and Router autoloads (#42).
#   godot --headless --path godot -s res://tests/autoload_test.gd
# Exits 0 when every check passes, 1 otherwise. Runs as part of
# `make godot-test` (and therefore CI).

const TEST_CFG := "user://test_settings.cfg"
const SCREEN_A := "res://tests/fixtures/screen_a.tscn"
const SCREEN_B := "res://tests/fixtures/screen_b.tscn"

var _failures := 0
var _checks := 0
var settings: Node
var router: Node

func _initialize() -> void:
	settings = root.get_node("Settings")
	router = root.get_node("Router")
	_run()

func _run() -> void:
	# Autoloads are added to the tree after _initialize; wait for them.
	await process_frame
	# Each section returns true at its very end; a script error inside one
	# aborts it early (returning null), which must count as a failure.
	_check(_test_settings() == true, "settings tests ran to completion")
	_check(await _test_router() == true, "router tests ran to completion")
	settings.load_from(settings.DEFAULT_PATH)   # don't leave it on the scratch file
	DirAccess.remove_absolute(ProjectSettings.globalize_path(TEST_CFG))
	print("autoload_test: %d checks, %d failed" % [_checks, _failures])
	print("PASS" if _failures == 0 else "FAIL")
	quit(0 if _failures == 0 else 1)

func _check(cond: bool, what: String) -> void:
	_checks += 1
	if not cond:
		_failures += 1
		printerr("  FAIL: ", what)

# --- Settings ---

func _test_settings() -> Variant:
	DirAccess.remove_absolute(ProjectSettings.globalize_path(TEST_CFG))
	settings.load_from(TEST_CFG)

	_check(settings.get_value("audio", "music") == 0.8, "default music volume is 0.8")
	_check(settings.get_value("display", "fullscreen") == true, "default fullscreen is true (start fullscreen)")
	_check(settings.get_value("ui", "skin") == "", "default skin is empty")

	var seen := []
	var cb := func(s, k, v): seen.append([s, k, v])
	settings.setting_changed.connect(cb)
	settings.set_value("audio", "music", 0.3)
	settings.setting_changed.disconnect(cb)
	_check(seen == [["audio", "music", 0.3]], "set_value emits setting_changed once")
	_check(is_equal_approx(settings.get_value("audio", "music"), 0.3), "set_value is readable")

	var disk := ConfigFile.new()
	_check(disk.load(TEST_CFG) == OK, "set_value saves the file")
	_check(is_equal_approx(disk.get_value("audio", "music", -1.0), 0.3), "saved value is on disk")

	var bus := AudioServer.get_bus_index("Music")
	_check(bus >= 0, "Music bus exists (default_bus_layout.tres)")
	_check(AudioServer.get_bus_index("SFX") >= 0, "SFX bus exists")
	if bus >= 0:
		_check(is_equal_approx(AudioServer.get_bus_volume_db(bus), linear_to_db(0.3)), "music volume applied to bus")

	# A hand-edited file with the wrong type falls back to the default.
	disk.set_value("display", "fullscreen", "yes please")
	disk.save(TEST_CFG)
	settings.load_from(TEST_CFG)
	_check(settings.get_value("display", "fullscreen") == true, "wrong-typed value reads as default")
	_check(is_equal_approx(settings.get_value("audio", "music"), 0.3), "other values survive a reload")

	# The [ui] skin key written before this autoload existed still reads.
	settings.set_value("ui", "skin", "res://assets/skins/gf9art-zimmer.json")
	settings.load_from(TEST_CFG)
	_check(settings.get_value("ui", "skin") == "res://assets/skins/gf9art-zimmer.json", "ui/skin persists")

	# Fullscreen shortcut detection: F11 and Alt+Enter, not plain Enter.
	_check(settings.is_fullscreen_toggle(_key(KEY_F11)), "F11 toggles fullscreen")
	_check(settings.is_fullscreen_toggle(_key(KEY_ENTER, true)), "Alt+Enter toggles fullscreen")
	_check(not settings.is_fullscreen_toggle(_key(KEY_ENTER)), "plain Enter does not")
	var echo := _key(KEY_F11)
	echo.echo = true
	_check(not settings.is_fullscreen_toggle(echo), "held-key repeats do not")

	settings.reset_to_defaults()
	_check(settings.get_value("audio", "music") == 0.8, "reset_to_defaults restores defaults")
	return true

# --- Router ---

func _test_router() -> Variant:
	router.transitions_enabled = false
	router.register("a", SCREEN_A)
	router.register("b", SCREEN_B)
	router.clear_history()

	print("  (an 'unknown screen' ERROR below is expected)")
	_check(not await router.go("does-not-exist"), "unknown screen is refused")

	_check(await router.go("a", {"from": "test"}), "go(a) succeeds")
	_check(router.current_id == "a", "current_id is a")
	var a = current_scene
	_check(a != null and a.name == "ScreenA", "screen a is the current scene")
	_check(a.params_seen_in_ready == {"from": "test"}, "params arrive before _ready")

	await router.go("b", {"x": 1})
	_check(router.current_id == "b", "current_id is b")
	_check(router.history_ids() == ["a"], "a was pushed to history")
	await process_frame
	_check(not is_instance_valid(a), "previous screen is freed")

	_check(await router.back(), "back() succeeds")
	_check(router.current_id == "a", "back returns to a")
	_check(current_scene.received_params == {"from": "test"}, "back restores a's params")
	_check(router.history_ids().is_empty(), "history is empty after back")
	_check(not await router.back(), "back() with empty history returns false")

	await router.go("b", {}, false)
	_check(router.history_ids().is_empty(), "go(..., false) does not add history")

	# Esc / ui_cancel goes back...
	await router.go("a")          # history: [b]
	await _press_cancel()
	await _settle()
	_check(router.current_id == "b", "ui_cancel goes back")

	# ...unless the screen handles it.
	await router.go("a")          # history: [b]
	current_scene.intercept_back = true
	await _press_cancel()
	await _settle()
	_check(router.current_id == "a", "on_back_requested() == true keeps the screen")
	_check(current_scene.back_requests == 1, "on_back_requested() was asked once")

	# With transitions on, the fade ends fully transparent and click-through.
	router.transitions_enabled = true
	await router.go("b")
	_check(router.current_id == "b", "go() with fade switches screens")
	_check(router._fade_rect.color.a == 0.0, "fade ends transparent")
	_check(router._fade_rect.mouse_filter == Control.MOUSE_FILTER_IGNORE, "fade lets clicks through afterwards")

	# A go() made while a fade is running is queued, not dropped (a screen
	# that routes from its own _ready while fading in).
	router.go("a")                        # starts fading; router is busy
	_check(router._busy, "router is busy during a fade")
	_check(await router.go("b", {"queued": true}), "go() during a fade is accepted")
	for i in 120:
		if router.current_id == "b" and not router._busy:
			break
		await process_frame
	_check(router.current_id == "b", "queued go() runs after the fade")
	_check(current_scene.received_params == {"queued": true}, "queued go() keeps its params")
	router.transitions_enabled = false
	return true

func _press_cancel() -> void:
	var ev := InputEventAction.new()
	ev.action = "ui_cancel"
	ev.pressed = true
	root.push_input(ev)
	await process_frame

func _settle() -> void:
	for i in 3:
		await process_frame

func _key(code: Key, alt := false) -> InputEventKey:
	var ev := InputEventKey.new()
	ev.keycode = code
	ev.alt_pressed = alt
	ev.pressed = true
	return ev
