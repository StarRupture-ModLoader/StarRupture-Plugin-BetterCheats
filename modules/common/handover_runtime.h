#pragma once

#include "handover_log.h"
#include "handover_pure.h"
#ifdef BETTERCHEATS_DEV_LOGS
#include "plugin_log.h"
#endif

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <memory>
#include <type_traits>
#include <vector>

// Runs the handover rules of handover_pure.h for one section of a module, on the game thread.
// It holds no game types and touches no object: every game-side step goes through SectionOps,
// which the module implements. The registry, the net mode and the character come in through
// small interfaces so the rules can be run without the game.
//
// Game thread: Init, Tick, OnNewSave, OnNewCharacter, ShutdownAll, SetRecord and Failed.
// Any thread: Snapshot (the panel reads the section's state from the render thread).
namespace BetterCheats::Handover
{
	// ---- What the module supplies -------------------------------------------------------

	// The game-side steps of one section. Each returns true when it did its work or had
	// nothing to do, and false when it failed; an exception counts as a failure too. All of
	// them run on the game thread. Which step does what is in handover_pure.h (StepKind).
	class SectionOps
	{
	public:
		virtual ~SectionOps() = default;

		// This copy's section is switched on in its own settings.
		virtual bool Enabled() = 0;
		// This copy's rows resolved on this game build.
		virtual bool Supported() = 0;

		virtual bool LoadSettings()   = 0;
		virtual bool ImportOldFiles() = 0;
		virtual bool RecordStock()    = 0;
		virtual bool ApplyValues()    = 0;
		virtual bool UndoList()       = 0;
		virtual bool DropMemory()     = 0;
		virtual bool SaveSettings()   = 0;
		// Unmaps this section's shared record; the record is not used again afterwards.
		virtual bool Unmap() = 0;
	};

	// What the loader's plugin registry (interface 80, IPluginRegistry::GetPluginVersion)
	// says. Game thread (the loader's call is not for render callbacks).
	class IModRegistry
	{
	public:
		virtual ~IModRegistry() = default;

		// The loader has no registry (below interface 80): there is no answer, and the
		// standalone cannot run.
		virtual bool Missing() = 0;
		// The standalone copy of this section's mod is loaded and working. `version` (may be
		// null) gets its version as text, or an empty string when it is not running.
		virtual bool OtherRunning(int section, char* version, size_t cap) = 0;
		// A BetterCheats that does not know the handover is running (builtInKnowsHandover is false).
		virtual bool OldBuiltInRunning(int section) = 0;
		// Dev builds: the answer comes from the dev menu's pretend standalone, not from the loader.
		virtual bool DevSwitch() { return false; }
	};

	// What the module knows about the world. Game thread.
	class IWorldFacts
	{
	public:
		virtual ~IWorldFacts() = default;

		virtual NetMode Mode()             = 0;
		virtual bool    CharacterInWorld() = 0;
	};

	struct SectionConfig
	{
		int         index;          // the section's number: the registry question, and its place in ShutdownAll
		const char* standaloneName; // "Best Movement": the standalone's display name in the texts
	};

	// ---- The texts ----------------------------------------------------------------------

	constexpr const char* kBuiltInName = "BetterCheats";

	// Tokens: {subject} the mod the message names, {builtin}, {standalone}, {version}.
	inline const char* MsgTemplate(Msg msg)
	{
		switch (msg)
		{
			case Msg::None: return "";
			case Msg::ShutdownFailed: return "{subject} could not undo its changes. Restart the game to use this section.";
			case Msg::Crashed:
				return "{subject} crashed, and its changes are still active. It normally restarts by itself in a few seconds. If it doesn't, unload it "
					   "on the Plugins tab or restart the game.";
			case Msg::StandaloneRuns: return "{subject} {version} is running this section. Change it there.";
			case Msg::SwitchedOff: return "{subject} is installed but switched off.";
			case Msg::Unsupported: return "{subject} doesn't support this game version yet.";
			case Msg::UpdateBuiltIn: return "Update {builtin} to use {standalone} next to it.";
		}
		return "";
	}

	struct MsgNames
	{
		const char* builtIn;
		const char* standalone;
		const char* version; // null or empty: the text has no version and no gap in its place
	};

