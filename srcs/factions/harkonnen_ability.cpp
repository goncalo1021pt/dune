#include "factions/harkonnen_ability.hpp"
#include "player.hpp"
#include "phases/phase_context.hpp"
#include "cards/treachery_deck.hpp"
#include "map.hpp"
#include "events/event.hpp"
#include "logger/event_logger.hpp"
#include "interaction/interaction_adapter.hpp"
#include "reactions/reaction_engine.hpp"
#include <algorithm>
#include <iostream>

std::string HarkonnenAbility::getFactionName() const {
	return "Harkonnen";
}

int HarkonnenAbility::getFreeRevivalsPerTurn() const {
	return 2;
}

int HarkonnenAbility::getMaxTreacheryCards() const {
	return 8;  // Harkonnen can hold 8 cards (vs 4 for others)
}

int HarkonnenAbility::getStartingTreacheryCardCount() const {
	return 2;  // Harkonnen start with 2 cards (vs 1 for others)
}

bool HarkonnenAbility::keepsAllTraitorCards() const {
	return true;  // Harkonnen keep ALL traitor cards they draw
}

void HarkonnenAbility::onCardWonAtAuction(PhaseContext& ctx) {
	// Find Harkonnen player (the one calling this will be the winning bidder, but we verify)
	int harkonnenIndex = -1;
	for (size_t i = 0; i < ctx.players.size(); ++i) {
		if (ctx.players[i]->getFactionAbility()->getFactionName() == "Harkonnen") {
			harkonnenIndex = i;
			break;
		}
	}
	
	if (harkonnenIndex < 0) return;
	
	Player* harkonnen = ctx.players[harkonnenIndex];
	int currentHandSize = harkonnen->getTreacheryCards().size();
	
	if (currentHandSize < getMaxTreacheryCards() && ctx.treacheryDeck.canDraw()) {
		treacheryCard bonusCard = ctx.treacheryDeck.drawCard();
		harkonnen->addTreacheryCard(bonusCard.name);
		
		// The card is drawn face down: only Harkonnen knows it.
		const std::string count = " (now " + std::to_string(harkonnen->getTreacheryCards().size()) + " cards)";
		ctx.announceSecret(EventType::CARD_WON, "Harkonnen draws a bonus card" + count,
			"Harkonnen draws " + bonusCard.name + " as a bonus card" + count, {harkonnenIndex}, "Harkonnen");
	} else if (currentHandSize >= getMaxTreacheryCards()) {
		ctx.announce(EventType::CARD_WON, "Harkonnen holds 8 cards: no bonus card", "Harkonnen");
	}
}

void HarkonnenAbility::setupAtStart(Player* player) {
	if (player == nullptr) return;
	player->setSpice(10);  // Harkonnen start with 10 spice
}

void HarkonnenAbility::placeStartingForces(PhaseContext& ctx) {
	// Find Harkonnen player index
	int harkonnenIndex = -1;
	for (size_t i = 0; i < ctx.players.size(); ++i) {
		if (ctx.players[i]->getFactionAbility()->getFactionName() == "Harkonnen") {
			harkonnenIndex = i;
			break;
		}
	}
	
	if (harkonnenIndex < 0) return;
	
	Player* harkonnen = ctx.players[harkonnenIndex];
	
	// Place 10 units in Carthag (sector -1 auto-selects first sector)
	ctx.map.addUnitsToTerritory("Carthag", harkonnenIndex, 10, 0, -1);
	harkonnen->deployUnits(10);
	
	// Remaining 10 units in reserve
}

