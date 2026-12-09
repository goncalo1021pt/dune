#include "phases/revival_phase.hpp"
#include "player.hpp"
#include <algorithm>
#include "events/event.hpp"
#include "logger/event_logger.hpp"
#include "settings.hpp"
#include "map.hpp"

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

	for (size_t i = 0; i < view.players.size(); ++i) {
		Player* player = view.players[i];
		const std::string name = player->getFactionName();
		int destroyedNormal = player->getUnitsDestroyed();
		int destroyedElite = player->getEliteUnitsDestroyed();
		int destroyedTotal = destroyedNormal + destroyedElite;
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
			revivedPaid = std::min({destroyedAfterFree, affordablePaidRevives, revivalLimit - revivedForFree});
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

		// Normal forces come back first, then elite ones.
		int revivedNormalTotal = std::min(totalRevived, destroyedNormal);
		int revivedEliteTotal = totalRevived - revivedNormalTotal;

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
			ctx.logger->logEvent(e);
		}
	}
}
