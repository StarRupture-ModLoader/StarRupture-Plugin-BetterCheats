#pragma once

#include "session_store.h"

namespace BetterCheats::MovementOld
{
	// Earlier builds kept a record per row under "playerMovement.compose" and, for Move Speed,
	// its minimum and maximum, and Max Energy, a saved pair under "playerMovement.pair". The game
	// does not load such saved values back, so neither is used any more. Both are removed here,
	// once, without an undo entry: an undo entry stands for a change this process made to a live
	// object, and these are notes from an earlier run. Removing a key the file does not have
	// writes nothing, so a file without them stays as it is.
	inline void DropOldRecords(SessionStore& session)
	{
		session.Remove("playerMovement.pair");
		session.Remove("playerMovement.compose");
	}
}
