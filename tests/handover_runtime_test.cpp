// Checks modules/common/handover_runtime.h without the game: the runner that executes the
// handover plans of handover_pure.h with fake game steps, a fake registry and a fake world.
//   Built and run by tools\Build.ps1 as part of BetterCheatsTests.vcxproj.

#include "../modules/common/handover_log.h"
#include "../modules/common/handover_runtime.h"
#include "../modules/common/shared_record.h"

#include <atomic>
#include <cstdio>
#include <cstring>
#include <functional>
#include <limits>
#include <string>
#include <thread>
#include <utility>
#include <vector>

using namespace BetterCheats;
using namespace BetterCheats::Handover;

static int g_failed = 0;
#define CHECK(x) ((x) ? void() : (++g_failed, void(std::printf("FAIL line %d: %s\n", __LINE__, #x))))

namespace
{
	constexpr int kSections = 2;

	// One game-side call, with the record as the call saw it.
	struct Entry
	{
		int      section;
		StepKind kind;
		Owner    owner[kSections];
		bool     began[kSections];
		bool     knows[kSections];
	};

	struct Log
	{
		std::vector<Entry> entries;
		const Record*      recs     = nullptr;
		int                calls    = 0;
		int                failCall = -1; // the call with this number (counted over all sections) fails
		bool               throws   = false;
	};

	class FakeOps : public SectionOps
	{
	public:
		FakeOps(int section, Log& log) : m_section(section), m_log(log) {}

		bool                          enabled   = true;
		bool                          supported = true;
		int                           failKind  = -1; // a StepKind that fails every time
		std::function<void()>         onUnmap;
		std::function<void(StepKind)> onStep; // after each game step that succeeded

		bool Enabled() override { return enabled; }
		bool Supported() override { return supported; }
		bool LoadSettings() override { return Do(StepKind::LoadSettings); }
		bool ImportOldFiles() override { return Do(StepKind::ImportOldFiles); }
		bool RecordStock() override { return Do(StepKind::RecordStock); }
		bool ApplyValues() override { return Do(StepKind::ApplyValues); }
		bool UndoList() override { return Do(StepKind::UndoList); }
		bool DropMemory() override { return Do(StepKind::DropMemory); }
		bool SaveSettings() override { return Do(StepKind::SaveSettings); }
		bool Unmap() override
		{
			const bool ok = Do(StepKind::Unmap);
			if (ok && onUnmap) onUnmap();
			return ok;
		}

	private:
		bool Do(StepKind kind)
		{
			Entry e{};
			e.section = m_section;
			e.kind    = kind;
			for (int i = 0; i < kSections; ++i)
			{
				e.owner[i] = m_log.recs[i].owner;
				e.began[i] = m_log.recs[i].ownerShutdownBegan;
				e.knows[i] = m_log.recs[i].builtInKnowsHandover;
			}
			m_log.entries.push_back(e);
			const bool fails = m_log.calls++ == m_log.failCall || failKind == static_cast<int>(kind);
			if (fails && m_log.throws) throw 1;
			if (!fails && onStep) onStep(kind);
			return !fails;
		}

		int  m_section;
		Log& m_log;
	};

	class FakeRegistry : public IModRegistry
	{
	public:
		bool missing                         = false;
		bool running[kSections]              = {};
		bool old[kSections]                  = {};
		char version[kSections][kVersionCap] = {};

		bool Missing() override { return missing; }
		bool OtherRunning(int section, char* out, size_t cap) override
		{
			if (out && cap > 0) std::snprintf(out, cap, "%s", running[section] ? version[section] : "");
			return running[section];
		}
		bool OldBuiltInRunning(int section) override { return old[section]; }

		void SetVersion(int section, const char* v) { std::snprintf(version[section], sizeof(version[section]), "%s", v); }
	};

	class FakeWorld : public IWorldFacts
	{
	public:
		NetMode net       = NetMode::Standalone;
		bool    character = false;

		NetMode Mode() override { return net; }
		bool    CharacterInWorld() override { return character; }
	};

	// Both sections of a module (movement = 0, weapons = 1), each with its own record.
	struct Rig
	{
		Log             log;
		FakeRegistry    reg;
		FakeWorld       world;
		Record          rec[kSections];
		FakeOps         ops[kSections];
		SectionHandover movement;
		SectionHandover weapons;

		Rig()
			: ops{ FakeOps(0, log), FakeOps(1, log) }, movement({ 0, "Best Movement" }, ops[0], reg, world),
			  weapons({ 1, "Best Weapons" }, ops[1], reg, world)
		{
			log.recs = rec;
			movement.SetRecord(&rec[0]);
			weapons.SetRecord(&rec[1]);
			movement.Init();
			weapons.Init();
		}

		SectionHandover& Section(int i) { return i == 0 ? movement : weapons; }
		void             TickAll()
		{
			movement.Tick();
			weapons.Tick();
		}
		bool Shutdown(bool closing)
		{
			SectionHandover* all[kSections] = { &movement, &weapons };
			return SectionHandover::ShutdownAll(all, kSections, closing);
		}
		UiState Ui(int i)
		{
			UiState u;
			CHECK(Section(i).Snapshot(u));
			return u;
		}
		void ClearLog()
		{
			log.entries.clear();
			log.calls = 0;
		}
	};

