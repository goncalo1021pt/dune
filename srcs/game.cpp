#include "game.hpp"
#include "rules.hpp"
#include "leader.hpp"
#include "logger/console_event_logger.hpp"
#include "logger/bus_bridge_logger.hpp"
#include "interaction/tty_adapter.hpp"
#include "phases/phase_context.hpp"
#include "phases/storm_phase.hpp"
#include "phases/spice_blow_phase.hpp"
#include "phases/ship_and_move_phase.hpp"
#include "phases/spice_collection_phase.hpp"
#include "phases/choam_charity_phase.hpp"
#include "phases/revival_phase.hpp"
#include "phases/bidding_phase.hpp"
#include "phases/battle_phase.hpp"
#include "phases/mentat_pause_phase.hpp"
#include "factions/atreides_ability.hpp"
#include "factions/harkonnen_ability.hpp"
#include "factions/fremen_ability.hpp"
#include "factions/emperor_ability.hpp"
#include "factions/spacing_guild_ability.hpp"
#include "factions/bene_gesserit_ability.hpp"
#include <iostream>
#include <algorithm>

static std::string getPhaseName(gamePhase phase) {
	switch (phase) {
		case gamePhase::STORM: return "STORM";
		case gamePhase::SPICE_BLOW: return "SPICE_BLOW";
		case gamePhase::CHOAM_CHARITY: return "CHOAM_CHARITY";
		case gamePhase::BIDDING: return "BIDDING";
		case gamePhase::REVIVAL: return "REVIVAL";
		case gamePhase::SHIP_AND_MOVE: return "SHIP_AND_MOVE";
		case gamePhase::BATTLE: return "BATTLE";
		case gamePhase::SPICE_COLLECTION: return "SPICE_COLLECTION";
		case gamePhase::MENTAT_PAUSE: return "MENTAT_PAUSE";
		default: return "UNKNOWN";
	}
}

// As the players read it.
static std::string getPhaseTitle(gamePhase phase) {
	switch (phase) {
		case gamePhase::STORM: return "Storm";
		case gamePhase::SPICE_BLOW: return "Spice Blow";
		case gamePhase::CHOAM_CHARITY: return "CHOAM Charity";
		case gamePhase::BIDDING: return "Bidding";
		case gamePhase::REVIVAL: return "Revival";
		case gamePhase::SHIP_AND_MOVE: return "Shipment and Movement";
		case gamePhase::BATTLE: return "Battle";
		case gamePhase::SPICE_COLLECTION: return "Spice Collection";
		case gamePhase::MENTAT_PAUSE: return "Mentat Pause";
		default: return "";
	}
}

