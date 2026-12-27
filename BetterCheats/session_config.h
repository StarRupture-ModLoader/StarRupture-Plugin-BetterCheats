#pragma once

#include "session_store.h"

#include <cstdint>
#include <string>

namespace BetterCheats::SessionConfig
{
	// BetterCheats keeps one SessionStore, in the folder "BetterCheats". The
	// functions below forward to it; the rest of the plugin reads and writes its
	// session values through them.
	SessionStore& Store();

	// Resolves the plugin's config folder (<Plugins>\BetterCheats\, created if
	// missing). Call once during PluginInit.
	void Initialize();
	void Shutdown();

	// See SessionStore::StartUnsaved.
	void StartUnsaved();

	// Resolves the active save's session name from UCrSaveSubsystem and loads
	// that session (SessionStore::Reload). Must run on the game thread (e.g.
	// from OnExperienceLoadComplete). With no session name it runs unsaved.
	// `isMainWorld` is whether the gameplay world is the one running. The main
	// menu world fires the same event, and the game instance still holds the
	// previous world's name there, so nothing is read or loaded for it.
	// Returns whether the saved config may now be applied (see ShouldApplySessionConfig).
	bool Reload(bool isMainWorld);

	bool        IsLoaded();
	uint32_t    Generation();
	std::string GetSessionName();

	nlohmann::json Get(const std::string& path, const nlohmann::json& defaultValue);
	void           Set(const std::string& path, const nlohmann::json& value);
	void           Remove(const std::string& path);
	void           Commit(bool force = false);
}
