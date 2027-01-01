#pragma execution_character_set("utf-8")
#include "horus.h"
#include "../common/material_icon_atlas.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstring>
#include <filesystem>

// backends
#include "sdl3_input.h"
#include "opengl_graphics.h"
#ifdef _WINDOWS
#include "dx11_graphics.h"
#include "dx12_graphics.h"
#endif
#include "vulkan_graphics.h"
#include "json_theme_loader.h"
#include "stb_rectpack.h"
#include "freetype_fonts.h"
#include "native_file_dialogs.h"
#include "stdio_fileio.h"
#include "utfcpp.h"
#include "../common/dpi_awareness.h"

hui::OpenGLTexture texAtlasGL;
#ifdef _WINDOWS
hui::Dx11Texture texAtlasDX11;
hui::Dx12Texture texAtlasDX12;
#endif
hui::VulkanTexture texAtlasVK;

static void uploadAtlasTexture(hui::Sdl3GfxApi gfxApi)
{
	switch (gfxApi)
	{
	case hui::Sdl3GfxApi::OpenGL:
		texAtlasGL.resize(hui::themeGetAtlasImageData().width, hui::themeGetAtlasImageData().height);
		texAtlasGL.updateData(hui::themeGetAtlasImageData().pixels);
		hui::themeSetAtlasTexture(texAtlasGL.getHandle());
		break;
#ifdef _WINDOWS
	case hui::Sdl3GfxApi::DX11:
		texAtlasDX11.resize(hui::themeGetAtlasImageData().width, hui::themeGetAtlasImageData().height);
		texAtlasDX11.updateData(hui::themeGetAtlasImageData().pixels);
		hui::themeSetAtlasTexture(texAtlasDX11.getHandle());
		break;
	case hui::Sdl3GfxApi::DX12:
		texAtlasDX12.resize(hui::themeGetAtlasImageData().width, hui::themeGetAtlasImageData().height);
		texAtlasDX12.updateData(hui::themeGetAtlasImageData().pixels);
		hui::themeSetAtlasTexture(texAtlasDX12.getHandle());
		break;
#endif
	case hui::Sdl3GfxApi::Vulkan:
		texAtlasVK.resize(hui::themeGetAtlasImageData().width, hui::themeGetAtlasImageData().height);
		texAtlasVK.updateData(hui::themeGetAtlasImageData().pixels);
		hui::themeSetAtlasTexture(texAtlasVK.getHandle());
		break;
	}
}

static void setScale(f32 scale, hui::Sdl3GfxApi gfxApi)
{
	hui::scaleSet(scale);
	hui::themeBuild(hui::themeGet());
	uploadAtlasTexture(gfxApi);
}

static f32 getOsScale(hui::HNativeWindow window)
{
	if (!HUI_SERVICES.getWindowDisplayIndex || !HUI_SERVICES.getDisplayInfo)
		return 1.0f;

	u32 displayIndex = HUI_SERVICES.getWindowDisplayIndex(window);
	auto displayInfo = HUI_SERVICES.getDisplayInfo(displayIndex);

	return displayInfo.scale > 0.0f ? displayInfo.scale : 1.0f;
}

static char themeFilePath[256] = "../themes/default.theme.json";
static std::filesystem::file_time_type themeLastWriteTime;
static bool themeNeedsReload = false;

static const char* themeNames[] = { "Builtin", "Default", "Roundflat", "Godot", "Win94" };
static const char* themePaths[] = { nullptr, "../themes/default.theme.json", "../themes/roundflat.theme.json", "../themes/godot.theme.json", "../themes/win94.theme.json" };
static i32 currentThemeIndex = 1;
static constexpr u32 themeCount = 5;
static hui::HTheme currentTheme = nullptr;

