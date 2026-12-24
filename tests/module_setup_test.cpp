// Checks modules/common/module_setup.h without the game: SyncSession follows the host's session
// generation and hands a newly seen named session to the import once.
//   Built and run by tools\Build.ps1 as part of BetterCheatsTests.vcxproj.

#include "../modules/common/module_setup.h"

#include <cstdio>
#include <filesystem>
#include <string>

using namespace BetterCheats;
namespace fs = std::filesystem;

static int g_failed = 0;
#define CHECK(x) ((x) ? void() : (++g_failed, void(std::printf("FAIL line %d: %s\n", __LINE__, #x))))

// The log macros read the plugin's own handle; with none, they do nothing.
IPluginSelf* GetSelf()
{
	return nullptr;
}

namespace
{
	struct FakeLegacy
	{
		std::string sessionDir = "legacy-dir";
	};

	struct FakeHost
	{
		uint32_t    generation = 0;
		std::string name;

		uint32_t    SessionGeneration() { return generation; }
		std::string SessionName() { return name; }
		FakeLegacy  Legacy() { return {}; }
	};

	int         g_imports = 0;
	std::string g_lastDir;

	int FakeImport(const std::string& legacyDir, SessionStore&, const ImportFiles::LogFn&)
	{
		++g_imports;
		g_lastDir = legacyDir;
		return 0;
	}
}

int RunModuleSetupTest()
{
	const fs::path  base = fs::temp_directory_path() / "bettercheats_module_setup_test";
	std::error_code ec;
	fs::remove_all(base, ec);
	fs::create_directories(base, ec);

	SessionStore store("SyncTest");
	store.Initialize(base.string());
	FakeHost host;
	uint32_t synced = 0;

	// Generation 0: the host has loaded nothing yet.
	ModuleSetup::SyncSession(host, store, synced, &FakeImport);
	CHECK(!store.IsLoaded());
	CHECK(g_imports == 0);
	CHECK(synced == 0);

	// A named session appears: loaded, imported once, generation remembered.
	host.generation = 1;
	host.name       = "World1";
	ModuleSetup::SyncSession(host, store, synced, &FakeImport);
	CHECK(store.IsLoaded());
	CHECK(store.GetSessionName() == "World1");
	CHECK(g_imports == 1);
	CHECK(g_lastDir == "legacy-dir");
	CHECK(synced == 1);

	// Same generation again: nothing happens.
	ModuleSetup::SyncSession(host, store, synced, &FakeImport);
	CHECK(g_imports == 1);

	// A new generation with the same session name: followed, but not imported again.
	host.generation = 2;
	ModuleSetup::SyncSession(host, store, synced, &FakeImport);
	CHECK(g_imports == 1);
	CHECK(synced == 2);

	// An unnamed session: reloaded, nothing to import.
	host.generation = 3;
	host.name.clear();
	ModuleSetup::SyncSession(host, store, synced, &FakeImport);
	CHECK(store.GetSessionName().empty());
	CHECK(g_imports == 1);
	CHECK(synced == 3);

	// Another named session: imported again.
	host.generation = 4;
	host.name       = "World2";
	ModuleSetup::SyncSession(host, store, synced, &FakeImport);
	CHECK(g_imports == 2);
	CHECK(synced == 4);

	store.Shutdown();
	fs::remove_all(base, ec);

	return g_failed ? 1 : 0;
}
