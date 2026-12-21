#include "context.h"
#include "theme.h"
#include "util.h"
#include <math.h>

namespace hui
{
static f32 sliderPercentFilled(f32 value, f32 minVal, f32 maxVal)
{
	f32 range = maxVal - minVal;

	if (range == 0.0f)
		return 0.0f;

	return 1.0f - (maxVal - value) / range;
}

static f32 sliderSnapValue(f32 value, f32 minVal, f32 maxVal, bool useStep, f32 step, bool isFloatValue)
{
	if (useStep && step > 0.0f)
		value = minVal + roundf((value - minVal) / step) * step;
	else if (!isFloatValue)
		value = roundf(value);

	return fmaxf(minVal, fminf(maxVal, value));
}

static bool sliderInternal(const char* id, f32 minVal, f32 maxVal, f32& value, bool useStep, f32 step, bool isFloatValue)
{
	auto& bodyElem = ctx->theme->getElement(WidgetElementId::SliderBody);
	auto& bodyFilledElem = ctx->theme->getElement(WidgetElementId::SliderBodyFilled);
	auto& knobElem = ctx->theme->getElement(WidgetElementId::SliderKnob);
	bool wasModified = false;
	auto& padding = widgetGetPadding();

	// clamp
	value = fmaxf(minVal, fminf(maxVal, value));

	Image* knobNormalImage = knobElem.normalState().image;
	f32 knobWidth = knobNormalImage ? knobNormalImage->width : 0.0f;

	if (ctx->sameLine.enabled && !ctx->widget.hasNextWidth)
	{
		ctx->widget.customWidth = (bodyElem.normalState().border + padding.x) * 2.0f + knobWidth;
		ctx->widget.hasCustomWidth = true;
	}

	ctx->id = genId(id);

	if (!ctx->widget.hasNextFocusable)
		widgetSetNextFocusable(true);

	addWidget(bodyElem.normalState().height + padding.y * 2.0f);
	buttonBehavior(false, ctx->widget.focusable);

	if (knobWidth > 0.0f)
	{
		ctx->widget.rect.x += knobWidth / 2.0f * ctx->scale;
		ctx->widget.rect.width = fmaxf(ctx->widget.rect.width - knobWidth * ctx->scale, 0.0f);
	}

	if (widgetIsHovered())
	{
		mouseCursorSetType(MouseCursorType::HandPointing);
	}

	f32 percentFilled = sliderPercentFilled(value, minVal, maxVal);
	Rect knobRect = {};
	f32 valueWidth = ctx->widget.rect.width;

	auto bodyElemState = &bodyElem.normalState();
	auto bodyFilledElemState = &bodyFilledElem.normalState();
	auto knobElemState = &knobElem.normalState();

	if (ctx->widget.disabled)
	{
		bodyElemState = &bodyElem.getState(WidgetStateType::Disabled);
		bodyFilledElemState = &bodyFilledElem.getState(WidgetStateType::Disabled);
		knobElemState = &knobElem.getState(WidgetStateType::Disabled);
	}
	else if (ctx->widget.focused)
	{
		bodyElemState = &bodyElem.getState(WidgetStateType::Focused);
		bodyFilledElemState = &bodyFilledElem.getState(WidgetStateType::Focused);
		knobElemState = &knobElem.getState(WidgetStateType::Focused);
	}
	else if (ctx->widget.hovered)
	{
		bodyElemState = &bodyElem.getState(WidgetStateType::Hovered);
		bodyFilledElemState = &bodyFilledElem.getState(WidgetStateType::Hovered);
		knobElemState = &knobElem.getState(WidgetStateType::Hovered);
	}

	if (knobElemState->image)
	{
		knobRect = {
			ctx->widget.rect.x + valueWidth * percentFilled - knobElemState->image->width / 2.0f * ctx->scale,
			ctx->widget.rect.y + (ctx->widget.rect.height - knobElemState->image->height * ctx->scale) * 0.5f,
			knobElemState->image->width * ctx->scale,
			knobElemState->image->height * ctx->scale
		};
	};

	bool recomputeKnobRect = false;

	if (ctx->event.type == InputEvent::Type::MouseDown
		&& ctx->event.mouse.button == MouseButton::Left
		&& !ctx->slider.draggingKnob
		&& !ctx->widget.disabled
		&& ctx->isActiveLayer()
		&& ctx->hoveringThisWindow)
	{
		if (knobRect.contains(ctx->mousePosition))
		{
			windowSetCapture();
			ctx->slider.draggingKnob = true;
			ctx->slider.dragDelta.x = ctx->mousePosition.x - (knobRect.x + knobRect.width / 2.0f);
		}
		else if (ctx->widget.rect.contains(ctx->mousePosition))
		{
			windowSetCapture();
			ctx->slider.draggingKnob = true;
			ctx->slider.dragDelta.x = 0;
			f32 t = valueWidth > 0.0f ? (ctx->mousePosition.x - ctx->widget.rect.x) / valueWidth : 0.0f;
			value = sliderSnapValue(minVal + (maxVal - minVal) * t, minVal, maxVal, useStep, step, isFloatValue);
			percentFilled = sliderPercentFilled(value, minVal, maxVal);
			recomputeKnobRect = true;
			wasModified = true;
		}
	}

	if (ctx->slider.draggingKnob
		&& (ctx->widget.captureId == ctx->id || ctx->id == ctx->widget.focusedId)
		&& (ctx->widget.disabled
			|| !ctx->isActiveLayer()
			|| ctx->event.type == InputEvent::Type::WindowLostFocus))
	{
		ctx->slider.draggingKnob = false;
		ctx->widget.pressed = false;
		ctx->widget.changeEnded = true;

		if (ctx->widget.captureId == ctx->id || ctx->widget.captureId == 0)
			windowReleaseCapture();
	}

	if (ctx->slider.draggingKnob
		&& ctx->id == ctx->widget.focusedId
		&& ctx->isActiveLayer()
		&& !ctx->widget.disabled)
	{
		f32 x = ctx->mousePosition.x - ctx->slider.dragDelta.x;

		if (x < ctx->widget.rect.x)
			x = ctx->widget.rect.x;

		if (x > ctx->widget.rect.right())
			x = ctx->widget.rect.right();

		f32 t = valueWidth > 0.0f ? (x - ctx->widget.rect.x) / valueWidth : 0.0f;
		value = sliderSnapValue(minVal + (maxVal - minVal) * t, minVal, maxVal, useStep, step, isFloatValue);
		percentFilled = sliderPercentFilled(value, minVal, maxVal);
		recomputeKnobRect = true;
		wasModified = true;
	}

	if (ctx->event.type == InputEvent::Type::MouseUp
		&& ctx->event.mouse.button == MouseButton::Left
		&& ctx->slider.draggingKnob
		&& (ctx->id == ctx->widget.focusedId || ctx->widget.captureId == ctx->id)
		&& ctx->isActiveLayer()
		&& !ctx->widget.disabled)
	{
		ctx->slider.draggingKnob = false;

		if (ctx->widget.captureId == ctx->id || ctx->widget.captureId == 0)
			windowReleaseCapture();

		ctx->widget.changeEnded = true;
	}

	if (recomputeKnobRect && knobElemState->image)
	{
		knobRect = {
			ctx->widget.rect.x + valueWidth * percentFilled - knobElemState->image->rect.width / 2.0f * ctx->scale,
			ctx->widget.rect.y + (ctx->widget.rect.height - knobElemState->image->rect.height * ctx->scale) * 0.5f,
			knobElemState->image->rect.width * ctx->scale,
			knobElemState->image->rect.height * ctx->scale
		};
	}

	Image* bodyImage = bodyElemState->image;
	Image* bodyFilledImage = bodyFilledElemState->image;
	Image* knobImage = knobElemState->image;

	if (ctx->widget.disabled)
	{
		if (!bodyImage) bodyImage = bodyElem.normalState().image;
		if (!bodyFilledImage) bodyFilledImage = bodyFilledElem.normalState().image;
		if (!knobImage) knobImage = knobElem.normalState().image;
	}

	ctx->renderer.cmdSetColor(bodyElemState->color);

	if (bodyImage)
	ctx->renderer.cmdDrawImageBordered(
		bodyImage,
		bodyElemState->border,
		{
			ctx->widget.rect.x,
			ctx->widget.rect.y + (ctx->widget.rect.height - bodyImage->height * ctx->scale) * 0.5f,
			ctx->widget.rect.width,
			bodyImage->height * ctx->scale
		},
		ctx->scale);

	ctx->renderer.cmdSetColor(bodyFilledElemState->color);

	if (bodyFilledImage)
	ctx->renderer.cmdDrawImageBordered(
		bodyFilledImage,
		bodyFilledElemState->border,
		{
			ctx->widget.rect.x,
			ctx->widget.rect.y + (ctx->widget.rect.height - bodyFilledImage->height * ctx->scale) * 0.5f,
			ctx->widget.rect.width * percentFilled,
			bodyFilledImage->height * ctx->scale
		},
		ctx->scale);

	ctx->renderer.cmdSetColor(knobElemState->color);

	if (knobImage)
	ctx->renderer.cmdDrawImageBordered(
		knobImage,
		knobElemState->border,
		knobRect,
		ctx->scale);

	if (ctx->widget.focusable)
		widgetSetFocusable();

	return wasModified;
}

bool sliderInt(const char* id, i32 minVal, i32 maxVal, i32& value, bool useStep, i32 step)
{
	f32 val = value;
	bool ret = sliderInternal(id, minVal, maxVal, val, useStep, step, false);
	value = val;

	return ret;
}

bool sliderFloat(const char* id, f32 minVal, f32 maxVal, f32& value, bool useStep, f32 step)
{
	return sliderInternal(id, minVal, maxVal, value, useStep, step, true);
}

}
