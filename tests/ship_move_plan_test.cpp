// Shipping and moving on one screen (#154): the first question carries a
// sheet (context "plan"). A plan made from the sheet alone must answer every
// question that follows, and be exactly the shipment or move that happens.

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
	bool active = false;
	std::string kind, mode, modeOption, from, fromOption, to, sectorOption;
	int total = 0, elite = 0, cost = 0;
	bool karama = false, stay = false;
};

struct Planner : IInteractionAdapter {
	std::mt19937 rng;
	std::map<int, Plan> plans;
	std::map<std::string, int> seen;

	explicit Planner(unsigned int seed) : rng(seed) {}

	int pick(std::size_t n) { return std::uniform_int_distribution<int>(0, static_cast<int>(n) - 1)(rng); }

	void split(Plan& p, int normal, int elite, int most) {
		p.total = 1 + pick(static_cast<std::size_t>(std::min(most, normal + elite)));
		const int lo = std::max(0, p.total - normal), hi = std::min(p.total, elite);
		p.elite = lo + pick(static_cast<std::size_t>(hi - lo + 1));
	}

	void landOn(Plan& p, const json& target) {
		p.to = target["name"];
		const json& sectors = target["sectors"];
		if (!sectors.empty()) p.sectorOption = sectors[static_cast<std::size_t>(pick(sectors.size()))]["option"];
	}

	Plan shipPlan(const json& s) {
		Plan p;
		p.kind = "ship";
		p.mode = "reserves";
		if (!s["modes"].empty()) {
			const json& m = s["modes"][static_cast<std::size_t>(pick(s["modes"].size()))];
			p.mode = m["mode"];
			p.modeOption = m["option"];
		}
		if (p.mode == "reserves") {
			if (s["targets"].empty()) return {};
			const json& t = s["targets"][static_cast<std::size_t>(pick(s["targets"].size()))];
			p.karama = s["karama"].get<bool>() && (t["costs"].size() < 2 || pick(2));
			const json& costs = p.karama ? t["karama_costs"] : t["costs"];
			split(p, s["reserves"]["normal"], s["reserves"]["elite"], static_cast<int>(costs.size()) - 1);
			p.cost = costs[static_cast<std::size_t>(p.total)];
			landOn(p, t);
		} else {
			if (s["sources"].empty()) return {};
			const json& from = s["sources"][static_cast<std::size_t>(pick(s["sources"].size()))];
			p.from = from["territory"];
			p.fromOption = from["option"];
			json costs = s["return_costs"];
			if (p.mode == "cross") {
				std::vector<json> open;
				for (const json& t : s["cross_targets"]) if (t["name"] != p.from) open.push_back(t);
				if (open.empty()) return {};
				const json t = open[static_cast<std::size_t>(pick(open.size()))];
				costs = t["costs"];
				landOn(p, t);
			}
			if (costs.size() < 2) return {};
			split(p, from["normal"], from["elite"], static_cast<int>(costs.size()) - 1);
			p.cost = costs[static_cast<std::size_t>(p.total)];
		}
		p.active = true;
		++seen["ship " + p.mode];
		if (p.karama) ++seen["karama"];
		return p;
	}

	Plan movePlan(const json& s) {
		Plan p;
		p.kind = "move";
		REQUIRE_FALSE(s["sources"].empty());
		const json& from = s["sources"][static_cast<std::size_t>(pick(s["sources"].size()))];
		p.from = from["territory"];
		p.fromOption = from["option"];
		const std::string to = from["to"][static_cast<std::size_t>(pick(from["to"].size()))];
		for (const json& t : s["targets"]) if (t["name"] == to) landOn(p, t);
		REQUIRE(p.to == to);
		split(p, from["normal"], from["elite"], 100);
		p.stay = pick(2) == 0;
		p.active = true;
		++seen[s["second"].get<bool>() ? "second move" : "move"];
		return p;
	}

