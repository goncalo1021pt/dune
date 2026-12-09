#include "phases/nexus.hpp"
#include "phases/spice_blow_phase.hpp"
#include "game.hpp"
#include "map.hpp"
#include <algorithm>
#include <iostream>
#include <vector>
#include <string>
#include "events/event.hpp"
#include "logger/event_logger.hpp"
#include "interaction/interaction_adapter.hpp"
#include "reactions/reaction_engine.hpp"

namespace {

int findFremenPlayerIndex(PhaseContext& ctx) {
	for (int i = 0; i < ctx.playerCount; ++i) {
		FactionAbility* ability = ctx.players[i]->getFactionAbility();
		if (ability && ability->getFactionName() == "Fremen") {
			return i;
		}
	}
	return -1;
}

std::string chooseFremenWormDestination(PhaseContext& ctx) {
	const std::vector<std::string> options = SpiceBlowPhase::getDesertTerritories(ctx.map);
	if (options.empty()) {
		return "";
	}

	int fremenIndex = findFremenPlayerIndex(ctx);
	if (ctx.reactions && fremenIndex >= 0 &&
		ctx.reactions->dispatchKaramaBlock(ctx, fremenIndex, "Worm Direction")) {
		return "";
	}

	if (ctx.adapterFor(fremenIndex)) {
		DecisionRequest req;
		req.kind = "select";
		req.actor_index = fremenIndex;
		req.prompt = "[Advanced Worm] Fremen chooses worm destination (desert only):";
		req.options = options;
		auto resp = ctx.adapter->requestDecision(req);
		if (resp && resp->valid && !resp->payload_json.empty()) {
			return resp->payload_json;
		}
		return options[0];
	}

	return options[0]; // AI default: first desert territory
}

void resolveAfterWormCardDraw(PhaseContext& ctx, SpiceDeck& deck, GameMap& map, int discardPileIndex) {
	spiceCard extraCard = deck.drawCard();
	if (extraCard.type == spiceCardType::LOCATION) {
		territory* extraTerr = map.getTerritory(extraCard.territoryName);
		if (extraTerr != nullptr) {
			int sector = extraTerr->sectors.empty() ? -1 : extraTerr->sectors[0];
			map.addSpiceToTerritory(extraCard.territoryName, extraCard.spiceAmount, sector);
			if (ctx.logger) {
				Event e(EventType::SPICE_BLOWN,
					"[After Worm] " + std::to_string(extraCard.spiceAmount) + " spice placed at " + extraCard.territoryName,
					ctx.turnNumber, "SPICE_BLOW");
				e.territory = extraCard.territoryName;
				e.spiceValue = extraCard.spiceAmount;
				ctx.logger->logEvent(e);
			}
		}
	}
	deck.discardCard(extraCard, discardPileIndex);
}

}

std::vector<std::string> SpiceBlowPhase::getDesertTerritories(const GameMap& map) {
	std::vector<std::string> result;
	for (const auto& terr : map.getTerritories()) {
		if (terr.terrain == terrainType::desert) {
			result.push_back(terr.name);
		}
	}
	return result;
}

void SpiceBlowPhase::resolveWormOnTerritory(const std::string& territoryName, GameMap& map, PhaseContext* ctxPtr) {
	territory* terr = map.getTerritory(territoryName);
	if (terr == nullptr) {
		return;
	}

	bool anyoneRode = false;
	if (ctxPtr) {
		for (int i = 0; i < ctxPtr->playerCount; ++i) {
			if (ctxPtr->players[i]->getFactionAbility()->canRideWorm()) {
				if (ctxPtr->players[i]->getFactionAbility()->onWormHitsTerritory(*ctxPtr, territoryName)) {
					anyoneRode = true;
					break;
				}
			}
		}
	}

	// Alliance power (#107): the Fremen may protect their ally from the worm.
	int protectedIdx = -1;
	if (ctxPtr) {
		const int fremen = ctxPtr->playerOf("Fremen");
		const int ally = fremen >= 0 ? map.allyOf(fremen) : -1;
		bool allyHere = false;
		for (const auto& stack : terr->unitsPresent) {
			if (stack.factionOwner == ally && stack.normal_units + stack.elite_units > 0) allyHere = true;
		}
		if (allyHere) {
			const std::string allyName = ctxPtr->players[ally]->getFactionName();
			if (ctxPtr->askYesNo(fremen, "ally.worm_protect",
					"Shai-Hulud strikes " + territoryName + ". Protect your ally " + allyName + "'s forces there?",
					true, {{"ally", allyName}, {"territory", territoryName}})) {
				protectedIdx = ally;
				ctxPtr->announce(EventType::FACTION_ABILITY_USED,
					"Fremen protect their ally " + allyName + " from Shai-Hulud in " + territoryName,
					"Fremen", territoryName);
			}
		}
	}

	// Devoured forces go to the Tleilaxu Tanks.
	int totalUnitsKilled = 0;
	for (const auto& stack : terr->unitsPresent) {
		if (stack.factionOwner == protectedIdx) continue;
		totalUnitsKilled += stack.normal_units + stack.elite_units;
		if (ctxPtr && stack.factionOwner >= 0 && stack.factionOwner < ctxPtr->playerCount) {
			if (stack.normal_units > 0) ctxPtr->players[stack.factionOwner]->destroyUnits(stack.normal_units);
			if (stack.elite_units > 0) ctxPtr->players[stack.factionOwner]->destroyEliteUnits(stack.elite_units);
		}
	}

	terr->unitsPresent.erase(
		std::remove_if(terr->unitsPresent.begin(), terr->unitsPresent.end(),
			[&](const unitStack& stack) { return stack.factionOwner != protectedIdx; }),
		terr->unitsPresent.end());
	int spiceDestroyed = map.getSpiceInTerritory(territoryName);
	map.removeAllSpiceFromTerritory(territoryName);

	if (ctxPtr && ctxPtr->logger) {
		std::string devoured;
		if (totalUnitsKilled > 0) devoured = countOf(totalUnitsKilled, "force", "forces");
		if (spiceDestroyed > 0) devoured += (devoured.empty() ? "" : " and ") + std::to_string(spiceDestroyed) + " spice";
		std::string msg = devoured.empty() ? "Shai-Hulud finds nothing to devour in " + territoryName
			: "Shai-Hulud devours " + devoured + " in " + territoryName;
		if (anyoneRode) msg += "; the Fremen ride it away";
		Event e(EventType::UNITS_KILLED, msg, ctxPtr->turnNumber, "SPICE_BLOW");
		e.territory = territoryName;
		e.unitCount = totalUnitsKilled;
		e.spiceValue = spiceDestroyed;
		ctxPtr->logger->logEvent(e);
	}
}

