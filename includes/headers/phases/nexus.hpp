#pragma once

struct PhaseContext;

// Alliances (#73), as in the 2019 rules:
//
// A Nexus happens at the end of the Spice Blow whenever Shai-Hulud appears
// on turn 2 or later. Every faction gets a chance to break its alliance,
// then every faction without an ally (in turn order) may propose one to
// another faction without an ally, who accepts or declines. An alliance is
// two factions; alliances are public (events ALLIANCE_FORMED / _BROKEN).
//
// Allies may not enter a territory where their ally has forces (except the
// Polar Sink: GameMap::canAddFactionToTerritory), so they never battle each
// other; allied factions win together with 4 strongholds (MentatPausePhase).
void runNexus(PhaseContext& ctx);

// New allies who still share a territory (other than the Polar Sink) at the
// end of Ship & Move: the later faction in turn order loses its forces there
// to the Tleilaxu Tanks (the rulebook's "must move out or lose those forces").
void resolveAlliesSharingTerritories(PhaseContext& ctx);
