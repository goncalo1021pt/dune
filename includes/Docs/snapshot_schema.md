# Snapshot schema (v1, PR 4a)

The Dune engine emits two kinds of JSON document at the FFI boundary:

1. A **snapshot** — the full game state at a point in time. Built on demand
   via `dune_session_get_snapshot()` and `SnapshotBuilder::buildSnapshotJson()`.
2. An **event** — a single game-event record. Drained from the per-session
   queue via `dune_session_poll_event()` and built by `EventSerialization::toJson()`.

Both shapes are part of the v1 frozen surface. Field renames or removals
are **breaking changes**; new fields can be added without a version bump
as long as existing readers can ignore them.

The schema is intentionally redaction-naive — every field is present in
every snapshot regardless of who's asking. The server (or Godot host) is
responsible for filtering hidden information per recipient before sending
to clients.

---

## Snapshot

```jsonc
{
  "schema_version": 1,

  "game": {
    "turn":         <int>,        // 0 before runGame; 1..MAX_TURNS during play
    "phase":        <string>,     // "STORM" | "SPICE_BLOW" | ... | "MENTAT_PAUSE"
    "turn_order":   [<int>, ...], // player indices in storm-derived order
    "player_count": <int>,        // 2..6
    "game_ended":   <bool>,
    "initial_seed": <uint>,       // value passed to dune_session_create
    "interactive":  <bool>        // false for FFI v1; true for the TTY CLI
  },

  "feature_settings": {          // every rule (#122): key -> bool, or int for "alliance_strongholds"
    "increased_spice_flow": <bool>, "fremen_storm_deck": <bool>, ..., "alliance_strongholds": 4
  },                              // keys, names and presets: dune_rules_catalog()
  "rules_preset": "basic" | "advanced" | "custom",
  // players[] of the Atreides, with the Kwisatz Haderach rule (#94):
  //   "kwisatz_haderach": {"losses": <int>, "needed": 7, "active": <bool>, "alive": <bool>}
  //   (losses is the Atreides' secret; the UI shows it only on their panel)

  "storm": {
    "sector":    <int>,   // 0 before turn 1, otherwise 1..18
    "last_card": <int>,   // sectors the storm moved last (two 1-3 dials, or the Fremen Storm Deck card)
    "next_card": <int>    // always 0: the next Storm Deck card is the Fremen's secret (announced only to them)
  },

  "players": [
    {
      "faction_index":    <int>,           // 0..5
      "faction_name":     <string>,
      "human":            <bool>,          // v2.1: decided by a person (false = engine AI)
      "home_sector":      <int>,
      "token_sector":     <int>,           // 1..18 (0 before setup): the player's marker at the edge of the board; the storm reaches them in turn order
      "spice":            <int>,
      "reserve":          { "normal": <int>, "elite": <int> },
      "deployed":         { "normal": <int>, "elite": <int> },
      "destroyed":        { "normal": <int>, "elite": <int> },
      "free_revives":     <int>,
      "treachery_cards":  [<string>, ...], // by name; PR 4 follow-up may switch to IDs
      "traitor_cards":    [<string>, ...],
      "traitors_discarded": [<string>, ...], // drawn at setup, not kept: no one's traitor (secret, like the hand)
      "ally":             <string>,          // the allied faction's name, "" if none (#73; alliances are public)
      "leaders_alive":    [{ "name": <string>, "power": <int>, "has_battled": <bool> }, ...],
      "leaders_dead":     [{ "name": <string>, "power": <int>, "has_battled": <bool>,
                             "face_down": <bool> }, ...],  // face_down: killed in secret by the Harkonnen who captured it; only its owner and the Harkonnen may see which

      // OPTIONAL — only present for the faction that owns this state.
      "captured_leaders": [{ "name": <string>, "power": <int>, ... }, ...], // Harkonnen only
      "prediction": {                                                       // Bene Gesserit only
        "set":     <bool>,
        "faction": <string>,
        "turn":    <int>
      }
    }
    // ... one entry per active player
  ],

  "map": {
    "territories": [
      {
        "name":             <string>,
        "terrain":          <string>,                  // "desert" | "rock" | "city" | "northPole"
        "sectors":          [<int>, ...],
        "has_transporter":  <bool>,                    // true for Arrakeen + Carthag
        "special_movement": <bool>,                    // true for Arrakeen + Carthag
        "units": [
          {
            "faction_index": <int>,
            "normal":        <int>,
            "elite":         <int>,
            "advisor":       <bool>,                   // BG peaceful state
            "sector":        <int>
          }
          // ... one entry per stack present
        ],
        "spice": [
          { "amount": <int>, "sector": <int> }
          // ... one entry per spice pile
        ]
      }
      // ... one entry per territory on the board
    ],
    "shield_wall_destroyed": <bool>   // Family Atomics was played: the storm hits the Imperial Basin, Arrakeen and Carthag
  },

  "treachery_discard": [<string>, ...],   // discard pile, public information

  "reactions": {
    "current_window": <string>,           // ReactionWindow name; "None" when nothing is open
    "window_open":    <bool>
  }
}
```

