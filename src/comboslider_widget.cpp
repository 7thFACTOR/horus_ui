#include <algorithm>
#include <limits.h>
#include <stdlib.h>
#include <string.h>
#include "context.h"
#include "theme.h"
#include "font.h"
#include "util.h"

namespace hui
{
static const char* comboSliderEditInputId = "comboSliderEditText";

// accepts a single safe numeric conversion so caller supplied formats cannot
// consume arbitrary varargs or overflow the output buffer
static bool comboSliderFormatIsSafe(const char* format)
{
	if (!format)
		return false;

	u32 conversions = 0;

	for (const char* p = format; *p; ++p)
	{
		if (*p != '%')
			continue;

		++p;

		if (*p == '%')
			continue;

		while (*p && strchr("-+ #0'", *p)) ++p;

		if (*p == '*')
			return false;

		while (*p >= '0' && *p <= '9') ++p;

		if (*p == '.')
		{
			++p;

			if (*p == '*')
				return false;

			while (*p >= '0' && *p <= '9') ++p;
		}

		if (*p == 'l')
			++p;

		if (*p && strchr("hlLjzt", *p))
			return false;

		if (!*p || !strchr("eEfFgGaA", *p))
			return false;

		++conversions;
	}

	return conversions == 1;
}

static void comboSliderElementBehavior(WidgetId elementId, const Rect& rect, ComboSliderElementState& state)
{
	state.hovered = rect.contains(ctx->mousePosition)
		&& widgetIsHovered()
		&& !ctx->comboSlider.dragging
		&& ctx->comboSlider.pressedElementId == 0;
	state.clicked = false;

	if (ctx->widget.disabled)
	{
		state.hovered = false;
		state.pressed = false;
		return;
	}

	if (ctx->event.type == InputEvent::Type::MouseDown
		&& ctx->event.mouse.button == MouseButton::Left
		&& state.hovered
		&& ctx->isActiveLayer())
	{
		ctx->comboSlider.pressedElementId = elementId;
		state.pressed = true;
	}

	if (ctx->comboSlider.pressedElementId == elementId
		&& ctx->event.type == InputEvent::Type::MouseUp
		&& ctx->event.mouse.button == MouseButton::Left
		&& ctx->isActiveLayer())
	{
		state.clicked = rect.contains(ctx->mousePosition);
		state.pressed = false;
		ctx->comboSlider.pressedElementId = 0;
	}

	if (ctx->comboSlider.pressedElementId != elementId)
	{
		state.pressed = false;
	}
}

static ThemeElement::State* comboSliderElementState(ThemeElement& element, bool pressed, bool hovered, bool widgetFocused)
{
	if (pressed)
		return &element.getState(WidgetStateType::Pressed);
	if (widgetFocused)
		return &element.getState(WidgetStateType::Focused);
	if (hovered)
		return &element.getState(WidgetStateType::Hovered);

	return &element.normalState();
}

// color of the edit text while the typed value is outside the allowed range,
// themeable through the comboSliderOutOfRangeTextColor theme setting
static Color comboSliderOutOfRangeTextColor()
{
	const char* colorStr = themeGetUserSetting(ctx->theme, "comboSliderOutOfRangeTextColor");

	return (colorStr && strcmp(colorStr, "")) ? colorFromText(colorStr) : Color::red;
}

struct ComboSliderValue
{
	f32* floatValue = nullptr;
	i32* intValue = nullptr;
	ComboSliderFallback* intFallback = nullptr;

	f32 getFloat() const
	{
		return *floatValue;
	}

	void setFloat(f32 value)
	{
		*floatValue = value;
	}

	i32 getInt() const
	{
		if (intValue)
			return *intValue;

		i32 value = 0;

		memcpy(&value, &intFallback->value, sizeof(value));

		return value;
	}

