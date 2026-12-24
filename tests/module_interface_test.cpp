// Checks the Module / ModuleHost / ModuleServerLink contract (modules/common/module.h and
// module_host.h) with fakes, and the No Clip key setting the BetterCheats host reads and writes.
//   Built and run by tools\Build.ps1 as part of BetterCheatsTests.vcxproj.
//
// The real driver is plugin.cpp (game types), so Driver below repeats its order of calls:
// ResolveRows, Init, then per tick OnEnabled/OnDisabled on a change of the on/off state,
// ForgetWish while the gate is shut, Tick, and Shutdown last.

#include "module.h"
#include "module_host.h"
#include "../BetterCheats/plugin_config.h"

#include <cstdio>
#include <map>
#include <string>
#include <utility>
#include <vector>

using namespace BetterCheats;

static int g_failed = 0;
#define CHECK(x) ((x) ? void() : (++g_failed, void(std::printf("FAIL line %d: %s\n", __LINE__, #x))))

namespace
{
	using Log = std::vector<std::string>;

	class FakeLink final : public ModuleServerLink
	{
	public:
		bool                        checking = false;
		std::optional<ServerFlight> flight;
		int                         flyRequests = 0;
		bool                        lastFly     = false;
		int                         forgotten   = 0;

		bool                        Checking() override { return checking; }
		std::optional<ServerFlight> Flight() override { return flight; }
		void                        RequestFly(bool on) override
		{
			++flyRequests;
			lastFly = on;
		}
		bool        RequestFlySpeed(float speed) override { return speed >= 0.0f && speed <= 10.0f; }
		uint32_t    Connection() override { return 1; }
		std::string LastResult() override { return {}; }
		void        Say(IModLoaderImGui*, const std::string&) override {}
		void        ForgetFlight() override { ++forgotten; }

		bool        damageOwned = false;
		std::string blocker;
		uint64_t    replyStamp      = 1;
		int         weaponRequests  = 0;
		float       requestedDamage = 0.0f;

		bool        ServerOwnsWeaponDamage() override { return damageOwned; }
		bool        ServerOwnsWeaponFireRate() override { return false; }
		std::string WeaponBlocker() override { return blocker; }
		bool        WeaponReply(uint64_t& seen, float, float damageMax, float, float, float& damage, float& rate) override
		{
			if (seen == replyStamp) return false;
			seen   = replyStamp;
			damage = damageMax;
			rate   = 1.0f;
			return true;
		}
		std::string WeaponResult() override { return "ok"; }
		void        RequestWeapon(float damage, float) override
		{
			++weaponRequests;
			requestedDamage = damage;
		}
	};

	class FakeHost final : public ModuleHost
	{
	public:
		bool        mayAct   = true;
		bool        menuOpen = false;
		std::string key      = "F9";
		FakeLink*   link     = nullptr;

		bool         sessionLoaded = true;
		std::string  sessionName   = "Save";
		ModuleLegacy legacy;

		IPluginSelf*      Self() override { return nullptr; }
		bool              MayAct() override { return mayAct; }
		bool              FeatureUsable(const PluginMapFeature&) override { return true; }
		bool              IsMenuOpen() override { return menuOpen; }
		const char*       NoClipKey() override { return key.c_str(); }
		void              SetNoClipKey(const char* combo) override { key = combo; }
		const char*       DefaultNoClipKey() override { return "F9"; }
		uint32_t          SessionGeneration() override { return sessionLoaded ? 1u : 0u; }
		std::string       SessionName() override { return sessionName; }
		ModuleLegacy      Legacy() override { return legacy; }
		ModuleServerLink* ServerLink() override { return link; }

		float     preparedFor = 0.0f;
		uintptr_t addNewItem  = 0;

		void PrepareEnemyHealthReads(float deltaSeconds) override { preparedFor = deltaSeconds; }
		bool TryReadEnemyMassHealth(SDK::AActor* actor, float& health) override
		{
			health = 42.0f;
			return actor == nullptr;
		}
		uintptr_t AddNewItem() override { return addNewItem; }
	};

	// Acts like Movement: no host before Init and none after Shutdown, nothing done while the host
	// says it may not act, and it works the same with or without a server link.
	class FakeModule final : public Module
	{
	public:
		explicit FakeModule(Log& log) : m_log(log) {}

		int acted = 0;

		const char* Name() const override { return "Fake"; }

		bool ResolveRows(IPluginHookScanner*, IPluginSelf*) override
		{
			m_log.push_back("ResolveRows");
			return true;
		}

		void Init(ModuleHost& host) override
		{
			m_log.push_back("Init");
			m_host = &host;
			m_key  = host.NoClipKey();
		}

		void OnDisabled() override { m_log.push_back("OnDisabled"); }
		void OnEnabled() override { m_log.push_back("OnEnabled"); }
		void ApplySaved() override { m_log.push_back("ApplySaved"); }
		void ForgetWorld() override { m_log.push_back("ForgetWorld"); }
		void ForgetWish() override { m_log.push_back("ForgetWish"); }
		void Render(IModLoaderImGui*, bool) override { m_log.push_back("Render"); }

