#include <stdio.h>
#include <time.h>
#include <algorithm>
#include "context.h"
#include "theme.h"
#include "font.h"
#include "util.h"

namespace hui
{
static const char* dateTimeMonthNames[12] =
{
	"Jan", "Feb", "Mar", "Apr", "May", "Jun",
	"Jul", "Aug", "Sep", "Oct", "Nov", "Dec"
};

static const char* dateTimeWeekDayNames[7] =
{
	"Mo", "Tu", "We", "Th", "Fr", "Sa", "Su"
};

static bool dateTimeIsLeapYear(i32 year)
{
	return (year % 4 == 0 && year % 100 != 0) || year % 400 == 0;
}

static i32 dateTimeDaysInMonth(i32 year, i32 month)
{
	static const i32 daysPerMonth[12] = { 31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31 };

	if (month == 2 && dateTimeIsLeapYear(year))
		return 29;

	return daysPerMonth[month - 1];
}

// returns 0 for Sunday, 1 for Monday and so on
static i32 dateTimeDayOfWeek(i32 year, i32 month, i32 day)
{
	static const i32 monthOffsets[12] = { 0, 3, 2, 5, 0, 3, 5, 1, 4, 6, 2, 4 };

	if (month < 3)
		year -= 1;

	return (year + year / 4 - year / 100 + year / 400 + monthOffsets[month - 1] + day) % 7;
}

static void dateTimeNormalize(DateTime& dateTime)
{
	if (dateTime.year < 1) dateTime.year = 1;
	if (dateTime.year > 9999) dateTime.year = 9999;
	if (dateTime.month < 1) dateTime.month = 1;
	if (dateTime.month > 12) dateTime.month = 12;

	i32 maxDay = dateTimeDaysInMonth(dateTime.year, dateTime.month);

	if (dateTime.day < 1) dateTime.day = 1;
	if (dateTime.day > maxDay) dateTime.day = maxDay;
	if (dateTime.hour < 0) dateTime.hour = 0;
	if (dateTime.hour > 23) dateTime.hour = 23;
	if (dateTime.minute < 0) dateTime.minute = 0;
	if (dateTime.minute > 59) dateTime.minute = 59;
	if (dateTime.second < 0) dateTime.second = 0;
	if (dateTime.second > 59) dateTime.second = 59;
}

static bool dateTimeShowDate(DateTimePickerFlags flags)
{
	return has(flags, DateTimePickerFlags::ShowDate) || !has(flags, DateTimePickerFlags::ShowTime);
}

static bool dateTimeShowTime(DateTimePickerFlags flags)
{
	return has(flags, DateTimePickerFlags::ShowTime) || !has(flags, DateTimePickerFlags::ShowDate);
}

static void dateTimeFormatValue(const DateTime& dateTime, DateTimePickerFlags flags, char* outText, u32 outTextSize)
{
	bool showDate = dateTimeShowDate(flags);
	bool showTime = dateTimeShowTime(flags);
	bool showSeconds = has(flags, DateTimePickerFlags::ShowSeconds);

	if (showDate && showTime)
	{
		if (showSeconds)
			snprintf(outText, outTextSize, "%04d-%02d-%02d %02d:%02d:%02d",
				dateTime.year, dateTime.month, dateTime.day,
				dateTime.hour, dateTime.minute, dateTime.second);
		else
			snprintf(outText, outTextSize, "%04d-%02d-%02d %02d:%02d",
				dateTime.year, dateTime.month, dateTime.day,
				dateTime.hour, dateTime.minute);
	}
	else if (showDate)
	{
		snprintf(outText, outTextSize, "%04d-%02d-%02d",
			dateTime.year, dateTime.month, dateTime.day);
	}
	else
	{
		if (showSeconds)
			snprintf(outText, outTextSize, "%02d:%02d:%02d",
				dateTime.hour, dateTime.minute, dateTime.second);
		else
			snprintf(outText, outTextSize, "%02d:%02d",
				dateTime.hour, dateTime.minute);
	}
}

static void dateTimeShiftViewMonth(DateTimePickerState& state, i32 monthDelta)
{
	i32 totalMonths = state.viewYear * 12 + (state.viewMonth - 1) + monthDelta;

	if (totalMonths < 12)
		totalMonths = 12;
	if (totalMonths > 9999 * 12 + 11)
		totalMonths = 9999 * 12 + 11;

	state.viewYear = totalMonths / 12;
	state.viewMonth = totalMonths % 12 + 1;
}

static WidgetId dateTimePickerChildStateId(const char* id)
{
	idPush(id);
	auto result = ctx->idStack.back();
	idPop();

	return result;
}

static void dateTimeEnsureYearItems(DateTimePickerState& state)
{
	i32 firstYear = state.yearItemsFirst;

	if (state.yearItemsInitialized
		&& state.viewYear >= firstYear
		&& state.viewYear < firstYear + (i32)DateTimePickerState::yearItemCount)
		return;

	firstYear = state.viewYear - (i32)DateTimePickerState::yearItemCount / 2;

	if (firstYear < 1)
		firstYear = 1;
	if (firstYear + (i32)DateTimePickerState::yearItemCount - 1 > 9999)
		firstYear = 9999 - (i32)DateTimePickerState::yearItemCount + 1;

	state.yearItemsFirst = firstYear;
	state.yearItemsInitialized = true;

	for (u32 i = 0; i < DateTimePickerState::yearItemCount; i++)
		snprintf(state.yearItems[i], sizeof(state.yearItems[i]), "%d", firstYear + (i32)i);
}

static void dateTimePickerHeader(DateTimePickerState& state)
{
	f32 headerSpacing = ctx->sameLine.spacing * ctx->scale;
	f32 arrowWidth = 28.0f * ctx->scale;
	f32 yearWidth = 72.0f * ctx->scale;
	f32 monthWidth = ctx->layout.width - arrowWidth * 2.0f - yearWidth - headerSpacing * 3.0f;

	if (monthWidth < 40.0f * ctx->scale)
		monthWidth = 40.0f * ctx->scale;

	widgetSetNextWidth(arrowWidth / ctx->scale);

	if (button("<##dtPrevMonth"))
		dateTimeShiftViewMonth(state, -1);

	dateTimeEnsureYearItems(state);

	i32 monthIndex = state.viewMonth - 1;

	sameLine();
	widgetSetNextWidth(monthWidth / ctx->scale);

	if (dropdown("##dtMonthDropdown", monthIndex, dateTimeMonthNames, 12))
		state.viewMonth = monthIndex + 1;

	i32 yearIndex = state.viewYear - state.yearItemsFirst;
	const char* yearItemPtrs[DateTimePickerState::yearItemCount];

	for (u32 i = 0; i < DateTimePickerState::yearItemCount; i++)
		yearItemPtrs[i] = state.yearItems[i];

	sameLine();
	widgetSetNextWidth(yearWidth / ctx->scale);

	if (dropdown("##dtYearDropdown", yearIndex, yearItemPtrs, DateTimePickerState::yearItemCount, 12))
		state.viewYear = state.yearItemsFirst + yearIndex;

	sameLine();
	widgetSetNextWidth(arrowWidth / ctx->scale);

	if (button(">##dtNextMonth"))
		dateTimeShiftViewMonth(state, 1);
}

static bool dateTimePickerDay(const char* label, bool selected)
{
	auto& bodyElem = ctx->theme->getElement(WidgetElementId::LabelBody);
	auto& bodyState = bodyElem.normalState();
	Font* useFont = fontGetCurrent(bodyState.font);

	ctx->setLabelAndId(label);

	FontTextSize textSize = ctx->renderer.computeSizeOrDrawText(
		ctx->widgetLabel.c_str(),
		Rect(0, 0, ctx->layout.width, FLT_MAX),
		HAlignType::Left,
		VAlignType::Top,
		false,
		useFont,
		true);

	f32 height = bodyState.height > textSize.height / ctx->scale ? bodyState.height : textSize.height / ctx->scale;

	addWidget(height);
	buttonBehavior(false, ctx->widget.focusable);

	if (ctx->widget.focusable)
		widgetSetFocusable();

	if (ctx->widget.hoveredId == ctx->id)
		ctx->widget.hoveredType = WidgetType::Label;

	if (ctx->widget.visible)
	{
		auto& selectableElem = ctx->theme->getElement(WidgetElementId::SelectableBody);
		auto* backgroundState = &selectableElem.normalState();

		if (ctx->widget.pressed)
			backgroundState = &selectableElem.pressedState();
		else if (ctx->widget.hovered || selected)
			backgroundState = &selectableElem.hoveredState();

		if (ctx->widget.hovered || ctx->widget.pressed || selected)
		{
			ctx->renderer.cmdSetColor(tintApply(backgroundState->color, TintColorType::Body));
			ctx->renderer.cmdDrawImageBordered(backgroundState->image, backgroundState->border, ctx->widget.rect, ctx->scale);
		}

		Color textColor = ctx->widget.hovered || ctx->widget.pressed || selected
			? backgroundState->textColor
			: bodyState.textColor;

		if (useFont)
		{
			ctx->renderer.cmdSetColor(tintApply(textColor, TintColorType::Text));
			ctx->renderer.cmdSetFont(useFont);
			ctx->renderer.cmdDrawTextInBox(ctx->widgetLabel.c_str(), ctx->widget.rect, HAlignType::Center, VAlignType::Center, true);
		}
	}

	return ctx->widget.clicked;
}

static bool dateTimePickerCalendar(DateTime& dateTime, DateTimePickerState& state)
{
	bool changed = false;

	dateTimePickerHeader(state);

	sameLineGroupBegin(7);

	for (i32 i = 0; i < 7; i++)
	{
		if (i > 0)
			sameLineGroupNext();

		label(dateTimeWeekDayNames[i], HAlignType::Center);
	}

	sameLineGroupEnd();

	// the calendar starts on Monday
	i32 firstDayOffset = (dateTimeDayOfWeek(state.viewYear, state.viewMonth, 1) + 6) % 7;
	i32 daysInMonth = dateTimeDaysInMonth(state.viewYear, state.viewMonth);

	for (i32 row = 0; row < 6; row++)
	{
		sameLineGroupBegin(7);

		for (i32 col = 0; col < 7; col++)
		{
			if (col > 0)
				sameLineGroupNext();

			i32 cellIndex = row * 7 + col;
			i32 day = cellIndex - firstDayOffset + 1;
			char cellLabel[48];

			if (day < 1 || day > daysInMonth)
			{
				snprintf(cellLabel, sizeof(cellLabel), " ##dtEmpty%d_%d", row, col);
				label(cellLabel, HAlignType::Center);
				continue;
			}

			bool selected = dateTime.year == state.viewYear
				&& dateTime.month == state.viewMonth
				&& dateTime.day == day;

			snprintf(cellLabel, sizeof(cellLabel), "%d##dtDay%d", day, cellIndex);

			bool clicked = dateTimePickerDay(cellLabel, selected);

			if (clicked)
			{
				bool dateChanged = dateTime.year != state.viewYear
					|| dateTime.month != state.viewMonth
					|| dateTime.day != day;

				dateTime.year = state.viewYear;
				dateTime.month = state.viewMonth;
				dateTime.day = day;

				if (dateChanged)
					changed = true;
			}
		}

		sameLineGroupEnd();
	}

	space();

	if (button("Today##dtToday"))
	{
		time_t now = time(nullptr);
		struct tm* today = localtime(&now);

		if (today)
		{
			i32 todayYear = today->tm_year + 1900;
			i32 todayMonth = today->tm_mon + 1;
			i32 todayDay = today->tm_mday;

			if (dateTime.year != todayYear || dateTime.month != todayMonth || dateTime.day != todayDay)
				changed = true;

			dateTime.year = todayYear;
			dateTime.month = todayMonth;
			dateTime.day = todayDay;
			state.viewYear = todayYear;
			state.viewMonth = todayMonth;
		}
	}

	return changed;
}

static bool dateTimePickerTime(DateTime& dateTime, DateTimePickerFlags flags)
{
	bool showSeconds = has(flags, DateTimePickerFlags::ShowSeconds);
	bool changed = false;

	sameLineGroupBegin(showSeconds ? 3 : 2);

	if (comboSliderIntRanged(&dateTime.hour, 0, 23, 1, 1, "H: %02.0f"))
		changed = true;

	sameLineGroupNext();

	if (comboSliderIntRanged(&dateTime.minute, 0, 59, 1, 1, "M: %02.0f"))
		changed = true;

	if (showSeconds)
	{
		sameLineGroupNext();

		if (comboSliderIntRanged(&dateTime.second, 0, 59, 1, 1, "S: %02.0f"))
			changed = true;
	}

	sameLineGroupEnd();

	return changed;
}

static bool dateTimePickerInternal(DateTime& dateTime, DateTimePickerFlags flags, DateTimePickerState& state)
{
	bool showDate = dateTimeShowDate(flags);
	bool showTime = dateTimeShowTime(flags);
	bool changed = false;
	bool pickerDisabled = ctx->widget.nextDisabled || (ctx->disabledNesting > 0);

	ctx->widget.nextDisabled = false;

	if (pickerDisabled)
		widgetPushDisabled(true);

	dateTimeNormalize(dateTime);

	if (state.viewYear < 1 || state.viewMonth < 1 || state.viewMonth > 12)
	{
		state.viewYear = dateTime.year;
		state.viewMonth = dateTime.month;
	}

	if (showDate)
		changed = dateTimePickerCalendar(dateTime, state) || changed;

	if (showDate && showTime)
		space();

	if (showTime)
		changed = dateTimePickerTime(dateTime, flags) || changed;

	dateTimeNormalize(dateTime);

	if (pickerDisabled)
		widgetPopDisabled();

	return changed;
}

bool dateTimePicker(const char* id, DateTime* inOutDateTime, DateTimePickerFlags flags)
{
	if (!inOutDateTime)
		return false;

	idPush(id);
	auto& state = ctx->dateTimePickerStates[ctx->idStack.back()];
	bool changed = dateTimePickerInternal(*inOutDateTime, flags, state);
	idPop();

	return changed;
}

bool dateTimePickerPopup(const char* id, DateTime* inOutDateTime, DateTimePickerFlags flags)
{
	if (!inOutDateTime)
		return false;

	ctx->setLabelAndId(id);
	auto pickerId = ctx->id;
	char popupId[64];
	snprintf(popupId, sizeof(popupId), "##dtPopup_%llu", (unsigned long long)pickerId);
	auto& pickerState = ctx->dateTimePickerStates[pickerId];
	auto& btnBodyElem = ctx->theme->getElement(WidgetElementId::ButtonBody);
	auto& btnBodyNormalState = btnBodyElem.normalState();
	Font* useFont = fontGetCurrent(btnBodyNormalState.font);
	DateTime displayValue = *inOutDateTime;
	char dateText[64];
	dateTimeNormalize(displayValue);
	dateTimeFormatValue(displayValue, flags, dateText, sizeof(dateText));

	auto textWidth = useFont ? useFont->computeTextSize(dateText) : FontTextSize();
	ctx->widget.customWidth = btnBodyNormalState.border * 2.0f + textWidth.width / ctx->scale;
	ctx->widget.hasCustomWidth = true;

	if (!ctx->widget.hasNextFocusable)
		widgetSetNextFocusable(true);

	addWidget(std::max(btnBodyNormalState.height, textWidth.height / ctx->scale));
	buttonBehavior(false, ctx->widget.focusable);

	if (ctx->widget.focusable)
		widgetSetFocusable();

	auto btnBodyElemState = &btnBodyElem.normalState();

	if (ctx->widget.disabled)
		btnBodyElemState = &btnBodyElem.getState(WidgetStateType::Disabled);
	else if (ctx->widget.pressed)
		btnBodyElemState = &btnBodyElem.getState(WidgetStateType::Pressed);
	else if (ctx->widget.focused)
		btnBodyElemState = &btnBodyElem.getState(WidgetStateType::Focused);
	else if (ctx->widget.hovered)
		btnBodyElemState = &btnBodyElem.getState(WidgetStateType::Hovered);

	if (ctx->widget.visible)
	{
		ctx->renderer.cmdSetColor(tintApply(btnBodyElemState->color, TintColorType::Body));

		Image* bodyImage = btnBodyElemState->image;

		if (!bodyImage && ctx->widget.disabled)
			bodyImage = btnBodyElem.normalState().image;

		ctx->renderer.cmdDrawImageBordered(bodyImage, btnBodyElemState->border, ctx->widget.rect, ctx->scale);

		if (btnBodyElemState->textShadow.enabled)
		{
			Rect shadowRect = {
				ctx->widget.rect.x + btnBodyElemState->textShadow.offsetX * ctx->scale,
				ctx->widget.rect.y + btnBodyElemState->textShadow.offsetY * ctx->scale,
				ctx->widget.rect.width,
				ctx->widget.rect.height
			};

			if (useFont)
			{
				ctx->renderer.cmdSetColor(tintApply(btnBodyElemState->textShadow.color, TintColorType::Text));
				ctx->renderer.cmdSetFont(useFont);
				ctx->renderer.cmdDrawTextInBox(dateText, shadowRect, HAlignType::Center, VAlignType::Center, true);
			}
		}

		if (useFont)
		{
			ctx->renderer.cmdSetColor(tintApply(btnBodyElemState->textColor, TintColorType::Text));
			ctx->renderer.cmdSetFont(useFont);
			ctx->renderer.cmdDrawTextInBox(dateText, ctx->widget.rect, HAlignType::Center, VAlignType::Center, true);
		}
	}

	auto& wbs = ctx->widgetBools[pickerId];

	if (wbs.lastUsedFrame != 0 && wbs.lastUsedFrame + 1 < ctx->frameCount)
		wbs.value = false;

	wbs.lastUsedFrame = ctx->frameCount;
	bool& popupOpen = wbs.value;

	if (ctx->widget.disabled && popupOpen)
		popupOpen = false;

	if (ctx->widget.clicked && !popupOpen)
	{
		popupOpen = true;
		pickerState.popupValue = displayValue;

		idPush(popupId);
		auto& innerState = ctx->dateTimePickerStates[dateTimePickerChildStateId("##dtInner")];
		idPop();
		innerState.viewYear = displayValue.year;
		innerState.viewMonth = displayValue.month;
	}

	// the insertion above may have rehashed the map and invalidated pickerState
	auto& popupPickerState = ctx->dateTimePickerStates[pickerId];

	if (popupOpen)
	{
		popupBegin(popupId, ctx->settings.dateTimePickerPopupWidth, PopupFlags::BelowLastWidget);
		idPush(popupId);

		bool hasApplyButtons = has(flags, DateTimePickerFlags::PopupApplyButtons);
		bool mustClose = popupMustClose()
			|| ctx->event.type == InputEvent::Type::WindowResized;

		if (mustClose)
		{
			popupClose();
			popupOpen = false;
		}
		else if (hasApplyButtons)
		{
			dateTimePicker("##dtInner", &popupPickerState.popupValue, flags);

			space(10);
			line();
			space(10);

			if (button("OK"))
			{
				*inOutDateTime = popupPickerState.popupValue;
				popupClose();
				popupOpen = false;
			}

			sameLine();

			if (button("Cancel"))
			{
				popupClose();
				popupOpen = false;
			}
		}
		else
		{
			dateTimePicker("##dtInner", inOutDateTime, flags);
		}

		idPop();
		space();
		popupEnd();
	}

	return popupOpen;
}

}
