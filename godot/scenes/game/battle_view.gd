extends PanelContainer

# Battle screen (#56): covers the board while a battle involving a human
# seat is fought. Shows both sides (faction, role, forces), each side's plan
# (leader, weapon, defense, dial), asks your plan questions with dedicated
# controls (leader portraits, card tiles, the battle wheel, traitor call,
# keep-card), then the reveal and the result, until you press Continue.
#
# Driven by game.gd from engine events (details in snapshot_schema.md):
#   BATTLE_STARTED          -> start(ev, viewer_faction)
#   BATTLE_PLANS_REVEALED,
#   TRAITOR_REVEALED,
#   BATTLE_RESOLVED         -> handle_event(ev)
# and by decisions whose topic is in TOPICS:
#   if view.handles(req): view.show_decision(req); value = await view.submitted
# Before anything else is shown, game.gd awaits finish(), which waits for
# Continue when a result is on screen.
#
# Hidden information: the opponent's plan is shown only once revealed. In
# hot-seat both sides may be human; the left side always belongs to the
# faction being asked, and shows only the choices that faction made.

signal submitted(value: String)
signal closed

const CardArt := preload("res://scripts/ui/card_art.gd")
const GameData := preload("res://scripts/game/game_data.gd")
const BattleWheel := preload("res://scenes/game/battle_wheel.gd")

const TOPICS := ["battle.leader", "battle.kwisatz_haderach", "battle.weapon", "battle.defense", "battle.spice", "battle.dial",
	"battle.traitor", "battle.keep_card"]
const KH_STRENGTH := 2   # the Kwisatz Haderach adds 2 to its leader (#94)

const SAND := Color("#d9a75b")
const MUTED := Color("#8f8778")
const TEXT := Color("#e8dcc4")
const RED := Color("#e0664a")
const GREEN := Color("#8fbf6a")

const SLOT_LEADER := Vector2(96, 124)
const SLOT_CARD := Vector2(88, 124)
const PICK_LEADER := Vector2(96, 120)
const PICK_CARD := Vector2(96, 134)

## Faction name per player index (from the snapshot).
var faction_names: Array = []
## Your faction in "play" mode ("" in hot-seat): headlines say Victory/Defeat.
var you := ""

var battle: Dictionary = {}     # BATTLE_STARTED details, plus "territory"
var revealed: Dictionary = {}   # BATTLE_PLANS_REVEALED details
var result: Dictionary = {}     # BATTLE_RESOLVED details, plus "message"
var traitor_lines: Array[String] = []
var viewer := ""                # whose side is on the left

var _plans: Dictionary = {}     # faction -> {leader, leader_power, weapon, defense, dial} chosen so far
var _req: Dictionary = {}
var _tracking := false          # between BATTLE_STARTED and BATTLE_RESOLVED
var _skin = null
var _wheel_texture: Texture2D = null

var _title: Label
var _subtitle: Label
var _left: VBoxContainer
var _right: VBoxContainer
var _question: VBoxContainer
var _result_box: VBoxContainer
## The button Enter / the tests press: the main action of what's on screen.
var primary: Button = null

func _ready() -> void:
	_build()
	visible = false

func set_skin(skin) -> void:
	_skin = skin
	_wheel_texture = skin.battle_wheel_texture() if skin != null and skin.has_method("battle_wheel_texture") else null

func is_open() -> bool:
	return visible

## A result is on screen, waiting for Continue.
func awaiting_continue() -> bool:
	return visible and not result.is_empty() and _req.is_empty()

## Opens the view for a battle (a BATTLE_STARTED event).
func start(ev: Dictionary, viewer_faction: String) -> void:
	if _title == null:
		_build()
	battle = (ev.get("details", {}) as Dictionary).duplicate()
	battle["territory"] = str(ev.get("territory", ""))
	revealed = {}
	result = {}
	traitor_lines.clear()
	_plans = {}
	_req = {}
	_tracking = true
	viewer = viewer_faction if viewer_faction in [attacker(), defender()] else attacker()
	visible = true
	_render()

