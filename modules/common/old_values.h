#pragma once

#include "cheat_math.h"

// What an earlier build left in the game's values or in the session file, and how to read it
// back. Pure: no game types, no I/O, no globals, so tests/old_values_test.cpp builds it without
// the game.
namespace BetterCheats::Handover
{
	// An old per-row file record of a scaled curve: by how much the live points were scaled, so that
	// UndoScaleByRatio puts them back. 1 when the record does not apply (not stored, or the curve
	// holds some other value now).
	inline float OldCurveRatio(bool stored, float game, float written, float live)
	{
		if (!stored || live != written || live == 0.0f || game == 0.0f) return 1.0f;
		return live / game;
	}

	// What an earlier version left in a raw field. It kept the field's stock value in the session
	// file (`baseline`) and wrote baseline * multiplier into the game; a game closed with the row
	// on holds that product. When the live value is still that product (a whole number for a
	// count) and the multiplier is not 1.0, the baseline goes back, once. Anything else is the
	// game's own value and is left alone.
	struct OldBaselineRepair
	{
		bool  restore   = false;
		float restoreTo = 0.0f;
	};

	// What the old file held for one gait row. `dropCopy`: the row is a copy of Move Speed an
	// earlier build wrote, so the new settings no longer keep it. `oldMultiplier`: what that
	// build had applied for the row, which the repair of the live value needs even when the row
	// is dropped (1.0 when the file held nothing).
	struct OldGaitRow
	{
		bool  dropCopy      = false;
		float oldMultiplier = 1.0f;
	};

	inline OldGaitRow ReadOldGaitRow(std::optional<float> stored, float moveSpeed, float savedSchema, float fixedIn)
	{
		OldGaitRow row;
		if (stored && std::isfinite(*stored)) row.oldMultiplier = *stored;
		row.dropCopy = OwesCascadedCopyDrop(stored, moveSpeed, savedSchema, fixedIn);
		return row;
	}

	inline OldBaselineRepair RepairFromOldBaseline(bool captured, float baseline, float multiplier, float live, bool wholeNumber)
	{
		OldBaselineRepair r;
		if (!captured || !DiffersFromDefault(multiplier, 1.0f)) return r;
		float written = baseline * multiplier;
		if (wholeNumber) written = static_cast<float>(static_cast<int>(written + 0.5f));
		if (live != written) return r;
		r.restore   = true;
		r.restoreTo = baseline;
		return r;
	}
}
