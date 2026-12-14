extends PanelContainer

# Fremen starting forces: one screen instead of a question per place.
#
# The engine asks, per place, how many of the 10 forces go there
# (setup.fremen_forces, context: territory, remaining, territories, total,
# fedaykin) and how many of those are Fedaykin (setup.fremen_fedaykin). On the
# first question this panel shows all three places with -/+ for forces and
# Fedaykin, starting empty. The board highlights them: a left click adds a
# force there, a right click takes one off, and the plan shows on the board as
# it changes (`plan_changed`, drawn by game.gd). Confirm answers the current
# question, and every later one is answered from the same plan without
# showing anything.

signal submitted(value: String)
signal plan_changed

const TOPICS := ["setup.fremen_forces", "setup.fremen_fedaykin"]
const SAND := Color("d6b36a")
const TEXT := Color("e8dfc8")
const MUTED := Color("8f8778")

var primary: Button = null
var places: Array = []          # territory names, in the engine's order
var forces: Dictionary = {}     # territory -> forces
var fedaykin: Dictionary = {}   # territory -> Fedaykin among them
var total := 10
var fedaykin_total := 0
var _planned := false           # Confirm pressed: later questions answer themselves
var _box: VBoxContainer
var _rows: Dictionary = {}      # territory -> {forces: Label, fedaykin: Label}
var _left: Label

func _ready() -> void:
	visible = false
	_box = VBoxContainer.new()
	_box.add_theme_constant_override("separation", 10)
	add_child(_box)

func handles(req: Dictionary) -> bool:
	return str(req.get("topic", "")) in TOPICS

## True while the player is placing (the board's clicks add forces).
func is_placing() -> bool:
	return visible and not _planned

func show_decision(req: Dictionary) -> void:
	var ctx: Dictionary = req.get("context", {})
	if str(req.get("topic", "")) == "setup.fremen_forces" and not _planned and places.is_empty():
		places = str(ctx.get("territories", "")).split("|", false)
		total = int(ctx.get("total", 10))
		fedaykin_total = int(ctx.get("fedaykin", 0))
		_default_plan()
		_build()
		visible = true
		return
	# Answer from the plan (deferred: the game awaits `submitted` after this).
	_answer_from_plan.call_deferred(req)

func hide_decision() -> void:
	if _planned:
		visible = false

## The default answer (tests): places what is left the way the AI does
## (4 / 3 / 3, one Fedaykin in each), then confirms.
func press_primary() -> void:
	if primary == null or not visible:
		return
	if _placed() < total:
		var split := [4, 3, 3]
		for i in places.size():
			forces[places[i]] = split[i] if i < split.size() else 0
			fedaykin[places[i]] = mini(1, int(forces[places[i]])) if i < fedaykin_total else 0
		_refresh()
	primary.pressed.emit()

## Adds one force to a place (a left click on the board); nothing once all
## are placed.
func add_force(territory: String) -> void:
	if is_placing() and forces.has(territory):
		_change(territory, 1)

## Takes one force off a place (a right click on the board): a plain force
## first, a Fedaykin when only Fedaykin are left.
func remove_force(territory: String) -> void:
	if is_placing() and forces.has(territory):
		_change(territory, -1)

## The plan as board stacks: territory -> {normal, elite}, places with forces only.
func planned_units() -> Dictionary:
	var out := {}
	for p in places:
		if int(forces[p]) > 0:
			out[p] = {"normal": int(forces[p]) - int(fedaykin[p]), "elite": int(fedaykin[p])}
	return out

func _default_plan() -> void:
	# Start empty: the player puts every force down.
	for p in places:
		forces[p] = 0
		fedaykin[p] = 0

func _placed() -> int:
	var n := 0
	for p in places:
		n += int(forces[p])
	return n

func _fedaykin_placed() -> int:
	var n := 0
	for p in places:
		n += int(fedaykin[p])
	return n

func _change(territory: String, d: int) -> void:
	var v := int(forces[territory]) + d
	if v < 0 or (d > 0 and _placed() >= total):
		return
	forces[territory] = v
	fedaykin[territory] = mini(int(fedaykin[territory]), v)
	_refresh()