func attacker() -> String:
	return str(battle.get("attacker", ""))

func defender() -> String:
	return str(battle.get("defender", ""))

func handle_event(ev: Dictionary) -> void:
	if not _tracking:
		return
	var d: Dictionary = ev.get("details", {})
	match str(ev.get("type", "")):
		"BATTLE_PLANS_REVEALED":
			revealed = d.duplicate()
		"TRAITOR_REVEALED":
			traitor_lines.append(str(ev.get("message", "")))
		"BATTLE_RESOLVED":
			result = d.duplicate()
			result["message"] = str(ev.get("message", ""))
			_tracking = false
		_:
			return
	_render()

func handles(req: Dictionary) -> bool:
	return visible and str(req.get("topic", "")) in TOPICS

func show_decision(req: Dictionary) -> void:
	_req = req
	var actor := int(req.get("actor_index", -1))
	if actor >= 0 and actor < faction_names.size():
		var f := str(faction_names[actor])
		if f in [attacker(), defender()]:
			viewer = f
	visible = true
	_render()

## Closes the view; when a result is showing, first waits for Continue.
func finish() -> void:
	if not visible:
		return
	if awaiting_continue():
		await closed
	visible = false
	_tracking = false

func _focus_primary(b: Button) -> void:
	if b == primary and is_instance_valid(b) and b.is_inside_tree():
		b.grab_focus()

func press_primary() -> void:
	if primary != null and primary.is_visible_in_tree() and not primary.disabled:
		primary.pressed.emit()

# --- Answering ---

func _answer(value: String, remember := {}) -> void:
	var plan: Dictionary = _plans.get(viewer, {})
	plan.merge(remember, true)
	_plans[viewer] = plan
	_req = {}
	_render()
	submitted.emit(value)

func _continue() -> void:
	visible = false
	closed.emit()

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
	root.add_theme_constant_override("separation", 12)
	root.alignment = BoxContainer.ALIGNMENT_CENTER
	add_child(root)
	_title = _label("", 34, SAND)
	_title.horizontal_alignment = HORIZONTAL_ALIGNMENT_CENTER
	root.add_child(_title)
	_subtitle = _label("", 18, MUTED)
	_subtitle.horizontal_alignment = HORIZONTAL_ALIGNMENT_CENTER
	root.add_child(_subtitle)

	var sides := HBoxContainer.new()
	sides.add_theme_constant_override("separation", 16)
	root.add_child(sides)
	_left = VBoxContainer.new()
	_left.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	sides.add_child(_left)
	var vs := _label("VS", 30, Color(SAND, 0.6))
	vs.size_flags_vertical = Control.SIZE_SHRINK_CENTER
	sides.add_child(vs)
	_right = VBoxContainer.new()
	_right.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	sides.add_child(_right)

	root.add_child(HSeparator.new())
	_question = VBoxContainer.new()
	_question.add_theme_constant_override("separation", 10)
	root.add_child(_question)
	_result_box = VBoxContainer.new()
	_result_box.add_theme_constant_override("separation", 8)
	root.add_child(_result_box)

func _render() -> void:
	if _title == null:
		return
	_title.text = "Battle for %s" % str(battle.get("territory", "?"))
	_subtitle.text = "%s attacks %s" % [attacker(), defender()]
	var other := defender() if viewer == attacker() else attacker()
	_fill_side(_left, viewer, true)
	_fill_side(_right, other, false)
	_clear(_question)
	_clear(_result_box)
	primary = null
	if not _req.is_empty():
		_fill_question()
	elif not result.is_empty():
		_fill_result()
	else:
		var waiting := _label("Waiting for %s…" % other if revealed.is_empty() else "Resolving the battle…", 18, MUTED)
		waiting.horizontal_alignment = HORIZONTAL_ALIGNMENT_CENTER
		_question.add_child(waiting)
	if primary != null and is_visible_in_tree():
		_focus_primary.call_deferred(primary)

