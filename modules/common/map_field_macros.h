#pragma once

#include "plugin_interface.h"
#include "plugin_map.h"
#include "Chimera_classes.hpp"

// The macros that declare a game-class member as a loader map row, and the
// readers every feature module uses on those rows. The rows themselves live with
// the code that reads them: the host's in map_fields.h, a module's in its own
// fields header. The key is the class that declares the member.

#define BC_FIELD(Class, Member) SR_FIELD(decltype(SDK::Class::Member), Class, Member, 0)

// A game struct held as a single member: the same typed In(object), but the member
// may be any size the game reflects (SR_FIELD_ANY_SIZE). Only for a member whose
// size nothing reads: the code takes the pointer and reads members through their own rows.
#define BC_FIELD_ANY_SIZE(Class, Member)                                                                                                   \
	PluginField<decltype(SDK::Class::Member)>                                                                                              \
	{                                                                                                                                      \
		SR_FIELD_ANY_SIZE(Class, Member, 0)                                                                                                \
	}

// A member the SDK dumps as padding, so it has no name or offset to compile in:
// the loader's map holds it under this key. The plugin's own rows for it, one
// per game build, are listed under the field and used where the map has none.
#define BC_NATIVE(Type, Class, Member)                                                                                                     \
	PluginField<Type>                                                                                                                      \
	{ { #Class "::" #Member, #Class, #Member, PLUGIN_FIELD_NATIVE, sizeof(Type), -1 } }

// A member the SDK declares protected or private: BC_FIELD's offsetof cannot name
// it, but the game reflects it, so the loader finds it by name on any build, as for
// BC_FIELD. Only the size is compiled in.
#define BC_REFLECTED(Type, Class, Member)                                                                                                  \
	PluginField<Type>                                                                                                                      \
	{ { #Class "::" #Member, #Class, #Member, PLUGIN_FIELD_FLAG_NONE, sizeof(Type), -1 } }

// One of those rows: the member's offset on one game build.
#define BC_ROW(Type, Build, Offset) { (Build), (Offset), static_cast<uint32_t>(sizeof(Type)), 0, nullptr }

namespace BetterCheats::Fields
{
	// The member's value, or a default when the object is null or the member did not resolve.
	using PluginMap::ValueOr;
	// The Value of a FScalableFloat member, or null when the object is null or the member did not resolve.
	// FScalableFloat itself is an engine type, so its own layout stays compiled in.
	template <class Object>
	float* ScalableValue(const PluginField<SDK::FScalableFloat>& field, Object* object)
	{
		SDK::FScalableFloat* at = field.In(static_cast<void*>(object));
		return at ? &at->Value : nullptr;
	}

	template <class Object>
	float ScalableOr(const PluginField<SDK::FScalableFloat>& field, const Object* object, float fallback = 0.0f)
	{
		const SDK::FScalableFloat* at = field.In(static_cast<const void*>(object));
		return at ? at->Value : fallback;
	}
	// Writes the member; false when the object is null or the member did not resolve.
	template <class T, class Object>
	bool Store(const PluginField<T>& field, Object* object, const T& value)
	{
		T* at = field.In(static_cast<void*>(object));
		if (!at) return false;
		*at = value;
		return true;
	}
	// CurrentValue of a FGameplayAttributeData member, or the fallback. FGameplayAttributeData is an engine type.
	template <class Object>
	float AttrValueOr(const PluginField<SDK::FGameplayAttributeData>& field, const Object* object, float fallback = 0.0f)
	{
		const SDK::FGameplayAttributeData* at = field.In(static_cast<const void*>(object));
		return at ? at->CurrentValue : fallback;
	}

	// A reference to the member, or to a scratch value when the pointer is null (object null or member
	// unresolved), so a compose helper that wants a float& never dereferences null.
	// The scratch is shared by every caller of the same type that gets a null, so
	// only pass a pointer that was checked or whose result is discarded.
	template <class T>
	T& Ref(T* at)
	{
		static T scratch{};
		return at ? *at : scratch;
	}

	// Asks the loader for a BC_NATIVE field, offering this plugin's rows. No
	// build is named: the field has no compiled-in offset to stand for one.
	template <size_t N>
	bool ResolveNative(IPluginHookScanner* scanner, IPluginSelf* self, PluginFieldSpec& field, const PluginFieldCandidate (&rows)[N])
	{
		return PluginMap::ResolveField(scanner, self, field, rows, static_cast<uint32_t>(N), 0);
	}
}
