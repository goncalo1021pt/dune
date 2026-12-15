// Kwisatz Haderach (#94, 2019 rulebook, Atreides advanced advantage): active
// once the Atreides have lost 7 forces in battles; +2 to the leader or Cheap
// Hero it joins, in one territory per turn; that leader can't turn traitor;
// only a Lasgun/Shield explosion kills it; revived like a leader.

#include "doctest/doctest.h"
#include "cards/spice_deck.hpp"
#include "cards/traitor_deck.hpp"
#include "cards/treachery_deck.hpp"
#include "events/event_recorder.hpp"
#include "factions/atreides_ability.hpp"
#include "game.hpp"
#include "interaction/interaction_adapter.hpp"
#include "map.hpp"
#include "phases/phase_context.hpp"
#include "phases/revival_phase.hpp"
#include "player.hpp"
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

std::string detail(const json& e, const std::string& key) {
	if (!e.contains("details") || !e["details"].contains(key)) return "";
	return e["details"][key].get<std::string>();
}

struct Yes : IInteractionAdapter {
	std::vector<DecisionRequest> asked;
	std::optional<DecisionResponse> requestDecision(const DecisionRequest& req) override {
		asked.push_back(req);
		DecisionResponse r;
		r.correlation_id = req.correlation_id;
		if (req.kind == "yn") r.payload_json = req.topic == "battle.kwisatz_haderach" ? "y" : "n";
		else if (req.kind == "int") r.payload_json = std::to_string(req.int_max);
		else r.payload_json = req.options.empty() ? "" : req.options.front();
		return r;
	}
};

} // namespace

