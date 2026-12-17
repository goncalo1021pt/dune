// Paced sessions (#152): the engine stops after every event (DUNE_BEAT), so a
// host can show each one. The game itself must be the same as an unpaced one.

#include "doctest/doctest.h"
#include "ffi/dune_c_api.h"

#include <nlohmann/json.hpp>

#include <string>
#include <vector>

using json = nlohmann::json;

namespace {

std::string take(char* p) {
	std::string s = p ? p : "";
	dune_free(p);
	return s;
}

struct Played {
	std::vector<std::string> events;
	std::string snapshot;
	int beats = 0;
};

// Plays a game, declining everything, and checks that each beat has one event.
Played play(const json& config) {
	dune_session_t* s = dune_session_create_config(config.dump().c_str());
	REQUIRE(s != nullptr);
	Played out;
	auto drain = [&] {
		int n = 0;
		char* ev = nullptr;
		while (dune_session_poll_event(s, &ev) == DUNE_OK) {
			out.events.push_back(take(ev));
			++n;
		}
		return n;
	};
	int rc = dune_session_step(s);
	while (rc == DUNE_BEAT || rc == DUNE_PENDING) {
		const int n = drain();
		if (rc == DUNE_BEAT) {
			++out.beats;
			CHECK(n == 1);
			rc = dune_session_step(s);
			continue;
		}
		char* text = nullptr;
		REQUIRE(dune_session_get_pending_decision(s, &text) == DUNE_OK);
		const json req = json::parse(take(text));
		std::string value = "n";
		if (req["kind"] == "int") value = std::to_string(req["int_min"].get<int>());
		if (req["kind"] == "select") value = req.value("allow_none", false) ? "" : req["options"][0].get<std::string>();
		rc = dune_session_submit_decision(s, json{{"value", value}}.dump().c_str());
	}
	CHECK(rc == DUNE_DONE);
	drain();
	char* snap = nullptr;
	REQUIRE(dune_session_get_snapshot(s, &snap) == DUNE_OK);
	out.snapshot = take(snap);
	dune_session_destroy(s);
	return out;
}

json config(unsigned int mask, bool paced) {
	return {{"seed", 42}, {"players", 6}, {"interactive", true}, {"human_mask", mask}, {"paced", paced}};
}

} // namespace

TEST_SUITE("PacedSession") {

TEST_CASE("a paced game is the same game, one event at a time") {
	for (unsigned int mask : {0u, 1u << 2, 63u}) {
		CAPTURE(mask);
		const Played fast = play(config(mask, false));
		const Played paced = play(config(mask, true));
		CHECK(fast.beats == 0);
		CHECK(paced.beats == static_cast<int>(paced.events.size()));
		CHECK(paced.events == fast.events);
		CHECK(paced.snapshot == fast.snapshot);
	}
}

TEST_CASE("the snapshot at a beat is that moment, not a later one") {
	dune_session_t* s = dune_session_create_config(config(0, true).dump().c_str());
	REQUIRE(s != nullptr);
	std::vector<std::string> phases;
	while (dune_session_step(s) == DUNE_BEAT) {
		char* text = nullptr;
		REQUIRE(dune_session_poll_event(s, &text) == DUNE_OK);
		const json ev = json::parse(take(text));
		REQUIRE(dune_session_get_snapshot(s, &text) == DUNE_OK);
		const json game = json::parse(take(text))["game"];
		CHECK(game["turn"] == ev["turn"]);
		if (ev["type"] == "PHASE_STARTED") {
			CHECK(game["phase"] == ev["phase"]);
			if (ev["turn"] == 1) phases.push_back(ev["message"]);
		}
	}
	CHECK(phases == std::vector<std::string>{"Storm", "Spice Blow", "CHOAM Charity", "Bidding", "Revival",
		"Shipment and Movement", "Battle", "Spice Collection", "Mentat Pause"});
	dune_session_destroy(s);
}

TEST_CASE("forces arrive on the board with their own announcement, before any reaction") {
	char* text = nullptr;
	REQUIRE(dune_rules_catalog(&text) == DUNE_OK);
	json c = config(0, true);
	c["rules"] = json::parse(take(text))["presets"]["advanced"];   // with Bene Gesserit advisors
	int seen = 0;
	for (unsigned int seed = 1; seed <= 5; ++seed) {
		c["seed"] = seed;
		dune_session_t* s = dune_session_create_config(c.dump().c_str());
		REQUIRE(s != nullptr);
		auto forcesIn = [](const json& snap, const std::string& faction, const std::string& where) {
			int n = 0;
			for (const json& t : snap["map"]["territories"]) {
				if (t["name"] != where) continue;
				for (const json& u : t["units"]) {
					if (snap["players"][u["faction_index"].get<size_t>()]["faction_name"] == faction) {
						n += u["normal"].get<int>() + u["elite"].get<int>();
					}
				}
			}
			return n;
		};
		json before;
		while (dune_session_step(s) == DUNE_BEAT) {
			REQUIRE(dune_session_poll_event(s, &text) == DUNE_OK);
			const json ev = json::parse(take(text));
			REQUIRE(dune_session_get_snapshot(s, &text) == DUNE_OK);
			const json now = json::parse(take(text));
			const std::string message = ev["message"];
			const bool arrival = (ev["type"] == "UNITS_SHIPPED" && message.find("back to reserves") == std::string::npos) ||
				ev["type"] == "UNITS_MOVED";
			if (arrival) {
				CAPTURE(message);
				CHECK(forcesIn(now, ev["player_faction"], ev["territory"]) > forcesIn(before, ev["player_faction"], ev["territory"]));
				++seen;
			}
			before = now;
		}
		dune_session_destroy(s);
	}
	CHECK(seen > 50);
}

TEST_CASE("a paced session can be destroyed at a beat") {
	dune_session_t* s = dune_session_create_config(config(0, true).dump().c_str());
	REQUIRE(s != nullptr);
	for (int i = 0; i < 25; ++i) REQUIRE(dune_session_step(s) == DUNE_BEAT);
	dune_session_destroy(s);   // must not hang
}

}
