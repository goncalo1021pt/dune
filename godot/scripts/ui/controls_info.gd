extends RefCounted

# The game's controls, in one place: shown by How to Play and by the
# Settings Controls tab. Update this when an input changes.

const BINDINGS := [
	["Select / press", "Left click, Enter, gamepad A"],
	["Move between options", "Arrow keys, gamepad D-pad"],
	["Back / skip intro", "Esc"],
	["Pause the game", "Esc, or the Menu button"],
	["Next action / hold the game / skip ahead", "Space / P / N, or the buttons in the side panel"],
	["Toggle fullscreen", "F11 or Alt+Enter"],
	["See a territory's name", "Hover over the board"],
	["Answer with a place", "Click a highlighted territory or sector on the board"],
	["React with a card", "R, or the React button, before the countdown ends; Space lets it happen"],
	["Plan a shipment or move", "Left-click the board to choose places and add a force, right-click to take one off"],
	["Back a step (where offered)", "Right-click the board, Backspace, or ← Back"],
	["Read a card, leader or faction", "Hover over it; click (or right-click a choice) to see it large"],
	["Show where a log line happened", "Click the line in the log"],
	["Choose a number", "Drag the slider, −/+, Min/Max, then Enter"],
	["Switch tabs", "Ctrl+Tab, or click the tab"],
]
