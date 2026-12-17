#include "phases/phase_context.hpp"
#include "player.hpp"
#include "cards/treachery_deck.hpp"
#include <algorithm>
#include "game.hpp"
#include "events/event.hpp"
#include "logger/event_logger.hpp"
#include "interaction/interaction_adapter.hpp"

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
	const std::string& territory, const std::map<std::string, std::string>& details,
	const std::map<std::string, std::string>& privateDetails) const {
	if (!logger) return;
	Event e(type, publicMessage, turnNumber, turnNumber > 0 ? phaseLabel(currentPhase) : "SETUP");
	e.playerFaction = faction;
	e.territory = territory;
	e.details = details;
	e.privateMessage = privateMessage;
	e.privateDetails = privateDetails;
	for (int i : knownBy) {   // sorted, no duplicates, valid seats only
		if (i >= 0 && i < playerCount && std::find(e.knownBy.begin(), e.knownBy.end(), i) == e.knownBy.end()) {
			e.knownBy.push_back(i);
		}
	}
	std::sort(e.knownBy.begin(), e.knownBy.end());
	logger->logEvent(e);
}

bool PhaseContext::askYesNo(int playerIndex, const std::string& topic, const std::string& prompt,
	bool aiAnswer, const std::map<std::string, std::string>& context) const {
	IInteractionAdapter* a = adapterFor(playerIndex);
	if (!a) return aiAnswer;
	DecisionRequest req;
	req.kind = "yn";
	req.actor_index = playerIndex;
	req.topic = topic;
	req.prompt = prompt;
	req.context = context;
	auto resp = a->requestDecision(req);
	return resp && resp->valid && resp->payload_json == "y";
}

int PhaseContext::askNumber(int playerIndex, const std::string& topic, const std::string& prompt,
	int min, int max, int aiAnswer, const std::map<std::string, std::string>& context) const {
	IInteractionAdapter* a = adapterFor(playerIndex);
	if (!a) return std::clamp(aiAnswer, min, max);
	DecisionRequest req;
	req.kind = "int";
	req.actor_index = playerIndex;
	req.topic = topic;
	req.prompt = prompt;
	req.int_min = min;
	req.int_max = max;
	req.context = context;
	auto resp = a->requestDecision(req);
	int n = min;
	if (resp && resp->valid) {
		try { n = std::stoi(resp->payload_json); } catch (...) { n = min; }
	}
	return std::clamp(n, min, max);
}

int PhaseContext::askChoice(int playerIndex, const std::string& topic, const std::string& prompt,
	const std::vector<std::string>& options, int aiIndex, const std::map<std::string, std::string>& context) const {
	if (options.empty()) return -1;
	const int last = static_cast<int>(options.size()) - 1;
	IInteractionAdapter* a = adapterFor(playerIndex);
	if (!a) return std::clamp(aiIndex, 0, last);
	DecisionRequest req;
	req.kind = "select";
	req.actor_index = playerIndex;
	req.topic = topic;
	req.prompt = prompt;
	req.options = options;
	req.context = context;
	auto resp = a->requestDecision(req);
	if (resp && resp->valid) {
		for (int i = 0; i <= last; ++i) {
			if (options[i] == resp->payload_json) return i;
		}
	}
	return std::clamp(aiIndex, 0, last);
}

void PhaseContext::discardCard(Player* player, const std::string& card) const {
	const auto& hand = player->getTreacheryCards();
	if (std::find(hand.begin(), hand.end(), card) == hand.end()) return;
	const std::string name = card;   // `card` may live in the hand
	player->removeTreacheryCard(name);
	treacheryDeck.discard(name);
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
