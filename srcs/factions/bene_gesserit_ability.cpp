#include "factions/bene_gesserit_ability.hpp"
#include "player.hpp"
#include "phases/phase_context.hpp"
#include "logger/event_logger.hpp"
#include "events/event.hpp"
#include "settings.hpp"
#include "map.hpp"
#include "interaction/interaction_adapter.hpp"
#include <iostream>
#include <vector>
#include <algorithm>
#include <cctype>

std::string BeneGesseritAbility::getFactionName() const { return "Bene Gesserit"; }

void BeneGesseritAbility::setupAtStart(Player* player) {
	if (player == nullptr) return;
	player->setSpice(5);
	player->setUnitsReserve(20);   // one of them starts on the board
	player->setEliteUnitsReserve(0);
}

void BeneGesseritAbility::placeStartingForces(PhaseContext& ctx) {
	int beneIndex = -1;
	for (size_t i = 0; i < ctx.players.size(); ++i) {
		FactionAbility* ability = ctx.players[i]->getFactionAbility();
		if (ability && ability->getFactionName() == "Bene Gesserit") {
			beneIndex = static_cast<int>(i);
			break;
		}
	}

	if (beneIndex < 0) return;

	Player* bene = ctx.players[beneIndex];
	if (bene->getUnitsReserve() <= 0) {
		choosePrediction(ctx, beneIndex);
		return;
	}

	if (ctx.featureSettings.beneGesseritAdvisors) {
		std::string chosenTerritory;
		const auto& territories = ctx.map.getTerritories();

		if (ctx.adapterFor(beneIndex)) {
			std::vector<std::string> options;
			for (const auto& terr : territories) {
				if (ctx.map.canAddFactionToTerritory(terr.name, beneIndex)) {
					options.push_back(terr.name);
				}
			}
			DecisionRequest req;
			req.kind = "select";
			req.actor_index = beneIndex;
			req.topic = "setup.advisor";
			req.prompt = "Choose the territory where you start with 1 force. It is a peaceful advisor where another faction has forces, and a fighter where nobody does.";
			req.options = options;
			auto resp = ctx.adapter->requestDecision(req);
			if (resp && resp->valid && !resp->payload_json.empty()) {
				chosenTerritory = resp->payload_json;
			}
		} else {
			for (const auto& terr : territories) {
				if (ctx.map.canAddFactionToTerritory(terr.name, beneIndex) &&
					ctx.map.countFactionsInTerritory(terr.name) == 0) {
					chosenTerritory = terr.name;
					break;
				}
			}

			if (chosenTerritory.empty()) {
				for (const auto& terr : territories) {
					if (ctx.map.canAddFactionToTerritory(terr.name, beneIndex)) {
						chosenTerritory = terr.name;
						break;
					}
				}
			}
		}

		if (!chosenTerritory.empty()) {
			bool aloneBeforePlacement = (ctx.map.countFactionsInTerritory(chosenTerritory) == 0);
			ctx.map.addUnitsToTerritory(chosenTerritory, beneIndex, 1, 0, -1, !aloneBeforePlacement);
			bene->deployUnits(1);

			if (ctx.logger) {
				if (aloneBeforePlacement) {
					ctx.logger->logDebug("[Bene Gesserit][Advanced] Starting advisor placed in " + chosenTerritory +
						" and flips to fighter (territory was empty)");
				} else {
					ctx.logger->logDebug("[Bene Gesserit][Advanced] Starting peaceful advisor placed in " + chosenTerritory);
				}
			}
		}
	} else {
		ctx.map.addUnitsToTerritory("Polar Sink", beneIndex, 1, 0, -1);
		bene->deployUnits(1);

		if (ctx.logger) {
			ctx.logger->logDebug("[Bene Gesserit] Starts with 1 force in Polar Sink, 19 in reserves, and 5 spice");
		}
	}

	choosePrediction(ctx, beneIndex);
}

int BeneGesseritAbility::getFreeRevivalsPerTurn() const {
	return 1;
}

bool BeneGesseritAbility::alwaysReceivesCharity() const {
	return true;
}

bool BeneGesseritAbility::canUseWorthlessAsKarama() const {
	return true;
}

void BeneGesseritAbility::beginTurn(int turnNumber) {
	if (lockedTurn != turnNumber) {
		lockedTurn = turnNumber;
		lockedAdvisorTerritories.clear();
	}
}

