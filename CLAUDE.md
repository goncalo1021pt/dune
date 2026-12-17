# CLAUDE.md

This file provides guidance to Claude Code (claude.ai/code) when working with code in this repository.

## What this project is

C++17 implementation of the Dune (1979 / 2019 reprint) board game engine, plus a Godot 4 GDExtension frontend (in this same repo, currently being built). The CLI binary `dune` plays AI-vs-AI on stdout. `libdune.so` is what the Godot side links against. The ticket at [includes/Docs/ticket.md](includes/Docs/ticket.md) is the authoritative engine architecture document — its acceptance criteria are all green as of PR #34.

Monorepo layout: engine sources at the root (`srcs/`, `includes/`, `tests/`, `Makefile`); the Godot project will live alongside under a sibling directory (e.g. `godot/`) once it's started. Atomic commits across the engine ↔ frontend boundary are the main reason for the monorepo — during early integration you'll find snapshot fields or decision kinds the FFI is missing, and fixing both sides in one commit is the right call.

## Build commands

```sh
make              # = make help (lists every target)
make ci           # what the `ci` CI job runs: lint + tests + smokes + build
make godot-test   # what the `godot` CI job runs: bridge build + GDScript check + headless game
make all          # CLI binary `dune` (AI-vs-AI on stdout)
make shared       # libdune.so for FFI/Godot consumption
make tests        # builds + runs the doctest binary at tests/run
make ffi_smoke    # pure-C smoke via the v1 FFI surface (run-to-end)
make ffi_smoke_interactive   # pure-C smoke via the v2 FFI surface (step / submit)
make re           # fclean + all
```

The roadmap lives in GitHub issues: epics #40 (game shell: scenes, menus, stats) and #41 (playability).

**`make re` is mandatory after any header layout change.** Adding/removing fields on `Event`, `DecisionRequest`, etc. produces ABI-incompatible object files in `objs/` that incremental `make` happily links into a memory-corrupting binary. We've hit this twice (PR #27, PR #30); both times it manifested as mid-game `munmap_chunk: invalid pointer` aborts. If a smoke test segfaults right after a struct edit, `make re` first — don't debug.

Compiler flags are unconditional: `-Wall -Wextra -Werror -g3 -std=c++17 -fPIC`. `-Werror` includes `-Werror=unused-function`, so a stale internal helper after a refactor breaks the build (this is a feature, not a bug).

### Running a single test

The test runner is one doctest binary. Filter by suite name:

```sh
make tests                                          # all
./tests/run --test-suite="Determinism"              # one suite
./tests/run --test-case="*replay*"                  # case glob
./tests/run --list-test-cases                       # discover
```

Test files (`tests/*.cpp`) are wildcard-globbed by the Makefile — drop a new `*_test.cpp` in `tests/` and it's auto-included on next `make tests`.

### CLI flags

`./dune` runs AI-vs-AI on a fixed seed. `./dune -d` enables `GameDebugger` instrumentation (signal-handler-based; CLI-only since the singleton would break libdune.so).

## Architecture

### The two-target split

`Makefile` separates sources into three buckets:

