#include "text_undo.h"
#include <algorithm>

namespace hui
{

TextUndoStack::TextUndoStack(std::size_t maxHistory) noexcept
	: m_maxHistory(maxHistory), m_history(), m_pos(npos)
{
}

void TextUndoStack::push(const State& state)
{
	// if there is redo history (m_pos not at end) truncate it.
	if (m_pos != npos && m_pos + 1 < m_history.size())
		m_history.erase(m_history.begin() + (m_pos + 1), m_history.end());

	m_history.push_back(state);

	// enforce max history length
	if (m_history.size() > m_maxHistory)
	{
		// drop the oldest entry
		m_history.erase(m_history.begin());
		// adjust position (current becomes last element)
		m_pos = m_history.size() - 1;
	}
	else
	{
		m_pos = m_history.size() - 1;
	}
}

void TextUndoStack::push(State&& state)
{
	if (m_pos != npos && m_pos + 1 < m_history.size())
		m_history.erase(m_history.begin() + (m_pos + 1), m_history.end());

	m_history.push_back(std::move(state));

	if (m_history.size() > m_maxHistory)
	{
		m_history.erase(m_history.begin());
		m_pos = m_history.size() - 1;
	}
	else
	{
		m_pos = m_history.size() - 1;
	}
}

void TextUndoStack::replaceCurrent(const State& state)
{
	if (m_history.empty() || m_pos == npos)
	{
		push(state);
		return;
	}

	if (m_pos + 1 < m_history.size())
		m_history.erase(m_history.begin() + (m_pos + 1), m_history.end());

	m_history[m_pos] = state;
}

void TextUndoStack::replaceCurrent(State&& state)
{
	if (m_history.empty() || m_pos == npos)
	{
		push(std::move(state));
		return;
	}

	if (m_pos + 1 < m_history.size())
		m_history.erase(m_history.begin() + (m_pos + 1), m_history.end());

	m_history[m_pos] = std::move(state);
}

bool TextUndoStack::canUndo() const noexcept
{
	return m_history.size() > 0 && m_pos != npos && m_pos > 0;
}

bool TextUndoStack::canRedo() const noexcept
{
	return m_history.size() > 0 && m_pos != npos && (m_pos + 1) < m_history.size();
}

std::optional<TextUndoStack::State> TextUndoStack::undo()
{
	if (!canUndo()) return std::nullopt;
	--m_pos;
	return m_history[m_pos];
}

std::optional<TextUndoStack::State> TextUndoStack::redo()
{
	if (!canRedo()) return std::nullopt;
	++m_pos;
	return m_history[m_pos];
}

std::optional<TextUndoStack::State> TextUndoStack::current() const noexcept
{
	if (m_history.empty() || m_pos == npos) return std::nullopt;
	return m_history[m_pos];
}

void TextUndoStack::clear() noexcept
{
	m_history.clear();
	m_pos = npos;
}

} // namespace hui