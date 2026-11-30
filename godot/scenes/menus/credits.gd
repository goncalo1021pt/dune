extends Control

# Credits: who made the game, the board game it's based on, the art the
# player installed, and the software it's built with; plus a Licenses tab
# with every notice the shipped components require.
#
# Shipped third-party code (keep in step with what's actually linked):
#   Godot Engine     - license and its own bundled components come from
#                      Engine.get_license_text() / get_copyright_info()
#   godot-cpp        - the GDExtension bindings (gdextension/, godot-cpp/)
#   nlohmann/json    - compiled into libdune (includes/third_party/nlohmann)
# doctest (includes/third_party/doctest) is test-only and not shipped.

const DuneSkin := preload("res://scripts/dune_skin.gd")

const SAND := "#d9a75b"
const MUTED := "#8f8778"

const MIT_BODY := """Permission is hereby granted, free of charge, to any person obtaining a copy of this software and associated documentation files (the "Software"), to deal in the Software without restriction, including without limitation the rights to use, copy, modify, merge, publish, distribute, sublicense, and/or sell copies of the Software, and to permit persons to whom the Software is furnished to do so, subject to the following conditions:

The above copyright notice and this permission notice shall be included in all copies or substantial portions of the Software.

THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY, FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM, OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE SOFTWARE."""

const BUNDLED := [
	{"name": "godot-cpp", "what": "C++ bindings for Godot's GDExtension API",
		"copyright": "Copyright (c) 2017-present Godot Engine contributors."},
	{"name": "JSON for Modern C++ (nlohmann/json)", "what": "JSON in the game engine library",
		"copyright": "Copyright (c) 2013-2023 Niels Lohmann <https://nlohmann.me>"},
]

## What Back / Esc does (overlays may replace it).
var close_handler: Callable = func():
	if not await Router.back():
		Router.go("main_menu", {}, false)

var _credits: RichTextLabel
var _licenses: RichTextLabel
var _mono: Font = _make_mono_font()

# License texts are laid out for fixed-width fonts (MPL-2.0 draws its
# sections in asterisk boxes), so they render in the system monospace font.
# SystemFont falls back to the default font if none of these exist.
static func _make_mono_font() -> Font:
	var f := SystemFont.new()
	f.font_names = PackedStringArray(["DejaVu Sans Mono", "Liberation Mono", "Consolas", "Menlo", "Courier New", "monospace"])
	return f

@onready var _tabs: TabContainer = $Panel/Box/Tabs
@onready var _back: Button = $Panel/Box/Footer/Back

func _ready() -> void:
	_credits = _add_tab("Credits")
	_licenses = _add_tab("Licenses")
	_write_credits()
	_write_licenses()
	_back.pressed.connect(func(): close_handler.call())
	_tabs.get_tab_bar().grab_focus.call_deferred()

## Plain text of a tab, for tests.
func get_tab_text(title: String) -> String:
	return (_credits if title == "Credits" else _licenses).get_parsed_text()

# --- Content ---

func _write_credits() -> void:
	var t := _credits
	_heading(t, "DUNE", 40)
	t.append_text("[color=%s]A game by[/color] goncalo1021pt\n\n" % MUTED)

	_heading(t, "The board game")
	t.append_text("Based on [b]Dune[/b], the board game designed by Bill Eberle, Jack Kittredge and Peter Olotka, first published by Avalon Hill in 1979 and republished by Gale Force Nine in 2019, after Frank Herbert's novel.\n\n")
	t.append_text("[color=%s]This is an unofficial fan project. It is not affiliated with or endorsed by Gale Force Nine, Avalon Hill or the Herbert estate.[/color]\n\n" % MUTED)

	_heading(t, "Board art")
	var skins := DuneSkin.list_skin_files().filter(func(p): return p.begins_with("res://assets/"))
	if skins.is_empty():
		t.append_text("The board is drawn by the game itself. No art packs are installed.\n\n")
	else:
		t.append_text("The board and token art comes from skin packs you installed yourself (from treachery.online, using Gale Force Nine artwork). It is not part of this game and is not distributed with it.\n")
		t.append_text("[color=%s]Installed: %s[/color]\n\n" % [MUTED, ", ".join(skins.map(func(p): return p.get_file().get_basename()))])

	_heading(t, "Built with")
	var v := Engine.get_version_info()
	t.append_text("[b]Godot Engine[/b] %s, [url=https://godotengine.org]godotengine.org[/url]\n" % v.get("string", ""))
	for b in BUNDLED:
		t.append_text("[b]%s[/b] — %s\n" % [b.name, b.what])
	t.append_text("\n[color=%s]Their licenses are in the Licenses tab.[/color]\n" % MUTED)

func _write_licenses() -> void:
	var t := _licenses
	_heading(t, "Godot Engine")
	_license_text(t, Engine.get_license_text())
	for b in BUNDLED:
		_heading(t, b.name)
		_license_text(t, "MIT License\n\n%s\n\n%s" % [b.copyright, MIT_BODY])

	# Godot's own third-party components and their license texts.
	_heading(t, "Components bundled in Godot Engine")
	for info in Engine.get_copyright_info():
		var licenses := []
		var copyrights := []
		for part in info.get("parts", []):
			if not licenses.has(part.get("license", "")):
				licenses.append(part.get("license", ""))
			for c in part.get("copyright", []):
				copyrights.append(c)
		t.append_text("[b]%s[/b]  [color=%s]%s[/color]\n" % [str(info.get("name", "")).replace("[", "[lb]"), MUTED, ", ".join(licenses)])
		for c in copyrights:
			t.add_text("  © %s\n" % c)
	t.add_text("\n")
	var texts: Dictionary = Engine.get_license_info()
	var names := texts.keys()
	names.sort()
	for n in names:
		_heading(t, str(n), 20)
		_license_text(t, str(texts[n]))

# --- Helpers ---

func _add_tab(title: String) -> RichTextLabel:
	var m := MarginContainer.new()
	m.name = title
	for side in ["left", "top", "right", "bottom"]:
		m.add_theme_constant_override("margin_" + side, 28)
	var t := RichTextLabel.new()
	t.bbcode_enabled = true
	t.scroll_active = true
	t.selection_enabled = true
	t.meta_clicked.connect(func(meta): OS.shell_open(str(meta)))
	m.add_child(t)
	_tabs.add_child(m)
	return t

# Verbatim license text in the monospace font, never through BBCode.
func _license_text(t: RichTextLabel, text: String) -> void:
	t.push_font(_mono, 15)
	t.add_text(text.strip_edges(false, true) + "\n\n")
	t.pop()

# Headings through the push/pop API so license text never goes through the
# BBCode parser (it may contain square brackets).
func _heading(t: RichTextLabel, text: String, size := 26) -> void:
	t.push_font_size(size)
	t.push_color(Color(SAND))
	t.add_text(text)
	t.pop()
	t.pop()
	t.add_text("\n")
