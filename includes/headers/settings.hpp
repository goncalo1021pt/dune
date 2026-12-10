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
	bool advancedCombat = false;            // spice supports forces (#123, not implemented yet)
	bool increasedSpiceFlow = false;        // Arrakeen/Carthag pay 2, Tuek's Sietch 1 at Collection
	bool advancedDoubleSpiceBlow = false;   // two spice cards a turn, piles A and B
	bool advancedKarama = false;            // each faction's special Karama power

	// Advanced faction advantages.
	bool atreidesKwisatzHaderach = false;   // +2 to a leader after 7 battle losses (#94)
	bool harkonnenCapture = false;          // capture or kill a leader after a win
	bool fremenStormDeck = false;           // the Storm Deck moves the storm; Fremen see it first
	bool fremenStormLosses = false;         // half losses in the storm
	bool fremenExtraWorms = false;          // place later Shai-Hulud
	bool fremenFedaykin = false;            // 3 Fedaykin, worth 2 in battle
	bool emperorSardaukar = false;          // 5 Sardaukar, worth 2 (1 against Fremen)
	bool guildOutOfTurn = false;            // ship and move when they choose
	bool beneGesseritCharity = false;       // always 2 spice of charity
	bool beneGesseritWorthlessKarama = false;   // worthless cards count as Karama
	bool beneGesseritAdvisors = false;      // spiritual advisors

	// Alliances.
	int allianceStrongholds = 4;            // strongholds an alliance needs to win: 4 (rulebook) or 3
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