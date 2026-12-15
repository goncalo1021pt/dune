#pragma once

#include <vector>
#include <string>
#include <random>

enum class spiceCardType {
	LOCATION,
	WORM
};

struct spiceCard {
	spiceCardType type;
	std::string territoryName;
	int spiceAmount;
};

class GameMap; // Forward declaration

class SpiceDeck {
	private:
		std::vector<spiceCard> deck;
		size_t deckIndex;
		std::vector<spiceCard> discardPileA;
		std::vector<spiceCard> discardPileB;
		bool useExtendedSpiceBlow;
		std::mt19937& rng;

		void reshuffle();

	public:
		SpiceDeck(std::mt19937& rng_);

		void initialize(GameMap& map);
		spiceCard drawCard();
		spiceCard peekTopCard();
		std::vector<spiceCard> peekNextCards(int count);
		void discardCard(const spiceCard& card, int discardPileIndex);
		// Shuffles cards back into the rest of the deck (the worms set aside
		// on the first turn).
		void returnToDeck(const std::vector<spiceCard>& cards);
		// Puts cards on top of the deck, first card first (tests).
		void stack(const std::vector<spiceCard>& top);
		
		// Getters
		int remainingCards() const;
		int getTotalCards() const;
		bool isUsingExtendedSpiceBlow() const;
		void setUseExtendedSpiceBlow(bool extended);
		
		// Access to discard piles (for phases that need to check them)
		const std::vector<spiceCard>& getDiscardPileA() const;
		const std::vector<spiceCard>& getDiscardPileB() const;
		std::vector<spiceCard>& getDiscardPileAMutable();
		std::vector<spiceCard>& getDiscardPileBMutable();
};
