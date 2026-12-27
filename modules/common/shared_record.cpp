#include "shared_record.h"

#include <windows.h>

#include <cstdio>

namespace BetterCheats
{
	bool SharedRecord::Open(const char* module)
	{
		Close();

		char name[96];
		std::snprintf(name, sizeof(name), "Local\\StarRuptureModule-%s-%lu", module, static_cast<unsigned long>(GetCurrentProcessId()));

		HANDLE handle =
			CreateFileMappingA(INVALID_HANDLE_VALUE, nullptr, PAGE_READWRITE, 0, static_cast<DWORD>(sizeof(Handover::Record)), name);
		if (!handle) return false;
		const bool existed = GetLastError() == ERROR_ALREADY_EXISTS;

		void* view = MapViewOfFile(handle, FILE_MAP_ALL_ACCESS, 0, 0, sizeof(Handover::Record));
		if (!view)
		{
			CloseHandle(handle);
			return false;
		}

		m_handle  = handle;
		m_view    = static_cast<Handover::Record*>(view);
		m_created = !existed;
		return true;
	}

	void SharedRecord::Close()
	{
		if (m_view) UnmapViewOfFile(m_view);
		// The creator's handle stays open until the process ends, so the record outlives an unload.
		if (m_handle && !m_created) CloseHandle(static_cast<HANDLE>(m_handle));
		m_view    = nullptr;
		m_handle  = nullptr;
		m_created = false;
	}
}
