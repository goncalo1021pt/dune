// Rules settings (#122): every rule is a switch, presets, JSON in and out,
// and the rules change the game.

#include "doctest/doctest.h"
#include "events/event_recorder.hpp"
#include "game.hpp"
#include "rules.hpp"
#include "settings.hpp"

#include <nlohmann/json.hpp>

#include <sstream>
#include <stdexcept>
#include <string>

using json = nlohmann::json;

namespace {

std::string eventsOf(const GameFeatureSettings& rules, unsigned int seed) {
	Game g(6, seed, false, rules);
	EventRecorder rec;
	rec.attach(g.getEventBus());
	g.runGame();
	std::string out = rec.dumpJsonLines();
	rec.detach();
	return out;
}

} // namespace

TEST_SUITE("Rules") {

TEST_CASE("presets: Basic is the default, Advanced turns on every implemented rule") {
	CHECK(Rules::presetName(defaultFeatureSettings()) == "basic");
	CHECK(Rules::presetName(advancedFeatureSettings()) == "advanced");
	const json catalog = json::parse(Rules::catalogJson());
	const json advanced = catalog["presets"]["advanced"];
	for (const json& r : catalog["rules"]) {
		CAPTURE(r["key"]);
		CHECK_FALSE(r["name"].get<std::string>().empty());
		CHECK_FALSE(r["description"].get<std::string>().empty());
		if (r["type"] == "bool") {
			CHECK(catalog["presets"]["basic"][r["key"].get<std::string>()] == false);
			// Advanced = the rulebook's advanced game; table and house rules stay off.
			const bool rulebookAdvanced = r["group"] == "advanced" || r["group"] == "factions";
			CHECK(advanced[r["key"].get<std::string>()] == (r["implemented"] && rulebookAdvanced));
		}
	}
	GameFeatureSettings custom = advancedFeatureSettings();
	custom.advancedDoubleSpiceBlow = false;
	CHECK(Rules::presetName(custom) == "custom");
}

TEST_CASE("JSON round trip, and bad input is refused") {
	GameFeatureSettings s;
	s.fremenStormDeck = true;
	s.allianceStrongholds = 3;
	const GameFeatureSettings back = Rules::fromJson(Rules::toJson(s));
	CHECK(back.fremenStormDeck);
	CHECK(back.allianceStrongholds == 3);
	CHECK(Rules::toJson(back) == Rules::toJson(s));
	CHECK(Rules::fromJson("{}").allianceStrongholds == 4);
	CHECK_THROWS_AS(Rules::fromJson("{\"nope\": true}"), std::invalid_argument);
	CHECK_THROWS_AS(Rules::fromJson("{\"fremen_storm_deck\": 1}"), std::invalid_argument);
	CHECK_THROWS_AS(Rules::fromJson("{\"alliance_strongholds\": 5}"), std::invalid_argument);
	CHECK_THROWS_AS(Rules::fromJson("[]"), std::invalid_argument);
	// A rule that isn't implemented yet can't be switched on.
	for (const json& r : json::parse(Rules::catalogJson())["rules"]) {
		if (r["implemented"] || r["type"] != "bool") continue;
		const GameFeatureSettings on = Rules::fromJson("{\"" + r["key"].get<std::string>() + "\": true}");
		CHECK(Rules::toJson(on) == Rules::toJson(GameFeatureSettings()));
	}
}

TEST_CASE("Increased Spice Flow: the cities pay only with the rule on") {
	GameFeatureSettings on;
	on.increasedSpiceFlow = true;
	int withRule = 0, without = 0;
	for (unsigned int seed = 1; seed <= 5; ++seed) {
		auto count = [](const std::string& events) {
			int n = 0;
			for (size_t p = 0; (p = events.find("in taxes from", p)) != std::string::npos; ++p) ++n;
			return n;
		};
		withRule += count(eventsOf(on, seed));
		without += count(eventsOf(defaultFeatureSettings(), seed));
	}
	CHECK(withRule > 0);
	CHECK(without == 0);
}

TEST_CASE("Sardaukar and Fedaykin exist only with their rules") {
	GameFeatureSettings s;
	s.emperorSardaukar = true;
	Game a(6, 3, false, s);
	a.runGame();
	const Player* emperor = a.getPlayer(3);
	const Player* fremen = a.getPlayer(2);
	CHECK(emperor->getEliteUnitsReserve() + emperor->getEliteUnitsDeployed() +
		emperor->getEliteUnitsDestroyed() == 5);
	CHECK(fremen->getEliteUnitsReserve() + fremen->getEliteUnitsDeployed() + fremen->getEliteUnitsDestroyed() == 0);
}

}