		void Tick(float) override
		{
			ModuleHost* host = m_host;
			if (!host || !host->MayAct()) return;
			++acted;
			m_log.push_back("Tick");
			if (ModuleServerLink* link = host->ServerLink()) link->RequestFly(true);
		}

		void Shutdown() override
		{
			m_log.push_back("Shutdown");
			m_host = nullptr;
		}

		const std::string& KeyAtInit() const { return m_key; }

	private:
		Log&        m_log;
		ModuleHost* m_host = nullptr;
		std::string m_key;
	};

	// plugin.cpp's order of calls for one module.
	class Driver
	{
	public:
		Driver(Module& module, ModuleHost& host) : m_module(module), m_host(host) {}

		void Load() { m_module.ResolveRows(nullptr, nullptr); }
		void Start() { m_module.Init(m_host); }

		void Frame(bool wanted)
		{
			if (wanted != m_on)
			{
				m_on = wanted;
				if (wanted)
					m_module.OnEnabled();
				else
					m_module.OnDisabled();
			}
			if (!m_host.MayAct()) m_module.ForgetWish();
			m_module.Tick(0.016f);
		}

		void Stop() { m_module.Shutdown(); }

	private:
		Module&     m_module;
		ModuleHost& m_host;
		bool        m_on = true;
	};

	int Count(const Log& log, const char* what)
	{
		int n = 0;
		for (const std::string& s : log)
			if (s == what) ++n;
		return n;
	}

	// A config store that lives in a map, standing in for the loader's ini file.
	std::map<std::string, std::string> g_ini;

	bool FakeRead(const IPluginSelf*, const char* section, const char* key, char* out, int maxLen, const char* def)
	{
		const auto         it    = g_ini.find(std::string(section) + "/" + key);
		const std::string& value = it == g_ini.end() ? std::string(def) : it->second;
		std::snprintf(out, static_cast<size_t>(maxLen), "%s", value.c_str());
		return true;
	}

	bool FakeWrite(const IPluginSelf*, const char* section, const char* key, const char* value)
	{
		g_ini[std::string(section) + "/" + key] = value;
		return true;
	}
}

