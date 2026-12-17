// Harkonnen captured leaders (2019 rulebook): a random leader of the loser is
// killed for 2 spice (into its owner's Tanks) or kept to fight with once. All
// go home when the Harkonnen have no leader of their own left. House rule
// capturedLeadersAreTraitors (#124): the owner may call one as a traitor.

#include "doctest/doctest.h"
#include "cards/spice_deck.hpp"
#include "cards/traitor_deck.hpp"
#include "cards/treachery_deck.hpp"
#include "events/event.hpp"
#include "factions/atreides_ability.hpp"
#include "factions/harkonnen_ability.hpp"
#include "game.hpp"
#include "interaction/interaction_adapter.hpp"
#include "logger/event_logger.hpp"
#include "map.hpp"
#include "phases/battle_phase.hpp"
#include "phases/phase_context.hpp"
#include "player.hpp"

#include <algorithm>
#include <map>
#include <memory>
#include <random>
#include <set>
#include <string>
#include <vector>

namespace {

struct Log : EventLogger {
	std::vector<Event> events;
	void logEvent(const Event& e) override { events.push_back(e); }
	void logError(const std::string&) override {}
	void logDebug(const std::string&) override {}
	int count(const std::string& text) const {
		return static_cast<int>(std::count_if(events.begin(), events.end(),
			[&](const Event& e) { return e.message.find(text) != std::string::npos; }));
	}
};

// Answers by topic; otherwise the first option, the most, or no.
struct Answers : IInteractionAdapter {
	std::map<std::string, std::string> by;
	std::vector<DecisionRequest> asked;
	std::optional<DecisionResponse> requestDecision(const DecisionRequest& req) override {
		asked.push_back(req);
		DecisionResponse r;
		r.correlation_id = req.correlation_id;
		auto it = by.find(req.topic);
		if (it != by.end()) r.payload_json = it->second;
		else if (req.kind == "yn") r.payload_json = "n";
		else if (req.kind == "int") r.payload_json = std::to_string(req.int_max);
		else r.payload_json = req.options.empty() ? "" : req.options.front();
		return r;
	}
};

// Seat 0 Atreides, seat 1 the Harkonnen (human), who outnumber them in Arrakeen.
struct Table {
	std::mt19937 rng;
	int turn = 2;
	gamePhase phase = gamePhase::BATTLE;
	Player a{0, "Atreides"}, h{1, "Harkonnen"};
	std::vector<Player*> players{&a, &h};
	GameMap map;
	int stormSector = 1, lastStorm = 0, nextStorm = 0;
	bool hasNextStorm = false, bgCharity = false;
	std::vector<int> stormDeck, turnOrder{1, 0};
	SpiceDeck spice{rng};
	TreacheryDeck treachery{rng};
	TraitorDeck traitors{rng};
	Log log;
	Answers answers;
	ReactionEngine reactions;
	GameFeatureSettings rules;
	std::vector<bool> human{false, true};
	std::unique_ptr<PhaseContext> ctx;
	HarkonnenAbility* hark = nullptr;

	explicit Table(unsigned int seed = 3, bool loyal = false) : rng(seed) {
		a.setFactionAbility(std::make_unique<AtreidesAbility>());
		h.setFactionAbility(std::make_unique<HarkonnenAbility>());
		answers.by["battle.dial"] = "5";
		hark = dynamic_cast<HarkonnenAbility*>(h.getFactionAbility());
		rules.harkonnenCapture = true;
		rules.capturedLeadersAreTraitors = loyal;
		map.initializeMap();
		a.addLeader(Leader("A1", 1));
		a.addLeader(Leader("A2", 2));
		a.addLeader(Leader("A5", 5));
		h.addLeader(Leader("H3", 3));
		a.setSpice(0);
		h.setSpice(0);
		ctx = std::make_unique<PhaseContext>(turn, phase, players, 2, map, stormSector, lastStorm, nextStorm,
			hasNextStorm, stormDeck, spice, treachery, traitors, turnOrder, bgCharity, rng, true, &log, &answers,
			&reactions, rules);
		ctx->humanSeats = &human;
		place(0, 1);
		place(1, 10);
	}
	void place(int seat, int n) {
		players[seat]->setUnitsReserve(players[seat]->getUnitsReserve() + n);
		players[seat]->deployUnits(n);
		map.addUnitsToTerritory("Arrakeen", seat, n, 0, -1);
	}
	// The Harkonnen hold this captured Atreides leader.
	void hold(const std::string& name, int power) {
		Leader l(name, power);
		l.capturedFrom = 0;
		hark->addCapturedLeader(l);
	}
	void fight() { BattlePhase().execute(*ctx); }
	static bool has(const std::vector<Leader>& leaders, const std::string& name) {
		return std::any_of(leaders.begin(), leaders.end(), [&](const Leader& l) { return l.name == name; });
	}
};

} // namespace