	bool IsGameStep(StepKind kind)
	{
		Record scratch;
		return !ApplyRecordStep(scratch, Side::BuiltIn, kind);
	}

	// What the game side must see for a plan: its game steps in order, the unmap once per section.
	std::vector<std::pair<int, StepKind>> Expected(const std::vector<Step>& plan, int sections)
	{
		std::vector<std::pair<int, StepKind>> out;
		for (const Step& s : plan)
		{
			if (!IsGameStep(s.kind)) continue;
			if (s.section >= 0)
				out.push_back({ s.section, s.kind });
			else
				for (int i = 0; i < sections; ++i)
					out.push_back({ i, s.kind });
		}
		return out;
	}

	std::vector<std::pair<int, StepKind>> Seen(const Log& log)
	{
		std::vector<std::pair<int, StepKind>> out;
		for (const Entry& e : log.entries)
			out.push_back({ e.section, e.kind });
		return out;
	}

	bool SameRecord(const Record& a, const Record& b)
	{
		return a.owner == b.owner && a.standaloneState == b.standaloneState && a.builtInKnowsHandover == b.builtInKnowsHandover &&
		       a.oldBuiltInSeen == b.oldBuiltInSeen && a.ownerShutdownBegan == b.ownerShutdownBegan;
	}

	bool Is(const char* a, const char* b)
	{
		return std::strcmp(a, b) == 0;
	}

	// ---- The texts --------------------------------------------------------------------------

	void MsgTable()
	{
		const MsgNames names{ kBuiltInName, "Best Movement", "1.0.0" };
		char           out[kTextCap];

		FormatMsg(Msg::None, Side::BuiltIn, names, out, sizeof(out));
		CHECK(Is(out, ""));
		FormatMsg(Msg::ShutdownFailed, Side::Standalone, names, out, sizeof(out));
		CHECK(Is(out, "Best Movement could not undo its changes. Restart the game to use this section."));
		FormatMsg(Msg::ShutdownFailed, Side::BuiltIn, names, out, sizeof(out));
		CHECK(Is(out, "BetterCheats could not undo its changes. Restart the game to use this section."));
		FormatMsg(Msg::Crashed, Side::Standalone, names, out, sizeof(out));
		CHECK(Is(out,
		         "Best Movement crashed, and its changes are still active. It normally restarts by itself in a few seconds. If it doesn't, "
		         "unload it on the Plugins tab or restart the game."));
		FormatMsg(Msg::StandaloneRuns, Side::Standalone, names, out, sizeof(out));
		CHECK(Is(out, "Best Movement 1.0.0 is running this section. Change it there."));
		FormatMsg(Msg::SwitchedOff, Side::Standalone, names, out, sizeof(out));
		CHECK(Is(out, "Best Movement is installed but switched off."));
		FormatMsg(Msg::Unsupported, Side::Standalone, names, out, sizeof(out));
		CHECK(Is(out, "Best Movement doesn't support this game version yet."));
		FormatMsg(Msg::UpdateBuiltIn, Side::BuiltIn, names, out, sizeof(out));
		CHECK(Is(out, "Update BetterCheats to use Best Movement next to it."));

		const MsgNames weapons{ kBuiltInName, "Best Weapons", "" };
		FormatMsg(Msg::StandaloneRuns, Side::Standalone, weapons, out, sizeof(out)); // no version: no double gap
		CHECK(Is(out, "Best Weapons is running this section. Change it there."));
		FormatMsg(Msg::UpdateBuiltIn, Side::BuiltIn, weapons, out, sizeof(out));
		CHECK(Is(out, "Update BetterCheats to use Best Weapons next to it."));

		const size_t n = FormatMsg(Msg::Crashed, Side::Standalone, names, out, 10); // cut, still terminated
		CHECK(n == 9 && out[9] == '\0' && std::strncmp(out, "Best Move", 9) == 0);
		CHECK(FormatMsg(Msg::Crashed, Side::Standalone, names, out, 0) == 0);

		CHECK(IsGreyed(Msg::ShutdownFailed) && IsGreyed(Msg::Crashed) && IsGreyed(Msg::StandaloneRuns) && IsGreyed(Msg::UpdateBuiltIn));
		CHECK(!IsGreyed(Msg::SwitchedOff) && !IsGreyed(Msg::Unsupported) && !IsGreyed(Msg::None));
	}

	// ---- Step order -------------------------------------------------------------------------

	void TakeOrder()
	{
		Rig rig;
		rig.movement.Tick();
		CHECK(Seen(rig.log) == Expected(TakePlan(0), 1));
		CHECK(rig.log.entries.size() == 4);
		for (const Entry& e : rig.log.entries)
			CHECK(e.owner[0] == Owner::BuiltIn); // the owner is set before the first game step (rule 3)
		CHECK(rig.rec[0].owner == Owner::BuiltIn && rig.rec[1].owner == Owner::None);

		rig.ClearLog();
		rig.movement.Tick(); // Keep: nothing to do
		CHECK(rig.log.entries.empty());

		rig.weapons.Tick();
		CHECK(Seen(rig.log) == Expected(TakePlan(1), 2));
		const UiState u = rig.Ui(1);
		CHECK(u.owner == Who::BuiltIn && u.msg == Msg::None && !u.greyed && !u.failed && Is(u.text, ""));
	}

