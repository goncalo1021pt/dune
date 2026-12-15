// The Shield Wall shelters the Imperial Basin, Arrakeen and Carthag from the
// storm until Family Atomics destroys it. The card is played once the storm's
// move is known, after Weather Control, by a player who can reach the wall.

#include "doctest/doctest.h"
#include "cards/spice_deck.hpp"
#include "cards/traitor_deck.hpp"
#include "cards/treachery_deck.hpp"
#include "events/event.hpp"
#include "factions/atreides_ability.hpp"
#include "factions/harkonnen_ability.hpp"
#include "game.hpp"
#include "interaction/interaction_adapter.hpp"
#include "logger/event_logger.hpp"
#include "map.hpp"
#include "phases/phase_context.hpp"
#include "phases/storm_phase.hpp"
#include "player.hpp"
#include "reactions/reaction_engine.hpp"

#include <algorithm>
#include <memory>
#include <random>
#include <string>
#include <vector>

namespace {

struct Log : EventLogger {
	std::vector<std::string> lines;
	void logEvent(const Event& e) override { lines.push_back(e.message); }
	void logError(const std::string&) override {}
	void logDebug(const std::string&) override {}
};

// Says yes to every card; the storm moves 6 with Weather Control.
struct Yes : IInteractionAdapter {
	std::vector<DecisionRequest> asked;
	std::optional<DecisionResponse> requestDecision(const DecisionRequest& req) override {
		asked.push_back(req);
		DecisionResponse r;
		r.correlation_id = req.correlation_id;
		r.payload_json = req.kind == "yn" ? "y" : "6";
		return r;
	}
	int count(const std::string& topic) const {
		return static_cast<int>(std::count_if(asked.begin(), asked.end(),
			[&](const DecisionRequest& r) { return r.topic == topic; }));
	}
};

// Seat 0 Atreides (human) with Family Atomics, seat 1 Harkonnen. The storm is
// in sector 6: a move of 6 passes Arrakeen (10) and Carthag (11).
struct Table {
	std::mt19937 rng{2};
	int turn = 3;
	gamePhase phase = gamePhase::STORM;
	Player a{0, "Atreides"}, h{1, "Harkonnen"};
	std::vector<Player*> players{&a, &h};
	GameMap map;
	int stormSector = 6, lastStorm = 0, nextStorm = 0;
	bool hasNextStorm = false, bgCharity = false;
	std::vector<int> stormDeck{1, 2, 3, 4, 5, 6}, turnOrder{0, 1};
	SpiceDeck spice{rng};
	TreacheryDeck treachery{rng};
	TraitorDeck traitors{rng};
	Log log;
	Yes yes;
	ReactionEngine reactions;
	GameFeatureSettings rules;
	std::vector<bool> human{true, false};
	std::unique_ptr<PhaseContext> ctx;

	Table() {
		a.setFactionAbility(std::make_unique<AtreidesAbility>());
		h.setFactionAbility(std::make_unique<HarkonnenAbility>());
		a.addTreacheryCard("Family Atomics");
		map.initializeMap();
		ctx = std::make_unique<PhaseContext>(turn, phase, players, 2, map, stormSector, lastStorm, nextStorm,
			hasNextStorm, stormDeck, spice, treachery, traitors, turnOrder, bgCharity, rng, true, &log, &yes,
			&reactions, rules);
		ctx->humanSeats = &human;
	}
	void place(int seat, const std::string& where, int n, int sector) {
		players[seat]->setUnitsReserve(players[seat]->getUnitsReserve() + n);
		players[seat]->deployUnits(n);
		map.addUnitsToTerritory(where, seat, n, 0, sector);
	}
	void storm() { StormPhase().execute(*ctx); }
};

} // namespace

