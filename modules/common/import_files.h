#pragma once

#include "json.hpp"
#include "plugin_presets.h"

#include <filesystem>
#include <fstream>
#include <functional>
#include <iterator>
#include <set>
#include <string>
#include <system_error>
#include <vector>

// File helpers shared by the one-time imports of a module's values out of another
// plugin's files (movement_import, weapons_import). Plain file I/O, no game code.
namespace BetterCheats::ImportFiles
{
	namespace fs = std::filesystem;

	// Receives one line of text per event worth a log entry.
	using LogFn = std::function<void(const std::string&)>;

	inline void Say(const LogFn& log, const std::string& line)
	{
		if (log) log(line);
	}

	// Opens the file for reading only. False when it cannot be opened or read to the end.
	inline bool ReadFile(const fs::path& path, std::string& out)
	{
		std::ifstream file(path, std::ios::binary);
		if (!file.is_open()) return false;
		out.assign(std::istreambuf_iterator<char>(file), std::istreambuf_iterator<char>());
		return !file.bad();
	}

	inline bool WriteTemp(const fs::path& temp, const std::string& content)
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
	inline bool WriteFileAtomic(const fs::path& path, const std::string& content)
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

	inline constexpr const char* kPresetsMarker = "presets";

	inline MarkerState ReadMarker(const fs::path& path, nlohmann::json& content)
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

	inline bool WritePresetsMarker(const fs::path& path, nlohmann::json content)
	{
		if (!content.is_object()) content = nlohmann::json::object();
		content["format"]       = 1;
		content[kPresetsMarker] = true;
		return WriteFileAtomic(path, content.dump(2) + "\n");
	}

	// One "[<group>:<name>]" section: its header and key=value lines, CRLF line ends.
	struct PresetSection
	{
		std::string group;
		std::string name;
		std::string text;
	};

	// The sections "[<group>:<name>]" whose group `isGroup` accepts, in file order.
	// Nothing when no section matches. An unclosed header is kept as it is when its
	// group matches, so the presets reader rejects it.
	template <typename Pred>
	std::vector<PresetSection> SectionsOfGroup(const std::string& text, Pred isGroup)
	{
		std::vector<PresetSection> out;
		bool                       inGroup = false;

		size_t pos = 0;
		while (pos <= text.size())
		{
			size_t end = text.find('\n', pos);
			if (end == std::string::npos) end = text.size();
			std::string line = text.substr(pos, end - pos);
			pos              = end + 1;

			while (!line.empty() && (line.back() == '\r' || line.back() == '\n'))
				line.pop_back();

			const size_t start = line.find_first_not_of(" \t");
			if (start == std::string::npos) continue;
			line = line.substr(start);
			if (line[0] == ';' || line[0] == '#') continue;

			if (line[0] == '[')
			{
				const size_t close = line.rfind(']');
				const size_t colon = line.find(':');
				if (colon == std::string::npos || (close != std::string::npos && colon > close))
				{
					inGroup = false;
					continue;
				}
				const std::string group = line.substr(1, colon - 1);
				inGroup                 = isGroup(group);
				if (!inGroup) continue;

				const bool closed = close != std::string::npos;
				out.push_back({ group, line.substr(colon + 1, closed ? close - colon - 1 : std::string::npos),
				                (closed ? line.substr(0, close + 1) : line) + "\r\n" });
				continue;
			}

			if (inGroup) out.back().text += line + "\r\n";
		}
		return out;
	}

	// What SelectGoodSections found: the text of the sections the presets reader accepts,
	// and the ones it does not.
	struct SectionSelection
	{
		std::string                good;
		std::vector<PresetSection> bad;
	};

	// Judges each section on its own with the reader the presets row uses, so one bad line
	// costs only its own preset. A name that appears twice in a group counts as bad on its
	// second appearance, as the reader would. `scratch` is a file path the check writes
	// each section to; it is removed again. False when that file cannot be written.
	inline bool SelectGoodSections(const std::vector<PresetSection>& sections, const fs::path& scratch, SectionSelection& out)
	{
		std::set<std::string> seen;
		bool                  written = true;
		for (const PresetSection& section : sections)
		{
			if (!WriteTemp(scratch, section.text))
			{
				written = false;
				break;
			}

			PluginPresets::Store check;
			check.LoadFile(scratch.string().c_str());
			const bool usable = !check.IsReadOnly() && !check.LoadFailed();

			if (usable && seen.insert(section.group + ":" + section.name).second)
				out.good += section.text;
			else
				out.bad.push_back(section);
		}

		std::error_code ec;
		fs::remove(scratch, ec);
		return written;
	}
}
