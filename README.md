![HUI Logo](docs/images/hui_logo.png)
# Immediate Mode Graphical User Interface for Tools

![HUI](docs/images/hui.png)

## OVERVIEW
The HorusUI library allows you to quickly develop GUIs for your applications by leveraging the ease of use provided by immediate mode GUI concepts. No need to design your GUI layout and writing many lines of boilerplate GUI preparation, imgui takes care of layouting and making sure every widget you add to the system gets drawn and responds to events.
Ideally you should be familiar with https://en.wikipedia.org/wiki/Immediate_Mode_GUI. There are other imgui libs out there, dear-imgui which is more like a debug GUI and Nuklear which resembles HorusUI.
HorusUI was specifically designed to create game editor tools or similar types of applications.

```DISCLAIMER NOTE: The library is still work in progress, changes will occur until stabilization```

For direct support: webnktu@gmail.com

If you want to help with the development, donations are welcomed:

Donations on Patreon:
<br>[![Patreon](docs/images/patreon.png)](http://www.patreon.com/7thfactor)

Donations on PayPal:
<br>[![PayPal](https://www.paypalobjects.com/en_US/i/btn/btn_donate_LG.gif)](https://www.paypal.com/cgi-bin/webscr?cmd=_s-xclick&hosted_button_id=D2J3J2A766KXY)

For purists: the library was 80% done pre-AI, work done for over 5 years before.

<p align="center">
  <img src="docs/images/demo1.png" width="30%" />
  <img src="docs/images/demo2.png" width="30%" />
  <img src="docs/images/demo3.png" width="30%" />
</p>

<p align="center">
  <img src="docs/images/demo4.png" width="30%" />
  <img src="docs/images/demo5.png" width="30%" />
  <img src="docs/images/demo6.png" width="30%" />
</p>

<p align="center">
  <img src="docs/images/demo7.png" width="30%" />
  <img src="docs/images/demo8.png" width="30%" />
  <img src="docs/images/demo9.png" width="30%" />
</p>

<p align="center">
  <img src="docs/images/demo10.png" width="60%" />
</p>

<p align="center">
  <img src="docs/images/demo11.png" width="60%" />
</p>

<p align="center">
  <img src="docs/images/demo19.png" width="60%" />
</p>

<p align="center">
  <img src="docs/images/demo12.png" width="30%" />
  <img src="docs/images/demo14.png" width="30%" />
  <img src="docs/images/demo17.png" width="30%" />
</p>

<p align="center">
  <img src="docs/images/demo13.png" width="60%" />
</p>

<p align="center">
  <img src="docs/images/demo15.png" width="45%" />
  <img src="docs/images/demo16.png" width="45%" />
</p>

<p align="center">
  <img src="docs/images/demo18.png" width="60%" />
</p>

## SETUP (first checkout)
- Windows: ```setup.cmd```
- Linux: ```sh ./setup.sh```

## PREREQUISITES
C++20 compiler, the build scripts pass `/std:c++20` on Windows and `-std=c++20` on Linux.

**Windows:**
	Microsoft Visual Studio 2022 or 2026

**Linux:**
g++ (C++20)

GTK3 dev, needed for the nativefiledialog lib, use:
		```sudo apt-get install libgtk-3-dev```

X11/Xext/Xi and OpenGL development headers are needed, use:
		```sudo apt-get install libx11-dev libxi-dev libxext-dev libgl1-mesa-dev```

## BUILDING
**Windows:**
- Execute: ```generate_examples.cmd```
- Or execute ```build_examples.cmd``` to generate and build in one step
- Execute ```generate_examples_clang.cmd``` to generate a solution that builds with the ClangCL toolset (clang targeting the msvc abi) in ```build_clang```
- Open and compile: ```build/horus_examples.sln```
- Run generated files from ```./bin``` folder

**Linux:**
- Execute: ```sh ./generate_examples.sh``` to generate makefiles
- Execute: ```sh ./build_examples.sh``` to compile and generate the lib and executables for the examples
- Run generated files from the ```./bin``` folder

## FEATURES
- Immediate mode GUI, imgui (no explicit state kept per widget, user provides the state)
- Docking system with floating windows being OS native where the platform allows it (Windows, X11); on Wayland the tabs stay docked inside their native window
- Docking layout save/load, in-memory state plus a JSON file serialization backend
- UTF8 text support and font glyph rendering (baking into atlas)
- Frame throttling, it can redraw the UI only when needed, useful for non-gaming applications where continuous rendering not needed; hasNothingToDo()/forceRepaint() for idle apps
- App-controlled UI scale (scaleSet/scaleGet) with live theme rebuild, plus per-monitor DPI-aware example apps on Windows
- Fully customizable through themes specified in a JSON file with 9-cell resizable elements and PNG images
- Theme hot-reloading possible (great for theme creation)
- Widgets can have multiple full styles in the same theme (example: different button shapes/skins)
- Font atlas with multiple fonts and font sizes
- JSON translation system with one file per language, inline `{{variable}}` substitution and automatic atlas glyph precaching when the language changes
- Widgets: text input and multiline text input (with hint text), tooltip, box, popup, messagebox, progress, button, icon button (with optional dropdown arrow), dropdown, menu, context menu, tab, tree node, table, radio, check, toggle, slider etc.
- Dockable overlay toolbars with insertion hints, collapse, floating position and grid alignment
- Compound Widgets: color picker, date time picker (date only, time only or both), vector (max 4 components) editor, object reference editor (with dragdrop support)
- Animation editor and sequencer widgets with keyframe/segment editing, snapping and playback
- Lottie player widget loading vector animations from JSON files or memory, with shape layers, solids, gradients, strokes, trim paths, precompositions and basic alpha mattes
- Flowgraph node editor with per-type slot colors and faded unconnected slots, user-defined connection rules, curved/right-angle/diagonal links, slot-hover and connection-path hover highlighting with connected-slot tooltips, optional one-to-one signal slots, grid snapping, input/output link dragging, drag-to-create and right-click node popup with filtering and categories, play/stop downstream flow animation with travelling width/color pulses and glow dots, resizable, differently colored background group nodes that move the nodes over them, RMB slot disconnect, marquee node selection, click-to-front nodes, in-place node rename, node previews, node collapse, fit-all, JSON save/load, zoom/pan and an adaptive themed grid
- Performance profiler widget with frame capture, per-thread lanes, nested markers, zoom/pan and toolbar actions
- Implot-inspired 2D plotting widget with line, scatter, stairs, shaded, bars, bar groups, error bars, stems, infinite lines, heatmap, histogram, digital and text series, auto fitting, pan/zoom, legend toggling, crosshairs and themed rendering
- 3D plotting widget with line, scatter, bars, surface, wireframe, triangle mesh and text series, an orbit camera, perspective projection, depth sorted shaded solids, wall grids, bounding box, axis labels and themed rendering
- Markdown widget that lays out and draws headings, paragraphs, lists, task lists, quotes, rules, pipe tables, inline styles, fenced and indented code blocks as one selectable text flow, with find, a copy/copy as markdown context menu, link URL tooltips, code block copy buttons, Ctrl+C copying the plain text and Ctrl+Shift+C the markdown source
- Widgets body/text color tinting override
- Virtual list view support (huge number of items)
- Automatic vertical layouting of widgets (no need to position them by hand)
- Padding (left-right) and vertical spacing for widgets
- Native Open/Save/Pick folder dialogs API
- Custom Open/Save/Pick folder dialogs (built-in)
- Generic drag and drop
- Various example backends for rendering and window/input
- Custom backends can be implemented
- Custom user widgets API
- General-purpose undo/redo history with named actions, callbacks and optional user data cleanup
- 2D primitive drawing, lines, polylines, splines (hermite, bezier, centripetal catmull-rom, natural cubic, linear, basis), ellipses, rectangles, with thickness
- Software AA (alpha skirting) for the lines
- User viewport widget (rendering your scene/document view with the current rendering API)
- Custom mouse cursor API
- Clipboard API
- Single header API
- C-like API (with simple C++ features)

## ROADMAP
- Keyboard shortcuts system
- OSX support
- Custom in-UI IME candidate/suggestion box (composition preview and OS candidate window are already supported)
- DPI theme elements based on current UI scale, choose the proper element bitmap size
- Customizable Object Inspector

## QUICK SAMPLE (C++)
```C++
#include "horus.h"

// backends
#include "sdl3_input.h"
#include "opengl_graphics.h"
#include "json_theme_loader.h"
#include "stb_rectpack.h"
#include "freetype_fonts.h"
#include "stdio_fileio.h"
#include "utfcpp.h"

int main()
{
    // set up the service providers (backends)
    hui::Sdl3InitParams sdlParams;
    sdlParams.vSync = true;
    sdlParams.gfxApi = hui::Sdl3GfxApi::OpenGL;

    hui::Settings settings;

    hui::initStdioFileIO(settings.services);
    hui::initFreetype(settings.services);
    hui::initSdl3(settings.services, sdlParams);
    hui::initStbRectPack(settings.services);
    hui::initUtf(settings.services);
    hui::initOpenGL(settings.services);

    // create the UI context and the main window
    auto huiCtx = hui::contextCreate(settings);
    hui::contextSet(huiCtx);

    auto mainWnd = HUI_SERVICES.createWindow("Sample",
        hui::NativeWindowFlags::Resizable, hui::NativeWindowState::Normal,
        hui::Rect(0, 0, 1000, 800));

    // load + build the theme, then upload its atlas to the GPU
    char err[2048] = { 0 };
    auto theme = hui::loadThemeFromJson("../themes/default.theme.json", err, sizeof(err));

    if (!theme)
    {
        printf("Theme error: %s\n", err);
        return 1;
    }

    hui::themeSet(theme);
    hui::themeBuild(theme);

    hui::OpenGLTexture texAtlas;
    auto atlas = hui::themeGetAtlasImageData();
    texAtlas.resize(atlas.width, atlas.height);
    texAtlas.updateData(atlas.pixels);
    hui::themeSetAtlasTexture(texAtlas.getHandle());

    auto largeFnt = hui::themeFontGetFromTheme(theme, "title");

    bool exitNow = false;
    f32 sliderVal = 0;
    f32 scrollPos = 0;
    char txt[2000] = { 0 };
    bool chk1 = false, chk2 = false, chk3 = false;

    while (!exitNow)
    {
        HUI_SERVICES.setCurrentWindow(mainWnd);
        HUI_SERVICES.clearBackbuffer({ 0.3f, 0.0f, 0.2f, 1.0f });
        hui::contextGetSettings().deltaTime = hui::getSdl3DeltaTime();
        hui::contextUpdate();

        auto eventCount = hui::inputEventGetCount();

        for (i32 i = 0; i < (i32)(eventCount ? eventCount : 1); i++)
        {
            if (eventCount)
            {
                hui::inputEventSet(hui::inputEventGetAtIndex(i));

                if (hui::inputEventGet().type == hui::InputEvent::Type::WindowClose
                    && hui::inputEventGet().window == mainWnd)
                {
                    exitNow = true;
                }
            }

            bool lastEvent = eventCount == 0 || i == (i32)eventCount - 1;

            hui::nativeWindowSetCurrent(mainWnd);
            hui::renderBegin();
            hui::frameBegin();
            hui::skipRenderingThisFrame(!lastEvent);

            // user drawing code (clear scene / render 3D) would go here

            hui::layoutBegin(hui::Rect(50, 50, 350, 500));
            hui::boxBegin("panel", hui::Color::white, hui::WidgetElementId::PopupBody);
            hui::paddingPush(hui::PaddingType::Layout, hui::Point(15, 15));

            hui::fontPush(largeFnt);
            hui::label("Information");
            hui::fontPop();
            hui::button("Activate shields");
            hui::space();

            hui::sameLineGroupBegin(3);
            hui::check("Option 1", &chk1);
            hui::sameLineGroupNext();
            hui::check("Option 2", &chk2);
            hui::sameLineGroupNext();
            hui::check("Option 3", &chk3);
            hui::sameLineGroupEnd();

            hui::tintPush(hui::Color::cyan);
            hui::button("Browse...");
            hui::tintPop();

            hui::sliderFloat("slider1", 0, 100, sliderVal);
            hui::textInput("txt", txt, 2000, hui::TextInputFlags::None, "Write something here");
            hui::space();

            hui::scrollViewBegin("scroll1", 200, scrollPos);
            hui::labelMultiline(
                "Lorem ipsum dolor sit amet, consectetur adipiscing elit, sed do eiusmod tempor "
                "incididunt ut labore et dolore magna aliqua. Ut enim ad minim veniam, quis nostrud "
                "exercitation ullamco laboris nisi ut aliquip ex ea commodo consequat.",
                hui::HAlignType::Left);
            hui::line();
            hui::button("I AGREE");
            scrollPos = hui::scrollViewEnd().y;

            if (hui::button("Exit"))
                exitNow = true;

            hui::paddingPop(hui::PaddingType::Layout);
            hui::boxEnd();
            hui::layoutEnd();

            hui::frameEnd();
            hui::renderEnd();

            if (lastEvent)
                hui::presentNativeWindow(mainWnd);
        }
    }

    hui::contextDestroy(huiCtx);

    hui::shutdownStdioFileIO(settings.services);
    hui::shutdownFreetype(settings.services);
    hui::shutdownSdl3(settings.services);
    hui::shutdownStbRectPack(settings.services);
    hui::shutdownUtf(settings.services);
    hui::shutdownOpenGL(settings.services);
    hui::shutdown();

    return 0;
}
```

The example apps also call ```horusExamples::makeProcessDpiAware()``` from ```examples/common/dpi_awareness.h``` at startup and embed a per-monitor DPI manifest, so they render 1:1 in physical pixels on high-DPI Windows displays.

## TRANSLATIONS
Every `.json` file in a translation folder is one language, named after its language code (`en-us.json`, `ro.json`, `jp.json`).
The file contains the display name of the language and a flat labels map with the label keys and their translated values.
```JSON
{
    "language": "Română",
    "labels": {
        "menu.file": "Fișier",
        "score_message": "Socorul tău este {{score}} puncte {{type}}!"
    }
}
```
Load the folder once, select a language with its code and translate the UI with `tr`. Inline values are substituted into the `{{name}}` tokens.
```C++
hui::translationLoadFolder("../themes/translations");
hui::translationSetLanguage("ro");

hui::label(hui::tr("menu.file"));
hui::label(hui::tr("score_message", { { "score", 100 }, { "type", "gold" } }));
```
When a language needs glyphs that the current theme fonts do not have, call `fontPrecacheText` or `translationPrecacheLabels`, then rebuild and upload the theme atlas, the same way the level editor example switches languages.

![HUI](docs/images/hui_sample_code.gif)
