#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

// The rules for handing a section (a module's values) between the built-in copy and a
// standalone copy of the same mod, and the undo list that puts stock values back.
// Pure: no game types, no Windows headers, no I/O, no globals, no clocks. Everything the
// rules need comes in as a parameter, so tests/handover_pure_test.cpp builds this without
// the game. Nothing in the plugin calls it yet.
namespace BetterCheats::Handover
{
	// The longest standalone version text the registry hands back (with the end).
	constexpr size_t kVersionCap = 32;

	// ---- The shared record --------------------------------------------------------------

	enum class Side : uint8_t
	{
		BuiltIn,
		Standalone
	};
	enum class Owner : uint8_t
	{
		None,
		BuiltIn,
		Standalone
	};
	enum class StandaloneState : uint8_t
	{
		Absent,
		Wants,
		DisabledInSettings,
		Unsupported,
		NotSinglePlayer
	};
	enum class NetMode : uint8_t
	{
		Unknown,
		Standalone,
		ListenServer,
		Client
	};

	constexpr Owner OwnerOf(Side side)
	{
		return side == Side::BuiltIn ? Owner::BuiltIn : Owner::Standalone;
	}
	constexpr Side OtherSide(Side side)
	{
		return side == Side::BuiltIn ? Side::Standalone : Side::BuiltIn;
	}

	// One per module. Fields are only ever appended; a block that is new reads as zeros,
	// which is Absent and None. The standalone's version text is not part of the rules.
	struct Record
	{
		uint32_t        format               = 0;
		Owner           owner                = Owner::None;
		StandaloneState standaloneState      = StandaloneState::Absent;
		bool            builtInKnowsHandover = false;
		bool            oldBuiltInSeen       = false;
		bool            ownerShutdownBegan   = false;
	};

	// ---- How the other mod reads the record --------------------------------------------

	enum class Reading : uint8_t
	{
		Normal,         // owner set, shutdown not begun, owner running
		OwnerCrashed,   // owner set, shutdown not begun, owner not running
		Free,           // no owner: released, or shut down and undone
		ShutdownFailed, // owner set and its shutdown began and never finished
	};

	enum class Reaction : uint8_t
	{
		StayOut,   // or ask for it
		ShowCrash, // do nothing, show the crash message
		MayTake,
		DoNothing, // until the game restarts
	};

	inline Reading ReadRecord(const Record& r, bool ownerRunning)
	{
		if (r.owner == Owner::None) return Reading::Free;
		if (r.ownerShutdownBegan) return Reading::ShutdownFailed;
		return ownerRunning ? Reading::Normal : Reading::OwnerCrashed;
	}

	inline Reaction ReactionTo(Reading reading)
	{
		switch (reading)
		{
			case Reading::Normal: return Reaction::StayOut;
			case Reading::OwnerCrashed: return Reaction::ShowCrash;
			case Reading::Free: return Reaction::MayTake;
			case Reading::ShutdownFailed: return Reaction::DoNothing;
		}
		return Reaction::DoNothing;
	}

	// ---- The decision for one section ---------------------------------------------------

	// What one copy knows when it decides, in its own tick.
	struct Facts
	{
		Side    self              = Side::BuiltIn;
		bool    otherRunning      = false; // the registry says the other mod is loaded and working
		bool    registryMissing   = false; // loader below interface 80: no answer, the standalone cannot run
		bool    oldBuiltInRunning = false; // registry: BetterCheats runs and record.builtInKnowsHandover is false
		bool    selfEnabled       = true;  // this copy's section is switched on in its own settings
		bool    selfSupported     = true;  // this copy's rows resolved on this game build
		NetMode netMode           = NetMode::Standalone;
		bool    characterInWorld  = false; // the player's character exists (decides Unknown net mode)
		bool    devSwitch         = false; // dev builds: the registry answer is the dev menu's pretend standalone
	};

	enum class Act : uint8_t
	{
		Stay, // not the owner, and does not take: do nothing
		Keep, // the owner, carries on
		Take,
		Release,
	};

