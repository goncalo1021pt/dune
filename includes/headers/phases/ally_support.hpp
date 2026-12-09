#pragma once

#include <string>
#include <vector>

struct PhaseContext;

// Allies paying for each other (#107, rulebook p. 12): in the Bidding phase
// allies may pay some or all of each other's Treachery Cards, and in the
// Movement phase each other's shipments. At the start of those phases each
// allied player says how much of their spice their ally may use; a purchase
// is paid from the buyer's own spice first, the rest from that offer.
class AllySupport {
public:
	// Asks every allied player with spice how much their ally may use for
	// `purpose` ("bids", "shipments"). The AI offers half its spice.
	void ask(PhaseContext& ctx, const std::string& purpose);
	void clear() { offered_.clear(); }

	// Spice player i can spend: their own plus what their ally offered.
	int buyingPower(const PhaseContext& ctx, int playerIndex) const;
	// What player i's ally still offers them.
	int fromAlly(const PhaseContext& ctx, int playerIndex) const;
	// Pays `amount` for player i (own spice first, then the ally's offer)
	// and announces the ally's part, "<ally> pays N spice toward <what>".
	void pay(PhaseContext& ctx, int playerIndex, int amount, const std::string& what);

private:
	std::vector<int> offered_;   // offered_[i] = spice i offers its ally
};

// The Emperor may give spice to their ally (Emperor ALLIANCE text). Asked once
// a turn, at the start of the Bidding phase.
void offerEmperorGift(PhaseContext& ctx);
