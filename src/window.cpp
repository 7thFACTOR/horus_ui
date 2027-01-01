#include "context.h"
#include "docking.h"
#include "renderer.h"
#include "theme.h"
#include <algorithm>
#include <cmath>

namespace hui
{
// recreates the dock node a closed window was in, returning the node the window
// should be docked into, nullptr if the slot cannot be restored
static DockNode* windowRestoreDockSlot(const DockingState::HiddenWindowSlot& slot)
{
	auto parentIter = ctx->docking.dockNodeIdsMap.find(slot.parentNodeId);

	if (parentIter == ctx->docking.dockNodeIdsMap.end() || !parentIter->second)
		return nullptr;

	DockNode* parent = parentIter->second;

	// never split a chrome window (menu bar, toolbars), the slot is stale
	if (dockNodeHasChromeWindow(parent))
		return nullptr;

	DockNode* node = new DockNode();
	f32 fraction = std::clamp(slot.fraction, 0.05f, 0.95f);

	node->type = DockNode::Type::Tabs;
	node->parent = parent;
	node->nativeWindow = parent->nativeWindow;
	node->rect = parent->rect;
	ctx->docking.dockNodeIdsMap[node->id] = node;

	// the parent is still a split, put the node back at its index
	if (parent->type == DockNode::Type::Vertical || parent->type == DockNode::Type::Horizontal)
	{
		bool vertical = parent->type == DockNode::Type::Vertical;

		// make room by shrinking the siblings, then insert the node
		for (auto child : parent->children)
		{
			if (vertical)
				child->rect.height *= 1.0f - fraction;
			else
				child->rect.width *= 1.0f - fraction;
		}

		if (vertical)
			node->rect.height = parent->rect.height * fraction;
		else
			node->rect.width = parent->rect.width * fraction;

		u32 index = std::min<u32>(slot.index, (u32)parent->children.size());

		parent->children.insert(parent->children.begin() + index, node);

		return node;
	}

	// the parent turned into a leaf when the node was removed, split it again around
	// its remaining content
	parent->type = slot.verticalParent ? DockNode::Type::Vertical : DockNode::Type::Horizontal;

	if (parent->type == DockNode::Type::Vertical)
		node->rect.height = parent->rect.height * fraction;
	else
		node->rect.width = parent->rect.width * fraction;

	if (!parent->windows.empty())
	{
		DockNode* relocated = new DockNode();

		relocated->type = DockNode::Type::Tabs;
		relocated->parent = parent;
		relocated->nativeWindow = parent->nativeWindow;
		relocated->rect = parent->rect;
		relocated->selectedTabIndex = parent->selectedTabIndex;

		if (parent->type == DockNode::Type::Vertical)
			relocated->rect.height = parent->rect.height - node->rect.height;
		else
			relocated->rect.width = parent->rect.width - node->rect.width;

		relocated->windows = parent->windows;
		ctx->docking.dockNodeIdsMap[relocated->id] = relocated;

		for (auto wnd : relocated->windows)
		{
			wnd->dockNode = relocated;
			ctx->docking.windowsDockNodeAssignments[wnd->id] = relocated->id;
		}

		parent->windows.clear();
		parent->children.push_back(relocated);
	}

	if (slot.index == 0)
		parent->children.insert(parent->children.begin(), node);
	else
		parent->children.push_back(node);

	return node;
}

bool windowBegin(const char* id, const char* title, Rect* initialRect, HImage img)
{
	if (!id)
		return false;

	Window* wnd = nullptr;
	auto iterWnd = ctx->docking.windows.find(id);
	bool wasClosed = ctx->docking.hiddenWindows.count(id) > 0;
	auto flags = ctx->nextWindowFlags;
	auto fixedSize = ctx->nextWindowSize;

	ctx->nextWindowFlags = WindowFlags::None;
	ctx->nextWindowSize = { 0, 0 };

	// if there is no window created, create one
	if (iterWnd == ctx->docking.windows.end() && !wasClosed)
	{
		// find docking info if there is anything there yet
		auto iter = ctx->docking.windowsDockNodeAssignments.find(id);
		DockNode* parentNode = nullptr;

		if (iter != ctx->docking.windowsDockNodeAssignments.end())
		{
			auto mapIter = ctx->docking.dockNodeIdsMap.find(iter->second);
			if (mapIter != ctx->docking.dockNodeIdsMap.end())
				parentNode = mapIter->second;
		} else {
			parentNode = nullptr;
		}

		// the dock node of the window was removed when the window was closed, recreate
		// it in the remembered slot so the window docks back where it was
		auto slotIter = ctx->docking.hiddenWindowSlots.find(id);
		bool restoreAsFloating = false;

		if (!parentNode && slotIter != ctx->docking.hiddenWindowSlots.end())
		{
			if (slotIter->second.parentNodeId)
			{
				parentNode = windowRestoreDockSlot(slotIter->second);

				if (!parentNode && slotIter->second.floating)
					restoreAsFloating = true;
			}
			else
				restoreAsFloating = true;
		}

		ctx->docking.hiddenWindowSlots.erase(id);

		// a window with no remembered place docks into the dock area by default
		if (!parentNode && !restoreAsFloating)
			parentNode = dockNodeGetDefaultDockTarget();

		if (parentNode)
			ctx->docking.windowsDockNodeAssignments[id] = parentNode->id;
		else if (restoreAsFloating)
			ctx->docking.windowsDockNodeAssignments.erase(id);

		// reopen the window where it was when it was closed
		Rect rememberedRect;
		auto iterRect = ctx->docking.closedWindowsRects.find(id);

		if (!initialRect && iterRect != ctx->docking.closedWindowsRects.end())
		{
			rememberedRect = iterRect->second;
			initialRect = &rememberedRect;
		}

		wnd = windowCreateInternal(id, parentNode, parentNode ? DockType::AsTab : DockType::None, title ? title : "", initialRect, 0, img);

		if (!wnd)
			return false;

		wnd->id = id;
	}
	else
	{
		if (wasClosed)
		{
			return false;
		}

		wnd = ctx->docking.windows[id];
		wnd->image = img;

		// the caller owns the title every frame, so a layout saved with a stale
		// title (for example the window id) is corrected on the next begin
		if (title && wnd->title != title)
			wnd->title = title;
	}

	auto oldFlags = wnd->flags;
	auto oldFixedSize = wnd->fixedSize;
	wnd->flags = flags;
	wnd->fixedSize = fixedSize;

	// when tab visibility or the fixed size changes, recompute the layout so the client rect and dock node sizes update
	if (!!(flags & WindowFlags::NoTab) != !!(oldFlags & WindowFlags::NoTab)
		|| fixedSize.x != oldFixedSize.x
		|| fixedSize.y != oldFixedSize.y)
	{
		dockNodeLayoutRecalculate();
	}

	if (ctx->event.type == InputEvent::Type::WindowClose)
	{
		// close the OS window and every tab inside its root dock node
		if (wnd->dockNode
			&& ctx->event.window == wnd->dockNode->nativeWindow
			&& !wnd->dockNode->parent
			&& wnd->dockNode->children.empty())
		{
			auto windows = wnd->dockNode->windows;

			for (auto window : windows)
			{
				windowHideInternal(window);
				ctx->docking.windowsToDelete.insert(window);
			}

			ctx->docking.nativeWindowsToDelete.insert(wnd->dockNode->nativeWindow);
			ctx->docking.dockNodesToDelete.insert(wnd->dockNode);

			return false;
		}
	}

	if (!wnd->dockNode)
		return false;

	if (wnd->dockNode->type == DockNode::Type::Tabs 
		&& wnd->dockNode->selectedTabIndex != wnd->dockNode->getWindowIndex(wnd)
		&& !wnd->dockingNow)
	{
		return false;
	}
	
	ctx->currentWindow = wnd;
	nativeWindowSetCurrent(wnd->dockNode->nativeWindow);	
	ctx->renderer.begin();
	auto rc = wnd->clientRect;

	if (!(flags & WindowFlags::Transparent))
	{
		auto& windowElem = ctx->theme->getElement(WidgetElementId::WindowBody).normalState();

		ctx->renderer.cmdSetColor(windowElem.color);

		f32 topBorderPx = windowElem.border * ctx->scale;
		bool hasTabBar = wnd->dockNode
			&& !(wnd->dockNode->windows.size() == 1 && !!(wnd->flags & WindowFlags::NoTab));

		if (topBorderPx > 0.0f && hasTabBar)
		{
			// draw the body shifted up by its top border and clip that border away,
			// so the window background meets the tabs without a line on top
			Rect bodyRect = rc;
			bodyRect.y -= topBorderPx;
			bodyRect.height += topBorderPx;

			ctx->renderer.pushClipRect(rc, false);
			ctx->renderer.cmdDrawImageBordered(windowElem.image, windowElem.border, bodyRect, ctx->scale);
			ctx->renderer.popClipRect();
		}
		else
		{
			ctx->renderer.cmdDrawImageBordered(windowElem.image, windowElem.border, rc, ctx->scale);
		}
	}
	
	auto style = ctx->theme->getElement(WidgetElementId::WindowBody).currentStyle;
	
	Point padding = {
		style->getParameter("paddingX", 5),
		style->getParameter("paddingY", 5) };

	if (!!(flags & WindowFlags::NoPadding))
	{
		padding = { 0, 0 };
	}

	paddingPush(PaddingType::Layout, padding);
	layoutBegin(rc);
	idPush((void*)wnd);

	return true;
}

void windowEnd()
{
	idPop();
	layoutEnd();
	paddingPop(PaddingType::Layout);
	ctx->renderer.end();
}

void windowSetVisible(const char* windowId, bool visible)
{
	if (!windowId)
		return;

	if (!visible)
	{
		// hiding is idempotent while the window waits for deferred deletion
		if (ctx->docking.hiddenWindows.count(windowId))
			return;

		auto iter = ctx->docking.windows.find(windowId);

		if (iter == ctx->docking.windows.end())
		{
			ctx->docking.hiddenWindows.insert(windowId);
			return;
		}

		Window* wnd = iter->second;

		windowHideInternal(wnd);

		// remove the window from the live dock tree immediately so tabs, selected-tab
		// checks and state serialization exclude it, while deletion itself stays deferred
		// and showing the window again in the same frame restores its exact slot
		DockingState::PendingHiddenWindow pending;
		DockNode* node = wnd->dockNode;

		if (node)
		{
			auto& order = ctx->docking.pendingHideOrders[node];

			if (order.empty())
				order = node->windows;

			size_t tabIndex = node->getWindowIndex(wnd);

			if (tabIndex != (size_t)-1)
				pending.tabIndex = (u32)tabIndex;

			pending.selectedTabIndex = node->selectedTabIndex;
			pending.node = node;
			node->removeWindow(wnd);
		}

		ctx->docking.pendingHideWindows[wnd] = pending;
	}
	else
	{
		auto iter = ctx->docking.hiddenWindows.find(windowId);

		if (iter != ctx->docking.hiddenWindows.end())
		{
			ctx->docking.hiddenWindows.erase(iter);
		}

		auto wndIter = ctx->docking.windows.find(windowId);

		if (wndIter != ctx->docking.windows.end())
		{
			auto pendingIter = ctx->docking.pendingHideWindows.find(wndIter->second);

			if (pendingIter != ctx->docking.pendingHideWindows.end())
			{
				const auto pending = pendingIter->second;
				Window* wnd = wndIter->second;

				if (pending.node)
				{
					size_t insertIndex = std::min<size_t>(pending.tabIndex, pending.node->windows.size());
					auto orderIter = ctx->docking.pendingHideOrders.find(pending.node);

					if (orderIter != ctx->docking.pendingHideOrders.end())
					{
						const auto& order = orderIter->second;
						auto positionIter = std::find(order.begin(), order.end(), wnd);

						if (positionIter != order.end())
						{
							size_t position = (size_t)std::distance(order.begin(), positionIter);
							insertIndex = 0;

							for (Window* existing : pending.node->windows)
							{
								auto existingIter = std::find(order.begin(), order.end(), existing);

								if (existingIter != order.end() && (size_t)std::distance(order.begin(), existingIter) < position)
									insertIndex++;
							}
						}
					}

					pending.node->windows.insert(
						pending.node->windows.begin() + std::min(insertIndex, pending.node->windows.size()),
						wnd);
					wnd->dockNode = pending.node;
					pending.node->selectedTabIndex = std::min(
						pending.selectedTabIndex,
						pending.node->windows.empty() ? (size_t)0 : pending.node->windows.size() - 1);
				}

				ctx->docking.pendingHideWindows.erase(pendingIter);
				ctx->docking.hiddenWindowSlots.erase(windowId);
				ctx->docking.closedWindowsRects.erase(windowId);

				if (pending.node)
				{
					bool hasPendingForNode = false;

					for (const auto& entry : ctx->docking.pendingHideWindows)
					{
						if (entry.second.node == pending.node)
						{
							hasPendingForNode = true;
							break;
						}
					}

					if (!hasPendingForNode)
						ctx->docking.pendingHideOrders.erase(pending.node);
				}
			}
		}
	}
}

void windowApplyPendingHides()
{
	if (ctx->docking.pendingHideWindows.empty())
		return;

	std::vector<std::pair<Window*, DockingState::PendingHiddenWindow>> pending(
		ctx->docking.pendingHideWindows.begin(), ctx->docking.pendingHideWindows.end());
	ctx->docking.pendingHideWindows.clear();

	std::unordered_set<DockNode*> processedNodes;

	for (auto& entry : pending)
	{
		Window* wnd = entry.first;
		const auto& info = entry.second;

		if (!wnd)
			continue;

		auto iter = ctx->docking.windows.find(wnd->id);

		if (iter == ctx->docking.windows.end() || iter->second != wnd
			|| ctx->docking.hiddenWindows.count(wnd->id) == 0
			|| ctx->docking.windowsToDelete.count(wnd))
		{
			continue;
		}

		DockNode* node = info.node;

		if (node && processedNodes.insert(node).second)
		{
			// detach empty nodes from the tree before they are deleted, otherwise
			// dockNodeTabs would later dereference a freed window
			if (node->windows.empty() && node->id != ctx->docking.dockAreaNodeId)
			{
				if (!node->parent && node->createdByDockingSystem)
				{
					ctx->docking.dockNodesToDelete.insert(node);
					ctx->docking.nativeWindowsToDelete.insert(node->nativeWindow);
				}
				else
				{
					DockNode* removedNode = node->removeFromParent();
					ctx->docking.dockNodesToDelete.insert(removedNode);
				}
			}

			dockNodeLayoutRecalculate();
		}

		if (ctx->docking.focusedWindow == wnd)
			ctx->docking.focusedWindow = nullptr;

		ctx->docking.windowsToDelete.insert(wnd);
	}

	ctx->docking.pendingHideOrders.clear();
}

bool windowIsVisible(const char* windowId)
{
	if (!windowId)
		return false;

	return ctx->docking.hiddenWindows.count(windowId) == 0;
}

void windowSetNextFlags(WindowFlags flags)
{
	ctx->nextWindowFlags = flags;
}

void windowSetNextSize(f32 width, f32 height)
{
	if (!std::isfinite(width) || width < 0.0f)
		width = 0.0f;

	if (!std::isfinite(height) || height < 0.0f)
		height = 0.0f;

	ctx->nextWindowSize = { width, height };
}

void windowSetFocus(const char* windowId)
{
	if (!windowId)
		return;

	auto wndIter = ctx->docking.windows.find(windowId);

	if (wndIter == ctx->docking.windows.end())
	{
		return;
	}

	ctx->docking.focusedWindow = wndIter->second;

	// the window can be detached from its dock node while it is being hidden
	DockNode* dockNode = ctx->docking.focusedWindow->dockNode;

	if (!dockNode)
		return;

	// bring the focused window's tab to the front when it is docked
	size_t windowIndex = dockNode->getWindowIndex(ctx->docking.focusedWindow);

	if (windowIndex != (size_t)-1)
		dockNode->selectedTabIndex = windowIndex;

	// change the title of the native window to the window tab title, but only if the native window was created automatically by the docking system, do not change title of a native window created by the user

	auto iter = ctx->docking.rootNativeWindowDockNodes.find(dockNode->nativeWindow);

	if (iter != ctx->docking.rootNativeWindowDockNodes.end())
	{
		if (iter->second->createdByDockingSystem)
		{
			ctx->settings.services.setWindowTitle(dockNode->nativeWindow, ctx->docking.focusedWindow->title.c_str());
		}
	}
}

void windowDock(const char* windowId, const char* targetWindowId, DockType dockType, const Point* undockedWindowPos)
{
	if (!windowId)
		return;

	Window* wnd1 = nullptr;
	Window* wnd2 = nullptr;

	auto iterWnd = ctx->docking.windows.find(windowId);

	if (iterWnd != ctx->docking.windows.end())
	{
		wnd1 = iterWnd->second;
	}

	if (targetWindowId)
	{
		iterWnd = ctx->docking.windows.find(targetWindowId);
		
		if (iterWnd != ctx->docking.windows.end())
		{
			wnd2 = iterWnd->second;
		}
	}

	HUI_ASSERT(wnd1);

	if (wnd1)
	{
		windowDockInternal(wnd1, wnd2 ? wnd2->dockNode : nullptr, dockType, 0, undockedWindowPos);
	}
}

void windowDock(const char* windowId, const char* targetWindowId, DockType dockType)
{
	windowDock(windowId, targetWindowId, dockType, nullptr);
}

void windowUndock(const char* windowId, const Point& windowPos)
{
	windowDock(windowId, nullptr, DockType::Floating, &windowPos);
}

bool windowIsMouseOver()
{
	if (ctx->currentWindow && ctx->currentWindow->dockNode)
	{
		return ctx->currentWindow->dockNode->nativeWindow == ctx->lastHoveredNativeWindow;
	}

	return false;
}

void windowSetCapture()
{
	ctx->settings.services.setCapture(
		ctx->currentWindow && ctx->currentWindow->dockNode
			? ctx->currentWindow->dockNode->nativeWindow
			: 0);
}

void windowReleaseCapture()
{
	// release both the OS capture and the widget capture, otherwise a widget that
	// was not drawn on mouse up (e.g. a virtualized list row) keeps blocking input
	ctx->widget.captureId = 0;
	ctx->settings.services.releaseCapture();
}

Rect windowGetClientRect()
{
	if (!ctx->currentWindow) return {};
	return ctx->currentWindow->clientRect;
}	

Rect windowGetClientRectByWindowId(const char* windowId)
{
	if (!windowId)
		return {};

	auto iter = ctx->docking.windows.find(windowId);

	if (iter == ctx->docking.windows.end()) return {};

	return (*iter).second->clientRect;
}

}