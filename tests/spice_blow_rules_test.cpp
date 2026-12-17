// Spice Blow (2019 rulebook): each blow turns over cards until a territory
// card. A pile's first Shai-Hulud strikes the pile's last territory; later
// ones in the same blow do nothing, or go where the Fremen choose with their
// advanced advantage. On the first turn worms are set aside and shuffled
// back. The Atreides see the top card (two with the house rule), told as
// what it will do.

#include "doctest/doctest.h"
#include "cards/spice_deck.hpp"
#include "cards/traitor_deck.hpp"
#include "cards/treachery_deck.hpp"
#include "game.hpp"
#include "factions/atreides_ability.hpp"
#include "factions/fremen_ability.hpp"
#include "logger/event_logger.hpp"
#include "map.hpp"
#include "phases/phase_context.hpp"
#include "phases/spice_blow_phase.hpp"
#include "player.hpp"
#include "settings.hpp"

#include <algorithm>
#include <memory>
#include <random>
#include <string>
#include <vector>

namespace {

struct Capture : EventLogger {
	std::vector<std::string> lines;
	void logEvent(const Event& e) override { lines.push_back(e.message); }
	void logError(const std::string&) override {}
	void logDebug(const std::string&) override {}
	bool has(const std::string& text) const {
		for (const auto& l : lines) if (l.find(text) != std::string::npos) return true;
		return false;
	}
	int count(const std::string& text) const {
		int n = 0;
		for (const auto& l : lines) if (l.find(text) != std::string::npos) ++n;
		return n;
	}
};

spiceCard worm() { return {spiceCardType::WORM, "", 0}; }
spiceCard land(const std::string& t, int n) { return {spiceCardType::LOCATION, t, n}; }

// Atreides (seat 0) and Fremen (seat 1), both AI, on a fresh map.
struct Table {
	std::mt19937 rng{7};
	int turn = 2, stormSector = 1, lastStorm = 0, nextStorm = 0;
	gamePhase phase = gamePhase::SPICE_BLOW;
	bool hasNext = false, bgCharity = false;
	std::vector<int> stormDeck, turnOrder{0, 1};
	Player atreides{0, "Atreides"}, fremen{1, "Fremen"};
	std::vector<Player*> players{&atreides, &fremen};
	GameMap map;
	SpiceDeck spice{rng};
	TreacheryDeck treachery{rng};
	TraitorDeck traitors{rng};
	Capture log;
	GameFeatureSettings rules;
	std::vector<bool> human{false, false};
	std::unique_ptr<PhaseContext> ctx;

	explicit Table(GameFeatureSettings r, int turnNumber = 2) : turn(turnNumber), rules(r) {
		atreides.setFactionAbility(std::make_unique<AtreidesAbility>());
		fremen.setFactionAbility(std::make_unique<FremenAbility>());
		map.initializeMap();
		spice.initialize(map);
		spice.setUseExtendedSpiceBlow(rules.advancedDoubleSpiceBlow);
		ctx = std::make_unique<PhaseContext>(turn, phase, players, 2, map, stormSector, lastStorm, nextStorm,
			hasNext, stormDeck, spice, treachery, traitors, turnOrder, bgCharity, rng, false, &log, nullptr,
			nullptr, rules);
		ctx->humanSeats = &human;
	}
	void blow() { SpiceBlowPhase().execute(*ctx); }
};

GameFeatureSettings basic() { return GameFeatureSettings(); }
GameFeatureSettings doubleBlow(bool fremenWorms = false) {
	GameFeatureSettings r;
	r.advancedDoubleSpiceBlow = true;
	r.fremenExtraWorms = fremenWorms;
	return r;
}

} // namespace

