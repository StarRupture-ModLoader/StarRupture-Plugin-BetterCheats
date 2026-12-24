#pragma once

#include "import_files.h"
#include "plugin_log.h"
#include "plugin_presets.h"
#include "session_store.h"

#include <cstdint>
#include <filesystem>
#include <string>

// The setup Movement and Weapons share: where the session store and the import write their log
// lines, how a module follows the host to the session it has loaded, and what Init does with its
// own store and presets. No game types; the host and the import functions come in as parameters.
namespace BetterCheats::ModuleSetup
{
	// The log sink a SessionStore is given.
	inline void LogStoreLine(SessionStore::LogLevel level, const char* message)
	{
		switch (level)
		{
			case SessionStore::LogLevel::Debug: LOG_DEBUG("%s", message); break;
			case SessionStore::LogLevel::Info: LOG_INFO("%s", message); break;
			case SessionStore::LogLevel::Warn: LOG_WARN("%s", message); break;
		}
	}

	// The log sink the one-time imports are given.
	inline void LogImport(const std::string& line)
	{
		LOG_INFO("%s", line.c_str());
	}

	// Game thread. Follows the host to the session it has loaded: the first time a named
	// session is seen, what the host's files hold for it is copied across once. `importSession`
	// is the module's ImportSession (legacy folder, own store, log sink).
	template <class Host, class ImportSessionFn>
	void SyncSession(Host& host, SessionStore& store, uint32_t& syncedGeneration, ImportSessionFn importSession)
	{
		const uint32_t generation = host.SessionGeneration();
		if (generation == 0 || generation == syncedGeneration) return;

		const std::string name = host.SessionName();
		if (!store.IsLoaded() || store.GetSessionName() != name)
		{
			store.Reload(name);
			if (!name.empty()) importSession(host.Legacy().sessionDir, store, &LogImport);
		}
		syncedGeneration = generation;
	}

	// Init: opens the module's store, imports the host's saved presets into
	// <Plugins>\config\<presetsFileName> once, then loads that file into `presets`.
	// `Paths` is the module's GlobalPaths; `importPresets` is its ImportPresets.
	template <class Paths, class Host, class ImportPresetsFn>
	void InitStore(Host& host, SessionStore& store, PluginPresets::Store& presets, const char* presetsFileName,
	               ImportPresetsFn importPresets)
	{
		store.SetLogger(&LogStoreLine);
		store.Initialize();
		{
			const std::filesystem::path ownDir(store.GetDirectory());

			Paths paths;
			paths.markerFile    = (ownDir / "imported.marker").string();
			paths.legacyPresets = host.Legacy().presetsFile;
			paths.ownPresets    = (ownDir.parent_path() / "config" / presetsFileName).string();
			importPresets(paths, &LogImport);
			presets.LoadFile(paths.ownPresets.c_str());
		}
	}
}
