extends Control

# Game screen: the board, the decision panel, the game state and the log.
# Opened by Game Setup with
#   Router.go("game", {"seed": int, "players": int,
#                      "factions": [name, ...] (seat order; default the first
#                      `players`), "mode": "play" | "hotseat" | "watch",
#                      "faction": int (your seat), "rules": {<rule key>: value}})
#
# The session is created with create_config (session_config(), #122):
#   play     you play `faction`, the AI plays the rest (human_mask, #53):
#            step -> get_pending_decision -> submit, asked only for your seat
#   hotseat  every seat is human
#   watch    the AI plays every seat
#
# The session is paced (#152): the engine stops after every event, and this
# screen shows that moment (board, log, caption over the board) for as long as
# scripts/game/pacing.gd says before letting it go on. Headless runs (tests)
# are unpaced unless the config says "paced": the engine runs straight to the
# next question, and watch mode to the end in one call.
#
# Battles involving a human seat open the battle screen (battle_view.gd) over
# the board: battle events feed it, and questions with a battle topic are
# answered there instead of in the side panel.
#
# Esc / the Menu button opens the pause overlay. When the game ends a
# banner offers "See results", which routes to the results screen.
# Leaving the screen (quit, results) destroys the engine session.

const BoardArt := preload("res://scripts/ui/board_art.gd")
const DuneSkin := preload("res://scripts/dune_skin.gd")
const BoardHighlights := preload("res://scripts/board_highlights.gd")

const DEFAULT_CONFIG := {"seed": 42, "players": 6, "factions": [], "mode": "play", "faction": 0, "preview": false, "rules": {}}
const CardArt := preload("res://scripts/ui/card_art.gd")
const FactionInfo := preload("res://scripts/game/faction_info.gd")
const NameLinks := preload("res://scripts/ui/name_links.gd")
const Pacing := preload("res://scripts/game/pacing.gd")
const PaceBar := preload("res://scenes/game/pace_bar.gd")
const MomentView := preload("res://scenes/game/moment_view.gd")
const PhaseStage := preload("res://scenes/game/phase_stage.gd")
const GameRules := preload("res://scripts/game/game_rules.gd")
const FACTIONS := ["Atreides", "Harkonnen", "Fremen", "Emperor", "Spacing Guild", "Bene Gesserit"]
const LOG_LINES := 2000   # a whole 10-turn game, so you can scroll back to the start
## Events the battle screen follows.
const BATTLE_EVENTS := ["BATTLE_STARTED", "BATTLE_PLANS_REVEALED", "TRAITOR_REVEALED", "BATTLE_RESOLVED"]

var config: Dictionary = DEFAULT_CONFIG.duplicate()

var _session: DuneSession = null
var _running := false
var _stop_requested := false
var _snapshot: Dictionary = {}
var _game_end: Dictionary = {}     # from the GAME_ENDED event: {winner, message, turn}
var _log_lines: Array[String] = []
var _battle_events: Array = []     # drained but not yet shown on the battle screen
var _sector_options: Dictionary = {}   # sector number -> option, for a sector question on the board
var decisions_made := 0
## What just happened, drawn over the board (#72).
var highlights: Control = null
## The game's clock and its buttons, and what is happening now (#152).
var pace: PaceBar = null
var moment: MomentView = null
var _phase_title := ""
## Setup, storm, Spice Blow and charity on the table (#155).
var stage: PhaseStage = null
var _setup_shown := false
## The decision currently (or last) asked: tests check whose it was.
var last_request: Dictionary = {}

@onready var map_view = $Layout/MapArea/MapColumn/Map
@onready var faction_panel = $Layout/MapArea/MapColumn/Faction
@onready var battle_view = $Layout/MapArea/Battle
@onready var traitor_pick = $Layout/MapArea/TraitorPick
@onready var bidding_view = $Layout/MapArea/Bidding
@onready var decision_panel = $Layout/Side/Box/Decision
## The Fremen's starting forces on one screen (built in _ready).
var fremen_setup: Control = null
## Shipping and moving on one screen (#154, built in _ready).
var ship_move: Control = null
## Chances to react with a card, with a countdown (#157, built in _ready).
var react: Control = null
@onready var _turn_label: Label = $Layout/Side/Box/Header/Turn
@onready var _detail_label: Label = $Layout/Side/Box/Detail
@onready var _status_label: Label = $Layout/Side/Box/Status
@onready var _spice_grid: GridContainer = $Layout/Side/Box/Spice
@onready var _log: RichTextLabel = $Layout/Side/Box/Log
@onready var _menu_button: Button = $Layout/Side/Box/Header/Menu
@onready var _game_over: Control = $Layout/Side/Box/GameOver
@onready var _game_over_label: Label = $Layout/Side/Box/GameOver/Box/Text
@onready var _results_button: Button = $Layout/Side/Box/GameOver/Box/Results
@onready var pause = $Pause

func on_route(params: Dictionary) -> void:
	config = DEFAULT_CONFIG.duplicate()
	config.merge(params, true)

