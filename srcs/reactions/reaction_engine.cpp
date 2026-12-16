#include "reactions/reaction_engine.hpp"
#include "phases/ai_cards.hpp"
#include "phases/phase_context.hpp"
#include "player.hpp"
#include "factions/faction_ability.hpp"
#include "interaction/interaction_adapter.hpp"
#include "events/event.hpp"
#include "logger/event_logger.hpp"
#include "cards/treachery_deck.hpp"
#include "phases/spice_blow_phase.hpp"
#include "map.hpp"

#include <algorithm>
#include <set>
#include <random>
#include <unordered_set>

namespace {

bool playerHasCard(const Player* p, const std::string& name) {
	const auto& cards = p->getTreacheryCards();
	return std::find(cards.begin(), cards.end(), name) != cards.end();
}

// Static mapping from reaction-card name to the window in which it is legal.
// Cards not listed are treated as not-a-reaction (always illegal via the
// engine; ordinary play during BIDDING/BATTLE is unaffected since those
// plays don't go through ReactionEngine::isReactionLegalNow).
//
// Karama is special-cased: it has multiple legal windows (basic block-an-
// advantage at BeforeFactionAdvantage; advanced per-faction powers at
// AnytimeSafe / BeforeShipment / BeforeBattlePlanReveal). isReactionLegalNow
// handles Karama explicitly rather than going through this helper.
ReactionWindow legalWindowForCard(const std::string& cardName) {
	if (cardName == "Weather Control") return ReactionWindow::BeforeStormMove;
	if (cardName == "Family Atomics")  return ReactionWindow::BeforeStormMove;
	if (cardName == "Hajr")            return ReactionWindow::AfterMovement;
	if (cardName == "Tleilaxu Ghola")  return ReactionWindow::AnytimeSafe;
	if (cardName == "Truthtrance")     return ReactionWindow::AnytimeSafe;
	return ReactionWindow::None;
}

// Karama can be played in several windows depending on use:
//   - BeforeFactionAdvantage:  basic "block an advantage" (PR #27)
//   - AnytimeSafe:             advanced powers (Emperor revive, Fremen
//                              sandworm placement, Harkonnen hand-swap)
//   - BeforeShipment:          advanced Guild stop-shipment
//   - BeforeBattlePlanReveal:  advanced Atreides peek-everything
bool isKaramaLegalInWindow(ReactionWindow w) {
	switch (w) {
		case ReactionWindow::BeforeFactionAdvantage:
		case ReactionWindow::AnytimeSafe:
		case ReactionWindow::BeforeShipment:
		case ReactionWindow::BeforeBattlePlanReveal:
			return true;
		default:
			return false;
	}
}

// Worthless treachery card names. Player only stores treachery card names,
// not full treacheryCard structs, so we keep a name-based set for the BG
// canUseWorthlessAsKarama path. Must stay in sync with treachery_deck.cpp's
// WORTHLESS entries.
const std::unordered_set<std::string>& worthlessCardNames() {
	static const std::unordered_set<std::string> names = {
		"Baliset",
		"Jubba Cloak",
		"Kulon",
		"La La La",
		"Trip to Gamont",
	};
	return names;
}

} // namespace

const char* reactionWindowName(ReactionWindow w) {
	switch (w) {
		case ReactionWindow::BeforeStormMove:        return "BeforeStormMove";
		case ReactionWindow::AfterStormMove:         return "AfterStormMove";
		case ReactionWindow::BeforeShipment:         return "BeforeShipment";
		case ReactionWindow::AfterShipment:          return "AfterShipment";
		case ReactionWindow::BeforeMovement:         return "BeforeMovement";
		case ReactionWindow::AfterMovement:          return "AfterMovement";
		case ReactionWindow::BeforeBattlePlanReveal: return "BeforeBattlePlanReveal";
		case ReactionWindow::AfterBattlePlanReveal:  return "AfterBattlePlanReveal";
		case ReactionWindow::BeforeBattleResolution: return "BeforeBattleResolution";
		case ReactionWindow::AfterBattleResolution:  return "AfterBattleResolution";
		case ReactionWindow::BeforeRevival:          return "BeforeRevival";
		case ReactionWindow::AfterRevival:           return "AfterRevival";
		case ReactionWindow::BeforeFactionAdvantage: return "BeforeFactionAdvantage";
		case ReactionWindow::AnytimeSafe:            return "AnytimeSafe";
		case ReactionWindow::None:                   return "None";
	}
	return "Unknown";
}

bool ReactionEngine::isReactionLegalNow(const std::string& cardName) const {
	if (cardName == "Karama") {
		return isKaramaLegalInWindow(currentWindow_);
	}

	ReactionWindow needed = legalWindowForCard(cardName);
	if (needed == ReactionWindow::None) return false;

	// AnytimeSafe is also satisfied by any other open window (Ghola can be
	// played at any safe moment, including window boundaries that themselves
	// are reaction windows — those are still safe checkpoints by definition).
	if (needed == ReactionWindow::AnytimeSafe) {
		return currentWindow_ != ReactionWindow::None;
	}
	return currentWindow_ == needed;
}

