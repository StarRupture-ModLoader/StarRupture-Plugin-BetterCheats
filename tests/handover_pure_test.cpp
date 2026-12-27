// Checks modules/common/handover_pure.h without the game: the handover decisions, the ownership
// steps, the undo list and the saved pairs (stock_pair.h).
//   Built and run by tools\Build.ps1 as part of BetterCheatsTests.vcxproj.

#include "../modules/common/handover_pure.h"
#include "../modules/common/stock_pair.h"

#include <cmath>
#include <cstdio>
#include <algorithm>
#include <cstring>
#include <memory>
#include <type_traits>

using namespace BetterCheats::Handover;

static int g_failed = 0;
#define CHECK(x) ((x) ? void() : (++g_failed, void(std::printf("FAIL line %d: %s\n", __LINE__, #x))))

namespace
{
	Record MakeRecord(Owner owner, StandaloneState state, bool began = false, bool old = false, bool known = true)
	{
		Record r;
		r.owner                = owner;
		r.standaloneState      = state;
		r.ownerShutdownBegan   = began;
		r.oldBuiltInSeen       = old;
		r.builtInKnowsHandover = known;
		return r;
	}

	Facts BuiltInFacts(bool standaloneRunning)
	{
		Facts f;
		f.self         = Side::BuiltIn;
		f.otherRunning = standaloneRunning;
		return f;
	}

	Facts StandaloneFacts(bool builtInRunning)
	{
		Facts f;
		f.self         = Side::Standalone;
		f.otherRunning = builtInRunning;
		return f;
	}

	void ReadingRows()
	{
		CHECK(ReadRecord(MakeRecord(Owner::BuiltIn, StandaloneState::Absent), true) == Reading::Normal);
		CHECK(ReadRecord(MakeRecord(Owner::Standalone, StandaloneState::Wants), true) == Reading::Normal);
		CHECK(ReadRecord(MakeRecord(Owner::Standalone, StandaloneState::Wants), false) == Reading::OwnerCrashed);
		CHECK(ReadRecord(MakeRecord(Owner::None, StandaloneState::Wants), false) == Reading::Free);
		CHECK(ReadRecord(MakeRecord(Owner::None, StandaloneState::Wants), true) == Reading::Free);
		CHECK(ReadRecord(MakeRecord(Owner::BuiltIn, StandaloneState::Absent, true), true) == Reading::ShutdownFailed);
		CHECK(ReadRecord(MakeRecord(Owner::BuiltIn, StandaloneState::Absent, true), false) == Reading::ShutdownFailed);

		CHECK(ReactionTo(Reading::Normal) == Reaction::StayOut);
		CHECK(ReactionTo(Reading::OwnerCrashed) == Reaction::ShowCrash);
		CHECK(ReactionTo(Reading::Free) == Reaction::MayTake);
		CHECK(ReactionTo(Reading::ShutdownFailed) == Reaction::DoNothing);
	}

	void RecordZero()
	{
		static_assert(std::is_trivially_copyable_v<Record>);
		Record zero;
		std::memset(&zero, 0, sizeof(zero));
		CHECK(zero.owner == Owner::None);
		CHECK(zero.standaloneState == StandaloneState::Absent);
		CHECK(!zero.builtInKnowsHandover && !zero.oldBuiltInSeen && !zero.ownerShutdownBegan);
		CHECK(ReadRecord(zero, false) == Reading::Free);
		const Decision d = DecideBuiltIn(zero, BuiltInFacts(false));
		CHECK(d.act == Act::Take && d.who == Who::BuiltIn && d.msg == Msg::None);
	}

	// The state table, BetterCheats side.
	void BuiltInRows()
	{
		// Free section.
		Decision d = DecideBuiltIn(MakeRecord(Owner::None, StandaloneState::Wants), BuiltInFacts(true));
		CHECK(d.act == Act::Stay && d.who == Who::Standalone && d.msg == Msg::StandaloneRuns && d.subject == Side::Standalone);

		d = DecideBuiltIn(MakeRecord(Owner::None, StandaloneState::Absent), BuiltInFacts(false));
		CHECK(d.act == Act::Take && d.who == Who::BuiltIn && d.msg == Msg::None);

		d = DecideBuiltIn(MakeRecord(Owner::None, StandaloneState::DisabledInSettings), BuiltInFacts(true));
		CHECK(d.act == Act::Take && d.who == Who::BuiltIn && d.msg == Msg::SwitchedOff);

		d = DecideBuiltIn(MakeRecord(Owner::None, StandaloneState::Unsupported), BuiltInFacts(true));
		CHECK(d.act == Act::Take && d.who == Who::BuiltIn && d.msg == Msg::Unsupported);

		d = DecideBuiltIn(MakeRecord(Owner::None, StandaloneState::NotSinglePlayer), BuiltInFacts(true));
		CHECK(d.act == Act::Take && d.who == Who::BuiltIn && d.msg == Msg::None);

		// A standalone that is not loaded left its last state behind: it counts for nothing.
		d = DecideBuiltIn(MakeRecord(Owner::None, StandaloneState::Wants), BuiltInFacts(false));
		CHECK(d.act == Act::Take && d.who == Who::BuiltIn && d.msg == Msg::None);

		// BetterCheats switched off for this section and nothing wants it: idle, takes nothing.
		Facts off       = BuiltInFacts(false);
		off.selfEnabled = false;
		d               = DecideBuiltIn(MakeRecord(Owner::None, StandaloneState::Absent), off);
		CHECK(d.act == Act::Stay && d.who == Who::Nobody && d.msg == Msg::None);

		// BetterCheats owns it.
		d = DecideBuiltIn(MakeRecord(Owner::BuiltIn, StandaloneState::Absent), BuiltInFacts(false));
		CHECK(d.act == Act::Keep && d.who == Who::BuiltIn);
		d = DecideBuiltIn(MakeRecord(Owner::BuiltIn, StandaloneState::Wants), BuiltInFacts(true));
		CHECK(d.act == Act::Release && d.who == Who::Standalone && d.msg == Msg::StandaloneRuns);
		d = DecideBuiltIn(MakeRecord(Owner::BuiltIn, StandaloneState::DisabledInSettings), BuiltInFacts(true));
		CHECK(d.act == Act::Keep && d.who == Who::BuiltIn);
		d = DecideBuiltIn(MakeRecord(Owner::BuiltIn, StandaloneState::Absent), off);
		CHECK(d.act == Act::Release && d.who == Who::Nobody);

		// The standalone owns it.
		d = DecideBuiltIn(MakeRecord(Owner::Standalone, StandaloneState::Wants), BuiltInFacts(true));
		CHECK(d.act == Act::Stay && d.who == Who::Standalone && d.msg == Msg::StandaloneRuns && d.reading == Reading::Normal);

		// The standalone owns it and is gone: a crash.
		d = DecideBuiltIn(MakeRecord(Owner::Standalone, StandaloneState::Wants), BuiltInFacts(false));
		CHECK(d.act == Act::Stay && d.who == Who::Nobody && d.msg == Msg::Crashed && d.subject == Side::Standalone);

		// A failed shutdown, either owner.
		d = DecideBuiltIn(MakeRecord(Owner::Standalone, StandaloneState::Absent, true), BuiltInFacts(false));
		CHECK(d.act == Act::Stay && d.who == Who::Nobody && d.msg == Msg::ShutdownFailed && d.subject == Side::Standalone);
		d = DecideBuiltIn(MakeRecord(Owner::BuiltIn, StandaloneState::Wants, true), BuiltInFacts(true));
		CHECK(d.act == Act::Stay && d.msg == Msg::ShutdownFailed && d.subject == Side::BuiltIn);

		// Loader below interface 80: the standalone cannot run, whatever the registry says.
		Facts missing           = BuiltInFacts(true);
		missing.registryMissing = true;
		d                       = DecideBuiltIn(MakeRecord(Owner::None, StandaloneState::Wants), missing);
		CHECK(d.act == Act::Take && d.who == Who::BuiltIn && d.msg == Msg::None);
		d = DecideBuiltIn(MakeRecord(Owner::BuiltIn, StandaloneState::Wants), missing);
		CHECK(d.act == Act::Keep);
	}