func _ready() -> void:
	fremen_setup = load("res://scenes/game/fremen_setup.gd").new()
	fremen_setup.name = "FremenSetup"
	pace = PaceBar.new()
	pace.name = "Pace"
	_status_label.add_sibling(pace)
	pace.set_watching(str(config.mode) == "watch")
	pace.visible = is_paced()
	stage = PhaseStage.new()
	stage.name = "Stage"
	stage.you = your_faction()
	$Layout/MapArea.add_child(stage)
	moment = MomentView.new()
	moment.name = "Moment"
	$Layout/MapArea.add_child(moment)
	decision_panel.add_sibling(fremen_setup)
	ship_move = load("res://scenes/game/ship_move_panel.gd").new()
	ship_move.name = "ShipMove"
	decision_panel.add_sibling(ship_move)
	react = load("res://scenes/game/react_panel.gd").new()
	react.name = "React"
	react.held = func(): return pace.held
	decision_panel.add_sibling(react)
	_menu_button.pressed.connect(pause.open)
	map_view.territory_clicked.connect(_on_board_territory)
	map_view.sector_clicked.connect(_on_board_sector)
	map_view.back_requested.connect(_on_board_back)
	map_view.territory_right_clicked.connect(_on_board_territory_right)
	fremen_setup.plan_changed.connect(_show_snapshot)
	ship_move.plan_changed.connect(_show_ship_move_plan)
	highlights = BoardHighlights.new()
	highlights.name = "Highlights"
	highlights.map = map_view
	map_view.add_child(highlights)
	# In the log, a click on a card or leader name opens it (#98); anywhere
	# else on a line about a territory, the territory lights up.
	NameLinks.watch(_log)
	_log.meta_clicked.connect(func(meta):
		if NameLinks.target_of(meta).is_empty():
			highlights.flash(str(meta).uri_decode()))
	pause.quit_requested.connect(quit_to_menu)
	_results_button.pressed.connect(show_results)
	_game_over.visible = false
	battle_view.you = your_faction()
	bidding_view.you = your_faction()
	bidding_view.keep_open = is_paced()
	Inspector.faction_source = faction_info
	_apply_skin()
	Settings.setting_changed.connect(func(section, key, _v):
		if section == "ui" and key == "skin":
			_apply_skin()
		elif section == "ui" and key == "show_opponent_counts":
			_fill_spice(_snapshot.get("players", [])))
	_turn_label.text = "Starting…"
	if config.preview:
		# Layout checks: no engine session; show worst-case content (a full
		# Harkonnen panel and a 30-option question).
		faction_panel.show_player(faction_panel.sample_player(), map_view._skin)
		if is_paced():
			moment.show_caption("Bene Gesserit ship 12 forces from Habbanya Ridge Flat to Sietch Tabr for 24 spice, with a Karama for the Guild's price",
				"Bene Gesserit", map_view._skin)
		if config.get("preview_traitor", false):
			traitor_pick.faction_names = FACTIONS
			traitor_pick.show_decision({"topic": "setup.traitor", "kind": "select", "actor_index": 0,
				"options": ["Captain Iakin Nefud", "Wellington Yueh", "Count Hasimir Fenring", "Master Bewt"]})
		if config.get("preview_bidding", false):
			bidding_view.show_sample()
		if config.get("preview_battle", false):
			battle_view.faction_names = FACTIONS
			battle_view.show_sample()
		if config.get("preview_setup", false):
			moment.clear()
			stage.show_sample()
		if config.get("preview_react", false):
			react.show_sample()
			return
		if config.get("preview_ship", false):
			ship_move.faction_names = ["Spacing Guild"]
			ship_move.on_board = true
			ship_move.show_sample()
			return
		var options := []
		for i in 30:
			options.append("Option %d with a longish territory name" % i)
		decision_panel.show_decision({"kind": "select", "actor_index": 1,
			"prompt": "Choose destination territory (a long prompt that has to wrap onto a second line):",
			"options": options, "allow_none": true, "allow_back": true})
		return
	if config.mode == "watch" and not is_paced():
		_run_ai.call_deferred()
	else:
		_run_interactive.call_deferred()

# Router hook: Esc pauses / resumes / closes settings; never leaves directly.
func on_back_requested() -> bool:
	pause.handle_back()
	return true

func _exit_tree() -> void:
	if Inspector.faction_source.get_object() == self:
		Inspector.faction_source = Callable()
	_stop_requested = true
	if get_tree() != null and get_tree().paused:
		get_tree().paused = false
	_destroy_session()

func is_running() -> bool:
	return _running

## What is waiting for the player right now: the battle screen (a question
## or a result to Continue from), the traitor choice, or the side panel's
## decision. null while the engine or the AI is busy.
func asking() -> Control:
	if react != null and react.is_asking():
		return react
	if battle_view.is_open() and battle_view.primary != null:
		return battle_view
	if traitor_pick.visible:
		return traitor_pick
	if fremen_setup != null and fremen_setup.visible:
		return fremen_setup
	if ship_move != null and ship_move.visible:
		return ship_move
	if bidding_view.is_asking():
		return bidding_view
	if decision_panel.visible:
		return decision_panel
	return null