void ReactionEngine::logCardPlayed(PhaseContext& ctx, ReactionWindow w, const std::string& faction,
	const std::string& card, const std::string& effect,
	const std::string& privateEffect, const std::vector<int>& knownBy) const {
	const std::string head = faction + " plays " + card;
	const std::map<std::string, std::string> details{{"card", card}, {"window", reactionWindowName(w)}};
	if (knownBy.empty()) {
		ctx.announce(EventType::TREACHERY_CARD_PLAYED, head + (effect.empty() ? "" : ": " + effect), faction, "", details);
	} else {
		ctx.announceSecret(EventType::TREACHERY_CARD_PLAYED, head + (effect.empty() ? "" : ": " + effect),
			head + ": " + privateEffect, knownBy, faction, "", details);
	}
}

// --- Storm: BeforeStormMove (Weather Control) ----------------------------

int ReactionEngine::dispatchBeforeStormMove(PhaseContext& ctx, int defaultMove,
	int& weatherControllerOut) {
	weatherControllerOut = -1;
	int chosenMove = defaultMove;

	WindowGuard guard(*this, ReactionWindow::BeforeStormMove);

	for (int idx : ctx.turnOrder) {
		if (!playerHasCard(ctx.players[idx], "Weather Control")) continue;

		bool play = false;
		if (ctx.adapterFor(idx)) {
			DecisionRequest req;
			req.kind = "yn";
			req.actor_index = idx;
			req.prompt = ctx.players[idx]->getFactionName() +
				", play Weather Control to set storm movement (0-10)?";
			auto resp = ctx.adapter->requestDecision(req);
			play = resp && resp->valid && resp->payload_json == "y";
		} else {
			const bool atomics = !ctx.map.shieldWallDestroyed() && playerHasCard(ctx.players[idx], "Family Atomics") &&
				canReachShieldWall(ctx.map, idx, ctx.stormSector);
			const int move = AiCards::weatherMove(ctx, idx, defaultMove, atomics);
			play = move >= 0;
			if (play) chosenMove = move;
		}
		if (!play) continue;

		// Player accepted — ask for the override value.
		if (ctx.adapterFor(idx)) {
			DecisionRequest req;
			req.kind = "int";
			req.actor_index = idx;
			req.prompt = "Enter storm movement sectors (0-10): ";
			req.int_min = 0;
			req.int_max = 10;
			auto resp = ctx.adapter->requestDecision(req);
			if (resp && resp->valid) {
				try { chosenMove = std::stoi(resp->payload_json); } catch (...) {}
			}
		}

		ctx.discardCard(ctx.players[idx], "Weather Control");
		weatherControllerOut = idx;
		logCardPlayed(ctx, ReactionWindow::BeforeStormMove, ctx.players[idx]->getFactionName(),
			"Weather Control", "the storm moves " + std::to_string(chosenMove) + " sectors");
		break;
	}

	return chosenMove;
}

// --- Storm: Family Atomics ------------------------------------------------

bool ReactionEngine::canReachShieldWall(const GameMap& map, int player, int stormSector) {
	const territory* wall = map.getTerritory("Shield Wall");
	if (!wall) return false;
	if (map.getCombatUnitsInTerritory(wall->name, player) > 0) return true;
	// Going the short way round from a force to the wall, is the storm strictly
	// in between? (A force or a wall in the storm itself is fine: rulebook Q&A.)
	auto stormBetween = [&](int from, int to) {
		const int around = ((to - from) % TOTAL_SECTORS + TOTAL_SECTORS) % TOTAL_SECTORS;
		const int step = around <= TOTAL_SECTORS / 2 ? 1 : -1;
		const int distance = std::min(around, TOTAL_SECTORS - around);
		for (int k = 1; k < distance; ++k) {
			const int s = ((from - 1 + step * k) % TOTAL_SECTORS + TOTAL_SECTORS) % TOTAL_SECTORS + 1;
			if (s == stormSector) return true;
		}
		return false;
	};
	for (const territory* next : wall->neighbourPtrs) {
		for (const unitStack& stack : next->unitsPresent) {
			if (stack.factionOwner != player || stack.advisor || stack.normal_units + stack.elite_units <= 0) continue;
			for (int w : wall->sectors) {
				if (!stormBetween(stack.sector, w)) return true;
			}
		}
	}
	return false;
}