	// The state table, standalone side.
	void StandaloneRows()
	{
		Decision d = DecideStandalone(MakeRecord(Owner::None, StandaloneState::Absent), StandaloneFacts(true));
		CHECK(d.act == Act::Take && d.who == Who::Standalone && d.publish == StandaloneState::Wants);

		d = DecideStandalone(MakeRecord(Owner::BuiltIn, StandaloneState::Absent), StandaloneFacts(true));
		CHECK(d.act == Act::Stay && d.who == Who::BuiltIn && d.reading == Reading::Normal && d.msg == Msg::None);

		d = DecideStandalone(MakeRecord(Owner::BuiltIn, StandaloneState::Wants), StandaloneFacts(false));
		CHECK(d.act == Act::Stay && d.who == Who::Nobody && d.msg == Msg::Crashed && d.subject == Side::BuiltIn);

		Facts off       = StandaloneFacts(false);
		off.selfEnabled = false;
		d               = DecideStandalone(MakeRecord(Owner::BuiltIn, StandaloneState::Wants), off);
		CHECK(d.msg == Msg::None && d.publish == StandaloneState::DisabledInSettings && d.act == Act::Stay);

		d = DecideStandalone(MakeRecord(Owner::Standalone, StandaloneState::Wants), StandaloneFacts(false));
		CHECK(d.act == Act::Keep && d.who == Who::Standalone);
		d = DecideStandalone(MakeRecord(Owner::Standalone, StandaloneState::Wants), off);
		CHECK(d.act == Act::Release && d.who == Who::BuiltIn && d.publish == StandaloneState::DisabledInSettings);

		Facts unsupported         = StandaloneFacts(true);
		unsupported.selfSupported = false;
		d                         = DecideStandalone(MakeRecord(Owner::None, StandaloneState::Absent), unsupported);
		CHECK(d.act == Act::Stay && d.who == Who::BuiltIn && d.publish == StandaloneState::Unsupported);
		d = DecideStandalone(MakeRecord(Owner::None, StandaloneState::Absent), off);
		CHECK(d.act == Act::Stay && d.who == Who::Nobody && d.publish == StandaloneState::DisabledInSettings);

		d = DecideStandalone(MakeRecord(Owner::Standalone, StandaloneState::Absent, true), StandaloneFacts(true));
		CHECK(d.act == Act::Stay && d.msg == Msg::ShutdownFailed && d.subject == Side::Standalone);
		d = DecideStandalone(MakeRecord(Owner::BuiltIn, StandaloneState::Absent, true), StandaloneFacts(true));
		CHECK(d.act == Act::Stay && d.msg == Msg::ShutdownFailed && d.subject == Side::BuiltIn);

		// Registry missing: the standalone sees no BetterCheats, so it takes a free section.
		Facts missing           = StandaloneFacts(true);
		missing.registryMissing = true;
		d                       = DecideStandalone(MakeRecord(Owner::None, StandaloneState::Absent), missing);
		CHECK(d.act == Act::Take);
	}

	// Rule 8: an old BetterCheats leaves changed values with no list of them.
	void OldBuiltIn()
	{
		Facts f             = StandaloneFacts(true);
		f.oldBuiltInRunning = true;
		Decision d          = DecideStandalone(MakeRecord(Owner::None, StandaloneState::Absent, false, false, false), f);
		CHECK(d.act == Act::Stay && d.who == Who::BuiltIn && d.msg == Msg::UpdateBuiltIn && d.setOldBuiltInSeen);
		CHECK(d.subject == Side::BuiltIn);

		d = DecideStandalone(MakeRecord(Owner::Standalone, StandaloneState::Wants), f);
		CHECK(d.act == Act::Release && d.msg == Msg::UpdateBuiltIn);

		// The old copy crashed or was unloaded: the flag stays until a new BetterCheats starts.
		Record seen = MakeRecord(Owner::None, StandaloneState::Absent, false, true, false);
		d           = DecideStandalone(seen, StandaloneFacts(false));
		CHECK(d.act == Act::Stay && d.who == Who::Nobody && d.msg == Msg::UpdateBuiltIn);
		InitBuiltIn(seen);
		CHECK(!seen.oldBuiltInSeen && seen.builtInKnowsHandover);
		d = DecideStandalone(seen, StandaloneFacts(true));
		CHECK(d.act == Act::Take);

		Record r;
		NoteOldBuiltIn(r);
		CHECK(r.oldBuiltInSeen);
	}

	// Net modes in every order: the standalone never takes while Unknown; BetterCheats takes in any mode.
	void NetModes()
	{
		const NetMode modes[] = { NetMode::Unknown, NetMode::Standalone, NetMode::ListenServer, NetMode::Client };
		for (const NetMode m : modes)
		{
			Facts f                  = StandaloneFacts(true);
			f.netMode                = m;
			const StandaloneState st = StandaloneStateFor(f);
			CHECK(st == (m == NetMode::Standalone || m == NetMode::Unknown ? StandaloneState::Wants : StandaloneState::NotSinglePlayer));
			const Decision d = DecideStandalone(MakeRecord(Owner::None, StandaloneState::Absent), f);
			CHECK((d.act == Act::Take) == (m == NetMode::Standalone));

			f.characterInWorld = true;
			CHECK(StandaloneStateFor(f) == (m == NetMode::Unknown ? StandaloneState::Unsupported : st));

			Facts b           = BuiltInFacts(true);
			b.netMode         = m;
			const Decision db = DecideBuiltIn(MakeRecord(Owner::None, StandaloneState::NotSinglePlayer), b);
			CHECK(db.act == Act::Take);
		}

		// All 24 orders of the four modes: the standalone state follows the current mode only.
		int order[4] = { 0, 1, 2, 3 };
		int count    = 0;
		do
		{
			++count;
			Record r = MakeRecord(Owner::None, StandaloneState::Absent);
			for (const int i : order)
			{
				Facts f          = StandaloneFacts(true);
				f.netMode        = modes[i];
				const Decision d = DecideStandalone(r, f);
				PublishStandalone(r, d.publish);
				CHECK((d.act == Act::Take) == (modes[i] == NetMode::Standalone));
				CHECK(r.standaloneState == StandaloneStateFor(f));
			}
		} while (std::next_permutation(order, order + 4));
		CHECK(count == 24);
	}

	// Properties that hold for every record and every facts.
	void DecisionSweep()
	{
		const Owner           owners[] = { Owner::None, Owner::BuiltIn, Owner::Standalone };
		const StandaloneState states[] = { StandaloneState::Absent, StandaloneState::Wants, StandaloneState::DisabledInSettings,
		                                   StandaloneState::Unsupported, StandaloneState::NotSinglePlayer };
		const NetMode         modes[]  = { NetMode::Unknown, NetMode::Standalone, NetMode::ListenServer, NetMode::Client };
		for (const Owner owner : owners)
			for (const StandaloneState state : states)
				for (int bits = 0; bits < 8; ++bits)
					for (int fb = 0; fb < 64; ++fb)
						for (const NetMode mode : modes)
						{
							const Record r = MakeRecord(owner, state, (bits & 1) != 0, (bits & 2) != 0, (bits & 4) != 0);
							Facts        f;
							f.otherRunning      = (fb & 1) != 0;
							f.registryMissing   = (fb & 2) != 0;
							f.oldBuiltInRunning = (fb & 4) != 0;
							f.selfEnabled       = (fb & 8) != 0;
							f.selfSupported     = (fb & 16) != 0;
							f.characterInWorld  = (fb & 32) != 0;
							f.netMode           = mode;
							for (const Side side : { Side::BuiltIn, Side::Standalone })
							{
								f.self           = side;
								const Decision d = side == Side::BuiltIn ? DecideBuiltIn(r, f) : DecideStandalone(r, f);
								CHECK((d.msg == Msg::ShutdownFailed) == (d.reading == Reading::ShutdownFailed));
								if (d.act == Act::Take) CHECK(owner == Owner::None && d.reading == Reading::Free);
								if (d.act == Act::Keep || d.act == Act::Release) CHECK(owner == OwnerOf(side));
								if (d.reading == Reading::ShutdownFailed) CHECK(d.act == Act::Stay && d.who == Who::Nobody);
								if (d.act == Act::Take && side == Side::Standalone)
								{
									CHECK(mode == NetMode::Standalone && d.publish == StandaloneState::Wants);
									CHECK(!f.oldBuiltInRunning && !r.oldBuiltInSeen);
								}
								if (d.act == Act::Take && side == Side::BuiltIn)
								{
									const bool standaloneWants = f.otherRunning && !f.registryMissing && state == StandaloneState::Wants;
									CHECK(!standaloneWants && f.selfEnabled);
								}
							}
						}
	}
}

