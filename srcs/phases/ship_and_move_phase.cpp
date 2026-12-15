#include "phases/nexus.hpp"
#include "phases/ship_and_move_phase.hpp"
#include "game.hpp"
#include "map.hpp"
#include "player.hpp"
#include <iostream>
#include <algorithm>
#include <queue>
#include <set>
#include "cards/spice_deck.hpp"
#include "phases/spice_blow_phase.hpp"
#include "factions/bene_gesserit_ability.hpp"
#include "events/event.hpp"
#include "logger/event_logger.hpp"
#include "reactions/reaction_engine.hpp"
#include "interaction/interaction_adapter.hpp"
#include "reactions/reaction_engine.hpp"

namespace {

struct GuildSourceSelection {
	std::string territory;
	int sector;
	int normalAvailable;
	int eliteAvailable;
};

// Asks a number. `prompt` is the whole question ("How many forces to ship
// from Arrakeen?"): the host shows nothing else, so it must say what it asks.
bool readIntInRange(PhaseContext& ctx, int actor, int minValue, int maxValue, int& outValue,
	const std::string& prompt, const std::string& topic = "") {
	if (ctx.adapterFor(actor)) {
		DecisionRequest req;
		req.kind = "int";
		req.actor_index = actor;
		req.topic = topic;
		req.int_min = minValue;
		req.int_max = maxValue;
		req.prompt = prompt + " (" + std::to_string(minValue) + "-" + std::to_string(maxValue) + ")";
		auto resp = ctx.adapter->requestDecision(req);
		if (!resp || !resp->valid) return false;
		try { outValue = std::stoi(resp->payload_json); return true; } catch (...) { return false; }
	}
	if (ctx.logger) ctx.logger->logDebug(prompt + " (" + std::to_string(minValue) + "-" + std::to_string(maxValue) + "): ");
	while (true) {
		std::string input;
		std::getline(std::cin >> std::ws, input);
		try {
			int value = std::stoi(input);
			if (value >= minValue && value <= maxValue) {
				outValue = value;
				return true;
			}
		} catch (...) {
		}
		if (ctx.logger) {
			ctx.logger->logDebug("Invalid choice. Try again: ");
		}
	}
}

int promptMenuChoice(PhaseContext& ctx, int actor, const std::string& title, const std::vector<std::string>& options,
	const std::string& topic = "", const std::map<std::string, std::string>& context = {}) {
	if (ctx.adapterFor(actor)) {
		DecisionRequest req;
		req.kind = "select";
		req.actor_index = actor;
		req.topic = topic;
		req.context = context;
		req.prompt = title;
		req.options = options;
		req.allow_none = true;
		auto resp = ctx.adapter->requestDecision(req);
		if (!resp || !resp->valid || resp->payload_json.empty()) return -1;
		for (size_t i = 0; i < options.size(); ++i) {
			if (options[i] == resp->payload_json) return static_cast<int>(i);
		}
		return -1;
	}
	if (ctx.logger) {
		ctx.logger->logDebug(title);
		for (size_t i = 0; i < options.size(); ++i) {
			ctx.logger->logDebug("  " + std::to_string(i + 1) + ". " + options[i]);
		}
	}
	int choice = -1;
	if (!readIntInRange(ctx, actor, 0, static_cast<int>(options.size()), choice, "Choose (0 to cancel)")) {
		return -1;
	}
	if (choice == 0) {
		return -1;
	}
	return choice - 1;
}

bool selectGuildSource(PhaseContext& ctx, int factionIndex, const std::string& failPrefix, GuildSourceSelection& outSel) {
	auto view = ctx.getShipAndMoveView();

	std::vector<std::string> sourceTerritories;
	for (const auto& name : view.map.getTerritoriesWithUnits(factionIndex)) {
		const territory* terr = view.map.getTerritory(name);
		if (!terr) continue;
		bool hasSafeSource = false;
		for (int s : terr->sectors) {
			if (GameMap::canLeaveSector(s, ctx.stormSector) &&
				view.map.getUnitsInTerritorySector(name, factionIndex, s) > 0) {
				hasSafeSource = true;
				break;
			}
		}
		if (hasSafeSource) sourceTerritories.push_back(name);
	}

	if (sourceTerritories.empty()) {
		if (ctx.logger) ctx.logger->logDebug(failPrefix + " FAILED: no eligible source territory");
		return false;
	}

	int sourceIdx = promptMenuChoice(ctx, factionIndex, failPrefix + ": choose the territory to ship from", sourceTerritories,
		"ship.from");
	if (sourceIdx < 0) return false;
	std::string fromTerritory = sourceTerritories[sourceIdx];

	const territory* src = view.map.getTerritory(fromTerritory);
	if (!src) return false;

	std::vector<int> sourceSectors;
	for (int s : src->sectors) {
		if (GameMap::canLeaveSector(s, ctx.stormSector) &&
			view.map.getUnitsInTerritorySector(fromTerritory, factionIndex, s) > 0) {
			sourceSectors.push_back(s);
		}
	}
	if (sourceSectors.empty()) {
		if (ctx.logger) ctx.logger->logDebug(failPrefix + " FAILED: no source sector can leave storm");
		return false;
	}

	int fromSector = sourceSectors[0];
	if (sourceSectors.size() > 1) {
		std::vector<std::string> sectorOptions;
		for (int s : sourceSectors) {
			int units = view.map.getUnitsInTerritorySector(fromTerritory, factionIndex, s);
			sectorOptions.push_back("Sector " + std::to_string(s) + " (" + std::to_string(units) + " units)");
		}
		int sectorIdx = promptMenuChoice(ctx, factionIndex, "Choose the sector to ship from:", sectorOptions,
			"ship.from_sector", {{"territory", fromTerritory}});
		if (sectorIdx < 0) return false;
		fromSector = sourceSectors[sectorIdx];
	}

	int unitsInSource = view.map.getUnitsInTerritorySector(fromTerritory, factionIndex, fromSector);
	int eliteInSource = view.map.getEliteUnitsInTerritorySector(fromTerritory, factionIndex, fromSector);
	outSel.territory = fromTerritory;
	outSel.sector = fromSector;
	outSel.eliteAvailable = eliteInSource;
	outSel.normalAvailable = unitsInSource - eliteInSource;
	return true;
}

bool selectUnitSplitFromSource(PhaseContext& ctx,
	int actor,
	int normalAvailable,
	int eliteAvailable,
	const std::string& totalPrompt,
	int& normalUnits,
	int& eliteUnits) {
	const int totalAvailable = normalAvailable + eliteAvailable;
	int totalUnits = 0;
	if (!readIntInRange(ctx, actor, 0, totalAvailable, totalUnits, totalPrompt, "ship.count")) {
		return false;
	}
	if (totalUnits == 0) {
		return false;
	}

	eliteUnits = 0;
	if (eliteAvailable > 0) {
		int maxElite = std::min(totalUnits, eliteAvailable);
		int minElite = std::max(0, totalUnits - normalAvailable);
		if (!readIntInRange(ctx, actor, minElite, maxElite, eliteUnits,
				"How many of these " + std::to_string(totalUnits) + " forces are elite?", "ship.elite")) {
			return false;
		}
	}

	normalUnits = totalUnits - eliteUnits;
	return true;
}

} // namespace

// ============================================================================
// MAIN PHASE EXECUTION
// ============================================================================