	void ReleaseOrder()
	{
		Rig rig;
		rig.movement.Tick();
		rig.ClearLog();
		rig.reg.running[0] = true;
		rig.reg.SetVersion(0, "1.0.0");
		rig.rec[0].standaloneState = StandaloneState::Wants;
		rig.movement.Tick();
		CHECK(Seen(rig.log) == Expected(ReleasePlan(0), 1));
		CHECK(rig.log.entries.size() == 3);
		CHECK(rig.log.entries[0].owner[0] == Owner::BuiltIn); // the undo runs while it still owns the section
		CHECK(rig.log.entries[2].owner[0] == Owner::None);    // released before the settings are saved
		CHECK(rig.rec[0].owner == Owner::None);
		const UiState u = rig.Ui(0);
		CHECK(u.owner == Who::Standalone && u.msg == Msg::StandaloneRuns && u.greyed && Is(u.version, "1.0.0"));

		rig.ClearLog();
		rig.rec[0].owner = Owner::Standalone; // it took the section
		rig.movement.Tick();
		rig.movement.OnNewSave();
		rig.movement.OnNewCharacter();
		CHECK(rig.log.entries.empty()); // only the owner acts

		// Switched off in its own settings: the section goes back although nobody else wants it.
		Rig off;
		off.movement.Tick();
		off.ClearLog();
		off.ops[0].enabled = false;
		off.movement.Tick();
		CHECK(Seen(off.log) == Expected(ReleasePlan(0), 1) && off.rec[0].owner == Owner::None);
		CHECK(off.Ui(0).owner == Who::Nobody && off.Ui(0).msg == Msg::None);
	}

	// A section switched off while it is handed over: the undo list puts the game's own value back,
	// the reason is the section being off, and nothing takes the section again.
	void SectionOffWhileHandedOver()
	{
		Rig   rig;
		float game        = 1.0f; // one value of the fake game
		float stock       = 0.0f;
		rig.ops[1].onStep = [&](StepKind kind)
		{
			if (kind == StepKind::RecordStock) stock = game;
			if (kind == StepKind::ApplyValues) game = stock * 2.0f;
			if (kind == StepKind::UndoList) game = stock;
		};

		rig.weapons.Tick();
		CHECK(rig.rec[1].owner == Owner::BuiltIn && rig.weapons.LastRelease() == ReleaseReason::None);
		CHECK(game == 2.0f);

		rig.ClearLog();
		rig.ops[1].enabled = false;
		rig.weapons.Tick();
		CHECK(Seen(rig.log) == Expected(ReleasePlan(1), 2));
		CHECK(game == 1.0f);
		CHECK(rig.weapons.LastRelease() == ReleaseReason::SectionOff);
		CHECK(rig.rec[1].owner == Owner::None);
		CHECK(rig.Ui(1).owner == Who::Nobody && rig.Ui(1).msg == Msg::None);

		rig.ClearLog();
		for (int i = 0; i < 3; ++i)
			rig.weapons.Tick();
		rig.weapons.OnNewSave();
		rig.weapons.OnNewCharacter();
		CHECK(rig.log.entries.empty());
		CHECK(rig.rec[1].owner == Owner::None && rig.weapons.LastRelease() == ReleaseReason::None);
		CHECK(game == 1.0f);
	}

	void NewSaveAndCharacter()
	{
		Rig rig;
		rig.movement.Tick();
		rig.ClearLog();
		rig.movement.OnNewSave();
		CHECK(Seen(rig.log) == Expected(NewSavePlan(0), 1) && rig.log.entries.size() == 5);
		rig.ClearLog();
		rig.movement.OnNewCharacter();
		CHECK(Seen(rig.log) == Expected(NewCharacterPlan(0), 1) && rig.log.entries.size() == 4);

		// Not the owner: nothing runs.
		rig.ClearLog();
		rig.weapons.OnNewSave();
		rig.weapons.OnNewCharacter();
		CHECK(rig.log.entries.empty());
	}

	void OwnsFollowsTheRecord()
	{
		Rig rig;
		CHECK(!rig.movement.Owns() && !rig.weapons.Owns()); // before the first tick nobody owns anything
		rig.movement.Tick();
		CHECK(rig.movement.Owns() && !rig.weapons.Owns());

		rig.reg.running[0]         = true;
		rig.rec[0].standaloneState = StandaloneState::Wants;
		rig.movement.Tick(); // the standalone wants it: released
		CHECK(!rig.movement.Owns());

		rig.rec[0].owner = Owner::Standalone;
		CHECK(!rig.movement.Owns());
	}

	void ShutdownOrder()
	{
		Rig rig;
		rig.TickAll();
		rig.ClearLog();
		CHECK(rig.Shutdown(false));
		const bool owned[kSections] = { true, true };
		CHECK(Seen(rig.log) == Expected(ShutdownPlan(owned, kSections, false), kSections));
		CHECK(rig.log.entries.size() == 8); // undo, drop and save for each section, then an unmap for each

		// The record of every owned section is set before any undo (a crash in one cannot leave the other half done).
		const Entry* firstUndo = nullptr;
		for (const Entry& e : rig.log.entries)
			if (e.kind == StepKind::UndoList && !firstUndo) firstUndo = &e;
		CHECK(firstUndo != nullptr);
		CHECK(firstUndo->began[0] && firstUndo->began[1] && !firstUndo->knows[0] && !firstUndo->knows[1]);
		for (const Record& r : rig.rec)
			CHECK(r.owner == Owner::None && !r.ownerShutdownBegan && !r.builtInKnowsHandover);

		rig.ClearLog();
		rig.TickAll();
		rig.movement.OnNewSave();
		CHECK(rig.log.entries.empty()); // a shut-down section runs nothing more
		CHECK(!rig.Section(0).Failed());
		CHECK(rig.Ui(0).owner == Who::Nobody && rig.Ui(0).msg == Msg::None);
	}

