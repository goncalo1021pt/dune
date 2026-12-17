#include "phases/revival_phase.hpp"
#include "player.hpp"
#include <algorithm>
#include "events/event.hpp"
#include "logger/event_logger.hpp"
#include "settings.hpp"
#include "map.hpp"
#include "factions/atreides_ability.hpp"

// Leader revival (rulebook p. 9, #118): a player with none of their own
// leaders left to fight (all in the Tanks, or captured by the Harkonnen)
// may revive one leader per turn, paying its strength in spice, until all
// their leaders are back.
bool RevivalPhase::reviveLeader(PhaseContext& ctx, int playerIdx) {
	Player* player = ctx.players[playerIdx];
	if (!player->canReviveLeader()) return false;
	const auto& dead = player->getDeadLeaders();
	// Candidates: dead leaders, and a dead Kwisatz Haderach (#94, "revived
	// like any other leader"; it doesn't count for opening revival).
	struct Candidate { std::string name; int power; int deadIndex; };
	std::vector<Candidate> candidates;
	for (size_t d = 0; d < dead.size(); ++d) {
		candidates.push_back({dead[d].name, dead[d].power, static_cast<int>(d)});
	}
	auto* atreides = ctx.featureSettings.atreidesKwisatzHaderach
		? dynamic_cast<AtreidesAbility*>(ctx.getAbility(playerIdx)) : nullptr;
	if (atreides && atreides->khActive() && !atreides->khAlive()) {
		candidates.push_back({AtreidesAbility::kKwisatzHaderachName, AtreidesAbility::kKwisatzHaderachStrength, -1});
	}
	std::vector<std::string> options;
	std::vector<Candidate> affordable;
	int aiChoice = -1;
	std::string costs;
	for (const Candidate& c : candidates) {
		if (c.power > player->getSpice()) continue;
		// The AI revives the strongest leader it can afford.
		if (aiChoice < 0 || c.power > affordable[static_cast<size_t>(aiChoice)].power) {
			aiChoice = static_cast<int>(affordable.size());
		}
		costs += (costs.empty() ? "" : ", ") + c.name + " " + std::to_string(c.power);
		options.push_back(c.name);
		affordable.push_back(c);
	}
	if (options.empty()) return false;
	options.push_back(kNoLeaderRevival);
	const int pick = ctx.askChoice(playerIdx, "revival.leader",
		"Revive a leader for its strength in spice (" + costs + "; you have " +
			std::to_string(player->getSpice()) + " spice)?",
		options, aiChoice, {{"spice", std::to_string(player->getSpice())}});
	if (pick < 0 || pick >= static_cast<int>(affordable.size())) return false;
	const Candidate chosen = affordable[static_cast<size_t>(pick)];
	player->removeSpice(chosen.power);
	if (chosen.deadIndex < 0) {
		atreides->khRevive();
	} else {
		player->reviveLeader(static_cast<size_t>(chosen.deadIndex));
		player->getAliveLeadersMutable().back().hasBattled = false;
	}
	ctx.announce(EventType::LEADER_REVIVED,
		player->getFactionName() + " revive " + chosen.name + " for " + std::to_string(chosen.power) + " spice",
		player->getFactionName(), "",
		{{"leader", chosen.name}, {"spice", std::to_string(chosen.power)}});
	return true;
}

namespace {
// The AI pays to revive forces only up to this many in reserve.
constexpr int kAiReserve = 10;
} // namespace

