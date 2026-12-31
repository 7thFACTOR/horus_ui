#define NOMINMAX
#include "sdl3_input.h"
#include <string.h>
#include <SDL3/SDL_main.h>
#include <SDL3/SDL_vulkan.h>
#ifdef __EMSCRIPTEN__
#include <GLES3/gl3.h>
#else
#include <glad/gl.h>
#endif
#include <algorithm>

#ifdef _LINUX
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/Xatom.h>
#include <X11/extensions/shape.h>
#include <stdio.h>
// X11 defines None, which clashes with hui::KeyCode::None
#undef None
#endif

namespace hui
{
extern void resizeSwapchainForSdlWindowDx11(struct SdlWindowProxy* proxy);
extern void resizeSwapchainForSdlWindowDx12(struct SdlWindowProxy* proxy);
extern void resizeSwapchainForSdlWindowVk(void* sdlWindow);
extern void destroyWindowDx11(struct SdlWindowProxy* proxy);
extern void destroyWindowDx12(struct SdlWindowProxy* proxy);
extern void shutdownOpenGL(Services& services);

struct Sdl3InputContext
{
	bool addedMouseMove = false; /// we only want the first mouse move because otherwise we'll get way too many mouse move events in the queue
	bool ownsGlContext = false; // true if it created the OpenGL context
	bool gladLoaded = false; // true once gladLoadGL succeeded
	bool ownsSdlInit = false; // true if the SDL init happened here
	SDL_Cursor* cursors[SDL_SYSTEM_CURSOR_COUNT] = { nullptr };
	std::vector<SdlWindowProxy*> windows;
	std::vector<SDL_Cursor*> customCursors;
	std::vector<SDL_Surface*> customCursorSurfaces;
	SDL_Window* textInputWindow = nullptr;
	SdlWindowProxy* focusedWindow = nullptr;
	SdlWindowProxy* hoveredWindow = nullptr;
	SdlWindowProxy* currentWindow = nullptr;
	u32 lastTime = SDL_GetTicks();
	f32 deltaTime = 0;
	bool sizeChanged = false;
	Sdl3InitParams initParams;
};

static Sdl3InputContext* sdl3InputContext = nullptr;

#ifdef _WINDOWS
// make the window click-through on Windows
static void makeWindowClickThrough_Windows(SDL_Window* window) {
	HWND hwnd = (HWND)SDL_GetPointerProperty(SDL_GetWindowProperties(window), SDL_PROP_WINDOW_WIN32_HWND_POINTER, NULL);
	if (!hwnd) {
		printf("Failed to get native window handle: %s\n", SDL_GetError());
		return;
	}
	
	LONG style = GetWindowLong(hwnd, GWL_EXSTYLE);
	SetWindowLong(hwnd, GWL_EXSTYLE, style | WS_EX_LAYERED | WS_EX_TRANSPARENT);
	SetWindowPos(hwnd, HWND_TOP, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
}

#endif

#ifdef _LINUX
// make the window click-through on Linux (X11)
static void makeWindowClickThrough_Linux(SDL_Window* sdlwindow)
{
	auto window = (long unsigned int)SDL_GetNumberProperty(SDL_GetWindowProperties(sdlwindow), SDL_PROP_WINDOW_X11_WINDOW_NUMBER, 0);
	auto display = (Display*)SDL_GetPointerProperty(SDL_GetWindowProperties(sdlwindow), SDL_PROP_WINDOW_X11_DISPLAY_POINTER, NULL);

	if (!window || !display)
	{
		printf("Failed to get native X11 window handle: %s\n", SDL_GetError());
		return;
	}

	int opcode, eventBase, errorBase;
	// set the window to be non-blocking by making it pass through input
	Atom opacityAtom = XInternAtom(display, "_NET_WM_WINDOW_OPACITY", False);
	unsigned long opacity = 0; // fully transparent (not for input, just visual)
	XChangeProperty(display, window, opacityAtom, XA_CARDINAL, 32, PropModeReplace, (unsigned char*)&opacity, 1);

	// set the input shape to None (completely transparent to input)
	XShapeCombineMask(display, window, ShapeInput, 0, 0, 0L, ShapeSet);

	// use XShape to set the input to be passed through to other windows
	if (XShapeQueryExtension(display, &eventBase, &errorBase)) {
		XShapeCombineMask(display, window, ShapeInput, 0, 0, 0L, ShapeSet);
	}

	// map the window (make it visible)
	XMapWindow(display, window);
	// // Grab the pointer to prevent the window from receiving mouse events
	//XGrabPointer(hdisplay, hwnd, False, ButtonPressMask | ButtonReleaseMask | PointerMotionMask,
	//GrabModeAsync, GrabModeAsync, hwnd, None, CurrentTime);

	//XSelectInput(hdisplay, hwnd, 0);
}
#endif

//TODO: make it a map
static KeyCode fromSdlKey(int code)
{
	KeyCode key = KeyCode::None;

	switch (code)
	{
	case SDLK_UNKNOWN: key = KeyCode::None; break;
	case SDLK_RETURN: key = KeyCode::Enter; break;
	case SDLK_ESCAPE: key = KeyCode::Esc; break;
	case SDLK_BACKSPACE: key = KeyCode::Backspace; break;
	case SDLK_TAB: key = KeyCode::Tab; break;
	case SDLK_SPACE: key = KeyCode::Space; break;
	case SDLK_EXCLAIM: key = KeyCode::None; break;
	case SDLK_DBLAPOSTROPHE: key = KeyCode::None; break;
	case SDLK_HASH: key = KeyCode::None; break;
	case SDLK_PERCENT: key = KeyCode::None; break;
	case SDLK_DOLLAR: key = KeyCode::None; break;
	case SDLK_AMPERSAND: key = KeyCode::None; break;
	case SDLK_APOSTROPHE: key = KeyCode::Apostrophe; break;
	case SDLK_LEFTPAREN: key = KeyCode::None; break;
	case SDLK_RIGHTPAREN: key = KeyCode::None; break;
	case SDLK_ASTERISK: key = KeyCode::None; break;
	case SDLK_PLUS: key = KeyCode::None; break;
	case SDLK_COMMA: key = KeyCode::Comma; break;
	case SDLK_MINUS: key = KeyCode::Minus; break;
	case SDLK_PERIOD: key = KeyCode::Period; break;
	case SDLK_SLASH: key = KeyCode::Slash; break;
	case SDLK_0: key = KeyCode::Num0; break;
	case SDLK_1: key = KeyCode::Num1; break;
	case SDLK_2: key = KeyCode::Num2; break;
	case SDLK_3: key = KeyCode::Num3; break;
	case SDLK_4: key = KeyCode::Num4; break;
	case SDLK_5: key = KeyCode::Num5; break;
	case SDLK_6: key = KeyCode::Num6; break;
	case SDLK_7: key = KeyCode::Num7; break;
	case SDLK_8: key = KeyCode::Num8; break;
	case SDLK_9: key = KeyCode::Num9; break;
	case SDLK_COLON: key = KeyCode::None; break;
	case SDLK_SEMICOLON: key = KeyCode::Semicolon; break;
	case SDLK_LESS: key = KeyCode::None; break;
	case SDLK_EQUALS: key = KeyCode::Equals; break;
	case SDLK_GREATER: key = KeyCode::None; break;
	case SDLK_QUESTION: key = KeyCode::None; break;
	case SDLK_AT: key = KeyCode::None; break;
	case SDLK_LEFTBRACKET: key = KeyCode::LBracket; break;
	case SDLK_BACKSLASH: key = KeyCode::Backslash; break;
	case SDLK_RIGHTBRACKET: key = KeyCode::RBracket; break;
	case SDLK_CARET: key = KeyCode::None; break;
	case SDLK_UNDERSCORE: key = KeyCode::None; break;
	case SDLK_GRAVE: key = KeyCode::Grave; break;
	case SDLK_A: key = KeyCode::A; break;
	case SDLK_B: key = KeyCode::B; break;
	case SDLK_C: key = KeyCode::C; break;
	case SDLK_D: key = KeyCode::D; break;
	case SDLK_E: key = KeyCode::E; break;
	case SDLK_F: key = KeyCode::F; break;
	case SDLK_G: key = KeyCode::G; break;
	case SDLK_H: key = KeyCode::H; break;
	case SDLK_I: key = KeyCode::I; break;
	case SDLK_J: key = KeyCode::J; break;
	case SDLK_K: key = KeyCode::K; break;
	case SDLK_L: key = KeyCode::L; break;
	case SDLK_M: key = KeyCode::M; break;
	case SDLK_N: key = KeyCode::N; break;
	case SDLK_O: key = KeyCode::O; break;
	case SDLK_P: key = KeyCode::P; break;
	case SDLK_Q: key = KeyCode::Q; break;
	case SDLK_R: key = KeyCode::R; break;
	case SDLK_S: key = KeyCode::S; break;
	case SDLK_T: key = KeyCode::T; break;
	case SDLK_U: key = KeyCode::U; break;
	case SDLK_V: key = KeyCode::V; break;
	case SDLK_W: key = KeyCode::W; break;
	case SDLK_X: key = KeyCode::X; break;
	case SDLK_Y: key = KeyCode::Y; break;
	case SDLK_Z: key = KeyCode::Z; break;
	case SDLK_CAPSLOCK: key = KeyCode::CapsLock; break;
	case SDLK_F1: key = KeyCode::F1; break;
	case SDLK_F2: key = KeyCode::F2; break;
	case SDLK_F3: key = KeyCode::F3; break;
	case SDLK_F4: key = KeyCode::F4; break;
	case SDLK_F5: key = KeyCode::F5; break;
	case SDLK_F6: key = KeyCode::F6; break;
	case SDLK_F7: key = KeyCode::F7; break;
	case SDLK_F8: key = KeyCode::F8; break;
	case SDLK_F9: key = KeyCode::F9; break;
	case SDLK_F10: key = KeyCode::F10; break;
	case SDLK_F11: key = KeyCode::F11; break;
	case SDLK_F12: key = KeyCode::F12; break;
	case SDLK_PRINTSCREEN: key = KeyCode::PrintScr; break;
	case SDLK_SCROLLLOCK: key = KeyCode::Scroll; break;
	case SDLK_PAUSE: key = KeyCode::Pause; break;
	case SDLK_INSERT: key = KeyCode::Insert; break;
	case SDLK_HOME: key = KeyCode::Home; break;
	case SDLK_PAGEUP: key = KeyCode::PgUp; break;
	case SDLK_DELETE: key = KeyCode::Delete; break;
	case SDLK_END: key = KeyCode::End; break;
	case SDLK_PAGEDOWN: key = KeyCode::PgDown; break;
	case SDLK_RIGHT: key = KeyCode::ArrowRight; break;
	case SDLK_LEFT: key = KeyCode::ArrowLeft; break;
	case SDLK_DOWN: key = KeyCode::ArrowDown; break;
	case SDLK_UP: key = KeyCode::ArrowUp; break;
	case SDLK_NUMLOCKCLEAR: key = KeyCode::NumLock; break;
	case SDLK_KP_DIVIDE: key = KeyCode::Divide; break;
	case SDLK_KP_MULTIPLY: key = KeyCode::Multiply; break;
	case SDLK_KP_MINUS: key = KeyCode::Subtract; break;
	case SDLK_KP_PLUS: key = KeyCode::Add; break;
	case SDLK_KP_ENTER: key = KeyCode::Enter; break;
	case SDLK_KP_1: key = KeyCode::NumPad1; break;
	case SDLK_KP_2: key = KeyCode::NumPad2; break;
	case SDLK_KP_3: key = KeyCode::NumPad3; break;
	case SDLK_KP_4: key = KeyCode::NumPad4; break;
	case SDLK_KP_5: key = KeyCode::NumPad5; break;
	case SDLK_KP_6: key = KeyCode::NumPad6; break;
	case SDLK_KP_7: key = KeyCode::NumPad7; break;
	case SDLK_KP_8: key = KeyCode::NumPad8; break;
	case SDLK_KP_9: key = KeyCode::NumPad9; break;
	case SDLK_KP_0: key = KeyCode::NumPad0; break;
	case SDLK_KP_PERIOD: key = KeyCode::Decimal; break;
	case SDLK_APPLICATION: key = KeyCode::Apps; break;
	case SDLK_POWER: key = KeyCode::None; break;
	case SDLK_KP_EQUALS: key = KeyCode::None; break;
	case SDLK_F13: key = KeyCode::None; break;
	case SDLK_F14: key = KeyCode::None; break;
	case SDLK_F15: key = KeyCode::None; break;
	case SDLK_F16: key = KeyCode::None; break;
	case SDLK_F17: key = KeyCode::None; break;
	case SDLK_F18: key = KeyCode::None; break;
	case SDLK_F19: key = KeyCode::None; break;
	case SDLK_F20: key = KeyCode::None; break;
	case SDLK_F21: key = KeyCode::None; break;
	case SDLK_F22: key = KeyCode::None; break;
	case SDLK_F23: key = KeyCode::None; break;
	case SDLK_F24: key = KeyCode::None; break;
	case SDLK_EXECUTE: key = KeyCode::None; break;
	case SDLK_HELP: key = KeyCode::None; break;
	case SDLK_MENU: key = KeyCode::None; break;
	case SDLK_SELECT: key = KeyCode::None; break;
	case SDLK_STOP: key = KeyCode::None; break;
	case SDLK_AGAIN: key = KeyCode::None; break;
	case SDLK_UNDO: key = KeyCode::None; break;
	case SDLK_CUT: key = KeyCode::None; break;
	case SDLK_COPY: key = KeyCode::None; break;
	case SDLK_PASTE: key = KeyCode::None; break;
	case SDLK_FIND: key = KeyCode::None; break;
	case SDLK_MUTE: key = KeyCode::None; break;
	case SDLK_VOLUMEUP: key = KeyCode::None; break;
	case SDLK_VOLUMEDOWN: key = KeyCode::None; break;
	case SDLK_KP_COMMA: key = KeyCode::None; break;
	case SDLK_ALTERASE: key = KeyCode::None; break;
	case SDLK_SYSREQ: key = KeyCode::None; break;
	case SDLK_CANCEL: key = KeyCode::None; break;
	case SDLK_CLEAR: key = KeyCode::None; break;
	case SDLK_PRIOR: key = KeyCode::None; break;
	case SDLK_RETURN2: key = KeyCode::None; break;
	case SDLK_SEPARATOR: key = KeyCode::None; break;
	case SDLK_OUT: key = KeyCode::None; break;
	case SDLK_OPER: key = KeyCode::None; break;
	case SDLK_CLEARAGAIN: key = KeyCode::None; break;
	case SDLK_CRSEL: key = KeyCode::None; break;
	case SDLK_EXSEL: key = KeyCode::None; break;
	case SDLK_KP_00: key = KeyCode::None; break;
	case SDLK_THOUSANDSSEPARATOR: key = KeyCode::None; break;
	case SDLK_DECIMALSEPARATOR: key = KeyCode::None; break;
	case SDLK_CURRENCYUNIT: key = KeyCode::None; break;
	case SDLK_CURRENCYSUBUNIT: key = KeyCode::None; break;
	case SDLK_KP_LEFTPAREN: key = KeyCode::None; break;
	case SDLK_KP_RIGHTPAREN: key = KeyCode::None; break;
	case SDLK_KP_LEFTBRACE: key = KeyCode::None; break;
	case SDLK_KP_RIGHTBRACE: key = KeyCode::None; break;
	case SDLK_KP_TAB: key = KeyCode::None; break;
	case SDLK_KP_BACKSPACE: key = KeyCode::None; break;
	case SDLK_KP_A: key = KeyCode::None; break;
	case SDLK_KP_B: key = KeyCode::None; break;
	case SDLK_KP_C: key = KeyCode::None; break;
	case SDLK_KP_D: key = KeyCode::None; break;
	case SDLK_KP_E: key = KeyCode::None; break;
	case SDLK_KP_F: key = KeyCode::None; break;
	case SDLK_KP_XOR: key = KeyCode::None; break;
	case SDLK_KP_POWER: key = KeyCode::None; break;
	case SDLK_KP_PERCENT: key = KeyCode::None; break;
	case SDLK_KP_LESS: key = KeyCode::None; break;
	case SDLK_KP_GREATER: key = KeyCode::None; break;
	case SDLK_KP_AMPERSAND: key = KeyCode::None; break;
	case SDLK_KP_DBLAMPERSAND: key = KeyCode::None; break;
	case SDLK_KP_VERTICALBAR: key = KeyCode::None; break;
	case SDLK_KP_DBLVERTICALBAR: key = KeyCode::None; break;
	case SDLK_KP_COLON: key = KeyCode::None; break;
	case SDLK_KP_HASH: key = KeyCode::None; break;
	case SDLK_KP_SPACE: key = KeyCode::None; break;
	case SDLK_KP_AT: key = KeyCode::None; break;
	case SDLK_KP_EXCLAM: key = KeyCode::None; break;
	case SDLK_KP_MEMSTORE: key = KeyCode::None; break;
	case SDLK_KP_MEMRECALL: key = KeyCode::None; break;
	case SDLK_KP_MEMCLEAR: key = KeyCode::None; break;
	case SDLK_KP_MEMADD: key = KeyCode::None; break;
	case SDLK_KP_MEMSUBTRACT: key = KeyCode::None; break;
	case SDLK_KP_MEMMULTIPLY: key = KeyCode::None; break;
	case SDLK_KP_MEMDIVIDE: key = KeyCode::None; break;
	case SDLK_KP_PLUSMINUS: key = KeyCode::None; break;
	case SDLK_KP_CLEAR: key = KeyCode::None; break;
	case SDLK_KP_CLEARENTRY: key = KeyCode::None; break;
	case SDLK_KP_BINARY: key = KeyCode::None; break;
	case SDLK_KP_OCTAL: key = KeyCode::None; break;
	case SDLK_KP_DECIMAL: key = KeyCode::None; break;
	case SDLK_KP_HEXADECIMAL: key = KeyCode::None; break;
	case SDLK_LCTRL: key = KeyCode::LControl; break;
	case SDLK_LSHIFT: key = KeyCode::LShift; break;
	case SDLK_LALT: key = KeyCode::LAlt; break;
	case SDLK_LGUI: key = KeyCode::LWin; break;
	case SDLK_RCTRL: key = KeyCode::RControl; break;
	case SDLK_RSHIFT: key = KeyCode::RShift; break;
	case SDLK_RALT: key = KeyCode::RAlt; break;
	case SDLK_RGUI: key = KeyCode::RWin; break;
	case SDLK_MODE: key = KeyCode::None; break;
	case SDLK_MEDIA_NEXT_TRACK: key = KeyCode::None; break;
	case SDLK_MEDIA_PREVIOUS_TRACK: key = KeyCode::None; break;
	case SDLK_MEDIA_STOP: key = KeyCode::None; break;
	case SDLK_MEDIA_PLAY: key = KeyCode::None; break;
	case SDLK_MEDIA_PLAY_PAUSE: key = KeyCode::None; break;
	case SDLK_MEDIA_SELECT: key = KeyCode::None; break;
	case SDLK_AC_SEARCH: key = KeyCode::None; break;
	case SDLK_AC_HOME: key = KeyCode::None; break;
	case SDLK_AC_BACK: key = KeyCode::None; break;
	case SDLK_AC_FORWARD: key = KeyCode::None; break;
	case SDLK_AC_STOP: key = KeyCode::None; break;
	case SDLK_AC_REFRESH: key = KeyCode::None; break;
	case SDLK_AC_BOOKMARKS: key = KeyCode::None; break;
	case SDLK_MEDIA_EJECT: key = KeyCode::None; break;
	case SDLK_SLEEP: key = KeyCode::None; break;
	default:
		break;
	}

	return key;
}

static void startTextInput(HNativeWindow window, const Rect& imeRect, i32 cursorOffset)
{
	SDL_Rect rc = {0};

	rc.x = imeRect.x;
	rc.y = imeRect.y;
	rc.w = imeRect.width;
	rc.h = imeRect.height;	

	SDL_Window* newTextInputWindow = nullptr;

	if (window)
		newTextInputWindow = ((SdlWindowProxy*)window)->sdlWindow;
	else if (sdl3InputContext->focusedWindow)
		newTextInputWindow = sdl3InputContext->focusedWindow->sdlWindow;
	else if (sdl3InputContext->currentWindow)
		newTextInputWindow = sdl3InputContext->currentWindow->sdlWindow;

	if (sdl3InputContext->textInputWindow && sdl3InputContext->textInputWindow != newTextInputWindow)
	{
		SDL_StopTextInput(sdl3InputContext->textInputWindow);
		sdl3InputContext->textInputWindow = nullptr;
	}

	if (newTextInputWindow)
	{
		sdl3InputContext->textInputWindow = newTextInputWindow;
		SDL_SetTextInputArea(sdl3InputContext->textInputWindow, &rc, cursorOffset);
		SDL_StartTextInput(sdl3InputContext->textInputWindow);
	}
}

static void stopTextInput()
{
	if (!sdl3InputContext->textInputWindow)
		return;

	SDL_StopTextInput(sdl3InputContext->textInputWindow);
	sdl3InputContext->textInputWindow = nullptr;
}

static bool sdl3ClipboardSetText(const char* text)
{
	return text != nullptr && SDL_SetClipboardText(text);
}

static bool sdl3ClipboardGetText(char* outText, u32 maxTextSize)
{
	if (!outText || maxTextSize == 0 || !SDL_HasClipboardText())
		return false;

	char* txt = SDL_GetClipboardText();

	if (txt)
	{
		size_t len = strlen(txt);
		size_t copyCount = std::min(len, (size_t)maxTextSize - 1);

		while (copyCount > 0 && ((u8)txt[copyCount] & 0xC0) == 0x80)
		{
			--copyCount;
		}

		memcpy(outText, txt, copyCount);
		outText[copyCount] = 0;
		SDL_free(txt);
		return true;
	}

	return false;
}

static SdlWindowProxy* findSdlWindow(SDL_Window* wnd)
{
	for (auto& w : sdl3InputContext->windows)
	{
		if (w->sdlWindow == wnd)
			return w;
	}

	return nullptr;
}

static Point sdlMousePointToPixels(SDL_Window* wnd, f32 x, f32 y)
{
#ifdef __EMSCRIPTEN__
	if (wnd)
	{
		int logicalW = 0, logicalH = 0, pixelW = 0, pixelH = 0;
		SDL_GetWindowSize(wnd, &logicalW, &logicalH);
		SDL_GetWindowSizeInPixels(wnd, &pixelW, &pixelH);

		if (logicalW > 0 && logicalH > 0)
		{
			return {
				x * (f32)pixelW / (f32)logicalW,
				y * (f32)pixelH / (f32)logicalH };
		}
	}
#endif

	return { x, y };
}

// copies a utf-8 string into a fixed buffer, never splitting a codepoint
static void copyTextInput(char* dst, size_t dstSize, const char* src)
{
	if (!dstSize || !dst)
		return;

	size_t capacity = dstSize - 1;
	size_t srcLen = strlen(src);
	size_t i = 0;

	while (i < srcLen && i < capacity)
	{
		u8 c = (u8)src[i];
		size_t seqLen = 1;

		if ((c & 0xE0) == 0xC0) seqLen = 2;
		else if ((c & 0xF0) == 0xE0) seqLen = 3;
		else if ((c & 0xF8) == 0xF0) seqLen = 4;

		if (seqLen > 1)
		{
			bool valid = i + seqLen <= srcLen;

			if (valid)
			{
				for (size_t k = 1; k < seqLen; k++)
				{
					if (((u8)src[i + k] & 0xC0) != 0x80)
					{
						valid = false;
						break;
					}
				}
			}

			if (valid)
			{
				if (i + seqLen > capacity)
					break;
			}
			else
			{
				seqLen = 1;
			}
		}

		memcpy(dst + i, src + i, seqLen);
		i += seqLen;
	}

	dst[i] = 0;
}

static void addSdlEvent(SDL_Event& ev)
{
	InputEvent outEvent = InputEvent();

	switch (ev.type)
	{
	case SDL_EVENT_MOUSE_MOTION:
		if (!sdl3InputContext->addedMouseMove)
		{
			sdl3InputContext->addedMouseMove = true;
			inputSetMouseMoved(true);
			outEvent.type = InputEvent::Type::MouseMove;
			outEvent.window = findSdlWindow(SDL_GetWindowFromID(ev.motion.windowID));
			outEvent.mouse.point = sdlMousePointToPixels(
				SDL_GetWindowFromID(ev.motion.windowID), ev.motion.x, ev.motion.y);
			auto mods = SDL_GetModState();
			outEvent.mouse.modifiers = KeyModifiers::None;
			outEvent.mouse.modifiers |= (mods & SDL_KMOD_ALT) ? KeyModifiers::Alt : KeyModifiers::None;
			outEvent.mouse.modifiers |= (mods & SDL_KMOD_SHIFT) ? KeyModifiers::Shift : KeyModifiers::None;
			outEvent.mouse.modifiers |= (mods & SDL_KMOD_CTRL) ? KeyModifiers::Control : KeyModifiers::None;
		}
		else
		{
			return;
		}
		break;
	case SDL_EVENT_MOUSE_BUTTON_DOWN:
	{
		outEvent.type = InputEvent::Type::MouseDown;
		outEvent.window = findSdlWindow(SDL_GetWindowFromID(ev.button.windowID));
		outEvent.mouse.point = sdlMousePointToPixels(
			SDL_GetWindowFromID(ev.button.windowID), ev.button.x, ev.button.y);
		outEvent.mouse.button = (MouseButton)(ev.button.button - 1);
		outEvent.mouse.clickCount = ev.button.clicks;
		auto mods = SDL_GetModState();
		outEvent.mouse.modifiers = KeyModifiers::None;
		outEvent.mouse.modifiers |= (mods & SDL_KMOD_ALT) ? KeyModifiers::Alt : KeyModifiers::None;
		outEvent.mouse.modifiers |= (mods & SDL_KMOD_SHIFT) ? KeyModifiers::Shift : KeyModifiers::None;
		outEvent.mouse.modifiers |= (mods & SDL_KMOD_CTRL) ? KeyModifiers::Control : KeyModifiers::None;
		sdl3InputContext->focusedWindow = (SdlWindowProxy*)outEvent.window;
		break;
	}
	case SDL_EVENT_MOUSE_BUTTON_UP:
	{
		outEvent.type = InputEvent::Type::MouseUp;
		outEvent.window = findSdlWindow(SDL_GetWindowFromID(ev.button.windowID));
		outEvent.mouse.point = sdlMousePointToPixels(
			SDL_GetWindowFromID(ev.button.windowID), ev.button.x, ev.button.y);
		outEvent.mouse.button = (MouseButton)(ev.button.button - 1);
		outEvent.mouse.clickCount = ev.button.clicks;
		auto mods = SDL_GetModState();
		outEvent.mouse.modifiers = KeyModifiers::None;
		outEvent.mouse.modifiers |= (mods & SDL_KMOD_ALT) ? KeyModifiers::Alt : KeyModifiers::None;
		outEvent.mouse.modifiers |= (mods & SDL_KMOD_SHIFT) ? KeyModifiers::Shift : KeyModifiers::None;
		outEvent.mouse.modifiers |= (mods & SDL_KMOD_CTRL) ? KeyModifiers::Control : KeyModifiers::None;
		break;
	}
	case SDL_EVENT_MOUSE_WHEEL:
	{
		outEvent.type = InputEvent::Type::MouseWheel;
		SDL_Window* wheelWnd = SDL_GetWindowFromID(ev.wheel.windowID);
		outEvent.mouse.point = sdlMousePointToPixels(wheelWnd, ev.wheel.mouse_x, ev.wheel.mouse_y);
		outEvent.mouse.wheel.x = ev.wheel.x;
		outEvent.mouse.wheel.y = ev.wheel.y;

		if (ev.wheel.direction == SDL_MOUSEWHEEL_FLIPPED)
		{
			outEvent.mouse.wheel.x = -outEvent.mouse.wheel.x;
			outEvent.mouse.wheel.y = -outEvent.mouse.wheel.y;
		}

		auto mods = SDL_GetModState();
		outEvent.mouse.modifiers = KeyModifiers::None;
		outEvent.mouse.modifiers |= (mods & SDL_KMOD_ALT) ? KeyModifiers::Alt : KeyModifiers::None;
		outEvent.mouse.modifiers |= (mods & SDL_KMOD_SHIFT) ? KeyModifiers::Shift : KeyModifiers::None;
		outEvent.mouse.modifiers |= (mods & SDL_KMOD_CTRL) ? KeyModifiers::Control : KeyModifiers::None;
		outEvent.window = findSdlWindow(wheelWnd);
		break;
	}
	case SDL_EVENT_KEY_DOWN:
		outEvent.type = InputEvent::Type::Key;
		outEvent.key.down = true;
		outEvent.key.code = fromSdlKey(ev.key.key);
		outEvent.window = findSdlWindow(SDL_GetWindowFromID(ev.key.windowID));
		outEvent.key.modifiers = KeyModifiers::None;
		outEvent.key.modifiers |= (ev.key.mod & SDL_KMOD_ALT) ? KeyModifiers::Alt : KeyModifiers::None;
		outEvent.key.modifiers |= (ev.key.mod & SDL_KMOD_SHIFT) ? KeyModifiers::Shift : KeyModifiers::None;
		outEvent.key.modifiers |= (ev.key.mod & SDL_KMOD_CTRL) ? KeyModifiers::Control : KeyModifiers::None;
		break;
	case SDL_EVENT_KEY_UP:
		outEvent.type = InputEvent::Type::Key;
		outEvent.key.down = false;
		outEvent.key.code = fromSdlKey(ev.key.key);
		outEvent.window = findSdlWindow(SDL_GetWindowFromID(ev.key.windowID));
		outEvent.key.modifiers = KeyModifiers::None;
		outEvent.key.modifiers |= (ev.key.mod & SDL_KMOD_ALT) ? KeyModifiers::Alt : KeyModifiers::None;
		outEvent.key.modifiers |= (ev.key.mod & SDL_KMOD_SHIFT) ? KeyModifiers::Shift : KeyModifiers::None;
		outEvent.key.modifiers |= (ev.key.mod & SDL_KMOD_CTRL) ? KeyModifiers::Control : KeyModifiers::None;
		break;
	case SDL_EVENT_TEXT_INPUT:
		outEvent.type = InputEvent::Type::Text;
		copyTextInput(outEvent.text.text, sizeof(outEvent.text.text), ev.text.text);
		outEvent.window = findSdlWindow(SDL_GetWindowFromID(ev.text.windowID));
		break;
	case SDL_EVENT_TEXT_EDITING:
		outEvent.type = InputEvent::Type::TextEditing;
		copyTextInput(outEvent.text.text, sizeof(outEvent.text.text), ev.edit.text);
		outEvent.text.start = ev.edit.start;
		outEvent.text.length = ev.edit.length;
		outEvent.window = findSdlWindow(SDL_GetWindowFromID(ev.edit.windowID));
		break;
	case SDL_EVENT_DROP_FILE:
		outEvent.type = InputEvent::Type::OsDragDrop;
		outEvent.drop = InputEvent::OsDragDropData();
		outEvent.drop.type = InputEvent::OsDragDropData::Type::DropFile;
		outEvent.drop.filename = new char[strlen(ev.drop.data) + 1];
		strcpy(outEvent.drop.filename, ev.drop.data);
		outEvent.window = findSdlWindow(SDL_GetWindowFromID(ev.drop.windowID));
		break;
	case SDL_EVENT_DROP_TEXT:
		outEvent.type = InputEvent::Type::OsDragDrop;
		outEvent.drop = InputEvent::OsDragDropData();
		outEvent.drop.type = InputEvent::OsDragDropData::Type::DropText;
		outEvent.drop.filename = new char[strlen(ev.drop.data) + 1];
		strcpy(outEvent.drop.filename, ev.drop.data);
		outEvent.window = findSdlWindow(SDL_GetWindowFromID(ev.drop.windowID));
		break;
	case SDL_EVENT_DROP_BEGIN:
		outEvent.type = InputEvent::Type::OsDragDrop;
		outEvent.drop = InputEvent::OsDragDropData();
		outEvent.drop.type = InputEvent::OsDragDropData::Type::DropBegin;
		outEvent.window = findSdlWindow(SDL_GetWindowFromID(ev.drop.windowID));
		break;
	case SDL_EVENT_DROP_COMPLETE:
		outEvent.type = InputEvent::Type::OsDragDrop;
		outEvent.drop = InputEvent::OsDragDropData();
		outEvent.drop.type = InputEvent::OsDragDropData::Type::DropComplete;
		outEvent.window = findSdlWindow(SDL_GetWindowFromID(ev.drop.windowID));
		break;
	case SDL_EVENT_WINDOW_MOVED:
		outEvent.type = InputEvent::Type::WindowMoved;
		break;
	case SDL_EVENT_WINDOW_RESIZED:
	case SDL_EVENT_WINDOW_MAXIMIZED:
	case SDL_EVENT_WINDOW_MINIMIZED:
	case SDL_EVENT_WINDOW_RESTORED:
	case SDL_EVENT_WINDOW_EXPOSED:
	case SDL_EVENT_WINDOW_PIXEL_SIZE_CHANGED:
	{
		outEvent.type = InputEvent::Type::WindowResized;
		auto proxy = findSdlWindow(SDL_GetWindowFromID(ev.window.windowID));
		if (proxy)
		{
			if (sdl3InputContext->initParams.gfxApi == Sdl3GfxApi::Vulkan)
			{
				resizeSwapchainForSdlWindowVk(proxy->sdlWindow);
			}
#ifdef _WINDOWS
			else if (sdl3InputContext->initParams.gfxApi == Sdl3GfxApi::DX11 && proxy->dx11SwapChain)
			{
				resizeSwapchainForSdlWindowDx11(proxy);
			}
			else if (sdl3InputContext->initParams.gfxApi == Sdl3GfxApi::DX12 && proxy->dx12SwapChain)
			{
				resizeSwapchainForSdlWindowDx12(proxy);
			}
#endif
		}
		break;
	}
	case SDL_EVENT_WINDOW_FOCUS_GAINED:
	{
		outEvent.type = InputEvent::Type::WindowGotFocus;
		sdl3InputContext->focusedWindow = findSdlWindow(SDL_GetWindowFromID(ev.window.windowID));
		break;
	}
	case SDL_EVENT_WINDOW_MOUSE_ENTER:
	{
		outEvent.type = InputEvent::Type::WindowMouseEnter;
		sdl3InputContext->hoveredWindow = findSdlWindow(SDL_GetWindowFromID(ev.window.windowID));
		break;
	}
	case SDL_EVENT_WINDOW_MOUSE_LEAVE:
	{
		outEvent.type = InputEvent::Type::WindowMouseLeave;
		sdl3InputContext->hoveredWindow = nullptr;
		break;
	}
	case SDL_EVENT_WINDOW_FOCUS_LOST:
		outEvent.type = InputEvent::Type::WindowLostFocus;
		sdl3InputContext->focusedWindow = nullptr;
		break;
	case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
	{
		outEvent.type = InputEvent::Type::WindowClose;
		break;
	}
	default:
		break;
	}

	outEvent.window = findSdlWindow(SDL_GetWindowFromID(ev.window.windowID));

	if (outEvent.type != InputEvent::Type::None)
		inputEventAdd(outEvent);
}

static void processSdlEvents(u32 timeoutMs)
{
	SDL_Event ev;

	sdl3InputContext->addedMouseMove = false;

#ifndef __EMSCRIPTEN__
	if (timeoutMs > 0)
	{
		if (SDL_WaitEventTimeout(&ev, (i32)timeoutMs))
		{
			addSdlEvent(ev);
		}
	}
#endif

	while (SDL_PollEvent(&ev))
	{
		addSdlEvent(ev);
	}
}

static void updateDeltaTime()
{
	u32 ticks = SDL_GetTicks();
	sdl3InputContext->deltaTime = (f32)(ticks - sdl3InputContext->lastTime) / 1000.0f;
	sdl3InputContext->lastTime = ticks;
}

static void processWindowEvents(u32 timeoutMs)
{
	updateDeltaTime();
	processSdlEvents(timeoutMs);
}

f32 getSdl3DeltaTime()
{
	return sdl3InputContext->deltaTime;
}

static void setCursor(MouseCursorType type)
{
	int cursorIndex = (int)type;

	if (cursorIndex < 0 || cursorIndex >= SDL_SYSTEM_CURSOR_COUNT)
		return;

	SDL_SetCursor(sdl3InputContext->cursors[cursorIndex]);
}

static HMouseCursor createCustomCursor(Rgba32* pixels, u32 width, u32 height, u32 hotX, u32 hotY)
{
	SDL_Surface* surf = SDL_CreateSurfaceFrom(width, height, SDL_PIXELFORMAT_RGBA32, pixels, width * 4);

	auto cur = SDL_CreateColorCursor(surf, hotX, hotY);

	sdl3InputContext->customCursors.push_back(cur);
	sdl3InputContext->customCursorSurfaces.push_back(surf);

	return cur;
}

static void deleteCustomCursor(HMouseCursor cursor)
{
	for (size_t i = 0; i < sdl3InputContext->customCursors.size(); i++)
	{
		if (sdl3InputContext->customCursors[i] == cursor)
		{
			SDL_DestroyCursor(sdl3InputContext->customCursors[i]);
			SDL_DestroySurface(sdl3InputContext->customCursorSurfaces[i]);
			sdl3InputContext->customCursors.erase(sdl3InputContext->customCursors.begin() + i);
			sdl3InputContext->customCursorSurfaces.erase(sdl3InputContext->customCursorSurfaces.begin() + i);
			break;
		}
	}
}

static void setCustomCursor(HMouseCursor cursor)
{
	SDL_SetCursor((SDL_Cursor*)cursor);
}

static void hideMouseCursor()
{
	SDL_HideCursor();
}

static void showMouseCursor()
{
	SDL_ShowCursor();
}

static void setCurrentWindow(HNativeWindow window)
{
	auto proxy = (SdlWindowProxy*)window;

	if (sdl3InputContext->initParams.gfxApi == Sdl3GfxApi::OpenGL)
	{
		SDL_GL_MakeCurrent(proxy->sdlWindow, sdl3InputContext->initParams.sdlGlContext);
#ifndef __EMSCRIPTEN__
		SDL_GL_SetSwapInterval(sdl3InputContext->initParams.vSync ? 1 : 0);

		if (!sdl3InputContext->gladLoaded
			&& gladLoadGL((GLADloadfunc)SDL_GL_GetProcAddress))
		{
			sdl3InputContext->gladLoaded = true;
		}
#endif
	}
#ifdef _WINDOWS
	else if (sdl3InputContext->initParams.gfxApi == Sdl3GfxApi::DX11)
	{
		extern void setCurrentWindowDx11(SdlWindowProxy* proxy);
		setCurrentWindowDx11(proxy);
	}
	else if (sdl3InputContext->initParams.gfxApi == Sdl3GfxApi::DX12)
	{
		extern void setCurrentWindowDx12(SdlWindowProxy * proxy);
		setCurrentWindowDx12(proxy);
	}
#endif
	else if (sdl3InputContext->initParams.gfxApi == Sdl3GfxApi::Vulkan)
	{
		setCurrentWindowVk(proxy->sdlWindow);
	}

	sdl3InputContext->currentWindow = ((SdlWindowProxy*)window);
}

static HNativeWindow getCurrentWindow()
{
	return sdl3InputContext->currentWindow;
}

static HNativeWindow getFocusedWindow()
{
	return sdl3InputContext->focusedWindow;
}

static HNativeWindow getHoveredWindow()
{
	return sdl3InputContext->hoveredWindow;
}

// hit-test callback that makes the window transparent to mouse events
static SDL_HitTestResult hitTestCallback(SDL_Window* win, const SDL_Point* area, void* data) {
	return SDL_HITTEST_NORMAL; // ignore input, pass through to windows underneath
}

static HNativeWindow createWindow(
	const char* title, NativeWindowFlags flags, NativeWindowState state, const Rect& rect)
{
	int sdlflags = 0;

	if (state == NativeWindowState::Maximized)
		sdlflags |= SDL_WINDOW_MAXIMIZED;

	if (state == NativeWindowState::Minimized)
		sdlflags |= SDL_WINDOW_MINIMIZED;

	if (state == NativeWindowState::Hidden)
		sdlflags |= SDL_WINDOW_HIDDEN;

	if (has(flags, NativeWindowFlags::Resizable))
		sdlflags |= SDL_WINDOW_RESIZABLE;

	if (has(flags, NativeWindowFlags::NoDecoration))
		sdlflags |= SDL_WINDOW_BORDERLESS;

	if (sdl3InputContext->initParams.gfxApi == Sdl3GfxApi::OpenGL)
		sdlflags |= SDL_WINDOW_OPENGL;

#ifdef __EMSCRIPTEN__
	// keep the canvas backing store at physical display resolution
	sdlflags |= SDL_WINDOW_HIGH_PIXEL_DENSITY;
#endif

	if (sdl3InputContext->initParams.gfxApi == Sdl3GfxApi::Vulkan)
		sdlflags |= SDL_WINDOW_VULKAN;

	if (sdl3InputContext->initParams.gfxApi == Sdl3GfxApi::Metal)
		sdlflags |= SDL_WINDOW_METAL;

	auto wnd = SDL_CreateWindow(
		title, rect.width, rect.height,
		sdlflags);

	if (!wnd)
	{
		printf("Cannot create SDL window: %s\n", SDL_GetError());
		return nullptr;
	}

	auto newWnd = new SdlWindowProxy();

	newWnd->sdlWindow = wnd;
	sdl3InputContext->windows.push_back(newWnd);

	sdl3InputContext->focusedWindow = newWnd;
	sdl3InputContext->currentWindow = newWnd;

	if (has(flags, NativeWindowFlags::NoInput))
	{
#ifdef _WINDOWS
		makeWindowClickThrough_Windows(wnd);
#endif
		
#ifdef _LINUX
		makeWindowClickThrough_Linux(wnd);
#endif
	}

	// ensure the context is current and GLAD is loaded for owned and external contexts
	if (sdl3InputContext->initParams.gfxApi == Sdl3GfxApi::OpenGL)
	{
		if (!sdl3InputContext->initParams.sdlGlContext)
		{
			sdl3InputContext->initParams.sdlGlContext = SDL_GL_CreateContext(wnd);
			sdl3InputContext->ownsGlContext = sdl3InputContext->initParams.sdlGlContext != nullptr;

			if (!sdl3InputContext->initParams.sdlGlContext)
			{
				printf("Cannot create GL context for SDL: %s\n", SDL_GetError());
				auto iter = std::find(sdl3InputContext->windows.begin(), sdl3InputContext->windows.end(), newWnd);

				if (iter != sdl3InputContext->windows.end())
					sdl3InputContext->windows.erase(iter);

				if (sdl3InputContext->focusedWindow == newWnd) sdl3InputContext->focusedWindow = nullptr;
				if (sdl3InputContext->currentWindow == newWnd) sdl3InputContext->currentWindow = nullptr;
				delete newWnd;
				SDL_DestroyWindow(wnd);
				return nullptr;
			}
		}

		SDL_GL_MakeCurrent(wnd, sdl3InputContext->initParams.sdlGlContext);
		SDL_GL_SetSwapInterval(sdl3InputContext->initParams.vSync ? 1 : 0);
#ifndef __EMSCRIPTEN__
		if (!sdl3InputContext->gladLoaded
			&& !gladLoadGL((GLADloadfunc)SDL_GL_GetProcAddress))
		{
			printf("GLAD cannot init GL func ptrs\n");

			if (sdl3InputContext->ownsGlContext && sdl3InputContext->initParams.sdlGlContext)
			{
				SDL_GL_DestroyContext(sdl3InputContext->initParams.sdlGlContext);
				sdl3InputContext->initParams.sdlGlContext = nullptr;
				sdl3InputContext->ownsGlContext = false;
			}

			auto iter = std::find(sdl3InputContext->windows.begin(), sdl3InputContext->windows.end(), newWnd);

			if (iter != sdl3InputContext->windows.end())
				sdl3InputContext->windows.erase(iter);

			if (sdl3InputContext->focusedWindow == newWnd) sdl3InputContext->focusedWindow = nullptr;
			if (sdl3InputContext->currentWindow == newWnd) sdl3InputContext->currentWindow = nullptr;

			delete newWnd;
			SDL_DestroyWindow(wnd);
			return nullptr;
		}

		sdl3InputContext->gladLoaded = true;
#endif

		const GLubyte* renderer = glGetString(GL_RENDERER);  // get renderer string
		const GLubyte* version = glGetString(GL_VERSION);    // get version string
		printf("GL Renderer: %s\n", renderer ? (const char*)renderer : "unknown");
		printf("GL Version: %s\n", version ? (const char*)version : "unknown");
	}
	else if (sdl3InputContext->initParams.gfxApi == Sdl3GfxApi::DX11)
	{
#ifdef _WINDOWS
		HWND hwnd = (HWND)SDL_GetPointerProperty(SDL_GetWindowProperties(wnd), SDL_PROP_WINDOW_WIN32_HWND_POINTER, NULL);
		extern void createWindowDx11(HWND hwnd, struct SdlWindowProxy* proxy, const Rect & rect);
		createWindowDx11(hwnd, newWnd, rect);
#endif
	}
	else if (sdl3InputContext->initParams.gfxApi == Sdl3GfxApi::DX12)
	{
#ifdef _WINDOWS
		HWND hwnd = (HWND)SDL_GetPointerProperty(SDL_GetWindowProperties(wnd), SDL_PROP_WINDOW_WIN32_HWND_POINTER, NULL);
		extern void createWindowDx12(HWND hwnd, struct SdlWindowProxy* proxy, const Rect & rect);
		createWindowDx12(hwnd, newWnd, rect);
#endif
	}

#ifndef __EMSCRIPTEN__
	SDL_SetWindowPosition(wnd, rect.x, rect.y);
	SDL_SyncWindow(wnd);
	SDL_RaiseWindow(wnd);
#endif

	// if using Vulkan, and the Vulkan backend is initialized, create a VkSurface for this SDL window
	if (sdl3InputContext->initParams.gfxApi == Sdl3GfxApi::Vulkan)
	{
		// create the surface via the Vulkan backend helper (if it's initialized)
		if (isVulkanInitialized())
		{
			VkSurfaceKHR surf = VK_NULL_HANDLE;
			if (createSurfaceForSdlWindowVk(wnd, &surf))
			{
				newWnd->surface = surf;

				// create swapchain for this window (use rect for initial size and sdl init vSync setting)
				if (!createSwapchainForWindowVk(wnd, surf, rect.width, rect.height, sdl3InputContext->initParams.vSync))
				{
					printf("Warning: failed to create Vulkan swapchain for SDL window\n");
				}
			}
			else
			{
				printf("Warning: failed to create Vulkan surface for SDL window\n");
			}
		}
		else
		{
			// vulkan not initialized yet - the Vulkan backend should create swapchain later when initVulkan runs.
			// we keep sdlWindow pointer and allow the backend to create swapchain after init.
		}
	}

	setCurrentWindow(newWnd);

	return newWnd;
}

static void setWindowTitle(HNativeWindow window, const char* title)
{
	SDL_SetWindowTitle(((SdlWindowProxy*)window)->sdlWindow, title);
}

static u32 getWindowDisplayIndex(HNativeWindow window)
{
	SDL_DisplayID displayId = SDL_GetDisplayForWindow(((SdlWindowProxy*)window)->sdlWindow);
	i32 count = 0;
	SDL_DisplayID* displays = SDL_GetDisplays(&count);
	u32 index = 0;

	if (displays)
	{
		for (i32 i = 0; i < count; i++)
		{
			if (displays[i] == displayId)
			{
				index = (u32)i;
				break;
			}
		}

		SDL_free(displays);
	}

	return index;
}

static u32 getDisplayCount()
{
	i32 count = 0;
	SDL_DisplayID* displays = SDL_GetDisplays(&count);
	
	SDL_free(displays);

	return (u32)count;
}

static DisplayInfo getDisplayInfo(u32 displayIndex)
{
	DisplayInfo info;
	i32 count = 0;
	SDL_DisplayID* displays = SDL_GetDisplays(&count);
	SDL_DisplayID displayId = 0;

	if (displays)
	{
		if (displayIndex < (u32)count)
			displayId = displays[displayIndex];

		SDL_free(displays);
	}

	info.index = displayIndex;

	if (!displayId)
		return info;

	if (const char* displayName = SDL_GetDisplayName(displayId))
		info.name = displayName;

	SDL_Rect rc = {};
	SDL_GetDisplayBounds(displayId, &rc);
	info.bounds = { (f32)rc.x, (f32)rc.y, (f32)rc.w, (f32)rc.h };
	rc = {};
	SDL_GetDisplayUsableBounds(displayId, &rc);
	info.usableBounds = { (f32)rc.x, (f32)rc.y, (f32)rc.w, (f32)rc.h };

	info.scale = SDL_GetDisplayContentScale(displayId);
	
	return info;
}

static void setWindowSize(HNativeWindow window, const Point& size)
{
	SDL_SetWindowSize(((SdlWindowProxy*)window)->sdlWindow, size.x, size.y);
}

static Point getWindowSize(HNativeWindow window)
{
	int w = 0, h = 0;

#ifdef __EMSCRIPTEN__
	SDL_GetWindowSizeInPixels(((SdlWindowProxy*)window)->sdlWindow, &w, &h);
#else
	SDL_GetWindowSize(((SdlWindowProxy*)window)->sdlWindow, &w, &h);
#endif

	return { (f32)w, (f32)h };
}

static void setWindowPosition(HNativeWindow window, const Point& pos)
{
	SDL_SetWindowPosition(((SdlWindowProxy*)window)->sdlWindow, pos.x, pos.y);
}

static Point getWindowPosition(HNativeWindow window)
{
	int x = 0, y = 0;

	SDL_GetWindowPosition(((SdlWindowProxy*)window)->sdlWindow, &x, &y);

	return { (f32)x, (f32)y };
}

static void presentWindow(HNativeWindow window)
{
	auto proxy = (SdlWindowProxy*)window;
	if (sdl3InputContext->initParams.gfxApi == Sdl3GfxApi::OpenGL)
	{
		SDL_GL_SwapWindow(proxy->sdlWindow);
	}
	else if (sdl3InputContext->initParams.gfxApi == Sdl3GfxApi::DX11)
	{
#ifdef _WINDOWS
		if (proxy->dx11SwapChain)
			((IDXGISwapChain*)proxy->dx11SwapChain)->Present(sdl3InputContext->initParams.vSync ? 1 : 0, 0);
#endif
	}
	else if (sdl3InputContext->initParams.gfxApi == Sdl3GfxApi::DX12)
	{
#ifdef _WINDOWS
		if (proxy->dx12SwapChain) {
			auto sc = (IDXGISwapChain3*)proxy->dx12SwapChain;
			ID3D12Resource* backBuffer = nullptr;
			sc->GetBuffer(proxy->dx12CurrentBackBuffer, IID_PPV_ARGS(&backBuffer));
			
			extern void dx12PreparePresent(ID3D12Resource* backBuffer);
			dx12PreparePresent(backBuffer);
			if (backBuffer) backBuffer->Release();
			
			sc->Present(sdl3InputContext->initParams.vSync ? 1 : 0, 0);
			proxy->dx12CurrentBackBuffer = sc->GetCurrentBackBufferIndex();
		}
#endif
	}
	else if (sdl3InputContext->initParams.gfxApi == Sdl3GfxApi::Vulkan)
	{
		// present via Vulkan backend, lazily creating the surface/swapchain if needed
		if (isVulkanInitialized())
		{
			if (!presentSwapchainForWindowVk(proxy->sdlWindow))
			{
				// if presentation failed, fallback to no-op (swapchain may need recreation)
				// the backend will log errors / handle recreation if implemented.
			}
		}
	}
}

static void destroyWindow(HNativeWindow window)
{
	auto proxy = (SdlWindowProxy*)window;
	SDL_Window* sdlWindow = proxy->sdlWindow;

	// release the graphics resources owned by this window before the native window goes away
	if (sdl3InputContext->initParams.gfxApi == Sdl3GfxApi::DX11)
	{
#ifdef _WINDOWS
		destroyWindowDx11(proxy);
#endif
	}
	else if (sdl3InputContext->initParams.gfxApi == Sdl3GfxApi::DX12)
	{
#ifdef _WINDOWS
		destroyWindowDx12(proxy);
#endif
	}
	else if (sdl3InputContext->initParams.gfxApi == Sdl3GfxApi::Vulkan)
	{
		// destroys the swapchain, any internally created surface and the window surface
		destroyWindowResourcesVk(sdlWindow, proxy->surface);
		proxy->surface = VK_NULL_HANDLE;
	}

	if (sdl3InputContext->textInputWindow == sdlWindow)
	{
		SDL_StopTextInput(sdlWindow);
		sdl3InputContext->textInputWindow = nullptr;
	}

	SDL_DestroyWindow(sdlWindow);

	// drop references to the window so nothing dispatches events into the freed proxy
	if (sdl3InputContext->focusedWindow == proxy) sdl3InputContext->focusedWindow = nullptr;
	if (sdl3InputContext->hoveredWindow == proxy) sdl3InputContext->hoveredWindow = nullptr;
	if (sdl3InputContext->currentWindow == proxy) sdl3InputContext->currentWindow = nullptr;
	if (sdl3InputContext->textInputWindow == sdlWindow) sdl3InputContext->textInputWindow = nullptr;

	auto iter = std::find(sdl3InputContext->windows.begin(), sdl3InputContext->windows.end(), window);

	if (iter != sdl3InputContext->windows.end())
	{
		delete proxy;
		sdl3InputContext->windows.erase(iter);
	}
}

static void showWindow(HNativeWindow window)
{
	SDL_ShowWindow(((SdlWindowProxy*)window)->sdlWindow);
}

static void hideWindow(HNativeWindow window)
{
	SDL_HideWindow(((SdlWindowProxy*)window)->sdlWindow);
}

static void raiseWindow(HNativeWindow window)
{
	SDL_RaiseWindow(((SdlWindowProxy*)window)->sdlWindow);
}

static void maximizeWindow(HNativeWindow window)
{
	SDL_MaximizeWindow(((SdlWindowProxy*)window)->sdlWindow);
}

static void minimizeWindow(HNativeWindow window)
{
	SDL_MinimizeWindow(((SdlWindowProxy*)window)->sdlWindow);
}

static NativeWindowState getWindowState(HNativeWindow window)
{
	auto flags = SDL_GetWindowFlags(((SdlWindowProxy*)window)->sdlWindow);

	if (flags & SDL_WINDOW_HIDDEN)
	{
		return NativeWindowState::Hidden;
	}

	if (flags & SDL_WINDOW_MINIMIZED)
	{
		return NativeWindowState::Minimized;
	}

	if (flags & SDL_WINDOW_MAXIMIZED)
	{
		return NativeWindowState::Maximized;
	}

	return NativeWindowState::Normal;
}

static void setCapture(HNativeWindow window)
{
	SDL_CaptureMouse(true);
}

static void releaseCapture()
{
	SDL_CaptureMouse(false);
}

static Point getAbsoluteMousePosition()
{
	f32 x, y;

	SDL_GetGlobalMouseState(&x, &y);

	return { (f32)x , (f32)y };
}

static void setAbsoluteMousePosition(const Point& pos)
{
	SDL_WarpMouseGlobal(pos.x, pos.y);
}

static bool isMouseButtonDownNow(MouseButton button)
{
	f32 x = 0, y = 0;
	auto buttons = SDL_GetGlobalMouseState(&x, &y);

	if (button == MouseButton::Left) return buttons & SDL_BUTTON_MASK(SDL_BUTTON_LEFT);
	if (button == MouseButton::Middle) return buttons & SDL_BUTTON_MASK(SDL_BUTTON_MIDDLE);
	if (button == MouseButton::Right) return buttons & SDL_BUTTON_MASK(SDL_BUTTON_RIGHT);

	return false;
}

// Wayland does not let clients position their own toplevel windows or read the global
// cursor, so docking can only happen inside a single native window there
static bool hasDesktopCoordinates()
{
#ifdef __EMSCRIPTEN__
	return false;
#else
	auto driver = SDL_GetCurrentVideoDriver();

	return driver == nullptr || strcmp(driver, "wayland") != 0;
#endif
}

static void createSystemCursors()
{
	for (int i = 0; i < SDL_SYSTEM_CURSOR_COUNT; i++)
	{
		sdl3InputContext->cursors[i] = SDL_CreateSystemCursor((SDL_SystemCursor)i);
	}
}

void initSdl3(Services& services, const Sdl3InitParams& params)
{
	sdl3InputContext = new Sdl3InputContext();
	sdl3InputContext->initParams = params;

	printf("Initializing SDL3 service...\n");

	// Opt out of Windows DPI virtualization. The app receives physical pixels 1:1
	// and controls its own UI scale; the embedded manifest does the same from process start.
	SDL_SetHint("SDL_WINDOWS_DPI_AWARENESS", "permonitorv2");

	if (params.videoDriverHint && params.videoDriverHint[0])
		SDL_SetHint(SDL_HINT_VIDEO_DRIVER, params.videoDriverHint);

	if (params.initializeSdl)
	{
		SDL_SetMainReady();
		
		auto ok = SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS |
                SDL_INIT_JOYSTICK | SDL_INIT_HAPTIC | SDL_INIT_GAMEPAD | SDL_INIT_SENSOR);

		if (!ok)
		{
			printf("SDL initialize error: %s\n", SDL_GetError());
			delete sdl3InputContext;
			sdl3InputContext = nullptr;
			return;
		}

		sdl3InputContext->ownsSdlInit = true;
	}

	if (sdl3InputContext->initParams.gfxApi == Sdl3GfxApi::OpenGL)
	{
		//SDL_GL_SetAttribute(SDL_GL_MULTISAMPLEBUFFERS, 1);
		//SDL_GL_SetAttribute(SDL_GL_MULTISAMPLESAMPLES, 2);
		SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 3);
		SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0);
#ifdef __EMSCRIPTEN__
		SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_ES);
