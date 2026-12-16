#pragma once

#include <string>
#include <vector>

struct PhaseContext;

// Truthtrance: ask another player one yes/no question, answered truthfully in
// front of everyone. The question comes from a fixed list the engine can
// answer itself, so it works the same on humans and AIs. Human seats are
// offered it as Bidding and Ship and Move start, and before the battle plans
// of their own or their ally's battles. AI seats never play it.
namespace Truthtrance {

// Offers it to each human holding the card, in turn order; with `seats`, only
// to those.
void offer(PhaseContext& ctx, const std::vector<int>& seats = {});

} // namespace Truthtrance
