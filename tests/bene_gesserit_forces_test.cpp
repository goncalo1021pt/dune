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

}