## Answers what asking() shows with its first / main choice (used by tests).
func answer_default() -> void:
	var c := asking()
	if c == null:
		return
	if c.has_method("press_primary"):
		c.press_primary()
		return
	var buttons := c.find_children("*", "Button", true, false)
	for b in buttons:
		if b.is_visible_in_tree() and not b.disabled:
			b.pressed.emit()
			return

func is_game_over() -> bool:
	return _game_over.visible

func quit_to_menu() -> void:
	_stop_requested = true
	get_tree().paused = false
	_destroy_session()
	Router.go("main_menu", {}, false)

func show_results() -> void:
	Router.go("results", results_params(), false)

## What the results screen gets.
## Your faction's name in "play" mode, "" otherwise.
func your_faction() -> String:
	if str(config.mode) != "play":
		return ""
	var i := int(config.faction)
	var seats := seat_factions()
	return seats[i] if i >= 0 and i < seats.size() else ""

## The faction of each seat: config.factions, or the first `players`
## factions when it's not given.
func seat_factions() -> Array:
	var given: Array = config.get("factions", [])
	return given if not given.is_empty() else FACTIONS.slice(0, int(config.players))

func results_params() -> Dictionary:
	var game: Dictionary = _snapshot.get("game", {})
	var spice := []
	for p in _snapshot.get("players", []):
		spice.append({"faction": str(p.get("faction_name", "?")), "spice": int(p.get("spice", 0))})
	return {
		"winner": str(_game_end.get("winner", "")),
		"winners": _game_end.get("winners", []),
		"message": str(_game_end.get("message", "")),
		"turns": int(game.get("turn", 0)),
		"spice": spice,
		"seed": int(config.seed),
		"players": int(config.players),
		"mode": str(config.mode),
		"faction": int(config.faction),
		"factions": seat_factions(),
		"rules": config.get("rules", {}),
		"you": your_faction(),
	}

# --- Running the engine ---

## Whether the engine stops after every event so each can be shown (#152).
func is_paced() -> bool:
	return bool(config.get("paced", DisplayServer.get_name() != "headless"))

## What the engine session is created with (DuneSession.create_config):
## watch runs to the end; play makes only your seat human (the AI plays the
## others inside step/submit); hot-seat makes every seat human.
func session_config() -> Dictionary:
	var c := {"seed": int(config.seed), "players": int(config.players),
		"interactive": str(config.mode) != "watch" or is_paced(), "paced": is_paced(), "rules": config.get("rules", {}),
		"factions": seat_factions()}
	if str(config.mode) == "play":
		c["human_mask"] = 1 << int(config.faction)
	elif str(config.mode) == "watch":
		c["human_mask"] = 0
	else:
		c["open_reactions"] = true   # one screen: ask the table, not the holder (#157)
	return c

func _run_ai() -> void:
	_status_label.text = "The AI is playing…"
	await get_tree().process_frame   # let the status paint before blocking
	_session = DuneSession.new()
	if not _session.create_config(JSON.stringify(session_config())):
		_status_label.text = "Could not start the engine session."
		return
	var rc: int = _session.run_to_end()
	_refresh_snapshot()
	_take_events(_poll_events())
	if rc != DuneSession.RESULT_DONE:
		_status_label.text = "Engine stopped unexpectedly (code %d)." % rc
		return
	_on_game_over()

