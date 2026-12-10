#pragma once
#include "factions/faction_ability.hpp"

class AtreidesAbility : public FactionAbility {
public:
	std::string getFactionName() const override;

	// --- Initialization ---
	void setupAtStart(Player* player) override;
	void placeStartingForces(PhaseContext& ctx) override;

	// --- Revival Phase hooks ---
	int getFreeRevivalsPerTurn() const override;

	// --- Bidding / Movement prescience hooks ---

	// --- Kwisatz Haderach (advanced, #94) ---
	// The Atreides secretly count the forces they lose in battles; from 7 on
	// the Kwisatz Haderach is active for the rest of the game. It adds 2 to
	// the leader or Cheap Hero it accompanies, in one territory per turn;
	// that leader can't turn traitor; only a Lasgun/Shield explosion kills it,
	// and then it is revived like a leader.
	static constexpr int kKwisatzHaderachLosses = 7;
	static constexpr int kKwisatzHaderachStrength = 2;
	static constexpr const char* kKwisatzHaderachName = "Kwisatz Haderach";
	// Adds forces lost in a battle; true when this makes it active.
	bool addBattleLosses(int n);
	int battleLosses() const { return khLosses; }
	bool khActive() const { return khIsActive; }
	bool khAlive() const { return khIsAlive; }
	// Active, alive, and not used in another territory this turn.
	bool khAvailable(int turn, const std::string& territory) const;
	void khUse(int turn, const std::string& territory);
	void khKill() { khIsAlive = false; }
	void khRevive() { khIsAlive = true; }

private:
	int khLosses = 0;
	bool khIsActive = false;
	bool khIsAlive = true;
	int khUsedTurn = -1;
	std::string khUsedTerritory;
};
