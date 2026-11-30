// Per-seat human/AI control (#53).
//
// A Game can mark which seats are human (Game::setHumanSeats). Decision
// sites ask PhaseContext::adapterFor(player) instead of testing the adapter
// directly, so only human seats are ever asked; every other seat takes the
// AI branch, exactly as in an AI-only game.

#include "doctest/doctest.h"
#include "events/event_recorder.hpp"
#include "game.hpp"
#include "interaction/interaction_adapter.hpp"

#include <memory>
#include <string>
#include <vector>

namespace {

// Answers every question with a simple legal default and records who was
// asked: yn -> "n", int -> minimum, select -> skip if allowed else first.
struct AnsweringAdapter : IInteractionAdapter {
	std::vector<int>* actors;
	std::vector<std::string>* prompts;
	AnsweringAdapter(std::vector<int>* out, std::vector<std::string>* promptsOut = nullptr)
		: actors(out), prompts(promptsOut) {}

	std::optional<DecisionResponse> requestDecision(const DecisionRequest& req) override {
		actors->push_back(req.actor_index);
		if (prompts) prompts->push_back(req.prompt);
		DecisionResponse resp;
		resp.correlation_id = req.correlation_id;
		if (req.kind == "yn") {
			resp.payload_json = "n";
		} else if (req.kind == "int") {
			resp.payload_json = std::to_string(req.int_min);
		} else if (req.allow_none || req.options.empty()) {
			resp.payload_json = "";
		} else {
			resp.payload_json = req.options.front();
		}
		return resp;
	}
};

struct Run {
	std::vector<int> actors;   // actor_index of every decision asked
	std::vector<std::string> prompts;   // the matching prompts (for failure messages)
	std::string events;        // full event stream (JSON lines)
	bool ended = false;
};

// Runs a full game. `seats` empty = no setHumanSeats call (hot-seat).
Run runGame(unsigned int seed, int players, const std::vector<bool>& seats, bool interactive = true) {
	Run r;
	Game game(players, seed, interactive);
	if (interactive) {
		game.setInteractionAdapter(std::make_unique<AnsweringAdapter>(&r.actors, &r.prompts));
		if (!seats.empty()) game.setHumanSeats(seats);
	}
	EventRecorder rec;
	rec.attach(game.getEventBus());
	game.runGame();
	r.events = rec.dumpJsonLines();
	rec.detach();
	r.ended = true;
	return r;
}

std::vector<bool> onlySeat(int players, int human) {
	std::vector<bool> seats(static_cast<size_t>(players), false);
	seats[static_cast<size_t>(human)] = true;
	return seats;
}

} // namespace

TEST_SUITE("HumanSeats") {

TEST_CASE("no human seats: an interactive game plays exactly like an AI game") {
	for (unsigned int seed : {42u, 7u, 1024u}) {
		Run ai = runGame(seed, 6, {}, /*interactive=*/false);
		Run none = runGame(seed, 6, std::vector<bool>(6, false));
		CHECK(none.actors.empty());          // nobody is ever asked
		CHECK(none.events == ai.events);     // AI branches are byte-identical
	}
}

TEST_CASE("each faction alone as the human seat: only that seat is asked") {
	const std::string names[] = {"Atreides", "Harkonnen", "Fremen", "Emperor", "Spacing Guild", "Bene Gesserit"};
	for (int human = 0; human < 6; ++human) {
		CAPTURE(names[human]);
		Run r = runGame(42, 6, onlySeat(6, human));
		CHECK(r.ended);
		CHECK_FALSE(r.actors.empty());       // the human does get asked things
		for (size_t i = 0; i < r.actors.size(); ++i) {
			CAPTURE(r.prompts[i]);
			CHECK(r.actors[i] == human);     // and nobody else ever is
		}
	}
}

TEST_CASE("smaller games: the human seat works with 2 to 5 players") {
	for (int players = 2; players <= 5; ++players) {
		CAPTURE(players);
		Run r = runGame(99, players, onlySeat(players, players - 1));
		CHECK(r.ended);
		for (int a : r.actors) CHECK(a == players - 1);
	}
}

TEST_CASE("hot-seat (every seat human): every question says whose it is") {
	Run r = runGame(42, 6, {});
	CHECK(r.actors.size() > 100);
	int unattributed = 0;
	for (int a : r.actors) {
		if (a < 0 || a >= 6) ++unattributed;
	}
	CHECK(unattributed == 0);
}

TEST_CASE("setHumanSeats with all seats human matches hot-seat exactly") {
	Run hot = runGame(42, 6, {});
	Run all = runGame(42, 6, std::vector<bool>(6, true));
	CHECK(all.actors == hot.actors);
	CHECK(all.events == hot.events);
}

TEST_CASE("a mixed game is deterministic: same seed and seats, same game") {
	std::vector<bool> seats = {true, false, false, true, false, false};
	Run a = runGame(2024, 6, seats);
	Run b = runGame(2024, 6, seats);
	CHECK(a.actors == b.actors);
	CHECK(a.events == b.events);
	for (size_t i = 0; i < a.actors.size(); ++i) {
		CAPTURE(a.prompts[i]);
		CHECK((a.actors[i] == 0 || a.actors[i] == 3));
	}
}

TEST_CASE("isHumanSeat reflects the seats and the adapter") {
	Game ai(6, 42, /*interactive=*/false);
	CHECK_FALSE(ai.isHumanSeat(0));              // no adapter: nobody is human

	std::vector<int> sink;
	Game hot(6, 42, true);
	hot.setInteractionAdapter(std::make_unique<AnsweringAdapter>(&sink));
	CHECK(hot.isHumanSeat(0));                   // no seats set: everyone
	CHECK(hot.isHumanSeat(5));

	Game mixed(6, 42, true);
	mixed.setInteractionAdapter(std::make_unique<AnsweringAdapter>(&sink));
	mixed.setHumanSeats({false, true});          // shorter vector pads with AI
	CHECK_FALSE(mixed.isHumanSeat(0));
	CHECK(mixed.isHumanSeat(1));
	CHECK_FALSE(mixed.isHumanSeat(5));
	CHECK_FALSE(mixed.isHumanSeat(6));           // out of range
	CHECK_FALSE(mixed.isHumanSeat(-1));
}

} // TEST_SUITE