func _run_interactive() -> void:
	_session = DuneSession.new()
	if not _session.create_config(JSON.stringify(session_config())):
		_status_label.text = "Could not start the engine session."
		return
	_running = true
	# step() once to leave Idle; after that submit_decision() advances the
	# engine and returns the next state, so step() must not be called again.
	var rc: int = _session.step()
	while not _stop_requested:
		var ran_ahead := not is_paced()
		while rc == DuneSession.RESULT_BEAT and pace.running_ahead():
			rc = _session.step()
			ran_ahead = true
		var events := _poll_events()
		if rc == DuneSession.RESULT_BEAT:
			# A card or dial turned up is shown before what it does to the board.
			await _show_turned_up(events)
			if _stop_requested or _session == null:
				return
		# The board first, so the events' highlights and log links use it.
		_refresh_snapshot()
		var seen := _take_events(events)
		await _play_battle_events(rc == DuneSession.RESULT_BEAT)
		if _stop_requested or _session == null:
			return
		if rc == DuneSession.RESULT_BEAT:
			await _show_moments(seen)
			if _stop_requested or _session == null:
				return
			rc = _session.step()
			continue
		moment.clear()
		pace.arrived()
		if not bidding_view.auction_open():
			bidding_view.visible = false
		if rc == DuneSession.RESULT_DONE:
			await battle_view.finish()
			_running = false
			pace.visible = false
			_on_game_over()
			return
		if rc != DuneSession.RESULT_PENDING:
			_status_label.text = "Engine stopped unexpectedly (code %d)." % rc
			break
		var parsed: Variant = JSON.parse_string(_session.get_pending_decision())
		if typeof(parsed) != TYPE_DICTIONARY:
			_status_label.text = "Could not read the engine's question."
			break
		var req: Dictionary = parsed
		# Let the board show what the AI just did before the next question
		# (which may cover the board) appears.
		if ran_ahead:
			await _let_highlights_play()
		if _stop_requested or _session == null:
			return
		# Battle questions go to the battle screen; anything else waits until
		# a finished battle's result has been read (Continue).
		var in_battle: bool = battle_view.handles(req)
		if not in_battle and battle_view.awaiting_continue():
			await battle_view.finish()
			if _stop_requested or _session == null:
				return
		elif not in_battle and battle_view.is_open() and (battle_view.spectating and battle_view.is_over() or str(_snapshot.get("game", {}).get("phase", "")) != "BATTLE"):
			battle_view.finish()   # a battle that ended without a result
		last_request = req
		# Hot-seat: the panel must switch to the new decider *before* they see
		# the question, or they'd be looking at the previous player's secrets.
		_refresh_faction_panel()
		_status_label.text = ("Battle!" if in_battle else "Your move") if str(config.mode) == "play" else "Decision"
		var panel = decision_panel
		if react.handles(req):
			panel = react
			_status_label.text = "React?"
		elif in_battle:
			panel = battle_view
		elif traitor_pick.handles(req):
			panel = traitor_pick
		elif bidding_view.handles(req):
			panel = bidding_view
		elif fremen_setup.handles(req):
			panel = fremen_setup
		elif ship_move.handles(req):
			panel = ship_move
			ship_move.on_board = map_view.can_pick()
		# Questions in the side column leave the table on screen, except the
		# setup's, which covers the board you may have to choose on.
		stage.visible = stage.visible and panel in [decision_panel, react] and stage.kind != "setup"
		if not panel in [decision_panel, bidding_view, react]:
			bidding_view.visible = false
		panel.show_decision(req)
		if panel == decision_panel:
			offer_on_board(req)
		elif panel == fremen_setup and fremen_setup.is_placing():
			map_view.set_choices(fremen_setup.places)
		var value: String = await panel.submitted
		map_view.clear_choices()
		if _stop_requested or _session == null:
			return
		decision_panel.hide_decision()
		fremen_setup.hide_decision()
		ship_move.hide_decision()
		react.hide_decision()
		decisions_made += 1
		rc = _session.submit_decision(JSON.stringify({"value": value, "correlation_id": req.get("correlation_id", 0)}))
		await get_tree().process_frame   # also where pausing holds the loop
	_running = false

# Shows what just happened and keeps it on screen for its time. Events you
# can't see take no time, so a pause never hints at them.
func _show_moments(events: Array) -> void:
	for ev in events:
		var type := str(ev.get("type", ""))
		var faction := str(ev.get("player_faction", ""))
		if type in ["TURN_STARTED", "PHASE_STARTED"]:
			await battle_view.finish()   # read the last battle's result first
			if _stop_requested:
				return
			_phase_title = str(ev.get("message", "")) if type == "PHASE_STARTED" else ""
			bidding_view.visible = false
			stage.visible = false
			moment.show_banner(str(ev.get("message", "")),
				str(MomentView.PHASES.get(str(ev.get("phase", "")), "")) if type == "PHASE_STARTED" else "")
		elif battle_view.is_open():
			moment.clear()   # the battle screen shows it
			if not type in BATTLE_EVENTS or (type == "BATTLE_RESOLVED" and ev.get("details", {}).is_empty()):
				battle_view.note(message_for(ev, log_viewer()))
		elif bidding_view.auction_open():
			moment.clear()
			bidding_view.watch(_bidding_status())
		else:
			bidding_view.visible = false
			_show_table()
			moment.show_caption(message_for(ev, log_viewer()), faction, map_view._skin, knows_secret(ev, log_viewer()))
		var who := "You" if not faction.is_empty() and faction == your_faction() else faction
		_status_label.text = "   ·   ".join([who, _phase_title].filter(func(t): return not t.is_empty()))
		await pace.wait(Pacing.seconds(ev, your_faction()))
		if _stop_requested:
			return

# The table at the start, and the cards and dials that are turned up before
# they change the board.
func _show_turned_up(events: Array) -> void:
	for ev in events:
		if not _setup_shown and str(ev.get("phase", "")) == "SETUP":
			_setup_shown = true
			_refresh_snapshot()
			stage.start_setup(_snapshot.get("players", []), str(config.mode) == "watch")
			stage.show_stage()
			moment.clear()
			await pace.wait(Pacing.SETUP_TABLE)
		elif stage.turns_up(ev):
			stage.note(ev, knows_secret(ev, log_viewer()))
			ev["turned_up"] = true
			stage.show_stage(true)
			moment.clear()
			await pace.wait(Pacing.TURN_UP)
		if _stop_requested:
			return

func _show_table() -> void:
	stage.turn_order = _snapshot.get("game", {}).get("turn_order", []).map(func(i): return seat_factions()[int(i)])
	stage.show_stage()

