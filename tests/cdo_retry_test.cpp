// Checks modules/common/cdo_retry.h without the game.
//   Built and run by tools\Build.ps1 as part of BetterCheatsTests.vcxproj.

#include "../modules/common/cdo_retry.h"

#include <cstdio>

using namespace BetterCheats;

static int g_failed = 0;
#define CHECK(x) ((x) ? void() : (++g_failed, void(std::printf("FAIL line %d: %s\n", __LINE__, #x))))

// One frame of one lookup.
static bool Step(CdoRetry& retry, CdoLookupGate& gate, float deltaSeconds)
{
	++gate.frame;
	return retry.Due(deltaSeconds, gate);
}

int RunCdoRetryTest()
{
	// Due at once, then 5, 10, 20, 30 and 30 seconds apart.
	{
		CdoLookupGate gate;
		CdoRetry      retry;
		CHECK(Step(retry, gate, 1.0f));
		for (const int wait : { 5, 10, 20, 30, 30 })
		{
			for (int s = 1; s < wait; ++s)
				CHECK(!Step(retry, gate, 1.0f));
			CHECK(Step(retry, gate, 1.0f));
		}
	}

	// One lookup a frame; the rest run on the frames after.
	{
		CdoLookupGate gate;
		CdoRetry      a, b, c;
		CHECK(a.Due(0.1f, gate));
		CHECK(!b.Due(0.1f, gate));
		CHECK(!c.Due(0.1f, gate));
		++gate.frame;
		CHECK(!a.Due(0.1f, gate));
		CHECK(b.Due(0.1f, gate));
		CHECK(!c.Due(0.1f, gate));
		++gate.frame;
		CHECK(c.Due(0.1f, gate));
	}

	// A new world and a reset both start the backoff over.
	{
		CdoLookupGate gate;
		CdoRetry      retry;
		CHECK(Step(retry, gate, 1.0f));
		CHECK(Step(retry, gate, 5.0f));
		CHECK(!Step(retry, gate, 1.0f));
		gate.NewWorld();
		CHECK(Step(retry, gate, 1.0f));
		CHECK(retry.interval == kCdoRetryInterval);

		retry.Reset();
		CHECK(Step(retry, gate, 1.0f));
		CHECK(retry.interval == kCdoRetryInterval);
	}

	// Something equipped for the first time starts the backoff over, once a world.
	{
		CdoLookupGate gate;
		CdoRetry      retry;
		CHECK(Step(retry, gate, 1.0f));
		CHECK(!Step(retry, gate, 1.0f));
		gate.Equipped(7);
		CHECK(Step(retry, gate, 1.0f));
		gate.Equipped(7);
		CHECK(!Step(retry, gate, 1.0f));
		gate.NewWorld();
		CHECK(Step(retry, gate, 1.0f));
		gate.Equipped(7);
		CHECK(Step(retry, gate, 1.0f));
	}

	// The world counter moves with a new world only, not with an equip.
	{
		CdoLookupGate  gate;
		const uint32_t start = gate.world;
		gate.Equipped(7);
		CHECK(gate.world == start);
		gate.NewWorld();
		CHECK(gate.world == start + 1);
		gate.Equipped(7);
		CHECK(gate.world == start + 1);
	}

	if (g_failed)
	{
		std::printf("%d check(s) failed\n", g_failed);
		return 1;
	}
	std::printf("all checks passed\n");
	return 0;
}
