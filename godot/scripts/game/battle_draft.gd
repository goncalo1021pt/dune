extends RefCounted

# A battle plan while it is being made (#153). The engine's first question of
# a plan carries the plan sheet (context "plan", see snapshot_schema.md):
# the leaders, the cards and what the Voice forbids, the dial for each amount
# of spice, and the part Atreides prescience already made you commit. The
# draft holds your choices until you submit, then answers every question of
# the plan from them.

var sheet: Dictionary = {}
## The chosen leader (an entry of sheet.leaders, or {name, power}); {} = not chosen.
var leader: Dictionary = {}
## Card per slot; null = not chosen, "" = none on purpose.
var cards := {"weapon": null, "defense": null}
var spice := 0
## Strength dialled, in half points; -1 = not dialled.
var dial := -1
var kwisatz_haderach := false

## Takes a new sheet, keeping the choices that are still legal.
func load_sheet(s: Dictionary) -> void:
	sheet = s
	var locked := _locked()
	if locked.has("leader"):
		leader = locked.leader
	elif leaders().is_empty():
		leader = {"name": "", "power": 0}   # nobody left: no leader, no cards
	else:
		var open := leaders().filter(func(l): return str(l.blocked).is_empty())
		var known := open.filter(func(l): return l.name == leader.get("name"))
		leader = known[0] if not known.is_empty() else (open[0] if open.size() == 1 else {})
	for slot in cards:
		if locked.has(slot):
			cards[slot] = str(locked[slot])
	for slot in cards:
		if not is_locked(slot) and cards[slot] != null and cards[slot] != "" and not card_problem(slot, cards[slot]).is_empty():
			cards[slot] = null
	if locked.has("dial"):
		spice = int(locked.spice)
		dial = int(locked.dial)
	else:
		set_spice(spice)
	if not can_send_kwisatz_haderach():
		kwisatz_haderach = false

func _locked() -> Dictionary:
	return sheet.get("locked", {})

## "plan", or the one part being committed first for Atreides.
func asks() -> String:
	return str(sheet.get("asks", "plan"))

func is_locked(slot: String) -> bool:
	return _locked().has(slot)

func leaders() -> Array:
	return sheet.get("leaders", [])

## No leader and no Cheap Hero: no cards either.
func cards_closed() -> bool:
	return not leader.is_empty() and str(leader.name).is_empty()

func can_send_kwisatz_haderach() -> bool:
	return bool(sheet.get("kwisatz_haderach", false)) and not cards_closed()

# --- Leader and cards ---

func choose_leader(entry: Dictionary) -> void:
	if is_locked("leader") or not str(entry.get("blocked", "")).is_empty():
		return
	leader = entry
	if not can_send_kwisatz_haderach():
		kwisatz_haderach = false

## The cards that fit a slot: sheet entries, one per card in hand.
func cards_for(slot: String) -> Array:
	return sheet.get("cards", []).filter(func(c): return bool(c[slot]))

static func other_slot(slot: String) -> String:
	return "defense" if slot == "weapon" else "weapon"

## Why a card can't go in a slot; "" when it can (also when it would move
## there from the other slot).
func card_problem(slot: String, card: String) -> String:
	var fits := cards_for(slot).filter(func(c): return c.name == card)
	if fits.is_empty():
		return "It isn't a %s" % slot
	var other := other_slot(slot)
	if is_locked(other) and cards[other] == card and _copies(card) < 2:
		return "Already committed as your %s" % other
	return str(fits[0][slot + "_blocked"])

func _copies(card: String) -> int:
	return sheet.get("cards", []).filter(func(c): return c.name == card).size()