void ReactionEngine::dispatchFamilyAtomics(PhaseContext& ctx, int stormSector, int move) {
	if (ctx.map.shieldWallDestroyed()) return;
	WindowGuard guard(*this, ReactionWindow::BeforeStormMove);
	for (int idx : ctx.turnOrder) {
		Player* player = ctx.players[idx];
		if (!playerHasCard(player, "Family Atomics") || !canReachShieldWall(ctx.map, idx, stormSector)) continue;
		const std::string name = player->getFactionName();
		const int to = (stormSector - 1 + move) % TOTAL_SECTORS + 1;
		if (!ctx.askYesNo(idx, "storm.family_atomics",
				name + ", play Family Atomics? The storm is about to move " + countOf(move, "sector", "sectors") +
					", from " + std::to_string(stormSector) + " to " + std::to_string(to) +
					". It destroys the Shield Wall and all forces on it; the storm then hits the Imperial Basin, "
					"Arrakeen and Carthag for the rest of the game.",
				// The AI: it must kill at least 4 more enemy forces than the storm alone.
				AiCards::stormGain(ctx, idx, move, true) >= 4 &&
					AiCards::stormGain(ctx, idx, move, true) - AiCards::stormGain(ctx, idx, move, false) >= 4,
				{{"from", std::to_string(stormSector)}, {"to", std::to_string(to)}, {"move", std::to_string(move)}})) {
			continue;
		}
		player->removeTreacheryCard("Family Atomics");   // out of the game, not discarded
		ctx.map.destroyShieldWall();
		logCardPlayed(ctx, ReactionWindow::BeforeStormMove, name, "Family Atomics",
			"the Shield Wall is destroyed, and no longer protects the Imperial Basin, Arrakeen and Carthag from the storm");

		territory* wall = ctx.map.getTerritory("Shield Wall");
		// Off the board first, then into the Tanks.
		const std::vector<unitStack> lost = std::move(wall->unitsPresent);
		wall->unitsPresent.clear();
		int total = 0;
		for (const unitStack& s : lost) {
			ctx.players[s.factionOwner]->destroyUnits(s.normal_units);
			ctx.players[s.factionOwner]->destroyEliteUnits(s.elite_units);
			total += s.normal_units + s.elite_units;
		}
		if (total > 0) {
			ctx.announce(EventType::UNITS_KILLED,
				"Family Atomics kill " + countOf(total, "force", "forces") + " on the Shield Wall", "", wall->name);
		}
		return;
	}
}

// --- Movement: AfterMovement (Hajr) --------------------------------------

bool ReactionEngine::dispatchAfterMovementHajr(PhaseContext& ctx,
	int playerIndex) {
	if (playerIndex < 0 || playerIndex >= static_cast<int>(ctx.players.size())) {
		return false;
	}
	Player* player = ctx.players[playerIndex];
	if (!playerHasCard(player, "Hajr")) return false;

	WindowGuard guard(*this, ReactionWindow::AfterMovement);

	bool playHajr = true; // AI default: always play
	if (ctx.adapterFor(playerIndex)) {
		DecisionRequest req;
		req.kind = "yn";
		req.actor_index = playerIndex;
		req.prompt = player->getFactionName() +
			", play Hajr for a second movement this phase?";
		auto resp = ctx.adapter->requestDecision(req);
		playHajr = resp && resp->valid && resp->payload_json == "y";
	}
	if (!playHajr) return false;

	ctx.discardCard(player, "Hajr");
	logCardPlayed(ctx, ReactionWindow::AfterMovement, player->getFactionName(), "Hajr", "a second movement");
	return true;
}

// --- Battle: AfterBattleResolution (Harkonnen capture) -------------------

void ReactionEngine::dispatchAfterBattleResolution(PhaseContext& ctx,
	int winnerIdx, int loserIdx, const std::string& territory) {
	if (winnerIdx < 0 || winnerIdx >= static_cast<int>(ctx.players.size())) {
		return;
	}

	WindowGuard guard(*this, ReactionWindow::AfterBattleResolution);

	if (ctx.featureSettings.harkonnenCapture) {
		FactionAbility* ability = ctx.players[winnerIdx]->getFactionAbility();
		if (ability) ability->onBattleWon(ctx, loserIdx, territory);
	}
}

// --- Battle: BeforeBattlePlanReveal (Voice + Peek setup) -----------------

void ReactionEngine::dispatchBeforeBattlePlanReveal(PhaseContext& ctx,
	int attackerIdx, int defenderIdx) {
	WindowGuard guard(*this, ReactionWindow::BeforeBattlePlanReveal);
	(void)ctx;
	battleAttacker_ = attackerIdx;
	battleDefender_ = defenderIdx;
	// State machines for Voice and Peek live in battle_phase.cpp. This is a
	// window marker that also notes who fights (for Karama blocks); we don't emit a log line (the existing Voice/Peek
	// log lines already document the in-window decisions).
}

// --- AnytimeSafe checkpoint (Tleilaxu Ghola) -----------------------------

bool ReactionEngine::applyGholaLeaderRevive(Player& player, std::size_t deadIndex) {
	const auto& cards = player.getTreacheryCards();
	if (std::find(cards.begin(), cards.end(), "Tleilaxu Ghola") == cards.end()) {
		return false;
	}
	if (deadIndex >= player.getDeadLeaders().size()) return false;
	player.reviveLeader(deadIndex);
	player.removeTreacheryCard("Tleilaxu Ghola");
	return true;
}

