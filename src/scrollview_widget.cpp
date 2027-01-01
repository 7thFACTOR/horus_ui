#include <iostream>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>
#include "context.h"
#include "theme.h"
#include "util.h"
#include "font.h" // for metric fallback when computing default

namespace hui
{
static constexpr f32 SCROLL_SNAP_EPS = 0.5f; // pixels

static void updateScrollMax(
    ScrollbarState& state,
    f32 contentSize,
    f32 viewSize)
{
    state.scrollMax = (contentSize > viewSize)
        ? (contentSize - viewSize)
        : 0.0f;

    state.scrollOffset = std::clamp(
        state.scrollOffset, 0.0f, state.scrollMax);
}

static f32 computeHandleSize(
    f32 scrollBarSize,
    f32 contentSize,
    f32 viewSize,
    f32 minHandleSize)
{
    if (contentSize <= viewSize)
        return scrollBarSize;

    f32 size = scrollBarSize * (viewSize / contentSize);
    if (size < minHandleSize)
        size = minHandleSize;

    return size;
}

static f32 computeHandleOffset(
    const ScrollbarState& state,
    f32 scrollBarSize,
    f32 handleSize)
{
	if (state.scrollMax <= 0.0f)
		return 0.0f;

	if (state.scrollOffset <= 0.0f)
		return 0.0f;

	if (state.scrollOffset >= state.scrollMax)
		return scrollBarSize - handleSize;

	f32 slack = scrollBarSize - handleSize;
	if (slack <= 0.0f)
		return 0.0f;

	return (state.scrollOffset / state.scrollMax) * slack;
}

static void applyPageScroll(
    ScrollbarState& state,
    f32 viewSize,
    f32 pageSizeNormalized, // 0..1
    f32 direction) // -1 or +1
{
    if (state.scrollMax <= 0.0f)
        return;

    pageSizeNormalized = std::clamp(pageSizeNormalized, 0.0f, 1.0f);
    direction = (direction < 0.0f) ? -1.0f : 1.0f;

    f32 pageStep = viewSize * pageSizeNormalized;
    state.scrollOffset += pageStep * direction;
    state.scrollOffset = std::clamp(
        state.scrollOffset, 0.0f, state.scrollMax);
}

static bool snapToItem(
    ScrollbarState& state,
    const ScrollToItemBounds& item,
    f32 contentSize,
    f32 viewSize,
	ScrollToItemSnapMode mode)
{
    updateScrollMax(state, contentSize, viewSize);

    if (state.scrollMax <= 0.0f)
    {
        state.scrollOffset = 0.0f;
        return true;
    }

    f32 targetScroll = state.scrollOffset;

    switch (mode)
    {
        case ScrollToItemSnapMode::Minimal:
        {
            if (item.min < state.scrollOffset)
                targetScroll = item.min;
            else if (item.max > state.scrollOffset + viewSize)
                targetScroll = item.max - viewSize;
            break;
        }

        case ScrollToItemSnapMode::AlignStart:
            targetScroll = item.min;
            break;

        case ScrollToItemSnapMode::AlignCenter:
        {
            f32 itemCenter = (item.min + item.max) * 0.5f;
            targetScroll = itemCenter - viewSize * 0.5f;
            break;
        }

        case ScrollToItemSnapMode::AlignEnd:
            targetScroll = item.max - viewSize;
            break;
    }

    state.scrollOffset = std::clamp(
        targetScroll, 0.0f, state.scrollMax);
    return true;
}

static void applyHandleDrag(
	ScrollbarState& state,
	f32 scrollBarStart,   // screen space start of scrollbar
	f32 scrollBarSize,
	f32 handleSize,
	f32 mousePos,         // current mouse position (same axis)
	f32 grabOffset)       // mousePos handleStart at mouse-down
{
	if (state.scrollMax <= 0.0f)
		return;

	f32 slack = scrollBarSize - handleSize;
	if (slack <= 0.0f)
		return;

	f32 handleOffset =
		(mousePos - scrollBarStart) - grabOffset;

	handleOffset = std::clamp(handleOffset, 0.0f, slack);

	f32 handleRatio = handleOffset / slack;
	state.scrollOffset = handleRatio * state.scrollMax;

	if (handleOffset <= 0.0f)
		state.scrollOffset = 0.0f;
	else if (handleOffset >= slack)
		state.scrollOffset = state.scrollMax;
}

void scrollViewBegin(const char* id, f32 size, f32 scrollPos)
{
	scrollViewBegin(id, size, { 0, scrollPos }, 0, ScrollViewFlags::None);
}

void scrollViewBegin(const char* id, f32 size, f32 scrollPos, f32 virtualHeight)
{
	scrollViewBegin(id, size, { 0, scrollPos }, { 0, virtualHeight }, ScrollViewFlags::None);
}

void scrollViewBegin(const char* id, f32 size, f32 scrollPos, f32 virtualHeight, ScrollViewFlags flags)
{
	scrollViewBegin(id, size, { 0, scrollPos }, { 0, virtualHeight }, flags);
}

// main implementation with all parameters
void scrollViewBegin(const char* id, f32 height, Point scrollOffset, Point virtualSize, ScrollViewFlags flags)
{
	if (!std::isfinite(scrollOffset.x))
		scrollOffset.x = 0.0f;

	if (!std::isfinite(scrollOffset.y))
		scrollOffset.y = 0.0f;

	if (!std::isfinite(virtualSize.x))
		virtualSize.x = 0.0f;

	if (!std::isfinite(virtualSize.y))
		virtualSize.y = 0.0f;

	auto& scrollViewElemState = ctx->theme->getElement(WidgetElementId::ScrollViewBody).normalState();
	auto& scrollViewScrollThumbElemStateV = ctx->theme->getElement(WidgetElementId::ScrollViewScrollThumbV).normalState();
	auto& scrollViewScrollBarElemStateV = ctx->theme->getElement(WidgetElementId::ScrollViewScrollBarV).normalState();
	
	widgetPushDisabled(widgetGetDisabled());

	ctx->id = genId(id);

	bool heightFromNext = false;

	if (ctx->widget.hasNextHeight)
	{
		height = ctx->widget.nextHeight * ctx->scale;
		ctx->widget.hasNextHeight = false;
		ctx->widget.nextHeight = 0.0f;
		heightFromNext = true;
	}

	if (!std::isfinite(height))
		height = 0.0f;

	bool autoHeight = !heightFromNext && height <= 0.0f;

	if (autoHeight)
	{
		// use remaining height in layout
		height = layoutGetRemainingHeight();

		if (height <= 0)
		{
			// fallback to a reasonable default if no space available
			height = 10.0f;
		}
	}

	// layoutGetRemainingHeight already returns physical pixels
	if (ctx->settings.scaleScrollViewHeight && !autoHeight && !heightFromNext)
		height *= ctx->scale;

	auto& scrollViewState = ctx->scrollViewState[ctx->id];
	scrollViewState.height = height;
	scrollViewState.disabled = widgetGetDisabled();

	scrollViewState.virtualSize = virtualSize;

	scrollViewState.id = ctx->id;
	scrollViewState.flags = flags;

	Point padding = paddingGet(PaddingType::ScrollView);
	padding.x *= ctx->scale;
	padding.y *= ctx->scale;
	const auto border = (has(flags, ScrollViewFlags::NoBorder) ? 0 : (f32)scrollViewElemState.border * ctx->scale);
	auto internalPadding = border + (has(flags, ScrollViewFlags::NoPadding) ? 0 : padding.x);

	// respect widgetSetNextWidth / widgetSetNextCustomWidth like addWidget does
	f32 scrollViewWidth;
	if (ctx->widget.hasNextWidth)
		scrollViewWidth = ctx->widget.nextWidth > 1.0f
			? ctx->widget.nextWidth * ctx->scale
			: ctx->widget.nextWidth * ctx->layout.width;
	else if (ctx->widget.hasCustomWidth)
		scrollViewWidth = ctx->widget.customWidth * ctx->scale;
	else
		scrollViewWidth = ctx->layout.width;

	// consume the one-shot width flags so children and the final layout advance do not reuse them
	ctx->widget.hasNextWidth = false;
	ctx->widget.nextWidth = 0.0f;
	ctx->widget.hasCustomWidth = false;
	ctx->widget.customWidth = 0.0f;

	Rect rect =
	{
		ctx->position.x,
		ctx->position.y,
		scrollViewWidth,
		height
	};

	scrollViewState.rect = rect;

	Rect clipRect = rect;

	clipRect.x += internalPadding;
	clipRect.width -= internalPadding * 2.0f;
	clipRect.y += border;
	clipRect.height -= border * 2.0f;

	auto& scrollViewScrollBarElemStateH = ctx->theme->getElement(WidgetElementId::ScrollViewScrollBarH).normalState();
	f32 hBarHeight = scrollViewScrollBarElemStateH.height * ctx->scale;
	f32 fullHeight = clipRect.height;
	f32 vBarWidth = scrollViewScrollBarElemStateV.width * ctx->scale;

	// use the same inner available width and vertical-scrollbar reservation as scrollViewEnd
	bool reserveVBar = scrollViewState.vertical.wasVisible;
	f32 availableWidth = clipRect.width;

	if (reserveVBar)
		availableWidth -= vBarWidth;

	availableWidth = std::max(availableWidth, 0.0f);

	bool willHaveHBar = !has(flags, ScrollViewFlags::NoHorizontalScroll)
		&& (scrollViewState.horizontal.wasVisible
			|| (virtualSize.x > 0 && virtualSize.x > availableWidth));

	f32 availableHeight = fullHeight - (willHaveHBar ? hBarHeight + padding.y : 0.0f);

	if (!reserveVBar && virtualSize.y > 0 && virtualSize.y > availableHeight)
	{
		reserveVBar = true;
		availableWidth = std::max(clipRect.width - vBarWidth, 0.0f);
		willHaveHBar = !has(flags, ScrollViewFlags::NoHorizontalScroll)
			&& (scrollViewState.horizontal.wasVisible
				|| (virtualSize.x > 0 && virtualSize.x > availableWidth));
	}

	if (reserveVBar)
	{
		clipRect.width -= vBarWidth;
	}

	if (clipRect.width < 0.0f)
		clipRect.width = 0.0f;

	if (willHaveHBar)
	{
		clipRect.height -= scrollViewScrollBarElemStateH.height * ctx->scale + padding.y;
	}

	if (!has(flags, ScrollViewFlags::NoBorder))
	{
		ctx->renderer.cmdSetColor(scrollViewElemState.color);
		ctx->renderer.cmdDrawImageBordered(scrollViewElemState.image, scrollViewElemState.border, rect, ctx->scale);
	}

	// do not blindly overwrite the authoritative scrollbar state with the caller-provided
	// scrollOffset while this scrollview may be actively dragged. Use the authoritative
	// per-axis state when dragging; otherwise accept the incoming offset.
	bool draggingThisBegin = (ctx->dragScrollViewHandleWidgetId == scrollViewState.id)
		|| scrollViewState.vertical.draggingThumb
		|| scrollViewState.horizontal.draggingThumb;

	if (!draggingThisBegin)
	{
		// accept caller offset when not dragging (will be clamped/finalized in scrollViewEnd).
		scrollViewState.scrollOffset = scrollOffset;
	}

	// use authoritative per-axis offset for layout positioning in this frame.
	Point useOffset = scrollViewState.scrollOffset;

	if (!draggingThisBegin)
	{
		// clamp only the offset used for drawing to the last known max so content is never drawn
		// off-screen (e.g. when the caller passes a large "scroll to end" sentinel, which would also
		// lose f32 precision once added to the pen position). the raw requested offset is kept in
		// scrollViewState.scrollOffset and clamped against the freshly measured size in scrollViewEnd.
		useOffset.x = std::min(useOffset.x, scrollViewState.horizontal.scrollMax);
		useOffset.y = std::min(useOffset.y, scrollViewState.vertical.scrollMax);
	}

	scrollViewState.appliedScrollOffset = useOffset;

	ctx->maxContentWidthStack.push_back(ctx->maxContentWidth);
	ctx->maxContentWidth = 0.0f;

	ctx->renderer.pushClipRect(clipRect);
	widgetPushPosition();
	ctx->position = { clipRect.x, clipRect.y };
	ctx->position -= useOffset;

	layoutPush();
	ctx->layout = LayoutState(LayoutType::ScrollView);
	ctx->layout.savedPosition = ctx->position;
	ctx->layout.id = ctx->id;
	ctx->layout.width = clipRect.width;
	ctx->layout.height = clipRect.height;
}

Point scrollViewEnd()
{
	ctx->id = ctx->layout.id;

	auto prevPenPos = ctx->layout.savedPosition;
	auto clipRect = ctx->renderer.getClipRect();

	ctx->renderer.popClipRect();

	auto& scrollViewState = ctx->scrollViewState[ctx->id];
	const auto& fullRect = scrollViewState.rect;
	auto& scrollViewElemState = ctx->theme->getElement(WidgetElementId::ScrollViewBody).normalState();
	auto scrollOffset = scrollViewState.scrollOffset;
	f32 height = scrollViewState.height;
	Point padding = paddingGet(PaddingType::ScrollView);
	padding.x *= ctx->scale;
	padding.y *= ctx->scale;
	const auto border = (has(scrollViewState.flags, ScrollViewFlags::NoBorder) ? 0 : (f32)scrollViewElemState.border * ctx->scale);

	// make the rect for the scrollbars, without the UI element border
	auto rectNoBorders = has(scrollViewState.flags, ScrollViewFlags::NoBorder)
		? fullRect
		: fullRect.contract(border);
	auto scrollViewScrollBarElemStateH = ctx->theme->getElement(WidgetElementId::ScrollViewScrollBarH).normalState();
	auto& scrollViewScrollBarElemStateV = ctx->theme->getElement(WidgetElementId::ScrollViewScrollBarV).normalState();

	bool releaseMouseDrag = ctx->event.type == InputEvent::Type::MouseUp
		&& ctx->event.mouse.button == MouseButton::Left;

	if (ctx->dragScrollViewHandleWidgetId == scrollViewState.id
		&& (scrollViewState.disabled
			|| !ctx->isActiveLayer()
			|| ctx->event.type == InputEvent::Type::WindowLostFocus
			|| releaseMouseDrag))
	{
		bool wasDragging = scrollViewState.vertical.draggingThumb || scrollViewState.horizontal.draggingThumb;

		scrollViewState.vertical.draggingThumb = false;
		scrollViewState.horizontal.draggingThumb = false;
		ctx->dragScrollViewHandleWidgetId = 0;

		if (ctx->widget.captureId == 0 || ctx->widget.captureId == scrollViewState.id)
		{
			ctx->widget.captureId = 0;
			windowReleaseCapture();
		}

		if (releaseMouseDrag && wasDragging && !scrollViewState.disabled && ctx->isActiveLayer())
		{
			auto& v = scrollViewState.vertical;

			if (v.scrollMax > 0.0f && (v.scrollMax - v.scrollOffset) <= SCROLL_SNAP_EPS)
				v.scrollOffset = v.scrollMax;

			scrollOffset.x = scrollViewState.horizontal.scrollOffset;
			scrollOffset.y = scrollViewState.vertical.scrollOffset;
			scrollViewState.scrollOffset = scrollOffset;
		}
	}

	f32 scrollContentH = ctx->maxContentWidth - prevPenPos.x;

	if (scrollViewState.virtualSize.x > scrollContentH)
		scrollContentH = scrollViewState.virtualSize.x;

	// restore previous max content X
	ctx->maxContentWidth = ctx->maxContentWidthStack.back();
	ctx->maxContentWidthStack.pop_back();

	// compute measured content height early so it can be used for layout/availability checks
	// the border is already excluded from the available area, only the bottom padding is kept
	f32 scrollContentSizeV = ctx->position.y - prevPenPos.y + padding.y;
	// authoritative clamp size: use the larger of measured and virtualSize (virtual list may set this)
	f32 contentSizeForClamp = std::max(scrollContentSizeV, scrollViewState.virtualSize.y);

	// debug: log measured vs authoritative content size
	/*std::printf("[DBG] scrollContentSizeV=%.3f virtualSize.y=%.3f contentSizeForClamp=%.3f\n",
		scrollContentSizeV, scrollViewState.virtualSize.y, contentSizeForClamp);*/

	f32 availableWidth = rectNoBorders.width - padding.x * 2.0f;

	if (contentSizeForClamp > rectNoBorders.height)
	{
		availableWidth -= scrollViewScrollBarElemStateV.width * ctx->scale;
	}

	bool hasHorizontalScrollbar =
		!has(scrollViewState.flags, ScrollViewFlags::NoHorizontalScroll)
		&& ((scrollViewState.virtualSize.x > 0 && scrollViewState.virtualSize.x > availableWidth) || scrollContentH > availableWidth);

	f32 scrollAreaV = rectNoBorders.height;

	if (hasHorizontalScrollbar)
	{
		scrollAreaV -= scrollViewScrollBarElemStateH.height * ctx->scale;
	}

	bool hasVerticalScrollbar = contentSizeForClamp > scrollAreaV;
	scrollViewState.vertical.wasVisible = hasVerticalScrollbar;
	scrollViewState.horizontal.wasVisible = hasHorizontalScrollbar;

	if (scrollViewState.pendingScrollToWidget)
	{
		scrollViewState.pendingScrollToWidget = false;

		f32 scrollAreaWidth = rectNoBorders.width - padding.x * 2.0f;

		if (hasVerticalScrollbar)
			scrollAreaWidth -= scrollViewScrollBarElemStateV.width * ctx->scale;

		snapToItem(
			scrollViewState.vertical,
			scrollViewState.pendingScrollBoundsY,
			contentSizeForClamp,
			scrollAreaV,
			scrollViewState.pendingScrollMode);
		snapToItem(
			scrollViewState.horizontal,
			scrollViewState.pendingScrollBoundsX,
			scrollContentH,
			scrollAreaWidth,
			scrollViewState.pendingScrollMode);

		scrollOffset.x = scrollViewState.horizontal.scrollOffset;
		scrollOffset.y = scrollViewState.vertical.scrollOffset;
		scrollViewState.scrollOffset = scrollOffset;
	}

	if (hasVerticalScrollbar)
	{
		// make sure vertical scrollMax is up-to-date before applying any wheel deltas.
        // use authoritative content size (measured OR virtualSize set by virtual list).
        updateScrollMax(scrollViewState.vertical, contentSizeForClamp, scrollAreaV);

        // scroll view with mouse wheel
        if (ctx->isActiveLayer() && ctx->event.type == InputEvent::Type::MouseWheel && !scrollViewState.disabled)
        {
            // only scroll if mouse is over this scroll view AND this window is the hovered window
            if (rectNoBorders.contains(ctx->mousePosition))
            {
                bool isWindowHovered = true;
                if (ctx->settings.services.getCurrentWindow && ctx->settings.services.getHoveredWindow)
                    isWindowHovered = (ctx->settings.services.getCurrentWindow() == ctx->settings.services.getHoveredWindow());

                if (isWindowHovered)
                {
                    // compute wheel delta (same convention as before)
                    f32 wheelFactor = (scrollAreaV * ctx->scrollViewSpeed) * ctx->scale;
                    f32 delta = ctx->event.mouse.wheel.y * wheelFactor; // positive/negative per input source

                    // check if we're at a limit before applying scroll
                    auto& v = scrollViewState.vertical;
                    bool atTop = (v.scrollOffset <= 0.0f) && (delta > 0.0f);
                    bool atBottom = (v.scrollOffset >= v.scrollMax) && (v.scrollMax > 0.0f) && (delta < 0.0f);
                    
                    // only scroll if not at a limit - this allows wheel to bubble to parent scroll view
                    if (!atTop && !atBottom)
                    {
                        // apply to authoritative scrollbar state and clamp immediately using scrollMax
                        v.scrollOffset = std::clamp(v.scrollOffset - delta, 0.0f, v.scrollMax);

                        // snap small rounding differences to the exact max
                        if (v.scrollMax > 0.0f && (v.scrollMax - v.scrollOffset) <= SCROLL_SNAP_EPS)
                            v.scrollOffset = v.scrollMax;

                        // mirror authoritative value back into the Point and the overall scrollViewState
                        scrollOffset.y = v.scrollOffset;
                        scrollViewState.scrollOffset = scrollOffset;

                        inputEventCancel();
                        forceRepaint();
                    }
                }
            }
        }

		// auto scroll to the focused widget if it belongs to this scroll view
		if (ctx->focusChanged && hasVerticalScrollbar && ctx->widget.focusedScrollViewId == scrollViewState.id)
		{
			const Rect& focusedRect = ctx->widget.focusedWidgetRect;

			if (!focusedRect.isZero()
				&& focusedRect.right() > rectNoBorders.x
				&& focusedRect.x < rectNoBorders.right())
			{
				f32 viewTop = rectNoBorders.y;
				f32 viewBottom = viewTop + scrollAreaV;
				f32 newOffset = scrollOffset.y;

				if (focusedRect.y + focusedRect.height > viewBottom)
					newOffset += (focusedRect.y + focusedRect.height) - viewBottom;
				else if (focusedRect.y < viewTop)
					newOffset -= viewTop - focusedRect.y;

				newOffset = std::clamp(newOffset, 0.0f, scrollViewState.vertical.scrollMax);

				if (newOffset != scrollOffset.y)
				{
					scrollViewState.vertical.scrollOffset = newOffset;
					scrollOffset.y = newOffset;
					scrollViewState.scrollOffset = scrollOffset;
					inputEventCancel();
					forceRepaint();
				}
			}
		}

		// draw scrollbar if content is bigger than scroll view
		if (hasVerticalScrollbar)
		{
			auto scrollViewScrollBarElemStateV = ctx->theme->getElement(WidgetElementId::ScrollViewScrollBarV).normalState();
			auto scrollViewScrollThumbElemStateV = ctx->theme->getElement(WidgetElementId::ScrollViewScrollThumbV).normalState();
			const auto& scrollViewScrollBarElemStateH = ctx->theme->getElement(WidgetElementId::ScrollViewScrollBarH).normalState();

			// the actual scroll bar height, without the borders, for handle to be drawn correctly
			f32 scrollBarHeightFull = rectNoBorders.height;

			if (hasHorizontalScrollbar)
			{
				scrollBarHeightFull -= scrollViewScrollBarElemStateH.height * ctx->scale;
			}
			f32 scrollBarHeight = scrollBarHeightFull - scrollViewScrollBarElemStateV.border* ctx->scale * 2.0f;

			Rect rectScrollBarV =
			{
				rectNoBorders.right() - scrollViewScrollBarElemStateV.width * ctx->scale,
				rectNoBorders.y,
				scrollViewScrollBarElemStateV.width * ctx->scale,
				scrollBarHeightFull
			};

			 // use authoritative clamp (contentSizeForClamp) for handle math
            updateScrollMax(scrollViewState.vertical, contentSizeForClamp, scrollAreaV);
            f32 handleSize = computeHandleSize(scrollBarHeight, contentSizeForClamp, scrollAreaV, ctx->settings.minScrollViewHandleSize);
            f32 handleOffset = computeHandleOffset(scrollViewState.vertical, scrollBarHeight, handleSize);

			Rect rectScrollBarHandleV =
			{
				rectScrollBarV.x + (scrollViewScrollBarElemStateV.width - scrollViewScrollThumbElemStateV.width) * ctx->scale * 0.5f,
				rectScrollBarV.y + handleOffset + scrollViewScrollBarElemStateV.border * ctx->scale,
				scrollViewScrollThumbElemStateV.width * ctx->scale,
				handleSize
			};

			if (ctx->isActiveLayer())
			{
				if (rectScrollBarHandleV.contains(ctx->mousePosition)
					|| (scrollViewState.vertical.draggingThumb && ctx->dragScrollViewHandleWidgetId == scrollViewState.id))
				{
					scrollViewScrollThumbElemStateV = ctx->theme->getElement(WidgetElementId::ScrollViewScrollThumbV).getState(WidgetStateType::Hovered);
				}
			}

			if (ctx->event.type == InputEvent::Type::MouseDown
				&& ctx->event.mouse.button == MouseButton::Left
				&& ctx->isActiveLayer() && !scrollViewState.disabled)
			{
				if (rectScrollBarHandleV.contains(ctx->mousePosition))
				{
					windowSetCapture();  // capture mouse to get events outside window
					scrollViewState.vertical.draggingThumb = true;
					scrollViewState.vertical.dragDelta = ctx->mousePosition - rectScrollBarHandleV.topLeft();
					ctx->dragScrollViewHandleWidgetId = scrollViewState.id;
					ctx->widget.captureId = scrollViewState.id;
					ctx->widget.focusedId = ctx->id;
					scrollViewState.lastMousePos = ctx->mousePosition;
				}
				else if (rectScrollBarV.contains(ctx->mousePosition))
				{
					applyPageScroll(scrollViewState.vertical, scrollAreaV, ctx->scrollViewScrollPageSize, (ctx->mousePosition.y < rectScrollBarHandleV.y) ? -1.0f : 1.0f);
					scrollOffset.y = scrollViewState.vertical.scrollOffset;
					scrollViewState.scrollOffset = scrollOffset;
				}
			}
			else if (ctx->mouseMoved
				&& ctx->event.type != InputEvent::Type::MouseUp
				&& scrollViewState.vertical.draggingThumb
				&& ctx->dragScrollViewHandleWidgetId == scrollViewState.id)
			{
				// kill event, only we're dragging now
				hui::inputEventCancel();
				applyHandleDrag(
					scrollViewState.vertical,
					rectScrollBarV.y,
					scrollBarHeight,
					handleSize,
					ctx->mousePosition.y,
					scrollViewState.vertical.dragDelta.y);
			}

			if (ctx->event.type == InputEvent::Type::MouseUp
				&& ctx->event.mouse.button == MouseButton::Left
				&& scrollViewState.vertical.draggingThumb
				&& ctx->dragScrollViewHandleWidgetId == scrollViewState.id)
			{
				scrollViewState.vertical.draggingThumb = false;
				ctx->dragScrollViewHandleWidgetId = 0;
				ctx->widget.captureId = 0;
				windowReleaseCapture();

				// snap any tiny rounding residual to the exact max so last item becomes reachable
				auto& v = scrollViewState.vertical;
				if (v.scrollMax > 0.0f && (v.scrollMax - v.scrollOffset) <= SCROLL_SNAP_EPS)
					v.scrollOffset = v.scrollMax;

				// keep Point in sync
				scrollOffset.y = v.scrollOffset;
				scrollViewState.scrollOffset = scrollOffset;
			}

			// ensure we clamp using the authoritative size after dragging/updates
            updateScrollMax(scrollViewState.vertical, contentSizeForClamp, scrollAreaV);
            handleSize = computeHandleSize(scrollBarHeight, contentSizeForClamp, scrollAreaV, ctx->settings.minScrollViewHandleSize);
            handleOffset = computeHandleOffset(scrollViewState.vertical, scrollBarHeight, handleSize);

			rectScrollBarHandleV =
			{
				rectScrollBarV.x + (scrollViewScrollBarElemStateV.width - scrollViewScrollThumbElemStateV.width) * ctx->scale * 0.5f,
				rectScrollBarV.y + handleOffset + scrollViewScrollBarElemStateV.border * ctx->scale,
				scrollViewScrollThumbElemStateV.width * ctx->scale,
				handleSize
			};

			// draw scroll bar line
			ctx->renderer.cmdSetColor(scrollViewElemState.color);
			ctx->renderer.cmdDrawImageBordered(scrollViewScrollBarElemStateV.image, scrollViewScrollBarElemStateV.border, rectScrollBarV, ctx->scale);

			// draw scroll bar thumb
			ctx->renderer.cmdSetColor(scrollViewScrollThumbElemStateV.color);
			ctx->renderer.cmdDrawImageBordered(scrollViewScrollThumbElemStateV.image, scrollViewScrollThumbElemStateV.border, rectScrollBarHandleV, ctx->scale);
		}
	}

	f32 scrollAreaWidth = rectNoBorders.width - padding.x * 2.0f;

	if (hasHorizontalScrollbar)
	{
		auto& scrollViewScrollBarElemStateV = ctx->theme->getElement(WidgetElementId::ScrollViewScrollBarV).normalState();
		auto& scrollViewScrollBarElemStateH = ctx->theme->getElement(WidgetElementId::ScrollViewScrollBarH).normalState();
		auto scrollViewScrollThumbElemStateH = ctx->theme->getElement(WidgetElementId::ScrollViewScrollThumbH).normalState();

		// the actual scroll bar width, without the borders, for handle to be drawn correctly
		f32 scrollBarWidth = rectNoBorders.width - scrollViewScrollBarElemStateH.border * ctx->scale * 2.0f;
		f32 scrollBarWidthFull = rectNoBorders.width;

		if (hasVerticalScrollbar)
		{
			auto& scrollViewScrollThumbElemStateV = ctx->theme->getElement(WidgetElementId::ScrollViewScrollThumbV).normalState();
			scrollBarWidth -= scrollViewScrollBarElemStateV.width * ctx->scale;
			scrollAreaWidth -= scrollViewScrollBarElemStateV.width * ctx->scale;
			scrollBarWidthFull -= scrollViewScrollBarElemStateV.width * ctx->scale;
		}

		Rect rectScrollBarH =
		{
			rectNoBorders.x,
			rectNoBorders.bottom() - scrollViewScrollBarElemStateH.height * ctx->scale,
			scrollBarWidthFull,
			scrollViewScrollBarElemStateH.height * ctx->scale
		};

		updateScrollMax(scrollViewState.horizontal, scrollContentH, scrollAreaWidth);
		f32 handleSize = computeHandleSize(scrollBarWidth, scrollContentH, scrollAreaWidth, ctx->settings.minScrollViewHandleSize);
		f32 handleOffset = computeHandleOffset(scrollViewState.horizontal, scrollBarWidth, handleSize);

		Rect rectScrollBarHandleH =
		{
			rectScrollBarH.x + handleOffset + scrollViewScrollBarElemStateH.border * ctx->scale,
			rectNoBorders.bottom() - scrollViewScrollBarElemStateH.height * ctx->scale + (scrollViewScrollBarElemStateH.height - scrollViewScrollThumbElemStateH.height) * ctx->scale * 0.5f,
			handleSize,
			scrollViewScrollThumbElemStateH.height * ctx->scale
		};

		if (ctx->isActiveLayer())
		{
			if (rectScrollBarHandleH.contains(ctx->mousePosition)
				|| (scrollViewState.horizontal.draggingThumb && ctx->dragScrollViewHandleWidgetId == scrollViewState.id))
			{
				scrollViewScrollThumbElemStateH = ctx->theme->getElement(WidgetElementId::ScrollViewScrollThumbH).getState(WidgetStateType::Hovered);
			}
		}

		if (ctx->event.type == InputEvent::Type::MouseDown
			&& ctx->event.mouse.button == MouseButton::Left
			&& ctx->isActiveLayer() && !scrollViewState.disabled)
		{
			if (rectScrollBarHandleH.contains(ctx->mousePosition))
			{
				windowSetCapture();  // capture mouse to get events outside window
				scrollViewState.horizontal.draggingThumb = true;
				scrollViewState.horizontal.dragDelta = ctx->mousePosition - rectScrollBarHandleH.topLeft();
				ctx->dragScrollViewHandleWidgetId = scrollViewState.id;
				ctx->widget.captureId = scrollViewState.id;
				ctx->widget.focusedId = ctx->id;
				scrollViewState.lastMousePos = ctx->mousePosition;
			}
			else if (rectScrollBarH.contains(ctx->mousePosition))
			{
				applyPageScroll(scrollViewState.horizontal, scrollAreaWidth, ctx->scrollViewScrollPageSize, (ctx->mousePosition.x < rectScrollBarHandleH.x) ? -1.0f : 1.0f);
				scrollOffset.x = scrollViewState.horizontal.scrollOffset;
				scrollViewState.scrollOffset = scrollOffset;
			}
		}
		else if (ctx->mouseMoved
			&& ctx->event.type != InputEvent::Type::MouseUp
			&& scrollViewState.horizontal.draggingThumb
			&& ctx->dragScrollViewHandleWidgetId == scrollViewState.id)
		{
			// kill event, only we're dragging now
			hui::inputEventCancel();
			applyHandleDrag(
				scrollViewState.horizontal,
				rectScrollBarH.x,
				scrollBarWidth,
				handleSize,
				ctx->mousePosition.x,
				scrollViewState.horizontal.dragDelta.x);
		}

		if (ctx->event.type == InputEvent::Type::MouseUp
			&& ctx->event.mouse.button == MouseButton::Left
			&& scrollViewState.horizontal.draggingThumb
			&& ctx->dragScrollViewHandleWidgetId == scrollViewState.id)
		{
			scrollViewState.horizontal.draggingThumb = false;
			ctx->dragScrollViewHandleWidgetId = 0;
			ctx->widget.captureId = 0;
			windowReleaseCapture();  // release mouse capture
		}

		updateScrollMax(scrollViewState.horizontal, scrollContentH, scrollAreaWidth);
		handleSize = computeHandleSize(scrollBarWidth, scrollContentH, scrollAreaWidth, ctx->settings.minScrollViewHandleSize);
		handleOffset = computeHandleOffset(scrollViewState.horizontal, scrollBarWidth, handleSize);

		rectScrollBarHandleH =
		{
			rectScrollBarH.x + handleOffset + scrollViewScrollBarElemStateH.border * ctx->scale,
			rectNoBorders.bottom() - scrollViewScrollBarElemStateH.height * ctx->scale + (scrollViewScrollBarElemStateH.height - scrollViewScrollThumbElemStateH.height) * ctx->scale * 0.5f,
			handleSize,
			scrollViewScrollThumbElemStateH.height * ctx->scale
		};

		// draw horizontal scroll bar
		ctx->renderer.cmdSetColor(scrollViewElemState.color);
		ctx->renderer.cmdDrawImageBordered(scrollViewScrollBarElemStateH.image, scrollViewScrollBarElemStateH.border, rectScrollBarH, ctx->scale);

		// draw horizontal scroll bar thumb
		ctx->renderer.cmdSetColor(scrollViewScrollThumbElemStateH.color);
		ctx->renderer.cmdDrawImageBordered(scrollViewScrollThumbElemStateH.image, scrollViewScrollThumbElemStateH.border, rectScrollBarHandleH, ctx->scale);
	}

	// final synchronization of authoritative scrollbar offsets.
	// recompute horizontal/vertical scrollMax before clamping.
	updateScrollMax(scrollViewState.horizontal, scrollContentH, scrollAreaWidth);
	updateScrollMax(scrollViewState.vertical, contentSizeForClamp, scrollAreaV);

	bool draggingThis = (ctx->dragScrollViewHandleWidgetId == scrollViewState.id)
		|| scrollViewState.vertical.draggingThumb
		|| scrollViewState.horizontal.draggingThumb;

	if (!draggingThis)
	{
		// accept external caller-provided scrollOffset only when not dragging.
		// mirror the caller values into the authoritative per-axis scrollbar states,
		// clamping to the recomputed scrollMax above.
		scrollViewState.horizontal.scrollOffset = std::clamp(scrollOffset.x, 0.0f, scrollViewState.horizontal.scrollMax);
		scrollViewState.vertical.scrollOffset = std::clamp(scrollOffset.y, 0.0f, scrollViewState.vertical.scrollMax);

		// sync local offset with the clamped authoritative values so the returned/persisted offset is valid
		scrollOffset.x = scrollViewState.horizontal.scrollOffset;
		scrollOffset.y = scrollViewState.vertical.scrollOffset;
	}
	else
	{
		// while dragging, the per-axis scrollbar states are authoritative.
		// use them as the scrollOffset to return to the caller.
		scrollOffset.x = scrollViewState.horizontal.scrollOffset;
		scrollOffset.y = scrollViewState.vertical.scrollOffset;
	}

	// persist combined authoritative offset and return it.
	scrollViewState.scrollOffset = scrollOffset;
	widgetPopDisabled();
	widgetPopPosition();
	ctx->widget.hasNextWidth = false;
	ctx->widget.hasCustomWidth = true;
	ctx->widget.customWidth = ctx->scale > 0.0f ? scrollViewState.rect.width / ctx->scale : scrollViewState.rect.width;

	if (ctx->scale > 0.0f)
	{
		ctx->widget.nextHeight = height / ctx->scale;
		ctx->widget.hasNextHeight = true;
	}

	addWidget(height/ctx->scale, false);
	layoutPop();

	// set hover when mouse is over the scroll view and no child widget claimed hover
	if (!ctx->widget.hovered && ctx->hoveringThisWindow && rectNoBorders.contains(ctx->mousePosition))
		ctx->widget.hovered = true;

	return scrollOffset;
}

void virtualListContentBegin(u32 totalRowCount, f32 itemHeight, f32 scrollPos)
{
	if (!(itemHeight > 0.0f))
		itemHeight = 1.0f;

	f32 skipRows = scrollPos / itemHeight;
	auto pos = ctx->position;
	ctx->position = { pos.x, pos.y + (i32)skipRows * itemHeight };
	ctx->virtualListStack.push_back(VirtualListContentState());
	auto& vstate = ctx->virtualListStack.back();
	vstate.totalRowCount = totalRowCount;
	vstate.itemHeight = itemHeight;
	vstate.totalHeight = (f32)totalRowCount * itemHeight;
	vstate.lastPosition = pos;

	auto svIter = ctx->scrollViewState.find(ctx->layout.id);

	if (svIter != ctx->scrollViewState.end())
		svIter->second.virtualSize.y = vstate.totalHeight;
}

void virtualListContentEnd()
{
	if (ctx->virtualListStack.empty())
		return;

	auto& vstate = ctx->virtualListStack.back();
	hui::widgetSetPosition({ vstate.lastPosition.x, vstate.lastPosition.y + vstate.totalHeight });
	ctx->virtualListStack.pop_back();
}

void virtualListContentBegin(VirtualScrollInfo& info)
{
	// determine current scroll view context
	WidgetId svId = ctx->layout.id;
	auto& svState = ctx->scrollViewState[svId];

	// we will always measure the item height on the first nextStep() call.
	// do not set a provisional virtualSize.y based on an estimated height.
	// let the measured content size (or measured total after measurement) be authoritative.
	svState.virtualSize.y = 0.0f;

	// keep info.itemHeight as-is (0 = auto). Initialize internal virtual-list state.
	ctx->virtualListStack.push_back(VirtualListContentState());
	auto& vstate = ctx->virtualListStack.back();
	vstate.totalRowCount = info.totalItemCount;
	vstate.itemHeight = info.itemHeight > 0.0f ? info.itemHeight : info._measuredItemHeight;
	vstate.totalHeight = 0.0f;
	vstate.lastPosition = ctx->position;
	vstate.pendingScrollToIndex = -1;
	vstate.pendingScrollToMode = ScrollToItemSnapMode::Minimal;

	// reset internal advance state so the caller can start stepping.
	// keep the previously measured item height for the next frame's initial placement
	info._started = false;
	info._step = 0;
	info._measureStartY = 0.0f;
	info.startIndex = 0;
	info.endIndex = 0;
	info.scrollOffsetY = svState.scrollOffset.y;
}

bool VirtualScrollInfo::nextStep()
{
	// if we've finished all steps, no further ranges.
	if (_started)
		return false;

	// an empty list has no valid range to issue
	if (totalItemCount == 0)
	{
		_started = true;
		return false;
	}

	// acquire current scroll view info
	WidgetId svId = ctx->layout.id;
	auto& svState = ctx->scrollViewState[svId];
	f32 scrollY = svState.scrollOffset.y;
	f32 viewHeight = ctx->layout.height;

	// baseline position where the virtual list starts (saved in beginVirtualListContent)
	if (ctx->virtualListStack.empty())
	{
		// defensive: nothing to do if stack missing
		_started = true;
		return false;
	}

	auto& vstate = ctx->virtualListStack.back();
	Point basePos = vstate.lastPosition;

	const i32 buffer = 0;

	auto clampVirtualIndex = [&](f32 value) -> i32
	{
		if (!std::isfinite(value) || value <= 0.0f)
			return 0;

		u32 maxIndex = std::min<u32>(totalItemCount - 1, (u32)(std::numeric_limits<i32>::max)());
		return (i32)std::min(value, (f32)maxIndex);
	};

	auto clampVisibleCount = [&](f32 value) -> i32
	{
		i32 maxCount = (i32)std::min<u32>(totalItemCount, (u32)(std::numeric_limits<i32>::max)());

		if (!std::isfinite(value) || value <= 0.0f)
			return maxCount;

		return (i32)std::min(value, (f32)maxCount);
	};

	// step 0: issue first-visible single item so caller can render it and we can measure.
	if (_step == 0)
	{
		// compute a robust guess of the first visible index:
		// prefer a known itemHeight (info.itemHeight), then previously measured height (vstate.itemHeight).
		// fall back to an estimate based on the view height (avoid dividing by zero).
		f32 estimateH = 0.0f;
		if (itemHeight > 0.0f)
			estimateH = itemHeight;
		else if (_measuredItemHeight > 0.0f)
			estimateH = _measuredItemHeight;
		else if (vstate.itemHeight > 0.0f)
			estimateH = vstate.itemHeight;
		else
		{
			// fallback: assume ~10 items visible to get a reasonable estimate
			u32 denom = std::min<u32>(10, std::max<u32>(1, totalItemCount));
			estimateH = std::max(1.0f, viewHeight / (f32)denom);
		}

		i32 firstVisible = 0;
		if (estimateH > 0.0f)
		{
			firstVisible = clampVirtualIndex(std::floor(scrollY / estimateH));
		}

		startIndex = (u32)firstVisible;
		endIndex = (u32)firstVisible;
		scrollOffsetY = scrollY;

		// draw the measuring item outside the clip rect so no matter how the
		// estimate compares to the measured height, only the step 1 range is visible
		const auto& clipRect = ctx->renderer.getClipRect();
		ctx->position = { clipRect.x - 1.0e5f, clipRect.bottom() + 1.0f };
		_measureStartY = ctx->position.y;
		_step = 1;

		//std::printf("[VIRT] step0 startIndex=%u scrollY=%.3f estimateH=%.3f _measureStartY=%.3f basePos.y=%.3f\n",
		//startIndex, scrollY, estimateH, _measureStartY, basePos.y);

		return true;
	}

	// step 1: measure height based on how much ctx->position advanced while the caller drew the first item,
	// then issue the remaining visible range (excluding the first measured item).
	if (_step == 1)
	{
		// measure
		f32 afterY = ctx->position.y;
		f32 measuredH = afterY - _measureStartY;

		/*std::printf("[VIRT] pre-measure _measureStartY=%.3f afterY=%.3f rawMeasuredH=%.3f viewH=%.3f\n",
			_measureStartY, afterY, measuredH, viewHeight);*/

		// guard against zero, NaN or overflow-sized measured heights to avoid division by zero or invalid sizes.
		bool measuredInvalid = false;
		if (!(measuredH > 0.0f) || !std::isfinite(measuredH))
			measuredInvalid = true;
		else if (totalItemCount > 1 && measuredH > (std::numeric_limits<f32>::max)() / (f32)totalItemCount)
			measuredInvalid = true;

		if (measuredInvalid)
		{
			// prefer declared itemHeight if available, otherwise use a conservative default.
			if (itemHeight > 0.0f)
				measuredH = itemHeight;
			else
				measuredH = std::max(1.0f, viewHeight / 10.0f);
		}

		// store measured values
		svState.virtualSize.y = (f32)totalItemCount * measuredH;
		vstate.itemHeight = measuredH;
		vstate.totalHeight = svState.virtualSize.y;
		itemHeight = measuredH;
		_measuredItemHeight = measuredH;

		if (vstate.pendingScrollToIndex >= 0)
		{
			f32 startY = vstate.lastPosition.y - ctx->layout.savedPosition.y;
			ScrollToItemBounds boundsY;
			boundsY.min = startY + (f32)vstate.pendingScrollToIndex * measuredH;
			boundsY.max = boundsY.min + measuredH;
			f32 viewSizeY = ctx->layout.height;
			if (snapToItem(svState.vertical, boundsY, svState.virtualSize.y, viewSizeY, vstate.pendingScrollToMode))
				vstate.pendingScrollToIndex = -1;
			svState.scrollOffset.y = svState.vertical.scrollOffset;
			scrollY = svState.scrollOffset.y; // update local scrollY so visible range calculation is correct
		}

		// compute the final visible range using measured height
		i32 firstVisible = clampVirtualIndex(std::floor(scrollY / measuredH));

		// how many items approximately fit in view
		i32 approxVisible = clampVisibleCount(std::ceil(viewHeight / measuredH) + 1.0f);

		// clamp so we don't overflow total count
		if ((u64)firstVisible + (u64)approxVisible >= (u64)totalItemCount)
		{
			approxVisible = (i32)std::max<i64>(0, (i64)totalItemCount - (i64)firstVisible - 1);
		}

		i64 lastVisible64 = (i64)firstVisible + (i64)approxVisible + buffer;
		i32 lastVisible = lastVisible64 > (i64)(std::numeric_limits<i32>::max)()
			? (std::numeric_limits<i32>::max)()
			: (i32)lastVisible64;

		if (lastVisible < firstVisible) lastVisible = firstVisible;
		if ((u32)lastVisible >= totalItemCount) lastVisible = clampVirtualIndex((f32)totalItemCount);

		// step 0 was only an off-screen measurement, so render the complete
		// visible range at the corrected positions here
		i32 remainingStart = firstVisible;

		if (remainingStart < 0) remainingStart = 0;

		// no items remain after the one already emitted in step 0
		if ((u32)remainingStart >= totalItemCount)
		{
			scrollOffsetY = scrollY;
			_step = 2;
			_started = true;
			return false;
		}

		if (lastVisible < remainingStart) lastVisible = remainingStart;

		startIndex = (u32)remainingStart;
		endIndex = (u32)lastVisible;
		scrollOffsetY = scrollY;

		// position the pen to the start of the remainingStart item
		f32 skipY = (f32)remainingStart * measuredH;
		ctx->position = { basePos.x, basePos.y + skipY };

		/*std::printf("[VIRT] step1 measuredH=%.3f virtualSize.y=%.3f firstVisible=%d approxVisible=%d remainingStart=%d skipY=%.3f\n",
			measuredH, svState.virtualSize.y, firstVisible, approxVisible, remainingStart, (f32)remainingStart * measuredH);*/

		// mark finished after this step
		_step = 2;
		_started = true; // next call will return false
		return true;
	}

	// any other case -> done
	_started = true;
	return false;
}

void scrollViewScrollToWidget(WidgetId id, ScrollToItemSnapMode mode)
{
	WidgetId svId = 0;
	LayoutState* svLayout = nullptr;
	if (ctx->layout.type == LayoutType::ScrollView)
	{
		svId = ctx->layout.id;
		svLayout = &ctx->layout;
	}
	else
	{
		for (auto it = ctx->layoutStack.rbegin(); it != ctx->layoutStack.rend(); ++it)
		{
			if (it->type == LayoutType::ScrollView)
			{
				svId = it->id;
				svLayout = &(*it);
				break;
			}
		}
	}

	if (!svId)
		return;

	auto& svState = ctx->scrollViewState[svId];

	if (!ctx->virtualListStack.empty())
	{
		auto& virtState = ctx->virtualListStack.back();
		f32 itemHeight = virtState.itemHeight;

		// if measurement hasn't completed yet, deduce it from historical sizes or queue it
		if (itemHeight <= 0.0f)
		{
			if (virtState.totalRowCount > 0 && svState.virtualSize.y > 0.0f)
            {
				itemHeight = svState.virtualSize.y / (f32)virtState.totalRowCount;
            }
			else
			{
				virtState.pendingScrollToIndex = (i64)id;
				virtState.pendingScrollToMode = mode;
				return; 
			}
		}

		f32 startY = virtState.lastPosition.y - svLayout->savedPosition.y;

		ScrollToItemBounds boundsY;
		boundsY.min = startY + (f32)id * itemHeight; // using id as index
		boundsY.max = boundsY.min + itemHeight;
		f32 viewSizeY = svLayout->height;
		f32 contentSizeY = std::max(svState.virtualSize.y, (f32)virtState.totalRowCount * itemHeight);
		snapToItem(svState.vertical, boundsY, contentSizeY, viewSizeY, mode);
		svState.scrollOffset.y = svState.vertical.scrollOffset;
	}
	else
	{
		Rect targetRect = ctx->widget.rect;

		if (id)
		{
			auto iter = ctx->lastWidgetRects.find(id);

			if (iter != ctx->lastWidgetRects.end())
				targetRect = iter->second;
		}

		ScrollToItemBounds boundsY;
		boundsY.min = targetRect.y - svLayout->savedPosition.y;
		boundsY.max = boundsY.min + targetRect.height;

		ScrollToItemBounds boundsX;
		boundsX.min = targetRect.x - svLayout->savedPosition.x;
		boundsX.max = boundsX.min + targetRect.width;

		// the full content extent is known only in scrollViewEnd, so defer the
		// snap instead of shrinking scrollMax with the current partial layout
		svState.pendingScrollToWidget = true;
		svState.pendingScrollBoundsY = boundsY;
		svState.pendingScrollBoundsX = boundsX;
		svState.pendingScrollMode = mode;
	}
}

}