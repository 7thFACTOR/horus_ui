#pragma once
#include <atomic>
#include <chrono>
#include <mutex>
#include "types.h"
#include "text_input_state.h"
#include "multiline_text_input_state.h"
#include "history.h"
#include "renderer.h"
#include "atlas.h"

namespace hui
{
struct PerfProfilerOpenBlock
{
	u32 blockIndex = 0;
	f64 startTime = 0.0;
};

struct PerfProfilerCaptureState
{
	std::mutex mutex;
	bool frameOpen = false;
	bool autoFrame = false;
	u32 currentContextFrame = 0;
	u32 maxFinishedFrames = 240;
	u32 maxBlocksPerFrame = 50000;
	u32 nextFrameNumber = 1;
	f64 frameStartTime = 0.0;
	PerfProfilerFrame currentFrame;
	std::deque<PerfProfilerFrame> finishedFrames;
	std::unordered_map<u64, std::vector<PerfProfilerOpenBlock>> openBlocks;
};

struct Context
{
	static const size_t maxLayerCount = 256;
	static const size_t maxNestingIndex = 256;
	static const size_t maxPopupIndex = 256;
	static const size_t maxMenuDepth = 256;
	static const size_t maxBoxDepth = 256;
	static const size_t maxSameLineInfoIndex = 256;

	Settings settings;
	Renderer renderer;
	TranslationState translations;

	// Global general state
	f32 totalTime = 0;
	std::atomic<u32> frameCount = 0;
	std::chrono::high_resolution_clock::time_point frameStartTime;
	bool frameTimeRecorded = false;
	f32 lastFrameTimeMs = 0.0f;
	f32 peakFrameTimeMs = 0.0f;
	f32 avgFrameTimeMs = 0.0f;
	f32 avgFrameTimeAccumMs = 0.0f;
	u32 avgFrameTimeAccumCount = 0;
	std::chrono::high_resolution_clock::time_point avgFrameTimeWindowStart;
	f32 idleTime = 0.0f;
	bool mustRedraw = false;
	bool focusChanged = false;
	bool skipRenderAndInput = false;
	bool hoveringThisWindow = false;
	Window* currentWindow = nullptr;
	WindowFlags nextWindowFlags = WindowFlags::None;
	Point nextWindowSize = { 0, 0 };
	HNativeWindow lastHoveredNativeWindow = nullptr;
	f32 scale = 1.0f;
	Point mousePosition;
	bool mouseInTrappedPopup = false;
	Rect trappedPopupRect;

	// Widgets
	WidgetId id = 42;
	WidgetId keyboardPressedId = 0;
	WidgetId frameStartTextInputId = 0;
	WidgetState widget;
	std::unordered_map<WidgetId, Rect> lastWidgetRects;
	TextInputState textInput;
	bool textInputCenterText = false;
	std::unordered_map<WidgetId, MultilineTextInputState> textMultilineInput;
	WidgetId activeMultilineInputId = 0;
	std::vector<TextLineState> textLines;
	std::vector<WidgetId> idStack;
	std::unordered_map<WidgetId, WidgetBoolState> widgetBools;

	// Generic undo / redo history
	History history;

	// Same line
	SameLineState sameLine;
	SameLineGroupState sameLineGroup;

	TooltipState tooltip;
	std::string widgetLabel;
	bool verticalToolbar = false;
	std::vector<bool> verticalToolbarStack;

	// Layers
	size_t layerIndex = 0;
	size_t maxLayerIndex = 0;

	// Popups
	std::vector<PopupState> popupStack;
	size_t popupIndex = 0;

	// Virtual list
	std::vector<VirtualListContentState> virtualListStack;

	// List
	std::unordered_map<WidgetId, i32> listAnchors;

	// Menus
	std::vector<MenuWidgetState> menuStack;
	size_t menuDepth = 0;
	WidgetId activeMenuBarItemWidgetId = 0;
	bool contextMenuActive = false;
	bool contextMenuClicked = false;
	WidgetId contextMenuWidgetId = 0;
	WidgetId contextMenuPressWidgetId = 0;
	std::string contextMenuNameId;
	bool menuItemChosen = false;
	bool pressedOnMenuItem = false;
	bool isSubMenu = false;
	bool clickedOnASubMenuItem = false;
	bool switchedToAnotherMainMenu = false;
	Point activeMenuBarItemWidgetPos;
	f32 activeMenuBarItemWidgetWidth = 0;
	bool rightSideMenu = true;
	size_t hoveredSimpleMenuItemMenuDepth = ~0;
	WidgetId activeMenuBarId = 0;
	WidgetId currentMenuBarId = 0;
	f32 menuItemTextWidth = 0;
	f32 menuItemTextSideSpacing = 10;
	f32 menuImageSpace = 18;
	f32 menuFillerWidth = 30;

	std::unordered_map<WidgetId, struct DrawCmdLayerSplitter> boxDrawCmdSplitter;
	std::unordered_map<WidgetId, BoxState> boxState;

	// Scrolling
	f32 maxContentWidth = 0;
	std::vector<f32> maxContentWidthStack;
	f32 scrollViewSpeed = 0.2f;
	f32 scrollViewScrollPageSize = 1.0f;
	WidgetId dragScrollViewHandleWidgetId = 0;
	Point dropDownScrollViewPos;
	std::unordered_map<WidgetId, ScrollViewState> scrollViewState;

