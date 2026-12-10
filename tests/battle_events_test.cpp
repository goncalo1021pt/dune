// Battle screen contract (#56).
//
// Every battle emits BATTLE_STARTED (who fights where), then, once both plans
// are committed, BATTLE_PLANS_REVEALED (both plans), then BATTLE_RESOLVED with
// an "outcome". The fields live in Event::details, serialized as "details".
// Every battle question a human is asked carries a "battle.*" topic, so the
// UI can show a dedicated control for it.

#include "doctest/doctest.h"
#include "events/event.hpp"
#include "events/event_recorder.hpp"
#include "events/event_serialization.hpp"
#include "game.hpp"
#include "interaction/interaction_adapter.hpp"

#include <nlohmann/json.hpp>

#include <map>
#include <memory>
#include <set>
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

// Plays like the human_seats adapter (always the first/minimum answer, except
// it dials the maximum so battles aren't all zero) and records every request.
struct RecordingAnswers : IInteractionAdapter {
	std::vector<DecisionRequest> asked;
	std::optional<DecisionResponse> requestDecision(const DecisionRequest& req) override {
		asked.push_back(req);
		DecisionResponse r;
		r.correlation_id = req.correlation_id;
		if (req.kind == "yn") {
			r.payload_json = (req.topic == "battle.traitor") ? "y" : "n";
		} else if (req.kind == "int") {
			r.payload_json = std::to_string(req.topic == "battle.dial" ? req.int_max : req.int_min);
		} else {
			r.payload_json = (req.allow_none || req.options.empty()) ? "" : req.options.front();
		}
		return r;
	}
};

} // namespace

TEST_SUITE("BattleEvents") {

TEST_CASE("details serialize only when present") {
	Event plain(EventType::STORM_MOVED, "m", 1, "STORM");
	CHECK(json::parse(EventSerialization::toJson(plain)).count("details") == 0);
	Event withDetails(EventType::BATTLE_STARTED, "m", 1, "BATTLE");
	withDetails.details = {{"attacker", "Atreides"}, {"defender_forces", "3"}};
	json j = json::parse(EventSerialization::toJson(withDetails));
	REQUIRE(j.count("details") == 1);
	CHECK(j["details"]["attacker"] == "Atreides");
	CHECK(j["details"]["defender_forces"] == "3");
}

TEST_CASE("every battle starts, reveals plans, and resolves with an outcome") {
	const std::set<std::string> outcomes = {
		"normal", "tie", "traitor", "double_traitor", "lasgun_shield"};
	int battles = 0;
	int revealed = 0;
	for (unsigned int seed : {1u, 42u, 777u, 2024u}) {
		CAPTURE(seed);
		Game g(6, seed, false);
		auto events = runEvents(g);
		json open;   // the BATTLE_STARTED of the battle in progress
		bool plans = false;
		for (const json& e : events) {
			const std::string type = e["type"];
			if (type == "BATTLE_STARTED") {
				CHECK(open.is_null());   // battles don't overlap
				open = e;
				plans = false;
				++battles;
				const json& d = e["details"];
				CHECK(d["attacker"] == e["player_faction"]);
				CHECK(d["attacker"] != d["defender"]);
				CHECK(std::stoi(d["attacker_forces"].get<std::string>()) > 0);
				CHECK(std::stoi(d["defender_forces"].get<std::string>()) > 0);
			} else if (type == "BATTLE_PLANS_REVEALED") {
				REQUIRE_FALSE(open.is_null());
				plans = true;
				++revealed;
				const json& d = e["details"];
				CHECK(d["attacker"] == open["details"]["attacker"]);
				CHECK(d["defender"] == open["details"]["defender"]);
				CHECK(e["territory"] == open["territory"]);
				for (const char* side : {"attacker", "defender"}) {
					CAPTURE(side);
					// No leader (none left, no Cheap Hero) means no cards either.
					if (d[std::string(side) + "_leader"].get<std::string>().empty()) {
						CHECK(d.value(std::string(side) + "_weapon", "").empty());
						CHECK(d.value(std::string(side) + "_defense", "").empty());
					}
					CHECK(std::stoi(d[std::string(side) + "_dial"].get<std::string>()) >= 0);
				}
			} else if (type == "BATTLE_RESOLVED" && !open.is_null()) {
				REQUIRE(e.count("details") == 1);
				const std::string outcome = e["details"]["outcome"];
				CAPTURE(outcome);
				CHECK(outcomes.count(outcome) == 1);
				CHECK(e["territory"] == open["territory"]);
				CHECK(plans);
				if (outcome == "normal" || outcome == "tie" || outcome == "traitor") {
					CHECK(e["details"]["winner"] == e["player_faction"]);
				}
				if (outcome == "normal") {
					const int a = std::stoi(e["details"]["attacker_value"].get<std::string>());
					const int d = std::stoi(e["details"]["defender_value"].get<std::string>());
					const bool attackerWon = e["details"]["winner"] == open["details"]["attacker"];
					CHECK((attackerWon ? a > d : d > a));
				}
				open = json();
			}
		}
		CHECK(open.is_null());   // every battle that started was resolved
	}
	CHECK(battles > 0);
	CHECK(revealed > 0);
}

TEST_CASE("battle questions to a human carry battle topics") {
	// Prompt fragment -> the topic it must carry.
	const std::map<std::string, std::string> expected = {
		{"select leader for battle", "battle.leader"},
		{"choose a offense card", "battle.weapon"},
		{"choose a defense card", "battle.defense"},
		{"enter battle strength", "battle.dial"},
		{"Reveal the traitor", "battle.traitor"},
		{"keep card", "battle.keep_card"},
		{"How many elite units survive", "battle.casualties"},
		{"choose which to battle first", "battle.choose"},
		{"choose your traitor", "setup.traitor"},
	};
	std::set<std::string> seenTopics;
	for (int seat = 0; seat < 6; ++seat) {
		for (unsigned int seed : {42u, 7u}) {
			CAPTURE(seat);
			CAPTURE(seed);
			Game g(6, seed, true);
			auto adapter = std::make_unique<RecordingAnswers>();
			RecordingAnswers* a = adapter.get();
			g.setInteractionAdapter(std::move(adapter));
			std::vector<bool> seats(6, false);
			seats[static_cast<size_t>(seat)] = true;
			g.setHumanSeats(seats);
			runEvents(g);
			for (const DecisionRequest& req : a->asked) {
				for (const auto& [fragment, topic] : expected) {
					if (req.prompt.find(fragment) != std::string::npos) {
						CAPTURE(req.prompt);
						CHECK(req.topic == topic);
						CHECK(req.actor_index == seat);
						seenTopics.insert(req.topic);
					}
				}
			}
		}
	}
	// The core plan questions come up in these games.
	for (const char* t : {"battle.leader", "battle.dial", "setup.traitor"}) {
		CAPTURE(t);
		CHECK(seenTopics.count(t) == 1);
	}
}

} // TEST_SUITE
