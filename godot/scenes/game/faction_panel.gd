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

const CardArt := preload("res://scripts/ui/card_art.gd")
const NameLinks := preload("res://scripts/ui/name_links.gd")
const GameData := preload("res://scripts/game/game_data.gd")

const SAND := Color("#d9a75b")
const MUTED := Color("#8f8778")
const CARD_SIZE := Vector2(96, 134)
const LEADER_SIZE := Vector2(64, 80)
const TRAITOR_SIZE := Vector2(46, 58)
const HAND_LIMIT := {"Harkonnen": 8}   # everyone else: 4
const DEFAULT_HAND_LIMIT := 4

var faction_name := ""

var _skin = null
var _shown: Dictionary = {}
var _icon: TextureRect
var _name: Label
var _spice: Label
var _forces: Label
var _extra: RichTextLabel
var _hand_title: Label
var _hand: HBoxContainer
var _leaders: GridContainer
var _traitors: HBoxContainer
var _safe: HBoxContainer
var _safe_title: Label

func _ready() -> void:
	_build()
	visible = false

## Fills the panel from one entry of snapshot["players"].
func show_player(player: Dictionary, skin = null) -> void:
	if _hand == null:
		_build()
	# Rebuilt only when something changed: the game refreshes after every event.
	if visible and player == _shown and skin == _skin:
		return
	_shown = player.duplicate(true)
	_skin = skin
	faction_name = str(player.get("faction_name", ""))
	_name.text = faction_name
	CardArt.mark_faction(_name.get_parent(), faction_name)   # its sheet (#98)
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

	_clear(_traitors)
	var traitors: Array = player.get("traitor_cards", [])
	for t in traitors:
		_traitors.add_child(_traitor_tile(str(t), false))
	if traitors.is_empty():
		_traitors.add_child(_muted("none"))
	_clear(_safe)
	var safe: Array = player.get("traitors_discarded", [])
	for t in safe:
		_safe.add_child(_traitor_tile(str(t), true))
	_safe.visible = not safe.is_empty()
	_safe_title.visible = not safe.is_empty()

	var extras: Array[String] = []
	var captured: Array = player.get("captured_leaders", [])
	if not captured.is_empty():
		extras.append("Captured: " + ", ".join(captured.map(func(l): return str(l.get("name", "?")))))
	var ally := str(player.get("ally", ""))
	if not ally.is_empty():
		extras.append("Allied with " + ally + ": 4 strongholds between you win")
	var kh: Dictionary = player.get("kwisatz_haderach", {})
	if not kh.is_empty():
		if not bool(kh.get("active", false)):
			extras.append("Kwisatz Haderach: %d of %d forces lost in battle" % [int(kh.get("losses", 0)), int(kh.get("needed", 7))])
		elif bool(kh.get("alive", true)):
			extras.append("Kwisatz Haderach: ready to join a leader (+2)")
		else:
			extras.append("Kwisatz Haderach: killed; revive it like a leader")
	var pred: Dictionary = player.get("prediction", {})
	if bool(pred.get("set", false)):
		extras.append("You predicted %s wins on turn %d" % [str(pred.get("faction", "?")), int(pred.get("turn", 0))])
	_extra.text = NameLinks.link(NameLinks.escape("\n".join(extras)))
	_extra.visible = not extras.is_empty()
	visible = true

func _traitor_tile(leader: String, discarded: bool) -> Control:
	var owner := GameData.leader_faction(leader)
	var tile := CardArt.leader_tile(leader, GameData.leader_power(leader), _skin, TRAITOR_SIZE, false,
		"Not a traitor: you discarded this card." if discarded
		else ("Your own leader: no effect as a traitor." if owner == faction_name else "Your traitor: secretly works for you."))
	if discarded:
		tile.modulate = Color(1, 1, 1, 0.45)
	return tile

func get_traitor_names() -> Array:
	return _traitors.get_children().filter(func(n): return n.has_meta("leader")).map(func(n): return n.get_meta("leader"))

func get_safe_names() -> Array:
	return _safe.get_children().map(func(n): return n.get_meta("leader"))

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
	_extra = RichTextLabel.new()
	_extra.bbcode_enabled = true
	_extra.fit_content = true
	_extra.add_theme_font_size_override("normal_font_size", 15)
	_extra.add_theme_color_override("default_color", MUTED)
	NameLinks.watch(_extra)
	who.add_child(_extra)

	# Hand: scrolls sideways (Harkonnen can hold 8).
	var hand_col := VBoxContainer.new()
	hand_col.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	row.add_child(hand_col)
	_hand_title = _muted("Hand")
	hand_col.add_child(_hand_title)
	var scroll := ScrollContainer.new()
	scroll.custom_minimum_size = Vector2(140, CARD_SIZE.y + 14)
	scroll.vertical_scroll_mode = ScrollContainer.SCROLL_MODE_DISABLED
	scroll.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	hand_col.add_child(scroll)
	_hand = HBoxContainer.new()
	_hand.add_theme_constant_override("separation", 8)
	scroll.add_child(_hand)

	# Traitors: the ones you hold, and the ones you drew and discarded (no
	# one's traitor: those leaders are safe to fight).
	var traitor_col := VBoxContainer.new()
	traitor_col.add_theme_constant_override("separation", 4)
	row.add_child(traitor_col)
	traitor_col.add_child(_muted("Traitors"))
	_traitors = HBoxContainer.new()
	_traitors.add_theme_constant_override("separation", 6)
	traitor_col.add_child(_traitors)
	_safe_title = _muted("Not traitors")
	_safe_title.mouse_filter = Control.MOUSE_FILTER_PASS
	_safe_title.tooltip_text = "Traitor cards you drew and didn't keep. They left the game, so these leaders are no one's traitor."
	traitor_col.add_child(_safe_title)
	_safe = HBoxContainer.new()
	_safe.add_theme_constant_override("separation", 6)
	traitor_col.add_child(_safe)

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
	return CardArt.card_tile(card_name, _skin, CARD_SIZE)

func _leader_chip(l: Dictionary, dead: bool) -> Control:
	return CardArt.leader_tile(str(l.get("name", "?")), int(l.get("power", 0)), _skin, LEADER_SIZE, dead,
		"Has fought this turn" if bool(l.get("has_battled", false)) else "")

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
		"traitor_cards": ["Duncan Idaho", "Bashar", "Wanna Yueh", "Stilgar"],
		# Harkonnen never discards; here only to lay out the widest panel.
		"traitors_discarded": ["Otheym", "Count Hasimir Fenring", "Master Bewt"],
		"leaders_alive": [{"name": "Feyd-Rautha", "power": 6}, {"name": "Beast Rabban", "power": 4},
			{"name": "Piter de Vries", "power": 3}, {"name": "Captain Iakin Nefud", "power": 2}],
		"leaders_dead": [{"name": "Umman Kudu", "power": 1}],
		"captured_leaders": [{"name": "Lady Jessica", "power": 5}, {"name": "Stilgar", "power": 7}],
	}
