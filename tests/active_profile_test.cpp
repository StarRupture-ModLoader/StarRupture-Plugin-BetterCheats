// Checks modules/common/active_profile.h without the game.
//   Built and run by tools\Build.ps1 as part of BetterCheatsTests.vcxproj.

#include "../modules/common/active_profile.h"

#include <cstdio>

using namespace BetterCheats;

static int g_failed = 0;
#define CHECK(x) ((x) ? void() : (++g_failed, void(std::printf("FAIL line %d: %s\n", __LINE__, #x))))

int RunActiveProfileTest()
{
	// Nothing read yet.
	{
		ActiveProfile p;
		CHECK(p.Index() == -1);
	}

	// Equip sets the index; unequip clears it; re-equip sets it again.
	{
		ActiveProfile p;
		CHECK(!p.Update(1, true, 2, 5));
		CHECK(p.Index() == 2);
		p.Update(1, false, -1, 5);
		CHECK(p.Index() == -1);
		p.Update(1, true, 3, 5);
		CHECK(p.Index() == 3);
	}

	// A change of world reports once, and with no weapon in hand it leaves none.
	{
		ActiveProfile p;
		p.Update(1, true, 0, 4);
		CHECK(p.Update(2, false, -1, 4));
		CHECK(p.Index() == -1);
		CHECK(!p.Update(2, false, -1, 4));
		CHECK(p.Index() == -1);
		// Re-equip after the change.
		CHECK(!p.Update(2, true, 1, 4));
		CHECK(p.Index() == 1);
	}

	// A held weapon that is not in the list gives none, never a neighbour's.
	{
		ActiveProfile p;
		p.Update(1, true, -1, 4);
		CHECK(p.Index() == -1);
		p.Update(1, true, 4, 4);
		CHECK(p.Index() == -1);
		p.Update(1, true, 9, 4);
		CHECK(p.Index() == -1);
		p.Update(1, true, 0, 0);
		CHECK(p.Index() == -1);
	}

	// The index follows each reading, so a list rebuilt in another order maps by
	// the weapon found, not by the earlier position.
	{
		ActiveProfile p;
		p.Update(1, true, 3, 5);
		CHECK(p.Index() == 3);
		p.Update(1, true, 1, 5);
		CHECK(p.Index() == 1);
		p.Update(1, false, -1, 5);
		CHECK(p.Index() == -1);
	}

	if (g_failed)
	{
		std::printf("%d check(s) failed\n", g_failed);
		return 1;
	}
	std::printf("all checks passed\n");
	return 0;
}
