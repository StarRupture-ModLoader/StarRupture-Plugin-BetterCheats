// Checks modules/common/import_record.h and how the two one-time imports use it, without the game:
// a session imports the older plugin's file once, also after the module's own file was lost or
// broken, and Movement drops the gait copies by the old file's own Move Speed and schema.
//   Built and run by tools\Build.ps1 as part of BetterCheatsTests.vcxproj.

#include "../modules/best_movement/movement_import.h"
#include "../modules/best_weapons/weapons_import.h"
#include "../modules/common/import_record.h"
#include "../modules/common/session_store.h"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

using namespace BetterCheats;
namespace fs = std::filesystem;

static int g_failed = 0;
#define CHECK(x) ((x) ? void() : (++g_failed, void(std::printf("FAIL line %d: %s\n", __LINE__, #x))))

namespace
{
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
		fs::path Record() const { return ImportRecord::PathFor(store.GetDirectory(), store.GetSessionName()); }
	};

	double Number(const SessionStore& store, const std::string& path)
	{
		const nlohmann::json value = store.Get(path, nullptr);
		return value.is_number() ? value.get<double>() : -1.0;
	}

	const std::string kSession = "Save1";

	// What the older plugin's file holds for Movement: Move Speed, the four gait copies of it, one row of its own.
	std::string OldMovementFile(const std::string& walk, const std::string& schema = "")
	{
		return std::string(R"({"format":1,"playerMovement":{)") + (schema.empty() ? "" : R"("schema":)" + schema + ",") +
		       R"("flySpeedMultiplier":5.0,"attr":{"moveSpeed":1.5},"raw":{"normalSpeed":)" + walk +
		       R"(,"sprintSpeed":1.5,"crouchSpeed":1.5,"adsSpeed":1.5,"jumpSpeed":2.0}}})";
	}

	MovementImport::GaitCopies Gait()
	{
		MovementImport::GaitCopies gait;
		gait.moveSpeedKey = "playerMovement.attr.moveSpeed";
		gait.schemaKey    = "playerMovement.schema";
		gait.rows         = { { "playerMovement.raw.normalSpeed", 1.0f },
		                      { "playerMovement.raw.sprintSpeed", 2.0f },
		                      { "playerMovement.raw.crouchSpeed", 2.0f },
		                      { "playerMovement.raw.adsSpeed", 2.0f } };
		return gait;
	}

	const char* kLegacyMovement = R"({"format":1,"playerMovement":{"flySpeedMultiplier":5.0}})";

	void PathsAndGate()
	{
		using namespace ImportRecord;
		CHECK(PathFor("dir", "Save1") == fs::path("dir") / "import-records" / "Save1.done");
		CHECK(PathFor("dir", "My:Save/1?") == fs::path("dir") / "import-records" / "My_Save_1_.done");
		CHECK(Decide(false, false) == Gate::Run);
		CHECK(Decide(false, true) == Gate::SkipFlag);
		CHECK(Decide(true, false) == Gate::SkipRecord); // the record wins over a lost flag
		CHECK(Decide(true, true) == Gate::SkipRecord);
	}

	// 1: the record is there, the module file was deleted: the old file is not read again.
	void RecordSurvivesLostFile(const fs::path& root)
	{
		const fs::path base      = root / "t1";
		const fs::path legacyDir = base / "Older";
		WriteBytes(legacyDir / "Save1.json", kLegacyMovement);
		Own own(base, "BestMovement", kSession);
		CHECK(ImportRecord::Make(own.Record()));
		CHECK(MovementImport::ImportSession(legacyDir.string(), own.store, nullptr) == MovementImport::Result::AlreadyDone);
		CHECK(Number(own.store, "playerMovement.flySpeedMultiplier") < 0.0);
		own.store.Commit(true);
		CHECK(!fs::exists(base / "BestMovement" / "Save1.json")); // nothing was written
	}

	// 2: the record is there, the module file is broken.
	void RecordSurvivesBrokenFile(const fs::path& root)
	{
		const fs::path base      = root / "t2";
		const fs::path legacyDir = base / "Older";
		WriteBytes(legacyDir / "Save1.json", kLegacyMovement);
		WriteBytes(base / "BestMovement" / "Save1.json", "{");
		Own own(base, "BestMovement", kSession);
		CHECK(ImportRecord::Make(own.Record()));
		CHECK(MovementImport::ImportSession(legacyDir.string(), own.store, nullptr) == MovementImport::Result::AlreadyDone);
		CHECK(Number(own.store, "playerMovement.flySpeedMultiplier") < 0.0);
	}

	// 3: the old file's four gait rows equal its Move Speed: none reaches the module file, also when
	// that file already carries the current schema. The old multipliers are handed back.
	void GaitCopiesAreDropped(const fs::path& root)
	{
		const fs::path base      = root / "t3";
		const fs::path legacyDir = base / "Older";
		WriteBytes(legacyDir / "Save1.json", OldMovementFile("1.5"));
		Own own(base, "BestMovement", kSession);
		own.store.Set("playerMovement.schema", 2.0);

		const MovementImport::GaitCopies         gait = Gait();
		std::vector<MovementImport::DroppedCopy> dropped;
		CHECK(MovementImport::ImportSession(legacyDir.string(), own.store, nullptr, &gait, &dropped) == MovementImport::Result::Imported);
		CHECK(Number(own.store, "playerMovement.raw.normalSpeed") < 0.0);
		CHECK(Number(own.store, "playerMovement.raw.sprintSpeed") < 0.0);
		CHECK(Number(own.store, "playerMovement.raw.crouchSpeed") < 0.0);
		CHECK(Number(own.store, "playerMovement.raw.adsSpeed") < 0.0);
		CHECK(Number(own.store, "playerMovement.raw.jumpSpeed") == 2.0);
		CHECK(Number(own.store, "playerMovement.attr.moveSpeed") == 1.5);
		CHECK(dropped.size() == 4);
		for (const MovementImport::DroppedCopy& copy : dropped)
			CHECK(copy.oldMultiplier == 1.5f);
		CHECK(fs::exists(own.Record()));
	}

	// 4: a row that differs from Move Speed is the player's own and stays; rows saved under the schema
	// that no longer copied are kept whatever they hold.
	void OwnRowsStay(const fs::path& root)
	{
		const MovementImport::GaitCopies gait = Gait();
		{
			const fs::path base      = root / "t4a";
			const fs::path legacyDir = base / "Older";
			WriteBytes(legacyDir / "Save1.json", OldMovementFile("2.0"));
			Own                                      own(base, "BestMovement", kSession);
			std::vector<MovementImport::DroppedCopy> dropped;
			CHECK(MovementImport::ImportSession(legacyDir.string(), own.store, nullptr, &gait, &dropped) ==
			      MovementImport::Result::Imported);
			CHECK(Number(own.store, "playerMovement.raw.normalSpeed") == 2.0);
			CHECK(Number(own.store, "playerMovement.raw.sprintSpeed") < 0.0);
			CHECK(dropped.size() == 3);
		}
		{
			const fs::path base      = root / "t4b";
			const fs::path legacyDir = base / "Older";
			WriteBytes(legacyDir / "Save1.json", OldMovementFile("1.5", "2"));
			Own                                      own(base, "BestMovement", kSession);
			std::vector<MovementImport::DroppedCopy> dropped;
			CHECK(MovementImport::ImportSession(legacyDir.string(), own.store, nullptr, &gait, &dropped) ==
			      MovementImport::Result::Imported);
			CHECK(Number(own.store, "playerMovement.raw.normalSpeed") == 1.5);
			CHECK(Number(own.store, "playerMovement.raw.adsSpeed") == 1.5);
			CHECK(dropped.empty());
		}
	}

	// 5: no old file: the session is marked, the module file and the record exist, the next call does nothing.
	void NoOldFile(const fs::path& root)
	{
		const fs::path base = root / "t5";
		Own            own(base, "BestMovement", kSession);
		CHECK(MovementImport::ImportSession((base / "Older").string(), own.store, nullptr) == MovementImport::Result::NothingToImport);
		CHECK(fs::exists(base / "BestMovement" / "Save1.json"));
		CHECK(fs::exists(own.Record()));
		CHECK(MovementImport::ImportSession((base / "Older").string(), own.store, nullptr) == MovementImport::Result::AlreadyDone);
	}

	// 6: the record is there and the module file is fine: the old file is not read.
	void RecordWithGoodFile(const fs::path& root)
	{
		const fs::path base      = root / "t6";
		const fs::path legacyDir = base / "Older";
		WriteBytes(legacyDir / "Save1.json", kLegacyMovement);
		WriteBytes(base / "BestMovement" / "Save1.json", R"({"format":1,"playerMovement":{"flySpeedMultiplier":3.0}})");
		Own own(base, "BestMovement", kSession);
		CHECK(ImportRecord::Make(own.Record()));
		CHECK(MovementImport::ImportSession(legacyDir.string(), own.store, nullptr) == MovementImport::Result::AlreadyDone);
		CHECK(Number(own.store, "playerMovement.flySpeedMultiplier") == 3.0);
	}

	// 7: the module file cannot be written (the temp file's name is taken): the import is not marked
	// done and no record is made, so the next start imports again; once the file is written the record follows.
	void FailedCommitLeavesNoRecord(const fs::path& root)
	{
		const fs::path base      = root / "t7";
		const fs::path legacyDir = base / "Older";
		WriteBytes(legacyDir / "Save1.json", kLegacyMovement);
		Own             own(base, "BestMovement", kSession);
		const fs::path  blocker = base / "BestMovement" / "Save1.json.tmp";
		std::error_code ec;
		fs::create_directories(blocker, ec);

		CHECK(MovementImport::ImportSession(legacyDir.string(), own.store, nullptr) == MovementImport::Result::Imported);
		CHECK(!fs::exists(own.Record()));

		fs::remove(blocker, ec);
		own.store.ReloadFromDisk(); // a reload drops what was staged: the import must run again
		CHECK(Number(own.store, "playerMovement.flySpeedMultiplier") < 0.0);
		CHECK(MovementImport::ImportSession(legacyDir.string(), own.store, nullptr) == MovementImport::Result::Imported);
		CHECK(Number(own.store, "playerMovement.flySpeedMultiplier") == 5.0);
		CHECK(fs::exists(own.Record()));

		// The values are on disk: a fresh store reads them.
		SessionStore again("BestMovement");
		again.Initialize(base.string());
		again.Reload(kSession);
		CHECK(Number(again, "playerMovement.flySpeedMultiplier") == 5.0);
	}

	// 8: the module file holds the flag but its record was never made (a crash between the two writes,
	// or a file from before records): nothing is imported, the record is made.
	void FlagWithoutRecord(const fs::path& root)
	{
		const fs::path base      = root / "t8";
		const fs::path legacyDir = base / "Older";
		WriteBytes(legacyDir / "Save1.json", kLegacyMovement);
		WriteBytes(base / "BestMovement" / "Save1.json", R"({"format":1,"playerMovement":{"imported":true}})");
		Own own(base, "BestMovement", kSession);
		CHECK(!fs::exists(own.Record()));
		CHECK(MovementImport::ImportSession(legacyDir.string(), own.store, nullptr) == MovementImport::Result::AlreadyDone);
		CHECK(Number(own.store, "playerMovement.flySpeedMultiplier") < 0.0);
		CHECK(fs::exists(own.Record()));
	}

	// 9: the same guard in Weapons: lost file, broken file, no old file, good file, failed commit.
	void WeaponsGuard(const fs::path& root)
	{
		using namespace WeaponsImport;
		const char* legacy = R"({"format":1,"playerWeapons":{"autoRestock":true}})";

		auto autoRestock = [](const SessionStore& store) { return store.Get("playerWeapons.autoRestock", nullptr); };

		{
			const fs::path base      = root / "w1";
			const fs::path legacyDir = base / "Older";
			WriteBytes(legacyDir / "Save1.json", legacy);
			Own own(base, "BestWeapons", kSession);
			CHECK(ImportRecord::Make(own.Record()));
			CHECK(ImportSession(legacyDir.string(), own.store, nullptr) == Result::AlreadyDone);
			CHECK(autoRestock(own.store).is_null());
		}
		{
			const fs::path base      = root / "w2";
			const fs::path legacyDir = base / "Older";
			WriteBytes(legacyDir / "Save1.json", legacy);
			WriteBytes(base / "BestWeapons" / "Save1.json", "{");
			Own own(base, "BestWeapons", kSession);
			CHECK(ImportRecord::Make(own.Record()));
			CHECK(ImportSession(legacyDir.string(), own.store, nullptr) == Result::AlreadyDone);
			CHECK(autoRestock(own.store).is_null());
		}
		{
			const fs::path base = root / "w5";
			Own            own(base, "BestWeapons", kSession);
			CHECK(ImportSession((base / "Older").string(), own.store, nullptr) == Result::NothingToImport);
			CHECK(fs::exists(base / "BestWeapons" / "Save1.json"));
			CHECK(fs::exists(own.Record()));
		}
		{
			const fs::path base      = root / "w6";
			const fs::path legacyDir = base / "Older";
			WriteBytes(legacyDir / "Save1.json", legacy);
			WriteBytes(base / "BestWeapons" / "Save1.json", R"({"format":1,"playerWeapons":{"autoRestock":false}})");
			Own own(base, "BestWeapons", kSession);
			CHECK(ImportRecord::Make(own.Record()));
			CHECK(ImportSession(legacyDir.string(), own.store, nullptr) == Result::AlreadyDone);
			CHECK(autoRestock(own.store) == false);
		}
		{
			const fs::path base      = root / "w7";
			const fs::path legacyDir = base / "Older";
			WriteBytes(legacyDir / "Save1.json", legacy);
			Own             own(base, "BestWeapons", kSession);
			const fs::path  blocker = base / "BestWeapons" / "Save1.json.tmp";
			std::error_code ec;
			fs::create_directories(blocker, ec);

			CHECK(ImportSession(legacyDir.string(), own.store, nullptr) == Result::Imported);
			CHECK(!fs::exists(own.Record()));

			fs::remove(blocker, ec);
			own.store.ReloadFromDisk();
			CHECK(autoRestock(own.store).is_null());
			CHECK(ImportSession(legacyDir.string(), own.store, nullptr) == Result::Imported);
			CHECK(autoRestock(own.store) == true);
			CHECK(fs::exists(own.Record()));
		}
		{
			const fs::path base      = root / "w8";
			const fs::path legacyDir = base / "Older";
			WriteBytes(legacyDir / "Save1.json", legacy);
			WriteBytes(base / "BestWeapons" / "Save1.json", R"({"format":1,"playerWeapons":{"imported":true}})");
			Own own(base, "BestWeapons", kSession);
			CHECK(ImportSession(legacyDir.string(), own.store, nullptr) == Result::AlreadyDone);
			CHECK(autoRestock(own.store).is_null());
			CHECK(fs::exists(own.Record()));
		}
	}
}

int RunImportRecordTest()
{
	const fs::path  root = fs::temp_directory_path() / "bettercheats_import_record_test";
	std::error_code ec;
	fs::remove_all(root, ec);
	fs::create_directories(root, ec);

	PathsAndGate();
	RecordSurvivesLostFile(root);
	RecordSurvivesBrokenFile(root);
	GaitCopiesAreDropped(root);
	OwnRowsStay(root);
	NoOldFile(root);
	RecordWithGoodFile(root);
	FailedCommitLeavesNoRecord(root);
	FlagWithoutRecord(root);
	WeaponsGuard(root);

	fs::remove_all(root, ec);
	if (g_failed == 0) std::printf("all checks passed\n");
	return g_failed == 0 ? 0 : 1;
}
