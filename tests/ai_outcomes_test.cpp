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

// The rules the AI was tuned on (#71): the Basic game plus the cities'
// spice income (Increased Spice Flow), which every game had before the
// rules settings (#122). The AI is weaker in the pure Basic game (41% Guild
// default wins) and the Advanced game (60%): see #128.
GameFeatureSettings tunedRules() {
	GameFeatureSettings s;
	s.increasedSpiceFlow = true;
	return s;
}

Outcome play(unsigned int seed) {
	Game g(6, seed, false, tunedRules());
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

TEST_CASE("AI-only games are won by taking strongholds") {
	const int seeds = 100;
	std::map<std::string, int> kinds;
	std::map<std::string, int> winners;
	std::map<int, int> endTurns;
	int turnSum = 0;
	for (unsigned int seed = 1; seed <= static_cast<unsigned int>(seeds); ++seed) {
		const Outcome o = play(seed);
		++kinds[o.kind];
		++winners[o.winners];
		turnSum += o.turn;
		++endTurns[o.turn];
	}
	std::string report;
	for (const auto& [k, n] : kinds) report += k + "=" + std::to_string(n) + " ";
	report += "| ";
	for (const auto& [w, n] : winners) report += w + "=" + std::to_string(n) + " ";
	report += "| avg end turn " + std::to_string(turnSum / seeds) + " | turns:";
	for (const auto& [t, n] : endTurns) report += " T" + std::to_string(t) + "=" + std::to_string(n);
	MESSAGE(report);
	// Measured when this test was written (#71): about 60 of 100 games won by
	// strongholds (alone or allied), about 30 Guild default wins. Before the
	// AI work it was about 10 and 85.
	CHECK(kinds["stronghold"] + kinds["alliance"] >= seeds / 2);
	CHECK(kinds["guild_default"] <= seeds * 2 / 5);
}

} // TEST_SUITE
