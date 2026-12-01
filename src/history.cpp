#include "history.h"
#include "context.h"
#include <utility>

namespace hui
{

History::~History()
{
	clear();
}

void History::push(const char* name, HistoryCallback undo, HistoryCallback redo, void* userData, HistoryDiscardCallback discard)
{
	HUI_ASSERT(undo);
	HUI_ASSERT(redo);

	truncateRedo();

	HistoryEntry entry;

	entry.name = name ? name : "";
	entry.undo = undo;
	entry.redo = redo;
	entry.userData = userData;
	entry.discard = discard;
	m_entries.push_back(std::move(entry));
	m_position = m_entries.size();

	if (m_maxEntries > 0 && m_entries.size() > m_maxEntries)
	{
		size_t removeCount = m_entries.size() - m_maxEntries;

		for (size_t i = 0; i < removeCount; ++i)
		{
			discardEntry(m_entries.front());
			m_entries.pop_front();
		}

		m_position = m_position >= removeCount ? m_position - removeCount : 0;
	}
}

bool History::undo()
{
	if (!canUndo())
		return false;

	--m_position;

	const HistoryEntry& entry = m_entries[m_position];
	HistoryCallback undoCallback = entry.undo;
	void* userData = entry.userData;

	if (undoCallback)
		undoCallback(userData);

	return true;
}

bool History::redo()
{
	if (!canRedo())
		return false;

	const HistoryEntry& entry = m_entries[m_position];
	HistoryCallback redoCallback = entry.redo;
	void* userData = entry.userData;

	++m_position;

	if (redoCallback)
		redoCallback(userData);

	return true;
}

bool History::canUndo() const
{
	return m_position > 0;
}

bool History::canRedo() const
{
	return m_position < m_entries.size();
}

void History::clear()
{
	for (auto& entry : m_entries)
		discardEntry(entry);

	m_entries.clear();
	m_position = 0;
}

void History::setMaxEntries(u32 maxEntries)
{
	m_maxEntries = maxEntries;

	if (m_maxEntries == 0)
		return;

	// drop the farthest redoable entries first, so the next redo action is preserved
	while (m_entries.size() > m_maxEntries && m_entries.size() > m_position)
	{
		discardEntry(m_entries.back());
		m_entries.pop_back();
	}

	// drop the oldest applied entries
	while (m_entries.size() > m_maxEntries)
	{
		discardEntry(m_entries.front());
		m_entries.pop_front();

		if (m_position > 0)
			--m_position;
	}
}

u32 History::getMaxEntries() const
{
	return m_maxEntries;
}

u32 History::getUndoCount() const
{
	return (u32)m_position;
}

u32 History::getRedoCount() const
{
	return (u32)(m_entries.size() - m_position);
}

u32 History::getCount() const
{
	return (u32)m_entries.size();
}

u32 History::getPosition() const
{
	return (u32)m_position;
}

const char* History::getEntryName(u32 index) const
{
	if (index >= m_entries.size())
		return "";

	return m_entries[index].name.c_str();
}

const char* History::getUndoName() const
{
	if (!canUndo())
		return "";

	return m_entries[m_position - 1].name.c_str();
}

const char* History::getRedoName() const
{
	if (!canRedo())
		return "";

	return m_entries[m_position].name.c_str();
}

void History::discardEntry(HistoryEntry& entry)
{
	HistoryDiscardCallback discard = entry.discard;
	void* userData = entry.userData;

	entry.discard = nullptr;
	entry.undo = nullptr;
	entry.redo = nullptr;
	entry.userData = nullptr;

	if (discard)
		discard(userData);
}

void History::truncateRedo()
{
	while (m_entries.size() > m_position)
	{
		discardEntry(m_entries.back());
		m_entries.pop_back();
	}
}

void historyPush(const char* name, HistoryCallback undo, HistoryCallback redo, void* userData, HistoryDiscardCallback discard)
{
	ctx->history.push(name, undo, redo, userData, discard);
}

bool historyUndo()
{
	return ctx->history.undo();
}

bool historyRedo()
{
	return ctx->history.redo();
}

bool historyCanUndo()
{
	return ctx->history.canUndo();
}

bool historyCanRedo()
{
	return ctx->history.canRedo();
}

void historyClear()
{
	ctx->history.clear();
}

void historySetMaxEntries(u32 maxEntries)
{
	ctx->history.setMaxEntries(maxEntries);
}

u32 historyGetMaxEntries()
{
	return ctx->history.getMaxEntries();
}

u32 historyGetUndoCount()
{
	return ctx->history.getUndoCount();
}

u32 historyGetRedoCount()
{
	return ctx->history.getRedoCount();
}

u32 historyGetCount()
{
	return ctx->history.getCount();
}

u32 historyGetPosition()
{
	return ctx->history.getPosition();
}

const char* historyGetEntryName(u32 index)
{
	return ctx->history.getEntryName(index);
}

const char* historyGetUndoName()
{
	return ctx->history.getUndoName();
}

const char* historyGetRedoName()
{
	return ctx->history.getRedoName();
}

}
