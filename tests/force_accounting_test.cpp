// Force accounting (#110): every force is in exactly one place: reserves,
// on the board, or in the Tleilaxu Tanks. The forces a player counts as
// deployed are always the ones on the map, so anything killed (battle, worm,
// storm, ...) reaches the Tanks and can be revived.

#include "doctest/doctest.h"
#include "events/game_event.hpp"
#include "game.hpp"
#include "settings.hpp"
#include "map.hpp"
#include "player.hpp"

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

} // namespace

TEST_SUITE("ForceAccounting") {

TEST_CASE("the board always matches each player's deployed forces") {
	// Odd seeds play the Advanced game (elite forces, advanced combat's
	// casualties, the Kwisatz Haderach...), even seeds the Basic one.
	for (unsigned int seed = 1; seed <= 30; ++seed) {
		CAPTURE(seed);
		Game g(6, seed, false, (seed % 2) ? advancedFeatureSettings() : defaultFeatureSettings());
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
}

} // TEST_SUITE
