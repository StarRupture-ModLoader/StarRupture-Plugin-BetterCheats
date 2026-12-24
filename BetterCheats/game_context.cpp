#include "game_context.h"
#include "plugin_config.h"

namespace BetterCheats
{
	bool GameContext::AreCheatsAllowed()
	{
		if (BetterCheatsConfig::Config::IsCheatsInMultiplayerEnabled()) return true;

		return GameWorld::ServerSetsRules() || GameWorld::IsSinglePlayer();
	}

	bool GameContext::IsRefusalDecided()
	{
		return GameWorld::IsNetModeKnown() && !AreCheatsAllowed();
	}
}