	void setInt(i32 value)
	{
		if (intValue)
		{
			*intValue = value;
			return;
		}

		memcpy(&intFallback->value, &value, sizeof(value));
	}
};

static i64 comboSliderParseInt(const char* text)
{
	return (i64)strtoll(text, nullptr, 10);
}

static i64 comboSliderClampInt(i64 value, i32 minVal, i32 maxVal)
{
	if (value < (i64)minVal)
		return (i64)minVal;

	if (value > (i64)maxVal)
		return (i64)maxVal;

	return value;
}

static bool comboSliderInternal(bool isInt, f32* floatValue, i32* intValue, f32 minVal, f32 maxVal, i32 intMinVal, i32 intMaxVal, bool useRange, f32 stepsPerPixel, f32 arrowStep, i32 intArrowStep, const char* formatStr, const char* indeterminateStr, const char* id, void* valueId, u32 decimalPlaces = 4)
{
	auto& leftButtonElem = ctx->theme->getElement(WidgetElementId::ComboSliderLeftButton);
	auto& middleButtonElem = ctx->theme->getElement(WidgetElementId::ComboSliderMiddleButton);
	auto& rightButtonElem = ctx->theme->getElement(WidgetElementId::ComboSliderRightButton);
	auto& leftArrowElem = ctx->theme->getElement(WidgetElementId::ComboSliderLeftArrow);
	auto& rightArrowElem = ctx->theme->getElement(WidgetElementId::ComboSliderRightArrow);
	auto& rangeBarElem = ctx->theme->getElement(WidgetElementId::ComboSliderRangeBar);
	Font* useFont = fontGetCurrent(middleButtonElem.normalState().font);

	if (!useFont)
		useFont = (Font*)themeFontGet("normal");

	if (!useFont && !ctx->theme->fonts.empty())
		useFont = &ctx->theme->fonts[0]->font;

	ctx->widget.changeEnded = false;
	f32 arrowZoneWidth = 0;
	auto& padding = widgetGetPadding();

	// the combo slider edits the value passed in; if the caller has no backing
	// value yet (nullptr) use per-widget storage that starts at 0 and persists
	// while the caller keeps passing nullptr. the indeterminate text is shown
	// only until the user edits the value.
	bool hasExternalValue = isInt ? intValue != nullptr : floatValue != nullptr;
	ComboSliderFallback* fallback = nullptr;

	if (id && id[0])
	{
		ctx->id = genId(id);
	}
	else if (!hasExternalValue)
	{
		ctx->id = genIdFromPosition(indeterminateStr ? indeterminateStr : "comboSlider");
	}
	else
	{
		ctx->id = genId(valueId ? valueId : (isInt ? (void*)intValue : (void*)floatValue));
	}

	ComboSliderValue value;

	if (!hasExternalValue)
	{
		fallback = &ctx->comboSlider.fallbacks[ctx->id];

		if (isInt)
			value.intFallback = fallback;
		else
			value.floatValue = &fallback->value;
	}
	else if (isInt)
	{
		value.intValue = intValue;
	}
	else
	{
		value.floatValue = floatValue;
	}

	i32 intLower = useRange ? intMinVal : INT_MIN;
	i32 intUpper = useRange ? intMaxVal : INT_MAX;

	auto getPercentFilled = [&]() -> f32
	{
		if (isInt)
		{
			if (!useRange || intLower == intUpper)
				return 0.0f;

			f32 percent = 1.0f - (f32)((f64)intUpper - (f64)value.getInt()) / (f32)((f64)intUpper - (f64)intLower);
			return std::clamp(percent, 0.0f, 1.0f);
		}

		f32 floatVal = value.getFloat();
		f32 percent = maxVal != minVal ? 1.0f - (maxVal - floatVal) / (maxVal - minVal) : 0.0f;
		return std::clamp(percent, 0.0f, 1.0f);
	};

	auto comboId = ctx->id;

	// every element gets its own id and state under the parent combo id,
	// so hovering or pressing one element doesn't affect the others
	idPush(comboId);
	auto leftButtonId = genId("comboSliderLeftButton");
	auto middleButtonId = genId("comboSliderMiddleButton");
	auto rightButtonId = genId("comboSliderRightButton");
	auto leftArrowId = genId("comboSliderLeftArrow");
	auto rightArrowId = genId("comboSliderRightArrow");
	auto rangeBarId = genId("comboSliderRangeBar");
	idPop();

	auto& elementStates = ctx->comboSlider.elementStates;
	auto& leftButton = elementStates[leftButtonId];
	auto& middleButton = elementStates[middleButtonId];
	auto& rightButton = elementStates[rightButtonId];
	auto& leftArrow = elementStates[leftArrowId];
	auto& rightArrow = elementStates[rightArrowId];
	auto& rangeBar = elementStates[rangeBarId];

	Rect leftBgRect;
	Rect rightBgRect;
	Rect middleBgRect;

	bool notEditingText = (ctx->comboSlider.editingText && ctx->comboSlider.id != ctx->id) || !ctx->comboSlider.editingText;

	if (notEditingText)
	{
		f32 availableWidth = ctx->layout.width;

		if (ctx->sameLine.enabled)
		{
			f32 consumedX = ctx->position.x - ctx->layout.savedPosition.x;

			if (!ctx->sameLine.wasEnabled)
				consumedX += ctx->sameLine.lastLineWidth + ctx->sameLine.nextSpacing * ctx->scale;

			availableWidth = (std::max)(ctx->layout.width - consumedX, 0.0f);
		}

		ctx->widget.customWidth = availableWidth/ctx->scale;
		ctx->widget.hasCustomWidth = true;

		if (!ctx->widget.hasNextFocusable)
			widgetSetNextFocusable(true);

		addWidget(std::max(leftButtonElem.normalState().height,
			useFont ? useFont->getMetrics().height / ctx->scale : 0.0f));
		buttonBehavior(false, ctx->widget.focusable);

		if (ctx->comboSlider.dragging && ctx->id == ctx->comboSlider.id)
		{
			ctx->widget.pressed = true;
		}

		auto leftButtonNormalState = &leftButtonElem.normalState();
		arrowZoneWidth = leftButtonNormalState->width;
		if (arrowZoneWidth <= 0)
		{
			Image* leftArrowImage = leftArrowElem.normalState().image;
			arrowZoneWidth = (leftArrowImage ? leftArrowImage->width : 0.0f) + padding.x * 2.0f;
		}
		arrowZoneWidth *= ctx->scale;

		leftBgRect.set(ctx->widget.rect.x, ctx->widget.rect.y, arrowZoneWidth, ctx->widget.rect.height);
		rightBgRect.set(ctx->widget.rect.right() - arrowZoneWidth, ctx->widget.rect.y, arrowZoneWidth, ctx->widget.rect.height);
		middleBgRect.set(ctx->widget.rect.x + arrowZoneWidth, ctx->widget.rect.y, ctx->widget.rect.width - arrowZoneWidth * 2.0f, ctx->widget.rect.height);
		if (middleBgRect.width < 0)
		{
			middleBgRect.width = 0;
		}

		if ((ctx->event.type == InputEvent::Type::WindowLostFocus
				|| ctx->widget.disabled
				|| !ctx->isActiveLayer())
			&& (ctx->comboSlider.pressedElementId == leftButtonId
				|| ctx->comboSlider.pressedElementId == middleButtonId
				|| ctx->comboSlider.pressedElementId == rightButtonId))
			ctx->comboSlider.pressedElementId = 0;

		// update each element's hover and press state
		comboSliderElementBehavior(leftButtonId, leftBgRect, leftButton);
		comboSliderElementBehavior(middleButtonId, middleBgRect, middleButton);
		comboSliderElementBehavior(rightButtonId, rightBgRect, rightButton);

		leftArrow.hovered = leftButton.hovered;
		leftArrow.pressed = leftButton.pressed;
		rightArrow.hovered = rightButton.hovered;
		rightArrow.pressed = rightButton.pressed;
		rangeBar.hovered = middleButton.hovered;
		rangeBar.pressed = middleButton.pressed;

		if (leftButton.clicked)
		{
			bool valueChanged = false;

			if (isInt)
			{
				i32 oldValue = value.getInt();
				value.setInt((i32)comboSliderClampInt((i64)oldValue - (i64)intArrowStep, intLower, intUpper));
				valueChanged = value.getInt() != oldValue;
			}
			else
			{
				f32 oldValue = value.getFloat();
				f32 floatVal = oldValue - arrowStep;

				if (useRange)
					clampValue(floatVal, minVal, maxVal);

				value.setFloat(floatVal);
				valueChanged = value.getFloat() != oldValue;
			}

			if (valueChanged)
			{
				ctx->widget.changeEnded = true;
				if (fallback) fallback->touched = true;
			}
		}
		else if (rightButton.clicked)
		{
			bool valueChanged = false;

			if (isInt)
			{
				i32 oldValue = value.getInt();
				value.setInt((i32)comboSliderClampInt((i64)oldValue + (i64)intArrowStep, intLower, intUpper));
				valueChanged = value.getInt() != oldValue;
			}
			else
			{
				f32 oldValue = value.getFloat();
				f32 floatVal = oldValue + arrowStep;

				if (useRange)
					clampValue(floatVal, minVal, maxVal);

				value.setFloat(floatVal);
				valueChanged = value.getFloat() != oldValue;
			}

			if (valueChanged)
			{
				ctx->widget.changeEnded = true;
				if (fallback) fallback->touched = true;
			}
		}

		if (widgetIsHovered() || widgetIsPressed())
		{
			if (leftButton.hovered || rightButton.hovered
				|| leftButton.pressed || rightButton.pressed
				|| leftButton.clicked || rightButton.clicked
				|| ctx->comboSlider.pressedElementId == leftButtonId
				|| ctx->comboSlider.pressedElementId == rightButtonId)
				mouseCursorSetType(MouseCursorType::Arrow);
			else
				mouseCursorSetType(MouseCursorType::SizeWE);
		}

		if (middleButton.clicked && !ctx->comboSlider.dragging
			&& (!ctx->comboSlider.editingText || ctx->comboSlider.id == comboId))
		{
			ctx->comboSlider.editingText = true;
			ctx->comboSlider.id = ctx->id;
			ctx->comboSlider.mouseWasDown = false;
			ctx->comboSlider.dragging = false;
			ctx->comboSlider.clickedToEditText = true;
			memset(ctx->comboSlider.text, 0, sizeof(ctx->comboSlider.text));

			if (isInt)
				snprintf(ctx->comboSlider.text, ComboSliderState::maxTextSize, "%d", value.getInt());
			else
				stringFromF32(value.getFloat(), ctx->comboSlider.text, ComboSliderState::maxTextSize, decimalPlaces);
			
			// keep the editing field the same height as the combo slider, otherwise the row grows
			ctx->comboSlider.editHeight = ctx->widget.rect.height / ctx->scale;

			// start editing on the next frame so the text input is laid out in its own slot;
			// drawing it in the same frame adds a second widget after the combo slider
			idPush(comboId);
			WidgetId editId = genId(comboSliderEditInputId);
			idPop();
			ctx->textInput.id = editId;
			ctx->textInput.rect = ctx->widget.rect;
			ctx->textInput.editNow = true;
			ctx->textInput.selectAllOnFocus = true;
			ctx->textInput.firstMouseDown = true;
			ctx->settings.services.utf8To32(ctx->comboSlider.text, ctx->textInput.text);
			ctx->textInput.mouseDown = false;
			ctx->textInput.selectingWithMouse = false;
			ctx->textInput.mouseMoved = false;
			ctx->textInput.selectAll();
			ctx->widget.focusedId = editId;
			forceRepaint();
		}
	}
	else
	if (ctx->comboSlider.editingText && ctx->comboSlider.id == comboId)
	{
		bool wasClickedToEdit = ctx->comboSlider.clickedToEditText;

		if (wasClickedToEdit)
		{
			widgetSetNextFocused();
			ctx->comboSlider.clickedToEditText = false;
		}

		widgetSetNextHeight(ctx->comboSlider.editHeight);

		// check the text before it is clamped on commit, so an out of range value
		// can be flagged while the user types; the live text is used when this
		// text input is active, otherwise the buffer synced on the last frame
		idPush(comboId);
		WidgetId editId = genId(comboSliderEditInputId);
		idPop();
		char typedText[ComboSliderState::maxTextSize] = { 0 };

		if (ctx->textInput.id == editId)
			ctx->settings.services.utf32To8NoAlloc(ctx->textInput.text.data(), ctx->textInput.text.size(), typedText, sizeof(typedText) - 1);
		else
			strncpy(typedText, ctx->comboSlider.text, sizeof(typedText) - 1);

		bool outOfRange = false;

		if (useRange
			&& !ctx->widget.disabled
			&& strpbrk(typedText, "0123456789") != nullptr)
		{
			if (isInt)
			{
				i64 typedValue = comboSliderParseInt(typedText);
				outOfRange = typedValue < (i64)intLower || typedValue > (i64)intUpper;
			}
			else
			{
				f32 typedValue = (f32)atof(typedText);
				outOfRange = typedValue < minVal || typedValue > maxVal;
			}
		}

		Color outOfRangeColor = comboSliderOutOfRangeTextColor();

		ctx->textInputCenterText = true;

		idPush(comboId);
		textInput(comboSliderEditInputId, ctx->comboSlider.text, ComboSliderState::maxTextSize,
			TextInputFlags::NumericOnly | TextInputFlags::AutoSelectAll,
			nullptr, 0, false, "*", outOfRange ? &outOfRangeColor : nullptr);
		idPop();

		if (wasClickedToEdit)
		{
			ctx->widget.focusedId = ctx->id;
			ctx->textInput.selectingWithMouse = false;
			ctx->textInput.mouseDownSelectionBegin = false;
			ctx->textInput.selectionActive = true;
			ctx->textInput.selectAll();
			ctx->textInput.mouseDown = false;
		}

		bool isKeyEvent = ctx->event.type == InputEvent::Type::Key && ctx->event.key.down;
		bool isEscPressed = isKeyEvent && ctx->event.key.code == KeyCode::Esc;
		bool editInputActive = ctx->textInput.id == editId;

		if ((!editInputActive
			|| ctx->comboSlider.requestChangeToOtherComboSlider)
			&& ctx->isActiveLayer())
		{
			ctx->comboSlider.editingText = false;
			ctx->comboSlider.id = 0;

			if (ctx->widget.captureId == ctx->id || ctx->widget.captureId == 0)
				windowReleaseCapture();

			if (!isEscPressed)
			{
				ctx->widget.changeEnded = true;

				if (isInt)
				{
					i64 parsed = comboSliderClampInt(comboSliderParseInt(ctx->comboSlider.text), intLower, intUpper);
					value.setInt((i32)parsed);
				}
				else
				{
					f32 floatVal = (f32)atof(ctx->comboSlider.text);

					if (useRange)
						clampValue(floatVal, minVal, maxVal);

					value.setFloat(floatVal);
				}

				if (fallback) fallback->touched = true;
			}
			else
			{
				ctx->widget.changeEnded = false;
			}

			if (ctx->comboSlider.requestChangeToOtherComboSlider)
			{
				ctx->comboSlider.id = ctx->comboSlider.newId;
				ctx->comboSlider.newId = 0;
				ctx->comboSlider.requestChangeToOtherComboSlider = false;
			}
		}
	}
		
	if (notEditingText)
	{
		f32 percentFilled = getPercentFilled();

		if (ctx->event.type == InputEvent::Type::MouseDown
			&& ctx->event.mouse.button == MouseButton::Left
			&& widgetIsHovered()
			&& !ctx->comboSlider.dragging
			&& ctx->isActiveLayer()
			&& !ctx->widget.disabled
			&& !leftButton.hovered
			&& !rightButton.hovered)
		{
			ctx->comboSlider.dragLastMousePos = ctx->mousePosition;

			if (!ctx->comboSlider.editingText)
			{
				ctx->comboSlider.id = ctx->id;
			}
			else
			{
				ctx->comboSlider.requestChangeToOtherComboSlider = true;
				ctx->comboSlider.newId = ctx->id;
				forceRepaint();
			}

			ctx->comboSlider.mouseWasDown = true;
			windowSetCapture();
		}

		if (ctx->comboSlider.id == ctx->id
			&& (ctx->comboSlider.dragging || ctx->comboSlider.mouseWasDown)
			&& (ctx->widget.disabled
				|| !ctx->isActiveLayer()
				|| ctx->event.type == InputEvent::Type::WindowLostFocus))
		{
			if (ctx->comboSlider.dragging)
			{
				ctx->settings.services.setAbsoluteMousePosition(ctx->comboSlider.hiddenCursorPos);
				ctx->settings.services.showMouseCursor();
				ctx->widget.changeEnded = true;
			}

			ctx->comboSlider.dragging = false;
			ctx->comboSlider.mouseWasDown = false;
			ctx->comboSlider.id = 0;
			ctx->widget.pressed = false;

			if (ctx->widget.captureId == ctx->id || ctx->widget.captureId == 0)
			{
				ctx->widget.captureId = 0;
				windowReleaseCapture();
			}
		}

		if (ctx->comboSlider.mouseWasDown
			&& ctx->event.type == InputEvent::Type::MouseMove
			&& ctx->comboSlider.id == ctx->id)
		{
			if (ctx->comboSlider.dragLastMousePos.getDistance(ctx->mousePosition) > ctx->settings.dragStartDistance)
			{
				ctx->comboSlider.dragging = true;
				ctx->comboSlider.dragLastMousePos = ctx->mousePosition;
				ctx->comboSlider.mouseWasDown = false;
				ctx->comboSlider.currentValue = isInt ? 0.0f : value.getFloat();
				ctx->comboSlider.hiddenCursorPos = ctx->settings.services.getAbsoluteMousePosition();
				ctx->settings.services.hideMouseCursor();
				ctx->widget.captureId = ctx->id;
				if (fallback) fallback->touched = true;
			}
		}

		if (ctx->comboSlider.dragging
			&& ctx->id == ctx->comboSlider.id
			&& ctx->isActiveLayer()
			&& !ctx->widget.disabled)
		{
			Point delta = ctx->mousePosition - ctx->comboSlider.dragLastMousePos;
			ctx->comboSlider.dragLastMousePos = ctx->mousePosition;
			f32 deltaValue = 0;

			switch (ctx->settings.sliderDragDirection)
			{
			case SliderDragDirection::Any:
				if (fabsf(delta.x) > fabsf(delta.y))
					deltaValue = delta.x;
				else
					deltaValue = ctx->settings.sliderInvertVerticalDragAmount ? delta.y : -delta.y;
				break;
			case SliderDragDirection::VerticalOnly:
				deltaValue = ctx->settings.sliderInvertVerticalDragAmount ? delta.y : -delta.y;
				break;
			case SliderDragDirection::HorizontalOnly:
				deltaValue = delta.x;
				break;
			}

			if (isInt)
			{
				f32 total = ctx->comboSlider.currentValue + deltaValue * stepsPerPixel;
				f32 rounded = roundf(total);
				i64 intDelta = 0;

				if (rounded >= (f32)INT_MAX)
					intDelta = INT_MAX;
				else if (rounded <= (f32)INT_MIN)
					intDelta = INT_MIN;
				else
					intDelta = (i64)rounded;

				ctx->comboSlider.currentValue = total - rounded;

				i32 current = value.getInt();
				i32 next = (i32)comboSliderClampInt((i64)current + intDelta, intLower, intUpper);

				if (next != current)
				{
					value.setInt(next);
					ctx->widget.changeEnded = true;
				}

				if (useRange)
					percentFilled = getPercentFilled();
			}
			else
			{
				f32 oldValue = value.getFloat();

				if (useRange)
				{
					ctx->comboSlider.currentValue += deltaValue * stepsPerPixel;
					clampValue(ctx->comboSlider.currentValue, minVal, maxVal);
					percentFilled = maxVal != minVal ? 1.0f - (maxVal - ctx->comboSlider.currentValue) / (maxVal - minVal) : 0.0f;
					value.setFloat(ctx->comboSlider.currentValue);
				}
				else
				{
					ctx->comboSlider.currentValue += deltaValue * stepsPerPixel;
					value.setFloat(ctx->comboSlider.currentValue);
				}

				if (value.getFloat() != oldValue)
					ctx->widget.changeEnded = true;
			}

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
					ctx->comboSlider.dragLastMousePos += warpDelta;
					ctx->mousePosition += warpDelta;
				}
			}
		}