void ShipAndMovePhase::execute(PhaseContext& ctx) {
	if (ctx.logger) {
		ctx.logger->logDebug("SHIP_AND_MOVE Phase");
	}
	heldCityAtStart.assign(ctx.players.size(), false);
	for (size_t i = 0; i < ctx.players.size(); ++i) {
		const int p = static_cast<int>(i);
		heldCityAtStart[i] = ctx.map.isControlled("Arrakeen", p) || ctx.map.isControlled("Carthag", p);
	}

	// Alliances (#107): allies say how much of their spice the other may ship
	// with; the Guild's ally ships at the Guild's rate.
	const int guild = ctx.playerOf("Spacing Guild");
	guildAlly = guild >= 0 ? ctx.map.allyOf(guild) : -1;
	allySupport.ask(ctx, "shipments");

	auto view = ctx.getShipAndMoveView();
	std::vector<bool> didAny(view.players.size(), false);

	int beneIndex = -1;
	BeneGesseritAbility* beneAbility = nullptr;
	if (ctx.featureSettings.beneGesseritAdvisors) {
		for (size_t i = 0; i < ctx.players.size(); ++i) {
			auto* bg = dynamic_cast<BeneGesseritAbility*>(ctx.getAbility(static_cast<int>(i)));
			if (bg) {
				beneIndex = static_cast<int>(i);
				beneAbility = bg;
				beneAbility->beginTurn(ctx.turnNumber);
				break;
			}
		}
	}

	if (beneAbility && ctx.logger) {
		ctx.logger->logDebug("[Bene Gesserit] Pre-shipment advisor battle declaration window");
	}
	if (beneAbility) {
		for (const auto& terr : view.map.getTerritories()) {
			int advisors = view.map.getAdvisorUnitsInTerritory(terr.name, beneIndex);
			if (advisors <= 0) continue;
			// Staying with their ally (advisorsWithAlly), they can't become fighters.
			if (view.map.advisorsWithAlly() && terr.terrain != terrainType::northPole &&
				view.map.allyHasForcesIn(terr.name, beneIndex)) continue;

			bool doFlip = false;
			if (ctx.adapterFor(beneIndex)) {
				DecisionRequest req;
				req.kind = "yn";
				req.actor_index = beneIndex;
				req.prompt = "[Bene Gesserit] Declare battle from advisors in " + terr.name +
					" and flip to fighters?";
				auto resp = ctx.adapter->requestDecision(req);
				doFlip = resp && resp->valid && resp->payload_json == "y";
			} else {
				doFlip = true;   // AI: to battle, or to hold a territory it is alone in
			}

			if (doFlip) {
				beneAbility->flipAdvisorsToFighters(ctx, terr.name);
			}
		}
	}

	// Atreides prescience (base ability): before anyone moves, look at the top
	// card of the Spice deck (two with the house rule), told as what it will
	// do: which pile it goes on and, for Shai-Hulud, where it strikes.
	{
		const int atreides = ctx.playerOf("Atreides");
		if (atreides >= 0 && ctx.logger) {
			const bool fremenPlaceWorms = ctx.featureSettings.fremenExtraWorms && ctx.playerOf("Fremen") >= 0;
			for (const std::string& line : SpiceBlowPhase::foresee(ctx.spiceDeck,
					ctx.featureSettings.atreidesTwoSpiceCards ? 2 : 1, fremenPlaceWorms)) {
				ctx.announceSecret(EventType::FACTION_ABILITY_USED, "", "Atreides foresee " + line,
					{atreides}, "Atreides");
			}
		}
	}

	auto executeShipmentForPlayer = [&](int playerIndex) {
		Player* player = view.players[playerIndex];
		if (ctx.logger) {
			ctx.logger->logDebug("--- " + player->getFactionName() + " Shipment ---");
		}
		bool didShipment = executePlayerShipment(ctx, player);
		didAny[playerIndex] = didAny[playerIndex] || didShipment;
	};

	auto executeMovementForPlayer = [&](int playerIndex) {
		Player* player = view.players[playerIndex];
		if (ctx.logger) {
			ctx.logger->logDebug("--- " + player->getFactionName() + " Movement ---");
		}
		bool didMovement = executePlayerMovement(ctx, player);
		didAny[playerIndex] = didAny[playerIndex] || didMovement;
	};

	auto runShipmentStep = [&](const std::vector<int>& order) {
		for (int playerIndex : order) {
			executeShipmentForPlayer(playerIndex);
		}
	};

	auto runMovementStep = [&](const std::vector<int>& order) {
		for (int playerIndex : order) {
			executeMovementForPlayer(playerIndex);
		}
	};

	auto logPasses = [&]() {
		for (int playerIndex : view.turnOrder) {
			if (!didAny[playerIndex]) {
				const std::string f = view.players[playerIndex]->getFactionName();
				ctx.announce(EventType::PLAYER_PASSED, f + " neither ships nor moves", f);
			}
		}
	};

	int guildIndex = -1;
	if (ctx.featureSettings.guildOutOfTurn) {
		for (int playerIndex : view.turnOrder) {
			FactionAbility* ability = ctx.getAbility(playerIndex);
			if (ability && ability->canMoveOutOfTurnOrder()) {
				guildIndex = playerIndex;
				break;
			}
		}
	}

	if (guildIndex == -1) {
		// Standard flow: each faction resolves shipment, then movement.
		for (int playerIndex : view.turnOrder) {
			executeShipmentForPlayer(playerIndex);
			executeMovementForPlayer(playerIndex);
		}
		logPasses();
		return;
	}

	std::vector<int> nonGuildOrder = view.turnOrder;
	nonGuildOrder.erase(std::remove(nonGuildOrder.begin(), nonGuildOrder.end(), guildIndex), nonGuildOrder.end());

	if (!ctx.adapterFor(guildIndex)) {
		runShipmentStep(nonGuildOrder);
		executeShipmentForPlayer(guildIndex);
		executeMovementForPlayer(guildIndex);
		runMovementStep(nonGuildOrder);
		logPasses();
		return;
	}

	bool guildShipmentTaken = false;
	bool guildMovementTaken = false;

	auto askYesNo = [&](const std::string& prompt) -> bool {
		DecisionRequest req;
		req.kind = "yn";
		req.actor_index = guildIndex;
		req.prompt = prompt;
		auto resp = ctx.adapter->requestDecision(req);
		return resp && resp->valid && resp->payload_json == "y";
	};

	auto offerGuildInterrupt = [&](const std::string& whenLabel) {
		if (!guildShipmentTaken) {
			if (askYesNo("  [Guild] Do you want to ship now (" + whenLabel + ")? (y/n): ")) {
				executeShipmentForPlayer(guildIndex);
				guildShipmentTaken = true;
				if (!guildMovementTaken &&
					askYesNo("  [Guild] Do you also want to move now? (y/n): ")) {
					executeMovementForPlayer(guildIndex);
					guildMovementTaken = true;
				}
			}
		} else if (!guildMovementTaken) {
			if (askYesNo("  [Guild] Do you want to move now (" + whenLabel + ")? (y/n): ")) {
				executeMovementForPlayer(guildIndex);
				guildMovementTaken = true;
			}
		}
	};

	// Offer before first non-Guild shipment.
	offerGuildInterrupt("before first shipment");

	for (int playerIndex : nonGuildOrder) {
		Player* player = view.players[playerIndex];
		executeShipmentForPlayer(playerIndex);

		offerGuildInterrupt("after " + player->getFactionName() + " shipment");

		executeMovementForPlayer(playerIndex);

		offerGuildInterrupt("after " + player->getFactionName() + " movement");
	}

	// Final optional chance if Guild still has pending action.
	if (!guildShipmentTaken || !guildMovementTaken) {
		offerGuildInterrupt("end of phase");
	}
	logPasses();
	// New allies may still share a territory: one of them loses its forces there.
	resolveAlliesSharingTerritories(ctx);
}

// ============================================================================
// SHIPMENT (DEPLOYMENT)
// ============================================================================

bool ShipAndMovePhase::executePlayerShipment(PhaseContext& ctx, Player* player) {
	auto view = ctx.getShipAndMoveView();
	FactionAbility* ability = player->getFactionAbility();
	bool isGuild = ability && ability->canCrossShip() && ability->canShipToReserves();
	// The Guild's ally may also cross-ship (#107), but not ship back to reserves.
	const bool isGuildAlly = player->getFactionIndex() == guildAlly;

	if ((isGuild || isGuildAlly) && ctx.adapterFor(player->getFactionIndex())) {
		// The Guild ships three ways; skipping is "none".
		static const std::vector<std::string> kShipmentTypes = {
			"Normal shipment (from reserves to Dune)",
			"Cross-ship (from one territory to another)",
			"Ship back to reserves (from a territory)",
		};
		DecisionRequest req;
		req.kind = "select";
		req.actor_index = player->getFactionIndex();
		req.topic = "ship.type";
		req.prompt = player->getFactionName() + ", how do you want to ship this turn?";
		req.options = isGuild ? kShipmentTypes
			: std::vector<std::string>{kShipmentTypes[0], kShipmentTypes[1]};
		req.allow_none = true;
		auto resp = ctx.adapterFor(player->getFactionIndex())->requestDecision(req);
		const std::string pick = (resp && resp->valid) ? resp->payload_json : "";
		if (pick.empty()) {
			if (ctx.logger) ctx.logger->logDebug("Shipment: Skipped");
			return false;
		}
		if (pick == kShipmentTypes[1]) {
			return executeGuildCrossShipment(ctx, player);
		}
		if (pick == kShipmentTypes[2]) {
			return executeGuildReturnToReserveShipment(ctx, player);
		}
	}

	if (player->getUnitsReserve() <= 0) {
		if (ctx.logger) ctx.logger->logDebug("Shipment: No units in reserve");
		return false;
	}

	// Guild advanced Karama opportunity: Guild may cancel any off-planet
	// shipment (including their own) by spending a real Karama card.
	// Cross-Shipment and Return-to-Reserves are on-planet and not covered
	// here.
	if (ctx.reactions && ctx.reactions->dispatchBeforeShipment(ctx, player->getFactionIndex())) {
		return false;
	}

	std::vector<std::string> validTargets = getValidDeploymentTargets(ctx, player->getFactionIndex());

	DeploymentDecision decision;
	if (ctx.adapterFor(player->getFactionIndex())) {
		decision = interactiveDeploymentDecision(ctx, player, validTargets);
	} else {
		decision = aiDecideDeployment(ctx, player);
	}
	
	if (!decision.shouldDeploy) {
		if (ctx.logger) ctx.logger->logDebug("Shipment: Skipped");
		return false;
	}

	// Resolve sector if not set (AI mode or invalid choice)
	if (decision.sector == -1) {
		const territory* dest = view.map.getTerritory(decision.territoryName);
		decision.sector = GameMap::firstSafeSector(dest, ctx.stormSector);
	}
	
	return deployUnits(ctx, player, decision.territoryName,
	                   decision.normalUnits, decision.eliteUnits, decision.sector);
}

