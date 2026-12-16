// When AI seats play their special cards (ai_cards.cpp), and that they only
// use what their seat could know.

#include "doctest/doctest.h"
#include "cards/spice_deck.hpp"
#include "cards/traitor_deck.hpp"
#include "cards/treachery_deck.hpp"
#include "factions/emperor_ability.hpp"
#include "factions/fremen_ability.hpp"
#include "factions/harkonnen_ability.hpp"
#include "factions/spacing_guild_ability.hpp"
#include "game.hpp"
#include "map.hpp"
#include "phases/ai_cards.hpp"
#include "phases/phase_context.hpp"
#include "player.hpp"
#include "reactions/reaction_engine.hpp"

#include <algorithm>
#include <memory>
#include <random>
#include <set>
#include <string>
#include <vector>

namespace {

using Cards = std::vector<std::string>;

// Four AI seats: 0 Emperor, 1 Harkonnen, 2 Fremen, 3 Spacing Guild. The storm
// is in sector 1.
struct Table {
	std::mt19937 rng{6};
	int turn = 4;
	gamePhase phase = gamePhase::STORM;
	Player e{0, "Emperor"}, h{1, "Harkonnen"}, f{2, "Fremen"}, g{3, "Spacing Guild"};
	std::vector<Player*> players{&e, &h, &f, &g};
	GameMap map;
	int stormSector = 1, lastStorm = 0, nextStorm = 0;
	bool hasNextStorm = false, bgCharity = false;
	std::vector<int> stormDeck, turnOrder{0, 1, 2, 3};
	SpiceDeck spice{rng};
	TreacheryDeck treachery{rng};
	TraitorDeck traitors{rng};
	GameFeatureSettings rules;
	ReactionEngine reactions;
	std::unique_ptr<PhaseContext> ctx;

	Table() {
		e.setFactionAbility(std::make_unique<EmperorAbility>());
		h.setFactionAbility(std::make_unique<HarkonnenAbility>());
		f.setFactionAbility(std::make_unique<FremenAbility>());
		g.setFactionAbility(std::make_unique<SpacingGuildAbility>());
		rules.advancedKarama = true;
		map.initializeMap();
		for (Player* p : players) p->setUnitsReserve(0);
		ctx = std::make_unique<PhaseContext>(turn, phase, players, 4, map, stormSector, lastStorm, nextStorm,
			hasNextStorm, stormDeck, spice, treachery, traitors, turnOrder, bgCharity, rng, false, nullptr, nullptr,
			&reactions, rules);
	}
	void place(int seat, const std::string& where, int n, int sector) {
		players[seat]->setUnitsReserve(players[seat]->getUnitsReserve() + n);
		players[seat]->deployUnits(n);
		map.addUnitsToTerritory(where, seat, n, 0, sector);
	}
	void anytime() { reactions.dispatchAnytimeSafe(*ctx, "test"); }
	bool holds(const Player& p, const std::string& card) const {
		const auto& c = p.getTreacheryCards();
		return std::find(c.begin(), c.end(), card) != c.end();
	}
};

} // namespace