TEST_SUITE("FamilyAtomics") {

TEST_CASE("the Shield Wall shelters the Imperial Basin, Arrakeen and Carthag until it is destroyed") {
	for (bool destroyed : {false, true}) {
		CAPTURE(destroyed);
		Table t;
		if (destroyed) t.map.destroyShieldWall();
		for (const char* name : {"Imperial Basin", "Arrakeen", "Carthag"}) {
			CHECK(t.map.stormHits(*t.map.getTerritory(name)) == destroyed);
		}
		CHECK(t.map.stormHits(*t.map.getTerritory("The Minor Erg")));
		CHECK_FALSE(t.map.stormHits(*t.map.getTerritory("Sietch Tabr")));
		CHECK_FALSE(t.map.stormHits(*t.map.getTerritory("Shield Wall")));
		CHECK_FALSE(t.map.stormHits(*t.map.getTerritory("Polar Sink")));
		t.place(1, "Imperial Basin", 4, 10);
		StormPhase().applyStormDamage(*t.ctx, 6, 6);
		CHECK(t.map.getUnitsInTerritory("Imperial Basin", 1) == (destroyed ? 0 : 4));
	}
}

TEST_CASE("Weather Control, then Family Atomics, from next to the wall") {
	Table t;
	t.a.addTreacheryCard("Weather Control");
	t.place(0, "False Wall East", 5, 8);
	t.place(1, "Shield Wall", 2, 8);
	t.place(1, "Arrakeen", 6, 10);
	t.place(1, "Carthag", 3, 11);
	t.storm();
	REQUIRE(t.yes.count("storm.family_atomics") == 1);
	// Asked knowing where the storm goes.
	CHECK(t.yes.asked.back().context.at("move") == "6");
	CHECK(t.yes.asked.back().context.at("to") == "12");
	CHECK(t.stormSector == 12);
	CHECK(t.map.shieldWallDestroyed());
	CHECK(t.map.getUnitsInTerritory("Shield Wall", 1) == 0);
	CHECK(t.map.getUnitsInTerritory("Arrakeen", 1) == 0);
	CHECK(t.map.getUnitsInTerritory("Carthag", 1) == 0);
	CHECK(t.h.getUnitsDestroyed() == 11);
	CHECK(t.map.getUnitsInTerritory("False Wall East", 0) == 5);   // rock: safe
	CHECK(t.a.getTreacheryCards().empty());
	CHECK(t.treachery.getDiscardPile() == std::vector<std::string>{"Weather Control"});   // the Atomics leave the game
}

TEST_CASE("who can reach the Shield Wall") {
	Table t;
	auto reach = [&](int storm) { return ReactionEngine::canReachShieldWall(t.map, 0, storm); };
	CHECK_FALSE(reach(1));   // no forces
	t.place(0, "Sietch Tabr", 5, 14);
	CHECK_FALSE(reach(1));   // not next to it
	t.place(0, "False Wall East", 2, 5);
	CHECK(reach(1));
	CHECK_FALSE(reach(6));   // the storm is between sector 5 and the wall (8, 9)
	CHECK_FALSE(reach(7));
	CHECK(reach(5));         // the force itself in the storm is fine
	CHECK(reach(8));         // and so is the wall
	t.place(0, "Shield Wall", 1, 8);
	CHECK(reach(6));         // on the wall
	// Advisors can't.
	GameMap m;
	m.initializeMap();
	m.addUnitsToTerritory("Shield Wall", 0, 2, 0, 8, true);
	CHECK_FALSE(ReactionEngine::canReachShieldWall(m, 0, 1));
}

TEST_CASE("not asked on turn 1, out of reach, or once the wall is gone") {
	for (int why : {0, 1, 2}) {
		CAPTURE(why);
		Table t;
		if (why == 0) t.turn = 1;
		if (why != 1) t.place(0, "Shield Wall", 2, 8);
		if (why == 2) t.map.destroyShieldWall();
		t.storm();
		CHECK(t.yes.count("storm.family_atomics") == 0);
		CHECK(t.a.getTreacheryCards().size() == 1);
	}
}

TEST_CASE("the AI plays it when the storm then kills enough enemies") {
	for (int enemies : {1, 8}) {
		CAPTURE(enemies);
		Table t;
		t.human = {false, false};
		t.place(0, "False Wall East", 3, 8);
		t.place(1, "Arrakeen", enemies, 10);
		t.reactions.dispatchFamilyAtomics(*t.ctx, 6, 6);
		CHECK(t.map.shieldWallDestroyed() == (enemies == 8));
	}
}

} // TEST_SUITE
