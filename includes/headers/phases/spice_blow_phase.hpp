#pragma once

#include <string>
#include <vector>

#include "phase.hpp"

class SpiceDeck;

class SpiceBlowPhase : public Phase {
public:
	void execute(PhaseContext& ctx) override;

	// Public utilities reused by reaction-driven worm placements (Fremen
	// advanced Karama). Static so callers don't need a SpiceBlowPhase
	// instance.
	static std::vector<std::string> getDesertTerritories(const GameMap& map);
	static void resolveWormOnTerritory(const std::string& territoryName, GameMap& map, PhaseContext* ctxPtr);

	// What the top `count` cards of the Spice deck will do, one line per
	// card, by the Spice Blow's rules (Atreides prescience): "spice blow A:
	// Shai-Hulud, striking Cielago South", "the next spice blow: 8 spice in
	// Broken Land". Never the first turn (the Atreides look later).
	static std::vector<std::string> foresee(SpiceDeck& deck, int count, bool fremenPlaceWorms);
};
