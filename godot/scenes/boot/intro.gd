extends "res://scripts/ui/skippable_screen.gd"

# Title intro: the storm sweeps once around the board, the board fades, the
# title rises out of the sand. Everything is drawn here from our own shapes,
# so it works on a fresh checkout. When an imported skin pack with board
# calibration is installed, the storm sweeps over the real board art instead
# (that art is user-installed and never committed).
#
# Timeline (seconds):
#   0.0-0.9   board fades in
#   0.4-3.6   storm sweeps ~1.15 turns from the Storm Start sector,
#             counter-clockwise like on the real board, trailing sand
#   3.0-3.9   board fades out
#   3.2-4.3   title fades in, underline grows
#   5.6       done -> next screen

const DURATION := 5.6
const TITLE := "DUNE"

const BG := Color(0.043, 0.047, 0.063)
const SAND := Color(0.851, 0.655, 0.357)
const SAND_DIM := Color(0.851, 0.655, 0.357, 0.28)
const TEXT := Color(0.91, 0.863, 0.769)
const STORM := Color(0.93, 0.47, 0.3)
const RUST := Color(0.45, 0.18, 0.08)    # dust over bright board art
# Centre of sector 1 ("Storm Start") on the official board, screen degrees.
const STORM_START_DEG := 110.0

const SECTORS := 18
const DUST_COUNT := 140

var _t := 0.0
var _font: Font
var _skin = null          # DuneSkin with board calibration, or null
var _dust: Array = []     # [{angle_offset, radius_frac, size, phase}]

func _ready() -> void:
	next_screens = PackedStringArray(["main_menu", "game"])
	_font = ThemeDB.fallback_font
	_skin = _load_board_skin()
	var rng := RandomNumberGenerator.new()
	rng.seed = 1979       # fixed: the intro looks the same every launch
	for i in DUST_COUNT:
		_dust.append({
			"lag": rng.randf_range(0.0, 0.9),       # radians behind the storm front
			"r": sqrt(rng.randf_range(0.04, 1.0)),  # area-uniform radius
			"size": rng.randf_range(0.8, 2.4),
			"phase": rng.randf() * TAU,
		})

func _process(delta: float) -> void:
	_t += delta
	queue_redraw()
	if _t >= DURATION:
		finish()

# --- Drawing ---

func _draw() -> void:
	draw_rect(Rect2(Vector2.ZERO, size), BG)
	var center := size * 0.5
	var radius := minf(size.x, size.y) * 0.38

	var board_a := _smooth(0.0, 0.9, _t) * (1.0 - _smooth(3.0, 3.9, _t))
	if board_a > 0.0:
		if _skin != null:
			_draw_skin_board(center, radius, board_a)
		else:
			_draw_wheel(center, radius, board_a)
		_draw_storm(center, radius, board_a)

	_draw_title(center, radius)

func _draw_wheel(c: Vector2, r: float, a: float) -> void:
	var line := Color(SAND_DIM, SAND_DIM.a * a)
	draw_circle(c, r, Color(0.09, 0.085, 0.075, a))
	draw_arc(c, r, 0, TAU, 96, Color(SAND, 0.7 * a), 2.0, true)
	draw_arc(c, r * 1.06, 0, TAU, 96, Color(SAND, 0.25 * a), 1.0, true)
	draw_arc(c, r * 0.16, 0, TAU, 48, line, 1.5, true)
	for i in SECTORS:
		var ang := TAU * i / SECTORS
		var dir := Vector2(cos(ang), sin(ang))
		draw_line(c + dir * r * 0.16, c + dir * r, line, 1.0, true)

func _draw_skin_board(c: Vector2, r: float, a: float) -> void:
	var tex: Texture2D = _skin.get_map_texture()
	if tex == null:
		_draw_wheel(c, r, a)
		return
	# Scale so the skin's planet radius maps onto r, centred on its planet centre.
	var s: float = r / _skin.board_radius
	var origin: Vector2 = c - _skin.board_center * s
	draw_texture_rect(tex, Rect2(origin, _skin.map_size * s), false, Color(1, 1, 1, a))

func _storm_angle() -> float:
	# Starts on the Storm Start sector and sweeps counter-clockwise (the
	# direction sector numbers grow) about 1.15 turns, easing out.
	var start := deg_to_rad(STORM_START_DEG)
	if _skin != null:
		start = _skin.sector_center_angle(1)
	var p := _smooth(0.4, 3.6, _t)
	return start - TAU * 1.15 * p

func _draw_storm(c: Vector2, r: float, a: float) -> void:
	var front := _storm_angle()
	var half := TAU / SECTORS * 0.5
	var on_art := _skin != null
	var pts := PackedVector2Array([c])
	for i in 13:
		var ang := front + half * 2.0 * i / 12.0     # wedge trails the front
		pts.push_back(c + Vector2(cos(ang), sin(ang)) * r)
	draw_colored_polygon(pts, Color(STORM, (0.55 if on_art else 0.42) * a))
	# Sand trailing behind the storm front (behind = the side it came from).
	var dust_color := RUST if on_art else SAND
	for d in _dust:
		var ang: float = front + half + d.lag
		var flicker := 0.55 + 0.45 * sin(_t * 6.0 + d.phase)
		var fade := 1.0 - float(d.lag) / 0.9
		var p: Vector2 = c + Vector2(cos(ang), sin(ang)) * r * d.r
		draw_circle(p, d.size, Color(dust_color, a * fade * flicker * 0.85))

func _draw_title(c: Vector2, r: float) -> void:
	var ta := _smooth(3.2, 4.3, _t)
	if ta <= 0.0 or _font == null:
		return
	var fs := int(clampf(r * 0.42, 48.0, 140.0))
	var spacing := fs * 0.35
	var widths := []
	var total := 0.0
	for ch in TITLE:
		var w := _font.get_string_size(ch, HORIZONTAL_ALIGNMENT_LEFT, -1, fs).x
		widths.append(w)
		total += w
	total += spacing * (TITLE.length() - 1)
	var rise := (1.0 - ta) * fs * 0.25
	var x := c.x - total * 0.5
	var y := c.y + fs * 0.35 + rise
	for i in TITLE.length():
		var ch := TITLE[i]
		draw_string_outline(_font, Vector2(x, y), ch, HORIZONTAL_ALIGNMENT_LEFT, -1, fs, 10,
			Color(SAND, 0.12 * ta))
		draw_string(_font, Vector2(x, y), ch, HORIZONTAL_ALIGNMENT_LEFT, -1, fs, Color(TEXT, ta))
		x += widths[i] + spacing
	# Underline grows out from the centre.
	var grow := _smooth(3.6, 4.6, _t)
	var half_w := total * 0.5 * grow
	var ly := y + fs * 0.28
	draw_line(Vector2(c.x - half_w, ly), Vector2(c.x + half_w, ly), Color(SAND, 0.8 * ta), 2.0, true)

# --- Helpers ---

static func _smooth(a: float, b: float, x: float) -> float:
	return smoothstep(a, b, x)

# The skin the player last picked (Settings ui/skin), if it has a board image
# and calibration; otherwise the first installed one that does; else null.
func _load_board_skin():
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