Game::Game(int numPlayers, unsigned int seed, bool interactive, GameFeatureSettings featureSettings,
	std::vector<std::string> factions)
	: turnNumber(0), currentPhase(gamePhase::STORM), turnOrder(), currentPlayerIndex(0),
	  players(), playerCount(numPlayers), stormSector(0), lastStormCard(0),
	  nextStormCard(0), hasNextStormCard(false), stormDeck(),
	  playerTokenSectors(), _map(), rng(seed), initialSeed(seed),
	  spiceDeck(rng), beneGesseritCharity(false),
	  treacheryDeck(rng), traitorDeck(rng), phases(), interactiveMode(interactive),
	  eventBus(),
	  eventLogger(std::make_unique<BusBridgeLogger>(
		  std::make_unique<ConsoleEventLogger>(), eventBus)),
	  gameEnded(false),
	  featureSettings(featureSettings) {
	if (interactive) {
		interactionAdapter = std::make_unique<TtyAdapter>();
	}
	
	if (playerCount < MIN_PLAYERS || playerCount > MAX_PLAYERS) {
		throw std::invalid_argument("Number of players must be between " + 
			std::to_string(MIN_PLAYERS) + " and " + std::to_string(MAX_PLAYERS));
	}
	
	// Seat i plays factions[i] (#121). Seats are player indices everywhere
	// else; faction powers follow the faction, never the seat.
	if (factions.empty()) {
		for (int i = 0; i < playerCount; ++i) factions.push_back(FACTION_NAMES[i]);
	}
	if (static_cast<int>(factions.size()) != playerCount) {
		throw std::invalid_argument("Expected one faction per player");
	}
	std::vector<int> factionIds;
	for (const std::string& name : factions) {
		auto it = std::find(FACTION_NAMES.begin(), FACTION_NAMES.end(), name);
		if (it == FACTION_NAMES.end()) throw std::invalid_argument("Unknown faction: " + name);
		const int id = static_cast<int>(it - FACTION_NAMES.begin());
		if (std::find(factionIds.begin(), factionIds.end(), id) != factionIds.end()) {
			throw std::invalid_argument("Faction chosen twice: " + name);
		}
		factionIds.push_back(id);
	}

	for (int i = 0; i < playerCount; ++i) {
		const int f = factionIds[static_cast<size_t>(i)];
		players.push_back(new Player(i, FACTION_NAMES[f]));
		
		// Initialize faction-specific leaders from CSV data
		switch (f) {
			case (int)faction::ATREIDES:
				players.back()->addLeader(Leader("Thufir Hawat", 5));
				players.back()->addLeader(Leader("Lady Jessica", 5));
				players.back()->addLeader(Leader("Gurney Halleck", 4));
				players.back()->addLeader(Leader("Duncan Idaho", 2));
				players.back()->addLeader(Leader("Dr. Wellington Yueh", 1));
				break;
			case (int)faction::HARKONNEN:
				players.back()->addLeader(Leader("Feyd-Rautha", 6));
				players.back()->addLeader(Leader("Beast Rabban", 4));
				players.back()->addLeader(Leader("Piter de Vries", 3));
				players.back()->addLeader(Leader("Captain Iakin Nefud", 2));
				players.back()->addLeader(Leader("Umman Kudu", 1));
				break;
			case (int)faction::FREMEN:
				players.back()->addLeader(Leader("Stilgar", 7));
				players.back()->addLeader(Leader("Chani", 6));
				players.back()->addLeader(Leader("Otheym", 5));
				players.back()->addLeader(Leader("Shadout Mapes", 3));
				players.back()->addLeader(Leader("Jamis", 2));
				break;
			case (int)faction::EMPEROR:
				players.back()->addLeader(Leader("Hasimir Fenring", 6));
				players.back()->addLeader(Leader("Captain Aramsham", 5));
				players.back()->addLeader(Leader("Caid", 3));
				players.back()->addLeader(Leader("Burseg", 3));
				players.back()->addLeader(Leader("Bashar", 2));
				break;
			case (int)faction::SPACING_GUILD:
				players.back()->addLeader(Leader("Staban Tuek", 5));
				players.back()->addLeader(Leader("Master Bewt", 3));
				players.back()->addLeader(Leader("Esmar Tuek", 3));
				players.back()->addLeader(Leader("Soo-Soo Sook", 2));
				players.back()->addLeader(Leader("Guild Rep", 1));
				break;
			case (int)faction::BENE_GESSERIT:
				players.back()->addLeader(Leader("Alia", 5));
				players.back()->addLeader(Leader("Margot Lady Fenring", 5));
				players.back()->addLeader(Leader("Mother Ramallo", 5));
				players.back()->addLeader(Leader("Princess Irulan", 5));
				players.back()->addLeader(Leader("Wanna Yueh", 5));
				break;
		}
		
		// Assign faction ability
		switch (f) {
			case (int)faction::ATREIDES: players.back()->setFactionAbility(std::make_unique<AtreidesAbility>()); break;
			case (int)faction::HARKONNEN: players.back()->setFactionAbility(std::make_unique<HarkonnenAbility>()); break;
			case (int)faction::FREMEN: players.back()->setFactionAbility(std::make_unique<FremenAbility>()); break;
			case (int)faction::EMPEROR: players.back()->setFactionAbility(std::make_unique<EmperorAbility>()); break;
			case (int)faction::SPACING_GUILD: players.back()->setFactionAbility(std::make_unique<SpacingGuildAbility>()); break;
			case (int)faction::BENE_GESSERIT: players.back()->setFactionAbility(std::make_unique<BeneGesseritAbility>()); break;
		}
		
		// Call faction setup for starting spice/units customization
		if (players.back()->getFactionAbility()) {
			players.back()->getFactionAbility()->setupAtStart(players.back());
		}
	}

	initializePhases();
}

