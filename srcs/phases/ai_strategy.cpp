#include "phases/ai_strategy.hpp"
#include "cards/treachery_deck.hpp"
#include "leader.hpp"
#include "map.hpp"
#include "phases/phase_context.hpp"
#include "player.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <random>
#include <vector>

namespace AiStrategy {

namespace {

// Guesses about a hand the AI can't see.
constexpr double kFoeHasWeapon = 0.5;
constexpr double kFoeHasDefense = 0.5;
// A weapon meets the wrong defense about half the time.
constexpr double kDefenseFits = 0.5;
// Spice an opponent is assumed to have for a battle (advanced combat).
constexpr int kFoeSpice = 5;
// The parts of its strength an opponent may dial, equally likely.
constexpr std::array<double, 5> kFoeDials{0.5, 0.65, 0.8, 0.9, 1.0};

bool advancedCombat(const PhaseContext& ctx) { return ctx.featureSettings.advancedCombat; }

bool isFremen(const PhaseContext& ctx, int p) { return ctx.players[p]->getFactionName() == "Fremen"; }

// Strength of `units` committed forces, elites first, like BattlePhase.
double strengthOf(const PhaseContext& ctx, int player, Forces f, int units, int spice, int eliteWorth) {
	const int elite = std::min(units, f.elite);
	const int normal = std::min(units - elite, f.normal);
	if (!advancedCombat(ctx) || isFremen(ctx, player)) return elite * eliteWorth + normal;
	const int paidElite = std::min(spice, elite);
	const int paidNormal = std::min(spice - paidElite, normal);
	return paidElite * eliteWorth + (elite - paidElite) * eliteWorth / 2.0 + paidNormal + (normal - paidNormal) / 2.0;
}

// Other territories where this player must also fight this turn.
int otherBattles(const PhaseContext& ctx, int player, const std::string& territory) {
	const int ally = ctx.map.allyOf(player);
	int n = 0;
	for (const auto& t : ctx.map.getTerritories()) {
		if (t.name == territory || t.terrain == terrainType::northPole || !ctx.map.isControlled(t.name, player)) continue;
		for (int foe = 0; foe < ctx.playerCount; ++foe) {
			if (foe == player || foe == ally || !ctx.map.isControlled(t.name, foe)) continue;
			++n;
			break;
		}
	}
	return n;
}

// The strongest leader a player can still field here (all of this is public),
// once `busy` better ones are sent elsewhere: each fights in one territory.
int bestLeader(const PhaseContext& ctx, int player, const std::string& territory, int busy) {
	std::vector<int> powers;
	for (const Leader& l : ctx.players[player]->getAliveLeaders()) {
		if (!l.hasBattled || l.battleTerritory == territory) powers.push_back(l.power);
	}
	std::sort(powers.rbegin(), powers.rend());
	return busy < static_cast<int>(powers.size()) ? powers[static_cast<size_t>(busy)] : 0;
}

bool isWeapon(const std::string& card) {
	const treacheryCardType t = getTreacheryTypeFromName(card);
	return t == treacheryCardType::WEAPON_POISON || t == treacheryCardType::WEAPON_PROJECTILE ||
		t == treacheryCardType::WEAPON_SPECIAL;
}

bool isDefense(const std::string& card) {
	const treacheryCardType t = getTreacheryTypeFromName(card);
	return t == treacheryCardType::DEFENSE_POISON || t == treacheryCardType::DEFENSE_PROJECTILE;
}

bool holdsAny(const PhaseContext& ctx, int player, bool (*is)(const std::string&)) {
	const auto& hand = ctx.players[player]->getTreacheryCards();
	return std::any_of(hand.begin(), hand.end(), is);
}

struct Leaders {
	double mine = 0, theirs = 0;
	double mineDies = 0, theirsDies = 0;
};

Leaders leadersOf(const PhaseContext& ctx, int me, int foe, const std::string& territory, int myLeader,
	bool hasWeapon, bool hasDefense, int busy) {
	Leaders l;
	l.mine = myLeader >= 0 ? myLeader : bestLeader(ctx, me, territory, busy);
	l.theirs = bestLeader(ctx, foe, territory, 0);
	l.mineDies = kFoeHasWeapon * (hasDefense ? 1 - kDefenseFits : 1);
	l.theirsDies = hasWeapon ? 1 - kFoeHasDefense * kDefenseFits : 0;
	return l;
}

// Chance that a dial of `strength` wins.
double chanceToBeat(double strength, double foeStrength, const Leaders& l, bool iAttack) {
	double p = 0;
	for (int dead = 0; dead < 4; ++dead) {
		const bool mineDead = dead & 1, theirsDead = dead & 2;
		const double pLeaders = (mineDead ? l.mineDies : 1 - l.mineDies) * (theirsDead ? l.theirsDies : 1 - l.theirsDies);
		if (pLeaders <= 0) continue;
		const double me = strength + (mineDead ? 0 : l.mine);
		for (double part : kFoeDials) {
			const double them = foeStrength * part + (theirsDead ? 0 : l.theirs);
			if (me > them || (iAttack && me == them)) p += pLeaders / static_cast<double>(kFoeDials.size());
		}
	}
	return p;
}

int strongholdsNeeded(const PhaseContext& ctx, int p) {
	return ctx.map.allyOf(p) >= 0 ? ctx.featureSettings.allianceStrongholds : 3;
}

// Strongholds a player and their ally occupy, not counting `except`.
int strongholdsOf(const PhaseContext& ctx, int p, const std::string& except) {
	const int ally = ctx.map.allyOf(p);
	int n = 0;
	for (const auto& t : ctx.map.getTerritories()) {
		if (!isStronghold(&t) || t.name == except) continue;
		if (ctx.map.isControlled(t.name, p) || (ally >= 0 && ctx.map.isControlled(t.name, ally))) ++n;
	}
	return n;
}

} // namespace

Forces forcesIn(const PhaseContext& ctx, const std::string& territory, int player) {
	const auto [normal, elite] = ctx.map.getCombatUnitBreakdown(territory, player);
	return {normal, elite};
}

bool isStronghold(const territory* t) {
	return t && t->terrain == terrainType::city;
}

int eliteStrength(const PhaseContext& ctx, int player, int opponent) {
	const std::string& self = ctx.players[player]->getFactionName();
	if (self == "Emperor") return ctx.featureSettings.emperorSardaukar && !isFremen(ctx, opponent) ? 2 : 1;
	if (self == "Fremen") return ctx.featureSettings.fremenFedaykin ? 2 : 1;
	return 1;
}

double winChance(const PhaseContext& ctx, int me, Forces mine, int spice, int foe, Forces theirs,
	bool iAttack, const std::string& territory) {
	if (mine.total() <= 0) return 0;
	if (theirs.total() <= 0) return 1;
	const Leaders l = leadersOf(ctx, me, foe, territory, -1, holdsAny(ctx, me, isWeapon), holdsAny(ctx, me, isDefense),
		otherBattles(ctx, me, territory));
	// One force must survive to hold the place.
	const int units = mine.total() - 1;
	const double strength = strengthOf(ctx, me, mine, units, spice, eliteStrength(ctx, me, foe));
	const double foeStrength = strengthOf(ctx, foe, theirs, theirs.total(), kFoeSpice, eliteStrength(ctx, foe, me));
	return chanceToBeat(strength, foeStrength, l, iAttack);
}

double holdChance(const PhaseContext& ctx, int me, Forces mine, int spice, const std::string& territory) {
	if (mine.total() <= 0) return 0;
	const int ally = ctx.map.allyOf(me);
	auto position = [&](int p) {
		return std::find(ctx.turnOrder.begin(), ctx.turnOrder.end(), p) - ctx.turnOrder.begin();
	};
	double p = 1;
	bool fought = false;
	for (int foe = 0; foe < ctx.playerCount; ++foe) {
		if (foe == me || foe == ally) continue;
		const Forces theirs = forcesIn(ctx, territory, foe);
		if (theirs.total() <= 0) continue;
		p *= winChance(ctx, me, mine, spice, foe, theirs, position(me) < position(foe), territory);
		fought = true;
	}
	if (fought) return p;
	// Nobody there yet: the more forces, the less inviting it is, above all
	// to those still to move this turn.
	// The Guild may act out of turn, so it can always come last.
	auto actsAfter = [&](int a, int b) {
		const int guild = ctx.featureSettings.guildOutOfTurn ? ctx.playerOf("Spacing Guild") : -1;
		return b != guild && (a == guild || position(a) > position(b));
	};
	int later = 0;
	for (int foe = 0; foe < ctx.playerCount; ++foe) {
		if (foe != me && foe != ally && actsAfter(foe, me)) ++later;
	}
	const double n = mine.total() + 0.3 * mine.elite;
	return n / (n + 1.5 + 0.5 * later);
}

double strongholdValue(const PhaseContext& ctx, int me, const std::string& territory) {
	const int missing = strongholdsNeeded(ctx, me) - strongholdsOf(ctx, me, territory) - 1;
	double value = missing <= 0 ? 60 : missing == 1 ? 18 : 12;
	double open = 0;
	// Holding it also keeps it from a side about to win.
	const int ally = ctx.map.allyOf(me);
	for (int p = 0; p < ctx.playerCount; ++p) {
		if (p == me || p == ally) continue;
		const int left = strongholdsNeeded(ctx, p) - strongholdsOf(ctx, p, territory) - 1;
		if (ctx.map.isControlled(territory, p)) {
			if (left <= 0) value += 40;
			else if (left == 1) value += 6;
		} else {
			// Theirs to take: one shipment and one move can win two a turn.
			open = std::max(open, left <= 0 ? 40.0 : left == 1 ? 15.0 : 0.0);
		}
	}
	return value + open;
}

double spiceWorth(const PhaseContext& ctx) {
	return 0.15 + 0.06 * std::max(0, MAX_TURNS - ctx.turnNumber);
}

double forceWorth(const PhaseContext& ctx) {
	return 0.1 + 0.07 * std::max(0, MAX_TURNS - ctx.turnNumber);
}

double stormRisk(const PhaseContext& ctx, const territory& t, int sector, int player) {
	if (t.terrain != terrainType::desert || ctx.turnNumber >= MAX_TURNS) return 0;
	// Two 1-3 dials: the chance to reach each sector ahead.
	static constexpr std::array<double, 7> reach{0, 1, 1, 8.0 / 9, 6.0 / 9, 3.0 / 9, 1.0 / 9};
	const int ahead = ((sector - ctx.stormSector) % TOTAL_SECTORS + TOTAL_SECTORS) % TOTAL_SECTORS;
	const double p = ahead < static_cast<int>(reach.size()) ? reach[static_cast<size_t>(ahead)] : 0;
	return isFremen(ctx, player) && ctx.featureSettings.fremenStormLosses ? p / 2 : p;
}

int safestSector(const PhaseContext& ctx, const territory& t, int player) {
	if (t.sectors.empty() || t.terrain == terrainType::northPole) return GameMap::firstSafeSector(&t, ctx.stormSector);
	int best = -1;
	double bestRisk = 2;
	for (int s : t.sectors) {
		if (!GameMap::canLeaveSector(s, ctx.stormSector)) continue;
		const double risk = stormRisk(ctx, t, s, player);
		if (risk < bestRisk) {
			bestRisk = risk;
			best = s;
		}
	}
	return best;
}

Plan bestPlan(PhaseContext& ctx, int me, int foe, bool iAttack, const std::string& territory,
	int leader, bool hasWeapon, bool hasDefense) {
	const Forces mine = forcesIn(ctx, territory, me);
	const Forces theirs = forcesIn(ctx, territory, foe);
	const struct territory* t = ctx.map.getTerritory(territory);
	const Leaders l = leadersOf(ctx, me, foe, territory, leader, hasWeapon, hasDefense, 0);
	const int myElite = eliteStrength(ctx, me, foe);
	const double foeStrength = strengthOf(ctx, foe, theirs, theirs.total(), kFoeSpice, eliteStrength(ctx, foe, me));
	const bool paysSpice = advancedCombat(ctx) && !isFremen(ctx, me);
	const double value = isStronghold(t) ? strongholdValue(ctx, me, territory)
		: 2 + ctx.map.getSpiceInTerritory(territory) * spiceWorth(ctx);
	const double perSpice = spiceWorth(ctx), perForce = forceWorth(ctx);
	const bool winsGame = isStronghold(t) && value >= 60;

	struct Option { Plan plan; double worth; };
	std::vector<Option> options;
	double best = -1e9;
	for (int units = 0; units <= mine.total(); ++units) {
		const int maxSpice = paysSpice ? std::min(units, ctx.players[me]->getSpice()) : 0;
		for (int spice = 0; spice <= maxSpice; ++spice) {
			const double p = chanceToBeat(strengthOf(ctx, me, mine, units, spice, myElite), foeStrength, l, iAttack);
			const int left = mine.total() - units;
			const double hold = left <= 0 ? 0 : winsGame ? 1 : left / (left + 0.7);
			const double worth = p * (hold * value + left * perForce + l.theirs * l.theirsDies * perSpice) - spice * perSpice;
			options.push_back({{units, spice}, worth});
			best = std::max(best, worth);
		}
	}
	// Any plan about as good as the best, so the AI can't be read exactly.
	std::vector<Plan> good;
	for (const Option& o : options) {
		if (o.worth >= best - 0.03 * std::abs(best)) good.push_back(o.plan);
	}
	if (good.empty()) return {mine.total(), 0};
	std::uniform_int_distribution<size_t> pick(0, good.size() - 1);
	return good[pick(ctx.rng)];
}

} // namespace AiStrategy
