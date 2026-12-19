#include "context.h"
#include "theme.h"
#include "font.h"
#include "util.h"
#include <stdio.h>
#include <vector>

namespace hui
{

bool buttonGroup(const char* id, const char** labels, u32 count, u32* currentIndex)
{
	return buttonGroup(id, labels, count, currentIndex, false);
}

bool buttonGroup(const char* id, const char** labels, u32 count, u32* currentIndex, bool fullWidth)
{
	if (count == 0 || !labels || !currentIndex)
		return false;

	idPush(id);

	ctx->widget.focusable = ctx->widget.nextFocusable;
	ctx->widget.nextFocusable = false;

	auto& leftElem = ctx->theme->getElement(WidgetElementId::ButtonGroupLeftBody);
	auto& middleElem = ctx->theme->getElement(WidgetElementId::ButtonGroupMiddleBody);
	auto& rightElem = ctx->theme->getElement(WidgetElementId::ButtonGroupRightBody);

	auto& padding = widgetGetPadding();
	f32 labelSideSpacing = leftElem.currentStyle->getParameter("labelSideSpacing", ctx->settings.defaultButtonGroupLabelSideSpacing);
	f32 elemHeightUnscaled = leftElem.normalState().height;
	Font* labelFont = fontGetCurrent(leftElem.normalState().font);
	f32 elemHeight = (elemHeightUnscaled + padding.y * 2.0f) * ctx->scale;
	f32 fontHeight = labelFont ? labelFont->getMetrics().height : 0.0f;

	if (fontHeight > elemHeight)
		elemHeight = fontHeight;

	std::vector<f32> segmentWidths(count);
	f32 totalWidth = 0;

	f32 availableWidth = ctx->layout.width / ctx->scale;

	if (fullWidth)
	{
		f32 segWidth = availableWidth / (f32)count;
		for (u32 i = 0; i < count; i++)
		{
			segmentWidths[i] = segWidth;
		}
		totalWidth = availableWidth;
	}
	else
	{
		for (u32 i = 0; i < count; i++)
		{
			auto& elem = i == 0 ? leftElem : i == count - 1 ? rightElem : middleElem;
			auto& state = elem.normalState();
			Font* stateFont = fontGetCurrent(state.font);
			const char* labelText = labels[i] ? labels[i] : "";
			f32 textWidth = stateFont ? stateFont->computeTextSize(labelText).width / ctx->scale : 0.0f;
			f32 segWidth = textWidth + (state.border + labelSideSpacing) * 2.0f;
			segmentWidths[i] = segWidth;
			totalWidth += segWidth;
		}
	}

	f32 centeringOffset = 0;
	if (!fullWidth && totalWidth < availableWidth)
	{
		centeringOffset = (availableWidth - totalWidth) / 2.0f;
	}

	// handle transition from sameLine back to normal layout
	if (!ctx->sameLine.enabled && ctx->sameLine.wasEnabled)
	{
		ctx->position.x = ctx->sameLine.currentPosition.x;
		ctx->position.y += ctx->sameLine.maxHeight + ctx->spacing * ctx->scale;
		ctx->sameLine.wasEnabled = false;
		ctx->sameLine.maxHeight = 0;
		ctx->sameLine.lastLineWidth = 0;
	}

	if (!ctx->sameLine.enabled && !ctx->sameLine.wasEnabled)
	{
		ctx->sameLine.currentPosition = ctx->position;
		ctx->sameLine.lastLineWidth = 0;
	}

	f32 startX = ctx->position.x + centeringOffset * ctx->scale;
	f32 groupWidth = 0;

	bool changed = false;

	bool disabled = ctx->widget.nextDisabled || (ctx->disabledNesting > 0);
	ctx->widget.nextDisabled = false;

	for (u32 i = 0; i < count; i++)
	{
		auto& elem = i == 0 ? leftElem : i == count - 1 ? rightElem : middleElem;

		ctx->setLabelAndId(labels[i]);

		ctx->widget.disabled = disabled;
		ctx->widget.changeEnded = false;
		ctx->widget.hasNextWidth = false;
		ctx->widget.hasCustomWidth = false;
		ctx->sameLine.enabled = false;

		f32 segPixelWidth = segmentWidths[i] * ctx->scale;

		ctx->widget.rect.set(
			startX + groupWidth,
			ctx->position.y,
			segPixelWidth,
			elemHeight);

		mouseDownOnlyButtonBehavior();

		auto elemState = &elem.normalState();

		if (ctx->widget.disabled)
		{
			elemState = &elem.getState(WidgetStateType::Disabled);
		}
		else if (*currentIndex == i)
		{
			elemState = &elem.getState(WidgetStateType::Pressed);
		}
		else if (ctx->widget.hovered)
		{
			elemState = &elem.getState(WidgetStateType::Hovered);
		}

		if (ctx->widget.clicked && *currentIndex != i)
		{
			*currentIndex = i;
			ctx->widget.changeEnded = true;
			changed = true;
			forceRepaint();
		}

		ctx->renderer.cmdSetColor(tintApply(elemState->color, TintColorType::Body));

		Image* image = elemState->image;
		if (!image && ctx->widget.disabled)
		{
			image = elem.normalState().image;
		}

		ctx->renderer.cmdDrawImageBordered(image, elemState->border, ctx->widget.rect, ctx->scale);

		Font* elemFont = fontGetCurrent(elemState->font);
		const char* labelText = labels[i] ? labels[i] : "";

		// draw text shadow first (for embossed/Win95 disabled button look)
		if (elemFont && elemState->textShadow.enabled)
		{
			Rect shadowRect = {
				ctx->widget.rect.x + elemState->textShadow.offsetX * ctx->scale,
				ctx->widget.rect.y + elemState->textShadow.offsetY * ctx->scale,
				ctx->widget.rect.width,
				ctx->widget.rect.height
			};
			ctx->renderer.cmdSetColor(tintApply(elemState->textShadow.color, TintColorType::Text));
			ctx->renderer.cmdSetFont(elemFont);
			ctx->renderer.cmdDrawTextInBox(
				labelText,
				shadowRect,
				HAlignType::Center,
				VAlignType::Center,
				true);
		}

		if (elemFont)
		{
			ctx->renderer.cmdSetColor(tintApply(elemState->textColor, TintColorType::Text));
			ctx->renderer.cmdSetFont(elemFont);
			ctx->renderer.cmdDrawTextInBox(
				labelText,
				ctx->widget.rect,
				HAlignType::Center,
				VAlignType::Center,
				true);
		}

		if (ctx->widget.focusable)
			widgetSetFocusable();

		groupWidth += segPixelWidth;
	}

	ctx->position.x = ctx->sameLine.currentPosition.x;
	ctx->position.y += elemHeight + ctx->spacing * ctx->scale;
	ctx->sameLine.lastLineWidth = groupWidth;

	if (ctx->layout.type == LayoutType::ScrollView)
	{
		f32 rightEdge = startX + groupWidth;
		if (rightEdge > ctx->maxContentWidth)
			ctx->maxContentWidth = rightEdge;
	}

	idPop();

	return changed;
}

}