## Puts a card in a slot ("" = none). A card already in the other slot moves
## over, and the one it replaces takes its place when it may.
func choose_card(slot: String, card: String) -> void:
	if is_locked(slot) or (not card.is_empty() and not card_problem(slot, card).is_empty()):
		return
	var other := other_slot(slot)
	var before: Variant = cards[slot]
	cards[slot] = card
	if not card.is_empty() and cards[other] == card and _copies(card) < 2:
		var swaps: bool = before != null and before != "" and before != card and card_problem(other, before).is_empty()
		cards[other] = before if swaps else null

# --- Spice and dial ---

func spice_max() -> int:
	return maxi(0, sheet.get("dials", []).size() - 1)

func _dial_entry() -> Dictionary:
	var dials: Array = sheet.get("dials", [])
	return dials[spice] if spice < dials.size() else {"max": 0, "step": 2}

func dial_max() -> int:
	return int(_dial_entry().max)

func dial_step() -> int:
	return int(_dial_entry().step)

## Changes the spice; the dial stays legal, and a full dial stays full.
func set_spice(v: int) -> void:
	var was_full := dial > 0 and dial == dial_max()
	spice = clampi(v, 0, spice_max())
	if dial >= 0:
		set_dial(dial_max() if was_full else dial)

func set_dial(half_points: int) -> void:
	var step := dial_step()
	dial = clampi(half_points, 0, dial_max()) / step * step

# --- The whole plan ---

func is_set(slot: String) -> bool:
	match slot:
		"leader":
			return not leader.is_empty()
		"dial":
			return dial >= 0
	return cards[slot] != null or cards_closed()

## Why the plan can't be submitted yet; "" when it can.
func problem() -> String:
	var all := asks() == "plan"
	if (all or asks() == "leader") and leader.is_empty():
		return "Choose a leader"
	if not (all and cards_closed()):
		for slot in ["weapon", "defense"]:
			if (all or asks() == slot) and _card(slot).is_empty() and not bool(sheet.get(slot + "_none", true)):
				return str(sheet.get("voice", ""))
		var must: Array = sheet.get("must_play", [])
		if all and not must.is_empty() and not must.has(_card("weapon")) and not must.has(_card("defense")):
			return str(sheet.get("voice", ""))
	if (all or asks() == "dial") and dial < 0:
		return "Dial your strength"
	return ""

func _card(slot: String) -> String:
	return str(cards[slot]) if cards[slot] != null else ""

## The first legal plan: first leader and cards, full dial, no spice (tests).
func fill_default() -> void:
	for l in leaders():
		if leader.is_empty():
			choose_leader(l)
	var must: Array = sheet.get("must_play", [])
	if asks() == "plan" and not must.is_empty() and not cards_closed():
		choose_card("defense" if is_locked("weapon") else "weapon", str(must[0]))
	for slot in ["weapon", "defense"]:
		for c in cards_for(slot):
			if cards[slot] == null and cards[other_slot(slot)] != c.name:
				choose_card(slot, str(c.name))
	if dial < 0:
		set_dial(dial_max())

## What the battle screen shows: only what is chosen has a key.
func plan() -> Dictionary:
	var out := {"kwisatz_haderach": kwisatz_haderach, "spice": spice}
	if not leader.is_empty():
		out["leader"] = str(leader.name)
		out["leader_power"] = int(leader.power)
	for slot in cards:
		if cards_closed():
			out[slot] = ""
		elif cards[slot] != null:
			out[slot] = cards[slot]
	if dial >= 0:
		out["dial"] = dial / 2.0
	return out

## The answer to one of the engine's questions about this plan.
func answer(req: Dictionary) -> String:
	match str(req.get("topic", "")):
		"battle.leader":
			return str(leader.get("option", ""))
		"battle.weapon":
			return _card("weapon")
		"battle.defense":
			return _card("defense")
		"battle.kwisatz_haderach":
			return "y" if kwisatz_haderach else "n"
		"battle.spice":
			return str(spice)
		"battle.dial":
			var half := str(req.get("context", {}).get("half_steps", "0")) == "1"
			return str(dial if half else dial / 2)
	return ""
