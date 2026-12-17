#include <phases/battle_phase.hpp>
#include <phases/phase_context.hpp>
#include <player.hpp>
#include <leader.hpp>
#include <map.hpp>
#include <cards/treachery_deck.hpp>
#include "interaction/interaction_adapter.hpp"
#include "factions/atreides_ability.hpp"
#include "phases/ai_strategy.hpp"
#include "factions/harkonnen_ability.hpp"
#include "reactions/reaction_engine.hpp"
#include "reactions/truthtrance.hpp"
#include <iostream>
#include <algorithm>
#include <set>
#include <sstream>
#include <cctype>
#include <random>
#include "events/event.hpp"
#include "logger/event_logger.hpp"
#include <nlohmann/json.hpp>

namespace {

// The storm sector for battles; 0 (no sector) with the "battles in the
// storm" table rule (#124).
int battleStorm(const PhaseContext& ctx) {
	return ctx.featureSettings.battlesInStorm ? 0 : ctx.stormSector;
}

// A strength in half points as text: "7" or "7.5" (advanced combat, #123).
std::string halfText(int halves) {
	return std::to_string(halves / 2) + (halves % 2 ? ".5" : "");
}

// Advanced combat (#123): Fremen forces count fully without spice.
bool needsNoSpice(const PhaseContext& ctx, int playerIdx) {
	return !ctx.featureSettings.advancedCombat || ctx.players[playerIdx]->getFactionName() == "Fremen";
}

// Kwisatz Haderach (#94): the Atreides ability, when the rule is on.
AtreidesAbility* kwisatzHaderachOf(PhaseContext& ctx, int playerIdx) {
	if (!ctx.featureSettings.atreidesKwisatzHaderach) return nullptr;
	return dynamic_cast<AtreidesAbility*>(ctx.getAbility(playerIdx));
}

// The Atreides secretly count forces lost in battles; at 7 the Kwisatz
// Haderach awakens.
void noteBattleLosses(PhaseContext& ctx, int playerIdx, int n) {
	AtreidesAbility* a = kwisatzHaderachOf(ctx, playerIdx);
	if (a && a->addBattleLosses(n)) {
		ctx.announceSecret(EventType::FACTION_ABILITY_USED, "",
			"The Kwisatz Haderach awakens: the Atreides have lost " + std::to_string(a->battleLosses()) +
				" forces in battle",
			{playerIdx}, "Atreides", "", {{"ability", "kwisatz_haderach"}});
	}
}

// Forces killed in battle leave the board for the Tleilaxu Tanks (#110), from
// where they can be revived.
void killForces(PhaseContext& ctx, GameMap& map, const std::string& territoryName, int playerIdx,
	int normalUnits, int eliteUnits) {
	const auto [hasNormal, hasElite] = map.getCombatUnitBreakdown(territoryName, playerIdx);
	normalUnits = std::max(0, std::min(normalUnits, hasNormal));
	eliteUnits = std::max(0, std::min(eliteUnits, hasElite));
	map.removeUnitsFromTerritory(territoryName, playerIdx, normalUnits, eliteUnits);
	if (normalUnits > 0) ctx.players[playerIdx]->destroyUnits(normalUnits);
	if (eliteUnits > 0) ctx.players[playerIdx]->destroyEliteUnits(eliteUnits);
	noteBattleLosses(ctx, playerIdx, normalUnits + eliteUnits);
}

bool isWorthlessCard(const std::string& cardName) {
	return getTreacheryTypeFromName(cardName) == treacheryCardType::WORTHLESS;
}

bool isOffenseCard(const std::string& cardName) {
	treacheryCardType t = getTreacheryTypeFromName(cardName);
	return t == treacheryCardType::WEAPON_PROJECTILE ||
		       t == treacheryCardType::WEAPON_POISON ||
		       t == treacheryCardType::WEAPON_SPECIAL ||
		       t == treacheryCardType::WORTHLESS;
}

bool isDefenseCard(const std::string& cardName) {
	treacheryCardType t = getTreacheryTypeFromName(cardName);
	return t == treacheryCardType::DEFENSE_PROJECTILE ||
	       t == treacheryCardType::DEFENSE_POISON ||
	       t == treacheryCardType::WORTHLESS;
}

std::vector<std::string> collectBattleCards(const Player* player, bool offense) {
	std::vector<std::string> cards;
	for (const std::string& card : player->getTreacheryCards()) {
		if (offense && isOffenseCard(card)) {
			cards.push_back(card);
		} else if (!offense && isDefenseCard(card)) {
			cards.push_back(card);
		}
	}
	return cards;
}

// Whether one of these is a real weapon or defense, not a worthless card.
bool playsRealCard(const std::vector<std::string>& cards) {
	return std::any_of(cards.begin(), cards.end(),
		[](const std::string& c) { return !c.empty() && !isWorthlessCard(c); });
}

void removeOneCardInstance(std::vector<std::string>& cards, const std::string& cardName) {
	if (cardName.empty()) return;
	auto it = std::find(cards.begin(), cards.end(), cardName);
	if (it != cards.end()) {
		cards.erase(it);
	}
}

// Hands the plan sheet (#153) to the first question of a battle plan: the UI
// shows the whole plan on one screen and answers the others from it.
void attachSheet(std::map<std::string, std::string>& context, std::string& sheet) {
	if (sheet.empty()) return;
	context["plan"] = sheet;
	sheet.clear();
}

std::string selectBattleCard(PhaseContext& ctx, Player* player,
	const std::vector<std::string>& available, bool offense, bool allowNone, std::string& sheet,
	bool foreseen = false) {
	const std::string label = offense ? "offense" : "defense";
	if (available.empty()) {
		if (ctx.logger) {
			ctx.logger->logDebug(player->getFactionName() + " has no " + label + " cards.");
		}
		return "";
	}

	if (ctx.adapterFor(player->getFactionIndex())) {
		DecisionRequest req;
		req.kind = "select";
		req.actor_index = player->getFactionIndex();
		req.topic = offense ? "battle.weapon" : "battle.defense";
		req.prompt = player->getFactionName() + ", choose a " + label + " card" +
			(foreseen ? " (Atreides will see it):" : ":");
		req.options = available;
		req.allow_none = allowNone;
		attachSheet(req.context, sheet);
		auto resp = ctx.adapter->requestDecision(req);
		const std::string card = (resp && resp->valid) ? resp->payload_json : "";
		// An order from the Voice can't be dodged with an empty answer.
		return card.empty() && !allowNone ? available.front() : card;
	}

	// The AI plays a real weapon or defense when it has one. The Lasgun comes
	// last: with a Shield on the other side it destroys both.
	auto rank = [](const std::string& card) { return isWorthlessCard(card) ? 2 : card == "Lasgun" ? 1 : 0; };
	return *std::min_element(available.begin(), available.end(),
		[&](const std::string& a, const std::string& b) { return rank(a) < rank(b); });
}

bool weaponKillsLeader(const std::string& weaponCard, const std::string& defenseCard) {
	if (weaponCard.empty()) {
		return false;
	}

	treacheryCardType weaponType = getTreacheryTypeFromName(weaponCard);
	treacheryCardType defenseType = getTreacheryTypeFromName(defenseCard);

	if (weaponType == treacheryCardType::WEAPON_SPECIAL) {
		return true;
	}
	if (weaponType == treacheryCardType::WEAPON_PROJECTILE) {
		return defenseType != treacheryCardType::DEFENSE_PROJECTILE;
	}
	if (weaponType == treacheryCardType::WEAPON_POISON) {
		return defenseType != treacheryCardType::DEFENSE_POISON;
	}
	return false;
}

// The leaders a player may send to battle: their own, then (Harkonnen) the
// ones they captured.
std::vector<const Leader*> battleLeaders(const Player* player) {
	std::vector<const Leader*> out;
	for (const Leader& l : player->getAliveLeaders()) out.push_back(&l);
	if (auto* hark = dynamic_cast<const HarkonnenAbility*>(player->getFactionAbility())) {
		for (const Leader& l : hark->getCapturedLeaders()) out.push_back(&l);
	}
	return out;
}

void killLeaderByName(PhaseContext& ctx, Player* player, const std::string& leaderName) {
	std::vector<Leader>& alive = player->getAliveLeadersMutable();
	for (size_t i = 0; i < alive.size(); ++i) {
		if (alive[i].name == leaderName) {
			player->killLeader(i);
			return;
		}
	}
	if (auto* hark = dynamic_cast<HarkonnenAbility*>(player->getFactionAbility())) {
		hark->killCapturedLeader(ctx, leaderName);
	}
}

bool hasCheapHeroCard(const Player* player) {
	for (const std::string& card : player->getTreacheryCards()) {
		if (card == "Cheap Hero") {
			return true;
		}
	}
	return false;
}

struct BattleLeaderChoice {
	bool valid = false;
	bool usedCheapHero = false;
	bool hasLeader = false;   // a real leader: neither a Cheap Hero nor nobody
	int capturedFrom = -1;    // ... captured from this player (Harkonnen)
	std::string leaderName;
	int leaderPower = 0;
	bool noLeader = false;   // no leader or Cheap Hero to play: no treachery cards either
};

// Rulebook: "no leader may fight in more than one territory during the same
// phase", but leaders that survive may fight again in the same territory.
bool leaderAvailable(const Leader& leader, const std::string& territory) {
	return !leader.hasBattled || leader.battleTerritory == territory;
}

// Whether the player has a leader or Cheap Hero to fight with here. A player
// without one "must still battle, but they cannot play any Treachery Cards".
bool canFieldLeader(const Player* player, const std::string& territory, bool forbidCheapHero = false) {
	for (const Leader* l : battleLeaders(player)) {
		if (leaderAvailable(*l, territory)) return true;
	}
	return hasCheapHeroCard(player) && !forbidCheapHero;
}

// The chosen leader fights here, and nowhere else this turn.
void markLeaderFielded(Player* player, const BattleLeaderChoice& choice, const std::string& territory) {
	if (!choice.hasLeader) return;
	const auto& own = player->getAliveLeaders();
	for (size_t i = 0; i < own.size(); ++i) {
		if (own[i].name == choice.leaderName) return player->markLeaderBattled(i, territory);
	}
	if (auto* hark = dynamic_cast<HarkonnenAbility*>(player->getFactionAbility())) {
		hark->fieldCapturedLeader(choice.leaderName, territory);
	}
}

// battle.leader option for fighting without a leader (house rule, #124).
const char* const kNoLeaderOption = "No leader (and no cards)";

BattleLeaderChoice selectBattleLeaderChoice(PhaseContext& ctx, Player* player, int opponentIdx, const std::string& territory,
	std::string& sheet, bool forceCheapHero = false, bool forbidCheapHero = false) {
	BattleLeaderChoice choice;
	const std::vector<const Leader*> leaders = battleLeaders(player);
	std::vector<int> available;
	for (int i = 0; i < static_cast<int>(leaders.size()); ++i) {
		if (leaderAvailable(*leaders[i], territory)) available.push_back(i);
	}
	const bool cheapHeroAvailable = hasCheapHeroCard(player) && !forbidCheapHero;
	auto useCheapHero = [&]() {
		choice.valid = true;
		choice.usedCheapHero = true;
		choice.leaderName = "Cheap Hero";
		choice.leaderPower = 0;
		return choice;
	};
	auto useLeader = [&](int i) {
		choice.valid = true;
		choice.hasLeader = true;
		choice.capturedFrom = leaders[i]->capturedFrom;
		choice.leaderName = leaders[i]->name;
		choice.leaderPower = leaders[i]->power;
		return choice;
	};

	if (forceCheapHero) {
		return hasCheapHeroCard(player) ? useCheapHero() : choice;
	}
	if (available.empty() && !cheapHeroAvailable) {
		// No leader and no Cheap Hero (or the Voice forbids it): fight without one (#120).
		choice.valid = true;
		choice.noLeader = true;
		return choice;
	}

	if (!ctx.adapterFor(player->getFactionIndex())) {
		if (available.empty()) return useCheapHero();
		// With the house rule, a captured leader would betray them to its owner.
		auto loyal = [&](int i) {
			return !ctx.featureSettings.capturedLeadersAreTraitors || leaders[i]->capturedFrom != opponentIdx;
		};
		int best = available[0];
		for (int i : available) {
			if (loyal(i) != loyal(best)) {
				if (loyal(i)) best = i;
			} else if (leaders[i]->power > leaders[best]->power) best = i;
		}
		return useLeader(best);
	}

	std::vector<std::string> options;
	for (int i : available) {
		options.push_back(leaders[i]->name + " (power:" + std::to_string(leaders[i]->power) + ")");
	}
	if (cheapHeroAvailable) {
		options.push_back("Cheap Hero (power:0)");
	}
	// House rule (#124): fight without a leader, and so without cards.
	if (ctx.featureSettings.leaderlessByChoice) options.push_back(kNoLeaderOption);

	DecisionRequest req;
	req.kind = "select";
	req.actor_index = player->getFactionIndex();
	req.topic = "battle.leader";
	req.prompt = player->getFactionName() + ", select leader for battle:";
	req.options = options;
	req.allow_none = false;
	std::string captured;
	for (int i : available) {
		if (leaders[i]->capturedFrom >= 0) captured += (captured.empty() ? "" : ",") + leaders[i]->name;
	}
	if (!captured.empty()) req.context["captured"] = captured;
	attachSheet(req.context, sheet);
	auto resp = ctx.adapter->requestDecision(req);
	if (!resp || !resp->valid || resp->payload_json.empty()) {
		return choice;
	}
	for (int i : available) {
		if (resp->payload_json == leaders[i]->name + " (power:" + std::to_string(leaders[i]->power) + ")") {
			return useLeader(i);
		}
	}
	if (cheapHeroAvailable && resp->payload_json == "Cheap Hero (power:0)") {
		return useCheapHero();
	}
	if (ctx.featureSettings.leaderlessByChoice && resp->payload_json == kNoLeaderOption) {
		choice.valid = true;
		choice.noLeader = true;
	}
	return choice;
}

enum class BattleElementToPeek {
	LEADER = 1,
	WEAPON = 2,
	DEFENSE = 3,
	DIAL = 4
};

struct AtreidesPeekState {
	bool active = false;
	BattleElementToPeek element = BattleElementToPeek::LEADER;
	int atreidesIdx = -1;   // who asks: Atreides
	int sideIdx = -1;       // whose side it helps: Atreides, or their ally (#107)
	int opponentIdx = -1;
	// Who learns the answer: Atreides and, in an ally's battle, the ally.
	std::vector<int> knownBy() const {
		if (sideIdx == atreidesIdx) return {atreidesIdx};
		return {atreidesIdx, sideIdx};
	}
};

struct LockedBattleElement {
	bool active = false;
	BattleElementToPeek element = BattleElementToPeek::LEADER;
	BattleLeaderChoice leaderChoice;
	bool hasLeader = false;
	std::string weapon;
	bool hasWeapon = false;
	std::string defense;
	bool hasDefense = false;
	int dialValue = 0;
	bool hasDial = false;
};

enum class BeneVoiceTarget {
	WEAPON_POISON,
	WEAPON_PROJECTILE,
	WEAPON_LASGUN,
	DEFENSE_SHIELD,
	DEFENSE_SNOOPER,
	WORTHLESS,
	CHEAP_HERO
};

struct BeneVoiceState {
	bool active = false;
	int beneIdx = -1;
	int targetIdx = -1;
	bool demandPlay = false;
	BeneVoiceTarget target = BeneVoiceTarget::WEAPON_POISON;
	// Table rule voiceExactCard (#124): the one card named (its kind is
	// `target`); empty = any card of that kind.
	std::string card;
};

std::string beneVoiceTargetToString(BeneVoiceTarget target) {
	switch (target) {
		case BeneVoiceTarget::WEAPON_POISON: return "poison weapon";
		case BeneVoiceTarget::WEAPON_PROJECTILE: return "projectile weapon";
		case BeneVoiceTarget::WEAPON_LASGUN: return "lasgun";
		case BeneVoiceTarget::DEFENSE_SHIELD: return "shield";
		case BeneVoiceTarget::DEFENSE_SNOOPER: return "snooper";
		case BeneVoiceTarget::WORTHLESS: return "worthless card";
		case BeneVoiceTarget::CHEAP_HERO: return "cheap hero";
	}
	return "unknown";
}

bool cardMatchesVoiceTarget(const std::string& card, BeneVoiceTarget target) {
	treacheryCardType t = getTreacheryTypeFromName(card);
	switch (target) {
		case BeneVoiceTarget::WEAPON_POISON: return t == treacheryCardType::WEAPON_POISON;
		case BeneVoiceTarget::WEAPON_PROJECTILE: return t == treacheryCardType::WEAPON_PROJECTILE;
		case BeneVoiceTarget::WEAPON_LASGUN: return card == "Lasgun";
		case BeneVoiceTarget::DEFENSE_SHIELD: return card == "Shield";
		case BeneVoiceTarget::DEFENSE_SNOOPER: return card == "Snooper";
		case BeneVoiceTarget::WORTHLESS: return t == treacheryCardType::WORTHLESS;
		case BeneVoiceTarget::CHEAP_HERO: return card == "Cheap Hero";
	}
	return false;
}

bool matchesVoice(const std::string& card, const BeneVoiceState& voice) {
	return voice.card.empty() ? cardMatchesVoiceTarget(card, voice.target) : card == voice.card;
}

// What the Voice names, for the log: "poison weapon", or the exact card.
std::string voiceSubject(const BeneVoiceState& voice) {
	return voice.card.empty() ? "a " + beneVoiceTargetToString(voice.target) : voice.card;
}

// The cards the Voice may name with voiceExactCard: everything a battle plan
// can hold, with its kind.
const std::vector<std::pair<std::string, BeneVoiceTarget>>& voiceCards() {
	static const std::vector<std::pair<std::string, BeneVoiceTarget>> cards = {
		{"Crysknife", BeneVoiceTarget::WEAPON_PROJECTILE}, {"Maula Pistol", BeneVoiceTarget::WEAPON_PROJECTILE},
		{"Slip Tip", BeneVoiceTarget::WEAPON_PROJECTILE}, {"Stunner", BeneVoiceTarget::WEAPON_PROJECTILE},
		{"Chaumas", BeneVoiceTarget::WEAPON_POISON}, {"Chaumurky", BeneVoiceTarget::WEAPON_POISON},
		{"Ellaca Drug", BeneVoiceTarget::WEAPON_POISON}, {"Gom Jabbar", BeneVoiceTarget::WEAPON_POISON},
		{"Lasgun", BeneVoiceTarget::WEAPON_LASGUN},
		{"Shield", BeneVoiceTarget::DEFENSE_SHIELD}, {"Snooper", BeneVoiceTarget::DEFENSE_SNOOPER},
		{"Baliset", BeneVoiceTarget::WORTHLESS}, {"Jubba Cloak", BeneVoiceTarget::WORTHLESS},
		{"Kulon", BeneVoiceTarget::WORTHLESS}, {"La La La", BeneVoiceTarget::WORTHLESS},
		{"Trip to Gamont", BeneVoiceTarget::WORTHLESS},
		{"Cheap Hero", BeneVoiceTarget::CHEAP_HERO},
	};
	return cards;
}

bool anyMatchingCard(const std::vector<std::string>& cards, const BeneVoiceState& voice) {
	for (const std::string& c : cards) {
		if (matchesVoice(c, voice)) return true;
	}
	return false;
}

bool canComplyWithBeneVoice(const Player* targetPlayer, const BeneVoiceState& voice) {
	if (!voice.active || !voice.demandPlay) return true;

	if (voice.target == BeneVoiceTarget::CHEAP_HERO) {
		return hasCheapHeroCard(targetPlayer);
	}

	if (voice.target == BeneVoiceTarget::WORTHLESS) {
		std::vector<std::string> offense = collectBattleCards(targetPlayer, true);
		std::vector<std::string> defense = collectBattleCards(targetPlayer, false);
		return anyMatchingCard(offense, voice) || anyMatchingCard(defense, voice);
	}

	if (voice.target == BeneVoiceTarget::DEFENSE_SHIELD || voice.target == BeneVoiceTarget::DEFENSE_SNOOPER) {
		std::vector<std::string> defense = collectBattleCards(targetPlayer, false);
		return anyMatchingCard(defense, voice);
	}

	std::vector<std::string> offense = collectBattleCards(targetPlayer, true);
	return anyMatchingCard(offense, voice);
}

bool voiceAffectsOffense(BeneVoiceTarget target) {
	return target == BeneVoiceTarget::WEAPON_POISON ||
		target == BeneVoiceTarget::WEAPON_PROJECTILE ||
		target == BeneVoiceTarget::WEAPON_LASGUN ||
		target == BeneVoiceTarget::WORTHLESS;
}

bool voiceAffectsDefense(BeneVoiceTarget target) {
	return target == BeneVoiceTarget::DEFENSE_SHIELD ||
		target == BeneVoiceTarget::DEFENSE_SNOOPER ||
		target == BeneVoiceTarget::WORTHLESS;
}

// What a card slot may hold.
struct SlotCards {
	std::vector<std::string> options;
	bool allowNone = true;
};

// The cards a player may put in a slot, given the Voice (when `obeys`) and the
// card already committed to the other slot (nullptr = not chosen yet).
// "Play a worthless card" is obeyed by either slot, so it only binds the last one.
SlotCards slotCards(const Player* player, const BeneVoiceState& voice, bool obeys, bool offenseSlot,
	const std::string* other) {
	SlotCards slot;
	slot.options = collectBattleCards(player, offenseSlot);
	if (other) removeOneCardInstance(slot.options, *other);
	if (!obeys || !(offenseSlot ? voiceAffectsOffense(voice.target) : voiceAffectsDefense(voice.target))) return slot;
	if (voice.demandPlay && voice.target == BeneVoiceTarget::WORTHLESS &&
		(!other || matchesVoice(*other, voice))) return slot;

	std::vector<std::string> filtered;
	for (const std::string& c : slot.options) {
		if (matchesVoice(c, voice) == voice.demandPlay) filtered.push_back(c);
	}
	if (!voice.demandPlay) {
		slot.options = filtered;
	} else if (!filtered.empty()) {   // can't obey: free choice
		slot.options = filtered;
		slot.allowNone = false;
	}
	return slot;
}

BeneVoiceState prepareBeneVoiceForBattle(PhaseContext& ctx, int attackerIdx, int defenderIdx,
	Player* attacker, Player* defender) {
	BeneVoiceState voice;

	int beneIdx = -1;
	int targetIdx = -1;
	Player* benePlayer = nullptr;
	Player* targetPlayer = nullptr;

	if (attacker->getFactionName() == "Bene Gesserit") {
		beneIdx = attackerIdx;
		targetIdx = defenderIdx;
		benePlayer = attacker;
		targetPlayer = defender;
	} else if (defender->getFactionName() == "Bene Gesserit") {
		beneIdx = defenderIdx;
		targetIdx = attackerIdx;
		benePlayer = defender;
		targetPlayer = attacker;
	} else {
		// Alliance power (#107): the Bene Gesserit may Voice their ally's opponent.
		for (int side : {attackerIdx, defenderIdx}) {
			const int ally = ctx.map.allyOf(side);
			if (ally >= 0 && ctx.players[ally]->getFactionName() == "Bene Gesserit") {
				beneIdx = ally;
				benePlayer = ctx.players[ally];
				targetIdx = (side == attackerIdx) ? defenderIdx : attackerIdx;
				targetPlayer = (side == attackerIdx) ? defender : attacker;
			}
		}
		if (!benePlayer) return voice;
	}
	const bool forAlly = beneIdx != attackerIdx && beneIdx != defenderIdx;
	// A Karama already stopped the Voice for this phase (karamaWholePhase).
	if (ctx.reactions && ctx.reactions->blockedThisPhase(ctx, beneIdx, "Voice")) return voice;

	voice.active = true;
	voice.beneIdx = beneIdx;
	voice.targetIdx = targetIdx;

	if (!ctx.adapterFor(beneIdx)) {
		// AI (#71): forbid the weapon type it has no defense against, to keep
		// its (or its ally's) leader alive. A Snooper stops poison, a Shield
		// stops projectiles.
		if (ctx.reactions && ctx.reactions->dispatchKaramaBlock(ctx, beneIdx, "Voice")) {
			voice.active = false;
			return voice;
		}
		const auto& hand = benePlayer->getTreacheryCards();
		const bool hasSnooper = std::find(hand.begin(), hand.end(), "Snooper") != hand.end();
		voice.demandPlay = false;
		voice.target = hasSnooper ? BeneVoiceTarget::WEAPON_PROJECTILE : BeneVoiceTarget::WEAPON_POISON;
		if (ctx.featureSettings.voiceExactCard) {
			// One card of that kind it doesn't hold itself.
			std::vector<std::string> names;
			for (const auto& [name, kind] : voiceCards()) {
				if (kind == voice.target && std::find(hand.begin(), hand.end(), name) == hand.end()) names.push_back(name);
			}
			if (names.empty()) { voice.active = false; return voice; }
			std::uniform_int_distribution<std::size_t> pick(0, names.size() - 1);
			voice.card = names[pick(ctx.rng)];
		}
		ctx.announce(EventType::FACTION_ABILITY_USED,
			"Bene Gesserit use the Voice: " + targetPlayer->getFactionName() + " must not play " + voiceSubject(voice),
			"Bene Gesserit");
		return voice;
	}

	{
		DecisionRequest req;
		req.kind = "yn";
		req.actor_index = voice.beneIdx;
		req.topic = "battle.voice";
		req.prompt = "[Bene Voice] Use Voice against " + targetPlayer->getFactionName() +
			(forAlly ? ", your ally's opponent," : "") + " this battle?";
		auto resp = ctx.adapterFor(beneIdx)->requestDecision(req);
		if (!resp || !resp->valid || resp->payload_json != "y") {
			voice.active = false;
			return voice;
		}
	}

	// Karama-block opportunity: any opponent may cancel this Voice use.
	if (ctx.reactions && ctx.reactions->dispatchKaramaBlock(ctx, voice.beneIdx, "Voice")) {
		voice.active = false;
		return voice;
	}

	if (ctx.featureSettings.voiceExactCard) {
		// Two questions: the order, then the card.
		const bool play = ctx.askChoice(beneIdx, "battle.voice_command",
			"[Bene Voice] Command " + targetPlayer->getFactionName() + ":", {"Must play", "Must not play"}, 1) == 0;
		std::vector<std::string> names;
		for (const auto& entry : voiceCards()) names.push_back(entry.first);
		const int pick = ctx.askChoice(beneIdx, "battle.voice_card",
			"[Bene Voice] " + targetPlayer->getFactionName() + (play ? " must play:" : " must not play:"), names, 0);
		voice.demandPlay = play;
		voice.card = voiceCards()[static_cast<std::size_t>(pick)].first;
		voice.target = voiceCards()[static_cast<std::size_t>(pick)].second;
	} else {
		static const std::vector<std::string> voiceOptions = {
			"PLAY poison weapon", "DON'T PLAY poison weapon",
			"PLAY projectile weapon", "DON'T PLAY projectile weapon",
			"PLAY lasgun", "DON'T PLAY lasgun",
			"PLAY shield", "DON'T PLAY shield",
			"PLAY snooper", "DON'T PLAY snooper",
			"PLAY worthless card", "DON'T PLAY worthless card",
			"PLAY cheap hero", "DON'T PLAY cheap hero"
		};

		int cmd = 0;
		{
			DecisionRequest req;
			req.kind = "select";
			req.actor_index = voice.beneIdx;
			req.topic = "battle.voice_command";
			req.prompt = "[Bene Voice] Command type:";
			req.options = voiceOptions;
			req.allow_none = false;
			auto resp = ctx.adapterFor(beneIdx)->requestDecision(req);
			if (resp && resp->valid) {
				for (int i = 0; i < (int)voiceOptions.size(); ++i) {
					if (voiceOptions[i] == resp->payload_json) { cmd = i + 1; break; }
				}
			}
		}
		if (cmd == 0) { voice.active = false; return voice; }

		voice.demandPlay = (cmd % 2 == 1);
		switch (cmd) {
			case 1: case 2: voice.target = BeneVoiceTarget::WEAPON_POISON; break;
			case 3: case 4: voice.target = BeneVoiceTarget::WEAPON_PROJECTILE; break;
			case 5: case 6: voice.target = BeneVoiceTarget::WEAPON_LASGUN; break;
			case 7: case 8: voice.target = BeneVoiceTarget::DEFENSE_SHIELD; break;
			case 9: case 10: voice.target = BeneVoiceTarget::DEFENSE_SNOOPER; break;
			case 11: case 12: voice.target = BeneVoiceTarget::WORTHLESS; break;
			case 13: case 14: voice.target = BeneVoiceTarget::CHEAP_HERO; break;
		}
	}

	const std::string command = std::string(voice.demandPlay ? "play " : "not play ") + voiceSubject(voice);
	if (!canComplyWithBeneVoice(targetPlayer, voice) && voice.demandPlay) {
		ctx.announce(EventType::FACTION_ABILITY_USED,
			"Bene Gesserit use the Voice: " + targetPlayer->getFactionName() + " must " + command +
				", but can't, so may play freely",
			"Bene Gesserit");
		voice.active = false;
		return voice;
	}
	ctx.announce(EventType::FACTION_ABILITY_USED,
		"Bene Gesserit use the Voice: " + targetPlayer->getFactionName() + " must " + command, "Bene Gesserit");

	return voice;
}

std::string battleElementToString(BattleElementToPeek element) {
	switch (element) {
		case BattleElementToPeek::LEADER: return "leader";
		case BattleElementToPeek::WEAPON: return "weapon";
		case BattleElementToPeek::DEFENSE: return "defense";
		case BattleElementToPeek::DIAL: return "dial";
	}
	return "leader";
}

BattleElementToPeek askAtreidesWhichElementToPeek(PhaseContext& ctx, const Player* atreides, const Player* opponent) {
	BattleElementToPeek choice = BattleElementToPeek::LEADER;

	if (ctx.logger) {
		ctx.logger->logDebug("[Atreides Prescience] " + atreides->getFactionName() +
			" asks " + opponent->getFactionName() + " about one Battle Plan element.");
	}

	if (ctx.adapterFor(atreides->getFactionIndex())) {
		DecisionRequest req;
		req.kind = "select";
		req.actor_index = atreides->getFactionIndex();
		req.topic = "battle.prescience";
		req.prompt = "[Atreides Prescience] Choose which element to reveal from opponent:";
		req.options = {"Leader", "Weapon", "Defense", "Dial (wheel value)"};
		req.allow_none = false;
		auto resp = ctx.adapter->requestDecision(req);
		if (resp && resp->valid) {
			if      (resp->payload_json == "Leader")            choice = BattleElementToPeek::LEADER;
			else if (resp->payload_json == "Weapon")            choice = BattleElementToPeek::WEAPON;
			else if (resp->payload_json == "Defense")           choice = BattleElementToPeek::DEFENSE;
			else if (resp->payload_json == "Dial (wheel value)") choice = BattleElementToPeek::DIAL;
		}
	}

	return choice;
}

AtreidesPeekState prepareAtreidesPeekForBattle(PhaseContext& ctx, int attackerIdx, int defenderIdx,
	Player* attacker, Player* defender) {
	AtreidesPeekState state;
	int atrIdx = -1;
	int sideIdx = -1;
	int oppIdx = -1;
	Player* atrPlayer = nullptr;
	Player* oppPlayer = nullptr;
	if (attacker->getFactionName() == "Atreides") {
		atrIdx = sideIdx = attackerIdx; oppIdx = defenderIdx;
		atrPlayer = attacker; oppPlayer = defender;
	} else if (defender->getFactionName() == "Atreides") {
		atrIdx = sideIdx = defenderIdx; oppIdx = attackerIdx;
		atrPlayer = defender; oppPlayer = attacker;
	} else {
		// Alliance power (#107): Atreides may look into their ally's opponent's plan.
		for (int side : {attackerIdx, defenderIdx}) {
			const int ally = ctx.map.allyOf(side);
			if (ally >= 0 && ctx.players[ally]->getFactionName() == "Atreides") {
				atrIdx = ally;
				sideIdx = side;
				oppIdx = (side == attackerIdx) ? defenderIdx : attackerIdx;
				atrPlayer = ctx.players[ally];
				oppPlayer = (side == attackerIdx) ? defender : attacker;
			}
		}
	}
	if (!atrPlayer) return state;

	// Karama-block opportunity: any opponent may cancel this Prescience use.
	if (ctx.reactions && ctx.reactions->dispatchKaramaBlock(ctx, atrIdx, "Prescience")) {
		return state;
	}

	state.active = true;
	state.atreidesIdx = atrIdx;
	state.sideIdx = sideIdx;
	state.opponentIdx = oppIdx;
	state.element = askAtreidesWhichElementToPeek(ctx, atrPlayer, oppPlayer);

	// The question is public; the answer only Atreides sees.
	ctx.announce(EventType::FACTION_ABILITY_USED,
		"Atreides use prescience to see " + oppPlayer->getFactionName() + "'s " + battleElementToString(state.element) +
			(sideIdx != atrIdx ? " for their ally " + ctx.players[sideIdx]->getFactionName() : std::string()),
		"Atreides");

	return state;
}

bool lockOpponentElementForAtreides(PhaseContext& ctx, const AtreidesPeekState& peek,
	Player* opponent,
	LockedBattleElement& locked,
	const BeneVoiceState& voice,
	const std::string& territory, std::string& sheet) {
	const bool obeys = voice.active && peek.opponentIdx == voice.targetIdx;
	// Without a leader or Cheap Hero the opponent plays no cards.
	const bool playsCards = canFieldLeader(opponent, territory,
		obeys && !voice.demandPlay && voice.target == BeneVoiceTarget::CHEAP_HERO);
	auto commitCard = [&](bool offense) {
		if (!playsCards) return std::string();
		const SlotCards slot = slotCards(opponent, voice, obeys, offense, nullptr);
		return selectBattleCard(ctx, opponent, slot.options, offense, slot.allowNone, sheet, true);
	};
	if (!peek.active) {
		return true;
	}

	locked.active = true;
	locked.element = peek.element;

	if (ctx.logger) {
		ctx.logger->logDebug("[Atreides Prescience] Opponent must now reveal and lock: " +
			battleElementToString(peek.element));
	}

	switch (peek.element) {
		case BattleElementToPeek::LEADER: {
			const bool voiceApplies = obeys && voice.target == BeneVoiceTarget::CHEAP_HERO;
			BattleLeaderChoice choice = selectBattleLeaderChoice(ctx, opponent, peek.sideIdx, territory, sheet,
				voiceApplies && voice.demandPlay,
				voiceApplies && !voice.demandPlay);
			if (!choice.valid) {
				return false;
			}
			locked.leaderChoice = choice;
			locked.hasLeader = true;
			markLeaderFielded(opponent, choice, territory);
			ctx.announceSecret(EventType::FACTION_ABILITY_USED, "",
				"Atreides foresee " + opponent->getFactionName() + "'s leader: " +
					(choice.noLeader ? std::string("none")
						: choice.leaderName + " (" + std::to_string(choice.leaderPower) + ")"),
				peek.knownBy(), "Atreides");
			break;
		}
		case BattleElementToPeek::WEAPON: {
			locked.weapon = commitCard(true);
			locked.hasWeapon = true;
			ctx.announceSecret(EventType::FACTION_ABILITY_USED, "",
				"Atreides foresee " + opponent->getFactionName() + "'s weapon: " +
					(locked.weapon.empty() ? std::string("none") : locked.weapon),
				peek.knownBy(), "Atreides");
			break;
		}
		case BattleElementToPeek::DEFENSE: {
			locked.defense = commitCard(false);
			locked.hasDefense = true;
			ctx.announceSecret(EventType::FACTION_ABILITY_USED, "",
				"Atreides foresee " + opponent->getFactionName() + "'s defense: " +
					(locked.defense.empty() ? std::string("none") : locked.defense),
				peek.knownBy(), "Atreides");
			break;
		}
		case BattleElementToPeek::DIAL: {
			if (ctx.logger) {
				ctx.logger->logDebug("[Atreides Prescience] Dial will be revealed and locked now.");
			}
			break;
		}
	}

	return true;
}

}

