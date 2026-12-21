extends RefCounted

# How long each moment of the game stays on screen (#152), in seconds at
# Normal speed. Every duration is in this file, so tuning the feel of the game
# means changing numbers here. The "game/speed" setting scales them all.

const SECONDS := {
	"TURN_STARTED": 1.6,
	"PHASE_STARTED": 1.5,
	# Setup
	"FORCES_PLACED": 1.0,
	# Storm and spice
	"STORM_PLACED": 2.2,
	"STORM_MOVED": 2.8,
	"FACTION_TURN_ORDER_CALCULATED": 2.2,
	"WORM_APPEARED": 1.4,
	"SPICE_BLOWN": 1.6,
	"SPICE_CHARITY": 1.2,
	"UNITS_KILLED": 2.0,
	"NEXUS": 1.8,
	"ALLIANCE_FORMED": 2.0,
	"ALLIANCE_BROKEN": 1.8,
	# Bidding
	"BIDDING_STARTED": 1.0,
	"BID_PLACED": 1.0,
	"CARD_WON": 2.0,
	"PLAYER_PASSED": 0.7,
	# Shipping and moving
	"UNITS_SHIPPED": 1.9,
	"UNITS_MOVED": 1.9,
	# Revival, collection and the Mentat Pause
	"FORCES_REVIVED": 1.2,
	"LEADER_REVIVED": 1.6,
	"SPICE_COLLECTED": 1.2,
	"STRONGHOLDS_COUNTED": 3.0,
	# Battles
	"BATTLE_STARTED": 2.0,
	"BATTLE_PLANS_REVEALED": 3.5,
	"TRAITOR_REVEALED": 3.0,
	"BATTLE_RESOLVED": 3.5,
	# Cards and powers: rare, and they change what happens next
	"TREACHERY_CARD_PLAYED": 2.4,
	"FACTION_ABILITY_USED": 1.6,
	"GAME_ENDED": 2.0,
}
const DEFAULT_SECONDS := 1.1
## Dealing cards and traitors at setup: one line per faction.
const SETUP_SECONDS := 0.6
## The table at the start of the game: who plays.
const SETUP_TABLE := 2.5
## A card or dial turned up, before what it does to the board.
const TURN_UP := 1.5
## You know what you just did: your own actions stay less long.
const OWN_ACTION := 0.6

## The "game/speed" setting: [value, label, how much faster than Normal].
const SPEEDS := [["slow", "Relaxed", 0.65], ["normal", "Normal", 1.0], ["fast", "Fast", 2.0], ["instant", "Instant", INF]]

## The "game/reaction_time" setting: [seconds, label]; 0 = wait for an answer.
const REACTION_TIMES := [[3, "Short (3 s)"], [6, "Normal (6 s)"], [12, "Long (12 s)"], [0, "No limit"]]

## Seconds an event stays on screen at Normal speed. `you` is your faction in
## Play mode ("" otherwise).
static func seconds(ev: Dictionary, you: String) -> float:
	var type := str(ev.get("type", ""))
	var s: float = SECONDS.get(type, DEFAULT_SECONDS)
	if type == "BATTLE_RESOLVED" and ev.get("details", {}).is_empty():
		s = DEFAULT_SECONDS   # what follows a battle: cards kept, leaders captured
	if str(ev.get("phase", "")) == "SETUP" and type != "FORCES_PLACED":
		s = SETUP_SECONDS
	if not you.is_empty() and str(ev.get("player_faction", "")) == you:
		s *= OWN_ACTION
	return s

static func speed(value: String) -> float:
	for s in SPEEDS:
		if s[0] == value:
			return s[2]
	return 1.0
