#pragma once

#include "worst_frame.h"

// Dev builds only (BETTERCHEATS_DEV_LOGS): times the whole engine tick, each
// feature's tick and each timer-gated or event-driven object scan, and logs the
// worst single run per second. The loader's frame cost is an average and hides a
// scan that stalls one frame a second.
//   BC_DEV_TICK(label)           the whole tick; also writes the 10 s summary.
//   BC_DEV_TIMED(label, call...) one call, as a statement.
//   BC_DEV_PROBE(label)          the rest of the enclosing block.
//   BC_DEV_RECORD(label, value)  one value (a total or a count) as one run of a probe.
// A release build expands all three to the bare call or to nothing.
#ifdef BETTERCHEATS_DEV_LOGS

#include "plugin_log.h"

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdio>

namespace BetterCheats::DevProbe
{
	/// A closed window whose worst run is at least this long is logged.
	constexpr double kSlowMs = 8.0;
	/// At most one slow-frame line per label in this many seconds.
	constexpr double kLineGapSeconds = 10.0;
	constexpr double kSummarySeconds = 10.0;

	inline double NowSeconds()
	{
		return std::chrono::duration<double>(std::chrono::steady_clock::now().time_since_epoch()).count();
	}

	/// One timed place. Game thread only; the first use links it into a list that
	/// FlushAll walks, so nothing allocates.
	struct Probe
	{
		explicit Probe(const char* name) : label(name)
		{
			next   = Head();
			Head() = this;
		}
		Probe(const Probe&)            = delete;
		Probe& operator=(const Probe&) = delete;

		static Probe*& Head()
		{
			static Probe* s_head = nullptr;
			return s_head;
		}

		void Record(double now, double ms)
		{
			WorstFrameSummary closed;
			if (frame.Add(now, ms, closed)) OnClosed(now, closed);
		}

		void Flush(double now)
		{
			WorstFrameSummary closed;
			if (frame.Flush(now, closed)) OnClosed(now, closed);
		}

		void OnClosed(double now, const WorstFrameSummary& win)
		{
			periodCount += win.count;
			periodTotal += win.avg * static_cast<double>(win.count);
			if (win.worst > periodWorst) periodWorst = win.worst;
			if (win.worst >= kSlowMs && now - lastLine >= kLineGapSeconds)
			{
				lastLine = now;
				LOG_INFO("[dev] slow frame: %s worst=%.2f avg=%.2f runs=%u", label, win.worst, win.avg, win.count);
			}
		}

		const char*   label;
		Probe*        next = nullptr;
		WorstFrame    frame;
		double        lastLine    = -1.0e9;
		std::uint64_t periodCount = 0;
		double        periodTotal = 0.0;
		double        periodWorst = 0.0;
	};

	/// Closes windows that no later run came to close, then, once per summary
	/// period, writes one line with every probe that ran in it.
	inline void FlushAll(double now)
	{
		for (Probe* p = Probe::Head(); p; p = p->next)
			p->Flush(now);

		static double s_lastSummary = now;
		if (now - s_lastSummary < kSummarySeconds) return;
		s_lastSummary = now;

		char line[768];
		int  len = std::snprintf(line, sizeof(line), "[dev] cost %.0f s:", kSummarySeconds);
		bool any = false;
		for (Probe* p = Probe::Head(); p; p = p->next)
		{
			if (p->periodCount == 0 || len < 0 || static_cast<std::size_t>(len) >= sizeof(line)) continue;
			const double avg = p->periodTotal / static_cast<double>(p->periodCount);
			const int    n   = std::snprintf(line + len, sizeof(line) - static_cast<std::size_t>(len), " %s avg=%.2f worst=%.2f n=%llu |",
			                                 p->label, avg, p->periodWorst, static_cast<unsigned long long>(p->periodCount));
			if (n < 0) break;
			len += n;
			any = true;
		}
		for (Probe* p = Probe::Head(); p; p = p->next)
		{
			p->periodCount = 0;
			p->periodTotal = 0.0;
			p->periodWorst = 0.0;
		}
		if (any) LOG_INFO("%s", line);
	}

	/// Times its own lifetime into a probe.
	class Scope
	{
	public:
		explicit Scope(Probe& probe, bool flushAll = false) : m_probe(probe), m_flushAll(flushAll), m_start(NowSeconds()) {}
		~Scope()
		{
			const double now = NowSeconds();
			m_probe.Record(now, (now - m_start) * 1000.0);
			if (m_flushAll) FlushAll(now);
		}
		Scope(const Scope&)            = delete;
		Scope& operator=(const Scope&) = delete;

	private:
		Probe& m_probe;
		bool   m_flushAll;
		double m_start;
	};
}

#define BC_DEV_PROBE_JOIN2(a, b) a##b
#define BC_DEV_PROBE_JOIN(a, b) BC_DEV_PROBE_JOIN2(a, b)
#define BC_DEV_PROBE(label)                                                                                                                \
	static ::BetterCheats::DevProbe::Probe BC_DEV_PROBE_JOIN(s_devProbe, __LINE__){ label };                                               \
	::BetterCheats::DevProbe::Scope        BC_DEV_PROBE_JOIN(devProbeScope, __LINE__)                                                      \
	{                                                                                                                                      \
		BC_DEV_PROBE_JOIN(s_devProbe, __LINE__)                                                                                            \
	}
#define BC_DEV_TICK(label)                                                                                                                 \
	static ::BetterCheats::DevProbe::Probe BC_DEV_PROBE_JOIN(s_devProbe, __LINE__){ label };                                               \
	::BetterCheats::DevProbe::Scope        BC_DEV_PROBE_JOIN(devProbeScope, __LINE__)                                                      \
	{                                                                                                                                      \
		BC_DEV_PROBE_JOIN(s_devProbe, __LINE__), true                                                                                      \
	}
#define BC_DEV_RECORD(label, value)                                                                                                    \
	do                                                                                                                                    \
	{                                                                                                                                     \
		static ::BetterCheats::DevProbe::Probe s_recordProbe{ label };                                                                       \
		s_recordProbe.Record(::BetterCheats::DevProbe::NowSeconds(), (value));                                                               \
	} while (0)
#define BC_DEV_TIMED(label, ...)                                                                                                           \
	do                                                                                                                                     \
	{                                                                                                                                      \
		BC_DEV_PROBE(label);                                                                                                               \
		__VA_ARGS__;                                                                                                                       \
	} while (0)

#else

#define BC_DEV_PROBE(label) ((void)0)
#define BC_DEV_TICK(label) ((void)0)
#define BC_DEV_RECORD(label, value) ((void)0)
#define BC_DEV_TIMED(label, ...) __VA_ARGS__

#endif
