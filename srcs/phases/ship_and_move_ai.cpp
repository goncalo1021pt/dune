// The AI's shipments and moves (#71, #128). Each possible shipment or move is
// scored by what it gains: the change in the chance to hold strongholds, times
// what they are worth, plus spice it can collect, minus the spice and forces
// it costs. Nothing that scores below zero is done.
#include "phases/ship_and_move_phase.hpp"
#include "factions/bene_gesserit_ability.hpp"
#include "map.hpp"
#include "phases/ai_cards.hpp"
#include "phases/ai_strategy.hpp"
#include "phases/phase_context.hpp"
#include "player.hpp"

#include <algorithm>
#include <string>

namespace {

using AiStrategy::Forces;

// What having `mine` forces in a territory is worth to the AI.
double worthOfHolding(const PhaseContext& ctx, int me, const territory& t, Forces mine, int spiceLeft) {
	if (mine.total() <= 0) return 0;
	const double hold = AiStrategy::holdChance(ctx, me, mine, spiceLeft, t.name);
	if (AiStrategy::isStronghold(&t)) return hold * AiStrategy::strongholdValue(ctx, me, t.name);
	const int spice = ctx.map.getSpiceInTerritory(t.name);
	return hold * std::min(2 * mine.total(), spice) * AiStrategy::spiceWorth(ctx);
}

// `total` forces out of `from`: elites first to a stronghold, last elsewhere.
Forces pickForces(Forces from, int total, bool elitesFirst) {
	Forces f;
	if (elitesFirst) {
		f.elite = std::min(total, from.elite);
		f.normal = total - f.elite;
	} else {
		f.normal = std::min(total, from.normal);
		f.elite = total - f.normal;
	}
	return f;
}

Forces plus(Forces a, Forces b) { return {a.normal + b.normal, a.elite + b.elite}; }
Forces minus(Forces a, Forces b) { return {a.normal - b.normal, a.elite - b.elite}; }

} // namespace

ShipAndMovePhase::DeploymentDecision ShipAndMovePhase::aiDecideDeployment(PhaseContext& ctx, Player* player) const {
	const int me = player->getFactionIndex();
	DeploymentDecision decision{"", 0, 0, -1, 0, false};
	const Forces reserve{player->getUnitsReserve(), player->getEliteUnitsReserve()};
	const int purse = canSpend(ctx, player);
	const bool karama = karamaShipsCheaper(ctx, player);
	const int karamaWorth = std::max(1, AiCards::karamaWorth(ctx, me));
	double best = 0;

	for (const std::string& name : getValidDeploymentTargets(ctx, me)) {
		const territory* t = ctx.map.getTerritory(name);
		if (!t || ctx.map.allyHasForcesIn(name, me)) continue;
		// Bene Gesserit forces that would arrive as advisors take nothing.
		if (ctx.featureSettings.beneGesseritAdvisors && player->getFactionName() == "Bene Gesserit" &&
			ctx.map.arriveAsAdvisors(name, me, true)) continue;
		const int sector = AiStrategy::safestSector(ctx, *t, me);
		if (sector == -1 && !t->sectors.empty()) continue;
		const bool stronghold = AiStrategy::isStronghold(t);
		const Forces there = AiStrategy::forcesIn(ctx, name, me);
		const double before = worthOfHolding(ctx, me, *t, there, purse);
		const double risk = AiStrategy::stormRisk(ctx, *t, sector, me) * AiStrategy::forceWorth(ctx);
		for (int n = 1; n <= reserve.total(); ++n) {
			const int full = calculateDeploymentCost(t, n, player);
			// At the Guild's price with a Karama, when that saves enough.
			const int reduced = karama ? calculateDeploymentCost(t, n, player, true) : full;
			const bool withKarama = full - reduced >= karamaWorth;
			const int cost = withKarama ? reduced : full;
			if (cost > purse) {
				if (karama && reduced <= purse) continue;   // more forces may make it worth playing
				break;
			}
			const Forces sent = pickForces(reserve, n, stronghold);
			const double gain = worthOfHolding(ctx, me, *t, plus(there, sent), purse - cost) - before -
				(cost + (withKarama ? karamaWorth : 0)) * AiStrategy::spiceWorth(ctx) - n * (risk + AiStrategy::forceWorth(ctx));
			if (gain <= best) continue;
			best = gain;
			decision = {name, sent.normal, sent.elite, sector, cost, true, withKarama};
		}
	}
	return decision;
}

ShipAndMovePhase::MovementDecision ShipAndMovePhase::aiDecideMovement(
	PhaseContext& ctx, Player* player, int movementRange) const {
	const int me = player->getFactionIndex();
	const int spice = player->getSpice();
	MovementDecision decision{"", -1, "", -1, 0, 0, false};
	double best = 0.5;   // not worth a move for less

	for (const std::string& from : ctx.map.getTerritoriesWithUnits(me)) {
		const territory* src = ctx.map.getTerritory(from);
		if (!src) continue;
		const Forces here = AiStrategy::forcesIn(ctx, from, me);
		const double stayWorth = worthOfHolding(ctx, me, *src, here, spice);

		for (const auto& stack : src->unitsPresent) {
			if (stack.factionOwner != me || stack.advisor) continue;
			if (!GameMap::canLeaveSector(stack.sector, ctx.stormSector)) continue;
			const Forces group{stack.normal_units, stack.elite_units};
			const double leaving = AiStrategy::stormRisk(ctx, *src, stack.sector, me) * AiStrategy::forceWorth(ctx);

			for (const std::string& name : getReachableTerritories(ctx, from, stack.sector, movementRange, me)) {
				const territory* t = ctx.map.getTerritory(name);
				if (!t || name == from || ctx.map.allyHasForcesIn(name, me)) continue;
				const int sector = AiStrategy::safestSector(ctx, *t, me);
				if (sector == -1 && !t->sectors.empty()) continue;
				const Forces there = AiStrategy::forcesIn(ctx, name, me);
				const double before = worthOfHolding(ctx, me, *t, there, spice);
				const double arriving = AiStrategy::stormRisk(ctx, *t, sector, me) * AiStrategy::forceWorth(ctx);
				for (int n = 1; n <= group.total(); ++n) {
					const Forces sent = pickForces(group, n, AiStrategy::isStronghold(t));
					const double gain = worthOfHolding(ctx, me, *t, plus(there, sent), spice) - before +
						worthOfHolding(ctx, me, *src, minus(here, sent), spice) - stayWorth + n * (leaving - arriving);
					if (gain <= best) continue;
					best = gain;
					decision = {from, stack.sector, name, sector, sent.normal, sent.elite, true};
				}
			}
		}
	}
	return decision;
}
