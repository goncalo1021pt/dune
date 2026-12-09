#pragma once
#include "factions/faction_ability.hpp"

class FremenAbility : public FactionAbility {
public:
	std::string getFactionName() const override;

	// --- Revival Phase hooks ---
	int getFreeRevivalsPerTurn() const override;
	bool canBuyAdditionalRevivals() const override;

	// --- Movement Phase hooks ---
	int getBaseMovementRange() const override;

	// --- Shipment Phase hooks ---
	int getShipmentCost(const territory* terr, int unitCount) const override;
	std::vector<std::string> getValidDeploymentTerritories(PhaseContext& ctx) const override;

	// --- Battle Phase hooks ---
	bool requiresSpiceForFullUnitStrength() const override;

	// --- Storm/Spice Blow hooks ---
	bool survivesWorm() const override;
	bool hasReducedStormLosses() const override;
	bool canRideWorm() const override;
	bool onWormHitsTerritory(PhaseContext& ctx, const std::string& territoryName) override;

	// --- Victory ---
	// No faction won by the end of the last turn, the Fremen (or no one)
	// occupy Sietch Tabr and Habbanya Sietch, and neither Harkonnen,
	// Atreides nor Emperor occupy Tuek's Sietch. The ally wins with them.
	bool checkSpecialVictory(PhaseContext& ctx) const override;

	// --- Initialization ---
	void setupAtStart(Player* player) override;
	void placeStartingForces(PhaseContext& ctx) override;
};
