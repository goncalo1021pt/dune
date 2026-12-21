extends Control
class_name DuneMapView

# Map renderer for an Arrakis snapshot. Two layout modes:
#
#   1. Procedural (default): 18 storm sectors × 5 rings (centre = Polar Sink).
#      Each territory claims a (ring, sector-set) intersection drawn as an
#      annular sector polygon. No external assets required.
#
#   2. Skin-driven: if a DuneSkin with a map image is provided via set_skin(),
#      the skin's map.png is drawn as the underlay and per-(territory, sector)
#      anchors from the skin replace the procedural centroids. Any territory
#      the skin doesn't cover falls back to procedural for that one piece.
#
# Units render as faction-coloured chips (or, when the skin ships them, force
# token sprites); spice piles render as gold dots; the active storm sector
# overlays in red regardless of mode.
#
# With a skin that has territory outlines (tools/skin_import.py output) the
# view is also interactive: hovering highlights a territory and names it, and
# clicking emits `territory_clicked`.

signal territory_clicked(territory_name: String)
## A click on one of the sectors offered by set_sector_choices().
signal sector_clicked(sector: int)
## A right-click on the board: "back to the previous question".
signal back_requested
## A right click on a territory (sent before `back_requested`).
signal territory_right_clicked(territory_name: String)

# preload() so the classes are available during const-init (class_name lookup
# is resolved later in the compile pass and breaks the constants below).
const DuneMapData := preload("res://scripts/dune_map_data.gd")
const DuneSkin    := preload("res://scripts/dune_skin.gd")

const SECTOR_COUNT := DuneMapData.SECTOR_COUNT
const RING_COUNT   := DuneMapData.RING_COUNT

# Visual tuning. The renderer is fully procedural — these knobs are the
# only thing you'd touch to redesign the look.
const RING_INNER_RADIUS_FRAC := 0.06   # polar sink radius (× shorter view side)
const RING_OUTER_RADIUS_FRAC := 0.46
const ARC_SUBDIVISIONS       := 6      # tessellation per sector boundary
const TERRITORY_OUTLINE      := Color(0, 0, 0, 0.55)
const TERRITORY_OUTLINE_W    := 1.0
const STORM_COLOR            := Color(0.9, 0.15, 0.15, 0.32)
const SECTOR_GUIDE_COLOR     := Color(0, 0, 0, 0.18)
const TEXT_COLOR             := Color(0.05, 0.05, 0.05, 0.85)
const SPICE_COLOR            := Color(1.0, 0.83, 0.2)
const TOKEN_SCALE            := 1.35   # board mode: force token size vs pack radius

var _snapshot: Dictionary = {}
var _font: Font = null
var _skin: DuneSkin = null

# Cached skin→view transform, recomputed on resize/set_skin.
var _skin_scale: float = 1.0
var _skin_offset: Vector2 = Vector2.ZERO

var _hover_territory: String = ""
var _mouse_pos: Vector2 = Vector2.ZERO

# The pending question's answers on the board (#55): territories to click,
# or sectors of one territory. Highlighted, and only they react to clicks.
var choices: Array = []
var sector_choices: Array = []
var sector_territory := ""
var _hover_sector := -1
# A shipment or move being planned (#154): the places already chosen, outlined
# in gold, and an arrow between them.
var planned_places: Array = []
const PLAN_COLOR := Color("#ffcf5a")


func _ready() -> void:
	_font = ThemeDB.fallback_font
	resized.connect(_on_resized)
	mouse_exited.connect(func():
		_hover_territory = ""
		queue_redraw())

func _gui_input(event: InputEvent) -> void:
	if _skin == null or _skin.territories.is_empty():
		return
	if event is InputEventMouseMotion:
		_mouse_pos = event.position
		var t := _skin.territory_at(_view_to_skin(event.position))
		if t != _hover_territory:
			_hover_territory = t
		_hover_sector = _sector_under(event.position)
		mouse_default_cursor_shape = CURSOR_POINTING_HAND if _hover_is_choice() else CURSOR_ARROW
		queue_redraw()
	elif event is InputEventMouseButton and event.pressed and event.button_index == MOUSE_BUTTON_RIGHT:
		_mouse_pos = event.position
		var rt := _skin.territory_at(_view_to_skin(event.position))
		if not rt.is_empty():
			territory_right_clicked.emit(rt)
		back_requested.emit()
	elif event is InputEventMouseButton and event.pressed and event.button_index == MOUSE_BUTTON_LEFT:
		_mouse_pos = event.position
		if not sector_choices.is_empty():
			var s := _sector_under(event.position)
			if s >= 0:
				sector_clicked.emit(s)
			return
		var t := _skin.territory_at(_view_to_skin(event.position))
		if not t.is_empty():
			territory_clicked.emit(t)

## Offer territories as the answers to the pending question.
func set_choices(territories: Array) -> void:
	choices = territories.duplicate()
	sector_choices = []
	sector_territory = ""
	queue_redraw()

