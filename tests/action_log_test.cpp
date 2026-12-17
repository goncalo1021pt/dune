// The game log (#85): every public action reaches the players as an event,
// written as a full sentence, and nothing secret leaks into it.
//
// Before this, most actions were engine debug output only, so a player saw
// "current bid: 7" without ever learning who bid.

#include "doctest/doctest.h"
#include "events/event_recorder.hpp"
#include "game.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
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

// Column `col` (0-based, before any quoted field) of a CSV with a header.
std::set<std::string> csvColumn(const std::string& path, int col) {
	std::set<std::string> names;
	std::ifstream f(path);
	std::string line;
	std::getline(f, line);   // header
	while (std::getline(f, line)) {
		size_t start = 0;
		for (int c = 0; c < col; ++c) start = line.find(',', start) + 1;
		std::string name = line.substr(start, line.find(',', start) - start);
		if (!name.empty()) names.insert(name);
	}
	return names;
}

std::set<std::string> treacheryCardNames() {
	return csvColumn("includes/Docs/treachery_cards.csv", 1);   // ID,Name,Type,Description
}

std::set<std::string> leaderNames() {
	return csvColumn("includes/Docs/Leaders.csv", 1);   // Faction,Name,Power
}

bool namesAny(const std::string& text, const std::set<std::string>& names) {
	for (const auto& n : names) {
		if (text.find(n) != std::string::npos) return true;
	}
	return false;
}

int seatOf(const Game& g, const std::string& faction) {
	for (int i = 0; i < 6; ++i) {
		if (g.getPlayer(i) && g.getPlayer(i)->getFactionName() == faction) return i;
	}
	return -1;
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
			} else if (type == "CARD_WON" && e.count("details") && e["details"].count("price")) {
				++auctions;
				CHECK(e["player_faction"] == lastBidder);
				// ... unless a Karama took the card for nothing.
				const bool karama = e["message"].get<std::string>().find("without paying") != std::string::npos;
				CHECK(std::stoi(e["details"]["price"].get<std::string>()) == (karama ? 0 : lastBid));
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
			// A card played in the open (Karama, Tleilaxu Ghola) is named.
			if (e["phase"] != "BIDDING" || e["type"] == "TREACHERY_CARD_PLAYED") continue;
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
			// A private-only event has no public text; its private one names the faction.
			if (msg.empty()) {
				CHECK(e["private_message"].get<std::string>().find(faction) != std::string::npos);
			} else {
				CHECK(msg.find(faction) != std::string::npos);
			}
			if (e.count("private_message")) {
				CHECK(e["private_message"].get<std::string>().find(faction) != std::string::npos);
			}
		}
	}
}

TEST_CASE("secrets reach only the players who know them (#87)") {
	const auto cards = treacheryCardNames();
	const auto leaders = leaderNames();
	REQUIRE(leaders.size() > 20);
	for (unsigned int seed : {42u, 7u, 2024u}) {
		CAPTURE(seed);
		Game g(6, seed, false);
		const int atreides = seatOf(g, "Atreides");
		const int harkonnen = seatOf(g, "Harkonnen");
		const int bene = seatOf(g, "Bene Gesserit");
		EventRecorder rec;
		rec.attach(g.getEventBus());
		g.runGame();
		std::istringstream in(rec.dumpJsonLines());
		rec.detach();
		int auctionWins = 0, bonus = 0, prediction = 0;
		for (std::string line; std::getline(in, line);) {
			if (line.empty()) continue;
			const json e = json::parse(line);
			const std::string type = e["type"];
			const std::string msg = e["message"];
			CAPTURE(line);
			std::vector<int> knownBy;
			if (e.count("known_by")) knownBy = e["known_by"].get<std::vector<int>>();
			for (int k : knownBy) CHECK((k >= 0 && k < 6));
			if (msg.empty()) CHECK_FALSE(knownBy.empty());   // private-only events say who sees them
			// Setup and bidding never show a card or leader name publicly, except
			// a card played in the open.
			if ((e["phase"] == "SETUP" || e["phase"] == "BIDDING") && type != "TREACHERY_CARD_PLAYED") {
				CHECK_FALSE(namesAny(msg, cards));
				CHECK_FALSE(namesAny(msg, leaders));
				if (e.count("details")) {   // nor do the public details (#155)
					CHECK_FALSE(namesAny(e["details"].dump(), cards));
					CHECK_FALSE(namesAny(e["details"].dump(), leaders));
				}
			}
			if (e.count("private_details")) CHECK_FALSE(knownBy.empty());
			if (type == "BIDDING_STARTED") {
				CHECK(knownBy == std::vector<int>{atreides});   // prescience sees each card
				CHECK(namesAny(e["private_message"].get<std::string>(), cards));
			}
			if (type == "CARD_WON" && e.count("details") && e["details"].count("price")) {
				++auctionWins;
				const int winner = seatOf(g, e["player_faction"]);
				std::vector<int> expect{winner, atreides};
				std::sort(expect.begin(), expect.end());
				expect.erase(std::unique(expect.begin(), expect.end()), expect.end());
				CHECK(knownBy == expect);
				CHECK(namesAny(e["private_message"].get<std::string>(), cards));
			}
			if (type == "CARD_WON" && msg.rfind("Harkonnen draws a bonus card", 0) == 0) {
				++bonus;
				CHECK(knownBy == std::vector<int>{harkonnen});
			}
			if (msg == "Bene Gesserit make a secret prediction") {
				++prediction;
				CHECK(knownBy == std::vector<int>{bene});
			}
		}
		CHECK(auctionWins > 0);
		CHECK(prediction == 1);
		if (harkonnen >= 0) CHECK(bonus > 0);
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
	CHECK(turns >= 1);
	CHECK(turns <= 10);
	CHECK(types.count("GAME_ENDED") == 1);
	for (const char* t : {"FORCES_PLACED", "BIDDING_STARTED", "BID_PLACED", "PLAYER_PASSED", "CARD_WON",
			"UNITS_SHIPPED", "UNITS_MOVED", "BATTLE_PLANS_REVEALED", "TREACHERY_CARD_PLAYED"}) {
		CAPTURE(t);
		CHECK(types.count(t) == 1);
	}
}

} // TEST_SUITE
