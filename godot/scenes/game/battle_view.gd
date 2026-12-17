extends PanelContainer

# Battle screen (#56): covers the board while a battle involving a human
# seat is fought. Shows both sides (faction, role, forces), each side's plan
# (leader, weapon, defense, dial), lets you make yours, asks about traitors
# and keeping cards, then shows the reveal and the result, until Continue.
#
# The plan is made on one screen (#153): click any of your four slots to
# choose or change it, and submit once. The engine still asks one question at
# a time: the first carries the plan sheet (context "plan"), and the others
# are answered from the draft (battle_draft.gd) without showing anything.
# With Atreides prescience one part is committed first, then locked.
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
const BattleDraft := preload("res://scripts/game/battle_draft.gd")
const BattleWheel := preload("res://scenes/game/battle_wheel.gd")

const TOPICS := ["battle.leader", "battle.kwisatz_haderach", "battle.weapon", "battle.defense", "battle.spice", "battle.dial",
	"battle.traitor", "battle.keep_card"]
const PLAN_TOPICS := ["battle.leader", "battle.kwisatz_haderach", "battle.weapon", "battle.defense", "battle.spice", "battle.dial"]
const SLOTS := ["leader", "weapon", "defense", "dial"]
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
const PICKER_HEIGHT := 236   # the tallest picker, and
const SIDES_HEIGHT := 306    # a side with every line under it, so Submit never moves

## Faction name per player index (from the snapshot).
var faction_names: Array = []
## Your faction in "play" mode ("" in hot-seat): headlines say Victory/Defeat.
var you := ""

var battle: Dictionary = {}     # BATTLE_STARTED details, plus "territory"
var revealed: Dictionary = {}   # BATTLE_PLANS_REVEALED details
var result: Dictionary = {}     # BATTLE_RESOLVED details, plus "message"
var traitor_lines: Array[String] = []
## What else happens around the battle: the Voice, prescience, cards kept...
var notes: Array[String] = []
## Nobody at this screen fights (#156): no Continue, the game's pace closes it.
var spectating := false
var viewer := ""                # whose side is on the left

var _drafts: Dictionary = {}    # faction -> BattleDraft, for this battle
## The slot whose choices are shown while you make your plan.
var active_slot := "leader"
var _submit_hint: Label = null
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
	return visible and not spectating and not result.is_empty() and _req.is_empty()

## Opens the view for a battle (a BATTLE_STARTED event).
func start(ev: Dictionary, viewer_faction: String, spectate := false) -> void:
	spectating = spectate
	notes.clear()
	if _title == null:
		_build()
	battle = (ev.get("details", {}) as Dictionary).duplicate()
	battle["territory"] = str(ev.get("territory", ""))
	revealed = {}
	result = {}
	traitor_lines.clear()
	_drafts = {}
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

## A line about the battle that isn't one of its own events.
func note(text: String) -> void:
	if text.is_empty():
		return
	notes.append(text)
	if _req.is_empty():   # never redraw a plan being made
		_render()

func is_over() -> bool:
	return not result.is_empty()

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
	if str(req.get("topic", "")) in PLAN_TOPICS:
		var text := str(req.get("context", {}).get("plan", ""))
		var sheet: Variant = JSON.parse_string(text) if not text.is_empty() else null
		if sheet is Dictionary:
			if not _drafts.has(viewer):
				_drafts[viewer] = BattleDraft.new()
			draft().load_sheet(sheet)
			active_slot = draft().asks() if draft().asks() != "plan" else _next_slot("leader")
		else:
			# Part of a plan already submitted (deferred: the game awaits
			# `submitted` after this).
			_req = {}
			_render()
			_answer_from_draft.call_deferred(req)
			return
	_render()

## The plan of the faction on the left (null before its first question).
func draft() -> BattleDraft:
	return _drafts.get(viewer)

## Making a battle plan right now.
func is_planning() -> bool:
	return str(_req.get("topic", "")) in PLAN_TOPICS

