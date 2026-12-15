// The card text's other uses of a Karama (the block is in reaction_test.cpp):
// take an auctioned card without paying, bidding more than you have if you
// like, and ship at the Guild's price, paid to the bank.

#include "doctest/doctest.h"
#include "factions/emperor_ability.hpp"
#include "factions/spacing_guild_ability.hpp"
#include "phases/bidding_phase.hpp"
#include "ship_table.hpp"

namespace {

// Seat 0 Bene Gesserit (human), seat 1 an AI Emperor who is paid for cards.
struct Auction : Table {
	explicit Auction(int spice, GameFeatureSettings r = {}) : Table("Bene Gesserit", r) {
		atreides.setFactionAbility(std::make_unique<EmperorAbility>());
		phase = gamePhase::BIDDING;
		treachery.initialize();
		you.setSpice(spice);
		atreides.setSpice(0);   // always passes
		// Room for one card only, so there is one card to win.
		for (int i = 0; i < 2; ++i) you.addTreacheryCard("Shield");
		for (int i = 0; i < 4; ++i) atreides.addTreacheryCard("Snooper");
	}
	const DecisionRequest* question(const std::string& topic) const {
		for (const auto& q : adapter.asked) if (q.topic == topic) return &q;
		return nullptr;
	}
	void bid(const std::string& amount) {
		adapter.answers["bidding.bid"] = amount;
		BiddingPhase().execute(*ctx);
	}
};

int held(const Player& p, const std::string& card) {
	return static_cast<int>(std::count(p.getTreacheryCards().begin(), p.getTreacheryCards().end(), card));
}

} // namespace

TEST_SUITE("KaramaUses") {

TEST_CASE("bidding past your means takes the card with the Karama") {
	Auction t(3);
	t.you.addTreacheryCard("Karama");
	t.bid("9");
	REQUIRE(t.question("bidding.bid"));
	CHECK(t.question("bidding.bid")->int_max == 10);
	CHECK(t.question("bidding.bid")->context.at("karama") == "1");
	CHECK(t.question("bidding.karama") == nullptr);   // no choice: they can't pay
	CHECK(t.you.getSpice() == 3);
	CHECK(t.atreides.getSpice() == 0);                // nobody is paid
	CHECK(t.you.getTreacheryCards().size() == 3);     // a new card for the Karama
	CHECK(t.log.count("plays Karama: takes the card without paying") == 1);
	CHECK(t.log.count("wins card 1 without paying") == 1);
}

TEST_CASE("within your means, you choose") {
	for (bool play : {true, false}) {
		CAPTURE(play);
		Auction t(20);
		t.you.addTreacheryCard("Karama");
		t.adapter.answers["bidding.karama"] = play ? "y" : "n";
		t.bid("5");
		REQUIRE(t.question("bidding.karama"));
		CHECK(t.question("bidding.karama")->context.at("price") == "5");
		CHECK(t.you.getSpice() == (play ? 20 : 15));
		CHECK(t.atreides.getSpice() == (play ? 0 : 5));
		CHECK(t.you.getTreacheryCards().size() == (play ? 3 : 4));
	}
}

TEST_CASE("without a Karama, bids stop at what you have") {
	Auction t(3);
	t.bid("3");
	REQUIRE(t.question("bidding.bid"));
	CHECK(t.question("bidding.bid")->int_max == 3);
	CHECK(t.question("bidding.bid")->context.count("karama") == 0);
	CHECK(t.question("bidding.karama") == nullptr);
	CHECK(t.you.getSpice() == 0);
}

TEST_CASE("a worthless card works only with the Bene Gesserit rule") {
	for (bool rule : {false, true}) {
		CAPTURE(rule);
		GameFeatureSettings r;
		r.beneGesseritWorthlessKarama = rule;
		Auction t(3, r);
		t.you.addTreacheryCard("Kulon");
		t.bid("3");
		CHECK(t.question("bidding.bid")->int_max == (rule ? 10 : 3));
	}
}

TEST_CASE("shipping at the Guild's price, paid to the bank") {
	for (bool play : {true, false}) {
		CAPTURE(play);
		Table t("Bene Gesserit", GameFeatureSettings{});
		t.atreides.setFactionAbility(std::make_unique<SpacingGuildAbility>());
		t.atreides.setSpice(0);
		t.you.addTreacheryCard("Karama");
		t.adapter.answers = {{"ship.to", "Sietch Tabr"}, {"ship.karama", play ? "y" : "n"}, {"ship.count", "6"}};
		t.play();
		CHECK(t.map.getCombatUnitsInTerritory("Sietch Tabr", 0) == 6);
		CHECK(t.you.getSpice() == (play ? 17 : 14));
		CHECK(t.atreides.getSpice() == (play ? 0 : 6));
		CHECK(held(t.you, "Karama") == (play ? 0 : 1));
	}
}

TEST_CASE("the Karama stays in hand when the shipment is called off") {
	Table t("Bene Gesserit", GameFeatureSettings{});
	t.you.addTreacheryCard("Karama");
	t.adapter.answers = {{"ship.to", "Sietch Tabr"}, {"ship.karama", "y"}, {"ship.count", "0"}};
	t.play();
	CHECK(t.map.getUnitsInTerritory("Sietch Tabr", 0) == 0);
	CHECK(held(t.you, "Karama") == 1);
	CHECK(t.you.getSpice() == 20);
}

TEST_CASE("the Fremen, who ship for free, aren't asked") {
	Table t("Fremen", GameFeatureSettings{});
	t.you.addTreacheryCard("Karama");
	t.adapter.answers = {{"ship.to", "The Great Flat"}, {"ship.count", "2"}};
	t.play();
	for (const auto& q : t.adapter.asked) CHECK(q.topic != "ship.karama");
}

} // TEST_SUITE
