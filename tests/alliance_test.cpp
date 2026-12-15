// Alliances (#73): the Nexus, the "allies never share a territory" rule,
// no battles between allies, and allied victory (4 strongholds together).

#include "doctest/doctest.h"
#include "events/event_recorder.hpp"
#include "game.hpp"
#include "interaction/interaction_adapter.hpp"
#include "map.hpp"
#include "phases/mentat_pause_phase.hpp"

#include <nlohmann/json.hpp>

#include <map>
#include <memory>
#include <set>
#include <sstream>
#include <string>
#include <vector>

using json = nlohmann::json;

namespace {

std::vector<json> parse(const std::string& dump) {
	std::vector<json> out;
	std::istringstream in(dump);
	for (std::string line; std::getline(in, line);) {
		if (!line.empty()) out.push_back(json::parse(line));
	}
	return out;
}

std::vector<json> runEvents(Game& g) {
	EventRecorder rec;
	rec.attach(g.getEventBus());
	g.runGame();
	std::string dump = rec.dumpJsonLines();
	rec.detach();
	return parse(dump);
}

// Records questions and answers like a player who always says yes and
// proposes to the first faction offered.
struct Agreeable : IInteractionAdapter {
	std::vector<DecisionRequest> asked;
	std::optional<DecisionResponse> requestDecision(const DecisionRequest& req) override {
		asked.push_back(req);
		DecisionResponse r;
		r.correlation_id = req.correlation_id;
		if (req.kind == "yn") r.payload_json = (req.topic.rfind("nexus.", 0) == 0) ? (req.topic == "nexus.break" ? "n" : "y") : "n";
		else if (req.kind == "int") r.payload_json = std::to_string(req.int_min);
		else r.payload_json = (req.options.empty() || (req.allow_none && req.topic != "nexus.propose")) ? "" : req.options.front();
		return r;
	}
};

} // namespace

