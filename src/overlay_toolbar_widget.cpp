#include <algorithm>
#include <deque>
#include <string>
#include <vector>
#include "context.h"
#include "theme.h"
#include "font.h"
#include "renderer.h"
#include "util.h"

namespace hui
{

OverlayToolbar* findToolbar(const char* id)
{
	if (!id)
		return nullptr;

	for (auto& toolbar : ctx->overlayToolbars.toolbars)
	{
		if (toolbar.id == id)
			return &toolbar;
	}
	return nullptr;
}

OverlayToolbar* getOrCreateToolbar(const char* id, const char* title, OverlayDockZone dockZone, OverlayToolbarLayout layout)
{
	OverlayToolbar* toolbar = findToolbar(id);
	if (toolbar)
	{
		if (toolbar->lastRequestedDockZone != dockZone && !toolbar->dragging)
		{
			toolbar->dockZone = dockZone;
			toolbar->lastRequestedDockZone = dockZone;

			// starting a new floating session must initialize from the supplied position
			if (dockZone == OverlayDockZone::Floating)
				toolbar->floatingEdgeOffsetValid = false;
		}
		toolbar->title = title ? title : "";
		toolbar->layout = layout;
		return toolbar;
	}

	ctx->overlayToolbars.toolbars.push_back({});
	auto& t = ctx->overlayToolbars.toolbars.back();
	t.id = id ? id : "";
	t.title = title ? title : "";
	t.dockZone = dockZone;
	t.lastRequestedDockZone = dockZone;
	t.layout = layout;
	t.stripOrder = (u32)ctx->overlayToolbars.toolbars.size() - 1;
	return &t;
}

static OverlayToolbarLayout toolbarEffectiveLayout(OverlayToolbar* toolbar)
{
	switch (toolbar->dockZone)
	{
	case OverlayDockZone::LeftToolbar:
	case OverlayDockZone::RightToolbar:
		return OverlayToolbarLayout::Vertical;
	case OverlayDockZone::TopToolbar:
	case OverlayDockZone::BottomToolbar:
		return OverlayToolbarLayout::Horizontal;
	default:
		return toolbar->layout;
	}
}

// keep a floating toolbar's pixel distance to its closest viewport edges, so
// resizing the viewport does not move it away from or into those edges
static void overlayToolbarUpdateFloatingEdgeOffset(OverlayToolbar* toolbar)
{
	const Rect& vp = ctx->overlayToolbars.viewportRect;

	if (vp.width <= 0.0f || vp.height <= 0.0f)
		return;

	f32 leftDist = std::max(toolbar->rect.x - vp.x, 0.0f);
	f32 rightDist = std::max(vp.right() - toolbar->rect.right(), 0.0f);
	f32 topDist = std::max(toolbar->rect.y - vp.y, 0.0f);
	f32 bottomDist = std::max(vp.bottom() - toolbar->rect.bottom(), 0.0f);

	toolbar->floatingAnchorRight = rightDist < leftDist;
	toolbar->floatingAnchorBottom = bottomDist < topDist;
	toolbar->floatingEdgeOffset.x = toolbar->floatingAnchorRight ? rightDist : leftDist;
	toolbar->floatingEdgeOffset.y = toolbar->floatingAnchorBottom ? bottomDist : topDist;
	toolbar->floatingEdgeOffsetValid = true;
}

static Point overlayToolbarFloatingPosFromEdgeOffset(OverlayToolbar* toolbar, f32 width, f32 height)
{
	const Rect& vp = ctx->overlayToolbars.viewportRect;
	Point pos;

	pos.x = toolbar->floatingAnchorRight
		? vp.right() - width - toolbar->floatingEdgeOffset.x
		: vp.x + toolbar->floatingEdgeOffset.x;
	pos.y = toolbar->floatingAnchorBottom
		? vp.bottom() - height - toolbar->floatingEdgeOffset.y
		: vp.y + toolbar->floatingEdgeOffset.y;

	pos.x = std::max(vp.x, std::min(pos.x, vp.right() - width));
	pos.y = std::max(vp.y, std::min(pos.y, vp.bottom() - height));
	return pos;
}

static Point elementContentSize(OverlayToolbarElement* e, bool vertical)
{
	const auto& st = ctx->settings.overlayToolbars;
	f32 padding = st.elementPadding * ctx->scale;
	f32 iconSize = st.iconButtonSize * ctx->scale;
	auto& state = ctx->theme->getElement(WidgetElementId::ButtonBody).normalState();

	switch (e->type)
	{
	case OverlayToolbarElementType::Separator:
		return vertical ? Point(0, 3.0f * ctx->scale) : Point(3.0f * ctx->scale, 0);
	case OverlayToolbarElementType::Space:
		return vertical ? Point(0, st.elementSpacing * 4.0f * ctx->scale) : Point(st.elementSpacing * 4.0f * ctx->scale, 0);
	case OverlayToolbarElementType::Grip:
	{
		f32 grip = st.gripSize * ctx->scale;
		return vertical ? Point(0, grip) : Point(grip, 0);
	}
	case OverlayToolbarElementType::Dropdown:
	{
		f32 textW = 0, textH = 0;

		if (state.font)
		{
			for (u32 i = 0; i < e->itemCount; i++)
			{
				if (!e->items || !e->items[i])
					continue;

				FontTextSize tsize = state.font->computeTextSize(e->items[i]);
				textW = std::max(textW, tsize.width);
				textH = std::max(textH, tsize.height);
			}
		}

		f32 arrowSize = st.iconButtonSize * 0.5f * ctx->scale;
		f32 w = textW + arrowSize + padding * 2.0f + st.elementSpacing * ctx->scale;

		if (e->icon)
			w += iconSize + st.elementSpacing * ctx->scale;

		if (vertical)
			return Point(w, std::max(iconSize, textH + padding * 2.0f));

		return Point(w, 0);
	}
	case OverlayToolbarElementType::Toggle:
	case OverlayToolbarElementType::Button:
	default:
	{
		bool hasIcon = e->icon || (e->type == OverlayToolbarElementType::Toggle && e->iconOn);
		bool hasLabel = !e->label.empty();
		bool hasIconOnly = hasIcon && !hasLabel;
		f32 textW = 0, textH = 0;

		if (hasLabel && state.font)
		{
			FontTextSize tsize = state.font->computeTextSize(e->label.c_str());
			textW = tsize.width;
			textH = tsize.height;
		}

		f32 w = iconSize;

		if (!hasIconOnly)
		{
			w = hasLabel
				? std::max(textW, iconSize - padding * 2.0f) + padding * 2.0f
				: padding * 2.0f;

			if (hasIcon && hasLabel)
				w += iconSize + st.elementSpacing * ctx->scale;
		}

		if (vertical)
			return Point(w, hasIconOnly ? iconSize : std::max(iconSize, textH + padding * 2.0f));

		return Point(w, 0);
	}
	}
}

// width needed by a vertical toolbar so its labels fit next to the icons
static f32 measureToolbarCrossSize(OverlayToolbar* toolbar, OverlayToolbarLayout layout)
{
	if (layout != OverlayToolbarLayout::Vertical)
		return 0.0f;

	const auto& st = ctx->settings.overlayToolbars;
	f32 padding = st.elementPadding * ctx->scale;
	f32 widest = 0.0f;

	for (auto& e : toolbar->elements)
	{
		if (!e.visible)
			continue;

		widest = std::max(widest, elementContentSize(&e, true).x);
	}

	return widest > 0.0f ? widest + padding * 2.0f : 0.0f;
}

static Point layoutToolbarElements(OverlayToolbar* toolbar, OverlayToolbarLayout layout)
{
	const auto& st = ctx->settings.overlayToolbars;
	f32 padding = st.elementPadding * ctx->scale;
	f32 spacing = st.elementSpacing * ctx->scale;
	Rect bar = toolbar->rect;

	bool vertical = (layout == OverlayToolbarLayout::Vertical);
	f32 crossSize = std::max((vertical ? bar.width : bar.height) - padding * 2.0f, 1.0f);

	bool wrap = (layout == OverlayToolbarLayout::Panel);
	f32 wrapWidth = wrap ? (toolbar->useCustomSize ? toolbar->customSize.x : std::max(ctx->overlayToolbars.viewportRect.width, 1.0f)) : 0.0f;
	f32 scrollX = (layout == OverlayToolbarLayout::Horizontal) ? toolbar->scrollOffset : 0.0f;
	f32 scrollY = (layout == OverlayToolbarLayout::Vertical || layout == OverlayToolbarLayout::Panel) ? toolbar->scrollOffset : 0.0f;

	f32 cursor = padding;
	f32 lineStart = 0;
	f32 lineSize = crossSize;
	f32 maxLineWidth = padding * 2.0f;

	for (auto& e : toolbar->elements)
	{
		if (!e.visible)
			continue;

		Point span = elementContentSize(&e, vertical);
		f32 mainSpan = vertical ? span.y : span.x;

		if (wrap && cursor + mainSpan > wrapWidth - padding && cursor > padding + 0.5f)
		{
			maxLineWidth = std::max(maxLineWidth, cursor - spacing + padding);
			cursor = padding;
			lineStart += lineSize + spacing;
			lineSize = crossSize;
		}

		if (vertical)
		{
			e.rect = { bar.x + padding, bar.y + cursor - scrollY, crossSize, mainSpan };
			cursor += mainSpan + spacing;
		}
		else
		{
			e.rect = { bar.x + cursor - scrollX, bar.y + lineStart + padding - scrollY, mainSpan, crossSize };
			cursor += mainSpan + spacing;
		}

		lineSize = std::max(lineSize, crossSize);
	}

	maxLineWidth = std::max(maxLineWidth, cursor - spacing + padding);
	f32 usedMain = std::max(maxLineWidth, padding * 2.0f);
	f32 usedCross = std::max(lineStart + lineSize + padding, padding * 2.0f);

	return vertical ? Point(bar.width, usedMain) : Point(usedMain, usedCross);
}

static Image* toolbarRoundRectImage()
{
	Image* img = ctx->theme->getImage(hashString("flat/round_rect"));
	return img ? img : ctx->theme->whiteImage;
}

static Image* toolbarGripImage()
{
	Image* img = ctx->theme->getImage(hashString("flat/grip"));
	return img ? img : ctx->theme->whiteImage;
}

static void drawToolbarBackground(OverlayToolbar* toolbar)
{
	const auto& st = ctx->settings.overlayToolbars;
	ctx->renderer.cmdSetColor(st.toolbarBackgroundColor);
	ctx->renderer.cmdDrawImageBordered(toolbarRoundRectImage(), st.roundRectBorder, toolbar->rect, ctx->scale);

	if (toolbar->dragging)
	{
		ctx->renderer.cmdSetLineStyle(LineStyle(st.toolbarBorderColor, st.toolbarBorderThickness * ctx->scale));
		ctx->renderer.cmdDrawRectangle(toolbar->rect);
	}
}

static void drawToolbarTitle(OverlayToolbar* toolbar)
{
	auto& state = ctx->theme->getElement(WidgetElementId::MenuBarBody).normalState();
	ctx->renderer.cmdSetFont(state.font);
	ctx->renderer.cmdSetColor(state.textColor);
	ctx->renderer.cmdDrawTextInBox(toolbar->title.c_str(), toolbar->rect, HAlignType::Center, VAlignType::Center, true);
}

static void drawToolbarIcon(ThemeElement::State* state, Image* icon, const Rect& rect)
{
	f32 imgW = icon->rect.width * ctx->scale;
	f32 imgH = icon->rect.height * ctx->scale;
	viewportImageSizeFit(imgW, imgH, std::max(rect.width, 1.0f), std::max(rect.height, 1.0f), imgW, imgH, false, false);

	Rect imgRect = {
		rect.x + (rect.width - imgW) / 2,
		rect.y + (rect.height - imgH) / 2,
		imgW,
		imgH
	};

	ctx->renderer.cmdSetColor(state->textColor);
	ctx->renderer.cmdDrawImage(icon, imgRect);
}

static void drawToolbarLabel(ThemeElement::State* state, OverlayToolbarElement* e, const Rect& rect)
{
	ctx->renderer.cmdSetFont(state->font);
	ctx->renderer.cmdSetColor(state->textColor);
	ctx->renderer.cmdDrawTextInBox(e->label.c_str(), rect, HAlignType::Center, VAlignType::Center);
}

static void drawToolbarGrip(OverlayToolbarElement* e)
{
	const auto& st = ctx->settings.overlayToolbars;
	auto& btnBody = ctx->theme->getElement(WidgetElementId::ButtonBody);
	bool hovered = e->rect.contains(ctx->mousePosition) && ctx->hoveringThisWindow;

	ThemeElement::State* gripState = &ctx->theme->getElement(WidgetElementId::MenuBarBody).normalState();

	// always paint the drag handle area so it stands out from the toolbar body
	if (hovered)
	{
		ThemeElement::State* state = &btnBody.getState(WidgetStateType::Hovered);
		ctx->renderer.cmdSetColor(state->color);
		gripState = state;
		ctx->mouseCursor = MouseCursorType::SizeAll;
	}
	else
	{
		ctx->renderer.cmdSetColor(st.gripBackgroundColor);
	}

	ctx->renderer.cmdDrawImageBordered(toolbarRoundRectImage(), st.roundRectBorder, e->rect, ctx->scale);

	Rect inner = e->rect.contract(st.elementPadding * ctx->scale);
	drawToolbarIcon(gripState, toolbarGripImage(), inner);
}

static void drawToolbarElement(OverlayToolbar* toolbar, OverlayToolbarElement* e)
{
	const auto& st = ctx->settings.overlayToolbars;
	auto& btnBody = ctx->theme->getElement(WidgetElementId::ButtonBody);

	if (e->type == OverlayToolbarElementType::Separator)
	{
		auto& barState = ctx->theme->getElement(WidgetElementId::MenuBarBody).normalState();
		Color sepColor = barState.textColor;
		sepColor.a = 0.5f;

		Rect rc = e->rect;
		if (rc.width >= rc.height)
			rc = { rc.x, rc.y + rc.height / 2 - 1, rc.width, 2 };
		else
			rc = { rc.x + rc.width / 2 - 1, rc.y, 2, rc.height };

		ctx->renderer.cmdSetColor(sepColor);
		ctx->renderer.cmdDrawFilledRectangle(rc);
		return;
	}

	if (e->type == OverlayToolbarElementType::Space)
		return;

	if (e->type == OverlayToolbarElementType::Grip)
	{
		drawToolbarGrip(e);
		return;
	}

	bool toggleOn = e->toggleValue && *e->toggleValue;
	bool pressed = toggleOn || ctx->widget.pressed;

	WidgetStateType stateType = WidgetStateType::Normal;
	if (!e->enabled)
		stateType = WidgetStateType::Disabled;
	else if (pressed)
		stateType = WidgetStateType::Pressed;
	else if (ctx->widget.hovered)
		stateType = WidgetStateType::Hovered;
	else if (ctx->widget.focused)
		stateType = WidgetStateType::Focused;

	ThemeElement::State* state = &btnBody.getState(stateType);

	f32 padding = st.elementPadding * ctx->scale;
	f32 spacing = st.elementSpacing * ctx->scale;

	Color bgColor = state->color;
	if (pressed && e->enabled)
		bgColor = st.buttonPressedColor;

	ctx->renderer.cmdSetColor(bgColor);
	ctx->renderer.cmdDrawImageBordered(toolbarRoundRectImage(), st.roundRectBorder, e->rect, ctx->scale);

	if (e->type == OverlayToolbarElementType::Dropdown)
	{
		const char* selectedText = nullptr;

		if (e->items && e->selectedIndex && *e->selectedIndex >= 0 && (u32)*e->selectedIndex < e->itemCount)
			selectedText = e->items[*e->selectedIndex];

		if (!selectedText)
			selectedText = e->label.empty() ? "" : e->label.c_str();

		auto& arrowElem = ctx->theme->getElement(WidgetElementId::DropdownArrow);
		ThemeElement::State* arrowState = &arrowElem.getState(stateType);
		Image* arrowImg = arrowState->image ? arrowState->image : ctx->theme->whiteImage;

		f32 iconSide = st.iconButtonSize * ctx->scale;
		f32 arrowW = (arrowState->width > 0.0f ? arrowState->width : arrowImg->rect.width) * ctx->scale;
		f32 arrowH = (arrowState->height > 0.0f ? arrowState->height : arrowImg->rect.height) * ctx->scale;
		f32 iconOffset = e->icon ? (iconSide + spacing) : 0.0f;
		Rect inner = e->rect.contract(padding);
		Rect textRect = { inner.x + iconOffset, inner.y, std::max(inner.width - iconOffset - arrowW - spacing, 0.0f), inner.height };

		if (e->icon)
		{
			f32 side = std::min(inner.height, iconSide);
			Rect iconBox = { inner.x, inner.y + (inner.height - side) / 2, side, side };
			drawToolbarIcon(state, (Image*)e->icon, iconBox);
		}

		ctx->renderer.cmdSetFont(state->font);
		ctx->renderer.cmdSetColor(state->textColor);
		ctx->renderer.cmdDrawTextInBox(selectedText, textRect, HAlignType::Left, VAlignType::Center, true);

		f32 imgW = arrowImg->rect.width * ctx->scale;
		f32 imgH = arrowImg->rect.height * ctx->scale;
		viewportImageSizeFit(imgW, imgH, std::max(arrowW, 1.0f), std::max(arrowH, 1.0f), imgW, imgH, false, false);

		Rect arrowRect = {
			inner.right() - arrowW + (arrowW - imgW) / 2,
			inner.y + (inner.height - imgH) / 2,
			imgW,
			imgH
		};

		ctx->renderer.cmdSetColor(tintApply(arrowState->color, TintColorType::Body));
		ctx->renderer.cmdDrawImage(arrowImg, arrowRect);

		return;
	}

	bool hasIcon = e->icon || (e->type == OverlayToolbarElementType::Toggle && e->iconOn);
	Image* icon = nullptr;

	if (e->type == OverlayToolbarElementType::Toggle)
		icon = (Image*)(toggleOn && e->iconOn ? e->iconOn : e->icon ? e->icon : e->iconOn);
	else
		icon = (Image*)e->icon;

	Rect inner = e->rect.contract(padding);
	bool hasLabel = !e->label.empty();

	if (hasIcon && icon && hasLabel)
	{
		f32 iconSide = std::min(inner.width * 0.5f, inner.height);
		Rect iconBox = { inner.x, inner.y + (inner.height - iconSide) / 2, iconSide, iconSide };
		Rect labelRect = { iconBox.right() + spacing, inner.y, std::max(inner.width - iconSide - spacing, 0.0f), inner.height };

		drawToolbarIcon(state, icon, iconBox);
		drawToolbarLabel(state, e, labelRect);
	}
	else if (hasIcon && icon)
	{
		drawToolbarIcon(state, icon, inner);
	}
	else
	{
		drawToolbarLabel(state, e, inner);
	}
}

static void drawToolbarDropdownPopup(OverlayToolbar* toolbar, OverlayToolbarElement* e)
{
	if (!e->items || e->itemCount == 0)
	{
		toolbar->openDropdownRect = Rect();
		return;
	}

	const auto& st = ctx->settings.overlayToolbars;
	f32 padding = st.elementPadding * ctx->scale;
	auto& bodyState = ctx->theme->getElement(WidgetElementId::DropdownBody).normalState();
	f32 textW = 0;

	if (bodyState.font)
	{
		for (u32 i = 0; i < e->itemCount; i++)
		{
			if (e->items[i])
				textW = std::max(textW, bodyState.font->computeTextSize(e->items[i]).width);
		}
	}

	f32 popupWidth = std::max(e->rect.width, textW + padding * 4.0f);
	Point popupPos = (toolbarEffectiveLayout(toolbar) == OverlayToolbarLayout::Vertical)
		? e->rect.topRight()
		: e->rect.bottomLeft();

	std::string popupId = "toolbarDropdown##" + e->id;

	popupBegin(popupId.c_str(), popupWidth,
		PopupFlags::CustomPosition | PopupFlags::NoScale,
		popupPos, WidgetElementId::DropdownListBody);

	spacingPush(0);
	paddingPush(PaddingType::ScrollView, Point());
	tintPush(Color::white);

	const char** items = e->items;
	u32 itemCount = e->itemCount;
	i32* selectedIndex = e->selectedIndex;
	void (*onSelect)(i32) = e->onSelect;
	bool selectedNewItem = false;
	i32 selected = selectedIndex ? *selectedIndex : -1;
	i32 newSelectedIndex = -1;

	for (u32 i = 0; i < itemCount; i++)
	{
		auto selectedFlag = ((i32)i == selected) ? SelectableFlags::Selected : SelectableFlags::Normal;

		if (selectable(items[i] ? items[i] : "", selectedFlag))
		{
			if (selectedIndex)
				*selectedIndex = (i32)i;

			newSelectedIndex = (i32)i;
			selectedNewItem = true;
		}
	}

	tintPop();
	spacingPop();
	paddingPop(PaddingType::ScrollView);

	bool closed = selectedNewItem || popupMustClose();
	Rect dropdownRect;

	if (!closed && ctx->popupIndex > 0)
	{
		auto& popup = ctx->popupStack[ctx->popupIndex - 1];
		dropdownRect = { popup.position.x, popup.position.y, popup.width, popup.height };
	}

	if (closed)
	{
		popupClose();
		toolbar->openDropdownId.clear();
	}

	popupEnd();

	// remember the popup rect so the viewport underneath can ignore input over it
	toolbar->openDropdownRect = dropdownRect;

	if (selectedNewItem && onSelect)
		onSelect(newSelectedIndex);
}

static void drawToolbarScrollArrows(OverlayToolbar* toolbar)
{
	if (toolbar->scrollMax <= 0.0f)
		return;

	const auto& st = ctx->settings.overlayToolbars;
	auto& btnBody = ctx->theme->getElement(WidgetElementId::ButtonBody);

	auto drawArrow = [&](const Rect& rect, bool forward)
	{
		ThemeElement::State* state = rect.contains(ctx->mousePosition) && ctx->hoveringThisWindow
			? &btnBody.getState(WidgetStateType::Hovered)
			: &btnBody.normalState();

		ctx->renderer.cmdSetColor(state->color);
		ctx->renderer.cmdDrawImageBordered(toolbarRoundRectImage(), st.roundRectBorder, rect, ctx->scale);

		Point center = { rect.x + rect.width * 0.5f, rect.y + rect.height * 0.5f };
		f32 size = std::min(rect.width, rect.height) * 0.22f;
		Point p1, p2, p3;

		if (toolbar->scrollHorizontal)
		{
			f32 dir = forward ? 1.0f : -1.0f;
			p1 = { center.x + size * dir, center.y - size };
			p2 = { center.x + size * dir, center.y + size };
			p3 = { center.x - size * dir, center.y };
		}
		else
		{
			f32 dir = forward ? 1.0f : -1.0f;
			p1 = { center.x - size, center.y - size * dir };
			p2 = { center.x + size, center.y - size * dir };
			p3 = { center.x, center.y + size * dir };
		}

		ctx->renderer.cmdDrawSolidTriangle(p1, p2, p3, state->textColor, state->textColor, state->textColor);
	};

	if (toolbar->scrollOffset > 0.5f)
		drawArrow(toolbar->scrollBackRect, false);

	if (toolbar->scrollOffset < toolbar->scrollMax - 0.5f)
		drawArrow(toolbar->scrollForwardRect, true);
}

static bool processToolbarScroll(OverlayToolbar* toolbar)
{
	if (toolbar->scrollMax <= 0.0f)
		return false;

	const auto& st = ctx->settings.overlayToolbars;
	f32 step = st.iconButtonSize * ctx->scale;
	bool changed = false;

	if (ctx->event.type == InputEvent::Type::MouseWheel
		&& toolbar->rect.contains(ctx->mousePosition)
		&& ctx->hoveringThisWindow)
	{
		f32 wheel = toolbar->scrollHorizontal && ctx->event.mouse.wheel.x != 0.0f
			? ctx->event.mouse.wheel.x
			: ctx->event.mouse.wheel.y;

		if (wheel != 0.0f)
		{
			toolbar->scrollOffset -= wheel * step;
			changed = true;
			ctx->event = InputEvent();
		}
	}
	else if (ctx->event.type == InputEvent::Type::MouseDown
		&& ctx->event.mouse.button == MouseButton::Left
		&& toolbar->rect.contains(ctx->mousePosition))
	{
		if (toolbar->scrollOffset > 0.5f && toolbar->scrollBackRect.contains(ctx->mousePosition))
		{
			toolbar->scrollOffset -= step;
			changed = true;
			ctx->event = InputEvent();
		}
		else if (toolbar->scrollOffset < toolbar->scrollMax - 0.5f && toolbar->scrollForwardRect.contains(ctx->mousePosition))
		{
			toolbar->scrollOffset += step;
			changed = true;
			ctx->event = InputEvent();
		}
	}

	if (changed)
	{
		toolbar->scrollOffset = std::max(0.0f, std::min(toolbar->scrollOffset, toolbar->scrollMax));
		forceRepaint();
	}

	return changed;
}

static bool toolbarMouseOverToolbar(OverlayToolbar* toolbar)
{
	return toolbar->rect.contains(ctx->mousePosition) && ctx->hoveringThisWindow;
}

static bool toolbarMouseOverInteractiveElement(OverlayToolbar* toolbar)
{
	for (auto& e : toolbar->elements)
	{
		if (e.visible && e.rect.contains(ctx->mousePosition)
			&& (e.type == OverlayToolbarElementType::Button || e.type == OverlayToolbarElementType::Toggle || e.type == OverlayToolbarElementType::Dropdown))
			return true;
	}

	if (toolbar->scrollMax > 0.0f
		&& ((toolbar->scrollOffset > 0.5f && toolbar->scrollBackRect.contains(ctx->mousePosition))
			|| (toolbar->scrollOffset < toolbar->scrollMax - 0.5f && toolbar->scrollForwardRect.contains(ctx->mousePosition))))
		return true;

	return false;
}

static bool processToolbarElement(OverlayToolbar* toolbar, OverlayToolbarElement* e,
	void (**outOnToggle)(bool), bool* outToggleValue)
{
	std::string idStr = toolbar->id + "##" + e->id;
	ctx->id = genId(idStr.c_str());
	ctx->widget.nextDisabled = false;
	ctx->widget.disabled = !e->enabled;
	ctx->widget.rect = e->rect;
	ctx->widget.hoveredWidgetRect = e->rect;
	ctx->widget.hoveredType = WidgetType::None;
	ctx->widget.doubleClicked = false;
	ctx->widget.changeEnded = false;

	widgetSetFocusable();
	buttonBehavior();

	if (e->type == OverlayToolbarElementType::Dropdown && !e->enabled && toolbar->openDropdownId == e->id)
	{
		toolbar->openDropdownId.clear();
		toolbar->openDropdownRect = Rect();
	}

	// when the dropdown popup is open, an outside press closes it, so release the
	// capture here to avoid the mouse release re-toggling the dropdown
	if (e->type == OverlayToolbarElementType::Dropdown && toolbar->openDropdownId == e->id && ctx->widget.captureId == ctx->id)
		ctx->widget.captureId = 0;

	if (e->type == OverlayToolbarElementType::Toggle && ctx->widget.clicked && e->toggleValue)
	{
		*e->toggleValue = !*e->toggleValue;

		if (outOnToggle)
			*outOnToggle = e->onToggle;
		if (outToggleValue)
			*outToggleValue = *e->toggleValue;

		forceRepaint();
	}

	if (e->type == OverlayToolbarElementType::Dropdown && ctx->widget.clicked)
	{
		if (toolbar->openDropdownId == e->id)
		{
			toolbar->openDropdownId.clear();
		}
		else
		{
			for (auto& other : ctx->overlayToolbars.toolbars)
			{
				if (&other != toolbar)
					other.openDropdownId.clear();
			}

			toolbar->openDropdownId = e->id;
		}

		forceRepaint();
	}

	return ctx->widget.clicked;
}

static std::vector<OverlayToolbar*> overlayToolbarsInZone(OverlayDockZone zone, OverlayToolbar* exclude)
{
	std::vector<OverlayToolbar*> result;
	for (auto& toolbar : ctx->overlayToolbars.toolbars)
	{
		if (&toolbar == exclude)
			continue;
		if (toolbar.visible && !toolbar.dragging && toolbar.dockZone == zone)
			result.push_back(&toolbar);
	}
	std::stable_sort(result.begin(), result.end(), [](OverlayToolbar* a, OverlayToolbar* b) { return a->stripOrder < b->stripOrder; });
	return result;
}

static f32 measureToolbarMainSize(OverlayToolbar* toolbar, OverlayToolbarLayout layout, f32 thickness)
{
	const auto& st = ctx->settings.overlayToolbars;
	f32 padding = st.elementPadding * ctx->scale;
	f32 spacing = st.elementSpacing * ctx->scale;
	bool vertical = (layout == OverlayToolbarLayout::Vertical);
	f32 cursor = padding;
	bool wrap = (layout == OverlayToolbarLayout::Panel);
	f32 wrapWidth = wrap ? std::max(ctx->overlayToolbars.viewportRect.width, 1.0f) : 0.0f;

	for (auto& e : toolbar->elements)
	{
		if (!e.visible)
			continue;
		Point span = elementContentSize(&e, vertical);
		f32 mainSpan = vertical ? span.y : span.x;
		if (wrap && cursor + mainSpan > wrapWidth - padding && cursor > padding + 0.5f)
			cursor = padding;
		cursor += mainSpan + spacing;
	}
	return std::max(cursor - spacing + padding, padding * 2.0f);
}

static f32 dockedToolbarMainSize(OverlayToolbar* toolbar, f32 thickness, f32 padding)
{
	if (toolbar->collapsed)
	{
		auto& state = ctx->theme->getElement(WidgetElementId::MenuBarBody).normalState();
		f32 titleW = (state.font ? state.font->computeTextSize(toolbar->title.c_str()).width : 0.0f) + padding * 4.0f;
		return std::max(titleW, thickness);
	}
	return std::max(measureToolbarMainSize(toolbar, toolbarEffectiveLayout(toolbar), thickness), thickness);
}

// the size a toolbar actually uses in its strip, after clamping, so the next
// toolbar is placed after the visible part and not after the full content
static f32 dockedToolbarLayoutMainSize(OverlayToolbar* toolbar, bool vertical, f32 thickness, f32 padding)
{
	f32 actual = vertical ? toolbar->rect.height : toolbar->rect.width;
	return actual > 0.0f ? actual : dockedToolbarMainSize(toolbar, thickness, padding);
}

struct ToolbarDockResult
{
	bool showHint = false;
	Rect hintRect;
	Rect toolbarRect;
	bool snapToEnd = false;
	u32 insertionIndex = 0;
};

// while dragging, a toolbar can also be docked when its own closest edge reaches
// the viewport edge, even if the mouse is not inside the edge dock zone
static OverlayDockZone toolbarEdgeDockZone(const Rect& toolbarRect)
{
	const Rect& vp = ctx->overlayToolbars.viewportRect;
	f32 threshold = ctx->settings.overlayToolbars.defaultThickness * ctx->scale;
	f32 left = std::max(toolbarRect.x - vp.x, 0.0f);
	f32 right = std::max(vp.right() - toolbarRect.right(), 0.0f);
	f32 top = std::max(toolbarRect.y - vp.y, 0.0f);
	f32 bottom = std::max(vp.bottom() - toolbarRect.bottom(), 0.0f);
	f32 best = threshold;
	OverlayDockZone zone = OverlayDockZone::Floating;

	if (left <= best)
	{
		best = left;
		zone = OverlayDockZone::LeftToolbar;
	}

	if (right <= best)
	{
		best = right;
		zone = OverlayDockZone::RightToolbar;
	}

	if (top <= best)
	{
		best = top;
		zone = OverlayDockZone::TopToolbar;
	}

	if (bottom <= best)
	{
		best = bottom;
		zone = OverlayDockZone::BottomToolbar;
	}

	return zone;
}

static ToolbarDockResult computeToolbarDock(OverlayToolbar* toolbar, OverlayDockZone zone, f32 thickness, f32 padding)
{
	ToolbarDockResult result;
	Rect strip = overlayToolbarGetDockZoneRect(ctx->overlayToolbars.viewportRect, zone, thickness);

	bool vertical = (zone == OverlayDockZone::LeftToolbar || zone == OverlayDockZone::RightToolbar);
	f32 stripMain = vertical ? strip.height : strip.width;
	f32 mouseMain = vertical ? (ctx->mousePosition.y - strip.y) : (ctx->mousePosition.x - strip.x);
	result.snapToEnd = (mouseMain >= stripMain * 0.5f);

	std::vector<OverlayToolbar*> cluster;
	for (OverlayToolbar* other : overlayToolbarsInZone(zone, toolbar))
	{
		if (other->snapToEnd == result.snapToEnd)
			cluster.push_back(other);
	}

	f32 total = 0, passed = 0;
	u32 index = 0;
	for (OverlayToolbar* other : cluster)
		total += dockedToolbarMainSize(other, thickness, padding);

	for (u32 r = 0; r < cluster.size(); r++)
	{
		f32 size = dockedToolbarLayoutMainSize(cluster[r], vertical, thickness, padding);
		f32 start = result.snapToEnd ? (stripMain - (total - passed)) : passed;
		f32 mid = start + size * 0.5f;
		if (mouseMain > mid)
		{
			index = r + 1;
			passed += size;
		}
		else break;
	}

	f32 consumed = 0;
	for (OverlayToolbar* other : cluster)
	{
		if (other->stripOrder < toolbar->stripOrder)
			consumed += dockedToolbarLayoutMainSize(other, vertical, thickness, padding);
	}

	f32 mySize = std::min(dockedToolbarMainSize(toolbar, thickness, padding), std::max(stripMain - consumed, thickness));
	f32 newStart = result.snapToEnd ? (stripMain - (total - passed) - mySize) : passed;
	f32 hintThickness = ctx->settings.overlayToolbars.insertionHintThickness * ctx->scale;
	f32 barPos = std::max(newStart - hintThickness / 2.0f, 0.0f);
	f32 crossSize = vertical
		? std::max(thickness, measureToolbarCrossSize(toolbar, OverlayToolbarLayout::Vertical))
		: thickness;

	if (vertical)
	{
		// right docked bars grow to the left, otherwise a wide bar would hang
		// outside the viewport edge
		f32 toolbarX = (zone == OverlayDockZone::RightToolbar) ? strip.right() - crossSize : strip.x;
		result.hintRect = { strip.x, strip.y + barPos, thickness, hintThickness };
		result.toolbarRect = { toolbarX, strip.y + newStart, crossSize, mySize };
	}
	else
	{
		result.hintRect = { strip.x + barPos, strip.y, hintThickness, thickness };
		result.toolbarRect = { strip.x + newStart, strip.y, mySize, thickness };
	}
	result.showHint = true;
	result.insertionIndex = index;
	return result;
}

static void cancelOverlayToolbarPendingDrag()
{
	ctx->overlayToolbars.pendingDrag = false;
	ctx->overlayToolbars.activeToolbarId = 0;

	if (ctx->widget.captureId == ctx->overlayToolbars.dragCaptureId)
	{
		ctx->widget.captureId = 0;
		windowReleaseCapture();
	}
}

static void cancelOverlayToolbarActiveDrag()
{
	for (auto& toolbar : ctx->overlayToolbars.toolbars)
	{
		toolbar.dragging = false;
		toolbar.showDockPreview = false;
	}

	ctx->overlayToolbars.activeToolbarId = 0;

	if (ctx->widget.captureId == ctx->overlayToolbars.dragCaptureId)
	{
		ctx->widget.captureId = 0;
		windowReleaseCapture();
	}
}

void overlayToolbarsBegin(const Rect& viewportRect)
{
	if (!ctx)
		return;

	ctx->overlayToolbars.viewportRect = viewportRect;
	ctx->overlayToolbars.overlayActive = true;
	ctx->overlayToolbars.dragCaptureId = genId("##overlayToolbarDrag");

	bool leftReleaseEvent = ctx->event.type == InputEvent::Type::MouseUp
		&& ctx->event.mouse.button == MouseButton::Left;
	bool leftButtonLost = ctx->settings.services.isMouseButtonDownNow
		&& !leftReleaseEvent
		&& !ctx->settings.services.isMouseButtonDownNow(MouseButton::Left);

	if (ctx->event.type == InputEvent::Type::WindowLostFocus || leftButtonLost)
	{
		bool hasDrag = ctx->overlayToolbars.pendingDrag;

		for (auto& toolbar : ctx->overlayToolbars.toolbars)
		{
			if (toolbar.dragging)
			{
				hasDrag = true;
				break;
			}
		}

		if (hasDrag)
		{
			cancelOverlayToolbarPendingDrag();
			cancelOverlayToolbarActiveDrag();
		}
	}
}

void overlayToolbarsCleanupStale()
{
	if (!ctx)
		return;

	// a toolbar that was hidden or not drawn this frame must not keep dropdown,
	// pending/active drag or capture state alive
	bool releasedDrag = false;

	for (auto& toolbar : ctx->overlayToolbars.toolbars)
	{
		if (toolbar.lastBegunFrame == ctx->frameCount)
			continue;

		toolbar.openDropdownId.clear();
		toolbar.openDropdownRect = Rect();

		if (toolbar.dragging)
		{
			toolbar.dragging = false;
			releasedDrag = true;
		}

		toolbar.showDockPreview = false;

		if (ctx->overlayToolbars.activeToolbarId == (WidgetId)&toolbar)
		{
			if (ctx->overlayToolbars.pendingDrag)
			{
				ctx->overlayToolbars.pendingDrag = false;
				releasedDrag = true;
			}

			ctx->overlayToolbars.activeToolbarId = 0;
		}
	}

	if (releasedDrag && ctx->widget.captureId == ctx->overlayToolbars.dragCaptureId)
	{
		ctx->widget.captureId = 0;
		windowReleaseCapture();
	}
}

void overlayToolbarsEnd()
{
	if (!ctx || !ctx->overlayToolbars.overlayActive)
		return;

	overlayToolbarsCleanupStale();

	if (ctx->overlayToolbars.pendingDrag)
	{
		OverlayToolbar* pendingToolbar = nullptr;

		for (auto& t : ctx->overlayToolbars.toolbars)
		{
			if ((WidgetId)&t == ctx->overlayToolbars.activeToolbarId)
			{
				pendingToolbar = &t;
				break;
			}
		}

		if (!pendingToolbar || !pendingToolbar->visible)
			cancelOverlayToolbarPendingDrag();
	}

	if (ctx->overlayToolbars.activeToolbarId)
	{
		OverlayToolbar* active = nullptr;
		for (auto& t : ctx->overlayToolbars.toolbars)
		{
			if ((WidgetId)&t == ctx->overlayToolbars.activeToolbarId)
			{
				active = &t;
				break;
			}
		}
		if (active && active->showDockPreview && !active->rect.isZero())
		{
			const auto& st = ctx->settings.overlayToolbars;
			f32 thickness = st.defaultThickness * ctx->scale;
			f32 padding = st.elementPadding * ctx->scale;
			ToolbarDockResult dock = computeToolbarDock(active, active->previewDockZone, thickness, padding);
			ctx->renderer.cmdSetColor(st.dockPreviewColor);
			ctx->renderer.cmdDrawFilledRectangle(dock.toolbarRect);
		}
	}

	ctx->overlayToolbars.overlayActive = false;
}

bool overlayToolbarBegin(const char* id, const char* title, OverlayDockZone dockZone, OverlayToolbarLayout layout)
{
	if (!ctx || !ctx->overlayToolbars.overlayActive || !id)
		return false;

	OverlayToolbar* toolbar = getOrCreateToolbar(id, title, dockZone, layout);
	ctx->overlayToolbars.currentToolbar = toolbar;

	if (!toolbar->visible)
	{
		toolbar->openDropdownId.clear();
		toolbar->openDropdownRect = Rect();

		bool wasDragging = toolbar->dragging;
		toolbar->dragging = false;
		toolbar->showDockPreview = false;

		if (wasDragging)
		{
			if (ctx->overlayToolbars.activeToolbarId == (WidgetId)toolbar)
				ctx->overlayToolbars.activeToolbarId = 0;

			if (ctx->widget.captureId == ctx->overlayToolbars.dragCaptureId)
			{
				ctx->widget.captureId = 0;
				windowReleaseCapture();
			}
		}
		else if (ctx->overlayToolbars.activeToolbarId == (WidgetId)toolbar)
		{
			cancelOverlayToolbarPendingDrag();
		}

		return false;
	}

	// Clear elements for immediate mode - rebuild every frame
	toolbar->lastBegunFrame = ctx->frameCount;
	toolbar->elements.clear();
	toolbar->dragPositionUpdated = false;

	const auto& st = ctx->settings.overlayToolbars;
	f32 thickness = st.defaultThickness * ctx->scale;
	f32 padding = st.elementPadding * ctx->scale;

	if (toolbar->dragging)
	{
		Point pos = toolbar->dragStartToolbarPos + (ctx->mousePosition - toolbar->dragStartMousePos);
		f32 dragW = std::max(toolbar->rect.width, 1.0f);
		f32 dragH = std::max(toolbar->rect.height, 1.0f);

		if (toolbar->snapToGrid)
		{
			f32 grid = toolbar->gridSize > 0 ? toolbar->gridSize : ctx->settings.overlayToolbars.floatingGridSize;
			if (grid > 0)
			{
				pos.x = std::round(pos.x / grid) * grid;
				pos.y = std::round(pos.y / grid) * grid;
			}
		}

		pos.x = std::max(ctx->overlayToolbars.viewportRect.x, std::min(pos.x, ctx->overlayToolbars.viewportRect.right() - dragW));
		pos.y = std::max(ctx->overlayToolbars.viewportRect.y, std::min(pos.y, ctx->overlayToolbars.viewportRect.bottom() - dragH));

		toolbar->floatingPosition = { pos.x - ctx->overlayToolbars.viewportRect.x, pos.y - ctx->overlayToolbars.viewportRect.y };
		toolbar->dragPositionUpdated = true;
		toolbar->rect = { pos.x, pos.y, dragW, dragH };
		overlayToolbarUpdateFloatingEdgeOffset(toolbar);

		OverlayDockZone zone = OverlayDockZone::Floating;
		if (overlayToolbarPointInDockZone(ctx->overlayToolbars.viewportRect, ctx->mousePosition, OverlayDockZone::RightToolbar, thickness))
			zone = OverlayDockZone::RightToolbar;
		else if (overlayToolbarPointInDockZone(ctx->overlayToolbars.viewportRect, ctx->mousePosition, OverlayDockZone::LeftToolbar, thickness))
			zone = OverlayDockZone::LeftToolbar;
		else if (overlayToolbarPointInDockZone(ctx->overlayToolbars.viewportRect, ctx->mousePosition, OverlayDockZone::BottomToolbar, thickness))
			zone = OverlayDockZone::BottomToolbar;
		else if (overlayToolbarPointInDockZone(ctx->overlayToolbars.viewportRect, ctx->mousePosition, OverlayDockZone::TopToolbar, thickness))
			zone = OverlayDockZone::TopToolbar;

		if (zone == OverlayDockZone::Floating)
			zone = toolbarEdgeDockZone(toolbar->rect);

		toolbar->showDockPreview = (zone != OverlayDockZone::Floating);
		toolbar->previewDockZone = zone;

		ToolbarDockResult dock;
		if (toolbar->showDockPreview)
		{
			dock = computeToolbarDock(toolbar, zone, thickness, padding);
			ctx->overlayToolbars.activeToolbarId = (WidgetId)toolbar;
		}
		else
		{
			ctx->overlayToolbars.activeToolbarId = 0;
		}

		if (ctx->event.type == InputEvent::Type::MouseUp && ctx->event.mouse.button == MouseButton::Left)
		{
			if (toolbar->showDockPreview)
			{
				toolbar->dockZone = zone;
				toolbar->snapToEnd = dock.snapToEnd;
				std::vector<OverlayToolbar*> cluster;
				for (OverlayToolbar* other : overlayToolbarsInZone(zone, toolbar))
				{
					if (other->snapToEnd == toolbar->snapToEnd)
						cluster.push_back(other);
				}
				u32 index = std::min<u32>(cluster.size(), dock.insertionIndex);
				cluster.insert(cluster.begin() + index, toolbar);
				for (u32 i = 0; i < cluster.size(); i++)
					cluster[i]->stripOrder = i;
			}
			else
			{
				toolbar->dockZone = OverlayDockZone::Floating;
			}
			toolbar->dragging = false;
			toolbar->showDockPreview = false;
			ctx->overlayToolbars.activeToolbarId = 0;
			ctx->widget.hoveredId = 0;

			if (ctx->widget.captureId == ctx->overlayToolbars.dragCaptureId)
			{
				ctx->widget.captureId = 0;
				windowReleaseCapture();
			}

			ctx->event = InputEvent();
			forceRepaint();
		}
	}

	// For non-dragging toolbars, rect computation is deferred to overlayToolbarEnd
	// where elements have been populated and measurements are correct.
	// For dragging toolbars, the rect was computed above using the previous frame's dimensions.
	return true;
}

void overlayToolbarEnd()
{
	if (!ctx || !ctx->overlayToolbars.currentToolbar)
		return;

	OverlayToolbar* toolbar = ctx->overlayToolbars.currentToolbar;
	const auto& st = ctx->settings.overlayToolbars;
	f32 thickness = st.defaultThickness * ctx->scale;
	f32 padding = st.elementPadding * ctx->scale;
	OverlayToolbarLayout effLayout = toolbarEffectiveLayout(toolbar);

	if (toolbar->dragging)
	{
		// Dragging toolbar: position was already set in overlayToolbarBegin.
		// Layout elements and compute size with populated elements.
		if (toolbar->collapsed)
		{
			auto& state = ctx->theme->getElement(WidgetElementId::MenuBarBody).normalState();
			f32 titleW = (state.font ? state.font->computeTextSize(toolbar->title.c_str()).width : 0.0f) + padding * 4.0f;
			if (effLayout == OverlayToolbarLayout::Vertical)
			{
				toolbar->rect.width = thickness + padding * 2.0f;
				toolbar->rect.height = std::max(titleW, thickness);
			}
			else
			{
				toolbar->rect.width = std::max(titleW, thickness);
				toolbar->rect.height = thickness;
			}
		}
		else
		{
			Point content = layoutToolbarElements(toolbar, effLayout);
			if (toolbar->useCustomSize)
			{
				toolbar->rect.width = toolbar->customSize.x;
				toolbar->rect.height = toolbar->customSize.y;
			}
			else
			{
				toolbar->rect.width = std::max(content.x, thickness);
				toolbar->rect.height = std::max(content.y, thickness);
			}
		}
	}
	else
	{
		// Non-dragging toolbar: compute position & size now that elements are populated.
		if (toolbar->dockZone != OverlayDockZone::Floating)
		{
			bool vertical = (effLayout == OverlayToolbarLayout::Vertical);
			Rect strip = overlayToolbarGetDockZoneRect(ctx->overlayToolbars.viewportRect, toolbar->dockZone, thickness);
			f32 stripMain = vertical ? strip.height : strip.width;
			f32 consumed = 0;

			// toolbars are filled in strip order: earlier toolbars keep their full
			// size, only the later ones are resized and scrolled
			for (OverlayToolbar* other : overlayToolbarsInZone(toolbar->dockZone, toolbar))
			{
				if (other->snapToEnd == toolbar->snapToEnd && other->stripOrder < toolbar->stripOrder)
					consumed += dockedToolbarLayoutMainSize(other, vertical, thickness, padding);
			}

			f32 main = std::min(dockedToolbarMainSize(toolbar, thickness, padding), std::max(stripMain - consumed, thickness));
			f32 crossSize = (vertical && !toolbar->collapsed)
				? std::max(thickness, measureToolbarCrossSize(toolbar, effLayout))
				: thickness;
			f32 crossX = (toolbar->dockZone == OverlayDockZone::RightToolbar)
				? strip.right() - crossSize
				: strip.x;
			f32 stripOffset = 0;

			std::vector<OverlayToolbar*> startCluster, endCluster;
			for (OverlayToolbar* other : overlayToolbarsInZone(toolbar->dockZone, toolbar))
			{
				if (other->snapToEnd)
					endCluster.push_back(other);
				else
					startCluster.push_back(other);
			}

			if (toolbar->snapToEnd)
			{
				f32 endTotal = main;
				for (OverlayToolbar* other : endCluster)
					endTotal += dockedToolbarLayoutMainSize(other, vertical, thickness, padding);
				for (OverlayToolbar* other : endCluster)
				{
					if (other->stripOrder >= toolbar->stripOrder)
						break;
					stripOffset += dockedToolbarLayoutMainSize(other, vertical, thickness, padding);
				}
				f32 startPos = std::max(stripMain - endTotal + stripOffset, 0.0f);
				if (vertical)
					toolbar->rect = { crossX, strip.y + startPos, crossSize, main };
				else
					toolbar->rect = { strip.x + startPos, strip.y, main, thickness };
			}
			else
			{
				for (OverlayToolbar* other : startCluster)
				{
					if (other->stripOrder >= toolbar->stripOrder)
						break;
					stripOffset += dockedToolbarLayoutMainSize(other, vertical, thickness, padding);
				}
				if (vertical)
					toolbar->rect = { crossX, strip.y + stripOffset, crossSize, main };
				else
					toolbar->rect = { strip.x + stripOffset, strip.y, main, thickness };
			}
		}
		else
		{
			Point pos;

			if (toolbar->floatingEdgeOffsetValid)
				pos = overlayToolbarFloatingPosFromEdgeOffset(toolbar, toolbar->rect.width, toolbar->rect.height);
			else
				pos = { ctx->overlayToolbars.viewportRect.x + toolbar->floatingPosition.x, ctx->overlayToolbars.viewportRect.y + toolbar->floatingPosition.y };

			if (toolbar->snapToGrid)
			{
				f32 grid = toolbar->gridSize > 0 ? toolbar->gridSize : ctx->settings.overlayToolbars.floatingGridSize;
				if (grid > 0)
				{
					pos.x = std::round(pos.x / grid) * grid;
					pos.y = std::round(pos.y / grid) * grid;
				}
			}
			f32 initW = toolbar->useCustomSize ? toolbar->customSize.x : thickness;
			f32 initH = toolbar->useCustomSize ? toolbar->customSize.y : thickness;
			toolbar->rect = { pos.x, pos.y, initW, initH };
		}

		if (toolbar->collapsed)
		{
			auto& state = ctx->theme->getElement(WidgetElementId::MenuBarBody).normalState();
			f32 titleW = (state.font ? state.font->computeTextSize(toolbar->title.c_str()).width : 0.0f) + padding * 4.0f;
			if (toolbar->dockZone == OverlayDockZone::Floating)
			{
				if (toolbar->useCustomSize)
				{
					toolbar->rect.width = toolbar->customSize.x;
					toolbar->rect.height = toolbar->customSize.y;
				}
				else
				{
					if (effLayout == OverlayToolbarLayout::Vertical)
					{
						toolbar->rect.width = thickness + padding * 2.0f;
						toolbar->rect.height = std::max(titleW, thickness);
					}
					else
					{
						toolbar->rect.width = std::max(titleW, thickness);
						toolbar->rect.height = thickness;
					}
				}
			}
		}
		else
		{
			// widen a vertical toolbar before laying out its elements, otherwise
			// the labels are squeezed into the default thickness
			if (effLayout == OverlayToolbarLayout::Vertical && !toolbar->useCustomSize)
				toolbar->rect.width = std::max(toolbar->rect.width, measureToolbarCrossSize(toolbar, effLayout));

			Point content = layoutToolbarElements(toolbar, effLayout);
			if (toolbar->dockZone == OverlayDockZone::Floating)
			{
				if (toolbar->useCustomSize)
				{
					toolbar->rect.width = toolbar->customSize.x;
					toolbar->rect.height = toolbar->customSize.y;
				}
				else
				{
					toolbar->rect.width = std::min(std::max(content.x, thickness), ctx->overlayToolbars.viewportRect.width);
					toolbar->rect.height = std::min(std::max(content.y, thickness), ctx->overlayToolbars.viewportRect.height);
				}
			}
		}
	}

	if (toolbar->dockZone == OverlayDockZone::Floating && !toolbar->dragging)
	{
		const Rect& vp = ctx->overlayToolbars.viewportRect;
		bool hadEdgeOffset = toolbar->floatingEdgeOffsetValid;
		Point pos;

		if (hadEdgeOffset)
		{
			pos = overlayToolbarFloatingPosFromEdgeOffset(toolbar, toolbar->rect.width, toolbar->rect.height);
		}
		else
		{
			pos = { vp.x + toolbar->floatingPosition.x, vp.y + toolbar->floatingPosition.y };
			pos.x = std::max(vp.x, std::min(pos.x, vp.right() - toolbar->rect.width));
			pos.y = std::max(vp.y, std::min(pos.y, vp.bottom() - toolbar->rect.height));
		}

		if (toolbar->snapToGrid)
		{
			f32 grid = toolbar->gridSize > 0 ? toolbar->gridSize : ctx->settings.overlayToolbars.floatingGridSize;
			if (grid > 0)
			{
				pos.x = std::round(pos.x / grid) * grid;
				pos.y = std::round(pos.y / grid) * grid;
				pos.x = std::max(vp.x, std::min(pos.x, vp.right() - toolbar->rect.width));
				pos.y = std::max(vp.y, std::min(pos.y, vp.bottom() - toolbar->rect.height));
			}
		}

		toolbar->rect.x = pos.x;
		toolbar->rect.y = pos.y;
		toolbar->floatingPosition = { pos.x - vp.x, pos.y - vp.y };

		// only establish the edge offset when the position did not come from one,
		// clamping during a resize must not overwrite the original edge distance
		if (!hadEdgeOffset)
			overlayToolbarUpdateFloatingEdgeOffset(toolbar);
	}

	if (toolbar->collapsed)
	{
		toolbar->scrollOffset = 0.0f;
		toolbar->scrollMax = 0.0f;
		toolbar->scrollBackRect = Rect();
		toolbar->scrollForwardRect = Rect();
	}
	else
	{
		bool verticalAxis = (effLayout == OverlayToolbarLayout::Vertical || effLayout == OverlayToolbarLayout::Panel);
		toolbar->scrollHorizontal = !verticalAxis;
		toolbar->scrollVertical = verticalAxis;

		Point content = layoutToolbarElements(toolbar, effLayout);
		f32 contentMain = verticalAxis ? content.y : content.x;
		f32 viewMain = verticalAxis ? toolbar->rect.height : toolbar->rect.width;
		toolbar->scrollMax = std::max(contentMain - viewMain, 0.0f);

		f32 clampedOffset = std::max(0.0f, std::min(toolbar->scrollOffset, toolbar->scrollMax));
		if (clampedOffset != toolbar->scrollOffset)
		{
			toolbar->scrollOffset = clampedOffset;
			layoutToolbarElements(toolbar, effLayout);
		}

		f32 arrowSize = std::min(thickness, st.iconButtonSize * ctx->scale);
		if (toolbar->scrollMax > 0.0f && arrowSize > 0.0f)
		{
			if (toolbar->scrollHorizontal)
			{
				toolbar->scrollBackRect = { toolbar->rect.x, toolbar->rect.y, arrowSize, toolbar->rect.height };
				toolbar->scrollForwardRect = { toolbar->rect.right() - arrowSize, toolbar->rect.y, arrowSize, toolbar->rect.height };
			}
			else
			{
				toolbar->scrollBackRect = { toolbar->rect.x, toolbar->rect.y, toolbar->rect.width, arrowSize };
				toolbar->scrollForwardRect = { toolbar->rect.x, toolbar->rect.bottom() - arrowSize, toolbar->rect.width, arrowSize };
			}
		}
		else
		{
			toolbar->scrollBackRect = Rect();
			toolbar->scrollForwardRect = Rect();
		}
	}

	if (!toolbar->dragging && processToolbarScroll(toolbar))
		layoutToolbarElements(toolbar, effLayout);

	drawToolbarBackground(toolbar);
	ctx->renderer.pushClipRect(toolbar->rect, true);

	OverlayToolbarElement* openDropdownElement = nullptr;
	std::vector<void (*)()> pendingClicks;

	struct PendingToolbarToggle
	{
		void (*callback)(bool) = nullptr;
		bool value = false;
	};

	std::vector<PendingToolbarToggle> pendingToggles;

	if (toolbar->collapsed)
	{
		drawToolbarTitle(toolbar);
	}
	else
	{
		for (auto& e : toolbar->elements)
		{
			if (!e.visible)
				continue;

			bool clicked = false;
			void (*onToggle)(bool) = nullptr;
			bool toggleValue = false;
			if (!toolbar->dragging && (e.type == OverlayToolbarElementType::Button || e.type == OverlayToolbarElementType::Toggle || e.type == OverlayToolbarElementType::Dropdown))
				clicked = processToolbarElement(toolbar, &e, &onToggle, &toggleValue);

			if (onToggle)
				pendingToggles.push_back({ onToggle, toggleValue });

			if (!toolbar->dragging && e.type == OverlayToolbarElementType::Dropdown && toolbar->openDropdownId == e.id)
				openDropdownElement = &e;

			drawToolbarElement(toolbar, &e);

			if (e.type == OverlayToolbarElementType::Grip
				&& ctx->event.type == InputEvent::Type::MouseDown
				&& ctx->event.mouse.button == MouseButton::Left
				&& ctx->event.mouse.clickCount >= 2
				&& e.rect.contains(ctx->mousePosition))
			{
				// double click on grip collapses the toolbar
				toolbar->collapsed = true;
				cancelOverlayToolbarPendingDrag();
				cancelOverlayToolbarActiveDrag();
				ctx->event = InputEvent();
				forceRepaint();
			}

			if (clicked && e.onClick)
				pendingClicks.push_back(e.onClick);
			if (!toolbar->dragging && !e.tooltip.empty())
				tooltip(e.tooltip.c_str());
		}
	}

	if (!toolbar->collapsed)
		drawToolbarScrollArrows(toolbar);

	if (!openDropdownElement)
	{
		toolbar->openDropdownId.clear();
		toolbar->openDropdownRect = Rect();
	}

	if (toolbar->dragging)
	{
		ctx->widget.captureId = ctx->overlayToolbars.dragCaptureId;
		ctx->widget.hoveredId = ctx->overlayToolbars.dragCaptureId;
	}
	else
	{
		bool anyToolbarDragging = ctx->overlayToolbars.pendingDrag;

		for (auto& otherToolbar : ctx->overlayToolbars.toolbars)
		{
			if (otherToolbar.dragging)
			{
				anyToolbarDragging = true;
				break;
			}
		}

		if (!anyToolbarDragging && toolbarMouseOverToolbar(toolbar))
			ctx->overlayToolbars.activeToolbarId = (WidgetId)toolbar;

		if (toolbar->collapsed
			&& ctx->event.type == InputEvent::Type::MouseDown
			&& ctx->event.mouse.button == MouseButton::Left
			&& ctx->event.mouse.clickCount >= 2
			&& toolbarMouseOverToolbar(toolbar))
		{
			// double clicking a collapsed toolbar expands it again
			toolbar->collapsed = false;
			cancelOverlayToolbarPendingDrag();
			ctx->event = InputEvent();
			forceRepaint();
		}
		else if (!anyToolbarDragging
			&& ctx->event.type == InputEvent::Type::MouseDown
			&& ctx->event.mouse.button == MouseButton::Left
			&& toolbarMouseOverToolbar(toolbar)
			&& (toolbar->collapsed || !toolbarMouseOverInteractiveElement(toolbar)))
		{
			ctx->overlayToolbars.pendingDrag = true;
			ctx->overlayToolbars.pendingDragStartMouse = ctx->mousePosition;
			ctx->overlayToolbars.activeToolbarId = (WidgetId)toolbar;

			ctx->widget.captureId = ctx->overlayToolbars.dragCaptureId;
			ctx->widget.hoveredId = ctx->overlayToolbars.dragCaptureId;
			windowSetCapture();
			ctx->alreadyClickedOnSomething = true;
			ctx->event = InputEvent();
			forceRepaint();
		}
		else if (ctx->overlayToolbars.pendingDrag && ctx->overlayToolbars.activeToolbarId == (WidgetId)toolbar && !toolbar->dragging)
		{
			bool mouseDown = ctx->event.type == InputEvent::Type::MouseDown
				|| !ctx->settings.services.isMouseButtonDownNow
				|| ctx->settings.services.isMouseButtonDownNow(MouseButton::Left);

			if (ctx->event.type == InputEvent::Type::MouseUp
				|| ctx->event.type == InputEvent::Type::WindowLostFocus
				|| !mouseDown)
			{
				cancelOverlayToolbarPendingDrag();
			}
			else if (ctx->overlayToolbars.pendingDragStartMouse.getDistance(ctx->mousePosition) >= st.dragStartDistance * ctx->scale)
			{
				toolbar->dragging = true;
				toolbar->dockZone = OverlayDockZone::Floating;
				toolbar->dragStartMousePos = ctx->overlayToolbars.pendingDragStartMouse;

				OverlayToolbarLayout dragLayout = toolbarEffectiveLayout(toolbar);
				f32 dragInitW = toolbar->useCustomSize
					? toolbar->customSize.x
					: std::max(thickness, measureToolbarCrossSize(toolbar, dragLayout));
				f32 dragInitH = toolbar->useCustomSize ? toolbar->customSize.y : thickness;
				toolbar->rect = { toolbar->rect.x, toolbar->rect.y, dragInitW, dragInitH };

				if (toolbar->collapsed)
				{
					auto& state = ctx->theme->getElement(WidgetElementId::MenuBarBody).normalState();
					f32 titleW = (state.font ? state.font->computeTextSize(toolbar->title.c_str()).width : 0.0f) + padding * 4.0f;
					if (dragLayout == OverlayToolbarLayout::Vertical)
					{
						toolbar->rect.width = thickness + padding * 2.0f;
						toolbar->rect.height = std::max(titleW, thickness);
					}
					else
					{
						toolbar->rect.width = std::max(titleW, thickness);
						toolbar->rect.height = thickness;
					}
				}
				else
				{
					Point content = layoutToolbarElements(toolbar, dragLayout);
					if (toolbar->useCustomSize)
					{
						toolbar->rect.width = toolbar->customSize.x;
						toolbar->rect.height = toolbar->customSize.y;
					}
					else
					{
						toolbar->rect.width = std::max(content.x, thickness);
						toolbar->rect.height = std::max(content.y, thickness);
					}
				}

				toolbar->dragStartToolbarPos = { toolbar->rect.x, toolbar->rect.y };
				ctx->widget.captureId = ctx->overlayToolbars.dragCaptureId;
				ctx->widget.hoveredId = ctx->overlayToolbars.dragCaptureId;
				windowSetCapture();
				ctx->overlayToolbars.pendingDrag = false;
				forceRepaint();
			}
		}
	}

	ctx->renderer.popClipRect();

	// the dropdown popup must be drawn after the toolbar clip is popped
	if (openDropdownElement)
		drawToolbarDropdownPopup(toolbar, openDropdownElement);

	for (auto onClick : pendingClicks)
		onClick();

	for (auto& toggle : pendingToggles)
		toggle.callback(toggle.value);

	ctx->overlayToolbars.currentToolbar = nullptr;
}

bool overlayToolbarButton(const char* elementId, const char* label, HImage icon, void (*onClick)(), const char* tooltip)
{
	if (!ctx || !ctx->overlayToolbars.currentToolbar)
		return false;

	ctx->overlayToolbars.currentToolbar->elements.push_back({});
	auto& e = ctx->overlayToolbars.currentToolbar->elements.back();
	e.type = OverlayToolbarElementType::Button;
	e.id = elementId ? elementId : "";
	e.label = label ? label : "";
	e.icon = icon;
	e.onClick = onClick;
	if (tooltip)
		e.tooltip = tooltip;

	return false;
}

bool overlayToolbarToggle(const char* elementId, const char* label, HImage iconOff, HImage iconOn, bool* toggleValue, void (*onToggle)(bool), const char* tooltip)
{
	if (!ctx || !ctx->overlayToolbars.currentToolbar)
		return false;

	ctx->overlayToolbars.currentToolbar->elements.push_back({});
	auto& e = ctx->overlayToolbars.currentToolbar->elements.back();
	e.type = OverlayToolbarElementType::Toggle;
	e.id = elementId ? elementId : "";
	e.label = label ? label : "";
	e.icon = iconOff;
	e.iconOn = iconOn;
	e.toggleValue = toggleValue;
	e.onToggle = onToggle;
	if (tooltip)
		e.tooltip = tooltip;

	return false;
}

void overlayToolbarDropdown(const char* elementId, const char** items, u32 itemCount, i32* selectedIndex, void (*onSelect)(i32), HImage icon, const char* tooltip)
{
	if (!ctx || !ctx->overlayToolbars.currentToolbar)
		return;

	ctx->overlayToolbars.currentToolbar->elements.push_back({});
	auto& e = ctx->overlayToolbars.currentToolbar->elements.back();
	e.type = OverlayToolbarElementType::Dropdown;
	e.id = elementId ? elementId : "";
	e.items = items;
	e.itemCount = itemCount;
	e.selectedIndex = selectedIndex;
	e.onSelect = onSelect;
	e.icon = icon;
	if (tooltip)
		e.tooltip = tooltip;
}

void overlayToolbarSeparator()
{
	if (!ctx || !ctx->overlayToolbars.currentToolbar)
		return;

	ctx->overlayToolbars.currentToolbar->elements.push_back({});
	auto& e = ctx->overlayToolbars.currentToolbar->elements.back();
	e.type = OverlayToolbarElementType::Separator;
	e.id = "separator";
}

void overlayToolbarSpace()
{
	if (!ctx || !ctx->overlayToolbars.currentToolbar)
		return;

	ctx->overlayToolbars.currentToolbar->elements.push_back({});
	auto& e = ctx->overlayToolbars.currentToolbar->elements.back();
	e.type = OverlayToolbarElementType::Space;
	e.id = "space";
}

void overlayToolbarGrip()
{
	if (!ctx || !ctx->overlayToolbars.currentToolbar)
		return;

	ctx->overlayToolbars.currentToolbar->elements.push_back({});
	auto& e = ctx->overlayToolbars.currentToolbar->elements.back();
	e.type = OverlayToolbarElementType::Grip;
	e.id = "grip";
}

void overlayToolbarSetGridAlignment(bool enable, f32 gridSize)
{
	if (!ctx || !ctx->overlayToolbars.currentToolbar)
		return;
	ctx->overlayToolbars.currentToolbar->snapToGrid = enable;
	ctx->overlayToolbars.currentToolbar->gridSize = gridSize;
}

void overlayToolbarSetCustomSize(const Point& size, bool useCustomSize)
{
	if (!ctx || !ctx->overlayToolbars.currentToolbar)
		return;
	ctx->overlayToolbars.currentToolbar->useCustomSize = useCustomSize;
	ctx->overlayToolbars.currentToolbar->customSize = size;
}

Rect overlayToolbarGetDockZoneRect(const Rect& viewportRect, OverlayDockZone zone, f32 toolbarThickness)
{
	if (!ctx)
		return Rect();

	f32 topInset = 0, bottomInset = 0;
	if (zone == OverlayDockZone::LeftToolbar || zone == OverlayDockZone::RightToolbar)
	{
		f32 stripX = (zone == OverlayDockZone::LeftToolbar) ? viewportRect.x : viewportRect.right() - toolbarThickness;
		f32 stripRight = stripX + toolbarThickness;

		for (auto& toolbar : ctx->overlayToolbars.toolbars)
		{
			if (!toolbar.visible || toolbar.dragging)
				continue;

			// a toolbar that has not been laid out yet is assumed to span the
			// whole edge, it is only a first frame fallback
			bool overlapsStrip = toolbar.rect.width <= 0
				|| (toolbar.rect.right() > stripX && toolbar.rect.x < stripRight);

			if (!overlapsStrip)
				continue;

			if (toolbar.dockZone == OverlayDockZone::TopToolbar)
				topInset = std::max(topInset, std::max(toolbar.rect.height, toolbarThickness));
			else if (toolbar.dockZone == OverlayDockZone::BottomToolbar)
				bottomInset = std::max(bottomInset, std::max(toolbar.rect.height, toolbarThickness));
		}
	}

	switch (zone)
	{
	case OverlayDockZone::TopToolbar:
		return { viewportRect.x, viewportRect.y, viewportRect.width, toolbarThickness };
	case OverlayDockZone::BottomToolbar:
		return { viewportRect.x, viewportRect.bottom() - toolbarThickness, viewportRect.width, toolbarThickness };
	case OverlayDockZone::LeftToolbar:
		return { viewportRect.x, viewportRect.y + topInset, toolbarThickness, std::max(viewportRect.height - topInset - bottomInset, 0.0f) };
	case OverlayDockZone::RightToolbar:
		return { viewportRect.right() - toolbarThickness, viewportRect.y + topInset, toolbarThickness, std::max(viewportRect.height - topInset - bottomInset, 0.0f) };
	default:
		return Rect();
	}
}

bool overlayToolbarPointInDockZone(const Rect& viewportRect, const Point& pt, OverlayDockZone zone, f32 toolbarThickness)
{
	if (zone == OverlayDockZone::Floating)
		return viewportRect.contains(pt);
	return overlayToolbarGetDockZoneRect(viewportRect, zone, toolbarThickness).contains(pt);
}

bool overlayToolbarContainsPoint(const Point& viewportPoint)
{
	if (!ctx)
		return false;

	for (auto& toolbar : ctx->overlayToolbars.toolbars)
	{
		bool pendingDragOnToolbar = ctx->overlayToolbars.pendingDrag
			&& ctx->overlayToolbars.activeToolbarId == (WidgetId)&toolbar;

		if (toolbar.visible && (toolbar.dragging || pendingDragOnToolbar))
			return true;
	}

	Point screenPos = { ctx->overlayToolbars.viewportRect.x + viewportPoint.x, ctx->overlayToolbars.viewportRect.y + viewportPoint.y };
	for (auto& toolbar : ctx->overlayToolbars.toolbars)
	{
		if (!toolbar.visible)
			continue;

		if (toolbar.rect.contains(screenPos))
			return true;

		if (toolbar.openDropdownRect.contains(screenPos))
			return true;
	}
	return false;
}

void overlayToolbarSetFloatingPosition(const Point& pos)
{
	if (!ctx || !ctx->overlayToolbars.currentToolbar || ctx->overlayToolbars.currentToolbar->dragPositionUpdated)
		return;

	OverlayToolbar* toolbar = ctx->overlayToolbars.currentToolbar;

	// the caller usually feeds back the value from overlayToolbarGetFloatingPosition,
	// only an actual external change resets the relative edge anchor
	bool feedback = pos.x == toolbar->floatingLastGetPosition.x && pos.y == toolbar->floatingLastGetPosition.y;

	if (!feedback && (pos.x != toolbar->floatingPosition.x || pos.y != toolbar->floatingPosition.y))
	{
		toolbar->floatingPosition = pos;
		toolbar->floatingEdgeOffsetValid = false;
	}
}

Point overlayToolbarGetFloatingPosition()
{
	if (!ctx || !ctx->overlayToolbars.currentToolbar)
		return Point();

	Point pos = ctx->overlayToolbars.currentToolbar->floatingPosition;
	ctx->overlayToolbars.currentToolbar->floatingLastGetPosition = pos;
	return pos;
}

void overlayToolbarSetCollapsed(bool collapsed)
{
	if (!ctx || !ctx->overlayToolbars.currentToolbar)
		return;
	ctx->overlayToolbars.currentToolbar->collapsed = collapsed;
}

bool overlayToolbarIsCollapsed()
{
	if (!ctx || !ctx->overlayToolbars.currentToolbar)
		return false;
	return ctx->overlayToolbars.currentToolbar->collapsed;
}

}