	// The text of `msg` into `out` (cut to `cap`, always terminated); returns its length.
	inline size_t FormatMsg(Msg msg, Side subject, const MsgNames& names, char* out, size_t cap)
	{
		if (cap == 0) return 0;
		struct Token
		{
			const char* name;
			const char* value;
			bool        isVersion;
		};
		const Token tokens[] = {
			{ "{subject}", subject == Side::BuiltIn ? names.builtIn : names.standalone, false },
			{ "{builtin}", names.builtIn, false },
			{ "{standalone}", names.standalone, false },
			{ "{version}", names.version, true },
		};

		size_t len = 0;
		auto   put = [&](char c)
		{
			if (len + 1 < cap) out[len++] = c;
		};
		for (const char* p = MsgTemplate(msg); *p;)
		{
			bool matched = false;
			if (*p == '{')
			{
				for (const Token& t : tokens)
				{
					const size_t n = std::strlen(t.name);
					if (std::strncmp(p, t.name, n) != 0) continue;
					const char* v = t.value ? t.value : "";
					if (t.isVersion && *v == '\0' && len > 0 && out[len - 1] == ' ') --len; // no version: no double gap
					for (; *v; ++v)
						put(*v);
					p += n;
					matched = true;
					break;
				}
			}
			if (!matched) put(*p++);
		}
		out[len] = '\0';
		return len;
	}

	// ---- What the panel reads -----------------------------------------------------------

	constexpr size_t kTextCap = 256;

	// One section's state for the panel. All zeros is a valid, idle state.
	struct UiState
	{
		Who      owner                = Who::Nobody; // who acts on the section (Standalone: its controls are theirs)
		Msg      msg                  = Msg::None;
		Side     subject              = Side::BuiltIn;
		bool     greyed               = false; // IsGreyed(msg)
		bool     failed               = false; // a step of this copy failed: it runs nothing more
		StepKind failedStep           = StepKind::SetOwner;
		char     version[kVersionCap] = {}; // the standalone's version, filled for StandaloneRuns only
		char     text[kTextCap]       = {}; // the message, empty for none
	};
	static_assert(std::is_trivially_copyable_v<UiState>);

	inline bool SameUiState(const UiState& a, const UiState& b)
	{
		return a.owner == b.owner && a.msg == b.msg && a.subject == b.subject && a.greyed == b.greyed && a.failed == b.failed &&
		       a.failedStep == b.failedStep && std::strcmp(a.version, b.version) == 0;
	}

	// Whether the page may show this section's numbers: only the module's own tick fills them, and it
	// runs only while BetterCheats owns the section and no step of it failed.
	inline bool ShowsOwnValues(const UiState& state)
	{
		return state.owner == Who::BuiltIn && !state.failed;
	}

	// One writer (the game thread), any number of readers. A sequence counter around words
	// held as atomics: a reader that overlaps a write sees the odd or changed counter and
	// tries again. No lock and no allocation on either side.
	class UiSnapshot
	{
	public:
		void Store(const UiState& state)
		{
			uint32_t words[kWords] = {};
			std::memcpy(words, &state, sizeof(UiState));
			const uint32_t seq = m_seq.load(std::memory_order_relaxed);
			m_seq.store(seq + 1, std::memory_order_relaxed);
			std::atomic_thread_fence(std::memory_order_release);
			for (size_t i = 0; i < kWords; ++i)
				m_words[i].store(words[i], std::memory_order_relaxed);
			m_seq.store(seq + 2, std::memory_order_release);
		}

		// False only when every try overlapped a write; `out` is then unchanged.
		bool Load(UiState& out) const
		{
			for (int attempt = 0; attempt < kTries; ++attempt)
			{
				const uint32_t before = m_seq.load(std::memory_order_acquire);
				if (before & 1u) continue;
				uint32_t words[kWords];
				for (size_t i = 0; i < kWords; ++i)
					words[i] = m_words[i].load(std::memory_order_relaxed);
				std::atomic_thread_fence(std::memory_order_acquire);
				if (m_seq.load(std::memory_order_relaxed) != before) continue;
				std::memcpy(&out, words, sizeof(UiState));
				return true;
			}
			return false;
		}

	private:
		static constexpr size_t kWords = (sizeof(UiState) + 3) / 4;
		static constexpr int    kTries = 64;

		std::atomic<uint32_t> m_seq{ 0 };
		std::atomic<uint32_t> m_words[kWords] = {};
	};

	// ---- One section --------------------------------------------------------------------

