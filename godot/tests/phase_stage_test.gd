extends SceneTree

# What the phases put on the table (scenes/game/phase_stage.gd, #155): who
# plays and what they are dealt, what moves the storm, the Spice cards, who
# gets charity; and secrets only for those who know them.
#   godot --headless --path godot -s res://tests/phase_stage_test.gd

var _failures := 0
var _checks := 0

func _initialize() -> void:
	_run()

func _check(ok: bool, what: String) -> void:
	_checks += 1
	if not ok:
		_failures += 1
		print("  FAIL: ", what)

func _run() -> void:
	await process_frame
	_check(await _test() == true, "stage tests ran to completion")
	print("phase_stage_test: %d checks, %d failed" % [_checks, _failures])
	print("PASS" if _failures == 0 else "FAIL")
	quit(0 if _failures == 0 else 1)

func _test() -> Variant:
	var stage = load("res://scenes/game/phase_stage.gd").new()
	stage.size = Vector2(1100, 800)
	root.add_child(stage)
	await process_frame
	stage.you = "Fremen"
	stage.start_setup([{"faction_name": "Atreides", "human": false}, {"faction_name": "Fremen", "human": true}], false)
	stage.show_stage()
	_check(_texts(stage).has("Atreides") and _texts(stage).has("you") and _texts(stage).has("AI"), "the table says who plays")
	var dealt := {"type": "CARD_WON", "phase": "SETUP", "player_faction": "Atreides", "details": {"cards": "1"}, "private_details": {"cards": "Lasgun"}}
	stage.note(dealt, false)
	stage.show_stage()
	_check(stage.seats[0].cards == 1 and _metas(stage, "card").is_empty(), "someone else's card lies face down")
	dealt.player_faction = "Fremen"
	stage.note(dealt, true)
	stage.note({"type": "FACTION_ABILITY_USED", "phase": "SETUP", "player_faction": "Fremen", "details": {"traitors": "1"},
		"private_details": {"traitors": "Duncan Idaho"}}, true)
	stage.show_stage()
	_check(_metas(stage, "card") == ["Lasgun"] and _metas(stage, "leader") == ["Duncan Idaho"], "yours face up, with your traitor")
	stage.note({"type": "FACTION_ABILITY_USED", "phase": "SETUP", "message": "Bene Gesserit make a secret prediction"}, false)
	_check(stage.kind == "", "the table goes once everything is dealt")
	stage.note({"type": "FORCES_PLACED", "phase": "SETUP"}, false)
	stage.show_stage()
	_check(not stage.visible, "starting forces are shown on the board")

	# The storm: dials, the Storm Deck, Weather Control; the next card is the Fremen's.
	var moved := {"type": "STORM_MOVED", "phase": "STORM", "details": {"from": "1", "to": "6", "move": "5", "dials": "2,3"}}
	_check(stage.turns_up(moved), "the dials come before the storm moves")
	stage.note(moved, false)
	stage.show_stage(true)
	_check(_turned(stage) == [["dial", "2"], ["dial", "3"]] and _texts(stage).has("5 sectors"), "both dials (%s)" % [_turned(stage)])
	var foreseen := {"type": "FACTION_ABILITY_USED", "phase": "STORM", "player_faction": "Fremen", "private_details": {"storm_card": "4"}}
	stage.note(foreseen, false)
	_check(not stage.storm.has("next"), "nobody else learns the next storm card")
	stage.note(foreseen, true)
	stage.show_stage()
	_check(_turned(stage).has(["storm", "4"]) and _texts(stage).has("Only you see this"), "the Fremen see it on their screen")
	stage.note({"type": "PHASE_STARTED", "phase": "SPICE_BLOW"}, false)
	moved.details = {"from": "1", "to": "6", "move": "5", "weather_control": "Emperor"}
	stage.note(moved, false)
	stage.show_stage(true)
	_check(_metas(stage, "card") == ["Weather Control"], "Weather Control is shown instead of the dials")

	stage.note({"type": "FACTION_TURN_ORDER_CALCULATED", "phase": "STORM", "details": {"order": "Fremen,Emperor,Atreides"}}, false)
	stage.show_stage()
	_check(stage.kind == "order" and _texts(stage).has("1") and _texts(stage).has("3"), "then the turn order")

	# Spice cards, one by one.
	stage.note({"type": "PHASE_STARTED", "phase": "SPICE_BLOW"}, false)
	_check(not stage.turns_up({"type": "SPICE_BLOWN", "phase": "STORM", "territory": "Meridian", "details": {}}), "spice the storm destroys is no card")
	var worm := {"type": "WORM_APPEARED", "phase": "SPICE_BLOW", "message": "Shai-Hulud strikes", "details": {"card": "Shai-Hulud", "pile": "A"}}
	var blow := {"type": "SPICE_BLOWN", "phase": "SPICE_BLOW", "message": "", "details": {"card": "Meridian", "spice": "8", "pile": "A"}}
	for e in [worm, blow]:
		_check(stage.turns_up(e), "%s is turned over first" % e.details.card)
		stage.note(e, false)
		stage.show_stage(true)
	_check(_turned(stage) == [["spice", "8"]] and _texts(stage).has("Shai-Hulud"), "the newest card, and the ones before it")
	var card = stage.find_children("*", "", true, false).filter(func(n): return n.has_method("turn_over"))[0]
	_check(card.face_down, "it starts face down")
	await create_timer(0.9).timeout
	_check(not card.face_down and is_equal_approx(card.scale.x, 1.0), "and turns over")

	stage.note({"type": "PHASE_STARTED", "phase": "CHOAM_CHARITY"}, false)
	stage.note({"type": "SPICE_CHARITY", "phase": "CHOAM_CHARITY", "player_faction": "Fremen", "spice_value": 2}, false)
	stage.show_stage()
	_check(_texts(stage).has("+2") and _texts(stage).has("Fremen"), "who receives charity")
	stage.note({"type": "PHASE_STARTED", "phase": "BIDDING"}, false)
	stage.show_stage()
	_check(not stage.visible, "a new phase clears the table")
	# Revival: forces add up with how they were paid, and leaders by portrait.
	var start := func(phase: String):
		stage.note({"type": "PHASE_STARTED", "phase": phase}, false)
	start.call("REVIVAL")
	stage.note({"type": "FORCES_REVIVED", "phase": "REVIVAL", "player_faction": "Atreides", "unit_count": 3,
		"details": {"free": "2", "paid": "1", "spice": "2"}}, false)
	stage.note({"type": "LEADER_REVIVED", "phase": "REVIVAL", "player_faction": "Atreides", "details": {"leader": "Duncan Idaho"}}, false)
	stage.show_stage()
	_check(stage.revival.size() == 1 and _texts(stage).has("+3") and _texts(stage).has("2 free, 1 for 2 spice"), "who comes back (%s)" % [_texts(stage)])
	_check(_metas(stage, "leader") == ["Duncan Idaho"], "with the leader")

	# Shipping and moving: the turn order, and what the last one did.
	start.call("SHIP_AND_MOVE")
	stage.turn_order = ["Fremen", "Atreides", "Bene Gesserit"]
	stage.note({"type": "UNITS_SHIPPED", "phase": "SHIP_AND_MOVE", "player_faction": "Fremen", "message": "Fremen ships 4 forces to Sietch Tabr", "details": {}}, false)
	stage.note({"type": "UNITS_SHIPPED", "phase": "SHIP_AND_MOVE", "player_faction": "Bene Gesserit", "message": "x", "details": {"free_advisor": "1"}}, false)
	stage.show_stage()
	_check(stage.acting == "Fremen" and _texts(stage).has("ships 4 forces to Sietch Tabr"), "what they did; a free advisor isn't a turn")
	stage.note({"type": "PLAYER_PASSED", "phase": "SHIP_AND_MOVE", "player_faction": "Atreides", "message": "Atreides neither ships nor moves"}, false)
	stage.show_stage()
	_check(_texts(stage).has("✓") and _texts(stage).has("neither ships nor moves"), "then the next one, and who is done")

	# A card played lies on the table until the next event.
	stage.note({"type": "TREACHERY_CARD_PLAYED", "phase": "SHIP_AND_MOVE", "player_faction": "Atreides", "details": {"card": "Hajr", "window": "AfterMovement"}}, false)
	stage.show_stage()
	_check(_metas(stage, "card") == ["Hajr"], "a card played is shown")
	stage.note({"type": "UNITS_MOVED", "phase": "SHIP_AND_MOVE", "player_faction": "Atreides", "message": "Atreides moves 1 force", "details": {}}, false)
	stage.show_stage()
	_check(_metas(stage, "card").is_empty() and stage.acting == "Atreides", "then the turn order again")

	start.call("SPICE_COLLECTION")
	for n in [4, 2]:
		stage.note({"type": "SPICE_COLLECTED", "phase": "SPICE_COLLECTION", "player_faction": "Fremen", "spice_value": n}, false)
	stage.show_stage()
	_check(_texts(stage).has("+6"), "what each faction collects adds up")
	start.call("MENTAT_PAUSE")
	stage.note({"type": "STRONGHOLDS_COUNTED", "phase": "MENTAT_PAUSE",
		"details": {"Arrakeen": "Atreides", "Carthag": "", "needed": "3", "needed_allied": "4"}}, false)
	stage.show_stage()
	_check(_texts(stage).has("Arrakeen") and _texts(stage).has("Carthag") and _texts(stage).has("3 win the game; 4 for an alliance"), "the strongholds and what it takes to win")
	stage.queue_free()

	# The Bene Gesserit choose where they start on the board, not behind the table.
	var router = root.get_node("Router")
	router.transitions_enabled = false
	router.go("game", {"seed": 19778, "players": 6, "mode": "play", "faction": 5, "paced": true, "rules": {"bene_gesserit_advisors": true}}, false)
	var asked := {}
	var covered := [0]
	for i in 6000:
		await process_frame
		var game = current_scene
		if game == null or not game.has_method("asking") or game.pace == null:
			continue
		game.pace.time_scale = 1000.0
		if game.asking() == null:
			continue
		var topic := str(game.last_request.get("topic", ""))
		if not topic.begins_with("setup."):
			break
		asked[topic] = game.map_view.choices.size()
		if game.stage.visible:
			covered[0] += 1
		game.answer_default()
	_check(asked.has("setup.prediction_faction") and asked.get("setup.advisor", 0) > 20, "the start is asked, with every territory on the board (%s)" % [asked])
	_check(covered[0] == 0, "and the table never covers it")
	return true

func _turned(n: Node) -> Array:
	return n.find_children("*", "", true, false).filter(func(c): return c.has_method("turn_over")).map(func(c): return [c.what, c.number])

func _texts(n: Node) -> Array:
	return n.find_children("*", "Label", true, false).map(func(l): return l.text)

func _metas(n: Node, key: String) -> Array:
	return n.find_children("*", "", true, false).filter(func(c): return c.has_meta(key)).map(func(c): return c.get_meta(key))