func _answer_from_draft(req: Dictionary) -> void:
	var value: String = draft().answer(req) if draft() != null else ""
	var options: Array = req.get("options", [])
	if str(req.get("kind", "")) == "select" and not options.has(value) and not (value.is_empty() and bool(req.get("allow_none", false))):
		push_error("battle plan: %s is no answer to %s" % [value, req.get("topic", "")])
		value = str(options[0]) if not options.is_empty() else ""
	submitted.emit(value)

# The first slot still to fill, starting after `slot`; `slot` when all are.
func _next_slot(slot: String) -> String:
	var from := SLOTS.find(slot)
	for i in SLOTS.size():
		var s: String = SLOTS[(from + i) % SLOTS.size()]
		if not draft().is_set(s):
			return s
	return slot

## Opens a slot's choices.
func open_slot(slot: String) -> void:
	if not is_planning() or draft().is_locked(slot) or (slot in ["weapon", "defense"] and draft().cards_closed()):
		return
	active_slot = slot
	_render()

## Submits the plan (or the part Atreides asked for) when it is complete.
func submit_plan() -> void:
	if not is_planning() or not draft().problem().is_empty():
		return
	var req := _req
	_req = {}
	_render()
	_answer_from_draft(req)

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

## (A plan that isn't complete is filled in first: only tests press it then.)
func press_primary() -> void:
	if is_planning() and not draft().problem().is_empty():
		draft().fill_default()
		_render()
	if primary != null and primary.is_visible_in_tree() and not primary.disabled:
		primary.pressed.emit()

# --- Answering ---

func _answer(value: String) -> void:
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
	_fill_side(_left, viewer, not spectating)
	_fill_side(_right, other, false)
	_left.custom_minimum_size.y = SIDES_HEIGHT if is_planning() else 0
	_clear(_question)
	_clear(_result_box)
	primary = null
	if not _req.is_empty():
		_fill_question()
	elif not result.is_empty():
		_fill_result()
	else:
		_fill_notes(_question)
		var text := "Resolving the battle…" if not revealed.is_empty() else \
			("Both sides make their plans…" if spectating else "Waiting for %s…" % other)
		var waiting := _label(text, 18, MUTED)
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
	for slot in SLOTS:
		var tile := _slot_tile(slot, plan, hidden, faction)
		slots.add_child(_slot_button(slot, tile) if own and is_planning() else tile)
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

func _slot_tile(slot: String, plan: Dictionary, hidden: bool, faction: String) -> Control:
	match slot:
		"leader":
			if not plan.has("leader"):
				return CardArt.blank_tile("?" if hidden else "Leader", SLOT_LEADER, hidden)
			var ln := str(plan.leader)
			if ln.is_empty():
				# No leader or Cheap Hero left: they fight without one, and without cards.
				return CardArt.blank_tile("No leader", SLOT_LEADER)
			if ln == "Cheap Hero":
				return CardArt.card_tile("Cheap Hero", _skin, SLOT_CARD)
			return CardArt.leader_tile(ln, int(plan.get("leader_power", 0)), _skin, SLOT_LEADER, _leader_killed(faction))
		"dial":
			var dial := CardArt.blank_tile(BattleWheel.num_text(float(plan.dial)) if plan.has("dial") else ("?" if hidden else "Dial"),
				SLOT_CARD, hidden or plan.has("dial"))
			dial.tooltip_text = "Strength dialled on the battle wheel"
			return dial
	if not plan.has(slot):
		return CardArt.blank_tile("?" if hidden else slot.capitalize(), SLOT_CARD, hidden)
	var card := str(plan[slot])
	return CardArt.card_tile(card, _skin, SLOT_CARD) if not card.is_empty() else CardArt.blank_tile("No " + slot, SLOT_CARD)

# One of your slots while you plan: click it to choose or change it.
func _slot_button(slot: String, tile: Control) -> Button:
	var locked := draft().is_locked(slot)
	var closed := slot in ["weapon", "defense"] and draft().cards_closed()
	var b := _tile_button(tile, "Committed" if locked else "Closed" if closed else slot.capitalize())
	b.set_meta("slot", slot)
	b.disabled = locked or closed
	b.toggle_mode = true
	_mark_chosen(b, slot == active_slot and not b.disabled)
	b.pressed.connect(open_slot.bind(slot))
	return b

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
	return _drafts[faction].plan() if own and _drafts.has(faction) else {}

