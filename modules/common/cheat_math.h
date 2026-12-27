#pragma once

#include <algorithm>
#include <cmath>
#include <optional>
#include <string>

// Small numeric helpers shared by every feature module that checks whether a
// slider/attribute has been touched, or clamps a value pulled out of an
// atomic (stale config, a bad edit, a torn read) before it reaches the game.
namespace BetterCheats
{
	// A value counts as "active" (touched, non-default) once it differs from
	// its resting value by more than this. One definition shared by every
	// "differs from default" check, so a row can't drift active/inactive
	// depending on which file's own copy of the epsilon it used.
	constexpr float kActiveEpsilon = 0.0001f;

	inline bool DiffersFromDefault(float value, float baseline)
	{
		return std::fabs(value - baseline) > kActiveEpsilon;
	}

	// An Absolute row shows "off" at 1.00, a format with no '%', so ImGui does not
	// round its slider value. Snapping a user edit to 0.01 keeps an untouched row
	// at exactly 1.0 and makes any other value read as the number it is.
	inline float SnapToHundredth(float value)
	{
		return std::round(value * 100.0f) / 100.0f;
	}

	// A row that writes straight into a game field stops writing once its
	// multiplier is back at 1.0, which would leave the last written value in
	// the field. True when the multiplier is at 1.0, i.e. the row owes the game
	// its stock value back. Every path that stores such a multiplier asks this.
	inline bool OwesStockRestore(float multiplier)
	{
		return !DiffersFromDefault(multiplier, 1.0f);
	}

	// Older builds copied Move Speed into the Walk row as well, and the game
	// already applies Move Speed to walking. A Walk value saved without a schema
	// marker that equals the saved Move Speed is that copy; one that differs is the
	// player's own setting. An absent row, or a value that is not a number, is
	// never a copy.
	inline bool IsCascadedCopy(std::optional<float> raw, float attr)
	{
		if (!raw || !std::isfinite(*raw) || !std::isfinite(attr)) return false;
		return !DiffersFromDefault(*raw, attr);
	}

	/// Whether a saved gait row is a copy of Move Speed an older build wrote and
	/// must be dropped. Only values saved under a schema before the one that stopped
	/// the copy qualify; a newer file's row is the player's own.
	inline bool OwesCascadedCopyDrop(std::optional<float> raw, float attr, float savedSchema, float fixedIn)
	{
		return savedSchema < fixedIn && IsCascadedCopy(raw, attr);
	}

	// Seconds a held value must stay unchanged by the game before the repair
	// counter starts again from zero.
	constexpr float kHoldCalmSeconds    = 30.0f;
	constexpr float kHoldBaseGapSeconds = 0.5f;
	constexpr int   kHoldMaxFastRepairs = 6; // the gap tops out at 0.5 * 2^5 = 16 s

	// True when a value we pinned should be written again: the game's value
	// differs from what we last wrote, and enough time has passed since our last
	// write. The first repair after a calm spell is immediate; each repair that
	// follows closely doubles the wait, so a game that recomputes every frame can
	// make us write at most once per gap.
	inline bool ShouldReapplyHeld(float seen, float lastWritten, float secondsSinceWrite, int fastRepairs)
	{
		if (!DiffersFromDefault(seen, lastWritten)) return false;
		if (fastRepairs <= 0) return true;
		const int shift = (std::min)(fastRepairs, kHoldMaxFastRepairs) - 1;
		return secondsSinceWrite >= kHoldBaseGapSeconds * static_cast<float>(1 << shift);
	}

	// The repair counter after a repair: back to 1 when the value held for at
	// least kHoldCalmSeconds since our last write (a fresh divergence), else one more.
	inline int NextFastRepairs(int fastRepairs, float secondsSinceWrite)
	{
		if (secondsSinceWrite >= kHoldCalmSeconds) return 1;
		return (std::min)(fastRepairs + 1, kHoldMaxFastRepairs);
	}

	// NaN-guards `raw` back to `fallback`, then clamps to [minValue, maxValue].
	inline float SafeValue(float raw, float fallback, float minValue, float maxValue)
	{
		float v = raw;
		if (!(v == v)) v = fallback; // NaN
		if (v < minValue) v = minValue;
		if (v > maxValue) v = maxValue;
		return v;
	}

	// Keep ammo stocked seeds the reserve once, then only follows what you use.
	// It seeds again when what the seed was built from changed: the ammo item
	// or the clips to keep. `lastClips` is negative before
	// the first seed.
	inline bool NeedsReseed(float lastClips, const void* lastAmmoItem, float clips, const void* ammoItem)
	{
		return ammoItem != lastAmmoItem || DiffersFromDefault(clips, lastClips);
	}

