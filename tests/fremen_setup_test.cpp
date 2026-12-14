// Fremen setup and shipping (found while playtesting):
// - the starting-force questions carry topics and context, the last sietch
//   takes what is left, and all 10 forces start on the board;
// - Fremen ship onto the Great Flat itself, or within two territories of it.

#include "doctest/doctest.h"
#include "events/event_recorder.hpp"
#include "game.hpp"
#include "interaction/interaction_adapter.hpp"
#include "map.hpp"
#include "player.hpp"
#include "settings.hpp"

#include <memory>
#include <string>
#include <vector>

namespace {

struct Answers : IInteractionAdapter {
	std::vector<DecisionRequest> asked;
	std::optional<DecisionResponse> requestDecision(const DecisionRequest& req) override {
		asked.push_back(req);
		DecisionResponse r;
		r.correlation_id = req.correlation_id;
		if (req.kind == "yn") r.payload_json = "n";
		else if (req.kind == "int") r.payload_json = std::to_string(req.topic == "setup.fremen_forces" ? 2 : req.int_min);
		else r.payload_json = req.options.empty() ? "" : req.options.front();
		return r;
	}
};

int fremenOnBoard(const Game& g) {
	int n = 0;
	for (const territory& t : g.getTerritories()) {
		for (const auto& s : t.unitsPresent) {
			if (s.factionOwner == 2) n += s.normal_units + s.elite_units;
		}
	}
	return n;
}

} // namespace

TEST_SUITE("FremenSetup") {

TEST_CASE("starting forces: two questions with topics, the last sietch takes the rest") {
	Game g(6, 5, true, advancedFeatureSettings());
	auto adapter = std::make_unique<Answers>();
	Answers* a = adapter.get();
	g.setInteractionAdapter(std::move(adapter));
	g.setHumanSeats({false, false, true, false, false, false});
	int forcesAsked = 0, fedaykinAsked = 0;
	bool checked = false;
	auto id = g.getEventBus().subscribe([&](const GameEvent& ge) {
		if (checked || ge.event.turnNumber < 1) return;
		checked = true;
		CHECK(fremenOnBoard(g) == 10);   // all 10 start on the board
	});
	g.runGame();
	g.getEventBus().unsubscribe(id);
	for (const DecisionRequest& req : a->asked) {
		if (req.topic == "setup.fremen_forces") {
			++forcesAsked;
			CHECK(req.context.at("territories") == "Sietch Tabr|False Wall South|False Wall West");
			CHECK(req.context.at("total") == "10");
			CHECK(req.context.at("fedaykin") == "3");
		}
		if (req.topic == "setup.fremen_fedaykin") {
			++fedaykinAsked;
			CHECK(req.context.count("territory") == 1);
		}
	}
	CHECK(forcesAsked == 2);
	CHECK(fedaykinAsked == 3);
	CHECK(checked);
}

TEST_CASE("Fremen may ship onto the Great Flat itself") {
	int offered = 0;
	for (unsigned int seed = 1; seed <= 10 && offered == 0; ++seed) {
		Game g(6, seed, true);
		auto adapter = std::make_unique<Answers>();
		Answers* a = adapter.get();
		g.setInteractionAdapter(std::move(adapter));
		g.setHumanSeats({false, false, true, false, false, false});
		g.runGame();
		for (const DecisionRequest& req : a->asked) {
			for (const std::string& o : req.options) {
				if (o == "The Great Flat") ++offered;
			}
		}
	}
	CHECK(offered > 0);
}

}
