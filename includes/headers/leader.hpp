#pragma once

#include <string>

struct Leader {
	std::string name;
	int power;          // 1-10
	bool hasBattled;    // true if leader has already battled this turn
	std::string battleTerritory;   // where it fought this turn (it may fight again there only)

	Leader(const std::string& leaderName = "default_leader_1", int p = 1);

	// Static factory for default leaders
	static Leader createDefault(int level);
	static Leader createForFaction(const std::string& factionName, int level);
};

