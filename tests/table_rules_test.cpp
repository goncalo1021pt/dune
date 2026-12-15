// Table and house rules (#124): each is a Custom switch, off by default.

#include "doctest/doctest.h"
#include "cards/treachery_deck.hpp"
#include "events/event_recorder.hpp"
#include "game.hpp"
#include "interaction/interaction_adapter.hpp"
#include "map.hpp"
#include "phases/mentat_pause_phase.hpp"
#include "rules.hpp"
#include "settings.hpp"

#include <nlohmann/json.hpp>

#include <memory>
#include <random>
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

struct PickNoLeader : IInteractionAdapter {
	std::vector<DecisionRequest> asked;
	std::optional<DecisionResponse> requestDecision(const DecisionRequest& req) override {
		asked.push_back(req);
		DecisionResponse r;
		r.correlation_id = req.correlation_id;
		if (req.kind == "yn") r.payload_json = "n";
		else if (req.kind == "int") r.payload_json = std::to_string(req.topic.rfind("bidding.", 0) == 0 ? req.int_min : req.int_max);
		else if (req.topic == "battle.leader" && !req.options.empty()) r.payload_json = req.options.back();
		else r.payload_json = req.options.empty() ? "" : req.options.front();
		return r;
	}
};

} // namespace

TEST_SUITE("TableRules") {

TEST_CASE("every table and house rule is off in both presets") {
	const json catalog = json::parse(Rules::catalogJson());
	int count = 0;
	for (const json& r : catalog["rules"]) {
		if (r["group"] != "table" && r["group"] != "house") continue;
		++count;
		CHECK(r["implemented"] == true);
		CHECK(catalog["presets"]["basic"][r["key"].get<std::string>()] == false);
		CHECK(catalog["presets"]["advanced"][r["key"].get<std::string>()] == false);
	}
	CHECK(count == 12);
}

TEST_CASE("contested strongholds don't count, with the rule") {
	GameMap m;
	m.initializeMap();
	m.addUnitsToTerritory("Arrakeen", 0, 3, 0, -1);
	m.addUnitsToTerritory("Carthag", 0, 3, 0, -1);
	m.addUnitsToTerritory("Sietch Tabr", 0, 3, 0, -1);
	m.addUnitsToTerritory("Sietch Tabr", 1, 2, 0, -1);   // contested
	CHECK(MentatPausePhase::winningSide(m, 6) == std::vector<int>{0});
	CHECK(MentatPausePhase::winningSide(m, 6, 4, true).empty());
}

TEST_CASE("3 extra Karama cards") {
	std::mt19937 rng(1);
	TreacheryDeck base(rng), extra(rng);
	base.initialize();
	extra.initialize(3);
	CHECK(extra.getTotalCards() == base.getTotalCards() + 3);
	int karama = 0;
	while (extra.remainingCards() > 0) karama += extra.drawCard().name == "Karama" ? 1 : 0;
	CHECK(karama == 5);
}

TEST_CASE("no Guild special victory: turn-limit games go to someone else") {
	GameFeatureSettings rules;
	rules.noGuildSpecialVictory = true;
	int limit = 0;
	for (unsigned int seed = 1; seed <= 30; ++seed) {
		Game g(6, seed, false, rules);
		for (const json& e : runEvents(g)) {
			if (e["type"] != "GAME_ENDED") continue;
			const std::string msg = e.value("message", "");
			CHECK(msg.find("Spacing Guild wins") == std::string::npos);
			CHECK(msg.find("Spacing Guild and their ally") == std::string::npos);
			if (msg.find("turn limit") != std::string::npos) ++limit;
		}
	}
	CHECK(limit > 0);
}

TEST_CASE("Harkonnen may redraw traitors with 2+ of their own leaders") {
	GameFeatureSettings rules;
	rules.harkonnenTraitorRedraw = true;
	int redraws = 0;
	for (unsigned int seed = 1; seed <= 200; ++seed) {
		Game g(6, seed, false, rules);
		Game plain(6, seed, false);
		const auto events = runEvents(g);
		for (const json& e : events) {
			if (e.value("message", "") == "Harkonnen draw their traitor cards again") ++redraws;
		}
		// Without the rule, never.
		for (const json& e : runEvents(plain)) {
			CHECK(e.value("message", "") != "Harkonnen draw their traitor cards again");
		}
		if (redraws > 0) break;
	}
	CHECK(redraws > 0);
}

TEST_CASE("fight without a leader by choice: offered only with the rule, and no cards are played") {
	for (bool on : {false, true}) {
		CAPTURE(on);
		GameFeatureSettings rules;
		rules.leaderlessByChoice = on;
		bool offered = false, foughtLeaderless = false;
		for (unsigned int seed = 1; seed <= 20 && !foughtLeaderless; ++seed) {
			Game g(6, seed, true, rules);
			auto adapter = std::make_unique<PickNoLeader>();
			PickNoLeader* a = adapter.get();
			g.setInteractionAdapter(std::move(adapter));
			g.setHumanSeats({true, false, false, false, false, false});
			for (const json& e : runEvents(g)) {
				if (e["type"] != "BATTLE_PLANS_REVEALED") continue;
				const json& d = e["details"];
				for (const char* side : {"attacker", "defender"}) {
					const std::string s = side;
					if (d[s] != "Atreides" || !d[s + "_leader"].get<std::string>().empty()) continue;
					foughtLeaderless = true;
					CHECK(d[s + "_weapon"].get<std::string>().empty());
					CHECK(d[s + "_defense"].get<std::string>().empty());
				}
			}
			for (const DecisionRequest& req : a->asked) {
				if (req.topic != "battle.leader") continue;
				const bool has = !req.options.empty() && req.options.back() == "No leader (and no cards)";
				if (has) offered = true;
			}
		}
		CHECK(offered == on);
		if (on) CHECK(foughtLeaderless);
	}
}

}