## Offer sectors of one territory as the answers (a sector question).
func set_sector_choices(territory_name: String, sectors: Array) -> void:
	choices = []
	sector_territory = territory_name
	sector_choices = sectors.duplicate()
	queue_redraw()

func clear_choices() -> void:
	choices = []
	sector_choices = []
	sector_territory = ""
	planned_places = []
	_hover_sector = -1
	mouse_default_cursor_shape = CURSOR_ARROW
	queue_redraw()

## Outlines the places of a planned shipment or move: [territory, sector]
## each; with two, an arrow goes from the first to the second.
func set_planned_places(places: Array) -> void:
	planned_places = places.duplicate()
	queue_redraw()

## Which of `sectors` of a territory the mouse is over, -1 for none.
func sector_at_mouse(territory_name: String, sectors: Array) -> int:
	if not can_pick() or sectors.is_empty():
		return -1
	var p := _view_to_skin(_mouse_pos)
	return _skin.sector_at(p, sectors) if _skin.territory_at(p) == territory_name else -1

## Whether answers can be picked on this board (needs a skin's board art;
## the procedural map only shows them in the side list).
func can_pick() -> bool:
	return _board_mode() and not _skin.territories.is_empty()

# The offered sector under a view point, counted only inside the territory
# being asked about (a wedge also crosses its neighbours).
func _sector_under(view_pos: Vector2) -> int:
	if sector_choices.is_empty():
		return -1
	var p := _view_to_skin(view_pos)
	if _skin.territory_at(p) != sector_territory:
		return -1
	return _skin.sector_at(p, sector_choices)

func _hover_is_choice() -> bool:
	return (not sector_choices.is_empty() and _hover_sector >= 0) or choices.has(_hover_territory)

func _on_resized() -> void:
	_recompute_skin_transform()
	queue_redraw()

func set_snapshot(snapshot: Dictionary) -> void:
	_snapshot = snapshot
	queue_redraw()

func set_skin(skin: DuneSkin) -> void:
	_skin = skin
	_recompute_skin_transform()
	queue_redraw()

func _recompute_skin_transform() -> void:
	# Skin coords are in the map image's pixel space (map_size). Fit-to-control
	# with uniform scale + center the result.
	if _skin == null or _skin.map_size == Vector2.ZERO:
		_skin_scale = 1.0
		_skin_offset = Vector2.ZERO
		return
	var sx := size.x / _skin.map_size.x
	var sy := size.y / _skin.map_size.y
	_skin_scale = minf(sx, sy)
	var rendered := _skin.map_size * _skin_scale
	_skin_offset = (size - rendered) * 0.5

func _skin_to_view(p: Vector2) -> Vector2:
	return _skin_offset + p * _skin_scale

func _view_to_skin(p: Vector2) -> Vector2:
	return (p - _skin_offset) / maxf(_skin_scale, 0.0001)

func _board_mode() -> bool:
	return _skin != null and _skin.has_map_image()

func _draw() -> void:
	if _board_mode():
		# The board is worth showing before a game starts, too.
		_draw_skin_background()
		_draw_choices()
		_draw_hover_highlight()
		_draw_planned_places()
		if not _snapshot.is_empty():
			_draw_destroyed_shield_wall()
			_draw_storm_overlay_board()
			_draw_units_and_spice()
			_draw_player_markers()
		_draw_hover_label()
		return

	if _snapshot.is_empty():
		return
	_draw_procedural_background()
	_draw_destroyed_shield_wall()
	_draw_storm_overlay()
	_draw_units_and_spice()
	_draw_player_markers()
	_draw_polar_sink_label()

func _draw_procedural_background() -> void:
	var center := size * 0.5
	var view_min := minf(size.x, size.y)
	var r_outer := view_min * RING_OUTER_RADIUS_FRAC
	var r_inner := view_min * RING_INNER_RADIUS_FRAC
	_draw_territories_procedural(center, r_inner, r_outer)
	_draw_sector_guides(center, r_inner, r_outer)

func _draw_skin_background() -> void:
	# Fill the area around the map with the skin's background colour, then
	# blit the map image at the computed scale/offset.
	draw_rect(Rect2(Vector2.ZERO, size), _skin.background_color)
	var tex := _skin.get_map_texture()
	if tex != null:
		draw_texture_rect(tex, Rect2(_skin_offset, _skin.map_size * _skin_scale), false)

# --- Geometry helpers ---

# Sector index 1..18 → angle range. Sector 1 starts at the top (12 o'clock)
# and the wheel turns clockwise — matching the published board diagrams.
static func _sector_angle(sector: int) -> float:
	return deg_to_rad(-90.0 + (sector - 1) * (360.0 / SECTOR_COUNT))

static func _ring_radii(ring: int, r_inner: float, r_outer: float) -> Vector2:
	# Ring 0 (polar sink) is the disc inside r_inner; rings 1..4 sit between
	# r_inner and r_outer, evenly subdivided.
	if ring <= 0:
		return Vector2(0.0, r_inner)
	var bands := RING_COUNT - 1   # 4 outer bands
	var step := (r_outer - r_inner) / float(bands)
	var lo := r_inner + step * float(ring - 1)
	var hi := lo + step
	return Vector2(lo, hi)

