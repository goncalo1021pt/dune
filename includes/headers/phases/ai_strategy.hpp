#pragma once

#include <string>

struct PhaseContext;
struct territory;

// What an AI seat thinks of the board (#71, #128): how likely it is to win a
// battle, what a territory is worth to it, and how to fight. Shipping, moving
// and battle plans all ask here, so they agree with each other.
//
// It only uses what a player at the table could see: forces on the board,
// leaders, its own hand and spice. Opponents' cards and spice are guessed.
namespace AiStrategy {

// Forces of one player in one place.
struct Forces {
	int normal = 0;
	int elite = 0;
	int total() const { return normal + elite; }
};

Forces forcesIn(const PhaseContext& ctx, const std::string& territory, int player);

bool isStronghold(const territory* t);

// What an elite force of `player` is worth against `opponent` (1 or 2).
int eliteStrength(const PhaseContext& ctx, int player, int opponent);

// Chance that `me` wins a battle with `mine` and `spice` left to support them
// against `theirs` of `foe`. The attacker wins ties.
double winChance(const PhaseContext& ctx, int me, Forces mine, int spice, int foe, Forces theirs,
	bool iAttack, const std::string& territory);

// Chance that `me`, with `mine` in the territory, still holds it after this
// turn's battles: every enemy there must be beaten.
double holdChance(const PhaseContext& ctx, int me, Forces mine, int spice, const std::string& territory);

// What holding a stronghold is worth, in spice: more when it wins the game
// for the AI's side, or stops another side from winning.
double strongholdValue(const PhaseContext& ctx, int me, const std::string& territory);

// What one spice, and one force, is worth: less as the game runs out.
double spiceWorth(const PhaseContext& ctx);
double forceWorth(const PhaseContext& ctx);

// Chance that the next storm hits forces left in this sector of a territory.
double stormRisk(const PhaseContext& ctx, const territory& t, int sector, int player);
// The safe sector of a territory least likely to be hit, or -1.
int safestSector(const PhaseContext& ctx, const territory& t, int player);

// A battle plan: how many forces to dial, and the spice to support them.
struct Plan {
	int units = 0;
	int spice = 0;
};

// The plan with the best outcome for `me` against `foe`. `leader` is the
// strength of the leader played, -1 for none yet chosen (Atreides prescience
// may ask for the dial first).
Plan bestPlan(PhaseContext& ctx, int me, int foe, bool iAttack, const std::string& territory,
	int leader, bool hasWeapon, bool hasDefense);

} // namespace AiStrategy