	enum class Who : uint8_t
	{
		Nobody, // idle
		BuiltIn,
		Standalone,
	};

	// Stable ids for the texts. The display strings live with the UI, not here.
	enum class Msg : uint8_t
	{
		None,
		ShutdownFailed, // "<mod> could not undo its changes. Restart the game to use this section."
		Crashed,        // "<mod> crashed, and its changes are still active. ..."
		StandaloneRuns, // "Best Movement <version> is running this section. Change it there."
		SwitchedOff,    // "Best Movement is installed but switched off."
		Unsupported,    // "Best Movement doesn't support this game version yet."
		UpdateBuiltIn,  // "Update BetterCheats to use Best Movement next to it."
	};

	// Why BetterCheats gives a section back. The text is for the dev log; the plan does not depend on it.
	// Flag off, host rules and a game build the section cannot run on are all one SectionOff: the
	// section's Enabled() answer folds them together.
	enum class ReleaseReason : uint8_t
	{
		None,
		StandaloneWants, // the standalone runs and wants the section
		DevSwitch,       // the same, with the dev menu's pretend standalone
		SectionOff,      // this copy's section is switched off or unusable
		Shutdown,        // the plugin is shutting down
	};

	inline const char* ReleaseReasonKey(ReleaseReason reason)
	{
		switch (reason)
		{
			case ReleaseReason::None: return "none";
			case ReleaseReason::StandaloneWants: return "standalone-wants";
			case ReleaseReason::DevSwitch: return "dev-switch";
			case ReleaseReason::SectionOff: return "section-off";
			case ReleaseReason::Shutdown: return "shutdown";
		}
		return "none";
	}

	struct Decision
	{
		Act             act               = Act::Stay;
		ReleaseReason   release           = ReleaseReason::None; // set when act is Release
		Who             who               = Who::Nobody;
		Msg             msg               = Msg::None;
		Side            subject           = Side::BuiltIn; // the mod a message names
		Reading         reading           = Reading::Free;
		bool            setOldBuiltInSeen = false;
		StandaloneState publish           = StandaloneState::Absent; // the standalone's state to write
	};

	inline bool IsGreyed(Msg msg)
	{
		return msg == Msg::ShutdownFailed || msg == Msg::Crashed || msg == Msg::StandaloneRuns || msg == Msg::UpdateBuiltIn;
	}

	inline const char* MsgKey(Msg msg)
	{
		switch (msg)
		{
			case Msg::None: return "none";
			case Msg::ShutdownFailed: return "shutdown_failed";
			case Msg::Crashed: return "crashed";
			case Msg::StandaloneRuns: return "standalone_runs";
			case Msg::SwitchedOff: return "switched_off";
			case Msg::Unsupported: return "unsupported";
			case Msg::UpdateBuiltIn: return "update_builtin";
		}
		return "none";
	}

	// What the standalone writes into the record as its state (ownership rule 7).
	inline StandaloneState StandaloneStateFor(const Facts& f)
	{
		if (!f.selfEnabled) return StandaloneState::DisabledInSettings;
		if (!f.selfSupported) return StandaloneState::Unsupported;
		if (f.netMode == NetMode::Unknown) return f.characterInWorld ? StandaloneState::Unsupported : StandaloneState::Wants;
		if (f.netMode != NetMode::Standalone) return StandaloneState::NotSinglePlayer;
		return StandaloneState::Wants;
	}

