#include "context.h"
#include "theme.h"
#include "renderer.h"
#include "font.h"
#include "util.h"
#include <algorithm>
#include <cmath>

namespace hui
{

static Font* hierarchyGetFont()
{
	auto& bodyElem = ctx->theme->getElement(WidgetElementId::SelectableBody);
	Font* fnt = fontGetCurrent(bodyElem.normalState().font);

	if (!fnt)
	{
		fnt = (Font*)themeFontGetFromTheme(ctx->theme, "normal");

		if (!fnt && !ctx->theme->fonts.empty())
			fnt = &ctx->theme->fonts[0]->font;
	}

	return fnt;
}

static f32 hierarchyDefaultRowHeight(Font* fnt)
{
	if (ctx->settings.lineHeight > 0.0f)
		return ctx->settings.lineHeight;

	auto& bodyElem = ctx->theme->getElement(WidgetElementId::SelectableBody);
	f32 fontHeight = fnt ? fnt->getMetrics().height / ctx->scale : 16.0f;

	return fmaxf(bodyElem.normalState().height, fontHeight) + 2.0f;
}

HierarchyResult hierarchy(const char* id, HierarchyDataSource& dataSource, Point& scrollOffset, f32 height, f32 rowHeight, HierarchyRenameState* rename, HierarchyDragState* drag)
{
	HierarchyResult result;

	if (!id || !dataSource.getItemCount || !dataSource.getItem)
		return result;

	u32 itemCount = dataSource.getItemCount(dataSource.userData);
	Font* fnt = hierarchyGetFont();
	f32 scale = ctx->scale;

	// metrics shared by every row, the left gutter is reserved for the icon slots
	f32 rowHeightUnits = rowHeight > 0.0f ? rowHeight : hierarchyDefaultRowHeight(fnt);
	f32 rowHeightPixels = rowHeightUnits * scale;
	f32 iconSize = fmaxf(rowHeightPixels - 4.0f * scale, 8.0f * scale);
	f32 iconTopOffset = (rowHeightPixels - iconSize) * 0.5f;
	f32 indentWidth = iconSize;
	f32 gutterWidth = (f32)dataSource.leftIconCount * iconSize;
	f32 gap = 4.0f * scale;

	bool hasPendingHeight = ctx->widget.hasNextHeight;
	f32 widgetHeight = hasPendingHeight
		? ctx->widget.nextHeight * scale
		: (height > 0.0f ? height * scale : layoutGetRemainingHeight());

	if (widgetHeight <= 0.0f)
	{
		if (hasPendingHeight)
		{
			ctx->widget.hasNextHeight = false;
			ctx->widget.nextHeight = 0.0f;
		}

		return result;
	}

	result.rowHeight = rowHeightPixels;
	result.iconSize = iconSize;
	result.indentWidth = indentWidth;
	result.leftGutterWidth = gutterWidth;

	WidgetId widgetId = genId(id);
	bool widgetDisabled = widgetGetDisabled();
	auto savedWidgetState = ctx->widget;

	// auto scroll the rows while a drag is active and the pointer is close to the
	// top or bottom edge, the offset is adjusted before the scroll view begins so
	// the rows and the drop target under the pointer are resolved against it
	if (drag && drag->dragging && !widgetDisabled)
	{
		const Point dragMouse = ctx->mousePosition;
		f32 viewWidth = ctx->widget.hasNextWidth
			? (ctx->widget.nextWidth > 1.0f
				? ctx->widget.nextWidth * scale
				: ctx->widget.nextWidth * ctx->layout.width)
			: (ctx->widget.hasCustomWidth ? ctx->widget.customWidth * scale : ctx->layout.width);
		f32 top = ctx->position.y;
		f32 bottom = ctx->position.y + widgetHeight;
		f32 edge = ctx->settings.hierarchy.autoScrollEdge * scale;
		f32 speed = ctx->settings.hierarchy.autoScrollSpeed * scale;

		// the scroll view is created under the hierarchy id scope below, use the
		// same id to read its cached scroll range
		ctx->idStack.push_back(widgetId);
		WidgetId scrollViewId = genId(id);
		idPop();
		f32 maxScrollY = ctx->scrollViewState[scrollViewId].vertical.scrollMax;
		bool overWidget = dragMouse.x >= ctx->position.x && dragMouse.x <= ctx->position.x + viewWidth;

		if (edge > 0.0f && layerIsActive() && ctx->hoveringThisWindow && overWidget)
		{
			f32 dt = ctx->settings.deltaTime > 0.0f ? ctx->settings.deltaTime : 1.0f / 60.0f;
			f32 step = 0.0f;

			if (dragMouse.y < top + edge)
				step = -(top + edge - dragMouse.y) / edge * speed * dt;
			else if (dragMouse.y > bottom - edge)
				step = (dragMouse.y - (bottom - edge)) / edge * speed * dt;

			// stop at the known limits so holding the pointer at an edge does not
			// keep requesting repaints once the content cannot scroll any further
			if (step < 0.0f && scrollOffset.y > 0.0f)
			{
				scrollOffset.y = fmaxf(scrollOffset.y + step, 0.0f);
				forceRepaint();
			}
			else if (step > 0.0f && maxScrollY > 0.0f && scrollOffset.y < maxScrollY)
			{
				scrollOffset.y = fminf(scrollOffset.y + step, maxScrollY);
				forceRepaint();
			}
		}
	}

	paddingPush(PaddingType::Layout, Point(0, 0));
	paddingPush(PaddingType::ScrollView, Point(0, 0));
	ctx->idStack.push_back(widgetId);

	scrollViewBegin(id, hasPendingHeight ? ctx->widget.nextHeight * scale : widgetHeight, scrollOffset, Point(0, 0), ScrollViewFlags::NoHorizontalScroll);

	// rows are positioned manually, so a pending same line group left by the caller
	// must not shift the in place rename input placed with widgetSetPosition
	ctx->sameLine.wasEnabled = false;
	ctx->sameLine.maxHeight = 0;
	ctx->sameLine.lastLineWidth = 0;

	Rect viewRect = ctx->scrollViewState[ctx->id].rect;
	Point contentStart = widgetGetPosition();
	f32 viewHeight = layoutGetSize().y;

	// rows start at the content origin inside the scroll view border/padding,
	// not at the outer scroll view rect, otherwise the left gutter gets clipped
	f32 contentWidth = fmaxf(viewRect.right() - contentStart.x, 0.0f);

	result.contentRect = Rect(contentStart.x, contentStart.y, contentWidth, viewHeight);

	// rows outside the viewport are skipped, the row at index i starts at
	// contentStart.y + i * rowHeight, the content start already includes the scroll
	f32 scrollY = fmaxf(scrollOffset.y, 0.0f);
	u32 firstRow = itemCount > 0 ? (u32)fmaxf(0.0f, floorf(scrollY / rowHeightPixels)) : 0;
	u32 lastRow = (u32)std::min((f32)itemCount, ceilf((scrollY + viewHeight) / rowHeightPixels) + 1.0f);

	if (firstRow > itemCount)
		firstRow = itemCount;

	if (lastRow < firstRow)
		lastRow = firstRow;

	result.firstVisible = (i32)firstRow;
	result.lastVisible = lastRow > firstRow ? (i32)(lastRow - 1) : -1;

	Color hoverColor = themeGetUserWidgetElementParameterColor(ctx->theme, "sceneTreeRow", "default", "hoverColor", Color::transparent);
	Color selectedColor = themeGetUserWidgetElementParameterColor(ctx->theme, "sceneTreeRow", "default", "selectedColor", Color::fromU8(38, 118, 185));
	auto& linkElem = ctx->theme->getElement(WidgetElementId::LinkBody);
	Color dropIndicatorColor = themeGetUserWidgetElementParameterColor(ctx->theme, "sceneTreeRow", "default", "dropIndicatorColor", linkElem.normalState().textColor);
	auto& bodyElem = ctx->theme->getElement(WidgetElementId::SelectableBody);
	Color normalTextColor = tintApply(bodyElem.normalState().textColor, TintColorType::Text);
	Color disabledTextColor = tintApply(bodyElem.disabledState().textColor, TintColorType::Text);
	auto& collapsedArrowState = ctx->theme->getElement(WidgetElementId::TreeNodeCollapsedArrow).normalState();
	auto& expandedArrowState = ctx->theme->getElement(WidgetElementId::TreeNodeExpandedArrow).normalState();

	// keep the selected label readable on the selection color
	f32 selectedLuma = selectedColor.r * 0.299f + selectedColor.g * 0.587f + selectedColor.b * 0.114f;
	Color selectedTextColor = selectedLuma > 0.6f ? Color::black : Color::white;

	bool activeLayer = layerIsActive();
	// use the raw hover flag instead of windowIsMouseOver, which only works
	// inside dock windows, the hierarchy is also used in plain layouts
	bool mouseOverWindow = ctx->hoveringThisWindow;
	const Point mouse = ctx->mousePosition;
	const InputEvent& ev = ctx->event;
	bool mouseDownLeft = ev.type == InputEvent::Type::MouseDown && ev.mouse.button == MouseButton::Left;
	bool mouseUpLeft = ev.type == InputEvent::Type::MouseUp && ev.mouse.button == MouseButton::Left;
	bool mouseUpRight = ev.type == InputEvent::Type::MouseUp && ev.mouse.button == MouseButton::Right;
	bool mouseDownRight = ev.type == InputEvent::Type::MouseDown && ev.mouse.button == MouseButton::Right;

	// regenerate the drop target every frame while dragging, if the pointer is not
	// over a row the target stays empty and a release drops nothing
	if (drag && drag->dragging)
	{
		drag->hoveredRow = -1;
		drag->dropMode = HierarchyDropMode::None;
	}

	if (drag && drag->draggedRow >= 0)
	{
		bool leftDownNow = HUI_SERVICES.isMouseButtonDownNow && HUI_SERVICES.isMouseButtonDownNow(MouseButton::Left);
		bool cancelDrag = widgetDisabled
			|| (ev.type == InputEvent::Type::Key && ev.key.down && ev.key.code == KeyCode::Esc);

		// a drag whose button got released somewhere else is abandoned without a move
		if (cancelDrag || (!leftDownNow && ev.type != InputEvent::Type::MouseUp))
		{
			drag->draggedRow = -1;
			drag->dragging = false;
			drag->hoveredRow = -1;
			drag->dropMode = HierarchyDropMode::None;
		}
		else if (!drag->dragging && drag->dragStartMouse.getDistance(mouse) >= 4.0f * scale)
		{
			drag->dragging = true;
		}
	}

	// keyboard navigation, up/down move the selection, left/right collapse or expand
	f32 pendingScrollY = -1.0f;

	auto hierarchyRowDisabled = [&](i32 row) -> bool
	{
		if (widgetDisabled || row < 0 || (u32)row >= itemCount)
			return true;

		HierarchyItemInfo probe;

		return !dataSource.getItem(dataSource.userData, (u32)row, probe)
			|| has(probe.flags, HierarchyItemFlags::Disabled);
	};

	// the widget owns the keys when it has the widget focus and its dock window
	// (or tab) is the focused one, otherwise the focus is clearly elsewhere
	result.focused = !widgetDisabled
		&& ctx->widget.focusedId == widgetId
		&& (!ctx->currentWindow || ctx->docking.focusedWindow == ctx->currentWindow);

	if (result.focused && activeLayer && ev.type == InputEvent::Type::Key && ev.key.down
		&& itemCount > 0 && !(rename && rename->index >= 0))
	{
		i32 currentRow = -1;

		for (u32 i = 0; i < itemCount; i++)
		{
			HierarchyItemInfo probe;

			if (dataSource.getItem(dataSource.userData, i, probe) && has(probe.flags, HierarchyItemFlags::Selected))
			{
				currentRow = (i32)i;
				break;
			}
		}

		i32 targetRow = -1;

		if (ev.key.code == KeyCode::ArrowUp)
		{
			i32 start = currentRow > 0 ? currentRow - 1 : 0;
			targetRow = -1;

			for (i32 row = start; row >= 0; row--)
			{
				if (!hierarchyRowDisabled(row))
				{
					targetRow = row;
					break;
				}
			}

			if (targetRow < 0 && currentRow <= 0)
			{
				for (u32 row = 0; row < itemCount; row++)
				{
					if (!hierarchyRowDisabled((i32)row))
					{
						targetRow = (i32)row;
						break;
					}
				}
			}

			result.keyFocusRow = targetRow;
		}
		else if (ev.key.code == KeyCode::ArrowDown)
		{
			i32 start = currentRow < 0 ? (i32)firstRow : (i32)std::min((u32)currentRow + 1, itemCount - 1);
			targetRow = -1;

			for (i32 row = start; row < (i32)itemCount; row++)
			{
				if (!hierarchyRowDisabled(row))
				{
					targetRow = row;
					break;
				}
			}

			result.keyFocusRow = targetRow;
		}
		else if (ev.key.code == KeyCode::PgUp || ev.key.code == KeyCode::PgDown)
		{
			i32 pageRows = (i32)fmaxf(1.0f, floorf(viewHeight / rowHeightPixels));
			i32 candidate = -1;

			if (currentRow < 0)
				candidate = ev.key.code == KeyCode::PgDown ? (i32)firstRow : 0;
			else if (ev.key.code == KeyCode::PgUp)
				candidate = (i32)std::max(currentRow - pageRows, 0);
			else
				candidate = (i32)std::min((u32)(currentRow + pageRows), itemCount - 1);

			targetRow = -1;

			if (ev.key.code == KeyCode::PgUp)
			{
				for (i32 row = candidate; row >= 0; row--)
				{
					if (!hierarchyRowDisabled(row))
					{
						targetRow = row;
						break;
					}
				}
			}
			else
			{
				for (i32 row = candidate; row < (i32)itemCount; row++)
				{
					if (!hierarchyRowDisabled(row))
					{
						targetRow = row;
						break;
					}
				}
			}

			result.keyFocusRow = targetRow;
		}
		else if (ev.key.code == KeyCode::F2)
		{
			i32 row = currentRow;

			// fall back to the row under the mouse when nothing is selected
			if (row < 0)
			{
				f32 rel = mouse.y - contentStart.y;

				if (rel >= 0.0f)
					row = (i32)std::min((u32)floorf(rel / rowHeightPixels), itemCount - 1);
			}

			if (row >= 0 && !hierarchyRowDisabled(row))
				result.keyRenameRow = row;
		}
		else if (currentRow >= 0)
		{
			HierarchyItemInfo probe;
			bool valid = dataSource.getItem(dataSource.userData, (u32)currentRow, probe);

			if (valid
				&& !has(probe.flags, HierarchyItemFlags::Disabled)
				&& ev.key.code == KeyCode::ArrowLeft
				&& has(probe.flags, HierarchyItemFlags::HasChildren)
				&& has(probe.flags, HierarchyItemFlags::Expanded))
			{
				result.keyCollapseRow = currentRow;
			}
			else if (valid
				&& !has(probe.flags, HierarchyItemFlags::Disabled)
				&& ev.key.code == KeyCode::ArrowRight
				&& has(probe.flags, HierarchyItemFlags::HasChildren)
				&& !has(probe.flags, HierarchyItemFlags::Expanded))
			{
				result.keyExpandRow = currentRow;
			}
		}

		// keep the newly focused row inside the viewport
		if (targetRow >= 0)
		{
			f32 targetTop = (f32)targetRow * rowHeightPixels;
			f32 visibleTop = fmaxf(scrollOffset.y, 0.0f);

			if (targetTop < visibleTop)
				pendingScrollY = targetTop;
			else if (targetTop + rowHeightPixels > visibleTop + viewHeight)
				pendingScrollY = targetTop + rowHeightPixels - viewHeight;
		}

		if (result.keyFocusRow >= 0 || result.keyCollapseRow >= 0 || result.keyExpandRow >= 0 || result.keyRenameRow >= 0)
			inputEventCancel();
	}

	auto drawIcon = [&](HImage imageHandle, const Rect& rect, bool dimmed)
	{
		if (!imageHandle)
			return;

		ctx->renderer.cmdSetColor(dimmed ? Color(1, 1, 1, 0.55f) : Color::white);
		ctx->renderer.cmdDrawImage((Image*)imageHandle, rect);
	};

	// when the rename input ends with enter or esc it clears the focus, give it
	// back to the hierarchy so the keyboard navigation keeps working
	bool takeBackFocus = false;

	for (u32 i = firstRow; i < lastRow; i++)
	{
		HierarchyItemInfo item;

		if (!dataSource.getItem(dataSource.userData, i, item) || !item.label)
			continue;

		f32 rowTop = contentStart.y + (f32)i * rowHeightPixels;
		Rect rowRect(contentStart.x, rowTop, contentWidth, rowHeightPixels);

		bool rowHovered = activeLayer && mouseOverWindow && rowRect.contains(mouse);
		bool disabled = widgetDisabled || has(item.flags, HierarchyItemFlags::Disabled);
		bool selected = has(item.flags, HierarchyItemFlags::Selected);
		bool hasChildren = has(item.flags, HierarchyItemFlags::HasChildren);
		bool expanded = has(item.flags, HierarchyItemFlags::Expanded);
		bool renaming = rename && rename->index == (i32)i && rename->text && rename->textSize > 0;

		if (rowHovered)
			result.hovered = (i32)i;

		// while dragging, decide how the row under the cursor would receive the drop
		if (drag && drag->dragging && rowHovered && !disabled && drag->draggedRow != (i32)i)
		{
			f32 relY = rowRect.height > 0.0f ? (mouse.y - rowRect.y) / rowRect.height : 0.5f;

			drag->hoveredRow = (i32)i;
			drag->dropMode = relY < 0.25f
				? HierarchyDropMode::Before
				: (relY > 0.75f ? HierarchyDropMode::After : HierarchyDropMode::Into);

			// the indicator is an indented line, matching the before/after/into target
			f32 lineX0 = rowRect.x + gutterWidth + (f32)item.depth * indentWidth;
			f32 lineX1 = rowRect.right() - 4.0f * scale;
			f32 lineY = drag->dropMode == HierarchyDropMode::Before
				? rowRect.y + 1.0f
				: (drag->dropMode == HierarchyDropMode::After ? rowRect.bottom() - 1.0f : rowRect.bottom() - 2.0f);

			if (drag->dropMode == HierarchyDropMode::Into)
				lineX0 += iconSize;

			drag->indicatorRect = Rect(lineX0, lineY, fmaxf(lineX1 - lineX0, 0.0f), 2.0f * scale);
		}

		// whole row highlight, selection takes priority over hover
		if (!disabled && (selected || rowHovered))
		{
			ctx->renderer.cmdSetColor(selected ? selectedColor : hoverColor);
			ctx->renderer.cmdDrawFilledRectangle(rowRect);
		}

		f32 iconY = rowTop + iconTopOffset;
		f32 x = rowRect.x;

		// left gutter icons, hidden ones appear while the row is hovered
		u32 leftIconCount = std::min(item.leftIconCount, std::min(dataSource.leftIconCount, (u32)hierarchyMaxLeftIcons));
		Rect leftIconRects[hierarchyMaxLeftIcons];
		bool leftIconShown[hierarchyMaxLeftIcons];

		for (u32 j = 0; j < leftIconCount; j++)
		{
			const HierarchyLeftIcon& leftIcon = item.leftIcons[j];

			leftIconRects[j] = Rect(x, iconY, iconSize, iconSize);
			leftIconShown[j] = leftIcon.image != 0 && (leftIcon.visible || rowHovered);

			if (leftIconShown[j])
			{
				// dimmed flags become fully visible while the pointer is over the icon
				bool iconHovered = rowHovered && leftIconRects[j].contains(mouse);

				drawIcon(leftIcon.image, leftIconRects[j], leftIcon.dimmed && !iconHovered);
			}

			x += iconSize;
		}

		x = rowRect.x + gutterWidth + (f32)item.depth * indentWidth;

		Rect arrowRect(x, iconY, iconSize, iconSize);

		if (hasChildren)
		{
			auto& arrowState = expanded ? expandedArrowState : collapsedArrowState;
			drawIcon(arrowState.image, arrowRect, false);
		}

		x += iconSize;

		Rect objectIconRect(x, iconY, iconSize, iconSize);

		if (item.icon)
			drawIcon(item.icon, objectIconRect, false);

		if (item.iconOverlay)
			drawIcon(item.iconOverlay, objectIconRect, false);

		x += iconSize + gap;

		f32 labelWidth = fnt ? fnt->computeTextSize(item.label).width : 0.0f;
		Rect labelRect(x, rowTop, fmaxf(rowRect.right() - x, 0.0f), rowHeightPixels);

		if (renaming)
		{
			if (rename->started)
			{
				textInputStartEdit(id);
				rename->started = false;
			}

			// esc aborts the rename and keeps the original name
			if (ev.type == InputEvent::Type::Key && ev.key.down && ev.key.code == KeyCode::Esc)
				rename->cancelled = true;

			widgetPushPosition();
			widgetSetPosition({ labelRect.x, rowTop });
			widgetSetNextHeight(rowHeightPixels / scale);
			widgetSetNextWidth(fmaxf(labelRect.width / scale, 10.0f));
			textInput(id, rename->text, rename->textSize, TextInputFlags::AutoSelectAll, nullptr, 0, false, "*", &normalTextColor);

			if (widgetIsFocused() && !widgetIsChangeEnded())
			{
				rename->hadFocus = true;
			}
			else
			{
				if (rename->hadFocus)
					rename->finished = true;

				// enter or esc cleared the focus, a click elsewhere moved it to another widget
				if (ctx->widget.focusedId == 0)
					takeBackFocus = true;
			}

			widgetPopPosition();
		}
		else
		{
			// a custom color from the data source always wins, even over the selection color
			Color labelColor = selected ? selectedTextColor : (disabled ? disabledTextColor : normalTextColor);

			if (item.textColor.a > 0.0f)
				labelColor = item.textColor;

			if (fnt)
			{
				ctx->renderer.cmdSetFont(fnt);
				ctx->renderer.cmdSetColor(labelColor);
				ctx->renderer.cmdDrawTextInBox(item.label, labelRect, HAlignType::Left, VAlignType::Center, true, true);
			}
		}

		// trailing buttons drawn after the label text
		Rect buttonRects[hierarchyMaxRowButtons];
		u32 buttonCount = std::min(item.buttonCount, hierarchyMaxRowButtons);
		f32 buttonX = x + labelWidth + gap * 2.0f;

		for (u32 b = 0; b < buttonCount; b++)
		{
			buttonRects[b] = Rect(buttonX, iconY, iconSize, iconSize);

			if (item.buttons[b].image)
				drawIcon(item.buttons[b].image, buttonRects[b], false);

			buttonX += iconSize;
		}

		Rect endIconRect(rowRect.right() - iconSize - gap, iconY, iconSize, iconSize);

		if (item.endIcon)
			drawIcon(item.endIcon, endIconRect, false);

		// interactions, in visual priority order, skipping the arrow press that
		// already cancelled the event for this frame
		if (!rowHovered || disabled || renaming)
			continue;

		i32 hitLeftIcon = -1;

		for (u32 j = 0; j < leftIconCount; j++)
		{
			if (leftIconShown[j] && leftIconRects[j].contains(mouse))
			{
				hitLeftIcon = (i32)j;
				break;
			}
		}

		i32 hitButton = -1;

		for (u32 b = 0; b < buttonCount; b++)
		{
			if (item.buttons[b].image && buttonRects[b].contains(mouse))
			{
				hitButton = (i32)b;
				break;
			}
		}

		u64 pressedElement = ctx->hierarchyPressedElements[widgetId];

		if (hitLeftIcon >= 0)
		{
			u64 elementKey = ((u64)i << 32) | (u64)hitLeftIcon;

			if (mouseDownLeft)
			{
				ctx->widget.focusedId = widgetId;
				ctx->focusChanged = true;
				ctx->hierarchyPressedElements[widgetId] = elementKey;
			}
			else if (mouseUpLeft && pressedElement == elementKey)
			{
				result.leftIconClicked = (i32)i;
				result.leftIconIndex = (u32)hitLeftIcon;
			}
		}
		else if (hasChildren && mouseDownLeft && arrowRect.contains(mouse))
		{
			ctx->widget.focusedId = widgetId;
			ctx->focusChanged = true;
			result.arrowClicked = (i32)i;
			inputEventCancel();
		}
		else if (hitButton >= 0)
		{
			u64 elementKey = ((u64)i << 32) | (1ull << 63) | (u64)hitButton;

			if (mouseDownLeft)
			{
				ctx->widget.focusedId = widgetId;
				ctx->focusChanged = true;
				ctx->hierarchyPressedElements[widgetId] = elementKey;
			}
			else if (mouseUpLeft && pressedElement == elementKey)
			{
				result.buttonClicked = (i32)i;
				result.buttonIndex = (u32)hitButton;
			}
		}
		else if (item.endIcon && endIconRect.contains(mouse))
		{
			u64 elementKey = ((u64)i << 32) | (1ull << 62);

			if (mouseDownLeft)
			{
				ctx->widget.focusedId = widgetId;
				ctx->focusChanged = true;
				ctx->hierarchyPressedElements[widgetId] = elementKey;
			}
			else if (mouseUpLeft && pressedElement == elementKey)
			{
				result.endIconClicked = (i32)i;
			}
		}
		else if (mouseDownLeft)
		{
			ctx->hierarchyPressedElements[widgetId] = ((u64)i << 32) | (1ull << 61);
			result.pressed = (i32)i;
			result.pressedOnLabel = mouse.x >= labelRect.x;

			// a row press gives the hierarchy the keyboard focus
			ctx->widget.focusedId = widgetId;
			ctx->focusChanged = true;

			// a double click is reported on the second press, a small mouse movement
			// during the click would otherwise turn it into a drag before the release
			if (ev.mouse.clickCount >= 2)
			{
				result.doubleClicked = (i32)i;
				result.doubleClickedOnLabel = result.pressedOnLabel;
			}
			else if (drag && result.pressedOnLabel)
			{
				// a single label press starts tracking a possible reorder drag
				drag->draggedRow = (i32)i;
				drag->dragStartMouse = mouse;
				drag->dragging = false;
				drag->hoveredRow = -1;
				drag->dropMode = HierarchyDropMode::None;
			}
		}
		else if (mouseDownRight)
		{
			ctx->hierarchyPressedElements[widgetId] = ((u64)i << 32) | (1ull << 60);
		}
		else if (mouseUpLeft
			&& !(drag && drag->dragging)
			&& (!ctx->widget.captureId || ctx->widget.captureId == widgetId)
			&& pressedElement == (((u64)i << 32) | (1ull << 61)))
		{
			result.clicked = (i32)i;
		}
		else if (mouseUpRight
			&& !(drag && drag->dragging)
			&& (!ctx->widget.captureId || ctx->widget.captureId == widgetId)
			&& pressedElement == (((u64)i << 32) | (1ull << 60)))
		{
			result.rightClicked = (i32)i;
		}
	}

	// a mouse release ends the pressed element tracking of this widget
	if (ev.type == InputEvent::Type::MouseUp || ev.type == InputEvent::Type::WindowLostFocus)
		ctx->hierarchyPressedElements.erase(widgetId);

	// draw the drop indicator of an active drag
	if (drag && drag->dragging && drag->hoveredRow >= 0 && drag->dropMode != HierarchyDropMode::None)
	{
		LineStyle previousLineStyle = ctx->renderer.currentLineStyle;
		ctx->renderer.cmdSetLineStyle(LineStyle(dropIndicatorColor, 2.0f * scale));
		ctx->renderer.cmdDrawLine(
			{ drag->indicatorRect.x, drag->indicatorRect.y },
			{ drag->indicatorRect.right(), drag->indicatorRect.y });
		ctx->renderer.cmdSetLineStyle(previousLineStyle);
	}

	// report the drop and reset the drag, clicks are suppressed while dragging so a
	// drop never also reads as a row click
	if (drag && drag->draggedRow >= 0 && mouseUpLeft)
	{
		if (drag->dragging && drag->hoveredRow >= 0 && drag->dropMode != HierarchyDropMode::None)
		{
			result.move.moved = true;
			result.move.fromRow = drag->draggedRow;
			result.move.toRow = drag->hoveredRow;
			result.move.mode = drag->dropMode;
		}

		drag->draggedRow = -1;
		drag->dragging = false;
		drag->hoveredRow = -1;
		drag->dropMode = HierarchyDropMode::None;
	}

	// report the full virtual height so the scrollbar covers every row
	widgetSetPosition({ contentStart.x, contentStart.y + (f32)itemCount * rowHeightPixels });

	// enter or esc finished the rename and cleared the focus, return it to the hierarchy
	if (takeBackFocus)
	{
		ctx->widget.focusedId = widgetId;
		ctx->focusChanged = true;
	}

	scrollOffset = scrollViewEnd();

	// apply a pending keyboard scroll after the scroll view clamped its own offset
	if (pendingScrollY >= 0.0f)
		scrollOffset.y = fmaxf(pendingScrollY, 0.0f);

	idPop();
	paddingPop(PaddingType::ScrollView);
	paddingPop(PaddingType::Layout);

	// the widget state is restored so the caller's layout state survives, but the
	// focus taken by the in place rename input during this frame must be kept,
	// otherwise the input loses focus at the end of the very frame it started
	WidgetId focusedId = ctx->widget.focusedId;
	bool focused = ctx->widget.focused;

	ctx->id = widgetId;
	ctx->widget = savedWidgetState;
	ctx->widget.hasNextWidth = false;
	ctx->widget.hasCustomWidth = false;
	ctx->widget.hasNextHeight = false;
	ctx->widget.nextDisabled = false;
	ctx->widget.focusedId = focusedId;
	ctx->widget.focused = focused;

	return result;
}

}
