#pragma once
#include <vector>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <deque>
#include <cstdlib>
#include "horus.h"

#ifdef _LINUX
#include <sys/types.h>
#include <cstddef>
#include <stddef.h>
#include <stdint.h>
#include <locale.h>
#include <stdlib.h>
#endif

#ifndef HUI_ASSERT
#include <assert.h>
#define HUI_ASSERT(cond) assert(cond)
#endif

#ifndef HUI_LOG
#define HUI_LOG(format, ...) printf(format"\n", ##__VA_ARGS__)
#endif

namespace hui
{
struct Theme;
struct Font;
struct Image;
struct DockNode;

typedef u64 ImageId;
typedef std::vector<struct DrawCommand> DrawCommandVector;

/// How an image is drawn, repeated or stretched across the rectangle
enum class ImageSizingPolicy
{
	Stretch,
	Repeat
};

/// Text styling info
struct TextStyle
{
	Rgba32 backFillColor; /// the text color
	bool underline = false; /// true if underline
	bool backFill = false; /// true if back is filled color
};

struct DrawCmdLayerSplitter
{
	std::vector<DrawCommandVector> layers;
	size_t currentLayerIndex = 0;

	DrawCmdLayerSplitter();
	~DrawCmdLayerSplitter();
	void clear();
	void split(u32 layerCount);
	void merge();
	void setLayer(u32 index);
};

struct DrawCommand
{
	enum class Type
	{
		None,
		DrawRect,
		DrawQuad,
		DrawQuad4Colors,
		DrawImageBordered,
		DrawLine,
		DrawPolyLine,
		DrawText,
		DrawSolidTriangle,
		ClipRect,
		SetTexture,
		SetColor,
		SetFont,
		SetTextStyle,
		SetLineStyle,
		SetFillStyle,
		ClearBackground,
		Callback,

		Count
	};

	struct CmdDrawRect
	{
		Rect rect;
		Rect uvRect;
		bool rotated = false;
		HTexture texture = 0;
		u32 textureIndex = 0;
		bool wire = false;
	};

	struct CmdDrawQuad
	{
		Point corners[4];
		Image* image = nullptr;
	};

	struct CmdDrawTriangle
	{
		Point p1, p2, p3;
		Point uv1, uv2, uv3;
		Rgba32 c1, c2, c3;
		Image* image = nullptr;
	};

	struct CmdDrawLine
	{
		Point a, b;
	};

	struct CmdDrawPolyLine
	{
		Point* points = nullptr;
		u32 count = 0;
		bool closed = false;
	};

	struct CmdDrawText
	{
		Rect rect;
		HAlignType horizAlign = HAlignType::Left;
		VAlignType vertAlign = VAlignType::Top;
		char* text = nullptr;
		bool singleLineEllipsis = false;
		bool noWordWrap = true;
		struct Font* font = nullptr;
	};

	struct CmdDrawImageBordered
	{
		Rect rect;
		Image* image = nullptr;
		f32 border = 0;
		f32 scale = 1;
	};

	struct CmdDrawQuad4Colors
	{
		Rect rect;
		Rect uvRect;
		Image* image = nullptr;
		Rgba32 topLeft;
		Rgba32 topRight;
		Rgba32 bottomLeft;
		Rgba32 bottomRight;
	};

	struct CmdSetTexture
	{
		HTexture texture = 0;
		u32 width = 0;
		u32 height = 0;
	};

	DrawCommand() {}
	DrawCommand(Type newType)
		: type(newType)
	{
	}

	Type type = Type::None;

	union CmdData
	{
		CmdDrawRect drawRect;
		CmdDrawQuad drawQuad;
		CmdDrawLine drawLine;
		CmdDrawPolyLine drawPolyLine;
		CmdDrawText drawText;
		CmdDrawImageBordered drawImageBordered;
		CmdDrawQuad4Colors drawQuad4Colors;
		CmdDrawTriangle drawTriangle;
		CmdSetTexture setTexture;
		RenderCallback callback;
		Rect clipRect;
		bool clipToParent;
		bool popClipRect = false;
		Rgba32 color;
		struct Font* font;
		TextStyle textStyle;
		LineStyle lineStyle;
		FillStyle fillStyle;
	} data;

	DrawCommand(const DrawCommand& other)
	{
		*this = other;
	}

	DrawCommand& operator = (const DrawCommand& other)
	{
		if (this == &other)
			return *this;

		type = other.type;

		switch (type)
		{
		case Type::DrawRect:
			data.drawRect = other.data.drawRect;
			break;
		case Type::DrawQuad:
			data.drawQuad = other.data.drawQuad;
			break;
		case Type::DrawQuad4Colors:
			data.drawQuad4Colors = other.data.drawQuad4Colors;
			break;
		case Type::DrawImageBordered:
			data.drawImageBordered = other.data.drawImageBordered;
			break;
		case Type::DrawLine:
			data.drawLine = other.data.drawLine;
			break;
		case Type::DrawPolyLine:
			data.drawPolyLine = other.data.drawPolyLine;
			break;
		case Type::DrawText:
			data.drawText = other.data.drawText;
			break;
		case Type::DrawSolidTriangle:
			data.drawTriangle = other.data.drawTriangle;
			break;
		case Type::ClipRect:
			data.clipRect = other.data.clipRect;
			break;
		case Type::SetTexture:
			data.setTexture = other.data.setTexture;
			break;
		case Type::SetColor:
		case Type::ClearBackground:
			data.color = other.data.color;
			break;
		case Type::SetFont:
			data.font = other.data.font;
			break;
		case Type::SetTextStyle:
			data.textStyle = other.data.textStyle;
			break;
		case Type::SetLineStyle:
			data.lineStyle = other.data.lineStyle;
			break;
		case Type::SetFillStyle:
			data.fillStyle = other.data.fillStyle;
			break;
		case Type::Callback:
			data.callback = other.data.callback;
			break;
		default:
			break;
		}

		return *this;
	}
};

struct TextLineState
{
	u32 start = 0;
	u32 length = 0;
};

struct TranslationLanguage
{
	std::string code;
	std::string name;
	std::unordered_map<std::string, std::string> labels;
};

struct TranslationState
{
	static const u32 resultBufferCount = 8;

