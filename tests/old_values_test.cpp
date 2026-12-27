// Checks modules/common/old_values.h, the single-row undo of handover_pure.h, the shared
// record block (modules/common/shared_record.h) and the clean-up of old session records
// (modules/best_movement/old_records.h) without the game.
//   Built and run by tools\Build.ps1 as part of BetterCheatsTests.vcxproj.

#include "../modules/best_movement/old_records.h"
#include "../modules/common/handover_pure.h"
#include "../modules/common/old_values.h"
#include "../modules/common/session_store.h"
#include "../modules/common/shared_record.h"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <map>
#include <string>

using namespace BetterCheats;
using namespace BetterCheats::Handover;
namespace fs = std::filesystem;

static int g_failed = 0;
#define CHECK(x) ((x) ? void() : (++g_failed, void(std::printf("FAIL line %d: %s\n", __LINE__, #x))))

namespace
{
	// One float per row, as the game would hold it.
	struct Rig
	{
		std::map<std::string, float> game;
		bool                         Read(const ObjectId&, const std::string& row, float& out) const
		{
			auto it = game.find(row);
			if (it == game.end()) return false;
			out = it->second;
			return true;
		}
		void Write(const ObjectId&, const std::string& row, float v) { game[row] = v; }
	};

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

	// A named session loaded from the file in <base>\BestMovement.
	struct Own
	{
		SessionStore store;
		Own(const fs::path& base, const std::string& session) : store("BestMovement")
		{
			store.Initialize(base.string());
			store.Reload(session);
		}
	};

	void DropOldRecords()
	{
		std::error_code ec;
		const fs::path  root = fs::temp_directory_path() / "bettercheats_old_values_test";
		fs::remove_all(root, ec);

		// An earlier build's file: the four saved pairs and the four per-row records.
		{
			const fs::path file = root / "BestMovement" / "Save1.json";
			WriteBytes(
				file,
				R"({"format":1,"playerMovement":{"flySpeedMultiplier":5.0,)"
				R"("pair":{"moveSpeed":{"stock":1.0,"written":[1.5]},"moveSpeedMin":{"stock":0.0,"written":[0.5]},)"
				R"("moveSpeedMax":{"stock":10.0,"written":[4.0]},"maxEnergy":{"stock":230.0,"written":[460.0]}},)"
				R"("compose":{"moveSpeed":{"stored":true,"game":1.0,"written":1.5},"moveSpeedMin":{"stored":true,"game":0.0,"written":0.5},)"
				R"("moveSpeedMax":{"stored":true,"game":10.0,"written":4.0},"maxEnergy":{"stored":true,"game":230.0,"written":460.0}}}})");
			Own own(root, "Save1");
			CHECK(!own.store.Get("playerMovement.pair.moveSpeed", nullptr).is_null());
			CHECK(!own.store.Get("playerMovement.compose.maxEnergy", nullptr).is_null());
			MovementOld::DropOldRecords(own.store);
			own.store.Commit(true);

			Own again(root, "Save1");
			CHECK(again.store.Get("playerMovement.pair", nullptr).is_null());
			CHECK(again.store.Get("playerMovement.compose", nullptr).is_null());
			CHECK(again.store.Get("playerMovement.flySpeedMultiplier", 0.0).get<double>() == 5.0); // the rest stays
			CHECK(ReadBytes(file).find("pair") == std::string::npos);
			CHECK(ReadBytes(file).find("compose") == std::string::npos);
		}

		// A file with none of them is not touched.
		{
			const fs::path    file    = root / "BestMovement" / "Save2.json";
			const std::string content = R"({"format":1,"playerMovement":{"flySpeedMultiplier":5.0}})";
			WriteBytes(file, content);
			Own own(root, "Save2");
			MovementOld::DropOldRecords(own.store);
			own.store.Commit(true);
			CHECK(ReadBytes(file) == content);
		}
		fs::remove_all(root, ec);
	}

	void RowUndo()
	{
		const ObjectId id;
		Rig            rig;
		UndoList       list;
		rig.game["a"] = 1.0f;
		rig.game["b"] = 2.0f;
		list.Write(rig, id, "a", 3.0f);
		list.Write(rig, id, "b", 4.0f);
		CHECK(list.UndoRow(rig, id, "a") == UndoList::RowUndo::Restored && rig.game["a"] == 1.0f);
		CHECK(list.Size() == 1 && !list.Has(id, "a"));
		CHECK(list.UndoRow(rig, id, "a") == UndoList::RowUndo::NoEntry);
		rig.game["b"] = 9.0f; // the game changed it since
		CHECK(list.UndoRow(rig, id, "b") == UndoList::RowUndo::Left && rig.game["b"] == 9.0f && list.Empty());
		list.Write(rig, id, "a", 3.0f);
		rig.game.erase("a"); // the object is gone
		CHECK(list.UndoRow(rig, id, "a") == UndoList::RowUndo::Gone && list.Empty());
	}

	void OldCurve()
	{
		// The curve was scaled by 2.5 (stock peak 4, live 10) and still holds the written value.
		const float ratio = OldCurveRatio(true, 4.0f, 10.0f, 10.0f);
		CHECK(ratio == 2.5f);
		float points[2] = { 10.0f, 5.0f };
		UndoScaleByRatio(points, 2, ratio);
		CHECK(points[0] == 4.0f && points[1] == 2.0f);
		// Not stored, another value, or a zero point: nothing to undo.
		CHECK(OldCurveRatio(false, 4.0f, 10.0f, 10.0f) == 1.0f);
		CHECK(OldCurveRatio(true, 4.0f, 10.0f, 7.0f) == 1.0f);
		CHECK(OldCurveRatio(true, 0.0f, 10.0f, 10.0f) == 1.0f);
		CHECK(OldCurveRatio(true, 4.0f, 0.0f, 0.0f) == 1.0f);
	}