bool ShipAndMovePhase::executeGuildCrossShipment(PhaseContext& ctx, Player* player) {
	auto view = ctx.getShipAndMoveView();
	int factionIndex = player->getFactionIndex();

	// Karama-block opportunity: opponents may cancel this single Cross-Shipment use.
	if (ctx.reactions && ctx.reactions->dispatchKaramaBlock(ctx, factionIndex, "Cross-Shipment")) {
		return false;
	}

	GuildSourceSelection source;
	if (!selectGuildSource(ctx, factionIndex, "Guild cross-shipment", source)) {
		return false;
	}

	int normalUnits = 0;
	int eliteUnits = 0;
	if (!selectUnitSplitFromSource(ctx, factionIndex, source.normalAvailable, source.eliteAvailable,
		"How many forces to ship from " + source.territory + "?", normalUnits, eliteUnits)) {
		return false;
	}
	int totalUnits = normalUnits + eliteUnits;

	// Cross-shipping costs the Guild's half price (rounded up), to the bank.
	auto crossCost = [&](const territory& t) {
		const int base = (t.terrain == terrainType::city) ? totalUnits : totalUnits * 2;
		return (base + 1) / 2;
	};
	std::vector<std::string> destinationTerritories;
	for (const auto& terr : view.map.getTerritories()) {
		if (terr.name == source.territory) continue;
		if (!GameMap::canEnterTerritory(&terr, ctx.stormSector)) continue;
		if (!view.map.canAddFactionToTerritory(terr.name, factionIndex)) continue;
		if (crossCost(terr) > canSpend(ctx, player)) continue;
		destinationTerritories.push_back(terr.name);
	}
	if (destinationTerritories.empty()) {
		if (ctx.logger) ctx.logger->logDebug("Guild cross-shipment FAILED: no valid destination territory");
		return false;
	}

	int destIdx = promptMenuChoice(ctx, factionIndex, "Cross-ship: choose the territory to ship to",
		destinationTerritories, "ship.to");
	if (destIdx < 0) return false;
	std::string toTerritory = destinationTerritories[destIdx];

	const territory* dest = view.map.getTerritory(toTerritory);
	if (!dest) return false;

	std::vector<int> safeDestSectors;
	for (int s : dest->sectors) {
		if (GameMap::canLeaveSector(s, ctx.stormSector)) {
			safeDestSectors.push_back(s);
		}
	}
	if (safeDestSectors.empty()) {
		if (ctx.logger) ctx.logger->logDebug("Guild cross-shipment FAILED: destination fully in storm");
		return false;
	}

	int toSector = safeDestSectors[0];
	if (safeDestSectors.size() > 1) {
		std::vector<std::string> sectorOptions;
		for (int s : safeDestSectors) {
			sectorOptions.push_back("Sector " + std::to_string(s));
		}
		int sectorIdx = promptMenuChoice(ctx, factionIndex, "Cross-ship: choose the sector to ship to", sectorOptions,
			"ship.sector", {{"territory", toTerritory}});
		if (sectorIdx < 0) return false;
		toSector = safeDestSectors[sectorIdx];
	}

	const int cost = crossCost(*dest);
	allySupport.pay(ctx, factionIndex, cost, player->getFactionName() + "'s shipment");
	// Bene Gesserit advisors (with the Guild as ally) leave their own stack,
	// and stay advisors where others have fighters.
	const int fighters = view.map.getCombatUnitsInTerritorySector(source.territory, factionIndex, source.sector);
	const int fromFighters = std::min(normalUnits, std::max(0, fighters - eliteUnits));
	const int fromAdvisors = normalUnits - fromFighters;
	const bool arriveAsAdvisors = view.map.arriveAsAdvisors(toTerritory, factionIndex, fromAdvisors > 0);
	if (fromFighters + eliteUnits > 0) {
		view.map.removeUnitsFromTerritorySector(source.territory, factionIndex, fromFighters, eliteUnits, source.sector);
	}
	if (fromAdvisors > 0) {
		view.map.removeUnitsFromTerritorySector(source.territory, factionIndex, fromAdvisors, 0, source.sector, true);
	}
	view.map.addUnitsToTerritory(toTerritory, factionIndex, normalUnits, eliteUnits, toSector, arriveAsAdvisors);

	ctx.announce(EventType::UNITS_SHIPPED,
		player->getFactionName() + " ships " + countOf(totalUnits, "force", "forces") + " from " + source.territory +
			" to " + toTerritory + " for " + std::to_string(cost) + " spice",
		player->getFactionName(), toTerritory, {{"from", source.territory}});

	return true;
}

bool ShipAndMovePhase::executeGuildReturnToReserveShipment(PhaseContext& ctx, Player* player) {
	int factionIndex = player->getFactionIndex();

	// Karama-block opportunity: opponents may cancel this single Return-Shipment use.
	if (ctx.reactions && ctx.reactions->dispatchKaramaBlock(ctx, factionIndex, "Return Shipment")) {
		return false;
	}

	GuildSourceSelection source;
	if (!selectGuildSource(ctx, factionIndex, "Guild return shipment", source)) {
		return false;
	}

	int normalUnits = 0;
	int eliteUnits = 0;
	if (!selectUnitSplitFromSource(ctx, factionIndex, source.normalAvailable, source.eliteAvailable,
		"How many forces to ship from " + source.territory + " back to reserves?", normalUnits, eliteUnits)) {
		return false;
	}
	int totalUnits = normalUnits + eliteUnits;
	// 1 spice for every 2 forces shipped back (rounded up).
	const int cost = (totalUnits + 1) / 2;
	if (cost > canSpend(ctx, player)) {
		if (ctx.logger) ctx.logger->logDebug("Guild return shipment FAILED: needs " + std::to_string(cost) + " spice");
		return false;
	}
	allySupport.pay(ctx, factionIndex, cost, player->getFactionName() + "'s shipment");

	auto view = ctx.getShipAndMoveView();
	view.map.removeUnitsFromTerritorySector(source.territory, factionIndex, normalUnits, eliteUnits, source.sector);
	player->recallUnits(normalUnits);
	player->recallEliteUnits(eliteUnits);

	ctx.announce(EventType::UNITS_SHIPPED,
		player->getFactionName() + " ships " + countOf(totalUnits, "force", "forces") + " from " + source.territory +
			" back to reserves for " + std::to_string(cost) + " spice",
		player->getFactionName(), source.territory);

	return true;
}

// The storm sector that stops this faction's shipments / moves: kNoStorm when
// it may enter the storm. Fremen reserves may, at half loss (rulebook,
// fremenStormLosses); their forces on the board only with the table rule
// fremenMoveIntoStorm (#124).
int ShipAndMovePhase::shipStorm(const PhaseContext& ctx, int factionIndex) const {
	const bool enters = (ctx.featureSettings.fremenStormLosses || ctx.featureSettings.fremenMoveIntoStorm) &&
		factionIndex == ctx.playerOf("Fremen");
	return enters ? kNoStorm : ctx.stormSector;
}

int ShipAndMovePhase::moveStorm(const PhaseContext& ctx, int factionIndex) const {
	const bool enters = ctx.featureSettings.fremenMoveIntoStorm && factionIndex == ctx.playerOf("Fremen");
	return enters ? kNoStorm : ctx.stormSector;
}

// Forces that just arrived in a storm sector on sand: half die (rounded up,
// normal and elite apart, as when the storm passes over them).
void ShipAndMovePhase::applyStormEntryLosses(PhaseContext& ctx, int factionIndex,
	const std::string& territoryName, int sector, int normalUnits, int eliteUnits) const {
	const territory* terr = ctx.map.getTerritory(territoryName);
	if (terr == nullptr || terr->terrain != terrainType::desert || sector != ctx.stormSector) return;
	const int normalLost = (normalUnits + 1) / 2;
	const int eliteLost = (eliteUnits + 1) / 2;
	if (normalLost + eliteLost <= 0) return;
	ctx.map.removeUnitsFromTerritorySector(territoryName, factionIndex, normalLost, eliteLost, sector);
	ctx.players[factionIndex]->destroyUnits(normalLost);
	ctx.players[factionIndex]->destroyEliteUnits(eliteLost);
	ctx.announce(EventType::UNITS_KILLED,
		ctx.players[factionIndex]->getFactionName() + " lose " + countOf(normalLost + eliteLost, "force", "forces") +
			" entering the storm in " + territoryName,
		ctx.players[factionIndex]->getFactionName(), territoryName);
}

int ShipAndMovePhase::calculateDeploymentCost(const territory* terr, int unitCount, Player* player) const {
	if (terr == nullptr || unitCount <= 0 || player == nullptr) return 0;
	
	int cost = (terr->terrain == terrainType::city) ? unitCount : unitCount * 2;
	FactionAbility* ability = player->getFactionAbility();
	if (ability) cost = ability->getShipmentCost(terr, unitCount);
	// The Guild's ally ships at the Guild's half price (rounded up), when cheaper.
	if (player->getFactionIndex() == guildAlly) {
		const int base = (terr->terrain == terrainType::city) ? unitCount : unitCount * 2;
		cost = std::min(cost, (base + 1) / 2);
	}
	return cost;
}

int ShipAndMovePhase::canSpend(const PhaseContext& ctx, const Player* player) const {
	return allySupport.buyingPower(ctx, player->getFactionIndex());
}

std::vector<std::string> ShipAndMovePhase::getValidDeploymentTargets(
	PhaseContext& ctx, int factionIndex) const {
	
	auto view = ctx.getShipAndMoveView();
	std::vector<std::string> validTargets;
	bool beneAdvanced = false;
	if (ctx.featureSettings.beneGesseritAdvisors) {
		beneAdvanced = (dynamic_cast<BeneGesseritAbility*>(ctx.getAbility(factionIndex)) != nullptr);
	}
	
	FactionAbility* ability = ctx.getAbility(factionIndex);
	std::vector<std::string> restricted;
	if (ability) restricted = ability->getValidDeploymentTerritories(ctx);
	
	auto isValid = [&](const territory& terr) -> bool {
		// Cannot ship into a sector that is fully in storm.
		if (!GameMap::canEnterTerritory(&terr, shipStorm(ctx, factionIndex))) return false;
		// Bene Gesserit forces arrive as advisors where others have fighters,
		// unless they have fighters there themselves.
		if (beneAdvanced && view.map.arriveAsAdvisors(terr.name, factionIndex, true)) {
			return view.map.canAddAdvisorToTerritory(terr.name, factionIndex);
		}
		return view.map.canAddFactionToTerritory(terr.name, factionIndex);
	};

	if (!restricted.empty()) {
		for (const auto& name : restricted) {
			const territory* terr = view.map.getTerritory(name);
			if (terr && isValid(*terr)) validTargets.push_back(name);
		}
	} else {
		for (const auto& terr : view.map.getTerritories()) {
			if (isValid(terr)) validTargets.push_back(terr.name);
		}
	}
	
	return validTargets;
}

