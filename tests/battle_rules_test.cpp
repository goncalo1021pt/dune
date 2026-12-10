// Battle and occupancy rules (#120, 2019 rulebook):
// - only strongholds are limited to two factions (also when moving through);
// - the aggressor fights every opponent in a territory, in the order they
//   pick, until one side is left;
// - a player with no leader or Cheap Hero still fights, without cards;
// - a leader fights in one territory per phase;
// - nobody moves or ships into a sector in storm, whatever the terrain.

#include "doctest/doctest.h"
#include "cards/spice_deck.hpp"
#include "cards/traitor_deck.hpp"
#include "cards/treachery_deck.hpp"
#include "game.hpp"
#include "interaction/interaction_adapter.hpp"
#include "map.hpp"
#include "phases/battle_phase.hpp"
#include "phases/phase_context.hpp"
#include "player.hpp"

#include <random>
#include <set>
#include <string>
#include <vector>

namespace {

struct Picker : IInteractionAdapter {
	std::vector<DecisionRequest> asked;
	std::string opponent;   // answer to battle.opponent
	std::optional<DecisionResponse> requestDecision(const DecisionRequest& req) override {
		asked.push_back(req);
		DecisionResponse r;
		r.correlation_id = req.correlation_id;
		if (req.topic == "battle.opponent") r.payload_json = opponent;
		else if (req.kind == "int") r.payload_json = std::to_string(req.int_max);
		else if (req.kind == "yn") r.payload_json = "n";
		else r.payload_json = req.options.empty() ? "" : req.options.front();
		return r;
	}
};

// Atreides, Harkonnen and Fremen, each with one leader of strength 1, and a
// Battle phase to run.
struct Table {
	std::mt19937 rng{11};
	int turn = 2;
	gamePhase phase = gamePhase::BATTLE;
	Player a{0, "Atreides"}, h{1, "Harkonnen"}, f{2, "Fremen"};
	std::vector<Player*> players{&a, &h, &f};
	GameMap map;
	int stormSector = 12, lastStorm = 0, nextStorm = 0;
	bool hasNextStorm = false, bgCharity = false;
	std::vector<int> stormDeck, turnOrder{0, 1, 2};
	SpiceDeck spice{rng};
	TreacheryDeck treachery{rng};
	TraitorDeck traitors{rng};
	std::vector<bool> human{false, false, false};
	Picker picker;

	Table() {
		map.initializeMap();
		for (Player* p : players) p->addLeader(Leader(p->getFactionName() + " leader", 1));
	}
	void place(Player& p, const std::string& terr, int n, int sector) {
		map.addUnitsToTerritory(terr, p.getFactionIndex(), n, 0, sector);
		p.deployUnits(n);
	}
	void battle() {
		PhaseContext ctx(turn, phase, players, 3, map, stormSector, lastStorm, nextStorm, hasNextStorm,
			stormDeck, spice, treachery, traitors, turnOrder, bgCharity, rng, false, nullptr, &picker);
		ctx.humanSeats = &human;
		BattlePhase().execute(ctx);
	}
	std::set<int> factionsIn(const std::string& terr) const {
		std::set<int> out;
		for (int i = 0; i < 3; ++i) {
			if (map.getCombatUnitsInTerritory(terr, i) > 0) out.insert(i);
		}
		return out;
	}
};

} // namespace

TEST_SUITE("BattleRules") {

TEST_CASE("only strongholds are limited to two factions") {
	GameMap map;
	map.initializeMap();
	map.addUnitsToTerritory("The Minor Erg", 0, 2, 0, 6);
	map.addUnitsToTerritory("The Minor Erg", 1, 2, 0, 6);
	CHECK(map.canAddFactionToTerritory("The Minor Erg", 2));
	map.addUnitsToTerritory("Carthag", 0, 2, 0, 11);
	map.addUnitsToTerritory("Carthag", 1, 2, 0, 11);
	CHECK_FALSE(map.canAddFactionToTerritory("Carthag", 2));
	CHECK(map.strongholdFull("Carthag", 2));
	CHECK(map.canAddFactionToTerritory("Carthag", 0));   // already there
	CHECK_FALSE(map.strongholdFull("The Minor Erg", 2));
}

TEST_CASE("nobody enters a sector in storm, rock and cities included") {
	GameMap map;
	map.initializeMap();
	CHECK_FALSE(GameMap::canEnterTerritory(map.getTerritory("Carthag"), 11));
	CHECK(GameMap::canEnterTerritory(map.getTerritory("Carthag"), 12));
	CHECK_FALSE(GameMap::canEnterTerritory(map.getTerritory("Rim Wall West"), 9));
	// Pasty Mesa (rock, 5-8) under the storm in 5: enter elsewhere.
	CHECK(GameMap::canEnterTerritory(map.getTerritory("Pasty Mesa"), 5));
	CHECK(GameMap::firstSafeSector(map.getTerritory("Pasty Mesa"), 5) == 6);
	CHECK(GameMap::canEnterTerritory(map.getTerritory("Polar Sink"), 1));
}

TEST_CASE("the aggressor fights everyone in the territory until one side is left") {
	Table t;
	t.place(t.a, "The Minor Erg", 5, 6);
	t.place(t.h, "The Minor Erg", 3, 6);
	t.place(t.f, "The Minor Erg", 2, 7);
	t.battle();
	CHECK(t.factionsIn("The Minor Erg").size() <= 1);
}

TEST_CASE("a human aggressor picks the order") {
	Table t;
	t.human = {true, false, false};
	t.picker.opponent = "Fremen";
	t.place(t.a, "The Minor Erg", 5, 6);
	t.place(t.h, "The Minor Erg", 3, 6);
	t.place(t.f, "The Minor Erg", 2, 7);
	t.battle();
	bool asked = false;
	for (const DecisionRequest& req : t.picker.asked) {
		if (req.topic != "battle.opponent") continue;
		asked = true;
		CHECK(req.actor_index == 0);
		CHECK(req.context.at("territory") == "The Minor Erg");
		CHECK(req.options == std::vector<std::string>{"Harkonnen", "Fremen"});
		break;
	}
	CHECK(asked);
	CHECK(t.factionsIn("The Minor Erg").size() <= 1);
}

TEST_CASE("no leader and no Cheap Hero: the battle still happens, without cards") {
	Table t;
	t.a.killLeader(0);
	t.a.addTreacheryCard("Crysknife");
	t.place(t.a, "The Minor Erg", 3, 6);
	t.place(t.h, "The Minor Erg", 3, 6);
	t.battle();
	CHECK(t.factionsIn("The Minor Erg").size() == 1);
	// The card stayed in hand: nothing could be played.
	CHECK(t.a.getTreacheryCards() == std::vector<std::string>{"Crysknife"});
}

TEST_CASE("a leader fights in one territory per phase") {
	Table t;
	t.place(t.a, "The Minor Erg", 3, 6);
	t.place(t.h, "The Minor Erg", 3, 6);
	t.place(t.a, "Pasty Mesa", 3, 6);
	t.place(t.f, "Pasty Mesa", 3, 6);
	t.human = {true, false, false};
	t.battle();
	int leaderQuestions = 0;
	for (const DecisionRequest& req : t.picker.asked) {
		if (req.topic != "battle.leader") continue;
		++leaderQuestions;
		// The one leader is offered for the first battle only.
		if (leaderQuestions > 1) CHECK(req.options.empty());
	}
	CHECK(leaderQuestions == 1);
}

}
