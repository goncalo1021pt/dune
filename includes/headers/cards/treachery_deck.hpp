#pragma once

#include <vector>
#include <string>
#include <random>

enum class treacheryCardType {
	WEAPON_PROJECTILE,
	WEAPON_POISON,
	WEAPON_SPECIAL,
	DEFENSE_PROJECTILE,
	DEFENSE_POISON,
	SPECIAL_LEADER,
	SPECIAL_STORM,
	SPECIAL_MOVE,
	SPECIAL,
	WORTHLESS,
};


struct treacheryCard {
	int id; // Unique identifier for the card
	std::string name;
	treacheryCardType type;
	std::string description;
	// Future: cardType type, int cost, bool isTraitor, etc.
};

// Players hold cards by name: the type of the card with this name.
treacheryCardType getTreacheryTypeFromName(const std::string& cardName);

class TreacheryDeck {
	private:
		std::vector<treacheryCard> allCards;   // every card in the game
		std::vector<treacheryCard> deck;       // from deckIndex on: still to draw
		std::vector<std::string> discardPile;
		size_t deckIndex;
		std::mt19937& rng;
		// The discard pile becomes the deck. Cards in hands stay there.
		void reshuffle();

	public:
		TreacheryDeck(std::mt19937& rng_);

		// extraKarama: more Karama cards (house rule, #124).
		void initialize(int extraKarama = 0);
		// Whether drawCard has a card to give (from the deck or the discards).
		bool canDraw() const;
		treacheryCard drawCard();
		// Puts undrawn auction cards back on top; cards[0] is drawn next.
		void returnToTop(const std::vector<treacheryCard>& cards);
		int remainingCards() const;
		int getTotalCards() const;
		// The different cards in the game, in the deck list's order.
		std::vector<std::string> cardNames() const;

		// Discard pile: cards consumed (e.g. Karama) land here by name.
		// Player::treacheryCards stores names only, so the discard mirrors
		// that — full treacheryCard structs are not preserved on discard.
		void discard(const std::string& cardName);
		int discardSize() const;
		const std::vector<std::string>& getDiscardPile() const;
};
