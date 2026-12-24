// Checks modules/common/handover_pure.h without the game: the handover decisions, the ownership
// steps, the undo list and the saved pairs.
//   Built and run by tools\Build.ps1 as part of BetterCheatsTests.vcxproj.

#include "../modules/common/handover_pure.h"

#include <cstdio>
#include <algorithm>
#include <cstring>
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

int RunHandoverPureTest()
{
	ReadingRows();
	RecordZero();
	BuiltInRows();
	StandaloneRows();
	OldBuiltIn();
	NetModes();
	DecisionSweep();

	if (g_failed == 0) std::printf("all checks passed\n");
	return g_failed == 0 ? 0 : 1;
}
