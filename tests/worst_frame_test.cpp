// Checks modules/common/worst_frame.h without the game.
//   Built and run by tools\Build.ps1 as part of BetterCheatsTests.vcxproj.

#include "../modules/common/worst_frame.h"

#include <cmath>
#include <cstdio>

using namespace BetterCheats;

static int g_failed = 0;
#define CHECK(x) ((x) ? void() : (++g_failed, void(std::printf("FAIL line %d: %s\n", __LINE__, #x))))

namespace
{
	bool Near(double a, double b)
	{
		return std::fabs(a - b) < 1e-9;
	}

	// 60 frames a second from `startSecond`, `seconds` seconds long. A frame costs
	// `base` ms, and the first frame of each second costs `spike` ms when it is not 0.
	int Feed(WorstFrame& w, int startSecond, int seconds, double base, double spike, WorstFrameSummary* last)
	{
		int closed = 0;
		for (int s = 0; s < seconds; ++s)
			for (int f = 0; f < 60; ++f)
			{
				WorstFrameSummary sum;
				const double      now  = startSecond + s + f / 60.0;
				const double      cost = (f == 0 && spike > 0.0) ? spike : base;
				if (w.Add(now, cost, sum))
				{
					++closed;
					if (last) *last = sum;
				}
			}
		return closed;
	}
}

int RunWorstFrameTest()
{
	// A steady 0.4 ms: the worst is the average.
	{
		WorstFrame        w;
		WorstFrameSummary last;
		CHECK(Feed(w, 10, 3, 0.4, 0.0, &last) == 2); // the third window is still open
		CHECK(last.window == 11);
		CHECK(last.count == 60);
		CHECK(Near(last.avg, 0.4));
		CHECK(Near(last.worst, 0.4));
	}

	// One 220 ms frame a second: the average looks fine, the worst does not.
	{
		WorstFrame        w;
		WorstFrameSummary last;
		CHECK(Feed(w, 0, 3, 0.4, 220.0, &last) == 2);
		CHECK(last.count == 60);
		CHECK(last.avg > 4.0 && last.avg < 4.2);
		CHECK(Near(last.worst, 220.0));
	}

	// The first window is partial: it closes with the samples it had.
	{
		WorstFrame        w;
		WorstFrameSummary sum;
		CHECK(!w.Add(5.5, 1.0, sum));
		CHECK(!w.Add(5.75, 3.0, sum));
		CHECK(w.Add(6.0, 2.0, sum));
		CHECK(sum.window == 5);
		CHECK(sum.count == 2);
		CHECK(Near(sum.avg, 2.0));
		CHECK(Near(sum.worst, 3.0));
	}

	// A second with no samples has no window; the next sample closes the last one.
	{
		WorstFrame        w;
		WorstFrameSummary sum;
		CHECK(!w.Add(1.2, 7.0, sum));
		CHECK(w.Add(4.9, 1.0, sum));
		CHECK(sum.window == 1);
		CHECK(sum.count == 1);
		CHECK(Near(sum.worst, 7.0));
		CHECK(w.Add(5.0, 1.0, sum));
		CHECK(sum.window == 4);
		CHECK(Near(sum.worst, 1.0));
	}

	// A sample opening a window starts its worst over.
	{
		WorstFrame        w;
		WorstFrameSummary sum;
		w.Add(0.1, 90.0, sum);
		CHECK(w.Add(1.1, 2.0, sum));
		CHECK(Near(sum.worst, 90.0));
		CHECK(w.Add(2.1, 1.0, sum));
		CHECK(Near(sum.worst, 2.0));
		CHECK(sum.count == 1);
	}

	// Flush closes a window that no later sample came to close, once and only when due.
	{
		WorstFrame        w;
		WorstFrameSummary sum;
		CHECK(!w.Flush(3.0, sum)); // nothing open
		w.Add(3.2, 40.0, sum);
		CHECK(!w.Flush(3.9, sum)); // same window
		CHECK(w.Flush(4.0, sum));
		CHECK(sum.window == 3);
		CHECK(sum.count == 1);
		CHECK(Near(sum.worst, 40.0));
		CHECK(!w.Flush(9.0, sum));    // closed already
		CHECK(!w.Add(9.5, 1.0, sum)); // opens a fresh window
	}

	// Reset drops the open window without reporting it.
	{
		WorstFrame        w;
		WorstFrameSummary sum;
		w.Add(2.0, 50.0, sum);
		w.Reset();
		CHECK(!w.Flush(10.0, sum));
		CHECK(!w.Add(10.0, 1.0, sum));
		CHECK(w.Add(11.0, 1.0, sum));
		CHECK(sum.count == 1);
		CHECK(Near(sum.worst, 1.0));
	}

	if (g_failed)
	{
		std::printf("%d check(s) failed\n", g_failed);
		return 1;
	}
	std::printf("all checks passed\n");
	return 0;
}
