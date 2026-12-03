// Traitor cards (#77): dealt at setup, revealed in battle.
//
// Setup: the deck holds only the leaders of factions in play; each faction
// draws 4 and keeps 1 (a human may keep any of the 4, even its own leader;
// the AI keeps an opposing one when it can); Harkonnen keeps all 4. The 3 not
// kept are remembered as the player's discarded traitors. Battle: a traitor card naming the opponent's leader wins the
// battle outright (TRAITOR_REVEALED event).

#include "doctest/doctest.h"
#include "events/event_recorder.hpp"
#include "game.hpp"
#include "interaction/interaction_adapter.hpp"
#include "player.hpp"

#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

namespace {

// Which faction each leader belongs to, from the leaders the game created.
std::map<std::string, std::string> leaderFactions(const Game& g, int players) {
	std::map<std::string, std::string> out;
	for (int i = 0; i < players; ++i) {
		const Player* p = g.getPlayer(i);
		for (const Leader& l : p->getAliveLeaders()) out[l.name] = p->getFactionName();
		for (const Leader& l : p->getDeadLeaders()) out[l.name] = p->getFactionName();
	}
	return out;
}

int countOccurrences(const std::string& haystack, const std::string& needle) {
	int n = 0;
	for (size_t pos = haystack.find(needle); pos != std::string::npos; pos = haystack.find(needle, pos + 1)) ++n;
	return n;
}

std::string runAndDump(Game& g) {
	EventRecorder rec;
	rec.attach(g.getEventBus());
	g.runGame();
	std::string d = rec.dumpJsonLines();
	rec.detach();
	return d;
}

// Answers like the human_seats test, but takes a configurable traitor pick
// (by option index) and records the traitor prompt it saw.
struct TraitorAdapter : IInteractionAdapter {
	size_t pickIndex = 0;
	std::vector<std::string> traitorOptions;
	std::string picked;
	std::optional<DecisionResponse> requestDecision(const DecisionRequest& req) override {
		DecisionResponse r;
		r.correlation_id = req.correlation_id;
		if (req.prompt.find("choose your traitor") != std::string::npos) {
			traitorOptions = req.options;
			picked = req.options.at(pickIndex % req.options.size());
			r.payload_json = picked;
		} else if (req.kind == "yn") {
			r.payload_json = "n";
		} else if (req.kind == "int") {
			r.payload_json = std::to_string(req.int_min);
		} else {
			r.payload_json = (req.allow_none || req.options.empty()) ? "" : req.options.front();
		}
		return r;
	}
};

} // namespace

TEST_SUITE("Traitors") {

TEST_CASE("setup deals 1 traitor each, 4 to Harkonnen, from factions in play only") {
	for (int players = 2; players <= 6; ++players) {
		for (unsigned int seed : {1u, 42u, 777u}) {
			CAPTURE(players);
			CAPTURE(seed);
			Game g(players, seed, /*interactive=*/false);
			runAndDump(g);   // traitor cards are kept all game
			auto factions = leaderFactions(g, players);
			std::set<std::string> seen;
			for (int i = 0; i < players; ++i) {
				const Player* p = g.getPlayer(i);
				const auto& t = p->getTraitorCards();
				CHECK(t.size() == (p->getFactionName() == "Harkonnen" ? 4u : 1u));
				CHECK(t.size() + p->getDiscardedTraitors().size() == 4u);
				for (const std::string& name : t) {
					CAPTURE(name);
					REQUIRE(factions.count(name) == 1);            // a leader of a faction in play
					// Never your own leader when there was a choice. In a 2-player game
					// the deck is 5 of yours + 5 of theirs, so all 4 drawn can be your
					// own; then you keep one of them (nothing else to keep).
					if (p->getFactionName() != "Harkonnen" && players > 2) {
						CHECK(factions[name] != p->getFactionName());
					}
					CHECK(seen.insert(name).second);              // no card dealt twice
				}
			}
		}
	}
}

TEST_CASE("traitors are revealed in AI games and win the battle") {
	int reveals = 0;
	for (unsigned int seed = 1; seed <= 20; ++seed) {
		Game g(6, seed, false);
		std::string d = runAndDump(g);
		int r = countOccurrences(d, "\"TRAITOR_REVEALED\"");
		reveals += r;
		// Every reveal is followed by a battle result naming the traitor
		// (or, when both sides called, the double-traitor result).
		int traitorWins = countOccurrences(d, "(traitor ") + 2 * countOccurrences(d, "Both leaders were traitors");
		CHECK(traitorWins == r);
	}
	CHECK(reveals > 0);
}

TEST_CASE("a human seat chooses its traitor from its own draw") {
	for (size_t pick : {0u, 1u, 2u}) {
		CAPTURE(pick);
		Game g(6, 42, true);
		auto adapter = std::make_unique<TraitorAdapter>();
		adapter->pickIndex = pick;
		TraitorAdapter* a = adapter.get();
		g.setInteractionAdapter(std::move(adapter));
		g.setHumanSeats({true, false, false, false, false, false});   // Atreides
		runAndDump(g);
		// All 4 drawn cards are offered, own leaders included.
		REQUIRE(a->traitorOptions.size() == 4u);
		const auto& kept = g.getPlayer(0)->getTraitorCards();
		REQUIRE(kept.size() == 1u);
		CHECK(kept[0] == a->picked);
		// The other 3 are the discarded traitors.
		std::vector<std::string> rest;
		for (const auto& o : a->traitorOptions) if (o != a->picked) rest.push_back(o);
		CHECK(g.getPlayer(0)->getDiscardedTraitors() == rest);
	}
}

TEST_CASE("a human may keep one of its own leaders as traitor (no effect)") {
	// Find a draw with an Atreides leader in it and keep that one.
	struct OwnPick : TraitorAdapter {
		std::optional<DecisionResponse> requestDecision(const DecisionRequest& req) override {
			if (req.topic == "setup.traitor") {
				for (size_t k = 0; k < req.options.size(); ++k) {
					for (const char* own : {"Thufir Hawat", "Lady Jessica", "Gurney Halleck", "Duncan Idaho", "Wellington Yueh"}) {
						if (req.options[k] == own) pickIndex = k;
					}
				}
			}
			return TraitorAdapter::requestDecision(req);
		}
	};
	bool found = false;
	for (unsigned int seed = 1; seed <= 40 && !found; ++seed) {
		Game g(6, seed, true);
		auto adapter = std::make_unique<OwnPick>();
		OwnPick* a = adapter.get();
		g.setInteractionAdapter(std::move(adapter));
		g.setHumanSeats({true, false, false, false, false, false});
		runAndDump(g);
		auto factions = leaderFactions(g, 6);
		if (factions[a->picked] != "Atreides") continue;
		found = true;
		CAPTURE(seed);
		CHECK(g.getPlayer(0)->getTraitorCards() == std::vector<std::string>{a->picked});
	}
	CHECK(found);
}

TEST_CASE("traitor dealing keeps games deterministic") {
	Game a(6, 2024, false);
	Game b(6, 2024, false);
	CHECK(runAndDump(a) == runAndDump(b));
	for (int i = 0; i < 6; ++i) CHECK(a.getPlayer(i)->getTraitorCards() == b.getPlayer(i)->getTraitorCards());
}

} // TEST_SUITE