		if (ctx->event.type == InputEvent::Type::MouseUp
			&& ctx->event.mouse.button == MouseButton::Left
			&& (ctx->comboSlider.dragging || ctx->comboSlider.mouseWasDown)
			&& ctx->isActiveLayer()
			&& ctx->comboSlider.id == ctx->id
			&& !ctx->widget.disabled)
		{
		if (ctx->comboSlider.dragging)
		{
			if (!isInt)
				value.setFloat(ctx->comboSlider.currentValue);

			ctx->widget.changeEnded = true;
			ctx->settings.services.setAbsoluteMousePosition(ctx->comboSlider.hiddenCursorPos);
			ctx->settings.services.showMouseCursor();
		}
		ctx->comboSlider.dragging = false;
		ctx->comboSlider.mouseWasDown = false;
		ctx->comboSlider.id = 0;
		ctx->widget.captureId = 0;
		windowReleaseCapture();
		}

		auto leftButtonState = &leftButtonElem.normalState();
		auto middleButtonState = &middleButtonElem.normalState();
		auto rightButtonState = &rightButtonElem.normalState();
		auto leftArrowState = &leftArrowElem.normalState();
		auto rightArrowState = &rightArrowElem.normalState();
		auto rangeBarState = &rangeBarElem.normalState();

