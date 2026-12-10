// Storm rules (#119, 2019 rulebook): no battles in the storm or across it;
// the storm removes spice only in the sectors it hits; it moves by two
// random 1-3 dials (0-20 for the first storm), or by the Fremen's Storm
// Deck with their advanced advantage.

#include "doctest/doctest.h"
#include "cards/spice_deck.hpp"
#include "cards/traitor_deck.hpp"
#include "cards/treachery_deck.hpp"
#include "events/event_recorder.hpp"
#include "game.hpp"
#include "map.hpp"
#include "phases/battle_phase.hpp"
#include "phases/phase_context.hpp"
#include "phases/storm_phase.hpp"
#include "player.hpp"
#include "settings.hpp"

#include <nlohmann/json.hpp>

#include <random>
#include <sstream>
#include <string>
#include <vector>

using json = nlohmann::json;

namespace {

std::vector<json> runEvents(Game& g) {
	EventRecorder rec;
	rec.attach(g.getEventBus());
	g.runGame();
	std::string dump = rec.dumpJsonLines();
	rec.detach();
	std::vector<json> out;
	std::istringstream in(dump);
	for (std::string line; std::getline(in, line);) {
		if (!line.empty()) out.push_back(json::parse(line));
	}
	return out;
}

int sectorsBetween(int from, int to) {
	return ((to - from) % TOTAL_SECTORS + TOTAL_SECTORS) % TOTAL_SECTORS;
}

} // namespace

TEST_SUITE("StormRules") {

// The Minor Erg spans sectors 5-8.
TEST_CASE("no battle in the storm sector or across it") {
	GameMap map;
	map.initializeMap();
	const std::string erg = "The Minor Erg";
	map.addUnitsToTerritory(erg, 0, 3, 0, 5);
	map.addUnitsToTerritory(erg, 1, 3, 0, 8);
	CHECK(BattlePhase::canBattle(map, erg, 0, 1, 12));   // storm elsewhere
	CHECK_FALSE(BattlePhase::canBattle(map, erg, 0, 1, 6));   // storm between them
	CHECK_FALSE(BattlePhase::canBattle(map, erg, 0, 1, 7));
	CHECK_FALSE(BattlePhase::canBattle(map, erg, 0, 1, 5));   // one of them in the storm
	CHECK_FALSE(BattlePhase::canBattle(map, erg, 0, 1, 8));

	// Same side of the storm: they fight.
	map.addUnitsToTerritory(erg, 1, 2, 0, 6);
	CHECK(BattlePhase::canBattle(map, erg, 0, 1, 7));
	CHECK(BattlePhase::canBattle(map, erg, 1, 0, 7));
	CHECK_FALSE(BattlePhase::canBattle(map, erg, 0, 1, 6));   // 1's sector-6 stack is in the storm
}

TEST_CASE("the storm removes spice only in the sectors it passes over") {
	std::mt19937 rng(3);
	int turn = 2, stormSector = 3, lastStorm = 0, nextStorm = 0;
	gamePhase phase = gamePhase::STORM;
	bool hasNext = false, bgCharity = false;
	std::vector<int> stormDeck, turnOrder{0};
	Player p0(0, "Atreides");
	std::vector<Player*> players{&p0};
	GameMap map;
	SpiceDeck spice(rng);
	TreacheryDeck treachery(rng);
	TraitorDeck traitors(rng);
	map.initializeMap();
	map.removeAllSpiceFromTerritory("The Minor Erg");
	map.addSpiceToTerritory("The Minor Erg", 6, 5);
	map.addSpiceToTerritory("The Minor Erg", 4, 8);
	PhaseContext ctx(turn, phase, players, 1, map, stormSector, lastStorm, nextStorm, hasNext,
		stormDeck, spice, treachery, traitors, turnOrder, bgCharity, rng);
	// From sector 3, moving 3: passes 4 and 5, stops on 6.
	StormPhase().applyStormDamage(ctx, 3, 3);
	CHECK(map.getSpiceInSector("The Minor Erg", 5) == 0);
	CHECK(map.getSpiceInSector("The Minor Erg", 8) == 4);
	CHECK(map.getSpiceInTerritory("The Minor Erg") == 4);
}

TEST_CASE("basic game: two 1-3 dials move the storm, and nobody foresees it") {
	int moves[7] = {};
	for (unsigned int seed = 1; seed <= 30; ++seed) {
		CAPTURE(seed);
		Game g(6, seed, false);   // default settings: basic game
		int sector = 0;
		for (const json& e : runEvents(g)) {
			const std::string type = e["type"];
			const std::string msg = e.value("message", "");
			CHECK(e.value("private_message", "").find("foresee the storm") == std::string::npos);
			if (type == "STORM_PLACED") {
				sector = std::stoi(std::string(e["details"]["to"]));
				// 0-40 sectors from the Storm Start sector.
				CHECK(sector >= 1);
			} else if (type == "STORM_MOVED") {
				const int to = std::stoi(std::string(e["details"]["to"]));
				const int moved = sectorsBetween(sector, to);
				if (msg.find("Weather Control") == std::string::npos) {
					CHECK(moved >= 2);
					CHECK(moved <= 6);
					++moves[moved];
				}
				sector = to;
			}
		}
	}
	// 4 is the likeliest total of two 1-3 dials.
	CHECK(moves[4] > moves[2]);
	CHECK(moves[4] > moves[6]);
}

TEST_CASE("Fremen advanced: the Storm Deck moves the storm and the Fremen see it first") {
	int ones = 0, foresee = 0;
	for (unsigned int seed = 1; seed <= 30; ++seed) {
		CAPTURE(seed);
		Game g(6, seed, false, testingFeatureSettings());
		int sector = 0;
		for (const json& e : runEvents(g)) {
			const std::string type = e["type"];
			const std::string msg = e.value("message", "");
			if (e.value("private_message", "").find("Fremen foresee the storm") == 0) {
				++foresee;
				// Secret: only the Fremen (seat 2) know it.
				REQUIRE(e.contains("known_by"));
				CHECK(e["known_by"] == json::array({2}));
			}
			if (type == "STORM_PLACED") sector = std::stoi(std::string(e["details"]["to"]));
			if (type == "STORM_MOVED") {
				const int to = std::stoi(std::string(e["details"]["to"]));
				const int moved = sectorsBetween(sector, to);
				if (msg.find("Weather Control") == std::string::npos) {
					CHECK(moved >= 1);
					CHECK(moved <= 6);
					if (moved == 1) ++ones;
				}
				sector = to;
			}
		}
	}
	CHECK(ones > 0);       // impossible with two dials
	CHECK(foresee > 0);
}

}
