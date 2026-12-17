#pragma once

#include <map>
#include <vector>
#include <memory>
#include <random>
#include <string>
#include "settings.hpp"

// Forward declarations
class Player;
class GameMap;
class TreacheryDeck;
class TraitorDeck;
class SpiceDeck;
class EventLogger;
class FactionAbility;
class IInteractionAdapter;
class ReactionEngine;
enum class gamePhase : int;
enum class EventType;

/**
 * PhaseContext: Dependency injection container for all game state
 * that phases need to execute. Reduces coupling and clarifies phase contracts.
 */
// "1 force", "3 forces": counts in player-facing messages.
inline std::string countOf(int n, const std::string& singular, const std::string& plural) {
	return std::to_string(n) + " " + (n == 1 ? singular : plural);
}

struct PhaseContext {
	// Turn and phase state
	int& turnNumber;
	gamePhase& currentPhase;

	// Players and map
	std::vector<Player*>& players;
	int playerCount;
	GameMap& map;

	// Storm state
	int& stormSector;
	int& lastStormCard;
	int& nextStormCard;
	bool& hasNextStormCard;
	std::vector<int>& stormDeck;

	// Spice state
	SpiceDeck& spiceDeck;

	// Treachery state
	TreacheryDeck& treacheryDeck;
	TraitorDeck& traitorDeck;

	// Turn order
	std::vector<int>& turnOrder;

	// Rule toggles
	bool& beneGesseritCharity;
	const GameFeatureSettings& featureSettings;

	// Random number generator
	std::mt19937& rng;

	// Testing/Debug
	bool interactiveMode;

	// Interaction adapter: replaces direct std::cin reads in phase code.
	// Set to a TtyAdapter when interactiveMode=true; nullptr for AI/non-interactive runs.
	// Will become mandatory (non-null) in PR 4 once all phases are fully migrated.
	//
	// Phase code must NOT test `adapter` directly to choose between asking a
	// human and the AI fallback: ask `adapterFor(playerIndex)` for the player
	// whose decision it is, so mixed human/AI games work (#53).
	IInteractionAdapter* adapter;

	// Which seats are human, by player index (owned by Game). nullptr means
	// every seat is human whenever there is an adapter: the hot-seat and TTY
	// behaviour from before per-seat play existed.
	const std::vector<bool>* humanSeats = nullptr;

	// The adapter if player `playerIndex` is a human seat, else nullptr (the
	// AI decides). Out-of-range indices are never human.
	IInteractionAdapter* adapterFor(int playerIndex) const {
		if (adapter == nullptr) return nullptr;
		if (humanSeats == nullptr) return adapter;
		if (playerIndex < 0 || playerIndex >= static_cast<int>(humanSeats->size())) return nullptr;
		return (*humanSeats)[playerIndex] ? adapter : nullptr;
	}

	bool isHuman(int playerIndex) const { return adapterFor(playerIndex) != nullptr; }

	// Reaction engine: brackets phase code with named ReactionWindows so
	// Weather Control, Hajr, Voice, Peek, Harkonnen capture, and Tleilaxu
	// Ghola all dispatch through one place. Owned by Game, never null after
	// PR 3.
	ReactionEngine* reactions;

	// Event logging
	EventLogger* logger;

	// Tells the players about something that happened: an event in the
	// game log, tagged with the current turn and phase. Use it for anything
	// a player at the table would see (bids, passes, shipments, card plays).
	// logDebug is engine tracing only: it never reaches the players and may
	// contain secrets (AI reasoning, hidden plans, cards dealt face down).
	void announce(EventType type, const std::string& message, const std::string& faction = "",
		const std::string& territory = "", const std::map<std::string, std::string>& details = {}) const;

	// Like announce(), for something only some players know: the players in
	// knownBy (player indices) see privateMessage, everyone else sees
	// publicMessage. Pass an empty publicMessage when the others see nothing
	// at all (e.g. a prescience vision). Secrets go only in privateMessage,
	// never in publicMessage or details.
	void announceSecret(EventType type, const std::string& publicMessage, const std::string& privateMessage,
		const std::vector<int>& knownBy, const std::string& faction = "", const std::string& territory = "",
		const std::map<std::string, std::string>& details = {},
		const std::map<std::string, std::string>& privateDetails = {}) const;

	// One-question decisions for player `playerIndex`: a human seat is asked
	// (with `topic` and `context`), an AI seat answers `aiAnswer`.
	bool askYesNo(int playerIndex, const std::string& topic, const std::string& prompt,
		bool aiAnswer, const std::map<std::string, std::string>& context = {}) const;
	int askNumber(int playerIndex, const std::string& topic, const std::string& prompt,
		int min, int max, int aiAnswer, const std::map<std::string, std::string>& context = {}) const;

	// Returns the index of the chosen option (an AI seat answers `aiIndex`).
	int askChoice(int playerIndex, const std::string& topic, const std::string& prompt,
		const std::vector<std::string>& options, int aiIndex,
		const std::map<std::string, std::string>& context = {}) const;

	// Moves a Treachery Card from a player's hand to the discard pile (nothing
	// happens if they don't hold it). Every card spent must go through here or
	// TreacheryDeck::discard, or it never comes back into the deck.
	void discardCard(Player* player, const std::string& card) const;

	// Index of the player of this faction, or -1 if it isn't in the game.
	int playerOf(const std::string& factionName) const;

	// Game state
	bool gameEnded;

