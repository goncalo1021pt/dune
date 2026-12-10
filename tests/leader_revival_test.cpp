// Leader revival (#118, rulebook p. 9): a player with none of their own
// leaders left to fight may revive one per turn, paying its strength in
// spice, until all their leaders are back.

#include "doctest/doctest.h"
#include "cards/spice_deck.hpp"
#include "cards/traitor_deck.hpp"
#include "cards/treachery_deck.hpp"
#include "interaction/interaction_adapter.hpp"
#include "game.hpp"
#include "map.hpp"
#include "phases/phase_context.hpp"
#include "phases/revival_phase.hpp"
#include "player.hpp"

#include <memory>
#include <random>
#include <string>
#include <vector>

namespace {

// Answers every question with a fixed option (or the first one).
struct Picker : IInteractionAdapter {
	std::string answer;
	std::vector<DecisionRequest> asked;
	std::optional<DecisionResponse> requestDecision(const DecisionRequest& req) override {
		asked.push_back(req);
		DecisionResponse r;
		r.correlation_id = req.correlation_id;
		r.payload_json = answer.empty() && !req.options.empty() ? req.options.front() : answer;
		return r;
	}
};

// One Atreides player with leaders of strength 1, 2, 3, 4, 5, and a
// Revival phase to run on it, turn after turn.
struct Table {
	std::mt19937 rng{7};
	int turn = 1;
	gamePhase phase = gamePhase::REVIVAL;
	Player atreides{0, "Atreides"};
	std::vector<Player*> players{&atreides};
	GameMap map;
	int stormSector = 0, lastStorm = 0, nextStorm = 0;
	bool hasNextStorm = false, bgCharity = false;
	std::vector<int> stormDeck, turnOrder{0};
	SpiceDeck spice{rng};
	TreacheryDeck treachery{rng};
	TraitorDeck traitors{rng};
	std::vector<bool> human{false};
	Picker picker;

	Table() {
		for (int s = 1; s <= 5; ++s) atreides.addLeader(Leader("L" + std::to_string(s), s));
	}
	void killAll() {
		while (!atreides.getAliveLeaders().empty()) atreides.killLeader(0);
	}
	void revival() {
		PhaseContext ctx(turn, phase, players, 1, map, stormSector, lastStorm, nextStorm, hasNextStorm,
			stormDeck, spice, treachery, traitors, turnOrder, bgCharity, rng, false, nullptr, &picker);
		ctx.humanSeats = &human;
		RevivalPhase().execute(ctx);
		++turn;
	}
	int alive() const { return static_cast<int>(atreides.getAliveLeaders().size()); }
};

} // namespace

TEST_SUITE("LeaderRevival") {

TEST_CASE("no revival while a leader is still alive") {
	Table t;
	t.atreides.addSpice(20);
	for (int i = 0; i < 4; ++i) t.atreides.killLeader(0);
	t.revival();
	CHECK(t.alive() == 1);
	CHECK(t.atreides.getSpice() == 20);
}

TEST_CASE("the AI revives one leader a turn, the strongest it can pay for, until all are back") {
	Table t;
	t.atreides.addSpice(9);
	t.killAll();
	t.revival();
	REQUIRE(t.alive() == 1);
	CHECK(t.atreides.getAliveLeaders()[0].name == "L5");
	CHECK(t.atreides.getSpice() == 4);
	// Revival stays open with a leader back: the next turn brings another.
	t.revival();
	REQUIRE(t.alive() == 2);
	CHECK(t.atreides.getAliveLeaders()[1].name == "L4");
	CHECK(t.atreides.getSpice() == 0);
	// Nothing affordable: nothing happens.
	t.revival();
	CHECK(t.alive() == 2);
	t.atreides.addSpice(100);
	for (int i = 0; i < 5; ++i) t.revival();
	CHECK(t.alive() == 5);
	CHECK(t.atreides.getDeadLeaders().empty());
	// All back: a new death doesn't reopen revival.
	t.atreides.killLeader(0);
	const int spice = t.atreides.getSpice();
	t.revival();
	CHECK(t.alive() == 4);
	CHECK(t.atreides.getSpice() == spice);
}

TEST_CASE("leaders captured by the Harkonnen don't block revival") {
	Table t;
	t.atreides.addSpice(10);
	auto& alive = t.atreides.getAliveLeadersMutable();
	alive.erase(alive.begin() + 4);   // L5 captured
	t.killAll();
	t.revival();
	REQUIRE(t.alive() == 1);
	CHECK(t.atreides.getAliveLeaders()[0].name == "L4");
}

TEST_CASE("a human picks the leader or declines") {
	Table t;
	t.human = {true};
	t.atreides.addSpice(3);
	t.killAll();
	t.picker.answer = RevivalPhase::kNoLeaderRevival;
	t.revival();
	REQUIRE(t.picker.asked.size() == 1);
	const DecisionRequest& req = t.picker.asked[0];
	CHECK(req.topic == "revival.leader");
	CHECK(req.actor_index == 0);
	// Only the leaders they can pay for, plus "don't".
	CHECK(req.options == std::vector<std::string>{"L1", "L2", "L3", RevivalPhase::kNoLeaderRevival});
	CHECK(t.alive() == 0);
	CHECK(t.atreides.getSpice() == 3);

	t.picker.answer = "L2";
	t.revival();
	REQUIRE(t.alive() == 1);
	CHECK(t.atreides.getAliveLeaders()[0].name == "L2");
	CHECK(t.atreides.getSpice() == 1);
}

}