Game::~Game() {
	for (auto p : players) {
		delete p;
	}
	players.clear();
}

// Getter implementations
int Game::getPlayerCount() const { 
	return playerCount; 
}

int Game::getTurnNumber() const { 
	return turnNumber; 
}

int Game::getStormSector() const {
	return stormSector;
}

int Game::getLastStormCard() const {
	return lastStormCard;
}

int Game::getNextStormCard() const {
	if (!hasNextStormCard) {
		return 0;
	}
	return nextStormCard;
}

void Game::dealTraitors(PhaseContext& ctx) {
	constexpr int DRAWN = 4;
	// Leader power by name, across every faction in play (for the AI's pick).
	auto leaderPower = [&](const std::string& name) {
		for (int p = 0; p < playerCount; ++p) {
			for (const Leader& l : players[p]->getAliveLeaders()) {
				if (l.name == name) return l.power;
			}
		}
		return 0;
	};

	for (int i = 0; i < playerCount; ++i) {
		Player* player = players[i];
		std::vector<traitorCard> drawn;
		for (int d = 0; d < DRAWN; ++d) drawn.push_back(traitorDeck.drawCard());

		FactionAbility* ability = player->getFactionAbility();
		if (ability && ability->keepsAllTraitorCards() && featureSettings.harkonnenTraitorRedraw) {
			// House rule (#124): with 2+ of their own leaders, they may draw again.
			int own = 0;
			for (const auto& c : drawn) own += (c.faction == player->getFactionName()) ? 1 : 0;
			if (own >= 2 && ctx.askYesNo(i, "setup.traitor_redraw",
					player->getFactionName() + ", " + std::to_string(own) +
						" of your traitor cards are your own leaders. Put all " + std::to_string(DRAWN) +
						" back and draw again?",
					true, {{"own", std::to_string(own)}})) {
				traitorDeck.returnLast(DRAWN);
				drawn.clear();
				for (int d = 0; d < DRAWN; ++d) drawn.push_back(traitorDeck.drawCard());
				ctx.announce(EventType::FACTION_ABILITY_USED,
					player->getFactionName() + " draw their traitor cards again", player->getFactionName());
			}
		}
		if (ability && ability->keepsAllTraitorCards()) {
			std::string names;
			std::string traitorNames;
			for (const auto& c : drawn) {
				traitorNames += (traitorNames.empty() ? "" : ",") + c.name;
				player->addTraitorCard(c.name);
				names += (names.empty() ? "" : ", ") + c.name;
			}
			ctx.announceSecret(EventType::FACTION_ABILITY_USED,
				player->getFactionName() + " keep all " + std::to_string(DRAWN) + " traitor cards",
				player->getFactionName() + " keep all " + std::to_string(DRAWN) + " traitor cards: " + names,
				{i}, player->getFactionName(), "", {{"traitors", std::to_string(DRAWN)}}, {{"traitors", traitorNames}});
			continue;
		}

		// You may keep any of the 4, even one of your own leaders (it has no
		// effect: you never fight yourself). The AI prefers an opposing leader.
		const std::vector<traitorCard>& candidates = drawn;

		size_t pick = 0;
		if (IInteractionAdapter* adapter = ctx.adapterFor(i)) {
			DecisionRequest req;
			req.kind = "select";
			req.actor_index = i;
			req.topic = "setup.traitor";
			req.prompt = player->getFactionName() +
				", choose your traitor (a leader secretly working for you):";
			for (const auto& c : candidates) req.options.push_back(c.name);
			req.allow_none = false;
			auto resp = adapter->requestDecision(req);
			if (resp && resp->valid) {
				for (size_t k = 0; k < candidates.size(); ++k) {
					if (candidates[k].name == resp->payload_json) { pick = k; break; }
				}
			}
		} else {
			// AI: the strongest opposing leader (first on ties); its own only
			// if it drew nothing else.
			auto score = [&](const traitorCard& c) {
				return (c.faction == player->getFactionName() ? -100 : 0) + leaderPower(c.name);
			};
			for (size_t k = 1; k < candidates.size(); ++k) {
				if (score(candidates[k]) > score(candidates[pick])) pick = k;
			}
		}
		player->addTraitorCard(candidates[pick].name);
		for (size_t k = 0; k < candidates.size(); ++k) {
			if (k != pick) player->addDiscardedTraitor(candidates[k].name);
		}
		std::string discarded;
		for (size_t k = 0; k < candidates.size(); ++k) {
			if (k != pick) discarded += (discarded.empty() ? "" : ", ") + candidates[k].name;
		}
		ctx.announceSecret(EventType::FACTION_ABILITY_USED,
			player->getFactionName() + " keep 1 traitor card",
			player->getFactionName() + " keep " + candidates[pick].name + " as traitor (not traitors: " + discarded + ")",
			{i}, player->getFactionName(), "", {{"traitors", "1"}}, {{"traitors", candidates[pick].name}});
	}
}

