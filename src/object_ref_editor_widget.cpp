#include <algorithm>
#include "context.h"
#include "theme.h"
#include "util.h"

namespace hui
{
bool objectRefEditor(const char* id, HImage targetImg, HImage clearImg, HImage iconImg, const char* objectTypeName, const char* valueAsString, u32 objectType, void** outObject, bool* objectValueWasModified, u32 refCount, const char** refNames, void** refValues, f32 iconSize, const char* indeterminateStr)
{
	if (!outObject)
		return false;

	idPush(id);
	bool returnValue = false;
	bool changeEnded = false;
	const bool canShowRefs = refCount > 0 && refNames && refValues;
	bool editorDisabled = ctx->widget.nextDisabled || (ctx->disabledNesting > 0);

	ctx->widget.nextDisabled = false;

	if (editorDisabled)
		widgetPushDisabled(true);

	if (objectValueWasModified)
		*objectValueWasModified = false;

	WidgetElementInfo targetElemInfo;

	hui::themeGetUserWidgetElementInfo("objectRefEditorBody", WidgetStateType::Normal, targetElemInfo);

	if (!targetImg)
	{
		WidgetElementInfo info;
		themeGetUserWidgetElementInfo("objectRefEditorTargetButton", WidgetStateType::Normal, info);
		targetImg = info.image;
	}

	if (!clearImg)
	{
		WidgetElementInfo info;
		themeGetUserWidgetElementInfo("objectRefEditorClearButton", WidgetStateType::Normal, info);
		clearImg = info.image;
	}

	// match the height of buttons and text inputs, which use the global line height
	f32 rowHeight = targetElemInfo.height;

	if (ctx->settings.lineHeight > 0)
	{
		rowHeight = ctx->settings.lineHeight - widgetGetPadding().y * 2.0f;

		// avoid a degenerate height when the padding is larger than the line
		if (rowHeight < 1.0f)
			rowHeight = ctx->settings.lineHeight;
	}

	f32 btnSize = rowHeight;
	f32 btnSizePx = btnSize * ctx->scale;

	f32 contentHeightPx = btnSizePx;
	Font* contentFont = fontGetCurrent(ctx->theme->getElement(WidgetElementId::TextInputBody).normalState().font);

	if (contentFont)
		contentHeightPx = std::max(contentHeightPx, contentFont->getMetrics().height);
	f32 iconDisplaySizePx = 0;
	if (iconImg)
	{
		if (iconSize > 0)
		{
			iconDisplaySizePx = iconSize * ctx->scale;
			contentHeightPx = iconDisplaySizePx;
		}
		else
		{
			iconDisplaySizePx = contentHeightPx;
		}
	}

	f32 availableWidth;

	if (ctx->widget.hasNextWidth)
	{
		// explicit next width is the total slot for the body plus its buttons
		availableWidth = ctx->widget.nextWidth > 1.0f
			? ctx->widget.nextWidth * ctx->scale
			: ctx->widget.nextWidth * ctx->layout.width;
	}
	else
	{
		availableWidth = ctx->layout.width;

		if (ctx->sameLine.enabled)
		{
			f32 consumedX = ctx->position.x - ctx->sameLine.currentPosition.x;

			if (!ctx->sameLine.wasEnabled)
				consumedX += ctx->sameLine.lastLineWidth + ctx->sameLine.nextSpacing * ctx->scale;

			availableWidth = std::max(availableWidth - consumedX, 0.0f);
		}
	}

	f32 boxWidthPx = std::max(availableWidth - btnSizePx * (*outObject ? 2 : 1), 0.0f);
	f32 boxWidthUnscaled = boxWidthPx / ctx->scale;

	ctx->widget.hasNextWidth = false;
	ctx->widget.customWidth = boxWidthUnscaled;
	ctx->widget.hasCustomWidth = true;

	ctx->setLabelAndId(id);

	if (!ctx->widget.hasNextFocusable)
		widgetSetNextFocusable(true);

	bool bodyInSameLine = ctx->sameLine.enabled;
	f32 bodyLineSpacing = bodyInSameLine ? ctx->sameLine.nextSpacing * ctx->scale : 0.0f;

	addWidget(contentHeightPx / ctx->scale, false);

	if (bodyInSameLine)
		ctx->position.x -= bodyLineSpacing;

	buttonBehavior(false, ctx->widget.focusable);

	auto& bodyElem = ctx->theme->getElement(WidgetElementId::TextInputBody);
	auto bodyState = &bodyElem.normalState();
	if (ctx->widget.disabled)
		bodyState = &bodyElem.getState(WidgetStateType::Disabled);
	else if (ctx->widget.pressed)
		bodyState = &bodyElem.getState(WidgetStateType::Pressed);
	else if (ctx->widget.focused)
		bodyState = &bodyElem.getState(WidgetStateType::Focused);
	else if (ctx->widget.hovered)
		bodyState = &bodyElem.getState(WidgetStateType::Hovered);

	if (ctx->widget.visible)
	{
		ctx->renderer.cmdSetColor(tintApply(bodyState->color, TintColorType::Body));
		ctx->renderer.cmdDrawImageBordered(bodyState->image, bodyState->border, ctx->widget.rect, ctx->scale);

		Rect textRect = ctx->widget.rect;
		f32 borderPx = bodyState->border * ctx->scale;
		f32 paddingPx = 4 * ctx->scale;

		textRect.x += borderPx;
		textRect.y += borderPx;
		textRect.width -= borderPx * 2.0f;
		textRect.height -= borderPx * 2.0f;

		if (iconImg && *outObject)
		{
			f32 iconDrawSizePx = std::min(iconDisplaySizePx, textRect.height);

			Image* iconPtr = (Image*)iconImg;
			Rect iconRect = {
				textRect.x + paddingPx,
				textRect.y + (textRect.height - iconDrawSizePx) / 2.0f,
				iconDrawSizePx,
				iconDrawSizePx
			};
			ctx->renderer.cmdSetColor(Color::white);
			ctx->renderer.cmdDrawImage(iconPtr, iconRect);
			textRect.x += paddingPx + iconDrawSizePx + paddingPx;
			textRect.width -= paddingPx + iconDrawSizePx + paddingPx;
		}

		Color textColor;
		Font* textFont;
		if (*outObject)
		{
			WidgetElementInfo info;
			themeGetUserWidgetElementInfo("objectRefEditorBody", WidgetStateType::Pressed, info);
			textColor = info.textColor;
			textFont = info.font ? (Font*)info.font : bodyState->font;
		}
		else
		{
			textColor = bodyState->textColor;
			textFont = bodyState->font;
		}

		std::string text;
		if (!*outObject)
		{
			if (indeterminateStr)
			{
				text = indeterminateStr;

				auto& indeterminateTextElem = ctx->theme->getElement(WidgetElementId::TextInputDefaultText);
				auto& indeterminateState = ctx->widget.disabled
					? indeterminateTextElem.getState(WidgetStateType::Disabled)
					: indeterminateTextElem.normalState();

				textColor = indeterminateState.textColor;
			}
			else
			{
				text += "None (";
				text += objectTypeName ? objectTypeName : "";
				text += ")";
			}
		}
		else
		{
			text = valueAsString ? valueAsString : "";
		}

		Font* resolvedTextFont = fontGetCurrent(textFont);

		if (resolvedTextFont)
		{
			ctx->renderer.cmdSetColor(tintApply(textColor, TintColorType::Text));
			ctx->renderer.cmdSetFont(resolvedTextFont);
			ctx->renderer.cmdDrawTextInBox(text.c_str(), textRect, HAlignType::Left, VAlignType::Center, true);
		}
	}

	if (ctx->widget.focusable)
		widgetSetFocusable();

	if (ctx->widget.doubleClicked)
		returnValue = true;

	if (ctx->widget.focused
		&& *outObject
		&& !ctx->widget.disabled
		&& ctx->isActiveLayer()
		&& (!ctx->currentWindow || ctx->docking.focusedWindow == ctx->currentWindow)
		&& ctx->event.type == InputEvent::Type::Key
		&& (ctx->event.key.code == KeyCode::Delete || ctx->event.key.code == KeyCode::Backspace)
		&& ctx->event.key.down)
	{
		*outObject = nullptr;

		if (objectValueWasModified)
			*objectValueWasModified = true;

		changeEnded = true;
		forceRepaint();
	}

	if (objectType != 0
		&& dragDropGetObjectType() == objectType
		&& !ctx->widget.disabled
		&& ctx->widget.visible
		&& ctx->isActiveLayer()
		&& ctx->hoveringThisWindow
		&& ctx->widget.rect.contains(ctx->mousePosition))
	{
		dragDropAllow();
	}

	if (dragDropDroppedOnWidget() && dragDropGetObjectType() == objectType)
	{
		*outObject = dragDropGetObject();
		dragDropEnd();

		if (objectValueWasModified)
			*objectValueWasModified = true;

		changeEnded = true;
		forceRepaint();
	}

	sameLine(-ctx->sameLine.spacing, 0);

	if (targetImg)
	{
		bool clicked = imageButton(targetImg, btnSize, btnSize);
		Rect targetRect = ctx->widget.rect;

		// activate on press as well, so the first click works when another tab or
		// window currently has focus and the release is consumed by the focus change
		bool pressed = !ctx->widget.disabled
			&& ctx->widget.visible
			&& ctx->isActiveLayer()
			&& ctx->hoveringThisWindow
			&& targetRect.contains(ctx->mousePosition)
			&& ctx->event.type == InputEvent::Type::MouseDown
			&& ctx->event.mouse.button == MouseButton::Left;

		returnValue = returnValue || clicked || pressed;

		if (pressed && ctx->widget.captureId == ctx->id)
		{
			ctx->widget.captureId = 0;
			windowReleaseCapture();
		}

		tooltip("Select reference");
	}
	else
	{
		ctx->widget.customWidth = btnSize;
		ctx->widget.hasCustomWidth = true;
		ctx->setLabelAndId("targetBtn");

		if (!ctx->widget.hasNextFocusable)
			widgetSetNextFocusable(true);

		addWidget(btnSize, false);
		buttonBehavior(false, ctx->widget.focusable);

		auto& btnBody = ctx->theme->getElement(WidgetElementId::ImageButtonBody);
		auto state = &btnBody.normalState();
		if (ctx->widget.disabled)
			state = &btnBody.getState(WidgetStateType::Disabled);
		else if (ctx->widget.pressed)
			state = &btnBody.getState(WidgetStateType::Pressed);
		else if (ctx->widget.focused)
			state = &btnBody.getState(WidgetStateType::Focused);
		else if (ctx->widget.hovered)
			state = &btnBody.getState(WidgetStateType::Hovered);

		if (ctx->widget.visible)
		{
			auto bodyImage = state->image;
			if (!bodyImage && ctx->widget.disabled)
				bodyImage = btnBody.normalState().image;

			ctx->renderer.cmdSetColor(tintApply(state->color, TintColorType::Body));
			ctx->renderer.cmdDrawImageBordered(bodyImage, state->border, ctx->widget.rect, ctx->scale);

			Font* stateFont = fontGetCurrent(state->font);

			if (stateFont)
			{
				ctx->renderer.cmdSetColor(tintApply(state->textColor, TintColorType::Text));
				ctx->renderer.cmdSetFont(stateFont);
				ctx->renderer.cmdDrawTextInBox("...", ctx->widget.rect, HAlignType::Center, VAlignType::Center, true);
			}
		}

		if (ctx->widget.focusable)
			widgetSetFocusable();
		if (widgetIsClicked())
			forceRepaint();

		returnValue = returnValue || ctx->widget.clicked;
		tooltip("Select reference");
	}

	Rect targetBtnRect = ctx->widget.rect;
	WidgetId targetWidgetId = ctx->id;

	if (ctx->dropdown.lastUsedFrame != 0 && ctx->dropdown.lastUsedFrame + 1 < ctx->frameCount)
	{
		ctx->dropdown.active = false;
		ctx->dropdown.id = 0;
		ctx->dropdown.lastUsedFrame = 0;
	}

	if (ctx->dropdown.active && ctx->dropdown.id == targetWidgetId)
		ctx->dropdown.lastUsedFrame = ctx->frameCount;

	if (editorDisabled && ctx->dropdown.active && ctx->dropdown.id == targetWidgetId)
	{
		ctx->dropdown.active = false;
		ctx->dropdown.id = 0;
		ctx->dropdown.lastUsedFrame = 0;
	}

	if (canShowRefs && returnValue)
	{
		ctx->dropdown.active = !ctx->dropdown.active;
		if (ctx->dropdown.active)
		{
			ctx->dropdown.id = targetWidgetId;
			ctx->dropdown.lastUsedFrame = ctx->frameCount;
		}
		else
		{
			ctx->dropdown.id = 0;
			ctx->dropdown.lastUsedFrame = 0;
		}
	}

	if (*outObject)
	{
		sameLine(-ctx->sameLine.spacing, 0);

		auto& clearBtnElem = ctx->theme->getElement(WidgetElementId::ImageButtonBody);
		auto* clearStyle = clearBtnElem.currentStyle;
		Color clearColor = clearStyle
			? clearStyle->getColorParameter("clearColor", Color::darkRed)
			: Color::darkRed;

		if (clearImg)
		{
			tintPush(clearColor);

			bool clicked = imageButton(clearImg, btnSize, btnSize);
			Rect clearRect = ctx->widget.rect;

			// same as the target button: the first click should clear the
			// reference even if it also moved focus to this dock window
			bool pressed = !ctx->widget.disabled
				&& ctx->widget.visible
				&& ctx->isActiveLayer()
				&& ctx->hoveringThisWindow
				&& clearRect.contains(ctx->mousePosition)
				&& ctx->event.type == InputEvent::Type::MouseDown
				&& ctx->event.mouse.button == MouseButton::Left;

			if (clicked || pressed)
			{
				if (pressed && ctx->widget.captureId == ctx->id)
				{
					ctx->widget.captureId = 0;
					windowReleaseCapture();
				}

				*outObject = nullptr;

				if (objectValueWasModified)
					*objectValueWasModified = true;

				changeEnded = true;
			}

			tintPop();
			tooltip("Clear reference");
		}
		else
		{
			ctx->widget.customWidth = btnSize;
			ctx->widget.hasCustomWidth = true;
			ctx->setLabelAndId("clearBtn");

			if (!ctx->widget.hasNextFocusable)
				widgetSetNextFocusable(true);

			addWidget(btnSize, false);
			buttonBehavior(false, ctx->widget.focusable);

			auto& btnBody = ctx->theme->getElement(WidgetElementId::ImageButtonBody);
			auto state = &btnBody.normalState();
			if (ctx->widget.disabled)
				state = &btnBody.getState(WidgetStateType::Disabled);
			else if (ctx->widget.pressed)
				state = &btnBody.getState(WidgetStateType::Pressed);
			else if (ctx->widget.focused)
				state = &btnBody.getState(WidgetStateType::Focused);
			else if (ctx->widget.hovered)
				state = &btnBody.getState(WidgetStateType::Hovered);

			if (ctx->widget.visible)
			{
				auto bodyImage = state->image;
				if (!bodyImage && ctx->widget.disabled)
					bodyImage = btnBody.normalState().image;

				ctx->renderer.cmdSetColor(tintApply(clearColor, TintColorType::Body));
				ctx->renderer.cmdDrawImageBordered(bodyImage, state->border, ctx->widget.rect, ctx->scale);

				Font* stateFont = fontGetCurrent(state->font);

				if (stateFont)
				{
					ctx->renderer.cmdSetColor(tintApply(clearColor, TintColorType::Text));
					ctx->renderer.cmdSetFont(stateFont);
					ctx->renderer.cmdDrawTextInBox("X", ctx->widget.rect, HAlignType::Center, VAlignType::Center, true);
				}
			}

			if (ctx->widget.focusable)
				widgetSetFocusable();
			bool slicePressed = !ctx->widget.disabled
				&& ctx->widget.visible
				&& ctx->isActiveLayer()
				&& ctx->hoveringThisWindow
				&& ctx->widget.rect.contains(ctx->mousePosition)
				&& ctx->event.type == InputEvent::Type::MouseDown
				&& ctx->event.mouse.button == MouseButton::Left;

			if (widgetIsClicked() || slicePressed)
				forceRepaint();

			if (ctx->widget.clicked || slicePressed)
			{
				if (slicePressed && ctx->widget.captureId == ctx->id)
				{
					ctx->widget.captureId = 0;
					windowReleaseCapture();
				}

				*outObject = nullptr;

				if (objectValueWasModified)
					*objectValueWasModified = true;

				changeEnded = true;
			}

			tooltip("Clear reference");
		}
	}

	if (canShowRefs && ctx->dropdown.active && targetWidgetId == ctx->dropdown.id)
	{
		bool selectedNewItem = false;
		popupBegin("##refPopup", 200, PopupFlags::CustomPosition, targetBtnRect.bottomLeft());

		for (u32 i = 0; i < refCount; i++)
		{
			if (selectable(refNames[i], refValues[i] == *outObject ? SelectableFlags::Selected : SelectableFlags::Normal))
			{
				*outObject = refValues[i];

				if (objectValueWasModified)
					*objectValueWasModified = true;

				changeEnded = true;
				selectedNewItem = true;
			}
		}

		if (selectedNewItem || popupMustClose())
		{
			popupClose();
			ctx->dropdown.active = false;
			ctx->dropdown.id = 0;
			ctx->dropdown.lastUsedFrame = 0;
		}

		popupEnd();
	}

	if (editorDisabled)
		widgetPopDisabled();

	ctx->widget.changeEnded = changeEnded;

	idPop();

	return returnValue;
}

}
