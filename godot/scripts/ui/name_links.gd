extends RefCounted

# Card, leader and faction names as links, for any RichTextLabel (the log,
# prompts...): hovering one previews it, clicking it opens the inspector.
#
#   const NameLinks := preload("res://scripts/ui/name_links.gd")
#   NameLinks.watch(rich_text)                      # once
#   rich_text.text = NameLinks.link(bbcode)         # "[url=card:Lasgun]..."
#
# It only links names already in the text, so it can't reveal anything.

const GameData := preload("res://scripts/game/game_data.gd")

const FactionInfo := preload("res://scripts/game/faction_info.gd")

const FACTION_COLOR := Color("#d9a75b")
const LEADER_COLOR := Color("#b8c7d9")

static var _names: RegEx = null

## `bbcode` with every card, leader and faction name turned into a link. Text with
## "[" in it must be escaped already (escape()).
static func link(bbcode: String) -> String:
	if _names == null:
		_names = _build_regex()
	var out := ""
	var at := 0
	for m in _names.search_all(bbcode):
		out += bbcode.substr(at, m.get_start() - at) + _link_one(m.get_string())
		at = m.get_end()
	return out + bbcode.substr(at)

## Plain engine text, safe to put in a RichTextLabel.
static func escape(text: String) -> String:
	return text.replace("[", "[lb]")

## What a link's meta names: {kind: "card" | "leader" | "faction", name}, or {} for any
## other link (a territory in the log).
static func target_of(meta: Variant) -> Dictionary:
	var parts := str(meta).split(":", true, 1)
	if parts.size() != 2 or not parts[0] in ["card", "leader", "faction"]:
		return {}
	return {"kind": parts[0], "name": parts[1].uri_decode()}

## Connects a RichTextLabel's name links to the inspector.
static func watch(text: RichTextLabel) -> void:
	# Looked up, not named: tests preload screens before autoloads exist.
	var inspector: Node = Engine.get_main_loop().root.get_node("Inspector")
	text.meta_underlined = false   # the colour marks them: thin underlines vanish when the UI is scaled down
	text.meta_hover_started.connect(func(meta):
		inspector.hover_link(text, target_of(meta)))
	text.meta_hover_ended.connect(func(_meta):
		inspector.hover_link(text, {}))
	text.meta_clicked.connect(func(meta):
		var t := target_of(meta)
		if not t.is_empty():
			inspector.open(t))

static func _link_one(found: String) -> String:
	var kind := "card"
	var color := GameData.kind_color(GameData.card(found).kind).lightened(0.45)
	if FactionInfo.names().has(found):
		kind = "faction"
		color = FACTION_COLOR
	elif GameData.leader_power(found) > 0:
		kind = "leader"
		color = LEADER_COLOR
	return "[url=%s:%s][color=#%s]%s[/color][/url]" % [kind, found.uri_encode(), color.to_html(false), found]

static func _build_regex() -> RegEx:
	var names: Array = GameData.card_names() + GameData.leader_names() + FactionInfo.names()
	names.sort_custom(func(a, b): return a.length() > b.length())   # the longest name wins
	var parts := names.map(func(n): return n.replace(".", "\\."))
	# "Shield Wall" is a territory, not the Shield card.
	return RegEx.create_from_string("\\b(?:%s)\\b(?! Wall)" % "|".join(parts))