	std::string folder;
	std::vector<TranslationLanguage> languages;
	i32 currentLanguageIndex = -1;
	u32 resultBufferIndex = 0;
	std::string resultBuffers[resultBufferCount];
};

struct SameLineState
{
	bool enabled = false;
	bool wasEnabled = false;
	f32 spacing = 5;
	f32 nextSpacing = 0;
	f32 maxHeight = 0;
	Point currentPosition;
	f32 lastLineWidth = 0;
};

struct SameLineGroupState
{
	bool active = false;
	u32 widgetCount = 0;
	u32 currentWidget = 0;
	f32 widgetWidth = 0;
	f32 savedLayoutWidth = 0;
	f32 startX = 0;
	f32 startY = 0;
};

struct TintState
{
	Color color[(i32)TintColorType::Count];
	TintColorOpType op[(i32)TintColorType::Count] = { TintColorOpType::None };
};

struct WidgetBoolState
{
	u32 lastUsedFrame = 0;
	bool value = false;
};

struct ComboSliderElementState
{
	bool hovered = false;
	bool pressed = false;
	bool clicked = false;
};

struct ComboSliderFallback
{
	f32 value = 0;
	bool touched = false;
};

struct ComboSliderState
{
	static const size_t maxTextSize = 1024;

	f32 currentValue = 0;
	f32 editHeight = 0; // total widget height to keep while editing the value as text
	bool mouseWasDown = false;
	bool dragging = false;
	bool editingText = false;
	bool clickedToEditText = false;
	Point dragLastMousePos;
	Point hiddenCursorPos;
	char text[maxTextSize] = {0};
	WidgetId newId = 0;
	WidgetId id = 0;
	bool requestChangeToOtherComboSlider = false;
	std::unordered_map<WidgetId, ComboSliderElementState> elementStates;
	std::unordered_map<WidgetId, ComboSliderFallback> fallbacks;
	WidgetId pressedElementId = 0;
};

struct VectorEditorState
{
	bool draggingValue = false;
	Point lastMousePos;
	Point hiddenCursorPos;
	WidgetId draggedId = 0;
	WidgetId draggedEditorId = 0;
	static const size_t maxStrSize = 50;
	char strX[maxStrSize] = { 0 };
	char strY[maxStrSize] = { 0 };
	char strZ[maxStrSize] = { 0 };
	char strW[maxStrSize] = { 0 };
	WidgetId editingIndeterminateEditor = 0;
	bool editingIndeterminate[4] = { false, false, false, false };
	char indeterminateText[4][maxStrSize] = {};
	f32 colWidthsPRS[6];

	VectorEditorState()
	{
		colWidthsPRS[0] = 14;
		colWidthsPRS[1] = -1;
		colWidthsPRS[2] = 14;
		colWidthsPRS[3] = -1;
		colWidthsPRS[4] = 14;
		colWidthsPRS[5] = -1;
	};
};

struct ThemeElement
{
	struct State
	{
		Font* font = nullptr;
		Color color = Color::white;
		Color textColor = Color::white;
		u32 border = 0;
		Image* image = nullptr;
		f32 width = 0;
		f32 height = 0;
		TextShadow textShadow;
	};

	struct Style
	{
		State states[(u32)WidgetStateType::Count];
		std::unordered_map<std::string, std::string> parameters;
		std::unordered_map<std::string, f32> cachedFloatParameters;
		std::unordered_map<std::string, Color> cachedColorParameters;

		f32 getParameter(const std::string& name, f32 defaultValue)
		{
			auto iter = cachedFloatParameters.find(name);

			// if not found, search it in the parameters and cache the value
			if (iter == cachedFloatParameters.end())
			{
				auto iter2 = parameters.find(name);

				if (iter2 != parameters.end())
				{
					f32 val = atof(iter2->second.c_str());
					cachedFloatParameters[name] = val;
					return val;
				}

				return defaultValue;
			}

			return iter->second;
		}

		Color getColorParameter(const std::string& name, const Color& defaultValue = Color::white)
		{
			auto iter = cachedColorParameters.find(name);

			// if not found, search it in the parameters and cache the value
			if (iter == cachedColorParameters.end())
			{
				auto iter2 = parameters.find(name);

				if (iter2 != parameters.end())
				{
					Color c = colorFromText(iter2->second.c_str());
					cachedColorParameters[name] = c;
					return c;
				}

				return defaultValue;
			}

			return iter->second;
		}
	};