# Build the polygon for a (ring, sectors[]) intersection. The sectors array
# can be either contiguous (e.g. [5,6,7,8]) or wrap (e.g. [18,1]); we sort
# and detect the wrap case so the polygon goes the short way around.
func _territory_polygon(ring: int, sectors_raw: Array, center: Vector2,
		r_inner: float, r_outer: float) -> PackedVector2Array:
	var pts := PackedVector2Array()
	var radii := _ring_radii(ring, r_inner, r_outer)
	var r_lo: float = radii.x
	var r_hi: float = radii.y

	# Polar Sink: full disc.
	if ring == 0:
		var n := SECTOR_COUNT * ARC_SUBDIVISIONS
		for i in range(n + 1):
			var ang := TAU * float(i) / float(n) - PI * 0.5
			pts.push_back(center + Vector2(cos(ang), sin(ang)) * r_hi)
		return pts

	var sectors: Array = sectors_raw.duplicate()
	sectors.sort()
	# Detect the 18↔1 wrap: if max-min > N/2, the contiguous run goes
	# through the wrap point.
	var start_sector: int = sectors[0]
	var end_sector: int = sectors[-1]
	if end_sector - start_sector > SECTOR_COUNT / 2:
		for i in range(1, sectors.size()):
			if int(sectors[i]) - int(sectors[i - 1]) > 1:
				start_sector = int(sectors[i])
				end_sector = int(sectors[i - 1]) + SECTOR_COUNT
				break

	var ang_start := _sector_angle(start_sector)
	var ang_end := _sector_angle(end_sector + 1)

	# Outer arc, start → end
	var subs := (end_sector - start_sector + 1) * ARC_SUBDIVISIONS
	for i in range(subs + 1):
		var t := float(i) / float(subs)
		var ang := lerpf(ang_start, ang_end, t)
		pts.push_back(center + Vector2(cos(ang), sin(ang)) * r_hi)

	# Inner arc, end → start (closes the annular sector)
	for i in range(subs + 1):
		var t := float(i) / float(subs)
		var ang := lerpf(ang_end, ang_start, t)
		pts.push_back(center + Vector2(cos(ang), sin(ang)) * r_lo)

	return pts

# --- Draw passes ---

# --- Board (skin) mode passes ---

func _draw_hover_highlight() -> void:
	if _hover_territory.is_empty():
		return
	# Fill: outer shapes with any holes cut out (Habbanya Ridge Flat's hole is
	# Habbanya Sietch), so a territory never paints over the one inside it.
	var hc := _skin.highlight_color
	for poly in _skin.territory_fill_polygons(_hover_territory):
		var pts := _to_view(poly)
		if pts.size() >= 3 and not Geometry2D.triangulate_polygon(pts).is_empty():
			# Half the pack's alpha: a light wash keeps the board art readable.
			draw_colored_polygon(pts, Color(hc, hc.a * 0.5))
	# Outline every ring (outer shapes and hole edges).
	for poly in _skin.territory_borders(_hover_territory):
		var pts := _to_view(poly)
		if pts.size() < 3:
			continue
		var outline := pts.duplicate()
		outline.push_back(pts[0])
		draw_polyline(outline, Color(1, 1, 1, 0.9), 2.0, true)

# The pending question's answers. The board art is sand-coloured, so a
# warm wash wouldn't show: everything that is NOT an answer is dimmed
# instead, answers get a white outline, and the one under the mouse lights
# up. A sector question dims all but the territory and splits it into its
# offered sectors.
const DIM_COLOR := Color(0.04, 0.03, 0.02, 0.5)

func _draw_choices() -> void:
	if choices.is_empty() and sector_choices.is_empty():
		return
	var keep: Array = choices + planned_places.map(func(p): return p[0]) if sector_choices.is_empty() else [sector_territory]
	for t in _skin.territories:
		if not keep.has(t):
			_fill_territory(str(t), DIM_COLOR)
	for t in choices:
		var hot: bool = t == _hover_territory
		if hot:
			_fill_territory(str(t), Color(1, 1, 1, 0.22))
		_outline_territory(str(t), Color(0, 0, 0, 0.6), 5.0)
		_outline_territory(str(t), Color(1, 1, 1, 0.95 if hot else 0.75), 3.0 if hot else 2.0)
	if sector_choices.is_empty():
		return
	var fills: Array = _skin.territory_fill_polygons(sector_territory)
	for s in sector_choices:
		var hot := int(s) == _hover_sector
		var wedge := _sector_wedge(int(s))
		for poly in fills:
			for part in Geometry2D.intersect_polygons(poly, wedge):
				var pts := _to_view(part)
				if pts.size() < 3 or Geometry2D.triangulate_polygon(pts).is_empty():
					continue
				if hot:
					draw_colored_polygon(pts, Color(1, 1, 1, 0.28))
				var outline := pts.duplicate()
				outline.push_back(pts[0])
				draw_polyline(outline, Color(1, 1, 1, 0.95 if hot else 0.6), 2.5 if hot else 1.5, true)
		# Sector number at the rim.
		var mid := _skin.sector_center_angle(int(s))
		var at := _skin_to_view(_skin.board_center + Vector2(cos(mid), sin(mid)) * _skin.board_radius * 0.93)
		_draw_outlined_text(at, str(s), 18 if hot else 15, Color.WHITE, Color.BLACK)