bool BeneGesseritAbility::canFlipAdvisorsToFightersThisTurn(PhaseContext& ctx, const std::string& territoryName) const {
	if (lockedTurn != ctx.turnNumber || lockedAdvisorTerritories.count(territoryName) == 0) {
		return true;
	}

	const territory* terr = ctx.map.getTerritory(territoryName);
	if (!terr) return false;

	for (const auto& stack : terr->unitsPresent) {
		if (!stack.advisor && (stack.normal_units > 0 || stack.elite_units > 0)) {
			return false;
		}
	}
	return true;
}

int BeneGesseritAbility::flipAdvisorsToFighters(PhaseContext& ctx, const std::string& territoryName) {
	if (!canFlipAdvisorsToFightersThisTurn(ctx, territoryName)) {
		if (ctx.logger) {
			ctx.logger->logDebug("[Bene Gesserit] Advisors in " + territoryName +
				" cannot flip this turn while other forces remain.");
		}
		return 0;
	}

	int beneIndex = -1;
	for (size_t i = 0; i < ctx.players.size(); ++i) {
		FactionAbility* ability = ctx.players[i]->getFactionAbility();
		if (ability && ability->getFactionName() == "Bene Gesserit") {
			beneIndex = static_cast<int>(i);
			break;
		}
	}
	if (beneIndex < 0) return 0;
	// As fighters they count towards a stronghold's two factions.
	if (ctx.map.strongholdFull(territoryName, beneIndex)) return 0;

	int flipped = ctx.map.flipAdvisorsToFighters(territoryName, beneIndex);
	if (flipped > 0) {
		ctx.announce(EventType::FACTION_ABILITY_USED,
			"Bene Gesserit flip " + std::to_string(flipped) + " advisors to fighters in " + territoryName,
			"Bene Gesserit", territoryName);
	}
	return flipped;
}

int BeneGesseritAbility::flipFightersToAdvisors(PhaseContext& ctx, const std::string& territoryName) {
	int beneIndex = -1;
	for (size_t i = 0; i < ctx.players.size(); ++i) {
		FactionAbility* ability = ctx.players[i]->getFactionAbility();
		if (ability && ability->getFactionName() == "Bene Gesserit") {
			beneIndex = static_cast<int>(i);
			break;
		}
	}
	if (beneIndex < 0) return 0;

	int flipped = ctx.map.flipFightersToAdvisors(territoryName, beneIndex);
	if (flipped > 0) {
		ctx.announce(EventType::FACTION_ABILITY_USED,
			"Bene Gesserit flip " + std::to_string(flipped) + " fighters to advisors in " + territoryName,
			"Bene Gesserit", territoryName);
	}
	return flipped;
}

void BeneGesseritAbility::onOtherFactionShipped(PhaseContext& ctx, int shippingFactionIndex, int amount,
	const std::string& destinationTerritory, bool fromOffPlanet) {
	(void)amount;
	if (shippingFactionIndex < 0 || shippingFactionIndex >= static_cast<int>(ctx.players.size())) {
		return;
	}
	if (!fromOffPlanet) return;

	beginTurn(ctx.turnNumber);

	int beneIndex = -1;
	for (size_t i = 0; i < ctx.players.size(); ++i) {
		FactionAbility* ability = ctx.players[i]->getFactionAbility();
		if (ability && ability->getFactionName() == "Bene Gesserit") {
			beneIndex = static_cast<int>(i);
			break;
		}
	}

	if (beneIndex < 0 || shippingFactionIndex == beneIndex) {
		return;
	}

	Player* bene = ctx.players[beneIndex];
	if (bene->getUnitsReserve() <= 0) {
		return;
	}

	// Basic game: the free force is a fighter, and goes to the Polar Sink.
	if (!ctx.featureSettings.beneGesseritAdvisors) {
		const std::string sink = "Polar Sink";
		if (!ctx.askYesNo(beneIndex, "ship.free_force",
				"[Bene Gesserit] Spiritual Advisors: ship 1 force to the Polar Sink for free?", true, {{"territory", sink}})) {
			return;
		}
		ctx.map.addUnitsToTerritory(sink, beneIndex, 1, 0, -1);
		bene->deployUnits(1);
		if (ctx.logger) {
			Event e(EventType::UNITS_SHIPPED, "Bene Gesserit send 1 force to the Polar Sink (Spiritual Advisors)",
				ctx.turnNumber, "SHIP_AND_MOVE");
			e.playerFaction = "Bene Gesserit";
			e.territory = sink;
			e.unitCount = 1;
			e.details = {{"free_advisor", "1"}};   // not their own shipment
			ctx.logger->logEvent(e);
		}
		return;
	}

	// Not where an ally has forces, nor beside their own fighters (a territory
	// holds only one kind of Bene Gesserit force).
	if (!ctx.map.canAddAdvisorToTerritory(destinationTerritory, beneIndex) ||
		ctx.map.getCombatUnitsInTerritory(destinationTerritory, beneIndex) > 0) {
		return;
	}

	bool shipAdvisor = true;
	if (ctx.adapterFor(beneIndex)) {
		DecisionRequest req;
		req.kind = "yn";
		req.actor_index = beneIndex;
		req.topic = "ship.free_force";
		req.context = {{"territory", destinationTerritory}};
		req.prompt = "[Bene Gesserit] Spiritual Advisors: ship 1 advisor to " +
			destinationTerritory + " for free?";
		auto resp = ctx.adapter->requestDecision(req);
		shipAdvisor = resp && resp->valid && resp->payload_json == "y";
	}

	if (!shipAdvisor) return;

	ctx.map.addUnitsToTerritory(destinationTerritory, beneIndex, 1, 0, -1, true);
	bene->deployUnits(1);
	lockedAdvisorTerritories.insert(destinationTerritory);
	lockedTurn = ctx.turnNumber;

	if (ctx.logger) {
		Event e(EventType::UNITS_SHIPPED,
			"Bene Gesserit send 1 advisor to " + destinationTerritory + " (Spiritual Advisors)",
			ctx.turnNumber, "SHIP_AND_MOVE");
		e.playerFaction = "Bene Gesserit";
		e.territory = destinationTerritory;
		e.unitCount = 1;
		e.details = {{"free_advisor", "1"}};   // not their own shipment
		e.spiceValue = 0;
		ctx.logger->logEvent(e);
	}
}