## One side: who, role, forces, then the plan slots.
func _fill_side(box: VBoxContainer, faction: String, own: bool) -> void:
	_clear(box)
	var head := HBoxContainer.new()
	head.add_theme_constant_override("separation", 10)
	box.add_child(head)
	CardArt.mark_faction(head, faction)   # its sheet (#98)
	var icon_tex: Texture2D = _skin.faction_icon_texture(faction) if _skin != null else null
	if icon_tex != null:
		var icon := TextureRect.new()
		icon.texture = icon_tex
		icon.custom_minimum_size = Vector2(40, 40)
		icon.expand_mode = TextureRect.EXPAND_IGNORE_SIZE
		icon.stretch_mode = TextureRect.STRETCH_KEEP_ASPECT_CENTERED
		head.add_child(icon)
	var names := VBoxContainer.new()
	names.add_theme_constant_override("separation", 0)
	head.add_child(names)
	var who := faction
	if own and not you.is_empty() and faction == you:
		who += "  (you)"
	names.add_child(_label(who, 24, SAND if own else TEXT))
	var role := "Attacker" if faction == attacker() else "Defender"
	var forces := int(battle.get("attacker_forces" if faction == attacker() else "defender_forces", 0))
	names.add_child(_label("%s · %d forces" % [role, forces], 15, MUTED))

	var plan := _plan_of(faction, own)
	var slots := HBoxContainer.new()
	slots.add_theme_constant_override("separation", 8)
	box.add_child(slots)
	var hidden := plan.is_empty() and not own
	# Leader
	if plan.has("leader"):
		var ln := str(plan.leader)
		if ln.is_empty():
			# No leader or Cheap Hero left: they fight without one, and without cards.
			slots.add_child(CardArt.blank_tile("No leader", SLOT_LEADER))
		elif ln == "Cheap Hero":
			slots.add_child(CardArt.card_tile("Cheap Hero", _skin, SLOT_CARD))
		else:
			slots.add_child(CardArt.leader_tile(ln, int(plan.get("leader_power", 0)), _skin, SLOT_LEADER,
				_leader_killed(faction)))
	else:
		slots.add_child(CardArt.blank_tile("?" if hidden else "Leader", SLOT_LEADER, hidden))
	for slot in ["weapon", "defense"]:
		if plan.has(slot):
			var c := str(plan[slot])
			slots.add_child(CardArt.card_tile(c, _skin, SLOT_CARD) if not c.is_empty()
				else CardArt.blank_tile("No " + slot, SLOT_CARD))
		else:
			slots.add_child(CardArt.blank_tile("?" if hidden else slot.capitalize(), SLOT_CARD, hidden))
	var dial := CardArt.blank_tile(BattleWheel.num_text(float(plan.dial)) if plan.has("dial") else ("?" if hidden else "Dial"),
		Vector2(SLOT_CARD.x, SLOT_CARD.y), hidden or plan.has("dial"))
	dial.tooltip_text = "Strength dialled on the battle wheel"
	slots.add_child(dial)
	if bool(plan.get("kwisatz_haderach", false)):
		box.add_child(_label("With the Kwisatz Haderach: +%d, and this leader can't turn traitor" % KH_STRENGTH, 15, SAND))
	if int(plan.get("spice", 0)) > 0:
		box.add_child(_label("%d spice supports %d of the forces (the rest count half)" % [int(plan.spice), int(plan.spice)], 15, SAND))
	if plan.has("dial") and plan.has("leader"):
		var killed := _leader_killed(faction)
		var power := 0 if killed else int(plan.get("leader_power", 0))
		var kh := 0 if killed or not bool(plan.get("kwisatz_haderach", false)) else KH_STRENGTH
		var dial_v := float(plan.dial)
		var text := "Battle strength %s = dial %s + leader %d" % [BattleWheel.num_text(dial_v + power + kh),
			BattleWheel.num_text(dial_v), power]
		if kh > 0:
			text += " + Kwisatz Haderach %d" % kh
		box.add_child(_label(text, 15, TEXT))

