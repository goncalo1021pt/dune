extends Control

# Game Setup: choose players, mode, your faction and the seed, then Start
# opens the game screen with that config:
#   Router.go("game", {"seed": int, "players": int,
#                      "mode": "play" | "hotseat" | "watch", "faction": int,
#                      "rules": {<rule key>: bool | int}})
#
#   play     you play `faction`, the AI plays everyone else (#53)
#   hotseat  every faction is played by a person at this computer
#   watch    the AI plays every faction to the end
#
# Rules (#122): a preset (Basic, Advanced) or Custom, where every rule the
# engine lists (game_rules.gd) is its own switch. The last choice is kept in
# Settings (game/rules_preset, game/rules).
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
const GameRules := preload("res://scripts/game/game_rules.gd")

@onready var _players: OptionButton = $Panel/Box/Columns/Rows/Players
@onready var _mode: OptionButton = $Panel/Box/Columns/Rows/Mode
@onready var _faction_label: Label = $Panel/Box/Columns/Rows/FactionLabel
@onready var _faction: OptionButton = $Panel/Box/Columns/Rows/Faction
@onready var _seed: SpinBox = $Panel/Box/Columns/Rows/SeedRow/Seed
@onready var _random: Button = $Panel/Box/Columns/Rows/SeedRow/Random
@onready var _mode_hint: Label = $Panel/Box/Columns/Rows/ModeHint
@onready var _start: Button = $Panel/Box/Footer/Start
@onready var _back: Button = $Panel/Box/Footer/Back
@onready var _preset: OptionButton = $Panel/Box/Columns/Rules/Header/Preset
@onready var _rules_hint: Label = $Panel/Box/Columns/Rules/Hint
@onready var _rules_list: VBoxContainer = $Panel/Box/Columns/Rules/Scroll/List

## The rules Start would use: every rule's value.
var rules: Dictionary = {}
var _rule_controls: Dictionary = {}   # key -> CheckButton or OptionButton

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
	for preset in GameRules.PRESETS:
		_preset.add_item(GameRules.preset_name(preset))
	_preset.item_selected.connect(func(i): set_preset(GameRules.PRESETS[i]))
	_build_rules()
	var saved: String = Settings.get_value("game", "rules_preset")
	if saved == "custom":
		_apply_rules(GameRules.complete(Settings.get_value("game", "rules")), "custom", false)
	else:
		_apply_rules(GameRules.preset_values(saved if saved in GameRules.PRESETS else "basic"),
			saved if saved in GameRules.PRESETS else "basic", false)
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
		"rules": rules.duplicate(),
	}

## Basic or Advanced sets every switch; Custom keeps the current ones.
func set_preset(preset: String) -> void:
	if preset == "custom":
		_apply_rules(rules, "custom")
	else:
		_apply_rules(GameRules.preset_values(preset), preset)

## Sets every switch; the preset follows (Custom if it matches none).
func set_rules(values: Dictionary) -> void:
	var full := GameRules.complete(values)
	_apply_rules(full, GameRules.preset_of(full))

# `remember`: keep the choice in Settings (not when the screen just opens).
func _apply_rules(values: Dictionary, preset: String, remember := true) -> void:
	rules = GameRules.complete(values)
	for key in _rule_controls:
		var c: Control = _rule_controls[key]
		if c is CheckButton:
			c.set_pressed_no_signal(bool(rules.get(key, false)))
		elif c is OptionButton:
			for i in c.item_count:
				if c.get_item_id(i) == int(rules.get(key, 0)):
					c.select(i)
	_preset.select(GameRules.PRESETS.find(preset))
	_rules_hint.text = {
		"basic": "The basic game of the 2019 rulebook. Pick Advanced or change any rule below for more.",
		"advanced": "Every advanced rule the game has so far. Change any of them for a custom game.",
	}.get(preset, "Your own mix of rules.")
	if remember:
		Settings.set_value("game", "rules_preset", preset)
		Settings.set_value("game", "rules", rules.duplicate())

func _on_rule_changed(key: String, value: Variant) -> void:
	var values := rules.duplicate()
	values[key] = value
	set_rules(values)

# One switch per rule, grouped as the engine lists them. Rules that aren't
# implemented yet are shown, disabled, as "soon".
func _build_rules() -> void:
	var group := ""
	for r in GameRules.rules():
		if str(r.group) != group:
			group = str(r.group)
			var heading := Label.new()
			heading.text = GameRules.group_name(group)
			heading.add_theme_font_size_override("font_size", 22)
			_rules_list.add_child(heading)
		var key := str(r.key)
		var soon := not bool(r.get("implemented", true))
		var c: Control
		if str(r.get("type", "bool")) == "choice":
			var row := HBoxContainer.new()
			row.add_theme_constant_override("separation", 16)
			var label := Label.new()
			label.text = str(r.name)
			label.size_flags_horizontal = Control.SIZE_EXPAND_FILL
			row.add_child(label)
			var opt := OptionButton.new()
			for v in r.get("options", []):
				opt.add_item(str(int(v)), int(v))
			opt.item_selected.connect(func(i): _on_rule_changed(key, opt.get_item_id(i)))
			row.add_child(opt)
			row.tooltip_text = str(r.description)
			_rules_list.add_child(row)
			c = opt
		else:
			var box := CheckButton.new()
			box.text = str(r.name) + ("   (soon)" if soon else "")
			box.disabled = soon
			box.toggled.connect(func(on): _on_rule_changed(key, on))
			_rules_list.add_child(box)
			c = box
		c.tooltip_text = str(r.description)
		_rule_controls[key] = c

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
