#pragma once

#include <string>
#include <vector>

struct PhaseContext;

// Allies paying for each other (#107, rulebook p. 12): in the Bidding phase
// allies may pay some or all of each other's Treachery Cards, and in the
// Movement phase each other's shipments. At the start of those phases each
// allied player says how much of their spice their ally may use; a purchase
// is paid from the buyer's own spice first, the rest from that offer.
//
// The Emperor is paid for cards and the Guild for shipments, so what they pay
// for their ally comes straight back: they share all their spice or none, it
// is spent before the ally's own, and it can be used again and again.
class AllySupport {
public:
	// Asks every allied player with spice how much their ally may use for
	// `purpose` ("bids", "shipments"). The AI offers half its spice.
	void ask(PhaseContext& ctx, const std::string& purpose);
	// House rule (#124): the Emperor may back the bids of one player who isn't
	// their ally. The AI backs a broke player when it is rich: the price of a
	// card comes back to it anyway.
	void askBacking(PhaseContext& ctx);
	void clear() { offered_.clear(); backed_ = -1; backing_ = 0; }

	// Spice player i can spend: their own plus what their ally offered.
	int buyingPower(const PhaseContext& ctx, int playerIndex) const;
	// What player i's ally still offers them.
	int fromAlly(const PhaseContext& ctx, int playerIndex) const;
	// What the Emperor still backs player i's bids with.
	int fromBacker(const PhaseContext& ctx, int playerIndex) const;
	// Pays `amount` for player i (own spice first, then the ally's offer, or the
	// other way round when the ally is the one being paid, then the Emperor's backing) and announces the others' part, "<ally> pays N spice toward <what>".
	void pay(PhaseContext& ctx, int playerIndex, int amount, const std::string& what);

private:
	std::vector<int> offered_;   // offered_[i] = spice i offers its ally
	int payee_ = -1;             // who is paid this phase: the Emperor or the Guild
	int backed_ = -1;            // who the Emperor backs, and with how much
	int backing_ = 0;
};

// The Emperor may give spice to their ally (Emperor ALLIANCE text). Asked once
// a turn, at the start of the Bidding phase.
void offerEmperorGift(PhaseContext& ctx);