## A side's plan as far as this screen may show it: the revealed plan, or
## (for the side being asked) its own choices so far.
func _plan_of(faction: String, own: bool) -> Dictionary:
	if not revealed.is_empty():
		var pre := "attacker_" if faction == attacker() else "defender_"
		return {
			"leader": str(revealed.get(pre + "leader", "")),
			"leader_power": int(revealed.get(pre + "leader_power", 0)),
			"weapon": str(revealed.get(pre + "weapon", "")),
			"defense": str(revealed.get(pre + "defense", "")),
			"dial": float(revealed.get(pre + "dial", 0)),
			"spice": int(revealed.get(pre + "spice", 0)),
			"kwisatz_haderach": str(revealed.get(pre + "kwisatz_haderach", "")) == "1",
		}
	return _plans.get(faction, {}) if own else {}

func _leader_killed(faction: String) -> bool:
	var key := "attacker_leader_killed" if faction == attacker() else "defender_leader_killed"
	return str(result.get(key, "0")) == "1"

# --- Questions ---

func _fill_question() -> void:
	var topic := str(_req.get("topic", ""))
	var prompt: String = {
		"battle.leader": "Choose your leader",
		"battle.kwisatz_haderach": "The Kwisatz Haderach",
		"battle.weapon": "Choose a weapon",
		"battle.defense": "Choose a defense",
		"battle.dial": "Dial your strength",
		"battle.spice": "Spice for your forces",
		"battle.traitor": "Traitor!",
		"battle.keep_card": "Keep this card?",
	}.get(topic, str(_req.get("prompt", "")))
	var p := _label(prompt, 24, SAND)
	_question.add_child(p)
	match topic:
		"battle.leader":
			_ask_leader()
		"battle.weapon", "battle.defense":
			_ask_card(topic.trim_prefix("battle."))
		"battle.spice":
			_ask_spice()
		"battle.dial":
			_ask_dial()
		"battle.kwisatz_haderach":
			_ask_kwisatz_haderach()
		"battle.traitor":
			_ask_traitor()
		"battle.keep_card":
			_ask_keep_card()

## Options look like "Stilgar (power:7)" (see battle_phase.cpp).
static func parse_leader_option(opt: String) -> Dictionary:
	var re := RegEx.create_from_string("^(.*) \\(power:(-?\\d+)\\)$")
	var m := re.search(opt)
	if m == null:
		return {"name": opt, "power": 0}
	return {"name": m.get_string(1), "power": int(m.get_string(2))}

func _ask_leader() -> void:
	var row := _choice_row()
	var captured := str(_req.get("context", {}).get("captured", "")).split(",", false)
	for opt_v in _req.get("options", []):
		var opt := str(opt_v)
		var l := parse_leader_option(opt)
		# House rule (#124): fighting without a leader is offered as an option.
		var no_leader := opt.begins_with("No leader")
		var tile: Control
		if no_leader:
			tile = CardArt.blank_tile("No leader", PICK_LEADER)
		elif l.name == "Cheap Hero":
			tile = CardArt.card_tile("Cheap Hero", _skin, PICK_CARD)
		else:
			tile = CardArt.leader_tile(l.name, l.power, _skin, PICK_LEADER)
		var b := _tile_button(tile, opt if no_leader else "%s  (%d)%s" % [l.name, l.power,
			"\ncaptured" if l.name in captured else ""])
		b.set_meta("option", opt)
		var remember := {"leader": "", "leader_power": 0} if no_leader else {"leader": l.name, "leader_power": l.power}
		b.pressed.connect(func(): _answer(opt, remember))
		row.add_child(b)
		if primary == null:
			primary = b

func _ask_card(slot: String) -> void:
	var row := _choice_row()
	for opt_v in _req.get("options", []):
		var opt := str(opt_v)
		var b := _tile_button(CardArt.card_tile(opt, _skin, PICK_CARD), opt)
		b.set_meta("option", opt)
		b.pressed.connect(func(): _answer(opt, {slot: opt}))
		row.add_child(b)
		if primary == null:
			primary = b
	if bool(_req.get("allow_none", false)):
		var none := _button("No " + slot)
		none.size_flags_horizontal = Control.SIZE_SHRINK_BEGIN
		none.set_meta("option", "")
		none.pressed.connect(func(): _answer("", {slot: ""}))
		_question.add_child(none)
		if primary == null:
			primary = none