// ---- The model: two copies of one mod, the shared records and a value store ----------------
//
// Section 0 is a value the game also saves ("speed", with a saved pair); section 1 is not
// ("damage"). Stock is 1.0 for both; the settings file holds 2.0 and 3.0.

namespace
{
	constexpr int     kSections = 2;
	constexpr float   kStock    = 1.0f;
	const char* const kRows[2]  = { "speed", "damage" };

	struct Rig;

	// The game's object: one character with one value per section.
	struct Store
	{
		ObjectId id;
		float    v[2]       = { kStock, kStock };
		Rig*     rig        = nullptr;
		bool     lockHeld   = false; // the undo must not look at these two
		bool     playerDead = false;

		bool Read(const ObjectId& o, const std::string& row, float& out) const
		{
			if (!(o == id)) return false;
			out = v[Index(row)];
			return true;
		}
		void       Write(const ObjectId& o, const std::string& row, float value);
		static int Index(const std::string& row) { return row == kRows[0] ? 0 : 1; }
	};

	struct Mod
	{
		Rig&     rig;
		Side     side;
		bool     running       = true;
		bool     shutdownDone  = false;
		bool     enabled       = true;
		bool     supported     = true;
		NetMode  net           = NetMode::Standalone;
		bool     character     = false;
		bool     restoringPair = false;
		size_t   crashAt       = kNoCrash;
		float    target[2]     = { 0.0f, 0.0f };
		UndoList lists[2];

		Mod(Rig& r, Side s) : rig(r), side(s) {}

		void   Tick();
		void   OnNewCharacter(bool saveLoaded);
		size_t Run(const std::vector<Step>& plan, size_t crashAfter);
		void   Exec(const Step& s);
		size_t Shutdown(size_t crashAfter, bool closing);
		size_t Reapply(int sec, float value, size_t crashAfter);
		bool   Owns(int sec) const;
	};

	struct Rig
	{
		Record               rec[kSections];
		Store                store;
		float                file[2] = { 2.0f, 3.0f };
		StockPair            pair; // the file's saved pair for section 0
		float                trueStock[2] = { kStock, kStock };
		int                  violations   = 0;
		Mod*                 writer       = nullptr;
		std::unique_ptr<Mod> bc;
		std::unique_ptr<Mod> sa;
		uint64_t             nextAddress = 0x1000;

		Rig()
		{
			store.rig        = this;
			store.id.slot    = 1;
			store.id.address = nextAddress++;
			store.id.cls     = 7;
			store.id.name    = "Player";
		}

		Mod* Get(Side s) { return s == Side::BuiltIn ? bc.get() : sa.get(); }
		Mod* Start(Side s)
		{
			std::unique_ptr<Mod>& slot = s == Side::BuiltIn ? bc : sa;
			slot                       = std::make_unique<Mod>(*this, s);
			for (Record& r : rec)
			{
				if (s == Side::BuiltIn)
					InitBuiltIn(r);
				else
					InitStandalone(r);
			}
			return slot.get();
		}
		void Unload(Side s) { (s == Side::BuiltIn ? bc : sa).reset(); }

		bool   Running(Side s) { return Get(s) && Get(s)->running; }
		size_t Shutdown(Side s, size_t crashAfter = kNoCrash, bool closing = false) { return Get(s)->Shutdown(crashAfter, closing); }

		void Ticks(int n, bool saFirst = false)
		{
			for (int i = 0; i < n; ++i)
			{
				Mod* first  = saFirst ? sa.get() : bc.get();
				Mod* second = saFirst ? bc.get() : sa.get();
				if (first) first->Tick();
				if (second) second->Tick();
				Check();
			}
		}

		void NewCharacter(float speedInSave)
		{
			store.id.address = nextAddress++;
			store.v[0]       = speedInSave;
			store.v[1]       = kStock;
		}

		bool OwnerDown(int sec)
		{
			const Record& r = rec[sec];
			if (r.owner == Owner::None) return false;
			if (r.ownerShutdownBegan) return true;
			Mod* m = Get(r.owner == Owner::BuiltIn ? Side::BuiltIn : Side::Standalone);
			return !m || !m->running;
		}

		// The invariant, run after every step.
		void Check()
		{
			CHECK(violations == 0);
			for (int sec = 0; sec < kSections; ++sec)
			{
				int entries = 0;
				for (Mod* m : { bc.get(), sa.get() })
				{
					if (!m) continue;
					entries += static_cast<int>(m->lists[sec].Size());
					for (const UndoEntry& e : m->lists[sec].Entries())
						CHECK(e.stock == trueStock[sec]);
				}
				CHECK(entries <= 1);

				const float v = store.v[sec];
				if (v != trueStock[sec])
				{
					bool covered = (sec == 0 && pair.valid && pair.Has(v)) || OwnerDown(sec);
					for (Mod* m : { bc.get(), sa.get() })
						for (const UndoEntry& e : m ? m->lists[sec].Entries() : std::vector<UndoEntry>())
							covered = covered || e.IsWritten(v);
					CHECK(covered);
				}
			}
		}

		bool StoreIs(float a, float b) const { return store.v[0] == a && store.v[1] == b; }
		bool Idle(int sec) { return rec[sec].owner == Owner::None; }
		bool OwnedBy(Side s) { return rec[0].owner == OwnerOf(s) && rec[1].owner == OwnerOf(s); }
		bool NoEntries()
		{
			for (Mod* m : { bc.get(), sa.get() })
				if (m && (!m->lists[0].Empty() || !m->lists[1].Empty())) return false;
			return true;
		}
	};

	void Store::Write(const ObjectId& o, const std::string& row, float value)
	{
		if (!(o == id)) return;
		const int sec = Index(row);
		v[sec]        = value;
		Mod* w        = rig->writer;
		if (!w || !(w->restoringPair || w->lists[sec].Has(o, row))) ++rig->violations;
	}

	bool Mod::Owns(int sec) const
	{
		return rig.rec[sec].owner == OwnerOf(side);
	}

	void Mod::Exec(const Step& s)
	{
		rig.writer      = this;
		const int  sec  = s.section;
		const bool done = [&]
		{
			switch (s.kind)
			{
				case StepKind::LoadSettings: target[sec] = rig.file[sec]; return true;
				case StepKind::RestoreFromPairs:
					if (sec == 0)
					{
						float live = 0.0f;
						rig.store.Read(rig.store.id, kRows[0], live);
						const PairResult r = CheckPair(lists[0].Has(rig.store.id, kRows[0]), rig.pair, live);
						if (r.outcome == PairOutcome::Restored)
						{
							restoringPair = true;
							rig.store.Write(rig.store.id, kRows[0], r.restoreTo);
							restoringPair = false;
							if (r.clear) ClearPair(rig.pair);
						}
					}
					return true;
				case StepKind::RecordStock: lists[sec].Prepare(rig.store, rig.store.id, kRows[sec], target[sec]); return true;
				case StepKind::SavePairs:
				{
					const UndoEntry* e = lists[sec].Find(rig.store.id, kRows[sec]);
					if (sec == 0 && e) NoteWrite(rig.pair, e->stock, target[sec]);
					return true;
				}
				case StepKind::ApplyValues:
					if (lists[sec].Has(rig.store.id, kRows[sec])) rig.store.Write(rig.store.id, kRows[sec], target[sec]);
					return true;
				case StepKind::UndoList: lists[sec].UndoAll(rig.store); return true;
				case StepKind::DropMemory: lists[sec].Drop(); return true;
				default: return false;
			}
		}();
		(void)done;
		rig.writer = nullptr;
		rig.Check();
	}