	std::unordered_map<std::string, Style> styles;
	Style* currentStyle = nullptr;

	inline void setDefaultStyle() { currentStyle = &styles["default"]; }
	inline void validateCurrentStyle() { if (!currentStyle) setDefaultStyle(); }
	inline void setStyle(const char* styleName)
	{
		auto iter = styles.find(styleName);

		if (iter != styles.end())
			currentStyle = &iter->second;
		else
		{
			if (!currentStyle)
				if (!styles.empty()) currentStyle = &styles.begin()->second;
		}
	}
	inline State& getState(WidgetStateType stateType) { validateCurrentStyle(); return currentStyle->states[(u32)stateType]; }
	inline State& normalState() const { const_cast<ThemeElement*>(this)->validateCurrentStyle(); return currentStyle->states[(u32)WidgetStateType::Normal]; }
	inline State& focusedState() const { const_cast<ThemeElement*>(this)->validateCurrentStyle(); return currentStyle->states[(u32)WidgetStateType::Focused]; }
	inline State& pressedState() const { const_cast<ThemeElement*>(this)->validateCurrentStyle(); return currentStyle->states[(u32)WidgetStateType::Pressed]; }
	inline State& hoveredState() const { const_cast<ThemeElement*>(this)->validateCurrentStyle(); return currentStyle->states[(u32)WidgetStateType::Hovered]; }
	inline State& disabledState() const { const_cast<ThemeElement*>(this)->validateCurrentStyle(); return currentStyle->states[(u32)WidgetStateType::Disabled]; }
	inline State& getStyleState(const char* styleName, WidgetStateType stateType) { return styles[styleName].states[(u32)stateType]; }
	inline State& styleNormalState(const char* styleName) { return styles[styleName].states[(u32)WidgetStateType::Normal]; }
};

enum class LayoutType
{
	Generic,
	Vertical,
	Columns,
	Column,
	ScrollView
};

struct LayoutState
{
	LayoutState() {}
	LayoutState(LayoutType newType)
		: type(newType)
	{}

	LayoutType type = LayoutType::Vertical;
	WidgetId id = 0;
	Point savedPosition = { 0, 0 };
	SameLineState savedSameLine;
	SameLineGroupState savedSameLineGroup;
	f32 width = 0;
	f32 height = 0;
};

struct WidgetState
{
	WidgetId focusedId = 0;
	WidgetId prevFocusableId = 0;
	WidgetId nextFocusableId = 0;
	WidgetId hoveredId = 0;
	WidgetId captureId = 0;
	f32 width = 0; // if 0 then it will be automatically computed, usually the parent container width
	f32 nextWidth = 0; // if set, will be applied to the next widget
	f32 customWidth = 0;
	f32 nextHeight = 0; // if set, will be applied to the next widget
	bool hasNextWidth = false; // whether nextWidth is set
	bool hasCustomWidth = false;
	bool hasNextHeight = false; // whether nextHeight is set
	bool disabled = false;
	bool pressed = false;
	bool visible = true;
	bool clicked = false;
	bool doubleClicked = false;
	bool hovered = false;
	bool focused = false;
	bool changeEnded = false;
	bool focusable = false; // whether the current widget can receive keyboard focus
	bool nextFocusable = false; // whether the next widget can receive keyboard focus
	bool hasNextFocusable = false; // whether widgetSetNextFocusable was called for the next widget
	bool nextFocused = false; // whether widgetSetNextFocused was called for the next widget
	bool nextDisabled = false; // whether the next widget will be disabled
	Rect rect;
	Rect hoveredWidgetRect;
	Rect focusedWidgetRect;
	WidgetId focusedScrollViewId = 0;
	WidgetType hoveredType = WidgetType::None;
};

struct MenuWidgetState
{
	bool isSubMenu = false;
	Point startPosition;
	Rect lastItemRect;
	bool active = false;
	bool activatedNow = false;
	WidgetId id = 0;
	size_t hoveredItemIndex = ~0;
	size_t selectedItemIndex = ~0;
	size_t itemCount = 0;
	Point size;
};

struct TableColumnState
{
	f32 width = 100.0f;
	f32 specifiedSize = 0.0f; // user-specified size in ui units, values between 0 and 1 are fill weights
	f32 minWidth = 10.0f;
	bool isFillRemaining = false; // if true, this column fills the remaining space
	bool isStretchable = true; // if true, this column participates in auto-stretch
	bool userResized = false; // true after the user manually resized the column
	TableColumnFlags flags = TableColumnFlags::None;
};

struct TablePersistentState
{
	TablePersistentState();
	~TablePersistentState();

	std::vector<TableColumnState> columns;
	bool initialized = false;

