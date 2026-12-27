#pragma once

#include "attribute_compose.h"
#include "handover_log.h"
#include "handover_pure.h"
#ifdef BETTERCHEATS_DEV_LOGS
#include "plugin_log.h"
#endif

#include <Basic.hpp>
#include <CoreUObject_classes.hpp>

#include <cstdint>
#include <cstddef>
#include <string>
#include <vector>

// The game side of the undo list (handover_pure.h): changed values are found again through the
// object that holds them, not through "the local player", so a dead or mounted player does not
// block the undo. An entry is trusted only while the object passes the same check ObjectRef
// makes (slot, address, class, not dying) and still has the name it had. Game thread only.
namespace BetterCheats
{
	// How a row's value is stored in the game.
	enum class SlotKind : uint8_t
	{
		Float,
		Int32,
		Double, // a double in the game, held as a float in the list
	};

	class GameUndo
	{
	public:
		using Id = Handover::ObjectId;

		// Reads and writes the entry's value at its recorded offset in its object. Used by the
		// undo list as its `Store`.
		struct Store
		{
			struct Binding
			{
				Id          object;
				std::string row;
				void*       slot = nullptr; // inside the object: used only while the object passes the identity check
				SlotKind    kind = SlotKind::Float;
			};
			std::vector<Binding> bindings;

			const Binding* Find(const Id& object, const std::string& row) const
			{
				for (const Binding& b : bindings)
					if (b.row == row && b.object == object) return &b;
				return nullptr;
			}

			bool Read(const Id& object, const std::string& row, float& out) const
			{
				const Binding* b   = Find(object, row);
				SDK::UObject*  obj = b ? Live(object) : nullptr;
				if (!obj) return false;
				if (b->kind == SlotKind::Int32)
					out = static_cast<float>(*static_cast<const int32_t*>(b->slot));
				else if (b->kind == SlotKind::Double)
					out = static_cast<float>(*static_cast<const double*>(b->slot));
				else
					out = *static_cast<const float*>(b->slot);
				return true;
			}

			void Write(const Id& object, const std::string& row, float value) const
			{
				const Binding* b   = Find(object, row);
				SDK::UObject*  obj = b ? Live(object) : nullptr;
				if (!obj) return;
				if (b->kind == SlotKind::Int32)
					*static_cast<int32_t*>(b->slot) = static_cast<int32_t>(value + (value < 0.0f ? -0.5f : 0.5f));
				else if (b->kind == SlotKind::Double)
					*static_cast<double*>(b->slot) = static_cast<double>(value);
				else
					*static_cast<float*>(b->slot) = value;
			}
		};

		// The identity of a live object, taken this tick.
		static Id IdOf(SDK::UObject* obj)
		{
			Id id;
			if (!obj) return id;
			id.slot    = static_cast<uint32_t>(obj->Index);
			id.address = reinterpret_cast<uint64_t>(obj);
			id.cls     = reinterpret_cast<uint64_t>(obj->Class);
			id.name    = obj->GetName();
			return id;
		}

		// The object, only while it is still the one the id names; else null.
		static SDK::UObject* Live(const Id& id)
		{
			if (id.address == 0) return nullptr;
			auto* obj = reinterpret_cast<SDK::UObject*>(id.address);
			if (SDK::UObject::GObjects->GetByIndex(static_cast<int32_t>(id.slot)) != obj) return nullptr;
			if (reinterpret_cast<uint64_t>(obj->Class) != id.cls) return nullptr;
			constexpr uint32_t kDeadFlags = static_cast<uint32_t>(SDK::EObjectFlags::BeginDestroyed) |
			                                static_cast<uint32_t>(SDK::EObjectFlags::FinishDestroyed) |
			                                static_cast<uint32_t>(SDK::EObjectFlags::MirroredGarbage);
			if (static_cast<uint32_t>(obj->Flags) & kDeadFlags) return nullptr;
			if (obj->GetName() != id.name) return nullptr;
			return obj;
		}

		// A value of `obj`, kept by its address and only used while `obj` passes the check.
		template <class T>
		void Bind(SDK::UObject* obj, T* slot, const std::string& row, SlotKind kind)
		{
			const Id id = IdOf(obj);
			for (Store::Binding& b : m_store.bindings)
				if (b.row == row && b.object == id)
				{
					b.slot = slot;
					return;
				}
			m_store.bindings.push_back({ id, row, slot, kind });
		}

