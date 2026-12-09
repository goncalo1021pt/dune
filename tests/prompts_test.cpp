// Every question a human seat sees says what it asks (#92).
//
// The host shows only the request: prompt, options, range. A question whose
// meaning lived in CLI-only debug output (like the Guild's old "Enter value
// (0-3)" shipment menu) is unanswerable in the UI.

#include "doctest/doctest.h"
#include "game.hpp"
#include "interaction/interaction_adapter.hpp"

#include <map>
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
					// The Guild ships 3 ways; the Guild's ally can't ship back to reserves (#107).
					CHECK(req.options.size() == (req.actor_index == 4 ? 3u : 2u));
					CHECK(req.allow_none);
				}
				if (req.topic == "ship.count") ++crossShipCounts;
			}
		}
	}
	CHECK(guildTypeQuestions > 0);   // the human Guild is asked how to ship
	CHECK(crossShipCounts > 0);      // and its cross/return shipments run
}

TEST_CASE("ship and move questions carry topics and context for the board (#55)") {
	std::map<std::string, int> seen;
	for (unsigned int seed : {42u, 7u}) {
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
				bool shipMove = false;
				for (const char* f : {"territory to ship to", "forces to ship to", "destination sector in",
						"territory to move from", "source sector in", "Move from ", "forces to move from",
						"How many of those", "territory to ship from", "sector to ship", "Cross-ship:"}) {
					shipMove = shipMove || req.prompt.find(f) != std::string::npos;
				}
				if (!shipMove) continue;
				CHECK_FALSE(req.topic.empty());
				++seen[req.topic];
				// A sector choice names its territory, and its options start "Sector N".
				if (req.topic.size() > 6 && req.topic.compare(req.topic.size() - 6, 6, "sector") == 0) {
					CHECK(req.context.count("territory") == 1);
					for (const auto& o : req.options) CHECK(o.rfind("Sector ", 0) == 0);
				}
				// A shipment count says what it costs and is capped by your spice.
				if (req.topic == "ship.count" && req.prompt.find("you have") != std::string::npos) {
					CHECK(req.context.count("spice") == 1);
				}
				if (req.topic == "move.count") {
					CHECK(req.context.count("from") == 1);
					CHECK(req.context.count("to") == 1);
				}
			}
		}
	}
	for (const char* t : {"ship.to", "ship.count", "move.from", "move.to", "move.count"}) {
		CAPTURE(t);
		CHECK(seen[t] > 0);
	}
}

TEST_CASE("the bid question describes the auction; only Atreides sees the card (#93)") {
	for (int seat : {0, 2}) {   // Atreides, Fremen
		CAPTURE(seat);
		Game g(6, 42, true);
		auto adapter = std::make_unique<VariedAnswers>();
		VariedAnswers* a = adapter.get();
		g.setInteractionAdapter(std::move(adapter));
		std::vector<bool> seats(6, false);
		seats[static_cast<size_t>(seat)] = true;
		g.setHumanSeats(seats);
		g.runGame();
		int bids = 0;
		for (const DecisionRequest& req : a->asked) {
			if (req.topic != "bidding.bid") continue;
			++bids;
			CAPTURE(req.prompt);
			for (const char* k : {"card_number", "card_count", "current_bid", "high_bidder", "still_in",
					"spice", "hand", "hand_limit"}) {
				CAPTURE(k);
				CHECK(req.context.count(k) == 1);
			}
			const int n = std::stoi(req.context.at("card_number"));
			CHECK((n >= 1 && n <= std::stoi(req.context.at("card_count"))));
			CHECK(std::stoi(req.context.at("current_bid")) < req.int_max);   // only asked when you can raise
			CHECK(req.context.at("still_in").find(g.getPlayer(seat)->getFactionName()) != std::string::npos);
			CHECK(req.context.count("card") == (seat == 0 ? 1u : 0u));
		}
		CHECK(bids > 0);
	}
}

} // TEST_SUITE