#else
		SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE);
#endif
	}
	else if (sdl3InputContext->initParams.gfxApi == Sdl3GfxApi::DX11)
	{
		//TODO: Init any DX11 specific SDL hints
	}
	else if (sdl3InputContext->initParams.gfxApi == Sdl3GfxApi::DX12)
	{
		//TODO: Init any DX12 specific SDL hints
	}

	createSystemCursors();
	SDL_SetHint(SDL_HINT_MOUSE_AUTO_CAPTURE, "0");
	SDL_SetHint(SDL_HINT_MOUSE_FOCUS_CLICKTHROUGH, "1");
	SDL_SetHint("SDL_BORDERLESS_WINDOWED_STYLE", "0");

	services.startTextInput = startTextInput;
	services.stopTextInput = stopTextInput;
	services.clipboardSetText = sdl3ClipboardSetText;
	services.clipboardGetText = sdl3ClipboardGetText;
	services.processWindowEvents = processWindowEvents;
	services.setCurrentWindow = setCurrentWindow;
	services.getCurrentWindow = getCurrentWindow;
	services.getFocusedWindow = getFocusedWindow;
	services.getHoveredWindow = getHoveredWindow;
	services.createWindow = createWindow;
	services.setWindowTitle = setWindowTitle;
	services.getWindowDisplayIndex = getWindowDisplayIndex;
	services.getDisplayCount = getDisplayCount;
	services.getDisplayInfo = getDisplayInfo;
	services.setWindowSize = setWindowSize;
	services.getWindowSize = getWindowSize;
	services.setWindowPosition = setWindowPosition;
	services.getWindowPosition = getWindowPosition;
	services.getWindowState = getWindowState;
	services.presentWindow = presentWindow;
	services.destroyWindow = destroyWindow;
	services.showWindow = showWindow;
	services.hideWindow = hideWindow;
	services.raiseWindow = raiseWindow;
	services.maximizeWindow = maximizeWindow;
	services.minimizeWindow = minimizeWindow;
	services.setCapture = setCapture;
	services.releaseCapture = releaseCapture;
	services.getAbsoluteMousePosition = getAbsoluteMousePosition;
	services.setAbsoluteMousePosition = setAbsoluteMousePosition;
	services.isMouseButtonDownNow = isMouseButtonDownNow;
	services.hasDesktopCoordinates = hasDesktopCoordinates;
	services.setCursor = setCursor;
	services.createCustomCursor = createCustomCursor;
	services.deleteCustomCursor = deleteCustomCursor;
	services.setCustomCursor = setCustomCursor;
	services.hideMouseCursor = hideMouseCursor;
	services.showMouseCursor = showMouseCursor;
}

