extends Control

# Fixture screen for tests/autoload_test.gd: records what the Router hands it.

var received_params: Dictionary = {}
var params_seen_in_ready: Dictionary = {}
var intercept_back := false
var back_requests := 0

func on_route(params: Dictionary) -> void:
	received_params = params

func _ready() -> void:
	params_seen_in_ready = received_params

func on_back_requested() -> bool:
	back_requests += 1
	return intercept_back
