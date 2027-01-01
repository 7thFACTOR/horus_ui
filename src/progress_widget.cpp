#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>
#include "context.h"
#include "theme.h"
#include "util.h"
#include "font.h"

namespace hui
{
static std::string progressCountText(f32 value)
{
	if (!(value > 0.0f))
		return "0";

	if ((f64)value <= (f64)(std::numeric_limits<u32>::max)())
		return std::to_string((u32)value);

	char buffer[64];
	snprintf(buffer, sizeof(buffer), "%.0f", (f64)value);
	return buffer;
}

void progress(f32 value, f32 maxValue, bool showText, bool showRealValues, const char* indeterminateText)
{
	auto& backElem = ctx->theme->getElement(WidgetElementId::ProgressBack);
	auto& fillElem = ctx->theme->getElement(WidgetElementId::ProgressFill);
	auto& padding = widgetGetPadding();
	Font* useFont = fontGetCurrent(fillElem.normalState().font);

	ctx->setLabelAndId(nullptr);
	addWidget(std::max(backElem.normalState().height,
		showText && useFont ? useFont->getMetrics().height / ctx->scale : 0.0f));
	buttonBehavior(false, false);

	if (!std::isfinite(maxValue))
		maxValue = 0.0f;

	if (!std::isfinite(value))
		value = 0.0f;

	const bool isSubUnit = maxValue <= 0.0f;
	const bool isIndeterminate = value < 0;

	if (!isIndeterminate)
	{
		if (isSubUnit)
			value = std::clamp(value, 0.0f, 1.0f);
		else
			value = std::clamp(value, 0.0f, maxValue);
	}

	f32 percentFilled = isSubUnit ? value : value / maxValue;
	percentFilled = std::clamp(percentFilled, 0.0f, 1.0f);
	f32 percentValueWidth = percentFilled * ctx->widget.rect.width;
	f32 animPosX = 0;

	if (isIndeterminate)
	{
		percentValueWidth = ctx->widget.rect.width / 6;
		f32 animSpan = ctx->widget.rect.width + percentValueWidth;

		if (animSpan > 0.0f)
		{
			f32 animTime = ctx->totalTime * fabsf(value) * 1500.0f + animSpan;

			if (std::isfinite(animTime))
				animPosX = fmodf(animTime, animSpan) - percentValueWidth;
		}
	}

	auto backElemState = &backElem.normalState();
	auto fillElemState = &fillElem.normalState();

	if (ctx->widget.disabled)
	{
		backElemState = &backElem.getState(WidgetStateType::Disabled);
		fillElemState = &fillElem.getState(WidgetStateType::Disabled);
	}

	Image* backImage = backElemState->image;
	Image* fillImage = fillElemState->image;

	if (ctx->widget.disabled)
	{
		if (!backImage) backImage = backElem.normalState().image;
		if (!fillImage) fillImage = fillElem.normalState().image;
	}

	ctx->renderer.cmdSetColor(tintApply(backElemState->color, TintColorType::Body));
	ctx->renderer.cmdDrawImageBordered(backImage, backElemState->border,
		ctx->widget.rect, ctx->scale);

	Rect fillRc = {
			ctx->widget.rect.x + animPosX,
			ctx->widget.rect.y + (ctx->widget.rect.height - (fillElemState->height * ctx->scale + padding.y * 2.0f * ctx->scale)) / 2.0f,
			percentValueWidth,
			fillElemState->height * ctx->scale + padding.y * 2.0f * ctx->scale };

	if (isIndeterminate)
	{
		if (fillRc.x < ctx->widget.rect.x)
		{
			auto startX = ctx->widget.rect.x;
			fillRc.width = fillRc.right() - startX;
			fillRc.x = startX;
		}

		if (fillRc.right() > ctx->widget.rect.right())
		{
			fillRc.width -= fillRc.right() - ctx->widget.rect.right();
		}
	}

	ctx->renderer.cmdSetColor(tintApply(fillElemState->color, TintColorType::Body));
	ctx->renderer.cmdDrawImageBordered(fillImage, fillElemState->border,
		fillRc, ctx->scale);

	std::string text;

	if (isIndeterminate)
	{
		text = indeterminateText ? indeterminateText : "";
	}
	else
	if (isSubUnit || !showRealValues)
	{
		text = std::to_string((u32)(percentFilled * 100)) + "%";
	}
	else
	if (!isSubUnit && showRealValues)
	{
		text = progressCountText(value) + "/" + progressCountText(maxValue);
	}

	Color textShadowColor = fillElem.currentStyle->getColorParameter("textShadowColor", Color::black);

	if (!isIndeterminate && showText)
	{
		FontTextSize fsize = useFont ? useFont->computeTextSize(text.c_str()) : FontTextSize();
		Rect textRc = fillRc;
		f32 spacing = fillElem.currentStyle->getParameter("barTextSpacing", 4.0f);

		textRc.width += fsize.width + spacing * ctx->scale;
		const f32 rightSide = ctx->widget.rect.right() - backElemState->border * ctx->scale;

		if (textRc.right() >= rightSide)
		{
			textRc.width = rightSide - textRc.x;
		}

		if (useFont)
		{
			ctx->renderer.cmdSetFont(useFont);
			ctx->renderer.cmdSetColor(tintApply(textShadowColor, TintColorType::Text));
			ctx->renderer.cmdDrawTextInBox(text.c_str(),
				textRc, HAlignType::Right, VAlignType::Center);

			ctx->renderer.cmdSetColor(tintApply(fillElemState->textColor, TintColorType::Text));
			textRc -= Point(1, 1);
			ctx->renderer.cmdDrawTextInBox(text.c_str(),
				textRc, HAlignType::Right, VAlignType::Center);
		}
	}
	else
	if (isIndeterminate && showText)
	{
		Rect textRc = ctx->widget.rect;

		if (useFont)
		{
			ctx->renderer.cmdSetFont(useFont);
			ctx->renderer.cmdSetColor(tintApply(textShadowColor, TintColorType::Text));
			ctx->renderer.cmdDrawTextInBox(text.c_str(),
				ctx->widget.rect, HAlignType::Center, VAlignType::Center);

			ctx->renderer.cmdSetColor(tintApply(fillElemState->textColor, TintColorType::Text));
			textRc -= Point(1, 1);
			ctx->renderer.cmdDrawTextInBox(text.c_str(),
				textRc, HAlignType::Center, VAlignType::Center);
		}
	}
}

}