func _ask_dial() -> void:
	var row := HBoxContainer.new()
	row.add_theme_constant_override("separation", 20)
	row.alignment = BoxContainer.ALIGNMENT_CENTER
	_question.add_child(row)
	var wheel := BattleWheel.new()
	wheel.name = "Wheel"
	var lo := int(_req.get("int_min", 0))
	var hi := int(_req.get("int_max", 0))
	# Advanced combat (#123): the wheel counts half points.
	var half := str(_req.get("context", {}).get("half_steps", "0")) == "1"
	var step := 0.5 if half else 1.0
	wheel.halves = half
	wheel.setup(hi, lo, _wheel_texture)
	row.add_child(wheel)
	var side := VBoxContainer.new()
	side.add_theme_constant_override("separation", 10)
	side.size_flags_vertical = Control.SIZE_SHRINK_CENTER
	row.add_child(side)
	var plan: Dictionary = _plans.get(viewer, {})
	var power := int(plan.get("leader_power", 0))
	var info := _label("", 18, TEXT, true)
	info.custom_minimum_size.x = 300
	side.add_child(info)
	var update := func(v: int):
		info.text = "Commit %s of %s strength.\nWith your leader: %s.\nForces you dial are lost even if you win." % [
			BattleWheel.num_text(v * step), BattleWheel.num_text(hi * step), BattleWheel.num_text(v * step + power)]
	update.call(wheel.value)
	wheel.changed.connect(update)
	var steps := HBoxContainer.new()
	steps.add_theme_constant_override("separation", 8)
	side.add_child(steps)
	for d in [-1, 1]:
		var b := _button("−" if d < 0 else "+")
		b.custom_minimum_size = Vector2(56, 44)
		b.pressed.connect(func(): wheel.set_value(wheel.value + d))
		steps.add_child(b)
	var max_b := _button("Max")
	max_b.pressed.connect(func(): wheel.set_value(hi))
	steps.add_child(max_b)
	var ok := _button("Confirm")
	ok.custom_minimum_size = Vector2(200, 50)
	ok.pressed.connect(func(): _answer(str(wheel.value), {"dial": wheel.value * step}))
	side.add_child(ok)
	primary = ok

# Advanced combat (#123): spice that makes forces count fully.
func _ask_spice() -> void:
	var lo := int(_req.get("int_min", 0))
	var hi := int(_req.get("int_max", 0))
	var ctx: Dictionary = _req.get("context", {})
	_question.add_child(_label("Each spice makes one force count fully; the others count half. You have %s spice and %s forces here. The spice is paid win or lose (not if your traitor wins the battle)." % [str(ctx.get("spice", "?")), str(ctx.get("forces", "?"))], 18, TEXT, true))
	var row := HBoxContainer.new()
	row.add_theme_constant_override("separation", 12)
	_question.add_child(row)
	var amount := _label(str(hi), 28, SAND)
	amount.custom_minimum_size.x = 60
	amount.horizontal_alignment = HORIZONTAL_ALIGNMENT_CENTER
	var value := [hi]
	var set_v := func(v: int):
		value[0] = clampi(v, lo, hi)
		amount.text = str(value[0])
	for d in [-1, 1]:
		var b := _button("−" if d < 0 else "+")
		b.custom_minimum_size = Vector2(56, 44)
		b.pressed.connect(func(): set_v.call(value[0] + d))
		row.add_child(b)
		if d < 0:
			row.add_child(amount)
	var none := _button("None")
	none.pressed.connect(func(): set_v.call(lo))
	row.add_child(none)
	var all := _button("All %d" % hi)
	all.pressed.connect(func(): set_v.call(hi))
	row.add_child(all)
	var ok := _button("Confirm")
	ok.custom_minimum_size = Vector2(200, 50)
	ok.pressed.connect(func(): _answer(str(value[0]), {"spice": value[0]}))
	row.add_child(ok)
	primary = ok

