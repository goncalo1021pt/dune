// A two-player Ship and Move phase to script: seat 0 is a human Fremen or Bene
// Gesserit, seat 1 an AI Atreides. Shared by the shipping and movement tests.
#pragma once

#include "cards/spice_deck.hpp"
#include "cards/traitor_deck.hpp"
#include "cards/treachery_deck.hpp"
#include "factions/atreides_ability.hpp"
#include "factions/bene_gesserit_ability.hpp"
#include "factions/fremen_ability.hpp"
#include "game.hpp"
#include "interaction/interaction_adapter.hpp"
#include "logger/event_logger.hpp"
#include "map.hpp"
#include "phases/phase_context.hpp"
#include "phases/ship_and_move_phase.hpp"
#include "player.hpp"
#include "reactions/reaction_engine.hpp"
#include "settings.hpp"
#include <algorithm>
#include <map>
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
	int count(const std::string& text) const {
		return static_cast<int>(std::count_if(lines.begin(), lines.end(),
			[&](const std::string& l) { return l.find(text) != std::string::npos; }));
	}
};

// Answers by topic; skips, refuses or takes the minimum otherwise.
struct ByTopic : IInteractionAdapter {
	std::map<std::string, std::string> answers;
	std::vector<DecisionRequest> asked;
	std::optional<DecisionResponse> requestDecision(const DecisionRequest& req) override {
		asked.push_back(req);
		DecisionResponse r;
		r.correlation_id = req.correlation_id;
		auto it = answers.find(req.topic);
		if (it != answers.end()) r.payload_json = it->second;
		else if (req.kind == "yn") r.payload_json = "n";
		else if (req.kind == "int") r.payload_json = std::to_string(req.int_min);
		else r.payload_json = req.allow_none || req.options.empty() ? "" : req.options.front();
		return r;
	}
	bool offered(const std::string& topic, const std::string& option) const {
		for (const auto& r : asked) {
			if (r.topic == topic && std::find(r.options.begin(), r.options.end(), option) != r.options.end()) return true;
		}
		return false;
	}
};

// Seat 0 is human; seat 1 is an AI Atreides with nothing to ship.
struct Table {
	std::mt19937 rng{7};
	int turn = 3, stormSector = 1, lastStorm = 0, nextStorm = 0;
	gamePhase phase = gamePhase::SHIP_AND_MOVE;
	bool hasNext = false, bgCharity = false;
	std::vector<int> stormDeck, turnOrder{0, 1};
	Player you, atreides{1, "Atreides"};
	std::vector<Player*> players{&you, &atreides};
	GameMap map;
	SpiceDeck spice{rng};
	TreacheryDeck treachery{rng};
	TraitorDeck traitors{rng};
	Capture log;
	ByTopic adapter;
	ReactionEngine reactions;
	GameFeatureSettings rules;
	std::vector<bool> human{true, false};
	std::unique_ptr<PhaseContext> ctx;

	Table(const std::string& faction, GameFeatureSettings r) : you(0, faction), rules(r) {
		if (faction == "Fremen") you.setFactionAbility(std::make_unique<FremenAbility>());
		else you.setFactionAbility(std::make_unique<BeneGesseritAbility>());
		atreides.setFactionAbility(std::make_unique<AtreidesAbility>());
		you.setUnitsReserve(10);
		you.setSpice(20);
		atreides.setUnitsReserve(0);
		map.initializeMap();
		spice.initialize(map);
		map.setAdvisorsWithAlly(rules.advisorsWithAlly);
		ctx = std::make_unique<PhaseContext>(turn, phase, players, 2, map, stormSector, lastStorm, nextStorm,
			hasNext, stormDeck, spice, treachery, traitors, turnOrder, bgCharity, rng, true, &log, &adapter,
			&reactions, rules);
		ctx->humanSeats = &human;
	}
	void place(int seat, const std::string& where, int n, int sector, bool advisor = false) {
		players[seat]->setUnitsReserve(players[seat]->getUnitsReserve() + n);
		players[seat]->deployUnits(n);
		map.addUnitsToTerritory(where, seat, n, 0, sector, advisor);
	}
	void play() { ShipAndMovePhase().execute(*ctx); }
};

} // namespace
