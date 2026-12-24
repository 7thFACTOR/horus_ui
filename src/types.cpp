#include "types.h"
#include "context.h"
#include "docking.h"
#include <cstring>

namespace hui
{
constexpr size_t writeGrowSize = 1024;

// recursively gathers a dock node, its tab windows and all child nodes so each
// object can be released exactly once during teardown
static void collectDockNodeObjects(DockNode* node, std::unordered_set<DockNode*>& nodes, std::unordered_set<Window*>& windows)
{
	if (!node)
		return;

	nodes.insert(node);

	for (auto& wnd : node->windows)
		windows.insert(wnd);

	for (auto& child : node->children)
		collectDockNodeObjects(child, nodes, windows);
}

DockingState::~DockingState()
{
	// collect every reachable window and dock node, including the ones already
	// scheduled for deferred deletion, then free each one once
	std::unordered_set<Window*> windowsToDestroy = windowsToDelete;
	std::unordered_set<DockNode*> dockNodesToDestroy = dockNodesToDelete;

	for (auto& wnd : windows)
		windowsToDestroy.insert(wnd.second);

	for (auto& pair : rootNativeWindowDockNodes)
		collectDockNodeObjects(pair.second, dockNodesToDestroy, windowsToDestroy);

	// gather native windows before deleting the window and dock node objects
	std::unordered_set<HNativeWindow> nativeWindowsToDestroy;

	if (ctx)
	{
		for (auto& pair : rootNativeWindowDockNodes)
			if (pair.first)
				nativeWindowsToDestroy.insert(pair.first);

		for (auto nativeWindow : nativeWindowsToDelete)
			if (nativeWindow)
				nativeWindowsToDestroy.insert(nativeWindow);

		if (dragIndicatorNativeWindow)
			nativeWindowsToDestroy.insert(dragIndicatorNativeWindow);

		for (auto nativeWindow : ctx->nativeWindows)
			if (nativeWindow)
				nativeWindowsToDestroy.insert(nativeWindow);

		for (auto& pair : windows)
		{
			Window* wnd = pair.second;

			if (wnd && wnd->dockNode && wnd->dockNode->nativeWindow)
				nativeWindowsToDestroy.insert(wnd->dockNode->nativeWindow);
		}
	}

	for (auto& wnd : windowsToDestroy)
		delete wnd;

	for (auto& node : dockNodesToDestroy)
		delete node;

	// the native windows themselves are owned by the platform services
	if (ctx)
	{
		for (auto nativeWindow : nativeWindowsToDestroy)
		{
			ctx->renderer.windowContextRemove(nativeWindow);
			ctx->settings.services.destroyWindow(nativeWindow);
		}
	}
}

bool MemoryStream::beginWrite()
{
	currentMode = Mode::Write;
	currentOffset = 0;
	this->data.clear();
	return true;
}

bool MemoryStream::beginRead(const u8* data, size_t dataSize)
{
	if (!data && dataSize > 0)
		return false;

	currentOffset = 0;
	this->data.clear();

	if (dataSize > 0)
		this->data.insert(this->data.end(), data, data + dataSize);

	currentMode = Mode::Read;

	return true;
}

void MemoryStream::writeData(const u8* data, size_t dataSize)
{
	if (!data)
		return;

	if (dataSize > this->data.max_size() - this->data.size())
		return;

	const size_t newSize = this->data.size() + dataSize;

	if (this->data.capacity() < newSize)
	{
		size_t reserveSize = newSize;

		if (writeGrowSize <= this->data.max_size() - newSize)
			reserveSize = newSize + writeGrowSize;

		this->data.reserve(reserveSize);
	}

	this->data.insert(this->data.end(), data, data + dataSize);
}

bool MemoryStream::readData(u8* outData, size_t dataSize)
{
	if (!outData && dataSize > 0)
		return false;

	if (currentOffset > data.size() || dataSize > data.size() - currentOffset)
	{
		// out of buffer
		return false;
	}

	if (dataSize > 0)
		std::memcpy(outData, &data[currentOffset], dataSize);

	currentOffset += dataSize;

	return true;
}

}