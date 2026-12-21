extends Control

# Settings screen: Display, Audio, Gameplay, Controls. Every control reads and
# writes the Settings autoload, which saves and applies immediately, so there
# is no Apply button. Controls stay in sync with outside changes too (e.g.
# F11 toggling fullscreen while this screen is open).
#
# Built to be reusable as an overlay later (the pause menu, #45): it only
# talks to Settings and calls `close()` when done.

const DuneSkin := preload("res://scripts/dune_skin.gd")
const Pacing := preload("res://scripts/game/pacing.gd")
const ControlsInfo := preload("res://scripts/ui/controls_info.gd")

const MUTED := Color(0.561, 0.529, 0.471)
const ROW_LABEL_WIDTH := 340.0
const ROW_CONTROL_WIDTH := 460.0

## What the Back button / Esc does. Defaults to Router.back(); an overlay can
## replace it.
## Board highlight speeds: [setting value, label].
const HIGHLIGHT_SPEEDS := [["normal", "Normal"], ["fast", "Fast"], ["off", "Off"]]

var close_handler: Callable = func():
	if not await Router.back():
		Router.go("main_menu", {}, false)

var _controls: Dictionary = {}   # "section/key" -> Control
var _skin_paths: Array[String] = []
var _scale_dragging := false

@onready var _tabs: TabContainer = $Panel/Box/Tabs
@onready var _back: Button = $Panel/Box/Footer/Back
@onready var _reset: Button = $Panel/Box/Footer/Reset

func _ready() -> void:
	_build_display()
	_build_audio()
	_build_gameplay()
	_build_controls()
	_back.pressed.connect(close)
	_reset.pressed.connect(_on_reset)
	Settings.setting_changed.connect(_on_setting_changed)
	_refresh()
	_tabs.get_tab_bar().grab_focus.call_deferred()

func close() -> void:
	close_handler.call()

## The control bound to Settings key "section/key" (tests, overlays).
func get_control(path: String) -> Control:
	return _controls.get(path)

# --- Tabs ---

func _build_display() -> void:
	var grid := _new_tab("Display")
	var mode := OptionButton.new()
	mode.add_item("Fullscreen", 0)
	mode.add_item("Windowed", 1)
	mode.item_selected.connect(func(i): Settings.set_value("display", "fullscreen", i == 0))
	_row(grid, "Window mode", mode, "display/fullscreen",
		"F11 or Alt+Enter switches at any time.")

	var vsync := CheckButton.new()
	vsync.text = "On"
	vsync.toggled.connect(func(on): Settings.set_value("display", "vsync", on))
	_row(grid, "VSync", vsync, "display/vsync")

	var scale := _slider(Settings.UI_SCALE_MIN, Settings.UI_SCALE_MAX, 0.05)
	# Rescaling the UI while the slider is being dragged would move the slider
	# under the mouse, so the value is committed when the drag ends.
	scale.drag_started.connect(func(): _scale_dragging = true)
	scale.drag_ended.connect(func(_changed):
		_scale_dragging = false
		Settings.set_value("display", "ui_scale", snappedf(scale.value, 0.05)))
	scale.value_changed.connect(func(v):
		_set_value_label(scale, "%d%%" % roundi(v * 100.0))
		if not _scale_dragging:
			Settings.set_value("display", "ui_scale", snappedf(v, 0.05)))
	_row(grid, "UI scale", _with_value_label(scale), "display/ui_scale",
		"Makes text and buttons bigger or smaller.")

func _build_audio() -> void:
	var grid := _new_tab("Audio")
	for key in ["master", "music", "sfx"]:
		var s := _slider(0.0, 1.0, 0.05)
		s.value_changed.connect(func(v):
			_set_value_label(s, "%d%%" % roundi(v * 100.0))
			Settings.set_value("audio", key, snappedf(v, 0.05)))
		var label: String = {"master": "Master volume", "music": "Music", "sfx": "Sound effects"}[key]
		_row(grid, label, _with_value_label(s), "audio/" + key)
	_note(grid, "Music and sound effects arrive in a later update; these settings are kept for them.")

func _build_gameplay() -> void:
	var grid := _new_tab("Gameplay")
	var skin := OptionButton.new()
	skin.add_item("Procedural map")
	_skin_paths = DuneSkin.list_skin_files()
	for p in _skin_paths:
		skin.add_item(p.get_file().get_basename())
	skin.item_selected.connect(func(i):
		Settings.set_value("ui", "skin", "<none>" if i == 0 else _skin_paths[i - 1]))
	_row(grid, "Board skin", skin, "ui/skin",
		"Board art for the map, menu and intro. Install more with tools/skin_import.py.")

	var speed := OptionButton.new()
	for item in Pacing.SPEEDS:
		speed.add_item(item[1])
	speed.item_selected.connect(func(i): Settings.set_value("game", "speed", Pacing.SPEEDS[i][0]))
	_row(grid, "Game speed", speed, "game/speed",
		"How long each action stays on screen. Instant runs straight to your next decision.")

	var reaction := OptionButton.new()
	for item in Pacing.REACTION_TIMES:
		reaction.add_item(item[1])
	reaction.item_selected.connect(func(i): Settings.set_value("game", "reaction_time", Pacing.REACTION_TIMES[i][0]))
	_row(grid, "Reaction time", reaction, "game/reaction_time",
		"How long you have to press React when a card of yours could be played.")

	var highlights := OptionButton.new()
	for item in HIGHLIGHT_SPEEDS:
		highlights.add_item(item[1])
	highlights.item_selected.connect(func(i): Settings.set_value("ui", "board_highlights", HIGHLIGHT_SPEEDS[i][0]))
	_row(grid, "Board highlights", highlights, "ui/board_highlights",
		"Shows shipments, moves, battles, spice and the storm on the board as they happen.")

	var counts := CheckButton.new()
	counts.text = "Show"
	counts.toggled.connect(func(on): Settings.set_value("ui", "show_opponent_counts", on))
	_row(grid, "Opponents' spice and hand sizes", counts, "ui/show_opponent_counts",
		"Off follows the rules: spice stays behind each shield, and hand sizes show only during Bidding.")

