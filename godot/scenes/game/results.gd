extends Control

# Results: who won and how, turns played, final spice. Opened by the game
# screen with its results_params():
#   {winner, message, turns, spice: [{faction, spice}], seed, players, mode}
# Play again starts the same setup with a new seed; Main menu goes home.
# Later this shows the saved match record and stats (#48, #49).

const MUTED := Color(0.561, 0.529, 0.471)
const SAND := Color(0.851, 0.655, 0.357)

var params: Dictionary = {}

@onready var _winner: Label = $Panel/Box/Winner
@onready var _how: Label = $Panel/Box/How
@onready var _message: Label = $Panel/Box/Message
@onready var _facts: Label = $Panel/Box/Facts
@onready var _spice: GridContainer = $Panel/Box/Spice
@onready var _again: Button = $Panel/Box/Footer/Again
@onready var _menu: Button = $Panel/Box/Footer/Menu

func on_route(p: Dictionary) -> void:
	params = p

func _ready() -> void:
	var winner := str(params.get("winner", ""))
	var you := str(params.get("you", ""))
	if not you.is_empty():
		_winner.text = ("You won" if winner == you else ("%s wins" % winner if not winner.is_empty() else "No winner"))
	else:
		_winner.text = ("%s wins" % winner) if not winner.is_empty() else "No winner"
	_how.text = victory_type(str(params.get("message", "")), winner)
	_message.text = str(params.get("message", ""))
	_message.visible = not _message.text.is_empty()
	_facts.text = "%d turns   ·   %d players   ·   seed %d   ·   %s" % [
		int(params.get("turns", 0)), int(params.get("players", 0)), int(params.get("seed", 0)),
		_mode_text(str(params.get("mode", "play")), you)]
	_fill_spice(params.get("spice", []), winner)
	_again.pressed.connect(play_again)
	_menu.pressed.connect(func(): Router.go("main_menu", {}, false))
	_again.grab_focus.call_deferred()

## Human-readable victory type from the engine's GAME_ENDED message.
static func victory_type(message: String, winner: String) -> String:
	if winner.is_empty():
		return "The game reached its last turn without a victory."
	var m := message.to_lower()
	if m.contains("prediction"):
		return "Bene Gesserit prediction came true"
	if m.contains("special victory"):
		return "Special victory: no one controlled enough strongholds"
	if m.contains("controls") or m.contains("cities"):
		return "Stronghold victory"
	return "Victory"

static func _mode_text(mode: String, you: String) -> String:
	match mode:
		"play": return "you played %s" % you if not you.is_empty() else "you played"
		"hotseat": return "hot-seat"
		_: return "AI game"

func play_again() -> void:
	Router.go("game", {
		"seed": randi_range(1, 999999),
		"players": int(params.get("players", 6)),
		"mode": str(params.get("mode", "play")),
		"faction": int(params.get("faction", 0)),
	}, false)

# Esc from the results goes home rather than back into a finished game.
func on_back_requested() -> bool:
	Router.go("main_menu", {}, false)
	return true

func _fill_spice(rows: Array, winner: String) -> void:
	var sorted := rows.duplicate()
	sorted.sort_custom(func(a, b): return int(a.spice) > int(b.spice))
	var you := str(params.get("you", ""))
	for r in sorted:
		var name := Label.new()
		name.text = str(r.faction) + ("  (you)" if str(r.faction) == you else "")
		var amount := Label.new()
		amount.text = str(int(r.spice))
		amount.horizontal_alignment = HORIZONTAL_ALIGNMENT_RIGHT
		amount.custom_minimum_size.x = 80
		if str(r.faction) == winner:
			name.add_theme_color_override("font_color", SAND)
			amount.add_theme_color_override("font_color", SAND)
		_spice.add_child(name)
		_spice.add_child(amount)