func _draw_planned_places() -> void:
	for place in planned_places:
		_outline_territory(str(place[0]), Color(0, 0, 0, 0.7), 7.0)
		_outline_territory(str(place[0]), PLAN_COLOR, 4.0)
	if planned_places.size() < 2:
		return
	var ends := planned_places.map(func(p): return _anchor_for(p[0], _sectors_of(p[0]), p[1]))
	var a: Vector2 = ends[0]
	var b: Vector2 = ends[1]
	var dir := (b - a).normalized()
	a += dir * 18.0
	b -= dir * 18.0
	var side := Vector2(-dir.y, dir.x) * 8.0
	for pass_i in 2:
		var color := Color(0, 0, 0, 0.7) if pass_i == 0 else PLAN_COLOR
		var w := 7.0 if pass_i == 0 else 4.0
		draw_line(a, b, color, w, true)
		draw_polyline(PackedVector2Array([b - dir * 16.0 + side, b, b - dir * 16.0 - side]), color, w, true)

# A sector's wedge from the board centre, in skin space.
func _sector_wedge(s: int) -> PackedVector2Array:
	var mid := _skin.sector_center_angle(s)
	var half := deg_to_rad(absf(_skin.sector_step_deg)) * 0.5
	var pts := PackedVector2Array([_skin.board_center])
	for i in 13:
		var a := lerpf(mid - half, mid + half, i / 12.0)
		pts.push_back(_skin.board_center + Vector2(cos(a), sin(a)) * _skin.board_radius * 1.02)
	return pts

func _fill_territory(terr_name: String, color: Color) -> void:
	for poly in _skin.territory_fill_polygons(terr_name):
		var pts := _to_view(poly)
		if pts.size() >= 3 and not Geometry2D.triangulate_polygon(pts).is_empty():
			draw_colored_polygon(pts, color)

func _outline_territory(terr_name: String, color: Color, width: float) -> void:
	for poly in _skin.territory_borders(terr_name):
		var pts := _to_view(poly)
		if pts.size() < 3:
			continue
		var outline := pts.duplicate()
		outline.push_back(pts[0])
		draw_polyline(outline, color, width, true)

func _to_view(poly: PackedVector2Array) -> PackedVector2Array:
	var pts := PackedVector2Array()
	for p in poly:
		pts.push_back(_skin_to_view(p))
	return pts

func _draw_hover_label() -> void:
	if _hover_territory.is_empty() or _font == null:
		return
	var fs := 15
	var text := _hover_territory
	if _hover_sector >= 0:
		text = "%s · sector %d" % [sector_territory, _hover_sector]
	var tsize := _font.get_string_size(text, HORIZONTAL_ALIGNMENT_LEFT, -1, fs)
	var pos := _mouse_pos + Vector2(14, -10)
	pos.x = minf(pos.x, size.x - tsize.x - 12)
	var rect := Rect2(pos - Vector2(6, tsize.y - 2), tsize + Vector2(12, 6))
	draw_rect(rect, Color(0, 0, 0, 0.75))
	draw_string(_font, pos, text, HORIZONTAL_ALIGNMENT_LEFT, -1, fs, Color.WHITE)

## Sector of the Storm Start marker on the board (sector 1).
const STORM_START_SECTOR := 1

## Family Atomics: the Shield Wall is scorched and labelled for the rest of the game.
func shield_wall_destroyed() -> bool:
	return bool(_snapshot.get("map", {}).get("shield_wall_destroyed", false))

func _draw_destroyed_shield_wall() -> void:
	if not shield_wall_destroyed():
		return
	for poly in territory_view_polygons("Shield Wall"):
		if poly.size() >= 3 and not Geometry2D.triangulate_polygon(poly).is_empty():
			draw_colored_polygon(poly, Color(0.1, 0.05, 0.03, 0.6))
	_draw_outlined_text(territory_center("Shield Wall"), "DESTROYED", 13, Color(1.0, 0.55, 0.35), Color.BLACK)

## Where to draw the storm, and whether it has been placed yet. The engine
## reports sector 0 until it places the storm on turn 1 (#82); until then
## the storm waits on the Storm Start sector, drawn fainter.
func storm_position() -> Dictionary:
	var sector := int(_snapshot.get("storm", {}).get("sector", 0))
	if sector < 1 or sector > SECTOR_COUNT:
		return {"sector": STORM_START_SECTOR, "placed": false}
	return {"sector": sector, "placed": true}

