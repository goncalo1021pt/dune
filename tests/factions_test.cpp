// Factions in play (#121): any 2-6 of the six factions, in any seats.
// Faction powers follow the faction, not the seat number.

#include "doctest/doctest.h"
#include "events/event_recorder.hpp"
#include "factions/faction_ability.hpp"
#include "game.hpp"
#include "passive_players.hpp"
#include "player.hpp"
#include "settings.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <random>
#include <stdexcept>
#include <string>
#include <vector>

using json = nlohmann::json;

namespace {

std::string play(const std::vector<std::string>& factions, unsigned int seed, const GameFeatureSettings& rules) {
	Game g(static_cast<int>(factions.size()), seed, false, rules, factions);
	EventRecorder rec;
	rec.attach(g.getEventBus());
	g.runGame();
	std::string out = rec.dumpJsonLines();
	rec.detach();
	for (size_t i = 0; i < factions.size(); ++i) {
		const Player* p = g.getPlayer(static_cast<int>(i));
		CHECK(p->getFactionName() == factions[i]);
		REQUIRE(p->getFactionAbility() != nullptr);
		CHECK(p->getFactionAbility()->getFactionName() == factions[i]);
	}
	CHECK(g.isGameEnded());
	return out;
}

} // namespace

TEST_SUITE("Factions") {

TEST_CASE("every set of 2-6 factions, in shuffled seats, plays to the end") {
	std::mt19937 shuffle(5);
	int games = 0;
	int noSpecialEndings = 0;   // turn-limit games won by holding the most strongholds
	for (int mask = 1; mask < 64; ++mask) {
		std::vector<std::string> factions;
		for (int f = 0; f < 6; ++f) {
			if (mask & (1 << f)) factions.push_back(GameConstants::FACTION_NAMES[static_cast<size_t>(f)]);
		}
		if (factions.size() < 2) continue;
		std::shuffle(factions.begin(), factions.end(), shuffle);
		CAPTURE(factions.front());
		CAPTURE(factions.size());
		const GameFeatureSettings rules = (mask % 2) ? advancedFeatureSettings() : defaultFeatureSettings();
		const std::string events = play(factions, static_cast<unsigned int>(mask), rules);
		// Every game ends with a winner from the factions in play, even
		// without the Guild or the Fremen (rulebook Q&A).
		const size_t end = events.find("\"GAME_ENDED\"");
		REQUIRE(end != std::string::npos);
		const size_t lineStart = events.rfind('\n', end) == std::string::npos ? 0 : events.rfind('\n', end) + 1;
		const json ended = json::parse(events.substr(lineStart, events.find('\n', end) - lineStart));
		const std::string winners = ended["details"]["winners"];
		CAPTURE(winners);
		CHECK_FALSE(winners.empty());
		for (size_t p = 0, q; p < winners.size(); p = q + 1) {
			q = winners.find(',', p);
			if (q == std::string::npos) q = winners.size();
			CHECK(std::find(factions.begin(), factions.end(), winners.substr(p, q - p)) != factions.end());
		}
		const bool hasGuild = std::find(factions.begin(), factions.end(), "Spacing Guild") != factions.end();
		const bool hasFremen = std::find(factions.begin(), factions.end(), "Fremen") != factions.end();
		const std::string msg = ended["message"];
		if (!hasGuild && msg.find("turn limit") != std::string::npos && hasFremen) {
			CHECK(ended["player_faction"] == "Fremen");
		}
		if (!hasGuild && !hasFremen && msg.find("turn limit") != std::string::npos) ++noSpecialEndings;
		// Factions not in the game never show up.
		for (int f = 0; f < 6; ++f) {
			if (mask & (1 << f)) continue;
			const std::string name = GameConstants::FACTION_NAMES[static_cast<size_t>(f)];
			CHECK(events.find("\"player_faction\":\"" + name + "\"") == std::string::npos);
		}
		++games;
	}
	CHECK(games == 57);
	MESSAGE("turn-limit games without the Guild or the Fremen: " << noSpecialEndings);
}

TEST_CASE("same seed and factions: the same game") {
	const std::vector<std::string> f = {"Spacing Guild", "Fremen", "Bene Gesserit", "Harkonnen"};
	CHECK(play(f, 9, defaultFeatureSettings()) == play(f, 9, defaultFeatureSettings()));
}

TEST_CASE("unknown, repeated or miscounted factions are refused") {
	CHECK_THROWS_AS(Game(2, 1, false, defaultFeatureSettings(), {"Atreides", "Ixians"}), std::invalid_argument);
	CHECK_THROWS_AS(Game(2, 1, false, defaultFeatureSettings(), {"Fremen", "Fremen"}), std::invalid_argument);
	CHECK_THROWS_AS(Game(3, 1, false, defaultFeatureSettings(), {"Fremen", "Emperor"}), std::invalid_argument);
}

}

TEST_SUITE("Factions") {

TEST_CASE("without the Guild and the Fremen, the most strongholds win at the turn limit") {
	const std::vector<std::string> f = {"Atreides", "Harkonnen", "Emperor", "Bene Gesserit"};
	// Everybody passes, so nobody wins before the turn limit.
	for (unsigned int seed = 1; seed <= 5; ++seed) {
		CAPTURE(seed);
		Game g(4, seed, true, defaultFeatureSettings(), f);
		g.setInteractionAdapter(std::make_unique<PassivePlayers>());
		EventRecorder rec;
		rec.attach(g.getEventBus());
		g.runGame();
		CHECK(rec.dumpJsonLines().find("neither the Spacing Guild nor the Fremen are in play") != std::string::npos);
		rec.detach();
	}
}

TEST_CASE("each player ships and moves before the next one does") {
	for (bool advanced : {false, true}) {   // the AI Guild acts out of turn in Advanced
		CAPTURE(advanced);
		int interleaved = 0, moves = 0, guildNotLast = 0;
		for (unsigned int seed = 1; seed <= 30; ++seed) {
			Game g(6, seed, false, advanced ? advancedFeatureSettings() : defaultFeatureSettings());
			std::vector<std::string> order;   // who acted this turn
			auto id = g.getEventBus().subscribe([&](const GameEvent& ge) {
				const Event& e = ge.event;
				if (e.type == EventType::TURN_STARTED) order.clear();
				if (e.type != EventType::UNITS_SHIPPED && e.type != EventType::UNITS_MOVED) return;
				if (e.currentPhase != "SHIP_AND_MOVE" || e.message.find("(Spiritual Advisors)") != std::string::npos) return;
				if (e.type == EventType::UNITS_MOVED) ++moves;
				if (!order.empty() && order.back() == e.playerFaction) return;
				if (std::find(order.begin(), order.end(), e.playerFaction) != order.end()) ++interleaved;
				if (advanced && !order.empty() && order.back() == "Spacing Guild") ++guildNotLast;
				order.push_back(e.playerFaction);
			});
			g.runGame();
			g.getEventBus().unsubscribe(id);
		}
		CHECK(moves > 0);
		CHECK(interleaved == 0);
		CHECK(guildNotLast == 0);
	}
}

}
