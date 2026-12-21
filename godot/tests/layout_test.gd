extends SceneTree

# Layout test: every screen must fit any window the game allows.
#   godot --headless --path godot -s res://tests/layout_test.gd
#
# The project stretches a 1920x1080 base with "canvas_items + expand" and a
# 1024x600 minimum window (Settings.MIN_WINDOW_SIZE), so a screen only ever
# sees viewports at least 1920x1080, with extra width or height. Each screen
# below is rendered in a SubViewport at the extreme shapes and checked for
# controls leaving the screen. Add new screens to SCREENS.

const SCREENS := {
	"main_menu": "res://scenes/menus/main_menu.tscn",
	"settings": "res://scenes/menus/settings_screen.tscn",
	"game_setup": "res://scenes/game/game_setup.tscn",
	"game": "res://scenes/game/game.tscn",
	"game_battle": "res://scenes/game/game.tscn",   # with the battle screen open
	"game_traitor": "res://scenes/game/game.tscn",  # with the traitor choice open
	"game_ship": "res://scenes/game/game.tscn",     # planning a shipment
	"game_setup_table": "res://scenes/game/game.tscn",   # the factions at the start
	"game_react": "res://scenes/game/game.tscn",    # a chance to react, hot-seat
	"game_bidding": "res://scenes/game/game.tscn",  # with the bidding screen open
	"results": "res://scenes/game/results.tscn",
	"how_to_play": "res://scenes/menus/how_to_play.tscn",
	"inspector_card": "res://scenes/overlays/inspector.tscn",   # the longest card text, large
	"inspector_leader": "res://scenes/overlays/inspector.tscn",
	"inspector_faction": "res://scenes/overlays/inspector.tscn",   # the longest sheet, mid-game
	"credits": "res://scenes/menus/credits.tscn",
}

# Params handed to on_route() like the Router would (worst-case content).
const PARAMS := {
	"game": {"preview": true, "paced": true},   # lay out the screen without an engine session
	"game_battle": {"preview": true, "preview_battle": true},
	"game_traitor": {"preview": true, "preview_traitor": true},
	"game_ship": {"preview": true, "preview_ship": true},
	"game_setup_table": {"preview": true, "preview_setup": true},
	"game_react": {"preview": true, "preview_react": true},
	"game_bidding": {"preview": true, "preview_bidding": true},
	"inspector_card": {"open": {"kind": "card", "name": "Karama", "note": "You foresee this card (Atreides prescience)."}},
	# The preview with the mouse in the far corner of the smallest screen.
	"inspector_leader": {"open": {"kind": "leader", "name": "Captain Iakin Nefud", "note": "Dead: in the Tleilaxu Tanks\nHas fought this turn"},
		"preview": {"kind": "card", "name": "Karama", "note": "A note"}, "at": Vector2(1530, 860)},
	"inspector_faction": {"open": {"kind": "faction", "name": "Fremen"}, "info": {
		"rules": {"advanced_combat": true, "fremen_fedaykin": true, "fremen_storm_deck": true, "fremen_storm_losses": true,
			"fremen_extra_worms": true, "fremen_move_into_storm": true, "advanced_karama": true},
		"state": {"spice": "?", "hand": "?", "ally": "Spacing Guild", "reserve": "7 forces (1 Fedaykin)", "tanks": "3 forces", "captives": 0,
			"board": ["Sietch Tabr: 4 forces (2 Fedaykin)", "False Wall South: 3 forces", "Habbanya Ridge Flat: 3 forces"],
			"leaders": [{"name": "Stilgar", "power": 7, "dead": false, "note": ""}, {"name": "Chani", "power": 6, "dead": true, "note": ""},
				{"name": "Otheym", "power": 5, "dead": false, "note": ""}, {"name": "Shadout Mapes", "power": 3, "dead": false, "note": ""},
				{"name": "Jamis", "power": 2, "dead": false, "note": ""}],
			"leaders_note": "1 captured by the Harkonnen (only they and the Fremen know which)"}}},
	"results": {
		"winner": "Bene Gesserit",
		"message": "Bene Gesserit reveals prediction (Spacing Guild on turn 7) and wins alone!",
		"turns": 7, "players": 6, "seed": 999999, "mode": "play",
		"spice": [
			{"faction": "Atreides", "spice": 30}, {"faction": "Harkonnen", "spice": 120},
			{"faction": "Fremen", "spice": 3}, {"faction": "Emperor", "spice": 10},
			{"faction": "Spacing Guild", "spice": 15}, {"faction": "Bene Gesserit", "spice": 5},
		],
	},
}

