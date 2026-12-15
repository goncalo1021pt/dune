#include "rules.hpp"

#include <nlohmann/json.hpp>

#include <stdexcept>
#include <vector>

using json = nlohmann::json;

namespace {

struct BoolRule {
	const char* key;
	const char* group;
	const char* name;
	const char* description;
	bool GameFeatureSettings::*flag;
	bool implemented;
};

// Display order. Descriptions follow the 2019 rulebook, in our own words.
const std::vector<BoolRule>& boolRules() {
	static const std::vector<BoolRule> rules = {
		{"advanced_combat", "advanced", "Advanced combat",
			"Battle plans include spice: each force counts fully if 1 spice supports it, half otherwise (Fremen forces always count fully). The spice is paid win or lose, except by a winner whose traitor decided the battle.",
			&GameFeatureSettings::advancedCombat, true},
		{"increased_spice_flow", "advanced", "Increased spice flow",
			"At Collection, whoever occupies Arrakeen or Carthag gets 2 spice, and Tuek's Sietch 1.",
			&GameFeatureSettings::increasedSpiceFlow, true},
		{"double_spice_blow", "advanced", "Double spice blow",
			"Two spice cards are revealed every Spice Blow, on discard piles A and B.",
			&GameFeatureSettings::advancedDoubleSpiceBlow, true},
		{"advanced_karama", "advanced", "Advanced Karama",
			"A Karama card can unleash its faction's special power (Emperor revival, Fremen worm, Harkonnen hand swap, Guild stopping a shipment).",
			&GameFeatureSettings::advancedKarama, true},
		{"atreides_kwisatz_haderach", "factions", "Atreides: Kwisatz Haderach",
			"Once the Atreides have lost 7 forces in battles, the Kwisatz Haderach can join one of their leaders in one territory a turn: +2, and that leader can't turn traitor. Only a Lasgun/Shield explosion kills it.",
			&GameFeatureSettings::atreidesKwisatzHaderach, true},
		{"harkonnen_capture", "factions", "Harkonnen: capture leaders",
			"After winning a battle the Harkonnen take a random leader from the loser, and kill it for 2 spice or keep it to fight with once.",
			&GameFeatureSettings::harkonnenCapture, true},
		{"fremen_storm_deck", "factions", "Fremen: Storm Deck",
			"The Storm Deck (1-6) moves the storm instead of two dials, and the Fremen see next turn's card.",
			&GameFeatureSettings::fremenStormDeck, true},
		{"fremen_storm_losses", "factions", "Fremen: half storm losses",
			"The Fremen lose only half their forces caught in the storm, and may ship reserves into it at half loss.",
			&GameFeatureSettings::fremenStormLosses, true},
		{"fremen_extra_worms", "factions", "Fremen: send Shai-Hulud",
			"The Fremen place every sandworm after the first in a Spice Blow wherever they like.",
			&GameFeatureSettings::fremenExtraWorms, true},
		{"fremen_fedaykin", "factions", "Fremen: Fedaykin",
			"3 of the Fremen forces are Fedaykin, worth 2 in battle.",
			&GameFeatureSettings::fremenFedaykin, true},
		{"emperor_sardaukar", "factions", "Emperor: Sardaukar",
			"5 of the Emperor's forces are Sardaukar, worth 2 in battle (1 against the Fremen).",
			&GameFeatureSettings::emperorSardaukar, true},
		{"guild_out_of_turn", "factions", "Guild: ship and move out of turn",
			"The Spacing Guild ship and move whenever they choose in Ship and Move.",
			&GameFeatureSettings::guildOutOfTurn, true},
		{"bene_gesserit_charity", "factions", "Bene Gesserit: charity",
			"The Bene Gesserit always receive 2 spice of CHOAM charity.",
			&GameFeatureSettings::beneGesseritCharity, true},
		{"bene_gesserit_worthless_karama", "factions", "Bene Gesserit: worthless cards as Karama",
			"The Bene Gesserit may play any worthless card as a Karama.",
			&GameFeatureSettings::beneGesseritWorthlessKarama, true},
		{"bene_gesserit_advisors", "factions", "Bene Gesserit: advisors",
			"Bene Gesserit forces can be peaceful advisors that share territories without fighting.",
			&GameFeatureSettings::beneGesseritAdvisors, true},

		// Table rules and house rules (#124): off in both presets.
		{"battles_in_storm", "table", "Battles in the storm",
			"Forces in the storm, or split by it within a territory, still battle (rulebook: they don't).",
			&GameFeatureSettings::battlesInStorm, true},
		{"contested_strongholds_dont_count", "table", "Contested strongholds don't count",
			"A stronghold where an enemy also has forces counts for nobody at the Mentat Pause (rulebook: occupying it is enough).",
			&GameFeatureSettings::contestedStrongholdsDontCount, true},
		{"ornithopters_before_shipping", "table", "Ornithopters need Arrakeen or Carthag held first",
			"You move 3 territories only if you already had forces in Arrakeen or Carthag when Ship and Move began (rulebook: shipping in counts).",
			&GameFeatureSettings::ornithoptersBeforeShipping, true},
		{"no_guild_special_victory", "table", "No Guild special victory",
			"The Spacing Guild don't win when nobody has by the end of the last turn; the game goes on as if they weren't in play.",
			&GameFeatureSettings::noGuildSpecialVictory, true},
		{"fremen_move_into_storm", "table", "Fremen move through the storm",
			"Fremen forces on the board may move into, out of and through the storm; half of those that stop in it on sand die (rulebook: only their reserves may enter it).",
			&GameFeatureSettings::fremenMoveIntoStorm, true},
		{"advisors_with_ally", "table", "Advisors may stay with an ally",
			"Bene Gesserit advisors and their ally's forces may share a territory (rulebook: allies never do, except in the Polar Sink).",
			&GameFeatureSettings::advisorsWithAlly, true},
		{"voice_exact_card", "table", "The Voice names an exact card",
			"The Bene Gesserit Voice must name one card, such as Crysknife (rulebook: a kind of card, such as a projectile weapon).",
			&GameFeatureSettings::voiceExactCard, true},
		{"karama_whole_phase", "table", "Karama stops a power for the whole phase",
			"A Karama played to stop a faction power stops it until the phase ends (rulebook: one use).",
			&GameFeatureSettings::karamaWholePhase, true},
		{"extra_karama", "house", "3 extra Karama cards",
			"Three more Karama cards are shuffled into the Treachery deck.",
			&GameFeatureSettings::extraKarama, true},
		{"harkonnen_traitor_redraw", "house", "Harkonnen traitor redraw",
			"If 2 or more of the Harkonnen's 4 traitor cards are their own leaders, they may put all 4 back and draw again.",
			&GameFeatureSettings::harkonnenTraitorRedraw, true},
		{"leaderless_by_choice", "house", "Fight without a leader",
			"You may choose to fight without a leader even when you have one (and then play no cards).",
			&GameFeatureSettings::leaderlessByChoice, true},
		{"atreides_two_spice_cards", "house", "Atreides see two Spice cards",
			"Before anyone moves, the Atreides look at the top two cards of the Spice deck (rulebook: the top card only).",
			&GameFeatureSettings::atreidesTwoSpiceCards, true},
		{"captured_leaders_are_traitors", "house", "Captured leaders stay loyal",
			"When the Harkonnen fight with a captured leader against the faction it came from, that faction may call it a traitor without holding its traitor card.",
			&GameFeatureSettings::capturedLeadersAreTraitors, true},
		{"card_trading", "house", "Trade Treachery Cards",
			"As Bidding starts, each player may offer others a Treachery Card for spice or for one of their cards (rulebook: cards never change hands).",
			&GameFeatureSettings::cardTrading, true},
		{"spice_gifts", "house", "Spice gifts",
			"As Bidding starts, each player may give spice to any other player, allied or not.",
			&GameFeatureSettings::spiceGifts, true},
		{"emperor_backs_bids", "house", "Emperor backs other players' bids",
			"As Bidding starts, the Emperor may let one player who isn't their ally bid with some of the Emperor's spice this phase. The bidder spends their own spice first.",
			&GameFeatureSettings::emperorBacksBids, true},
	};
	return rules;
}

const char* kAllianceStrongholds = "alliance_strongholds";

// The Advanced game: the rulebook's advanced modules and faction advantages
// (table and house rules stay off).
GameFeatureSettings advancedRules() {
	GameFeatureSettings s;
	for (const BoolRule& r : boolRules()) {
		const std::string group = r.group;
		if (r.implemented && (group == "advanced" || group == "factions")) s.*(r.flag) = true;
	}
	return s;
}

json toObject(const GameFeatureSettings& s) {
	json out = json::object();
	for (const BoolRule& r : boolRules()) out[r.key] = s.*(r.flag);
	out[kAllianceStrongholds] = s.allianceStrongholds;
	return out;
}

bool sameRules(const GameFeatureSettings& a, const GameFeatureSettings& b) {
	return toObject(a) == toObject(b);
}

} // namespace