void Game::setHumanSeats(const std::vector<bool>& seats) {
	humanSeats.assign(static_cast<size_t>(playerCount), false);
	for (size_t i = 0; i < seats.size() && i < humanSeats.size(); ++i) {
		humanSeats[i] = seats[i];
	}
}

const std::vector<bool>* Game::humanSeatsForContext() const {
	return humanSeats.empty() ? nullptr : &humanSeats;
}

bool Game::isHumanSeat(int playerIndex) const {
	if (!interactionAdapter) return false;
	if (playerIndex < 0 || playerIndex >= playerCount) return false;
	return humanSeats.empty() || humanSeats[static_cast<size_t>(playerIndex)];
}

bool Game::isInteractiveMode() const {
	return interactiveMode;
}

void Game::setInteractionAdapter(std::unique_ptr<IInteractionAdapter> adapter) {
	interactionAdapter = std::move(adapter);
}

void Game::initializeGame() {
	if (eventLogger) {
		eventLogger->logDebug("=== Initializing Dune Game ===");
		eventLogger->logDebug("Number of players: " + std::to_string(playerCount));
		eventLogger->logDebug("Loaded settings:");
		eventLogger->logDebug("  rules (" + Rules::presetName(featureSettings) + "): " + Rules::toJson(featureSettings));
	}
	
	_map.initializeMap();
	_map.setAdvisorsWithAlly(featureSettings.advisorsWithAlly);
	if (eventLogger) {
		eventLogger->logDebug("Map initialized with " + std::to_string(_map.getTerritories().size()) + " territories");
	}
	spiceDeck.initialize(_map);
	spiceDeck.setUseExtendedSpiceBlow(featureSettings.advancedDoubleSpiceBlow);
	if (eventLogger && featureSettings.advancedDoubleSpiceBlow) {
		eventLogger->logDebug("[Features] Advanced Double Spice Blow enabled");
	}
	treacheryDeck.initialize(featureSettings.extraKarama ? 3 : 0);
	// Only the leaders of factions in this game can be traitors.
	std::vector<std::string> factionsInPlay;
	for (int i = 0; i < playerCount; ++i) {
		factionsInPlay.push_back(players[i]->getFactionName());
	}
	traitorDeck.initialize(factionsInPlay);
	if (eventLogger) {
		eventLogger->logDebug("Treachery deck initialized with " + std::to_string(treacheryDeck.getTotalCards()) + " cards");
	}

	// Deal starting treachery cards face-down.
	for (int i = 0; i < playerCount; ++i) {
		FactionAbility* ability = players[i]->getFactionAbility();
		int startingCount = ability ? ability->getStartingTreacheryCardCount() : 1;
		for (int draw = 0; draw < startingCount; ++draw) {
			treacheryCard card = treacheryDeck.drawCard();
			players[i]->addTreacheryCard(card.name);
		}

		if (eventLogger) {
			eventLogger->logDebug(players[i]->getFactionName() +
				" receives " + std::to_string(startingCount) + " starting treachery card(s) face down");
		}
	}
	
	stormSector = 0;
	initializeStormDeck();
	if (eventLogger) {
		eventLogger->logDebug("Storm will be placed randomly during Turn 1 STORM phase");
	}
	
	std::uniform_int_distribution<> offsetDist(0, NUM_TOKEN_SECTORS - 1);
	int randomOffset = offsetDist(rng);
	
	playerTokenSectors.clear();
	int spacing = NUM_TOKEN_SECTORS / playerCount;
	for (int i = 0; i < playerCount; ++i) {
		int index = (randomOffset + i * spacing) % NUM_TOKEN_SECTORS;
		playerTokenSectors.push_back(TOKEN_SECTORS[index]);
	}
	std::string sectorInfo = "Player tokens placed at sectors:";
	for (int i = 0; i < playerCount; ++i) {
		sectorInfo += " P" + std::to_string(i + 1) + "-" + std::to_string(playerTokenSectors[i]);
	}
	if (eventLogger) {
		eventLogger->logDebug(sectorInfo);
	}
	
	// Initialize turn order (will be recalculated after each storm phase)
	setTurnOrder();
	
	// Place starting forces for factions with custom deployments
	PhaseContext tempCtx(turnNumber, currentPhase, players, playerCount, _map,
		stormSector, lastStormCard, nextStormCard, hasNextStormCard, stormDeck,
		spiceDeck, treacheryDeck, traitorDeck, turnOrder, beneGesseritCharity, rng,
		interactiveMode, eventLogger.get(), interactionAdapter.get(),
		&reactionEngine, featureSettings);
	tempCtx.humanSeats = humanSeatsForContext();
	// Starting treachery cards (dealt above, face down): each player knows its own.
	for (int i = 0; i < playerCount; ++i) {
		const auto& hand = players[i]->getTreacheryCards();
		std::string names, cards;
		for (size_t k = 0; k < hand.size(); ++k) {
			names += (k ? ", " : "") + hand[k];
			cards += (k ? "," : "") + hand[k];
		}
		const std::string f = players[i]->getFactionName();
		tempCtx.announceSecret(EventType::CARD_WON,
			f + " receive " + countOf(static_cast<int>(hand.size()), "treachery card", "treachery cards"),
			f + " receive " + names, {i}, f, "", {{"cards", std::to_string(hand.size())}}, {{"cards", cards}});
	}
	dealTraitors(tempCtx);
	for (int i = 0; i < playerCount; ++i) {
		if (players[i]->getFactionAbility()) {
			players[i]->getFactionAbility()->placeStartingForces(tempCtx);
		}
	}
	// Tell the players where everyone starts (board order, then seat).
	for (const auto& terr : _map.getTerritories()) {
		for (int i = 0; i < playerCount; ++i) {
			int forces = 0;
			bool advisors = false;
			for (const auto& stack : terr.unitsPresent) {
				if (stack.factionOwner != i) continue;
				forces += stack.normal_units + stack.elite_units;
				advisors = advisors || stack.advisor;
			}
			if (forces <= 0) continue;
			const std::string f = players[i]->getFactionName();
			tempCtx.announce(EventType::FORCES_PLACED,
				f + " start with " + (advisors ? countOf(forces, "advisor", "advisors") : countOf(forces, "force", "forces")) +
					" in " + terr.name,
				f, terr.name);
		}
	}
	
	if (eventLogger) {
		eventLogger->logDebug("=== Players Initialized ===");
	}
	for (int i = 0; i < playerCount; ++i) {
		if (eventLogger) {
			eventLogger->logDebug(players[i]->getFactionName() + ": " + 
				std::to_string(players[i]->getSpice()) + " spice, " +
				std::to_string(players[i]->getUnitsReserve()) + " units in reserve");
		}
		
		// Log leader info
		const auto& aliveLeaders = players[i]->getAliveLeaders();
		if (!aliveLeaders.empty() && eventLogger) {
			std::string leaders = "  Leaders: ";
			for (size_t j = 0; j < aliveLeaders.size(); j++) {
				leaders += aliveLeaders[j].name + " (power:" + std::to_string(aliveLeaders[j].power) + ")";
				if (j < aliveLeaders.size() - 1) leaders += ", ";
			}
			eventLogger->logDebug(leaders);
		}
	}
	
	if (eventLogger) {
		eventLogger->logDebug("=== Game Initialized ===");
	}
}

