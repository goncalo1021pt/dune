#include "phases/deals.hpp"
#include "cards/treachery_deck.hpp"
#include "events/event.hpp"
#include "interaction/interaction_adapter.hpp"
#include "phases/phase_context.hpp"
#include "player.hpp"

#include <algorithm>
#include <string>
#include <vector>

namespace {

const char* const kNobody = "Nobody";
const char* const kNoTrade = "No trade";
const char* const kForSpice = "Spice";
const char* const kForCard = "One of their cards";
constexpr int kMaxOffersPerTurn = 3;
constexpr int kMaxPrice = 20;

std::string nameOf(const PhaseContext& ctx, int i) {
	return ctx.players[i]->getFactionName();
}

std::vector<std::string> othersThan(const PhaseContext& ctx, int playerIndex) {
	std::vector<std::string> out;
	for (int i = 0; i < ctx.playerCount; ++i) {
		if (i != playerIndex) out.push_back(nameOf(ctx, i));
	}
	return out;
}

// The distinct cards in a hand, by name.
std::vector<std::string> cardsOf(const Player* p) {
	std::vector<std::string> out;
	for (const std::string& c : p->getTreacheryCards()) {
		if (std::find(out.begin(), out.end(), c) == out.end()) out.push_back(c);
	}
	return out;
}

bool hasRoom(const PhaseContext& ctx, int i) {
	FactionAbility* ability = ctx.getAbility(i);
	const int limit = ability ? ability->getMaxTreacheryCards() : GameConstants::MAX_TREACHERY_CARDS;
	return static_cast<int>(ctx.players[i]->getTreacheryCards().size()) < limit;
}

// What a card is worth to an AI player, in spice.
int worthTo(const PhaseContext& ctx, int playerIndex, const std::string& card) {
	switch (getTreacheryTypeFromName(card)) {
		case treacheryCardType::WORTHLESS:
			return ctx.featureSettings.beneGesseritWorthlessKarama && nameOf(ctx, playerIndex) == "Bene Gesserit" ? 3 : 0;
		case treacheryCardType::SPECIAL_LEADER: return 2;
		case treacheryCardType::SPECIAL_STORM:
		case treacheryCardType::SPECIAL_MOVE:
		case treacheryCardType::SPECIAL: return 3;
		default: return 4;   // weapons and defenses
	}
}

// One question of a deal, asked of a human seat. Returns the answer, or
// kDecisionBack (also for an answer that isn't legal on a later question).
std::string ask(const PhaseContext& ctx, DecisionRequest req) {
	auto resp = ctx.adapterFor(req.actor_index)->requestDecision(req);
	const std::string fallback = req.allow_back ? kDecisionBack : "";
	if (!resp || !resp->valid) return fallback;
	const std::string& a = resp->payload_json;
	if (req.allow_back && a == kDecisionBack) return a;
	if (req.kind == "int") {
		try {
			return std::to_string(std::clamp(std::stoi(a), req.int_min, req.int_max));
		} catch (...) {
			return fallback;
		}
	}
	return std::find(req.options.begin(), req.options.end(), a) != req.options.end() ? a : fallback;
}

DecisionRequest question(int actor, const std::string& kind, const std::string& topic, const std::string& prompt,
	bool allowBack) {
	DecisionRequest req;
	req.kind = kind;
	req.actor_index = actor;
	req.topic = topic;
	req.prompt = prompt;
	req.allow_back = allowBack;
	return req;
}

void offerSpiceGift(PhaseContext& ctx, int giver) {
	Player* from = ctx.players[giver];
	if (!ctx.isHuman(giver) || from->getSpice() <= 0) return;
	while (true) {
		DecisionRequest who = question(giver, "select", "deal.spice_to",
			"Give some of your " + std::to_string(from->getSpice()) + " spice to another player?", false);
		who.options = othersThan(ctx, giver);
		who.options.insert(who.options.begin(), kNobody);
		const std::string to = ask(ctx, who);
		if (to.empty() || to == kNobody) return;

		DecisionRequest howMuch = question(giver, "int", "deal.spice_amount",
			"How much spice do you give to " + to + "? (you have " + std::to_string(from->getSpice()) + ")", true);
		howMuch.int_min = 0;
		howMuch.int_max = from->getSpice();
		howMuch.context = {{"player", to}};
		const std::string answer = ask(ctx, howMuch);
		if (answer == kDecisionBack) continue;
		const int amount = std::stoi(answer);
		if (amount <= 0) return;
		from->removeSpice(amount);
		ctx.players[ctx.playerOf(to)]->addSpice(amount);
		ctx.announce(EventType::PLAYER_DEAL,
			nameOf(ctx, giver) + " gives " + to + " " + std::to_string(amount) + " spice", nameOf(ctx, giver), "",
			{{"to", to}, {"spice", std::to_string(amount)}});
		return;
	}
}

struct Offer {
	std::string card;
	int partner = -1;
	bool forCard = false;
	int price = 0;
};

// The seller's questions: card, partner, what for, and the price.
bool makeOffer(const PhaseContext& ctx, int seller, Offer& offer) {
	enum Step { Card, Partner, For, Price };
	int step = Card;
	while (true) {
		const std::string to = offer.partner >= 0 ? nameOf(ctx, offer.partner) : "";
		std::string answer;
		switch (step) {
			case Card: {
				DecisionRequest q = question(seller, "select", "deal.card", "Offer one of your Treachery Cards in a trade?", false);
				q.options = cardsOf(ctx.players[seller]);
				q.options.insert(q.options.begin(), kNoTrade);
				answer = ask(ctx, q);
				if (answer.empty() || answer == kNoTrade) return false;
				offer.card = answer;
				step = Partner;
				break;
			}
			case Partner: {
				DecisionRequest q = question(seller, "select", "deal.partner", "Who do you offer " + offer.card + " to?", true);
				q.options = othersThan(ctx, seller);
				q.context = {{"card", offer.card}};
				answer = ask(ctx, q);
				if (answer == kDecisionBack) { step = Card; break; }
				offer.partner = ctx.playerOf(answer);
				step = For;
				break;
			}
			case For: {
				DecisionRequest q = question(seller, "select", "deal.for", "What do you want from " + to + " for " + offer.card + "?", true);
				q.context = {{"card", offer.card}, {"player", to}};
				// Hands stay within their limit, so a full one can only swap.
				if (hasRoom(ctx, offer.partner)) q.options.push_back(kForSpice);
				if (!ctx.players[offer.partner]->getTreacheryCards().empty()) q.options.push_back(kForCard);
				answer = ask(ctx, q);
				if (answer == kDecisionBack) { step = Partner; break; }
				offer.forCard = answer == kForCard;
				if (offer.forCard) return true;
				step = Price;
				break;
			}
			default: {
				DecisionRequest q = question(seller, "int", "deal.price",
					"How much spice do you ask " + to + " for " + offer.card + "? (0 gives it away)", true);
				q.int_max = kMaxPrice;   // a price they can't pay is simply refused
				q.context = {{"card", offer.card}, {"player", to}};
				answer = ask(ctx, q);
				if (answer == kDecisionBack) { step = For; break; }
				offer.price = std::stoi(answer);
				return true;
			}
		}
	}
}

void announceRefusal(const PhaseContext& ctx, int who, int other) {
	ctx.announce(EventType::PLAYER_DEAL, nameOf(ctx, who) + " turns down a trade with " + nameOf(ctx, other), nameOf(ctx, who));
}

void sellForSpice(PhaseContext& ctx, int seller, const Offer& o) {
	Player* buyer = ctx.players[o.partner];
	const std::string from = nameOf(ctx, seller), to = nameOf(ctx, o.partner);
	const std::string price = o.price > 0 ? std::to_string(o.price) + " spice" : "nothing";
	bool accepted = false;
	if (buyer->getSpice() >= o.price) {   // else refused, without saying why
		const int worth = worthTo(ctx, o.partner, o.card);
		accepted = ctx.askYesNo(o.partner, "deal.accept",
			from + " offers you " + o.card + " for " + price + " (you have " + std::to_string(buyer->getSpice()) +
				" spice). Accept?",
			worth > 0 && o.price <= worth && buyer->getSpice() - o.price >= 2,
			{{"card", o.card}, {"player", from}, {"price", std::to_string(o.price)}});
	}
	if (!accepted) return announceRefusal(ctx, o.partner, seller);
	ctx.players[seller]->removeTreacheryCard(o.card);
	buyer->addTreacheryCard(o.card);
	buyer->removeSpice(o.price);
	ctx.players[seller]->addSpice(o.price);
	ctx.announceSecret(EventType::PLAYER_DEAL, from + " trades a Treachery Card to " + to + " for " + price,
		from + " trades " + o.card + " to " + to + " for " + price, {seller, o.partner}, from, "",
		{{"to", to}, {"spice", std::to_string(o.price)}});
}

void swapCards(PhaseContext& ctx, int seller, const Offer& o) {
	Player* partner = ctx.players[o.partner];
	const std::string from = nameOf(ctx, seller), to = nameOf(ctx, o.partner);
	// The partner answers with a card, or no trade. An AI gives its least
	// useful card, and only one worth less to it than the card it gets.
	std::vector<std::string> options = cardsOf(partner);
	int aiPick = 0, least = worthTo(ctx, o.partner, o.card);
	for (size_t i = 0; i < options.size(); ++i) {
		const int worth = worthTo(ctx, o.partner, options[i]);
		if (worth < least) {
			least = worth;
			aiPick = static_cast<int>(i) + 1;
		}
	}
	options.insert(options.begin(), kNoTrade);
	const int pick = ctx.askChoice(o.partner, "deal.swap",
		from + " offers you " + o.card + " for one of your cards. Which do you offer back?", options, aiPick,
		{{"card", o.card}, {"player", from}});
	if (pick <= 0) return announceRefusal(ctx, o.partner, seller);
	const std::string back = options[static_cast<size_t>(pick)];
	if (!ctx.askYesNo(seller, "deal.confirm", to + " offers " + back + " for your " + o.card + ". Trade?", false,
			{{"card", o.card}, {"for_card", back}, {"player", to}})) {
		return announceRefusal(ctx, seller, o.partner);
	}
	ctx.players[seller]->removeTreacheryCard(o.card);
	partner->removeTreacheryCard(back);
	ctx.players[seller]->addTreacheryCard(back);
	partner->addTreacheryCard(o.card);
	ctx.announceSecret(EventType::PLAYER_DEAL, from + " and " + to + " swap a Treachery Card",
		from + " trades " + o.card + " to " + to + " for " + back, {seller, o.partner}, from, "", {{"to", to}});
}

void offerCardTrades(PhaseContext& ctx, int seller) {
	if (!ctx.isHuman(seller)) return;
	for (int n = 0; n < kMaxOffersPerTurn; ++n) {
		if (ctx.players[seller]->getTreacheryCards().empty()) return;
		Offer offer;
		if (!makeOffer(ctx, seller, offer)) return;
		if (offer.forCard) swapCards(ctx, seller, offer);
		else sellForSpice(ctx, seller, offer);
	}
}

} // namespace

void playerDeals(PhaseContext& ctx) {
	for (int i : ctx.turnOrder) {
		if (ctx.featureSettings.spiceGifts) offerSpiceGift(ctx, i);
		if (ctx.featureSettings.cardTrading) offerCardTrades(ctx, i);
	}
}
