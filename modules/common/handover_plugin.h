#pragma once

#include "game_world.h"
#include "handover_adapters.h"
#include "plugin_interface.h"

// Fills the handover sources of handover_adapters.h from the loader. Game thread only, never
// from a render callback (the registry and the net mode read the loader's state).
namespace BetterCheats::Handover
{
	static_assert(static_cast<uint8_t>(EPluginNetMode::Standalone) == kLoaderStandalone, "net mode numbers");
	static_assert(static_cast<uint8_t>(EPluginNetMode::DedicatedServer) == kLoaderDedicatedServer, "net mode numbers");
	static_assert(static_cast<uint8_t>(EPluginNetMode::ListenServer) == kLoaderListenServer, "net mode numbers");
	static_assert(static_cast<uint8_t>(EPluginNetMode::Client) == kLoaderClient, "net mode numbers");

	// What a module hands over once, in Init: its plugin handle, and how it finds the local character.
	struct LoaderHandle
	{
		IPluginSelf* self          = nullptr;
		bool (*characterInWorld)() = nullptr;
	};

	inline IPluginRegistry* LoaderRegistry(const LoaderHandle& handle)
	{
		return handle.self ? PluginOptRegistry(handle.self->hooks) : nullptr;
	}

	inline RegistrySource LoaderRegistrySource(LoaderHandle& handle)
	{
		return { &handle, [](void* c) { return LoaderRegistry(*static_cast<LoaderHandle*>(c)) != nullptr; },
		         [](void* c, const char* name, char* out, size_t cap)
		         {
					 IPluginRegistry* registry = LoaderRegistry(*static_cast<LoaderHandle*>(c));
					 return registry && registry->GetPluginVersion(name, out, cap);
				 } };
	}

	inline WorldSource LoaderWorldSource(LoaderHandle& handle)
	{
		return { &handle, [](void*) { return static_cast<uint8_t>(GameWorld::NetMode()); },
		         [](void* c)
		         {
					 auto* h = static_cast<LoaderHandle*>(c);
					 return h->characterInWorld && h->characterInWorld();
				 } };
	}
}
