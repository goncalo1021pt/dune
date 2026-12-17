extends Control

# What a phase puts on the table (#155), over the map: the factions and what
# they are dealt at setup, the dials or card that move the storm, the Spice
# cards as they are turned over, and who receives CHOAM Charity. Battles and
# auctions have their own screens.
#
#   start_setup(players)   the table at the start of the game
#   note(ev, secret)       follow an event (also ones that aren't shown)
#   turns_up(ev)           this event shows a card or dial first, and only
#                          then what it did to the board (game.gd waits)
#   show_stage() / visible = false
#
# Secrets (your cards and traitors, the Fremen's next storm card) come from an
# event's private_details, which note() reads only when `secret` says this
# viewer knows them. It ignores the mouse, except for cards and leaders, which
# can be read.

const CardArt := preload("res://scripts/ui/card_art.gd")
const FactionSheet := preload("res://scripts/ui/faction_sheet.gd")
const GameData := preload("res://scripts/game/game_data.gd")
const TurnedCard := preload("res://scripts/ui/turned_card.gd")

const SAND := Color("#d9a75b")
const MUTED := Color("#b5ab97")
const TEXT := Color("#e8dcc4")
const GREEN := Color("#8fbf6a")

const BIG_CARD := Vector2(150, 206)
const SMALL_CARD := Vector2(40, 56)
const SIDE_WIDTH := 190.0

## Your faction in Play mode; "" when hot-seat or watching.
var you := ""
var skin = null

## What is on the table: "", "setup", "storm", "spice" or "charity".
var kind := ""
var seats: Array = []      # setup: {faction, who, cards, traitors, seen_cards, seen_traitors}
var storm: Dictionary = {} # {move, dials, weather_control, next}
var spice: Array = []      # cards turned this phase: {card, spice, pile, text}
var charity: Array = []    # {faction, amount}

var _center: CenterContainer
var _side: MarginContainer

func _ready() -> void:
	mouse_filter = Control.MOUSE_FILTER_IGNORE
	_center = CenterContainer.new()
	_center.set_anchors_preset(Control.PRESET_FULL_RECT)
	_center.mouse_filter = Control.MOUSE_FILTER_IGNORE
	add_child(_center)
	_side = MarginContainer.new()
	_side.mouse_filter = Control.MOUSE_FILTER_IGNORE
	_side.position = Vector2(14, 84)   # below the caption
	add_child(_side)
	visible = false

## The factions in play, from the snapshot.
func start_setup(players: Array, watching: bool) -> void:
	seats.clear()
	for p in players:
		var f := str(p.get("faction_name", ""))
		var who := "you" if f == you else ("player" if bool(p.get("human", false)) and not watching else "AI")
		seats.append({"faction": f, "who": who, "cards": 0, "traitors": 0, "seen_cards": [], "seen_traitors": []})
	kind = "setup"

## Whether what this event turned up is shown before its effect on the board.
func turns_up(ev: Dictionary) -> bool:
	var d: Dictionary = ev.get("details", {})
	return (str(ev.get("type", "")) in ["STORM_PLACED", "STORM_MOVED"] and d.has("move")) or _is_spice_card(ev)

static func _is_spice_card(ev: Dictionary) -> bool:
	return str(ev.get("type", "")) in ["SPICE_BLOWN", "WORM_APPEARED"] and ev.get("details", {}).has("card")

func note(ev: Dictionary, secret: bool) -> void:
	var type := str(ev.get("type", ""))
	var d: Dictionary = ev.get("details", {})
	var hidden: Dictionary = ev.get("private_details", {}) if secret else {}
	if type in ["TURN_STARTED", "PHASE_STARTED", "FORCES_PLACED"]:
		kind = ""
		storm = {}
		spice.clear()
		charity.clear()
	elif str(ev.get("phase", "")) == "SETUP":
		for s in seats:
			if s.faction == str(ev.get("player_faction", "")):
				for what in ["cards", "traitors"]:
					if d.has(what):
						s[what] = int(d[what])
						s["seen_" + what] = Array(str(hidden.get(what, "")).split(",", false))
	elif type in ["STORM_PLACED", "STORM_MOVED"]:
		kind = "storm"
		storm = d.duplicate()
	elif hidden.has("storm_card"):
		kind = "storm"
		storm["next"] = int(hidden.storm_card)
	elif _is_spice_card(ev):
		kind = "spice"
		spice.append({"card": str(d.card), "spice": int(d.get("spice", 0)), "pile": str(d.get("pile", "")), "text": str(ev.get("message", ""))})
	elif type == "SPICE_CHARITY":
		kind = "charity"
		if not str(ev.get("player_faction", "")).is_empty():
			charity.append({"faction": str(ev.player_faction), "amount": int(ev.get("spice_value", 0))})