static void reloadTheme(hui::Sdl3GfxApi gfxApi)
{
	hui::HTheme newTheme = nullptr;

	if (themeFilePath[0])
	{
		char err[2048] = { 0 };
		newTheme = hui::loadThemeFromJson(themeFilePath, err, sizeof(err));

		if (!newTheme)
		{
			printf("Theme reload error: %s\n", err);
			return;
		}
	}
	else
	{
		newTheme = hui::createBuiltinTheme(hui::contextGetSettings().defaultAtlasSize);
	}

	auto oldTheme = hui::themeGet();
	hui::themeSet(newTheme);
	loadMaterialIconAtlas("../themes/icons/material_icons.png", "../themes/icons/material_icons.json");
	hui::themeBuild(newTheme);
	uploadAtlasTexture(gfxApi);

	if (oldTheme)
	{
		hui::themeDestroy(oldTheme);
		hui::themeSet(newTheme);
	}

	// Update the global theme variable to point to the new theme
	currentTheme = newTheme;

	printf("Theme reloaded\n");
}

int main(int argc, char** args)
{
	horusExamples::makeProcessDpiAware();

	hui::Sdl3InitParams sdlParams;

	sdlParams.vSync = true;
#ifdef _LINUX
	// prefer the x11 driver so floating dock windows can position themselves and
	// read the global cursor on wayland sessions too (through xwayland), with a
	// wayland fallback when x11/xwayland is not available
	sdlParams.videoDriverHint = "x11,wayland";
#endif
	sdlParams.gfxApi = hui::Sdl3GfxApi::Vulkan;

	hui::Settings settings;

	settings.dockNodeSpacing = 3;
	settings.dockNodeResizeSplitterHitSize = 8;
	settings.fpsThrottleEnable = true;

	hui::initStdioFileIO(settings.services);
	hui::initFreetype(settings.services);
	hui::initSdl3(settings.services, sdlParams);
	hui::initStbRectPack(settings.services);
	hui::initUtf(settings.services);

	std::string gfxApiName;

	switch (sdlParams.gfxApi)
	{
	case hui::Sdl3GfxApi::OpenGL:
		gfxApiName = "OpenGL";
		hui::initOpenGL(settings.services);
		break;
#ifdef _WINDOWS
	case hui::Sdl3GfxApi::DX11:
		gfxApiName = "DX11";
		hui::initDx11(settings.services);
		break;
	case hui::Sdl3GfxApi::DX12:
		gfxApiName = "DX12";
		hui::initDx12(settings.services);
		break;
#endif
	case hui::Sdl3GfxApi::Vulkan:
		gfxApiName = "Vulkan";
		hui::initVulkan(settings.services);
		break;
	}

	auto huiContext = hui::contextCreate(settings);
	hui::contextSet(huiContext);

	auto mainWnd = HUI_SERVICES.createWindow(
		(std::string("Horus Demo - ") + gfxApiName).c_str(),
		hui::NativeWindowFlags::Resizable,
		hui::NativeWindowState::Maximized,
		hui::Rect(0, 0, 1500, 800));

	f32 osScale = getOsScale(mainWnd);

	hui::scaleSet(osScale);

	const u32 errSize = 2048;
	char err[errSize] = { 0 };

	currentTheme = hui::loadThemeFromJson(themeFilePath, err, errSize);

	if (!currentTheme)
	{
		printf("Theme JSON error: %s\n", err);
		currentTheme = hui::themeCreate(hui::contextGetSettings().defaultAtlasSize);

		hui::WidgetElementInfo defInfo;
		defInfo.image = hui::themeGetImage(currentTheme, "__WHITEIMAGE__");
		defInfo.color = hui::Color::white;
		defInfo.textColor = hui::Color::white;

		for (u32 i = 0; i < (u32)hui::WidgetElementId::Count; i++)
		{
			for (u32 j = 0; j < (u32)hui::WidgetStateType::Count; j++)
			{
				hui::themeSetWidgetElement(currentTheme, (hui::WidgetElementId)i, (hui::WidgetStateType)j, defInfo);
			}
		}
	}

	hui::themeSet(currentTheme);
	loadMaterialIconAtlas("../themes/icons/material_icons.png", "../themes/icons/material_icons.json");
	hui::themeBuild(currentTheme);
	uploadAtlasTexture(sdlParams.gfxApi);
	try { themeLastWriteTime = std::filesystem::last_write_time(themeFilePath); } catch (...) {}

	bool exitNow = false;
	f32 uiScale = osScale;
	bool scalePending = false;
	bool scaleUserOverride = false;

	// averages of the Horus UI frame and the render submit/present time, refreshed once per second
	using TimingClock = std::chrono::high_resolution_clock;
	auto timingWindowStart = TimingClock::now();
	f32 horusTimingAccumMs = 0.0f;
	f32 renderTimingAccumMs = 0.0f;
	u32 timingAccumCount = 0;
	f32 horusAvgMs = 0.0f;
	f32 renderAvgMs = 0.0f;

	auto addFrameTiming = [&](f32 horusMs, f32 renderMs)
	{
		horusTimingAccumMs += horusMs;
		renderTimingAccumMs += renderMs;
		timingAccumCount++;

		auto now = TimingClock::now();
		std::chrono::duration<double> windowDuration = now - timingWindowStart;

		if (windowDuration.count() >= 1.0 && timingAccumCount > 0)
		{
			horusAvgMs = horusTimingAccumMs / (f32)timingAccumCount;
			renderAvgMs = renderTimingAccumMs / (f32)timingAccumCount;
			horusTimingAccumMs = 0.0f;
			renderTimingAccumMs = 0.0f;
			timingAccumCount = 0;
			timingWindowStart = now;
		}
	};

	while (!exitNow)
	{
		try
		{
			auto currentTime = std::filesystem::last_write_time(themeFilePath);
			if (currentTime != themeLastWriteTime)
			{
				themeLastWriteTime = currentTime;
				themeNeedsReload = true;
			}
		}
		catch (...) {}

		if (themeNeedsReload)
		{
			themeNeedsReload = false;
			reloadTheme(sdlParams.gfxApi);
		}

		HUI_SERVICES.setCurrentWindow(mainWnd);
		HUI_SERVICES.clearBackbuffer({ 0.3f, 0.0f, 0.1f, 1 });
		hui::contextGetSettings().deltaTime = hui::getSdl3DeltaTime();
		hui::contextUpdate();

		// Check if theme atlas needs rebuilding (e.g. after dynamically adding images)
		if (hui::themeRebuildAtlas(currentTheme))
		{
			switch (sdlParams.gfxApi)
			{
			case hui::Sdl3GfxApi::OpenGL:
				texAtlasGL.updateData(hui::themeGetAtlasImageData().pixels);
				hui::themeSetAtlasTexture(texAtlasGL.getHandle());
				break;
#ifdef _WINDOWS
			case hui::Sdl3GfxApi::DX11:
				texAtlasDX11.updateData(hui::themeGetAtlasImageData().pixels);
				hui::themeSetAtlasTexture(texAtlasDX11.getHandle());
				break;
			case hui::Sdl3GfxApi::DX12:
				texAtlasDX12.updateData(hui::themeGetAtlasImageData().pixels);
				hui::themeSetAtlasTexture(texAtlasDX12.getHandle());
				break;
#endif
			case hui::Sdl3GfxApi::Vulkan:
				texAtlasVK.updateData(hui::themeGetAtlasImageData().pixels);
				hui::themeSetAtlasTexture(texAtlasVK.getHandle());
				break;
			}
		}

		auto eventCount = hui::inputEventGetCount();

		for (int i = 0; i < eventCount; i++)
		{
			const auto& ev = hui::inputEventGetAtIndex(i);

			if (ev.type == hui::InputEvent::Type::WindowClose
				&& ev.window == mainWnd)
			{
				exitNow = true;
			}

			if (ev.type == hui::InputEvent::Type::Key
				&& ev.key.down
				&& ev.key.code == hui::KeyCode::F5)
			{
				themeNeedsReload = true;
			}

		}

		f32 newOsScale = getOsScale(mainWnd);

		if (std::fabs(newOsScale - osScale) > 0.001f)
		{
			osScale = newOsScale;

			if (!scaleUserOverride)
			{
				uiScale = osScale;
				scalePending = true;
			}
		}

		auto doFrame = [&](bool lastEventInQueue)
		{
			hui::nativeWindowSetCurrent(mainWnd);

			if (scalePending)
			{
				setScale(uiScale, sdlParams.gfxApi);
				scalePending = false;
			}

			auto frameStartTime = std::chrono::high_resolution_clock::now();

			hui::renderBegin();
			hui::frameBegin();
			hui::skipRenderingThisFrame(!lastEventInQueue);

			auto windowSize = HUI_SERVICES.getWindowSize(mainWnd);
			hui::Rect mainRect = { 0, 0, windowSize.x, windowSize.y };
			hui::paddingPush(hui::PaddingType::Layout, 0);
			hui::layoutBegin(mainRect);
			hui::boxBegin("mainBg", hui::Color::white, hui::WidgetElementId::WindowBody);

			hui::label("Theme:");
			hui::sameLine();
		if (hui::dropdown("themeSelector", currentThemeIndex, themeNames, themeCount))
		{
			if (themePaths[currentThemeIndex])
				snprintf(themeFilePath, sizeof(themeFilePath), "%s", themePaths[currentThemeIndex]);
			else
				themeFilePath[0] = 0;

			themeNeedsReload = true;
		}
			hui::sameLine();
			hui::label("(or press F5 to reload current)");
			hui::space();
			hui::label("UI scale:");
			hui::sameLine();
			hui::widgetSetNextWidth(windowSize.x * 0.25f / hui::scaleGet());

			if (hui::comboSliderFloatRanged(&uiScale, 0.5f, 4.0f, 0.005f, 0.1f, "%.2f"))
			{
				scalePending = true;
				scaleUserOverride = true;
			}

			hui::sameLine();

			if (hui::button("Reset Scale (OS)"))
			{
				uiScale = osScale;
				scalePending = true;
				scaleUserOverride = false;
			}

			hui::sameLine();

			if (hui::button("Reset Scale to 1:1"))
			{
				uiScale = 1.0f;
				scalePending = true;
				scaleUserOverride = true;
			}

			hui::line();

			char timingText[160];
			snprintf(
				timingText,
				sizeof(timingText),
				"Horus avg: %.2f ms    Render avg: %.2f ms    Total avg: %.2f ms",
				horusAvgMs,
				renderAvgMs,
				horusAvgMs + renderAvgMs);
			hui::label(timingText);

			hui::space();

			hui::showDemo();
			hui::boxEnd();
			hui::layoutEnd();
			hui::paddingPop(hui::PaddingType::Layout);

			hui::frameEnd();
			auto frameEndTime = std::chrono::high_resolution_clock::now();
			auto renderStartTime = frameEndTime;

			hui::renderEnd();

			if (lastEventInQueue)
				hui::presentNativeWindow(mainWnd);

			if (lastEventInQueue)
			{
				auto renderEndTime = std::chrono::high_resolution_clock::now();
				f32 horusMs = (f32)std::chrono::duration<double, std::milli>(frameEndTime - frameStartTime).count();
				f32 renderMs = (f32)std::chrono::duration<double, std::milli>(renderEndTime - renderStartTime).count();

				addFrameTiming(horusMs, renderMs);
			}
		};

		if (eventCount)
		{
			for (int i = 0; i < eventCount; i++)
			{
				hui::inputEventSet(hui::inputEventGetAtIndex(i));

				if (hui::inputEventGet().type == hui::InputEvent::Type::WindowClose
					&& hui::inputEventGet().window == mainWnd)
				{
					exitNow = true;
				}

				doFrame(i == eventCount - 1);
			}
		}
		else
		{
			doFrame(true);
		}
	}

	hui::contextDestroy(huiContext);

	hui::shutdownStdioFileIO(settings.services);
	hui::shutdownFreetype(settings.services);
	hui::shutdownSdl3(settings.services);
	hui::shutdownStbRectPack(settings.services);
	hui::shutdownUtf(settings.services);

	switch (sdlParams.gfxApi)
	{
	case hui::Sdl3GfxApi::OpenGL:
		hui::shutdownOpenGL(settings.services);
		break;
#ifdef _WINDOWS
	case hui::Sdl3GfxApi::DX11:
		hui::shutdownDx11(settings.services);
		break;
	case hui::Sdl3GfxApi::DX12:
		hui::shutdownDx12(settings.services);
		break;
#endif
	case hui::Sdl3GfxApi::Vulkan:
		hui::shutdownVulkan(settings.services);
		break;
	}

	hui::shutdown();

	return 0;
}