	struct StormView {
		int turnNumber;
		int& stormSector;
		int& lastStormCard;
		int& nextStormCard;
		bool& hasNextStormCard;
		std::vector<int>& stormDeck;
		GameMap& map;
		std::vector<Player*>& players;
		std::vector<int>& turnOrder;
		std::mt19937& rng;
	};

	/**
	 * SpiceBlowView: SPICE_BLOW Phase (draws and places spice on territories)
	 */
	struct SpiceBlowView {
		SpiceDeck& spiceDeck;
		GameMap& map;
		int turnNumber;
	};

	/**
	 * ChoamCharityView: CHOAM_CHARITY Phase (optional spice distribution)
	 */
	struct ChoamCharityView {
		std::vector<Player*>& players;
		bool& beneGesseritCharity;
	};

	/**
	 * BiddingView: BIDDING Phase (bid for treachery cards, use Bene Gesserit)
	 */
	struct BiddingView {
		std::vector<Player*>& players;
		TreacheryDeck& treacheryDeck;
		bool& beneGesseritCharity;
		std::mt19937& rng;
		bool interactiveMode;
	};

	/**
	 * RevivalView: REVIVAL Phase (revive dead leaders)
	 */
	struct RevivalView {
		std::vector<Player*>& players;
		const std::vector<int>& turnOrder;
		bool interactiveMode;
	};

	/**
	 * ShipAndMoveView: SHIP_AND_MOVE Phase (deploy and move units)
	 */
	struct ShipAndMoveView {
		std::vector<Player*>& players;
		GameMap& map;
		SpiceDeck& spiceDeck;
		const std::vector<int>& turnOrder;
		int turnNumber;
		bool interactiveMode;
	};

	/**
	 * BattleView: BATTLE Phase (resolve battles, kill units/leaders)
	 */
	struct BattleView {
		std::vector<Player*>& players;
		GameMap& map;
		const TreacheryDeck& treacheryDeck;
		const std::vector<int>& turnOrder;
		int turnNumber;
		bool interactiveMode;
	};

	/**
	 * SpiceCollectionView: SPICE_COLLECTION Phase (collect spice from territories and cities)
	 */
	struct SpiceCollectionView {
		GameMap& map;
		std::vector<Player*>& players;
	};

	/**
	 * MentatPauseView: MENTAT_PAUSE Phase (end-of-turn review, victory check)
	 */
	struct MentatPauseView {
		GameMap& map;
		std::vector<Player*>& players;
		int turnNumber;
	};

	// Getter methods for phase views
	StormView getStormView() {
		return StormView {
			turnNumber, stormSector, lastStormCard, nextStormCard, hasNextStormCard,
			stormDeck, map, players, turnOrder, rng
		};
	}

	SpiceBlowView getSpiceBlowView() {
		return SpiceBlowView { spiceDeck, map, turnNumber };
	}

	ChoamCharityView getChoamCharityView() {
		return ChoamCharityView { players, beneGesseritCharity };
	}

	BiddingView getBiddingView() {
		return BiddingView { players, treacheryDeck, beneGesseritCharity, rng, interactiveMode };
	}

	RevivalView getRevivalView() {
		return RevivalView { players, turnOrder, interactiveMode };
	}

	ShipAndMoveView getShipAndMoveView() {
		return ShipAndMoveView { players, map, spiceDeck, turnOrder, turnNumber, interactiveMode };
	}

	BattleView getBattleView() {
		return BattleView { players, map, treacheryDeck, turnOrder, turnNumber, interactiveMode };
	}

	SpiceCollectionView getSpiceCollectionView() {
		return SpiceCollectionView { map, players };
	}

	MentatPauseView getMentatPauseView() {
		return MentatPauseView { map, players, turnNumber };
	}

	// Convenience accessor for faction abilities
	FactionAbility* getAbility(int playerIndex) const;

	// Constructor: bind all references
	PhaseContext(
		int& turnNumber_,
		gamePhase& currentPhase_,
		std::vector<Player*>& players_,
		int playerCount_,
		GameMap& map_,
		int& stormSector_,
		int& lastStormCard_,
		int& nextStormCard_,
		bool& hasNextStormCard_,
		std::vector<int>& stormDeck_,
		SpiceDeck& spiceDeck_,
		TreacheryDeck& treacheryDeck_,
		TraitorDeck& traitorDeck_,
		std::vector<int>& turnOrder_,
		bool& beneGesseritCharity_,
		std::mt19937& rng_,
		bool interactiveMode_ = false,
		EventLogger* logger_ = nullptr,
		IInteractionAdapter* adapter_ = nullptr,
		ReactionEngine* reactions_ = nullptr,
		const GameFeatureSettings& featureSettings_ = defaultFeatureSettings()
	)
		: turnNumber(turnNumber_), currentPhase(currentPhase_),
		  players(players_), playerCount(playerCount_), map(map_),
		  stormSector(stormSector_), lastStormCard(lastStormCard_),
		  nextStormCard(nextStormCard_), hasNextStormCard(hasNextStormCard_),
		  stormDeck(stormDeck_),
		  spiceDeck(spiceDeck_),
		  treacheryDeck(treacheryDeck_),
		  traitorDeck(traitorDeck_),
		  turnOrder(turnOrder_),
		  beneGesseritCharity(beneGesseritCharity_), featureSettings(featureSettings_), rng(rng_),
		  interactiveMode(interactiveMode_), adapter(adapter_), reactions(reactions_),
		  logger(logger_), gameEnded(false) {}
};
