#pragma once

#include <vector>
#include <string>
#include <memory>
#include "settings.hpp"
#include "leader.hpp"
#include "factions/faction_ability.hpp"

// Forward declarations
enum class faction;

// Unit count tracking (normal + elite)
struct UnitCount {
	int normal = 0;
	int elite = 0;
	
	int total() const { return normal + elite; }
};

class Player {
	private:
		std::string factionName;
		int factionIndex;
		int homeSectorIndex;	

		int spice;

		UnitCount reserveUnits;
		UnitCount deployedUnits;
		UnitCount destroyedUnits;
		int freeReviveModifier;

		std::vector<Leader> aliveLeaders;
		std::vector<Leader> deadLeaders;
		// Leader revival (#118): opens when none of the player's own leaders
		// is left to fight, and stays open until every dead leader is back.
		bool leaderRevivalOpen = false;

		std::vector<std::string> treacheryCards;

		std::vector<std::string> traitorCards;
		std::vector<std::string> traitorsDiscarded;

		std::unique_ptr<FactionAbility> ability;

	public:
		Player(int factionIndex, const std::string& factionName);
		~Player();

		// Faction ability
		void setFactionAbility(std::unique_ptr<FactionAbility> a);
		FactionAbility* getFactionAbility() const;

		// Getters
		int getFactionIndex() const;
		const std::string& getFactionName() const;
		int getHomeSector() const;
		int getSpice() const;
		int getUnitsReserve() const;
		int getEliteUnitsReserve() const;
		int getUnitsDeployed() const;
		int getEliteUnitsDeployed() const;
		int getUnitsDestroyed() const;
		int getEliteUnitsDestroyed() const;
		int getTotalUnits() const;
		int getFreeRevivesPerTurn() const;

		// Resource management
		void addSpice(int amount);
		void removeSpice(int amount);
		void setSpice(int amount);  // Set spice directly (for initialization)
		void deployUnits(int count);
		void recallUnits(int count);
		void destroyUnits(int count);
		void reviveUnits(int count);
		void setUnitsReserve(int amount);  // Set reserve units directly (for initialization)
		void deployEliteUnits(int count);
		void recallEliteUnits(int count);
		void destroyEliteUnits(int count);
		void reviveEliteUnits(int count);
		void setEliteUnitsReserve(int amount);  // Set elite reserve units directly (for initialization)
		void setFreeReviveModifier(int modifier);

		// Card management
		void addTreacheryCard(const std::string& card);
		void removeTreacheryCard(const std::string& card);
		const std::vector<std::string>& getTreacheryCards() const;
		void addTraitorCard(const std::string& card);
		void removeTraitorCard(const std::string& card);
		const std::vector<std::string>& getTraitorCards() const;
		// Traitor cards drawn at setup but not kept: those leaders are no
		// one's traitor (the cards leave the game). Known only to this player.
		void addDiscardedTraitor(const std::string& card);
		const std::vector<std::string>& getDiscardedTraitors() const;

		// Leader management
		void addLeader(const Leader& leader);
		void killLeader(size_t aliveIndex);
		// A leader of this player that died while captured (Harkonnen).
		void addDeadLeader(const Leader& leader);
		void reviveLeader(size_t deadIndex);
		// Whether the Revival phase may revive one of this player's leaders.
		bool canReviveLeader();
		const std::vector<Leader>& getAliveLeaders() const;
		std::vector<Leader>& getAliveLeadersMutable();
		const std::vector<Leader>& getDeadLeaders() const;
		void markLeaderBattled(size_t aliveLeaderIndex, const std::string& territory = "");
		void resetLeaderBattleStatus();
};
