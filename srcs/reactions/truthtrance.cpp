#include "reactions/truthtrance.hpp"
#include "cards/treachery_deck.hpp"
#include "events/event.hpp"
#include "factions/bene_gesserit_ability.hpp"
#include "factions/harkonnen_ability.hpp"
#include "interaction/question_chain.hpp"
#include "map.hpp"
#include "phases/phase_context.hpp"
#include "player.hpp"

#include <algorithm>

namespace Truthtrance {

namespace {

using QuestionChain::ask;
using QuestionChain::question;

const char* const kCard = "Truthtrance";
const char* const kKeep = "Not now";
const char* const kHoldsCard = "Do you hold a certain Treachery Card?";
const char* const kTraitor = "Is a certain leader your traitor?";
const char* const kSpice = "Do you have at least a certain amount of spice?";
const char* const kPredictedFaction = "Did you predict a certain faction to win?";
const char* const kPredictedTurn = "Did you predict a win on a certain turn?";
constexpr int kMaxSpiceAsked = 50;

bool contains(const std::vector<std::string>& v, const std::string& s) {
	return std::find(v.begin(), v.end(), s) != v.end();
}

// Every leader in the game, by faction: alive, dead or captured.
std::vector<std::string> allLeaders(const PhaseContext& ctx) {
	std::vector<std::string> out;
	for (int i = 0; i < ctx.playerCount; ++i) {
		for (const Leader& l : ctx.players[i]->getAliveLeaders()) out.push_back(l.name);
		for (const Leader& l : ctx.players[i]->getDeadLeaders()) out.push_back(l.name);
		if (auto* hark = dynamic_cast<const HarkonnenAbility*>(ctx.players[i]->getFactionAbility())) {
			for (const Leader& l : hark->getCapturedLeaders()) out.push_back(l.name);
		}
	}
	return out;
}

struct Asked {
	std::string text;   // "do you hold a Lasgun?"
	bool yes = false;
};

// The last question: which card, leader, amount, faction or turn. False for Back.
bool askDetail(const PhaseContext& ctx, int seat, int target, const std::string& about, Asked& out) {
	const Player* p = ctx.players[target];
	const auto* bene = dynamic_cast<const BeneGesseritAbility*>(p->getFactionAbility());
	const bool number = about == kSpice || about == kPredictedTurn;
	DecisionRequest q = question(seat, number ? "int" : "select", "truthtrance.detail", about, true);
	q.context = {{"player", p->getFactionName()}, {"question", about}};
	if (about == kHoldsCard) q.options = ctx.treacheryDeck.cardNames();
	else if (about == kTraitor) q.options = allLeaders(ctx);
	else if (about == kPredictedFaction) {
		for (int i = 0; i < ctx.playerCount; ++i) {
			if (i != target) q.options.push_back(ctx.players[i]->getFactionName());
		}
	} else {
		q.int_min = 1;
		q.int_max = about == kSpice ? kMaxSpiceAsked : MAX_TURNS;
	}
	const std::string a = ask(ctx, q);
	if (a == kDecisionBack) return false;
	if (about == kHoldsCard) out = {"do you hold " + a + "?", contains(p->getTreacheryCards(), a)};
	else if (about == kTraitor) out = {"is " + a + " your traitor?", contains(p->getTraitorCards(), a)};
	else if (about == kSpice) out = {"do you have at least " + a + " spice?", p->getSpice() >= std::stoi(a)};
	else if (about == kPredictedFaction) {
		out = {"did you predict that " + a + " win?", bene && bene->hasPrediction() && bene->getPredictedFaction() == a};
	} else {
		out = {"did you predict a win on turn " + a + "?",
			bene && bene->hasPrediction() && bene->getPredictedTurn() == std::stoi(a)};
	}
	return true;
}

void offerTo(PhaseContext& ctx, int seat) {
	Player* player = ctx.players[seat];
	if (!ctx.isHuman(seat) || !contains(player->getTreacheryCards(), kCard)) return;
	while (true) {
		DecisionRequest who = question(seat, "select", "truthtrance.player",
			"Play Truthtrance? Choose a player: they must truthfully answer one yes/no question, in front of everyone.", false);
		who.options.push_back(kKeep);
		for (int i = 0; i < ctx.playerCount; ++i) {
			if (i != seat) who.options.push_back(ctx.players[i]->getFactionName());
		}
		const std::string name = ask(ctx, who);
		const int target = ctx.playerOf(name);
		if (target < 0) return;   // not now

		bool chosen = false;
		Asked asked;
		while (!chosen) {
			DecisionRequest what = question(seat, "select", "truthtrance.question", "What do you ask " + name + "?", true);
			what.context = {{"player", name}};
			what.options = {kHoldsCard, kTraitor, kSpice};
			if (name == "Bene Gesserit") {
				what.options.push_back(kPredictedFaction);
				what.options.push_back(kPredictedTurn);
			}
			const std::string about = ask(ctx, what);
			if (about == kDecisionBack) break;
			chosen = askDetail(ctx, seat, target, about, asked);
		}
		if (!chosen) continue;

		ctx.discardCard(player, kCard);
		ctx.announce(EventType::TREACHERY_CARD_PLAYED,
			player->getFactionName() + " plays Truthtrance and asks " + name + ": " + asked.text + " " +
				(asked.yes ? "Yes" : "No"),
			player->getFactionName(), "",
			{{"card", kCard}, {"window", "AnytimeSafe"}, {"player", name}, {"question", asked.text},
				{"answer", asked.yes ? "yes" : "no"}});
		return;
	}
}

} // namespace

void offer(PhaseContext& ctx, const std::vector<int>& seats) {
	for (int seat : ctx.turnOrder) {
		if (seats.empty() || std::find(seats.begin(), seats.end(), seat) != seats.end()) offerTo(ctx, seat);
	}
}

} // namespace Truthtrance