int RunModuleInterfaceTest()
{
	g_failed = 0;

	// The weapon link, enemy health and AddNewItem members the host forwards.
	{
		FakeLink link;
		FakeHost host;
		host.link       = &link;
		host.addNewItem = 0x1234;

		ModuleServerLink* seen = host.ServerLink();
		CHECK(seen && !seen->ServerOwnsWeaponDamage() && !seen->ServerOwnsWeaponFireRate());
		link.damageOwned = true;
		CHECK(seen->ServerOwnsWeaponDamage());
		link.blocker = "no server";
		CHECK(seen->WeaponBlocker() == "no server");

		uint64_t seenStamp = 0;
		float    damage = 0.0f, rate = 0.0f;
		CHECK(seen->WeaponReply(seenStamp, 0.1f, 5.0f, 0.1f, 5.0f, damage, rate));
		CHECK(damage == 5.0f && rate == 1.0f);
		CHECK(!seen->WeaponReply(seenStamp, 0.1f, 5.0f, 0.1f, 5.0f, damage, rate));
		CHECK(seen->WeaponResult() == "ok");
		seen->RequestWeapon(2.0f, 3.0f);
		CHECK(link.weaponRequests == 1 && link.requestedDamage == 2.0f);

		host.PrepareEnemyHealthReads(0.5f);
		CHECK(host.preparedFor == 0.5f);
		float health = 0.0f;
		CHECK(host.TryReadEnemyMassHealth(nullptr, health) && health == 42.0f);
		CHECK(host.AddNewItem() == 0x1234);
	}

	// The contract order: ResolveRows, Init, ticks, Shutdown.
	{
		Log        log;
		FakeModule module(log);
		FakeHost   host;
		Driver     driver(module, host);
		driver.Load();
		driver.Start();
		driver.Frame(true);
		driver.Frame(true);
		driver.Stop();
		CHECK((log == Log{ "ResolveRows", "Init", "Tick", "Tick", "Shutdown" }));
		CHECK(module.KeyAtInit() == "F9");
	}

	// Tick before Init and after Shutdown does nothing.
	{
		Log        log;
		FakeModule module(log);
		FakeHost   host;
		module.Tick(0.016f);
		CHECK(module.acted == 0);
		module.Init(host);
		module.Tick(0.016f);
		CHECK(module.acted == 1);
		module.Shutdown();
		module.Tick(0.016f);
		module.Tick(0.016f);
		CHECK(module.acted == 1);
		CHECK(Count(log, "Tick") == 1);
	}

	// MayAct() false stops acting and resumes when it turns true again; the shut gate calls ForgetWish.
	{
		Log        log;
		FakeModule module(log);
		FakeHost   host;
		Driver     driver(module, host);
		driver.Start();
		host.mayAct = false;
		driver.Frame(true);
		driver.Frame(true);
		CHECK(module.acted == 0);
		CHECK(Count(log, "ForgetWish") == 2);
		host.mayAct = true;
		driver.Frame(true);
		CHECK(module.acted == 1);
		CHECK(Count(log, "ForgetWish") == 2);
	}

	// A missing server link keeps the module working; a present one gets its request.
	{
		Log        log;
		FakeModule module(log);
		FakeHost   host;
		FakeLink   link;
		module.Init(host);
		module.Tick(0.016f);
		CHECK(module.acted == 1);
		host.link = &link;
		module.Tick(0.016f);
		CHECK(module.acted == 2);
		CHECK(link.flyRequests == 1);
		CHECK(link.lastFly);
		link.flight = ServerFlight{ true, 2.5f };
		CHECK(link.Flight().has_value());
		CHECK(link.Flight()->speed == 2.5f);
		CHECK(link.RequestFlySpeed(5.0f));
		CHECK(!link.RequestFlySpeed(50.0f));
		host.link = nullptr;
		module.Tick(0.016f);
		CHECK(module.acted == 3);
		CHECK(link.flyRequests == 1);
	}

	// Feature toggles: OnEnabled / OnDisabled once per change, none while the state holds.
	{
		Log        log;
		FakeModule module(log);
		FakeHost   host;
		Driver     driver(module, host);
		driver.Start();
		driver.Frame(true);
		driver.Frame(true);
		CHECK(Count(log, "OnDisabled") == 0);
		CHECK(Count(log, "OnEnabled") == 0);
		driver.Frame(false);
		driver.Frame(false);
		driver.Frame(false);
		CHECK(Count(log, "OnDisabled") == 1);
		driver.Frame(true);
		driver.Frame(true);
		CHECK(Count(log, "OnEnabled") == 1);
		driver.Frame(false);
		CHECK(Count(log, "OnDisabled") == 2);
		CHECK(Count(log, "OnEnabled") == 1);
	}

	// ApplySaved, ForgetWorld and Render reach the module; a module that does not override
	// OnEnabled or ForgetWish gets the empty defaults.
	{
		struct Bare final : Module
		{
			int         ticks = 0;
			const char* Name() const override { return "Bare"; }
			bool        ResolveRows(IPluginHookScanner*, IPluginSelf*) override { return true; }
			void        Init(ModuleHost&) override {}
			void        OnDisabled() override {}
			void        Tick(float) override { ++ticks; }
			void        ApplySaved() override {}
			void        ForgetWorld() override {}
			void        Render(IModLoaderImGui*, bool) override {}
			void        Shutdown() override {}
		};
		Bare bare;
		bare.OnEnabled();
		bare.ForgetWish();
		bare.Tick(0.016f);
		CHECK(bare.ticks == 1);
		Module& asModule = bare;
		CHECK(std::string(asModule.Name()) == "Bare");

		Log        log;
		FakeModule module(log);
		module.ApplySaved();
		module.ForgetWorld();
		module.Render(nullptr, false);
		CHECK((log == Log{ "ApplySaved", "ForgetWorld", "Render" }));
	}

	// The host's No Clip key goes through the real config entry: Keybinds / NoClipKey, default F9.
	{
		IPluginConfig config{};
		config.ReadString           = &FakeRead;
		config.WriteString          = &FakeWrite;
		config.InitializeFromSchema = [](const IPluginSelf*, const ConfigSchema*) { return true; };
		IPluginSelf self{};
		self.config = &config;

		g_ini.clear();
		BetterCheatsConfig::Config::Initialize(&self);
		CHECK(std::string(BetterCheatsConfig::Config::GetNoClipKey()) == BetterCheatsConfig::kDefaultNoClipKey);
		CHECK(std::string(BetterCheatsConfig::kDefaultNoClipKey) == "F9");
		CHECK(BetterCheatsConfig::Config::SetNoClipKey("Ctrl+F9"));
		CHECK(g_ini["Keybinds/NoClipKey"] == "Ctrl+F9");
		CHECK(std::string(BetterCheatsConfig::Config::GetNoClipKey()) == "Ctrl+F9");
		CHECK(!BetterCheatsConfig::Config::SetNoClipKey(""));
		CHECK(!BetterCheatsConfig::Config::SetNoClipKey(nullptr));
		CHECK(g_ini["Keybinds/NoClipKey"] == "Ctrl+F9");
		BetterCheatsConfig::Config::Initialize(nullptr);
		CHECK(std::string(BetterCheatsConfig::Config::GetNoClipKey()) == "F9");
		CHECK(!BetterCheatsConfig::Config::SetNoClipKey("F8"));
	}

	if (g_failed == 0) std::printf("all checks passed\n");
	return g_failed == 0 ? 0 : 1;
}
