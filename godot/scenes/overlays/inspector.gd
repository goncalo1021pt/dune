extends Control

# What the Inspector autoload shows (#98): a card, leader or
# faction large in the middle of the screen, and the small hover preview. Input is handled by the
# autoload (scripts/autoload/inspector.gd); apart from the open panel, this
# lets the mouse through so what is underneath can still be hovered.

const CardArt := preload("res://scripts/ui/card_art.gd")
const GameData := preload("res://scripts/game/game_data.gd")

const FactionInfo := preload("res://scripts/game/faction_info.gd")
const FactionSheet := preload("res://scripts/ui/faction_sheet.gd")

const SAND := Color("#d9a75b")
const MUTED := Color("#8f8778")
const TEXT := Color("#e8dcc4")
const BIG_CARD := Vector2(360, 504)
const BIG_LEADER := Vector2(320, 320)
const SMALL_CARD := Vector2(120, 168)
const SMALL_LEADER := Vector2(96, 96)
const MOUSE_GAP := 20.0
const EDGE := 8.0

const LEADER_RULES := "In battle, the leader's power is added to the forces you dial, unless a weapon kills them. " + \
	"A leader fights in one territory a turn. A dead leader goes to the Tleilaxu Tanks; " + \
	"reviving them costs their power in spice."

## What is open: {kind, name, note}, or {}.
var target: Dictionary = {}

var _info: Dictionary = {}
var _dim: ColorRect
var _panel: PanelContainer
var _preview: PanelContainer
var _previewing := ""
var _preview_frames := 0
var _mouse := Vector2.ZERO
var _route: Dictionary = {}

# Layout checks: {open: target, info: ...} and/or {preview: target, at: position}.
func on_route(params: Dictionary) -> void:
	_route = params

func _ready() -> void:
	_dim = ColorRect.new()
	_dim.color = Color(0.02, 0.024, 0.031, 0.55)
	_dim.set_anchors_preset(Control.PRESET_FULL_RECT)
	_dim.mouse_filter = Control.MOUSE_FILTER_IGNORE
	add_child(_dim)
	var center := CenterContainer.new()
	center.set_anchors_preset(Control.PRESET_FULL_RECT)
	center.mouse_filter = Control.MOUSE_FILTER_IGNORE
	add_child(center)
	_panel = _make_panel(28)
	_panel.mouse_filter = Control.MOUSE_FILTER_STOP
	center.add_child(_panel)
	_preview = _make_panel(12)
	_preview.mouse_filter = Control.MOUSE_FILTER_IGNORE
	add_child(_preview)
	close()
	hide_preview()
	if _route.has("open"):
		open(_route.open, null, _route.get("info", {}))
	if _route.has("preview"):
		preview(_route.preview, null, _route.at)

## `info`: what a faction sheet needs, {rules, state}.
func open(t: Dictionary, skin, info := {}) -> void:
	if t == target and info == _info:
		return
	target = t
	_info = info
	_clear(_panel)
	if str(t.kind) == "faction":
		_panel.add_child(FactionSheet.build(str(t.name), skin, info))
	else:
		_fill(_panel, t, skin, true)
	_dim.visible = true
	_panel.visible = true

func close() -> void:
	target = {}
	_dim.visible = false
	_panel.visible = false

func is_open() -> bool:
	return not target.is_empty()

func has_point(p: Vector2) -> bool:
	return is_open() and _panel.get_global_rect().has_point(p)

## Shows the preview next to the mouse (call it again as the mouse moves).
func preview(t: Dictionary, skin, mouse: Vector2) -> void:
	_mouse = mouse
	var key := "%s/%s/%s" % [t.kind, t.name, t.get("note", "")]
	if key == _previewing:
		return
	_previewing = key
	_preview_frames = 0
	_clear(_preview)
	if str(t.kind) == "faction":
		_fill_faction_preview(t, skin)
	else:
		_fill(_preview, t, skin, false)
	_preview.visible = true
	_preview.modulate.a = 0.0

# Wrapped text only knows its height a frame after it gets its width, so the
# preview is fitted and placed every frame, and shown once it has settled.
func _process(_delta: float) -> void:
	if not _preview.visible:
		return
	_preview_frames += 1
	if _preview_frames > 2:
		_preview.modulate.a = 1.0
	_preview.reset_size()
	_preview.position = place(_mouse, _preview.size, size)

func hide_preview() -> void:
	_previewing = ""
	_preview.visible = false

func is_previewing() -> bool:
	return _preview.visible

## Everything the panel (or the preview) says.
func shown_text(of_preview := false) -> String:
	var lines := PackedStringArray()
	for l in (_preview if of_preview else _panel).find_children("*", "Label", true, false):
		lines.append(l.text)
	return "\n".join(lines)

## Beside the mouse: right and below if it fits, else the other side; always
## on screen.
static func place(mouse: Vector2, box: Vector2, screen: Vector2) -> Vector2:
	var p := mouse + Vector2(MOUSE_GAP, MOUSE_GAP)
	if p.x + box.x > screen.x - EDGE:
		p.x = mouse.x - MOUSE_GAP - box.x
	if p.y + box.y > screen.y - EDGE:
		p.y = mouse.y - MOUSE_GAP - box.y
	return p.clamp(Vector2(EDGE, EDGE), (screen - box - Vector2(EDGE, EDGE)).max(Vector2(EDGE, EDGE)))

# --- Content ---

func _clear(panel: PanelContainer) -> void:
	for c in panel.get_children():
		panel.remove_child(c)
		c.queue_free()

