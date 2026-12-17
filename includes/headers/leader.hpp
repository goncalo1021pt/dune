#pragma once

#include <string>

struct Leader {
	std::string name;
	int power;          // 1-10
	bool hasBattled;    // true if leader has already battled this turn
	std::string battleTerritory;   // where it fought this turn (it may fight again there only)

	// Captured by the Harkonnen: the player it belongs to (-1 = not captured),
	// and whether its captor has fought with it (it then goes home).
	int capturedFrom = -1;
	bool usedByCaptor = false;
	// Killed in secret by its captor: only its owner and the Harkonnen know
	// which leader it is. Over when it is revived.
	bool faceDown = false;

	Leader(const std::string& leaderName = "default_leader_1", int p = 1);

	// Static factory for default leaders
	static Leader createDefault(int level);
	static Leader createForFaction(const std::string& factionName, int level);
};

