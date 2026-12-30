#include <algorithm>
#include "context.h"
#include "theme.h"
#include "font.h"
#include "util.h"

namespace hui
{
bool dropdown(const char* id, i32& selectedIndex, const char** items, u32 itemCount, u32 maxVisibleDropDownItems, const char* indeterminateStr)
{
	if (itemCount > 0 && !items)
		return false;

	auto& bodyElem = ctx->theme->getElement(WidgetElementId::DropdownBody);
	auto& arrowBoxElem = ctx->theme->getElement(WidgetElementId::DropdownArrowBox);
	auto& arrowElem = ctx->theme->getElement(WidgetElementId::DropdownArrow);
	auto& padding = widgetGetPadding();
	Font* useFont = fontGetCurrent(bodyElem.normalState().font);

	ctx->id = genId(id);

	if (ctx->dropdown.lastUsedFrame != 0 && ctx->dropdown.lastUsedFrame + 1 < ctx->frameCount)
	{
		ctx->dropdown.active = false;
		ctx->dropdown.id = 0;
		ctx->dropdown.lastUsedFrame = 0;
	}

	if (ctx->dropdown.active && ctx->dropdown.id == ctx->id)
		ctx->dropdown.lastUsedFrame = ctx->frameCount;

	if (ctx->sameLine.enabled && !ctx->widget.hasNextWidth)
	{
		f32 maxTextWidth = 0.0f;

		if (useFont)
		{
			for (u32 i = 0; i < itemCount; ++i)
			{
				if (items && items[i])
					maxTextWidth = std::max(maxTextWidth, useFont->computeTextSize(items[i]).width);
			}

			if ((selectedIndex < 0 || selectedIndex >= (i32)itemCount) && indeterminateStr)
				maxTextWidth = std::max(maxTextWidth, useFont->computeTextSize(indeterminateStr).width);
		}

		auto& listBodyElem = ctx->theme->getElement(WidgetElementId::DropdownListBody);
		auto& selectableElem = ctx->theme->getElement(WidgetElementId::SelectableBody);
		f32 listPaddingX = listBodyElem.currentStyle ? listBodyElem.currentStyle->getParameter("paddingX", 0.0f) : 0.0f;
		f32 bodyChrome = bodyElem.normalState().border * 2.0f + padding.x + arrowBoxElem.normalState().width;
		f32 listChrome = (listBodyElem.normalState().border + selectableElem.normalState().border) * 2.0f + listPaddingX * 2.0f;
		f32 customWidth = maxTextWidth / ctx->scale + std::max(bodyChrome, listChrome);
		f32 consumedX = ctx->position.x - ctx->sameLine.currentPosition.x;

		if (!ctx->sameLine.wasEnabled)
			consumedX += ctx->sameLine.lastLineWidth + ctx->sameLine.nextSpacing * ctx->scale;

		f32 maxWidth = std::max(ctx->layout.width - consumedX, 0.0f) / ctx->scale;

		ctx->widget.customWidth = std::min(std::max(80.0f, customWidth), maxWidth);
		ctx->widget.hasCustomWidth = true;
	}

	if (!ctx->widget.hasNextFocusable)
		widgetSetNextFocusable(true);

	addWidget(std::max(bodyElem.normalState().height,
		useFont ? useFont->getMetrics().height / ctx->scale : 0.0f));
	buttonBehavior(false, ctx->widget.focusable);

	if (ctx->dropdown.active && ctx->widget.captureId == ctx->id)
	{
		// the open popup closes itself as an outside click, so don't let the
		// body capture the press, otherwise the mouse release would re-open it
		ctx->widget.captureId = 0;
	}

	auto bodyElemState = &bodyElem.normalState();
	auto arrowBoxElemState = &arrowBoxElem.normalState();
	auto arrowElemState = &arrowElem.normalState();

	if (ctx->widget.disabled)
	{
		bodyElemState = &bodyElem.getState(WidgetStateType::Disabled);
		arrowBoxElemState = &arrowBoxElem.getState(WidgetStateType::Disabled);
		arrowElemState = &arrowElem.getState(WidgetStateType::Disabled);
	}
	else if (ctx->widget.pressed)
	{
		bodyElemState = &bodyElem.getState(WidgetStateType::Pressed);
		arrowBoxElemState = &arrowBoxElem.getState(WidgetStateType::Pressed);
		arrowElemState = &arrowElem.getState(WidgetStateType::Pressed);
	}
	else if (ctx->widget.focused)
	{
		bodyElemState = &bodyElem.getState(WidgetStateType::Focused);
		arrowBoxElemState = &arrowBoxElem.getState(WidgetStateType::Focused);
		arrowElemState = &arrowElem.getState(WidgetStateType::Focused);
	}
	else if (ctx->widget.hovered)
	{
		bodyElemState = &bodyElem.getState(WidgetStateType::Hovered);
		arrowBoxElemState = &arrowBoxElem.getState(WidgetStateType::Hovered);
		arrowElemState = &arrowElem.getState(WidgetStateType::Hovered);
	}

	// calculate arrow box rect (right side of dropdown)
	f32 arrowBoxWidth = arrowBoxElemState->width * ctx->scale;
	Rect arrowBoxRect = {
		ctx->widget.rect.right() - arrowBoxWidth,
		ctx->widget.rect.y,
		arrowBoxWidth,
		ctx->widget.rect.height
	};

	// calculate body rect (left portion, excluding arrow box)
	Rect bodyRect = {
		ctx->widget.rect.x,
		ctx->widget.rect.y,
		ctx->widget.rect.width - arrowBoxWidth,
		ctx->widget.rect.height
	};

	// draw body background
	ctx->renderer.cmdSetColor(tintApply(bodyElemState->color, TintColorType::Body));
	ctx->renderer.cmdDrawImageBordered(bodyElemState->image, bodyElemState->border, bodyRect, ctx->scale);

	// draw arrow box background
	ctx->renderer.cmdSetColor(tintApply(arrowBoxElemState->color, TintColorType::Body));
	ctx->renderer.cmdDrawImageBordered(arrowBoxElemState->image, arrowBoxElemState->border, arrowBoxRect, ctx->scale);

	// draw arrow image centered in arrow box
	if (arrowElemState->image)
	{
		ctx->renderer.cmdSetColor(tintApply(arrowElemState->color, TintColorType::Body));
		auto arrowY = arrowBoxRect.y + arrowBoxRect.height / 2.0f - (arrowElemState->image->height / 2.0f) * ctx->scale;
		auto arrowX = arrowBoxRect.x + arrowBoxRect.width / 2.0f - (arrowElemState->image->width / 2.0f) * ctx->scale;

		ctx->renderer.cmdDrawImage(arrowElemState->image,
			{
				arrowX,
				arrowY,
				arrowElemState->image->width * ctx->scale,
				arrowElemState->image->height * ctx->scale
			});
	}

	const char* selectedItemText = nullptr;

	if (selectedIndex >= 0 && selectedIndex < itemCount)
	{
		selectedItemText = items[selectedIndex];
	}

	// add the border of the body element
	Rect textRect = {
		bodyRect.x + bodyElemState->border * ctx->scale + padding.x * ctx->scale,
		bodyRect.y,
		bodyRect.width - (bodyElemState->border * 2.0f + padding.x) * ctx->scale,
		bodyRect.height
	};

	const auto& popupPos = ctx->widget.rect.bottomLeft();

	if (selectedItemText && useFont)
	{
		ctx->renderer.cmdSetColor(tintApply(bodyElemState->textColor, TintColorType::Text));
		ctx->renderer.cmdSetFont(useFont);
		ctx->renderer.cmdDrawTextInBox(
			selectedItemText,
			textRect,
			HAlignType::Left,
			VAlignType::Center, true);
	}
	else if (indeterminateStr && useFont)
	{
		// use the text input's default/hint text style so the indeterminate
		// text reads as a hint rather than a real selection
		auto& indeterminateTextElem = ctx->theme->getElement(WidgetElementId::TextInputDefaultText);
		auto& indeterminateState = ctx->widget.disabled
			? indeterminateTextElem.getState(WidgetStateType::Disabled)
			: indeterminateTextElem.normalState();

		ctx->renderer.cmdSetColor(tintApply(indeterminateState.textColor, TintColorType::Text));
		ctx->renderer.cmdSetFont(useFont);
		ctx->renderer.cmdDrawTextInBox(
			indeterminateStr,
			textRect,
			HAlignType::Left,
			VAlignType::Center, true);
	}

	if (ctx->widget.focusable)
		widgetSetFocusable();

	auto& selectableElem = ctx->theme->getElement(WidgetElementId::SelectableBody);
	auto& selectableBodyState = selectableElem.normalState();
	Font* selectableFont = fontGetCurrent(selectableBodyState.font);

	if (!selectableFont)
		selectableFont = (Font*)hui::themeFontGetFromTheme(ctx->theme, "normal");

	if (!selectableFont && !ctx->theme->fonts.empty())
		selectableFont = &ctx->theme->fonts[0]->font;

	f32 selectableRowHeightPx = 0.0f;

	if (ctx->settings.lineHeight > 0.0f)
		selectableRowHeightPx = ctx->settings.lineHeight * ctx->scale;
	else
	{
		selectableRowHeightPx = (std::max(selectableBodyState.height,
			selectableFont ? selectableFont->getMetrics().height / ctx->scale : 16.0f)
			+ padding.y * 2.0f) * ctx->scale;
	}

	if (ctx->widget.disabled && ctx->dropdown.active && ctx->dropdown.id == ctx->id)
	{
		ctx->dropdown.active = false;
		ctx->dropdown.id = 0;
		ctx->dropdown.lastUsedFrame = 0;
	}

	if (ctx->widget.clicked)
	{
		ctx->dropdown.active = !ctx->dropdown.active;
		ctx->dropDownScrollViewPos = (f32)std::max(selectedIndex, 0) * selectableRowHeightPx;

		if (ctx->dropdown.active)
		{
			ctx->dropdown.id = ctx->id;
			ctx->dropdown.lastUsedFrame = ctx->frameCount;
		}
		else
		{
			ctx->dropdown.id = 0;
			ctx->dropdown.lastUsedFrame = 0;
		}
	}

	bool selectedNewItem = false;
	bool itemClicked = false;
	bool changeEnded = false;

	if (ctx->dropdown.active && ctx->id == ctx->dropdown.id)
	{
		WidgetId dropdownId = ctx->id;

		idPush(dropdownId);
		popupBegin("popup", ctx->widget.rect.width,
			PopupFlags::CustomPosition | PopupFlags::NoScale,
			popupPos,
			WidgetElementId::DropdownListBody);

		spacingPush(0);
		paddingPush(PaddingType::ScrollView, Point());

		if (maxVisibleDropDownItems < itemCount)
		{
			// scroll view doesn't scale height by default, so scale it to match the selectable rows
			f32 scrollViewHeight = std::min(itemCount, maxVisibleDropDownItems) * selectableRowHeightPx;

			if (ctx->settings.scaleScrollViewHeight)
				scrollViewHeight /= ctx->scale;

			scrollViewBegin("dropDownScrollView", scrollViewHeight, ctx->dropDownScrollViewPos.y, 0.0f, ScrollViewFlags::NoBorder);
		}

		// we don't want tinting for items, just the dropdown is tinted
		tintPush(Color::white);

		for (u32 i = 0; i < itemCount; i++)
		{
			auto selectedFlag = i == selectedIndex ? SelectableFlags::Selected : SelectableFlags::Normal;

			if (selectable(items[i], selectedFlag))
			{
				itemClicked = true;

				if ((i32)i != selectedIndex)
				{
					selectedIndex = i;
					selectedNewItem = true;
					changeEnded = true;
				}
			}
		}

		tintPop();

		if (maxVisibleDropDownItems < itemCount)
			ctx->dropDownScrollViewPos = scrollViewEnd();

		spacingPop();
		paddingPop(PaddingType::ScrollView);

		if (selectedNewItem || itemClicked || popupMustClose())
		{
			popupClose();
			ctx->dropdown.active = false;
			ctx->dropdown.id = 0;
			ctx->dropdown.lastUsedFrame = 0;
		}

		popupEnd();
		idPop();
	}

	ctx->widget.changeEnded = changeEnded;

	return selectedNewItem;
}

}