# Storm as a translucent wedge over the board's real sector. Needs the
# board calibration the importer writes; without it, no overlay.
func _draw_storm_overlay_board() -> void:
	if not _skin.has_board or _snapshot.is_empty():
		return
	var pos := storm_position()
	var sector: int = pos.sector
	var color: Color = _skin.storm_color if pos.placed else Color(_skin.storm_color, _skin.storm_color.a * 0.5)
	var mid := _skin.sector_center_angle(sector)
	var half := deg_to_rad(absf(_skin.sector_step_deg)) * 0.5
	var c := _skin_to_view(_skin.board_center)
	var r := _skin.board_radius * _skin_scale
	var pts := PackedVector2Array([c])
	var subs := 12
	for i in range(subs + 1):
		var ang := lerpf(mid - half, mid + half, float(i) / subs)
		pts.push_back(c + Vector2(cos(ang), sin(ang)) * r)
	draw_colored_polygon(pts, color)
	var outline := pts.duplicate()
	outline.push_back(c)
	draw_polyline(outline, Color(color, 0.9 if pos.placed else 0.45), 1.5, true)

# Storm overlay: procedural mode.
func _draw_storm_overlay() -> void:
	if _snapshot.is_empty():
		return
	var pos := storm_position()
	var sector: int = pos.sector
	var center := size * 0.5
	var view_min := minf(size.x, size.y)
	var r_outer := view_min * RING_OUTER_RADIUS_FRAC
	var ang_start := _sector_angle(sector)
	var ang_end := _sector_angle(sector + 1)
	var pts := PackedVector2Array()
	var subs := ARC_SUBDIVISIONS * 2
	for i in range(subs + 1):
		var t := float(i) / float(subs)
		var ang := lerpf(ang_start, ang_end, t)
		pts.push_back(center + Vector2(cos(ang), sin(ang)) * r_outer)
	pts.push_back(center)
	draw_colored_polygon(pts, STORM_COLOR if pos.placed else Color(STORM_COLOR, STORM_COLOR.a * 0.5))

func _draw_territories_procedural(center: Vector2, r_inner: float, r_outer: float) -> void:
	var territories: Array = _snapshot.get("map", {}).get("territories", [])
	for t in territories:
		var name: String = t.get("name", "")
		var terrain: String = t.get("terrain", "desert")
		var sectors: Array = t.get("sectors", [])
		var ring := DuneMapData.ring_for(name)
		var poly := _territory_polygon(ring, sectors, center, r_inner, r_outer)
		if poly.is_empty():
			continue
		draw_colored_polygon(poly, DuneMapData.terrain_color(terrain))
		var outline := poly.duplicate()
		outline.push_back(outline[0])
		draw_polyline(outline, TERRITORY_OUTLINE, TERRITORY_OUTLINE_W, true)

func _draw_sector_guides(center: Vector2, r_inner: float, r_outer: float) -> void:
	for s in range(1, SECTOR_COUNT + 1):
		var ang := _sector_angle(s)
		var p_in := center + Vector2(cos(ang), sin(ang)) * r_inner
		var p_out := center + Vector2(cos(ang), sin(ang)) * r_outer
		draw_line(p_in, p_out, SECTOR_GUIDE_COLOR, 1.0, true)

# Anchor for a unit stack at (territory, sector). Prefers the skin's anchor
# transformed into view space; falls back to the procedural centroid.
func _anchor_for(territory_name: String, sectors: Array, sector_hint: int = -1) -> Vector2:
	if _skin != null:
		var s := sector_hint
		if s < 0 and not sectors.is_empty():
			s = int(sectors[0])
		var p = _skin.force_anchor(territory_name, s)
		if p != null:
			return _skin_to_view(p)
	# Procedural fallback.
	var center := size * 0.5
	var view_min := minf(size.x, size.y)
	var r_outer := view_min * RING_OUTER_RADIUS_FRAC
	var r_inner := view_min * RING_INNER_RADIUS_FRAC
	var ring := DuneMapData.ring_for(territory_name)
	return _centroid(ring, sectors, center, r_inner, r_outer)

func _spice_anchor_for(territory_name: String, sectors: Array, sector_hint: int = -1) -> Vector2:
	if _skin != null:
		var s := sector_hint
		if s < 0 and not sectors.is_empty():
			s = int(sectors[0])
		var p = _skin.spice_anchor(territory_name, s)
		if p != null:
			return _skin_to_view(p)
	return _anchor_for(territory_name, sectors, sector_hint)

