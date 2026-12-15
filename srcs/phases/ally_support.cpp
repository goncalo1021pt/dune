#include "phases/ally_support.hpp"
#include "phases/phase_context.hpp"
#include "events/event.hpp"
#include "map.hpp"
#include "player.hpp"

#include <algorithm>
#include <limits>

void AllySupport::ask(PhaseContext& ctx, const std::string& purpose) {
	offered_.assign(static_cast<size_t>(ctx.playerCount), 0);
	payee_ = ctx.playerOf(purpose == "bids" ? "Emperor" : "Spacing Guild");
	for (int i = 0; i < ctx.playerCount; ++i) {
		const int ally = ctx.map.allyOf(i);
		const int spice = ctx.players[i]->getSpice();
		if (ally < 0) continue;
		const std::string allyName = ctx.players[ally]->getFactionName();
		if (i == payee_) {
			// It all comes back, so it's all or nothing, and counts what they
			// receive during the phase too.
			if (ctx.askYesNo(i, "ally.share",
					"May your ally " + allyName + " pay for " + purpose +
						" with your spice this phase? What they pay comes straight back to you.",
					true, {{"ally", allyName}, {"purpose", purpose}})) {
				offered_[static_cast<size_t>(i)] = std::numeric_limits<int>::max();
			}
			continue;
		}
		if (spice <= 0) continue;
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
	return ctx.players[playerIndex]->getSpice() + fromAlly(ctx, playerIndex) + fromBacker(ctx, playerIndex);
}

int AllySupport::fromBacker(const PhaseContext& ctx, int playerIndex) const {
	const int emperor = ctx.playerOf("Emperor");
	if (emperor < 0 || playerIndex != backed_) return 0;
	return std::min(backing_, ctx.players[emperor]->getSpice());
}

void AllySupport::askBacking(PhaseContext& ctx) {
	backed_ = -1;
	backing_ = 0;
	const int emperor = ctx.playerOf("Emperor");
	if (!ctx.featureSettings.emperorBacksBids || emperor < 0) return;
	const int spice = ctx.players[emperor]->getSpice();
	if (spice <= 0) return;
	std::vector<std::string> options{"Nobody"};
	std::vector<int> seats{-1};
	int aiPick = 0, poorest = 3;
	for (int i = 0; i < ctx.playerCount; ++i) {
		if (i == emperor || i == ctx.map.allyOf(emperor)) continue;
		options.push_back(ctx.players[i]->getFactionName());
		seats.push_back(i);
		if (spice >= 12 && ctx.players[i]->getSpice() < poorest) {
			poorest = ctx.players[i]->getSpice();
			aiPick = static_cast<int>(seats.size()) - 1;
		}
	}
	const int pick = ctx.askChoice(emperor, "emperor.back_bids",
		"Whose bids do you back with your spice this phase? (you have " + std::to_string(spice) + ")", options, aiPick);
	if (pick <= 0) return;
	const std::string name = options[static_cast<size_t>(pick)];
	const int amount = ctx.askNumber(emperor, "emperor.back_amount",
		"How much of your " + std::to_string(spice) + " spice may " + name + " bid with this phase?",
		0, spice, 4, {{"player", name}});
	if (amount <= 0) return;
	backed_ = seats[static_cast<size_t>(pick)];
	backing_ = amount;
	ctx.announce(EventType::FACTION_ABILITY_USED,
		"Emperor backs " + name + "'s bids with up to " + std::to_string(amount) + " spice", "Emperor", "",
		{{"player", name}, {"amount", std::to_string(amount)}});
}

void AllySupport::pay(PhaseContext& ctx, int playerIndex, int amount, const std::string& what) {
	if (amount <= 0) return;
	Player* buyer = ctx.players[playerIndex];
	// The buyer's own spice goes first, unless their ally is the one being paid:
	// then the ally's spice goes first, as it returns at once.
	const int ally = ctx.map.allyOf(playerIndex);
	const bool returns = ally >= 0 && ally == payee_;
	const int allyFirst = returns ? std::min(amount, fromAlly(ctx, playerIndex)) : 0;
	const int own = std::min(amount - allyFirst, buyer->getSpice());
	const int rest = returns ? allyFirst : std::min(amount - own, fromAlly(ctx, playerIndex));
	const int backed = std::min(amount - own - rest, fromBacker(ctx, playerIndex));
	buyer->removeSpice(own);
	auto contribute = [&](int payer, int spice) {
		ctx.players[payer]->removeSpice(spice);
		const std::string name = ctx.players[payer]->getFactionName();
		ctx.announce(EventType::FACTION_ABILITY_USED,
			name + " pays " + std::to_string(spice) + " spice toward " + what, name, "",
			{{"ally", buyer->getFactionName()}, {"amount", std::to_string(spice)}});
	};
	if (rest > 0) {
		if (!returns) offered_[static_cast<size_t>(ally)] -= rest;
		contribute(ally, rest);
	}
	if (backed > 0) {
		backing_ -= backed;
		contribute(ctx.playerOf("Emperor"), backed);
	}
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
