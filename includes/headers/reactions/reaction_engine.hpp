#pragma once

#include <cstddef>
#include <functional>
#include <string>
#include <vector>
#include "reactions/reaction_window.hpp"

struct PhaseContext;
class GameMap;
class Player;
class TreacheryDeck;

// ReactionEngine consolidates the ad-hoc reaction sites scattered across
// phase code under a uniform window-dispatch model.
//
// Each dispatch method:
//   1. Opens the named window (records currentWindow_, emits a debug log).
//   2. Iterates turn order and offers eligible factions a chance to react.
//   3. Closes the window before returning.
//
// State machines that spread across multiple decisions (BG Voice, Atreides
// peek) keep their existing internals in battle_phase.cpp; the engine just
// brackets them so the bus and legality checks observe the window.
//
// Legality:
//   isReactionLegalNow(cardName) returns true iff the card's reaction window
//   is currently open. Outside any window, all reaction-card plays are
//   illegal. This is the contract the test suite locks in.
class ReactionEngine {
public:
	ReactionEngine() = default;

	ReactionWindow currentWindow() const { return currentWindow_; }
	bool isWindowOpen() const { return currentWindow_ != ReactionWindow::None; }

	// Returns true if a reaction card with this name can legally be played
	// in the currently-open window. Unknown card names default to false.
	bool isReactionLegalNow(const std::string& cardName) const;

	// Hot-seat (#157): people share one screen, so asking only the holder of a
	// card would show who holds it. With open reactions, every moment where a
	// player could stop an action or move the storm asks the whole table first
	// (topic "react.window"), the same way whether or not anyone holds a card.
	void setOpenReactions(bool on) { openReactions_ = on; }

	// ---- Window dispatchers ----

	// Storm phase, before storm moves. Iterates turn order, offers each
	// "Weather Control" holder the chance to override the storm card.
	// Returns the resolved storm move (defaultMove if no one reacted).
	// Sets weatherControllerOut to the reactor's player index, or -1.
	int dispatchBeforeStormMove(PhaseContext& ctx, int defaultMove,
		int& weatherControllerOut);

	// Storm phase, once the storm's move is decided (after Weather Control):
	// offers "Family Atomics" to a holder who can reach the Shield Wall. It
	// destroys the Shield Wall and every force on it, and leaves the game.
	void dispatchFamilyAtomics(PhaseContext& ctx, int stormSector, int move);
	// Whether a player has fighters on the Shield Wall, or next to it with no
	// storm in between (the card's condition).
	static bool canReachShieldWall(const GameMap& map, int player, int stormSector);

	// Movement phase, after a player completes a regular movement. If they
	// hold "Hajr", asks whether to play it. Returns true iff Hajr was
	// played (caller then runs the second movement decision separately —
	// movement is a compound interaction we don't model inside the engine).
	bool dispatchAfterMovementHajr(PhaseContext& ctx, int playerIndex);

	// Battle phase, after battle resolution. Currently dispatches the
	// winner's onBattleWon hook (Harkonnen capture). Wrapped here so the
	// bus and legality checks see the window.
	void dispatchAfterBattleResolution(PhaseContext& ctx, int winnerIdx,
		int loserIdx, const std::string& territory);

	// Battle phase, before either side reveals their plan. The internal
	// state machines for BG Voice and Atreides peek live in battle_phase.cpp
	// (BeneVoiceState / AtreidesPeekState); this method only brackets them
	// so the window is observable.
	void dispatchBeforeBattlePlanReveal(PhaseContext& ctx, int attackerIdx,
		int defenderIdx);

	// AnytimeSafe checkpoint: between phases, between players in a phase,
	// after BATTLE_RESOLVED / LEADER_KILLED. Iterates turn order and offers
	// each "Tleilaxu Ghola" holder the chance to play it for an extra free
	// revival (1 leader OR 1-5 forces from the tanks, on top of normal
	// revival). The window is opened only when at least one player still
	// holds the card, to keep AI runs free of pointless prompts.
	void dispatchAnytimeSafe(PhaseContext& ctx, const std::string& checkpointLabel);

	// Apply a Tleilaxu Ghola leader revival. Removes the card from the
	// player's hand and revives the dead leader at deadIndex. Returns false
	// if the player does not hold the card or deadIndex is out of range.
	static bool applyGholaLeaderRevive(Player& player, std::size_t deadIndex);

	// Apply a Tleilaxu Ghola force revival. Revives up to min(requested, 5,
	// total destroyed) forces (normals first, then elites, mirroring
	// Player::reviveUnits). Removes the card from the player's hand iff at
	// least one force is revived. Returns the number of forces revived.
	static int applyGholaForceRevive(Player& player, int requested);

	// Open a BeforeFactionAdvantage window and offer each opponent (other
	// than ownerIdx) the chance to play a Karama (or, for BG, a worthless
	// card as Karama) to cancel the advantage. Returns true if any opponent
	// blocked the advantage. Otherwise returns false; AI seats decide by
	// AiCards::blocks. The first accepting opponent in turn order resolves the window.
	bool dispatchKaramaBlock(PhaseContext& ctx, int ownerIdx,
		const std::string& advantageLabel);

	// Table rule karamaWholePhase (#124): whether a Karama already stopped this
	// power of ownerIdx in the current phase. dispatchKaramaBlock then blocks
	// it again without another card.
	bool blockedThisPhase(const PhaseContext& ctx, int ownerIdx, const std::string& advantageLabel) const;

