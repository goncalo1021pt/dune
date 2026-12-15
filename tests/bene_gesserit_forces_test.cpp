// Bene Gesserit advisors and fighters: a territory holds only one kind of
// them, and arriving forces take the kind already there (designer ruling).

#include "doctest/doctest.h"
#include "ship_table.hpp"

namespace {

GameFeatureSettings advisorRules() {
	GameFeatureSettings r;
	r.beneGesseritAdvisors = true;
	return r;
}

int sectorOf(const Table& t, const std::string& name) { return t.map.getTerritory(name)->sectors[0]; }

// Ships 2 Bene Gesserit forces to Sietch Tabr.
void shipTwo(Table& t) {
	t.adapter.answers = {{"ship.to", "Sietch Tabr"}, {"ship.count", "2"}};
	t.play();
}

} // namespace

TEST_SUITE("BeneGesseritForces") {

TEST_CASE("a shipment takes the kind already there") {
	const std::string tabr = "Sietch Tabr";
	SUBCASE("own fighters alone: reinforced as fighters") {
		Table t("Bene Gesserit", advisorRules());
		t.place(0, tabr, 3, sectorOf(t, tabr));
		shipTwo(t);
		CHECK(t.map.getCombatUnitsInTerritory(tabr, 0) == 5);
		CHECK(t.map.getAdvisorUnitsInTerritory(tabr, 0) == 0);
	}
	SUBCASE("own fighters facing an enemy: still fighters") {
		Table t("Bene Gesserit", advisorRules());
		t.place(0, tabr, 3, sectorOf(t, tabr));
		t.place(1, tabr, 3, sectorOf(t, tabr));
		shipTwo(t);
		CHECK(t.map.getCombatUnitsInTerritory(tabr, 0) == 5);
		CHECK(t.map.getAdvisorUnitsInTerritory(tabr, 0) == 0);
	}
	SUBCASE("own advisors: more advisors") {
		Table t("Bene Gesserit", advisorRules());
		t.place(0, tabr, 3, sectorOf(t, tabr), true);
		t.place(1, tabr, 3, sectorOf(t, tabr));
		shipTwo(t);
		CHECK(t.map.getCombatUnitsInTerritory(tabr, 0) == 0);
		CHECK(t.map.getAdvisorUnitsInTerritory(tabr, 0) == 5);
	}
	SUBCASE("only others: advisors") {
		Table t("Bene Gesserit", advisorRules());
		t.place(1, tabr, 3, sectorOf(t, tabr));
		shipTwo(t);
		CHECK(t.map.getAdvisorUnitsInTerritory(tabr, 0) == 2);
	}
	SUBCASE("empty: fighters") {
		Table t("Bene Gesserit", advisorRules());
		shipTwo(t);
		CHECK(t.map.getCombatUnitsInTerritory(tabr, 0) == 2);
	}
}

TEST_CASE("a move takes the kind already there") {
	for (bool moversAreAdvisors : {false, true}) {
		for (bool hostsAreAdvisors : {false, true}) {
			CAPTURE(moversAreAdvisors);
			CAPTURE(hostsAreAdvisors);
			Table t("Bene Gesserit", advisorRules());
			const std::string to = "The Great Flat";
			const territory* from = t.map.getTerritory(to)->neighbourPtrs[0];
			const std::string fromName = from->name;
			t.place(0, fromName, 2, from->sectors[0], moversAreAdvisors);
			t.place(0, to, 3, sectorOf(t, to), hostsAreAdvisors);
			t.adapter.answers = {{"move.from", fromName}, {"move.to", to}, {"move.count", "2"}};
			t.play();
			CHECK(t.map.getAdvisorUnitsInTerritory(to, 0) == (hostsAreAdvisors ? 5 : 0));
			CHECK(t.map.getCombatUnitsInTerritory(to, 0) == (hostsAreAdvisors ? 0 : 5));
		}
	}
}

TEST_CASE("no free advisor beside their own fighters, and nobody is asked") {
	for (bool fighters : {false, true}) {
		CAPTURE(fighters);
		Table t("Bene Gesserit", advisorRules());
		const std::string tabr = "Sietch Tabr";
		t.place(0, tabr, 1, sectorOf(t, tabr), !fighters);
		t.place(1, tabr, 1, sectorOf(t, tabr));
		t.you.getFactionAbility()->onOtherFactionShipped(*t.ctx, 1, 1, tabr, true);
		int asked = 0;
		for (const auto& q : t.adapter.asked) asked += q.prompt.find("Spiritual Advisors") != std::string::npos;
		CHECK(asked == (fighters ? 0 : 1));
	}
}

TEST_CASE("flipping several stacks at once keeps every force") {
	GameMap map;
	map.initializeMap();
	const territory* erg = map.getTerritory("The Minor Erg");
	for (int s : erg->sectors) map.addUnitsToTerritory("The Minor Erg", 0, 2, 0, s);
	const int total = 2 * static_cast<int>(erg->sectors.size());
	CHECK(map.flipFightersToAdvisors("The Minor Erg", 0) == total);
	CHECK(map.getAdvisorUnitsInTerritory("The Minor Erg", 0) == total);
	CHECK(map.getCombatUnitsInTerritory("The Minor Erg", 0) == 0);
	CHECK(map.flipAdvisorsToFighters("The Minor Erg", 0) == total);
	CHECK(map.getCombatUnitsInTerritory("The Minor Erg", 0) == total);
}

TEST_CASE("the free advisor never follows the Fremen, who are already on Dune") {
	int advisors = 0, fremen = 0;
	for (unsigned int seed = 1; seed <= 10; ++seed) {
		Game g(6, seed, false, advancedFeatureSettings());
		bool pending = false;   // an advisor was sent; the shipment it follows is logged next
		auto id = g.getEventBus().subscribe([&](const GameEvent& ge) {
			const Event& e = ge.event;
			if (e.type != EventType::UNITS_SHIPPED) return;
			if (e.message.find("(Spiritual Advisors)") != std::string::npos) {
				++advisors;
				pending = true;
				return;
			}
			if (pending) CHECK(e.playerFaction != "Fremen");
			fremen += e.playerFaction == "Fremen";
			pending = false;
		});
		g.runGame();
		g.getEventBus().unsubscribe(id);
	}
	CHECK(advisors > 0);
	CHECK(fremen > 0);
}

TEST_CASE("Basic game: a free force to the Polar Sink when others ship from off-planet") {
	for (bool yes : {true, false}) {
		CAPTURE(yes);
		Table t("Bene Gesserit", GameFeatureSettings{});
		t.adapter.answers = {{"ship.free_force", yes ? "y" : "n"}};
		t.you.getFactionAbility()->onOtherFactionShipped(*t.ctx, 1, 1, "Arrakeen", true);
		CHECK(t.map.getCombatUnitsInTerritory("Polar Sink", 0) == (yes ? 1 : 0));
		CHECK(t.you.getUnitsReserve() == (yes ? 9 : 10));
		CHECK(t.map.getUnitsInTerritory("Arrakeen", 0) == 0);
	}
	Table t("Bene Gesserit", GameFeatureSettings{});
	t.you.getFactionAbility()->onOtherFactionShipped(*t.ctx, 1, 1, "The Great Flat", false);   // the Fremen
	CHECK(t.adapter.asked.empty());
}

TEST_CASE("advisors can't become the third army in a stronghold") {
	for (int others : {1, 2}) {
		CAPTURE(others);
		Table t("Bene Gesserit", advisorRules());
		const std::string city = "Arrakeen";
		t.place(0, city, 1, sectorOf(t, city), true);
		t.place(1, city, 2, sectorOf(t, city));
		if (others == 2) t.map.addUnitsToTerritory(city, 2, 3, 0, sectorOf(t, city));
		auto* bg = dynamic_cast<BeneGesseritAbility*>(t.you.getFactionAbility());
		bg->beginTurn(t.turn);
		CHECK(bg->flipAdvisorsToFighters(*t.ctx, city) == (others == 1 ? 1 : 0));
		CHECK(t.map.getAdvisorUnitsInTerritory(city, 0) == (others == 1 ? 0 : 1));
		// Nor is the question asked.
		t.adapter.asked.clear();
		if (others == 2) {
			t.play();
			for (const auto& q : t.adapter.asked) CHECK(q.prompt.find("Declare battle from advisors in Arrakeen") == std::string::npos);
		}
	}
}

}
