#pragma once

#include "Chimera_classes.hpp"
#include "object_ref.h"
#include "plugin_map.h"

// Shared by every feature module that needs the local player character.
// Game-thread only -- call this from Tick(), never from RenderImGui(), which
// runs on a different thread where UWorld::GetWorld() and UObject access
// intermittently crash inside the renderer (FD3D12DynamicRHI::
// HandleFailedD3D12Result, no useful callstack).
namespace BetterCheats
{
	// The lookup itself. Callers want GetLocalCharacter().
	inline SDK::ACrCharacterPlayerBase* FindLocalCharacter()
	{
		SDK::UWorld* world = nullptr;
		try
		{
			world = PluginSdkRuntime::GetWorld();
		}
		catch (...)
		{
			return nullptr;
		}
		if (!world) return nullptr;

		SDK::APlayerController* pc = SDK::UGameplayStatics::GetPlayerController(world, 0);
		if (!pc || !pc->Pawn) return nullptr;

		// The local pawn is only an ACrCharacterPlayerBase once the real character
		// has been possessed. During a level transition or a multiplayer join it can
		// still be some other pawn class, and the attribute-set pointers below then
		// come from past the end of the object.
		SDK::UClass* characterClass = SDK::ACrCharacterPlayerBase::StaticClass();
		if (!characterClass || !pc->Pawn->IsA(characterClass)) return nullptr;

		return static_cast<SDK::ACrCharacterPlayerBase*>(pc->Pawn);
	}

	// Many features ask for the character in one engine tick. While a scope is
	// alive, the thread that made it looks the character up once and shares the
	// answer; every other caller looks it up each time.
	class LocalCharacterScope
	{
	public:
		LocalCharacterScope() { s_active = this; }
		~LocalCharacterScope() { s_active = nullptr; }
		LocalCharacterScope(const LocalCharacterScope&)            = delete;
		LocalCharacterScope& operator=(const LocalCharacterScope&) = delete;

		static LocalCharacterScope* Active() { return s_active; }

		SDK::ACrCharacterPlayerBase* Get()
		{
			// A character destroyed since the lookup is looked up again.
			SDK::ACrCharacterPlayerBase* character = m_character.Get();
			if (character || m_none) return character;

			character = FindLocalCharacter();
			m_character.Set(character);
			m_none = !character;
			return character;
		}

	private:
		static inline thread_local LocalCharacterScope* s_active = nullptr;

		ObjectRef<SDK::ACrCharacterPlayerBase> m_character;
		bool                                   m_none = false;
	};

	inline SDK::ACrCharacterPlayerBase* GetLocalCharacter()
	{
		LocalCharacterScope* scope = LocalCharacterScope::Active();
		return scope ? scope->Get() : FindLocalCharacter();
	}
}
