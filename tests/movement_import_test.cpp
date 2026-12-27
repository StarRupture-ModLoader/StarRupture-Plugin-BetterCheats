// Checks modules/best_movement/movement_import.h without the game: the one-time copy of Movement's
// session values and saved presets out of another plugin's files.
//   Built and run by tools\Build.ps1 as part of BetterCheatsTests.vcxproj.

#include "../modules/best_movement/movement_import.h"
#include "../modules/common/session_store.h"
#include "plugin_presets.h"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>

#define NOMINMAX
#define WIN32_LEAN_AND_MEAN
#include <windows.h>

using namespace BetterCheats;
namespace fs = std::filesystem;

static int g_failed = 0;
#define CHECK(x) ((x) ? void() : (++g_failed, void(std::printf("FAIL line %d: %s\n", __LINE__, #x))))

namespace
{
	std::string ReadBytes(const fs::path& path)
	{
		std::ifstream file(path, std::ios::binary);
		return std::string(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
	}

	void WriteBytes(const fs::path& path, const std::string& text)
	{
		std::error_code ec;
		fs::create_directories(path.parent_path(), ec);
		std::ofstream file(path, std::ios::binary | std::ios::trunc);
		file << text;
	}

	// A named session loaded in a fresh folder of its own.
	struct Own
	{
		SessionStore store;
		Own(const fs::path& base, const std::string& folder, const std::string& session) : store(folder)
		{
			store.Initialize(base.string());
			store.Reload(session);
		}
	};

	double Number(const SessionStore& store, const std::string& path)
	{
		const nlohmann::json value = store.Get(path, nullptr);
		return value.is_number() ? value.get<double>() : -1.0;
	}

	bool Marked(const SessionStore& store)
	{
		const nlohmann::json value = store.Get("playerMovement.imported", false);
		return value.is_boolean() && value.get<bool>();
	}

	const char* kLegacyJson =
		R"({"format":1,"playerMovement":{"flySpeedMultiplier":5.0,"passThroughWalls":false,"compose":{"maxEnergy":{"game":10.0,"written":20.0}}},)"
		R"("playerWeapons":{"damage":3.0},"playerAttributes":{"maxHealth":200.0}})";

	void SessionTests(const fs::path& root)
	{
		using namespace MovementImport;

		std::vector<std::string> log;
		const LogFn              sink = [&](const std::string& line) { log.push_back(line); };

		// No file of the older plugin: nothing is logged, the session is marked as the module's own,
		// and the module file and the record are made.
		{
			const fs::path legacyDir = root / "s_missing" / "Older";
			Own            own(root / "s_missing", "BestMovement", "Save1");
			log.clear();
			CHECK(ImportSession(legacyDir.string(), own.store, sink) == Result::NothingToImport);
			CHECK(Marked(own.store));
			CHECK(log.empty());
			CHECK(fs::exists(root / "s_missing" / "BestMovement" / "Save1.json"));
			CHECK(fs::exists(root / "s_missing" / "BestMovement" / "import-records" / "Save1.done"));
			CHECK(ImportSession(legacyDir.string(), own.store, sink) == Result::AlreadyDone);
		}

		// A file that cannot be used: one log line, the marker, nothing copied, the file untouched.
		const std::vector<std::pair<const char*, std::string>> damaged = {
			{ "truncated", R"({"format":1,"playerMovement":{"flySpeedMultiplier":5.0)" },
			{ "not an object", "[1,2,3]" },
			{ "empty", "" },
		};
		for (const auto& [label, content] : damaged)
		{
			const fs::path base      = root / (std::string("s_damaged_") + label);
			const fs::path legacyDir = base / "Older";
			WriteBytes(legacyDir / "Save1.json", content);
			Own own(base, "BestMovement", "Save1");
			log.clear();
			CHECK(ImportSession(legacyDir.string(), own.store, sink) == Result::Damaged);
			CHECK(Marked(own.store));
			CHECK(log.size() == 1);
			CHECK(Number(own.store, "playerMovement.flySpeedMultiplier") < 0.0);
			CHECK(ReadBytes(legacyDir / "Save1.json") == content);

			// Marked done, so a second start neither logs nor copies.
			log.clear();
			CHECK(ImportSession(legacyDir.string(), own.store, sink) == Result::AlreadyDone);
			CHECK(log.empty());
		}

		// A file that exists but cannot be opened (held by another program): not damaged, so no marker
		// and no copy; the next start tries again and then succeeds.
		{
			const fs::path base      = root / "s_locked";
			const fs::path legacyDir = base / "Older";
			WriteBytes(legacyDir / "Save1.json", kLegacyJson);
			Own    own(base, "BestMovement", "Save1");
			HANDLE hold =
				CreateFileW((legacyDir / "Save1.json").c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
			CHECK(hold != INVALID_HANDLE_VALUE);
			log.clear();
			CHECK(ImportSession(legacyDir.string(), own.store, sink) == Result::NothingToImport);
			CHECK(!Marked(own.store));
			CHECK(Number(own.store, "playerMovement.flySpeedMultiplier") < 0.0);
			CHECK(log.size() == 1);
			CloseHandle(hold);
			CHECK(ImportSession(legacyDir.string(), own.store, sink) == Result::Imported);
			CHECK(Number(own.store, "playerMovement.flySpeedMultiplier") == 5.0);
			CHECK(Marked(own.store));
		}

		// A good file: only playerMovement.* moves, the older plugin's bytes stay exactly as they were.
		{
			const fs::path base      = root / "s_good";
			const fs::path legacyDir = base / "Older";
			WriteBytes(legacyDir / "Save1.json", kLegacyJson);
			Own own(base, "BestMovement", "Save1");
			own.store.Set("playerMovement.passThroughWalls", true); // a value Movement already has stays
			log.clear();
			CHECK(ImportSession(legacyDir.string(), own.store, sink) == Result::Imported);
			CHECK(log.size() == 1);
			CHECK(Number(own.store, "playerMovement.flySpeedMultiplier") == 5.0);
			CHECK(own.store.Get("playerMovement.passThroughWalls", false).get<bool>() == true);
			CHECK(Number(own.store, "playerMovement.compose.maxEnergy.written") == 20.0);
			CHECK(Marked(own.store));
			CHECK(own.store.Get("playerWeapons", nullptr).is_null());
			CHECK(own.store.Get("playerAttributes", nullptr).is_null());
			CHECK(ReadBytes(legacyDir / "Save1.json") == kLegacyJson);

			// Twice: nothing changes, nothing is logged.
			own.store.Set("playerMovement.flySpeedMultiplier", 7.0);
			log.clear();
			CHECK(ImportSession(legacyDir.string(), own.store, sink) == Result::AlreadyDone);
			CHECK(log.empty());
			CHECK(Number(own.store, "playerMovement.flySpeedMultiplier") == 7.0);

			// The marker is saved with the session, so a later start finds it.
			own.store.Commit(true);
			SessionStore again("BestMovement");
			again.Initialize(base.string());
			again.Reload("Save1");
			CHECK(Marked(again));
			CHECK(ImportSession(legacyDir.string(), again, sink) == Result::AlreadyDone);
			CHECK(ReadBytes(legacyDir / "Save1.json") == kLegacyJson);
		}

		// A file of a newer format is read like any other and never written.
		{
			const std::string newer     = R"({"format":99,"playerMovement":{"flySpeedMultiplier":4.5},"futureThing":{"x":1}})";
			const fs::path    base      = root / "s_newer";
			const fs::path    legacyDir = base / "Older";
			WriteBytes(legacyDir / "Save1.json", newer);
			Own own(base, "BestMovement", "Save1");
			CHECK(ImportSession(legacyDir.string(), own.store, sink) == Result::Imported);
			CHECK(Number(own.store, "playerMovement.flySpeedMultiplier") == 4.5);
			CHECK(own.store.Get("futureThing", nullptr).is_null());
			CHECK(ReadBytes(legacyDir / "Save1.json") == newer);
		}

		// A valid file with no Movement values still ends the import.
		{
			const fs::path base      = root / "s_none";
			const fs::path legacyDir = base / "Older";
			WriteBytes(legacyDir / "Save1.json", R"({"format":1,"playerWeapons":{"damage":3.0}})");
			Own own(base, "BestMovement", "Save1");
			CHECK(ImportSession(legacyDir.string(), own.store, sink) == Result::Imported);
			CHECK(Marked(own.store));
			CHECK(own.store.Get("playerWeapons", nullptr).is_null());
		}

		// An unsaved session or an unloaded store has nothing to import into.
		{
			const fs::path base = root / "s_unsaved";
			WriteBytes(base / "Older" / "Save1.json", kLegacyJson);
			SessionStore unsaved("BestMovement");
			unsaved.Initialize(base.string());
			CHECK(ImportSession((base / "Older").string(), unsaved, sink) == Result::NothingToImport);
			unsaved.StartUnsaved();
			CHECK(ImportSession((base / "Older").string(), unsaved, sink) == Result::NothingToImport);
			CHECK(!Marked(unsaved));
		}

		// The file is found by the same sanitized name the store writes, so a session name with
		// characters a file name cannot hold still imports.
		{
			CHECK(SessionStore::FileNameFor("Save1") == "Save1.json");
			CHECK(SessionStore::FileNameFor("My:Save/1?") == "My_Save_1_.json");
			CHECK(SessionStore::FileNameFor("") == "Default.json");
			// No session can be named so that its file is the presets marker.
			CHECK(SessionStore::FileNameFor("imported") != "imported.marker");

			const fs::path base      = root / "s_name";
			const fs::path legacyDir = base / "Older";
			WriteBytes(legacyDir / SessionStore::FileNameFor("My:Save/1?"), kLegacyJson);
			Own own(base, "BestMovement", "My:Save/1?");
			CHECK(ImportSession(legacyDir.string(), own.store, sink) == Result::Imported);
			CHECK(Number(own.store, "playerMovement.flySpeedMultiplier") == 5.0);
		}

		// Neither folder name matters: any folder for the older files, any folder for Movement's own.
		{
			const fs::path base      = root / "s_names";
			const fs::path legacyDir = base / "SomeOtherHost";
			WriteBytes(legacyDir / "Save1.json", kLegacyJson);
			Own own(base, "AnotherFolder", "Save1");
			CHECK(own.store.GetDirectory() == (base / "AnotherFolder").string());
			CHECK(ImportSession(legacyDir.string(), own.store, sink) == Result::Imported);
			own.store.Commit(true);
			CHECK(fs::exists(base / "AnotherFolder" / "Save1.json"));
			CHECK(!fs::exists(base / "BestMovement"));
		}
	}

	const char* kLegacyPresets = "[Self:Tank]\r\nmaxHealth=500.000000\r\n"
								 "[Movement:Fast]\r\nwalk=2.000000\r\njump=1.500000\r\n"
								 "[Weapons:Hot]\r\ndamage=3.000000\r\n"
								 "[Movement:Slow]\r\nwalk=0.500000\r\n";

	int Count(const PluginPresets::Store& store, const char* group)
	{
		char names[PluginPresets::kMaxListed][PluginPresets::kMaxNameLen];
		return store.ListNames(group, names, PluginPresets::kMaxListed);
	}

	void PresetsTests(const fs::path& root)
	{
		using namespace MovementImport;

		std::vector<std::string> log;
		const LogFn              sink = [&](const std::string& line) { log.push_back(line); };

		auto pathsIn = [](const fs::path& base)
		{
			GlobalPaths paths;
			paths.markerFile    = (base / "BestMovement" / "imported.marker").string();
			paths.legacyPresets = (base / "config" / "Older-Presets.ini").string();
			paths.ownPresets    = (base / "config" / "BestMovement-Presets.ini").string();
			return paths;
		};

		// No file of the older plugin: no marker, no file.
		{
			const GlobalPaths paths = pathsIn(root / "p_missing");
			CHECK(ImportPresets(paths, sink) == Result::NothingToImport);
			CHECK(!fs::exists(paths.markerFile));
			CHECK(!fs::exists(paths.ownPresets));
		}

		// Movement sections move, the older plugin's other groups do not, the older file is unchanged.
		{
			const GlobalPaths paths = pathsIn(root / "p_good");
			WriteBytes(paths.legacyPresets, kLegacyPresets);
			log.clear();
			CHECK(ImportPresets(paths, sink) == Result::Imported);
			CHECK(!log.empty());
			CHECK(ReadBytes(paths.legacyPresets) == kLegacyPresets);
			CHECK(fs::exists(paths.markerFile));
			CHECK(!fs::exists(paths.ownPresets + ".tmp"));

			PluginPresets::Store store;
			store.LoadFile(paths.ownPresets.c_str());
			CHECK(!store.IsReadOnly());
			CHECK(Count(store, "Movement") == 2);
			CHECK(Count(store, "Self") == 0);
			CHECK(Count(store, "Weapons") == 0);
			PluginPresets::Field fields[] = { { "walk", 0.0f }, { "jump", 0.0f } };
			CHECK(store.Get("Movement", "Fast", fields, 2));
			CHECK(fields[0].value == 2.0f && fields[1].value == 1.5f);
			CHECK(store.Get("Movement", "Slow", fields, 2));
			CHECK(fields[0].value == 0.5f);

			// Twice: the file Movement now has is never replaced, whatever the older one says.
			const std::string before = ReadBytes(paths.ownPresets);
			WriteBytes(paths.legacyPresets, "[Movement:Other]\r\nwalk=9.000000\r\n");
			CHECK(ImportPresets(paths, sink) == Result::AlreadyDone);
			CHECK(ReadBytes(paths.ownPresets) == before);

			// The marker alone also ends it: a player who deleted Movement's file does not get it back.
			fs::remove(paths.ownPresets);
			CHECK(ImportPresets(paths, sink) == Result::AlreadyDone);
			CHECK(!fs::exists(paths.ownPresets));
		}

		// Nothing of the Movement group in the older file: no file for Movement, the import is done.
		{
			const GlobalPaths paths = pathsIn(root / "p_other");
			WriteBytes(paths.legacyPresets, "[Weapons:Hot]\r\ndamage=3.000000\r\n");
			CHECK(ImportPresets(paths, sink) == Result::Imported);
			CHECK(!fs::exists(paths.ownPresets));
			CHECK(fs::exists(paths.markerFile));
		}

		// Every Movement section unusable (a bad header): nothing copied, the marker is set, the preset is named in one log line.
		{
			const GlobalPaths paths = pathsIn(root / "p_damaged");
			const std::string bad   = "[Movement:Fast\r\nwalk=2.000000\r\n";
			WriteBytes(paths.legacyPresets, bad);
			log.clear();
			std::vector<std::string> skipped;
			CHECK(ImportPresets(paths, sink, &skipped) == Result::Damaged);
			CHECK(log.size() == 1);
			CHECK(skipped == std::vector<std::string>{ "Fast" });
			CHECK(!fs::exists(paths.ownPresets));
			CHECK(fs::exists(paths.markerFile));
			CHECK(ReadBytes(paths.legacyPresets) == bad);
			log.clear();
			CHECK(ImportPresets(paths, sink) == Result::AlreadyDone);
			CHECK(log.empty());
		}

		// Damage is judged inside the Movement sections only: a bad line in another group's section
		// does not stop Movement's presets from being copied.
		{
			const GlobalPaths paths = pathsIn(root / "p_other_bad");
			const std::string text  = "[Weapons:Hot]\r\ndamage=not a number\r\n[Movement:Fast]\r\nwalk=2.000000\r\n";
			WriteBytes(paths.legacyPresets, text);
			CHECK(ImportPresets(paths, sink) == Result::Imported);
			CHECK(fs::exists(paths.markerFile));
			PluginPresets::Store store;
			store.LoadFile(paths.ownPresets.c_str());
			CHECK(!store.IsReadOnly());
			CHECK(Count(store, "Movement") == 1);
			CHECK(Count(store, "Weapons") == 0);
			CHECK(ReadBytes(paths.legacyPresets) == text);
		}

		// A bad line inside one Movement section costs only that preset: the good ones are copied, the bad one is
		// skipped and named in the log and the result, the marker is set, the older file is unchanged.
		{
			const GlobalPaths paths = pathsIn(root / "p_move_bad");
			const std::string text  = "[Movement:Fast]\r\nwalk=2.000000\r\n"
									  "[Movement:Slow]\r\nwalk=not a number\r\n"
									  "[Movement:Floaty]\r\nwalk=0.500000\r\njump=1.250000\r\n";
			WriteBytes(paths.legacyPresets, text);
			log.clear();
			std::vector<std::string> skipped;
			CHECK(ImportPresets(paths, sink, &skipped) == Result::Imported);
			CHECK(skipped == std::vector<std::string>{ "Slow" });
			CHECK(log.size() == 2);
			CHECK(log.size() == 2 && log[0] == "Movement: import: skipped preset 'Slow' (bad line) in Movement");
			CHECK(fs::exists(paths.markerFile));
			CHECK(!fs::exists(paths.ownPresets + ".tmp"));
			CHECK(!fs::exists(paths.ownPresets + ".chk"));
			CHECK(ReadBytes(paths.legacyPresets) == text);

			PluginPresets::Store store;
			store.LoadFile(paths.ownPresets.c_str());
			CHECK(!store.IsReadOnly());
			CHECK(Count(store, "Movement") == 2);
			PluginPresets::Field fields[] = { { "walk", 0.0f }, { "jump", 0.0f } };
			CHECK(store.Get("Movement", "Floaty", fields, 2));
			CHECK(fields[0].value == 0.5f && fields[1].value == 1.25f);

			CHECK(ImportPresets(paths, sink, &skipped) == Result::AlreadyDone);
			CHECK(skipped.size() == 1);
		}

		// Every Movement section bad: nothing copied, the marker is set, each name is returned and logged.
		{
			const GlobalPaths paths = pathsIn(root / "p_move_all_bad");
			const std::string text  = "[Movement:Fast]\r\nwalk=x\r\n[Movement:Slow]\r\nnot a line\r\n[Movement:Odd]\r\nwalk=\r\n";
			WriteBytes(paths.legacyPresets, text);
			log.clear();
			std::vector<std::string> skipped;
			CHECK(ImportPresets(paths, sink, &skipped) == Result::Damaged);
			CHECK(skipped == (std::vector<std::string>{ "Fast", "Slow", "Odd" }));
			CHECK(log.size() == 3);
			CHECK(fs::exists(paths.markerFile));
			CHECK(!fs::exists(paths.ownPresets));
			CHECK(!fs::exists(paths.ownPresets + ".tmp"));
			CHECK(!fs::exists(paths.ownPresets + ".chk"));
			CHECK(ReadBytes(paths.legacyPresets) == text);
			CHECK(ImportPresets(paths, sink) == Result::AlreadyDone);
		}

		// The same name twice: the first is copied, the repeat is skipped (the reader would refuse it).
		{
			const GlobalPaths paths = pathsIn(root / "p_move_twice");
			WriteBytes(paths.legacyPresets, "[Movement:Fast]\r\nwalk=2.000000\r\n[Movement:Fast]\r\nwalk=3.000000\r\n");
			std::vector<std::string> skipped;
			CHECK(ImportPresets(paths, sink, &skipped) == Result::Imported);
			CHECK(skipped == std::vector<std::string>{ "Fast" });
			PluginPresets::Store store;
			store.LoadFile(paths.ownPresets.c_str());
			CHECK(!store.IsReadOnly());
			PluginPresets::Field fields[] = { { "walk", 0.0f } };
			CHECK(store.Get("Movement", "Fast", fields, 1));
			CHECK(fields[0].value == 2.0f);
		}

		// A file that exists but cannot be opened is not damaged: no marker, no copy, and the next start retries.
		{
			const GlobalPaths paths = pathsIn(root / "p_locked");
			WriteBytes(paths.legacyPresets, kLegacyPresets);
			HANDLE hold =
				CreateFileW(fs::path(paths.legacyPresets).c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
			CHECK(hold != INVALID_HANDLE_VALUE);
			log.clear();
			CHECK(ImportPresets(paths, sink) == Result::NothingToImport);
			CHECK(log.size() == 1);
			CHECK(!fs::exists(paths.markerFile));
			CHECK(!fs::exists(paths.ownPresets));
			CloseHandle(hold);
			CHECK(ImportPresets(paths, sink) == Result::Imported);
			CHECK(fs::exists(paths.ownPresets));
			CHECK(fs::exists(paths.markerFile));
		}

		// A marker file that exists but is not ours counts as done: a player's choice is never overwritten.
		{
			const GlobalPaths paths = pathsIn(root / "p_marker");
			WriteBytes(paths.legacyPresets, kLegacyPresets);
			WriteBytes(paths.markerFile, "not json at all");
			CHECK(ImportPresets(paths, sink) == Result::AlreadyDone);
			CHECK(!fs::exists(paths.ownPresets));
			CHECK(ReadBytes(paths.markerFile) == "not json at all");
		}

		// A marker for something else keeps its keys when the presets mark is added.
		{
			const GlobalPaths paths = pathsIn(root / "p_keep");
			WriteBytes(paths.legacyPresets, kLegacyPresets);
			WriteBytes(paths.markerFile, R"({"format":1,"other":true})");
			CHECK(ImportPresets(paths, sink) == Result::Imported);
			const nlohmann::json marker = nlohmann::json::parse(ReadBytes(paths.markerFile));
			CHECK(marker.value("other", false));
			CHECK(marker.value("presets", false));
		}
	}
}

int RunMovementImportTest()
{
	const fs::path  root = fs::temp_directory_path() / "bettercheats_movement_import_test";
	std::error_code ec;
	fs::remove_all(root, ec);
	fs::create_directories(root, ec);

	SessionTests(root);
	PresetsTests(root);

	fs::remove_all(root, ec);
	if (g_failed == 0) std::printf("all checks passed\n");
	return g_failed == 0 ? 0 : 1;
}
