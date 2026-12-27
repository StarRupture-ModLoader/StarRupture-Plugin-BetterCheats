#include "session_store.h"

#define WIN32_LEAN_AND_MEAN
#include <Windows.h>

#include <cstdarg>
#include <cstdio>
#include <stdexcept>
#include <filesystem>
#include <fstream>

namespace BetterCheats
{
	namespace
	{
		// Coalesces a burst of Set() calls (a dragged slider firing every
		// render frame) into one disk write per window instead of one per call.
		// Long enough to matter, short enough that a crash right after an edit
		// loses at most this much.
		constexpr std::chrono::milliseconds kCommitDebounce{ 1000 };

		constexpr const char* kFormatKey = "format";

		// The plugin DLL's own directory. Resolved via the address of this
		// function rather than a stored DllMain HMODULE.
		std::string GetModuleDirectory()
		{
			HMODULE module = nullptr;
			GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
			                   reinterpret_cast<LPCSTR>(&GetModuleDirectory), &module);

			char path[MAX_PATH] = {};
			GetModuleFileNameA(module, path, MAX_PATH);

			return std::filesystem::path(path).parent_path().string();
		}

		// Replaces filesystem-unsafe characters so a session name can be used
		// directly as a file name.
		std::string SanitizeFileName(const std::string& name)
		{
			std::string result = name;
			for (char& c : result)
			{
				switch (c)
				{
					case '<':
					case '>':
					case ':':
					case '"':
					case '/':
					case '\\':
					case '|':
					case '?':
					case '*': c = '_'; break;
					default: break;
				}
			}
			return result.empty() ? "Default" : result;
		}

