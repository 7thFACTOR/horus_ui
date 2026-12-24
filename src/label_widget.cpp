#include "context.h"
#include "theme.h"
#include "font.h"
#include "util.h"
#include <algorithm>

namespace hui
{
static bool labelInternal(const char* label, HAlignType horizontalAlign, const Color* textColor = nullptr)
{
	auto& bodyElem = ctx->theme->getElement(WidgetElementId::LabelBody);
	f32 height = 0;
	auto bodyElemState = &bodyElem.normalState();

	if (widgetGetDisabled())
	{
		bodyElemState = &bodyElem.disabledState();
	}

	Font* useFont = fontGetCurrent(bodyElemState->font);

	ctx->setLabelAndId(label);
	f32 measureWidth = ctx->layout.width;

	if (ctx->sameLine.enabled)
	{
		f32 consumedX = ctx->position.x - ctx->sameLine.currentPosition.x;

		if (!ctx->sameLine.wasEnabled)
			consumedX += ctx->sameLine.lastLineWidth + ctx->sameLine.nextSpacing * ctx->scale;

		measureWidth = std::max(ctx->layout.width - consumedX, 0.0f);
	}

	auto fsize = ctx->renderer.computeSizeOrDrawText(ctx->widgetLabel.c_str(), Rect(0, 0, measureWidth, FLT_MAX), HAlignType::Left, VAlignType::Top, false, useFont, true);
	// fsize values are already scaled with the theme, so normalize them here
	height = (bodyElemState->height > fsize.height / ctx->scale ? bodyElemState->height : fsize.height / ctx->scale);

	if (!ctx->widget.hasNextWidth)
	{
		if (horizontalAlign == HAlignType::Left)
		{
			ctx->widget.customWidth = fsize.width / ctx->scale;
			ctx->widget.hasCustomWidth = true;
		}
	}

	addWidget(height);
	buttonBehavior(false, ctx->widget.focusable);

	if (ctx->widget.focusable)
		widgetSetFocusable();

	if (ctx->widget.hoveredId == ctx->id)
	{
		ctx->widget.hoveredType = WidgetType::Label;
	}

	if (ctx->widget.visible)
	{
		Rect textRc = {
			ctx->widget.rect.x,
			ctx->widget.rect.y,
			ctx->widget.rect.width,
			ctx->widget.rect.height
		};

		if (useFont && bodyElemState->textShadow.enabled)
		{
			Rect shadowRect = {
				textRc.x + bodyElemState->textShadow.offsetX * ctx->scale,
				textRc.y + bodyElemState->textShadow.offsetY * ctx->scale,
				textRc.width,
				textRc.height
			};
			ctx->renderer.cmdSetColor(tintApply(bodyElemState->textShadow.color, TintColorType::Text));
			ctx->renderer.cmdSetFont(useFont);
			ctx->renderer.cmdDrawTextInBox(
				ctx->widgetLabel.c_str(),
				shadowRect,
				horizontalAlign,
				VAlignType::Center, true);
		}

		if (useFont)
		{
			Color finalColor = textColor ? tintApply(*textColor, TintColorType::Text) : tintApply(bodyElemState->textColor, TintColorType::Text);
			ctx->renderer.cmdSetColor(finalColor);
			ctx->renderer.cmdSetFont(useFont);
			ctx->renderer.cmdDrawTextInBox(
				ctx->widgetLabel.c_str(),
				textRc,
				horizontalAlign,
				VAlignType::Center, true);
		}
	}

	return ctx->widget.clicked;
}

static bool labelMultilineInternal(const char* label, const Color* textColor, HAlignType horizontalAlign)
{
	auto& labelElem = ctx->theme->getElement(WidgetElementId::LabelBody);
	auto bodyElemState = &labelElem.normalState();

	if (widgetGetDisabled())
		bodyElemState = &labelElem.disabledState();

	Font* useFont = fontGetCurrent(bodyElemState->font);
	auto& padding = widgetGetPadding();
	f32 pixelWidth = ctx->layout.width;

	if (ctx->widget.hasNextWidth)
		pixelWidth = ctx->widget.nextWidth > 1.0f
			? ctx->widget.nextWidth * ctx->scale
			: ctx->widget.nextWidth * ctx->layout.width;
	else if (ctx->widget.hasCustomWidth)
		pixelWidth = ctx->widget.customWidth * ctx->scale;
	else if (ctx->sameLine.enabled)
	{
		f32 consumedX = ctx->position.x - ctx->sameLine.currentPosition.x;

		if (!ctx->sameLine.wasEnabled)
			consumedX += ctx->sameLine.lastLineWidth + ctx->sameLine.nextSpacing * ctx->scale;

		pixelWidth = std::max(ctx->layout.width - consumedX, 0.0f);
	}

	f32 width = pixelWidth - padding.x * 2.0f * ctx->scale;

	if (width < 0.0f)
		width = 0.0f;

	ctx->setLabelAndId(label);

	auto textSize = useFont ? useFont->computeTextSize(ctx->widgetLabel.c_str(), (u32)round(width)) : FontTextSize();

	// textSize.height is already scaled with the theme; addWidget applies widget padding once
	addWidget(textSize.height / ctx->scale, false);

	if (useFont && bodyElemState->textShadow.enabled)
	{
		Rect shadowRect = {
			ctx->widget.rect.x + (padding.x + bodyElemState->textShadow.offsetX) * ctx->scale,
			ctx->widget.rect.y + (padding.y + bodyElemState->textShadow.offsetY) * ctx->scale,
			width,
			0,
		};
		ctx->renderer.cmdSetColor(tintApply(bodyElemState->textShadow.color, TintColorType::Text));
		ctx->renderer.cmdSetFont(useFont);
		ctx->renderer.cmdDrawTextInBox(
			ctx->widgetLabel.c_str(),
			shadowRect,
			horizontalAlign,
			VAlignType::Top);
	}

	if (useFont)
	{
		Color finalColor = textColor ? tintApply(*textColor, TintColorType::Text) : tintApply(bodyElemState->textColor, TintColorType::Text);
		ctx->renderer.cmdSetColor(finalColor);
		ctx->renderer.cmdSetFont(useFont);
		ctx->renderer.cmdDrawTextInBox(
			ctx->widgetLabel.c_str(),
			{
				ctx->widget.rect.x + padding.x * ctx->scale,
				ctx->widget.rect.y + padding.y * ctx->scale,
				width,
				0,
			},
			horizontalAlign,
			VAlignType::Top);
	}

	buttonBehavior(false, ctx->widget.focusable);

	if (ctx->widget.focusable)
		widgetSetFocusable();

	if (ctx->widget.hoveredId == ctx->id)
	{
		ctx->widget.hoveredType = WidgetType::Label;
	}

	return ctx->widget.clicked;
}

bool label(const char* label, HAlignType horizontalAlign)
{
	return labelInternal(label, horizontalAlign);
}

bool labelMultiline(const char* label, HAlignType horizontalAlign)
{
	return labelMultilineInternal(label, nullptr, horizontalAlign);
}

bool labelCustomColor(const char* label, const Color& color, HAlignType horizontalAlign)
{
	return labelInternal(label, horizontalAlign, &color);
}

bool labelCustomColorMultiline(const char* label, const Color& color, HAlignType horizontalAlign)
{
	return labelMultilineInternal(label, &color, horizontalAlign);
}

}