extends RefCounted

# What a faction sheet says (#98): the faction's start and abilities, and the
# part of its state everyone may see.
#
# The texts are data/factions.json, describing the factions as the engine
# plays them. An ability with a "rule" counts only while that rule is on; with
# an "unless", only while that rule is off. Without a text of its own it uses
# the rule's name and description from the engine's catalog.
# tests/faction_sheets_test.cpp checks the numbers and rules against the engine.

const GameData := preload("res://scripts/game/game_data.gd")
const GameRules := preload("res://scripts/game/game_rules.gd")

const PATH := "res://data/factions.json"
const ELITES := {"Emperor": "Sardaukar", "Fremen": "Fedaykin"}
## A viewer who sees everything (Watch mode), like game.gd's SEES_ALL.
const SEES_ALL := -2

static var _factions: Dictionary = {}

static func names() -> Array:
	_load()
	return _factions.keys()

## The faction's entry in factions.json, {} if unknown.
static func data(faction: String) -> Dictionary:
	_load()
	return _factions.get(faction, {})

## "10 forces in Arrakeen, 10 in reserve", as the rules in play have it.
static func start_text(faction: String, rules: Dictionary) -> String:
	var d := data(faction)
	var variants: Dictionary = d.get("start_with", {})
	for rule in variants:
		if bool(rules.get(rule, false)):
			return str(variants[rule])
	return str(d.get("start", ""))

## The abilities in play: [{name, text}, ...].
static func abilities(faction: String, rules: Dictionary) -> Array:
	var out := []
	for a in data(faction).get("abilities", []):
		var rule := str(a.get("rule", ""))
		if not rule.is_empty() and not bool(rules.get(rule, false)):
			continue
		if bool(rules.get(str(a.get("unless", "")), false)):
			continue
		var from_rule := _rule(rule) if not a.has("text") else {}
		out.append({
			"name": str(a.get("name", _sentence(str(from_rule.get("name", rule)).trim_prefix(_prefix(faction))))),
			"text": str(a.get("text", from_rule.get("description", ""))),
		})
	return out

## What the viewer (a seat, or SEES_ALL) may know about the faction now, from
## a snapshot; {} if it isn't playing. `spice` and `hand` are what the side
## table shows the viewer ("?" when hidden).
static func public_state(snapshot: Dictionary, faction: String, viewer: int, spice: String, hand: String) -> Dictionary:
	var players: Array = snapshot.get("players", [])
	var seat := -1
	for i in players.size():
		if str(players[i].get("faction_name", "")) == faction:
			seat = i
	if seat < 0:
		return {}
	var p: Dictionary = players[seat]
	var board := []
	for t in snapshot.get("map", {}).get("territories", []):
		var forces := {"normal": 0, "elite": 0}
		var advisors := 0
		for u in t.get("units", []):
			if int(u.get("faction_index", -1)) != seat:
				continue
			if bool(u.get("advisor", false)):
				advisors += int(u.get("normal", 0))
			else:
				forces.normal += int(u.get("normal", 0))
				forces.elite += int(u.get("elite", 0))
		var parts := PackedStringArray()
		if forces.normal + forces.elite > 0:
			parts.append(force_text(faction, forces))
		if advisors > 0:
			parts.append("%d %s" % [advisors, "advisor" if advisors == 1 else "advisors"])
		if not parts.is_empty():
			board.append("%s: %s" % [t.get("name", "?"), ", ".join(parts)])
	var out := _leaders(players, p, faction, viewer)
	out.merge({
		"spice": spice, "hand": hand,
		"ally": str(p.get("ally", "")),
		"reserve": force_text(faction, p.get("reserve", {})),
		"tanks": force_text(faction, p.get("destroyed", {})),
		"board": board,
		"captives": p.get("captured_leaders", []).size(),
	})
	return out

## "12 forces", "12 forces (3 Fedaykin)" or "none".
static func force_text(faction: String, f: Dictionary) -> String:
	var elite := int(f.get("elite", 0))
	var total := int(f.get("normal", 0)) + elite
	if total == 0:
		return "none"
	var text := "%d %s" % [total, "force" if total == 1 else "forces"]
	return text + (" (%d %s)" % [elite, ELITES.get(faction, "elite")] if elite > 0 else "")

# Leaders, strongest first: [{name, power, dead, note}], and how many are out
# of sight. Which leader the Harkonnen captured, or killed in secret, is known
# only to them and its owner: anyone else is told how many, not which.
static func _leaders(players: Array, p: Dictionary, faction: String, viewer: int) -> Dictionary:
	var knows := viewer == SEES_ALL
	if viewer >= 0 and viewer < players.size():
		knows = str(players[viewer].get("faction_name", "")) in [faction, "Harkonnen"]
	var captured := {}
	for other in players:
		for l in other.get("captured_leaders", []):
			captured[str(l.get("name", ""))] = true
	var dead := {}
	var secret_dead := {}
	for l in p.get("leaders_dead", []):
		(secret_dead if bool(l.get("face_down", false)) else dead)[str(l.get("name", ""))] = true
	var leaders := []
	var held := 0
	var killed := 0
	for name in GameData.leader_names():
		if GameData.leader_faction(name) != faction:
			continue
		var l := {"name": name, "power": GameData.leader_power(name), "dead": dead.has(name), "note": ""}
		if captured.has(name):
			held += 1
			if knows:
				l.note = "Captured by the Harkonnen"
		elif secret_dead.has(name):
			killed += 1
			if knows:
				l.dead = true
				l.note = "Killed in secret by the Harkonnen"
		leaders.append(l)
	leaders.sort_custom(func(a, b): return a.power > b.power)
	var hidden := PackedStringArray()
	if held > 0:
		hidden.append("%d captured by the Harkonnen" % held)
	if killed > 0:
		hidden.append("%d killed by them in secret" % killed)
	var note := ", ".join(hidden)
	if not note.is_empty() and not knows:
		note += " (only they and the %s know which)" % faction
	return {"leaders": leaders, "leaders_note": note}

static func _prefix(faction: String) -> String:
	return ("Guild" if faction == "Spacing Guild" else faction) + ": "

static func _sentence(text: String) -> String:
	return text.substr(0, 1).to_upper() + text.substr(1)

static func _rule(key: String) -> Dictionary:
	for r in GameRules.rules():
		if str(r.key) == key:
			return r
	return {}

static func _load() -> void:
	if _factions.is_empty():
		var parsed = JSON.parse_string(FileAccess.get_file_as_string(PATH))
		if parsed is Dictionary:
			_factions = parsed
