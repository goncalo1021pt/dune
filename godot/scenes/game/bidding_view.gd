extends PanelContainer

# Bidding screen (#93, #155): covers the board for the whole auction, with each
# bid as it happens, and asks for yours when it's your turn.
# Shows the card up for auction (face down; Atreides see it, by prescience),
# the high bid and who holds it, who is still in, this card's bids so far,
# your spice and hand room, and one-click bids: Pass, the minimum raise,
# +2, +5, or any amount on the slider (Enter bids it).
#
# game.gd sends it the bid question (topic "bidding.bid", whose context has
# the auction: card_number, card_count, current_bid, high_bidder, still_in,
# spice, hand, hand_limit, and card for Atreides) and the auction's events
# (handle_event), which are enough to follow it.
#   if view.handles(req): view.show_decision(req); value = await view.submitted
#   if view.auction_open(): view.watch(status)     between questions
#
# Hidden information: the card is face down unless this viewer knows it (the
# event's private_details), or the player being asked foresees it (hot-seat:
# only while they are asked).

signal submitted(value: String)

const CardArt := preload("res://scripts/ui/card_art.gd")

const SAND := Color("#d9a75b")
const MUTED := Color("#8f8778")
const TEXT := Color("#e8dcc4")
const CARD := Vector2(150, 210)
const HISTORY_LINES := 8

## The button tests press (Pass): see press_primary().
var primary: Button = null
## This card's bids and passes so far, oldest first.
var history: Array[String] = []

## Your faction in Play mode ("" otherwise).
var you := ""

var _skin = null
var _req: Dictionary = {}
## The auction so far: {number, count, bid, high, still_in, card, winner, price}; {} = none.
var auction: Dictionary = {}
## Stays open between your bids (a paced game).
var keep_open := false
var _controls: Control
var _waiting: Label
var _title: Label
var _card_slot: CenterContainer
var _bid_big: Label
var _bid_by: Label
var _you: Label
var _bidders: HFlowContainer
var _history: Label
var _slider: HSlider
var _slider_value: Label
var _bid_button: Button
var _quick: HBoxContainer

func _ready() -> void:
	_build()
	visible = false

func set_skin(skin) -> void:
	_skin = skin

func handles(req: Dictionary) -> bool:
	return str(req.get("topic", "")) == "bidding.bid"

## Auction events, to keep this card's history: BIDDING_STARTED (a new card)
## clears it, BID_PLACED / PLAYER_PASSED add a line. `secret`: this viewer
## knows the event's secret.
func handle_event(ev: Dictionary, secret := false) -> void:
	var type := str(ev.get("type", ""))
	if type == "PHASE_STARTED":
		auction = {}
	if str(ev.get("phase", "")) != "BIDDING":
		return
	var d: Dictionary = ev.get("details", {})
	var known: Dictionary = ev.get("private_details", {}) if secret else {}
	var who := str(ev.get("player_faction", ""))
	match type:
		"BIDDING_STARTED":
			history.clear()
			auction = {"number": str(d.get("card_number", "?")), "count": str(d.get("card_count", "?")), "bid": 0, "high": "",
				"still_in": Array(str(d.get("bidders", "")).split(",", false)), "card": str(known.get("card", "")), "winner": ""}
		"BID_PLACED":
			history.append(str(ev.get("message", "")))
			auction["bid"] = int(d.get("bid", 0))
			auction["high"] = who
		"PLAYER_PASSED":
			history.append(str(ev.get("message", "")))
			auction.get("still_in", []).erase(who)
		"CARD_WON":
			history.append(str(ev.get("private_message" if secret else "message", "")))
			if d.has("price") and not auction.is_empty():
				auction["winner"] = who
				auction["price"] = int(d.price)
				if known.has("card"):
					auction["card"] = str(known.card)
		"BIDDING_ENDED":
			auction = {}
		_:
			# What else happens at the auction: who is paid, cards played.
			var text := str(ev.get("private_message" if secret else "message", ""))
			if not auction.is_empty() and not text.is_empty():
				history.append(text)

## A card is up for auction.
func auction_open() -> bool:
	return not auction.is_empty()

func is_asking() -> bool:
	return visible and not _req.is_empty()

## Shows the auction without asking anything. `status` is a line about you.
func watch(status := "") -> void:
	if _title == null:
		_build()
	_req = {}
	primary = null
	_show_auction(str(auction.get("card", "")))
	_you.text = status
	_controls.visible = false
	var you_in: bool = auction.still_in.has(you)
	_waiting.text = "" if you.is_empty() or not str(auction.winner).is_empty() else \
		("You are still bidding" if you_in else "You are out of this auction")
	_waiting.visible = true
	visible = true

