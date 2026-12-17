// The shipping and moving sheets (#154): everything a human player may choose
// for their shipment or move, as JSON in the context "plan" of the first
// question. The UI lays it out on one screen and answers the questions that
// follow from it. See snapshot_schema.md.

#include "cards/treachery_deck.hpp"
#include "factions/faction_ability.hpp"
#include "map.hpp"
#include "phases/phase_context.hpp"
#include "phases/ship_and_move_phase.hpp"
#include "player.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <set>

using json = nlohmann::json;

std::string ShipAndMovePhase::stackOption(const ForceStack& stack) {
	return "Sector " + std::to_string(stack.sector) + " (" + std::to_string(stack.normal + stack.elite) + " units)";
}

// Stacks the Guild (or its ally) may ship from: not in the storm.
std::vector<ShipAndMovePhase::ForceStack> ShipAndMovePhase::shippableStacks(const PhaseContext& ctx, int factionIndex) const {
	std::vector<ForceStack> out;
	for (const auto& name : ctx.map.getTerritoriesWithUnits(factionIndex)) {
		const territory* t = ctx.map.getTerritory(name);
		if (!t) continue;
		for (int s : t->sectors) {
			if (!GameMap::canLeaveSector(s, ctx.stormSector)) continue;
			const int units = ctx.map.getUnitsInTerritorySector(name, factionIndex, s);
			const int elite = ctx.map.getEliteUnitsInTerritorySector(name, factionIndex, s);
			if (units > 0) out.push_back({name, s, units - elite, elite});
		}
	}
	return out;
}

// Stacks that can go somewhere (sector out of the storm, at least one
// territory in range), so no choice leads to a dead end.
std::vector<ShipAndMovePhase::ForceStack> ShipAndMovePhase::movableStacks(PhaseContext& ctx, int factionIndex,
	const std::string& territoryName, int movementRange) const {
	std::vector<ForceStack> out;
	const territory* t = ctx.map.getTerritory(territoryName);
	if (!t) return out;
	for (const auto& stack : t->unitsPresent) {
		if (stack.factionOwner != factionIndex) continue;
		if (!GameMap::canLeaveSector(stack.sector, moveStorm(ctx, factionIndex))) continue;
		if (stack.normal_units + stack.elite_units <= 0) continue;
		if (getReachableTerritories(ctx, territoryName, stack.sector, movementRange, factionIndex).empty()) continue;
		out.push_back({territoryName, stack.sector, stack.normal_units, stack.elite_units});
	}
	return out;
}

// The sectors of `t` forces may arrive in, with their option texts. Empty for
// the Polar Sink, which has none to choose.
std::vector<std::pair<int, std::string>> ShipAndMovePhase::landingSectors(const PhaseContext& ctx, const territory& t, int storm) const {
	std::vector<std::pair<int, std::string>> out;
	if (t.terrain == terrainType::northPole) return out;
	for (int s : t.sectors) {
		if (GameMap::canLeaveSector(s, storm)) out.push_back({s, "Sector " + std::to_string(s) + stormNote(ctx, &t, s)});
	}
	return out;
}

// Warns that a sector is in the storm (only offered to forces that may enter it).
std::string ShipAndMovePhase::stormNote(const PhaseContext& ctx, const territory* t, int sector) {
	if (t == nullptr || sector != ctx.stormSector) return "";
	return ctx.map.stormHits(*t) ? " (in the storm: half of them die)" : " (in the storm, but sheltered)";
}

// Cross-shipping costs the Guild's half price (rounded up), to the bank.
int ShipAndMovePhase::crossShipCost(const territory& t, int forces) {
	const int base = (t.terrain == terrainType::city) ? forces : forces * 2;
	return (base + 1) / 2;
}

std::vector<std::string> ShipAndMovePhase::crossShipTargets(const PhaseContext& ctx, int factionIndex,
	const std::string& from, int forces) const {
	std::vector<std::string> out;
	for (const auto& t : ctx.map.getTerritories()) {
		if (t.name == from) continue;
		if (!GameMap::canEnterTerritory(&t, ctx.stormSector)) continue;
		if (!ctx.map.canAddFactionToTerritory(t.name, factionIndex)) continue;
		if (crossShipCost(t, forces) > ctx.players[factionIndex]->getSpice()) continue;
		out.push_back(t.name);
	}
	return out;
}

// Bene Gesserit advisors entering a territory where both kinds may stand say
// whether they stay advisors.
bool ShipAndMovePhase::advisorsMayChoose(const PhaseContext& ctx, int factionIndex, const std::string& to) {
	const bool withAlly = ctx.map.allyHasForcesIn(to, factionIndex) &&
		ctx.map.getTerritory(to)->terrain != terrainType::northPole;   // advisorsWithAlly: no fighters there
	return !withAlly && ctx.map.arriveAsAdvisors(to, factionIndex, true) != ctx.map.arriveAsAdvisors(to, factionIndex, false);
}