func _draw_units_and_spice() -> void:
	if _board_mode():
		_draw_units_and_spice_board()
		return
	var territories: Array = _snapshot.get("map", {}).get("territories", [])
	for t in territories:
		var name: String = t.get("name", "")
		var sectors: Array = t.get("sectors", [])
		if sectors.is_empty():
			continue

		var unit_offset := 0
		for u in t.get("units", []):
			var n := int(u.get("normal", 0))
			var e := int(u.get("elite", 0))
			if n + e == 0:
				continue
			var f := int(u.get("faction_index", -1))
			var fac_name := _faction_name_for_index(f)
			var sector := int(u.get("sector", -1))
			var anchor := _anchor_for(name, sectors, sector)
			var pos := anchor + Vector2(0, unit_offset * 14 - 6)
			_draw_unit_chip(pos, f, fac_name, n, e, bool(u.get("advisor", false)))
			unit_offset += 1

		for sp in t.get("spice", []):
			var amt := int(sp.get("amount", 0))
			if amt <= 0:
				continue
			var sector := int(sp.get("sector", -1))
			var spice_pos := _spice_anchor_for(name, sectors, sector) + Vector2(0, unit_offset * 14)
			draw_circle(spice_pos, 7.0, SPICE_COLOR)
			_draw_centred_text(spice_pos, str(amt), 9, Color.BLACK)
			unit_offset += 1

func _draw_unit_chip(pos: Vector2, _faction_idx: int, faction_name: String,
		normal: int, elite: int, advisor: bool) -> void:
	# Skin sprite first, color chip otherwise.
	var tex: Texture2D = null
	if _skin != null and not faction_name.is_empty():
		tex = _skin.faction_force_texture(faction_name, elite > 0)
	var bg := DuneMapData.faction_color(DuneMapData.faction_id(faction_name))
	var fg := DuneMapData.faction_text_color(DuneMapData.faction_id(faction_name))
	if _skin != null and not faction_name.is_empty():
		bg = _skin.faction_color(faction_name, bg)
		fg = _skin.faction_text_color(faction_name, fg)
	var label := "%d" % normal if elite == 0 else "%d+%d" % [normal, elite]
	if advisor:
		label = "•" + label
	if tex != null:
		# Roughly chip-sized sprite, centered on pos.
		var s := 18.0
		draw_texture_rect(tex, Rect2(pos - Vector2(s, s) * 0.5, Vector2(s, s)), false)
		_draw_centred_text(pos + Vector2(0, s * 0.6), label, 9, fg)
	else:
		draw_circle(pos, 8.5, bg)
		_draw_centred_text(pos, label, 9, fg)

func _draw_polar_sink_label() -> void:
	_draw_centred_text(size * 0.5, "Polar\nSink", 8, TEXT_COLOR)

# Faction index → name lookup. Uses the snapshot's player list so we don't
# have to hardcode the index→name mapping anywhere.
func _faction_name_for_index(idx: int) -> String:
	if idx < 0:
		return ""
	var players: Array = _snapshot.get("players", [])
	for p in players:
		if int(p.get("faction_index", -1)) == idx:
			return str(p.get("faction_name", ""))
	return ""

# --- Geometry: territory centroid (rough — midpoint of the arc midline) ---

func _centroid(ring: int, sectors: Array, center: Vector2,
		r_inner: float, r_outer: float) -> Vector2:
	if ring == 0:
		return center
	var radii := _ring_radii(ring, r_inner, r_outer)
	var r_mid: float = (radii.x + radii.y) * 0.5
	# Average the sector midpoints, with wrap correction (sum unit vectors).
	var v := Vector2.ZERO
	for s_any in sectors:
		var s := int(s_any)
		var ang := _sector_angle(s) + deg_to_rad(360.0 / SECTOR_COUNT) * 0.5
		v += Vector2(cos(ang), sin(ang))
	if v == Vector2.ZERO:
		return center
	v = v.normalized() * r_mid
	return center + v

func _draw_centred_text(pos: Vector2, text: String, font_size: int, color: Color) -> void:
	if _font == null:
		return
	var size_v := _font.get_multiline_string_size(text, HORIZONTAL_ALIGNMENT_CENTER, -1, font_size)
	var ascent := _font.get_ascent(font_size)
	var origin := pos - size_v * 0.5 + Vector2(0, ascent)
	draw_multiline_string(_font, origin, text, HORIZONTAL_ALIGNMENT_CENTER, -1, font_size, -1, color)

# --- Board-mode tokens ---

# Stacks that share a (territory, sector) are laid out in a row centred on the
# skin's anchor; spice sits on its own anchor (or under the row).
func _draw_units_and_spice_board() -> void:
	# Pack radii are tuned for treachery.online's layout; a bit larger reads
	# better over the full-size board art.
	var r := maxf(_skin.token_radius * _skin_scale * TOKEN_SCALE, 10.0)
	var territories: Array = _snapshot.get("map", {}).get("territories", [])
	for t in territories:
		var name: String = t.get("name", "")
		var sectors: Array = t.get("sectors", [])
		if sectors.is_empty():
			continue
		var groups := {}   # sector -> Array of unit dicts
		for u in t.get("units", []):
			if int(u.get("normal", 0)) + int(u.get("elite", 0)) == 0:
				continue
			var sec := int(u.get("sector", -1))
			if not groups.has(sec):
				groups[sec] = []
			groups[sec].append(u)
		for sec in groups:
			var stacks: Array = groups[sec]
			var anchor := _anchor_for(name, sectors, sec)
			var step := r * 2.1
			var x0 := anchor.x - step * (stacks.size() - 1) * 0.5
			for i in stacks.size():
				var u: Dictionary = stacks[i]
				_draw_force_token(Vector2(x0 + step * i, anchor.y), r, u)

		for sp in t.get("spice", []):
			var amt := int(sp.get("amount", 0))
			if amt <= 0:
				continue
			var sec := int(sp.get("sector", -1))
			var pos: Vector2
			var p = _skin.spice_anchor(name, sec)
			if p != null:
				pos = _skin_to_view(p)
			else:
				pos = _anchor_for(name, sectors, sec) + Vector2(0, r * 2.2)
			var sr := maxf(_skin.spice_radius * _skin_scale, 8.0)
			draw_circle(pos, sr, _skin.spice_color)
			draw_arc(pos, sr, 0, TAU, 24, Color(0, 0, 0, 0.8), 1.5, true)
			_draw_outlined_text(pos, str(amt), int(sr * 1.1), Color.BLACK, Color(1, 1, 1, 0.6))

