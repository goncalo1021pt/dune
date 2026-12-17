extends CanvasLayer

# Inspector autoload (#98): read any card, leader or faction,
# wherever it appears.
#
#   hover        a preview next to the mouse
#   left click   opens it large (on a button, left click still chooses it)
#   right click  opens it large, buttons included
#   Esc, Enter or a click outside closes it; a click on another card shows that one
#
# Nothing has to be wired per screen. A control shows something when it has a
# meta "card", "leader" or "faction" (its name) and optionally "note" (a line about it
# here, e.g. "Has fought this turn"): CardArt tiles have them, and
# CardArt.copy_subject() gives them to a button around a tile. Names in text
# are links (scripts/ui/name_links.gd). From code: Inspector.show_card(name),
# Inspector.show_leader(name), Inspector.show_faction(name).
#
# It never pauses the game or answers a question. Cards and leaders show only
# printed rules plus the tile's own note. A faction sheet also shows the rules
# in play and what everyone can see of the faction: the screen that knows gives
# them through `faction_source`, and it decides what the viewer may see.

const VIEW := preload("res://scenes/overlays/inspector.tscn")
const HOVER_DELAY := 0.3

## The skin whose art is shown (the game screen sets it); null = styled tiles.
var skin = null
var view: Control = null
## func(faction: String) -> {rules, state} from the current screen (see
## game/faction_info.gd); invalid = no game, so only the basic texts.
var faction_source := Callable()

var _link: Dictionary = {}          # the hovered name link...
var _link_source: Control = null    # ...and the text it's in
var _hovered_key := ""
var _hovered_for := 0.0

func _ready() -> void:
	layer = 100   # above every screen and the pause menu, below the Router's fade
	process_mode = Node.PROCESS_MODE_ALWAYS
	view = VIEW.instantiate()
	add_child(view)
	Router.screen_changed.connect(func(_id): close())

func show_card(card_name: String, note := "") -> void:
	open({"kind": "card", "name": card_name, "note": note})

func show_leader(leader_name: String, note := "") -> void:
	open({"kind": "leader", "name": leader_name, "note": note})

func show_faction(faction: String, note := "") -> void:
	open({"kind": "faction", "name": faction, "note": note})

## Opens {kind, name, note}, replacing what's open.
func open(target: Dictionary) -> void:
	view.hide_preview()
	view.open(target, skin, _info(target))

## The game moved on: an open faction sheet shows the new state.
func refresh() -> void:
	if is_open() and view.target.kind == "faction":
		view.open(view.target, skin, _info(view.target))

func _info(target: Dictionary) -> Dictionary:
	if target.kind != "faction" or not faction_source.is_valid():
		return {}
	return faction_source.call(target.name)

func close() -> void:
	view.close()
	view.hide_preview()

func is_open() -> bool:
	return view.is_open()

## True when a click now is for the inspector (it's open, or the mouse is on
## something it can show).
func wants_click() -> bool:
	return is_open() or not target_under_mouse().is_empty()

## NameLinks reports the name under the mouse in `source` ({} = none).
func hover_link(source: Control, target: Dictionary) -> void:
	_link = target
	_link_source = source

## What the mouse is on: {kind, name, note, in_button}, or {}.
func target_under_mouse() -> Dictionary:
	var c := get_viewport().gui_get_hovered_control()
	if c == null:
		return {}
	if not _link.is_empty() and c == _link_source:
		return _link
	return subject_of(c)

## The card or leader shown by `c` or a control around it, or {}.
static func subject_of(c: Control) -> Dictionary:
	var out := {}
	var n: Node = c
	while n is Control:
		if out.is_empty():
			for kind in ["card", "leader", "faction"]:
				if n.has_meta(kind):
					out = {"kind": kind, "name": str(n.get_meta(kind)), "note": str(n.get_meta("note", "")), "in_button": false}
		if not out.is_empty() and n is BaseButton:
			out.in_button = true
		n = n.get_parent()
	return out

func _process(delta: float) -> void:
	var t := {} if is_open() else target_under_mouse()
	var key := "" if t.is_empty() else "%s/%s/%s" % [t.kind, t.name, t.get("note", "")]
	if key != _hovered_key:
		_hovered_key = key
		_hovered_for = 0.0
		view.hide_preview()
	if key.is_empty():
		return
	_hovered_for += delta
	if _hovered_for >= HOVER_DELAY:
		view.preview(t, skin, view.get_global_mouse_position())

func _input(event: InputEvent) -> void:
	if event is InputEventKey or event is InputEventAction or event is InputEventJoypadButton:
		_close_on(event)
		return
	if not (event is InputEventMouseButton) or not event.pressed:
		return
	if not event.button_index in [MOUSE_BUTTON_LEFT, MOUSE_BUTTON_RIGHT]:
		return
	var t := target_under_mouse()
	# Inside the open panel only its own links do something (a faction's
	# leaders, a leader's faction).
	if is_open() and view.has_point(event.position) and t.is_empty():
		return
	if is_open():
		# Only closes or replaces: the click must not answer a question below.
		if t.is_empty():
			close()
		else:
			open(t)
	elif t.is_empty() or (event.button_index == MOUSE_BUTTON_LEFT and t.get("in_button", false)):
		return
	else:
		open(t)
	get_viewport().set_input_as_handled()

# Esc closes; so does Enter, which would otherwise answer the question
# underneath while you are reading.
func _close_on(event: InputEvent) -> void:
	if not is_open() or Settings.is_fullscreen_toggle(event):
		return
	if event.is_action_pressed("ui_cancel") or event.is_action_pressed("ui_accept"):
		close()
		get_viewport().set_input_as_handled()