		// Rule 1: the entry first, then the game value. `slot` points inside `obj`.
		template <class T>
		Handover::Prepared Write(SDK::UObject* obj, T* slot, const std::string& row, float value, SlotKind kind = SlotKind::Float)
		{
			Bind(obj, slot, row, kind);
#ifdef BETTERCHEATS_DEV_LOGS
			const Id                   id    = IdOf(obj);
			const Handover::UndoEntry* known = m_list.Find(id, row);
			const bool                 seen  = known && known->IsWritten(value);
			float                      live  = 0.0f;
			m_store.Read(id, row, live);
			const Handover::Prepared prepared = m_list.Write(m_store, id, row, value);
			if (Handover::CommitIsNews(prepared, seen))
				LOG_INFO("%s", Handover::UndoLine(Handover::UndoLogKind::Commit, row, live, value).c_str());
			return prepared;
#else
			return m_list.Write(m_store, IdOf(obj), row, value);
#endif
		}

		// The stock value for a row on an object: the entry's if there is one, else the live value.
		float StockOr(SDK::UObject* obj, const std::string& row, float live) const
		{
			if (m_list.Entries().empty()) return live; // no object name to build when there is nothing to find
			const Handover::UndoEntry* e = m_list.Find(IdOf(obj), row);
			return e ? e->stock : live;
		}

		bool HasEntry(SDK::UObject* obj, const std::string& row) const { return !m_list.Entries().empty() && m_list.Has(IdOf(obj), row); }

		// Rule 2 for one row, or for all of them (the list is empty afterwards).
		Handover::UndoList::RowUndo UndoRow(SDK::UObject* obj, const std::string& row)
		{
			if (m_list.Entries().empty()) return Handover::UndoList::RowUndo::NoEntry;
#ifdef BETTERCHEATS_DEV_LOGS
			if (const Handover::UndoEntry* e = m_list.Find(IdOf(obj), row)) LogRestore(*e);
#endif
			return m_list.UndoRow(m_store, IdOf(obj), row);
		}
		Handover::UndoReport UndoAll()
		{
#ifdef BETTERCHEATS_DEV_LOGS
			for (const Handover::UndoEntry& e : m_list.Entries())
				LogRestore(e);
#endif
			const Handover::UndoReport report = m_list.UndoAll(m_store);
			m_store.bindings.clear();
			return report;
		}
		void Drop()
		{
			m_list.Drop();
			m_store.bindings.clear();
		}

		const Handover::UndoList& List() const { return m_list; }

		// The value an entry's object holds now; false when the object fails the identity check.
		bool ReadLive(const Id& object, const std::string& row, float& out) const { return m_store.Read(object, row, out); }

	private:
#ifdef BETTERCHEATS_DEV_LOGS
		// What UndoRow / UndoAll are about to do with `e`, decided as the list decides it (a gone
		// object prints nothing).
		void LogRestore(const Handover::UndoEntry& e) const
		{
			float live = 0.0f;
			if (!m_store.Read(e.object, e.row, live)) return;
			const bool restore = e.IsWritten(live);
			LOG_INFO("%s", Handover::UndoLine(restore ? Handover::UndoLogKind::Restore : Handover::UndoLogKind::Left, e.row, live,
			                                  restore ? e.stock : live)
			                   .c_str());
		}
#endif

		Handover::UndoList m_list;
		Store              m_store;
	};

	// ApplyComposedRow for a row that keeps its stock in an undo list instead of the settings
	// file: the composed value is worked out on a copy, and a change goes to the game only
	// through the list (entry first, then the value). Switching the row off undoes its entry.
	inline ComposeStep ApplyUndoSlot(GameUndo& undo, ComposedAttribute& composed, SDK::UObject* obj, const void* owner, void* slot,
	                                 SlotKind kind, float value, const std::string& row, bool active, float amount,
	                                 ComposedAttribute::Mode mode, float minValue, float maxValue, const float* baseValue = nullptr)
	{
		const bool  wasActive     = composed.IsActive();
		const float previousWrite = composed.GetWritten();
		const float gameBefore    = value;

		if (active)
		{
			float next = value;
			composed.Apply(owner, next, baseValue, amount, mode, minValue, maxValue);
			if (next != value) undo.Write(obj, slot, row, next, kind);
		}
		else
		{
			undo.UndoRow(obj, row);
			float unused = value;
			composed.Release(owner, unused);
		}

		const float expected = active ? (wasActive ? previousWrite : gameBefore) : gameBefore;
		return { gameBefore, expected };
	}

	// ApplyUndoSlot for a float member of `obj`.
	inline ComposeStep ApplyUndoRow(GameUndo& undo, ComposedAttribute& composed, SDK::UObject* obj, const void* owner, float& value,
	                                const std::string& row, bool active, float amount, ComposedAttribute::Mode mode, float minValue,
	                                float maxValue, const float* baseValue = nullptr)
	{
		return ApplyUndoSlot(undo, composed, obj, owner, &value, SlotKind::Float, value, row, active, amount, mode, minValue, maxValue,
		                     baseValue);
	}
}
