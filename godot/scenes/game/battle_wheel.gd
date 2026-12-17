extends Control

# The battle wheel (#56): dial how much strength to commit, 0..max_value.
# Click or drag around the ring to set it, mouse wheel or arrow keys step it.
# Draws the skin's battle wheel art behind it when there is one.

signal changed(value: int)

const SAND := Color("#d9a75b")
const MUTED := Color("#8f8778")
const TEXT := Color("#e8dcc4")

var max_value := 0
var value := 0
## Strength per step of the wheel: 0.5 in half points (advanced combat, #123:
## shown as 4½), 2 when every force counts double.
var unit := 1.0
var texture: Texture2D = null

func _init() -> void:
	custom_minimum_size = Vector2(200, 200)
	focus_mode = Control.FOCUS_ALL
	mouse_filter = Control.MOUSE_FILTER_STOP

## A strength as text: "4" or "4½".
static func num_text(v: float) -> String:
	var whole := int(floor(v))
	if v - whole < 0.5:
		return str(whole)
	return "½" if whole == 0 else "%d½" % whole

func setup(max_v: int, start: int = 0, tex: Texture2D = null) -> void:
	max_value = maxi(0, max_v)
	texture = tex
	set_value(start)

func set_value(v: int) -> void:
	var nv := clampi(v, 0, max_value)
	if nv == value and is_inside_tree():
		queue_redraw()
		return
	value = nv
	queue_redraw()
	changed.emit(value)

func _gui_input(event: InputEvent) -> void:
	if event is InputEventMouseButton and event.pressed:
		match event.button_index:
			MOUSE_BUTTON_WHEEL_UP:
				set_value(value + 1)
				accept_event()
			MOUSE_BUTTON_WHEEL_DOWN:
				set_value(value - 1)
				accept_event()
			MOUSE_BUTTON_LEFT:
				grab_focus()
				_set_from_point(event.position)
				accept_event()
	elif event is InputEventMouseMotion and (event.button_mask & MOUSE_BUTTON_MASK_LEFT):
		_set_from_point(event.position)
		accept_event()
	elif event.is_action_pressed("ui_right") or event.is_action_pressed("ui_up"):
		set_value(value + 1)
		accept_event()
	elif event.is_action_pressed("ui_left") or event.is_action_pressed("ui_down"):
		set_value(value - 1)
		accept_event()

## The value at a point: the angle clockwise from the top, split into
## max_value + 1 equal slices.
func value_at(p: Vector2) -> int:
	var d := p - size / 2.0
	if d.length() < 1.0:
		return value
	var a := fposmod(atan2(d.x, -d.y), TAU)   # 0 at the top, clockwise
	return clampi(int(a / TAU * (max_value + 1)), 0, max_value)

func _set_from_point(p: Vector2) -> void:
	set_value(value_at(p))

func _draw() -> void:
	var c := size / 2.0
	var r := minf(size.x, size.y) / 2.0 - 4.0
	if texture != null:
		draw_texture_rect(texture, Rect2(c - Vector2(r, r), Vector2(r, r) * 2.0), false, Color(1, 1, 1, 0.55))
	draw_circle(c, r, Color(0.07, 0.07, 0.09, 0.55 if texture != null else 0.95))
	draw_arc(c, r, 0, TAU, 96, Color(MUTED, 0.6), 2.0, true)
	var slices := max_value + 1
	# Committed arc, from the top clockwise.
	if value > 0:
		var start := -PI / 2.0
		draw_arc(c, r - 10.0, start, start + TAU * float(value + 1) / slices, 96, Color(SAND, 0.85), 12.0, true)
	# Ticks: one per value (every 5th longer) when they fit.
	if slices <= 60:
		for i in slices:
			var a := -PI / 2.0 + TAU * (i + 0.5) / slices
			var dir := Vector2(cos(a), sin(a))
			var inner := r - (22.0 if i % 5 == 0 else 16.0)
			draw_line(c + dir * inner, c + dir * (r - 2.0), Color(TEXT, 0.5 if i <= value else 0.25), 2.0, true)
	# Pointer at the chosen value.
	var pa := -PI / 2.0 + TAU * (value + 0.5) / slices
	draw_line(c, c + Vector2(cos(pa), sin(pa)) * (r - 6.0), SAND, 3.0, true)
	draw_circle(c, r * 0.42, Color(0.05, 0.05, 0.07, 0.95))
	var font := get_theme_default_font()
	var big := int(r * 0.5)
	var s := num_text(value * unit)
	var w := font.get_string_size(s, HORIZONTAL_ALIGNMENT_LEFT, -1, big).x
	draw_string(font, c + Vector2(-w / 2.0, big * 0.35), s, HORIZONTAL_ALIGNMENT_LEFT, -1, big, TEXT)
	var small := 14
	var cap := "of " + num_text(max_value * unit)
	var cw := font.get_string_size(cap, HORIZONTAL_ALIGNMENT_LEFT, -1, small).x
	draw_string(font, c + Vector2(-cw / 2.0, big * 0.35 + 22), cap, HORIZONTAL_ALIGNMENT_LEFT, -1, small, MUTED)
	if has_focus():
		draw_arc(c, r + 2.0, 0, TAU, 96, Color(SAND, 0.5), 1.5, true)