	// BetterCheats's view of one section. The record is read as it stands in this tick.
	inline Decision DecideBuiltIn(const Record& r, const Facts& f)
	{
		Decision   d;
		const bool standaloneRunning = f.otherRunning && !f.registryMissing;
		const bool standaloneWants   = standaloneRunning && r.standaloneState == StandaloneState::Wants;
		const bool ownerRunning      = r.owner == Owner::BuiltIn ? true : standaloneRunning;
		d.reading                    = ReadRecord(r, ownerRunning);

		switch (d.reading)
		{
			case Reading::ShutdownFailed:
				d.msg     = Msg::ShutdownFailed;
				d.subject = r.owner == Owner::BuiltIn ? Side::BuiltIn : Side::Standalone;
				return d;
			case Reading::OwnerCrashed:
				d.msg     = Msg::Crashed;
				d.subject = Side::Standalone;
				return d;
			case Reading::Normal:
				if (r.owner == Owner::Standalone)
				{
					d.who     = Who::Standalone;
					d.msg     = Msg::StandaloneRuns;
					d.subject = Side::Standalone;
					return d;
				}
				// BetterCheats owns it. The standalone has priority; a switched-off section goes back.
				if (standaloneWants || !f.selfEnabled)
				{
					d.act     = Act::Release;
					d.release = !standaloneWants ? ReleaseReason::SectionOff
					            : f.devSwitch    ? ReleaseReason::DevSwitch
					                             : ReleaseReason::StandaloneWants;
					d.who     = standaloneWants ? Who::Standalone : Who::Nobody;
					if (standaloneWants) d.msg = Msg::StandaloneRuns;
					d.subject = Side::Standalone;
					return d;
				}
				d.act = Act::Keep;
				d.who = Who::BuiltIn;
				return d;
			case Reading::Free: break;
		}

		if (standaloneWants)
		{
			d.who     = Who::Standalone;
			d.msg     = Msg::StandaloneRuns;
			d.subject = Side::Standalone;
			return d;
		}
		if (!f.selfEnabled) return d; // no BetterCheats menu; nothing for it to take
		d.act = Act::Take;
		d.who = Who::BuiltIn;
		if (standaloneRunning)
		{
			d.subject = Side::Standalone;
			if (r.standaloneState == StandaloneState::DisabledInSettings)
				d.msg = Msg::SwitchedOff;
			else if (r.standaloneState == StandaloneState::Unsupported)
				d.msg = Msg::Unsupported;
		}
		return d;
	}

	// The standalone's view of one section.
	inline Decision DecideStandalone(const Record& r, const Facts& f)
	{
		Decision   d;
		const bool builtInRunning = f.otherRunning && !f.registryMissing;
		const bool ownerRunning   = r.owner == Owner::Standalone ? true : builtInRunning;
		d.reading                 = ReadRecord(r, ownerRunning);
		d.publish                 = StandaloneStateFor(f);
		const bool wants          = d.publish == StandaloneState::Wants;

		if (d.reading == Reading::ShutdownFailed)
		{
			d.msg     = Msg::ShutdownFailed;
			d.subject = r.owner == Owner::BuiltIn ? Side::BuiltIn : Side::Standalone;
			return d;
		}

		// Rule 8: an old BetterCheats can leave changed values with no list of them.
		if (f.oldBuiltInRunning || r.oldBuiltInSeen)
		{
			d.msg               = Msg::UpdateBuiltIn;
			d.subject           = Side::BuiltIn;
			d.setOldBuiltInSeen = true;
			d.act               = r.owner == Owner::Standalone ? Act::Release : Act::Stay;
			d.who               = f.oldBuiltInRunning ? Who::BuiltIn : Who::Nobody;
			return d;
		}

		if (d.reading == Reading::OwnerCrashed)
		{
			if (wants)
			{
				d.msg     = Msg::Crashed;
				d.subject = Side::BuiltIn;
			}
			return d;
		}
		if (d.reading == Reading::Normal)
		{
			if (r.owner == Owner::BuiltIn)
			{
				d.who = Who::BuiltIn; // it releases on its next tick if the standalone wants the section
				return d;
			}
			d.act = wants ? Act::Keep : Act::Release;
			d.who = wants ? Who::Standalone : Who::BuiltIn;
			return d;
		}

		// Free.
		if (wants)
		{
			d.who = Who::Standalone;
			if (f.netMode == NetMode::Standalone) d.act = Act::Take; // Unknown: Wants, takes nothing yet
			return d;
		}
		d.who = builtInRunning ? Who::BuiltIn : Who::Nobody;
		return d;
	}

	// ---- Record changes made outside a step list ---------------------------------------

