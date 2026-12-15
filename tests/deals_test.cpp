// House rules for deals (#124), as Bidding starts: spice gifts, Treachery Card
// trades, and the Emperor backing another player's bids.

#include "doctest/doctest.h"
#include "cards/spice_deck.hpp"
#include "cards/traitor_deck.hpp"
#include "cards/treachery_deck.hpp"
#include "events/event.hpp"
#include "factions/atreides_ability.hpp"
#include "factions/emperor_ability.hpp"
#include "factions/fremen_ability.hpp"
#include "game.hpp"
#include "interaction/interaction_adapter.hpp"
#include "logger/event_logger.hpp"
#include "map.hpp"
#include "phases/ally_support.hpp"
#include "phases/deals.hpp"
#include "phases/phase_context.hpp"
#include "player.hpp"

#include <algorithm>
#include <deque>
#include <map>
#include <memory>
#include <random>
#include <string>
#include <vector>

namespace {

using Cards = std::vector<std::string>;

struct Log : EventLogger {
	std::vector<Event> events;
	void logEvent(const Event& e) override { events.push_back(e); }
	void logError(const std::string&) override {}
	void logDebug(const std::string&) override {}
};

// Answers each topic from its own queue, then declines.
struct Queue : IInteractionAdapter {
	std::map<std::string, std::deque<std::string>> by;
	std::vector<DecisionRequest> asked;
	std::optional<DecisionResponse> requestDecision(const DecisionRequest& req) override {
		asked.push_back(req);
		DecisionResponse r;
		r.correlation_id = req.correlation_id;
		auto& q = by[req.topic];
		if (!q.empty()) {
			r.payload_json = q.front();
			q.pop_front();
		} else if (req.kind == "yn") r.payload_json = "n";
		else if (req.kind == "int") r.payload_json = std::to_string(req.int_min);
		else r.payload_json = req.options.empty() ? "" : req.options.front();
		return r;
	}
	int count(const std::string& topic) const {
		return static_cast<int>(std::count_if(asked.begin(), asked.end(),
			[&](const DecisionRequest& r) { return r.topic == topic; }));
	}
};

// Seat 0 Fremen (human), seat 1 the Emperor, seat 2 Atreides.
struct Table {
	std::mt19937 rng{5};
	int turn = 2;
	gamePhase phase = gamePhase::BIDDING;
	Player f{0, "Fremen"}, e{1, "Emperor"}, a{2, "Atreides"};
	std::vector<Player*> players{&f, &e, &a};
	GameMap map;
	int stormSector = 1, lastStorm = 0, nextStorm = 0;
	bool hasNextStorm = false, bgCharity = false;
	std::vector<int> stormDeck, turnOrder{0, 1, 2};
	SpiceDeck spice{rng};
	TreacheryDeck treachery{rng};
	TraitorDeck traitors{rng};
	Log log;
	Queue answers;
	GameFeatureSettings rules;
	std::vector<bool> human{true, false, false};
	std::unique_ptr<PhaseContext> ctx;

	Table() {
		f.setFactionAbility(std::make_unique<FremenAbility>());
		e.setFactionAbility(std::make_unique<EmperorAbility>());
		a.setFactionAbility(std::make_unique<AtreidesAbility>());
		f.setSpice(10);
		e.setSpice(10);
		a.setSpice(10);
		map.initializeMap();
		ctx = std::make_unique<PhaseContext>(turn, phase, players, 3, map, stormSector, lastStorm, nextStorm,
			hasNextStorm, stormDeck, spice, treachery, traitors, turnOrder, bgCharity, rng, true, &log, &answers,
			nullptr, rules);
		ctx->humanSeats = &human;
	}
};

} // namespace

