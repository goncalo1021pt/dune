extends PanelContainer

# Shipping and moving on one screen (#154), in the side column so the board
# stays visible. Choose where from, where to, the sector and how many forces
# in any order, on the board or here, change anything, and confirm once. The
# board shows the plan as you change it (`plan_changed`, drawn by game.gd):
#   left click    choose a place; on the chosen destination, one more force
#   right click   one force fewer; the last one clears the plan
#
# The engine asks one question at a time: the first carries the sheet
# (context "plan"), and the others are answered from the draft
# (ship_move_draft.gd) without showing anything.

signal submitted(value: String)
signal plan_changed

const Draft := preload("res://scripts/game/ship_move_draft.gd")

const TOPICS := ["ship.type", "ship.from", "ship.from_sector", "ship.to", "ship.sector", "ship.count", "ship.elite",
	"ship.karama", "move.from", "move.from_sector", "move.to", "move.sector", "move.count", "move.advisors", "elite.count"]
const MODE_TEXT := {"reserves": "From reserves", "cross": "Between territories", "return": "Back to reserves"}
const SAND := Color("d6b36a")
const TEXT := Color("e8dfc8")
const MUTED := Color("8f8778")
const WARN := Color("e8956a")

## Faction name per player index (from the snapshot).
var faction_names: Array = []
## Whether places can be clicked on the board (a skin is loaded).
var on_board := false
## Confirm: what Enter and the tests press.
var primary: Button = null
## "from" or "to": what the board offers now.
var active := "to"

var _drafts: Dictionary = {}   # actor index -> Draft
var _actor := -1
var _req: Dictionary = {}      # the question being planned; empty when not planning
var _box: VBoxContainer
var _slider: HSlider
var _count: Label
var _elite: Label
var _cost: Label
var _problem: Label
var _refreshing := false

func _ready() -> void:
	visible = false
	_box = VBoxContainer.new()
	_box.add_theme_constant_override("separation", 8)
	add_child(_box)

## Questions with a sheet, and the ones that follow from a confirmed plan.
func handles(req: Dictionary) -> bool:
	return str(req.get("topic", "")) in TOPICS and (_sheet_of(req) != "" or _drafts.has(int(req.get("actor_index", -1))))

static func _sheet_of(req: Dictionary) -> String:
	return str(req.get("context", {}).get("plan", ""))

func show_decision(req: Dictionary) -> void:
	_actor = int(req.get("actor_index", -1))
	if _sheet_of(req).is_empty():
		# Part of a confirmed plan (deferred: the game awaits `submitted` after this).
		_answer.call_deferred(req)
		return
	var d := Draft.new()
	d.load_sheet(JSON.parse_string(_sheet_of(req)))
	_drafts[_actor] = d
	_req = req
	active = "from" if d.needs_source() else "to"
	visible = true
	_build()

func hide_decision() -> void:
	visible = false
	_req = {}

func is_planning() -> bool:
	return visible and not _req.is_empty()

func draft() -> Draft:
	return _drafts.get(_actor)

func _answer(req: Dictionary) -> void:
	submitted.emit(draft().answer(req))

func confirm() -> void:
	if is_planning() and draft().problem().is_empty():
		_finish(draft().answer(_req))

## Doesn't ship, or doesn't move.
func pass_turn() -> void:
	if is_planning():
		_finish("")

func _finish(value: String) -> void:
	hide_decision()
	plan_changed.emit()
	submitted.emit(value)

## Confirms (Enter / tests); a plan that isn't complete is filled in first,
## which only tests rely on: the button is disabled then.
func press_primary() -> void:
	if not is_planning():
		return
	draft().fill_default()
	if draft().problem().is_empty():
		confirm()
	else:
		pass_turn()

# --- The board ---

## The territories to light up.
func board_choices() -> Array:
	if not is_planning():
		return []
	var out := []
	for e in (draft().sources() if active == "from" else draft().targets()):
		var place := str(e.territory if active == "from" else e.name)
		if not out.has(place):
			out.append(place)
	return out

## [territory, sector] of the chosen origin and destination.
func planned_places() -> Array:
	if not is_planning():
		return []
	var d := draft()
	var out := []
	if not d.source.is_empty():
		out.append([d.source.territory, int(d.source.sector)])
	if not d.target.is_empty():
		out.append([d.target.name, int(d.sector.get("sector", -1))])
	return out

## The seat whose plan this is.
func actor() -> int:
	return _actor

## A left click on the board. `sector_under` tells which of some sectors of
## the territory was clicked (-1: can't tell).
func click_territory(territory: String, sector_under: Callable) -> void:
	if not is_planning():
		return
	var d := draft()
	var from: Array = d.sources().filter(func(s): return s.territory == territory)
	var to: Array = d.targets().filter(func(t): return t.name == territory)
	if not from.is_empty() and (active == "from" or to.is_empty()):
		var pick := 0
		if from.size() > 1:
			var under: int = sector_under.call(territory, from.map(func(s): return int(s.sector)))
			for i in from.size():
				if int(from[i].sector) == under:
					pick = i
		_choose_source(from[pick])
	elif not to.is_empty():
		var sectors: Array = to[0].sectors.map(func(s): return int(s.sector))
		var under: int = sector_under.call(territory, sectors) if sectors.size() > 1 else -1
		if d.target.get("name") != territory:
			d.choose_target(to[0])
			d.choose_sector(under)
			_next_place()
		elif under >= 0 and under != int(d.sector.sector):
			d.choose_sector(under)
			_build()
		else:
			d.set_total(d.total + 1)
			_refresh()

