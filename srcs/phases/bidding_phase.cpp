#include <phases/bidding_phase.hpp>
#include <phases/phase_context.hpp>
#include "phases/deals.hpp"
#include <cards/treachery_deck.hpp>
#include <player.hpp>
#include <set>
#include <random>
#include <algorithm>
#include "events/event.hpp"
#include "logger/event_logger.hpp"
#include "interaction/interaction_adapter.hpp"
#include "phases/ai_cards.hpp"
#include "reactions/reaction_engine.hpp"
#include "reactions/truthtrance.hpp"
#include <iostream>

namespace {
void announcePass(PhaseContext& ctx, Player* player) {
	ctx.announce(EventType::PLAYER_PASSED, player->getFactionName() + " passes", player->getFactionName());
}

void announceBid(PhaseContext& ctx, Player* player, int bid) {
	ctx.announce(EventType::BID_PLACED, player->getFactionName() + " bids " + std::to_string(bid),
		player->getFactionName(), "", {{"bid", std::to_string(bid)}});
}
} // namespace

void BiddingPhase::execute(PhaseContext& ctx) {
	if (ctx.logger) {
		ctx.logger->logDebug("BIDDING Phase");
	}

	// House rules (#124): spice gifts and card trades, before hands count.
	playerDeals(ctx);
	Truthtrance::offer(ctx);

	// Get view for this phase
	auto view = ctx.getBiddingView();

	// Step 1: Declare hand counts (for transparency)
	if (ctx.logger) {
		ctx.logger->logDebug("=== Declaration ===");
	}
	// Players who can bid (< 4 cards), the First Player first (rulebook).
	std::vector<int> eligiblePlayers;
	
	for (int i : ctx.turnOrder) {
		int handCount = view.players[i]->getTreacheryCards().size();
		FactionAbility* ability = ctx.getAbility(i);
		int maxCards = (ability) ? ability->getMaxTreacheryCards() : 4;
		
		std::string playerStatus = view.players[i]->getFactionName() + ": " + std::to_string(handCount) + "/" + std::to_string(maxCards) + " cards";
		
		if (handCount >= maxCards) {
			playerStatus += " (MUST PASS)";
		} else {
			eligiblePlayers.push_back(i);
		}
		if (ctx.logger) {
			ctx.logger->logDebug(playerStatus);
		}
	}

	// Step 2: If no eligible players, bidding phase ends
	if (eligiblePlayers.empty()) {
		if (ctx.logger) {
			ctx.logger->logDebug("No players eligible to bid (all at 4 card limit)");
		}
		return;
	}

	// Alliances (#107): the Emperor may give their ally spice, then allies
	// say how much of their spice the other may bid with.
	offerEmperorGift(ctx);
	allySupport.ask(ctx, "bids");
	allySupport.askBacking(ctx);

	// Step 3: Dealer deals cards (one for each eligible player)
	if (ctx.logger) {
		ctx.logger->logDebug("=== Dealing Cards ===");
	}
	std::vector<treacheryCard> auctionCards;
	for (size_t i = 0; i < eligiblePlayers.size() && view.treacheryDeck.canDraw(); ++i) {
		treacheryCard card = view.treacheryDeck.drawCard();
		auctionCards.push_back(card);
		if (ctx.logger) {
			ctx.logger->logDebug("Card " + std::to_string(i + 1) + " dealt (face down)");
		}
	}

	// Cards nobody buys go back on top of the deck, the passed one first (rulebook).
	auto returnUnsold = [&](size_t from) {
		view.treacheryDeck.returnToTop({auctionCards.begin() + static_cast<std::ptrdiff_t>(from), auctionCards.end()});
	};

	// Step 4: Auction each card
	if (ctx.logger) {
		ctx.logger->logDebug("=== Auction ===");
	}
	int startingBidderIndex = 0; // Index in eligiblePlayers, will rotate

	for (size_t cardIdx = 0; cardIdx < auctionCards.size(); ++cardIdx) {
		// Notify factions card-by-card at reveal time (Atreides prescience).
		for (size_t p = 0; p < ctx.players.size(); ++p) {
			FactionAbility* ability = ctx.getAbility(static_cast<int>(p));
			if (ability) {
				ability->onCardDealtForBidding(auctionCards[cardIdx], ctx);
			}
		}

		auctionCardNumber = static_cast<int>(cardIdx) + 1;
		auctionCardCount = static_cast<int>(auctionCards.size());
		auctionCardName = auctionCards[cardIdx].name;
		{
			const treacheryCardType t = auctionCards[cardIdx].type;
			auctionCardWorthless = t == treacheryCardType::WORTHLESS;
			auctionCardIsBattle = t == treacheryCardType::WEAPON_POISON || t == treacheryCardType::WEAPON_PROJECTILE ||
				t == treacheryCardType::WEAPON_SPECIAL || t == treacheryCardType::DEFENSE_POISON ||
				t == treacheryCardType::DEFENSE_PROJECTILE;
		}
		// Build bidders for this card (skip players who became full during earlier auctions).
		std::vector<int> eligibleThisCard;
		for (int pIdx : eligiblePlayers) {
			FactionAbility* ability = ctx.getAbility(static_cast<size_t>(pIdx));
			int maxCards = (ability) ? ability->getMaxTreacheryCards() : 4;
			if (static_cast<int>(view.players[pIdx]->getTreacheryCards().size()) < maxCards) {
				eligibleThisCard.push_back(pIdx);
			}
		}

		// Cards are auctioned face down; Atreides prescience sees each one.
		std::string bidders;
		for (int pIdx : eligibleThisCard) bidders += (bidders.empty() ? "" : ",") + view.players[pIdx]->getFactionName();
		const int atreides = ctx.playerOf("Atreides");
		const std::string upMsg = "Card " + std::to_string(cardIdx + 1) + " of " +
			std::to_string(auctionCards.size()) + " up for auction";
		ctx.announceSecret(EventType::BIDDING_STARTED, upMsg,
			upMsg + " (Atreides foresee: " + auctionCards[cardIdx].name + ")",
			atreides >= 0 ? std::vector<int>{atreides} : std::vector<int>{}, "", "",
			{{"card_number", std::to_string(cardIdx + 1)}, {"card_count", std::to_string(auctionCards.size())}, {"bidders", bidders}},
			{{"card", auctionCards[cardIdx].name}});

		if (eligibleThisCard.empty()) {
			if (ctx.logger) {
				ctx.logger->logDebug("No eligible bidders remain. Ending bidding phase.");
			}
			returnUnsold(cardIdx);
			return;
		}

		// Find next starting player by rotating seats, skipping those now full.
		int startingPlayer = -1;
		for (size_t offset = 0; offset < eligiblePlayers.size(); ++offset) {
			int probeIdx = static_cast<int>((startingBidderIndex + offset) % eligiblePlayers.size());
			int probePlayer = eligiblePlayers[probeIdx];
			if (std::find(eligibleThisCard.begin(), eligibleThisCard.end(), probePlayer) != eligibleThisCard.end()) {
				startingPlayer = probePlayer;
				startingBidderIndex = probeIdx;
				break;
			}
		}

		if (startingPlayer < 0) {
			if (ctx.logger) {
				ctx.logger->logDebug("No valid starting bidder found. Ending bidding phase.");
			}
			returnUnsold(cardIdx);
			return;
		}

		// Run bidding for this card
		int winner = biddingRoundForCard(ctx, startingPlayer, eligibleThisCard);

		if (winner == -1) {
			// Everyone passed on this card - return all remaining cards to deck and END bidding
			ctx.announce(EventType::BIDDING_ENDED,
				"Everyone passed: bidding ends, the remaining cards go back on top of the deck");
			returnUnsold(cardIdx);
			return;
		}

		// Award card to winner (face down: the log doesn't name it).
		view.players[winner]->addTreacheryCard(auctionCards[cardIdx].name);
		// The winner and Atreides (who saw it come up) know the card.
		const std::string winnerName = view.players[winner]->getFactionName();
		const std::string paid = wonWithKarama ? std::string(" without paying")
			: " for " + std::to_string(lastWinningBid) + " spice";
		ctx.announceSecret(EventType::CARD_WON,
			winnerName + " wins card " + std::to_string(cardIdx + 1) + paid,
			winnerName + " wins " + auctionCards[cardIdx].name + paid,
			{winner, atreides}, winnerName, "",
			{{"card_number", std::to_string(cardIdx + 1)}, {"price", std::to_string(lastWinningBid)}},
			{{"card", auctionCards[cardIdx].name}});
		
		// Notify faction about winning a card (Harkonnen draws bonus card here)
		FactionAbility* winnerAbility = ctx.getAbility(winner);
		if (winnerAbility) {
			winnerAbility->onCardWonAtAuction(ctx);
		}
		
		// The next card is opened by the player to the right of who opened this one.
		startingBidderIndex = (startingBidderIndex + 1) % static_cast<int>(eligiblePlayers.size());
	}

	ctx.announce(EventType::BIDDING_ENDED, "All cards auctioned");
}

