// The Treachery Deck: a card is in the deck, in a hand or discarded, never in
// two places. An empty deck is restocked from the discards only, and auction
// cards nobody bought go back on top.

#include "doctest/doctest.h"
#include "cards/treachery_deck.hpp"
#include "game.hpp"
#include "player.hpp"

#include <map>
#include <random>
#include <set>
#include <string>
#include <vector>

TEST_SUITE("TreacheryDeck") {

TEST_CASE("an empty deck is restocked from the discards, not from hands") {
	std::mt19937 rng(1);
	TreacheryDeck deck(rng);
	deck.initialize();
	std::vector<std::string> drawn;
	while (deck.remainingCards() > 0) drawn.push_back(deck.drawCard().name);
	REQUIRE(drawn.size() == 33);
	CHECK_FALSE(deck.canDraw());   // everything is in someone's hand
	deck.discard("Kulon");
	deck.discard("Lasgun");
	CHECK(deck.canDraw());
	const treacheryCard a = deck.drawCard(), b = deck.drawCard();
	CHECK(std::multiset<std::string>{a.name, b.name} == std::multiset<std::string>{"Kulon", "Lasgun"});
	CHECK((a.name == "Kulon" ? a : b).type == treacheryCardType::WORTHLESS);
	CHECK(deck.discardSize() == 0);
	CHECK_FALSE(deck.canDraw());
}

TEST_CASE("unsold cards go back on top, in order") {
	std::mt19937 rng(2);
	TreacheryDeck deck(rng);
	deck.initialize();
	deck.drawCard();
	const std::vector<treacheryCard> cards{deck.drawCard(), deck.drawCard(), deck.drawCard()};
	deck.returnToTop({cards.begin() + 1, cards.end()});
	CHECK(deck.remainingCards() == 31);
	CHECK(deck.drawCard().id == cards[1].id);
	CHECK(deck.drawCard().id == cards[2].id);
	CHECK(deck.remainingCards() == 29);
}

TEST_CASE("no card is lost or doubled in whole games") {
	int reshuffles = 0;
	for (unsigned int seed = 1; seed <= 40; ++seed) {
		CAPTURE(seed);
		Game g(6, seed, false, (seed % 2) ? advancedFeatureSettings() : defaultFeatureSettings());
		int bad = 0, discards = 0;
		auto id = g.getEventBus().subscribe([&](const GameEvent& ge) {
			const TreacheryDeck& deck = g.getTreacheryDeck();
			if (deck.discardSize() < discards) ++reshuffles;
			discards = deck.discardSize();
			// Between auctions and battles, when no card is on the table.
			if (ge.event.type != EventType::TURN_STARTED && ge.event.type != EventType::BIDDING_ENDED) return;
			if (ge.event.type == EventType::BIDDING_ENDED && ge.event.message.find("All cards") == std::string::npos) return;
			int total = deck.remainingCards() + deck.discardSize();
			for (int i = 0; i < 6; ++i) total += static_cast<int>(g.getPlayer(i)->getTreacheryCards().size());
			if (g.getMap().shieldWallDestroyed()) ++total;   // Family Atomics leaves the game
			if (total != deck.getTotalCards()) ++bad;
		});
		g.runGame();
		g.getEventBus().unsubscribe(id);
		CHECK(bad == 0);
	}
	CHECK(reshuffles > 0);
}

} // TEST_SUITE
