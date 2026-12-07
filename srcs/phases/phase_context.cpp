#include "phases/phase_context.hpp"
#include "player.hpp"
#include "game.hpp"
#include "events/event.hpp"
#include "logger/event_logger.hpp"

namespace {
const char* phaseLabel(gamePhase p) {
	switch (p) {
		case gamePhase::STORM:            return "STORM";
		case gamePhase::SPICE_BLOW:       return "SPICE_BLOW";
		case gamePhase::CHOAM_CHARITY:    return "CHOAM_CHARITY";
		case gamePhase::BIDDING:          return "BIDDING";
		case gamePhase::REVIVAL:          return "REVIVAL";
		case gamePhase::SHIP_AND_MOVE:    return "SHIP_AND_MOVE";
		case gamePhase::BATTLE:           return "BATTLE";
		case gamePhase::SPICE_COLLECTION: return "SPICE_COLLECTION";
		case gamePhase::MENTAT_PAUSE:     return "MENTAT_PAUSE";
		case gamePhase::COUNT:            break;
	}
	return "";
}
} // namespace

void PhaseContext::announce(EventType type, const std::string& message, const std::string& faction,
	const std::string& territory, const std::map<std::string, std::string>& details) const {
	if (!logger) return;
	// Setup (turn 0) has no phase yet.
	Event e(type, message, turnNumber, turnNumber > 0 ? phaseLabel(currentPhase) : "SETUP");
	e.playerFaction = faction;
	e.territory = territory;
	e.details = details;
	logger->logEvent(e);
}

FactionAbility* PhaseContext::getAbility(int playerIndex) const {
	if (playerIndex >= 0 && playerIndex < (int)players.size() && players[playerIndex])
		return players[playerIndex]->getFactionAbility();
	return nullptr;
}