bool ShipAndMovePhase::deployUnits(PhaseContext& ctx, Player* player,
                                    const std::string& territoryName,
                                    int normalUnits, int eliteUnits, int sector) {
	auto view = ctx.getShipAndMoveView();

	int totalUnits = normalUnits + eliteUnits;
	bool asAdvisor = false;
	if (ctx.featureSettings.beneGesseritAdvisors) {
		auto* bg = dynamic_cast<BeneGesseritAbility*>(player->getFactionAbility());
		if (bg) {
			bg->beginTurn(ctx.turnNumber);
			asAdvisor = view.map.arriveAsAdvisors(territoryName, player->getFactionIndex(), true);
		}
	}

	if (asAdvisor) {
		territory* checkTerr = view.map.getTerritory(territoryName);
		if (totalUnits <= 0 || checkTerr == nullptr || !GameMap::canEnterTerritory(checkTerr, shipStorm(ctx, player->getFactionIndex())) ||
			!view.map.canAddAdvisorToTerritory(territoryName, player->getFactionIndex())) {
			if (ctx.logger) ctx.logger->logDebug("Deployment FAILED: Invalid advisor deployment");
			return false;
		}
	} else if (!isValidDeployment(ctx, player->getFactionIndex(), territoryName, totalUnits)) {
		if (ctx.logger) ctx.logger->logDebug("Deployment FAILED: Invalid deployment");
		return false;
	}
	
	territory* terr = view.map.getTerritory(territoryName);
	if (terr == nullptr) return false;
	
	// Resolve sector if not set.
	int effectiveSector = sector;
	if (effectiveSector == -1) {
		effectiveSector = GameMap::firstSafeSector(terr, shipStorm(ctx, player->getFactionIndex()));
	}
	if (effectiveSector == -1) {
		if (ctx.logger) ctx.logger->logDebug("Deployment FAILED: No safe sector available");
		return false;
	}

	int cost = calculateDeploymentCost(terr, totalUnits, player);
	if (canSpend(ctx, player) < cost) {
		if (ctx.logger) {
			ctx.logger->logDebug("Deployment FAILED: " + player->getFactionName() + " needs " + std::to_string(cost) +
				" spice for " + std::to_string(totalUnits) + " in " + territoryName + ", has " +
				std::to_string(canSpend(ctx, player)));
		}
		return false;
	}
	
	if (player->getUnitsReserve() < normalUnits || player->getEliteUnitsReserve() < eliteUnits) {
		if (ctx.logger) {
			ctx.logger->logDebug("Deployment FAILED: Need " + std::to_string(normalUnits) + "+" +
				std::to_string(eliteUnits) + " units in reserve, have " + std::to_string(player->getUnitsReserve()) +
				"+" + std::to_string(player->getEliteUnitsReserve()));
		}
		return false;
	}

	allySupport.pay(ctx, player->getFactionIndex(), cost, player->getFactionName() + "'s shipment");
	// Book normal and elite forces apart, as on the board (#110).
	player->deployUnits(normalUnits);
	player->deployEliteUnits(eliteUnits);
	view.map.addUnitsToTerritory(territoryName, player->getFactionIndex(),
	                              normalUnits, eliteUnits, effectiveSector, asAdvisor);

	// Intrusion first: fighters that become advisors may be joined by the free
	// advisor below; fighters that stay may not.
	if (ctx.featureSettings.beneGesseritAdvisors) {
		for (size_t i = 0; i < ctx.players.size(); ++i) {
			auto* bg = dynamic_cast<BeneGesseritAbility*>(ctx.getAbility(static_cast<int>(i)));
			if (!bg) continue;
			if (static_cast<int>(i) == player->getFactionIndex()) continue;
			if (view.map.getCombatUnitsInTerritory(territoryName, static_cast<int>(i)) <= 0) continue;
			bool flip = true; // AI default: always flip
			if (ctx.adapterFor(static_cast<int>(i))) {
				DecisionRequest req;
				req.kind = "yn";
				req.actor_index = static_cast<int>(i);
				req.prompt = "[Bene Gesserit] Intrusion in " + territoryName +
					": flip fighters to advisors?";
				auto resp = ctx.adapter->requestDecision(req);
				flip = resp && resp->valid && resp->payload_json == "y";
			}
			if (flip) {
				bg->flipFightersToAdvisors(ctx, territoryName);
			}
		}
	}

	// Notify factions that a shipment payment was made (Guild hook + Bene
	// advisors). Fremen reserves are on Dune already, so no advisor follows them.
	const bool fromOffPlanet = player->getFactionName() != "Fremen";
	for (size_t i = 0; i < ctx.players.size(); ++i) {
		FactionAbility* ability = ctx.getAbility(static_cast<int>(i));
		if (ability) {
			ability->onOtherFactionShipped(ctx, player->getFactionIndex(), cost, territoryName, fromOffPlanet);
		}
	}
	
	if (ctx.logger) {
		ctx.logger->logDebug("Shipment: " + std::to_string(totalUnits) +
			" units → " + territoryName +
			" (sector " + std::to_string(effectiveSector) + ")" +
			(std::string(" [") + (asAdvisor ? "advisor" : "fighter") + "]") +
			" for " + std::to_string(cost) + " spice");

		Event e(EventType::UNITS_SHIPPED,
			player->getFactionName() + " ships " +
				(asAdvisor ? countOf(totalUnits, "advisor", "advisors") : countOf(totalUnits, "force", "forces")) +
				" to " + territoryName +
				(cost > 0 ? " for " + std::to_string(cost) + " spice" : ""),
			ctx.turnNumber, "SHIP_AND_MOVE");
		e.playerFaction = player->getFactionName();
		e.territory     = territoryName;
		e.unitCount     = totalUnits;
		e.spiceValue    = cost;
		ctx.logger->logEvent(e);
	}
	applyStormEntryLosses(ctx, player->getFactionIndex(), territoryName, effectiveSector, normalUnits, eliteUnits);
	
	return true;
}

bool ShipAndMovePhase::isValidDeployment(PhaseContext& ctx, int factionIndex,
                                          const std::string& territoryName,
                                          int unitCount) const {
	auto view = ctx.getShipAndMoveView();

	if (unitCount <= 0) return false;
	
	territory* terr = view.map.getTerritory(territoryName);
	if (terr == nullptr) return false;
	if (!GameMap::canEnterTerritory(terr, shipStorm(ctx, factionIndex))) return false;
	
	return view.map.canAddFactionToTerritory(territoryName, factionIndex);
}

// ============================================================================
// MOVEMENT
// ============================================================================

bool ShipAndMovePhase::executePlayerMovement(PhaseContext& ctx, Player* player) {
	auto view = ctx.getShipAndMoveView();

	int movementRange = calculateMovementRange(ctx, player->getFactionIndex());
	
	std::vector<std::string> territoriesWithUnits =
		view.map.getTerritoriesWithUnits(player->getFactionIndex());
	
	if (territoriesWithUnits.empty()) {
		if (ctx.logger) ctx.logger->logDebug("Movement: No units on map");
		return false;
	}
	
	if (ctx.logger) {
		ctx.logger->logDebug("Movement range: " + std::to_string(movementRange) +
			(movementRange == 3 ? " (ornithopter)" : ""));
	}
	
	MovementDecision decision;
	if (ctx.adapterFor(player->getFactionIndex())) {
		decision = interactiveMovementDecision(ctx, player, territoriesWithUnits, movementRange);
	} else {
		decision = aiDecideMovement(ctx, player, movementRange);
	}
	
	if (!decision.shouldMove) {
		if (ctx.logger) ctx.logger->logDebug("Movement: Skipped");
		return false;
	}

	// Resolve sectors if not set by AI/interactive.
	if (decision.fromSector == -1) {
		// Pick any sector of the source that is not in storm.
		const territory* src = view.map.getTerritory(decision.fromTerritory);
		if (src) {
			for (int s : src->sectors) {
				if (GameMap::canLeaveSector(s, moveStorm(ctx, player->getFactionIndex())) &&
				    view.map.getUnitsInTerritorySector(decision.fromTerritory,
				                                        player->getFactionIndex(), s) > 0) {
					decision.fromSector = s;
					break;
				}
			}
		}
	}
	if (decision.toSector == -1) {
		const territory* dest = view.map.getTerritory(decision.toTerritory);
		decision.toSector = GameMap::firstSafeSector(dest, moveStorm(ctx, player->getFactionIndex()));
	}

	if (decision.fromSector == -1 || decision.toSector == -1) {
		if (ctx.logger) ctx.logger->logDebug("Movement FAILED: Could not resolve sectors");
		return false;
	}
	
	bool moved = moveUnits(ctx, player->getFactionIndex(),
	                 decision.fromTerritory, decision.fromSector,
	                 decision.toTerritory,   decision.toSector,
	                 decision.normalUnits,   decision.eliteUnits);

	if (!moved) {
		return false;
	}

	if (ctx.reactions && ctx.reactions->dispatchAfterMovementHajr(ctx, player->getFactionIndex())) {
		std::vector<std::string> extraTerritories =
			view.map.getTerritoriesWithUnits(player->getFactionIndex());
		MovementDecision extraDecision;
		if (ctx.adapterFor(player->getFactionIndex())) {
			extraDecision = interactiveMovementDecision(ctx, player, extraTerritories, movementRange);
		} else {
			extraDecision = aiDecideMovement(ctx, player, movementRange);
		}

		if (extraDecision.shouldMove) {
			if (extraDecision.fromSector == -1) {
				const territory* src = view.map.getTerritory(extraDecision.fromTerritory);
				if (src) {
					for (int s : src->sectors) {
						if (GameMap::canLeaveSector(s, moveStorm(ctx, player->getFactionIndex())) &&
							view.map.getUnitsInTerritorySector(extraDecision.fromTerritory,
								player->getFactionIndex(), s) > 0) {
							extraDecision.fromSector = s;
							break;
						}
					}
				}
			}
			if (extraDecision.toSector == -1) {
				const territory* dest = view.map.getTerritory(extraDecision.toTerritory);
				extraDecision.toSector = GameMap::firstSafeSector(dest, moveStorm(ctx, player->getFactionIndex()));
			}
			if (extraDecision.fromSector != -1 && extraDecision.toSector != -1) {
				(void)moveUnits(ctx, player->getFactionIndex(),
					extraDecision.fromTerritory, extraDecision.fromSector,
					extraDecision.toTerritory,   extraDecision.toSector,
					extraDecision.normalUnits,   extraDecision.eliteUnits);
			}
		}
	}

	return true;
}

