#pragma once
#include "factions/faction_ability.hpp"
#include "leader.hpp"
#include <vector>

class HarkonnenAbility : public FactionAbility {
public:
	std::string getFactionName() const override;

	// --- Revival Phase hooks ---
	int getFreeRevivalsPerTurn() const override;   // 2 (rulebook player sheet)

	// --- Bidding Phase hooks ---
	int getMaxTreacheryCards() const override;
	int getStartingTreacheryCardCount() const override;
	void onCardWonAtAuction(PhaseContext& ctx) override;

	// --- Traitor hooks ---
	bool keepsAllTraitorCards() const override;

	// --- Battle Phase hooks ---
	// Called after Harkonnen wins a battle to capture a leader
	void onBattleWon(PhaseContext& ctx, int opponentIndex, const std::string& territory) override;
	
	// --- Initialization ---
	void setupAtStart(Player* player) override;
	void placeStartingForces(PhaseContext& ctx) override;

	// --- Captured leaders ---
	// Each may fight for the Harkonnen once, then goes home; all go home when
	// the Harkonnen have no leader of their own left (rulebook).
	const std::vector<Leader>& getCapturedLeaders() const;
	void addCapturedLeader(const Leader& leader);
	// Marks a captured leader as fighting here for the Harkonnen.
	void fieldCapturedLeader(const std::string& name, const std::string& territory);
	// A captured leader dies: into its owner's Tanks, face down if the
	// Harkonnen killed it in secret. False if not captured.
	bool killCapturedLeader(PhaseContext& ctx, const std::string& name, bool inSecret = false);
	// After a battle: sends home the leaders that must go.
	void returnCapturedLeaders(PhaseContext& ctx);
	// Start of a turn: they may fight anywhere again.
	void resetCapturedLeaders();

private:
	std::vector<Leader> capturedLeaders;
};