void Game::initializePhases() {
	phases.clear();
	phases.resize(NUM_PHASES);
	phases[static_cast<int>(gamePhase::STORM)]          = std::make_unique<StormPhase>();
	phases[static_cast<int>(gamePhase::SPICE_BLOW)]     = std::make_unique<SpiceBlowPhase>();
	phases[static_cast<int>(gamePhase::CHOAM_CHARITY)]  = std::make_unique<ChoamCharityPhase>();
	phases[static_cast<int>(gamePhase::BIDDING)]        = std::make_unique<BiddingPhase>();
	phases[static_cast<int>(gamePhase::REVIVAL)]        = std::make_unique<RevivalPhase>();
	phases[static_cast<int>(gamePhase::SHIP_AND_MOVE)]  = std::make_unique<ShipAndMovePhase>();
	phases[static_cast<int>(gamePhase::BATTLE)]         = std::make_unique<BattlePhase>();
	phases[static_cast<int>(gamePhase::SPICE_COLLECTION)] = std::make_unique<SpiceCollectionPhase>();
	phases[static_cast<int>(gamePhase::MENTAT_PAUSE)]   = std::make_unique<MentatPausePhase>();
}

void Game::initializeStormDeck() {
	stormDeck = {1, 2, 3, 4, 5, 6};
	std::shuffle(stormDeck.begin(), stormDeck.end(), rng);
}

