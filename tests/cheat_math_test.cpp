// Checks BetterCheats/cheat_math.h without the game.
//   Built and run by tools\Build.ps1 as part of BetterCheatsTests.vcxproj.

#include "../BetterCheats/cheat_math.h"

#include <cstdio>
#include <initializer_list>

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

	if (g_failed)
	{
		std::printf("%d check(s) failed\n", g_failed);
		return 1;
	}
	std::printf("all checks passed\n");
	return 0;
}
