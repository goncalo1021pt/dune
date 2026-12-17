extends SceneTree

# Reading cards, leaders and factions (#98): name links in text, the hover preview, and
# the inspector's clicks and keys, driven with real mouse events.
#   godot --headless --path godot -s res://tests/inspector_test.gd

const CardArt := preload("res://scripts/ui/card_art.gd")

var _failures := 0
var _checks := 0
var inspector: Node

func _initialize() -> void:
	_run()

func _run() -> void:
	await process_frame   # autoloads join the tree after _initialize
	root.size = Vector2i(1920, 1080)   # headless starts at 64x64; now mouse positions are screen positions
	await process_frame
	inspector = root.get_node("Inspector")
	_check(await _test() == true, "inspector tests ran to completion")
	print("inspector_test: %d checks, %d failed" % [_checks, _failures])
	print("PASS" if _failures == 0 else "FAIL")
	quit(0 if _failures == 0 else 1)

func _test() -> Variant:
	_test_links()
	await _test_mouse()
	await _test_text_links()
	await _test_question()
	await _test_faction_sheet()
	_test_hidden_leaders()
	return true

func _test_links() -> void:
	var Links = load("res://scripts/ui/name_links.gd")
	var out: String = Links.link("Emperor plays Tleilaxu Ghola and revives Hasimir Fenring")
	_check(out.contains("[url=card:Tleilaxu%20Ghola]") and out.contains("[url=leader:Hasimir%20Fenring]"), "names become links (%s)" % out)
	_check(Links.link("The storm hits the Shield Wall") == "The storm hits the Shield Wall", "the Shield Wall isn't the Shield card")
	_check(Links.link("Fremen plays Shield").contains("card:Shield"), "Shield alone is")
	_check(Links.link("Dr. Wellington Yueh fights").begins_with("[url=leader:Dr.%20Wellington%20Yueh]"), "a name with a dot")
	_check(Links.link("Alliances form in Arrakeen") == "Alliances form in Arrakeen", "parts of words don't link")
	_check(Links.target_of("card:Tleilaxu%20Ghola") == {"kind": "card", "name": "Tleilaxu Ghola"}, "a link names its card")
	_check(Links.link("Spacing Guild collects 2 spice").begins_with("[url=faction:Spacing%20Guild]"), "factions link too")
	_check(Links.target_of("The%20Great%20Flat").is_empty(), "a territory link isn't a card")

func _test_mouse() -> void:
	var page := Control.new()
	page.set_anchors_preset(Control.PRESET_FULL_RECT)
	root.add_child(page)
	var lasgun := CardArt.card_tile("Lasgun", null, Vector2(96, 134))
	lasgun.position = Vector2(40, 40)
	page.add_child(lasgun)
	var stilgar := CardArt.leader_tile("Stilgar", 7, null, Vector2(64, 80), true)
	stilgar.position = Vector2(200, 40)
	page.add_child(stilgar)
	var pressed := [0]
	var b := Button.new()   # a choice, like the battle screen's
	b.position = Vector2(340, 40)
	b.size = Vector2(120, 160)
	var inner := CardArt.card_tile("Snooper", null, Vector2(96, 134))
	inner.mouse_filter = Control.MOUSE_FILTER_IGNORE
	b.add_child(inner)
	CardArt.copy_subject(inner, b)
	b.pressed.connect(func(): pressed[0] += 1)
	page.add_child(b)
	await _frames(3)

	await _move(lasgun)
	_check(not inspector.view.is_previewing(), "the preview waits a moment")
	_check(await _until(func(): return inspector.view.is_previewing()), "hovering a card previews it")
	_check(inspector.view.shown_text(true).contains("Automatically kills"), "with its rules text")
	await _move_to(Vector2(40, 600))
	_check(not inspector.view.is_previewing(), "leaving it hides the preview")

	await _click(lasgun)
	_check(inspector.is_open() and inspector.view.target.name == "Lasgun", "a click opens the card")
	_check(not paused, "without pausing the game")
	await _click(stilgar)
	_check(inspector.view.target.get("name", "") == "Stilgar", "a click on another tile replaces it")
	var text: String = inspector.view.shown_text()
	_check(text.contains("Fremen leader · power 7") and text.contains("Tleilaxu Tanks"), "a leader shows faction, power and that they're dead")
	await _click_at(inspector.view._panel.get_global_rect().get_center())
	_check(inspector.is_open(), "a click on the panel keeps it open")
	await _click_at(Vector2(40, 600))
	_check(not inspector.is_open(), "a click outside closes it")

	await _click(b)
	_check(pressed[0] == 1 and not inspector.is_open(), "a left click on a choice chooses it")
	await _click(b, MOUSE_BUTTON_RIGHT)
	_check(pressed[0] == 1 and inspector.view.target.get("name", "") == "Snooper", "a right click reads it")
	inspector.show_card("Karama")
	b.remove_meta("card")
	await _click(b)
	_check(pressed[0] == 1 and not inspector.is_open(), "closing it never presses what's underneath")

	for key in [KEY_ESCAPE, KEY_ENTER]:
		inspector.show_leader("Chani")
		b.grab_focus()
		await _key(key)
		_check(not inspector.is_open() and pressed[0] == 1, "%s only closes it" % OS.get_keycode_string(key))
	page.queue_free()
	await process_frame

