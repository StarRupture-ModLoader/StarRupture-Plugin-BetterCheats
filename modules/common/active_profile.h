#pragma once

#include <cstdint>

// Which weapon profile is active: the one for the weapon in hand, and none when
// nothing (or a tool) is held. No SDK includes: tests/active_profile_test.cpp
// builds this without the game.
namespace BetterCheats
{
	/// Game thread only.
	class ActiveProfile
	{
	public:
		/// One tick's reading. `holding` says a weapon is in hand; `index` is its
		/// place in the list of known weapons (-1 when it has none, as a tool has
		/// not); `knownCount` is that list's length. Returns true when the world
		/// changed since the last call, so the caller can drop what it cached for
		/// the old one.
		bool Update(std::uint32_t world, bool holding, int index, int knownCount)
		{
			const bool changed = m_seen && world != m_world;
			m_seen             = true;
			m_world            = world;
			m_index            = holding && index >= 0 && index < knownCount ? index : -1;
			return changed;
		}

		/// The active weapon's place in the list, -1 for none.
		int Index() const { return m_index; }

	private:
		bool          m_seen  = false;
		std::uint32_t m_world = 0;
		int           m_index = -1;
	};
}
