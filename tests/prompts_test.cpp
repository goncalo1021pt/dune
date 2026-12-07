// Every question a human seat sees says what it asks (#92).
//
// The host shows only the request: prompt, options, range. A question whose
// meaning lived in CLI-only debug output (like the Guild's old "Enter value
// (0-3)" shipment menu) is unanswerable in the UI.

#include "doctest/doctest.h"
#include "game.hpp"
#include "interaction/interaction_adapter.hpp"

#include <memory>
#include <string>
#include <vector>

namespace {

// Varies its answers (option n % size, the middle of int ranges, alternating
// yes/no) so the games take many branches, e.g. Guild cross-shipments.
struct VariedAnswers : IInteractionAdapter {
	std::vector<DecisionRequest> asked;
	unsigned n = 0;
	std::optional<DecisionResponse> requestDecision(const DecisionRequest& req) override {
		asked.push_back(req);
		++n;
		DecisionResponse r;
		r.correlation_id = req.correlation_id;
		if (req.kind == "yn") r.payload_json = (n % 2) ? "y" : "n";
		else if (req.kind == "int") r.payload_json = std::to_string(req.int_min + (req.int_max - req.int_min + 1) / 2);
		else r.payload_json = req.options.empty() ? "" : req.options[n % req.options.size()];
		return r;
	}
};

} // namespace

TEST_SUITE("Prompts") {

TEST_CASE("no question a human sees is a bare number or a CLI menu") {
	int guildTypeQuestions = 0;
	int crossShipCounts = 0;
	for (unsigned int seed : {42u, 7u, 1u}) {
		for (int seat = 0; seat < 6; ++seat) {
			Game g(6, seed, true);
			auto adapter = std::make_unique<VariedAnswers>();
			VariedAnswers* a = adapter.get();
			g.setInteractionAdapter(std::move(adapter));
			std::vector<bool> seats(6, false);
			seats[static_cast<size_t>(seat)] = true;
			g.setHumanSeats(seats);
			g.runGame();
			for (const DecisionRequest& req : a->asked) {
				CAPTURE(req.prompt);
				CHECK(req.prompt.find("Enter value") == std::string::npos);
				CHECK(req.prompt.find("0 to cancel") == std::string::npos);
				CHECK(req.prompt.size() > 12);   // a real question, not a range
				if (req.topic == "ship.type") {
					++guildTypeQuestions;
					CHECK(req.kind == "select");
					CHECK(req.options.size() == 3u);
					CHECK(req.allow_none);
				}
				if (req.topic == "ship.count") ++crossShipCounts;
			}
		}
	}
	CHECK(guildTypeQuestions > 0);   // the human Guild is asked how to ship
	CHECK(crossShipCounts > 0);      // and its cross/return shipments run
}

} // TEST_SUITE
