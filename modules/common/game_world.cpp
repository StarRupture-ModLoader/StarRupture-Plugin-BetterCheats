#include "game_world.h"
#include "plugin_log.h"

#include "Chimera_classes.hpp"

#include "plugin_map.h"

namespace BetterCheats
{
	IPluginSelf*      GameWorld::s_self = nullptr;
	std::atomic<bool> GameWorld::s_inChimeraMain{ false };
	std::atomic<bool> GameWorld::s_betweenWorlds{ false };
	std::atomic<bool> GameWorld::s_singlePlayer{ false };
	std::atomic<bool> GameWorld::s_joinedClient{ false };

	void GameWorld::Initialize(IPluginSelf* self)
	{
		s_self = self;

		if (!self->hooks->GameMenu) return;

		// Hot-reload: the world may already be running, and PluginInit asks
		// IsInChimeraMain right after this, so read the state once now. The
		// callback keeps it current from here on.
		s_inChimeraMain = (self->hooks->GameMenu->GetUIState() & PLUGIN_UI_IN_GAMEPLAY) != 0;
		self->hooks->GameMenu->RegisterOnUIStateChanged(PLUGIN_UI_IN_GAMEPLAY, &GameWorld::OnUIStateChanged, nullptr);
	}

	void GameWorld::Shutdown()
	{
		if (s_self && s_self->hooks->GameMenu) s_self->hooks->GameMenu->UnregisterOnUIStateChanged(&GameWorld::OnUIStateChanged, nullptr);
		s_self          = nullptr;
		s_inChimeraMain = false;
		s_singlePlayer  = false;
		s_joinedClient  = false;
		s_betweenWorlds = false;
	}

	void GameWorld::OnUIStateChanged(uint64_t /*oldState*/, uint64_t newState, void* /*userData*/)
	{
		s_inChimeraMain = (newState & PLUGIN_UI_IN_GAMEPLAY) != 0;

		// A new world starts refused until the game thread has asked for its
		// net mode, so the menu never shows a previous session's answer.
		if (!s_inChimeraMain)
		{
			s_singlePlayer = false;
			s_joinedClient = false;
		}
	}

	void GameWorld::RefreshJoinedClient()
	{
		if (!s_self || !s_self->hooks->NetMode || !s_self->hooks->Engine->IsGameThread()) return;

		const EPluginNetMode mode = s_self->hooks->NetMode->GetNetMode();
		if (mode != EPluginNetMode::Unknown) s_joinedClient = mode == EPluginNetMode::Client;
	}

	bool GameWorld::IsSinglePlayer()
	{
		if (!s_self || !s_self->hooks->NetMode) return false;

		if (!s_self->hooks->Engine->IsGameThread()) return s_singlePlayer;

		const EPluginNetMode mode = s_self->hooks->NetMode->GetNetMode();
		if (mode == EPluginNetMode::Unknown) return s_singlePlayer;

		const bool singlePlayer = mode == EPluginNetMode::Standalone;
		if (s_singlePlayer.exchange(singlePlayer) != singlePlayer)
			LOG_INFO("GameContext: net mode %d, cheats %s.", static_cast<int>(mode),
			         singlePlayer ? "allowed" : "refused (single player only)");
		return singlePlayer;
	}

	int GameWorld::HostRulesState()
	{
		if (!s_self || !s_self->hooks->Network) return -1;

		// Null below interface 81. Read live: rules arrive after the join.
		const auto state = PluginOptHostRulesState(s_self->hooks->Network);
		return state ? state() : -1;
	}

	bool GameWorld::ServerSetsRules()
	{
		return HostRulesState() == 1;
	}

	bool GameWorld::IsNetModeKnown()
	{
		if (!s_self || !s_self->hooks->NetMode || !s_self->hooks->Engine->IsGameThread()) return false;

		return s_self->hooks->NetMode->GetNetMode() != EPluginNetMode::Unknown;
	}
}