TEST_SUITE("AiCards") {

TEST_CASE("Weather Control: sends the storm over enemies, not over itself") {
	Table t;
	t.e.addTreacheryCard("Weather Control");
	int who = -1;
	CHECK(t.reactions.dispatchBeforeStormMove(*t.ctx, 3, who) == 3);   // nothing to gain
	CHECK(who == -1);
	CHECK(t.holds(t.e, "Weather Control"));
	// Eight enemies in sector 8, out of a normal move's reach; its own in 9.
	t.place(1, "The Minor Erg", 8, 8);
	t.place(0, "Sihaya Ridge", 5, 9);
	CHECK(t.reactions.dispatchBeforeStormMove(*t.ctx, 3, who) == 7);
	CHECK(who == 0);
	CHECK_FALSE(t.holds(t.e, "Weather Control"));
}

TEST_CASE("Weather Control: only the Fremen use the move they foresee") {
	// Enemies in sector 3: a move of 2 or more hits them.
	for (bool deck : {false, true}) {
		CAPTURE(deck);
		Table t;
		t.rules.fremenStormDeck = deck;
		t.place(1, "Cielago North", 8, 3);
		// Told the storm will move 1, the Fremen act only if they could know.
		CHECK((AiCards::weatherMove(*t.ctx, 2, 1, false) >= 2) == deck);
		// Anyone else decides the same whatever the hidden move is.
		CHECK(AiCards::weatherMove(*t.ctx, 0, 1, false) == AiCards::weatherMove(*t.ctx, 0, 6, false));
	}
}

TEST_CASE("Tleilaxu Ghola: a leader when few are left, forces when the reserves are low") {
	SUBCASE("a strong leader") {
		Table t;
		t.e.addTreacheryCard("Tleilaxu Ghola");
		for (int power : {2, 6, 5}) t.e.addLeader(Leader("E" + std::to_string(power), power));
		t.e.killLeader(1);
		t.anytime();
		CHECK(t.e.getAliveLeaders().size() == 3);
		CHECK_FALSE(t.holds(t.e, "Tleilaxu Ghola"));
		CHECK(t.treachery.getDiscardPile() == Cards{"Tleilaxu Ghola"});
	}
	SUBCASE("five forces") {
		Table t;
		t.e.addTreacheryCard("Tleilaxu Ghola");
		t.e.setUnitsReserve(7);
		t.e.destroyUnits(7);
		t.anytime();
		CHECK(t.e.getUnitsReserve() == 5);
		CHECK_FALSE(t.holds(t.e, "Tleilaxu Ghola"));
	}
	SUBCASE("kept when it would be wasted") {
		Table t;
		t.e.addTreacheryCard("Tleilaxu Ghola");
		t.e.setUnitsReserve(15);
		t.e.destroyUnits(5);   // 10 still waiting
		t.anytime();
		CHECK(t.holds(t.e, "Tleilaxu Ghola"));
	}
}

TEST_CASE("the Emperor's Karama revives 3 forces, with the rule") {
	for (bool rule : {false, true}) {
		CAPTURE(rule);
		Table t;
		t.rules.advancedKarama = rule;
		t.e.addTreacheryCard("Karama");
		t.e.setUnitsReserve(4);
		t.e.destroyUnits(4);
		t.anytime();
		CHECK(t.e.getUnitsReserve() == (rule ? 3 : 0));
		CHECK(t.holds(t.e, "Karama") == !rule);
	}
}

TEST_CASE("the Fremen's Karama sends the worm to the most enemies") {
	Table t;
	t.f.addTreacheryCard("Karama");
	t.place(1, "The Minor Erg", 2, 8);
	t.anytime();
	CHECK(t.holds(t.f, "Karama"));   // too few to bother
	t.place(1, "The Great Flat", 6, 15);
	t.anytime();
	CHECK_FALSE(t.holds(t.f, "Karama"));
	CHECK(t.map.getUnitsInTerritory("The Great Flat", 1) == 0);
	CHECK(t.map.getUnitsInTerritory("The Minor Erg", 1) == 2);
}

TEST_CASE("the Harkonnen's Karama swaps worthless cards with the fullest hand, never an ally's") {
	Table t;
	for (const char* c : {"Karama", "Kulon", "Baliset", "Lasgun"}) t.h.addTreacheryCard(c);
	for (const char* c : {"Shield", "Snooper", "Stunner"}) t.e.addTreacheryCard(c);
	for (const char* c : {"Chaumas", "Crysknife"}) t.g.addTreacheryCard(c);
	t.map.setAlliance(0, 1);
	t.anytime();
	CHECK(t.e.getTreacheryCards() == Cards{"Shield", "Snooper", "Stunner"});
	CHECK(t.holds(t.h, "Lasgun"));
	CHECK_FALSE(t.holds(t.h, "Karama"));
	CHECK(t.h.getTreacheryCards().size() == 3);
	CHECK(t.g.getTreacheryCards().size() == 2);
}

TEST_CASE("the Guild's Karama stops a shipment of a player about to win") {
	Table t;
	t.g.addTreacheryCard("Karama");
	t.place(1, "Carthag", 3, 11);
	CHECK_FALSE(t.reactions.dispatchBeforeShipment(*t.ctx, 1));
	t.place(1, "Arrakeen", 3, 10);
	CHECK_FALSE(t.reactions.dispatchBeforeShipment(*t.ctx, 0));   // not the one winning
	CHECK(t.reactions.dispatchBeforeShipment(*t.ctx, 1));
	CHECK_FALSE(t.holds(t.g, "Karama"));
}

TEST_CASE("a Karama blocks the Voice and prescience against its own battle only") {
	Table t;
	CHECK(AiCards::blocks(*t.ctx, 0, 1, "Voice", 0, 1));
	CHECK(AiCards::blocks(*t.ctx, 0, 1, "Prescience", 1, 0));
	CHECK_FALSE(AiCards::blocks(*t.ctx, 2, 1, "Voice", 0, 1));      // not fighting
	CHECK_FALSE(AiCards::blocks(*t.ctx, 0, 3, "Voice", 0, 1));      // not the opponent's power
	CHECK_FALSE(AiCards::blocks(*t.ctx, 0, 1, "Worm Riding", 0, 1));
	t.map.setAlliance(1, 3);
	CHECK(AiCards::blocks(*t.ctx, 0, 3, "Voice", 0, 1));            // the opponent's ally's is
}

TEST_CASE("whole games: AI seats play them all, and Truthtrance never") {
	std::set<std::string> played;
	for (unsigned int seed = 1; seed <= 60; ++seed) {
		Game game(6, seed, false, advancedFeatureSettings());
		auto id = game.getEventBus().subscribe([&](const GameEvent& ge) {
			const Event& ev = ge.event;
			if (ev.type == EventType::TREACHERY_CARD_PLAYED && ev.details.count("card")) played.insert(ev.details.at("card"));
		});
		game.runGame();
		game.getEventBus().unsubscribe(id);
	}
	for (const char* c : {"Karama", "Tleilaxu Ghola", "Weather Control", "Hajr"}) {
		CAPTURE(c);
		CHECK(played.count(c) == 1);
	}
	CHECK(played.count("Truthtrance") == 0);
}

} // TEST_SUITE
