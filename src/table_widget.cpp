#include "horus.h"
#include "context.h"
#include "renderer.h"
#include "theme.h"
#include "util.h"
#include <algorithm>
#include <cmath>

namespace hui
{
static constexpr f32 tableClipHeight = 10000.0f;
static constexpr f32 tableCellClipHeight = 99999.0f;
static constexpr f32 tableFallbackRowHeight = 25.0f;
static constexpr f32 tableResizeLineWidth = 2.0f;

static TableState* currentTable()
{
	return ctx->tableStack.empty() ? nullptr : &ctx->tableStack.back();
}

// returns true if the pointer is inside the table's visible bounds within the current clip rect,
// so resizing cannot be triggered from outside a parent scroll view or panel
static bool isTableResizePointerVisible(const TableState& state, f32 bottomY)
{
	const Rect& clipRect = ctx->renderer.getClipRect();

	return ctx->mousePosition.x >= clipRect.x
		&& ctx->mousePosition.x < clipRect.right()
		&& ctx->mousePosition.y >= std::max(state.tableRect.y, clipRect.y)
		&& ctx->mousePosition.y <= std::min(bottomY, clipRect.bottom());
}

static bool isColumnFixed(const TableColumnState& column)
{
	return static_cast<bool>(column.flags & TableColumnFlags::Fixed)
		|| static_cast<bool>(column.flags & TableColumnFlags::FixedResize);
}

static bool canResizeColumn(const TableColumnState& column)
{
	return !static_cast<bool>(column.flags & TableColumnFlags::Fixed);
}

// returns the first column that can change width after columnIndex, used as a resize absorber
static u32 nextResizableColumn(const TablePersistentState& persistent, u32 columnIndex)
{
	u32 next = columnIndex + 1;

	while (next < persistent.columns.size() && !canResizeColumn(persistent.columns[next]))
		next++;

	return next;
}

// returns the last column that can change width before columnIndex, used as a resize absorber
static u32 prevResizableColumn(const TablePersistentState& persistent, u32 columnIndex)
{
	if (columnIndex == 0)
		return ~0;

	u32 prev = columnIndex - 1;

	while (prev != ~0 && !canResizeColumn(persistent.columns[prev]))
	{
		if (prev == 0)
			return ~0;

		prev--;
	}

	return prev;
}

// returns the neighbour that absorbs the delta when dragging the separator after
// columnIndex, or false if that column cannot be resized
static bool pickResizeAbsorber(const TablePersistentState& persistent, u32 columnIndex, u32& outAbsorb)
{
	if (!canResizeColumn(persistent.columns[columnIndex]))
		return false;

	outAbsorb = columnIndex + 1 < persistent.columns.size()
		? nextResizableColumn(persistent, columnIndex)
		: prevResizableColumn(persistent, columnIndex);

	return true;
}

// returns true if the given column boundary is covered by a merged header cell
static bool isHeaderBoundaryCovered(
	const std::vector<u32>& headerColspanBoundaries,
	f32 bodyStartY,
	f32 mouseY,
	u32 boundary)
{
	if (mouseY >= bodyStartY)
		return false;

	return std::find(headerColspanBoundaries.begin(), headerColspanBoundaries.end(), boundary)
		!= headerColspanBoundaries.end();
}

// returns true if the given column boundary is covered by a merged cell in the row under mouseY
static bool isRowBoundaryCovered(
	const std::vector<f32>& rowSeparators,
	const std::vector<std::vector<u32>>& rowColspanBoundaries,
	f32 bodyStartY,
	f32 mouseY,
	u32 boundary)
{
	i32 row = -1;

	for (size_t r = 0; r < rowSeparators.size(); r++)
	{
		f32 rowTop = r == 0 ? bodyStartY : rowSeparators[r - 1];

		if (mouseY >= rowTop && mouseY <= rowSeparators[r])
		{
			row = (i32)r;
			break;
		}
	}

	if (row < 0 || (size_t)row >= rowColspanBoundaries.size())
		return false;

	const auto& boundaries = rowColspanBoundaries[row];

	return std::find(boundaries.begin(), boundaries.end(), boundary) != boundaries.end();
}

static void startTableBodyScrollView(TableState& state)
{
	if (state.needsScrollViewStart || state.innerHeight <= 0)
		return;

	f32 scrollViewHeight = state.innerHeight;

	// scroll view doesn't scale height by default, so keep it single scaled
	if (ctx->settings.scaleScrollViewHeight)
		scrollViewHeight /= ctx->scale;

	// use NoPadding so the body content starts exactly at the table edge
	// and spans the full table width (clipped only by the vertical scrollbar)
	ctx->position.x = state.tableRect.x;
	ctx->layout.width = state.innerWidth;

	// scope the scroll view id to this table, so tables with the same id string
	// in the same parent id scope do not share their scroll position
	idPush(state.idString.c_str());
	scrollViewBegin("##tableScrollView", scrollViewHeight, state.persistent->scrollViewScrollPos.y, 0.0f,
		ScrollViewFlags::NoBorder | ScrollViewFlags::NoHorizontalScroll | ScrollViewFlags::NoPadding);
	idPop();
	state.needsScrollViewStart = true;

	// after scroll view starts, ctx->position.x should now align with table edge
	state.scrollViewBaseX = ctx->position.x;
	state.currentRowY = ctx->position.y;
	state.rowStartY = ctx->position.y;
	state.bodyContentStartY = ctx->position.y;
}

static void setupCell(TableState& state, u32 startColumn, u32 span)
{
	auto& columns = state.persistent->columns;

	state.currentColumn = startColumn;
	state.currentCellSpan = span;
	state.currentCellX = 0;
	state.currentCellWidth = 0;

	if (startColumn >= columns.size())
		return;

	u32 endColumn = std::min(startColumn + span, (u32)columns.size());
	f32 baseX = state.needsScrollViewStart ? state.scrollViewBaseX : state.tableRect.x;
	f32 cellX = baseX;
	f32 cellWidth = 0;

	for (u32 i = 0; i < endColumn; i++)
	{
		if (i < startColumn)
			cellX += columns[i].width;
		else
			cellWidth += columns[i].width;
	}

	state.currentCellX = cellX;
	state.currentCellWidth = cellWidth;

	if (cellWidth <= 0)
		return;

	f32 paddingX = ctx->cellPadding.x * ctx->scale;
	f32 paddingY = ctx->cellPadding.y * ctx->scale;

	ctx->layout.width = (std::max)(cellWidth - paddingX * 2.0f, 0.0f);
	ctx->position.x = cellX + paddingX;
	ctx->position.y = state.rowStartY + paddingY;
	state.cellStartY = state.rowStartY;

	// the scroll view already clips its content, per cell clips would cut the left edge
	if (!state.needsScrollViewStart)
	{
		Rect clipRect(cellX, state.rowStartY, cellWidth + 1.0f, tableCellClipHeight);
		ctx->renderer.pushClipRect(clipRect);
		state.isClipping = true;
	}
}

static void startColumnResize(TableState& state, u32 columnIndex, u32 absorbIndex)
{
	auto& persistent = *state.persistent;

	windowSetCapture();
	ctx->widget.captureId = state.id;
	persistent.resizingColumn = true;
	persistent.resizingColumnIndex = columnIndex;
	persistent.resizeStartX = ctx->mousePosition.x;
	persistent.resizeStartWidth = persistent.columns[columnIndex].width;
	persistent.resizeAbsorbIndex = absorbIndex;
	persistent.resizeAbsorbStartWidth = absorbIndex < persistent.columns.size()
		? persistent.columns[absorbIndex].width
		: 0.0f;

	f32 scale = ctx->scale;

	// freeze all the columns to their current visual width so only the dragged
	// column and its absorber neighbour change during the drag
	for (auto& column : persistent.columns)
	{
		column.specifiedSize = column.width / scale;
		column.isFillRemaining = false;
		column.isStretchable = false;
	}

	if (columnIndex < persistent.columns.size())
		persistent.columns[columnIndex].userResized = true;

	if (absorbIndex < persistent.columns.size())
		persistent.columns[absorbIndex].userResized = true;

	inputEventCancel();
}

TablePersistentState::TablePersistentState()
{
	splitter = new DrawCmdLayerSplitter();
}

TablePersistentState::~TablePersistentState()
{
	delete splitter;
}

static void finishRow(TableState& state)
{
	// resolve any pending sameLine state so position.y reflects the true bottom of content.
	// this happens when the last widget in the cell used sameLine() (e.g. vec3Editor).
	if (ctx->sameLine.wasEnabled)
	{
		ctx->position.x = ctx->sameLine.currentPosition.x;
		ctx->sameLine.wasEnabled = false;
		ctx->position.y = ctx->sameLine.currentPosition.y + ctx->sameLine.maxHeight;
		ctx->sameLine.maxHeight = 0;
		ctx->sameLine.currentPosition.y = ctx->position.y;
	}

	// calculate height of the last cell in the row
	// note: ctx->position.y points to where the next widget would go, so it represents the bottom of content
	f32 lastCellHeight = ctx->position.y - state.cellStartY + ctx->cellPadding.y * ctx->scale;
	state.currentMaxRowHeight = std::max(state.currentMaxRowHeight, lastCellHeight);

	// ensure row has at least the minimum height (e.g. from theme)
	state.currentMaxRowHeight = std::max(state.currentMaxRowHeight, state.rowHeight);

	// draw background for this row using deferred drawing
	// note: If we are in the header, startHeader already drew the background and borders.
	// we should only draw here for body rows.
	if (!state.isInHeader)
	{
		f32 baseX = state.needsScrollViewStart ? state.scrollViewBaseX : state.tableRect.x;
		
		// draw custom row color if set
		if (state.currentRowColorSet)
		{
			Rect rowRect(
				baseX,
				state.rowStartY,
				state.innerWidth,
				state.currentMaxRowHeight
			);

			rowRect = rowRect.contract(1.0);

			// switch to background layer before setting the color, otherwise the
			// SetColor and DrawRect commands end up in different layers and the
			// rectangle is drawn with whatever color is current at execution time
			if (!state.needsScrollViewStart)
				state.persistent->splitter->setLayer(0);

			ctx->renderer.cmdSetColor(state.currentRowColor);
			ctx->renderer.cmdDrawFilledRectangle(rowRect);
			
			if (!state.needsScrollViewStart)
				state.persistent->splitter->setLayer(1);
		}
		// draw alternating row background if enabled and no custom color
		else if (has(state.flags, TableFlags::AltRowBg))
		{
			Rect rowRect(
				baseX,
				state.rowStartY,
				state.innerWidth,
				state.currentMaxRowHeight
			);

			rowRect = rowRect.contract(1.0);
			auto& tableBodyElem = ctx->theme->getElement(WidgetElementId::TableBody);

			// switch to background layer (0), skip splitter when inside scroll view
			if (!state.needsScrollViewStart)
				state.persistent->splitter->setLayer(0);

			if (state.currentRow % 2 == 1)
			{
				ctx->renderer.cmdSetColor(tableBodyElem.currentStyle->getColorParameter("rowAltBgColor0", Color::transparent));
			}
			else
			{
				ctx->renderer.cmdSetColor(tableBodyElem.currentStyle->getColorParameter("rowAltBgColor1", Color::transparent));
			}

			ctx->renderer.cmdDrawFilledRectangle(rowRect);

			// switch back to content layer (1)
			if (!state.needsScrollViewStart)
				state.persistent->splitter->setLayer(1);
		}

		// draw pending cell backgrounds (on top of row background)
		if (!state.cellColorRequests.empty())
		{
			if (!state.needsScrollViewStart)
				state.persistent->splitter->setLayer(0);

			for (const auto& req : state.cellColorRequests)
			{
				Rect cellRect(req.x, state.rowStartY, req.width, state.currentMaxRowHeight);
				cellRect = cellRect.contract(1.0f);
				ctx->renderer.cmdSetColor(req.color);
				ctx->renderer.cmdDrawFilledRectangle(cellRect);
			}

			if (!state.needsScrollViewStart)
				state.persistent->splitter->setLayer(1);
		}

		// clear requests for next row
		state.cellColorRequests.clear();
		state.rowSeparators.push_back(state.rowStartY + state.currentMaxRowHeight);

		// reset row color flag
		state.currentRowColorSet = false;

		// advance Y position ONLY if we actually finished a row (not header)
		state.currentRowY += state.currentMaxRowHeight;

		// respect external advances (virtual list). If ctx->position.y already moved past our computed row end,
		// adopt the external position instead of forcing ctx->position.y backwards.

		if (ctx->position.y < state.currentRowY)
			ctx->position.y = state.currentRowY;
		else
			state.currentRowY = ctx->position.y;
	}
	else
	{
		// header drawing
		f32 headerHeight = state.currentMaxRowHeight;

		state.headerRect = Rect(
			state.tableRect.x,
			state.tableRect.y,
			state.innerWidth,
			headerHeight
		);

		auto& bodyElem = ctx->theme->getElement(WidgetElementId::TableHeaderBody);
		auto& bodyElemState = bodyElem.normalState();
		auto& headerLeftElem = ctx->theme->getElement(WidgetElementId::TableHeaderBodyLeft);
		auto& headerRightElem = ctx->theme->getElement(WidgetElementId::TableHeaderBodyRight);
		auto& headerLeftState = headerLeftElem.normalState();
		auto& headerRightState = headerRightElem.normalState();

		// draw header background per column: first, middle and last columns use left, middle and right elements
		state.persistent->splitter->setLayer(0);
		{
			u32 columnCount = (u32)state.persistent->columns.size();
			f32 x = state.tableRect.x;

			for (u32 i = 0; i < columnCount; i++)
			{
				const auto& elemState = i == 0 ? headerLeftState
					: i == columnCount - 1 ? headerRightState
					: bodyElemState;
				f32 columnWidth = state.persistent->columns[i].width;
				Rect cellRect(x, state.tableRect.y, columnWidth, headerHeight);

				ctx->renderer.cmdSetColor(tintApply(elemState.color, TintColorType::Body));
				ctx->renderer.cmdDrawImageBordered(elemState.image, elemState.border, cellRect, ctx->scale);

				x += columnWidth;
			}

			// fill remaining width after the last column with the right element
			if (x < state.headerRect.right())
			{
				Rect cellRect(x, state.tableRect.y, state.headerRect.right() - x, headerHeight);

				ctx->renderer.cmdSetColor(tintApply(headerRightState.color, TintColorType::Body));
				ctx->renderer.cmdDrawImageBordered(headerRightState.image, headerRightState.border, cellRect, ctx->scale);
			}
		}

		// header pending cell backgrounds? Usually not used, but supported just in case
		if (!state.cellColorRequests.empty())
		{
			for (const auto& req : state.cellColorRequests)
			{
				Rect cellRect(req.x, state.tableRect.y, req.width, headerHeight);
				cellRect = cellRect.contract(1.0f);
				ctx->renderer.cmdSetColor(req.color);
				ctx->renderer.cmdDrawFilledRectangle(cellRect);
			}

			state.cellColorRequests.clear();
		}

		state.persistent->splitter->setLayer(1);

		// draw vertical separators between columns (only if BordersV or compatible flags are set)
		if (has(state.flags, TableFlags::BordersInner) || has(state.flags, TableFlags::Borders) ||
			has(state.flags, TableFlags::BordersV))
		{
			f32 currentX = state.headerRect.x;
			bool innerOnly = has(state.flags, TableFlags::BordersInner) && !has(state.flags, TableFlags::Borders) && !has(state.flags, TableFlags::BordersOuter);
			bool hasOuter = has(state.flags, TableFlags::Borders) || has(state.flags, TableFlags::BordersOuter);
			auto& tableHeaderElem = ctx->theme->getElement(WidgetElementId::TableHeaderBody);
			Color headerBorderFallback = tableHeaderElem.normalState().textColor;
			headerBorderFallback.a *= 0.25f;

			ctx->renderer.cmdSetLineStyle(LineStyle(tableHeaderElem.currentStyle->getColorParameter("borderColorV", headerBorderFallback), 1.0f));

			for (u32 i = 0; i < state.persistent->columns.size(); i++)
			{
				// draw left line for this column
				// skip the first column's left line only if:
				// - we already drew it as the leftmost outer border (hasOuter and i==0)
				// - or we're in inner-only mode and it's the first column
				bool drawLeftLine = true;

				if (i == 0 && (hasOuter || innerOnly))
					drawLeftLine = false;

				// skip boundaries covered by a colspan cell in the header
				if (drawLeftLine
					&& std::find(state.headerColspanBoundaries.begin(), state.headerColspanBoundaries.end(), i)
						!= state.headerColspanBoundaries.end())
					drawLeftLine = false;

				if (drawLeftLine)
				{
					ctx->renderer.cmdDrawLine(
						Point(currentX, state.headerRect.y),
						Point(currentX, state.headerRect.y + state.headerRect.height)
					);
				}

				currentX += state.persistent->columns[i].width;
			}

			// draw Rightmost line after all columns (skip if only inner borders)
			if (!innerOnly && !hasOuter)
			{
				// draw Right line for last column
				ctx->renderer.cmdDrawLine(
					Point(currentX, state.headerRect.y),
					Point(currentX, state.headerRect.y + state.headerRect.height)
				);
			}
		}

		// draw header bottom border AFTER vertical separators (only if BordersH or compatible flags are set)
		if (has(state.flags, TableFlags::BordersInner) || has(state.flags, TableFlags::Borders) ||
			has(state.flags, TableFlags::BordersOuter) || has(state.flags, TableFlags::BordersH))
		{
			auto& tableHeaderElem = ctx->theme->getElement(WidgetElementId::TableHeaderBody);
			Color headerBorderFallback = tableHeaderElem.normalState().textColor;
			headerBorderFallback.a *= 0.25f;
			
			ctx->renderer.cmdSetLineStyle(LineStyle(tableHeaderElem.currentStyle->getColorParameter("borderColorH", headerBorderFallback), 1.0f));
			ctx->renderer.cmdDrawLine(
				Point(state.headerRect.x, state.headerRect.y + state.headerRect.height),
				Point(state.headerRect.x + state.headerRect.width, state.headerRect.y + state.headerRect.height)
			);
		}

		state.currentRowY += headerHeight;
		state.bodyStartY = state.currentRowY;
		state.bodyContentStartY = state.currentRowY;

		// respect external advances (virtual list) for header as well
		if (ctx->position.y < state.currentRowY)
			ctx->position.y = state.currentRowY;
		else
			state.currentRowY = ctx->position.y;

		// start a scroll view for the body content when the table has an explicit height,
		// otherwise the table grows to fit all its rows
		startTableBodyScrollView(state);
	}
}

bool tableBegin(const char* id, u32 columnCount, f32 height, TableFlags flags)
{
	if (columnCount == 0)
		return false;

	widgetPushDisabled(widgetGetDisabled());
	addWidget(0, false);

	WidgetId tableId = genId(id);
	auto& persistent = ctx->tablePersistentStates[tableId];

	f32 scale = ctx->scale;

	// initialize persistent state if needed
	if (!persistent.initialized || persistent.columns.size() != columnCount)
	{
		persistent.columns.resize(columnCount);
		
		for (u32 i = 0; i < columnCount; i++)
		{
			persistent.columns[i].width = ctx->settings.table.defaultColumnWidth * scale;
			persistent.columns[i].isStretchable = has(flags, TableFlags::Stretch);
		}
		
		persistent.initialized = true;
	}

	f32 minColumnWidth = ctx->settings.table.minColumnWidth * scale;

	for (auto& column : persistent.columns)
		column.minWidth = minColumnWidth;

	if (persistent.resizingColumn
		&& (persistent.resizingColumnIndex >= columnCount
			|| ctx->widget.disabled
			|| !ctx->isActiveLayer()
			|| !has(flags, TableFlags::Resizable)))
	{
		persistent.resizingColumn = false;
		persistent.resizingColumnIndex = ~0;
		persistent.resizeAbsorbIndex = ~0;

		if (ctx->widget.captureId == tableId || ctx->widget.captureId == 0)
		{
			windowReleaseCapture();
			ctx->widget.captureId = 0;
		}
	}

	// apply active resize BEFORE calculating widths so the columns are current
	// this frame (no one-frame lag, which caused jitter while dragging)
	if (persistent.resizingColumn)
	{
		u32 i = persistent.resizingColumnIndex;
		f32 idealDelta = ctx->mousePosition.x - persistent.resizeStartX;
		f32 leftStart = persistent.resizeStartWidth;

		// clamp the dragged column against its minimum width
		f32 maxNegativeDelta = -(leftStart - persistent.columns[i].minWidth);

		if (idealDelta < maxNegativeDelta) idealDelta = maxNegativeDelta;

		// the absorber neighbour takes the opposite delta so the dragged boundary follows
		// the mouse while the other column boundaries stay put
		u32 absorbIdx = persistent.resizeAbsorbIndex;

		if (absorbIdx < columnCount && absorbIdx != i)
		{
			f32 absorbMin = persistent.columns[absorbIdx].minWidth;
			f32 maxPositiveDelta = persistent.resizeAbsorbStartWidth - absorbMin;
			if (idealDelta > maxPositiveDelta) idealDelta = maxPositiveDelta;

			persistent.columns[absorbIdx].specifiedSize = (persistent.resizeAbsorbStartWidth - idealDelta) / scale;
		}

		persistent.columns[i].specifiedSize = (leftStart + idealDelta) / scale;
	}

	// create new transient table state
	TableState state;
	
	state.id = tableId;
	state.idString = id ? id : "";
	state.disabled = ctx->widget.disabled;
	state.persistent = &persistent;
	state.flags = flags;
	state.savedLayoutWidth = ctx->layout.width; // save the layout width to restore it in tableEnd


	// calculate total used width from columns
	f32 totalColumnsWidth = 0;

	for (const auto& col : persistent.columns)
		totalColumnsWidth += col.width;

	// get widget width (use available width if not set)
	f32 widgetWidth = ctx->layout.width;

	// account for left and right borders (2px total) when Borders or BordersOuter flags are set
	bool hasBorders = has(flags, TableFlags::Borders) || has(flags, TableFlags::BordersOuter);

	if (hasBorders)
		widgetWidth -= 2.0f;

	// when the body starts a scroll view (height > 0), it always reserves space for the
	// vertical scrollbar on the right, so columns must be sized within the remaining width
	// to keep cell widgets from sliding under the scrollbar.
	f32 columnWidth = widgetWidth;

	if (height > 0)
	{
		auto& scrollBarElemV = ctx->theme->getElement(WidgetElementId::ScrollViewScrollBarV).normalState();
		columnWidth -= scrollBarElemV.width * ctx->scale;
	}

	// apply column size specifications (fixed ui units or fill)
	f32 specifiedWidth = 0; // total width of columns with specific sizes
	u32 fillCount = 0; // number of columns that fill the remaining space

	for (u32 i = 0; i < columnCount; i++)
	{
		auto& col = persistent.columns[i];
		bool isFixed = isColumnFixed(col);

		if (col.isFillRemaining && !isFixed)
		{
			fillCount++;
		}
		else if (col.specifiedSize > 0)
		{
			col.width = (std::max)(col.specifiedSize * scale, col.minWidth);
			specifiedWidth += col.width;
		}
		else
		{
			// use the width from the persistent state
			specifiedWidth += col.width;
		}
	}

	// calculate explicit weights for fill columns
	f32 totalExplicitWeight = 0.0f;
	u32 pureFillCount = 0;

	for (u32 i = 0; i < columnCount; i++)
	{
		auto& col = persistent.columns[i];

		if (!col.isFillRemaining || isColumnFixed(col))
			continue;

		if (col.specifiedSize > 0 && col.specifiedSize <= 1.0f)
			totalExplicitWeight += col.specifiedSize;
		else
			pureFillCount++;
	}

	// distribute the remaining space to fill columns
	if (fillCount > 0)
	{
		f32 remainingWidth = columnWidth - specifiedWidth;
		
		if (remainingWidth > 0)
		{
			// verify if we need to normalize weights or share remaining space
			f32 weightNormalizer = 1.0f;
			f32 weightForPureFills = 0.0f;

			if (pureFillCount == 0)
			{
				// only explicit weights, normalize them to fill the space
				if (totalExplicitWeight > 0)
					weightNormalizer = 1.0f / totalExplicitWeight;
			}
			else if (totalExplicitWeight < 1.0f)
			{
				// mixed explicit and pure, pure fills divide the remaining weight
				weightForPureFills = 1.0f - totalExplicitWeight;
			}

			f32 widthPerPureFill = pureFillCount > 0
				? (remainingWidth * weightForPureFills) / pureFillCount
				: 0.0f;

			for (auto& col : persistent.columns)
			{
				if (!col.isFillRemaining || isColumnFixed(col))
					continue;

				if (col.specifiedSize > 0 && col.specifiedSize <= 1.0f)
					col.width = remainingWidth * (col.specifiedSize * weightNormalizer);
				else
					col.width = widthPerPureFill;

				if (col.width < col.minWidth)
					col.width = col.minWidth;
			}
		}
		else
		{
			// not enough space, collapse the fill columns to their minimum width
			for (auto& col : persistent.columns)
				if (col.isFillRemaining && !isColumnFixed(col))
					col.width = col.minWidth;
		}
	}

	// recalculate total width after applying specifications
	totalColumnsWidth = 0;

	for (const auto& col : persistent.columns)
		totalColumnsWidth += col.width;

	// collapse logic: if content exceeds widget width, scale down proportionally (respecting min width)
	if (!has(flags, TableFlags::FixedSize) && totalColumnsWidth > columnWidth && columnWidth > 0)
	{
		f32 totalFixed = 0;
		f32 totalFlexible = 0;

		for (const auto& col : persistent.columns)
		{
			if (isColumnFixed(col))
				totalFixed += col.width;
			else
				totalFlexible += col.width;
		}

		if (totalFixed < columnWidth)
		{
			// we have room for fixed columns, shrink the flexible ones
			f32 shrinkScale = totalFlexible > 0
				? (columnWidth - totalFixed) / totalFlexible
				: 0.0f;

			for (auto& col : persistent.columns)
			{
				if (isColumnFixed(col))
					continue;

				col.width *= shrinkScale;

				// apply the min width floor
				if (col.width < col.minWidth)
					col.width = col.minWidth;
			}
		}
		else
		{
			// fixed columns alone take up too much space, collapse the flexible ones
			for (auto& col : persistent.columns)
				if (!isColumnFixed(col))
					col.width = col.minWidth;
		}

		// re-sum for the final total
		totalColumnsWidth = 0;

		for (const auto& col : persistent.columns)
			totalColumnsWidth += col.width;
	}

	// stretch logic: distribute space proportionally based on column widths
	if (has(flags, TableFlags::Stretch) && columnWidth != totalColumnsWidth)
	{
		// calculate the total width of stretchable columns
		f32 stretchableWidth = 0;

		for (const auto& col : persistent.columns)
			if (col.isStretchable)
				stretchableWidth += col.width;

		if (stretchableWidth > 0)
		{
			// calculate the target width for stretchable columns
			f32 nonStretchableWidth = 0;

			for (const auto& col : persistent.columns)
				if (!col.isStretchable)
					nonStretchableWidth += col.width;

			f32 availableWidth = (std::max)(columnWidth - nonStretchableWidth, 0.0f);

			// scale each stretchable column proportionally
			for (auto& col : persistent.columns)
			{
				if (col.isStretchable)
				{
					f32 proportion = col.width / stretchableWidth;
					col.width = availableWidth * proportion;
				}
			}

			totalColumnsWidth = columnWidth;
		}
	}

	// final table width logic:
	// if FixedSize is not set the table conforms to the layout width (fills the space),
	// if FixedSize is set it uses the sum of the column widths
	if (!has(flags, TableFlags::FixedSize) && widgetWidth > totalColumnsWidth)
		totalColumnsWidth = widgetWidth;

	state.innerWidth = totalColumnsWidth;
	state.innerHeight = height > 0 ? height * scale : 0.0f;

	// store the table rectangle start, inset by 1px to leave room for the left border
	state.borderInset = hasBorders ? 1.0f : 0.0f;
	state.tableRect = Rect(
		ctx->position.x + state.borderInset,
		ctx->position.y,
		totalColumnsWidth,
		state.innerHeight
	);

	state.rowStartY = state.tableRect.y;
	state.bodyStartY = state.tableRect.y; // default start if no header
	state.bodyContentStartY = state.tableRect.y;
	state.currentRowY = state.tableRect.y;
	state.currentMaxRowHeight = 0;

	// push state so we can use it
	ctx->tableStack.push_back(state);

	// claim clicks on a column separator before cell widgets get the mouse event,
	// so resizing wins over spanning widgets like expandables
	if (has(flags, TableFlags::Resizable)
		&& !ctx->widget.disabled
		&& ctx->isActiveLayer()
		&& !persistent.resizingColumn
		&& ctx->widget.captureId == 0
		&& ctx->hoveringThisWindow
		&& ctx->event.type == InputEvent::Type::MouseDown
		&& ctx->event.mouse.button == MouseButton::Left)
	{
		f32 hitBottom = state.tableRect.y + (state.innerHeight > 0
			? persistent.lastHeaderHeight + state.innerHeight
			: persistent.lastHeight);

		if (hitBottom > state.tableRect.y
			&& isTableResizePointerVisible(state, hitBottom))
		{
			f32 currentX = state.tableRect.x;
			f32 separatorWidth = ctx->settings.table.resizeHandleWidth * scale;

			for (u32 i = 0; i < persistent.columns.size(); i++)
			{
				currentX += persistent.columns[i].width;

				Rect separatorRect(currentX - separatorWidth, state.tableRect.y, separatorWidth * 2.0f, hitBottom - state.tableRect.y);

				if (!separatorRect.contains(ctx->mousePosition))
					continue;

				// skip boundaries covered by a merged cell in the previous frame,
				// the same way the hover hit test does
				if (isHeaderBoundaryCovered(
					persistent.lastHeaderColspanBoundaries,
					persistent.lastBodyStartY,
					ctx->mousePosition.y,
					i + 1)
					|| isRowBoundaryCovered(
						persistent.lastRowSeparators,
						persistent.lastRowColspanBoundaries,
						persistent.lastBodyContentStartY,
						ctx->mousePosition.y,
						i + 1))
					continue;

				u32 absorb = ~0;

				if (!pickResizeAbsorber(persistent, i, absorb))
					continue;

				startColumnResize(state, i, absorb);
				break;
			}
		}
	}

	// get the row height from the theme, falling back to the global line height
	auto& bodyElem = ctx->theme->getElement(WidgetElementId::TableBody);
	f32 defaultRowHeight = ctx->settings.lineHeight > 0
		? ctx->settings.lineHeight * scale
		: tableFallbackRowHeight * scale;
	f32 themeRowHeight = bodyElem.currentStyle->getParameter("rowHeight", 0.0f);

	ctx->tableStack.back().rowHeight = themeRowHeight > 0 ? themeRowHeight * scale : defaultRowHeight;

	// push a clip rect for the entire table to prevent backgrounds from extending too far,
	// leave a 1px margin on both sides so the outer and inner border lines are not clipped
	auto& currentState = ctx->tableStack.back();
	Rect tableClipRect(
		currentState.tableRect.x - 1.0f,
		currentState.tableRect.y,
		currentState.innerWidth + 2.0f,
		tableClipHeight);
	
	ctx->renderer.pushClipRect(tableClipRect);
	currentState.hasTableClip = true;

	// init splitter: Layer 0 = Background, Layer 1 = Content
	currentState.persistent->splitter->clear();
	currentState.persistent->splitter->split(2);
	currentState.persistent->splitter->setLayer(1);

	return true;
}

void tableEnd()
{
	if (ctx->tableStack.empty()) return;
	auto& state = ctx->tableStack.back();

	// pop the last cell clip before finishing the row, otherwise the deferred full
	// row and cell backgrounds would be clipped to the last cell
	if (state.isClipping)
	{
		ctx->renderer.popClipRect();
		state.isClipping = false;
	}

	// finish the last row, unless no row or header was started
	if (state.isInHeader || state.currentRow > 0)
		finishRow(state);

	f32 finalHeight = state.currentRowY - state.tableRect.y;
	state.persistent->lastHeight = finalHeight;
	state.persistent->lastHeaderHeight = state.headerRect.height;
	state.persistent->lastBodyStartY = state.bodyStartY;
	state.persistent->lastBodyContentStartY = state.bodyContentStartY;
	state.persistent->lastRowSeparators = state.rowSeparators;
	state.persistent->lastRowColspanBoundaries = state.rowColspanBoundaries;
	state.persistent->lastHeaderColspanBoundaries = state.headerColspanBoundaries;
	
	// draw borders for body rows AFTER clip rect is popped but BEFORE ending scroll view
	auto& tableBodyElem = ctx->theme->getElement(WidgetElementId::TableBody);
	Color resizeLineFallback = ctx->theme->getElement(WidgetElementId::LinkBody).normalState().textColor;

	{
		// determine which color to use based on border type (inner vs outer)
		Color bodyBorderFallback = tableBodyElem.normalState().textColor;
		bodyBorderFallback.a *= 0.2f;
		Color innerHColor = tableBodyElem.currentStyle->getColorParameter("innerBorderColorH", bodyBorderFallback);
		Color innerVColor = tableBodyElem.currentStyle->getColorParameter("innerBorderColorV", bodyBorderFallback);
		Color outerVColor = tableBodyElem.currentStyle->getColorParameter("outerBorderColorV", bodyBorderFallback);
		
		// draw borders if enabled
		if (has(state.flags, TableFlags::Borders) || has(state.flags, TableFlags::BordersOuter) || has(state.flags, TableFlags::BordersInner) || has(state.flags, TableFlags::BordersV) || has(state.flags, TableFlags::BordersH))
		{
			f32 baseX = state.needsScrollViewStart ? state.scrollViewBaseX : state.tableRect.x;
			
			// draw Inner Horizontal Lines
			if (has(state.flags, TableFlags::BordersInner) || has(state.flags, TableFlags::Borders) || has(state.flags, TableFlags::BordersH))
			{
				ctx->renderer.cmdSetLineStyle(LineStyle(innerHColor, 1.0f));

				for (size_t i = 0; i < state.rowSeparators.size(); i++)
				{
					bool draw = true;
					// skip last line if only inner borders (not outer) or if Borders flag is set
					if (i == state.rowSeparators.size() - 1)
					{
						// skip bottom line if we're only drawing inner borders (no outer borders)
						if (has(state.flags, TableFlags::BordersInner) && !has(state.flags, TableFlags::Borders) && !has(state.flags, TableFlags::BordersOuter))
							draw = false;
						else if (has(state.flags, TableFlags::Borders))
							draw = false; // outer border will draw it
					}
					
					if (draw)
					{
						ctx->renderer.cmdDrawLine(
							Point(baseX, state.rowSeparators[i]),
							Point(baseX + state.innerWidth, state.rowSeparators[i])
						);
					}
				}
			}
			
			// draw Vertical Lines (Inner + Outer Left/Right)
			if (has(state.flags, TableFlags::BordersInner) || has(state.flags, TableFlags::Borders) || has(state.flags, TableFlags::BordersV))
			{
				ctx->renderer.cmdSetLineStyle(LineStyle(innerVColor, 1.0f));

				bool innerOnly = has(state.flags, TableFlags::BordersInner) && !has(state.flags, TableFlags::Borders) && !has(state.flags, TableFlags::BordersOuter);
				bool hasOuter = has(state.flags, TableFlags::Borders) || has(state.flags, TableFlags::BordersOuter);
				
				// draw vertical lines for each row
				for (u32 rowIdx = 0; rowIdx < state.rowSeparators.size() + 1; rowIdx++)
				{
					ctx->renderer.cmdSetLineStyle(LineStyle(innerVColor, 1.0f));

					// start the band at the previous row's separator so the
					// extra final band stays zero-height (otherwise it would
					// re-draw skipped colspan lines over the whole body)
					f32 lineStartY = rowIdx > 0 ? state.rowSeparators[rowIdx - 1] : state.bodyContentStartY;
					f32 lineEndY = rowIdx < state.rowSeparators.size() ? state.rowSeparators[rowIdx] : state.currentRowY;
					f32 currentX = baseX;
					
					// draw vertical lines between columns
					for (u32 i = 0; i < state.persistent->columns.size(); i++)
					{
						// draw left line for this column
						bool drawLeftLine = true;

						if (i == 0 && (hasOuter || innerOnly))
							drawLeftLine = false;

						// skip boundaries covered by a colspan cell in this row
						if (drawLeftLine && rowIdx < state.rowColspanBoundaries.size()
							&& std::find(state.rowColspanBoundaries[rowIdx].begin(), state.rowColspanBoundaries[rowIdx].end(), i)
								!= state.rowColspanBoundaries[rowIdx].end())
							drawLeftLine = false;

						if (drawLeftLine)
						{
							ctx->renderer.cmdDrawLine(Point(currentX, lineStartY), Point(currentX, lineEndY));
						}

						currentX += state.persistent->columns[i].width;
					}

					// draw Rightmost line after all columns (skip if only inner borders or if handled by outer box)
					if (!innerOnly && !hasOuter)
					{
						ctx->renderer.cmdSetLineStyle(LineStyle(outerVColor, 1.0f));
						ctx->renderer.cmdDrawLine(Point(currentX, lineStartY), Point(currentX, lineEndY));
					}
				}
			}
		}
	}

	// end scroll view if it was started
	if (state.needsScrollViewStart)
	{
		state.persistent->scrollViewScrollPos = scrollViewEnd();
	}
	
	// handle column resizing
	auto& persistent = *state.persistent;

	// finish an active resize on left button release anywhere, not just over the table,
	// even if TableFlags::Resizable was removed mid-drag
	if (persistent.resizingColumn
		&& ((ctx->event.type == InputEvent::Type::MouseUp
				&& ctx->event.mouse.button == MouseButton::Left)
			|| ctx->event.type == InputEvent::Type::WindowLostFocus))
	{
		windowReleaseCapture();
		ctx->widget.captureId = 0;
		persistent.resizingColumn = false;
		persistent.resizingColumnIndex = ~0;
		persistent.resizeAbsorbIndex = ~0;
	}

	if (has(state.flags, TableFlags::Resizable))
	{
		// only process resize logic if the mouse is within the visible table bounds,
		// this prevents triggering when hovering over other widgets below the table
		// or outside the parent scroll view clipping the table
		f32 resizeHeight = state.needsScrollViewStart
			? (state.headerRect.height + state.innerHeight)
			: finalHeight;
		f32 resizeBottomY = state.tableRect.y + resizeHeight;

		if (ctx->currentWindow)
			resizeBottomY = std::min(resizeBottomY, ctx->currentWindow->clientRect.bottom());
		
		// check if mouse is within table bounds AND hovering this window on the active layer
		if (!state.disabled
			&& ctx->isActiveLayer()
			&& ctx->hoveringThisWindow
			&& isTableResizePointerVisible(state, resizeBottomY))
		{
			f32 currentX = state.tableRect.x;
			f32 separatorWidth = ctx->settings.table.resizeHandleWidth * ctx->scale;

			for (u32 i = 0; i < persistent.columns.size(); i++)
			{
				currentX += persistent.columns[i].width;

				if (persistent.resizingColumn)
				{
					if (persistent.resizingColumnIndex != i)
						continue;

					ctx->mouseCursor = MouseCursorType::SizeWE;

					// draw the resize guide line, the width was already applied in tableBegin
					f32 lineBottomY = std::min(resizeBottomY, ctx->renderer.getClipRect().bottom());

					ctx->renderer.cmdSetLineStyle(LineStyle(tableBodyElem.currentStyle->getColorParameter("columnResizeLineColor", resizeLineFallback), tableResizeLineWidth));
					ctx->renderer.cmdDrawLine(Point(currentX, state.tableRect.y),
											   Point(currentX, lineBottomY));

					continue;
				}

				if (ctx->widget.captureId != 0)
					continue;

				// limit the separator height to the visible table area
				Rect separatorRect(currentX - separatorWidth, state.tableRect.y, separatorWidth * 2.0f, resizeHeight);

				if (!separatorRect.contains(ctx->mousePosition))
					continue;

				// skip separators covered by a merged cell in the row under the mouse
				if (isHeaderBoundaryCovered(
					state.headerColspanBoundaries,
					state.bodyStartY,
					ctx->mousePosition.y,
					i + 1)
					|| isRowBoundaryCovered(
						state.rowSeparators,
						state.rowColspanBoundaries,
						state.bodyContentStartY,
						ctx->mousePosition.y,
						i + 1))
				{
					ctx->mouseCursor = MouseCursorType::Arrow;
					continue;
				}

				u32 absorb = ~0;

				if (!pickResizeAbsorber(persistent, i, absorb))
					continue;

				ctx->mouseCursor = MouseCursorType::SizeWE;

				// draw the hover guide line
				f32 lineBottomY = std::min(resizeBottomY, ctx->renderer.getClipRect().bottom());

				ctx->renderer.cmdSetLineStyle(LineStyle(tableBodyElem.currentStyle->getColorParameter("columnResizeLineColor", resizeLineFallback), tableResizeLineWidth));
				ctx->renderer.cmdDrawLine(Point(currentX, state.tableRect.y),
										   Point(currentX, lineBottomY));

				if (ctx->event.type == InputEvent::Type::MouseDown && ctx->event.mouse.button == MouseButton::Left)
					startColumnResize(state, i, absorb);

				break;
			}
		}
	}

	// pop table clip rect if it was pushed
	if (state.hasTableClip)
	{
		ctx->renderer.popClipRect();
	}

	// merge layers: Background (0) and Content (1)
	state.persistent->splitter->merge();

	// draw outer box for entire table (header + body) if borders are enabled
	// drawn AFTER merge so borders render on top of all table content
	if (has(state.flags, TableFlags::Borders) || has(state.flags, TableFlags::BordersOuter))
	{
		Color bodyBorderFallback = tableBodyElem.normalState().textColor;
		bodyBorderFallback.a *= 0.2f;
		Color outerHColor = tableBodyElem.currentStyle->getColorParameter("outerBorderColorH", bodyBorderFallback);
		Color outerVColor = tableBodyElem.currentStyle->getColorParameter("outerBorderColorV", bodyBorderFallback);
		
		f32 borderHeight = state.needsScrollViewStart
			? (state.headerRect.height + state.innerHeight)
			: finalHeight;
		
		ctx->renderer.cmdSetLineStyle(LineStyle(outerHColor, 1.0f));
		ctx->renderer.cmdDrawLine(Point(state.tableRect.x, state.tableRect.y),
								   Point(state.tableRect.x + state.innerWidth, state.tableRect.y));
		ctx->renderer.cmdDrawLine(Point(state.tableRect.x, state.tableRect.y + borderHeight),
								   Point(state.tableRect.x + state.innerWidth, state.tableRect.y + borderHeight));

		ctx->renderer.cmdSetLineStyle(LineStyle(outerVColor, 1.0f));
		ctx->renderer.cmdDrawLine(Point(state.tableRect.x, state.tableRect.y),
								   Point(state.tableRect.x, state.tableRect.y + borderHeight));
		ctx->renderer.cmdDrawLine(Point(state.tableRect.x + state.innerWidth, state.tableRect.y),
								   Point(state.tableRect.x + state.innerWidth, state.tableRect.y + borderHeight));
	}

	// restore the layout width and the cursor X position, at the start of the layout for the next widget
	ctx->layout.width = state.savedLayoutWidth;
	ctx->position.x = state.tableRect.x - state.borderInset;
	ctx->tableStack.pop_back();

	widgetPopDisabled();
}

void tableStartHeader()
{
	auto state = currentTable();

	if (!state)
		return;

	// pop a clip left open by a previous row
	if (state->isClipping)
	{
		ctx->renderer.popClipRect();
		state->isClipping = false;
	}

	state->isInHeader = true;
	state->headerColspanBoundaries.clear();
	// reset row parameters
	state->rowStartY = state->currentRowY;
	state->currentMaxRowHeight = state->rowHeight; // use theme default height as min
	// setup for first cell
	state->cellStartY = state->rowStartY;
	setupCell(*state, 0, 1);
}

void tableRowNext()
{
	auto state = currentTable();

	if (!state)
		return;

	// pop clip rect from previous cell in previous row
	if (state->isClipping)
	{
		ctx->renderer.popClipRect();
		state->isClipping = false;
	}

	// finish the header when leaving it, and finish the previous body row
	// (skip only when there is no previous row nor an open header to finish)
	if (state->isInHeader || state->currentRow > 0)
		finishRow(*state);

	// headerless tables with an explicit height still get a body scroll view
	if (!state->isInHeader && state->currentRow == 0 && !state->needsScrollViewStart && state->innerHeight > 0)
		startTableBodyScrollView(*state);

	// if an external system (e.g. VirtualScrollInfo) moved ctx->position.y forward to skip items,
	// synchronize the table's internal currentRowY so subsequent rows start at the correct Y.
	// also record a separator for the skipped region so borders/vertical lines and clipping are correct.
	if (ctx->position.y > state->currentRowY)
	{
		// only push a separator if it increases the list (avoid duplicates)
		if (state->rowSeparators.empty() || ctx->position.y > state->rowSeparators.back())
		{
			// record the virtual-skip boundary so drawing code knows there was a gap
			state->rowSeparators.push_back(ctx->position.y);
			// the skipped region has no rows, so no colspan covers it
			state->rowColspanBoundaries.emplace_back();
		}

		state->currentRowY = ctx->position.y;
	}

	// start new row
	state->currentRow++;
	state->isInHeader = false;
	state->rowStartY = state->currentRowY;
	state->currentMaxRowHeight = state->rowHeight; // use theme default height as min
	state->cellStartY = state->rowStartY;
	// one colspan boundary set per row band, aligned with rowSeparators
	state->rowColspanBoundaries.emplace_back();
	setupCell(*state, 0, 1);
}

void tableCellNext(u32 columnSpan)
{
	auto state = currentTable();

	if (!state)
		return;

	// handle end of same-line if it was active (similar to addWidget)
	if (ctx->sameLine.wasEnabled)
	{
		ctx->position.x = ctx->sameLine.currentPosition.x;
		ctx->sameLine.wasEnabled = false;
		ctx->position.y = ctx->sameLine.currentPosition.y + ctx->sameLine.maxHeight;
		ctx->sameLine.maxHeight = 0;
		ctx->sameLine.currentPosition.y = ctx->position.y;
	}

	// pop previous clip
	if (state->isClipping)
	{
		ctx->renderer.popClipRect();
		state->isClipping = false;
	}

	if (state->currentColumn >= state->persistent->columns.size())
		return;

	// calculate the height of the cell we just finished
	// note: ctx->position.y points to where the next widget would go, so it represents the bottom of content
	// position.y already includes the top padding we added at start of cell, so we only need to add bottom padding
	f32 finishedCellHeight = ctx->position.y - state->cellStartY + ctx->cellPadding.y * ctx->scale;

	state->currentMaxRowHeight = std::max(state->currentMaxRowHeight, finishedCellHeight);

	// advance to the cell that gets set up for the next widget.
	// a normal cell starts right after the current cell (including its span),
	// a spanning cell (columnSpan > 1) reconfigures the current cell to cover the next columns.
	u32 spanStart = state->currentColumn;
	u32 span = columnSpan > 1 ? columnSpan : 1;
	u32 cellStart = spanStart + (columnSpan > 1 ? 0 : state->currentCellSpan);
	u32 cellEnd = std::min(cellStart + span, (u32)state->persistent->columns.size());

	// remember the column boundaries a spanning cell covers, so vertical separator
	// lines do not cut through the merged cell when borders are drawn
	if (columnSpan > 1)
	{
		if (state->isInHeader)
		{
			for (u32 b = spanStart + 1; b < cellEnd; b++)
				state->headerColspanBoundaries.push_back(b);
		}
		else
		{
			// ensure the row has a boundary list even if it was started with a
			// merged cell before the first tableRowNext (e.g. headerless table)
			if (state->rowColspanBoundaries.empty())
				state->rowColspanBoundaries.emplace_back();

			for (u32 b = spanStart + 1; b < cellEnd; b++)
				state->rowColspanBoundaries.back().push_back(b);
		}
	}

	setupCell(*state, cellStart, span);
}


Rect tableCellGetRect()
{
	auto state = currentTable();

	if (!state || state->currentCellWidth <= 0)
		return Rect();

	// current row height so far
	f32 currentRowHeight = state->currentMaxRowHeight > 0 ? state->currentMaxRowHeight : state->rowHeight;

	return Rect(
		state->currentCellX,
		state->rowStartY,
		state->currentCellWidth,
		currentRowHeight
	);
}

void tableRowSetColor(const Color& color)
{
	auto state = currentTable();

	if (!state)
		return;

	state->currentRowColor = color;
	state->currentRowColorSet = true;
}

void tableCellSetColor(const Color& color)
{
	auto state = currentTable();

	if (!state || state->currentCellWidth <= 0)
		return;

	// defer the cell background drawing to the end of the row
	state->cellColorRequests.push_back({ state->currentCellX, state->currentCellWidth, color });
}

void tableCellPaddingPush(f32 paddingX, f32 paddingY)
{
	ctx->cellPaddingStack.push_back(ctx->cellPadding);
	ctx->cellPadding = Point(paddingX, paddingY);
}

void tableCellPaddingPop()
{
	if (!ctx->cellPaddingStack.empty())
	{
		ctx->cellPadding = ctx->cellPaddingStack.back();
		ctx->cellPaddingStack.pop_back();
	}
}

void tableColumnSetup(u32 columnIndex, f32 size, TableColumnFlags flags)
{
	if (ctx->tableStack.empty())
		return;

	auto& state = ctx->tableStack.back();

	// get persistent state
	auto iter = ctx->tablePersistentStates.find(state.id);
	
	if (iter == ctx->tablePersistentStates.end())
		return;
	
	auto& persistent = iter->second;

	if (columnIndex >= persistent.columns.size())
		return;

	auto& column = persistent.columns[columnIndex];

	column.flags = flags;

	if (!std::isfinite(size))
		size = 0.0f;
	else
		size = (std::max)(size, 0.0f);

	// keep every column frozen at its drag-start width while a resize is active
	if (persistent.resizingColumn)
		return;

	// a user resized column keeps its width, but the flags still apply
	if (!column.userResized)
	{
		column.specifiedSize = size;

		// auto-detect: 0 is pure fill, values up to 1 are fill weights, values above 1 are fixed sizes
		bool isFill = size <= 1.0f;

		column.isFillRemaining = isFill;
		column.isStretchable = isFill;

		// the flags take precedence over auto-detection
		if (static_cast<bool>(flags & TableColumnFlags::Fixed)
			|| static_cast<bool>(flags & TableColumnFlags::FixedResize))
		{
			column.isStretchable = false;
			column.isFillRemaining = false;
		}
		else if (static_cast<bool>(flags & TableColumnFlags::Stretch))
		{
			column.isStretchable = true;
			column.isFillRemaining = true;
		}
	}
}

}