	// element pressed by the hierarchy widget, per widget id, so a click is only
	// reported for the icon or button that also received the mouse down
	std::unordered_map<WidgetId, u64> hierarchyPressedElements;

	// inspector widget state, persistent scroll offsets, numeric text input buffers,
	// the internal group expansion state and the first seen value snapshots used
	// as the reset target when a property has no explicit default
	std::unordered_map<WidgetId, Point> inspectorScrollState;
	std::unordered_map<WidgetId, std::string> inspectorTextBuffers;
	std::unordered_map<WidgetId, bool> inspectorGroupExpanded;
	std::unordered_map<const void*, std::string> inspectorPropertyDefaults;

	// Themes
	Theme* theme = nullptr;
	std::vector<Theme*> themes;
	std::unordered_map<WidgetType, std::string> widgetCurrentStyle;
	std::vector<std::pair<WidgetType, std::string>> widgetStyleStack;

	LayoutState layout;
	std::vector<LayoutState> layoutStack;
	Rect lastColumnRect;
	std::vector<Point> paddingStack[(i32)PaddingType::Count];
	std::vector<f32> spacingStack;
	std::vector<f32> columnSpacingStack;
	Point padding[(i32)PaddingType::Count] = { 0, 0 };
	f32 columnSpacing = 4;
	f32 spacing = 4;
	Point position = { 0, 0 };
	std::vector<Point> positionStack;

	// Tree node
	u32 treeNodeDepthLevel = 0;

	// Table
	std::unordered_map<WidgetId, TablePersistentState> tablePersistentStates;
	std::vector<TableState> tableStack;

	Point cellPadding = { 2.0f, 2.0f };
	std::vector<Point> cellPaddingStack;

	// Tabbing/focusing
	TabIndex currentTabIndex = 0;
	TabIndex selectedTabIndex = 0;
	u32 disabledNesting = 0;
	DockTabGroupState tabGroup;

	DropdownState dropdown;
	ComboSliderState comboSlider;
	VectorEditorState vecEditor;
	CircularSliderState circularSlider;
	SliderState slider;
	ColorPickerState colorPickerState;
	std::unordered_map<WidgetId, DateTimePickerState> dateTimePickerStates;
	Rect tabGroupWidgetRect;
	bool tabGroupTabClicked = false;

	// Custom file dialog
	std::unordered_map<WidgetId, CustomFileDialogState*> customFileDialogs;

	// Animation editor
	std::unordered_map<WidgetId, AnimationEditorWidgetState> animationEditorStates;

	// Sequencer
	std::unordered_map<WidgetId, SequencerWidgetState> sequencerStates;

	// Performance profiler
	PerfProfilerCaptureState perfProfiler;
	std::unordered_map<WidgetId, PerfProfilerWidgetState> perfProfilerStates;

	// Flowgraph
	std::unordered_map<WidgetId, FlowGraphWidgetState> flowGraphStates;

	// Plot
	PlotBuildState plotBuild;
	std::unordered_map<WidgetId, PlotWidgetState> plotStates;
	WidgetId lastPlotId = 0;

	// 3D plot
	Plot3DBuildState plot3dBuild;
	std::unordered_map<WidgetId, Plot3DWidgetState> plot3dStates;
	WidgetId lastPlot3DId = 0;

	// Markdown
	std::unordered_map<WidgetId, void*> markdownStates;

	// Input
	InputEvent event;
	std::vector<InputEvent> events;
	InputEvent::Type savedEventType = InputEvent::Type::None;
	std::vector<HNativeWindow> nativeWindows;

	// Colors, fonts and styles
	TintState tint;
	std::vector<TintState> tintStack;
	LineStyle lineStyle;
	FillStyle fillStyle;
	std::vector<HFont> fontStack;
	std::vector<HFont> rendererFontStack;

	std::vector<u32> drawCmdIndexStack;
	std::vector<WidgetId> focusableWidgets;
	std::vector<WidgetId> lastFrameFocusableWidgets;

	// Mouse
	MouseCursorType mouseCursor = MouseCursorType::Arrow;
	HMouseCursor customMouseCursor = 0;
	bool mouseMoved = false;
	bool alreadyClickedOnSomething = false;

	DragDropState dragDrop;
	DockingState docking;

	struct OverlayToolbarState
	{
		std::deque<OverlayToolbar> toolbars;
		OverlayToolbar* currentToolbar = nullptr;
		Rect viewportRect;
		bool overlayActive = false;
		WidgetId dragCaptureId = 0;
		bool pendingDrag = false;
		Point pendingDragStartMouse;
		WidgetId activeToolbarId = 0;
	};

	OverlayToolbarState overlayToolbars;

	Context()
	{
		popupStack.resize(maxPopupIndex);
		menuStack.resize(maxMenuDepth);
		idStack.push_back(0);
	}

	~Context();

	inline bool isActiveLayer() const
	{
		return maxLayerIndex == layerIndex;
	}

	void setLabelAndId(const char* text);
	void setSkipRenderAndInput(bool skip);
};

/// the current context, used internally
extern Context* ctx;

/// release the markdown widget states stored in the current context
void markdownDestroyStates();

/// clear stale overlay toolbar drag/dropdown state for toolbars not begun this frame
void overlayToolbarsCleanupStale();

}