namespace {

// Storm and battles (#119, rulebook): "Forces may not battle if either force
// is in storm", and players "cannot battle one another in a territory if
// their forces are separated by a sector in storm". The storm splits a
// territory it covers into the sectors on either side of it; a stack's side
// is found by walking clockwise until the storm or the territory's edge.
int stormSide(const territory& terr, int sector, int storm) {
	if (sector == storm) return -1;
	auto inTerr = [&](int s) { return std::find(terr.sectors.begin(), terr.sectors.end(), s) != terr.sectors.end(); };
	if (!inTerr(storm)) return 0;
	for (int s = sector % TOTAL_SECTORS + 1; inTerr(s); s = s % TOTAL_SECTORS + 1) {
		if (s == storm) return 1;
		if (s == sector) break;
	}
	return 2;
}

} // namespace

bool BattlePhase::canBattle(const GameMap& map, const std::string& territoryName, int a, int b, int stormSector) {
	const territory* terr = map.getTerritory(territoryName);
	if (terr == nullptr) return false;
	std::set<int> sidesA, sidesB;
	for (const auto& stack : terr->unitsPresent) {
		if (stack.advisor || stack.normal_units + stack.elite_units <= 0) continue;
		const int side = stormSide(*terr, stack.sector, stormSector);
		if (side < 0) continue;
		if (stack.factionOwner == a) sidesA.insert(side);
		if (stack.factionOwner == b) sidesB.insert(side);
	}
	for (int side : sidesA) {
		if (sidesB.count(side)) return true;
	}
	return false;
}

