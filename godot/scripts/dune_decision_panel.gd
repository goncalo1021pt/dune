extends PanelContainer
class_name DuneDecisionPanel

# Renders a pending DecisionRequest from the FFI v2 protocol and waits for
# the user to pick a value. Emits `submitted(value: String)` with the string
# that should be wrapped in `{"value": ...}` and handed to
# dune_session_submit_decision.
#
# The three primitive kinds (per snapshot_schema.md §"Decision protocol") map
# to three concrete widget rows:
#   yn     → Yes / No buttons        → emits "y" / "n"
#   int    → slider + −/+, Min/Max, Submit (Enter) → emits the value as a string
#   select → one button per option   → emits the chosen option, or "" if
#                                       allow_none and the player skips
#
# We build the children in code so the scene file stays small. Styling comes
# from the project theme; the game screen (scenes/game/game.tscn) hosts it.

signal submitted(value: String)

## The answer that goes back to the previous question (kDecisionBack in the
## engine), legal when the request has allow_back.
const BACK := "<back>"

const NameLinks := preload("res://scripts/ui/name_links.gd")
const FactionInfo := preload("res://scripts/game/faction_info.gd")
const GameData := preload("res://scripts/game/game_data.gd")

const PROMPT_FONT_SIZE := 20
## Option buttons shown before the list scrolls.
const OPTIONS_VISIBLE := 7

## Faction name per player index (from the snapshot), so the panel can say
## "Decision for Atreides" instead of "player 0".
var faction_names: Array = []

@onready var _vbox: VBoxContainer = VBoxContainer.new()
@onready var _prompt: RichTextLabel = RichTextLabel.new()
@onready var _actor: Label = Label.new()
@onready var _yn_row: HBoxContainer = HBoxContainer.new()
@onready var _hint: Label = Label.new()
@onready var _int_row: VBoxContainer = VBoxContainer.new()
@onready var _int_slider: HSlider = HSlider.new()
@onready var _int_value: Label = Label.new()
@onready var _int_submit: Button = Button.new()
@onready var _select_row: VBoxContainer = VBoxContainer.new()
@onready var _select_grid: VBoxContainer = VBoxContainer.new()
# Long option lists (e.g. 24 destination territories) scroll inside a capped
# area instead of growing the panel past the screen.
@onready var _select_scroll: ScrollContainer = ScrollContainer.new()
@onready var _select_skip: Button = Button.new()

var _kind: String = ""
var _allow_back := false
@onready var _back: Button = Button.new()

func _ready() -> void:
	visible = false
	add_child(_vbox)
	_vbox.add_theme_constant_override("separation", 6)

	_actor.add_theme_color_override("font_color", Color(0.851, 0.655, 0.357))
	_actor.add_theme_font_size_override("font_size", 22)
	_vbox.add_child(_actor)

	_prompt.bbcode_enabled = true
	_prompt.fit_content = true
	_prompt.add_theme_font_size_override("normal_font_size", PROMPT_FONT_SIZE)
	NameLinks.watch(_prompt)   # cards and leaders in the question can be read (#98)
	_vbox.add_child(_prompt)

	# "Click a highlighted territory on the board" when the board can answer (#55).
	_hint.autowrap_mode = TextServer.AUTOWRAP_WORD_SMART
	_hint.add_theme_font_size_override("font_size", 16)
	_hint.add_theme_color_override("font_color", Color("#e8b860"))
	_hint.visible = false
	_vbox.add_child(_hint)

	# yn row
	var yes := Button.new()
	yes.text = "Yes"
	yes.pressed.connect(func(): _emit("y"))
	var no := Button.new()
	no.text = "No"
	no.pressed.connect(func(): _emit("n"))
	_yn_row.add_child(yes)
	_yn_row.add_child(no)
	_vbox.add_child(_yn_row)

	# int row: the value, a slider, and quick buttons. Most answers are "all"
	# or "none", so Min / Max are one click.
	_int_row.add_theme_constant_override("separation", 6)
	var top := HBoxContainer.new()
	top.add_theme_constant_override("separation", 8)
	_int_value.add_theme_font_size_override("font_size", 26)
	_int_value.custom_minimum_size.x = 56
	_int_value.horizontal_alignment = HORIZONTAL_ALIGNMENT_CENTER
	top.add_child(_int_value)
	_int_slider.step = 1.0
	_int_slider.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	_int_slider.size_flags_vertical = Control.SIZE_SHRINK_CENTER
	_int_slider.custom_minimum_size.y = 32
	_int_slider.value_changed.connect(func(v): _int_value.text = str(int(v)))
	top.add_child(_int_slider)
	_int_row.add_child(top)
	var buttons := HBoxContainer.new()
	buttons.add_theme_constant_override("separation", 6)
	for spec in [["Min", "min"], ["−", -1], ["+", 1], ["Max", "max"]]:
		var b := Button.new()
		b.text = spec[0]
		b.custom_minimum_size = Vector2(64, 40)
		var what = spec[1]
		b.pressed.connect(func():
			if what is String:
				_int_slider.value = _int_slider.min_value if what == "min" else _int_slider.max_value
			else:
				_int_slider.value += what)
		buttons.add_child(b)
	_int_submit.text = "Submit"
	_int_submit.custom_minimum_size = Vector2(120, 40)
	_int_submit.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	_int_submit.pressed.connect(func(): _emit(str(int(_int_slider.value))))
	buttons.add_child(_int_submit)
	_int_row.add_child(buttons)
	_vbox.add_child(_int_row)

	# select row (header + option list + skip)
	_select_row.add_theme_constant_override("separation", 4)
	_select_scroll.horizontal_scroll_mode = ScrollContainer.SCROLL_MODE_DISABLED
	_select_grid.size_flags_horizontal = Control.SIZE_EXPAND_FILL
	_select_scroll.add_child(_select_grid)
	_select_row.add_child(_select_scroll)
	_select_skip.text = "Skip"
	_select_skip.pressed.connect(func(): _emit(""))
	_select_row.add_child(_select_skip)
	_vbox.add_child(_select_row)

	# Back: re-ask the previous question of a shipment or movement.
	_back.text = "← Back"
	_back.tooltip_text = "Back to the previous question (right-click the board, or Backspace)"
	_back.size_flags_horizontal = Control.SIZE_SHRINK_BEGIN
	_back.custom_minimum_size = Vector2(120, 40)
	_back.pressed.connect(go_back)
	_vbox.add_child(_back)
	_vbox.move_child(_back, _hint.get_index() + 1)   # right under the question

	_yn_row.visible = false
	_int_row.visible = false
	_select_row.visible = false
	_back.visible = false

