#pragma once
#include <string>
#include <vector>
#include "types.h"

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
	bool bullet = false; /// draw a list bullet at bulletX
	bool task = false; /// draw a task checkbox at bulletX
	bool taskChecked = false;
	bool rule = false;
	bool codeBlock = false;
	bool quote = false;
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
	std::string clickedLink;

	// find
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
}
