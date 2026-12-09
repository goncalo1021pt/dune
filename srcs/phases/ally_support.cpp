#include "phases/ally_support.hpp"
#include "phases/phase_context.hpp"
#include "events/event.hpp"
#include "map.hpp"
#include "player.hpp"

#include <algorithm>

void AllySupport::ask(PhaseContext& ctx, const std::string& purpose) {
	offered_.assign(static_cast<size_t>(ctx.playerCount), 0);
	for (int i = 0; i < ctx.playerCount; ++i) {
		const int ally = ctx.map.allyOf(i);
		const int spice = ctx.players[i]->getSpice();
		if (ally < 0 || spice <= 0) continue;
		const std::string allyName = ctx.players[ally]->getFactionName();
		offered_[static_cast<size_t>(i)] = ctx.askNumber(i, "ally.support",
			"How much of your " + std::to_string(spice) + " spice may your ally " + allyName +
				" use for " + purpose + " this phase?",
			0, spice, spice / 2, {{"ally", allyName}, {"purpose", purpose}});
	}
}

int AllySupport::fromAlly(const PhaseContext& ctx, int playerIndex) const {
	const int ally = ctx.map.allyOf(playerIndex);
	if (ally < 0 || static_cast<size_t>(ally) >= offered_.size()) return 0;
	// Never more than the ally still has.
	return std::min(offered_[static_cast<size_t>(ally)], ctx.players[ally]->getSpice());
}

int AllySupport::buyingPower(const PhaseContext& ctx, int playerIndex) const {
	return ctx.players[playerIndex]->getSpice() + fromAlly(ctx, playerIndex);
}

void AllySupport::pay(PhaseContext& ctx, int playerIndex, int amount, const std::string& what) {
	if (amount <= 0) return;
	Player* buyer = ctx.players[playerIndex];
	const int own = std::min(amount, buyer->getSpice());
	const int rest = std::min(amount - own, fromAlly(ctx, playerIndex));
	buyer->removeSpice(own);
	if (rest <= 0) return;
	const int ally = ctx.map.allyOf(playerIndex);
	ctx.players[ally]->removeSpice(rest);
	offered_[static_cast<size_t>(ally)] -= rest;
	ctx.announce(EventType::FACTION_ABILITY_USED,
		ctx.players[ally]->getFactionName() + " pays " + std::to_string(rest) + " spice toward " + what,
		ctx.players[ally]->getFactionName(), "",
		{{"ally", buyer->getFactionName()}, {"amount", std::to_string(rest)}});
}

void offerEmperorGift(PhaseContext& ctx) {
	const int emperor = ctx.playerOf("Emperor");
	if (emperor < 0) return;
	const int ally = ctx.map.allyOf(emperor);
	const int spice = ctx.players[emperor]->getSpice();
	if (ally < 0 || spice <= 0) return;
	Player* allyPlayer = ctx.players[ally];
	// The AI tops up a poor ally when it is rich itself.
	const int aiGift = (allyPlayer->getSpice() < 4 && spice >= 12) ? 4 - allyPlayer->getSpice() : 0;
	const int gift = ctx.askNumber(emperor, "ally.gift",
		"Give spice to your ally " + allyPlayer->getFactionName() + "? (you have " + std::to_string(spice) +
			", they have " + std::to_string(allyPlayer->getSpice()) + ")",
		0, spice, aiGift, {{"ally", allyPlayer->getFactionName()}});
	if (gift <= 0) return;
	ctx.players[emperor]->removeSpice(gift);
	allyPlayer->addSpice(gift);
	ctx.announce(EventType::FACTION_ABILITY_USED,
		"Emperor gives their ally " + allyPlayer->getFactionName() + " " + std::to_string(gift) + " spice",
		"Emperor", "", {{"ally", allyPlayer->getFactionName()}, {"amount", std::to_string(gift)}});
}
