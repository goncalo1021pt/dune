extends Control

# What is happening right now (#152), over the board: a large banner when a
# turn or phase begins, and a caption with the current action ("Emperor ships
# 4 forces to Arrakeen") beside the faction's icon. It ignores the mouse.

const FactionSheet := preload("res://scripts/ui/faction_sheet.gd")

const SAND := Color("#d9a75b")
const MUTED := Color("#b5ab97")
const TEXT := Color("#e8dcc4")
const FADE := 0.2

## One line about each phase, under its title.
const PHASES := {
	"STORM": "The storm moves around the planet",
	"SPICE_BLOW": "Spice appears in the desert",
	"CHOAM_CHARITY": "The poorest factions receive spice",
	"BIDDING": "Treachery Cards are auctioned",
	"REVIVAL": "Forces and leaders return from the Tleilaxu Tanks",
	"SHIP_AND_MOVE": "Each faction ships, then moves",
	"BATTLE": "Factions in the same territory fight",
	"SPICE_COLLECTION": "Forces collect the spice around them",
	"MENTAT_PAUSE": "Has anyone won?",
}

var _banner: PanelContainer
var _title: Label
var _subtitle: Label
var _caption: PanelContainer
var _icon_slot: CenterContainer
var _text: Label
var _tween: Tween

func _ready() -> void:
	mouse_filter = Control.MOUSE_FILTER_IGNORE
	_banner = _panel(40, 22)
	var b := VBoxContainer.new()
	b.mouse_filter = Control.MOUSE_FILTER_IGNORE
	_banner.add_child(b)
	_title = _label(46, SAND)
	b.add_child(_title)
	_subtitle = _label(20, MUTED)
	b.add_child(_subtitle)
	_place(_banner, 0.36)
	_caption = _panel(22, 12)
	var row := HBoxContainer.new()
	row.mouse_filter = Control.MOUSE_FILTER_IGNORE
	row.add_theme_constant_override("separation", 12)
	_caption.add_child(row)
	_icon_slot = CenterContainer.new()
	_icon_slot.mouse_filter = Control.MOUSE_FILTER_IGNORE
	row.add_child(_icon_slot)
	_text = _label(22, TEXT)
	row.add_child(_text)
	_place(_caption, 0.0)
	clear()

func clear() -> void:
	_banner.visible = false
	_caption.visible = false

func show_banner(title: String, subtitle: String) -> void:
	clear()
	_title.text = title
	_subtitle.text = subtitle
	_subtitle.visible = not subtitle.is_empty()
	_appear(_banner)

## `secret`: only this viewer knows it.
func show_caption(text: String, faction: String, skin, secret := false) -> void:
	clear()
	for c in _icon_slot.get_children():
		_icon_slot.remove_child(c)
		c.queue_free()
	_icon_slot.visible = not faction.is_empty()
	if not faction.is_empty():
		_icon_slot.add_child(FactionSheet.icon(faction, skin, 36))
	_text.text = text
	_text.add_theme_color_override("font_color", SAND if secret else TEXT)
	# Wrap long sentences; short ones keep the panel small.
	var font := _text.get_theme_font("font")
	var wanted := font.get_string_size(text, HORIZONTAL_ALIGNMENT_LEFT, -1, 22).x + 4.0
	_text.custom_minimum_size.x = minf(wanted, maxf(200.0, size.x * 0.75))
	_appear(_caption)

func banner_text() -> String:
	return _title.text if _banner.visible else ""

func caption_text() -> String:
	return _text.text if _caption.visible else ""

func _appear(c: Control) -> void:
	c.visible = true
	c.modulate.a = 0.0
	if _tween != null:
		_tween.kill()
	_tween = create_tween()
	_tween.tween_property(c, "modulate:a", 1.0, FADE)

# Centred across the board, `down` of the way down it.
func _place(c: Control, down: float) -> void:
	var column := VBoxContainer.new()
	column.mouse_filter = Control.MOUSE_FILTER_IGNORE
	column.set_anchors_preset(Control.PRESET_FULL_RECT)
	column.anchor_top = down
	column.offset_top = 14
	add_child(column)
	c.size_flags_horizontal = Control.SIZE_SHRINK_CENTER
	column.add_child(c)

func _panel(side: int, top: int) -> PanelContainer:
	var p := PanelContainer.new()
	p.mouse_filter = Control.MOUSE_FILTER_IGNORE
	var style := StyleBoxFlat.new()
	style.bg_color = Color(0.035, 0.04, 0.05, 0.9)
	style.border_color = Color(SAND, 0.6)
	style.set_border_width_all(1)
	style.set_corner_radius_all(8)
	style.content_margin_left = side
	style.content_margin_right = side
	style.content_margin_top = top
	style.content_margin_bottom = top
	p.add_theme_stylebox_override("panel", style)
	return p

func _label(font_size: int, color: Color) -> Label:
	var l := Label.new()
	l.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART if font_size == 22 else TextServer.AUTOWRAP_OFF
	l.horizontal_alignment = HORIZONTAL_ALIGNMENT_CENTER
	l.vertical_alignment = VERTICAL_ALIGNMENT_CENTER
	l.size_flags_vertical = Control.SIZE_SHRINK_CENTER
	l.mouse_filter = Control.MOUSE_FILTER_IGNORE
	l.add_theme_font_size_override("font_size", font_size)
	l.add_theme_color_override("font_color", color)
	return l