void shutdownSdl3(Services& services)
{
	if (!sdl3InputContext)
		return;

	if (sdl3InputContext->initParams.gfxApi == Sdl3GfxApi::OpenGL)
	{
		// release GL objects while the context is still current; examples also call
		// shutdownOpenGL afterwards, where its handles are already zero and it is a no-op
		shutdownOpenGL(services);

		if (sdl3InputContext->ownsGlContext && sdl3InputContext->initParams.sdlGlContext)
			SDL_GL_DestroyContext(sdl3InputContext->initParams.sdlGlContext);
	}
	else if (sdl3InputContext->initParams.gfxApi == Sdl3GfxApi::DX11)
	{
		//TODO: Clean up DX11 specific context
	}
	else if (sdl3InputContext->initParams.gfxApi == Sdl3GfxApi::DX12)
	{
		//TODO: Clean up DX12 specific context
	}

	while (!sdl3InputContext->windows.empty())
		destroyWindow(sdl3InputContext->windows.back());

	for (size_t i = 0; i < sdl3InputContext->customCursors.size(); i++)
	{
		SDL_DestroyCursor(sdl3InputContext->customCursors[i]);
		SDL_DestroySurface(sdl3InputContext->customCursorSurfaces[i]);
	}

	for (int i = 0; i < SDL_SYSTEM_CURSOR_COUNT; i++)
	{
		if (sdl3InputContext->cursors[i])
		{
			SDL_DestroyCursor(sdl3InputContext->cursors[i]);
			sdl3InputContext->cursors[i] = nullptr;
		}
	}

	if (sdl3InputContext->ownsSdlInit)
		SDL_Quit();

	delete sdl3InputContext;
	sdl3InputContext = nullptr;

	services.startTextInput = nullptr;
	services.stopTextInput = nullptr;
	services.clipboardSetText = nullptr;
	services.clipboardGetText = nullptr;
	services.processWindowEvents = nullptr;
	services.setCurrentWindow = nullptr;
	services.getCurrentWindow = nullptr;
	services.getFocusedWindow = nullptr;
	services.getHoveredWindow = nullptr;
	services.createWindow = nullptr;
	services.setWindowTitle = nullptr;
	services.getWindowDisplayIndex = nullptr;
	services.getDisplayCount = nullptr;
	services.getDisplayInfo = nullptr;
	services.setWindowSize = nullptr;
	services.getWindowSize = nullptr;
	services.setWindowPosition = nullptr;
	services.getWindowPosition = nullptr;
	services.getWindowState = nullptr;
	services.presentWindow = nullptr;
	services.destroyWindow = nullptr;
	services.showWindow = nullptr;
	services.hideWindow = nullptr;
	services.raiseWindow = nullptr;
	services.maximizeWindow = nullptr;
	services.minimizeWindow = nullptr;
	services.setCapture = nullptr;
	services.releaseCapture = nullptr;
	services.getAbsoluteMousePosition = nullptr;
	services.setAbsoluteMousePosition = nullptr;
	services.isMouseButtonDownNow = nullptr;
	services.hasDesktopCoordinates = nullptr;
	services.setCursor = nullptr;
	services.createCustomCursor = nullptr;
	services.deleteCustomCursor = nullptr;
	services.setCustomCursor = nullptr;
	services.hideMouseCursor = nullptr;
	services.showMouseCursor = nullptr;
}

}
