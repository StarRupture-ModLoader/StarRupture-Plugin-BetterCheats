#pragma once

#include <algorithm>
#include <cstdint>
#include <vector>

// When to retry a lookup by name that hasn't resolved yet. Such a lookup walks
// the whole object table, so misses back off and no two share a frame.
// No SDK includes: tests/cdo_retry_test.cpp builds this without the game.
namespace BetterCheats
{
	// The wait after the first miss, and the longest one the doubling reaches.
	constexpr float kCdoRetryInterval    = 5.0f;
	constexpr float kCdoRetryMaxInterval = 30.0f;

	// Shared by every lookup. Game thread only.
	struct CdoLookupGate
	{
		uint64_t frame     = 1; // advanced once per engine tick
		uint64_t usedFrame = 0; // the last frame a lookup ran in
		uint32_t restart   = 0; // advanced to start every backoff over
		uint32_t world     = 0; // advanced once per new world

		// Object indices of what has been equipped since the world began.
		std::vector<int32_t> equipped;

		void NewWorld()
		{
			equipped.clear();
			++restart;
			++world;
		}

		// Something equipped for the first time has just had its classes loaded,
		// so waiting lookups should not sit out the rest of their wait. Once per
		// item, so switching back and forth costs no further walks.
		void Equipped(int32_t item)
		{
			if (std::find(equipped.begin(), equipped.end(), item) != equipped.end()) return;
			equipped.push_back(item);
			++restart;
		}
	};
	inline CdoLookupGate g_cdoLookupGate;

	// One per lookup.
	struct CdoRetry
	{
		float    cooldown = 0.0f;
		float    interval = 0.0f;
		uint32_t restart  = 0;

		// Due again straight away, from the shortest wait.
		void Reset() { *this = {}; }

		// Counts down and says whether to look up now. A new world or a newly
		// equipped item loads new classes, so it starts the backoff over. A lookup that comes due in a
		// frame another one used stays due for the next.
		bool Due(float deltaSeconds, CdoLookupGate& gate = g_cdoLookupGate)
		{
			if (restart != gate.restart)
			{
				Reset();
				restart = gate.restart;
			}
			cooldown -= deltaSeconds;
			if (cooldown > 0.0f || gate.usedFrame == gate.frame) return false;

			gate.usedFrame = gate.frame;
			interval       = interval > 0.0f ? (std::min)(interval * 2.0f, kCdoRetryMaxInterval) : kCdoRetryInterval;
			cooldown       = interval;
			return true;
		}
	};
}
