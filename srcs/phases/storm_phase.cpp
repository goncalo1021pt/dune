#include "phases/storm_phase.hpp"
#include "factions/faction_ability.hpp"
#include "map.hpp"
#include "player.hpp"
#include "interaction/interaction_adapter.hpp"
#include "reactions/reaction_engine.hpp"
#include <algorithm>
#include <set>
#include "events/event.hpp"
#include "logger/event_logger.hpp"

void StormPhase::initializeStormDeck(std::vector<int>& stormDeck, std::mt19937& rng) {
	stormDeck = {1, 2, 3, 4, 5, 6};
	std::shuffle(stormDeck.begin(), stormDeck.end(), rng);
}

int StormPhase::drawStormCard(std::vector<int>& stormDeck, std::mt19937& rng) {
	int card = stormDeck[0];
	initializeStormDeck(stormDeck, rng);
	return card;
}

bool StormPhase::usesStormDeck(const PhaseContext& ctx) {
	return ctx.featureSettings.fremenStormDeck && ctx.playerOf("Fremen") >= 0;
}

void StormPhase::moveStorm(int sectorsToMove, int& stormSector) {
	stormSector += sectorsToMove;
	while (stormSector > TOTAL_SECTORS) stormSector -= TOTAL_SECTORS;
	while (stormSector < 1)             stormSector += TOTAL_SECTORS;
}

void StormPhase::applyStormDamage(PhaseContext& ctx, int prevSector, int move) {
	// Build the full set of sectors swept this turn (all sectors passed through
	// AND the final stopping sector).
	std::set<int> swept = GameMap::getStormSweep(prevSector, move);

	const std::vector<territory>& allTerritories = ctx.map.getTerritories();
	
	for (const auto& constTerr : allTerritories) {
		// Get mutable reference to this territory
		territory* terr = ctx.map.getTerritory(constTerr.name);
		if (terr == nullptr) continue;

		// Only sand is hit, and what the Shield Wall no longer protects.
		if (!ctx.map.stormHits(*terr)) continue;

		// Which sectors of this territory are inside the swept set?
		std::set<int> damagedSectors;
		for (int s : terr->sectors) {
			if (swept.count(s)) damagedSectors.insert(s);
		}
		if (damagedSectors.empty()) continue;

		// Process each unit stack. Stacks in safe sectors are untouched.
		// Stacks in damaged sectors are killed (or halved for Fremen).
		std::vector<unitStack> survivors;
		int totalKilled = 0;

		for (auto& stack : terr->unitsPresent) {
			if (!damagedSectors.count(stack.sector)) {
				// Safe sector — keep this stack unchanged.
				survivors.push_back(stack);
				continue;
			}

			FactionAbility* ability = ctx.getAbility(stack.factionOwner);

			if (ctx.featureSettings.fremenStormLosses && ability && ability->hasReducedStormLosses()) {
				// Fremen: kill half (round up), survivors stay in same sector.
				int killedNormal = (stack.normal_units + 1) / 2;
				int killedElite  = (stack.elite_units  + 1) / 2;
				stack.normal_units -= killedNormal;
				stack.elite_units  -= killedElite;
				if (killedNormal > 0) {
					ctx.players[stack.factionOwner]->destroyUnits(killedNormal);
				}
				if (killedElite > 0) {
					ctx.players[stack.factionOwner]->destroyEliteUnits(killedElite);
				}
				totalKilled += killedNormal + killedElite;

				if (ctx.logger && (killedNormal + killedElite) > 0) {
					ctx.logger->logDebug("Storm (sector " + std::to_string(stack.sector) +
						"): Fremen lose " + std::to_string(killedNormal + killedElite) +
						" units in " + terr->name + " (half loss)");
				}

				if (stack.normal_units > 0 || stack.elite_units > 0) {
					survivors.push_back(stack);
				}
			} else {
				// Everyone else: entire stack in the damaged sector is destroyed.
				int killedNormal = stack.normal_units;
				int killedElite = stack.elite_units;
				if (killedNormal > 0) {
					ctx.players[stack.factionOwner]->destroyUnits(killedNormal);
				}
				if (killedElite > 0) {
					ctx.players[stack.factionOwner]->destroyEliteUnits(killedElite);
				}
				int killed = killedNormal + killedElite;
				totalKilled += killed;

				if (ctx.logger && killed > 0) {
					ctx.logger->logDebug("Storm (sector " + std::to_string(stack.sector) +
						"): " + ctx.players[stack.factionOwner]->getFactionName() +
						" loses " + std::to_string(killed) +
						" units in " + terr->name);
				}
				// Stack is not pushed to survivors — it is gone.
			}
		}

		terr->unitsPresent = survivors;

		// Rulebook: "any spice in a sector over which a storm passes or stops
		// is removed". Only the hit sectors lose their spice (#119).
		int spiceLost = 0;
		for (int s : damagedSectors) {
			spiceLost += ctx.map.removeSpiceFromSector(terr->name, ctx.map.getSpiceInSector(terr->name, s), s);
		}
		if (spiceLost > 0) {
			if (ctx.logger) {
				Event e(EventType::SPICE_BLOWN,
					"The storm destroys " + std::to_string(spiceLost) + " spice in " + terr->name,
					ctx.turnNumber, "STORM");
				e.territory  = terr->name;
				e.spiceValue = spiceLost;
				ctx.logger->logEvent(e);
			}
		}

		if (ctx.logger && totalKilled > 0) {
			Event e(EventType::UNITS_KILLED,
				"The storm kills " + countOf(totalKilled, "force", "forces") + " in " + terr->name,
				ctx.turnNumber, "STORM");
			e.territory  = terr->name;
			e.unitCount  = totalKilled;
			ctx.logger->logEvent(e);
		}
	}
}