func _test_text_links() -> void:
	var Links = load("res://scripts/ui/name_links.gd")
	var text := RichTextLabel.new()
	text.bbcode_enabled = true
	text.position = Vector2(40, 40)
	text.size = Vector2(600, 60)
	root.add_child(text)
	Links.watch(text)
	var metas := []
	text.meta_clicked.connect(func(m): metas.append(str(m)))
	# Like the log: the whole line links to its territory, the name to its card.
	text.text = "[url=Arrakeen]%s[/url]" % Links.link("Weather Control is played in Arrakeen")
	await _frames(3)
	await _click_at(Vector2(60, 52))
	_check(inspector.is_open() and inspector.view.target.name == "Weather Control", "a click on a name in the log opens it")
	_check(metas.is_empty() , "and doesn't flash the territory (%s)" % [metas])
	inspector.close()
	await _click_at(Vector2(40 + text.get_content_width() - 15, 52))
	_check(not inspector.is_open() and metas == ["Arrakeen"], "elsewhere on the line the territory link works (%s)" % [metas])
	text.queue_free()
	await process_frame

func _test_question() -> void:
	var panel = load("res://scripts/dune_decision_panel.gd").new()
	root.add_child(panel)
	panel.show_decision({"kind": "select", "prompt": "Revive whom? [Karama]", "options": ["Chani", "Karama", "Arrakeen"]})
	await _frames(2)
	var buttons: Array = panel._select_grid.get_children()
	_check(buttons[0].get_meta("leader", "") == "Chani" and buttons[1].get_meta("card", "") == "Karama", "card and leader options can be read")
	_check(not buttons[2].has_meta("card") and not buttons[2].has_meta("leader"), "other options can't")
	_check(panel._prompt.get_parsed_text() == "Revive whom? [Karama]", "the question reads the same (%s)" % panel._prompt.get_parsed_text())
	panel.queue_free()
	await process_frame

func _test_faction_sheet() -> void:
	var Info = load("res://scripts/game/faction_info.gd")
	var Rules = load("res://scripts/game/game_rules.gd")
	for f in Info.names():
		for preset in ["basic", "advanced"]:
			var list: Array = Info.abilities(f, Rules.preset_values(preset))
			_check(list.size() >= 1 and list.all(func(a): return not a.name.is_empty() and not a.text.is_empty()),
				"%s: every %s ability has a name and a text" % [f, preset])
	var basic: Array = Info.abilities("Harkonnen", Rules.preset_values("basic")).map(func(a): return a.name)
	var advanced: Array = Info.abilities("Harkonnen", Rules.preset_values("advanced")).map(func(a): return a.name)
	_check(not basic.has("Capture leaders") and advanced.has("Capture leaders"), "abilities follow the rules in play (%s)" % [advanced])
	_check(Info.start_text("Bene Gesserit", {}) != Info.start_text("Bene Gesserit", {"bene_gesserit_advisors": true}), "so does the start")

	# From a leader to their faction, and on to another of its leaders.
	inspector.faction_source = func(f): return {"rules": {}, "state": Info.public_state(_snapshot(), f, 2, "?", "?")}
	inspector.show_leader("Duncan Idaho")
	await _frames(3)
	var rows: Array = inspector.view.find_children("*", "HBoxContainer", true, false).filter(func(n): return n.has_meta("faction"))
	await _click(rows[0])
	_check(inspector.view.target.name == "Atreides", "a leader's faction line opens the sheet")
	var text: String = inspector.view.shown_text()
	_check(text.contains("Arrakeen: 8 forces") and text.contains("9 forces") and text.contains("hidden"), "it shows the board, the reserve, and what's hidden")
	await _frames(3)
	var tiles: Array = inspector.view.find_children("*", "PanelContainer", true, false).filter(func(n): return n.has_meta("leader"))
	_check(tiles.size() == 5, "and all five leaders (%d)" % tiles.size())
	await _click(tiles[0])
	_check(inspector.view.target.kind == "leader", "a leader on the sheet opens")
	inspector.close()
	inspector.faction_source = Callable()