## A right click on the board: one force fewer; without any left, start over.
func right_click() -> void:
	if not is_planning():
		return
	var d := draft()
	if d.total > 1:
		d.set_total(d.total - 1)
		_refresh()
	else:
		d.clear_places()
		active = "from" if d.needs_source() else "to"
		_build()

func _choose_source(s: Dictionary) -> void:
	draft().choose_source(s)
	_next_place()

# After choosing one place the board offers the other, if it's still open.
func _next_place() -> void:
	var d := draft()
	if d.needs_target() and d.target.is_empty():
		active = "to"
	elif d.needs_source() and d.source.is_empty():
		active = "from"
	_build()

# --- Building ---

func _build() -> void:
	for c in _box.get_children():
		_box.remove_child(c)
		c.queue_free()
	_elite = null
	var d := draft()
	var moving := d.mode == Draft.MOVE
	var who := str(faction_names[_actor]) + ": " if _actor >= 0 and _actor < faction_names.size() else ""
	var what := "move your forces" if moving else "ship your forces"
	if moving and bool(d.sheet.get("second", false)):
		what = "second move (Hajr)"
	_box.add_child(_label(who + what if not who.is_empty() else what.capitalize(), 22, SAND))
	var hint := ""
	if moving:
		hint = "One stack may move up to %d territor%s. " % [int(d.sheet.range), "y" if int(d.sheet.range) == 1 else "ies"]
	if on_board:
		hint += "Click the board: left to choose a place or add a force, right to take one off."
	if not hint.is_empty():
		_box.add_child(_label(hint, 15, MUTED, true))

	if not d.modes().is_empty():
		var modes := HBoxContainer.new()
		modes.add_theme_constant_override("separation", 6)
		for m in d.modes():
			var b := _button(MODE_TEXT[m.mode], func():
				d.set_mode(m.mode)
				active = "from" if d.needs_source() else "to"
				_build())
			b.add_theme_font_size_override("font_size", 15)
			b.size_flags_horizontal = Control.SIZE_EXPAND_FILL
			b.toggle_mode = true
			b.set_pressed_no_signal(m.mode == d.mode)
			b.disabled = not d.mode_open(m.mode)
			modes.add_child(b)
		_box.add_child(modes)

	if d.needs_source():
		var texts := d.sources().map(func(s):
			var twice: bool = d.sources().filter(func(o): return o.territory == s.territory).size() > 1
			return "%s%s  (%d)" % [s.territory, ", sector %d" % int(s.sector) if twice else "", int(s.normal) + int(s.elite)])
		_place_row("from", "From", d.sources(), texts, d.source, _choose_source)
	if d.needs_target():
		_place_row("to", "To", d.targets(), d.targets().map(func(t): return str(t.name)), d.target, func(t):
			d.choose_target(t)
			_next_place())
		if d.target.get("sectors", []).size() > 1:
			_place_row("", "Sector", d.target.sectors, d.target.sectors.map(func(s): return str(s.option)), d.sector, func(s):
				d.choose_sector(int(s.sector))
				_build())
		elif bool(d.sector.get("in_storm", false)):
			_box.add_child(_label(str(d.sector.option), 15, WARN, true))

	var forces := _row("Forces")
	_count = _number(forces)
	_slider = HSlider.new()
	_slider.step = 1.0
	_slider.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	_slider.size_flags_vertical = Control.SIZE_SHRINK_CENTER
	_slider.value_changed.connect(func(v: float):
		if not _refreshing:
			d.set_total(int(v))
			_refresh())
	forces.add_child(_slider)
	for by in [-1, 1]:
		forces.add_child(_button("−" if by < 0 else "+", func():
			d.set_total(d.total + by)
			_refresh()))
	forces.add_child(_button("All" if moving else "Max", func():
		d.set_total(d.max_total())
		_refresh()))
	if int(d.available().elite) > 0:
		var row := _row("Elite")
		_elite = _number(row)
		var note := _label("of them", 15, MUTED)
		note.size_flags_horizontal = Control.SIZE_EXPAND_FILL
		row.add_child(note)
		for by in [-1, 1]:
			row.add_child(_button("−" if by < 0 else "+", func():
				d.set_elite(d.elite + by)
				_refresh()))
	if d.can_karama():
		_switch("Play a Karama: the Spacing Guild's price", d.karama, func(on: bool):
			d.set_karama(on)
			_refresh())
	if d.advisor_choice():
		_switch("Stay advisors there (don't fight)", d.stay_advisors, func(on: bool): d.stay_advisors = on)

	_cost = _label("", 18, TEXT, true)
	_box.add_child(_cost)
	_problem = _label("", 16, WARN, true)
	_box.add_child(_problem)
	var bottom := HBoxContainer.new()
	bottom.add_theme_constant_override("separation", 8)
	_box.add_child(bottom)
	primary = _button("Move" if moving else "Ship", confirm)
	primary.custom_minimum_size = Vector2(0, 48)
	primary.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	bottom.add_child(primary)
	bottom.add_child(_button("Don't move" if moving else "Don't ship", pass_turn))
	_refresh()