	void OldBaseline()
	{
		// The row was on (baseline 4.0 x 1.5) and the field still holds the product: it goes back.
		OldBaselineRepair fix = RepairFromOldBaseline(true, 4.0f, 1.5f, 6.0f, false);
		CHECK(fix.restore && fix.restoreTo == 4.0f);
		// The field holds some other value (the game changed it, or it was put back already).
		CHECK(!RepairFromOldBaseline(true, 4.0f, 1.5f, 5.0f, false).restore);
		CHECK(!RepairFromOldBaseline(true, 4.0f, 1.5f, 4.0f, false).restore);
		// A multiplier at 1.0 wrote nothing; no baseline was captured: nothing to repair.
		CHECK(!RepairFromOldBaseline(true, 4.0f, 1.0f, 4.0f, false).restore);
		CHECK(!RepairFromOldBaseline(true, 4.0f, 1.00005f, 4.0f, false).restore);
		CHECK(!RepairFromOldBaseline(false, 4.0f, 1.5f, 6.0f, false).restore);
		// A count was written as the nearest whole number: 3 x 1.5 = 4.5 became 5.
		fix = RepairFromOldBaseline(true, 3.0f, 1.5f, 5.0f, true);
		CHECK(fix.restore && fix.restoreTo == 3.0f);
		CHECK(!RepairFromOldBaseline(true, 3.0f, 1.5f, 4.0f, true).restore);
		// A row at zero (cooldown off) is a product like any other.
		fix = RepairFromOldBaseline(true, 2.0f, 0.0f, 0.0f, false);
		CHECK(fix.restore && fix.restoreTo == 2.0f);
	}

	// The order of the live update: the gait copy is read from the old file first (what the repair
	// sees, and whether the row is dropped), then the live field is repaired with that multiplier.
	struct GaitOutcome
	{
		bool  dropped;
		bool  restored;
		float restoreTo;
	};

	GaitOutcome GaitUpdate(std::optional<float> stored, float moveSpeed, float baseline, float live)
	{
		const OldGaitRow        row = ReadOldGaitRow(stored, moveSpeed, 0.0f, 2.0f);
		const OldBaselineRepair fix = RepairFromOldBaseline(true, baseline, row.oldMultiplier, live, false);
		return { row.dropCopy, fix.restore, fix.restoreTo };
	}

	void OldGaitRows()
	{
		// (a) Move Speed 1.5 and each gait row a copy of it: every field goes back to its stock
		// value and no gait multiplier stays.
		const float baselines[4] = { 350.0f, 700.0f, 270.0f, 250.0f };
		const float lives[4]     = { 525.0f, 1050.0f, 405.0f, 375.0f };
		for (int i = 0; i < 4; ++i)
		{
			const GaitOutcome o = GaitUpdate(1.5f, 1.5f, baselines[i], lives[i]);
			CHECK(o.dropped && o.restored && o.restoreTo == baselines[i]);
		}
		// (b) Walk 2.0 with Move Speed 1.5: put back to 350 and kept as the player's own row.
		const GaitOutcome own = GaitUpdate(2.0f, 1.5f, 350.0f, 700.0f);
		CHECK(!own.dropped && own.restored && own.restoreTo == 350.0f);
		// (c) A live value that matches nothing: left alone.
		CHECK(!GaitUpdate(1.5f, 1.5f, 350.0f, 400.0f).restored);
		// (d) No old file, or a multiplier at 1.0: nothing is written.
		CHECK(!GaitUpdate(std::nullopt, 1.5f, 350.0f, 350.0f).restored);
		CHECK(!GaitUpdate(std::nullopt, 1.5f, 350.0f, 525.0f).restored);
		CHECK(!GaitUpdate(1.0f, 1.5f, 350.0f, 350.0f).restored);
		CHECK(ReadOldGaitRow(std::nullopt, 1.5f, 0.0f, 2.0f).oldMultiplier == 1.0f);
	}

	void SharedBlock()
	{
		// Each copy opens, writes, closes in turn; the block lives until the process ends.
		SharedRecord first;
		CHECK(first.Open("OldValuesTest"));
		CHECK(first.CreatedBlock() && first.Get()->owner == Owner::None);
		first.Get()->owner = Owner::BuiltIn;
		SharedRecord second;
		CHECK(second.Open("OldValuesTest") && !second.CreatedBlock());
		CHECK(second.Get()->owner == Owner::BuiltIn);
		second.Get()->builtInKnowsHandover = true;
		first.Close(); // the creator's handle stays open
		second.Close();
		SharedRecord third;
		CHECK(third.Open("OldValuesTest") && !third.CreatedBlock());
		CHECK(third.Get()->owner == Owner::BuiltIn && third.Get()->builtInKnowsHandover);
		SharedRecord other;
		CHECK(other.Open("OldValuesTestOther") && other.Get()->owner == Owner::None); // another module: its own block
	}
}

int RunOldValuesTest()
{
	RowUndo();
	DropOldRecords();
	OldCurve();
	OldBaseline();
	OldGaitRows();
	SharedBlock();

	if (g_failed)
	{
		std::printf("%d check(s) failed\n", g_failed);
		return 1;
	}
	std::printf("all checks passed\n");
	return 0;
}