GameFeatureSettings advancedFeatureSettings() {
	return advancedRules();
}

namespace Rules {

std::string toJson(const GameFeatureSettings& s) {
	return toObject(s).dump();
}

GameFeatureSettings fromJson(const std::string& text, const GameFeatureSettings& base) {
	json in;
	try {
		in = json::parse(text);
	} catch (const json::exception& e) {
		throw std::invalid_argument(std::string("rules: ") + e.what());
	}
	if (!in.is_object()) throw std::invalid_argument("rules: expected an object");
	GameFeatureSettings s = base;
	for (auto it = in.begin(); it != in.end(); ++it) {
		if (it.key() == kAllianceStrongholds) {
			if (!it->is_number_integer() || (it->get<int>() != 3 && it->get<int>() != 4)) {
				throw std::invalid_argument("rules: alliance_strongholds must be 3 or 4");
			}
			s.allianceStrongholds = it->get<int>();
			continue;
		}
		bool found = false;
		for (const BoolRule& r : boolRules()) {
			if (it.key() != r.key) continue;
			if (!it->is_boolean()) throw std::invalid_argument(std::string("rules: ") + r.key + " must be true or false");
			// A rule that isn't implemented yet stays off.
			s.*(r.flag) = r.implemented && it->get<bool>();
			found = true;
			break;
		}
		if (!found) throw std::invalid_argument("rules: unknown rule " + it.key());
	}
	return s;
}

std::string presetName(const GameFeatureSettings& s) {
	if (sameRules(s, GameFeatureSettings())) return "basic";
	if (sameRules(s, advancedRules())) return "advanced";
	return "custom";
}

std::string catalogJson() {
	json rules = json::array();
	for (const BoolRule& r : boolRules()) {
		rules.push_back({{"key", r.key}, {"group", r.group}, {"name", r.name},
			{"description", r.description}, {"implemented", r.implemented}, {"type", "bool"}});
	}
	rules.push_back({{"key", kAllianceStrongholds}, {"group", "alliances"},
		{"name", "Strongholds for an alliance to win"},
		{"description", "An alliance wins holding 4 strongholds between them (rulebook), or 3 for a shorter game."},
		{"implemented", true}, {"type", "choice"}, {"options", json::array({4, 3})}});
	return json{{"rules", rules},
		{"presets", {{"basic", toObject(GameFeatureSettings())}, {"advanced", toObject(advancedRules())}}}}.dump();
}

}