int ReactionEngine::applyGholaForceRevive(Player& player, int requested) {
	const auto& cards = player.getTreacheryCards();
	if (std::find(cards.begin(), cards.end(), "Tleilaxu Ghola") == cards.end()) {
		return 0;
	}
	int totalDestroyed = player.getUnitsDestroyed() + player.getEliteUnitsDestroyed();
	int n = std::min(requested, 5);
	n = std::min(n, totalDestroyed);
	if (n <= 0) return 0;
	// Player::reviveUnits already revives normals first, then elites.
	player.reviveUnits(n);
	player.removeTreacheryCard("Tleilaxu Ghola");
	return n;
}

namespace {

// Choose force count for a free-revival via adapter int prompt; returns 0
// if the player declines or the adapter is unavailable. hardCap caps the
// upper bound (Ghola = 5, Emperor advanced Karama = 3).
int promptForceReviveCount(PhaseContext& ctx, int playerIndex, int maxAvailable, int hardCap) {
	if (!ctx.adapterFor(playerIndex)) return 0;
	int upper = std::min(hardCap, maxAvailable);
	if (upper <= 0) return 0;
	DecisionRequest req;
	req.kind = "int";
	req.actor_index = playerIndex;
	req.prompt = "How many forces to revive (1-" + std::to_string(upper) + ")? ";
	req.int_min = 1;
	req.int_max = upper;
	auto resp = ctx.adapter->requestDecision(req);
	if (!resp || !resp->valid) return 0;
	try { return std::stoi(resp->payload_json); } catch (...) { return 0; }
}

// Choose dead leader index via adapter select prompt; returns -1 on cancel.
int promptLeaderReviveIndex(PhaseContext& ctx, int playerIndex, const Player& player) {
	if (!ctx.adapterFor(playerIndex)) return -1;
	const auto& dead = player.getDeadLeaders();
	if (dead.empty()) return -1;
	DecisionRequest req;
	req.kind = "select";
	req.actor_index = playerIndex;
	req.prompt = "Choose a leader to revive:";
	for (const auto& l : dead) req.options.push_back(l.name);
	auto resp = ctx.adapter->requestDecision(req);
	if (!resp || !resp->valid || resp->payload_json.empty()) return -1;
	for (std::size_t i = 0; i < dead.size(); ++i) {
		if (dead[i].name == resp->payload_json) return static_cast<int>(i);
	}
	return -1;
}

// Whether and what to revive with a Tleilaxu Ghola or the Emperor's Karama:
// one dead leader or up to `maxForces` forces. Nothing = the card is kept.
AiCards::Revival chooseRevival(PhaseContext& ctx, int idx, const std::string& prompt, int maxForces) {
	const Player& player = *ctx.players[idx];
	const bool hasDeadLeader = !player.getDeadLeaders().empty();
	const int destroyedForces = player.getUnitsDestroyed() + player.getEliteUnitsDestroyed();
	if (!hasDeadLeader && destroyedForces <= 0) return {};
	if (!ctx.isHuman(idx)) return AiCards::revival(ctx, idx, maxForces);
	if (!ctx.askYesNo(idx, "", prompt, false)) return {};
	// Only ask which kind when there are both.
	bool leader = hasDeadLeader;
	if (hasDeadLeader && destroyedForces > 0) {
		DecisionRequest req;
		req.kind = "select";
		req.actor_index = idx;
		req.prompt = "Revive a leader or forces?";
		req.options = {"leader", "forces"};
		auto resp = ctx.adapterFor(idx)->requestDecision(req);
		if (!resp || !resp->valid) return {};
		if (resp->payload_json != "leader" && resp->payload_json != "forces") return {};
		leader = resp->payload_json == "leader";
	}
	if (leader) return {promptLeaderReviveIndex(ctx, idx, player), 0};
	return {-1, promptForceReviveCount(ctx, idx, destroyedForces, maxForces)};
}

// The Harkonnen's questions for a blind hand-swap: with whom, how many cards,
// and which to give. False if they call it off.
bool askHandSwap(PhaseContext& ctx, int idx, const std::vector<int>& candIdx,
	const std::vector<std::string>& candNames, int swappable, int& targetIdx, std::vector<std::string>& giveBack) {
	const Player& harkonnen = *ctx.players[idx];
	DecisionRequest ynReq;
	ynReq.kind = "yn";
	ynReq.actor_index = idx;
	ynReq.prompt = harkonnen.getFactionName() +
		", play Karama for a blind hand-swap with another player?";
	auto ynResp = ctx.adapter->requestDecision(ynReq);
	if (!ynResp || !ynResp->valid || ynResp->payload_json != "y") return false;

	DecisionRequest tReq;
	tReq.kind = "select";
	tReq.actor_index = idx;
	tReq.prompt = "Choose a player to swap with:";
	tReq.options = candNames;
	auto tResp = ctx.adapter->requestDecision(tReq);
	if (!tResp || !tResp->valid || tResp->payload_json.empty()) return false;
	for (std::size_t k = 0; k < candNames.size(); ++k) {
		if (candNames[k] == tResp->payload_json) { targetIdx = candIdx[k]; break; }
	}
	if (targetIdx < 0) return false;

	const Player* target = ctx.players[targetIdx];
	int targetSize = static_cast<int>(target->getTreacheryCards().size());
	int maxSwap = std::min(swappable, targetSize);
	if (maxSwap <= 0) return false;

	DecisionRequest cReq;
	cReq.kind = "int";
	cReq.actor_index = idx;
	cReq.prompt = "How many cards to swap (1-" + std::to_string(maxSwap) + ")?";
	cReq.int_min = 1;
	cReq.int_max = maxSwap;
	auto cResp = ctx.adapter->requestDecision(cReq);
	if (!cResp || !cResp->valid) return false;
	int count = 0;
	try { count = std::stoi(cResp->payload_json); } catch (...) {}
	if (count <= 0) return false;

	// Pick which cards to give. Pre-select all 'count' cards before
	// applying so the player sees a stable choice list each iteration.
	for (int i = 0; i < count; ++i) {
		std::vector<std::string> hand = harkonnen.getTreacheryCards();
		for (const auto& promised : giveBack) {
			auto it = std::find(hand.begin(), hand.end(), promised);
			if (it != hand.end()) hand.erase(it);
		}
		std::vector<std::string> options;
		for (const auto& c : hand) {
			if (c != "Karama") options.push_back(c);
		}
		if (options.empty()) return false;

		DecisionRequest gReq;
		gReq.kind = "select";
		gReq.actor_index = idx;
		gReq.prompt = "Choose card #" + std::to_string(i + 1) +
			" to give to " + target->getFactionName() + ":";
		gReq.options = options;
		auto gResp = ctx.adapter->requestDecision(gReq);
		if (!gResp || !gResp->valid || gResp->payload_json.empty()) return false;
		giveBack.push_back(gResp->payload_json);
	}
	return true;
}

} // namespace