int ShipAndMovePhase::calculateMovementRange(PhaseContext& ctx, int factionIndex) const {
	auto view = ctx.getShipAndMoveView();

	FactionAbility* ability = ctx.getAbility(factionIndex);
	int baseRange = ability ? ability->getBaseMovementRange() : 1;

	bool controlsArrakeen = view.map.isControlled("Arrakeen", factionIndex);
	bool controlsCarthag  = view.map.isControlled("Carthag",  factionIndex);
	// Rulebook: forces there at the start of your move (shipping in counts).
	// Table rule (#124): only if they were there as Ship and Move began.
	if (ctx.featureSettings.ornithoptersBeforeShipping && factionIndex >= 0 &&
			factionIndex < static_cast<int>(heldCityAtStart.size())) {
		return heldCityAtStart[static_cast<size_t>(factionIndex)] ? 3 : baseRange;
	}
	return (controlsArrakeen || controlsCarthag) ? 3 : baseRange;
}

std::vector<std::string> ShipAndMovePhase::getReachableTerritories(
	PhaseContext& ctx,
	const std::string& sourceTerritoryName,
	int sourceUnitSector,
	int movementRange,
	int factionIndex) const {
	
	auto view = ctx.getShipAndMoveView();
	std::vector<std::string> reachable;
	const int storm = moveStorm(ctx, factionIndex);
	// Advisors may join their ally (advisorsWithAlly).
	const bool advisors = view.map.advisorsWithAlly() &&
		view.map.getAdvisorUnitsInTerritorySector(sourceTerritoryName, factionIndex, sourceUnitSector) > 0 &&
		view.map.getCombatUnitsInTerritorySector(sourceTerritoryName, factionIndex, sourceUnitSector) == 0;
	
	// Units cannot leave if their sector is in storm.
	if (!GameMap::canLeaveSector(sourceUnitSector, storm)) {
		if (ctx.logger) {
			ctx.logger->logDebug("Movement blocked: units in sector " +
				std::to_string(sourceUnitSector) + " cannot leave (storm)");
		}
		return reachable;
	}

	const territory* source = view.map.getTerritory(sourceTerritoryName);
	if (source == nullptr) return reachable;
	
	// BFS: visit territories within movementRange steps.
	// An adjacent territory is passable only if canEnterTerritory() is true.
	std::queue<std::pair<const territory*, int>> queue;
	std::set<std::string> visited;
	
	queue.push({source, 0});
	visited.insert(source->name);
	
	while (!queue.empty()) {
		auto [currentTerr, distance] = queue.front();
		queue.pop();
		
		if (distance > 0 &&
		    GameMap::canEnterTerritory(currentTerr, storm) &&
		    (view.map.canAddFactionToTerritory(currentTerr->name, factionIndex) ||
		     (advisors && view.map.allyHasForcesIn(currentTerr->name, factionIndex)))) {
			reachable.push_back(currentTerr->name);
		}
		
		if (distance >= movementRange) continue;
		
		for (const territory* neighbor : currentTerr->neighbourPtrs) {
			if (visited.count(neighbor->name)) continue;
			// Cannot pass through a territory that is entirely in storm.
			// (Units can move through it only if it has a safe sector to traverse.)
			if (!GameMap::canEnterTerritory(neighbor, storm)) {
				visited.insert(neighbor->name);
				continue;  // Blocked — do not explore through this territory.
			}
			// Nor through a stronghold that already holds two other factions.
			if (view.map.strongholdFull(neighbor->name, factionIndex)) {
				visited.insert(neighbor->name);
				continue;
			}
			visited.insert(neighbor->name);
			queue.push({neighbor, distance + 1});
		}
	}
	
	return reachable;
}

bool ShipAndMovePhase::moveUnits(PhaseContext& ctx, int factionIndex,
                                  const std::string& fromTerritory, int fromSector,
                                  const std::string& toTerritory,   int toSector,
                                  int normalUnits, int eliteUnits) {
	auto view = ctx.getShipAndMoveView();

	int totalUnits = normalUnits + eliteUnits;
	int unitsInSector = view.map.getUnitsInTerritorySector(fromTerritory, factionIndex, fromSector);
	int combatUnitsInSector = view.map.getCombatUnitsInTerritorySector(fromTerritory, factionIndex, fromSector);
	int advisorUnitsInSector = view.map.getAdvisorUnitsInTerritorySector(fromTerritory, factionIndex, fromSector);
	bool beneAdvanced = ctx.featureSettings.beneGesseritAdvisors &&
		(dynamic_cast<BeneGesseritAbility*>(ctx.getAbility(factionIndex)) != nullptr);

	if (unitsInSector < totalUnits) {
		if (ctx.logger) {
			ctx.logger->logDebug("Movement FAILED: Need " + std::to_string(totalUnits) +
				" in sector " + std::to_string(fromSector) + " of " + fromTerritory +
				", have " + std::to_string(unitsInSector));
		}
		return false;
	}
	if (!beneAdvanced && combatUnitsInSector < totalUnits) {
		if (ctx.logger) {
			ctx.logger->logDebug("Movement FAILED: Only fighters may move for this faction in sector " +
				std::to_string(fromSector) + " of " + fromTerritory);
		}
		return false;
	}

	int eliteInSector = view.map.getEliteUnitsInTerritorySector(fromTerritory, factionIndex, fromSector);
	int normalInSector = combatUnitsInSector - eliteInSector;
	if (normalUnits < 0 || eliteUnits < 0 || normalUnits > normalInSector || eliteUnits > eliteInSector) {
		if (ctx.logger) {
			ctx.logger->logDebug("Movement FAILED: Invalid unit split from sector " +
				std::to_string(fromSector) + " of " + fromTerritory + " (requested " +
				std::to_string(normalUnits) + " normal, " + std::to_string(eliteUnits) +
				" elite; available " + std::to_string(normalInSector) + " normal, " +
				std::to_string(eliteInSector) + " elite)");
		}
		if (!(beneAdvanced && eliteUnits == 0 && advisorUnitsInSector >= totalUnits)) {
			return false;
		}
	}

	// Validate reachability using the source sector.
	int movementRange = calculateMovementRange(ctx, factionIndex);
	std::vector<std::string> reachable = getReachableTerritories(
		ctx, fromTerritory, fromSector, movementRange, factionIndex);
	
	if (std::find(reachable.begin(), reachable.end(), toTerritory) == reachable.end()) {
		if (ctx.logger) {
			ctx.logger->logDebug("Movement FAILED: " + toTerritory +
				" not reachable from sector " + std::to_string(fromSector) +
				" of " + fromTerritory);
		}
		return false;
	}
	
	bool movingAsAdvisor = false;
	if (ctx.featureSettings.beneGesseritAdvisors) {
		auto* bene = dynamic_cast<BeneGesseritAbility*>(ctx.getAbility(factionIndex));
		if (bene) {
			bene->beginTurn(ctx.turnNumber);
			if (eliteUnits == 0 && advisorUnitsInSector >= totalUnits && combatUnitsInSector < totalUnits) {
				movingAsAdvisor = true;
			}
		}
	}
	if (movingAsAdvisor) {
		eliteUnits = 0;
		normalUnits = totalUnits;
	}

	// Remove from source sector, add to destination sector.
	if (movingAsAdvisor) {
		view.map.removeUnitsFromTerritorySector(fromTerritory, factionIndex,
		                                         normalUnits, eliteUnits, fromSector, true);
	} else {
		view.map.removeUnitsFromTerritorySector(fromTerritory, factionIndex,
		                                         normalUnits, eliteUnits, fromSector, false);
	}

	bool arriveAsAdvisors = false;
	if (beneAdvanced) {
		// Only advisors going where others have fighters, and none of their own
		// forces are, have a choice: stay advisors (AI default) or fight.
		bool stay = movingAsAdvisor;
		const bool withAlly = view.map.allyHasForcesIn(toTerritory, factionIndex) &&
			view.map.getTerritory(toTerritory)->terrain != terrainType::northPole;   // advisorsWithAlly: no fighters there
		const bool choice = !withAlly && view.map.arriveAsAdvisors(toTerritory, factionIndex, true) !=
			view.map.arriveAsAdvisors(toTerritory, factionIndex, false);
		if (movingAsAdvisor && choice && ctx.adapterFor(factionIndex)) {
			DecisionRequest req;
			req.kind = "yn";
			req.actor_index = factionIndex;
			req.prompt = "[Bene Gesserit] Keep moved units as advisors in " + toTerritory + "?";
			auto resp = ctx.adapterFor(factionIndex)->requestDecision(req);
			stay = resp && resp->valid && resp->payload_json == "y";
		}
		arriveAsAdvisors = view.map.arriveAsAdvisors(toTerritory, factionIndex, stay);
	}
	view.map.addUnitsToTerritory(toTerritory, factionIndex, normalUnits, eliteUnits, toSector, arriveAsAdvisors);

	if (ctx.featureSettings.beneGesseritAdvisors) {
		for (size_t i = 0; i < ctx.players.size(); ++i) {
			auto* bg = dynamic_cast<BeneGesseritAbility*>(ctx.getAbility(static_cast<int>(i)));
			if (!bg) continue;
			if (static_cast<int>(i) == factionIndex) continue;
			if (view.map.getCombatUnitsInTerritory(toTerritory, static_cast<int>(i)) <= 0) continue;
			bool flip = true; // AI default: always flip
			if (ctx.adapterFor(static_cast<int>(i))) {
				DecisionRequest req;
				req.kind = "yn";
				req.actor_index = static_cast<int>(i);
				req.prompt = "[Bene Gesserit] Intrusion in " + toTerritory +
					": flip fighters to advisors?";
				auto resp = ctx.adapter->requestDecision(req);
				flip = resp && resp->valid && resp->payload_json == "y";
			}
			if (flip) {
				bg->flipFightersToAdvisors(ctx, toTerritory);
			}
		}
	}
	
	if (ctx.logger) {
		ctx.logger->logDebug("Moved " + std::to_string(totalUnits) +
			" units: " + fromTerritory + "(s" + std::to_string(fromSector) + ")" +
			" → " + toTerritory + "(s" + std::to_string(toSector) + ")");
		
		Event e(EventType::UNITS_MOVED,
			view.players[factionIndex]->getFactionName() + " moves " + countOf(totalUnits, "force", "forces") +
			" from " + fromTerritory + " to " + toTerritory,
			ctx.turnNumber, "SHIP_AND_MOVE");
		e.playerFaction = view.players[factionIndex]->getFactionName();
		e.territory     = toTerritory;
		e.unitCount     = totalUnits;
		e.details       = {{"from", fromTerritory}};   // the board draws the move (#72)
		ctx.logger->logEvent(e);
	}
	applyStormEntryLosses(ctx, factionIndex, toTerritory, toSector, normalUnits, eliteUnits);
	
	return true;
}

