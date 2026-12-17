#pragma once

#include "phase.hpp"
#include "phases/ai_strategy.hpp"
#include <map>
#include <map.hpp>
#include <leader.hpp>

class BattlePhase : public Phase {
	public:
		BattlePhase();
		~BattlePhase() override = default;

		void execute(PhaseContext& ctx) override;

		// Whether players a and b can fight in this territory: both have
		// forces there that are out of the storm and not split by it (#119).
		static bool canBattle(const GameMap& map, const std::string& territoryName, int a, int b,
			int stormSector);

	private:
		struct BattleOutcomeInputs {
			int attackerIdx = -1;
			int defenderIdx = -1;
			std::string territoryName;
			int winnerIdx = -1;
			int loserIdx = -1;
			bool winnerIsAttacker = true;
			bool isTie = false;
			int attackerUnits = 0;
			int defenderUnits = 0;
			int normalUnits = 0;
			int eliteUnits = 0;
			int defNormalUnits = 0;
			int defEliteUnits = 0;
			int unitStrength = 0;
			int defUnitStrength = 0;
			int attackerEliteStrength = 1;
			int defenderEliteStrength = 1;
			// For the BATTLE_RESOLVED details.
			int attackerValue = 0;
			int defenderValue = 0;
			// Advanced combat (#123): forces each side committed (the winner
			// loses exactly these).
			int attackerCommitted = 0;
			int defenderCommitted = 0;
			bool attackerLeaderKilled = false;
			bool defenderLeaderKilled = false;
		};

		// Main battle resolution for a contested territory
		void resolveBattle(PhaseContext& ctx, int attackerIdx, const std::string& territoryName);
		// One battle between the aggressor and one defender.
		void resolveDuel(PhaseContext& ctx, int attackerIdx, int defenderIdx, const std::string& territoryName);
		void applyBattleOutcome(PhaseContext& ctx, const BattleOutcomeInputs& input);
		
		// Get player's battle wheel choice (0 to max units)
		int getBattleWheelChoice(PhaseContext& ctx, int playerIndex, int maxUnits,
		                         const std::string& territoryName = "", int eliteStrength = 2);
		
		// What an AI seat knows of the current duel when it makes its plan.
		struct AiDuel {
			int foe = -1;
			bool attacks = false;
			int leader = -1;   // strength of the leader it plays; -1 = not chosen yet
			bool hasWeapon = false;
			bool hasDefense = false;
		};
		std::map<int, AiDuel> aiDuel;
		AiStrategy::Plan aiPlan(PhaseContext& ctx, int playerIndex, const std::string& territoryName);

		// The plan sheet (#153) waiting for the next question of a battle plan.
		std::string planSheet;

		// Advanced combat (#123): the spice each player put in their plan this
		// battle, set by getBattleWheelChoice.
		std::map<int, int> planSpice;
		// ... and the strength they dialled, in half points.
		std::map<int, int> planHalves;
		// The strength that counts: what was dialled (advanced combat), never
		// more than the committed forces are worth.
		int dialedHalves(const PhaseContext& ctx, int playerIdx, int units, int normalAvailable,
		                 int eliteAvailable, int eliteStrength);
		// Strength of `units` committed forces, in half points: each force
		// counts fully when supported by 1 spice (always for the Fremen, and
		// without advanced combat), half otherwise. Elites are committed and
		// supported first.
		int strengthHalves(const PhaseContext& ctx, int playerIdx, int units, int normalAvailable,
		                   int eliteAvailable, int eliteStrength);
		// The advanced-combat plan: spice to support forces (battle.spice),
		// then the strength in half points (battle.dial, context half_steps).
		// Returns the forces committed.
		int advancedWheelChoice(PhaseContext& ctx, int playerIndex, int maxUnits,
		                        const std::string& territoryName, int eliteStrength);
		// Fewest forces whose strength reaches `halves`.
		int unitsForHalves(const PhaseContext& ctx, int playerIdx, int halves, int normalAvailable,
		                   int eliteAvailable, int eliteStrength);

		// Calculate actual unit strength (elite units count as 2x)
		int calculateUnitStrength(int commitUnits, int normalAvailable, int eliteAvailable, int eliteStrength = 2);
		
		// Convert strength value to unit count (inverse of calculateUnitStrength)
		int convertStrengthToUnitCount(int desiredStrength, int normalAvailable, int eliteAvailable, int eliteStrength = 2);
		
		// Ask player how many elite units survive based on remaining strength
		// Returns casualties as (normalKilled, eliteKilled)
		std::pair<int, int> askCasualtyDistribution(PhaseContext& ctx, int playerIndex, int remainingStrength,
		                                             int normalAvailable, int eliteAvailable, int eliteStrength = 2);

};