BattlePhase::BattlePhase() {
}

void BattlePhase::execute(PhaseContext& ctx) {
	if (ctx.logger) {
		ctx.logger->logDebug("BATTLE Phase");
	}

	// Get view for this phase
	auto view = ctx.getBattleView();

	// Battle resolution follows turn order
	// Each player's turn: resolve all their contested battles
	const auto& turnOrder = view.turnOrder;
	int totalBattles = 0;

	for (int playerIdx : turnOrder) {
		Player* attacker = view.players[playerIdx];
		
		// Find all contested territories where this player has units
		std::vector<std::string> contestedTerritories;
		const auto& territories = view.map.getTerritories();
		
		for (const auto& terr : territories) {
			// Skip Polar Sink (no battles)
			if (terr.name == "Polar Sink") continue;
			
			// Check if this player has units here
			int playerUnits = view.map.getCombatUnitsInTerritory(terr.name, playerIdx);
			if (playerUnits == 0) continue;
			
			// Check if contested (other players also have units)
			bool contested = false;
			for (size_t i = 0; i < view.players.size(); ++i) {
				// Allies never battle each other.
				if (i != (size_t)playerIdx && static_cast<int>(i) != view.map.allyOf(playerIdx)) {
					if (canBattle(view.map, terr.name, playerIdx, static_cast<int>(i), battleStorm(ctx))) {
						contested = true;
						break;
					}
				}
			}
			
			if (contested) {
				contestedTerritories.push_back(terr.name);
			}
		}

		// Player resolves battles in contested territories
		while (!contestedTerritories.empty()) {
			if (ctx.adapterFor(playerIdx) && contestedTerritories.size() > 1) {
				DecisionRequest req;
				req.kind = "select";
				req.actor_index = playerIdx;
				req.topic = "battle.choose";
				req.prompt = attacker->getFactionName() + "'s contested territories — choose which to battle first:";
				req.options = contestedTerritories;
				req.allow_none = false;
				auto resp = ctx.adapter->requestDecision(req);
				std::string chosen = contestedTerritories[0];
				if (resp && resp->valid && !resp->payload_json.empty()) {
					chosen = resp->payload_json;
				}
				int choice = 0;
				for (int i = 0; i < (int)contestedTerritories.size(); ++i) {
					if (contestedTerritories[i] == chosen) { choice = i; break; }
				}

				resolveBattle(ctx, playerIdx, contestedTerritories[choice]);
				totalBattles++;
				contestedTerritories.erase(contestedTerritories.begin() + choice);
			} else if (!contestedTerritories.empty()) {
				// Only one contested territory or non-interactive mode
				resolveBattle(ctx, playerIdx, contestedTerritories[0]);
				totalBattles++;
				contestedTerritories.erase(contestedTerritories.begin());
			}
		}
	}

	if (ctx.logger) {
		if (totalBattles == 0) {
			ctx.logger->logDebug("No battles occurred this turn.");
		} else {
			ctx.logger->logDebug("=== " + std::to_string(totalBattles) + " battle(s) resolved ===");
		}
	}
}

