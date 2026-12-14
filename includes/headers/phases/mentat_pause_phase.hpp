#pragma once

#include "phase.hpp"

#include <vector>

class GameMap;

/**
 * MentatPausePhase: End-of-turn reflection and victory check
 * 
 * Responsibilities:
 * - Check victory conditions (3+ cities controlled)
 * - Allow players to review game state
 * - Prepare for next turn
 * 
 * Victory: a faction without an ally wins with 3 strongholds; two allies
 * pool their strongholds and win together with 4 (#73). The Bene Gesserit
 * win alone instead if they predicted a winner (alone or as an ally) on
 * this turn.
 */
class MentatPausePhase : public Phase {
private:
	bool checkVictory(PhaseContext& ctx);
	int countCitiesControlled(PhaseContext& ctx, int factionIndex);

public:
	void execute(PhaseContext& ctx) override;

	// The winners this Mentat Pause, by player index, ignoring the Bene
	// Gesserit prediction: a faction without an ally holding 3 strongholds,
	// or an alliance holding 4 between them. Empty when nobody wins.
	// contestedDontCount: a stronghold shared with an enemy counts for nobody
	// (table rule, #124).
	static std::vector<int> winningSide(const GameMap& map, int playerCount, int allianceStrongholds = 4,
		bool contestedDontCount = false);
};
