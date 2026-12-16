extends Control

# Game Setup: choose the mode, the factions in play, your faction, the seed
# and the rules, then Start opens the game screen with that config:
#   Router.go("game", {"seed": int, "players": int,
#                      "factions": [name, ...],   # seat i plays factions[i]
#                      "mode": "play" | "hotseat" | "watch",
#                      "faction": int,            # your seat in "play"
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
# Factions (#121): tick any 2 to 6; the player count follows. Your faction
# is one of them or Random, drawn from the seed (the same seed gives the same
# faction). Seats follow the FACTIONS order. Kept in Settings
# (game/factions, game/your_faction).

const MIN_FACTIONS := 2
const RANDOM_FACTION := "Random"
const MODES := [
	{"id": "play", "label": "Play against the AI"},
	{"id": "hotseat", "label": "Hot-seat (everyone at this computer)"},
	{"id": "watch", "label": "Watch an AI game"},
]
## Engine faction order (includes/headers/settings.hpp FACTION_NAMES).
const FACTIONS := ["Atreides", "Harkonnen", "Fremen", "Emperor", "Spacing Guild", "Bene Gesserit"]
const MAX_SEED := 999999
const CardArt := preload("res://scripts/ui/card_art.gd")
const GameRules := preload("res://scripts/game/game_rules.gd")

@onready var _factions_grid: GridContainer = $Panel/Box/Columns/Rows/Factions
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
var _faction_toggles: Dictionary = {}   # faction name -> CheckButton

func _ready() -> void:
	var chosen: Array = Settings.get_value("game", "factions")
	for f in FACTIONS:
		var t := CheckButton.new()
		t.text = f
		t.button_pressed = chosen.has(f) or chosen.size() < MIN_FACTIONS
		t.toggled.connect(func(_on): _on_factions_changed(f))
		_factions_grid.add_child(t)
		CardArt.mark_faction(t, f)   # right-click reads its sheet (#98)
		_faction_toggles[f] = t
	_faction.item_selected.connect(func(_i):
		Settings.set_value("game", "your_faction", _faction.get_item_text(_faction.selected)))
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
	_refresh_factions(Settings.get_value("game", "your_faction"))
	_refresh()
	Inspector.faction_source = faction_info
	_start.grab_focus.call_deferred()

func _exit_tree() -> void:
	if Inspector.faction_source.get_object() == self:
		Inspector.faction_source = Callable()

## For the faction sheets: the rules picked so far (nobody is playing yet).
func faction_info(_faction_name: String) -> Dictionary:
	return {"rules": rules}

## The config Start would use right now.
func get_config() -> Dictionary:
	var factions := factions_in_play()
	return {
		"seed": int(_seed.value),
		"players": factions.size(),
		"factions": factions,
		"mode": MODES[_mode.selected].id,
		"faction": factions.find(your_faction()),
		"rules": rules.duplicate(),
	}

## The ticked factions, in seat order.
func factions_in_play() -> Array:
	var out := []
	for f in FACTIONS:
		if _faction_toggles[f].button_pressed:
			out.append(f)
	return out

## Your faction: the one picked, or for Random one drawn from the seed.
func your_faction() -> String:
	var factions := factions_in_play()
	var picked := _faction.get_item_text(_faction.selected) if _faction.item_count > 0 else RANDOM_FACTION
	if picked != RANDOM_FACTION and factions.has(picked):
		return picked
	var rng := RandomNumberGenerator.new()
	rng.seed = int(_seed.value)
	return factions[rng.randi_range(0, factions.size() - 1)]

## Ticks exactly these factions (tests).
func set_factions(names: Array) -> void:
	for f in FACTIONS:
		_faction_toggles[f].set_pressed_no_signal(names.has(f))
	_on_factions_changed("")

# At least two factions stay ticked; the choice is remembered.
func _on_factions_changed(last: String) -> void:
	if factions_in_play().size() < MIN_FACTIONS and _faction_toggles.has(last):
		_faction_toggles[last].set_pressed_no_signal(true)
	for f in FACTIONS:
		if factions_in_play().size() >= MIN_FACTIONS:
			break
		_faction_toggles[f].set_pressed_no_signal(true)
	Settings.set_value("game", "factions", factions_in_play())
	_refresh_factions(_faction.get_item_text(_faction.selected) if _faction.item_count > 0 else RANDOM_FACTION)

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

# Your faction is Random or one of the factions in play; keep the choice if
# it still fits.
func _refresh_factions(keep: String) -> void:
	_faction.clear()
	_faction.add_item(RANDOM_FACTION)
	for f in factions_in_play():
		_faction.add_item(f)
	_faction.select(0)
	for i in _faction.item_count:
		if _faction.get_item_text(i) == keep:
			_faction.select(i)
	_refresh()

func _refresh() -> void:
	var mode: String = MODES[_mode.selected].id
	_faction.visible = mode == "play"
	_faction_label.visible = mode == "play"
	match mode:
		"play":
			_mode_hint.text = "You play one faction (Random: drawn from the seed); the AI plays the others."
		"hotseat":
			_mode_hint.text = "Every faction is played by a person at this computer, taking turns."
		_:
			_mode_hint.text = "The AI plays every faction to the end; you see the final board and results."

func _randomize_seed() -> void:
	_seed.value = randi_range(1, MAX_SEED)