- **CLI-only** (`main.cpp`, `sighandler.cpp`, `debug.cpp`) — process-global state. Ship in `dune`, NEVER in `libdune.so`. The `GameDebugger` singleton assumes one game per process.
- **FFI-only** (`srcs/ffi/*.cpp`) — `extern "C"` symbols. Ship in `libdune.so`, NEVER in `dune` (would pollute the executable's symbol table).
- **Core** — everything else, shared between both binaries and the test runner.

When adding a new source file, this split is implicit via path; just put it in the right directory.

### Engine layering (top down)

1. **`Game`** ([srcs/game.cpp](srcs/game.cpp), [includes/headers/game.hpp](includes/headers/game.hpp)) owns: players, map, decks, RNG (seeded `std::mt19937`), `GameEventBus`, `ReactionEngine`, an optional `IInteractionAdapter`. `runGame()` runs initialization + 10 turns. `setInteractionAdapter()` lets FFI swap in `FFIAsyncAdapter` post-construction.

2. **Phases** (`srcs/phases/*.cpp`) — strategy-pattern `Phase` subclasses, one per game phase (Storm, Spice Blow, CHOAM Charity, Bidding, Revival, Ship-and-Move, Battle, Spice Collection, Mentat Pause). Each `Phase::execute(PhaseContext&)` is the rule body. `PhaseContext` is the per-phase dependency-injection bag (players, map, decks, adapter, reactions, RNG, logger, feature settings).

3. **`ReactionEngine`** ([srcs/reactions/reaction_engine.cpp](srcs/reactions/reaction_engine.cpp)) brackets phase code with `ReactionWindow`s (`BeforeStormMove`, `BeforeFactionAdvantage`, `AnytimeSafe`, etc.). All reactive card plays (Weather Control, Hajr, Tleilaxu Ghola, Karama in all its forms) go through one of its `dispatchXxx` methods. `dispatchAnytimeSafe` is large and has known structural duplication across Ghola / Emperor-Karama / Fremen-Karama / Harkonnen-Karama loops — flagged as tech debt; refactor would consolidate into a table-driven dispatcher.

4. **`GameEventBus`** ([srcs/events/game_event_bus.cpp](srcs/events/game_event_bus.cpp)) — synchronous pub/sub. Every state change emits an event. Subscribers are notified in registration order via a parallel `vector<SubscriptionId>` so `unordered_map` iteration order doesn't leak into the event stream (this matters for determinism). `BusBridgeLogger` is the legacy console output; `EventRecorder` is the replay capture; `dune_session`'s FFI subscription drains into the host's poll queue.

5. **`IInteractionAdapter`** ([includes/headers/interaction/interaction_adapter.hpp](includes/headers/interaction/interaction_adapter.hpp)) is the engine's only way to ask a player a question. **The kinds are primitive only**: `yn`, `int`, `select`. Compound shapes (`deployment`, `movement`) were removed in PR #33 — the engine drives multi-step flows by emitting *sequences* of primitives. There are four implementations:
   - `TtyAdapter` — stdin/stdout, used by the CLI in `-d` interactive mode.
   - `FFIAsyncAdapter` — blocks on a condvar inside a worker thread; the FFI host drives via `dune_session_step`/`submit`.
   - `RecordingAdapter` / `ScriptedAdapter` (test-only) — capture / replay decision traces.

   **Per-seat human/AI (#53):** `Game::setHumanSeats()` marks which seats are human (none set = every seat human, the hot-seat/TTY behaviour). Decision sites must branch on **`ctx.adapterFor(playerIndex)`** for the player whose decision it is, **never on `ctx.adapter` directly**, and must set `req.actor_index`. Otherwise an AI seat gets asked, or the UI can't tell whose question it is. `tests/human_seats_test.cpp` enforces this per faction: with one human seat, only that seat is ever asked, and with no human seats the event stream is byte-identical to an AI game.

6. **FFI** (`srcs/ffi/*.cpp`) — frozen C ABI in [dune_c_api.h](includes/headers/ffi/dune_c_api.h). 15 `extern "C"` symbols: 8 v1 (synchronous run + snapshot/event polling) + 4 v2 (interactive step / get_pending_decision / submit_decision / create_interactive) + `dune_session_create_seats` (v2.1, #53: bit i of `human_mask` = player i is human) + `dune_session_create_config` / `dune_rules_catalog` (v2.2, #122: a JSON config with seed, players, factions, seats and rules; the list of rules). `create_config`'s `"paced"` (v2.3, #152) makes an interactive session stop after every event: `step` / `submit_decision` return `DUNE_BEAT`, the snapshot shows that moment, and `step` goes on. `dune_api_version()` is `"1.3"`. The Godot game creates every session with `create_config`. All function bodies are wrapped in try/catch — exceptions never cross the boundary. String returns use `new char[]` and must be `dune_free`d by the host. Schema documented in [includes/Docs/snapshot_schema.md](includes/Docs/snapshot_schema.md); that file is what the Godot side reads, treat it as a contract.

### Determinism (post PR #34)

Same `(seed, decision trace)` → byte-identical event stream. Tested in [tests/determinism_test.cpp](tests/determinism_test.cpp) and [tests/replay_test.cpp](tests/replay_test.cpp). Don't introduce non-determinism — specifically:

- **No `rand()`** — use `std::uniform_int_distribution` over `ctx.rng` (the seeded `std::mt19937` on `Game`). PR #34 commit 0 fixed a `rand()` call in `battle_phase.cpp` that broke determinism the moment two `Game` instances coexisted in one process.
- **No `std::random_device`, no `chrono::now()`, no `getpid()`** in the engine path.
- **No reliance on `unordered_map` iteration order** crossing into observable behavior. If you need stable order, mirror what `GameEventBus` does (parallel `vector` of keys).

### Game log (#85)

Anything a player at the table would see goes out as an event through **`ctx.announce(type, message, faction, territory, details)`**: bids, passes, shipments, card plays, worms. The message is a full sentence naming the acting faction ("Emperor bids 7"); the UI shows it as is. **`logDebug` is engine tracing only**: it never reaches the players and may hold secrets (AI reasoning, plans before the reveal, cards dealt face down), so never use it for something players should see, and never put a secret in an event's public message or details. Something only some players know goes through **`ctx.announceSecret(type, publicMessage, privateMessage, knownBy, ...)`**: the players in `knownBy` read `privateMessage` in their log, the rest read `publicMessage` (or nothing, if it's empty). The game screen's log shows your seat's secrets in Play mode, only public lines in hot-seat, everything in Watch mode (`game.gd` `log_viewer()`). `tests/action_log_test.cpp` checks who knows what.

### Killing forces (#110)

A force is always in one place: reserves, the board, or the Tleilaxu Tanks. Anything that kills forces must take them off the map **and** call `Player::destroyUnits` / `destroyEliteUnits` (in battle, `killForces` in `battle_phase.cpp` does both), or they vanish and can never be revived. `tests/force_accounting_test.cpp` checks after every event that the board matches each player's deployed forces and that no force appears or disappears.

### Rules settings (#122)

`GameFeatureSettings` (`settings.hpp`) has one field per rule; the default is the Basic game. `srcs/rules.cpp` is the single list of rules (key, group, name, description, implemented) with the Basic and Advanced presets and JSON in/out (`Rules::toJson` / `fromJson` / `presetName` / `catalogJson`). Game Setup builds its switches from that catalog (`scripts/game/game_rules.gd`) and remembers the choice in `Settings` `game/rules_preset` and `game/rules`. **A new rule** is a field, a catalog line, and code reading `ctx.featureSettings.<field>`; a rule that isn't written yet goes in with `implemented = false` and shows as "soon". The CLI plays the Advanced preset (`testingFeatureSettings`). Groups: `advanced` and `factions` make up the Advanced preset; `table` (rulebook variants) and `house` rules (#124) are off in both presets and only switched on in Custom.

### Factions in play (#121)

`Game` takes the faction of each seat by name (empty = the first N in `FACTION_NAMES` order), so any 2–6 factions can play in any seats. A player index is a **seat**, never a faction: find a faction with `ctx.playerOf("Fremen")` or its name/ability, and in Godot colour by faction name (`DuneMapData.faction_id`). At the turn limit the Fremen's special victory is checked before the Guild's; without the Guild the Fremen win, and without either the most strongholds win (rulebook Q&A). `tests/factions_test.cpp` plays all 57 sets in shuffled seats.

### Storm (#119)

`StormPhase` moves the storm by two random 1-3 dials (0-20 each for the first storm, from `kStormStartSector`); only with the Fremen advanced advantage (`usesStormDeck`) does the 1-6 Storm Deck move it, and then the Fremen learn the next card in secret (the snapshot's `next_card` stays 0). Storm damage removes spice only from the sectors it hits. `BattlePhase::canBattle` is the one check for whether two players fight in a territory: forces in the storm sector, or on opposite sides of it, don't. Nothing moves or ships into a sector in storm, whatever the terrain (`GameMap::canEnterTerritory` / `firstSafeSector`); only the Polar Sink is never in storm. `GameMap::stormHits` says which territories lose forces and spice to it: sand, except the Imperial Basin until Family Atomics (`ReactionEngine::dispatchFamilyAtomics`, asked once the move is known, after Weather Control) destroys the Shield Wall; then Arrakeen and Carthag too. That card leaves the game. The exception is the Fremen: `ShipAndMovePhase::shipStorm` / `moveStorm` give the storm sector that stops a faction (`kNoStorm` = none), so their reserves may ship into it (`fremenStormLosses`, rulebook) and their forces on the board may cross it (table rule `fremenMoveIntoStorm`); `applyStormEntryLosses` kills half of those arriving on sand. Use these two, not `ctx.stormSector`, for a faction's own shipping and moving; the AI never enters the storm.

### Spice Blow

`SpiceBlowPhase::execute` turns over cards until a territory card for each blow (two with the double Spice Blow, onto discard piles A and B). A pile's first Shai-Hulud strikes that pile's last territory (`lastTerritoryOn`); later ones in the same blow do nothing, or, with `fremenExtraWorms`, go where the Fremen choose (`spice.worm_destination`). On the first turn worms are set aside and shuffled back (`SpiceDeck::returnToDeck`). The Atreides see the top card at the start of Ship and Move (two with the house rule `atreidesTwoSpiceCards`), worded by `SpiceBlowPhase::foresee` as what it will do. `tests/spice_blow_rules_test.cpp` stacks the deck with `SpiceDeck::stack`.

### Battles (#120)

Only strongholds hold at most two factions (`GameMap::strongholdFull`, also checked when moving through); any other territory takes any number. `BattlePhase::resolveBattle` makes the aggressor fight every opponent there (topic `battle.opponent`; the AI takes the weakest first), each fight being `resolveDuel`. A leader fights in one territory per phase (`Leader::battleTerritory`); a player with no leader or Cheap Hero still fights, with `noLeader`, an empty leader and no cards. Advanced combat (#123, `advancedCombat`): `advancedWheelChoice` asks `battle.spice` then a dial in half points; strengths are compared in half points (`strengthHalves`, `dialedHalves`, `halfText`), spice is paid after the traitor check, and the winner loses exactly the forces committed. The Kwisatz Haderach (#94, rule `atreidesKwisatzHaderach`) lives on `AtreidesAbility`: `killForces` and the Lasgun/Shield explosion count Atreides battle losses (`noteBattleLosses`), the plan asks `battle.kwisatz_haderach`, it adds 2 after weapons, blocks traitor calls on its leader, dies only in the explosion, and `RevivalPhase::reviveLeader` offers it beside dead leaders. Captured leaders (`harkonnenCapture`) live on `HarkonnenAbility`, with `Leader::capturedFrom` = their owner's seat: `battleLeaders` adds them to the Harkonnen's choices, and after each duel `returnCapturedLeaders` sends home those that fought, or all of them once the Harkonnen have no leader of their own. Dying, they go to their owner's Tanks. `tests/captured_leaders_test.cpp`.

### Alliances (#73)

The Nexus (`srcs/phases/nexus.cpp`) runs at the end of a Spice Blow that turned up Shai-Hulud on turn 2+. Alliance state lives on the map (`GameMap::allyOf`, `setAlliance`, `breakAlliance`) because the key rule is a board rule: `canAddFactionToTerritory` refuses a territory where your ally has forces (Polar Sink excepted), which covers shipping, moving, worm rides and advisors for free. With the table rule `advisorsWithAlly` (a flag on `GameMap`, set by `Game`), `allyHasForcesIn` ignores advisors, so advisors and their ally may share a territory; they can't flip to fighters there. A territory holds only one kind of Bene Gesserit force (advisors or fighters), and arrivals take the kind already there: every way in (shipping, moving, cross-shipping) asks `GameMap::arriveAsAdvisors`. Battles skip allies; `MentatPausePhase::winningSide` pools an alliance's strongholds (4 needed). Ally powers (#107, each faction's ALLIANCE text): the battle ones live in `battle_phase.cpp`. `prepareBeneVoiceForBattle`, `prepareAtreidesPeekForBattle` and `callsTraitor` look at the fighters *and their allies*, so Bene Gesserit, Atreides and Harkonnen act in their ally's battles. A secret learned for an ally is `knownBy` both. Revival (`revival_phase.cpp`) caps at 3 forces a turn, one of them elite, and asks how many to buy (`revival.forces`); Fremen may make 3 of their ally's free, and the Emperor may pay for 3 more. The Fremen protect their ally from worms in `SpiceBlowPhase::resolveWormOnTerritory`, and `FremenAbility::checkSpecialVictory` shares the win. Payments go through `AllySupport` (`srcs/phases/ally_support.cpp`): at the start of Bidding and Ship and Move each allied player offers spice (`ally.support`); `buyingPower` is what a player may bid or ship with, and `pay` spends their own spice first. The Emperor (bids) and the Guild (shipments) are the ones being paid, so they share all their spice or none (`ally.share`) and it is spent first: it returns at once and can be reused. The Emperor's gift (`offerEmperorGift`) runs as Bidding starts. The Guild's ally ships at half price (`calculateDeploymentCost`) and may cross-ship. Ally decisions use the `ally.*` topics and `PhaseContext::askYesNo` / `askNumber` / `askChoice` (one-question helpers: a human seat is asked, an AI seat gets the given answer).

### Treachery deck

A card is in the deck, in a hand or in the discard pile, never in two places. Every card spent goes through `PhaseContext::discardCard` (or `TreacheryDeck::discard`); when the deck is empty, the discards are shuffled into a new one. Auction cards nobody bought go back on top (`returnToTop`). `tests/treachery_deck_test.cpp` counts every card through whole games.

### Karama

`ReactionEngine` holds every use: the block (`dispatchKaramaBlock`), the advanced powers (`dispatchAnytimeSafe`, `dispatchBeforeShipment`), and `holdsKarama` / `playKarama` for the card text's other two. In Bidding a holder may bid past their means and take the card without paying (`BiddingPhase::takesWithKarama`, `bidding.karama`); in Shipment the `KARAMA` step (`ship.karama`) gives the Guild's price, paid to the bank, and the card is spent only when the forces land. `tests/karama_uses_test.cpp`.

### Truthtrance

`Truthtrance::offer` (`srcs/reactions/truthtrance.cpp`) asks a human holder whom to question and what, from a fixed list the engine answers itself (a card in hand, a traitor, an amount of spice, the Bene Gesserit prediction), and announces the answer to everyone. It's offered as Bidding and Ship and Move start and before battle plans (fighters and their allies). Question chains with Back, like this and deals, use `QuestionChain` (`interaction/question_chain.hpp`). `tests/truthtrance_test.cpp`.

### Deals (house rules, #124)

`playerDeals` (`srcs/phases/deals.cpp`) runs as Bidding starts, before hands are counted: spice gifts (`spiceGifts`), then card trades (`cardTrading`, at most 3 offers each a turn, within hand limits). Only human seats start a deal; an AI answers by what a card is worth to it (`worthTo`). Cards are named only to the two players. The Emperor's backing (`emperorBacksBids`) is part of `AllySupport`: `buyingPower` and `pay` use the bidder's own spice, then their ally's, then the Emperor's. `tests/deals_test.cpp`.

### AI (#71)

The AI branches (no `adapterFor` seat) play to win. `AiStrategy` (`srcs/phases/ai_strategy.cpp`) is the one model of the board they share: `winChance` / `holdChance` (forces, elites, leaders, spice, its own cards; leaders already needed in other battles don't count twice), `strongholdValue` in spice (most when it wins the game or stops a win), `spiceWorth` / `forceWorth` (falling towards turn 10), `stormRisk`, and `bestPlan` for the battle dial and spice. It only uses what a player at the table could see, never an opponent's cards or spice. `ship_and_move_ai.cpp` scores every possible shipment and move by the change in what the AI holds, minus its cost, and does the best one above zero. The Bene Gesserit step aside (flip to advisors) when they would likely lose. Bidding values a card by hand room (Atreides by what they foresee); the Voice forbids the weapon type they can't defend against. All randomness uses `ctx.rng`. `tests/ai_outcomes_test.cpp` plays 100 seeds of each preset and fails if too few are won by strongholds, too many end in the Guild's default win (20%) or on turn 1 (15%); it prints the breakdown. 600 games take under a second with optimisation on, so when tuning, compare versions over thousands of games with both playing in the same game (3 seats each), not by outcomes alone: a weaker AI also ends games sooner.

**AI cards:** `AiCards` (`srcs/phases/ai_cards.cpp`) decides when an AI seat plays Weather Control, Tleilaxu Ghola and every use of a Karama; `ReactionEngine` asks it where it would ask a human. Truthtrance is the one card an AI never plays. Like `AiStrategy`, it uses only what that seat could know (only the Fremen may look at the drawn storm move). `tests/ai_cards_test.cpp`.

### Faction abilities

Each of the 6 factions has its own `FactionAbility` subclass (`srcs/factions/`). Ability hooks fire from phase code (e.g. `getShipmentCost`, `onBattleWon`, `onWormHitsTerritory`, `onOtherFactionPaidForCard`). Discrete-trigger abilities are wrapped by `ReactionEngine::dispatchKaramaBlock` so opponents can spend Karama to cancel them. **Faction comparison in the codebase uses `getFactionName() == "Atreides"` strings** in ~22 places — flagged as tech debt; a `faction` enum would be safer but the refactor isn't done yet.

## Godot frontend (`godot/`)

- **Screens change only through the `Router` autoload** ([router.gd](godot/scripts/autoload/router.gd)): `Router.go(id, params)`, `Router.back()`. Register a new screen with one line in `SCREENS`. Never call `get_tree().change_scene_*()` directly. A screen may implement `on_route(params)` (called before `_ready`) and `on_back_requested() -> bool` (Esc; return true to handle it, e.g. to open pause).
- **Preferences go through the `Settings` autoload** ([settings.gd](godot/scripts/autoload/settings.gd)), backed by `user://settings.cfg`. Add every new key to `DEFAULTS` first; unknown keys are rejected. Display and audio keys apply immediately.
- **Window / resolution** (decided 2026-11-30): design every screen at a **1920×1080** base. The project stretches with `canvas_items` + `expand`, and the minimum window is 1024×600 (`Settings.MIN_WINDOW_SIZE`), so a screen always gets a viewport **at least 1920×1080**, with extra width (ultrawide) or extra height (tall windows). The player's UI scale (80–125%, `Settings.UI_SCALE_MIN/MAX`) zooms the whole UI and shrinks that area to as little as **1536×864**, so that is the real minimum a screen must fit. Lay screens out with anchors and containers that use that extra space; never assume exactly 1920×1080. The game starts fullscreen (the `display/fullscreen` default), and F11 / Alt+Enter toggles it. **Add every new screen to `tests/layout_test.gd` `SCREENS`.** It renders the screen at 16:9, the minimum window, 4:3, tall, 21:9 and 32:9, plus the 125% UI-scale versions, and fails if any control leaves the screen.
- **Settings screen** (`scenes/menus/settings_screen.gd`) binds each control to a `Settings` key and re-reads all of them on `Settings.setting_changed`, so it never shows stale values. A new preference is a `DEFAULTS` entry plus one `_row(...)` call. It closes through a replaceable `close_handler`, so the pause overlay (#45) can reuse it.
- **Styling** comes from the project theme [dune_theme.tres](godot/ui/theme/dune_theme.tres). Change the look there, not per node. Audio buses: `Master`, `Music`, `SFX` ([default_bus_layout.tres](godot/default_bus_layout.tres)).
- **Tests:** every `godot/tests/*_test.gd` is a `SceneTree` script that exits non-zero on failure. `make godot-test` runs them all, including `scripts_compile_test.gd`, which compiles every GDScript with autoloads loaded. `godot --check-only` can't be used for that: it rejects autoload names.
- **Startup:** the main scene is `scenes/boot/boot.tscn` → splash → intro → main menu (`scenes/menus/main_menu.tscn`).
- **Game flow:** main menu → `game_setup` → `game` → `results`, all in `scenes/game/`. Game Setup passes `{seed, players, factions, mode: "play" | "hotseat" | "watch", faction, rules}` (`factions` = the faction of each seat, any 2–6, #121; `faction` = your seat in `play`; `rules` = every rule's value, #122) to `Router.go("game", …)`, and the game creates its session with `create_config` (`session_config()`). The game screen (`game.gd`) owns the engine session: an interactive step/submit loop, except headless `watch` mode, which uses `run_to_end`. It destroys the session in `_exit_tree`, and routes to `results` with `results_params()` (winner and message from the `GAME_ENDED` event, turns, final spice). Esc and the Menu button open `scenes/overlays/pause_menu.tscn`, which pauses the tree and can open the real Settings screen on top. `headless_test.gd` still drives `DuneSession` directly.
- **Pacing** (#152): the game's session is paced, so `game.gd` shows events one at a time (`_show_moments`): board, log line, and a banner or caption from `moment_view.gd`. `scripts/game/pacing.gd` holds **every duration**; `pace_bar.gd` is the clock (`wait()`) with Pause, Next and Skip ahead, and the `game/speed` setting scales it. Events the viewer can't see take no time, so a pause never hints at them. Headless runs are unpaced unless the config says `paced: true`; a paced game must log and end the same as an unpaced one (`tests/pacing_test.gd`, `tests/paced_session_test.cpp`). An event must go out when the state already matches it, because the board is drawn at that moment.
- **Your-faction panel** (`scenes/game/faction_panel.gd`, under the board): spice, hand, leaders, traitors, Harkonnen captures, Bene Gesserit prediction. **Hidden information:** it shows exactly one faction's secrets, chosen by `game.gd` `panel_seat()`: yours in `play`, the faction currently deciding in `hotseat` (refreshed as each question arrives, before the player sees it), and nobody in `watch`. Their cards never reach the UI. The side table (`_fill_spice`, `table_counts`, #81) shows your own spice and hand size; by the rules opponents' spice is "?" and their hand sizes show only during Bidding, unless the `ui/show_opponent_counts` setting is on (Watch mode shows all). `tests/faction_panel_test.gd` enforces this.
- **Battle screen** (`scenes/game/battle_view.gd`, over the map column): opens on `BATTLE_STARTED` when a human seat fights, answers requests whose `topic` is in its `TOPICS`, and shows the reveal and result until Continue. **The plan is made on one screen** (#153): the engine still asks primitives in order, but the first question carries the plan sheet (context `plan`, built by `makeSheet` in `resolveDuel`), `scripts/game/battle_draft.gd` holds the choices, and later questions are answered from it unseen. What a card slot may hold is decided only by `slotCards` in `battle_phase.cpp` (the Voice included); the sheet says it and the UI never works out a rule itself. A new plan choice goes in the sheet, the draft and `tests/battle_plan_test.cpp`, which plays whole games from the sheets alone. Requests and events carry what it needs (`topic`, event `details`; see `snapshot_schema.md`), so when the engine asks a new kind of question, give it a `topic` rather than having the UI parse prompts. The opponent's plan appears only after `BATTLE_PLANS_REVEALED`. Card and leader tiles come from `scripts/ui/card_art.gd`, shared with the faction panel.
- **Answering on the board** (#55): when the side panel's question is about places (its options are territory names, or its topic ends in `sector` with `context.territory`), `game.gd` `offer_on_board()` hands them to the map view, which dims everything else, outlines the answers and turns a click into the answer (`territory_clicked` / `sector_clicked`). The list stays as a fallback; the procedural map (no skin) only shows the list. Give new place questions territory-name options, or a sector topic and context, and they work on the board for free.
- **Back** (#103): a question chain (shipping, moving) is a step machine in the engine; every question after the first sets `allow_back`, and the answer `kDecisionBack` (`"<back>"`) re-asks the previous one. The side panel shows **← Back**; right-click on the board or Backspace does the same. (Shipping and moving keep Back for other hosts; the game plans them on one screen.) A new multi-step action should work the same way (see `interactiveMovementDecision`).
- **Board highlights** (#72, `scripts/board_highlights.gd`): a layer over the map view that shows what each visible event did: arrows for moves (events carry `details.from`), pulses for shipments, spice and worms, a marker for battles until the result, a sweep for the storm (`details.from`/`to`). Highlights queue with a short stagger and a long backlog plays at once; before showing the next question `game.gd` waits up to 4 s for them to settle (`settled()`), so an overlay (bidding, battle) doesn't hide them, and any click or key skips (headless runs don't wait). The `ui/board_highlights` setting picks normal / fast / off. Log lines about a territory are `[url]` links that flash it. A new board event type only needs a case in `show_event`.
- **Bidding screen** (`scenes/game/bidding_view.gd`, same overlay spot): answers `bidding.bid` from its context (the auction) and keeps the current card's history from `BIDDING_STARTED` / `BID_PLACED` / `PLAYER_PASSED` events.
- **Fremen starting forces** (`scenes/game/fremen_setup.gd`, in the side column so the board stays visible): answers the engine's `setup.fremen_forces` / `setup.fremen_fedaykin` questions from one screen; the plan starts empty, the three sietches are highlighted, a left click adds a force there and a right click takes one off, and `game.gd` `with_fremen_plan()` draws the plan on the board as it changes. Confirm answers the first question and the later ones are answered from the same plan.
- **Shipping and moving** (`scenes/game/ship_move_panel.gd`, side column, #154): the same pattern as the battle plan. The first question (`ship.type`, `ship.to` or `move.from`) carries the sheet, built by `shipSheet` / `moveSheet` in `srcs/phases/ship_and_move_sheet.cpp`; `scripts/game/ship_move_draft.gd` holds the choices and answers the rest. The helpers in that C++ file (`movableStacks`, `landingSectors`, `crossShipTargets`...) are used by both the sheet and the question chain, so they can't disagree. `game.gd` `with_ship_move_plan()` draws the plan on the board. `tests/ship_move_plan_test.cpp` plays whole games from the sheets alone.
- **Traitor choice** (`scenes/game/traitor_pick.gd`, same overlay spot): answers `setup.traitor` with the drawn cards as leader tiles. Tests drive whatever is on screen through `game.asking()` / `game.answer_default()`, so a new overlay must be added to `asking()`.
- **Reading cards, leaders and factions** (#98): the `Inspector` autoload ([inspector.gd](godot/scripts/autoload/inspector.gd), view in `scenes/overlays/inspector.tscn`) previews on hover and opens large on click, on any screen. It finds what the mouse is on by metas: a control with `card` or `leader` (and optionally `note`) works for free. `CardArt` tiles have them; a button around a tile needs `CardArt.copy_subject(tile, button)`, and there left click still chooses, right click reads. Don't give tiles tooltips: use `note`. For text, use a `RichTextLabel` with `NameLinks.watch()` and `NameLinks.link()` (`scripts/ui/name_links.gd`), as the log and the question panel do. It stops the game's clock but answers nothing, its closing click or key never reaches what's underneath, and it shows only printed rules and the tile's own note. `tests/inspector_test.gd` drives it through `Input.parse_input_event` (link hovers need the real mouse position).
- **Faction sheets** (#98): the meta `faction` (`CardArt.mark_faction()`) opens a faction's sheet, built by `scripts/ui/faction_sheet.gd` from `scripts/game/faction_info.gd`. The texts are `data/factions.json`: an ability with `rule` shows only while that rule is on, with `unless` only while it is off, and without a `text` it takes the rule's own description. **A change to a faction's powers or start must be made there too**; `tests/faction_sheets_test.cpp` checks the numbers, and that every `factions` rule is on a sheet. The screen gives the rules and the public state through `Inspector.faction_source`. Which leader the Harkonnen captured, or killed in secret (`face_down` in the snapshot's `leaders_dead`), is told only to them and its owner.
- **Game data** (`scripts/game/game_data.gd`): card types and rules text, and leader factions, read from `godot/data/*.csv`. These are **copies** of the engine's `includes/Docs/treachery_cards.csv` / `Leaders.csv` (res:// can't reach outside the project), and the faction panel test fails if they drift. Their `.import` files use `importer="keep"`, otherwise Godot imports any CSV as a translation table.
- **Info screens:** How to Play (`scenes/menus/how_to_play.gd`) describes the rules **as the engine implements them**, so update it when engine rules change. The controls list lives in `scripts/ui/controls_info.gd` and is shared by How to Play and the Settings Controls tab. Credits (`scenes/menus/credits.gd`) must list every **shipped** third-party component with its license notice: currently Godot (its text and bundled components come from the `Engine` API), godot-cpp and nlohmann/json. Update `BUNDLED` when you link something new. `doctest` is test-only.
- **Main menu entries** are one line each in `ENTRIES` (`main_menu.gd`). An entry opens the first of its `targets` the Router knows, and shows disabled as "SOON" until one is registered, so registering a new screen in `Router.SCREENS` is what turns its menu entry on.
- **Decorative board drawing** (skin board or procedural wheel, storm, spaced title) is shared in `scripts/ui/board_art.gd`. Timed screens extend `scripts/ui/skippable_screen.gd` (any key/click/Esc skips; set `next_screens`). Extend it by path, not `class_name`, so a fresh checkout compiles before the class cache exists.
- **Folders:** `scenes/{boot,menus,game,overlays}` for screens (created as screens land, see #40), `ui/theme/`, `scripts/autoload/`, `tests/`.

## Conventions worth knowing

- **Tabs for indentation** (the codebase is consistent on this).
- **Doctest** for unit tests; `ffi_smoke*.c` are pure-C linker tests for the ABI.
- **Workflow** (see [CONTRIBUTING.md](CONTRIBUTING.md)): `main` is the only long-lived branch and is protected. Every change goes through a PR from a short-lived `<type>/<desc>` branch, up to date with `main` (merge or rebase both fine; PRs squash-merge, so `main` stays linear), with an assignee, a type label (`bug`/`enhancement`/`documentation`/`ci`), language labels (`c++`/`c`/`gdscript`/`python`), and a Conventional Commits title (`feat(engine): ...`), because it becomes the squash commit. CI (`ci` + `godot` jobs) and the `pr-rules` check must pass. Reference the issue with `Closes #N` in the PR body. Each commit must build clean and pass tests at its boundary — no mid-refactor commits.
- **`./dune` seed-42 is the smoke baseline.** Many PR descriptions reference its outcome; a behavior change there isn't a regression by default but should be called out in the commit message.
- The Godot side lives **in this repo** under its own sibling directory. The C ABI (`dune_c_api.h`) and snapshot/event/decision JSON schema (`snapshot_schema.md`) are the contract between the two sides — treat them as frozen for cross-cutting changes, but a monorepo means you can update both atomically when a real gap surfaces.

## Documentation pointers

- [includes/Docs/ticket.md](includes/Docs/ticket.md) — original architecture ticket. All 6 acceptance criteria green as of PR #34.
- [includes/Docs/snapshot_schema.md](includes/Docs/snapshot_schema.md) — frozen JSON schema for snapshots, events, and decision protocol. The contract Godot reads.
- [includes/Docs/Leaders.csv](includes/Docs/Leaders.csv) and [includes/Docs/treachery_cards.csv](includes/Docs/treachery_cards.csv) — game data references.
- [includes/Docs/TICKET_faction_system.md](includes/Docs/TICKET_faction_system.md) — faction system notes.
