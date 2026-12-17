extends SceneTree

# Your-faction panel (#54): game data, panel content, and whose secrets the
# game screen shows (hidden information).
#   godot --headless --path godot -s res://tests/faction_panel_test.gd

const GameData := preload("res://scripts/game/game_data.gd")
const FactionPanel := preload("res://scenes/game/faction_panel.gd")

var _failures := 0
var _checks := 0
var router: Node

func _initialize() -> void:
	_run()

func _run() -> void:
	await process_frame   # autoloads join the tree after _initialize
	router = root.get_node("Router")
	router.transitions_enabled = false
	_check(await _test() == true, "faction panel tests ran to completion")
	print("faction_panel_test: %d checks, %d failed" % [_checks, _failures])
	print("PASS" if _failures == 0 else "FAIL")
	quit(0 if _failures == 0 else 1)

func _test() -> Variant:
	# The Godot copies of the engine's data files must not drift.
	var repo := ProjectSettings.globalize_path("res://").path_join("..")
	for pair in [["res://data/treachery_cards.csv", "includes/Docs/treachery_cards.csv"],
			["res://data/leaders.csv", "includes/Docs/Leaders.csv"]]:
		var engine_copy := repo.path_join(pair[1])
		if FileAccess.file_exists(engine_copy):
			_check(FileAccess.get_file_as_string(pair[0]) == FileAccess.get_file_as_string(engine_copy),
				"%s matches the engine's %s (copy it again)" % [pair[0], pair[1]])

	# Card and leader lookups.
	_check(GameData.card_names().size() == 23, "23 distinct treachery cards (%d)" % GameData.card_names().size())
	_check(GameData.card("Lasgun").kind == "weapon", "Lasgun is a weapon")
	_check(GameData.card("Snooper").kind == "defense", "Snooper is a defense")
	_check(GameData.card("Baliset").kind == "worthless", "Baliset is worthless")
	_check(GameData.card("Karama").kind == "special", "Karama is special")
	_check(not GameData.card("Lasgun").description.is_empty(), "cards carry their rules text")
	_check(GameData.card("Nonexistent").kind == "other", "unknown cards don't crash")
	_check(GameData.leader_faction("Feyd-Rautha") == "Harkonnen", "Feyd-Rautha is Harkonnen")
	_check(GameData.leader_faction("Duncan Idaho") == "Atreides", "Duncan Idaho is Atreides")

	# The panel on its own, with worst-case content and no skin.
	var panel = FactionPanel.new()
	root.add_child(panel)
	var sample: Dictionary = FactionPanel.sample_player()
	panel.show_player(sample, null)
	await process_frame
	_check(panel.visible, "the panel shows once filled")
	_check(panel.get_hand_names() == sample.treachery_cards, "the hand lists every card in order")
	_check(panel.get_leader_names().size() == 5, "alive and dead leaders are shown (5)")
	_check(panel.get_traitor_names() == sample.traitor_cards, "traitors are shown as leader tiles")
	var tip: String = str(panel._traitors.get_child(0).get_meta("note", ""))
	_check(tip.contains("works for you"), "a traitor tile says what it is (%s)" % tip)
	_check(panel._extra.get_parsed_text().contains("Captured: Lady Jessica, Stilgar"), "Harkonnen captures are shown")
	_check(panel._hand_title.text == "Hand  8/8", "Harkonnen's hand limit is 8 (%s)" % panel._hand_title.text)
	panel.show_player({"faction_name": "Bene Gesserit", "spice": 5, "treachery_cards": [],
		"prediction": {"set": true, "faction": "Emperor", "turn": 4}}, null)
	_check(panel.get_hand_names().is_empty(), "an empty hand shows no cards")
	_check(panel._extra.get_parsed_text().contains("You predicted Emperor wins on turn 4"), "the Bene Gesserit prediction is shown")
	_check(panel._hand_title.text == "Hand  0/4", "the default hand limit is 4")
	panel.queue_free()

	# The traitor choice: all 4 drawn cards, own leaders flagged; the 3 not
	# kept show in the panel as "Not traitors".
	router.go("game", {"seed": 42, "players": 6, "mode": "play", "faction": 0}, false)
	await _wait_for("game")
	var g = current_scene
	_check(await _until(func(): return g.asking() == g.traitor_pick, 400), "Atreides is first asked for a traitor, on the traitor screen")
	var options: Array = g.last_request.get("options", [])
	_check(options.size() == 4, "all 4 drawn traitor cards are offered (%s)" % [options])
	var buttons: Array = g.traitor_pick.find_children("*", "Button", true, false)
	_check(buttons.size() == 4, "one button per card")
	for b in buttons:
		var own: bool = GameData.leader_faction(str(b.get_meta("option"))) == "Atreides"
		_check(b.get_meta("own") == own, "%s is %s" % [b.get_meta("option"), "flagged as your own" if own else "an opponent's"])
	var picked := str(g.traitor_pick.primary.get_meta("option"))
	g.answer_default()
	_check(await _until(func(): return g.asking() != g.traitor_pick and g.asking() != null, 400), "the game moves on after the pick")
	var me: Dictionary = g._snapshot.players[0]
	_check(me.traitor_cards == [picked], "you keep the card you picked (%s)" % [me.traitor_cards])
	_check(me.traitors_discarded.size() == 3 and not me.traitors_discarded.has(picked), "the other 3 are discarded")
	_check(g.faction_panel.get_safe_names() == me.traitors_discarded, "the panel shows them as not traitors")
	_check(g.faction_panel.get_traitor_names() == [picked], "and your traitor")

	# In a real game: Play mode shows only YOUR faction's secrets.
	router.go("game", {"seed": 42, "players": 6, "mode": "play", "faction": 1}, false)
	await _wait_for("game")
	var game = current_scene
	_check(await _until(func(): return game.asking() != null, 400), "the game asks a decision")
	var players: Array = game._snapshot.get("players", [])
	_check(game.faction_panel.visible and game.faction_panel.faction_name == "Harkonnen",
		"Play as Harkonnen shows the Harkonnen panel (%s)" % game.faction_panel.faction_name)
	_check(game.faction_panel.get_hand_names() == players[1].treachery_cards, "it shows exactly your hand")
	# Traitors are dealt at setup (#77): Harkonnen keeps all 4, and the panel lists them.
	var traitors: Array = players[1].get("traitor_cards", [])
	_check(traitors.size() == 4, "Harkonnen holds 4 traitors (%d)" % traitors.size())
	_check(game.faction_panel.get_traitor_names() == traitors, "the panel lists your traitors")
	# Keep answering for a while; the panel must never switch to another faction.
	var leaks := [0]
	await _until(func():
		if game.is_game_over():
			return true
		if game.faction_panel.faction_name != "Harkonnen":
			leaks[0] += 1
		if game.asking() != null:
			game.answer_default()
		return game.decisions_made >= 30, 6000)
	_check(leaks[0] == 0, "the panel never shows another faction (%d frames did)" % leaks[0])
	# The side table (#81): by default (the rules) opponents' spice is "?",
	# and their hand sizes show only during Bidding; yours always show. The
	# setting shows everyone's. (Settings are changed in memory only.)
	var settings: Node = root.get_node("Settings")
	var grid: GridContainer = game.get_node("Layout/Side/Box/Spice")
	var table := func(col: int) -> Array:
		# By seat: the rows are in turn order.
		var order: Array = game.table_order(game._snapshot, 6)
		var out := []
		for seat in 6:
			out.append(grid.get_child(order.find(seat) * 3 + col).text)
		return out
	var ps: Array = game._snapshot.get("players", [])
	var bidding: bool = str(game._snapshot.get("game", {}).get("phase", "")) == "BIDDING"
	settings.set_value("ui", "show_opponent_counts", false, false)
	game._fill_spice(ps)
	var spice_col: Array = table.call(1)
	var hand_col: Array = table.call(2)
	_check(spice_col[1] == str(int(ps[1].spice)) and hand_col[1] == str(ps[1].treachery_cards.size()),
		"you always see your own spice and hand size")
	var hidden_ok := true
	for i in ps.size():
		if i == 1:
			continue
		hidden_ok = hidden_ok and spice_col[i] == "?"
		hidden_ok = hidden_ok and hand_col[i] == (str(ps[i].treachery_cards.size()) if bidding else "?")
	_check(hidden_ok, "opponents' spice is hidden, hand sizes only in Bidding (%s / %s)" % [spice_col, hand_col])
	settings.set_value("ui", "show_opponent_counts", true, false)
	game._fill_spice(ps)
	var counts: Array = table.call(2).map(func(t): return int(t))
	var expected: Array = ps.map(func(p): return p.get("treachery_cards", []).size())
	_check(counts == expected and not table.call(1).has("?"), "the setting shows every faction's numbers")
	settings.set_value("ui", "show_opponent_counts", false, false)
	# The rule itself, for every mode.
	var Game := load("res://scenes/game/game.gd")
	var p0 := {"spice": 7, "treachery_cards": ["Lasgun", "Shield"]}
	_check(Game.table_order({"game": {"turn_order": [2.0, 0.0, 1.0]}}, 3) == [2, 0, 1], "the side table is in turn order")
	_check(Game.table_order({}, 2) == [0, 1], "or by seat when there is none")
	_check(Game.table_counts(p0, 2, 2, "BATTLE", false) == ["7", "2"], "your own row shows")
	_check(Game.table_counts(p0, 3, 2, "BATTLE", false) == ["?", "?"], "an opponent's is hidden outside Bidding")
	_check(Game.table_counts(p0, 3, 2, "BIDDING", false) == ["?", "2"], "hand sizes are open during Bidding")
	_check(Game.table_counts(p0, 3, Game.SEES_ALL, "BATTLE", false) == ["7", "2"], "watching the AI shows everything")
	_check(Game.table_counts(p0, 3, 2, "BATTLE", true) == ["7", "2"], "the setting shows everything")

	# Watch mode: nobody's secrets.
	router.go("game", {"seed": 42, "players": 6, "mode": "watch"}, false)
	await _wait_for("game")
	game = current_scene
	await _until(func(): return game.is_game_over(), 600)
	_check(not game.faction_panel.visible, "watching the AI shows no faction panel")

	# Hot-seat: the panel follows whoever is deciding.
	router.go("game", {"seed": 7, "players": 3, "mode": "hotseat"}, false)
	await _wait_for("game")
	game = current_scene
	var mismatches := [0]
	await _until(func():
		if game.is_game_over():
			return true
		if game.asking() != null and not (game.asking() == game.battle_view and game.battle_view.awaiting_continue()):
			var actor := int(game.last_request.get("actor_index", -1))
			var expect: String = game._snapshot.players[actor].faction_name if actor >= 0 else ""
			if game.faction_panel.faction_name != expect:
				mismatches[0] += 1
		if game.asking() != null:
			game.answer_default()
		return game.decisions_made >= 25, 6000)
	_check(mismatches[0] == 0, "in hot-seat the panel shows the deciding faction (%d mismatches)" % mismatches[0])
	router.go("main_menu", {}, false)
	await _wait_for("main_menu")
	return true

func _check(cond: bool, what: String) -> void:
	_checks += 1
	if not cond:
		_failures += 1
		printerr("  FAIL: ", what)

func _wait_for(id: String, max_frames := 60) -> bool:
	return await _until(func(): return router.current_id == id and current_scene != null and current_scene.is_node_ready(), max_frames)

func _until(cond: Callable, max_frames: int) -> bool:
	for i in max_frames:
		if cond.call():
			return true
		await process_frame
	return cond.call()