void ReactionEngine::dispatchAnytimeSafe(PhaseContext& ctx,
	const std::string& checkpointLabel) {
	// Returns true if at least one player holds a card whose effect can
	// fire here: Tleilaxu Ghola (any faction), or a real Karama in the
	// hand of a faction with an AnytimeSafe advanced power (Emperor /
	// Fremen / Harkonnen — BG has no advanced Karama power).
	const bool advancedKarama = ctx.featureSettings.advancedKarama;
	auto anyPlayAvailable = [advancedKarama](const std::vector<Player*>& players) {
		for (Player* p : players) {
			if (playerHasCard(p, "Tleilaxu Ghola")) return true;
			if (advancedKarama && playerHasCard(p, "Karama")) {
				auto* ability = p->getFactionAbility();
				if (!ability) continue;
				const std::string& name = ability->getFactionName();
				if (name == "Emperor" || name == "Fremen" || name == "Harkonnen") {
					return true;
				}
			}
		}
		return false;
	};
	if (!anyPlayAvailable(ctx.players)) return;

	WindowGuard guard(*this, ReactionWindow::AnytimeSafe);
	(void)checkpointLabel;

	for (int idx : ctx.turnOrder) {
		Player* player = ctx.players[idx];
		if (!playerHasCard(player, "Tleilaxu Ghola")) continue;
		const AiCards::Revival pick = chooseRevival(ctx, idx,
			player->getFactionName() + ", play Tleilaxu Ghola for an extra revival?", 5);
		std::string detail;
		if (pick.leader >= 0) {
			const std::string name = player->getDeadLeaders()[static_cast<std::size_t>(pick.leader)].name;
			if (applyGholaLeaderRevive(*player, static_cast<std::size_t>(pick.leader))) detail = "leader " + name;
		} else if (pick.forces > 0) {
			const int revived = applyGholaForceRevive(*player, pick.forces);
			if (revived > 0) detail = countOf(revived, "force", "forces");
		}
		if (detail.empty()) continue;
		ctx.treacheryDeck.discard("Tleilaxu Ghola");
		logCardPlayed(ctx, ReactionWindow::AnytimeSafe, player->getFactionName(), "Tleilaxu Ghola",
			"revives " + detail);
	}

	// --- Emperor advanced Karama: free 1-leader OR 1-3 force revival ---
	// Faction-specific advanced Karama powers require a real Karama in hand;
	// BG worthless-as-Karama only triggers the basic uses.
	const int emperor = advancedKarama ? ctx.playerOf("Emperor") : -1;
	if (emperor >= 0 && playerHasCard(ctx.players[emperor], "Karama")) {
		Player* player = ctx.players[emperor];
		const AiCards::Revival pick = chooseRevival(ctx, emperor,
			"Emperor, play Karama for the Imperial revival (1 leader OR up to 3 forces)?", 3);
		std::string detail;
		if (pick.leader >= 0) {
			const std::string name = player->getDeadLeaders()[static_cast<std::size_t>(pick.leader)].name;
			if (applyEmperorKaramaLeaderRevive(*player, ctx.treacheryDeck, static_cast<std::size_t>(pick.leader))) {
				detail = "leader " + name;
			}
		} else if (pick.forces > 0) {
			const int revived = applyEmperorKaramaForceRevive(*player, ctx.treacheryDeck, pick.forces);
			if (revived > 0) detail = countOf(revived, "force", "forces");
		}
		if (!detail.empty()) {
			logCardPlayed(ctx, ReactionWindow::AnytimeSafe, "Emperor", "Karama", "Imperial revival of " + detail);
		}
	}

	// --- Fremen advanced Karama: place a sandworm in any desert territory ---
	for (int idx : ctx.turnOrder) {
		Player* player = ctx.players[idx];
		auto* ability = player->getFactionAbility();
		if (!advancedKarama || !ability || ability->getFactionName() != "Fremen") continue;
		if (!playerHasCard(player, "Karama")) continue;

		std::vector<std::string> deserts = SpiceBlowPhase::getDesertTerritories(ctx.map);
		if (deserts.empty()) continue;

		std::string target;
		if (ctx.isHuman(idx)) {
			if (!ctx.askYesNo(idx, "", player->getFactionName() +
					", play Karama to summon a sandworm to a desert territory?", false)) continue;
			DecisionRequest selReq;
			selReq.kind = "select";
			selReq.actor_index = idx;
			selReq.prompt = "Choose a desert territory to send the sandworm to:";
			selReq.options = deserts;
			auto selResp = ctx.adapterFor(idx)->requestDecision(selReq);
			if (selResp && selResp->valid) target = selResp->payload_json;
		} else {
			target = AiCards::wormTarget(ctx, idx, deserts);
		}
		if (std::find(deserts.begin(), deserts.end(), target) == deserts.end()) continue;

		if (!applyFremenKaramaSandworm(ctx, *player, ctx.treacheryDeck, target)) continue;

		logCardPlayed(ctx, ReactionWindow::AnytimeSafe, player->getFactionName(), "Karama",
			"summons Shai-Hulud to " + target);
		break;  // Only one Fremen in a game.
	}

	// --- Harkonnen advanced Karama: blind hand-swap ---
	for (int idx : ctx.turnOrder) {
		Player* harkonnen = ctx.players[idx];
		auto* ability = harkonnen->getFactionAbility();
		if (!advancedKarama || !ability || ability->getFactionName() != "Harkonnen") continue;
		if (!playerHasCard(harkonnen, "Karama")) continue;

		int swappable = 0;
		for (const auto& c : harkonnen->getTreacheryCards()) {
			if (c != "Karama") ++swappable;
		}
		if (swappable <= 0) continue;

		// Build candidate target list (any opponent with at least one card).
		std::vector<int> candIdx;
		std::vector<std::string> candNames;
		for (int t : ctx.turnOrder) {
			if (t == idx) continue;
			if (ctx.players[t]->getTreacheryCards().empty()) continue;
			candIdx.push_back(t);
			candNames.push_back(ctx.players[t]->getFactionName());
		}
		if (candIdx.empty()) continue;

		int targetIdx = -1;
		std::vector<std::string> giveBack;
		if (!ctx.isHuman(idx)) {
			// The fullest hand that isn't an ally's.
			giveBack = AiCards::cardsToSwap(ctx, idx);
			for (int t : candIdx) {
				if (t == ctx.map.allyOf(idx)) continue;
				if (targetIdx < 0 || ctx.players[t]->getTreacheryCards().size() > ctx.players[targetIdx]->getTreacheryCards().size()) {
					targetIdx = t;
				}
			}
			if (targetIdx < 0 || giveBack.empty()) continue;
			giveBack.resize(std::min(giveBack.size(), ctx.players[targetIdx]->getTreacheryCards().size()));
		} else if (!askHandSwap(ctx, idx, candIdx, candNames, swappable, targetIdx, giveBack)) {
			continue;
		}

		Player* target = ctx.players[targetIdx];
		const int count = static_cast<int>(giveBack.size());
		// Generate random take indices. Hand size is stable across iterations
		// (one card removed and one added per pair), so all indices in
		// [0, targetSize) remain valid.
		std::vector<int> takeIndices;
		std::uniform_int_distribution<int> dist(0, static_cast<int>(target->getTreacheryCards().size()) - 1);
		for (int i = 0; i < count; ++i) takeIndices.push_back(dist(ctx.rng));

		std::vector<std::string> taken;
		int swapped = applyHarkonnenKaramaHandSwap(*harkonnen, *target,
			ctx.treacheryDeck, takeIndices, giveBack, &taken);
		if (swapped <= 0) continue;

		// The table sees how many; the two factions see which cards.
		auto joined = [](const std::vector<std::string>& v, size_t n) {
			std::string s;
			for (size_t k = 0; k < n && k < v.size(); ++k) s += (k ? ", " : "") + v[k];
			return s;
		};
		logCardPlayed(ctx, ReactionWindow::AnytimeSafe, harkonnen->getFactionName(), "Karama",
			"swaps " + countOf(swapped, "card", "cards") + " blind with " + target->getFactionName(),
			"takes " + joined(taken, taken.size()) + " from " + target->getFactionName() + " and gives back " +
				joined(giveBack, static_cast<size_t>(swapped)),
			{idx, targetIdx});
		break;  // Only one Harkonnen in a game.
	}
}