TEST_SUITE("Alliances") {

TEST_CASE("allies may not enter each other's territories, except the Polar Sink") {
	GameMap m;
	m.initializeMap();
	m.addUnitsToTerritory("Arrakeen", 1, 5, 0, -1);
	m.addUnitsToTerritory("Polar Sink", 1, 2, 0, -1);
	CHECK(m.canAddFactionToTerritory("Arrakeen", 0));
	m.setAlliance(0, 1);
	CHECK(m.allyOf(0) == 1);
	CHECK(m.allyOf(1) == 0);
	CHECK_FALSE(m.canAddFactionToTerritory("Arrakeen", 0));
	CHECK_FALSE(m.canAddAdvisorToTerritory("Arrakeen", 0));   // advisors are forces too
	CHECK(m.canAddFactionToTerritory("Polar Sink", 0));
	CHECK(m.canAddFactionToTerritory("Carthag", 0));
	// A new alliance replaces the old one for both sides.
	m.setAlliance(0, 2);
	CHECK(m.allyOf(0) == 2);
	CHECK(m.allyOf(1) == -1);
	CHECK(m.canAddFactionToTerritory("Arrakeen", 0));
	m.breakAlliance(2);
	CHECK(m.allyOf(0) == -1);
	CHECK(m.allyOf(2) == -1);
}

TEST_CASE("victory: 3 strongholds alone, 4 between allies") {
	GameMap m;
	m.initializeMap();
	const char* strongholds[] = {"Arrakeen", "Carthag", "Sietch Tabr", "Habbanya Sietch", "Tuek's Sietch"};
	// Faction 0 holds 3: wins alone.
	for (int i = 0; i < 3; ++i) m.addUnitsToTerritory(strongholds[i], 0, 1, 0, -1);
	CHECK(MentatPausePhase::winningSide(m, 6) == std::vector<int>{0});
	// Allied, the same 3 are no longer enough: an alliance needs 4.
	m.setAlliance(0, 3);
	CHECK(MentatPausePhase::winningSide(m, 6).empty());
	// The ally's fourth stronghold wins it for both.
	m.addUnitsToTerritory(strongholds[3], 3, 1, 0, -1);
	CHECK(MentatPausePhase::winningSide(m, 6) == std::vector<int>{0, 3});
}

TEST_CASE("AI games: alliances form only at a Nexus, are pairs, and allies never battle") {
	int formed = 0;
	int nexuses = 0;
	for (unsigned int seed : {42u, 7u, 1u, 2024u, 99u}) {
		CAPTURE(seed);
		Game g(6, seed, false);
		auto events = runEvents(g);
		std::map<std::string, std::string> ally;   // faction -> ally
		bool inNexus = false;
		for (const json& e : events) {
			const std::string type = e["type"];
			CAPTURE(e.dump());
			if (type == "NEXUS" && e["player_faction"] == "") {
				++nexuses;
				inNexus = true;
				CHECK(e["turn"].get<int>() >= 2);
				CHECK(e["phase"] == "SPICE_BLOW");
			} else if (type == "ALLIANCE_FORMED") {
				++formed;
				CHECK(inNexus);
				const std::string a = e["details"]["a"], b = e["details"]["b"];
				CHECK(a != b);
				CHECK(ally.count(a) == 0);   // nobody is in two alliances
				CHECK(ally.count(b) == 0);
				ally[a] = b;
				ally[b] = a;
			} else if (type == "ALLIANCE_BROKEN") {
				CHECK(inNexus);
				const std::string a = e["details"]["a"], b = e["details"]["b"];
				CHECK(ally[a] == b);
				ally.erase(a);
				ally.erase(b);
			} else if (type == "BATTLE_STARTED") {
				const std::string a = e["details"]["attacker"], d = e["details"]["defender"];
				CHECK((ally.count(a) == 0 || ally[a] != d));   // allies never fight
			} else if (type == "GAME_ENDED") {
				const std::string w = e["details"]["winners"];
				const auto comma = w.find(',');
				if (comma != std::string::npos) {
					CHECK(ally[w.substr(0, comma)] == w.substr(comma + 1));   // joint winners are allies
				}
			}
			if (e["phase"] != "SPICE_BLOW") inNexus = false;
		}
	}
	CHECK(nexuses > 0);
	CHECK(formed > 0);
}

TEST_CASE("a human seat is asked at the Nexus and can form an alliance") {
	bool proposed = false;
	bool formedWithHuman = false;
	for (unsigned int seed : {42u, 7u, 1u, 2u, 3u, 4u, 5u, 6u}) {
		Game g(6, seed, true);
		auto adapter = std::make_unique<Agreeable>();
		Agreeable* a = adapter.get();
		g.setInteractionAdapter(std::move(adapter));
		g.setHumanSeats({true, false, false, false, false, false});   // Atreides
		auto events = runEvents(g);
		for (const DecisionRequest& req : a->asked) {
			if (req.topic.rfind("nexus.", 0) != 0) continue;
			CAPTURE(req.prompt);
			CHECK(req.actor_index == 0);
			if (req.topic == "nexus.propose") {
				proposed = true;
				CHECK(req.allow_none);
				for (const auto& o : req.options) CHECK(o != "Atreides");
			}
		}
		for (const json& e : events) {
			if (e["type"] == "ALLIANCE_FORMED" &&
				(e["details"]["a"] == "Atreides" || e["details"]["b"] == "Atreides")) {
				formedWithHuman = true;
			}
		}
	}
	CHECK(proposed);
	CHECK(formedWithHuman);
}

TEST_CASE("an AI doesn't propose to a faction it refused, or that refused it, at the same Nexus") {
	int declined = 0;
	for (bool human : {false, true}) {   // a human Fremen who proposes to everyone, or only AIs
		for (unsigned int seed = 1; seed <= 80; ++seed) {
			CAPTURE(human);
			CAPTURE(seed);
			Game g(6, seed, human);
			if (human) {
				g.setInteractionAdapter(std::make_unique<Agreeable>());
				g.setHumanSeats({false, false, true, false, false, false});
			}
			std::set<std::set<std::string>> refused;
			for (const json& e : runEvents(g)) {
				const std::string type = e["type"], msg = e.value("message", "");
				if (type == "NEXUS" && msg.find("Nexus:") == 0) refused.clear();
				const std::size_t at = msg.find(" decline an alliance with ");
				if (type == "NEXUS" && at != std::string::npos) {
					++declined;
					const std::set<std::string> pair{msg.substr(0, at), msg.substr(at + 26)};
					CHECK(refused.insert(pair).second);   // never asked twice
				}
				if (type == "ALLIANCE_FORMED") {
					CHECK(refused.count({std::string(e["details"]["a"]), std::string(e["details"]["b"])}) == 0);
				}
			}
		}
	}
	CHECK(declined > 0);
}

} // TEST_SUITE
