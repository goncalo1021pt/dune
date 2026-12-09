// Ally powers (#107): each faction's ALLIANCE text from the 2019 rulebook.
// Battle powers: Atreides prescience, the Bene Gesserit Voice and Harkonnen
// traitors also work in their ally's battles.

#include "doctest/doctest.h"
#include "events/event_recorder.hpp"
#include "game.hpp"
#include "interaction/interaction_adapter.hpp"

#include <nlohmann/json.hpp>

#include <map>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

using json = nlohmann::json;

namespace {

std::vector<json> runEvents(Game& g) {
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

// An event detail, or "" (details are only serialized when non-empty).
std::string detail(const json& e, const char* key) {
	if (!e.contains("details") || !e["details"].contains(key)) return "";
	return e["details"][key].get<std::string>();
}

// Tracks alliances from the event stream: faction -> ally.
struct Alliances {
	std::map<std::string, std::string> ally;
	void see(const json& e) {
		if (e["type"] == "ALLIANCE_FORMED") {
			ally[e["details"]["a"]] = e["details"]["b"];
			ally[e["details"]["b"]] = e["details"]["a"];
		} else if (e["type"] == "ALLIANCE_BROKEN") {
			ally.erase(std::string(e["details"]["a"]));
			ally.erase(std::string(e["details"]["b"]));
		}
	}
	std::string of(const std::string& f) const {
		auto it = ally.find(f);
		return it == ally.end() ? "" : it->second;
	}
};

// Says yes to the Nexus and to the Voice, otherwise plays like the default.
struct Willing : IInteractionAdapter {
	std::vector<DecisionRequest> asked;
	std::optional<DecisionResponse> requestDecision(const DecisionRequest& req) override {
		asked.push_back(req);
		DecisionResponse r;
		r.correlation_id = req.correlation_id;
		if (req.kind == "yn") {
			r.payload_json = (req.topic == "nexus.propose" || req.topic == "nexus.accept" ||
				req.topic == "battle.voice" || req.topic == "battle.traitor") ? "y" : "n";
		} else if (req.kind == "int") {
			r.payload_json = std::to_string(req.int_min);
		} else {
			r.payload_json = (req.options.empty() || (req.allow_none && req.topic != "nexus.propose"))
				? "" : req.options.front();
		}
		return r;
	}
};

} // namespace

TEST_SUITE("AllyPowers") {

TEST_CASE("Atreides foresee for their ally, and both learn the answer") {
	int forAlly = 0;
	for (unsigned int seed = 1; seed <= 40; ++seed) {
		CAPTURE(seed);
		Game g(6, seed, false);
		Alliances al;
		std::string battleSides[2];
		for (const json& e : runEvents(g)) {
			al.see(e);
			const std::string type = e["type"];
			if (type == "BATTLE_STARTED") {
				battleSides[0] = e["details"]["attacker"];
				battleSides[1] = e["details"]["defender"];
			} else if (type == "BATTLE_RESOLVED") {
				battleSides[0] = battleSides[1] = "";
			}
			if (type != "FACTION_ABILITY_USED" || e["player_faction"] != "Atreides") continue;
			const std::string msg = e.value("message", "");
			if (msg.find("Atreides use prescience") == 0 && msg.find("for their ally") != std::string::npos) {
				++forAlly;
				// Atreides isn't fighting; their ally is.
				CHECK(battleSides[0] != "Atreides");
				CHECK(battleSides[1] != "Atreides");
				const std::string ally = al.of("Atreides");
				CHECK((battleSides[0] == ally || battleSides[1] == ally));
			}
			if (e.contains("private_message") &&
				std::string(e["private_message"]).find("Atreides foresee") == 0 &&
				std::string(e["private_message"]).find("next spice blow") == std::string::npos &&
				!battleSides[0].empty() &&
				battleSides[0] != "Atreides" && battleSides[1] != "Atreides") {
				// The answer goes to Atreides and the ally who fights.
				CHECK(e["known_by"].size() == 2);
			}
		}
	}
	CHECK(forAlly > 0);
}

TEST_CASE("Harkonnen reveal traitors against their ally's opponent") {
	int forAlly = 0;
	for (unsigned int seed = 1; seed <= 60; ++seed) {
		CAPTURE(seed);
		Game g(6, seed, false);
		Alliances al;
		std::string battleSides[2];
		bool harkonnenCalled = false;
		for (const json& e : runEvents(g)) {
			al.see(e);
			const std::string type = e["type"];
			if (type == "BATTLE_STARTED") {
				battleSides[0] = detail(e, "attacker");
				battleSides[1] = detail(e, "defender");
				harkonnenCalled = false;
			} else if (type == "TRAITOR_REVEALED" && e["player_faction"] == "Harkonnen" &&
				battleSides[0] != "Harkonnen" && battleSides[1] != "Harkonnen") {
				++forAlly;
				harkonnenCalled = true;
				const std::string ally = al.of("Harkonnen");
				CHECK((battleSides[0] == ally || battleSides[1] == ally));
			} else if (type == "BATTLE_RESOLVED" && harkonnenCalled && detail(e, "outcome") == "traitor") {
				// The ally wins, not Harkonnen.
				CHECK(detail(e, "winner") == al.of("Harkonnen"));
			}
		}
	}
	CHECK(forAlly > 0);
}

TEST_CASE("a human Bene Gesserit is offered the Voice in their ally's battle") {
	int offered = 0;
	for (unsigned int seed = 1; seed <= 20; ++seed) {
		CAPTURE(seed);
		Game g(6, seed, true);
		auto adapter = std::make_unique<Willing>();
		Willing* a = adapter.get();
		g.setInteractionAdapter(std::move(adapter));
		g.setHumanSeats({false, false, false, false, false, true});   // Bene Gesserit
		runEvents(g);
		for (const DecisionRequest& req : a->asked) {
			CHECK(req.actor_index == 5);
			if (req.topic == "battle.voice" && req.prompt.find("your ally's opponent") != std::string::npos) ++offered;
		}
	}
	CHECK(offered > 0);
}

} // TEST_SUITE
