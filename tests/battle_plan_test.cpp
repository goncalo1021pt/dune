// The battle plan on one screen (#153): the first question of a plan carries
// the whole plan sheet (context "plan"). A plan made from the sheet alone must
// answer every question that follows, and be exactly what is revealed.

#include "doctest/doctest.h"
#include "events/event.hpp"
#include "events/game_event_bus.hpp"
#include "game.hpp"
#include "interaction/interaction_adapter.hpp"
#include "settings.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <map>
#include <memory>
#include <random>
#include <string>
#include <vector>

using json = nlohmann::json;

namespace {

struct Plan {
	std::string leaderOption, leader, weapon, defense;
	int spice = 0;
	int dial = 0;   // half points
	bool kh = false;
};

// Fills every plan from its sheet, at random, and answers from the plan.
struct Planner : IInteractionAdapter {
	std::mt19937 rng;
	std::map<int, Plan> plans;
	std::map<int, json> sheets;
	std::map<int, Plan> finished;   // full plans waiting for the reveal, by seat
	std::map<std::string, int> seen;

	explicit Planner(unsigned int seed) : rng(seed) {}

	std::size_t pick(std::size_t n) { return std::uniform_int_distribution<std::size_t>(0, n - 1)(rng); }

	std::string card(const json& sheet, const std::string& slot, const std::string& other) {
		std::vector<std::string> open;
		bool skipped = false;
		for (const json& c : sheet["cards"]) {
			if (!skipped && !other.empty() && c["name"] == other) { skipped = true; continue; }
			if (c[slot].get<bool>() && c[slot + "_blocked"] == "") open.push_back(c["name"]);
		}
		if (sheet[slot + "_none"].get<bool>()) open.push_back("");
		return open.empty() ? "" : open[pick(open.size())];
	}

	void makePlan(int seat, const json& sheet) {
		++seen["sheets"];
		Plan p;
		const json& locked = sheet["locked"];
		std::vector<json> leaders;
		for (const json& l : sheet["leaders"]) {
			if (l["blocked"] == "") leaders.push_back(l);
			else ++seen["blocked leader"];
		}
		if (locked.contains("leader")) p.leader = locked["leader"]["name"];
		else if (!leaders.empty()) {
			const json l = leaders[pick(leaders.size())];
			p.leaderOption = l["option"];
			p.leader = l["name"];
		}
		const std::string asks = sheet["asks"];
		if (!p.leader.empty() || asks != "plan") {
			const json& must = sheet["must_play"];
			for (int attempt = 0; attempt < 400; ++attempt) {
				const bool weaponFirst = pick(2) == 0;
				const bool lw = locked.contains("weapon"), ld = locked.contains("defense");
				p.weapon = lw ? locked["weapon"].get<std::string>() : "";
				p.defense = ld ? locked["defense"].get<std::string>() : "";
				if (!lw && (weaponFirst || ld)) p.weapon = card(sheet, "weapon", p.defense);
				if (!ld) p.defense = card(sheet, "defense", p.weapon);
				if (!lw && !ld && !weaponFirst) p.weapon = card(sheet, "weapon", p.defense);
				const bool ok = must.empty() || asks != "plan" ||
					std::any_of(must.begin(), must.end(), [&](const json& c) { return c == p.weapon || c == p.defense; });
				if (ok) break;
				++seen["worthless order"];
				REQUIRE(attempt < 399);
			}
		}
		p.kh = sheet["kwisatz_haderach"].get<bool>() && pick(2) == 0;
		if (locked.contains("dial")) {
			p.spice = locked["spice"];
			p.dial = locked["dial"];
		} else {
			p.spice = static_cast<int>(pick(sheet["dials"].size()));
			const int step = sheet["dials"][p.spice]["step"];
			const int max = sheet["dials"][p.spice]["max"];
			CHECK(max % step == 0);
			p.dial = step * static_cast<int>(pick(max / step + 1));
		}
		if (!sheet["voice"].get<std::string>().empty()) ++seen["voice"];
		if (!locked.empty()) ++seen["locked"];
		++seen["asks " + asks];
		plans[seat] = p;
		sheets[seat] = sheet;
		if (asks == "plan") finished[seat] = p;
	}

