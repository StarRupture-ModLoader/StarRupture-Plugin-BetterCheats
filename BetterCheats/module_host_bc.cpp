#include "module_host_bc.h"
#include "cheat_menu.h"
#include "game_context.h"
#include "map_fields.h"
#include "plugin_config.h"
#include "plugin_helpers.h"
#include "server_link.h"
#include "session_config.h"

#include <filesystem>

namespace BetterCheats
{
	namespace
	{
		// Flight, the one thing a module asks of the server link today.
		class FlightLink final : public ModuleServerLink
		{
		public:
			bool Checking() override { return ServerLink::RouteOf(ServerLink::Op::Move) == ServerLink::Route::Checking; }

			std::optional<ServerFlight> Flight() override
			{
				const auto server = ServerLink::ServerMovement();
				if (!server) return std::nullopt;
				return ServerFlight{ server->fly, server->speed };
			}

			void RequestFly(bool on) override { ServerLink::Queue(ServerLink::Op::Move, ServerProtocol::FlyFields(on)); }

			bool RequestFlySpeed(float speed) override
			{
				auto fields = ServerProtocol::FlySpeedFields(speed);
				if (!fields) return false;
				ServerLink::Queue(ServerLink::Op::Move, std::move(*fields));
				return true;
			}

			uint32_t Connection() override { return ServerLink::Connection(); }

			std::string LastResult() override { return ServerLink::LastResult(ServerLink::Op::Move).text; }

			void Say(IModLoaderImGui* imgui, const std::string& text) override { ServerLink::Say(imgui, text); }

			void ForgetFlight() override { ServerLink::ForgetMovement(); }
		};

		class BcModuleHost final : public ModuleHost
		{
		public:
			IPluginSelf* Self() override { return GetSelf(); }

			bool MayAct() override { return GameContext::IsInChimeraMain() && GameContext::AreCheatsAllowed(); }

			bool FeatureUsable(const PluginMapFeature& feature) override { return Features::Usable(feature); }

			bool IsMenuOpen() override { return CheatMenu::IsOpen(); }

			const char* NoClipKey() override { return BetterCheatsConfig::Config::GetNoClipKey(); }
			void        SetNoClipKey(const char* combo) override { BetterCheatsConfig::Config::SetNoClipKey(combo); }
			const char* DefaultNoClipKey() override { return BetterCheatsConfig::kDefaultNoClipKey; }

			uint32_t    SessionGeneration() override { return SessionConfig::Generation(); }
			std::string SessionName() override { return SessionConfig::GetSessionName(); }

			// The session folder is <Plugins>\BetterCheats; the presets file sits in <Plugins>\config.
			ModuleLegacy Legacy() override
			{
				ModuleLegacy legacy;
				legacy.sessionDir = SessionConfig::Store().GetDirectory();
				if (!legacy.sessionDir.empty())
					legacy.presetsFile =
						(std::filesystem::path(legacy.sessionDir).parent_path() / "config" / "BetterCheats-Presets.ini").string();
				return legacy;
			}

			ModuleServerLink* ServerLink() override { return &m_link; }

		private:
			FlightLink m_link;
		};
	}

	ModuleHost& BcHost()
	{
		static BcModuleHost host;
		return host;
	}
}
