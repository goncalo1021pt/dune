extends Node

# Settings autoload: the single place the game reads and writes player
# preferences. Backed by a ConfigFile at user://settings.cfg.
#
#   Settings.get_value("audio", "music")          -> 0.8 (or the stored value)
#   Settings.set_value("audio", "music", 0.5)     # saves + applies + emits
#
# Every key has a default in DEFAULTS, so callers never handle "missing".
# Setting an unknown key is an error: add it to DEFAULTS first, so the full
# list of preferences stays discoverable in one place.
#
# Display and audio values are applied to the engine immediately when they
# change and once at startup.

signal setting_changed(section: String, key: String, value: Variant)

const DEFAULT_PATH := "user://settings.cfg"

## Smallest window the game can be resized to (real pixels). Together with
## the project's 1920x1080 "canvas_items + expand" stretch, this bounds the
## shapes every screen must lay out for: the viewport is always at least
## 1920x1080, with extra width (ultrawide) or height (tall windows).
const MIN_WINDOW_SIZE := Vector2i(1024, 600)

## UI scale range. Scale zooms the whole UI, which shrinks the space a screen
## lays out in (1920x1080 / scale), so the maximum bounds the smallest layout
## area: at 1.25 a screen gets 1536x864. tests/layout_test.gd checks that.
const UI_SCALE_MIN := 0.8
const UI_SCALE_MAX := 1.25

const DEFAULTS := {
	"display": {
		# Decided 2026-11-30: start fullscreen; F11 / Alt+Enter toggles.
		"fullscreen": true,
		"vsync": true,
		"ui_scale": 1.0,
	},
	"audio": {
		# Linear 0..1; converted to dB for the AudioServer buses.
		"master": 1.0,
		"music": 0.8,
		"sfx": 0.8,
	},
	"ui": {
		# res:// path of the last skin picked, "" for the first available,
		# "<none>" for the procedural map. Key predates this autoload.
		"skin": "",
		# What just happened, drawn on the board (#72): "normal", "fast" or "off".
		"board_highlights": "normal",
		# Opponents' spice and hand sizes in the side table (#81). Off follows
		# the rules: spice is secret, hand sizes only show during Bidding.
		"show_opponent_counts": false,
	},
	"game": {
		# Game Setup's last rules (#122): "basic", "advanced" or "custom",
		# and every rule's value (rule key -> bool or int).
		"rules_preset": "basic",
		"rules": {},
		# Factions in play and yours in Play mode, or "Random" (#121).
		"factions": ["Atreides", "Harkonnen", "Fremen", "Emperor", "Spacing Guild", "Bene Gesserit"],
		"your_faction": "Random",
		# How long each action stays on screen (#152): see game/pacing.gd SPEEDS.
		"speed": "normal",
		# Seconds to react with a card (#157), 0 = no limit: see REACTION_TIMES there.
		"reaction_time": 6,
	},
}

# Bus names in res://default_bus_layout.tres, keyed by the audio setting.
const AUDIO_BUSES := {"master": "Master", "music": "Music", "sfx": "SFX"}

var path: String = DEFAULT_PATH
var _cfg := ConfigFile.new()

func _ready() -> void:
	load_from(DEFAULT_PATH)
	if DisplayServer.get_name() != "headless":
		DisplayServer.window_set_min_size(MIN_WINDOW_SIZE)
	apply_all()

# F11 or Alt+Enter toggles fullscreen from anywhere (and is saved).
func _unhandled_input(event: InputEvent) -> void:
	if is_fullscreen_toggle(event):
		get_viewport().set_input_as_handled()
		set_value("display", "fullscreen", not get_value("display", "fullscreen"))

static func is_fullscreen_toggle(event: InputEvent) -> bool:
	if not (event is InputEventKey) or not event.pressed or event.echo:
		return false
	return event.keycode == KEY_F11 or (event.keycode == KEY_ENTER and event.alt_pressed)

# Re-points the store at `p` and loads it. A missing or unreadable file is
# not an error: every value just reads as its default. Tests use this to work
# on a scratch file instead of the player's real settings.
func load_from(p: String) -> void:
	path = p
	_cfg = ConfigFile.new()
	var err := _cfg.load(path)
	if err != OK and err != ERR_FILE_NOT_FOUND:
		push_warning("Settings: could not read %s (err %d), using defaults" % [path, err])
		_cfg = ConfigFile.new()

func has_key(section: String, key: String) -> bool:
	return DEFAULTS.has(section) and DEFAULTS[section].has(key)

func get_default(section: String, key: String) -> Variant:
	assert(has_key(section, key), "Settings: unknown key %s/%s" % [section, key])
	return DEFAULTS[section][key]

func get_value(section: String, key: String) -> Variant:
	if not has_key(section, key):
		push_error("Settings: unknown key %s/%s" % [section, key])
		return null
	var v: Variant = _cfg.get_value(section, key, DEFAULTS[section][key])
	# A hand-edited file can hold the wrong type; fall back to the default.
	if typeof(v) != typeof(DEFAULTS[section][key]) and not _numeric_pair(v, DEFAULTS[section][key]):
		return DEFAULTS[section][key]
	return v

func set_value(section: String, key: String, value: Variant, save := true) -> void:
	if not has_key(section, key):
		push_error("Settings: unknown key %s/%s" % [section, key])
		return
	if _cfg.has_section_key(section, key):
		var old: Variant = _cfg.get_value(section, key)
		# Compare only like with like: a hand-edited file can hold another type.
		if typeof(old) == typeof(value) and old == value:
			return
	_cfg.set_value(section, key, value)
	if save:
		save_now()
	_apply(section, key)
	setting_changed.emit(section, key, value)

func reset_to_defaults() -> void:
	for section in DEFAULTS:
		for key in DEFAULTS[section]:
			set_value(section, key, DEFAULTS[section][key], false)
	save_now()

func save_now() -> void:
	var err := _cfg.save(path)
	if err != OK:
		push_warning("Settings: could not save %s (err %d)" % [path, err])

# --- Applying to the engine ---

func apply_all() -> void:
	for section in ["display", "audio"]:
		for key in DEFAULTS[section]:
			_apply(section, key)

func _apply(section: String, key: String) -> void:
	match section:
		"audio":
			var bus := AudioServer.get_bus_index(AUDIO_BUSES.get(key, ""))
			if bus >= 0:
				var lin := clampf(float(get_value(section, key)), 0.0, 1.0)
				AudioServer.set_bus_volume_db(bus, linear_to_db(lin))
				AudioServer.set_bus_mute(bus, lin <= 0.0)
		"display":
			# Headless runs (CI, tests) have no window to configure.
			if DisplayServer.get_name() == "headless":
				return
			match key:
				"fullscreen":
					DisplayServer.window_set_mode(
						DisplayServer.WINDOW_MODE_FULLSCREEN if get_value(section, key)
						else DisplayServer.WINDOW_MODE_WINDOWED)
				"vsync":
					DisplayServer.window_set_vsync_mode(
						DisplayServer.VSYNC_ENABLED if get_value(section, key)
						else DisplayServer.VSYNC_DISABLED)
				"ui_scale":
					get_tree().root.content_scale_factor = clampf(float(get_value(section, key)), UI_SCALE_MIN, UI_SCALE_MAX)

static func _numeric_pair(a: Variant, b: Variant) -> bool:
	var nums := [TYPE_INT, TYPE_FLOAT]
	return typeof(a) in nums and typeof(b) in nums
