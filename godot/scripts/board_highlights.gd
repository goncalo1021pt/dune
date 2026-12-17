extends Control

# Board highlights (#72): briefly shows on the board what just happened.
#
#   shipment        a pulse on the territory (an arrow too for a cross-ship)
#   move, worm ride an arrow from where the forces left to where they went
#   battle          a marker on the territory until the result, then the winner
#   spice blow      a gold pulse; the worm a red one
#   storm           a sweep over the sectors it crossed
#
# The game screen feeds it events (show_event) and log clicks (flash). It
# never holds the game up: highlights queue up with a short stagger and play
# by themselves, and a long backlog (an AI turn) is played all at once. The
# "ui/board_highlights" setting picks normal, fast or off.
#
# It draws over the map view (`map`, its parent) using the map's geometry
# helpers, and ignores the mouse.

const SPICE_GOLD := Color(1.0, 0.8, 0.25)
const WORM_RED := Color(0.85, 0.25, 0.15)
const BATTLE_RED := Color(0.95, 0.3, 0.25)
const STORM_COLOR := Color(1.0, 0.55, 0.3)
const FLASH_COLOR := Color(1, 1, 1)
## A backlog longer than this is played at once instead of one by one.
const MAX_QUEUE := 8

## The map view this draws over.
var map: Control = null

var _queue: Array = []    # highlights waiting for their turn
var _active: Array = []   # highlights on screen: {kind, territory, from, color, label, start, dur, ...}
var _next_start := 0      # ms: when the next queued highlight may start
var _font: Font = null
## How many highlights were queued since the start (tests).
var shown_count := 0

func _ready() -> void:
	mouse_filter = Control.MOUSE_FILTER_IGNORE
	set_anchors_preset(Control.PRESET_FULL_RECT)
	_font = ThemeDB.fallback_font

## Seconds a highlight lasts and the stagger between two, for a speed.
static func timing(speed: String) -> Vector2:
	return Vector2(0.9, 0.12) if speed == "fast" else Vector2(1.8, 0.35)

func speed() -> String:
	return str(Settings.get_value("ui", "board_highlights"))

func is_busy() -> bool:
	return not _queue.is_empty() or not _active.is_empty()

## What is on screen or waiting, for tests: [{kind, territory, ...}].
func pending() -> Array:
	return _active + _queue

## True once everything waiting has started and is mostly played out (open
## battle markers don't count: they stay until their result).
func settled() -> bool:
	for h in _queue:
		if not h.get("open", false):
			return false
	var now := Time.get_ticks_msec()
	for h in _active:
		if not h.get("open", false) and now - int(h.start) < int(float(h.dur) * 750.0):
			return false
	return true

## Drops everything except open battle markers (the player skipped ahead).
func skip() -> void:
	_queue.clear()
	_active = _active.filter(func(h): return h.get("open", false))
	queue_redraw()

func clear() -> void:
	_queue.clear()
	_active.clear()
	queue_redraw()

## Highlights what an engine event did, if it happened on the board.
func show_event(ev: Dictionary) -> void:
	if speed() == "off" or map == null:
		return
	var type := str(ev.get("type", ""))
	var terr := str(ev.get("territory", ""))
	var d: Dictionary = ev.get("details", {})
	var color: Color = map.faction_color_of(str(ev.get("player_faction", "")))
	match type:
		"UNITS_SHIPPED":
			_add({"kind": "arrow" if d.has("from") else "pulse", "territory": terr,
				"from": str(d.get("from", "")), "color": color})
		"UNITS_MOVED":
			_add({"kind": "arrow" if d.has("from") else "pulse", "territory": terr,
				"from": str(d.get("from", "")), "color": color})
		"SPICE_BLOWN":
			_add({"kind": "pulse", "territory": terr, "color": SPICE_GOLD})
		"SPICE_COLLECTED":
			if str(ev.get("phase", "")) == "SPICE_COLLECTION":
				_add({"kind": "pulse", "territory": terr, "color": color})
		"UNITS_KILLED":
			if str(ev.get("message", "")).begins_with("Shai-Hulud"):
				_add({"kind": "pulse", "territory": terr, "color": WORM_RED})
		"STORM_MOVED", "STORM_PLACED":
			if d.has("to"):
				_add({"kind": "storm", "to": int(d.get("to", 0)), "from": int(d.get("from", d.get("to", 0)))})
		"BATTLE_STARTED":
			_add({"kind": "battle", "territory": terr, "color": BATTLE_RED,
				"label": "%s vs %s" % [str(d.get("attacker", "")), str(d.get("defender", ""))], "open": true})
		"BATTLE_RESOLVED":
			_resolve_battle(terr, d, str(ev.get("message", "")))

