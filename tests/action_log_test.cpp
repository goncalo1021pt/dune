// The game log (#85): every public action reaches the players as an event,
// written as a full sentence, and nothing secret leaks into it.
//
// Before this, most actions were engine debug output only, so a player saw
// "current bid: 7" without ever learning who bid.

#include "doctest/doctest.h"
#include "events/event_recorder.hpp"
#include "game.hpp"

#include <nlohmann/json.hpp>

#include <fstream>
#include <set>
#include <sstream>
#include <string>
#include <vector>

using json = nlohmann::json;

namespace {

std::vector<json> runEvents(unsigned int seed, int players = 6) {
	Game g(players, seed, false);
	EventRecorder rec;
	rec.attach(g.getEventBus());
	g.runGame();
	std::string dump = rec.dumpJsonLines();
	rec.detach();
	std::vector<json> out;
	std::istringstream in(dump);
	for (std::string line; std::getline(in, line);) {
		if (!line.empty()) out.push_back(json::parse(line));
	}
	return out;
}

std::set<std::string> treacheryCardNames() {
	std::set<std::string> names;
	std::ifstream f("includes/Docs/treachery_cards.csv");
	std::string line;
	std::getline(f, line);   // header
	while (std::getline(f, line)) {
		// ID,Name,Type,Description
		const size_t a = line.find(',');
		const size_t b = line.find(',', a + 1);
		std::string name = line.substr(a + 1, b - a - 1);
		if (!name.empty()) names.insert(name);
	}
	return names;
}

} // namespace

TEST_SUITE("ActionLog") {

TEST_CASE("every bid and pass is logged, and the winning bid is the price") {
	for (unsigned int seed : {42u, 7u, 2024u}) {
		CAPTURE(seed);
		auto events = runEvents(seed);
		int auctions = 0;
		int lastBid = 0;
		std::string lastBidder;
		for (const json& e : events) {
			const std::string type = e["type"];
			if (type == "BIDDING_STARTED") {
				lastBid = 0;
				lastBidder.clear();
			} else if (type == "BID_PLACED") {
				const int bid = std::stoi(e["details"]["bid"].get<std::string>());
				CHECK(bid > lastBid);   // every bid raises
				lastBid = bid;
				lastBidder = e["player_faction"];
			} else if (type == "CARD_WON" && e.count("details")) {
				++auctions;
				CHECK(e["player_faction"] == lastBidder);
				CHECK(std::stoi(e["details"]["price"].get<std::string>()) == lastBid);
			}
		}
		CHECK(auctions > 0);
	}
}

TEST_CASE("auctions never name the card (it is won face down)") {
	const auto cards = treacheryCardNames();
	REQUIRE(cards.size() > 10);
	for (unsigned int seed : {42u, 7u}) {
		for (const json& e : runEvents(seed)) {
			if (e["phase"] != "BIDDING") continue;
			const std::string msg = e["message"];
			for (const auto& c : cards) {
				CAPTURE(msg);
				CHECK(msg.find(c) == std::string::npos);
			}
		}
	}
}

TEST_CASE("messages are full sentences: a faction's event names the faction") {
	for (unsigned int seed : {42u, 7u, 1u}) {
		for (const json& e : runEvents(seed)) {
			const std::string faction = e["player_faction"];
			if (faction.empty()) continue;
			const std::string msg = e["message"];
			CAPTURE(msg);
			CHECK(msg.find(faction) != std::string::npos);
		}
	}
}

TEST_CASE("a game logs setup, turns, and actions in every phase") {
	auto events = runEvents(42);
	std::set<std::string> types;
	int turns = 0;
	for (const json& e : events) {
		types.insert(e["type"].get<std::string>());
		if (e["type"] == "TURN_STARTED") ++turns;
	}
	CHECK(turns == 10);
	for (const char* t : {"FORCES_PLACED", "BIDDING_STARTED", "BID_PLACED", "PLAYER_PASSED", "CARD_WON",
			"UNITS_SHIPPED", "UNITS_MOVED", "BATTLE_PLANS_REVEALED", "TREACHERY_CARD_PLAYED"}) {
		CAPTURE(t);
		CHECK(types.count(t) == 1);
	}
}

} // TEST_SUITE
