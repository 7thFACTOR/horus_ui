#include <string.h>
#include <algorithm>
#include "context.h"
#include "theme.h"
#include "renderer.h"
#include "font.h"
#include "util.h"

namespace hui
{
Rect textInputClearButtonRect(const Rect& clipRect, const ThemeElement::State& elemState, const Point& padding, f32 scale);

static f32 textInputDisplayWidth(Font* font, bool password, const Utf32String& text, const Utf32String& passwordChar)
{
	if (!font || text.empty())
		return 0.0f;

	if (password)
		return font->computeTextSize(passwordChar).width * (f32)text.size();

	return font->computeTextSize(text).width;
}

// fills out with count copies of the mask string, never overflowing outSize
static void buildMaskedString(char* out, size_t outSize, const char* passwordChar, size_t count)
{
	if (outSize == 0)
		return;

	if (!passwordChar)
		passwordChar = "*";

	size_t charLen = strlen(passwordChar);
	size_t pos = 0;

	for (size_t i = 0; i < count && pos + charLen < outSize; i++)
	{
		memcpy(out + pos, passwordChar, charLen);
		pos += charLen;
	}

	out[pos] = 0;
}

bool textInput(
	const char* id,
	char* text,
	u32 maxLength,
	TextInputFlags flags,
	const char* defaultText,
	HImage img,
	bool password,
	const char* passwordChar,
	const Color* textColor)
{
	bool centerText = ctx->textInputCenterText;
	ctx->textInputCenterText = false;

	auto bodyElem = &ctx->theme->getElement(WidgetElementId::TextInputBody);
	auto& bodyTextCaretElemState = ctx->theme->getElement(WidgetElementId::TextInputCaret).normalState();
	auto& bodyTextSelectionElem = ctx->theme->getElement(WidgetElementId::TextInputSelection);
	auto& bodyTextSelectionElemState = bodyTextSelectionElem.normalState();
	auto& bodyTextSelectedTextElemState = ctx->theme->getElement(WidgetElementId::TextInputSelectedText).normalState();
	auto& bodyTextDefaultElemState = ctx->theme->getElement(WidgetElementId::TextInputDefaultText).normalState();
	auto& bodyTextFilterClearImageElem = ctx->theme->getElement(WidgetElementId::TextInputFilterClearImage);
	auto& padding = widgetGetPadding();
	Font* useFont = fontGetCurrent(bodyElem->normalState().font);

	if (!ctx->widget.hasNextWidth)
	{
		ctx->widget.customWidth = ctx->layout.width/ctx->scale;
		ctx->widget.hasCustomWidth = true;
	}

	// use ptr as id
	ctx->id = genId(id);

	if (!ctx->widget.hasNextFocusable)
		widgetSetNextFocusable(true);

	addWidget(std::max(bodyElem->normalState().height, useFont ? useFont->getMetrics().height / ctx->scale : 0.0f));

	if (ctx->id == ctx->textInput.id)
		ctx->textInput.disabled = ctx->widget.disabled;

	// report edit end for the widget whose editor was dismissed by clicking outside
	if (ctx->textInput.changeEndedId == ctx->id)
	{
		if (ctx->textInput.changeEndedFrame == ctx->frameCount)
			ctx->widget.changeEnded = true;

		ctx->textInput.changeEndedId = 0;
	}

	// always run button behavior so hover state is updated even when focusChanged is set
	buttonBehavior(false, ctx->widget.focusable);

	if (ctx->widget.disabled && ctx->textInput.id == ctx->id)
	{
		ctx->widget.changeEnded = true;
		ctx->textInput.id = 0;
		ctx->textInput.editNow = false;
		ctx->textInput.disabled = false;
		ctx->textInput.composing = false;
		ctx->textInput.compositionText.clear();

		if (ctx->textInput.id == 0 && ctx->activeMultilineInputId == 0)
			ctx->settings.services.stopTextInput();

		ctx->widget.pressed = false;

		if (ctx->widget.captureId == ctx->id || ctx->widget.captureId == 0)
			windowReleaseCapture();
	}

	if (ctx->focusChanged
		&& ctx->id != ctx->widget.focusedId
		&& (ctx->textInput.id == ctx->id || ctx->frameStartTextInputId == ctx->id))
	{
		ctx->widget.changeEnded = true;

		if (ctx->textInput.id == ctx->id)
		{
			// focus moved away from this editor, stop the OS text input
			ctx->textInput.id = 0;
			ctx->textInput.editNow = false;
			ctx->textInput.composing = false;
			ctx->textInput.compositionText.clear();

			if (ctx->textInput.id == 0 && ctx->activeMultilineInputId == 0)
				ctx->settings.services.stopTextInput();
		}
	}

	auto bodyElemState = &bodyElem->normalState();
	bool isEditingThis =
		ctx->id == ctx->textInput.id
		&& ctx->widget.focused
		&& ctx->isActiveLayer()
		&& !ctx->widget.disabled;

	if (ctx->widget.disabled)
	{
		bodyElemState = &bodyElem->getState(WidgetStateType::Disabled);
	}
	else if (ctx->widget.focused)
	{
		bodyElemState = &bodyElem->getState(WidgetStateType::Focused);
	}

	auto clipRect = Rect(
		ctx->widget.rect.x + (bodyElemState->border + padding.x) * ctx->scale,
		ctx->widget.rect.y + (bodyElemState->border + padding.y) * ctx->scale,
		ctx->widget.rect.width - (bodyElemState->border + padding.x) * 2.0f * ctx->scale,
		ctx->widget.rect.height - (bodyElemState->border + padding.y) * 2.0f * ctx->scale);

	// show the clear image when requested by the flag or when a hint is provided,
	// and the current text is not empty
	bool showClearImage = (has(flags, TextInputFlags::ShowClearButton) || (defaultText && defaultText[0])) && text && text[0];

	// compute the clear-filter hit rect with the same shared rect used for drawing,
	// even when the field is not focused (processEvent is only called for active editor)
	if (showClearImage && !ctx->widget.disabled)
	{
		Rect clearFilterRc = textInputClearButtonRect(clipRect, bodyTextFilterClearImageElem.normalState(), padding, ctx->scale);
		ctx->textInput.clearFilterHovered = clearFilterRc.contains(ctx->mousePosition) && ctx->hoveringThisWindow && ctx->isActiveLayer();
	}
	else
	{
		ctx->textInput.clearFilterHovered = false;
	}

	// the selection and the caret share the same vertical extent, the theme can
	// enlarge it over the inner area for themes with a large body border
	f32 selectionHeightScale = bodyTextSelectionElem.currentStyle
		? bodyTextSelectionElem.currentStyle->getParameter("heightScale", 1.0f)
		: 1.0f;
	f32 highlightHeight = std::min(clipRect.height * selectionHeightScale, ctx->widget.rect.height);
	f32 highlightY = clipRect.y + (clipRect.height - highlightHeight) * 0.5f;

	const size_t maxHiddenCharLen = 1024;
	char hiddenPwdText[maxHiddenCharLen] = "";
	bool isEmptyText = false;
	char* textToDraw = (char*)text;
	Utf32String pwdStr;

	if (password)
	{
		if (!passwordChar)
			passwordChar = "*";

		ctx->settings.services.utf8To32(passwordChar, pwdStr);
	}

	ctx->textInput.editNow = false;

	if (ctx->event.type == InputEvent::Type::Key
		&& ctx->event.key.down
		&& ctx->widget.focused
		&& !ctx->widget.disabled)
	{
		if (ctx->event.key.code == KeyCode::Enter)
		{
			if (!ctx->textInput.id)
			{
				ctx->textInput.id = ctx->id;
				isEditingThis = true;
				ctx->textInput.editNow = true;
				ctx->textInput.selectAllOnFocus = true;
			}
			else
			{
				// commit the formatted edit text before closing the editor; the normal
				// writeback below only runs while isEditingThis remains true
				if (text && maxLength > 0)
				{
					memset((char*)text, 0, maxLength);
					ctx->settings.services.utf32To8NoAlloc(ctx->textInput.text.data(), (u32)ctx->textInput.text.size(), text, maxLength);
				}

				ctx->textInput.id = 0;
				ctx->textInput.editNow = false;
				ctx->textInput.composing = false;
				ctx->textInput.compositionText.clear();
				ctx->settings.services.stopTextInput();
				isEditingThis = false;
				ctx->widget.focusedId = 0;
				ctx->widget.changeEnded = true;
				ctx->widget.pressed = false;
			}
		}
		else if (ctx->event.key.code == KeyCode::Esc)
		{
			ctx->textInput.id = 0;
			ctx->textInput.editNow = false;
			ctx->textInput.composing = false;
			ctx->textInput.compositionText.clear();
			ctx->settings.services.stopTextInput();
			isEditingThis = false;
			ctx->widget.focusedId = 0;
			ctx->widget.changeEnded = true;
			ctx->widget.pressed = false;
		}
	}

	if (ctx->focusChanged
		&& ctx->id == ctx->widget.focusedId)
	{
		ctx->textInput.selectAllOnFocus = true;
		isEditingThis = ctx->isActiveLayer() && !ctx->widget.disabled;

		if (isEditingThis)
		{
			ctx->textInput.id = ctx->id;
			ctx->textInput.editNow = true;
			ctx->textInput.composing = false;
			ctx->textInput.compositionText.clear();
		}
	}

	if (ctx->widget.pressed
		&& ctx->widget.captureId == ctx->id
		&& ctx->id != ctx->textInput.id)
	{
		ctx->textInput.id = ctx->id;
		ctx->textInput.editNow = true;
		isEditingThis = true;
		ctx->textInput.selectAllOnFocus = true;
		ctx->textInput.firstMouseDown = true;
		ctx->textInput.mouseDownOnClear = ctx->textInput.clearFilterHovered;
	}

	// keep the active editor's layout state in sync every frame so moving or
	// resizing the window during editing does not leave stale hit-test geometry
	if (ctx->textInput.id == ctx->id)
	{
		ctx->textInput.themeElement = bodyElem;
		ctx->textInput.font = useFont;
		ctx->textInput.password = password;
		ctx->textInput.passwordCharUnicode = pwdStr;
		ctx->textInput.rect = ctx->widget.rect;
		ctx->textInput.clipRect = clipRect;
		ctx->textInput.maxTextLength = maxLength;
		ctx->textInput.flags = flags;
		ctx->textInput.disabled = ctx->widget.disabled;
	}

	if (ctx->textInput.editNow && ctx->textInput.id == ctx->id)
	{
		ctx->textInput.selectionActive = false;
		ctx->textInput.scrollOffset = 0;
		ctx->settings.services.utf8To32(text, ctx->textInput.text);
		ctx->settings.services.utf8To32(defaultText, ctx->textInput.defaultText);

		// the centered offset belongs to the previous editor until updated; refresh it
		// before hit-testing the click so caret placement uses this input's layout
		if (centerText)
		{
			f32 displayTextWidth = textInputDisplayWidth(useFont, password, ctx->textInput.text, pwdStr);
			ctx->textInput.textCenterOffset = std::max((clipRect.width - displayTextWidth) * 0.5f, 0.0f);
		}
		else
		{
			ctx->textInput.textCenterOffset = 0.0f;
		}

		if (!ctx->textInput.mouseDownOnClear
			&& ctx->textInput.selectAllOnFocus
			&& has(flags, TextInputFlags::AutoSelectAll))
		{
			ctx->textInput.selectAll();
		}
		else
		{
			ctx->textInput.selectionActive = false;

			if (ctx->widget.pressed && ctx->widget.captureId == ctx->id)
			{
				ctx->textInput.caretPosition = ctx->textInput.getCharIndexAtX(ctx->mousePosition.x);
				ctx->textInput.mouseDown = true;
				ctx->textInput.mouseDownSelectionBegin = ctx->textInput.caretPosition;
				ctx->textInput.mouseMoved = false;
				ctx->textInput.selectingWithMouse = false;
				windowSetCapture();
			}
			else
			{
				ctx->textInput.caretPosition = std::min(ctx->textInput.caretPosition, (i32)ctx->textInput.text.size());
				ctx->textInput.mouseDown = false;
				ctx->textInput.mouseMoved = false;
				ctx->textInput.selectingWithMouse = false;
			}

			ctx->textInput.selectionBegin = ctx->textInput.caretPosition;
			ctx->textInput.selectionEnd = ctx->textInput.caretPosition;
			ctx->textInput.computeScrollAmount();
		}

		// anchor the OS IME composition/candidate window at the caret position
		i32 caretIndex = std::min(ctx->textInput.caretPosition, (i32)ctx->textInput.text.size());
		Utf32String textToCaret(ctx->textInput.text.begin(), ctx->textInput.text.begin() + caretIndex);
		FontTextSize textToCaretSize;

		if (!password)
		{
			textToCaretSize = useFont ? useFont->computeTextSize(textToCaret) : FontTextSize();
		}
		else
		{
			textToCaretSize = useFont ? useFont->computeTextSize(pwdStr) : FontTextSize();
			textToCaretSize.width *= textToCaret.size();
		}

		i32 caretOffset = (i32)std::min(
			clipRect.x - ctx->widget.rect.x + ctx->textInput.textCenterOffset + textToCaretSize.width - ctx->textInput.scrollOffset,
			ctx->widget.rect.width);

		Rect rc;

		rc.x = ctx->widget.rect.x;
		rc.y = ctx->widget.rect.y;
		rc.width = ctx->widget.rect.width;
		rc.height = ctx->widget.rect.height;
		ctx->settings.services.startTextInput(ctx->lastHoveredNativeWindow, rc, caretOffset);
		bodyElemState = &bodyElem->getState(WidgetStateType::Focused);
		forceRepaint();
	}

	// if hovering the clear button prefer Arrow, otherwise show I-beam when hovering the text area.
	if (ctx->textInput.clearFilterHovered)
	{
		mouseCursorSetType(MouseCursorType::Arrow);
	}
	else if (ctx->widget.hovered)
	{
		mouseCursorSetType(MouseCursorType::IBeam);
	}

	// a caller can override the text color, used to flag invalid values while
	// they are being typed
	Color drawTextColor = textColor ? *textColor : bodyElemState->textColor;
	Color drawSelectedTextColor = textColor ? *textColor : bodyTextSelectedTextElemState.textColor;

	f32 textCenterOffset = 0.0f;

	if (centerText)
	{
		Utf32String displayText;

		if (isEditingThis)
			displayText = ctx->textInput.text;
		else
			ctx->settings.services.utf8To32(text ? text : "", displayText);

		f32 displayTextWidth = textInputDisplayWidth(useFont, password, displayText, pwdStr);
		textCenterOffset = std::max((clipRect.width - displayTextWidth) * 0.5f, 0.0f);
	}

	if (ctx->textInput.id == ctx->id)
		ctx->textInput.textCenterOffset = textCenterOffset;

	ctx->renderer.cmdSetColor(bodyElemState->color);

	Image* bodyImage = bodyElemState->image;

	if (ctx->widget.disabled && !bodyImage)
	{
		bodyImage = bodyElem->normalState().image;
	}

	ctx->renderer.cmdDrawImageBordered(bodyImage, bodyElemState->border, ctx->widget.rect, ctx->scale);
	ctx->renderer.cmdSetColor(drawTextColor);

	if (useFont)
		ctx->renderer.cmdSetFont(useFont);

	ctx->renderer.pushClipRect(clipRect);

	// the caret and selection span the whole input body, so draw them with the outer clip
	auto drawOuterRect = [&](const Rect& rect)
	{
		ctx->renderer.popClipRect();
		ctx->renderer.pushClipRect(ctx->widget.rect);
		ctx->renderer.cmdDrawFilledRectangle(rect);
		ctx->renderer.popClipRect();
		ctx->renderer.pushClipRect(clipRect);
	};

	if (isEditingThis)
	{
		i32 offs = std::clamp(ctx->textInput.caretPosition, 0, (i32)ctx->textInput.text.size());

		FontTextSize textToCursorSize;
		Utf32String textToCursor;

		textToCursor = Utf32String(
			ctx->textInput.text.begin(), ctx->textInput.text.begin() + offs);

		if (!password)
		{
			textToCursorSize = useFont ? useFont->computeTextSize(textToCursor) : FontTextSize();
		}
		else
		{
			textToCursorSize = useFont ? useFont->computeTextSize(pwdStr) : FontTextSize();
			textToCursorSize.width *= textToCursor.size();
		}

		const f32 cursorWidth = bodyTextCaretElemState.width;

		Rect cursorRect(
			clipRect.x + textToCursorSize.width - ctx->textInput.scrollOffset + textCenterOffset,
			highlightY,
			cursorWidth,
			highlightHeight);

		if (ctx->textInput.selectionActive && !ctx->textInput.composing)
		{
			i32 startSel = ctx->textInput.selectionBegin, endSel = ctx->textInput.selectionEnd, tmpSel;

			if (startSel > endSel)
			{
				tmpSel = startSel;
				startSel = endSel;
				endSel = tmpSel;
			}

			if (endSel > ctx->textInput.text.size())
				endSel = ctx->textInput.text.size();
			if (startSel > ctx->textInput.text.size())
				startSel = ctx->textInput.text.size();

			FontTextSize selectedTextSize;
			FontTextSize textToSelectionStartSize;

			Utf32String selectedText = Utf32String(ctx->textInput.text.begin() + startSel, ctx->textInput.text.begin() + endSel);
			Utf32String textToSelectionStart = Utf32String(ctx->textInput.text.begin(), ctx->textInput.text.begin() + startSel);

			if (!password)
			{
				selectedTextSize = useFont ? useFont->computeTextSize(selectedText) : FontTextSize();
				textToSelectionStartSize = useFont ? useFont->computeTextSize(textToSelectionStart) : FontTextSize();
			}
			else
			{
				selectedTextSize = useFont ? useFont->computeTextSize(pwdStr) : FontTextSize();
				textToSelectionStartSize = selectedTextSize;
				selectedTextSize.width *= selectedText.size();
				textToSelectionStartSize.width *= textToSelectionStart.size();
			}

			Rect selRect(
				clipRect.x + textToSelectionStartSize.width - ctx->textInput.scrollOffset + textCenterOffset,
				highlightY,
				selectedTextSize.width,
				highlightHeight);

			// draw selection rect
			ctx->renderer.cmdSetColor(bodyTextSelectionElemState.color);
			drawOuterRect(selRect);
		}

		// draw cursor/caret (during IME composition the caret is drawn at the OS cursor offset)
		if (!ctx->textInput.composing
			&& (!ctx->settings.textCaretBlinkEnable || (ctx->textInput.caretBlinkTimer >= 0 && ctx->textInput.caretBlinkTimer <= 1)))
		{
			ctx->renderer.cmdSetColor(bodyTextCaretElemState.color);
			drawOuterRect(cursorRect);
		}
	}

	if (isEditingThis)
	{
		size_t fullByteLength = utf8StringByteLength(ctx->textInput.text);

		memset((char*)text, 0, maxLength);
		ctx->settings.services.utf32To8NoAlloc(ctx->textInput.text.data(), ctx->textInput.text.size(), text, maxLength);

		// resync with the actual caller buffer when writeback had to truncate it
		if (maxLength > 0 && fullByteLength >= maxLength)
		{
			Utf32String reloaded;
			ctx->settings.services.utf8To32(text, reloaded);
			ctx->textInput.text = std::move(reloaded);

			auto clampIndex = [&](i32& index)
				{
					index = std::max(0, std::min(index, (i32)ctx->textInput.text.size()));
				};

			clampIndex(ctx->textInput.caretPosition);
			clampIndex(ctx->textInput.selectionBegin);
			clampIndex(ctx->textInput.selectionEnd);
			ctx->textInput.selectionActive = ctx->textInput.selectionActive
				&& ctx->textInput.selectionBegin != ctx->textInput.selectionEnd;
			ctx->textInput.computeScrollAmount();

			if (centerText)
			{
				f32 displayTextWidth = textInputDisplayWidth(useFont, password, ctx->textInput.text, pwdStr);
				textCenterOffset = std::max((clipRect.width - displayTextWidth) * 0.5f, 0.0f);
				ctx->textInput.textCenterOffset = textCenterOffset;
			}
		}
	}

	if (password && textToDraw)
	{
		u32 len = ctx->settings.services.utf8Length(textToDraw);
		buildMaskedString(hiddenPwdText, maxHiddenCharLen, passwordChar, len);
		textToDraw = hiddenPwdText;
	}

	if (textToDraw)
		isEmptyText = !strcmp(textToDraw, "");
	else
		isEmptyText = true;

	if (isEmptyText && defaultText)
	{
		textToDraw = (char*)defaultText;
		ctx->renderer.cmdSetColor(bodyTextDefaultElemState.textColor);
	}
	else
	{
		ctx->renderer.cmdSetColor(drawTextColor);
	}

	auto textRect = Rect(
		clipRect.x + textCenterOffset - (isEditingThis ? ctx->textInput.scrollOffset : 0),
		clipRect.y,
		clipRect.width,
		clipRect.height);

	// draw the actual text
	if (isEditingThis && ctx->textInput.composing && !ctx->textInput.compositionText.empty())
	{
		// draw the text in three segments: before caret, IME composition (underlined), after caret
		i32 caret = std::clamp(ctx->textInput.caretPosition, 0, (i32)ctx->textInput.text.size());
		i32 afterBegin = caret;

		if (ctx->textInput.selectionActive)
		{
			i32 startSel = std::clamp(std::min(ctx->textInput.selectionBegin, ctx->textInput.selectionEnd), 0, (i32)ctx->textInput.text.size());
			i32 endSel = std::clamp(std::max(ctx->textInput.selectionBegin, ctx->textInput.selectionEnd), 0, (i32)ctx->textInput.text.size());
			caret = startSel;
			afterBegin = endSel;
		}

		i32 compCursor = std::clamp(ctx->textInput.compositionCursorChars, 0, (i32)ctx->textInput.compositionText.size());

		Utf32String textBefore(ctx->textInput.text.begin(), ctx->textInput.text.begin() + caret);
		Utf32String textAfter(ctx->textInput.text.begin() + afterBegin, ctx->textInput.text.end());
		Utf32String compBeforeCursor(ctx->textInput.compositionText.begin(), ctx->textInput.compositionText.begin() + compCursor);

		char beforeUtf8[1024] = "";
		char compUtf8[1024] = "";
		char afterUtf8[1024] = "";
		char compBeforeCursorUtf8[1024] = "";

		if (!password)
		{
			ctx->settings.services.utf32To8NoAlloc(textBefore.data(), textBefore.size(), beforeUtf8, sizeof(beforeUtf8));
			ctx->settings.services.utf32To8NoAlloc(ctx->textInput.compositionText.data(), ctx->textInput.compositionText.size(), compUtf8, sizeof(compUtf8));
			ctx->settings.services.utf32To8NoAlloc(textAfter.data(), textAfter.size(), afterUtf8, sizeof(afterUtf8));
			ctx->settings.services.utf32To8NoAlloc(compBeforeCursor.data(), compBeforeCursor.size(), compBeforeCursorUtf8, sizeof(compBeforeCursorUtf8));
		}
		else
		{
			buildMaskedString(beforeUtf8, sizeof(beforeUtf8), passwordChar, textBefore.size());
			buildMaskedString(compUtf8, sizeof(compUtf8), passwordChar, ctx->textInput.compositionText.size());
			buildMaskedString(afterUtf8, sizeof(afterUtf8), passwordChar, textAfter.size());
			buildMaskedString(compBeforeCursorUtf8, sizeof(compBeforeCursorUtf8), passwordChar, compBeforeCursor.size());
		}

		FontTextSize beforeSize = useFont ? useFont->computeTextSize(beforeUtf8) : FontTextSize();
		FontTextSize compSize = useFont ? useFont->computeTextSize(compUtf8) : FontTextSize();
		FontTextSize compBeforeCursorSize = useFont ? useFont->computeTextSize(compBeforeCursorUtf8) : FontTextSize();

		const f32 compCursorWidth = bodyTextCaretElemState.width;

		f32 startX = textRect.x;

		if (beforeUtf8[0] != 0)
		{
			ctx->renderer.cmdSetColor(drawTextColor);
			ctx->renderer.cmdDrawTextInBox(beforeUtf8, Rect(startX, textRect.y, beforeSize.width, textRect.height), HAlignType::Left, VAlignType::Center, false, true);
		}

		// composition preview, underlined
		ctx->renderer.cmdSetColor(drawTextColor);
		ctx->renderer.cmdSetTextUnderline(true);
		ctx->renderer.cmdDrawTextInBox(compUtf8, Rect(startX + beforeSize.width, textRect.y, compSize.width, textRect.height), HAlignType::Left, VAlignType::Center, false, true);
		ctx->renderer.cmdSetTextUnderline(false);

		// caret follows the OS composition cursor offset
		Rect compCursorRect(
			clipRect.x + beforeSize.width + compBeforeCursorSize.width - ctx->textInput.scrollOffset + textCenterOffset,
			highlightY,
			compCursorWidth,
			highlightHeight);

		if (!ctx->settings.textCaretBlinkEnable || (ctx->textInput.caretBlinkTimer >= 0 && ctx->textInput.caretBlinkTimer <= 1))
		{
			ctx->renderer.cmdSetColor(bodyTextCaretElemState.color);
			drawOuterRect(compCursorRect);
		}

		if (afterUtf8[0] != 0)
		{
			ctx->renderer.cmdSetColor(drawTextColor);
			ctx->renderer.cmdDrawTextInBox(afterUtf8, Rect(startX + beforeSize.width + compSize.width, textRect.y, textRect.width, textRect.height), HAlignType::Left, VAlignType::Center, false, true);
		}
	}
	else if (isEditingThis && ctx->textInput.selectionActive && !isEmptyText)
	{
		// draw text in segments: before selection, selected, after selection
		i32 startSel = ctx->textInput.selectionBegin;
		i32 endSel = ctx->textInput.selectionEnd;
		if (startSel > endSel)
		{
			std::swap(startSel, endSel);
		}
		startSel = std::clamp(startSel, 0, (i32)ctx->textInput.text.size());
		endSel = std::clamp(endSel, 0, (i32)ctx->textInput.text.size());

		if (startSel < endSel)
		{
			Utf32String textBeforeSel(ctx->textInput.text.begin(), ctx->textInput.text.begin() + startSel);
			Utf32String selectedText(ctx->textInput.text.begin() + startSel, ctx->textInput.text.begin() + endSel);
			Utf32String textAfterSel(ctx->textInput.text.begin() + endSel, ctx->textInput.text.end());

			char beforeSelUtf8[1024] = "";
			char selectedUtf8[1024] = "";
			char afterSelUtf8[1024] = "";

			if (!password)
			{
				ctx->settings.services.utf32To8NoAlloc(textBeforeSel.data(), textBeforeSel.size(), beforeSelUtf8, 1024);
				ctx->settings.services.utf32To8NoAlloc(selectedText.data(), selectedText.size(), selectedUtf8, 1024);
				ctx->settings.services.utf32To8NoAlloc(textAfterSel.data(), textAfterSel.size(), afterSelUtf8, 1024);
			}
			else
			{
				// build password-masked strings for each segment
				buildMaskedString(beforeSelUtf8, sizeof(beforeSelUtf8), passwordChar, textBeforeSel.size());
				buildMaskedString(selectedUtf8, sizeof(selectedUtf8), passwordChar, selectedText.size());
				buildMaskedString(afterSelUtf8, sizeof(afterSelUtf8), passwordChar, textAfterSel.size());
			}

			FontTextSize beforeSize = useFont ? useFont->computeTextSize(beforeSelUtf8) : FontTextSize();
			FontTextSize selSize = useFont ? useFont->computeTextSize(selectedUtf8) : FontTextSize();

			f32 startX = textRect.x;

			// draw text before selection
			if (beforeSelUtf8[0] != 0)
			{
				ctx->renderer.cmdSetColor(drawTextColor);
				ctx->renderer.cmdDrawTextInBox(beforeSelUtf8, Rect(startX, textRect.y, beforeSize.width, textRect.height), HAlignType::Left, VAlignType::Center, false, true);
			}

			// draw selected text
			ctx->renderer.cmdSetColor(drawSelectedTextColor);
			ctx->renderer.cmdDrawTextInBox(selectedUtf8, Rect(startX + beforeSize.width, textRect.y, selSize.width, textRect.height), HAlignType::Left, VAlignType::Center, false, true);

			// draw text after selection
			if (afterSelUtf8[0] != 0)
			{
				ctx->renderer.cmdSetColor(drawTextColor);
				ctx->renderer.cmdDrawTextInBox(afterSelUtf8, Rect(startX + beforeSize.width + selSize.width, textRect.y, textRect.width, textRect.height), HAlignType::Left, VAlignType::Center, false, true);
			}
		}
		else
		{
			// no actual selection, draw normally
			ctx->renderer.cmdDrawTextInBox(textToDraw, textRect, HAlignType::Left, VAlignType::Center, false, true);
		}
	}
	else
	{
		ctx->renderer.cmdDrawTextInBox(textToDraw, textRect, HAlignType::Left, VAlignType::Center, false, true);
	}

	// draw clear image only when visible
	if (showClearImage)
	{
		// use hoveredState when clearFilterHovered is true, otherwise normalState.
		ThemeElement::State* state = nullptr;

		if (!ctx->widget.disabled && ctx->textInput.clearFilterHovered)
			state = &bodyTextFilterClearImageElem.hoveredState();
		else
			state = &bodyTextFilterClearImageElem.normalState();

		Rect clearFilterRc = textInputClearButtonRect(clipRect, bodyTextFilterClearImageElem.normalState(), padding, ctx->scale);

		ctx->renderer.cmdSetColor(state->color);
		ctx->renderer.cmdDrawImage(state->image,
			Point(clearFilterRc.x, clearFilterRc.y),
			ctx->scale);
	}

	ctx->renderer.popClipRect();

	if (ctx->widget.focusable)
		widgetSetFocusable();

	if (ctx->settings.textCaretBlinkSpeed > 0 && ctx->widget.focused)
	{
		// this will work even if deltaTime is always zero, caret wont blink ever
		// dt zero happens when UI is not drawn continuously
		ctx->textInput.caretBlinkTimer += ctx->settings.deltaTime * ctx->settings.textCaretBlinkSpeed;

		if (ctx->textInput.caretBlinkTimer > 2.0f)
		{
			ctx->textInput.caretBlinkTimer = 0;
		}
	}

	bool changed = ctx->textInput.textChanged
		&& (ctx->id == ctx->textInput.id || ctx->id == ctx->frameStartTextInputId);

	if (changed)
		ctx->textInput.textChanged = false;

	return changed;
}

void textInputStartEdit(const char* id)
{
	WidgetId widgetId = genId(id);

	ctx->widget.focusedId = widgetId;
	ctx->focusChanged = true;
	ctx->textInput.id = widgetId;
}

}