	void ShutdownNotOwned()
	{
		Rig rig;
		rig.movement.Tick(); // owns section 0 only
		rig.rec[1].owner = Owner::Standalone;
		rig.ClearLog();
		CHECK(rig.Shutdown(false));
		for (const Entry& e : rig.log.entries)
			if (e.kind == StepKind::UndoList) CHECK(e.section == 0);
		CHECK(rig.rec[1].owner == Owner::Standalone && !rig.rec[1].ownerShutdownBegan); // another mod's section is left alone
		CHECK(rig.rec[0].owner == Owner::None);
	}

	void ShutdownClosing()
	{
		Rig rig;
		rig.TickAll();
		rig.ClearLog();
		const Record before[kSections] = { rig.rec[0], rig.rec[1] };
		CHECK(rig.Shutdown(true));
		const bool owned[kSections] = { true, true };
		CHECK(Seen(rig.log) == Expected(ShutdownPlan(owned, kSections, true), kSections));
		for (const Entry& e : rig.log.entries)
			CHECK(e.kind == StepKind::SaveSettings || e.kind == StepKind::Unmap); // no game object is touched
		CHECK(SameRecord(rig.rec[0], before[0]) && SameRecord(rig.rec[1], before[1]));
	}

	// A step that fails (returns false, or throws) at each place of a full shutdown leaves the
	// records exactly as a crash after that step does in the pure rules.
	void ShutdownFailsAtEachStep()
	{
		const bool              owned[kSections] = { true, true };
		const std::vector<Step> plan             = ShutdownPlan(owned, kSections, false);

		Rig probe;
		probe.TickAll();
		probe.ClearLog();
		CHECK(probe.Shutdown(false));
		const int gameCalls = static_cast<int>(probe.log.entries.size());

		for (const bool throws : { false, true })
		{
			for (int j = 0; j < gameCalls; ++j)
			{
				Rig rig;
				rig.TickAll();
				const Record start[kSections] = { rig.rec[0], rig.rec[1] };
				rig.ClearLog();
				rig.log.failCall = j;
				rig.log.throws   = throws;
				CHECK(!rig.Shutdown(false));
				CHECK(static_cast<int>(rig.log.entries.size()) == j + 1); // nothing runs after the failing call

				// The plan prefix that ends with the j-th game call, run by the pure rules.
				size_t prefix = 0;
				int    calls  = 0;
				for (; prefix < plan.size(); ++prefix)
				{
					if (IsGameStep(plan[prefix].kind)) calls += plan[prefix].section >= 0 ? 1 : kSections;
					if (calls > j) break;
				}
				Record ref[kSections] = { start[0], start[1] };
				RunPlan(plan, ref, Side::BuiltIn, [](const Step&) {}, prefix + 1);
				CHECK(SameRecord(rig.rec[0], ref[0]) && SameRecord(rig.rec[1], ref[1]));

				// A new copy of the mod finds a section whose shutdown began and says so.
				for (int sec = 0; sec < kSections; ++sec)
				{
					if (ref[sec].owner != Owner::BuiltIn) continue;
					Log quiet;
					quiet.recs = rig.rec;
					FakeOps         ops(sec, quiet);
					FakeRegistry    reg;
					FakeWorld       world;
					SectionHandover fresh({ sec, sec == 0 ? "Best Movement" : "Best Weapons" }, ops, reg, world);
					fresh.SetRecord(&rig.rec[sec]);
					fresh.Init();
					fresh.Tick();
					UiState u;
					CHECK(fresh.Snapshot(u));
					CHECK(u.msg == Msg::ShutdownFailed && u.greyed && u.subject == Side::BuiltIn && quiet.entries.empty());
					CHECK(Is(u.text, "BetterCheats could not undo its changes. Restart the game to use this section."));
				}
			}
		}
	}

	// ---- A failing step in the tick ---------------------------------------------------------

	void PageShowsValuesOnlyWhileOwned()
	{
		Rig rig;
		rig.movement.Tick();
		CHECK(ShowsOwnValues(rig.Ui(0)));

		rig.reg.running[0] = true;
		rig.reg.SetVersion(0, "1.0.0");
		rig.rec[0].standaloneState = StandaloneState::Wants;
		rig.movement.Tick(); // released: the standalone's turn
		CHECK(!ShowsOwnValues(rig.Ui(0)));

		Rig failing;
		failing.ops[0].failKind = static_cast<int>(StepKind::RecordStock);
		failing.movement.Tick();
		CHECK(failing.Ui(0).owner == Who::BuiltIn && !ShowsOwnValues(failing.Ui(0)));
	}