# The numbers: everything that changes without changing the places.
func _refresh() -> void:
	var d := draft()
	_refreshing = true
	_slider.max_value = maxi(1, d.max_total())
	_slider.editable = d.max_total() > 0
	_slider.value = d.total
	_refreshing = false
	_count.text = str(d.total)
	if _elite != null:
		_elite.text = str(d.elite)
	_cost.visible = d.mode != Draft.MOVE
	_cost.text = cost_text()
	_problem.text = d.problem()
	_problem.visible = not _problem.text.is_empty()
	primary.disabled = not d.problem().is_empty()
	plan_changed.emit()

func cost_text() -> String:
	var d := draft()
	var own := int(d.sheet.get("own_spice", 0))
	var ally := int(d.sheet.get("spice", 0)) - own
	# Cross-shipping is paid to the bank, never with an ally's spice.
	var have := "you have %d%s" % [own, " + %d from your ally" % ally if ally > 0 and d.mode != Draft.CROSS else ""]
	return "Costs %d spice  (%s)" % [d.cost(), have]

# A place to choose: the button makes the board offer it, the list is the
# other way to choose it (the only one without board art).
func _place_row(what: String, caption: String, entries: Array, texts: Array, chosen: Dictionary, pick: Callable) -> void:
	var row := HBoxContainer.new()
	row.add_theme_constant_override("separation", 8)
	_box.add_child(row)
	if what.is_empty():
		var l := _label(caption, 18, TEXT)
		l.custom_minimum_size.x = CAPTION_WIDTH
		row.add_child(l)
	else:
		var b := _button(caption, func():
			active = what
			_build())
		b.custom_minimum_size.x = CAPTION_WIDTH
		b.toggle_mode = true
		b.set_pressed_no_signal(active == what)
		row.add_child(b)
	var list := OptionButton.new()
	list.name = "List" + caption
	list.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	list.custom_minimum_size.y = 40
	list.clip_text = true
	for t in texts:
		list.add_item(t)
	list.select(entries.find(chosen) if not chosen.is_empty() else -1)
	if chosen.is_empty():
		list.text = "Choose…"
	list.item_selected.connect(func(i: int): pick.call(entries[i]))
	row.add_child(list)

const CAPTION_WIDTH := 84

func _row(caption: String) -> HBoxContainer:
	var row := HBoxContainer.new()
	row.add_theme_constant_override("separation", 8)
	var l := _label(caption, 18, TEXT)
	l.custom_minimum_size.x = CAPTION_WIDTH
	row.add_child(l)
	_box.add_child(row)
	return row

func _number(row: HBoxContainer) -> Label:
	var l := _label("0", 24, SAND)
	l.custom_minimum_size.x = 36
	l.horizontal_alignment = HORIZONTAL_ALIGNMENT_CENTER
	row.add_child(l)
	return l

func _switch(text: String, on: bool, change: Callable) -> void:
	var b := CheckButton.new()
	b.text = text
	b.add_theme_font_size_override("font_size", 16)
	b.set_pressed_no_signal(on)
	b.toggled.connect(change)
	_box.add_child(b)

func _button(text: String, action: Callable) -> Button:
	var b := Button.new()
	b.text = text
	b.custom_minimum_size = Vector2(44, 40)
	b.pressed.connect(action)
	return b

func _label(text: String, font_size: int, color: Color, wrap := false) -> Label:
	var l := Label.new()
	l.text = text
	l.add_theme_font_size_override("font_size", font_size)
	l.add_theme_color_override("font_color", color)
	if wrap:
		l.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	return l

## Worst case for layout checks: the Guild's ally-funded shipment with every row.
func show_sample() -> void:
	var sectors := [{"sector": 15, "option": "Sector 15", "in_storm": false},
		{"sector": 16, "option": "Sector 16 (in the storm: half of them die)", "in_storm": true}]
	var costs := range(21)
	show_decision({"topic": "ship.type", "kind": "select", "actor_index": 0, "context": {"plan": JSON.stringify({
		"kind": "ship", "spice": 20, "own_spice": 12, "karama": true, "reserves": {"normal": 15, "elite": 5},
		"modes": [{"mode": "reserves", "option": "a"}, {"mode": "cross", "option": "b"}, {"mode": "return", "option": "c"}],
		"targets": [{"name": "Habbanya Ridge Flat", "sectors": sectors, "costs": costs, "karama_costs": costs}],
		"sources": [{"territory": "Carthag", "sector": 11, "option": "", "normal": 3, "elite": 0}],
		"cross_targets": [{"name": "Arrakeen", "sectors": [], "costs": costs}], "return_costs": [0, 1, 1]})}})
	draft().choose_target(draft().targets()[0])
	_build()