# A line about you for the auction screen, while others bid.
func _bidding_status() -> String:
	for p in _snapshot.get("players", []):
		if str(p.get("faction_name", "")) == your_faction():
			var hand: int = p.get("treachery_cards", []).size()
			return "You have %d spice · %d card%s in hand" % [int(p.get("spice", 0)), hand, "" if hand == 1 else "s"]
	return ""

## Longest the next question waits for the board highlights (#72).
const HIGHLIGHT_WAIT_MS := 4000
var _waiting_for_board := false

# Waits until the highlights of what just happened have played (at most
# HIGHLIGHT_WAIT_MS); any click or key skips. Headless runs (tests) don't wait:
# nobody is watching.
func _let_highlights_play() -> void:
	if DisplayServer.get_name() == "headless" or highlights == null:
		return
	_waiting_for_board = true
	var deadline := Time.get_ticks_msec() + HIGHLIGHT_WAIT_MS
	while not highlights.settled() and Time.get_ticks_msec() < deadline and not _stop_requested:
		await get_tree().process_frame
	_waiting_for_board = false

func _input(event: InputEvent) -> void:
	if not _waiting_for_board or Inspector.is_open():
		return
	if event is InputEventMouseButton and Inspector.wants_click():
		return   # reading a card, not skipping
	var pressed: bool = (event is InputEventMouseButton and event.pressed) or \
		(event is InputEventKey and event.pressed and not event.echo)
	if not pressed:
		return
	highlights.skip()
	# Esc still opens the pause menu; anything else only skips.
	if not (event is InputEventKey and event.keycode == KEY_ESCAPE):
		get_viewport().set_input_as_handled()

# Feeds drained battle events to the battle screen. A battle opens it when a
# human seat fights in it, and, while events are shown one by one
# (`watching`), also when only AI players do (#156). A new battle first waits
# for the previous result to be read.
func _play_battle_events(watching: bool) -> void:
	while not _battle_events.is_empty() and not _stop_requested:
		var ev: Dictionary = _battle_events.pop_front()
		if str(ev.get("type", "")) != "BATTLE_STARTED":
			battle_view.handle_event(ev)
			continue
		var d: Dictionary = ev.get("details", {})
		var a := str(d.get("attacker", ""))
		var b := str(d.get("defender", ""))
		var ours := _is_human(a) or _is_human(b)
		if not ours and not watching:
			if battle_view.spectating:
				battle_view.finish()   # skipping ahead: not this battle either
			continue
		await battle_view.finish()
		battle_view.start(ev, your_faction() if not your_faction().is_empty() else (a if _is_human(a) else b), not ours)

func _is_human(faction: String) -> bool:
	if str(config.mode) == "hotseat":
		return true
	for p in _snapshot.get("players", []):
		if str(p.get("faction_name", "")) == faction:
			return bool(p.get("human", false))
	return false

# --- Answering on the board (#55) ---

## Puts the pending question's answers on the board when they are places:
## territories (ship to, move from/to, worm destinations...) or the sectors
## of one territory. The side panel's list stays as a fallback.
func offer_on_board(req: Dictionary) -> void:
	map_view.clear_choices()
	_sector_options = {}
	if str(req.get("kind", "")) != "select":
		return
	var options: Array = req.get("options", [])
	if options.is_empty():
		return
	var hint := ""
	if str(req.get("topic", "")).ends_with("sector"):
		var terr := str(req.get("context", {}).get("territory", ""))
		for o in options:
			var n := str(o).trim_prefix("Sector ").get_slice(" ", 0)
			if n.is_valid_int():
				_sector_options[int(n)] = str(o)
		if terr.is_empty() or _sector_options.size() != options.size():
			_sector_options = {}
			return
		map_view.set_sector_choices(terr, _sector_options.keys())
		hint = "Click a highlighted sector of %s on the board, or pick it below." % terr
	else:
		var names := territory_names()
		for o in options:
			if not names.has(str(o)):
				return   # not a question about places
		map_view.set_choices(options)
		hint = "Click a highlighted territory on the board, or pick it below."
	if map_view.can_pick():
		if bool(req.get("allow_back", false)):
			hint += " Right-click the board to go back."
		decision_panel.set_hint(hint)

## Every territory name on the board (from the snapshot).
func territory_names() -> Dictionary:
	var out := {}
	for t in _snapshot.get("map", {}).get("territories", []):
		out[str(t.get("name", ""))] = true
	return out

## Puts the snapshot on the board, with the Fremen's starting forces as
## planned so far while they place them.
func _show_snapshot() -> void:
	map_view.set_snapshot(with_ship_move_plan(with_fremen_plan(_snapshot)))

## The snapshot with the Fremen setup plan added as board stacks (a copy;
## the snapshot itself is left alone).
func with_fremen_plan(snapshot: Dictionary) -> Dictionary:
	if fremen_setup == null or not fremen_setup.is_placing():
		return snapshot
	var fremen := -1
	for p in snapshot.get("players", []):
		if str(p.get("faction_name", "")) == "Fremen":
			fremen = int(p.get("faction_index", -1))
	var plan: Dictionary = fremen_setup.planned_units()
	if fremen < 0 or plan.is_empty():
		return snapshot
	var out: Dictionary = snapshot.duplicate(true)
	for t in out.get("map", {}).get("territories", []):
		var name := str(t.get("name", ""))
		if plan.has(name):
			var sectors: Array = t.get("sectors", [])
			var units: Array = t.get("units", [])
			units.append({"faction_index": fremen, "normal": plan[name].normal, "elite": plan[name].elite,
				"advisor": false, "sector": int(sectors[0]) if not sectors.is_empty() else -1})
			t["units"] = units
	return out

