#include <horus.h>
#include "json_flowgraph_state.h"
#include "native_file_dialogs.h"
#include "theme.h"
#include "util.h"
#include <float.h>
#include <string.h>
#include <stdio.h>
#include <algorithm>
#include <string>
#include <vector>
#include <map>
#include <functional>
#include <cmath>
#include <cstdint>
#include <filesystem>

#ifndef M_PI
#define M_PI 3.14159265358979323846f
#endif

namespace hui
{

// Generate a simple icon programmatically
typedef void (*IconDrawFn)(Rgba32*, u32, u32);

static HImage createIcon(const char* id, u32 size, IconDrawFn drawFn)
{
	Theme* theme = (Theme*)themeGet();
	if (!theme)
		return 0;

	// Check if already created
	ImageId nid = hashString(id);
	auto iter = theme->images.find(nid);
	if (iter != theme->images.end())
		return iter->second;

	ImageData imgData;
	imgData.width = size;
	imgData.height = size;
	imgData.pixels = new Rgba32[size * size];
	memset(imgData.pixels, 0, sizeof(Rgba32) * size * size);

	// Call the draw function
	drawFn(imgData.pixels, size, size);

	HImage result = themeAddImage(themeGet(), id, imgData);

	delete[] imgData.pixels;
	return result;
}

// Draw an anti-aliased smiley face icon
static void drawSmileyIcon(Rgba32* pixels, u32 w, u32 h)
{
	const f32 size = (f32)std::min(w, h);
	const f32 cx = (f32)w * 0.5f - 0.5f;
	const f32 cy = (f32)h * 0.5f - 0.5f;
	const f32 faceR = size * 0.5f - size * 0.0625f;
	const f32 ringHalf = size * 0.0375f;
	const f32 eyeX = size * 0.19f;
	const f32 eyeY = size * 0.16f;
	const f32 eyeR = size * 0.095f;
	const f32 mouthCY = cy - size * 0.04f;
	const f32 mouthR = size * 0.17f;

	// signed distance to the union of the face ring, eyes and smile, negative is inside
	auto distanceAt = [&](f32 px, f32 py) -> f32
	{
		f32 dx = px - cx;
		f32 dy = py - cy;
		f32 dist = std::sqrt(dx * dx + dy * dy);

		f32 d = std::fabs(dist - faceR) - ringHalf;

		f32 lex = px - (cx - eyeX);
		f32 ley = py - (cy - eyeY);
		f32 eyeL = std::sqrt(lex * lex + ley * ley) - eyeR;
		if (eyeL < d)
			d = eyeL;

		f32 rex = px - (cx + eyeX);
		f32 rey = py - (cy - eyeY);
		f32 eyeRt = std::sqrt(rex * rex + rey * rey) - eyeR;
		if (eyeRt < d)
			d = eyeRt;

		f32 mdx = px - cx;
		f32 mdy = py - mouthCY;
		if (mdy > 0.0f)
		{
			// only the lower arc of the mouth circle forms the smile
			f32 mdist = std::sqrt(mdx * mdx + mdy * mdy);
			f32 mouth = std::fabs(mdist - mouthR) - ringHalf;
			if (mouth < d)
				d = mouth;
		}

		return d;
	};

	for (u32 y = 0; y < h; y++)
	{
		for (u32 x = 0; x < w; x++)
		{
			// 2x2 supersampling for smoother edges
			f32 cov = 0.5f - distanceAt((f32)x + 0.25f, (f32)y + 0.25f);
			cov += 0.5f - distanceAt((f32)x + 0.75f, (f32)y + 0.25f);
			cov += 0.5f - distanceAt((f32)x + 0.25f, (f32)y + 0.75f);
			cov += 0.5f - distanceAt((f32)x + 0.75f, (f32)y + 0.75f);
			cov *= 0.25f;

			if (cov <= 0.0f)
				continue;

			if (cov > 1.0f)
				cov = 1.0f;

			u32 alpha = (u32)(cov * 255.0f + 0.5f);
			pixels[y * w + x] = 0x00FFFFFFu | (alpha << 24);
		}
	}
}

template <typename F>
static void drawIconSdf(Rgba32* pixels, u32 w, u32 h, F distanceAt)
{
	const f32 unit = (f32)std::min(w, h) / 32.0f;

	for (u32 y = 0; y < h; y++)
	{
		for (u32 x = 0; x < w; x++)
		{
			f32 cov = 0.5f - distanceAt(((f32)x + 0.25f) / unit, ((f32)y + 0.25f) / unit) * unit;
			cov += 0.5f - distanceAt(((f32)x + 0.75f) / unit, ((f32)y + 0.25f) / unit) * unit;
			cov += 0.5f - distanceAt(((f32)x + 0.25f) / unit, ((f32)y + 0.75f) / unit) * unit;
			cov += 0.5f - distanceAt(((f32)x + 0.75f) / unit, ((f32)y + 0.75f) / unit) * unit;
			cov *= 0.25f;

			if (cov <= 0.0f)
				continue;

			if (cov > 1.0f)
				cov = 1.0f;

			u32 alpha = (u32)(cov * 255.0f + 0.5f);
			pixels[y * w + x] = 0x00FFFFFFu | (alpha << 24);
		}
	}
}

static f32 iconCircleSdf(f32 px, f32 py, f32 cx, f32 cy, f32 r)
{
	f32 dx = px - cx;
	f32 dy = py - cy;

	return std::sqrt(dx * dx + dy * dy) - r;
}

static f32 iconRoundedBoxSdf(f32 px, f32 py, f32 cx, f32 cy, f32 hw, f32 hh, f32 r)
{
	f32 qx = std::fabs(px - cx) - hw + r;
	f32 qy = std::fabs(py - cy) - hh + r;
	f32 ox = std::max(qx, 0.0f);
	f32 oy = std::max(qy, 0.0f);

	return std::sqrt(ox * ox + oy * oy) + std::min(std::max(qx, qy), 0.0f) - r;
}

static f32 iconBoxSdf(f32 px, f32 py, f32 x0, f32 y0, f32 x1, f32 y1)
{
	return iconRoundedBoxSdf(px, py, (x0 + x1) * 0.5f, (y0 + y1) * 0.5f, (x1 - x0) * 0.5f, (y1 - y0) * 0.5f, 0.0f);
}

static f32 iconRingSdf(f32 px, f32 py, f32 cx, f32 cy, f32 r, f32 halfThickness)
{
	return std::fabs(iconCircleSdf(px, py, cx, cy, r)) - halfThickness;
}

static f32 hierarchyEyeDistanceAt(f32 px, f32 py)
{
	f32 lens = std::max(iconCircleSdf(px, py, 16.0f, 6.0f, 16.5f), iconCircleSdf(px, py, 16.0f, 26.0f, 16.5f));

	return std::min(std::fabs(lens) - 1.1f, iconCircleSdf(px, py, 16.0f, 16.0f, 3.2f));
}

static void drawEyeIcon(Rgba32* pixels, u32 w, u32 h)
{
	drawIconSdf(pixels, w, h, hierarchyEyeDistanceAt);
}

static f32 hierarchyLockDistanceAt(f32 px, f32 py)
{
	f32 body = iconRoundedBoxSdf(px, py, 16.0f, 21.0f, 9.0f, 6.0f, 2.4f);
	f32 cx = 16.0f;
	f32 cy = 12.8f;
	f32 archR = 4.7f;
	f32 archHalf = 1.2f;
	f32 arch = std::max(iconRingSdf(px, py, cx, cy, archR, archHalf), py - cy);
	f32 rightLeg = iconBoxSdf(px, py, cx + archR - archHalf, cy, cx + archR + archHalf, 16.5f);
	f32 leftLeg = iconBoxSdf(px, py, cx - archR - archHalf, cy, cx - archR + archHalf, 16.5f);
	f32 shackle = std::min(arch, std::min(leftLeg, rightLeg));
	f32 d = std::min(body, shackle);
	f32 keyhole = std::min(iconCircleSdf(px, py, 16.0f, 19.8f, 1.35f), iconBoxSdf(px, py, 15.25f, 19.8f, 16.75f, 22.6f));

	return std::max(d, -keyhole);
}

static void drawLockIcon(Rgba32* pixels, u32 w, u32 h)
{
	drawIconSdf(pixels, w, h, hierarchyLockDistanceAt);
}

// a node of the hierarchy widget demo tree
struct DemoHierarchyNode
{
	char label[64] = "";
	i32 parent = -1;
	i32 order = 0;
	bool expanded = true;
	bool visible = true;
	bool locked = false;
	bool isPrefab = false;
};

// draw a right pointing arrow, used as the go to prefab affordance on hierarchy rows
static void drawPrefabArrowIcon(Rgba32* pixels, u32 w, u32 h)
{
	f32 cx = (f32)w * 0.5f;
	f32 cy = (f32)h * 0.5f;
	f32 barHalf = (f32)h * 0.13f;

	for (u32 y = 0; y < h; y++)
	{
		for (u32 x = 0; x < w; x++)
		{
			f32 px = (f32)x + 0.5f;
			f32 py = (f32)y + 0.5f;
			bool inBar = std::fabs(py - cy) <= barHalf && px <= (f32)w * 0.72f;
			bool inHead = px >= (f32)w * 0.55f && px <= (f32)w * 0.82f
				&& std::fabs(py - cy) <= (px - (f32)w * 0.55f) / ((f32)w * 0.27f) * ((f32)h * 0.5f);

			if (inBar || inHead)
				pixels[y * w + x] = 0xFFFFFFFFu;
		}
	}
}

// small lock in the bottom-right corner, drawn over the object icon as a status overlay
static void drawLockOverlayIcon(Rgba32* pixels, u32 w, u32 h)
{
	f32 size = (f32)std::min(w, h) * 0.42f;
	f32 x0 = (f32)w - size;
	f32 y0 = (f32)h - size;
	f32 bodyX0 = x0 + size * 0.16f;
	f32 bodyX1 = x0 + size * 0.84f;
	f32 bodyY0 = y0 + size * 0.42f;
	f32 bodyY1 = y0 + size * 0.86f;
	f32 shackleX = x0 + size * 0.5f;
	f32 shackleY = y0 + size * 0.42f;
	f32 shackleR = size * 0.24f;
	f32 shackleHalf = size * 0.08f;

	for (u32 y = 0; y < h; y++)
	{
		for (u32 x = 0; x < w; x++)
		{
			f32 px = (f32)x + 0.5f;
			f32 py = (f32)y + 0.5f;
			bool inBody = px >= bodyX0 && px <= bodyX1 && py >= bodyY0 && py <= bodyY1;
			f32 dx = px - shackleX;
			f32 dy = py - shackleY;
			f32 dist = std::sqrt(dx * dx + dy * dy);
			bool inShackle = py <= shackleY && std::fabs(dist - shackleR) <= shackleHalf;

			if (inBody || inShackle)
				pixels[y * w + x] = 0xFFFFFFFFu;
		}
	}
}

struct DemoState
{
	// button
	int buttonClickCount = 0;

	// textInput
	char textBasic[256] = "Hello World";
	char textNumeric[256] = "42";
	char textHex[256] = "FF";
	char textDefault[256] = "";
	char textPassword[256] = "secret";
	char textAutoSelect[256] = "Select me";
	char textPushedFont[256] = "Pushed font input";

	// IME composition observer, updated from the raw TextEditing event stream
	char imeComposition[64] = "";
	i32 imeCompositionCursor = 0;
	i32 imeCompositionLength = 0;
	bool imeComposing = false;
	char textChineseIme[256] = "\344\275\240\345\245\275\357\274\214\344\270\226\347\225\214\357\274\201\344\270\255\346\226\207\350\276\223\345\205\245\346\265\213\350\257\225";
	HFont chineseFont = nullptr;
	HTheme chineseFontTheme = nullptr;

	// markdown
	bool expandMarkdown = false;
	bool disableMarkdown = false;
	bool markdownSampleLoaded = false;
	std::string markdownText;
	std::string markdownFilePath;
	std::string markdownClickedLink;
	Point markdownScrollPos = { 0, 0 };

	// message box
	bool expandMessageBox = false;
	bool disableMessageBox = false;
	bool messageBoxOpen = false;
	i32 messageBoxButtonsIndex = 0;
	i32 messageBoxImageIndex = 0;
	MessageBoxButtons messageBoxResult = MessageBoxButtons::None;

	// textInput Multiline
	char multiText[4096] =
		"-- demo.lua\n"
		"local function greet(name)\n"
		"\tlocal message = \"Hello, \" .. name\n"
		"\tprint(message)\n"
		"\treturn #message\n"
		"end\n"
		"\n"
		"for i = 1, 10 do\n"
		"\tif i % 2 == 0 then\n"
		"\t\tgreet('user' .. i)\n"
		"\tend\n"
		"end\n";

	// slider
	i32 sliderIntVal = 50;
	i32 sliderIntStepped = 0;
	f32 sliderFloatVal = 0.5f;
	f32 sliderFloatStepped = 0.0f;

	// undo history demo
	bool expandHistory = false;
	bool disableHistory = false;
	i32 historyValue = 25;
	i32 historyEditStartValue = 25;
	bool historyEditing = false;

	// comboSlider
	i32 comboSliderInt = 0;
	i32 comboSliderIntRanged = 50;
	f32 comboSliderFloat = 0.0f;
	f32 comboSliderFloatCustomString = 0.0f;
	f32 comboSliderFloatRanged = 0.5f;
	f32 comboSliderNullFloat = 0.75f;
	bool comboSliderNullAssigned = false;
	f32 comboSliderPushedFont = 0.0f;

	// circularSlider
	f32 circularVal = 0.5f;
	f32 circularTwoSide = 0.0f;
	f32 circularVal2 = 50.0f;
	f32 circularVal3 = 0.7f;

	// progress
	f32 progressValue = 0.0f;
	f32 progressValueReal = 0.0f;

	// lines & primitives
	f32 lineTiltAnim = 0.0f;
	f32 pieSweepAnim = 0.0f;

	// check
	bool checkA = true;
	bool checkB = false;
	bool triStateSelectAll = false;
	bool triStateIndeterminate = false;
	bool triState1 = true;
	bool triState2 = false;

	// checkFlag
	u32 checkFlags = 0;

	// toggle
	bool toggleA = true;
	bool toggleB = false;

	// button Group
	u32 buttonGroupVal = 0;

	// icon button dropdown popups
	bool iconButtonSpecialPopup = false;
	bool iconButtonMenuPopup = false;
	bool iconButtonPopupAddCamera = true;
	i32 iconButtonPopupGridSize = 32;
	u32 iconButtonMenuSelection = 0;

	// radio
	i32 radioVal = 0;

	// dropdown
	i32 dropdownSel = 0;
	i32 dropdownNoSel = -1;

	// list
	bool listSelected[5] = {};

	// expandable states (managed internally by expandable())
	bool expandButton = false;
	bool expandTextInput = false;
	bool expandAnimationEditor = false;
	bool expandMultiline = false;
	bool expandSlider = false;
	bool expandComboSlider = false;
	bool expandCircularSlider = false;
	bool expandProgress = false;
	bool expandSpinner = false;
	bool expandCheck = false;
	bool expandToggle = false;
	bool expandRadio = false;
	bool expandLabel = false;
	bool expandExpandable = false;
	bool expandDropdown = false;
	bool expandList = false;
	bool expandSelectable = false;
	bool expandSeparators = false;
	bool expandLink = false;
	bool expandTabs = false;
	bool expandBox = false;
	bool expandColorPicker = false;
	bool expandDateTimePicker = false;
	bool expandVecEditors = false;
	bool expandImages = false;
	bool expandMenus = false;
	bool expandViewport = false;
	bool expandCustomWidget = false;
	bool expandObjectRef = false;
	bool expandTable = false;
	bool expandTooltip = false;
	bool expandPopup = false;
	bool expandScrollView = false;
	bool expandCustomFileDialog = false;

	// added: Tree nodes demo expand flag
	bool expandTreeNodes = false;

	// disabled states
	bool disableButton = false;
	bool disableTextInput = false;
	bool disableAnimationEditor = false;
	bool disableMultiline = false;
	bool disableSlider = false;
	bool disableComboSlider = false;
	bool disableCircularSlider = false;
	bool disableProgress = false;
	bool disableCheck = false;
	bool disableToggle = false;
	bool disableRadio = false;
	bool disableLabel = false;
	bool disableExpandable = false;
	bool disableDropdown = false;
	bool disableList = false;
	bool disableSelectable = false;
	bool disableSeparators = false;
	bool disableLink = false;
	bool disableTabs = false;
	bool disableBox = false;
	bool disableColorPicker = false;
	bool disableDateTimePicker = false;
	bool disableVecEditors = false;
	bool disableImages = false;
	bool disableMenus = false;
	bool disableViewport = false;
	bool disableCustomWidget = false;
	bool disableObjectRef = false;
	bool disableTable = false;
	bool disableTooltip = false;
	bool disablePopup = false;
	bool disableScrollView = false;
	bool disableCustomFileDialog = false;

	// added: Tree nodes demo disable flag
	bool disableTreeNodes = false;

	// popup demo
	bool showPopup = false;

	// custom file dialog demo
	char customFileDialogResult[256] = "";
	u32 customFileDialogMode = 0;

	// overlay toolbars demo
	bool showMainToolbar = true;
	bool showToolsToolbar = true;
	bool showFloatingToolbar = true;
	bool collapseMainToolbar = false;
	bool collapseMainToolbarDirty = false;
	bool toolbarTogglePlay = false;
	bool toolbarToggleLoop = false;
	bool toolbarToggleGrid = true;
	bool toolbarToggleSnap = true;
	bool toolbarToggleMode = false;
	int toolbarClickCount = 0;
	i32 toolbarSelectedShape = 0;
	i32 toolbarSelectedAlign = 1;
	Point toolbarGridPan;
	f32 toolbarGridZoom = 1.0f;
	bool toolbarGridPanning = false;
	bool toolbarGridAltDown = false;
	Point toolbarGridPanStartMouse;
	Point toolbarGridPanStartValue;
	bool expandOverlayToolbar = false;

	OverlayDockZone mainToolbarDockZone = OverlayDockZone::TopToolbar;
	OverlayDockZone toolsToolbarDockZone = OverlayDockZone::LeftToolbar;
	OverlayDockZone floatingToolbarDockZone = OverlayDockZone::Floating;
	Point floatingToolbarPos = { 320, 120 };

	// icons
	HImage iconSmiley = 0;
	HImage iconLockOverlay = 0;
	HImage iconEye = 0;
	HImage iconLock = 0;

	// link demo
	int linkClickCount = 0;

	// spline editor demo (overlay toolbars canvas)
	struct SplineEditState
	{
		enum class DragType
		{
			None,
			Center,
			LeftTangent,
			RightTangent,
			ControlPoint,
			Segment
		};

		std::vector<SplineControlPoint> points;
		i32 curveType = 0;
		bool closed = false;
		int selected = -1;
		int hover = -1;
		DragType dragType = DragType::None;
		DragType hoverType = DragType::None;
		int contextMenuPoint = -1;
		bool contextMenuDismiss = false;
		int controlSegment = -1;
		Point contextMenuPos;
		Point dragStartMouse;
		Point dragStartCenter;
		Point dragStartLeft;
		Point dragStartRight;
		Point dragStartControl;
		int dragSegment = -1;
		f32 dragSegmentT = 0.5f;
	};
	SplineEditState splineEditor;

	// paragraph demo
	int paragraphLinkClicks = 0;
	int paragraphButtonClicks = 0;

	// tabs
	TabIndex selectedTab = 0;

	// color picker
	Color pickerColor = Color(1.0f, 0.0f, 0.0f, 1.0f);
	Color customPickerColors[16] = {};
	u32 customPickerColorCount = 0;

	// date time picker
	DateTime pickerDateTime = DateTime(2026, 12, 1, 14, 30, 0);
	bool dateTimeSeconds = false;

	// Animation editor
	AnimationEditorState animationEditorState;
	bool animationEditorInitialized = false;
	char animationEditorTag[AnimationEditorKey::maxTagSize] = { 0 };
	i32 animationEditorTagChannel = -1;
	i32 animationEditorTagKey = -1;

	// Sequencer
	SequencerState sequencerState;
	bool sequencerInitialized = false;
	bool expandSequencer = false;
	bool disableSequencer = false;

	// Lottie player
	bool expandLottie = false;
	bool disableLottie = false;
	bool lottieInitialized = false;
	std::vector<HLottieAnimation> lottieAnimations;
	std::vector<LottiePlayerState> lottieStates;
	std::vector<std::string> lottieNames;
	std::vector<std::string> lottieFiles;
	std::string lottieFolder;
	std::filesystem::file_time_type lottieFolderTime;
	bool lottieFolderTimeValid = false;
	i32 lottieSelected = 0;

	// Performance profiler
	PerfProfilerState perfProfilerState;
	bool expandPerfProfiler = false;
	bool disablePerfProfiler = false;
	bool perfProfilerCaptureDemo = true;

	// Flowgraph
	FlowGraphState flowGraphState;
	bool flowGraphInitialized = false;
	bool expandFlowGraph = false;
	bool disableFlowGraph = false;
	i32 flowGraphLinkStyle = 0;
	bool flowGraphOneToOne = true;

	// Plot
	bool expandPlot = false;
	bool disablePlot = false;
	bool plotAnimate = true;
	bool plotResetView = true;
	bool plotInitialized = false;
	i32 plotType = 0;
	f32 plotPhase = 0.0f;
	std::vector<f32> plotXs;
	std::vector<f32> plotSignalA;
	std::vector<f32> plotSignalB;
	std::vector<f32> plotSamples;
	std::vector<f32> plotBarsX;
	std::vector<f32> plotBarsY;
	std::vector<f32> plotErrNeg;
	std::vector<f32> plotErrPos;
	std::vector<f32> plotStemXs;
	std::vector<f32> plotStemYs;
	std::vector<f32> plotLineValues;
	std::vector<f32> plotDigitalXs;
	std::vector<f32> plotDigitalYs;
	std::vector<f32> plotHistogramSamples;
	std::vector<f32> plotHeatmapValues;
	std::vector<f32> plotBarGroupValues;

	// 3D plot
	bool expandPlot3D = false;
	bool disablePlot3D = false;
	bool plot3dAnimate = true;
	bool plot3dResetView = true;
	bool plot3dInitialized = false;
	i32 plot3dType = 0;
	f32 plot3dPhase = 0.0f;
	std::vector<Point3> plot3dLinePoints;
	std::vector<Point3> plot3dScatterPoints;
	std::vector<Point3> plot3dSurfacePoints;
	std::vector<Point3> plot3dBarBases;
	std::vector<f32> plot3dBarHeights;
	std::vector<Point3> plot3dMeshVertices;
	std::vector<u32> plot3dMeshIndices;

	// vec editors
	f32 vec2x = 1.0f, vec2y = 2.0f;
	f32 vec3x = 1.0f, vec3y = 2.0f, vec3z = 3.0f;
	f32 vec4x = 1.0f, vec4y = 2.0f, vec4z = 3.0f, vec4w = 4.0f;
	f64 dvec2x = 1.0, dvec2y = 2.0;
	f64 dvec3x = 1.0, dvec3y = 2.0, dvec3z = 3.0;
	f64 dvec4x = 1.0, dvec4y = 2.0, dvec4z = 3.0, dvec4w = 4.0;
	f32 multiBaseX = 1.0f, multiBaseY = 2.0f, multiBaseZ = 3.0f;
	bool multiDiffX = true, multiDiffY = false, multiDiffZ = true;

	// image & Texture
	HImage demoImage = nullptr;
	HTexture demoTexture = nullptr;

	// objectRef
	void* objectRefValue1 = nullptr;
	bool objectRefModified1 = false;
	void* objectRefValue2 = nullptr;
	bool objectRefModified2 = false;
	void* objectRefValue3 = nullptr;
	bool objectRefModified3 = false;
	void* objectRefEmpty = nullptr;
	bool objectRefEmptyModified = false;

	// virtual List
	bool expandVirtualList = false;
	bool disableVirtualList = false;
	i32 virtualListCount = 100000;
	
	// drag & Drop Demo
	bool expandDragDrop = false;
	int dragDropSrcA = 0;
	int dragDropSrcB = 0;
	void* dragDropTargetAValue = nullptr;
	void* dragDropTargetBValue = nullptr;
	void* dragDropTargetCValue = nullptr;
	std::vector<std::string> dragListA = { "Apple", "Banana", "Cherry", "Date" };
	std::vector<std::string> dragListB = { "Eclair", "Fig", "Grape" };
	i32 dragListIdxA = -1;
	i32 dragListIdxB = -1;
	Point dragScrollListA = { 0, 0 };
	Point dragScrollListB = { 0, 0 };
	bool imageSlots[3] = {};

	// inspector
	bool expandPropertyGrid = false;
	bool disablePropertyGrid = false;
	char pgMeshName[128] = "MonkeyMesh.obj";
	char pgTag[64] = "enemy_medium";
	i32 pgLayer = 3;
	i32 pgVertexCount = 25464;
	i32 pgTriangleCount = 50972;
	i32 pgLodLevel = 0;
	f32 pgPos[3] = { 0.0f, 0.0f, 0.0f };
	f32 pgRot[3] = { 0.0f, 0.0f, 0.0f };
	f32 pgScale[3] = { 1.0f, 1.0f, 1.0f };
	f32 pgBoundsMin[3] = { -1.5f, -0.8f, -0.7f };
	f32 pgBoundsMax[3] = { 1.5f, 0.8f, 0.7f };
	Color pgAlbedoColor = Color(0.8f, 0.6f, 0.3f, 1.0f);
	Color pgEmissionColor = Color(0.0f, 0.0f, 0.0f, 1.0f);
	f32 pgRoughness = 0.65f;
	f32 pgMetalness = 0.1f;
	f32 pgOpacity = 1.0f;
	i32 pgShadingMode = 3;
	char pgTexturePath[256] = "textures/marble_diffuse.png";
	bool pgCastShadows = true;
	bool pgReceiveShadows = true;
	bool pgDoubleSided = false;
	bool pgSmoothNormals = true;
	bool pgWireframe = false;
	bool pgFrustumCulling = true;
	i32 pgCullMode = 1;
	i32 pgDrawPriority = 100;
	bool pgGroupIdentity = true;
	bool pgGroupGeometry = true;
	bool pgGroupTransform = true;
	bool pgGroupMaterial = true;
	bool pgGroupRender = true;

	Point scrollPos = { 0, 0 };

	bool initialized = false;

	Point demoScrollPos = { 0, 0 };

	// tree demo internal state (controlled expansion)
	bool treeRootExpanded = true;
	bool treeFolderAExpanded = false;
	bool treeFolderBExpanded = false;

	// hierarchy widget demo
	bool expandHierarchy = false;
	bool disableHierarchy = false;
	std::vector<DemoHierarchyNode> hierarchyNodes;
	std::vector<u32> hierarchyRows;
	i32 hierarchySelected = -1;
	std::vector<i32> hierarchySelection;
	i32 hierarchyAnchor = -1;
	i32 hierarchyPendingClickCollapse = -1;
	i32 hierarchyRenameNode = -1;
	i32 hierarchyRenameOnRelease = -1;
	char hierarchyRenameText[128] = { 0 };
	bool hierarchyRenameJustStarted = false;
	bool hierarchyRenameCancelled = false;
	bool hierarchyRenameHadFocus = false;
	Point hierarchyScroll = { 0, 0 };
	HierarchyDragState hierarchyDrag;
	HImage iconPrefabArrow = 0;
	char hierarchyInfo[128] = { 0 };

	// invisible table with 3 lists
	std::vector<std::string> tableListA = { "Apple", "Banana", "Cherry", "Date", "Elderberry" };
	std::vector<std::string> tableListB = { "Fig", "Grape", "Honeydew", "Kiwi" };
	std::vector<std::string> tableListC = { "Lemon", "Mango", "Nectarine", "Orange", "Papaya", "Quince" };
	i32 tableListIdxA = -1;
	i32 tableListIdxB = -1;
	i32 tableListIdxC = -1;
	Point tableScrollA = { 0, 0 };
	Point tableScrollB = { 0, 0 };
	Point tableScrollC = { 0, 0 };

	// complex table with spans, nested tables and widgets
	bool complexEnable = true;
	bool complexVisible = true;
	bool complexInnerAuto = true;
	bool complexInnerLock = false;
	bool complexCheckA = true;
	bool complexCheckB = false;
	bool complexCheckC = true;
	i32 complexMode = 1;
	i32 complexInnerMode = 0;
	i32 complexHealth = 75;
	f32 complexWeight = 2.5f;
	f32 complexVec[3] = { 1.0f, 2.0f, 3.0f };
	Color complexColor = Color::fromU8(80, 140, 220);
	char complexName[64] = "Player";

