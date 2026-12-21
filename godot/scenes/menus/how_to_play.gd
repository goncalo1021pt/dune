extends Control

# How to Play: the goal, the turn's phases, the game screen, and the
# controls. Static reference for now; an interactive tutorial is later.
# Keep the rules text in step with the engine (srcs/), not the physical
# board game, wherever they differ.

const ControlsInfo := preload("res://scripts/ui/controls_info.gd")

const SAND := "#d9a75b"
const MUTED := "#8f8778"

const GOAL := """[font_size=26]Control three strongholds.[/font_size]

The five strongholds are [color=%s]Arrakeen, Carthag, Sietch Tabr, Habbanya Sietch[/color] and [color=%s]Tuek's Sietch[/color]. A faction that controls three of them at the end of a turn (the Mentat Pause) wins.

The game lasts [b]10 turns[/b]. If nobody has won by then, the [b]Fremen[/b] win if they (or nobody) hold Sietch Tabr and Habbanya Sietch and neither Harkonnen, Atreides nor Emperor hold Tuek's Sietch; otherwise the [color=%s]Spacing Guild[/color] wins. Without the Guild the Fremen win; without either, whoever holds the most strongholds wins (all of them if tied).

At the start the [color=%s]Bene Gesserit[/color] secretly predict a winner and a turn. If that faction wins on that turn (alone or with an ally), the Bene Gesserit win alone instead.

[b]Alliances.[/b] From turn 2, whenever Shai-Hulud appears in the Spice Blow there is a [b]Nexus[/b]: each faction may break its alliance, then propose one to a faction without an ally, who accepts or declines. An alliance is two factions, and everyone sees it. Allies may not enter a territory where their ally has forces (except the Polar Sink), so they never fight each other, and they [b]win together with 4 strongholds[/b] between them (3 if the rules say so). The Fremen's and the Spacing Guild's allies share their special victories. Some factions also help their ally in battle: Atreides may see one element of the ally's opponent's plan, the Bene Gesserit may Voice that opponent, and Harkonnen may reveal their traitors against it (the ally wins). The Fremen may protect their ally from sandworms and let them revive 3 forces for free; the Emperor may pay for up to 3 extra revivals of their ally's forces and give them spice (once a turn, as bidding starts). At the start of Bidding and of Ship and Move you choose how much of your spice your ally may use; they spend their own first. The Emperor is paid for cards and the Spacing Guild for shipments, so their ally pays with [i]their[/i] spice first: it comes straight back and can be used again. The Spacing Guild's ally ships at the Guild's half price and may cross-ship from one territory to another.

Up to six factions take part, each with its own abilities: Atreides, Harkonnen, Fremen, Emperor, Spacing Guild and Bene Gesserit. Game Setup picks which ones play (any two or more) and yours, or a random one.

[b]Rules.[/b] Game Setup picks the rules: the [b]Basic[/b] game, the [b]Advanced[/b] game (more spice, faction advantages such as Sardaukar, Fedaykin and Bene Gesserit advisors, and special Karama powers), or [b]Custom[/b], where you switch each rule on or off; hover over a rule to read it. Custom also offers [b]table rules[/b] (common variants, such as battles in the storm, Fremen moving through it, advisors staying with an ally, a Voice that names one exact card, or a Karama that stops a power for the whole phase) and [b]house rules[/b] (such as 3 extra Karama cards, trading Treachery Cards or giving spice as bidding starts, the Emperor backing another player's bids, or captured leaders that betray the Harkonnen to their own faction); both presets leave them off. With [b]Advanced combat[/b], each battle plan also sets how much spice you spend: every spice makes one force count fully and the rest count half (Fremen forces always count fully); you pay it win or lose, unless your traitor wins the battle. With the [b]Kwisatz Haderach[/b] rule, once the Atreides have lost 7 forces in battles it can join one of their leaders in one territory a turn: +2 strength, and that leader can't turn traitor; only a Lasgun/Shield explosion kills it, and it is then revived like a leader. With [b]Capture leaders[/b], the Harkonnen take a random leader from the loser of each battle they win: they kill it for 2 spice, or keep it to fight with once, after which it goes home. The game screen shows which rules are in play.

[b]Truthtrance[/b] makes another player answer one yes/no question truthfully, in front of everyone: whether they hold a card, whether a leader is their traitor, whether they have some amount of spice, or what the Bene Gesserit predicted. You can play it as Bidding or Ship and Move starts, and before the plans of your battles.

At the start every faction draws four [b]traitor[/b] cards and secretly keeps one: an enemy leader who works for them (Harkonnen keep all four). The other three leave the game, so those leaders are safe. Your faction panel shows your traitor and the leaders you know are not traitors. You may keep one of your own leaders, but it never helps."""

