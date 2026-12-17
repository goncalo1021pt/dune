extends HBoxContainer

# The game's clock and its controls (#152), in the side panel: Pause / Resume,
# Next (end the moment on screen now) and Skip ahead (to your next decision).
#
#   await pace.wait(seconds)     how long the current moment stays on screen
#   pace.running_ahead()         true: don't show moments one by one
#   pace.arrived()               a question is on screen: skipping ahead ends
#
# The clock stands still while the game is paused and while a card is open in
# the Inspector.

const Pacing := preload("res://scripts/game/pacing.gd")

## Held by the Pause button.
var held := false
## Tests speed the clock up with this.
var time_scale := 1.0

var _ahead := false
var _next := false
var _waiting := false
var _hold: Button
var _next_button: Button
var _skip: Button

func _ready() -> void:
	add_theme_constant_override("separation", 8)
	_hold = _button("Pause", "Stop after the current action (P)")
	_hold.pressed.connect(toggle_hold)
	_next_button = _button("Next", "On to the next action (Space)")
	_next_button.pressed.connect(next)
	_skip = _button("Skip ahead", "Play on until your next decision (N)")
	_skip.pressed.connect(skip_ahead)
	_refresh()

## Where "Skip ahead" goes: your next decision, or the end when watching.
func set_watching(watching: bool) -> void:
	_skip.text = "Skip to the end" if watching else "Skip ahead"
	_skip.tooltip_text = "Play on until the game ends (N)" if watching else "Play on until your next decision (N)"

func running_ahead() -> bool:
	return _ahead or is_inf(Pacing.speed(str(Settings.get_value("game", "speed"))))

func wait(seconds: float) -> void:
	_waiting = true
	_next = false
	_refresh()
	var left := seconds
	while left > 0.0 and not _next and not running_ahead():
		await get_tree().process_frame
		if not is_inside_tree():
			return
		if held or get_tree().paused or Inspector.is_open():
			continue
		left -= get_process_delta_time() * Pacing.speed(str(Settings.get_value("game", "speed"))) * time_scale
	_waiting = false

func arrived() -> void:
	_ahead = false
	_refresh()

func toggle_hold() -> void:
	held = not held
	_refresh()

func next() -> void:
	_next = true

func skip_ahead() -> void:
	held = false
	_ahead = true
	_refresh()

func _refresh() -> void:
	if _hold == null:
		return
	_hold.text = "Resume" if held else "Pause"
	_next_button.disabled = not _waiting
	_skip.disabled = not _waiting

func _input(event: InputEvent) -> void:
	if not _waiting or not is_visible_in_tree() or get_tree().paused or Inspector.is_open():
		return
	if not (event is InputEventKey) or not event.pressed or event.echo:
		return
	match event.keycode:
		KEY_SPACE:
			next()
		KEY_P:
			toggle_hold()
		KEY_N:
			skip_ahead()
		_:
			return
	get_viewport().set_input_as_handled()

func _button(text: String, tip: String) -> Button:
	var b := Button.new()
	b.text = text
	b.tooltip_text = tip
	b.focus_mode = Control.FOCUS_NONE   # Enter and Space never press these by accident
	b.custom_minimum_size.y = 40
	b.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	add_child(b)
	return b