bool ShipAndMovePhase::isValidMovement(PhaseContext& ctx, int factionIndex,
                                        const std::string& fromTerritory,
                                        int fromSector,
                                        const std::string& toTerritory,
                                        int movementRange) const {
	std::vector<std::string> reachable = getReachableTerritories(
		ctx, fromTerritory, fromSector, movementRange, factionIndex);
	return std::find(reachable.begin(), reachable.end(), toTerritory) != reachable.end();
}

// ============================================================================
// AI DECISIONS
// ============================================================================

// --- AI (#71) ---------------------------------------------------------------
// The AI plays to win: 3 strongholds (4 with an ally). Shipping and movement
// score each possible target: an open stronghold first, then a stronghold it
// can outnumber, then uncontested spice. It keeps a garrison in strongholds
// it holds and keeps some spice back for bidding and revival.
namespace {

bool isStronghold(const territory* t) {
	return t && t->terrain == terrainType::city;
}

// Forces of every faction except `me` and my ally in a territory.
int enemyForcesIn(PhaseContext& ctx, const std::string& t, int me) {
	const int ally = ctx.map.allyOf(me);
	int n = 0;
	for (int i = 0; i < ctx.playerCount; ++i) {
		if (i == me || i == ally) continue;
		n += ctx.map.getCombatUnitsInTerritory(t, i);
	}
	return n;
}

// Strongholds a faction and its ally hold.
int strongholdsHeldBySide(PhaseContext& ctx, int p) {
	const int ally = ctx.map.allyOf(p);
	int n = 0;
	for (const auto& t : ctx.map.getTerritories()) {
		if (t.terrain != terrainType::city) continue;
		if (ctx.map.isControlled(t.name, p) || (ally >= 0 && ctx.map.isControlled(t.name, ally))) ++n;
	}
	return n;
}

// True if an enemy holding `t` is one stronghold short of winning (3 alone,
// 4 or 3 with an ally, per the rules): taking it from them blocks the win.
bool blocksAWin(PhaseContext& ctx, const std::string& t, int me) {
	const int myAlly = ctx.map.allyOf(me);
	for (int p = 0; p < ctx.playerCount; ++p) {
		if (p == me || p == myAlly || !ctx.map.isControlled(t, p)) continue;
		const int need = ctx.map.allyOf(p) >= 0 ? ctx.featureSettings.allianceStrongholds : 3;
		if (strongholdsHeldBySide(ctx, p) >= need - 1) return true;
	}
	return false;
}

// The edge in forces the AI wants before attacking a stronghold: 2 early,
// none from turn 7 (the aggressor wins ties, and the Spacing Guild wins if
// nobody does by the end), 1 to stop someone about to win.
int attackMargin(const PhaseContext& ctx, bool blocking) {
	if (ctx.turnNumber >= 7) return 0;
	return blocking ? 1 : 2;
}

// How much a stronghold is worth taking with `forces` against `enemy`
// forces there (0 = not worth it). Open ones first, then ones it can take.
int strongholdScore(const PhaseContext& ctx, int forces, int enemy, bool blocking) {
	if (enemy == 0) return 30;
	if (forces < enemy + attackMargin(ctx, blocking)) return 0;
	return blocking ? 28 : 20 - std::min(enemy, 10);
}

// Forces to keep in a stronghold the AI holds.
constexpr int kGarrison = 3;

} // namespace

ShipAndMovePhase::DeploymentDecision ShipAndMovePhase::aiDecideDeployment(
	PhaseContext& ctx, Player* player) const {
	
	auto view = ctx.getShipAndMoveView();
	const int me = player->getFactionIndex();

	DeploymentDecision decision;
	decision.shouldDeploy = false;
	decision.normalUnits  = 0;
	decision.eliteUnits   = 0;
	decision.sector       = -1;
	decision.spiceCost    = 0;
	
	const int spice = canSpend(ctx, player);
	const int reserve = player->getUnitsReserve();
	if (reserve <= 0) return decision;
	// Keep a little spice for bidding and revival.
	const int budget = spice - std::min(4, spice / 3);
	
	std::vector<std::string> validTargets = getValidDeploymentTargets(ctx, me);
	if (validTargets.empty()) return decision;

	int bestScore = 0;
	for (const auto& name : validTargets) {
		const territory* terr = view.map.getTerritory(name);
		if (!terr) continue;
		const int sector = GameMap::firstSafeSector(terr, ctx.stormSector);
		if (sector == -1) continue;
		int affordable = reserve;
		while (affordable > 0 && calculateDeploymentCost(terr, affordable, player) > budget) --affordable;
		if (affordable <= 0) continue;

		// Open to advisors only (advisorsWithAlly): nothing to take there.
		if (view.map.allyHasForcesIn(name, me)) continue;
		const int enemy = enemyForcesIn(ctx, name, me);
		const int mine = view.map.getCombatUnitsInTerritory(name, me);
		int score = 0;
		int want = 0;
		if (isStronghold(terr)) {
			if (mine > 0 && enemy == 0) {
				// Already ours: top up a thin garrison.
				if (mine < kGarrison) { score = 12; want = kGarrison - mine; }
			} else {
				const bool blocking = enemy > 0 && blocksAWin(ctx, name, me);
				want = std::max(kGarrison, enemy + attackMargin(ctx, blocking) + 1 - mine);
				score = strongholdScore(ctx, std::min(affordable, want) + mine, enemy, blocking);
			}
		} else if (enemy == 0) {
			const int spiceHere = view.map.getSpiceInTerritory(name);
			if (spiceHere > 0) { score = std::min(10, spiceHere / 2 + 1); want = 2; }
		}
		if (want <= 0 || score <= 0) continue;
		// Cheaper is better, as a tie-break.
		const int units = std::min(want, affordable);
		const int ranked = score * 10 - calculateDeploymentCost(terr, units, player);
		if (ranked <= bestScore) continue;

		bestScore = ranked;
		decision.shouldDeploy  = true;
		decision.territoryName = name;
		decision.normalUnits   = units;
		decision.sector        = sector;
		decision.spiceCost     = calculateDeploymentCost(terr, units, player);
	}
	return decision;
}

