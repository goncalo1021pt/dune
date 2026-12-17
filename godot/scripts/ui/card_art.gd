extends RefCounted

# Treachery card and leader tiles, shared by the faction panel and the battle
# screen. With a skin, a tile shows the pack's art; without one, a styled
# placeholder (card: coloured by kind, with name and type; leader: initials).
#
#   const CardArt := preload("res://scripts/ui/card_art.gd")
#   CardArt.card_tile("Lasgun", skin, Vector2(96, 134))    -> Control (meta "card")
#   CardArt.leader_tile("Stilgar", 7, skin, Vector2(64, 80)) -> Control (meta "leader")
#
# The Inspector autoload previews and opens whatever has those metas (#98);
# the meta "note" adds a line about it here. Tiles pass mouse events on, so
# they can sit inside a Button: give the button the tile's metas with
# copy_subject().

const GameData := preload("res://scripts/game/game_data.gd")

const SAND := Color("#d9a75b")
const MUTED := Color("#8f8778")
const TEXT := Color("#e8dcc4")

static func card_tile(card_name: String, skin, size: Vector2) -> Control:
	var info := GameData.card(card_name)
	var tile := PanelContainer.new()
	tile.custom_minimum_size = size
	tile.mouse_filter = Control.MOUSE_FILTER_PASS
	tile.set_meta("card", card_name)
	tile.mouse_default_cursor_shape = Control.CURSOR_POINTING_HAND
	var tex: Texture2D = skin.card_texture(card_name) if skin != null else null
	var style := StyleBoxFlat.new()
	style.set_corner_radius_all(6)
	if tex != null:
		style.bg_color = Color(0, 0, 0, 0)
		tile.add_theme_stylebox_override("panel", style)
		var art := TextureRect.new()
		art.texture = tex
		art.expand_mode = TextureRect.EXPAND_IGNORE_SIZE
		art.stretch_mode = TextureRect.STRETCH_KEEP_ASPECT_CENTERED
		art.mouse_filter = Control.MOUSE_FILTER_IGNORE
		tile.add_child(art)
		return tile
	# No art: a tile coloured by card kind, with the name and type.
	style.bg_color = GameData.kind_color(info.kind).darkened(0.35)
	style.border_color = GameData.kind_color(info.kind)
	style.set_border_width_all(2)
	for side in ["left", "right", "top", "bottom"]:
		style.set("content_margin_" + side, 8)
	tile.add_theme_stylebox_override("panel", style)
	var box := VBoxContainer.new()
	box.mouse_filter = Control.MOUSE_FILTER_IGNORE
	tile.add_child(box)
	var font := 30 if size.x >= 300 else (16 if size.x >= 90 else 13)
	box.add_child(_label(card_name, font, TEXT))
	box.add_child(_label(info.type, font - 4, Color(TEXT, 0.7)))
	return tile

## A face-down card or an empty slot: a dashed-looking frame with a caption.
static func blank_tile(caption: String, size: Vector2, hidden := false) -> Control:
	var tile := PanelContainer.new()
	tile.custom_minimum_size = size
	tile.mouse_filter = Control.MOUSE_FILTER_IGNORE
	var style := StyleBoxFlat.new()
	style.set_corner_radius_all(6)
	style.bg_color = Color(0.16, 0.13, 0.1) if hidden else Color(0.08, 0.085, 0.1, 0.6)
	style.border_color = SAND.darkened(0.3) if hidden else Color(MUTED, 0.5)
	style.set_border_width_all(2 if hidden else 1)
	tile.add_theme_stylebox_override("panel", style)
	var l := _label(caption, 22 if hidden else 13, SAND if hidden else MUTED)
	l.horizontal_alignment = HORIZONTAL_ALIGNMENT_CENTER
	l.vertical_alignment = VERTICAL_ALIGNMENT_CENTER
	tile.add_child(l)
	return tile

static func leader_tile(leader_name: String, power: int, skin, size: Vector2, dead := false, note := "") -> Control:
	var chip := PanelContainer.new()
	chip.custom_minimum_size = size
	chip.mouse_filter = Control.MOUSE_FILTER_PASS
	chip.set_meta("leader", leader_name)
	chip.mouse_default_cursor_shape = Control.CURSOR_POINTING_HAND
	if dead:
		note = "Dead: in the Tleilaxu Tanks" + ("" if note.is_empty() else "\n" + note)
	if not note.is_empty():
		chip.set_meta("note", note)
	var style := StyleBoxFlat.new()
	style.bg_color = Color(0.12, 0.13, 0.16)
	style.border_color = SAND if not dead else MUTED
	style.set_border_width_all(1)
	style.set_corner_radius_all(4)
	chip.add_theme_stylebox_override("panel", style)
	var stack := Control.new()
	stack.mouse_filter = Control.MOUSE_FILTER_IGNORE
	chip.add_child(stack)
	var tex: Texture2D = skin.leader_texture(leader_name) if skin != null else null
	if tex != null:
		var art := TextureRect.new()
		art.texture = tex
		art.set_anchors_preset(Control.PRESET_FULL_RECT)
		art.expand_mode = TextureRect.EXPAND_IGNORE_SIZE
		# Leader art is a round token with the name and power printed on it:
		# show all of it (COVERED cropped the sides, power number included).
		art.stretch_mode = TextureRect.STRETCH_KEEP_ASPECT_CENTERED
		art.mouse_filter = Control.MOUSE_FILTER_IGNORE
		stack.add_child(art)
	else:
		var initials := _label("".join(Array(leader_name.split(" ", false)).slice(0, 2).map(func(w): return w.substr(0, 1))),
			int(size.y * 0.28), TEXT)
		initials.set_anchors_preset(Control.PRESET_FULL_RECT)
		initials.horizontal_alignment = HORIZONTAL_ALIGNMENT_CENTER
		initials.vertical_alignment = VERTICAL_ALIGNMENT_CENTER
		stack.add_child(initials)
	if tex != null:
		# The token already shows the power.
		if dead:
			chip.modulate = Color(1, 1, 1, 0.35)
		return chip
	var p := _label(str(power), 16 if size.x < 90 else 20, TEXT)
	p.set_anchors_preset(Control.PRESET_BOTTOM_RIGHT)
	p.offset_left = -26
	p.offset_top = -28
	p.add_theme_color_override("font_outline_color", Color.BLACK)
	p.add_theme_constant_override("outline_size", 6)
	stack.add_child(p)
	if dead:
		chip.modulate = Color(1, 1, 1, 0.35)
	return chip

## Makes `c` (a name, an icon, a row with both) open the faction's sheet.
static func mark_faction(c: Control, faction: String, note := "") -> void:
	c.set_meta("faction", faction)
	c.set_meta("note", note)
	c.mouse_default_cursor_shape = Control.CURSOR_POINTING_HAND
	if c.mouse_filter == Control.MOUSE_FILTER_IGNORE:
		c.mouse_filter = Control.MOUSE_FILTER_PASS

## Makes `to` (a button around a tile) show the same card or leader when
## inspected.
static func copy_subject(from: Control, to: Control) -> void:
	for key in ["card", "leader", "note"]:
		if from.has_meta(key):
			to.set_meta(key, from.get_meta(key))

static func _label(text: String, font_size: int, color: Color) -> Label:
	var l := Label.new()
	l.text = text
	l.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	l.mouse_filter = Control.MOUSE_FILTER_IGNORE
	l.add_theme_font_size_override("font_size", font_size)
	l.add_theme_color_override("font_color", color)
	return l
