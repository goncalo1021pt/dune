extends RefCounted

# A shipment or a move while it is being planned (#154). The engine's first
# question carries the sheet (context "plan", see snapshot_schema.md): where
# forces may come from and go, what each number of them costs, the sectors.
# The draft holds your choices, in any order, until you confirm; then it
# answers every question of that shipment or move.

const RESERVES := "reserves"   # from your reserves to the board
const CROSS := "cross"         # the Guild: from one territory to another
const RETURN := "return"       # the Guild: back to reserves
const MOVE := "move"

var sheet: Dictionary = {}
var mode := RESERVES
var source: Dictionary = {}    # an entry of sheet.sources; {} = not chosen
var target: Dictionary = {}    # an entry of the mode's targets; {} = not chosen
var sector: Dictionary = {}    # an entry of target.sectors; {} = none to choose
var total := 0
var elite := 0
var karama := false
var stay_advisors := true

func load_sheet(s: Dictionary) -> void:
	sheet = s
	if str(s.get("kind", "")) == MOVE:
		set_mode(MOVE)
		return
	var open := modes().filter(func(m): return mode_open(m.mode))
	set_mode(str(open[0].mode) if not open.is_empty() else RESERVES)

## The Guild's kinds of shipment; empty for everyone else.
func modes() -> Array:
	return sheet.get("modes", [])

func mode_open(m: String) -> bool:
	match m:
		RESERVES:
			return not sheet.get("targets", []).is_empty()
		CROSS:
			return not sheet.get("sources", []).is_empty() and not sheet.get("cross_targets", []).is_empty()
		RETURN:
			return not sheet.get("sources", []).is_empty() and sheet.get("return_costs", []).size() > 1
	return true

func set_mode(m: String) -> void:
	mode = m
	source = {}
	target = {}
	sector = {}
	total = 0
	elite = 0
	karama = false

func needs_source() -> bool:
	return mode != RESERVES

func needs_target() -> bool:
	return mode != RETURN

# --- Places ---

## The stacks that may be chosen; with a destination already chosen, only
## those that can go there.
func sources() -> Array:
	var all: Array = sheet.get("sources", []) if needs_source() else []
	if target.is_empty() or not source.is_empty():
		return all
	return all.filter(func(s): return _fits(s, target))

## The destinations that may be chosen; once you chose a stack, those it can reach.
func targets() -> Array:
	var all: Array = []
	match mode:
		RETURN:
			return []
		CROSS:
			all = sheet.get("cross_targets", [])
		_:
			all = sheet.get("targets", [])
	return all if source.is_empty() else all.filter(func(t): return _fits(source, t))

func _fits(s: Dictionary, t: Dictionary) -> bool:
	return s.to.has(t.name) if mode == MOVE else s.territory != t.name

## Chooses a stack: all of it, until you say fewer.
func choose_source(s: Dictionary) -> void:
	source = s
	if not target.is_empty() and not _fits(s, target):
		target = {}
		sector = {}
	set_total(max_total())

## Chooses a destination, in its first sector out of the storm.
func choose_target(t: Dictionary) -> void:
	target = t
	sector = {}
	for s in t.sectors:
		if sector.is_empty() or (bool(sector.in_storm) and not bool(s.in_storm)):
			sector = s
	set_total(maxi(total, 1))

func choose_sector(number: int) -> void:
	for s in target.get("sectors", []):
		if int(s.sector) == number:
			sector = s

func clear_places() -> void:
	set_mode(mode)

# --- Forces and cost ---

func available() -> Dictionary:
	if mode == RESERVES:
		return sheet.get("reserves", {"normal": 0, "elite": 0})
	return source if not source.is_empty() else {"normal": 0, "elite": 0}

## Cost per number of forces; empty when it costs nothing or isn't known yet.
func _costs() -> Array:
	match mode:
		RESERVES:
			return target.get("karama_costs" if karama else "costs", [])
		CROSS:
			return target.get("costs", [])
		RETURN:
			return sheet.get("return_costs", [])
	return []

func max_total() -> int:
	var have := available()
	var n := int(have.normal) + int(have.elite)
	var costs := _costs()
	return n if costs.is_empty() else mini(n, costs.size() - 1)

func set_total(n: int) -> void:
	total = clampi(n, 0, max_total())
	set_elite(elite)

func elite_min() -> int:
	return maxi(0, total - int(available().normal))

func elite_max() -> int:
	return mini(total, int(available().elite))

func set_elite(n: int) -> void:
	elite = clampi(n, elite_min(), elite_max())

func cost() -> int:
	var costs := _costs()
	return int(costs[total]) if total < costs.size() else 0

func can_karama() -> bool:
	return mode == RESERVES and bool(sheet.get("karama", false))

func set_karama(on: bool) -> void:
	karama = on and can_karama()
	set_total(total)

## Advisors entering this territory may stay advisors or fight.
func advisor_choice() -> bool:
	return mode == MOVE and bool(source.get("advisors", false)) and bool(target.get("advisor_choice", false))

# --- The whole plan ---

## Why it can't be confirmed yet; "" when it can.
func problem() -> String:
	if not mode_open(mode):
		return "You can't ship anywhere"
	if needs_source() and source.is_empty():
		return "Choose the forces to %s" % ("move" if mode == MOVE else "ship")
	if needs_target() and target.is_empty():
		return "Choose where to"
	if max_total() == 0:
		return "Too expensive without the Karama" if can_karama() else "Too expensive"
	if total == 0:
		return "Choose how many forces"
	return ""

## The first legal plan: first places, as many forces as possible (tests).
func fill_default() -> void:
	if needs_source() and source.is_empty() and not sources().is_empty():
		choose_source(sources()[0])
	if needs_target() and target.is_empty() and not targets().is_empty():
		choose_target(targets()[0])
	if max_total() == 0 and can_karama():
		set_karama(true)
	if total <= 1:
		set_total(max_total())

## The answer to one of the engine's questions about this shipment or move.
func answer(req: Dictionary) -> String:
	match str(req.get("topic", "")):
		"ship.type":
			for m in modes():
				if m.mode == mode:
					return str(m.option)
		"ship.from", "move.from":
			return str(source.territory)
		"ship.from_sector", "move.from_sector":
			return str(source.option)
		"ship.to", "move.to":
			return str(target.name)
		"ship.sector", "move.sector":
			return str(sector.option)
		"ship.count", "move.count":
			return str(total)
		"ship.elite", "elite.count":
			return str(elite)
		"ship.karama":
			return "y" if karama else "n"
		"move.advisors":
			return "y" if stay_advisors else "n"
	return ""
