// Checks modules/common/live_scan.h without the game.
//   Built and run by tools\Build.ps1 as part of BetterCheatsTests.vcxproj.

#include "../modules/common/live_scan.h"

#include <cstdio>

using namespace BetterCheats;

static int g_failed = 0;
#define CHECK(x) ((x) ? void() : (++g_failed, void(std::printf("FAIL line %d: %s\n", __LINE__, #x))))

namespace
{
	// The game as the weapons module sees it: a held set of instances, each alive
	// or not, and the object table scans it is charged for.
	struct Sim
	{
		LiveScanGate gate;
		int          held    = 0;
		int          valid   = 0;
		int          scans   = 0;
		int          granted = 0; // instances a scan would find right now

		void Tick(bool wanted, const LiveScanEvents& events)
		{
			if (!wanted)
			{
				// What SyncThrowInstances does when nothing needs the instances.
				gate.ShouldScan(false, events, held, valid);
				held = valid = 0;
				return;
			}
			if (gate.ShouldScan(true, events, held, valid))
			{
				++scans;
				held = valid = granted;
			}
		}
	};

	// 3600 ticks, one minute at 60 fps. The ability is granted at 600 with the
	// grenade equipped, a new character at 900 (the old instance dies and the new
	// one is granted at once), a new world at 2700 (the same). The equipped weapon
	// changes at 1200 and 2400 with the held set whole.
	// `devLog`: the instances are watched whatever Throw Force is, as in a dev
	// build. `changedAt`: the tick Throw Force leaves its default, -1 for never.
	int RunMinute(bool devLog, int changedAt)
	{
		Sim            sim;
		LiveScanEvents ev;
		ev.world = 1;
		for (int tick = 0; tick < 3600; ++tick)
		{
			ev.newCharacter = false;
			if (tick == 600)
			{
				sim.granted    = 1;
				ev.grenadeSlot = 5;
			}
			if (tick == 900)
			{
				ev.newCharacter = true;
				sim.valid       = 0;
			}
			if (tick == 1200 || tick == 2400) ev.weapon = tick;
			if (tick == 2700)
			{
				ev.world  = 2;
				sim.valid = 0;
			}
			sim.Tick(devLog || (changedAt >= 0 && tick >= changedAt), ev);
		}
		return sim.scans;
	}
}

int RunLiveScanTest()
{
	// Not wanted: never a scan, whatever happens.
	{
		LiveScanGate   gate;
		LiveScanEvents ev;
		CHECK(!gate.ShouldScan(false, ev, 0, 0));
		ev.newCharacter = true;
		ev.world        = 9;
		CHECK(!gate.ShouldScan(false, ev, 0, 0));
	}

	// First sight scans an empty set, and leaves a whole one alone.
	{
		LiveScanGate   gate;
		LiveScanEvents ev;
		CHECK(gate.ShouldScan(true, ev, 0, 0));
		CHECK(!gate.ShouldScan(true, ev, 1, 1));
	}
	{
		LiveScanGate   gate;
		LiveScanEvents ev;
		CHECK(!gate.ShouldScan(true, ev, 2, 2));
	}

	// A new character or world scans even a set that still looks whole.
	{
		LiveScanGate   gate;
		LiveScanEvents ev;
		gate.ShouldScan(true, ev, 1, 1);
		ev.newCharacter = true;
		CHECK(gate.ShouldScan(true, ev, 1, 1));
		ev.newCharacter = false;
		CHECK(!gate.ShouldScan(true, ev, 1, 1));
		ev.world = 4;
		CHECK(gate.ShouldScan(true, ev, 1, 1));
		CHECK(!gate.ShouldScan(true, ev, 1, 1));
	}

	// Something equipped scans only a set that is empty or has lost an instance.
	{
		LiveScanGate   gate;
		LiveScanEvents ev;
		gate.ShouldScan(true, ev, 1, 1);
		ev.grenadeSlot = 3;
		CHECK(!gate.ShouldScan(true, ev, 1, 1));
		ev.weapon = 8;
		CHECK(!gate.ShouldScan(true, ev, 1, 1));
		ev.weapon = 9;
		CHECK(gate.ShouldScan(true, ev, 1, 0));
		ev.weapon = 10;
		CHECK(gate.ShouldScan(true, ev, 0, 0));
		CHECK(!gate.ShouldScan(true, ev, 0, 0)); // no event, no scan, even with nothing held
	}

	// A dead instance alone scans nothing: only an event does.
	{
		LiveScanGate   gate;
		LiveScanEvents ev;
		gate.ShouldScan(true, ev, 1, 1);
		for (int i = 0; i < 100; ++i)
			CHECK(!gate.ShouldScan(true, ev, 1, 0));
	}

	// Wanted again after a spell of not: a first sight.
	{
		LiveScanGate   gate;
		LiveScanEvents ev;
		gate.ShouldScan(true, ev, 1, 1);
		gate.ShouldScan(false, ev, 0, 0);
		CHECK(gate.ShouldScan(true, ev, 0, 0));
	}

	// A scan that could not run asks again on the next tick.
	{
		LiveScanGate   gate;
		LiveScanEvents ev;
		CHECK(gate.ShouldScan(true, ev, 0, 0));
		gate.ScanFailed();
		CHECK(gate.ShouldScan(true, ev, 0, 0));
		CHECK(!gate.ShouldScan(true, ev, 1, 1));
	}

	// One minute at 60 fps: the scans are the events (first sight, the grant, the
	// new character, the new world), not the 3600 ticks.
	CHECK(RunMinute(true, -1) == 4);   // dev build, Throw Force at its default
	CHECK(RunMinute(true, 1000) == 4); // dev build, changed at 1000
	CHECK(RunMinute(false, 0) == 4);   // release build, changed from the start
	CHECK(RunMinute(false, -1) == 0);  // release build, at its default
	// Changed at 1000: one scan for the change, then the world; the grant and the
	// new character came while nothing was wanted.
	CHECK(RunMinute(false, 1000) == 2);

	if (g_failed)
	{
		std::printf("%d check(s) failed\n", g_failed);
		return 1;
	}
	std::printf("all checks passed\n");
	return 0;
}