# A shipment or move being planned (#154): the places to choose, the ones
# chosen, and the forces where they would be.
func _show_ship_move_plan() -> void:
	if ship_move.is_planning():
		map_view.set_choices(ship_move.board_choices())
		map_view.set_planned_places(ship_move.planned_places())
	_show_snapshot()

## The snapshot with the planned shipment or move on the board (a copy):
## the forces leave their stack and stand, marked as planned, at the destination.
func with_ship_move_plan(snapshot: Dictionary) -> Dictionary:
	if ship_move == null or not ship_move.is_planning() or ship_move.draft().total == 0:
		return snapshot
	var d = ship_move.draft()
	var out: Dictionary = snapshot.duplicate(true)
	for t in out.get("map", {}).get("territories", []):
		var name := str(t.get("name", ""))
		var sectors: Array = t.get("sectors", [])
		if name == d.source.get("territory"):
			for u in t.get("units", []):
				if int(u.get("faction_index", -1)) == ship_move.actor() and int(u.get("sector", -1)) == int(d.source.sector):
					u["normal"] = int(u.normal) - (d.total - d.elite)
					u["elite"] = int(u.elite) - d.elite
					break
		if name == d.target.get("name"):
			var units: Array = t.get("units", [])
			units.append({"faction_index": ship_move.actor(), "normal": d.total - d.elite, "elite": d.elite, "advisor": false,
				"planned": true, "sector": int(d.sector.get("sector", sectors[0] if not sectors.is_empty() else -1))})
			t["units"] = units
	return out

func _on_board_territory_right(territory_name: String) -> void:
	if fremen_setup.is_placing():
		fremen_setup.remove_force(territory_name)

func _on_board_back() -> void:
	if ship_move.is_planning():
		ship_move.right_click()
	elif not fremen_setup.is_placing():   # there a right click takes a force off
		decision_panel.go_back()

func _on_board_territory(territory_name: String) -> void:
	if fremen_setup.is_placing():
		fremen_setup.add_force(territory_name)
		return
	if ship_move.is_planning():
		ship_move.click_territory(territory_name, map_view.sector_at_mouse)
		return
	if map_view.choices.has(territory_name):
		decision_panel.submit(territory_name)

func _on_board_sector(sector: int) -> void:
	if _sector_options.has(sector):
		decision_panel.submit(_sector_options[sector])

func _on_game_over() -> void:
	decision_panel.hide_decision()
	var Results := load("res://scenes/game/results.gd")
	var headline: String = Results.headline(_game_end.get("winners", []), your_faction())
	_game_over_label.text = headline + "!" if headline != "No winner" else "No one won before the last turn."
	_status_label.text = "Game over"
	_game_over.visible = true
	_results_button.grab_focus()

func _destroy_session() -> void:
	if _session != null:
		_session.destroy()
		_session = null
	_running = false

# --- Reading engine state ---

# Every event since the last time, parsed.
func _poll_events() -> Array:
	var out := []
	while _session != null:
		var ev_json := _session.poll_event()
		if ev_json.is_empty():
			break
		var parsed: Variant = JSON.parse_string(ev_json)
		if typeof(parsed) != TYPE_DICTIONARY:
			continue
		out.append(parsed)
	return out

# Puts events in the log and on the screens that follow them. Returns the
# ones this viewer can see.
func _take_events(events: Array) -> Array:
	var seen := []
	var first_new := _log_lines.size()
	for ev: Dictionary in events:
		bidding_view.handle_event(ev, knows_secret(ev, log_viewer()))
		if not ev.has("turned_up"):
			stage.note(ev, knows_secret(ev, log_viewer()))
		if (str(config.mode) != "watch" or is_paced()) and str(ev.get("type", "")) in BATTLE_EVENTS:
			_battle_events.append(ev)
		if str(ev.get("type", "")) == "GAME_ENDED":
			var winners := Array(str(ev.get("details", {}).get("winners", ev.get("player_faction", ""))).split(",", false))
			_game_end = {
				"winner": str(ev.get("player_faction", "")),
				"winners": winners,   # two factions when allies win together (#73)
				"message": str(ev.get("message", "")),
				"turn": int(ev.get("turn", 0)),
			}
		if str(ev.get("type", "")) == "PHASE_STARTED":
			seen.append(ev)
		var line := _format_event(ev, log_viewer())
		if not line.is_empty():
			seen.append(ev)
			# The board shows what each event you can see did (#72), except
			# when watching straight to the end.
			if str(config.mode) != "watch" or (is_paced() and not pace.running_ahead()):
				highlights.show_event(ev)
			_log_lines.append(_link_territory(NameLinks.link(line), str(ev.get("territory", ""))))
	if _log_lines.size() == first_new:
		return seen
	Inspector.hover_link(_log, {})   # the text under the mouse may change
	if _log_lines.size() > LOG_LINES:
		_log_lines = _log_lines.slice(-LOG_LINES)
		_log.text = "\n".join(_log_lines)
	else:
		# Only the new lines: the whole log is slow to lay out on every event.
		_log.append_text(("\n" if first_new > 0 else "") + "\n".join(_log_lines.slice(first_new)))
	return seen

