// Advanced combat (#123, 2019 rulebook): battle plans include spice; each
// force counts fully if 1 spice supports it, half otherwise (Fremen forces
// always count fully). The spice goes to the bank win or lose, except for a
// winner whose traitor decided the battle.

#include "doctest/doctest.h"
#include "events/event_recorder.hpp"
#include "game.hpp"
#include "interaction/interaction_adapter.hpp"
#include "settings.hpp"

#include <nlohmann/json.hpp>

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

std::string detail(const json& e, const std::string& key) {
	if (!e.contains("details") || !e["details"].contains(key)) return "";
	return e["details"][key].get<std::string>();
}

GameFeatureSettings withCombat() {
	GameFeatureSettings s;
	s.advancedCombat = true;
	return s;
}

struct Answers : IInteractionAdapter {
	std::vector<DecisionRequest> asked;
	std::optional<DecisionResponse> requestDecision(const DecisionRequest& req) override {
		asked.push_back(req);
		DecisionResponse r;
		r.correlation_id = req.correlation_id;
		if (req.kind == "yn") r.payload_json = "n";
		// Bid nothing (keep spice for battles), otherwise the maximum.
		else if (req.kind == "int") r.payload_json = std::to_string(req.topic.rfind("bidding.", 0) == 0 ? req.int_min : req.int_max);
		else r.payload_json = req.options.empty() ? "" : req.options.front();
		return r;
	}
};

} // namespace

TEST_SUITE("AdvancedCombat") {

TEST_CASE("plans carry spice, it is paid unless a traitor wins, and values add up") {
	int plans = 0, paid = 0, halves = 0, checked = 0;
	for (unsigned int seed = 1; seed <= 30; ++seed) {
		CAPTURE(seed);
		Game g(6, seed, false, withCombat());
		json open;
		std::map<std::string, int> owed;   // faction -> spice in the open plan
		std::map<std::string, int> payments;
		for (const json& e : runEvents(g)) {
			const std::string type = e["type"];
			const std::string msg = e.value("message", "");
			if (type == "BATTLE_PLANS_REVEALED") {
				open = e;
				owed.clear();
				payments.clear();
				++plans;
				for (const char* side : {"attacker", "defender"}) {
					const std::string s = side;
					REQUIRE_FALSE(detail(e, s + "_spice").empty());
					const int spice = std::stoi(detail(e, s + "_spice"));
					if (detail(e, s) == "Fremen") CHECK(spice == 0);   // Fremen need no spice
					owed[detail(e, s)] = spice;
					if (detail(e, s + "_dial").find(".5") != std::string::npos) ++halves;
				}
			} else if (msg.find("for their battle plan") != std::string::npos) {
				payments[e["player_faction"]] = std::stoi(detail(e, "spice"));
				++paid;
			} else if (type == "BATTLE_RESOLVED" && !open.is_null()) {
				const std::string outcome = detail(e, "outcome");
				for (const auto& [faction, spice] : owed) {
					CAPTURE(faction);
					const bool tradedFree = outcome == "traitor" && detail(e, "winner") == faction;
					if (tradedFree || spice == 0) CHECK(payments.count(faction) == 0);
					else CHECK(payments[faction] > 0);
					if (payments.count(faction)) CHECK(payments[faction] <= spice);
				}
				if (outcome == "normal" || outcome == "tie") {
					for (const char* side : {"attacker", "defender"}) {
						const std::string s = side;
						if (detail(e, s + "_leader_killed") == "1" || detail(open, s + "_kwisatz_haderach") == "1") continue;
						CHECK(std::stod(detail(e, s + "_value")) ==
							std::stod(detail(open, s + "_dial")) + std::stoi(detail(open, s + "_leader_power")));
						++checked;
					}
				}
				open = json();
			}
		}
	}
	MESSAGE(plans << " plans, " << paid << " payments, " << halves << " half dials, " << checked << " values checked");
	CHECK(plans > 0);
	CHECK(paid > 0);
	CHECK(halves > 0);
	CHECK(checked > 0);
}

TEST_CASE("without the rule: no spice in plans and no half points") {
	Game g(6, 3, false);
	for (const json& e : runEvents(g)) {
		if (e["type"] != "BATTLE_PLANS_REVEALED" && e["type"] != "BATTLE_RESOLVED") continue;
		CHECK(detail(e, "attacker_spice").empty());
		CHECK(e.value("message", "").find(".5") == std::string::npos);
		CHECK(e.value("message", "").find("for their battle plan") == std::string::npos);
	}
}

TEST_CASE("a human is asked for spice, then a dial in half steps; the Fremen only for the dial") {
	for (int seat : {0, 2}) {   // Atreides, Fremen
		CAPTURE(seat);
		int spiceAsked = 0, dials = 0;
		for (unsigned int seed = 1; seed <= 30 && (dials == 0 || (seat != 2 && spiceAsked == 0)); ++seed) {
			Game g(6, seed, true, withCombat());
			auto adapter = std::make_unique<Answers>();
			Answers* a = adapter.get();
			g.setInteractionAdapter(std::move(adapter));
			std::vector<bool> seats(6, false);
			seats[static_cast<size_t>(seat)] = true;
			g.setHumanSeats(seats);
			runEvents(g);
			std::string previous;
			for (const DecisionRequest& req : a->asked) {
				if (req.topic == "battle.spice") {
					++spiceAsked;
					CHECK(req.int_min == 0);
					CHECK(req.int_max <= std::stoi(req.context.at("forces")));
				}
				if (req.topic == "battle.dial") {
					++dials;
					CHECK(req.context.count("half_steps") == 1);
					if (seat == 2) CHECK(req.context.at("half_steps") == "0");
					// Spice comes first; it is skipped only with none to spend.
					if (std::stoi(req.context.at("spice")) > 0) CHECK(previous == "battle.spice");
				}
				previous = req.topic;
			}
		}
		CHECK(dials > 0);
		if (seat == 2) CHECK(spiceAsked == 0);
		else CHECK(spiceAsked > 0);
	}
}

}
