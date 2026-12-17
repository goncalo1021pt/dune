#pragma once

#include <map>
#include <vector>
#include <string>
#include <sstream>

// Event types for the game engine
enum class EventType {
	// Game lifecycle
	GAME_INITIALIZED,
	GAME_ENDED,
	
	// Turn management
	TURN_STARTED,
	TURN_ENDED,
	
	// Phase management
	PHASE_STARTED,
	PHASE_ENDED,
	
	// Player/Faction events
	PLAYER_INITIALIZED,
	FACTION_TURN_ORDER_CALCULATED,
	
	// Territory and unit management
	UNITS_SHIPPED,
	UNITS_MOVED,
	UNITS_BATTLING,
	UNITS_KILLED,
	LEADER_KILLED,
	LEADER_REVIVED,
	
	// Battle events
	BATTLE_STARTED,
	BATTLE_RESOLVED,
	BATTLE_LEADER_SELECTED,
	BATTLE_WHEEL_SELECTED,
	BATTLE_VALUE_CALCULATED,
	BATTLE_WINNER_DETERMINED,
	TRAITOR_REVEALED,               // a traitor card named the opponent's leader (#77)
	BATTLE_PLANS_REVEALED,          // both battle plans, once committed (#56)
	PLAYER_PASSED,                  // passes a bid, or neither ships nor moves
	CARD_WON,                       // wins an auction or draws a bonus card (face down: no name)
	TREACHERY_CARD_PLAYED,          // details: card, window (#58)
	FORCES_PLACED,                  // starting forces put on the board at setup
	FORCES_REVIVED,                 // forces back from the tanks
	WORM_APPEARED,                  // Shai-Hulud on the spice blow
	FACTION_ABILITY_USED,           // a public faction power (Voice, prescience question, ...)
	PLAYER_DEAL,                    // spice given or cards traded between players (#124)
	STRONGHOLDS_COUNTED,            // Mentat Pause: who holds which stronghold (#156)
	NEXUS,                          // Shai-Hulud after turn 1: alliances may be made and broken (#73)
	ALLIANCE_FORMED,                // details: a, b (faction names)
	ALLIANCE_BROKEN,                // details: a, b
	
	// Spice events
	SPICE_COLLECTED,
	SPICE_BLOWN,
	SPICE_SPENT,
	SPICE_CHARITY,
	
	// Storm events
	STORM_PLACED,
	STORM_MOVED,
	
	// Bidding events
	BIDDING_STARTED,
	BIDDING_ENDED,
	BID_PLACED,

	// Reaction events
	REACTION_WINDOW_OPENED,
	REACTION_WINDOW_CLOSED,

	// Debug/Info
	DEBUG_INFO,
	ERROR_EVENT
};

// Visibility tag — used by the multiplayer server to decide whether an event
// should be forwarded to a given client. Public events are visible to all
// players; private events are filtered to actorFactionIndex.
//
// All existing engine emit sites default to Public. Event sites that touch
// hidden information (treachery card draws, traitor cards, BG prediction,
// blind bids) should override visibility once the server-side filter lands.
enum class EventVisibility {
	Public,
	PrivateToActor,
};

// Game event structure
struct Event {
	EventType type;
	std::string message;
	int turnNumber;
	std::string currentPhase;

	// Optional context
	std::string playerFaction;
	std::string territory;
	int unitCount;
	int spiceValue;
	int leaderPower;

	// Structured extras for events a UI needs to read field by field (battle
	// participants, plans, results). Ordered map: serialization stays
	// deterministic. Serialized as "details" only when non-empty.
	std::map<std::string, std::string> details;

	// Per-player knowledge (#87). Players listed in knownBy (player indices)
	// see privateMessage instead of message; everyone else sees message. An
	// empty message means the event is private: only knownBy see it at all.
	// Example: "Harkonnen wins card 2 for 5 spice" for the table, "Harkonnen
	// wins Lasgun for 5 spice" for Harkonnen and Atreides (prescience).
	std::string privateMessage;
	std::vector<int> knownBy;
	// Structured facts of the secret, for a UI that shows it (#155), e.g.
	// {"card": "Lasgun"}. Only for knownBy, like privateMessage.
	std::map<std::string, std::string> privateDetails;

	// Multiplayer redaction. Defaults to Public; sites that emit hidden info
	// (private card draws, blind bids, BG prediction setup) should set
	// PrivateToActor and populate actorFactionIndex so the server-side
	// filter can route the event to the right client.
	EventVisibility visibility;
	int actorFactionIndex;

	Event()
		: type(EventType::DEBUG_INFO), message(""), turnNumber(0), currentPhase(""),
		  playerFaction(""), territory(""), unitCount(0), spiceValue(0), leaderPower(0),
		  visibility(EventVisibility::Public), actorFactionIndex(-1) {}

	Event(EventType eventType, const std::string& msg, int turn, const std::string& phase)
		: type(eventType), message(msg), turnNumber(turn), currentPhase(phase),
		  playerFaction(""), territory(""), unitCount(0), spiceValue(0), leaderPower(0),
		  visibility(EventVisibility::Public), actorFactionIndex(-1) {}

	// Helper method to create event with all fields
	static Event createWithContext(
		EventType eventType,
		const std::string& msg,
		int turn,
		const std::string& phase,
		const std::string& faction = "",
		const std::string& terr = "",
		int units = 0,
		int spice = 0,
		int power = 0
	) {
		Event e;
		e.type = eventType;
		e.message = msg;
		e.turnNumber = turn;
		e.currentPhase = phase;
		e.playerFaction = faction;
		e.territory = terr;
		e.unitCount = units;
		e.spiceValue = spice;
		e.leaderPower = power;
		return e;
	}
};