	// How long the "[restocking]" tag stays up after rounds were added.
	constexpr unsigned long long kRestockTagMs = 1000;

	// True while the last restock add is under kRestockTagMs old. `lastAddMs` is 0
	// when nothing was added; a clock that reads earlier than the add never counts.
	inline bool IsRestockingNow(unsigned long long lastAddMs, unsigned long long nowMs)
	{
		return lastAddMs != 0 && nowMs >= lastAddMs && nowMs - lastAddMs < kRestockTagMs;
	}

	// Why a session's saved config is not applied, or None when it is.
	enum class SessionSkip
	{
		None,
		MainMenu,  // not the gameplay world: the menu world has no session of its own
		EmptyName, // the gameplay world has no save name yet, so there is no file to read
	};

	/// Why a session's saved config is not applied now. The main menu world
	/// fires the same load-complete event as a save, but the name the game
	/// instance holds there is still the previous world's, so it is never read.
	/// `name` is the session name resolved in a gameplay world (empty at the menu).
	inline SessionSkip SessionApplySkipReason(bool isMainWorld, const std::string& name)
	{
		if (!isMainWorld) return SessionSkip::MainMenu;
		if (name.empty()) return SessionSkip::EmptyName;
		return SessionSkip::None;
	}

	/// Whether a session's saved config may be loaded and applied now.
	inline bool ShouldApplySessionConfig(bool isMainWorld, const std::string& name)
	{
		return SessionApplySkipReason(isMainWorld, name) == SessionSkip::None;
	}

	// Peak horizontal speed over the second after a gait change (dev speed log).
	// Observe() opens a window when the gait differs from the last one seen, which
	// drops any window still running; Due() is true once, kSpeedSettleMs after the
	// window opened; Close() ends it so one change logs once.
	constexpr unsigned long long kSpeedSettleMs = 1000;

	class SpeedSettleWindow
	{
	public:
		/// Opens a window when `gait` differs from the last one seen; any window still running is dropped.
		void Observe(int gait, unsigned long long nowMs)
		{
			if (gait == m_gait) return;
			m_gait    = gait;
			m_startMs = nowMs;
			m_peak    = 0.0f;
			m_open    = true;
		}

		/// Folds one velocity sample into the peak while a window is open.
		void AddSample(float vx, float vy)
		{
			if (!m_open) return;
			const float speed = std::sqrt(vx * vx + vy * vy);
			if (speed > m_peak) m_peak = speed;
		}

		/// True once the window has run kSpeedSettleMs.
		bool Due(unsigned long long nowMs) const { return m_open && nowMs >= m_startMs && nowMs - m_startMs >= kSpeedSettleMs; }

		/// Ends the window, so one gait change logs once.
		void Close() { m_open = false; }

		/// The peak horizontal speed seen in the window.
		float Peak() const { return m_peak; }

	private:
		int                m_gait    = -1;
		unsigned long long m_startMs = 0;
		float              m_peak    = 0.0f;
		bool               m_open    = false;
	};

	/// Whether a live object's value has to be written to reach the wanted one.
	/// Writes only when the two differ by more than rounding, so a value that is
	/// already right is never touched.
	inline bool LiveValueNeedsWrite(double current, double wanted)
	{
		return std::fabs(current - wanted) > 1e-6 * (std::max)(1.0, std::fabs(wanted));
	}

	/// Paces a scan of the object table for live objects. Due at once the first
	/// time and whenever the world token changes, then at most every
	/// intervalSeconds. Reset() makes the next call due at once, for a scan that
	/// was switched off for a while.
	class LiveScanTimer
	{
	public:
		/// Whether a scan is due now. Advances the timer by deltaSeconds.
		bool Due(float deltaSeconds, unsigned int world, float intervalSeconds)
		{
			if (!m_started || world != m_world)
			{
				m_started   = true;
				m_world     = world;
				m_remaining = intervalSeconds;
				return true;
			}
			m_remaining -= deltaSeconds;
			if (m_remaining > 0.0f) return false;
			m_remaining = intervalSeconds;
			return true;
		}

		/// Makes the next Due call return true.
		void Reset() { m_started = false; }

	private:
		bool         m_started   = false;
		unsigned int m_world     = 0;
		float        m_remaining = 0.0f;
	};

	/// Whether two lists of values are the same, for a log line that is printed
	/// only when something in it changed.
	inline bool SameValues(const double* a, int countA, const double* b, int countB)
	{
		if (countA != countB) return false;
		for (int i = 0; i < countA; ++i)
			if (a[i] != b[i]) return false;
		return true;
	}
}
