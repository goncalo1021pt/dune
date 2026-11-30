extends SceneTree

# Headless tests for the startup flow (#43): boot -> splash -> intro -> next.
#   godot --headless --path godot -s res://tests/boot_flow_test.gd

var _failures := 0
var _checks := 0
var router: Node

func _initialize() -> void:
	_run()

func _run() -> void:
	await process_frame   # autoloads join the tree after _initialize
	router = root.get_node("Router")
	router.transitions_enabled = false
	router.clear_history()
	# _flow returns true at its very end; a script error inside it aborts it
	# early (returning null), which must count as a failure.
	_check(await _flow() == true, "boot flow tests ran to completion")
	Engine.time_scale = 1.0
	print("boot_flow_test: %d checks, %d failed" % [_checks, _failures])
	print("PASS" if _failures == 0 else "FAIL")
	quit(0 if _failures == 0 else 1)

func _flow() -> Variant:

	var Boot = load("res://scenes/boot/boot.gd")
	_check(Boot.check_environment() == "", "boot environment check passes (DuneSession loaded)")

	# The intro targets the main menu once it exists, else the game screen.
	var after_intro := "main_menu" if router.has_screen("main_menu") else "game"

	# Boot hands over to the splash on its own.
	router.go("boot", {}, false)
	_check(await _wait_for("splash", 60), "boot routes to splash")

	# Any key skips the splash, then the intro.
	await _press_key()
	_check(await _wait_for("intro", 30), "key press skips splash -> intro")
	await _press_key()
	_check(await _wait_for(after_intro, 30), "key press skips intro -> " + after_intro)
	_check(router.history_ids().is_empty(), "splash/intro leave no back history")

	# A mouse click skips too.
	router.go("splash", {}, false)
	await _wait_for("splash", 30)
	await _click()
	_check(await _wait_for("intro", 30), "click skips splash")

	# Esc skips (it must not try to go 'back' from the splash).
	router.go("splash", {}, false)
	await _wait_for("splash", 30)
	await _press_cancel()
	_check(await _wait_for("intro", 30), "Esc skips splash instead of going back")

	# Left alone, both screens advance by themselves.
	Engine.time_scale = 10.0
	router.go("splash", {}, false)
	await _wait_for("splash", 30)
	_check(await _wait_for("intro", 3000), "splash advances by itself")
	_check(await _wait_for(after_intro, 6000), "intro advances by itself")
	Engine.time_scale = 1.0
	return true

func _check(cond: bool, what: String) -> void:
	_checks += 1
	if not cond:
		_failures += 1
		printerr("  FAIL: ", what, " (current screen: ", router.current_id, ")")

# Waits up to `max_frames` for the Router to show screen `id`.
func _wait_for(id: String, max_frames: int) -> bool:
	for i in max_frames:
		if router.current_id == id and current_scene != null and current_scene.is_node_ready():
			return true
		await process_frame
	return router.current_id == id

func _press_key() -> void:
	var ev := InputEventKey.new()
	ev.keycode = KEY_SPACE
	ev.pressed = true
	root.push_input(ev)
	await process_frame

func _click() -> void:
	var ev := InputEventMouseButton.new()
	ev.button_index = MOUSE_BUTTON_LEFT
	ev.pressed = true
	ev.position = Vector2(10, 10)
	root.push_input(ev)
	await process_frame

func _press_cancel() -> void:
	var ev := InputEventAction.new()
	ev.action = "ui_cancel"
	ev.pressed = true
	root.push_input(ev)
	await process_frame
