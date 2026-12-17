extends SceneTree

# Bidding screen (#93): the auction at a glance and one-click bids.
#   godot --headless --path godot -s res://tests/bidding_view_test.gd

const BiddingView := preload("res://scenes/game/bidding_view.gd")

var _failures := 0
var _checks := 0
var router: Node

func _initialize() -> void:
	_run()

func _run() -> void:
	await process_frame   # autoloads join the tree after _initialize
	router = root.get_node("Router")
	router.transitions_enabled = false
	_check(await _test() == true, "bidding tests ran to completion")
	print("bidding_view_test: %d checks, %d failed" % [_checks, _failures])
	print("PASS" if _failures == 0 else "FAIL")
	quit(0 if _failures == 0 else 1)

func _req(current: int, spice: int, extra := {}) -> Dictionary:
	var c := {"card_number": "2", "card_count": "5", "current_bid": str(current), "high_bidder": "Emperor" if current > 0 else "",
		"still_in": "Fremen,Emperor,Spacing Guild", "spice": str(spice), "hand": "1", "hand_limit": "4"}
	c.merge(extra, true)
	return {"topic": "bidding.bid", "kind": "int", "actor_index": 2, "int_min": 0, "int_max": spice, "context": c}

func _test() -> Variant:
	var view = BiddingView.new()
	view.size = Vector2(1200, 900)
	root.add_child(view)
	var got := [""]
	view.submitted.connect(func(v): got[0] = v)

	# History from the auction's events; a new card clears it.
	view.handle_event({"type": "BIDDING_STARTED", "phase": "BIDDING", "message": "Card 1 of 5 up for auction"})
	view.handle_event({"type": "BID_PLACED", "phase": "BIDDING", "message": "Harkonnen bids 3"})
	view.handle_event({"type": "BIDDING_STARTED", "phase": "BIDDING", "message": "Card 2 of 5 up for auction"})
	view.handle_event({"type": "BID_PLACED", "phase": "BIDDING", "message": "Emperor bids 4"})
	view.handle_event({"type": "PLAYER_PASSED", "phase": "BIDDING", "message": "Atreides passes"})
	view.handle_event({"type": "PLAYER_PASSED", "phase": "SHIP_AND_MOVE", "message": "Atreides neither ships nor moves"})
	_check(view.history == ["Emperor bids 4", "Atreides passes"], "the history is this card's bids and passes (%s)" % [view.history])

	_check(view.handles({"topic": "bidding.bid"}) and not view.handles({"topic": "ship.count"}), "it handles bid questions only")
	view.show_decision(_req(4, 10))
	_check(view.visible and view._title.text == "Auction · card 2 of 5", "the title names the card (%s)" % view._title.text)
	_check(view._bid_big.text == "4" and view._bid_by.text.contains("Emperor"), "the high bid and bidder are shown")
	_check(_bid_buttons(view) == [5, 6, 9], "quick bids: +1, +2, +5 (%s)" % [_bid_buttons(view)])
	_check(view._slider.min_value == 5 and view._slider.max_value == 10, "the slider runs from the minimum raise to your spice")
	_check(_cards(view).is_empty(), "the card is face down for Fremen")
	_press_bid(view, 6)
	_check(got[0] == "6" and not view.visible, "a quick bid answers with its amount")

	view.show_decision(_req(4, 6))
	_check(_bid_buttons(view) == [5, 6], "quick bids above your spice aren't offered (%s)" % [_bid_buttons(view)])
	view.press_primary()
	_check(got[0] == "0", "Pass answers 0")

	# A Karama lets you bid past your means: what you have is still shown.
	view.show_decision(_req(4, 14, {"spice": "3", "karama": "1"}))
	_check(view._you.text.contains("You have 3 spice") and view._you.text.contains("Karama"),
		"with a Karama, your spice and the Karama are shown (%s)" % view._you.text)
	_check(view._slider.max_value == 14, "and the slider goes past your spice")

	view.show_decision(_req(0, 10, {"card": "Lasgun"}))
	_check(_cards(view) == ["Lasgun"], "Atreides see the card (prescience)")
	_check(view._bid_by.text == "No bid yet" and _bid_buttons(view) == [1, 2, 5], "no bid yet: bids start at 1")
	view._slider.value = 7
	view._answer(int(view._slider.value))
	_check(got[0] == "7", "the slider bids any amount")
	view.queue_free()

	# Between your bids the auction stays on screen, followed from its events.
	view = BiddingView.new()
	root.add_child(view)
	view.you = "Fremen"
	view.keep_open = true
	var ev := func(type: String, who: String, details := {}, secret := false):
		view.handle_event({"type": type, "phase": "BIDDING", "player_faction": who, "message": who + " " + type, "details": details,
			"private_message": "secret", "private_details": {"card": "Lasgun"}}, secret)
	ev.call("BIDDING_STARTED", "", {"card_number": "1", "card_count": "3", "bidders": "Fremen,Emperor,Harkonnen"})
	_check(view.auction_open() and not view.visible, "an auction starts")
	ev.call("BID_PLACED", "Emperor", {"bid": "3"})
	ev.call("PLAYER_PASSED", "Harkonnen")
	view.watch("You have 5 spice")
	_check(view.visible and not view.is_asking(), "watching asks nothing")
	_check(view._bid_big.text == "3" and view._bid_by.text.contains("Emperor"), "the bid so far")
	_check(view.auction.still_in == ["Fremen", "Emperor"], "who is still in (%s)" % [view.auction.still_in])
	_check(not view._controls.visible and view._waiting.text.contains("still bidding"), "no bid buttons, and where you stand")
	_check(_cards(view).is_empty(), "the card stays face down")
	var bid := _req(3, 10)
	view.show_decision(bid)
	_check(view.is_asking() and view._controls.visible, "your turn: the buttons are back")
	_press_bid(view, 4)
	_check(view.visible and not view.is_asking(), "after your bid it stays open")
	ev.call("CARD_WON", "Fremen", {"card_number": "1", "price": "4"}, true)
	view.watch()
	_check(view._bid_by.text == "You win the card" and _cards(view) == ["Lasgun"], "you see the card you won")
	ev.call("BIDDING_STARTED", "", {"card_number": "2", "card_count": "3", "bidders": "Fremen,Emperor"})
	view.watch()
	_check(_cards(view).is_empty() and view._bid_big.text == "—", "the next card is face down again")
	view.handle_event({"type": "PHASE_STARTED", "phase": "REVIVAL"})
	_check(not view.auction_open(), "the next phase ends it")
	# Hot-seat: what one player sees doesn't stay for the next.
	view.you = ""
	ev.call("BIDDING_STARTED", "", {"card_number": "1", "card_count": "3", "bidders": "Atreides,Emperor"})
	bid = _req(0, 10)
	bid.context["card"] = "Shield"
	view.show_decision(bid)
	_check(_cards(view) == ["Shield"], "Atreides foresee the card while asked")
	_press_bid(view, 1)
	_check(_cards(view).is_empty() and view._you.text.is_empty(), "then it is face down, and their spice is gone")
	view.queue_free()

	# A real game as Fremen: every bid question is on the bidding screen.
	router.go("game", {"seed": 42, "players": 6, "mode": "play", "faction": 2}, false)
	await _until(func(): return current_scene != null and current_scene.has_method("asking"), 60)
	var game = current_scene
	var counts := {"screen": 0, "side": 0, "bid": 0}
	var ok := await _until(func():
		if game.is_game_over():
			return true
		var asked = game.asking()
		if asked == null:
			return false
		var topic := str(game.last_request.get("topic", ""))
		if asked == game.bidding_view:
			counts.screen += 1
			# Bid the minimum on some cards, pass on others.
			var bids := _bid_buttons(game.bidding_view)
			if counts.screen % 3 == 0 and not bids.is_empty():
				_press_bid(game.bidding_view, bids[0])
				counts.bid += 1
			else:
				game.bidding_view.press_primary()
			return false
		if asked == game.decision_panel and topic == "bidding.bid":
			counts.side += 1
		game.answer_default()
		return false, 20000)
	_check(ok, "the game reaches game over")
	_check(counts.screen > 0 and counts.bid > 0, "bids were made on the bidding screen (%d asked, %d bids)" % [counts.screen, counts.bid])
	_check(counts.side == 0, "no bid question went to the side panel (%d)" % counts.side)
	_check(game._log.get_parsed_text().contains("Fremen bids "), "your bids reach the log")
	return true

func _bid_buttons(view) -> Array:
	return view._quick.get_children().filter(func(b): return b.has_meta("bid") and not b.is_queued_for_deletion()).map(func(b): return int(b.get_meta("bid")))

func _press_bid(view, amount: int) -> void:
	for b in view._quick.get_children():
		if b.has_meta("bid") and int(b.get_meta("bid")) == amount:
			b.pressed.emit()
			return
	_check(false, "a Bid %d button exists" % amount)

func _cards(view) -> Array:
	return view._card_slot.get_children().filter(func(n): return n.has_meta("card") and not n.is_queued_for_deletion()).map(func(n): return n.get_meta("card"))

func _check(cond: bool, what: String) -> void:
	_checks += 1
	if not cond:
		_failures += 1
		print("  FAIL: ", what)

func _until(cond: Callable, max_frames: int) -> bool:
	for i in max_frames:
		if cond.call():
			return true
		await process_frame
	return cond.call()
