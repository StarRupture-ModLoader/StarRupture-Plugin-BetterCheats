#include "movement_import.h"
#include "plugin_presets.h"

#include <cstring>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <sstream>
#include <system_error>

namespace BetterCheats::MovementImport
{
	namespace
	{
		namespace fs = std::filesystem;

		constexpr const char* kSessionKey    = "playerMovement";
		constexpr const char* kSessionMarker = "playerMovement.imported";
		constexpr const char* kPresetsGroup  = "Movement";
		constexpr const char* kPresetsMarker = "presets";

		void Say(const LogFn& log, const std::string& line)
		{
			if (log) log(line);
		}

		bool ReadFile(const fs::path& path, std::string& out)
		{
			std::ifstream file(path, std::ios::binary);
			if (!file.is_open()) return false;
			out.assign(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
			return !file.bad();
		}

		bool WriteTemp(const fs::path& temp, const std::string& content)
		{
			std::error_code ec;
			if (temp.has_parent_path()) fs::create_directories(temp.parent_path(), ec);

			std::ofstream file(temp, std::ios::binary | std::ios::trunc);
			if (!file.is_open()) return false;
			file << content;
			file.flush();
			return file.good();
		}

		// Temp file first, then a rename, so a failed write leaves the old file in place.
		bool WriteFileAtomic(const fs::path& path, const std::string& content)
		{
			const fs::path  temp = path.string() + ".tmp";
			std::error_code ec;
			if (!WriteTemp(temp, content))
			{
				fs::remove(temp, ec);
				return false;
			}
			fs::rename(temp, path, ec);
			if (ec) fs::remove(temp, ec);
			return !ec;
		}

		// The marker file is one JSON object. Any key already in it is kept.
		enum class MarkerState
		{
			Missing,
			PresetsDone,
			PresetsOpen,
			Unreadable, // exists, but cannot be told apart from a player's own file: leave it alone
		};

		MarkerState ReadMarker(const fs::path& path, nlohmann::json& content)
		{
			std::error_code ec;
			if (!fs::exists(path, ec)) return MarkerState::Missing;

			std::string text;
			if (!ReadFile(path, text)) return MarkerState::Unreadable;

			content = nlohmann::json::parse(text, nullptr, false);
			if (content.is_discarded() || !content.is_object()) return MarkerState::Unreadable;

			const auto done = content.find(kPresetsMarker);
			return (done != content.end() && done->is_boolean() && done->get<bool>()) ? MarkerState::PresetsDone : MarkerState::PresetsOpen;
		}

		bool WritePresetsMarker(const fs::path& path, nlohmann::json content)
		{
			if (!content.is_object()) content = nlohmann::json::object();
			content["format"]       = 1;
			content[kPresetsMarker] = true;
			return WriteFileAtomic(path, content.dump(2) + "\n");
		}

		// The key=value lines of every [Movement:<name>] section, header included,
		// CRLF line ends. Nothing for a file with no such section.
		std::string MovementSections(const std::string& text)
		{
			std::string out;
			bool        inGroup = false;

			std::istringstream lines(text);
			std::string        line;
			while (std::getline(lines, line))
			{
				while (!line.empty() && (line.back() == '\r' || line.back() == '\n'))
					line.pop_back();

				const size_t start = line.find_first_not_of(" \t");
				if (start == std::string::npos) continue;
				line = line.substr(start);
				if (line[0] == ';' || line[0] == '#') continue;

				if (line[0] == '[')
				{
					const size_t close = line.rfind(']');
					if (close == std::string::npos)
					{
						// An unclosed header of this group is kept as it is, so the check rejects it.
						inGroup = line.compare(0, std::strlen(kPresetsGroup) + 2, std::string("[") + kPresetsGroup + ":") == 0;
						if (inGroup) out += line + "\r\n";
						continue;
					}
					const size_t colon = line.find(':');
					inGroup            = close != std::string::npos && colon != std::string::npos && colon < close &&
					                     line.compare(1, colon - 1, kPresetsGroup) == 0;
					if (inGroup) out += line.substr(0, close + 1) + "\r\n";
					continue;
				}

				if (inGroup) out += line + "\r\n";
			}
			return out;
		}
	}