	// PluginInit of BetterCheats, before its "disabled" early return.
	inline void InitBuiltIn(Record& r)
	{
		r.builtInKnowsHandover = true;
		r.oldBuiltInSeen       = false;
		if (r.owner == Owner::BuiltIn) r.ownerShutdownBegan = true; // the last copy's shutdown failed: rule 6
	}

	// PluginInit of the standalone. Its state is set last, by PublishStandalone.
	inline void InitStandalone(Record& r)
	{
		if (r.owner == Owner::Standalone) r.ownerShutdownBegan = true;
	}

	inline void PublishStandalone(Record& r, StandaloneState state)
	{
		r.standaloneState = state;
	}

	inline void NoteOldBuiltIn(Record& r)
	{
		r.oldBuiltInSeen = true;
	}

	// ---- Ownership steps ----------------------------------------------------------------

	enum class StepKind : uint8_t
	{
		// Record steps, applied by ApplyRecordStep.
		SetOwner,
		ClearOwner, // owner None and the flag cleared together
		SetFlag,
		ClearAdvert, // BetterCheats: builtInKnowsHandover; the standalone: standaloneState
		// Steps the game side runs.
		LoadSettings,
		ImportOldFiles, // the clean-up of files an earlier build wrote, once for each new character
		RecordStock,    // writes the undo entries (rule 1: before the game value)
		ApplyValues,
		UndoList,
		DropMemory,
		SaveSettings,
		Unmap,
	};

	struct Step
	{
		StepKind kind;
		int      section;
	};

	constexpr size_t kNoCrash = static_cast<size_t>(-1);

	inline bool ApplyRecordStep(Record& r, Side side, StepKind kind)
	{
		switch (kind)
		{
			case StepKind::SetOwner: r.owner = OwnerOf(side); return true;
			case StepKind::ClearOwner:
				r.owner              = Owner::None;
				r.ownerShutdownBegan = false;
				return true;
			case StepKind::SetFlag: r.ownerShutdownBegan = true; return true;
			case StepKind::ClearAdvert:
				if (side == Side::BuiltIn)
					r.builtInKnowsHandover = false;
				else
					r.standaloneState = StandaloneState::Absent;
				return true;
			default: return false;
		}
	}

	// Rule 3: the owner is set first, so a crash in a later step leaves a crashed owner and
	// not an unowned change.
	inline std::vector<Step> TakePlan(int section)
	{
		return { { StepKind::SetOwner, section },
		         { StepKind::LoadSettings, section },
		         { StepKind::ImportOldFiles, section },
		         { StepKind::RecordStock, section },
		         { StepKind::ApplyValues, section } };
	}

	// Rule 2.
	inline std::vector<Step> ReleasePlan(int section)
	{
		return { { StepKind::UndoList, section },
		         { StepKind::DropMemory, section },
		         { StepKind::ClearOwner, section },
		         { StepKind::SaveSettings, section } };
	}

	// A save was loaded: undo, then everything again from the loading on.
	inline std::vector<Step> NewSavePlan(int section)
	{
		return { { StepKind::UndoList, section },
		         { StepKind::LoadSettings, section },
		         { StepKind::ImportOldFiles, section },
		         { StepKind::RecordStock, section },
		         { StepKind::ApplyValues, section } };
	}

	// A respawn: undo, then from the old files on.
	inline std::vector<Step> NewCharacterPlan(int section)
	{
		return { { StepKind::UndoList, section },
		         { StepKind::ImportOldFiles, section },
		         { StepKind::RecordStock, section },
		         { StepKind::ApplyValues, section } };
	}

	// The handover step at the top of the tick (rule 9: before the world and cheats checks).
	inline std::vector<Step> PlanFor(const Decision& d, int section)
	{
		if (d.act == Act::Take) return TakePlan(section);
		if (d.act == Act::Release) return ReleasePlan(section);
		return {};
	}