## Event

```jsonc
{
  "type":           <string>,   // EventType identifier, e.g. "STORM_MOVED"
  "message":        <string>,
  "turn":           <int>,
  "phase":          <string>,
  "player_faction": <string>,   // empty when the event isn't tied to a faction
  "territory":      <string>,
  "unit_count":     <int>,
  "spice_value":    <int>,
  "leader_power":   <int>,
  "visibility":     <string>,   // "public" | "private_to_actor"
  "actor_faction":  <int>,      // -1 when not actor-private
  "details":        {<string>: <string>, ...},  // optional, see below
  "private_message": <string>,  // optional: what the players in known_by see instead
  "known_by":       [<int>, ...], // optional: player indices who know the secret
  "private_details": {<string>: <string>, ...} // optional: the secret's facts, only for known_by (#155)
}
```

`details` is present only on events that carry structured extras; every
value is a string (numbers as decimal strings, flags as `"0"`/`"1"`).

`message` is a full sentence meant for the players' game log ("Emperor bids
7", "Atreides ship 5 forces to Arrakeen for 10 spice"): when
`player_faction` is set, the message names that faction, so a host shows it
as is. Events carry only public information (cards won at auction are not
named). `phase` is `"SETUP"` for setup events on turn 0.

**Secrets (#87).** Some events say more to some players: "Harkonnen wins
card 2 for 5 spice" for the table, "Harkonnen wins Lasgun for 5 spice"
(`private_message`) for the players in `known_by` (the winner, and Atreides
through prescience). A host shows each viewer `private_message` when the
viewer's seat is in `known_by`, `message` otherwise. An empty `message`
means only `known_by` see the event at all (e.g. "Fremen foresee the storm
moving 5 sectors next turn"). Secrets: starting treachery cards, auction
cards (Atreides sees each one come up), the Harkonnen bonus card, traitor
picks, the Bene Gesserit prediction, Fremen and Atreides prescience.
Some also carry the secret's facts in `private_details`, with the same rule
(never show them to anyone outside `known_by`): `cards` and `traitors` (comma-separated
names dealt at setup; `details` has only how many), `card` (`BIDDING_STARTED`, `CARD_WON`),
`storm_card` (the Fremen's next Storm Card).

### Game log events (#85)

| Event | When |
|---|---|
| `FORCES_PLACED` | setup: a faction's starting forces in a territory |
| `TURN_STARTED` | a new turn (message `"Turn <n>"`) |
| `PHASE_STARTED` | a phase begins, even one where nothing happens; the message is its title, "Spice Blow" (#152) |
| `BIDDING_STARTED` / `BIDDING_ENDED` | a card goes up for auction (`details.card_number`, `details.card_count`, `details.bidders`: the factions that may bid) / bidding is over |
| `BID_PLACED` | a bid; `details.bid` |
| `PLAYER_PASSED` | passes a bid, or neither ships nor moves (announced when their turn to ship and move ends) |
| `CARD_WON` | wins an auction (`details.card_number`, `details.price`) or draws a bonus card; the card is never named |
| `TREACHERY_CARD_PLAYED` | a card is played; `details.card`, `details.window` (`BattlePlan` for battle cards, already in the plans line) |
| `FORCES_REVIVED` | forces back from the tanks: `unit_count`, `details.free`, `details.paid` (for `details.spice`), `details.emperor` (paid by the Emperor). Without a faction: nobody revives anything this turn |
| `LEADER_REVIVED` | `details.leader`, `details.spice` |
| `SPICE_COLLECTED` | in the Spice Collection phase without a faction: nobody collects |
| `STRONGHOLDS_COUNTED` | Mentat Pause, before anyone wins (#156): `details.<stronghold>` = the factions holding it (comma-separated, `""` = nobody), `details.needed` and `details.needed_allied` = strongholds to win |
| `SPICE_BLOWN` / `WORM_APPEARED` | in the Spice Blow phase, one event per Spice card turned over: `details.card` (the territory, or `"Shai-Hulud"`), `details.pile` (`A` / `B`, double blow only), `details.spice` (printed on the card; `spice_value` is what was placed: 0 with `details.in_storm`, when the storm is over the icon). Without `details.card`, `SPICE_BLOWN` is spice the storm destroyed |
| `FACTION_TURN_ORDER_CALCULATED` | after the storm: `details.order`, comma-separated, first player first |
| `SPICE_CHARITY` | a faction receives CHOAM Charity (`spice_value`); without a faction, nobody needed it |
| `FACTION_ABILITY_USED` | a public faction power: Voice, the prescience question (not its answer), advisor flips |
| `PLAYER_DEAL` | house rules (#124): spice given or cards traded between players, or an offer turned down; `details.to`, `details.spice`. Only the two players' private message names the cards |
| `NEXUS` | a Nexus starts (no faction), or a faction declines a proposed alliance |
| `ALLIANCE_FORMED` / `ALLIANCE_BROKEN` | `details.a`, `details.b`: the two factions |
| `GAME_ENDED` | `details.winners`: comma-separated factions (two when allies win together) |
| `UNITS_MOVED` | a move or a Fremen worm ride to `territory`; `details.from` is where the forces left (#72) |
| `UNITS_SHIPPED` | a shipment to `territory`; `details.free_advisor` when it is the Bene Gesserit's free force along with another's shipment; a cross-ship also has `details.from` (#72) |
| `STORM_PLACED` / `STORM_MOVED` | `details.to` (and `details.from` for a move): storm sectors, as strings (#72). `details.move`: how far; `details.dials`: the two dials (`"2,3"`), or `details.weather_control`: who set it; neither = the Storm Deck |

### Battle events (#56)

A battle is `BATTLE_STARTED`, then (once both plans are committed)
`BATTLE_PLANS_REVEALED`, optionally `TRAITOR_REVEALED`, then
`BATTLE_RESOLVED`. Battles never overlap. After the result, battle
abilities may emit more `BATTLE_RESOLVED` events without `details` (e.g.
Harkonnen capturing a leader; only they and the loser learn its name).

| Event | `details` keys |
|---|---|
| `BATTLE_STARTED` | `attacker`, `defender` (faction names), `attacker_forces`, `defender_forces` (forces in the territory) |
| `BATTLE_PLANS_REVEALED` | for `attacker_` and `defender_`: `leader` (or `"Cheap Hero"`), `leader_power`, `weapon`, `defense` (`""` = none), `dial` (strength dialled) |
| `BATTLE_RESOLVED` | `outcome`: `normal`, `tie` (the attacker wins ties), `traitor`, `double_traitor`, `lasgun_shield`. With advanced combat (#123) `battle.dial` carries context `half_steps` (`"1"`: the answer is in half points) and `spice`; `BATTLE_PLANS_REVEALED` adds `attacker_spice` / `defender_spice`, and dials and `BATTLE_RESOLVED` values may end in `.5`. A player with no leader or Cheap Hero still fights, with an empty `*_leader` and no cards. `BATTLE_PLANS_REVEALED` adds `attacker_kwisatz_haderach` / `defender_kwisatz_haderach` = `"1"` when it joins a plan (#94); the `*_value` then includes its +2. `winner`, `loser` except for `double_traitor` / `lasgun_shield`. `normal` / `tie` add `attacker_value`, `defender_value`, `attacker_leader_killed`, `defender_leader_killed`. `traitor` adds `traitor` (the leader) and `reward` (spice) |

The visibility tag is the seam the multiplayer server uses to redact events.
v1 sites all emit `visibility: "public"`; private events will appear in
later PRs as hidden-information sites are converted.

## Versioning

Additive since v1: `open_reactions` (API "1.4", #157); paced sessions, `DUNE_BEAT` and `PHASE_STARTED` (API "1.3", #152); `players[].human` (API "1.1", #53); `players[].traitors_discarded`; event `details`,
the `BATTLE_PLANS_REVEALED` event and the decision `topic` (#56); the game
log events (#85).

`schema_version: 1` is fixed for the v1 surface. The next bump (`2`)
will land alongside any breaking change. All v1 readers should accept
unknown extra fields silently — that's how additive changes ship.

---

## Decision protocol (v2, PR 4b)

Interactive sessions (`dune_session_create_interactive`, or
`dune_session_create_seats` for a mix of human and AI seats) drive the
engine through a request/submit loop. The host calls `dune_session_step`
to advance until either a decision is needed or the game ends; on
`DUNE_PENDING` the host reads the request, decides, and submits a
response.

### Pending request (engine → host, via `dune_session_get_pending_decision`)

```jsonc
{
  "correlation_id": <uint>,
  "kind":           <string>,    // "yn" | "int" | "select"  (primitive only since PR 4c)
  "actor_index":    <int>,       // 0..5; -1 if not actor-specific
  "topic":          <string>,    // what is asked, for a dedicated UI; "" if none (see below)
  "context":        {<string>: <string>, ...},  // facts about the question, per topic (see below)
  "prompt":         <string>,
  "options":        [<string>, ...],   // populated for "select"
  "allow_none":     <bool>,            // for "select"; true means empty value is legal
  "allow_back":     <bool>,            // true: the value "<back>" goes back to the previous question
  "int_min":        <int>,             // for "int" (inclusive)
  "int_max":        <int>              // for "int" (inclusive)
}
```

Only primitive kinds since PR 4c. The engine drives multi-step flows
(deployment, movement) by emitting *sequences* of these primitives, so a
host only ever has to render and answer one simple decision at a time.
A typical deployment is select-territory → int-units → int-elite-split →
select-sector; a typical movement adds a source-sector pick at the start.

### Topics

`topic` names what a request asks, so a host can show a dedicated control
instead of a generic prompt. The `kind` and answer shape don't change.

| `topic` | `kind` | Asks |
|---|---|---|
| `setup.advisor` | select | Bene Gesserit with the advisors rule: the territory of their starting force |
| `setup.prediction_faction` / `setup.prediction_turn` | select / int | the Bene Gesserit prediction |
| `setup.traitor` | select | your traitor, from the leaders you drew |
| `battle.choose` | select | which of your battles to fight first |
| `battle.leader` | select | your leader; options are `"<name> (power:<n>)"`, or `"Cheap Hero (power:0)"`. Context `captured` (Harkonnen, only when there are any): the comma-separated names among them that are captured leaders |
| `battle.weapon` / `battle.defense` | select | a card for that slot; `allow_none` = you may play none |
| `battle.dial` | int | strength to dial, `0..int_max` |
| `battle.traitor` | yn | reveal the traitor leading the opposing forces. Harkonnen are also asked in their ally's battles (#107); then `context.ally` names the ally who wins |
| `battle.keep_card` | yn | the winner keeps a card it played (named in the prompt in quotes) |
| `battle.casualties` | int | how many elite forces survive |
| `battle.voice` / `battle.voice_command` | yn / select | Bene Gesserit Voice, also against their ally's opponent (#107). With the rule `voice_exact_card` the command is only "Must play" / "Must not play", followed by `battle.voice_card` |
| `battle.voice_card` | select | Rule `voice_exact_card`: the one card the Voice names (options = card names) |
| `battle.prescience` | select | Atreides prescience: which element to see, also in their ally's battles (#107; the answer is known by Atreides and the ally) |
| `bidding.bid` | int | your bid; `0` passes, anything else must beat `current_bid` (`int_max` = your spice plus what your ally and a backing Emperor let you use; you're only asked when you can raise). Context: `card_number`, `card_count`, `current_bid`, `high_bidder` (`""` = none yet), `still_in` (comma-separated factions), `spice` (your own), `ally_spice` (what your ally lets you use, #107), `backer_spice` (what the Emperor backs you with, #124), `hand`, `hand_limit`, `karama` (`"1"` = they hold a Karama, so `int_max` goes past their spice), and `card` (the card's name) only when Atreides is asked (prescience) |
| `bidding.karama` | yn | you won a card you can pay for (context `price`): play a Karama to take it without paying? A bid past your means plays it without asking |
| `nexus.break` | yn | break your alliance (context `ally`) |
| `nexus.propose` | select | propose an alliance: options are the factions without an ally; `allow_none` = don't |
| `nexus.accept` | yn | accept a proposed alliance (context `from`) |
| `battle.opponent` | select | Battle: the aggressor shares a territory (context `territory`) with several opponents and picks whom to fight first (options = faction names) |
| `setup.fremen_forces` | int | Fremen starting forces for one sietch (context `territory`, `remaining`, `territories` = the three, `|`-separated, `total`, `fedaykin` = Fedaykin to place). Asked for the first two; the third takes the rest |
| `setup.fremen_fedaykin` | int | How many of the forces just placed (context `territory`, `forces`) are Fedaykin |
| `spice.worm_destination` | select | Fremen advanced advantage: another Shai-Hulud in the same Spice Blow; the sand territory it strikes (options = territory names) |
| `setup.traitor_redraw` | yn | House rule (#124): the Harkonnen drew 2+ of their own leaders as traitors (context `own`); put all 4 back and draw again? |
| `battle.spice` | int | Advanced combat (#123), before the dial: spice in the battle plan, 0..min(spice, forces) (context `territory`, `forces`, `spice`). Each spice makes one force count fully, the others count half; paid win or lose, except by a winner whose traitor decided the battle. Not asked of the Fremen |
| `battle.leader` (house rule) | select | With `leaderless_by_choice` (#124) the options end with `No leader (and no cards)` |
| `battle.kwisatz_haderach` | yn | Atreides with the Kwisatz Haderach rule (#94): send it with the chosen leader (context `leader`, `territory`): +2, and that leader can't turn traitor |
| `revival.leader` | select | Revival: a player with no leader left to fight picks one dead leader to revive for its strength in spice (options = affordable leader names, plus `Kwisatz Haderach` if it was killed, then `Don't revive a leader`; context `spice`) |
| `revival.forces` | int | Revival: how many forces to revive for spice, on top of the free ones (context `free`, `cost_each`, `spice`). Asked only when some can be bought |
| `ally.free_revival` | yn | Fremen: let the ally (context `ally`) revive up to 3 forces free this turn |
| `ally.revival` | int | Emperor: how many extra forces of the ally (context `ally`, `cost_each`) to pay to revive, 0..3 |
| `ally.worm_protect` | yn | Fremen: protect the ally's forces (context `ally`, `territory`) from the worm |
| `ally.support` | int | at the start of Bidding and of Ship and Move: how much of your spice your ally (context `ally`) may use this phase for `purpose` (`bids` / `shipments`), 0..your spice |
| `ally.share` | yn | in place of `ally.support`, for the Emperor (`bids`) and the Guild (`shipments`): let the ally pay with all your spice this phase; it comes straight back to you |
| `ally.gift` | int | Emperor, once a turn at the start of Bidding: spice to give the ally (context `ally`), 0..your spice |
| `storm.weather_move` | int | Weather Control: how many sectors the storm moves |
| `storm.family_atomics` | yn | a holder of Family Atomics who can reach the Shield Wall, once the storm's move is known (after Weather Control) and before it moves. Context: `from`, `to` (sectors), `move` |
| `harkonnen.kill_captured` | yn | Harkonnen, after a won battle: kill the leader just captured (context `leader`, `from`) for 2 spice, instead of keeping it to fight with once |
| `deal.spice_to` / `deal.spice_amount` | select / int | House rule `spice_gifts` (#124), as Bidding starts: whom to give spice (`Nobody` or a faction), and how much (context `player`) |
| `deal.card` / `deal.partner` / `deal.for` / `deal.price` | select / select / select / int | House rule `card_trading` (#124), as Bidding starts: the card to offer (`No trade` ends), to whom, for `Spice` or `One of their cards`, and the price. Context `card`, `player` |
| `deal.accept` / `deal.swap` / `deal.confirm` | yn / select / yn | Answers to an offer: buy `card` from `player` for `price`; pick the card to give back (`No trade` refuses); the seller agrees to get `for_card` |
| `emperor.back_bids` / `emperor.back_amount` | select / int | House rule `emperor_backs_bids` (#124), as Bidding starts: the non-ally whose bids the Emperor backs (or `Nobody`), and with how much spice |
| `ship.free_force` | yn | Bene Gesserit, when another faction ships from off-planet: send 1 force free to `territory` (the Polar Sink; with the advisors rule, an advisor to the same territory) |
| `truthtrance.player` / `truthtrance.question` / `truthtrance.detail` | select / select / select or int | A holder of Truthtrance, as Bidding and Ship and Move start and before the plans of their (or their ally's) battles: whom to ask (`Not now` keeps the card), which question (context `player`), and its card, leader, amount of spice, faction or turn (context `player`, `question`). The `TREACHERY_CARD_PLAYED` event carries `player`, `question`, `answer` (`yes` / `no`) |
| `ship.type` | select | Spacing Guild: normal shipment, cross-ship or back to reserves. The Guild's ally gets the first two (#107) |
| `ship.from` / `ship.to` | select | territory to ship from (Guild) / to. Options are territory names. `ship.to` context: `forces` (in reserve), `spice` (yours plus your ally's offer). Only territories where one force is affordable are offered |
| `ship.karama` | yn | after `ship.to`, when you hold a Karama: play it to ship at the Guild's price (context `territory`) |
| `ship.count` | int | forces to ship; `int_max` is capped by your spice (plus your ally's offer). Context: `territory`, `spice` |
| `ship.from_sector` / `ship.sector` / `move.from_sector` / `move.sector` | select | a sector; options start `"Sector <n>"`. Context: `territory` |
| `move.from` / `move.to` | select | territory to move from / to. Context: `range` (move.from), `from` and `forces` (move.to) |
| `move.count` | int | forces to move. Context: `from`, `to` |
| `move.advisors` | yn | Bene Gesserit advisors moving where they may be either: stay advisors (context `territory`) |
| `elite.count` | int | how many of the forces shipped or moved are elite |

**Chances to react (#157).** A question that offers a card play carries context `react`,
`card` and `action` (what is about to happen, as a sentence: "Atreides will use
prescience"). A host may give it a time limit; running out means "no" (`"n"`, or `""`).

| `react` | Meaning |
|---|---|
| `"1"` | the actor holds `card`: play it? (yn). Topics `react.karama_block`, `react.stop_shipment`, `react.weather_control`, `storm.family_atomics`, `react.hajr`, `react.revival`, `react.sandworm`, `react.hand_swap` |
| `"table"` | `react.window` (select, `actor_index` -1, `allow_none`): with `create_config`'s `open_reactions`, the whole table is asked who reacts, at every moment where someone could, whether or not anyone holds a card. Options: faction names |
| `"asked"` | the follow-up for who reacted, without a time limit: the yn above, or `react.nothing` (they hold no card for it) |

**The battle plan sheet (#153).** The first question of a battle plan (whichever of
`battle.leader`, `battle.kwisatz_haderach`, `battle.weapon`, `battle.defense`,
`battle.spice`, `battle.dial` comes first) carries context `plan`: a JSON object, as a
string, with all that player may choose. A UI can show the whole plan at once and answer
the questions that follow from it; they come without `plan`. Questions with only one
possible answer are skipped, as before.

| Key | Meaning |
|---|---|
| `asks` | `"plan"`, or the one part committed first for Atreides prescience: `"leader"`, `"weapon"`, `"defense"`, `"dial"` (then a second sheet follows for the rest) |
| `territory`, `forces`, `spice` | where, your forces there, your spice |
| `voice` | the Voice's order to you as a sentence, or `""` |
| `locked` | parts already committed: `leader` `{name, power}`, `weapon`, `defense` (card or `""`), `dial` (half points) with `spice` |
| `leaders` | `{option, name, power, captured, blocked}`; `option` is the answer to `battle.leader`, `blocked` the reason or `""`. Name `""` = fight without a leader (house rule). Empty = nobody left: no leader and no cards |
| `cards` | one per card in hand: `{name, weapon, defense, weapon_blocked, defense_blocked}` (the slots it fits, and why it may not go there) |
| `weapon_none`, `defense_none` | whether the slot may stay empty |
| `must_play` | when not empty, one of these cards must be in either slot (the Voice: play a worthless card) |
| `kwisatz_haderach` | it may join this plan |
| `dials` | one entry per amount of spice (index 0 = none): `{max, step}` in half points |

**The shipping and moving sheets (#154).** In the same way, the first question of a
shipment (`ship.type`, or `ship.to` when the kind isn't asked) and of a move
(`move.from`) carries context `plan`. Costs are lists: index n is the cost of n forces,
and the list ends at the most the player can pay for.

| Key | Meaning |
|---|---|
| `kind` | `"ship"` or `"move"` |
| `sources` | stacks that may be chosen: `{territory, sector, option, normal, elite}`; `option` answers `*.from_sector`. Moves add `to` (territories in reach) and `advisors` (the stack is advisors). For shipments: the Guild's other kinds only |
| `targets` | destinations: `{name, sectors}`, each sector `{sector, option, in_storm}` (empty for the Polar Sink). Shipments add `costs`, and `karama_costs` when `karama` is true; moves add `advisor_choice` (`move.advisors` may be asked) |
| `modes` | `{mode, option}` with mode `"reserves"`, `"cross"`, `"return"`; `option` answers `ship.type`. Empty when it isn't asked |
| `cross_targets`, `return_costs` | destinations of a cross-shipment (the origin itself is not allowed); costs of shipping back |
| `reserves`, `spice`, `own_spice`, `karama` | `{normal, elite}`; what may be spent, the player's own part of it; whether a Karama makes it cheaper |
| `range`, `second` | moves: territories in range; the second move, with Hajr |

**Back (#103).** Shipping, moving, Truthtrance and deals (`deal.*`, for the player making the offer) are chains of questions (where, how
many, elite, which sector). Every question after the first has
`allow_back: true`: submitting the value `"<back>"` re-asks the previous
question of the chain, so a misclick never commits an action. The first
question never allows it.

`context` is always present (possibly empty); every value is a string. A
host can put a question whose options are territory names, or a sector
question (with `context.territory`), on its board.

### Submit response (host → engine, via `dune_session_submit_decision`)

```jsonc
{
  "value":           <string>,         // becomes DecisionResponse.payload_json verbatim
  "correlation_id":  <uint>            // optional; echoed back from the request if set
}
```

The `value` string is stuffed into `DecisionResponse.payload_json` without
any further interpretation by the FFI layer. The engine's existing
parsing consumes `payload_json` directly, so the same string shape that
the TtyAdapter writes on the CLI side flows through here unchanged.

### Per-kind value shapes

| `kind`   | `value` shape                                                                                                |
|----------|--------------------------------------------------------------------------------------------------------------|
| `yn`     | `"y"` or `"n"`                                                                                               |
| `int`    | decimal integer as string, e.g. `"5"`. Must satisfy `int_min ≤ value ≤ int_max`.                             |
| `select` | one of the strings in `options[]`, or `""` if `allow_none: true` (the engine treats empty value as a skip).  |

### Return-code matrix

| Function                            | Idle         | Running        | AwaitingDecision | Done       | Error             |
|-------------------------------------|--------------|----------------|------------------|------------|-------------------|
| `dune_session_step`                 | spawn worker; wait | wait    | `DUNE_ERR_STATE` | `DUNE_DONE`| `DUNE_ERR_INTERNAL` |
| `dune_session_get_pending_decision` | `DUNE_ERR_STATE` | `DUNE_ERR_STATE` | `DUNE_OK`    | `DUNE_ERR_STATE` | `DUNE_ERR_STATE` |
| `dune_session_submit_decision`      | `DUNE_ERR_STATE` | `DUNE_ERR_STATE` | wait → state | `DUNE_ERR_STATE` | `DUNE_ERR_STATE` |
| `dune_session_run_to_end`           | `DUNE_ERR_STATE` (interactive sessions reject) | — | — | — | — |

AI-mode sessions (`dune_session_create`) reject all v2 symbols with
`DUNE_ERR_STATE`. Interactive sessions reject `dune_session_run_to_end`
the same way.

### Cancellation

`dune_session_destroy` is always safe to call. On an interactive session
with the worker mid-decision: the FFI sets a cancel flag, notifies the
condvar, and joins. `FFIAsyncAdapter::requestDecision` wakes, sees the
flag, throws `SessionCancelled` inside the worker thread; the worker's
outer `try` catches it and exits. No detach, no leak.