	// Resizing state
	bool resizingColumn = false;
	u32 resizingColumnIndex = ~0;
	f32 resizeStartX = 0;
	f32 resizeStartWidth = 0;
	// the neighbouring column that absorbs the resize delta, so the dragged
	// boundary follows the mouse while the rest of the columns stay put
	u32 resizeAbsorbIndex = ~0;
	f32 resizeAbsorbStartWidth = 0;
	struct DrawCmdLayerSplitter* splitter = nullptr;
	Point scrollViewScrollPos;
	f32 lastHeight = 0; // final table height from the previous frame, used for resize hit testing
	f32 lastHeaderHeight = 0; // header height from the previous frame, used for resize hit testing
	f32 lastBodyStartY = 0; // body start from the previous frame, used for resize hit testing
	f32 lastBodyContentStartY = 0; // scrolled body content origin from the previous frame
	// row bands and colspan boundaries from the previous frame, used to skip resize
	// handles covered by merged cells before the cell widgets get the mouse event
	std::vector<f32> lastRowSeparators;
	std::vector<std::vector<u32>> lastRowColspanBoundaries;
	std::vector<u32> lastHeaderColspanBoundaries;
};

struct BoxState
{
	f32 width = 0.0f;
	ThemeElement::State* themeWidgetElementState = nullptr;
	Color themeElementColorTint;
	Point savedPadding;
	f32 customHeight = 0.0f;
	bool disabled = false;
};

struct TableState
{
	TablePersistentState* persistent = nullptr;
	u32 currentColumn = 0;
	WidgetId id = 0;
	bool disabled = false;
	std::string idString; // the caller id, used to scope the internal scroll view id
	Rect headerRect;
	Rect tableRect;
	f32 innerWidth = 0;
	f32 innerHeight = 0;
	f32 borderInset = 0; // 1px inset for the outer border when borders are drawn
	bool hasTableClip = false;

	// dynamic layout state
	bool isInHeader = false;
	u32 currentRow = 0;
	f32 currentRowY = 0;
	Color currentRowColor;
	bool currentRowColorSet = false;
	TableFlags flags = TableFlags::None;
	f32 currentMaxRowHeight = 0;
	f32 rowStartY = 0;
	f32 cellStartY = 0;
	f32 rowHeight = 0;
	// the current cell rectangle in screen pixels and its column span
	f32 currentCellX = 0;
	f32 currentCellWidth = 0;
	u32 currentCellSpan = 1;
	std::vector<f32> rowSeparators;
	// column boundaries covered by a colspan cell, one entry per body row band
	// (indexed like rowSeparators); each entry holds the column indices whose
	// left vertical line is suppressed for that row
	std::vector<std::vector<u32>> rowColspanBoundaries;
	// same as rowColspanBoundaries but for the single header band
	std::vector<u32> headerColspanBoundaries;
	struct CellColorRequest
	{
		f32 x;
		f32 width;
		Color color;
	};
	std::vector<CellColorRequest> cellColorRequests;
	f32 bodyStartY = 0.0f;
	f32 bodyContentStartY = 0.0f;
	bool isClipping = false;
	f32 savedLayoutWidth = 0.0f;
	bool needsScrollViewStart = false;
	f32 scrollViewBaseX = 0.0f;
};

struct PopupState
{
	f32 width = 0;
	f32 height = 0;
	WidgetId id = 0;
	PopupFlags flags = PopupFlags::None;
	Point position;
	Point moveOffset;
	WidgetElementId widgetElementId = WidgetElementId::PopupBody;
	bool alreadyClickedOnSomething = false;
	bool alreadyClosedWithEscape = false;
	bool active = false;
	bool disabled = false;
	Rect savedWidgetRect;
	u32 lastUsedFrame = 0; // the last frame this popup was begun, used to drop popups that stop being drawn
	i32 oldZOrder = 0;
	bool startedToDrag = false;
	bool draggingPopup = false;
	bool opened = false;
	HNativeWindow ownerWindow = 0;
	Point dragDelta, lastMouseDownPoint;
	Point lastMousePoint;
	std::vector<u32> savedSameLineInfoIndexStack;
	bool layerIncremented = false;
	size_t drawCmdStart = 0;
	bool discardDrawCommands = false;
	WidgetId lastFocusedId = 0;
	WidgetId lastCaptureId = 0;
	WidgetId lastTextInputId = 0;
	WidgetId lastMultilineInputId = 0;
	WidgetId beginFocusedId = 0;
	WidgetId beginCaptureId = 0;
	WidgetId beginTextInputId = 0;
	WidgetId beginMultilineInputId = 0;
};

struct CircularSliderState
{
	Point lastMousePos;
	Point hiddenCursorPos;
	WidgetId id = 0;
	bool isFine = false;
};

struct TooltipState
{
	Point position;
	f32 timer = 0;
	f32 resetTimer = 10;
	f32 delayToShow = 1.0f;
	f32 delayToShowConsecutive = 0.5f;
	WidgetId id = 0;
	WidgetId lastId = 0;
	bool show = false;
	bool wasShown = false;
	bool customPopupStarted = false;
	bool closeTooltipPopup = false;
	bool customPopupOpen = false;
	bool ctrlDown = false;
	f32 offsetFromCursor = 18.0f;
};

struct ScrollToItemBounds
{
	f32 min; // start (top / left) in content space
	f32 max; // end   (bottom / right) in content space
};

struct ScrollbarState
{
	f32 scrollOffset; // authoritative
	f32 scrollMax;    // max(0, contentSize - viewSize)
	bool draggingThumb = false;
	Point dragDelta;
	bool wasVisible = false;
};

struct ScrollViewState
{
	ScrollbarState vertical;
	ScrollbarState horizontal;
	Point scrollOffset;
	Point appliedScrollOffset;
	Point lastMousePos;
	bool pendingScrollToWidget = false;
	ScrollToItemBounds pendingScrollBoundsY;
	ScrollToItemBounds pendingScrollBoundsX;
	ScrollToItemSnapMode pendingScrollMode = ScrollToItemSnapMode::Minimal;

