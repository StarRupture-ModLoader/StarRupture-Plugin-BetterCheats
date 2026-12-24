#pragma once

#include "session_store.h"

#include <functional>
#include <string>
#include <vector>

namespace BetterCheats::MovementImport
{
	// Receives one line of text per event worth a log entry.
	using LogFn = std::function<void(const std::string&)>;

	enum class Result
	{
		NothingToImport, // no file to read from, or it could not be opened (retried next start); nothing was written
		Imported,        // the values were copied and the import is marked done
		Damaged,         // the file or every preset in it was unusable; nothing was copied, the import is marked done
		AlreadyDone,     // an earlier start finished this import; nothing was touched
	};

	// Movement used to keep its values in the host's files. These functions copy
	// them once into Movement's own. The host's files are only ever opened for
	// reading: they are never written, moved or deleted, so a player who goes back
	// to the older plugin finds everything as it was.

	// Copies the "playerMovement" values of <legacyDir>\<session>.json into `own`,
	// which must be loaded for the same named session. A value `own` already has
	// stays. The marker "playerMovement.imported" in `own` ends the import for
	// that session. A file with a newer format number is read like any other.
	Result ImportSession(const std::string& legacyDir, SessionStore& own, const LogFn& log);

	// The three files the presets import works with.
	struct GlobalPaths
	{
		std::string markerFile;    // <Movement folder>\imported.marker
		std::string legacyPresets; // the host's presets file
		std::string ownPresets;    // the file Movement keeps its presets in
	};

	// Copies every "[Movement:<name>]" section of the host's presets file into
	// Movement's own file, once. Each section is judged on its own: one with a bad
	// line is skipped, the rest are copied. A skipped preset is logged by name and
	// its name is added to `skipped` when that is given. Result::Damaged means every
	// section was bad, so nothing was copied; the import is marked done either way.
	// Sections of other groups are not copied and are not checked. Does nothing when
	// Movement's own file already exists.
	Result ImportPresets(const GlobalPaths& paths, const LogFn& log, std::vector<std::string>* skipped = nullptr);
}
