#include <algorithm>
#include <unordered_map>
#include "context.h"
#include "theme.h"
#include "font.h"
#include "util.h"
#include "horus.h"

namespace hui
{
bool list(const char* id, bool* selectedItems, ListSelectionMode selectionType, const char** items, u32 itemCount, f32 height, u32 dragDropUserType)
{
	if ((itemCount > 0 && !items) || !selectedItems)
		return false;

	// determine item height for scroll view calculation
	auto& bodyElem = ctx->theme->getElement(WidgetElementId::SelectableBody);
	auto& bodyElemState = bodyElem.normalState();
	Font* fnt = bodyElemState.font;
	if (!fnt)
	{
		fnt = (Font*)hui::themeFontGetFromTheme(ctx->theme, "normal");
		if (!fnt && !ctx->theme->fonts.empty())
			fnt = &ctx->theme->fonts[0]->font;
	}
	f32 itemHeight = ctx->settings.lineHeight > 0
		? ctx->settings.lineHeight * ctx->scale
		: (fmaxf(bodyElemState.height, fnt ? fnt->getMetrics().height / ctx->scale : 16.0f)
			+ widgetGetPadding().y * 2.0f) * ctx->scale;

	f32 totalHeight = itemHeight * itemCount;
	Point scrollOffset;

	WidgetId listId = genId(id);
		
	ctx->id = listId;

	auto iter = ctx->scrollViewState.find(listId);
	
	if (iter != ctx->scrollViewState.end())
		scrollOffset = iter->second.scrollOffset;

	// use specific height if set, otherwise fill available space or use default
	f32 widgetHeight = height;

	if (height <= 0)
	{
		widgetHeight = 200; // default fallback
	}

	// scroll view doesn't scale height by default, so scale it to match the item rows
	widgetHeight *= ctx->scale;

	if (ctx->settings.scaleScrollViewHeight)
		widgetHeight /= ctx->scale;

	paddingPush(PaddingType::Layout, Point(0, 0));
	paddingPush(PaddingType::ScrollView, Point(0, 0));
	idPush(listId);
	scrollViewBegin("listScrollView", widgetHeight, scrollOffset.y, totalHeight, ScrollViewFlags::NoHorizontalScroll);

	Rect listRect = ctx->scrollViewState[ctx->id].rect;
	bool listDisabled = ctx->scrollViewState[ctx->id].disabled;

	// lists get their own body, distinct from the scroll view/window background
	auto& listBodyElem = ctx->theme->getElement(WidgetElementId::DropdownListBody);
	auto& listBodyState = listDisabled ? listBodyElem.disabledState() : listBodyElem.normalState();

	ctx->renderer.cmdSetColor(tintApply(listBodyState.color, TintColorType::Body));
	ctx->renderer.cmdDrawImageBordered(listBodyState.image, listBodyState.border, listRect, ctx->scale);

	bool changed = false;

	// ensure anchor state exists
	if (ctx->listAnchors.find(listId) == ctx->listAnchors.end())
		ctx->listAnchors[listId] = -1;

	i32& anchor = ctx->listAnchors[listId];

	if (anchor < 0 || anchor >= (i32)itemCount)
		anchor = -1;

	if (ctx->isActiveLayer() && !listDisabled
		&& ctx->event.type == InputEvent::Type::Key && ctx->event.key.down
		&& (ctx->event.key.code == KeyCode::Esc
			|| (selectionType == ListSelectionMode::Multiple
				&& ctx->event.key.code == KeyCode::A
				&& has(ctx->event.key.modifiers, KeyModifiers::Control))))
	{
		bool hasKeyboardFocus = false;
		WidgetId savedId = ctx->id;
		std::string savedLabel = ctx->widgetLabel;

		for (u32 i = 0; i < itemCount; i++)
		{
			ctx->setLabelAndId(items[i]);

			if (ctx->widget.focusedId == ctx->id)
			{
				hasKeyboardFocus = true;
				break;
			}
		}

		ctx->id = savedId;
		ctx->widgetLabel = std::move(savedLabel);

		if (hasKeyboardFocus)
		{
			if (ctx->event.key.code == KeyCode::Esc)
			{
				for (u32 i = 0; i < itemCount; i++) selectedItems[i] = false;
				changed = true;
				anchor = -1;
				inputEventCancel();
			}
			else
			{
				for (u32 i = 0; i < itemCount; i++) selectedItems[i] = true;
				changed = true;
				inputEventCancel();
			}
		}
	}
	spacingPush(0.0f);
	i32 hoveredItem = -1;
	i32 pressedItem = -1;

	for (u32 i = 0; i < itemCount; i++)
	{
		bool isSelected = selectedItems[i];
		bool itemClicked = selectable(items[i], isSelected ? SelectableFlags::Selected : SelectableFlags::Normal);

		if (ctx->widget.hovered)
			hoveredItem = (i32)i;

		if (ctx->widget.pressed)
			pressedItem = (i32)i;

		if (itemClicked)
		{
			auto mods = ctx->event.type == InputEvent::Type::Key
				? ctx->event.key.modifiers
				: ctx->event.mouse.modifiers;

			if (selectionType == ListSelectionMode::Single)
			{
				if (isSelected)
				{
					selectedItems[i] = false;
					anchor = -1;
				}
				else
				{
					// unselect all others
					for (u32 j = 0; j < itemCount; j++)
						selectedItems[j] = false;

					selectedItems[i] = true;
					anchor = i;
				}

				changed = true;
			}
			else
			{
				if (has(mods, KeyModifiers::Shift) && anchor != -1)
				{
					// range selection
					// if Ctrl is NOT pressed, clear selection first
					if (!(mods & KeyModifiers::Control))
					{
						for (u32 j = 0; j < itemCount; j++) selectedItems[j] = false;
					}

					u32 start = std::min(std::min((u32)anchor, i), itemCount - 1);
					u32 end = std::min(std::max((u32)anchor, i), itemCount - 1);

					for (u32 j = start; j <= end; j++) selectedItems[j] = true;
				}
				else if (has(mods, KeyModifiers::Control))
				{
					// toggle selection for multiple
					selectedItems[i] = !selectedItems[i];
					anchor = i;
				}
				else
				{
					// normal click: Select only this
					for (u32 j = 0; j < itemCount; j++) selectedItems[j] = false;

					selectedItems[i] = true;
					anchor = i;
				}
				
				changed = true;
			}
		}
	}

	spacingPop();

	if (dragDropUserType > 0)
	{
		WidgetId savedId = ctx->id;
		ctx->id = listId;

		bool dragDropHovered = !listDisabled
			&& ctx->isActiveLayer()
			&& ctx->hoveringThisWindow
			&& listRect.contains(ctx->mousePosition);

		ctx->widget.hovered = dragDropHovered;

		bool canStartDrag = !listDisabled
			&& ctx->isActiveLayer()
			&& pressedItem >= 0;
		bool wantsToDrag = false;

		if (canStartDrag || ctx->event.type == InputEvent::Type::MouseUp)
			wantsToDrag = dragDropWantsTo();

		if (wantsToDrag && pressedItem >= 0)
			dragDropBegin(dragDropUserType, (void*)items[pressedItem]);

		if (dragDropHovered && dragDropGetObjectType() == dragDropUserType)
		{
			bool isSourceList = ctx->dragDrop.dragging && ctx->dragDrop.id == listId;

			if (!isSourceList)
			{
				bool isSelf = false;

				for (u32 j = 0; j < itemCount; j++)
				{
					if (items[j] == (const char*)dragDropGetObject()) { isSelf = true; break; }
				}

				if (!isSelf)
					dragDropAllow();
			}
		}

		ctx->id = savedId;
	}

	ctx->scrollViewState[listId].scrollOffset = scrollViewEnd();
	
	auto listState = ctx->widget;
	
	idPop();
	paddingPop(PaddingType::ScrollView);
	paddingPop(PaddingType::Layout);
	ctx->id = listId;
	ctx->widget = listState;

	return changed;
}

bool selectableInternal(const char* label, SelectableFlags stateFlags)
{
	auto& bodyElem = ctx->theme->getElement(WidgetElementId::SelectableBody);
	Font* fnt = fontGetCurrent(bodyElem.normalState().font);

	if (!fnt)
	{
		fnt = (Font*)hui::themeFontGetFromTheme(ctx->theme, "normal");
		if (!fnt && !ctx->theme->fonts.empty())
			fnt = &ctx->theme->fonts[0]->font;
	}

	ctx->setLabelAndId(label);

	if (!ctx->widget.hasNextFocusable)
		widgetSetNextFocusable(true);

	// getMetrics().height is already scaled with the theme, so keep the row single scaled
	addWidget(fmaxf(
		bodyElem.normalState().height,
		fnt ? fnt->getMetrics().height / ctx->scale : 16.0f));
	buttonBehavior(false, ctx->widget.focusable);

	auto bodyElemState = &bodyElem.normalState();

	if (ctx->widget.disabled)
		bodyElemState = &bodyElem.disabledState();
	else if (ctx->widget.hovered)
		bodyElemState = &bodyElem.getState(WidgetStateType::Hovered);
	else if (ctx->widget.pressed || ((u32)stateFlags & (u32)SelectableFlags::Selected))
		bodyElemState = &bodyElem.getState(WidgetStateType::Pressed);

	if (ctx->widget.visible)
	{
		ctx->renderer.cmdSetColor(tintApply(bodyElemState->color, TintColorType::Body));
		ctx->renderer.cmdDrawImageBordered(bodyElemState->image, bodyElemState->border, ctx->widget.rect, ctx->scale);
		ctx->renderer.cmdSetColor(tintApply(bodyElemState->textColor, TintColorType::Text));
		if (fnt)
			ctx->renderer.cmdSetFont(fnt);
		f32 borderPx = bodyElemState->border * ctx->scale;
		ctx->renderer.cmdDrawTextInBox(
			ctx->widgetLabel.c_str(),
			Rect(
				ctx->widget.rect.x + borderPx,
				ctx->widget.rect.y + borderPx,
				ctx->widget.rect.width - borderPx * 2.0f,
				ctx->widget.rect.height - borderPx * 2.0f)
			,
			HAlignType::Left,
			VAlignType::Center, true);
	}

	if (ctx->widget.focusable)
		widgetSetFocusable();

	if (fnt)
		ctx->menuItemTextWidth = fnt->computeTextSize(ctx->widgetLabel.c_str()).width + bodyElemState->border * 2.0f * ctx->scale;

	return ctx->widget.clicked;
}

bool selectable(const char* label, SelectableFlags stateFlags)
{
	return selectableInternal(label, stateFlags);
}

}
