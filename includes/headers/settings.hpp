#pragma once

#include <string>
#include <array>

namespace GameConstants {
    constexpr int MIN_PLAYERS = 2;
    constexpr int MAX_PLAYERS = 6;
    constexpr int MAX_TURNS = 10;
    constexpr int TOTAL_SECTORS = 18;
    constexpr int MAX_REVIVES_PER_TURN = 3;
    constexpr int SPICE_COST_PER_REVIVAL = 2;
    constexpr int CHARITY_THRESHOLD = 2;
	constexpr int STARTING_SPICE = 0;
	constexpr int STARTING_UNITS = 20;
    constexpr int STARTING_SPECIAL_UNITS = 0;
	constexpr int MAX_TREACHERY_CARDS = 4;
	constexpr int MAX_TRAITOR_CARDS = 4;
	constexpr int TOKEN_SECTORS[] = {2, 5, 8, 11, 14, 17};
	constexpr int NUM_TOKEN_SECTORS = 6;
	
	// Faction name mapping
	static constexpr std::array<const char*, 6> FACTION_NAMES = {{
		"Atreides",
		"Harkonnen",
		"Fremen",
		"Emperor",
		"Spacing Guild",
		"Bene Gesserit"
	}};
	
	// Helper to get faction name by index
	inline std::string getFactionName(int factionIndex) {
		if (factionIndex >= 0 && factionIndex < (int)FACTION_NAMES.size()) {
			return FACTION_NAMES[factionIndex];
		}
		return "Unknown";
	}
}

// Which rules a game is played with (#122). One flag per rule, so a Custom
// game can mix them; rules.hpp lists them (names, groups, presets) and
// reads/writes them as JSON. Defaults = the Basic game.
struct GameFeatureSettings {
	// Advanced game modules (2019 rulebook).
	bool advancedCombat = false;            // spice supports forces in battle (#123)
	bool increasedSpiceFlow = false;        // Arrakeen/Carthag pay 2, Tuek's Sietch 1 at Collection
	bool advancedDoubleSpiceBlow = false;   // two spice cards a turn, piles A and B
	bool advancedKarama = false;            // each faction's special Karama power

	// Advanced faction advantages.
	bool atreidesKwisatzHaderach = false;   // +2 to a leader after 7 battle losses (#94)
	bool harkonnenCapture = false;          // capture or kill a leader after a win
	bool fremenStormDeck = false;           // the Storm Deck moves the storm; Fremen see it first
	bool fremenStormLosses = false;         // half losses in the storm, and reserves may ship into it at half loss
	bool fremenExtraWorms = false;          // place later Shai-Hulud
	bool fremenFedaykin = false;            // 3 Fedaykin, worth 2 in battle
	bool emperorSardaukar = false;          // 5 Sardaukar, worth 2 (1 against Fremen)
	bool guildOutOfTurn = false;            // ship and move when they choose
	bool beneGesseritCharity = false;       // always 2 spice of charity
	bool beneGesseritWorthlessKarama = false;   // worthless cards count as Karama
	bool beneGesseritAdvisors = false;      // spiritual advisors

	// Alliances.
	int allianceStrongholds = 4;            // strongholds an alliance needs to win: 4 (rulebook) or 3

	// Table rules: variants of the rulebook people play (#124). Off = rulebook.
	bool battlesInStorm = false;            // forces in or split by the storm still battle
	bool contestedStrongholdsDontCount = false;   // a stronghold shared with an enemy counts for nobody
	bool ornithoptersBeforeShipping = false;      // ornithopters only if you held Arrakeen/Carthag as Ship and Move began
	bool noGuildSpecialVictory = false;     // the Guild don't win when nobody else has
	bool fremenMoveIntoStorm = false;       // Fremen forces on the board may enter, leave and cross the storm
	bool advisorsWithAlly = false;          // Bene Gesserit advisors may share a territory with their ally
	bool voiceExactCard = false;            // the Voice names one card, not a kind of card
	bool karamaWholePhase = false;          // a Karama stops a faction power for the rest of the phase

	// House rules (#124).
	bool extraKarama = false;               // 3 more Karama cards in the deck
	bool harkonnenTraitorRedraw = false;    // Harkonnen may redraw traitors when 2+ are their own leaders
	bool leaderlessByChoice = false;        // you may fight without a leader (and without cards)
	bool atreidesTwoSpiceCards = false;     // Atreides see the top 2 Spice cards (rulebook: 1)
	bool capturedLeadersAreTraitors = false;   // a captured leader's own faction may call it as a traitor
	bool cardTrading = false;               // players may trade Treachery Cards as Bidding starts
	bool spiceGifts = false;                // players may give each other spice as Bidding starts
	bool emperorBacksBids = false;          // the Emperor may back a non-ally's bids
};

// The Basic game.
inline GameFeatureSettings defaultFeatureSettings() {
	return GameFeatureSettings();
}

// The Advanced game: every implemented advanced rule (rules.cpp).
GameFeatureSettings advancedFeatureSettings();

// What the CLI plays: the Advanced game.
inline GameFeatureSettings testingFeatureSettings() {
	return advancedFeatureSettings();
}

using namespace GameConstants;