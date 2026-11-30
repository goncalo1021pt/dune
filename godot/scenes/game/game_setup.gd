extends Control

# Game Setup: choose players, seed and mode, then Start opens the game
# screen with that config:
#   Router.go("game", {"seed": int, "players": int, "mode": "play" | "watch"})
# Faction choice and human/AI seats come with #53.

const PLAYER_COUNTS := [2, 3, 4, 5, 6]
const MODES := [
	{"id": "play", "label": "Play"},
	{"id": "watch", "label": "Watch an AI game"},
]
const MAX_SEED := 999999

@onready var _players: OptionButton = $Panel/Box/Rows/Players
@onready var _seed: SpinBox = $Panel/Box/Rows/SeedRow/Seed
@onready var _random: Button = $Panel/Box/Rows/SeedRow/Random
@onready var _mode: OptionButton = $Panel/Box/Rows/Mode
@onready var _mode_hint: Label = $Panel/Box/Rows/ModeHint
@onready var _start: Button = $Panel/Box/Footer/Start
@onready var _back: Button = $Panel/Box/Footer/Back

func _ready() -> void:
	for n in PLAYER_COUNTS:
		_players.add_item("%d players" % n, n)
	_players.select(PLAYER_COUNTS.find(6))
	for m in MODES:
		_mode.add_item(m.label)
	_mode.item_selected.connect(func(_i): _update_hint())
	_seed.max_value = MAX_SEED
	_randomize_seed()
	_random.pressed.connect(_randomize_seed)
	_start.pressed.connect(start)
	_back.pressed.connect(func():
		if not await Router.back():
			Router.go("main_menu", {}, false))
	_update_hint()
	_start.grab_focus.call_deferred()

## The config Start would use right now.
func get_config() -> Dictionary:
	return {
		"seed": int(_seed.value),
		"players": _players.get_item_id(_players.selected),
		"mode": MODES[_mode.selected].id,
	}

func start() -> void:
	Router.go("game", get_config())

func _randomize_seed() -> void:
	_seed.value = randi_range(1, MAX_SEED)

func _update_hint() -> void:
	if MODES[_mode.selected].id == "play":
		_mode_hint.text = "You make every faction's decisions (hot-seat). Playing one faction against the AI is coming."
	else:
		_mode_hint.text = "The AI plays every faction to the end; you see the final board and results."
