extends Control

# Boot: the project's main scene. No visuals unless something is wrong.
# Settings are already loaded and applied by the Settings autoload; this
# checks that the engine bridge loaded and hands over to the splash.

const NEXT := "splash"

@onready var _error_box: Control = $Error
@onready var _error_text: Label = $Error/Box/Text
@onready var _quit: Button = $Error/Box/Quit

func _ready() -> void:
	_error_box.visible = false
	_quit.pressed.connect(func(): get_tree().quit(1))

	var problem := check_environment()
	if not problem.is_empty():
		_show_error(problem)
		return
	# Deferred so the Router finishes registering this scene as current first.
	Router.go.call_deferred(NEXT, {}, false)

## Returns "" when the game can run, or a message for the player.
static func check_environment() -> String:
	if not ClassDB.class_exists("DuneSession"):
		return ("The game engine library did not load.\n\n"
			+ "If you are running from source, build it with `make godot-ext` "
			+ "and restart.")
	return ""

func _show_error(message: String) -> void:
	_error_text.text = message
	_error_box.visible = true
	_quit.grab_focus()

# Nothing to go back to from boot.
func on_back_requested() -> bool:
	return true