// Rulebook: after winning a battle the Harkonnen take a random leader from
// the loser (not one used in another territory this turn), and either kill it
// for 2 spice or keep it to fight with once.
void HarkonnenAbility::onBattleWon(PhaseContext& ctx, int opponentIndex, const std::string& territory) {
	if (opponentIndex < 0 || opponentIndex >= static_cast<int>(ctx.players.size())) return;
	const int harkonnenIndex = ctx.playerOf("Harkonnen");
	if (harkonnenIndex < 0) return;
	Player* opponent = ctx.players[opponentIndex];
	const std::string from = opponent->getFactionName();

	std::vector<Leader>& leaders = opponent->getAliveLeadersMutable();
	std::vector<size_t> eligible;
	for (size_t i = 0; i < leaders.size(); ++i) {
		if (!leaders[i].hasBattled || leaders[i].battleTerritory == territory) eligible.push_back(i);
	}
	if (eligible.empty()) {
		ctx.announce(EventType::BATTLE_RESOLVED, "Harkonnen find no leader to capture", "Harkonnen");
		return;
	}

	// Karama-block opportunity: any opponent (including the freshly-defeated
	// loser) may cancel this Capture use. Skipped if there's nothing to
	// capture so we don't issue spurious prompts.
	if (ctx.reactions && ctx.reactions->dispatchKaramaBlock(ctx, harkonnenIndex, "Capture")) {
		return;
	}

	std::uniform_int_distribution<size_t> pick(0, eligible.size() - 1);
	const size_t index = eligible[pick(ctx.rng)];
	Leader captured = leaders[index];
	leaders.erase(leaders.begin() + static_cast<std::ptrdiff_t>(index));
	captured.capturedFrom = opponentIndex;
	addCapturedLeader(captured);
	// Only the two of them see which leader it is.
	const std::vector<int> knownBy{harkonnenIndex, opponentIndex};
	ctx.announceSecret(EventType::BATTLE_RESOLVED, "Harkonnen capture a leader from " + from,
		"Harkonnen capture " + captured.name + " from " + from, knownBy, "Harkonnen");

	// The AI kills the weak ones.
	const bool kill = ctx.askYesNo(harkonnenIndex, "harkonnen.kill_captured",
		"You captured " + captured.name + " (strength " + std::to_string(captured.power) + ") from " + from +
			". Kill them for 2 spice? Otherwise they may fight for you once.",
		captured.power <= 2, {{"leader", captured.name}, {"from", from}});
	if (!kill) return;
	killCapturedLeader(ctx, captured.name, /*inSecret=*/true);
	ctx.players[harkonnenIndex]->addSpice(2);
	ctx.announceSecret(EventType::BATTLE_RESOLVED, "Harkonnen kill the captured leader for 2 spice",
		"Harkonnen kill the captured " + captured.name + " for 2 spice", knownBy, "Harkonnen");
}

// --- Captured leaders ---
const std::vector<Leader>& HarkonnenAbility::getCapturedLeaders() const {
	return capturedLeaders;
}

void HarkonnenAbility::addCapturedLeader(const Leader& leader) {
	capturedLeaders.push_back(leader);
}

void HarkonnenAbility::fieldCapturedLeader(const std::string& name, const std::string& territory) {
	for (Leader& l : capturedLeaders) {
		if (l.name != name) continue;
		l.hasBattled = true;
		l.battleTerritory = territory;
		l.usedByCaptor = true;
	}
}

namespace {
// As its owner gets it back.
Leader freed(Leader l) {
	l.capturedFrom = -1;
	l.usedByCaptor = false;
	return l;
}
} // namespace

bool HarkonnenAbility::killCapturedLeader(PhaseContext& ctx, const std::string& name, bool inSecret) {
	for (size_t i = 0; i < capturedLeaders.size(); ++i) {
		if (capturedLeaders[i].name != name) continue;
		Leader l = capturedLeaders[i];
		l.faceDown = inSecret;
		capturedLeaders.erase(capturedLeaders.begin() + static_cast<std::ptrdiff_t>(i));
		ctx.players[l.capturedFrom]->addDeadLeader(freed(l));
		return true;
	}
	return false;
}

void HarkonnenAbility::returnCapturedLeaders(PhaseContext& ctx) {
	const int harkonnen = ctx.playerOf("Harkonnen");
	const bool all = harkonnen >= 0 && ctx.players[harkonnen]->getAliveLeaders().empty();
	std::vector<Leader> kept;
	for (const Leader& l : capturedLeaders) {
		if (!all && !l.usedByCaptor) {
			kept.push_back(l);
			continue;
		}
		Player* owner = ctx.players[l.capturedFrom];
		owner->addLeader(freed(l));
		ctx.announce(EventType::FACTION_ABILITY_USED,
			"Harkonnen return " + l.name + " to " + owner->getFactionName(), "Harkonnen", "",
			{{"leader", l.name}, {"to", owner->getFactionName()}});
	}
	capturedLeaders = std::move(kept);
}

void HarkonnenAbility::resetCapturedLeaders() {
	for (Leader& l : capturedLeaders) {
		l.hasBattled = false;
		l.battleTerritory.clear();
	}
}