TEST_SUITE("KwisatzHaderach") {

TEST_CASE("it wakes at 7 battle losses and joins one territory a turn") {
	AtreidesAbility a;
	CHECK_FALSE(a.addBattleLosses(6));
	CHECK_FALSE(a.khAvailable(3, "Carthag"));
	CHECK(a.addBattleLosses(1));        // the 7th: it wakes
	CHECK_FALSE(a.addBattleLosses(4));  // only once
	CHECK(a.khAvailable(3, "Carthag"));
	a.khUse(3, "Carthag");
	CHECK(a.khAvailable(3, "Carthag"));        // again in the same territory
	CHECK_FALSE(a.khAvailable(3, "Arrakeen"));  // not elsewhere that turn
	CHECK(a.khAvailable(4, "Arrakeen"));
	a.khKill();
	CHECK_FALSE(a.khAvailable(5, "Arrakeen"));
	a.khRevive();
	CHECK(a.khAvailable(5, "Arrakeen"));
}

TEST_CASE("AI games: it only appears with its rule, secretly wakes, adds 2 and stops traitors") {
	GameFeatureSettings off = advancedFeatureSettings();
	off.atreidesKwisatzHaderach = false;
	int woke = 0, used = 0, checkedValues = 0;
	for (unsigned int seed = 1; seed <= 40; ++seed) {
		CAPTURE(seed);
		for (const GameFeatureSettings& rules : {advancedFeatureSettings(), off}) {
			Game g(6, seed, false, rules);
			bool awake = false;
			json plans;
			for (const json& e : runEvents(g)) {
				const std::string priv = e.value("private_message", "");
				if (priv.find("Kwisatz Haderach awakens") != std::string::npos) {
					CHECK(rules.atreidesKwisatzHaderach);
					CHECK(e["known_by"] == json::array({0}));   // the Atreides' secret
					CHECK(e.value("message", "").empty());
					CHECK_FALSE(awake);
					awake = true;
					++woke;
				}
				if (e["type"] == "BATTLE_PLANS_REVEALED") {
					plans = e;
					for (const char* side : {"attacker", "defender"}) {
						if (detail(e, std::string(side) + "_kwisatz_haderach") != "1") continue;
						CHECK(awake);
						CHECK(detail(e, side) == "Atreides");
						CHECK_FALSE(detail(e, std::string(side) + "_leader").empty());   // never alone
						++used;
					}
				}
				if (e["type"] == "BATTLE_RESOLVED" && !plans.is_null()) {
					for (const char* side : {"attacker", "defender"}) {
						const std::string s = side;
						if (detail(plans, s + "_kwisatz_haderach") != "1") continue;
						// A leader with the Kwisatz Haderach is never a traitor.
						if (detail(e, "outcome") == "traitor") CHECK(detail(e, "traitor") != detail(plans, s + "_leader"));
						if (detail(e, "outcome") == "normal" && detail(e, s + "_leader_killed") != "1" &&
								!detail(e, s + "_value").empty()) {
							// Values can have halves with advanced combat (#123).
							CHECK(std::stod(detail(e, s + "_value")) == std::stod(detail(plans, s + "_dial")) +
								std::stoi(detail(plans, s + "_leader_power")) + 2);
							++checkedValues;
						}
					}
					plans = json();
				}
			}
		}
	}
	MESSAGE("woke " << woke << ", joined " << used << " battles, values checked " << checkedValues);
	CHECK(woke > 0);
	CHECK(used > 0);
}

TEST_CASE("a human Atreides is asked, with the leader") {
	int asked = 0;
	for (unsigned int seed = 1; seed <= 400 && asked == 0; ++seed) {
		Game g(6, seed, true, advancedFeatureSettings());
		auto adapter = std::make_unique<Yes>();
		Yes* a = adapter.get();
		g.setInteractionAdapter(std::move(adapter));
		g.setHumanSeats({true, false, false, false, false, false});
		runEvents(g);
		for (const DecisionRequest& req : a->asked) {
			if (req.topic != "battle.kwisatz_haderach") continue;
			++asked;
			CHECK(req.kind == "yn");
			CHECK(req.actor_index == 0);
			CHECK_FALSE(req.context.at("leader").empty());
			CHECK_FALSE(req.context.at("territory").empty());
		}
	}
	CHECK(asked > 0);
}

TEST_CASE("a dead Kwisatz Haderach is revived like a leader") {
	std::mt19937 rng(1);
	int turn = 5, stormSector = 1, lastStorm = 0, nextStorm = 0;
	gamePhase phase = gamePhase::REVIVAL;
	bool hasNext = false, bgCharity = false;
	std::vector<int> stormDeck, turnOrder{0};
	Player atreides(0, "Atreides");
	auto ability = std::make_unique<AtreidesAbility>();
	AtreidesAbility* kh = ability.get();
	atreides.setFactionAbility(std::move(ability));
	atreides.addLeader(Leader("Duncan Idaho", 2));
	atreides.killLeader(0);   // no leader left: revival is open
	atreides.addSpice(3);
	kh->addBattleLosses(7);
	kh->khKill();
	std::vector<Player*> players{&atreides};
	GameMap map;
	SpiceDeck spice(rng);
	TreacheryDeck treachery(rng);
	TraitorDeck traitors(rng);
	const GameFeatureSettings rules = advancedFeatureSettings();
	std::vector<bool> human{false};
	PhaseContext ctx(turn, phase, players, 1, map, stormSector, lastStorm, nextStorm, hasNext,
		stormDeck, spice, treachery, traitors, turnOrder, bgCharity, rng, false, nullptr, nullptr, nullptr, rules);
	ctx.humanSeats = &human;
	RevivalPhase().execute(ctx);
	// Both cost 2; the AI takes the first of the strongest: Duncan Idaho.
	CHECK(atreides.getAliveLeaders().size() == 1);
	CHECK(atreides.getSpice() == 1);
	CHECK_FALSE(kh->khAlive());

	// A human picks the Kwisatz Haderach, offered beside the dead leader.
	struct PickKH : IInteractionAdapter {
		std::vector<std::string> options;
		std::optional<DecisionResponse> requestDecision(const DecisionRequest& req) override {
			options = req.options;
			DecisionResponse r;
			r.correlation_id = req.correlation_id;
			r.payload_json = AtreidesAbility::kKwisatzHaderachName;
			return r;
		}
	} pick;
	ctx.adapter = &pick;
	human = {true};
	++turn;
	atreides.addSpice(1);
	atreides.killLeader(0);
	RevivalPhase().execute(ctx);
	CHECK(pick.options == std::vector<std::string>{"Duncan Idaho", AtreidesAbility::kKwisatzHaderachName,
		RevivalPhase::kNoLeaderRevival});
	CHECK(kh->khAlive());
	CHECK(atreides.getAliveLeaders().empty());
	CHECK(atreides.getSpice() == 0);
}

}