	// Transient layout data (reset/set every frame in scrollViewBegin)
	WidgetId id = 0;
	Rect rect;
	f32 height = 0.0f;
	Point virtualSize;
	ScrollViewFlags flags = ScrollViewFlags::None;
	bool disabled = false;
};

struct TextMarker
{
	enum class Type
	{
		Normal,
		Color,
		Underline,
		Bold,
		Italic,
		BoldItalic,
		Link,
		BreakLine
	};

	TextMarker() {}
	Type type = Type::Normal;
	u32 start = 0;
	bool isEnd = false;
	u32 userData = 0;
	f32 x = 0, y = 0;
	u32 line = 0;
};

struct DockTabGroupState
{
	f32 tabWidth = 90;//TODO: externalize
	bool forceSqueezeTabs = false;
	f32 forceTabWidth = 0.f;
	f32 sideSpacing = 20;
};

struct DropdownState
{
	bool active = false;
	WidgetId id = 0;
	u32 lastUsedFrame = 0;
};

struct SliderState
{
	bool draggingKnob = false;
	Point dragDelta;
};

struct Window
{
	struct DockNode* dockNode = nullptr;
	std::string id, title;
	HImage image = 0;
	Rect tabRect, clientRect;
	WindowFlags flags = WindowFlags::None;
	Point fixedSize = { 0, 0 };
	bool dockingNow = false;
};

struct DockingState
{
	~DockingState();

	// the place a hidden window was docked in, used to recreate its dock node when
	// the window is shown again, since closing the last window of a node removes it
	struct HiddenWindowSlot
	{
		DockNodeId parentNodeId = 0;
		u32 index = 0;
		f32 fraction = 0.5f; // the size of the removed node relative to its parent
		bool verticalParent = false; // the parent was a vertical split
		bool floating = false; // the node belonged to a floating native window tree
	};

	struct PendingHiddenWindow
	{
		struct DockNode* node = nullptr;
		u32 tabIndex = 0;
		size_t selectedTabIndex = 0;
	};

	std::unordered_map<HNativeWindow, struct DockNode*> rootNativeWindowDockNodes;
	std::unordered_map<std::string, Window*> windows;
	std::unordered_map<Window*, PendingHiddenWindow> pendingHideWindows;
	std::unordered_map<struct DockNode*, std::vector<Window*>> pendingHideOrders;
	std::unordered_set<Window*> windowsToDelete;
	std::unordered_set<DockNode*> dockNodesToDelete;
	std::unordered_set<HNativeWindow> nativeWindowsToDelete;
	std::unordered_map<std::string /*window name*/, Rect> closedWindowsRects;
	std::unordered_set<std::string /*window id*/> hiddenWindows;
	std::unordered_map<std::string /*window id*/, HiddenWindowSlot> hiddenWindowSlots;
	std::unordered_map<std::string /*window name*/, DockNodeId> windowsDockNodeAssignments;
	std::unordered_map<DockNodeId, DockNode*> dockNodeIdsMap;
	DockNodeId dockAreaNodeId = 0; /// when set, windows can only be docked inside this node subtree
	DockNode* currentDockNode = nullptr;
	Window* focusedWindow = nullptr;
	bool closeWindow = false;
	bool dragStarted = false;
	HNativeWindow dragIndicatorNativeWindow = nullptr;
	DockNode* resizingNode = nullptr;
	DockNode* lastHoveredNode = nullptr;
	DockNode* hoveredNode = nullptr;
	DockType dockType = DockType::None;
	DockNode* dockToNode = nullptr;
	Point lastMousePosSinceMouseDown;
	Point lastMousePos;
	Point mouseDragDelta;
	Rect dragRect;
	bool drawingWindowTabs = false;
	Window* dragWindow = nullptr;
	Point dragWindowMouseDelta;
	DockNodeId nextDockNodeId = 1;
	Rect hitBoxLeft;
	Rect hitBoxRight;
	Rect hitBoxTop;
	Rect hitBoxBottom;
	Rect hitBoxTabs;
	Rect hitBoxTabsBar;
	Rect hitBoxRootLeft;
	Rect hitBoxRootRight;
	Rect hitBoxRootTop;
	Rect hitBoxRootBottom;
	bool isHitBoxLeftHovered = false;
	bool isHitBoxRightHovered = false;
	bool isHitBoxTopHovered = false;
	bool isHitBoxBottomHovered = false;
	bool isHitBoxTabsHovered = false;
	bool isHitBoxTabsBarHovered = false;
	bool isHitBoxRootLeftHovered = false;
	bool isHitBoxRootRightHovered = false;
	bool isHitBoxRootTopHovered = false;
	bool isHitBoxRootBottomHovered = false;
};

struct DragDropState
{
	bool draggingIntent = false;
	bool dragging = false;
	bool begunDragging = false;
	bool dropped = false;
	bool allowDrop = false;
	bool foundDropTarget = false;
	WidgetId id = 0;
	Point lastMousePos;
	HMouseCursor dropAllowedCursor = 0;
	void* dragObject = nullptr;
	u32 dragObjectType = 0;
};

enum class OverlayToolbarElementType
{
	Button,
	Toggle,
	Dropdown,
	Separator,
	Space,
	Grip,
};

struct OverlayToolbarElement
{
	OverlayToolbarElementType type = OverlayToolbarElementType::Button;
	std::string id;
	std::string label;
	std::string tooltip;
	HImage icon = nullptr;
	HImage iconOn = nullptr;
	void (*onClick)() = nullptr;
	bool* toggleValue = nullptr;
	void (*onToggle)(bool) = nullptr;
	const char** items = nullptr;
	u32 itemCount = 0;
	i32* selectedIndex = nullptr;
	void (*onSelect)(i32) = nullptr;
	bool visible = true;
	bool enabled = true;
	Rect rect;
};

struct OverlayToolbar
{
	std::string id;
	std::string title;
	OverlayDockZone dockZone = OverlayDockZone::Floating;
	OverlayToolbarLayout layout = OverlayToolbarLayout::Horizontal;
	bool collapsed = false;
	bool visible = true;
	u32 lastBegunFrame = 0;
	bool dragging = false;
	std::vector<OverlayToolbarElement> elements;
	u32 stripOrder = 0;
	bool snapToEnd = false;
	Rect rect;
	Point floatingPosition;
	Point floatingLastGetPosition;
	Point floatingEdgeOffset;
	bool floatingAnchorRight = false;
	bool floatingAnchorBottom = false;
	bool floatingEdgeOffsetValid = false;
	Point dragStartToolbarPos;
	Point dragStartMousePos;
	bool showDockPreview = false;
	OverlayDockZone previewDockZone = OverlayDockZone::Floating;
	bool dragPositionUpdated = false;
	bool snapToGrid = false;
	f32 gridSize = 0;
	bool useCustomSize = false;
	Point customSize;
	OverlayDockZone lastRequestedDockZone = OverlayDockZone::None;
	std::string openDropdownId;
	Rect openDropdownRect;

