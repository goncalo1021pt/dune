extends PanelContainer

# "Your faction" strip under the board (#54): identity and spice, your hand of
# treachery cards, your leaders, your traitors, and faction extras (Harkonnen
# captured leaders, Bene Gesserit prediction).
#
# Hidden information: this panel shows ONE faction's secrets (hand, traitors,
# prediction). The game screen decides whose: yours in Play mode, the faction
# currently deciding in hot-seat, nobody in Watch mode. Opponents' hand
# *sizes* are public and live in the side panel's faction table.
#
#   panel.show_player(snapshot_player_dict, skin_or_null)

const GameData := preload("res://scripts/game/game_data.gd")

const SAND := Color("#d9a75b")
const MUTED := Color("#8f8778")
const TEXT := Color("#e8dcc4")
const CARD_SIZE := Vector2(96, 134)
const LEADER_SIZE := Vector2(64, 80)
const HAND_LIMIT := {"Harkonnen": 8}   # everyone else: 4
const DEFAULT_HAND_LIMIT := 4

var faction_name := ""

var _skin = null
var _icon: TextureRect
var _name: Label
var _spice: Label
var _forces: Label
var _extra: Label
var _hand_title: Label
var _hand: HBoxContainer
var _leaders: GridContainer
var _traitors: Label

func _ready() -> void:
	_build()
	visible = false

## Fills the panel from one entry of snapshot["players"].
func show_player(player: Dictionary, skin = null) -> void:
	if _hand == null:
		_build()
	_skin = skin
	faction_name = str(player.get("faction_name", ""))
	_name.text = faction_name
	var icon: Texture2D = skin.faction_icon_texture(faction_name) if skin != null else null
	_icon.texture = icon
	_icon.visible = icon != null
	_spice.text = "%d spice" % int(player.get("spice", 0))
	var reserve: Dictionary = player.get("reserve", {})
	var res_text := "%d forces in reserve" % int(reserve.get("normal", 0))
	if int(reserve.get("elite", 0)) > 0:
		res_text += " + %d elite" % int(reserve.elite)
	_forces.text = res_text

	var cards: Array = player.get("treachery_cards", [])
	var limit: int = HAND_LIMIT.get(faction_name, DEFAULT_HAND_LIMIT)
	_hand_title.text = "Hand  %d/%d" % [cards.size(), limit]
	_clear(_hand)
	if cards.is_empty():
		_hand.add_child(_muted("No treachery cards"))
	for c in cards:
		_hand.add_child(_card_tile(str(c)))

	_clear(_leaders)
	for l in player.get("leaders_alive", []):
		_leaders.add_child(_leader_chip(l, false))
	for l in player.get("leaders_dead", []):
		_leaders.add_child(_leader_chip(l, true))

	var traitors: Array = player.get("traitor_cards", [])
	var parts: Array[String] = []
	for t in traitors:
		var owner := GameData.leader_faction(str(t))
		parts.append(str(t) + ("" if owner.is_empty() else " (%s)" % owner))
	_traitors.text = "Traitors: " + (", ".join(parts) if not parts.is_empty() else "none")

	var extras: Array[String] = []
	var captured: Array = player.get("captured_leaders", [])
	if not captured.is_empty():
		extras.append("Captured: " + ", ".join(captured.map(func(l): return str(l.get("name", "?")))))
	var pred: Dictionary = player.get("prediction", {})
	if bool(pred.get("set", false)):
		extras.append("You predicted %s wins on turn %d" % [str(pred.get("faction", "?")), int(pred.get("turn", 0))])
	_extra.text = "\n".join(extras)
	_extra.visible = not extras.is_empty()
	visible = true

func get_hand_names() -> Array:
	return _hand.get_children().filter(func(n): return n.has_meta("card")).map(func(n): return n.get_meta("card"))

func get_leader_names() -> Array:
	return _leaders.get_children().map(func(n): return n.get_meta("leader"))

# --- Building ---

func _build() -> void:
	if _hand != null:
		return
	custom_minimum_size.y = 236
	var row := HBoxContainer.new()
	row.add_theme_constant_override("separation", 24)
	add_child(row)

	# Identity: icon, name, spice, reserves, traitors, extras.
	var who := VBoxContainer.new()
	who.custom_minimum_size.x = 250
	who.add_theme_constant_override("separation", 4)
	row.add_child(who)
	var head := HBoxContainer.new()
	head.add_theme_constant_override("separation", 10)
	who.add_child(head)
	_icon = TextureRect.new()
	_icon.custom_minimum_size = Vector2(40, 40)
	_icon.expand_mode = TextureRect.EXPAND_IGNORE_SIZE
	_icon.stretch_mode = TextureRect.STRETCH_KEEP_ASPECT_CENTERED
	head.add_child(_icon)
	_name = Label.new()
	_name.add_theme_font_size_override("font_size", 26)
	_name.add_theme_color_override("font_color", SAND)
	head.add_child(_name)
	_spice = Label.new()
	_spice.add_theme_font_size_override("font_size", 22)
	who.add_child(_spice)
	_forces = _muted("")
	who.add_child(_forces)
	_traitors = _muted("")
	_traitors.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	who.add_child(_traitors)
	_extra = _muted("")
	_extra.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	who.add_child(_extra)

	# Hand: scrolls sideways (Harkonnen can hold 8).
	var hand_col := VBoxContainer.new()
	hand_col.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	row.add_child(hand_col)
	_hand_title = _muted("Hand")
	hand_col.add_child(_hand_title)
	var scroll := ScrollContainer.new()
	scroll.custom_minimum_size = Vector2(220, CARD_SIZE.y + 14)
	scroll.vertical_scroll_mode = ScrollContainer.SCROLL_MODE_DISABLED
	scroll.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	hand_col.add_child(scroll)
	_hand = HBoxContainer.new()
	_hand.add_theme_constant_override("separation", 8)
	scroll.add_child(_hand)

	# Leaders: alive first, dead dimmed.
	var leaders_col := VBoxContainer.new()
	row.add_child(leaders_col)
	leaders_col.add_child(_muted("Leaders"))
	_leaders = GridContainer.new()
	_leaders.columns = 3
	_leaders.add_theme_constant_override("h_separation", 6)
	_leaders.add_theme_constant_override("v_separation", 6)
	leaders_col.add_child(_leaders)