	Result ImportSession(const std::string& legacyDir, SessionStore& own, const LogFn& log)
	{
		const std::string session = own.GetSessionName();
		if (legacyDir.empty() || session.empty() || !own.IsLoaded()) return Result::NothingToImport;
		const nlohmann::json done = own.Get(kSessionMarker, false);
		if (done.is_boolean() && done.get<bool>()) return Result::AlreadyDone;

		const fs::path  legacy = fs::path(legacyDir) / SessionStore::FileNameFor(session);
		std::error_code ec;
		if (!fs::exists(legacy, ec)) return Result::NothingToImport;

		// A file that exists but cannot be opened (a lock, a sharing violation) is not damaged:
		// no marker, so the next start tries again.
		std::string text;
		if (!ReadFile(legacy, text))
		{
			Say(log, "Movement: the saved settings of session '" + session +
			             "' in the older plugin's folder could not be opened; will try again on the next start.");
			return Result::NothingToImport;
		}

		const nlohmann::json parsed = nlohmann::json::parse(text, nullptr, false);
		if (text.empty() || parsed.is_discarded() || !parsed.is_object())
		{
			Say(log, "Movement: the saved settings of session '" + session +
			             "' in the older plugin's folder could not be read; starting empty.");
			own.Set(kSessionMarker, true);
			return Result::Damaged;
		}

		const auto movement = parsed.find(kSessionKey);
		if (movement != parsed.end() && movement->is_object())
		{
			for (const auto& item : movement->items())
			{
				// A key with a dot would land somewhere else than it came from.
				if (item.key().find_first_of("./~") != std::string::npos) continue;

				const std::string path = std::string(kSessionKey) + "." + item.key();
				if (own.Get(path, nullptr).is_null()) own.Set(path, item.value());
			}
		}

		own.Set(kSessionMarker, true);
		Say(log, "Movement: copied the saved settings of session '" + session + "' from the older plugin's folder.");
		return Result::Imported;
	}

	Result ImportPresets(const GlobalPaths& paths, const LogFn& log)
	{
		if (paths.legacyPresets.empty() || paths.ownPresets.empty() || paths.markerFile.empty()) return Result::NothingToImport;

		std::error_code ec;
		if (fs::exists(paths.ownPresets, ec)) return Result::AlreadyDone;

		nlohmann::json    marker;
		const MarkerState state = ReadMarker(paths.markerFile, marker);
		if (state == MarkerState::PresetsDone || state == MarkerState::Unreadable) return Result::AlreadyDone;

		if (!fs::exists(paths.legacyPresets, ec)) return Result::NothingToImport;

		// A file that exists but cannot be read is not damaged: nothing is written, so the next start retries.
		std::string text;
		if (!ReadFile(paths.legacyPresets, text))
		{
			Say(log, "Movement: the saved presets in the older plugin's folder could not be opened; will try again on the next start.");
			return Result::NothingToImport;
		}

		const std::string sections = MovementSections(text);
		if (!sections.empty())
		{
			// The reader the presets row uses judges the Movement text only, not the other groups' sections.
			const fs::path temp = paths.ownPresets + ".tmp";
			if (!WriteTemp(temp, sections))
			{
				fs::remove(temp, ec);
				Say(log, "Movement: could not copy the saved presets; will try again on the next start.");
				return Result::NothingToImport;
			}

			bool damaged = false;
			{
				PluginPresets::Store check;
				check.LoadFile(temp.string().c_str());
				damaged = check.IsReadOnly() || check.LoadFailed();
			}
			if (damaged)
			{
				fs::remove(temp, ec);
				Say(log, "Movement: the saved presets in the older plugin's folder could not be read; starting empty.");
				if (!WritePresetsMarker(paths.markerFile, marker)) Say(log, "Movement: could not write the import marker.");
				return Result::Damaged;
			}

			fs::rename(temp, paths.ownPresets, ec);
			if (ec)
			{
				fs::remove(temp, ec);
				Say(log, "Movement: could not copy the saved presets; will try again on the next start.");
				return Result::NothingToImport;
			}
		}

		if (!WritePresetsMarker(paths.markerFile, marker)) Say(log, "Movement: could not write the import marker.");
		if (!sections.empty()) Say(log, "Movement: copied the saved presets from the older plugin's folder.");
		return Result::Imported;
	}
}