func _leader_killed(faction: String) -> bool:
	var key := "attacker_leader_killed" if faction == attacker() else "defender_leader_killed"
	return str(result.get(key, "0")) == "1"

# --- Questions ---

func _fill_question() -> void:
	var topic := str(_req.get("topic", ""))
	if is_planning():
		_fill_planner()
		return
	var prompt: String = {
		"battle.traitor": "Traitor!",
		"battle.keep_card": "Keep this card?",
	}.get(topic, str(_req.get("prompt", "")))
	var p := _label(prompt, 24, SAND)
	_question.add_child(p)
	match topic:
		"battle.traitor":
			_ask_traitor()
		"battle.keep_card":
			_ask_keep_card()

# The plan: what the open slot offers, then the Kwisatz Haderach and Submit.
func _fill_planner() -> void:
	var asks := draft().asks()
	var voice := str(draft().sheet.get("voice", ""))
	if not voice.is_empty():
		_question.add_child(_label(voice, 18, RED, true))
	if asks != "plan":
		_question.add_child(_label("Atreides prescience: commit your %s first. They see it before the plans are revealed, and you can't change it after. The rest of your plan stays open." % asks, 18, SAND, true))
	var picker := VBoxContainer.new()
	picker.add_theme_constant_override("separation", 8)
	picker.custom_minimum_size.y = PICKER_HEIGHT
	_question.add_child(picker)
	if draft().is_locked(active_slot):
		picker.add_child(_label("Your %s is committed." % active_slot, 18, MUTED))
	else:
		match active_slot:
			"leader":
				_pick_leader(picker)
			"dial":
				_pick_dial(picker)
			_:
				_pick_card(picker, active_slot)

	var bottom := HBoxContainer.new()
	bottom.add_theme_constant_override("separation", 16)
	_question.add_child(bottom)
	if bool(draft().sheet.get("kwisatz_haderach", false)):
		var kh := CheckButton.new()
		kh.name = "KwisatzHaderach"
		kh.text = "Kwisatz Haderach +%d" % KH_STRENGTH
		kh.tooltip_text = "It joins one territory a turn, and the leader it is with can't turn traitor. It can't go without a leader or Cheap Hero."
		kh.disabled = not draft().can_send_kwisatz_haderach()
		kh.set_pressed_no_signal(draft().kwisatz_haderach)
		kh.toggled.connect(func(on: bool):
			draft().kwisatz_haderach = on
			_refresh_plan())
		bottom.add_child(kh)
	_submit_hint = _label("", 18, MUTED, true)
	_submit_hint.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	_submit_hint.horizontal_alignment = HORIZONTAL_ALIGNMENT_RIGHT
	bottom.add_child(_submit_hint)
	var ok := _button("Submit battle plan" if asks == "plan" else "Commit your %s" % asks)
	ok.custom_minimum_size = Vector2(260, 50)
	ok.pressed.connect(submit_plan)
	bottom.add_child(ok)
	primary = ok
	_refresh_submit()

# Your side and the Submit button follow a change that leaves the choices
# where they are (the wheel, the spice, the Kwisatz Haderach).
func _refresh_plan() -> void:
	_fill_side(_left, viewer, true)
	_refresh_submit()

func _refresh_submit() -> void:
	var problem := draft().problem()
	primary.disabled = not problem.is_empty()
	_submit_hint.text = problem if not problem.is_empty() else "Click a slot to change it"

func _chosen(slot: String) -> void:
	active_slot = _next_slot(slot) if draft().asks() == "plan" else slot
	_render()