	void FailedStepStopsTheSection()
	{
		for (const bool throws : { false, true })
		{
			Rig rig;
			rig.ops[0].failKind = static_cast<int>(StepKind::RecordStock);
			rig.log.throws      = throws;
			if (throws) rig.log.failCall = 2; // the third game call: RecordStock
			rig.movement.Tick();
			CHECK(rig.log.entries.size() == 3 && rig.log.entries.back().kind == StepKind::RecordStock);
			CHECK(rig.Section(0).Failed() && rig.Section(0).FailedStep() == StepKind::RecordStock);
			CHECK(rig.rec[0].owner == Owner::BuiltIn); // as a crash after the owner was set: only the owner's shutdown undoes it
			const UiState u = rig.Ui(0);
			CHECK(u.failed && u.failedStep == StepKind::RecordStock);

			rig.ClearLog();
			rig.ops[0].failKind = -1;
			rig.log.failCall    = -1;
			rig.movement.Tick();
			rig.movement.OnNewSave();
			rig.movement.OnNewCharacter();
			CHECK(rig.log.entries.empty()); // no retry loop

			// The other section is fine.
			rig.weapons.Tick();
			CHECK(rig.log.entries.size() == 4 && !rig.Section(1).Failed() && !rig.Ui(1).failed);
			rig.ClearLog();
			rig.weapons.OnNewSave();
			CHECK(rig.log.entries.size() == 5);

			// Its shutdown still undoes the section, and the record ends as the pure rules say.
			rig.ClearLog();
			CHECK(rig.Shutdown(false));
			CHECK(rig.rec[0].owner == Owner::None && rig.rec[1].owner == Owner::None);

			// A new copy after a failed shutdown is held back (rule 6): the next test sees it.
			rig.rec[0].owner = Owner::BuiltIn;
			rig.movement.SetRecord(&rig.rec[0]); // the shutdown unmapped the old one
			rig.movement.Init();
			CHECK(!rig.Section(0).Failed() && rig.rec[0].ownerShutdownBegan);
			rig.ClearLog();
			rig.movement.Tick();
			CHECK(rig.log.entries.empty() && rig.Ui(0).msg == Msg::ShutdownFailed);
		}
	}

	// ---- The state for the panel, every message ---------------------------------------------

	void UiRows()
	{
		{
			// Shutdown failed, either mod.
			Rig rig;
			rig.rec[0].owner              = Owner::Standalone;
			rig.rec[0].ownerShutdownBegan = true;
			rig.movement.Tick();
			UiState u = rig.Ui(0);
			CHECK(u.msg == Msg::ShutdownFailed && u.greyed && u.owner == Who::Nobody && u.subject == Side::Standalone);
			CHECK(Is(u.text, "Best Movement could not undo its changes. Restart the game to use this section."));
			rig.rec[1].owner              = Owner::BuiltIn;
			rig.rec[1].ownerShutdownBegan = true;
			rig.weapons.Tick();
			u = rig.Ui(1);
			CHECK(u.msg == Msg::ShutdownFailed && u.greyed && u.subject == Side::BuiltIn);
			CHECK(Is(u.text, "BetterCheats could not undo its changes. Restart the game to use this section."));
			CHECK(rig.log.entries.empty());
		}
		{
			// Crashed while running the section.
			Rig rig;
			rig.rec[0].owner = Owner::Standalone;
			rig.movement.Tick();
			const UiState u = rig.Ui(0);
			CHECK(u.msg == Msg::Crashed && u.greyed && u.owner == Who::Nobody && u.subject == Side::Standalone);
			CHECK(Is(
				u.text,
				"Best Movement crashed, and its changes are still active. It normally restarts by itself in a few seconds. If it doesn't, "
				"unload it on the Plugins tab or restart the game."));
			CHECK(rig.log.entries.empty());
		}
		{
			// Running the section, with and without a version; the text follows a version change.
			Rig rig;
			rig.rec[0].owner   = Owner::Standalone;
			rig.reg.running[0] = true;
			rig.reg.SetVersion(0, "1.0.0");
			rig.movement.Tick();
			UiState u = rig.Ui(0);
			CHECK(u.msg == Msg::StandaloneRuns && u.greyed && u.owner == Who::Standalone && Is(u.version, "1.0.0"));
			CHECK(Is(u.text, "Best Movement 1.0.0 is running this section. Change it there."));
			rig.reg.SetVersion(0, "1.1.0");
			rig.movement.Tick();
			CHECK(Is(rig.Ui(0).text, "Best Movement 1.1.0 is running this section. Change it there."));
			rig.reg.SetVersion(0, "");
			rig.movement.Tick();
			CHECK(Is(rig.Ui(0).text, "Best Movement is running this section. Change it there."));

			rig.reg.SetVersion(1, "2.0.0");
			rig.reg.running[1]         = true;
			rig.rec[1].standaloneState = StandaloneState::Wants;
			rig.weapons.Tick();
			CHECK(Is(rig.Ui(1).text, "Best Weapons 2.0.0 is running this section. Change it there."));
		}
		{
			// Switched off, and not supported: normal section, with a note.
			for (const StandaloneState state : { StandaloneState::DisabledInSettings, StandaloneState::Unsupported })
			{
				Rig rig;
				rig.reg.running[0]         = true;
				rig.rec[0].standaloneState = state;
				rig.movement.Tick();
				const UiState u = rig.Ui(0);
				CHECK(u.owner == Who::BuiltIn && !u.greyed && u.subject == Side::Standalone);
				CHECK(state == StandaloneState::DisabledInSettings
						  ? u.msg == Msg::SwitchedOff && Is(u.text, "Best Movement is installed but switched off.")
						  : u.msg == Msg::Unsupported && Is(u.text, "Best Movement doesn't support this game version yet."));
				CHECK(rig.rec[0].owner == Owner::BuiltIn); // and BetterCheats took it
			}
		}
		{
			// Nobody else: normal, no text. The registry missing counts as no other copy.
			Rig rig;
			rig.reg.missing            = true;
			rig.reg.running[0]         = true;
			rig.rec[0].standaloneState = StandaloneState::Wants;
			rig.movement.Tick();
			const UiState u = rig.Ui(0);
			CHECK(u.owner == Who::BuiltIn && u.msg == Msg::None && !u.greyed && Is(u.text, "") && rig.rec[0].owner == Owner::BuiltIn);
		}
		{
			// BetterCheats switched off: nothing to take.
			Rig rig;
			rig.ops[0].enabled = false;
			rig.movement.Tick();
			CHECK(rig.log.entries.empty() && rig.Ui(0).owner == Who::Nobody);
		}
		{
			// Init clears the old-copy mark and sets the advert.
			Rig rig;
			rig.rec[0].oldBuiltInSeen       = true;
			rig.rec[0].builtInKnowsHandover = false;
			rig.movement.Init();
			CHECK(!rig.rec[0].oldBuiltInSeen && rig.rec[0].builtInKnowsHandover);
		}
		{
			// No shared block: the section acts as if no other copy existed.
			Log    log;
			Record dummy[kSections];
			log.recs = dummy;
			FakeOps         ops(0, log);
			FakeRegistry    reg;
			FakeWorld       world;
			SectionHandover alone({ 0, "Best Movement" }, ops, reg, world);
			alone.Init();
			alone.Tick();
			CHECK(log.entries.size() == 4);
		}
	}

