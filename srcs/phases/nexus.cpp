#include "phases/nexus.hpp"
#include "phases/phase_context.hpp"
#include "events/event.hpp"
#include "interaction/interaction_adapter.hpp"
#include "map.hpp"
#include "player.hpp"

#include <algorithm>
#include <random>
#include <set>
#include <string>
#include <utility>
#include <vector>

namespace {

std::string nameOf(PhaseContext& ctx, int i) {
	return ctx.players[i]->getFactionName();
}

int strongholdsHeld(PhaseContext& ctx, int i) {
	int n = 0;
	for (const auto& t : ctx.map.getTerritories()) {
		if (t.terrain == terrainType::city && ctx.map.isControlled(t.name, i)) ++n;
	}
	return n;
}

bool roll(PhaseContext& ctx, int percent) {
	std::uniform_int_distribution<int> d(1, 100);
	return d(ctx.rng) <= percent;
}

// The AI's alliance policy. It rarely breaks an alliance, proposes to the
// strongest free faction some of the time, and is pickier about weak ones.
bool aiBreaks(PhaseContext& ctx) { return roll(ctx, 10); }

// How strong a faction looks from across the table: the strongholds it holds
// and its forces on the board (its spice and cards are secret).
int strengthSeen(PhaseContext& ctx, int i) {
	const Player* p = ctx.players[i];
	return 10 * strongholdsHeld(ctx, i) + p->getUnitsDeployed() + p->getEliteUnitsDeployed();
}

int aiProposeTo(PhaseContext& ctx, const std::vector<int>& candidates) {
	if (candidates.empty() || !roll(ctx, 40)) return -1;
	int best = candidates.front();
	for (int c : candidates) {
		if (strengthSeen(ctx, c) > strengthSeen(ctx, best)) best = c;
	}
	return best;
}

// Accepts one of the two strongest free factions nearly always, others half
// of the time.
bool aiAccepts(PhaseContext& ctx, int me, int from) {
	int stronger = 0;
	for (int q : ctx.turnOrder) {
		if (q == me || q == from || ctx.map.allyOf(q) >= 0) continue;
		if (strengthSeen(ctx, q) > strengthSeen(ctx, from)) ++stronger;
	}
	return roll(ctx, stronger < 2 ? 90 : 50);
}

bool askYesNo(IInteractionAdapter* adapter, int actor, const std::string& topic,
	const std::map<std::string, std::string>& context, const std::string& prompt) {
	DecisionRequest req;
	req.kind = "yn";
	req.actor_index = actor;
	req.topic = topic;
	req.context = context;
	req.prompt = prompt;
	auto resp = adapter->requestDecision(req);
	return resp && resp->valid && resp->payload_json == "y";
}

} // namespace

