// Checks BetterCheats/cheat_math.h without the game.
//   Built and run by tools\Build.ps1 as part of BetterCheatsTests.vcxproj.

#include "../BetterCheats/cheat_math.h"

#include <cmath>
#include <cstdio>
#include <initializer_list>
#include <optional>

using namespace BetterCheats;

static int g_failed = 0;
#define CHECK(x) ((x) ? void() : (++g_failed, void(std::printf("FAIL line %d: %s\n", __LINE__, #x))))

int RunCheatMathTest()
{
	// A row back at 1.0 owes the game its stock value, however it got there:
	// a reset, a loaded preset or a slider dragged back.
	CHECK(OwesStockRestore(1.0f));
	CHECK(OwesStockRestore(1.00005f));
	CHECK(OwesStockRestore(0.99995f));

	// A row that is still changed owes nothing: it keeps writing.
	CHECK(!OwesStockRestore(1.35f));
	CHECK(!OwesStockRestore(1.25f));
	CHECK(!OwesStockRestore(0.0f));
	CHECK(!OwesStockRestore(1.01f));

	// The restore check and the "row is active" check never agree on one value.
	for (const float v : { 0.0f, 0.5f, 0.9999f, 1.0f, 1.00005f, 1.0002f, 2.0f })
		CHECK(OwesStockRestore(v) != DiffersFromDefault(v, 1.0f));

	// Rule: a user edit snaps to the nearest 0.01. An untouched row (1.0) stays 1.0,
	// and anything within half a hundredth of 1.0 reads as untouched ("off").
	CHECK(SnapToHundredth(1.0f) == 1.0f);
	CHECK(SnapToHundredth(1.003f) == 1.0f);
	CHECK(!DiffersFromDefault(SnapToHundredth(1.003f), 1.0f));
	CHECK(std::fabs(SnapToHundredth(1.006f) - 1.01f) < 0.00001f);
	CHECK(DiffersFromDefault(SnapToHundredth(1.006f), 1.0f));
	CHECK(std::fabs(SnapToHundredth(2.499f) - 2.5f) < 0.00001f);
	CHECK(SnapToHundredth(0.0f) == 0.0f);
	CHECK(std::fabs(SnapToHundredth(-0.004f)) < 0.00001f);
	CHECK(std::fabs(SnapToHundredth(-1.006f) + 1.01f) < 0.00001f);

	// A Walk value saved by an older build that equals Move Speed is the copy the
	// cascade wrote; one the player set apart from it is kept.
	CHECK(IsCascadedCopy(1.15f, 1.15f));
	CHECK(IsCascadedCopy(1.15f, 1.15005f));
	CHECK(IsCascadedCopy(5.0f, 5.0f));
	CHECK(!IsCascadedCopy(1.25f, 1.15f));
	CHECK(!IsCascadedCopy(1.0f, 1.15f));
	CHECK(!IsCascadedCopy(1.15f, 1.0f));
	CHECK(!IsCascadedCopy(1.1501f, 1.15f));
	// No stored Walk row: nothing to drop.
	CHECK(!IsCascadedCopy(std::nullopt, 1.15f));
	CHECK(!IsCascadedCopy(std::nullopt, 1.0f));
	// Both at 1.0: a copy, and dropping it changes nothing.
	CHECK(IsCascadedCopy(1.0f, 1.0f));
	// Not numbers are never a copy, so the load's own clamp deals with them.
	const float nan = std::nanf("");
	const float inf = HUGE_VALF;
	CHECK(!IsCascadedCopy(nan, 1.15f));
	CHECK(!IsCascadedCopy(1.15f, nan));
	CHECK(!IsCascadedCopy(nan, nan));
	CHECK(!IsCascadedCopy(inf, inf));

	// A copy is dropped only from a file older than the build that stopped writing it.
	CHECK(OwesCascadedCopyDrop(1.1f, 1.1f, 0.0f, 1.0f));
	CHECK(OwesCascadedCopyDrop(1.1f, 1.1f, 0.0f, 2.0f));
	CHECK(OwesCascadedCopyDrop(1.1f, 1.1f, 1.0f, 2.0f));
	CHECK(!OwesCascadedCopyDrop(1.1f, 1.1f, 1.0f, 1.0f));
	CHECK(!OwesCascadedCopyDrop(1.1f, 1.1f, 2.0f, 2.0f));
	CHECK(!OwesCascadedCopyDrop(1.3f, 1.1f, 1.0f, 2.0f));
	CHECK(!OwesCascadedCopyDrop(std::nullopt, 1.1f, 0.0f, 2.0f));
	// A row set apart from Move Speed on that row alone is kept, also when Move Speed is
	// at 1.00x (or absent from a preset, which reads as 1.00x) and from a file with no marker.
	CHECK(!OwesCascadedCopyDrop(1.5f, 1.0f, 0.0f, 2.0f));
	CHECK(!OwesCascadedCopyDrop(0.5f, 1.0f, 1.0f, 2.0f));
	CHECK(!OwesCascadedCopyDrop(1.0f, 1.5f, 0.0f, 2.0f));
	// A copy is dropped once: the file is then marked current and a second pass keeps nothing owed.
	CHECK(OwesCascadedCopyDrop(1.5f, 1.5f, 1.0f, 2.0f));
	CHECK(!OwesCascadedCopyDrop(std::nullopt, 1.5f, 2.0f, 2.0f));

	// A held value the game changed is written again; one it left alone is not.
	CHECK(!ShouldReapplyHeld(9999.0f, 9999.0f, 5.0f, 0));
	CHECK(ShouldReapplyHeld(160.0f, 9999.0f, 0.0f, 0));
	CHECK(ShouldReapplyHeld(160.0f, 9999.0f, 100.0f, 0));

	// After a repair the next one waits: 0.5 s, then 1 s, 2 s, 4 s, 8 s, 16 s (counter 1 to 6).
	CHECK(!ShouldReapplyHeld(160.0f, 9999.0f, 0.1f, 1));
	CHECK(ShouldReapplyHeld(160.0f, 9999.0f, 0.5f, 1));
	CHECK(!ShouldReapplyHeld(160.0f, 9999.0f, 0.9f, 2));
	CHECK(ShouldReapplyHeld(160.0f, 9999.0f, 1.0f, 2));
	CHECK(!ShouldReapplyHeld(160.0f, 9999.0f, 1.9f, 3));
	CHECK(ShouldReapplyHeld(160.0f, 9999.0f, 2.0f, 3));
	CHECK(!ShouldReapplyHeld(160.0f, 9999.0f, 7.9f, 5));
	CHECK(ShouldReapplyHeld(160.0f, 9999.0f, 8.0f, 5));
	CHECK(!ShouldReapplyHeld(160.0f, 9999.0f, 15.9f, 6));
	CHECK(ShouldReapplyHeld(160.0f, 9999.0f, 16.0f, 6));

	// The gap stops growing at the cap, even for a counter that ran past it.
	CHECK(ShouldReapplyHeld(160.0f, 9999.0f, 16.0f, 40));
	CHECK(!ShouldReapplyHeld(160.0f, 9999.0f, 15.0f, 40));

	// A garbage reading is never repaired.
	CHECK(!ShouldReapplyHeld(std::nanf(""), 9999.0f, 100.0f, 0));

	// The counter grows by one per repair, stops at the cap, and starts over after
	// a calm spell.
	CHECK(NextFastRepairs(0, 0.0f) == 1);
	CHECK(NextFastRepairs(1, 0.5f) == 2);
	CHECK(NextFastRepairs(5, 2.0f) == 6);
	CHECK(NextFastRepairs(6, 2.0f) == 6);
	CHECK(NextFastRepairs(6, 29.9f) == 6);
	CHECK(NextFastRepairs(6, 30.0f) == 1);
	CHECK(NextFastRepairs(0, 100.0f) == 1);

	// Keep ammo stocked seeds again when the ammo item or the clips value changes,
	// and not otherwise.
	{
		int a = 0, b = 0;
		CHECK(!NeedsReseed(3.0f, &a, 3.0f, &a));
		CHECK(!NeedsReseed(3.0f, &a, 3.00005f, &a));
		CHECK(NeedsReseed(3.0f, &a, 4.0f, &a));
		CHECK(NeedsReseed(3.0f, &a, 3.0f, &b));
		CHECK(NeedsReseed(3.0f, nullptr, 3.0f, &a));
		CHECK(NeedsReseed(-1.0f, nullptr, 3.0f, &a)); // never seeded
	}

	// The "[restocking]" tag shows for under a second after an add.
	CHECK(!IsRestockingNow(0, 5000));
	CHECK(IsRestockingNow(5000, 5000));
	CHECK(IsRestockingNow(5000, 5999));
	CHECK(!IsRestockingNow(5000, 6000));
	CHECK(!IsRestockingNow(5000, 4999));

	// A session's saved config applies only in the gameplay world, and only with a name.
	// The main menu fires the same event while the game instance still holds the
	// previous world's name: that must never apply.
	CHECK(!ShouldApplySessionConfig(false, "ZZ PerfTest"));
	CHECK(SessionApplySkipReason(false, "ZZ PerfTest") == SessionSkip::MainMenu);
	CHECK(SessionApplySkipReason(false, "") == SessionSkip::MainMenu);
	CHECK(!ShouldApplySessionConfig(true, ""));
	CHECK(SessionApplySkipReason(true, "") == SessionSkip::EmptyName);
	CHECK(ShouldApplySessionConfig(true, "Rel128"));      // a new world
	CHECK(ShouldApplySessionConfig(true, "ZZ PerfTest")); // the same world loaded again
	CHECK(SessionApplySkipReason(true, "Rel128") == SessionSkip::None);
	// Hot reload into a running world resolves its own name in the gameplay world.
	CHECK(ShouldApplySessionConfig(true, "Rel128"));

	// The speed log's settle window keeps the peak horizontal speed and is due one
	// second after the gait changed; a new gait drops the window and starts again.
	{
		SpeedSettleWindow w;
		CHECK(!w.Due(0));
		w.Observe(0, 1000);
		w.AddSample(3.0f, 4.0f);
		w.AddSample(1.0f, 0.0f);
		CHECK(!w.Due(1999));
		CHECK(w.Due(2000));
		CHECK(std::fabs(w.Peak() - 5.0f) < 0.0001f);
		w.Observe(0, 2500); // same gait: the window stays
		CHECK(w.Due(2500));
		w.Close();
		CHECK(!w.Due(9000)); // one line per change
		w.Observe(0, 9000);
		CHECK(!w.Due(9000));
		w.Observe(2, 9100); // new gait
		CHECK(!w.Due(9200));
		CHECK(w.Peak() == 0.0f);
		w.Observe(1, 9500); // changed again before it was due: dropped, new start
		w.AddSample(0.0f, 2.0f);
		CHECK(!w.Due(10499));
		CHECK(w.Due(10500));
		CHECK(w.Peak() == 2.0f);
		SpeedSettleWindow still;
		still.Observe(2, 100); // did not move
		CHECK(still.Due(1100));
		CHECK(still.Peak() == 0.0f);
	}

	// A live object is written only when its value is off the wanted one by more
	// than rounding; a value already right is left alone.
	CHECK(!LiveValueNeedsWrite(2500.0, 2500.0));
	CHECK(!LiveValueNeedsWrite(2500.0000001, 2500.0));
	CHECK(LiveValueNeedsWrite(2500.0, 12500.0));
	CHECK(LiveValueNeedsWrite(12500.0, 2500.0));
	CHECK(LiveValueNeedsWrite(0.0, 0.5));
	CHECK(!LiveValueNeedsWrite(0.0, 0.0));

	// The live-object scan is due at once, then once a second, and again at once
	// when the world changes or after a Reset.
	{
		LiveScanTimer t;
		CHECK(t.Due(0.016f, 1, 1.0f));
		CHECK(!t.Due(0.5f, 1, 1.0f));
		CHECK(!t.Due(0.4f, 1, 1.0f));
		CHECK(t.Due(0.2f, 1, 1.0f));
		CHECK(!t.Due(0.5f, 1, 1.0f));
		CHECK(t.Due(0.016f, 2, 1.0f)); // new world
		CHECK(!t.Due(0.5f, 2, 1.0f));
		t.Reset();
		CHECK(t.Due(0.016f, 2, 1.0f));
		CHECK(!t.Due(0.016f, 2, 1.0f));
	}

	// The grenade log line is printed only when a value in it changed.
	{
		const double a[] = { 2500.0, 2500.0 };
		const double b[] = { 2500.0, 12500.0 };
		CHECK(SameValues(a, 2, a, 2));
		CHECK(!SameValues(a, 2, b, 2));
		CHECK(!SameValues(a, 2, a, 1));
		CHECK(SameValues(a, 0, b, 0));
	}

	if (g_failed)
	{
		std::printf("%d check(s) failed\n", g_failed);
		return 1;
	}
	std::printf("all checks passed\n");
	return 0;
}