void SpiceBlowPhase::execute(PhaseContext& ctx) {
	if (ctx.logger) {
		ctx.logger->logDebug("SPICE_BLOW Phase");
	}

	// Get minimal view (only what this phase needs)
	auto view = ctx.getSpiceBlowView();
	bool nexus = false;

	const int blowCount = view.spiceDeck.isUsingExtendedSpiceBlow() ? 2 : 1;

	for (int blowIndex = 0; blowIndex < blowCount; ++blowIndex) {
		spiceCard card = view.spiceDeck.drawCard();
		const int discardPileIndex = view.spiceDeck.isUsingExtendedSpiceBlow() ? blowIndex : 0;
		const std::vector<spiceCard>& targetDiscardPile =
			(view.spiceDeck.isUsingExtendedSpiceBlow() && discardPileIndex == 1) 
				? view.spiceDeck.getDiscardPileB() 
				: view.spiceDeck.getDiscardPileA();

		if (card.type == spiceCardType::WORM) {
			if (ctx.logger) {
				ctx.logger->logDebug("Draw " + std::to_string(blowIndex + 1) + ": WORM");
			}

			// Shai-Hulud after the first turn brings a Nexus at the end of the phase.
			if (view.turnNumber > 1) nexus = true;

			if (targetDiscardPile.empty()) {
				ctx.announce(EventType::WORM_APPEARED, "Shai-Hulud appears, but there is nothing to devour yet");
			} else {
				const spiceCard& topDiscardCard = targetDiscardPile.back();
				if (topDiscardCard.type != spiceCardType::LOCATION) {
					bool handledAdvancedDoubleWorm = false;
					if (ctx.featureSettings.advancedFactionAbilities && topDiscardCard.type == spiceCardType::WORM) {
						const int fremenIdx = findFremenPlayerIndex(ctx);
						if (fremenIdx >= 0) {
							std::string chosenTerritory = chooseFremenWormDestination(ctx);
							if (!chosenTerritory.empty()) {
								handledAdvancedDoubleWorm = true;
								ctx.announce(EventType::WORM_APPEARED,
									"Shai-Hulud appears again: Fremen send it to " + chosenTerritory,
									"Fremen", chosenTerritory);
								resolveWormOnTerritory(chosenTerritory, view.map, &ctx);
								resolveAfterWormCardDraw(ctx, view.spiceDeck, view.map, discardPileIndex);
							}
						}
					}

					if (!handledAdvancedDoubleWorm) {
						ctx.announce(EventType::WORM_APPEARED, "Shai-Hulud appears again, with no effect");
					}
				} else {
					territory* targetTerritory = view.map.getTerritory(topDiscardCard.territoryName);
					if (targetTerritory == nullptr) {
						if (ctx.logger) {
							ctx.logger->logDebug("Worm with no effect (invalid territory)");
						}
					} else {
						// Worm resolves REGARDLESS of spice - it kills units even on barren territories
						ctx.announce(EventType::WORM_APPEARED,
							"Shai-Hulud strikes " + topDiscardCard.territoryName, "", topDiscardCard.territoryName);
						resolveWormOnTerritory(topDiscardCard.territoryName, view.map, &ctx);

						resolveAfterWormCardDraw(ctx, view.spiceDeck, view.map, discardPileIndex);
					}
				}
			}

			view.spiceDeck.discardCard(card, discardPileIndex);
			continue;
		}

		territory* terr = view.map.getTerritory(card.territoryName);
		if (terr == nullptr) {
			if (ctx.logger) {
				ctx.logger->logDebug("Draw " + std::to_string(blowIndex + 1) + ": invalid territory card");
			}
			view.spiceDeck.discardCard(card, discardPileIndex);
			continue;
		}

		int sector = terr->sectors.empty() ? -1 : terr->sectors[0];
		view.map.addSpiceToTerritory(card.territoryName, card.spiceAmount, sector);

		if (ctx.logger) {
			Event e(EventType::SPICE_BLOWN,
				"Spice blow: " + std::to_string(card.spiceAmount) + " spice in " + card.territoryName,
				ctx.turnNumber, "SPICE_BLOW");
			e.territory = card.territoryName;
			e.spiceValue = card.spiceAmount;
			ctx.logger->logEvent(e);
		}

		view.spiceDeck.discardCard(card, discardPileIndex);
	}

	if (nexus) runNexus(ctx);
}