const Player* Game::getPlayer(int index) const {
	if (index >= 0 && index < playerCount) {
		return players[index];
	}
	return nullptr;
}

const std::vector<territory>& Game::getTerritories() const {
	return _map.getTerritories();
}

const std::vector<int>& Game::getTurnOrder() const {
	return turnOrder;
}

int Game::getTokenSector(int playerIndex) const {
	const size_t i = static_cast<size_t>(playerIndex);
	return i < playerTokenSectors.size() ? playerTokenSectors[i] : 0;   // 0: not placed yet
}

void Game::setTurnOrder() {
	// Clear and recalculate turn order based on sector positions
	// Counter-clockwise from storm sector (sector numbers increasing)
	// First player is in the sector right after the storm
	
	turnOrder.clear();
	
	// Create list of (player index, next sector counter-clockwise from storm)
	std::vector<std::pair<int, int>> playersWithSectors;
	
	for (int i = 0; i < playerCount; ++i) {
		int tokenSector = playerTokenSectors[i];
		// The First Player is the one "whose Player Marker the storm next
		// approaches" (rulebook), so a marker under the storm comes last.
		int distance = (tokenSector - stormSector - 1 + TOTAL_SECTORS) % TOTAL_SECTORS;
		playersWithSectors.push_back({i, distance});
	}
	
	// Sort by distance (smallest distance = closest counter-clockwise = first in turn order)
	std::sort(playersWithSectors.begin(), playersWithSectors.end(),
		[](const auto& a, const auto& b) { return a.second < b.second; });
	
	// Build turn order from sorted list
	for (const auto& pair : playersWithSectors) {
		turnOrder.push_back(pair.first);
	}
	
	// Log the calculated turn order
	if (eventLogger) {
		std::string turnOrderStr = "Turn Order (from Storm at Sector " + std::to_string(stormSector) + "): ";
		for (size_t i = 0; i < turnOrder.size(); ++i) {
			turnOrderStr += players[turnOrder[i]]->getFactionName();
			if (i < turnOrder.size() - 1) turnOrderStr += " -> ";
		}
		eventLogger->logDebug(turnOrderStr);
	}
}

