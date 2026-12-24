// Checks modules/common/session_store.h without the game.
//   Built and run by tools\Build.ps1 as part of BetterCheatsTests.vcxproj.

#include "../modules/common/session_store.h"

#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>

using namespace BetterCheats;
namespace fs = std::filesystem;

static int g_failed = 0;
#define CHECK(x) ((x) ? void() : (++g_failed, void(std::printf("FAIL line %d: %s\n", __LINE__, #x))))

static std::string ReadAll(const fs::path& path)
{
	std::ifstream     file(path);
	std::stringstream text;
	text << file.rdbuf();
	return text.str();
}

static void WriteAll(const fs::path& path, const std::string& text)
{
	std::ofstream file(path, std::ios::trunc);
	file << text;
}

int RunSessionStoreTest()
{
	const fs::path  base = fs::temp_directory_path() / "bettercheats_session_store_test";
	std::error_code ec;
	fs::remove_all(base, ec);
	fs::create_directories(base, ec);
	const std::string baseDir = base.string();

	// The folder name is the constructor argument, whatever the host is called.
	{
		SessionStore a("FolderA");
		SessionStore b("FolderB");
		a.Initialize(baseDir);
		b.Initialize(baseDir);
		CHECK(a.GetDirectory() == baseDir + "\\FolderA");
		CHECK(b.GetDirectory() == baseDir + "\\FolderB");
		CHECK(fs::is_directory(base / "FolderA"));
		CHECK(fs::is_directory(base / "FolderB"));

		a.Reload("My:World");
		a.Set("x", 1);
		a.Commit(true);
		CHECK(fs::exists(base / "FolderA" / "My_World.json"));
		CHECK(!fs::exists(base / "FolderB" / "My_World.json"));
		a.Shutdown();
	}

	// Round trip: written, then read back by a fresh store; the file carries the format number.
	{
		SessionStore store("RoundTrip");
		store.Initialize(baseDir);
		CHECK(!store.IsLoaded());
		CHECK(store.Generation() == 0);
		CHECK(store.Get("a.b", 7) == 7);
		store.Set("a.b", 3); // nothing loaded: ignored

		store.Reload("World1");
		CHECK(store.IsLoaded());
		CHECK(store.Generation() == 1);
		CHECK(store.GetSessionName() == "World1");
		CHECK(!store.NewerFormat());
		store.Set("a.b", 42);
		store.Set("a.name", "text");
		store.Set("flag", true);
		store.Set("gone", 1);
		store.Remove("gone");
		store.Commit(true);
		store.Shutdown();
		CHECK(!store.IsLoaded());

		const auto saved = nlohmann::json::parse(ReadAll(base / "RoundTrip" / "World1.json"));
		CHECK(saved.value("format", 0) == SessionStore::kFormat);
		CHECK(!fs::exists(base / "RoundTrip" / "World1.json.tmp"));

		SessionStore again("RoundTrip");
		again.Initialize(baseDir);
		again.Reload("World1");
		CHECK(again.Get("a.b", 0) == 42);
		CHECK(again.Get("a.name", "") == "text");
		CHECK(again.Get("flag", false) == true);
		CHECK(again.Get("gone", -1) == -1);
		CHECK(again.Get("format", -1) == -1); // the format number is not a value
		CHECK(again.Generation() == 1);
		again.Reload("World1");
		CHECK(again.Generation() == 2);
	}

	// A missing file starts empty; the first edit creates it.
	{
		SessionStore store("Missing");
		store.Initialize(baseDir);
		store.Reload("Fresh");
		CHECK(store.IsLoaded());
		CHECK(store.Get("k", 5) == 5);
		CHECK(!fs::exists(base / "Missing" / "Fresh.json"));
		store.Set("k", 6);
		store.Commit(true);
		CHECK(fs::exists(base / "Missing" / "Fresh.json"));
	}

	// A damaged file (bad JSON, truncated, not an object) starts empty and is replaced by the next write.
	for (const char* bad : { "{ not json", "{\"a\":", "[1,2,3]", "" })
	{
		SessionStore store("Damaged");
		store.Initialize(baseDir);
		WriteAll(base / "Damaged" / "Broken.json", bad);
		store.Reload("Broken");
		CHECK(store.IsLoaded());
		CHECK(!store.NewerFormat());
		CHECK(store.Get("a", 9) == 9);
		store.Set("a", 1);
		store.Commit(true);
		const auto saved = nlohmann::json::parse(ReadAll(base / "Damaged" / "Broken.json"));
		CHECK(saved.value("a", 0) == 1);
	}

	// A newer format loads what it can and never writes.
	{
		SessionStore store("Newer");
		store.Initialize(baseDir);
		const std::string original = "{\"format\": 99, \"a\": 5, \"futureThing\": {\"x\": 1}}";
		WriteAll(base / "Newer" / "Future.json", original);
		store.Reload("Future");
		CHECK(store.IsLoaded());
		CHECK(store.NewerFormat());
		CHECK(store.Get("a", 0) == 5);
		store.Set("a", 6);
		CHECK(store.Get("a", 0) == 6); // held in memory
		store.Commit(true);
		store.Shutdown();
		CHECK(ReadAll(base / "Newer" / "Future.json") == original);
		CHECK(!fs::exists(base / "Newer" / "Future.json.tmp"));
	}

	// An unnamed session stays in memory and writes nothing.
	{
		SessionStore store("Unnamed");
		store.Initialize(baseDir);
		store.Reload("");
		CHECK(store.IsLoaded());
		CHECK(store.GetSessionName().empty());
		store.Set("k", 1);
		CHECK(store.Get("k", 0) == 1);
		store.Commit(true);

		// A second unnamed reload keeps what was staged.
		const uint32_t generation = store.Generation();
		store.Reload("");
		CHECK(store.Get("k", 0) == 1);
		CHECK(store.Generation() == generation);

		store.StartUnsaved();
		CHECK(store.Get("k", 0) == 0);

		bool anyFile = false;
		for (const auto& entry : fs::directory_iterator(base / "Unnamed"))
		{
			(void)entry;
			anyFile = true;
		}
		CHECK(!anyFile);
	}

	// Switching sessions flushes the outgoing one first.
	{
		SessionStore store("Switch");
		store.Initialize(baseDir);
		store.Reload("One");
		store.Set("v", 1);
		store.Reload("Two"); // no explicit commit
		CHECK(store.Get("v", 0) == 0);
		CHECK(fs::exists(base / "Switch" / "One.json"));
		store.Reload("One");
		CHECK(store.Get("v", 0) == 1);
	}

	// A stale temp file is cleared on load and never read.
	{
		SessionStore store("Stale");
		store.Initialize(baseDir);
		WriteAll(base / "Stale" / "S.json.tmp", "{\"a\": 1}");
		store.Reload("S");
		CHECK(store.Get("a", 0) == 0);
		CHECK(!fs::exists(base / "Stale" / "S.json.tmp"));
	}

	fs::remove_all(base, ec);
	return g_failed == 0 ? 0 : 1;
}
