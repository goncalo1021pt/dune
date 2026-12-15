// Human seats that pass on everything but alliances: nobody takes strongholds,
// so the game goes to the turn limit. For testing how it ends there.
#pragma once

#include "interaction/interaction_adapter.hpp"

#include <optional>
#include <string>

struct PassivePlayers : IInteractionAdapter {
	std::optional<DecisionResponse> requestDecision(const DecisionRequest& req) override {
		DecisionResponse r;
		r.correlation_id = req.correlation_id;
		if (req.kind == "yn") r.payload_json = req.topic == "nexus.accept" ? "y" : "n";
		else if (req.kind == "int") r.payload_json = std::to_string(req.int_min);
		else if (req.topic == "nexus.propose") r.payload_json = req.options.front();
		else r.payload_json = req.allow_none || req.options.empty() ? "" : req.options.front();
		return r;
	}
};
