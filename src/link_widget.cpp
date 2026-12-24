#include "context.h"
#include "theme.h"
#include "font.h"
#include "util.h"
#include <algorithm>

namespace hui
{
bool link(const char* label, HAlignType horizontalAlign)
{
	auto& bodyElem = ctx->theme->getElement(WidgetElementId::LinkBody);
	f32 height = 0;
	auto bodyElemState = &bodyElem.normalState();

	if (widgetGetDisabled())
	{
		bodyElemState = &bodyElem.disabledState();
	}

	ctx->setLabelAndId(label);
	Font* useFont = fontGetCurrent(bodyElemState->font);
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
		ctx->widget.hoveredType = WidgetType::Link;
	}

	if (ctx->widget.hovered && !ctx->widget.disabled)
	{
		mouseCursorSetType(MouseCursorType::HandPointing);
	}

	if (ctx->widget.visible)
	{
		auto elemState = bodyElemState;

		if (ctx->widget.hovered && !ctx->widget.disabled)
		{
			elemState = &bodyElem.getState(WidgetStateType::Hovered);
		}

		Rect textRc = {
			ctx->widget.rect.x,
			ctx->widget.rect.y,
			ctx->widget.rect.width,
			ctx->widget.rect.height
		};

		Color finalColor = tintApply(elemState->textColor, TintColorType::Text);

		if (useFont)
		{
			ctx->renderer.cmdSetColor(finalColor);
			ctx->renderer.cmdSetFont(useFont);
			ctx->renderer.cmdDrawTextInBox(
				ctx->widgetLabel.c_str(),
				textRc,
				horizontalAlign,
				VAlignType::Center, true);
		}

		// draw underline
		LineStyle previousLineStyle = ctx->renderer.currentLineStyle;
		LineStyle underlineStyle;
		underlineStyle.color = finalColor;
		underlineStyle.width = 1.0f;
		ctx->renderer.cmdSetLineStyle(underlineStyle);

		f32 underlineY = textRc.y + textRc.height - 2.0f * ctx->scale;
		f32 underlineStartX = textRc.x;

		if (horizontalAlign == HAlignType::Center)
			underlineStartX += (textRc.width - fsize.width) * 0.5f;
		else if (horizontalAlign == HAlignType::Right)
			underlineStartX = textRc.right() - fsize.width;

		f32 underlineEndX = underlineStartX + fsize.width;

		ctx->renderer.cmdDrawLine(Point(underlineStartX, underlineY), Point(underlineEndX, underlineY));
		ctx->renderer.cmdSetLineStyle(previousLineStyle);
	}

	return ctx->widget.clicked;
}

}
