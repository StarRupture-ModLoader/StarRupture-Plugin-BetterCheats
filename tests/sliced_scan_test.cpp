// Checks modules/common/sliced_scan.h without the game.
//   Built and run by tools\Build.ps1 as part of BetterCheatsTests.vcxproj.

#include "../modules/common/sliced_scan.h"

#include <algorithm>
#include <cstdio>
#include <vector>

using namespace BetterCheats;

static int g_failed = 0;
#define CHECK(x) ((x) ? void() : (++g_failed, void(std::printf("FAIL line %d: %s\n", __LINE__, #x))))

namespace
{
	// A fake object table: a slot is a hit when it holds a positive number. Every
	// visit costs `visitMs` on a fake clock, so budgets can be checked exactly.
	struct Fake
	{
		std::vector<int> slots;
		double           now     = 0.0;
		double           visitMs = 0.01;
		int              lastSliceVisits = 0;
		int              maxSliceVisits  = 0;

		std::vector<int> AllAtOnce() const
		{
			std::vector<int> out;
			for (int v : slots)
				if (v > 0) out.push_back(v);
			return out;
		}

		SliceState Step(SlicedScan<int>& scan, std::uint32_t world, double budgetMs, int checkEvery = 4)
		{
			int visits = 0;
			auto visit = [&](int i, std::vector<int>& found)
			{
				now += visitMs;
				++visits;
				if (slots[static_cast<size_t>(i)] > 0) found.push_back(slots[static_cast<size_t>(i)]);
			};
			const SliceState s = scan.Run(static_cast<int>(slots.size()), world, budgetMs, visit, [&] { return now; }, checkEvery);
			lastSliceVisits    = visits;
			maxSliceVisits     = std::max(maxSliceVisits, visits);
			return s;
		}
	};

	Fake MakeTable(int n)
	{
		Fake f;
		for (int i = 0; i < n; ++i)
			f.slots.push_back(i % 3 == 0 ? i + 1 : 0);
		return f;
	}
}

int RunSlicedScanTest()
{
	// Nothing runs until a walk is begun.
	{
		Fake                f = MakeTable(10);
		SlicedScan<int>     scan;
		CHECK(f.Step(scan, 1, 1.0) == SliceState::Idle);
		CHECK(f.lastSliceVisits == 0);
	}

	// Split over many ticks, the result equals the all-at-once result, and is
	// available only on the tick that finishes the walk.
	{
		Fake            f = MakeTable(1000);
		SlicedScan<int> scan;
		scan.Begin(1);
		int ticks = 0;
		SliceState s = SliceState::More;
		while (s == SliceState::More)
		{
			s = f.Step(scan, 1, 0.2); // 0.2 ms at 0.01 ms a visit: about 20 visits
			++ticks;
		}
		CHECK(s == SliceState::Done);
		CHECK(ticks > 10);
		CHECK(scan.SweepVisits() == 1000);
		CHECK(scan.SweepSlices() == ticks);
		CHECK(scan.Take() == f.AllAtOnce());
		CHECK(!scan.Active());
		CHECK(f.Step(scan, 1, 0.2) == SliceState::Idle);
	}

	// No slice spends more than the budget plus one clock-check interval.
	{
		Fake            f = MakeTable(5000);
		SlicedScan<int> scan;
		scan.Begin(1);
		while (f.Step(scan, 1, 0.5) == SliceState::More) {}
		CHECK(f.maxSliceVisits * f.visitMs <= 0.5 + 4 * f.visitMs + 1e-9);
		CHECK(f.maxSliceVisits < 5000);
	}

	// A new world mid-walk drops the partial result and starts over from 0.
	{
		Fake            f = MakeTable(300);
		SlicedScan<int> scan;
		scan.Begin(1);
		CHECK(f.Step(scan, 1, 0.2) == SliceState::More);
		f.slots.assign(300, 0); // the new world: different objects
		f.slots[7]   = 70;
		f.slots[250] = 71;
		CHECK(f.Step(scan, 2, 0.2) == SliceState::Restarted);
		CHECK(f.lastSliceVisits == 0);
		CHECK(scan.Active());
		SliceState s = SliceState::More;
		while (s == SliceState::More) s = f.Step(scan, 2, 0.2);
		CHECK(s == SliceState::Done);
		CHECK(scan.SweepVisits() == 300);
		const std::vector<int> got = scan.Take();
		CHECK(got.size() == 2 && got[0] == 70 && got[1] == 71); // nothing left over from world 1
	}

	// Begin while a walk runs starts clean; Cancel stops and drops.
	{
		Fake            f = MakeTable(200);
		SlicedScan<int> scan;
		scan.Begin(1);
		CHECK(f.Step(scan, 1, 0.1) == SliceState::More);
		scan.Begin(1);
		CHECK(scan.SweepVisits() == 0);
		CHECK(f.Step(scan, 1, 0.1) == SliceState::More);
		scan.Cancel();
		CHECK(!scan.Active());
		CHECK(f.Step(scan, 1, 0.1) == SliceState::Idle);
		CHECK(scan.Take().empty());
	}

	// A zero budget still moves: each slice visits at least one check interval.
	{
		Fake            f = MakeTable(50);
		SlicedScan<int> scan;
		scan.Begin(1);
		int        ticks = 0;
		SliceState s     = SliceState::More;
		while (s == SliceState::More && ticks < 1000)
		{
			s = f.Step(scan, 1, 0.0);
			++ticks;
		}
		CHECK(s == SliceState::Done);
		CHECK(scan.Take() == f.AllAtOnce());
	}

	// A table that shrank below the cursor finishes the walk.
	{
		Fake            f = MakeTable(100);
		SlicedScan<int> scan;
		scan.Begin(1);
		CHECK(f.Step(scan, 1, 0.3) == SliceState::More);
		f.slots.resize(5);
		CHECK(f.Step(scan, 1, 0.3) == SliceState::Done);
	}

	return g_failed == 0 ? 0 : 1;
}
