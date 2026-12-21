// dune_c_api.cpp — implementation of the v1 C ABI exposed by libdune.so.
//
// Every function body is wrapped in try/catch — exceptions must not cross
// the C boundary. On unexpected throw we return DUNE_ERR_INTERNAL and the
// session is left in whatever state the throw occurred in (caller's safest
// move is then to destroy the session).
//
// String returns are heap-allocated via new char[]; freed by dune_free.

#include "ffi/dune_c_api.h"
#include "ffi/snapshot_builder.hpp"
#include "ffi/decision_serialization.hpp"
#include "ffi/ffi_async_adapter.hpp"
#include "events/event_serialization.hpp"
#include "events/game_event_bus.hpp"
#include "game.hpp"
#include "rules.hpp"

#include <nlohmann/json.hpp>

#include <cstring>
#include <deque>
#include <exception>
#include <memory>
#include <string>
#include <vector>
#include <mutex>
#include <new>
#include <thread>

namespace {

// Heap-allocate a copy of `s` so the caller can dune_free it. Uses operator
// new[] for symmetry with operator delete[] in dune_free. Returns nullptr
// on allocation failure (rare; we still return DUNE_OK because the call
// itself succeeded — callers should null-check anyway).
char* duplicateForCaller(const std::string& s) noexcept {
	try {
		char* buf = new char[s.size() + 1];
		std::memcpy(buf, s.data(), s.size());
		buf[s.size()] = '\0';
		return buf;
	} catch (const std::bad_alloc&) {
		return nullptr;
	}
}

} // namespace

// The session struct is defined here — opaque to the caller. Holding the
// engine alongside its bus subscription so events emitted during run_to_end
// land in event_queue_ and can be drained by poll_event later.
//
// v2 fields (interactive sessions only): channel + worker thread. AI-mode
// sessions leave them at default-constructed values and never spawn a worker.
struct dune_session {
	std::unique_ptr<Game> game;
	std::deque<GameEvent> event_queue;
	std::mutex queue_mutex;  // protects event_queue against the bus callback
	GameEventBus::SubscriptionId subscription_id = 0;
	bool ran_to_end = false;

	// v2: interactive plumbing.
	bool interactive = false;
	FFIAsync::DecisionChannel channel;  // shared sync state
	std::thread worker;
};

namespace {

// Worker-thread entry point. Runs Game::runGame; catches SessionCancelled
// (host called destroy mid-decision) and any other exception so the thread
// always exits cleanly. The final state transition (Done/Error) wakes any
// host thread parked in step()/submit_decision().
void worker_main(dune_session* s) {
	try {
		s->game->runGame();
	} catch (const FFIAsync::SessionCancelled&) {
		// Cooperative cancel — expected on destroy.
		std::lock_guard<std::mutex> lock(s->channel.mu);
		s->channel.state = FFIAsync::SessionState::Done;
		s->channel.cv.notify_all();
		return;
	} catch (...) {
		std::lock_guard<std::mutex> lock(s->channel.mu);
		s->channel.state = FFIAsync::SessionState::Error;
		s->channel.cv.notify_all();
		return;
	}
	std::lock_guard<std::mutex> lock(s->channel.mu);
	s->channel.state = FFIAsync::SessionState::Done;
	s->channel.cv.notify_all();
}

// Translate the channel's terminal/stable state to a v2 ABI return code.
// MUST be called with channel.mu held.
int stableStateToReturnCode(FFIAsync::SessionState state) {
	switch (state) {
		case FFIAsync::SessionState::AwaitingDecision: return DUNE_PENDING;
		case FFIAsync::SessionState::AtBeat:           return DUNE_BEAT;
		case FFIAsync::SessionState::Done:             return DUNE_DONE;
		case FFIAsync::SessionState::Error:            return DUNE_ERR_INTERNAL;
		default:                                       return DUNE_ERR_INTERNAL;
	}
}

} // namespace

