extends RefCounted

# Shared board drawing for decorative screens (intro, main menu): the
# player's chosen skin board when one with calibration is installed, else a
# procedural wheel drawn from our own shapes. Static helpers; call them from
# a CanvasItem's _draw().
#
#   const BoardArt := preload("res://scripts/ui/board_art.gd")
#   var skin = BoardArt.load_board_skin()
#   BoardArt.draw_board(self, center, radius, alpha, skin)
#   BoardArt.draw_storm(self, center, radius, front_angle, alpha, skin != null)

const SECTORS := 18
const SAND := Color(0.851, 0.655, 0.357)
const SAND_DIM := Color(0.851, 0.655, 0.357, 0.28)
const STORM := Color(0.93, 0.47, 0.3)
const RUST := Color(0.45, 0.18, 0.08)    # dust over bright board art
# Centre of sector 1 ("Storm Start") on the official board, screen degrees.
const STORM_START_DEG := 110.0

## The skin the player last picked (Settings ui/skin) if it has a board image
## and calibration; otherwise the first installed one that does; else null.
## "<none>" (procedural map chosen) always gives null.
static func load_board_skin():
	var DuneSkin = load("res://scripts/dune_skin.gd")
	var chosen := str(Settings.get_value("ui", "skin"))
	if chosen == "<none>":
		return null
	var candidates: Array = []
	if not chosen.is_empty():
		candidates.append(chosen)
	candidates.append_array(DuneSkin.list_skin_files())
	for path in candidates:
		if not FileAccess.file_exists(path):
			continue
		var skin = DuneSkin.load_from_file(path)
		if skin != null and skin.has_board and skin.has_map_image():
			return skin
	return null

## How far the drawn board reaches from its centre, as a multiple of the
## radius passed to draw_board(): the skin image extends past the planet
## circle (frame, sector arrows), the procedural wheel draws an outer ring.
## Size boards with this so the whole artwork fits on screen.
static func art_extent(skin) -> float:
	if skin != null and skin.board_radius > 0.0:
		var r := _opaque_rect(skin)   # skin pixel space
		var c: Vector2 = skin.board_center
		var far := maxf(maxf(c.x - r.position.x, r.end.x - c.x), maxf(c.y - r.position.y, r.end.y - c.y))
		return far / skin.board_radius
	return 1.08

# Opaque bounds of the skin's map image, in skin pixel space. Board images
# carry transparent margins (the GF9 one has ~15% above and below the
# circle), so the image rectangle overstates the artwork. Measured once per
# image and cached for the session.
static var _opaque_cache := {}

static func _opaque_rect(skin) -> Rect2:
	var key: String = skin.map_image_path
	if _opaque_cache.has(key):
		return _opaque_cache[key]
	var full := Rect2(Vector2.ZERO, skin.map_size)
	var tex: Texture2D = skin.get_map_texture()
	var img: Image = tex.get_image() if tex != null else null
	if img == null or img.is_empty() or skin.map_size.x <= 0.0:
		_opaque_cache[key] = full
		return full
	var used := img.get_used_rect()
	if used.size.x <= 0 or used.size.y <= 0:
		_opaque_cache[key] = full
		return full
	var s: float = skin.map_size.x / float(img.get_width())
	var rect := Rect2(Vector2(used.position) * s, Vector2(used.size) * s)
	_opaque_cache[key] = rect
	return rect

## Angle (radians, screen space) of the Storm Start sector's centre.
static func storm_start_angle(skin) -> float:
	if skin != null:
		return skin.sector_center_angle(1)
	return deg_to_rad(STORM_START_DEG)

static func draw_board(ci: CanvasItem, c: Vector2, r: float, a: float, skin) -> void:
	if skin != null:
		var tex: Texture2D = skin.get_map_texture()
		if tex != null:
			# Scale so the skin's planet radius maps onto r, centred on its
			# planet centre.
			var s: float = r / skin.board_radius
			var origin: Vector2 = c - skin.board_center * s
			ci.draw_texture_rect(tex, Rect2(origin, skin.map_size * s), false, Color(1, 1, 1, a))
			return
	draw_wheel(ci, c, r, a)