		if (ctx->widget.disabled)
		{
			leftButtonState = &leftButtonElem.getState(WidgetStateType::Disabled);
			middleButtonState = &middleButtonElem.getState(WidgetStateType::Disabled);
			rightButtonState = &rightButtonElem.getState(WidgetStateType::Disabled);
			leftArrowState = &leftArrowElem.getState(WidgetStateType::Disabled);
			rightArrowState = &rightArrowElem.getState(WidgetStateType::Disabled);
			rangeBarState = &rangeBarElem.getState(WidgetStateType::Disabled);
		}
		else
		{
			leftButtonState = comboSliderElementState(leftButtonElem, leftButton.pressed, leftButton.hovered, ctx->widget.focused);
			middleButtonState = comboSliderElementState(middleButtonElem, middleButton.pressed, middleButton.hovered, ctx->widget.focused);
			rightButtonState = comboSliderElementState(rightButtonElem, rightButton.pressed, rightButton.hovered, ctx->widget.focused);
			leftArrowState = comboSliderElementState(leftArrowElem, leftArrow.pressed, leftArrow.hovered, false);
			rightArrowState = comboSliderElementState(rightArrowElem, rightArrow.pressed, rightArrow.hovered, false);
			rangeBarState = comboSliderElementState(rangeBarElem, rangeBar.pressed, rangeBar.hovered, ctx->widget.focused);
		}