TEST_SUITE("CapturedLeaders") {

TEST_CASE("a captured leader is random, and only its owner and captor learn its name") {
	std::set<std::string> taken;
	for (unsigned int seed = 1; seed <= 30; ++seed) {
		Table t(seed);
		t.fight();
		REQUIRE(t.hark->getCapturedLeaders().size() == 1);
		CHECK(t.hark->getCapturedLeaders()[0].capturedFrom == 0);
		CHECK(t.a.getAliveLeaders().size() == 2);
		const std::string name = t.hark->getCapturedLeaders()[0].name;
		taken.insert(name);
		for (const Event& e : t.log.events) {
			if (e.message.find("Harkonnen capture") == std::string::npos) continue;
			CHECK(e.message.find(name) == std::string::npos);
			CHECK(e.privateMessage.find(name) != std::string::npos);
			CHECK(e.knownBy == std::vector<int>{0, 1});
		}
	}
	CHECK(taken.size() == 3);
}

TEST_CASE("a leader that fought elsewhere this turn can't be captured") {
	for (unsigned int seed = 1; seed <= 10; ++seed) {
		Table t(seed);
		t.a.markLeaderBattled(0, "Carthag");
		t.a.markLeaderBattled(1, "Carthag");
		t.fight();
		REQUIRE(t.hark->getCapturedLeaders().size() == 1);
		CHECK(t.hark->getCapturedLeaders()[0].name == "A5");
	}
}

TEST_CASE("killing it pays 2 spice and puts it in its owner's Tanks") {
	Table t;
	t.answers.by["harkonnen.kill_captured"] = "y";
	t.fight();
	CHECK(t.h.getSpice() == 2);
	CHECK(t.hark->getCapturedLeaders().empty());
	REQUIRE(t.a.getDeadLeaders().size() == 1);
	CHECK(t.a.getDeadLeaders()[0].capturedFrom == -1);
	CHECK(t.a.getDeadLeaders()[0].faceDown);   // the table doesn't see who died...
	t.a.reviveLeader(0);
	CHECK_FALSE(t.a.getAliveLeaders().back().faceDown);   // ...until it is revived
	CHECK(t.a.getAliveLeaders().size() == 3);
}

TEST_CASE("it fights once for the Harkonnen, then goes home") {
	Table t;
	t.rules.harkonnenCapture = false;   // nothing new captured here
	t.hold("A9", 9);
	t.hold("A8", 8);
	t.answers.by["battle.leader"] = "A9 (power:9)";
	t.fight();
	CHECK(t.log.count("Harkonnen: A9 (9)") == 1);
	CHECK(Table::has(t.a.getAliveLeaders(), "A9"));
	CHECK(t.log.count("Harkonnen return A9 to Atreides") == 1);
	REQUIRE(t.hark->getCapturedLeaders().size() == 1);   // the unused one stays
	CHECK(t.hark->getCapturedLeaders()[0].name == "A8");
	// The screen is told which of the choices are captured.
	for (const auto& q : t.answers.asked) {
		if (q.topic == "battle.leader") CHECK(q.context.at("captured") == "A9,A8");
	}
}

TEST_CASE("killed in that battle, it goes to its owner's Tanks") {
	Table t;
	t.hold("A9", 9);
	t.a.addTreacheryCard("Crysknife");
	t.answers.by["battle.leader"] = "A9 (power:9)";
	t.fight();
	REQUIRE(Table::has(t.a.getDeadLeaders(), "A9"));
	for (const Leader& l : t.a.getDeadLeaders()) CHECK_FALSE(l.faceDown);   // everyone saw it die
	CHECK_FALSE(Table::has(t.a.getAliveLeaders(), "A9"));
	CHECK(t.h.getDeadLeaders().empty());
}

TEST_CASE("all go home when the Harkonnen have no leader of their own left") {
	Table t;
	t.rules.harkonnenCapture = false;
	t.hold("A9", 9);
	t.a.addTreacheryCard("Crysknife");
	t.answers.by["battle.leader"] = "H3 (power:3)";
	t.fight();
	REQUIRE(t.h.getAliveLeaders().empty());
	CHECK(t.hark->getCapturedLeaders().empty());
	CHECK(Table::has(t.a.getAliveLeaders(), "A9"));
}

TEST_CASE("house rule: its own faction calls it as a traitor without the card") {
	for (bool loyal : {false, true}) {
		CAPTURE(loyal);
		Table t(3, loyal);
		t.hold("A9", 9);
		t.answers.by["battle.leader"] = "A9 (power:9)";
		t.fight();
		CHECK(t.log.count("A9 was a traitor working for Atreides") == (loyal ? 1 : 0));
		CHECK(Table::has(t.a.getDeadLeaders(), "A9") == loyal);
		CHECK((t.map.getUnitsInTerritory("Arrakeen", 1) == 0) == loyal);
	}
	// ... so the AI Harkonnen fight with their own leader instead.
	Table t(3, true);
	t.human = {false, false};
	t.hold("A9", 9);
	t.fight();
	CHECK(t.log.count("Harkonnen: H3 (3)") == 1);
}

} // TEST_SUITE