TEST_SUITE("SpiceBlowRules") {

TEST_CASE("a worm strikes the pile's last territory, and the blow goes on to a territory card") {
	Table t(basic());
	t.spice.getDiscardPileAMutable().push_back(land("Red Chasm", 8));
	t.map.addSpiceToTerritory("Red Chasm", 8, 8);
	t.map.addUnitsToTerritory("Red Chasm", 0, 3, 0, 8);
	t.spice.stack({worm(), land("Broken Land", 8)});
	t.blow();
	CHECK(t.log.has("Shai-Hulud strikes Red Chasm"));
	CHECK(t.map.getSpiceInTerritory("Red Chasm") == 0);
	CHECK(t.map.getSpiceInTerritory("Broken Land") == 8);
	CHECK(t.spice.getDiscardPileA().back().territoryName == "Broken Land");
}

TEST_CASE("spice lands in the sector of its icon, and not at all in the storm") {
	Table t(basic());
	t.stormSector = 3;   // over Cielago North's icon; the territory spans 1 to 3
	t.spice.stack({land("Cielago North", 8)});
	t.blow();
	CHECK(t.map.getSpiceInTerritory("Cielago North") == 0);
	CHECK(t.log.has("the storm is over it, so no spice"));
	CHECK(t.spice.getDiscardPileA().back().territoryName == "Cielago North");   // still turned over
	t.stormSector = 1;   // over the territory, but not the icon
	t.spice.stack({land("Cielago North", 8)});
	t.blow();
	CHECK(t.map.getSpiceInSector("Cielago North", 3) == 8);
}

TEST_CASE("every Spice card's territory has its icon in one of its sectors") {
	GameMap map;
	map.initializeMap();
	int icons = 0;
	for (const auto& terr : map.getTerritories()) {
		if (terr.spicePresent.empty()) continue;
		CAPTURE(terr.name);
		CHECK(std::find(terr.sectors.begin(), terr.sectors.end(), terr.spiceSector) != terr.sectors.end());
		++icons;
	}
	CHECK(icons == 15);
}

TEST_CASE("a second worm in a row does nothing in the basic game, and the blow still places spice") {
	Table t(basic());
	t.spice.getDiscardPileAMutable().push_back(land("Red Chasm", 8));
	t.spice.stack({worm(), worm(), land("Broken Land", 8)});
	t.blow();
	CHECK(t.log.count("Shai-Hulud strikes") == 1);
	CHECK(t.log.has("Shai-Hulud appears again, with no effect"));
	CHECK(t.map.getSpiceInTerritory("Broken Land") == 8);
}

TEST_CASE("Fremen advanced: a second worm goes where the Fremen send it") {
	Table t(doubleBlow(true));
	t.spice.getDiscardPileAMutable().push_back(land("Red Chasm", 8));
	t.spice.getDiscardPileBMutable().push_back(land("Cielago South", 12));
	// The AI sends it at the most enemy forces.
	t.map.addUnitsToTerritory("The Great Flat", 0, 4, 0, 14);
	t.spice.stack({worm(), worm(), land("Broken Land", 8), land("South Mesa", 10)});
	t.blow();
	CHECK(t.log.has("Shai-Hulud strikes Red Chasm"));
	CHECK(t.log.has("Shai-Hulud appears again: Fremen send it to The Great Flat"));
	CHECK(t.atreides.getUnitsDestroyed() == 4);
	// Both worms and Broken Land went on pile A; South Mesa is pile B's.
	CHECK(t.spice.getDiscardPileA().size() == 4);
	CHECK(t.spice.getDiscardPileB().back().territoryName == "South Mesa");
	CHECK(t.map.getSpiceInTerritory("South Mesa") == 10);
}

TEST_CASE("double blow: each pile's first worm strikes that pile's own last territory") {
	Table t(doubleBlow());
	t.spice.getDiscardPileAMutable().push_back(land("Red Chasm", 8));
	t.spice.getDiscardPileBMutable().push_back(land("Cielago South", 12));
	t.spice.stack({land("Broken Land", 8), worm(), land("South Mesa", 10)});
	t.blow();
	CHECK(t.log.has("Shai-Hulud strikes Cielago South"));
	CHECK_FALSE(t.log.has("Shai-Hulud strikes Red Chasm"));
	CHECK(t.map.getSpiceInTerritory("Broken Land") == 8);
	CHECK(t.map.getSpiceInTerritory("South Mesa") == 10);
}

TEST_CASE("first turn: worms are set aside and shuffled back, and every blow places spice") {
	Table t(doubleBlow(), 1);
	t.spice.stack({worm(), land("Broken Land", 8), worm(), worm(), land("South Mesa", 10)});
	const int before = t.spice.getTotalCards();
	t.blow();
	CHECK(t.log.count("set aside") == 3);
	CHECK_FALSE(t.log.has("strikes"));
	CHECK(t.map.getSpiceInTerritory("Broken Land") == 8);
	CHECK(t.map.getSpiceInTerritory("South Mesa") == 10);
	CHECK(t.spice.getDiscardPileA().size() == 1);
	CHECK(t.spice.getDiscardPileB().size() == 1);
	CHECK(t.spice.getTotalCards() == before);   // the worms are back in the deck
}

TEST_CASE("Atreides foresee the top card, told as what it will do") {
	Table t(doubleBlow());
	t.spice.getDiscardPileAMutable().push_back(land("Red Chasm", 8));
	t.spice.getDiscardPileBMutable().push_back(land("Cielago South", 12));
	t.spice.stack({worm(), land("Broken Land", 8), worm()});
	CHECK(SpiceBlowPhase::foresee(t.spice, 1, false) ==
		std::vector<std::string>{"spice blow A: Shai-Hulud, striking Red Chasm"});
	// Two cards (house rule): after a worm the next card is still pile A's.
	CHECK(SpiceBlowPhase::foresee(t.spice, 2, false) == std::vector<std::string>{
		"spice blow A: Shai-Hulud, striking Red Chasm", "spice blow A: 8 spice in Broken Land"});
	CHECK(SpiceBlowPhase::foresee(t.spice, 3, false)[2] == "spice blow B: Shai-Hulud, striking Cielago South");
	// Single blow: the second card belongs to the turn after.
	Table s(basic());
	s.spice.stack({land("Broken Land", 8), worm()});
	CHECK(SpiceBlowPhase::foresee(s.spice, 2, true) == std::vector<std::string>{
		"the next spice blow: 8 spice in Broken Land", "the spice blow after that: Shai-Hulud, striking Broken Land"});
}

}