## Puts it on screen; `turning` flips the newest card over.
func show_stage(turning := false) -> void:
	for box in [_center, _side]:
		for c in box.get_children():
			box.remove_child(c)
			c.queue_free()
	visible = not kind.is_empty()
	match kind:
		"setup":
			_center.add_child(_setup_table())
		"storm":
			_side.add_child(_storm_panel(turning))
		"spice":
			_side.add_child(_spice_panel(turning))
		"charity":
			_side.add_child(_charity_panel())

# --- Setup ---

func _setup_table() -> Control:
	var panel := _panel(24)
	var box := _column(10)
	panel.add_child(box)
	box.add_child(_label("The factions of Arrakis", 30, SAND))
	var grid := GridContainer.new()
	grid.mouse_filter = Control.MOUSE_FILTER_IGNORE
	grid.columns = 3
	grid.add_theme_constant_override("h_separation", 36)
	grid.add_theme_constant_override("v_separation", 8)
	box.add_child(grid)
	for heading in ["", "Treachery Cards", "Traitors"]:
		grid.add_child(_label(heading, 15, MUTED))
	for s in seats:
		var who := HBoxContainer.new()
		who.mouse_filter = Control.MOUSE_FILTER_IGNORE
		who.add_theme_constant_override("separation", 12)
		who.custom_minimum_size = Vector2(250, SMALL_CARD.y)
		who.add_child(FactionSheet.icon(s.faction, skin, 40))
		var names := _column(0)
		names.alignment = BoxContainer.ALIGNMENT_CENTER
		var name_label := _label(s.faction, 20, SAND if s.who == "you" else TEXT)
		name_label.horizontal_alignment = HORIZONTAL_ALIGNMENT_LEFT
		names.add_child(name_label)
		var by := _label(s.who, 14, MUTED)
		by.horizontal_alignment = HORIZONTAL_ALIGNMENT_LEFT
		names.add_child(by)
		who.add_child(names)
		grid.add_child(who)
		grid.add_child(_dealt(s.cards, s.seen_cards, func(n): return CardArt.card_tile(n, skin, SMALL_CARD)))
		grid.add_child(_dealt(s.traitors, s.seen_traitors, func(n):
			return CardArt.leader_tile(n, GameData.leader_power(n), skin, Vector2(SMALL_CARD.y, SMALL_CARD.y))))
	return panel

# What a faction was dealt: face down, unless you know it.
func _dealt(count: int, seen: Array, tile: Callable) -> HBoxContainer:
	var row := HBoxContainer.new()
	row.mouse_filter = Control.MOUSE_FILTER_IGNORE
	row.add_theme_constant_override("separation", 6)
	row.custom_minimum_size = Vector2(150, SMALL_CARD.y)
	for i in count:
		row.add_child(tile.call(str(seen[i])) if i < seen.size() else CardArt.blank_tile("", SMALL_CARD, true))
	return row

# --- Storm ---

func _storm_panel(turning: bool) -> Control:
	var box := _side_box("The storm")
	if storm.has("move"):
		if storm.has("weather_control"):
			var tile := CardArt.card_tile("Weather Control", skin, BIG_CARD)
			tile.size_flags_horizontal = Control.SIZE_SHRINK_CENTER
			box.add_child(tile)
		elif storm.has("dials"):
			var row := HBoxContainer.new()
			row.mouse_filter = Control.MOUSE_FILTER_IGNORE
			row.alignment = BoxContainer.ALIGNMENT_CENTER
			row.add_theme_constant_override("separation", 10)
			for n in str(storm.dials).split(","):
				var dial := TurnedCard.new()
				dial.setup(TurnedCard.DIAL, n, "", Vector2(70, 70))
				row.add_child(dial)
				if turning:
					dial.turn_over()
			box.add_child(row)
		else:
			box.add_child(_turned(TurnedCard.STORM, str(storm.move), "", BIG_CARD, turning))
		var n := int(storm.move)
		box.add_child(_label("%d sector%s" % [n, "" if n == 1 else "s"], 22, TEXT))
	if storm.has("next"):
		box.add_child(_label("Next turn's Storm Card", 15, MUTED))
		box.add_child(_turned(TurnedCard.STORM, str(storm.next), "", BIG_CARD, not storm.has("seen")))
		box.add_child(_label("Only you see this" if not you.is_empty() else "Only the Fremen see this", 14, SAND))
		storm["seen"] = true
	return box.get_parent()