# Harkonnen (seat 1) captured Lady Jessica and killed Gurney Halleck in
# secret; Duncan Idaho died in a battle. Atreides is seat 0, Fremen seat 2.
func _snapshot() -> Dictionary:
	return {"players": [
		{"faction_name": "Atreides", "reserve": {"normal": 9, "elite": 0}, "destroyed": {"normal": 3, "elite": 0}, "ally": "",
			"leaders_alive": [{"name": "Thufir Hawat", "power": 5}, {"name": "Dr. Wellington Yueh", "power": 1}],
			"leaders_dead": [{"name": "Duncan Idaho", "power": 2, "face_down": false}, {"name": "Gurney Halleck", "power": 4, "face_down": true}]},
		{"faction_name": "Harkonnen", "captured_leaders": [{"name": "Lady Jessica", "power": 5}]},
		{"faction_name": "Fremen"}],
		"map": {"territories": [{"name": "Arrakeen", "units": [{"faction_index": 0.0, "normal": 8.0, "elite": 0.0, "advisor": false}]}]}}

func _test_hidden_leaders() -> void:
	var Info = load("res://scripts/game/faction_info.gd")
	for viewer in [0, 1, 2, -1, Info.SEES_ALL]:
		var s: Dictionary = Info.public_state(_snapshot(), "Atreides", viewer, "?", "?")
		var by := {}
		for l in s.leaders:
			by[l.name] = l
		var knows: bool = viewer in [0, 1, Info.SEES_ALL]
		_check(by["Duncan Idaho"].dead and not by["Thufir Hawat"].dead, "viewer %d sees who died in battle" % viewer)
		_check(by["Gurney Halleck"].dead == knows and (by["Lady Jessica"].note != "") == knows,
			"viewer %d %s which leaders the Harkonnen took" % [viewer, "knows" if knows else "isn't told"])
		_check(s.leaders_note.contains("1 captured") and s.leaders_note.contains("1 killed"), "viewer %d knows how many" % viewer)
	_check(Info.public_state(_snapshot(), "Emperor", 0, "?", "?").is_empty(), "a faction that isn't playing has no state")

# --- Mouse and keys ---

func _move(c: Control) -> void:
	await _move_to(c.get_global_rect().get_center())

func _move_to(p: Vector2) -> void:
	var ev := InputEventMouseMotion.new()
	ev.position = p
	ev.global_position = p
	Input.parse_input_event(ev)   # like the OS: text links need the real mouse position
	await _frames(2)

func _click(c: Control, button := MOUSE_BUTTON_LEFT) -> void:
	await _click_at(c.get_global_rect().get_center(), button)

func _click_at(p: Vector2, button := MOUSE_BUTTON_LEFT) -> void:
	await _move_to(p)
	for down in [true, false]:
		var ev := InputEventMouseButton.new()
		ev.button_index = button
		ev.pressed = down
		ev.position = p
		ev.global_position = p
		Input.parse_input_event(ev)
		await _frames(2)

func _key(key: Key) -> void:
	for down in [true, false]:
		var ev := InputEventKey.new()
		ev.keycode = key
		ev.physical_keycode = key
		ev.pressed = down
		Input.parse_input_event(ev)
		await _frames(2)

func _until(cond: Callable, ms := 3000) -> bool:
	var deadline := Time.get_ticks_msec() + ms
	while Time.get_ticks_msec() < deadline:
		if cond.call():
			return true
		await process_frame
	return cond.call()

func _frames(n: int) -> void:
	for i in n:
		await process_frame

func _check(cond: bool, what: String) -> void:
	_checks += 1
	if not cond:
		_failures += 1
		printerr("  FAIL: ", what)