int BiddingPhase::biddingRoundForCard(PhaseContext& ctx, int startingPlayerIndex, 
                                       const std::vector<int>& eligiblePlayers) {
	auto view = ctx.getBiddingView();

	std::set<int> activeBidders(eligiblePlayers.begin(), eligiblePlayers.end());

	if (activeBidders.empty()) {
		return -1;
	}

	int currentBid = 0;
	int highestBidder = -1;
	// Set cursor one slot before starter so first getNextActivePlayer() returns starter.
	int currentPlayerIndex = (startingPlayerIndex - 1 + static_cast<int>(view.players.size())) % static_cast<int>(view.players.size());
	bool anyoneRaised = false;
	int playersOfferedThisRound = 0;
	int totalEligible = activeBidders.size();

	// First, give everyone a chance to bid initially
	// Then continue bidding with remaining players until only 1 remains
	while (!activeBidders.empty()) {
		// Get next active player in round-robin
		currentPlayerIndex = getNextActivePlayer(activeBidders, currentPlayerIndex, view.players.size());

		if (currentPlayerIndex < 0) {
			break;
		}

		playersOfferedThisRound++;

		// Player decides: bid or pass
		int newBid = currentBid;
		auctionHighBidder = highestBidder;
		auctionStillIn = activeBidders;
		bool raises = askPlayerToBid(ctx, currentPlayerIndex, currentBid, newBid);

		if (raises) {
			currentBid = newBid;
			highestBidder = currentPlayerIndex;
			anyoneRaised = true;
		} else {
			// Player passes - remove from active bidders
			activeBidders.erase(currentPlayerIndex);
		}

		// If this was the first round and everyone passed without anyone raising, end bidding
		if (playersOfferedThisRound >= totalEligible && !anyoneRaised) {
			if (ctx.logger) {
				ctx.logger->logDebug("Everyone passed on this card.");
			}
			return -1;
		}

		// If only 1 player remains and someone has raised, they win
		if (activeBidders.size() == 1 && anyoneRaised) {
			highestBidder = *activeBidders.begin();
			int spiceBefore = view.players[highestBidder]->getSpice();
			wonWithKarama = takesWithKarama(ctx, highestBidder, currentBid);
			if (wonWithKarama) currentBid = 0;
			if (currentBid > 0) {
				allySupport.pay(ctx, highestBidder, currentBid,
					view.players[highestBidder]->getFactionName() + "'s card");
				for (size_t i = 0; i < ctx.players.size(); ++i) {
					FactionAbility* ability = ctx.getAbility(i);
					if (ability) {
						ability->onOtherFactionPaidForCard(ctx, highestBidder, currentBid);
					}
				}
			}
			int spiceAfter = view.players[highestBidder]->getSpice();
			lastWinningBid = currentBid;
			
			if (ctx.logger) {
				std::string winMsg = "Winner: " + view.players[highestBidder]->getFactionName() + 
					" (bid: " + std::to_string(currentBid) + " spice)";
				if (currentBid > 0) {
					winMsg += " - pays " + std::to_string(currentBid) + " spice (" + 
						std::to_string(spiceBefore) + " -> " + std::to_string(spiceAfter) + ")";
				}
				ctx.logger->logDebug(winMsg);
			}
			
			return highestBidder;
		}
	}

	return -1;
}

