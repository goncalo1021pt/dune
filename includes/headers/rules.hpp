#pragma once

#include "settings.hpp"

#include <string>

// The rules a game can be played with (#122): one entry per switch in Game
// Setup's Custom rules, the Basic and Advanced presets, and JSON in and out.
// The catalog is the single list the UI builds its switches from.
namespace Rules {

// JSON object: {"<key>": bool | int, ...}, every rule.
std::string toJson(const GameFeatureSettings& s);

// Reads a JSON object (as above) on top of `base`. Unknown keys and wrong
// types throw std::invalid_argument; missing keys keep `base`'s value.
GameFeatureSettings fromJson(const std::string& json, const GameFeatureSettings& base = GameFeatureSettings());

// "basic", "advanced" or "custom".
std::string presetName(const GameFeatureSettings& s);

// {"rules": [{key, group, name, description, implemented, type, options?}],
//  "presets": {"basic": {...}, "advanced": {...}}}
std::string catalogJson();

}
