#pragma once

#include "import_files.h"
#include "session_store.h"

#include <filesystem>
#include <string>
#include <system_error>

// The record that a module has imported the old plugin's file for a session. It sits next to
// the module's own session files, in its own folder, so the import does not depend on the
// module file alone: a session whose module file was once in use never imports the old file
// again, also after that file was lost or broken. Plain file I/O, no game code.
namespace BetterCheats::ImportRecord
{
	namespace fs = std::filesystem;

	inline constexpr const char* kFolder    = "import-records";
	inline constexpr const char* kExtension = ".done";

	// <dir>\import-records\<session file name without .json>.done
	inline fs::path PathFor(const fs::path& dir, const std::string& session)
	{
		fs::path stem = fs::path(SessionStore::FileNameFor(session)).stem();
		stem += kExtension;
		return dir / kFolder / stem;
	}

	inline bool Present(const fs::path& path)
	{
		std::error_code ec;
		return fs::exists(path, ec);
	}

	// Written whole to a temp file, then renamed: a crash leaves the record or nothing.
	inline bool Make(const fs::path& path)
	{
		return ImportFiles::WriteFileAtomic(path, "{\"format\":1}");
	}

	enum class Gate
	{
		Run,        // nothing says the import ran: read the old file
		SkipRecord, // the record says it ran
		SkipFlag,   // only the module file's own flag says it ran: the record is still to be made
	};

	// The record wins over the flag: a module file that was lost or broken has no flag, but the
	// record still says the import ran.
	inline Gate Decide(bool recordPresent, bool flagSet)
	{
		if (recordPresent) return Gate::SkipRecord;
		return flagSet ? Gate::SkipFlag : Gate::Run;
	}

	// Makes the record once the module file holds the imported values. The record is written only
	// after the store's commit reports everything on disk: a failed commit leaves no record, so
	// the next start imports again instead of losing the values.
	inline bool Seal(SessionStore& own, const ImportFiles::LogFn& log)
	{
		if (!own.Commit(true)) return false;
		if (Make(PathFor(own.GetDirectory(), own.GetSessionName()))) return true;
		ImportFiles::Say(log,
		                 "Could not write the import record of session '" + own.GetSessionName() + "'; will try again on the next start.");
		return false;
	}
}
