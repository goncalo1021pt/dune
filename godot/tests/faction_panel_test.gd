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
	_check(panel._traitors.text.contains("Duncan Idaho (Atreides)"), "traitors name the leader's faction")
	_check(panel._extra.text.contains("Captured: Lady Jessica, Stilgar"), "Harkonnen captures are shown")
	_check(panel._hand_title.text == "Hand  8/8", "Harkonnen's hand limit is 8 (%s)" % panel._hand_title.text)
	panel.show_player({"faction_name": "Bene Gesserit", "spice": 5, "treachery_cards": [],
		"prediction": {"set": true, "faction": "Emperor", "turn": 4}}, null)
	_check(panel.get_hand_names().is_empty(), "an empty hand shows no cards")
	_check(panel._extra.text.contains("You predicted Emperor wins on turn 4"), "the Bene Gesserit prediction is shown")
	_check(panel._hand_title.text == "Hand  0/4", "the default hand limit is 4")
	panel.queue_free()

	# In a real game: Play mode shows only YOUR faction's secrets.
	router.go("game", {"seed": 42, "players": 6, "mode": "play", "faction": 1}, false)
	await _wait_for("game")
	var game = current_scene
	_check(await _until(func(): return game.decision_panel.visible, 400), "the game asks a decision")
	var players: Array = game._snapshot.get("players", [])
	_check(game.faction_panel.visible and game.faction_panel.faction_name == "Harkonnen",
		"Play as Harkonnen shows the Harkonnen panel (%s)" % game.faction_panel.faction_name)
	_check(game.faction_panel.get_hand_names() == players[1].treachery_cards, "it shows exactly your hand")
	# Traitors are dealt at setup (#77): Harkonnen keeps all 4, and the panel lists them.
	var traitors: Array = players[1].get("traitor_cards", [])
	_check(traitors.size() == 4, "Harkonnen holds 4 traitors (%d)" % traitors.size())
	_check(traitors.all(func(t): return game.faction_panel._traitors.text.contains(t)), "the panel lists your traitors")
	# Keep answering for a while; the panel must never switch to another faction.
	var leaks := [0]
	await _until(func():
		if game.is_game_over():
			return true
		if game.faction_panel.faction_name != "Harkonnen":
			leaks[0] += 1
		if game.decision_panel.visible:
			_answer_first(game.decision_panel)
		return game.decisions_made >= 30, 6000)
	_check(leaks[0] == 0, "the panel never shows another faction (%d frames did)" % leaks[0])
	# Opponents' hand sizes are public: the side table shows counts only.
	var grid: GridContainer = game.get_node("Layout/Side/Box/Spice")
	var counts := []
	for i in range(2, grid.get_child_count(), 3):
		counts.append(int(grid.get_child(i).text))
	var expected: Array = game._snapshot.get("players", []).map(func(p): return p.get("treachery_cards", []).size())
	_check(counts == expected, "the side table shows every faction's hand size (%s)" % [counts])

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
		if game.decision_panel.visible:
			var actor := int(game.last_request.get("actor_index", -1))
			var expect: String = game._snapshot.players[actor].faction_name if actor >= 0 else ""
			if game.faction_panel.faction_name != expect:
				mismatches[0] += 1
			_answer_first(game.decision_panel)
		return game.decisions_made >= 25, 6000)
	_check(mismatches[0] == 0, "in hot-seat the panel shows the deciding faction (%d mismatches)" % mismatches[0])
	router.go("main_menu", {}, false)
	await _wait_for("main_menu")
	return true

func _answer_first(panel: Control) -> void:
	var buttons: Array = []
	_find_buttons(panel, buttons)
	for b in buttons:
		if b.is_visible_in_tree() and not b.disabled:
			b.pressed.emit()
			return

func _find_buttons(n: Node, out: Array) -> void:
	for c in n.get_children():
		if c is Button:
			out.append(c)
		_find_buttons(c, out)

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
