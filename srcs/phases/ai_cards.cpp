#include "phases/ai_cards.hpp"
#include "cards/treachery_deck.hpp"
#include "map.hpp"
#include "phases/ai_strategy.hpp"
#include "phases/phase_context.hpp"
#include "player.hpp"
#include "reactions/reaction_engine.hpp"

#include <algorithm>
#include <set>

namespace AiCards {

namespace {

// Tuned by playing seats with and without each value in the same games.
constexpr double kWeatherGain = 5;    // enemy forces Weather Control must kill, over an ordinary storm
constexpr int kFewLeaders = 2;        // revive a leader with this many or fewer left
constexpr int kLowReserves = 4;       // revive forces with this many or fewer waiting
constexpr double kWormForces = 4;     // enemy forces worth a worm
constexpr int kCardsToSwap = 2;       // worthless cards worth a hand swap
constexpr int kKaramaSpice = 3;       // spice a Karama must save
constexpr int kWorthlessSpice = 2;    // ... or a worthless card played as one

bool friendly(const PhaseContext& ctx, int me, int other) {
	return other == me || other == ctx.map.allyOf(me);
}

int worthOf(const unitStack& s) { return s.normal_units + 2 * s.elite_units; }

int strongholdsHeld(const PhaseContext& ctx, int p) {
	const int ally = ctx.map.allyOf(p);
	int n = 0;
	for (const auto& t : ctx.map.getTerritories()) {
		if (!AiStrategy::isStronghold(&t)) continue;
		if (ctx.map.isControlled(t.name, p) || (ally >= 0 && ctx.map.isControlled(t.name, ally))) ++n;
	}
	return n;
}

} // namespace

double stormGain(const PhaseContext& ctx, int me, int move, bool wallGone) {
	const std::set<int> swept = GameMap::getStormSweep(ctx.stormSector, move);
	double gain = 0;
	for (const auto& t : ctx.map.getTerritories()) {
		const bool sheltered = t.name == "Imperial Basin" || t.name == "Arrakeen" || t.name == "Carthag";
		const bool onWall = wallGone && t.name == "Shield Wall";   // blown up, storm or not
		if (!onWall && !ctx.map.stormHits(t) && !(wallGone && sheltered)) continue;
		for (const unitStack& s : t.unitsPresent) {
			if (!onWall && !swept.count(s.sector)) continue;
			const bool half = !onWall && ctx.featureSettings.fremenStormLosses &&
				ctx.players[s.factionOwner]->getFactionName() == "Fremen";
			gain += (friendly(ctx, me, s.factionOwner) ? -1.0 : 1.0) * worthOf(s) * (half ? 0.5 : 1.0);
		}
	}
	return gain;
}

int weatherMove(const PhaseContext& ctx, int me, int drawnMove, bool canPlayAtomics) {
	auto gainOf = [&](int move) {
		const double plain = stormGain(ctx, me, move, false);
		return canPlayAtomics ? std::max(plain, stormGain(ctx, me, move, true)) : plain;
	};
	// What happens without the card: the Fremen may know, others expect two
	// 1-3 dials.
	double usual = 0;
	if (ctx.featureSettings.fremenStormDeck && ctx.players[me]->getFactionName() == "Fremen") {
		usual = gainOf(drawnMove);
	} else {
		for (int a = 1; a <= 3; ++a) {
			for (int b = 1; b <= 3; ++b) usual += gainOf(a + b) / 9.0;
		}
	}
	int best = 0;
	for (int move = 1; move <= 10; ++move) {
		if (gainOf(move) > gainOf(best)) best = move;
	}
	return gainOf(best) - usual >= kWeatherGain ? best : -1;
}

Revival revival(const PhaseContext& ctx, int me, int maxForces) {
	const Player* p = ctx.players[me];
	const auto& dead = p->getDeadLeaders();
	int best = -1;
	for (size_t i = 0; i < dead.size(); ++i) {
		if (best < 0 || dead[i].power > dead[static_cast<size_t>(best)].power) best = static_cast<int>(i);
	}
	// A leader when few are left to fight with.
	if (best >= 0 && static_cast<int>(p->getAliveLeaders().size()) <= kFewLeaders &&
		dead[static_cast<size_t>(best)].power >= 4) return {best, 0};
	// Forces when the card brings back all it can and the reserves are low.
	const int lost = p->getUnitsDestroyed() + p->getEliteUnitsDestroyed();
	const int waiting = p->getUnitsReserve() + p->getEliteUnitsReserve();
	if (lost >= maxForces && waiting <= kLowReserves) return {-1, maxForces};
	return {};
}

std::string wormTarget(const PhaseContext& ctx, int me, const std::vector<std::string>& deserts) {
	std::string best;
	double bestGain = kWormForces - 1;   // so kWormForces is enough
	for (const std::string& name : deserts) {
		double gain = 0;
		for (const unitStack& s : ctx.map.getTerritory(name)->unitsPresent) {
			// The Fremen ride the worm and may protect their ally.
			if (!friendly(ctx, me, s.factionOwner)) gain += worthOf(s);
		}
		if (gain > bestGain) {
			bestGain = gain;
			best = name;
		}
	}
	return best;
}

std::vector<std::string> cardsToSwap(const PhaseContext& ctx, int me) {
	std::vector<std::string> junk;
	for (const std::string& c : ctx.players[me]->getTreacheryCards()) {
		if (getTreacheryTypeFromName(c) == treacheryCardType::WORTHLESS) junk.push_back(c);
	}
	if (static_cast<int>(junk.size()) < kCardsToSwap) return {};
	return junk;
}

bool stopsShipment(const PhaseContext& ctx, int guild, int shipper) {
	if (friendly(ctx, guild, shipper)) return false;
	// Someone one stronghold short of winning (or there already).
	const int needed = ctx.map.allyOf(shipper) >= 0 ? ctx.featureSettings.allianceStrongholds : 3;
	return strongholdsHeld(ctx, shipper) >= needed - 1;
}

bool blocks(const PhaseContext& ctx, int me, int owner, const std::string& power, int attacker, int defender) {
	// Only to keep its own battle plan free and secret.
	if (power != "Voice" && power != "Prescience") return false;
	if (me != attacker && me != defender) return false;
	const int foe = me == attacker ? defender : attacker;
	return friendly(ctx, foe, owner);
}

int karamaWorth(const PhaseContext& ctx, int me) {
	const std::string card = ReactionEngine::findKaramaCard(*ctx.players[me], ctx.featureSettings.beneGesseritWorthlessKarama);
	return card == "Karama" ? kKaramaSpice : kWorthlessSpice;
}

} // namespace AiCards