	std::optional<DecisionResponse> requestDecision(const DecisionRequest& req) override {
		DecisionResponse r;
		r.correlation_id = req.correlation_id;
		const int seat = req.actor_index;
		if (req.topic.rfind("battle.", 0) == 0 && req.context.count("plan")) makePlan(seat, json::parse(req.context.at("plan")));
		const Plan& p = plans[seat];
		if (req.topic == "battle.leader") r.payload_json = p.leaderOption;
		else if (req.topic == "battle.weapon") r.payload_json = p.weapon;
		else if (req.topic == "battle.defense") r.payload_json = p.defense;
		else if (req.topic == "battle.kwisatz_haderach") r.payload_json = p.kh ? "y" : "n";
		else if (req.topic == "battle.spice") r.payload_json = std::to_string(p.spice);
		else if (req.topic == "battle.dial") {
			const bool half = req.context.count("half_steps") && req.context.at("half_steps") == "1";
			r.payload_json = std::to_string(half ? p.dial : p.dial / 2);
		} else {
			if (req.kind == "yn") r.payload_json = req.topic == "battle.voice" || pick(2) ? "y" : "n";
			else if (req.kind == "int") r.payload_json = std::to_string(req.int_min + pick(req.int_max - req.int_min + 1));
			else r.payload_json = req.options.empty() ? "" : req.options[pick(req.options.size())];
			return r;
		}
		// A question answered from the plan: the answer must be legal.
		CAPTURE(req.topic);
		CAPTURE(sheets[seat].dump());
		CAPTURE(r.payload_json);
		if (req.kind == "select") {
			CHECK((std::find(req.options.begin(), req.options.end(), r.payload_json) != req.options.end() ||
				(r.payload_json.empty() && req.allow_none)));
		} else if (req.kind == "int") {
			CHECK(std::stoi(r.payload_json) <= req.int_max);
			CHECK(std::stoi(r.payload_json) >= req.int_min);
		}
		return r;
	}
};

double number(const json& d, const std::string& key) { return std::stod(d.value(key, "0")); }

} // namespace

TEST_SUITE("BattlePlan") {

TEST_CASE("a plan made from the sheet answers every question and is what gets revealed") {
	std::map<std::string, int> seen;
	int compared = 0;
	for (int rules = 0; rules < 4; ++rules) {
		for (unsigned int seed = 1; seed <= 60; ++seed) {
			CAPTURE(rules);
			CAPTURE(seed);
			GameFeatureSettings r = rules == 0 ? defaultFeatureSettings() : advancedFeatureSettings();
			if (rules == 2) r.advancedCombat = false;   // elites count double, no spice
			if (rules == 3) { r.voiceExactCard = true; r.leaderlessByChoice = true; }
			Game g(6, seed, true, r);
			auto own = std::make_unique<Planner>(seed);
			Planner* a = own.get();
			g.setInteractionAdapter(std::move(own));
			const std::vector<std::string> factions = {"Atreides", "Harkonnen", "Fremen", "Emperor", "Spacing Guild", "Bene Gesserit"};
			g.getEventBus().subscribe([&](const GameEvent& ge) {
				const Event& e = ge.event;
				if (e.type != EventType::BATTLE_PLANS_REVEALED) return;
				json d = e.details;
				for (const std::string side : {"attacker", "defender"}) {
					const int seat = static_cast<int>(std::find(factions.begin(), factions.end(), d[side]) - factions.begin());
					auto it = a->finished.find(seat);
					if (it == a->finished.end()) continue;   // nothing was left to choose
					const Plan p = it->second;
					a->finished.erase(it);
					CAPTURE(side);
					CAPTURE(d.dump());
					CHECK(d[side + "_leader"] == p.leader);
					CHECK(d[side + "_weapon"] == p.weapon);
					CHECK(d[side + "_defense"] == p.defense);
					CHECK(number(d, side + "_dial") * 2 == p.dial);
					CHECK(number(d, side + "_spice") == p.spice);
					CHECK((d.value(side + "_kwisatz_haderach", "") == "1") == (p.kh && !p.leader.empty()));
					++compared;
				}
			});
			g.runGame();
			for (const auto& [k, n] : a->seen) seen[k] += n;
		}
	}
	for (const auto& [k, n] : seen) MESSAGE(k << ": " << n);
	CHECK(compared > 200);
	for (const char* k : {"voice", "locked", "asks plan", "asks leader", "asks weapon", "asks defense", "asks dial",
			"blocked leader", "worthless order"}) {
		CAPTURE(k);
		CHECK(seen[k] > 0);
	}
}

}