	size_t Mod::Run(const std::vector<Step>& plan, size_t crashAfter)
	{
		const size_t ran = RunPlan(plan, rig.rec, side, [this](const Step& s) { Exec(s); }, crashAfter);
		if (ran < plan.size()) running = false;
		rig.Check();
		return ran;
	}

	void Mod::Tick()
	{
		if (!running) return;
		Facts f;
		f.self             = side;
		f.otherRunning     = rig.Running(OtherSide(side));
		f.selfEnabled      = enabled;
		f.selfSupported    = supported;
		f.netMode          = net;
		f.characterInWorld = character;
		std::vector<Step> plan;
		for (int sec = 0; sec < kSections; ++sec)
		{
			const Decision d = side == Side::BuiltIn ? DecideBuiltIn(rig.rec[sec], f) : DecideStandalone(rig.rec[sec], f);
			if (side == Side::Standalone) PublishStandalone(rig.rec[sec], d.publish);
			if (d.setOldBuiltInSeen) NoteOldBuiltIn(rig.rec[sec]);
			for (const Step& s : PlanFor(d, sec))
				plan.push_back(s);
		}
		if (plan.empty()) return;
		const size_t k = crashAt;
		crashAt        = kNoCrash;
		Run(plan, k);
	}

	void Mod::OnNewCharacter(bool saveLoaded)
	{
		if (!running) return;
		std::vector<Step> plan;
		for (int sec = 0; sec < kSections; ++sec)
			if (Owns(sec))
				for (const Step& s : saveLoaded ? NewSavePlan(sec) : NewCharacterPlan(sec))
					plan.push_back(s);
		Run(plan, kNoCrash);
	}

	// The owner changes a value it has already written: entry, pair, game write.
	size_t Mod::Reapply(int sec, float value, size_t crashAfter)
	{
		target[sec]                  = value;
		const std::vector<Step> plan = { { StepKind::RecordStock, sec }, { StepKind::SavePairs, sec }, { StepKind::ApplyValues, sec } };
		const size_t            ran  = RunPlan(plan, rig.rec, side, [this](const Step& step) { Exec(step); }, crashAfter);
		if (ran < plan.size()) running = false;
		rig.Check();
		return ran;
	}

	size_t Mod::Shutdown(size_t crashAfter, bool closing)
	{
		bool owned[kSections];
		for (int sec = 0; sec < kSections; ++sec)
			owned[sec] = Owns(sec);
		const std::vector<Step> plan = ShutdownPlan(owned, kSections, closing);
		const size_t            ran  = RunPlan(plan, rig.rec, side, [this](const Step& s) { Exec(s); }, crashAfter);
		running                      = false;
		shutdownDone                 = ran == plan.size();
		rig.Check();
		return ran;
	}
}

// ---- Ownership and crash scenarios ----------------------------------------------------------

namespace
{
	void LoadOrders()
	{
		// BetterCheats first, the standalone joins during play.
		Rig rig;
		rig.Start(Side::BuiltIn);
		rig.Ticks(3);
		CHECK(rig.OwnedBy(Side::BuiltIn) && rig.StoreIs(2.0f, 3.0f));
		rig.Start(Side::Standalone);
		rig.Ticks(6);
		CHECK(rig.OwnedBy(Side::Standalone) && rig.StoreIs(2.0f, 3.0f));
		CHECK(rig.bc->lists[0].Empty() && rig.bc->lists[1].Empty());
		CHECK(rig.sa->lists[0].Size() == 1 && rig.sa->lists[1].Size() == 1);

		// The standalone first, then BetterCheats.
		Rig second;
		second.Start(Side::Standalone);
		second.Ticks(3);
		second.Start(Side::BuiltIn);
		second.Ticks(6);
		CHECK(second.OwnedBy(Side::Standalone) && second.StoreIs(2.0f, 3.0f));
		CHECK(second.bc->lists[0].Empty() && second.bc->lists[1].Empty());

		// Both in the same tick, either order: the same end state.
		for (const bool saFirst : { false, true })
		{
			Rig both;
			both.Start(Side::BuiltIn);
			both.Start(Side::Standalone);
			both.Ticks(8, saFirst);
			CHECK(both.OwnedBy(Side::Standalone) && both.StoreIs(2.0f, 3.0f) && both.bc->lists[0].Empty());
		}

		// The standalone is unloaded by a normal shutdown: BetterCheats takes the sections back.
		rig.Shutdown(Side::Standalone);
		CHECK(rig.StoreIs(kStock, kStock) && rig.Idle(0) && rig.Idle(1) && rig.NoEntries());
		rig.Unload(Side::Standalone);
		rig.Ticks(3);
		CHECK(rig.OwnedBy(Side::BuiltIn) && rig.StoreIs(2.0f, 3.0f));
	}

	void StandaloneCrashRestart()
	{
		Rig rig;
		rig.Start(Side::BuiltIn);
		rig.Start(Side::Standalone);
		rig.Ticks(8);
		CHECK(rig.OwnedBy(Side::Standalone));

		rig.sa->running      = false; // the crash
		const Record before0 = rig.rec[0];
		rig.Ticks(4);
		const Facts f = [&]
		{
			Facts x;
			x.self         = Side::BuiltIn;
			x.otherRunning = false;
			return x;
		}();
		CHECK(DecideBuiltIn(rig.rec[0], f).msg == Msg::Crashed);
		CHECK(rig.OwnedBy(Side::Standalone) && rig.StoreIs(2.0f, 3.0f)); // BetterCheats stays idle
		CHECK(rig.bc->lists[0].Empty() && rig.bc->lists[1].Empty());
		CHECK(std::memcmp(&before0, &rig.rec[0], sizeof(Record)) == 0);

		// The loader unloads the crashed copy: its shutdown undoes.
		rig.Shutdown(Side::Standalone);
		CHECK(rig.StoreIs(kStock, kStock) && rig.Idle(0) && rig.Idle(1));
		rig.Unload(Side::Standalone);

		// A new copy starts. BetterCheats may take first, then hands over: either way, stock is true.
		rig.Start(Side::Standalone);
		rig.Ticks(8);
		CHECK(rig.OwnedBy(Side::Standalone) && rig.StoreIs(2.0f, 3.0f));
		CHECK(rig.sa->lists[0].Find(rig.store.id, kRows[0])->stock == kStock);
		CHECK(rig.sa->lists[1].Find(rig.store.id, kRows[1])->stock == kStock);
	}

	void StandaloneCrashNoRestart()
	{
		Rig rig;
		rig.Start(Side::BuiltIn);
		rig.Start(Side::Standalone);
		rig.Ticks(8);
		rig.sa->running = false;
		rig.Ticks(4);
		CHECK(rig.OwnedBy(Side::Standalone) && rig.bc->lists[0].Empty());
		rig.Shutdown(Side::Standalone);
		rig.Unload(Side::Standalone);
		rig.Ticks(4);
		CHECK(rig.OwnedBy(Side::BuiltIn) && rig.StoreIs(2.0f, 3.0f));
		CHECK(rig.bc->lists[0].Find(rig.store.id, kRows[0])->stock == kStock);
	}

	void StandaloneCrashBeforeTake()
	{
		Rig rig;
		rig.Start(Side::BuiltIn);
		rig.Start(Side::Standalone);
		rig.sa->Tick(); // publishes Wants, takes both sections
		rig.sa->running = false;
		rig.Shutdown(Side::Standalone);
		rig.Unload(Side::Standalone);
		rig.Ticks(3);
		CHECK(rig.OwnedBy(Side::BuiltIn) && rig.StoreIs(2.0f, 3.0f));

		// Crashed before it took anything: the record still says Wants and the owner is free.
		Rig early;
		early.Start(Side::BuiltIn);
		early.Start(Side::Standalone);
		early.sa->crashAt = 0;
		early.sa->Tick();
		CHECK(!early.sa->running && early.rec[0].owner == Owner::None);
		early.Ticks(3);
		CHECK(early.OwnedBy(Side::BuiltIn) && early.StoreIs(2.0f, 3.0f));
		// BetterCheats already owns it: keeps it.
		early.Ticks(3);
		CHECK(early.OwnedBy(Side::BuiltIn));
	}

