// What the AI thinks of a battle and of the board (#128, ai_strategy.cpp).

#include "doctest/doctest.h"
#include "cards/spice_deck.hpp"
#include "cards/traitor_deck.hpp"
#include "cards/treachery_deck.hpp"
#include "factions/emperor_ability.hpp"
#include "factions/harkonnen_ability.hpp"
#include "game.hpp"
#include "map.hpp"
#include "phases/ai_strategy.hpp"
#include "phases/phase_context.hpp"
#include "phases/ship_and_move_phase.hpp"
#include "player.hpp"

#include <memory>
#include <random>
#include <string>
#include <vector>

using AiStrategy::Forces;

namespace {

// Seat 0 the Emperor, seat 1 the Harkonnen, both AI.
struct Table {
	std::mt19937 rng{4};
	int turn = 3;
	gamePhase phase = gamePhase::SHIP_AND_MOVE;
	Player e{0, "Emperor"}, h{1, "Harkonnen"};
	std::vector<Player*> players{&e, &h};
	GameMap map;
	int stormSector = 1, lastStorm = 0, nextStorm = 0;
	bool hasNextStorm = false, bgCharity = false;
	std::vector<int> stormDeck, turnOrder{0, 1};
	SpiceDeck spice{rng};
	TreacheryDeck treachery{rng};
	TraitorDeck traitors{rng};
	GameFeatureSettings rules;
	std::unique_ptr<PhaseContext> ctx;

	explicit Table(GameFeatureSettings r = {}) : rules(r) {
		e.setFactionAbility(std::make_unique<EmperorAbility>());
		h.setFactionAbility(std::make_unique<HarkonnenAbility>());
		for (Player* p : players) {
			p->addLeader(Leader(p->getFactionName() + " 5", 5));
			p->setUnitsReserve(0);
			p->setSpice(20);
		}
		map.initializeMap();
		spice.initialize(map);
		ctx = std::make_unique<PhaseContext>(turn, phase, players, 2, map, stormSector, lastStorm, nextStorm,
			hasNextStorm, stormDeck, spice, treachery, traitors, turnOrder, bgCharity, rng, false, nullptr, nullptr,
			nullptr, rules);
	}
	void place(int seat, const std::string& where, int n) {
		players[seat]->setUnitsReserve(players[seat]->getUnitsReserve() + n);
		players[seat]->deployUnits(n);
		map.addUnitsToTerritory(where, seat, n, 0, -1);
	}
	double chance(Forces mine, int spiceLeft, Forces theirs) {
		return AiStrategy::winChance(*ctx, 0, mine, spiceLeft, 1, theirs, true, "Arrakeen");
	}
};

} // namespace

TEST_SUITE("AiStrategy") {

TEST_CASE("more forces, a weapon, Sardaukar and spice all help to win") {
	Table t;
	CHECK(t.chance({3, 0}, 0, {8, 0}) < t.chance({8, 0}, 0, {8, 0}));
	CHECK(t.chance({8, 0}, 0, {8, 0}) < t.chance({14, 0}, 0, {8, 0}));
	CHECK(t.chance({0, 0}, 0, {8, 0}) == 0);
	CHECK(t.chance({1, 0}, 0, {0, 0}) == 1);
	const double unarmed = t.chance({6, 0}, 0, {6, 0});
	t.e.addTreacheryCard("Kulon");   // worthless
	CHECK(t.chance({6, 0}, 0, {6, 0}) == unarmed);
	t.e.addTreacheryCard("Crysknife");
	CHECK(t.chance({6, 0}, 0, {6, 0}) > unarmed);

	Table adv(advancedFeatureSettings());
	CHECK(adv.chance({3, 3}, 6, {8, 0}) > adv.chance({6, 0}, 6, {8, 0}));
	CHECK(adv.chance({8, 0}, 8, {8, 0}) > adv.chance({8, 0}, 0, {8, 0}));
}

TEST_CASE("a stronghold is worth most when it wins, or stops a win") {
	Table t;
	const double plain = AiStrategy::strongholdValue(*t.ctx, 0, "Arrakeen");
	t.place(1, "Carthag", 3);
	t.place(1, "Sietch Tabr", 3);
	const double block = AiStrategy::strongholdValue(*t.ctx, 0, "Arrakeen");
	CHECK(block > plain);   // the Harkonnen's third
	t.place(0, "Tuek's Sietch", 3);
	t.place(0, "Habbanya Sietch", 3);
	CHECK(AiStrategy::strongholdValue(*t.ctx, 0, "Arrakeen") > block);   // and now ours too
}

TEST_CASE("the AI ships Sardaukar, even with no other forces left") {
	Table t(advancedFeatureSettings());
	t.e.setEliteUnitsReserve(5);
	ShipAndMovePhase().execute(*t.ctx);
	CHECK(t.e.getEliteUnitsDeployed() > 0);
}

TEST_CASE("a battle plan stays within the forces and spice there are") {
	for (bool advanced : {false, true}) {
		Table t(advanced ? advancedFeatureSettings() : GameFeatureSettings{});
		t.e.setSpice(3);
		t.place(0, "Arrakeen", 6);
		t.place(1, "Arrakeen", 5);
		for (int i = 0; i < 50; ++i) {
			const AiStrategy::Plan p = AiStrategy::bestPlan(*t.ctx, 0, 1, true, "Arrakeen", 5, false, false);
			CHECK(p.units >= 0);
			CHECK(p.units <= 6);
			CHECK(p.spice <= (advanced ? std::min(3, p.units) : 0));
		}
	}
}

} // TEST_SUITE
