extends Control

# Main menu. Entries are data: one line in ENTRIES each. An entry routes to
# the first of its `targets` the Router knows, so it lights up by itself the
# day its screen is registered; until then it's shown disabled as "soon".
#
# Entry fields:
#   id       stable name (tests, future analytics)
#   label    button text
#   targets  screen ids to try in order (Router.SCREENS / Router.register)
#   action   instead of targets: "quit"
#   soon     tooltip while no target exists

const BoardArt := preload("res://scripts/ui/board_art.gd")

const ENTRIES := [
	# Continue: save/load from match records (#52).
	{"id": "continue", "label": "Continue", "targets": ["continue"],
		"soon": "Resume your last game. Coming soon."},
	# Local Game: Game Setup (#45) once it exists; the game screen until then.
	{"id": "local", "label": "Local Game", "targets": ["game_setup", "game"]},
	{"id": "online", "label": "Online Game", "targets": ["online"],          # #51
		"soon": "Play against other people online. Coming soon."},
	{"id": "stats", "label": "Stats", "targets": ["stats"],                   # #49
		"soon": "Your games, factions and records. Coming soon."},
	{"id": "how_to_play", "label": "How to Play", "targets": ["how_to_play"], # #47
		"soon": "Controls and rules. Coming soon."},
	{"id": "settings", "label": "Settings", "targets": ["settings"],          # #46
		"soon": "Display, audio and gameplay options. Coming soon."},
	{"id": "credits", "label": "Credits", "targets": ["credits"],             # #47
		"soon": "Who made this game. Coming soon."},
	{"id": "quit", "label": "Quit", "action": "quit"},
]

const TITLE := "DUNE"
const BG := Color(0.043, 0.047, 0.063)
const STORM_SPEED := 0.12   # radians per second: a slow drift, not a show

# Layout, in viewport units. The project stretches a 1920x1080 base with
# "expand", so the viewport is always at least 1920x1080; ultrawide windows
# add width, tall windows add height. The board gets everything right of the
# menu column, minus these margins.
const BOARD_GAP := 100.0      # between the menu column and the board's art
const BOARD_MARGIN := 48.0    # between the board's art and the screen edges

## Replaced in tests so "Quit" doesn't end the test run.
var quit_handler: Callable = func(): get_tree().quit()

var _t := 0.0
var _font: Font
var _skin = null
var _dust: Array = []
var _buttons: Dictionary = {}   # id -> Button

@onready var _entries_box: VBoxContainer = $Column/Entries

func _ready() -> void:
	# The menu is a root: Esc from here goes nowhere, and screens opened from
	# here come back to it.
	Router.clear_history()
	_font = ThemeDB.fallback_font
	_skin = BoardArt.load_board_skin()
	_dust = BoardArt.make_dust(90, 1979)
	_build_entries()
	_focus_first.call_deferred()

func _process(delta: float) -> void:
	_t += delta
	queue_redraw()

func on_back_requested() -> bool:
	return true   # nothing behind the main menu

# --- Entries ---

## The screen an entry would open right now, or "" if none is available.
static func target_for(entry: Dictionary) -> String:
	for id in entry.get("targets", []):
		if Router.has_screen(id):
			return id
	return ""

static func is_available(entry: Dictionary) -> bool:
	return entry.has("action") or not target_for(entry).is_empty()

func _build_entries() -> void:
	for child in _entries_box.get_children():
		child.queue_free()
	_buttons.clear()
	for entry in ENTRIES:
		if entry.id == "quit":
			var gap := Control.new()
			gap.custom_minimum_size = Vector2(0, 18)
			_entries_box.add_child(gap)
		var b := Button.new()
		b.name = entry.id
		b.text = entry.label
		b.alignment = HORIZONTAL_ALIGNMENT_LEFT
		b.custom_minimum_size = Vector2(380, 54)
		b.add_theme_font_size_override("font_size", 24)
		var available := is_available(entry)
		b.disabled = not available
		# Disabled entries are skipped by keyboard/gamepad navigation.
		b.focus_mode = Control.FOCUS_ALL if available else Control.FOCUS_NONE
		if available:
			b.pressed.connect(activate.bind(entry.id))
			b.mouse_entered.connect(b.grab_focus)
		else:
			b.tooltip_text = entry.get("soon", "Coming soon.")
			b.add_child(_soon_tag())
		_entries_box.add_child(b)
		_buttons[entry.id] = b

func _soon_tag() -> Label:
	var tag := Label.new()
	tag.text = "SOON"
	tag.add_theme_font_size_override("font_size", 13)
	tag.add_theme_color_override("font_color", Color(BoardArt.SAND, 0.55))
	tag.set_anchors_and_offsets_preset(Control.PRESET_CENTER_RIGHT)
	tag.offset_left = -70
	tag.offset_right = -16
	tag.horizontal_alignment = HORIZONTAL_ALIGNMENT_RIGHT
	tag.mouse_filter = Control.MOUSE_FILTER_IGNORE
	return tag

func _focus_first() -> void:
	for entry in ENTRIES:
		var b: Button = _buttons.get(entry.id)
		if b != null and not b.disabled:
			b.grab_focus()
			return

## Runs entry `id` as if its button were pressed.
func activate(id: String) -> void:
	for entry in ENTRIES:
		if entry.id != id:
			continue
		if entry.get("action", "") == "quit":
			quit_handler.call()
			return
		var target := target_for(entry)
		if not target.is_empty():
			Router.go(target)
		return
	push_error("MainMenu: unknown entry '%s'" % id)

func get_button(id: String) -> Button:
	return _buttons.get(id)

# --- Backdrop ---

## Where the board goes for the current size: {center, radius, art_radius}.
## `radius` is what draw_board() takes; `art_radius` is how far the drawn
## artwork actually reaches (frame included), which is what must fit.
func board_layout() -> Dictionary:
	var col: Control = $Column
	var left := col.position.x + col.size.x + BOARD_GAP
	var region := Rect2(left, BOARD_MARGIN, size.x - left - BOARD_MARGIN, size.y - BOARD_MARGIN * 2.0)
	var art_r := maxf(0.0, minf(region.size.x, region.size.y) * 0.5)
	var extent := BoardArt.art_extent(_skin)
	return {
		"center": region.get_center(),
		"radius": art_r / extent,
		"art_radius": art_r,
	}

func _draw() -> void:
	draw_rect(Rect2(Vector2.ZERO, size), BG)

	# Board on the right, slightly dimmed, with the storm drifting around it.
	var board := board_layout()
	var c: Vector2 = board.center
	var r: float = board.radius
	BoardArt.draw_board(self, c, r, 0.62, _skin)
	var front := BoardArt.storm_start_angle(_skin) - _t * STORM_SPEED
	BoardArt.draw_storm(self, c, r, front, 0.62, _skin != null, _dust, _t)

	# Title, centred in its slot at the top of the menu column.
	if _font != null:
		var title: Control = $Column/Title
		var rect := Rect2(title.global_position - global_position, title.size)
		var fs := 96
		BoardArt.draw_title(self, _font, TITLE, rect.get_center().x, rect.end.y - 44.0, fs, 1.0, 1.0)