const PHASES := [
	["Storm", "Each faction has a marker at the edge of the board. The storm decides the [b]turn order[/b]: the faction whose marker it reaches next goes first, then around the board (a marker under the storm goes last). The markers and the table beside the board show the order. The storm moves 2 to 6 sectors around the board (two random 1-3 dials; the first storm is placed anywhere). Forces and spice in the desert sectors it passes or stops on are destroyed. Nobody can move or ship into the storm (except that, with their advanced storm advantage, the Fremen may ship reserves into it and lose half), and forces in it, or split by it within a territory, do not battle. The Shield Wall shelters the Imperial Basin, Arrakeen and Carthag. Once the storm's move is known, and after any Weather Control, a player with [b]Family Atomics[/b] and forces on or next to the Shield Wall (with no storm in between) may destroy it: the forces on it die, and the storm hits those three places like sand for the rest of the game."],
	["Spice Blow", "Spice cards are turned over until one shows a desert territory, where that much spice appears. A sandworm (Shai-Hulud) turned over first devours everything in the last territory spice appeared in (devoured forces go to the Tleilaxu Tanks); a second one in the same blow does nothing, unless the Fremen advanced advantage lets the Fremen send it anywhere in the sand. On the first turn sandworms are set aside and shuffled back. With the double Spice Blow this happens twice, on piles A and B, each worm striking its own pile's last territory. Before anyone moves, the Atreides see the top Spice card."],
	["CHOAM Charity", "Factions with 0 or 1 spice can collect charity to get back up to 2."],
	["Bidding", "Treachery cards are auctioned face down: bid spice for weapons, defenses and special cards. The bidding screen shows the high bid, who is still in and the bids so far; Pass, a quick bid, or any amount on the slider. With a [b]Karama[/b] you may bid more than you have: if you win, you spend the Karama and take the card without paying. The same card can also ship your forces at the Spacing Guild's half price, or stop one use of another faction's power."],
	["Revival", "Bring forces and leaders back from the Tleilaxu Tanks: your free forces, then as many as you choose to buy at 2 spice each, at most 3 a turn. Only one Sardaukar or Fedaykin can come back each turn. When none of your own leaders is left to fight, you may revive one leader a turn for its strength in spice, until all are back."],
	["Shipment & Movement", "Ship forces onto Arrakis (paying spice), then move them across the board. A stronghold already holding two other factions is closed: you can't ship into it or move into or through it. Any other territory takes any number of factions. When another faction ships from off-planet (the Fremen never do), the Bene Gesserit may send one force along for free: to the Polar Sink, or, with the advisors rule, as an advisor to the same territory."],
	["Battle", "Factions sharing a territory fight with a leader, dialled forces and treachery cards; the first in turn order picks whom to fight first and keeps fighting until one side is left. A leader fights in one territory per turn; with no leader or Cheap Hero left you still fight, with forces only and no cards. If your traitor card names the opposing leader, you can reveal it and win outright."],
	["Spice Collection", "Forces in a territory with spice collect it."],
	["Mentat Pause", "Victory is checked; then the next turn begins."],
]

