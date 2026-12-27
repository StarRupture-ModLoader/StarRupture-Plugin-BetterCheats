#pragma once

#include <cmath>
#include <cstdint>

// The cost of a piece of work, summed up per one-second window: how many
// samples, their average and the single worst one. The average alone hides a
// frame that stalls once a second (220 ms in 60 frames averages about 4 ms), so
// the worst is what a check has to read.
// No SDK includes and no allocation: tests/worst_frame_test.cpp builds this
// without the game.
namespace BetterCheats
{
	/// One closed window.
	struct WorstFrameSummary
	{
		std::int64_t  window = 0; // whole seconds on the caller's clock
		std::uint32_t count  = 0;
		double        avg    = 0.0; // milliseconds
		double        worst  = 0.0; // milliseconds
	};

	/// Feeds on (time, cost) samples; hands back a window once a later one starts.
	class WorstFrame
	{
	public:
		/// Adds one sample. Returns true and fills `closed` when this sample belongs
		/// to a later window than the open one, which it closes first. A second with
		/// no samples has no window of its own.
		bool Add(double nowSeconds, double costMs, WorstFrameSummary& closed)
		{
			const std::int64_t window   = WindowOf(nowSeconds);
			const bool         didClose = m_count > 0 && window != m_window;
			if (didClose) Close(closed);
			if (m_count == 0) m_window = window;
			++m_count;
			m_total += costMs;
			if (costMs > m_worst) m_worst = costMs;
			return didClose;
		}

		/// Closes the open window when `nowSeconds` is already in a later one, so a
		/// piece of work that runs rarely reports without waiting for its next run.
		bool Flush(double nowSeconds, WorstFrameSummary& closed)
		{
			if (m_count == 0 || WindowOf(nowSeconds) == m_window) return false;
			Close(closed);
			return true;
		}

		/// Drops the open window.
		void Reset()
		{
			m_count  = 0;
			m_total  = 0.0;
			m_worst  = 0.0;
			m_window = 0;
		}

	private:
		static std::int64_t WindowOf(double seconds) { return static_cast<std::int64_t>(std::floor(seconds)); }

		void Close(WorstFrameSummary& out)
		{
			out.window = m_window;
			out.count  = m_count;
			out.avg    = m_total / static_cast<double>(m_count);
			out.worst  = m_worst;
			m_count    = 0;
			m_total    = 0.0;
			m_worst    = 0.0;
		}

		std::int64_t  m_window = 0;
		std::uint32_t m_count  = 0;
		double        m_total  = 0.0;
		double        m_worst  = 0.0;
	};
}
