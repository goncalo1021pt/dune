// Truthtrance: one yes/no question from a fixed list, answered truthfully by
// the engine in front of everyone; then the card is discarded.

#include "doctest/doctest.h"
#include "factions/harkonnen_ability.hpp"
#include "phases/battle_phase.hpp"
#include "phases/bidding_phase.hpp"
#include "reactions/truthtrance.hpp"
#include "ship_table.hpp"

namespace {

using Cards = std::vector<std::string>;

const std::string kCardQ = "Do you hold a certain Treachery Card?";
const std::string kTraitorQ = "Is a certain leader your traitor?";
const std::string kSpiceQ = "Do you have at least a certain amount of spice?";

// Seat 0 a human Fremen holding Truthtrance, seat 1 an AI Atreides.
struct Trance : Table {
	explicit Trance(const std::string& faction = "Fremen") : Table(faction, GameFeatureSettings{}) {
		treachery.initialize();
		you.addTreacheryCard("Truthtrance");
		atreides.addTreacheryCard("Lasgun");
		atreides.addTraitorCard("Stilgar");
		atreides.setSpice(7);
		you.addLeader(Leader("Stilgar", 7));
		you.addLeader(Leader("Chani", 6));
	}
	void asks(const std::string& about, const std::string& detail, const std::string& whom = "Atreides") {
		adapter.answers = {{"truthtrance.player", whom}, {"truthtrance.question", about}, {"truthtrance.detail", detail}};
		Truthtrance::offer(*ctx);
	}
	const DecisionRequest* question(const std::string& topic) const {
		for (const auto& q : adapter.asked) if (q.topic == topic) return &q;
		return nullptr;
	}
};

} // namespace

TEST_SUITE("Truthtrance") {

TEST_CASE("the answer is the truth, and everyone hears it") {
	struct Case { std::string about, detail, said; };
	const std::vector<Case> cases = {
		{kCardQ, "Lasgun", "do you hold Lasgun? Yes"},
		{kCardQ, "Shield", "do you hold Shield? No"},
		{kTraitorQ, "Stilgar", "is Stilgar your traitor? Yes"},
		{kTraitorQ, "Chani", "is Chani your traitor? No"},
		{kSpiceQ, "7", "do you have at least 7 spice? Yes"},
		{kSpiceQ, "8", "do you have at least 8 spice? No"},
	};
	for (const Case& c : cases) {
		CAPTURE(c.said);
		Trance t;
		t.asks(c.about, c.detail);
		REQUIRE(t.log.lines.size() == 1);
		CHECK(t.log.lines[0] == "Fremen plays Truthtrance and asks Atreides: " + c.said);
		CHECK(t.you.getTreacheryCards().empty());
		CHECK(t.treachery.getDiscardPile() == Cards{"Truthtrance"});
		CHECK(t.atreides.getTreacheryCards() == Cards{"Lasgun"});
	}
}

TEST_CASE("not now keeps the card, and nothing is said") {
	Trance t;
	t.asks(kCardQ, "Lasgun", "Not now");
	CHECK(t.you.getTreacheryCards() == Cards{"Truthtrance"});
	CHECK(t.log.lines.empty());
	CHECK(t.adapter.asked.size() == 1);
}

TEST_CASE("the choices give nothing away") {
	Trance t;
	t.asks(kCardQ, "Lasgun");
	// Every card in the game once, not just those someone holds.
	CHECK(t.question("truthtrance.detail")->options == t.treachery.cardNames());
	CHECK(t.treachery.cardNames().size() == 23);
	// Only the Bene Gesserit are asked about a prediction.
	CHECK(t.question("truthtrance.question")->options.size() == 3);
	Trance l;
	l.asks(kTraitorQ, "Stilgar");
	CHECK(l.question("truthtrance.detail")->options == Cards{"Stilgar", "Chani"});
}

TEST_CASE("the Bene Gesserit may be asked about their prediction") {
	const std::string kFactionQ = "Did you predict a certain faction to win?";
	const std::string kTurnQ = "Did you predict a win on a certain turn?";
	for (int which : {0, 1, 2}) {
		CAPTURE(which);
		Trance t;
		Player bene(1, "Bene Gesserit");
		auto own = std::make_unique<BeneGesseritAbility>();
		BeneGesseritAbility* ability = own.get();
		bene.setFactionAbility(std::move(own));
		bene.setUnitsReserve(20);
		t.players[1] = &bene;
		ability->placeStartingForces(*t.ctx);   // predicts: the only other faction is the Fremen
		REQUIRE(ability->hasPrediction());
		REQUIRE(ability->getPredictedFaction() == "Fremen");
		t.log.lines.clear();
		const int turn = ability->getPredictedTurn();
		if (which == 0) t.asks(kFactionQ, "Fremen", "Bene Gesserit");
		else t.asks(kTurnQ, std::to_string(which == 1 ? turn : turn % 10 + 1), "Bene Gesserit");
		CHECK(t.question("truthtrance.question")->options.size() == 5);
		REQUIRE(t.log.lines.size() == 1);
		CHECK(t.log.count(which == 2 ? "? No" : "? Yes") == 1);
	}
}

TEST_CASE("Back returns to the previous question") {
	struct Backer : IInteractionAdapter {
		std::vector<std::string> topics;
		std::vector<std::string> replies{"Atreides", kDecisionBack, "Atreides", kCardQ, kDecisionBack, kSpiceQ, "3"};
		std::optional<DecisionResponse> requestDecision(const DecisionRequest& req) override {
			DecisionResponse r;
			r.correlation_id = req.correlation_id;
			r.payload_json = topics.size() < replies.size() ? replies[topics.size()] : "";
			topics.push_back(req.topic);
			return r;
		}
	} backer;
	Trance t;
	t.ctx->adapter = &backer;
	Truthtrance::offer(*t.ctx);
	CHECK(backer.topics == Cards{"truthtrance.player", "truthtrance.question", "truthtrance.player", "truthtrance.question",
		"truthtrance.detail", "truthtrance.question", "truthtrance.detail"});
	CHECK(t.log.count("do you have at least 3 spice? Yes") == 1);
}

TEST_CASE("when it is offered, and to whom") {
	Trance bidding;
	BiddingPhase().execute(*bidding.ctx);
	CHECK(bidding.question("truthtrance.player") != nullptr);
	Trance shipping;
	shipping.play();
	CHECK(shipping.question("truthtrance.player") != nullptr);
	// Before the plans of your own battle.
	Trance battle;
	battle.place(0, "Arrakeen", 3, 10);
	battle.place(1, "Arrakeen", 3, 10);
	BattlePhase().execute(*battle.ctx);
	REQUIRE(battle.adapter.asked.size() > 1);
	CHECK(battle.adapter.asked[0].topic == "truthtrance.player");
	// Not without the card, and never to an AI.
	Trance ai;
	ai.human = {false, false};
	Truthtrance::offer(*ai.ctx);
	CHECK(ai.adapter.asked.empty());
	CHECK(ai.you.getTreacheryCards() == Cards{"Truthtrance"});
}

} // TEST_SUITE
