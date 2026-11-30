extends SceneTree

# Headless tests for the main menu (#44).
#   godot --headless --path godot -s res://tests/main_menu_test.gd

const STAND_IN := "res://tests/fixtures/screen_a.tscn"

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
	_check(await _test() == true, "main menu tests ran to completion")
	print("main_menu_test: %d checks, %d failed" % [_checks, _failures])
	print("PASS" if _failures == 0 else "FAIL")
	quit(0 if _failures == 0 else 1)

func _test() -> Variant:
	var MainMenu = load("res://scenes/menus/main_menu.gd")
	_check(router.has_screen("main_menu"), "main_menu is a registered screen")

	await _open_menu()
	var menu = current_scene

	# One button per entry, in ENTRIES order.
	var ids: Array = MainMenu.ENTRIES.map(func(e): return e.id)
	var buttons: Array = menu.get_node("Column/Entries").get_children() \
		.filter(func(n): return n is Button).map(func(b): return String(b.name))
	_check(buttons == ids, "one button per entry, in order (%s)" % [buttons])

	# Availability follows the Router: an entry is enabled iff it has an action
	# or one of its targets is registered. Stays true as screens get added.
	for entry in MainMenu.ENTRIES:
		var b: Button = menu.get_button(entry.id)
		var available: bool = MainMenu.is_available(entry)
		_check(b.disabled == not available, "%s: disabled matches availability" % entry.id)
		if not available:
			_check(b.focus_mode == Control.FOCUS_NONE, "%s: unavailable entry is skipped by focus" % entry.id)
			_check(not b.tooltip_text.is_empty(), "%s: unavailable entry explains itself" % entry.id)
	_check(not menu.get_button("local").disabled, "Local Game is available")
	_check(not menu.get_button("quit").disabled, "Quit is available")

	# The first available entry has keyboard focus.
	_check(root.gui_get_focus_owner() == menu.get_button("local"), "Local Game starts focused")

	# Down arrow skips disabled entries.
	var expected_next: Button = null
	var after_local := false
	for entry in MainMenu.ENTRIES:
		if after_local and MainMenu.is_available(entry):
			expected_next = menu.get_button(entry.id)
			break
		after_local = after_local or entry.id == "local"
	await _press_action("ui_down")
	_check(root.gui_get_focus_owner() == expected_next,
		"ui_down moves to the next available entry (%s)" % expected_next.name)

	# Esc on the menu goes nowhere.
	await _press_action("ui_cancel")
	_check(router.current_id == "main_menu", "Esc on the main menu stays put")

	# An entry lights up by itself once its screen is registered.
	var had_online: bool = router.has_screen("online")
	if not had_online:
		router.register("online", STAND_IN)
	await _open_menu()
	menu = current_scene
	_check(not menu.get_button("online").disabled, "online enables once its screen exists")
	menu.get_button("online").pressed.emit()
	_check(await _wait_for("online"), "pressing Online opens its screen")
	_check(router.history_ids() == ["main_menu"], "the menu is in the back stack")
	await _press_action("ui_cancel")
	_check(await _wait_for("main_menu"), "Esc returns to the menu")
	if not had_online:
		router.unregister("online")

	# Local Game -> game screen (until Game Setup exists), and back.
	menu = current_scene
	var local_target: String = MainMenu.target_for(MainMenu.ENTRIES.filter(func(e): return e.id == "local")[0])
	menu.get_button("local").pressed.emit()
	_check(await _wait_for(local_target), "Local Game opens " + local_target)
	if local_target == "game":
		# Mid-game Esc is swallowed (pause overlay comes in #45)...
		current_scene._interactive_running = true
		await _press_action("ui_cancel")
		await _frames(3)
		_check(router.current_id == "game", "Esc during a running game is ignored")
		current_scene._interactive_running = false
		# ...but with no game running it goes back to the menu.
		await _press_action("ui_cancel")
		_check(await _wait_for("main_menu"), "Esc from an idle game screen returns to the menu")
		_check(router.history_ids().is_empty(), "the menu clears the back stack")

	# Quit goes through the (replaceable) quit handler.
	await _open_menu()
	var quit_called := [false]
	current_scene.quit_handler = func(): quit_called[0] = true
	current_scene.get_button("quit").pressed.emit()
	_check(quit_called[0], "Quit calls the quit handler")
	return true

func _check(cond: bool, what: String) -> void:
	_checks += 1
	if not cond:
		_failures += 1
		printerr("  FAIL: ", what, " (screen: ", router.current_id, ")")

func _open_menu() -> void:
	router.go("main_menu", {}, false)
	await _wait_for("main_menu")
	await _frames(2)   # let the deferred focus land

func _wait_for(id: String, max_frames := 60) -> bool:
	for i in max_frames:
		if router.current_id == id and current_scene != null and current_scene.is_node_ready():
			return true
		await process_frame
	return router.current_id == id

func _frames(n: int) -> void:
	for i in n:
		await process_frame

func _press_action(action: String) -> void:
	var ev := InputEventAction.new()
	ev.action = action
	ev.pressed = true
	root.push_input(ev)
	await process_frame
