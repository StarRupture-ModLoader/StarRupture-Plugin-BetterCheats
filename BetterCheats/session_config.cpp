#include "session_config.h"
#include "plugin_helpers.h"
#include "attribute_compose.h"
#include "aob_patterns.h"
#include "cheat_math.h"

#include "Chimera_classes.hpp"
#include "Engine_classes.hpp"

#include "plugin_map.h"
#include "map_fields.h"

namespace BetterCheats::SessionConfig
{
	namespace
	{
		SessionStore g_store{ "BetterCheats" };

		void LogLine(SessionStore::LogLevel level, const char* message)
		{
			switch (level)
			{
				case SessionStore::LogLevel::Debug: LOG_DEBUG("%s", message); break;
				case SessionStore::LogLevel::Info: LOG_INFO("%s", message); break;
				case SessionStore::LogLevel::Warn: LOG_WARN("%s", message); break;
			}
		}

		// Must run on the game thread — touches UWorld/UObject state.
		std::string ResolveSessionName()
		{
			try
			{
				LOG_DEBUG("Attempting to resolve current session name");

				SDK::UWorld* world = PluginSdkRuntime::GetWorld();
				if (!world)
				{
					LOG_DEBUG("SessionConfig: ResolveSessionName - no world loaded.");
					return "";
				}

				SDK::UGameInstance* baseInstance = SDK::UGameplayStatics::GetGameInstance(world);
				if (!baseInstance || !baseInstance->IsA(SDK::UCrGameInstance::StaticClass()))
				{
					LOG_DEBUG("SessionConfig: ResolveSessionName - no game instance.");
					return "";
				}

				auto* gameInstance = static_cast<SDK::UCrGameInstance*>(baseInstance);

				// UCrGameInstance::ServerSessionName — not present in the generated SDK
				// (folded into the trailing padding bytes), but populated on load even
				// for single-player sessions. Read through its map field.
				const SDK::FString* serverSessionName = BetterCheats::Fields::CrGameInstance_ServerSessionName.In(gameInstance);
				if (!serverSessionName) return "";

				std::string sessionName = serverSessionName->ToString();
				LOG_DEBUG("SessionConfig: ResolveSessionName resolved '%s'.", sessionName.c_str());
				return sessionName;
			}
			catch (const std::exception& e)
			{
				LOG_WARN("SessionConfig: ResolveSessionName threw: %s", e.what());
				return "";
			}
			catch (...)
			{
				LOG_WARN("SessionConfig: ResolveSessionName threw an unknown exception.");
				return "";
			}
		}
	}

	SessionStore& Store()
	{
		return g_store;
	}

	void Initialize()
	{
		g_store.SetLogger(&LogLine);
		g_store.Initialize();
		SetComposeStore(&g_store);
	}

	void Shutdown()
	{
		g_store.Shutdown();
	}

	void StartUnsaved()
	{
		g_store.StartUnsaved();
	}

	bool Reload(bool isMainWorld)
	{
		// The menu world keeps the old session as it is: no name read, no flush, no switch.
		if (!isMainWorld)
		{
#ifdef BETTERCHEATS_DEV_LOGS
			LOG_INFO("[dev] session apply skipped: reason=main-menu name=''");
#endif
			return false;
		}

		// An empty name runs unsaved (an unsaved session already running keeps what was staged).
		const std::string sessionName = ResolveSessionName();
		g_store.Reload(sessionName);
		if (!ShouldApplySessionConfig(isMainWorld, sessionName))
		{
#ifdef BETTERCHEATS_DEV_LOGS
			LOG_INFO("[dev] session apply skipped: reason=empty-name name=''");
#endif
			return false;
		}
		return true;
	}

	bool IsLoaded()
	{
		return g_store.IsLoaded();
	}

	uint32_t Generation()
	{
		return g_store.Generation();
	}

	std::string GetSessionName()
	{
		return g_store.GetSessionName();
	}

	nlohmann::json Get(const std::string& path, const nlohmann::json& defaultValue)
	{
		return g_store.Get(path, defaultValue);
	}

	void Set(const std::string& path, const nlohmann::json& value)
	{
		g_store.Set(path, value);
	}

	void Remove(const std::string& path)
	{
		g_store.Remove(path);
	}

	void Commit(bool force)
	{
		g_store.Commit(force);
	}
}