// Force revival (rulebook p. 9): each faction revives its free forces, then
// may pay 2 spice per force for more, never more than 3 in all per turn.
// Alliance powers (#107):
//   Fremen may let their ally revive 3 forces for free;
//   the Emperor may pay for up to 3 extra forces of their ally, beyond the
//   limit (up to 6 in all).
void RevivalPhase::execute(PhaseContext& ctx) {
	if (ctx.logger) {
		ctx.logger->logDebug("REVIVAL Phase");
	}
	auto view = ctx.getRevivalView();
	const int spiceCostPerPaidRevive = GameConstants::SPICE_COST_PER_REVIVAL;
	const int revivalLimit = GameConstants::MAX_REVIVES_PER_TURN;
	const int emperorExtraLimit = 3;

	bool anyone = false;
	for (size_t i = 0; i < view.players.size(); ++i) {
		Player* player = view.players[i];
		const std::string name = player->getFactionName();
		if (reviveLeader(ctx, static_cast<int>(i))) anyone = true;
		int destroyedNormal = player->getUnitsDestroyed();
		int destroyedElite = player->getEliteUnitsDestroyed();
		// Only one Sardaukar or Fedaykin may be revived a turn (rulebook).
		const int revivableElite = std::min(destroyedElite, 1);
		int destroyedTotal = destroyedNormal + revivableElite;
		if (destroyedTotal <= 0) {
			continue;
		}

		FactionAbility* ability = ctx.getAbility(i);
		int freeRevives = (ability) ? ability->getFreeRevivalsPerTurn() : 1;

		const int ally = ctx.map.allyOf(static_cast<int>(i));
		const std::string allyName = ally >= 0 ? view.players[ally]->getFactionName() : "";
		bool fremenGift = false;
		// Asked only when it helps: more forces in the Tanks than revive free.
		if (allyName == "Fremen" && freeRevives < revivalLimit && destroyedTotal > freeRevives) {
			fremenGift = ctx.askYesNo(ally, "ally.free_revival",
				"Let your ally " + name + " revive up to 3 forces for free this turn?", true, {{"ally", name}});
			if (fremenGift) freeRevives = revivalLimit;
		}

		int revivedForFree = std::min({freeRevives, revivalLimit, destroyedTotal});
		int revivedPaid = 0;
		if (ability && ability->canBuyAdditionalRevivals()) {
			int destroyedAfterFree = destroyedTotal - revivedForFree;
			int affordablePaidRevives = player->getSpice() / spiceCostPerPaidRevive;
			const int maxPaid = std::min({destroyedAfterFree, affordablePaidRevives, revivalLimit - revivedForFree});
			if (maxPaid > 0) {
				// The AI keeps its spice while it has forces waiting to ship.
				const int waiting = player->getUnitsReserve() + player->getEliteUnitsReserve() + revivedForFree;
				const int aiPaid = waiting < kAiReserve ? std::min(maxPaid, kAiReserve - waiting) : 0;
				const std::string spiceNow = std::to_string(player->getSpice());
				revivedPaid = ctx.askNumber(static_cast<int>(i), "revival.forces",
					(revivedForFree > 0 ? "You revive " + countOf(revivedForFree, "force", "forces") + " for free. " : "") +
						"Revive how many more for " + std::to_string(spiceCostPerPaidRevive) + " spice each? (you have " +
						spiceNow + " spice, and " + countOf(destroyedAfterFree, "more force", "more forces") +
						" you could revive)",
					0, maxPaid, aiPaid, {{"free", std::to_string(revivedForFree)},
						{"cost_each", std::to_string(spiceCostPerPaidRevive)}, {"spice", spiceNow}});
			}
		}

		int revivedByEmperor = 0;
		Player* emperor = (allyName == "Emperor") ? view.players[ally] : nullptr;
		if (emperor) {
			const int maxExtra = std::min({emperorExtraLimit, destroyedTotal - revivedForFree - revivedPaid,
				emperor->getSpice() / spiceCostPerPaidRevive});
			if (maxExtra > 0) {
				// The AI pays for what it can while keeping 5 spice for itself.
				const int aiExtra = std::max(0, std::min(maxExtra, (emperor->getSpice() - 5) / spiceCostPerPaidRevive));
				revivedByEmperor = ctx.askNumber(ally, "ally.revival",
					"Pay 2 spice each to revive up to " + std::to_string(maxExtra) + " more of your ally " + name +
						"'s forces (you have " + std::to_string(emperor->getSpice()) + " spice):",
					0, maxExtra, aiExtra, {{"ally", name}, {"cost_each", std::to_string(spiceCostPerPaidRevive)}});
			}
		}

		int totalRevived = revivedForFree + revivedPaid + revivedByEmperor;
		if (totalRevived <= 0) {
			continue;
		}

		anyone = true;

		// The elite force first: it costs the same and is worth more.
		const int revivedEliteTotal = std::min(totalRevived, revivableElite);
		const int revivedNormalTotal = totalRevived - revivedEliteTotal;

		int spicePaid = revivedPaid * spiceCostPerPaidRevive;
		if (spicePaid > 0) {
			player->removeSpice(spicePaid);
		}
		const int emperorPaid = revivedByEmperor * spiceCostPerPaidRevive;
		if (emperorPaid > 0) {
			emperor->removeSpice(emperorPaid);
		}
		if (revivedNormalTotal > 0) {
			player->reviveUnits(revivedNormalTotal);
		}
		if (revivedEliteTotal > 0) {
			player->reviveEliteUnits(revivedEliteTotal);
		}

		if (fremenGift) {
			ctx.announce(EventType::FACTION_ABILITY_USED,
				"Fremen let their ally " + name + " revive up to 3 forces for free", "Fremen");
		}
		if (revivedByEmperor > 0) {
			ctx.announce(EventType::FACTION_ABILITY_USED,
				"Emperor pays " + std::to_string(emperorPaid) + " spice to revive " +
					countOf(revivedByEmperor, "force", "forces") + " of their ally " + name,
				"Emperor");
		}
		if (ctx.logger) {
			std::string msg = name + " revives " + countOf(totalRevived, "force", "forces") + " (" +
				std::to_string(revivedForFree) + " free";
			if (revivedPaid > 0) {
				msg += ", " + std::to_string(revivedPaid) + " for " + std::to_string(spicePaid) + " spice";
			}
			if (revivedByEmperor > 0) {
				msg += ", " + std::to_string(revivedByEmperor) + " paid by the Emperor";
			}
			msg += ")";

			Event e(EventType::FORCES_REVIVED,
				msg,
				ctx.turnNumber, "REVIVAL");
			e.playerFaction = name;
			e.unitCount = totalRevived;
			e.spiceValue = spicePaid;
			e.details = {{"free", std::to_string(revivedForFree)}, {"paid", std::to_string(revivedPaid)},
				{"spice", std::to_string(spicePaid)}};
			if (revivedByEmperor > 0) e.details["emperor"] = std::to_string(revivedByEmperor);
			ctx.logger->logEvent(e);
		}
	}
	if (!anyone) ctx.announce(EventType::FORCES_REVIVED, "Nobody revives forces or leaders this turn");
}
