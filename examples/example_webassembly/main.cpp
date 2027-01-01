#pragma execution_character_set("utf-8")
#include "horus.h"
#include "../common/material_icon_atlas.h"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdio>

#include <emscripten.h>

// backends
#include "sdl3_input.h"
#include "opengl_graphics.h"
#include "json_theme_loader.h"
#include "stb_rectpack.h"
#include "freetype_fonts.h"
#include "stdio_fileio.h"
#include "utfcpp.h"

static hui::OpenGLTexture texAtlasGL;
static hui::HNativeWindow mainWnd = nullptr;
static hui::HTheme currentTheme = nullptr;

static const char* themeNames[] = { "Builtin", "Default", "Roundflat", "Godot", "Win94" };
static const char* themePaths[] = { nullptr, "../themes/default.theme.json", "../themes/roundflat.theme.json", "../themes/godot.theme.json", "../themes/win94.theme.json" };
static i32 currentThemeIndex = 1;
static constexpr u32 themeCount = 5;
static char themeFilePath[256] = "../themes/default.theme.json";
static bool themeNeedsReload = false;

static f32 uiScale = 1.0f;
static bool scalePending = false;

static void uploadAtlasTexture()
{
	auto image = hui::themeGetAtlasImageData();

	texAtlasGL.resize(image.width, image.height);
	texAtlasGL.updateData(image.pixels);
	hui::themeSetAtlasTexture(texAtlasGL.getHandle());
}

static void setScale(f32 scale)
{
	hui::scaleSet(scale);
	hui::themeBuild(hui::themeGet());
	uploadAtlasTexture();
}

static void reloadTheme()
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
	uploadAtlasTexture();

	if (oldTheme)
	{
		hui::themeDestroy(oldTheme);
		hui::themeSet(newTheme);
	}

	currentTheme = newTheme;

	printf("Theme reloaded\n");
}

static void webFrame()
{
	if (themeNeedsReload)
	{
		themeNeedsReload = false;
		reloadTheme();
	}

	HUI_SERVICES.setCurrentWindow(mainWnd);
	HUI_SERVICES.clearBackbuffer({ 0.3f, 0.0f, 0.1f, 1 });
	hui::contextGetSettings().deltaTime = hui::getSdl3DeltaTime();
	hui::contextUpdate();

	// check if theme atlas needs rebuilding (e.g. after dynamically adding images)
	if (hui::themeRebuildAtlas(currentTheme))
	{
		texAtlasGL.updateData(hui::themeGetAtlasImageData().pixels);
		hui::themeSetAtlasTexture(texAtlasGL.getHandle());
	}

	auto eventCount = hui::inputEventGetCount();

	for (int i = 0; i < eventCount; i++)
	{
		const auto& ev = hui::inputEventGetAtIndex(i);

		if (ev.type == hui::InputEvent::Type::Key
			&& ev.key.down
			&& ev.key.code == hui::KeyCode::F5)
		{
			themeNeedsReload = true;
		}
	}

	auto doFrame = [&](bool lastEventInQueue)
	{
		hui::nativeWindowSetCurrent(mainWnd);

		if (scalePending)
		{
			setScale(uiScale);
			scalePending = false;
		}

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
		}

		hui::sameLine();

		if (hui::button("Reset Scale to 1:1"))
		{
			uiScale = 1.0f;
			scalePending = true;
		}

		hui::line();
		hui::label("HorusUI Demo - WebAssembly / WebGL2");
		hui::space();

		hui::showDemo();
		hui::boxEnd();
		hui::layoutEnd();
		hui::paddingPop(hui::PaddingType::Layout);

		hui::frameEnd();
		hui::renderEnd();

		if (lastEventInQueue)
			hui::presentNativeWindow(mainWnd);
	};

	if (eventCount)
	{
		for (int i = 0; i < eventCount; i++)
		{
			hui::inputEventSet(hui::inputEventGetAtIndex(i));
			doFrame(i == eventCount - 1);
		}
	}
	else
	{
		doFrame(true);
	}
}

int main(int argc, char** args)
{
	hui::Sdl3InitParams sdlParams;

	sdlParams.vSync = true;
	sdlParams.gfxApi = hui::Sdl3GfxApi::OpenGL;

	hui::Settings settings;

	settings.dockNodeSpacing = 3;
	settings.dockNodeResizeSplitterHitSize = 8;
	settings.fpsThrottleEnable = false;

	hui::initStdioFileIO(settings.services);
	hui::initFreetype(settings.services);
	hui::initSdl3(settings.services, sdlParams);
	hui::initStbRectPack(settings.services);
	hui::initUtf(settings.services);
	hui::initOpenGL(settings.services);

	auto huiContext = hui::contextCreate(settings);
	hui::contextSet(huiContext);

	mainWnd = HUI_SERVICES.createWindow(
		"Horus Demo - WebGL2",
		hui::NativeWindowFlags::Resizable,
		hui::NativeWindowState::Normal,
		hui::Rect(0, 0, 1500, 800));

	if (!mainWnd)
	{
		printf("Failed to create window\n");
		return 1;
	}

	// sync the SDL window/canvas backing size with the CSS canvas size and device pixel ratio
	EM_ASM({
		if (document.getElementById("canvas"))
			window.dispatchEvent(new Event("resize"));
	});

	uiScale = (f32)emscripten_get_device_pixel_ratio();

	if (!(uiScale > 0.0f))
		uiScale = 1.0f;

	hui::scaleSet(uiScale);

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
	uploadAtlasTexture();

	EM_ASM({
		var loading = document.getElementById("loading");
		if (loading) loading.style.display = "none";
	});

	emscripten_set_main_loop(webFrame, 0, 1);

	return 0;
}
