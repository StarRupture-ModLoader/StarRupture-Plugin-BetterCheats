#pragma once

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

	// Releasing or resetting a row does not clear the pair: the game's save may still hold the
	// changed value. Only the next applied change replaces it, by NoteWrite starting a new list
	// after a Restored result cleared this one.
}