## Lights up a territory now (a click on its log line), whatever the setting.
func flash(territory_name: String) -> void:
	if map == null or territory_name.is_empty():
		return
	var t := timing("normal")
	_active.append({"kind": "pulse", "territory": territory_name, "color": FLASH_COLOR,
		"start": Time.get_ticks_msec(), "dur": t.x})
	queue_redraw()

func _add(h: Dictionary) -> void:
	if h.get("kind") != "storm" and str(h.get("territory", "")).is_empty():
		return
	_queue.append(h)
	shown_count += 1

# A battle's marker stays until its result, then shows the winner briefly.
func _resolve_battle(terr: String, d: Dictionary, message: String) -> void:
	var winner := str(d.get("winner", ""))
	var label := ("%s wins" % winner) if not winner.is_empty() else message
	for h in _active + _queue:
		if h.get("kind") == "battle" and h.get("open", false) and (terr.is_empty() or h.territory == terr):
			h["open"] = false
			h["label"] = label
			h["color"] = map.faction_color_of(winner) if not winner.is_empty() else BATTLE_RED
			if h.has("start"):
				h["start"] = Time.get_ticks_msec()   # the result gets its own time on screen
			return

func _process(_delta: float) -> void:
	if _queue.is_empty() and _active.is_empty():
		return
	var now := Time.get_ticks_msec()
	var t := timing(speed())
	var dur_ms := int(t.x * 1000.0)
	# Start what's due: one per stagger, or the whole backlog if it's long.
	var burst := _queue.size() > MAX_QUEUE
	while not _queue.is_empty() and (burst or now >= _next_start):
		var h: Dictionary = _queue.pop_front()
		h["start"] = now
		h["dur"] = t.x * (1.6 if h.kind == "storm" else 1.0)
		_active.append(h)
		_next_start = now + int(t.y * 1000.0)
	# An open battle stays; everything else fades out.
	_active = _active.filter(func(h):
		if h.get("open", false):
			return now - int(h.start) < 30000
		return now - int(h.start) < int(float(h.dur) * 1000.0) + (dur_ms if h.kind == "battle" else 0))
	queue_redraw()

func _draw() -> void:
	if map == null:
		return
	var now := Time.get_ticks_msec()
	for h in _active:
		var span := float(h.dur) * (2.0 if h.kind == "battle" else 1.0)
		var t := clampf((now - int(h.start)) / (span * 1000.0), 0.0, 1.0)
		if h.get("open", false):
			t = 0.25   # holds steady until the result
		match str(h.kind):
			"pulse":
				_draw_pulse(str(h.territory), h.color, t)
			"arrow":
				if not str(h.get("from", "")).is_empty():
					_draw_arrow(str(h.from), str(h.territory), h.color, t)
				_draw_pulse(str(h.territory), h.color, t)
			"storm":
				_draw_storm(int(h.from), int(h.to), t)
			"battle":
				_draw_battle(str(h.territory), h.color, str(h.get("label", "")), t, now)

