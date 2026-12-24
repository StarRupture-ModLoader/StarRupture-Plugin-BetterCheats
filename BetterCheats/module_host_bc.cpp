#include "module_host_bc.h"
#include "aob_resolver.h"
#include "cheat_menu.h"
#include "enemies.h"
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
		// Flight and the weapon rows, what the modules ask of the server link today.
		class BcServerLink final : public ModuleServerLink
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

			bool ServerOwnsWeaponDamage() override { return ServerLink::ServerOwns(ServerLink::Rows::WeaponDamage); }
			bool ServerOwnsWeaponFireRate() override { return ServerLink::ServerOwns(ServerLink::Rows::WeaponFireRate); }

			std::string WeaponBlocker() override { return ServerLink::Blocker(ServerLink::Op::Weapon); }

			bool WeaponReply(uint64_t& seen, float damageMin, float damageMax, float rateMin, float rateMax, float& damage,
			                 float& rate) override
			{
				const ServerLink::Result last = ServerLink::LastResult(ServerLink::Op::Weapon);
				if (!last.ChangedSince(seen)) return false;
				damage = last.NumberOr("damage", damageMin, damageMax, 1.0f);
				rate   = last.NumberOr("rate", rateMin, rateMax, 1.0f);
				return true;
			}

			std::string WeaponResult() override { return ServerLink::LastResult(ServerLink::Op::Weapon).text; }

			void RequestWeapon(float damage, float rate) override
			{
				ServerLink::Queue(ServerLink::Op::Weapon,
				                  { { "damage", ServerLink::Number(damage) }, { "rate", ServerLink::Number(rate) } });
			}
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

			void PrepareEnemyHealthReads(float deltaSeconds) override { Panels::Enemies::PrepareHealthReads(deltaSeconds); }
			bool TryReadEnemyMassHealth(SDK::AActor* actor, float& health) override
			{
				return Panels::Enemies::TryReadMassHealth(actor, health);
			}

			uintptr_t AddNewItem() override { return AOB::Resolved().AddNewItem; }

		private:
			BcServerLink m_link;
		};
	}

	ModuleHost& BcHost()
	{
		static BcModuleHost host;
		return host;
	}
}