	~DemoState()
	{
		for (HLottieAnimation animation : lottieAnimations)
		{
			if (animation)
				lottieAnimationDestroy(animation);
		}
	}
};

static DemoState demo;

// the custom value widget of the Texture Map property, a text input plus a browse button
static void demoPropertyGridTexture(void* userData, void* value)
{
	auto state = (DemoState*)userData;

	WidgetElementInfo btnBody;
	themeGetWidgetElementInfo(WidgetElementId::ButtonBody, WidgetStateType::Normal, btnBody);
	f32 btnWidth = (btnBody.border * 2.0f + renderGetTextSize("Browse").x) * scaleGet();
	f32 spacingPx = 5.0f * scaleGet();
	widgetSetNextWidth((layoutGetSize().x - btnWidth - spacingPx) / scaleGet());
	textInput("##pgTexture", state->pgTexturePath, sizeof(state->pgTexturePath));
	sameLine();

	if (button("Browse"))
	{
		char path[512];

		if (openFileDialog("*.*;*.png;*.jpg;*.jpeg;*.bmp;*.tga", "", path, sizeof(path)))
			snprintf(state->pgTexturePath, sizeof(state->pgTexturePath), "%s", path);
	}
}

static u32 demoHierarchyItemCount(void* userData)
{
	auto state = (DemoState*)userData;

	return (u32)state->hierarchyRows.size();
}

static bool demoHierarchyIsSelected(const DemoState& demo, i32 nodeIndex)
{
	if (nodeIndex < 0)
		return false;

	if (demo.hierarchySelected == nodeIndex)
		return true;

	for (i32 selected : demo.hierarchySelection)
		if (selected == nodeIndex)
			return true;

	return false;
}

// returns the whole selection, primary node first, without duplicates
static std::vector<i32> demoHierarchySelectionList(const DemoState& demo)
{
	std::vector<i32> selection;

	auto addNode = [&selection](i32 node)
	{
		if (node >= 0 && std::find(selection.begin(), selection.end(), node) == selection.end())
			selection.push_back(node);
	};

	addNode(demo.hierarchySelected);

	for (i32 node : demo.hierarchySelection)
		addNode(node);

	return selection;
}

// store a selection, keeping the primary node separate from the extra selected ones
static void demoHierarchySetSelection(DemoState& demo, const std::vector<i32>& selection, i32 primary = -1)
{
	std::vector<i32> uniqueSelection;

	for (i32 node : selection)
	{
		if (node >= 0 && std::find(uniqueSelection.begin(), uniqueSelection.end(), node) == uniqueSelection.end())
			uniqueSelection.push_back(node);
	}

	if (primary < 0 || std::find(uniqueSelection.begin(), uniqueSelection.end(), primary) == uniqueSelection.end())
		primary = uniqueSelection.empty() ? -1 : uniqueSelection.back();

	demo.hierarchySelected = primary;
	demo.hierarchySelection.clear();

	for (i32 node : uniqueSelection)
	{
		if (node != primary)
			demo.hierarchySelection.push_back(node);
	}
}

static i32 demoHierarchyRowIndex(const DemoState& demo, i32 nodeIndex)
{
	for (i32 i = 0; i < (i32)demo.hierarchyRows.size(); i++)
	{
		if ((i32)demo.hierarchyRows[i] == nodeIndex)
			return i;
	}

	return -1;
}

// children of a node, sorted by their sibling order
static std::vector<i32> demoHierarchyChildren(const DemoState& demo, i32 parent)
{
	std::vector<i32> children;

	for (i32 i = 0; i < (i32)demo.hierarchyNodes.size(); i++)
	{
		if (demo.hierarchyNodes[i].parent == parent)
			children.push_back(i);
	}

	std::sort(children.begin(), children.end(), [&demo](i32 a, i32 b)
	{
		return demo.hierarchyNodes[a].order < demo.hierarchyNodes[b].order;
	});

	return children;
}

static void demoHierarchySelectSingle(DemoState& demo, i32 nodeIndex)
{
	demoHierarchySetSelection(demo, { nodeIndex }, nodeIndex);
	demo.hierarchyAnchor = nodeIndex;
}

static void demoHierarchyToggleSelection(DemoState& demo, i32 nodeIndex)
{
	std::vector<i32> selection = demoHierarchySelectionList(demo);
	auto iter = std::find(selection.begin(), selection.end(), nodeIndex);

	if (iter != selection.end())
	{
		bool wasPrimary = demo.hierarchySelected == nodeIndex;

		selection.erase(iter);
		demoHierarchySetSelection(demo, selection, wasPrimary ? -1 : demo.hierarchySelected);
	}
	else
	{
		selection.push_back(nodeIndex);
		demoHierarchySetSelection(demo, selection, nodeIndex);
	}

	demo.hierarchyAnchor = nodeIndex;
}

static void demoHierarchySelectRange(DemoState& demo, i32 nodeIndex, bool additive)
{
	i32 targetIndex = demoHierarchyRowIndex(demo, nodeIndex);
	i32 anchor = demo.hierarchyAnchor >= 0 ? demo.hierarchyAnchor : demo.hierarchySelected;
	i32 anchorIndex = demoHierarchyRowIndex(demo, anchor);

	if (demo.hierarchyAnchor < 0)
		demo.hierarchyAnchor = anchor;

	if (targetIndex < 0 || anchorIndex < 0)
	{
		// the anchor is not visible anymore, fall back to a normal click
		demoHierarchySelectSingle(demo, nodeIndex);
		return;
	}

	if (anchorIndex > targetIndex)
		std::swap(anchorIndex, targetIndex);

	std::vector<i32> selection;

	if (additive)
		selection = demoHierarchySelectionList(demo);

	for (i32 i = anchorIndex; i <= targetIndex; i++)
	{
		i32 rowNode = (i32)demo.hierarchyRows[i];

		if (std::find(selection.begin(), selection.end(), rowNode) == selection.end())
			selection.push_back(rowNode);
	}

	demoHierarchySetSelection(demo, selection, nodeIndex);
}

// start an in-place rename of the node, drawn by the hierarchy widget instead of the row label
static void demoHierarchyBeginRename(DemoState& demo, i32 nodeIndex)
{
	if (nodeIndex < 0 || nodeIndex >= (i32)demo.hierarchyNodes.size())
		return;

	demo.hierarchyRenameNode = nodeIndex;
	demo.hierarchyRenameOnRelease = -1;
	demo.hierarchyRenameCancelled = false;
	demo.hierarchyRenameJustStarted = true;
	demo.hierarchyRenameHadFocus = false;
	demo.hierarchyDrag = HierarchyDragState();
	snprintf(demo.hierarchyRenameText, sizeof(demo.hierarchyRenameText), "%s", demo.hierarchyNodes[nodeIndex].label);
	forceRepaint();
}

static bool demoHierarchyItem(void* userData, u32 index, HierarchyItemInfo& outItem)
{
	auto state = (DemoState*)userData;

	if (index >= state->hierarchyRows.size())
		return false;

	i32 nodeIndex = (i32)state->hierarchyRows[index];
	const DemoHierarchyNode& node = state->hierarchyNodes[nodeIndex];

	// the depth is the number of ancestors
	outItem.depth = 0;

	for (i32 parent = node.parent; parent >= 0; parent = state->hierarchyNodes[parent].parent)
		outItem.depth++;

	outItem.label = node.label;
	outItem.icon = themeGetImage(themeGet(), "__WHITEIMAGE__");
	outItem.flags = HierarchyItemFlags::None;

	bool hasChildren = false;

	for (const DemoHierarchyNode& other : state->hierarchyNodes)
	{
		if (other.parent == nodeIndex)
		{
			hasChildren = true;
			break;
		}
	}

	if (hasChildren)
		outItem.flags = outItem.flags | HierarchyItemFlags::HasChildren;

	if (node.expanded)
		outItem.flags = outItem.flags | HierarchyItemFlags::Expanded;

	if (demoHierarchyIsSelected(*state, nodeIndex))
		outItem.flags = outItem.flags | HierarchyItemFlags::Selected;

	// left gutter icons: visibility and lock, dimmed on hover while the flag is off
	outItem.leftIconCount = 2;
	outItem.leftIcons[0].image = demo.iconEye;
	outItem.leftIcons[0].visible = !node.visible;
	outItem.leftIcons[0].dimmed = node.visible;
	outItem.leftIcons[1].image = demo.iconLock;
	outItem.leftIcons[1].visible = node.locked;
	outItem.leftIcons[1].dimmed = !node.locked;

	// locked rows also show a small lock overlay on the object icon
	if (node.locked)
		outItem.iconOverlay = demo.iconLockOverlay;

	// prefabs stand out with a custom text color and a go to prefab end icon
	if (node.isPrefab)
	{
		outItem.textColor = Color::fromU8(102, 178, 255);
		outItem.endIcon = demo.iconPrefabArrow;
	}

	// the root row shows the custom end icon and a trailing row button
	if (nodeIndex == 0)
	{
		outItem.endIcon = demo.iconSmiley;
		outItem.buttonCount = 1;
		outItem.buttons[0].image = demo.iconSmiley;
	}

	return true;
}

struct DemoHistoryValue
{
	i32* target = nullptr;
	i32 oldValue = 0;
	i32 newValue = 0;
};

static void demoHistoryUndoValue(void* userData)
{
	DemoHistoryValue* data = (DemoHistoryValue*)userData;

	*data->target = data->oldValue;
}

static void demoHistoryRedoValue(void* userData)
{
	DemoHistoryValue* data = (DemoHistoryValue*)userData;

	*data->target = data->newValue;
}

static void demoHistoryDiscardValue(void* userData)
{
	delete (DemoHistoryValue*)userData;
}

static void demoHistoryPushValue(i32 oldValue, i32 newValue)
{
	DemoHistoryValue* data = new DemoHistoryValue();

	data->target = &demo.historyValue;
	data->oldValue = oldValue;
	data->newValue = newValue;
	historyPush("Change Value", demoHistoryUndoValue, demoHistoryRedoValue, data, demoHistoryDiscardValue);
}

static void demoOnToolbarNew()
{
	demo.toolbarClickCount++;
}

static void demoOnToolbarOpen()
{
	demo.toolbarClickCount++;
}

static void demoOnToolbarSave()
{
	demo.toolbarClickCount++;
}

static void demoOnToolbarResetView()
{
	demo.toolbarClickCount++;
}

static void demoOnToolbarMove()
{
	demo.toolbarClickCount++;
}

static void demoOnToolbarRotate()
{
	demo.toolbarClickCount++;
}

static void demoOnToolbarScale()
{
	demo.toolbarClickCount++;
}

static void demoOnToolbarSnap(bool enabled)
{
	demo.toolbarToggleSnap = enabled;
}

static void demoOnToolbarSelectShape(i32 index)
{
	demo.toolbarSelectedShape = index;
}

static void demoOnToolbarSelectAlign(i32 index)
{
	demo.toolbarSelectedAlign = index;
}

static const char* demoToolbarShapeItems[] = { "Rectangle", "Circle", "Triangle", "Hexagon", "Star" };
static const char* demoToolbarAlignItems[] = { "Left", "Center", "Right", "Justify" };

// ------------------------------------------------------------------
// paragraph demo helpers (rich text style help text)
// ------------------------------------------------------------------
enum class ParagraphItemType
{
	Text,
	Link,
	Button,
	Image
};

struct ParagraphItem
{
	ParagraphItemType type = ParagraphItemType::Text;
	std::string text;
	HImage image = 0;
};

static f32 paragraphItemWidth(const ParagraphItem& item, f32 imageHeight)
{
	WidgetElementInfo labelBody;
	themeGetWidgetElementInfo(WidgetElementId::LabelBody, WidgetStateType::Normal, labelBody);
	WidgetElementInfo linkBody;
	themeGetWidgetElementInfo(WidgetElementId::LinkBody, WidgetStateType::Normal, linkBody);
	WidgetElementInfo btnBody;
	themeGetWidgetElementInfo(WidgetElementId::ButtonBody, WidgetStateType::Normal, btnBody);

	switch (item.type)
	{
	case ParagraphItemType::Text:
		return fontGetTextSize(labelBody.font, item.text.c_str()).x;

	case ParagraphItemType::Link:
		return fontGetTextSize(linkBody.font, item.text.c_str()).x;

	case ParagraphItemType::Button:
		return (btnBody.border * 2.0f + fontGetTextSize(btnBody.font, item.text.c_str()).x) * scaleGet();

	case ParagraphItemType::Image:
	{
		Point imgSize = imageGetDimensions(item.image);

		if (imgSize.x <= 0.0f || imgSize.y <= 0.0f)
		{
			return 0.0f;
		}

		f32 imgWidth = imgSize.x * scaleGet();
		f32 imgHeight = imgSize.y * scaleGet();
		f32 targetHeight = imageHeight * scaleGet();

		if (imgHeight >= targetHeight && targetHeight > 0)
		{
			imgWidth *= targetHeight / imgHeight;
		}

		return imgWidth;
	}
	}

	return 0.0f;
}

static void paragraphItemEmit(const ParagraphItem& item, u32 index, f32 imageHeight, int& linkClicks, int& buttonClicks)
{
	switch (item.type)
	{
	case ParagraphItemType::Text:
		label((item.text + "##paraText" + std::to_string(index)).c_str());
		break;

	case ParagraphItemType::Link:
		if (link((item.text + "##paraLink" + std::to_string(index)).c_str()))
		{
			linkClicks++;
		}
		break;

	case ParagraphItemType::Button:
		if (button((item.text + "##paraButton" + std::to_string(index)).c_str()))
		{
			buttonClicks++;
		}
		break;

	case ParagraphItemType::Image:
		if (item.image)
		{
			image(item.image, imageHeight, HAlignType::Left);
		}
		break;
	}
}

// draws the given items as a flowing paragraph, wrapping inside the current layout width
static void paragraphDraw(const ParagraphItem* items, u32 count, f32 imageHeight, int& linkClicks, int& buttonClicks)
{
	auto& padding = widgetGetPadding();
	f32 availableWidth = layoutGetSize().x - padding.x * 2.0f * scaleGet();
	f32 itemSpacing = sameLineSpacingGet() * scaleGet();
	f32 lineWidth = 0.0f;
	bool firstOnLine = true;

	for (u32 i = 0; i < count; i++)
	{
		f32 itemWidth = paragraphItemWidth(items[i], imageHeight);
		f32 gap = firstOnLine ? 0.0f : itemSpacing;

		if (!firstOnLine && lineWidth + gap + itemWidth > availableWidth)
		{
			// item does not fit on the current line, move it to the next one
			firstOnLine = true;
			lineWidth = 0.0f;
			gap = 0.0f;
		}

		if (!firstOnLine)
		{
			sameLine();
		}

		paragraphItemEmit(items[i], i, imageHeight, linkClicks, buttonClicks);
		lineWidth += gap + itemWidth;
		firstOnLine = false;
	}
}

// ------------------------------------------------------------------
// custom file dialog demo: a tiny hardcoded virtual file system
// ------------------------------------------------------------------
namespace
{
struct DemoVfsEntry
{
	std::string name;
	bool isDirectory;
};

std::vector<DemoVfsEntry> demoVfsRoot = {
	{ "Assets", true },
	{ "Scenes", true },
	{ "Shaders", true },
	{ "game.lua", false },
	{ "readme.txt", false },
	{ "splash.png", false },
};

std::vector<DemoVfsEntry> demoVfsAssets = {
	{ "Audio", true },
	{ "Meshes", true },
	{ "Textures", true },
	{ "car.fbx", false },
	{ "house.fbx", false },
};

std::vector<DemoVfsEntry> demoVfsAssetsAudio = {
	{ "shoot.wav", false },
	{ "theme.ogg", false },
};

std::vector<DemoVfsEntry> demoVfsScenes = {
	{ "level1.lua", false },
	{ "level2.lua", false },
};

std::vector<DemoVfsEntry> demoVfsShaders = {
	{ "default.frag", false },
	{ "default.vert", false },
};

// folders created while the demo dialog is open, keyed by the path they live in
std::map<std::string, std::vector<DemoVfsEntry>> demoVfsExtras;

const std::vector<DemoVfsEntry>* demoVfsLookup(const char* path)
{
	if (strcmp(path, "/") == 0) return &demoVfsRoot;
	if (strcmp(path, "/Assets") == 0) return &demoVfsAssets;
	if (strcmp(path, "/Assets/Audio") == 0) return &demoVfsAssetsAudio;
	if (strcmp(path, "/Scenes") == 0) return &demoVfsScenes;
	if (strcmp(path, "/Shaders") == 0) return &demoVfsShaders;
	return nullptr;
}

void demoCustomFileDialogList(const char* path, std::vector<CustomFileDialogEntry>& outEntries, void* userData)
{
	const std::vector<DemoVfsEntry>* src = demoVfsLookup(path);

	if (src)
	{
		for (const auto& entry : *src)
		{
			CustomFileDialogEntry outEntry;
			outEntry.name = entry.name;
			outEntry.isDirectory = entry.isDirectory;
			outEntries.push_back(outEntry);
		}
	}

	auto extrasIt = demoVfsExtras.find(path);

	if (extrasIt != demoVfsExtras.end())
	{
		for (const auto& entry : extrasIt->second)
		{
			CustomFileDialogEntry outEntry;
			outEntry.name = entry.name;
			outEntry.isDirectory = entry.isDirectory;
			outEntries.push_back(outEntry);
		}
	}
}

static bool demoCustomFileDialogCreateFolder(const char* path, const char* folderName, void* userData)
{
	std::vector<CustomFileDialogEntry> entries;
	demoCustomFileDialogList(path, entries, nullptr);

	for (const auto& entry : entries)
	{
		if (entry.name == folderName)
			return false;
	}

	DemoVfsEntry newEntry;
	newEntry.name = folderName;
	newEntry.isDirectory = true;
	demoVfsExtras[path].push_back(newEntry);
	return true;
}

static void demoCustomFileDialogPreview(const char* path, const Rect& previewRect, void* userData)
{
	renderSetFillStyle(Color::fromU8(42, 42, 42, 255));
	renderDrawSolidRectangle(previewRect);
	
	renderSetColor(Color::white);
	HFont previewFont = themeFontGet("normal");

	if (previewFont)
		rendererFontPush(previewFont);

	renderDrawTextInBox(path, previewRect, HAlignType::Center, VAlignType::Center);

	if (previewFont)
		rendererFontPop();
}

static void demoInitAnimationEditor(AnimationEditorState& state)
{
	state.channels.clear();
	state.viewMode = AnimationEditorViewMode::Keyframes;
	state.startTime = 0.0f;
	state.endTime = 5.0f;
	state.cursorTime = 2.0f;
	state.pixelsPerSecond = 150.0f;
	state.scrollTime = 0.0f;
	state.channelScroll = 0.0f;
	state.valueMin = 0.0f;
	state.valueMax = 1.0f;
	state.autoValueRange = true;
	state.selectedChannel = 0;
	state.frameRate = 30.0f;
	state.snapToFrames = true;
	state.repeat = false;
	state.ripple = false;
	state.push = false;
	state.extendEndTime = false;

	auto addChannel = [&](const char* name, AnimationEditorKeyType type)
	{
		AnimationEditorChannel channel;

		channel.name = name;
		channel.type = type;
		channel.enabled = true;
		state.channels.push_back(channel);

		return &state.channels.back();
	};

	auto addKey = [](AnimationEditorChannel* channel, f32 time, f32 x, f32 y = 0.0f, f32 z = 0.0f, f32 w = 0.0f, const char* tag = nullptr)
	{
		AnimationEditorKey key;

		key.time = time;
		key.value[0] = x;
		key.value[1] = y;
		key.value[2] = z;
		key.value[3] = w;

		if (tag)
			snprintf(key.tag, AnimationEditorKey::maxTagSize, "%s", tag);

		channel->keys.push_back(key);
	};

	AnimationEditorChannel* channel = addChannel("Position", AnimationEditorKeyType::Vec3);

	addKey(channel, 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, "start");
	addKey(channel, 1.0f, 0.0f, 2.0f, 0.0f, 0.0f, "lift");
	addKey(channel, 2.5f, 3.0f, 2.0f, 0.0f, 0.0f, "peak");
	addKey(channel, 4.0f, 0.0f, 0.0f, 0.0f, 0.0f, "end");

	channel = addChannel("Rotation", AnimationEditorKeyType::Vec3);

	addKey(channel, 0.0f, 0.0f, 0.0f, 0.0f);
	addKey(channel, 2.0f, 0.0f, 180.0f, 0.0f);
	addKey(channel, 4.0f, 0.0f, 360.0f, 0.0f);

	channel = addChannel("Scale", AnimationEditorKeyType::Vec2);

	addKey(channel, 0.0f, 1.0f, 1.0f);
	addKey(channel, 2.0f, 1.5f, 1.5f);
	addKey(channel, 4.0f, 1.0f, 1.0f);

	channel = addChannel("Opacity", AnimationEditorKeyType::Float);

	addKey(channel, 0.0f, 1.0f);
	addKey(channel, 1.0f, 0.6f);
	addKey(channel, 3.0f, 1.0f);
	addKey(channel, 5.0f, 1.0f);

	channel = addChannel("Visible", AnimationEditorKeyType::Bool);

	addKey(channel, 0.0f, 1.0f);
	addKey(channel, 2.0f, 0.0f);
	addKey(channel, 3.0f, 1.0f);

	channel = addChannel("Frame", AnimationEditorKeyType::Int);

	addKey(channel, 0.0f, 0.0f);
	addKey(channel, 1.0f, 3.0f);
	addKey(channel, 2.0f, 7.0f);
	addKey(channel, 4.0f, 12.0f);

	// extra channels so the channel list scrolls
	for (i32 i = 0; i < 10; i++)
	{
		char name[32];

		snprintf(name, sizeof(name), "Extra %d", i + 1);
		channel = addChannel(name, AnimationEditorKeyType::Float);
		addKey(channel, 0.0f, (f32)i * 0.1f);
		addKey(channel, 2.5f, (f32)(i % 3) * 0.5f);
		addKey(channel, 5.0f, (f32)i * 0.1f);
	}
}

struct DemoAnimationEditorSelection
{
	i32 selectedKeyCount = 0;
	i32 channel = -1;
	i32 key = -1;
	i32 component = -1;
	AnimationEditorKeyType type = AnimationEditorKeyType::Float;
	f32 time = 0.0f;
	f32 value = 0.0f;
	bool hasValue = false;
};

static i32 demoAnimationEditorComponentCount(AnimationEditorKeyType type)
{
	switch (type)
	{
	case AnimationEditorKeyType::Vec2: return 2;
	case AnimationEditorKeyType::Vec3: return 3;
	case AnimationEditorKeyType::Vec4: return 4;
	default: return 1;
	}
}

static DemoAnimationEditorSelection demoAnimationEditorGetSelection(AnimationEditorState& state)
{
	DemoAnimationEditorSelection result;
	i32 singleComponent = -1;

	for (i32 channelIndex = 0; channelIndex < (i32)state.channels.size(); channelIndex++)
	{
		AnimationEditorChannel& channel = state.channels[channelIndex];

		if (!channel.enabled)
			continue;

		i32 components = demoAnimationEditorComponentCount(channel.type);

		for (i32 keyIndex = 0; keyIndex < (i32)channel.keys.size(); keyIndex++)
		{
			AnimationEditorKey& key = channel.keys[keyIndex];

			if (!key.selected && key.selectedComponents == 0)
				continue;

			if (result.selectedKeyCount == 0)
			{
				result.channel = channelIndex;
				result.key = keyIndex;
				result.time = key.time;

				u32 componentMask = key.selectedComponents ? key.selectedComponents : key.components;

				if (componentMask)
				{
					for (i32 component = 0; component < components; component++)
					{
						if (componentMask & (1u << component))
						{
							singleComponent = component;
							break;
						}
					}
				}
				else
				{
					singleComponent = 0;
				}
			}

			result.selectedKeyCount++;
		}
	}

	if (result.selectedKeyCount == 1 && singleComponent >= 0)
	{
		result.component = singleComponent;
		result.type = state.channels[result.channel].type;
		result.value = state.channels[result.channel].keys[result.key].value[singleComponent];
		result.hasValue = true;
	}

	return result;
}

static void demoAnimationEditorSortKeys(AnimationEditorChannel& channel)
{
	std::sort(channel.keys.begin(), channel.keys.end(), [](const AnimationEditorKey& a, const AnimationEditorKey& b)
	{
		return a.time < b.time;
	});
}

static bool demoAnimationEditorSetSelectionTime(AnimationEditorState& state, f32 newTime)
{
	DemoAnimationEditorSelection selection = demoAnimationEditorGetSelection(state);

	if (selection.selectedKeyCount == 0)
		return false;

	if (state.snapToFrames && state.frameRate > 0.0f)
		newTime = roundf(newTime * state.frameRate) / state.frameRate;

	newTime = std::max(state.startTime, std::min(state.endTime, newTime));

	f32 minTime = FLT_MAX;
	f32 maxTime = -FLT_MAX;

	for (auto& channel : state.channels)
	{
		if (!channel.enabled)
			continue;

		for (auto& key : channel.keys)
		{
			if (!key.selected && key.selectedComponents == 0)
				continue;

			minTime = std::min(minTime, key.time);
			maxTime = std::max(maxTime, key.time);
		}
	}

	f32 delta = newTime - selection.time;

	if (delta < 0.0f)
		delta = std::max(delta, state.startTime - minTime);
	else if (delta > 0.0f && !state.extendEndTime)
		delta = std::min(delta, state.endTime - maxTime);

	if (fabsf(delta) < 0.000001f)
		return false;

	if (delta > 0.0f && state.extendEndTime)
		state.endTime = std::max(state.endTime, maxTime + delta);

	for (auto& channel : state.channels)
	{
		if (!channel.enabled)
			continue;

		bool channelChanged = false;

		for (auto& key : channel.keys)
		{
			if (!key.selected && key.selectedComponents == 0)
				continue;

			key.time += delta;
			channelChanged = true;
		}

		if (channelChanged)
			demoAnimationEditorSortKeys(channel);
	}

	return true;
}

static bool demoAnimationEditorSetSelectionValue(AnimationEditorState& state, f32 newValue)
{
	DemoAnimationEditorSelection selection = demoAnimationEditorGetSelection(state);

	if (!selection.hasValue)
		return false;

	AnimationEditorChannel& channel = state.channels[selection.channel];
	AnimationEditorKey& key = channel.keys[selection.key];

	if (channel.type == AnimationEditorKeyType::Int)
		newValue = roundf(newValue);
	else if (channel.type == AnimationEditorKeyType::Bool)
		newValue = newValue >= 0.5f ? 1.0f : 0.0f;

	if (fabsf(key.value[selection.component] - newValue) < 0.000001f)
		return false;

	key.value[selection.component] = newValue;

	return true;
}

enum DemoFlowSlotType : u32
{
	DemoFlowSlotFloat = 1,
	DemoFlowSlotVector,
	DemoFlowSlotColor,
	DemoFlowSlotTexture,
	DemoFlowSlotSignal = flowGraphSignalSlotType,
};

static FlowGraphSlot demoFlowSlot(const char* name, u32 type)
{
	FlowGraphSlot result;

	result.name = name;
	result.type = type;
	return result;
}

static void demoFlowPreviewTextureA(const FlowGraphNode& node, const Rect& rect)
{
	(void)node;

	renderSetFillStyle(Color::fromU8(24, 26, 30));
	renderDrawSolidRectangle(rect);

	const u32 columnCount = 4;
	const u32 rowCount = 3;
	f32 cellWidth = rect.width / (f32)columnCount;
	f32 cellHeight = rect.height / (f32)rowCount;
	const Color colors[] = {
		Color::fromU8(40, 70, 110),
		Color::fromU8(80, 120, 170),
		Color::fromU8(150, 70, 70),
		Color::fromU8(70, 150, 90),
		Color::fromU8(190, 160, 80),
		Color::fromU8(100, 70, 150),
	};

	for (u32 row = 0; row < rowCount; row++)
	{
		for (u32 column = 0; column < columnCount; column++)
		{
			Color color = colors[(row * columnCount + column) % (sizeof(colors) / sizeof(colors[0]))];
			Rect cell = {
				rect.x + (f32)column * cellWidth + 1.0f,
				rect.y + (f32)row * cellHeight + 1.0f,
				cellWidth - 2.0f,
				cellHeight - 2.0f
			};

			renderSetFillStyle(color);
			renderDrawSolidRectangle(cell);
		}
	}

	renderSetLineStyle(LineStyle(Color::fromU8(90, 96, 108), 1.0f));
	renderDrawRectangle(rect);
}

static void demoFlowPreviewTextureB(const FlowGraphNode& node, const Rect& rect)
{
	(void)node;

	renderSetFillStyle(Color::fromU8(26, 30, 24));
	renderDrawSolidRectangle(rect);

	const u32 bandCount = 8;
	f32 bandHeight = rect.height / (f32)bandCount;

	for (u32 band = 0; band < bandCount; band++)
	{
		f32 t = (f32)band / (f32)(bandCount - 1);
		Color color = {
			0.35f + t * 0.5f,
			0.55f + t * 0.35f,
			0.20f + t * 0.15f,
			1.0f
		};
		Rect bandRect = { rect.x + 1.0f, rect.y + (f32)band * bandHeight, rect.width - 2.0f, bandHeight };

		renderSetFillStyle(color);
		renderDrawSolidRectangle(bandRect);
	}

	renderSetLineStyle(LineStyle(Color::fromU8(90, 96, 80), 1.0f));
	renderDrawRectangle(rect);
}

static void demoFlowPreviewColor(const FlowGraphNode& node, const Rect& rect)
{
	(void)node;

	renderSetFillStyle(Color::fromU8(60, 110, 190));
	renderDrawSolidRectangle(rect);

	renderSetLineStyle(LineStyle(Color::fromU8(25, 35, 55), 1.0f));
	renderDrawRectangle(rect);

	renderSetLineStyle(LineStyle(Color::fromU8(150, 200, 255, 100), 1.0f));
	renderDrawLine(rect.topLeft(), rect.bottomRight());
	renderDrawLine(rect.topRight(), rect.bottomLeft());
}

static FlowGraphNode demoBuildFlowgraphNode(i32 nodeType)
{
	FlowGraphNode node;

	switch (nodeType)
	{
	case 0:
		node.title = "Add";
		node.inputs = { demoFlowSlot("A", DemoFlowSlotFloat), demoFlowSlot("B", DemoFlowSlotFloat) };
		node.outputs = { demoFlowSlot("Out", DemoFlowSlotFloat) };
		break;
	case 1:
		node.title = "Multiply";
		node.inputs = { demoFlowSlot("A", DemoFlowSlotFloat), demoFlowSlot("B", DemoFlowSlotFloat) };
		node.outputs = { demoFlowSlot("Out", DemoFlowSlotFloat) };
		break;
	case 2:
		node.title = "Texture Sample";
		node.inputs = { demoFlowSlot("UVs", DemoFlowSlotVector), demoFlowSlot("Tex", DemoFlowSlotTexture), demoFlowSlot("View MipBias", DemoFlowSlotFloat) };
		node.outputs = { demoFlowSlot("RGB", DemoFlowSlotColor), demoFlowSlot("R", DemoFlowSlotFloat), demoFlowSlot("G", DemoFlowSlotFloat), demoFlowSlot("B", DemoFlowSlotFloat), demoFlowSlot("A", DemoFlowSlotFloat) };
		node.previewHeight = 70;
		node.drawPreview = demoFlowPreviewTextureA;
		break;
	case 3:
		node.title = "Constant";
		node.outputs = { demoFlowSlot("Value", DemoFlowSlotFloat) };
		break;
	case 4:
		node.title = "Material Output";
		node.inputs = {
			demoFlowSlot("Base Color", DemoFlowSlotColor),
			demoFlowSlot("Metallic", DemoFlowSlotFloat),
			demoFlowSlot("Roughness", DemoFlowSlotFloat),
			demoFlowSlot("Emissive Color", DemoFlowSlotColor)
		};
		break;
	case 5:
		node.title = "Break Vector";
		node.inputs = { demoFlowSlot("Vector", DemoFlowSlotVector) };
		node.outputs = { demoFlowSlot("X", DemoFlowSlotFloat), demoFlowSlot("Y", DemoFlowSlotFloat), demoFlowSlot("Z", DemoFlowSlotFloat) };
		break;
	case 6:
		node.title = "Preview";
		node.previewHeight = 70;
		node.drawPreview = demoFlowPreviewColor;
		break;
	case 7:
		node.title = "Branch";
		node.inputs = { demoFlowSlot("Exec", DemoFlowSlotSignal) };
		node.outputs = { demoFlowSlot("True", DemoFlowSlotSignal), demoFlowSlot("False", DemoFlowSlotSignal) };
		break;
	}

	return node;
}

static void demoAddFlowgraphNode(FlowGraphState& state, bool oneToOne)
{
	i32 nodeType = (i32)(state.nodes.size() % 8);
	f32 column = (f32)(state.nodes.size() % 4);
	f32 row = (f32)((state.nodes.size() / 4) % 3);
	FlowGraphNode node = demoBuildFlowgraphNode(nodeType);

	for (auto& output : node.outputs)
		output.oneToOne = oneToOne;

	node.position = { 140.0f + column * 190.0f, 430.0f + row * 50.0f };
	state.nodes.push_back(node);
}

static void demoBuildFlowgraphTemplates(FlowGraphState& state)
{
	static const char* categories[] = { "Math", "Math", "Texture", "Constants", "Output", "Vector", "Preview", "Flow" };

	for (i32 i = 0; i < 8; i++)
	{
		FlowGraphNodeTemplate nodeTemplate;
		FlowGraphNode node = demoBuildFlowgraphNode(i);

		nodeTemplate.name = node.title;
		nodeTemplate.category = categories[i];
		nodeTemplate.node = node;
		state.nodeTemplates.push_back(nodeTemplate);
	}
}

static void demoFlowSetOneToOne(FlowGraphState& state, bool oneToOne)
{
	for (auto& node : state.nodes)
	{
		for (auto& output : node.outputs)
			output.oneToOne = oneToOne;
	}

	for (auto& nodeTemplate : state.nodeTemplates)
	{
		for (auto& output : nodeTemplate.node.outputs)
			output.oneToOne = oneToOne;
	}
}

static void demoInitFlowgraph(FlowGraphState& state, bool oneToOne)
{
	state = FlowGraphState();
	state.zoom = 1.0f;
	state.pan = { 0, 0 };
	state.selectedNode = -1;
	demoBuildFlowgraphTemplates(state);

	constexpr u32 slotFloat = DemoFlowSlotFloat;
	constexpr u32 slotVector = DemoFlowSlotVector;
	constexpr u32 slotColor = DemoFlowSlotColor;
	constexpr u32 slotTexture = DemoFlowSlotTexture;

	state.connectionRules.push_back({ slotFloat, slotFloat });
	state.connectionRules.push_back({ slotFloat, slotVector });
	state.connectionRules.push_back({ slotVector, slotVector });
	state.connectionRules.push_back({ slotColor, slotColor });

	state.slotTypeColors.push_back({ slotFloat, Color::fromU8(120, 190, 255) });
	state.slotTypeColors.push_back({ slotVector, Color::fromU8(120, 220, 160) });
	state.slotTypeColors.push_back({ slotColor, Color::fromU8(245, 170, 80) });
	state.slotTypeColors.push_back({ slotTexture, Color::fromU8(210, 130, 250) });
	state.slotTypeColors.push_back({ flowGraphSignalSlotType, Color::fromU8(255, 255, 255) });

	auto addNode = [&state](const char* title, Point position)
	{
		FlowGraphNode node;

		node.title = title;
		node.position = position;
		state.nodes.push_back(node);
		return (i32)state.nodes.size() - 1;
	};

	i32 textureA = addNode("Texture Sample", { 20, 30 });
	state.nodes[textureA].inputs = { demoFlowSlot("UVs", slotVector), demoFlowSlot("Tex", slotTexture), demoFlowSlot("View MipBias", slotFloat) };
	state.nodes[textureA].outputs = { demoFlowSlot("RGB", slotColor), demoFlowSlot("R", slotFloat), demoFlowSlot("G", slotFloat), demoFlowSlot("B", slotFloat), demoFlowSlot("A", slotFloat) };
	state.nodes[textureA].previewHeight = 92;
	state.nodes[textureA].drawPreview = demoFlowPreviewTextureA;

	i32 textureB = addNode("Texture Sample", { 20, 330 });
	state.nodes[textureB].inputs = { demoFlowSlot("UVs", slotVector), demoFlowSlot("Tex", slotTexture), demoFlowSlot("View MipBias", slotFloat) };
	state.nodes[textureB].outputs = { demoFlowSlot("RGB", slotColor), demoFlowSlot("R", slotFloat), demoFlowSlot("G", slotFloat), demoFlowSlot("B", slotFloat), demoFlowSlot("A", slotFloat) };
	state.nodes[textureB].previewHeight = 92;
	state.nodes[textureB].drawPreview = demoFlowPreviewTextureB;

	i32 multiply = addNode("Multiply", { 360, 110 });
	state.nodes[multiply].inputs = { demoFlowSlot("A", slotFloat), demoFlowSlot("B", slotFloat) };
	state.nodes[multiply].outputs = { demoFlowSlot("Out", slotFloat) };

	i32 power = addNode("Power", { 360, 300 });
	state.nodes[power].inputs = { demoFlowSlot("Base", slotFloat), demoFlowSlot("Exp", slotFloat) };
	state.nodes[power].outputs = { demoFlowSlot("Out", slotFloat) };

	i32 material = addNode("Material Output", { 650, 30 });
	state.nodes[material].inputs = {
		demoFlowSlot("Base Color", slotColor),
		demoFlowSlot("Metallic", slotFloat),
		demoFlowSlot("Specular", slotFloat),
		demoFlowSlot("Roughness", slotFloat),
		demoFlowSlot("Emissive Color", slotColor),
		demoFlowSlot("Opacity", slotFloat),
		demoFlowSlot("Normal", slotVector)
	};

	auto addLink = [&state](i32 fromNode, i32 fromSlot, i32 toNode, i32 toSlot)
	{
		FlowGraphLink link;

		link.fromNode = fromNode;
		link.fromSlot = fromSlot;
		link.toNode = toNode;
		link.toSlot = toSlot;
		state.links.push_back(link);
	};

	addLink(textureA, 1, multiply, 0);
	addLink(textureB, 1, multiply, 1);
	addLink(multiply, 0, material, 3);
	addLink(textureA, 0, material, 0);
	addLink(textureB, 0, material, 4);
	addLink(textureB, 2, power, 0);
	addLink(power, 0, material, 1);

	FlowGraphNode groupNode;

	groupNode.title = "Math";
	groupNode.isGroup = true;
	groupNode.position = { 330.0f, 80.0f };
	groupNode.groupSize = { 420.0f, 340.0f };
	state.nodes.push_back(groupNode);

	demoFlowSetOneToOne(state, oneToOne);
}

static void demoInitPlot(DemoState& state)
{
	state.plotInitialized = true;
	state.plotPhase = 0.0f;
	state.plotXs.resize(240);
	state.plotSignalA.resize(state.plotXs.size());
	state.plotSignalB.resize(state.plotXs.size());
	state.plotSamples.resize(state.plotXs.size());
	state.plotBarsX = { 0.0f, 1.0f, 2.0f, 3.0f, 4.0f };
	state.plotBarsY.resize(5);
	state.plotErrNeg.resize(5);
	state.plotErrPos.resize(5);
	state.plotStemXs.resize(15);
	state.plotStemYs.resize(15);
	state.plotLineValues = { 2.5f, 5.0f, 7.5f };
	state.plotDigitalXs.resize(80);
	state.plotDigitalYs.resize(80);
	state.plotHistogramSamples.resize(512);
	state.plotHeatmapValues.resize(20 * 12);
	state.plotBarGroupValues.resize(3 * 5);
}

static void demoUpdatePlotData(DemoState& state)
{
	u32 count = (u32)state.plotXs.size();
	f32 xMax = 10.0f;

	for (u32 i = 0; i < count; i++)
	{
		f32 x = (f32)i / (f32)(count - 1) * xMax;

		state.plotXs[i] = x;
		state.plotSignalA[i] = sinf(x * 1.3f + state.plotPhase) * 1.5f + sinf(x * 7.0f + state.plotPhase * 3.0f) * 0.2f;
		state.plotSignalB[i] = cosf(x * 0.8f - state.plotPhase * 0.7f) * 0.9f;
		state.plotSamples[i] = state.plotSignalA[i] + sinf(x * 17.0f + state.plotPhase * 8.0f) * 0.25f;
	}

	for (u32 i = 0; i < (u32)state.plotBarsY.size(); i++)
	{
		state.plotBarsY[i] = 2.0f + sinf(state.plotPhase + (f32)i * 0.9f) * 1.5f;
		state.plotErrNeg[i] = 0.2f + (f32)i * 0.05f;
		state.plotErrPos[i] = 0.3f + (f32)i * 0.04f;
	}

	for (u32 i = 0; i < (u32)state.plotStemXs.size(); i++)
	{
		state.plotStemXs[i] = (f32)i * 0.5f;
		state.plotStemYs[i] = sinf(state.plotPhase + (f32)i * 0.6f) * 1.2f;
	}

	for (u32 i = 0; i < (u32)state.plotDigitalXs.size(); i++)
	{
		f32 x = (f32)i / (f32)(state.plotDigitalXs.size() - 1) * xMax;

		state.plotDigitalXs[i] = x;
		state.plotDigitalYs[i] = sinf(x * 3.0f + state.plotPhase) > 0.0f ? 1.0f : 0.0f;
	}

	for (u32 i = 0; i < (u32)state.plotHistogramSamples.size(); i++)
	{
		// deterministic pseudo random, sum of uniforms approximates a normal distribution
		f32 sum = 0.0f;

		for (u32 k = 0; k < 4; k++)
		{
			f32 value = sinf((f32)(i * 4 + k) * 12.9898f + state.plotPhase) * 43758.5453f;
			sum += value - floorf(value);
		}

		state.plotHistogramSamples[i] = (sum - 2.0f) * 1.1f;
	}

	u32 cols = 20, rows = 12;

	for (u32 row = 0; row < rows; row++)
	{
		for (u32 col = 0; col < cols; col++)
		{
			state.plotHeatmapValues[row * cols + col] =
				sinf((f32)col * 0.55f + state.plotPhase) * cosf((f32)row * 0.5f - state.plotPhase * 0.5f);
		}
	}

	for (u32 item = 0; item < 3; item++)
	{
		for (u32 group = 0; group < 5; group++)
		{
			state.plotBarGroupValues[item * 5 + group] =
				1.5f + sinf(state.plotPhase + (f32)group * 0.8f + (f32)item * 0.5f) * 0.8f + (f32)item * 0.4f;
		}
	}
}

static void demoInitPlot3D(DemoState& state)
{
	state.plot3dInitialized = true;
	state.plot3dPhase = 0.0f;
	state.plot3dLinePoints.resize(240);
	state.plot3dScatterPoints.resize(200);
	state.plot3dSurfacePoints.resize(24 * 24);
	state.plot3dBarBases.resize(6 * 6);
	state.plot3dBarHeights.resize(6 * 6);

	state.plot3dMeshVertices = {
		{ -1.0f, -1.0f, -1.0f }, { 1.0f, -1.0f, -1.0f }, { 1.0f, 1.0f, -1.0f }, { -1.0f, 1.0f, -1.0f },
		{ -1.0f, -1.0f, 1.0f }, { 1.0f, -1.0f, 1.0f }, { 1.0f, 1.0f, 1.0f }, { -1.0f, 1.0f, 1.0f }
	};

	state.plot3dMeshIndices = {
		0, 3, 2, 0, 2, 1,
		4, 5, 6, 4, 6, 7,
		0, 4, 7, 0, 7, 3,
		1, 2, 6, 1, 6, 5,
		0, 1, 5, 0, 5, 4,
		3, 7, 6, 3, 6, 2
	};
}

static void demoUpdatePlot3DData(DemoState& state)
{
	u32 lineCount = (u32)state.plot3dLinePoints.size();

	for (u32 i = 0; i < lineCount; i++)
	{
		f32 t = (f32)i / (f32)(lineCount - 1) * 6.0f * M_PI;

		state.plot3dLinePoints[i] = {
			cosf(t + state.plot3dPhase) * 1.5f,
			(f32)i / (f32)(lineCount - 1) * 4.0f - 2.0f,
			sinf(t + state.plot3dPhase) * 1.5f
		};
	}

	for (u32 i = 0; i < (u32)state.plot3dScatterPoints.size(); i++)
	{
		f32 angle = (f32)i * 0.7f + state.plot3dPhase;
		f32 helix = (f32)i * 0.37f;
		f32 radius = 2.0f + sinf(helix * 3.0f) * 0.4f;

		state.plot3dScatterPoints[i] = {
			cosf(angle) * radius,
			sinf(helix * 2.0f + state.plot3dPhase * 0.5f) * 0.8f,
			sinf(angle) * radius
		};
	}

	u32 surfaceRows = 24;
	u32 surfaceCols = 24;

	for (u32 row = 0; row < surfaceRows; row++)
	{
		for (u32 col = 0; col < surfaceCols; col++)
		{
			f32 x = -2.5f + 5.0f * (f32)col / (f32)(surfaceCols - 1);
			f32 z = -2.5f + 5.0f * (f32)row / (f32)(surfaceRows - 1);
			f32 y = sinf(x * 1.2f + state.plot3dPhase) * cosf(z * 1.1f - state.plot3dPhase * 0.6f) * 0.8f
				+ sinf(x * 0.5f + z * 0.5f + state.plot3dPhase * 0.7f) * 0.25f;

			state.plot3dSurfacePoints[row * surfaceCols + col] = { x, y, z };
		}
	}

	for (u32 row = 0; row < 6; row++)
	{
		for (u32 col = 0; col < 6; col++)
		{
			f32 x = -1.5f + (f32)col * 0.6f;
			f32 z = -1.5f + (f32)row * 0.6f;

			state.plot3dBarBases[row * 6 + col] = { x, -1.0f, z };
			state.plot3dBarHeights[row * 6 + col] =
				0.2f + (sinf(x * 1.5f + state.plot3dPhase) * cosf(z * 1.5f - state.plot3dPhase) * 0.5f + 0.5f) * 1.2f;
		}
	}
}

static void demoInitSequencer(SequencerState& state)
{
	state.tracks.clear();
	state.startTime = 0.0f;
	state.endTime = 8.0f;
	state.cursorTime = 0.0f;
	state.scrollTime = 0.0f;
	state.trackScroll = 0.0f;
	state.pixelsPerSecond = 160.0f;
	state.selectedTrack = -1;
	state.frameRate = 30.0f;
	state.snapToFrames = false;
	state.snapToSegments = true;
	state.playing = false;
	state.loopPlayback = true;
	state.push = false;
	state.extendEndTime = false;

	auto addTrack = [&](const char* name, Color color)
	{
		SequencerTrack track;

		track.name = name;
		track.color = color;
		state.tracks.push_back(track);
	};

	auto addSegment = [](SequencerTrack& track, f32 start, f32 end, const char* tag, Color color = { 0, 0, 0, 0 })
	{
		SequencerSegment segment;

		segment.start = start;
		segment.end = end;
		segment.color = color;
		snprintf(segment.tag, SequencerSegment::maxTagSize, "%s", tag);
		track.segments.push_back(segment);
	};

	addTrack("Animation", Color::fromU8(70, 160, 255));
	addSegment(state.tracks.back(), 0.0f, 2.0f, "Idle");
	addSegment(state.tracks.back(), 2.0f, 3.5f, "Run");
	addSegment(state.tracks.back(), 3.5f, 5.5f, "Jump", Color::fromU8(240, 180, 60));
	addSegment(state.tracks.back(), 5.5f, 8.0f, "Idle");

	addTrack("Audio", Color::fromU8(120, 200, 120));
	addSegment(state.tracks.back(), 0.5f, 3.0f, "footsteps.wav");
	addSegment(state.tracks.back(), 4.0f, 6.0f, "whoosh.wav");

	addTrack("VFX", Color::fromU8(220, 120, 180));
	addSegment(state.tracks.back(), 1.0f, 2.5f, "sparks");
	addSegment(state.tracks.back(), 5.0f, 7.0f, "smoke");
}

static std::string demoFindLottieFolder()
{
	const char* candidates[] = { "../examples/lottie", "examples/lottie", "../../examples/lottie" };

	for (const char* candidate : candidates)
	{
		std::error_code ec;

		if (std::filesystem::is_directory(candidate, ec))
			return candidate;
	}

	return "";
}

static std::string demoLottieDisplayName(const std::string& fileName)
{
	std::string name = std::filesystem::path(fileName).stem().string();

	for (char& c : name)
	{
		if (c == '_' || c == '-')
			c = ' ';
	}

	if (!name.empty() && name[0] >= 'a' && name[0] <= 'z')
		name[0] = (char)(name[0] - 'a' + 'A');

	return name;
}

static void demoLoadLottieExamples(DemoState& demo)
{
	std::string selectedFile;

	if (demo.lottieSelected >= 0 && demo.lottieSelected < (i32)demo.lottieFiles.size())
		selectedFile = demo.lottieFiles[demo.lottieSelected];

	for (HLottieAnimation animation : demo.lottieAnimations)
	{
		if (animation)
			lottieAnimationDestroy(animation);
	}

	demo.lottieAnimations.clear();
	demo.lottieStates.clear();
	demo.lottieNames.clear();
	demo.lottieFiles.clear();
	demo.lottieSelected = 0;
	demo.lottieFolder = demoFindLottieFolder();
	demo.lottieFolderTimeValid = false;

	if (demo.lottieFolder.empty())
		return;

	std::vector<std::filesystem::path> paths;
	std::error_code ec;

	for (const auto& entry : std::filesystem::directory_iterator(demo.lottieFolder, std::filesystem::directory_options::skip_permission_denied, ec))
	{
		std::error_code entryError;

		if (!entry.is_regular_file(entryError))
			continue;

		std::string extension = entry.path().extension().string();

		for (char& c : extension)
		{
			if (c >= 'A' && c <= 'Z')
				c = (char)(c - 'A' + 'a');
		}

		if (extension == ".json")
			paths.push_back(entry.path());
	}

	std::sort(paths.begin(), paths.end(), [](const std::filesystem::path& left, const std::filesystem::path& right)
	{
		return left.filename().string() < right.filename().string();
	});

	for (const std::filesystem::path& path : paths)
	{
		HLottieAnimation animation = lottieAnimationLoadFromFile(path.string().c_str());

		if (!animation)
			continue;

		std::string fileName = path.filename().string();

		demo.lottieAnimations.push_back(animation);
		demo.lottieStates.push_back(LottiePlayerState());
		demo.lottieFiles.push_back(fileName);
		demo.lottieNames.push_back(demoLottieDisplayName(fileName));

		if (!selectedFile.empty() && fileName == selectedFile)
			demo.lottieSelected = (i32)demo.lottieFiles.size() - 1;
	}

	demo.lottieFolderTime = std::filesystem::last_write_time(demo.lottieFolder, ec);
	demo.lottieFolderTimeValid = !ec;
}
} // namespace

void showDemo()
{
	perfProfilerSetThreadName("Main Thread");

	PerfProfilerFrameScope perfFrameScope("Demo frame");
	PerfProfilerScope showDemoScope("showDemo");

	if (!demo.initialized)
	{
		demo.initialized = true;

		// Create a single smiley icon
		demo.iconSmiley = createIcon("demo/icon_smiley", 32, drawSmileyIcon);
		demo.iconLockOverlay = createIcon("demo/icon_lock_overlay", 32, drawLockOverlayIcon);
		demo.iconEye = createIcon("demo/icon_eye", 32, drawEyeIcon);
		demo.iconLock = createIcon("demo/icon_lock", 32, drawLockIcon);
		demo.iconPrefabArrow = createIcon("demo/icon_prefab_arrow", 32, drawPrefabArrowIcon);
	}

	HTheme currentTheme = themeGet();

	if (demo.chineseFontTheme != currentTheme)
	{
		demo.chineseFontTheme = currentTheme;
		demo.chineseFont = themeFontGet("chinese");

		if (!demo.chineseFont && currentTheme)
			demo.chineseFont = themeFontCreate(currentTheme, "chinese", "../themes/fonts/NotoSansSC-Regular.otf", 13);

		if (demo.chineseFont)
			fontPrecacheText(demo.chineseFont, "\344\275\240\345\245\275\357\274\214\344\270\226\347\225\214\357\274\201\344\270\255\346\226\207\350\276\223\345\205\245\346\265\213\350\257\225");
	}

	if (!demo.animationEditorInitialized)
	{
		demo.animationEditorInitialized = true;
		demoInitAnimationEditor(demo.animationEditorState);
	}

	if (!demo.sequencerInitialized)
	{
		demo.sequencerInitialized = true;
		demoInitSequencer(demo.sequencerState);
	}

	if (!demo.flowGraphInitialized)
	{
		demo.flowGraphInitialized = true;
		demoInitFlowgraph(demo.flowGraphState, demo.flowGraphOneToOne);
	}

	// animate progress bars
	f32 dt = contextGetSettings().deltaTime;
	demo.progressValue += dt * 0.1f;
	if (demo.progressValue > 1.0f) demo.progressValue = 0.0f;

	demo.progressValueReal += dt * 20.0f;
	if (demo.progressValueReal > 1000.0f) demo.progressValueReal = 0.0f;

	// track the raw IME composition event stream so it can be observed in the demo
	if (inputEventGet().type == InputEvent::Type::TextEditing)
	{
		strcpy(demo.imeComposition, inputEventGet().text.text);
		demo.imeCompositionCursor = inputEventGet().text.start;
		demo.imeCompositionLength = inputEventGet().text.length;
		demo.imeComposing = demo.imeComposition[0] != 0;
	}
	else if (inputEventGet().type == InputEvent::Type::Text)
	{
		demo.imeComposition[0] = 0;
		demo.imeComposing = false;
	}

	// keep repainting as long as the progress bar section is expanded
	if (demo.expandProgress)
	{
		forceRepaint();
	}

	scrollViewBegin("##demoScroll", 0, demo.demoScrollPos, { 0, 0 }, ScrollViewFlags::None);

	space();

	// ------------------------------------------------------------------
	// Animation editor
	// ------------------------------------------------------------------
	if (expandableBegin("Animation Editor", &demo.expandAnimationEditor))
	{
		HUI_PERF_SCOPE("Animation editor");

		check("Disable##Animation Editor", &demo.disableAnimationEditor);
		widgetPushDisabled(demo.disableAnimationEditor);

		label("Animation editor:");
		labelMultiline("Drag keys to retime, drag values in Curves mode, wheel to zoom around the mouse, middle-drag to pan, double-click the canvas to add a key and Delete to remove selected keys. With Auto value range off, the wheel zooms both axes freely. In Curves mode the curves are Hermite; select a key to show its tangent handles and drag them to bend the curve, the other handle mirrors unless Control is held. With Push enabled, dragging a key pushes the keys it reaches.", HAlignType::Left);

		// the animation editor has no built in toolbar, the app builds its own with the action api
		if (button(demo.animationEditorState.playing ? "Pause##Animation Editor Toolbar" : "Play##Animation Editor Toolbar"))
			animationEditorAction(&demo.animationEditorState, AnimationEditorAction::Play);

		sameLine();
		if (button("Keys##Animation Editor Toolbar"))
			animationEditorAction(&demo.animationEditorState, AnimationEditorAction::KeyframesMode);

		sameLine();
		if (button("Curves##Animation Editor Toolbar"))
			animationEditorAction(&demo.animationEditorState, AnimationEditorAction::CurvesMode);

		sameLine();
		if (button("+ Key##Animation Editor Toolbar"))
			animationEditorAction(&demo.animationEditorState, AnimationEditorAction::AddKey);

		sameLine();
		if (button("Del##Animation Editor Toolbar"))
			animationEditorAction(&demo.animationEditorState, AnimationEditorAction::DeleteSelected);

		sameLine();
		if (button("Snap##Animation Editor Toolbar"))
			animationEditorAction(&demo.animationEditorState, AnimationEditorAction::ToggleSnap);

		sameLine();
		if (button("-##Animation Editor Toolbar"))
			animationEditorAction(&demo.animationEditorState, AnimationEditorAction::ZoomOut);

		sameLine();
		if (button("+##Animation Editor Toolbar"))
			animationEditorAction(&demo.animationEditorState, AnimationEditorAction::ZoomIn);

		sameLine();
		if (button("Fit##Animation Editor Toolbar"))
			animationEditorAction(&demo.animationEditorState, AnimationEditorAction::FitView, layoutGetSize().x);

		DemoAnimationEditorSelection animSelection = demoAnimationEditorGetSelection(demo.animationEditorState);
		bool animHasSingleKey = animSelection.selectedKeyCount == 1
			&& animSelection.channel >= 0 && animSelection.channel < (i32)demo.animationEditorState.channels.size()
			&& animSelection.key >= 0
			&& animSelection.key < (i32)demo.animationEditorState.channels[animSelection.channel].keys.size();
		AnimationEditorKey* animSelectedKey = animHasSingleKey
			? &demo.animationEditorState.channels[animSelection.channel].keys[animSelection.key]
			: nullptr;
		f32 animTime = animSelection.time;
		f32 animValue = animSelection.value;
		f32 animFrameStep = demo.animationEditorState.frameRate > 0.0f ? 1.0f / demo.animationEditorState.frameRate : 0.01f;

		if (animSelectedKey && (demo.animationEditorTagChannel != animSelection.channel
			|| demo.animationEditorTagKey != animSelection.key))
		{
			snprintf(demo.animationEditorTag, sizeof(demo.animationEditorTag), "%s", animSelectedKey->tag);
			demo.animationEditorTagChannel = animSelection.channel;
			demo.animationEditorTagKey = animSelection.key;
		}
		else if (!animSelectedKey)
		{
			demo.animationEditorTag[0] = 0;
			demo.animationEditorTagChannel = -1;
			demo.animationEditorTagKey = -1;
		}

		sameLine();
		label("Time##Animation Editor Toolbar");
		sameLine();
		widgetSetNextWidth(110.0f);
		widgetSetNextDisabled(animSelection.selectedKeyCount == 0);
		bool animTimeChanged = comboSliderFloatRanged(
			animSelection.selectedKeyCount > 0 ? &animTime : nullptr,
			demo.animationEditorState.startTime,
			demo.animationEditorState.endTime,
			0.01f,
			animFrameStep,
			"%.3fs",
			"No key",
			"##demoAnimationEditorTime");

		sameLine();
		label("Value##Animation Editor Toolbar");
		sameLine();
		widgetSetNextWidth(110.0f);
		widgetSetNextDisabled(!animSelection.hasValue);

		bool animValueIsInt = animSelection.type == AnimationEditorKeyType::Int || animSelection.type == AnimationEditorKeyType::Bool;
		bool animValueChanged = comboSliderFloat(
			animSelection.hasValue ? &animValue : nullptr,
			animValueIsInt ? 1.0f : 0.01f,
			animValueIsInt ? 1.0f : 0.1f,
			animValueIsInt ? "%.0f" : "%.3f",
			animSelection.selectedKeyCount == 0 ? "No key" : "Multiple",
			"##demoAnimationEditorValue");

		if (animValueChanged)
			demoAnimationEditorSetSelectionValue(demo.animationEditorState, animValue);

		if (animTimeChanged)
			demoAnimationEditorSetSelectionTime(demo.animationEditorState, animTime);

		sameLine();
		label("Tag##Animation Editor Toolbar");
		sameLine();
		widgetSetNextWidth(140.0f);
		widgetSetNextDisabled(!animSelectedKey);
		bool animTagChanged = textInput("##demoAnimationEditorTag", demo.animationEditorTag, sizeof(demo.animationEditorTag));

		if (animTagChanged && animSelectedKey)
			snprintf(animSelectedKey->tag, sizeof(animSelectedKey->tag), "%s", demo.animationEditorTag);

		{
			HUI_PERF_SCOPE("Animation editor timeline");
			animationEditor("##demoAnimationEditor", &demo.animationEditorState, 220.0f);
		}

		space();
		check("Snap to frames##Animation Editor", &demo.animationEditorState.snapToFrames);
		sameLine();
		widgetSetNextWidth(220.0f);
		sliderFloat("Frame Rate##Animation Editor", 1.0f, 120.0f, demo.animationEditorState.frameRate, true, 1.0f);
		check("Auto value range", &demo.animationEditorState.autoValueRange);
		sameLine();
		check("Repeat", &demo.animationEditorState.repeat);
		sameLine();
		check("Ripple##Animation Editor", &demo.animationEditorState.ripple);
		sameLine();
		check("Push##Animation Editor", &demo.animationEditorState.push);
		sameLine();
		check("Extend End", &demo.animationEditorState.extendEndTime);
		sameLine();
		if (button("Reset Animation Editor"))
			demoInitAnimationEditor(demo.animationEditorState);

		widgetPopDisabled();
		expandableEnd();
	}

	// ------------------------------------------------------------------
	// box
	// ------------------------------------------------------------------
	if (expandableBegin("Box", &demo.expandBox))
	{
		check("Disable##Box", &demo.disableBox);
		widgetPushDisabled(demo.disableBox);

		label("Box with default element:");
		boxBegin("##boxDefault", Color::white);
		labelCustomColor("Content inside the box", Color::fromU8(30, 30, 30));
		button("Box Button");
		boxEnd();

		space();
		label("Tinted box:");
		boxBegin("##boxTinted", Color(0.3f, 0.8f, 0.5f, 1.0f));
		label("Green tinted box content");
		boxEnd();
		widgetPopDisabled();
		expandableEnd();
	}

	// ------------------------------------------------------------------
	// button
	// ------------------------------------------------------------------
	if (expandableBegin("Buttons", &demo.expandButton))
	{
		check("Disable##Button", &demo.disableButton);
		widgetPushDisabled(demo.disableButton);

		label("Basic button:");
		if (button("Click Me"))
		{
			demo.buttonClickCount++;
		}
		char countBuf[64];
		snprintf(countBuf, sizeof(countBuf), "Button clicked %d time(s)", demo.buttonClickCount);
		label(countBuf);

		space();
		label("Buttons skip keyboard focus by default:");
		widgetSetNextFocusable();
		if (button("Focusable Button"))
		{
			demo.buttonClickCount++;
		}

		space();
		label("Disabled button:");
		widgetSetNextDisabled();
		button("Disabled");

		space();
		label("Image button:");
		HImage btnImg = themeGetImage(themeGet(), "attach_file");
		if (imageButton(btnImg, 32, 22))
		{
			demo.buttonClickCount++;
		}

		space();
		label("Icon button with dropdown arrow (separated):");
		auto iconResult = iconButton(btnImg, 48, 22, IconButtonFlags::DropDownArrow);

		if (iconResult == IconButtonResult::Arrow)
			demo.iconButtonSpecialPopup = true;

		// the separated arrow opens a custom popup with its own widgets
		if (demo.iconButtonSpecialPopup)
		{
			popupBegin("##iconButtonSpecialPopup", 240.0f, PopupFlags::BelowLastWidget);
			label("Scene template");

			bool chosen = false;

			if (button("Empty Scene"))
			{
				demo.iconButtonMenuSelection = 0;
				chosen = true;
			}

			if (button("Default Scene"))
			{
				demo.iconButtonMenuSelection = 1;
				chosen = true;
			}

			menuSeparator();
			check("Add camera", &demo.iconButtonPopupAddCamera);
			label("Grid size");
			sliderInt("##iconPopupGridSize", 8, 128, demo.iconButtonPopupGridSize, true, 8);

			if (button("Create") || chosen || popupMustClose())
			{
				demo.iconButtonSpecialPopup = false;
				popupClose();
			}

			popupEnd();
		}

		snprintf(countBuf, sizeof(countBuf), "Pressed part: %d", (i32)iconResult);
		label(countBuf);

		space();
		label("Icon button with dropdown arrow (linked):");
		iconResult = iconButton(btnImg, 48, 22, IconButtonFlags::DropDownArrow | IconButtonFlags::LinkedArrow);

		if (iconResult == IconButtonResult::Button)
			demo.iconButtonMenuPopup = true;

		// the linked button opens a dropdown list, both halves return Button
		if (demo.iconButtonMenuPopup)
		{
			popupBegin("##iconButtonMenuPopup", 190.0f, PopupFlags::BelowLastWidget, Point(), WidgetElementId::MenuBody);

			bool chosen = false;

			if (selectable("Toolbar", demo.iconButtonMenuSelection == 0 ? SelectableFlags::Selected : SelectableFlags::Normal))
			{
				demo.iconButtonMenuSelection = 0;
				chosen = true;
			}

			if (selectable("Inspector", demo.iconButtonMenuSelection == 1 ? SelectableFlags::Selected : SelectableFlags::Normal))
			{
				demo.iconButtonMenuSelection = 1;
				chosen = true;
			}

			if (selectable("Console", demo.iconButtonMenuSelection == 2 ? SelectableFlags::Selected : SelectableFlags::Normal))
			{
				demo.iconButtonMenuSelection = 2;
				chosen = true;
			}

			menuSeparator();

			if (selectable("Reset Layout"))
				chosen = true;

			if (chosen || popupMustClose())
			{
				demo.iconButtonMenuPopup = false;
				popupClose();
			}

			popupEnd();
		}

		snprintf(countBuf, sizeof(countBuf), "Pressed part: %d", (i32)iconResult);
		label(countBuf);

		space();
		label("Button Group (3 items):");
		static const char* groupItems[] = { "Left", "Center", "Right" };
		if (buttonGroup("##btnGrp1", groupItems, 3, &demo.buttonGroupVal))
		{
			forceRepaint();
		}
		char groupBuf[64];
		snprintf(groupBuf, sizeof(groupBuf), "Selected: %u", demo.buttonGroupVal);
		label(groupBuf);

		space();
		label("Button Group (2 items):");
		static const char* groupItems2[] = { "On", "Off" };
		static u32 binaryGroupVal = 0;
		if (buttonGroup("##btnGrp2", groupItems2, 2, &binaryGroupVal))
		{
			forceRepaint();
		}

		space();
		label("Button Group (4 items):");
		static const char* groupItems4[] = { "Spring", "Summer", "Fall", "Winter" };
		static u32 seasonVal = 0;
		if (buttonGroup("##btnGrp3", groupItems4, 4, &seasonVal))
		{
			forceRepaint();
		}

		space();
		label("Disabled button group:");
		widgetSetNextDisabled();
		static u32 disabledGroupVal = 1;
		if (buttonGroup("##btnGrp4", groupItems, 3, &disabledGroupVal)) {}
		widgetPopDisabled();

		space();
		label("SameLineGroup (3 equal-width buttons):");
		sameLineGroupBegin(3);
		if (button("Left##SameLineGroup")) {}
		sameLineGroupNext();
		if (button("Center")) {}
		sameLineGroupNext();
		if (button("Right##SameLineGroup")) {}
		sameLineGroupEnd();

		expandableEnd();
	}

	// ------------------------------------------------------------------
	// check
	// ------------------------------------------------------------------
	if (expandableBegin("Checkboxes", &demo.expandCheck))
	{
		check("Disable##Check", &demo.disableCheck);
		widgetPushDisabled(demo.disableCheck);

		check("Option A (checked)", &demo.checkA);
		check("Option B (unchecked)", &demo.checkB);

		space();
		label("Tri-state checkbox (indeterminate when only some options are on):");

		// recompute the parent state from its children, the parent shows the
		// indeterminate minus (default) or check (all on)
		demo.triStateIndeterminate = demo.triState1 != demo.triState2;
		demo.triStateSelectAll = demo.triState1 && demo.triState2;

		if (check("Select all", &demo.triStateSelectAll, &demo.triStateIndeterminate))
		{
			demo.triState1 = demo.triStateSelectAll;
			demo.triState2 = demo.triStateSelectAll;
		}

		check("Option 1", &demo.triState1);
		check("Option 2", &demo.triState2);

		space();
		label("Bit flags in a single u32 (checkFlag):");

		const u32 flagRead = 1u << 0;
		const u32 flagWrite = 1u << 1;
		const u32 flagExecute = 1u << 2;

		checkFlag("Read", &demo.checkFlags, flagRead);
		checkFlag("Write", &demo.checkFlags, flagWrite);
		checkFlag("Execute", &demo.checkFlags, flagExecute);

		char flagsValue[32];
		snprintf(flagsValue, sizeof(flagsValue), "flags = 0x%X", demo.checkFlags);
		label(flagsValue);

		space();
		label("Disabled checkbox:");
		widgetSetNextDisabled();
		bool disabledCheck = true;
		check("Cannot change", &disabledCheck);
		widgetPopDisabled();
		expandableEnd();
	}

	// ------------------------------------------------------------------
	// circular Slider
	// ------------------------------------------------------------------
	if (expandableBegin("Circular Sliders", &demo.expandCircularSlider))
	{
		check("Disable##CircularSlider", &demo.disableCircularSlider);
		widgetPushDisabled(demo.disableCircularSlider);

		circularSliderFloat("Volume", &demo.circularVal, 0.0f, 1.0f, 0.01f);
		sameLine();
		circularSliderFloat("Pan", &demo.circularTwoSide, -1.0f, 1.0f, 0.01f, true);
		sameLine();
		circularSliderFloat("Speed", &demo.circularVal2, 0.0f, 100.0f, 1.0f);

		space();
		circularSliderFloat("Test", &demo.circularVal3, 0.0f, 100.0f, 1.0f, false, 10.0f, CircularSliderFlags::ShowValueInCenter);
		widgetPopDisabled();
		expandableEnd();
	}

	// ------------------------------------------------------------------
	// color Picker
	// ------------------------------------------------------------------
	if (expandableBegin("Color Picker", &demo.expandColorPicker))
	{
		check("Disable##ColorPicker", &demo.disableColorPicker);
		widgetPushDisabled(demo.disableColorPicker);

		label("Color picker:");
		colorPicker("##cpDefault", &demo.pickerColor);

		space();
		label("Color picker popup (instant):");
		colorPickerPopup("##cpPopup", &demo.pickerColor);

		space();
		label("Color picker popup (OK/Cancel):");
		colorPickerPopup("##cpPopupOkCancel", &demo.pickerColor, ColorPickerFlags::PopupApplyButtons);

		space();
		label("Color picker with palette + custom swatches:");
		colorPicker("##cpPalette", &demo.pickerColor,
			ColorPickerFlags::ShowPalette, nullptr,
			demo.customPickerColors, &demo.customPickerColorCount, 16);

		space();
		label("Color picker popup with palette:");
		colorPickerPopup("##cpPopupPalette", &demo.pickerColor,
			ColorPickerFlags::ShowPalette, nullptr,
			demo.customPickerColors, &demo.customPickerColorCount, 16);

		char buf[128];
		snprintf(buf, sizeof(buf), "R: %.2f G: %.2f B: %.2f A: %.2f",
			demo.pickerColor.r, demo.pickerColor.g, demo.pickerColor.b, demo.pickerColor.a);
		label(buf);
		widgetPopDisabled();
		expandableEnd();
	}

	// ------------------------------------------------------------------
	// comboSlider
	// ------------------------------------------------------------------
	if (expandableBegin("Combo Sliders", &demo.expandComboSlider))
	{
		check("Disable##ComboSlider", &demo.disableComboSlider);
		widgetPushDisabled(demo.disableComboSlider);

		label("Integer combo slider (unbounded):");
		comboSliderInt(&demo.comboSliderInt);

		space();
		label("Integer combo slider ranged (0..100):");
		comboSliderIntRanged(&demo.comboSliderIntRanged, 0, 100);

		space();
		label("Float combo slider (unbounded):");
		comboSliderFloat(&demo.comboSliderFloat);

		space();
		label("Float combo slider ranged (0..1, type an out of range value to see it flagged):");
		comboSliderFloatRanged(&demo.comboSliderFloatRanged, 0.0f, 1.0f, 0.01f, 0.05f);

		space();
		label("With custom format string:");
		comboSliderFloat(&demo.comboSliderFloatCustomString, 1.0f, 1.0f, "%.2f units");

		space();
		label("No value assigned (indeterminate, editable, starts at 0):");
		check("Assign value##ComboSliderNull", &demo.comboSliderNullAssigned);
		if (demo.comboSliderNullAssigned)
		{
			comboSliderFloat(&demo.comboSliderNullFloat, 1.0f, 1.0f, "%.2f units");
		}
		else
		{
			comboSliderFloat(nullptr, 1.0f, 1.0f, "%.2f units", "Indeterminate");
		}
		widgetPopDisabled();
		expandableEnd();
	}

	// ------------------------------------------------------------------
	// custom file dialog
	// ------------------------------------------------------------------
	if (expandableBegin("Custom File Dialog", &demo.expandCustomFileDialog))
	{
		check("Disable##CustomFileDialog", &demo.disableCustomFileDialog);
		widgetPushDisabled(demo.disableCustomFileDialog);

		label("A popup that browses a virtual file system:");
		static const char* cfdModeLabels[3] = { "Open File", "Save File", "Pick Folder" };
		buttonGroup("##cfdMode", cfdModeLabels, 3, &demo.customFileDialogMode);

		CustomFileDialogFlags cfdFlags = CustomFileDialogFlags::None;

		if (demo.customFileDialogMode == 1)
			cfdFlags = CustomFileDialogFlags::SaveFile;
		else if (demo.customFileDialogMode == 2)
			cfdFlags = CustomFileDialogFlags::PickFolder;

		static bool usePreview = true;
		check("Show Preview Panel", &usePreview);

		space();

		customFileDialog("##demoCustomFileDialog", demoCustomFileDialogList, nullptr, demo.customFileDialogResult, sizeof demo.customFileDialogResult, cfdFlags, usePreview ? demoCustomFileDialogPreview : nullptr, nullptr, demoCustomFileDialogCreateFolder, nullptr);

		std::string cfdResultLabel = "Chosen path: " + std::string(demo.customFileDialogResult);
		label(cfdResultLabel.c_str());
		widgetPopDisabled();
		expandableEnd();
	}

	// ------------------------------------------------------------------
	// custom Widget
	// ------------------------------------------------------------------
	if (expandableBegin("Custom Widget", &demo.expandCustomWidget))
	{
		check("Disable##CustomWidget", &demo.disableCustomWidget);
		widgetPushDisabled(demo.disableCustomWidget);

		label("Custom widget area:");
		Rect cwRect = customWidgetBegin("##demoCustom", 50);
		LineStyle customLineStyle(Color::white, 1.0f);
		customLineStyle.useAntiAliasing = true;
		renderSetLineStyle(customLineStyle);
		renderDrawRectangle(cwRect);
		renderDrawLine(cwRect.topLeft(), cwRect.bottomRight());
		renderDrawLine(cwRect.topRight(), cwRect.bottomLeft());
		customWidgetEnd();
		widgetPopDisabled();
		expandableEnd();
	}

	// ------------------------------------------------------------------
	// Date Time Picker
	// ------------------------------------------------------------------
	if (expandableBegin("Date Time Picker", &demo.expandDateTimePicker))
	{
		check("Disable##DateTimePicker", &demo.disableDateTimePicker);
		check("Show seconds##DateTimePicker", &demo.dateTimeSeconds);
		widgetPushDisabled(demo.disableDateTimePicker);

		DateTimePickerFlags dateTimeFlags = demo.dateTimeSeconds
			? DateTimePickerFlags::ShowSeconds
			: DateTimePickerFlags::None;

		label("Date time picker:");
		dateTimePicker("##dtDefault", &demo.pickerDateTime, dateTimeFlags);

		space();
		label("Date time picker popup (instant):");
		dateTimePickerPopup("##dtPopup", &demo.pickerDateTime, dateTimeFlags);

		space();
		label("Date time picker popup (OK/Cancel):");
		dateTimePickerPopup("##dtPopupOkCancel", &demo.pickerDateTime, dateTimeFlags | DateTimePickerFlags::PopupApplyButtons);

		space();
		label("Date picker:");
		dateTimePicker("##dtDateOnly", &demo.pickerDateTime, DateTimePickerFlags::ShowDate);

		space();
		label("Time picker with seconds:");
		dateTimePicker("##dtTimeOnly", &demo.pickerDateTime,
			DateTimePickerFlags::ShowTime | DateTimePickerFlags::ShowSeconds);

		char buf[128];
		snprintf(buf, sizeof(buf), "%04d-%02d-%02d %02d:%02d:%02d",
			demo.pickerDateTime.year, demo.pickerDateTime.month, demo.pickerDateTime.day,
			demo.pickerDateTime.hour, demo.pickerDateTime.minute, demo.pickerDateTime.second);
		label(buf);
		widgetPopDisabled();
		expandableEnd();
	}

	// ------------------------------------------------------------------
	// drag & Drop API Demo
	// ------------------------------------------------------------------
	if (expandableBegin("Drag & Drop API Demo", &demo.expandDragDrop))
	{
		label("Drag sources:");

		sameLine(0, 20);
		tintPush(Color::orange, TintColorType::Text);
		if (button(("Type A (int): " + std::to_string(demo.dragDropSrcA)).c_str()))
			demo.dragDropSrcA++;
		tintPop();
		if (dragDropWantsTo())
		{
			static int dragObjA = 0;
			dragObjA = demo.dragDropSrcA;
			dragDropBegin(1, &dragObjA);
		}

		sameLine(0, 10);
		tintPush(Color::sky, TintColorType::Text);
		if (button(("Type B (int): " + std::to_string(demo.dragDropSrcB)).c_str()))
			demo.dragDropSrcB++;
		tintPop();
		if (dragDropWantsTo())
		{
			static int dragObjB = 0;
			dragObjB = demo.dragDropSrcB;
			dragDropBegin(2, &dragObjB);
		}

		space();
		label("Drop Targets");
		space();

		label("Target A (accepts type 1):");
		{
			std::string ddTxt;
			if (demo.dragDropTargetAValue)
				ddTxt = "Dropped: " + std::to_string(*(int*)demo.dragDropTargetAValue);
			else
				ddTxt = "Drop type 1 here";
			tintPush(Color::orange, TintColorType::Text);
			label((ddTxt + "##ddTargetA").c_str());
			tintPop();

			if (dragDropGetObjectType() == 1)
				dragDropAllow();

			if (dragDropDroppedOnWidget() && dragDropGetObjectType() == 1)
			{
				static int val;
				val = *(int*)dragDropGetObject();
				demo.dragDropTargetAValue = &val;
				dragDropEnd();
				forceRepaint();
			}
		}

		space();

		label("Target B (accepts type 2):");
		{
			std::string ddTxt;
			if (demo.dragDropTargetBValue)
				ddTxt = "Dropped: " + std::to_string(*(int*)demo.dragDropTargetBValue);
			else
				ddTxt = "Drop type 2 here";
			tintPush(Color::sky, TintColorType::Text);
			label((ddTxt + "##ddTargetB").c_str());
			tintPop();

			if (dragDropGetObjectType() == 2)
				dragDropAllow();

			if (dragDropDroppedOnWidget() && dragDropGetObjectType() == 2)
			{
				static int val;
				val = *(int*)dragDropGetObject();
				demo.dragDropTargetBValue = &val;
				dragDropEnd();
				forceRepaint();
			}
		}

		space();

		label("Target C (accepts types 1 & 2):");
		{
			std::string ddTxt;
			if (demo.dragDropTargetCValue)
				ddTxt = "Dropped: " + std::to_string(*(int*)demo.dragDropTargetCValue);
			else
				ddTxt = "Drop type 1 or 2 here";
			tintPush(Color::yellow, TintColorType::Text);
			label((ddTxt + "##ddTargetC").c_str());
			tintPop();

			u32 type = dragDropGetObjectType();
			if (type == 1 || type == 2)
				dragDropAllow();

			if (dragDropDroppedOnWidget() && (type == 1 || type == 2))
			{
				static int val;
				val = *(int*)dragDropGetObject();
				demo.dragDropTargetCValue = &val;
				dragDropEnd();
				forceRepaint();
			}
		}

		space();
		label("Tip: drag from Type A or Type B buttons into the drop targets above.");

		space();
		label("Drag items between lists:");
		space();

		// deferred move: avoid modifying lists during iteration
		static std::string pendingMoveStr;
		static bool pendingMoveToListA = false;

		{
			std::vector<const char*> itemsA;
			for (auto& s : demo.dragListA)
				itemsA.push_back(s.c_str());

			paddingPush(PaddingType::Layout, Point(0, 0));
			paddingPush(PaddingType::ScrollView, Point(0, 0));
			idPush("dragListA");
			scrollViewBegin("listScrollView", 150, demo.dragScrollListA.y, 0, ScrollViewFlags::NoHorizontalScroll);

			spacingPush(0.0f);
			for (u32 i = 0; i < (u32)itemsA.size(); i++)
			{
				bool isSelected = i == (u32)demo.dragListIdxA;
				if (selectable(itemsA[i], isSelected ? SelectableFlags::Selected : SelectableFlags::Normal))
					demo.dragListIdxA = i;

				if (dragDropWantsTo())
					dragDropBegin(3, (void*)itemsA[i]);
			}
			spacingPop();

			demo.dragScrollListA = scrollViewEnd();
			idPop();
			paddingPop(PaddingType::ScrollView);
			paddingPop(PaddingType::Layout);

			if (dragDropGetObjectType() == 3)
			{
				bool isSelfDrop = false;
				void* draggedObj = dragDropGetObject();
				for (auto& s : demo.dragListA)
					if (s.c_str() == (const char*)draggedObj) { isSelfDrop = true; break; }
				if (!isSelfDrop)
					dragDropAllow();
			}

			if (dragDropDroppedOnWidget() && dragDropGetObjectType() == 3)
			{
				const char* droppedStr = (const char*)dragDropGetObject();
				for (auto& s : demo.dragListB)
				{
					if (s.c_str() == droppedStr)
					{
						pendingMoveStr = s;
						pendingMoveToListA = true;
						dragDropEnd();
						forceRepaint();
						break;
					}
				}
			}
		}

		{
			std::vector<const char*> itemsB;
			for (auto& s : demo.dragListB)
				itemsB.push_back(s.c_str());

			paddingPush(PaddingType::Layout, Point(0, 0));
			paddingPush(PaddingType::ScrollView, Point(0, 0));
			idPush("dragListB");
			scrollViewBegin("listScrollView", 150, demo.dragScrollListB.y, 0, ScrollViewFlags::NoHorizontalScroll);

			spacingPush(0.0f);
			for (u32 i = 0; i < (u32)itemsB.size(); i++)
			{
				bool isSelected = i == (u32)demo.dragListIdxB;
				if (selectable(itemsB[i], isSelected ? SelectableFlags::Selected : SelectableFlags::Normal))
					demo.dragListIdxB = i;

				if (dragDropWantsTo())
					dragDropBegin(3, (void*)itemsB[i]);
			}
			spacingPop();

			demo.dragScrollListB = scrollViewEnd();
			idPop();
			paddingPop(PaddingType::ScrollView);
			paddingPop(PaddingType::Layout);

			if (dragDropGetObjectType() == 3)
			{
				bool isSelfDrop = false;
				void* draggedObj = dragDropGetObject();
				for (auto& s : demo.dragListB)
					if (s.c_str() == (const char*)draggedObj) { isSelfDrop = true; break; }
				if (!isSelfDrop)
					dragDropAllow();
			}

			if (dragDropDroppedOnWidget() && dragDropGetObjectType() == 3)
			{
				const char* droppedStr = (const char*)dragDropGetObject();
				for (auto& s : demo.dragListA)
				{
					if (s.c_str() == droppedStr)
					{
						pendingMoveStr = s;
						pendingMoveToListA = false;
						dragDropEnd();
						forceRepaint();
						break;
					}
				}
			}
		}

		// apply deferred move
		if (!pendingMoveStr.empty())
		{
			if (pendingMoveToListA)
			{
				for (size_t i = 0; i < demo.dragListB.size(); i++)
				{
					if (demo.dragListB[i] == pendingMoveStr)
					{
						demo.dragListA.push_back(std::move(demo.dragListB[i]));
						demo.dragListB.erase(demo.dragListB.begin() + i);
						break;
					}
				}
			}
			else
			{
				for (size_t i = 0; i < demo.dragListA.size(); i++)
				{
					if (demo.dragListA[i] == pendingMoveStr)
					{
						demo.dragListB.push_back(std::move(demo.dragListA[i]));
						demo.dragListA.erase(demo.dragListA.begin() + i);
						break;
					}
				}
			}
			pendingMoveStr.clear();
		}

		space();
		space();
		label("Drag the white image into a slot:");

		auto* whiteImg = themeGetImage(themeGet(), "__WHITEIMAGE__");

		sameLine(0, 20);
		image(whiteImg, 64, HAlignType::Left);
		if (dragDropWantsTo())
		{
			static int payload = 0;
			dragDropBegin(99, &payload);
		}

		space();

		for (int i = 0; i < 3; i++)
		{
			if (i > 0) sameLine(0, 10);

			widgetSetNextWidth(64);
			Rect r = customWidgetBegin(("##slotRect" + std::to_string(i)).c_str(), 64);

			if (demo.imageSlots[i])
			{
				renderSetFillStyle(Color::fromU8(255, 255, 255));
				renderDrawStretchedImage(whiteImg, r);
			}
			else
			{
				renderSetFillStyle(Color::fromU8(150, 50, 50));
				renderDrawSolidRectangle(r);
			}
			char buf[4];
			snprintf(buf, sizeof(buf), "%d", i);
			renderSetColor(Color::fromU8(255, 255, 255));
			HFont slotFont = themeFontGet("normal");

			if (slotFont)
				rendererFontPush(slotFont);

			renderDrawTextInBox(buf, r, HAlignType::Center, VAlignType::Center);

			if (slotFont)
				rendererFontPop();

			customWidgetEnd();

			// only accept drops when drag is active AND the mouse is over THIS slot
			if (dragDropGetObjectType() == 99 && widgetIsHovered())
				dragDropAllow();

			if (dragDropDroppedOnWidget() && dragDropGetObjectType() == 99)
			{
				demo.imageSlots[i] = true;
				dragDropEnd();
				forceRepaint();
			}
		}

		space();
		if (button("Reset"))
		{
			for (int i = 0; i < 3; i++)
				demo.imageSlots[i] = false;
		}

		// drag preview: show the white image at cursor while dragging
		if (dragDropGetObjectType() == 99)
		{
			Point cursor = mouseGetPosition();
			renderDrawStretchedImage(whiteImg, Rect(cursor.x - 32, cursor.y - 32, 64, 64));
		}

		expandableEnd();
	}

	// ------------------------------------------------------------------
	// dropdown
	// ------------------------------------------------------------------
	if (expandableBegin("Dropdown", &demo.expandDropdown))
	{
		check("Disable##Dropdown", &demo.disableDropdown);
		widgetPushDisabled(demo.disableDropdown);

		static const char* items[] = { "Apple", "Banana", "Cherry", "Date", "Elderberry" };

		label("Basic dropdown:");
		dropdown("##ddBasic", demo.dropdownSel, items, 5);

		space();
		label("With max visible items = 3:");
		dropdown("##ddMax3", demo.dropdownSel, items, 5, 3);

		space();
		label("No selection at start, with indeterminate text:");
		dropdown("##ddNoSel", demo.dropdownNoSel, items, 5, ~0, "Indeterminate");

		space();
		label("Indeterminate with disabled dropdown:");
		widgetPushDisabled(true);
		dropdown("##ddNoSelDisabled", demo.dropdownNoSel, items, 5, ~0, "Indeterminate");
		widgetPopDisabled();

		char buf[64];
		snprintf(buf, sizeof(buf), "Selected index: %d", demo.dropdownSel);
		label(buf);
		widgetPopDisabled();
		expandableEnd();
	}

	// ------------------------------------------------------------------
	// expandable (nested)
	// ------------------------------------------------------------------
	if (expandableBegin("Expandable (nested)", &demo.expandExpandable))
	{
		check("Disable##Expandable", &demo.disableExpandable);
		widgetPushDisabled(demo.disableExpandable);

		label("Expandables can be nested:");

		if (expandableBegin("Nested A"))
		{
			label("Content of Nested A");
			expandableEnd();
		}

		if (expandableBegin("Nested B"))
		{
			label("Content of Nested B");

			if (expandableBegin("Nested C (inside B)"))
			{
				label("Deep nested content");
				expandableEnd();
			}
			expandableEnd();
		}
		widgetPopDisabled();
		expandableEnd();
	}

	// ------------------------------------------------------------------
	// flowgraph
	// ------------------------------------------------------------------
	if (expandableBegin("Flowgraph", &demo.expandFlowGraph))
	{
		HUI_PERF_SCOPE("Flowgraph");

		check("Disable##Flowgraph", &demo.disableFlowGraph);
		widgetPushDisabled(demo.disableFlowGraph);

		static const char* linkStyles[] = { "Curve", "Right Angle", "Diagonal" };

		label("Drag nodes (clicking raises them), drag empty space to box select, drag slots to connect (connected inputs reconnect, empty inputs can drag to outputs), drop a link on empty space (a node body away from its slots counts too) or RMB click to open the node create popup, click the title bar arrow to collapse a node, group nodes resize from the bottom-right and carry the nodes inside them, RMB a slot disconnects it, MMB drag pans, wheel zooms, double-click a title to rename.");
		dropdown("##flowGraphLinkStyle", demo.flowGraphLinkStyle, linkStyles, 3);
		demo.flowGraphState.linkStyle = (FlowGraphLinkStyle)demo.flowGraphLinkStyle;
		check("Snap To Grid##FlowGraph", &demo.flowGraphState.snapToGrid);
		check("Signal One-To-One##FlowGraph", &demo.flowGraphState.signalOneToOne);

		bool oneToOne = demo.flowGraphOneToOne;

		check("Outputs One-To-One##FlowGraph", &demo.flowGraphOneToOne);

		if (oneToOne != demo.flowGraphOneToOne)
			demoFlowSetOneToOne(demo.flowGraphState, demo.flowGraphOneToOne);

		if (button("Add Node##FlowGraph"))
		{
			demoAddFlowgraphNode(demo.flowGraphState, demo.flowGraphOneToOne);
			forceRepaint();
		}

		sameLine();

		if (button("Collapse Node##FlowGraph"))
		{
			i32 selectedNode = demo.flowGraphState.selectedNode;

			if (selectedNode >= 0 && selectedNode < (i32)demo.flowGraphState.nodes.size())
			{
				auto& node = demo.flowGraphState.nodes[selectedNode];

				if (!node.isGroup)
					node.collapsed = !node.collapsed;

				forceRepaint();
			}
		}

		sameLine();

		if (button(demo.flowGraphState.flowAnimationPlaying ? "Stop Flow##FlowGraph" : "Play Flow##FlowGraph"))
		{
			bool start = !demo.flowGraphState.flowAnimationPlaying;

			demo.flowGraphState.flowAnimationPlaying = start;

			if (start)
			{
				if (demo.flowGraphState.selectedNode < 0)
					demo.flowGraphState.selectedNode = 0;

				demo.flowGraphState.flowAnimationTime = 0;
			}

			forceRepaint();
		}

		sameLine();

		if (button("Fit All##FlowGraph"))
			flowgraphFitAll(&demo.flowGraphState);

		sameLine();

		if (button("Save FG##FlowGraph"))
			flowGraphStateSaveToFile(demo.flowGraphState, "demo_flowgraph.json");

		sameLine();

		if (button("Load FG##FlowGraph"))
		{
			if (flowGraphStateLoadFromFile(demo.flowGraphState, "demo_flowgraph.json"))
				forceRepaint();
		}

		sameLine();

		if (button("Reset##FlowGraph"))
			demoInitFlowgraph(demo.flowGraphState, demo.flowGraphOneToOne);

		{
			HUI_PERF_SCOPE("Flowgraph canvas");
			flowgraph("##demoFlowGraph", &demo.flowGraphState, 560.0f);
		}

		widgetPopDisabled();
		expandableEnd();
	}

	// ------------------------------------------------------------------
	// virtualized hierarchy widget
	// ------------------------------------------------------------------
	if (expandableBegin("Hierarchy Widget", &demo.expandHierarchy))
	{
		check("Disable##Hierarchy", &demo.disableHierarchy);
		widgetPushDisabled(demo.disableHierarchy);

		label("A virtualized hierarchy driven by a data source, with customizable left gutter flags, object and end icons and trailing row buttons:");
		label("Click a row to select it, Ctrl+click toggles rows, Shift+click selects a range, F2 or clicking an already selected row starts an in-place rename, arrow keys navigate and left/right collapse or expand, the arrow toggles children, the left gutter icons toggle arbitrary per row flags, dragging a row reorders it and drags near the top or bottom edge auto scroll the list. Prefabs show a custom text color and a go to prefab end icon:");

		if (demo.hierarchyNodes.empty())
		{
			auto addNode = [&](const char* label, i32 parent)
			{
				DemoHierarchyNode node;
				snprintf(node.label, sizeof(node.label), "%s", label);
				node.parent = parent;
				node.order = 0;

				// append after the existing children of this parent
				for (const DemoHierarchyNode& existing : demo.hierarchyNodes)
				{
					if (existing.parent == parent)
						node.order++;
				}

				demo.hierarchyNodes.push_back(node);

				return (i32)demo.hierarchyNodes.size() - 1;
			};

			i32 root = addNode("SampleScene", -1);
			addNode("Main Camera", root);
			addNode("Directional Light", root);
			i32 treeNode = addNode("Tree", root);
			addNode("Branch", treeNode);
			addNode("Leaf", treeNode);
			i32 ui = addNode("UI", root);
			addNode("Canvas", ui);
			i32 prefab = addNode("Crate (Prefab)", root);
			demo.hierarchyNodes[prefab].isPrefab = true;
		}

		// flatten the visible nodes, only expanded subtrees are submitted
		demo.hierarchyRows.clear();

		auto collectRows = [&](auto&& self, i32 nodeIndex) -> void
		{
			demo.hierarchyRows.push_back((u32)nodeIndex);

			if (!demo.hierarchyNodes[nodeIndex].expanded)
				return;

			for (i32 child : demoHierarchyChildren(demo, nodeIndex))
				self(self, child);
		};

		for (i32 i = 0; i < (i32)demo.hierarchyNodes.size(); i++)
			if (demo.hierarchyNodes[i].parent < 0)
				collectRows(collectRows, i);

		HierarchyDataSource hierarchySource;
		hierarchySource.userData = &demo;
		hierarchySource.getItemCount = demoHierarchyItemCount;
		hierarchySource.getItem = demoHierarchyItem;
		hierarchySource.leftIconCount = 2;

		HierarchyRenameState hierarchyRename;

		if (demo.hierarchyRenameNode >= 0 && demoHierarchyRowIndex(demo, demo.hierarchyRenameNode) >= 0)
		{
			hierarchyRename.index = demoHierarchyRowIndex(demo, demo.hierarchyRenameNode);
			hierarchyRename.text = demo.hierarchyRenameText;
			hierarchyRename.textSize = (u32)sizeof(demo.hierarchyRenameText);
			hierarchyRename.started = demo.hierarchyRenameJustStarted;
			hierarchyRename.cancelled = demo.hierarchyRenameCancelled;
			hierarchyRename.hadFocus = demo.hierarchyRenameHadFocus;
		}

		HierarchyResult hierarchyResult = hierarchy(
			"##demoHierarchy", hierarchySource, demo.hierarchyScroll, 260.0f, 0.0f,
			hierarchyRename.index >= 0 ? &hierarchyRename : nullptr, &demo.hierarchyDrag);

		if (demo.hierarchyRenameJustStarted)
			demo.hierarchyRenameJustStarted = false;

		// an active drag is a move, not a click, so a pending collapse is dropped
		if (demo.hierarchyDrag.dragging)
			demo.hierarchyPendingClickCollapse = -1;

		// keep the cancel and focus flags across frames, the rename state struct is rebuilt every frame
		demo.hierarchyRenameCancelled = hierarchyRename.cancelled;
		demo.hierarchyRenameHadFocus = hierarchyRename.hadFocus;

		if (demo.hierarchyRenameNode >= 0 && hierarchyRename.finished)
		{
			if (!hierarchyRename.cancelled && demo.hierarchyRenameText[0]
				&& strcmp(demo.hierarchyNodes[demo.hierarchyRenameNode].label, demo.hierarchyRenameText) != 0)
			{
				snprintf(demo.hierarchyNodes[demo.hierarchyRenameNode].label, sizeof(demo.hierarchyNodes[demo.hierarchyRenameNode].label), "%s", demo.hierarchyRenameText);
				snprintf(demo.hierarchyInfo, sizeof(demo.hierarchyInfo), "Renamed to '%s'", demo.hierarchyNodes[demo.hierarchyRenameNode].label);
			}

			demo.hierarchyRenameNode = -1;
			demo.hierarchyRenameCancelled = false;
			demo.hierarchyRenameHadFocus = false;
			forceRepaint();
		}

		if (hierarchyResult.arrowClicked >= 0 && hierarchyResult.arrowClicked < (i32)demo.hierarchyRows.size())
		{
			i32 nodeIndex = (i32)demo.hierarchyRows[hierarchyResult.arrowClicked];

			demoHierarchySelectSingle(demo, nodeIndex);
			demo.hierarchyNodes[nodeIndex].expanded = !demo.hierarchyNodes[nodeIndex].expanded;
			demo.hierarchyPendingClickCollapse = -1;
			windowReleaseCapture();
			forceRepaint();
		}

		// keyboard navigation: up/down select, left/right collapse or expand
		if (hierarchyResult.keyFocusRow >= 0 && hierarchyResult.keyFocusRow < (i32)demo.hierarchyRows.size())
			demoHierarchySelectSingle(demo, (i32)demo.hierarchyRows[hierarchyResult.keyFocusRow]);

		if (hierarchyResult.keyCollapseRow >= 0 && hierarchyResult.keyCollapseRow < (i32)demo.hierarchyRows.size())
			demo.hierarchyNodes[demo.hierarchyRows[hierarchyResult.keyCollapseRow]].expanded = false;

		if (hierarchyResult.keyExpandRow >= 0 && hierarchyResult.keyExpandRow < (i32)demo.hierarchyRows.size())
			demo.hierarchyNodes[demo.hierarchyRows[hierarchyResult.keyExpandRow]].expanded = true;

		// F2 starts an in-place rename on the selected (or hovered) row
		if (hierarchyResult.keyRenameRow >= 0 && hierarchyResult.keyRenameRow < (i32)demo.hierarchyRows.size()
			&& demo.hierarchyRenameNode < 0)
			demoHierarchyBeginRename(demo, (i32)demo.hierarchyRows[hierarchyResult.keyRenameRow]);

		// the end icon of a prefab row opens the prefab
		if (hierarchyResult.endIconClicked >= 0 && hierarchyResult.endIconClicked < (i32)demo.hierarchyRows.size())
		{
			i32 nodeIndex = (i32)demo.hierarchyRows[hierarchyResult.endIconClicked];

			demoHierarchySelectSingle(demo, nodeIndex);
			snprintf(demo.hierarchyInfo, sizeof(demo.hierarchyInfo), "Opened prefab '%s'", demo.hierarchyNodes[nodeIndex].label);
		}

		if (demo.hierarchyInfo[0])
			label(demo.hierarchyInfo);

		if (hierarchyResult.move.moved
			&& hierarchyResult.move.fromRow >= 0 && hierarchyResult.move.fromRow < (i32)demo.hierarchyRows.size()
			&& hierarchyResult.move.toRow >= 0 && hierarchyResult.move.toRow < (i32)demo.hierarchyRows.size())
		{
			i32 from = (i32)demo.hierarchyRows[hierarchyResult.move.fromRow];
			i32 to = (i32)demo.hierarchyRows[hierarchyResult.move.toRow];

			// dropping into a node makes it a child, before/after keep the target's parent
			i32 newParent = hierarchyResult.move.mode == HierarchyDropMode::Into
				? to
				: demo.hierarchyNodes[to].parent;

			// dragging a row that is part of a multi-selection moves the whole selection
			std::vector<i32> dragNodes;

			if (demoHierarchyIsSelected(demo, from))
				dragNodes = demoHierarchySelectionList(demo);
			else
				dragNodes.push_back(from);

			// a node cannot be moved below itself or one of its own descendants,
			// and the drop target itself cannot be part of the dragged nodes
			bool invalid = false;

			for (i32 node : dragNodes)
			{
				if (node == to)
				{
					invalid = true;
					break;
				}

				for (i32 parent = newParent; parent >= 0; parent = demo.hierarchyNodes[parent].parent)
				{
					if (parent == node)
					{
						invalid = true;
						break;
					}
				}

				if (invalid)
					break;
			}

			if (!invalid)
			{
				// rebuild the ordered child list of the new parent, remove the dragged
				// nodes from it and insert them at the drop position so siblings reorder
				std::vector<i32> children = demoHierarchyChildren(demo, newParent);

				for (i32 node : dragNodes)
					children.erase(std::remove(children.begin(), children.end(), node), children.end());

				if (hierarchyResult.move.mode == HierarchyDropMode::Into)
				{
					children.insert(children.end(), dragNodes.begin(), dragNodes.end());
					demo.hierarchyNodes[to].expanded = true;
				}
				else
				{
					auto iter = std::find(children.begin(), children.end(), to);
					i32 insertIndex = iter == children.end() ? (i32)children.size() : (i32)(iter - children.begin());

					if (iter != children.end() && hierarchyResult.move.mode == HierarchyDropMode::After)
						insertIndex++;

					children.insert(children.begin() + insertIndex, dragNodes.begin(), dragNodes.end());
				}

				// remember the old parents so their remaining children get renumbered
				std::vector<i32> oldParents;

				for (i32 node : dragNodes)
				{
					i32 oldParent = demo.hierarchyNodes[node].parent;

					if (oldParent != newParent && std::find(oldParents.begin(), oldParents.end(), oldParent) == oldParents.end())
						oldParents.push_back(oldParent);

					demo.hierarchyNodes[node].parent = newParent;
				}

				for (i32 i = 0; i < (i32)children.size(); i++)
					demo.hierarchyNodes[children[i]].order = i;

				for (i32 oldParent : oldParents)
				{
					std::vector<i32> oldChildren = demoHierarchyChildren(demo, oldParent);

					for (i32 i = 0; i < (i32)oldChildren.size(); i++)
						demo.hierarchyNodes[oldChildren[i]].order = i;
				}

				if (dragNodes.size() > 1)
					demo.hierarchyAnchor = from;
				else
					demoHierarchySelectSingle(demo, from);
			}
		}

		if (hierarchyResult.leftIconClicked >= 0 && hierarchyResult.leftIconClicked < (i32)demo.hierarchyRows.size())
		{
			DemoHierarchyNode& node = demo.hierarchyNodes[demo.hierarchyRows[hierarchyResult.leftIconClicked]];

			if (hierarchyResult.leftIconIndex == 0)
				node.visible = !node.visible;
			else if (hierarchyResult.leftIconIndex == 1)
				node.locked = !node.locked;
		}

		if (hierarchyResult.pressed >= 0 && hierarchyResult.pressed < (i32)demo.hierarchyRows.size()
			&& demo.hierarchyRenameNode < 0)
		{
			i32 nodeIndex = (i32)demo.hierarchyRows[hierarchyResult.pressed];
			const InputEvent& pressEv = inputEventGet();
			bool ctrlDown = has(pressEv.mouse.modifiers, KeyModifiers::Control);
			bool shiftDown = has(pressEv.mouse.modifiers, KeyModifiers::Shift);
			i32 selectionCount = (i32)demoHierarchySelectionList(demo).size();

			// a click on an already selected row starts an in-place rename on release
			demo.hierarchyRenameOnRelease = (hierarchyResult.pressedOnLabel && !ctrlDown && !shiftDown
				&& demoHierarchyIsSelected(demo, nodeIndex) && selectionCount <= 1) ? nodeIndex : -1;

			// locked nodes cannot be dragged, stop the widget from tracking a drag
			if (demo.hierarchyNodes[nodeIndex].locked)
				demo.hierarchyDrag = HierarchyDragState();

			if (shiftDown)
			{
				// shift extends from the last clicked row to this one, ctrl+shift adds the range
				demo.hierarchyPendingClickCollapse = -1;
				demoHierarchySelectRange(demo, nodeIndex, ctrlDown);
				forceRepaint();
			}
			else if (ctrlDown)
			{
				// ctrl toggles a single row in or out of the selection
				demo.hierarchyPendingClickCollapse = -1;
				demoHierarchyToggleSelection(demo, nodeIndex);
				forceRepaint();
			}
			else if (hierarchyResult.pressedOnLabel)
			{
				if (demoHierarchyIsSelected(demo, nodeIndex) && selectionCount > 1)
				{
					// keep the multi-selection for a possible drag, but collapse it to
					// this row on a click without a drag, like a normal click
					demoHierarchySetSelection(demo, demoHierarchySelectionList(demo), nodeIndex);
					demo.hierarchyPendingClickCollapse = nodeIndex;
				}
				else
				{
					demoHierarchySelectSingle(demo, nodeIndex);
					demo.hierarchyPendingClickCollapse = -1;
				}
			}
			else
			{
				// clicking the arrow or an icon only focuses the row
				demoHierarchySelectSingle(demo, nodeIndex);
				demo.hierarchyPendingClickCollapse = -1;
			}
		}

		// a click without a drag collapses a kept multi-selection to the clicked row,
		// and a click on the already selected row starts an in-place rename
		if (hierarchyResult.clicked >= 0 && hierarchyResult.clicked < (i32)demo.hierarchyRows.size())
		{
			if (demo.hierarchyPendingClickCollapse >= 0)
			{
				demoHierarchySelectSingle(demo, demo.hierarchyPendingClickCollapse);
				demo.hierarchyPendingClickCollapse = -1;
			}

			if (demo.hierarchyRenameOnRelease == (i32)demo.hierarchyRows[hierarchyResult.clicked]
				&& demo.hierarchyRenameNode < 0)
			{
				demoHierarchyBeginRename(demo, demo.hierarchyRenameOnRelease);
			}

			demo.hierarchyRenameOnRelease = -1;
		}

		widgetPopDisabled();
		expandableEnd();
	}

	// ------------------------------------------------------------------
	// images & Textures
	// ------------------------------------------------------------------
	if (expandableBegin("Images & Textures", &demo.expandImages))
	{
		check("Disable##Images", &demo.disableImages);
		widgetPushDisabled(demo.disableImages);

		if (!demo.demoImage)
		{
			demo.demoImage = themeGetImage(themeGet(), "__WHITEIMAGE__");
		}

		label("Basic image (KeepAspect):");
		image(demo.demoImage, 64);

		space();
		label("Image Stretch:");
		image(demo.demoImage, 64, HAlignType::Center, VAlignType::Center, ImageFitType::Stretch);

		space();
		label("Image Center alignment:");
		image(demo.demoImage, 64, HAlignType::Center);

		space();
		label("Image Left alignment:");
		image(demo.demoImage, 64, HAlignType::Left);

		space();
		label("Image Right alignment:");
		image(demo.demoImage, 64, HAlignType::Right);

		space();
		label("Images on the same line:");
		image(demo.demoImage, 32, HAlignType::Left);
		sameLine();
		image(demo.demoImage, 32);
		sameLine();
		image(demo.demoImage, 32);

		space();
		label("Texture widget (using color check checkers image as texture):");
		// just using an image as a texture for demo purposes if no real texture available
		
		texture(themeGetAtlasTexture(), 64, 64, 64);
		widgetPopDisabled();
		expandableEnd();
	}

	// ------------------------------------------------------------------
	// inspector
	// ------------------------------------------------------------------
	if (expandableBegin("Inspector", &demo.expandPropertyGrid))
	{
		check("Disable##PropertyGrid", &demo.disablePropertyGrid);
		widgetPushDisabled(demo.disablePropertyGrid);

		static const char* layers[] = { "Default", "Environment", "Player", "Enemy", "UI" };
		static const char* lodLevels[] = { "LOD 0", "LOD 1", "LOD 2", "LOD 3" };
		static const char* shadingModes[] = { "Unlit", "Lambert", "Blinn-Phong", "PBR" };
		static const char* cullModes[] = { "None", "Back", "Front" };
		static const f32 scaleDefault[3] = { 1.0f, 1.0f, 1.0f };
		static const f32 opacityDefault = 1.0f;
		static const i32 priorityDefault = 100;

		label("A property inspector with groups, ranging, custom value widgets and a label context menu (right click a label for Copy/Paste/Reset):");
		space();

		InspectorPropertyInfo identityProps[4] = {};

		identityProps[0].name = "Name";
		identityProps[0].type = InspectorPropertyType::String;
		identityProps[0].value = demo.pgMeshName;
		identityProps[0].textSize = sizeof(demo.pgMeshName);
		identityProps[1].name = "Tag";
		identityProps[1].type = InspectorPropertyType::String;
		identityProps[1].value = demo.pgTag;
		identityProps[1].textSize = sizeof(demo.pgTag);
		identityProps[2].name = "Layer";
		identityProps[2].type = InspectorPropertyType::Enum;
		identityProps[2].value = &demo.pgLayer;
		identityProps[2].enumItems = layers;
		identityProps[2].enumItemCount = 5;
		identityProps[3].name = "Mesh Asset";
		identityProps[3].type = InspectorPropertyType::Label;
		identityProps[3].value = (void*)"assets/models/monkey.obj";

		InspectorPropertyInfo geometryProps[3] = {};

		geometryProps[0].name = "Vertices";
		geometryProps[0].type = InspectorPropertyType::I32;
		geometryProps[0].value = &demo.pgVertexCount;
		geometryProps[1].name = "Triangles";
		geometryProps[1].type = InspectorPropertyType::I32;
		geometryProps[1].value = &demo.pgTriangleCount;
		geometryProps[2].name = "LOD Level";
		geometryProps[2].type = InspectorPropertyType::Enum;
		geometryProps[2].value = &demo.pgLodLevel;
		geometryProps[2].enumItems = lodLevels;
		geometryProps[2].enumItemCount = 4;

		InspectorPropertyInfo transformProps[5] = {};

		transformProps[0].name = "Position";
		transformProps[0].type = InspectorPropertyType::Vec3;
		transformProps[0].value = demo.pgPos;
		transformProps[1].name = "Rotation";
		transformProps[1].type = InspectorPropertyType::Vec3;
		transformProps[1].value = demo.pgRot;
		transformProps[2].name = "Scale";
		transformProps[2].type = InspectorPropertyType::Vec3;
		transformProps[2].value = demo.pgScale;
		transformProps[2].defaultValue = scaleDefault;
		transformProps[3].name = "Bounds Min";
		transformProps[3].type = InspectorPropertyType::Vec3;
		transformProps[3].value = demo.pgBoundsMin;
		transformProps[4].name = "Bounds Max";
		transformProps[4].type = InspectorPropertyType::Vec3;
		transformProps[4].value = demo.pgBoundsMax;

		InspectorPropertyInfo materialProps[7] = {};

		materialProps[0].name = "Albedo";
		materialProps[0].type = InspectorPropertyType::ColorFloat;
		materialProps[0].value = &demo.pgAlbedoColor;
		materialProps[1].name = "Emission";
		materialProps[1].type = InspectorPropertyType::ColorFloat;
		materialProps[1].value = &demo.pgEmissionColor;
		materialProps[2].name = "Roughness";
		materialProps[2].type = InspectorPropertyType::F32;
		materialProps[2].value = &demo.pgRoughness;
		materialProps[2].minValue = 0.0f;
		materialProps[2].maxValue = 1.0f;
		materialProps[3].name = "Metalness";
		materialProps[3].type = InspectorPropertyType::F32;
		materialProps[3].value = &demo.pgMetalness;
		materialProps[3].minValue = 0.0f;
		materialProps[3].maxValue = 1.0f;
		materialProps[4].name = "Opacity";
		materialProps[4].type = InspectorPropertyType::F32;
		materialProps[4].value = &demo.pgOpacity;
		materialProps[4].minValue = 0.0f;
		materialProps[4].maxValue = 1.0f;
		materialProps[4].defaultValue = &opacityDefault;
		materialProps[5].name = "Shading Mode";
		materialProps[5].type = InspectorPropertyType::Enum;
		materialProps[5].value = &demo.pgShadingMode;
		materialProps[5].enumItems = shadingModes;
		materialProps[5].enumItemCount = 4;
		materialProps[6].name = "Texture Map";
		materialProps[6].type = InspectorPropertyType::Custom;
		materialProps[6].customValueWidget = demoPropertyGridTexture;
		materialProps[6].userData = &demo;

		InspectorPropertyInfo renderProps[8] = {};

		renderProps[0].name = "Cast Shadows";
		renderProps[0].type = InspectorPropertyType::Bool;
		renderProps[0].value = &demo.pgCastShadows;
		renderProps[1].name = "Receive Shadows";
		renderProps[1].type = InspectorPropertyType::Bool;
		renderProps[1].value = &demo.pgReceiveShadows;
		renderProps[2].name = "Double-Sided";
		renderProps[2].type = InspectorPropertyType::Bool;
		renderProps[2].value = &demo.pgDoubleSided;
		renderProps[3].name = "Smooth Normals";
		renderProps[3].type = InspectorPropertyType::Bool;
		renderProps[3].value = &demo.pgSmoothNormals;
		renderProps[4].name = "Wireframe Overlay";
		renderProps[4].type = InspectorPropertyType::Bool;
		renderProps[4].value = &demo.pgWireframe;
		renderProps[5].name = "Frustum Culling";
		renderProps[5].type = InspectorPropertyType::Bool;
		renderProps[5].value = &demo.pgFrustumCulling;
		renderProps[6].name = "Cull Mode";
		renderProps[6].type = InspectorPropertyType::Enum;
		renderProps[6].value = &demo.pgCullMode;
		renderProps[6].enumItems = cullModes;
		renderProps[6].enumItemCount = 3;
		renderProps[7].name = "Draw Priority";
		renderProps[7].type = InspectorPropertyType::I32;
		renderProps[7].value = &demo.pgDrawPriority;
		renderProps[7].minValue = 0.0f;
		renderProps[7].maxValue = 1000.0f;
		renderProps[7].scrollStep = 10.0f;
		renderProps[7].formatStr = "Priority %.0f";
		renderProps[7].defaultValue = &priorityDefault;

		InspectorGroup groups[6] = {};

		groups[0].name = "Identity";
		groups[0].expanded = &demo.pgGroupIdentity;
		groups[0].properties = identityProps;
		groups[0].propertyCount = 4;
		groups[1].name = "Geometry";
		groups[1].expanded = &demo.pgGroupGeometry;
		groups[1].properties = geometryProps;
		groups[1].propertyCount = 3;
		groups[2].name = "Transform";
		groups[2].expanded = &demo.pgGroupTransform;
		groups[2].properties = transformProps;
		groups[2].propertyCount = 5;
		groups[3].name = "Material";
		groups[3].expanded = &demo.pgGroupMaterial;
		groups[3].properties = materialProps;
		groups[3].propertyCount = 7;
		groups[4].name = "Render";
		groups[4].expanded = &demo.pgGroupRender;
		groups[4].properties = renderProps;
		groups[4].propertyCount = 8;

		InspectorParams params;

		params.id = "demoPropertyGrid";
		params.groups = groups;
		params.groupCount = 5;
		params.labelColumnWidth = 150.0f;
		params.height = 400.0f;

		inspector(params);

		widgetPopDisabled();
		expandableEnd();
	}

	// ------------------------------------------------------------------
	// label
	// ------------------------------------------------------------------
	if (expandableBegin("Labels", &demo.expandLabel))
	{
		check("Disable##Label", &demo.disableLabel);
		widgetPushDisabled(demo.disableLabel);

		label("Left aligned (default)");
		label("Center aligned", HAlignType::Center);
		label("Right aligned", HAlignType::Right);

		space();
		label("Custom color labels:");
		labelCustomColor("Red left", Color::red);
		labelCustomColor("Green center", Color::green, HAlignType::Center);
		labelCustomColor("Blue right", Color::blue, HAlignType::Right);
		labelCustomColor("Orange left (multiline)", Color::orange);
		labelCustomColorMultiline("This is a cyan multiline label with custom color that wraps across lines.", Color::cyan, HAlignType::Left);

		space();
		label("Pushed font labels (fontPush / fontPop):");
		HFont titleFont = themeFontGet("title");
		HFont headingFont = themeFontGet("heading");
		HFont italicFont = themeFontGet("normal-italic");

		fontPush(titleFont);
		label("Title Font Label");
		labelCustomColor("Title + magenta center", Color::magenta, HAlignType::Center);
		fontPop();

		fontPush(headingFont);
		label("Heading Font Label");
		labelCustomColor("Heading + yellow right", Color::yellow, HAlignType::Right);
		fontPop();

		fontPush(italicFont);
		labelCustomColor("Italic + sky left", Color::sky);
		labelCustomColorMultiline("Italic + green multiline wrapping text with custom font and color.", Color::green, HAlignType::Center);
		fontPop();

		space();
		label("Pushed font on widgets with text (fontPush / fontPop):");

		fontPush(headingFont);
		button("Button with pushed font");
		textInput("##tiPushedFont", demo.textPushedFont, sizeof(demo.textPushedFont));
		comboSliderFloat(&demo.comboSliderPushedFont, 1.0f, 1.0f, "%.2f");
		fontPop();
		widgetPopDisabled();
		expandableEnd();
	}

	// ------------------------------------------------------------------
	// Lines & Primitives
	// ------------------------------------------------------------------
	{
		static bool expandLinesPrims = false;
		if (expandableBegin("Lines & Primitives", &expandLinesPrims))
		{
			// enable AA for demo
			contextGetSettings().lineAntiAliasing = true;
			contextGetSettings().lineAntiAliasingSkirtWidthPixels = 1.0f;

			// animate the second 1px line: hold it horizontal, then sweep to oblique and back
			demo.lineTiltAnim += dt * 0.5f;
			if (demo.lineTiltAnim >= 1.0f) demo.lineTiltAnim -= 1.0f;
			forceRepaint();

			label("Primitives in viewport:");
			Rect lpViewport = viewportBegin("##linesPrimsViewport", 650);
			Point vo = lpViewport.topLeft();

			// 1px lines
			renderSetLineStyle(LineStyle(Color::white, 1.0f));
			renderDrawLine(vo + Point{ 10, 20 }, vo + Point{ 150, 20 });
			// phase < 0.6 stays exactly horizontal, the rest sweeps 0 -> oblique -> 0
			f32 lineEndY = 30.0f;

			if (demo.lineTiltAnim > 0.6f)
			{
				lineEndY += 25.0f * sinf(M_PI * (demo.lineTiltAnim - 0.6f) / 0.4f);
			}

			renderDrawLine(vo + Point{ 10, 30 }, vo + Point{ 150, lineEndY });
			renderDrawLine(vo + Point{ 170, 20 }, vo + Point{ 170, 140 });

			// 5px lines
			renderSetLineStyle(LineStyle(Color::white, 5.0f));
			renderDrawLine(vo + Point{ 10, 60 }, vo + Point{ 150, 60 });
			renderDrawLine(vo + Point{ 10, 80 }, vo + Point{ 150, 70 });
			renderDrawLine(vo + Point{ 200, 20 }, vo + Point{ 200, 140 });

			// 10px lines again
			renderSetLineStyle(LineStyle(Color::white, 10.0f));
			renderDrawLine(vo + Point{ 10, 110 }, vo + Point{ 150, 110 });
			renderDrawLine(vo + Point{ 10, 120 }, vo + Point{ 150, 130 });
			renderDrawLine(vo + Point{ 230, 20 }, vo + Point{ 230, 140 });

			space();

			// Primitives with widths 1, 5, 10
			renderSetLineStyle(LineStyle(Color::cyan, 1.0f));
			renderDrawRectangle({ vo.x + 10, vo.y + 150, 60, 40 });
			renderSetLineStyle(LineStyle(Color::cyan, 5.0f));
			renderDrawRectangle({ vo.x + 80, vo.y + 150, 60, 40 });
			renderSetLineStyle(LineStyle(Color::cyan, 10.0f));
			renderDrawRectangle({ vo.x + 150, vo.y + 150, 60, 40 });

			renderSetLineStyle(LineStyle(Color::yellow, 1.0f));
			renderDrawCircle(vo + Point{ 40, 230 }, 20, 32);
			renderSetLineStyle(LineStyle(Color::yellow, 5.0f));
			renderDrawCircle(vo + Point{ 110, 230 }, 20, 32);
			renderSetLineStyle(LineStyle(Color::yellow, 10.0f));
			renderDrawCircle(vo + Point{ 180, 230 }, 20, 32);

			{
				Point pts[] = { vo + Point{10,280}, vo + Point{40,260}, vo + Point{70,290}, vo + Point{100,250} };
				renderSetLineStyle(LineStyle(Color::green, 1.0f));
				renderDrawPolyLine(pts, 4, false);
				Point pts2[] = { vo + Point{120,280}, vo + Point{150,260}, vo + Point{180,290}, vo + Point{210,250} };
				renderSetLineStyle(LineStyle(Color::green, 5.0f));
				renderDrawPolyLine(pts2, 4, false);
				Point pts3[] = { vo + Point{230,280}, vo + Point{260,260}, vo + Point{290,290}, vo + Point{320,250} };
				renderSetLineStyle(LineStyle(Color::green, 10.0f));
				renderDrawPolyLine(pts3, 4, false);
			}

			{
				Point pts[] = { vo + Point{10,320}, vo + Point{40,300}, vo + Point{70,340} };
				renderSetLineStyle(LineStyle(Color::orange, 1.0f));
				renderDrawPolyLine(pts, 3, true);
				Point pts2[] = { vo + Point{90,320}, vo + Point{120,300}, vo + Point{150,340} };
				renderSetLineStyle(LineStyle(Color::orange, 5.0f));
				renderDrawPolyLine(pts2, 3, true);
				Point pts3[] = { vo + Point{170,320}, vo + Point{200,300}, vo + Point{230,340} };
				renderSetLineStyle(LineStyle(Color::orange, 10.0f));
				renderDrawPolyLine(pts3, 3, true);
			}

			space();
			label("Stippled lines (dashed, dotted, dash-dot, dash-dot-dot):");

			f32 stippleX = 360.0f;

			// Dashed lines (right column)
			renderSetLineStyle(LineStyle::dashed(Color::white, 1.0f, 10.0f, 5.0f));
			renderDrawLine(vo + Point{ stippleX, 20 }, vo + Point{ stippleX + 140, 20 });
			renderSetLineStyle(LineStyle::dashed(Color::white, 2.0f, 12.0f, 6.0f));
			renderDrawLine(vo + Point{ stippleX, 40 }, vo + Point{ stippleX + 140, 40 });
			renderSetLineStyle(LineStyle::dashed(Color::white, 3.0f, 15.0f, 7.0f));
			renderDrawLine(vo + Point{ stippleX, 60 }, vo + Point{ stippleX + 140, 60 });

			// Dotted lines
			renderSetLineStyle(LineStyle::dotted(Color::cyan, 1.0f, 3.0f, 3.0f));
			renderDrawLine(vo + Point{ stippleX, 90 }, vo + Point{ stippleX + 140, 90 });
			renderSetLineStyle(LineStyle::dotted(Color::cyan, 2.0f, 4.0f, 4.0f));
			renderDrawLine(vo + Point{ stippleX, 110 }, vo + Point{ stippleX + 140, 110 });
			renderSetLineStyle(LineStyle::dotted(Color::cyan, 3.0f, 5.0f, 5.0f));
			renderDrawLine(vo + Point{ stippleX, 130 }, vo + Point{ stippleX + 140, 130 });

			// Dash-dot lines
			renderSetLineStyle(LineStyle::dashDot(Color::yellow, 1.0f, 10.0f, 5.0f, 3.0f));
			renderDrawLine(vo + Point{ stippleX, 160 }, vo + Point{ stippleX + 140, 160 });
			renderSetLineStyle(LineStyle::dashDot(Color::yellow, 2.0f, 12.0f, 6.0f, 4.0f));
			renderDrawLine(vo + Point{ stippleX, 180 }, vo + Point{ stippleX + 140, 180 });
			renderSetLineStyle(LineStyle::dashDot(Color::yellow, 3.0f, 15.0f, 7.0f, 5.0f));
			renderDrawLine(vo + Point{ stippleX, 200 }, vo + Point{ stippleX + 140, 200 });

			// Dash-dot-dot lines
			renderSetLineStyle(LineStyle::dashDotDot(Color::orange, 1.0f, 10.0f, 5.0f, 3.0f));
			renderDrawLine(vo + Point{ stippleX, 230 }, vo + Point{ stippleX + 140, 230 });
			renderSetLineStyle(LineStyle::dashDotDot(Color::orange, 2.0f, 12.0f, 6.0f, 4.0f));
			renderDrawLine(vo + Point{ stippleX, 250 }, vo + Point{ stippleX + 140, 250 });
			renderSetLineStyle(LineStyle::dashDotDot(Color::orange, 3.0f, 15.0f, 7.0f, 5.0f));
			renderDrawLine(vo + Point{ stippleX, 270 }, vo + Point{ stippleX + 140, 270 });

			// Stippled rectangle and circle
			renderSetLineStyle(LineStyle::dashed(Color::green, 2.0f, 10.0f, 5.0f));
			renderDrawRectangle({ vo.x + stippleX, vo.y + 300, 120, 50 });
			renderSetLineStyle(LineStyle::dotted(Color::green, 2.0f, 4.0f, 4.0f));
			renderDrawRectangle({ vo.x + stippleX + 140, vo.y + 300, 120, 50 });
			renderSetLineStyle(LineStyle::dashDot(Color::green, 2.0f, 10.0f, 5.0f, 3.0f));
			renderDrawCircle(vo + Point{ stippleX + 60, 380 }, 30, 32);
			renderSetLineStyle(LineStyle::dashDotDot(Color::green, 2.0f, 10.0f, 5.0f, 3.0f));
			renderDrawCircle(vo + Point{ stippleX + 200, 380 }, 30, 32);

			{
				// 1px arrow: line shaft + solid head, used to show the spline tangents
				auto drawArrow = [&](const Point& from, const Point& to, const Color& color)
				{
					const f32 headLength = 6.0f;
					const f32 headWidth = 3.0f;
					Point dir = (to - from).getNormalized();
					Point perp = { -dir.y, dir.x };
					Point base = to - dir * headLength;

					renderSetLineStyle(LineStyle(color, 1.0f));
					renderDrawLine(from, to);

					renderSetColor(color);
					renderDrawSolidTriangle(to, base + perp * headWidth, base - perp * headWidth);
				};

				// wavy spline: control points alternate up/down, tangents lean outward so the humps bulge
				auto drawWaveSpline = [&](f32 startX, f32 lineWidth)
				{
					const int pointCount = 5;
					const f32 spacing = 25.0f;
					const f32 tangent = spacing * 2.5f;
					const f32 tangentY = spacing;
					SplineControlPoint wave[pointCount];

					for (int i = 0; i < pointCount; i++)
					{
						bool isTop = (i % 2) != 0;
						f32 vSign = isTop ? -1.0f : 1.0f;
						wave[i].center = vo + Point{ startX + i * spacing, isTop ? 385.0f : 420.0f };

						if (i > 0) wave[i].leftTangent = { -tangent, -vSign * tangentY };
						if (i < pointCount - 1) wave[i].rightTangent = { tangent, vSign * tangentY };
					}

					renderSetLineStyle(LineStyle(Color::magenta, lineWidth));
					renderDrawSpline(wave, pointCount, SplineType::Hermite, 5.0f);

					// show the tangents as arrows (left/right in different colors)
					for (int i = 0; i < pointCount; i++)
					{
						if (i > 0) drawArrow(wave[i].center, wave[i].center + wave[i].leftTangent, Color::cyan);
						if (i < pointCount - 1) drawArrow(wave[i].center, wave[i].center + wave[i].rightTangent, Color::yellow);
					}

					// mark the control points
					renderSetColor(Color::white);

					for (int i = 0; i < pointCount; i++)
					{
						const f32 pointRadius = 2.0f;
						renderDrawSolidRectangle(Rect{ wave[i].center.x - pointRadius, wave[i].center.y - pointRadius, pointRadius * 2.0f, pointRadius * 2.0f });
					}
				};

				drawWaveSpline(10.0f, 1.0f);
				drawWaveSpline(130.0f, 5.0f);
				drawWaveSpline(250.0f, 10.0f);
			}

			// solid circle and solid pies (sweep the angles over time)
			{
				demo.pieSweepAnim += dt * 1.5f;
				if (demo.pieSweepAnim > 2.0f * M_PI) demo.pieSweepAnim -= 2.0f * M_PI;
				forceRepaint();

				renderSetColor(Color::white);
				renderDrawSolidCircle(vo + Point{ 40, 490 }, 22.0f, 32);

				renderSetColor(Color::orange);
				renderDrawSolidPie(vo + Point{ 120, 490 }, 22.0f, 0.0f, 3.0f * M_PI / 4.0f, 32);

				renderSetColor(Color::cyan);
				renderDrawSolidPie(vo + Point{ 200, 490 }, 22.0f, -M_PI / 4.0f, demo.pieSweepAnim, 32);
			}

			// wire pies with widths 1, 5, 10
			renderSetLineStyle(LineStyle(Color::yellow, 1.0f));
			renderDrawPie(vo + Point{ 40, 560 }, 22.0f, 0.0f, 3.0f * M_PI / 2.0f, 32);
			renderSetLineStyle(LineStyle(Color::yellow, 5.0f));
			renderDrawPie(vo + Point{ 120, 560 }, 22.0f, -M_PI / 4.0f, 3.0f * M_PI / 4.0f, 32);
			renderSetLineStyle(LineStyle(Color::yellow, 10.0f));
			renderDrawPie(vo + Point{ 200, 560 }, 22.0f, M_PI / 6.0f, M_PI, 32);

			viewportEnd();

			expandableEnd();
		}
	}

	// ------------------------------------------------------------------
	// link
	// ------------------------------------------------------------------
	if (expandableBegin("Links", &demo.expandLink))
	{
		check("Disable##Link", &demo.disableLink);
		widgetPushDisabled(demo.disableLink);

		label("Basic links:");
		if (link("Click me - Open URL"))
		{
			demo.linkClickCount++;
		}

		space();
		if (link("Another link"))
		{
			demo.linkClickCount++;
		}

		space();
		char countBuf[64];
		snprintf(countBuf, sizeof(countBuf), "Link clicked %d time(s)", demo.linkClickCount);
		label(countBuf);

		space();
		label("Disabled link:");
		widgetSetNextDisabled();
		link("Cannot click this");
		widgetPopDisabled();

		space();
		label("Paragraph (rich text help style):");

		WidgetElementInfo labelBody;
		themeGetWidgetElementInfo(WidgetElementId::LabelBody, WidgetStateType::Normal, labelBody);
		// fontGetMetrics().height is already scaled with the theme, so normalize it here
		f32 imageHeight = labelBody.height > fontGetMetrics(labelBody.font).height / scaleGet()
			? labelBody.height
			: fontGetMetrics(labelBody.font).height / scaleGet();

		WidgetElementInfo msgBoxImg;
		themeGetWidgetElementInfo(WidgetElementId::MessageBoxImageInfo, WidgetStateType::Normal, msgBoxImg);
		ParagraphItem helpParagraph[] = {
			{ ParagraphItemType::Text, "Welcome to the Horus UI demo. " },
			{ ParagraphItemType::Link, "Visit the homepage" },
			{ ParagraphItemType::Text, " for more info or " },
			{ ParagraphItemType::Link, "read the documentation" },
			{ ParagraphItemType::Text, " to learn about every widget. You can " },
			{ ParagraphItemType::Button, "Apply" },
			{ ParagraphItemType::Text, " or " },
			{ ParagraphItemType::Button, "Reset" },
			{ ParagraphItemType::Text, " the settings at any time. " },
			{ ParagraphItemType::Image, "", msgBoxImg.image },
			{ ParagraphItemType::Text, " This icon highlights the helpful tips in this guide." },
		};

		paragraphDraw(helpParagraph, (u32)(sizeof(helpParagraph) / sizeof(helpParagraph[0])), imageHeight, demo.paragraphLinkClicks, demo.paragraphButtonClicks);

		char paraCountBuf[128];
		snprintf(paraCountBuf, sizeof(paraCountBuf), "Paragraph links clicked: %d, buttons clicked: %d", demo.paragraphLinkClicks, demo.paragraphButtonClicks);
		label(paraCountBuf);
		expandableEnd();
	}

	// ------------------------------------------------------------------
	// list
	// ------------------------------------------------------------------
	if (expandableBegin("List", &demo.expandList))
	{
		check("Disable##List", &demo.disableList);
		widgetPushDisabled(demo.disableList);

		static const char* listItems[] = { "Item A", "Item B", "Item C", "Item D", "Item E" };

		label("Single selection list:");
		list("##listSingle", demo.listSelected, ListSelectionMode::Single, listItems, 5, 120.0f);

		space();
		label("Multiple selection list:");
		static bool multiSel[5] = {};
		list("##listMulti", multiSel, ListSelectionMode::Multiple, listItems, 5, 120.0f);
		widgetPopDisabled();
		expandableEnd();
	}

	// ------------------------------------------------------------------
	// spinners
	// ------------------------------------------------------------------
	if (expandableBegin("Loading Spinners", &demo.expandSpinner))
	{
		label("Rendered at line height:");
		sameLine();
		spinner(SpinnerStyle::Arc);
		sameLine();
		spinner(SpinnerStyle::Dots);
		sameLine();
		spinner(SpinnerStyle::Bars);
		sameLine();
		spinner(SpinnerStyle::Pulse);

		space();
		label("Custom size and speed:");
		sameLine();
		spinner(SpinnerStyle::Arc, 32.0f, 1.5f);
		sameLine();
		spinner(SpinnerStyle::Dots, 32.0f, 1.5f);
		sameLine();
		spinner(SpinnerStyle::Bars, 32.0f, 1.5f);
		sameLine();
		spinner(SpinnerStyle::Pulse, 32.0f, 1.5f);

		space();
		label("Reverse speed:");
		sameLine();
		spinner(SpinnerStyle::Arc, 0.0f, -1.0f);
		sameLine();
		spinner(SpinnerStyle::Dots, 0.0f, -1.0f);

		expandableEnd();
	}

	// ------------------------------------------------------------------
	// lottie player
	// ------------------------------------------------------------------
	if (expandableBegin("Lottie Player", &demo.expandLottie))
	{
		check("Disable##Lottie", &demo.disableLottie);
		widgetPushDisabled(demo.disableLottie);

		if (!demo.lottieInitialized)
		{
			demo.lottieInitialized = true;
			demoLoadLottieExamples(demo);
		}
		else if (demo.lottieFolderTimeValid && !demo.lottieFolder.empty())
		{
			std::error_code ec;
			auto folderTime = std::filesystem::last_write_time(demo.lottieFolder, ec);

			if (!ec && folderTime != demo.lottieFolderTime)
				demoLoadLottieExamples(demo);
		}

		if (button("Reload##Lottie"))
			demoLoadLottieExamples(demo);

		if (!demo.lottieNames.empty())
		{
			std::vector<const char*> namePointers;

			namePointers.reserve(demo.lottieNames.size());

			for (const std::string& name : demo.lottieNames)
				namePointers.push_back(name.c_str());

			sameLine();
			dropdown("##lottieExample", demo.lottieSelected, namePointers.data(), (u32)namePointers.size());
			demo.lottieSelected = std::clamp(demo.lottieSelected, 0, (i32)demo.lottieAnimations.size() - 1);

			HLottieAnimation animation = demo.lottieAnimations[demo.lottieSelected];
			LottiePlayerState* state = &demo.lottieStates[demo.lottieSelected];

			sameLine();
			check("Play##Lottie", &state->playing);
			sameLine();
			check("Loop##Lottie", &state->loop);

			f32 duration = lottieAnimationGetDuration(animation);

			label("Speed:");
			sameLine();
			widgetSetNextWidth(120.0f);
			comboSliderFloatRanged(&state->speed, -3.0f, 3.0f, 0.01f, 0.1f, "%.2f", nullptr, "##lottieSpeed");

			if (duration > 0.0f)
			{
				label("Time:");
				sameLine();

				if (sliderFloat("##lottieTime", 0.0f, duration, state->time))
					state->playing = false;
			}

			char info[256];

			snprintf(info, sizeof(info), "%s: %.0f x %.0f, %.2f fps, %.2f s (%u frames)",
				demo.lottieNames[demo.lottieSelected].c_str(),
				lottieAnimationGetWidth(animation),
				lottieAnimationGetHeight(animation),
				lottieAnimationGetFrameRate(animation),
				duration,
				(u32)lottieAnimationGetTotalFrames(animation));
			label(info);

			if (lottiePlayer("##lottiePlayer", animation, state, 320.0f))
				state->playing = !state->playing;

			label("Click the animation to pause or resume playback.");
			label("Lottie support is limited: unsupported features such as text, images, masks, effects, blend modes, merge paths and expressions are skipped.");
		}
		else
		{
			label("No .json Lottie animations found. Add files to examples/lottie and click Reload.");
		}

		widgetPopDisabled();
		expandableEnd();
	}

	// ------------------------------------------------------------------
	// markdown
	// ------------------------------------------------------------------
	if (expandableBegin("Markdown", &demo.expandMarkdown))
	{
		check("Disable##Markdown", &demo.disableMarkdown);
		widgetPushDisabled(demo.disableMarkdown);

		label("Drag to select, Ctrl+C copies the text, Ctrl+Shift+C the markdown source, Ctrl+F opens find, right click for the menu, hover a link for its URL and a code block for its copy button:");

		static const char* markdownSample = R"MD(# Markdown rendering

A single widget lays out the whole document, so a selection can start in a **heading**, continue through an *italic* sentence, an `inline_code()` call and a [link](https://example.com), and end inside a code block. Hover the [link](https://horusui.dev) to see its URL in a tooltip.

## Features

- headings, paragraphs and word wrap
- **bold**, *italic*, `inline code` and [links](https://example.com)
- lists, ordered lists and quotes
- fenced code blocks and indented code blocks
- task lists:

- [x] selectable text
- [x] find and context menu
- [ ] whatever comes next

1. First ordered item
2. Second ordered item with a [link](https://horusui.dev)

> A blockquote, rendered with a bar on the left side.
> The quote keeps flowing on a second source line.

### Code

```cpp
// selection and copy work across code as well, the copy button shows on hover
static void greet(const char* name)
{
	printf("Hello, %s\n", name);
}
```

    // indented code blocks work too
    // four leading spaces, no fences needed
    int indented = 42;

### Table

| Language | Status | Notes |
| :--- | :---: | ---: |
| C++ | stable | compiled |
| Rust | stable | compiled |
| Lua | stable | scripted, and this cell is long enough to wrap on narrower layouts |

---

Long paragraphs wrap on the available width, and every wrapped line stays part of the same selectable text flow, so copying does not insert hard line breaks in the middle of a sentence.
)MD";

		if (!demo.markdownSampleLoaded)
		{
			demo.markdownText = markdownSample;
			demo.markdownSampleLoaded = true;
		}

		if (button("Load .md File...##mdLoadFile"))
		{
			char selectedPath[1024] = { 0 };

			if (openFileDialog("md;markdown", nullptr, selectedPath, sizeof(selectedPath)))
			{
				HFile file = HUI_SERVICES.open ? HUI_SERVICES.open(selectedPath, "rb") : nullptr;

				if (file)
				{
					size_t fileSize = 0;

					// tell() reports the current position, seek to the end first to
					// get the file size and then rewind before reading
					if (HUI_SERVICES.seek && HUI_SERVICES.tell
						&& HUI_SERVICES.seek(file, FileSeekMode::End, 0))
					{
						fileSize = HUI_SERVICES.tell(file);
						HUI_SERVICES.seek(file, FileSeekMode::Set, 0);
					}
					else if (HUI_SERVICES.tell)
					{
						fileSize = HUI_SERVICES.tell(file);
					}

					std::string content;
					content.resize(fileSize);

					if (fileSize > 0 && HUI_SERVICES.read)
						content.resize(HUI_SERVICES.read(file, &content[0], fileSize));

					if (HUI_SERVICES.close)
						HUI_SERVICES.close(file);

					demo.markdownText = content;
					demo.markdownFilePath = selectedPath;
					demo.markdownClickedLink.clear();
					demo.markdownScrollPos = { 0, 0 };
				}
			}
		}

		sameLine();

		if (button("Sample##mdLoadSample"))
		{
			demo.markdownText = markdownSample;
			demo.markdownFilePath.clear();
			demo.markdownClickedLink.clear();
			demo.markdownScrollPos = { 0, 0 };
		}

		if (demo.markdownFilePath.empty())
			label("Source: built in sample");
		else
		{
			std::string sourceLabel = "Source: " + demo.markdownFilePath;
			label(sourceLabel.c_str());
		}

		const char* clickedLink = nullptr;

		demo.markdownScrollPos = markdownView("##markdownDemo", demo.markdownText.c_str(), 260, demo.markdownScrollPos, MarkdownFlags::Selectable, &clickedLink);

		if (clickedLink)
			demo.markdownClickedLink = clickedLink;

		if (!demo.markdownClickedLink.empty())
		{
			std::string clicked = "Link clicked: " + demo.markdownClickedLink;
			label(clicked.c_str());
		}
		else
		{
			label("No link clicked yet.");
		}

		widgetPopDisabled();
		expandableEnd();
	}

	// ------------------------------------------------------------------
	// menus
	// ------------------------------------------------------------------
	if (expandableBegin("Menus", &demo.expandMenus))
	{
		check("Disable##Menus", &demo.disableMenus);
		widgetPushDisabled(demo.disableMenus);

		label("Menu Bar (Nested below):");
		if (menuBarBegin())
		{
			if (menuBegin("File"))
			{
				if (menuItem("New", "Ctrl+N")) {}
				if (menuItem("Open", "Ctrl+O")) {}
				widgetPushDisabled(true);
				if (menuItem("Save", "Ctrl+S")) {}
				widgetPopDisabled();
				menuSeparator();
				if (menuItem("Exit", "Alt+F4")) {}
				menuEnd();
			}
			if (menuBegin("Edit"))
			{
				if (menuItem("Cut", "Ctrl+X")) {}
				if (menuItem("Copy", "Ctrl+C")) {}
				if (menuItem("Paste", "Ctrl+V")) {}
				menuEnd();
			}
			menuBarEnd();
		}

		space();
		label("Context Menu (Right click the label below):");
		label("Right click me!");
		if (contextMenuBegin())
		{
			if (menuItem("Action 1")) {}
			if (menuItem("Action 2")) {}
			menuSeparator();
			if (menuBegin("Sub Menu"))
			{
				if (menuItem("Sub Action 1")) {}
				menuEnd();
			}
			contextMenuEnd();
		}
		widgetPopDisabled();
		expandableEnd();
	}

	// ------------------------------------------------------------------
	// message box
	// ------------------------------------------------------------------
	if (expandableBegin("Message Box", &demo.expandMessageBox))
	{
		check("Disable##MessageBox", &demo.disableMessageBox);
		widgetPushDisabled(demo.disableMessageBox);

		static const char* messageBoxButtonsItems[] = { "Ok", "Ok / Cancel", "Yes / No", "Yes / No / Cancel", "Retry / Abort" };
		static const MessageBoxButtons messageBoxButtonsValues[] = {
			MessageBoxButtons::Ok,
			MessageBoxButtons::OkCancel,
			MessageBoxButtons::YesNo,
			MessageBoxButtons::YesNoCancel,
			(MessageBoxButtons)((u32)MessageBoxButtons::Retry | (u32)MessageBoxButtons::Abort)
		};
		static const char* messageBoxImageItems[] = { "Info", "Warning", "Error", "Question" };
		static const MessageBoxImage messageBoxImages[] = { MessageBoxImage::Info, MessageBoxImage::Warning, MessageBoxImage::Error, MessageBoxImage::Question };

		label("A message box with configurable buttons and image:");
		dropdown("##messageBoxButtons", demo.messageBoxButtonsIndex, messageBoxButtonsItems, 5);
		sameLine();
		dropdown("##messageBoxImage", demo.messageBoxImageIndex, messageBoxImageItems, 4);

		if (button("Show Message Box"))
		{
			demo.messageBoxOpen = true;
			demo.messageBoxResult = MessageBoxButtons::None;
			forceRepaint();
		}

		// the message box is immediate mode, it must be called every frame while open
		if (demo.messageBoxOpen)
		{
			MessageBoxButtons result = messageBox(
				"Message Box Demo",
				"**Message box** body is a `markdown` widget.\n\nIt supports **bold**, _italic_, `code`, lists and more.",
				messageBoxButtonsValues[demo.messageBoxButtonsIndex],
				messageBoxImages[demo.messageBoxImageIndex]);

			if (result != MessageBoxButtons::None)
			{
				demo.messageBoxResult = result;
				demo.messageBoxOpen = false;
				forceRepaint();
			}
		}

		const char* resultName = "None";

		switch (demo.messageBoxResult)
		{
		case MessageBoxButtons::Ok: resultName = "Ok"; break;
		case MessageBoxButtons::Cancel: resultName = "Cancel"; break;
		case MessageBoxButtons::Yes: resultName = "Yes"; break;
		case MessageBoxButtons::No: resultName = "No"; break;
		case MessageBoxButtons::Retry: resultName = "Retry"; break;
		case MessageBoxButtons::Abort: resultName = "Abort"; break;
		default: break;
		}

		if (has(demo.messageBoxResult, MessageBoxButtons::ClosedByEscape))
			resultName = "Closed by Escape";

		char resultText[128];
		snprintf(resultText, sizeof(resultText), "Last result: %s", resultName);
		label(resultText);

		widgetPopDisabled();
		expandableEnd();
	}

	// ------------------------------------------------------------------
	// multiline Text Input
	// ------------------------------------------------------------------
	if (expandableBegin("Multiline Text Input", &demo.expandMultiline))
	{
		check("Disable##MultilineTextInput", &demo.disableMultiline);
		widgetPushDisabled(demo.disableMultiline);

		// Lua syntax highlighting
		static const Color luaKeywordColor = Color::fromU8(86, 156, 214);
		static const Color luaStringColor = Color::fromU8(206, 145, 120);
		static const Color luaCommentColor = Color::fromU8(106, 153, 85);

		static const KeywordInfo luaKeywords[] = {
			{ "and", luaKeywordColor },
			{ "break", luaKeywordColor },
			{ "do", luaKeywordColor },
			{ "else", luaKeywordColor },
			{ "elseif", luaKeywordColor },
			{ "end", luaKeywordColor },
			{ "false", luaKeywordColor },
			{ "for", luaKeywordColor },
			{ "function", luaKeywordColor },
			{ "goto", luaKeywordColor },
			{ "if", luaKeywordColor },
			{ "in", luaKeywordColor },
			{ "local", luaKeywordColor },
			{ "nil", luaKeywordColor },
			{ "not", luaKeywordColor },
			{ "or", luaKeywordColor },
			{ "repeat", luaKeywordColor },
			{ "return", luaKeywordColor },
			{ "then", luaKeywordColor },
			{ "true", luaKeywordColor },
			{ "until", luaKeywordColor },
			{ "while", luaKeywordColor },
		};

		static const RangeHighlight luaRangeHighlights[] = {
			{ "\"", "\"", luaStringColor, "\\" },
			{ "'", "'", luaStringColor, "\\" },
			{ "--", "", luaCommentColor },
		};

		static const u32 luaKeywordCount = sizeof(luaKeywords) / sizeof(luaKeywords[0]);
		static const u32 luaRangeHighlightCount = sizeof(luaRangeHighlights) / sizeof(luaRangeHighlights[0]);

		label("Basic (10 visible lines):");
		textInputMultiline("##mtiBasic", demo.multiText, sizeof(demo.multiText), 10, MultilineTextInputFlags::None, luaKeywords, luaKeywordCount, luaRangeHighlights, luaRangeHighlightCount);

		space();
		label("With line numbers:");
		textInputMultiline("##mtiLineNums", demo.multiText, sizeof(demo.multiText), 8, MultilineTextInputFlags::LineNumbers, luaKeywords, luaKeywordCount, luaRangeHighlights, luaRangeHighlightCount);

		space();
		label("With word wrap:");
		textInputMultiline("##mtiWordWrap", demo.multiText, sizeof(demo.multiText), 6, MultilineTextInputFlags::WordWrap, luaKeywords, luaKeywordCount, luaRangeHighlights, luaRangeHighlightCount);

		space();
		label("Lua syntax + line numbers + highlight current line:");
		textInputMultiline("##mtiHighlight", demo.multiText, sizeof(demo.multiText), 8,
			MultilineTextInputFlags::LineNumbers | MultilineTextInputFlags::HighlightCurrentLine,
			luaKeywords, luaKeywordCount, luaRangeHighlights, luaRangeHighlightCount);
		widgetPopDisabled();
		expandableEnd();
	}

	// ------------------------------------------------------------------
	// object Reference
	// ------------------------------------------------------------------
	if (expandableBegin("Object Reference Editor", &demo.expandObjectRef))
	{
		enum MyTypeIds
		{
			MyTypeId1,
			MyTypeId2,
			MyTypeId3
		};

		check("Disable##ObjectRef", &demo.disableObjectRef);
		widgetPushDisabled(demo.disableObjectRef);


		std::string v1;
		std::string v2;
		std::string v3;
		std::string vEmpty;

		if (demo.objectRefValue1)
		{
			v1 = *(std::string*)demo.objectRefValue1;
		}

		if (demo.objectRefValue2)
		{
			v2 = *(std::string*)demo.objectRefValue2;
		}

		if (demo.objectRefValue3)
		{
			v3 = *(std::string*)demo.objectRefValue3;
		}

		if (demo.objectRefEmpty)
		{
			vEmpty = *(std::string*)demo.objectRefEmpty;
		}

		label("Without custom button images:");
		{
			static std::string refVal2a = "Mesh01";
			static std::string refVal2b = "Mesh02";
			static std::string refVal2c = "ArchVizModel";
			const char* refNames2[] = { "Mesh01", "Mesh02", "ArchVizModel" };
			void* refVals2[] = { &refVal2a, &refVal2b, &refVal2c };
			objectRefEditor("##demoObjRefNoIcons", 0, 0, 0, "MyObjectType2", v2.c_str(), MyTypeId2, &demo.objectRefValue2, &demo.objectRefModified2, 3, refNames2, refVals2);
		}
		space();

		{
			label("With indeterminate text (no object assigned yet):");
			static std::string refValP1 = "Mesh01";
			static std::string refValP2 = "Mesh02";
			static std::string refValP3 = "ArchVizModel";
			const char* refNamesP[] = { "Mesh01", "Mesh02", "ArchVizModel" };
			void* refValsP[] = { &refValP1, &refValP2, &refValP3 };
			objectRefEditor("##demoObjRefPlaceholder", 0, 0, 0, "MyObjectType2", vEmpty.c_str(), MyTypeId2, &demo.objectRefEmpty, &demo.objectRefEmptyModified, 3, refNamesP, refValsP, 0, "Indeterminate");
		}
		space();

		{
			label("With icon:");
			HImage icon = themeGetImage(themeGet(), "../themes/default/sign-info.png");
			objectRefEditor("##demoObjRefWithIcon", 0, 0, icon ? icon : themeGetImage(themeGet(), "flat/target"), "MyObjectType3", v3.c_str(), MyTypeId3, &demo.objectRefValue3, &demo.objectRefModified3);
		}
		space();

		{
			label("With icon (custom size 44):");
			HImage icon = themeGetImage(themeGet(), "../themes/default/sign-info.png");
			objectRefEditor("##demoObjRefWithIconSize", 0, 0, icon ? icon : themeGetImage(themeGet(), "flat/target"), "MyObjectType3", v3.c_str(), MyTypeId3, &demo.objectRefValue3, &demo.objectRefModified3, 0, nullptr, nullptr, 44);
		}
		space();

		label("Object reference editor (with custom button images):");
		objectRefEditor("##demoObjRef", themeGetImage(themeGet(), "__WHITEIMAGE__"), themeGetImage(themeGet(), "__WHITEIMAGE__"), 0, "MyObjectType1", v1.c_str(), MyTypeId1, &demo.objectRefValue1, &demo.objectRefModified1);

		label("Drag source (drag button into the proper editor):");
		{
			static std::string dragSampleObject1 = "ShinyMetalA";
			button("MyObjectType1##dragSrc");
			if (dragDropWantsTo())
			{
				dragDropBegin(MyTypeId1, &dragSampleObject1);
			}
			static std::string dragSampleObject2 = "Mesh01";
			button("MyObjectType2##dragSrc");
			if (dragDropWantsTo())
			{
				dragDropBegin(MyTypeId2, &dragSampleObject2);
			}
			static std::string dragSampleObject3 = "SkyShader";
			button("MyObjectType3##dragSrc");
			if (dragDropWantsTo())
			{
				dragDropBegin(MyTypeId3, &dragSampleObject3);
			}
		}
		widgetPopDisabled();
		expandableEnd();
	}

// ------------------------------------------------------------------
// overlay toolbars
// ------------------------------------------------------------------
if (expandableBegin("Overlay Toolbars", &demo.expandOverlayToolbar))
{
	labelMultiline("Dockable toolbars nested in the custom viewport below. Drag a toolbar by its grip or empty area to move or dock it. Toolbars docked on the same edge share the strip, laid out inline. A bar hint shows where you can drop it: toolbars dropped on the near side of a strip anchor to its start corner, toolbars dropped on the far side anchor to its end corner, and the insertion point is resolved within that side cluster.", HAlignType::Left);
	check("Show Main Toolbar", &demo.showMainToolbar);
	check("Show Tools Toolbar", &demo.showToolsToolbar);
	check("Show Floating Toolbar", &demo.showFloatingToolbar);
	if (check("Collapse Main Toolbar", &demo.collapseMainToolbar))
		demo.collapseMainToolbarDirty = true;

	space();
	label("Floating toolbar options:");
	static f32 floatingGridSize = 20.0f;
	static bool floatingCustomSizeEnabled = false;
	static Point floatingCustomSize = { 250, 180 };
	static bool snapAllToolbars = false;

	check("Custom Size", &floatingCustomSizeEnabled);
	if (floatingCustomSizeEnabled)
	{
		sliderFloat("Custom Width", 100.0f, 500.0f, floatingCustomSize.x, false, 1.0f);
		sameLine();
		sliderFloat("Custom Height", 100.0f, 500.0f, floatingCustomSize.y, false, 1.0f);
	}
	check("Snap To Grid", &snapAllToolbars);

	if (snapAllToolbars)
	{
		label("Grid Size:");
		comboSliderFloatRanged(&floatingGridSize, 5.0f, 100.0f, 0.1f, 1.0f, "%.0f");
	}

	space();
	label("Dock the main toolbar:");
		if (button("Top")) demo.mainToolbarDockZone = OverlayDockZone::TopToolbar;
		sameLine();
		if (button("Bottom")) demo.mainToolbarDockZone = OverlayDockZone::BottomToolbar;
		sameLine();
		if (button("Left##MainToolbar")) demo.mainToolbarDockZone = OverlayDockZone::LeftToolbar;
		sameLine();
		if (button("Right##MainToolbar")) demo.mainToolbarDockZone = OverlayDockZone::RightToolbar;
		sameLine();
		if (button("Float")) demo.mainToolbarDockZone = OverlayDockZone::Floating;

		space();
		if (button("Reset Toolbars"))
		{
			demo.mainToolbarDockZone = OverlayDockZone::TopToolbar;
			demo.toolsToolbarDockZone = OverlayDockZone::LeftToolbar;
			demo.floatingToolbarDockZone = OverlayDockZone::Floating;
			demo.floatingToolbarPos = { 320, 120 };
			demo.showMainToolbar = true;
			demo.showToolsToolbar = true;
			demo.showFloatingToolbar = true;
			demo.collapseMainToolbar = false;
			demo.collapseMainToolbarDirty = true;
			demo.splineEditor.points.clear();
			demo.splineEditor.selected = -1;
			demo.splineEditor.hover = -1;
			demo.splineEditor.dragType = DemoState::SplineEditState::DragType::None;
			demo.toolbarGridPan = Point{};
			demo.toolbarGridZoom = 1.0f;
		}
		if (button("Reset Spline"))
		{
			demo.splineEditor.points.clear();
			demo.splineEditor.selected = -1;
			demo.splineEditor.hover = -1;
			demo.splineEditor.dragType = DemoState::SplineEditState::DragType::None;
		}

		{
			static const char* splineTypes[] = { "Hermite", "Cubic Bezier", "Quadratic Bezier", "Catmull-Rom", "Natural", "Linear", "Basis" };
			label("Spline Type");
			dropdown("##splineType", demo.splineEditor.curveType, splineTypes, 7, 7);
		}

		check("Closed", &demo.splineEditor.closed);

		space();
		char toolbarCountBuf[64];
		snprintf(toolbarCountBuf, sizeof(toolbarCountBuf), "Toolbar buttons clicked %d time(s)", demo.toolbarClickCount);
		label(toolbarCountBuf);

		// spline editor help
		label("Spline editor: drag a node to move it, drag a handle to bend the curve, Alt breaks handle symmetry");
		label("Drag a curve segment to bulge it (it highlights orange), double-click the curve or empty space to create a node");
		label("Double-click a node to remove it, right-click a node for its menu, Delete removes the selection");
		label("Pan with Alt + drag, zoom with Alt + wheel");

		// the toolbars are nested inside a fixed 800px custom viewport, the
		// viewport is disabled so it does not steal the toolbar clicks
		widgetSetNextDisabled();
		Rect toolbarViewport = viewportBegin("##demoOverlayToolbarViewport", 800);
		Point vpOrigin = toolbarViewport.topLeft();

		renderSetFillStyle(Color::fromU8(42, 42, 42, 255));
		renderDrawSolidRectangle(toolbarViewport);

		// faint gray grid so the toolbar placement over the viewport can be
		// seen; pan it with Alt + drag, and zoom with Alt + wheel
		Point gridMouse = mouseGetPosition() - vpOrigin;

		// track the Alt state (used for zooming and the spline tangent symmetry break)
		if (inputEventGet().type == InputEvent::Type::Key
			&& (inputEventGet().key.code == KeyCode::LAlt || inputEventGet().key.code == KeyCode::RAlt))
		{
			demo.toolbarGridAltDown = inputEventGet().key.down;
		}
		else if (inputEventGet().type == InputEvent::Type::MouseMove
			|| inputEventGet().type == InputEvent::Type::MouseDown
			|| inputEventGet().type == InputEvent::Type::MouseUp
			|| inputEventGet().type == InputEvent::Type::MouseWheel)
		{
			demo.toolbarGridAltDown = has(inputEventGet().mouse.modifiers, KeyModifiers::Alt);
		}

		auto& gridService = contextGetSettings().services;
		bool const panLeftDown = gridService.isMouseButtonDownNow && gridService.isMouseButtonDownNow(MouseButton::Left);

		if (!panLeftDown || !demo.toolbarGridAltDown
			|| demo.splineEditor.dragType != DemoState::SplineEditState::DragType::None
			|| demo.splineEditor.contextMenuPoint >= 0)
		{
			demo.toolbarGridPanning = false;
		}
		else if (demo.toolbarGridPanning)
		{
			demo.toolbarGridPan = demo.toolbarGridPanStartValue + (gridMouse - demo.toolbarGridPanStartMouse);
			forceRepaint();
			inputEventCancel();
		}
		else if (inputEventGet().type == InputEvent::Type::MouseMove && demo.toolbarGridAltDown
			&& toolbarViewport.contains(mouseGetPosition()) && !overlayToolbarContainsPoint(gridMouse))
		{
			// start panning only once the mouse actually moves, so a plain click
			// can still deselect or create points in the spline editor
			demo.toolbarGridPanning = true;
			demo.toolbarGridPanStartMouse = gridMouse;
			demo.toolbarGridPanStartValue = demo.toolbarGridPan;
			inputEventCancel();
		}

		if (inputEventGet().type == InputEvent::Type::MouseWheel && toolbarViewport.contains(mouseGetPosition())
			&& demo.toolbarGridAltDown)
		{
			float zoomStep = 0.1f * inputEventGet().mouse.wheel.y;
			float newZoom = demo.toolbarGridZoom * (1.0f + zoomStep);
			if (newZoom < 0.125f) newZoom = 0.125f;
			if (newZoom > 8.0f) newZoom = 8.0f;

			// keep the grid point under the cursor fixed while zooming
			Point world = (gridMouse - demo.toolbarGridPan) / demo.toolbarGridZoom;
			demo.toolbarGridPan = gridMouse - world * newZoom;
			demo.toolbarGridZoom = newZoom;

			forceRepaint();
			inputEventCancel();
		}

		f32 gridSpacing = 64.0f * demo.toolbarGridZoom;
		renderSetLineStyle(LineStyle(Color::fromU8(150, 155, 165, 24), 1.0f));

		for (f32 gx = fmodf(demo.toolbarGridPan.x, gridSpacing); gx <= toolbarViewport.width; gx += gridSpacing)
			if (gx >= 0) renderDrawLine(vpOrigin + Point{ gx, 0 }, vpOrigin + Point{ gx, toolbarViewport.height });

		for (f32 gy = fmodf(demo.toolbarGridPan.y, gridSpacing); gy <= toolbarViewport.height; gy += gridSpacing)
			if (gy >= 0) renderDrawLine(vpOrigin + Point{ 0, gy }, vpOrigin + Point{ toolbarViewport.width, gy });

		// world/screen coordinate helpers for the canvas
		auto worldToScreen = [&](const Point& world) -> Point {
			return world * demo.toolbarGridZoom + demo.toolbarGridPan + vpOrigin;
		};
		auto screenToWorld = [&](const Point& screen) -> Point {
			return (screen - vpOrigin - demo.toolbarGridPan) / demo.toolbarGridZoom;
		};

		// origin marker
		Point origin = worldToScreen({ 0, 0 });
		renderSetLineStyle(LineStyle(Color::fromU8(255, 255, 255, 200), 1.0f));
		renderDrawLine({ origin.x - 10, origin.y }, { origin.x + 10, origin.y });
		renderDrawLine({ origin.x, origin.y - 10 }, { origin.x, origin.y + 10 });

		// spline editor
		{
			auto& se = demo.splineEditor;
			const f32 grabRadius = 8.0f / demo.toolbarGridZoom;
			const f32 tangentGrabRadius = 6.0f / demo.toolbarGridZoom;
			Point mouseWorld = screenToWorld(mouseGetPosition());

			// quadratic segments expose a single control point instead of the
			// two node tangents, so the handle can be dragged 1:1
			SplineType curveType = (SplineType)se.curveType;
			const bool quadMode = curveType == SplineType::QuadraticBezier;
			const bool tangentsUsed = curveType == SplineType::Hermite
				|| curveType == SplineType::CubicBezier;

			// number of quadratic segments, wrapping when the curve is closed
			i32 const pointCount = (i32)se.points.size();
			i32 const segCount = se.closed ? pointCount : pointCount - 1;

			auto quadControl = [&](i32 seg) -> Point
			{
				i32 const next = (seg + 1) % pointCount;
				return splineQuadraticControl(se.points[seg], se.points[next]);
			};

			// draw helper arrow function
			auto drawArrow = [&](const Point& from, const Point& to, const Color& color)
			{
				const f32 headLength = 6.0f / demo.toolbarGridZoom;
				const f32 headWidth = 3.0f / demo.toolbarGridZoom;
				Point dir = (to - from).getNormalized();
				Point perp = { -dir.y, dir.x };
				Point base = to - dir * headLength;

				renderSetLineStyle(LineStyle(color, 1.0f));
				renderDrawLine(worldToScreen(from), worldToScreen(to));

				renderSetColor(color);
				Point ts = worldToScreen(to);
				Point bs = worldToScreen(base);
				Point ps1 = worldToScreen(base + perp * headWidth);
				Point ps2 = worldToScreen(base - perp * headWidth);
				renderDrawSolidTriangle(ts, ps1, ps2);
			};

			// hover detection, tangents first to match the click grab priority
			se.hover = -1;
			se.hoverType = DemoState::SplineEditState::DragType::None;
			if (quadMode && pointCount >= 2)
			{
				for (i32 s = 0; s < segCount; s++)
				{
					if ((quadControl(s) - mouseWorld).getLength() < tangentGrabRadius * 2.0f)
					{
						se.hover = s;
						se.hoverType = DemoState::SplineEditState::DragType::ControlPoint;
						break;
					}
				}
			}

			if (se.hoverType != DemoState::SplineEditState::DragType::ControlPoint)
			{
				for (size_t i = 0; i < se.points.size(); i++)
				{
					if (tangentsUsed && (se.points[i].center + se.points[i].rightTangent - mouseWorld).getLength() < tangentGrabRadius * 2.0f)
					{
						se.hover = (int)i;
						se.hoverType = DemoState::SplineEditState::DragType::RightTangent;
					}
					else if (tangentsUsed && (se.points[i].center + se.points[i].leftTangent - mouseWorld).getLength() < tangentGrabRadius * 2.0f)
					{
						se.hover = (int)i;
						se.hoverType = DemoState::SplineEditState::DragType::LeftTangent;
					}
					else if ((se.points[i].center - mouseWorld).getLength() < grabRadius * 1.5f)
					{
						se.hover = (int)i;
						se.hoverType = DemoState::SplineEditState::DragType::Center;
					}
				}
			}

			// hover curve segment
			if (se.hoverType == DemoState::SplineEditState::DragType::None && pointCount >= 2)
			{
				Point closestPoint;
				i32 nearestSegment = splineClosestSegment(se.points.data(), (u32)se.points.size(), (SplineType)se.curveType, mouseWorld, &closestPoint, se.closed);
				f32 curveGrabDist = grabRadius * 2.0f;
				if (nearestSegment >= 0 && (mouseWorld - closestPoint).getLength() < curveGrabDist)
				{
					se.hover = nearestSegment;
					// quadratic segments bulge through their control point, so
					// hovering the curve highlights that handle instead
					se.hoverType = quadMode
						? DemoState::SplineEditState::DragType::ControlPoint
						: DemoState::SplineEditState::DragType::Segment;
				}
			}

			// input handling
			if (toolbarViewport.contains(mouseGetPosition()) && !overlayToolbarContainsPoint(gridMouse))
			{
				if (inputEventGet().type == InputEvent::Type::MouseUp && inputEventGet().mouse.button == MouseButton::Right)
				{
					i32 hit = -1;

					for (size_t i = 0; i < se.points.size(); i++)
					{
						bool onNode = (se.points[i].center - mouseWorld).getLength() < grabRadius * 1.5f;
						bool onTangent = tangentsUsed
							&& ((se.points[i].center + se.points[i].rightTangent - mouseWorld).getLength() < tangentGrabRadius * 2.0f
							|| (se.points[i].center + se.points[i].leftTangent - mouseWorld).getLength() < tangentGrabRadius * 2.0f);

						if (onNode || onTangent)
						{
							hit = (i32)i;
							break;
						}
					}

					if (hit >= 0)
					{
						se.selected = hit;
						se.contextMenuPoint = hit;
						se.contextMenuPos = mouseGetPosition();
						inputEventCancel();
					}
					else if (se.contextMenuPoint >= 0)
					{
						// right-click on nothing cancels the menu
						se.contextMenuDismiss = true;
					}
				}

				if (inputEventGet().type == InputEvent::Type::MouseDown && inputEventGet().mouse.button == MouseButton::Left
					&& se.contextMenuPoint < 0)
				{
					if (se.dragType == DemoState::SplineEditState::DragType::None)
					{
						bool handled = false;

						// quadratic control points take grab priority over the nodes
						if (quadMode && pointCount >= 2)
						{
							for (i32 s = 0; s < segCount && !handled; s++)
							{
								if ((quadControl(s) - mouseWorld).getLength() < tangentGrabRadius * 2.0f)
								{
									se.selected = s;
									se.controlSegment = s;
									se.dragType = DemoState::SplineEditState::DragType::ControlPoint;
									se.dragStartMouse = mouseWorld;
									se.dragStartControl = quadControl(s);
									handled = true;
									inputEventCancel();
								}
							}
						}

						if (!handled && inputEventGet().mouse.clickCount >= 2)
						{
							// double-click on a node or its tangent removes the control point
							for (size_t i = 0; i < se.points.size() && !handled; i++)
							{
								bool onNode = (se.points[i].center - mouseWorld).getLength() < grabRadius * 1.5f;
								bool onTangent = tangentsUsed
									&& ((se.points[i].center + se.points[i].rightTangent - mouseWorld).getLength() < tangentGrabRadius * 2.0f
									|| (se.points[i].center + se.points[i].leftTangent - mouseWorld).getLength() < tangentGrabRadius * 2.0f);

								if (onNode || onTangent)
								{
									se.points.erase(se.points.begin() + i);
									se.selected = -1;
									handled = true;
									inputEventCancel();
								}
							}

							if (!handled)
							{
								// double-click on the spline splits it with a new control point,
								// or appends one when too far from every segment
								SplineControlPoint np;
								np.center = mouseWorld;
								np.leftTangent = Point{ -40.0f, 0.0f };
								np.rightTangent = Point{ 40.0f, 0.0f };
								np.isLine = false;
								np.type = SplineControlPoint::NodeType::Symmetrical;

								// hit-test the actual curve so bulging segments (Catmull-Rom,
								// Natural) are split where the user clicked
								Point closestPoint;
								i32 insertAfter = splineClosestSegment(se.points.data(), (u32)se.points.size(), (SplineType)se.curveType, mouseWorld, &closestPoint, se.closed);
								f32 bestDist = grabRadius * 2.5f;

								if (insertAfter >= 0 && (mouseWorld - closestPoint).getLength() < bestDist)
								{
									np.center = closestPoint;

									size_t const nextIndex = ((size_t)insertAfter + 1) % se.points.size();
									Point ab = se.points[nextIndex].center - se.points[insertAfter].center;
									f32 len = ab.getLength();

									if (len > 1e-4f)
									{
										Point dir = ab / len;
										np.leftTangent = dir * (-len * 0.3f);
										np.rightTangent = dir * (len * 0.3f);
									}

									se.points.insert(se.points.begin() + insertAfter + 1, np);
									se.selected = insertAfter + 1;
								}
								else
								{
									se.points.push_back(np);
									se.selected = (int)se.points.size() - 1;
								}

								se.dragType = DemoState::SplineEditState::DragType::Center;
								se.dragStartMouse = mouseWorld;
								se.dragStartCenter = np.center;
								se.dragStartLeft = np.leftTangent;
								se.dragStartRight = np.rightTangent;
								handled = true;
								inputEventCancel();
							}
						}

						// check tangents first (easier to grab)
						for (size_t i = 0; tangentsUsed && i < se.points.size() && !handled; i++)
						{
							if ((se.points[i].center + se.points[i].rightTangent - mouseWorld).getLength() < tangentGrabRadius * 2.0f)
							{
								se.selected = (int)i;
								se.dragType = DemoState::SplineEditState::DragType::RightTangent;
								se.dragStartMouse = mouseWorld;
								se.dragStartCenter = se.points[i].center;
								se.dragStartLeft = se.points[i].leftTangent;
								se.dragStartRight = se.points[i].rightTangent;
								handled = true;
								inputEventCancel();
							}
							else if ((se.points[i].center + se.points[i].leftTangent - mouseWorld).getLength() < tangentGrabRadius * 2.0f)
							{
								se.selected = (int)i;
								se.dragType = DemoState::SplineEditState::DragType::LeftTangent;
								se.dragStartMouse = mouseWorld;
								se.dragStartCenter = se.points[i].center;
								se.dragStartLeft = se.points[i].leftTangent;
								se.dragStartRight = se.points[i].rightTangent;
								handled = true;
								inputEventCancel();
							}
						}
						if (!handled)
						{
							for (size_t i = 0; i < se.points.size() && !handled; i++)
							{
								if ((se.points[i].center - mouseWorld).getLength() < grabRadius * 1.5f)
								{
									se.selected = (int)i;
									se.dragType = DemoState::SplineEditState::DragType::Center;
									se.dragStartMouse = mouseWorld;
									se.dragStartCenter = se.points[i].center;
									se.dragStartLeft = se.points[i].leftTangent;
									se.dragStartRight = se.points[i].rightTangent;
									handled = true;
									inputEventCancel();
								}
							}
						}
						if (!handled && pointCount >= 2)
						{
							// check if clicking on a curve segment (between control points),
							// grabbing it bulges the curve instead of moving the nodes
							Point closestPoint;
							f32 closestT = 0.0f;
							i32 nearestSegment = splineClosestSegment(se.points.data(), (u32)se.points.size(), (SplineType)se.curveType, mouseWorld, &closestPoint, se.closed, &closestT);
							f32 curveGrabDist = grabRadius * 2.0f;
							if (nearestSegment >= 0 && (mouseWorld - closestPoint).getLength() < curveGrabDist)
							{
								i32 const next = (nearestSegment + 1) % pointCount;

								if (quadMode)
								{
									// the shared control point alone shapes the segment,
									// dragging it 1:1 bulges the curve under the cursor
									se.selected = nearestSegment;
									se.controlSegment = nearestSegment;
									se.dragType = DemoState::SplineEditState::DragType::ControlPoint;
									se.dragStartMouse = mouseWorld;
									se.dragStartControl = quadControl(nearestSegment);
								}
								else
								{
									se.dragType = DemoState::SplineEditState::DragType::Segment;
									se.dragSegment = nearestSegment;
									se.dragSegmentT = closestT;
									se.dragStartMouse = mouseWorld;

									if (tangentsUsed)
									{
										// remember the original handles of both segment ends
										se.dragStartRight = se.points[nearestSegment].rightTangent;
										se.dragStartCenter = se.points[next].leftTangent;
									}
									else
									{
										// handle-less types have no handles to bend, they
										// can only be shaped by moving the two end points
										se.dragStartCenter = se.points[nearestSegment].center;
										se.dragStartControl = se.points[next].center;
									}
								}

								handled = true;
								inputEventCancel();
							}
						}
						if (!handled)
						{
							// single click on empty space deselects
							se.selected = -1;
						}
					}
				}
			}

			if (inputEventGet().type == InputEvent::Type::MouseUp && inputEventGet().mouse.button == MouseButton::Left)
			{
				if (se.dragType != DemoState::SplineEditState::DragType::None)
				{
					se.dragType = DemoState::SplineEditState::DragType::None;
					se.controlSegment = -1;
					se.dragSegment = -1;
					inputEventCancel();
				}
			}

			if (se.dragType != DemoState::SplineEditState::DragType::None &&
				(se.dragType == DemoState::SplineEditState::DragType::Segment || (se.selected >= 0 && (size_t)se.selected < se.points.size())))
			{
				Point delta = mouseWorld - se.dragStartMouse;
				if (se.dragType == DemoState::SplineEditState::DragType::Center)
				{
					se.points[se.selected].center = se.dragStartCenter + delta;
					// keep tangents in place relative to point? they stay as vectors
				}
				else 				if (se.dragType == DemoState::SplineEditState::DragType::RightTangent)
				{
					se.points[se.selected].rightTangent = se.dragStartRight + delta;
					if (se.points[se.selected].type == SplineControlPoint::NodeType::Symmetrical
						&& !demo.toolbarGridAltDown)
					{
						se.points[se.selected].leftTangent = -se.points[se.selected].rightTangent;
					}
				}
				else if (se.dragType == DemoState::SplineEditState::DragType::LeftTangent)
				{
					se.points[se.selected].leftTangent = se.dragStartLeft + delta;
					if (se.points[se.selected].type == SplineControlPoint::NodeType::Symmetrical
						&& !demo.toolbarGridAltDown)
					{
						se.points[se.selected].rightTangent = -se.points[se.selected].leftTangent;
					}
				}
				else if (se.dragType == DemoState::SplineEditState::DragType::ControlPoint
					&& se.controlSegment >= 0 && se.controlSegment < pointCount)
				{
					// move the shared control point and write it back onto both
					// node tangents so the segment stays tangent at the ends
					i32 const s = se.controlSegment;
					i32 const next = (s + 1) % pointCount;
					Point const c = se.dragStartControl + delta;
					se.points[s].rightTangent = c - se.points[s].center;
					se.points[next].leftTangent = se.points[next].center - c;
				}
				else if (se.dragType == DemoState::SplineEditState::DragType::Segment
					&& se.dragSegment >= 0 && se.dragSegment < pointCount)
				{
					i32 const s = se.dragSegment;
					i32 const next = (s + 1) % pointCount;

					if (tangentsUsed)
					{
						// keep both segment ends fixed and bend the two handles so the
						// curve point grabbed at dragSegmentT lands on the mouse. the
						// segment point is base + c1 * right + c2 * left, so the
						// smallest handle change that closes the error splits it by c1/c2
						Point const p0 = se.points[s].center;
						Point const p1 = se.points[next].center;
						f32 const t = se.dragSegmentT;
						f32 const u = 1.0f - t;
						f32 const weight = curveType == SplineType::CubicBezier ? 3.0f : 1.0f;
						f32 const c1 = weight * u * u * t;
						f32 const c2 = weight * u * t * t;
						f32 const cSum = c1 * c1 + c2 * c2;
						Point const base = p0 * (u * u * (1.0f + 2.0f * t)) + p1 * (t * t * (3.0f - 2.0f * t));
						Point const err = mouseWorld - (base + se.dragStartRight * c1 + se.dragStartCenter * c2);

						if (cSum > 1e-12f)
						{
							// cap how far a handle may travel per unit of mouse travel so
							// grabbing close to an end point cannot blow the handle up,
							// while still tracking the mouse and never hitting a hard stop
							f32 const maxAmp = 2.0f;
							f32 const amp0 = c1 / cSum;
							f32 const amp1 = c2 / cSum;
							Point const push0 = err * (amp0 < maxAmp ? amp0 : maxAmp);
							Point const push1 = err * (amp1 < maxAmp ? amp1 : maxAmp);

							se.points[s].rightTangent = se.dragStartRight + push0;
							se.points[next].leftTangent = se.dragStartCenter + push1;
						}
					}
					else
					{
						// handle-less types (Catmull-Rom, Natural, Linear, Basis) derive
						// their shape from the point positions only, so move the two
						// segment endpoints from their original positions
						se.points[s].center = se.dragStartCenter + delta;
						se.points[next].center = se.dragStartControl + delta;
					}
				}
				inputEventCancel();
				forceRepaint();
			}

			// delete with delete key
			if (inputEventGet().type == InputEvent::Type::Key && inputEventGet().key.down && inputEventGet().key.code == KeyCode::Delete)
			{
				if (se.selected >= 0 && (size_t)se.selected < se.points.size())
				{
					se.points.erase(se.points.begin() + se.selected);
					se.selected = -1;
					inputEventCancel();
				}
			}

			// draw spline, transformed to screen space so it follows pan/zoom
			if (se.points.size() >= 2)
			{
				std::vector<SplineControlPoint> screenPoints(se.points.size());

				for (size_t i = 0; i < se.points.size(); i++)
				{
					screenPoints[i].center = worldToScreen(se.points[i].center);
					screenPoints[i].leftTangent = se.points[i].leftTangent * demo.toolbarGridZoom;
					screenPoints[i].rightTangent = se.points[i].rightTangent * demo.toolbarGridZoom;
				}

				renderSetLineStyle(LineStyle(Color::fromU8(100, 180, 255, 255), 2.0f));
				renderDrawSpline(screenPoints.data(), (u32)screenPoints.size(), (SplineType)se.curveType, 10.0f, se.closed);

				// highlight the segment under the cursor, or the one being dragged
				i32 highlight = -1;

				if (se.dragType == DemoState::SplineEditState::DragType::Segment && se.dragSegment >= 0)
					highlight = se.dragSegment;
				else if (se.hoverType == DemoState::SplineEditState::DragType::Segment && se.hover >= 0)
					highlight = se.hover;

				if (highlight >= 0 && highlight < segCount)
				{
					SplineType segType = (SplineType)se.curveType;
					u32 const segmentPointsCount = splineSampleSegment(screenPoints.data(), (u32)screenPoints.size(), segType, highlight, 10.0f, se.closed, nullptr, 0);

					if (segmentPointsCount > 0)
					{
						std::vector<Point> segmentPoints(segmentPointsCount);
						splineSampleSegment(screenPoints.data(), (u32)screenPoints.size(), segType, highlight, 10.0f, se.closed, segmentPoints.data(), segmentPointsCount);

						renderSetLineStyle(LineStyle(Color::orange, 3.0f));
						renderDrawPolyLine(segmentPoints.data(), segmentPointsCount, false);
					}
				}
			}
			else if (se.points.size() == 1)
			{
				renderSetLineStyle(LineStyle(Color::fromU8(100, 180, 255, 180), 1.0f));
				renderDrawCircle(worldToScreen(se.points[0].center), 2.0f, 12);
			}

			// draw points and tangents
			for (size_t i = 0; i < se.points.size(); i++)
			{
				bool isSelected = (int)i == se.selected;
				bool isHoveredNode = (int)i == se.hover && se.hoverType != DemoState::SplineEditState::DragType::ControlPoint;
				Point c = worldToScreen(se.points[i].center);
				f32 ptSize = 6.0f;
				if (isSelected)
					ptSize += 2.0f;
				if (isHoveredNode && se.hoverType == DemoState::SplineEditState::DragType::Center)
					ptSize += 1.0f;

				Color centerColor = isSelected ? Color::yellow : Color::white;
				if (isHoveredNode && se.hoverType == DemoState::SplineEditState::DragType::Center && !isSelected)
					centerColor = Color::orange;
				renderSetColor(centerColor);
				renderDrawSolidRectangle(Rect{ c.x - ptSize, c.y - ptSize, ptSize * 2.0f, ptSize * 2.0f });

				if (tangentsUsed)
				{
					Point rt = se.points[i].center + se.points[i].rightTangent;
					Color arrowRtColor = isSelected ? Color::yellow : Color::cyan;
					if (isHoveredNode && se.hoverType == DemoState::SplineEditState::DragType::RightTangent)
						arrowRtColor = Color::orange;
					drawArrow(se.points[i].center, rt, arrowRtColor);
					Point rts = worldToScreen(rt);
					f32 tsize = 4.0f;
					if (isSelected)
						tsize += 1.0f;
					if (isHoveredNode && se.hoverType == DemoState::SplineEditState::DragType::RightTangent)
						tsize += 1.0f;
					renderSetColor(arrowRtColor);
					renderDrawSolidRectangle(Rect{ rts.x - tsize, rts.y - tsize, tsize * 2.0f, tsize * 2.0f });

					Point lt = se.points[i].center + se.points[i].leftTangent;
					Color arrowLtColor = isSelected ? Color::yellow : Color::magenta;
					if (isHoveredNode && se.hoverType == DemoState::SplineEditState::DragType::LeftTangent)
						arrowLtColor = Color::orange;
					drawArrow(se.points[i].center, lt, arrowLtColor);
					Point lts = worldToScreen(lt);
					f32 ltsize = 4.0f;
					if (isSelected)
						ltsize += 1.0f;
					if (isHoveredNode && se.hoverType == DemoState::SplineEditState::DragType::LeftTangent)
						ltsize += 1.0f;
					renderSetColor(arrowLtColor);
					renderDrawSolidRectangle(Rect{ lts.x - ltsize, lts.y - ltsize, ltsize * 2.0f, ltsize * 2.0f });
				}
			}

			// draw the single control point of every quadratic segment
			if (quadMode && pointCount >= 2)
			{
				for (i32 s = 0; s < segCount; s++)
				{
					i32 const next = (s + 1) % pointCount;
					Point const cs = worldToScreen(quadControl(s));
					bool const hovered = se.hoverType == DemoState::SplineEditState::DragType::ControlPoint && se.hover == s;
					bool const dragging = se.dragType == DemoState::SplineEditState::DragType::ControlPoint && se.controlSegment == s;

					// guide lines from the segment end points to the control point
					renderSetLineStyle(LineStyle(Color::fromU8(120, 120, 120, 160), 1.0f));
					renderDrawLine(worldToScreen(se.points[s].center), cs);
					renderDrawLine(worldToScreen(se.points[next].center), cs);

					f32 hs = 5.0f;
					if (hovered || dragging)
						hs += 1.0f;

					renderSetColor(dragging ? Color::yellow : (hovered ? Color::orange : Color::green));
					renderDrawSolidRectangle(Rect{ cs.x - hs, cs.y - hs, hs * 2.0f, hs * 2.0f });
				}
			}

			// context menu for the control point under the cursor
			if (se.contextMenuPoint >= 0)
			{
				popupBegin("##splinePointContextMenu", 120.0f, PopupFlags::CustomPosition, se.contextMenuPos, WidgetElementId::MenuBody);

				if (se.contextMenuDismiss || (size_t)se.contextMenuPoint >= se.points.size())
				{
					// dismissed by the user, or the point went away while the menu was up
					se.contextMenuPoint = -1;
					popupClose();
				}
				else if (selectable("Delete"))
				{
					se.points.erase(se.points.begin() + se.contextMenuPoint);
					se.selected = -1;
					se.contextMenuPoint = -1;
					popupClose();
				}
				else if (popupMustClose())
				{
					se.contextMenuPoint = -1;
					popupClose();
				}

				popupEnd();
				se.contextMenuDismiss = false;
			}

			// instructions hint
			renderSetColor(Color::fromU8(200, 200, 200, 180));
			// draw small label at top-left if needed (optional)
		}

		overlayToolbarsBegin(toolbarViewport);

		// Main toolbar
		if (demo.showMainToolbar)
		{
			if (overlayToolbarBegin("demoMainToolbar", "Main", demo.mainToolbarDockZone, OverlayToolbarLayout::Horizontal))
			{
				// only push the checkbox when the user changed it, so a double click
				// on a collapsed toolbar can expand it and update the checkbox
				if (demo.collapseMainToolbarDirty)
				{
					overlayToolbarSetCollapsed(demo.collapseMainToolbar);
					demo.collapseMainToolbarDirty = false;
				}
				else
					demo.collapseMainToolbar = overlayToolbarIsCollapsed();

				overlayToolbarSetGridAlignment(snapAllToolbars, floatingGridSize);
				overlayToolbarGrip();
				overlayToolbarButton("new", "New", 0, demoOnToolbarNew, "Create a new scene");
				overlayToolbarButton("open", "Open", 0, demoOnToolbarOpen, "Open an existing scene");
				overlayToolbarButton("save", "Save", 0, demoOnToolbarSave, "Save the current scene");
				overlayToolbarSeparator();
				overlayToolbarToggle("play", "Play", 0, 0, &demo.toolbarTogglePlay, nullptr, "Play / stop the scene");
				overlayToolbarToggle("loop", "Loop", 0, 0, &demo.toolbarToggleLoop, nullptr, "Loop the animation");
				overlayToolbarSpace();
				overlayToolbarButton("icon", "", themeGetImage(themeGet(), "flat/dropdown_arrow"), demoOnToolbarOpen, "An icon-only button");
				overlayToolbarSeparator();
				overlayToolbarDropdown("shape", demoToolbarShapeItems, (u32)(sizeof(demoToolbarShapeItems) / sizeof(demoToolbarShapeItems[0])), &demo.toolbarSelectedShape, demoOnToolbarSelectShape, 0, "Pick a shape");
				overlayToolbarEnd();
			}
		}

		// Tools toolbar
		if (demo.showToolsToolbar)
		{
			if (overlayToolbarBegin("demoToolsToolbar", "Tools", demo.toolsToolbarDockZone, OverlayToolbarLayout::Vertical))
			{
				overlayToolbarSetGridAlignment(snapAllToolbars, floatingGridSize);
				overlayToolbarGrip();
				overlayToolbarToggle("grid", "Grid", 0, 0, &demo.toolbarToggleGrid, nullptr, "Show the grid");
				overlayToolbarToggle("snap", "Snap", 0, 0, &demo.toolbarToggleSnap, demoOnToolbarSnap, "Snap to the grid");
				overlayToolbarSeparator();
				overlayToolbarButton("reset", "Reset", 0, demoOnToolbarResetView, "Reset the view");
				overlayToolbarSeparator();
				overlayToolbarButton("smiley1", "Smiley", demo.iconSmiley, demoOnToolbarMove, "Smiley tool");
				overlayToolbarEnd();
			}
		}

		// Floating toolbar
		if (demo.showFloatingToolbar)
		{
			if (overlayToolbarBegin("demoFloatingToolbar", "Floating", demo.floatingToolbarDockZone, OverlayToolbarLayout::Panel))
			{
				overlayToolbarGrip();
				overlayToolbarSetGridAlignment(snapAllToolbars, floatingGridSize);
				if (floatingCustomSizeEnabled)
					overlayToolbarSetCustomSize(floatingCustomSize, true);
				overlayToolbarSetFloatingPosition(demo.floatingToolbarPos);
				overlayToolbarButton("a", "Alpha", 0, demoOnToolbarNew, "Alpha command");
				overlayToolbarButton("b", "Beta", 0, demoOnToolbarOpen, "Beta command");
				overlayToolbarButton("c", "Gamma", 0, demoOnToolbarSave, "Gamma command");
				overlayToolbarToggle("mode", "Mode", 0, 0, &demo.toolbarToggleMode, nullptr, "Toggle a mode");
				overlayToolbarSeparator();
				overlayToolbarButton("smiley2", "Smiley", demo.iconSmiley, demoOnToolbarMove, "Smiley tool");
				overlayToolbarDropdown("align", demoToolbarAlignItems, (u32)(sizeof(demoToolbarAlignItems) / sizeof(demoToolbarAlignItems[0])), &demo.toolbarSelectedAlign, demoOnToolbarSelectAlign, 0, "Text alignment");
				demo.floatingToolbarPos = overlayToolbarGetFloatingPosition();
				overlayToolbarEnd();
			}
		}

		overlayToolbarsEnd();

		// if a toolbar consumed the click, cancel panning
		if (inputWasConsumed() && demo.toolbarGridPanning)
		{
			demo.toolbarGridPanning = false;
		}
		if (inputWasConsumed() && demo.splineEditor.dragType != DemoState::SplineEditState::DragType::None)
		{
			// drag handled
		}

		viewportEnd();

		expandableEnd();
	}

	// ------------------------------------------------------------------
	// Performance profiler
	// ------------------------------------------------------------------
	if (expandableBegin("Performance Profiler", &demo.expandPerfProfiler))
	{
		HUI_PERF_SCOPE("Performance profiler");

		{
			HUI_PERF_SCOPE("Profiler controls");

			check("Disable##PerfProfiler", &demo.disablePerfProfiler);
			sameLine();
			check("Add manual blocks##PerfProfiler", &demo.perfProfilerCaptureDemo);
			sameLine();
			check("Pause##PerfProfiler", &demo.perfProfilerState.paused);
			sameLine();
			check("Show toolbar##PerfProfiler", &contextGetSettings().perfProfiler.showToolbar);
			sameLine();
			if (button("Clear##PerfProfiler"))
			{
				demo.perfProfilerState.frames.clear();
				demo.perfProfilerState.selectedFrame = 0;
				demo.perfProfilerState.selectedBlock = -1;
				demo.perfProfilerState.followLatest = true;
				demo.perfProfilerState.fitView = true;
				demo.perfProfilerState.viewFrameNumber = 0;
				demo.perfProfilerState.lastFrameNumber = 0;
				perfProfilerClear();
			}
		}

		widgetPushDisabled(demo.disablePerfProfiler);

		// standard button toolbar shown when the built in one is hidden
		if (!contextGetSettings().perfProfiler.showToolbar)
		{
			if (button(demo.perfProfilerState.paused ? "Resume##PerfProfiler Toolbar" : "Pause##PerfProfiler Toolbar"))
				perfProfilerAction(&demo.perfProfilerState, PerfProfilerAction::TogglePause);

			sameLine();
			if (button("Prev##PerfProfiler Toolbar"))
				perfProfilerAction(&demo.perfProfilerState, PerfProfilerAction::PreviousFrame);

			sameLine();
			if (button("Next##PerfProfiler Toolbar"))
				perfProfilerAction(&demo.perfProfilerState, PerfProfilerAction::NextFrame);

			sameLine();
			if (button("Latest##PerfProfiler Toolbar"))
				perfProfilerAction(&demo.perfProfilerState, PerfProfilerAction::LatestFrame);

			sameLine();
			if (button("Fit##PerfProfiler Toolbar"))
				perfProfilerAction(&demo.perfProfilerState, PerfProfilerAction::FitView);

			sameLine();
			if (button("Clear##PerfProfiler Toolbar"))
				perfProfilerAction(&demo.perfProfilerState, PerfProfilerAction::Clear);
		}

		labelMultiline("A single frame performance profiler. The demo records a frame and animated scoped markers every UI frame, next to manual blocks added through perfProfilerAddBlock for extra worker and audio lanes. Drag with the middle mouse button to pan, wheel to zoom around the cursor, click a block for details, and use the arrow keys or the toolbar to browse the captured frames. Thread names are read from the OS or set with perfProfilerSetThreadName.", HAlignType::Left);

		{
			HUI_PERF_SCOPE("Profiler manual blocks");

			if (demo.perfProfilerCaptureDemo)
			{
				perfProfilerAddBlock("Manual block", 0.0006f, 0.0038f + demo.progressValue * 0.0015f, "Worker Thread", 0);
				perfProfilerAddBlock("Prepare buffers", 0.0007f, 0.0012f, "Worker Thread", 1);
				perfProfilerAddBlock("Decode", 0.0009f, 0.0007f, "Worker Thread", 2);
				perfProfilerAddBlock("Copy", 0.0010f, 0.0004f, "Worker Thread", 3);
				perfProfilerAddBlock("Finish", 0.0022f, 0.0010f, "Worker Thread", 1);
				perfProfilerAddBlock("Audio mix", 0.0004f, 0.0028f + (1.0f - demo.progressValue) * 0.0010f, "Audio Thread", 0);
				perfProfilerAddBlock("Mix voice", 0.0006f, 0.0014f, "Audio Thread", 1);
				perfProfilerAddBlock("Reverb", 0.0010f, 0.0008f, "Audio Thread", 2);

				// a long chain of sequential blocks so zooming has plenty to explore
				for (u32 i = 0; i < 24; i++)
				{
					char jobName[32];
					f32 jobStart = 0.0002f + (f32)i * 0.00055f;

					snprintf(jobName, sizeof(jobName), "Job %02u", i + 1);
					perfProfilerAddBlock(jobName, jobStart, 0.00038f + (f32)(i % 3) * 0.00004f, "Jobs Thread", 0);

					if (i % 4 == 0)
						perfProfilerAddBlock("Job step", jobStart + 0.00005f, 0.00018f, "Jobs Thread", 1);
				}
			}
		}

		{
			HUI_PERF_SCOPE("Profiler widget");
			perfProfiler("##demoPerfProfiler", &demo.perfProfilerState, 360.0f);
		}

		widgetPopDisabled();
		expandableEnd();
	}

	// ------------------------------------------------------------------
	// plot
	// ------------------------------------------------------------------
	if (expandableBegin("Plot", &demo.expandPlot))
	{
		HUI_PERF_SCOPE("Plot");

		check("Disable##Plot", &demo.disablePlot);
		widgetPushDisabled(demo.disablePlot);

		{
			HUI_PERF_SCOPE("Plot data");

			if (!demo.plotInitialized)
				demoInitPlot(demo);

			if (demo.plotAnimate)
			{
				demo.plotPhase += contextGetSettings().deltaTime;
				forceRepaint();
			}

			demoUpdatePlotData(demo);
		}

		static const char* plotTypes[] =
		{
			"Line", "Scatter", "Stairs", "Shaded", "Bars", "Bar Groups",
			"Error Bars", "Stems", "Infinite Lines", "Heatmap", "Histogram", "Digital", "Text"
		};

		check("Animate##Plot", &demo.plotAnimate);
		sameLine();
		label("Type:");
		sameLine();
		widgetSetNextWidth(180.0f);

		if (dropdown("##plotType", demo.plotType, plotTypes, 13))
			demo.plotResetView = true;

		sameLine();

		if (button("Reset View##Plot"))
			demo.plotResetView = true;

		label("Pan with the left or middle mouse button, zoom with the wheel around the cursor, double click or press A to fit the data. Click a legend entry to show or hide the series. Shift zooms only the X axis, Control only the Y axis.");

		if (plotBegin("##demoPlot", 420.0f, PlotFlags::Crosshairs))
		{
			HUI_PERF_SCOPE("Plot series");

			if (demo.plotResetView)
			{
				plotSetupAxesLimits(0.0f, 1.0f, 0.0f, 1.0f, PlotLimitsCond::AutoFit);
				demo.plotResetView = false;
			}

			bool heatmap = demo.plotType == 9;

			plotSetupTitle(plotTypes[demo.plotType]);
			plotSetupAxes(heatmap ? "Column" : "Time (s)", heatmap ? "Row" : "Value");
			plotSetupLegend(PlotLocation::NorthWest);
			plotSetupMouseText(PlotLocation::SouthEast);

			u32 count = (u32)demo.plotXs.size();

			switch (demo.plotType)
			{
			case 0:
				plotShaded("Range", demo.plotXs.data(), demo.plotSignalA.data(), count, 0.0f, Color::fromU8(80, 150, 240, 35));
				plotLine("Signal A", demo.plotXs.data(), demo.plotSignalA.data(), count, Color::fromU8(80, 180, 255), 1.6f);
				plotLine("Signal B", demo.plotXs.data(), demo.plotSignalB.data(), count, Color::fromU8(255, 170, 70), 1.6f);
				break;
			case 1:
				plotScatter("Samples", demo.plotXs.data(), demo.plotSamples.data(), count, Color::fromU8(120, 220, 180), 2.5f);
				plotLine("Signal", demo.plotXs.data(), demo.plotSignalA.data(), count, Color::fromU8(80, 180, 255, 120), 1.0f);
				break;
			case 2:
				plotStairs("Stairs", demo.plotXs.data(), demo.plotSignalA.data(), count, Color::fromU8(120, 210, 140), 1.6f);
				break;
			case 3:
				plotShaded("Shaded", demo.plotXs.data(), demo.plotSignalA.data(), count, 0.0f, Color::fromU8(80, 150, 240, 90));
				plotLine("Signal", demo.plotXs.data(), demo.plotSignalA.data(), count, Color::fromU8(90, 190, 255), 1.4f);
				break;
			case 4:
				plotBars("Bars", demo.plotBarsX.data(), demo.plotBarsY.data(), (u32)demo.plotBarsY.size(), 0.7f, Color::fromU8(235, 145, 55));
				break;
			case 5:
			{
				static const char* barLabels[] = { "Low", "Mid", "High" };

				plotBarGroups(barLabels, demo.plotBarGroupValues.data(), 3, 5, 0.8f);
				break;
			}
			case 6:
				plotErrorBars("Errors", demo.plotBarsX.data(), demo.plotBarsY.data(), demo.plotErrNeg.data(), demo.plotErrPos.data(), (u32)demo.plotBarsY.size(), Color::fromU8(255, 120, 100));
				break;
			case 7:
				plotStems("Stems", demo.plotStemXs.data(), demo.plotStemYs.data(), (u32)demo.plotStemXs.size(), 0.0f, Color::fromU8(140, 200, 255));
				break;
			case 8:
				plotLine("Signal", demo.plotXs.data(), demo.plotSignalA.data(), count, Color::fromU8(80, 180, 255), 1.3f);
				plotInfiniteLines("Thresholds", demo.plotLineValues.data(), (u32)demo.plotLineValues.size(), Color::fromU8(245, 210, 80));
				break;
			case 9:
				plotHeatmap("Heatmap", demo.plotHeatmapValues.data(), 12, 20, -1.0f, 1.0f);
				break;
			case 10:
				plotHistogram("Distribution", demo.plotHistogramSamples.data(), (u32)demo.plotHistogramSamples.size(), 32, false, Color::fromU8(120, 190, 250));
				break;
			case 11:
				plotDigital("Logic", demo.plotDigitalXs.data(), demo.plotDigitalYs.data(), (u32)demo.plotDigitalXs.size(), Color::fromU8(160, 230, 140));
				break;
			case 12:
				plotLine("Signal", demo.plotXs.data(), demo.plotSignalA.data(), count, Color::fromU8(80, 180, 255), 1.3f);
				plotText(2.5f, 1.4f, "Hello from plotText", Color::yellow);
				break;
			default:
				break;
			}

			plotEnd();
		}

		widgetPopDisabled();
		expandableEnd();
	}

	// ------------------------------------------------------------------
	// 3D plot
	// ------------------------------------------------------------------
	if (expandableBegin("Plot 3D", &demo.expandPlot3D))
	{
		HUI_PERF_SCOPE("Plot 3D");

		check("Disable##Plot3D", &demo.disablePlot3D);
		widgetPushDisabled(demo.disablePlot3D);

		{
			HUI_PERF_SCOPE("Plot 3D data");

			if (!demo.plot3dInitialized)
				demoInitPlot3D(demo);

			if (demo.plot3dAnimate)
			{
				demo.plot3dPhase += contextGetSettings().deltaTime;
				forceRepaint();
			}

			demoUpdatePlot3DData(demo);
		}

		static const char* plot3dTypes[] =
		{
			"Surface + Line", "Line", "Scatter", "Bars", "Surface", "Wireframe Surface", "Mesh", "Text"
		};

		check("Animate##Plot3D", &demo.plot3dAnimate);
		sameLine();
		label("Type:");
		sameLine();
		widgetSetNextWidth(180.0f);

		if (dropdown("##plot3dType", demo.plot3dType, plot3dTypes, 8))
			demo.plot3dResetView = true;

		sameLine();

		if (button("Reset View##Plot3D"))
			demo.plot3dResetView = true;

		label("Drag with the left mouse button to orbit the camera, drag with the right or middle button to pan, wheel to zoom, double click or press A to reset the view. Click a legend entry to show or hide the series.");

		if (plot3dBegin("##demoPlot3D", 460.0f))
		{
			HUI_PERF_SCOPE("Plot 3D series");

			if (demo.plot3dResetView)
			{
				plot3dResetView();
				demo.plot3dResetView = false;
			}

			plot3dSetupTitle(plot3dTypes[demo.plot3dType]);
			plot3dSetupAxes("X", "Y", "Z");
			plot3dSetupLegend(PlotLocation::NorthWest);
			plot3dSetupMouseText(PlotLocation::SouthEast);

			switch (demo.plot3dType)
			{
			case 0:
				plot3dSurface("Terrain", demo.plot3dSurfacePoints.data(), 24, 24, Color::fromU8(80, 150, 220, 225));
				plot3dLine("Helix", demo.plot3dLinePoints.data(), (u32)demo.plot3dLinePoints.size(), Color::fromU8(255, 170, 70), 2.0f);
				plot3dScatter("Cloud", demo.plot3dScatterPoints.data(), (u32)demo.plot3dScatterPoints.size(), Color::fromU8(120, 220, 180), 2.5f);
				break;
			case 1:
				plot3dLine("Helix", demo.plot3dLinePoints.data(), (u32)demo.plot3dLinePoints.size(), Color::fromU8(255, 170, 70), 2.0f);
				break;
			case 2:
				plot3dScatter("Cloud", demo.plot3dScatterPoints.data(), (u32)demo.plot3dScatterPoints.size(), Color::fromU8(120, 220, 180), 3.0f);
				break;
			case 3:
				plot3dBars("Bars", demo.plot3dBarBases.data(), demo.plot3dBarHeights.data(), (u32)demo.plot3dBarBases.size(), 0.35f, Color::fromU8(235, 145, 55));
				break;
			case 4:
				plot3dSurface("Surface", demo.plot3dSurfacePoints.data(), 24, 24, Color::fromU8(90, 190, 230, 230));
				break;
			case 5:
				plot3dSurface("Wireframe", demo.plot3dSurfacePoints.data(), 24, 24, Color::fromU8(140, 230, 160), true);
				break;
			case 6:
				plot3dMesh("Cube", demo.plot3dMeshVertices.data(), (u32)demo.plot3dMeshVertices.size(), demo.plot3dMeshIndices.data(), (u32)demo.plot3dMeshIndices.size(), Color::fromU8(120, 170, 250));
				break;
			case 7:
				plot3dLine("Helix", demo.plot3dLinePoints.data(), (u32)demo.plot3dLinePoints.size(), Color::fromU8(255, 170, 70), 2.0f);
				plot3dText({ 0.0f, 1.5f, 0.0f }, "Hello from plot3dText", Color::yellow);
				break;
			default:
				break;
			}

			plot3dEnd();
		}

		widgetPopDisabled();
		expandableEnd();
	}

	// ------------------------------------------------------------------
	// popup
	// ------------------------------------------------------------------
	if (expandableBegin("Popups", &demo.expandPopup))
	{
		check("Disable##Popup", &demo.disablePopup);
		widgetPushDisabled(demo.disablePopup);

		label("Click the button to open a modal popup:");
		if (button("Open Popup"))
		{
			demo.showPopup = true;
		}

		if (demo.showPopup)
		{
			popupBegin("##demoPopup", 300, PopupFlags::BelowLastWidget);
			label("Welcome to the modal popup!");
			label("It's positioned below the button.");
			space();
			if (button("Close Popup") || popupMustClose())
			{
				popupClose();
				demo.showPopup = false;
			}
			popupEnd();
		}
		widgetPopDisabled();
		expandableEnd();
	}

	// ------------------------------------------------------------------
	// progress
	// ------------------------------------------------------------------
	if (expandableBegin("Progress Bars", &demo.expandProgress))
	{
		check("Disable##Progress", &demo.disableProgress);
		widgetPushDisabled(demo.disableProgress);

		label("Basic progress (65%):");
		progress(demo.progressValue);

		space();
		label("With text overlay:");
		progress(demo.progressValue, 0.0f, true);

		space();
		label("With real values:");
		progress(demo.progressValueReal, 1000, true, true);

		space();
		label("Indeterminate:");
		progress(-1.0f);

		space();
		label("Indeterminate (with text):");
		progress(-1.0f, 0.0f, true, false, "Loading, please wait...");

		widgetPopDisabled();
		expandableEnd();
	}

	// ------------------------------------------------------------------
	// radio
	// ------------------------------------------------------------------
	if (expandableBegin("Radio Buttons", &demo.expandRadio))
	{
		check("Disable##Radio", &demo.disableRadio);
		widgetPushDisabled(demo.disableRadio);

		radio("Choice 1", &demo.radioVal, 0);
		radio("Choice 2", &demo.radioVal, 1);
		radio("Choice 3", &demo.radioVal, 2);

		char buf[64];
		snprintf(buf, sizeof(buf), "Selected: %d", demo.radioVal);
		label(buf);
		widgetPopDisabled();
		expandableEnd();
	}

	// ------------------------------------------------------------------
	// scroll View
	// ------------------------------------------------------------------
	if (expandableBegin("Scroll View", &demo.expandScrollView))
	{
		check("Disable##ScrollView", &demo.disableScrollView);
		widgetPushDisabled(demo.disableScrollView);

		label("A nested scroll view (150px height):");
		scrollViewBegin("##nestedSV", 150, demo.scrollPos.y);
		{
			for (int i = 0; i < 20; ++i)
			{
				char buf[64];
				snprintf(buf, sizeof(buf), "Inside ScrollView %d", i);
				button(buf);
			}
		}
		demo.scrollPos = scrollViewEnd();
		widgetPopDisabled();
		expandableEnd();
	}

	// ------------------------------------------------------------------
	// selectable
	// ------------------------------------------------------------------
	if (expandableBegin("Selectable", &demo.expandSelectable))
	{
		check("Disable##Selectable", &demo.disableSelectable);
		widgetPushDisabled(demo.disableSelectable);

		label("Normal selectable:");
		selectable("Selectable item 1");
		selectable("Selectable item 2");

		space();
		label("Selected state:");
		selectable("Selected item", SelectableFlags::Selected);

		space();
		label("Pushed font selectables:");
		HFont headingFont = themeFontGet("heading");
		fontPush(headingFont);
		selectable("Selectable with Heading Font");
		fontPop();
		widgetPopDisabled();
		expandableEnd();
	}

	// ------------------------------------------------------------------
	// separators / Spacing
	// ------------------------------------------------------------------
	if (expandableBegin("Separators & Spacing", &demo.expandSeparators))
	{
		check("Disable##Separators", &demo.disableSeparators);
		widgetPushDisabled(demo.disableSeparators);

		label("Line separator below:");
		line();
		label("Content after line");

		space();
		label("Default space() above this");

		space(30.0f);
		label("Custom space(30) above this");

		space();
		label("sameLine demo:");
		button("A");
		sameLine();
		button("B");
		sameLine();
		button("C");

		space();
		// standard widgets share the global line height unless a custom height is set
		label("Global lineHeight:");
		widgetSetNextHeight(22.0f);
		sliderFloat("Line Height##Spacing", 16.0f, 40.0f, contextGetSettings().lineHeight, true, 1.0f);
		sameLine();
		button("Button");
		sameLine();
		textInput("##lineHeightInput", demo.textBasic, sizeof(demo.textBasic));
		sameLine();
		sliderFloat("##lineHeightSlider", 0.0f, 1.0f, demo.sliderFloatVal);

		char lineHeightInfo[96];
		snprintf(lineHeightInfo, sizeof(lineHeightInfo), "lineGetHeight: %.1f (%.1f px)", lineGetHeight(), lineGetHeight() * scaleGet());
		label(lineHeightInfo);

		space();
		label("widgetSetNextHeight override:");
		widgetSetNextHeight(32.0f);
		button("Tall button");
		sameLine();
		button("Normal button");
		widgetPopDisabled();
		expandableEnd();
	}

	// ------------------------------------------------------------------
	// Sequencer
	// ------------------------------------------------------------------
	if (expandableBegin("Sequencer", &demo.expandSequencer))
	{
		HUI_PERF_SCOPE("Sequencer");

		check("Disable##Sequencer", &demo.disableSequencer);
		check("Show toolbar##Sequencer", &contextGetSettings().sequencer.showToolbar);
		widgetPushDisabled(demo.disableSequencer);

		// a custom toolbar built from the public action functions, shown when the
		// built in toolbar is hidden
		if (!contextGetSettings().sequencer.showToolbar)
		{
			if (button("Play##Sequencer Toolbar"))
				sequencerAction(&demo.sequencerState, SequencerAction::Play);

			sameLine();
			if (button("+ Seg##Sequencer Toolbar"))
				sequencerAction(&demo.sequencerState, SequencerAction::AddSegment);

			sameLine();
			if (button("Del##Sequencer Toolbar"))
				sequencerAction(&demo.sequencerState, SequencerAction::DeleteSelected);

			sameLine();
			if (button("Fit##Sequencer Toolbar"))
				sequencerAction(&demo.sequencerState, SequencerAction::FitView, layoutGetSize().x);
		}

		label("Sequencer:");
		labelMultiline("Tracks with start/end segments, like an engine sequencer. Drag segment bodies to move them, drag the edges to resize, double-click an empty lane to add a segment at the clicked position, box select on empty space, Delete removes selected segments, wheel zooms around the mouse and middle-drag pans. Segment edges snap to other segments' edges on all tracks (dashed guide line). With Push enabled, dragged and resized segments push the segments blocking them.", HAlignType::Left);
		{
			HUI_PERF_SCOPE("Sequencer timeline");
			sequencer("##demoSequencer", &demo.sequencerState, 200.0f);
		}

		space();
		check("Snap to frames##Sequencer", &demo.sequencerState.snapToFrames);
		sameLine();
		check("Snap Segments##Sequencer", &demo.sequencerState.snapToSegments);
		sameLine();
		widgetSetNextWidth(220.0f);
		sliderFloat("Frame Rate##Sequencer", 1.0f, 120.0f, demo.sequencerState.frameRate, true, 1.0f);
		sameLine();
		check("Loop playback", &demo.sequencerState.loopPlayback);
		sameLine();
		check("Push##Sequencer", &demo.sequencerState.push);
		sameLine();
		check("Extend End##Sequencer", &demo.sequencerState.extendEndTime);
		sameLine();
		if (button("Reset Sequencer"))
			demoInitSequencer(demo.sequencerState);

		widgetPopDisabled();
		expandableEnd();
	}

	// ------------------------------------------------------------------
	// slider
	// ------------------------------------------------------------------
	if (expandableBegin("Sliders", &demo.expandSlider))
	{
		check("Disable##Slider", &demo.disableSlider);
		widgetPushDisabled(demo.disableSlider);

		char buf[64];

		label("Integer slider (0..100):");
		sliderInt("##slInt", 0, 100, demo.sliderIntVal);
		snprintf(buf, sizeof(buf), "Value: %d", demo.sliderIntVal);
		label(buf);

		space();
		label("Integer slider with step=10:");
		sliderInt("##slIntStep", 0, 100, demo.sliderIntStepped, true, 10);
		snprintf(buf, sizeof(buf), "Value: %d", demo.sliderIntStepped);
		label(buf);

		space();
		label("Float slider (0..1):");
		sliderFloat("##slFloat", 0.0f, 1.0f, demo.sliderFloatVal);
		snprintf(buf, sizeof(buf), "Value: %.3f", demo.sliderFloatVal);
		label(buf);

		space();
		label("Float slider with step=0.1:");
		sliderFloat("##slFloatStep", 0.0f, 1.0f, demo.sliderFloatStepped, true, 0.1f);
		snprintf(buf, sizeof(buf), "Value: %.3f", demo.sliderFloatStepped);
		label(buf);
		widgetPopDisabled();
		expandableEnd();
	}

	// ------------------------------------------------------------------
	// table
	// ------------------------------------------------------------------
	if (expandableBegin("Tables", &demo.expandTable))
	{
		check("Disable##Table", &demo.disableTable);
		widgetPushDisabled(demo.disableTable);

		label("Basic table (3 columns):");
		if (tableBegin("##demoTable", 3, 200, TableFlags::Borders | TableFlags::Resizable | TableFlags::AltRowBg | TableFlags::FixedSize))
		{
			tableColumnSetup(0, 50, TableColumnFlags::FixedResize);
			tableColumnSetup(1, 150, TableColumnFlags::Stretch);
			tableColumnSetup(2, 100, TableColumnFlags::Stretch);

			tableStartHeader();
			label("ID"); tableCellNext(); 
			label("Name"); tableCellNext(); 
			label("Status");

			for (int i = 0; i < 10; ++i)
			{
				tableRowNext();
				char idBuf[16], nameBuf[32];
				snprintf(idBuf, sizeof(idBuf), "%d", i + 1);
				snprintf(nameBuf, sizeof(nameBuf), "Item %d", i + 1);

				label(idBuf); tableCellNext(); 
				label(nameBuf); tableCellNext(); 
				label(i % 2 == 0 ? "Active" : "Inactive");
			}
			tableEnd();
		}

		label("Table with merged (colspan) cells:");
		if (tableBegin("##mergedTable", 3, 0, TableFlags::Borders | TableFlags::AltRowBg | TableFlags::FixedSize))
		{
			tableColumnSetup(0, 100, TableColumnFlags::FixedResize);
			tableColumnSetup(1, 120, TableColumnFlags::Stretch);
			tableColumnSetup(2, 120, TableColumnFlags::Stretch);

			tableStartHeader();
			label("Col A"); tableCellNext(); 
			label("Col B"); tableCellNext(); 
			label("Col C");

			tableRowNext();
			tableCellNext(2);
			label("Merged row spanning columns A+B", HAlignType::Center);

			tableRowNext();
			label("A"); tableCellNext();
			label("B"); tableCellNext();
			label("C");

			tableRowNext();
			tableCellNext(3);
			label("Row spanning all three columns", HAlignType::Center);

			tableRowNext();
			tableCellNext(2);
			label("A+B merged", HAlignType::Center);
			tableCellNext();
			label("C");

			tableEnd();
		}

		label("Invisible table as 3-column list layout:");
		if (tableBegin("##invisibleTable", 3, 0, TableFlags::Stretch | TableFlags::Borders))
		{
			tableColumnSetup(0, 0, TableColumnFlags::Stretch);
			tableColumnSetup(1, 0, TableColumnFlags::Stretch);
			tableColumnSetup(2, 0, TableColumnFlags::Stretch);

			tableRowNext();

			// col A
			{
				std::vector<const char*> items;
				for (auto& s : demo.tableListA) items.push_back(s.c_str());
				spacingPush(0.0f);
				for (u32 i = 0; i < (u32)items.size(); i++)
				{
					bool sel = i == (u32)demo.tableListIdxA;
					if (selectable(items[i], sel ? SelectableFlags::Selected : SelectableFlags::Normal))
						demo.tableListIdxA = i;
				}
				spacingPop();
			}

			tableCellNext();

			// col B
			{
				std::vector<const char*> items;
				for (auto& s : demo.tableListB) items.push_back(s.c_str());
				spacingPush(0.0f);
				for (u32 i = 0; i < (u32)items.size(); i++)
				{
					bool sel = i == (u32)demo.tableListIdxB;
					if (selectable(items[i], sel ? SelectableFlags::Selected : SelectableFlags::Normal))
						demo.tableListIdxB = i;
				}
				spacingPop();
			}

			tableCellNext();

			// col C
			{
				std::vector<const char*> items;
				for (auto& s : demo.tableListC) items.push_back(s.c_str());
				spacingPush(0.0f);
				for (u32 i = 0; i < (u32)items.size(); i++)
				{
					bool sel = i == (u32)demo.tableListIdxC;
					if (selectable(items[i], sel ? SelectableFlags::Selected : SelectableFlags::Normal))
						demo.tableListIdxC = i;
				}
				spacingPop();
			}

			tableEnd();
		}

		label("Complex table (spans, nested tables and widgets):");
		static const char* complexModes[] = { "Replace", "Add", "Multiply" };

		if (tableBegin("##complexTable", 4, 0, TableFlags::Borders | TableFlags::Resizable | TableFlags::AltRowBg | TableFlags::Stretch))
		{
			tableColumnSetup(0, 130, TableColumnFlags::FixedResize);
			tableColumnSetup(1, 0, TableColumnFlags::Stretch);
			tableColumnSetup(2, 0, TableColumnFlags::Stretch);
			tableColumnSetup(3, 90, TableColumnFlags::FixedResize);

			tableStartHeader();
			label("Name"); tableCellNext();
			label("Value"); tableCellNext();
			label("Controls"); tableCellNext();
			label("State");

			// toolbar spanning all the columns
			tableRowNext();
			tableCellNext(4);
			check("Enabled##Complex", &demo.complexEnable);
			sameLine();
			button("Apply##Complex");
			sameLine();
			button("Reset##Complex");
			sameLine();
			dropdown("##complexMode", demo.complexMode, complexModes, 3);

			// one widget of each kind in the four cells
			tableRowNext();
			textInput("##complexName", demo.complexName, sizeof(demo.complexName));
			tableCellNext();
			sliderInt("##complexHealth", 0, 100, demo.complexHealth);
			tableCellNext();
			check("Visible##Complex", &demo.complexVisible);
			sameLine();
			button("Ping##Complex");
			tableCellNext();
			label(demo.complexEnable ? "Ready" : "Disabled", HAlignType::Center);

			// vector editor in a merged cell and a nested table in the next merged cell
			tableRowNext();
			tableCellNext(2);
			vec3Editor("##complexVec", demo.complexVec[0], demo.complexVec[1], demo.complexVec[2], 0.01f);
			// advance past the merged cell, then merge the next two columns
			tableCellNext();
			tableCellNext(2);

			if (tableBegin("##complexInnerTable", 2, 0, TableFlags::Borders | TableFlags::AltRowBg))
			{
				tableColumnSetup(0, 60, TableColumnFlags::FixedResize);
				tableColumnSetup(1, 0, TableColumnFlags::Stretch);

				tableStartHeader();
				label("Flag"); tableCellNext();
				label("Value");

				tableRowNext();
				check("Auto##ComplexInner", &demo.complexInnerAuto); tableCellNext();
				label("Automatic");

				tableRowNext();
				check("Lock##ComplexInner", &demo.complexInnerLock); tableCellNext();
				label(demo.complexInnerLock ? "Locked" : "Unlocked");

				tableRowNext();
				label("Mode"); tableCellNext();
				dropdown("##complexInnerMode", demo.complexInnerMode, complexModes, 3);
				tableEnd();
			}

			// every cell has its own widget
			tableRowNext();
			comboSliderFloat(&demo.complexWeight, 0.01f, 0.1f, "%.2f");
			tableCellNext();
			progress((f32)demo.complexHealth / 100.0f, 1.0f, true, true);
			tableCellNext();
			colorPickerPopup("##complexColor", &demo.complexColor, ColorPickerFlags::NoAlpha);
			sameLine();
			label("Color");
			tableCellNext();
			toggle("Live##Complex", &demo.complexVisible);

			// borderless inner table spanning three columns and a trailing single cell
			tableRowNext();
			tableCellNext(3);

			if (tableBegin("##complexInnerList", 3, 0, TableFlags::Stretch))
			{
				tableColumnSetup(0, 0, TableColumnFlags::Stretch);
				tableColumnSetup(1, 0, TableColumnFlags::Stretch);
				tableColumnSetup(2, 0, TableColumnFlags::Stretch);

				tableRowNext();
				check("Alpha##Complex", &demo.complexCheckA); tableCellNext();
				check("Beta##Complex", &demo.complexCheckB); tableCellNext();
				check("Gamma##Complex", &demo.complexCheckC);
				tableEnd();
			}

			tableCellNext();
			label("OK", HAlignType::Center);

			tableEnd();
		}

		space();

		widgetPopDisabled();
		expandableEnd();
	}

	// ------------------------------------------------------------------
	// tabs
	// ------------------------------------------------------------------
	if (expandableBegin("Tabs", &demo.expandTabs))
	{
		check("Disable##Tabs", &demo.disableTabs);
		widgetPushDisabled(demo.disableTabs);

		tabGroupBegin(demo.selectedTab);
		tab("Tab 1", 0);
		tab("Tab 2", 0);
		tab("Tab 3", 0);
		demo.selectedTab = tabGroupEnd();

		switch (demo.selectedTab)
		{
		case 0:
			label("Content of Tab 1");
			button("Tab 1 Button");
			break;
		case 1:
			label("Content of Tab 2");
			check("Tab 2 Check", &demo.checkA);
			break;
		case 2:
			label("Content of Tab 3");
			label("Just some text in tab 3");
			break;
		}
		widgetPopDisabled();
		expandableEnd();
	}

	// ------------------------------------------------------------------
	// text Input
	// ------------------------------------------------------------------
	if (expandableBegin("Text Input", &demo.expandTextInput))
	{
		check("Disable##TextInput", &demo.disableTextInput);
		widgetPushDisabled(demo.disableTextInput);

		label("Basic:");
		textInput("##tiBasic", demo.textBasic, sizeof(demo.textBasic));

		space();
		label("Numeric only:");
		textInput("##tiNumeric", demo.textNumeric, sizeof(demo.textNumeric), TextInputFlags::NumericOnly);

		space();
		label("Hex only:");
		textInput("##tiHex", demo.textHex, sizeof(demo.textHex), TextInputFlags::HexOnly);

		space();
		label("With placeholder text and clear button:");
		textInput("##tiDefault", demo.textDefault, sizeof(demo.textDefault), TextInputFlags::ShowClearButton, "Type here...");

		space();
		label("Auto select all on focus:");
		textInput("##tiAutoSel", demo.textAutoSelect, sizeof(demo.textAutoSelect), TextInputFlags::AutoSelectAll);

		space();
		label("Password:");
		textInput("##tiPass", demo.textPassword, sizeof(demo.textPassword), TextInputFlags::None, nullptr, 0, true);

		space();
		label("IME test:");
		labelMultiline("Enable an OS input method (Microsoft Pinyin/Japanese on Windows, a Chinese or Japanese input source on macOS, ibus/fcitx on Linux), click a text field and compose a word. The composition preview appears inline in the field, underlined, with the caret following the OS cursor. The Chinese field below uses Noto Sans SC so Chinese glyphs and IME preview are visible even when the theme's Latin font has no CJK glyphs.", HAlignType::Left);

		if (demo.imeComposing)
		{
			char imeInfo[256];

			snprintf(imeInfo, sizeof(imeInfo), "composing: \"%s\" (cursor byte %d, selection %d bytes)", demo.imeComposition, demo.imeCompositionCursor, demo.imeCompositionLength);

			if (demo.chineseFont)
				fontPush(demo.chineseFont);

			label(imeInfo);

			if (demo.chineseFont)
				fontPop();
		}
		else
		{
			label("no active composition");
		}

		space();
		label("Chinese IME test (Noto Sans SC):");

		if (demo.chineseFont)
		{
			fontPush(demo.chineseFont);
			label("\344\275\240\345\245\275\357\274\214\344\270\226\347\225\214\357\274\201\344\270\255\346\226\207\350\276\223\345\205\245\346\265\213\350\257\225");
			textInput("##tiChineseIme", demo.textChineseIme, sizeof(demo.textChineseIme));
			fontPop();
		}
		else
		{
			label("Missing ../themes/fonts/NotoSansSC-Regular.otf");
		}

		widgetPopDisabled();
		expandableEnd();
	}

	// ------------------------------------------------------------------
	// toggle
	// ------------------------------------------------------------------
	if (expandableBegin("Toggle Switches", &demo.expandToggle))
	{
		check("Disable##Toggle", &demo.disableToggle);
		widgetPushDisabled(demo.disableToggle);

		toggle("Option A (on)", &demo.toggleA);
		toggle("Option B (off)", &demo.toggleB);

		space();
		label("Disabled toggle:");
		widgetSetNextDisabled();
		bool disabledToggle = true;
		toggle("Cannot change", &disabledToggle);
		widgetPopDisabled();
		expandableEnd();
	}

	// ------------------------------------------------------------------
	// tooltip
	// ------------------------------------------------------------------
	if (expandableBegin("Tooltips", &demo.expandTooltip))
	{
		check("Disable##Tooltip", &demo.disableTooltip);
		widgetPushDisabled(demo.disableTooltip);

		label("Hover me for a basic tooltip:");
		button("Hover Me (Basic)");
		tooltip("This is a basic text tooltip!");

		space();
		label("Hover me for a custom tooltip:");
		button("Hover Me (Custom)");
		if (customTooltipBegin(250))
		{
			// labels and checks use the tooltip body text color, so they stay readable
			// on both light and dark themes, the button keeps its theme default text color.
			// checks draw text with the state text color (hovered/checked/...),
			// so all their states are overridden and then restored
			WidgetElementInfo tooltipBodyInfo;
			themeGetWidgetElementInfo(WidgetElementId::TooltipBody, WidgetStateType::Normal, tooltipBodyInfo);

			WidgetElementId tooltipElements[] = { WidgetElementId::LabelBody, WidgetElementId::CheckBody };
			const WidgetStateType tooltipStates[] = { WidgetStateType::Normal, WidgetStateType::Focused, WidgetStateType::Pressed, WidgetStateType::Hovered, WidgetStateType::Disabled };
			const u32 tooltipElementCount = sizeof(tooltipElements) / sizeof(tooltipElements[0]);
			const u32 tooltipStateCount = sizeof(tooltipStates) / sizeof(tooltipStates[0]);

			WidgetElementInfo originalTextColors[tooltipElementCount][tooltipStateCount];

			for (u32 i = 0; i < tooltipElementCount; i++)
			{
				for (u32 s = 0; s < tooltipStateCount; s++)
				{
					WidgetElementInfo info;
					themeGetWidgetElementInfo(tooltipElements[i], tooltipStates[s], info);
					originalTextColors[i][s] = info;
					info.textColor = tooltipBodyInfo.textColor;
					themeSetWidgetElement(themeGet(), tooltipElements[i], tooltipStates[s], info, "default");
				}
			}

			label("This is a CUSTOM tooltip area");
			label("You can embed any widgets here:");
			check("Check inside tooltip", &demo.checkA);
			button("Button inside tooltip");

			for (u32 i = 0; i < tooltipElementCount; i++)
			{
				for (u32 s = 0; s < tooltipStateCount; s++)
				{
					themeSetWidgetElement(themeGet(), tooltipElements[i], tooltipStates[s], originalTextColors[i][s], "default");
				}
			}
			customTooltipEnd();
		}
		label("Tip: hold Ctrl to keep the custom tooltip open (freeze it) so you can interact with its widgets.");
		widgetPopDisabled();
		expandableEnd();
	}

	// ------------------------------------------------------------------
	// tree Nodes (new demo section)
	// ------------------------------------------------------------------
	if (expandableBegin("Tree Nodes", &demo.expandTreeNodes))
	{
		check("Disable##TreeNodes", &demo.disableTreeNodes);
		widgetPushDisabled(demo.disableTreeNodes);

		label("Controlled tree (passes booleans to preserve expansion state):");

		// root node with controlled expansion
		if (treeNodeBegin("Root", &demo.treeRootExpanded))
		{
			// folder A
			if (treeNodeBegin("Folder A", &demo.treeFolderAExpanded))
			{
				selectable("File A1");
				selectable("File A2");
				treeNodeEnd();
			}

			// folder B
			if (treeNodeBegin("Folder B", &demo.treeFolderBExpanded))
			{
				selectable("File B1");
				treeNodeEnd();
			}

			// a plain item at root level
			selectable("README.md");

			treeNodeEnd(); // close Root
		}

		space();

		label("Anonymous nodes (internal expansion state):");

		// use internal expansion state by passing nullptr for expansion var
		if (treeNodeBegin("Library"))
		{
			if (treeNodeBegin("src"))
			{
				selectable("main.cpp");
				selectable("util.cpp");
				treeNodeEnd();
			}

			if (treeNodeBegin("include"))
			{
				selectable("lib.h");
				treeNodeEnd();
			}

			treeNodeEnd();
		}

		// tree nodes with single-click toggle on the label
		label("ToggleOnSelect flag (single-click label toggles):");
		if (treeNodeBegin("Quick Access", nullptr, SelectableFlags::Normal, TreeNodeFlags::ToggleOnSelect))
		{
			if (treeNodeBegin("Documents", nullptr, SelectableFlags::Normal, TreeNodeFlags::ToggleOnSelect))
			{
				HImage icon = themeGetImage(themeGet(), "__WHITEIMAGE__");
				if (icon)
				{
					WidgetElementInfo btnBody;
					themeGetWidgetElementInfo(WidgetElementId::ButtonBody, WidgetStateType::Normal, btnBody);
					image(icon, btnBody.height, HAlignType::Left);
					sameLine();
				}
				if (button("Open##report"))
				{
				}
				sameLine();
				selectable("report.pdf");
				selectable("notes.txt");
				treeNodeEnd();
			}

			if (treeNodeBegin("Pictures", nullptr, SelectableFlags::Normal, TreeNodeFlags::ToggleOnSelect))
			{
				HImage icon = themeGetImage(themeGet(), "__WHITEIMAGE__");
				if (icon)
				{
					WidgetElementInfo btnBody;
					themeGetWidgetElementInfo(WidgetElementId::ButtonBody, WidgetStateType::Normal, btnBody);
					image(icon, btnBody.height, HAlignType::Left);
					sameLine();
				}
				if (button("View##photo"))
				{
				}
				sameLine();
				selectable("photo.jpg");
				treeNodeEnd();
			}

			treeNodeEnd();
		}

		widgetPopDisabled();
		expandableEnd();
	}

	// ------------------------------------------------------------------
	// undo history
	// ------------------------------------------------------------------
	if (expandableBegin("Undo History", &demo.expandHistory))
	{
		check("Disable##History", &demo.disableHistory);
		widgetPushDisabled(demo.disableHistory);

		label("Drag the slider, then undo or redo the change:");
		i32 oldHistoryValue = demo.historyValue;

		sliderInt("##historyValue", 0, 100, demo.historyValue);

		if (oldHistoryValue != demo.historyValue && !demo.historyEditing)
		{
			demo.historyEditing = true;
			demo.historyEditStartValue = oldHistoryValue;
		}

		if (demo.historyEditing && widgetIsChangeEnded())
		{
			if (demo.historyEditStartValue != demo.historyValue)
				demoHistoryPushValue(demo.historyEditStartValue, demo.historyValue);

			demo.historyEditing = false;
		}

		char historyInfo[256];

		snprintf(historyInfo, sizeof(historyInfo), "Value: %d, undo: %u, redo: %u", demo.historyValue, historyGetUndoCount(), historyGetRedoCount());
		label(historyInfo);

		if (historyCanUndo())
		{
			char undoLabel[128];

			snprintf(undoLabel, sizeof(undoLabel), "Undo: %s##HistoryUndo", historyGetUndoName());

			if (button(undoLabel))
				historyUndo();
		}

		if (historyCanRedo())
		{
			char redoLabel[128];

			snprintf(redoLabel, sizeof(redoLabel), "Redo: %s##HistoryRedo", historyGetRedoName());

			if (button(redoLabel))
				historyRedo();
		}

		if (historyGetCount() > 0 && button("Clear History"))
			historyClear();

		widgetPopDisabled();
		expandableEnd();
	}

	// ------------------------------------------------------------------
	// vec Editors
	// ------------------------------------------------------------------
	if (expandableBegin("Vector Editors", &demo.expandVecEditors))
	{
		check("Disable##VecEditors", &demo.disableVecEditors);
		widgetPushDisabled(demo.disableVecEditors);

		label("vec2 (float, auto select all):");
		vec2Editor("##v2f", demo.vec2x, demo.vec2y, 0.03f, VectorEditorFlags::AutoSelectAll);

		space();
		label("vec3 (float):");
		vec3Editor("##v3f", demo.vec3x, demo.vec3y, demo.vec3z);

		space();
		label("vec4 (float, white W axis):");
		vec4Editor("##v4f", demo.vec4x, demo.vec4y, demo.vec4z, demo.vec4w);

		space();
		label("vec4 (double):");
		vec4Editor("##v4d", demo.dvec4x, demo.dvec4y, demo.dvec4z, demo.dvec4w);

		space();
		label("vec2 (double):");
		vec2Editor("##v2d", demo.dvec2x, demo.dvec2y);

		space();
		label("vec3 after a label (fits the space left on the line):");
		sameLine();
		vec3Editor("##v3sameLine", demo.vec3x, demo.vec3y, demo.vec3z);

		space();
		label("vec3 (double):");
		vec3Editor("##v3d", demo.dvec3x, demo.dvec3y, demo.dvec3z);

		space();
		label("vec3 multiple selection (indeterminate components show 'Indeterminate' as input hint, drag is disabled, empty edit returns FLT_MAX):");

		// simulate two selected objects: a component that differs between them
		// is flagged indeterminate and shows the indeterminate text
		check("X differs", &demo.multiDiffX);
		sameLine();
		check("Y differs", &demo.multiDiffY);
		sameLine();
		check("Z differs", &demo.multiDiffZ);

		VectorEditorFlags multiFlags = VectorEditorFlags::None;

		if (demo.multiDiffX)
			multiFlags |= VectorEditorFlags::IndeterminateX;
		if (demo.multiDiffY)
			multiFlags |= VectorEditorFlags::IndeterminateY;
		if (demo.multiDiffZ)
			multiFlags |= VectorEditorFlags::IndeterminateZ;

		f32 multiX = demo.multiDiffX ? FLT_MAX : demo.multiBaseX;
		f32 multiY = demo.multiDiffY ? FLT_MAX : demo.multiBaseY;
		f32 multiZ = demo.multiDiffZ ? FLT_MAX : demo.multiBaseZ;

		if (vec3Editor("##multiPos", multiX, multiY, multiZ, 0.03f, multiFlags, 6, "Indeterminate"))
		{
			// a committed edit applies to all selected objects and clears the
			// indeterminate state for that component
			if (multiX != FLT_MAX)
			{
				demo.multiBaseX = multiX;
				demo.multiDiffX = false;
			}
			if (multiY != FLT_MAX)
			{
				demo.multiBaseY = multiY;
				demo.multiDiffY = false;
			}
			if (multiZ != FLT_MAX)
			{
				demo.multiBaseZ = multiZ;
				demo.multiDiffZ = false;
			}
		}

		char multiResult[96];
		snprintf(multiResult, sizeof(multiResult), "Shared value: (%.2f, %.2f, %.2f)", demo.multiBaseX, demo.multiBaseY, demo.multiBaseZ);
		label(multiResult);
		widgetPopDisabled();
		expandableEnd();
	}

	// ------------------------------------------------------------------
	// viewport
	// ------------------------------------------------------------------
	if (expandableBegin("Viewport", &demo.expandViewport))
	{
		check("Disable##Viewport", &demo.disableViewport);
		widgetPushDisabled(demo.disableViewport);

		label("A custom viewport area (100px height):");
		Rect vprect = viewportBegin("##demoViewport", 100);
		// in a real app, you'd use vprect to draw your 3D scene/etc. (window coordinates)
		renderDrawSolidRectangle(vprect);
		HFont viewportFont = themeFontGet("normal");

		if (viewportFont)
			rendererFontPush(viewportFont);

		renderDrawTextInBox("Custom Viewport Content", vprect, HAlignType::Center, VAlignType::Center);

		if (viewportFont)
			rendererFontPop();

		viewportEnd();
		widgetPopDisabled();
		expandableEnd();
	}

	// ------------------------------------------------------------------
	// virtual List
	// ------------------------------------------------------------------
	if (expandableBegin("Virtual List (100000 items)", &demo.expandVirtualList))
	{
		check("Disable##VirtualList", &demo.disableVirtualList);
		widgetPushDisabled(demo.disableVirtualList);

		// persistent virtual list state: only provide item count here
		static hui::VirtualScrollInfo vinfo(100000); 
		static f32 virtualListScrollPos = 0.0f;

		scrollViewBegin("##virtualListScroll", 150, virtualListScrollPos);

		virtualListContentBegin(vinfo);

		while (vinfo.nextStep())
		{
			for (u32 i = vinfo.startIndex; i <= vinfo.endIndex; ++i)
			{
				char buf[64];
				snprintf(buf, sizeof(buf), "Item %u", i);
				selectable(buf);
			}
		}
		virtualListContentEnd();

		virtualListScrollPos = scrollViewEnd().y;
		widgetPopDisabled();
		expandableEnd();
	}

	demo.demoScrollPos = scrollViewEnd();
}

}