namespace {

json sectorsJson(const std::vector<std::pair<int, std::string>>& sectors, int storm) {
	json out = json::array();
	for (const auto& [s, option] : sectors) out.push_back({{"sector", s}, {"option", option}, {"in_storm", s == storm}});
	return out;
}

} // namespace

std::string ShipAndMovePhase::shipSheet(PhaseContext& ctx, Player* player, const std::vector<std::string>& modeOptions) const {
	const int idx = player->getFactionIndex();
	const int spice = canSpend(ctx, player);
	const bool karama = karamaShipsCheaper(ctx, player);
	const int reserves = player->getUnitsReserve() + player->getEliteUnitsReserve();
	json sheet = {{"kind", "ship"}, {"spice", spice}, {"own_spice", player->getSpice()}, {"karama", karama},
		{"reserves", {{"normal", player->getUnitsReserve()}, {"elite", player->getEliteUnitsReserve()}}},
		{"modes", json::array()}, {"targets", json::array()}, {"sources", json::array()}, {"cross_targets", json::array()},
		{"return_costs", json::array()}};

	// The cost of 0, 1, 2... forces, as far as the player can pay.
	auto costs = [](int forces, int budget, auto&& cost) {
		json out = json::array({0});
		for (int n = 1; n <= forces && cost(n) <= budget; ++n) out.push_back(cost(n));
		return out;
	};
	if (reserves > 0) {
		for (const std::string& name : getValidDeploymentTargets(ctx, idx)) {
			const territory* t = ctx.map.getTerritory(name);
			if (!t || calculateDeploymentCost(t, 1, player, karama) > spice) continue;
			json entry = {{"name", name}, {"sectors", sectorsJson(landingSectors(ctx, *t, shipStorm(ctx, idx)), ctx.stormSector)},
				{"costs", costs(reserves, spice, [&](int n) { return calculateDeploymentCost(t, n, player); })}};
			if (karama) entry["karama_costs"] = costs(reserves, spice, [&](int n) { return calculateDeploymentCost(t, n, player, true); });
			sheet["targets"].push_back(entry);
		}
	}

	static const char* const kModes[] = {"reserves", "cross", "return"};
	for (std::size_t i = 0; i < modeOptions.size(); ++i) sheet["modes"].push_back({{"mode", kModes[i]}, {"option", modeOptions[i]}});
	if (modeOptions.empty()) return sheet.dump();

	int most = 0;
	for (const ForceStack& s : shippableStacks(ctx, idx)) {
		sheet["sources"].push_back({{"territory", s.territory}, {"sector", s.sector}, {"option", stackOption(s)},
			{"normal", s.normal}, {"elite", s.elite}});
		most = std::max(most, s.normal + s.elite);
	}
	for (const std::string& name : crossShipTargets(ctx, idx, "", 1)) {
		const territory* t = ctx.map.getTerritory(name);
		sheet["cross_targets"].push_back({{"name", name}, {"sectors", sectorsJson(landingSectors(ctx, *t, ctx.stormSector), ctx.stormSector)},
			{"costs", costs(most, player->getSpice(), [&](int n) { return crossShipCost(*t, n); })}});
	}
	sheet["return_costs"] = costs(most, spice, [](int n) { return returnCost(n); });
	return sheet.dump();
}

std::string ShipAndMovePhase::moveSheet(PhaseContext& ctx, int factionIndex, const std::vector<std::string>& territories,
	int movementRange, bool second) const {
	json sheet = {{"kind", "move"}, {"range", movementRange}, {"second", second}, {"sources", json::array()}, {"targets", json::array()}};
	std::set<std::string> targets;
	for (const std::string& from : territories) {
		for (const ForceStack& s : movableStacks(ctx, factionIndex, from, movementRange)) {
			const std::vector<std::string> to = getReachableTerritories(ctx, from, s.sector, movementRange, factionIndex);
			targets.insert(to.begin(), to.end());
			sheet["sources"].push_back({{"territory", from}, {"sector", s.sector}, {"option", stackOption(s)},
				{"normal", s.normal}, {"elite", s.elite}, {"to", to},
				{"advisors", ctx.map.getCombatUnitsInTerritorySector(from, factionIndex, s.sector) == 0}});
		}
	}
	for (const std::string& name : targets) {
		const territory* t = ctx.map.getTerritory(name);
		sheet["targets"].push_back({{"name", name},
			{"sectors", sectorsJson(landingSectors(ctx, *t, moveStorm(ctx, factionIndex)), ctx.stormSector)},
			{"advisor_choice", advisorsMayChoose(ctx, factionIndex, name)}});
	}
	return sheet.dump();
}