func show_decision(req: Dictionary) -> void:
	if _title == null:
		_build()
	_req = req
	var c: Dictionary = req.get("context", {})
	var current := int(c.get("current_bid", 0))
	var spice := int(req.get("int_max", c.get("spice", 0)))
	var high := str(c.get("high_bidder", ""))
	# The question says it all, also without the events before it.
	auction.merge({"number": str(c.get("card_number", "?")), "count": str(c.get("card_count", "?")), "bid": current,
		"high": high, "still_in": Array(str(c.get("still_in", "")).split(",", false)), "winner": ""}, true)
	var seen := str(c.get("card", ""))
	_show_auction(seen)
	_controls.visible = true
	_waiting.visible = false
	# `spice` (int_max) is what you can bid: your own plus what your ally lets you use (#107).
	var from_ally := int(c.get("ally_spice", 0))
	# ... and what the Emperor backs you with (house rule, #124).
	var from_backer := int(c.get("backer_spice", 0))
	var extras := PackedStringArray()
	if from_ally > 0:
		extras.append("+%d from your ally" % from_ally)
	if from_backer > 0:
		extras.append("+%d from the Emperor" % from_backer)
	# With a Karama you may bid past your means, so the limit isn't what you have.
	var karama := str(c.get("karama", "")) == "1"
	var spice_text := "%d spice" % int(c.get("spice", spice - from_ally - from_backer))
	if not extras.is_empty():
		spice_text += " (%s)" % ", ".join(extras)
	_you.text = "You have %s · hand %s/%s%s" % [spice_text, str(c.get("hand", "?")), str(c.get("hand_limit", "?")),
		("\nYou foresee: " + seen) if not seen.is_empty() else ""]
	if karama:
		_you.text += "\nKarama: you may bid more than you have, and take the card without paying"

	# Bids: the minimum raise up to all your spice.
	var lo := current + 1
	_slider.min_value = lo
	_slider.max_value = maxi(lo, spice)
	_slider.value = lo
	_slider_value.text = str(lo)
	_clear(_quick)
	var pass_b := _button("Pass")
	pass_b.pressed.connect(func(): _answer(0))
	_quick.add_child(pass_b)
	primary = pass_b
	var offered := {}
	for step in [1, 2, 5]:
		var amount: int = current + int(step)
		if amount > spice or offered.has(amount):
			continue
		offered[amount] = true
		var b := _button("Bid %d" % amount)
		b.set_meta("bid", amount)
		b.pressed.connect(func(): _answer(amount))
		_quick.add_child(b)
	visible = true
	_slider.grab_focus.call_deferred()

# The part that is the same whether you are asked or not. `card`: its name, if
# it may be shown face up.
func _show_auction(card: String) -> void:
	_title.text = "Auction · card %s of %s" % [auction.number, auction.count]
	_clear(_card_slot)
	_card_slot.add_child(CardArt.card_tile(card, _skin, CARD) if not card.is_empty() else CardArt.blank_tile("?", CARD, true))
	var won := str(auction.get("winner", ""))
	if not card.is_empty() and won.is_empty():
		_card_slot.get_child(0).set_meta("note", "You foresee this card (Atreides prescience).")
	var high := str(auction.high)
	if not won.is_empty():
		_bid_big.text = str(auction.price)
		_bid_by.text = "%s wins the card" % won if won != you else "You win the card"
	else:
		_bid_big.text = str(auction.bid) if not high.is_empty() else "—"
		_bid_by.text = ("high bid by %s" % high) if not high.is_empty() else "No bid yet"
	_clear(_bidders)
	for f in auction.still_in:
		_bidders.add_child(_chip(f, f == high))
	var shown := history.slice(maxi(0, history.size() - HISTORY_LINES))
	_history.text = "\n".join(shown) if not shown.is_empty() else "No bids on this card yet."

func press_primary() -> void:
	if is_asking() and primary != null:
		primary.pressed.emit()

func _answer(amount: int) -> void:
	_req = {}
	if keep_open and auction_open():
		get_viewport().gui_release_focus()
		# In hot-seat the next player must not read your spice.
		watch(_you.text.get_slice("\n", 0) if not you.is_empty() else "")
	else:
		visible = false
	submitted.emit(str(amount))

func _unhandled_input(event: InputEvent) -> void:
	# Enter bids the slider's amount.
	if is_asking() and event.is_action_pressed("ui_accept"):
		get_viewport().set_input_as_handled()
		_answer(int(_slider.value))

# --- Building ---