func _pick_leader(box: VBoxContainer) -> void:
	box.add_child(_label("Choose your leader", 20, SAND))
	var row := _choice_row(box)
	for l in draft().leaders():
		var none := str(l.name).is_empty()
		var tile: Control
		if none:
			tile = CardArt.blank_tile("No leader", PICK_LEADER)
		elif l.name == "Cheap Hero":
			tile = CardArt.card_tile("Cheap Hero", _skin, PICK_LEADER)
		else:
			tile = CardArt.leader_tile(l.name, int(l.power), _skin, PICK_LEADER)
		var caption := "No cards either" if none else "%s  (%d)%s" % [l.name, int(l.power), "\ncaptured" if bool(l.captured) else ""]
		_add_choice(row, tile, caption, str(l.option), str(l.blocked), draft().leader.get("name") == l.name,
			func():
				draft().choose_leader(l)
				_chosen("leader"))

func _pick_card(box: VBoxContainer, slot: String) -> void:
	if draft().cards_closed():
		box.add_child(_label("Without a leader or Cheap Hero you can't play cards.", 18, MUTED, true))
		return
	box.add_child(_label("Choose a " + slot, 20, SAND))
	var row := _choice_row(box)
	var other := BattleDraft.other_slot(slot)
	for c in draft().cards_for(slot):
		var card := str(c.name)
		var caption := card
		if draft().cards[other] == card and draft().cards[slot] != card:
			caption = "From " + other
		_add_choice(row, CardArt.card_tile(card, _skin, PICK_CARD), caption, card, draft().card_problem(slot, card),
			draft().cards[slot] == card,
			func():
				draft().choose_card(slot, card)
				_chosen(slot))
	var empty := CardArt.blank_tile("No " + slot, PICK_CARD)
	_add_choice(row, empty, "Leave empty", "", "" if bool(draft().sheet.get(slot + "_none", true)) else str(draft().sheet.voice),
		draft().cards[slot] == "",
		func():
			draft().choose_card(slot, "")
			_chosen(slot))

# A choice for the open slot; a blocked one stays visible, with the reason.
func _add_choice(row: HBoxContainer, tile: Control, caption: String, option: String, blocked: String, chosen: bool, pick: Callable) -> void:
	var b := _tile_button(tile, caption if blocked.is_empty() else "Blocked")
	b.set_meta("option", option)
	b.toggle_mode = true
	_mark_chosen(b, chosen)
	b.pressed.connect(pick)
	if not blocked.is_empty():
		b.disabled = true
		b.modulate = Color(1, 1, 1, 0.45)
		if b.has_meta("card") or b.has_meta("leader"):
			b.set_meta("note", blocked)
	row.add_child(b)

# The battle wheel, and (advanced combat, #123) the spice that makes forces
# count fully.
func _pick_dial(box: VBoxContainer) -> void:
	var d := draft()
	var row := HBoxContainer.new()
	row.add_theme_constant_override("separation", 24)
	row.alignment = BoxContainer.ALIGNMENT_CENTER
	box.add_child(row)
	var wheel := BattleWheel.new()
	wheel.name = "Wheel"
	row.add_child(wheel)
	var side := VBoxContainer.new()
	side.add_theme_constant_override("separation", 8)
	side.size_flags_vertical = Control.SIZE_SHRINK_CENTER
	row.add_child(side)
	var info := _label("", 18, TEXT, true)
	info.custom_minimum_size.x = 420
	side.add_child(info)
	var setting := [false]   # the wheel is following the draft, not the mouse
	var show := func():
		setting[0] = true
		wheel.unit = d.dial_step() / 2.0
		wheel.setup(d.dial_max() / d.dial_step(), maxi(0, d.dial) / d.dial_step(), _wheel_texture)
		setting[0] = false
		info.text = "%s of %s strength. Forces you dial are lost even if you win." % [
			BattleWheel.num_text(maxi(0, d.dial) / 2.0), BattleWheel.num_text(d.dial_max() / 2.0)]
	show.call()
	# The dial counts as set once you touch it, also for 0.
	var dial_to := func(v: int):
		d.set_dial(v * d.dial_step())
		show.call()
		_refresh_plan()
	wheel.changed.connect(func(v: int):
		if not setting[0]:
			dial_to.call(v))
	side.add_child(_stepper("Dial", func(by: int): dial_to.call(wheel.value + by),
		func(): dial_to.call(0), func(): dial_to.call(wheel.max_value)))
	if d.spice_max() > 0:
		var spice_info := _label("", 16, MUTED, true)
		spice_info.custom_minimum_size.x = 420
		var show_spice := func():
			spice_info.text = "%d of your %d spice: each makes one of your %d forces count fully, the others count half. Paid win or lose (not if your traitor wins the battle)." % [
				d.spice, int(d.sheet.get("spice", 0)), int(d.sheet.get("forces", 0))]
		var set_spice := func(v: int):
			d.set_spice(v)
			show.call()
			show_spice.call()
			_refresh_plan()
		show_spice.call()
		var steps := _stepper("Spice", func(by: int): set_spice.call(d.spice + by),
			func(): set_spice.call(0), func(): set_spice.call(d.spice_max()))
		steps.name = "Spice"
		side.add_child(steps)
		side.add_child(spice_info)