TEST_SUITE("Deals") {

TEST_CASE("nothing is asked with the rules off") {
	Table t;
	t.f.addTreacheryCard("Shield");
	playerDeals(*t.ctx);
	AllySupport support;
	support.askBacking(*t.ctx);
	CHECK(t.answers.asked.empty());
	CHECK(t.log.events.empty());
}

TEST_CASE("a spice gift, after going back once") {
	Table t;
	t.rules.spiceGifts = true;
	t.answers.by["deal.spice_to"] = {"Emperor", "Atreides"};
	t.answers.by["deal.spice_amount"] = {kDecisionBack, "4"};
	playerDeals(*t.ctx);
	CHECK(t.f.getSpice() == 6);
	CHECK(t.e.getSpice() == 10);
	CHECK(t.a.getSpice() == 14);
	REQUIRE(t.log.events.size() == 1);
	CHECK(t.log.events[0].message == "Fremen gives Atreides 4 spice");
}

TEST_CASE("selling a card: the AI pays a fair price and no more") {
	for (const auto& [price, sold] : std::vector<std::pair<std::string, bool>>{{"4", true}, {"9", false}}) {
		CAPTURE(price);
		Table t;
		t.rules.cardTrading = true;
		t.f.addTreacheryCard("Shield");
		t.answers.by["deal.card"] = {"Shield"};
		t.answers.by["deal.partner"] = {"Atreides"};
		t.answers.by["deal.for"] = {"Spice"};
		t.answers.by["deal.price"] = {price};
		playerDeals(*t.ctx);
		CHECK(t.f.getTreacheryCards() == (sold ? Cards{} : Cards{"Shield"}));
		CHECK(t.a.getTreacheryCards() == (sold ? Cards{"Shield"} : Cards{}));
		CHECK(t.f.getSpice() == (sold ? 14 : 10));
		CHECK(t.a.getSpice() == (sold ? 6 : 10));
		REQUIRE(t.log.events.size() == 1);
		CHECK(t.log.events[0].message.find("Shield") == std::string::npos);   // the others don't see the card
		if (sold) CHECK(t.log.events[0].knownBy == std::vector<int>{0, 2});
	}
}

TEST_CASE("swapping cards: the AI offers its worst one, and the seller confirms") {
	for (bool confirm : {true, false}) {
		CAPTURE(confirm);
		Table t;
		t.rules.cardTrading = true;
		t.f.addTreacheryCard("Shield");
		t.a.addTreacheryCard("Lasgun");
		t.a.addTreacheryCard("Kulon");
		t.answers.by["deal.card"] = {"Shield"};
		t.answers.by["deal.partner"] = {"Atreides"};
		t.answers.by["deal.for"] = {"One of their cards"};
		t.answers.by["deal.confirm"] = {confirm ? "y" : "n"};
		playerDeals(*t.ctx);
		CHECK(t.f.getTreacheryCards() == (confirm ? Cards{"Kulon"} : Cards{"Shield"}));
		CHECK(t.a.getTreacheryCards() == (confirm ? Cards{"Lasgun", "Shield"} : Cards{"Lasgun", "Kulon"}));
	}
}

TEST_CASE("a full hand can't buy, and a player makes at most 3 offers a turn") {
	Table t;
	t.rules.cardTrading = true;
	t.f.addTreacheryCard("Kulon");
	for (int i = 0; i < 4; ++i) t.a.addTreacheryCard("Shield");
	t.answers.by["deal.card"] = std::deque<std::string>(9, "Kulon");
	t.answers.by["deal.partner"] = std::deque<std::string>(9, "Atreides");
	playerDeals(*t.ctx);
	CHECK(t.answers.count("deal.card") == 3);
	for (const auto& q : t.answers.asked) {
		if (q.topic == "deal.for") CHECK(q.options == Cards{"One of their cards"});
	}
	CHECK(t.f.getTreacheryCards() == Cards{"Kulon"});
}

TEST_CASE("the Emperor backs a non-ally's bids") {
	Table t;
	t.rules.emperorBacksBids = true;
	t.human = {false, true, false};
	t.map.setAlliance(1, 2);
	t.answers.by["emperor.back_bids"] = {"Fremen"};
	t.answers.by["emperor.back_amount"] = {"6"};
	AllySupport support;
	support.askBacking(*t.ctx);
	REQUIRE_FALSE(t.answers.asked.empty());
	CHECK(t.answers.asked[0].options == Cards{"Nobody", "Fremen"});   // not their ally
	CHECK(support.buyingPower(*t.ctx, 0) == 16);
	CHECK(support.buyingPower(*t.ctx, 2) == 10);
	// The bidder's own spice goes first.
	support.pay(*t.ctx, 0, 13, "Fremen's card");
	CHECK(t.f.getSpice() == 0);
	CHECK(t.e.getSpice() == 7);
	CHECK(support.fromBacker(*t.ctx, 0) == 3);
	// Never more than the Emperor still has.
	t.e.setSpice(1);
	CHECK(support.buyingPower(*t.ctx, 0) == 1);
}

TEST_CASE("a rich AI Emperor backs a broke player") {
	Table t;
	t.rules.emperorBacksBids = true;
	t.e.setSpice(15);
	t.a.setSpice(1);
	AllySupport support;
	support.askBacking(*t.ctx);
	CHECK(support.fromBacker(*t.ctx, 2) == 4);
	CHECK(support.fromBacker(*t.ctx, 0) == 0);
}

TEST_CASE("the Emperor's ally bids with the Emperor's spice, which comes back") {
	Table t;
	t.map.setAlliance(0, 1);   // Fremen and the Emperor
	t.e.setSpice(0);
	AllySupport support;
	support.ask(*t.ctx, "bids");   // even with nothing yet: it collects during the phase
	CHECK(support.buyingPower(*t.ctx, 0) == 10);
	t.e.setSpice(8);
	CHECK(support.buyingPower(*t.ctx, 0) == 18);
	for (int card = 0; card < 3; ++card) {
		support.pay(*t.ctx, 0, 7, "Fremen's card");
		CHECK(t.e.getSpice() == 1);
		CHECK(t.f.getSpice() == 10);   // theirs is untouched
		t.e.getFactionAbility()->onOtherFactionPaidForCard(*t.ctx, 0, 7);
		CHECK(t.e.getSpice() == 8);
	}
	// More than the Emperor has: the rest is the bidder's own.
	support.pay(*t.ctx, 0, 12, "Fremen's card");
	CHECK(t.e.getSpice() == 0);
	CHECK(t.f.getSpice() == 6);
}

TEST_CASE("a human Emperor may refuse to share") {
	for (bool share : {true, false}) {
		Table t;
		t.human = {false, true, false};
		t.map.setAlliance(0, 1);
		t.answers.by["ally.share"] = {share ? "y" : "n"};
		AllySupport support;
		support.ask(*t.ctx, "bids");
		CHECK(support.buyingPower(*t.ctx, 0) == (share ? 20 : 10));
	}
}

} // TEST_SUITE
