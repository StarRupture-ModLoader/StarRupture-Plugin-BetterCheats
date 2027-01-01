#pragma once

#include <chrono>
#include <cstdint>
#include <utility>
#include <vector>

// A walk over the object table split across frames, so no frame pays for the
// whole table. Each tick visits indices from where the last one stopped until
// its time budget is spent. What the walk finds is held back and handed over
// only when the last index has been visited, so the caller publishes exactly
// what one uninterrupted walk would have found. A new world (or a caller
// restart) throws the partial result away and starts again from index 0.
//
// The cursor is an object-table INDEX, never an object pointer: the caller
// re-reads the slot on every visit, so an object that died between two ticks
// is simply not there. What the walk stages must be an ObjectRef or plain data.
// No SDK includes: tests/sliced_scan_test.cpp builds this without the game.
namespace BetterCheats
{
	/// Milliseconds from a steady clock; the clock a game build passes to Run.
	inline double SteadyMs()
	{
		return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now().time_since_epoch()).count();
	}

	/// How many visits pass between two clock reads. The budget is overshot by at
	/// most this many visits.
	constexpr int kSliceCheckEvery = 128;

	/// What one Run call did.
	enum class SliceState
	{
		Idle,      // no walk is running
		More,      // budget spent; the walk continues on the next call
		Done,      // the last index was visited; the result is ready to take
		Restarted, // the world changed: the partial result was dropped, the walk starts over next call
	};

	/// Game thread only. `Found` is what a visit stages.
	template <typename Found>
	class SlicedScan
	{
	public:
		/// Starts a walk from index 0 in the given world, dropping any partial one.
		void Begin(std::uint32_t world)
		{
			m_active     = true;
			m_world      = world;
			m_cursor     = 0;
			m_sweepMs    = 0.0;
			m_sweepSlice = 0;
			m_sweepVisits = 0;
			m_found.clear();
		}

		/// Stops the walk and drops what it had staged.
		void Cancel()
		{
			m_active = false;
			m_cursor = 0;
			m_found.clear();
		}

		bool Active() const { return m_active; }

		/// One slice. `count` is the table size now; `visit(index, found)` looks at
		/// one slot and may append to `found`; `nowMs()` is the clock. At least one
		/// index is visited per call, so a walk always finishes.
		template <typename Visit, typename Clock>
		SliceState Run(int count, std::uint32_t world, double budgetMs, Visit&& visit, Clock&& nowMs, int checkEvery = kSliceCheckEvery)
		{
			if (!m_active) return SliceState::Idle;
			if (world != m_world)
			{
				Begin(world);
				return SliceState::Restarted;
			}

			const double start = nowMs();
			int          since = 0;
			while (m_cursor < count)
			{
				visit(m_cursor++, m_found);
				++m_sweepVisits;
				if (++since >= checkEvery)
				{
					since = 0;
					if (nowMs() - start >= budgetMs) break;
				}
			}

			m_sweepMs += nowMs() - start;
			++m_sweepSlice;
			if (m_cursor < count) return SliceState::More;

			m_active = false;
			return SliceState::Done;
		}

		/// After Done: what the walk found. Leaves the scan empty.
		std::vector<Found> Take() { return std::exchange(m_found, {}); }

		/// The slice clock time and slice count of the walk so far, for the dev log.
		double SweepMs() const { return m_sweepMs; }
		int    SweepSlices() const { return m_sweepSlice; }
		/// Indices visited so far; after Done, the table size the walk covered.
		int SweepVisits() const { return m_sweepVisits; }

	private:
		bool               m_active     = false;
		std::uint32_t      m_world      = 0;
		int                m_cursor     = 0;
		double             m_sweepMs    = 0.0;
		int                m_sweepSlice = 0;
		int                m_sweepVisits = 0;
		std::vector<Found> m_found;
	};
}