// Rulebook: "If three or more players are in the same territory, the
// aggressor picks who they will battle first, second, etc. for as long as
// they survive." The AI fights the weakest first (#120).
void BattlePhase::resolveBattle(PhaseContext& ctx, int attackerIdx, const std::string& territoryName) {
	auto view = ctx.getBattleView();
	Player* attacker = view.players[attackerIdx];
	// Each battle removes the loser's forces, so this ends; the cap is a guard.
	for (size_t round = 0; round < view.players.size(); ++round) {
		std::vector<int> defenders;
		std::vector<std::string> names;
		int weakest = 0;
		for (size_t i = 0; i < view.players.size(); ++i) {
			const int d = static_cast<int>(i);
			if (d == attackerIdx || d == view.map.allyOf(attackerIdx)) continue;
			if (!canBattle(view.map, territoryName, attackerIdx, d, battleStorm(ctx))) continue;
			if (!defenders.empty() && view.map.getCombatUnitsInTerritory(territoryName, d) <
					view.map.getCombatUnitsInTerritory(territoryName, defenders[weakest])) {
				weakest = static_cast<int>(defenders.size());
			}
			defenders.push_back(d);
			names.push_back(view.players[i]->getFactionName());
		}
		if (defenders.empty()) return;
		int pick = 0;
		if (defenders.size() > 1) {
			pick = ctx.askChoice(attackerIdx, "battle.opponent",
				attacker->getFactionName() + ", who do you battle first in " + territoryName + "?",
				names, weakest, {{"territory", territoryName}});
		}
		if (pick < 0) pick = 0;
		resolveDuel(ctx, attackerIdx, defenders[static_cast<size_t>(pick)], territoryName);
		// Captured leaders go home once they have fought, or when the
		// Harkonnen have no leader of their own left.
		const int harkonnen = ctx.playerOf("Harkonnen");
		if (auto* hark = dynamic_cast<HarkonnenAbility*>(ctx.getAbility(harkonnen))) hark->returnCapturedLeaders(ctx);
	}
}