	void StandaloneCrashBcAbsent()
	{
		Rig rig;
		rig.Start(Side::Standalone);
		rig.Ticks(8);
		rig.sa->running = false;
		rig.Shutdown(Side::Standalone);
		CHECK(rig.StoreIs(kStock, kStock) && rig.NoEntries());
		rig.Unload(Side::Standalone);
		rig.Start(Side::Standalone);
		rig.Ticks(3);
		CHECK(rig.OwnedBy(Side::Standalone) && rig.StoreIs(2.0f, 3.0f));
		CHECK(rig.sa->lists[0].Find(rig.store.id, kRows[0])->stock == kStock);
	}

	// One copy crashes after each step of its take or its release; its own shutdown undoes the
	// rest and the next copy records true stock.
	void CrashEachStep()
	{
		for (const Side side : { Side::BuiltIn, Side::Standalone })
		{
			for (const bool release : { false, true })
			{
				const size_t steps = release ? 2 * ReleasePlan(0).size() : 2 * TakePlan(0).size();
				for (size_t k = 0; k < steps; ++k)
				{
					Rig  rig;
					Mod* mod;
					if (!release)
					{
						mod          = rig.Start(side);
						mod->crashAt = k;
						rig.Ticks(1);
					}
					else if (side == Side::BuiltIn)
					{
						mod = rig.Start(Side::BuiltIn);
						rig.Ticks(3);
						rig.Start(Side::Standalone)->Tick(); // publishes Wants
						mod->crashAt = k;
						rig.bc->Tick();
					}
					else
					{
						mod = rig.Start(Side::Standalone);
						rig.Ticks(3);
						mod->enabled = false;
						mod->crashAt = k;
						rig.sa->Tick();
					}
					CHECK(!mod->running);
					rig.Shutdown(side);
					CHECK(rig.StoreIs(kStock, kStock) && rig.Idle(0) && rig.Idle(1) && rig.NoEntries());
					rig.Unload(side);

					Mod* next     = rig.Start(side);
					next->enabled = true;
					rig.Ticks(8);
					if (release && side == Side::BuiltIn)
						CHECK(rig.OwnedBy(Side::Standalone));
					else
						CHECK(rig.OwnedBy(side));
					CHECK(rig.StoreIs(2.0f, 3.0f));
					for (Mod* m : { rig.bc.get(), rig.sa.get() })
						for (int sec = 0; sec < kSections && m; ++sec)
							for (const UndoEntry& e : m->lists[sec].Entries())
								CHECK(e.stock == kStock);
				}
			}
		}
	}

	void BuiltInCrashOwner()
	{
		// With a standalone that wants the section: it waits, BetterCheats's shutdown undoes, then it takes.
		Rig rig;
		rig.Start(Side::BuiltIn);
		Mod* sa     = rig.Start(Side::Standalone);
		sa->enabled = false;
		rig.Ticks(4);
		CHECK(rig.OwnedBy(Side::BuiltIn));
		rig.bc->running = false;
		sa->enabled     = true;
		rig.Ticks(4);
		CHECK(rig.OwnedBy(Side::BuiltIn) && rig.StoreIs(2.0f, 3.0f) && sa->lists[0].Empty());
		rig.Shutdown(Side::BuiltIn);
		CHECK(rig.StoreIs(kStock, kStock) && rig.Idle(0));
		rig.Ticks(4);
		CHECK(rig.OwnedBy(Side::Standalone) && rig.StoreIs(2.0f, 3.0f));
		CHECK(sa->lists[0].Find(rig.store.id, kRows[0])->stock == kStock);

		// Without one: the new BetterCheats takes.
		Rig alone;
		alone.Start(Side::BuiltIn);
		alone.Ticks(8);
		alone.bc->running = false;
		alone.Ticks(2);
		alone.Shutdown(Side::BuiltIn);
		alone.Unload(Side::BuiltIn);
		alone.Start(Side::BuiltIn);
		alone.Ticks(3);
		CHECK(alone.OwnedBy(Side::BuiltIn) && alone.StoreIs(2.0f, 3.0f));
		CHECK(alone.bc->lists[1].Find(alone.store.id, kRows[1])->stock == kStock);
	}

	void BuiltInCrashWhileStandaloneOwns()
	{
		Rig rig;
		rig.Start(Side::BuiltIn);
		rig.Start(Side::Standalone);
		rig.Ticks(8);
		CHECK(rig.OwnedBy(Side::Standalone));
		rig.bc->running = false;
		rig.Ticks(4);
		CHECK(rig.OwnedBy(Side::Standalone) && rig.StoreIs(2.0f, 3.0f));
		CHECK(rig.sa->lists[0].Size() == 1 && rig.sa->lists[1].Size() == 1);
		rig.Shutdown(Side::BuiltIn);
		CHECK(rig.OwnedBy(Side::Standalone) && rig.StoreIs(2.0f, 3.0f));
	}

	// A change that was recorded and then not written, first and later.
	void EntryWriteCrash()
	{
		for (const bool later : { false, true })
		{
			Rig      rig;
			UndoList list;
			if (later)
			{
				list.Write(rig.store, rig.store.id, kRows[0], 2.0f);
				rig.store.v[0] = 2.0f;
			}
			// The entry is prepared, the process dies before the game write.
			list.Prepare(rig.store, rig.store.id, kRows[0], 3.0f);
			const UndoReport rep = list.UndoAll(rig.store);
			CHECK(rig.store.v[0] == kStock || later);
			CHECK(rep.restored + rep.left == 1);
			CHECK(rig.store.v[0] == kStock);
			CHECK(list.Empty());

			// And when the write did happen.
			UndoList written;
			written.Write(rig.store, rig.store.id, kRows[0], 2.0f);
			written.Write(rig.store, rig.store.id, kRows[0], 3.0f);
			written.UndoAll(rig.store);
			CHECK(rig.store.v[0] == kStock);
		}
	}

	void Reload()
	{
		for (const Side side : { Side::BuiltIn, Side::Standalone })
		{
			const Side other = OtherSide(side);

			// RELOAD of the owner: values back inside the shutdown, the other side never acts.
			Rig rig;
			rig.Start(side);
			rig.Start(other)->enabled = false;
			rig.Ticks(4, true);
			CHECK(rig.OwnedBy(side) && rig.StoreIs(2.0f, 3.0f));
			rig.Shutdown(side);
			CHECK(rig.StoreIs(kStock, kStock) && rig.Idle(0) && rig.Idle(1) && rig.NoEntries());
			rig.Unload(side);
			rig.Start(side);
			rig.Ticks(4);
			CHECK(rig.OwnedBy(side) && rig.StoreIs(2.0f, 3.0f));

			// RELOAD of the side that does not own: nothing changes.
			Rig idle;
			idle.Start(other);
			idle.Start(side)->enabled = false;
			idle.Ticks(4);
			CHECK(idle.OwnedBy(other) && idle.StoreIs(2.0f, 3.0f));
			idle.Shutdown(side);
			idle.Unload(side);
			CHECK(idle.OwnedBy(other) && idle.StoreIs(2.0f, 3.0f) && idle.Get(other)->lists[0].Size() == 1);
			idle.Start(side)->enabled = false;
			idle.Ticks(4);
			CHECK(idle.OwnedBy(other) && idle.StoreIs(2.0f, 3.0f));
		}
	}

