#pragma once

#include "json.hpp"

#include <chrono>
#include <cstdint>
#include <mutex>
#include <string>

namespace BetterCheats
{
	// Per-session settings kept in <Plugins>\<Folder>\<SessionName>.json.
	//
	// The folder name is the constructor argument; it never comes from the plugin
	// name, so the same code serves any number of stores. The file holds one JSON
	// object. A "format" number is written next to the values; a file with a
	// higher number than this build knows is still read, but is never written back.
	class SessionStore
	{
	public:
		enum class LogLevel
		{
			Debug,
			Info,
			Warn
		};

		// Receives the store's log lines. Optional; without it the store is silent.
		using LogFn = void (*)(LogLevel level, const char* message);

		// The format number this build writes.
		static constexpr int kFormat = 1;

		// What a panel shows while NewerFormat() is true.
		static constexpr const char* kNewerFormatText = "Settings were saved by a newer version. Changes here won't be kept.";

		explicit SessionStore(std::string folderName);

		SessionStore(const SessionStore&)            = delete;
		SessionStore& operator=(const SessionStore&) = delete;

		void SetLogger(LogFn log);

		// Resolves the folder (<Plugins>\<Folder>\, created if missing). The
		// first form uses the directory of the plugin DLL; the second a given
		// base directory.
		void Initialize();
		void Initialize(const std::string& baseDir);

		// The file name a session is kept under (sanitized, with ".json"), so a caller
		// that reads another store's folder finds the same file this class would write.
		static std::string FileNameFor(const std::string& sessionName);

		// Where the folder is; empty before Initialize().
		std::string GetDirectory() const;

		// Force-commits what is pending, then drops the session.
		void Shutdown();

		// Switches to an empty config that is never written to disk: every key
		// reads as its default, and Set() holds values in memory only.
		// Force-commits the outgoing session first.
		void StartUnsaved();

		// Loads <Folder>\<sessionName>.json (a missing or damaged file starts
		// empty). Force-commits what the previous session left dirty first.
		// With an empty name it runs unsaved; an unsaved session that is already
		// running keeps what was staged in it.
		void Reload(const std::string& sessionName) { Reload(sessionName, true); }

		// Reads the current session's file again, so what another copy of this module wrote
		// since the last load is what Get() returns. What is staged and not yet written is dropped,
		// not written: the copy that wrote the file last is the one the file belongs to. An unnamed
		// session keeps what it holds; nothing loaded stays unloaded.
		void ReloadFromDisk();

		// True once Reload() or StartUnsaved() has made a config available.
		bool IsLoaded() const;

		// Bumped by every load; 0 while nothing is loaded.
		uint32_t Generation() const;

		std::string GetSessionName() const;

		// True when the loaded file came from a newer format: it is read, never written.
		bool NewerFormat() const;

		// Reads the value at a dot-separated path (e.g. "playerAttributes.maxHealth").
		// Returns defaultValue if nothing is loaded or the path does not exist.
		nlohmann::json Get(const std::string& path, const nlohmann::json& defaultValue) const;

		// Writes the value at a dot-separated path, in memory only. No-op when
		// the value already matches or nothing is loaded. Safe from any thread.
		void Set(const std::string& path, const nlohmann::json& value);

		// Drops the value at a dot-separated path, in memory only.
		void Remove(const std::string& path);

		// Persists pending edits atomically (temp file, then replace). Debounced
		// to about one write a second, so call it every tick; force=true writes
		// at once (shutdown, session switch). Does nothing for an unnamed
		// session or a file of a newer format. Plain file I/O only, safe from
		// any thread. True when everything staged is on disk: written by this call, or
		// nothing waiting on a loaded named session. False for a debounced call, a failed
		// write, an unnamed session or a file of a newer format that has something staged.
		bool Commit(bool force = false);

	private:
		void Reload(const std::string& sessionName, bool commitFirst);

		using Clock = std::chrono::steady_clock;

		std::string GetConfigPathLocked() const;
		void        Log(LogLevel level, const char* format, ...) const;
		bool        CommitLocked(bool force);
		void        StartUnsavedLocked();

		const std::string m_folderName;
		LogFn             m_log = nullptr;

		mutable std::mutex m_mutex;
		std::string        m_configDir;
		std::string        m_sessionName;
		nlohmann::json     m_data       = nlohmann::json::object();
		bool               m_loaded     = false;
		bool               m_dirty      = false;
		bool               m_newerFmt   = false;
		uint32_t           m_generation = 0;
		Clock::time_point  m_lastCommit{};
	};
}