	// content scrolling when the toolbar is smaller than its elements
	f32 scrollOffset = 0;
	f32 scrollMax = 0;
	bool scrollHorizontal = false;
	bool scrollVertical = false;
	Rect scrollBackRect;
	Rect scrollForwardRect;
};

struct VirtualListContentState
{
	Point lastPosition;
	u32 totalRowCount = 0;
	f32 itemHeight = 0;
	f32 totalHeight = 0; // <- added: reserve total virtual height for measured/variable lists
	i64 pendingScrollToIndex = -1; // If requested before measurement, store the index to scroll to after measurement
	ScrollToItemSnapMode pendingScrollToMode = ScrollToItemSnapMode::Minimal;
};

struct ColorPickerState
{
	u32 draggingElementId = ~0;
	Color currentHsv;
	Color currentRgb;
	Color oldColor;
	Color popupColor; // temporary color edited by a popup with apply buttons
	i32 intR, intG, intB, intA;
	static const u32 maxHexColorSize = 9;
	char hexColor[maxHexColorSize] = {0};
	std::unordered_map<WidgetId, std::string> hexColors;
	WidgetId currentEditingId = 0;
};

struct DateTimePickerState
{
	static const u32 yearItemCount = 201;

	i32 viewYear = 0;
	i32 viewMonth = 0;
	i32 yearItemsFirst = 0;
	bool yearItemsInitialized = false;
	char yearItems[yearItemCount][5] = {};
	DateTime popupValue;
};

struct AnimationEditorKeyDragItem
{
	i32 channel = -1;
	i32 key = -1;
	f32 time = 0;
	f32 value[4] = { 0, 0, 0, 0 };
	bool leftSide = false;
};

struct AnimationEditorWidgetState
{
	AnimationEditorState* state = nullptr;

	enum class DragType
	{
		None,
		Playhead,
		Keys,
		BoxSelect,
		Pan,
		TangentIn,
		TangentOut,
		ChannelResize,
		ChannelScroll,
	};

	DragType dragType = DragType::None;
	MouseButton dragButton = MouseButton::Left;
	i32 dragChannel = -1;
	i32 dragKey = -1;
	i32 dragComponent = -1;
	Point dragStartMouse;
	f32 dragStartTime = 0;
	f32 dragStartValue = 0;
	f32 dragValueMin = 0;
	f32 dragValueMax = 1;
	f32 panStartScrollTime = 0;
	f32 panStartValueMin = 0;
	f32 panStartValueMax = 1;
	f32 dragStartEndTime = 0;
	f32 channelListWidth = 0;
	f32 dragStartChannelScroll = 0;
	bool wasAutoValueRange = true;
	bool valueRangeModeInitialized = false;
	Point boxStart;
	Point boxEnd;
	f32 pushAppliedDelta = 0;
	f32 dragLastRawDelta = 0;
	std::vector<AnimationEditorKeyDragItem> dragItems;
	std::vector<AnimationEditorKeyDragItem> dragStartItems;
	std::vector<AnimationEditorKeyDragItem> rippleItems;
	std::vector<AnimationEditorKeyDragItem> dragStartRippleItems;
	std::vector<AnimationEditorChannel> dragStartChannels;
};

struct SequencerSegmentDragItem
{
	i32 track = -1;
	i32 segment = -1;
	f32 start = 0;
	f32 end = 0;
};

struct SequencerWidgetState
{
	enum class DragType
	{
		None,
		Playhead,
		Segments,
		SegmentResizeLeft,
		SegmentResizeRight,
		BoxSelect,
		Pan,
		TrackResize,
		TrackScroll,
	};

