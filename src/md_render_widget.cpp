#include <string.h>
#include <stdio.h>
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <utility>
#include <vector>
#include "context.h"
#include "theme.h"
#include "renderer.h"
#include "font.h"
#include "util.h"

namespace hui
{
/// Font roles used by the markdown widget, resolved from the theme by name
enum class MarkdownFontRole : u32
{
	Body,
	Bold,
	Italic,
	BoldItalic,
	Code,
	Heading1,
	Heading2,
	Heading3,
	Heading4,
	Heading5,
	Heading6,

	Count
};

/// Inline styles of a markdown run
enum class MarkdownStyleFlags : u32
{
	None = 0,
	Bold = HUI_BIT(0),
	Italic = HUI_BIT(1),
	Code = HUI_BIT(2),
	Link = HUI_BIT(3)
};
HUI_ENUM_AS_FLAGS(MarkdownStyleFlags);

/// A styled chunk of text on a laid out markdown line, the source offsets are byte offsets in the markdown text
struct MarkdownRun
{
	f32 x = 0;
	f32 width = 0;
	u32 srcBegin = 0;
	u32 srcEnd = 0;
	u32 linkIndex = ~0u;
	u32 cellIndex = ~0u; /// the table cell this run belongs to, ~0u outside tables
	MarkdownFontRole font = MarkdownFontRole::Body;
	MarkdownStyleFlags style = MarkdownStyleFlags::None;
};

/// A single laid out line of a markdown document
struct MarkdownLine
{
	f32 y = 0;
	f32 height = 0;
	f32 baseline = 0; /// the baseline offset from the top of the line
	f32 bulletX = 0;
	bool hardBreak = false; /// the line starts a new block, used to insert newlines when copying plain text
	bool wrapAtSpace = false; /// the line started after a soft wrap that consumed a whitespace token
	bool bullet = false; /// draw a list bullet at bulletX
	bool task = false; /// draw a task checkbox at bulletX
	bool taskChecked = false;
	bool rule = false;
	bool codeBlock = false;
	bool quote = false;
	u32 tableColumns = 0;
	u32 blockBegin = 0;
	u32 blockEnd = 0;
	std::vector<MarkdownRun> runs;
};

/// A fenced or indented code block, used to draw its panel and the copy button
struct MarkdownCodePanel
{
	f32 y = 0;
	f32 height = 0;
	u32 srcBegin = 0;
	u32 srcEnd = 0;
	size_t firstLine = 0;
	size_t lastLine = 0;
};

/// Geometry of one laid out table row, used to draw the panel and the grid
struct MarkdownTableRowLayout
{
	f32 y = 0;
	f32 height = 0;
	f32 x = 0;
	f32 width = 0;
	bool header = false;
	std::vector<f32> columnEdges; /// the left edge of every column plus the right edge, relative to the content origin
};

/// Persistent state of a markdown widget, keyed by the widget id
struct MarkdownWidgetState
{
	std::string text; /// the source text the layout was built from
	f32 layoutWidth = 0;
	f32 layoutScale = 0;
	void* layoutTheme = nullptr;
	u64 layoutHash = 0;
	u64 textHash = 0;
	bool layoutValid = false;
	std::vector<MarkdownLine> lines;
	std::vector<MarkdownCodePanel> codePanels;
	std::vector<MarkdownTableRowLayout> tables;
	std::vector<std::string> links;
	f32 contentWidth = 0;
	f32 contentHeight = 0;

	// selection, as byte offsets in the source text
	u32 anchor = 0;
	u32 caret = 0;
	bool hasSelection = false;
	bool dragging = false;
	Point dragStartMouse;
	u32 hoveredLink = ~0u;
	u32 pressedLink = ~0u;
	std::string clickedLink;

	// find
	u32 lastUsedFrame = 0;
	bool findOpen = false;
	bool findFocusRequest = false;
	char findText[128] = { 0 };
	std::vector<u32> findMatches;
	u32 findIndex = 0;
	u64 findHash = 0;

	// code block copy feedback
	f32 copiedAt = -1000.0f;
	i32 copiedPanel = -1;
	i32 codeCopyArmed = -1;
};

void markdownDestroyStates()
{
	for (auto& entry : ctx->markdownStates)
		delete (MarkdownWidgetState*)entry.second;

	ctx->markdownStates.clear();
}

static const u32 markdownNoLink = ~0u;

// a contiguous chunk of source text sharing the same inline style
struct MarkdownSpan
{
	u32 begin = 0;
	u32 end = 0;
	MarkdownStyleFlags style = MarkdownStyleFlags::None;
	u32 linkIndex = markdownNoLink;
};

enum class MarkdownAlign
{
	Left,
	Center,
	Right
};

struct MarkdownTableCell
{
	u32 begin = 0;
	u32 end = 0;
	std::vector<MarkdownSpan> spans;
};

struct MarkdownTableRow
{
	std::vector<MarkdownTableCell> cells;
};

struct MarkdownBlock
{
	enum class Type
	{
		Paragraph,
		Heading,
		Code,
		Quote,
		ListItem,
		Rule,
		Table
	};