# Pass the parsed DecisionRequest JSON dictionary.
func show_decision(req: Dictionary) -> void:
	_kind = str(req.get("kind", ""))
	var actor_idx := int(req.get("actor_index", -1))
	if actor_idx < 0:
		_actor.text = ""
	elif actor_idx < faction_names.size() and not str(faction_names[actor_idx]).is_empty():
		_actor.text = "Decision for %s" % faction_names[actor_idx]
	else:
		_actor.text = "Decision for player %d" % actor_idx
	_prompt.text = NameLinks.link(NameLinks.escape(str(req.get("prompt", "")))) if _kind != "" else "(no pending decision)"

	_allow_back = bool(req.get("allow_back", false))
	_back.visible = _allow_back
	_yn_row.visible = (_kind == "yn")
	_int_row.visible = (_kind == "int")
	_select_row.visible = (_kind == "select")

	if _kind == "int":
		var lo := int(req.get("int_min", 0))
		var hi := int(req.get("int_max", 0))
		_int_slider.min_value = lo
		_int_slider.max_value = maxi(hi, lo)
		# "How many forces?" defaults to all of them; other numbers to the minimum.
		var topic := str(req.get("topic", ""))
		_int_slider.value = hi if topic in ["ship.count", "move.count"] else lo
		_int_value.text = str(int(_int_slider.value))
		_int_submit.disabled = (hi < lo)
		_int_slider.grab_focus.call_deferred()
	elif _kind == "select":
		_clear_select_grid()
		var options: Array = req.get("options", [])
		for opt_v in options:
			var opt := String(opt_v)
			var btn := Button.new()
			btn.text = opt if not opt.is_empty() else "(empty)"
			# A card, leader or faction to choose: hover or right-click reads it (#98).
			if GameData.card_names().has(opt):
				btn.set_meta("card", opt)
			elif GameData.leader_names().has(opt):
				btn.set_meta("leader", opt)
			elif FactionInfo.names().has(opt):
				btn.set_meta("faction", opt)
			btn.pressed.connect(func(): _emit(opt))
			_select_grid.add_child(btn)
		_select_skip.visible = bool(req.get("allow_none", false))
		# Height for up to OPTIONS_VISIBLE buttons; more scroll.
		var row_h := 44.0
		_select_scroll.custom_minimum_size.y = minf(options.size(), OPTIONS_VISIBLE) * row_h
		_select_scroll.scroll_vertical = 0
	visible = true

func hide_decision() -> void:
	visible = false
	_kind = ""
	set_hint("")

## Whether the pending question can go back to the previous one.
func can_go_back() -> bool:
	return visible and _allow_back and not _kind.is_empty()

## Goes back to the previous question, when that's allowed.
func go_back() -> void:
	if can_go_back():
		_emit(BACK)

## A line under the prompt, e.g. telling the player they can answer on the
## board. Empty hides it.
func set_hint(text: String) -> void:
	_hint.text = text
	_hint.visible = not text.is_empty()

## Answers the pending question with `value` (e.g. a territory clicked on the
## board). Ignored when nothing is asked.
func submit(value: String) -> void:
	if visible and not _kind.is_empty():
		_emit(value)

## The main answer (Enter / tests): Yes, Submit, or the first option.
func press_primary() -> void:
	if not visible:
		return
	match _kind:
		"yn":
			_emit("y")
		"int":
			if not _int_submit.disabled:
				_int_submit.pressed.emit()
		"select":
			var first := _select_grid.get_children().filter(func(b): return not b.is_queued_for_deletion())
			if not first.is_empty():
				first[0].pressed.emit()
			elif _select_skip.visible:
				_emit("")

func _unhandled_input(event: InputEvent) -> void:
	if can_go_back() and event is InputEventKey and event.pressed and event.keycode == KEY_BACKSPACE:
		get_viewport().set_input_as_handled()
		go_back()
		return
	# Enter submits a number.
	if visible and _kind == "int" and event.is_action_pressed("ui_accept") and not _int_submit.disabled:
		get_viewport().set_input_as_handled()
		_int_submit.pressed.emit()

func _clear_select_grid() -> void:
	for c in _select_grid.get_children():
		c.queue_free()

func _emit(value: String) -> void:
	# Hide before emitting — the listener typically calls show_decision again
	# for the next decision, so we don't want a stale frame in between.
	visible = false
	emitted_value_cache = value
	submitted.emit(value)

# Last value emitted — useful for tests/debug, otherwise ignore.
var emitted_value_cache: String = ""