		Image* leftButtonImage = leftButtonState->image;
		Image* middleButtonImage = middleButtonState->image;
		Image* rightButtonImage = rightButtonState->image;
		Image* leftArrowImage = leftArrowState->image;
		Image* rightArrowImage = rightArrowState->image;
		Image* rangeBarImage = rangeBarState->image;

		if (ctx->widget.disabled)
		{
			if (!leftButtonImage) leftButtonImage = leftButtonElem.normalState().image;
			if (!middleButtonImage) middleButtonImage = middleButtonElem.normalState().image;
			if (!rightButtonImage) rightButtonImage = rightButtonElem.normalState().image;
			if (!leftArrowImage) leftArrowImage = leftArrowElem.normalState().image;
			if (!rightArrowImage) rightArrowImage = rightArrowElem.normalState().image;
			if (!rangeBarImage) rangeBarImage = rangeBarElem.normalState().image;
		}

		ctx->renderer.cmdSetColor(tintApply(leftButtonState->color, TintColorType::Body));
		ctx->renderer.cmdDrawImageBordered(leftButtonImage, leftButtonState->border, leftBgRect, ctx->scale);

		ctx->renderer.cmdSetColor(tintApply(middleButtonState->color, TintColorType::Body));
		ctx->renderer.cmdDrawImageBordered(middleButtonImage, middleButtonState->border, middleBgRect, ctx->scale);

