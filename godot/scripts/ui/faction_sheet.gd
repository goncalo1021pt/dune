extends RefCounted

# Builds a faction sheet for the Inspector (#98): who they are, how they
# start, what everyone can see of them now, and their abilities under the
# rules in play. `info` is {rules, state}; see game/faction_info.gd.

const CardArt := preload("res://scripts/ui/card_art.gd")
const FactionInfo := preload("res://scripts/game/faction_info.gd")
const MapData := preload("res://scripts/dune_map_data.gd")

const SAND := Color("#d9a75b")
const MUTED := Color("#8f8778")
const TEXT := Color("#e8dcc4")
const STATE_WIDTH := 400
const ABILITIES_WIDTH := 600
const HEIGHT := 560      # fits the smallest screen (864 high); the columns scroll
const LEADER := Vector2(68, 80)   # five in a row

static func color(faction: String, skin) -> Color:
	var c := MapData.faction_color(MapData.faction_id(faction))
	return skin.faction_color(faction, c) if skin != null else c

static func icon(faction: String, skin, side: float) -> Control:
	var tex: Texture2D = skin.faction_icon_texture(faction) if skin != null else null
	if tex != null:
		var t := TextureRect.new()
		t.texture = tex
		t.custom_minimum_size = Vector2(side, side)
		t.expand_mode = TextureRect.EXPAND_IGNORE_SIZE
		t.stretch_mode = TextureRect.STRETCH_KEEP_ASPECT_CENTERED
		t.mouse_filter = Control.MOUSE_FILTER_IGNORE
		return t
	# No art: a disc in the faction's colour.
	var disc := Panel.new()
	disc.custom_minimum_size = Vector2(side, side)
	disc.mouse_filter = Control.MOUSE_FILTER_IGNORE
	var style := StyleBoxFlat.new()
	style.bg_color = color(faction, null)
	style.border_color = SAND
	style.set_border_width_all(1)
	style.set_corner_radius_all(int(side / 2.0))
	disc.add_theme_stylebox_override("panel", style)
	return disc

## The whole sheet.
static func build(faction: String, skin, info: Dictionary) -> Control:
	var rules: Dictionary = info.get("rules", {})
	var state: Dictionary = info.get("state", {})
	var box := VBoxContainer.new()
	box.mouse_filter = Control.MOUSE_FILTER_IGNORE
	box.add_theme_constant_override("separation", 16)
	box.add_child(_head(faction, skin))
	var cols := HBoxContainer.new()
	cols.mouse_filter = Control.MOUSE_FILTER_IGNORE
	cols.add_theme_constant_override("separation", 32)
	box.add_child(cols)

	var left := _column(cols, STATE_WIDTH)
	if not state.is_empty():
		_fill_state(left, faction, skin, state)
	var d := FactionInfo.data(faction)
	_section(left, "At the start")
	_line(left, "Forces", FactionInfo.start_text(faction, rules))
	_line(left, "Spice", str(int(d.get("spice", 0))))
	_line(left, "Treachery Cards", str(int(d.get("cards", 1))))
	_section(left, "Every turn")
	_line(left, "Free revivals", "%d %s" % [int(d.get("free_revivals", 0)),
		"force" if int(d.get("free_revivals", 0)) == 1 else "forces"])
	_line(left, "Hand limit", "%d cards" % int(d.get("hand_limit", 4)))

	var right := _column(cols, ABILITIES_WIDTH)
	_section(right, "Abilities")
	for a in FactionInfo.abilities(faction, rules):
		_ability(right, a.name, a.text)
	_section(right, "In an alliance")
	right.add_child(label(str(d.get("alliance", "")), 17, TEXT))
	box.add_child(label("Esc or click outside to close", 15, MUTED))
	return box

static func _head(faction: String, skin) -> Control:
	var head := HBoxContainer.new()
	head.mouse_filter = Control.MOUSE_FILTER_IGNORE
	head.add_theme_constant_override("separation", 16)
	head.add_child(icon(faction, skin, 64))
	var names := VBoxContainer.new()
	names.mouse_filter = Control.MOUSE_FILTER_IGNORE
	names.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	names.add_theme_constant_override("separation", 0)
	head.add_child(names)
	names.add_child(label(faction, 36, SAND))
	names.add_child(label(str(FactionInfo.data(faction).get("tagline", "")), 18, TEXT))
	return head

static func _fill_state(box: VBoxContainer, faction: String, skin, s: Dictionary) -> void:
	_section(box, "Now")
	if not str(s.ally).is_empty():
		_line(box, "Ally", s.ally)
	_line(box, "Spice", "hidden" if s.spice == "?" else s.spice)
	_line(box, "Cards in hand", "hidden" if s.hand == "?" else s.hand)
	_line(box, "Reserve", s.reserve)
	_line(box, "Tleilaxu Tanks", s.tanks)
	_line(box, "On the board", "none" if s.board.is_empty() else "\n".join(s.board))
	if int(s.captives) > 0:
		_line(box, "Captured leaders", str(int(s.captives)))
	var row := HFlowContainer.new()
	row.mouse_filter = Control.MOUSE_FILTER_IGNORE
	row.add_theme_constant_override("h_separation", 6)
	box.add_child(row)
	for l in s.leaders:
		row.add_child(CardArt.leader_tile(l.name, l.power, skin, LEADER, l.dead, l.note))
	if not str(s.leaders_note).is_empty():
		box.add_child(label(s.leaders_note, 15, MUTED))

static func _column(parent: Control, width: int) -> VBoxContainer:
	var scroll := ScrollContainer.new()
	scroll.horizontal_scroll_mode = ScrollContainer.SCROLL_MODE_DISABLED
	scroll.custom_minimum_size = Vector2(width, HEIGHT)
	parent.add_child(scroll)
	var pad := MarginContainer.new()   # room for the scroll bar
	pad.add_theme_constant_override("margin_right", 14)
	pad.mouse_filter = Control.MOUSE_FILTER_IGNORE
	pad.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	scroll.add_child(pad)
	var box := VBoxContainer.new()
	box.mouse_filter = Control.MOUSE_FILTER_IGNORE
	box.add_theme_constant_override("separation", 6)
	pad.add_child(box)
	return box

static func _section(box: VBoxContainer, title: String) -> void:
	if box.get_child_count() > 0:
		var gap := Control.new()
		gap.custom_minimum_size.y = 6
		gap.mouse_filter = Control.MOUSE_FILTER_IGNORE
		box.add_child(gap)
	box.add_child(label(title, 22, SAND))

static func _line(box: VBoxContainer, what: String, value: String) -> void:
	var row := HBoxContainer.new()
	row.mouse_filter = Control.MOUSE_FILTER_IGNORE
	var l := label(what, 16, MUTED)
	l.custom_minimum_size.x = 140
	l.size_flags_vertical = Control.SIZE_SHRINK_BEGIN
	row.add_child(l)
	var v := label(value, 16, TEXT)
	v.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	row.add_child(v)
	box.add_child(row)

static func _ability(box: VBoxContainer, name: String, text: String) -> void:
	var one := VBoxContainer.new()
	one.mouse_filter = Control.MOUSE_FILTER_IGNORE
	one.add_theme_constant_override("separation", 0)
	one.add_child(label(name, 18, Color("#f0c987")))
	one.add_child(label(text, 17, TEXT))
	box.add_child(one)

static func label(text: String, font_size: int, color: Color) -> Label:
	var l := Label.new()
	l.text = text
	l.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	l.mouse_filter = Control.MOUSE_FILTER_IGNORE
	l.add_theme_font_size_override("font_size", font_size)
	l.add_theme_color_override("font_color", color)
	return l
