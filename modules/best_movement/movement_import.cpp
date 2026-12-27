#include "movement_import.h"
#include "handover_log.h"
#include "import_files.h"
#include "import_record.h"
#include "old_values.h"

#include <filesystem>
#include <optional>
#include <system_error>
#include <vector>

namespace BetterCheats::MovementImport
{
	namespace
	{
		namespace fs = std::filesystem;

		constexpr const char* kSessionKey    = "playerMovement";
		constexpr const char* kSessionMarker = "playerMovement.imported";
		constexpr const char* kPresetsGroup  = "Movement";
		constexpr const char* kSectionName   = "Best Movement"; // the name in the dev log lines

		using ImportFiles::MarkerState;
		using ImportFiles::ReadFile;
		using ImportFiles::ReadMarker;
		using ImportFiles::Say;
		using ImportFiles::WritePresetsMarker;
		using ImportFiles::WriteTemp;

		// "a.b.c" as the pointer /a/b/c.
		nlohmann::json::json_pointer PointerOf(const std::string& key)
		{
			std::string pointer = "/";
			for (const char c : key)
				pointer += c == '.' ? '/' : c;
			return nlohmann::json::json_pointer(pointer);
		}

		std::optional<float> NumberAt(const nlohmann::json& root, const std::string& key)
		{
			const nlohmann::json::json_pointer pointer = PointerOf(key);
			if (!root.contains(pointer)) return std::nullopt;
			const nlohmann::json& value = root.at(pointer);
			if (!value.is_number()) return std::nullopt;
			return value.get<float>();
		}

		// Takes out of `root` (the old file) every row that is a copy of the old file's own Move
		// Speed by the old file's schema, so none of them reaches the merge.
		void DropGaitCopies(nlohmann::json& root, const GaitCopies& gait, std::vector<DroppedCopy>* dropped)
		{
			const float moveSpeed = NumberAt(root, gait.moveSpeedKey).value_or(1.0f);
			const float schema    = NumberAt(root, gait.schemaKey).value_or(0.0f);
			for (const GaitRow& row : gait.rows)
			{
				const Handover::OldGaitRow old = Handover::ReadOldGaitRow(NumberAt(root, row.key), moveSpeed, schema, row.fixedIn);
				if (!old.dropCopy) continue;

				const nlohmann::json::json_pointer pointer = PointerOf(row.key);
				root[pointer.parent_pointer()].erase(pointer.back());
				if (dropped) dropped->push_back({ row.key, old.oldMultiplier });
			}
		}

		// Every [Movement:<name>] section.
		std::vector<ImportFiles::PresetSection> MovementSections(const std::string& text)
		{
			return ImportFiles::SectionsOfGroup(text, [](const std::string& group) { return group == kPresetsGroup; });
		}
	}

	Result ImportSession(const std::string& legacyDir, SessionStore& own, const LogFn& log, const GaitCopies* gait,
	                     std::vector<DroppedCopy>* dropped)
	{
		const std::string session = own.GetSessionName();
		if (legacyDir.empty() || session.empty() || !own.IsLoaded() || own.GetDirectory().empty()) return Result::NothingToImport;

		const nlohmann::json done = own.Get(kSessionMarker, false);
		const bool           flag = done.is_boolean() && done.get<bool>();
		switch (ImportRecord::Decide(ImportRecord::Present(ImportRecord::PathFor(own.GetDirectory(), session)), flag))
		{
			case ImportRecord::Gate::SkipRecord:
#ifdef BETTERCHEATS_DEV_LOGS
				Say(log, Handover::ImportSkipLine(kSectionName, session, "record"));
#endif
				return Result::AlreadyDone;
			case ImportRecord::Gate::SkipFlag:
				// The module file says it ran but its record was never made (a crash between the two writes,
				// or a file from before records).
#ifdef BETTERCHEATS_DEV_LOGS
				Say(log, Handover::ImportSkipLine(kSectionName, session, "flag"));
#endif
				ImportRecord::Seal(own, log);
				return Result::AlreadyDone;
			case ImportRecord::Gate::Run: break;
		}

		const fs::path  legacy = fs::path(legacyDir) / SessionStore::FileNameFor(session);
		std::error_code ec;
		if (!fs::exists(legacy, ec))
		{
			// Nothing to copy, and none will be later: this session is the module's own from now on.
			own.Set(kSessionMarker, true);
			ImportRecord::Seal(own, log);
			return Result::NothingToImport;
		}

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
			ImportRecord::Seal(own, log);
			return Result::Damaged;
		}

		nlohmann::json oldFile = parsed;
		if (gait) DropGaitCopies(oldFile, *gait, dropped);

		const auto movement = oldFile.find(kSessionKey);
		if (movement != oldFile.end() && movement->is_object())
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
#ifdef BETTERCHEATS_DEV_LOGS
		Say(log, Handover::ImportRunLine(kSectionName, session));
#endif
		// The record only after the module file holds the values; a failed write leaves it unmade.
		ImportRecord::Seal(own, log);
		return Result::Imported;
	}

	Result ImportPresets(const GlobalPaths& paths, const LogFn& log, std::vector<std::string>* skipped)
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

		// The reader the presets row uses judges each Movement section on its own, not the other groups' sections.
		const std::vector<ImportFiles::PresetSection> sections = MovementSections(text);
		ImportFiles::SectionSelection                 selection;
		if (!ImportFiles::SelectGoodSections(sections, paths.ownPresets + ".chk", selection))
		{
			Say(log, "Movement: could not copy the saved presets; will try again on the next start.");
			return Result::NothingToImport;
		}

		if (!selection.good.empty())
		{
			const fs::path temp = paths.ownPresets + ".tmp";
			if (!WriteTemp(temp, selection.good))
			{
				fs::remove(temp, ec);
				Say(log, "Movement: could not copy the saved presets; will try again on the next start.");
				return Result::NothingToImport;
			}

			fs::rename(temp, paths.ownPresets, ec);
			if (ec)
			{
				fs::remove(temp, ec);
				Say(log, "Movement: could not copy the saved presets; will try again on the next start.");
				return Result::NothingToImport;
			}
		}

		for (const ImportFiles::PresetSection& section : selection.bad)
		{
			Say(log, "Movement: import: skipped preset '" + section.name + "' (bad line) in " + section.group);
			if (skipped) skipped->push_back(section.name);
		}

		if (!WritePresetsMarker(paths.markerFile, marker)) Say(log, "Movement: could not write the import marker.");
		if (!selection.good.empty()) Say(log, "Movement: copied the saved presets from the older plugin's folder.");
		return selection.good.empty() && !selection.bad.empty() ? Result::Damaged : Result::Imported;
	}
}