		ctx->renderer.cmdSetColor(tintApply(rightButtonState->color, TintColorType::Body));
		ctx->renderer.cmdDrawImageBordered(rightButtonImage, rightButtonState->border, rightBgRect, ctx->scale);

		if (useRange)
		{
			ctx->renderer.cmdSetColor(tintApply(rangeBarState->color, TintColorType::Body));
			ctx->renderer.cmdDrawImageBordered(rangeBarImage, rangeBarState->border,
				{
					middleBgRect.x + middleButtonState->border * ctx->scale,
					middleBgRect.bottom() - middleButtonState->border * ctx->scale,
					(middleBgRect.width - middleButtonState->border * 2.0f * ctx->scale) * percentFilled,
					rangeBarState->height * ctx->scale,
				},
				ctx->scale);
		}

		// draw left arrow centered on its button
		if (leftArrowImage)
		{
			auto arrowX = leftBgRect.x + leftBgRect.width / 2.0f - (leftArrowImage->width * ctx->scale) / 2.0f;
			auto arrowY = leftBgRect.y + leftBgRect.height / 2.0f - (leftArrowImage->height * ctx->scale) / 2.0f;

			ctx->renderer.cmdSetColor(tintApply(leftArrowState->color, TintColorType::Body));
			ctx->renderer.cmdDrawImage(leftArrowImage,
				{
					arrowX,
					arrowY,
					leftArrowImage->width * ctx->scale,
					leftArrowImage->height * ctx->scale
				});
		}

