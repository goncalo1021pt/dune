#include "phases/choam_charity_phase.hpp"
#include "player.hpp"
#include "events/event.hpp"
#include "logger/event_logger.hpp"

void ChoamCharityPhase::execute(PhaseContext& ctx) {
	if (ctx.logger) {
		ctx.logger->logDebug("CHOAM_CHARITY Phase");
	}
	auto view = ctx.getChoamCharityView();
	bool anyone = false;
	for (size_t i = 0; i < view.players.size(); ++i) {
		int currentSpice = view.players[i]->getSpice();
		FactionAbility* ability = ctx.getAbility(i);
		const bool advancedAlwaysCharity =
			ctx.featureSettings.beneGesseritCharity && ability && ability->alwaysReceivesCharity();

		int charityAmount = 0;
		if (advancedAlwaysCharity) {
			charityAmount = 2;
		} else if (currentSpice <= 1) {
			charityAmount = 2 - currentSpice;
		}

		if (charityAmount > 0) {
			anyone = true;
			view.players[i]->addSpice(charityAmount);
			
			if (ctx.logger) {
				Event e(EventType::SPICE_CHARITY, 
					view.players[i]->getFactionName() + " receives " + std::to_string(charityAmount) + " spice in CHOAM Charity",
					ctx.turnNumber, "CHOAM_CHARITY");
				e.playerFaction = view.players[i]->getFactionName();
				e.spiceValue = charityAmount;
				ctx.logger->logEvent(e);
			}
		}
	}
	if (!anyone) ctx.announce(EventType::SPICE_CHARITY, "Nobody needs CHOAM Charity this turn");
}
