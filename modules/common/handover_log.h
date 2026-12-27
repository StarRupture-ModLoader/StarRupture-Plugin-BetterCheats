#pragma once

#include "handover_pure.h"

#include <cstdio>
#include <cstring>
#include <string>

// The texts of the dev log lines for the handover and the undo list: values in, one line out.
// Nothing here touches the game or the log; the callers print the line, and only in dev builds
// (BETTERCHEATS_DEV_LOGS), so a release build never builds one.
namespace BetterCheats::Handover
{
	// What the loader's registry said about the standalone copy of a section's mod.
	inline std::string RegistryText(bool missing, bool running, const char* version)
	{
		if (missing) return "registry=missing";
		if (!running) return "registry=standalone-not-running";
		return std::string("registry=standalone-running version=") + (version && version[0] ? version : "?");
	}

	// The raw answer the registry text is built from. Compared tick to tick, so the text is built
	// only when the answer changed. The version counts only while the standalone is running.
	struct RegistryAnswer
	{
		bool missing              = false;
		bool running              = false;
		char version[kVersionCap] = {};
	};

	// True when this answer differs from the last one seen (the first always does); `last` then
	// holds it. `seen` tells whether `last` holds an answer yet.
	inline bool RegistryNews(RegistryAnswer& last, bool& seen, bool missing, bool running, const char* version)
	{
		RegistryAnswer now;
		now.missing = missing;
		now.running = running && !missing;
		if (now.running && version) std::snprintf(now.version, sizeof(now.version), "%s", version);
		if (seen && last.missing == now.missing && last.running == now.running && std::strcmp(last.version, now.version) == 0) return false;
		last = now;
		seen = true;
		return true;
	}

	// BetterCheats took the section: `registry` is the answer that led to it.
	inline std::string TakeLine(const char* section, const std::string& registry)
	{
		return std::string("[dev] handover take: section=") + section + " " + registry;
	}

	inline std::string ReleaseLine(const char* section, ReleaseReason reason, const std::string& registry)
	{
		// A section that never ticked has no registry answer yet: the line ends at the reason.
		return std::string("[dev] handover release: section=") + section + " reason=" + ReleaseReasonKey(reason) +
		       (registry.empty() ? std::string() : " " + registry);
	}

	// Printed only when the answer differs from the last one printed.
	inline std::string RegistryLine(const char* section, const std::string& registry)
	{
		return std::string("[dev] handover registry: section=") + section + " " + registry;
	}

	enum class UndoLogKind : uint8_t
	{
		Commit,  // an entry was made or updated, then the game value written
		Restore, // the live value was one we wrote: stock put back
		Left,    // the game changed the value since: left alone
	};

	// One row of the undo list: the value before and after the step. A row is one line, however
	// many slots of the game hold it.
	inline std::string UndoLine(UndoLogKind kind, const std::string& row, float before, float after)
	{
		const char* const names[] = { "commit", "restore", "left" };
		char              values[112]; // " before=" (8) + " after=" (7) + two %.4f of at most 45 characters (-FLT_MAX) + the end = 106
		std::snprintf(values, sizeof(values), " before=%.4f after=%.4f", static_cast<double>(before), static_cast<double>(after));
		return std::string("[dev] undo ") + names[static_cast<int>(kind)] + ": row=" + row + values;
	}

	// The one-time import of the old plugin's file for a session: skipped because the record or the
	// module file's own flag says it ran (`reason` = record or flag), or run.
	inline std::string ImportSkipLine(const char* section, const std::string& session, const char* reason)
	{
		return std::string("[dev] old file import skipped: section=") + section + " session=" + session + " reason=" + reason;
	}

	inline std::string ImportRunLine(const char* section, const std::string& session)
	{
		return std::string("[dev] old file import: section=") + section + " session=" + session;
	}

	// A commit is news when the entry is new, the game changed under it, or the value is a new one.
	// The same value written again over an entry that has it (a game that puts the value back each
	// frame) is not printed again.
	inline bool CommitIsNews(Prepared prepared, bool valueWasKnown)
	{
		if (prepared == Prepared::Gone) return false;
		return prepared != Prepared::Updated || !valueWasKnown;
	}
}
