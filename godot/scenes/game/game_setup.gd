extends Control

# Game Setup: choose players, mode, your faction and the seed, then Start
# opens the game screen with that config:
#   Router.go("game", {"seed": int, "players": int,
#                      "mode": "play" | "hotseat" | "watch", "faction": int})
#
#   play     you play `faction`, the AI plays everyone else (#53)
#   hotseat  every faction is played by a person at this computer
#   watch    the AI plays every faction to the end
#
# Seats are faction indices in the engine's fixed order (FACTIONS); a game
# with N players uses the first N factions.

const PLAYER_COUNTS := [2, 3, 4, 5, 6]
const MODES := [
	{"id": "play", "label": "Play against the AI"},
	{"id": "hotseat", "label": "Hot-seat (everyone at this computer)"},
	{"id": "watch", "label": "Watch an AI game"},
]
## Engine faction order (includes/headers/settings.hpp FACTION_NAMES).
const FACTIONS := ["Atreides", "Harkonnen", "Fremen", "Emperor", "Spacing Guild", "Bene Gesserit"]
const MAX_SEED := 999999

@onready var _players: OptionButton = $Panel/Box/Rows/Players
@onready var _mode: OptionButton = $Panel/Box/Rows/Mode
@onready var _faction_label: Label = $Panel/Box/Rows/FactionLabel
@onready var _faction: OptionButton = $Panel/Box/Rows/Faction
@onready var _seed: SpinBox = $Panel/Box/Rows/SeedRow/Seed
@onready var _random: Button = $Panel/Box/Rows/SeedRow/Random
@onready var _mode_hint: Label = $Panel/Box/Rows/ModeHint
@onready var _start: Button = $Panel/Box/Footer/Start
@onready var _back: Button = $Panel/Box/Footer/Back

func _ready() -> void:
	for n in PLAYER_COUNTS:
		_players.add_item("%d players" % n, n)
	_players.select(PLAYER_COUNTS.find(6))
	_players.item_selected.connect(func(_i): _refresh_factions())
	for m in MODES:
		_mode.add_item(m.label)
	_mode.item_selected.connect(func(_i): _refresh())
	_seed.max_value = MAX_SEED
	_randomize_seed()
	_random.pressed.connect(_randomize_seed)
	_start.pressed.connect(start)
	_back.pressed.connect(func():
		if not await Router.back():
			Router.go("main_menu", {}, false))
	_refresh_factions()
	_refresh()
	_start.grab_focus.call_deferred()

## The config Start would use right now.
func get_config() -> Dictionary:
	return {
		"seed": int(_seed.value),
		"players": _player_count(),
		"mode": MODES[_mode.selected].id,
		"faction": _faction.get_item_id(_faction.selected),
	}

func start() -> void:
	Router.go("game", get_config())

func _player_count() -> int:
	return _players.get_item_id(_players.selected)

# Only the factions in an N-player game can be chosen; keep the choice if it
# still fits.
func _refresh_factions() -> void:
	var keep := _faction.get_item_id(_faction.selected) if _faction.item_count > 0 else 0
	_faction.clear()
	for i in _player_count():
		_faction.add_item(FACTIONS[i], i)
	_faction.select(mini(keep, _player_count() - 1))
	_refresh()

func _refresh() -> void:
	var mode: String = MODES[_mode.selected].id
	_faction.visible = mode == "play"
	_faction_label.visible = mode == "play"
	match mode:
		"play":
			_mode_hint.text = "You play one faction; the AI plays the others. With fewer than 6 players, the game uses the first factions in the list."
		"hotseat":
			_mode_hint.text = "Every faction is played by a person at this computer, taking turns."
		_:
			_mode_hint.text = "The AI plays every faction to the end; you see the final board and results."

func _randomize_seed() -> void:
	_seed.value = randi_range(1, MAX_SEED)