## A log line that names a territory becomes a link: clicking it lights the
## territory up on the board.
func _link_territory(line: String, territory_name: String) -> String:
	if territory_name.is_empty() or not territory_names().has(territory_name):
		return line
	return "[url=%s]%s[/url]" % [territory_name.uri_encode(), line]

## Log viewer: everything (watch mode) or only public lines (hot-seat, where
## everyone shares the screen); otherwise a seat index (play mode).
const SEES_ALL := -2
const SEES_PUBLIC := -1

## Whose knowledge the log shows (#87): your seat in Play mode, only public
## lines in hot-seat, everything when watching the AI.
func log_viewer() -> int:
	match str(config.mode):
		"play":
			return int(config.faction)
		"watch":
			return SEES_ALL
	return SEES_PUBLIC

## Whether the viewer is one of those who know the event's secret.
static func knows_secret(ev: Dictionary, viewer: int) -> bool:
	var known_by: Array = ev.get("known_by", [])
	return not known_by.is_empty() and (viewer == SEES_ALL or known_by.has(float(viewer)) or known_by.has(viewer))

## The event's sentence as this viewer may read it, "" if they can't see it.
static func message_for(ev: Dictionary, viewer: int) -> String:
	return str(ev.get("private_message" if knows_secret(ev, viewer) else "message", ""))

## One log line per event, or "" to leave it out. Engine messages are full
## sentences (tests/action_log_test.cpp); the acting faction's name is
## highlighted where the sentence starts with it. A viewer who knows an
## event's secret (known_by) reads its private_message, in italics.
static func _format_event(ev: Dictionary, viewer: int = SEES_PUBLIC) -> String:
	var type := str(ev.get("type", ""))
	var secret := knows_secret(ev, viewer)
	var msg := message_for(ev, viewer)
	if msg.is_empty():
		return ""   # a secret this viewer doesn't know
	if type == "PHASE_STARTED":
		return ""   # every line already names its phase
	if type == "TURN_STARTED":
		return "\n[color=#d9a75b][b]— %s —[/b][/color]" % msg
	# Battle cards are already in the BATTLE_PLANS_REVEALED line.
	if type == "TREACHERY_CARD_PLAYED" and str(ev.get("details", {}).get("window", "")) == "BattlePlan":
		return ""
	msg = msg.replace("[", "[lb]")   # engine text is plain, not BBCode
	var faction := str(ev.get("player_faction", ""))
	if not faction.is_empty() and msg.begins_with(faction):
		msg = "[color=#d9a75b]%s[/color]%s" % [faction, msg.substr(faction.length())]
	if secret:
		msg = "[i]%s[/i]" % msg
	if type == "TRAITOR_REVEALED":
		msg = "[color=#e0664a][b]%s[/b][/color]" % msg   # stands out in the log
	var phase := str(ev.get("phase", "")).capitalize()
	return "[color=#8f8778]T%d %s[/color]  %s" % [int(ev.get("turn", 0)), phase, msg]

func _refresh_snapshot() -> void:
	if _session == null:
		return
	var parsed: Variant = JSON.parse_string(_session.get_snapshot())
	if typeof(parsed) != TYPE_DICTIONARY:
		return
	_snapshot = parsed
	_show_snapshot()
	var game: Dictionary = _snapshot.get("game", {})
	var names: Array = []
	for p in _snapshot.get("players", []):
		names.append(str(p.get("faction_name", "")))
	decision_panel.faction_names = names
	battle_view.faction_names = names
	ship_move.faction_names = names
	react.faction_names = names
	traitor_pick.faction_names = names
	var turn := int(game.get("turn", 0))
	_turn_label.text = "Turn %d · %s" % [turn, str(game.get("phase", "")).capitalize()] if turn > 0 else "Setup"
	var storm: Dictionary = map_view.storm_position()
	var detail := "%s   ·   %s rules   ·   Seed %d" % [
		("Storm in sector %d" % storm.sector) if storm.placed else "Storm at Storm Start",
		GameRules.preset_name(str(_snapshot.get("rules_preset", "basic"))), int(config.seed)]
	if not your_faction().is_empty():
		detail = "You are %s   ·   %s" % [your_faction(), detail]
	_detail_label.text = detail
	_refresh_faction_panel()

