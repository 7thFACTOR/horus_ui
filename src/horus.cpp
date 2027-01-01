#include <stdlib.h>
#include <algorithm>
#include <cmath>
#include <cstring>
#include "context.h"
#include "theme.h"
#include "atlas.h"
#include "util.h"
#include "renderer.h"
#include "docking.h"

namespace hui
{
static u8 colorChannelToU8(f32 value)
{
	if (!(value > 0.0f))
		return 0;

	if (value > 1.0f)
		value = 1.0f;

	return (u8)(value * 255.0f);
}

u32 Color::getRgba() const
{
	u32 col = 0;
	u8 *color = (u8*)&col;

	color[0] = colorChannelToU8(r);
	color[1] = colorChannelToU8(g);
	color[2] = colorChannelToU8(b);
	color[3] = colorChannelToU8(a);

	return col;
}

u32 Color::getArgb() const
{
	u32 col = 0;
	u8 *color = (u8*)&col;

	color[1] = colorChannelToU8(r);
	color[2] = colorChannelToU8(g);
	color[3] = colorChannelToU8(b);
	color[0] = colorChannelToU8(a);

	return col;
}

Color Color::random()
{
	return
	{
		(f32)rand() / (f32)RAND_MAX,
		(f32)rand() / (f32)RAND_MAX,
		(f32)rand() / (f32)RAND_MAX,
		1
	};
}

const Color Color::transparent(0, 0, 0, 0);
const Color Color::white(1, 1, 1, 1);
const Color Color::black(0, 0, 0, 1);
const Color Color::red(1, 0, 0, 1);
const Color Color::darkRed(.7f, 0, 0, 1);
const Color Color::veryDarkRed(.5f, 0, 0, 1);
const Color Color::green(0, 1, 0, 1);
const Color Color::darkGreen(0, 0.7f, 0, 1);
const Color Color::veryDarkGreen(0, 0.5f, 0, 1);
const Color Color::blue(0, 0, 1, 1);
const Color Color::darkBlue(0, 0, 0.7f, 1);
const Color Color::veryDarkBlue(0, 0, 0.5f, 1);
const Color Color::yellow(1, 1, 0, 1);
const Color Color::darkYellow(0.7f, 0.7f, 0, 1);
const Color Color::veryDarkYellow(0.5f, 0.5f, 0, 1);
const Color Color::magenta(1, 0, 1, 1);
const Color Color::cyan(0, 1, 1, 1);
const Color Color::darkCyan(0, .7, .7, 1);
const Color Color::veryDarkCyan(0, .5, .5, 1);
const Color Color::orange(1, 0.5f, 0, 1);
const Color Color::darkOrange(0.5f, 0.2f, 0, 1);
const Color Color::darkGray(0.3f, 0.3f, 0.3f, 1);
const Color Color::gray(0.5f, 0.5f, 0.5f, 1);
const Color Color::lightGray(0.7f, 0.7f, 0.7f, 1);
const Color Color::sky(0.f, 0.682f, 0.937f, 1);

HContext contextCreate(const Settings& settings)
{
	Context* context = new Context();

	HUI_ASSERT(context);
	context->settings = settings;
	context->history.setMaxEntries(settings.historyMaxEntries);

	// Wayland does not let clients position their own toplevel windows or read the global
	// cursor, so docking can only happen inside one native window there
	if (settings.services.hasDesktopCoordinates && !settings.services.hasDesktopCoordinates())
		context->settings.platformDesktopCoordinates = false;

	if (!context->settings.platformDesktopCoordinates)
		context->settings.dockAllowUndockingToNewNativeWindow = false;

	if (context->settings.dockingStyle == DockingGuidesStyle::Auto)
	{
#ifdef _WINDOWS
		context->settings.dockingStyle = DockingGuidesStyle::NativeWindows;
#elif _LINUX
		// resolves to native windows when the backend can position its own
		// toplevel windows and read the global cursor (x11/xwayland), the
		// check below downgrades it to inside-native-windows on wayland
		context->settings.dockingStyle = DockingGuidesStyle::NativeWindows;
#elif defined(__EMSCRIPTEN__)
		// the browser only has a single canvas, keep all docking inside it
		context->settings.dockingStyle = DockingGuidesStyle::InsideNativeWindows;
#endif
	}

	// the native windows docking style needs window positioning and global cursor coordinates
	if (!context->settings.platformDesktopCoordinates
		&& context->settings.dockingStyle == DockingGuidesStyle::NativeWindows)
		context->settings.dockingStyle = DockingGuidesStyle::InsideNativeWindows;

	return context;
}

void contextSet(HContext context)
{
	HUI_ASSERT(context);
	ctx = (Context*)context;
}

HContext contextGet()
{
	return ctx;
}

void contextDestroy(HContext context)
{
	HUI_ASSERT(context);

	Context* contextPtr = (Context*)context;
	Context* previousCtx = ctx;

	// teardown helpers reach services through the global context, so point it at
	// the context being destroyed for the duration of the deletion
	ctx = contextPtr;

	delete contextPtr;

	// never leave the global context pointing at freed memory
	ctx = previousCtx == contextPtr ? nullptr : previousCtx;
}

Settings& contextGetSettings()
{
	return ctx->settings;
}

void renderCallbackAdd(RenderCallback callback)
{
	ctx->renderer.cmdCallback(callback);
}

void clearBackground(const Color& color)
{
	ctx->renderer.cmdClearBackground(color);
}

void widgetSetNextDisabled(bool disabled)
{
	ctx->widget.nextDisabled = disabled;
}

void widgetPushDisabled(bool disabled)
{
	if (disabled)
		ctx->disabledNesting++;
}

void widgetPopDisabled()
{
	if (ctx->disabledNesting > 0)
		ctx->disabledNesting--;
}

bool widgetGetDisabled()
{
	return ctx->widget.nextDisabled || (ctx->disabledNesting > 0);
}

void widgetSetNextFocused()
{
	ctx->widget.nextFocused = true;
}

void widgetSetNextFocusable(bool focusable)
{
	ctx->widget.nextFocusable = focusable;
	ctx->widget.hasNextFocusable = true;
}

void addWidget(f32 height, bool useLineHeight)
{
	ctx->widget.disabled = ctx->widget.nextDisabled || (ctx->disabledNesting > 0);
	ctx->widget.nextDisabled = false;
	ctx->widget.changeEnded = false;
	ctx->widget.doubleClicked = false;
	ctx->widget.focusable = ctx->widget.nextFocusable;
	ctx->widget.nextFocusable = false;
	ctx->widget.hasNextFocusable = false;

	bool requestFocus = ctx->widget.nextFocused;
	ctx->widget.nextFocused = false;

	if (requestFocus && !ctx->widget.disabled)
	{
		ctx->widget.focusedId = ctx->id;
		ctx->focusChanged = true;
	}

	if (ctx->widget.hasNextHeight)
		height = ctx->widget.nextHeight * ctx->scale;
	else if (useLineHeight && ctx->settings.lineHeight > 0)
	{
		// text widgets grow above the line height only while a font is pushed
		height = ctx->fontStack.empty()
			? ctx->settings.lineHeight * ctx->scale
			: std::max(height, ctx->settings.lineHeight) * ctx->scale;
	}
	else
		height = (height + widgetGetPadding().y * 2.0f) * ctx->scale;

	// next width has priority over custom width
	f32 pixelWidth = ctx->layout.width;

	if (ctx->widget.hasNextWidth)
	{
		// nextWidth specifies the TOTAL widget width (including padding)
		// values at or under 1 are a fraction of the layout width
		pixelWidth = ctx->widget.nextWidth > 1.0f
			? ctx->widget.nextWidth * ctx->scale
			: ctx->widget.nextWidth * ctx->layout.width;
	}
	else if (ctx->widget.hasCustomWidth)
	{
		pixelWidth = ctx->widget.customWidth * ctx->scale;
	}

	f32 spacing = ctx->spacing * ctx->scale;

	// handle transition from sameLine back to normal layout
	if (!ctx->sameLine.enabled && ctx->sameLine.wasEnabled)
	{
		// end of same-line group - move to next line starting from the row baseline,
		// not the vertically centered position of the last widget
		ctx->position.x = ctx->sameLine.currentPosition.x;
		ctx->position.y = ctx->sameLine.currentPosition.y + ctx->sameLine.maxHeight + spacing;
		ctx->sameLine.wasEnabled = false;
		ctx->sameLine.maxHeight = 0;
		ctx->sameLine.lastLineWidth = 0; // reset to prevent stale values
	}

	if (!ctx->sameLine.enabled && !ctx->sameLine.wasEnabled)
	{
		ctx->sameLine.currentPosition = ctx->position;
		ctx->sameLine.maxHeight = 0;
		ctx->sameLine.lastLineWidth = 0; // reset for new line
	}

	// if in sameLine mode, align Y to the same line and advance X from previous widget
	if (ctx->sameLine.enabled)
	{
		// keep shorter widgets vertically centered against the tallest one so far in the line
		ctx->position.y = ctx->sameLine.currentPosition.y + std::max((ctx->sameLine.maxHeight - height) * 0.5f, 0.0f);

		// if first widget in sameLine, advance X by the previous normal widget's width
		if (!ctx->sameLine.wasEnabled)
		{
			ctx->position.x += ctx->sameLine.lastLineWidth + ctx->sameLine.nextSpacing * ctx->scale;
		}

		// if no custom width was defined, use remaining available width
		if (!ctx->widget.hasNextWidth && !ctx->widget.hasCustomWidth)
		{
			f32 consumedX = ctx->position.x - ctx->sameLine.currentPosition.x;
			pixelWidth = std::max(ctx->layout.width - consumedX, 0.0f);
		}
	}

	ctx->widget.width = pixelWidth;
	ctx->widget.rect.set(
		ctx->position.x,
		ctx->position.y,
		pixelWidth,
		height);
	ctx->lastWidgetRects[ctx->id] = ctx->widget.rect;

	// advance cursor after placing widget
	if (!ctx->sameLine.enabled)
	{
		// normal mode: advance Y (vertical)
		ctx->position.y += height + spacing;
		ctx->sameLine.lastLineWidth = pixelWidth; // track for sameLine transition
	}
	else
	{
		// sameLine mode: advance X (horizontal)
		ctx->position.x += pixelWidth + ctx->sameLine.nextSpacing * ctx->scale;
		ctx->sameLine.wasEnabled = true;
		ctx->sameLine.maxHeight = std::max(ctx->sameLine.maxHeight, height);
	}

	// track maximum X position for horizontal scrolling content width
	if (ctx->layout.type == LayoutType::ScrollView)
	{
		f32 widgetRightEdge = ctx->widget.rect.right();

		if (widgetRightEdge > ctx->maxContentWidth)
		{
			ctx->maxContentWidth = widgetRightEdge;
		}
	}

	ctx->widget.hasNextWidth = false;
	ctx->widget.hasNextHeight = false;
	ctx->widget.hasCustomWidth = false;
	ctx->sameLine.enabled = false;
}

void widgetSetFocusable()
{
	if (ctx->widget.disabled)
		return;

	if (ctx->widget.focusedId == ctx->id)
	{
		ctx->widget.focusedWidgetRect = ctx->widget.rect;
		ctx->widget.focusedScrollViewId = ctx->layout.type == LayoutType::ScrollView ? ctx->layout.id : 0;
	}

	ctx->focusableWidgets.push_back(ctx->id);
}

bool viewportImageSizeFit(
	f32 imageWidth, f32 imageHeight,
	f32 viewWidth, f32 viewHeight,
	f32& outNewWidth, f32& outNewHeight,
	bool ignoreHeight, bool ignoreWidth)
{
	f32 aspectRatio = 1.0f;

	outNewWidth = imageWidth;
	outNewHeight = imageHeight;

	if (imageWidth <= viewWidth
		&& imageHeight <= viewHeight)
	{
		return false;
	}

	bool resized = false;

	if (outNewWidth > viewWidth && !ignoreWidth)
	{
		if (outNewWidth < 0.0001f)
			outNewWidth = 0.0001f;

		aspectRatio = (f32)viewWidth / outNewWidth;
		outNewWidth = viewWidth;
		outNewHeight *= aspectRatio;
		resized = true;
	}

	if (outNewHeight > viewHeight && !ignoreHeight)
	{
		if (outNewHeight < 0.0001f)
			outNewHeight = 0.0001f;

		aspectRatio = (f32)viewHeight / outNewHeight;
		outNewHeight = viewHeight;
		outNewWidth *= aspectRatio;
		resized = true;
	}

	return resized;
}

void frameBegin()
{
	ctx->frameStartTime = std::chrono::high_resolution_clock::now();
	ctx->frameTimeRecorded = false;
	ctx->frameCount++;
	ctx->frameStartTextInputId = ctx->textInput.id;
	ctx->lastWidgetRects.clear();

	if (ctx->event.type == InputEvent::Type::WindowLostFocus)
		ctx->keyboardPressedId = 0;

	// swap focusable widgets lists
	std::swap(ctx->focusableWidgets, ctx->lastFrameFocusableWidgets);
	ctx->focusableWidgets.clear();
	// reserve some space to avoid allocations
	if (ctx->focusableWidgets.capacity() < ctx->lastFrameFocusableWidgets.size())
		ctx->focusableWidgets.reserve(ctx->lastFrameFocusableWidgets.size());

	// update the current mouse position from this frame's event before popup
	// trapping and editor event handling use it
	if (ctx->event.window)
	{
		if (ctx->event.type == InputEvent::Type::WindowMouseEnter && ctx->event.window != ctx->docking.dragIndicatorNativeWindow)
			ctx->lastHoveredNativeWindow = ctx->event.window;

		if (ctx->event.type == InputEvent::Type::WindowMouseLeave && ctx->event.window != ctx->docking.dragIndicatorNativeWindow)
			ctx->lastHoveredNativeWindow = 0;

		if (ctx->event.type == InputEvent::Type::MouseDown
			|| ctx->event.type == InputEvent::Type::MouseUp
			|| ctx->event.type == InputEvent::Type::MouseMove
			|| ctx->event.type == InputEvent::Type::MouseWheel)
		{
			if (ctx->event.window && ctx->event.window != ctx->docking.dragIndicatorNativeWindow)
			{
				ctx->lastHoveredNativeWindow = ctx->event.window;
				ctx->mousePosition = ctx->event.mouse.point;
			}
		}
	}
	else
	{
		// we need mouse position updated even if we're out of the window
		// use last hovered window as reference for the global position to subtract from
		if (ctx->lastHoveredNativeWindow && ctx->settings.platformDesktopCoordinates)
		{
			auto wndPos = ctx->settings.services.getWindowPosition(ctx->lastHoveredNativeWindow);
			auto absMousePos = ctx->settings.services.getAbsoluteMousePosition();
			ctx->mousePosition = absMousePos - wndPos;
		}
	}

	ctx->mouseInTrappedPopup = false;

	for (const auto& popup : ctx->popupStack)
	{
		if (!popup.active || !has(popup.flags, PopupFlags::LayerOnMouseInside))
			continue;

		Rect popupRect = { popup.position.x, popup.position.y, popup.width, popup.height };

		if (popupRect.contains(ctx->mousePosition))
		{
			ctx->mouseInTrappedPopup = true;
			ctx->trappedPopupRect = popupRect;
			break;
		}
	}

	if (ctx->textInput.id
		&& (!ctx->mouseInTrappedPopup
			|| ctx->trappedPopupRect.contains(ctx->textInput.rect)))
	{
		ctx->textInput.textChanged = false;
		ctx->textInput.processEvent(ctx->event);
	}

	if (ctx->activeMultilineInputId && ctx->textMultilineInput.count(ctx->activeMultilineInputId)
		&& (!ctx->mouseInTrappedPopup
			|| ctx->trappedPopupRect.contains(ctx->textMultilineInput[ctx->activeMultilineInputId].rect)))
	{
		ctx->textMultilineInput[ctx->activeMultilineInputId].textChanged = false;
		ctx->textMultilineInput[ctx->activeMultilineInputId].processEvent(ctx->event);
	}

	if (ctx->event.type == InputEvent::Type::Key
		&& ctx->event.key.code == KeyCode::Tab
		&& ctx->event.key.down
		&& !ctx->activeMultilineInputId // don't switch focus if editing multiline text
		&& !ctx->lastFrameFocusableWidgets.empty())
	{
		bool shift = has(ctx->event.key.modifiers, KeyModifiers::Shift);
		size_t currentIndex = ~0;

		// find current focused widget index
		for (size_t i = 0; i < ctx->lastFrameFocusableWidgets.size(); i++)
		{
			if (ctx->lastFrameFocusableWidgets[i] == ctx->widget.focusedId)
			{
				currentIndex = i;
				break;
			}
		}

		if (currentIndex == ~0)
		{
			// if nothing focused, start from beginning (or end if shift)
			if (shift)
				ctx->widget.focusedId = ctx->lastFrameFocusableWidgets.back();
			else
				ctx->widget.focusedId = ctx->lastFrameFocusableWidgets.front();
		}
		else
		{
			if (shift)
			{
				if (currentIndex > 0)
					ctx->widget.focusedId = ctx->lastFrameFocusableWidgets[currentIndex - 1];
				else
					ctx->widget.focusedId = ctx->lastFrameFocusableWidgets.back(); // wrap to end
			}
			else
			{
				if (currentIndex < ctx->lastFrameFocusableWidgets.size() - 1)
					ctx->widget.focusedId = ctx->lastFrameFocusableWidgets[currentIndex + 1];
				else
					ctx->widget.focusedId = ctx->lastFrameFocusableWidgets.front(); // wrap to start
			}
		}

		ctx->focusChanged = true;
	}

	ctx->mustRedraw = false;
	ctx->skipRenderAndInput = false;
	ctx->widget.disabled = false;
	ctx->widget.nextDisabled = false;
	ctx->widget.hasNextWidth = false;
	ctx->widget.hasCustomWidth = false;
	ctx->widget.hasNextHeight = false;
	ctx->widget.nextFocusable = false;
	ctx->widget.hasNextFocusable = false;
	ctx->widget.nextFocused = false;
	ctx->widget.focusedScrollViewId = 0;
	ctx->widget.nextWidth = 0.0f;
	ctx->widget.nextHeight = 0.0f;
	ctx->widget.customWidth = 0.0f;
	ctx->disabledNesting = 0;
	ctx->layerIndex = 0;
	ctx->maxLayerIndex = 0;

	// pre-set the max layer to the popups that are still open from the previous
	// frame, so window content (layer 0) is not hovered/clicked under a popup
	// that sits on top of it
	for (const auto& popup : ctx->popupStack)
	{
		if (!popup.active)
			continue;

		const bool layerOnMouseInside = has(popup.flags, PopupFlags::LayerOnMouseInside)
			&& Rect(popup.position.x, popup.position.y, popup.width, popup.height).contains(ctx->mousePosition);

		if (!has(popup.flags, PopupFlags::SameLayer) || layerOnMouseInside)
			ctx->maxLayerIndex++;
	}

	ctx->widget.nextFocusableId = 0;
	ctx->menuDepth = 0;
	ctx->popupIndex = 0;
	ctx->menuItemChosen = false;
	ctx->dragDrop.foundDropTarget = false;
	ctx->dragDrop.allowDrop = false;
	ctx->widget.hoveredId = 0;
	ctx->widget.hoveredType = WidgetType::None;
	ctx->widget.changeEnded = false;
	ctx->totalTime += ctx->settings.deltaTime;
	ctx->sameLine.wasEnabled = false;
	ctx->fontStack.clear();
	ctx->rendererFontStack.clear();

	ctx->padding[(i32)PaddingType::Layout] = ctx->settings.defaultLayoutPadding;
	ctx->padding[(i32)PaddingType::ScrollView] = ctx->settings.defaultScrollViewPadding;
	ctx->padding[(i32)PaddingType::Widget] = ctx->settings.defaultWidgetPadding;
	ctx->savedEventType = ctx->event.type;

	for (auto& popup : ctx->popupStack)
	{
		popup.alreadyClosedWithEscape = false;
		popup.alreadyClickedOnSomething = false;
	}

	ctx->alreadyClickedOnSomething = false;

	if ((ctx->event.type == InputEvent::Type::MouseDown && ctx->event.mouse.button == MouseButton::Right)
		|| ctx->event.type == InputEvent::Type::WindowLostFocus)
	{
		ctx->contextMenuPressWidgetId = 0;
	}

	mouseCursorSetType(MouseCursorType::Arrow);
	updateDockingSystem();
}

void deferredDeleteObjects()
{
	windowApplyPendingHides();

	for (auto& wnd : ctx->docking.windowsToDelete)
	{
		cancelDockingDragForWindow(wnd);

		auto iter = ctx->docking.windows.find(wnd->id);

		if (iter != ctx->docking.windows.end())
		{
			ctx->docking.windows.erase(iter);
		}

		// a window closed through the docking system already recorded its rect in
		// screen coordinates, keep that one
		if (wnd->dockNode && !ctx->docking.closedWindowsRects.count(wnd->id))
			ctx->docking.closedWindowsRects[wnd->id] = wnd->dockNode->rect;

		if (ctx->docking.hiddenWindows.count(wnd->id) == 0)
		{
			auto iterWnd = ctx->docking.windowsDockNodeAssignments.find(wnd->id);

			if (iterWnd != ctx->docking.windowsDockNodeAssignments.end())
			{
				ctx->docking.windowsDockNodeAssignments.erase(iterWnd);
			}
		}

		if (ctx->currentWindow == wnd)
			ctx->currentWindow = nullptr;

		if (ctx->docking.focusedWindow == wnd)
			ctx->docking.focusedWindow = nullptr;

		delete wnd;
	}

	for (auto& dn : ctx->docking.dockNodesToDelete)
	{
		auto iterMap = ctx->docking.dockNodeIdsMap.find(dn->id);

		if (iterMap != ctx->docking.dockNodeIdsMap.end())
			ctx->docking.dockNodeIdsMap.erase(iterMap);

		if (ctx->docking.hoveredNode == dn)
			ctx->docking.hoveredNode = nullptr;

		if (ctx->docking.lastHoveredNode == dn)
			ctx->docking.lastHoveredNode = nullptr;

		if (ctx->docking.dockToNode == dn)
			ctx->docking.dockToNode = nullptr;

		if (ctx->docking.resizingNode == dn)
			ctx->docking.resizingNode = nullptr;

		if (ctx->docking.currentDockNode == dn)
			ctx->docking.currentDockNode = nullptr;

		delete dn;
	}

	for (auto& wnd : ctx->docking.nativeWindowsToDelete)
	{
		if (!wnd)
			continue;

		auto iter = ctx->docking.rootNativeWindowDockNodes.find(wnd);

		if (iter != ctx->docking.rootNativeWindowDockNodes.end())
		{
			ctx->docking.rootNativeWindowDockNodes.erase(iter);
		}

		auto iter2 = std::find(ctx->nativeWindows.begin(), ctx->nativeWindows.end(), wnd);

		if (iter2 != ctx->nativeWindows.end())
		{
			ctx->nativeWindows.erase(iter2);
		}

		ctx->renderer.windowContextRemove(wnd);
		ctx->settings.services.destroyWindow(wnd);

		if (ctx->lastHoveredNativeWindow == wnd)
			ctx->lastHoveredNativeWindow = nullptr;

		if (ctx->docking.dragIndicatorNativeWindow == wnd)
			ctx->docking.dragIndicatorNativeWindow = nullptr;
	}

	ctx->docking.dockNodesToDelete.clear();
	ctx->docking.windowsToDelete.clear();
	ctx->docking.nativeWindowsToDelete.clear();
}

void frameEnd()
{
	//TODO: check stacks to see if there is are items on them
	// the stacks should be empty, otherwise push/pop count not matching
	ctx->focusChanged = false;
	ctx->mouseMoved = false;

	// popups are immediate mode: any popup that was not begun this frame was dropped
	// by its owner without calling popupClose, so release it and its layer
	for (auto& popup : ctx->popupStack)
	{
		if (!popup.active || popup.lastUsedFrame == ctx->frameCount)
			continue;

		popup.active = false;
		if (popup.startedToDrag || popup.draggingPopup)
		{
			windowReleaseCapture();
			popup.startedToDrag = false;
			popup.draggingPopup = false;
		}

		popup.opened = false;

		if (popup.layerIncremented)
		{
			layerDecrementWindowMaxLayerIndex();
			popup.layerIncremented = false;
		}

		// mirror popupClose: non-tooltip popups release only focus/capture/editor state they owned
		if (popup.widgetElementId != WidgetElementId::TooltipBody)
		{
			if (popup.lastTextInputId && ctx->textInput.id == popup.lastTextInputId)
			{
				ctx->textInput.changeEndedId = ctx->textInput.id;
				ctx->textInput.changeEndedFrame = ctx->frameCount;
				ctx->textInput.id = 0;
				ctx->textInput.editNow = false;
				ctx->textInput.composing = false;
				ctx->textInput.compositionText.clear();
				ctx->settings.services.stopTextInput();
			}

			if (popup.lastMultilineInputId && ctx->activeMultilineInputId == popup.lastMultilineInputId)
			{
				auto iter = ctx->textMultilineInput.find(popup.lastMultilineInputId);

				if (iter != ctx->textMultilineInput.end())
				{
					iter->second.changeEndedId = iter->second.id;
					iter->second.changeEndedFrame = ctx->frameCount;
					iter->second.id = 0;
					iter->second.editNow = false;
					iter->second.composing = false;
					iter->second.compositionText.clear();
				}

				ctx->activeMultilineInputId = 0;
				ctx->settings.services.stopTextInput();
			}

			if (popup.lastFocusedId && ctx->widget.focusedId == popup.lastFocusedId)
				ctx->widget.focusedId = 0;

			if (popup.lastCaptureId && ctx->widget.captureId == popup.lastCaptureId)
			{
				ctx->widget.captureId = 0;
				windowReleaseCapture();
			}
		}

		if (!has(popup.flags, PopupFlags::SameLayer))
		{
			ctx->contextMenuActive = false;
			ctx->contextMenuClicked = false;
			ctx->contextMenuWidgetId = 0;
		}
	}

	bool dragEndEvent = ctx->event.type == InputEvent::Type::MouseUp
		|| ctx->event.type == InputEvent::Type::WindowLostFocus;

	if (dragEndEvent)
	{
		ctx->dragDrop.begunDragging = false;
		ctx->dragDrop.dragging = false;
		ctx->dragDrop.draggingIntent = false;
		ctx->dragDrop.dragObject = nullptr;
		ctx->dragDrop.dragObjectType = 0;
		ctx->dragDrop.dropAllowedCursor = 0;
		ctx->comboSlider.pressedElementId = 0;
	}

	if (ctx->dragDrop.begunDragging)
	{
		if (ctx->dragDrop.foundDropTarget)
		{
			if (ctx->dragDrop.dropAllowedCursor)
				mouseCursorSet(ctx->dragDrop.dropAllowedCursor);
			else
				mouseCursorSetType(MouseCursorType::HandPointing);
		}
		else
		{
			mouseCursorSetType(MouseCursorType::No);
		}
	}

	if (ctx->mouseCursor != MouseCursorType::Custom)
	{
		ctx->settings.services.setCursor(ctx->mouseCursor);
	}
	else if (ctx->customMouseCursor)
	{
		ctx->settings.services.setCustomCursor(ctx->customMouseCursor);
	}

	overlayToolbarsCleanupStale();

	ctx->event.type = ctx->savedEventType;
	ctx->positionStack.clear();
}

void renderBegin()
{
	ctx->renderer.begin();
}

void renderEnd()
{
	ctx->renderer.end();
}

HUI_API f32 frameTimeGetLastMs()
{
	return ctx->lastFrameTimeMs;
}

HUI_API f32 frameTimeGetPeakMs()
{
	return ctx->peakFrameTimeMs;
}

HUI_API f32 frameTimeGetAvgMs()
{
	return ctx->avgFrameTimeMs;
}

void contextUpdate()
{
	u32 timeoutMs = 0;

	if (ctx->settings.fpsThrottleEnable)
	{
		if (hasNothingToDo())
		{
			ctx->idleTime += ctx->settings.deltaTime;
		}
		else
		{
			ctx->idleTime = 0;
		}

		f32 t = ctx->idleTime / ctx->settings.fpsThrottleGradualTime;
		if (t > 1.0f) t = 1.0f;

		f32 targetFps = (f32)ctx->settings.fpsThrottleMaxFps + t * ((f32)ctx->settings.fpsThrottleMinFps - (f32)ctx->settings.fpsThrottleMaxFps);
		f32 targetFrameTimeMs = 1000.0f / targetFps;

		// if we have something to do (like animations or input happened last frame), we don't want to wait
		if (!hasNothingToDo())
		{
			timeoutMs = 0;
		}
		else
		{
			timeoutMs = (u32)std::max(0.0f, targetFrameTimeMs - ctx->lastFrameTimeMs);
		}
	}

	inputEventClearQueue();
	ctx->settings.services.processWindowEvents(timeoutMs);

	// track Ctrl key state from queued events
	for (auto& ev : ctx->events)
	{
		if (ev.type == InputEvent::Type::Key
			&& (ev.key.code == KeyCode::LControl || ev.key.code == KeyCode::RControl))
		{
			ctx->tooltip.ctrlDown = ev.key.down;
		}
		else if (ev.type == InputEvent::Type::MouseMove
			|| ev.type == InputEvent::Type::MouseDown
			|| ev.type == InputEvent::Type::MouseUp
			|| ev.type == InputEvent::Type::MouseWheel)
		{
			ctx->tooltip.ctrlDown = has(ev.mouse.modifiers, KeyModifiers::Control);
		}
		else if (ev.type == InputEvent::Type::Key)
		{
			ctx->tooltip.ctrlDown = has(ev.key.modifiers, KeyModifiers::Control);
		}
	}

	// tooltip handling
	//TODO: move to own func
	if (ctx->tooltip.id && ctx->tooltip.id != ctx->tooltip.lastId && !ctx->tooltip.show)
	{
		ctx->tooltip.timer += ctx->settings.deltaTime;
	}

	if (!ctx->tooltip.wasShown)
	{
		ctx->tooltip.resetTimer += ctx->settings.deltaTime;
	}

	if (!ctx->tooltip.show && ctx->tooltip.id
		&& (ctx->tooltip.timer >= ctx->tooltip.delayToShow
			|| ctx->tooltip.resetTimer < ctx->tooltip.delayToShowConsecutive))
	{
		ctx->tooltip.show = true;
		ctx->mustRedraw = true;
		ctx->tooltip.timer = 0;
		ctx->tooltip.lastId = 0;
		ctx->tooltip.closeTooltipPopup = false;
	}
	else if (ctx->tooltip.show && !ctx->tooltip.wasShown && !ctx->tooltip.ctrlDown)
	{
		ctx->tooltip.timer = 0;
		ctx->tooltip.resetTimer = 0;
		ctx->tooltip.show = false;
		ctx->tooltip.id = 0;
		ctx->tooltip.closeTooltipPopup = true;
	}

	if (ctx->tooltip.show && !ctx->tooltip.ctrlDown)
	{
		ctx->tooltip.position = ctx->mousePosition;
	}

	ctx->tooltip.wasShown = false;
	ctx->tooltip.customPopupStarted = false;
}

bool hasNothingToDo()
{
	return !ctx->mustRedraw
		&& !ctx->mouseMoved
		&& !ctx->events.size()
		&& !ctx->docking.dragStarted;
}

void skipRenderingThisFrame(bool disable)
{
	ctx->renderer.disableRendering = disable;
}

void forceRepaint()
{
	ctx->mustRedraw = true;
}

void skipFrame()
{
	ctx->setSkipRenderAndInput(true);
}

bool clipboardSetText(const char* text)
{
	return ctx->settings.services.clipboardSetText(text);
}

bool clipboardGetText(char* outText, u32 maxTextSize)
{
	return ctx->settings.services.clipboardGetText(outText, maxTextSize);
}

const InputEvent& inputEventGet()
{
	return ctx->event;
}

bool inputWasConsumed()
{
	return ctx->alreadyClickedOnSomething;
}

void mouseCursorSetType(MouseCursorType type)
{
	ctx->mouseCursor = type;
}

HMouseCursor mouseCursorCreate(Rgba32* pixels, u32 width, u32 height, u32 hotSpotX, u32 hotSpotY)
{
	return ctx->settings.services.createCustomCursor(pixels, width, height, hotSpotX, hotSpotY);
}

void mouseCursorDestroy(HMouseCursor cursor)
{
	ctx->settings.services.deleteCustomCursor(cursor);

	if (ctx->dragDrop.dropAllowedCursor == cursor)
		ctx->dragDrop.dropAllowedCursor = 0;

	if (ctx->customMouseCursor == cursor)
	{
		ctx->customMouseCursor = nullptr;

		if (ctx->mouseCursor == MouseCursorType::Custom)
		{
			ctx->mouseCursor = MouseCursorType::Arrow;
			ctx->settings.services.setCursor(ctx->mouseCursor);
		}
	}
}

void mouseCursorSet(HMouseCursor cursor)
{
	ctx->mouseCursor = MouseCursorType::Custom;
	ctx->customMouseCursor = cursor;
}

void nativeWindowSetCurrent(HNativeWindow wnd)
{
	ctx->settings.services.setCurrentWindow(wnd);
	auto size = ctx->settings.services.getWindowSize(wnd);
	ctx->renderer.nativeWindowSetCurrent(wnd);
	ctx->renderer.setWindowSize(size);
	ctx->hoveringThisWindow = ctx->lastHoveredNativeWindow == wnd;
}

static void presentWindow(HNativeWindow wnd)
{
	nativeWindowSetCurrent(wnd);

	auto size = ctx->settings.services.getWindowSize(wnd);
	auto iterWnd = ctx->docking.rootNativeWindowDockNodes.find(wnd);

	if (iterWnd != ctx->docking.rootNativeWindowDockNodes.end())
	{
		ctx->renderer.begin();
		dockNodeTabs(iterWnd->second);
		drawDockingOverlay(wnd, Rect(0.0f, 0.0f, size.x, size.y));
		ctx->renderer.end();
	}

	ctx->renderer.executeDrawCommands(wnd);
	ctx->settings.services.presentWindow(wnd);
}

static void recordFrameTime()
{
	if (ctx->frameTimeRecorded)
		return;

	ctx->frameTimeRecorded = true;

	auto frameEndTime = std::chrono::high_resolution_clock::now();
	std::chrono::duration<double, std::milli> frameDuration = frameEndTime - ctx->frameStartTime;
	ctx->lastFrameTimeMs = (f32)frameDuration.count();

	if (ctx->lastFrameTimeMs > ctx->peakFrameTimeMs)
		ctx->peakFrameTimeMs = ctx->lastFrameTimeMs;

	// average over a one-second wall-clock window
	ctx->avgFrameTimeAccumMs += ctx->lastFrameTimeMs;
	ctx->avgFrameTimeAccumCount++;

	if (ctx->avgFrameTimeWindowStart.time_since_epoch().count() == 0)
		ctx->avgFrameTimeWindowStart = frameEndTime;

	std::chrono::duration<double> windowDuration = frameEndTime - ctx->avgFrameTimeWindowStart;

	if (windowDuration.count() >= 1.0 && ctx->avgFrameTimeAccumCount > 0)
	{
		ctx->avgFrameTimeMs = ctx->avgFrameTimeAccumMs / (f32)ctx->avgFrameTimeAccumCount;
		ctx->avgFrameTimeAccumMs = 0.0f;
		ctx->avgFrameTimeAccumCount = 0;
		ctx->avgFrameTimeWindowStart = frameEndTime;
	}
}

void present()
{
	// first, delete pending objects so we dont access them
	deferredDeleteObjects();

	if (ctx->renderer.allowRendering())
	{
		for (auto& wnd : ctx->nativeWindows)
		{
			presentWindow(wnd);
		}
	}

	ctx->renderer.resetWindowContexts();
	ctx->renderer.skipRender = false;
	ctx->renderer.disableRendering = false;

	recordFrameTime();
}

void presentNativeWindow(HNativeWindow nativeWnd)
{
	// first, delete pending objects so we dont access them
	deferredDeleteObjects();

	if (ctx->renderer.allowRendering())
	{
		presentWindow(nativeWnd);
	}

	ctx->renderer.resetWindowContexts();
	ctx->renderer.skipRender = false;
	ctx->renderer.disableRendering = false;

	recordFrameTime();
}

void inputEventCancel()
{
	ctx->event.clearDropFilename();
	ctx->event.type = InputEvent::Type::None;
}

void inputEventAdd(const InputEvent& event)
{
	ctx->events.push_back(event);
}

void inputEventClearQueue()
{
	ctx->event = InputEvent();
	ctx->events.clear();
}

void inputSetMouseMoved(bool moved)
{
	ctx->mouseMoved = moved;
}

size_t inputEventGetCount()
{
	return ctx->events.size();
}

InputEvent inputEventGetAtIndex(size_t index)
{
	if (index >= ctx->events.size())
		return InputEvent();

	return ctx->events[index];
}

void inputEventSet(const InputEvent& event)
{
	ctx->event = event;
}

void shutdown()
{
}

DockNodeId dockNodeCreateRoot(HNativeWindow nativeWnd)
{
	HUI_ASSERT(nativeWnd);
	auto node = dockNodeRootCreateInternal(nativeWnd);
	HUI_ASSERT(node);

	ctx->nativeWindows.push_back(nativeWnd);
	ctx->docking.dockNodeIdsMap[node->id] = node;

	return node->id;
}

void dockNodeDeleteChildren(DockNodeId rootNodeId)
{
	auto iter = ctx->docking.dockNodeIdsMap.find(rootNodeId);
	DockNode* node = iter != ctx->docking.dockNodeIdsMap.end() ? iter->second : nullptr;

	if (node)
	{
		node->removeWindowsAndDeleteChildrenRecursive();
	}
}

void dockNodeSplit(DockNodeId nodeId, DockNodeSplitType splitType, f32 firstNodeSizeUnitPercent, DockNodeId* outNodeId1, DockNodeId* outNodeId2)
{
	if ((splitType != DockNodeSplitType::Top
		&& splitType != DockNodeSplitType::Bottom
		&& splitType != DockNodeSplitType::Left
		&& splitType != DockNodeSplitType::Right)
		|| !std::isfinite(firstNodeSizeUnitPercent))
		return;

	firstNodeSizeUnitPercent = std::clamp(firstNodeSizeUnitPercent, 0.0f, 1.0f);

	auto nodeIter = ctx->docking.dockNodeIdsMap.find(nodeId);

	if (nodeIter == ctx->docking.dockNodeIdsMap.end() || !nodeIter->second)
		return;

	DockNode* nodeToSplit = nodeIter->second;
	DockNode* newNode1 = new DockNode();
	DockNode* newNode2 = new DockNode();

	ctx->docking.dockNodeIdsMap[newNode1->id] = newNode1;
	ctx->docking.dockNodeIdsMap[newNode2->id] = newNode2;

	auto node1Id = newNode1->id;
	*newNode1 = *nodeToSplit;
	newNode1->id = node1Id;
	newNode1->parent = nodeToSplit;
	newNode1->adoptChildren();
	newNode1->adoptWindows();

	// move the node contents to the new node instead of leaving copies behind
	for (auto& wnd : newNode1->windows)
		ctx->docking.windowsDockNodeAssignments[wnd->id] = newNode1->id;

	nodeToSplit->windows.clear();
	nodeToSplit->children.clear();

	newNode2->nativeWindow = nodeToSplit->nativeWindow;
	newNode2->parent = nodeToSplit;

	switch (splitType)
	{
	case DockNodeSplitType::Top:
	case DockNodeSplitType::Left:
		if (splitType == DockNodeSplitType::Top)
		{
			newNode1->rect.height = firstNodeSizeUnitPercent;
			newNode2->rect.height = 1.0f - firstNodeSizeUnitPercent;
		}
		else
		{
			newNode1->rect.width = firstNodeSizeUnitPercent;
			newNode2->rect.width = 1.0f - firstNodeSizeUnitPercent;
		}
		nodeToSplit->children.push_back(newNode1);
		nodeToSplit->children.push_back(newNode2);
		if (outNodeId1) *outNodeId1 = newNode1->id;
		if (outNodeId2) *outNodeId2 = newNode2->id;
		break;
	case DockNodeSplitType::Bottom:
	case DockNodeSplitType::Right:
		if (splitType == DockNodeSplitType::Bottom)
		{
			newNode2->rect.height = firstNodeSizeUnitPercent;
			newNode1->rect.height = 1.0f - firstNodeSizeUnitPercent;
		}
		else
		{
			newNode2->rect.width = firstNodeSizeUnitPercent;
			newNode1->rect.width = 1.0f - firstNodeSizeUnitPercent;
		}

		nodeToSplit->children.push_back(newNode2);
		nodeToSplit->children.push_back(newNode1);
		if (outNodeId1) *outNodeId1 = newNode2->id;
		if (outNodeId2) *outNodeId2 = newNode1->id;
		break;
	}

	switch (splitType)
	{
	case DockNodeSplitType::Top:
	case DockNodeSplitType::Bottom:
		nodeToSplit->type = DockNode::Type::Vertical;
		break;
	case DockNodeSplitType::Left:
	case DockNodeSplitType::Right:
		nodeToSplit->type = DockNode::Type::Horizontal;
		break;
	}
}

void dockNodeSetWindow(DockNodeId parentNodeId, const char* windowId)
{
	auto iter = ctx->docking.dockNodeIdsMap.find(parentNodeId);

	// validate the node id and the window id before touching the maps
	if (iter == ctx->docking.dockNodeIdsMap.end() || !iter->second || !windowId)
		return;

	ctx->docking.windowsDockNodeAssignments[windowId] = iter->second->id;
}

void dockNodeLayoutRecalculate()
{
	for (auto& pair : ctx->docking.rootNativeWindowDockNodes)
	{
		dockNodeRecalculateLayout(pair.second);
	}
}

void dockNodeSetDockArea(DockNodeId nodeId)
{
	ctx->docking.dockAreaNodeId = nodeId;
}

void dockNodeSetDockAreaByWindow(const char* windowId)
{
	if (!windowId)
		return;

	auto iter = ctx->docking.windows.find(windowId);

	if (iter == ctx->docking.windows.end() || !iter->second || !iter->second->dockNode)
		return;

	DockNode* node = iter->second->dockNode;

	// walk up to the highest node below the native window root
	while (node->parent && node->parent->parent)
		node = node->parent;

	ctx->docking.dockAreaNodeId = node->parent ? node->id : 0;
}

DockNodeId dockNodeGetDockArea()
{
	if (!ctx->docking.dockAreaNodeId)
		return 0;

	return ctx->docking.dockNodeIdsMap.count(ctx->docking.dockAreaNodeId) ? ctx->docking.dockAreaNodeId : 0;
}

HTheme themeCreate(u32 atlasTextureSize)
{
	Theme* theme = new Theme(atlasTextureSize);

	ctx->themes.push_back(theme);

	return theme;
}

void themeSetUserSetting(HTheme theme, const char* name, const char* value)
{
	if (!theme || !name || !value)
		return;

	((Theme*)theme)->userSettings[name] = value;
}

const char* themeGetUserSetting(HTheme theme, const char* name)
{
	Theme* themePtr = (Theme*)theme;

	if (!themePtr || !name)
		return nullptr;

	auto iter = themePtr->userSettings.find(name);

	if (iter == themePtr->userSettings.end())
		return nullptr;

	return iter->second.c_str();
}

HImage themeAddImage(HTheme theme, const char* id, const ImageData& imgData)
{
	if (!theme || !id)
		return nullptr;

	Theme* themePtr = (Theme*)theme;
	ImageId nid = hashString(id);

	auto iter = themePtr->images.find(nid);

	if (iter != themePtr->images.end())
	{
		return iter->second;
	}

	if ((imgData.width || imgData.height) && !imgData.pixels)
		return nullptr;

	Image* timg = new Image();

	timg->width = imgData.width;
	timg->height = imgData.height;
	size_t pixelCount = (size_t)imgData.width * (size_t)imgData.height;
	timg->pixels.resize(pixelCount);

	if (pixelCount)
		memcpy(timg->pixels.data(), imgData.pixels, sizeof(Rgba32) * pixelCount);

	themePtr->images[nid] = timg;

	// Mark atlas as dirty so it can be rebuilt
	themePtr->atlasDirty = true;

	return timg;
}

HImage themeGetImage(HTheme theme, const char* id)
{
	if (!theme || !id)
		return nullptr;

	Theme* themePtr = (Theme*)theme;

	auto iter = themePtr->images.find(hashString(id));

	if (iter != themePtr->images.end())
		return iter->second;

	return nullptr;
}

Point imageGetDimensions(HImage image)
{
	Image* img = (Image*)image;

	if (!img)
	{
		return Point();
	}

	return { (f32)img->width, (f32)img->height };
}

void widgetSetStyle(WidgetType widgetType, const char* styleName)
{
	//TODO: more automatic correlation between widget type and its element types, to avoid manual switch
	// to not force using map to search for the current style for all widgets, this might be the only way
	// switch might be faster than map tho
	switch (widgetType)
	{
	case WidgetType::Window:
		ctx->theme->elements[(u32)WidgetElementId::WindowBody].setStyle(styleName);
		ctx->theme->elements[(u32)WidgetElementId::WindowHorizontalSplitter].setStyle(styleName);
		ctx->theme->elements[(u32)WidgetElementId::WindowVerticalSplitter].setStyle(styleName);
		break;
	case WidgetType::Layout:
		break;
	case WidgetType::Tooltip:
		ctx->theme->elements[(u32)WidgetElementId::TooltipBody].setStyle(styleName);
		break;
	case WidgetType::Button:
		ctx->theme->elements[(u32)WidgetElementId::ButtonBody].setStyle(styleName);
		break;
	case WidgetType::ButtonGroup:
		ctx->theme->elements[(u32)WidgetElementId::ButtonGroupLeftBody].setStyle(styleName);
		ctx->theme->elements[(u32)WidgetElementId::ButtonGroupMiddleBody].setStyle(styleName);
		ctx->theme->elements[(u32)WidgetElementId::ButtonGroupRightBody].setStyle(styleName);
		break;
	case WidgetType::ImageButton:
		ctx->theme->elements[(u32)WidgetElementId::ImageButtonBody].setStyle(styleName);
		ctx->theme->elements[(u32)WidgetElementId::ImageButtonDropDownArrow].setStyle(styleName);
		break;
	case WidgetType::TextInput:
		ctx->theme->elements[(u32)WidgetElementId::TextInputBody].setStyle(styleName);
		ctx->theme->elements[(u32)WidgetElementId::TextInputCaret].setStyle(styleName);
		ctx->theme->elements[(u32)WidgetElementId::TextInputSelection].setStyle(styleName);
		ctx->theme->elements[(u32)WidgetElementId::TextInputDefaultText].setStyle(styleName);
		ctx->theme->elements[(u32)WidgetElementId::TextInputFilterClearImage].setStyle(styleName);
		break;
	case WidgetType::MultilineTextInput:
		ctx->theme->elements[(u32)WidgetElementId::MultilineTextInputBody].setStyle(styleName);
		ctx->theme->elements[(u32)WidgetElementId::TextInputCaret].setStyle(styleName); // reuse caret
		ctx->theme->elements[(u32)WidgetElementId::TextInputSelection].setStyle(styleName); // reuse selection
		ctx->theme->elements[(u32)WidgetElementId::MultilineTextInputLineNumbers].setStyle(styleName);
		ctx->theme->elements[(u32)WidgetElementId::MultilineTextInputCurrentLineHighlight].setStyle(styleName);
		break;
	case WidgetType::Slider:
		ctx->theme->elements[(u32)WidgetElementId::SliderBody].setStyle(styleName);
		ctx->theme->elements[(u32)WidgetElementId::SliderBodyFilled].setStyle(styleName);
		ctx->theme->elements[(u32)WidgetElementId::SliderKnob].setStyle(styleName);
		break;
	case WidgetType::Progress:
		ctx->theme->elements[(u32)WidgetElementId::ProgressBack].setStyle(styleName);
		ctx->theme->elements[(u32)WidgetElementId::ProgressFill].setStyle(styleName);
		break;
	case WidgetType::Spinner:
		ctx->theme->elements[(u32)WidgetElementId::SpinnerBody].setStyle(styleName);
		ctx->theme->elements[(u32)WidgetElementId::SpinnerTrack].setStyle(styleName);
		break;
	case WidgetType::Image:
		break;
	case WidgetType::Check:
		ctx->theme->elements[(u32)WidgetElementId::CheckBody].setStyle(styleName);
		ctx->theme->elements[(u32)WidgetElementId::CheckMark].setStyle(styleName);
		ctx->theme->elements[(u32)WidgetElementId::CheckMarkIndeterminate].setStyle(styleName);
		break;
	case WidgetType::Radio:
		ctx->theme->elements[(u32)WidgetElementId::RadioBody].setStyle(styleName);
		ctx->theme->elements[(u32)WidgetElementId::RadioMark].setStyle(styleName);
		break;
	case WidgetType::Label:
		ctx->theme->elements[(u32)WidgetElementId::LabelBody].setStyle(styleName);
		break;
	case WidgetType::Expandable:
		ctx->theme->elements[(u32)WidgetElementId::ExpandableBody].setStyle(styleName);
		ctx->theme->elements[(u32)WidgetElementId::ExpandableCollapsedArrow].setStyle(styleName);
		ctx->theme->elements[(u32)WidgetElementId::ExpandableExpandedArrow].setStyle(styleName);
		break;
	case WidgetType::TreeNode:
		ctx->theme->elements[(u32)WidgetElementId::TreeNodeBody].setStyle(styleName);
		ctx->theme->elements[(u32)WidgetElementId::TreeNodeCollapsedArrow].setStyle(styleName);
		ctx->theme->elements[(u32)WidgetElementId::TreeNodeExpandedArrow].setStyle(styleName);
		break;
	case WidgetType::Popup:
		ctx->theme->elements[(u32)WidgetElementId::PopupBody].setStyle(styleName);
		ctx->theme->elements[(u32)WidgetElementId::PopupBehind].setStyle(styleName);
		break;
	case WidgetType::Dropdown:
		ctx->theme->elements[(u32)WidgetElementId::DropdownBody].setStyle(styleName);
		ctx->theme->elements[(u32)WidgetElementId::DropdownArrow].setStyle(styleName);
		break;
	case WidgetType::List:
		break;
	case WidgetType::Selectable:
		ctx->theme->elements[(u32)WidgetElementId::SelectableBody].setStyle(styleName);
		break;
	case WidgetType::Line:
		ctx->theme->elements[(u32)WidgetElementId::LineBody].setStyle(styleName);
		break;
	case WidgetType::Space:
		break;
	case WidgetType::ScrollView:
		ctx->theme->elements[(u32)WidgetElementId::ScrollViewBody].setStyle(styleName);
		ctx->theme->elements[(u32)WidgetElementId::ScrollViewScrollBarV].setStyle(styleName);
		ctx->theme->elements[(u32)WidgetElementId::ScrollViewScrollThumbV].setStyle(styleName);
		ctx->theme->elements[(u32)WidgetElementId::ScrollViewScrollBarH].setStyle(styleName);
		ctx->theme->elements[(u32)WidgetElementId::ScrollViewScrollThumbH].setStyle(styleName);
		break;
	case WidgetType::MenuBar:
		ctx->theme->elements[(u32)WidgetElementId::MenuBarBody].setStyle(styleName);
		ctx->theme->elements[(u32)WidgetElementId::MenuBarItem].setStyle(styleName);
		break;
	case WidgetType::Menu:
		ctx->theme->elements[(u32)WidgetElementId::MenuBody].setStyle(styleName);
		ctx->theme->elements[(u32)WidgetElementId::MenuItemBody].setStyle(styleName);
		ctx->theme->elements[(u32)WidgetElementId::MenuItemCheckMark].setStyle(styleName);
		ctx->theme->elements[(u32)WidgetElementId::MenuItemNoCheckMark].setStyle(styleName);
		ctx->theme->elements[(u32)WidgetElementId::MenuItemSeparator].setStyle(styleName);
		ctx->theme->elements[(u32)WidgetElementId::MenuItemShortcut].setStyle(styleName);
		ctx->theme->elements[(u32)WidgetElementId::SubMenuItemArrow].setStyle(styleName);
		break;
	case WidgetType::TabGroup:
		ctx->theme->elements[(u32)WidgetElementId::TabGroupBody].setStyle(styleName);
		break;
	case WidgetType::Tab:
		ctx->theme->elements[(u32)WidgetElementId::TabBodyActive].setStyle(styleName);
		ctx->theme->elements[(u32)WidgetElementId::TabBodyInactive].setStyle(styleName);
		break;
	case WidgetType::Viewport:
		break;
	case WidgetType::MsgBox:
		ctx->theme->elements[(u32)WidgetElementId::MessageBoxImageError].setStyle(styleName);
		ctx->theme->elements[(u32)WidgetElementId::MessageBoxImageWarning].setStyle(styleName);
		ctx->theme->elements[(u32)WidgetElementId::MessageBoxImageInfo].setStyle(styleName);
		ctx->theme->elements[(u32)WidgetElementId::MessageBoxImageQuestion].setStyle(styleName);
		break;
	case WidgetType::Box:
		ctx->theme->elements[(u32)WidgetElementId::BoxBody].setStyle(styleName);
		break;
	case WidgetType::ComboSlider:
		ctx->theme->elements[(u32)WidgetElementId::ComboSliderLeftButton].setStyle(styleName);
		ctx->theme->elements[(u32)WidgetElementId::ComboSliderMiddleButton].setStyle(styleName);
		ctx->theme->elements[(u32)WidgetElementId::ComboSliderRightButton].setStyle(styleName);
		ctx->theme->elements[(u32)WidgetElementId::ComboSliderLeftArrow].setStyle(styleName);
		ctx->theme->elements[(u32)WidgetElementId::ComboSliderRightArrow].setStyle(styleName);
		ctx->theme->elements[(u32)WidgetElementId::ComboSliderRangeBar].setStyle(styleName);
		break;
	case WidgetType::CircularSlider:
		ctx->theme->elements[(u32)WidgetElementId::CircularSliderBody].setStyle(styleName);
		ctx->theme->elements[(u32)WidgetElementId::CircularSliderMark].setStyle(styleName);
		ctx->theme->elements[(u32)WidgetElementId::CircularSliderValueDot].setStyle(styleName);
		break;
	case WidgetType::ColorPicker:
		ctx->theme->elements[(u32)WidgetElementId::ColorPickerCheckers].setStyle(styleName);
		ctx->theme->elements[(u32)WidgetElementId::ColorPickerBody].setStyle(styleName);
		ctx->theme->elements[(u32)WidgetElementId::ColorPickerButtonBody].setStyle(styleName);
		break;
	case WidgetType::Table:
		ctx->theme->elements[(u32)WidgetElementId::TableBody].setStyle(styleName);
		ctx->theme->elements[(u32)WidgetElementId::TableHeaderBody].setStyle(styleName);
		ctx->theme->elements[(u32)WidgetElementId::TableHeaderBodyLeft].setStyle(styleName);
		ctx->theme->elements[(u32)WidgetElementId::TableHeaderBodyRight].setStyle(styleName);
		break;
	case WidgetType::Link:
		ctx->theme->elements[(u32)WidgetElementId::LinkBody].setStyle(styleName);
		break;
	case WidgetType::FlowGraph:
		ctx->theme->elements[(u32)WidgetElementId::FlowGraphBody].setStyle(styleName);
		ctx->theme->elements[(u32)WidgetElementId::FlowGraphNodeBody].setStyle(styleName);
		ctx->theme->elements[(u32)WidgetElementId::FlowGraphNodeHeader].setStyle(styleName);
		ctx->theme->elements[(u32)WidgetElementId::FlowGraphInputSlot].setStyle(styleName);
		ctx->theme->elements[(u32)WidgetElementId::FlowGraphOutputSlot].setStyle(styleName);
		break;
	case WidgetType::Plot:
		ctx->theme->elements[(u32)WidgetElementId::PlotBody].setStyle(styleName);
		break;
	case WidgetType::Plot3D:
		ctx->theme->elements[(u32)WidgetElementId::Plot3DBody].setStyle(styleName);
		break;
	case WidgetType::PerfProfiler:
		ctx->theme->elements[(u32)WidgetElementId::PerfProfilerBody].setStyle(styleName);
		break;
	case WidgetType::Toggle:
		ctx->theme->elements[(u32)WidgetElementId::ToggleBody].setStyle(styleName);
		ctx->theme->elements[(u32)WidgetElementId::ToggleKnob].setStyle(styleName);
		break;
	case WidgetType::AnimationEditor:
		ctx->theme->elements[(u32)WidgetElementId::AnimationEditorBody].setStyle(styleName);
		break;
	case WidgetType::Sequencer:
		ctx->theme->elements[(u32)WidgetElementId::SequencerBody].setStyle(styleName);
		break;
	case WidgetType::Markdown:
		ctx->theme->elements[(u32)WidgetElementId::MarkdownBody].setStyle(styleName);
		break;
	}

	if (styleName)
		ctx->widgetCurrentStyle[widgetType] = styleName;
}

void widgetPushStyle(WidgetType widgetType, const char* styleName)
{
	if (ctx->widgetCurrentStyle.find(widgetType) == ctx->widgetCurrentStyle.end())
	{
		ctx->widgetCurrentStyle.insert(std::make_pair(widgetType, "default"));
	}

	ctx->widgetStyleStack.push_back(std::make_pair(widgetType, ctx->widgetCurrentStyle[widgetType]));

	widgetSetStyle(widgetType, styleName);
}

void widgetPopStyle()
{
	HUI_ASSERT(!ctx->widgetStyleStack.empty());

	if (ctx->widgetStyleStack.empty())
		return;

	auto& top = ctx->widgetStyleStack.back();
	widgetSetStyle(top.first, top.second.c_str());
	ctx->widgetStyleStack.pop_back();
}

void widgetSetElementStyle(WidgetElementId widgetElementId, const char* styleName)
{
	HUI_ASSERT(ctx);
	HUI_ASSERT(ctx->theme);
	ctx->theme->elements[(u32)widgetElementId].setStyle(styleName);
}

void widgetSetDefaultStyle(WidgetType widgetType)
{
	widgetSetStyle(widgetType, "default");
}

void widgetSetDefaultElementStyle(WidgetElementId widgetElementId)
{
	widgetSetElementStyle(widgetElementId, "default");
}

void widgetSetUserElementStyle(const char* elementName, const char* styleName)
{
	if (!ctx->theme || !elementName)
		return;

	auto iter = ctx->theme->userElements.find(elementName);

	if (iter != ctx->theme->userElements.end() && iter->second)
		iter->second->setStyle(styleName);
}

void themeBuild(HTheme theme)
{
	HUI_ASSERT(theme);
	if (!theme)
		return;

	Theme* themePtr = (Theme*)theme;
	themePtr->build();
	themePtr->atlasDirty = false;
}

bool themeRebuildAtlas(HTheme theme)
{
	HUI_ASSERT(theme);
	if (!theme)
		return false;

	Theme* themePtr = (Theme*)theme;

	if (!themePtr->atlasDirty)
		return false;

	// Rebuild the atlas
	themePtr->atlas.create(themePtr->atlasSize, themePtr->atlasSize, 5);
	themePtr->addImagesToAtlas();
	themePtr->addFontGlyphsToAtlas();
	themePtr->atlas.pack();

	// Update image rects and uvRects from packed atlas
	for (auto& packedImage : themePtr->atlas.images)
	{
		auto& img = packedImage.second;
		auto iterImages = themePtr->images.find(img.id);

		if (iterImages != themePtr->images.end())
		{
			iterImages->second->rect = img.rect;
			iterImages->second->uvRect = img.uvRect;
			iterImages->second->rotated = img.rotated;
		}
		else
		{
			for (auto& fontVar : themePtr->fonts)
			{
				for (auto& glyphPair : fontVar->font.glyphs)
				{
					auto fontGlyph = glyphPair.second;
					auto fntImage = (Image*)fontGlyph->image;

					if (fntImage)
					{
						if (fntImage->id == img.id)
						{
							fntImage->rect = img.rect;
							fntImage->uvRect = img.uvRect;
							fntImage->rotated = img.rotated;
						}
					}
				}
			}
		}
	}

	themePtr->atlasDirty = false;
	return true;
}

void themeSetWidgetElement(
	HTheme theme,
	WidgetElementId elementId,
	WidgetStateType widgetStateType,
	const WidgetElementInfo& elementInfo,
	const char* styleName)
{
	HUI_ASSERT(theme);
	HUI_ASSERT(styleName);

	if (!theme || !styleName
		|| (u32)elementId >= (u32)WidgetElementId::Count
		|| (u32)widgetStateType >= (u32)WidgetStateType::Count)
		return;

	Theme* themePtr = (Theme*)theme;
	u32 stateIndex = (u32)widgetStateType;

	auto& state = themePtr->elements[(u32)elementId].styles[styleName].states[stateIndex];

	state.border = elementInfo.border;
	state.color = elementInfo.color;
	state.textColor = elementInfo.textColor;
	state.font = (Font*)elementInfo.font;
	state.width = elementInfo.width;
	state.height = elementInfo.height;
	state.image = (Image*)elementInfo.image;
	state.textShadow = elementInfo.textShadow;
}

void themeSetUserWidgetElement(
	HTheme theme,
	const char* userElementName,
	WidgetStateType widgetStateType,
	const WidgetElementInfo& elementInfo,
	const char* styleName)
{
	if (!theme || !userElementName || !styleName
		|| (u32)widgetStateType >= (u32)WidgetStateType::Count)
		return;

	Theme* themePtr = (Theme*)theme;
	u32 stateIndex = (u32)widgetStateType;

	if (themePtr->userElements.find(userElementName) == themePtr->userElements.end())
	{
		themePtr->userElements.insert(std::make_pair(userElementName, new ThemeElement()));
	}

	auto& state = themePtr->userElements[userElementName]->styles[styleName].states[stateIndex];

	state.border = elementInfo.border;
	state.color = elementInfo.color;
	state.textColor = elementInfo.textColor;
	state.font = (Font*)elementInfo.font;
	state.width = elementInfo.width;
	state.height = elementInfo.height;
	state.image = (Image*)elementInfo.image;
	state.textShadow = elementInfo.textShadow;
}

void themeSet(HTheme theme)
{
	HUI_ASSERT(theme);

	if (!theme)
		return;

	ctx->theme = (Theme*)theme;

	// theme fonts are created at their base size, apply the current ui scale
	// again so a newly selected theme matches the scaled widget sizes
	ctx->theme->rescaleFonts(ctx->scale);

	// clear theme element/font pointers in cached widget states since the old theme's
	// elements and fonts may have been reallocated or freed
	ctx->textInput.themeElement = nullptr;
	ctx->textInput.font = nullptr;

	for (auto& [id, state] : ctx->textMultilineInput)
	{
		state.themeElement = nullptr;
		state.font = nullptr;
	}

	for (auto& [id, boxState] : ctx->boxState)
	{
		boxState.themeWidgetElementState = nullptr;
	}
}

HTheme themeGet()
{
	return ctx->theme;
}

ImageData themeGetAtlasImageData()
{
	ImageData img;

	if (!ctx || !ctx->theme)
		return img;

	img.width = ctx->theme->atlas.width;
	img.height = ctx->theme->atlas.height;
	img.pixels = ctx->theme->atlas.atlasImageData.data();

	return img;
}

void themeSetAtlasTexture(HTexture texture)
{
	if (!ctx || !ctx->theme)
		return;

	ctx->theme->texture = texture;
}

HTexture themeGetAtlasTexture()
{
	return ctx && ctx->theme ? ctx->theme->texture : nullptr;
}

void themeDestroy(HTheme theme)
{
	auto iter = std::find(ctx->themes.begin(), ctx->themes.end(), (Theme*)theme);

	if (iter == ctx->themes.end())
		return;

	bool wasActive = ctx->theme == *iter;

	delete *iter;
	ctx->themes.erase(iter);

	// clear theme element/font pointers in cached widget states since the theme elements and fonts are gone
	ctx->textInput.themeElement = nullptr;
	ctx->textInput.font = nullptr;

	for (auto& [id, state] : ctx->textMultilineInput)
	{
		state.themeElement = nullptr;
		state.font = nullptr;
	}

	for (auto& [id, boxState] : ctx->boxState)
	{
		boxState.themeWidgetElementState = nullptr;
	}

	if (!wasActive)
		return;

	ctx->theme = nullptr;
}

void themeGetWidgetElementInfo(WidgetElementId elementId, WidgetStateType state, WidgetElementInfo& outInfo, const char* styleName)
{
	outInfo = {};

	if (!ctx || !ctx->theme || !styleName
		|| (u32)elementId >= (u32)WidgetElementId::Count
		|| (u32)state >= (u32)WidgetStateType::Count)
		return;

	auto& elemState = ctx->theme->elements[(u32)elementId].getStyleState(styleName, state);

	outInfo.border = elemState.border;
	outInfo.color = elemState.color;
	outInfo.font = elemState.font;
	outInfo.textColor = elemState.textColor;
	outInfo.image = elemState.image;
	outInfo.width = elemState.width;
	outInfo.height = elemState.height;
	outInfo.textShadow = elemState.textShadow;
}

void themeGetUserWidgetElementInfo(const char* userElementName, WidgetStateType state, WidgetElementInfo& outInfo, const char* styleName)
{
	outInfo = {};

	if (!ctx || !ctx->theme || !userElementName || !styleName
		|| (u32)state >= (u32)WidgetStateType::Count)
		return;

	auto iter = ctx->theme->userElements.find(userElementName);

	if (iter == ctx->theme->userElements.end() || !iter->second)
		return;

	auto& elemState = iter->second->getStyleState(styleName, state);

	outInfo.border = elemState.border;
	outInfo.color = elemState.color;
	outInfo.font = elemState.font;
	outInfo.textColor = elemState.textColor;
	outInfo.image = elemState.image;
	outInfo.width = elemState.width;
	outInfo.height = elemState.height;
	outInfo.textShadow = elemState.textShadow;
}

void themeSetWidgetElementParameter(HTheme theme, WidgetElementId elementId, const char* styleName, const char* paramName, const char* paramValue)
{
	if (!theme || !styleName || !paramName || !paramValue
		|| (u32)elementId >= (u32)WidgetElementId::Count)
		return;

	auto& style = ((Theme*)theme)->elements[(int)elementId].styles[styleName];
	style.parameters[paramName] = paramValue;
	style.cachedFloatParameters.erase(paramName);
	style.cachedColorParameters.erase(paramName);
}

const char* themeGetWidgetElementParameterString(HTheme theme, WidgetElementId elementId, const char* styleName, const char* paramName, const char* defaultValue)
{
	if (!theme || !styleName || !paramName
		|| (u32)elementId >= (u32)WidgetElementId::Count)
		return defaultValue;

	auto& style = ((Theme*)theme)->elements[(int)elementId].styles[styleName];

	auto iter = style.parameters.find(paramName);

	if (iter == style.parameters.end())
		return defaultValue;

	return iter->second.c_str();
}

f32 themeGetWidgetElementParameterFloat(HTheme theme, WidgetElementId elementId, const char* styleName, const char* paramName, f32 defaultValue)
{
	if (!theme || !styleName || !paramName
		|| (u32)elementId >= (u32)WidgetElementId::Count)
		return defaultValue;

	auto& style = ((Theme*)theme)->elements[(int)elementId].styles[styleName];

	return style.getParameter(paramName, defaultValue);
}

Color themeGetWidgetElementParameterColor(HTheme theme, WidgetElementId elementId, const char* styleName, const char* paramName, const Color& defaultValue)
{
	if (!theme || !styleName || !paramName
		|| (u32)elementId >= (u32)WidgetElementId::Count)
		return defaultValue;

	auto& style = ((Theme*)theme)->elements[(int)elementId].styles[styleName];

	return style.getColorParameter(paramName, defaultValue);
}

void themeSetUserWidgetElementParameter(HTheme theme, const char* userElementName, const char* styleName, const char* paramName, const char* paramValue)
{
	if (!theme || !userElementName || !styleName || !paramName || !paramValue)
		return;

	auto themePtr = ((Theme*)theme);

	if (themePtr->userElements.find(userElementName) == themePtr->userElements.end())
	{
		themePtr->userElements.insert(std::make_pair(userElementName, new ThemeElement()));
	}

	auto& style = themePtr->userElements[userElementName]->styles[styleName];
	style.parameters[paramName] = paramValue;
	style.cachedFloatParameters.erase(paramName);
	style.cachedColorParameters.erase(paramName);
}

const char* themeGetUserWidgetElementParameterString(HTheme theme, const char* userElementName, const char* styleName, const char* paramName, const char* defaultValue)
{
	if (!theme || !userElementName || !styleName || !paramName)
		return defaultValue;

	auto themePtr = (Theme*)theme;
	auto elemIter = themePtr->userElements.find(userElementName);

	if (elemIter == themePtr->userElements.end() || !elemIter->second)
		return defaultValue;

	auto styleIter = elemIter->second->styles.find(styleName);

	if (styleIter == elemIter->second->styles.end())
		return defaultValue;

	auto iter = styleIter->second.parameters.find(paramName);

	if (iter == styleIter->second.parameters.end())
		return defaultValue;

	return iter->second.c_str();
}

f32 themeGetUserWidgetElementParameterFloat(HTheme theme, const char* userElementName, const char* styleName, const char* paramName, f32 defaultValue)
{
	if (!theme || !userElementName || !styleName || !paramName)
		return defaultValue;

	auto themePtr = (Theme*)theme;
	auto elemIter = themePtr->userElements.find(userElementName);

	if (elemIter == themePtr->userElements.end() || !elemIter->second)
		return defaultValue;

	auto styleIter = elemIter->second->styles.find(styleName);

	if (styleIter == elemIter->second->styles.end())
		return defaultValue;

	return styleIter->second.getParameter(paramName, defaultValue);
}

Color themeGetUserWidgetElementParameterColor(HTheme theme, const char* userElementName, const char* styleName, const char* paramName, const Color& defaultValue)
{
	if (!theme || !userElementName || !styleName || !paramName)
		return defaultValue;

	auto themePtr = (Theme*)theme;
	auto elemIter = themePtr->userElements.find(userElementName);

	if (elemIter == themePtr->userElements.end() || !elemIter->second)
		return defaultValue;

	auto styleIter = elemIter->second->styles.find(styleName);

	if (styleIter == elemIter->second->styles.end())
		return defaultValue;

	return styleIter->second.getColorParameter(paramName, defaultValue);
}

HFont themeFontCreate(HTheme theme, const char* name, const char* fontFilename, u32 faceSize)
{
	if (!theme || !name || !fontFilename)
		return nullptr;

	Theme* themePtr = (Theme*)theme;
	auto fnt = (HFont)themePtr->createFont(name, fontFilename, faceSize);

	return fnt;
}

void themeFontDestroy(HTheme theme, HFont font)
{
	if (!theme || !font)
		return;

	Theme* themePtr = (Theme*)theme;

	themePtr->deleteFont((Font*)font);
}

HFont themeFontGetFromTheme(HTheme theme, const char* themeFontName)
{
	if (!theme || !themeFontName)
		return nullptr;

	Theme* themePtr = (Theme*)theme;

	return themePtr->getFont(themeFontName);
}

HFont themeFontGet(const char* themeFontName)
{
	return themeFontGetFromTheme(themeGet(), themeFontName);
}

void fontPrecacheText(HFont font, const char* text)
{
	if (!font || !text || !*text || !ctx->settings.services.utf8To32)
		return;

	Utf32String glyphCodes;

	if (ctx->settings.services.utf8To32(text, glyphCodes))
	{
		Font* fnt = (Font*)font;

		if (fnt->precacheGlyphs(glyphCodes))
		{
			for (auto* theme : ctx->themes)
			{
				if (!theme)
					continue;

				for (auto& fontVar : theme->fonts)
				{
					if (&fontVar->font == fnt)
					{
						theme->atlasDirty = true;
						break;
					}
				}
			}
		}
	}
}

Point fontGetTextSize(HFont font, const char* text)
{
	if (!font || !text)
	{
		return Point();
	}

	auto fntInfo = ((Font*)font)->computeTextSize(text);

	return { fntInfo.width, fntInfo.height };
}

FontMetrics fontGetMetrics(HFont font)
{
	if (!font)
	{
		return FontMetrics();
	}

	return ((Font*)font)->getMetrics();
}

void fontPush(HFont font)
{
	if (!font)
		return;

	ctx->fontStack.push_back(font);
}

void fontPop()
{
	if (!ctx->fontStack.empty())
		ctx->fontStack.pop_back();
}

Font* fontGetCurrent(Font* fallback)
{
	if (!ctx)
		return fallback;

	if (ctx->fontStack.size() > 0)
		return (Font*)ctx->fontStack.back();

	if (fallback)
		return fallback;

	if (ctx && ctx->theme)
	{
		Font* themeFont = (Font*)themeFontGetFromTheme(ctx->theme, "normal");

		if (themeFont)
			return themeFont;

		if (!ctx->theme->fonts.empty())
			return &ctx->theme->fonts[0]->font;
	}

	return nullptr;
}

void layoutBegin(const Rect& rect)
{
	Rect safeRect = rect;

	if (!std::isfinite(safeRect.x))
		safeRect.x = 0.0f;

	if (!std::isfinite(safeRect.y))
		safeRect.y = 0.0f;

	if (!std::isfinite(safeRect.width) || safeRect.width < 0.0f)
		safeRect.width = 0.0f;

	if (!std::isfinite(safeRect.height) || safeRect.height < 0.0f)
		safeRect.height = 0.0f;

	layoutPush();
	Point layoutPadding = paddingGet(PaddingType::Layout);
	layoutPadding.x *= ctx->scale;
	layoutPadding.y *= ctx->scale;

	if (!std::isfinite(layoutPadding.x))
		layoutPadding.x = 0.0f;

	if (!std::isfinite(layoutPadding.y))
		layoutPadding.y = 0.0f;

	auto paddedRect = safeRect.contract(layoutPadding);

	if (paddedRect.width < 0.0f)
		paddedRect.width = 0.0f;

	if (paddedRect.height < 0.0f)
		paddedRect.height = 0.0f;

	ctx->layout.type = LayoutType::Generic;
	ctx->layout.savedPosition = paddedRect.topLeft();
	ctx->layout.width = paddedRect.width;
	ctx->layout.height = paddedRect.height;
	ctx->renderer.pushClipRect(paddedRect);
	ctx->position = { paddedRect.x, paddedRect.y};
	ctx->sameLine.enabled = false;
}

void layoutEnd()
{
	ctx->renderer.popClipRect();
	layoutPop();
	ctx->currentTabIndex = 0;
	ctx->selectedTabIndex = 0;
}

void idPush(const char* id)
{
	ctx->idStack.push_back(genId(id));
}

void idPush(WidgetId id)
{
	ctx->idStack.push_back(genId(id));
}

void idPush(void* id)
{
	ctx->idStack.push_back(genId(id));
}

void idPop()
{
	if (ctx->idStack.empty())
	{
		HUI_LOG("idPop used too many times");
		return;
	}

	ctx->idStack.pop_back();
}

void layoutPush()
{
	ctx->layout.savedSameLine = ctx->sameLine;
	ctx->layout.savedSameLineGroup = ctx->sameLineGroup;
	ctx->layoutStack.push_back(ctx->layout);
	ctx->sameLine = SameLineState();
	ctx->sameLineGroup = SameLineGroupState();
}

void layoutPop()
{
	if (ctx->layoutStack.empty())
	{
		HUI_LOG("popLayout used too many times");
		return;
	}

	ctx->layout = ctx->layoutStack.back();
	ctx->layoutStack.pop_back();

	ctx->sameLine = ctx->layout.savedSameLine;
	ctx->sameLineGroup = ctx->layout.savedSameLineGroup;
}

f32 layoutGetRemainingHeight()
{
	f32 remainingHeight = ctx->layout.height - (ctx->position.y - ctx->layout.savedPosition.y);

	return remainingHeight > 0 ? remainingHeight : 0;
}

f32 layoutGetRemainingWidth()
{
	f32 remainingWidth = ctx->layout.width - (ctx->position.x - ctx->layout.savedPosition.x);

	return remainingWidth > 0 ? remainingWidth : 0;
}


Point layoutGetSize()
{
	Point pt;

	pt.x = ctx->layout.width;
	pt.y = ctx->layout.height;

	return pt;
}

void layerIndexIncrement()
{
	ctx->layerIndex++;

	if (ctx->maxLayerIndex < ctx->layerIndex)
	{
		ctx->maxLayerIndex = ctx->layerIndex;
	}
}

bool layerIsActive()
{
	return ctx->isActiveLayer();
}

u32 layerIndexDecrement()
{
	ctx->layerIndex--;

	return ctx->layerIndex;
}

void layerDecrementWindowMaxLayerIndex()
{
	ctx->maxLayerIndex--;

	if (ctx->maxLayerIndex == ~0)
	{
		ctx->maxLayerIndex = 0;
	}
}

void paddingPush(PaddingType type, const Point& newPadding)
{
	ctx->paddingStack[(i32)type].push_back(ctx->padding[(i32)type]);
	ctx->padding[(i32)type] = newPadding;
}

void widgetPaddingPush(const Point& newPadding)
{
	paddingPush(PaddingType::Widget, newPadding);
}

void paddingPop(PaddingType type)
{
	if (!ctx->paddingStack[(i32)type].empty())
	{
		ctx->padding[(i32)type] = ctx->paddingStack[(i32)type].back();
		ctx->paddingStack[(i32)type].pop_back();
	}
}

void widgetPaddingPop()
{
	paddingPop(PaddingType::Widget);
}

const Point& paddingGet(PaddingType type)
{
	return ctx->padding[(i32)type];
}

const Point& widgetGetPadding()
{
	return ctx->padding[(i32)PaddingType::Widget];
}

void spacingPush(f32 newSpacing)
{
	ctx->spacingStack.push_back(ctx->spacing);
	ctx->spacing = newSpacing;
}

void spacingPop()
{
	if (!ctx->spacingStack.empty())
	{
		ctx->spacing = ctx->spacingStack.back();
		ctx->spacingStack.pop_back();
	}
}

f32 spacingGet()
{
	return ctx->spacing;
}

f32 lineGetHeight()
{
	if (ctx->settings.lineHeight > 0.0f)
		return ctx->settings.lineHeight;

	// fall back to the theme's default text line height when the global override is disabled
	auto& bodyElem = ctx->theme->getElement(WidgetElementId::LabelBody);
	f32 bodyHeight = bodyElem.normalState().height;
	Font* font = bodyElem.normalState().font;

	if (font)
		bodyHeight = std::max(bodyHeight, font->getMetrics().height / ctx->scale);

	return bodyHeight + ctx->padding[(i32)PaddingType::Widget].y * 2.0f;
}

f32 sameLineSpacingGet()
{
	return ctx->sameLine.spacing;
}

void scaleSet(f32 scale)
{
	if (!std::isfinite(scale) || scale <= 0.0f)
		return;

	ctx->scale = scale;

	if (ctx->theme)
	{
		ctx->theme->rescaleFonts(scale);
	}
}

f32 scaleGet()
{
	return ctx->scale;
}

void tintPush(const Color& color, TintColorType type, TintColorOpType opType)
{
	ctx->tintStack.push_back(ctx->tint);

	switch (type)
	{
	case hui::TintColorType::Body:
	case hui::TintColorType::Text:
		ctx->tint.color[(i32)type] = color;
		ctx->tint.op[(i32)type] = opType;
		break;
	case hui::TintColorType::All:
		for (i32 i = 0; i < (i32)TintColorType::Count; i++)
		{
			ctx->tint.color[i] = color;
			ctx->tint.op[i] = opType;
		}
		break;
	default:
		break;
	}
}

void tintPop()
{
	if (!ctx->tintStack.empty())
	{
		ctx->tint = ctx->tintStack.back();
		ctx->tintStack.pop_back();
	}
}

Color tintApply(const Color& originalColor, TintColorType type)
{
	Color tintedColor;

	if (ctx->tint.op[(i32)type] == TintColorOpType::Multiply)
	{
		tintedColor = originalColor * ctx->tint.color[(i32)type];
	}
	else
	if (ctx->tint.op[(i32)type] == TintColorOpType::Add)
	{
		tintedColor = originalColor + ctx->tint.color[(i32)type];
	}
	else
	if (ctx->tint.op[(i32)type] == TintColorOpType::Subtract)
	{
		tintedColor = originalColor - ctx->tint.color[(i32)type];
	}
	else
	if (ctx->tint.op[(i32)type] == TintColorOpType::Replace)
	{
		tintedColor = ctx->tint.color[(i32)type];
	}
	else
	{
		tintedColor = originalColor;
	}

	return tintedColor;
}

bool widgetIsHovered()
{
	return ctx->widget.hovered;
}

bool widgetIsFocused()
{
	return ctx->widget.focused;
}

bool widgetIsPressed()
{
	return ctx->widget.pressed;
}

bool widgetIsClicked()
{
	return ctx->widget.clicked;
}

bool widgetIsVisible()
{
	return ctx->widget.visible;
}

bool widgetIsChangeEnded()
{
	return ctx->widget.changeEnded;
}

WidgetId widgetGetId()
{
	return ctx->id;
}

Point mouseGetPosition()
{
	return ctx->mousePosition;
}

void mouseSetPosition(const Point& pos)
{
	ctx->settings.services.setAbsoluteMousePosition(pos);
}

Point widgetGetPosition()
{
	return ctx->position;
}

void widgetSetPosition(const Point& position)
{
	ctx->position = position;
}

void widgetPushPosition()
{
	ctx->positionStack.push_back(ctx->position);
}

void widgetPopPosition()
{
	if (!ctx->positionStack.empty())
	{
		ctx->position = ctx->positionStack.back();
		ctx->positionStack.pop_back();
	}
}

Rect widgetGetRect()
{
	return ctx->widget.rect;
}

bool dragDropWantsTo()
{
	if (ctx->event.type == InputEvent::Type::MouseDown
		&& !ctx->dragDrop.draggingIntent
		&& !ctx->dragDrop.dragging
		&& ctx->widget.hovered)
	{
		ctx->dragDrop.draggingIntent = true;
		ctx->dragDrop.lastMousePos = ctx->mousePosition;
		ctx->dragDrop.id = ctx->id;
	}

	const u32 dragStartPixelDistance = 4;

	if (ctx->dragDrop.draggingIntent
		&& !ctx->dragDrop.dragging
		&& ctx->id == ctx->dragDrop.id
		&& ctx->dragDrop.lastMousePos.getDistance(ctx->mousePosition) >= dragStartPixelDistance)
	{
		ctx->dragDrop.dragging = true;
		return true;
	}

	if (ctx->event.type == InputEvent::Type::MouseUp
		&& (ctx->dragDrop.draggingIntent ||
			ctx->dragDrop.dragging))
	{
		ctx->dragDrop.draggingIntent = false;
		ctx->dragDrop.dragging = false;
		mouseCursorSetType(MouseCursorType::Arrow);
	}

	return false;
}

void dragDropSetMouseCursor(HMouseCursor dropAllowedCursor)
{
	ctx->dragDrop.dropAllowedCursor = dropAllowedCursor;
}

void dragDropBegin(u32 dragObjectType, void* dragObject)
{
	ctx->dragDrop.dragObject = dragObject;
	ctx->dragDrop.dragObjectType = dragObjectType;
	ctx->dragDrop.begunDragging = true;
	ctx->widget.captureId = 0;
}

void dragDropEnd()
{
	ctx->dragDrop.dragging = false;
	ctx->dragDrop.begunDragging = false;
	ctx->dragDrop.draggingIntent = false;
	ctx->dragDrop.allowDrop = false;
	ctx->dragDrop.dragObject = nullptr;
	ctx->dragDrop.dragObjectType = 0;
	ctx->dragDrop.dropAllowedCursor = 0;
}

void dragDropAllow()
{
	ctx->dragDrop.allowDrop = true;

	if (ctx->dragDrop.begunDragging && ctx->widget.hovered)
	{
		ctx->dragDrop.foundDropTarget = true;
	}
}

void dragDropDisallow()
{
	ctx->dragDrop.allowDrop = false;
}

bool dragDropDroppedOnWidget()
{
	if (ctx->currentWindow
		&& ctx->currentWindow->dockNode
		&& ctx->dragDrop.begunDragging
		&& ctx->hoveringThisWindow
		&& ctx->settings.services.getFocusedWindow() != ctx->currentWindow->dockNode->nativeWindow)
	{
		//TODO: should it raise it or not ?
		ctx->settings.services.raiseWindow(ctx->currentWindow->dockNode->nativeWindow);
	}

	if (ctx->dragDrop.begunDragging
		&& ctx->widget.hovered
		&& ctx->event.type == InputEvent::Type::MouseUp
		&& ctx->dragDrop.allowDrop)
	{
		return true;
	}

	return false;
}

void* dragDropGetObject()
{
	return ctx->dragDrop.dragObject;
}

u32 dragDropGetObjectType()
{
	return ctx->dragDrop.dragObjectType;
}

static Color colorFromTextStr(std::string colorText)
{
	if (colorText == "white") { return Color::white; }
	if (colorText == "black") { return Color::black; }
	if (colorText == "red") { return Color::red; }
	if (colorText == "darkRed") { return Color::darkRed; }
	if (colorText == "veryDarkRed") { return Color::veryDarkRed; }
	if (colorText == "green") { return Color::green; }
	if (colorText == "darkGreen") { return Color::darkGreen; }
	if (colorText == "veryDarkGreen") { return Color::veryDarkGreen; }
	if (colorText == "blue") { return Color::blue; }
	if (colorText == "darkBlue") { return Color::darkBlue; }
	if (colorText == "veryDarkBlue") { return Color::veryDarkBlue; }
	if (colorText == "yellow") { return Color::yellow; }
	if (colorText == "darkYellow") { return Color::darkYellow; }
	if (colorText == "veryDarkYellow") { return Color::veryDarkYellow; }
	if (colorText == "magenta") { return Color::magenta; }
	if (colorText == "cyan") { return Color::cyan; }
	if (colorText == "darkCyan") { return Color::darkCyan; }
	if (colorText == "veryDarkCyan") { return Color::veryDarkCyan; }
	if (colorText == "orange") { return Color::orange; }
	if (colorText == "darkOrange") { return Color::darkOrange; }
	if (colorText == "lightGray") { return Color::lightGray; }
	if (colorText == "gray") { return Color::gray; }
	if (colorText == "darkGray") { return Color::darkGray; }
	if (colorText == "sky") { return Color::sky; }
	if (colorText == "transparent") { return Color::transparent; }

	int r = 255, g = 255, b = 255, a = 255;
	int parsed = 0;

#ifdef _WINDOWS
	parsed = sscanf_s(colorText.c_str(), "%d %d %d %d", &r, &g, &b, &a);
#else
	parsed = sscanf(colorText.c_str(), "%d %d %d %d", &r, &g, &b, &a);
#endif

	if (parsed != 4)
		return Color::white;

	r = std::clamp(r, 0, 255);
	g = std::clamp(g, 0, 255);
	b = std::clamp(b, 0, 255);
	a = std::clamp(a, 0, 255);

	return Color((f32)r / 255.0f, (f32)g / 255.0f, (f32)b / 255.0f, (f32)a / 255.0f);
}

Color colorFromText(const char* colorText)
{
	if (!colorText)
		return Color::white;

	return colorFromTextStr(std::string(colorText));
}

static u8 hexByte(const char* p)
{
	auto hex = [](char c) -> u8
		{
			if (c >= '0' && c <= '9') return c - '0';
			if (c >= 'a' && c <= 'f') return c - 'a' + 10;
			if (c >= 'A' && c <= 'F') return c - 'A' + 10;
			return 0;
		};

	return (hex(p[0]) << 4) | hex(p[1]);
}

Color colorFromHex(const char* hexText)
{
	Color out{ 1.f, 1.f, 1.f, 1.f };

	if (!hexText)
		return out;

	// skip optional '#'
	if (hexText[0] == '#')
		hexText++;

	size_t len = std::strlen(hexText);

	if (len != 6 && len != 8)
		return out;

	for (size_t i = 0; i < len; i++)
	{
		char c = hexText[i];

		if (!((c >= '0' && c <= '9') || (c >= 'a' && c <= 'f') || (c >= 'A' && c <= 'F')))
			return out;
	}

	char buf[9] = {};
	memcpy(buf, hexText, len);

	if (len == 6)
	{
		buf[6] = 'F';
		buf[7] = 'F';
	}

	hexText = buf;
	len = 8;

	u8 r = hexByte(hexText + 0);
	u8 g = hexByte(hexText + 2);
	u8 b = hexByte(hexText + 4);
	u8 a = hexByte(hexText + 6);

	out.r = r / 255.0f;
	out.g = g / 255.0f;
	out.b = b / 255.0f;
	out.a = a / 255.0f;

	return out;
}

u32 colorIntFromHex(const char* hexText)
{
	return colorFromHex(hexText).getRgba();
}

std::string colorToHex(const Color& color)
{
	auto clampToByte = [](float v) -> u8
		{
			if (!(v > 0.0f))
				return 0;

			if (v >= 1.0f)
				return 255;

			return static_cast<u8>(v * 255.0f + 0.5f);
		};

	u8 r = clampToByte(color.r);
	u8 g = clampToByte(color.g);
	u8 b = clampToByte(color.b);
	u8 a = clampToByte(color.a);

	char buf[9];

	std::snprintf(buf, sizeof(buf), "%02X%02X%02X%02X", r, g, b, a);

	return std::string(buf);
}

std::string colorIntToHex(const u32 color)
{
	return colorToHex(Color(color));
}

Color colorHsvToRgb(const Color& hsv)
{
	f32 h = hsv.r;
	f32 s = hsv.g;
	f32 v = hsv.b;
	f32 r = 0;
	f32 g = 0;
	f32 b = 0;

	if (!std::isfinite(h))
		h = 0.0f;

	if (!std::isfinite(s))
		s = 0.0f;

	if (!std::isfinite(v))
		v = 0.0f;

	if (s <= 0.0f)
	{
		// gray
		r = g = b = v;
		return Color(r, g, b, hsv.a);
	}

	h = std::fmod(h, 1.0f);
	if (h < 0.0f)
		h += 1.0f;

	h *= 6.0f;
	i32 i = (int)std::floor(h);
	f32 f = h - i;

	f32 p = v * (1.0f - s);
	f32 q = v * (1.0f - s * f);
	f32 t = v * (1.0f - s * (1.0f - f));

	switch (i)
	{
	case 0: r = v; g = t; b = p; break;
	case 1: r = q; g = v; b = p; break;
	case 2: r = p; g = v; b = t; break;
	case 3: r = p; g = q; b = v; break;
	case 4: r = t; g = p; b = v; break;
	default: r = v; g = p; b = q; break;
	}

	return Color(r, g, b, hsv.a);
}

Color colorRgbToHsv(const Color& rgb)
{
	f32 r = rgb.r, g = rgb.g, b = rgb.b;
	f32 h = 0, s = 0, v = 0;

	f32 max = std::max(r, std::max(g, b));
	f32 min = std::min(r, std::min(g, b));
	f32 delta = max - min;

	v = max;

	if (max <= 0.0f)
	{
		// black
		s = 0.0f;
		h = 0.0f;

		return Color(h, s, v, rgb.a);
	}

	s = delta / max;

	if (delta <= 0.0f)
	{
		// gray
		h = 0.0f;
		return Color(h, s, v, rgb.a);
	}

	if (max == r)
		h = (g - b) / delta;
	else if (max == g)
		h = 2.0f + (b - r) / delta;
	else
		h = 4.0f + (r - g) / delta;

	h /= 6.0f;

	if (h < 0.0f)
		h += 1.0f;

	return Color(h, s, v, rgb.a);
}

Color colorHueToRgb(f32 h, f32 alpha)
{
	h = std::fmod(h, 1.0f);
	if (h < 0.0f) h += 1.0f;

	f32 r, g, b;

	f32 i = std::floor(h * 6.0f);
	f32 f = h * 6.0f - i;

	f32 q = 1.0f - f;
	f32 t = f;

	switch (i32(i) % 6)
	{
	case 0: r = 1; g = t; b = 0; break;
	case 1: r = q; g = 1; b = 0; break;
	case 2: r = 0; g = 1; b = t; break;
	case 3: r = 0; g = q; b = 1; break;
	case 4: r = t; g = 0; b = 1; break;
	default:r = 1; g = 0; b = q; break;
	}

	return { r, g, b, alpha };
}

void sameLineGroupBegin(u32 widgetCount)
{
	if (widgetCount == 0)
		return;

	ctx->sameLineGroup.active = true;
	ctx->sameLineGroup.widgetCount = widgetCount;
	ctx->sameLineGroup.currentWidget = 0;

	// calculate equal width for each widget, accounting for spacing between them
	f32 totalSpacingPx = ctx->sameLine.spacing * ctx->scale * (f32)(widgetCount - 1);

	ctx->sameLineGroup.widgetWidth = (ctx->layout.width - totalSpacingPx) / (f32)widgetCount / ctx->scale;

	// set nextSpacing to control the spacing after the first widget
	ctx->sameLine.nextSpacing = ctx->sameLine.spacing;

	// set width for first widget using the proper API
	widgetSetNextWidth(ctx->sameLineGroup.widgetWidth);
}

void sameLineGroupNext()
{
	if (!ctx->sameLineGroup.active)
		return;

	ctx->sameLineGroup.currentWidget++;

	if (ctx->sameLineGroup.currentWidget >= ctx->sameLineGroup.widgetCount)
		return;

	// sameLine() will set nextSpacing automatically
	sameLine();

	// set width for next widget using the proper API
	widgetSetNextWidth(ctx->sameLineGroup.widgetWidth);
}

void sameLineGroupEnd()
{
	if (!ctx->sameLineGroup.active)
		return;

	// disable sameLine
	ctx->sameLine.enabled = false;

	// reset state
	ctx->sameLineGroup.active = false;
	ctx->sameLineGroup.widgetCount = 0;
	ctx->sameLineGroup.currentWidget = 0;
}

}