	// ---- The runner equals the rules ---------------------------------------------------------

	// Every combination of record and facts: the game side sees the plan of DecideBuiltIn, the record ends
	// as the rules leave it, and the panel shows the decision.
	void ParitySweep()
	{
		int cases = 0;
		for (int owner = 0; owner < 3; ++owner)
			for (int state = 0; state < 5; ++state)
				for (int bits = 0; bits < 256; ++bits)
				{
					Record r;
					r.owner                = static_cast<Owner>(owner);
					r.standaloneState      = static_cast<StandaloneState>(state);
					r.ownerShutdownBegan   = (bits & 1) != 0;
					r.oldBuiltInSeen       = (bits & 2) != 0;
					r.builtInKnowsHandover = true;

					Rig rig;
					rig.rec[0]           = r;
					rig.reg.running[0]   = (bits & 4) != 0;
					rig.reg.missing      = (bits & 8) != 0;
					rig.reg.old[0]       = (bits & 16) != 0;
					rig.ops[0].enabled   = (bits & 32) != 0;
					rig.ops[0].supported = (bits & 64) != 0;
					rig.world.net        = (bits & 128) != 0 ? NetMode::Unknown : NetMode::Standalone;
					rig.world.character  = state % 2 == 0;
					rig.reg.SetVersion(0, "3.2.1");

					Facts f;
					f.self              = Side::BuiltIn;
					f.otherRunning      = rig.reg.running[0];
					f.registryMissing   = rig.reg.missing;
					f.oldBuiltInRunning = rig.reg.old[0];
					f.selfEnabled       = rig.ops[0].enabled;
					f.selfSupported     = rig.ops[0].supported;
					f.netMode           = rig.world.net;
					f.characterInWorld  = rig.world.character;
					const Decision d    = DecideBuiltIn(r, f);

					Record expected = r;
					if (d.setOldBuiltInSeen) NoteOldBuiltIn(expected);
					const std::vector<Step> plan = PlanFor(d, 0);
					RunPlan(plan, &expected, Side::BuiltIn, [](const Step&) {});

					rig.movement.Tick();
					CHECK(Seen(rig.log) == Expected(plan, 1));
					CHECK(SameRecord(rig.rec[0], expected));

					const UiState u = rig.Ui(0);
					CHECK(u.owner == d.who && u.msg == d.msg && u.subject == d.subject && u.greyed == IsGreyed(d.msg) && !u.failed);
					CHECK(std::strcmp(u.version, d.msg == Msg::StandaloneRuns ? "3.2.1" : "") == 0);
					CHECK((std::strlen(u.text) > 0) == (d.msg != Msg::None));
					++cases;
				}
		CHECK(cases == 3 * 5 * 256);
	}

	// ---- Load orders and a standalone that arrives during play -------------------------------

