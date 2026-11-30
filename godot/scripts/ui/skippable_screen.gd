extends Control
class_name SkippableScreen

# Base for timed, non-interactive screens (splash, intro): any key, mouse
# button or gamepad button skips ahead, and so does Esc. Subclasses call
# finish() when their animation ends; finish() is safe to call twice.

## Screen to show next. Falls back along the list to the first one the
## Router knows, so the intro can target the main menu before it exists.
@export var next_screens: PackedStringArray = []

var _finished := false

# _input, not _unhandled_input: the screen's own Control root would otherwise
# swallow mouse clicks before an unhandled-input handler sees them.
func _input(event: InputEvent) -> void:
	# The fullscreen shortcut (F11 / Alt+Enter) is not a skip.
	if Settings.is_fullscreen_toggle(event):
		return
	var pressed := false
	if event is InputEventKey:
		pressed = event.pressed and not event.echo
	elif event is InputEventMouseButton or event is InputEventJoypadButton:
		pressed = event.pressed
	if pressed:
		get_viewport().set_input_as_handled()
		finish()

# Esc reaches the Router first as ui_cancel; treat it as "skip", not "back".
func on_back_requested() -> bool:
	finish()
	return true

func finish() -> void:
	if _finished:
		return
	_finished = true
	for id in next_screens:
		if Router.has_screen(id):
			# Splash and intro never belong in the back stack.
			Router.go(id, {}, false)
			return
	push_error("%s: none of %s is a registered screen" % [name, next_screens])
