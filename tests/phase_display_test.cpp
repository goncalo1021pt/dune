// What the phases show on screen (#155): the events of setup, the storm, the
// Spice Blow, CHOAM Charity and the auctions say enough to draw each card,
// dial and bid, and secrets stay in private_details.

#include "doctest/doctest.h"
#include "events/event.hpp"
#include "events/game_event_bus.hpp"
#include "game.hpp"
#include "settings.hpp"

#include <algorithm>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <vector>

namespace {

std::vector<std::string> split(const std::string& s) {
	std::vector<std::string> out;
	std::istringstream in(s);
	for (std::string part; std::getline(in, part, ',');) out.push_back(part);
	return out;
}

std::vector<Event> play(unsigned int seed, const GameFeatureSettings& rules) {
	std::vector<Event> out;
	Game g(6, seed, false, rules);
	g.getEventBus().subscribe([&](const GameEvent& ge) { out.push_back(ge.event); });
	g.runGame();
	return out;
}

} // namespace

TEST_SUITE("PhaseDisplay") {

TEST_CASE("the storm says what moved it, and only the Fremen see their next card") {
	int dials = 0, weather = 0, cards = 0;
	for (bool advanced : {false, true}) {
		for (unsigned int seed = 1; seed <= 40; ++seed) {
			CAPTURE(advanced);
			CAPTURE(seed);
			std::string next;
			for (const Event& e : play(seed, advanced ? advancedFeatureSettings() : defaultFeatureSettings())) {
				if (e.privateDetails.count("storm_card")) {
					CHECK(advanced);
					CHECK(e.message.empty());
					CHECK(e.details.empty());
					CHECK(e.knownBy == std::vector<int>{2});
					next = e.privateDetails.at("storm_card");
					++cards;
				}
				if (e.type != EventType::STORM_MOVED && e.type != EventType::STORM_PLACED) continue;
				const int move = std::stoi(e.details.at("move"));
				if (e.type == EventType::STORM_MOVED) {
					CHECK((std::stoi(e.details.at("from")) - 1 + move) % 18 + 1 == std::stoi(e.details.at("to")));
				}
				if (e.details.count("dials")) {
					const auto d = split(e.details.at("dials"));
					REQUIRE(d.size() == 2);
					CHECK(std::stoi(d[0]) + std::stoi(d[1]) == move);
					++dials;
				} else if (e.details.count("weather_control")) {
					++weather;
				} else {
					CHECK(std::to_string(move) == next);   // the card the Fremen foresaw
				}
			}
		}
	}
	CHECK(dials > 0);
	CHECK(weather > 0);
	CHECK(cards > 0);
}

TEST_CASE("every Spice card turned over is one event that names it") {
	for (unsigned int seed = 1; seed <= 40; ++seed) {
		CAPTURE(seed);
		std::map<int, std::map<std::string, int>> blows;   // turn -> pile -> territory cards
		for (const Event& e : play(seed, advancedFeatureSettings())) {
			if (e.type == EventType::WORM_APPEARED) CHECK(e.details.at("card") == "Shai-Hulud");
			if (e.type != EventType::SPICE_BLOWN || e.currentPhase != "SPICE_BLOW") continue;
			CHECK(e.details.at("card") == e.territory);
			CHECK((e.details.count("in_storm") ? 0 : std::stoi(e.details.at("spice"))) == e.spiceValue);
			++blows[e.turnNumber][e.details.at("pile")];
		}
		for (const auto& [turn, piles] : blows) {
			CAPTURE(turn);
			CHECK(piles == std::map<std::string, int>{{"A", 1}, {"B", 1}});
		}
	}
}

TEST_CASE("CHOAM Charity says so when nobody receives") {
	int nobody = 0;
	for (unsigned int seed = 1; seed <= 20; ++seed) {
		std::map<int, int> got, none;
		int last = 0;
		for (const Event& e : play(seed, defaultFeatureSettings())) {
			if (e.type == EventType::PHASE_STARTED && e.currentPhase == "CHOAM_CHARITY") last = e.turnNumber;
			if (e.type != EventType::SPICE_CHARITY) continue;
			(e.playerFaction.empty() ? none : got)[e.turnNumber]++;
		}
		for (int t = 1; t <= last; ++t) CHECK((got.count(t) == 1) != (none[t] == 1));
		nobody += static_cast<int>(none.size());
	}
	CHECK(nobody > 0);
}

TEST_CASE("an auction can be followed from its events alone") {
	int auctions = 0;
	for (unsigned int seed = 1; seed <= 20; ++seed) {
		CAPTURE(seed);
		std::set<std::string> in;
		std::string high, card;
		for (const Event& e : play(seed, defaultFeatureSettings())) {
			if (e.currentPhase != "BIDDING") continue;
			if (e.type == EventType::BIDDING_STARTED) {
				const auto b = split(e.details.at("bidders"));
				in = std::set<std::string>(b.begin(), b.end());
				CHECK(std::stoi(e.details.at("card_number")) <= std::stoi(e.details.at("card_count")));
				card = e.privateDetails.at("card");
				high.clear();
			} else if (e.type == EventType::BID_PLACED) {
				CHECK(in.count(e.playerFaction) == 1);
				high = e.playerFaction;
			} else if (e.type == EventType::PLAYER_PASSED) {
				CHECK(in.erase(e.playerFaction) == 1);
			} else if (e.type == EventType::CARD_WON && e.details.count("price")) {
				CHECK(in == std::set<std::string>{e.playerFaction});
				CHECK(high == e.playerFaction);
				CHECK(e.privateDetails.at("card") == card);
				++auctions;
			}
		}
	}
	CHECK(auctions > 20);
}

TEST_CASE("setup tells each player their own cards and traitors") {
	for (bool advanced : {false, true}) {
		std::map<std::string, int> cards, traitors;
		for (const Event& e : play(7, advanced ? advancedFeatureSettings() : defaultFeatureSettings())) {
			if (e.currentPhase != "SETUP") continue;
			for (const char* what : {"cards", "traitors"}) {
				if (!e.privateDetails.count(what)) continue;
				const int n = static_cast<int>(split(e.privateDetails.at(what)).size());
				CHECK(std::to_string(n) == e.details.at(what));
				CHECK(e.knownBy.size() == 1);
				(what == std::string("cards") ? cards : traitors)[e.playerFaction] += n;
			}
		}
		CHECK(cards.size() == 6);
		CHECK(traitors.size() == 6);
		CHECK(traitors["Harkonnen"] == 4);
		CHECK(traitors["Fremen"] == 1);
	}
}

TEST_CASE("revival and collection add up, or say that nothing happened") {
	for (unsigned int seed = 1; seed <= 15; ++seed) {
		CAPTURE(seed);
		std::map<std::string, int> some, none, started;
		for (const Event& e : play(seed, advancedFeatureSettings())) {
			const std::string turn = e.currentPhase + std::to_string(e.turnNumber);
			if (e.type == EventType::PHASE_STARTED && (e.currentPhase == "REVIVAL" || e.currentPhase == "SPICE_COLLECTION")) ++started[turn];
			if (e.type == EventType::FORCES_REVIVED && !e.playerFaction.empty()) {
				const int byEmperor = e.details.count("emperor") ? std::stoi(e.details.at("emperor")) : 0;
				CHECK(std::stoi(e.details.at("free")) + std::stoi(e.details.at("paid")) + byEmperor == e.unitCount);
			}
			const bool counts = (e.type == EventType::FORCES_REVIVED || e.type == EventType::LEADER_REVIVED) && e.currentPhase == "REVIVAL";
			const bool collects = e.type == EventType::SPICE_COLLECTED && e.currentPhase == "SPICE_COLLECTION";
			if (counts || collects) ++(e.playerFaction.empty() ? none : some)[turn];
		}
		for (const auto& [turn, n] : started) {
			CAPTURE(turn);
			CHECK((some[turn] > 0) != (none[turn] == 1));
		}
	}
}

TEST_CASE("the Mentat Pause counts the strongholds before anyone wins") {
	int counted = 0, wins = 0;
	for (unsigned int seed = 1; seed <= 15; ++seed) {
		CAPTURE(seed);
		std::map<std::string, int> held;
		bool ended = false;
		for (const Event& e : play(seed, defaultFeatureSettings())) {
			if (e.type == EventType::STRONGHOLDS_COUNTED) {
				CHECK_FALSE(ended);
				CHECK(e.details.size() == 7);   // 5 strongholds and what it takes to win
				held.clear();
				for (const auto& [place, who] : e.details) {
					if (place.rfind("needed", 0) == 0) continue;
					for (const std::string& f : split(who)) ++held[f];
				}
				++counted;
			}
			if (e.type != EventType::GAME_ENDED) continue;
			ended = true;
			if (e.message.find("controls") == std::string::npos) continue;   // a special victory
			CHECK(held[e.playerFaction] >= 3);
			++wins;
		}
		CHECK(ended);
	}
	CHECK(counted > 20);
	CHECK(wins > 0);
}

TEST_CASE("a player who neither ships nor moves says so in turn") {
	// Between two players' actions comes the pass of the one in between.
	int passes = 0;
	for (unsigned int seed = 1; seed <= 15; ++seed) {
		CAPTURE(seed);
		std::map<int, std::vector<std::string>> done;
		for (const Event& e : play(seed, defaultFeatureSettings())) {
			if (e.currentPhase != "SHIP_AND_MOVE") continue;
			if (e.type != EventType::UNITS_SHIPPED && e.type != EventType::UNITS_MOVED && e.type != EventType::PLAYER_PASSED) continue;
			if (e.details.count("free_advisor")) continue;   // a free advisor, out of turn
			auto& d = done[e.turnNumber];
			if (d.empty() || d.back() != e.playerFaction) d.push_back(e.playerFaction);
			if (e.type == EventType::PLAYER_PASSED) ++passes;
		}
		for (const auto& [turn, order] : done) {
			CAPTURE(turn);
			CHECK(order.size() == 6);
			CHECK(std::set<std::string>(order.begin(), order.end()).size() == order.size());
		}
	}
	CHECK(passes > 0);
}

}
