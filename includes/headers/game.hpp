#pragma once

#include <iostream>
#include <string>
#include <vector>
#include <memory>
#include <random>

#include "settings.hpp"
#include "map.hpp"
#include "player.hpp"
#include "cards/treachery_deck.hpp"
#include "cards/traitor_deck.hpp"
#include "cards/spice_deck.hpp"
#include "phases/phase.hpp"
#include "phases/ship_and_move_phase.hpp"
#include "events/game_event_bus.hpp"
#include "interaction/tty_adapter.hpp"
#include "reactions/reaction_engine.hpp"

// Forward declarations
class EventLogger;

enum class gamePhase : int {
	STORM,
    SPICE_BLOW,
    CHOAM_CHARITY,
    BIDDING,
    REVIVAL,
    SHIP_AND_MOVE,
    BATTLE,
    SPICE_COLLECTION,
    MENTAT_PAUSE,
    COUNT
};

static constexpr int NUM_PHASES = static_cast<int>(gamePhase::COUNT);

enum class faction {
	ATREIDES,
	HARKONNEN,
	FREMEN,
	EMPEROR,
	SPACING_GUILD,
	BENE_GESSERIT
};

/**
 * GameUtilities: Common helper functions for game phases
 * Reduces code duplication across phases
 */
namespace GameUtilities {
	// Iterate through each player and call action
	template<typename Func>
	inline void forEachPlayer(const std::vector<Player*>& players, Func action) {
		for (size_t i = 0; i < players.size(); ++i) {
			if (players[i]) {
				action(players[i], i);
			}
		}
	}
	
	// Iterate in turn order and call action
	template<typename Func>
	inline void forEachPlayerInTurnOrder(const std::vector<Player*>& players, 
	                                      const std::vector<int>& turnOrder, Func action) {
		for (int playerIdx : turnOrder) {
			if (playerIdx >= 0 && playerIdx < (int)players.size() && players[playerIdx]) {
				action(players[playerIdx], playerIdx);
			}
		}
	}
}

class Game {
	private:
		int turnNumber;
		gamePhase currentPhase;
		std::vector<int> turnOrder;  // Player indices in turn order (recalculated after each storm)
		int currentPlayerIndex;

		std::vector<Player*> players;
		int playerCount;

		int stormSector;
		int lastStormCard;
		int nextStormCard;
		bool hasNextStormCard;
		std::vector<int> stormDeck;

		std::vector<int> playerTokenSectors;
		GameMap _map;
		std::mt19937 rng;
		unsigned int initialSeed;

		SpiceDeck spiceDeck;

		bool beneGesseritCharity;

		TreacheryDeck treacheryDeck;
		TraitorDeck traitorDeck;

		// Phase handlers (Strategy pattern)
		std::vector<std::unique_ptr<Phase>> phases;

		bool interactiveMode;

		// Interaction adapter: non-null when interactiveMode=true.
		// Stored as unique_ptr so the phase context can hold a raw non-owning pointer.
		std::unique_ptr<IInteractionAdapter> interactionAdapter;

		// Human seats by player index (#53). Empty = every seat is human
		// whenever there is an adapter (hot-seat / TTY behaviour).
		std::vector<bool> humanSeats;

		// What every PhaseContext should see for humanSeats.
		const std::vector<bool>* humanSeatsForContext() const;

		// Setup (#77): each faction draws 4 traitor cards and keeps 1 (human
		// seats choose; the AI keeps the strongest opponent leader); Harkonnen
		// keeps all 4.
		void dealTraitors(PhaseContext& ctx);

	public:
		// Override the interaction adapter post-construction. Used by the FFI
		// session to install an FFIAsyncAdapter in place of the default
		// TtyAdapter that the constructor wires up for interactive=true.
		// Must be called before initializeGame() so starting-force placement
		// (Fremen, etc.) sees the right adapter.
		void setInteractionAdapter(std::unique_ptr<IInteractionAdapter> adapter);

	private:

		// Reaction engine: brackets phase code with named reaction windows.
		// Always present (used by all phases for legality + dispatch).
		ReactionEngine reactionEngine;

		// Event bus: canonical event log + pub/sub for engine systems.
		// Constructed before eventLogger (BusBridgeLogger holds a reference to it).
		GameEventBus eventBus;

		// Event logging (BusBridgeLogger wrapping ConsoleEventLogger during migration).
		std::unique_ptr<EventLogger> eventLogger;

		// Game state
		bool gameEnded;
		GameFeatureSettings featureSettings;

		bool checkVictory();
		void initializePhases();
		void initializeStormDeck();
		void setTurnOrder();  // Recalculate turn order based on sector positions

	public:
		// `factions`: the faction of each seat, by name (#121); empty = the
		// first numPlayers factions in FACTION_NAMES order. Throws
		// std::invalid_argument for unknown or repeated factions.
		Game(int numPlayers, unsigned int seed = 42, bool interactive = false,
		     GameFeatureSettings featureSettings = defaultFeatureSettings(),
		     std::vector<std::string> factions = {});
		~Game();

		void initializeGame();
		void processPhase();
		void processTurn();
		void runGame();
		
		// Getters
		int getPlayerCount() const;
		int getTurnNumber() const;
		gamePhase getCurrentPhase() const { return currentPhase; }
		int getStormSector() const;
		int getLastStormCard() const;
		int getNextStormCard() const;
		const Player* getPlayer(int index) const;
		const std::vector<territory>& getTerritories() const;
		const GameMap& getMap() const { return _map; }
		const TreacheryDeck& getTreacheryDeck() const { return treacheryDeck; }
		const ReactionEngine& getReactionEngine() const { return reactionEngine; }
		bool isInteractiveMode() const;

		// Per-seat human/AI control (#53). `seats[i]` = player i is human;
		// shorter vectors pad with AI. Must be called before runGame().
		// Without a call, every seat is human in interactive mode.
		void setHumanSeats(const std::vector<bool>& seats);
		// One screen for several people: see ReactionEngine::setOpenReactions.
		void setOpenReactions(bool on) { reactionEngine.setOpenReactions(on); }
		// Whether player i's decisions go to the adapter (a human).
		bool isHumanSeat(int playerIndex) const;
		bool isGameEnded() const { return gameEnded; }
		unsigned int getInitialSeed() const { return initialSeed; }
		const GameFeatureSettings& getFeatureSettings() const { return featureSettings; }
		const std::vector<int>& getTurnOrder() const;
		// The sector of a player's marker at the edge of the board.
		int getTokenSector(int playerIndex) const;

		// Event bus accessor (used by tests, the FFI layer, and future Godot bridge).
		const GameEventBus& getEventBus() const { return eventBus; }
		GameEventBus& getEventBus() { return eventBus; }
};