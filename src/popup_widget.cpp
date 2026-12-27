#include "context.h"
#include "theme.h"
#include "font.h"
#include "util.h"
#include <limits.h>

namespace hui
{
void popupBegin(
	const char* id,
	f32 width,
	PopupFlags flags,
	const Point& position,
	WidgetElementId widgetElementId)
{
	bool popupDisabled = widgetGetDisabled();
	widgetPushDisabled(popupDisabled);
	ctx->id = genId(id);

	if (ctx->popupIndex >= ctx->popupStack.size())
		ctx->popupStack.resize(ctx->popupIndex + 1);

	auto& popup = ctx->popupStack[ctx->popupIndex];

	popup.disabled = popupDisabled;
	popup.savedWidgetRect = ctx->widget.rect;
	popup.lastUsedFrame = ctx->frameCount;
	popup.flags = flags;
	popup.beginFocusedId = ctx->widget.focusedId;
	popup.beginCaptureId = ctx->widget.captureId;
	popup.beginTextInputId = ctx->textInput.id;
	popup.beginMultilineInputId = ctx->activeMultilineInputId;

	if (!has(flags, PopupFlags::NoScale))
		width *= ctx->scale;

	popup.layerIncremented = !has(flags, PopupFlags::SameLayer)
		|| (has(flags, PopupFlags::LayerOnMouseInside)
			&& Rect(popup.position.x, popup.position.y, popup.width, popup.height).contains(ctx->mousePosition));

	if (popup.layerIncremented)
		layerIndexIncrement();

	// a popup opened from inside another popup must draw above the parent popup
	bool parentOnUpperLayer = ctx->renderer.currentWindowContext
		&& ctx->renderer.currentWindowContext->currentDrawCmdLayer != DrawCmdLayerType::Normal;

	ctx->renderer.pushWindowDrawCmdLayer(
		has(flags, PopupFlags::IsMenu) || parentOnUpperLayer
			? DrawCmdLayerType::Overlay
			: DrawCmdLayerType::Foreground);
	popup.drawCmdStart = ctx->renderer.currentDrawCmdLayer
		? ctx->renderer.currentDrawCmdLayer->size()
		: 0;
	ctx->popupIndex++;

	// not active, first show: measure this frame but discard only the popup
	// draw commands so the rest of the ui keeps rendering without a blank frame
	if (!popup.active)
	{
		popup.active = true;
		popup.height = 0;
		popup.moveOffset = Point();
		popup.widgetElementId = widgetElementId;
		popup.discardDrawCommands = true;
		popup.lastFocusedId = 0;
		popup.lastCaptureId = 0;
		popup.lastTextInputId = 0;
		popup.lastMultilineInputId = 0;
	}

	if (has(flags, PopupFlags::BelowLastWidget))
	{
		popup.position = ctx->widget.rect.bottomLeft();
	}
	else if (has(flags, PopupFlags::RightSideLastWidget))
	{
		popup.position = ctx->widget.rect.topRight();
	}
	else
	{
		popup.position = position;
	}

	popup.width = width;

	f32 height = popup.height;
	auto& popupElem = ctx->theme->getElement(widgetElementId);
	auto& bodyElemState = popupElem.normalState();
	f32 bodyPaddingX = popupElem.currentStyle->getParameter("paddingX", 0.0f) * ctx->scale;
	f32 bodyPaddingY = popupElem.currentStyle->getParameter("paddingY", 0.0f) * ctx->scale;
	Point pos;

	if (has(flags, PopupFlags::Centered))
	{
		pos = {
			(ctx->renderer.getWindowSize().x - width) / 2.0f,
			(ctx->renderer.getWindowSize().y - height) / 2.0f 
		};
		pos += popup.moveOffset;
	}
	else if (has(flags, PopupFlags::CustomPosition)
		|| has(flags, PopupFlags::BelowLastWidget)
		|| has(flags, PopupFlags::RightSideLastWidget))
	{
		pos = { popup.position.x + popup.moveOffset.x, popup.position.y + popup.moveOffset.y };
	}

	if (has(flags, PopupFlags::IsMenu) && !ctx->rightSideMenu)
	{
		pos.x -= ctx->activeMenuBarItemWidgetWidth + width;
	}

	// limit to right side
	if (pos.x + width > ctx->renderer.getWindowSize().x)
	{
		if (has(flags, PopupFlags::IsMenu))
		{
			ctx->rightSideMenu = false;
			pos.x -= ctx->activeMenuBarItemWidgetWidth + width;
		}
		else
		{
			pos.x = ctx->renderer.getWindowSize().x - width;
		}
	}

	// limit to top
	if (pos.y + height > ctx->renderer.getWindowSize().y)
	{
		pos.y = ctx->renderer.getWindowSize().y - height;
	}

	// limit to left
	if (pos.x < 0)
	{
		pos.x = 0;
	}

	// limit to bottom
	if (pos.y < 0)
	{
		pos.y = 0;
	}



	popup.position = pos;
	Rect popupRect = { pos.x, pos.y, width, height };

	layoutPush();
	widgetPushPosition();

	ctx->layout = LayoutState(LayoutType::Generic);
	ctx->position =
	{
		pos.x + bodyElemState.border * ctx->scale + bodyPaddingX,
		pos.y + bodyElemState.border * ctx->scale + bodyPaddingY
	};
	ctx->layout.width = width - bodyElemState.border * 2 * ctx->scale - bodyPaddingX * 2.0f;
	ctx->layout.savedPosition = ctx->position;
	
	auto posBeforeHitWidget = ctx->position;
	addWidget(0, false);
	ctx->position = posBeforeHitWidget;
	ctx->renderer.pushClipRect(ctx->renderer.getWindowRect(), false);

	if (has(flags, PopupFlags::FadeBackground))
	{
		auto& behindElemState = ctx->theme->getElement(WidgetElementId::PopupBehind).normalState();

		ctx->renderer.cmdSetColor(behindElemState.color);
		ctx->renderer.cmdDrawImageBordered(
			behindElemState.image,
			behindElemState.border,
			ctx->renderer.getWindowRect(), ctx->scale);
	}

	ctx->renderer.cmdSetColor(bodyElemState.color);
	ctx->renderer.cmdDrawImageBordered(
		bodyElemState.image,
		bodyElemState.border,
		popupRect, ctx->scale);

	popup.id = ctx->id;
}

void popupEnd()
{
	if (ctx->popupIndex == 0)
		return;

	auto& popup = ctx->popupStack[ctx->popupIndex - 1];

	if (ctx->sameLine.wasEnabled)
	{
		ctx->position.y = ctx->sameLine.currentPosition.y + ctx->sameLine.maxHeight;
		ctx->sameLine.wasEnabled = false;
		ctx->sameLine.maxHeight = 0;
		ctx->sameLine.lastLineWidth = 0;
	}

	bool hadPopupDrag = popup.startedToDrag || popup.draggingPopup;
	bool leftReleaseEvent = ctx->event.type == InputEvent::Type::MouseUp
		&& ctx->event.mouse.button == MouseButton::Left;
	bool popupDragCancelled = ctx->event.type == InputEvent::Type::WindowLostFocus
		|| !ctx->isActiveLayer()
		|| popup.disabled
		|| (hadPopupDrag
			&& ctx->settings.services.isMouseButtonDownNow
			&& !leftReleaseEvent
			&& !ctx->settings.services.isMouseButtonDownNow(MouseButton::Left));

	if (popupDragCancelled)
	{
		if (hadPopupDrag)
			windowReleaseCapture();

		popup.startedToDrag = false;
		popup.draggingPopup = false;
	}

	//TODO: make a better popup move
	if (ctx->isActiveLayer()
		&& !popup.disabled
		&&
		(ctx->widget.hoveredId == popup.id
			|| popup.startedToDrag
			|| popup.draggingPopup
			|| ctx->widget.hoveredType == WidgetType::Label))
	{
		auto rect = Rect(popup.position.x, popup.position.y, popup.width, popup.height);

		if (ctx->event.type == InputEvent::Type::MouseDown
			&& ctx->event.mouse.button == MouseButton::Left
			&& rect.contains(ctx->mousePosition)
			&& !popup.startedToDrag)
		{
			popup.startedToDrag = true;
			popup.lastMouseDownPoint = ctx->mousePosition;
			popup.lastMousePoint = ctx->mousePosition;
			windowSetCapture();
		}

		// popup drag by mouse
		if (popup.startedToDrag || popup.draggingPopup)
		{
			Point mousePos = ctx->mousePosition;

			if (popup.startedToDrag
				&& popup.lastMouseDownPoint.getDistance(mousePos) >= ctx->settings.movePopupMaxDistanceTrigger
				&& !popup.draggingPopup)
			{
				popup.dragDelta = popup.position - mousePos;
				// clear the event so other widgets will not use it
				ctx->event = InputEvent();
				popup.draggingPopup = true;
				popup.startedToDrag = false;
			}
			else if (popup.draggingPopup)
			{
				popup.position = mousePos + popup.dragDelta;
				popup.moveOffset += mousePos - popup.lastMousePoint;
				popup.lastMousePoint = mousePos;
			}
		}
	}

	if (ctx->event.type == InputEvent::Type::MouseUp
		&& ctx->event.mouse.button == MouseButton::Left)
	{
		if (popup.draggingPopup)
		{
			popup.moveOffset += ctx->mousePosition - popup.lastMousePoint;
			popup.lastMousePoint = ctx->mousePosition;
			// clear the event so other widgets will not use it
			ctx->event = InputEvent();
		}

		if (popup.startedToDrag || popup.draggingPopup)
			windowReleaseCapture();

		popup.startedToDrag = false;
		popup.draggingPopup = false;
		forceRepaint();
	}

	auto& popupElem = ctx->theme->getElement(popup.widgetElementId);
	auto& bodyElemState = popupElem.normalState();
	f32 bodyPaddingY = popupElem.currentStyle->getParameter("paddingY", 0.0f) * ctx->scale;
	popup.height = (ctx->position.y - ctx->layout.savedPosition.y) + bodyElemState.border * 2.0f * ctx->scale + bodyPaddingY * 2.0f;

	// discard the first-frame popup commands while the popup layer is still active
	if (popup.discardDrawCommands && ctx->renderer.currentDrawCmdLayer)
	{
		if (ctx->renderer.currentDrawCmdLayer->size() > popup.drawCmdStart)
		{
			ctx->renderer.currentDrawCmdLayer->erase(
				ctx->renderer.currentDrawCmdLayer->begin() + (ptrdiff_t)popup.drawCmdStart,
				ctx->renderer.currentDrawCmdLayer->end());
		}

		popup.discardDrawCommands = false;
	}

	ctx->position = ctx->layout.savedPosition;
	ctx->renderer.popClipRect();
	ctx->renderer.popWindowDrawCmdLayer();
	widgetPopPosition();
	ctx->widget.rect = popup.savedWidgetRect;
	layoutPop();

	auto updateOwned = [](WidgetId current, WidgetId begin, WidgetId& owned)
	{
		if (!current)
			owned = 0;
		else if (current != begin)
			owned = current;
		else if (owned != current)
			owned = 0;
	};

	updateOwned(ctx->widget.focusedId, popup.beginFocusedId, popup.lastFocusedId);
	updateOwned(ctx->widget.captureId, popup.beginCaptureId, popup.lastCaptureId);
	updateOwned(ctx->textInput.id, popup.beginTextInputId, popup.lastTextInputId);
	updateOwned(ctx->activeMultilineInputId, popup.beginMultilineInputId, popup.lastMultilineInputId);

	if (popup.layerIncremented)
		layerIndexDecrement();

	--ctx->popupIndex;
	widgetPopDisabled();
}

void popupClose()
{
	if (ctx->popupIndex == 0)
		return;

	auto& popup = ctx->popupStack[(size_t)ctx->popupIndex - 1];

	if (popup.startedToDrag || popup.draggingPopup)
	{
		windowReleaseCapture();
		popup.startedToDrag = false;
		popup.draggingPopup = false;
	}

	popup.active = false;

	if (popup.layerIncremented)
		layerDecrementWindowMaxLayerIndex();

	if (!has(popup.flags, PopupFlags::SameLayer))
	{
		ctx->contextMenuActive = false;
		ctx->contextMenuClicked = false;
		ctx->contextMenuWidgetId = 0;
	}

	ctx->event.clearDropFilename();
	ctx->event.type = InputEvent::Type::None;

	// tooltips are transient and must not steal focus or capture from the widget
	// the user was editing; other popups release focus/capture/editor state only
	// for widgets that were actually owned by the popup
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

	forceRepaint();
}

bool popupClickedOutside()
{
	if (ctx->event.type != InputEvent::Type::MouseDown || ctx->popupIndex == 0)
		return false;

	if (ctx->layout.type == LayoutType::Generic
		&& ctx->isActiveLayer())
	{
		auto& popup = ctx->popupStack[ctx->popupIndex - 1];

		// a modal popup only closes through the application, not when clicking outside
		if (has(popup.flags, PopupFlags::Modal))
			return false;

		Rect rc = {
			popup.position.x,
			popup.position.y,
			popup.width,
			popup.height };

		if (!rc.contains(ctx->mousePosition))
		{
			return true;
		}
	}

	return false;
}

bool popupMouseOutside()
{
	if (ctx->popupIndex == 0)
		return false;

	if (ctx->layout.type == LayoutType::Generic
		&& ctx->isActiveLayer())
	{
		auto& popup = ctx->popupStack[ctx->popupIndex - 1];

		Rect rc = {
			popup.position.x,
			popup.position.y,
			popup.width,
			popup.height };

		if (!rc.contains(ctx->mousePosition))
		{
			return true;
		}
	}

	return false;
}

bool popupPressedEscape()
{
	if (ctx->popupIndex == 0)
		return false;

	auto& popup = ctx->popupStack[ctx->popupIndex - 1];

	if (popup.alreadyClosedWithEscape)
		return false;

	if (ctx->layout.type == LayoutType::Generic
		&& ctx->event.type == InputEvent::Type::Key
		&& ctx->event.key.down
		&& ctx->event.key.code == KeyCode::Esc
		&& ctx->isActiveLayer())
	{
		popup.alreadyClosedWithEscape = true;
		return true;
	}

	return false;
}

bool popupMustClose()
{
	return popupPressedEscape() || popupClickedOutside();
}

}