void BattlePhase::resolveDuel(PhaseContext& ctx, int attackerIdx, int defenderIdx, const std::string& territoryName) {
	auto view = ctx.getBattleView();
	planSpice.clear();
	planHalves.clear();
	aiDuel.clear();
	aiDuel[attackerIdx] = {defenderIdx, true, -1, false, false};
	aiDuel[defenderIdx] = {attackerIdx, false, -1, false, false};
	for (auto& [idx, duel] : aiDuel) {
		duel.hasWeapon = playsRealCard(collectBattleCards(view.players[idx], true));
		duel.hasDefense = playsRealCard(collectBattleCards(view.players[idx], false));
	}
	Player* attacker = view.players[attackerIdx];
	Player* defender = view.players[defenderIdx];
	if (ctx.logger) {
		ctx.logger->logDebug("=== Battle in " + territoryName + " ===");
		ctx.logger->logDebug(attacker->getFactionName() + " (attacker) vs " + defender->getFactionName());
	}

	// The battle screen (#56) reads these details; the message is for the log.
	if (ctx.logger) {
		Event e(EventType::BATTLE_STARTED,
			attacker->getFactionName() + " attacks " + defender->getFactionName() + " in " + territoryName,
			ctx.turnNumber, "BATTLE");
		e.playerFaction = attacker->getFactionName();
		e.territory = territoryName;
		e.details = {
			{"attacker", attacker->getFactionName()},
			{"defender", defender->getFactionName()},
			{"attacker_forces", std::to_string(view.map.getCombatUnitsInTerritory(territoryName, attackerIdx))},
			{"defender_forces", std::to_string(view.map.getCombatUnitsInTerritory(territoryName, defenderIdx))},
		};
		ctx.logger->logEvent(e);
	}

	const std::string attackerFaction = attacker->getFactionName();
	const std::string defenderFaction = defender->getFactionName();
	int attackerEliteStrength = 1;
	int defenderEliteStrength = 1;
	// Sardaukar and Fedaykin count 2 when their advanced rule is on;
	// Sardaukar count 1 against the Fremen.
	auto eliteStrength = [&](const std::string& self, const std::string& other) {
		if (self == "Emperor") return (ctx.featureSettings.emperorSardaukar && other != "Fremen") ? 2 : 1;
		if (self == "Fremen") return ctx.featureSettings.fremenFedaykin ? 2 : 1;
		return 1;
	};
	attackerEliteStrength = eliteStrength(attackerFaction, defenderFaction);
	defenderEliteStrength = eliteStrength(defenderFaction, attackerFaction);
	// Precedence when both are present: Bene Voice first, then Atreides question, then normal flow.
	if (ctx.reactions) {
		ctx.reactions->dispatchBeforeBattlePlanReveal(ctx, attackerIdx, defenderIdx);
	}
	Truthtrance::offer(ctx, {attackerIdx, defenderIdx, view.map.allyOf(attackerIdx), view.map.allyOf(defenderIdx)});
	BeneVoiceState beneVoice = prepareBeneVoiceForBattle(ctx, attackerIdx, defenderIdx, attacker, defender);
	AtreidesPeekState atreidesPeek =
		prepareAtreidesPeekForBattle(ctx, attackerIdx, defenderIdx, attacker, defender);
	LockedBattleElement lockedElement;
	// The plan sheet (#153): everything the battle screen needs to lay out a
	// player's plan at once, as JSON (see snapshot_schema.md). `asks` is "plan",
	// or the one part Atreides prescience makes them commit first.
	auto makeSheet = [&](int idx, int eliteStrength, const std::string& asks) -> std::string {
		if (!ctx.adapterFor(idx)) return "";
		using json = nlohmann::json;
		const Player* player = view.players[idx];
		const bool obeys = beneVoice.active && idx == beneVoice.targetIdx;
		const bool isLocked = asks == "plan" && lockedElement.active && idx == atreidesPeek.opponentIdx;
		const bool voiceHero = obeys && beneVoice.target == BeneVoiceTarget::CHEAP_HERO;
		const std::string order = !obeys ? std::string() :
			std::string("The Voice: you must ") + (beneVoice.demandPlay ? "play " : "not play ") + voiceSubject(beneVoice);
		json sheet = {{"asks", asks}, {"territory", territoryName}, {"voice", order},
			{"locked", json::object()}, {"leaders", json::array()}, {"cards", json::array()}};

		const bool mustHero = voiceHero && beneVoice.demandPlay && hasCheapHeroCard(player);
		auto addLeader = [&](const std::string& option, const std::string& name, int power, bool captured, bool blocked) {
			sheet["leaders"].push_back({{"option", option}, {"name", name}, {"power", power},
				{"captured", captured}, {"blocked", blocked ? order : std::string()}});
		};
		for (const Leader* l : battleLeaders(player)) {
			if (!leaderAvailable(*l, territoryName)) continue;
			addLeader(l->name + " (power:" + std::to_string(l->power) + ")", l->name, l->power, l->capturedFrom >= 0, mustHero);
		}
		if (hasCheapHeroCard(player)) {
			addLeader("Cheap Hero (power:0)", "Cheap Hero", 0, false, voiceHero && !beneVoice.demandPlay);
		}
		if (ctx.featureSettings.leaderlessByChoice && !sheet["leaders"].empty()) {
			addLeader(kNoLeaderOption, "", 0, false, mustHero);
		}

		const std::string* lockedWeapon = isLocked && lockedElement.hasWeapon ? &lockedElement.weapon : nullptr;
		const std::string* lockedDefense = isLocked && lockedElement.hasDefense ? &lockedElement.defense : nullptr;
		const SlotCards weapons = slotCards(player, beneVoice, obeys, true, lockedDefense);
		const SlotCards defenses = slotCards(player, beneVoice, obeys, false, lockedWeapon);
		auto has = [](const std::vector<std::string>& v, const std::string& c) {
			return std::find(v.begin(), v.end(), c) != v.end();
		};
		json mustPlay = json::array();
		const bool eitherSlot = obeys && beneVoice.demandPlay && beneVoice.target == BeneVoiceTarget::WORTHLESS &&
			!(lockedWeapon && matchesVoice(*lockedWeapon, beneVoice)) &&
			!(lockedDefense && matchesVoice(*lockedDefense, beneVoice));
		for (const std::string& card : player->getTreacheryCards()) {
			const bool w = isOffenseCard(card), d = isDefenseCard(card);
			if (!w && !d) continue;
			sheet["cards"].push_back({{"name", card}, {"weapon", w}, {"defense", d},
				{"weapon_blocked", w && !has(weapons.options, card) ? order : std::string()},
				{"defense_blocked", d && !has(defenses.options, card) ? order : std::string()}});
			if (eitherSlot && matchesVoice(card, beneVoice)) mustPlay.push_back(card);
		}
		sheet["weapon_none"] = weapons.allowNone;
		sheet["defense_none"] = defenses.allowNone;
		sheet["must_play"] = mustPlay;   // one of these, in either slot

		AtreidesAbility* kh = kwisatzHaderachOf(ctx, idx);
		sheet["kwisatz_haderach"] = kh && kh->khAvailable(ctx.turnNumber, territoryName);

		// The dial for each amount of spice, in half points.
		auto [n, e] = view.map.getCombatUnitBreakdown(territoryName, idx);
		const int maxSpice = needsNoSpice(ctx, idx) ? 0 : std::min(player->getSpice(), n + e);
		const auto spiceBefore = planSpice;
		sheet["dials"] = json::array();
		for (int spice = 0; spice <= maxSpice; ++spice) {
			planSpice[idx] = spice;
			const bool halves = !needsNoSpice(ctx, idx) && spice < n + e;
			// With nothing but forces worth 2, only even strengths exist.
			const int step = halves ? 1 : (n == 0 && eliteStrength == 2) ? 4 : 2;
			sheet["dials"].push_back({{"max", strengthHalves(ctx, idx, n + e, n, e, eliteStrength)}, {"step", step}});
		}
		planSpice = spiceBefore;
		sheet["spice"] = player->getSpice();
		sheet["forces"] = n + e;

		if (isLocked) {
			json& locked = sheet["locked"];
			if (lockedElement.hasLeader) {
				locked["leader"] = {{"name", lockedElement.leaderChoice.leaderName}, {"power", lockedElement.leaderChoice.leaderPower}};
			}
			if (lockedElement.hasWeapon) locked["weapon"] = lockedElement.weapon;
			if (lockedElement.hasDefense) locked["defense"] = lockedElement.defense;
			if (lockedElement.hasDial) {
				locked["spice"] = planSpice[idx];
				locked["dial"] = dialedHalves(ctx, idx, lockedElement.dialValue, n, e, eliteStrength);
			}
		}
		return sheet.dump();
	};

	if (atreidesPeek.active) {
		Player* opponent = view.players[atreidesPeek.opponentIdx];
		const int opponentEliteStrength =
			(atreidesPeek.opponentIdx == attackerIdx) ? attackerEliteStrength : defenderEliteStrength;
		planSheet = makeSheet(atreidesPeek.opponentIdx, opponentEliteStrength, battleElementToString(atreidesPeek.element));
		if (!lockOpponentElementForAtreides(ctx, atreidesPeek, opponent, lockedElement, beneVoice, territoryName, planSheet)) {
			return;
		}
		if (lockedElement.active && lockedElement.element == BattleElementToPeek::DIAL) {
			int units = view.map.getCombatUnitsInTerritory(territoryName, atreidesPeek.opponentIdx);
			lockedElement.dialValue = getBattleWheelChoice(ctx, atreidesPeek.opponentIdx, units,
				territoryName, opponentEliteStrength);
			lockedElement.hasDial = true;
			ctx.announceSecret(EventType::FACTION_ABILITY_USED, "",
				"Atreides foresee " + view.players[atreidesPeek.opponentIdx]->getFactionName() + " committing " +
					countOf(lockedElement.dialValue, "force", "forces"),
				atreidesPeek.knownBy(), "Atreides");
		}
	}

	BattleLeaderChoice defenderChoice;
	BattleLeaderChoice attackerChoice;
	int defenderLeaderPower = 0;
	int attackerLeaderPower = 0;
	bool attackerKH = false;   // the Kwisatz Haderach accompanies the leader (#94)
	bool defenderKH = false;
	std::string defenderWeapon;
	std::string defenderDefense;
	std::string attackerWeapon;
	std::string attackerDefense;
	int defWheelValue = 0;
	int wheelValue = 0;

	auto commitPlanForPlayer = [&](int playerIdx, Player* player, int eliteStrength,
		BattleLeaderChoice& outChoice, int& outLeaderPower, std::string& outWeapon,
		std::string& outDefense, int& outDialValue, bool& outKH) -> bool {
		if (ctx.logger) {
			ctx.logger->logDebug("--- Battle Plan: " + player->getFactionName() + " ---");
		}

		const int foeIdx = playerIdx == attackerIdx ? defenderIdx : attackerIdx;
		const bool thisIsLockedOpponent = (lockedElement.active && playerIdx == atreidesPeek.opponentIdx);
		const bool thisIsVoiceTarget = (beneVoice.active && playerIdx == beneVoice.targetIdx);
		planSheet = makeSheet(playerIdx, eliteStrength, "plan");

		if (thisIsLockedOpponent && lockedElement.hasLeader) {
			outChoice = lockedElement.leaderChoice;
		} else {
			bool forceCheapHero = false;
			bool forbidCheapHero = false;
			if (thisIsVoiceTarget && beneVoice.target == BeneVoiceTarget::CHEAP_HERO) {
				forceCheapHero = beneVoice.demandPlay;
				forbidCheapHero = !beneVoice.demandPlay;
			}
			outChoice = selectBattleLeaderChoice(ctx, player, foeIdx, territoryName, planSheet, forceCheapHero, forbidCheapHero);
			if (!outChoice.valid && forceCheapHero) {
				// Cannot comply with "play cheap hero" -> may do as they wish.
				outChoice = selectBattleLeaderChoice(ctx, player, foeIdx, territoryName, planSheet);
			}
			if (!outChoice.valid) return false;
			markLeaderFielded(player, outChoice, territoryName);
		}
		outLeaderPower = outChoice.leaderPower;

		// The Kwisatz Haderach can join a leader or Cheap Hero (never alone),
		// in one territory per turn. The AI always sends it.
		outKH = false;
		AtreidesAbility* kh = outChoice.noLeader ? nullptr : kwisatzHaderachOf(ctx, playerIdx);
		if (kh && kh->khAvailable(ctx.turnNumber, territoryName)) {
			std::map<std::string, std::string> facts = {{"territory", territoryName}, {"leader", outChoice.leaderName}};
			attachSheet(facts, planSheet);
			outKH = ctx.askYesNo(playerIdx, "battle.kwisatz_haderach",
				"Send the Kwisatz Haderach with " + outChoice.leaderName + " (+2, and it can't turn traitor)?",
				true, facts);
			if (outKH) kh->khUse(ctx.turnNumber, territoryName);
		}

		// Without a leader or Cheap Hero: no treachery cards (rulebook).
		if (outChoice.noLeader) {
			outWeapon.clear();
			outDefense.clear();
		} else {
			const bool weaponLocked = thisIsLockedOpponent && lockedElement.hasWeapon;
			const bool defenseLocked = thisIsLockedOpponent && lockedElement.hasDefense;
			if (weaponLocked) {
				outWeapon = lockedElement.weapon;
			} else {
				const SlotCards slot = slotCards(player, beneVoice, thisIsVoiceTarget, true,
					defenseLocked ? &lockedElement.defense : nullptr);
				outWeapon = selectBattleCard(ctx, player, slot.options, true, slot.allowNone, planSheet);
			}
			if (defenseLocked) {
				outDefense = lockedElement.defense;
			} else {
				const SlotCards slot = slotCards(player, beneVoice, thisIsVoiceTarget, false, &outWeapon);
				outDefense = selectBattleCard(ctx, player, slot.options, false, slot.allowNone, planSheet);
			}
		}

		if (thisIsLockedOpponent && lockedElement.hasDial) {
			outDialValue = lockedElement.dialValue;
		} else {
			AiDuel& duel = aiDuel[playerIdx];
			duel.leader = outLeaderPower + (outKH ? AtreidesAbility::kKwisatzHaderachStrength : 0);
			duel.hasWeapon = playsRealCard({outWeapon});
			duel.hasDefense = playsRealCard({outDefense});
			int units = view.map.getCombatUnitsInTerritory(territoryName, playerIdx);
			outDialValue = getBattleWheelChoice(ctx, playerIdx, units, territoryName, eliteStrength);
		}

		return true;
	};

	if (atreidesPeek.active) {
		Player* atreidesPlayer = view.players[atreidesPeek.sideIdx];
		Player* opponentPlayer = view.players[atreidesPeek.opponentIdx];
		const int atreidesEliteStrength =
			(atreidesPeek.sideIdx == attackerIdx) ? attackerEliteStrength : defenderEliteStrength;
		const int opponentEliteStrength =
			(atreidesPeek.opponentIdx == attackerIdx) ? attackerEliteStrength : defenderEliteStrength;

		if (!commitPlanForPlayer(atreidesPeek.sideIdx, atreidesPlayer, atreidesEliteStrength,
			(atreidesPeek.sideIdx == attackerIdx ? attackerChoice : defenderChoice),
			(atreidesPeek.sideIdx == attackerIdx ? attackerLeaderPower : defenderLeaderPower),
			(atreidesPeek.sideIdx == attackerIdx ? attackerWeapon : defenderWeapon),
			(atreidesPeek.sideIdx == attackerIdx ? attackerDefense : defenderDefense),
			(atreidesPeek.sideIdx == attackerIdx ? wheelValue : defWheelValue),
			(atreidesPeek.sideIdx == attackerIdx ? attackerKH : defenderKH))) {
			return;
		}

		if (!commitPlanForPlayer(atreidesPeek.opponentIdx, opponentPlayer, opponentEliteStrength,
			(atreidesPeek.opponentIdx == attackerIdx ? attackerChoice : defenderChoice),
			(atreidesPeek.opponentIdx == attackerIdx ? attackerLeaderPower : defenderLeaderPower),
			(atreidesPeek.opponentIdx == attackerIdx ? attackerWeapon : defenderWeapon),
			(atreidesPeek.opponentIdx == attackerIdx ? attackerDefense : defenderDefense),
			(atreidesPeek.opponentIdx == attackerIdx ? wheelValue : defWheelValue),
			(atreidesPeek.opponentIdx == attackerIdx ? attackerKH : defenderKH))) {
			return;
		}
	} else {
		if (!commitPlanForPlayer(defenderIdx, defender, defenderEliteStrength,
			defenderChoice, defenderLeaderPower, defenderWeapon, defenderDefense, defWheelValue, defenderKH)) {
			return;
		}
		if (!commitPlanForPlayer(attackerIdx, attacker, attackerEliteStrength,
			attackerChoice, attackerLeaderPower, attackerWeapon, attackerDefense, wheelValue, attackerKH)) {
			return;
		}
	}


	if (ctx.logger) {
		ctx.logger->logDebug(attacker->getFactionName() + " battle cards: weapon=" +
			(attackerWeapon.empty() ? "None" : attackerWeapon) + ", defense=" +
			(attackerDefense.empty() ? "None" : attackerDefense));
		ctx.logger->logDebug(defender->getFactionName() + " battle cards: weapon=" +
			(defenderWeapon.empty() ? "None" : defenderWeapon) + ", defense=" +
			(defenderDefense.empty() ? "None" : defenderDefense));
	}

	// Both plans are now committed: reveal them (the battle screen shows them
	// side by side). "dial" is the strength on the wheel, as asked.
	if (ctx.logger) {
		auto dialStrength = [&](int idx, int units, int eliteStrength) {
			auto [n, el] = view.map.getCombatUnitBreakdown(territoryName, idx);
			return dialedHalves(ctx, idx, units, n, el, eliteStrength);
		};
		auto planText = [&](const std::string& faction, const BattleLeaderChoice& leader,
				const std::string& weapon, const std::string& defense, int dial, bool kwisatzHaderach) {
			std::string t = faction + ": " + (leader.noLeader ? std::string("no leader") : leader.leaderName);
			if (!leader.usedCheapHero && !leader.noLeader) t += " (" + std::to_string(leader.leaderPower) + ")";
			if (kwisatzHaderach) t += " with the Kwisatz Haderach (+2)";
			t += ", " + (weapon.empty() ? std::string("no weapon") : weapon);
			t += ", " + (defense.empty() ? std::string("no defense") : defense);
			return t + ", dial " + halfText(dial);
		};
		const int aDial = dialStrength(attackerIdx, wheelValue, attackerEliteStrength);
		const int dDial = dialStrength(defenderIdx, defWheelValue, defenderEliteStrength);
		auto spiceText = [&](int idx) {
			return ctx.featureSettings.advancedCombat && planSpice[idx] > 0
				? ", " + std::to_string(planSpice[idx]) + " spice" : std::string();
		};
		Event e(EventType::BATTLE_PLANS_REVEALED,
			planText(attackerFaction, attackerChoice, attackerWeapon, attackerDefense, aDial, attackerKH) +
				spiceText(attackerIdx) + "  vs  " +
				planText(defenderFaction, defenderChoice, defenderWeapon, defenderDefense, dDial, defenderKH) +
				spiceText(defenderIdx),
			ctx.turnNumber, "BATTLE");
		e.territory = territoryName;
		e.details = {
			{"attacker", attackerFaction},
			{"defender", defenderFaction},
			{"attacker_leader", attackerChoice.leaderName},
			{"attacker_leader_power", std::to_string(attackerChoice.leaderPower)},
			{"attacker_weapon", attackerWeapon},
			{"attacker_defense", attackerDefense},
			{"attacker_dial", halfText(aDial)},
			{"defender_leader", defenderChoice.leaderName},
			{"defender_leader_power", std::to_string(defenderChoice.leaderPower)},
			{"defender_weapon", defenderWeapon},
			{"defender_defense", defenderDefense},
			{"defender_dial", halfText(dDial)},
		};
		if (ctx.featureSettings.advancedCombat) {
			e.details["attacker_spice"] = std::to_string(planSpice[attackerIdx]);
			e.details["defender_spice"] = std::to_string(planSpice[defenderIdx]);
		}
		if (attackerKH) e.details["attacker_kwisatz_haderach"] = "1";
		if (defenderKH) e.details["defender_kwisatz_haderach"] = "1";
		ctx.logger->logEvent(e);
	}
	// Every treachery card in the plans counts as played (#58). The log
	// already shows them in the plans line; these are for stats.
	for (const auto& [faction, card] : std::vector<std::pair<std::string, std::string>>{
			{attackerFaction, attackerChoice.usedCheapHero ? "Cheap Hero" : ""},
			{attackerFaction, attackerWeapon}, {attackerFaction, attackerDefense},
			{defenderFaction, defenderChoice.usedCheapHero ? "Cheap Hero" : ""},
			{defenderFaction, defenderWeapon}, {defenderFaction, defenderDefense}}) {
		if (card.empty()) continue;
		ctx.announce(EventType::TREACHERY_CARD_PLAYED, faction + " plays " + card + " in battle", faction,
			territoryName, {{"card", card}, {"window", "BattlePlan"}});
	}

	// --- Traitors (#77) ------------------------------------------------------
	// Plans are revealed: a player holding a traitor card that names the
	// opponent's leader may call the treachery. That settles the battle before
	// anything else (no Lasgun/Shield, no strength comparison):
	//   one traitor:  the caller wins and loses nothing (keeps forces and
	//                 cards) and collects the traitor leader's value in spice;
	//                 the betrayed player loses every force in the territory,
	//                 the leader, and the cards they played.
	//   both:         both players lose everything in the territory.
	// The AI always calls; human seats are asked. Cheap Heroes can't be traitors.
	// Alliance power (#107): Harkonnen may call a traitor they hold against
	// their ally's opponent; the ally wins (and collects the spice).
	// Returns the index of the player who revealed the traitor, or -1.
	// A leader with the Kwisatz Haderach can't turn traitor (#94).
	auto callsTraitor = [&](int sideIdx, Player* side, const BattleLeaderChoice& opponentLeader, bool opponentKH) {
		if (opponentLeader.usedCheapHero || opponentLeader.leaderName.empty() || opponentKH) return -1;
		// House rule (#124): a leader the Harkonnen captured works for the
		// faction it belongs to, no traitor card needed.
		const bool ownLeader = ctx.featureSettings.capturedLeadersAreTraitors && opponentLeader.capturedFrom == sideIdx;
		auto holds = [&](const Player* p) {
			const auto& traitors = p->getTraitorCards();
			return std::find(traitors.begin(), traitors.end(), opponentLeader.leaderName) != traitors.end();
		};
		int callerIdx = -1;
		if (ownLeader || holds(side)) {
			callerIdx = sideIdx;
		} else {
			const int ally = view.map.allyOf(sideIdx);
			if (ally >= 0 && view.players[ally]->getFactionName() == "Harkonnen" && holds(view.players[ally])) {
				callerIdx = ally;
			}
		}
		if (callerIdx < 0) return -1;
		Player* caller = view.players[callerIdx];
		if (IInteractionAdapter* adapter = ctx.adapterFor(callerIdx)) {
			DecisionRequest req;
			req.kind = "yn";
			req.actor_index = callerIdx;
			req.topic = "battle.traitor";
			req.prompt = "Traitor! " + opponentLeader.leaderName + " leads the opposing forces and secretly works for " +
				caller->getFactionName() + ". Reveal the traitor and " +
				(callerIdx == sideIdx ? std::string("win this battle?")
					: "make your ally " + side->getFactionName() + " win this battle?");
			if (callerIdx != sideIdx) req.context = {{"ally", side->getFactionName()}};
			auto resp = adapter->requestDecision(req);
			if (!resp || !resp->valid || resp->payload_json != "y") return -1;
		}
		return callerIdx;
	};
	const int attackerTraitorCaller = callsTraitor(attackerIdx, attacker, defenderChoice, defenderKH);
	const int defenderTraitorCaller = callsTraitor(defenderIdx, defender, attackerChoice, attackerKH);
	const bool attackerCallsTraitor = attackerTraitorCaller >= 0;
	const bool defenderCallsTraitor = defenderTraitorCaller >= 0;

	// Advanced combat (#123): the spice in each plan goes to the bank, win or
	// lose, except for the winner when a traitor decides the battle.
	if (ctx.featureSettings.advancedCombat) {
		for (const auto& [idx, wonByTraitor] : {
				std::pair<int, bool>{attackerIdx, attackerCallsTraitor && !defenderCallsTraitor},
				{defenderIdx, defenderCallsTraitor && !attackerCallsTraitor}}) {
			const int paid = std::min(planSpice[idx], view.players[idx]->getSpice());
			if (paid <= 0 || wonByTraitor) continue;
			view.players[idx]->removeSpice(paid);
			ctx.announce(EventType::FACTION_ABILITY_USED,
				view.players[idx]->getFactionName() + " pay " + std::to_string(paid) + " spice for their battle plan",
				view.players[idx]->getFactionName(), territoryName, {{"spice", std::to_string(paid)}});
		}
	}

	if (attackerCallsTraitor || defenderCallsTraitor) {
		auto revealEvent = [&](Player* caller, const std::string& leaderName) {
			if (!ctx.logger) return;
			Event e(EventType::TRAITOR_REVEALED,
				leaderName + " was a traitor working for " + caller->getFactionName() + "!",
				ctx.turnNumber, "BATTLE");
			e.playerFaction = caller->getFactionName();
			e.territory = territoryName;
			ctx.logger->logEvent(e);
		};
		auto discardPlayed = [&](Player* p, const std::string& weapon, const std::string& defense, bool cheapHero) {
			if (!weapon.empty()) ctx.discardCard(p, weapon);
			if (!defense.empty()) ctx.discardCard(p, defense);
			if (cheapHero) ctx.discardCard(p, "Cheap Hero");
		};
		auto loseEverything = [&](int idx, Player* p, const BattleLeaderChoice& leader,
				const std::string& weapon, const std::string& defense) {
			auto [n, e] = view.map.getCombatUnitBreakdown(territoryName, idx);
			killForces(ctx, view.map, territoryName, idx, n, e);
			if (!leader.usedCheapHero) killLeaderByName(ctx, p, leader.leaderName);
			discardPlayed(p, weapon, defense, leader.usedCheapHero);
		};

		if (attackerCallsTraitor && defenderCallsTraitor) {
			revealEvent(view.players[attackerTraitorCaller], defenderChoice.leaderName);
			revealEvent(view.players[defenderTraitorCaller], attackerChoice.leaderName);
			loseEverything(attackerIdx, attacker, attackerChoice, attackerWeapon, attackerDefense);
			loseEverything(defenderIdx, defender, defenderChoice, defenderWeapon, defenderDefense);
			if (ctx.logger) {
				Event e(EventType::BATTLE_RESOLVED,
					"Both leaders were traitors in " + territoryName + ": both sides lose everything",
					ctx.turnNumber, "BATTLE");
				e.territory = territoryName;
				e.details = {{"outcome", "double_traitor"}};
				ctx.logger->logEvent(e);
			}
			return;
		}

		const bool attackerWins = attackerCallsTraitor;
		const int winnerIdx = attackerWins ? attackerIdx : defenderIdx;
		const int loserIdx = attackerWins ? defenderIdx : attackerIdx;
		Player* winner = attackerWins ? attacker : defender;
		Player* loser = attackerWins ? defender : attacker;
		const BattleLeaderChoice& betrayed = attackerWins ? defenderChoice : attackerChoice;
		const BattleLeaderChoice& winnerLeader = attackerWins ? attackerChoice : defenderChoice;

		revealEvent(view.players[attackerWins ? attackerTraitorCaller : defenderTraitorCaller], betrayed.leaderName);
		const int reward = betrayed.leaderPower;
		loseEverything(loserIdx, loser, betrayed,
			attackerWins ? defenderWeapon : attackerWeapon,
			attackerWins ? defenderDefense : attackerDefense);
		// The winner keeps its forces and the cards it played; a Cheap Hero is
		// still spent.
		if (winnerLeader.usedCheapHero) ctx.discardCard(winner, "Cheap Hero");
		winner->addSpice(reward);
		if (ctx.logger) {
			ctx.logger->logDebug("Traitor reward: " + winner->getFactionName() + " gains " +
				std::to_string(reward) + " spice for " + betrayed.leaderName + ".");
			Event e(EventType::BATTLE_RESOLVED,
				winner->getFactionName() + " defeats " + loser->getFactionName() + " in " + territoryName +
				" (traitor " + betrayed.leaderName + ")",
				ctx.turnNumber, "BATTLE");
			e.playerFaction = winner->getFactionName();
			e.territory = territoryName;
			e.details = {
				{"outcome", "traitor"},
				{"winner", winner->getFactionName()},
				{"loser", loser->getFactionName()},
				{"traitor", betrayed.leaderName},
				{"reward", std::to_string(reward)},
			};
			ctx.logger->logEvent(e);
		}
		if (ctx.reactions) {
			ctx.reactions->dispatchAfterBattleResolution(ctx, winnerIdx, loserIdx, territoryName);
		}
		return;
	}

	const bool lasgunShieldExplosion =
		(attackerWeapon == "Lasgun" && defenderDefense == "Shield") ||
		(defenderWeapon == "Lasgun" && attackerDefense == "Shield");
	if (lasgunShieldExplosion) {
		if (ctx.logger) {
			ctx.logger->logDebug("Lasgun/Shield explosion! All forces, leaders, and spice in " +
				territoryName + " are destroyed. Both players lose battle.");
		}

		territory* terr = view.map.getTerritory(territoryName);
		if (terr) {
			// Off the board first: counting the losses may announce something.
			const std::vector<unitStack> destroyed = std::move(terr->unitsPresent);
			terr->unitsPresent.clear();
			for (const auto& stack : destroyed) {
				if (stack.normal_units > 0) {
					ctx.players[stack.factionOwner]->destroyUnits(stack.normal_units);
				}
				if (stack.elite_units > 0) {
					ctx.players[stack.factionOwner]->destroyEliteUnits(stack.elite_units);
				}
			}
			for (const auto& stack : destroyed) {
				if (!stack.advisor) noteBattleLosses(ctx, stack.factionOwner, stack.normal_units + stack.elite_units);
			}
			view.map.removeAllSpiceFromTerritory(territoryName);
		}

		if (!attackerChoice.usedCheapHero) {
			killLeaderByName(ctx, attacker, attackerChoice.leaderName);
		}
		if (!defenderChoice.usedCheapHero) {
			killLeaderByName(ctx, defender, defenderChoice.leaderName);
		}
		// Only this explosion kills the Kwisatz Haderach (#94).
		for (const auto& [idx, used] : {std::pair<int, bool>{attackerIdx, attackerKH}, {defenderIdx, defenderKH}}) {
			AtreidesAbility* kh = used ? kwisatzHaderachOf(ctx, idx) : nullptr;
			if (!kh) continue;
			kh->khKill();
			ctx.announce(EventType::LEADER_KILLED, "The Kwisatz Haderach dies in the explosion", "Atreides",
				territoryName, {{"leader", AtreidesAbility::kKwisatzHaderachName}});
		}

		if (!attackerWeapon.empty()) ctx.discardCard(attacker, attackerWeapon);
		if (!attackerDefense.empty()) ctx.discardCard(attacker, attackerDefense);
		if (!defenderWeapon.empty()) ctx.discardCard(defender, defenderWeapon);
		if (!defenderDefense.empty()) ctx.discardCard(defender, defenderDefense);
		if (attackerChoice.usedCheapHero) ctx.discardCard(attacker, "Cheap Hero");
		if (defenderChoice.usedCheapHero) ctx.discardCard(defender, "Cheap Hero");

		if (ctx.logger) {
			Event e(EventType::BATTLE_RESOLVED,
				"Lasgun/Shield explosion in " + territoryName + ": both battle plans destroyed",
				ctx.turnNumber, "BATTLE");
			e.territory = territoryName;
			e.details = {{"outcome", "lasgun_shield"}};
			ctx.logger->logEvent(e);
		}
		return;
	}

	// Weapon effects happen before battle values are resolved.
	const bool attackerLeaderKilled = weaponKillsLeader(defenderWeapon, attackerDefense);
	const bool defenderLeaderKilled = weaponKillsLeader(attackerWeapon, defenderDefense);

	if (attackerLeaderKilled) {
		attackerLeaderPower = 0;
		if (!attackerChoice.usedCheapHero) {
			killLeaderByName(ctx, attacker, attackerChoice.leaderName);
		}
		if (ctx.logger) {
			ctx.logger->logDebug("Weapon effect: " + attacker->getFactionName() + " leader " +
				attackerChoice.leaderName + " is killed before battle resolution.");
		}
	} else if (!defenderWeapon.empty() && !attackerDefense.empty() && ctx.logger) {
		ctx.logger->logDebug("Defense saved " + attacker->getFactionName() + " leader from " + defenderWeapon + ".");
	}

	if (defenderLeaderKilled) {
		defenderLeaderPower = 0;
		if (!defenderChoice.usedCheapHero) {
			killLeaderByName(ctx, defender, defenderChoice.leaderName);
		}
		if (ctx.logger) {
			ctx.logger->logDebug("Weapon effect: " + defender->getFactionName() + " leader " +
				defenderChoice.leaderName + " is killed before battle resolution.");
		}
	} else if (!attackerWeapon.empty() && !defenderDefense.empty() && ctx.logger) {
		ctx.logger->logDebug("Defense saved " + defender->getFactionName() + " leader from " + attackerWeapon + ".");
	}

	// The Kwisatz Haderach adds 2, unless its leader was just killed (#94).
	if (attackerKH && !attackerLeaderKilled) attackerLeaderPower += AtreidesAbility::kKwisatzHaderachStrength;
	if (defenderKH && !defenderLeaderKilled) defenderLeaderPower += AtreidesAbility::kKwisatzHaderachStrength;

	// Calculate actual unit strength (elite units count as 2x unless faction matchup modifies it)
	int attackerUnits = view.map.getCombatUnitsInTerritory(territoryName, attackerIdx);
	int defenderUnits = view.map.getCombatUnitsInTerritory(territoryName, defenderIdx);
	auto attackerBreakdown = view.map.getCombatUnitBreakdown(territoryName, attackerIdx);
	auto defenderBreakdown = view.map.getCombatUnitBreakdown(territoryName, defenderIdx);
	int normalUnits = attackerBreakdown.first;
	int eliteUnits = attackerBreakdown.second;
	int defNormalUnits = defenderBreakdown.first;
	int defEliteUnits = defenderBreakdown.second;
	// Strengths in half points (advanced combat has halves, #123).
	int unitStrength = dialedHalves(ctx, attackerIdx, wheelValue, normalUnits, eliteUnits, attackerEliteStrength);
	int defUnitStrength = dialedHalves(ctx, defenderIdx, defWheelValue, defNormalUnits, defEliteUnits, defenderEliteStrength);

	// Leader contributes 0 power if killed by weapon this battle.
	int attackerValue = unitStrength + 2 * attackerLeaderPower;
	int defenderValue = defUnitStrength + 2 * defenderLeaderPower;
	if (ctx.logger) {
		ctx.logger->logDebug(attacker->getFactionName() + " battle value: " + halfText(unitStrength)
			+ " (units: " + std::to_string(wheelValue) + " committed from " + std::to_string(normalUnits)
			+ "N+" + std::to_string(eliteUnits) + "E) + " + std::to_string(attackerLeaderPower)
			+ " (leader) = " + halfText(attackerValue));
		ctx.logger->logDebug(defender->getFactionName() + " battle value: " + halfText(defUnitStrength)
			+ " (units: " + std::to_string(defWheelValue) + " committed from " + std::to_string(defNormalUnits)
			+ "N+" + std::to_string(defEliteUnits) + "E) + " + std::to_string(defenderLeaderPower)
			+ " (leader) = " + halfText(defenderValue));
	}

	auto resolveBattleCardAftermath = [&](int winnerIdx, int loserIdx) {
		Player* winner = view.players[winnerIdx];
		Player* loser = view.players[loserIdx];

		if (!attackerWeapon.empty() && attackerIdx == loserIdx) ctx.discardCard(loser, attackerWeapon);
		if (!attackerDefense.empty() && attackerIdx == loserIdx) ctx.discardCard(loser, attackerDefense);
		if (!defenderWeapon.empty() && defenderIdx == loserIdx) ctx.discardCard(loser, defenderWeapon);
		if (!defenderDefense.empty() && defenderIdx == loserIdx) ctx.discardCard(loser, defenderDefense);

		if (ctx.logger) {
			ctx.logger->logDebug(loser->getFactionName() + " discards battle cards used this combat.");
		}

		auto maybeKeep = [&](const std::string& cardName) {
			if (cardName.empty()) return;

			if (isWorthlessCard(cardName)) {
				ctx.discardCard(winner, cardName);
				if (ctx.logger) {
					ctx.logger->logDebug(winner->getFactionName() + " discards worthless card \"" + cardName + "\".");
				}
				return;
			}

			bool keep = true;
			if (IInteractionAdapter* adapter = ctx.adapterFor(winner->getFactionIndex())) {
				DecisionRequest req;
				req.kind = "yn";
				req.actor_index = winner->getFactionIndex();
				req.topic = "battle.keep_card";
				req.prompt = winner->getFactionName() + ", keep card \"" + cardName + "\"?";
				auto resp = adapter->requestDecision(req);
				keep = resp && resp->valid && resp->payload_json == "y";
			}

			if (!keep) {
				ctx.discardCard(winner, cardName);
			}
			ctx.announce(EventType::BATTLE_RESOLVED,
				winner->getFactionName() + (keep ? " keeps " : " discards ") + cardName,
				winner->getFactionName(), territoryName);
		};

		if (winnerIdx == attackerIdx) {
			maybeKeep(attackerWeapon);
			maybeKeep(attackerDefense);
		} else {
			maybeKeep(defenderWeapon);
			maybeKeep(defenderDefense);
		}

		if (attackerChoice.usedCheapHero) {
			ctx.discardCard(attacker, "Cheap Hero");
			if (ctx.logger) {
				ctx.logger->logDebug(attacker->getFactionName() + " discards \"Cheap Hero\" after battle.");
			}
		}
		if (defenderChoice.usedCheapHero) {
			ctx.discardCard(defender, "Cheap Hero");
			if (ctx.logger) {
				ctx.logger->logDebug(defender->getFactionName() + " discards \"Cheap Hero\" after battle.");
			}
		}
	};

	auto awardWinnerSpiceForDeadLeaders = [&](Player* winner) {
		int spiceAward = 0;
		if (attackerLeaderKilled) spiceAward += attackerChoice.leaderPower;
		if (defenderLeaderKilled) spiceAward += defenderChoice.leaderPower;
		if (spiceAward <= 0) return;

		winner->addSpice(spiceAward);
		ctx.announce(EventType::SPICE_COLLECTED,
			winner->getFactionName() + " collects " + std::to_string(spiceAward) + " spice for the dead leaders",
			winner->getFactionName(), territoryName);
	};

	int winnerIdx = attackerIdx;
	int loserIdx = defenderIdx;
	bool winnerIsAttacker = true;
	bool isTie = false;

	// Determine winner (attacker wins ties)
	if (attackerValue > defenderValue) {
		if (ctx.logger) {
			ctx.logger->logDebug("Result: " + attacker->getFactionName() + " wins!");
		}
	} else if (attackerValue < defenderValue) {
		winnerIdx = defenderIdx;
		loserIdx = attackerIdx;
		winnerIsAttacker = false;
		if (ctx.logger) {
			ctx.logger->logDebug("Result: " + defender->getFactionName() + " wins!");
		}
	} else {
		isTie = true;
		if (ctx.logger) {
			ctx.logger->logDebug("Result: Tie! " + attacker->getFactionName() + " wins (attacker advantage).");
		}
	}

	BattleOutcomeInputs outcomeInput;
	outcomeInput.attackerIdx = attackerIdx;
	outcomeInput.defenderIdx = defenderIdx;
	outcomeInput.territoryName = territoryName;
	outcomeInput.winnerIdx = winnerIdx;
	outcomeInput.loserIdx = loserIdx;
	outcomeInput.winnerIsAttacker = winnerIsAttacker;
	outcomeInput.isTie = isTie;
	outcomeInput.attackerUnits = attackerUnits;
	outcomeInput.defenderUnits = defenderUnits;
	outcomeInput.normalUnits = normalUnits;
	outcomeInput.eliteUnits = eliteUnits;
	outcomeInput.defNormalUnits = defNormalUnits;
	outcomeInput.defEliteUnits = defEliteUnits;
	outcomeInput.unitStrength = unitStrength / 2;
	outcomeInput.defUnitStrength = defUnitStrength / 2;
	outcomeInput.attackerCommitted = wheelValue;
	outcomeInput.defenderCommitted = defWheelValue;
	outcomeInput.attackerEliteStrength = attackerEliteStrength;
	outcomeInput.defenderEliteStrength = defenderEliteStrength;
	outcomeInput.attackerValue = attackerValue;
	outcomeInput.defenderValue = defenderValue;
	outcomeInput.attackerLeaderKilled = attackerLeaderKilled;
	outcomeInput.defenderLeaderKilled = defenderLeaderKilled;
	applyBattleOutcome(ctx, outcomeInput);

	Player* winner = view.players[winnerIdx];
	if (ctx.reactions) {
		ctx.reactions->dispatchAfterBattleResolution(ctx, winnerIdx, loserIdx, territoryName);
	}
	awardWinnerSpiceForDeadLeaders(winner);
	resolveBattleCardAftermath(winnerIdx, loserIdx);
}

