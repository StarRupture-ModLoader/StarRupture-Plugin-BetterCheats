// Checks BetterCheats/building_ids.h without the game.
//   Built and run by tools\Build.ps1 as part of BetterCheatsTests.vcxproj.

#include "../BetterCheats/building_ids.h"

#include <cstdio>
#include <cstring>

using namespace BetterCheats;

static int g_failed = 0;
#define CHECK(x) ((x) ? void() : (++g_failed, void(std::printf("FAIL line %d: %s\n", __LINE__, #x))))

// A game that numbers the windows from `first`, without the entry `gone`.
static auto Game(int64_t first, const char* gone = "")
{
	return [first, gone](const char* name, int64_t& value)
	{
		if (std::strcmp(name, gone) == 0) return false;
		for (int i = 0; i < 4; ++i)
			if (std::strcmp(name, BuildingIds::kWindows[i]) == 0)
			{
				value = first + i;
				return true;
			}
		return false;
	};
}

int RunBuildingIdsTest()
{
	// Nothing matches before the names are read, zero included.
	{
		const BuildingIds::Group<4> windows;
		CHECK(!windows.Known());
		CHECK(!windows.Has(0));
	}

	// The values are the running game's, whatever its numbering.
	for (const int64_t first : { 360, 361 })
	{
		BuildingIds::Group<4> windows;
		std::string           missing;
		windows.Read(BuildingIds::kWindows, Game(first), missing);
		CHECK(windows.Known());
		CHECK(missing.empty());
		CHECK(windows.Has(first) && windows.Has(first + 3));
		CHECK(!windows.Has(first - 1) && !windows.Has(first + 4));
	}

	// One unknown name turns the whole group off and is named.
	{
		BuildingIds::Group<4> windows;
		std::string           missing;
		windows.Read(BuildingIds::kWindows, Game(360, "ViewportRight"), missing);
		CHECK(!windows.Known());
		CHECK(!windows.Has(360));
		CHECK(missing == "ViewportRight");
	}

	std::printf(g_failed ? "%d check(s) failed\n" : "all checks passed\n", g_failed);
	return g_failed ? 1 : 0;
}