static func draw_wheel(ci: CanvasItem, c: Vector2, r: float, a: float) -> void:
	var line := Color(SAND_DIM, SAND_DIM.a * a)
	ci.draw_circle(c, r, Color(0.09, 0.085, 0.075, a))
	ci.draw_arc(c, r, 0, TAU, 96, Color(SAND, 0.7 * a), 2.0, true)
	ci.draw_arc(c, r * 1.06, 0, TAU, 96, Color(SAND, 0.25 * a), 1.0, true)
	ci.draw_arc(c, r * 0.16, 0, TAU, 48, line, 1.5, true)
	for i in SECTORS:
		var ang := TAU * i / SECTORS
		var dir := Vector2(cos(ang), sin(ang))
		ci.draw_line(c + dir * r * 0.16, c + dir * r, line, 1.0, true)

## One-sector storm wedge whose leading edge is `front`; it trails on the
## side it came from (the storm moves towards smaller screen angles). `dust`
## is an Array of {lag, r, size, phase} (see make_dust); `t` animates flicker.
static func draw_storm(ci: CanvasItem, c: Vector2, r: float, front: float, a: float,
		on_art: bool, dust: Array = [], t: float = 0.0) -> void:
	var half := TAU / SECTORS * 0.5
	var pts := PackedVector2Array([c])
	for i in 13:
		var ang := front + half * 2.0 * i / 12.0
		pts.push_back(c + Vector2(cos(ang), sin(ang)) * r)
	ci.draw_colored_polygon(pts, Color(STORM, (0.55 if on_art else 0.42) * a))
	var dust_color := RUST if on_art else SAND
	for d in dust:
		var ang: float = front + half + float(d.lag)
		var flicker := 0.55 + 0.45 * sin(t * 6.0 + float(d.phase))
		var fade := 1.0 - float(d.lag) / 0.9
		var p: Vector2 = c + Vector2(cos(ang), sin(ang)) * r * float(d.r)
		ci.draw_circle(p, float(d.size), Color(dust_color, a * fade * flicker * 0.85))

## Letter-spaced title centred on `cx` with its baseline at `y`, plus an
## underline that grows from the centre (`underline` 0..1). Returns the
## title's width.
static func draw_title(ci: CanvasItem, font: Font, text: String, cx: float, y: float,
		fs: int, a: float, underline: float = 1.0) -> float:
	const TEXT := Color(0.91, 0.863, 0.769)
	var spacing := fs * 0.35
	var widths := []
	var total := 0.0
	for ch in text:
		var w := font.get_string_size(ch, HORIZONTAL_ALIGNMENT_LEFT, -1, fs).x
		widths.append(w)
		total += w
	total += spacing * (text.length() - 1)
	var x := cx - total * 0.5
	for i in text.length():
		var ch := text[i]
		ci.draw_string_outline(font, Vector2(x, y), ch, HORIZONTAL_ALIGNMENT_LEFT, -1, fs,
			maxi(2, fs / 10), Color(SAND, 0.12 * a))
		ci.draw_string(font, Vector2(x, y), ch, HORIZONTAL_ALIGNMENT_LEFT, -1, fs, Color(TEXT, a))
		x += widths[i] + spacing
	if underline > 0.0:
		var half_w := total * 0.5 * underline
		var ly := y + fs * 0.28
		ci.draw_line(Vector2(cx - half_w, ly), Vector2(cx + half_w, ly), Color(SAND, 0.8 * a),
			maxf(1.0, fs / 60.0), true)
	return total

## Deterministic dust particles for draw_storm (same look every launch).
static func make_dust(count: int, rng_seed: int) -> Array:
	var rng := RandomNumberGenerator.new()
	rng.seed = rng_seed
	var out := []
	for i in count:
		out.append({
			"lag": rng.randf_range(0.0, 0.9),       # radians behind the storm front
			"r": sqrt(rng.randf_range(0.04, 1.0)),  # area-uniform radius
			"size": rng.randf_range(0.8, 2.4),
			"phase": rng.randf() * TAU,
		})
	return out