void BattlePhase::applyBattleOutcome(PhaseContext& ctx, const BattleOutcomeInputs& input) {
	auto view = ctx.getBattleView();
	auto [aN, aE] = view.map.getCombatUnitBreakdown(input.territoryName, input.attackerIdx);
	auto [defN, defE] = view.map.getCombatUnitBreakdown(input.territoryName, input.defenderIdx);

	// Advanced combat (#123): the winner loses the forces they committed,
	// elites first (the dial is made of them).
	if (ctx.featureSettings.advancedCombat) {
		const bool attackerWon = input.winnerIsAttacker;
		const int winnerIdx = attackerWon ? input.attackerIdx : input.defenderIdx;
		const int loserIdx = attackerWon ? input.defenderIdx : input.attackerIdx;
		const int committed = attackerWon ? input.attackerCommitted : input.defenderCommitted;
		auto [wN, wE] = view.map.getCombatUnitBreakdown(input.territoryName, winnerIdx);
		auto [lN, lE] = view.map.getCombatUnitBreakdown(input.territoryName, loserIdx);
		const int eliteLost = std::min(committed, wE);
		killForces(ctx, view.map, input.territoryName, winnerIdx, std::min(committed - eliteLost, wN), eliteLost);
		killForces(ctx, view.map, input.territoryName, loserIdx, lN, lE);
	} else if (input.winnerIsAttacker) {
		int totalAttackerStrength = calculateUnitStrength(input.attackerUnits, input.normalUnits,
			input.eliteUnits, input.attackerEliteStrength);
		int attackerRemainingStrength = std::max(0, totalAttackerStrength - input.unitStrength);
		auto [aNKilled, aEKilled] = askCasualtyDistribution(ctx, input.attackerIdx,
			attackerRemainingStrength, aN, aE, input.attackerEliteStrength);

		killForces(ctx, view.map, input.territoryName, input.attackerIdx, aNKilled, aEKilled);
		killForces(ctx, view.map, input.territoryName, input.defenderIdx, defN, defE);
	} else {
		int totalDefenderStrength = calculateUnitStrength(input.defenderUnits, input.defNormalUnits,
			input.defEliteUnits, input.defenderEliteStrength);
		int defenderRemainingStrength = std::max(0, totalDefenderStrength - input.defUnitStrength);
		auto [defNKilled, defEKilled] = askCasualtyDistribution(ctx, input.defenderIdx,
			defenderRemainingStrength, defN, defE, input.defenderEliteStrength);

		killForces(ctx, view.map, input.territoryName, input.attackerIdx, aN, aE);
		killForces(ctx, view.map, input.territoryName, input.defenderIdx, defNKilled, defEKilled);
	}

	if (ctx.logger) {
		Player* winner = view.players[input.winnerIdx];
		Player* loser = view.players[input.loserIdx];
		Player* attacker = view.players[input.attackerIdx];
		// The winner's strength first, as the sentence names them first.
		const bool attackerFirst = input.winnerIsAttacker;
		const std::string score = " (" + halfText(attackerFirst ? input.attackerValue : input.defenderValue) + " to " +
			halfText(attackerFirst ? input.defenderValue : input.attackerValue) + ")";
		std::string msg = input.isTie
			? ("Tie in " + input.territoryName + score + ": " + attacker->getFactionName() + " wins as the attacker")
			: (winner->getFactionName() + " defeats " + loser->getFactionName() + " in " + input.territoryName + score);
		Event e(EventType::BATTLE_RESOLVED, msg, ctx.turnNumber, "BATTLE");
		e.playerFaction = winner->getFactionName();
		e.territory = input.territoryName;
		e.details = {
			{"outcome", input.isTie ? "tie" : "normal"},
			{"winner", winner->getFactionName()},
			{"loser", loser->getFactionName()},
			{"attacker_value", halfText(input.attackerValue)},
			{"defender_value", halfText(input.defenderValue)},
			{"attacker_leader_killed", input.attackerLeaderKilled ? "1" : "0"},
			{"defender_leader_killed", input.defenderLeaderKilled ? "1" : "0"},
		};
		ctx.logger->logEvent(e);
	}
}

