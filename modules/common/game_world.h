#pragma once

#include "plugin_interface.h"

#include <atomic>

namespace BetterCheats
{
	// World tracking and net-mode queries, with no setting of the host's in it.
	// Call Initialize/Shutdown from PluginInit/PluginShutdown. The host decides
	// what the answers allow (the cheat setting lives in the host, not here).
	class GameWorld
	{
	public:
		static void Initialize(IPluginSelf* self);
		static void Shutdown();

		// Any thread: the menu reads it on the render thread.
		static bool IsInChimeraMain() { return s_inChimeraMain; }

		// Any thread. True from a gameplay world's end until the next one begins
		// play. The loader can run a queued task in between, mid-travel, so a task
		// that force-loads assets does nothing then. Not tied to a loaded save: a
		// joined world may never report one.
		static bool IsBetweenWorlds() { return s_betweenWorlds; }
		static void SetBetweenWorlds(bool between) { s_betweenWorlds = between; }

		// Any thread. On the game thread it asks the loader for the net mode
		// now; elsewhere (the menu on the render thread, keybind callbacks) it
		// returns the game thread's last answer, since the query reads UObjects.
		static bool IsSinglePlayer();

		// Any thread. The world is one joined on a server, as the game thread last
		// found it, or as the loader reports it while the net mode is still unknown.
		static bool IsJoinedClient() { return s_joinedClient || HostRulesState() >= 0; }

		// Game thread. Asks the loader for the net mode; an unknown one keeps the last answer.
		static void RefreshJoinedClient();

		// Any thread. The joined server sent a rule set. The loader has then
		// switched off the features it denies. False on a loader below interface 81.
		static bool ServerSetsRules();

		// Any thread. IPluginNetworkChannel::GetHostRulesState: 0 or 1 only on a
		// client connected to a server, -1 otherwise and below interface 81.
		static int HostRulesState();

		// Game thread. The loader knows the net mode (it is not Unknown).
		static bool IsNetModeKnown();

		// Game thread. The loader's net mode now; Unknown when it cannot say, or off the game thread.
		static EPluginNetMode NetMode();

	private:
		static void OnUIStateChanged(uint64_t oldState, uint64_t newState, void* userData);

		static IPluginSelf*      s_self;
		static std::atomic<bool> s_inChimeraMain;
		static std::atomic<bool> s_singlePlayer;
		static std::atomic<bool> s_betweenWorlds;
		static std::atomic<bool> s_joinedClient;
	};
}
