#pragma once
#include "types.h"
#include <cstddef>
#include <deque>
#include <string>

namespace hui
{

// A single undoable action stored by the history
struct HistoryEntry
{
	std::string name;
	HistoryCallback undo = nullptr;
	HistoryCallback redo = nullptr;
	HistoryDiscardCallback discard = nullptr;
	void* userData = nullptr;
};

// Generic undo / redo history, a list of actions with a position marking how many are applied
struct History
{
	History() = default;
	~History();

	History(const History&) = delete;
	History& operator = (const History&) = delete;

	// Add a new action, truncating the redoable entries
	void push(const char* name, HistoryCallback undo, HistoryCallback redo, void* userData, HistoryDiscardCallback discard);

	// Revert the last applied action, returns false if there is nothing to undo
	bool undo();

	// Reapply the last reverted action, returns false if there is nothing to redo
	bool redo();

	bool canUndo() const;
	bool canRedo() const;

	// Remove all entries, calling the discard callbacks
	void clear();

	// Set the maximum entry count, zero means unlimited
	void setMaxEntries(u32 maxEntries);

	u32 getMaxEntries() const;
	u32 getUndoCount() const;
	u32 getRedoCount() const;
	u32 getCount() const;
	u32 getPosition() const;

	// Get the entry name by index, the oldest entry has index zero
	const char* getEntryName(u32 index) const;
	const char* getUndoName() const;
	const char* getRedoName() const;

private:
	// Call the discard callback of an entry and reset it
	void discardEntry(HistoryEntry& entry);

	// Drop the entries after the current position
	void truncateRedo();

	std::deque<HistoryEntry> m_entries;
	std::size_t m_position = 0; // number of applied entries
	u32 m_maxEntries = 0; // unlimited until configured from the context settings
};

}
