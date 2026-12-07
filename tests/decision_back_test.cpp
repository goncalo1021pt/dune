// Back in multi-step actions (#103): every question after the first of a
// shipment or a movement may be answered with kDecisionBack, which re-asks
// the previous question; the first question never offers it.

#include "doctest/doctest.h"
#include "events/event_recorder.hpp"
#include "game.hpp"
#include "interaction/interaction_adapter.hpp"

#include <memory>
#include <set>
#include <string>
#include <vector>

namespace {

const std::set<std::string> kFirst = {"ship.to", "move.from"};
const std::set<std::string> kLater = {"ship.count", "ship.sector", "move.from_sector", "move.to",
	"move.count", "move.sector", "elite.count"};

// Answers Back once for each kind of later question, otherwise like a
// player: the first option, all forces.
struct BackOnce : IInteractionAdapter {
	std::vector<DecisionRequest> asked;
	std::vector<bool> answeredBack;   // parallel to asked
	std::set<std::string> backedTopics;
	std::optional<DecisionResponse> requestDecision(const DecisionRequest& req) override {
		asked.push_back(req);
		DecisionResponse r;
		r.correlation_id = req.correlation_id;
		const bool back = req.allow_back && kLater.count(req.topic) && !backedTopics.count(req.topic);
		answeredBack.push_back(back);
		if (back) {
			backedTopics.insert(req.topic);
			r.payload_json = kDecisionBack;
		} else if (req.kind == "yn") {
			r.payload_json = "n";
		} else if (req.kind == "int") {
			r.payload_json = std::to_string(req.int_max);
		} else {
			r.payload_json = req.options.empty() ? "" : req.options.front();
		}
		return r;
	}
};

} // namespace

TEST_SUITE("DecisionBack") {

TEST_CASE("Back re-asks the previous question of a shipment or movement") {
	std::set<std::string> backedSomewhere;
	for (unsigned int seed : {42u, 7u}) {
		for (int seat = 0; seat < 6; ++seat) {
			CAPTURE(seed);
			CAPTURE(seat);
			Game g(6, seed, true);
			auto adapter = std::make_unique<BackOnce>();
			BackOnce* a = adapter.get();
			g.setInteractionAdapter(std::move(adapter));
			std::vector<bool> seats(6, false);
			seats[static_cast<size_t>(seat)] = true;
			g.setHumanSeats(seats);
			EventRecorder rec;
			rec.attach(g.getEventBus());
			g.runGame();
			const std::string events = rec.dumpJsonLines();
			rec.detach();
			CHECK(events.find("\"GAME_ENDED\"") != std::string::npos);

			// The questions of the chain answered so far, to know what Back re-asks.
			std::vector<std::string> chain;
			for (size_t i = 0; i < a->asked.size(); ++i) {
				const DecisionRequest& req = a->asked[i];
				CAPTURE(req.prompt);
				if (kFirst.count(req.topic)) {
					CHECK_FALSE(req.allow_back);   // nothing before the first question
					chain.clear();
				} else if (kLater.count(req.topic)) {
					CHECK(req.allow_back);
				} else {
					continue;
				}
				if (a->answeredBack[i]) {
					backedSomewhere.insert(req.topic);
					REQUIRE(i + 1 < a->asked.size());
					REQUIRE_FALSE(chain.empty());
					// The next question is the previous one again.
					CHECK(a->asked[i + 1].topic == chain.back());
					chain.pop_back();
				} else {
					chain.push_back(req.topic);
				}
			}
		}
	}
	// Back was exercised on the main questions of both chains.
	for (const char* t : {"ship.count", "move.to", "move.count"}) {
		CAPTURE(t);
		CHECK(backedSomewhere.count(t) == 1);
	}
}

TEST_CASE("after going back, the action uses the new answer") {
	// Fremen move from their sietch; Back at the destination, then the source
	// is asked again and a move still happens.
	Game g(6, 42, true);
	auto adapter = std::make_unique<BackOnce>();
	BackOnce* a = adapter.get();
	g.setInteractionAdapter(std::move(adapter));
	g.setHumanSeats({false, false, true, false, false, false});
	EventRecorder rec;
	rec.attach(g.getEventBus());
	g.runGame();
	const std::string events = rec.dumpJsonLines();
	rec.detach();
	CHECK(a->backedTopics.count("move.to") == 1);
	CHECK(events.find("Fremen moves ") != std::string::npos);
}

} // TEST_SUITE
