#pragma once

#include "game_world.h"

namespace BetterCheats
{
	// Plugin-wide game session state. The world tracking and net-mode queries are
	// GameWorld (shared with the feature modules); this class adds the one thing
	// that is BetterCheats' own, the cheats-in-multiplayer setting, and forwards
	// the rest so callers need not know about the split.
	class GameContext
	{
	public:
		static void Initialize(IPluginSelf* self) { GameWorld::Initialize(self); }
		static void Shutdown() { GameWorld::Shutdown(); }

		// Any thread: the menu reads it on the render thread.
		static bool IsInChimeraMain() { return GameWorld::IsInChimeraMain(); }

		// Any thread. See GameWorld::IsBetweenWorlds.
		static bool IsBetweenWorlds() { return GameWorld::IsBetweenWorlds(); }
		static void SetBetweenWorlds(bool between) { GameWorld::SetBetweenWorlds(between); }

		// Any thread. See GameWorld::IsSinglePlayer.
		static bool IsSinglePlayer() { return GameWorld::IsSinglePlayer(); }

		// Any thread. See GameWorld::IsJoinedClient.
		static bool IsJoinedClient() { return GameWorld::IsJoinedClient(); }

		// Game thread. See GameWorld::RefreshJoinedClient.
		static void RefreshJoinedClient() { GameWorld::RefreshJoinedClient(); }

		// Single gate for "may this build touch game state?". Every path that reads
		// or writes SDK objects — the menu and every per-tick feature module — must
		// check this, not IsInChimeraMain() alone: a connected client also loads
		// ChimeraMain, so world tracking on its own does not keep cheats out of
		// multiplayer.
		static bool AreCheatsAllowed();

		// Any thread. The joined server sent a rule set. The loader has then
		// switched off the features it denies. False on a loader below interface 81.
		static bool ServerSetsRules() { return GameWorld::ServerSetsRules(); }

		// Any thread. IPluginNetworkChannel::GetHostRulesState: 0 or 1 only on a
		// client connected to a server, -1 otherwise and below interface 81.
		static int HostRulesState() { return GameWorld::HostRulesState(); }

		// Game thread. Cheats are refused and the net mode is known. An unknown
		// net mode decides nothing.
		static bool IsRefusalDecided();
	};
}
