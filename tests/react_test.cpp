// Reactions (#157): every chance to play a card against (or into) what is
// happening says so in its context, and with open reactions the whole table is
// asked, the same way whether or not anyone holds a card.

#include "doctest/doctest.h"
#include "cards/spice_deck.hpp"
#include "cards/traitor_deck.hpp"
#include "cards/treachery_deck.hpp"
#include "factions/atreides_ability.hpp"
#include "factions/emperor_ability.hpp"
#include "factions/harkonnen_ability.hpp"
#include "game.hpp"
#include "interaction/interaction_adapter.hpp"
#include "map.hpp"
#include "phases/phase_context.hpp"
#include "player.hpp"
#include "reactions/reaction_engine.hpp"
#include "settings.hpp"

#include <algorithm>
#include <map>
#include <memory>
#include <random>
#include <string>
#include <vector>

namespace {

struct Answers : IInteractionAdapter {
	std::vector<DecisionRequest> asked;
	std::vector<std::string> table;   // who reacts, one per window; then nobody
	std::string play = "n";
	std::optional<DecisionResponse> requestDecision(const DecisionRequest& req) override {
		asked.push_back(req);
		DecisionResponse r;
		r.correlation_id = req.correlation_id;
		if (req.topic == "react.window") {
			if (!table.empty()) {
				r.payload_json = table.front();
				table.erase(table.begin());
			}
		} else if (req.kind == "yn") r.payload_json = play;
		else if (req.kind == "int") r.payload_json = std::to_string(req.int_min);
		else r.payload_json = req.options.empty() ? "" : req.options.front();
		return r;
	}
};

// Three people at one screen: 0 Atreides, 1 Harkonnen, 2 Emperor.
struct Table {
	std::mt19937 rng{6};
	int turn = 4;
	gamePhase phase = gamePhase::BATTLE;
	Player a{0, "Atreides"}, h{1, "Harkonnen"}, e{2, "Emperor"};
	std::vector<Player*> players{&a, &h, &e};
	GameMap map;
	int stormSector = 1, lastStorm = 0, nextStorm = 0;
	bool hasNextStorm = false, bgCharity = false;
	std::vector<int> stormDeck, turnOrder{0, 1, 2};
	SpiceDeck spice{rng};
	TreacheryDeck treachery{rng};
	TraitorDeck traitors{rng};
	GameFeatureSettings rules;
	ReactionEngine reactions;
	Answers adapter;
	std::vector<bool> human{true, true, true};
	std::unique_ptr<PhaseContext> ctx;

	explicit Table(bool open) {
		a.setFactionAbility(std::make_unique<AtreidesAbility>());
		h.setFactionAbility(std::make_unique<HarkonnenAbility>());
		e.setFactionAbility(std::make_unique<EmperorAbility>());
		map.initializeMap();
		reactions.setOpenReactions(open);
		ctx = std::make_unique<PhaseContext>(turn, phase, players, 3, map, stormSector, lastStorm, nextStorm,
			hasNextStorm, stormDeck, spice, treachery, traitors, turnOrder, bgCharity, rng, true, nullptr, &adapter,
			&reactions, rules);
		ctx->humanSeats = &human;
	}
	bool prescience() { return reactions.dispatchKaramaBlock(*ctx, 0, "Prescience"); }
};

// Answers everything at random, and checks every reaction question.
struct Anyone : IInteractionAdapter {
	std::mt19937 rng;
	std::map<std::string, int> seen;
	explicit Anyone(unsigned int seed) : rng(seed) {}
	std::optional<DecisionResponse> requestDecision(const DecisionRequest& req) override {
		auto pick = [&](int n) { return std::uniform_int_distribution<int>(0, n - 1)(rng); };
		if (req.topic.rfind("react.", 0) == 0) {
			++seen[req.topic];
			CHECK(req.context.count("react") == 1);
			CHECK_FALSE(req.context.at("action").empty());
			if (req.topic == "react.window") {
				CHECK(req.actor_index == -1);
				CHECK(req.allow_none);
				CHECK(req.context.count("card") == 0);   // never what someone holds
			} else if (req.topic != "react.nothing") {
				CHECK(req.kind == "yn");
				CHECK_FALSE(req.context.at("card").empty());
			}
		}
		DecisionResponse r;
		r.correlation_id = req.correlation_id;
		if (req.kind == "yn") r.payload_json = pick(2) ? "y" : "n";
		else if (req.kind == "int") r.payload_json = std::to_string(req.int_min + pick(req.int_max - req.int_min + 1));
		else if (req.allow_none && pick(2)) r.payload_json = "";
		else r.payload_json = req.options.empty() ? "" : req.options[static_cast<size_t>(pick(static_cast<int>(req.options.size())))];
		return r;
	}
};

} // namespace