	void LoadOrders()
	{
		// BetterCheats first, the standalone joins during play, then leaves.
		Rig rig;
		for (int i = 0; i < 3; ++i)
			rig.TickAll();
		CHECK(rig.rec[0].owner == Owner::BuiltIn && rig.rec[1].owner == Owner::BuiltIn && rig.log.entries.size() == 8);

		rig.ClearLog();
		rig.reg.running[0] = true;
		rig.reg.SetVersion(0, "1.0.0");
		rig.rec[0].standaloneState = StandaloneState::Wants; // the standalone's own tick publishes it
		rig.TickAll();
		CHECK(rig.rec[0].owner == Owner::None && rig.rec[1].owner == Owner::BuiltIn);
		CHECK(Seen(rig.log) == Expected(ReleasePlan(0), 1));
		rig.rec[0].owner = Owner::Standalone; // it takes the section
		rig.ClearLog();
		for (int i = 0; i < 5; ++i)
			rig.TickAll();
		CHECK(rig.log.entries.empty() && rig.Ui(0).msg == Msg::StandaloneRuns && rig.Ui(1).msg == Msg::None);

		rig.rec[0].owner           = Owner::None; // it stops wanting the section: released
		rig.rec[0].standaloneState = StandaloneState::DisabledInSettings;
		rig.TickAll();
		CHECK(rig.rec[0].owner == Owner::BuiltIn && rig.Ui(0).msg == Msg::SwitchedOff);

		// The standalone first, then BetterCheats.
		Rig second;
		second.rec[0].owner           = Owner::Standalone;
		second.rec[0].standaloneState = StandaloneState::Wants;
		second.reg.running[0]         = true;
		second.reg.SetVersion(0, "1.0.0");
		for (int i = 0; i < 4; ++i)
			second.TickAll();
		CHECK(Seen(second.log) == Expected(TakePlan(1), 2)); // only the free section is taken
		CHECK(second.rec[0].owner == Owner::Standalone && second.Ui(0).msg == Msg::StandaloneRuns);

		// Both in the same tick: the standalone has priority.
		Rig both;
		both.reg.running[0] = true;
		both.reg.SetVersion(0, "1.0.0");
		both.rec[0].standaloneState = StandaloneState::Wants;
		both.TickAll();
		CHECK(both.rec[0].owner == Owner::None && Seen(both.log) == Expected(TakePlan(1), 2));

		// The standalone crashes while it owns the section, then is unloaded after it undid its changes.
		Rig crash;
		crash.rec[0].owner = Owner::Standalone;
		crash.TickAll();
		CHECK(crash.Ui(0).msg == Msg::Crashed && crash.rec[0].owner == Owner::Standalone);
		crash.rec[0].owner = Owner::None;
		crash.movement.Tick();
		CHECK(crash.rec[0].owner == Owner::BuiltIn && crash.Ui(0).msg == Msg::None);
	}

	// ---- Two sections ------------------------------------------------------------------------

	void SectionsAreIndependent()
	{
		Rig rig;
		rig.TickAll();
		rig.ClearLog();
		rig.ops[0].failKind = static_cast<int>(StepKind::UndoList);
		rig.reg.running[0]  = true;
		rig.reg.SetVersion(0, "1.0.0");
		rig.rec[0].standaloneState = StandaloneState::Wants;
		rig.TickAll();
		CHECK(rig.Section(0).Failed() && !rig.Section(1).Failed());
		CHECK(rig.Ui(0).failed && rig.Ui(0).msg == Msg::StandaloneRuns);
		CHECK(!rig.Ui(1).failed && rig.Ui(1).msg == Msg::None && rig.Ui(1).owner == Who::BuiltIn);
		CHECK(rig.rec[0].owner == Owner::BuiltIn && rig.rec[1].owner == Owner::BuiltIn);

		rig.ClearLog();
		rig.movement.OnNewSave();
		rig.weapons.OnNewSave();
		CHECK(rig.log.entries.size() == 5);
		for (const Entry& e : rig.log.entries)
			CHECK(e.section == 1);
	}

	// ---- The snapshot and the shared record -----------------------------------------------------

	void SnapshotAcrossThreads()
	{
		UiSnapshot        snapshot;
		std::atomic<bool> done{ false };
		std::atomic<int>  torn{ 0 };

		std::thread reader(
			[&]
			{
				UiState state;
				while (!done.load())
				{
					if (!snapshot.Load(state)) continue;
					// Every field of one stored state says the same number.
					const char c    = state.text[0];
					bool       same = state.version[0] == c;
					for (size_t i = 0; i < kTextCap - 1 && same; ++i)
						same = state.text[i] == c;
					for (size_t i = 0; i < kVersionCap - 1 && same; ++i)
						same = state.version[i] == c;
					if (!same || static_cast<int>(state.msg) != (c == 'a' ? 1 : c == 'b' ? 2 : 0)) torn.fetch_add(1);
				}
			});
		for (int i = 0; i < 20000; ++i)
		{
			UiState    s;
			const char c = i % 2 == 0 ? 'a' : 'b';
			s.msg        = c == 'a' ? Msg::ShutdownFailed : Msg::Crashed;
			std::memset(s.text, c, kTextCap - 1);
			std::memset(s.version, c, kVersionCap - 1);
			snapshot.Store(s);
		}
		done.store(true);
		reader.join();
		CHECK(torn.load() == 0);

		UiState last;
		CHECK(snapshot.Load(last) && last.text[0] == 'b' && last.msg == Msg::Crashed);
	}

