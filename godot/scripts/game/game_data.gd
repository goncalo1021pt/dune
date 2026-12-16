extends RefCounted

# Static game data for the UI: treachery card types and rules text, and which
# faction each leader belongs to. The snapshot only names cards and leaders.
#
# Source of truth is the engine's includes/Docs/*.csv; godot/data/ holds
# copies (res:// can't reach outside the project). tests/game_data_test.gd
# fails if a copy drifts from the engine's file.
#
#   const GameData := preload("res://scripts/game/game_data.gd")
#   GameData.card("Lasgun")    -> {name, type, kind, description}
#   GameData.leader_faction("Feyd-Rautha")  -> "Harkonnen"

const CARDS_CSV := "res://data/treachery_cards.csv"
const LEADERS_CSV := "res://data/leaders.csv"

## Card kind -> tile colour (styled tiles when a skin has no card art).
const KIND_COLORS := {
	"weapon": Color("#9b3a2b"),
	"defense": Color("#2f5d8a"),
	"special": Color("#6a4c93"),
	"worthless": Color("#5a5650"),
	"other": Color("#4a5a3a"),
}

static var _cards: Dictionary = {}
static var _leaders: Dictionary = {}

## {name, type (as written in the CSV), kind (weapon/defense/special/
## worthless/other), description}. Unknown cards get kind "other".
static func card(card_name: String) -> Dictionary:
	_load()
	if _cards.has(card_name):
		return _cards[card_name]
	return {"name": card_name, "type": "", "kind": "other", "description": ""}

static func card_names() -> Array:
	_load()
	return _cards.keys()

## Every leader that fights (the faction heads, power "Special", don't).
static func leader_names() -> Array:
	_load()
	return _leaders.keys().filter(func(n): return leader_power(n) > 0)

## The faction a leader belongs to, or "" if unknown.
static func leader_faction(leader_name: String) -> String:
	_load()
	return str(_leaders.get(leader_name, {}).get("faction", ""))

## A leader's power (0 if unknown or not a number, e.g. Paul Muad'Dib).
static func leader_power(leader_name: String) -> int:
	_load()
	var p := str(_leaders.get(leader_name, {}).get("power", ""))
	return int(p) if p.is_valid_int() else 0

static func kind_color(kind: String) -> Color:
	return KIND_COLORS.get(kind, KIND_COLORS.other)

static func kind_of(type_text: String) -> String:
	var t := type_text.to_lower()
	if t.begins_with("weapon"):
		return "weapon"
	if t.begins_with("defense"):
		return "defense"
	if t.contains("worthless"):
		return "worthless"
	if t.begins_with("special"):
		return "special"
	return "other"

static func _load() -> void:
	if not _cards.is_empty():
		return
	for row in _read_csv(CARDS_CSV):
		var n := str(row.get("Name", ""))
		if n.is_empty() or _cards.has(n):
			continue
		_cards[n] = {
			"name": n,
			"type": str(row.get("Type", "")),
			"kind": kind_of(str(row.get("Type", ""))),
			"description": str(row.get("Description", "")),
		}
	for row in _read_csv(LEADERS_CSV):
		_leaders[str(row.get("Name", ""))] = {"faction": str(row.get("Faction", "")), "power": str(row.get("Power", ""))}

# CSV with a header row; handles quoted fields with commas (descriptions).
static func _read_csv(path: String) -> Array:
	var out := []
	var f := FileAccess.open(path, FileAccess.READ)
	if f == null:
		push_warning("GameData: can't read %s" % path)
		return out
	var header := f.get_csv_line()
	while not f.eof_reached():
		var line := f.get_csv_line()
		if line.size() < header.size():
			continue
		var row := {}
		for i in header.size():
			row[header[i]] = line[i]
		out.append(row)
	return out
