#include "context.h"
#include "theme.h"
#include "font.h"
#include "util.h"

namespace hui
{
static constexpr f32 pi = 3.14159265359f;

bool toggle(const char* label, bool* value)
{
	auto& toggleBodyElem = ctx->theme->getElement(WidgetElementId::ToggleBody);
	auto& toggleKnobElem = ctx->theme->getElement(WidgetElementId::ToggleKnob);

	ctx->setLabelAndId(label);

	Font* useFont = fontGetCurrent(toggleBodyElem.normalState().font);
	auto textSize = useFont ? useFont->computeTextSize(ctx->widgetLabel.c_str()) : FontTextSize();
	auto& padding = widgetGetPadding();
	f32 bulletTextSpacingParam = toggleBodyElem.currentStyle->getParameter("bulletTextSpacing", ctx->settings.defaultBulletTextSpacing);
	f32 bulletTextSpacing = bulletTextSpacingParam * ctx->scale;
	f32 trackWidth = padding.x * 2.0f + toggleBodyElem.normalState().width;
	f32 trackHeight = padding.y * 2.0f + toggleBodyElem.normalState().height;
	f32 knobSize = std::min(toggleKnobElem.normalState().width, toggleKnobElem.normalState().height);

	if (knobSize <= 0.0f)
		knobSize = trackHeight;

	// shrink the track to fit the global line height, so it doesn't overflow the row
	if (ctx->settings.lineHeight > 0 && trackHeight > ctx->settings.lineHeight)
	{
		f32 ratio = ctx->settings.lineHeight / trackHeight;
		trackWidth *= ratio;
		trackHeight *= ratio;
		knobSize *= ratio;
	}

	f32 trackWidthScaled = trackWidth * ctx->scale;
	f32 trackHeightScaled = trackHeight * ctx->scale;
	f32 knobSizeScaled = knobSize * ctx->scale;
	// keep the knob centered inside the track, leaving the same margin on every side
	f32 knobMarginScaled = std::max((trackHeightScaled - knobSizeScaled) * 0.5f, 0.0f);

	// customWidth and the height passed to addWidget() are scaled internally, so avoid double scaling here
	if (!ctx->widget.hasNextWidth)
	{
		ctx->widget.customWidth = (trackWidthScaled + textSize.width + bulletTextSpacing) / ctx->scale;
		ctx->widget.hasCustomWidth = true;
	}

	addWidget(std::max(textSize.height, trackHeightScaled) / ctx->scale);

	buttonBehavior(false, ctx->widget.focusable);
	ctx->widget.changeEnded = false;

	if (ctx->widget.focusable)
		widgetSetFocusable();

	bool isOn = value != nullptr && *value;

	if (ctx->widget.clicked)
	{
		if (value)
			*value = !*value;

		isOn = value != nullptr && *value;
		forceRepaint();
		ctx->widget.changeEnded = true;
	}

	auto bodyElemState = &toggleBodyElem.normalState();
	auto knobElemState = &toggleKnobElem.normalState();

	if (ctx->widget.disabled)
	{
		bodyElemState = &toggleBodyElem.getState(WidgetStateType::Disabled);
		knobElemState = &toggleKnobElem.getState(WidgetStateType::Disabled);
	}
	else if (isOn)
	{
		bodyElemState = &toggleBodyElem.getState(WidgetStateType::Pressed);
		knobElemState = &toggleKnobElem.getState(WidgetStateType::Pressed);
	}
	else if (ctx->widget.hovered)
	{
		bodyElemState = &toggleBodyElem.getState(WidgetStateType::Hovered);
		knobElemState = &toggleKnobElem.getState(WidgetStateType::Hovered);
	}

	// keep the track vertically centered on the label
	f32 trackY = ctx->widget.rect.y + (ctx->widget.rect.height - trackHeightScaled) * 0.5f;
	f32 trackRadius = trackHeightScaled * 0.5f;
	Rect trackRect = { ctx->widget.rect.x, trackY, trackWidthScaled, trackHeightScaled };

	ctx->renderer.cmdSetColor(bodyElemState->color);

	// a full radius pill: two end caps joined by a center rectangle
	renderDrawSolidPie(
		{ trackRect.x + trackRadius, trackRect.y + trackRadius },
		trackRadius, pi * 0.5f, pi * 1.5f);

	renderDrawSolidPie(
		{ trackRect.right() - trackRadius, trackRect.y + trackRadius },
		trackRadius, -pi * 0.5f, pi * 0.5f);

	ctx->renderer.cmdDrawFilledRectangle(
		{
			trackRect.x + trackRadius,
			trackRect.y,
			std::max(0.0f, trackWidthScaled - trackRadius * 2.0f),
			trackHeightScaled
		});

	if (knobSizeScaled > 0.0f)
	{
		f32 travel = std::max(0.0f, trackWidthScaled - knobSizeScaled - knobMarginScaled * 2.0f);
		f32 knobX = trackRect.x + knobMarginScaled + (isOn ? travel : 0.0f);

		ctx->renderer.cmdSetColor(knobElemState->color);
		renderDrawSolidCircle(
			{ knobX + knobSizeScaled * 0.5f, trackRect.y + trackHeightScaled * 0.5f },
			knobSizeScaled * 0.5f, 32);
	}

	if (useFont)
	{
		ctx->renderer.cmdSetColor(bodyElemState->textColor);
		ctx->renderer.cmdSetFont(useFont);
		f32 textX = ctx->widget.rect.x + trackWidthScaled + bulletTextSpacing;
		ctx->renderer.cmdDrawTextInBox(
			ctx->widgetLabel.c_str(),
			Rect(
				textX,
				ctx->widget.rect.y,
				ctx->widget.rect.right() > textX ? ctx->widget.rect.right() - textX : 0.0f,
				ctx->widget.rect.height),
			HAlignType::Left,
			VAlignType::Center, true);
	}

	return ctx->widget.changeEnded;
}

}