func _card_tile(card_name: String) -> Control:
	var info := GameData.card(card_name)
	var tile := PanelContainer.new()
	tile.custom_minimum_size = CARD_SIZE
	tile.set_meta("card", card_name)
	tile.tooltip_text = "%s\n%s\n\n%s" % [card_name, info.type, info.description]
	var tex: Texture2D = _skin.card_texture(card_name) if _skin != null else null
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
	style.content_margin_left = 8
	style.content_margin_right = 8
	style.content_margin_top = 8
	style.content_margin_bottom = 8
	tile.add_theme_stylebox_override("panel", style)
	var box := VBoxContainer.new()
	box.mouse_filter = Control.MOUSE_FILTER_IGNORE
	tile.add_child(box)
	var n := Label.new()
	n.text = card_name
	n.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	n.add_theme_font_size_override("font_size", 16)
	n.add_theme_color_override("font_color", TEXT)
	box.add_child(n)
	var t := Label.new()
	t.text = info.type
	t.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	t.add_theme_font_size_override("font_size", 12)
	t.add_theme_color_override("font_color", Color(TEXT, 0.7))
	box.add_child(t)
	return tile

func _leader_chip(l: Dictionary, dead: bool) -> Control:
	var leader_name := str(l.get("name", "?"))
	var chip := PanelContainer.new()
	chip.custom_minimum_size = LEADER_SIZE
	chip.set_meta("leader", leader_name)
	chip.tooltip_text = "%s, power %d%s%s" % [leader_name, int(l.get("power", 0)),
		" (dead)" if dead else "", " (has fought this turn)" if bool(l.get("has_battled", false)) else ""]
	var style := StyleBoxFlat.new()
	style.bg_color = Color(0.12, 0.13, 0.16)
	style.border_color = SAND if not dead else MUTED
	style.set_border_width_all(1)
	style.set_corner_radius_all(4)
	chip.add_theme_stylebox_override("panel", style)
	var stack := Control.new()
	stack.mouse_filter = Control.MOUSE_FILTER_IGNORE
	chip.add_child(stack)
	var tex: Texture2D = _skin.leader_texture(leader_name) if _skin != null else null
	if tex != null:
		var art := TextureRect.new()
		art.texture = tex
		art.set_anchors_preset(Control.PRESET_FULL_RECT)
		art.expand_mode = TextureRect.EXPAND_IGNORE_SIZE
		art.stretch_mode = TextureRect.STRETCH_KEEP_ASPECT_COVERED
		art.mouse_filter = Control.MOUSE_FILTER_IGNORE
		stack.add_child(art)
	else:
		var initials := Label.new()
		initials.text = "".join(Array(leader_name.split(" ", false)).slice(0, 2).map(func(w): return w.substr(0, 1)))
		initials.set_anchors_preset(Control.PRESET_FULL_RECT)
		initials.horizontal_alignment = HORIZONTAL_ALIGNMENT_CENTER
		initials.vertical_alignment = VERTICAL_ALIGNMENT_CENTER
		initials.add_theme_font_size_override("font_size", 22)
		stack.add_child(initials)
	var power := Label.new()
	power.text = str(int(l.get("power", 0)))
	power.set_anchors_preset(Control.PRESET_BOTTOM_RIGHT)
	power.offset_left = -24
	power.offset_top = -24
	power.add_theme_font_size_override("font_size", 16)
	power.add_theme_color_override("font_outline_color", Color.BLACK)
	power.add_theme_constant_override("outline_size", 6)
	stack.add_child(power)
	if dead:
		chip.modulate = Color(1, 1, 1, 0.35)
	return chip

func _muted(text: String) -> Label:
	var l := Label.new()
	l.text = text
	l.add_theme_font_size_override("font_size", 15)
	l.add_theme_color_override("font_color", MUTED)
	return l

static func _clear(n: Node) -> void:
	for c in n.get_children():
		n.remove_child(c)
		c.queue_free()

## Worst-case sample (Harkonnen: 8 cards, captured leaders) for layout checks.
static func sample_player() -> Dictionary:
	return {
		"faction_name": "Harkonnen", "spice": 120,
		"reserve": {"normal": 20, "elite": 0},
		"treachery_cards": ["Lasgun", "Chaumas", "Shield", "Snooper", "Karama", "Hajr", "Weather Control", "Tleilaxu Ghola"],
		"traitor_cards": ["Duncan Idaho", "Bashar", "Wanna Yueh"],
		"leaders_alive": [{"name": "Feyd-Rautha", "power": 6}, {"name": "Beast Rabban", "power": 4},
			{"name": "Piter de Vries", "power": 3}, {"name": "Captain Iakin Nefud", "power": 2}],
		"leaders_dead": [{"name": "Umman Kudu", "power": 1}],
		"captured_leaders": [{"name": "Lady Jessica", "power": 5}, {"name": "Stilgar", "power": 7}],
	}