// --- BeforeFactionAdvantage (Karama-block) -------------------------------

std::string ReactionEngine::findKaramaCard(const Player& player, bool worthlessCounts) {
	const auto& cards = player.getTreacheryCards();
	if (std::find(cards.begin(), cards.end(), "Karama") != cards.end()) {
		return "Karama";
	}
	auto* ability = player.getFactionAbility();
	if (worthlessCounts && ability && ability->canUseWorthlessAsKarama()) {
		const auto& worthless = worthlessCardNames();
		for (const auto& c : cards) {
			if (worthless.count(c)) return c;
		}
	}
	return "";
}

bool ReactionEngine::applyKaramaPlay(Player& player, TreacheryDeck& deck,
	const std::string& cardName) {
	const auto& cards = player.getTreacheryCards();
	if (std::find(cards.begin(), cards.end(), cardName) == cards.end()) {
		return false;
	}
	player.removeTreacheryCard(cardName);
	deck.discard(cardName);
	return true;
}

bool ReactionEngine::applyEmperorKaramaLeaderRevive(Player& player,
	TreacheryDeck& deck, std::size_t deadIndex) {
	const auto& cards = player.getTreacheryCards();
	if (std::find(cards.begin(), cards.end(), "Karama") == cards.end()) {
		return false;
	}
	if (deadIndex >= player.getDeadLeaders().size()) return false;
	player.reviveLeader(deadIndex);
	player.removeTreacheryCard("Karama");
	deck.discard("Karama");
	return true;
}