	DragType dragType = DragType::None;
	MouseButton dragButton = MouseButton::Left;
	i32 dragTrack = -1;
	i32 dragSegment = -1;
	Point dragStartMouse;
	f32 dragStartTime = 0;
	f32 panStartScrollTime = 0;
	f32 trackListWidth = 0;
	f32 dragStartTrackScroll = 0;
	Point boxStart;
	Point boxEnd;
	i32 pressedToolbarButton = -1;
	f32 snapGuideTime = FLT_MAX;
	f32 pushAppliedDelta = 0;
	f32 dragLastRawDelta = 0;
	f32 dragStartEndTime = 0;
	std::vector<SequencerSegmentDragItem> dragItems;
	std::vector<SequencerSegmentDragItem> dragStartItems;
	std::vector<SequencerTrack> dragStartTracks;
};

struct PerfProfilerWidgetState
{
	enum class DragType
	{
		None,
		Pan,
	};

	DragType dragType = DragType::None;
	MouseButton dragButton = MouseButton::Left;
	Point dragStartMouse;
	f32 dragStartViewStart = 0;
	f32 dragStartScrollY = 0;
	i32 pressedToolbarButton = -1;
};

struct FlowGraphNodeDragItem
{
	i32 node = -1;
	Point position;
};

struct FlowGraphWidgetState
{
	enum class DragType
	{
		None,
		Node,
		Pan,
		Link,
		BoxSelect,
		GroupResize,
		RightClick,
	};

	DragType dragType = DragType::None;
	i32 dragNode = -1;
	i32 resizeNode = -1;
	Point resizeStartMouse;
	Point resizeStartSize;
	i32 linkNode = -1;
	i32 linkSlot = -1;
	bool linkFromInput = false;
	bool createMenuOpen = false;
	bool createMenuJustOpened = false;
	Point createMenuPosition;
	Rect createMenuRect;
	Point createMenuScroll;
	char createMenuFilter[128] = { 0 };
	Point dragStartMouse;
	Point panStart;
	Point boxStart;
	Point boxEnd;
	i32 editingNode = -1;
	bool renameJustStarted = false;
	bool renameCancelled = false;
	char renameText[128] = { 0 };
	std::vector<i32> drawOrder;
	std::vector<FlowGraphNodeDragItem> dragNodes;
};

struct PlotSeries
{
	enum class Type
	{
		Line,
		Scatter,
		Stairs,
		Shaded,
		Bars,
		BarGroups,
		ErrorBars,
		Stems,
		InfiniteLines,
		Heatmap,
		Histogram,
		Digital,
		Text,
		Dummy
	};

	Type type = Type::Line;
	std::string label;
	const f32* xs = nullptr;
	const f32* ys = nullptr;
	const f32* errNeg = nullptr;
	const f32* errPos = nullptr;
	const f32* values = nullptr;
	const char* const* labels = nullptr;
	u32 count = 0;
	u32 itemCount = 0;
	u32 groupCount = 0;
	u32 rows = 0;
	u32 cols = 0;
	u32 bins = 0;
	f32 yReference = 0.0f;
	f32 barWidth = 0.67f;
	f32 groupWidth = 0.67f;
	f32 shift = 0.0f;
	f32 scaleMin = 0.0f;
	f32 scaleMax = 0.0f;
	f32 lineWidth = 1.0f;
	f32 markerSize = 0.0f;
	Point textPosition;
	std::string text;
	Color color = Color::white;
	bool horizontal = false;
	bool cumulative = false;
	bool hidden = false;
};

struct PlotWidgetState
{
	bool limitsInitialized = false;
	f32 xMin = 0.0f, xMax = 1.0f, yMin = 0.0f, yMax = 1.0f;
	bool autoFitX = true, autoFitY = true;
	PlotFlags flags = PlotFlags::None;
	PlotAxisFlags xFlags = PlotAxisFlags::None;
	PlotAxisFlags yFlags = PlotAxisFlags::None;
	std::string title, xLabel, yLabel;
	bool legendSetup = false;
	PlotLocation legendLocation = PlotLocation::NorthWest;
	PlotLegendFlags legendFlags = PlotLegendFlags::None;
	bool mouseTextSetup = false;
	PlotLocation mouseTextLocation = PlotLocation::SouthEast;
	std::unordered_map<std::string, bool> legendHidden;
	bool dragging = false;
	MouseButton dragButton = MouseButton::Left;
	Point dragStartMouse;
	f32 dragStartXMin = 0, dragStartXMax = 0, dragStartYMin = 0, dragStartYMax = 0;
	bool hovered = false;
	bool mouseInPlot = false;
	Point mousePlotPosition;
	Rect lastRect;
};

struct PlotBuildState
{
	bool active = false;
	WidgetId id = 0;
	Rect rect;
	PlotFlags flags = PlotFlags::None;
	PlotAxisFlags xFlags = PlotAxisFlags::None;
	PlotAxisFlags yFlags = PlotAxisFlags::None;
	std::string title, xLabel, yLabel;
	bool hasLimits = false;
	f32 xMin = 0.0f, xMax = 1.0f, yMin = 0.0f, yMax = 1.0f;
	PlotLimitsCond limitsCond = PlotLimitsCond::Once;
	bool legendSetup = false;
	PlotLocation legendLocation = PlotLocation::NorthWest;
	PlotLegendFlags legendFlags = PlotLegendFlags::None;
	bool mouseTextSetup = false;
	PlotLocation mouseTextLocation = PlotLocation::SouthEast;
	std::vector<PlotSeries> series;
};

struct Plot3DSeries
{
	enum class Type
	{
		Line,
		Scatter,
		Bars,
		Surface,
		Mesh,
		Text,
		Dummy
	};