func _stepper(caption: String, step: Callable, none: Callable, all: Callable) -> HBoxContainer:
	var row := HBoxContainer.new()
	row.add_theme_constant_override("separation", 8)
	var l := _label(caption, 18, SAND)
	l.custom_minimum_size.x = 60
	row.add_child(l)
	for entry in [["−", step.bind(-1)], ["+", step.bind(1)], ["None", none], ["Max", all]]:
		var b := _button(entry[0])
		b.custom_minimum_size = Vector2(56 if entry[0].length() == 1 else 90, 40)
		b.pressed.connect(entry[1])
		row.add_child(b)
	return row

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
	_fill_notes(_result_box)
	if spectating:
		return
	var cont := _button("Continue")
	cont.custom_minimum_size = Vector2(240, 52)
	cont.size_flags_horizontal = Control.SIZE_SHRINK_CENTER
	cont.pressed.connect(_continue)
	_result_box.add_child(cont)
	primary = cont

func _fill_notes(box: VBoxContainer) -> void:
	for n in notes.slice(maxi(0, notes.size() - 4)):
		var l := _label(n, 16, SAND, true)
		l.horizontal_alignment = HORIZONTAL_ALIGNMENT_CENTER
		box.add_child(l)

# --- Helpers ---

func _choice_row(parent: Container) -> HBoxContainer:
	var scroll := ScrollContainer.new()
	scroll.vertical_scroll_mode = ScrollContainer.SCROLL_MODE_DISABLED
	scroll.custom_minimum_size.y = PICK_LEADER.y + 64
	scroll.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	parent.add_child(scroll)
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

# Shows a tile button as the chosen one: dark caption on the light button.
func _mark_chosen(b: Button, chosen: bool) -> void:
	b.set_pressed_no_signal(chosen)
	if chosen:
		for l in b.get_child(0).get_children():
			if l is Label:
				l.add_theme_color_override("font_color", b.get_theme_color("font_pressed_color", "Button"))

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
	var card := func(card_name: String, weapon: bool):
		return {"name": card_name, "weapon": weapon, "defense": not weapon, "defense_blocked": "",
			"weapon_blocked": "The Voice: you must not play a poison weapon" if card_name in ["Chaumas", "Chaumurky", "Ellaca Drug"] else ""}
	show_decision({"topic": "battle.leader", "kind": "select", "actor_index": -1, "context": {"plan": JSON.stringify({
		"asks": "plan", "voice": "The Voice: you must not play a poison weapon", "locked": {},
		"leaders": [{"option": "Feyd-Rautha (power:6)", "name": "Feyd-Rautha", "power": 6, "captured": false, "blocked": ""}],
		"cards": [card.call("Lasgun", true), card.call("Chaumas", true), card.call("Crysknife", true), card.call("Maula Pistol", true),
			card.call("Slip Tip", true), card.call("Stunner", true), card.call("Chaumurky", true), card.call("Ellaca Drug", true)],
		"weapon_none": true, "defense_none": true, "must_play": [], "kwisatz_haderach": true,
		"dials": [{"max": 20, "step": 1}, {"max": 21, "step": 1}], "spice": 1, "forces": 20})}})
