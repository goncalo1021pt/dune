// The faction sheets (#98) live in godot/data/factions.json. Their numbers and
// rules must match the engine's, so a change to a faction shows up here.

#include "doctest/doctest.h"
#include "ffi/snapshot_builder.hpp"
#include "game.hpp"
#include "player.hpp"
#include "rules.hpp"

#include <nlohmann/json.hpp>

#include <fstream>
#include <map>
#include <set>
#include <string>

using json = nlohmann::json;

TEST_SUITE("FactionSheets") {

TEST_CASE("the numbers on the faction sheets are the engine's") {
	std::ifstream file("godot/data/factions.json");
	REQUIRE(file.good());
	const json sheets = json::parse(file);
	Game game(6, 1, /*interactive=*/false);
	game.initializeGame();
	REQUIRE(sheets.size() == 6);
	for (int i = 0; i < 6; ++i) {
		const Player* p = game.getPlayer(i);
		const std::string name = p->getFactionName();
		CAPTURE(name);
		REQUIRE(sheets.contains(name));
		const json& s = sheets[name];
		const FactionAbility* a = p->getFactionAbility();
		CHECK(s["spice"] == p->getSpice());
		CHECK(s["free_revivals"] == a->getFreeRevivalsPerTurn());
		CHECK(s["hand_limit"] == a->getMaxTreacheryCards());
		CHECK(s["cards"] == a->getStartingTreacheryCardCount());
		// "... 10 in reserve" / "20 forces in reserve": the Basic game's start.
		const std::string reserve = std::to_string(p->getUnitsReserve());
		const std::string start = s["start"];
		CHECK(p->getUnitsReserve() + p->getUnitsDeployed() == 20);
		CHECK((start.find(reserve + " in reserve") != std::string::npos ||
			start.find(reserve + " forces in reserve") != std::string::npos));
	}
}

TEST_CASE("every faction rule is on a sheet, and sheets name only real rules") {
	std::ifstream file("godot/data/factions.json");
	REQUIRE(file.good());
	const json sheets = json::parse(file);
	std::set<std::string> known, factionRules;
	const json catalog = json::parse(Rules::catalogJson());
	for (const json& r : catalog["rules"]) {
		known.insert(r["key"]);
		if (r["group"] == "factions") factionRules.insert(r["key"]);
	}
	std::set<std::string> used;
	for (const auto& [name, s] : sheets.items()) {
		CAPTURE(name);
		for (const json& a : s["abilities"]) {
			for (const char* key : {"rule", "unless"}) {
				if (!a.contains(key)) continue;
				CAPTURE(a[key]);
				CHECK(known.count(a[key]) == 1);
			}
			if (a.contains("rule")) used.insert(a["rule"].get<std::string>());
			else CHECK(a.contains("text"));
		}
	}
	for (const std::string& key : factionRules) {
		CAPTURE(key);
		CHECK(used.count(key) == 1);
	}
}

}
