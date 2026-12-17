#include "phases/mentat_pause_phase.hpp"
#include "phases/phase_context.hpp"
#include "map.hpp"
#include "player.hpp"
#include "factions/bene_gesserit_ability.hpp"
#include "logger/event_logger.hpp"
#include "events/event.hpp"

#include <algorithm>
#include <string>
#include <vector>

int MentatPausePhase::countCitiesControlled(PhaseContext& ctx, int factionIndex) {
	auto view = ctx.getMentatPauseView();
	int citiesControlled = 0;

	// Count all territories that are cities and controlled by this faction
	for (const auto& territory : view.map.getTerritories()) {
		if (territory.terrain == terrainType::city && view.map.isControlled(territory.name, factionIndex)) {
			citiesControlled++;
		}
	}

	return citiesControlled;
}

bool MentatPausePhase::checkVictory(PhaseContext& ctx) {
	auto view = ctx.getMentatPauseView();

	const std::vector<int> side = winningSide(view.map, static_cast<int>(view.players.size()),
		ctx.featureSettings.allianceStrongholds, ctx.featureSettings.contestedStrongholdsDontCount);
	if (side.empty()) return false;
	int held = 0;
	for (int p : side) held += countCitiesControlled(ctx, p);

	BeneGesseritAbility* beneAbility = nullptr;
	int beneIndex = -1;
	for (size_t j = 0; j < view.players.size(); ++j) {
		if (auto* bg = dynamic_cast<BeneGesseritAbility*>(view.players[j]->getFactionAbility())) {
			beneAbility = bg;
			beneIndex = static_cast<int>(j);
		}
	}

	// The Bene Gesserit win alone if they predicted this winner (alone or
	// as an ally) on this turn.
	for (int p : side) {
		if (beneAbility && beneAbility->predictionMatches(view.players[p]->getFactionName(), ctx.turnNumber)) {
			const std::string msg = "Bene Gesserit reveal their prediction (" + beneAbility->getPredictedFaction() +
				" on turn " + std::to_string(beneAbility->getPredictedTurn()) + ") and win alone!";
			ctx.announce(EventType::GAME_ENDED, msg, view.players[beneIndex]->getFactionName(), "",
				{{"winners", view.players[beneIndex]->getFactionName()}});
			return true;
		}
	}

	std::string names;
	for (size_t k = 0; k < side.size(); ++k) {
		names += (k ? "," : "") + view.players[side[k]]->getFactionName();
	}
	const std::string msg = side.size() == 2
		? view.players[side[0]]->getFactionName() + " and " + view.players[side[1]]->getFactionName() +
			" hold " + std::to_string(held) + " strongholds and win together!"
		: view.players[side[0]]->getFactionName() + " controls " + std::to_string(held) + " cities and wins!";
	ctx.announce(EventType::GAME_ENDED, msg, view.players[side[0]]->getFactionName(), "", {{"winners", names}});
	return true;
}

std::vector<int> MentatPausePhase::winningSide(const GameMap& map, int playerCount, int allianceStrongholds,
	bool contestedDontCount) {
	auto contested = [&](const std::string& t, int p) {
		for (int q = 0; q < playerCount; ++q) {
			if (q != p && q != map.allyOf(p) && map.getCombatUnitsInTerritory(t, q) > 0) return true;
		}
		return false;
	};
	auto held = [&](int p) {
		int n = 0;
		for (const auto& t : map.getTerritories()) {
			if (t.terrain == terrainType::city && map.isControlled(t.name, p) &&
					!(contestedDontCount && contested(t.name, p))) ++n;
		}
		return n;
	};
	for (int p = 0; p < playerCount; ++p) {
		const int ally = map.allyOf(p);
		if (ally < 0) {
			if (held(p) >= 3) return {p};
		} else if (ally > p) {
			if (held(p) + held(ally) >= allianceStrongholds) return {p, ally};
		}
	}
	return {};
}

void MentatPausePhase::execute(PhaseContext& ctx) {
	if (ctx.logger) {
		ctx.logger->logDebug("MENTAT_PAUSE Phase");
	}

	auto view = ctx.getMentatPauseView();

	// Report city control status
	if (ctx.logger) {
		ctx.logger->logDebug("City Control Status:");
	}
	for (size_t i = 0; i < view.players.size(); ++i) {
		int citiesControlled = countCitiesControlled(ctx, i);
		if (ctx.logger) {
			std::string statusMsg = "  " + view.players[i]->getFactionName() + ": " + 
				std::to_string(citiesControlled) + "/3 cities";
			ctx.logger->logDebug(statusMsg);
		}
	}

	// Everyone counts the strongholds before anyone claims victory (#156).
	std::map<std::string, std::string> held = {{"needed", "3"},
		{"needed_allied", std::to_string(ctx.featureSettings.allianceStrongholds)}};
	std::string summary;
	for (const auto& t : view.map.getTerritories()) {
		if (t.terrain != terrainType::city) continue;
		std::string holders;
		for (size_t i = 0; i < view.players.size(); ++i) {
			if (!view.map.isControlled(t.name, static_cast<int>(i))) continue;
			holders += (holders.empty() ? "" : ",") + view.players[i]->getFactionName();
		}
		held[t.name] = holders;
	}
	for (size_t i = 0; i < view.players.size(); ++i) {
		const int n = countCitiesControlled(ctx, static_cast<int>(i));
		if (n > 0) summary += (summary.empty() ? "" : ", ") + view.players[i]->getFactionName() + " " + std::to_string(n);
	}
	ctx.announce(EventType::STRONGHOLDS_COUNTED,
		summary.empty() ? std::string("Nobody holds a stronghold") : "Strongholds held: " + summary, "", "", held);

	// Check for victory
	if (checkVictory(ctx)) {
		ctx.gameEnded = true;
	}
}
