#pragma once
#include "types.h"

namespace hui
{
struct TextInputState
{
	WidgetId id = 0;
	WidgetId changeEndedId = 0;
	u32 changeEndedFrame = 0;
	bool mouseDownOnClear = false;
	bool disabled = false;
	bool editNow = false;

	struct EditKeyShiftInfo
	{
		EditKeyShiftInfo(char chr = 0, char shiftedChar = 0)
		{
			charCode = chr;
			shiftedCharCode = shiftedChar;
		}

		u32 charCode, shiftedCharCode;
	};

	TextInputState();

	void selectAll() { selectionBegin = 0; selectionEnd = text.size(); selectionActive = true; caretPosition = text.size(); selectAllOnFocus = false; }
	void deselect() { selectionBegin = 0; selectionEnd = 0; selectionActive = false; }
	void deleteSelection();
	Utf32String getSelection();
	void clearText();
	void insertTextAtCaret(const Utf32String& newText);
	bool processEvent(const InputEvent& ev);
	void processKeyEvent(const InputEvent& ev);
	i32 getCharIndexAtX(f32 aX);
	void computeScrollAmount();
	void formatValue(Utf32String& value);

	struct ThemeElement* themeElement = nullptr;
	struct Font* font = nullptr;
	Rect rect;
	Rect clipRect;
	Utf32String text;
	Utf32String defaultText;
	TextInputFlags flags = TextInputFlags::None;
	u32 decimalPlaces = 2;
	i32 selectionBegin = 0;
	i32 mouseDownSelectionBegin = 0;
	i32 selectionEnd = 0;
	f32 scrollOffset = 0;
	f32 textCenterOffset = 0;
	i32 caretPosition = 0;
	bool firstMouseDown = true;
	bool mouseDown = false;
	bool mouseMoved = false;
	bool selectionActive = false;
	bool selectingWithMouse = false;
	bool selectAllOnFocus = true;
	bool textChanged = false;
	bool clearFilterHovered = false;
	u32 maxTextLength = 0;
	bool password = false;
	Utf32String passwordCharUnicode;
	f32 caretBlinkTimer = 0;

	// IME composition (in-progress text reported by the OS input method)
	Utf32String compositionText;
	i32 compositionCursorChars = 0;
	i32 compositionSelectChars = 0;
	bool composing = false;
};

}