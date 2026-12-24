#pragma once

#include "import_files.h"
#include "session_store.h"

#include <string>
#include <vector>

namespace BetterCheats::WeaponsImport
{
	using LogFn = ImportFiles::LogFn;

	enum class Result
	{
		NothingToImport, // no file to read from, or it could not be opened (retried next start); nothing was written
		Imported,        // the values were copied and the import is marked done
		Damaged,         // the file or every preset in it was unusable; nothing was copied, the import is marked done
		AlreadyDone,     // an earlier start finished this import; nothing was touched
	};

	// Weapons used to keep its values in the host's files. These functions copy
	// them once into Weapons' own. The host's files are only ever opened for
	// reading: they are never written, moved or deleted, so a player who goes back
	// to the older plugin finds everything as it was.

	// Copies the "playerWeapons" values of <legacyDir>\<session>.json into `own`,
	// which must be loaded for the same named session. The values are nested (a
	// profile's rows sit under "w", the compose state under "compose"), so they are
	// merged leaf by leaf: a value `own` already has stays, the rest is added. The
	// marker "playerWeapons.imported" in `own` ends the import for that session. A
	// file with a newer format number is read like any other.
	Result ImportSession(const std::string& legacyDir, SessionStore& own, const LogFn& log);

	// The three files the presets import works with.
	struct GlobalPaths
	{
		std::string markerFile;    // <Weapons folder>\imported.marker
		std::string legacyPresets; // the host's presets file
		std::string ownPresets;    // the file Weapons keeps its presets in
	};

	// Copies every "[Weapon.<profile>:<name>]" section of the host's presets file
	// into Weapons' own file, once. Each section is judged on its own: one with a bad
	// line is skipped, the rest are copied. A skipped preset is logged by name and
	// its name is added to `skipped` when that is given. Result::Damaged means every
	// section was bad, so nothing was copied; the import is marked done either way.
	// Sections of other groups are not copied and are not checked. Does nothing when
	// Weapons' own file already exists.
	Result ImportPresets(const GlobalPaths& paths, const LogFn& log, std::vector<std::string>* skipped = nullptr);
}
