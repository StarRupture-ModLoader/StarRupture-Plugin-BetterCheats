#pragma once

#include "handover_runtime.h"

#include <atomic>
#include <cstddef>
#include <cstdint>

// The game-facing answers the handover runner asks for, built from two small sources the
// module fills in. No game or loader types here, so the mapping runs in the unit tests;
// handover_plugin.h fills the sources from the loader. Game thread only.
namespace BetterCheats::Handover
{
	// What the loader's plugin registry says. `available` is false when the loader has no
	// registry (below interface 80).
	struct RegistrySource
	{
		void* context;
		bool (*available)(void* context);
		bool (*getVersion)(void* context, const char* name, char* out, size_t cap);
	};

	// IModRegistry over the loader's registry, for one mod: `standaloneName` is the plugin
	// name the standalone registers under.
	class RegistryAdapter final : public IModRegistry
	{
	public:
		RegistryAdapter(const RegistrySource& source, const char* standaloneName) : m_source(source), m_name(standaloneName) {}

		bool Missing() override { return !m_source.available || !m_source.available(m_source.context); }

		bool OtherRunning(int /*section*/, char* version, size_t cap) override
		{
			if (version && cap > 0) version[0] = '\0';
			if (Missing() || !m_source.getVersion) return false;
			char   own[kVersionCap] = {};
			char*  out              = version ? version : own;
			size_t room             = version ? cap : sizeof(own);
			if (!m_source.getVersion(m_source.context, m_name, out, room))
			{
				if (out && room > 0) out[0] = '\0';
				return false;
			}
			if (room > 0) out[room - 1] = '\0';
			return true;
		}

		// BetterCheats never asks: only the standalone has to tell an old BetterCheats from a new one.
		bool OldBuiltInRunning(int /*section*/) override { return false; }

	private:
		RegistrySource m_source;
		const char*    m_name;
	};

#ifdef BETTERCHEATS_DEV_LOGS
	// Dev builds only, for the dev menu's pretend standalone: while `pretend` is set the registry
	// answers that the standalone is running, so the section really releases and takes back.
	class PretendRegistry final : public IModRegistry
	{
	public:
		PretendRegistry(IModRegistry& real, const std::atomic<bool>& pretend) : m_real(real), m_pretend(pretend) {}

		bool Missing() override { return !m_pretend.load() && m_real.Missing(); }

		bool OtherRunning(int section, char* version, size_t cap) override
		{
			if (!m_pretend.load()) return m_real.OtherRunning(section, version, cap);
			if (version && cap > 0)
			{
				const char text[] = "dev";
				size_t     n      = sizeof(text) < cap ? sizeof(text) : cap;
				for (size_t i = 0; i + 1 < n; ++i)
					version[i] = text[i];
				version[n - 1] = '\0';
			}
			return true;
		}

		bool OldBuiltInRunning(int section) override { return !m_pretend.load() && m_real.OldBuiltInRunning(section); }

		bool DevSwitch() override { return m_pretend.load(); }

	private:
		IModRegistry&            m_real;
		const std::atomic<bool>& m_pretend;
	};
#endif

	// The loader's net mode numbers (EPluginNetMode), kept here as plain values so this
	// file needs no loader header; handover_plugin.h checks them against the enum.
	constexpr uint8_t kLoaderStandalone      = 0;
	constexpr uint8_t kLoaderDedicatedServer = 1;
	constexpr uint8_t kLoaderListenServer    = 2;
	constexpr uint8_t kLoaderClient          = 3;

	// A dedicated server hosts others, as a listen server does: neither is single player.
	// Anything the loader does not name is Unknown.
	constexpr NetMode NetModeFromLoader(uint8_t raw)
	{
		switch (raw)
		{
			case kLoaderStandalone: return NetMode::Standalone;
			case kLoaderDedicatedServer:
			case kLoaderListenServer: return NetMode::ListenServer;
			case kLoaderClient: return NetMode::Client;
			default: return NetMode::Unknown;
		}
	}

	// What the module knows about the world: the loader's net mode as a raw number (255 when
	// unknown or not asked on the game thread) and whether the local character exists.
	struct WorldSource
	{
		void* context;
		uint8_t (*netMode)(void* context);
		bool (*characterInWorld)(void* context);
	};

	class WorldFacts final : public IWorldFacts
	{
	public:
		explicit WorldFacts(const WorldSource& source) : m_source(source) {}

		NetMode Mode() override { return m_source.netMode ? NetModeFromLoader(m_source.netMode(m_source.context)) : NetMode::Unknown; }
		bool    CharacterInWorld() override { return m_source.characterInWorld && m_source.characterInWorld(m_source.context); }

	private:
		WorldSource m_source;
	};
}