void runNexus(PhaseContext& ctx) {
	ctx.announce(EventType::NEXUS, "Nexus: Shai-Hulud gathers the factions; alliances may be made and broken");

	// 1. Any faction may break its alliance.
	for (int p : ctx.turnOrder) {
		const int ally = ctx.map.allyOf(p);
		if (ally < 0) continue;
		bool breaks = false;
		if (IInteractionAdapter* adapter = ctx.adapterFor(p)) {
			breaks = askYesNo(adapter, p, "nexus.break", {{"ally", nameOf(ctx, ally)}},
				nameOf(ctx, p) + ", break your alliance with " + nameOf(ctx, ally) + "?");
		} else {
			breaks = aiBreaks(ctx);
		}
		if (!breaks) continue;
		ctx.map.breakAlliance(p);
		ctx.announce(EventType::ALLIANCE_BROKEN,
			nameOf(ctx, p) + " break their alliance with " + nameOf(ctx, ally), nameOf(ctx, p), "",
			{{"a", nameOf(ctx, p)}, {"b", nameOf(ctx, ally)}});
	}

	// 2. In turn order, each faction without an ally may propose an alliance to
	// another faction without one, who accepts or declines.
	// An AI doesn't ask a faction it refused, or that refused it, this Nexus.
	std::set<std::pair<int, int>> refused;
	for (int p : ctx.turnOrder) {
		if (ctx.map.allyOf(p) >= 0) continue;
		std::vector<int> candidates;
		for (int q : ctx.turnOrder) {
			if (q != p && ctx.map.allyOf(q) < 0) candidates.push_back(q);
		}
		if (candidates.empty()) continue;

		int target = -1;
		if (IInteractionAdapter* adapter = ctx.adapterFor(p)) {
			DecisionRequest req;
			req.kind = "select";
			req.actor_index = p;
			req.topic = "nexus.propose";
			req.prompt = nameOf(ctx, p) + ", propose an alliance to another faction (or skip):";
			for (int c : candidates) req.options.push_back(nameOf(ctx, c));
			req.allow_none = true;
			auto resp = adapter->requestDecision(req);
			if (resp && resp->valid) {
				for (int c : candidates) {
					if (nameOf(ctx, c) == resp->payload_json) target = c;
				}
			}
		} else {
			candidates.erase(std::remove_if(candidates.begin(), candidates.end(),
				[&](int q) { return refused.count(std::minmax(p, q)) > 0; }), candidates.end());
			target = aiProposeTo(ctx, candidates);
		}
		if (target < 0) continue;

		bool accepted = false;
		if (IInteractionAdapter* adapter = ctx.adapterFor(target)) {
			accepted = askYesNo(adapter, target, "nexus.accept", {{"from", nameOf(ctx, p)}},
				nameOf(ctx, target) + ", " + nameOf(ctx, p) + " propose an alliance. Accept?");
		} else {
			accepted = aiAccepts(ctx, target, p);
		}
		if (!accepted) {
			refused.insert(std::minmax(p, target));
			ctx.announce(EventType::NEXUS,
				nameOf(ctx, target) + " decline an alliance with " + nameOf(ctx, p), nameOf(ctx, target));
			continue;
		}
		ctx.map.setAlliance(p, target);
		ctx.announce(EventType::ALLIANCE_FORMED,
			nameOf(ctx, p) + " and " + nameOf(ctx, target) + " form an alliance", nameOf(ctx, p), "",
			{{"a", nameOf(ctx, p)}, {"b", nameOf(ctx, target)}});
	}
}

void resolveAlliesSharingTerritories(PhaseContext& ctx) {
	auto position = [&](int i) {
		return static_cast<int>(std::find(ctx.turnOrder.begin(), ctx.turnOrder.end(), i) - ctx.turnOrder.begin());
	};
	for (const auto& t : ctx.map.getTerritories()) {
		if (t.terrain == terrainType::northPole) continue;
		for (int p : ctx.turnOrder) {
			const int ally = ctx.map.allyOf(p);
			if (ally < 0 || ctx.map.getUnitsInTerritory(t.name, p) <= 0 ||
				ctx.map.getUnitsInTerritory(t.name, ally) <= 0) continue;
			// Table rule (#124): advisors may stay with their ally.
			if (ctx.map.advisorsWithAlly() &&
				(ctx.map.getCombatUnitsInTerritory(t.name, p) <= 0 ||
				ctx.map.getCombatUnitsInTerritory(t.name, ally) <= 0)) continue;
			const int loser = position(p) > position(ally) ? p : ally;
			territory* terr = ctx.map.getTerritory(t.name);
			int lost = 0;
			for (auto& stack : terr->unitsPresent) {
				if (stack.factionOwner != loser) continue;
				ctx.players[loser]->destroyUnits(stack.normal_units);
				ctx.players[loser]->destroyEliteUnits(stack.elite_units);
				lost += stack.normal_units + stack.elite_units;
				stack.normal_units = 0;
				stack.elite_units = 0;
			}
			terr->unitsPresent.erase(std::remove_if(terr->unitsPresent.begin(), terr->unitsPresent.end(),
				[](const unitStack& s) { return s.normal_units == 0 && s.elite_units == 0; }), terr->unitsPresent.end());
			ctx.announce(EventType::UNITS_KILLED,
				nameOf(ctx, loser) + " lose " + countOf(lost, "force", "forces") + " in " + t.name +
					": allies may not share a territory",
				nameOf(ctx, loser), t.name);
		}
	}
}