func _change_fedaykin(territory: String, d: int) -> void:
	var v := int(fedaykin[territory]) + d
	if v < 0 or v > int(forces[territory]) or (d > 0 and _fedaykin_placed() >= fedaykin_total):
		return
	fedaykin[territory] = v
	_refresh()

func _build() -> void:
	for c in _box.get_children():
		c.queue_free()
	_rows.clear()
	_box.add_child(_label("Place your starting forces", 24, SAND))
	_box.add_child(_label("Your %d forces start in these sietches. Left-click a highlighted sietch on the board to add a force there, right-click to take one off, or use - and +." % total, 16, TEXT, true))
	for p in places:
		var row := HBoxContainer.new()
		row.add_theme_constant_override("separation", 8)
		_box.add_child(row)
		var name_l := _label(p, 18, TEXT)
		name_l.size_flags_horizontal = Control.SIZE_EXPAND_FILL
		row.add_child(name_l)
		row.add_child(_step_button("−", func(): _change(p, -1)))
		var f := _label("0", 20, SAND)
		f.custom_minimum_size.x = 32
		f.horizontal_alignment = HORIZONTAL_ALIGNMENT_CENTER
		row.add_child(f)
		row.add_child(_step_button("+", func(): _change(p, 1)))
		var fd: Label = null
		if fedaykin_total > 0:
			row.add_child(_label("  Fedaykin", 14, MUTED))
			row.add_child(_step_button("−", func(): _change_fedaykin(p, -1)))
			fd = _label("0", 18, SAND)
			fd.custom_minimum_size.x = 24
			fd.horizontal_alignment = HORIZONTAL_ALIGNMENT_CENTER
			row.add_child(fd)
			row.add_child(_step_button("+", func(): _change_fedaykin(p, 1)))
		_rows[p] = {"forces": f, "fedaykin": fd}
	_left = _label("", 15, MUTED, true)
	_box.add_child(_left)
	primary = Button.new()
	primary.text = "Confirm"
	primary.custom_minimum_size = Vector2(200, 48)
	primary.pressed.connect(_confirm)
	_box.add_child(primary)
	_refresh()

func _refresh() -> void:
	for p in _rows:
		_rows[p].forces.text = str(forces[p])
		if _rows[p].fedaykin != null:
			_rows[p].fedaykin.text = str(fedaykin[p])
	var left := total - _placed()
	var parts := []
	if left > 0:
		parts.append("%d force%s left to place" % [left, "" if left == 1 else "s"])
	if fedaykin_total > 0:
		parts.append("%d of %d Fedaykin placed (the rest stay in reserve)" % [_fedaykin_placed(), fedaykin_total])
	_left.text = ". ".join(parts) + ("." if not parts.is_empty() else "")
	if primary != null:
		primary.disabled = left > 0
	plan_changed.emit()

func _confirm() -> void:
	if _placed() < total:
		return
	_planned = true
	visible = false
	plan_changed.emit()
	submitted.emit(str(forces[places[0]]))

func _answer_from_plan(req: Dictionary) -> void:
	var terr := str(req.get("context", {}).get("territory", ""))
	var hi := int(req.get("int_max", 0))
	var v := 0
	if str(req.get("topic", "")) == "setup.fremen_fedaykin":
		v = int(fedaykin.get(terr, 0))
	else:
		v = int(forces.get(terr, 0))
	submitted.emit(str(clampi(v, int(req.get("int_min", 0)), hi)))

func _step_button(text: String, action: Callable) -> Button:
	var b := Button.new()
	b.text = text
	b.custom_minimum_size = Vector2(40, 36)
	b.pressed.connect(action)
	return b

func _label(text: String, size: int, color: Color, wrap := false) -> Label:
	var l := Label.new()
	l.text = text
	l.add_theme_font_size_override("font_size", size)
	l.add_theme_color_override("font_color", color)
	if wrap:
		l.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	return l