func _draw_pulse(terr: String, color: Color, t: float) -> void:
	var a := 1.0 - t
	for poly in map.territory_view_polygons(terr):
		if poly.size() < 3:
			continue
		if not Geometry2D.triangulate_polygon(poly).is_empty():
			draw_colored_polygon(poly, Color(color, 0.4 * a))
		var outline: PackedVector2Array = poly.duplicate()
		outline.push_back(poly[0])
		# A light halo keeps dark factions (Harkonnen) visible on the sand.
		draw_polyline(outline, Color(1, 1, 1, 0.7 * a), 6.0, true)
		draw_polyline(outline, Color(color, a), 3.0, true)

func _draw_arrow(from_terr: String, to_terr: String, color: Color, t: float) -> void:
	var a: Vector2 = map.territory_center(from_terr)
	var b: Vector2 = map.territory_center(to_terr)
	if a.distance_to(b) < 4.0:
		return
	var grow := clampf(t / 0.35, 0.0, 1.0)   # the arrow draws itself, then fades
	var alpha := 1.0 - clampf((t - 0.35) / 0.65, 0.0, 1.0)
	var tip := a.lerp(b, grow)
	var dir := (tip - a).normalized()
	var side := Vector2(-dir.y, dir.x)
	var head := PackedVector2Array([tip + dir * 3.0, tip - dir * 19.0 + side * 12.0, tip - dir * 19.0 - side * 12.0])
	var halo := Color(1, 1, 1, 0.8 * alpha)
	# A light halo first, so every faction's colour reads on the board.
	draw_line(a, tip, halo, 9.0, true)
	draw_colored_polygon(head, halo)
	draw_circle(a, 8.0, halo)
	var inner := PackedVector2Array([tip, tip - dir * 16.0 + side * 9.0, tip - dir * 16.0 - side * 9.0])
	draw_line(a, tip - dir * 8.0, Color(color, alpha), 5.0, true)
	draw_colored_polygon(inner, Color(color, alpha))
	draw_circle(a, 5.5, Color(color, alpha))

func _draw_storm(from_sector: int, to_sector: int, t: float) -> void:
	var steps := posmod(to_sector - from_sector, 18)
	var alpha := 1.0 - clampf((t - 0.6) / 0.4, 0.0, 1.0)
	var head := float(steps) * clampf(t / 0.6, 0.0, 1.0)
	for k in steps + 1:
		if k > head:
			break
		var age := head - k   # sectors behind the front fade out
		var sector := posmod(from_sector - 1 + k, 18) + 1
		var a := alpha * clampf(1.0 - age / 4.0, 0.15, 1.0)
		draw_colored_polygon(map.storm_wedge(sector), Color(STORM_COLOR, 0.35 * a))

func _draw_battle(terr: String, color: Color, label: String, t: float, now: int) -> void:
	var c: Vector2 = map.territory_center(terr)
	var alpha := 1.0 - clampf((t - 0.5) / 0.5, 0.0, 1.0)
	var beat := 0.5 + 0.5 * sin(now / 180.0)
	var r := 20.0 + 4.0 * beat
	draw_circle(c, r, Color(0, 0, 0, 0.45 * alpha))
	draw_arc(c, r, 0, TAU, 32, Color(color, alpha), 3.0, true)
	# Two crossed blades.
	var s := r * 0.6
	draw_line(c + Vector2(-s, -s), c + Vector2(s, s), Color(1, 1, 1, alpha), 3.0, true)
	draw_line(c + Vector2(s, -s), c + Vector2(-s, s), Color(1, 1, 1, alpha), 3.0, true)
	if label.is_empty() or _font == null:
		return
	var fs := 15
	var size_v := _font.get_string_size(label, HORIZONTAL_ALIGNMENT_LEFT, -1, fs)
	var pos := c + Vector2(-size_v.x * 0.5, r + 20.0)
	draw_rect(Rect2(pos - Vector2(6, size_v.y - 2), size_v + Vector2(12, 6)), Color(0, 0, 0, 0.75 * alpha))
	draw_string(_font, pos, label, HORIZONTAL_ALIGNMENT_LEFT, -1, fs, Color(1, 1, 1, alpha))
