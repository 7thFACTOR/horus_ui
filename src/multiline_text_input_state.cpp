#include "multiline_text_input_state.h"
#include "util.h"
#include "font.h"
#include "context.h"
#include "theme.h"
#include <algorithm>

namespace hui
{
static bool asciiIsSpace(u32 c)
{
	return c == ' ' || (c >= '\t' && c <= '\r');
}

MultilineTextInputState::MultilineTextInputState()
{
	lines.push_back(Utf32String()); // start with one empty line

	// push initial empty snapshot so undo has something
	pushUndoSnapshot();

	// initialize coalescing state
	undoTypingActive = false;
	undoTypingLine = -1;
	undoTypingNextColumn = -1;
}

void MultilineTextInputState::pushUndoSnapshot(bool replaceCurrent)
{
	TextUndoStack::State snap;
	Utf32String joined;

	// join lines with '\n'
	joined.reserve(totalTextLength + (lines.size() > 0 ? lines.size()-1 : 0));

	for (size_t li = 0; li < lines.size(); ++li)
	{
		if (li)
			joined.push_back('\n');

		joined.insert(joined.end(), lines[li].begin(), lines[li].end());
	}

	snap.text = std::move(joined);
	snap.caretLine = currentLine;
	snap.caretColumn = caretColumn;

	if (replaceCurrent)
		undoStack.replaceCurrent(std::move(snap));
	else
		undoStack.push(std::move(snap));
}

void MultilineTextInputState::applyUndoSnapshot(const TextUndoStack::State& s)
{
	Utf32String cur;

	// restore text
	lines.clear();

	for (u32 ch : s.text)
	{
		if (ch == '\n')
		{
			lines.push_back(cur);
			cur.clear();
		}
		else
			cur.push_back(ch);
	}

	lines.push_back(cur);

	// clamp caret and drop the selection, snapshots do not store selection state
	currentLine = std::max<i32>(0, std::min<i32>((i32)lines.size() - 1, s.caretLine));
	caretColumn = std::max<i32>(0, std::min<i32>((i32)lines[currentLine].size(), s.caretColumn));
	undoTypingActive = false;
	deselect();
	clampCaretAndSelection();

	// recompute caches
	visualLines.clear();
	lineVisuals.resize(lines.size());
	
	if (lineStates.size() != lines.size())
		lineStates.resize(lines.size(), -1);
	
	caretVisualLineIndex = (size_t)-1;
	firstDirtyLine = 0;
	forceLayoutUpdate = true;
	textChanged = true;

	// recompute totalTextLength in utf-8 bytes
	size_t total = 0;
	
	for (size_t i = 0; i < lines.size(); ++i)
		total += utf8StringByteLength(lines[i]);
	
	if (lines.size() > 0)
		total += (lines.size() - 1);
	
	totalTextLength = total;

	if (totalTextLength > maxTextLength)
		truncateToMaxTextLength();

	forceRepaint();
}

void MultilineTextInputState::selectAll()
{
	selectionActive = true;
	selectionStartLine = 0;
	selectionStartColumn = 0;
	selectionEndLine = lines.size() - 1;
	selectionEndColumn = lines.back().size();
	currentLine = selectionEndLine;
	caretColumn = selectionEndColumn;
	selectAllOnFocus = false;
	// selecting breaks typing coalescing
	undoTypingActive = false;
}

void MultilineTextInputState::deselect()
{
	selectionActive = false;
	selectionStartLine = selectionStartColumn = 0;
	selectionEndLine = selectionEndColumn = 0;
	// explicit deselect breaks typing coalescing
	undoTypingActive = false;
}

void MultilineTextInputState::clampCaretAndSelection()
{
	if (lines.empty())
		lines.push_back(Utf32String());

	i32 lastLine = (i32)lines.size() - 1;
	currentLine = std::max(0, std::min(currentLine, lastLine));
	caretColumn = std::max(0, std::min(caretColumn, (i32)lines[currentLine].size()));

	selectionStartLine = std::max(0, std::min(selectionStartLine, lastLine));
	selectionEndLine = std::max(0, std::min(selectionEndLine, lastLine));
	selectionStartColumn = std::max(0, std::min(selectionStartColumn, (i32)lines[selectionStartLine].size()));
	selectionEndColumn = std::max(0, std::min(selectionEndColumn, (i32)lines[selectionEndLine].size()));
}

bool MultilineTextInputState::truncateToMaxTextLength()
{
	if (totalTextLength <= maxTextLength)
		return false;

	size_t used = 0;
	bool truncated = false;

	for (size_t li = 0; li < lines.size(); ++li)
	{
		auto& line = lines[li];
		size_t keep = 0;

		for (size_t ci = 0; ci < line.size(); ++ci)
		{
			u32 charBytes = utf8GlyphByteLength(line[ci]);

			if (used + charBytes > maxTextLength)
			{
				truncated = true;
				break;
			}

			used += charBytes;
			keep++;
		}

		if (keep < line.size())
			line.erase(line.begin() + keep, line.end());

		if (truncated)
		{
			if (lines.size() > li + 1)
				lines.resize(li + 1);

			break;
		}

		if (li + 1 < lines.size())
		{
			if (used + 1 > maxTextLength)
			{
				lines.resize(li + 1);
				truncated = true;
				break;
			}

			used += 1; // newline separator
		}
	}

	if (!truncated)
		return false;

	totalTextLength = used;
	clampCaretAndSelection();
	undoTypingActive = false;
	undoTypingLine = -1;
	undoTypingNextColumn = -1;
	visualLines.clear();
	lineVisuals.resize(lines.size());

	if (lineStates.size() != lines.size())
		lineStates.resize(lines.size(), -1);

	caretVisualLineIndex = (size_t)-1;
	firstDirtyLine = 0;
	forceLayoutUpdate = true;
	return true;
}

bool MultilineTextInputState::deleteSelection()
{
	// deletion of a selection is a non-typing operation: break any typing coalescing
	undoTypingActive = false;

	if (!selectionActive)
		return false;

	// normalize selection
	i32 startLine = selectionStartLine;
	i32 startCol = selectionStartColumn;
	i32 endLine = selectionEndLine;
	i32 endCol = selectionEndColumn;

	if (startLine > endLine || (startLine == endLine && startCol > endCol))
	{
		std::swap(startLine, endLine);
		std::swap(startCol, endCol);
	}

	// calculate deleted utf-8 byte length BEFORE modifying lines
	size_t deletedCount = 0;
	
	if (startLine == endLine)
	{
		deletedCount = utf8StringByteLength(lines[startLine], startCol, endCol);
	}
	else
	{
		deletedCount = utf8StringByteLength(lines[startLine], startCol, lines[startLine].size())
			+ utf8StringByteLength(lines[endLine], 0, endCol)
			+ (endLine - startLine);

		for (i32 i = startLine + 1; i < endLine; i++)
			deletedCount += utf8StringByteLength(lines[i]);
	}

	if (deletedCount == 0)
	{
		deselect();
		return false;
	}

	if (deletedCount > totalTextLength)
		totalTextLength = 0;
	else
		totalTextLength -= deletedCount;

	if (startLine == endLine)
	{
		// single line deletion
		lines[startLine].erase(lines[startLine].begin() + startCol, lines[startLine].begin() + endCol);
		markLineDirty(startLine);
	}
	else
	{
		// multi-line deletion
		// keep text before selection on start line and text after selection on end line
		Utf32String remainingText = Utf32String(lines[startLine].begin(), lines[startLine].begin() + startCol);
		Utf32String afterSelection(lines[endLine].begin() + endCol, lines[endLine].end());
		remainingText.insert(remainingText.end(), afterSelection.begin(), afterSelection.end());

		// remove all lines in between
		lines.erase(lines.begin() + startLine, lines.begin() + endLine + 1);
		lines.insert(lines.begin() + startLine, remainingText);

		// synchronize other per-line caches
		if (lineVisuals.size() > (size_t)endLine)
		{
			lineVisuals.erase(lineVisuals.begin() + startLine, lineVisuals.begin() + endLine + 1);
			lineVisuals.insert(lineVisuals.begin() + startLine, std::vector<VisualLine>());
		}
		
		if (lineStates.size() > (size_t)endLine)
		{
			lineStates.erase(lineStates.begin() + startLine, lineStates.begin() + endLine + 1);
			lineStates.insert(lineStates.begin() + startLine, -1);
		}

		markLineDirty(startLine);
	}

	// prevent stale pointers: visualLines holds pointers into lineVisuals, clear and force recompute
	visualLines.clear();
	lineVisuals.resize(lines.size());
	
	if (lineStates.size() != lines.size())
		lineStates.resize(lines.size(), -1);
	
	caretVisualLineIndex = (size_t)-1;
	firstDirtyLine = 0;
	forceLayoutUpdate = true;
	currentLine = startLine;
	caretColumn = startCol;
	caretVisualLineIndex = (size_t)-1;
	deselect();
	textChanged = true;
	return true;
}

Utf32String MultilineTextInputState::getSelection()
{
	if (!selectionActive)
		return Utf32String();

	i32 startLine = selectionStartLine;
	i32 startCol = selectionStartColumn;
	i32 endLine = selectionEndLine;
	i32 endCol = selectionEndColumn;

	if (startLine > endLine || (startLine == endLine && startCol > endCol))
	{
		std::swap(startLine, endLine);
		std::swap(startCol, endCol);
	}

	if (startLine == endLine)
	{
		return Utf32String(lines[startLine].begin() + startCol, lines[startLine].begin() + endCol);
	}

	// multi-line selection
	Utf32String result;
	
	for (i32 i = startLine; i <= endLine; i++)
	{
		if (i == startLine)
		{
			Utf32String part(lines[i].begin() + startCol, lines[i].end());
			
			result.insert(result.end(), part.begin(), part.end());
		}
		else if (i == endLine)
		{
			Utf32String part(lines[i].begin(), lines[i].begin() + endCol);
			
			result.insert(result.end(), part.begin(), part.end());
		}
		else
		{
			result.insert(result.end(), lines[i].begin(), lines[i].end());
		}

		if (i < endLine)
			result.push_back('\n');
	}

	return result;
}

void MultilineTextInputState::clearText()
{
	undoTypingActive = false;

	lines.clear();
	lines.push_back(Utf32String());
	currentLine = 0;
	caretColumn = 0;
	deselect();
	scrollOffsetX = scrollOffsetY = 0;
	textChanged = true;
	totalTextLength = 0;
	markLineDirty(0);
	pushUndoSnapshot();
}

void MultilineTextInputState::insertTextAtCaret(const Utf32String& newText)
{
	if (newText.empty())
		return;

	size_t availableBytes = totalTextLength;

	if (selectionActive)
	{
		Utf32String selected = getSelection();

		if (!selected.empty())
		{
			size_t selectedBytes = utf8StringByteLength(selected);
			availableBytes = availableBytes > selectedBytes ? availableBytes - selectedBytes : 0;
		}
	}

	u32 firstRequiredBytes = 0;

	for (u32 ch : newText)
	{
		if (ch == '\r')
			continue;

		if (ch == '\n')
		{
			firstRequiredBytes = 1;
			break;
		}

		if (ch == '\t')
		{
			if (has(flags, MultilineTextInputFlags::SpacesOnTab) && ctx->settings.tabSize == 0)
				continue;

			firstRequiredBytes = 1;
			break;
		}

		firstRequiredBytes = utf8GlyphByteLength(ch);
		break;
	}

	if (firstRequiredBytes == 0 || availableBytes + firstRequiredBytes > maxTextLength)
		return;

	bool hadSelection = selectionActive;

	if (selectionActive)
		hadSelection = deleteSelection();

	caretVisualLineIndex = (size_t)-1;
	markLineDirty(currentLine);

	if (totalTextLength >= maxTextLength)
	{
		if (hadSelection)
		{
			undoTypingActive = false;
			pushUndoSnapshot();
		}

		return;
	}

	// decide whether this is a single-character typing insert that can be coalesced.
	bool isSingleCharTyping = (!hadSelection && newText.size() == 1 &&
		newText[0] != '\n' && newText[0] != '\r' && newText[0] != '\t');

	i32 startLineBefore = currentLine;
	i32 startColBefore = caretColumn;
	bool continuingTyping = isSingleCharTyping
		&& undoTypingActive
		&& undoTypingLine == startLineBefore
		&& startColBefore == undoTypingNextColumn;

	if (!isSingleCharTyping)
		undoTypingActive = false;

	bool insertedAny = false;

	// handle newlines in pasted text and character insertion
	for (u32 ch : newText)
	{
		// check limit
		if (totalTextLength >= maxTextLength)
			break;

		if (ch == '\r')
		{
			// ignore carriage return, wait for newline
			continue;
		}
		else if (ch == '\n')
		{
			// split line at caret and copy previous line indentation into the new line
			// compute indentation from the current line (leading spaces/tabs)
			size_t prevIndentCount = 0;
			Utf32String indentStr;

			if (currentLine < (i32)lines.size())
			{
				const auto& srcLine = lines[currentLine];
				size_t indentLimit = std::min<size_t>((size_t)std::max(caretColumn, 0), srcLine.size());

				for (size_t i = 0; i < indentLimit; ++i)
				{
					if (srcLine[i] == ' ' || srcLine[i] == '\t')
						prevIndentCount++;
					else
						break;
				}
				
				if (prevIndentCount > 0)
					indentStr = Utf32String(srcLine.begin(), srcLine.begin() + prevIndentCount);
			}

			// determine how many indent chars we can actually insert given maxTextLength
			size_t allowed = (totalTextLength >= maxTextLength) ? 0 : (maxTextLength - totalTextLength);
			
			if (allowed == 0)
				break;

			// newline itself consumes 1
			// compute how many indent chars we can add (may be 0)
			size_t actualIndent = 0;
			
			if (allowed <= 1)
			{
				actualIndent = 0;
			}
			else
			{
				size_t want = prevIndentCount;
				size_t can = allowed - 1; // reserve 1 for newline
				actualIndent = std::min(want, can);
			}

			// build remaining text (text after caret) from original line
			Utf32String remaining(lines[currentLine].begin() + caretColumn, lines[currentLine].end());

			// erase tail from current line
			lines[currentLine].erase(lines[currentLine].begin() + caretColumn, lines[currentLine].end());

			// insert new line with indentation (partial if truncated by max length)
			currentLine++;
		
			Utf32String newLine;
			
			if (actualIndent > 0)
			{
				newLine.insert(newLine.end(), indentStr.begin(), indentStr.begin() + actualIndent);
			}
			
			newLine.insert(newLine.end(), remaining.begin(), remaining.end());
			lines.insert(lines.begin() + currentLine, newLine);

			if (lineVisuals.size() > (size_t)currentLine - 1)
			{
				lineVisuals.insert(lineVisuals.begin() + currentLine, std::vector<VisualLine>());
			}

			if (lineStates.size() > (size_t)currentLine - 1)
			{
				lineStates.insert(lineStates.begin() + currentLine, -1);
			}

			// place caret after inserted indentation
			caretColumn = (i32)actualIndent;

			// account for inserted newline + indentation in total length
			totalTextLength += 1 + actualIndent;
			insertedAny = true;
		}
		else if (ch == '\t')
		{
			if (has(flags, MultilineTextInputFlags::SpacesOnTab))
			{
				u32 tabSize = ctx->settings.tabSize;

				// expand tab to N spaces
				for (u32 k = 0; k < tabSize; k++)
				{
					if (totalTextLength >= maxTextLength)
						break;

					lines[currentLine].insert(lines[currentLine].begin() + caretColumn, ' ');
					caretColumn++;
					totalTextLength++;
					insertedAny = true;
				}
			}
			else
			{
				lines[currentLine].insert(lines[currentLine].begin() + caretColumn, '\t');
				caretColumn++;
				totalTextLength++;
				insertedAny = true;
			}
		}
		else
		{
			u32 charBytes = utf8GlyphByteLength(ch);

			if (totalTextLength + charBytes > maxTextLength)
				break;

			lines[currentLine].insert(lines[currentLine].begin() + caretColumn, ch);
			caretColumn++;
			totalTextLength += charBytes;
			insertedAny = true;
		}
	}

	// snapshots store the post-edit state so undo/redo can move through real states.
	// continuous single-char typing updates the current snapshot instead of adding entries.
	if (isSingleCharTyping && insertedAny)
	{
		if (continuingTyping)
		{
			undoTypingNextColumn = caretColumn;
			pushUndoSnapshot(true);
		}
		else
		{
			undoTypingActive = true;
			undoTypingLine = startLineBefore;
			undoTypingNextColumn = caretColumn;
			pushUndoSnapshot();
		}
	}
	else if (hadSelection || insertedAny)
	{
		undoTypingActive = false;
		pushUndoSnapshot();
	}

	// prevent stale pointers: visualLines holds pointers into lineVisuals, clear and force recompute
	visualLines.clear();
	lineVisuals.resize(lines.size());

	if (lineStates.size() != lines.size())
		lineStates.resize(lines.size(), -1);

	caretVisualLineIndex = (size_t)-1;
	firstDirtyLine = 0;
	forceLayoutUpdate = true;

	if (insertedAny || hadSelection)
		textChanged = true;
}

Point MultilineTextInputState::getCaretScreenPosition()
{
	auto* elemState = ctx->theme ? &ctx->theme->getElement(WidgetElementId::MultilineTextInputBody).normalState() : nullptr;
	Font* font = this->font ? this->font : (elemState ? elemState->font : nullptr);

	if (!font || lines.empty())
		return Point(clipRect.x, clipRect.y);

	f32 lineHeight = font->getMetrics().height;
	size_t foundVisualLine = caretVisualLineIndex;
	bool cacheValid = foundVisualLine != (size_t)-1 && foundVisualLine < visualLines.size()
		&& visualLines[foundVisualLine]->logicalLineIndex == currentLine;

	if (cacheValid)
	{
		const auto vl = visualLines[foundVisualLine];
		bool isLastSegment = foundVisualLine + 1 >= visualLines.size()
			|| visualLines[foundVisualLine + 1]->logicalLineIndex != currentLine;
		i32 segmentEnd = vl->startColumn + vl->length;

		cacheValid = caretColumn >= vl->startColumn
			&& (caretColumn < segmentEnd
				|| (caretColumn == segmentEnd && (isLastSegment || caretPreferLineEnd)));
	}

	if (!cacheValid)
	{
		foundVisualLine = (size_t)-1;

		// fallback: search if cache is invalid
		auto it = std::lower_bound(visualLines.begin(), visualLines.end(), currentLine, 
			[](const VisualLine* vl, i32 lineIdx) {
				return vl->logicalLineIndex < lineIdx;
			});

		if (it != visualLines.end() && (*it)->logicalLineIndex == currentLine)
		{
			size_t startIdx = std::distance(visualLines.begin(), it);
			
			foundVisualLine = startIdx;

			// check if we need to refine for wrapped lines
			for (size_t i = startIdx; i < visualLines.size() && visualLines[i]->logicalLineIndex == currentLine; ++i)
			{
				const auto vl = visualLines[i];
				bool isLastSegment = true;
				
				if (i + 1 < visualLines.size() && visualLines[i + 1]->logicalLineIndex == currentLine)
					isLastSegment = false;

				if (caretColumn >= vl->startColumn && caretColumn < vl->startColumn + vl->length)
				{
					foundVisualLine = i;
					break;
				}

				if (caretColumn == vl->startColumn + vl->length)
				{
					if (isLastSegment || caretPreferLineEnd)
					{
						foundVisualLine = i;
						break;
					}
				}
			}
		}
	}

	if (foundVisualLine == (size_t)-1 && !visualLines.empty())
	{
		if (currentLine >= (i32)lines.size())
		{
			foundVisualLine = visualLines.size() - 1;
		}
		else
		{
			for (i32 i = (i32)visualLines.size() - 1; i >= 0; i--)
			{
				if (visualLines[i]->logicalLineIndex == currentLine)
				{
					foundVisualLine = (size_t)i;
					break;
				}
			}
		}
	}

	if (foundVisualLine == (size_t)-1)
	{
		return Point(clipRect.x - scrollOffsetX, clipRect.y - scrollOffsetY);
	}

	const auto vl = visualLines[foundVisualLine];
	i32 relCaret = caretColumn - vl->startColumn;
	
	if (relCaret < 0)
		relCaret = 0;

	if (relCaret > vl->length)
		relCaret = vl->length;

	i32 logicalLine = std::clamp(vl->logicalLineIndex, 0, (i32)lines.size() - 1);
	f32 xOffset = calculateTextSegmentWidth(font, lines[logicalLine], vl->startColumn, relCaret, vl->logicalLineIndex);

	return Point(
		clipRect.x + xOffset - scrollOffsetX,
		clipRect.y + (f32)foundVisualLine * lineHeight - scrollOffsetY
	);
}

f32 MultilineTextInputState::calculateTextSegmentWidth(Font* font, const Utf32String& line, i32 startCol, i32 length, i32 logicalLineIndex)
{
	if (length <= 0)
		return 0.0f;

	if (!font)
		return 0.0f;

	// determine starting state
	i32 currentState = -1;

	if (lineStates.size() > logicalLineIndex && logicalLineIndex >= 0)
		currentState = lineStates[logicalLineIndex];

	// fast-forward state if needed
	if (startCol > 0 && !rules32.empty())
	{
		// scan from 0 to startCol
		for (i32 c = 0; c < startCol;)
		{
			if (currentState != -1)
			{
				const auto& endKw = rules32[currentState].end;

				if (endKw.empty())
				{
					currentState = -1;
					break;
				} // eol

				bool match = true;
				
				// check match at c
				if (c + endKw.size() <= line.size())
				{
					for (size_t k = 0; k < endKw.size(); k++)
						if (line[c + k] != endKw[k])
						{
							match = false;
							break;
						}
				}
				else
				{
					match = false;
				}

				if (match)
				{
					// check escape
					bool escaped = false;
					const auto& escKw = rules32[currentState].escape;
				
					if (!escKw.empty())
					{
						size_t escCount = 0;
						size_t backIdx = c;

						while (backIdx >= escKw.size())
						{
							backIdx -= escKw.size();
							bool escMatch = true;
							
							for (size_t k = 0; k < escKw.size(); k++)
								if (line[backIdx+k] != escKw[k])
								{
									escMatch = false;
									break;
								}

							if (escMatch)
								escCount++;
							else
								break;
						}

						if (escCount % 2 != 0)
							escaped = true;
					}

					if (!escaped)
					{
						c += endKw.size();
						currentState = -1;
						continue;
					}
				}
				c++;
			}
			else
			{
				i32 bestRule = -1;
			
				// check rule starts
				for (u32 r = 0; r < rules32.size(); r++)
				{
					const auto& startKw = rules32[r].begin;
				
					if (startKw.empty())
						continue;

					if (c + startKw.size() > line.size())
						continue;

					bool match = true;
					
					for (size_t k = 0; k < startKw.size(); k++)
					{
						if (line[c + k] != startKw[k])
						{
							match = false;
							break;
						}
					}

					if (match)
					{
						bestRule = (i32)r;
						break;
					}
				}

				if (bestRule != -1)
				{
					currentState = bestRule;
					c += rules32[bestRule].begin.size();
				}
				else
				{
					c++;
				}
			}
		}
	}

	// now measure from startCol to startCol + length
	f32 totalWidth = 0.0f;
	i32 endCol = startCol + length;

	if (endCol > line.size())
	{
		endCol = (i32)line.size();
	}

	for (i32 c = startCol; c < endCol;)
	{
		size_t segStart = c;
		size_t segEnd = endCol;
		bool advanceState = false;
		i32 nextState = currentState;

		if (currentState != -1)
		{
			const auto& endKw = rules32[currentState].end;

			if (endKw.empty())
			{
				segEnd = endCol;
			}
			else
			{
				// search for endKw
				size_t matchPos = std::string::npos;

				for (size_t i = c; i + endKw.size() <= endCol; i++)
				{
					bool found = true;

					for (size_t k = 0; k < endKw.size(); k++)
					{
						if (line[i + k] != endKw[k])
						{
							found = false;
							break;
						}
					}

					if (found)
					{
						// check escape
						bool escaped = false;
						const auto& escKw = rules32[currentState].escape;
						
						if (!escKw.empty())
						{
							size_t escCount = 0;
							size_t backIdx = i;

							while (backIdx >= escKw.size())
							{
								bool escMatch = true;

								backIdx -= escKw.size();
							
								for (size_t k = 0; k < escKw.size(); k++)
								{
									if (line[backIdx + k] != escKw[k])
									{
										escMatch = false;
										break;
									}
								}

								if (escMatch)
									escCount++;
								else
									break;
							}

							if (escCount % 2 != 0)
								escaped = true;
						}

						if (!escaped)
						{
							matchPos = i;
							break;
						}
					}
				}

				if (matchPos != std::string::npos)
				{
					segEnd = matchPos + endKw.size();

					if (segEnd > endCol)
						segEnd = endCol;

					if (matchPos < endCol)
					{
						segEnd = matchPos + endKw.size();
						nextState = -1;
					}
				}
			}
		}
		else
		{
			// check keywords / ranges
			size_t bestPos = std::string::npos;
			i32 foundRule = -1;
			const Keyword32* foundKw = nullptr;

			for (u32 r = 0; r < rules32.size(); r++)
			{
				const auto& startKw = rules32[r].begin;

				if (startKw.empty())
					continue;
				
				size_t limit = (bestPos == std::string::npos) ? endCol : bestPos;
				
				if (c + startKw.size() > line.size())
					continue;

				for (size_t i = c; i + startKw.size() <= limit && i + startKw.size() <= line.size(); i++)
				{
					bool found = true;

					for (size_t k = 0; k < startKw.size(); k++)
					{
						if (line[i + k] != startKw[k])
						{
							found = false;
							break;
						}
					}
					
					if (found)
					{
						bestPos = i;
						foundRule = (i32)r;
						foundKw = nullptr;
						limit = bestPos;
						break;
					}
				}
			}

			if (!keywords32.empty())
			{
				size_t limit = (bestPos == std::string::npos) ? endCol : bestPos;
				
				for (u32 k = 0; k < keywords32.size(); k++)
				{
					const auto& kwStr = keywords32[k].keyword;
					
					if (c + kwStr.size() > limit)
						continue;

					for (size_t i = c; i + kwStr.size() <= limit && i + kwStr.size() <= line.size(); i++)
					{
                        if (i == bestPos && foundRule != -1)
							break; 
						
						bool match = true;
						
						for (size_t sub = 0; sub < kwStr.size(); sub++)
						{
							if (line[i + sub] != kwStr[sub])
							{
								match = false;
								break;
							}
						}
						
						if (match)
						{
							// boundary check unless keyword is a symbol
							bool bound = true;
							
							if (keywords32[k].type == KeywordInfo::Type::Delimiter)
							{
								bound = true;
							}
							else
							{
								if (i > 0)
								{ 
									u32 prev = line[i - 1];
									
									if ((prev >= 'a' && prev <= 'z') || (prev >= 'A' && prev <= 'Z') || (prev >= '0' && prev <= '9') || prev == '_')
										bound = false;
								}
								
								if (bound && i + kwStr.size() < line.size())
								{
									u32 next = line[i + kwStr.size()];
									
									if ((next >= 'a' && next <= 'z') || (next >= 'A' && next <= 'Z') || (next >= '0' && next <= '9') || next == '_')
										bound = false;
								}
							}

							if (bound)
							{
								if (i < bestPos || bestPos == std::string::npos)
								{
									bestPos = i;
									foundRule = -1;
									foundKw = &keywords32[k];
									limit = bestPos;
								}
								break;
							}
						}
					}
				}
			}

			if (bestPos != std::string::npos && bestPos < endCol)
			{
				if (bestPos > c)
				{
					segEnd = bestPos;
				}
				else
				{
					if (foundRule != -1)
					{
						currentState = foundRule;
						continue;
					}
					else if (foundKw)
					{
						segEnd = c + foundKw->keyword.size();
					}
				}
			}
		}

		size_t measureEnd = segEnd;
		
		if (measureEnd > (size_t)endCol)
			measureEnd = (size_t)endCol;
		
		if (measureEnd > segStart)
		{
			totalWidth += font->computeTextSize(line.data() + segStart, (u32)(measureEnd - segStart)).width;
		}

		c = (i32)segEnd; // advance to next segment (might be past endCol if token crossed, but checking loop condition)
		currentState = nextState;
	}

	return totalWidth;
}

// forward declaration so updateSyntaxHighlighting can call it
static u64 computeRulesHash(const RangeHighlight* rules, u32 count, const KeywordInfo* keywords, u32 keywordCount);

void MultilineTextInputState::computeScrollAmount()
{
	// ensure we have the latest scroll offset before calculations
	if (scrollId)
	{
		auto& scrollState = ctx->scrollViewState[scrollId];
		
		scrollOffsetX = scrollState.scrollOffset.x;
		scrollOffsetY = scrollState.scrollOffset.y;
	}

	Point caretPos = getCaretScreenPosition();
	auto* elemState = ctx->theme ? &ctx->theme->getElement(WidgetElementId::MultilineTextInputBody).normalState() : nullptr;
	Font* font = this->font ? this->font : (elemState ? elemState->font : nullptr);
	f32 lineHeight = font ? font->getMetrics().height : 20.0f;

	// horizontal scrolling
	if (caretPos.x < clipRect.x)
		scrollOffsetX -= (clipRect.x - caretPos.x) + 10;
	else if (caretPos.x > clipRect.right())
		scrollOffsetX += (caretPos.x - clipRect.right()) + 10;

	if (scrollOffsetX < 0)
		scrollOffsetX = 0;

	// vertical scrolling
	if (caretPos.y < clipRect.y)
		scrollOffsetY -= (clipRect.y - caretPos.y); // snap exactly to top
	else if (caretPos.y + lineHeight > clipRect.bottom())
		scrollOffsetY += (caretPos.y + lineHeight - clipRect.bottom()); // snap exactly to bottom

	if (scrollOffsetY < 0)
		scrollOffsetY = 0;

	// contextUpdate context scroll state and force repaint if changed
	if (scrollId)
	{
		auto& scrollState = ctx->scrollViewState[scrollId];
		
		if (scrollState.scrollOffset.y != scrollOffsetY || scrollState.scrollOffset.x != scrollOffsetX)
		{
			scrollState.scrollOffset.x = scrollOffsetX;
			scrollState.scrollOffset.y = scrollOffsetY;
			// also contextUpdate the axis-specific state which ScrollView logic relies on
			scrollState.horizontal.scrollOffset = scrollOffsetX;
			scrollState.vertical.scrollOffset = scrollOffsetY;
			forceRepaint();
		}
	}
}

void MultilineTextInputState::ensureCaretVisible()
{
	if (textChanged && lastLayoutWidth > 0 && ctx->theme)
	{
		Font* font = this->font ? this->font : ctx->theme->getElement(WidgetElementId::MultilineTextInputBody).normalState().font;
		
		if (font)
		{
			computeVisualLines(font, lastLayoutWidth, nullptr, 0, nullptr, 0);
		}
	}

	computeScrollAmount();
}

i32 MultilineTextInputState::getCharIndexAtPoint(const Point& pt)
{
	// sync scroll offset from context if available
	if (scrollId)
	{
		auto& scrollState = ctx->scrollViewState[scrollId];
		scrollOffsetX = scrollState.scrollOffset.x;
		scrollOffsetY = scrollState.scrollOffset.y;
	}

	Font* font = this->font ? this->font : (ctx->theme ? ctx->theme->getElement(WidgetElementId::MultilineTextInputBody).normalState().font : nullptr);
	
	if (!font || visualLines.empty())
		return 0;

	f32 lineHeight = font->getMetrics().height;

	// ensure adjustedY is at least 0 to prevent negative line indexing
	f32 adjustedY = pt.y + scrollOffsetY - clipRect.y;
	
	if (adjustedY < 0)
		adjustedY = 0;

	i32 visualLineIdx = (i32)(adjustedY / lineHeight);

	if (visualLineIdx < 0)
		visualLineIdx = 0;
	
	if (visualLineIdx >= visualLines.size())
		visualLineIdx = (i32)visualLines.size() - 1;

	const auto vl = visualLines[visualLineIdx];
	currentLine = vl->logicalLineIndex;

	// find column within this visual segment
	f32 adjustedX = pt.x + scrollOffsetX;

	// the text on this visual line is a substring of logical line
	const auto& lineText = lines[currentLine];

	// optimization: only measure the substring for this visual line
	Utf32String segmentText(lineText.begin() + vl->startColumn, lineText.begin() + vl->startColumn + vl->length);

	// using binary search or linear scan for character position?
	// linear scan is acceptable for now.
	for (size_t i = 0; i <= segmentText.size(); i++)
	{
		Utf32String substr(segmentText.begin(), segmentText.begin() + i);
		FontTextSize size = font->computeTextSize(substr.data(), (u32)substr.size());

		if (clipRect.x + size.width >= adjustedX)
		{
			// found split point
			// closer to this char or the previous one?
			// standard behavior is hit testing.
			i32 relCol = (i > 0) ? (i32)i - 1 : 0;
			// check if click is past half width of char?
			// ignoring half-width check for simplicity to match previous style
			caretColumn = vl->startColumn + relCol;
			caretVisualLineIndex = (size_t)visualLineIdx;

			return caretColumn;
		}
	}

	// if past end of visual line's content, place at end of visual line
	caretColumn = vl->startColumn + vl->length;
	caretVisualLineIndex = (size_t)visualLineIdx; // contextUpdate cache immediately on click
	
	return caretColumn;
}

void MultilineTextInputState::computeVisualLines(Font* font, f32 availableWidth, const RangeHighlight* rules, u32 ruleCount, const KeywordInfo* keywords, u32 keywordCount)
{
	if (!font || lines.empty())
	{
		visualLines.clear();
		lineVisuals.clear();
		maxLineWidth = 0.0f;
		caretVisualLineIndex = (size_t)-1;
		
		return;
	}

	// ensure syntax rule caches are up-to-date when caller passed rules/keywds.
	// calculateSegments relies on owned rules32/keywords32 populated by updateSyntaxHighlighting.
	if (rules != nullptr || keywords != nullptr)
		updateSyntaxHighlighting(rules, ruleCount, keywords, keywordCount);

	bool widthChanged = std::abs(lastLayoutWidth - availableWidth) > 0.1f;
	
	if (widthChanged || lineVisuals.empty() || forceLayoutUpdate)
	{
		lineVisuals.clear();
		lineVisuals.resize(lines.size());
		firstDirtyLine = 0;
		lastLayoutWidth = availableWidth;
	}

	if (lineVisuals.size() != lines.size())
	{
		lineVisuals.resize(lines.size());
		// markLineDirty should have been called by mutation methods
	}

	if (firstDirtyLine == -1 && !visualLines.empty() && !forceLayoutUpdate)
		return;

	i32 lines_processed = 0;
	i32 start = (firstDirtyLine == -1) ? 0 : firstDirtyLine;
	bool isWrapping = has(flags, MultilineTextInputFlags::WordWrap);

	for (size_t i = start; i < lines.size(); ++i)
	{
		lines_processed++;
		const Utf32String& line = lines[i];

		// ensure we operate on the per-logical-line visuals container
		auto& visuals = lineVisuals[i];

		// for stable stop, keep track of what we had
		std::vector<VisualLine> oldVisuals = visuals;
		visuals.clear();

		if (!isWrapping)
		{
			VisualLine vl;
			
			vl.logicalLineIndex = (i32)i;
			vl.startColumn = 0;
			vl.length = (i32)line.size();
			vl.width = font->computeTextSize(line.data(), (u32)line.size()).width;
			visuals.push_back(vl);
		}
		else if (line.empty())
		{
			VisualLine vl;
			
			vl.logicalLineIndex = (i32)i;
			vl.startColumn = 0;
			vl.length = 0;
			vl.width = 0;
			visuals.push_back(vl);
		}
		else
		{
			i32 currentStart = 0;
			
			while (currentStart < (i32)line.size())
			{
				i32 remaining = (i32)line.size() - currentStart;
				i32 low = 1;
				i32 high = remaining;
				i32 fitLength = 0;

				while (low <= high)
				{
					i32 mid = low + (high - low) / 2;
					f32 w = font->computeTextSize(line.data() + currentStart, (u32)mid).width;
					
					if (w <= availableWidth)
					{
						fitLength = mid;
						low = mid + 1;
					}
					else
						high = mid - 1;
				}

				if (fitLength == 0 && remaining > 0) fitLength = 1;

				i32 lengthOnLine = fitLength;
				
				if (currentStart + fitLength < (i32)line.size())
				{
					i32 breakIdx = fitLength;
					bool foundBreak = false;
					
					for (i32 k = fitLength; k > 0; k--)
					{
						u32 ch = line[currentStart + k - 1];
						
						if (ch == ' ' || ch == '\t' || ch == '-')
						{
							breakIdx = k;
							foundBreak = true;
							break;
						}
					}

					if (foundBreak)
						lengthOnLine = breakIdx;
				}

				VisualLine vl;

				vl.logicalLineIndex = (i32)i;
				vl.startColumn = currentStart;
				vl.length = lengthOnLine;
				vl.width = font->computeTextSize(line.data() + currentStart, (u32)lengthOnLine).width;
				visuals.push_back(vl);
				currentStart += lengthOnLine;
			}
		}

		// calculate segments for the logical line
		tempSegments.clear();
		
		i32 initialState = (i < (size_t)lineStates.size()) ? lineStates[i] : -1;
		
		calculateSegments(line, initialState, tempSegments, rules, ruleCount, keywords, keywordCount);

		// distribute segments across visual lines
		for (auto& vl : visuals)
		{
			vl.segments.clear();
			
			i32 vlEnd = vl.startColumn + vl.length;
			i32 currentPos = 0;

			for (const auto& seg : tempSegments)
			{
				i32 segEnd = currentPos + seg.length;
				// does this segment overlap with the visual line?
				i32 overlapStart = std::max(vl.startColumn, currentPos);
				i32 overlapEnd = std::min(vlEnd, segEnd);

				if (overlapStart < overlapEnd)
				{
					VisualSegment vseg;
					
					vseg.length = overlapEnd - overlapStart;
					vseg.color = seg.color;
					vl.segments.push_back(vseg);
				}

				currentPos = segEnd;
				
				if (currentPos >= vlEnd)
					break;
			}
		}

		// stable stop check
		if (firstDirtyLine != -1 && (i32)i > firstDirtyLine && visuals.size() == oldVisuals.size())
		{
			bool match = true;
			
			for (size_t v = 0; v < visuals.size(); v++)
			{
				if (visuals[v].startColumn != oldVisuals[v].startColumn ||
					visuals[v].length != oldVisuals[v].length ||
					std::abs(visuals[v].width - oldVisuals[v].width) > 0.01f ||
					visuals[v].segments.size() != oldVisuals[v].segments.size())
				{
					match = false;
					break;
				}

				// check segments
				if (v < oldVisuals.size() && visuals[v].segments.size() == oldVisuals[v].segments.size())
				{
					for (size_t s = 0; s < visuals[v].segments.size(); s++)
					{
						if (visuals[v].segments[s].length != oldVisuals[v].segments[s].length
							|| visuals[v].segments[s].color.getRgba() != oldVisuals[v].segments[s].color.getRgba())
						{
							match = false;
							break;
						}
					}
				}
				else
				{
					match = false;
				}

				if (!match)
					break;
			}

			if (match)
			{
				// stable, we can stop here
				break;
			}
		}
	}

	if (lines_processed > 0 || visualLines.empty())
	{
		// flatten results
		visualLines.clear();
		maxLineWidth = 0.0f;
		// do not reset caretVisualLineIndex to -1 here if we are returning early or not re-calculating!
		// it should persist if the layout is stable.
		caretVisualLineIndex = (size_t)-1;

		// pre-allocation to avoid re-allocs
		size_t estimatedTotal = lines.size();
		
		if (isWrapping)
			estimatedTotal = (size_t)(estimatedTotal * 1.2f);
		
		visualLines.reserve(estimatedTotal);

		for (size_t i = 0; i < lineVisuals.size(); ++i)
		{
			for (const auto& vl : lineVisuals[i])
			{
				visualLines.push_back(&vl); // store pointers to avoid O(N) vector copies!
		
				if (vl.width > maxLineWidth)
					maxLineWidth = vl.width;

				if (vl.logicalLineIndex == currentLine)
				{
					if (caretColumn >= vl.startColumn && caretColumn <= vl.startColumn + vl.length)
					{
						if (caretVisualLineIndex == (size_t)-1 || caretColumn == vl.startColumn)
							caretVisualLineIndex = visualLines.size() - 1;
					}
				}
			}
		}
	}
}

void MultilineTextInputState::updateSyntaxHighlighting(const RangeHighlight* rules, u32 count, const KeywordInfo* keywords, u32 keywordCount)
{
	u64 newHash = computeRulesHash(rules, count, keywords, keywordCount);

	// o(1) fast-path check: if rule contents match and text is clean and nothing is dirty, skip everything
	if (!textChanged
		&& newHash == lastRulesHash
		&& lineStates.size() == lines.size()
		&& firstDirtyLine == -1) // <- ensure we don't skip when there is dirty work
		return;

	u64 prevHash = lastRulesHash; // save previous hash to decide incremental vs full

	if (lineStates.size() != lines.size())
		lineStates.resize(lines.size(), -1);

	// convert rules/keywords to UTF-32 and copy the data we need; caller arrays may be temporary
	if (rules)
	{
		rules32.resize(count);
		
		for (u32 i = 0; i < count; i++)
		{
			ctx->settings.services.utf8To32(rules[i].beginKeyword, rules32[i].begin);
			ctx->settings.services.utf8To32(rules[i].endKeyword, rules32[i].end);
			ctx->settings.services.utf8To32(rules[i].escapeKeyword, rules32[i].escape);
			rules32[i].color = rules[i].color;
		}
	}
	else
	{
		rules32.clear();
	}

	if (keywords)
	{
		keywords32.clear();
		keywords32.reserve(keywordCount);

		for (u32 i = 0; i < keywordCount; i++)
		{
			if (!keywords[i].keyword || !keywords[i].keyword[0])
				continue;

			Keyword32 kw;
			ctx->settings.services.utf8To32(keywords[i].keyword, kw.keyword);
			kw.color = keywords[i].color;
			kw.type = keywords[i].type;
			keywords32.push_back(std::move(kw));
		}
	}
	else
	{
		keywords32.clear();
	}

	// if there are no lines, commit hash and return
	if (lines.empty())
	{
		lastRulesHash = newHash;
		return;
	}

	// if any rule is a multi-line range (end is not empty and not just '\n'),
	// we won't rely on incremental heuristics for correctness.
	bool hasMultilineRanges = false;
	
	for (const auto& r : rules32)
	{
		if (!r.end.empty())
		{
			// treat a single '\n' end as single-line; anything else can be multi-line
			if (!(r.end.size() == 1 && r.end[0] == '\n'))
			{
				hasMultilineRanges = true;
				break;
			}
		}
	}

	i32 start = 0;
	i32 currentState = -1;

	// decide incremental vs full rescan using previous hash (prevHash).
	// we only allow incremental seed when rules didn't change and there is a dirty region
	// and we don't have multi-line ranges (they make incremental seeding fragile).
	if (!hasMultilineRanges && prevHash == newHash && !lineStates.empty() && firstDirtyLine != -1)
	{
		// incremental: start one line earlier to preserve multi-line rule state
		start = std::max((i32)0, firstDirtyLine - 1);
		
		// seed currentState from previous line if available
		if (start > 0)
			currentState = lineStates[start - 1];
		else
			currentState = -1;
	}
	else
	{
		// full rescan needed: reset states
		start = 0;
		currentState = -1;
		std::fill(lineStates.begin(), lineStates.end(), -1);
	}

	// perform scan starting at 'start' and proceed to the end (no early incremental stop).
	for (size_t i = (size_t)start; i < lines.size(); ++i)
	{
		lineStates[i] = currentState;
		
		const Utf32String& line = lines[i];

		for (size_t c = 0; c < line.size(); )
		{
			// if inside a rule, check for end
			if (currentState != -1)
			{
				const auto& endKw = rules32[currentState].end;

				// handle empty end keyword as "end of line"
				if (endKw.empty())
				{
					currentState = -1;
					break;
				}

				bool match = true;
				
				if (c + endKw.size() > line.size())
					match = false;
				else
				{
					for (size_t k = 0; k < endKw.size(); k++) if (line[c + k] != endKw[k])
					{
						match = false;
						break;
					}

					if (match && !rules32[currentState].escape.empty())
					{
						// count consecutive escapes ending at c-1
						size_t escCount = 0;
						i32 backIdx = (i32)c;
						
						while (backIdx >= (i32)rules32[currentState].escape.size())
						{
							backIdx -= (i32)rules32[currentState].escape.size();
							bool escMatch = true;
							
							for (size_t k = 0; k < rules32[currentState].escape.size(); k++)
							{
								if (line[backIdx + k] != rules32[currentState].escape[k])
								{
									escMatch = false;
									break;
								}
							}
							
							if (escMatch)
								escCount++;
							else
								break;
						}

						if (escCount % 2 != 0)
							match = false;
					}
				}

				if (match)
				{
					c += endKw.size();
					currentState = -1;
				}
				else
					c++;
			}
			else
			{
				// check for rule starts
				i32 bestRule = -1;
				
				for (u32 r = 0; r < rules32.size(); r++)
				{
					const auto& startKw = rules32[r].begin;
					
					if (startKw.empty())
						continue;

					bool match = true;
					
					if (c + startKw.size() > line.size())
						match = false;
					else for (size_t k = 0; k < startKw.size(); k++) if (line[c + k] != startKw[k])
					{
						match = false;
						break;
					}
					
					if (match)
					{
						bestRule = (i32)r;
						break;
					}
				}

				if (bestRule != -1)
				{
					currentState = bestRule;
					c += rules32[bestRule].begin.size();
				}
				else
					c++;
			}
		}

		// if a rule is still open and its end is single-line, close it here
		if (currentState != -1)
		{
			if (rules32[currentState].end.empty() || (rules32[currentState].end.size() == 1 && rules32[currentState].end[0] == '\n'))
			{
				currentState = -1;
			}
		}
	}

	// commit the new rules hash after processing
	lastRulesHash = newHash;

	// ensure visual layout is recomputed and repainted so multi-line ranges contextUpdate immediately.
	// setting firstDirtyLine = 0 forces a full recompute.
	firstDirtyLine = 0;
	forceLayoutUpdate = true;
	forceRepaint();
}

void MultilineTextInputState::markLineDirty(i32 logicalLineIndex)
{
	if (logicalLineIndex < 0)
		return;
	
	if (firstDirtyLine == -1 || logicalLineIndex < firstDirtyLine)
		firstDirtyLine = logicalLineIndex;
}

void MultilineTextInputState::calculateSegments(const Utf32String& line, i32 initialState, std::vector<VisualSegment>& outSegments,
	const RangeHighlight* rules, u32 ruleCount, const KeywordInfo* keywords, u32 keywordCount)
{
	outSegments.clear();
	
	if (line.empty())
		return;

	i32 currentState = initialState;
	i32 lastSwitchPos = 0;
	Color defaultColor = ctx->theme ? ctx->theme->getElement(WidgetElementId::MultilineTextInputBody).normalState().textColor : Color::white;

	// helper to add segment
	auto appendSegment = [&](i32 end, Color color)
		{
			if (end > lastSwitchPos)
			{
				VisualSegment seg;
				
				seg.length = end - lastSwitchPos;
				seg.color = color;
				outSegments.push_back(seg);
				lastSwitchPos = end;
			}
		};

	for (size_t c = 0; c < line.size(); )
	{
		i32 oldState = currentState;
		
		if (currentState != -1)
		{
			const auto& endKw = rules32[currentState].end;
			
			if (endKw.empty())
			{
				currentState = -1;
				appendSegment((i32)line.size(), rules32[oldState].color);
				break;
			}

			bool match = true;
			
			if (c + endKw.size() > line.size())
				match = false;
			else
			{
				for (size_t k = 0; k < endKw.size(); k++)
				{
					if (line[c + k] != endKw[k])
					{
						match = false;
						break;
					}
				}

				if (match && !rules32[currentState].escape.empty())
				{
					// count consecutive escapes ending at c-1
					size_t escCount = 0;
					i32 backIdx = (i32)c;
					
					while (backIdx >= (i32)rules32[currentState].escape.size())
					{
						backIdx -= (i32)rules32[currentState].escape.size();
					
						bool escMatch = true;
						
						for (size_t k = 0; k < rules32[currentState].escape.size(); k++) 
							if (line[backIdx + k] != rules32[currentState].escape[k])
							{
								escMatch = false;
								break;
							}

						if (escMatch)
							escCount++;
						else
							break;
					}

					if (escCount % 2 != 0)
						match = false;
				}
			}

			if (match)
			{
				appendSegment((i32)c + (i32)endKw.size(), rules32[currentState].color);
				c += endKw.size();
				currentState = -1;
			}
			else
				c++;
		}
		else
		{
			// try keywords first
			bool keywordMatched = false;
			
			for (u32 k = 0; k < keywords32.size(); k++)
			{
				const auto& kw = keywords32[k].keyword;
				
				if (c + kw.size() <= line.size())
				{
					// boundary check
					bool bound = true;
					
					// if this keyword is marked as a symbol, skip boundary checks
					if (keywords32[k].type == KeywordInfo::Type::Delimiter)
					{
						bound = true;
					}
					else
					{
						if (c > 0)
						{
							u32 prev = line[c - 1];
							
							if ((prev >= 'a' && prev <= 'z') || (prev >= 'A' && prev <= 'Z') || (prev >= '0' && prev <= '9') || prev == '_')
								bound = false;
						}
						
						if (bound && c + kw.size() < line.size())
						{
							u32 next = line[c + (u32)kw.size()];
							
							if ((next >= 'a' && next <= 'z') || (next >= 'A' && next <= 'Z') || (next >= '0' && next <= '9') || next == '_')
								bound = false;
						}
					}

					if (bound)
					{
						bool match = true;
						
						for (size_t i = 0; i < kw.size(); i++) if (line[c + i] != kw[i])
						{
							match = false;
							break;
						}
						
						if (match)
						{
							appendSegment((i32)c, defaultColor);
							appendSegment((i32)c + (i32)kw.size(), keywords32[k].color);
							c += kw.size();
							keywordMatched = true;
							break;
						}
					}
				}
			}

			if (!keywordMatched)
			{
				i32 bestRule = -1;

				for (u32 r = 0; r < rules32.size(); r++)
				{
					const auto& startKw = rules32[r].begin;
					
					if (startKw.empty())
						continue;
					
					bool match = true;
					
					if (c + startKw.size() > line.size())
						match = false;
					else for (size_t k = 0; k < startKw.size(); k++)
						if (line[c + k] != startKw[k])
						{
							match = false;
							break;
						}

					if (match)
					{
						bestRule = (i32)r;
						break;
					}
				}

				if (bestRule != -1)
				{
					appendSegment((i32)c, defaultColor);
					currentState = bestRule;
					c += rules32[bestRule].begin.size();
				}
				else
					c++;
			}
		}
	}

	// determine correct color for trailing text: use the live currentState if it's still open,
	// otherwise fall back to the default text color. Do NOT use initialState here � that would
	// incorrectly color text after a mid-line close.
	Color tailColor = defaultColor;
	
	if (currentState != -1)
		tailColor = rules32[currentState].color;

	appendSegment((i32)line.size(), tailColor);
}

// computeRulesHash: stable hash of rules + keywords for incremental checks
static u64 computeRulesHash(const RangeHighlight* rules, u32 count, const KeywordInfo* keywords, u32 keywordCount)
{
	// fnv-1a 64-bit
	u64 h = 0xCBF29CE484222325ULL; // fnv offset basis (64-bit)
	auto hashStr = [&](const char* s)
		{
			if (!s)
				return;
			
			const unsigned char* p = (const unsigned char*)s;
			
			while (*p)
			{
				h ^= (u64)*p++;
				h *= 0x100000001b3ULL; // fnv prime
			}
		};

	h ^= (u64)count;
	h *= 0x100000001b3ULL;
	h ^= (u64)keywordCount;
	h *= 0x100000001b3ULL;

	for (u32 i = 0; i < count; ++i)
	{
		if (!rules)
			break;
		
		hashStr(rules[i].beginKeyword);
		hashStr(rules[i].endKeyword);
		hashStr(rules[i].escapeKeyword);
		// color hashing - relies on RangeHighlight having a color member as used elsewhere
		h ^= (u64)rules[i].color.getRgba();
		h *= 0x100000001b3ULL;
	}

	for (u32 i = 0; i < keywordCount; ++i)
	{
		if (!keywords)
			break;
		
		hashStr(keywords[i].keyword);
		h ^= (u64)keywords[i].color.getRgba();
		h *= 0x100000001b3ULL;
		// include asSymbol flag in hash to detect changes
		h ^= (u64)(keywords[i].type == KeywordInfo::Type::Delimiter ? 1ULL : 0ULL);
		h *= 0x100000001b3ULL;
	}

	return h;
}

bool MultilineTextInputState::processEvent(const InputEvent& ev)
{
	textChanged = false;

	if (!id || disabled)
		return false;

	const Point& mousePos = ctx->mousePosition;

	if (ev.type == InputEvent::Type::MouseDown)
	{
		if (ev.mouse.button != MouseButton::Left)
			return false;

		if (!rect.contains(ev.mouse.point))
		{
			const bool ownsCapture = ctx->widget.captureId == id;

			changeEndedId = id;
			changeEndedFrame = ctx->frameCount;
			id = 0;
			ctx->activeMultilineInputId = 0;
			composing = false;
			compositionText.clear();
			ctx->settings.services.stopTextInput();

			if (ownsCapture)
			{
				ctx->widget.captureId = 0;
				windowReleaseCapture();
			}

			return false;
		}

		// if click is within widget bounds but outside clip rect (e.g. on scrollbar),
		// ignore it here so ScrollView can handle it, but keep focus (don't clear id).
		if (!clipRect.contains(ev.mouse.point)
			|| scrollbarRectV.contains(ev.mouse.point)
			|| scrollbarRectH.contains(ev.mouse.point))
		{
			mouseDown = false;
			selectingWithMouse = false;
			mouseMoved = false;
			return false;
		}

		mouseDown = true;
		getCharIndexAtPoint(ev.mouse.point);
		deselect();
		mouseDownSelectionStartLine = currentLine;
		mouseDownSelectionStartColumn = caretColumn;
		mouseMoved = false;
		selectionStartLine = selectionEndLine = currentLine;
		selectionStartColumn = selectionEndColumn = caretColumn;
		selectingWithMouse = false;
		ensureCaretVisible();
		windowSetCapture();
	}
	else if (ev.type == InputEvent::Type::MouseUp
		&& ev.mouse.button == MouseButton::Left)
	{
		if (mouseDown || selectingWithMouse)
			ensureCaretVisible();

		if (ctx->widget.captureId == id)
			windowReleaseCapture();

		if (!mouseMoved && firstMouseDown && !selectingWithMouse)
		{
			if (has(flags, MultilineTextInputFlags::AutoSelectAll) && selectAllOnFocus)
				selectAll();
			firstMouseDown = false;
		}

		mouseDown = false;
		selectingWithMouse = false;
	}
	else if (ev.type == InputEvent::Type::MouseMove
		&& ev.window == ctx->settings.services.getFocusedWindow())
	{
		// don't update selection while mouse is over a scrollbar
		bool overScrollbar = scrollbarRectV.contains(ev.mouse.point)
			|| scrollbarRectH.contains(ev.mouse.point);

		if ((mouseDown || selectingWithMouse) && !overScrollbar)
		{
			getCharIndexAtPoint(ev.mouse.point);

			if (mouseDown)
			{
				if (currentLine != mouseDownSelectionStartLine
					|| caretColumn != mouseDownSelectionStartColumn)
					mouseMoved = true;
				
				selectingWithMouse = true;
				mouseDown = false;
			}

			if (selectingWithMouse)
			{
				selectionEndLine = currentLine;
				selectionEndColumn = caretColumn;
				selectionActive = selectionStartLine != selectionEndLine
					|| selectionStartColumn != selectionEndColumn;
				ensureCaretVisible();
			}
		}
	}
	else if (ev.type == InputEvent::Type::WindowLostFocus)
	{
		mouseDown = false;
		mouseMoved = false;
		selectingWithMouse = false;
		selectionActive = false;

		if (ctx->widget.captureId == id)
		{
			ctx->widget.captureId = 0;
			windowReleaseCapture();
		}
	}

	// double-click: select word under cursor. Triple-click: select all.
	if (ev.type == InputEvent::Type::MouseDown && ev.mouse.clickCount == 2)
	{
		if (ev.mouse.button == MouseButton::Left)
		{
			// reset any coalesced typing
			undoTypingActive = false;

			// position caret at click
			deselect();
			getCharIndexAtPoint(ev.mouse.point);

			selectionActive = true;
			selectionStartLine = selectionEndLine = currentLine;

			// if empty line -> nothing to select
			if (currentLine < 0 || currentLine >= (i32)lines.size() || lines[currentLine].empty())
			{
				selectionStartColumn = selectionEndColumn = caretColumn;
			}
			else
			{
				const Utf32String& line = lines[currentLine];
				size_t n = line.size();
				size_t pos = (size_t)caretColumn;
				
				if (pos > n)
					pos = n;

				// choose a character index to examine (prefer char to left when caret at boundary)
				size_t idx;
				
				if (pos == 0)
					idx = 0;
				else if (pos == n)
					idx = n - 1;
				else
				{
					// if caret is on whitespace, try to move right to first non-space,
					// otherwise use current position or left char.
					if (asciiIsSpace(line[pos]))
						idx = pos;
					else
						idx = pos;
				}

				// if we landed on whitespace, skip to next non-space to the right
				while (idx < n && asciiIsSpace(line[idx]))
					idx++;

				// if still whitespace / at end, try to find a word to the left
				if (idx >= n || asciiIsSpace(line[idx]))
				{
					if (pos == 0)
					{
						selectionStartColumn = selectionEndColumn = 0;
					}
					else
					{
						// move left from pos-1 to find non-space
						size_t lidx = (pos == 0) ? 0 : pos - 1;
						
						while (true)
						{
							if (!asciiIsSpace(line[lidx])) break;
							if (lidx == 0) break;
							--lidx;
						}

						if (asciiIsSpace(line[lidx]))
						{
							selectionStartColumn = selectionEndColumn = (i32)pos;
						}
						else
						{
							// expand around lidx
							size_t start = lidx;
							
							while (start > 0 && !asciiIsSpace(line[start - 1])) start--;

							size_t end = lidx;
							
							while (end + 1 < n && !asciiIsSpace(line[end + 1]))
								end++;
							
							selectionStartColumn = (i32)start;
							selectionEndColumn = (i32)(end + 1);
							caretColumn = selectionEndColumn;
						}
					}
				}
				else
				{
					// idx is at a non-space character inside a word -> expand to word boundaries
					size_t start = idx;

					while (start > 0 && !asciiIsSpace(line[start - 1]))
						start--;
					
					size_t end = idx;
					
					while (end + 1 < n && !asciiIsSpace(line[end + 1]))
						end++;
					
					selectionStartColumn = (i32)start;
					selectionEndColumn = (i32)(end + 1);
					caretColumn = selectionEndColumn;
				}
			}

			selectAllOnFocus = false;
			caretVisualLineIndex = (size_t)-1;
			ensureCaretVisible();
		}
	}
	else if (ev.type == InputEvent::Type::MouseDown && ev.mouse.clickCount == 3)
	{
		if (ev.mouse.button == MouseButton::Left)
		{
			// triple click -> select the entire logical line (not the whole document)
			// break typing coalescing
			undoTypingActive = false;

			// position caret at click (refresh currentLine)
			deselect();
			getCharIndexAtPoint(ev.mouse.point);

			selectionActive = true;
			selectionStartLine = selectionEndLine = currentLine;

			if (currentLine < 0 || currentLine >= (i32)lines.size())
			{
				selectionStartColumn = selectionEndColumn = 0;
				caretColumn = 0;
			}
			else
			{
				selectionStartColumn = 0;
				selectionEndColumn = (i32)lines[currentLine].size();
				caretColumn = selectionEndColumn;
			}

			selectAllOnFocus = false;
			caretVisualLineIndex = (size_t)-1;
			ensureCaretVisible();
		}
	}

	if (ev.type == InputEvent::Type::Text)
	{
		Utf32String txt;

		caretBlinkTimer = 0;

		// the OS commits the composition, clear the preview before inserting the final text
		composing = false;
		compositionText.clear();
		ctx->settings.services.utf8To32(ev.text.text, txt);

		// insertTextAtCaret already splits embedded newlines and ignores carriage returns
		insertTextAtCaret(txt);
		ensureCaretVisible();
	}
	else if (ev.type == InputEvent::Type::TextEditing)
	{
		caretBlinkTimer = 0;

		ctx->settings.services.utf8To32(ev.text.text, compositionText);
		compositionCursorChars = utf8ByteOffsetToCharIndex(ev.text.text, ev.text.start);
		compositionSelectChars = utf8ByteOffsetToCharIndex(ev.text.text, ev.text.start + ev.text.length) - compositionCursorChars;
		composing = !compositionText.empty();
	}
	else if (ev.type == InputEvent::Type::Key)
	{
		processKeyEvent(ev);
	}

	return true;
}

void MultilineTextInputState::processKeyEvent(const InputEvent& ev)
{
	if (ev.type != InputEvent::Type::Key || !ev.key.down)
		return;

	caretBlinkTimer = 0;

	Font* font = this->font ? this->font : (ctx->theme ? ctx->theme->getElement(WidgetElementId::MultilineTextInputBody).normalState().font : nullptr);
	bool hasSelection = selectionActive;

	if (ev.key.code == KeyCode::ArrowLeft)
	{
		i32 prevLine = currentLine;
		i32 prevColumn = caretColumn;

		caretPreferLineEnd = false;

		if (has(ev.key.modifiers, KeyModifiers::Control))
		{
			if (caretColumn == 0)
			{
				if (currentLine > 0)
				{
					currentLine--;
					caretColumn = lines[currentLine].size();
				}
			}
			else
			{
				while (caretColumn > 0 && asciiIsSpace(lines[currentLine][caretColumn - 1]))
					caretColumn--;
				
				while (caretColumn > 0 && !asciiIsSpace(lines[currentLine][caretColumn - 1]))
					caretColumn--;
			}
		}
		else
		{
			if (caretColumn > 0)
				caretColumn--;
			else if (currentLine > 0)
			{
				currentLine--;
				caretColumn = lines[currentLine].size();
			}
		}

		if (has(ev.key.modifiers, KeyModifiers::Shift))
		{
			if (!selectionActive)
			{
				selectionActive = true;
				selectionStartLine = prevLine;
				selectionStartColumn = prevColumn;
			}

			selectionEndLine = currentLine;
			selectionEndColumn = caretColumn;
		}
		else
			deselect();
	}
	else if (ev.key.code == KeyCode::ArrowRight)
	{
		i32 prevLine = currentLine;
		i32 prevColumn = caretColumn;

		caretPreferLineEnd = false;

		if (has(ev.key.modifiers, KeyModifiers::Control))
		{
			if (caretColumn >= lines[currentLine].size())
			{
				if (currentLine < lines.size() - 1)
				{
					currentLine++;
					caretColumn = 0;
				}
			}
			else
			{
				while (caretColumn < lines[currentLine].size() && !asciiIsSpace(lines[currentLine][caretColumn]))
					caretColumn++;
				
				while (caretColumn < lines[currentLine].size() && asciiIsSpace(lines[currentLine][caretColumn]))
					caretColumn++;
			}
		}
		else
		{
			if (caretColumn < lines[currentLine].size())
				caretColumn++;
			else if (currentLine < lines.size() - 1)
			{
				currentLine++;
				caretColumn = 0;
			}
		}

		if (has(ev.key.modifiers, KeyModifiers::Shift))
		{
			if (!selectionActive)
			{
				selectionActive = true;
				selectionStartLine = prevLine;
				selectionStartColumn = prevColumn;
			}

			selectionEndLine = currentLine;
			selectionEndColumn = caretColumn;
		}
		else
			deselect();
	}
	else if (ev.key.code == KeyCode::ArrowUp)
	{
		i32 prevLine = currentLine;
		i32 prevColumn = caretColumn;

		if (!visualLines.empty())
		{
			i32 vIdx = -1;
			
			for (size_t i = 0; i < visualLines.size(); ++i)
			{
				const auto vl = visualLines[i];
				
				if (vl->logicalLineIndex == currentLine)
				{
					bool isLastSegment = (i + 1 >= visualLines.size() || visualLines[i + 1]->logicalLineIndex != currentLine);

					if (caretColumn >= vl->startColumn && caretColumn < vl->startColumn + vl->length)
					{
						vIdx = (i32)i;
						break;
					}

					if (caretColumn == vl->startColumn + vl->length)
					{
						if (isLastSegment || caretPreferLineEnd)
						{
							vIdx = (i32)i;
							break;
						}
					}
				}
			}

			if (vIdx == -1)
			{
				for (size_t i = 0; i < visualLines.size(); ++i)
				{
					if (visualLines[i]->logicalLineIndex == currentLine)
						vIdx = (i32)i;

					if (visualLines[i]->logicalLineIndex > currentLine)
						break;
				}
			}

			caretPreferLineEnd = false;

			if (vIdx > 0)
			{
				const auto currVl = visualLines[vIdx];
				const auto prevVl = visualLines[vIdx - 1];

				i32 dist = caretColumn - currVl->startColumn;
				
				currentLine = prevVl->logicalLineIndex;
				caretColumn = prevVl->startColumn + std::min(dist, prevVl->length);
				caretVisualLineIndex = (size_t)(vIdx - 1);
			}
		}

		if (has(ev.key.modifiers, KeyModifiers::Shift))
		{
			if (!selectionActive)
			{
				selectionActive = true;
				selectionStartLine = prevLine;
				selectionStartColumn = prevColumn;
			}

			selectionEndLine = currentLine;
			selectionEndColumn = caretColumn;
		}
		else
		{
			deselect();
		}
	}
	else if (ev.key.code == KeyCode::ArrowDown)
	{
		i32 prevLine = currentLine;
		i32 prevColumn = caretColumn;

		if (!visualLines.empty())
		{
			i32 vIdx = -1;
			
			for (size_t i = 0; i < visualLines.size(); ++i)
			{
				const auto vl = visualLines[i];
				
				if (vl->logicalLineIndex == currentLine)
				{
					bool isLastSegment = (i + 1 >= visualLines.size() || visualLines[i + 1]->logicalLineIndex != currentLine);

					if (caretColumn >= vl->startColumn && caretColumn < vl->startColumn + vl->length)
					{
						vIdx = (i32)i;
						break;
					}

					if (caretColumn == vl->startColumn + vl->length)
					{
						if (isLastSegment || caretPreferLineEnd)
						{
							vIdx = (i32)i;
							break;
						}
					}
				}
			}

			if (vIdx == -1)
			{
				for (size_t i = 0; i < visualLines.size(); ++i)
					if (visualLines[i]->logicalLineIndex == currentLine)
						vIdx = (i32)i;
			}

			caretPreferLineEnd = false;

			if (vIdx != -1 && vIdx < (i32)visualLines.size() - 1)
			{
				const auto currVl = visualLines[vIdx];
				const auto nextVl = visualLines[vIdx + 1];

				i32 dist = caretColumn - currVl->startColumn;

				currentLine = nextVl->logicalLineIndex;
				caretColumn = nextVl->startColumn + std::min(dist, nextVl->length);

				caretVisualLineIndex = (size_t)(vIdx + 1);
			}
		}

		if (has(ev.key.modifiers, KeyModifiers::Shift))
		{
			if (!selectionActive)
			{
				selectionActive = true;
				selectionStartLine = prevLine;
				selectionStartColumn = prevColumn;
			}

			selectionEndLine = currentLine;
			selectionEndColumn = caretColumn;
		}
		else
		{
			deselect();
		}
	}
	else if (ev.key.code == KeyCode::Tab)
	{
		// if multiple lines are selected, indent/unindent all selected lines at once.
		// shift+Tab -> unindent, Tab -> indent.
		bool shiftDown = has(ev.key.modifiers, KeyModifiers::Shift);

		// normalize selection range
		i32 startLine = selectionStartLine;
		i32 startCol = selectionStartColumn;
		i32 endLine = selectionEndLine;
		i32 endCol = selectionEndColumn;
		
		if (startLine > endLine || (startLine == endLine && startCol > endCol))
		{
			std::swap(startLine, endLine);
			std::swap(startCol, endCol);
		}

		// helper: build indent string
		Utf32String indentStr;
		u32 tabSize = ctx->settings.tabSize;
		
		if (has(flags, MultilineTextInputFlags::SpacesOnTab))
		{
			for (u32 k = 0; k < tabSize; ++k)
				indentStr.push_back(' ');
		}
		else
		{
			indentStr.push_back('\t');
		}

		i32 indentLen = (i32)indentStr.size();

		// multi-line selection indentation
		if (selectionActive && startLine != endLine)
		{
			i32 totalAdded = 0;
			i32 totalRemoved = 0;
			size_t currentLength = totalTextLength;
			i32 startLineAdded = 0;
			i32 endLineAdded = 0;
			i32 startLineRemoved = 0;
			i32 endLineRemoved = 0;

			// break typing coalescing; snapshot once for the whole operation
			undoTypingActive = false;

			for (i32 L = startLine; L <= endLine; ++L)
			{
				auto& line = lines[L];

				if (!shiftDown)
				{
					// indent: insert indentStr at beginning of line if capacity allows
					if (currentLength + (size_t)indentLen <= (size_t)maxTextLength)
					{
						line.insert(line.begin(), indentStr.begin(), indentStr.end());
						currentLength += indentLen;
						totalAdded += indentLen;

						if (L == startLine)
							startLineAdded = indentLen;

						if (L == endLine)
							endLineAdded = indentLen;

						markLineDirty(L);
					}
				}
				else
				{
					// unindent: remove up to indentLen worth of leading whitespace/tab
					i32 removed = 0;
					if (has(flags, MultilineTextInputFlags::SpacesOnTab))
					{
						// remove up to tabSize leading spaces
						while (removed < indentLen && removed < (i32)line.size() && line[removed] == ' ')
							++removed;
					}
					else
					{
						// prefer removing a leading '\t' if present, otherwise remove up to tabSize spaces
						if (!line.empty() && line[0] == '\t')
						{
							removed = 1;
						}
						else
						{
							while (removed < indentLen && removed < (i32)line.size() && line[removed] == ' ')
								++removed;
						}
					}

					if (removed > 0)
					{
						line.erase(line.begin(), line.begin() + removed);
						currentLength = (size_t)removed > currentLength ? 0 : currentLength - removed;
						totalRemoved += removed;

						if (L == startLine)
							startLineRemoved = removed;

						if (L == endLine)
							endLineRemoved = removed;

						markLineDirty(L);
					}
				}
			}

			totalTextLength = currentLength;

			// contextUpdate selection and caret columns: shift start/end columns on first/last lines
			if (!shiftDown)
			{
				// indenting increases columns on start and end lines
				if (startLine >= 0 && startLine < (i32)lines.size())
					selectionStartColumn = startCol + startLineAdded;
				
				if (endLine >= 0 && endLine < (i32)lines.size())
					selectionEndColumn = endCol + endLineAdded;
			}
			else
			{
				// unindent decreases columns on start and end lines (clamp to 0)
				if (startLine >= 0 && startLine < (i32)lines.size())
					selectionStartColumn = std::max<i32>(0, startCol - startLineRemoved);
				
				if (endLine >= 0 && endLine < (i32)lines.size())
					selectionEndColumn = std::max<i32>(0, endCol - endLineRemoved);
			}

			// place caret at end of selection
			currentLine = selectionEndLine = endLine;
			caretColumn = selectionEndColumn;
			selectionStartLine = startLine;

			// refresh caches
			visualLines.clear();
			lineVisuals.resize(lines.size());
			
			if (lineStates.size() != lines.size())
				lineStates.resize(lines.size(), -1);
			
			caretVisualLineIndex = (size_t)-1;
			firstDirtyLine = 0;
			forceLayoutUpdate = true;
			textChanged = totalAdded > 0 || totalRemoved > 0;

			if (totalAdded > 0 || totalRemoved > 0)
				pushUndoSnapshot();
		}
		else
		{
			// single-line or no multi-line selection: fall back to normal behavior.
			if (!shiftDown)
			{
				// normal tab insertion at caret
				Utf32String tabStr;
				
				if (has(flags, MultilineTextInputFlags::SpacesOnTab))
				{
					for (u32 k = 0; k < tabSize; ++k) tabStr.push_back(' ');
				}
				else
				{
					tabStr.push_back('\t');
				}
				
				insertTextAtCaret(tabStr);
			}
			else
			{
				// shift+Tab single-line unindent: remove up to indentLen chars from start of current line
				undoTypingActive = false;

				auto& line = lines[currentLine];
				i32 removed = 0;
				
				if (has(flags, MultilineTextInputFlags::SpacesOnTab))
				{
					while (removed < indentLen && removed < (i32)line.size() && line[removed] == ' ')
						++removed;
				}
				else
				{
					if (!line.empty() && line[0] == '\t')
					{
						removed = 1;
					}
					else
					{
						while (removed < indentLen && removed < (i32)line.size() && line[removed] == ' ')
							++removed;
					}
				}

				if (removed > 0)
				{
					line.erase(line.begin(), line.begin() + removed);

					if ((size_t)removed > totalTextLength)
						totalTextLength = 0;
					else
						totalTextLength -= removed;
					
					markLineDirty(currentLine);

					// adjust caret/selection if they were on the line
					if (!selectionActive)
					{
						caretColumn = std::max<i32>(0, caretColumn - removed);
					}
					else
					{
						// if selection was only single-line, contextUpdate selection columns
						if (selectionStartLine == selectionEndLine && selectionStartLine == currentLine)
						{
							selectionStartColumn = std::max<i32>(0, selectionStartColumn - removed);
							selectionEndColumn = std::max<i32>(0, selectionEndColumn - removed);
							caretColumn = selectionEndColumn;
						}
					}

					visualLines.clear();
					lineVisuals.resize(lines.size());
					
					if (lineStates.size() != lines.size())
						lineStates.resize(lines.size(), -1);
					
					caretVisualLineIndex = (size_t)-1;
					firstDirtyLine = 0;
					forceLayoutUpdate = true;
					textChanged = true;
					pushUndoSnapshot();
				}
			}
		}
	}
	else if (ev.key.code == KeyCode::Enter)
	{
		if (lastKeyProcessFrame == ctx->frameCount)
			return;

		lastKeyProcessFrame = ctx->frameCount;

		Utf32String newline;

		newline.push_back('\n');
		insertTextAtCaret(newline);
	}
	// undo (Ctrl+Z)
	else if (ev.key.code == KeyCode::Z && has(ev.key.modifiers, KeyModifiers::Control))
	{
		// break typing coalescing
		undoTypingActive = false;

		auto s = undoStack.undo();
		
		if (s)
		{
			applyUndoSnapshot(*s);
		}
	}
	// redo (Ctrl+Y)
	else if (ev.key.code == KeyCode::Y && has(ev.key.modifiers, KeyModifiers::Control))
	{
		// break typing coalescing
		undoTypingActive = false;

		auto s = undoStack.redo();
		
		if (s)
		{
			applyUndoSnapshot(*s);
		}
	}
	else if (ev.key.code == KeyCode::Backspace)
	{
		bool didEdit = false;
		bool hasSelectedRange = selectionActive
			&& (selectionStartLine != selectionEndLine || selectionStartColumn != selectionEndColumn);

		if (hasSelectedRange)
		{
			didEdit = deleteSelection();
		}
		else if (selectionActive)
		{
			selectionActive = false;
		}

		if (!didEdit && !hasSelectedRange)
		{
			if (caretColumn > 0)
		{
			u32 charBytes = utf8GlyphByteLength(lines[currentLine][caretColumn - 1]);

			lines[currentLine].erase(lines[currentLine].begin() + caretColumn - 1);
			caretColumn--;

			if (charBytes > totalTextLength)
				totalTextLength = 0;
			else
				totalTextLength -= charBytes;

			textChanged = true;
			markLineDirty(currentLine);
			didEdit = true;
		}
		else if (currentLine > 0)
		{
			caretColumn = lines[currentLine - 1].size();
			lines[currentLine - 1].insert(lines[currentLine - 1].end(), lines[currentLine].begin(), lines[currentLine].end());
			lines.erase(lines.begin() + currentLine);
			currentLine--;

			// joining lines removes the newline separator
			if (totalTextLength > 0)
				totalTextLength--;

			textChanged = true;
			markLineDirty(currentLine);
			didEdit = true;

			visualLines.clear();
			lineVisuals.resize(lines.size());
		
			if (lineStates.size() != lines.size())
				lineStates.resize(lines.size(), -1);
			
			caretVisualLineIndex = (size_t)-1;
			firstDirtyLine = 0;
			forceLayoutUpdate = true;
		}
		}

		if (didEdit)
		{
			undoTypingActive = false;
			pushUndoSnapshot();
		}

		if (textChanged)
		{
			f32 lineHeight = font ? font->getMetrics().height : 20.0f;
			f32 contentHeight = lines.size() * lineHeight;
			f32 maxScrollY = std::max(0.0f, contentHeight - clipRect.height);
			
			if (scrollOffsetY > maxScrollY)
				scrollOffsetY = std::max(maxScrollY, scrollOffsetY - lineHeight);
		}
	}
	else if (ev.key.code == KeyCode::Delete)
	{
		bool didEdit = false;
		bool hasSelectedRange = selectionActive
			&& (selectionStartLine != selectionEndLine || selectionStartColumn != selectionEndColumn);

		if (hasSelectedRange)
		{
			didEdit = deleteSelection();
		}
		else if (selectionActive)
		{
			selectionActive = false;
		}

		if (!didEdit && !hasSelectedRange)
		{
			if (caretColumn < lines[currentLine].size())
		{
			u32 charBytes = utf8GlyphByteLength(lines[currentLine][caretColumn]);

			lines[currentLine].erase(lines[currentLine].begin() + caretColumn);

			if (charBytes > totalTextLength)
				totalTextLength = 0;
			else
				totalTextLength -= charBytes;

			textChanged = true;
			markLineDirty(currentLine);
			didEdit = true;
		}
		else if (currentLine < lines.size() - 1)
		{
			lines[currentLine].insert(lines[currentLine].end(), lines[currentLine + 1].begin(), lines[currentLine + 1].end());
			lines.erase(lines.begin() + currentLine + 1);

			// joining lines removes the newline separator
			if (totalTextLength > 0)
				totalTextLength--;

			textChanged = true;
			markLineDirty(currentLine);
			didEdit = true;

			visualLines.clear();
			lineVisuals.resize(lines.size());
			
			if (lineStates.size() != lines.size())
				lineStates.resize(lines.size(), -1);
			
			caretVisualLineIndex = (size_t)-1;
			firstDirtyLine = 0;
			forceLayoutUpdate = true;
		}
		}

		if (didEdit)
		{
			undoTypingActive = false;
			pushUndoSnapshot();
		}

		if (textChanged)
		{
			f32 lineHeight = font ? font->getMetrics().height : 20.0f;
			f32 contentHeight = lines.size() * lineHeight;
			f32 maxScrollY = std::max(0.0f, contentHeight - clipRect.height);
			
			if (scrollOffsetY > maxScrollY)
				scrollOffsetY = std::max(maxScrollY, scrollOffsetY - lineHeight);
		}
	}
	else if (ev.key.code == KeyCode::Home)
	{
		i32 indentation = 0;
		
		if (currentLine < lines.size())
		{
			const auto& line = lines[currentLine];
			
			for (size_t i = 0; i < line.size(); i++)
			{
				if (line[i] != ' ' && line[i] != '\t')
				{
					indentation = (i32)i;
					break;
				}
			}
		}

		if (has(ev.key.modifiers, KeyModifiers::Shift))
		{
			if (!selectionActive)
			{
				selectionActive = true;
				selectionStartLine = currentLine;
				selectionStartColumn = caretColumn;
			}

			if (caretColumn == 0)
				caretColumn = indentation;
			else
				caretColumn = 0;

			selectionEndLine = currentLine;
			selectionEndColumn = caretColumn;
		}
		else
		{
			if (caretColumn == 0)
				caretColumn = indentation;
			else
				caretColumn = 0;

			deselect();
		}
	}
	else if (ev.key.code == KeyCode::End)
	{
		if (has(ev.key.modifiers, KeyModifiers::Shift))
		{
			if (!selectionActive)
			{
				selectionActive = true;
				selectionStartLine = currentLine;
				selectionStartColumn = caretColumn;
			}

			caretColumn = lines[currentLine].size();
			selectionEndLine = currentLine;
			selectionEndColumn = caretColumn;
		}
		else
		{
			caretColumn = lines[currentLine].size();
			deselect();
		}
	}
	else if (ev.key.code == KeyCode::PgUp)
	{
		i32 prevLine = currentLine;
		i32 prevColumn = caretColumn;

		currentLine -= visibleLineCount;

		if (currentLine < 0)
		{
			currentLine = 0;
			caretColumn = 0;
		}
		else if (caretColumn > lines[currentLine].size())
		{
			caretColumn = lines[currentLine].size();
		}

		if (has(ev.key.modifiers, KeyModifiers::Shift))
		{
			if (!selectionActive)
			{
				selectionActive = true;
				selectionStartLine = prevLine;
				selectionStartColumn = prevColumn;
			}
		
			selectionEndLine = currentLine;
			selectionEndColumn = caretColumn;
		}
		else
		{
			deselect();
		}
	}
	else if (ev.key.code == KeyCode::PgDown)
	{
		i32 prevLine = currentLine;
		i32 prevColumn = caretColumn;

		currentLine += visibleLineCount;
		
		if (currentLine >= lines.size())
		{
			currentLine = lines.size() - 1;
			caretColumn = lines[currentLine].size();
		}
		else if (caretColumn > lines[currentLine].size())
		{
			caretColumn = lines[currentLine].size();
		}

		if (has(ev.key.modifiers, KeyModifiers::Shift))
		{
			if (!selectionActive)
			{
				selectionActive = true;
				selectionStartLine = prevLine;
				selectionStartColumn = prevColumn;
			}
		
			selectionEndLine = currentLine;
			selectionEndColumn = caretColumn;
		}
		else
		{
			deselect();
		}
	}
	else if (ev.key.code == KeyCode::A && has(ev.key.modifiers, KeyModifiers::Control))
	{
		selectAll();
	}
	else if (ev.key.code == KeyCode::C && has(ev.key.modifiers, KeyModifiers::Control))
	{
		Utf32String str = getSelection();
		
		if (!str.empty())
		{
			char* tmpStr = nullptr;

			if (ctx->settings.services.utf32To8(str, &tmpStr))
			{
				clipboardSetText(tmpStr);
				delete[] tmpStr;
			}
		}
	}
	else if (ev.key.code == KeyCode::V && has(ev.key.modifiers, KeyModifiers::Control))
	{
		static const u32 maxTextSize = 8192;
		char tmpStr[maxTextSize] = {};
		Utf32String utf32Str;

		if (clipboardGetText(tmpStr, maxTextSize - 1))
		{
			tmpStr[maxTextSize - 1] = 0;

			if (ctx->settings.services.utf8To32(tmpStr, utf32Str))
			{
				insertTextAtCaret(utf32Str);
			}
		}
	}
	else if (ev.key.code == KeyCode::X && has(ev.key.modifiers, KeyModifiers::Control))
	{
		Utf32String str = getSelection();

		if (selectionActive && !str.empty())
		{
			deleteSelection();
			undoTypingActive = false;
			pushUndoSnapshot();
			textChanged = true;

			char* str8 = nullptr;
			
			if (ctx->settings.services.utf32To8(str, &str8))
			{
				clipboardSetText(str8);
				delete[] str8;
			}
		}
	}

	ensureCaretVisible();
}

}
