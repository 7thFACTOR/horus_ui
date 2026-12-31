#include "context.h"
#include "renderer.h"
#include "theme.h"
#include "font.h"
#include "util.h"
#include <algorithm>
#define _USE_MATH_DEFINES
#include <math.h>
#include <cmath>

namespace hui
{
bool circularSliderFloat(const char* label, f32* value, f32 minVal, f32 maxVal, f32 step, bool twoSide, f32 fineStepDivideFactor, CircularSliderFlags flags)
{
	auto& bodyElem = ctx->theme->getElement(WidgetElementId::CircularSliderBody);
	auto& markElem = ctx->theme->getElement(WidgetElementId::CircularSliderMark);
	auto& valueDotElem = ctx->theme->getElement(WidgetElementId::CircularSliderValueDot);
	bool wasModified = false;
	auto& padding = widgetGetPadding();

	if (!value)
		return false;

	if (!std::isfinite(step))
		step = 0.0f;

	if (!std::isfinite(fineStepDivideFactor) || fineStepDivideFactor <= 0.0f)
		fineStepDivideFactor = 1.0f;

	if (*value < minVal)
	{
		*value = minVal;
		wasModified = true;
	}
	else if (*value > maxVal)
	{
		*value = maxVal;
		wasModified = true;
	}

	if (!ctx->widget.hasNextWidth)
	{
		Image* bodyImage = bodyElem.normalState().image;
		ctx->widget.customWidth = bodyImage ? bodyImage->width : bodyElem.normalState().width;
		ctx->widget.hasCustomWidth = true;
	}

	ctx->setLabelAndId(label);

	Font* useFont = fontGetCurrent(bodyElem.normalState().font);
	f32 labelSpacing = bodyElem.currentStyle->getParameter("labelSpacing", ctx->settings.defaultCircularSliderLabelSpacing);
	f32 labelSpace = 0;

	if (ctx->widgetLabel[0])
	{
		labelSpace = labelSpacing;

		if (useFont)
			labelSpace += useFont->getMetrics().height / ctx->scale;
	}

	if (!ctx->widget.hasNextFocusable)
		widgetSetNextFocusable(true);

	// getMetrics().height is already scaled with the theme, so normalize it here
	addWidget(bodyElem.normalState().height + padding.y * 2.0f + labelSpace, false);
	buttonBehavior(false, ctx->widget.focusable);

	if (!ctx->widget.disabled
		&& ctx->isActiveLayer()
		&& widgetIsHovered()
		&& ctx->event.type == InputEvent::Type::MouseDown
		&& ctx->event.mouse.button == MouseButton::Left)
	{
		ctx->circularSlider.lastMousePos = ctx->mousePosition;
		ctx->circularSlider.id = ctx->id;
		ctx->circularSlider.hiddenCursorPos = ctx->settings.services.getAbsoluteMousePosition();
		ctx->settings.services.hideMouseCursor();
		windowSetCapture();
	}

	if (ctx->circularSlider.id == ctx->id
		&& (ctx->widget.disabled
			|| !ctx->isActiveLayer()
			|| ctx->event.type == InputEvent::Type::WindowLostFocus))
	{
		ctx->circularSlider.id = 0;
		ctx->widget.pressed = false;
		ctx->widget.changeEnded = true;
		ctx->settings.services.setAbsoluteMousePosition(ctx->circularSlider.hiddenCursorPos);
		ctx->settings.services.showMouseCursor();

		if (ctx->widget.captureId == ctx->id || ctx->widget.captureId == 0)
		{
			ctx->widget.captureId = 0;
			windowReleaseCapture();
		}
	}

	if (ctx->event.type == InputEvent::Type::MouseUp
		&& ctx->event.mouse.button == MouseButton::Left
		&& ctx->circularSlider.id == ctx->id
		&& !ctx->widget.disabled)
	{
		ctx->circularSlider.id = 0;
		ctx->widget.changeEnded = true;
		ctx->settings.services.setAbsoluteMousePosition(ctx->circularSlider.hiddenCursorPos);
		ctx->settings.services.showMouseCursor();

		if (ctx->widget.captureId == ctx->id || ctx->widget.captureId == 0)
		{
			ctx->widget.captureId = 0;
			windowReleaseCapture();
		}
	}

	if (ctx->event.type == InputEvent::Type::MouseMove
		&& ctx->circularSlider.id == ctx->id
		&& !ctx->widget.disabled)
	{
		f32 deltaValue = 0;
		Point delta = ctx->mousePosition - ctx->circularSlider.lastMousePos;
		
		ctx->circularSlider.lastMousePos = ctx->mousePosition;

		switch (ctx->settings.sliderDragDirection)
		{
		case SliderDragDirection::Any:
			if (fabsf(delta.x) > fabsf(delta.y))
			{
				deltaValue = delta.x;
			}
			else
			{
				deltaValue = ctx->settings.sliderInvertVerticalDragAmount ? delta.y : -delta.y;
			}

			break;
		case SliderDragDirection::VerticalOnly:
			deltaValue = ctx->settings.sliderInvertVerticalDragAmount ? delta.y : -delta.y;
			break;
		case SliderDragDirection::HorizontalOnly:
			deltaValue = delta.x;
			break;
		}

		f32 oldValue = *value;
		*value += deltaValue * step * ((bool)(ctx->event.mouse.modifiers & KeyModifiers::Control) ? 1.0f / fineStepDivideFactor : 1.0f);
		clampValue(*value, minVal, maxVal);
		wasModified = wasModified || (*value != oldValue);

		if (ctx->lastHoveredNativeWindow)
		{
			auto wndPos = ctx->settings.services.getWindowPosition(ctx->lastHoveredNativeWindow);
			auto wndSize = ctx->settings.services.getWindowSize(ctx->lastHoveredNativeWindow);
			auto absPos = ctx->settings.services.getAbsoluteMousePosition();
			const f32 margin = 2.0f;

			if (absPos.x <= wndPos.x + margin || absPos.x >= wndPos.x + wndSize.x - margin)
			{
				Point centerScreen(wndPos.x + wndSize.x * 0.5f, absPos.y);
				ctx->settings.services.setAbsoluteMousePosition(centerScreen);
				Point warpDelta = centerScreen - absPos;
				ctx->circularSlider.lastMousePos += warpDelta;
				ctx->mousePosition += warpDelta;
			}
		}
	}
	
	auto bodyElemState = &bodyElem.normalState();
	auto markElemState = &markElem.normalState();
	auto valueDotElemState = &valueDotElem.normalState();

	if (ctx->widget.disabled)
	{
		bodyElemState = &bodyElem.getState(WidgetStateType::Disabled);
		markElemState = &markElem.getState(WidgetStateType::Disabled);
		valueDotElemState = &valueDotElem.getState(WidgetStateType::Disabled);
	}
	else if (ctx->widget.pressed)
	{
		bodyElemState = &bodyElem.getState(WidgetStateType::Pressed);
		markElemState = &markElem.getState(WidgetStateType::Pressed);
	}
	else if (ctx->widget.focused)
	{
		bodyElemState = &bodyElem.getState(WidgetStateType::Focused);
		markElemState = &markElem.getState(WidgetStateType::Focused);
	}
	else if (ctx->widget.hovered)
	{
		bodyElemState = &bodyElem.getState(WidgetStateType::Hovered);
		markElemState = &markElem.getState(WidgetStateType::Hovered);
	}

	if (ctx->widget.visible)
	{
		ctx->renderer.cmdSetColor(tintApply(bodyElemState->color, TintColorType::Body));
		Image* bodyImage = bodyElemState->image;
		Image* dotImage = valueDotElemState->image;
		Image* markImage = markElemState->image;
		f32 bodyWidth = bodyImage ? bodyImage->width : (f32)bodyElemState->width;
		f32 bodyHeight = bodyImage ? bodyImage->height : (f32)bodyElemState->height;
		Rect rc = {
			ctx->widget.rect.x + (ctx->widget.rect.width - bodyWidth * ctx->scale) / 2.0f,
				ctx->widget.rect.y,
				bodyWidth * ctx->scale,
				bodyHeight * ctx->scale };
		
		if (bodyImage)
			ctx->renderer.cmdDrawImage(bodyImage, rc);

		f32 dotWidth = dotImage ? dotImage->width * ctx->scale : 0.0f;
		f32 dotHeight = dotImage ? dotImage->height * ctx->scale : 0.0f;
		f32 markWidth = markImage ? markImage->width * ctx->scale : 0.0f;
		f32 markHeight = markImage ? markImage->height * ctx->scale : 0.0f;

		Point center = rc.center();
		f32 percent = maxVal != minVal ? 1.0f - (maxVal - *value) / (maxVal - minVal) : 0.0f;
		percent = std::clamp(percent, 0.0f, 1.0f);

		f32 limitOffset = valueDotElem.currentStyle->getParameter("limitOffset", 0.3f);
		f32 dotCount = valueDotElem.currentStyle->getParameter("count", 20);
		if (!std::isfinite(dotCount) || !(dotCount > 0.0f))
			dotCount = 1.0f;
		dotCount = std::min(dotCount, 4096.0f);

		f32 dotPlacementRadius = valueDotElem.currentStyle->getParameter("placementRadius", 35);
		f32 markPlacementRadius = markElem.currentStyle->getParameter("placementRadius", 25);
		f32 lowLimitRadians;
		f32 highLimitRadians;

		if (!twoSide)
		{
			lowLimitRadians = M_PI / 2 + limitOffset;
			highLimitRadians = 2 * M_PI + M_PI / 2 - limitOffset;
		}
		else
		{
			lowLimitRadians = M_PI * 0.5f;
			highLimitRadians = 2.5f * M_PI;
		}

		f32 radians = lowLimitRadians + percent * (highLimitRadians - lowLimitRadians);
		f32 step = (highLimitRadians - lowLimitRadians) / dotCount;
		f32 angle = lowLimitRadians;
		i32 activeDots = std::clamp((i32)(dotCount * percent), 0, (i32)dotCount);
		Point pos;
		Color dotColor;

		if (twoSide)
		{
			Color negativeColor = valueDotElem.currentStyle->getColorParameter("negativeColor");
			Color positiveColor = valueDotElem.currentStyle->getColorParameter("positiveColor");

			angle = 1.5f * M_PI;
			step = (highLimitRadians - lowLimitRadians) / dotCount;
			activeDots = std::clamp((i32)fabs(dotCount * (percent - 0.5f)), 0, (i32)dotCount);
			dotColor = ctx->widget.disabled ? valueDotElemState->color : (*value < 0 ? negativeColor : positiveColor);
			ctx->renderer.cmdSetColor(dotColor);

			for (i32 i = 0; i <= activeDots; i++)
			{
				pos.x = cosf(angle) * dotPlacementRadius * ctx->scale + center.x - dotWidth / 2;
				pos.y = sinf(angle) * dotPlacementRadius * ctx->scale + center.y - dotHeight / 2;

				if (dotImage)
					ctx->renderer.cmdDrawImage(dotImage, pos, ctx->scale);

				angle += step * (*value != 0.0f ? sgn(*value) : 1.0f);
			}

			pos.x = cosf(radians) * dotPlacementRadius * ctx->scale + center.x - dotWidth / 2;
			pos.y = sinf(radians) * dotPlacementRadius * ctx->scale + center.y - dotHeight / 2;

			if (dotImage)
				ctx->renderer.cmdDrawImage(dotImage, pos, ctx->scale);
		}
		else
		{
			dotColor = ctx->widget.disabled ? valueDotElemState->color : valueDotElem.getState(WidgetStateType::Pressed).color;

			for (i32 i = 0; i <= activeDots; i++)
			{
				pos.x = cosf(angle) * dotPlacementRadius * ctx->scale + center.x - dotWidth / 2;
				pos.y = sinf(angle) * dotPlacementRadius * ctx->scale + center.y - dotHeight / 2;
				ctx->renderer.cmdSetColor(dotColor);

				if (dotImage)
					ctx->renderer.cmdDrawImage(dotImage, pos, ctx->scale);

				angle += step;
			}

			pos.x = cosf(radians) * dotPlacementRadius * ctx->scale + center.x - dotWidth / 2;
			pos.y = sinf(radians) * dotPlacementRadius * ctx->scale + center.y - dotHeight / 2;
			ctx->renderer.cmdSetColor(dotColor);

			if (dotImage)
				ctx->renderer.cmdDrawImage(dotImage, pos, ctx->scale);
		}

		// draw the knob cursor
		pos.x = center.x + markPlacementRadius * cosf(radians) * ctx->scale - markWidth / 2;
		pos.y = center.y + markPlacementRadius * sinf(radians) * ctx->scale - markHeight / 2;
		ctx->renderer.cmdSetColor(markElemState->color);

		if (markImage)
			ctx->renderer.cmdDrawImage(markImage, pos, ctx->scale);

		// draw value in center if flagged
		if (has(flags, CircularSliderFlags::ShowValueInCenter))
		{
			char valStr[64];
			snprintf(valStr, sizeof(valStr), "%.0f%%", *value);

			Rect centerRect = {
				rc.x,
				rc.y,
				rc.width,
				rc.height
			};

			if (useFont)
			{
				ctx->renderer.cmdSetColor(tintApply(bodyElemState->textColor, TintColorType::Text));
				ctx->renderer.cmdSetFont(useFont);
				ctx->renderer.pushClipRect(rc);
				ctx->renderer.cmdDrawTextInBox(valStr, centerRect, HAlignType::Center, VAlignType::Center);
				ctx->renderer.popClipRect();
			}
		}

		// draw the text under the knob
		if (ctx->widgetLabel[0])
		{
			Rect labelRect(
				ctx->widget.rect.x,
				rc.bottom() + labelSpacing * ctx->scale,
				ctx->widget.rect.width,
				ctx->widget.rect.bottom() - (rc.bottom() + labelSpacing * ctx->scale));

			if (useFont)
			{
				ctx->renderer.cmdSetColor(tintApply(bodyElemState->textColor, TintColorType::Text));
				ctx->renderer.cmdSetFont(useFont);
				ctx->renderer.pushClipRect(ctx->widget.rect);
				ctx->renderer.cmdDrawTextInBox(ctx->widgetLabel.c_str(), labelRect, HAlignType::Center, VAlignType::Bottom);
				ctx->renderer.popClipRect();
			}
		}
	}

	if (ctx->widget.focusable)
		widgetSetFocusable();

	return wasModified;
}

}
