// Turn order (rulebook): "the faction whose Player Marker the storm next
// approaches will be the First Player", then counterclockwise. The First
// Player opens the bidding, and each further card is opened by the next one.

#include "doctest/doctest.h"
#include "events/event.hpp"
#include "events/game_event_bus.hpp"
#include "game.hpp"
#include "settings.hpp"

#include <algorithm>
#include <map>
#include <sstream>
#include <string>
#include <vector>

namespace {

std::vector<std::string> split(const std::string& s) {
	std::vector<std::string> out;
	std::istringstream in(s);
	for (std::string part; std::getline(in, part, ',');) out.push_back(part);
	return out;
}

} // namespace

TEST_SUITE("TurnOrder") {

TEST_CASE("the marker the storm next approaches is first; one under the storm is last") {
	int under = 0, orders = 0;
	for (int players : {2, 4, 6}) {
		for (unsigned int seed = 1; seed <= 25; ++seed) {
			CAPTURE(players);
			CAPTURE(seed);
			Game g(players, seed, false, defaultFeatureSettings());
			g.getEventBus().subscribe([&](const GameEvent& ge) {
				if (ge.event.type != EventType::FACTION_TURN_ORDER_CALCULATED) return;
				const auto& order = g.getTurnOrder();
				CHECK(order.size() == static_cast<size_t>(players));
				const auto names = split(ge.event.details.at("order"));
				int last = 0;
				for (size_t k = 0; k < order.size(); ++k) {
					CHECK(names[k] == g.getPlayer(order[k])->getFactionName());
					// How far the storm has to go to reach it: 1 to 18 sectors.
					const int away = (g.getTokenSector(order[k]) - g.getStormSector() + 17) % 18 + 1;
					CHECK(away > last);
					last = away;
					if (away == 18) { ++under; CHECK(k + 1 == order.size()); }
				}
				++orders;
			});
			g.runGame();
		}
	}
	CHECK(orders > 100);
	CHECK(under > 0);
}

TEST_CASE("the First Player opens the bidding, then the next one for each card") {
	int auctions = 0;
	for (unsigned int seed = 1; seed <= 25; ++seed) {
		CAPTURE(seed);
		Game g(6, seed, false, defaultFeatureSettings());
		std::vector<std::string> order, can;
		std::string opener;
		bool opening = false;
		g.getEventBus().subscribe([&](const GameEvent& ge) {
			const Event& e = ge.event;
			if (e.type == EventType::FACTION_TURN_ORDER_CALCULATED) {
				order = split(e.details.at("order"));
				opener.clear();
			} else if (e.type == EventType::BIDDING_STARTED) {
				can = split(e.details.at("bidders"));
				opening = true;
			} else if (opening && (e.type == EventType::BID_PLACED || e.type == EventType::PLAYER_PASSED)) {
				opening = false;
				// The first who can bid: from the First Player, or after the last opener.
				size_t at = opener.empty() ? 0 : static_cast<size_t>(std::find(order.begin(), order.end(), opener) - order.begin()) + 1;
				while (std::find(can.begin(), can.end(), order[at % order.size()]) == can.end()) ++at;
				CHECK(e.playerFaction == order[at % order.size()]);
				opener = e.playerFaction;
				++auctions;
			}
		});
		g.runGame();
	}
	CHECK(auctions > 50);
}

}
