// Helpers for a chain of questions to one human seat, where every question
// after the first may go back to the previous one (#103).
#pragma once

#include "interaction/interaction_adapter.hpp"
#include "phases/phase_context.hpp"

#include <algorithm>
#include <string>

namespace QuestionChain {

inline DecisionRequest question(int actor, const std::string& kind, const std::string& topic,
	const std::string& prompt, bool allowBack) {
	DecisionRequest req;
	req.kind = kind;
	req.actor_index = actor;
	req.topic = topic;
	req.prompt = prompt;
	req.allow_back = allowBack;
	return req;
}

// Asks it and returns the answer (a number within its range, or one of the
// options). An answer that isn't legal counts as kDecisionBack, or as "" on a
// first question.
inline std::string ask(const PhaseContext& ctx, const DecisionRequest& req) {
	auto resp = ctx.adapterFor(req.actor_index)->requestDecision(req);
	const std::string fallback = req.allow_back ? kDecisionBack : "";
	if (!resp || !resp->valid) return fallback;
	const std::string& a = resp->payload_json;
	if (req.allow_back && a == kDecisionBack) return a;
	if (req.kind == "int") {
		try {
			return std::to_string(std::clamp(std::stoi(a), req.int_min, req.int_max));
		} catch (...) {
			return fallback;
		}
	}
	return std::find(req.options.begin(), req.options.end(), a) != req.options.end() ? a : fallback;
}

} // namespace QuestionChain
