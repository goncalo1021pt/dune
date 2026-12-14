extends RefCounted

# The rules a game is played with (#122), as the engine lists them
# (DuneSession.rules_catalog(): every rule's key, group, name, description,
# whether it is implemented yet, and the Basic and Advanced presets).
# Game Setup builds its switches from this; the game passes the chosen values
# to DuneSession.create_config().

const PRESETS := ["basic", "advanced", "custom"]
const PRESET_NAMES := {"basic": "Basic", "advanced": "Advanced", "custom": "Custom"}
const GROUP_NAMES := {
	"advanced": "Advanced game",
	"factions": "Advanced faction advantages",
	"alliances": "Alliances",
	"table": "Table rules (variants)",
	"house": "House rules",
}

static var _catalog: Dictionary = {}

## {"rules": [...], "presets": {"basic": {...}, "advanced": {...}}}
static func catalog() -> Dictionary:
	if _catalog.is_empty():
		var parsed = JSON.parse_string(DuneSession.rules_catalog())
		if parsed is Dictionary:
			_catalog = parsed
	return _catalog

static func rules() -> Array:
	return catalog().get("rules", [])

## The values of a preset ("basic" / "advanced"); {} for anything else.
static func preset_values(preset: String) -> Dictionary:
	var out: Dictionary = catalog().get("presets", {}).get(preset, {}).duplicate()
	for key in out:
		if out[key] is float:
			out[key] = int(out[key])   # JSON numbers parse as floats
	return out

## Every rule's value: `values` on top of the Basic game, numbers as ints
## (JSON and ConfigFile hand back floats).
static func complete(values: Dictionary) -> Dictionary:
	var out := preset_values("basic")
	for key in out:
		if values.has(key):
			var v = values[key]
			out[key] = bool(v) if out[key] is bool else int(v)
	return out

## "basic", "advanced" or "custom" for a set of values.
static func preset_of(values: Dictionary) -> String:
	var full := complete(values)
	for preset in ["basic", "advanced"]:
		if complete(preset_values(preset)) == full:
			return preset
	return "custom"

static func preset_name(preset: String) -> String:
	return PRESET_NAMES.get(preset, preset.capitalize())

static func group_name(group: String) -> String:
	return GROUP_NAMES.get(group, group.capitalize())