bool Game::checkVictory() {
	for (int i = 0; i < playerCount; ++i) {
		if (_map.countControlledTerritories(i) >= 3) {
			if (eventLogger) {
				Event e(EventType::GAME_ENDED,
					"VICTORY! " + players[i]->getFactionName() + " controls 3 territories!",
					turnNumber, "");
				e.playerFaction = players[i]->getFactionName();
				eventLogger->logEvent(e);
			}
			return true;
		}
	}
	return false;
}

void Game::processPhase() {
	PhaseContext ctx(
		turnNumber, currentPhase, players, playerCount, _map,
		stormSector, lastStormCard, nextStormCard, hasNextStormCard,
		stormDeck, spiceDeck,
		treacheryDeck, traitorDeck, turnOrder, beneGesseritCharity, rng, interactiveMode,
		eventLogger.get(), interactionAdapter.get(), &reactionEngine, featureSettings
	);
	ctx.humanSeats = humanSeatsForContext();

	// Every phase is announced, even one where nothing happens (#152).
	ctx.announce(EventType::PHASE_STARTED, getPhaseTitle(currentPhase));

	if (phases[static_cast<int>(currentPhase)]) {
		phases[static_cast<int>(currentPhase)]->execute(ctx);
	} else if (eventLogger) {
		eventLogger->logDebug(getPhaseName(currentPhase) + " Phase (TODO)");
	}

	// AnytimeSafe checkpoint: end-of-phase boundary. Tleilaxu Ghola and
	// other "play at any time" cards can fire here. The engine is a no-op
	// when no player holds such a card.
	reactionEngine.dispatchAnytimeSafe(ctx, "end of " + getPhaseName(currentPhase));

	// Capture gameEnded flag from phase context
	gameEnded = ctx.gameEnded;
	
	// Update turn order after storm phase
	if (currentPhase == gamePhase::STORM) {
		setTurnOrder();
		std::string names, list;
		for (int p : turnOrder) {
			names += (names.empty() ? "" : ", ") + players[p]->getFactionName();
			list += (list.empty() ? "" : ",") + players[p]->getFactionName();
		}
		ctx.announce(EventType::FACTION_TURN_ORDER_CALCULATED, "Turn order: " + names, "", "", {{"order", list}});
	}
}

void Game::processTurn() {
	turnNumber++;
	if (eventLogger) {
		eventLogger->logEvent(Event(EventType::TURN_STARTED, "Turn " + std::to_string(turnNumber), turnNumber, "STORM"));
	}
	
	// Reset leader battle status at start of turn
	for (int i = 0; i < playerCount; ++i) {
		players[i]->resetLeaderBattleStatus();
		if (auto* hark = dynamic_cast<HarkonnenAbility*>(players[i]->getFactionAbility())) hark->resetCapturedLeaders();
	}
	
	// Log faction leaders at start of turn
	if (eventLogger) {
		eventLogger->logDebug("Leaders at start of turn:");
		for (int i = 0; i < playerCount; ++i) {
			const auto& aliveLeaders = players[i]->getAliveLeaders();
			if (!aliveLeaders.empty()) {
				std::string leaderStr = players[i]->getFactionName() + ": ";
				for (size_t j = 0; j < aliveLeaders.size(); j++) {
					leaderStr += aliveLeaders[j].name + " (power:" + std::to_string(aliveLeaders[j].power) + ")";
					if (j < aliveLeaders.size() - 1) leaderStr += ", ";
				}
				eventLogger->logDebug(leaderStr);
			}
		}
	}
	
	// Execute all phases
	for (int i = 0; i < NUM_PHASES; ++i) {
		currentPhase = static_cast<gamePhase>(i);
		processPhase();
	}
}

