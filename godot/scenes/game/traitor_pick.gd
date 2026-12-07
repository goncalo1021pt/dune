extends PanelContainer

# Traitor choice at setup: covers the board and shows the 4 traitor cards
# you drew as leader tiles (portrait, faction, power). Keep one; the other 3
# leave the game, so those leaders are safe (the faction panel remembers
# them). Your own leaders can be kept but never help: you don't fight
# yourself.
#
# game.gd sends it the request whose topic is "setup.traitor":
#   if pick.handles(req): pick.show_decision(req); value = await pick.submitted

signal submitted(value: String)

const CardArt := preload("res://scripts/ui/card_art.gd")
const GameData := preload("res://scripts/game/game_data.gd")

const SAND := Color("#d9a75b")
const MUTED := Color("#8f8778")
const TEXT := Color("#e8dcc4")
const RED := Color("#e0664a")
const TILE := Vector2(150, 150)

## Faction name per player index (from the snapshot).
var faction_names: Array = []
## The button Enter / the tests press.
var primary: Button = null

var _skin = null
var _faction := ""
var _box: VBoxContainer
var _row: HBoxContainer

func _ready() -> void:
	_build()
	visible = false

func set_skin(skin) -> void:
	_skin = skin

func handles(req: Dictionary) -> bool:
	return str(req.get("topic", "")) == "setup.traitor"

func show_decision(req: Dictionary) -> void:
	if _box == null:
		_build()
	var actor := int(req.get("actor_index", -1))
	_faction = str(faction_names[actor]) if actor >= 0 and actor < faction_names.size() else ""
	_clear(_row)
	primary = null
	for opt_v in req.get("options", []):
		var leader := str(opt_v)
		var b := _choice(leader)
		_row.add_child(b)
		if primary == null and b.get_meta("own") == false:
			primary = b
	if primary == null and _row.get_child_count() > 0:
		primary = _row.get_child(0)
	visible = true
	if primary != null:
		primary.grab_focus.call_deferred()

func press_primary() -> void:
	if primary != null and visible:
		primary.pressed.emit()

func _choice(leader: String) -> Button:
	var owner := GameData.leader_faction(leader)
	var power := GameData.leader_power(leader)
	var own := owner == _faction
	var b := Button.new()
	b.custom_minimum_size = Vector2(TILE.x + 24, TILE.y + 112)
	b.set_meta("option", leader)
	b.set_meta("own", own)
	b.tooltip_text = "%s, %s leader, power %d%s" % [leader, owner, power,
		"\nYour own leader: keeping it has no effect." if own else ""]
	var box := VBoxContainer.new()
	box.set_anchors_preset(Control.PRESET_FULL_RECT)
	box.offset_left = 12
	box.offset_top = 12
	box.offset_right = -12
	box.offset_bottom = -8
	box.add_theme_constant_override("separation", 4)
	box.mouse_filter = Control.MOUSE_FILTER_IGNORE
	b.add_child(box)
	var tile := CardArt.leader_tile(leader, power, _skin, TILE)
	tile.mouse_filter = Control.MOUSE_FILTER_IGNORE
	tile.size_flags_horizontal = Control.SIZE_SHRINK_CENTER
	box.add_child(tile)
	box.add_child(_label(leader, 17, TEXT))
	var who := HBoxContainer.new()
	who.alignment = BoxContainer.ALIGNMENT_CENTER
	who.mouse_filter = Control.MOUSE_FILTER_IGNORE
	box.add_child(who)
	var icon_tex: Texture2D = _skin.faction_icon_texture(owner) if _skin != null else null
	if icon_tex != null:
		var icon := TextureRect.new()
		icon.texture = icon_tex
		icon.custom_minimum_size = Vector2(22, 22)
		icon.expand_mode = TextureRect.EXPAND_IGNORE_SIZE
		icon.stretch_mode = TextureRect.STRETCH_KEEP_ASPECT_CENTERED
		icon.mouse_filter = Control.MOUSE_FILTER_IGNORE
		who.add_child(icon)
	who.add_child(_label("%s · %d" % [owner, power], 15, SAND))
	box.add_child(_label("Your own: no effect" if own else " ", 13, RED))
	if own:
		b.modulate = Color(1, 1, 1, 0.7)
	b.pressed.connect(func():
		visible = false
		submitted.emit(leader))
	return b

func _build() -> void:
	if _box != null:
		return
	var style := StyleBoxFlat.new()
	style.bg_color = Color(0.035, 0.04, 0.05, 0.94)
	style.border_color = Color(SAND, 0.5)
	style.set_border_width_all(1)
	style.set_corner_radius_all(8)
	for side in ["left", "right", "top", "bottom"]:
		style.set("content_margin_" + side, 24)
	add_theme_stylebox_override("panel", style)
	mouse_filter = Control.MOUSE_FILTER_STOP
	_box = VBoxContainer.new()
	_box.alignment = BoxContainer.ALIGNMENT_CENTER
	_box.add_theme_constant_override("separation", 16)
	add_child(_box)
	var title := _label("Choose your traitor", 34, SAND)
	_box.add_child(title)
	var text := _label("You drew these traitor cards. Keep one: if that leader ever fights against you, " +
		"you can reveal the traitor and win the battle outright. The others leave the game, so those " +
		"leaders are safe for everyone; your faction panel remembers them.", 18, TEXT)
	text.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	# A readable line length, centred, however wide the board area is.
	text.custom_minimum_size.x = 760
	var text_row := CenterContainer.new()
	text_row.add_child(text)
	_box.add_child(text_row)
	var scroll := ScrollContainer.new()
	scroll.vertical_scroll_mode = ScrollContainer.SCROLL_MODE_DISABLED
	scroll.custom_minimum_size.y = TILE.y + 124
	_box.add_child(scroll)
	var center := CenterContainer.new()
	center.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	scroll.add_child(center)
	scroll.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	_row = HBoxContainer.new()
	_row.add_theme_constant_override("separation", 16)
	center.add_child(_row)

func _label(text: String, font_size: int, color: Color) -> Label:
	var l := Label.new()
	l.text = text
	l.horizontal_alignment = HORIZONTAL_ALIGNMENT_CENTER
	l.mouse_filter = Control.MOUSE_FILTER_IGNORE
	l.add_theme_font_size_override("font_size", font_size)
	l.add_theme_color_override("font_color", color)
	return l

static func _clear(n: Node) -> void:
	for c in n.get_children():
		n.remove_child(c)
		c.queue_free()