		// Splits a dot-separated path into an RFC 6901 JSON pointer.
		nlohmann::json::json_pointer ToJsonPointer(const std::string& path)
		{
			std::string pointer;
			pointer.reserve(path.size() + 1);

			for (char c : path)
				pointer += (c == '.') ? '/' : c;

			return nlohmann::json::json_pointer("/" + pointer);
		}
	}

	SessionStore::SessionStore(std::string folderName) : m_folderName(std::move(folderName)) {}

	void SessionStore::SetLogger(LogFn log)
	{
		m_log = log;
	}

	void SessionStore::Log(LogLevel level, const char* format, ...) const
	{
		if (!m_log) return;

		char    buffer[1024];
		va_list args;
		va_start(args, format);
		vsnprintf(buffer, sizeof(buffer), format, args);
		va_end(args);
		m_log(level, buffer);
	}

	void SessionStore::Initialize()
	{
		Initialize(GetModuleDirectory());
	}

	void SessionStore::Initialize(const std::string& baseDir)
	{
		std::lock_guard<std::mutex> lock(m_mutex);
		m_configDir = baseDir + "\\" + m_folderName;

		std::error_code ec;
		std::filesystem::create_directories(m_configDir, ec);
		if (ec)
			Log(LogLevel::Warn, "SessionStore: failed to create config directory '%s': %s", m_configDir.c_str(), ec.message().c_str());
		else
			Log(LogLevel::Debug, "SessionStore: config directory ready '%s'.", m_configDir.c_str());
	}

	std::string SessionStore::GetDirectory() const
	{
		std::lock_guard<std::mutex> lock(m_mutex);
		return m_configDir;
	}

	std::string SessionStore::FileNameFor(const std::string& sessionName)
	{
		return SanitizeFileName(sessionName) + ".json";
	}

	std::string SessionStore::GetConfigPathLocked() const
	{
		return m_configDir + "\\" + FileNameFor(m_sessionName);
	}

	void SessionStore::Shutdown()
	{
		// Force: the last chance to write what was staged since the last
		// debounced commit.
		Commit(true);

		std::lock_guard<std::mutex> lock(m_mutex);
		Log(LogLevel::Debug, "SessionStore: shutting down, discarding session '%s'.", m_sessionName.c_str());
		m_data = nlohmann::json::object();
		m_sessionName.clear();
		m_loaded   = false;
		m_dirty    = false;
		m_newerFmt = false;
	}

	void SessionStore::StartUnsavedLocked()
	{
		m_sessionName.clear();
		m_data     = nlohmann::json::object();
		m_dirty    = false;
		m_newerFmt = false;
		m_loaded   = true;
		++m_generation;
	}

	void SessionStore::StartUnsaved()
	{
		Commit(true);

		std::lock_guard<std::mutex> lock(m_mutex);
		StartUnsavedLocked();
	}

	void SessionStore::Reload(const std::string& sessionName, bool commitFirst)
	{
		// Flush whatever the outgoing session left dirty before switching;
		// otherwise the reset below drops an edit still waiting out the debounce.
		if (commitFirst) Commit(true);

		if (sessionName.empty())
		{
			Log(LogLevel::Info, "SessionStore: no session name, settings are not saved until a named session loads.");
			// An unsaved config that is already running keeps what was staged in it.
			bool unsaved = false;
			{
				std::lock_guard<std::mutex> lock(m_mutex);
				unsaved = m_loaded && m_sessionName.empty();
			}
			if (!unsaved) StartUnsaved();
			return;
		}

		std::lock_guard<std::mutex> lock(m_mutex);

		m_sessionName = sessionName;
		m_data        = nlohmann::json::object();
		m_dirty       = false;
		m_newerFmt    = false;

		const std::string configPath = GetConfigPathLocked();
		Log(LogLevel::Debug, "SessionStore: reading config file '%s'.", configPath.c_str());

		// A leftover temp file from a Commit() killed mid-write never affects
		// this read, but clear it so it does not sit there forever.
		std::error_code staleEc;
		std::filesystem::remove(configPath + ".tmp", staleEc);

		bool          fileRead = false;
		std::ifstream file(configPath);
		if (file.is_open())
		{
			try
			{
				nlohmann::json parsed;
				file >> parsed;
				if (!parsed.is_object()) throw std::runtime_error("not an object");

				const auto format = parsed.find(kFormatKey);
				if (format != parsed.end())
				{
					if (format->is_number_integer() && format->get<int>() > kFormat) m_newerFmt = true;
					parsed.erase(format);
				}
				m_data   = std::move(parsed);
				fileRead = true;
				Log(LogLevel::Debug, "SessionStore: parsed config file '%s'.", configPath.c_str());
				if (m_newerFmt)
					Log(LogLevel::Warn, "SessionStore: '%s' is from a newer version; it is read but not written.", configPath.c_str());
			}
			catch (...)
			{
				Log(LogLevel::Warn, "SessionStore: failed to parse '%s', starting with an empty config.", configPath.c_str());
				m_data = nlohmann::json::object();
			}
		}
		else
		{
			Log(LogLevel::Debug, "SessionStore: no existing config file at '%s', starting with an empty config.", configPath.c_str());
		}

		m_loaded = true;
		++m_generation;
		if (fileRead)
			Log(LogLevel::Info, "SessionStore: loaded session '%s' (%s).", m_sessionName.c_str(), configPath.c_str());
		else
			Log(LogLevel::Info, "SessionStore: no usable file for session '%s', a new session starts (%s).", m_sessionName.c_str(),
			    configPath.c_str());
	}

	void SessionStore::ReloadFromDisk()
	{
		const std::string name = GetSessionName();
		if (!IsLoaded() || name.empty()) return;
		Reload(name, false);
	}

	bool SessionStore::IsLoaded() const
	{
		std::lock_guard<std::mutex> lock(m_mutex);
		return m_loaded;
	}

	uint32_t SessionStore::Generation() const
	{
		std::lock_guard<std::mutex> lock(m_mutex);
		return m_loaded ? m_generation : 0;
	}

	std::string SessionStore::GetSessionName() const
	{
		std::lock_guard<std::mutex> lock(m_mutex);
		return m_sessionName;
	}

	bool SessionStore::NewerFormat() const
	{
		std::lock_guard<std::mutex> lock(m_mutex);
		return m_newerFmt;
	}

	nlohmann::json SessionStore::Get(const std::string& path, const nlohmann::json& defaultValue) const
	{
		std::lock_guard<std::mutex> lock(m_mutex);
		if (!m_loaded) return defaultValue;

		const auto pointer = ToJsonPointer(path);
		if (!m_data.contains(pointer)) return defaultValue;

		return m_data.at(pointer);
	}

	void SessionStore::Set(const std::string& path, const nlohmann::json& value)
	{
		std::lock_guard<std::mutex> lock(m_mutex);
		if (!m_loaded) return;

		const auto pointer = ToJsonPointer(path);
		// Same value already staged or committed: nothing changed, so nothing
		// to write. A caller re-asserting a value it did not change must never
		// mark the config dirty on its own.
		if (m_data.contains(pointer) && m_data.at(pointer) == value) return;

		m_data[pointer] = value;
		m_dirty         = true;
	}

	void SessionStore::Remove(const std::string& path)
	{
		std::lock_guard<std::mutex> lock(m_mutex);
		if (!m_loaded) return;

		const auto pointer = ToJsonPointer(path);
		if (!m_data.contains(pointer)) return;

		m_data[pointer.parent_pointer()].erase(pointer.back());
		m_dirty = true;
	}

	bool SessionStore::Commit(bool force)
	{
		std::lock_guard<std::mutex> lock(m_mutex);
		return CommitLocked(force);
	}

	bool SessionStore::CommitLocked(bool force)
	{
		if (!m_loaded || m_sessionName.empty()) return false;
		if (!m_dirty) return true;
		if (m_newerFmt) return false;

		if (!force)
		{
			const Clock::time_point now = Clock::now();
			if (m_lastCommit != Clock::time_point{} && now - m_lastCommit < kCommitDebounce)
				return false; // still dirty: the next tick (or a forced flush) will catch it
		}

		const std::string configPath = GetConfigPathLocked();
		const std::string tempPath   = configPath + ".tmp";

		nlohmann::json out = m_data;
		out[kFormatKey]    = kFormat;

		std::ofstream file(tempPath, std::ios::trunc);
		if (!file.is_open())
		{
			Log(LogLevel::Warn, "SessionStore: Commit failed to open temp file '%s'.", tempPath.c_str());
			return false; // stays dirty, tries again next time
		}

		file << out.dump(2);
		file.close();
		if (file.fail())
		{
			Log(LogLevel::Warn, "SessionStore: Commit failed writing temp file '%s'.", tempPath.c_str());
			return false;
		}

		// Atomic on the same volume (tempPath and configPath share a
		// directory). std::filesystem::rename replaces an existing target per
		// the standard, so a crash never leaves neither file behind.
		std::error_code ec;
		std::filesystem::rename(tempPath, configPath, ec);
		if (ec)
		{
			Log(LogLevel::Warn, "SessionStore: Commit replacing '%s' failed: %s", configPath.c_str(), ec.message().c_str());
			return false; // stays dirty, tries again next time
		}

		m_dirty      = false;
		m_lastCommit = Clock::now();
		Log(LogLevel::Debug, "SessionStore: committed '%s'.", configPath.c_str());
		return true;
	}
}