	// Open a BeforeShipment window and offer the Spacing Guild — and only
	// Guild — the chance to play a real Karama to cancel an off-planet
	// shipment (advanced Karama power). Returns true if Guild cancelled
	// the shipment. An AI Guild decides by AiCards::stopsShipment. shipperIdx is the player about
	// to ship; the Guild player cannot Karama-stop their own shipment.
	bool dispatchBeforeShipment(PhaseContext& ctx, int shipperIdx);

	// Returns the name of the card a player would consume to play a Karama,
	// or "" if they hold none. Honors BG canUseWorthlessAsKarama: a real
	// Karama in hand always wins; otherwise, for a BG-eligible player, the
	// first worthless card in hand stands in.
	// worthlessCounts: the Bene Gesserit advanced rule is on.
	static std::string findKaramaCard(const Player& player, bool worthlessCounts = true);
	// The card text's other uses: shipping at the Guild's price, and taking an
	// auctioned card without paying. holdsKarama says whether a player can;
	// playKarama spends the card and announces "<faction> plays Karama: <effect>".
	static bool holdsKarama(const PhaseContext& ctx, int playerIndex);
	static bool playKarama(PhaseContext& ctx, int playerIndex, const std::string& effect);

	// Apply a Karama play: remove the named card from the player's hand and
	// push it to the deck's discard pile. Returns false if the card is not
	// in hand (no state change).
	static bool applyKaramaPlay(Player& player, TreacheryDeck& deck,
		const std::string& cardName);

	// Apply Emperor's advanced Karama leader revival: free-revive the dead
	// leader at deadIndex and discard the player's "Karama" card. Refuses
	// (no state change) if the player does not hold "Karama" or deadIndex
	// is out of range. Note: BG worthless-as-Karama does NOT trigger
	// faction-specific advanced powers — only a real Karama card does.
	static bool applyEmperorKaramaLeaderRevive(Player& player,
		TreacheryDeck& deck, std::size_t deadIndex);

	// Apply Emperor's advanced Karama force revival: free-revive up to
	// min(requested, 3, total destroyed) forces (normals first, then
	// elites). Discards the player's "Karama" card iff at least one force
	// is revived. Returns the number of forces revived.
	static int applyEmperorKaramaForceRevive(Player& player,
		TreacheryDeck& deck, int requested);

	// Apply Fremen's advanced Karama sandworm placement: place a worm in
	// the named desert territory and resolve it as a normal sandworm
	// (devours forces, destroys spice; Fremen on the target may ride away
	// via onWormHitsTerritory). Discards the player's "Karama" card on
	// success. Refuses if the player does not hold "Karama" or the
	// territory is not desert.
	static bool applyFremenKaramaSandworm(PhaseContext& ctx, Player& fremen,
		TreacheryDeck& deck, const std::string& territoryName);

	// Apply Harkonnen's advanced Karama hand-swap: take the cards at
	// 'takeIndices' from 'target's hand (each index is read against the
	// live target hand at that iteration; sizes stay constant so all
	// indices in [0, original size) remain valid) and exchange each for
	// the named card in 'giveBack' from 'harkonnen's hand. Discards the
	// "Karama" card iff at least one pair was actually swapped. Returns
	// the number of pairs swapped. Refuses if Harkonnen does not hold
	// "Karama" or any giveBack name is "Karama" (the Karama itself is
	// discarded, not given).
	static int applyHarkonnenKaramaHandSwap(Player& harkonnen, Player& target,
		TreacheryDeck& deck,
		const std::vector<int>& takeIndices,
		const std::vector<std::string>& giveBack,
		std::vector<std::string>* takenOut = nullptr);   // the cards taken, in order

	// RAII helper: enters a window for the duration of a scope. Restores
	// the previous window state on exit so nested dispatches behave
	// correctly (e.g., AnytimeSafe inside AfterBattleResolution). Public
	// so tests can stage legality checks without a full PhaseContext.
	class WindowGuard {
	public:
		WindowGuard(ReactionEngine& engine, ReactionWindow w)
			: engine_(engine), prev_(engine.currentWindow_) {
			engine_.currentWindow_ = w;
		}
		~WindowGuard() { engine_.currentWindow_ = prev_; }
		WindowGuard(const WindowGuard&) = delete;
		WindowGuard& operator=(const WindowGuard&) = delete;
	private:
		ReactionEngine& engine_;
		ReactionWindow prev_;
	};

private:
	ReactionWindow currentWindow_ = ReactionWindow::None;
	bool openReactions_ = false;

	// Offers `seats` a card play, in order, until one is made. `card` names
	// what a seat could play ("" = nothing); `play` asks it (`asked`: that
	// player already said they react) and makes the play. With open
	// reactions the human seats are asked as a table first.
	bool offer(PhaseContext& ctx, const std::vector<int>& seats, const std::string& action,
		const std::function<std::string(int)>& card, const std::function<bool(int, bool)>& play);

	// Powers a Karama stopped for a whole phase (karamaWholePhase).
	struct PhaseBlock { int turn; int phase; int owner; std::string label; };
	std::vector<PhaseBlock> phaseBlocks_;
	// The fighters of the latest battle.
	int battleAttacker_ = -1;
	int battleDefender_ = -1;

	// Announces a treachery card play (TREACHERY_CARD_PLAYED): "<faction>
	// plays <card>: <effect>". details: card, window.
	// With privateEffect, the players in knownBy read that instead of effect.
	void logCardPlayed(PhaseContext& ctx, ReactionWindow w, const std::string& faction,
		const std::string& card, const std::string& effect,
		const std::string& privateEffect = "", const std::vector<int>& knownBy = {}) const;
};
