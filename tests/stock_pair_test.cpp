// Checks modules/common/stock_pair.h, the single-row undo of handover_pure.h and the shared
// record block (modules/common/shared_record.h) without the game.
//   Built and run by tools\Build.ps1 as part of BetterCheatsTests.vcxproj.

#include "../modules/common/handover_pure.h"
#include "../modules/common/shared_record.h"
#include "../modules/common/stock_pair.h"

#include <cstdio>
#include <map>
#include <string>

using namespace BetterCheats;
using namespace BetterCheats::Handover;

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

	// A write through the list and the pair, as the movement rows do it: pair first, then game.
	void Set(Rig& rig, UndoList& list, StockPair& pair, float value)
	{
		const ObjectId id;
		list.Prepare(rig, id, "speed", value);
		NoteWrite(pair, list.Find(id, "speed")->stock, value);
		rig.Write(id, "speed", value);
	}

	void PairRestart()
	{
		// The game saves with k1, the player sets k2 and k3, the game closes without a save.
		// The save holds k1: it matches neither of the last two values.
		Rig       rig;
		UndoList  list;
		StockPair pair;
		rig.game["speed"] = 1.0f;
		Set(rig, list, pair, 1.25f);
		Set(rig, list, pair, 1.5f);
		Set(rig, list, pair, 1.75f);
		const float      saved = 1.25f; // what the game's save holds
		const PairResult r     = CheckPair(false, pair, saved);
		CHECK(r.outcome == PairOutcome::Restored && r.restoreTo == 1.0f && r.clear);

		// The value matches none of ours: the game changed it, recorded as found.
		CHECK(CheckPair(false, pair, 3.0f).outcome == PairOutcome::Found);
		// An entry wins over the pair, and no pair is no pair.
		CHECK(CheckPair(true, pair, saved).outcome == PairOutcome::EntryWins);
		CHECK(CheckPair(false, StockPair{}, saved).outcome == PairOutcome::NoPair);
	}

	void PairCrashSteps()
	{
		// Crash after the entry, after the pair, after the game write of a re-apply.
		for (int step = 0; step < 3; ++step)
		{
			Rig       rig;
			UndoList  list;
			StockPair pair;
			rig.game["speed"] = 1.0f;
			Set(rig, list, pair, 1.25f); // the first change completed
			const ObjectId id;
			list.Prepare(rig, id, "speed", 1.5f); // step 0: entry only
			if (step >= 1) NoteWrite(pair, list.Find(id, "speed")->stock, 1.5f);
			if (step >= 2) rig.Write(id, "speed", 1.5f);
			const float live = rig.game["speed"];
			CHECK(list.Find(id, "speed")->IsWritten(live)); // the undo finds it
			list.UndoAll(rig);
			CHECK(rig.game["speed"] == 1.0f);
			CHECK(CheckPair(false, pair, live).outcome == (pair.Has(live) ? PairOutcome::Restored : PairOutcome::Found));
		}
	}

	void PairListLimit()
	{
		StockPair pair;
		for (int i = 0; i < 20; ++i)
			NoteWrite(pair, 1.0f, 2.0f + static_cast<float>(i));
		CHECK(pair.count == kStockPairMax && pair.stock == 1.0f);
		CHECK(!pair.Has(2.0f) && !pair.Has(5.0f)); // the oldest four dropped
		CHECK(pair.Has(6.0f) && pair.Has(21.0f));  // the newest kept
		NoteWrite(pair, 1.0f, 21.0f);              // a value already in the list is not added twice
		CHECK(pair.count == kStockPairMax);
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

	void PairFile()
	{
		// The pair as the session file keeps it, and back.
		StockPair pair;
		NoteWrite(pair, 1.0f, 1.5f);
		NoteWrite(pair, 1.0f, 0.1f);
		const nlohmann::json j = PairToJson(pair);
		CHECK(j.at("stock") == 1.0f && j.at("written").size() == 2);
		const StockPair back = PairFromJson(nlohmann::json::parse(j.dump()));
		CHECK(back.valid && back.stock == 1.0f && back.count == 2 && back.Has(1.5f) && back.Has(0.1f));

		// Not valid: missing, wrong shape, no written value, a cleared pair.
		CHECK(!PairFromJson(nlohmann::json()).valid);
		CHECK(!PairFromJson(nlohmann::json::parse("{\"stock\":1.0}")).valid);
		CHECK(!PairFromJson(nlohmann::json::parse("{\"stock\":\"x\",\"written\":[2.0]}")).valid);
		CHECK(!PairFromJson(nlohmann::json::parse("{\"stock\":1.0,\"written\":[]}")).valid);
		ClearPair(pair);
		CHECK(!PairFromJson(PairToJson(pair)).valid);

		// A longer or repeated list in the file keeps what fits, once each.
		const StockPair dup = PairFromJson(nlohmann::json::parse("{\"stock\":1.0,\"written\":[2.0,2.0,3.0,\"x\"]}"));
		CHECK(dup.valid && dup.count == 2 && dup.Has(2.0f) && dup.Has(3.0f));
		nlohmann::json many = { { "stock", 1.0f }, { "written", nlohmann::json::array() } };
		for (int i = 0; i < kStockPairMax + 4; ++i)
			many["written"].push_back(static_cast<float>(i + 2));
		CHECK(PairFromJson(many).count == kStockPairMax);

		// A pair read back behaves like the one that was saved: restart restore.
		StockPair saved;
		NoteWrite(saved, 1.0f, 2.0f);
		const PairResult r = CheckPair(false, PairFromJson(PairToJson(saved)), 2.0f);
		CHECK(r.outcome == PairOutcome::Restored && r.restoreTo == 1.0f);
	}

	void OldRecord()
	{
		// The old per-row record becomes a pair with one written value; a record that was
		// not stored is no pair.
		const StockPair old = PairFromOldRecord(true, 1.0f, 2.5f);
		CHECK(old.valid && old.stock == 1.0f && old.count == 1 && old.Has(2.5f));
		CHECK(CheckPair(false, old, 2.5f).outcome == PairOutcome::Restored);
		CHECK(CheckPair(false, old, 1.7f).outcome == PairOutcome::Found);
		CHECK(!PairFromOldRecord(false, 1.0f, 2.5f).valid);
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

	void SharedBlock()
	{
		// Each copy opens, writes, closes in turn; the block lives until the process ends.
		SharedRecord first;
		CHECK(first.Open("StockPairTest"));
		CHECK(first.CreatedBlock() && first.Get()->owner == Owner::None);
		first.Get()->owner = Owner::BuiltIn;
		SharedRecord second;
		CHECK(second.Open("StockPairTest") && !second.CreatedBlock());
		CHECK(second.Get()->owner == Owner::BuiltIn);
		second.Get()->builtInKnowsHandover = true;
		first.Close(); // the creator's handle stays open
		second.Close();
		SharedRecord third;
		CHECK(third.Open("StockPairTest") && !third.CreatedBlock());
		CHECK(third.Get()->owner == Owner::BuiltIn && third.Get()->builtInKnowsHandover);
		SharedRecord other;
		CHECK(other.Open("StockPairTestOther") && other.Get()->owner == Owner::None); // another module: its own block
	}
}

int RunStockPairTest()
{
	PairRestart();
	PairCrashSteps();
	PairListLimit();
	RowUndo();
	PairFile();
	OldRecord();
	OldCurve();
	OldBaseline();
	SharedBlock();

	if (g_failed)
	{
		std::printf("%d check(s) failed\n", g_failed);
		return 1;
	}
	std::printf("all checks passed\n");
	return 0;
}
