#include <float.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <algorithm>
#include <chrono>
#include <cmath>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <unordered_map>
#include <utility>
#include <vector>

#ifdef _WINDOWS
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#endif

#if defined(_LINUX) || defined(__APPLE__)
#include <pthread.h>
#endif

#include "context.h"
#include "theme.h"
#include "renderer.h"
#include "font.h"
#include "util.h"

namespace hui
{
using PerfProfilerClock = std::chrono::steady_clock;

static constexpr u32 perfProfilerToolbarButtonMaxCount = 6;

struct PerfProfilerToolbarButton
{
	PerfProfilerAction action;
	Rect rect;
	const char* label;
	bool active;
};

struct PerfProfilerLane
{
	u64 threadId = 0;
	std::string name;
	std::vector<u32> blocks;
	u32 maxDepth = 0;
	f32 top = 0.0f;
	f32 height = 0.0f;
};

static f64 perfProfilerNow()
{
	return std::chrono::duration<f64>(PerfProfilerClock::now().time_since_epoch()).count();
}

static std::string& perfProfilerThreadNameStorage()
{
	static thread_local std::string name;

	return name;
}

static std::string perfProfilerOsThreadName()
{
#ifdef _WINDOWS
	typedef HRESULT(WINAPI* GetThreadDescriptionFunc)(HANDLE, PWSTR*);

	HMODULE kernel = GetModuleHandleW(L"kernel32.dll");
	GetThreadDescriptionFunc getThreadDescription = kernel
		? (GetThreadDescriptionFunc)GetProcAddress(kernel, "GetThreadDescription")
		: nullptr;

	if (getThreadDescription)
	{
		PWSTR description = nullptr;

		if (SUCCEEDED(getThreadDescription(GetCurrentThread(), &description)) && description)
		{
			char utf8Name[256] = { 0 };
			int len = WideCharToMultiByte(CP_UTF8, 0, description, -1, utf8Name, sizeof(utf8Name), nullptr, nullptr);

			LocalFree(description);

			if (len > 1)
				return utf8Name;
		}
	}
#elif defined(_LINUX) || defined(__APPLE__)
	char posixName[64] = { 0 };

	if (pthread_getname_np(pthread_self(), posixName, sizeof(posixName)) == 0 && posixName[0])
		return posixName;
#endif

	return {};
}

static u64 perfProfilerCurrentThreadId()
{
#ifdef _WINDOWS
	return (u64)GetCurrentThreadId();
#else
	return (u64)std::hash<std::thread::id>{}(std::this_thread::get_id());
#endif
}

static const char* perfProfilerCurrentThreadName()
{
	auto& name = perfProfilerThreadNameStorage();

	if (name.empty())
	{
		name = perfProfilerOsThreadName();

		if (name.empty())
			name = "Thread " + std::to_string(perfProfilerCurrentThreadId());
	}

	return name.c_str();
}

static void perfProfilerFinishFrameLocked(PerfProfilerCaptureState& capture)
{
	if (!capture.frameOpen)
		return;

	f64 now = perfProfilerNow();
	PerfProfilerFrame frame = std::move(capture.currentFrame);

	for (auto& openThread : capture.openBlocks)
	{
		for (auto& openBlock : openThread.second)
		{
			if (openBlock.blockIndex < frame.blocks.size())
				frame.blocks[openBlock.blockIndex].duration = (f32)std::max(now - openBlock.startTime, 0.0);
		}
	}

	capture.openBlocks.clear();
	frame.duration = (f32)std::max(now - capture.frameStartTime, 0.0);

	for (auto& block : frame.blocks)
		frame.duration = std::max(frame.duration, block.start + block.duration);

	u32 maxFinishedFrames = std::max(capture.maxFinishedFrames, 1u);

	capture.finishedFrames.push_back(std::move(frame));

	while (capture.finishedFrames.size() > maxFinishedFrames)
		capture.finishedFrames.pop_front();

	capture.currentFrame = PerfProfilerFrame();
	capture.frameOpen = false;
	capture.autoFrame = false;
}

static void perfProfilerStartFrameLocked(PerfProfilerCaptureState& capture, const char* name, f64 now, bool autoFrame)
{
	if (capture.frameOpen)
		perfProfilerFinishFrameLocked(capture);

	capture.frameOpen = true;
	capture.autoFrame = autoFrame;
	capture.currentContextFrame = ctx ? ctx->frameCount.load(std::memory_order_relaxed) : 0;
	capture.frameStartTime = now;
	capture.currentFrame = PerfProfilerFrame();
	capture.currentFrame.number = capture.nextFrameNumber++;
	capture.currentFrame.name = name && name[0] ? name : "Frame";
	capture.currentFrame.timestamp = now;
}

static void perfProfilerCloseStaleAutoFrameLocked(PerfProfilerCaptureState& capture)
{
	if (capture.frameOpen && capture.autoFrame && ctx
		&& capture.currentContextFrame != ctx->frameCount.load(std::memory_order_relaxed))
	{
		perfProfilerFinishFrameLocked(capture);
	}
}

static u32 perfProfilerFrameBlockLimit(PerfProfilerCaptureState& capture)
{
	return std::max(capture.maxBlocksPerFrame, 1u);
}

static void perfProfilerSyncSettingsLocked(PerfProfilerCaptureState& capture)
{
	if (!ctx)
		return;

	capture.maxFinishedFrames = std::max(ctx->settings.perfProfiler.maxFinishedFrames, 1u);
	capture.maxBlocksPerFrame = std::max(ctx->settings.perfProfiler.maxBlocksPerFrame, 1u);
}

void perfProfilerFrameBegin(const char* name)
{
	if (!ctx)
		return;

	auto& capture = ctx->perfProfiler;
	f64 now = perfProfilerNow();
	std::lock_guard<std::mutex> lock(capture.mutex);
	perfProfilerSyncSettingsLocked(capture);

	perfProfilerStartFrameLocked(capture, name, now, false);
}

void perfProfilerFrameEnd()
{
	if (!ctx)
		return;

	auto& capture = ctx->perfProfiler;
	std::lock_guard<std::mutex> lock(capture.mutex);
	perfProfilerSyncSettingsLocked(capture);

	perfProfilerFinishFrameLocked(capture);
}

void perfProfilerBegin(const char* name, const Color& color, const char* file, u32 line)
{
	if (!ctx)
		return;

	f64 now = perfProfilerNow();
	u64 threadId = perfProfilerCurrentThreadId();
	const char* threadName = perfProfilerCurrentThreadName();
	auto& capture = ctx->perfProfiler;
	std::lock_guard<std::mutex> lock(capture.mutex);

	perfProfilerCloseStaleAutoFrameLocked(capture);

	if (!capture.frameOpen)
		perfProfilerStartFrameLocked(capture, nullptr, now, true);

	auto& blocks = capture.currentFrame.blocks;
	auto& stack = capture.openBlocks[threadId];

	if (blocks.size() >= perfProfilerFrameBlockLimit(capture))
	{
		// keep the begin/end pairing intact even when the frame is full
		PerfProfilerOpenBlock openBlock;

		openBlock.blockIndex = ~0u;
		openBlock.startTime = now;
		stack.push_back(openBlock);
		return;
	}

	PerfProfilerBlock block;

	block.name = name && name[0] ? name : "Unnamed";
	block.file = file ? file : "";
	block.threadName = threadName;
	block.threadId = threadId;
	block.start = (f32)std::max(now - capture.frameStartTime, 0.0);
	block.depth = (u32)stack.size();
	block.line = line;
	block.color = color;

	PerfProfilerOpenBlock openBlock;
	openBlock.blockIndex = (u32)blocks.size();
	openBlock.startTime = now;

	blocks.push_back(std::move(block));
	stack.push_back(openBlock);
}

void perfProfilerEnd()
{
	if (!ctx)
		return;

	f64 now = perfProfilerNow();
	u64 threadId = perfProfilerCurrentThreadId();
	auto& capture = ctx->perfProfiler;
	std::lock_guard<std::mutex> lock(capture.mutex);

	auto openThread = capture.openBlocks.find(threadId);

	if (openThread == capture.openBlocks.end() || openThread->second.empty())
		return;

	PerfProfilerOpenBlock openBlock = openThread->second.back();

	openThread->second.pop_back();

	if (openBlock.blockIndex < capture.currentFrame.blocks.size())
		capture.currentFrame.blocks[openBlock.blockIndex].duration = (f32)std::max(now - openBlock.startTime, 0.0);

	if (openThread->second.empty())
		capture.openBlocks.erase(openThread);
}

void perfProfilerAddBlock(
	const char* name,
	f32 start,
	f32 duration,
	const char* threadName,
	i32 depth,
	const Color& color,
	const char* file,
	u32 line)
{
	if (!ctx)
		return;

	f64 now = perfProfilerNow();
	u64 threadId = perfProfilerCurrentThreadId();
	const char* currentThreadName = perfProfilerCurrentThreadName();
	auto& capture = ctx->perfProfiler;
	std::lock_guard<std::mutex> lock(capture.mutex);

	perfProfilerCloseStaleAutoFrameLocked(capture);

	if (!capture.frameOpen)
		perfProfilerStartFrameLocked(capture, nullptr, now, true);

	auto& blocks = capture.currentFrame.blocks;

	if (blocks.size() >= perfProfilerFrameBlockLimit(capture))
		return;

	PerfProfilerBlock block;

	block.name = name && name[0] ? name : "Unnamed";
	block.file = file ? file : "";
	block.threadName = threadName && threadName[0] ? threadName : currentThreadName;
	block.threadId = threadName && threadName[0] ? hashString(threadName) : threadId;
	block.start = std::isfinite(start) ? std::max(start, 0.0f) : 0.0f;
	block.duration = std::isfinite(duration) ? std::max(duration, 0.0f) : 0.0f;
	block.depth = depth >= 0 ? (u32)depth : 0;
	block.line = line;
	block.color = color;

	blocks.push_back(std::move(block));
}

void perfProfilerSetThreadName(const char* name)
{
	auto& storage = perfProfilerThreadNameStorage();

	storage = name ? name : "";
}

const char* perfProfilerGetThreadName()
{
	return perfProfilerCurrentThreadName();
}

void perfProfilerClear()
{
	if (!ctx)
		return;

	auto& capture = ctx->perfProfiler;
	std::lock_guard<std::mutex> lock(capture.mutex);

	capture.finishedFrames.clear();
	capture.openBlocks.clear();
	capture.currentFrame = PerfProfilerFrame();
	capture.frameOpen = false;
	capture.autoFrame = false;
}

PerfProfilerScope::PerfProfilerScope(const char* name, const Color& color)
{
	perfProfilerBegin(name, color);
}

PerfProfilerScope::PerfProfilerScope(const char* name, const char* file, u32 line, const Color& color)
{
	perfProfilerBegin(name, color, file, line);
}

PerfProfilerScope::~PerfProfilerScope()
{
	perfProfilerEnd();
}

PerfProfilerFrameScope::PerfProfilerFrameScope(const char* name)
{
	perfProfilerFrameBegin(name);
}

PerfProfilerFrameScope::~PerfProfilerFrameScope()
{
	perfProfilerFrameEnd();
}

static void perfProfilerApplyThemeColors(PerfProfilerSettings& settings)
{
	auto& bodyElem = ctx->theme->getElement(WidgetElementId::PerfProfilerBody);
	auto* bodyStyle = bodyElem.currentStyle;

	if (bodyStyle)
	{
		settings.backgroundColor = bodyStyle->getColorParameter("backgroundColor", settings.backgroundColor);
		settings.threadListColor = bodyStyle->getColorParameter("threadListColor", settings.threadListColor);
		settings.headerColor = bodyStyle->getColorParameter("headerColor", settings.headerColor);
		settings.gridColor = bodyStyle->getColorParameter("gridColor", settings.gridColor);
		settings.gridStrongColor = bodyStyle->getColorParameter("gridStrongColor", settings.gridStrongColor);
		settings.dimTextColor = bodyStyle->getColorParameter("dimTextColor", settings.dimTextColor);
	}

	settings.textColor = bodyElem.normalState().textColor;
}

static Color perfProfilerHashColor(const char* text)
{
	u64 hash = hashString(text ? text : "");
	f32 hue = (f32)(hash % 997) / 997.0f;

	return colorHueToRgb(hue, 1.0f);
}

static Color perfProfilerBlockColor(const PerfProfilerBlock& block, const PerfProfilerSettings& settings)
{
	Color color = block.color.a > 0.001f ? block.color : perfProfilerHashColor(block.name.c_str());
	f32 darkness = (1.0f - std::max(0.0f, std::min(settings.blockColorDarkness, 0.9f))) * themeColorContrastFactor();

	return { color.r * darkness, color.g * darkness, color.b * darkness, color.a };
}

static void perfProfilerDrawText(
	Font* font,
	const char* text,
	const Rect& rect,
	const Color& color,
	HAlignType hAlign = HAlignType::Left,
	VAlignType vAlign = VAlignType::Center)
{
	if (!font || !text || !text[0])
		return;

	ctx->renderer.cmdSetFont(font);
	ctx->renderer.cmdSetColor(color);
	ctx->renderer.cmdDrawTextInBox(text, rect, hAlign, vAlign, true, true);
}

static void perfProfilerFormatTime(char* buffer, u32 bufferSize, f32 seconds, bool detailed)
{
	f64 value = seconds;
	f64 absValue = fabs(value);

	if (absValue >= 1.0)
		snprintf(buffer, bufferSize, detailed ? "%.3f s" : "%.2f s", value);
	else if (absValue >= 0.001)
		snprintf(buffer, bufferSize, detailed ? "%.3f ms" : "%.2f ms", value * 1000.0);
	else if (absValue >= 0.000001)
		snprintf(buffer, bufferSize, detailed ? "%.2f us" : "%.1f us", value * 1000000.0);
	else
		snprintf(buffer, bufferSize, "%.0f ns", value * 1000000000.0);
}

static f64 perfProfilerNiceStep(f64 rawStep)
{
	if (rawStep <= 0.0 || !std::isfinite(rawStep))
		return 0.001;

	f64 exponent = floor(log10(rawStep));
	f64 base = pow(10.0, exponent);
	f64 fraction = rawStep / base;
	f64 nice;

	if (fraction <= 1.0)
		nice = 1.0;
	else if (fraction <= 2.0)
		nice = 2.0;
	else if (fraction <= 5.0)
		nice = 5.0;
	else
		nice = 10.0;

	return nice * base;
}

static f32 perfProfilerFrameDuration(const PerfProfilerFrame& frame)
{
	f32 duration = frame.duration;

	for (auto& block : frame.blocks)
		duration = std::max(duration, block.start + block.duration);

	return std::max(duration, 0.000001f);
}

static i32 perfProfilerFindFrameIndex(const PerfProfilerState& state, u32 frameNumber)
{
	for (i32 i = (i32)state.frames.size() - 1; i >= 0; i--)
	{
		if (state.frames[i].number == frameNumber)
			return i;
	}

	return -1;
}

static i32 perfProfilerResolveSelectedFrame(PerfProfilerState& state)
{
	if (state.frames.empty())
	{
		state.selectedFrame = 0;
		return -1;
	}

	i32 frameIndex;

	if (state.followLatest)
	{
		frameIndex = (i32)state.frames.size() - 1;
	}
	else
	{
		frameIndex = perfProfilerFindFrameIndex(state, state.selectedFrame);

		if (frameIndex < 0)
			frameIndex = (i32)state.frames.size() - 1;
	}

	state.selectedFrame = state.frames[frameIndex].number;

	return frameIndex;
}

static bool perfProfilerNavigate(PerfProfilerState& state, i32 delta)
{
	if (state.frames.empty())
		return false;

	i32 currentIndex = perfProfilerResolveSelectedFrame(state);
	i32 lastIndex = (i32)state.frames.size() - 1;
	i32 targetIndex = std::max(0, std::min(lastIndex, currentIndex + delta));
	bool targetFollowsLatest = targetIndex == lastIndex;

	if (targetIndex == currentIndex && state.followLatest == targetFollowsLatest)
		return false;

	state.selectedFrame = state.frames[targetIndex].number;
	state.followLatest = targetFollowsLatest;

	return true;
}

bool perfProfilerAction(PerfProfilerState* state, PerfProfilerAction action)
{
	if (!state)
		return false;

	switch (action)
	{
	case PerfProfilerAction::PreviousFrame:
		return perfProfilerNavigate(*state, -1);

	case PerfProfilerAction::NextFrame:
		return perfProfilerNavigate(*state, 1);

	case PerfProfilerAction::LatestFrame:
		if (state->frames.empty())
			return false;

		state->followLatest = true;
		state->selectedFrame = state->frames.back().number;
		return true;

	case PerfProfilerAction::FitView:
		state->fitView = true;
		return true;

	case PerfProfilerAction::TogglePause:
		state->paused = !state->paused;
		return true;

	case PerfProfilerAction::Clear:
		state->frames.clear();
		state->selectedFrame = 0;
		state->selectedBlock = -1;
		state->followLatest = true;
		state->fitView = true;
		state->viewFrameNumber = 0;
		state->lastFrameNumber = 0;
		perfProfilerClear();
		return true;
	}

	return false;
}

static void perfProfilerEnsureFrameView(PerfProfilerState& state, const PerfProfilerFrame& frame, f32 minViewDuration)
{
	f32 frameDuration = perfProfilerFrameDuration(frame);

	if (state.viewFrameNumber != frame.number)
	{
		state.viewFrameNumber = frame.number;
		state.selectedBlock = -1;
	}

	if (state.fitView || state.viewDuration <= 0.0f)
	{
		state.viewStart = 0.0f;
		state.viewDuration = frameDuration;
	}

	state.viewDuration = std::max(minViewDuration, std::min(state.viewDuration, frameDuration));
	state.viewStart = std::max(0.0f, std::min(state.viewStart, frameDuration - state.viewDuration));
}

static f32 perfProfilerTimeToX(f64 time, f32 viewStart, f32 viewDuration, const Rect& rect)
{
	f64 safeDuration = std::max((f64)viewDuration, 0.000000001);

	return rect.x + (f32)((time - viewStart) / safeDuration) * rect.width;
}

static f64 perfProfilerXToTime(f32 x, f32 viewStart, f32 viewDuration, const Rect& rect)
{
	f32 safeWidth = std::max(rect.width, 1.0f);

	return viewStart + (f64)((x - rect.x) / safeWidth) * viewDuration;
}

static void perfProfilerBuildLanes(const PerfProfilerFrame& frame, std::vector<PerfProfilerLane>& lanes)
{
	std::unordered_map<u64, u32> laneIndices;

	lanes.clear();

	for (u32 blockIndex = 0; blockIndex < (u32)frame.blocks.size(); blockIndex++)
	{
		const PerfProfilerBlock& block = frame.blocks[blockIndex];
		auto laneIter = laneIndices.find(block.threadId);
		u32 laneIndex;

		if (laneIter == laneIndices.end())
		{
			laneIndex = (u32)lanes.size();
			laneIndices[block.threadId] = laneIndex;

			PerfProfilerLane lane;

			lane.threadId = block.threadId;
			lane.name = block.threadName.empty() ? "Thread" : block.threadName;
			lanes.push_back(std::move(lane));
		}
		else
		{
			laneIndex = laneIter->second;
		}

		lanes[laneIndex].blocks.push_back(blockIndex);
		lanes[laneIndex].maxDepth = std::max(lanes[laneIndex].maxDepth, block.depth);
	}
}

static u32 perfProfilerBuildToolbar(
	Font* font,
	const Rect& toolbarRect,
	const PerfProfilerState& state,
	f32 scale,
	PerfProfilerToolbarButton* buttons)
{
	struct Definition
	{
		PerfProfilerAction action;
		const char* label;
		bool active;
		f32 extraWidth;
	};

	Definition definitions[] = {
		{ PerfProfilerAction::PreviousFrame, "Prev", false, 0.0f },
		{ PerfProfilerAction::NextFrame, "Next", false, 0.0f },
		{ PerfProfilerAction::LatestFrame, "Latest", false, 0.0f },
		{ PerfProfilerAction::FitView, "Fit", false, 6.0f },
		{ PerfProfilerAction::TogglePause, state.paused ? "Resume" : "Pause", state.paused, 6.0f },
		{ PerfProfilerAction::Clear, "Clear", false, 10.0f },
	};

	f32 x = toolbarRect.x + 6.0f * scale;
	f32 buttonHeight = std::max(toolbarRect.height - 6.0f * scale, 1.0f);
	f32 y = toolbarRect.y + (toolbarRect.height - buttonHeight) * 0.5f;
	u32 count = 0;

	for (auto& definition : definitions)
	{
		FontTextSize textSize = font ? font->computeTextSize(definition.label) : FontTextSize();
		f32 width = std::max(textSize.width + 16.0f * scale, 34.0f * scale) + definition.extraWidth * scale;

		buttons[count].action = definition.action;
		buttons[count].rect = { x, y, width, buttonHeight };
		buttons[count].label = definition.label;
		buttons[count].active = definition.active;

		count++;
		x += width + 3.0f * scale;
	}

	return count;
}

static void perfProfilerDrawButton(
	Font* font,
	const Rect& rect,
	const char* label,
	bool active,
	bool hovered,
	bool pressed,
	const PerfProfilerSettings& settings)
{
	auto& buttonElem = ctx->theme->getElement(WidgetElementId::ButtonBody);
	ThemeElement::State* state = &buttonElem.normalState();

	if (pressed)
		state = &buttonElem.getState(WidgetStateType::Pressed);
	else if (hovered)
		state = &buttonElem.getState(WidgetStateType::Hovered);

	Color color = active ? settings.toolbarToggleColor : state->color;

	if (active && pressed)
		color = themeShadeColor(color, -0.08f);
	else if (active && hovered)
		color = themeShadeColor(color, 0.06f);

	ctx->renderer.cmdSetColor(color);
	ctx->renderer.cmdDrawImageBordered(state->image, state->border, rect, ctx->scale);
	perfProfilerDrawText(font, label, rect, active ? Color::white : state->textColor, HAlignType::Center, VAlignType::Center);
}

static const char* perfProfilerSourceName(const char* path)
{
	if (!path || !path[0])
		return "";

	const char* lastBackslash = strrchr(path, '\\');
	const char* lastSlash = strrchr(path, '/');
	const char* result = path;

	if (lastBackslash && lastBackslash + 1 > result)
		result = lastBackslash + 1;

	if (lastSlash && lastSlash + 1 > result)
		result = lastSlash + 1;

	return result;
}

static void perfProfilerFormatBlockInfo(char* buffer, u32 bufferSize, const PerfProfilerBlock& block, const char* prefix)
{
	char startText[32];
	char durationText[32];
	char sourceText[256] = { 0 };

	perfProfilerFormatTime(startText, sizeof(startText), block.start, true);
	perfProfilerFormatTime(durationText, sizeof(durationText), block.duration, true);

	if (block.line > 0 && !block.file.empty())
		snprintf(sourceText, sizeof(sourceText), " | %s:%u", perfProfilerSourceName(block.file.c_str()), block.line);

	snprintf(
		buffer,
		bufferSize,
		"%s%s | start +%s | duration %s | %s | depth %u%s",
		prefix,
		block.name.c_str(),
		startText,
		durationText,
		block.threadName.c_str(),
		block.depth,
		sourceText);
}

bool perfProfiler(const char* id, PerfProfilerState* state, f32 height)
{
	if (!state)
		return false;

	Settings& globalSettings = ctx->settings;
	PerfProfilerSettings activeSettings = globalSettings.perfProfiler;

	if (activeSettings.useThemeColors)
		perfProfilerApplyThemeColors(activeSettings);

	const PerfProfilerSettings& settings = activeSettings;
	f32 scale = ctx->scale;

	if (height <= 0.0f)
	{
		height = (ctx->layout.height - (ctx->position.y - ctx->layout.savedPosition.y)) / scale;

		if (height <= 0.0f)
			height = settings.defaultHeight;
	}

	ctx->id = genId(id);
	WidgetId perfProfilerId = ctx->id;

	if (!ctx->widget.hasNextFocusable)
		widgetSetNextFocusable();

	addWidget(height, false);

	if (ctx->widget.focusable)
		widgetSetFocusable();

	ctx->widget.visible = true;

	Rect outerRect = ctx->widget.rect;
	bool disabled = ctx->widget.disabled;
	bool changed = false;
	auto& runtime = ctx->perfProfilerStates[perfProfilerId];

	// pick up the frames captured since the last draw
	{
		auto& capture = ctx->perfProfiler;
		std::lock_guard<std::mutex> lock(capture.mutex);
		perfProfilerSyncSettingsLocked(capture);

		perfProfilerCloseStaleAutoFrameLocked(capture);

		if (!state->paused)
		{
			for (auto& frame : capture.finishedFrames)
			{
				if (frame.number > state->lastFrameNumber)
				{
					state->frames.push_back(frame);
					state->lastFrameNumber = frame.number;
					changed = true;
				}
			}
		}
	}

	u32 maxFrames = std::max(state->maxFrames, 1u);

	if (state->frames.size() > maxFrames)
	{
		state->frames.erase(state->frames.begin(), state->frames.begin() + (state->frames.size() - maxFrames));
		changed = true;
	}

	i32 frameIndex = perfProfilerResolveSelectedFrame(*state);

	f32 toolbarHeight = settings.showToolbar ? settings.toolbarHeight * scale : 0.0f;
	f32 rulerHeight = settings.rulerHeight * scale;
	f32 statusBarHeight = settings.statusBarHeight * scale;
	f32 threadListWidth = std::min(settings.threadListWidth * scale, outerRect.width * 0.5f);

	Rect toolbarRect = { outerRect.x, outerRect.y, outerRect.width, toolbarHeight };
	Rect threadHeaderRect = { outerRect.x, outerRect.y + toolbarHeight, threadListWidth, rulerHeight };
	Rect rulerRect = { outerRect.x + threadListWidth, outerRect.y + toolbarHeight, outerRect.width - threadListWidth, rulerHeight };
	Rect listRect = {
		outerRect.x,
		outerRect.y + toolbarHeight + rulerHeight,
		threadListWidth,
		outerRect.height - toolbarHeight - rulerHeight - statusBarHeight };
	Rect canvasRect = {
		outerRect.x + threadListWidth,
		outerRect.y + toolbarHeight + rulerHeight,
		outerRect.width - threadListWidth,
		outerRect.height - toolbarHeight - rulerHeight - statusBarHeight };
	Rect statusRect = { outerRect.x, outerRect.bottom() - statusBarHeight, outerRect.width, statusBarHeight };

	listRect.height = std::max(listRect.height, 0.0f);
	rulerRect.width = std::max(rulerRect.width, 0.0f);
	canvasRect.width = std::max(canvasRect.width, 0.0f);
	canvasRect.height = std::max(canvasRect.height, 0.0f);
	statusRect.height = std::max(statusRect.height, 0.0f);

	Font* font = ctx->theme->getFont("normal");

	if (!font && !ctx->theme->fonts.empty())
		font = &ctx->theme->fonts[0]->font;

	PerfProfilerToolbarButton toolbarButtons[perfProfilerToolbarButtonMaxCount];
	u32 toolbarButtonCount = settings.showToolbar
		? perfProfilerBuildToolbar(font, toolbarRect, *state, scale, toolbarButtons)
		: 0;

	Point mouse = ctx->mousePosition;
	bool mouseInWidget = outerRect.contains(mouse) && ctx->hoveringThisWindow && ctx->isActiveLayer()
		&& (!ctx->widget.captureId || ctx->widget.captureId == perfProfilerId);
	InputEvent event = ctx->event;
	bool consumed = false;

	auto cancelConsumedEvent = [&]()
	{
		if (!consumed)
			return;

		if (event.type == InputEvent::Type::MouseDown)
		{
			ctx->alreadyClickedOnSomething = true;

			if (ctx->popupIndex > 0)
				ctx->popupStack[ctx->popupIndex - 1].alreadyClickedOnSomething = true;
		}

		inputEventCancel();
	};

	if (mouseInWidget && !ctx->widget.captureId)
	{
		ctx->widget.hoveredId = perfProfilerId;
		ctx->widget.hovered = true;
		ctx->widget.hoveredWidgetRect = outerRect;
	}

	auto focusProfiler = [&]()
	{
		ctx->widget.focusedId = perfProfilerId;
		ctx->widget.focused = true;
		ctx->focusChanged = true;
	};

	auto beginCapture = [&]()
	{
		focusProfiler();
		runtime.dragButton = event.mouse.button;
		ctx->widget.captureId = perfProfilerId;
		windowSetCapture();
	};

	auto endCapture = [&]()
	{
		if (ctx->widget.captureId == perfProfilerId)
		{
			ctx->widget.captureId = 0;
			windowReleaseCapture();
		}
	};

	i32 hoveredToolbarButton = -1;

	if (mouseInWidget && (!ctx->widget.captureId || runtime.pressedToolbarButton >= 0))
	{
		for (u32 i = 0; i < toolbarButtonCount; i++)
		{
			if (toolbarButtons[i].rect.contains(mouse))
			{
				hoveredToolbarButton = (i32)i;
				break;
			}
		}
	}

	if (event.type == InputEvent::Type::WindowLostFocus)
	{
		bool hadActiveState = runtime.dragType != PerfProfilerWidgetState::DragType::None
			|| runtime.pressedToolbarButton >= 0
			|| ctx->widget.captureId == perfProfilerId;

		runtime.dragType = PerfProfilerWidgetState::DragType::None;
		runtime.pressedToolbarButton = -1;
		endCapture();

		if (hadActiveState)
			consumed = true;
	}
	else if (event.type == InputEvent::Type::MouseUp && runtime.dragType != PerfProfilerWidgetState::DragType::None
		&& event.mouse.button == runtime.dragButton)
	{
		runtime.dragType = PerfProfilerWidgetState::DragType::None;
		endCapture();
		consumed = true;
	}
	else if (disabled
		&& event.type == InputEvent::Type::MouseUp
		&& event.mouse.button == MouseButton::Left
		&& runtime.pressedToolbarButton >= 0)
	{
		runtime.pressedToolbarButton = -1;
		endCapture();
		consumed = true;
	}

	if (!disabled)
	{
		if (!consumed
			&& event.type == InputEvent::Type::MouseDown
			&& event.mouse.button == MouseButton::Left
			&& hoveredToolbarButton >= 0)
		{
			runtime.pressedToolbarButton = hoveredToolbarButton;
			beginCapture();
			consumed = true;
		}
		else if (event.type == InputEvent::Type::MouseUp
			&& event.mouse.button == MouseButton::Left
			&& runtime.pressedToolbarButton >= 0)
		{
			i32 pressedButton = runtime.pressedToolbarButton;

			runtime.pressedToolbarButton = -1;
			endCapture();

			if (pressedButton == hoveredToolbarButton && pressedButton < (i32)toolbarButtonCount)
			{
				if (perfProfilerAction(state, toolbarButtons[pressedButton].action))
					changed = true;
			}

			consumed = true;
		}

		if (!consumed && event.type == InputEvent::Type::MouseWheel && mouseInWidget
			&& event.mouse.wheel.y != 0.0f && std::isfinite(event.mouse.wheel.y))
		{
			if (listRect.contains(mouse))
			{
				state->scrollY -= event.mouse.wheel.y * settings.rowHeight * 1.5f * scale;
				changed = true;
			}
			else if ((canvasRect.contains(mouse) || rulerRect.contains(mouse)) && frameIndex >= 0)
			{
				const PerfProfilerFrame& frame = state->frames[frameIndex];
				f32 frameDuration = perfProfilerFrameDuration(frame);
				f32 viewDuration = std::max(state->viewDuration, settings.minViewDuration);
				f64 mouseTime = perfProfilerXToTime(mouse.x, state->viewStart, viewDuration, canvasRect);
				f32 wheelZoomStep = (std::isfinite(settings.wheelZoomStep) && settings.wheelZoomStep > 0.0f) ? settings.wheelZoomStep : 1.0f;
				f32 factor = event.mouse.wheel.y > 0.0f ? 1.0f / wheelZoomStep : wheelZoomStep;
				f32 newDuration = std::max(settings.minViewDuration, std::min(viewDuration * factor, frameDuration));
				f32 mouseRatio = canvasRect.width > 0.0f ? (mouse.x - canvasRect.x) / canvasRect.width : 0.0f;

				state->viewDuration = newDuration;
				state->viewStart = (f32)mouseTime - mouseRatio * newDuration;
				state->viewStart = std::max(0.0f, std::min(state->viewStart, frameDuration - newDuration));
				state->fitView = false;
				changed = true;
			}

			consumed = true;
		}

		if (!consumed && event.type == InputEvent::Type::Key && event.key.down && ctx->widget.focusedId == perfProfilerId)
		{
			switch (event.key.code)
			{
			case KeyCode::ArrowLeft:
				if (perfProfilerNavigate(*state, -1))
					changed = true;
				consumed = true;
				break;

			case KeyCode::ArrowRight:
				if (perfProfilerNavigate(*state, 1))
					changed = true;
				consumed = true;
				break;

			case KeyCode::Home:
				if (!state->frames.empty())
				{
					state->followLatest = false;
					state->selectedFrame = state->frames.front().number;
					changed = true;
				}
				consumed = true;
				break;

			case KeyCode::End:
				if (!state->frames.empty())
				{
					state->followLatest = true;
					state->selectedFrame = state->frames.back().number;
					changed = true;
				}
				consumed = true;
				break;

			default:
				break;
			}
		}

		if (!consumed
			&& runtime.dragType == PerfProfilerWidgetState::DragType::None
			&& event.type == InputEvent::Type::MouseDown && mouseInWidget
			&& (canvasRect.contains(mouse) || rulerRect.contains(mouse)))
		{
			if (event.mouse.button == MouseButton::Middle)
			{
				runtime.dragType = PerfProfilerWidgetState::DragType::Pan;
				runtime.dragStartMouse = mouse;
				runtime.dragStartViewStart = state->viewStart;
				runtime.dragStartScrollY = state->scrollY;
				beginCapture();
				consumed = true;
			}
		}

		if (event.type == InputEvent::Type::MouseMove && runtime.dragType == PerfProfilerWidgetState::DragType::Pan)
		{
			f32 deltaX = mouse.x - runtime.dragStartMouse.x;
			f32 deltaY = mouse.y - runtime.dragStartMouse.y;

			if (frameIndex >= 0 && canvasRect.width > 0.0f)
			{
				const PerfProfilerFrame& frame = state->frames[frameIndex];
				f32 frameDuration = perfProfilerFrameDuration(frame);

				state->viewStart = runtime.dragStartViewStart - deltaX / canvasRect.width * state->viewDuration;
				state->viewStart = std::max(0.0f, std::min(state->viewStart, frameDuration - state->viewDuration));
				state->fitView = false;
			}

			state->scrollY = runtime.dragStartScrollY - deltaY;
			changed = true;
			consumed = true;
		}
	}

	frameIndex = perfProfilerResolveSelectedFrame(*state);

	if (frameIndex >= 0)
		perfProfilerEnsureFrameView(*state, state->frames[frameIndex], settings.minViewDuration);

	// draw backgrounds
	ctx->renderer.cmdSetColor(settings.headerColor);
	ctx->renderer.cmdDrawFilledRectangle(toolbarRect);
	ctx->renderer.cmdDrawFilledRectangle(threadHeaderRect);
	ctx->renderer.cmdDrawFilledRectangle(rulerRect);
	ctx->renderer.cmdDrawFilledRectangle(statusRect);
	ctx->renderer.cmdSetColor(settings.threadListColor);
	ctx->renderer.cmdDrawFilledRectangle(listRect);
	ctx->renderer.cmdSetColor(settings.backgroundColor);
	ctx->renderer.cmdDrawFilledRectangle(canvasRect);

	// toolbar buttons
	for (u32 i = 0; i < toolbarButtonCount; i++)
	{
		const PerfProfilerToolbarButton& button = toolbarButtons[i];

		perfProfilerDrawButton(
			font,
			button.rect,
			button.label,
			button.active,
			hoveredToolbarButton == (i32)i,
			runtime.pressedToolbarButton == (i32)i,
			settings);
	}

	// toolbar frame info
	if (settings.showToolbar)
	{
		Rect infoRect = { toolbarRect.x, toolbarRect.y, toolbarRect.width, toolbarRect.height };

		if (toolbarButtonCount > 0)
		{
			infoRect.x = toolbarButtons[toolbarButtonCount - 1].rect.right() + 8.0f * scale;
			infoRect.width = toolbarRect.right() - infoRect.x - 8.0f * scale;
		}

		char frameText[256] = { 0 };

		if (frameIndex >= 0)
		{
			const PerfProfilerFrame& frame = state->frames[frameIndex];
			char durationText[32];

			perfProfilerFormatTime(durationText, sizeof(durationText), perfProfilerFrameDuration(frame), false);
			snprintf(
				frameText,
				sizeof(frameText),
				"%s | frame %u / %u | %s | %u blocks",
				frame.name.c_str(),
				frame.number,
				(u32)state->frames.size(),
				durationText,
				(u32)frame.blocks.size());
		}
		else
		{
			snprintf(frameText, sizeof(frameText), "No frames captured");
		}

		perfProfilerDrawText(font, frameText, infoRect, settings.dimTextColor, HAlignType::Right, VAlignType::Center);
	}

	if (frameIndex < 0)
	{
		Rect messageRect = canvasRect;

		if (messageRect.height <= 0.0f)
			messageRect = outerRect;

		perfProfilerDrawText(
			font,
			"No profiled frames. Call perfProfilerFrameBegin()/perfProfilerFrameEnd() or HUI_PERF_SCOPE() in your code.",
			messageRect,
			settings.dimTextColor,
			HAlignType::Center,
			VAlignType::Center);

		if (disabled)
		{
			ctx->renderer.cmdSetColor(settings.disabledOverlayColor);
			ctx->renderer.cmdDrawFilledRectangle(outerRect);
		}

		cancelConsumedEvent();

		if (!disabled && (!state->paused || changed))
			forceRepaint();

		return changed;
	}

	PerfProfilerFrame& frame = state->frames[frameIndex];
	std::vector<PerfProfilerLane> lanes;

	perfProfilerBuildLanes(frame, lanes);

	f32 rowHeight = std::max(settings.rowHeight * scale, 1.0f);
	f32 rowGap = std::max(settings.rowGap * scale, 0.0f);
	f32 lanePadding = settings.lanePadding * scale;
	f32 contentHeight = 0.0f;

	for (auto& lane : lanes)
	{
		lane.top = contentHeight;
		lane.height = (f32)(lane.maxDepth + 1) * rowHeight + lanePadding * 2.0f;
		contentHeight += lane.height;
	}

	f32 maxScrollY = std::max(contentHeight - canvasRect.height, 0.0f);
	state->scrollY = std::max(0.0f, std::min(state->scrollY, maxScrollY));

	f32 laneTop = canvasRect.y - state->scrollY;

	// lane backgrounds
	{
		ctx->renderer.pushClipRect(canvasRect);

		for (u32 laneIndex = 0; laneIndex < (u32)lanes.size(); laneIndex++)
		{
			const PerfProfilerLane& lane = lanes[laneIndex];
			Rect canvasLaneRect = { canvasRect.x, laneTop + lane.top, canvasRect.width, lane.height };

			if (canvasLaneRect.bottom() < canvasRect.y || canvasLaneRect.y > canvasRect.bottom())
				continue;

			Color laneColor = laneIndex % 2 ? themeShadeColor(settings.backgroundColor, 0.025f) : settings.backgroundColor;

			ctx->renderer.cmdSetColor(laneColor);
			ctx->renderer.cmdDrawFilledRectangle(canvasLaneRect);
			ctx->renderer.cmdSetLineStyle(LineStyle(settings.gridColor, scale));
			ctx->renderer.cmdDrawLine({ canvasLaneRect.x, canvasLaneRect.bottom() }, { canvasLaneRect.right(), canvasLaneRect.bottom() });
		}

		ctx->renderer.popClipRect();

		ctx->renderer.pushClipRect(listRect);

		for (u32 laneIndex = 0; laneIndex < (u32)lanes.size(); laneIndex++)
		{
			const PerfProfilerLane& lane = lanes[laneIndex];
			Rect headerRect = { listRect.x, laneTop + lane.top, listRect.width, lane.height };

			if (headerRect.bottom() < listRect.y || headerRect.y > listRect.bottom())
				continue;

			Color laneColor = laneIndex % 2 ? themeShadeColor(settings.threadListColor, 0.035f) : settings.threadListColor;

			ctx->renderer.cmdSetColor(laneColor);
			ctx->renderer.cmdDrawFilledRectangle(headerRect);
			ctx->renderer.cmdSetLineStyle(LineStyle(settings.gridColor, scale));
			ctx->renderer.cmdDrawLine({ headerRect.x, headerRect.bottom() }, { headerRect.right(), headerRect.bottom() });
		}

		// thread names
		f32 textPadding = 8.0f * scale;

		for (auto& lane : lanes)
		{
			Rect rowRect = { listRect.x, laneTop + lane.top, listRect.width, lane.height };

			if (rowRect.bottom() < listRect.y || rowRect.y > listRect.bottom())
				continue;

			Color laneColor = perfProfilerHashColor(lane.name.c_str());
			f32 contrast = themeColorContrastFactor();

			laneColor = { laneColor.r * contrast, laneColor.g * contrast, laneColor.b * contrast, laneColor.a };

			Rect swatchRect = {
				rowRect.x + textPadding,
				rowRect.y + std::max((rowRect.height - 10.0f * scale) * 0.5f, 0.0f),
				10.0f * scale,
				std::min(10.0f * scale, rowRect.height) };

			ctx->renderer.cmdSetColor(laneColor);
			ctx->renderer.cmdDrawFilledRectangle(swatchRect);

			perfProfilerDrawText(
				font,
				lane.name.c_str(),
				{ rowRect.x + textPadding + 15.0f * scale, rowRect.y, rowRect.width - textPadding * 2.0f - 15.0f * scale, rowRect.height },
				settings.textColor,
				HAlignType::Left,
				VAlignType::Center);
		}

		ctx->renderer.popClipRect();
	}

	// time grid and ruler
	{
		f32 frameDuration = perfProfilerFrameDuration(frame);
		f64 viewStart = state->viewStart;
		f64 viewEnd = viewStart + state->viewDuration;
		f64 majorStep = perfProfilerNiceStep(80.0 * scale / std::max((f64)canvasRect.width, 1.0) * std::max((f64)state->viewDuration, 0.000001));
		i64 firstTick = (i64)ceil(viewStart / majorStep);
		i64 lastTick = (i64)floor(viewEnd / majorStep);

		ctx->renderer.pushClipRect(canvasRect);

		for (i64 tick = firstTick; tick <= lastTick; tick++)
		{
			f64 time = (f64)tick * majorStep;
			f32 x = perfProfilerTimeToX(time, state->viewStart, state->viewDuration, canvasRect);

			if (x < canvasRect.x - 1.0f || x > canvasRect.right() + 1.0f)
				continue;

			ctx->renderer.cmdSetLineStyle(LineStyle(settings.gridStrongColor, scale));
			ctx->renderer.cmdDrawLine({ x, canvasRect.y }, { x, canvasRect.bottom() });
		}

		// end of frame marker
		f32 endX = perfProfilerTimeToX(frameDuration, state->viewStart, state->viewDuration, canvasRect);

		if (endX > canvasRect.x && endX < canvasRect.right())
		{
			ctx->renderer.cmdSetLineStyle(LineStyle(settings.selectionColor, scale));
			ctx->renderer.cmdDrawLine({ endX, canvasRect.y }, { endX, canvasRect.bottom() });
		}

		ctx->renderer.popClipRect();

		ctx->renderer.pushClipRect(rulerRect);

		for (i64 tick = firstTick; tick <= lastTick; tick++)
		{
			f64 time = (f64)tick * majorStep;
			f32 x = perfProfilerTimeToX(time, state->viewStart, state->viewDuration, canvasRect);
			char tickText[32];

			if (x < rulerRect.x - 1.0f || x > rulerRect.right() + 1.0f)
				continue;

			perfProfilerFormatTime(tickText, sizeof(tickText), (f32)time, false);

			Rect labelRect = { x - 32.0f * scale, rulerRect.y, 64.0f * scale, rulerRect.height };

			ctx->renderer.cmdSetLineStyle(LineStyle(settings.gridStrongColor, scale));
			ctx->renderer.cmdDrawLine({ x, rulerRect.y }, { x, rulerRect.bottom() });
			perfProfilerDrawText(font, tickText, labelRect, settings.dimTextColor, HAlignType::Center, VAlignType::Center);
		}

		ctx->renderer.popClipRect();

		Rect threadHeaderTextRect = {
			threadHeaderRect.x + 8.0f * scale,
			threadHeaderRect.y,
			threadHeaderRect.width - 16.0f * scale,
			threadHeaderRect.height };

		perfProfilerDrawText(font, "Threads", threadHeaderTextRect, settings.dimTextColor, HAlignType::Left, VAlignType::Center);
	}

	// blocks and hit testing
	i32 hoveredBlock = -1;
	Rect hoveredBlockRect;
	f32 labelPadding = settings.blockLabelPadding * scale;
	f32 minimumLabelWidth = settings.blockLabelMinWidth * scale;
	f32 shadowOffset = settings.blockTextShadowOffset * scale;

	ctx->renderer.pushClipRect(canvasRect);

	for (auto& lane : lanes)
	{
		f32 laneBaseY = laneTop + lane.top + lanePadding;

		for (u32 blockIndex : lane.blocks)
		{
			const PerfProfilerBlock& block = frame.blocks[blockIndex];
			f32 x1 = perfProfilerTimeToX(block.start, state->viewStart, state->viewDuration, canvasRect);
			f32 x2 = perfProfilerTimeToX(block.start + block.duration, state->viewStart, state->viewDuration, canvasRect);
			f32 blockWidth = std::max(x2 - x1, 1.0f);
			f32 blockY = laneBaseY + (f32)block.depth * rowHeight;
			f32 blockHeight = std::max(rowHeight - rowGap, 1.0f);

			if (x2 < canvasRect.x || x1 > canvasRect.right())
				continue;

			Rect blockRect = { x1, blockY, blockWidth, blockHeight };

			if (blockRect.bottom() < canvasRect.y || blockRect.y > canvasRect.bottom())
				continue;

			if (mouseInWidget && canvasRect.contains(mouse) && blockRect.contains(mouse))
			{
				hoveredBlock = (i32)blockIndex;
				hoveredBlockRect = blockRect;
			}

			Color fillColor = perfProfilerBlockColor(block, settings);

			if ((i32)blockIndex == state->selectedBlock)
				fillColor = themeShadeColor(fillColor, 0.12f);

			ctx->renderer.cmdSetColor(fillColor);
			ctx->renderer.cmdDrawFilledRectangle(blockRect);

			ctx->renderer.cmdSetLineStyle(LineStyle(settings.blockOutlineColor, scale));
			ctx->renderer.cmdDrawRectangle(blockRect);

			if (blockWidth > minimumLabelWidth)
			{
				char label[256];
				char durationText[32];

				perfProfilerFormatTime(durationText, sizeof(durationText), block.duration, false);

				if (blockWidth > 120.0f * scale)
					snprintf(label, sizeof(label), "%s  %s", block.name.c_str(), durationText);
				else
					snprintf(label, sizeof(label), "%s", block.name.c_str());

				Rect labelRect = {
					blockRect.x + labelPadding,
					blockRect.y,
					std::max(blockRect.width - labelPadding * 2.0f, 0.0f),
					blockRect.height };

				perfProfilerDrawText(font, label, Rect(labelRect.x + shadowOffset, labelRect.y + shadowOffset, labelRect.width, labelRect.height), settings.blockTextShadowColor);
				perfProfilerDrawText(font, label, labelRect, Color::white);
			}
		}
	}

	ctx->renderer.popClipRect();

	ctx->renderer.pushClipRect(canvasRect);

	if (hoveredBlock >= 0 && (i32)hoveredBlock != state->selectedBlock && !disabled)
	{
		ctx->renderer.cmdSetLineStyle(LineStyle(settings.selectionColor, 2.0f * scale));
		ctx->renderer.cmdDrawRectangle(hoveredBlockRect);
	}

	if (state->selectedBlock >= 0 && state->selectedBlock < (i32)frame.blocks.size())
	{
		for (auto& lane : lanes)
		{
			f32 laneBaseY = laneTop + lane.top + lanePadding;

			for (u32 blockIndex : lane.blocks)
			{
				if ((i32)blockIndex != state->selectedBlock)
					continue;

				const PerfProfilerBlock& block = frame.blocks[blockIndex];
				f32 x1 = perfProfilerTimeToX(block.start, state->viewStart, state->viewDuration, canvasRect);
				f32 x2 = perfProfilerTimeToX(block.start + block.duration, state->viewStart, state->viewDuration, canvasRect);
				f32 blockY = laneBaseY + (f32)block.depth * rowHeight;
				Rect blockRect = { x1, blockY, std::max(x2 - x1, 1.0f), std::max(rowHeight - rowGap, 1.0f) };

				ctx->renderer.cmdSetLineStyle(LineStyle(settings.selectionColor, 2.0f * scale));
				ctx->renderer.cmdDrawRectangle(blockRect);
			}
		}
	}

	ctx->renderer.popClipRect();

	// click and pan in the graph (the layout above is current for this frame)
	if (!disabled && !consumed
		&& runtime.dragType == PerfProfilerWidgetState::DragType::None
		&& event.type == InputEvent::Type::MouseDown && mouseInWidget && canvasRect.contains(mouse))
	{
		if (hoveredBlock >= 0 && event.mouse.button == MouseButton::Left)
		{
			if (state->selectedBlock != hoveredBlock)
			{
				state->selectedBlock = hoveredBlock;
				changed = true;
			}

			// keep showing the inspected frame while capture continues
			if (state->followLatest)
			{
				state->followLatest = false;
				state->selectedFrame = frame.number;
				changed = true;
			}

			focusProfiler();
			consumed = true;
		}
		else if (event.mouse.button == MouseButton::Left)
		{
			if (state->selectedBlock != -1)
			{
				state->selectedBlock = -1;
				changed = true;
			}

			runtime.dragType = PerfProfilerWidgetState::DragType::Pan;
			runtime.dragStartMouse = mouse;
			runtime.dragStartViewStart = state->viewStart;
			runtime.dragStartScrollY = state->scrollY;
			beginCapture();
			consumed = true;
		}
	}

	// status bar
	{
		char statusText[512] = { 0 };

		if (state->selectedBlock >= 0 && state->selectedBlock < (i32)frame.blocks.size())
		{
			perfProfilerFormatBlockInfo(statusText, sizeof(statusText), frame.blocks[state->selectedBlock], "Selected: ");
		}
		else if (hoveredBlock >= 0)
		{
			perfProfilerFormatBlockInfo(statusText, sizeof(statusText), frame.blocks[hoveredBlock], "Hover: ");
		}
		else
		{
			snprintf(statusText, sizeof(statusText), "Wheel zooms around the cursor, middle drag pans, click a block for details, arrow keys change frames.");
		}

		Rect statusTextRect = { statusRect.x + 8.0f * scale, statusRect.y, statusRect.width - 16.0f * scale, statusRect.height };

		perfProfilerDrawText(font, statusText, statusTextRect, settings.dimTextColor, HAlignType::Left, VAlignType::Center);
	}

	if (hoveredBlock >= 0 && !disabled && runtime.dragType == PerfProfilerWidgetState::DragType::None)
	{
		const PerfProfilerBlock& block = frame.blocks[hoveredBlock];
		char startText[32];
		char durationText[32];
		char sourceText[256] = { 0 };
		char tooltipText[512];

		perfProfilerFormatTime(startText, sizeof(startText), block.start, true);
		perfProfilerFormatTime(durationText, sizeof(durationText), block.duration, true);

		if (block.line > 0 && !block.file.empty())
			snprintf(sourceText, sizeof(sourceText), "\nsource: %s:%u", perfProfilerSourceName(block.file.c_str()), block.line);

		snprintf(
			tooltipText,
			sizeof(tooltipText),
			"%s\nduration: %s\nstart: +%s\nthread: %s\ndepth: %u%s",
			block.name.c_str(),
			durationText,
			startText,
			block.threadName.c_str(),
			block.depth,
			sourceText);
		tooltip(tooltipText);
	}

	if (disabled)
	{
		ctx->renderer.cmdSetColor(settings.disabledOverlayColor);
		ctx->renderer.cmdDrawFilledRectangle(outerRect);
	}

	if (!disabled && mouseInWidget)
	{
		if (runtime.dragType == PerfProfilerWidgetState::DragType::Pan)
			mouseCursorSetType(MouseCursorType::SizeAll);
		else if (hoveredToolbarButton >= 0 || hoveredBlock >= 0)
			mouseCursorSetType(MouseCursorType::HandPointing);
		else if (canvasRect.contains(mouse))
			mouseCursorSetType(MouseCursorType::CrossHair);
	}

	cancelConsumedEvent();

	if (!disabled && (!state->paused || changed))
		forceRepaint();

	return changed;
}

}
