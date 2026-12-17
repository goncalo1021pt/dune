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

// An extra sandworm (Fremen advanced advantage): the Fremen send it to any
// sand territory. The AI picks the one with the most enemy forces (not
// theirs or their ally's), then the most spice.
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

	if (IInteractionAdapter* adapter = ctx.adapterFor(fremenIndex)) {
		DecisionRequest req;
		req.kind = "select";
		req.actor_index = fremenIndex;
		req.topic = "spice.worm_destination";
		req.prompt = "Another Shai-Hulud: choose the sand territory it strikes";
		req.options = options;
		auto resp = adapter->requestDecision(req);
		if (resp && resp->valid &&
			std::find(options.begin(), options.end(), resp->payload_json) != options.end()) {
			return resp->payload_json;
		}
		return options[0];
	}

	const int ally = ctx.map.allyOf(fremenIndex);
	std::string best = options[0];
	int bestForces = -1, bestSpice = -1;
	for (const auto& name : options) {
		const territory* t = ctx.map.getTerritory(name);
		if (t == nullptr) continue;
		int forces = 0;
		for (const auto& stack : t->unitsPresent) {
			if (stack.factionOwner != fremenIndex && stack.factionOwner != ally)
				forces += stack.normal_units + stack.elite_units;
		}
		const int spice = ctx.map.getSpiceInTerritory(name);
		if (forces > bestForces || (forces == bestForces && spice > bestSpice)) {
			best = name;
			bestForces = forces;
			bestSpice = spice;
		}
	}
	return best;
}

// The territory of the last territory card on a discard pile ("" if none):
// where a pile's first Shai-Hulud strikes.
std::string lastTerritoryOn(const std::vector<spiceCard>& pile) {
	for (auto it = pile.rbegin(); it != pile.rend(); ++it) {
		if (it->type == spiceCardType::LOCATION) return it->territoryName;
	}
	return "";
}

}

std::vector<std::string> SpiceBlowPhase::foresee(SpiceDeck& deck, int count, bool fremenPlaceWorms) {
	const bool doubleBlow = deck.isUsingExtendedSpiceBlow();
	std::string last[2] = {lastTerritoryOn(deck.getDiscardPileA()), lastTerritoryOn(deck.getDiscardPileB())};
	const int blowsPerTurn = doubleBlow ? 2 : 1;
	int blow = 0;            // this turn's blows first, then later turns'
	bool wormSeen = false;
	std::vector<std::string> out;
	for (const spiceCard& c : deck.peekNextCards(count)) {
		const int pile = doubleBlow ? blow % 2 : 0;
		const std::string where = blow >= blowsPerTurn ? "the spice blow after that"
			: doubleBlow ? std::string("spice blow ") + (pile == 0 ? "A" : "B") : "the next spice blow";
		std::string what;
		if (c.type == spiceCardType::WORM) {
			if (!wormSeen) {
				what = last[pile].empty() ? "Shai-Hulud, with nothing to devour" : "Shai-Hulud, striking " + last[pile];
			} else {
				what = fremenPlaceWorms ? "another Shai-Hulud, sent where the Fremen choose"
					: "another Shai-Hulud, with no effect";
			}
			wormSeen = true;
		} else {
			what = std::to_string(c.spiceAmount) + " spice in " + c.territoryName;
			last[pile] = c.territoryName;
			wormSeen = false;
			++blow;
		}
		out.push_back(where + ": " + what);
	}
	return out;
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

	// Each blow turns over cards until a territory card (rulebook). With the
	// double blow the first goes on discard pile A and the second on pile B.
	// A pile's first Shai-Hulud strikes the pile's last territory; every
	// further one in the same blow does nothing, or, with the Fremen advanced
	// advantage, strikes the sand territory the Fremen choose. On the first
	// turn worms are set aside and shuffled back afterwards.
	const bool doubleBlow = view.spiceDeck.isUsingExtendedSpiceBlow();
	const int blowCount = doubleBlow ? 2 : 1;
	const bool firstTurn = view.turnNumber <= 1;
	const bool fremenPlaceWorms = ctx.featureSettings.fremenExtraWorms && findFremenPlayerIndex(ctx) >= 0;
	std::vector<spiceCard> setAside;
	// Each card turned over is one event that says which card it was (#155).
	auto turned = [&](const spiceCard& card, int pile) {
		std::map<std::string, std::string> d = {{"card", card.type == spiceCardType::WORM ? "Shai-Hulud" : card.territoryName}};
		if (doubleBlow) d["pile"] = pile == 0 ? "A" : "B";
		return d;
	};

	for (int blowIndex = 0; blowIndex < blowCount; ++blowIndex) {
		const int pile = doubleBlow ? blowIndex : 0;
		bool wormSeen = false;
		for (int guard = 0; guard < 200; ++guard) {
			spiceCard card = view.spiceDeck.drawCard();
			if (card.type == spiceCardType::WORM) {
				if (firstTurn) {
					setAside.push_back(card);
					ctx.announce(EventType::WORM_APPEARED, "Shai-Hulud is set aside (no worms on the first turn)", "", "",
						turned(card, pile));
					continue;
				}
				nexus = true;
				if (!wormSeen) {
					wormSeen = true;
					const std::string target = lastTerritoryOn(pile == 1 ? view.spiceDeck.getDiscardPileB()
						: view.spiceDeck.getDiscardPileA());
					if (target.empty() || view.map.getTerritory(target) == nullptr) {
						ctx.announce(EventType::WORM_APPEARED, "Shai-Hulud appears, but there is nothing to devour yet", "", "",
							turned(card, pile));
					} else {
						ctx.announce(EventType::WORM_APPEARED, "Shai-Hulud strikes " + target, "", target, turned(card, pile));
						resolveWormOnTerritory(target, view.map, &ctx);
					}
				} else {
					const std::string target = fremenPlaceWorms ? chooseFremenWormDestination(ctx) : "";
					if (target.empty()) {
						ctx.announce(EventType::WORM_APPEARED, "Shai-Hulud appears again, with no effect", "", "", turned(card, pile));
					} else {
						ctx.announce(EventType::WORM_APPEARED,
							"Shai-Hulud appears again: Fremen send it to " + target, "Fremen", target, turned(card, pile));
						resolveWormOnTerritory(target, view.map, &ctx);
					}
				}
				view.spiceDeck.discardCard(card, pile);
				continue;
			}

			territory* terr = view.map.getTerritory(card.territoryName);
			if (terr != nullptr) {
				// Rulebook: spice goes "in the sector containing the Spice Blow
				// icon. If the Spice Blow icon is currently in storm, no spice
				// is placed that turn."
				const int sector = terr->spiceSector;
				const bool inStorm = sector == ctx.stormSector;
				if (!inStorm) view.map.addSpiceToTerritory(card.territoryName, card.spiceAmount, sector);
				if (ctx.logger) {
					Event e(EventType::SPICE_BLOWN,
						inStorm ? "Spice blow in " + card.territoryName + ": the storm is over it, so no spice"
							: "Spice blow: " + std::to_string(card.spiceAmount) + " spice in " + card.territoryName,
						ctx.turnNumber, "SPICE_BLOW");
					e.territory = card.territoryName;
					e.spiceValue = inStorm ? 0 : card.spiceAmount;
					e.details = turned(card, pile);
					e.details["spice"] = std::to_string(card.spiceAmount);
					if (inStorm) e.details["in_storm"] = "1";
					ctx.logger->logEvent(e);
				}
			}
			view.spiceDeck.discardCard(card, pile);
			break;
		}
	}
	view.spiceDeck.returnToDeck(setAside);

	if (nexus) runNexus(ctx);
}
