#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

// Decision request issued by the engine when a player choice is needed.
//
// PR 4c: only primitive kinds remain. The engine drives multi-step flows
// (deployment, movement) by issuing sequences of these primitives — no
// adapter has to know about the compound shape any more.
struct DecisionRequest {
	uint64_t correlation_id = 0;
	std::string kind;          // "yn", "int", "select"
	int actor_index = -1;      // player index; -1 if N/A

	// Machine-readable tag for what is being asked, so a UI can show a
	// dedicated control instead of a generic prompt (e.g. "battle.leader",
	// "battle.dial"). Empty when there's no special UI. See snapshot_schema.md.
	std::string topic;

	// Facts about the question a UI can use without parsing the prompt, e.g.
	// {"territory": "Arrakeen"} for a sector choice, {"from": ..., "to": ...}
	// for a movement count. Keys per topic: see snapshot_schema.md.
	std::map<std::string, std::string> context;

	// Human-readable prompt shown to the player.
	std::string prompt;

	// For "select" kind: ordered list of choices.
	std::vector<std::string> options;
	// For "select": whether choosing nothing (empty value) is legal.
	bool allow_none = false;

	// Whether the answer kDecisionBack is legal: it goes back to the previous
	// question of a multi-step action (shipping, moving) instead of answering.
	bool allow_back = false;

	// For "int" kind: inclusive range.
	int int_min = 0;
	int int_max = 0;
};

// The answer that means "back to the previous question" (when allow_back).
inline constexpr const char* kDecisionBack = "<back>";

// Response from the adapter (sync) or from the FFI host (async).
// payload_json carries the chosen value, by kind:
//   "yn"     -> "y" or "n"
//   "int"    -> decimal integer as string, e.g. "5"
//   "select" -> chosen option string, or "" if allow_none and the player skips
struct DecisionResponse {
	uint64_t correlation_id = 0;
	std::string payload_json;
	bool valid = true;
};

// IInteractionAdapter: contract between the engine and any client that drives decisions.
//
// Sync (TtyAdapter, PR 2): reads from stdin, returns immediately.
// Async (Godot/FFI adapter, PR 4): returns std::nullopt to signal "yield — host will
//   call dune_session_submit_decision() before the next step".
class IInteractionAdapter {
public:
	virtual ~IInteractionAdapter() = default;

	virtual std::optional<DecisionResponse> requestDecision(const DecisionRequest& req) = 0;
};