void StormPhase::execute(PhaseContext& ctx) {
	if (ctx.logger) {
		ctx.logger->logDebug("STORM Phase");
	}
	auto view = ctx.getStormView();

	auto logFremenStormPrescience = [&]() {
		if (!ctx.logger || !view.hasNextStormCard) {
			return;
		}
		const int fremen = ctx.playerOf("Fremen");
		if (fremen >= 0) {
			ctx.announceSecret(EventType::FACTION_ABILITY_USED, "",
				"Fremen foresee the storm moving " + std::to_string(view.nextStormCard) + " sectors next turn",
				{fremen}, "Fremen", "", {}, {{"storm_card", std::to_string(view.nextStormCard)}});
		}
	};

	// Storm movement (#119). Basic game: two players each dial 1-3 (0-20 for
	// the first storm, counted from the Storm Start sector); a digital
	// table rolls both dials. With the Fremen advanced advantage, the Fremen
	// draw the next move from the Storm Deck (1-6) a turn ahead, in secret.
	const bool deck = usesStormDeck(ctx);
	std::uniform_int_distribution<> firstDial(0, 20);
	std::uniform_int_distribution<> dial(1, 3);

	if (view.turnNumber == 1) {
		const int dialA = firstDial(view.rng);
		const int dialB = firstDial(view.rng);
		const int move = dialA + dialB;
		view.stormSector = kStormStartSector;
		moveStorm(move, view.stormSector);
		view.lastStormCard = move;
		view.hasNextStormCard = false;
		if (deck) {
			view.nextStormCard    = drawStormCard(view.stormDeck, view.rng);
			view.hasNextStormCard = true;
		}

		if (ctx.logger) {
			Event e(EventType::STORM_PLACED,
				"Storm placed at sector " + std::to_string(view.stormSector),
				ctx.turnNumber, "STORM");
			e.territory = std::to_string(view.stormSector);
			e.details = {{"to", std::to_string(view.stormSector)}, {"move", std::to_string(move)},
				{"dials", std::to_string(dialA) + "," + std::to_string(dialB)}};
			ctx.logger->logEvent(e);
		}
		logFremenStormPrescience();
		return;
	}

	int prevSector = view.stormSector;
	std::string dials;   // the two dials, when they moved the storm
	if (deck) {
		if (!view.hasNextStormCard) {
			view.nextStormCard    = drawStormCard(view.stormDeck, view.rng);
			view.hasNextStormCard = true;
		}
		view.lastStormCard = view.nextStormCard;
	} else {
		const int dialA = dial(view.rng);
		const int dialB = dial(view.rng);
		view.lastStormCard = dialA + dialB;
		dials = std::to_string(dialA) + "," + std::to_string(dialB);
	}
	view.hasNextStormCard = false;

	int weatherController = -1;
	if (ctx.reactions) {
		view.lastStormCard = ctx.reactions->dispatchBeforeStormMove(
			ctx, view.lastStormCard, weatherController);
		// The move is known now, but the storm hasn't moved yet.
		ctx.reactions->dispatchFamilyAtomics(ctx, prevSector, view.lastStormCard);
	}

	moveStorm(view.lastStormCard, view.stormSector);

	// The Fremen draw next turn's card now.
	if (deck) {
		view.nextStormCard    = drawStormCard(view.stormDeck, view.rng);
		view.hasNextStormCard = true;
	}

	if (ctx.logger) {
		std::string movementMsg;
		if (weatherController >= 0) {
			movementMsg = ctx.players[weatherController]->getFactionName() +
				" uses Weather Control. Storm moves " + std::to_string(view.lastStormCard);
		} else {
			movementMsg = "Storm moves " + std::to_string(view.lastStormCard);
		}

		Event e(EventType::STORM_MOVED,
			movementMsg +
			" sectors (was " + std::to_string(prevSector) +
			", now sector " + std::to_string(view.stormSector) + ")",
			ctx.turnNumber, "STORM");
		e.spiceValue = view.lastStormCard;
		e.details = {{"from", std::to_string(prevSector)}, {"to", std::to_string(view.stormSector)},
			{"move", std::to_string(view.lastStormCard)}};
		// What moved it: Weather Control, the Storm Deck or the dials.
		if (weatherController >= 0) e.details["weather_control"] = ctx.players[weatherController]->getFactionName();
		else if (!dials.empty()) e.details["dials"] = dials;
		ctx.logger->logEvent(e);
	}

	// Apply damage to all sectors swept this turn.
	applyStormDamage(ctx, prevSector, view.lastStormCard);
	logFremenStormPrescience();
}
