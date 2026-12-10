#pragma once

#include "phase.hpp"

/**
 * RevivalPhase: Destroyed units are revived
 * 
 * Rules:
 * - Each faction can revive up to 3 units per turn
 * - First revives are free (depends on faction modifier)
 * - Additional revives cost 2 spice each
 * - A player with no leader left to fight may revive one per turn (#118)
 */
class RevivalPhase : public Phase {
public:
	void execute(PhaseContext& ctx) override;

	// The `revival.leader` option for not reviving a leader this turn.
	static constexpr const char* kNoLeaderRevival = "Don't revive a leader";

private:
	void reviveLeader(PhaseContext& ctx, int playerIdx);
};
