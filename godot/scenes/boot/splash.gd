extends "res://scripts/ui/skippable_screen.gd"

# Studio splash: "a game by goncalo1021pt" fades in, holds, fades out.
# Any key or click skips (see SkippableScreen).

const FADE_IN := 0.7
const HOLD := 1.4
const FADE_OUT := 0.6

@onready var _content: Control = $Center

func _ready() -> void:
	next_screens = PackedStringArray(["intro"])
	_content.modulate.a = 0.0
	var tw := create_tween()
	tw.tween_interval(0.25)
	tw.tween_property(_content, "modulate:a", 1.0, FADE_IN).set_trans(Tween.TRANS_SINE)
	tw.tween_interval(HOLD)
	tw.tween_property(_content, "modulate:a", 0.0, FADE_OUT).set_trans(Tween.TRANS_SINE)
	tw.tween_callback(finish)
