#include "logger/console_event_logger.hpp"
#include <iomanip>

ConsoleEventLogger::ConsoleEventLogger() {
}

std::string ConsoleEventLogger::eventTypeToString(EventType type) const {
	switch (type) {
		case EventType::GAME_INITIALIZED: return "GAME_INITIALIZED";
		case EventType::GAME_ENDED: return "GAME_ENDED";
		case EventType::TURN_STARTED: return "TURN_STARTED";
		case EventType::TURN_ENDED: return "TURN_ENDED";
		case EventType::PHASE_STARTED: return "PHASE_STARTED";
		case EventType::PHASE_ENDED: return "PHASE_ENDED";
		case EventType::PLAYER_INITIALIZED: return "PLAYER_INITIALIZED";
		case EventType::FACTION_TURN_ORDER_CALCULATED: return "FACTION_TURN_ORDER_CALCULATED";
		case EventType::UNITS_SHIPPED: return "UNITS_SHIPPED";
		case EventType::UNITS_MOVED: return "UNITS_MOVED";
		case EventType::UNITS_BATTLING: return "UNITS_BATTLING";
		case EventType::UNITS_KILLED: return "UNITS_KILLED";
		case EventType::LEADER_KILLED: return "LEADER_KILLED";
		case EventType::LEADER_REVIVED: return "LEADER_REVIVED";
		case EventType::BATTLE_STARTED: return "BATTLE_STARTED";
		case EventType::BATTLE_RESOLVED: return "BATTLE_RESOLVED";
		case EventType::BATTLE_LEADER_SELECTED: return "BATTLE_LEADER_SELECTED";
		case EventType::BATTLE_WHEEL_SELECTED: return "BATTLE_WHEEL_SELECTED";
		case EventType::BATTLE_VALUE_CALCULATED: return "BATTLE_VALUE_CALCULATED";
		case EventType::BATTLE_WINNER_DETERMINED: return "BATTLE_WINNER_DETERMINED";
		case EventType::TRAITOR_REVEALED: return "TRAITOR_REVEALED";
		case EventType::BATTLE_PLANS_REVEALED: return "BATTLE_PLANS_REVEALED";
		case EventType::PLAYER_PASSED: return "PLAYER_PASSED";
		case EventType::CARD_WON: return "CARD_WON";
		case EventType::TREACHERY_CARD_PLAYED: return "TREACHERY_CARD_PLAYED";
		case EventType::FORCES_PLACED: return "FORCES_PLACED";
		case EventType::FORCES_REVIVED: return "FORCES_REVIVED";
		case EventType::WORM_APPEARED: return "WORM_APPEARED";
		case EventType::FACTION_ABILITY_USED: return "FACTION_ABILITY_USED";
		case EventType::PLAYER_DEAL: return "PLAYER_DEAL";
		case EventType::STRONGHOLDS_COUNTED: return "STRONGHOLDS_COUNTED";
		case EventType::NEXUS: return "NEXUS";
		case EventType::ALLIANCE_FORMED: return "ALLIANCE_FORMED";
		case EventType::ALLIANCE_BROKEN: return "ALLIANCE_BROKEN";
		case EventType::SPICE_COLLECTED: return "SPICE_COLLECTED";
		case EventType::SPICE_BLOWN: return "SPICE_BLOWN";
		case EventType::SPICE_SPENT: return "SPICE_SPENT";
		case EventType::SPICE_CHARITY: return "SPICE_CHARITY";
		case EventType::STORM_PLACED: return "STORM_PLACED";
		case EventType::STORM_MOVED: return "STORM_MOVED";
		case EventType::BIDDING_STARTED: return "BIDDING_STARTED";
		case EventType::BIDDING_ENDED: return "BIDDING_ENDED";
		case EventType::BID_PLACED: return "BID_PLACED";
		case EventType::REACTION_WINDOW_OPENED: return "REACTION_WINDOW_OPENED";
		case EventType::REACTION_WINDOW_CLOSED: return "REACTION_WINDOW_CLOSED";
		case EventType::DEBUG_INFO: return "DEBUG_INFO";
		case EventType::ERROR_EVENT: return "ERROR_EVENT";
		default: return "UNKNOWN";
	}
}

void ConsoleEventLogger::displayEvent(const Event& event) {
	std::cout << "  [T" << event.turnNumber << " " << event.currentPhase << "] ";
	std::cout << eventTypeToString(event.type) << ": " << event.message;
	
	if (!event.playerFaction.empty()) {
		std::cout << " (" << event.playerFaction;
		if (!event.territory.empty()) {
			std::cout << " @ " << event.territory;
		}
		if (event.unitCount > 0) {
			std::cout << ", " << event.unitCount << " units";
		}
		if (event.spiceValue > 0) {
			std::cout << ", " << event.spiceValue << " spice";
		}
		if (event.leaderPower > 0) {
			std::cout << ", leader power " << event.leaderPower;
		}
		std::cout << ")";
	}
	// The CLI sees everything: show what only some players know, too.
	if (!event.knownBy.empty()) {
		std::cout << "  [secret to";
		for (int k : event.knownBy) std::cout << " " << k;
		std::cout << ": " << event.privateMessage << "]";
	}
	std::cout << std::endl;
}

void ConsoleEventLogger::logEvent(const Event& event) {
	displayEvent(event);
}

void ConsoleEventLogger::logError(const std::string& message) {
	std::cout << "  [ERROR] " << message << std::endl;
}

void ConsoleEventLogger::logDebug(const std::string& message) {
	std::cout << "  [DEBUG] " << message << std::endl;
}