	// PluginShutdown. `owned[i]` says this copy owns section i. Rule order: the record first
	// (advert cleared, flag on every owned section), then each release, last the unmap.
	// A closing game, or a call off the game thread, touches no object: it only saves.
	inline std::vector<Step> ShutdownPlan(const bool* owned, int sections, bool gameClosingOrOffThread)
	{
		std::vector<Step> plan;
		if (gameClosingOrOffThread)
		{
			// Only a section this copy owns: the file of another copy's section is not ours to write.
			for (int i = 0; i < sections; ++i)
				if (owned[i]) plan.push_back({ StepKind::SaveSettings, i });
			plan.push_back({ StepKind::Unmap, -1 });
			return plan;
		}
		for (int i = 0; i < sections; ++i)
			plan.push_back({ StepKind::ClearAdvert, i });
		for (int i = 0; i < sections; ++i)
			if (owned[i]) plan.push_back({ StepKind::SetFlag, i });
		for (int i = 0; i < sections; ++i)
		{
			if (!owned[i]) continue;
			for (const Step& s : ReleasePlan(i))
				plan.push_back(s);
		}
		plan.push_back({ StepKind::Unmap, -1 });
		return plan;
	}

	// Runs a plan against the records (one per section). `exec(Step)` does the game side.
	// With crashAfter == k, the call stops after k steps: the crash. Returns the steps run.
	template <class Exec>
	size_t RunPlan(const std::vector<Step>& plan, Record* records, Side side, Exec&& exec, size_t crashAfter = kNoCrash)
	{
		size_t ran = 0;
		for (const Step& s : plan)
		{
			if (ran == crashAfter) return ran;
			if (s.section >= 0) ApplyRecordStep(records[s.section], side, s.kind);
			exec(s);
			++ran;
		}
		return ran;
	}

	// ---- The undo list ------------------------------------------------------------------

	// How an object is identified (as ObjectRef does it): slot, address, class, plus its name.
	struct ObjectId
	{
		uint32_t    slot    = 0;
		uint64_t    address = 0;
		uint64_t    cls     = 0;
		std::string name;

		bool operator==(const ObjectId& o) const { return slot == o.slot && address == o.address && cls == o.cls && name == o.name; }
	};

	// One changed value: one row on one object. The last two values written are kept, so a
	// crash between the entry and the game write still finds the live value in the entry.
	struct UndoEntry
	{
		std::string row;
		ObjectId    object;
		float       stock        = 0.0f; // the value before
		float       written[2]   = { 0.0f, 0.0f };
		int         writtenCount = 0;

		bool IsWritten(float v) const
		{
			for (int i = 0; i < writtenCount; ++i)
				if (written[i] == v) return true;
			return false;
		}
		float LastWritten() const { return writtenCount > 0 ? written[writtenCount - 1] : stock; }
		void  Wrote(float v)
		{
			if (writtenCount > 0 && written[writtenCount - 1] == v) return;
			if (writtenCount == 2)
				written[0] = written[1];
			else
				++writtenCount;
			written[writtenCount - 1] = v;
		}
	};

	enum class Prepared : uint8_t
	{
		Gone,    // the object is gone or fails the identity check: no entry
		Created, // stock recorded
		Updated, // stock kept
		Rebased, // the game changed the value in between: its number is the new stock
	};

	// Rule 3: a mod records a stock value only when that value has no entry left, and only as
	// the owner. (The exception is Prepare's Rebased case.)
	constexpr bool MayRecordStock(bool isOwner, bool hasEntry)
	{
		return isOwner && !hasEntry;
	}

	struct UndoReport
	{
		int restored = 0; // live was one we wrote: stock put back
		int left     = 0; // the game changed it since: left alone
		int gone     = 0; // the object is gone
	};

	// `Store` is a plain value store, nothing else:
	//   bool Read(const ObjectId&, const std::string& row, float& out); // false: gone or failed identity
	//   void Write(const ObjectId&, const std::string& row, float value);
	// The undo functions take no lock and no file on purpose (rule 5).
	class UndoList
	{
	public:
		const UndoEntry* Find(const ObjectId& object, const std::string& row) const
		{
			for (const UndoEntry& e : m_entries)
				if (e.row == row && e.object == object) return &e;
			return nullptr;
		}
		bool                          Has(const ObjectId& object, const std::string& row) const { return Find(object, row) != nullptr; }
		bool                          Empty() const { return m_entries.empty(); }
		size_t                        Size() const { return m_entries.size(); }
		const std::vector<UndoEntry>& Entries() const { return m_entries; }