TEST_SUITE("React") {

TEST_CASE("without open reactions only a holder is asked, with what it would stop") {
	Table t(false);
	CHECK_FALSE(t.prescience());
	CHECK(t.adapter.asked.empty());
	t.h.addTreacheryCard("Karama");
	t.adapter.play = "y";
	CHECK(t.prescience());
	REQUIRE(t.adapter.asked.size() == 1);
	const DecisionRequest& q = t.adapter.asked[0];
	CHECK(q.topic == "react.karama_block");
	CHECK(q.actor_index == 1);
	CHECK(q.context.at("react") == "1");
	CHECK(q.context.at("card") == "Karama");
	CHECK(q.context.at("action") == "Atreides will use prescience");
	CHECK(t.h.getTreacheryCards().empty());
}

TEST_CASE("open reactions ask the table the same, whoever holds a Karama") {
	std::vector<DecisionRequest> first;
	for (int holder : {-1, 1, 2}) {
		CAPTURE(holder);
		Table t(true);
		if (holder >= 0) t.players[static_cast<size_t>(holder)]->addTreacheryCard("Karama");
		CHECK_FALSE(t.prescience());   // nobody reacts
		REQUIRE(t.adapter.asked.size() == 1);
		first.push_back(t.adapter.asked[0]);
	}
	for (const DecisionRequest& q : first) {
		CHECK(q.topic == "react.window");
		CHECK(q.actor_index == -1);
		CHECK(q.prompt == first[0].prompt);
		CHECK(q.context == first[0].context);
		CHECK(q.options == std::vector<std::string>{"Harkonnen", "Emperor"});
	}
}

TEST_CASE("whoever reacts is asked alone; without a card they are told, and the table is asked again") {
	Table t(true);
	t.e.addTreacheryCard("Karama");
	t.adapter.table = {"Harkonnen", "Emperor"};
	t.adapter.play = "y";
	CHECK(t.prescience());
	std::vector<std::string> topics;
	for (const auto& q : t.adapter.asked) topics.push_back(q.topic);
	CHECK(topics == std::vector<std::string>{"react.window", "react.nothing", "react.window", "react.karama_block"});
	CHECK(t.adapter.asked[1].actor_index == 1);
	CHECK(t.adapter.asked[2].options == std::vector<std::string>{"Emperor"});
	CHECK(t.adapter.asked[3].context.at("react") == "asked");   // no countdown any more
	CHECK(t.e.getTreacheryCards().empty());
}

TEST_CASE("whole hot-seat games with open reactions") {
	std::map<std::string, int> seen;
	for (unsigned int seed = 1; seed <= 12; ++seed) {
		CAPTURE(seed);
		Game g(6, seed, true, advancedFeatureSettings());
		auto own = std::make_unique<Anyone>(seed);
		Anyone* a = own.get();
		g.setInteractionAdapter(std::move(own));
		g.setOpenReactions(true);
		g.runGame();
		for (const auto& [k, n] : a->seen) seen[k] += n;
	}
	for (const auto& [k, n] : seen) MESSAGE(k << ": " << n);
	for (const char* k : {"react.window", "react.nothing", "react.karama_block", "react.weather_control", "react.hajr", "react.revival"}) {
		CAPTURE(k);
		CHECK(seen[k] > 0);
	}
}

}
