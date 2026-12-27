// Checks modules/common/handover_adapters.h without the game: how the loader's registry and net
// mode answers become the runner's facts.
//   Built and run by tools\Build.ps1 as part of BetterCheatsTests.vcxproj.

#include "../modules/common/handover_adapters.h"

#include <cstdio>
#include <cstring>

using namespace BetterCheats::Handover;

static int g_failed = 0;
#define CHECK(x) ((x) ? void() : (++g_failed, void(std::printf("FAIL line %d: %s\n", __LINE__, #x))))

namespace
{
	struct FakeLoader
	{
		bool        hasRegistry   = true;
		bool        running       = false;
		const char* version       = "1.0.0";
		char        askedName[64] = {};
		uint8_t     mode          = 255;
		bool        character     = false;
	};

	bool Available(void* c)
	{
		return static_cast<FakeLoader*>(c)->hasRegistry;
	}

	bool GetVersion(void* c, const char* name, char* out, size_t cap)
	{
		auto* f = static_cast<FakeLoader*>(c);
		std::snprintf(f->askedName, sizeof(f->askedName), "%s", name);
		if (!f->running) return false;
		if (out && cap > 0) std::snprintf(out, cap, "%s", f->version);
		return true;
	}

	uint8_t Mode(void* c)
	{
		return static_cast<FakeLoader*>(c)->mode;
	}

	bool Character(void* c)
	{
		return static_cast<FakeLoader*>(c)->character;
	}

	void Registry()
	{
		FakeLoader      loader;
		RegistryAdapter registry({ &loader, &Available, &GetVersion }, "Best Movement");
		char            version[kVersionCap] = "stale";

		CHECK(!registry.Missing());
		CHECK(!registry.OtherRunning(0, version, sizeof(version)));
		CHECK(version[0] == '\0');
		CHECK(std::strcmp(loader.askedName, "Best Movement") == 0);

		loader.running = true;
		CHECK(registry.OtherRunning(0, version, sizeof(version)));
		CHECK(std::strcmp(version, "1.0.0") == 0);
		CHECK(registry.OtherRunning(0, nullptr, 0)); // asking for the answer alone works

		loader.running = false;
		CHECK(!registry.OtherRunning(0, version, sizeof(version)));
		CHECK(version[0] == '\0');

		CHECK(!registry.OldBuiltInRunning(0));
	}

	void RegistryMissing()
	{
		FakeLoader loader;
		loader.hasRegistry = false;
		loader.running     = true; // a loader without a registry can say nothing, whatever the fake holds
		RegistryAdapter registry({ &loader, &Available, &GetVersion }, "Best Movement");
		char            version[kVersionCap] = "stale";

		CHECK(registry.Missing());
		CHECK(!registry.OtherRunning(0, version, sizeof(version)));
		CHECK(version[0] == '\0');
		CHECK(loader.askedName[0] == '\0');

		RegistryAdapter bare({ nullptr, nullptr, nullptr }, "Best Movement");
		CHECK(bare.Missing());
		CHECK(!bare.OtherRunning(0, version, sizeof(version)));
	}

	void VersionCut()
	{
		FakeLoader loader;
		loader.running = true;
		loader.version = "1.2.3-a-very-long-version-text-that-does-not-fit";
		RegistryAdapter registry({ &loader, &Available, &GetVersion }, "Best Movement");
		char            version[8];
		CHECK(registry.OtherRunning(0, version, sizeof(version)));
		CHECK(std::strlen(version) == 7); // cut to the room given, still terminated
	}

	void NetModes()
	{
		CHECK(NetModeFromLoader(0) == NetMode::Standalone);
		CHECK(NetModeFromLoader(1) == NetMode::ListenServer); // a dedicated server hosts others too
		CHECK(NetModeFromLoader(2) == NetMode::ListenServer);
		CHECK(NetModeFromLoader(3) == NetMode::Client);
		CHECK(NetModeFromLoader(255) == NetMode::Unknown);
		CHECK(NetModeFromLoader(4) == NetMode::Unknown);

		FakeLoader loader;
		WorldFacts world({ &loader, &Mode, &Character });
		loader.mode = 0;
		CHECK(world.Mode() == NetMode::Standalone);
		loader.mode = 3;
		CHECK(world.Mode() == NetMode::Client);
		loader.mode = 255;
		CHECK(world.Mode() == NetMode::Unknown);
	}

	void CharacterFacts()
	{
		FakeLoader loader;
		WorldFacts world({ &loader, &Mode, &Character });
		CHECK(!world.CharacterInWorld());
		loader.character = true;
		CHECK(world.CharacterInWorld());

		WorldFacts bare({ nullptr, nullptr, nullptr });
		CHECK(bare.Mode() == NetMode::Unknown);
		CHECK(!bare.CharacterInWorld());
	}
}

int RunHandoverAdaptersTest()
{
	g_failed = 0;
	Registry();
	RegistryMissing();
	VersionCut();
	NetModes();
	CharacterFacts();
	return g_failed;
}