func _ask_kwisatz_haderach() -> void:
	var leader := str(_req.get("context", {}).get("leader", "your leader"))
	_question.add_child(_label("Send the Kwisatz Haderach with %s: +%d strength, and %s can't turn traitor. It joins one territory a turn." % [leader, KH_STRENGTH, leader], 18, TEXT, true))
	var row := HBoxContainer.new()
	row.add_theme_constant_override("separation", 16)
	_question.add_child(row)
	var send := _button("Send the Kwisatz Haderach")
	send.custom_minimum_size = Vector2(300, 54)
	send.pressed.connect(func(): _answer("y", {"kwisatz_haderach": true}))
	row.add_child(send)
	var stay := _button("Not this battle")
	stay.pressed.connect(func(): _answer("n", {"kwisatz_haderach": false}))
	row.add_child(stay)
	primary = send

func _ask_traitor() -> void:
	var text := _label(str(_req.get("prompt", "")), 18, TEXT, true)
	_question.add_child(text)
	var row := HBoxContainer.new()
	row.add_theme_constant_override("separation", 16)
	_question.add_child(row)
	var reveal := _button("Reveal the traitor")
	reveal.add_theme_color_override("font_color", RED)
	reveal.custom_minimum_size = Vector2(260, 54)
	reveal.pressed.connect(func(): _answer("y"))
	row.add_child(reveal)
	var silent := _button("Stay silent")
	silent.pressed.connect(func(): _answer("n"))
	row.add_child(silent)
	primary = reveal

func _ask_keep_card() -> void:
	# Prompt: '<Faction>, keep card "<name>"?'
	var prompt := str(_req.get("prompt", ""))
	var card := prompt.get_slice("\"", 1) if prompt.count("\"") >= 2 else ""
	var row := HBoxContainer.new()
	row.add_theme_constant_override("separation", 16)
	_question.add_child(row)
	if not card.is_empty():
		row.add_child(CardArt.card_tile(card, _skin, PICK_CARD))
	var col := VBoxContainer.new()
	col.size_flags_vertical = Control.SIZE_SHRINK_CENTER
	row.add_child(col)
	col.add_child(_label("You won. Keep %s for later battles, or discard it?" % (card if not card.is_empty() else "the card"), 18, TEXT, true))
	var keep := _button("Keep")
	keep.pressed.connect(func(): _answer("y"))
	col.add_child(keep)
	var discard := _button("Discard")
	discard.pressed.connect(func(): _answer("n"))
	col.add_child(discard)
	primary = keep

# --- Result ---

func headline() -> String:
	var outcome := str(result.get("outcome", ""))
	var winner := str(result.get("winner", ""))
	if outcome in ["double_traitor", "lasgun_shield"]:
		return "Both sides are destroyed"
	if not you.is_empty() and you in [attacker(), defender()]:
		return "Victory!" if winner == you else "Defeat"
	return "%s wins" % winner if not winner.is_empty() else "Battle over"

