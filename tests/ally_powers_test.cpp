// Ally powers (#107): each faction's ALLIANCE text from the 2019 rulebook.
// Battle powers: Atreides prescience, the Bene Gesserit Voice and Harkonnen
// traitors also work in their ally's battles. Revival: at most 3 forces a
// turn; Fremen may give their ally 3 free, the Emperor may pay for 3 more.
// Worms: devoured forces go to the Tanks; Fremen may protect their ally.
// Victory: the Fremen special victory, shared with the ally.
// Payments: allies pay toward each other's cards and shipments, the Emperor
// gives spice, and the Guild's ally ships at the Guild's half price.

#include "doctest/doctest.h"
#include "events/event_recorder.hpp"
#include "game.hpp"
#include "interaction/interaction_adapter.hpp"
#include "map.hpp"
#include "passive_players.hpp"
#include "player.hpp"
#include "events/game_event.hpp"

#include <nlohmann/json.hpp>

#include <map>
#include <set>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

using json = nlohmann::json;

namespace {

std::vector<json> runEvents(Game& g) {
	EventRecorder rec;
	rec.attach(g.getEventBus());
	g.runGame();
	std::string dump = rec.dumpJsonLines();
	rec.detach();
	std::vector<json> out;
	std::istringstream in(dump);
	for (std::string line; std::getline(in, line);) {
		if (!line.empty()) out.push_back(json::parse(line));
	}
	return out;
}

// An event detail, or "" (details are only serialized when non-empty).
std::string detail(const json& e, const char* key) {
	if (!e.contains("details") || !e["details"].contains(key)) return "";
	return e["details"][key].get<std::string>();
}

// Tracks alliances from the event stream: faction -> ally.
struct Alliances {
	std::map<std::string, std::string> ally;
	void see(const json& e) {
		if (e["type"] == "ALLIANCE_FORMED") {
			ally[e["details"]["a"]] = e["details"]["b"];
			ally[e["details"]["b"]] = e["details"]["a"];
		} else if (e["type"] == "ALLIANCE_BROKEN") {
			ally.erase(std::string(e["details"]["a"]));
			ally.erase(std::string(e["details"]["b"]));
		}
	}
	std::string of(const std::string& f) const {
		auto it = ally.find(f);
		return it == ally.end() ? "" : it->second;
	}
};

// Says yes to the Nexus and to the Voice, otherwise plays like the default.
struct Willing : IInteractionAdapter {
	std::vector<DecisionRequest> asked;
	std::optional<DecisionResponse> requestDecision(const DecisionRequest& req) override {
		asked.push_back(req);
		DecisionResponse r;
		r.correlation_id = req.correlation_id;
		if (req.kind == "yn") {
			r.payload_json = (req.topic == "nexus.propose" || req.topic == "nexus.accept" ||
				req.topic == "battle.voice" || req.topic == "battle.traitor" ||
				req.topic.rfind("ally.", 0) == 0) ? "y" : "n";
		} else if (req.kind == "int") {
			r.payload_json = std::to_string(req.topic.rfind("ally.", 0) == 0 ? req.int_max : req.int_min);
		} else {
			r.payload_json = (req.options.empty() || (req.allow_none && req.topic != "nexus.propose"))
				? "" : req.options.front();
		}
		return r;
	}
};

} // namespace

