#pragma once

#include "phase.hpp"
#include "settings.hpp"

class StormPhase : public Phase {
public:
	void execute(PhaseContext& ctx) override;

	// The first storm is counted from here (the board's Storm Start sector).
	static constexpr int kStormStartSector = 1;
	// True when the Fremen's Storm Deck moves the storm (their advanced
	// advantage); otherwise two random 1-3 dials do.
	static bool usesStormDeck(const PhaseContext& ctx);

	// Apply storm damage to all units in swept sectors.
	// prevSector: the sector the storm occupied BEFORE moving this turn.
	// move:       the number of sectors travelled (from the storm card).
	void applyStormDamage(PhaseContext& ctx, int prevSector, int move);

private:
	void moveStorm(int sectorsToMove, int& stormSector);
	int  drawStormCard(std::vector<int>& stormDeck, std::mt19937& rng);
	void initializeStormDeck(std::vector<int>& stormDeck, std::mt19937& rng);

};