	std::optional<DecisionResponse> requestDecision(const DecisionRequest& req) override {
		DecisionResponse r;
		r.correlation_id = req.correlation_id;
		const std::string& t = req.topic;
		const bool mine = (t.rfind("ship.", 0) == 0 && t != "ship.free_force") || t.rfind("move.", 0) == 0 || t == "elite.count";
		if (!mine) {
			if (req.kind == "yn") r.payload_json = pick(2) ? "y" : "n";
			else if (req.kind == "int") r.payload_json = std::to_string(req.int_min + pick(static_cast<std::size_t>(req.int_max - req.int_min + 1)));
			else r.payload_json = req.options.empty() ? "" : req.options[static_cast<std::size_t>(pick(req.options.size()))];
			return r;
		}
		Plan& p = plans[req.actor_index];
		CAPTURE(t);
		CAPTURE(req.prompt);
		if (req.context.count("plan")) {
			CHECK((t == "ship.type" || t == "ship.to" || t == "move.from"));
			const json sheet = json::parse(req.context.at("plan"));
			if (p.active) CHECK(p.kind == "ship");   // a move always happens
			p = sheet["kind"] == "ship" ? shipPlan(sheet) : movePlan(sheet);
			if (!p.active) { r.payload_json = ""; return r; }
		}
		REQUIRE(p.active);
		if (t == "ship.type") r.payload_json = p.modeOption;
		else if (t == "ship.from" || t == "move.from") r.payload_json = p.from;
		else if (t == "ship.from_sector" || t == "move.from_sector") r.payload_json = p.fromOption;
		else if (t == "ship.to" || t == "move.to") r.payload_json = p.to;
		else if (t == "ship.sector" || t == "move.sector") r.payload_json = p.sectorOption;
		else if (t == "ship.count" || t == "move.count") r.payload_json = std::to_string(p.total);
		else if (t == "elite.count" || t == "ship.elite") r.payload_json = std::to_string(p.elite);
		else if (t == "ship.karama") r.payload_json = p.karama ? "y" : "n";
		else if (t == "move.advisors") { r.payload_json = p.stay ? "y" : "n"; ++seen["advisors"]; }
		else FAIL("unexpected topic");
		CAPTURE(r.payload_json);
		if (req.kind == "select") {
			CHECK(std::find(req.options.begin(), req.options.end(), r.payload_json) != req.options.end());
		} else if (req.kind == "int") {
			CHECK(std::stoi(r.payload_json) >= req.int_min);
			CHECK(std::stoi(r.payload_json) <= req.int_max);
		}
		return r;
	}
};

} // namespace

TEST_SUITE("ShipMovePlan") {

TEST_CASE("a plan made from the sheet is the shipment or move that happens") {
	const std::vector<std::string> factions = {"Atreides", "Harkonnen", "Fremen", "Emperor", "Spacing Guild", "Bene Gesserit"};
	std::map<std::string, int> seen;
	int compared = 0;
	for (int rules = 0; rules < 3; ++rules) {
		for (unsigned int seed = 1; seed <= 60; ++seed) {
			CAPTURE(rules);
			CAPTURE(seed);
			GameFeatureSettings r = rules == 0 ? defaultFeatureSettings() : advancedFeatureSettings();
			if (rules == 2) { r.fremenMoveIntoStorm = true; r.advisorsWithAlly = true; r.ornithoptersBeforeShipping = true; }
			Game g(6, seed, true, r);
			auto own = std::make_unique<Planner>(seed);
			Planner* a = own.get();
			g.setInteractionAdapter(std::move(own));
			// A plan is spent by its event. Plans left over when the next one
			// is made were stopped by someone's Karama.
			g.getEventBus().subscribe([&](const GameEvent& ge) {
				const Event& e = ge.event;
				if (e.type != EventType::UNITS_SHIPPED && e.type != EventType::UNITS_MOVED) return;
				const int seat = static_cast<int>(std::find(factions.begin(), factions.end(), e.playerFaction) - factions.begin());
				auto it = a->plans.find(seat);
				if (it == a->plans.end() || !it->second.active) return;   // e.g. a free advisor
				Plan& p = it->second;
				if ((p.kind == "ship") != (e.type == EventType::UNITS_SHIPPED)) return;
				CAPTURE(e.message);
				CAPTURE(p.mode);
				CAPTURE(p.cost);
				CHECK(e.territory == (p.mode == "return" ? p.from : p.to));
				CHECK(e.message.find(" " + std::to_string(p.total) + " ") != std::string::npos);
				if (p.kind == "ship" && p.cost > 0) CHECK(e.message.find("for " + std::to_string(p.cost) + " spice") != std::string::npos);
				if (e.details.count("from")) CHECK(e.details.at("from") == p.from);
				p.active = false;
				++compared;
			});
			g.runGame();
			for (const auto& [k, n] : a->seen) seen[k] += n;
		}
	}
	int planned = 0;
	for (const char* k : {"ship reserves", "ship cross", "ship return", "move", "second move"}) planned += seen[k];
	for (const auto& [k, n] : seen) MESSAGE(k << ": " << n);
	MESSAGE("planned " << planned << ", happened " << compared);
	for (const char* k : {"ship reserves", "ship cross", "ship return", "karama", "move", "second move", "advisors"}) {
		CAPTURE(k);
		CHECK(seen[k] > 0);
	}
	CHECK(compared > planned * 9 / 10);   // only a Karama may stop one
}

}
