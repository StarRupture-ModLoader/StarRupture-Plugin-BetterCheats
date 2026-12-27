// Checks modules/best_weapons/weapons_import.h without the game: the one-time copy of Weapons'
// session values and saved presets out of another plugin's files.
//   Built and run by tools\Build.ps1 as part of BetterCheatsTests.vcxproj.

#include "../modules/best_weapons/weapons_import.h"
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
		const nlohmann::json value = store.Get("playerWeapons.imported", false);
		return value.is_boolean() && value.get<bool>();
	}

	// Profile rows, compose state, a grenade global, the known list and a plain flag, as the older plugin wrote them.
	const char* kLegacyJson =
		R"({"format":1,"playerWeapons":{"autoRestock":true,"known":[{"key":"pistol","display":"Pistol","raw":"Pistol_C","isGrenade":false}],)"
		R"("w":{"pistol":{"damage":{"value":3.0},"oneHitKill":{"enabled":true}},"rifle":{"damage":{"value":2.5},"fireRate":{"value":1.5}}},)"
		R"("compose":{"damage":{"game":10.0,"written":20.0,"stored":4.0},"grenadeFalloff":{"stored":0.5}},)"
		R"("grenadeRadius":{"value":6.0}},)"
		R"("playerMovement":{"flySpeedMultiplier":9.0},"playerAttributes":{"maxHealth":200.0}})";

	void SessionTests(const fs::path& root)
	{
		using namespace WeaponsImport;

		std::vector<std::string> log;
		const LogFn              sink = [&](const std::string& line) { log.push_back(line); };

		// No file of the older plugin: nothing is logged, the session is marked as the module's own,
		// and the module file and the record are made.
		{
			const fs::path legacyDir = root / "s_missing" / "Older";
			Own            own(root / "s_missing", "BestWeapons", "Save1");
			log.clear();
			CHECK(ImportSession(legacyDir.string(), own.store, sink) == Result::NothingToImport);
			CHECK(Marked(own.store));
			CHECK(log.empty());
			CHECK(fs::exists(root / "s_missing" / "BestWeapons" / "Save1.json"));
			CHECK(fs::exists(root / "s_missing" / "BestWeapons" / "import-records" / "Save1.done"));
			CHECK(ImportSession(legacyDir.string(), own.store, sink) == Result::AlreadyDone);
		}

		// A file that cannot be used: one log line, the marker, nothing copied, the file untouched.
		const std::vector<std::pair<const char*, std::string>> damaged = {
			{ "truncated", R"({"format":1,"playerWeapons":{"autoRestock":true)" },
			{ "not an object", "[1,2,3]" },
			{ "empty", "" },
		};
		for (const auto& [label, content] : damaged)
		{
			const fs::path base      = root / (std::string("s_damaged_") + label);
			const fs::path legacyDir = base / "Older";
			WriteBytes(legacyDir / "Save1.json", content);
			Own own(base, "BestWeapons", "Save1");
			log.clear();
			CHECK(ImportSession(legacyDir.string(), own.store, sink) == Result::Damaged);
			CHECK(Marked(own.store));
			CHECK(log.size() == 1);
			CHECK(own.store.Get("playerWeapons.autoRestock", nullptr).is_null());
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
			Own    own(base, "BestWeapons", "Save1");
			HANDLE hold =
				CreateFileW((legacyDir / "Save1.json").c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
			CHECK(hold != INVALID_HANDLE_VALUE);
			log.clear();
			CHECK(ImportSession(legacyDir.string(), own.store, sink) == Result::NothingToImport);
			CHECK(!Marked(own.store));
			CHECK(own.store.Get("playerWeapons.autoRestock", nullptr).is_null());
			CHECK(log.size() == 1);
			CloseHandle(hold);
			CHECK(ImportSession(legacyDir.string(), own.store, sink) == Result::Imported);
			CHECK(own.store.Get("playerWeapons.autoRestock", false).get<bool>() == true);
			CHECK(Marked(own.store));
			CHECK(ReadBytes(legacyDir / "Save1.json") == kLegacyJson);
		}

		// A good file: every playerWeapons value moves, nested ones included; other sections do not;
		// the older plugin's bytes stay exactly as they were.
		{
			const fs::path base      = root / "s_good";
			const fs::path legacyDir = base / "Older";
			WriteBytes(legacyDir / "Save1.json", kLegacyJson);
			Own own(base, "BestWeapons", "Save1");
			own.store.Set("playerWeapons.autoRestock", false);        // a value Weapons already has stays
			own.store.Set("playerWeapons.w.rifle.damage.value", 8.0); // so does a nested one, next to a copied sibling
			log.clear();
			CHECK(ImportSession(legacyDir.string(), own.store, sink) == Result::Imported);
			CHECK(log.size() == 1);
			CHECK(own.store.Get("playerWeapons.autoRestock", true).get<bool>() == false);
			CHECK(Number(own.store, "playerWeapons.w.rifle.damage.value") == 8.0);
			CHECK(Number(own.store, "playerWeapons.w.rifle.fireRate.value") == 1.5);
			CHECK(Number(own.store, "playerWeapons.w.pistol.damage.value") == 3.0);
			CHECK(own.store.Get("playerWeapons.w.pistol.oneHitKill.enabled", false).get<bool>() == true);
			CHECK(Number(own.store, "playerWeapons.compose.damage.stored") == 4.0);
			CHECK(Number(own.store, "playerWeapons.compose.damage.written") == 20.0);
			CHECK(Number(own.store, "playerWeapons.compose.grenadeFalloff.stored") == 0.5);
			CHECK(Number(own.store, "playerWeapons.grenadeRadius.value") == 6.0);
			const nlohmann::json known = own.store.Get("playerWeapons.known", nullptr);
			CHECK(known.is_array() && known.size() == 1 && known[0].value("key", "") == "pistol");
			CHECK(Marked(own.store));
			CHECK(own.store.Get("playerMovement", nullptr).is_null());
			CHECK(own.store.Get("playerAttributes", nullptr).is_null());
			CHECK(ReadBytes(legacyDir / "Save1.json") == kLegacyJson);

			// Twice: nothing changes, nothing is logged.
			own.store.Set("playerWeapons.w.pistol.damage.value", 7.0);
			log.clear();
			CHECK(ImportSession(legacyDir.string(), own.store, sink) == Result::AlreadyDone);
			CHECK(log.empty());
			CHECK(Number(own.store, "playerWeapons.w.pistol.damage.value") == 7.0);

			// The marker is saved with the session, so a later start finds it.
			own.store.Commit(true);
			SessionStore again("BestWeapons");
			again.Initialize(base.string());
			again.Reload("Save1");
			CHECK(Marked(again));
			CHECK(Number(again, "playerWeapons.w.pistol.damage.value") == 7.0);
			CHECK(ImportSession(legacyDir.string(), again, sink) == Result::AlreadyDone);
			CHECK(ReadBytes(legacyDir / "Save1.json") == kLegacyJson);
		}

		// A key with a dot, slash or tilde would land elsewhere: skipped, at any depth, the rest still moves.
		{
			const fs::path    base      = root / "s_oddkeys";
			const fs::path    legacyDir = base / "Older";
			const std::string content =
				R"({"format":1,"playerWeapons":{"a.b":1,"c/d":2,"e~f":3,"w":{"x.y":{"damage":{"value":9.0}},"ok":{"damage":{"value":4.0}}},"fine":5}})";
			WriteBytes(legacyDir / "Save1.json", content);
			Own own(base, "BestWeapons", "Save1");
			CHECK(ImportSession(legacyDir.string(), own.store, sink) == Result::Imported);
			CHECK(Number(own.store, "playerWeapons.fine") == 5.0);
			CHECK(Number(own.store, "playerWeapons.w.ok.damage.value") == 4.0);
			CHECK(own.store.Get("playerWeapons.w.x", nullptr).is_null());
			CHECK(own.store.Get("playerWeapons.a", nullptr).is_null());
			CHECK(own.store.Get("playerWeapons.c", nullptr).is_null());
			CHECK(own.store.Get("playerWeapons.e", nullptr).is_null());
			CHECK(ReadBytes(legacyDir / "Save1.json") == content);
		}

		// A value of the own store where the older file has a branch is left alone, with no error.
		{
			const fs::path base      = root / "s_shape";
			const fs::path legacyDir = base / "Older";
			WriteBytes(legacyDir / "Save1.json", kLegacyJson);
			Own own(base, "BestWeapons", "Save1");
			own.store.Set("playerWeapons.compose", 1.0);
			CHECK(ImportSession(legacyDir.string(), own.store, sink) == Result::Imported);
			CHECK(Number(own.store, "playerWeapons.compose") == 1.0);
			CHECK(Number(own.store, "playerWeapons.w.pistol.damage.value") == 3.0);
		}

		// The older plugin's own "imported" value is never copied over Weapons' mark.
		{
			const fs::path base      = root / "s_mark";
			const fs::path legacyDir = base / "Older";
			WriteBytes(legacyDir / "Save1.json", R"({"format":1,"playerWeapons":{"imported":false,"autoRestock":true}})");
			Own own(base, "BestWeapons", "Save1");
			CHECK(ImportSession(legacyDir.string(), own.store, sink) == Result::Imported);
			CHECK(Marked(own.store));
			CHECK(own.store.Get("playerWeapons.autoRestock", false).get<bool>() == true);
		}

		// A file of a newer format is read like any other and never written.
		{
			const std::string newer     = R"({"format":99,"playerWeapons":{"autoRestock":true},"futureThing":{"x":1}})";
			const fs::path    base      = root / "s_newer";
			const fs::path    legacyDir = base / "Older";
			WriteBytes(legacyDir / "Save1.json", newer);
			Own own(base, "BestWeapons", "Save1");
			CHECK(ImportSession(legacyDir.string(), own.store, sink) == Result::Imported);
			CHECK(own.store.Get("playerWeapons.autoRestock", false).get<bool>() == true);
			CHECK(own.store.Get("futureThing", nullptr).is_null());
			CHECK(ReadBytes(legacyDir / "Save1.json") == newer);
		}

		// A valid file with no Weapons values still ends the import.
		{
			const fs::path base      = root / "s_none";
			const fs::path legacyDir = base / "Older";
			WriteBytes(legacyDir / "Save1.json", R"({"format":1,"playerMovement":{"flySpeedMultiplier":3.0}})");
			Own own(base, "BestWeapons", "Save1");
			CHECK(ImportSession(legacyDir.string(), own.store, sink) == Result::Imported);
			CHECK(Marked(own.store));
			CHECK(own.store.Get("playerMovement", nullptr).is_null());
		}

		// An unsaved session or an unloaded store has nothing to import into.
		{
			const fs::path base = root / "s_unsaved";
			WriteBytes(base / "Older" / "Save1.json", kLegacyJson);
			SessionStore unsaved("BestWeapons");
			unsaved.Initialize(base.string());
			CHECK(ImportSession((base / "Older").string(), unsaved, sink) == Result::NothingToImport);
			unsaved.StartUnsaved();
			CHECK(ImportSession((base / "Older").string(), unsaved, sink) == Result::NothingToImport);
			CHECK(!Marked(unsaved));
		}

		// A session named "imported" cannot collide with the presets marker, and still imports.
		{
			CHECK(SessionStore::FileNameFor("imported") == "imported.json");
			CHECK(SessionStore::FileNameFor("imported") != "imported.marker");
			const fs::path base      = root / "s_imported";
			const fs::path legacyDir = base / "Older";
			WriteBytes(legacyDir / "imported.json", kLegacyJson);
			Own own(base, "BestWeapons", "imported");
			CHECK(ImportSession(legacyDir.string(), own.store, sink) == Result::Imported);
			own.store.Commit(true);
			CHECK(fs::exists(base / "BestWeapons" / "imported.json"));
			CHECK(!fs::exists(base / "BestWeapons" / "imported.marker"));
		}

		// The file is found by the same sanitized name the store writes.
		{
			const fs::path base      = root / "s_name";
			const fs::path legacyDir = base / "Older";
			WriteBytes(legacyDir / SessionStore::FileNameFor("My:Save/1?"), kLegacyJson);
			Own own(base, "BestWeapons", "My:Save/1?");
			CHECK(ImportSession(legacyDir.string(), own.store, sink) == Result::Imported);
			CHECK(Number(own.store, "playerWeapons.grenadeRadius.value") == 6.0);
		}

		// The two grenade charge records go whatever their state; the other compose records stay.
		{
			Own own(root / "s_charge", "BestWeapons", "Save1");
			own.store.Set("playerWeapons.compose.grenadeMax.stored", false);
			own.store.Set("playerWeapons.compose.grenadeMax.game", 3.0);
			own.store.Set("playerWeapons.compose.grenadeMin.stored", true);
			own.store.Set("playerWeapons.compose.grenadeMin.written", 2.0);
			own.store.Set("playerWeapons.compose.damage.stored", true);
			DropGrenadeChargeRecords(own.store);
			CHECK(own.store.Get("playerWeapons.compose.grenadeMax", nullptr).is_null());
			CHECK(own.store.Get("playerWeapons.compose.grenadeMin", nullptr).is_null());
			CHECK(own.store.Get("playerWeapons.compose.damage.stored", false).get<bool>() == true);
			DropGrenadeChargeRecords(own.store); // nothing left to drop
			CHECK(own.store.Get("playerWeapons.compose.damage.stored", false).get<bool>() == true);
		}
	}

	const char* kLegacyPresets = "[Self:Tank]\r\nmaxHealth=500.000000\r\n"
								 "[Weapon.pistol:Hot]\r\ndamage=3.000000\r\nfireRate=1.500000\r\n"
								 "[Weapons:Other]\r\ndamage=9.000000\r\n"
								 "[Weapon.rifle:Slow]\r\ndamage=0.500000\r\n"
								 "[Movement:Fast]\r\nwalk=2.000000\r\n";

	int Count(const PluginPresets::Store& store, const char* group)
	{
		char names[PluginPresets::kMaxListed][PluginPresets::kMaxNameLen];
		return store.ListNames(group, names, PluginPresets::kMaxListed);
	}

	void PresetsTests(const fs::path& root)
	{
		using namespace WeaponsImport;

		std::vector<std::string> log;
		const LogFn              sink = [&](const std::string& line) { log.push_back(line); };

		auto pathsIn = [](const fs::path& base)
		{
			GlobalPaths paths;
			paths.markerFile    = (base / "BestWeapons" / "imported.marker").string();
			paths.legacyPresets = (base / "config" / "Older-Presets.ini").string();
			paths.ownPresets    = (base / "config" / "BestWeapons-Presets.ini").string();
			return paths;
		};

		// No file of the older plugin: no marker, no file.
		{
			const GlobalPaths paths = pathsIn(root / "p_missing");
			CHECK(ImportPresets(paths, sink) == Result::NothingToImport);
			CHECK(!fs::exists(paths.markerFile));
			CHECK(!fs::exists(paths.ownPresets));
		}

		// Weapon sections move, the older plugin's other groups do not, the older file is unchanged.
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
			CHECK(Count(store, "Weapon.pistol") == 1);
			CHECK(Count(store, "Weapon.rifle") == 1);
			CHECK(Count(store, "Self") == 0);
			CHECK(Count(store, "Weapons") == 0);
			CHECK(Count(store, "Movement") == 0);
			PluginPresets::Field fields[] = { { "damage", 0.0f }, { "fireRate", 0.0f } };
			CHECK(store.Get("Weapon.pistol", "Hot", fields, 2));
			CHECK(fields[0].value == 3.0f && fields[1].value == 1.5f);
			CHECK(store.Get("Weapon.rifle", "Slow", fields, 1));
			CHECK(fields[0].value == 0.5f);

			// Twice: the file Weapons now has is never replaced, whatever the older one says.
			const std::string before = ReadBytes(paths.ownPresets);
			WriteBytes(paths.legacyPresets, "[Weapon.pistol:Other]\r\ndamage=9.000000\r\n");
			CHECK(ImportPresets(paths, sink) == Result::AlreadyDone);
			CHECK(ReadBytes(paths.ownPresets) == before);

			// The marker alone also ends it: a player who deleted Weapons' file does not get it back.
			fs::remove(paths.ownPresets);
			CHECK(ImportPresets(paths, sink) == Result::AlreadyDone);
			CHECK(!fs::exists(paths.ownPresets));
		}

		// Nothing of the Weapon groups in the older file: no file for Weapons, the import is done.
		{
			const GlobalPaths paths = pathsIn(root / "p_other");
			WriteBytes(paths.legacyPresets, "[Movement:Fast]\r\nwalk=2.000000\r\n[Weapons:Hot]\r\ndamage=3.000000\r\n");
			CHECK(ImportPresets(paths, sink) == Result::Imported);
			CHECK(!fs::exists(paths.ownPresets));
			CHECK(fs::exists(paths.markerFile));
		}

		// Every Weapon section unusable (a bad header): nothing copied, the marker is set, the preset is named in one log line.
		{
			const GlobalPaths paths = pathsIn(root / "p_damaged");
			const std::string bad   = "[Weapon.pistol:Hot\r\ndamage=2.000000\r\n";
			WriteBytes(paths.legacyPresets, bad);
			log.clear();
			std::vector<std::string> skipped;
			CHECK(ImportPresets(paths, sink, &skipped) == Result::Damaged);
			CHECK(log.size() == 1);
			CHECK(skipped == std::vector<std::string>{ "Hot" });
			CHECK(!fs::exists(paths.ownPresets));
			CHECK(fs::exists(paths.markerFile));
			CHECK(ReadBytes(paths.legacyPresets) == bad);
			log.clear();
			CHECK(ImportPresets(paths, sink) == Result::AlreadyDone);
			CHECK(log.empty());
		}

		// Damage is judged inside the Weapon sections only: a bad line in another group's section
		// does not stop the Weapon presets from being copied.
		{
			const GlobalPaths paths = pathsIn(root / "p_other_bad");
			const std::string text  = "[Movement:Fast]\r\nwalk=not a number\r\n[Weapon.pistol:Hot]\r\ndamage=2.000000\r\n";
			WriteBytes(paths.legacyPresets, text);
			CHECK(ImportPresets(paths, sink) == Result::Imported);
			CHECK(fs::exists(paths.markerFile));
			PluginPresets::Store store;
			store.LoadFile(paths.ownPresets.c_str());
			CHECK(!store.IsReadOnly());
			CHECK(Count(store, "Weapon.pistol") == 1);
			CHECK(Count(store, "Movement") == 0);
			CHECK(ReadBytes(paths.legacyPresets) == text);
		}

		// A bad line inside one Weapon section costs only that preset: the good ones are copied, the bad one is
		// skipped and named in the log and the result, the marker is set, the older file is unchanged.
		{
			const GlobalPaths paths = pathsIn(root / "p_weapon_bad");
			const std::string text  = "[Weapon.pistol:Hot]\r\ndamage=2.000000\r\n"
									  "[Weapon.rifle:Slow]\r\ndamage=not a number\r\n"
									  "[Weapon.pistol:Cold]\r\ndamage=0.500000\r\nfireRate=1.250000\r\n";
			WriteBytes(paths.legacyPresets, text);
			log.clear();
			std::vector<std::string> skipped;
			CHECK(ImportPresets(paths, sink, &skipped) == Result::Imported);
			CHECK(skipped == std::vector<std::string>{ "Slow" });
			CHECK(log.size() == 2);
			CHECK(log.size() == 2 && log[0] == "Weapons: import: skipped preset 'Slow' (bad line) in Weapon.rifle");
			CHECK(fs::exists(paths.markerFile));
			CHECK(!fs::exists(paths.ownPresets + ".tmp"));
			CHECK(!fs::exists(paths.ownPresets + ".chk"));
			CHECK(ReadBytes(paths.legacyPresets) == text);

			PluginPresets::Store store;
			store.LoadFile(paths.ownPresets.c_str());
			CHECK(!store.IsReadOnly());
			CHECK(Count(store, "Weapon.pistol") == 2);
			CHECK(Count(store, "Weapon.rifle") == 0);
			PluginPresets::Field fields[] = { { "damage", 0.0f }, { "fireRate", 0.0f } };
			CHECK(store.Get("Weapon.pistol", "Cold", fields, 2));
			CHECK(fields[0].value == 0.5f && fields[1].value == 1.25f);

			CHECK(ImportPresets(paths, sink, &skipped) == Result::AlreadyDone);
			CHECK(skipped.size() == 1);
		}

		// A bad section in one Weapon group does not touch another Weapon group's presets.
		{
			const GlobalPaths paths = pathsIn(root / "p_weapon_groups");
			WriteBytes(paths.legacyPresets, "[Weapon.pistol:Hot]\r\ndamage=oops\r\n[Weapon.rifle:Slow]\r\ndamage=0.500000\r\n");
			std::vector<std::string> skipped;
			CHECK(ImportPresets(paths, sink, &skipped) == Result::Imported);
			CHECK(skipped == std::vector<std::string>{ "Hot" });
			PluginPresets::Store store;
			store.LoadFile(paths.ownPresets.c_str());
			CHECK(Count(store, "Weapon.pistol") == 0);
			CHECK(Count(store, "Weapon.rifle") == 1);
		}

		// Every Weapon section bad: nothing copied, the marker is set, each name is returned and logged.
		{
			const GlobalPaths paths = pathsIn(root / "p_weapon_all_bad");
			const std::string text =
				"[Weapon.pistol:Hot]\r\ndamage=x\r\n[Weapon.rifle:Slow]\r\nnot a line\r\n[Weapon.rifle:Hot]\r\ndamage=\r\n";
			WriteBytes(paths.legacyPresets, text);
			log.clear();
			std::vector<std::string> skipped;
			CHECK(ImportPresets(paths, sink, &skipped) == Result::Damaged);
			CHECK(skipped == (std::vector<std::string>{ "Hot", "Slow", "Hot" }));
			CHECK(log.size() == 3);
			CHECK(fs::exists(paths.markerFile));
			CHECK(!fs::exists(paths.ownPresets));
			CHECK(!fs::exists(paths.ownPresets + ".tmp"));
			CHECK(!fs::exists(paths.ownPresets + ".chk"));
			CHECK(ReadBytes(paths.legacyPresets) == text);
			CHECK(ImportPresets(paths, sink) == Result::AlreadyDone);
		}

		// The same name twice in one group: the first is copied, the repeat is skipped (the reader would refuse it).
		{
			const GlobalPaths paths = pathsIn(root / "p_weapon_twice");
			WriteBytes(paths.legacyPresets, "[Weapon.pistol:Hot]\r\ndamage=2.000000\r\n[Weapon.pistol:Hot]\r\ndamage=3.000000\r\n");
			std::vector<std::string> skipped;
			CHECK(ImportPresets(paths, sink, &skipped) == Result::Imported);
			CHECK(skipped == std::vector<std::string>{ "Hot" });
			PluginPresets::Store store;
			store.LoadFile(paths.ownPresets.c_str());
			CHECK(!store.IsReadOnly());
			PluginPresets::Field fields[] = { { "damage", 0.0f } };
			CHECK(store.Get("Weapon.pistol", "Hot", fields, 1));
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
			CHECK(ReadBytes(paths.legacyPresets) == kLegacyPresets);
		}

		// A copy that cannot be written (a folder sits where the temp file goes): one log line, no marker,
		// no file, and the next start retries.
		{
			const GlobalPaths paths = pathsIn(root / "p_copyfail");
			WriteBytes(paths.legacyPresets, kLegacyPresets);
			std::error_code ec;
			fs::create_directories(paths.ownPresets + ".tmp", ec);
			log.clear();
			CHECK(ImportPresets(paths, sink) == Result::NothingToImport);
			CHECK(log.size() == 1);
			CHECK(!fs::exists(paths.markerFile));
			CHECK(!fs::exists(paths.ownPresets));
			CHECK(ReadBytes(paths.legacyPresets) == kLegacyPresets);
			fs::remove_all(paths.ownPresets + ".tmp", ec);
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

int RunWeaponsImportTest()
{
	const fs::path  root = fs::temp_directory_path() / "bettercheats_weapons_import_test";
	std::error_code ec;
	fs::remove_all(root, ec);
	fs::create_directories(root, ec);

	SessionTests(root);
	PresetsTests(root);

	fs::remove_all(root, ec);
	if (g_failed == 0) std::printf("all checks passed\n");
	return g_failed == 0 ? 0 : 1;
}
