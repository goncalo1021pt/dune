extends Node

# Router autoload: every screen change in the game goes through here.
#
#   Router.go("settings")                     # push current screen, show settings
#   Router.go("game", {"seed": 42})           # params reach the new screen
#   Router.go("main_menu", {}, false)         # replace without adding history
#   Router.back()                             # previous screen (also on Esc)
#
# Screens never call get_tree().change_scene_*() themselves, so adding a
# screen is one line in SCREENS (or a register() call) and every transition
# gets the same fade.
#
# Optional hooks a screen's root node may implement:
#   func on_route(params: Dictionary) -> void
#       Called with the go() params *before* the node enters the tree, so
#       _ready() can already use them.
#   func on_back_requested() -> bool
#       Called when the player presses Esc / ui_cancel. Return true if the
#       screen handled it itself (e.g. the game opens its pause overlay);
#       return false to let the Router go back.

signal screen_changed(id: String)

# Screen id -> scene path. Ids are what the rest of the code uses; paths can
# move without touching callers.
const SCREENS := {
	"boot": "res://scenes/boot/boot.tscn",
	"splash": "res://scenes/boot/splash.tscn",
	"intro": "res://scenes/boot/intro.tscn",
	"main_menu": "res://scenes/menus/main_menu.tscn",
	"settings": "res://scenes/menus/settings_screen.tscn",
	"how_to_play": "res://scenes/menus/how_to_play.tscn",
	"credits": "res://scenes/menus/credits.tscn",
	"game_setup": "res://scenes/game/game_setup.tscn",
	"game": "res://scenes/game/game.tscn",
	"results": "res://scenes/game/results.tscn",
}

const FADE_TIME := 0.18

## Turn off for tests or when a screen must swap instantly.
var transitions_enabled := true

var current_id: String = ""
var _registry: Dictionary = SCREENS.duplicate()
var _history: Array[Dictionary] = []    # [{id, params}], most recent last
var _current_params: Dictionary = {}
var _busy := false
var _pending: Dictionary = {}   # go() requested during a transition
var _fade_layer: CanvasLayer
var _fade_rect: ColorRect

func _ready() -> void:
	process_mode = Node.PROCESS_MODE_ALWAYS   # still works while the tree is paused
	_build_fade()
	# The scene Godot launched with counts as the first screen if registered.
	var start := get_tree().current_scene
	if start != null:
		current_id = id_for_path(start.scene_file_path)

# --- Registry ---

func register(id: String, scene_path: String) -> void:
	_registry[id] = scene_path

## Removes a screen id (or restores it from SCREENS when given a path).
## Mostly for tests that register stand-in screens.
func unregister(id: String) -> void:
	_registry.erase(id)
	if SCREENS.has(id):
		_registry[id] = SCREENS[id]

func has_screen(id: String) -> bool:
	return _registry.has(id)

func id_for_path(scene_path: String) -> String:
	for id in _registry:
		if _registry[id] == scene_path:
			return id
	return ""

# --- Navigation ---

## Shows screen `id`. Returns false if the id is unknown or its scene is
## missing. A go() requested mid-transition (e.g. from a screen's _ready while
## it is still fading in) is queued and runs as soon as the transition ends;
## only the latest queued request is kept.
func go(id: String, params: Dictionary = {}, add_to_history := true) -> bool:
	if not _registry.has(id):
		push_error("Router: unknown screen '%s'" % id)
		return false
	if not ResourceLoader.exists(_registry[id]):
		push_error("Router: screen '%s' points at missing scene %s" % [id, _registry[id]])
		return false
	if _busy:
		_pending = {"id": id, "params": params, "history": add_to_history}
		return true
	if add_to_history and not current_id.is_empty():
		_history.append({"id": current_id, "params": _current_params})
	await _switch(id, params)
	return true

## Returns to the previous screen with the params it was opened with.
## Returns false when there is nowhere to go back to.
func back() -> bool:
	if _busy or _history.is_empty():
		return false
	var prev: Dictionary = _history.pop_back()
	await _switch(prev.id, prev.params)
	return true

func can_go_back() -> bool:
	return not _history.is_empty()

## Drops the back stack, e.g. on reaching the main menu so Esc can't return
## into the intro or a finished game.
func clear_history() -> void:
	_history.clear()

func history_ids() -> Array[String]:
	var out: Array[String] = []
	for h in _history:
		out.append(h.id)
	return out

func _unhandled_input(event: InputEvent) -> void:
	if not event.is_action_pressed("ui_cancel"):
		return
	var screen := get_tree().current_scene
	if screen != null and screen.has_method("on_back_requested") and screen.on_back_requested():
		get_viewport().set_input_as_handled()
		return
	if can_go_back():
		get_viewport().set_input_as_handled()
		back()

# --- Internals ---

func _switch(id: String, params: Dictionary) -> void:
	_busy = true
	var packed := load(_registry[id]) as PackedScene
	if packed == null:
		push_error("Router: could not load '%s' for screen '%s'" % [_registry[id], id])
		_busy = false
		return
	if transitions_enabled:
		await _fade(1.0)

	var tree := get_tree()
	var old := tree.current_scene
	var node := packed.instantiate()
	if node.has_method("on_route"):
		node.on_route(params)
	tree.root.add_child(node)
	tree.current_scene = node
	if old != null:
		old.queue_free()

	current_id = id
	_current_params = params
	screen_changed.emit(id)

	if transitions_enabled:
		await _fade(0.0)
	_busy = false

	if not _pending.is_empty():
		var p := _pending
		_pending = {}
		go(p.id, p.params, p.history)

func _build_fade() -> void:
	_fade_layer = CanvasLayer.new()
	_fade_layer.layer = 128      # above every screen and overlay
	add_child(_fade_layer)
	_fade_rect = ColorRect.new()
	_fade_rect.color = Color(0, 0, 0, 0)
	_fade_rect.set_anchors_preset(Control.PRESET_FULL_RECT)
	_fade_rect.mouse_filter = Control.MOUSE_FILTER_IGNORE
	_fade_layer.add_child(_fade_rect)

func _fade(to_alpha: float) -> void:
	# Block clicks while the screen is covered or changing.
	_fade_rect.mouse_filter = Control.MOUSE_FILTER_STOP
	var tw := create_tween()
	tw.tween_property(_fade_rect, "color:a", to_alpha, FADE_TIME)
	await tw.finished
	if to_alpha <= 0.0:
		_fade_rect.mouse_filter = Control.MOUSE_FILTER_IGNORE