		// draw right arrow centered on its button
		if (rightArrowImage)
		{
			auto arrowX = rightBgRect.x + rightBgRect.width / 2.0f - (rightArrowImage->width * ctx->scale) / 2.0f;
			auto arrowY = rightBgRect.y + rightBgRect.height / 2.0f - (rightArrowImage->height * ctx->scale) / 2.0f;

			ctx->renderer.cmdSetColor(tintApply(rightArrowState->color, TintColorType::Body));
			ctx->renderer.cmdDrawImage(rightArrowImage,
				{
					arrowX,
					arrowY,
					rightArrowImage->width * ctx->scale,
					rightArrowImage->height * ctx->scale
				});
		}

		static char outStr[ComboSliderState::maxTextSize] = { 0 };
		static char outStrFormatted[ComboSliderState::maxTextSize] = { 0 };
		char* str = nullptr;

		bool showIndeterminate = !hasExternalValue && indeterminateStr && fallback && !fallback->touched;

		if (showIndeterminate)
		{
			// use the text input's default/hint text style so the indeterminate
			// text reads as a hint rather than a real value
			auto& indeterminateTextElem = ctx->theme->getElement(WidgetElementId::TextInputDefaultText);
			auto& indeterminateState = ctx->widget.disabled
				? indeterminateTextElem.getState(WidgetStateType::Disabled)
				: indeterminateTextElem.normalState();

			if (useFont)
			{
				ctx->renderer.cmdSetColor(tintApply(indeterminateState.textColor, TintColorType::Text));
				ctx->renderer.cmdSetFont(useFont);
				ctx->renderer.cmdDrawTextInBox(indeterminateStr, middleBgRect, HAlignType::Center, VAlignType::Center);
			}
		}
		else
		{
			if (isInt)
			{
				i32 intVal = value.getInt();
				snprintf(outStr, sizeof(outStr), "%d", intVal);

				if (!comboSliderFormatIsSafe(formatStr))
				{
					str = outStr;
				}
				else
				{
					snprintf(outStrFormatted, sizeof(outStrFormatted), formatStr, (f64)intVal);
					str = outStrFormatted;
				}
			}
			else
			{
				f32 floatVal = value.getFloat();
				stringFromF32(floatVal, outStr, ComboSliderState::maxTextSize, decimalPlaces);

				if (!comboSliderFormatIsSafe(formatStr))
				{
					str = outStr;
				}
				else
				{
					snprintf(outStrFormatted, sizeof(outStrFormatted), formatStr, floatVal);
					str = outStrFormatted;
				}
			}

			if (useFont)
			{
				ctx->renderer.cmdSetColor(tintApply(middleButtonState->textColor, TintColorType::Body));
				ctx->renderer.cmdSetFont(useFont);
				ctx->renderer.cmdDrawTextInBox(str, middleBgRect, HAlignType::Center, VAlignType::Center);
			}
		}