const SCREEN := """[font_size=24]The board[/font_size]
Coloured circles are [b]forces[/b]: the faction's colour and how many are there. Orange circles are [b]spice[/b] with the amount. The numbered markers around the board are the factions in [b]turn order[/b]. The red wedge is the [b]storm[/b]. Hover over the board to see a territory's name.

[font_size=24]The side panel[/font_size]
At the top: the turn, the phase and where the storm is.
[color=%s]Decisions[/color] appear below: answer yes/no, pick a number, or choose an option ([i]Skip[/i] where that's allowed). When the question is about a place, the answers light up on the board: click one, or pick it from the list. [b]Shipping and moving[/b] are each planned in one go: choose where from, where to and how many forces in any order, change anything, then press Ship or Move. On the board, left-click chooses a place, and clicking your destination again adds a force; right-click takes one off. The board shows the plan before you confirm it. Against the AI you only answer for your own faction; the AI factions play in between, and the log shows what they did. In hot-seat, the panel says which faction is deciding.
Then each faction's spice, and the log of everything that happened.

[font_size=24]Reading cards, leaders and factions[/font_size]
Hover over any card, leader or faction, or its coloured name in the log, to preview it; click to see it large with its rules. A faction's sheet shows its abilities under the rules you are playing, and what everyone can see of it now. Where a click would choose it, as in battle or Game Setup, right-click instead. The game waits while you read, and nothing is answered.

[font_size=24]Reacting[/font_size]
When a card of yours could change what is about to happen, such as a [b]Karama[/b] that stops another faction's power, the [b]React[/b] button appears with a countdown. Press it to stop the clock and decide; otherwise the game goes on. Settings → Gameplay sets the time, or no limit. When several people share the screen, everyone is asked at every such moment, so it never shows who holds a card.

[font_size=24]Pace[/font_size]
Cards and dials are turned up before they change the board: what moves the storm, each Spice card, who receives charity. An auction stays on screen from the first bid to the last, and a battle between other factions plays out on the battle screen by itself. What only you may know, such as the Fremen's next Storm Card, is marked [i]Only you see this[/i].
The game shows one action at a time, with a caption over the board. [b]Pause[/b] (P) holds it, [b]Next[/b] (Space) moves on at once, and [b]Skip ahead[/b] (N) plays on until your next decision. Settings → Gameplay sets the speed, from Relaxed to Instant.

[font_size=24]Battles[/font_size]
When you fight, the [b]battle screen[/b] covers the board: you on the left, your opponent on the right. Your plan has four slots: leader, weapon, defense and dial. Click any of them, in any order, to choose or change it; a card already in one slot moves to the other when you pick it there. Dial your strength on the battle wheel (click or drag around it, or use the mouse wheel); the total under your slots follows. Nothing is final until you press [b]Submit battle plan[/b], except the one part Atreides prescience makes you commit first. Cards the Voice forbids are shown as blocked. Your opponent's plan stays hidden until both are revealed; then the result shows, and [b]Continue[/b] returns to the board.

[font_size=24]The menu[/font_size]
[b]Menu[/b] or [b]Esc[/b] pauses the game: resume, change settings or quit to the main menu."""

## What Back / Esc does (overlays may replace it).
var close_handler: Callable = func():
	if not await Router.back():
		Router.go("main_menu", {}, false)

@onready var _tabs: TabContainer = $Panel/Box/Tabs
@onready var _back: Button = $Panel/Box/Footer/Back

func _ready() -> void:
	_add_text_tab("Goal", GOAL % [SAND, SAND, SAND, SAND])
	var turn := "[font_size=24]Every turn runs through nine phases:[/font_size]\n\n"
	for i in PHASES.size():
		turn += "[color=%s][b]%d. %s[/b][/color]   %s\n\n" % [SAND, i + 1, PHASES[i][0], PHASES[i][1]]
	_add_text_tab("A turn", turn)
	_add_text_tab("The game screen", SCREEN % SAND)
	_add_controls_tab()
	_back.pressed.connect(func(): close_handler.call())
	_tabs.get_tab_bar().grab_focus.call_deferred()

func get_tab_titles() -> Array:
	var out := []
	for i in _tabs.get_tab_count():
		out.append(_tabs.get_tab_title(i))
	return out

func _add_text_tab(title: String, bbcode: String) -> void:
	var text := RichTextLabel.new()
	text.name = title
	text.bbcode_enabled = true
	text.text = bbcode
	text.scroll_active = true
	text.add_theme_constant_override("line_separation", 4)
	_tabs.add_child(_margin(text))
	_tabs.set_tab_title(_tabs.get_tab_count() - 1, title)

func _add_controls_tab() -> void:
	var grid := GridContainer.new()
	grid.columns = 2
	grid.add_theme_constant_override("h_separation", 48)
	grid.add_theme_constant_override("v_separation", 16)
	for b in ControlsInfo.BINDINGS:
		var what := Label.new()
		what.text = b[0]
		what.custom_minimum_size.x = 340
		var keys := Label.new()
		keys.text = b[1]
		keys.add_theme_color_override("font_color", Color(SAND))
		grid.add_child(what)
		grid.add_child(keys)
	_tabs.add_child(_margin(grid))
	_tabs.set_tab_title(_tabs.get_tab_count() - 1, "Controls")

func _margin(child: Control) -> MarginContainer:
	var m := MarginContainer.new()
	for side in ["left", "top", "right", "bottom"]:
		m.add_theme_constant_override("margin_" + side, 28)
	m.add_child(child)
	return m