## What a faction's sheet shows (#98): the rules in play and the faction's
## public state, with the same hidden numbers as the side table.
func faction_info(faction: String) -> Dictionary:
	var out := {"rules": _snapshot.get("feature_settings", GameRules.complete(config.get("rules", {}))), "state": {}}
	var players: Array = _snapshot.get("players", [])
	for i in players.size():
		if str(players[i].get("faction_name", "")) == faction:
			var shown := table_counts(players[i], i, table_seat(), str(_snapshot.get("game", {}).get("phase", "")),
				bool(Settings.get_value("ui", "show_opponent_counts")))
			out.state = FactionInfo.public_state(_snapshot, faction, table_seat(), shown[0], shown[1])
	return out

## Whose secrets the faction panel shows (#54): yours in Play mode, the
## faction currently deciding in hot-seat, nobody when watching the AI.
## Returns a player index, or -1 to hide the panel.
func panel_seat() -> int:
	match str(config.mode):
		"play":
			return int(config.faction)
		"hotseat":
			return int(last_request.get("actor_index", -1))
	return -1

func _refresh_faction_panel() -> void:
	Inspector.refresh()
	_fill_spice(_snapshot.get("players", []))   # whose numbers show can change with the seat
	var seat := panel_seat()
	var players: Array = _snapshot.get("players", [])
	if seat < 0 or seat >= players.size():
		faction_panel.visible = false
		return
	faction_panel.show_player(players[seat], map_view._skin)

const HIDDEN_TIP := "Kept behind their shield. Settings → Gameplay can show it."

## Whose numbers the side table always shows: yours in Play mode, the
## faction deciding in hot-seat, everyone's (-2) when watching the AI.
func table_seat() -> int:
	return SEES_ALL if str(config.mode) == "watch" else panel_seat()

## What the side table shows for player `i` (#81): [spice, hand size]. By the
## rules spice stays behind each player's shield, and hand sizes must be open
## only during the Bidding phase; the "ui/show_opponent_counts" setting shows
## everything (a casual game).
static func table_counts(p: Dictionary, i: int, seat: int, phase: String, show_all: bool) -> Array:
	var spice := str(int(p.get("spice", 0)))
	var hand := str(p.get("treachery_cards", []).size())
	if show_all or seat == SEES_ALL or i == seat:
		return [spice, hand]
	return ["?", hand if phase == "BIDDING" else "?"]

# Faction / spice / hand-size rows: yours, and the rest as the rules allow.
## The seats in turn order.
static func table_order(snapshot: Dictionary, count: int) -> Array:
	var order: Array = snapshot.get("game", {}).get("turn_order", []).map(func(i): return int(i))
	return order if order.size() == count else range(count)

func _fill_spice(players: Array) -> void:
	const COLS := 3
	var cells := _spice_grid.get_children()
	if cells.size() != players.size() * COLS:
		for c in cells:
			c.queue_free()
		cells = []
		for i in players.size() * COLS:
			var l := Label.new()
			l.add_theme_font_size_override("font_size", 18)
			if i % COLS > 0:
				l.horizontal_alignment = HORIZONTAL_ALIGNMENT_RIGHT
				l.custom_minimum_size.x = 60
			_spice_grid.add_child(l)
			cells.append(l)
	var you := your_faction()
	# In turn order, numbered once the first storm has decided it.
	var order := table_order(_snapshot, players.size())
	var numbered := int(_snapshot.get("storm", {}).get("sector", 0)) > 0
	for at in order.size():
		var i: int = order[at]
		var name := str(players[i].get("faction_name", "?"))
		var row := [cells[at * COLS], cells[at * COLS + 1], cells[at * COLS + 2]]
		var ally := str(players[i].get("ally", ""))
		row[0].text = ("%d   " % (at + 1) if numbered else "") + name + ("  (you)" if name == you else "") + ("  + " + ally if not ally.is_empty() else "")
		CardArt.mark_faction(row[0], name, ("Allied with " + ally) if not ally.is_empty() else "")
		var shown := table_counts(players[i], i, table_seat(), str(_snapshot.get("game", {}).get("phase", "")),
			bool(Settings.get_value("ui", "show_opponent_counts")))
		row[1].text = shown[0]
		row[2].text = shown[1]
		row[1].tooltip_text = HIDDEN_TIP if shown[0] == "?" else ""
		row[2].tooltip_text = HIDDEN_TIP if shown[1] == "?" else ""
		for c in [row[1], row[2]]:
			c.mouse_filter = Control.MOUSE_FILTER_PASS
		for c in row:
			if name == you:
				c.add_theme_color_override("font_color", Color("#d9a75b"))
			else:
				c.remove_theme_color_override("font_color")

func _apply_skin() -> void:
	var path := str(Settings.get_value("ui", "skin"))
	var skin = null
	if path != "<none>":
		var paths: Array = DuneSkin.list_skin_files()
		if path.is_empty() or not paths.has(path):
			path = paths[0] if not paths.is_empty() else ""
		if not path.is_empty():
			skin = DuneSkin.load_from_file(path)
	map_view.set_skin(skin)
	Inspector.skin = skin
	battle_view.set_skin(skin)
	traitor_pick.set_skin(skin)
	bidding_view.set_skin(skin)
	stage.skin = skin
	react.skin = skin