	Type type = Type::Paragraph;
	u32 level = 0;
	bool ordered = false;
	bool task = false;
	bool taskChecked = false;
	u32 begin = 0;
	u32 end = 0;
	u32 columnCount = 0;
	std::vector<MarkdownAlign> aligns;
	std::vector<MarkdownTableRow> rows;
	std::vector<MarkdownSpan> spans;
};

// a word or a space run, the smallest layout unit
struct MarkdownToken
{
	u32 begin = 0;
	u32 end = 0;
	MarkdownFontRole font = MarkdownFontRole::Body;
	MarkdownStyleFlags style = MarkdownStyleFlags::None;
	u32 linkIndex = markdownNoLink;
	bool space = false;
	f32 width = 0;
};

static bool markdownIsSpace(GlyphCode c)
{
	return c == ' ' || c == '\t' || c == '\n' || c == '\r';
}

static bool markdownIsWordChar(char c)
{
	return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || (u8)c >= 0x80;
}

static bool markdownIsDigit(char c)
{
	return c >= '0' && c <= '9';
}

// decode one utf-8 codepoint, advancing the offset past it
static GlyphCode markdownUtf8Next(const std::string& text, u32& offset)
{
	const u8* bytes = (const u8*)text.data();
	u32 size = (u32)text.size();

	if (offset >= size)
		return 0;

	GlyphCode code = bytes[offset];
	u32 len = 1;

	if (code >= 0xf0) len = 4;
	else if (code >= 0xe0) len = 3;
	else if (code >= 0xc0) len = 2;

	if (len > 1)
	{
		code &= (0xff >> (len + 1));

		for (u32 i = 1; i < len && offset + i < size; i++)
			code = (code << 6) | (bytes[offset + i] & 0x3f);
	}

	offset = std::min(offset + len, size);

	return code;
}

static u32 markdownUtf8NextOffset(const std::string& text, u32 offset, u32 end)
{
	u32 i = std::min(offset, end);
	markdownUtf8Next(text, i);
	return std::min(i, end);
}

static f32 markdownTabWidth(Font* font)
{
	f32 spaceWidth = 0;
	auto glyph = font->getGlyph(' ');

	if (glyph)
		spaceWidth = glyph->advanceX;

	return spaceWidth * (f32)ctx->settings.tabSize;
}

static f32 markdownTextWidth(Font* font, const std::string& text, u32 begin, u32 end)
{
	f32 width = 0;
	GlyphCode prev = 0;
	f32 tabWidth = markdownTabWidth(font);
	u32 i = begin;

	while (i < end)
	{
		GlyphCode c = markdownUtf8Next(text, i);

		if (c == '\n' || c == '\r')
			c = ' ';

		auto glyph = font->getGlyph(c);

		if (!glyph && c != '\t')
			continue;

		width += font->getKerning(prev, c);

		if (c == '\t')
			width += tabWidth;
		else
			width += glyph->advanceX;

		prev = c;
	}

	return width;
}

// returns the byte offset inside [begin, end) closest to the given x position
static u32 markdownOffsetAtX(Font* font, const std::string& text, u32 begin, u32 end, f32 x)
{
	f32 currentX = 0;
	GlyphCode prev = 0;
	f32 tabWidth = markdownTabWidth(font);
	u32 i = begin;

	while (i < end)
	{
		u32 charBegin = i;
		GlyphCode c = markdownUtf8Next(text, i);

		if (c == '\n' || c == '\r')
			c = ' ';

		auto glyph = font->getGlyph(c);
		f32 advance = 0;

		if (c == '\t')
			advance = tabWidth;
		else if (glyph)
			advance = font->getKerning(prev, c) + glyph->advanceX;

		if (x < currentX + advance * 0.5f)
			return charBegin;

		currentX += advance;

		if (glyph || c == '\t')
			prev = c;
	}

	return end;
}

// returns the largest byte offset that still fits in maxWidth, advancing at least one char
static u32 markdownFitPrefix(Font* font, const std::string& text, u32 begin, u32 end, f32 maxWidth)
{
	f32 currentX = 0;
	GlyphCode prev = 0;
	f32 tabWidth = markdownTabWidth(font);
	u32 i = begin;

	while (i < end)
	{
		u32 charBegin = i;
		GlyphCode c = markdownUtf8Next(text, i);

		if (c == '\n' || c == '\r')
			c = ' ';

		auto glyph = font->getGlyph(c);
		f32 advance = 0;

		if (c == '\t')
			advance = tabWidth;
		else if (glyph)
			advance = font->getKerning(prev, c) + glyph->advanceX;

		if (charBegin > begin && currentX + advance > maxWidth + 0.5f)
			return charBegin;

		currentX += advance;

		if (glyph || c == '\t')
			prev = c;
	}

	return end;
}

static u32 markdownFindMarker(const std::string& source, u32 from, u32 end, char marker, u32 markerLen)
{
	u32 i = from;

	while (i + markerLen <= end)
	{
		if (source[i] == '\\')
		{
			i += 2;
			continue;
		}

		// a single character marker never matches inside a doubled marker run
		if (markerLen == 1 && i + 1 < end && source[i + 1] == marker)
		{
			i += 2;
			continue;
		}

		bool match = true;

		for (u32 k = 0; k < markerLen; k++)
		{
			if (source[i + k] != marker)
			{
				match = false;
				break;
			}
		}

		if (match)
			return i;

		++i;
	}

	return markdownNoLink;
}

static void markdownParseInline(const std::string& source, u32 begin, u32 end, std::vector<MarkdownSpan>& out, std::vector<std::string>& links)
{
	u32 cur = begin;
	u32 i = begin;
	MarkdownStyleFlags style = MarkdownStyleFlags::None;

	auto flush = [&](u32 upto)
	{
		if (upto > cur)
		{
			MarkdownSpan span;
			span.begin = cur;
			span.end = upto;
			span.style = style;
			out.push_back(span);
		}
	};

	while (i < end)
	{
		char c = source[i];

		if (c == '\\' && i + 1 < end)
		{
			i += 2;
			continue;
		}

		if (c == '`')
		{
			size_t closePos = source.find('`', i + 1);

			if (closePos != std::string::npos && closePos < end)
			{
				flush(i);

				if (closePos > i + 1)
				{
					MarkdownSpan span;
					span.begin = i + 1;
					span.end = (u32)closePos;
					span.style = style | MarkdownStyleFlags::Code;
					out.push_back(span);
				}

				cur = (u32)closePos + 1;
				i = cur;
				continue;
			}

			++i;
			continue;
		}

		if (c == '*' || c == '_')
		{
			u32 markerLen = (i + 1 < end && source[i + 1] == c) ? 2 : 1;
			MarkdownStyleFlags markerStyle = markerLen == 2 ? MarkdownStyleFlags::Bold : MarkdownStyleFlags::Italic;
			bool closing = has(style, markerStyle);

			// underscores inside words are not emphasis markers, so identifiers stay intact
			if (!closing && c == '_' && i > begin && markdownIsWordChar(source[i - 1]))
			{
				++i;
				continue;
			}

			// an opening marker needs a matching closer, otherwise it stays literal text
			if (!closing && markdownFindMarker(source, i + markerLen, end, c, markerLen) == markdownNoLink)
			{
				++i;
				continue;
			}

			flush(i);
			style = style ^ markerStyle;
			cur = i + markerLen;
			i = cur;
			continue;
		}

		if (c == '!' && i + 1 < end && source[i + 1] == '[')
		{
			// images are not loaded, the alt text is shown as italic instead
			size_t closeBracket = source.find(']', i + 2);

			if (closeBracket != std::string::npos && closeBracket + 1 < end && source[closeBracket + 1] == '(')
			{
				size_t closeParen = source.find(')', closeBracket + 2);

				if (closeParen != std::string::npos && closeParen < end)
				{
					flush(i);

					if (closeBracket > i + 2)
					{
						MarkdownSpan span;
						span.begin = i + 2;
						span.end = (u32)closeBracket;
						span.style = style | MarkdownStyleFlags::Italic;
						out.push_back(span);
					}

					cur = (u32)closeParen + 1;
					i = cur;
					continue;
				}
			}

			++i;
			continue;
		}

		if (c == '[')
		{
			size_t closeBracket = source.find(']', i + 1);

			if (closeBracket != std::string::npos && closeBracket + 1 < end && source[closeBracket + 1] == '(')
			{
				size_t closeParen = source.find(')', closeBracket + 2);

				if (closeParen != std::string::npos && closeParen < end)
				{
					flush(i);

					MarkdownSpan span;
					span.begin = i + 1;
					span.end = (u32)closeBracket;
					span.style = style | MarkdownStyleFlags::Link;
					span.linkIndex = (u32)links.size();
					links.push_back(source.substr(closeBracket + 2, closeParen - closeBracket - 2));

					if (span.end > span.begin)
						out.push_back(span);

					cur = (u32)closeParen + 1;
					i = cur;
					continue;
				}
			}

			++i;
			continue;
		}

		++i;
	}

	flush(end);
}

static void markdownMergeBlocks(MarkdownBlock& target, MarkdownBlock& source, u32 breakOffset, u32 breakLen)
{
	// keep the line break selectable, it becomes a breakable space when laid out
	if (breakLen > 0)
	{
		MarkdownSpan gap;
		gap.begin = breakOffset;
		gap.end = breakOffset + breakLen;
		target.spans.push_back(gap);
	}

	target.spans.insert(target.spans.end(), source.spans.begin(), source.spans.end());
	target.end = source.end;
}

static void markdownGetLine(const std::string& source, u32 pos, u32& begin, u32& end, u32& next)
{
	u32 size = (u32)source.size();
	begin = std::min(pos, size);
	end = begin;

	while (end < size && source[end] != '\n')
		++end;

	next = end < size ? end + 1 : size;

	if (end > begin && source[end - 1] == '\r')
		--end;
}

static void markdownTrim(const std::string& source, u32& begin, u32& end)
{
	while (begin < end && (source[begin] == ' ' || source[begin] == '\t'))
		++begin;

	while (end > begin && (source[end - 1] == ' ' || source[end - 1] == '\t'))
		--end;
}

static bool markdownContainsPipe(const std::string& source, u32 begin, u32 end)
{
	for (u32 i = begin; i < end; i++)
	{
		if (source[i] == '\\' && i + 1 < end)
		{
			++i;
			continue;
		}

		if (source[i] == '|')
			return true;
	}

	return false;
}

static void markdownSplitTableRow(const std::string& source, u32 begin, u32 end, std::vector<std::pair<u32, u32>>& cells)
{
	cells.clear();

	// a leading pipe only marks the row start, it does not introduce an empty cell
	u32 t = begin;

	while (t < end && (source[t] == ' ' || source[t] == '\t'))
		++t;

	if (t < end && source[t] == '|')
		begin = t + 1;

	// a trailing pipe only marks the row end
	u32 stop = end;
	u32 e = end;

	while (e > begin && (source[e - 1] == ' ' || source[e - 1] == '\t'))
		--e;

	if (e > begin && source[e - 1] == '|' && !(e >= begin + 2 && source[e - 2] == '\\'))
		stop = e - 1;

	u32 cellBegin = begin;
	u32 i = begin;

	while (i < stop)
	{
		if (source[i] == '\\' && i + 1 < stop)
		{
			i += 2;
			continue;
		}

		if (source[i] == '|')
		{
			cells.push_back({ cellBegin, i });
			++i;
			cellBegin = i;
			continue;
		}

		++i;
	}

	cells.push_back({ cellBegin, stop });

	for (auto& cell : cells)
		markdownTrim(source, cell.first, cell.second);
}

static bool markdownParseTableSeparator(const std::string& source, u32 begin, u32 end, std::vector<MarkdownAlign>& aligns)
{
	std::vector<std::pair<u32, u32>> cells;
	std::vector<MarkdownAlign> parsed;
	markdownSplitTableRow(source, begin, end, cells);

	if (cells.empty())
		return false;

	for (auto& cell : cells)
	{
		u32 i = cell.first;
		u32 j = cell.second;

		if (i >= j)
			return false;

		bool leftColon = source[i] == ':';

		if (leftColon)
			++i;

		bool rightColon = j > i && source[j - 1] == ':';

		if (rightColon)
			--j;

		if (i >= j)
			return false;

		for (u32 k = i; k < j; k++)
		{
			if (source[k] != '-')
				return false;
		}

		MarkdownAlign align = MarkdownAlign::Left;

		if (leftColon && rightColon)
			align = MarkdownAlign::Center;
		else if (rightColon)
			align = MarkdownAlign::Right;

		parsed.push_back(align);
	}

	aligns = parsed;

	return true;
}

static void markdownParseTableRow(const std::string& source, u32 begin, u32 end, u32 columnCount, bool header, std::vector<std::string>& links, MarkdownTableRow& row)
{
	std::vector<std::pair<u32, u32>> cells;
	markdownSplitTableRow(source, begin, end, cells);
	row.cells.clear();

	for (u32 c = 0; c < columnCount; c++)
	{
		MarkdownTableCell cell;

		if (c < (u32)cells.size())
		{
			cell.begin = cells[c].first;
			cell.end = cells[c].second;
			markdownParseInline(source, cell.begin, cell.end, cell.spans, links);

			if (header)
			{
				for (auto& span : cell.spans)
					span.style = span.style | MarkdownStyleFlags::Bold;
			}
		}

		row.cells.push_back(cell);
	}
}

static void markdownParse(const std::string& source, std::vector<MarkdownBlock>& blocks, std::vector<std::string>& links)
{
	u32 size = (u32)source.size();
	u32 pos = 0;
	i32 lastBlock = -1;
	bool prevBlank = true;

	while (pos < size)
	{
		u32 lineBegin = pos;
		u32 lineEnd = lineBegin;

		while (lineEnd < size && source[lineEnd] != '\n')
			++lineEnd;

		u32 nextPos = lineEnd < size ? lineEnd + 1 : size;
		u32 contentEnd = lineEnd;

		if (contentEnd > lineBegin && source[contentEnd - 1] == '\r')
			--contentEnd;

		u32 trimBegin = lineBegin;

		while (trimBegin < contentEnd && (source[trimBegin] == ' ' || source[trimBegin] == '\t'))
			++trimBegin;

		u32 trimEnd = contentEnd;

		while (trimEnd > trimBegin && (source[trimEnd - 1] == ' ' || source[trimEnd - 1] == '\t'))
			--trimEnd;

		if (trimBegin == trimEnd)
		{
			prevBlank = true;
			lastBlock = -1;
			pos = nextPos;
			continue;
		}

		// indented code block, four leading columns, it cannot interrupt a paragraph or a list item
		{
			u32 indentColumns = 0;
			u32 indentByte = lineBegin;

			while (indentByte < contentEnd)
			{
				if (source[indentByte] == ' ')
				{
					++indentColumns;
					++indentByte;
				}
				else if (source[indentByte] == '\t')
				{
					indentColumns += ctx->settings.tabSize;
					++indentByte;
				}
				else
				{
					break;
				}
			}

			bool continuingProse = lastBlock >= 0 && !prevBlank
				&& (blocks[lastBlock].type == MarkdownBlock::Type::Paragraph
					|| blocks[lastBlock].type == MarkdownBlock::Type::ListItem);

			// deeply indented list items are nested lists, not code
			bool lineStartsList = false;

			if (trimBegin < trimEnd)
			{
				char firstChar = source[trimBegin];

				if ((firstChar == '-' || firstChar == '*' || firstChar == '+')
					&& trimBegin + 1 < trimEnd && (source[trimBegin + 1] == ' ' || source[trimBegin + 1] == '\t'))
				{
					lineStartsList = true;
				}
				else if (markdownIsDigit(firstChar))
				{
					u32 digitEnd = trimBegin;

					while (digitEnd < trimEnd && markdownIsDigit(source[digitEnd]))
						++digitEnd;

					if (digitEnd + 1 < trimEnd && (source[digitEnd] == '.' || source[digitEnd] == ')')
						&& (source[digitEnd + 1] == ' ' || source[digitEnd + 1] == '\t'))
					{
						lineStartsList = true;
					}
				}
			}

			if (indentColumns >= 4 && !continuingProse && !lineStartsList)
			{
				// strip exactly four columns of indentation, keep any extra spacing
				u32 strippedBegin = lineBegin;
				u32 strippedColumns = 0;

				while (strippedBegin < contentEnd && strippedColumns < 4)
				{
					if (source[strippedBegin] == ' ')
					{
						++strippedColumns;
						++strippedBegin;
					}
					else if (source[strippedBegin] == '\t')
					{
						strippedColumns += ctx->settings.tabSize;
						++strippedBegin;
					}
					else
					{
						break;
					}
				}

				MarkdownBlock block;
				block.type = MarkdownBlock::Type::Code;
				block.begin = strippedBegin;
				block.end = contentEnd;

				if (contentEnd > strippedBegin)
				{
					MarkdownSpan span;
					span.begin = strippedBegin;
					span.end = contentEnd;
					block.spans.push_back(span);
				}

				blocks.push_back(block);

				lastBlock = -1;
				prevBlank = false;
				pos = nextPos;
				continue;
			}
		}

		// fenced code block, each source line becomes its own block so wrapping does not merge them
		if (trimEnd - trimBegin >= 3 && source.compare(trimBegin, 3, "```") == 0)
		{
			// a fence opened and closed on the same line is a single line code block
			u32 singleLineClose = (u32)source.find("```", trimBegin + 3);

			if (singleLineClose != (u32)std::string::npos && singleLineClose + 3 <= trimEnd)
			{
				u32 codeBegin = trimBegin + 3;
				u32 codeEnd = singleLineClose;

				while (codeEnd > codeBegin && (source[codeEnd - 1] == ' ' || source[codeEnd - 1] == '\t' || source[codeEnd - 1] == '\r'))
					--codeEnd;

				if (codeEnd > codeBegin)
				{
					MarkdownBlock block;
					block.type = MarkdownBlock::Type::Code;
					block.begin = codeBegin;
					block.end = codeEnd;

					MarkdownSpan span;
					span.begin = codeBegin;
					span.end = codeEnd;
					block.spans.push_back(span);
					blocks.push_back(block);
				}

				pos = nextPos;
				prevBlank = false;
				lastBlock = -1;
				continue;
			}

			pos = nextPos;

			while (pos < size)
			{
				u32 codeBegin = pos;
				u32 codeEnd = codeBegin;

				while (codeEnd < size && source[codeEnd] != '\n')
					++codeEnd;

				u32 codeNext = codeEnd < size ? codeEnd + 1 : size;
				u32 codeTrimBegin = codeBegin;

				while (codeTrimBegin < codeEnd && (source[codeTrimBegin] == ' ' || source[codeTrimBegin] == '\t'))
					++codeTrimBegin;

				if (codeEnd - codeTrimBegin >= 3 && source.compare(codeTrimBegin, 3, "```") == 0)
				{
					pos = codeNext;
					break;
				}

				u32 actualEnd = codeEnd;

				if (actualEnd > codeBegin && source[actualEnd - 1] == '\r')
					--actualEnd;

				MarkdownBlock block;
				block.type = MarkdownBlock::Type::Code;
				block.begin = codeBegin;
				block.end = actualEnd;

				if (actualEnd > codeBegin)
				{
					MarkdownSpan span;
					span.begin = codeBegin;
					span.end = actualEnd;
					block.spans.push_back(span);
				}

				blocks.push_back(block);
				pos = codeNext;
			}

			prevBlank = false;
			lastBlock = -1;
			continue;
		}

		// headings
		u32 hashCount = 0;

		while (trimBegin + hashCount < trimEnd && source[trimBegin + hashCount] == '#' && hashCount < 7)
			++hashCount;

		if (hashCount >= 1 && hashCount <= 6)
		{
			u32 contentBegin = trimBegin + hashCount;

			if (contentBegin >= trimEnd || source[contentBegin] == ' ' || source[contentBegin] == '\t')
			{
				while (contentBegin < trimEnd && (source[contentBegin] == ' ' || source[contentBegin] == '\t'))
					++contentBegin;

				u32 headingEnd = trimEnd;
				u32 hashEnd = headingEnd;

				while (hashEnd > contentBegin && source[hashEnd - 1] == '#')
					--hashEnd;

				if (hashEnd < headingEnd && hashEnd > contentBegin
					&& (source[hashEnd - 1] == ' ' || source[hashEnd - 1] == '\t'))
				{
					while (hashEnd > contentBegin && (source[hashEnd - 1] == ' ' || source[hashEnd - 1] == '\t'))
						--hashEnd;

					headingEnd = hashEnd;
				}

				MarkdownBlock block;
				block.type = MarkdownBlock::Type::Heading;
				block.level = hashCount;
				block.begin = trimBegin;
				block.end = headingEnd;
				markdownParseInline(source, contentBegin, headingEnd, block.spans, links);
				blocks.push_back(block);

				lastBlock = -1;
				prevBlank = false;
				pos = nextPos;
				continue;
			}
		}

		// horizontal rules
		if (trimEnd - trimBegin >= 3)
		{
			char ruleChar = source[trimBegin];

			if (ruleChar == '-' || ruleChar == '*' || ruleChar == '_')
			{
				u32 markerCount = 0;
				bool isRule = true;

				for (u32 i = trimBegin; i < trimEnd; i++)
				{
					if (source[i] == ruleChar)
						++markerCount;
					else if (source[i] != ' ' && source[i] != '\t')
					{
						isRule = false;
						break;
					}
				}

				if (isRule && markerCount >= 3)
				{
					MarkdownBlock block;
					block.type = MarkdownBlock::Type::Rule;
					block.begin = trimBegin;
					block.end = trimEnd;
					blocks.push_back(block);

					lastBlock = -1;
					prevBlank = false;
					pos = nextPos;
					continue;
				}
			}
		}

		// block quotes
		if (source[trimBegin] == '>')
		{
			u32 contentBegin = trimBegin;

			while (contentBegin < trimEnd && source[contentBegin] == '>')
			{
				++contentBegin;

				if (contentBegin < trimEnd && (source[contentBegin] == ' ' || source[contentBegin] == '\t'))
					++contentBegin;
			}

			MarkdownBlock block;
			block.type = MarkdownBlock::Type::Quote;
			block.begin = trimBegin;
			block.end = trimEnd;
			markdownParseInline(source, contentBegin, trimEnd, block.spans, links);

			if (lastBlock >= 0 && blocks[lastBlock].type == MarkdownBlock::Type::Quote && !prevBlank)
				markdownMergeBlocks(blocks[lastBlock], block, lineBegin > 0 ? lineBegin - 1 : lineBegin, lineBegin > 0 ? 1 : 0);
			else
			{
				blocks.push_back(block);
				lastBlock = (i32)blocks.size() - 1;
			}

			prevBlank = false;
			pos = nextPos;
			continue;
		}

		// list items
		{
			bool isList = false;
			bool ordered = false;
			u32 contentBegin = trimBegin;
			u32 leadingSpaces = 0;

			while (lineBegin + leadingSpaces < trimBegin && source[lineBegin + leadingSpaces] == ' ')
				++leadingSpaces;

			if ((source[trimBegin] == '-' || source[trimBegin] == '*' || source[trimBegin] == '+')
				&& trimBegin + 1 < trimEnd && (source[trimBegin + 1] == ' ' || source[trimBegin + 1] == '\t'))
			{
				isList = true;
				contentBegin = trimBegin + 1;

				while (contentBegin < trimEnd && (source[contentBegin] == ' ' || source[contentBegin] == '\t'))
					++contentBegin;
			}
			else if (markdownIsDigit(source[trimBegin]))
			{
				u32 digitEnd = trimBegin;

				while (digitEnd < trimEnd && markdownIsDigit(source[digitEnd]))
					++digitEnd;

				if (digitEnd + 1 < trimEnd && (source[digitEnd] == '.' || source[digitEnd] == ')')
					&& (source[digitEnd + 1] == ' ' || source[digitEnd + 1] == '\t'))
				{
					isList = true;
					ordered = true;
					contentBegin = digitEnd + 2;

					while (contentBegin < trimEnd && (source[contentBegin] == ' ' || source[contentBegin] == '\t'))
						++contentBegin;
				}
			}

			if (isList)
			{
				MarkdownBlock block;
				block.type = MarkdownBlock::Type::ListItem;
				block.level = std::min<u32>(leadingSpaces / 2, 8);
				block.ordered = ordered;
				block.begin = trimBegin;
				block.end = trimEnd;

				// the ordered marker end is captured before a possible task marker
				u32 markerEnd = contentBegin;

				if (contentBegin + 2 < trimEnd && source[contentBegin] == '[')
				{
					char taskState = source[contentBegin + 1];

					if ((taskState == ' ' || taskState == 'x' || taskState == 'X') && source[contentBegin + 2] == ']'
						&& (contentBegin + 3 >= trimEnd || source[contentBegin + 3] == ' ' || source[contentBegin + 3] == '\t'))
					{
						block.task = true;
						block.taskChecked = taskState != ' ';
						contentBegin += 3;

						while (contentBegin < trimEnd && (source[contentBegin] == ' ' || source[contentBegin] == '\t'))
							++contentBegin;
					}
				}

				if (ordered)
				{
					MarkdownSpan marker;
					marker.begin = trimBegin;
					marker.end = markerEnd;
					block.spans.push_back(marker);
				}

				markdownParseInline(source, contentBegin, trimEnd, block.spans, links);
				blocks.push_back(block);
				lastBlock = (i32)blocks.size() - 1;

				prevBlank = false;
				pos = nextPos;
				continue;
			}
		}

		// pipe tables, the separator row after the header decides the columns and their alignment
		if (markdownContainsPipe(source, trimBegin, trimEnd))
		{
			u32 separatorBegin = 0, separatorEnd = 0, separatorNext = size;

			if (nextPos < size)
				markdownGetLine(source, nextPos, separatorBegin, separatorEnd, separatorNext);

			u32 separatorTrimBegin = separatorBegin;
			u32 separatorTrimEnd = separatorEnd;
			markdownTrim(source, separatorTrimBegin, separatorTrimEnd);

			std::vector<MarkdownAlign> aligns;
			std::vector<std::pair<u32, u32>> headerCells;
			markdownSplitTableRow(source, trimBegin, trimEnd, headerCells);

			if (separatorTrimBegin < separatorTrimEnd
				&& markdownParseTableSeparator(source, separatorTrimBegin, separatorTrimEnd, aligns)
				&& headerCells.size() == aligns.size())
			{
				MarkdownBlock block;
				block.type = MarkdownBlock::Type::Table;
				block.begin = trimBegin;
				block.end = separatorTrimEnd;
				block.columnCount = (u32)aligns.size();
				block.aligns = aligns;

				MarkdownTableRow headerRow;
				markdownParseTableRow(source, trimBegin, trimEnd, block.columnCount, true, links, headerRow);
				block.rows.push_back(headerRow);

				pos = separatorNext;

				while (pos < size)
				{
					u32 rowBegin = 0, rowEnd = 0, rowNext = size;
					markdownGetLine(source, pos, rowBegin, rowEnd, rowNext);

					u32 rowTrimBegin = rowBegin;
					u32 rowTrimEnd = rowEnd;
					markdownTrim(source, rowTrimBegin, rowTrimEnd);

					if (rowTrimBegin >= rowTrimEnd || !markdownContainsPipe(source, rowTrimBegin, rowTrimEnd))
						break;

					MarkdownTableRow row;
					markdownParseTableRow(source, rowTrimBegin, rowTrimEnd, block.columnCount, false, links, row);
					block.rows.push_back(row);
					block.end = rowTrimEnd;
					pos = rowNext;
				}

				blocks.push_back(block);
				lastBlock = -1;
				prevBlank = false;
				continue;
			}
		}

		// paragraphs, consecutive lines are merged and wrapped as one block
		MarkdownBlock block;
		block.type = MarkdownBlock::Type::Paragraph;
		block.begin = trimBegin;
		block.end = trimEnd;
		markdownParseInline(source, trimBegin, trimEnd, block.spans, links);

		if (lastBlock >= 0 && !prevBlank
			&& (blocks[lastBlock].type == MarkdownBlock::Type::Paragraph || blocks[lastBlock].type == MarkdownBlock::Type::ListItem))
		{
			markdownMergeBlocks(blocks[lastBlock], block, lineBegin > 0 ? lineBegin - 1 : lineBegin, lineBegin > 0 ? 1 : 0);
		}
		else
		{
			blocks.push_back(block);
			lastBlock = (i32)blocks.size() - 1;
		}

		prevBlank = false;
		pos = nextPos;
	}
}

static Font* markdownThemeFont(const char* name)
{
	if (!name || !*name)
		return nullptr;

	return (Font*)themeFontGet(name);
}

static void markdownResolveFonts(const MarkdownSettings& settings, Font* fonts[(u32)MarkdownFontRole::Count], Font* bodyFallback)
{
	auto pick = [&](const char* name, Font* fallback) -> Font*
	{
		Font* font = markdownThemeFont(name);

		if (!font)
			font = fallback;

		if (!font)
			font = markdownThemeFont("normal");

		if (!font)
			font = bodyFallback;

		return font;
	};

	fonts[(u32)MarkdownFontRole::Body] = pick(settings.bodyFont, nullptr);
	fonts[(u32)MarkdownFontRole::Bold] = pick(settings.boldFont, fonts[(u32)MarkdownFontRole::Body]);
	fonts[(u32)MarkdownFontRole::Italic] = pick(settings.italicFont, fonts[(u32)MarkdownFontRole::Body]);
	fonts[(u32)MarkdownFontRole::BoldItalic] = pick(settings.boldItalicFont, fonts[(u32)MarkdownFontRole::Bold]);
	fonts[(u32)MarkdownFontRole::Code] = pick(settings.codeFont, fonts[(u32)MarkdownFontRole::Body]);

	Font* previous = fonts[(u32)MarkdownFontRole::Body];

	for (u32 i = 0; i < 6; i++)
	{
		Font* font = markdownThemeFont(settings.headingFonts[i]);

		if (!font)
			font = markdownThemeFont("large");

		if (!font)
			font = previous;

		fonts[(u32)MarkdownFontRole::Heading1 + i] = font;
		previous = font;
	}
}

static MarkdownFontRole markdownRoleFor(const MarkdownBlock& block, MarkdownStyleFlags style)
{
	if (block.type == MarkdownBlock::Type::Code || has(style, MarkdownStyleFlags::Code))
		return MarkdownFontRole::Code;

	if (block.type == MarkdownBlock::Type::Heading && block.level >= 1 && block.level <= 6)
		return (MarkdownFontRole)((u32)MarkdownFontRole::Heading1 + block.level - 1);

	if (has(style, MarkdownStyleFlags::Bold) && has(style, MarkdownStyleFlags::Italic))
		return MarkdownFontRole::BoldItalic;

	if (has(style, MarkdownStyleFlags::Bold))
		return MarkdownFontRole::Bold;

	if (has(style, MarkdownStyleFlags::Italic))
		return MarkdownFontRole::Italic;

	return MarkdownFontRole::Body;
}

static Color markdownRunColor(const MarkdownSettings& settings, const MarkdownLine& line, const MarkdownRun& run, bool linkHovered)
{
	if (has(run.style, MarkdownStyleFlags::Link))
		return tintApply(linkHovered ? settings.linkHoverColor : settings.linkColor, TintColorType::Text);

	if (has(run.style, MarkdownStyleFlags::Code))
		return tintApply(settings.codeTextColor, TintColorType::Text);

	if (line.quote)
		return tintApply(settings.quoteTextColor, TintColorType::Text);

	if (run.font >= MarkdownFontRole::Heading1 && run.font <= MarkdownFontRole::Heading6)
		return tintApply(settings.headingColor, TintColorType::Text);

	return tintApply(settings.textColor, TintColorType::Text);
}

static void markdownAddRun(MarkdownLine& line, const MarkdownToken& token, f32 x, f32 width)
{
	if (token.begin == token.end)
		return;

	if (!line.runs.empty())
	{
		auto& last = line.runs.back();

		// merge adjacent compatible runs, keeps the command count low and hit testing simple
		if (last.font == token.font && last.style == token.style && last.linkIndex == token.linkIndex && last.srcEnd == token.begin)
		{
			last.srcEnd = token.end;
			last.width += width;
			return;
		}
	}

	MarkdownRun run;
	run.x = x;
	run.width = width;
	run.srcBegin = token.begin;
	run.srcEnd = token.end;
	run.font = token.font;
	run.style = token.style;
	run.linkIndex = token.linkIndex;
	line.runs.push_back(run);
}

static void markdownLayoutBlock(
	MarkdownWidgetState& state,
	const MarkdownBlock& block,
	const MarkdownSettings& settings,
	Font* const* fonts,
	const std::string& source,
	f32 maxWidth,
	f32 scale,
	f32& penY)
{
	f32 indent = 0;

	if (block.type == MarkdownBlock::Type::ListItem)
		indent = settings.listIndent * scale * (f32)(block.level + 1);
	else if (block.type == MarkdownBlock::Type::Quote)
		indent = (settings.quoteIndent + settings.quoteBarWidth) * scale;

	bool codeBlock = block.type == MarkdownBlock::Type::Code;
	f32 lineGap = (codeBlock ? settings.codeLineSpacing : settings.lineSpacing) * scale;

	// split the styled spans into words and space runs
	std::vector<MarkdownToken> tokens;

	for (auto& span : block.spans)
	{
		MarkdownFontRole role = markdownRoleFor(block, span.style);
		u32 tokenBegin = span.begin;
		u32 i = span.begin;

		if (i >= span.end)
			continue;

		bool tokenSpace = markdownIsSpace(markdownUtf8Next(source, i));

		i = span.begin;

		while (i < span.end)
		{
			u32 charBegin = i;
			bool isSpace = markdownIsSpace(markdownUtf8Next(source, i));

			if (isSpace != tokenSpace)
			{
				MarkdownToken token;
				token.begin = tokenBegin;
				token.end = charBegin;
				token.font = role;
				token.style = span.style;
				token.linkIndex = span.linkIndex;
				token.space = tokenSpace;
				token.width = markdownTextWidth(fonts[(u32)role], source, token.begin, token.end);
				tokens.push_back(token);

				tokenBegin = charBegin;
				tokenSpace = isSpace;
			}
		}

		if (tokenBegin < span.end)
		{
			MarkdownToken token;
			token.begin = tokenBegin;
			token.end = span.end;
			token.font = role;
			token.style = span.style;
			token.linkIndex = span.linkIndex;
			token.space = tokenSpace;
			token.width = markdownTextWidth(fonts[(u32)role], source, token.begin, token.end);
			tokens.push_back(token);
		}
	}

	MarkdownLine line;
	f32 x = indent;
	bool hasContent = false;
	bool isFirstLine = true;
	bool hasPendingSpace = false;
	f32 pendingWidth = 0;
	u32 pendingBegin = 0;
	u32 pendingEnd = 0;
	MarkdownFontRole pendingFont = MarkdownFontRole::Body;
	MarkdownStyleFlags pendingStyle = MarkdownStyleFlags::None;
	u32 pendingLink = markdownNoLink;
	f32 firstLineY = penY;

	auto beginLine = [&]()
	{
		line = MarkdownLine();
		line.hardBreak = isFirstLine;
		line.codeBlock = codeBlock;
		line.quote = block.type == MarkdownBlock::Type::Quote;
		line.blockBegin = block.begin;
		line.blockEnd = block.end;

		if (block.type == MarkdownBlock::Type::ListItem && isFirstLine)
		{
			f32 markerX = settings.listIndent * scale * (f32)block.level + settings.listIndent * 0.25f * scale;

			if (block.task)
			{
				line.task = true;
				line.taskChecked = block.taskChecked;
				line.bulletX = markerX;
			}
			else if (!block.ordered)
			{
				line.bullet = true;
				line.bulletX = markerX;
			}
		}

		x = indent;
		hasContent = false;
	};

	auto flushLine = [&]()
	{
		if (line.runs.empty() && !codeBlock)
			return;

		f32 maxHeight = 0;
		f32 maxAscender = 0;

		for (auto& run : line.runs)
		{
			Font* font = fonts[(u32)run.font];

			if (!font)
				continue;

			maxHeight = std::max(maxHeight, font->getMetrics().height);
			maxAscender = std::max(maxAscender, font->getMetrics().ascender);
		}

		if (maxHeight <= 0)
		{
			Font* font = fonts[(u32)markdownRoleFor(block, MarkdownStyleFlags::None)];

			if (!font)
				font = fonts[(u32)MarkdownFontRole::Body];

			maxHeight = font->getMetrics().height;
			maxAscender = font->getMetrics().ascender;
		}

		line.y = penY;
		line.height = maxHeight;
		line.baseline = maxAscender;
		state.lines.push_back(line);
		penY += maxHeight + lineGap;
		isFirstLine = false;
		hasPendingSpace = false;
		pendingWidth = 0;
	};

	beginLine();

	for (auto& token : tokens)
	{
		if (token.space)
		{
			if (!hasContent)
			{
				// code blocks keep their indentation, prose skips the leading spaces
				if (codeBlock)
				{
					markdownAddRun(line, token, x, token.width);
					x += token.width;
				}

				continue;
			}

			if (hasPendingSpace
				&& (token.begin != pendingEnd || token.font != pendingFont
					|| token.style != pendingStyle || token.linkIndex != pendingLink))
			{
				MarkdownToken spaceToken;
				spaceToken.begin = pendingBegin;
				spaceToken.end = pendingEnd;
				spaceToken.font = pendingFont;
				spaceToken.style = pendingStyle;
				spaceToken.linkIndex = pendingLink;
				spaceToken.space = true;
				markdownAddRun(line, spaceToken, x, pendingWidth);
				x += pendingWidth;
				hasPendingSpace = false;
				pendingWidth = 0;
			}

			if (!hasPendingSpace)
			{
				pendingBegin = token.begin;
				pendingFont = token.font;
				pendingStyle = token.style;
				pendingLink = token.linkIndex;
				hasPendingSpace = true;
			}

			pendingEnd = token.end;
			pendingWidth += token.width;
			continue;
		}

		f32 spaceWidth = hasPendingSpace ? pendingWidth : 0;

		if (hasContent && x + spaceWidth + token.width > maxWidth + 0.5f)
		{
			bool wrappedAtSpace = hasPendingSpace;

			flushLine();
			beginLine();
			line.wrapAtSpace = wrappedAtSpace;
			hasPendingSpace = false;
			pendingWidth = 0;
		}

		if (hasPendingSpace)
		{
			MarkdownToken spaceToken;
			spaceToken.begin = pendingBegin;
			spaceToken.end = pendingEnd;
			spaceToken.font = pendingFont;
			spaceToken.style = pendingStyle;
			spaceToken.linkIndex = pendingLink;
			spaceToken.space = true;
			markdownAddRun(line, spaceToken, x, pendingWidth);
			x += pendingWidth;
			hasPendingSpace = false;
			pendingWidth = 0;
		}

		Font* font = fonts[(u32)token.font];

		// hard split words that do not fit on an empty line
		while (token.width > (maxWidth - x) + 0.5f && (maxWidth - x) > 0.5f)
		{
			u32 fitEnd = markdownFitPrefix(font, source, token.begin, token.end, maxWidth - x);

			if (fitEnd <= token.begin)
				fitEnd = markdownUtf8NextOffset(source, token.begin, token.end);

			MarkdownToken part = token;
			part.end = fitEnd;
			part.width = markdownTextWidth(font, source, part.begin, part.end);
			markdownAddRun(line, part, x, part.width);
			x += part.width;
			token.begin = fitEnd;

			if (token.begin >= token.end)
			{
				token.width = 0;
				break;
			}

			token.width = markdownTextWidth(font, source, token.begin, token.end);
			flushLine();
			beginLine();
		}

		if (token.begin < token.end)
		{
			markdownAddRun(line, token, x, token.width);
			x += token.width;
		}

		hasContent = true;
	}

	flushLine();

	// the trailing line gap belongs between lines, not after the block
	if (penY > firstLineY)
		penY -= lineGap;
}

static void markdownLayoutTable(
	MarkdownWidgetState& state,
	const MarkdownBlock& block,
	const MarkdownSettings& settings,
	Font* const* fonts,
	const std::string& source,
	f32 maxWidth,
	f32 scale,
	f32& penY)
{
	u32 columnCount = block.columnCount;

	if (columnCount == 0)
		return;

	f32 padX = settings.tableCellPaddingX * scale;
	f32 padY = settings.tableCellPaddingY * scale;
	f32 minColumnWidth = settings.tableMinColumnWidth * scale;

	// natural content width of every column
	std::vector<f32> natural(columnCount, 0);

	for (auto& row : block.rows)
	{
		for (u32 c = 0; c < columnCount && c < (u32)row.cells.size(); c++)
		{
			f32 width = 0;

			for (auto& span : row.cells[c].spans)
			{
				MarkdownFontRole role = markdownRoleFor(block, span.style);
				width += markdownTextWidth(fonts[(u32)role], source, span.begin, span.end);
			}

			natural[c] = std::max(natural[c], width);
		}
	}

	std::vector<f32> columnWidth(columnCount);
	f32 contentAvailable = std::max(maxWidth - padX * 2.0f * (f32)columnCount, minColumnWidth * (f32)columnCount);
	f32 naturalSum = 0;

	for (auto width : natural)
		naturalSum += width;

	if (naturalSum <= contentAvailable || naturalSum <= 0)
	{
		for (u32 c = 0; c < columnCount; c++)
			columnWidth[c] = std::max(natural[c], minColumnWidth);
	}
	else
	{
		for (u32 c = 0; c < columnCount; c++)
			columnWidth[c] = std::max(natural[c] * contentAvailable / naturalSum, minColumnWidth);

		// shrink the widest columns until the table fits
		f32 total = 0;

		for (auto width : columnWidth)
			total += width;

		while (total > contentAvailable + 0.5f)
		{
			i32 widest = -1;

			for (u32 c = 0; c < columnCount; c++)
			{
				if (columnWidth[c] > minColumnWidth + 0.5f && (widest < 0 || columnWidth[c] > columnWidth[widest]))
					widest = (i32)c;
			}

			if (widest < 0)
				break;

			f32 shrink = std::min(total - contentAvailable, columnWidth[widest] - minColumnWidth);
			columnWidth[widest] -= shrink;
			total -= shrink;
		}

		if (total > contentAvailable + 0.5f)
		{
			f32 factor = contentAvailable / total;

			for (auto& width : columnWidth)
				width *= factor;
		}
	}

	f32 tableWidth = 0;
	std::vector<f32> columnX(columnCount);

	for (u32 c = 0; c < columnCount; c++)
	{
		columnX[c] = tableWidth;
		tableWidth += columnWidth[c] + padX * 2.0f;
	}

	Font* bodyFont = fonts[(u32)MarkdownFontRole::Body];
	f32 lineHeight = 0;
	f32 baseline = 0;

	// cells may mix body, bold, italic and code fonts, use the tallest metrics for the whole table
	for (u32 i = (u32)MarkdownFontRole::Body; i <= (u32)MarkdownFontRole::Code; i++)
	{
		Font* font = fonts[i];

		if (!font)
			continue;

		lineHeight = std::max(lineHeight, font->getMetrics().height);
		baseline = std::max(baseline, font->getMetrics().ascender);
	}

	if (lineHeight <= 0)
	{
		lineHeight = bodyFont->getMetrics().height;
		baseline = bodyFont->getMetrics().ascender;
	}

	for (u32 r = 0; r < (u32)block.rows.size(); r++)
	{
		auto& row = block.rows[r];
		std::vector<std::vector<MarkdownLine>> cellLines(columnCount);
		size_t maxLineCount = 1;

		for (u32 c = 0; c < columnCount; c++)
		{
			if (c >= (u32)row.cells.size())
				continue;

			MarkdownBlock cellBlock;
			cellBlock.type = MarkdownBlock::Type::Paragraph;
			cellBlock.begin = row.cells[c].begin;
			cellBlock.end = row.cells[c].end;
			cellBlock.spans = row.cells[c].spans;

			MarkdownWidgetState cellState;
			f32 cellPenY = 0;
			markdownLayoutBlock(cellState, cellBlock, settings, fonts, source, columnWidth[c], scale, cellPenY);
			cellLines[c] = std::move(cellState.lines);
			maxLineCount = std::max(maxLineCount, cellLines[c].size());
		}

		f32 rowTop = penY;
		f32 cellLineGap = settings.lineSpacing * scale;
		f32 rowHeight = (f32)maxLineCount * lineHeight + (f32)(maxLineCount - 1) * cellLineGap + padY * 2.0f;

		for (size_t k = 0; k < maxLineCount; k++)
		{
			MarkdownLine line;
			line.y = rowTop + padY + (f32)k * (lineHeight + cellLineGap);
			line.height = lineHeight;
			line.baseline = baseline;
			line.hardBreak = true;
			line.tableColumns = columnCount;
			line.blockBegin = block.begin;
			line.blockEnd = block.end;

			for (u32 c = 0; c < columnCount; c++)
			{
				if (k >= cellLines[c].size())
					continue;

				f32 lineWidth = 0;

				for (auto& run : cellLines[c][k].runs)
					lineWidth = std::max(lineWidth, run.x + run.width);

				MarkdownAlign align = c < (u32)block.aligns.size() ? block.aligns[c] : MarkdownAlign::Left;
				f32 alignOffset = 0;

				if (align == MarkdownAlign::Center)
					alignOffset = (columnWidth[c] - lineWidth) * 0.5f;
				else if (align == MarkdownAlign::Right)
					alignOffset = columnWidth[c] - lineWidth;

				f32 offsetX = columnX[c] + padX + alignOffset;

				for (auto& run : cellLines[c][k].runs)
				{
					MarkdownRun cellRun = run;
					cellRun.x += offsetX;
					cellRun.cellIndex = c;
					line.runs.push_back(cellRun);
				}
			}

			state.lines.push_back(line);
		}

		MarkdownTableRowLayout rowLayout;
		rowLayout.y = rowTop;
		rowLayout.height = rowHeight;
		rowLayout.x = 0;
		rowLayout.width = tableWidth;
		rowLayout.header = r == 0;

		for (u32 c = 0; c <= columnCount; c++)
			rowLayout.columnEdges.push_back(c < columnCount ? columnX[c] : tableWidth);

		state.tables.push_back(rowLayout);
		penY = rowTop + rowHeight;
	}
}

static void markdownLayout(
	MarkdownWidgetState& state,
	const std::vector<MarkdownBlock>& blocks,
	const MarkdownSettings& settings,
	Font* const* fonts,
	const std::string& source,
	f32 maxWidth,
	f32 scale)
{
	state.lines.clear();
	state.codePanels.clear();
	state.tables.clear();
	f32 penY = 0;
	i32 previousType = -1;

	for (auto& block : blocks)
	{
		if (!state.lines.empty() && previousType >= 0)
		{
			bool tight =
				(block.type == MarkdownBlock::Type::ListItem && previousType == (i32)MarkdownBlock::Type::ListItem)
				|| (block.type == MarkdownBlock::Type::Code && previousType == (i32)MarkdownBlock::Type::Code);

			if (block.type == MarkdownBlock::Type::Code && previousType == (i32)MarkdownBlock::Type::Code)
			{
				// every code line is its own block, keep the configured line spacing between them
				penY += settings.codeLineSpacing * scale;
			}
			else if (!tight)
			{
				penY += settings.blockSpacing * scale;

				if (block.type == MarkdownBlock::Type::Heading)
					penY += settings.headingSpacing * scale;
			}
		}

		if (block.type == MarkdownBlock::Type::Rule)
		{
			MarkdownLine line;
			line.y = penY;
			line.height = settings.ruleSpacing * scale;
			line.baseline = line.height * 0.5f;
			line.rule = true;
			line.hardBreak = true;
			line.blockBegin = block.begin;
			line.blockEnd = block.end;
			state.lines.push_back(line);
			penY += line.height;
		}
		else if (block.type == MarkdownBlock::Type::Table)
		{
			markdownLayoutTable(state, block, settings, fonts, source, maxWidth, scale, penY);
		}
		else
		{
			markdownLayoutBlock(state, block, settings, fonts, source, maxWidth, scale, penY);
		}

		previousType = (i32)block.type;
	}

	// group the contiguous code lines into panels, used for the background, the copy button and culling
	for (size_t i = 0; i < state.lines.size(); )
	{
		if (!state.lines[i].codeBlock)
		{
			++i;
			continue;
		}

		size_t first = i;
		size_t last = i;

		while (last + 1 < state.lines.size() && state.lines[last + 1].codeBlock)
			++last;

		MarkdownCodePanel panel;
		panel.y = state.lines[first].y;
		panel.height = state.lines[last].y + state.lines[last].height - panel.y;
		panel.srcBegin = state.lines[first].blockBegin;
		panel.srcEnd = state.lines[last].blockEnd;
		panel.firstLine = first;
		panel.lastLine = last;
		state.codePanels.push_back(panel);

		i = last + 1;
	}

	state.contentWidth = maxWidth;
	state.contentHeight = std::max(penY, 0.0f);
}

static u64 markdownLayoutHash(const MarkdownSettings& settings, Font* const* fonts)
{
	u64 hash = 1469598103934665603ull;

	for (u32 i = 0; i < (u32)MarkdownFontRole::Count; i++)
	{
		u64 pointer = (u64)(uintptr_t)fonts[i];
		hash = hashData(&pointer, sizeof(pointer), hash);
	}

	const Color* colors[] = {
		&settings.textColor,
		&settings.headingColor,
		&settings.linkColor,
		&settings.linkHoverColor,
		&settings.codeTextColor,
		&settings.codeBackgroundColor,
		&settings.quoteBarColor,
		&settings.quoteTextColor,
		&settings.ruleColor,
		&settings.bulletColor,
		&settings.tableBorderColor,
		&settings.tableHeaderBackgroundColor,
		&settings.findMatchColor,
		&settings.taskBoxColor,
		&settings.taskCheckColor,
		&settings.codeButtonColor,
		&settings.codeButtonTextColor
	};

	for (auto color : colors)
		hash = hashData(color, sizeof(Color), hash);

	const f32 sizes[] = {
		settings.lineSpacing,
		settings.blockSpacing,
		settings.headingSpacing,
		settings.listIndent,
		settings.quoteIndent,
		settings.quoteBarWidth,
		settings.codePadding,
		settings.codeLineSpacing,
		settings.ruleSpacing,
		settings.bulletRadius,
		settings.tableCellPaddingX,
		settings.tableCellPaddingY,
		settings.tableMinColumnWidth,
		settings.taskBoxSize,
		settings.codeButtonPadding,
		settings.codeButtonMargin
	};

	hash = hashData(sizes, sizeof(sizes), hash);
	hash = hashData(&ctx->settings.tabSize, sizeof(u32), hash);

	return hash;
}

static u32 markdownHitTest(const MarkdownWidgetState& state, Font* const* fonts, const Point& origin, const Point& mouse)
{
	if (state.lines.empty())
		return 0;

	f32 localY = mouse.y - origin.y;
	size_t lo = 0;
	size_t hi = state.lines.size();

	while (lo < hi)
	{
		size_t mid = (lo + hi) / 2;

		if (state.lines[mid].y + state.lines[mid].height <= localY)
			lo = mid + 1;
		else
			hi = mid;
	}

	if (lo >= state.lines.size())
		return (u32)state.text.size();

	auto& line = state.lines[lo];
	f32 localX = mouse.x - origin.x;

	if (line.runs.empty())
		return std::min(line.blockBegin, (u32)state.text.size());

	for (auto& run : line.runs)
	{
		if (run.srcEnd <= run.srcBegin)
			continue;

		if (localX < run.x)
			return std::min(run.srcBegin, (u32)state.text.size());

		if (localX <= run.x + run.width)
		{
			Font* font = fonts[(u32)run.font];

			if (!font)
				return run.srcBegin;

			return markdownOffsetAtX(font, state.text, run.srcBegin, run.srcEnd, localX - run.x);
		}
	}

	u32 lastEnd = 0;

	for (auto& run : line.runs)
	{
		if (run.srcEnd > run.srcBegin)
			lastEnd = run.srcEnd;
	}

	if (lastEnd == 0)
		return std::min(line.blockEnd, (u32)state.text.size());

	return std::min(lastEnd, (u32)state.text.size());
}

static u32 markdownWordBegin(const std::string& text, u32 offset)
{
	u32 begin = std::min(offset, (u32)text.size());

	while (begin > 0 && markdownIsWordChar(text[begin - 1]))
		--begin;

	return begin;
}

static u32 markdownWordEnd(const std::string& text, u32 offset)
{
	u32 end = std::min(offset, (u32)text.size());

	while (end < (u32)text.size() && markdownIsWordChar(text[end]))
		++end;

	return end;
}

static std::string markdownPlainText(const MarkdownWidgetState& state, u32 selectionBegin, u32 selectionEnd)
{
	std::string out;
	bool firstLine = true;

	for (auto& line : state.lines)
	{
		bool emittedLine = false;
		u32 previousCell = ~0u;

		// keep empty code lines when they are part of the selection
		if (line.runs.empty() && line.codeBlock && line.hardBreak
			&& line.blockBegin >= selectionBegin && line.blockBegin <= selectionEnd)
		{
			if (!firstLine)
				out += '\n';

			emittedLine = true;
			firstLine = false;
		}
		else if (line.runs.empty() && line.tableColumns > 0
			&& line.blockBegin >= selectionBegin && line.blockBegin <= selectionEnd)
		{
			if (!firstLine)
				out += '\n';

			for (u32 c = 1; c < line.tableColumns; c++)
				out += '\t';

			emittedLine = true;
			firstLine = false;
		}

		for (auto& run : line.runs)
		{
			u32 begin = std::max(run.srcBegin, selectionBegin);
			u32 end = std::min(run.srcEnd, selectionEnd);

			if (begin >= end || run.srcEnd <= run.srcBegin)
				continue;

			if (!emittedLine)
			{
				if (!firstLine)
				{
					// the space that caused a soft wrap is not part of the runs, put it back
					if (line.hardBreak)
						out += '\n';
					else if (line.wrapAtSpace && !out.empty() && out.back() != ' ' && out.back() != '\n')
						out += ' ';
				}

				emittedLine = true;
				firstLine = false;
			}

			// separate the cells of a table row with a tab, including empty cells
			if (run.cellIndex != ~0u)
			{
				if (line.tableColumns > 0)
				{
					u32 tabCount = previousCell == ~0u
						? run.cellIndex
						: (run.cellIndex > previousCell ? run.cellIndex - previousCell : 0);

					for (u32 t = 0; t < tabCount; t++)
						out += '\t';
				}
				else if (previousCell != ~0u && run.cellIndex != previousCell
					&& !out.empty() && out.back() != '\n')
				{
					out += '\t';
				}

				previousCell = run.cellIndex;
			}

			for (u32 i = begin; i < end; i++)
			{
				char c = state.text[i];
				out += (c == '\n' || c == '\r' || c == '\t') ? ' ' : c;
			}
		}

		if (emittedLine && line.tableColumns > 0 && previousCell != ~0u
			&& previousCell + 1 < line.tableColumns)
		{
			for (u32 c = previousCell + 1; c < line.tableColumns; c++)
				out += '\t';
		}
	}

	return out;
}

static char markdownLower(char c)
{
	return (c >= 'A' && c <= 'Z') ? (char)(c - 'A' + 'a') : c;
}

static void markdownFindMatches(const std::string& text, const char* query, std::vector<u32>& out)
{
	out.clear();

	if (!query || !*query)
		return;

	u32 queryLength = (u32)strlen(query);

	if (queryLength == 0 || queryLength > (u32)text.size())
		return;

	for (u32 i = 0; i + queryLength <= (u32)text.size(); )
	{
		bool match = true;

		for (u32 k = 0; k < queryLength; k++)
		{
			if (markdownLower(text[i + k]) != markdownLower(query[k]))
			{
				match = false;
				break;
			}
		}

		// a match consumes the whole query, so matches never overlap
		if (match)
		{
			out.push_back(i);
			i += queryLength;
		}
		else
		{
			++i;
		}
	}
}

static std::string markdownSelectionText(const MarkdownWidgetState& state, bool asMarkdown)
{
	u32 selectionBegin = std::min(state.anchor, state.caret);
	u32 selectionEnd = std::min(std::max(state.anchor, state.caret), (u32)state.text.size());

	// no selection copies the whole document
	if (selectionBegin >= selectionEnd)
	{
		selectionBegin = 0;
		selectionEnd = (u32)state.text.size();
	}

	if (asMarkdown)
		return state.text.substr(selectionBegin, selectionEnd - selectionBegin);

	return markdownPlainText(state, selectionBegin, selectionEnd);
}

static std::string markdownCodePanelText(const MarkdownWidgetState& state, const MarkdownCodePanel& panel)
{
	std::string out;
	u32 previousSrcEnd = ~0u;

	for (size_t i = panel.firstLine; i <= panel.lastLine && i < state.lines.size(); i++)
	{
		auto& line = state.lines[i];

		if (i > panel.firstLine && line.hardBreak)
			out += '\n';

		for (auto& run : line.runs)
		{
			if (run.srcEnd <= run.srcBegin)
				continue;

			// a soft wrap at a space drops the space from the runs; copy the
			// skipped source characters back when the source line is continuous
			if (!line.hardBreak && previousSrcEnd != ~0u && run.srcBegin > previousSrcEnd)
			{
				u32 gapEnd = std::min(run.srcBegin, (u32)state.text.size());

				for (u32 k = previousSrcEnd; k < gapEnd; k++)
				{
					char c = state.text[k];

					if (c != '\n' && c != '\r')
						out += c;
				}
			}

			for (u32 k = run.srcBegin; k < run.srcEnd && k < (u32)state.text.size(); k++)
				out += state.text[k];

			previousSrcEnd = run.srcEnd;
		}
	}

	return out;
}

static void markdownScrollToOffset(const MarkdownWidgetState& state, u32 offset, f32 viewportHeight)
{
	if (ctx->layout.type != LayoutType::ScrollView || viewportHeight <= 0.0f)
		return;

	f32 lineY = -1.0f;

	for (auto& line : state.lines)
	{
		bool lineContainsOffset = false;

		for (auto& run : line.runs)
		{
			if (offset >= run.srcBegin && offset < run.srcEnd)
			{
				lineContainsOffset = true;
				break;
			}
		}

		if (lineContainsOffset)
		{
			lineY = line.y;
			break;
		}
	}

	if (lineY < 0.0f)
	{
		for (auto& line : state.lines)
		{
			if (offset >= line.blockBegin && offset <= line.blockEnd)
			{
				lineY = line.y;
				break;
			}
		}
	}

	if (lineY < 0.0f)
		return;

	auto& scrollState = ctx->scrollViewState[ctx->layout.id];
	scrollState.scrollOffset.y = std::max(lineY - viewportHeight * 0.5f, 0.0f);
	forceRepaint();
}

template <typename T>
static size_t markdownFirstVisible(const std::vector<T>& items, f32 top)
{
	size_t lo = 0;
	size_t hi = items.size();

	while (lo < hi)
	{
		size_t mid = (lo + hi) / 2;

		if (items[mid].y + items[mid].height <= top)
			lo = mid + 1;
		else
			hi = mid;
	}

	return lo;
}

static Rect markdownCodeButtonRect(const MarkdownCodePanel& panel, const MarkdownSettings& settings, Font* codeFont, f32 scale, const Point& origin, f32 widgetWidth)
{
	// size the button for the widest label it can show, so it does not jump when it changes to "copied"
	const char* widestLabel = "copied";
	f32 textWidth = markdownTextWidth(codeFont, widestLabel, 0, (u32)strlen(widestLabel));
	f32 padding = settings.codeButtonPadding * scale;
	f32 margin = settings.codeButtonMargin * scale;
	f32 height = codeFont->getMetrics().height + padding;
	f32 top = origin.y + panel.y - settings.codePadding * scale + margin;

	return { origin.x + widgetWidth - margin - textWidth - padding * 2.0f, top, textWidth + padding * 2.0f, height };
}

static void markdownApplyThemeColors(MarkdownSettings& settings)
{
	if (!ctx->theme)
		return;

	auto& bodyElem = ctx->theme->getElement(WidgetElementId::MarkdownBody);
	auto& labelElem = ctx->theme->getElement(WidgetElementId::LabelBody);
	auto& linkElem = ctx->theme->getElement(WidgetElementId::LinkBody);
	auto* style = bodyElem.currentStyle;

	// the markdown element params override these, but when a theme does not
	// define them fall back to the regular label and link colors
	Color textColor = labelElem.normalState().textColor;
	Color linkColor = linkElem.normalState().textColor;
	auto blendToWhite = [](const Color& color, f32 amount)
	{
		return Color{
			color.r + (1.0f - color.r) * amount,
			color.g + (1.0f - color.g) * amount,
			color.b + (1.0f - color.b) * amount,
			color.a };
	};

	settings.textColor = textColor;
	settings.headingColor = blendToWhite(textColor, 0.15f);
	settings.linkColor = linkColor;
	settings.linkHoverColor = blendToWhite(linkColor, 0.25f);
	settings.codeTextColor = textColor;
	settings.codeBackgroundColor = { textColor.r, textColor.g, textColor.b, 0.08f };
	settings.quoteBarColor = { textColor.r, textColor.g, textColor.b, 0.5f };
	settings.quoteTextColor = { textColor.r, textColor.g, textColor.b, 0.8f };
	settings.ruleColor = { textColor.r, textColor.g, textColor.b, 0.2f };
	settings.bulletColor = { textColor.r, textColor.g, textColor.b, 0.8f };
	settings.tableBorderColor = { textColor.r, textColor.g, textColor.b, 0.15f };
	settings.tableHeaderBackgroundColor = { textColor.r, textColor.g, textColor.b, 0.08f };
	settings.findMatchColor = { linkColor.r, linkColor.g, linkColor.b, 0.3f };
	settings.taskBoxColor = { textColor.r, textColor.g, textColor.b, 0.7f };
	settings.taskCheckColor = linkColor;
	settings.codeButtonColor = { textColor.r, textColor.g, textColor.b, 0.1f };
	settings.codeButtonTextColor = textColor;

	// explicit theme parameters win over the values derived from the element colors
	if (style)
	{
		settings.textColor = style->getColorParameter("textColor", settings.textColor);
		settings.headingColor = style->getColorParameter("headingColor", settings.headingColor);
		settings.linkColor = style->getColorParameter("linkColor", settings.linkColor);
		settings.linkHoverColor = style->getColorParameter("linkHoverColor", settings.linkHoverColor);
		settings.codeTextColor = style->getColorParameter("codeTextColor", settings.codeTextColor);
		settings.codeBackgroundColor = style->getColorParameter("codeBackgroundColor", settings.codeBackgroundColor);
		settings.quoteBarColor = style->getColorParameter("quoteBarColor", settings.quoteBarColor);
		settings.quoteTextColor = style->getColorParameter("quoteTextColor", settings.quoteTextColor);
		settings.ruleColor = style->getColorParameter("ruleColor", settings.ruleColor);
		settings.bulletColor = style->getColorParameter("bulletColor", settings.bulletColor);
		settings.tableBorderColor = style->getColorParameter("tableBorderColor", settings.tableBorderColor);
		settings.tableHeaderBackgroundColor = style->getColorParameter("tableHeaderBackgroundColor", settings.tableHeaderBackgroundColor);
		settings.findMatchColor = style->getColorParameter("findMatchColor", settings.findMatchColor);
		settings.taskBoxColor = style->getColorParameter("taskBoxColor", settings.taskBoxColor);
		settings.taskCheckColor = style->getColorParameter("taskCheckColor", settings.taskCheckColor);
		settings.codeButtonColor = style->getColorParameter("codeButtonColor", settings.codeButtonColor);
		settings.codeButtonTextColor = style->getColorParameter("codeButtonTextColor", settings.codeButtonTextColor);
	}
}

bool markdown(const char* id, const char* text, MarkdownFlags flags, const char** clickedLink)
{
	HUI_ASSERT(id);

	if (clickedLink)
		*clickedLink = nullptr;

	MarkdownSettings settings = ctx->settings.markdown;

	if (settings.useThemeColors)
		markdownApplyThemeColors(settings);
	const Point& padding = widgetGetPadding();
	f32 scale = ctx->scale;
	const char* source = text ? text : "";
	u32 sourceSize = (u32)strlen(source);

	ctx->id = genId(id);

	void*& statePtr = ctx->markdownStates[ctx->id];

	if (!statePtr)
		statePtr = new MarkdownWidgetState();

	auto& state = *(MarkdownWidgetState*)statePtr;

	state.clickedLink.clear();

	Font* fonts[(u32)MarkdownFontRole::Count];
	Font* bodyFallback = ctx->theme->getElement(WidgetElementId::LabelBody).normalState().font;
	markdownResolveFonts(settings, fonts, bodyFallback);

	if (!fonts[(u32)MarkdownFontRole::Body])
		return false;

	if (state.lastUsedFrame != 0 && state.lastUsedFrame + 1 < ctx->frameCount)
	{
		state.findOpen = false;
		state.findFocusRequest = false;
	}

	state.lastUsedFrame = ctx->frameCount;

	f32 availableWidth = ctx->layout.width;

	// match the width addWidget will use for this widget
	if (ctx->widget.hasNextWidth)
	{
		availableWidth = ctx->widget.nextWidth > 1.0f
			? ctx->widget.nextWidth * scale
			: ctx->widget.nextWidth * ctx->layout.width;
	}

	f32 maxWidth = availableWidth - padding.x * 2.0f * scale;

	if (maxWidth < 1.0f)
		maxWidth = 1.0f;

	u64 layoutHash = markdownLayoutHash(settings, fonts);
	bool textChanged = state.text.size() != sourceSize || (sourceSize > 0 && memcmp(state.text.data(), source, sourceSize) != 0);

	if (textChanged)
	{
		state.anchor = 0;
		state.caret = 0;
		state.hasSelection = false;
		state.dragging = false;
		state.hoveredLink = markdownNoLink;
	}

	bool rebuild = !state.layoutValid
		|| textChanged
		|| std::abs(state.layoutWidth - maxWidth) > 0.5f
		|| std::abs(state.layoutScale - scale) > 0.0001f
		|| state.layoutTheme != (void*)ctx->theme
		|| state.layoutHash != layoutHash;

	if (rebuild)
	{
		std::string document(source, sourceSize);
		std::vector<MarkdownBlock> blocks;
		state.links.clear();
		markdownParse(document, blocks, state.links);
		markdownLayout(state, blocks, settings, fonts, document, maxWidth, scale);

		state.text = document;
		state.textHash = document.empty() ? 0 : hashData(document.data(), document.size());
		state.copiedPanel = -1;
		state.layoutWidth = maxWidth;
		state.layoutScale = scale;
		state.layoutTheme = (void*)ctx->theme;
		state.layoutHash = layoutHash;
		state.layoutValid = true;

		state.anchor = std::min(state.anchor, (u32)state.text.size());
		state.caret = std::min(state.caret, (u32)state.text.size());

		if (state.anchor == state.caret)
			state.hasSelection = false;
	}

	bool selectable = has(flags, MarkdownFlags::Selectable);

	if (selectable && !ctx->widget.hasNextFocusable)
		widgetSetNextFocusable();

	addWidget(state.contentHeight / scale, false);
	WidgetId markdownId = ctx->id;
	buttonBehavior(false, ctx->widget.focusable);

	if (ctx->widget.focusable)
		widgetSetFocusable();

	Point origin = {
		ctx->widget.rect.x + padding.x * scale,
		ctx->widget.rect.y + padding.y * scale
	};

	// link and code panel under the mouse, used for the cursor, tooltips and clicks
	state.hoveredLink = markdownNoLink;
	i32 hoveredCodePanel = -1;
	bool codeButtonHovered = false;
	Rect codeButtonRect;

	if (ctx->widget.visible && ctx->widget.hovered)
	{
		f32 localX = ctx->mousePosition.x - origin.x;
		f32 localY = ctx->mousePosition.y - origin.y;

		size_t firstHoverLine = markdownFirstVisible(state.lines, localY);

		for (size_t i = firstHoverLine; i < state.lines.size(); i++)
		{
			auto& line = state.lines[i];

			if (localY < line.y)
				break;

			if (localY > line.y + line.height)
				continue;

			for (auto& run : line.runs)
			{
				if (run.linkIndex == markdownNoLink || run.srcEnd <= run.srcBegin)
					continue;

				if (localX >= run.x && localX <= run.x + run.width)
					state.hoveredLink = run.linkIndex;
			}

			break;
		}

		for (size_t i = markdownFirstVisible(state.codePanels, localY); i < state.codePanels.size(); i++)
		{
			auto& panel = state.codePanels[i];
			f32 top = panel.y - settings.codePadding * scale;
			f32 bottom = panel.y + panel.height + settings.codePadding * scale;

			if (top > localY)
				break;

			if (localY <= bottom)
			{
				hoveredCodePanel = (i32)i;
				break;
			}
		}

		if (hoveredCodePanel >= 0 && selectable)
		{
			Font* codeFont = fonts[(u32)MarkdownFontRole::Code];

			if (codeFont)
			{
				codeButtonRect = markdownCodeButtonRect(state.codePanels[(size_t)hoveredCodePanel], settings, codeFont, scale, origin, ctx->widget.rect.width);
				codeButtonHovered = codeButtonRect.contains(ctx->mousePosition);
			}
		}
	}

	if (ctx->widget.hovered)
	{
		if (codeButtonHovered || state.hoveredLink != markdownNoLink)
			mouseCursorSetType(MouseCursorType::HandPointing);
		else if (selectable)
			mouseCursorSetType(MouseCursorType::IBeam);
	}

	// the href tooltip for the hovered link
	if (state.hoveredLink != markdownNoLink && state.hoveredLink < state.links.size())
		tooltip(state.links[state.hoveredLink].c_str());

	// without text selection the widget still reports link clicks started on the same link
	if (!selectable && !ctx->widget.disabled && ctx->widget.visible && ctx->isActiveLayer())
	{
		if (ctx->event.type == InputEvent::Type::MouseDown
			&& ctx->event.mouse.button == MouseButton::Left)
		{
			state.pressedLink = ctx->widget.hovered ? state.hoveredLink : markdownNoLink;
		}
		else if (ctx->event.type == InputEvent::Type::MouseUp
			&& ctx->event.mouse.button == MouseButton::Left)
		{
			if (state.pressedLink != markdownNoLink
				&& state.pressedLink == state.hoveredLink
				&& state.pressedLink < state.links.size())
			{
				state.clickedLink = state.links[state.pressedLink];
			}

			state.pressedLink = markdownNoLink;
		}
	}

	if (ctx->event.type == InputEvent::Type::WindowLostFocus
		|| ctx->widget.disabled
		|| !ctx->isActiveLayer())
	{
		state.dragging = false;
		state.pressedLink = markdownNoLink;
		state.codeCopyArmed = -1;

		if (ctx->widget.captureId == markdownId)
		{
			ctx->widget.captureId = 0;
			windowReleaseCapture();
		}
	}

	if (selectable && !ctx->widget.disabled && ctx->widget.visible && ctx->isActiveLayer())
	{
		bool leftDown = ctx->event.type == InputEvent::Type::MouseDown && ctx->event.mouse.button == MouseButton::Left;
		bool leftUp = ctx->event.type == InputEvent::Type::MouseUp && ctx->event.mouse.button == MouseButton::Left;

		if (leftDown && codeButtonHovered)
		{
			// the copy button takes the click, it must not start a text selection
			state.codeCopyArmed = hoveredCodePanel;
			state.dragging = false;
		}
		else if (state.codeCopyArmed >= 0)
		{
			if (leftUp)
			{
				if (codeButtonHovered && hoveredCodePanel == state.codeCopyArmed && state.codeCopyArmed < (i32)state.codePanels.size())
				{
					std::string code = markdownCodePanelText(state, state.codePanels[(size_t)state.codeCopyArmed]);

					if (!code.empty())
						clipboardSetText(code.c_str());

					state.copiedPanel = state.codeCopyArmed;
					state.copiedAt = ctx->totalTime;
					forceRepaint();
				}

				state.codeCopyArmed = -1;
			}
			else if (ctx->widget.captureId != ctx->id && !ctx->widget.pressed)
			{
				state.codeCopyArmed = -1;
			}
		}
		else if (leftDown && ctx->widget.captureId == ctx->id)
		{
			u32 offset = markdownHitTest(state, fonts, origin, ctx->mousePosition);
			u32 clickCount = ctx->event.mouse.clickCount;

			if (has(ctx->event.mouse.modifiers, KeyModifiers::Shift))
			{
				state.caret = offset;
			}
			else if (clickCount == 2)
			{
				state.anchor = markdownWordBegin(state.text, offset);
				state.caret = markdownWordEnd(state.text, offset);
			}
			else if (clickCount >= 3)
			{
				state.anchor = 0;
				state.caret = (u32)state.text.size();

				for (auto& line : state.lines)
				{
					if (offset >= line.blockBegin && offset <= line.blockEnd)
					{
						state.anchor = line.blockBegin;
						state.caret = line.blockEnd;
						break;
					}
				}
			}
			else
			{
				state.anchor = offset;
				state.caret = offset;
			}

			state.hasSelection = state.anchor != state.caret;
			state.dragging = true;
			state.dragStartMouse = ctx->mousePosition;
		}
		else if (state.dragging)
		{
			f32 dragX = ctx->mousePosition.x - state.dragStartMouse.x;
			f32 dragY = ctx->mousePosition.y - state.dragStartMouse.y;
			bool mouseMoved = dragX * dragX + dragY * dragY > ctx->settings.dragStartDistance * ctx->settings.dragStartDistance;

			if (ctx->event.type == InputEvent::Type::MouseUp && ctx->event.mouse.button == MouseButton::Left)
			{
				if (mouseMoved)
				{
					u32 offset = markdownHitTest(state, fonts, origin, ctx->mousePosition);
					state.caret = offset;
					state.hasSelection = state.anchor != state.caret;
				}

				state.dragging = false;

				if (!state.hasSelection && state.hoveredLink != markdownNoLink && state.hoveredLink < state.links.size())
					state.clickedLink = state.links[state.hoveredLink];
			}
			else if (mouseMoved && ctx->widget.captureId == ctx->id && ctx->widget.pressed)
			{
				state.caret = markdownHitTest(state, fonts, origin, ctx->mousePosition);

				if (state.caret != state.anchor)
					state.hasSelection = true;
			}
			else if (ctx->widget.captureId != ctx->id && !ctx->widget.pressed)
			{
				state.dragging = false;
			}
		}
	}

	if (selectable && !ctx->widget.disabled && ctx->widget.focused && ctx->isActiveLayer()
		&& ctx->event.type == InputEvent::Type::Key && ctx->event.key.down)
	{
		const InputEvent::KeyData& key = ctx->event.key;
		bool ctrlDown = has(key.modifiers, KeyModifiers::Control);
		bool shiftDown = has(key.modifiers, KeyModifiers::Shift);

		if (ctrlDown && key.code == KeyCode::A)
		{
			state.anchor = 0;
			state.caret = (u32)state.text.size();
			state.hasSelection = state.anchor != state.caret;
		}
		else if (ctrlDown && key.code == KeyCode::F)
		{
			state.findOpen = true;
			state.findFocusRequest = true;
		}
		else if (ctrlDown && key.code == KeyCode::C && state.hasSelection)
		{
			// ctrl+c copies plain text, ctrl+shift+c keeps the markdown markers
			std::string selection = markdownSelectionText(state, shiftDown);

			if (!selection.empty())
				clipboardSetText(selection.c_str());
		}
		else if (key.code == KeyCode::Esc)
		{
			state.hasSelection = false;
			state.dragging = false;
		}
	}

	f32 viewportHeight = ctx->layout.type == LayoutType::ScrollView ? ctx->layout.height : 0.0f;

	// recompute the find matches when the query or the document changed
	if (state.findOpen)
	{
		u64 findHash = state.textHash * 1099511628211ull;

		for (const char* p = state.findText; *p; p++)
			findHash = findHash * 131ull + (u64)(u8)markdownLower(*p);

		if (findHash != state.findHash)
		{
			state.findHash = findHash;
			markdownFindMatches(state.text, state.findText, state.findMatches);
			state.findIndex = 0;

			if (!state.findMatches.empty())
			{
				u32 queryLength = (u32)strlen(state.findText);
				u32 matchBegin = state.findMatches[0];
				state.anchor = matchBegin;
				state.caret = std::min(matchBegin + queryLength, (u32)state.text.size());
				state.hasSelection = true;
				markdownScrollToOffset(state, matchBegin, viewportHeight);
			}
			else if (state.findText[0] != 0)
			{
				state.hasSelection = false;
			}
		}
	}

	if (ctx->widget.visible)
	{
		const auto& clipRect = ctx->renderer.getClipRect();
		auto& selectionElemState = ctx->theme->getElement(WidgetElementId::TextInputSelection).normalState();
		Font* bodyFont = fonts[(u32)MarkdownFontRole::Body];
		std::string runText;

		u32 selectionBegin = std::min(state.anchor, state.caret);
		u32 selectionEnd = std::max(state.anchor, state.caret);

		if (selectionEnd > (u32)state.text.size())
			selectionEnd = (u32)state.text.size();

		// code block panels and their copy buttons
		for (size_t i = markdownFirstVisible(state.codePanels, clipRect.y - origin.y); i < state.codePanels.size(); i++)
		{
			auto& panel = state.codePanels[i];
			f32 top = origin.y + panel.y - settings.codePadding * scale;
			f32 bottom = origin.y + panel.y + panel.height + settings.codePadding * scale;

			top = std::max(top, ctx->widget.rect.y);
			bottom = std::min(bottom, ctx->widget.rect.bottom());

			if (top > clipRect.bottom())
				break;

			ctx->renderer.cmdSetColor(settings.codeBackgroundColor);
			ctx->renderer.cmdDrawFilledRectangle({ ctx->widget.rect.x, top, ctx->widget.rect.width, bottom - top });
		}

		// table panels and grid, drawn behind the text
		{
			f32 borderWidth = std::max(1.0f, scale);

			for (size_t tableIndex = markdownFirstVisible(state.tables, clipRect.y - origin.y); tableIndex < state.tables.size(); tableIndex++)
			{
				auto& table = state.tables[tableIndex];
				f32 top = origin.y + table.y;
				f32 bottom = top + table.height;

				if (top > clipRect.bottom())
					break;

				f32 left = origin.x + table.x;

				if (table.header)
				{
					ctx->renderer.cmdSetColor(settings.tableHeaderBackgroundColor);
					ctx->renderer.cmdDrawFilledRectangle({ left, top, table.width, table.height });
				}

				ctx->renderer.cmdSetColor(settings.tableBorderColor);
				ctx->renderer.cmdDrawFilledRectangle({ left, bottom - borderWidth, table.width, borderWidth });

				if (table.header)
					ctx->renderer.cmdDrawFilledRectangle({ left, top, table.width, borderWidth });

				for (size_t e = 0; e < table.columnEdges.size(); e++)
				{
					f32 edge = table.columnEdges[e];

					if (e + 1 == table.columnEdges.size())
						edge = table.width - borderWidth;

					ctx->renderer.cmdDrawFilledRectangle({ left + edge, top, borderWidth, table.height });
				}
			}
		}

		size_t firstVisibleLine = markdownFirstVisible(state.lines, clipRect.y - origin.y);

		for (size_t lineIndex = firstVisibleLine; lineIndex < state.lines.size(); lineIndex++)
		{
			auto& line = state.lines[lineIndex];
			f32 lineY = origin.y + line.y;

			if (lineY > clipRect.bottom())
				break;

			if (line.rule)
			{
				ctx->renderer.cmdSetColor(settings.ruleColor);
				ctx->renderer.cmdDrawFilledRectangle({ origin.x, lineY + line.height * 0.5f, maxWidth, std::max(1.0f, scale) });
				continue;
			}

			if (line.quote)
			{
				ctx->renderer.cmdSetColor(settings.quoteBarColor);
				ctx->renderer.cmdDrawFilledRectangle({ origin.x, lineY, settings.quoteBarWidth * scale, line.height });
			}

			if (line.bullet && bodyFont)
			{
				f32 bulletY = lineY + line.baseline - bodyFont->getMetrics().ascender;

				// the bullet glyph is cached lazily, it is only drawable after the theme atlas is rebuilt
				if (bodyFont->getGlyph(0x2022) && bodyFont->getGlyphImage(0x2022))
				{
					ctx->renderer.cmdSetFont(bodyFont);
					ctx->renderer.cmdSetColor(tintApply(settings.bulletColor, TintColorType::Text));
					ctx->renderer.cmdDrawTextInBox("\xe2\x80\xa2", { origin.x + line.bulletX, bulletY, 0, line.height }, HAlignType::Left, VAlignType::Top, false, true);
				}
				else
				{
					// fallback square for fonts without a packed bullet glyph
					f32 radius = settings.bulletRadius * scale;
					ctx->renderer.cmdSetColor(tintApply(settings.bulletColor, TintColorType::Text));
					ctx->renderer.cmdDrawFilledRectangle({ origin.x + line.bulletX, lineY + line.height * 0.5f - radius, radius * 2.0f, radius * 2.0f });
				}
			}

			if (line.task)
			{
				f32 boxSize = settings.taskBoxSize * scale;
				f32 boxX = origin.x + line.bulletX;
				f32 boxY = lineY + (line.height - boxSize) * 0.5f;
				f32 border = std::max(1.0f, scale);

				ctx->renderer.cmdSetColor(tintApply(settings.taskBoxColor, TintColorType::Text));
				ctx->renderer.cmdDrawFilledRectangle({ boxX, boxY, boxSize, border });
				ctx->renderer.cmdDrawFilledRectangle({ boxX, boxY + boxSize - border, boxSize, border });
				ctx->renderer.cmdDrawFilledRectangle({ boxX, boxY, border, boxSize });
				ctx->renderer.cmdDrawFilledRectangle({ boxX + boxSize - border, boxY, border, boxSize });

				if (line.taskChecked)
				{
					auto checkImage = ctx->theme->getElement(WidgetElementId::CheckMark).normalState().image;
					ctx->renderer.cmdSetColor(tintApply(settings.taskCheckColor, TintColorType::Text));

					if (checkImage)
					{
						ctx->renderer.cmdDrawImage(checkImage, { boxX, boxY, boxSize, boxSize });
					}
					else
					{
						f32 inset = boxSize * 0.28f;
						ctx->renderer.cmdDrawFilledRectangle({ boxX + inset, boxY + inset, boxSize - inset * 2.0f, boxSize - inset * 2.0f });
					}
				}
			}

			// inline code background, drawn before the selection so the highlight stays visible
			for (auto& run : line.runs)
			{
				if (!has(run.style, MarkdownStyleFlags::Code) || run.srcEnd <= run.srcBegin)
					continue;

				ctx->renderer.cmdSetColor(settings.codeBackgroundColor);
				ctx->renderer.cmdDrawFilledRectangle({
					origin.x + run.x - 1.0f * scale,
					lineY + 1.0f * scale,
					run.width + 2.0f * scale,
					line.height - 2.0f * scale });
			}

			// every find match, drawn under the selection so the current one stays on top
			if (state.findOpen && state.findText[0] != 0 && !state.findMatches.empty())
			{
				u32 lineBeginOffset = ~0u;
				u32 lineEndOffset = 0;

				for (auto& run : line.runs)
				{
					if (run.srcEnd <= run.srcBegin)
						continue;

					lineBeginOffset = std::min(lineBeginOffset, run.srcBegin);
					lineEndOffset = std::max(lineEndOffset, run.srcEnd);
				}

				if (lineBeginOffset < lineEndOffset)
				{
					u32 queryLength = (u32)strlen(state.findText);
					u32 searchFrom = lineBeginOffset > queryLength ? lineBeginOffset - queryLength : 0;
					auto match = std::lower_bound(state.findMatches.begin(), state.findMatches.end(), searchFrom);

					for (; match != state.findMatches.end(); ++match)
					{
						u32 matchBegin = *match;
						u32 matchEnd = matchBegin + queryLength;

						if (matchBegin >= lineEndOffset)
							break;

						if (matchEnd <= lineBeginOffset)
							continue;

						for (auto& run : line.runs)
						{
							u32 begin = std::max(run.srcBegin, matchBegin);
							u32 end = std::min(run.srcEnd, matchEnd);

							if (begin >= end || run.srcEnd <= run.srcBegin)
								continue;

							Font* font = fonts[(u32)run.font];

							if (!font)
								continue;

							f32 prefixWidth = markdownTextWidth(font, state.text, run.srcBegin, begin);
							f32 matchWidth = markdownTextWidth(font, state.text, begin, end);
							ctx->renderer.cmdSetColor(settings.findMatchColor);
							ctx->renderer.cmdDrawFilledRectangle({ origin.x + run.x + prefixWidth, lineY, matchWidth, line.height });
						}
					}
				}
			}

			// selection highlight, drawn under the text so the glyphs stay readable
			if (state.hasSelection && selectionEnd > selectionBegin)
			{
				for (auto& run : line.runs)
				{
					u32 begin = std::max(run.srcBegin, selectionBegin);
					u32 end = std::min(run.srcEnd, selectionEnd);

					if (begin >= end || run.srcEnd <= run.srcBegin)
						continue;

					Font* font = fonts[(u32)run.font];

					if (!font)
						continue;

					f32 prefixWidth = markdownTextWidth(font, state.text, run.srcBegin, begin);
					f32 selectionWidth = markdownTextWidth(font, state.text, begin, end);
					ctx->renderer.cmdSetColor(selectionElemState.color);
					ctx->renderer.cmdDrawFilledRectangle({ origin.x + run.x + prefixWidth, lineY, selectionWidth, line.height });
				}
			}

			// draws a slice of the run, so the selected part can use the selection
			// text color while the rest keeps the run color
			auto drawRunSpan = [&](Font* font, u32 spanBegin, u32 spanEnd, f32 x, const Color& color)
			{
				if (spanEnd <= spanBegin)
					return;

				runText.assign(state.text, spanBegin, spanEnd - spanBegin);

				for (auto& c : runText)
				{
					if (c == '\n' || c == '\r')
						c = ' ';
				}

				ctx->renderer.cmdSetColor(color);
				ctx->renderer.cmdDrawTextInBox(runText.c_str(),
					{ origin.x + x, lineY + line.baseline - font->getMetrics().ascender,
						markdownTextWidth(font, state.text, spanBegin, spanEnd), line.height },
					HAlignType::Left, VAlignType::Top, false, true);
			};

			for (auto& run : line.runs)
			{
				if (run.srcEnd <= run.srcBegin)
					continue;

				Font* font = fonts[(u32)run.font];

				if (!font)
					continue;

				f32 baselineY = lineY + line.baseline;
				bool linkHovered = run.linkIndex != markdownNoLink && run.linkIndex == state.hoveredLink;
				Color runColor = markdownRunColor(settings, line, run, linkHovered);
				ctx->renderer.cmdSetFont(font);

				u32 selectedBegin = 0;
				u32 selectedEnd = 0;

				if (state.hasSelection && selectionEnd > selectionBegin)
				{
					selectedBegin = std::max(run.srcBegin, selectionBegin);
					selectedEnd = std::min(run.srcEnd, selectionEnd);
				}

				if (selectedBegin >= selectedEnd)
				{
					drawRunSpan(font, run.srcBegin, run.srcEnd, run.x, runColor);
				}
				else
				{
					f32 selectedX = run.x + markdownTextWidth(font, state.text, run.srcBegin, selectedBegin);
					f32 selectedWidth = markdownTextWidth(font, state.text, selectedBegin, selectedEnd);

					drawRunSpan(font, run.srcBegin, selectedBegin, run.x, runColor);
					drawRunSpan(font, selectedBegin, selectedEnd, selectedX, selectionElemState.textColor);
					drawRunSpan(font, selectedEnd, run.srcEnd, selectedX + selectedWidth, runColor);
				}

				if (has(run.style, MarkdownStyleFlags::Link))
				{
					ctx->renderer.cmdSetColor(tintApply(linkHovered ? settings.linkHoverColor : settings.linkColor, TintColorType::Text));
					ctx->renderer.cmdDrawFilledRectangle({ origin.x + run.x, baselineY + 2.0f * scale, run.width, std::max(1.0f, scale) });
				}
			}
		}

		// code copy buttons, drawn after the text so they stay readable on top of it
		{
			Font* codeFont = fonts[(u32)MarkdownFontRole::Code];

			for (size_t i = markdownFirstVisible(state.codePanels, clipRect.y - origin.y); i < state.codePanels.size(); i++)
			{
				auto& panel = state.codePanels[i];

				if (origin.y + panel.y - settings.codePadding * scale > clipRect.bottom())
					break;

				bool copied = (i32)i == state.copiedPanel && ctx->totalTime - state.copiedAt < 1.2f;

				if (selectable && codeFont && ((i32)i == hoveredCodePanel || copied))
				{
					Rect buttonRect = markdownCodeButtonRect(panel, settings, codeFont, scale, origin, ctx->widget.rect.width);
					ctx->renderer.cmdSetColor(settings.codeButtonColor);
					ctx->renderer.cmdDrawFilledRectangle(buttonRect);
					ctx->renderer.cmdSetFont(codeFont);
					ctx->renderer.cmdSetColor(settings.codeButtonTextColor);
					ctx->renderer.cmdDrawTextInBox(copied ? "copied" : "copy", buttonRect, HAlignType::Center, VAlignType::Center, false, true);
				}
			}
		}
	}

	if (clickedLink && !state.clickedLink.empty())
		*clickedLink = state.clickedLink.c_str();

	// keep repainting while the copy confirmation is visible, so it disappears after its timeout
	if (state.copiedPanel >= 0 && ctx->totalTime - state.copiedAt < 1.2f)
		forceRepaint();

	// capture the viewport before the context menu, the find bar is pinned to it
	Rect contentViewport = ctx->renderer.getClipRect();

	// right click menu for the text actions, called after the widget is drawn so it cannot disturb it
	if (selectable && !ctx->widget.disabled && ctx->widget.hovered && ctx->isActiveLayer() && contextMenuBegin())
	{
		bool copy = menuItem("Copy##mdCopy", "Ctrl+C");
		bool copyMarkdown = menuItem("Copy as Markdown##mdCopyMarkdown", "Ctrl+Shift+C");
		bool selectAll = menuItem("Select All##mdSelectAll", "Ctrl+A");
		bool find = menuItem("Find...##mdFind", "Ctrl+F");

		if (copy || copyMarkdown)
		{
			std::string selection = markdownSelectionText(state, copyMarkdown);

			if (!selection.empty())
				clipboardSetText(selection.c_str());
		}

		if (selectAll)
		{
			state.anchor = 0;
			state.caret = (u32)state.text.size();
			state.hasSelection = state.anchor != state.caret;
		}

		if (find)
		{
			state.findOpen = true;
			state.findFocusRequest = true;
		}

		contextMenuEnd();
		ctx->id = markdownId;
	}

	if (state.findOpen && (ctx->widget.disabled || !ctx->widget.visible))
	{
		state.findOpen = false;
		state.findFocusRequest = false;
	}

	// the find bar, drawn as a popup pinned to the visible viewport
	if (state.findOpen && ctx->widget.visible && !ctx->widget.disabled)
	{
		f32 barWidth = 340.0f;
		f32 barWidthPixels = barWidth * scale;
		Point barPosition = {
			contentViewport.right() - barWidthPixels - 8.0f * scale,
			contentViewport.y + 8.0f * scale
		};

		// ids are derived from the widget id, two markdown widgets must not share the find bar
		std::string idSuffix = std::to_string(markdownId);
		std::string popupId = "##mdFindPopup" + idSuffix;
		std::string inputId = "##mdFindInput" + idSuffix;
		std::string prevId = "Prev##mdFindPrev" + idSuffix;
		std::string nextId = "Next##mdFindNext" + idSuffix;
		std::string closeId = "X##mdFindClose" + idSuffix;

		popupBegin(popupId.c_str(), barWidth,
			PopupFlags::CustomPosition | PopupFlags::TopMost | PopupFlags::SameLayer | PopupFlags::LayerOnMouseInside,
			barPosition, WidgetElementId::PopupBody);

		if (state.findFocusRequest)
		{
			textInputStartEdit(inputId.c_str());
			state.findFocusRequest = false;
		}

		textInput(inputId.c_str(), state.findText, sizeof(state.findText), TextInputFlags::None, "Find");

		i32 navigate = 0;
		bool closeFind = false;

		if (button(prevId.c_str()))
			navigate = -1;

		sameLine();

		if (button(nextId.c_str()))
			navigate = 1;

		sameLine();

		if (button(closeId.c_str()))
			closeFind = true;

		sameLine();

		char countText[64];

		if (state.findText[0] == 0)
			countText[0] = 0;
		else if (state.findMatches.empty())
			snprintf(countText, sizeof(countText), "0/0");
		else
			snprintf(countText, sizeof(countText), "%d/%d", (i32)state.findIndex + 1, (i32)state.findMatches.size());

		label(countText);

		if (popupPressedEscape() || popupClickedOutside())
			closeFind = true;

		if (closeFind)
		{
			state.findOpen = false;
			popupClose();
		}

		popupEnd();

		if (navigate != 0 && !state.findMatches.empty())
		{
			i32 matchCount = (i32)state.findMatches.size();
			i32 matchIndex = ((i32)state.findIndex + navigate + matchCount) % matchCount;
			state.findIndex = (u32)matchIndex;

			u32 matchBegin = state.findMatches[(size_t)matchIndex];
			u32 queryLength = (u32)strlen(state.findText);
			state.anchor = matchBegin;
			state.caret = std::min(matchBegin + queryLength, (u32)state.text.size());
			state.hasSelection = true;
			markdownScrollToOffset(state, matchBegin, viewportHeight);
			state.findFocusRequest = true;
		}
	}

	return !state.clickedLink.empty();
}

Point markdownView(const char* id, const char* text, f32 height, const Point& scrollPos, MarkdownFlags flags, const char** clickedLink)
{
	HUI_ASSERT(id);

	std::string scrollId = std::string(id) + ".scroll";
	std::string contentId = std::string(id) + ".content";

	scrollViewBegin(scrollId.c_str(), height, scrollPos, { 0, 0 }, ScrollViewFlags::None);
	markdown(contentId.c_str(), text, flags, clickedLink);
	return scrollViewEnd();
}
}