// Karama (card text): bid more spice than you have, and take the card without
// paying for it. Below that, the winner may still choose to. The AI bids
// within its means, and plays it when the price is worth the card.
bool BiddingPhase::takesWithKarama(PhaseContext& ctx, int winner, int price) {
	if (price <= 0 || !ReactionEngine::holdsKarama(ctx, winner)) return false;
	const bool canPay = price <= allySupport.buyingPower(ctx, winner);
	if (canPay && !ctx.askYesNo(winner, "bidding.karama",
			"You win this card for " + std::to_string(price) + " spice. Play a Karama to take it without paying?",
			price >= AiCards::karamaWorth(ctx, winner),
			{{"price", std::to_string(price)}})) {
		return false;
	}
	return ReactionEngine::playKarama(ctx, winner, "takes the card without paying");
}

int BiddingPhase::getNextActivePlayer(const std::set<int>& activePlayers, int currentIndex, int) {
	// Find next active player after currentIndex in round-robin
	auto it = activePlayers.upper_bound(currentIndex);

	if (it != activePlayers.end()) {
		return *it;
	}

	// Wrap around to start
	if (!activePlayers.empty()) {
		return *activePlayers.begin();
	}

	return -1;
}

bool BiddingPhase::askPlayerToBid(PhaseContext& ctx, int playerIndex, int currentBid, int& newBid) {
	auto view = ctx.getBiddingView();
	Player* player = view.players[playerIndex];

	if (IInteractionAdapter* adapter = ctx.adapterFor(playerIndex)) {
		// Can't outbid: passing is the only answer, so don't ask.
		const int canSpend = allySupport.buyingPower(ctx, playerIndex);
		const int allySpice = allySupport.fromAlly(ctx, playerIndex);
		const int backerSpice = allySupport.fromBacker(ctx, playerIndex);
		// With a Karama they may bid past their means (by at most 10 at a time).
		const bool karama = ReactionEngine::holdsKarama(ctx, playerIndex);
		const int maxBid = karama ? std::max(canSpend, currentBid + 10) : canSpend;
		if (maxBid <= currentBid) {
			announcePass(ctx, player);
			return false;
		}
		DecisionRequest req;
		req.kind = "int";
		req.actor_index = playerIndex;
		req.topic = "bidding.bid";
		req.prompt = player->getFactionName() + "'s bid (current: " +
			std::to_string(currentBid) + ", your spice: " + std::to_string(player->getSpice()) +
			(allySpice > 0 ? " + " + std::to_string(allySpice) + " from your ally" : "") +
			(backerSpice > 0 ? " + " + std::to_string(backerSpice) + " from the Emperor" : "") +
			(karama ? "; with your Karama you may bid more than you have, and then take the card without paying" : "") +
			"). Enter amount (0 to pass): ";
		req.int_min = 0;
		req.int_max = maxBid;
		// Everything a bidding screen shows, so it never parses the prompt.
		FactionAbility* ability = ctx.getAbility(playerIndex);
		std::string stillIn;
		for (int p : auctionStillIn) {
			stillIn += (stillIn.empty() ? "" : ",") + view.players[p]->getFactionName();
		}
		req.context = {
			{"card_number", std::to_string(auctionCardNumber)},
			{"card_count", std::to_string(auctionCardCount)},
			{"current_bid", std::to_string(currentBid)},
			{"high_bidder", auctionHighBidder >= 0 ? view.players[auctionHighBidder]->getFactionName() : ""},
			{"still_in", stillIn},
			{"spice", std::to_string(player->getSpice())},
			{"ally_spice", std::to_string(allySpice)},
			{"backer_spice", std::to_string(backerSpice)},
			{"hand", std::to_string(player->getTreacheryCards().size())},
			{"hand_limit", std::to_string(ability ? ability->getMaxTreacheryCards() : 4)},
		};
		if (karama) req.context["karama"] = "1";
		// Atreides prescience: they see the card being auctioned.
		if (player->getFactionName() == "Atreides") req.context["card"] = auctionCardName;
		auto resp = adapter->requestDecision(req);
		if (!resp || !resp->valid) return false;

		int bid = 0;
		try { bid = std::stoi(resp->payload_json); } catch (...) {}

		if (bid == 0) {
			announcePass(ctx, player);
			return false;
		}
		if (bid <= currentBid || bid > maxBid) {
			// adapter validated range 0..spice; re-request would loop — treat as pass
			if (ctx.logger) ctx.logger->logDebug(player->getFactionName() + " bid " + std::to_string(bid) + " is not a raise.");
			announcePass(ctx, player);
			return false;
		}
		announceBid(ctx, player, bid);
		newBid = bid;
		return true;
	} else {
		// AI decision
		return aiDecideToBid(ctx, playerIndex, currentBid, newBid);
	}
}