# Window shape -> viewport size after the 1920x1080 "expand" stretch.
const SIZES := {
	"16:9 (1920x1080)": Vector2i(1920, 1080),
	"min window 1024x600": Vector2i(1920, 1125),
	"4:3": Vector2i(1920, 1440),
	"tall 1024x1400": Vector2i(1920, 2625),
	"21:9 ultrawide": Vector2i(2560, 1080),
	"32:9 super-ultrawide": Vector2i(3840, 1080),
	# At the maximum UI scale (Settings.UI_SCALE_MAX = 1.25) the UI is zoomed,
	# so a screen lays out in the window's viewport divided by 1.25.
	"16:9 @ UI scale 125%": Vector2i(1536, 864),
	"min window @ UI scale 125%": Vector2i(1536, 900),
	"21:9 @ UI scale 125%": Vector2i(2048, 864),
	"tall @ UI scale 125%": Vector2i(1536, 2100),
}

var _failures := 0
var _checks := 0

func _initialize() -> void:
	_run()

func _run() -> void:
	await process_frame   # autoloads join the tree after _initialize
	_check(await _test() == true, "layout tests ran to completion")
	print("layout_test: %d checks, %d failed" % [_checks, _failures])
	print("PASS" if _failures == 0 else "FAIL")
	quit(0 if _failures == 0 else 1)

func _test() -> Variant:
	for id in SCREENS:
		for label in SIZES:
			var vp := SubViewport.new()
			vp.size = SIZES[label]
			vp.disable_3d = true
			root.add_child(vp)
			var screen: Control = load(SCREENS[id]).instantiate()
			if screen.has_method("on_route"):
				screen.on_route(PARAMS.get(id, {}))
			vp.add_child(screen)
			for i in 3:
				await process_frame   # let containers lay out
			_check_fits(screen, Vector2(SIZES[label]), "%s @ %s" % [id, label])
			if screen.has_method("board_layout"):
				_check_board(screen, Vector2(SIZES[label]), "%s @ %s" % [id, label])
			vp.queue_free()
			await process_frame
	return true

## Every visible Control inside `screen` lies within the viewport.
func _check_fits(screen: Control, view: Vector2, where: String) -> void:
	var bounds := Rect2(Vector2.ZERO, view).grow(0.5)
	var offenders: Array[String] = []
	for c in _controls(screen):
		if not c.is_visible_in_tree() or c.size == Vector2.ZERO:
			continue
		# Content inside a ScrollContainer may extend past it (it's clipped and
		# scrolls); the ScrollContainer itself is checked like anything else.
		if _inside_scroll(c, screen):
			continue
		if not bounds.encloses(c.get_global_rect()):
			offenders.append("%s %s" % [screen.get_path_to(c), c.get_global_rect()])
	_check(offenders.is_empty(), "%s: everything on screen %s" % [where, offenders])

## Board artwork is on screen, clear of the menu column, and not tiny.
func _check_board(screen: Control, view: Vector2, where: String) -> void:
	var b: Dictionary = screen.board_layout()
	var c: Vector2 = b.center
	var art: float = b.art_radius
	var art_box := Rect2(c - Vector2(art, art), Vector2(art, art) * 2.0)
	_check(Rect2(Vector2.ZERO, view).grow(0.5).encloses(art_box),
		"%s: board artwork fully on screen %s" % [where, art_box])
	var col: Control = screen.get_node_or_null("Column")
	if col != null:
		_check(art_box.position.x >= col.get_global_rect().end.x,
			"%s: board clear of the menu column" % where)
	var footer: Control = screen.get_node_or_null("Footer")
	if footer != null and col != null:
		_check(not footer.get_global_rect().intersects(col.get_global_rect()),
			"%s: footer clear of the menu column" % where)
	_check(art >= 380.0, "%s: board is a sensible size (art radius %.0f)" % [where, art])

func _inside_scroll(c: Node, screen: Node) -> bool:
	var p := c.get_parent()
	while p != null and p != screen:
		if p is ScrollContainer:
			return true
		p = p.get_parent()
	return false

func _controls(n: Node) -> Array[Control]:
	var out: Array[Control] = []
	for child in n.get_children():
		if child is Control:
			out.append(child)
		out.append_array(_controls(child))
	return out

func _check(cond: bool, what: String) -> void:
	_checks += 1
	if not cond:
		_failures += 1
		printerr("  FAIL: ", what)