bool BeneGesseritAbility::hasPrediction() const {
	return predictionSet;
}

bool BeneGesseritAbility::predictionMatches(const std::string& winningFaction, int turnNumber) const {
	return predictionSet && predictedFaction == winningFaction && predictedTurn == turnNumber;
}

const std::string& BeneGesseritAbility::getPredictedFaction() const {
	return predictedFaction;
}

int BeneGesseritAbility::getPredictedTurn() const {
	return predictedTurn;
}

void BeneGesseritAbility::choosePrediction(PhaseContext& ctx, int beneIndex) {
	if (predictionSet) return;

	std::vector<int> candidates;
	for (size_t i = 0; i < ctx.players.size(); ++i) {
		if (static_cast<int>(i) == beneIndex) continue;
		candidates.push_back(static_cast<int>(i));
	}
	if (candidates.empty()) return;

	int factionPick = candidates[0];
	int turnPick = std::min(5, MAX_TURNS);

	if (ctx.adapterFor(beneIndex)) {
		std::vector<std::string> factionOptions;
		for (int c : candidates) {
			factionOptions.push_back(ctx.players[c]->getFactionName());
		}
		DecisionRequest fReq;
		fReq.kind = "select";
		fReq.actor_index = beneIndex;
		fReq.topic = "setup.prediction_faction";
		fReq.prompt = "Make your secret prediction: which faction will win? If you are right about the faction and the turn, you win instead.";
		fReq.options = factionOptions;
		auto fResp = ctx.adapter->requestDecision(fReq);
		if (fResp && fResp->valid) {
			for (size_t i = 0; i < factionOptions.size(); ++i) {
				if (factionOptions[i] == fResp->payload_json) {
					factionPick = candidates[i];
					break;
				}
			}
		}

		DecisionRequest tReq;
		tReq.kind = "int";
		tReq.actor_index = beneIndex;
		tReq.topic = "setup.prediction_turn";
		tReq.prompt = "On which turn will " + ctx.players[factionPick]->getFactionName() + " win (1-" + std::to_string(MAX_TURNS) + ")?";
		tReq.int_min = 1;
		tReq.int_max = MAX_TURNS;
		auto tResp = ctx.adapter->requestDecision(tReq);
		if (tResp && tResp->valid) {
			try { turnPick = std::stoi(tResp->payload_json); } catch (...) {}
		}
	}

	predictedFaction = ctx.players[factionPick]->getFactionName();
	predictedTurn = turnPick;
	predictionSet = true;

	ctx.announceSecret(EventType::FACTION_ABILITY_USED, "Bene Gesserit make a secret prediction",
		"Bene Gesserit predict " + predictedFaction + " wins on turn " + std::to_string(predictedTurn),
		{ctx.playerOf("Bene Gesserit")}, "Bene Gesserit");
}
