#pragma once

struct PhaseContext;

// House rules (#124) about what players may give each other. Run once a turn,
// as Bidding starts and before hands are counted: each human player in turn
// order may give spice (spiceGifts), then offer Treachery Card trades
// (cardTrading). AI players never start a deal, but they answer offers.
void playerDeals(PhaseContext& ctx);