bool BiddingPhase::aiDecideToBid(PhaseContext& ctx, int playerIndex, int currentBid, int& newBid) {
	auto view = ctx.getBiddingView();
	Player* player = view.players[playerIndex];

	// If player doesn't have spice to bid higher (with their ally's help), must pass
	const int canSpend = allySupport.buyingPower(ctx, playerIndex);
	if (canSpend <= currentBid) {
		announcePass(ctx, player);
		return false;
	}

	// AI (#71): what a card is worth to it. More with an empty hand, less
	// with a full one; spice is kept for shipping and revival. Atreides see
	// the card: a worthless one is worth nothing, a weapon or defense more.
	const int hand = static_cast<int>(player->getTreacheryCards().size());
	FactionAbility* ability = ctx.getAbility(playerIndex);
	const int handLimit = ability ? ability->getMaxTreacheryCards() : 4;
	int worth = 1 + (handLimit - hand);                  // 1..5
	if (player->getFactionName() == "Atreides") {
		if (auctionCardWorthless) worth = 0;
		else if (auctionCardIsBattle) worth += 3;
	}
	std::uniform_int_distribution<> noise(-1, 2);
	worth += noise(view.rng);
	// Keep spice back: a third of it, at most 5, unless the hand is empty.
	const int keep = hand == 0 ? 0 : std::min(5, canSpend / 3);
	const int limit = std::min(worth, canSpend - keep);
	if (limit <= currentBid) {
		announcePass(ctx, player);
		return false;
	}

	// Raise by 1-2 spice, never past the limit.
	std::uniform_int_distribution<> bidIncrementDist(1, 2);
	int bid = std::min(limit, currentBid + bidIncrementDist(view.rng));

	announceBid(ctx, player, bid);
	newBid = bid;
	return true; // Raise
}