func _draw_force_token(pos: Vector2, r: float, u: Dictionary) -> void:
	var f := int(u.get("faction_index", -1))
	var fac_name := _faction_name_for_index(f)
	var normal := int(u.get("normal", 0))
	var elite := int(u.get("elite", 0))
	var bg := _skin.faction_color(fac_name, DuneMapData.faction_color(DuneMapData.faction_id(fac_name)))
	# Bene Gesserit advisors are peaceful (they don't fight, collect or hold
	# territory): drawn with the skin's advisor token (the faction's special
	# force art); art without one shows them ghosted with a dashed ring.
	var advisor := bool(u.get("advisor", false))
	var tex := _skin.faction_force_texture(fac_name, (elite > 0 and normal == 0) or advisor)
	var ghost := advisor and (tex == null or tex == _skin.faction_force_texture(fac_name, false))
	var planned := bool(u.get("planned", false))   # not there yet (#154)
	var fade := Color(1, 1, 1, 0.45) if ghost else Color.WHITE
	draw_circle(pos + Vector2(1.5, 2), r, Color(0, 0, 0, 0.2 if ghost else 0.45))       # shadow
	draw_circle(pos, r, bg * fade)
	if tex != null:
		var s := r * 1.7
		draw_texture_rect(tex, Rect2(pos - Vector2(s, s) * 0.5, Vector2(s, s)), false, fade)
	if ghost:
		for k in 12:
			var a0 := TAU * k / 12.0
			draw_arc(pos, r + 1.0, a0, a0 + TAU / 24.0, 4, Color(0.75, 0.88, 1.0), 2.0, true)
	else:
		draw_arc(pos, r, 0, TAU, 32, Color(1, 1, 1, 0.85), 1.5, true)
	var label := str(normal) if elite == 0 else ("%d+%d★" % [normal, elite] if normal > 0 else "%d★" % elite)
	if advisor:
		label += " adv"
	if planned:
		label = "+" + label
		draw_arc(pos, r + 3.0, 0, TAU, 32, PLAN_COLOR, 3.0, true)
	_draw_outlined_text(pos + Vector2(0, r * 0.95), label, int(r * 0.95), Color.WHITE, Color.BLACK)

func _draw_outlined_text(pos: Vector2, text: String, font_size: int, color: Color, outline: Color) -> void:
	if _font == null:
		return
	font_size = maxi(font_size, 9)
	var w := _font.get_string_size(text, HORIZONTAL_ALIGNMENT_LEFT, -1, font_size).x
	var origin := pos + Vector2(-w * 0.5, _font.get_ascent(font_size) * 0.5 - 1)
	draw_string_outline(_font, origin, text, HORIZONTAL_ALIGNMENT_LEFT, -1, font_size, 4, outline)
	draw_string(_font, origin, text, HORIZONTAL_ALIGNMENT_LEFT, -1, font_size, color)

# --- Geometry for overlays (board highlights, #72) ---

## A territory's shape(s) in view space: the skin's outlines on the board,
## the procedural ring piece otherwise. Empty if the territory is unknown.
func territory_view_polygons(territory_name: String) -> Array:
	var out := []
	if _board_mode() and not _skin.territories.is_empty():
		for poly in _skin.territory_fill_polygons(territory_name):
			out.append(_to_view(poly))
		return out
	var sectors := _sectors_of(territory_name)
	var ring := DuneMapData.ring_for(territory_name)
	if sectors.is_empty() and ring != 0:
		return out
	var view_min := minf(size.x, size.y)
	var poly := _territory_polygon(ring, sectors, size * 0.5,
		view_min * RING_INNER_RADIUS_FRAC, view_min * RING_OUTER_RADIUS_FRAC)
	if not poly.is_empty():
		out.append(poly)
	return out

## Where to point at a territory: its force anchor on the board, else the
## middle of its shape.
func territory_center(territory_name: String) -> Vector2:
	var sectors := _sectors_of(territory_name)
	if _skin != null:
		var p = _skin.force_anchor(territory_name, int(sectors[0]) if not sectors.is_empty() else -1)
		if p != null:
			return _skin_to_view(p)
	if _board_mode():
		var best := PackedVector2Array()
		for poly in territory_view_polygons(territory_name):
			if poly.size() > best.size():
				best = poly
		if not best.is_empty():
			var sum := Vector2.ZERO
			for q in best:
				sum += q
			return sum / best.size()
	return _anchor_for(territory_name, sectors)

