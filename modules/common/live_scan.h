#pragma once

#include <cstdint>

// When to look for the live instances of a game class again. Finding them
// walks the whole object table, so it runs on an event (a new character, a new
// world, something equipped) and never on a timer or every frame.
// No SDK includes: tests/live_scan_test.cpp builds this without the game.
namespace BetterCheats
{
	/// What the caller saw this tick.
	struct LiveScanEvents
	{
		bool          newCharacter = false; // the local character is not the one seen last
		std::uint32_t world        = 0;     // CdoLookupGate::world
		std::int32_t  grenadeSlot  = -1;    // object index of the equipped grenade, -1 for none
		std::int32_t  weapon       = -1;    // object index of the last equipped weapon, -1 for none
	};

	/// Decides, from one tick's events, whether to scan. Game thread only.
	class LiveScanGate
	{
	public:
		/// Whether to scan the object table now. `wanted` says whether anything
		/// needs the instances; `held` is how many are kept and `valid` how many of
		/// those are still alive.
		///
		/// A new character or world scans whatever is held, since the old
		/// instances went with it. Something newly equipped scans only when the
		/// held set is empty or has lost one, so the instances the game grants
		/// then are found, and a held set that is still whole costs nothing.
		bool ShouldScan(bool wanted, const LiveScanEvents& now, int held, int valid)
		{
			if (!wanted)
			{
				Reset();
				return false;
			}

			const bool incomplete = held == 0 || valid < held;
			bool       scan       = false;
			if (!m_seen)
				scan = incomplete;
			else if (now.newCharacter || now.world != m_world)
				scan = true;
			else if ((now.grenadeSlot != m_grenadeSlot || now.weapon != m_weapon) && incomplete)
				scan = true;

			m_seen        = true;
			m_world       = now.world;
			m_grenadeSlot = now.grenadeSlot;
			m_weapon      = now.weapon;
			return scan;
		}

		/// The scan could not run (the object walker was not ready): ask again on
		/// the next tick. The ask is a readiness check, not a scan.
		void ScanFailed() { Reset(); }

		/// Forgets what was seen: the next wanted tick is a first sight.
		void Reset() { m_seen = false; }

	private:
		bool          m_seen        = false;
		std::uint32_t m_world       = 0;
		std::int32_t  m_grenadeSlot = -1;
		std::int32_t  m_weapon      = -1;
	};
}
