#include "weapons_import.h"
#include "plugin_presets.h"

#include <filesystem>
#include <system_error>

namespace BetterCheats::WeaponsImport
{
	namespace
	{
		namespace fs = std::filesystem;

		constexpr const char* kSessionKey    = "playerWeapons";
		constexpr const char* kSessionMarker = "playerWeapons.imported";
		constexpr const char* kPresetsGroup  = "Weapon.";

		using ImportFiles::MarkerState;
		using ImportFiles::ReadFile;
		using ImportFiles::ReadMarker;
		using ImportFiles::Say;
		using ImportFiles::WritePresetsMarker;
		using ImportFiles::WriteTemp;

		// A key with a dot, slash or tilde would land somewhere else than it came from.
		bool UsableKey(const std::string& key)
		{
			return !key.empty() && key.find_first_of("./~") == std::string::npos;
		}

		// Adds every leaf of `value` that `own` does not have under `path`. A branch that is a
		// value in `own` (not an object) is left alone.
		void Merge(SessionStore& own, const std::string& path, const nlohmann::json& value)
		{
			if (!value.is_object())
			{
				if (own.Get(path, nullptr).is_null()) own.Set(path, value);
				return;
			}

			const nlohmann::json existing = own.Get(path, nullptr);
			if (!existing.is_null() && !existing.is_object()) return;

			for (const auto& item : value.items())
				if (UsableKey(item.key())) Merge(own, path + "." + item.key(), item.value());
		}

		// The key=value lines of every [Weapon.<profile>:<name>] section, header included.
		std::string WeaponSections(const std::string& text)
		{
			return ImportFiles::SectionsOfGroup(
				text, [](const std::string& group) { return group.compare(0, std::char_traits<char>::length(kPresetsGroup), kPresetsGroup) == 0; });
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
			Say(log, "Weapons: the saved settings of session '" + session +
			             "' in the older plugin's folder could not be opened; will try again on the next start.");
			return Result::NothingToImport;
		}

		const nlohmann::json parsed = nlohmann::json::parse(text, nullptr, false);
		if (text.empty() || parsed.is_discarded() || !parsed.is_object())
		{
			Say(log, "Weapons: the saved settings of session '" + session +
			             "' in the older plugin's folder could not be read; starting empty.");
			own.Set(kSessionMarker, true);
			return Result::Damaged;
		}

		const auto weapons = parsed.find(kSessionKey);
		if (weapons != parsed.end() && weapons->is_object())
		{
			for (const auto& item : weapons->items())
			{
				// "imported" is Weapons' own mark, never a value to copy.
				if (!UsableKey(item.key()) || item.key() == "imported") continue;
				Merge(own, std::string(kSessionKey) + "." + item.key(), item.value());
			}
		}

		own.Set(kSessionMarker, true);
		Say(log, "Weapons: copied the saved settings of session '" + session + "' from the older plugin's folder.");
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
			Say(log, "Weapons: the saved presets in the older plugin's folder could not be opened; will try again on the next start.");
			return Result::NothingToImport;
		}

		const std::string sections = WeaponSections(text);
		if (!sections.empty())
		{
			// The reader the presets row uses judges the Weapon text only, not the other groups' sections.
			const fs::path temp = paths.ownPresets + ".tmp";
			if (!WriteTemp(temp, sections))
			{
				fs::remove(temp, ec);
				Say(log, "Weapons: could not copy the saved presets; will try again on the next start.");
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
				Say(log, "Weapons: the saved presets in the older plugin's folder could not be read; starting empty.");
				if (!WritePresetsMarker(paths.markerFile, marker)) Say(log, "Weapons: could not write the import marker.");
				return Result::Damaged;
			}

			fs::rename(temp, paths.ownPresets, ec);
			if (ec)
			{
				fs::remove(temp, ec);
				Say(log, "Weapons: could not copy the saved presets; will try again on the next start.");
				return Result::NothingToImport;
			}
		}

		if (!WritePresetsMarker(paths.markerFile, marker)) Say(log, "Weapons: could not write the import marker.");
		if (!sections.empty()) Say(log, "Weapons: copied the saved presets from the older plugin's folder.");
		return Result::Imported;
	}
}
