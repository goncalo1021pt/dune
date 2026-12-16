#pragma once

#include <string>
#include <vector>

struct PhaseContext;

// When an AI seat plays its special cards. Like AiStrategy, it only uses what
// a player in that seat could know.
namespace AiCards {

// Forces (elites count 2) the enemies of `me` lose more than its own side if
// the storm moves `move` sectors from here. With `wallGone`, as if Family
// Atomics had just destroyed the Shield Wall too.
double stormGain(const PhaseContext& ctx, int me, int move, bool wallGone);

// Weather Control: the move to play it for, or -1 to keep it. `drawnMove` is
// the move about to happen, which only the Fremen know (with the Storm Deck).
int weatherMove(const PhaseContext& ctx, int me, int drawnMove, bool canPlayAtomics);

// Tleilaxu Ghola (5 forces) and the Emperor's Karama (3): a leader (index in
// the dead leaders) or forces to revive; neither = keep the card.
struct Revival {
	int leader = -1;
	int forces = 0;
};
Revival revival(const PhaseContext& ctx, int me, int maxForces);

// Fremen Karama: the territory to send the worm to, "" to keep it.
std::string wormTarget(const PhaseContext& ctx, int me, const std::vector<std::string>& deserts);

// Harkonnen Karama: the cards to swap away blind ({} = keep it). They give
// their worthless ones.
std::vector<std::string> cardsToSwap(const PhaseContext& ctx, int me);

// Guild Karama: whether to stop this player's shipment.
bool stopsShipment(const PhaseContext& ctx, int guild, int shipper);

// Whether to block a faction power with a Karama. `attacker` and `defender`
// are the fighters of the latest battle (only battle powers look at them).
bool blocks(const PhaseContext& ctx, int me, int owner, const std::string& power, int attacker, int defender);

// What a Karama is worth keeping for, in spice: the least it must save when
// it buys a card or ships at the Guild's price. A worthless card that counts
// as one (Bene Gesserit) is worth little.
int karamaWorth(const PhaseContext& ctx, int me);

} // namespace AiCards