func _build_controls() -> void:
	var grid := _new_tab("Controls")
	for b in ControlsInfo.BINDINGS:
		var key := Label.new()
		key.text = b[1]
		_row(grid, b[0], key, "")
	_note(grid, "Rebinding comes later.")

# --- Row helpers ---

func _new_tab(title: String) -> GridContainer:
	var margin := MarginContainer.new()
	margin.name = title
	for side in ["left", "top", "right", "bottom"]:
		margin.add_theme_constant_override("margin_" + side, 28)
	var grid := GridContainer.new()
	grid.columns = 2
	grid.add_theme_constant_override("h_separation", 32)
	grid.add_theme_constant_override("v_separation", 22)
	margin.add_child(grid)
	_tabs.add_child(margin)
	return grid

func _row(grid: GridContainer, label_text: String, control: Control, path: String, hint := "") -> void:
	var label := Label.new()
	label.text = label_text
	label.custom_minimum_size.x = ROW_LABEL_WIDTH
	label.size_flags_vertical = Control.SIZE_SHRINK_CENTER
	grid.add_child(label)
	var cell := VBoxContainer.new()
	cell.custom_minimum_size.x = ROW_CONTROL_WIDTH
	cell.add_child(control)
	if not hint.is_empty():
		var h := Label.new()
		h.text = hint
		h.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
		h.add_theme_font_size_override("font_size", 16)
		h.add_theme_color_override("font_color", MUTED)
		cell.add_child(h)
	grid.add_child(cell)
	if not path.is_empty():
		# Register the actual input (the slider inside a value-label row).
		_controls[path] = control.get_meta("input") if control.has_meta("input") else control

func _note(grid: GridContainer, text: String) -> void:
	grid.add_child(Control.new())
	var n := Label.new()
	n.text = text
	n.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	n.custom_minimum_size.x = ROW_CONTROL_WIDTH
	n.add_theme_font_size_override("font_size", 16)
	n.add_theme_color_override("font_color", MUTED)
	grid.add_child(n)

func _slider(lo: float, hi: float, step: float) -> HSlider:
	var s := HSlider.new()
	s.min_value = lo
	s.max_value = hi
	s.step = step
	s.custom_minimum_size = Vector2(360, 32)
	s.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	s.size_flags_vertical = Control.SIZE_SHRINK_CENTER
	return s

func _with_value_label(s: HSlider) -> HBoxContainer:
	var row := HBoxContainer.new()
	row.add_theme_constant_override("separation", 16)
	row.add_child(s)
	var v := Label.new()
	v.custom_minimum_size.x = 72
	v.horizontal_alignment = HORIZONTAL_ALIGNMENT_RIGHT
	row.add_child(v)
	s.set_meta("value_label", v)
	row.set_meta("input", s)
	return row

func _set_value_label(s: HSlider, text: String) -> void:
	if s.has_meta("value_label"):
		(s.get_meta("value_label") as Label).text = text

# --- Sync with Settings ---

func _on_setting_changed(_section: String, _key: String, _value: Variant) -> void:
	_refresh()

## Pushes the stored values into the controls without re-triggering them.
func _refresh() -> void:
	for path in _controls:
		var parts: PackedStringArray = path.split("/")
		var v: Variant = Settings.get_value(parts[0], parts[1])
		var c: Control = _controls[path]
		c.set_block_signals(true)
		match path:
			"display/fullscreen":
				(c as OptionButton).select(0 if v else 1)
			"display/vsync", "ui/show_opponent_counts":
				(c as CheckButton).button_pressed = v
			"ui/board_highlights", "game/speed", "game/reaction_time":
				var choices: Array = {"game/speed": Pacing.SPEEDS, "game/reaction_time": Pacing.REACTION_TIMES}.get(path, HIGHLIGHT_SPEEDS)
				var i := 0
				for k in choices.size():
					if str(choices[k][0]) == str(v):
						i = k
				(c as OptionButton).select(i)
			"ui/skin":
				var i := 0
				if str(v) == "<none>":
					i = 0
				elif _skin_paths.has(str(v)):
					i = _skin_paths.find(str(v)) + 1
				elif not _skin_paths.is_empty():
					i = 1   # "" = first installed skin, like the game does
				(c as OptionButton).select(i)
			_:
				if c is HSlider:
					(c as HSlider).value = float(v)
					_set_value_label(c, "%d%%" % roundi(float(v) * 100.0))
		c.set_block_signals(false)

func _on_reset() -> void:
	Settings.reset_to_defaults()
	_refresh()