// Helper: Calculate actual unit strength based on commitment and unit type mix
// Elite units count as 2x strength, normal units as 1x
// When committing X units from (N normal, E elite), commit elite first then normal
int BattlePhase::calculateUnitStrength(int commitUnits, int normalAvailable, int eliteAvailable, int eliteStrength) {
	// Commit elite units first (they're worth more)
	int eliteCommitted = std::min(commitUnits, eliteAvailable);
	int normalCommitted = std::min(commitUnits - eliteCommitted, normalAvailable);
	
	// Strength = normal*1 + elite*eliteStrength
	return normalCommitted + (eliteCommitted * eliteStrength);
}

// Helper: Convert desired strength to unit count
// Elite units count as 2x, normal as 1x. Commits elite first (greedy).
int BattlePhase::convertStrengthToUnitCount(int desiredStrength, int normalAvailable, int eliteAvailable, int eliteStrength) {
	if (eliteStrength <= 1) {
		return std::min(desiredStrength, normalAvailable + eliteAvailable);
	}

	// Commit elite units first to reach strength
	int eliteToCommit = std::min(desiredStrength / eliteStrength, eliteAvailable);
	int strengthFromElite = eliteToCommit * eliteStrength;
	int remainingStrength = desiredStrength - strengthFromElite;
	
	// Fill remaining with normal units
	int normalToCommit = std::min(remainingStrength, normalAvailable);
	
	// Total units committed
	return eliteToCommit + normalToCommit;
}

