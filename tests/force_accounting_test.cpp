// Force accounting (#110): every force is in exactly one place: reserves,
// on the board, or in the Tleilaxu Tanks. The forces a player counts as
// deployed are always the ones on the map, so anything killed (battle, worm,
// storm, ...) reaches the Tanks and can be revived.

#include "doctest/doctest.h"
#include "events/game_event.hpp"
#include "game.hpp"
#include "interaction/interaction_adapter.hpp"
#include "settings.hpp"
#include "map.hpp"
#include "player.hpp"

#include <algorithm>
#include <memory>
#include <random>
#include <set>
#include <string>

namespace {

int forcesOnMap(const Game& g, int playerIdx) {
	int n = 0;
	for (const territory& t : g.getTerritories()) {
		for (const auto& stack : t.unitsPresent) {
			if (stack.factionOwner == playerIdx) n += stack.normal_units + stack.elite_units;
		}
	}
	return n;
}

int totalForces(const Player* p) {
	return p->getUnitsReserve() + p->getEliteUnitsReserve() + p->getUnitsDeployed() +
		p->getEliteUnitsDeployed() + p->getUnitsDestroyed() + p->getEliteUnitsDestroyed();
}

// Plays the game and checks every player's forces after every event.
void checkForces(Game& g) {
	int starting[6] = {};
	bool started = false;
	int failures = 0;   // keep the output short: stop checking after one
	auto id = g.getEventBus().subscribe([&](const GameEvent& ge) {
		if (failures > 0) return;
		const Event& e = ge.event;
		if (e.turnNumber < 1) return;   // setup places the starting forces
		for (int i = 0; i < 6; ++i) {
			const Player* p = g.getPlayer(i);
			if (!started) starting[i] = totalForces(p);
			CAPTURE(i);
			CAPTURE(e.message);
			const bool ok = forcesOnMap(g, i) == p->getUnitsDeployed() + p->getEliteUnitsDeployed() &&
				totalForces(p) == starting[i];
			CHECK(forcesOnMap(g, i) == p->getUnitsDeployed() + p->getEliteUnitsDeployed());
			CHECK(totalForces(p) == starting[i]);   // nothing vanishes or appears
			if (!ok) ++failures;
		}
		started = true;
	});
	g.runGame();
	g.getEventBus().unsubscribe(id);
}

// Answers at random, to reach what the AI never does (entering the storm,
// walking advisors into an ally's territory).
struct RandomAnswers : IInteractionAdapter {
	std::mt19937 rng;
	explicit RandomAnswers(unsigned int seed) : rng(seed) {}
	int pick(int lo, int hi) { return std::uniform_int_distribution<int>(lo, std::max(lo, hi))(rng); }
	std::optional<DecisionResponse> requestDecision(const DecisionRequest& req) override {
		DecisionResponse r;
		r.correlation_id = req.correlation_id;
		if (req.kind == "yn") r.payload_json = pick(0, 1) ? "y" : "n";
		else if (req.kind == "int") r.payload_json = std::to_string(pick(req.int_min, req.int_max));
		else if (!req.options.empty()) r.payload_json = req.options[static_cast<std::size_t>(pick(0, static_cast<int>(req.options.size()) - 1))];
		return r;
	}
};

} // namespace

TEST_SUITE("ForceAccounting") {

TEST_CASE("the board always matches each player's deployed forces") {
	// Odd seeds play the Advanced game (elite forces, advanced combat's
	// casualties, the Kwisatz Haderach...), even seeds the Basic one.
	for (unsigned int seed = 1; seed <= 30; ++seed) {
		CAPTURE(seed);
		Game g(6, seed, false, (seed % 2) ? advancedFeatureSettings() : defaultFeatureSettings());
		checkForces(g);
	}
}

TEST_CASE("and with the storm and ally table rules, answered at random") {
	GameFeatureSettings rules = advancedFeatureSettings();
	rules.fremenMoveIntoStorm = true;
	rules.advisorsWithAlly = true;
	rules.voiceExactCard = true;
	rules.karamaWholePhase = true;
	rules.capturedLeadersAreTraitors = true;
	rules.cardTrading = true;
	rules.spiceGifts = true;
	rules.emperorBacksBids = true;
	int entered = 0, mixed = 0, crowded = 0;
	for (unsigned int seed = 1; seed <= 30; ++seed) {
		CAPTURE(seed);
		Game g(6, seed, true, rules);
		g.setInteractionAdapter(std::make_unique<RandomAnswers>(seed));
		g.setHumanSeats({false, false, true, false, false, true});   // Fremen, Bene Gesserit
		auto id = g.getEventBus().subscribe([&](const GameEvent& ge) {
			if (ge.event.message.find("entering the storm") != std::string::npos) ++entered;
			// Bene Gesserit (seat 5): never fighters and advisors together.
			for (const territory& t : g.getTerritories()) {
				bool fighters = false, advisors = false;
				for (const auto& s : t.unitsPresent) {
					if (s.factionOwner == 5) (s.advisor ? advisors : fighters) = true;
				}
				if (fighters && advisors) ++mixed;
				// A stronghold never has fighters of three factions.
				std::set<int> armies;
				for (const auto& s : t.unitsPresent) {
					if (!s.advisor && s.normal_units + s.elite_units > 0) armies.insert(s.factionOwner);
				}
				if (t.terrain == terrainType::city && armies.size() > 2) ++crowded;
			}
		});
		checkForces(g);
		g.getEventBus().unsubscribe(id);
	}
	CHECK(entered > 0);
	CHECK(mixed == 0);
	CHECK(crowded == 0);
}

} // TEST_SUITE