	// BetterCheats's side of one section. Rules: handover_pure.h. A step that fails ends its
	// plan where it stands, as a crash after that step would (the record keeps what the
	// earlier steps set), and the copy runs no further plan for the section until Init.
	// ShutdownAll is the exception: a shutdown runs once.
	class SectionHandover
	{
	public:
		SectionHandover(const SectionConfig& config, SectionOps& ops, IModRegistry& registry, IWorldFacts& world)
			: m_config(config), m_ops(ops), m_registry(registry), m_world(world)
		{
		}
		SectionHandover(const SectionHandover&)            = delete;
		SectionHandover& operator=(const SectionHandover&) = delete;

		// The shared record of this section's module; null (the block cannot be mapped) acts
		// as if no other copy existed. Set it before Init, and again when the block is reopened.
		void SetRecord(Record* record) { m_record = record; }

		// PluginInit, before any tick.
		void Init()
		{
			InitBuiltIn(Rec());
			m_down     = false;
			m_failed   = false;
			m_decision = Decision{};
			m_ui       = UiState{};
			m_snapshot.Store(m_ui);
		}

		// The handover step at the top of the tick (rule 9).
		void Tick()
		{
			if (m_down) return;
			Record& rec = Rec();

			char  version[kVersionCap] = {};
			Facts f;
			f.self            = Side::BuiltIn;
			f.registryMissing = m_registry.Missing();
			if (!f.registryMissing)
			{
				f.otherRunning      = m_registry.OtherRunning(m_config.index, version, sizeof(version));
				f.oldBuiltInRunning = m_registry.OldBuiltInRunning(m_config.index);
			}
			f.devSwitch        = m_registry.DevSwitch();
			f.selfEnabled      = m_ops.Enabled();
			f.selfSupported    = m_ops.Supported();
			f.netMode          = m_world.Mode();
			f.characterInWorld = m_world.CharacterInWorld();

			m_decision = DecideBuiltIn(rec, f);
			if (m_decision.setOldBuiltInSeen) NoteOldBuiltIn(rec);
#ifdef BETTERCHEATS_DEV_LOGS
			DevLogTick(f, version);
#endif
			if (!m_failed) Run(PlanFor(m_decision, m_config.index));
			Publish(version);
		}

		// A save was loaded. Only the owner acts (rule 1).
		void OnNewSave()
		{
			if (m_down || m_failed || Rec().owner != Owner::BuiltIn) return;
			Run(NewSavePlan(m_config.index));
			Publish(m_ui.version);
		}

		// A respawn.
		void OnNewCharacter()
		{
			if (m_down || m_failed || Rec().owner != Owner::BuiltIn) return;
			Run(NewCharacterPlan(m_config.index));
			Publish(m_ui.version);
		}

		// PluginShutdown of the whole module: one call for all of its sections, `sections[i]`
		// being section i, because the plan sets the record of every section before it undoes
		// any. Returns false when a step failed; the plan stops there (a crash at that step) and
		// the failing section keeps its record as the pure rules leave it. No section ticks after.
		static bool ShutdownAll(SectionHandover* const* sections, int count, bool gameClosingOrOffThread)
		{
			auto owned = std::make_unique<bool[]>(static_cast<size_t>(count));
			for (int i = 0; i < count; ++i)
				owned[static_cast<size_t>(i)] = sections[i]->Rec().owner == Owner::BuiltIn;

#ifdef BETTERCHEATS_DEV_LOGS
			for (int i = 0; i < count; ++i)
				if (owned[static_cast<size_t>(i)])
					LOG_INFO(
						"%s",
						ReleaseLine(sections[i]->m_config.standaloneName, ReleaseReason::Shutdown, sections[i]->m_devRegistry).c_str());
#endif

			bool ok = true;
			for (const Step& step : ShutdownPlan(owned.get(), count, gameClosingOrOffThread))
			{
				// The unmap (section -1) is for every section; the others name theirs.
				const int first = step.section >= 0 ? step.section : 0;
				const int last  = step.section >= 0 ? step.section : count - 1;
				for (int i = first; i <= last && ok; ++i)
				{
					ok = sections[i]->RunStep(step);
					if (!ok) sections[i]->Fail(step.kind);
				}
				if (!ok) break;
			}
			for (int i = 0; i < count; ++i)
				sections[i]->PublishDown();
			return ok;
		}

		// Any thread. False only while a write overlaps every try; `out` is then unchanged.
		bool Snapshot(UiState& out) const { return m_snapshot.Load(out); }

