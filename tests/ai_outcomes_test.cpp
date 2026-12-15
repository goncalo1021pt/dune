// AI strength (#71): AI-only games should be contests. Across many seeds,
// factions take strongholds and win by them; the Spacing Guild's default win
// at the turn limit must not be the norm.

#include "doctest/doctest.h"
#include "events/event_recorder.hpp"
#include "game.hpp"

#include <nlohmann/json.hpp>

#include <map>
#include <sstream>
#include <string>

using json = nlohmann::json;

namespace {

struct Outcome {
	std::string kind;     // "stronghold", "alliance", "prediction", "guild_default", "fremen_special", "none"
	std::string winners;
	int turn = 0;
};

Outcome play(unsigned int seed, const GameFeatureSettings& rules) {
	Game g(6, seed, false, rules);
	EventRecorder rec;
	rec.attach(g.getEventBus());
	g.runGame();
	std::istringstream in(rec.dumpJsonLines());
	rec.detach();
	Outcome o{"none", "", 0};
	for (std::string line; std::getline(in, line);) {
		if (line.find("\"GAME_ENDED\"") == std::string::npos) continue;
		const json e = json::parse(line);
		const std::string msg = e.value("message", "");
		o.turn = e.value("turn", 0);
		o.winners = e.contains("details") ? e["details"].value("winners", "") : "";
		if (msg.find("SPECIAL VICTORY") != std::string::npos) {
			o.kind = e.value("player_faction", "") == "Fremen" ? "fremen_special" : "guild_default";
		}
		else if (msg.find("prediction") != std::string::npos || msg.find("Prediction") != std::string::npos) o.kind = "prediction";
		else if (msg.find("win together") != std::string::npos) o.kind = "alliance";
		else o.kind = "stronghold";
	}
	return o;
}

} // namespace

TEST_SUITE("AiOutcomes") {

TEST_CASE("AI-only games are won by taking strongholds, in both presets") {
	for (bool advanced : {false, true}) {
		CAPTURE(advanced);
		const GameFeatureSettings rules = advanced ? advancedFeatureSettings() : defaultFeatureSettings();
		const int seeds = 100;
		std::map<std::string, int> kinds;
		std::map<std::string, int> winners;
		std::map<int, int> endTurns;
		for (unsigned int seed = 1; seed <= static_cast<unsigned int>(seeds); ++seed) {
			const Outcome o = play(seed, rules);
			++kinds[o.kind];
			++winners[o.winners];
			++endTurns[o.turn];
		}
		std::string report = advanced ? "Advanced: " : "Basic: ";
		for (const auto& [k, n] : kinds) report += k + "=" + std::to_string(n) + " ";
		report += "| ";
		for (const auto& [w, n] : winners) report += w + "=" + std::to_string(n) + " ";
		report += "| turns:";
		for (const auto& [t, n] : endTurns) report += " T" + std::to_string(t) + "=" + std::to_string(n);
		MESSAGE(report);
		// Measured over thousands of games (#128): about 90% won by strongholds,
		// alone or allied, 7% Guild default wins, 4% (Basic) to 8% (Advanced)
		// over on turn 1.
		CHECK(kinds["stronghold"] + kinds["alliance"] >= seeds * 3 / 4);
		CHECK(kinds["guild_default"] <= seeds / 5);
		CHECK(endTurns[1] <= seeds * 3 / 20);
	}
}

} // TEST_SUITE