func _build() -> void:
	if _title != null:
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

	var root := VBoxContainer.new()
	root.alignment = BoxContainer.ALIGNMENT_CENTER
	root.add_theme_constant_override("separation", 16)
	add_child(root)
	_title = _label("", 34, SAND)
	_title.horizontal_alignment = HORIZONTAL_ALIGNMENT_CENTER
	root.add_child(_title)

	var row := HBoxContainer.new()
	row.alignment = BoxContainer.ALIGNMENT_CENTER
	row.add_theme_constant_override("separation", 32)
	root.add_child(row)
	_card_slot = CenterContainer.new()
	row.add_child(_card_slot)
	var status := VBoxContainer.new()
	status.add_theme_constant_override("separation", 6)
	status.size_flags_vertical = Control.SIZE_SHRINK_CENTER
	row.add_child(status)
	status.add_child(_label("Current bid", 16, MUTED))
	_bid_big = _label("", 64, TEXT)
	status.add_child(_bid_big)
	_bid_by = _label("", 18, SAND)
	status.add_child(_bid_by)
	_you = _label("", 18, TEXT)
	status.add_child(_you)

	var bidders_box := VBoxContainer.new()
	root.add_child(bidders_box)
	var bt := _label("Still bidding", 16, MUTED)
	bt.horizontal_alignment = HORIZONTAL_ALIGNMENT_CENTER
	bidders_box.add_child(bt)
	_bidders = HFlowContainer.new()
	_bidders.alignment = FlowContainer.ALIGNMENT_CENTER
	_bidders.add_theme_constant_override("h_separation", 10)
	_bidders.add_theme_constant_override("v_separation", 6)
	bidders_box.add_child(_bidders)

	_history = _label("", 15, MUTED)
	_history.horizontal_alignment = HORIZONTAL_ALIGNMENT_CENTER
	_history.custom_minimum_size.y = 22 * HISTORY_LINES
	root.add_child(_history)

	# Your bid, or a line about it while others bid; the same height, so
	# nothing jumps.
	var bottom := PanelContainer.new()
	bottom.add_theme_stylebox_override("panel", StyleBoxEmpty.new())
	bottom.custom_minimum_size.y = 112
	root.add_child(bottom)
	_waiting = _label("", 18, MUTED)
	_waiting.horizontal_alignment = HORIZONTAL_ALIGNMENT_CENTER
	bottom.add_child(_waiting)
	_controls = VBoxContainer.new()
	_controls.add_theme_constant_override("separation", 16)
	bottom.add_child(_controls)

	_quick = HBoxContainer.new()
	_quick.alignment = BoxContainer.ALIGNMENT_CENTER
	_quick.add_theme_constant_override("separation", 10)
	_controls.add_child(_quick)

	var custom := HBoxContainer.new()
	custom.alignment = BoxContainer.ALIGNMENT_CENTER
	custom.add_theme_constant_override("separation", 10)
	_controls.add_child(custom)
	custom.add_child(_label("Or bid", 16, MUTED))
	_slider = HSlider.new()
	_slider.step = 1.0
	_slider.custom_minimum_size = Vector2(280, 32)
	_slider.size_flags_vertical = Control.SIZE_SHRINK_CENTER
	_slider.value_changed.connect(func(v):
		_slider_value.text = str(int(v))
		_bid_button.text = "Bid %d" % int(v))
	custom.add_child(_slider)
	_slider_value = _label("", 22, TEXT)
	_slider_value.custom_minimum_size.x = 40
	custom.add_child(_slider_value)
	_bid_button = _button("Bid")
	_bid_button.pressed.connect(func(): _answer(int(_slider.value)))
	custom.add_child(_bid_button)

func _chip(faction: String, high: bool) -> Control:
	var box := HBoxContainer.new()
	box.add_theme_constant_override("separation", 6)
	CardArt.mark_faction(box, faction)   # its sheet (#98)
	var tex: Texture2D = _skin.faction_icon_texture(faction) if _skin != null else null
	if tex != null:
		var icon := TextureRect.new()
		icon.texture = tex
		icon.custom_minimum_size = Vector2(24, 24)
		icon.expand_mode = TextureRect.EXPAND_IGNORE_SIZE
		icon.stretch_mode = TextureRect.STRETCH_KEEP_ASPECT_CENTERED
		box.add_child(icon)
	box.add_child(_label(faction + ("  (high bid)" if high else ""), 17, SAND if high else TEXT))
	return box

func _button(text: String) -> Button:
	var b := Button.new()
	b.text = text
	b.custom_minimum_size = Vector2(120, 48)
	return b

func _label(text: String, font_size: int, color: Color) -> Label:
	var l := Label.new()
	l.text = text
	l.add_theme_font_size_override("font_size", font_size)
	l.add_theme_color_override("font_color", color)
	return l

static func _clear(n: Node) -> void:
	for c in n.get_children():
		n.remove_child(c)
		c.queue_free()

## Worst-case sample for layout checks: Atreides seeing the card, six bidders.
func show_sample() -> void:
	history.assign(["Harkonnen bids 2", "Fremen passes", "Emperor bids 5", "Spacing Guild bids 6",
		"Bene Gesserit passes", "Harkonnen bids 8", "Emperor bids 11", "Spacing Guild bids 12", "Harkonnen bids 14"])
	show_decision({"topic": "bidding.bid", "kind": "int", "actor_index": 0, "int_min": 0, "int_max": 40,
		"context": {"card_number": "3", "card_count": "6", "current_bid": "14", "high_bidder": "Harkonnen",
			"still_in": "Atreides,Harkonnen,Emperor,Spacing Guild", "spice": "40", "hand": "3", "hand_limit": "4",
			"card": "Weather Control"}})