	// PluginShutdown dies after `k` steps; each section reads as its prefix says.
	void ShutdownCrashCase(Side owner, size_t k, int variant)
	{
		Rig rig;
		rig.Start(owner);
		rig.Ticks(3);
		CHECK(rig.OwnedBy(owner) && rig.StoreIs(2.0f, 3.0f));
		const bool all[kSections] = { true, true };
		CHECK(ShutdownPlan(all, kSections, false).size() == 13);

		rig.Shutdown(owner, k);
		bool  cleared[kSections];
		float after[kSections];
		for (int sec = 0; sec < kSections; ++sec)
		{
			const size_t base = 4 + 4 * static_cast<size_t>(sec);
			cleared[sec]      = k > base + 2;
			const bool undone = k > base;
			after[sec]        = undone ? kStock : rig.file[sec];
			CHECK(rig.store.v[sec] == after[sec]);
			CHECK(cleared[sec] ? rig.Idle(sec) : rig.rec[sec].owner == OwnerOf(owner));
			if (k > 2 + static_cast<size_t>(sec) && !cleared[sec]) CHECK(rig.rec[sec].ownerShutdownBegan);
		}

		if (variant == 1)
		{
			rig.Start(OtherSide(owner));
		}
		else
		{
			rig.Unload(owner);
			rig.Start(owner)->enabled = variant != 2;
		}
		rig.Ticks(6);

		for (int sec = 0; sec < kSections; ++sec)
		{
			if (!cleared[sec])
			{
				// Nobody takes, records or writes until the game restarts.
				CHECK(rig.rec[sec].owner == OwnerOf(owner));
				CHECK(rig.store.v[sec] == after[sec]);
				for (Mod* m : { rig.bc.get(), rig.sa.get() })
					if (m && m->running) CHECK(m->lists[sec].Empty());
			}
			else if (variant == 2)
			{
				CHECK(rig.Idle(sec) && rig.store.v[sec] == kStock);
			}
			else
			{
				CHECK(rig.rec[sec].owner == OwnerOf(variant == 1 ? OtherSide(owner) : owner));
				CHECK(rig.store.v[sec] == rig.file[sec]);
				for (Mod* m : { rig.bc.get(), rig.sa.get() })
					if (m && m->running)
						for (const UndoEntry& e : m->lists[sec].Entries())
							CHECK(e.stock == kStock);
			}
		}
	}

	void ShutdownCrash()
	{
		for (const Side owner : { Side::BuiltIn, Side::Standalone })
			for (size_t k = 0; k < 13; ++k)
				for (int variant = 0; variant < 3; ++variant)
					ShutdownCrashCase(owner, k, variant);

		// Both sections read as failed once both flags are set and neither is cleared.
		Rig rig;
		rig.Start(Side::BuiltIn);
		rig.Ticks(3);
		rig.Shutdown(Side::BuiltIn, 5);
		rig.Unload(Side::BuiltIn);
		rig.Start(Side::BuiltIn);
		Facts f;
		for (int sec = 0; sec < kSections; ++sec)
			CHECK(DecideBuiltIn(rig.rec[sec], f).reading == Reading::ShutdownFailed);
	}

	void ShutdownClosing()
	{
		for (const Side side : { Side::BuiltIn, Side::Standalone })
		{
			Rig rig;
			rig.Start(side);
			rig.Ticks(3);
			const bool owned[kSections] = { true, true };
			for (const Step& s : ShutdownPlan(owned, kSections, true))
				CHECK(s.kind == StepKind::SaveSettings || s.kind == StepKind::Unmap);
			const bool none[kSections] = {};
			CHECK(ShutdownPlan(none, kSections, true).size() == 1); // a section this copy does not own is not saved: only the unmap
			rig.Shutdown(side, kNoCrash, true);
			CHECK(rig.StoreIs(2.0f, 3.0f) && rig.OwnedBy(side));
			CHECK(rig.Get(side)->lists[0].Size() == 1 && rig.pair.valid); // the pair is saved
		}
	}

	void SettingBeforeHandover()
	{
		Rig rig;
		rig.Start(Side::BuiltIn);
		rig.Ticks(3);
		rig.file[0] = 5.0f;
		rig.file[1] = 7.0f;
		rig.Start(Side::Standalone);
		rig.Ticks(6);
		CHECK(rig.OwnedBy(Side::Standalone) && rig.StoreIs(5.0f, 7.0f));
		rig.file[0]     = 1.5f;
		rig.file[1]     = 9.0f;
		rig.sa->enabled = false;
		rig.Ticks(6);
		CHECK(rig.OwnedBy(Side::BuiltIn) && rig.StoreIs(1.5f, 9.0f));
		CHECK(rig.bc->lists[0].Find(rig.store.id, kRows[0])->stock == kStock);
	}

	void NewCharacterRows()
	{
		for (const Side side : { Side::BuiltIn, Side::Standalone })
		{
			// A respawn.
			Rig rig;
			rig.Start(side);
			rig.Ticks(3);
			rig.NewCharacter(kStock);
			rig.Check();
			rig.Get(side)->OnNewCharacter(false);
			CHECK(rig.StoreIs(2.0f, 3.0f) && rig.Get(side)->lists[0].Size() == 1);
			CHECK(rig.Get(side)->lists[0].Has(rig.store.id, kRows[0]));

			// A save loaded, the character carries the changed value the game saved.
			rig.NewCharacter(2.0f);
			rig.Get(side)->OnNewCharacter(true);
			CHECK(rig.StoreIs(2.0f, 3.0f));
			CHECK(rig.Get(side)->lists[0].Find(rig.store.id, kRows[0])->stock == kStock);

			// The mod that does not own the section does nothing.
			Rig other;
			other.Start(OtherSide(side));
			other.Start(side)->enabled = false;
			other.Ticks(4);
			other.NewCharacter(kStock);
			other.Get(side)->OnNewCharacter(false);
			CHECK(other.StoreIs(kStock, kStock) && other.Get(side)->lists[0].Empty());
		}
	}
}

namespace
{
	// A plain value store for the undo list and pair tests: the list is the only thing under test.
	struct PlainStore
	{
		struct Slot
		{
			ObjectId    id;
			std::string row;
			float       value = 0.0f;
		};
		std::vector<Slot> slots;
		bool              lockHeld   = false; // undo takes no lock: these must make no difference
		bool              playerDead = false;
		int               writes     = 0;

		void Add(const ObjectId& id, const std::string& row, float v) { slots.push_back({ id, row, v }); }
		void Remove(const ObjectId& id)
		{
			slots.erase(std::remove_if(slots.begin(), slots.end(), [&](const Slot& s) { return s.id == id; }), slots.end());
		}
		Slot* Find(const ObjectId& id, const std::string& row)
		{
			for (Slot& s : slots)
				if (s.id == id && s.row == row) return &s;
			return nullptr;
		}
		float Get(const ObjectId& id, const std::string& row)
		{
			Slot* s = Find(id, row);
			return s ? s->value : -1.0f;
		}
		bool Read(const ObjectId& id, const std::string& row, float& out)
		{
			Slot* s = Find(id, row);
			if (!s) return false;
			out = s->value;
			return true;
		}
		void Write(const ObjectId& id, const std::string& row, float v)
		{
			Slot* s = Find(id, row);
			if (s)
			{
				s->value = v;
				++writes;
			}
		}
	};

	ObjectId Object(uint32_t slot, uint64_t address, const char* name = "Player")
	{
		ObjectId id;
		id.slot    = slot;
		id.address = address;
		id.cls     = 77;
		id.name    = name;
		return id;
	}

