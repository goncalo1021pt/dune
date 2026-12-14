#pragma once

#include <vector>
#include <string>
#include <random>

struct traitorCard {
	int id;
	std::string name;
	std::string faction;
	std::string description;
};

class TraitorDeck {
	private:
		std::vector<traitorCard> deck;
		size_t deckIndex;
		std::mt19937& rng;
		void reshuffle();

	public:
		TraitorDeck(std::mt19937& rng_);

		// Builds and shuffles the deck. With factionsInPlay given, only those
		// factions' leaders are included (a 3-player game has no Emperor
		// traitors); empty = every faction.
		void initialize(const std::vector<std::string>& factionsInPlay = {});
		traitorCard drawCard();
		// Puts the last n cards drawn back and shuffles the undrawn cards.
		void returnLast(int n);
		int remainingCards() const;
		int getTotalCards() const;
};