void Game::runGame() {
	initializeGame();
	
	while (turnNumber < MAX_TURNS && !gameEnded) {
		processTurn();
		
		if (eventLogger) {
			eventLogger->logDebug("");
		}
	}
	
	if (turnNumber >= MAX_TURNS && !gameEnded) {
		PhaseContext ctx(
			turnNumber, currentPhase, players, playerCount, _map,
			stormSector, lastStormCard, nextStormCard, hasNextStormCard,
			stormDeck, spiceDeck,
			treacheryDeck, traitorDeck, turnOrder, beneGesseritCharity, rng, interactiveMode,
			eventLogger.get(), interactionAdapter.get(), &reactionEngine, featureSettings
		);
		ctx.humanSeats = humanSeatsForContext();

		// Nobody won by the end of the last turn (rulebook): the Fremen win
		// if their special condition holds, otherwise the Spacing Guild. Q&A:
		// without the Guild the Fremen win; without either, whoever occupies
		// the most strongholds wins, all of them if tied. Looked up by
		// faction, since any faction can sit in any seat (#121).
		const int fremen = ctx.playerOf("Fremen");
		// Table rule (#124): without the Guild's special victory, play on as if
		// the Guild weren't in the game.
		const int guild = featureSettings.noGuildSpecialVictory ? -1 : ctx.playerOf("Spacing Guild");
		auto announceWin = [&](int winner, const std::string& reason) {
			gameEnded = true;
			// The ally wins with them (#73, #107).
			const int ally = _map.allyOf(winner);
			const std::string name = players[winner]->getFactionName();
			std::string winners = name;
			if (ally >= 0) winners += "," + players[ally]->getFactionName();
			ctx.announce(EventType::GAME_ENDED,
				"SPECIAL VICTORY! " + name +
					(ally >= 0 ? " and their ally " + players[ally]->getFactionName() + " win" : " wins") + reason,
				name, "", {{"winners", winners}});
		};
		auto special = [&](int i) {
			FactionAbility* ability = i >= 0 ? players[i]->getFactionAbility() : nullptr;
			return ability && ability->checkSpecialVictory(ctx);
		};
		if (special(fremen)) {
			announceWin(fremen, " because their plans to alter Dune succeeded: they hold the sietches and no invader holds Tuek's Sietch!");
		} else if (special(guild)) {
			announceWin(guild, " because no faction claimed victory before the turn limit!");
		} else if (fremen >= 0 && guild < 0) {
			announceWin(fremen, ctx.playerOf("Spacing Guild") >= 0
				? " because no faction claimed victory before the turn limit (the Guild's special victory is off)!"
				: " because no faction claimed victory before the turn limit and the Spacing Guild are not in play!");
		} else if (fremen < 0 && guild < 0) {
			std::vector<int> held(static_cast<size_t>(playerCount), 0);
			int best = 0;
			for (int i = 0; i < playerCount; ++i) {
				for (const auto& t : _map.getTerritories()) {
					if (t.terrain == terrainType::city && _map.isControlled(t.name, i)) ++held[static_cast<size_t>(i)];
				}
				best = std::max(best, held[static_cast<size_t>(i)]);
			}
			std::string winners, first;
			std::vector<std::string> names;
			for (int i = 0; i < playerCount; ++i) {
				if (held[static_cast<size_t>(i)] != best) continue;
				names.push_back(players[i]->getFactionName());
				winners += (winners.empty() ? "" : ",") + players[i]->getFactionName();
			}
			std::string who = names[0];
			for (size_t k = 1; k < names.size(); ++k) who += (k + 1 == names.size() ? " and " : ", ") + names[k];
			gameEnded = true;
			ctx.announce(EventType::GAME_ENDED,
				std::string(ctx.playerOf("Spacing Guild") >= 0
					? "No faction claimed victory before the turn limit, the Guild's special victory is off and the Fremen are not in play: "
					: "No faction claimed victory before the turn limit, and neither the Spacing Guild nor the Fremen are in play: ") +
					who + (names.size() > 1 ? " share the win, each holding " : " wins, holding ") +
					countOf(best, "stronghold", "strongholds") + "!",
				names[0], "", {{"winners", winners}});
		}

		if (!gameEnded && eventLogger) {
			eventLogger->logDebug("=== GAME ENDED: Max turns reached ===");
		}
	}
}

