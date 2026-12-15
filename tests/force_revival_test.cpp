// Force revival (2019 rulebook): some forces free, more for 2 spice each if
// the player wants them, 3 a turn in all, and only one of them elite.

#include "doctest/doctest.h"
#include "cards/spice_deck.hpp"
#include "cards/traitor_deck.hpp"
#include "cards/treachery_deck.hpp"
#include "factions/emperor_ability.hpp"
#include "factions/fremen_ability.hpp"
#include "game.hpp"
#include "interaction/interaction_adapter.hpp"
#include "map.hpp"
#include "phases/phase_context.hpp"
#include "phases/revival_phase.hpp"
#include "player.hpp"

#include <memory>
#include <random>
#include <string>
#include <vector>

namespace {

struct Pays : IInteractionAdapter {
	int count = 0;
	std::vector<DecisionRequest> asked;
	std::optional<DecisionResponse> requestDecision(const DecisionRequest& req) override {
		asked.push_back(req);
		DecisionResponse r;
		r.correlation_id = req.correlation_id;
		r.payload_json = std::to_string(count);
		return r;
	}
};

// One player with forces in the Tanks; they revive 1 free (Emperor) or 3 (Fremen).
struct Table {
	std::mt19937 rng{1};
	int turn = 3;
	gamePhase phase = gamePhase::REVIVAL;
	Player p;
	std::vector<Player*> players{&p};
	GameMap map;
	int stormSector = 1, lastStorm = 0, nextStorm = 0;
	bool hasNextStorm = false, bgCharity = false;
	std::vector<int> stormDeck, turnOrder{0};
	SpiceDeck spice{rng};
	TreacheryDeck treachery{rng};
	TraitorDeck traitors{rng};
	Pays pays;
	std::vector<bool> human{true};

	Table(const std::string& faction, int normalDead, int eliteDead, int spiceHeld) : p(0, faction) {
		if (faction == "Fremen") p.setFactionAbility(std::make_unique<FremenAbility>());
		else p.setFactionAbility(std::make_unique<EmperorAbility>());
		p.addLeader(Leader("L", 3));
		p.setUnitsReserve(normalDead);
		p.setEliteUnitsReserve(eliteDead);
		p.destroyUnits(normalDead);
		p.destroyEliteUnits(eliteDead);
		p.setSpice(spiceHeld);
	}
	void revival() {
		PhaseContext ctx(turn, phase, players, 1, map, stormSector, lastStorm, nextStorm, hasNextStorm,
			stormDeck, spice, treachery, traitors, turnOrder, bgCharity, rng, true, nullptr, &pays);
		ctx.humanSeats = &human;
		RevivalPhase().execute(ctx);
	}
};

} // namespace

TEST_SUITE("ForceRevival") {

TEST_CASE("the player chooses how many forces to pay for") {
	for (int paid : {0, 1, 2}) {
		CAPTURE(paid);
		Table t("Emperor", 8, 0, 10);
		t.pays.count = paid;
		t.revival();
		REQUIRE(t.pays.asked.size() == 1);
		const DecisionRequest& q = t.pays.asked[0];
		CHECK(q.topic == "revival.forces");
		CHECK(q.int_min == 0);
		CHECK(q.int_max == 2);   // 3 in all, 1 of them free
		CHECK(q.context.at("free") == "1");
		CHECK(t.p.getUnitsReserve() == 1 + paid);
		CHECK(t.p.getSpice() == 10 - 2 * paid);
	}
}

TEST_CASE("nothing is asked when there is nothing to buy") {
	Table poor("Emperor", 8, 0, 1);
	poor.revival();
	CHECK(poor.pays.asked.empty());
	CHECK(poor.p.getUnitsReserve() == 1);
	Table few("Emperor", 1, 0, 10);
	few.revival();
	CHECK(few.pays.asked.empty());
	Table fremen("Fremen", 8, 0, 10);   // 3 free, and they can't buy more
	fremen.revival();
	CHECK(fremen.pays.asked.empty());
	CHECK(fremen.p.getUnitsReserve() == 3);
}

TEST_CASE("only one elite force comes back a turn") {
	for (const char* faction : {"Emperor", "Fremen"}) {
		CAPTURE(faction);
		Table t(faction, 4, 3, 10);
		t.pays.count = 2;
		t.revival();
		CHECK(t.p.getEliteUnitsReserve() == 1);
		CHECK(t.p.getUnitsReserve() == 2);
		// Only elite forces left to revive: one a turn, whatever is free or paid.
		Table elites(faction, 0, 3, 10);
		elites.revival();
		CHECK(elites.p.getEliteUnitsReserve() == 1);
		CHECK(elites.pays.asked.empty());
	}
}

TEST_CASE("the AI keeps its spice while it has forces waiting") {
	for (int waiting : {0, 15}) {
		CAPTURE(waiting);
		Table t("Emperor", 8, 0, 10);
		t.human = {false};
		t.p.setUnitsReserve(waiting);
		t.revival();
		CHECK(t.p.getSpice() == (waiting == 0 ? 6 : 10));
	}
}

} // TEST_SUITE