	Type type = Type::Line;
	std::string label;
	const Point3* points = nullptr;
	const f32* heights = nullptr;
	const u32* indices = nullptr;
	u32 count = 0;
	u32 vertexCount = 0;
	u32 indexCount = 0;
	u32 rows = 0;
	u32 cols = 0;
	f32 lineWidth = 1.0f;
	f32 markerSize = 0.0f;
	f32 barSize = 0.3f;
	Point3 textPosition;
	std::string text;
	Color color = Color::white;
	bool wireframe = false;
	bool cullBackFaces = false;
	bool hidden = false;
};

struct Plot3DWidgetState
{
	enum class DragMode
	{
		None,
		Orbit,
		Pan
	};

	bool limitsInitialized = false;
	f32 xMin = -1, xMax = 1, yMin = -1, yMax = 1, zMin = -1, zMax = 1;
	bool autoFitX = true, autoFitY = true, autoFitZ = true;
	Plot3DFlags flags = Plot3DFlags::None;
	Plot3DAxisFlags xFlags = Plot3DAxisFlags::None;
	Plot3DAxisFlags yFlags = Plot3DAxisFlags::None;
	Plot3DAxisFlags zFlags = Plot3DAxisFlags::None;
	std::string title, xLabel, yLabel, zLabel;
	bool legendSetup = false;
	PlotLocation legendLocation = PlotLocation::NorthWest;
	PlotLegendFlags legendFlags = PlotLegendFlags::None;
	bool mouseTextSetup = false;
	PlotLocation mouseTextLocation = PlotLocation::SouthEast;
	std::unordered_map<std::string, bool> legendHidden;
	f32 yaw = 0.7f;
	f32 pitch = 0.45f;
	f32 zoom = 1.0f;
	Point pan = { 0, 0 };
	DragMode dragMode = DragMode::None;
	MouseButton dragButton = MouseButton::Left;
	Point dragStartMouse;
	f32 dragStartYaw = 0.0f;
	f32 dragStartPitch = 0.0f;
	Point dragStartPan;
	bool hovered = false;
	bool mouseInPlot = false;
	bool mousePositionValid = false;
	Point3 mousePlotPosition;
	Rect lastRect;
};

struct Plot3DBuildState
{
	bool active = false;
	WidgetId id = 0;
	Rect rect;
	Plot3DFlags flags = Plot3DFlags::None;
	Plot3DAxisFlags xFlags = Plot3DAxisFlags::None;
	Plot3DAxisFlags yFlags = Plot3DAxisFlags::None;
	Plot3DAxisFlags zFlags = Plot3DAxisFlags::None;
	std::string title, xLabel, yLabel, zLabel;
	bool hasLimits = false;
	f32 xMin = 0, xMax = 1, yMin = 0, yMax = 1, zMin = 0, zMax = 1;
	PlotLimitsCond limitsCond = PlotLimitsCond::Once;
	bool legendSetup = false;
	PlotLocation legendLocation = PlotLocation::NorthWest;
	PlotLegendFlags legendFlags = PlotLegendFlags::None;
	bool mouseTextSetup = false;
	PlotLocation mouseTextLocation = PlotLocation::SouthEast;
	std::vector<Plot3DSeries> series;
};

struct CustomFileDialogState
{
	static const u32 maxPathSize = 512;
	static const u32 maxFileNameSize = 256;
	static const u32 maxNewFolderNameSize = 256;

	std::string currentPath;               /// the path currently navigated in the dialog
	std::vector<CustomFileDialogEntry> entries;  /// the entries of the current path, listed by the callback
	i32 selectedIndex = -1;                /// the currently selected entry index
	char pathInput[maxPathSize] = { 0 };   /// the path edit text
	char fileName[maxFileNameSize] = { 0 };/// the file name edit text (Save mode)
	char newFolderName[maxNewFolderNameSize] = { 0 }; /// the new folder name edit text (New folder editor)
	Point scrollPos = { 0, 0 };            /// the entries list scroll offset
	std::string result;                    /// the last confirmed path
	u32 lastUsedFrame = 0;
	bool open = false;                     /// true if the dialog popup is open
	bool needsListing = true;              /// true if entries must be relisted on next frame
	bool listedFoldersOnly = false;        /// true if the current entries were listed in folders-only mode
	bool creatingFolder = false;           /// true while the "New folder" editor is open
};

struct MemoryStream
{
	enum class Mode
	{
		None,
		Read,
		Write
	};

	Mode currentMode = Mode::None;
	std::vector<u8> data;
	size_t currentOffset = 0;

	bool beginWrite();
	bool beginRead(const u8* data, size_t dataSize);
	void writeData(const u8* data, size_t dataSize);
	bool readData(u8* outData, size_t dataSize);
	template <typename Type> void write(const Type* data, size_t dataSize)
	{ writeData((u8*)data, dataSize); }
	template <typename Type> bool read(Type* data, size_t dataSize)
	{ return readData((u8*)data, dataSize); }
};

}