		// Rule 1: the entry is written or updated before the game value is. Call this, then
		// write the game value.
		template <class Store>
		Prepared Prepare(Store& store, const ObjectId& object, const std::string& row, float value)
		{
			float live = 0.0f;
			if (!store.Read(object, row, live)) return Prepared::Gone;
			UndoEntry* e = FindMutable(object, row);
			if (!e)
			{
				UndoEntry n;
				n.row    = row;
				n.object = object;
				n.stock  = live;
				n.Wrote(value);
				m_entries.push_back(n);
				return Prepared::Created;
			}
			if (e->IsWritten(live) || live == e->stock)
			{
				e->Wrote(value);
				return Prepared::Updated;
			}
			e->stock        = live;
			e->writtenCount = 0;
			e->Wrote(value);
			return Prepared::Rebased;
		}

		// Prepare, then write the game value.
		template <class Store>
		Prepared Write(Store& store, const ObjectId& object, const std::string& row, float value)
		{
			const Prepared p = Prepare(store, object, row, value);
			if (p != Prepared::Gone) store.Write(object, row, value);
			return p;
		}

		// Rule 2. Each entry is found by itself, not through "the local player". Afterwards
		// the list is empty.
		template <class Store>
		UndoReport UndoAll(Store& store)
		{
			UndoReport report;
			for (const UndoEntry& e : m_entries)
			{
				float live = 0.0f;
				if (!store.Read(e.object, e.row, live))
					++report.gone;
				else if (e.IsWritten(live))
				{
					store.Write(e.object, e.row, e.stock);
					++report.restored;
				}
				else
					++report.left;
			}
			m_entries.clear();
			return report;
		}

		// Rule 2 for one entry (a row reset or switched off): same compare-and-restore, then the
		// entry is gone. Returns what happened; nothing if the row has no entry.
		enum class RowUndo : uint8_t
		{
			NoEntry,
			Restored,
			Left,
			Gone,
		};
		template <class Store>
		RowUndo UndoRow(Store& store, const ObjectId& object, const std::string& row)
		{
			for (size_t i = 0; i < m_entries.size(); ++i)
			{
				const UndoEntry& e = m_entries[i];
				if (e.row != row || !(e.object == object)) continue;
				RowUndo result = RowUndo::Gone;
				float   live   = 0.0f;
				if (store.Read(e.object, e.row, live))
				{
					if (e.IsWritten(live))
					{
						store.Write(e.object, e.row, e.stock);
						result = RowUndo::Restored;
					}
					else
						result = RowUndo::Left;
				}
				m_entries.erase(m_entries.begin() + static_cast<std::ptrdiff_t>(i));
				return result;
			}
			return RowUndo::NoEntry;
		}

		// The mod's own memory of the values is dropped (rule 2) without touching the game.
		void Drop() { m_entries.clear(); }

	private:
		UndoEntry* FindMutable(const ObjectId& object, const std::string& row)
		{
			for (UndoEntry& e : m_entries)
				if (e.row == row && e.object == object) return &e;
			return nullptr;
		}

		std::vector<UndoEntry> m_entries;
	};

	// ---- Scaling a curve and undoing it by its ratio ------------------------------------

	// Every point times k, in float as the game holds them.
	inline void ScalePoints(const float* original, float* out, size_t n, float k)
	{
		for (size_t i = 0; i < n; ++i)
			out[i] = original[i] * k;
	}

	// Undo a scale by its ratio, in place: every point times (1 / applied).
	inline void UndoScaleByRatio(float* points, size_t n, float applied)
	{
		const float ratio = 1.0f / applied;
		for (size_t i = 0; i < n; ++i)
			points[i] *= ratio;
	}
}