	void UndoRules()
	{
		const ObjectId a = Object(1, 0x1000);
		const ObjectId b = Object(2, 0x2000, "Other");

		// Empty list: nothing happens.
		{
			PlainStore store;
			store.Add(a, "speed", 1.0f);
			UndoList         list;
			const UndoReport r = list.UndoAll(store);
			CHECK(r.restored == 0 && r.left == 0 && r.gone == 0 && store.writes == 0);
		}
		// Restored, and the list is empty afterwards.
		{
			PlainStore store;
			store.Add(a, "speed", 1.0f);
			UndoList list;
			CHECK(list.Write(store, a, "speed", 2.0f) == Prepared::Created);
			CHECK(store.Get(a, "speed") == 2.0f && list.Size() == 1);
			CHECK(list.Find(a, "speed")->stock == 1.0f);
			const UndoReport r = list.UndoAll(store);
			CHECK(r.restored == 1 && r.left == 0 && r.gone == 0);
			CHECK(store.Get(a, "speed") == 1.0f && list.Empty());
		}
		// The game changed the value since: left alone.
		{
			PlainStore store;
			store.Add(a, "speed", 1.0f);
			UndoList list;
			list.Write(store, a, "speed", 2.0f);
			store.Find(a, "speed")->value = 9.0f;
			const UndoReport r            = list.UndoAll(store);
			CHECK(r.restored == 0 && r.left == 1 && r.gone == 0);
			CHECK(store.Get(a, "speed") == 9.0f && list.Empty());
		}
		// The object is gone: counted, list empty.
		{
			PlainStore store;
			store.Add(a, "speed", 1.0f);
			UndoList list;
			list.Write(store, a, "speed", 2.0f);
			store.Remove(a);
			const UndoReport r = list.UndoAll(store);
			CHECK(r.restored == 0 && r.left == 0 && r.gone == 1 && list.Empty());
		}
		// The slot is reused by another object: the identity check fails, nothing is written.
		{
			PlainStore store;
			store.Add(a, "speed", 1.0f);
			UndoList list;
			list.Write(store, a, "speed", 2.0f);
			store.Remove(a);
			store.Add(Object(1, 0x3000), "speed", 2.0f);
			const UndoReport r = list.UndoAll(store);
			CHECK(r.gone == 1 && store.Get(Object(1, 0x3000), "speed") == 2.0f);
		}
		// Chained changes keep the first stock; the last two written values are kept.
		{
			PlainStore store;
			store.Add(a, "speed", 1.0f);
			UndoList list;
			list.Write(store, a, "speed", 2.0f);
			CHECK(list.Write(store, a, "speed", 3.0f) == Prepared::Updated);
			CHECK(list.Write(store, a, "speed", 4.0f) == Prepared::Updated);
			const UndoEntry* e = list.Find(a, "speed");
			CHECK(list.Size() == 1 && e->stock == 1.0f && e->writtenCount == 2);
			CHECK(!e->IsWritten(2.0f) && e->IsWritten(3.0f) && e->IsWritten(4.0f) && e->LastWritten() == 4.0f);
			list.UndoAll(store);
			CHECK(store.Get(a, "speed") == 1.0f);
		}
		// A crash between the entry and the game write: the live value is the previous one.
		{
			PlainStore store;
			store.Add(a, "speed", 1.0f);
			UndoList list;
			CHECK(list.Prepare(store, a, "speed", 2.0f) == Prepared::Created); // first change: live is stock
			UndoReport r = list.UndoAll(store);
			CHECK(r.restored == 0 && r.left == 1 && store.Get(a, "speed") == 1.0f); // stock is live: nothing to put back

			UndoList later;
			later.Write(store, a, "speed", 2.0f);
			later.Prepare(store, a, "speed", 3.0f); // crash before the game write: live is 2
			r = later.UndoAll(store);
			CHECK(r.restored == 1 && store.Get(a, "speed") == 1.0f);

			UndoList third;
			third.Write(store, a, "speed", 2.0f);
			third.Write(store, a, "speed", 3.0f);
			third.Prepare(store, a, "speed", 4.0f); // live 3, written {3, 4}
			r = third.UndoAll(store);
			CHECK(r.restored == 1 && store.Get(a, "speed") == 1.0f);
		}
		// The game changed the value between two of our writes: its number is the new stock.
		{
			PlainStore store;
			store.Add(a, "speed", 1.0f);
			UndoList list;
			list.Write(store, a, "speed", 2.0f);
			store.Find(a, "speed")->value = 7.0f;
			CHECK(list.Write(store, a, "speed", 3.0f) == Prepared::Rebased);
			CHECK(list.Find(a, "speed")->stock == 7.0f);
			list.UndoAll(store);
			CHECK(store.Get(a, "speed") == 7.0f);
		}
		// Gone: no entry.
		{
			PlainStore store;
			UndoList   list;
			CHECK(list.Write(store, a, "speed", 2.0f) == Prepared::Gone && list.Empty() && store.writes == 0);
		}
		// Two rows, two objects: each is its own entry and each is undone by itself.
		{
			PlainStore store;
			store.Add(a, "speed", 1.0f);
			store.Add(a, "damage", 5.0f);
			store.Add(b, "speed", 1.5f);
			UndoList list;
			list.Write(store, a, "speed", 2.0f);
			list.Write(store, a, "damage", 6.0f);
			list.Write(store, b, "speed", 3.0f);
			CHECK(list.Size() == 3);
			store.Remove(b);
			const UndoReport r = list.UndoAll(store);
			CHECK(r.restored == 2 && r.gone == 1 && store.Get(a, "speed") == 1.0f && store.Get(a, "damage") == 5.0f);
		}
		// Drop forgets the list without touching the game.
		{
			PlainStore store;
			store.Add(a, "speed", 1.0f);
			UndoList list;
			list.Write(store, a, "speed", 2.0f);
			const int before = store.writes;
			list.Drop();
			CHECK(list.Empty() && store.writes == before && store.Get(a, "speed") == 2.0f);
		}
		// Rule 3: only the owner records, and only when the value has no entry.
		CHECK(MayRecordStock(true, false));
		CHECK(!MayRecordStock(true, true));
		CHECK(!MayRecordStock(false, false));
		CHECK(!MayRecordStock(false, true));
	}

	void UndoLockAndDead()
	{
		const ObjectId a = Object(1, 0x1000);
		for (int mask = 1; mask < 4; ++mask)
		{
			PlainStore store;
			store.Add(a, "speed", 1.0f);
			UndoList list;
			list.Write(store, a, "speed", 2.0f);
			store.lockHeld     = (mask & 1) != 0; // the settings lock held
			store.playerDead   = (mask & 2) != 0; // the player dead or in a vehicle
			const UndoReport r = list.UndoAll(store);
			CHECK(r.restored == 1 && store.Get(a, "speed") == 1.0f && list.Empty());
		}
	}

	// ---- The saved pair, through the whole rig -----------------------------------------------
	// The file keeps the pair (stock plus every value written) and the game's save keeps whatever
	// value was live when the game saved. A restart is a new process: records and lists start empty.

	void Restart(Rig& after, const Rig& before, float savedValue)
	{
		after.pair       = before.pair;
		after.file[0]    = before.file[0];
		after.file[1]    = before.file[1];
		after.store.v[0] = savedValue;
		after.Check();
	}

	// The restart takes the section, puts stock back first, and records true stock.
	void ExpectRestartTakes(const Rig& before, Side restartSide, float savedValue)
	{
		Rig after;
		Restart(after, before, savedValue);
		after.Start(restartSide);
		after.Ticks(4);
		CHECK(after.OwnedBy(restartSide) && after.StoreIs(2.0f, 3.0f));
		for (int sec = 0; sec < kSections; ++sec)
			CHECK(after.Get(restartSide)->lists[sec].Find(after.store.id, kRows[sec])->stock == kStock);
	}

	// The game saved while the changed value was live, then restarted.
	void SavedPairRestart()
	{
		for (const Side side : { Side::BuiltIn, Side::Standalone })
		{
			Rig before;
			before.Start(side);
			before.Ticks(3);
			CHECK(before.pair.valid && before.pair.stock == kStock && before.pair.Has(2.0f));
			ExpectRestartTakes(before, side, 2.0f);

			// The pair was used up: it starts again from the new write.
			Rig after;
			Restart(after, before, 2.0f);
			after.Start(side);
			after.Ticks(4);
			CHECK(after.pair.valid && after.pair.stock == kStock && after.pair.count == 1 && after.pair.Has(2.0f));

			// Negative control: without the pair, the changed value is recorded as stock.
			Rig bare;
			Restart(bare, before, 2.0f);
			ClearPair(bare.pair);
			bare.trueStock[0] = 2.0f;
			bare.Start(side);
			bare.Ticks(3);
			CHECK(bare.Get(side)->lists[0].Find(bare.store.id, kRows[0])->stock == 2.0f); // the defect the pair prevents
		}
	}