// Shipping and moving are chains of questions. Every question after the
// first may be answered with kDecisionBack ("<back>") to re-ask the previous
// one (allow_back): a misclick never commits a shipment or a move.
namespace {

enum class StepAnswer { Value, Back, Cancel };

StepAnswer askStep(IInteractionAdapter* adapter, const DecisionRequest& req, std::string& value) {
	auto resp = adapter->requestDecision(req);
	if (!resp || !resp->valid) return StepAnswer::Cancel;
	if (req.allow_back && resp->payload_json == kDecisionBack) return StepAnswer::Back;
	value = resp->payload_json;
	return StepAnswer::Value;
}

// Warns that a sector is in the storm (only offered to forces that may enter it).
std::string stormNote(const PhaseContext& ctx, const territory* t, int sector) {
	if (t == nullptr || sector != ctx.stormSector) return "";
	return t->terrain == terrainType::desert ? " (in the storm: half of them die)" : " (in the storm, but sheltered)";
}

bool parseInt(const std::string& value, int& out) {
	try { out = std::stoi(value); return true; } catch (...) { return false; }
}

} // namespace

ShipAndMovePhase::DeploymentDecision ShipAndMovePhase::interactiveDeploymentDecision(
	PhaseContext& ctx, Player* player,
	const std::vector<std::string>& validTargets) const {

	DeploymentDecision decision;
	decision.shouldDeploy = false;
	decision.normalUnits  = 0;
	decision.eliteUnits   = 0;
	decision.sector       = -1;
	decision.spiceCost    = 0;

	IInteractionAdapter* adapter = ctx.adapterFor(player->getFactionIndex());
	if (!adapter) return decision;
	if (validTargets.empty()) return decision;

	const int factionIndex = player->getFactionIndex();
	const int storm = shipStorm(ctx, factionIndex);
	const int normalReserve = player->getUnitsReserve();
	const int eliteReserve  = player->getEliteUnitsReserve();
	const int totalReserve  = normalReserve + eliteReserve;
	if (totalReserve <= 0) return decision;

	// Offer only territories where at least one force is affordable, so a
	// shipment never fails at the end for lack of spice.
	const int spice = canSpend(ctx, player);
	const int fromAlly = spice - player->getSpice();
	const std::string spiceText = std::to_string(player->getSpice()) +
		(fromAlly > 0 ? " + " + std::to_string(fromAlly) + " from your ally" : "");
	std::vector<std::string> affordable;
	for (const auto& name : validTargets) {
		const territory* t = ctx.map.getTerritory(name);
		if (t && calculateDeploymentCost(t, 1, player) <= spice) affordable.push_back(name);
	}
	if (affordable.empty()) return decision;

	enum Step { TERRITORY, COUNT, ELITE, SECTOR, DONE };
	std::vector<int> asked;   // the questions answered so far, for Back
	int step = TERRITORY;
	std::string territoryName;
	const territory* destTerr = nullptr;
	int totalUnits = 0;
	int eliteUnits = 0;
	int chosenSector = -1;
	auto goBack = [&]() { step = asked.back(); asked.pop_back(); };

	while (step != DONE) {
		DecisionRequest req;
		req.actor_index = factionIndex;
		req.allow_back = !asked.empty();
		std::string value;
		switch (step) {
		case TERRITORY: {   // 1. Where to (empty = skip shipping).
			req.kind = "select";
			req.topic = "ship.to";
			req.context = {{"forces", std::to_string(totalReserve)}, {"spice", std::to_string(spice)}};
			req.prompt = "Choose a territory to ship to (or skip):";
			req.options = affordable;
			req.allow_none = true;
			if (askStep(adapter, req, value) != StepAnswer::Value || value.empty()) return decision;
			destTerr = ctx.map.getTerritory(value);
			if (!destTerr) return decision;
			territoryName = value;
			asked.push_back(TERRITORY);
			step = COUNT;
			break;
		}
		case COUNT: {   // 2. How many (0 = skip), capped by what you can pay for.
			int maxAffordable = 0;
			while (maxAffordable < totalReserve &&
				calculateDeploymentCost(destTerr, maxAffordable + 1, player) <= spice) {
				++maxAffordable;
			}
			req.kind = "int";
			req.topic = "ship.count";
			req.context = {{"territory", territoryName}, {"spice", std::to_string(spice)}};
			const int costOne = calculateDeploymentCost(destTerr, 1, player);
			const int costMax = calculateDeploymentCost(destTerr, maxAffordable, player);
			req.prompt = "How many forces to ship to " + territoryName + "? 1 costs " + std::to_string(costOne) +
				" spice, " + std::to_string(maxAffordable) + " cost " + std::to_string(costMax) +
				" (you have " + spiceText + ")" +
				(GameMap::canEnterTerritory(destTerr, ctx.stormSector) ? "" : stormNote(ctx, destTerr, ctx.stormSector));
			req.int_min = 0;
			req.int_max = maxAffordable;
			const StepAnswer a = askStep(adapter, req, value);
			if (a == StepAnswer::Back) { goBack(); break; }
			if (a == StepAnswer::Cancel || !parseInt(value, totalUnits) || totalUnits <= 0) return decision;
			asked.push_back(COUNT);
			step = ELITE;
			break;
		}
		case ELITE: {   // 3. Elite split, if there are elite forces in reserve.
			eliteUnits = 0;
			step = SECTOR;
			if (eliteReserve <= 0) break;
			const int maxElite = std::min(totalUnits, eliteReserve);
			req.kind = "int";
			req.topic = "elite.count";
			req.prompt = "How many of those " + std::to_string(totalUnits) +
				" should be elite (0-" + std::to_string(maxElite) + ")?";
			req.int_min = 0;
			req.int_max = maxElite;
			const StepAnswer a = askStep(adapter, req, value);
			if (a == StepAnswer::Back) { goBack(); break; }
			if (a == StepAnswer::Value && !parseInt(value, eliteUnits)) eliteUnits = 0;
			eliteUnits = std::max(0, std::min(eliteUnits, maxElite));
			asked.push_back(ELITE);
			break;
		}
		case SECTOR: {   // 4. Which sector. Polar Sink has none; one safe sector needs no question.
			chosenSector = -1;
			step = DONE;
			if (destTerr->terrain == terrainType::northPole) break;
			std::vector<int> safeSectors;
			std::vector<std::string> sectorOptions;
			for (int s : destTerr->sectors) {
				if (GameMap::canLeaveSector(s, storm)) {
					safeSectors.push_back(s);
					sectorOptions.push_back("Sector " + std::to_string(s) + stormNote(ctx, destTerr, s));
				}
			}
			if (safeSectors.empty()) return decision;   // the whole territory is in the storm
			if (safeSectors.size() == 1) {
				chosenSector = safeSectors[0];
				break;
			}
			req.kind = "select";
			req.topic = "ship.sector";
			req.context = {{"territory", territoryName}};
			req.prompt = "Choose destination sector in " + territoryName + ":";
			req.options = sectorOptions;
			const StepAnswer a = askStep(adapter, req, value);
			if (a == StepAnswer::Back) { goBack(); break; }
			if (a == StepAnswer::Cancel) return decision;
			for (std::size_t i = 0; i < sectorOptions.size(); ++i) {
				if (sectorOptions[i] == value) chosenSector = safeSectors[i];
			}
			if (chosenSector == -1) return decision;
			break;
		}
		}
	}

	decision.shouldDeploy  = true;
	decision.territoryName = territoryName;
	decision.normalUnits   = totalUnits - eliteUnits;
	decision.eliteUnits    = eliteUnits;
	decision.sector        = chosenSector;
	decision.spiceCost     = 0;
	return decision;
}

