#pragma once

#include "handover_pure.h"

namespace BetterCheats
{
	// The shared record of one module (Movement or Weapons): a block of named shared memory
	// with the process ID in its name, so every copy of the mod in this game sees the same
	// one and a second game does not. A block that did not exist starts as zeros, which
	// reads as Absent and None.
	//
	// The copy that creates the block keeps one handle open until the process ends, on
	// purpose, also across its own unload: Windows frees the block when the last handle
	// goes. Every other copy closes its handle, and every copy unmaps its view, in Close().
	// Game thread only.
	class SharedRecord
	{
	public:
		SharedRecord()                               = default;
		SharedRecord(const SharedRecord&)            = delete;
		SharedRecord& operator=(const SharedRecord&) = delete;
		~SharedRecord() { Close(); }

		// `module` is a short name without spaces ("Movement"). False when the block cannot be
		// made or mapped; Get() is then null and the copy acts as if no other copy existed.
		bool Open(const char* module);

		// Unmaps the view; closes the handle unless this copy created the block.
		void Close();

		Handover::Record* Get() const { return m_view; }
		bool              IsOpen() const { return m_view != nullptr; }
		bool              CreatedBlock() const { return m_created; }

	private:
		void*             m_handle  = nullptr;
		Handover::Record* m_view    = nullptr;
		bool              m_created = false;
	};
}
