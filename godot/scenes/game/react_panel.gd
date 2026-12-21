extends PanelContainer

# A chance to react (#157), in the side column so the board stays visible:
# what is about to happen, the card that could stop it, and a React button
# with a countdown. Pressing it stops the clock; letting it run out, or "Let it
# happen", goes on without playing anything.
#
# It answers the engine's questions whose context has "react":
#   "1"      you hold `card`: React, then confirm playing it
#   "table"  hot-seat: everyone is asked, whoever holds what; React, then who
#   "asked"  you already said you react: no countdown
#
# The countdown is the "game/reaction_time" setting (0 = no limit). It stands
# still while the game is paused and while a card is open in the Inspector.

signal submitted(value: String)

const CardArt := preload("res://scripts/ui/card_art.gd")
const FactionSheet := preload("res://scripts/ui/faction_sheet.gd")
const Pacing := preload("res://scripts/game/pacing.gd")

const SAND := Color("#d9a75b")
const MUTED := Color("#8f8778")
const TEXT := Color("#e8dcc4")
const CARD := Vector2(84, 118)

## Faction name per player index (from the snapshot).
var faction_names: Array = []
## True while the game is held by the Pause button.
var held: Callable = func(): return false
## Tests speed the clock up with this.
var time_scale := 1.0
var skin = null

var _req: Dictionary = {}
var _left := 0.0       # seconds; only while _counting
var _counting := false
var _box: VBoxContainer
var _bar: ProgressBar = null
var _react: Button = null

func _ready() -> void:
	visible = false
	_box = VBoxContainer.new()
	_box.add_theme_constant_override("separation", 10)
	add_child(_box)

func handles(req: Dictionary) -> bool:
	return not _how(req).is_empty()

static func _how(req: Dictionary) -> String:
	return str(req.get("context", {}).get("react", ""))

func show_decision(req: Dictionary) -> void:
	_req = req
	var limit := float(Settings.get_value("game", "reaction_time"))
	_counting = _how(req) != "asked" and limit > 0.0
	_left = limit
	visible = true
	if _how(req) == "asked":
		_show_choice()
	else:
		_show_offer()

func hide_decision() -> void:
	visible = false
	_counting = false
	_req = {}

func is_asking() -> bool:
	return visible and not _req.is_empty()

## The clock is running.
func is_counting() -> bool:
	return is_asking() and _counting

func seconds_left() -> float:
	return _left

## React: stops the clock and shows what you can do.
func react() -> void:
	if not is_asking() or _react == null:
		return
	_counting = false
	_show_choice()

## Lets it happen: no card is played.
func let_it_happen() -> void:
	if is_asking():
		_answer("n" if str(_req.get("kind", "")) == "yn" else "")

## The main answer (tests): plays the card you hold; at a table, nobody reacts.
func press_primary() -> void:
	if not is_asking():
		return
	match str(_req.get("kind", "")):
		"yn":
			_answer("y")
		_:
			_answer("" if _how(_req) == "table" else str(_req.get("options", [""])[0]))

func _answer(value: String) -> void:
	hide_decision()
	submitted.emit(value)

func _process(_delta: float) -> void:
	if not is_counting() or held.call() or get_tree().paused or Inspector.is_open():
		return
	_left -= get_process_delta_time() * time_scale
	if _left <= 0.0:
		let_it_happen()
	elif _bar != null:
		_bar.value = _left
		_react.text = "React  (%d)" % ceili(_left)

func _input(event: InputEvent) -> void:
	if not is_asking() or _react == null or get_tree().paused or Inspector.is_open():
		return
	if not (event is InputEventKey) or not event.pressed or event.echo:
		return
	match event.keycode:
		KEY_R:
			react()
		KEY_SPACE:
			let_it_happen()
		_:
			return
	get_viewport().set_input_as_handled()

# --- What it shows ---

func _start(title: String) -> void:
	for c in _box.get_children():
		_box.remove_child(c)
		c.queue_free()
	_bar = null
	_react = null
	var actor := int(_req.get("actor_index", -1))
	var row := HBoxContainer.new()
	row.add_theme_constant_override("separation", 14)
	_box.add_child(row)
	var card := str(_req.context.get("card", ""))
	if not card.is_empty():
		row.add_child(CardArt.card_tile(card, skin, CARD))
	var texts := VBoxContainer.new()
	texts.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	texts.add_theme_constant_override("separation", 6)
	row.add_child(texts)
	if actor >= 0 and actor < faction_names.size():
		texts.add_child(_label(str(faction_names[actor]), 18, SAND))
	texts.add_child(_label(title, 20, TEXT))

func _show_offer() -> void:
	_start(str(_req.context.get("action", "")))
	if _counting:
		_bar = ProgressBar.new()
		_bar.show_percentage = false
		_bar.custom_minimum_size.y = 10
		_bar.step = 0.0
		var fill := StyleBoxFlat.new()
		fill.bg_color = SAND
		fill.set_corner_radius_all(5)
		_bar.add_theme_stylebox_override("fill", fill)
		_bar.max_value = _left
		_bar.value = _left
		_box.add_child(_bar)
	var row := _buttons()
	_react = _button("React" + ("  (%d)" % ceili(_left) if _counting else ""), react)
	_react.add_theme_color_override("font_color", SAND)
	_react.tooltip_text = "Stop the clock and choose (R)"
	row.add_child(_react)
	var on := _button("Let it happen", let_it_happen)
	on.tooltip_text = "Go on without playing a card (Space)"
	row.add_child(on)

func _show_choice() -> void:
	_start(str(_req.get("prompt", "")) if _how(_req) != "table" else "Who reacts? Only they should look at the screen next.")
	if str(_req.get("kind", "")) == "yn":
		var row := _buttons()
		row.add_child(_button("Play %s" % str(_req.context.get("card", "it")), func(): _answer("y")))
		row.add_child(_button("Keep it", func(): _answer("n")))
		return
	for o in _req.get("options", []):
		var b := _button(str(o), func(): _answer(str(o)))
		b.set_meta("option", str(o))
		_box.add_child(b)
	if bool(_req.get("allow_none", false)):
		_box.add_child(_button("Nobody", let_it_happen))

func _buttons() -> HBoxContainer:
	var row := HBoxContainer.new()
	row.add_theme_constant_override("separation", 10)
	_box.add_child(row)
	return row

# They never take the focus: Enter and Space must not play a card by accident.
func _button(text: String, action: Callable) -> Button:
	var b := Button.new()
	b.text = text
	b.focus_mode = Control.FOCUS_NONE
	b.custom_minimum_size = Vector2(0, 48)
	b.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	b.pressed.connect(action)
	return b

func _label(text: String, font_size: int, color: Color) -> Label:
	var l := Label.new()
	l.text = text
	l.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	l.add_theme_font_size_override("font_size", font_size)
	l.add_theme_color_override("font_color", color)
	return l

## Worst case for layout checks: six people at the table, after React.
func show_sample() -> void:
	show_decision({"topic": "react.window", "kind": "select", "actor_index": -1, "allow_none": true,
		"options": ["Atreides", "Harkonnen", "Fremen", "Emperor", "Spacing Guild", "Bene Gesserit"],
		"context": {"react": "table", "action": "The storm is about to move 6 sectors, to sector 14"}})
	react()