	void RealSharedRecord()
	{
		SharedRecord shared;
		CHECK(shared.Open("RuntimeTest"));
		Rig rig;
		rig.ops[0].onUnmap = [&] { shared.Close(); };
		rig.movement.SetRecord(shared.Get());
		rig.movement.Init();
		rig.movement.Tick();
		CHECK(shared.Get()->owner == Owner::BuiltIn && shared.Get()->builtInKnowsHandover);

		SectionHandover* all[1] = { &rig.movement };
		CHECK(SectionHandover::ShutdownAll(all, 1, false));
		CHECK(!shared.IsOpen());

		SharedRecord again; // the next copy attaches to the same block and finds the section free
		CHECK(again.Open("RuntimeTest"));
		CHECK(again.Get()->owner == Owner::None && !again.Get()->ownerShutdownBegan && !again.Get()->builtInKnowsHandover);
	}
}

namespace
{
	// The dev log texts are built from values alone.
	void DevLogLines()
	{
		CHECK(RegistryText(true, false, "") == "registry=missing");
		CHECK(RegistryText(false, false, "1.0.0") == "registry=standalone-not-running");
		CHECK(RegistryText(false, true, "1.0.0") == "registry=standalone-running version=1.0.0");
		CHECK(RegistryText(false, true, "") == "registry=standalone-running version=?");

		const std::string running = RegistryText(false, true, "1.2.3");
		CHECK(TakeLine("Best Movement", RegistryText(false, false, "")) ==
		      "[dev] handover take: section=Best Movement registry=standalone-not-running");
		CHECK(ReleaseLine("Best Movement", ReleaseReason::StandaloneWants, running) ==
		      "[dev] handover release: section=Best Movement reason=standalone-wants registry=standalone-running version=1.2.3");
		CHECK(ReleaseLine("Best Weapons", ReleaseReason::DevSwitch, running).find("reason=dev-switch") != std::string::npos);
		CHECK(ReleaseLine("Best Weapons", ReleaseReason::SectionOff, running).find("reason=section-off") != std::string::npos);
		CHECK(ReleaseLine("Best Weapons", ReleaseReason::Shutdown, running).find("reason=shutdown") != std::string::npos);
		// A section that never ticked has no registry text: the line ends at the reason, no stray space.
		CHECK(ReleaseLine("Best Weapons", ReleaseReason::Shutdown, std::string()) ==
		      "[dev] handover release: section=Best Weapons reason=shutdown");

		// The registry text is built only for a changed answer: same answer twice is news once.
		{
			RegistryAnswer last;
			bool           seen = false;
			CHECK(RegistryNews(last, seen, false, true, "1.2.3"));
			CHECK(!RegistryNews(last, seen, false, true, "1.2.3"));
			CHECK(RegistryNews(last, seen, false, true, "1.2.4"));
			CHECK(RegistryNews(last, seen, false, false, "1.2.4"));
			CHECK(!RegistryNews(last, seen, false, false, "9.9.9")); // the version counts only while running
			CHECK(RegistryNews(last, seen, true, false, ""));
			CHECK(!RegistryNews(last, seen, true, true, "1.0.0")); // missing wins over running
			CHECK(RegistryNews(last, seen, false, true, ""));
			CHECK(!RegistryNews(last, seen, false, true, nullptr));
		}

		CHECK(RegistryLine("Best Weapons", "registry=missing") == "[dev] handover registry: section=Best Weapons registry=missing");

		CHECK(UndoLine(UndoLogKind::Commit, "MoveSpeed", 1.0f, 1.5f) == "[dev] undo commit: row=MoveSpeed before=1.0000 after=1.5000");
		CHECK(UndoLine(UndoLogKind::Restore, "MaxEnergy", 460.0f, 230.0f) ==
		      "[dev] undo restore: row=MaxEnergy before=460.0000 after=230.0000");
		CHECK(UndoLine(UndoLogKind::Left, "MoveSpeed", 2.0f, 2.0f) == "[dev] undo left: row=MoveSpeed before=2.0000 after=2.0000");

		// The worst case: two values at the float limit print in full, nothing cut.
		CHECK(
			UndoLine(UndoLogKind::Commit, "Row", std::numeric_limits<float>::max(), -std::numeric_limits<float>::max()) ==
			"[dev] undo commit: row=Row before=340282346638528859811704183484516925440.0000 after=-340282346638528859811704183484516925440.0000");

		// A commit is news unless the same value is written again over an entry that has it.
		CHECK(CommitIsNews(Prepared::Created, false));
		CHECK(CommitIsNews(Prepared::Rebased, true));
		CHECK(CommitIsNews(Prepared::Updated, false));
		CHECK(!CommitIsNews(Prepared::Updated, true));
		CHECK(!CommitIsNews(Prepared::Gone, false));
	}
}

int RunHandoverRuntimeTest()
{
	DevLogLines();
	MsgTable();
	TakeOrder();
	ReleaseOrder();
	SectionOffWhileHandedOver();
	NewSaveAndCharacter();
	OwnsFollowsTheRecord();
	ShutdownOrder();
	ShutdownNotOwned();
	ShutdownClosing();
	ShutdownFailsAtEachStep();
	FailedStepStopsTheSection();
	PageShowsValuesOnlyWhileOwned();
	UiRows();
	ParitySweep();
	LoadOrders();
	SectionsAreIndependent();
	SnapshotAcrossThreads();
	RealSharedRecord();

	if (g_failed == 0) std::printf("all checks passed\n");
	return g_failed == 0 ? 0 : 1;
}
