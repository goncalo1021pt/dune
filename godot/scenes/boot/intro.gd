extends "res://scripts/ui/skippable_screen.gd"

# Title intro: the storm sweeps once around the board, the board fades, the
# title rises out of the sand. Drawn from our own shapes (see board_art.gd),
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

const BoardArt := preload("res://scripts/ui/board_art.gd")

const DURATION := 5.6
const TITLE := "DUNE"
const BG := Color(0.043, 0.047, 0.063)
const DUST_COUNT := 140

var _t := 0.0
var _font: Font
var _skin = null          # DuneSkin with board calibration, or null
var _dust: Array = []

func _ready() -> void:
	next_screens = PackedStringArray(["main_menu", "game"])
	_font = ThemeDB.fallback_font
	_skin = BoardArt.load_board_skin()
	_dust = BoardArt.make_dust(DUST_COUNT, 1979)   # same look every launch

func _process(delta: float) -> void:
	_t += delta
	queue_redraw()
	if _t >= DURATION:
		finish()

func _draw() -> void:
	draw_rect(Rect2(Vector2.ZERO, size), BG)
	var center := size * 0.5
	var radius := minf(size.x, size.y) * 0.38

	var board_a := smoothstep(0.0, 0.9, _t) * (1.0 - smoothstep(3.0, 3.9, _t))
	if board_a > 0.0:
		BoardArt.draw_board(self, center, radius, board_a, _skin)
		# Counter-clockwise (the direction sector numbers grow), easing out.
		var front := BoardArt.storm_start_angle(_skin) - TAU * 1.15 * smoothstep(0.4, 3.6, _t)
		BoardArt.draw_storm(self, center, radius, front, board_a, _skin != null, _dust, _t)

	var ta := smoothstep(3.2, 4.3, _t)
	if ta > 0.0 and _font != null:
		var fs := int(clampf(radius * 0.42, 48.0, 140.0))
		var rise := (1.0 - ta) * fs * 0.25
		BoardArt.draw_title(self, _font, TITLE, center.x, center.y + fs * 0.35 + rise, fs, ta,
			smoothstep(3.6, 4.6, _t))
