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
	SharedBlock();

	if (g_failed)
	{
		std::printf("%d check(s) failed\n", g_failed);
		return 1;
	}
	std::printf("all checks passed\n");
	return 0;
}