func _fill_result() -> void:
	var outcome := str(result.get("outcome", ""))
	var winner := str(result.get("winner", ""))
	var good := winner == you if not you.is_empty() else true
	var head := _label(headline(), 32, (GREEN if good else RED) if outcome not in ["double_traitor", "lasgun_shield"] else RED)
	head.horizontal_alignment = HORIZONTAL_ALIGNMENT_CENTER
	_result_box.add_child(head)
	var lines: Array[String] = []
	for t in traitor_lines:
		lines.append(t)
	match outcome:
		"normal", "tie":
			lines.append("%s %s  –  %s %s" % [attacker(), str(result.get("attacker_value", "?")),
				str(result.get("defender_value", "?")), defender()])
			if outcome == "tie":
				lines.append("A tie goes to the attacker.")
			for side in [attacker(), defender()]:
				if _leader_killed(side):
					lines.append("%s's leader was killed by a weapon." % side)
			lines.append("%s loses every force in %s; the winner loses the forces it dialled." % [
				str(result.get("loser", "")), str(battle.get("territory", ""))])
		"traitor":
			lines.append("%s collects %s spice for the traitor. %s loses everything in the battle." % [
				winner, str(result.get("reward", "0")), str(result.get("loser", ""))])
		"double_traitor":
			lines.append("Both leaders were traitors: both sides lose everything.")
		"lasgun_shield":
			lines.append("A Lasgun met a Shield: the explosion destroys every force, leader and spice in %s." % str(battle.get("territory", "")))
	for l in lines:
		var lab := _label(l, 18, TEXT, true)
		lab.horizontal_alignment = HORIZONTAL_ALIGNMENT_CENTER
		_result_box.add_child(lab)
	var cont := _button("Continue")
	cont.custom_minimum_size = Vector2(240, 52)
	cont.size_flags_horizontal = Control.SIZE_SHRINK_CENTER
	cont.pressed.connect(_continue)
	_result_box.add_child(cont)
	primary = cont

# --- Helpers ---

func _choice_row() -> HBoxContainer:
	var scroll := ScrollContainer.new()
	scroll.vertical_scroll_mode = ScrollContainer.SCROLL_MODE_DISABLED
	scroll.custom_minimum_size.y = PICK_LEADER.y + 64
	scroll.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	_question.add_child(scroll)
	var row := HBoxContainer.new()
	row.add_theme_constant_override("separation", 12)
	scroll.add_child(row)
	return row

## A button showing a tile with a caption under it.
func _tile_button(tile: Control, caption: String) -> Button:
	var b := Button.new()
	b.custom_minimum_size = Vector2(tile.custom_minimum_size.x + 16, tile.custom_minimum_size.y + 44)
	CardArt.copy_subject(tile, b)
	var box := VBoxContainer.new()
	box.set_anchors_preset(Control.PRESET_FULL_RECT)
	box.offset_left = 8
	box.offset_top = 8
	box.offset_right = -8
	box.offset_bottom = -6
	box.mouse_filter = Control.MOUSE_FILTER_IGNORE
	b.add_child(box)
	tile.mouse_filter = Control.MOUSE_FILTER_IGNORE
	box.add_child(tile)
	var cap := _label(caption, 13, TEXT)
	cap.horizontal_alignment = HORIZONTAL_ALIGNMENT_CENTER
	cap.autowrap_mode = TextServer.AUTOWRAP_OFF
	cap.clip_text = true
	box.add_child(cap)
	return b

func _button(text: String) -> Button:
	var b := Button.new()
	b.text = text
	b.custom_minimum_size = Vector2(140, 46)
	return b

## Wrapping is opt-in: a wrapping label in a container that gives it no
## width grows one word per line.
func _label(text: String, font_size: int, color: Color, wrap := false) -> Label:
	var l := Label.new()
	l.text = text
	if wrap:
		l.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
		l.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	l.add_theme_font_size_override("font_size", font_size)
	l.add_theme_color_override("font_color", color)
	return l

static func _clear(n: Node) -> void:
	for c in n.get_children():
		n.remove_child(c)
		c.queue_free()

## Worst-case sample for layout checks: a Harkonnen weapon question with a
## full hand, after the leader was chosen.
func show_sample() -> void:
	start({"territory": "Habbanya Ridge Flat", "details": {"attacker": "Harkonnen", "defender": "Bene Gesserit",
		"attacker_forces": "20", "defender_forces": "17"}}, "Harkonnen")
	_plans["Harkonnen"] = {"leader": "Feyd-Rautha", "leader_power": 6}
	show_decision({"topic": "battle.weapon", "kind": "select", "actor_index": -1, "allow_none": true,
		"options": ["Lasgun", "Chaumas", "Crysknife", "Maula Pistol", "Slip Tip", "Stunner", "Chaumurky", "Ellaca Drug"]})