int BattlePhase::strengthHalves(const PhaseContext& ctx, int playerIdx, int units, int normalAvailable,
	int eliteAvailable, int eliteStrength) {
	const int eliteC = std::max(0, std::min(units, eliteAvailable));
	const int normalC = std::max(0, std::min(units - eliteC, normalAvailable));
	auto it = planSpice.find(playerIdx);
	const int spice = it == planSpice.end() ? 0 : it->second;
	const int supported = needsNoSpice(ctx, playerIdx) ? eliteC + normalC : std::min(spice, eliteC + normalC);
	const int supportedElite = std::min(supported, eliteC);
	const int supportedNormal = std::min(supported - supportedElite, normalC);
	return supportedElite * 2 * eliteStrength + (eliteC - supportedElite) * eliteStrength +
		supportedNormal * 2 + (normalC - supportedNormal);
}

int BattlePhase::unitsForHalves(const PhaseContext& ctx, int playerIdx, int halves, int normalAvailable,
	int eliteAvailable, int eliteStrength) {
	const int total = normalAvailable + eliteAvailable;
	for (int u = 0; u <= total; ++u) {
		if (strengthHalves(ctx, playerIdx, u, normalAvailable, eliteAvailable, eliteStrength) >= halves) return u;
	}
	return total;
}

AiStrategy::Plan BattlePhase::aiPlan(PhaseContext& ctx, int playerIndex, const std::string& territoryName) {
	const AiDuel& duel = aiDuel[playerIndex];
	return AiStrategy::bestPlan(ctx, playerIndex, duel.foe, duel.attacks, territoryName, duel.leader,
		duel.hasWeapon, duel.hasDefense);
}

int BattlePhase::advancedWheelChoice(PhaseContext& ctx, int playerIndex, int maxUnits,
	const std::string& territoryName, int eliteStrength) {
	auto view = ctx.getBattleView();
	Player* player = view.players[playerIndex];
	auto [n, e] = view.map.getCombatUnitBreakdown(territoryName, playerIndex);
	const int forces = std::max(0, std::min(maxUnits, n + e));

	// Spice first: it decides what each force is worth. An AI seat plans the
	// spice and the forces together.
	const AiStrategy::Plan plan = ctx.isHuman(playerIndex) ? AiStrategy::Plan{} : aiPlan(ctx, playerIndex, territoryName);
	int spice = 0;
	if (!needsNoSpice(ctx, playerIndex)) {
		const int maxSpice = std::min(player->getSpice(), forces);
		if (maxSpice > 0) {
			int ai = plan.spice;
			std::map<std::string, std::string> facts = {{"territory", territoryName}, {"forces", std::to_string(forces)},
				{"spice", std::to_string(player->getSpice())}};
			attachSheet(facts, planSheet);
			spice = ctx.askNumber(playerIndex, "battle.spice",
				player->getFactionName() + ", how much spice do you spend to support your forces? " +
					"Each spice makes one force count fully; the others count half. It is paid win or lose.",
				0, maxSpice, ai, facts);
		}
	}
	planSpice[playerIndex] = spice;

	// Then the strength, in half points. Halves exist only when some forces
	// go unsupported; otherwise the dial is in whole points.
	const int maxHalves = strengthHalves(ctx, playerIndex, forces, n, e, eliteStrength);
	const bool halfSteps = !needsNoSpice(ctx, playerIndex) && spice < forces;
	int halves = 0;
	if (ctx.adapterFor(playerIndex)) {
		const int step = halfSteps ? 1 : 2;
		std::map<std::string, std::string> facts = {{"half_steps", halfSteps ? "1" : "0"}, {"spice", std::to_string(spice)}};
		attachSheet(facts, planSheet);
		halves = step * ctx.askNumber(playerIndex, "battle.dial",
			player->getFactionName() + ", dial your strength (0-" + halfText(maxHalves) + ")" +
				(halfSteps ? ", in steps of 1/2:" : ":"),
			0, maxHalves / step, 0, facts);
	} else {
		// Exactly what the planned forces are worth.
		halves = strengthHalves(ctx, playerIndex, std::min(plan.units, forces), n, e, eliteStrength);
	}
	planHalves[playerIndex] = halves;
	return unitsForHalves(ctx, playerIndex, halves, n, e, eliteStrength);
}

int BattlePhase::dialedHalves(const PhaseContext& ctx, int playerIdx, int units, int normalAvailable,
	int eliteAvailable, int eliteStrength) {
	const int worth = strengthHalves(ctx, playerIdx, units, normalAvailable, eliteAvailable, eliteStrength);
	auto it = planHalves.find(playerIdx);
	return it != planHalves.end() ? std::min(it->second, worth) : worth;
}

int BattlePhase::getBattleWheelChoice(PhaseContext& ctx, int playerIndex, int maxUnits,
									  const std::string& territoryName, int eliteStrength) {
	if (ctx.featureSettings.advancedCombat) {
		return advancedWheelChoice(ctx, playerIndex, maxUnits, territoryName, eliteStrength);
	}
	auto view = ctx.getBattleView();
	Player* player = view.players[playerIndex];
	
	// Calculate max strength available
	int maxStrength = 0;
	int normalAvailable = 0, eliteAvailable = 0;
	if (!territoryName.empty()) {
		auto [n, e] = view.map.getCombatUnitBreakdown(territoryName, playerIndex);
		normalAvailable = n;
		eliteAvailable = e;
		maxStrength = calculateUnitStrength(maxUnits, n, e, eliteStrength);
	}
	
	if (ctx.adapterFor(playerIndex)) {
		DecisionRequest req;
		req.kind = "int";
		req.actor_index = playerIndex;
		req.topic = "battle.dial";
		req.prompt = player->getFactionName() + ", enter battle strength (0-" + std::to_string(maxStrength) + "): ";
		req.int_min = 0;
		req.int_max = maxStrength;
		attachSheet(req.context, planSheet);
		auto resp = ctx.adapter->requestDecision(req);
		int choice = 0;
		if (resp && resp->valid) {
			try { choice = std::stoi(resp->payload_json); } catch (...) {}
		}
		choice = std::max(0, std::min(choice, maxStrength));
		planHalves[playerIndex] = 2 * choice;   // what was dialled counts, not what the elites could add
		return convertStrengthToUnitCount(choice, normalAvailable, eliteAvailable, eliteStrength);
	} else {
		// The AI dials what its battle model likes best (ai_strategy.cpp).
		const int units = aiPlan(ctx, playerIndex, territoryName).units;
		if (ctx.logger) {
			ctx.logger->logDebug(player->getFactionName() + " commits " + std::to_string(units) + " forces");
		}
		return std::min(units, maxUnits);
	}
}

// Ask how many elite units survive based on remaining strength.
// Returns casualties as (normalKilled, eliteKilled).
std::pair<int, int> BattlePhase::askCasualtyDistribution(PhaseContext& ctx, int playerIndex, int remainingStrength,
	                                                     int normalAvailable, int eliteAvailable, int eliteStrength) {
	auto view = ctx.getBattleView();
	Player* player = view.players[playerIndex];
	
	int totalStrength = normalAvailable + (eliteAvailable * eliteStrength);

	// No survivors -> everyone dies.
	if (remainingStrength <= 0) {
		return {normalAvailable, eliteAvailable};
	}

	// All survive.
	if (remainingStrength >= totalStrength) {
		return {0, 0};
	}

	// Feasible elite survivors satisfy:
	// eliteSurvive*eliteStrength + normalSurvive = remainingStrength
	// with 0<=eliteSurvive<=eliteAvailable and 0<=normalSurvive<=normalAvailable.
	int minEliteSurvive = std::max(0, (remainingStrength - normalAvailable + eliteStrength - 1) / eliteStrength);
	int maxEliteSurvive = std::min(eliteAvailable, remainingStrength / eliteStrength);

	// Clamp to a safe feasible value if arithmetic corner-case happens.
	if (minEliteSurvive > maxEliteSurvive) {
		int eliteSurvive = std::max(0, std::min(eliteAvailable, remainingStrength / eliteStrength));
		int normalSurvive = std::max(0, std::min(normalAvailable, remainingStrength - (eliteSurvive * eliteStrength)));
		return {normalAvailable - normalSurvive, eliteAvailable - eliteSurvive};
	}

	// Deterministic case, no need to ask.
	if (minEliteSurvive == maxEliteSurvive) {
		int eliteSurvive = minEliteSurvive;
		int normalSurvive = remainingStrength - (eliteSurvive * eliteStrength);
		return {normalAvailable - normalSurvive, eliteAvailable - eliteSurvive};
	}
	
	if (ctx.adapterFor(playerIndex)) {
		DecisionRequest req;
		req.kind = "int";
		req.actor_index = playerIndex;
		req.topic = "battle.casualties";
		req.prompt = player->getFactionName() + " keeps " + std::to_string(remainingStrength)
			+ " strength. How many elite units survive? ("
			+ std::to_string(minEliteSurvive) + "-" + std::to_string(maxEliteSurvive) + "): ";
		req.int_min = minEliteSurvive;
		req.int_max = maxEliteSurvive;
		auto resp = ctx.adapter->requestDecision(req);
		int eliteSurvive = maxEliteSurvive;
		if (resp && resp->valid) {
			try { eliteSurvive = std::stoi(resp->payload_json); } catch (...) {}
			eliteSurvive = std::max(minEliteSurvive, std::min(maxEliteSurvive, eliteSurvive));
		}
		int normalSurvive = remainingStrength - (eliteSurvive * eliteStrength);
		return {normalAvailable - normalSurvive, eliteAvailable - eliteSurvive};
	} else {
		// AI: keep as many elite as possible among feasible survivor choices.
		int eliteSurvive = maxEliteSurvive;
		int normalSurvive = remainingStrength - (eliteSurvive * eliteStrength);
		return {normalAvailable - normalSurvive, eliteAvailable - eliteSurvive};
	}
}

