#include "phases/phase_context.hpp"
#include "player.hpp"
#include <algorithm>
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

void PhaseContext::announceSecret(EventType type, const std::string& publicMessage,
	const std::string& privateMessage, const std::vector<int>& knownBy, const std::string& faction,
	const std::string& territory, const std::map<std::string, std::string>& details) const {
	if (!logger) return;
	Event e(type, publicMessage, turnNumber, turnNumber > 0 ? phaseLabel(currentPhase) : "SETUP");
	e.playerFaction = faction;
	e.territory = territory;
	e.details = details;
	e.privateMessage = privateMessage;
	for (int i : knownBy) {   // sorted, no duplicates, valid seats only
		if (i >= 0 && i < playerCount && std::find(e.knownBy.begin(), e.knownBy.end(), i) == e.knownBy.end()) {
			e.knownBy.push_back(i);
		}
	}
	std::sort(e.knownBy.begin(), e.knownBy.end());
	logger->logEvent(e);
}

int PhaseContext::playerOf(const std::string& factionName) const {
	for (int i = 0; i < playerCount; ++i) {
		if (players[i] && players[i]->getFactionName() == factionName) return i;
	}
	return -1;
}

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