# --- Spice Blow ---

func _spice_panel(turning: bool) -> Control:
	var newest: Dictionary = spice.back()
	var box := _side_box("Spice Blow" + (" " + newest.pile if not newest.pile.is_empty() else ""))
	if newest.card == "Shai-Hulud":
		box.add_child(_turned(TurnedCard.WORM, "", "Shai-Hulud", BIG_CARD, turning))
	else:
		box.add_child(_turned(TurnedCard.SPICE, str(newest.spice), newest.card, BIG_CARD, turning))
	# What was turned over before it, newest first.
	for i in range(spice.size() - 2, maxi(-1, spice.size() - 6), -1):
		var c: Dictionary = spice[i]
		box.add_child(_label(c.card if c.card == "Shai-Hulud" else "%s  %d" % [c.card, c.spice], 14, MUTED, true))
	return box.get_parent()

# --- CHOAM Charity ---

func _charity_panel() -> Control:
	var box := _side_box("CHOAM Charity")
	if charity.is_empty():
		box.add_child(_label("Nobody needs it", 18, MUTED))
	for c in charity:
		var row := HBoxContainer.new()
		row.mouse_filter = Control.MOUSE_FILTER_IGNORE
		row.add_theme_constant_override("separation", 8)
		row.add_child(FactionSheet.icon(c.faction, skin, 28))
		var name_label := _label(c.faction, 16, SAND if c.faction == you else TEXT)
		name_label.size_flags_horizontal = Control.SIZE_EXPAND_FILL
		name_label.horizontal_alignment = HORIZONTAL_ALIGNMENT_LEFT
		row.add_child(name_label)
		row.add_child(_label("+%d" % c.amount, 22, GREEN))
		box.add_child(row)
	return box.get_parent()

# --- Helpers ---

func _turned(what: String, number: String, caption: String, card_size: Vector2, turning: bool) -> Control:
	var card := TurnedCard.new()
	card.setup(what, number, caption, card_size)
	card.size_flags_horizontal = Control.SIZE_SHRINK_CENTER
	if turning:
		card.turn_over()
	return card

func _side_box(title: String) -> VBoxContainer:
	var panel := _panel(14)
	var box := _column(8)
	box.custom_minimum_size.x = SIDE_WIDTH
	panel.add_child(box)
	box.add_child(_label(title, 22, SAND))
	return box

func _column(gap: int) -> VBoxContainer:
	var box := VBoxContainer.new()
	box.mouse_filter = Control.MOUSE_FILTER_IGNORE
	box.add_theme_constant_override("separation", gap)
	return box

func _panel(margin: int) -> PanelContainer:
	var p := PanelContainer.new()
	p.mouse_filter = Control.MOUSE_FILTER_IGNORE
	var style := StyleBoxFlat.new()
	style.bg_color = Color(0.035, 0.04, 0.05, 0.92)
	style.border_color = Color(SAND, 0.6)
	style.set_border_width_all(1)
	style.set_corner_radius_all(8)
	style.set_content_margin_all(margin)
	p.add_theme_stylebox_override("panel", style)
	return p

func _label(text: String, font_size: int, color: Color, wrap := false) -> Label:
	var l := Label.new()
	l.text = text
	l.mouse_filter = Control.MOUSE_FILTER_IGNORE
	l.horizontal_alignment = HORIZONTAL_ALIGNMENT_CENTER
	l.vertical_alignment = VERTICAL_ALIGNMENT_CENTER
	if wrap:
		l.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	l.add_theme_font_size_override("font_size", font_size)
	l.add_theme_color_override("font_color", color)
	return l

## Worst case for layout checks: six factions, yours with the Harkonnen's
## eight cards' worth of traitors and cards.
func show_sample() -> void:
	you = "Harkonnen"
	start_setup(["Atreides", "Harkonnen", "Fremen", "Emperor", "Spacing Guild", "Bene Gesserit"].map(
		func(f): return {"faction_name": f, "human": true}), false)
	for s in seats:
		s.cards = 2
		s.traitors = 4 if s.faction == you else 1
	seats[1].seen_cards = ["Lasgun", "Trip to Gamont"]
	seats[1].seen_traitors = ["Duncan Idaho", "Stilgar", "Margot Lady Fenring", "Hasimir Fenring"]
	show_stage()