# --- Player markers (turn order) ---

## Each faction's marker at the edge of the board, in turn order:
## [{faction, place (1 = first; 0 before the first storm), at, radius}].
## The storm reaches the markers in this order.
func player_markers() -> Array:
	var out := []
	var players: Array = _snapshot.get("players", [])
	var placed: bool = storm_position().placed
	var place := 0
	for i in _snapshot.get("game", {}).get("turn_order", []):
		place += 1
		if int(i) >= players.size() or int(players[int(i)].get("token_sector", 0)) < 1:
			continue
		var p: Dictionary = players[int(i)]
		var spot := _marker_spot(int(p.token_sector))
		out.append({"faction": str(p.get("faction_name", "")), "place": place if placed else 0, "at": spot[0], "radius": spot[1]})
	return out

# The centre and radius of a marker just outside the board, beside a sector.
func _marker_spot(sector: int) -> Array:
	if _board_mode() and _skin.has_board:
		var mid := _skin.sector_center_angle(sector)
		var r := _skin.board_radius * _skin_scale
		return [_skin_to_view(_skin.board_center) + Vector2(cos(mid), sin(mid)) * r * 1.085, r * 0.062]
	var m := minf(size.x, size.y)
	var a := (_sector_angle(sector) + _sector_angle(sector + 1)) * 0.5
	return [size * 0.5 + Vector2(cos(a), sin(a)) * m * 0.478, m * 0.02]

func _draw_player_markers() -> void:
	for m in player_markers():
		var at: Vector2 = m.at
		var r: float = m.radius
		var first: bool = m.place == 1
		draw_circle(at + Vector2(1.5, 2.5), r, Color(0, 0, 0, 0.5))
		draw_circle(at, r, faction_color_of(m.faction))
		var tex: Texture2D = _skin.faction_icon_texture(m.faction) if _skin != null else null
		if tex != null:
			draw_texture_rect(tex, Rect2(at - Vector2(r, r), Vector2(r, r) * 2.0), false)
		else:
			_draw_centred_text(at, str(m.faction).left(1), int(r * 1.2), DuneMapData.faction_text_color(DuneMapData.faction_id(m.faction)))
		draw_arc(at, r, 0, TAU, 40, PLAN_COLOR if first else Color(1, 1, 1, 0.85), 3.5 if first else 1.5, true)
		if m.place > 0:
			# Its place in the turn order, on the side away from the board.
			var out := (at - (_skin_to_view(_skin.board_center) if _board_mode() and _skin.has_board else size * 0.5)).normalized()
			var badge := at + out * r * 0.85
			draw_circle(badge, r * 0.52, PLAN_COLOR if first else Color(0.05, 0.05, 0.07))
			_draw_centred_text(badge, str(m.place), int(r * 0.8), Color.BLACK if first else Color.WHITE)

func _get_tooltip(at: Vector2) -> String:
	const PLACES := ["", "first", "second", "third", "fourth", "fifth", "last"]
	for m in player_markers():
		if at.distance_to(m.at) <= float(m.radius) * 1.3:
			if m.place == 0:
				return "%s: the first storm decides the turn order" % m.faction
			return "%s: %s this turn. The storm reaches the markers in turn order." % [m.faction, PLACES[m.place]]
	return ""

## The storm's wedge over `sector`, in view space (both map modes).
func storm_wedge(sector: int) -> PackedVector2Array:
	var pts := PackedVector2Array()
	var c: Vector2
	var r: float
	var mid: float
	var half: float
	if _board_mode() and _skin.has_board:
		c = _skin_to_view(_skin.board_center)
		r = _skin.board_radius * _skin_scale
		mid = _skin.sector_center_angle(sector)
		half = deg_to_rad(absf(_skin.sector_step_deg)) * 0.5
	else:
		c = size * 0.5
		r = minf(size.x, size.y) * RING_OUTER_RADIUS_FRAC
		var a0 := _sector_angle(sector)
		var a1 := _sector_angle(sector + 1)
		mid = (a0 + a1) * 0.5
		half = absf(a1 - a0) * 0.5
	pts.push_back(c)
	for i in 13:
		var a := lerpf(mid - half, mid + half, i / 12.0)
		pts.push_back(c + Vector2(cos(a), sin(a)) * r)
	return pts

## A faction's colour (the skin's, if it has one).
func faction_color_of(faction_name: String) -> Color:
	var c := DuneMapData.faction_color(DuneMapData.faction_id(faction_name))
	return _skin.faction_color(faction_name, c) if _skin != null else c

func _sectors_of(territory_name: String) -> Array:
	for t in _snapshot.get("map", {}).get("territories", []):
		if str(t.get("name", "")) == territory_name:
			return t.get("sectors", [])
	return []

