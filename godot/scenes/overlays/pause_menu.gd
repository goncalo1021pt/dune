extends Control

# Pause overlay for the game screen: Resume, Settings, Quit to menu.
# While open the scene tree is paused, so the game loop (which awaits frames)
# stops; this node runs with PROCESS_MODE_ALWAYS. Settings opens the real
# Settings screen on top, closing back to this panel.
#
# The owning screen routes Esc here via handle_back() and listens for
# quit_requested to tear the game down.

signal quit_requested

const SettingsScreen := preload("res://scenes/menus/settings_screen.tscn")

var _settings: Control = null

@onready var _panel: Control = $Center
@onready var _resume: Button = $Center/Panel/Box/Resume
@onready var _settings_button: Button = $Center/Panel/Box/Settings
@onready var _quit: Button = $Center/Panel/Box/Quit

func _ready() -> void:
	process_mode = Node.PROCESS_MODE_ALWAYS
	visible = false
	_resume.pressed.connect(resume)
	_settings_button.pressed.connect(open_settings)
	_quit.pressed.connect(func():
		resume()
		quit_requested.emit())

func is_open() -> bool:
	return visible

func is_settings_open() -> bool:
	return _settings != null

func open() -> void:
	visible = true
	_panel.visible = true
	get_tree().paused = true
	_resume.grab_focus()

func resume() -> void:
	_close_settings()
	visible = false
	get_tree().paused = false

func open_settings() -> void:
	if _settings != null:
		return
	_settings = SettingsScreen.instantiate()
	_settings.close_handler = _close_settings
	_panel.visible = false
	add_child(_settings)

## Esc: closes Settings if it's open, else resumes if paused, else pauses.
func handle_back() -> void:
	if _settings != null:
		_close_settings()
	elif visible:
		resume()
	else:
		open()

func _close_settings() -> void:
	if _settings == null:
		return
	_settings.queue_free()
	_settings = null
	_panel.visible = true
	if visible:
		_settings_button.grab_focus()