extern "C" {

const char* dune_api_version(void) {
	return "1.4";
}

const char* dune_api_build_info(void) {
	return "compiler=g++ std=c++17 schema_version=1 ffi_version=1.3";
}

namespace {

dune_session_t* createRunSession(unsigned int seed, int num_players, const GameFeatureSettings& rules,
		const std::vector<std::string>& factions = {}) {
	if (num_players < 2 || num_players > 6) return nullptr;
	try {
		auto session = std::make_unique<dune_session>();
		// Non-interactive (AI) mode: the host calls run_to_end.
		session->game = std::make_unique<Game>(num_players, seed, /*interactive=*/false, rules, factions);

		// Subscribe to the engine's event bus. The callback runs on the same
		// thread that called publish() (i.e., the run_to_end caller's thread
		// in v1). Lock-then-push is cheap, and decouples bus-emit cadence
		// from poll_event cadence.
		dune_session* raw = session.get();
		raw->subscription_id = raw->game->getEventBus().subscribe(
			[raw](const GameEvent& e) {
				std::lock_guard<std::mutex> lock(raw->queue_mutex);
				raw->event_queue.push_back(e);
			});

		return session.release();
	} catch (...) {
		return nullptr;
	}
}

} // namespace

dune_session_t* dune_session_create(unsigned int seed, int num_players) {
	return createRunSession(seed, num_players, defaultFeatureSettings());
}

void dune_session_destroy(dune_session_t* session) {
	if (!session) return;

	// Interactive sessions: cooperatively signal the worker and join.
	// If the worker is parked inside FFIAsyncAdapter::requestDecision, the
	// cancel flag wakes it and the adapter throws SessionCancelled, which
	// worker_main catches. If the engine is between two decisions, the
	// flag is observed at the next requestDecision.
	if (session->worker.joinable()) {
		{
			std::lock_guard<std::mutex> lock(session->channel.mu);
			session->channel.cancelRequested = true;
		}
		session->channel.cv.notify_all();
		try {
			session->worker.join();
		} catch (...) {
			// best-effort: leave the thread dangling rather than throwing
			// from destroy. Should be impossible in practice.
		}
	}

	try {
		// Unsubscribe before tearing down the game so a late publish doesn't
		// reach a moved-from queue. Subscriptions outlive the bus only if
		// the bus is still alive — game owns the bus, so order matters.
		if (session->subscription_id != 0 && session->game) {
			session->game->getEventBus().unsubscribe(session->subscription_id);
		}
	} catch (...) {
		// best-effort teardown
	}
	delete session;
}

int dune_session_run_to_end(dune_session_t* session) {
	if (!session || !session->game) return DUNE_ERR_ARG;
	// run_to_end is the v1 AI-mode entry point. Interactive sessions must
	// drive via step()/submit_decision() — calling run_to_end on them
	// would hang the host thread inside the adapter.
	if (session->interactive) return DUNE_ERR_STATE;
	if (session->ran_to_end) return DUNE_DONE;
	try {
		session->game->runGame();
		session->ran_to_end = true;
		return DUNE_DONE;
	} catch (...) {
		return DUNE_ERR_INTERNAL;
	}
}

int dune_session_get_snapshot(dune_session_t* session, char** out_json) {
	if (!session || !session->game || !out_json) return DUNE_ERR_ARG;
	try {
		std::string json = SnapshotBuilder::buildSnapshotJson(*session->game);
		*out_json = duplicateForCaller(json);
		return *out_json ? DUNE_OK : DUNE_ERR_INTERNAL;
	} catch (...) {
		return DUNE_ERR_INTERNAL;
	}
}

int dune_session_poll_event(dune_session_t* session, char** out_json) {
	if (!session || !out_json) return DUNE_ERR_ARG;
	try {
		GameEvent next;
		{
			std::lock_guard<std::mutex> lock(session->queue_mutex);
			if (session->event_queue.empty()) return DUNE_NO_EVENT;
			next = std::move(session->event_queue.front());
			session->event_queue.pop_front();
		}
		std::string json = EventSerialization::toJson(next.event);
		*out_json = duplicateForCaller(json);
		return *out_json ? DUNE_OK : DUNE_ERR_INTERNAL;
	} catch (...) {
		return DUNE_ERR_INTERNAL;
	}
}

void dune_free(char* p) {
	delete[] p;
}

/* ---- v2: interactive session (PR 4b) ------------------------------ */

namespace {

// Shared by create_interactive (every seat human) and create_seats (#53).
// `seats` empty = every seat human; otherwise seats[i] = player i is human.
dune_session_t* createInteractiveSession(unsigned int seed, int num_players,
		const std::vector<bool>& seats, const GameFeatureSettings& rules = defaultFeatureSettings(),
		const std::vector<std::string>& factions = {}, bool paced = false, bool openReactions = false) {
	if (num_players < 2 || num_players > 6) return nullptr;
	try {
		auto session = std::make_unique<dune_session>();
		session->interactive = true;

		// Construct the game in interactive mode. The constructor wires up
		// a TtyAdapter; we immediately replace it with FFIAsyncAdapter that
		// shares the session's DecisionChannel. Replacement must happen
		// before initializeGame() / runGame() is called so starting-force
		// placement (Fremen, etc.) sees the right adapter.
		session->game = std::make_unique<Game>(num_players, seed, /*interactive=*/true, rules, factions);
		session->game->setInteractionAdapter(
			std::make_unique<FFIAsync::FFIAsyncAdapter>(&session->channel));
		if (!seats.empty()) session->game->setHumanSeats(seats);
		session->game->setOpenReactions(openReactions);

		dune_session* raw = session.get();
		raw->subscription_id = raw->game->getEventBus().subscribe(
			[raw, paced](const GameEvent& e) {
				{
					std::lock_guard<std::mutex> lock(raw->queue_mutex);
					raw->event_queue.push_back(e);
				}
				if (paced) FFIAsync::waitAtBeat(raw->channel);
			});

		return session.release();
	} catch (...) {
		return nullptr;
	}
}

} // namespace

dune_session_t* dune_session_create_interactive(unsigned int seed, int num_players) {
	return createInteractiveSession(seed, num_players, {});
}

dune_session_t* dune_session_create_seats(unsigned int seed, int num_players,
		unsigned int human_mask) {
	if (num_players < 2 || num_players > 6) return nullptr;
	std::vector<bool> seats(static_cast<size_t>(num_players), false);
	for (int i = 0; i < num_players; ++i) seats[static_cast<size_t>(i)] = (human_mask >> i) & 1u;
	return createInteractiveSession(seed, num_players, seats);
}

dune_session_t* dune_session_create_config(const char* config_json) {
	if (!config_json) return nullptr;
	try {
		const nlohmann::json c = nlohmann::json::parse(config_json);
		if (!c.is_object()) return nullptr;
		const unsigned int seed = c.value("seed", 0u);
		std::vector<std::string> factions;
		if (c.contains("factions")) factions = c["factions"].get<std::vector<std::string>>();
		const int players = c.value("players", factions.empty() ? 6 : static_cast<int>(factions.size()));
		if (players < 2 || players > 6) return nullptr;
		if (!factions.empty() && static_cast<int>(factions.size()) != players) return nullptr;
		GameFeatureSettings rules = defaultFeatureSettings();
		if (c.contains("rules")) rules = Rules::fromJson(c["rules"].dump());
		if (!c.value("interactive", false)) return createRunSession(seed, players, rules, factions);
		std::vector<bool> seats;
		if (c.contains("human_mask")) {
			const unsigned int mask = c["human_mask"].get<unsigned int>();
			seats.assign(static_cast<size_t>(players), false);
			for (int i = 0; i < players; ++i) seats[static_cast<size_t>(i)] = (mask >> i) & 1u;
		}
		return createInteractiveSession(seed, players, seats, rules, factions, c.value("paced", false),
			c.value("open_reactions", false));
	} catch (...) {
		return nullptr;
	}
}

int dune_rules_catalog(char** out_json) {
	if (!out_json) return DUNE_ERR_ARG;
	try {
		*out_json = duplicateForCaller(Rules::catalogJson());
		return *out_json ? DUNE_OK : DUNE_ERR_INTERNAL;
	} catch (...) {
		return DUNE_ERR_INTERNAL;
	}
}

int dune_session_step(dune_session_t* session) {
	if (!session || !session->game) return DUNE_ERR_ARG;
	if (!session->interactive) return DUNE_ERR_STATE;

	try {
		std::unique_lock<std::mutex> lock(session->channel.mu);

		// Refuse step() while a decision is pending — host must submit first.
		if (session->channel.state == FFIAsync::SessionState::AwaitingDecision) {
			return DUNE_ERR_STATE;
		}
		if (session->channel.state == FFIAsync::SessionState::Done) {
			return DUNE_DONE;
		}
		if (session->channel.state == FFIAsync::SessionState::Error) {
			return DUNE_ERR_INTERNAL;
		}

		// Paced: let the worker go on from the event it stopped after.
		if (session->channel.state == FFIAsync::SessionState::AtBeat) {
			session->channel.state = FFIAsync::SessionState::Running;
			session->channel.cv.notify_all();
		}

		// Idle: spawn the worker on first step(). Transition to Running so
		// the worker's first state observation is consistent.
		if (session->channel.state == FFIAsync::SessionState::Idle) {
			session->channel.state = FFIAsync::SessionState::Running;
			lock.unlock();
			session->worker = std::thread(worker_main, session);
			lock.lock();
		}

		// Wait for transition out of Running.
		session->channel.cv.wait(lock, [&] {
			return session->channel.state != FFIAsync::SessionState::Running;
		});

		return stableStateToReturnCode(session->channel.state);
	} catch (...) {
		return DUNE_ERR_INTERNAL;
	}
}

int dune_session_get_pending_decision(dune_session_t* session, char** out_json) {
	if (!session || !session->game || !out_json) return DUNE_ERR_ARG;
	if (!session->interactive) return DUNE_ERR_STATE;

	try {
		std::lock_guard<std::mutex> lock(session->channel.mu);
		if (session->channel.state != FFIAsync::SessionState::AwaitingDecision) {
			return DUNE_ERR_STATE;
		}
		std::string json = DecisionSerialization::requestToJson(session->channel.pendingRequest);
		*out_json = duplicateForCaller(json);
		return *out_json ? DUNE_OK : DUNE_ERR_INTERNAL;
	} catch (...) {
		return DUNE_ERR_INTERNAL;
	}
}

int dune_session_submit_decision(dune_session_t* session, const char* in_json) {
	if (!session || !session->game || !in_json) return DUNE_ERR_ARG;
	if (!session->interactive) return DUNE_ERR_STATE;

	try {
		// Parse outside the lock — failure should not transition state.
		auto resp = DecisionSerialization::parseSubmitJson(in_json);
		if (!resp.has_value()) return DUNE_ERR_ARG;

		std::unique_lock<std::mutex> lock(session->channel.mu);
		if (session->channel.state != FFIAsync::SessionState::AwaitingDecision) {
			return DUNE_ERR_STATE;
		}

		// Hand the response to the worker and unblock it. The worker's
		// FFIAsyncAdapter::requestDecision will move-from this slot.
		session->channel.pendingResponse = std::move(resp.value());
		session->channel.state = FFIAsync::SessionState::Running;
		session->channel.cv.notify_all();

		// Wait for the next stable state (next decision, completion, or error).
		session->channel.cv.wait(lock, [&] {
			return session->channel.state != FFIAsync::SessionState::Running;
		});

		return stableStateToReturnCode(session->channel.state);
	} catch (...) {
		return DUNE_ERR_INTERNAL;
	}
}

} // extern "C"