	// The game saves with k1, then the player sets k2 and k3 and the game closes without a save.
	void SavedPairSeries()
	{
		for (const Side side : { Side::BuiltIn, Side::Standalone })
		{
			for (const float saved : { 2.0f, 2.5f, 3.5f })
			{
				Rig  before;
				Mod* mod = before.Start(side);
				before.Ticks(3);
				mod->Reapply(0, 2.5f, kNoCrash);
				mod->Reapply(0, 3.5f, kNoCrash);
				CHECK(before.store.v[0] == 3.5f && before.pair.count == 3);
				ExpectRestartTakes(before, side, saved);
			}

			// A value that matches none of ours: the game changed it, recorded as found.
			Rig before;
			before.Start(side);
			before.Ticks(3);
			Rig found;
			found.trueStock[0] = 5.0f;
			Restart(found, before, 5.0f);
			found.Start(side);
			found.Ticks(4);
			CHECK(found.Get(side)->lists[0].Find(found.store.id, kRows[0])->stock == 5.0f && found.StoreIs(2.0f, 3.0f));
		}
	}

	// A crash at each step of a first apply and of a re-apply: stock comes back, by the mod's own
	// shutdown or, when the game restarts instead, by the pair.
	void SavedPairCrashSteps()
	{
		for (const Side side : { Side::BuiltIn, Side::Standalone })
		{
			for (size_t k = 0; k < 2 * TakePlan(0).size(); ++k)
			{
				Rig before;
				before.Start(side)->crashAt = k;
				before.Ticks(1);
				ExpectRestartTakes(before, side, before.store.v[0]);

				before.Shutdown(side);
				CHECK(before.StoreIs(kStock, kStock) && before.NoEntries());
			}

			for (size_t k = 0; k <= 3; ++k)
			{
				auto build = [&]
				{
					auto rig = std::make_unique<Rig>();
					rig->Start(side);
					rig->Ticks(3);
					rig->Get(side)->Reapply(0, 2.5f, k); // entry, pair, game write: k steps of the three
					return rig;
				};

				std::unique_ptr<Rig> restarted = build();
				CHECK(restarted->store.v[0] == (k == 3 ? 2.5f : 2.0f));
				CHECK(restarted->pair.Has(2.5f) == (k >= 2));
				ExpectRestartTakes(*restarted, side, restarted->store.v[0]);

				std::unique_ptr<Rig> shutDown = build();
				shutDown->Shutdown(side);
				CHECK(shutDown->StoreIs(kStock, kStock) && shutDown->NoEntries());
			}
		}
	}

	// Releasing, handing over, a crash or one mod removed before the restart: the pair is still in
	// the file, so the result is the same.
	void SavedPairKept()
	{
		for (const Side side : { Side::BuiltIn, Side::Standalone })
		{
			const Side other = OtherSide(side);

			// Release: the section goes back and is free; the game's save was made before it.
			Rig released;
			released.Start(side);
			released.Start(other)->enabled = false;
			released.Ticks(4);
			released.Get(other)->enabled = true;
			released.Get(side)->enabled  = false;
			released.Ticks(6);
			CHECK(released.pair.valid && released.pair.Has(2.0f));
			ExpectRestartTakes(released, side, 2.0f);
			ExpectRestartTakes(released, other, 2.0f);
			// A save made after the release holds stock: nothing is put back.
			ExpectRestartTakes(released, other, kStock);

			// Handover: the new owner uses the same file.
			Rig handed;
			handed.Start(side);
			handed.Start(other);
			handed.Ticks(8);
			ExpectRestartTakes(handed, side, 2.0f);
			ExpectRestartTakes(handed, other, 2.0f);

			// A crash, then the crashed mod is unloaded and the other one restarts the game.
			Rig crashed;
			crashed.Start(side);
			crashed.Ticks(3);
			crashed.Get(side)->running = false;
			crashed.Shutdown(side);
			crashed.Unload(side);
			ExpectRestartTakes(crashed, other, 2.0f);
		}
	}

	// An entry and a pair for the same value that disagree: the entry wins and the pair is not read.
	void EntryWinsOverPair()
	{
		Rig rig;
		rig.Start(Side::BuiltIn);
		rig.Ticks(3);
		StockPair pair;
		NoteWrite(pair, 8.0f, 2.0f); // would restore 8 if it were used
		rig.pair = pair;
		rig.bc->Exec({ StepKind::RestoreFromPairs, 0 });
		CHECK(rig.StoreIs(2.0f, 3.0f) && rig.pair.valid && rig.bc->lists[0].Size() == 1);
		rig.Shutdown(Side::BuiltIn);
		CHECK(rig.StoreIs(kStock, kStock));
	}
}

namespace
{
	// The grenade damage curve: the plugin writes the captured originals times the factor and
	// releases by writing the originals back. Undoing by the ratio is only the leftover path, so
	// this measures how far it drifts: floats, the Damage row's range 0.10 to 100, a factor
	// applied on top of another one.
	struct RatioError
	{
		double chained = 0.0; // k1 then k2 applied in place, undone by 1 / (k1 * k2)
		double single  = 0.0; // one factor, undone by its ratio
		double stepped = 0.0; // k1 then k2 in place, undone by 1 / k2 then 1 / k1
	};

	RatioError MeasureRatioError()
	{
		const float      original[] = { 0.5f, 1.0f, 2.0f, 3.7f, 10.0f, 25.0f, 100.0f, 1234.5f };
		constexpr size_t n          = sizeof(original) / sizeof(original[0]);
		constexpr int    steps      = 60;
		RatioError       worst;
		for (int i = 0; i <= steps; ++i)
		{
			const float k1 = 0.10f * std::pow(1000.0f, static_cast<float>(i) / steps); // 0.10 .. 100
			for (int j = 0; j <= steps; ++j)
			{
				const float k2 = 0.10f * std::pow(1000.0f, static_cast<float>(j) / steps);
				float       chained[n], single[n], stepped[n];
				ScalePoints(original, chained, n, k1);
				ScalePoints(chained, chained, n, k2);
				std::copy(chained, chained + n, stepped);
				UndoScaleByRatio(chained, n, k1 * k2);
				UndoScaleByRatio(stepped, n, k2);
				UndoScaleByRatio(stepped, n, k1);
				ScalePoints(original, single, n, k1);
				UndoScaleByRatio(single, n, k1);
				for (size_t p = 0; p < n; ++p)
				{
					worst.chained = std::max(worst.chained, std::fabs((chained[p] - original[p]) / double(original[p])));
					worst.single  = std::max(worst.single, std::fabs((single[p] - original[p]) / double(original[p])));
					worst.stepped = std::max(worst.stepped, std::fabs((stepped[p] - original[p]) / double(original[p])));
				}
			}
		}
		return worst;
	}

	void GrenadeRatioArithmetic()
	{
		const RatioError e = MeasureRatioError();
		// A float has 24 bits: one rounding is at most 6e-8 relative. A few roundings stay far below
		// anything a player could see (a point of damage in a million).
		CHECK(e.single < 3e-7);
		CHECK(e.stepped < 1e-6);
		CHECK(e.chained < 1e-6);
		// Writing the captured originals back is exact.
		const float original[] = { 0.5f, 3.7f, 1234.5f };
		float       out[3];
		ScalePoints(original, out, 3, 0.37f);
		std::copy(original, original + 3, out);
		CHECK(std::memcmp(out, original, sizeof(out)) == 0);
	}
}

int RunHandoverPureTest()
{
	ReadingRows();
	RecordZero();
	BuiltInRows();
	StandaloneRows();
	OldBuiltIn();
	NetModes();
	DecisionSweep();

	LoadOrders();
	StandaloneCrashRestart();
	StandaloneCrashNoRestart();
	StandaloneCrashBeforeTake();
	StandaloneCrashBcAbsent();
	CrashEachStep();
	BuiltInCrashOwner();
	BuiltInCrashWhileStandaloneOwns();
	EntryWriteCrash();
	Reload();
	ShutdownCrash();
	ShutdownClosing();
	SettingBeforeHandover();
	NewCharacterRows();

	UndoRules();
	UndoLockAndDead();
	SavedPairRestart();
	SavedPairSeries();
	SavedPairCrashSteps();
	SavedPairKept();
	EntryWinsOverPair();

	GrenadeRatioArithmetic();

	if (g_failed == 0) std::printf("all checks passed\n");
	return g_failed == 0 ? 0 : 1;
}
