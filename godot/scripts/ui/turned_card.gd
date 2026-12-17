extends Control

# A Spice Card, a Storm Card or a storm dial, drawn in code: the skins have no
# art for them. turn_over() starts it face down and flips it.

const SPICE := "spice"
const WORM := "worm"
const STORM := "storm"
const DIAL := "dial"

const SAND := Color("#d9a75b")
const DARK := Color("#1b1510")
const PAPER := Color("#e9d3a2")
const SPICE_ORANGE := Color("#d2622a")
const STORM_RED := Color("#a8402f")
const FLIP := 0.45   # seconds

var what := SPICE
var number := ""
var caption := ""
## Showing its back.
var face_down := false

func setup(kind: String, n: String, text: String, card_size: Vector2) -> void:
	what = kind
	number = n
	caption = text
	custom_minimum_size = card_size
	mouse_filter = Control.MOUSE_FILTER_IGNORE

func turn_over() -> void:
	face_down = true
	if not is_inside_tree():
		await tree_entered
	pivot_offset = custom_minimum_size * 0.5
	var t := create_tween()
	t.tween_interval(0.15)
	t.tween_property(self, "scale:x", 0.02, FLIP * 0.5)
	t.tween_callback(func():
		face_down = false
		queue_redraw())
	t.tween_property(self, "scale:x", 1.0, FLIP * 0.5)

func _draw() -> void:
	var r := Rect2(Vector2.ZERO, size)
	var c := r.get_center()
	var font := get_theme_default_font()
	if what == DIAL:
		var radius := minf(size.x, size.y) * 0.5 - 2.0
		draw_circle(c, radius, DARK)
		draw_arc(c, radius, 0, TAU, 48, SAND, 3.0, true)
		_text(font, "?" if face_down else number, c, int(radius), PAPER)
		return
	var style := StyleBoxFlat.new()
	style.set_corner_radius_all(8)
	style.set_border_width_all(3)
	style.border_color = SAND
	style.bg_color = DARK if face_down or what != SPICE else PAPER
	draw_style_box(style, r)
	if face_down:
		for i in 4:
			draw_arc(c, size.x * (0.1 + 0.08 * i), 0, TAU, 40, Color(SAND, 0.5), 2.0, true)
		return
	match what:
		SPICE:
			var at := Vector2(c.x, size.y * 0.4)
			draw_circle(at, size.x * 0.27, SPICE_ORANGE)
			draw_arc(at, size.x * 0.27, 0, TAU, 40, DARK, 2.0, true)
			_text(font, number, at, int(size.x * 0.3), Color.WHITE)
			_wrapped(font, caption, size.y * 0.72, DARK)
		WORM:
			# The maw: rings of teeth.
			var at := Vector2(c.x, size.y * 0.42)
			var radius := size.x * 0.34
			draw_circle(at, radius, Color("#7a4a26"))
			draw_circle(at, radius * 0.72, Color("#2a120a"))
			for i in 18:
				var a := TAU * i / 18.0
				var dir := Vector2(cos(a), sin(a))
				var side := Vector2(-dir.y, dir.x) * radius * 0.09
				draw_colored_polygon(PackedVector2Array([at + dir * radius * 0.78 + side, at + dir * radius * 0.78 - side,
					at + dir * radius * 0.36]), PAPER)
			_wrapped(font, caption, size.y * 0.8, PAPER)
		STORM:
			for i in 3:
				draw_arc(c, size.x * (0.24 + 0.07 * i), 0.4 * i, 0.4 * i + PI * 1.5, 40, Color(STORM_RED, 1.0 - 0.25 * i), 5.0, true)
			_text(font, number, c, int(size.x * 0.36), PAPER)

func _text(font: Font, text: String, at: Vector2, font_size: int, color: Color) -> void:
	var w := font.get_string_size(text, HORIZONTAL_ALIGNMENT_LEFT, -1, font_size).x
	draw_string(font, at + Vector2(-w * 0.5, (font.get_ascent(font_size) - font.get_descent(font_size)) * 0.5), text,
		HORIZONTAL_ALIGNMENT_LEFT, -1, font_size, color)

func _wrapped(font: Font, text: String, top: float, color: Color) -> void:
	draw_multiline_string(font, Vector2(8, top + 12), text, HORIZONTAL_ALIGNMENT_CENTER, size.x - 16, 17, 2, color)