int ReactionEngine::applyEmperorKaramaForceRevive(Player& player,
	TreacheryDeck& deck, int requested) {
	const auto& cards = player.getTreacheryCards();
	if (std::find(cards.begin(), cards.end(), "Karama") == cards.end()) {
		return 0;
	}
	int totalDestroyed = player.getUnitsDestroyed() + player.getEliteUnitsDestroyed();
	int n = std::min(requested, 3);  // Imperial revival caps at 3 forces
	n = std::min(n, totalDestroyed);
	if (n <= 0) return 0;
	player.reviveUnits(n);  // normals first, then elites
	player.removeTreacheryCard("Karama");
	deck.discard("Karama");
	return n;
}

bool ReactionEngine::applyFremenKaramaSandworm(PhaseContext& ctx, Player& fremen,
	TreacheryDeck& deck, const std::string& territoryName) {
	const auto& cards = fremen.getTreacheryCards();
	if (std::find(cards.begin(), cards.end(), "Karama") == cards.end()) {
		return false;
	}
	const territory* terr = ctx.map.getTerritory(territoryName);
	if (!terr || terr->terrain != terrainType::desert) return false;

	// Discard the card first so the worm-resolution log lines that follow
	// trail the Karama play in the event stream.
	fremen.removeTreacheryCard("Karama");
	deck.discard("Karama");

	SpiceBlowPhase::resolveWormOnTerritory(territoryName, ctx.map, &ctx);
	return true;
}

int ReactionEngine::applyHarkonnenKaramaHandSwap(Player& harkonnen, Player& target,
	TreacheryDeck& deck,
	const std::vector<int>& takeIndices,
	const std::vector<std::string>& giveBack,
	std::vector<std::string>* takenOut) {

	const auto& hCards = harkonnen.getTreacheryCards();
	if (std::find(hCards.begin(), hCards.end(), "Karama") == hCards.end()) {
		return 0;
	}
	if (takeIndices.size() != giveBack.size()) return 0;

	int swapped = 0;
	for (std::size_t i = 0; i < takeIndices.size(); ++i) {
		const auto& tCards = target.getTreacheryCards();
		if (tCards.empty()) break;
		int idx = takeIndices[i];
		if (idx < 0 || idx >= static_cast<int>(tCards.size())) break;

		// The Karama itself is being discarded — never give it away.
		if (giveBack[i] == "Karama") break;
		const auto& hCardsNow = harkonnen.getTreacheryCards();
		if (std::find(hCardsNow.begin(), hCardsNow.end(), giveBack[i]) == hCardsNow.end()) break;

		// Take target[idx] -> harkonnen.
		std::string takenName = tCards[idx];
		target.removeTreacheryCard(takenName);
		harkonnen.addTreacheryCard(takenName);
		if (takenOut) takenOut->push_back(takenName);

		// Give giveBack[i] -> target.
		harkonnen.removeTreacheryCard(giveBack[i]);
		target.addTreacheryCard(giveBack[i]);

		++swapped;
	}

	if (swapped > 0) {
		harkonnen.removeTreacheryCard("Karama");
		deck.discard("Karama");
	}
	return swapped;
}