func _fill_faction_preview(t: Dictionary, skin) -> void:
	var row := HBoxContainer.new()
	row.mouse_filter = Control.MOUSE_FILTER_IGNORE
	row.add_theme_constant_override("separation", 12)
	_preview.add_child(row)
	var pic := FactionSheet.icon(str(t.name), skin, 56)
	pic.size_flags_vertical = Control.SIZE_SHRINK_BEGIN
	row.add_child(pic)
	var col := VBoxContainer.new()
	col.mouse_filter = Control.MOUSE_FILTER_IGNORE
	col.custom_minimum_size.x = 300
	col.add_theme_constant_override("separation", 4)
	row.add_child(col)
	col.add_child(_label(str(t.name), 20, SAND))
	var note := str(t.get("note", ""))
	if not note.is_empty():
		col.add_child(_label(note, 14, SAND))
	col.add_child(_label(str(FactionInfo.data(str(t.name)).get("tagline", "")), 14, TEXT))
	col.add_child(_label("Right-click to read their sheet" if t.get("in_button", false) else "Click to read their sheet", 12, MUTED))

func _fill(panel: PanelContainer, t: Dictionary, skin, large: bool) -> void:
	var row := HBoxContainer.new()
	row.mouse_filter = Control.MOUSE_FILTER_IGNORE
	row.add_theme_constant_override("separation", 28 if large else 12)
	panel.add_child(row)
	var name := str(t.name)
	var is_card := str(t.kind) == "card"
	var info := GameData.card(name)
	var owner := GameData.leader_faction(name)
	var power := GameData.leader_power(name)

	var tile: Control
	if is_card:
		tile = CardArt.card_tile(name, skin, BIG_CARD if large else SMALL_CARD)
	else:
		tile = CardArt.leader_tile(name, power, skin, BIG_LEADER if large else SMALL_LEADER)
	tile.mouse_filter = Control.MOUSE_FILTER_IGNORE
	tile.size_flags_vertical = Control.SIZE_SHRINK_CENTER if large else Control.SIZE_SHRINK_BEGIN
	row.add_child(tile)

	var col := VBoxContainer.new()
	col.mouse_filter = Control.MOUSE_FILTER_IGNORE
	col.custom_minimum_size.x = 460 if large else 320
	col.add_theme_constant_override("separation", 12 if large else 4)
	row.add_child(col)
	col.add_child(_label(name, 36 if large else 20, SAND))
	if is_card:
		col.add_child(_label(str(info.type), 18 if large else 14, GameData.kind_color(info.kind).lightened(0.45)))
	else:
		col.add_child(_faction_line(owner, power, skin, large))
	var note := str(t.get("note", ""))
	if not note.is_empty():
		col.add_child(_label(note, 18 if large else 14, SAND))
	var rules := str(info.description) if is_card else LEADER_RULES
	if is_card or large:
		col.add_child(_label(rules, 20 if large else 14, TEXT))
	if large:
		var gap := Control.new()
		gap.size_flags_vertical = Control.SIZE_EXPAND_FILL
		gap.mouse_filter = Control.MOUSE_FILTER_IGNORE
		col.add_child(gap)
		col.add_child(_label("Esc or click outside to close", 15, MUTED))
	else:
		col.add_child(_label("Right-click to enlarge" if t.get("in_button", false) else "Click to enlarge", 12, MUTED))

func _faction_line(faction: String, power: int, skin, large: bool) -> Control:
	var row := HBoxContainer.new()
	row.mouse_filter = Control.MOUSE_FILTER_IGNORE
	if large:   # opens the faction's sheet
		row.mouse_filter = Control.MOUSE_FILTER_PASS
		row.mouse_default_cursor_shape = Control.CURSOR_POINTING_HAND
		row.set_meta("faction", faction)
	row.add_theme_constant_override("separation", 8)
	var tex: Texture2D = skin.faction_icon_texture(faction) if skin != null else null
	if tex != null:
		var icon := TextureRect.new()
		icon.texture = tex
		icon.custom_minimum_size = Vector2(32, 32) if large else Vector2(22, 22)
		icon.expand_mode = TextureRect.EXPAND_IGNORE_SIZE
		icon.stretch_mode = TextureRect.STRETCH_KEEP_ASPECT_CENTERED
		icon.mouse_filter = Control.MOUSE_FILTER_IGNORE
		row.add_child(icon)
	var l := _label("%s leader · power %d" % [faction, power], 20 if large else 15, TEXT)
	l.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	l.vertical_alignment = VERTICAL_ALIGNMENT_CENTER
	row.add_child(l)
	return row

func _make_panel(margin: int) -> PanelContainer:
	var p := PanelContainer.new()
	var style := StyleBoxFlat.new()
	style.bg_color = Color(0.075, 0.082, 0.102, 0.98)
	style.border_color = Color(SAND, 0.6)
	style.set_border_width_all(1)
	style.set_corner_radius_all(8)
	style.set_content_margin_all(margin)
	style.shadow_color = Color(0, 0, 0, 0.5)
	style.shadow_size = 12
	p.add_theme_stylebox_override("panel", style)
	return p

func _label(text: String, font_size: int, color: Color) -> Label:
	var l := Label.new()
	l.text = text
	l.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	l.mouse_filter = Control.MOUSE_FILTER_IGNORE
	l.add_theme_font_size_override("font_size", font_size)
	l.add_theme_color_override("font_color", color)
	return l
