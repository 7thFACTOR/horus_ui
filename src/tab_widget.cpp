#include "context.h"
#include "theme.h"
#include "font.h"
#include "util.h"
#include "docking.h"
#include <algorithm>

namespace hui
{
void tabGroupBegin(TabIndex selectedIndex)
{
	auto& tabGroupElemState = ctx->theme->getElement(WidgetElementId::TabGroupBody).normalState();
	f32 height = tabGroupElemState.height * ctx->scale;

	widgetPushDisabled(widgetGetDisabled());

	ctx->widget.disabled = widgetGetDisabled();
	ctx->widget.nextDisabled = false;
	ctx->widget.changeEnded = false;
	ctx->widget.hasNextWidth = false;
	ctx->widget.hasCustomWidth = false;

	// handle transition from sameLine back to normal layout
	if (!ctx->sameLine.enabled && ctx->sameLine.wasEnabled)
	{
		ctx->position.x = ctx->sameLine.currentPosition.x;
		ctx->position.y = ctx->sameLine.currentPosition.y + ctx->sameLine.maxHeight + ctx->spacing * ctx->scale;
		ctx->sameLine.wasEnabled = false;
		ctx->sameLine.maxHeight = 0;
		ctx->sameLine.lastLineWidth = 0;
	}

	if (!ctx->sameLine.enabled && !ctx->sameLine.wasEnabled)
	{
		ctx->sameLine.currentPosition = ctx->position;
		ctx->sameLine.lastLineWidth = 0;
	}

	ctx->sameLine.enabled = false;

	widgetPushPosition();
	// round position only when it gets modified, to avoid accumulation of float precision errors
	ctx->widget.rect.set(
		ctx->position.x,
		ctx->position.y,
		ctx->layout.width + ctx->settings.dockNodeSpacing, // extend so we can draw the dock spacing on right
		height);

	ctx->tabGroupWidgetRect = ctx->widget.rect;

	// tab group background
	ctx->renderer.cmdSetColor(tabGroupElemState.color);
	ctx->renderer.pushClipRect(
		{
			ctx->position.x,
			ctx->position.y,
			ctx->layout.width + ctx->settings.dockNodeSpacing, // extend so we cover the dock spacing on right
			ctx->layout.height + ctx->settings.dockNodeSpacing + 1 // extend so we can draw the dock spacing on bottom
		});

	ctx->renderer.cmdSetColor(tabGroupElemState.color);
	ctx->renderer.cmdDrawImageBordered(tabGroupElemState.image, tabGroupElemState.border, ctx->widget.rect, ctx->scale);

	if (ctx->docking.drawingWindowTabs)
	{
		// draw the vertical splitter for dock node resize
		auto& windowVerticalSplitterElemState = ctx->theme->getElement(WidgetElementId::WindowVerticalSplitter).normalState();
		ctx->renderer.cmdSetColor(windowVerticalSplitterElemState.color);
		ctx->renderer.cmdDrawImageBordered(
			windowVerticalSplitterElemState.image,
			windowVerticalSplitterElemState.border,
			{
				ctx->widget.rect.right() - ctx->settings.dockNodeSpacing,
				ctx->widget.rect.y + height,
				ctx->settings.dockNodeSpacing,
				ctx->docking.currentDockNode->rect.height - height + ctx->settings.dockNodeSpacing // add dock node spacing to cover that too
			}, ctx->scale);

		// draw the horizontal splitter for dock node resize
		auto& windowHorizontalSplitterElemState = ctx->theme->getElement(WidgetElementId::WindowHorizontalSplitter).normalState();
		ctx->renderer.cmdSetColor(windowHorizontalSplitterElemState.color);
		ctx->renderer.cmdDrawImageBordered(
			windowHorizontalSplitterElemState.image,
			windowHorizontalSplitterElemState.border,
			{
				ctx->widget.rect.x,
				ctx->widget.rect.y + ctx->docking.currentDockNode->rect.height,
				ctx->docking.currentDockNode->rect.width,
				ctx->settings.dockNodeSpacing,
			}, ctx->scale);
	}

	ctx->selectedTabIndex = selectedIndex;
	ctx->currentTabIndex = 0;
	ctx->tabGroupTabClicked = false;
}

TabIndex tabGroupEnd()
{
	auto& tabGroupElemState = ctx->theme->getElement(WidgetElementId::TabGroupBody).normalState();
	f32 height = tabGroupElemState.height * ctx->scale;

	widgetPopPosition();

	ctx->position.y += height;
	// ctx->position.y = round(ctx->position.y); (removed manual rounding)
	ctx->renderer.popClipRect();

	widgetPopDisabled();

	if (ctx->event.type == InputEvent::Type::MouseDown
		&& ctx->event.mouse.button == MouseButton::Left
		&& ctx->tabGroupTabClicked
		&& ctx->isActiveLayer()
		&& ctx->hoveringThisWindow
		&& ctx->docking.drawingWindowTabs
		&& ctx->docking.currentDockNode)
	{
		if (ctx->selectedTabIndex < ctx->docking.currentDockNode->windows.size()
			&& ctx->docking.currentDockNode->windows[ctx->selectedTabIndex])
		{
			windowSetFocus(ctx->docking.currentDockNode->windows[ctx->selectedTabIndex]->id.c_str());
		}
	}

	return ctx->selectedTabIndex;
}

f32 tabMeasureWidth(const char* label, HImage img)
{
	auto& tabActiveElem = ctx->theme->getElement(WidgetElementId::TabBodyActive);
	auto& tabElemState = tabActiveElem.normalState();
	auto& padding = widgetGetPadding();
	f32 tabPaddingX = tabActiveElem.currentStyle->getParameter("paddingX", padding.x);

	Utf32String uniStr;
	std::string display = label ? label : "";
	size_t idStart = display.find("##");

	if (idStart != std::string::npos)
		display.resize(idStart);

	ctx->settings.services.utf8To32(display.c_str(), uniStr);
	Font* tabFont = fontGetCurrent(tabElemState.font);
	FontTextSize fsize = tabFont ? tabFont->computeTextSize(uniStr) : FontTextSize();
	Image* image = (Image*)img;
	f32 imageWidth = image ? image->rect.width : 0.0f;
	f32 textAndImageWidth = fsize.width + (imageWidth * 2.0f + ctx->settings.dockTabImageTextSpacing) * ctx->scale;

	return textAndImageWidth + (tabElemState.border + tabPaddingX) * 2.0f * ctx->scale;
}

void tab(const char* label, HImage img)
{
	ctx->setLabelAndId(label);

	std::string rawLabel = label ? label : "";

	// keep explicit ##/### ids, but same-title implicit tabs need position-scoped ids
	if (rawLabel.find("##") == std::string::npos)
		ctx->id = genIdFromPosition(ctx->widgetLabel.c_str());

	ctx->widget.disabled = widgetGetDisabled();
	ctx->widget.nextDisabled = false;
	ctx->widget.changeEnded = false;
	ctx->widget.hasNextWidth = false;
	ctx->widget.hasCustomWidth = false;
	ctx->sameLine.enabled = false;

	auto& tabGroupElemState = ctx->theme->getElement(WidgetElementId::TabGroupBody).normalState();
	auto& tabActiveElem = ctx->theme->getElement(WidgetElementId::TabBodyActive);
	auto& tabInactiveElem = ctx->theme->getElement(WidgetElementId::TabBodyInactive);
	auto tabElemState = &tabActiveElem.normalState();

	if (ctx->widget.disabled)
		tabElemState = ctx->selectedTabIndex == ctx->currentTabIndex
			? &tabActiveElem.getState(WidgetStateType::Disabled)
			: &tabInactiveElem.getState(WidgetStateType::Disabled);

	auto& padding = widgetGetPadding();
	f32 tabPaddingX = tabActiveElem.currentStyle->getParameter("paddingX", padding.x);
	f32 tabPaddingY = tabActiveElem.currentStyle->getParameter("paddingY", padding.y);

	Utf32String uniStr;

	ctx->settings.services.utf8To32(ctx->widgetLabel.c_str(), uniStr);
	Font* tabFont = fontGetCurrent(tabElemState->font);
	FontTextSize fsize = tabFont ? tabFont->computeTextSize(uniStr) : FontTextSize();
	Image* image = (Image*)img;

	f32 width = 0;
	f32 imageWidth = 0;

	if (image)
	{
		imageWidth = image->rect.width;
	}

	f32 textAndImageWidth = fsize.width + (imageWidth * 2.0f /* some space after text as image width */ + ctx->settings.dockTabImageTextSpacing) * ctx->scale;
	
	width = textAndImageWidth + (tabElemState->border + tabPaddingX) * 2.0f * ctx->scale;

	f32 height = (tabElemState->height + tabPaddingY * 2.0f) * ctx->scale;

	ctx->widget.rect.set(
		ctx->position.x,
		ctx->position.y + std::max(tabGroupElemState.height * ctx->scale, height) - height,
		width,
		height);
	ctx->position.x += width;

	mouseDownOnlyButtonBehavior();

	if (ctx->widget.clicked)
	{
		ctx->selectedTabIndex = ctx->currentTabIndex;
		ctx->tabGroupTabClicked = true;
	}

	bool isActive = ctx->selectedTabIndex == ctx->currentTabIndex;
	bool isFocused = ctx->currentWindow == ctx->docking.focusedWindow;

	if (isActive)
	{
		if (ctx->widget.disabled)
			tabElemState = &tabActiveElem.getState(WidgetStateType::Disabled);
		else if (isFocused)
			tabElemState = &tabActiveElem.focusedState();
		else if (ctx->widget.hovered)
			tabElemState = &tabActiveElem.hoveredState();
		else
			tabElemState = &tabActiveElem.normalState();
	}
	else
	{
		if (ctx->widget.disabled)
			tabElemState = &tabInactiveElem.getState(WidgetStateType::Disabled);
		else if (ctx->widget.hovered)
			tabElemState = &tabInactiveElem.hoveredState();
		else
			tabElemState = &tabInactiveElem.normalState();
	}

	ctx->renderer.cmdSetColor(tabElemState->color);
	ctx->renderer.cmdDrawImageBordered(tabElemState->image, tabElemState->border, ctx->widget.rect, ctx->scale);

	// optional accent line across the top of the active tab, themes set tabAccentColor
	if (isActive && isFocused && !ctx->widget.disabled)
	{
		auto& tabGroupElem = ctx->theme->getElement(WidgetElementId::TabGroupBody);
		Color accentColor = tabGroupElem.currentStyle->getColorParameter("tabAccentColor", Color::transparent);

		if (accentColor.a > 0)
		{
			f32 accentInset = tabElemState->border * ctx->scale;
			f32 accentWidth = (std::max)(ctx->widget.rect.width - accentInset * 2.0f, 0.0f);

			if (accentWidth > 0.0f)
			{
				ctx->renderer.cmdSetColor(accentColor);
				ctx->renderer.cmdDrawFilledRectangle(
					{
						ctx->widget.rect.x + accentInset,
						ctx->widget.rect.y,
						accentWidth,
						2.0f * ctx->scale
					});
			}
		}
	}

	Rect rcTextAndImage = {
		ctx->widget.rect.x + (tabElemState->border + tabPaddingX) * ctx->scale,
		ctx->widget.rect.y,
		textAndImageWidth,
		ctx->widget.rect.height };

	if (image)
	{
		ctx->renderer.cmdSetColor(tabElemState->textColor);
		ctx->renderer.cmdDrawImageScaledAligned(image,
			rcTextAndImage, HAlignType::Left, VAlignType::Center, ctx->scale);
	}

	if (tabFont)
		ctx->renderer.cmdSetFont(tabFont);

	ctx->renderer.cmdSetColor(tabElemState->textColor);

	Rect textRc = {
		ctx->widget.rect.x + (tabPaddingX + tabElemState->border + imageWidth + ctx->settings.dockTabImageTextSpacing) * ctx->scale,
		ctx->widget.rect.y,
		std::max(0.0f, ctx->widget.rect.right() - (ctx->widget.rect.x + (tabPaddingX + tabElemState->border + imageWidth + ctx->settings.dockTabImageTextSpacing) * ctx->scale)),
		ctx->widget.rect.height,
	};

	ctx->renderer.pushClipRect(textRc);
	ctx->renderer.cmdDrawTextInBox(
		ctx->widgetLabel.c_str(),
		textRc,
		HAlignType::Left,
		VAlignType::Center);
	ctx->renderer.popClipRect();
	ctx->currentTabIndex++;
}

}