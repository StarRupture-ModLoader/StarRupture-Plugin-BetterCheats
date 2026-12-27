#pragma once

#include "cheat_math.h"
#include "json.hpp"

#include <cstdint>

// The saved pair for the four values the game writes into its own save file (Move Speed, its
// minimum and maximum, Max Energy): the stock value and a short list of the distinct values
// this mod has written for that field. Pure: no game types, no I/O, no globals, so
// tests/stock_pair_test.cpp builds it without the game.
//
// Why a list and not only the last value written: a crash between saving the pair and the game
// write of a re-apply leaves the game one value off the pair, and a game save made earlier can
// hold any value of the series. The live value is compared with all of them.
namespace BetterCheats::Handover
{
	constexpr int kStockPairMax = 16;

	struct StockPair
	{
		bool  valid                  = false;
		float stock                  = 0.0f;
		float written[kStockPairMax] = {};
		int   count                  = 0; // oldest first

		bool Has(float v) const
		{
			for (int i = 0; i < count; ++i)
				if (written[i] == v) return true;
			return false;
		}
	};

	// Rule 1: the pair is updated before the game value is, and goes to the file first. `stock`
	// is the undo entry's value before; a value already in the list is not added twice; a full
	// list drops its oldest.
	inline void NoteWrite(StockPair& pair, float stock, float value)
	{
		pair.valid = true;
		pair.stock = stock;
		if (pair.Has(value)) return;
		if (pair.count == kStockPairMax)
		{
			for (int i = 1; i < kStockPairMax; ++i)
				pair.written[i - 1] = pair.written[i];
			--pair.count;
		}
		pair.written[pair.count++] = value;
	}

	enum class PairOutcome : uint8_t
	{
		EntryWins, // the value has an undo entry: the pair is not looked at
		NoPair,
		Restored, // the live value was one of ours: stock goes back
		Found,    // matches none of ours: the game changed it, record it as found
	};

	struct PairResult
	{
		PairOutcome outcome   = PairOutcome::NoPair;
		float       restoreTo = 0.0f;  // meaningful for Restored
		bool        clear     = false; // true: drop the list after a restore
	};

	// Once for each new character, and only when the value has no undo entry.
	inline PairResult CheckPair(bool hasEntry, const StockPair& pair, float live)
	{
		PairResult r;
		if (hasEntry)
		{
			r.outcome = PairOutcome::EntryWins;
			return r;
		}
		if (!pair.valid) return r;
		if (pair.Has(live))
		{
			r.outcome   = PairOutcome::Restored;
			r.restoreTo = pair.stock;
			r.clear     = true;
			return r;
		}
		r.outcome = PairOutcome::Found;
		return r;
	}

	// The pair as the session file keeps it: {"stock": 1.0, "written": [1.5, 2.0]}. A pair with
	// an empty list is cleared; it reads back as not valid.
	inline nlohmann::json PairToJson(const StockPair& pair)
	{
		nlohmann::json list = nlohmann::json::array();
		for (int i = 0; i < pair.count; ++i)
			list.push_back(pair.written[i]);
		return { { "stock", pair.stock }, { "written", list } };
	}

	// Anything that is not that shape, or has no written value, is a pair that is not valid.
	inline StockPair PairFromJson(const nlohmann::json& j)
	{
		StockPair pair;
		if (!j.is_object()) return pair;
		const auto stock   = j.find("stock");
		const auto written = j.find("written");
		if (stock == j.end() || !stock->is_number() || written == j.end() || !written->is_array()) return pair;
		pair.stock = stock->get<float>();
		for (const nlohmann::json& v : *written)
		{
			if (!v.is_number()) continue;
			const float f = v.get<float>();
			if (pair.Has(f)) continue;
			if (pair.count == kStockPairMax) break;
			pair.written[pair.count++] = f;
		}
		pair.valid = pair.count > 0;
		return pair;
	}

	// The old per-row file record (stored flag, the game's value before our write, the value we
	// wrote) as a pair with one written value. Not valid when the record was not stored.
	inline StockPair PairFromOldRecord(bool stored, float game, float written)
	{
		StockPair pair;
		if (!stored) return pair;
		pair.valid      = true;
		pair.stock      = game;
		pair.written[0] = written;
		pair.count      = 1;
		return pair;
	}

	// An old per-row record of a scaled curve: by how much the live points were scaled, so that
	// UndoScaleByRatio puts them back. 1 when the record does not apply (not stored, or the curve
	// holds some other value now).
	inline float OldCurveRatio(bool stored, float game, float written, float live)
	{
		if (!stored || live != written || live == 0.0f || game == 0.0f) return 1.0f;
		return live / game;
	}

	inline void ClearPair(StockPair& pair)
	{
		pair.valid = false;
		pair.count = 0;
	}

	// What an earlier version left in a raw field. It kept the field's stock value in the session
	// file (`baseline`) and wrote baseline * multiplier into the game; a game closed with the row
	// on holds that product. When the live value is still that product (a whole number for a
	// count) and the multiplier is not 1.0, the baseline goes back, once. Anything else is the
	// game's own value and is left alone.
	struct OldBaselineRepair
	{
		bool  restore   = false;
		float restoreTo = 0.0f;
	};

	inline OldBaselineRepair RepairFromOldBaseline(bool captured, float baseline, float multiplier, float live, bool wholeNumber)
	{
		OldBaselineRepair r;
		if (!captured || !DiffersFromDefault(multiplier, 1.0f)) return r;
		float written = baseline * multiplier;
		if (wholeNumber) written = static_cast<float>(static_cast<int>(written + 0.5f));
		if (live != written) return r;
		r.restore   = true;
		r.restoreTo = baseline;
		return r;
	}

	// Releasing or resetting a row does not clear the pair: the game's save may still hold the
	// changed value. Only the next applied change replaces it, by NoteWrite starting a new list
	// after a Restored result cleared this one.
}
