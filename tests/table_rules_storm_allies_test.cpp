// Table rules, second batch (#124): Fremen in the storm, advisors with an
// ally, the Voice naming an exact card, Karama for a whole phase. Also the
// rulebook's Fremen advantage of shipping reserves into the storm.

#include "doctest/doctest.h"
#include "cards/spice_deck.hpp"
#include "cards/traitor_deck.hpp"
#include "cards/treachery_deck.hpp"
#include "events/event_recorder.hpp"
#include "factions/atreides_ability.hpp"
#include "factions/bene_gesserit_ability.hpp"
#include "factions/fremen_ability.hpp"
#include "game.hpp"
#include "interaction/interaction_adapter.hpp"
#include "logger/event_logger.hpp"
#include "map.hpp"
#include "phases/nexus.hpp"
#include "phases/phase_context.hpp"
#include "phases/ship_and_move_phase.hpp"
#include "player.hpp"
#include "reactions/reaction_engine.hpp"
#include "settings.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <map>
#include <memory>
#include <random>
#include <sstream>
#include <string>
#include <vector>

using json = nlohmann::json;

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

const std::string kFlat = "The Great Flat";

// A one-sector desert next to the Great Flat.
const territory* desertBesideFlat(GameMap& map) {
	for (const territory* t : map.getTerritory(kFlat)->neighbourPtrs) {
		if (t->terrain == terrainType::desert && t->sectors != map.getTerritory(kFlat)->sectors &&
			std::find(t->sectors.begin(), t->sectors.end(), map.getTerritory(kFlat)->sectors[0]) == t->sectors.end()) return t;
	}
	return nullptr;
}

} // namespace