ShipAndMovePhase::MovementDecision ShipAndMovePhase::interactiveMovementDecision(
	PhaseContext& ctx, Player* player,
	const std::vector<std::string>& territoriesWithUnits,
	int movementRange) const {

	auto view = ctx.getShipAndMoveView();

	MovementDecision decision;
	decision.shouldMove  = false;
	decision.normalUnits = 0;
	decision.eliteUnits  = 0;
	decision.fromSector  = -1;
	decision.toSector    = -1;

	IInteractionAdapter* adapter = ctx.adapterFor(player->getFactionIndex());
	if (!adapter) return decision;
	if (territoriesWithUnits.empty()) return decision;

	const int factionIndex = player->getFactionIndex();
	const int storm = moveStorm(ctx, factionIndex);

	// Only stacks that can go somewhere are offered (sector out of the storm,
	// at least one territory in range), so no answer leads to a dead end.
	auto movableStacks = [&](const std::string& name) {
		std::vector<std::pair<int, int>> out;   // (sector, forces)
		const territory* t = view.map.getTerritory(name);
		if (!t) return out;
		for (const auto& stack : t->unitsPresent) {
			if (stack.factionOwner != factionIndex) continue;
			if (!GameMap::canLeaveSector(stack.sector, storm)) continue;
			const int count = stack.normal_units + stack.elite_units;
			if (count <= 0) continue;
			if (getReachableTerritories(ctx, name, stack.sector, movementRange, factionIndex).empty()) continue;
			out.push_back({stack.sector, count});
		}
		return out;
	};
	std::vector<std::string> sources;
	for (const auto& name : territoriesWithUnits) {
		if (!movableStacks(name).empty()) sources.push_back(name);
	}
	if (sources.empty()) return decision;

	enum Step { FROM, FROM_SECTOR, TO, COUNT, ELITE, TO_SECTOR, DONE };
	std::vector<int> asked;   // the questions answered so far, for Back
	int step = FROM;
	std::string fromTerritory;
	std::string toTerritory;
	int fromSector = -1;
	int unitsAvailableInSector = 0;
	int totalUnits = 0;
	int eliteUnits = 0;
	int toSector = -1;
	auto goBack = [&]() { step = asked.back(); asked.pop_back(); };

	while (step != DONE) {
		DecisionRequest req;
		req.actor_index = factionIndex;
		req.allow_back = !asked.empty();
		std::string value;
		switch (step) {
		case FROM: {   // 1. Move from where (empty = skip moving).
			req.kind = "select";
			req.topic = "move.from";
			req.context = {{"range", std::to_string(movementRange)}};
			req.prompt = "Choose a territory to move from (or skip):";
			req.options = sources;
			req.allow_none = true;
			if (askStep(adapter, req, value) != StepAnswer::Value || value.empty()) return decision;
			if (!view.map.getTerritory(value)) return decision;
			fromTerritory = value;
			asked.push_back(FROM);
			step = FROM_SECTOR;
			break;
		}
		case FROM_SECTOR: {   // 2. Which of your stacks there (only sectors out of the storm).
			std::vector<int> movableSectors;
			std::vector<int> counts;
			std::vector<std::string> sectorOptions;
			for (const auto& [sector, count] : movableStacks(fromTerritory)) {
				movableSectors.push_back(sector);
				counts.push_back(count);
				sectorOptions.push_back("Sector " + std::to_string(sector) +
					" (" + std::to_string(count) + " units)");
			}
			if (movableSectors.empty()) return decision;
			step = TO;
			if (movableSectors.size() == 1) {
				fromSector = movableSectors[0];
				unitsAvailableInSector = counts[0];
				break;
			}
			req.kind = "select";
			req.topic = "move.from_sector";
			req.context = {{"territory", fromTerritory}};
			req.prompt = "Choose source sector in " + fromTerritory + ":";
			req.options = sectorOptions;
			const StepAnswer a = askStep(adapter, req, value);
			if (a == StepAnswer::Back) { goBack(); break; }
			if (a == StepAnswer::Cancel) return decision;
			fromSector = -1;
			for (std::size_t i = 0; i < sectorOptions.size(); ++i) {
				if (sectorOptions[i] == value) {
					fromSector = movableSectors[i];
					unitsAvailableInSector = counts[i];
				}
			}
			if (fromSector == -1) return decision;
			asked.push_back(FROM_SECTOR);
			break;
		}
		case TO: {   // 3. Where to, from the territories in range (empty = skip moving).
			std::vector<std::string> reachable =
				getReachableTerritories(ctx, fromTerritory, fromSector, movementRange, factionIndex);
			req.kind = "select";
			req.topic = "move.to";
			req.context = {{"from", fromTerritory}, {"forces", std::to_string(unitsAvailableInSector)}};
			req.prompt = "Move from " + fromTerritory + ": choose the destination territory";
			req.options = reachable;
			req.allow_none = true;
			if (reachable.empty()) return decision;   // can't happen: sources are pre-filtered
			const StepAnswer a = askStep(adapter, req, value);
			if (a == StepAnswer::Back) { goBack(); break; }
			if (a == StepAnswer::Cancel || value.empty()) return decision;
			toTerritory = value;
			asked.push_back(TO);
			step = COUNT;
			break;
		}
		case COUNT: {   // 4. How many (0 = skip moving).
			req.kind = "int";
			req.topic = "move.count";
			req.context = {{"from", fromTerritory}, {"to", toTerritory}};
			req.prompt = "How many forces to move from " + fromTerritory + " to " + toTerritory + " (0-" +
				std::to_string(unitsAvailableInSector) + ")?";
			const territory* dest = view.map.getTerritory(toTerritory);
			if (!GameMap::canEnterTerritory(dest, ctx.stormSector)) req.prompt += stormNote(ctx, dest, ctx.stormSector);
			req.int_min = 0;
			req.int_max = unitsAvailableInSector;
			const StepAnswer a = askStep(adapter, req, value);
			if (a == StepAnswer::Back) { goBack(); break; }
			if (a == StepAnswer::Cancel || !parseInt(value, totalUnits) || totalUnits <= 0) return decision;
			asked.push_back(COUNT);
			step = ELITE;
			break;
		}
		case ELITE: {   // 5. Elite split, when there are elite forces in that stack.
			eliteUnits = 0;
			step = TO_SECTOR;
			const int eliteInSector =
				view.map.getEliteUnitsInTerritorySector(fromTerritory, factionIndex, fromSector);
			if (eliteInSector <= 0) break;
			const int maxElite = std::min(totalUnits, eliteInSector);
			req.kind = "int";
			req.topic = "elite.count";
			req.prompt = "How many of those " + std::to_string(totalUnits) +
				" should be elite (0-" + std::to_string(maxElite) + ")?";
			req.int_min = 0;
			req.int_max = maxElite;
			const StepAnswer a = askStep(adapter, req, value);
			if (a == StepAnswer::Back) { goBack(); break; }
			if (a == StepAnswer::Value && !parseInt(value, eliteUnits)) eliteUnits = 0;
			eliteUnits = std::max(0, std::min(eliteUnits, maxElite));
			asked.push_back(ELITE);
			break;
		}
		case TO_SECTOR: {   // 6. Which sector there. Polar Sink has none; one safe sector needs no question.
			toSector = -1;
			step = DONE;
			const territory* dest = view.map.getTerritory(toTerritory);
			if (!dest || dest->terrain == terrainType::northPole) break;
			std::vector<int> safeDestSectors;
			std::vector<std::string> destSectorOptions;
			for (int s : dest->sectors) {
				if (GameMap::canLeaveSector(s, storm)) {
					safeDestSectors.push_back(s);
					destSectorOptions.push_back("Sector " + std::to_string(s) + stormNote(ctx, dest, s));
				}
			}
			if (safeDestSectors.empty()) return decision;
			if (safeDestSectors.size() == 1) {
				toSector = safeDestSectors[0];
				break;
			}
			req.kind = "select";
			req.topic = "move.sector";
			req.context = {{"territory", toTerritory}};
			req.prompt = "Choose destination sector in " + toTerritory + ":";
			req.options = destSectorOptions;
			const StepAnswer a = askStep(adapter, req, value);
			if (a == StepAnswer::Back) { goBack(); break; }
			if (a == StepAnswer::Cancel) return decision;
			for (std::size_t i = 0; i < destSectorOptions.size(); ++i) {
				if (destSectorOptions[i] == value) toSector = safeDestSectors[i];
			}
			if (toSector == -1) return decision;
			break;
		}
		}
	}

	decision.shouldMove    = true;
	decision.fromTerritory = fromTerritory;
	decision.toTerritory   = toTerritory;
	decision.normalUnits   = totalUnits - eliteUnits;
	decision.eliteUnits    = eliteUnits;
	decision.fromSector    = fromSector;
	decision.toSector      = toSector;
	return decision;
}

ShipAndMovePhase::MovementDecision ShipAndMovePhase::aiDecideMovement(
	PhaseContext& ctx, Player* player, int movementRange) const {

	auto view = ctx.getShipAndMoveView();
	const int me = player->getFactionIndex();

	MovementDecision decision;
	decision.shouldMove  = false;
	decision.normalUnits = 0;
	decision.eliteUnits  = 0;
	decision.fromSector  = -1;
	decision.toSector    = -1;

	int bestScore = 0;
	for (const auto& sourceName : view.map.getTerritoriesWithUnits(me)) {
		const territory* src = view.map.getTerritory(sourceName);
		if (!src) continue;
		const bool srcStronghold = isStronghold(src);
		const int srcEnemy = enemyForcesIn(ctx, sourceName, me);

		for (const auto& stack : src->unitsPresent) {
			if (stack.factionOwner != me || stack.advisor) continue;
			if (!GameMap::canLeaveSector(stack.sector, ctx.stormSector)) continue;
			// Hold strongholds: leave a garrison, and don't walk out of a fight.
			int keep = 0;
			if (srcStronghold) keep = (srcEnemy > 0) ? stack.normal_units + stack.elite_units : kGarrison;
			const int keepNormal = std::min(keep, stack.normal_units);
			const int keepElite = std::min(keep - keepNormal, stack.elite_units);
			const int normal = stack.normal_units - keepNormal;
			const int elite = stack.elite_units - keepElite;
			const int forces = normal + elite;
			if (forces <= 0) continue;

			for (const auto& name : getReachableTerritories(ctx, sourceName, stack.sector, movementRange, me)) {
				if (name == sourceName) continue;
				const territory* t = view.map.getTerritory(name);
				if (!t) continue;
				const int enemy = enemyForcesIn(ctx, name, me);
				const int mine = view.map.getCombatUnitsInTerritory(name, me);
				int score = 0;
				if (isStronghold(t)) {
					if (mine > 0 && enemy == 0) score = (mine < kGarrison) ? 12 : 0;
					else score = strongholdScore(ctx, forces + mine, enemy, enemy > 0 && blocksAWin(ctx, name, me));
				} else if (enemy == 0 && !srcStronghold) {
					const int spiceHere = view.map.getSpiceInTerritory(name);
					if (spiceHere > 0) score = std::min(10, spiceHere / 2 + 1);
				}
				if (score <= bestScore) continue;
				const int toSector = GameMap::firstSafeSector(t, ctx.stormSector);
				if (toSector == -1) continue;
				bestScore = score;
				decision.shouldMove    = true;
				decision.fromTerritory = sourceName;
				decision.fromSector    = stack.sector;
				decision.toTerritory   = name;
				decision.toSector      = toSector;
				decision.normalUnits   = normal;
				decision.eliteUnits    = elite;
			}
		}
	}
	return decision;
}