		if (ctx->widget.focusable)
			widgetSetFocusable();
	}

	return ctx->widget.changeEnded;
}

bool comboSliderInt(i32* value, f32 stepsPerPixel, i32 arrowStep, const char* formatStr, const char* indeterminateStr, const char* id)
{
	return comboSliderInternal(true, nullptr, value, 0, 0, INT_MIN, INT_MAX, false, stepsPerPixel, 0, arrowStep, formatStr, indeterminateStr, id, value, 0);
}

bool comboSliderIntRanged(i32* value, i32 minVal, i32 maxVal, f32 stepsPerPixel, i32 arrowStep, const char* formatStr, const char* indeterminateStr, const char* id)
{
	return comboSliderInternal(true, nullptr, value, 0, 0, minVal, maxVal, true, stepsPerPixel, 0, arrowStep, formatStr, indeterminateStr, id, value, 0);
}

bool comboSliderFloat(f32* value, f32 stepsPerPixel, f32 arrowStep, const char* formatStr, const char* indeterminateStr, const char* id)
{
	return comboSliderInternal(false, value, nullptr, 0, 0, 0, 0, false, stepsPerPixel, arrowStep, 0, formatStr, indeterminateStr, id, value);
}

bool comboSliderFloatRanged(f32* value, f32 minVal, f32 maxVal, f32 stepsPerPixel, f32 arrowStep, const char* formatStr, const char* indeterminateStr, const char* id)
{
	return comboSliderInternal(false, value, nullptr, minVal, maxVal, 0, 0, true, stepsPerPixel, arrowStep, 0, formatStr, indeterminateStr, id, value);
}

}