		// Whether BetterCheats owns the section now: the module acts on the game only then. Game thread.
		bool Owns() const { return (m_record ? m_record : &m_local)->owner == Owner::BuiltIn; }

		// Why the last tick released the section; None when it did not. Game thread.
		ReleaseReason LastRelease() const { return m_decision.release; }

		bool     Failed() const { return m_failed; }
		StepKind FailedStep() const { return m_failedStep; }

	private:
		Record& Rec() { return m_record ? *m_record : m_local; }

#ifdef BETTERCHEATS_DEV_LOGS
		// Dev builds only. Prints when the registry's answer changes, and when this tick takes or
		// releases the section; nothing on the ticks in between.
		void DevLogTick(const Facts& f, const char* version)
		{
			if (RegistryNews(m_devAnswer, m_devAnswerSeen, f.registryMissing, f.otherRunning, version))
			{
				m_devRegistry = RegistryText(f.registryMissing, f.otherRunning, version);
				LOG_INFO("%s", RegistryLine(m_config.standaloneName, m_devRegistry).c_str());
			}
			const std::string& registry = m_devRegistry;
			if (m_failed) return;
			if (m_decision.act == Act::Take) LOG_INFO("%s", TakeLine(m_config.standaloneName, registry).c_str());
			if (m_decision.act == Act::Release) LOG_INFO("%s", ReleaseLine(m_config.standaloneName, m_decision.release, registry).c_str());
		}
#endif

		bool RunStep(const Step& step)
		{
			if (ApplyRecordStep(Rec(), Side::BuiltIn, step.kind)) return true;
			try
			{
				switch (step.kind)
				{
					case StepKind::LoadSettings: return m_ops.LoadSettings();
					case StepKind::ImportOldFiles: return m_ops.ImportOldFiles();
					case StepKind::RecordStock: return m_ops.RecordStock();
					case StepKind::ApplyValues: return m_ops.ApplyValues();
					case StepKind::UndoList: return m_ops.UndoList();
					case StepKind::DropMemory: return m_ops.DropMemory();
					case StepKind::SaveSettings: return m_ops.SaveSettings();
					case StepKind::Unmap:
						if (!m_ops.Unmap()) return false;
						m_record = nullptr;
						return true;
					default: return false;
				}
			}
			catch (...)
			{
				return false;
			}
		}

		void Run(const std::vector<Step>& plan)
		{
			for (const Step& step : plan)
			{
				if (RunStep(step)) continue;
				Fail(step.kind);
				return;
			}
		}

		void Fail(StepKind kind)
		{
			m_failed     = true;
			m_failedStep = kind;
		}

		void Publish(const char* version)
		{
			UiState next;
			next.owner      = m_decision.who;
			next.msg        = m_decision.msg;
			next.subject    = m_decision.subject;
			next.greyed     = IsGreyed(m_decision.msg);
			next.failed     = m_failed;
			next.failedStep = m_failedStep;
			if (m_decision.msg == Msg::StandaloneRuns && version)
			{
				for (size_t i = 0; i + 1 < kVersionCap && version[i]; ++i)
					next.version[i] = version[i];
			}
			if (SameUiState(next, m_ui)) return;
			const MsgNames names{ kBuiltInName, m_config.standaloneName, next.version };
			FormatMsg(next.msg, next.subject, names, next.text, kTextCap);
			m_ui = next;
			m_snapshot.Store(m_ui);
		}

		void PublishDown()
		{
			m_down = true;
			UiState next;
			next.failed     = m_failed;
			next.failedStep = m_failedStep;
			m_ui            = next;
			m_snapshot.Store(m_ui);
		}

		SectionConfig m_config;
		SectionOps&   m_ops;
		IModRegistry& m_registry;
		IWorldFacts&  m_world;

		Record*    m_record = nullptr;
		Record     m_local; // stands in when the shared block is missing or unmapped
		Decision   m_decision;
		UiState    m_ui;
		UiSnapshot m_snapshot;
		bool       m_down       = false;
		bool       m_failed     = false;
		StepKind   m_failedStep = StepKind::SetOwner;
#ifdef BETTERCHEATS_DEV_LOGS
		RegistryAnswer m_devAnswer; // the last registry answer seen
		bool           m_devAnswerSeen = false;
		std::string    m_devRegistry; // its text, built when it changed (empty before the first tick)
#endif
	};
}