TEST_SUITE("TableRulesStormAllies") {

TEST_CASE("Fremen advanced: reserves ship into the storm at half loss; the basic game refuses") {
	for (bool on : {false, true}) {
		CAPTURE(on);
		GameFeatureSettings r;
		r.fremenStormLosses = on;
		Table t("Fremen", r);
		t.stormSector = t.map.getTerritory(kFlat)->sectors[0];
		REQUIRE(t.map.getTerritory(kFlat)->sectors.size() == 1);
		t.adapter.answers = {{"ship.to", kFlat}, {"ship.count", "5"}};
		if (!on) t.adapter.answers.clear();
		t.play();
		CHECK(t.adapter.offered("ship.to", kFlat) == on);
		CHECK(t.map.getUnitsInTerritory(kFlat, 0) == (on ? 2 : 0));
		CHECK(t.you.getUnitsDestroyed() == (on ? 3 : 0));
		CHECK(t.log.count("Fremen lose 3 forces entering the storm in The Great Flat") == (on ? 1 : 0));
		// Forces on the board still can't leave the storm (rulebook).
		CHECK_FALSE(t.adapter.offered("move.from", kFlat));
	}
}

TEST_CASE("table rule: Fremen forces on the board move into and out of the storm") {
	for (bool on : {false, true}) {
		CAPTURE(on);
		GameFeatureSettings r;
		r.fremenMoveIntoStorm = on;
		Table into("Fremen", r);
		const territory* from = desertBesideFlat(into.map);
		REQUIRE(from != nullptr);
		const std::string name = from->name;
		const int fromSector = from->sectors[0];
		into.stormSector = into.map.getTerritory(kFlat)->sectors[0];
		into.place(0, name, 4, fromSector);
		if (on) into.adapter.answers = {{"move.from", name}, {"move.to", kFlat}, {"move.count", "4"}};
		else into.adapter.answers = {{"move.from", name}};
		into.play();
		CHECK(into.adapter.offered("move.to", kFlat) == on);
		CHECK(into.map.getUnitsInTerritory(kFlat, 0) == (on ? 2 : 0));
		CHECK(into.you.getUnitsDestroyed() == (on ? 2 : 0));

		Table out("Fremen", r);
		out.stormSector = out.map.getTerritory(kFlat)->sectors[0];
		out.place(0, kFlat, 4, out.stormSector);
		out.play();
		CHECK(out.adapter.offered("move.from", kFlat) == on);
	}
}

TEST_CASE("the storm still stops everyone else") {
	GameFeatureSettings r;
	r.fremenStormLosses = true;
	r.fremenMoveIntoStorm = true;
	Table t("Bene Gesserit", r);
	t.stormSector = t.map.getTerritory(kFlat)->sectors[0];
	t.play();
	CHECK(t.adapter.offered("ship.to", "Arrakeen"));
	CHECK_FALSE(t.adapter.offered("ship.to", kFlat));
}

TEST_CASE("advisors may ship to, move to and stay with their ally, as advisors only") {
	for (bool on : {false, true}) {
		CAPTURE(on);
		GameFeatureSettings r;
		r.beneGesseritAdvisors = true;
		r.advisorsWithAlly = on;
		Table t("Bene Gesserit", r);
		t.place(1, "Arrakeen", 5, t.map.getTerritory("Arrakeen")->sectors[0]);
		t.map.setAlliance(0, 1);
		if (on) t.adapter.answers = {{"ship.to", "Arrakeen"}, {"ship.count", "2"}};
		t.play();   // ends by removing allies who share a territory
		CHECK(t.adapter.offered("ship.to", "Arrakeen") == on);
		CHECK(t.map.getAdvisorUnitsInTerritory("Arrakeen", 0) == (on ? 2 : 0));
		CHECK(t.map.getCombatUnitsInTerritory("Arrakeen", 0) == 0);
		CHECK(t.map.getUnitsInTerritory("Arrakeen", 1) >= 3);   // the AI keeps a garrison
		// Their fighters still may not join the ally, the ally may join advisors.
		CHECK_FALSE(t.map.canAddFactionToTerritory("Arrakeen", 0));
		t.place(0, "Carthag", 1, t.map.getTerritory("Carthag")->sectors[0], true);
		CHECK(t.map.canAddFactionToTerritory("Carthag", 1) == on);
		// And nobody offers to turn those advisors into fighters next turn.
		t.adapter.answers.clear();
		t.adapter.asked.clear();
		t.play();
		for (const auto& q : t.adapter.asked) {
			if (on) CHECK(q.prompt.find("Declare battle from advisors in Arrakeen") == std::string::npos);
		}
	}
}

TEST_CASE("advisors walk into their ally's territory and stay advisors") {
	GameFeatureSettings r;
	r.beneGesseritAdvisors = true;
	r.advisorsWithAlly = true;
	Table t("Bene Gesserit", r);
	const territory* arrakeen = t.map.getTerritory("Arrakeen");
	const territory* beside = arrakeen->neighbourPtrs[0];
	const std::string from = beside->name;
	t.place(1, "Arrakeen", 5, arrakeen->sectors[0]);
	t.map.setAlliance(0, 1);
	t.stormSector = 1;
	t.place(0, from, 2, beside->sectors[0], true);
	t.adapter.answers = {{"move.from", from}, {"move.to", "Arrakeen"}, {"move.count", "2"}};
	t.play();
	CHECK(t.map.getAdvisorUnitsInTerritory("Arrakeen", 0) == 2);
	CHECK(t.map.getCombatUnitsInTerritory("Arrakeen", 0) == 0);
}

TEST_CASE("Karama stops a power once, or for the whole phase with the rule") {
	for (bool on : {false, true}) {
		CAPTURE(on);
		GameFeatureSettings r;
		r.karamaWholePhase = on;
		Table t("Fremen", r);
		t.you.addTreacheryCard("Karama");
		struct Yes : IInteractionAdapter {
			std::optional<DecisionResponse> requestDecision(const DecisionRequest& req) override {
				DecisionResponse a;
				a.correlation_id = req.correlation_id;
				a.payload_json = "y";
				return a;
			}
		} yes;
		t.ctx->adapter = &yes;
		CHECK(t.reactions.dispatchKaramaBlock(*t.ctx, 1, "Prescience"));
		CHECK(t.you.getTreacheryCards().empty());
		CHECK(t.reactions.dispatchKaramaBlock(*t.ctx, 1, "Prescience") == on);   // no card needed
		CHECK_FALSE(t.reactions.dispatchKaramaBlock(*t.ctx, 1, "Another power"));
		t.phase = gamePhase::BATTLE;
		CHECK_FALSE(t.reactions.dispatchKaramaBlock(*t.ctx, 1, "Prescience"));   // the next phase
		t.phase = gamePhase::SHIP_AND_MOVE;
		++t.turn;
		CHECK_FALSE(t.reactions.dispatchKaramaBlock(*t.ctx, 1, "Prescience"));   // the next turn
	}
}

TEST_CASE("the Voice names an exact card, and the opponent obeys") {
	struct Voice : ByTopic {
		std::optional<DecisionResponse> requestDecision(const DecisionRequest& req) override {
			auto r = ByTopic::requestDecision(req);
			if (req.topic.empty() && req.kind == "yn") r->payload_json = "y";   // advisors declare battles
			return r;
		}
	};
	int voiced = 0, forced = 0;
	for (const std::string order : {"Must play", "Must not play"}) {
		for (unsigned int seed = 1; seed <= 25; ++seed) {
			CAPTURE(order);
			CAPTURE(seed);
			GameFeatureSettings r = advancedFeatureSettings();
			r.voiceExactCard = true;
			Game g(6, seed, true, r);
			auto a = std::make_unique<Voice>();
			Voice* v = a.get();
			v->answers = {{"battle.voice", "y"}, {"battle.voice_command", order}, {"battle.voice_card", "Shield"}};
			g.setInteractionAdapter(std::move(a));
			g.setHumanSeats({false, false, false, false, false, true});
			EventRecorder rec;
			rec.attach(g.getEventBus());
			g.runGame();
			std::istringstream in(rec.dumpJsonLines());
			rec.detach();
			std::string target;
			bool must = false;
			for (std::string line; std::getline(in, line);) {
				if (line.empty()) continue;
				const json e = json::parse(line);
				const std::string msg = e.value("message", "");
				const std::string head = "Bene Gesserit use the Voice: ";
				if (msg.rfind(head, 0) == 0) {
					++voiced;
					CHECK(msg.find("play Shield") != std::string::npos);
					target = msg.substr(head.size(), msg.find(" must") - head.size());
					must = msg.find("must play") != std::string::npos;
					if (msg.find("can't") != std::string::npos) target.clear();
				} else if (e["type"] == "BATTLE_PLANS_REVEALED" && !target.empty()) {
					const json& d = e["details"];
					const std::string side = d["attacker"] == target ? "attacker" : "defender";
					REQUIRE(d[side] == target);
					if (must && d[side + "_leader"] != "") {
						CHECK(d[side + "_defense"] == "Shield");
						++forced;
					}
					if (!must) CHECK(d[side + "_defense"] != "Shield");
					target.clear();
				}
			}
			for (const auto& q : v->asked) {
				if (q.topic == "battle.voice_card") CHECK(q.options.size() == 17);
			}
		}
	}
	CHECK(voiced > 0);
	CHECK(forced > 0);
}

}
