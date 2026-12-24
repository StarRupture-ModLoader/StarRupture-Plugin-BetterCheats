#pragma once
#include <cstddef>
#include <cstdint>
#include <string>

// The ECrBuildingID entries the Building page tells apart. The game renumbers
// that enum between builds, so their values are looked up by name.
namespace BetterCheats::BuildingIds
{
	inline constexpr const char* kWindows[4] = { "ViewportLeft", "ViewportMiddle", "ViewportRight", "ViewportSingle" };

	// The habitat machines, placed into wall slots like windows but not
	// custom buildings. Personal storage is a module too, but it is a
	// custom building and registers on the slot, so it is left out.
	inline constexpr const char* kBenches[10] = { "Analyzer",    "Armory",   "CloningBed",       "FoodProcessor", "ItemPrinter",
	                                              "RecipeTable", "Recycler", "ResearchTerminal", "SuitWorkshop",  "UpgradeStation" };

	inline constexpr const char* kHabitats[3] = { "HabitatBig", "HabitatSmall", "Hub" };

	// The values of one list of names. It holds nothing unless every name was found.
	template <size_t N>
	class Group
	{
	public:
		// `lookup(name, value)` is false for a name the game does not have;
		// those names are added to `missing`.
		template <class Lookup>
		void Read(const char* const (&names)[N], Lookup&& lookup, std::string& missing)
		{
			m_known = true;
			for (size_t i = 0; i < N; ++i)
			{
				if (lookup(names[i], m_values[i])) continue;
				m_known = false;
				missing += missing.empty() ? "" : ", ";
				missing += names[i];
			}
		}

		bool Known() const { return m_known; }

		bool Has(int64_t value) const
		{
			if (!m_known) return false;
			for (const int64_t entry : m_values)
				if (entry == value) return true;
			return false;
		}

	private:
		int64_t m_values[N] = {};
		bool    m_known     = false;
	};
}
