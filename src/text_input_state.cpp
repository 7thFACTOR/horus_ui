#include "text_input_state.h"
#include "util.h"
#include "font.h"
#include "context.h"
#include "theme.h"
#include <algorithm>

namespace hui
{
static bool asciiIsSpace(u32 c)
{
	return c == ' ' || (c >= '\t' && c <= '\r');
}

static bool asciiIsDigit(u32 c)
{
	return c >= '0' && c <= '9';
}

static bool asciiIsHexDigit(u32 c)
{
	return asciiIsDigit(c)
		|| (c >= 'a' && c <= 'f')
		|| (c >= 'A' && c <= 'F');
}

static bool asciiIsLower(u32 c)
{
	return c >= 'a' && c <= 'z';
}

static u32 asciiToUpper(u32 c)
{
	return asciiIsLower(c) ? c - ('a' - 'A') : c;
}

Rect textInputClearButtonRect(const Rect& clipRect, const ThemeElement::State& elemState, const Point& padding, f32 scale)
{
	Rect rc;
	f32 imgW = elemState.image ? elemState.image->width * scale : 0.0f;
	f32 imgH = elemState.image ? elemState.image->height * scale : 0.0f;

	rc.x = clipRect.right() - (elemState.border + padding.x) * scale - imgW;
	rc.y = clipRect.y + (clipRect.height - imgH) / 2.0f;
	rc.width = imgW;
	rc.height = imgH;

	return rc;
}

TextInputState::TextInputState()
{}

bool TextInputState::processEvent(const InputEvent& ev)
{
	textChanged = false;
	clearFilterHovered = false;

	if (!id || disabled)
	{
		return false;
	}

	Point mousePos = ctx->mousePosition;

	if (ev.type == InputEvent::Type::MouseDown
		|| ev.type == InputEvent::Type::MouseUp
		|| ev.type == InputEvent::Type::MouseMove
		|| ev.type == InputEvent::Type::MouseWheel)
	{
		mousePos = ev.mouse.point;
	}

	bool showClearImage = (has(flags, TextInputFlags::ShowClearButton) || !defaultText.empty())
		&& !text.empty();

	// only compute the clear-filter hit rect when the clear image is actually shown
	if (showClearImage && ctx->hoveringThisWindow)
	{
		auto& bodyTextFilterClearImageElemState = ctx->theme->getElement(WidgetElementId::TextInputFilterClearImage).normalState();
		Rect clearFilterRc = textInputClearButtonRect(clipRect, bodyTextFilterClearImageElemState, widgetGetPadding(), ctx->scale);
		clearFilterHovered = clearFilterRc.contains(mousePos);
	}

	if (ev.type == InputEvent::Type::MouseDown)
	{
		if (ev.mouse.button != MouseButton::Left)
			return false;

		// we're out, no more text editing
		if (!rect.contains(ev.mouse.point))
		{
			const bool ownsCapture = ctx->widget.captureId == id;

			changeEndedId = id;
			changeEndedFrame = ctx->frameCount;
			id = 0;
			composing = false;
			compositionText.clear();
			ctx->settings.services.stopTextInput();

			if (ownsCapture)
			{
				ctx->widget.captureId = 0;
				windowReleaseCapture();
			}

			return false;
		}

		mouseDown = true;
		mouseDownOnClear = clearFilterHovered;
		caretPosition = getCharIndexAtX(ev.mouse.point.x);
		mouseDownSelectionBegin = caretPosition;
		mouseMoved = false;
		selectionBegin = selectionEnd = caretPosition;
		selectionActive = false;
		selectingWithMouse = false;
		computeScrollAmount();
		windowSetCapture();
	}
	else if (ev.type == InputEvent::Type::MouseUp
		&& ev.mouse.button == MouseButton::Left)
	{
		computeScrollAmount();

		if (ctx->widget.captureId == id)
			windowReleaseCapture();

		if (!mouseMoved && firstMouseDown && !selectingWithMouse)
		{
			if (has(flags, TextInputFlags::AutoSelectAll) && selectAllOnFocus)
				selectAll();
			firstMouseDown = false;
		}

		// only clear on a left MouseUp when both press and release hit the clear button
	if (mouseDown && mouseDownOnClear && clearFilterHovered
		&& !disabled && ev.type == InputEvent::Type::MouseUp && ev.mouse.button == MouseButton::Left)
	{
		clearText();
		textChanged = true;
	}

		mouseDown = false;
		mouseDownOnClear = false;
		selectingWithMouse = false;
	}
	else if (ev.type == InputEvent::Type::MouseMove
		&& ev.window == ctx->settings.services.getFocusedWindow())
	{
		auto chrPos = getCharIndexAtX(ev.mouse.point.x);

		if (mouseDown)
		{
			mouseDown = false;

			if (abs(chrPos - caretPosition))
				mouseMoved = true;

			selectingWithMouse = true;
		}

		if (selectingWithMouse)
		{
			selectionEnd = caretPosition = chrPos;
			selectionActive = selectionBegin != selectionEnd;
			computeScrollAmount();
		}
	}
	else if (ev.type == InputEvent::Type::WindowLostFocus)
	{
		mouseDown = false;
		mouseDownOnClear = false;
		mouseMoved = false;
		selectingWithMouse = false;
		selectionActive = false;

		if (ctx->widget.captureId == id)
		{
			ctx->widget.captureId = 0;
			windowReleaseCapture();
		}
	}

	if (ev.type == InputEvent::Type::MouseDown
		&& ev.mouse.clickCount == 2)
	{
		if (ev.mouse.button == MouseButton::Left)
		{
			deselect();
			caretPosition = getCharIndexAtX(ev.mouse.point.x);

			if (caretPosition < 0)
				caretPosition = 0;
			if (caretPosition > (i32)text.size())
				caretPosition = (i32)text.size();

			selectionBegin = selectionEnd = caretPosition;
			selectionActive = false;

			if (!text.empty() && caretPosition < (i32)text.size())
			{
				selectionActive = true;

				// select a word
				while (caretPosition >= 0 && text.size() > caretPosition)
				{
					if (text[caretPosition] == ' ')
					{
						selectionBegin = caretPosition;
						break;
					}

					caretPosition--;
				}

				if (caretPosition < 0)
				{
					caretPosition = 0;
					selectionBegin = 0;
				}

				if (caretPosition < text.size())
				{
					if (text[caretPosition] == ' ')
					{
						caretPosition++;
						selectionBegin++;
					}
				}

				while (caretPosition < text.size())
				{
					if (text[caretPosition] == ' ')
					{
						selectionEnd = caretPosition;
						break;
					}

					caretPosition++;
				}

				if (caretPosition == text.size())
				{
					selectionEnd = caretPosition;
				}
			}
		}
	}

	if (ev.type == InputEvent::Type::MouseDown
		&& ev.mouse.clickCount == 3)
	{
		if (ev.mouse.button == MouseButton::Left)
		{
			selectAll();
		}
	}

	if (ev.type == InputEvent::Type::Text)
	{
		caretBlinkTimer = 0;
		Utf32String txt;

		// the OS commits the composition, clear the preview before inserting the final text
		composing = false;
		compositionText.clear();
		ctx->settings.services.utf8To32(ev.text.text, txt);
		formatValue(txt);
		insertTextAtCaret(txt);
		computeScrollAmount();
	}
	else if (ev.type == InputEvent::Type::TextEditing)
	{
		caretBlinkTimer = 0;

		ctx->settings.services.utf8To32(ev.text.text, compositionText);
		compositionCursorChars = utf8ByteOffsetToCharIndex(ev.text.text, ev.text.start);
		compositionSelectChars = utf8ByteOffsetToCharIndex(ev.text.text, ev.text.start + ev.text.length) - compositionCursorChars;
		composing = !compositionText.empty();
	}
	else if (ev.type == InputEvent::Type::Key)
	{
		caretBlinkTimer = 0;
		if (ev.key.down)
		{
			if (ev.key.code == KeyCode::Enter)
			{
				formatValue(text);
				textChanged = true;
			}
		}

		processKeyEvent(ev);
	}

	return true;
}

void TextInputState::deleteSelection()
{
	Utf32String str1, str2;
	i32 textSize = (i32)text.size();
	i32 startSel = std::max(0, std::min(selectionBegin, textSize));
	i32 endSel = std::max(0, std::min(selectionEnd, textSize));
	i32 tmpSel;

	if (startSel > endSel)
	{
		tmpSel = startSel;
		startSel = endSel;
		endSel = tmpSel;
	}

	if (startSel == endSel)
	{
		caretPosition = startSel;
		selectionBegin = selectionEnd = caretPosition;
		selectionActive = false;
		return;
	}

	if (!text.empty() && startSel < endSel)
	{
		text.erase(text.begin() + startSel, text.begin() + endSel);
	}

	startSel = startSel < text.size() ? startSel : text.size();
	caretPosition = startSel;
	selectionBegin = selectionEnd = caretPosition;
	selectionActive = false;
	textChanged = true;
}

Utf32String TextInputState::getSelection()
{
	if (selectionActive)
	{
		i32 textSize = (i32)text.size();
		i32 startSel = std::max(0, std::min(selectionBegin, textSize));
		i32 endSel = std::max(0, std::min(selectionEnd, textSize));
		i32 tmpSel;

		if (startSel > endSel)
		{
			tmpSel = startSel;
			startSel = endSel;
			endSel = tmpSel;
		}

		if (!text.empty() && startSel < endSel)
		{
			Utf32String str(text.begin() + startSel, text.begin() + endSel);
			return str;
		}
	}

	return Utf32String();
}

void TextInputState::clearText()
{
	text.clear();
	selectionBegin = selectionEnd = caretPosition = 0;
	selectionActive = false;
	scrollOffset = 0;
	textChanged = true;
}

void TextInputState::processKeyEvent(const InputEvent& ev)
{
	if (ev.type != InputEvent::Type::Key)
		return;

	if (ev.key.code == KeyCode::None)
		return;

	// only key downs
	if (!ev.key.down)
		return;

	else if (ev.key.code == KeyCode::ArrowLeft)
	{
		i32 oldCaretPos = caretPosition;

		if (has(ev.key.modifiers, KeyModifiers::Control))
		{
			// word jump left
			// 1. skip preceding whitespace
			while (caretPosition > 0 && caretPosition <= text.size() && asciiIsSpace(text[caretPosition - 1]))
			{
				caretPosition--;
			}
			// 2. skip preceding non-whitespace
			while (caretPosition > 0 && caretPosition <= text.size() && !asciiIsSpace(text[caretPosition - 1]))
			{
				caretPosition--;
			}
		}
		else
		{
			caretPosition--;
		}

		if (caretPosition < 0)
			caretPosition = 0;

		// do we select ?
		if (!!(ev.key.modifiers & KeyModifiers::Shift))
		{
			if (!selectionActive)
			{
				selectionActive = true;
				selectionBegin = oldCaretPos; // start from where we were
				selectionEnd = caretPosition;
			}
			else
			{
				selectionEnd = caretPosition;
			}
		}
		else
		{
			selectionActive = false;
		}
	}
	else if (ev.key.code == KeyCode::ArrowRight)
	{
		i32 oldCaretPos = caretPosition;

		if (has(ev.key.modifiers, KeyModifiers::Control))
		{
			// word jump right
			// 1. skip succeeding non-whitespace
			while (caretPosition < text.size() && !asciiIsSpace(text[caretPosition]))
			{
				caretPosition++;
			}
			// 2. skip succeeding whitespace
			while (caretPosition < text.size() && asciiIsSpace(text[caretPosition]))
			{
				caretPosition++;
			}
		}
		else
		{
			caretPosition++;
		}

		if (caretPosition > text.size())
			caretPosition = text.size();

		// do we select ?
		if (!!(ev.key.modifiers & KeyModifiers::Shift))
		{
			if (!selectionActive)
			{
				selectionActive = true;
				selectionBegin = oldCaretPos; // start from where we were
				selectionEnd = caretPosition;
			}
			else
			{
				selectionEnd = caretPosition;
			}
		}
		else
		{
			selectionActive = false;
		}
	}
	else if (ev.key.code == KeyCode::Delete)
	{
		if (selectionActive && selectionBegin != selectionEnd)
		{
			deleteSelection();
		}
		else
		{
			selectionActive = false;

			if (!text.empty() && text.size() > caretPosition)
			{
				text.erase(text.begin() + caretPosition);
				textChanged = true;
			}
		}
	}
	else if (ev.key.code == KeyCode::Backspace)
	{
		if (selectionActive && selectionBegin != selectionEnd)
		{
			deleteSelection();
		}
		else
		{
			selectionActive = false;

			if (!text.empty())
			{
				if (caretPosition > 0)
				{
					i32 newCaretPos = caretPosition;

					newCaretPos--;

					if (caretPosition >= text.size())
						newCaretPos = text.size() - 1;

					text.erase(text.begin() + newCaretPos);
					--caretPosition;
					textChanged = true;
				}

				if (caretPosition < 0)
					caretPosition = 0;
			}

			if (caretPosition < 0)
			{
				caretPosition = 0;
			}
		}
	}
	else if (ev.key.code == KeyCode::End || ev.key.code == KeyCode::ArrowDown)
	{
		// do we select ?
		if (has(ev.key.modifiers, KeyModifiers::Shift))
		{
			if (!selectionActive)
			{
				selectionActive = true;
				selectionBegin = caretPosition;
				selectionEnd = text.size();
			}
			else
			{
				selectionEnd = text.size();
			}
		}
		else
		{
			selectionActive = false;
		}

		caretPosition = text.size();
	}
	else if (ev.key.code == KeyCode::Home || ev.key.code == KeyCode::ArrowUp)
	{
		// do we select ?
		if (has(ev.key.modifiers, KeyModifiers::Shift))
		{
			if (!selectionActive)
			{
				selectionActive = true;
				selectionBegin = caretPosition;
				selectionEnd = 0;
			}
			else
			{
				selectionEnd = 0;
			}
		}
		else
		{
			selectionActive = false;
		}

		caretPosition = 0;
		scrollOffset = 0;
	}
	else if (ev.key.code == KeyCode::A && !!(ev.key.modifiers & KeyModifiers::Control))
	{
		selectAll();
	}
	else if (!password && ev.key.code == KeyCode::C && !!(ev.key.modifiers & KeyModifiers::Control))
	{
		Utf32String str = getSelection();

		if (!str.empty())
		{
			char* tmpStr = 0;

			if (ctx->settings.services.utf32To8(str, &tmpStr))
			{
				clipboardSetText(tmpStr);
				delete[] tmpStr;
			}
		}
	}
	else if (ev.key.code == KeyCode::V && !!(ev.key.modifiers & KeyModifiers::Control))
	{
		static const u32 maxTextSize = 2048;
		char tmpStr[maxTextSize] = {};
		Utf32String utf32Str;

		if (clipboardGetText(tmpStr, maxTextSize - 1))
		{
			tmpStr[maxTextSize - 1] = 0;

			if (ctx->settings.services.utf8To32(tmpStr, utf32Str))
			{
				formatValue(utf32Str);

				if (!utf32Str.empty())
				{
					i32 textSize = (i32)text.size();
					i32 startSel = 0;
					i32 endSel = 0;

					if (selectionActive)
					{
						startSel = std::max(0, std::min(std::min(selectionBegin, selectionEnd), textSize));
						endSel = std::max(0, std::min(std::max(selectionBegin, selectionEnd), textSize));
					}

					size_t remainingBytes = utf8StringByteLength(text) - utf8StringByteLength(text, startSel, endSel);
					size_t insertBytes = utf8StringByteLength(utf32Str);

					if (remainingBytes + insertBytes < maxTextLength)
					{
						if (selectionActive)
							deleteSelection();

						i32 offs = std::max(0, std::min(caretPosition, (i32)text.size()));
						text.insert(text.begin() + offs, utf32Str.begin(), utf32Str.end());
						caretPosition = offs + (i32)utf32Str.size();
						textChanged = true;
					}
				}
			}
		}
	}
	else if (!password && ev.key.code == KeyCode::X && !!(ev.key.modifiers & KeyModifiers::Control))
	{
		Utf32String str = getSelection();

		if (selectionActive && !str.empty())
		{
			deleteSelection();

			char* str8 = 0;

			if (ctx->settings.services.utf32To8(str, &str8))
			{
				clipboardSetText(str8);
				delete[] str8;
				textChanged = true;
			}
		}
	}

	if (caretPosition < 0)
		caretPosition = 0;
	else if (caretPosition > (i32)text.size())
		caretPosition = (i32)text.size();

	if (selectionBegin < 0)
		selectionBegin = 0;
	else if (selectionBegin > (i32)text.size())
		selectionBegin = (i32)text.size();

	if (selectionEnd < 0)
		selectionEnd = 0;
	else if (selectionEnd > (i32)text.size())
		selectionEnd = (i32)text.size();

	computeScrollAmount();
}

void TextInputState::insertTextAtCaret(const Utf32String& newText)
{
	if (newText.empty())
	{
		return;
	}

	if (selectionActive)
	{
		i32 textSize = (i32)text.size();
		i32 startSel = std::max(0, std::min(std::min(selectionBegin, selectionEnd), textSize));
		i32 endSel = std::max(0, std::min(std::max(selectionBegin, selectionEnd), textSize));
		size_t remainingBytes = utf8StringByteLength(text) - utf8StringByteLength(text, startSel, endSel);
		size_t insertBytes = utf8StringByteLength(newText);

		if (remainingBytes + insertBytes >= maxTextLength)
			return;

		deleteSelection();
	}
	else
	{
		size_t remainingBytes = utf8StringByteLength(text);
		size_t insertBytes = utf8StringByteLength(newText);

		if (remainingBytes + insertBytes >= maxTextLength)
			return;
	}

	i32 offs = std::max(0, std::min(caretPosition, (i32)text.size()));
	text.insert(text.begin() + offs, newText.begin(), newText.end());
	caretPosition += newText.size();
	textChanged = true;
	selectionActive = false;
}

i32 TextInputState::getCharIndexAtX(f32 xPos)
{
	FontTextSize rcCurrentRange, rcLastChar;
	Utf32String subStr, lastChar;
	i32 pos = 0;

	xPos += scrollOffset;
	xPos -= textCenterOffset;

	Font* font = this->font ? this->font : (ctx->theme ? ctx->theme->getElement(WidgetElementId::TextInputBody).normalState().font : nullptr);

	if (!font)
	{
		return 0;
	}

	//TODO: optimize, slow on long text
	for (size_t i = 0; i <= text.size(); ++i)
	{
		subStr = Utf32String(text.begin(), text.begin() + i);

		if (subStr.size() >= 1)
		{
			lastChar = Utf32String(subStr.begin() + (subStr.size() - 1), subStr.end());

			if (!password)
			{
				rcLastChar = font->computeTextSize(lastChar.data(), 1);
			}
			else
			{
				rcLastChar = font->computeTextSize(passwordCharUnicode.data(), (u32)passwordCharUnicode.size());
			}
		}
		else
		{
			rcLastChar.width = 0;
		}

		if (!password)
		{
			rcCurrentRange = font->computeTextSize(subStr.data(), (u32)subStr.size());
		}
		else
		{
			rcCurrentRange = font->computeTextSize(passwordCharUnicode.data(), passwordCharUnicode.size());
			rcCurrentRange.width *= subStr.size();
		}

		bool passed = false;

		// if X is to the left of the middle of last char
		if (((clipRect.x + rcCurrentRange.width) - rcLastChar.width / 2.0f) >= xPos)
		{
			pos = i - 1;
			passed = true;
		}
		// if X is on the right of the middle of last char
		else if (clipRect.x + rcCurrentRange.width >= xPos)
		{
			pos = i;
			passed = true;
		}

		if (passed)
		{
			if (pos < 0)
				pos = 0;

			if (pos > text.size())
				pos = text.size();

			return pos;
		}
	}

	return text.size();
}

void TextInputState::computeScrollAmount()
{
	Utf32String tmpStr = Utf32String(text.begin(), text.begin() + caretPosition);
	FontTextSize textSizeToCaret;

	Font* font = this->font ? this->font : (ctx->theme ? ctx->theme->getElement(WidgetElementId::TextInputBody).normalState().font : nullptr);

	if (!font)
	{
		return;
	}

	if (!password)
	{
		textSizeToCaret = font->computeTextSize(tmpStr.data(), (u32)tmpStr.size());
	}
	else
	{
		textSizeToCaret = font->computeTextSize(passwordCharUnicode.data(), passwordCharUnicode.size());
		textSizeToCaret.width *= tmpStr.size();
	}

	f32 absCursorPosX = clipRect.x + textCenterOffset + textSizeToCaret.width - scrollOffset;

	if (absCursorPosX < clipRect.x)
	{
		scrollOffset -= (clipRect.x - absCursorPosX) + ctx->settings.textScrollStepAmount;
	}
	else if (absCursorPosX > clipRect.right())
	{
		scrollOffset += absCursorPosX - clipRect.right() + ctx->settings.textScrollStepAmount;
	}

	if (scrollOffset < 0)
	{
		scrollOffset = 0;
	}
}

void TextInputState::formatValue(Utf32String& value)
{
	// single-line fields never keep line break characters from pasted or composed text
	for (auto iter = value.begin(); iter != value.end();)
	{
		if (*iter == '\r' || *iter == '\n')
			iter = value.erase(iter);
		else
			iter++;
	}

	if (has(flags, TextInputFlags::UnsignedOnly))
	{
		std::vector<u32>::iterator iter = value.begin();

		while (iter != value.end())
		{
			if (!asciiIsDigit(*iter))
			{
				iter = value.erase(iter);
				continue;
			}

			iter++;
		}
	}
	else if (has(flags, TextInputFlags::NumericOnly))
	{
		std::vector<u32>::iterator iter = value.begin();

		while (iter != value.end())
		{
			if (!asciiIsDigit(*iter)
				&& *iter != '.' && *iter != ','
				&& *iter != '-' && *iter != 'e'
				&& *iter != 'E' && *iter != '+')
			{
				iter = value.erase(iter);
				continue;
			}

			iter++;
		}
	}
	else if (has(flags, TextInputFlags::HexOnly))
	{
		std::vector<u32>::iterator iter = value.begin();

		while (iter != value.end())
		{
			if (!asciiIsHexDigit(*iter))
			{
				iter = value.erase(iter);
				continue;
			}

			if (asciiIsLower(*iter))
			{
				*iter = asciiToUpper(*iter);
				continue;
			}

			iter++;
		}
	}
}

}