bool ReactionEngine::blockedThisPhase(const PhaseContext& ctx, int ownerIdx,
	const std::string& advantageLabel) const {
	if (!ctx.featureSettings.karamaWholePhase) return false;
	for (const PhaseBlock& b : phaseBlocks_) {
		if (b.turn == ctx.turnNumber && b.phase == static_cast<int>(ctx.currentPhase) &&
			b.owner == ownerIdx && b.label == advantageLabel) return true;
	}
	return false;
}

bool ReactionEngine::holdsKarama(const PhaseContext& ctx, int playerIndex) {
	return !findKaramaCard(*ctx.players[playerIndex], ctx.featureSettings.beneGesseritWorthlessKarama).empty();
}

bool ReactionEngine::playKarama(PhaseContext& ctx, int playerIndex, const std::string& effect) {
	Player* player = ctx.players[playerIndex];
	const std::string card = findKaramaCard(*player, ctx.featureSettings.beneGesseritWorthlessKarama);
	if (card.empty()) return false;
	ctx.discardCard(player, card);
	ctx.announce(EventType::TREACHERY_CARD_PLAYED,
		player->getFactionName() + " plays " + card + (card == "Karama" ? ": " : " as a Karama: ") + effect,
		player->getFactionName(), "", {{"card", card}, {"window", reactionWindowName(ReactionWindow::None)}});
	return true;
}

bool ReactionEngine::dispatchKaramaBlock(PhaseContext& ctx, int ownerIdx,
	const std::string& advantageLabel) {
	if (ownerIdx < 0 || ownerIdx >= static_cast<int>(ctx.players.size())) {
		return false;
	}

	if (blockedThisPhase(ctx, ownerIdx, advantageLabel)) {
		ctx.announce(EventType::FACTION_ABILITY_USED,
			ctx.players[ownerIdx]->getFactionName() + " can't use " + advantageLabel +
				": a Karama stops it for the rest of the phase",
			ctx.players[ownerIdx]->getFactionName());
		return true;
	}

	WindowGuard guard(*this, ReactionWindow::BeforeFactionAdvantage);
	const std::string span = ctx.featureSettings.karamaWholePhase ? " for the rest of the phase" : "";

	for (int idx : ctx.turnOrder) {
		if (idx == ownerIdx) continue;
		Player* opp = ctx.players[idx];
		std::string karamaCard = findKaramaCard(*opp, ctx.featureSettings.beneGesseritWorthlessKarama);
		if (karamaCard.empty()) continue;

		const bool play = ctx.askYesNo(idx, "", opp->getFactionName() + ", play " + karamaCard +
				" as Karama to block " + ctx.players[ownerIdx]->getFactionName() + "'s " + advantageLabel + span + "?",
			AiCards::blocks(ctx, idx, ownerIdx, advantageLabel, battleAttacker_, battleDefender_));
		if (!play) continue;

		if (!applyKaramaPlay(*opp, ctx.treacheryDeck, karamaCard)) continue;

		logCardPlayed(ctx, ReactionWindow::BeforeFactionAdvantage, opp->getFactionName(), karamaCard,
			std::string(karamaCard == "Karama" ? "" : "as a Karama, ") + "blocks " +
				ctx.players[ownerIdx]->getFactionName() + "'s " + advantageLabel + span);
		if (ctx.featureSettings.karamaWholePhase) {
			phaseBlocks_.push_back({ctx.turnNumber, static_cast<int>(ctx.currentPhase), ownerIdx, advantageLabel});
		}
		return true;
	}
	return false;
}

// --- BeforeShipment (Guild advanced Karama: stop one off-planet ship) ----

bool ReactionEngine::dispatchBeforeShipment(PhaseContext& ctx, int shipperIdx) {
	if (shipperIdx < 0 || shipperIdx >= static_cast<int>(ctx.players.size())) {
		return false;
	}

	WindowGuard guard(*this, ReactionWindow::BeforeShipment);

	if (!ctx.featureSettings.advancedKarama) return false;

	// Locate the Spacing Guild player. Only Guild has this advanced power.
	int guildIdx = -1;
	for (std::size_t i = 0; i < ctx.players.size(); ++i) {
		auto* ab = ctx.players[i]->getFactionAbility();
		if (ab && ab->getFactionName() == "Spacing Guild") {
			guildIdx = static_cast<int>(i);
			break;
		}
	}
	if (guildIdx < 0 || guildIdx == shipperIdx) return false;
	if (!playerHasCard(ctx.players[guildIdx], "Karama")) return false;

	if (!ctx.askYesNo(guildIdx, "", "Spacing Guild, play Karama to stop " +
			ctx.players[shipperIdx]->getFactionName() + "'s off-planet shipment?",
			AiCards::stopsShipment(ctx, guildIdx, shipperIdx))) return false;

	if (!applyKaramaPlay(*ctx.players[guildIdx], ctx.treacheryDeck, "Karama")) {
		return false;
	}

	logCardPlayed(ctx, ReactionWindow::BeforeShipment, "Spacing Guild", "Karama",
		"stops " + ctx.players[shipperIdx]->getFactionName() + "'s shipment");
	return true;
}