TEST_SUITE("AllyPowers") {

TEST_CASE("Atreides foresee for their ally, and both learn the answer") {
	int forAlly = 0;
	for (unsigned int seed = 1; seed <= 40; ++seed) {
		CAPTURE(seed);
		Game g(6, seed, false);
		Alliances al;
		std::string battleSides[2];
		for (const json& e : runEvents(g)) {
			al.see(e);
			const std::string type = e["type"];
			if (type == "BATTLE_STARTED") {
				battleSides[0] = e["details"]["attacker"];
				battleSides[1] = e["details"]["defender"];
			} else if (type == "BATTLE_RESOLVED") {
				battleSides[0] = battleSides[1] = "";
			}
			if (type != "FACTION_ABILITY_USED" || e["player_faction"] != "Atreides") continue;
			const std::string msg = e.value("message", "");
			if (msg.find("Atreides use prescience") == 0 && msg.find("for their ally") != std::string::npos) {
				++forAlly;
				// Atreides isn't fighting; their ally is.
				CHECK(battleSides[0] != "Atreides");
				CHECK(battleSides[1] != "Atreides");
				const std::string ally = al.of("Atreides");
				CHECK((battleSides[0] == ally || battleSides[1] == ally));
			}
			if (e.contains("private_message") &&
				std::string(e["private_message"]).find("Atreides foresee") == 0 &&
				std::string(e["private_message"]).find("next spice blow") == std::string::npos &&
				!battleSides[0].empty() &&
				battleSides[0] != "Atreides" && battleSides[1] != "Atreides") {
				// The answer goes to Atreides and the ally who fights.
				CHECK(e["known_by"].size() == 2);
			}
		}
	}
	CHECK(forAlly > 0);
}

TEST_CASE("Harkonnen reveal traitors against their ally's opponent") {
	int forAlly = 0;
	for (unsigned int seed = 1; seed <= 60; ++seed) {
		CAPTURE(seed);
		Game g(6, seed, false);
		Alliances al;
		std::string battleSides[2];
		bool harkonnenCalled = false;
		for (const json& e : runEvents(g)) {
			al.see(e);
			const std::string type = e["type"];
			if (type == "BATTLE_STARTED") {
				battleSides[0] = detail(e, "attacker");
				battleSides[1] = detail(e, "defender");
				harkonnenCalled = false;
			} else if (type == "TRAITOR_REVEALED" && e["player_faction"] == "Harkonnen" &&
				battleSides[0] != "Harkonnen" && battleSides[1] != "Harkonnen") {
				++forAlly;
				harkonnenCalled = true;
				const std::string ally = al.of("Harkonnen");
				CHECK((battleSides[0] == ally || battleSides[1] == ally));
			} else if (type == "BATTLE_RESOLVED" && harkonnenCalled && detail(e, "outcome") == "traitor") {
				// The ally wins, not Harkonnen.
				CHECK(detail(e, "winner") == al.of("Harkonnen"));
			}
		}
	}
	CHECK(forAlly > 0);
}

TEST_CASE("a human Bene Gesserit is offered the Voice in their ally's battle") {
	int offered = 0;
	for (unsigned int seed = 1; seed <= 20; ++seed) {
		CAPTURE(seed);
		Game g(6, seed, true);
		auto adapter = std::make_unique<Willing>();
		Willing* a = adapter.get();
		g.setInteractionAdapter(std::move(adapter));
		g.setHumanSeats({false, false, false, false, false, true});   // Bene Gesserit
		runEvents(g);
		for (const DecisionRequest& req : a->asked) {
			CHECK(req.actor_index == 5);
			if (req.topic == "battle.voice" && req.prompt.find("your ally's opponent") != std::string::npos) ++offered;
		}
	}
	CHECK(offered > 0);
}

TEST_CASE("revival: 3 a turn, Fremen and Emperor help their ally") {
	int fremenGifts = 0;
	int emperorPaid = 0;
	for (unsigned int seed = 1; seed <= 40; ++seed) {
		CAPTURE(seed);
		Game g(6, seed, false);
		Alliances al;
		std::map<std::string, int> helped;   // faction -> forces the Emperor paid for, this turn
		bool fremenGave = false;
		for (const json& e : runEvents(g)) {
			al.see(e);
			const std::string type = e["type"];
			const std::string msg = e.value("message", "");
			if (type == "FACTION_ABILITY_USED" && msg.find("Fremen let their ally ") == 0) {
				++fremenGifts;
				fremenGave = true;
				CHECK(msg.find("Fremen let their ally " + al.of("Fremen") + " ") == 0);
			} else if (type == "FACTION_ABILITY_USED" && msg.find("Emperor pays ") == 0 &&
				msg.find(" to revive ") != std::string::npos) {
				++emperorPaid;
				CHECK(msg.find("of their ally " + al.of("Emperor")) != std::string::npos);
			} else if (type == "FORCES_REVIVED") {
				CAPTURE(msg);
				const int n = e["unit_count"];
				const bool byEmperor = msg.find("paid by the Emperor") != std::string::npos;
				CHECK(n <= (byEmperor ? 6 : 3));
				if (byEmperor) CHECK(al.of(e["player_faction"]) == "Emperor");
				// The gift is only offered when it revives more than the base free forces.
				if (fremenGave) CHECK((msg.find("(2 free") != std::string::npos || msg.find("(3 free") != std::string::npos));
				fremenGave = false;
			}
		}
	}
	CHECK(fremenGifts > 0);
	CHECK(emperorPaid > 0);
}

TEST_CASE("forces devoured by Shai-Hulud go to the Tleilaxu Tanks") {
	int devoured = 0;
	for (unsigned int seed = 1; seed <= 500 && (seed <= 20 || devoured == 0); ++seed) {
		CAPTURE(seed);
		Game g(6, seed, false);
		auto inTanks = [&g]() {
			int n = 0;
			for (int i = 0; i < 6; ++i) {
				n += g.getPlayer(i)->getUnitsDestroyed() + g.getPlayer(i)->getEliteUnitsDestroyed();
			}
			return n;
		};
		// The Tanks as of the previous event: only the worm's kills happen
		// between that event and the worm's own.
		int before = inTanks();
		auto id = g.getEventBus().subscribe([&](const GameEvent& ge) {
			const Event& e = ge.event;
			const int now = inTanks();
			if (e.type == EventType::UNITS_KILLED && e.message.rfind("Shai-Hulud", 0) == 0) {
				CAPTURE(e.message);
				CHECK(now - before == e.unitCount);
				devoured += e.unitCount;
			}
			before = now;
		});
		runEvents(g);
		g.getEventBus().unsubscribe(id);
	}
	CHECK(devoured > 0);
}

// More worms: two spice blows a turn.
GameFeatureSettings manyWorms() {
	GameFeatureSettings r;
	r.advancedDoubleSpiceBlow = true;
	return r;
}

TEST_CASE("Fremen protect their ally from worms") {
	int protections = 0;
	for (unsigned int seed = 1; seed <= 1000 && protections == 0; ++seed) {
		CAPTURE(seed);
		Game g(6, seed, false, manyWorms());
		Alliances al;
		for (const json& e : runEvents(g)) {
			al.see(e);
			const std::string msg = e.value("message", "");
			if (e["type"] == "FACTION_ABILITY_USED" && msg.find("Fremen protect their ally ") == 0) {
				++protections;
				CHECK(msg.find("Fremen protect their ally " + al.of("Fremen") + " ") == 0);
			}
		}
	}
	CHECK(protections > 0);
}

TEST_CASE("the Fremen special victory is shared with their ally") {
	// Everybody passes: the sietches stay free of invaders to the end.
	int fremenWins = 0, shared = 0;
	for (unsigned int seed = 1; seed <= 20; ++seed) {
		CAPTURE(seed);
		Game g(6, seed, true);
		g.setInteractionAdapter(std::make_unique<PassivePlayers>());
		Alliances al;
		for (const json& e : runEvents(g)) {
			al.see(e);
			const std::string msg = e.value("message", "");
			if (e["type"] == "GAME_ENDED" && e["player_faction"] == "Fremen" &&
				msg.find("SPECIAL VICTORY") != std::string::npos) {
				++fremenWins;
				const std::string ally = al.of("Fremen");
				shared += !ally.empty();
				CHECK(detail(e, "winners") == (ally.empty() ? "Fremen" : "Fremen," + ally));
				// The sietches are the Fremen's (or empty), no invader in Tuek's.
				const GameMap& m = g.getMap();
				for (int i = 0; i < 6; ++i) {
					const std::string f = g.getPlayer(i)->getFactionName();
					if (f == "Fremen") continue;
					CHECK(m.getCombatUnitsInTerritory("Sietch Tabr", i) == 0);
					CHECK(m.getCombatUnitsInTerritory("Habbanya Sietch", i) == 0);
					if (f == "Harkonnen" || f == "Atreides" || f == "Emperor") {
						CHECK(m.getCombatUnitsInTerritory("Tuek's Sietch", i) == 0);
					}
				}
			}
		}
	}
	CHECK(fremenWins > 0);
	CHECK(shared > 0);
}

TEST_CASE("human Fremen and Emperor are asked how to help their ally") {
	std::map<std::string, int> asked;   // topic -> times
	for (int seat : {2, 3}) {   // Fremen, Emperor
		for (unsigned int seed = 1; seed <= 1000 &&
				(seed <= 60 || asked[seat == 2 ? "ally.worm_protect" : "ally.revival"] == 0); ++seed) {
			CAPTURE(seat);
			CAPTURE(seed);
			Game g(6, seed, true, manyWorms());
			auto adapter = std::make_unique<Willing>();
			Willing* a = adapter.get();
			g.setInteractionAdapter(std::move(adapter));
			std::vector<bool> seats(6, false);
			seats[static_cast<size_t>(seat)] = true;
			g.setHumanSeats(seats);
			runEvents(g);
			for (const DecisionRequest& req : a->asked) {
				CHECK(req.actor_index == seat);
				if (req.topic.rfind("ally.", 0) != 0) continue;
				CAPTURE(req.prompt);
				++asked[req.topic];
				CHECK(req.context.count("ally") == 1);
				if (req.topic == "ally.revival") {
					CHECK(seat == 3);
					CHECK(req.int_max >= 1);
					CHECK(req.int_max <= 3);
				} else if (req.topic == "ally.gift") {
					CHECK(seat == 3);
				} else if (req.topic == "ally.free_revival" || req.topic == "ally.worm_protect") {
					CHECK(seat == 2);
				}
			}
		}
	}
	CHECK(asked["ally.free_revival"] > 0);
	CHECK(asked["ally.revival"] > 0);
	CHECK(asked["ally.worm_protect"] > 0);
	CHECK(asked["ally.gift"] > 0);
	CHECK(asked["ally.support"] > 0);
}

TEST_CASE("allies pay toward each other's cards and shipments, and nobody goes below 0 spice") {
	int allyPayments = 0;
	for (unsigned int seed = 1; seed <= 30; ++seed) {
		CAPTURE(seed);
		Game g(6, seed, false);
		auto id = g.getEventBus().subscribe([&](const GameEvent&) {
			for (int i = 0; i < 6; ++i) CHECK(g.getPlayer(i)->getSpice() >= 0);
		});
		Alliances al;
		for (const json& e : runEvents(g)) {
			al.see(e);
			const std::string msg = e.value("message", "");
			if (e["type"] != "FACTION_ABILITY_USED" || msg.find(" spice toward ") == std::string::npos) continue;
			CAPTURE(msg);
			++allyPayments;
			// "<payer> pays N spice toward <buyer>'s card|shipment": they are allies.
			CHECK(al.of(e["player_faction"]) == detail(e, "ally"));
			CHECK(std::stoi(detail(e, "amount")) > 0);
		}
		g.getEventBus().unsubscribe(id);
	}
	CHECK(allyPayments > 0);
}

TEST_CASE("the Guild's ally ships at half price, as does a Karama; everyone else pays full price") {
	const std::set<std::string> cities = {"Arrakeen", "Carthag", "Sietch Tabr", "Habbanya Sietch", "Tuek's Sietch"};
	int halfPrice = 0;
	for (unsigned int seed = 1; seed <= 40; ++seed) {
		CAPTURE(seed);
		Game g(6, seed, false);
		Alliances al;
		std::string karama;   // who just played one for their shipment
		for (const json& e : runEvents(g)) {
			al.see(e);
			if (e["type"] == "TREACHERY_CARD_PLAYED" &&
				e.value("message", "").find("this shipment costs the Guild's price") != std::string::npos) {
				karama = e["player_faction"];
			}
			if (e["type"] != "UNITS_SHIPPED") continue;
			const std::string who = e["player_faction"];
			const std::string msg = e.value("message", "");
			const int cost = e.value("spice_value", 0);
			// Off-planet shipments only (not cross-ships), paid ones.
			if (cost == 0 || msg.find(" from ") != std::string::npos) continue;
			if (who == "Spacing Guild" || who == "Fremen") continue;
			CAPTURE(msg);
			const int n = e["unit_count"];
			const int base = cities.count(e["territory"]) ? n : 2 * n;
			if (al.of("Spacing Guild") == who) {
				++halfPrice;
				CHECK(cost == (base + 1) / 2);
			} else if (karama == who) {
				CHECK(cost == (base + 1) / 2);
				karama.clear();
			} else {
				CHECK(cost == base);
			}
		}
	}
	CHECK(halfPrice > 0);
}

TEST_CASE("a human Emperor can give spice to their ally") {
	int gifts = 0;
	for (unsigned int seed = 1; seed <= 20; ++seed) {
		CAPTURE(seed);
		Game g(6, seed, true);
		g.setInteractionAdapter(std::make_unique<Willing>());   // gives everything
		g.setHumanSeats({false, false, false, true, false, false});   // Emperor
		Alliances al;
		for (const json& e : runEvents(g)) {
			al.see(e);
			const std::string msg = e.value("message", "");
			if (e["type"] == "FACTION_ABILITY_USED" && msg.find("Emperor gives their ally ") == 0) {
				++gifts;
				CHECK(detail(e, "ally") == al.of("Emperor"));
			}
		}
	}
	CHECK(gifts > 0);
}

} // TEST_SUITE
