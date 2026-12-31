#pragma once
#include <stdio.h>
#include <stdint.h>
#include <math.h>
#include <float.h>
#include <string.h>
#include <vector>
#include <string>
#include <initializer_list>

/*
------------------------------------------------------------------------------
	Horus UI
------------------------------------------------------------------------------
	Immediate Mode Graphical User Interface Library

	(C) All rights reserved 2016-2026 7thFACTOR Software - Nicusor Nedelcu (nekitu)
------------------------------------------------------------------------------
*/

#ifdef HUI_CUSTOM_CONFIG_FILE
#include HUI_CUSTOM_CONFIG_FILE
#endif

#ifndef HUI_NO_BASIC_TYPES
#ifndef HUI_NO_U8
typedef uint8_t u8;
#endif

#ifndef HUI_NO_U16
typedef uint16_t u16;
#endif

#ifndef HUI_NO_U32
typedef uint32_t u32;
#endif

#ifndef HUI_NO_U64
typedef uint64_t u64;
#endif

#ifndef HUI_NO_U128
typedef struct
{
	u64 data[2];
} u128;
#endif

#ifndef HUI_NO_I8
typedef int8_t i8;
#endif

#ifndef HUI_NO_I16
typedef int16_t i16;
#endif

#ifndef HUI_NO_I32
typedef int32_t i32;
#endif

#ifndef HUI_NO_I64
typedef int64_t i64;
#endif

#ifndef HUI_NO_I128
typedef struct
{
	i64 data[2];
} i128;
#endif

#ifndef HUI_NO_F32
typedef float f32;
#endif

#ifndef HUI_NO_F64
typedef double f64;
#endif

#endif

#ifdef HUI_STATIC
	#define HUI_API
	#define HUI_STRUCT_API
#else
#ifdef _WINDOWS
	#ifdef HUI_EXPORT
		#define HUI_API extern "C++" __declspec(dllexport)
		#define HUI_STRUCT_API __declspec(dllexport)
	#else
		#ifdef HUI_IMPORT
			#define HUI_API extern "C++" __declspec(dllimport)
			#define HUI_STRUCT_API __declspec(dllimport)
		#else
			#define HUI_API
			#define HUI_STRUCT_API
		#endif
	#endif
#else
	#ifdef HUI_EXPORT
		#define HUI_API __attribute__((dllexport))
		#define HUI_STRUCT_API __attribute__((dllexport))
	#else
		#ifdef HUI_IMPORT
			#define HUI_API __attribute__((dllimport))
			#define HUI_STRUCT_API __attribute__((dllimport))
		#else
			#define HUI_API
			#define HUI_STRUCT_API
		#endif
	#endif
#endif
#endif

#define HUI_SERVICES hui::contextGetSettings().services

/// Bit flag helper macro: creates a bitmask with the given bit set (1 << bit)
#define HUI_BIT(bit) (1<<bit)

/// Macro to enable bitwise flag operations for an enum type (uses u32 as underlying type)
/// Usage: HUI_ENUM_AS_FLAGS(MyEnum);
#define HUI_ENUM_AS_FLAGS(T)\
	HUI_ENUM_AS_FLAGS_EX(T, u32)

/// Macro to enable bitwise flag operations for an enum type with custom underlying type
/// Usage: HUI_ENUM_AS_FLAGS_EX(MyEnum, u32);
/// Provides: operator&, |, ^, ~, &=, |=, ^=, !, checkFlags, any, has, fromFlags
#define HUI_ENUM_AS_FLAGS_EX(T, enumBasicType) \
	inline T operator & (T x, T y) { return static_cast<T> (static_cast<enumBasicType>(x) & static_cast<enumBasicType>(y)); }; \
	inline T operator | (T x, T y) { return static_cast<T> (static_cast<enumBasicType>(x) | static_cast<enumBasicType>(y)); }; \
	inline T operator ^ (T x, T y) { return static_cast<T> (static_cast<enumBasicType>(x) ^ static_cast<enumBasicType>(y)); }; \
	inline T operator ~ (T x) { return static_cast<T> (~static_cast<enumBasicType>(x)); }; \
	inline T& operator &= (T& x, T y) { x = x & y; return x; }; \
	inline T& operator |= (T& x, T y) { x = x | y; return x; }; \
	inline T& operator ^= (T& x, T y) { x = x ^ y; return x; }; \
	inline bool operator !(T x) { return !(enumBasicType)(x); }; \
	inline bool checkFlags(T x) { return (enumBasicType)x != 0; }; \
	inline bool any(T x) { return (enumBasicType)x != 0; }; \
	inline bool has(T x, T y) { return ((enumBasicType)x & (enumBasicType)y) != 0; }; \
	inline enumBasicType fromFlags(T x) { return (enumBasicType)x; };

namespace hui
{
/// Helper to convert an integer to a flags enum type
template <typename T> inline T toFlags(int x) { return (T)x; };

/// Opaque handle to an image, loaded from a file or added to a theme
typedef void* HImage;
/// Opaque handle to a theme
typedef void* HTheme;
/// Opaque handle to a font created from a theme
typedef void* HFont;
/// Opaque handle to a widget element info in a theme
typedef void* HThemeWidgetElement;
/// Opaque handle to a native OS window
typedef void* HNativeWindow;
/// Opaque handle to a dock node in the window docking tree
typedef void* HDockNode;
/// Opaque handle to a custom OS mouse cursor
typedef void* HMouseCursor;
/// Opaque handle to a texture
typedef void* HTexture;
/// Opaque handle to a HorusUI context
typedef void* HContext;
/// Opaque handle to a file, opened with the file I/O services
typedef void* HFile;
/// Opaque handle to a font face
typedef void* HFontFace;
/// Opaque handle to an overlay toolbar
typedef void* HOverlayToolbar;
/// Opaque handle to a widget element in an overlay toolbar
typedef void* HOverlayToolbarWidget;
/// Opaque handle to a loaded Lottie animation
typedef void* HLottieAnimation;

/// A 32bit RGBA color
typedef u32 Rgba32;
/// An index of a tab in a tab group
typedef u32 TabIndex;
/// A glyph code of a character in a font
typedef u32 GlyphCode;
/// A unique id of a dock node in the window docking tree
typedef u64 DockNodeId;
/// A unique id of a widget, use it to identify widgets in the same window and in the same id scope
typedef u64 WidgetId;
/// A string of font glyph codes
typedef std::vector<GlyphCode> Utf32String;
/// Callback used by renderCallbackAdd, called when the UI is rendered
typedef void (*RenderCallback)(HNativeWindow wnd);

/// Horizontal align type, for text and images
enum class HAlignType
{
	Left,
	Right,
	Center
};

/// Vertical align type, for text and images
enum class VAlignType
{
	Top,
	Bottom,
	Center
};

/// The padding stack type, used with the padding functions
enum class PaddingType
{
	Layout,
	ScrollView,
	Widget,

	Count
};

/// Current supported widget types, used form themes
enum class WidgetType
{
	None,
	Custom,
	Window,
	Layout,
	Tooltip,
	Button,
	ButtonGroup,
	ImageButton,
	TextInput,
	MultilineTextInput,
	Slider,
	Progress,
	Image,
	Check,
	Radio,
	Label,
	Expandable,
	TreeNode,
	Popup,
	Dropdown,
	List,
	Selectable,
	Line,
	Space,
	ScrollView,
	MenuBar,
	Menu,
	TabGroup,
	Tab,
	Viewport,
	MsgBox,
	Box,
	ComboSlider,
	CircularSlider,
	ColorPicker,
	Table,
	Link,
	FlowGraph,
	Plot,
	Plot3D,
	Spinner,
	PerfProfiler,
	Toggle,
	AnimationEditor,
	Sequencer,
	Markdown,

	Count
};

/// Current supported widget element types, used for themes
enum class WidgetElementId
{
	None = 0,
	Custom,
	WindowBody,
	ButtonBody,
	ButtonGroupLeftBody,
	ButtonGroupMiddleBody,
	ButtonGroupRightBody,
	ImageButtonBody,
	ImageButtonDropDownArrow,
	CheckBody,
	CheckMark,
	CheckMarkIndeterminate,
	RadioBody,
	RadioMark,
	LineBody,
	LabelBody,
	ExpandableBody,
	ExpandableCollapsedArrow,
	ExpandableExpandedArrow,
	TreeNodeBody,
	TreeNodeCollapsedArrow,
	TreeNodeExpandedArrow,
	TextInputBody,
	TextInputCaret,
	TextInputSelection,
	TextInputSelectedText,
	TextInputDefaultText,
	TextInputFilterClearImage,
	MultilineTextInputBody,
	MultilineTextInputLineNumbers,
	MultilineTextInputCurrentLineHighlight,
	MultilineTextInputWordWrap,
	SliderBody,
	SliderBodyFilled,
	SliderKnob,
	ProgressBack,
	ProgressFill,
	TooltipBody,
	PopupBody,
	PopupBehind,
	DropdownBody,
	DropdownArrowBox,
	DropdownArrow,
	DropdownListBody,
	ScrollViewBody,
	ScrollViewScrollBarV,
	ScrollViewScrollThumbV,
	ScrollViewScrollBarH,
	ScrollViewScrollThumbH,
	TabGroupBody,
	TabBodyActive,
	TabBodyInactive,
	WindowHorizontalSplitter,
	WindowVerticalSplitter,
	WindowDockGuideAsTab,
	WindowDockGuideVerticalSplit,
	WindowDockGuideHorizontalSplit,
	MenuBarBody,
	MenuBarItem,
	MenuBody,
	MenuItemSeparator,
	MenuItemBody,
	MenuItemShortcut,
	MenuItemCheckMark,
	MenuItemNoCheckMark,
	SubMenuItemArrow,
	MessageBoxImageError,
	MessageBoxImageInfo,
	MessageBoxImageQuestion,
	MessageBoxImageWarning,
	SelectableBody,
	BoxBody,
	ComboSliderLeftButton,
	ComboSliderMiddleButton,
	ComboSliderRightButton,
	ComboSliderLeftArrow,
	ComboSliderRightArrow,
	ComboSliderRangeBar,
	CircularSliderBody,
	CircularSliderMark,
	CircularSliderValueDot,
	ColorPickerCheckers,
	ColorPickerBody,
	ColorPickerButtonBody,
	TableBody,
	TableHeaderBody,
	TableHeaderBodyLeft,
	TableHeaderBodyRight,
	LinkBody,
	FlowGraphBody,
	FlowGraphNodeBody,
	FlowGraphNodeHeader,
	FlowGraphInputSlot,
	FlowGraphOutputSlot,
	PlotBody,
	Plot3DBody,
	SpinnerBody,
	SpinnerTrack,
	PerfProfilerBody,
	ToggleBody,
	ToggleKnob,
	AnimationEditorBody,
	SequencerBody,
	MarkdownBody,

	Count
};

/// The state of a widget
enum class WidgetStateType
{
	Normal,
	Focused,
	Pressed,
	Hovered,
	Disabled,
	Unknown,

	Count
};

/// Mouse button type
enum class MouseButton
{
	Left = 0,
	Middle,
	Right,
	AuxButton1,
	AuxButton2,
	AuxButton3,
	AuxButton4,
	AuxButton5,
	None,

	Count
};

/// OS window flags
enum class NativeWindowFlags : u32
{
	NoInput = HUI_BIT(0),
	NoDecoration = HUI_BIT(1),
	Resizable = HUI_BIT(2)
};
HUI_ENUM_AS_FLAGS(NativeWindowFlags);

/// OS window state
enum class NativeWindowState
{
	Normal = 0,
	Minimized,
	Maximized,
	Hidden
};

/// File seek mode, used with the file I/O services
enum class FileSeekMode
{
	Set = 0,
	Current,
	End
};

/// Window flags
enum class WindowFlags : u32
{
	None = HUI_BIT(0),
	Transparent = HUI_BIT(1),
	CanClose = HUI_BIT(2),
	CanMove = HUI_BIT(3),
	CanResize = HUI_BIT(4),
	CanMinimize = HUI_BIT(5),
	Disabled = HUI_BIT(6),
	NoTab = HUI_BIT(7), /// window fills its dock node without a tab bar, useful for menus and toolbars
	NoResize = HUI_BIT(8), /// the dock node containing this window cannot be resized by the user
	NoPadding = HUI_BIT(9) /// window contents are laid out without the WindowBody padding, useful for menus and toolbars
};
HUI_ENUM_AS_FLAGS(WindowFlags);

/// Render layer type for a draw command
enum class DrawCmdLayerType : u32
{
	Normal = 0,
	Foreground,
	Overlay,
	Count
};

/// Image fit mode, used in the image widget
enum class ImageFitType
{
	None,
	KeepAspect,
	Stretch
};

/// Loading spinner animation styles, used in the spinner widget
enum class SpinnerStyle
{
	Arc, /// a rotating arc with a fading tail
	Dots, /// a ring of dots with a fading tail
	Bars, /// radial bars with a fading tail
	Pulse, /// expanding rings pulsing outwards
	Count
};

/// Text input modes for the textInput widget
enum class TextInputFlags : u32
{
	None = HUI_BIT(0),
	NumericOnly = HUI_BIT(1),
	HexOnly = HUI_BIT(2),
	Custom = HUI_BIT(3),
	AutoSelectAll = HUI_BIT(4),
	ShowClearButton = HUI_BIT(5), /// show the clear button while the text is not empty
	UnsignedOnly = HUI_BIT(6) /// accept only decimal digits, for unsigned numeric inputs
};
HUI_ENUM_AS_FLAGS(TextInputFlags);

/// Text input modes for the multiline textInput widget
enum class MultilineTextInputFlags : u32
{
	None = HUI_BIT(0),
	SpacesOnTab = HUI_BIT(1),
	LineNumbers = HUI_BIT(2),
	AutoSelectAll = HUI_BIT(3),
	HighlightCurrentLine = HUI_BIT(4),
	WordWrap = HUI_BIT(5)
};
HUI_ENUM_AS_FLAGS(MultilineTextInputFlags);

/// Various flags for the markdown widget
enum class MarkdownFlags : u32
{
	None = 0,
	Selectable = HUI_BIT(0) /// allow selecting and copying the rendered text
};
HUI_ENUM_AS_FLAGS(MarkdownFlags);

/// List selection mode
enum class ListSelectionMode
{
	Single,
	Multiple
};

/// Various flags for the selectable widget
enum class SelectableFlags : u32
{
	Normal = HUI_BIT(0),
	Checkable = HUI_BIT(1),
	Checked = HUI_BIT(2),
	Selected = HUI_BIT(3)
};
HUI_ENUM_AS_FLAGS(SelectableFlags);

/// Various flags for the tree node widget
enum class TreeNodeFlags : u32
{
	Normal = HUI_BIT(0),
	ToggleOnSelect = HUI_BIT(1),
	NoArrow = HUI_BIT(2) /// reserve the arrow space but do not draw or react to it, for leaf nodes
};
HUI_ENUM_AS_FLAGS(TreeNodeFlags);

/// Various flags for the table widget
enum class TableFlags : u32
{
	None = 0,
	// Layout / sizing
	FixedFit = HUI_BIT(0), /// reserved, not implemented
	Stretch = HUI_BIT(1), /// stretch the columns to fill the table width
	FixedSize = HUI_BIT(2), /// keep the table at the sum of the column widths instead of filling the layout width
	Borders = HUI_BIT(3), /// draw both the inner and outer borders
	BordersOuter = HUI_BIT(4), /// draw only the outer border
	BordersInner = HUI_BIT(5), /// draw only the inner borders
	AltRowBg = HUI_BIT(6), /// alternate the body row background colors
	ScrollX = HUI_BIT(7), /// reserved, not implemented
	Resizable = HUI_BIT(8), /// allow the user to resize the columns
	Reorderable = HUI_BIT(9), /// reserved, not implemented
	BordersV = HUI_BIT(10), /// draw only the vertical inner borders
	BordersH = HUI_BIT(11), /// draw only the horizontal inner borders
};
HUI_ENUM_AS_FLAGS(TableFlags);

/// Various flags for the scroll view widget
enum class ScrollViewFlags : u32
{
	None = 0,
	NoBorder = HUI_BIT(0),
	NoHorizontalScroll = HUI_BIT(1),
	NoPadding = HUI_BIT(2),
};
HUI_ENUM_AS_FLAGS(ScrollViewFlags);

/// How the scroll view aligns the target widget when it's scrolled to
enum class ScrollToItemSnapMode
{
	Minimal,
	AlignStart,
	AlignCenter,
	AlignEnd
};

/// Various flags for a table column
enum class TableColumnFlags : u32
{
	None = 0,
	Fixed = HUI_BIT(0), /// cannot be resized by the user, keeps its specified size
	FixedResize = HUI_BIT(1), /// can be resized by the user, but keeps its pixel width when other columns resize
	Stretch = HUI_BIT(2), /// resizes proportionally to fill the available space
};
HUI_ENUM_AS_FLAGS(TableColumnFlags);

/// When pushTint is called, specifies what element is color tinted
enum class TintColorType
{
	Body,
	Text,
	All,

	Count
};

/// When pushTint is called, specifies how is the tint color used on the widget elements
enum class TintColorOpType
{
	None,
	Multiply,
	Add,
	Subtract,
	Replace,
	Count
};

/// Key press codes
enum class KeyCode
{
	None,
	F1,
	F2,
	F3,
	F4,
	F5,
	F6,
	F7,
	F8,
	F9,
	F10,
	F11,
	F12,

	Num1,
	Num2,
	Num3,
	Num4,
	Num5,
	Num6,
	Num7,
	Num8,
	Num9,
	Num0,

	A,
	B,
	C,
	D,
	E,
	F,
	G,
	H,
	I,
	J,
	K,
	L,
	M,
	N,
	O,
	P,
	Q,
	R,
	S,
	T,
	U,
	V,
	W,
	X,
	Y,
	Z,

	NumLock,
	Scroll,
	NumPad1,
	NumPad2,
	NumPad3,
	NumPad4,
	NumPad5,
	NumPad6,
	NumPad7,
	NumPad8,
	NumPad9,
	NumPad0,
	Multiply,
	Add,
	Subtract,
	Minus,
	Insert,
	Divide,
	Decimal,
	Home,
	End,
	PgUp,
	PgDown,
	ArrowUp,
	ArrowDown,
	ArrowLeft,
	ArrowRight,
	LControl,
	RControl,
	LShift,
	RShift,
	LAlt,
	RAlt,
	Control,
	Shift,
	Alt,
	Tab,
	Space,
	Enter,
	PrintScr,
	Esc,
	CapsLock,
	LButton,
	MButton,
	RButton,
	Pause,
	Backspace,
	LWin,
	RWin,
	Apps,
	Delete,
	Apostrophe,
	Backslash,
	Period,
	Comma,
	Equals,
	LBracket,
	RBracket,
	Semicolon,
	Slash,
	Grave,

	Count
};

/// Key modifiers flags
enum class KeyModifiers : u32
{
	None = 0,
	Shift = HUI_BIT(0),
	Control = HUI_BIT(1),
	Alt = HUI_BIT(2),
	CapsLock = HUI_BIT(3)
};
HUI_ENUM_AS_FLAGS(KeyModifiers);

/// Mouse cursor type
enum class MouseCursorType
{
	Arrow,
	IBeam,
	Wait,
	CrossHair,
	ArrowWait,
	SizeNWSE,
	SizeNESW,
	SizeWE,
	SizeNS,
	SizeAll,
	No,
	HandPointing,
	Custom,

	Count
};

/// Slider drag direction modes
enum class SliderDragDirection
{
	Any,
	HorizontalOnly,
	VerticalOnly
};

/// Docking modes for the windows
enum class DockType
{
	None,
	Left, /// will dock window to left
	Right, /// will dock window to right
	Top, /// will dock window to top
	Bottom, /// will dock window to bottom
	AsTab, /// will dock window as full window in the window tabs bar
	Floating /// will undock window to a floating native window
};

/// Dock node split direction
enum class DockNodeSplitType
{
	Top,
	Bottom,
	Left,
	Right
};

/// The type of a saved dock node
enum class DockNodeType
{
	None, /// empty or unknown node
	Tabs, /// a leaf node holding windows as tabs
	Vertical, /// a split node laying out its children vertically
	Horizontal, /// a split node laying out its children horizontally
};

/// The way the docking guides and preview are drawn when docking
enum class DockingGuidesStyle
{
	/// Draw the docking preview as actual native windows that shape to the sides of dock nodes, wont draw the docking guides
	/// Works on Windows since we can make the dragged window pass-through events to windows below, doesnt work on Linux X11 or Wayland
	/// This mode is smoother visually, but only works on Windows
	NativeWindows,
	/// Draw the docking guides and preview inside the native windows, consistent across platforms, might be a bit flickery due to the mechanism of window dragging
	/// and updating the contents of the dragged window to match the dock indicators
	InsideNativeWindows,
	/// Only change the cursor to a special drag window cursor
	/// docking guides and preview are drawn inside the native window
	MouseCursorOnly,
	/// Automatically will choose a style based on the platform OS' capabilities
	Auto
};

/// Common message box images
enum class MessageBoxImage
{
	Error,
	Info,
	Question,
	Warning,
	Custom,

	Count
};

/// Message box flags, used for configure the messagebox and to get results
enum class MessageBoxButtons : u32
{
	None = 0,
	Ok = HUI_BIT(0),
	Cancel = HUI_BIT(1),
	Yes = HUI_BIT(2),
	No = HUI_BIT(3),
	Retry = HUI_BIT(4),
	Abort = HUI_BIT(5),
	ClosedByEscape = HUI_BIT(6), /// escape key closed the message box
	OkCancel = (u32)Ok | (u32)Cancel,
	YesNo = (u32)Yes | (u32)No,
	YesNoCancel = (u32)YesNo | (u32)Cancel
};
HUI_ENUM_AS_FLAGS(MessageBoxButtons);

/// Various flags for the context menu widget
enum class ContextMenuFlags
{
	None = 0
};
HUI_ENUM_AS_FLAGS(ContextMenuFlags);

/// Various flags for the popup widget
enum class PopupFlags : u32
{
	None = 0,
	FadeBackground = HUI_BIT(1), /// fade the contents behind the popup when shown
	Centered = HUI_BIT(2), /// center the popup to the native window
	BelowLastWidget = HUI_BIT(3), /// position the popup below last widget
	RightSideLastWidget = HUI_BIT(4), /// position the popup on right side of the last widget
	CustomPosition = HUI_BIT(5), /// use custom popup position
	SameLayer = HUI_BIT(6), /// internal: don't increment layer index
	TopMost = HUI_BIT(7), /// set to have this popup top most
	IsMenu = HUI_BIT(8), /// internal, when this popup is a menu
	LayerOnMouseInside = HUI_BIT(9), /// internal: acts as an upper input layer while the mouse is inside the popup bounds
	NoScale = HUI_BIT(10), /// don't scale the popup width by the current UI scale
	Modal = HUI_BIT(11) /// clicking outside does not close the popup; escape still does
};
HUI_ENUM_AS_FLAGS(PopupFlags);

/// Various flags for the color picker widget
enum class ColorPickerFlags : u32
{
	NoAlpha = HUI_BIT(0),
	Hdr = HUI_BIT(1),
	Float = HUI_BIT(2),
	PopupApplyButtons = HUI_BIT(3), /// show OK/Cancel buttons in color picker popup; changes only apply on OK
	ShowPalette = HUI_BIT(4) /// show default palette and optional custom color swatches
};
HUI_ENUM_AS_FLAGS(ColorPickerFlags);

/// Various flags for the date time picker widget
enum class DateTimePickerFlags : u32
{
	None = 0,
	ShowDate = HUI_BIT(0), /// show the date (calendar) part, when no ShowDate/ShowTime flag is set both parts are shown
	ShowTime = HUI_BIT(1), /// show the time part, when no ShowDate/ShowTime flag is set both parts are shown
	ShowSeconds = HUI_BIT(2), /// show the seconds field in the time part
	PopupApplyButtons = HUI_BIT(3) /// show OK/Cancel buttons in date time picker popup; changes only apply on OK
};
HUI_ENUM_AS_FLAGS(DateTimePickerFlags);

/// Various flags for the circular slider widget
enum class CircularSliderFlags : u32
{
	Normal = 0,
	ShowValueInCenter = HUI_BIT(0)
};
HUI_ENUM_AS_FLAGS(CircularSliderFlags);

/// A single entry of a custom file dialog listing, a file or a folder
struct HUI_STRUCT_API CustomFileDialogEntry
{
	std::string name;			/// the entry name (file or folder name)
	bool isDirectory = false;	/// true if the entry is a folder
};

/// Custom file dialog flags
enum class CustomFileDialogFlags : u32
{
	None = HUI_BIT(0),
	SaveFile = HUI_BIT(1),	/// show a file name edit box and the confirm button reads "Save"
	PickFolder = HUI_BIT(2)	/// pick a folder instead of a file
};
HUI_ENUM_AS_FLAGS(CustomFileDialogFlags);

/// Vector editor widget flags
enum class VectorEditorFlags : u32
{
	None = HUI_BIT(0),
	AutoSelectAll = HUI_BIT(1),
	IndeterminateX = HUI_BIT(2), /// the X component is indeterminate and shows the indeterminate text
	IndeterminateY = HUI_BIT(3), /// the Y component is indeterminate and shows the indeterminate text
	IndeterminateZ = HUI_BIT(4), /// the Z component is indeterminate and shows the indeterminate text
	IndeterminateW = HUI_BIT(5) /// the W component is indeterminate and shows the indeterminate text
};
HUI_ENUM_AS_FLAGS(VectorEditorFlags);

/// Callback used by the custom file dialog to list the contents of a path (a virtual file system).
/// The dialog calls this every time it needs the entries of the current path (when opened or navigated),
/// and the callback fills outEntries with the files and folders found in path
/// \param path the absolute path to list
/// \param outEntries the entries to fill with the path contents
/// \param userData the user data passed to customFileDialog
typedef void (*CustomFileDialogListCallback)(const char* path, std::vector<CustomFileDialogEntry>& outEntries, void* userData);

/// Callback used by the custom file dialog to create a folder inside the current path.
/// Return true when the folder was created; the dialog then navigates into the new folder.
/// When null, the dialog does not show the "New folder" button.
/// \param path the absolute current path of the dialog
/// \param folderName the name of the folder to create
/// \param userData the user data passed to customFileDialog
typedef bool (*CustomFileDialogCreateFolderCallback)(const char* path, const char* folderName, void* userData);

/// A 2D point
struct Point
{
	Point()
		: x(0.0f)
		, y(0.0f)
	{}

	Point(const Point& other)
	{
		x = other.x;
		y = other.y;
	}

	Point(f32 newX, f32 newY)
	{
		x = newX;
		y = newY;
	}

	Point(f32 value)
	{
		x = value;
		y = value;
	}

	inline f32 dot(const Point& other) const
	{
		return x * other.x + y * other.y;
	}

	f32 getDistance(const Point& other) const
	{
		f32 xx = x - other.x, yy = y - other.y;

		xx = xx * xx + yy * yy;

		if (xx <= 0.0f)
		{
			return 0.0f;
		}

		return (f32)sqrtf(xx);
	}

	inline void makeAbsolute()
	{
		x = fabs(x);
		y = fabs(y);
	}

	f32 getCos(const Point& other) const
	{
		f32 m = (x * x + y * y) * (other.x * other.x + other.y * other.y);

		if (m <= 0.0f)
		{
			return 0.0f;
		}

		return (f32)(x * other.x + y * other.y) / sqrtf(m);
	}

	void normalize()
	{
		f32 m = x * x + y * y;

		if (m <= 0.0f)
		{
			x = y = 0.0f;
			return;
		}

		m = sqrtf(m);
		x /= m;
		y /= m;
	}

	Point getNormalized() const
	{
		f32 m = x * x + y * y;
		Point value = *this;

		if (m <= 0.0f)
		{
			return Point();
		}

		m = sqrtf((f32)m);
		value.x /= m;
		value.y /= m;

		return value;
	}

	Point& normalizeTo(Point& to)
	{
		f32 m = x * x + y * y;

		if (m <= 0.0f)
		{
			return *this;
		}

		m = sqrtf(m);
		to.x = x / m;
		to.y = y / m;

		return *this;
	}

	Point getNegated() const
	{
		Point value = *this;

		value.x = -x;
		value.y = -y;

		return value;
	}

	inline void negate()
	{
		x = -x;
		y = -y;
	}

	inline Point& negateTo(Point& to)
	{
		to.x = -x;
		to.y = -y;

		return *this;
	}

	bool isOnLine(const Point& lineA, const Point& lineB, f32 tolerance = 0.0001) const
	{
		Point line = lineB - lineA;
		f32 length = line.getLength();

		if (length <= tolerance)
			return getDistance(lineA) <= tolerance;

		f32 cross = (x - lineA.x) * line.y - (y - lineA.y) * line.x;

		return fabsf(cross) <= tolerance * length;
	}

	inline bool isAlmosEqual(const Point& other, f32 tolerance = 0.001f) const
	{
		return fabsf(x - other.x) <= tolerance
			&& fabsf(y - other.y) <= tolerance;
	}

	inline f32 getLength() const
	{
		return sqrtf(x * x + y * y);
	}

	inline f32 getSquaredLength() const
	{
		return x * x + y * y;
	}

	void setLength(f32 length)
	{
		f32 oldLen = getLength();

		if (oldLen < 0.0001f)
		{
			oldLen = 0.0001f;
		}

		f32 l = length / oldLen;

		x *= l;
		y *= l;
	}

	inline Point& set(f32 newX, f32 newY)
	{
		x = newX;
		y = newY;

		return *this;
	}

	inline Point& clear()
	{
		x = y = 0.0f;

		return *this;
	}

	inline f32 operator [](int index) const
	{
		if (index == 0)
		{
			return x;
		}
		else if (index == 1)
		{
			return y;
		}

		return 0;
	}

	inline Point& operator += (const Point& value)
	{
		x += value.x;
		y += value.y;

		return *this;
	}

	inline Point& operator *= (const Point& value)
	{
		x *= value.x;
		y *= value.y;

		return *this;
	}

	inline Point& operator -= (const Point& value)
	{
		x -= value.x;
		y -= value.y;

		return *this;
	}

	inline Point& operator /= (const Point& value)
	{
		x /= value.x;
		y /= value.y;

		return *this;
	}

	inline Point& operator += (f32 value)
	{
		x += value;
		y += value;

		return *this;
	}

	inline Point& operator *= (f32 value)
	{
		x *= value;
		y *= value;

		return *this;
	}

	inline Point& operator -= (f32 value)
	{
		x -= value;
		y -= value;

		return *this;
	}

	inline Point& operator /= (f32 value)
	{
		x /= value;
		y /= value;

		return *this;
	}

	inline Point operator + (const Point& value) const
	{
		Point result;

		result.x = x + value.x;
		result.y = y + value.y;

		return result;
	}

	inline Point operator * (const Point& value) const
	{
		Point result;

		result.x = x * value.x;
		result.y = y * value.y;

		return result;
	}

	inline Point operator - (const Point& value) const
	{
		Point result;

		result.x = x - value.x;
		result.y = y - value.y;

		return result;
	}

	inline Point operator / (const Point& value) const
	{
		Point result;

		result.x = x / value.x;
		result.y = y / value.y;

		return result;
	}

	inline Point operator + (const f32 value) const
	{
		Point result;

		result.x = x + value;
		result.y = y + value;

		return result;
	}

	inline Point operator * (const f32 value) const
	{
		Point result;

		result.x = x * value;
		result.y = y * value;

		return result;
	}

	inline Point operator - (const f32 value) const
	{
		Point result;

		result.x = x - value;
		result.y = y - value;

		return result;
	}

	inline Point operator - () const
	{
		Point result;

		result.x = -x;
		result.y = -y;

		return result;
	}

	inline Point operator / (const f32 value) const
	{
		Point result;

		result.x = x / value;
		result.y = y / value;

		return result;
	}

	inline Point operator / (const size_t value) const
	{
		Point result;

		result.x = x / (f32)value;
		result.y = y / (f32)value;

		return result;
	}

	inline Point& operator = (const f32 value)
	{
		x = value;
		y = value;

		return *this;
	}

	inline Point& operator = (const i32 value)
	{
		x = (f32)value;
		y = (f32)value;

		return *this;
	}

	inline bool operator <= (const Point& other) const
	{
		return x <= other.x
			&& y <= other.y;
	}

	inline bool operator >= (const Point& other) const
	{
		return x >= other.x
			&& y >= other.y;
	}

	inline bool operator < (const Point& other) const
	{
		return x < other.x
			&& y < other.y;
	}

	inline bool operator > (const Point& other) const
	{
		return x > other.x
			&& y > other.y;
	}

	inline bool operator != (const Point& other) const
	{
		return x != other.x
			|| y != other.y;
	}

	inline Point& operator = (const Point& other)
	{
		x = other.x;
		y = other.y;

		return *this;
	}

	f32 x, y;
};

/// A 3D point
struct Point3
{
	Point3() {}
	Point3(f32 newX, f32 newY, f32 newZ)
		: x(newX), y(newY), z(newZ)
	{}

	Point3(f32 value)
		: x(value), y(value), z(value)
	{}

	inline Point3& set(f32 newX, f32 newY, f32 newZ)
	{
		x = newX;
		y = newY;
		z = newZ;
		return *this;
	}

	inline Point3& clear()
	{
		x = y = z = 0.0f;
		return *this;
	}

	inline f32 dot(const Point3& other) const
	{
		return x * other.x + y * other.y + z * other.z;
	}

	inline Point3 cross(const Point3& other) const
	{
		return {
			y * other.z - z * other.y,
			z * other.x - x * other.z,
			x * other.y - y * other.x
		};
	}

	inline f32 getLength() const
	{
		return sqrtf(x * x + y * y + z * z);
	}

	inline f32 getSquaredLength() const
	{
		return x * x + y * y + z * z;
	}

	inline Point3 getNormalized() const
	{
		f32 length = getLength();

		if (length <= 0.000001f)
			return Point3();

		return { x / length, y / length, z / length };
	}

	inline void normalize()
	{
		f32 length = getLength();

		if (length <= 0.000001f)
		{
			x = y = z = 0.0f;
			return;
		}

		x /= length;
		y /= length;
		z /= length;
	}

	inline Point3 operator + (const Point3& other) const { return { x + other.x, y + other.y, z + other.z }; }
	inline Point3 operator - (const Point3& other) const { return { x - other.x, y - other.y, z - other.z }; }
	inline Point3 operator * (const Point3& other) const { return { x * other.x, y * other.y, z * other.z }; }
	inline Point3 operator * (f32 value) const { return { x * value, y * value, z * value }; }
	inline Point3 operator / (f32 value) const { return { x / value, y / value, z / value }; }
	inline Point3 operator - () const { return { -x, -y, -z }; }
	inline Point3& operator += (const Point3& other) { x += other.x; y += other.y; z += other.z; return *this; }
	inline Point3& operator -= (const Point3& other) { x -= other.x; y -= other.y; z -= other.z; return *this; }
	inline Point3& operator *= (f32 value) { x *= value; y *= value; z *= value; return *this; }
	inline Point3& operator /= (f32 value) { x /= value; y /= value; z /= value; return *this; }

	f32 x = 0, y = 0, z = 0;
};

/// A 2D spline control point
struct SplineControlPoint
{
	enum class NodeType
	{
		Cusp,
		Smooth,
		Symmetrical
	};

	Point center;
	Point leftTangent;
	Point rightTangent;
	bool isLine = true;
	NodeType type = NodeType::Symmetrical;
};

/// The interpolation algorithm used when drawing a spline
enum class SplineType
{
	/// Cubic hermite spline, uses the tangents stored on each control point
	Hermite,
	/// Cubic bezier, the control point tangents are used as the bezier handles
	CubicBezier,
	/// Quadratic bezier, a single handle per segment is derived from the tangents
	QuadraticBezier,
	/// Centripetal Catmull-Rom spline, tangents are derived from the neighbouring control points
	CatmullRom,
	/// Natural cubic spline interpolating all control points
	Natural,
	/// Straight line segments between consecutive control points
	Linear,
	/// Uniform cubic B-spline, a smooth approximating curve that does not pass through the control points
	Basis
};

/// A 2D rectangle
struct Rect
{
	f32 x = 0, y = 0, width = 0, height = 0;

	Rect()
		: x(0)
		, y(0)
		, width(0)
		, height(0)
	{}

	Rect(f32 newX, f32 newY, f32 newWidth, f32 newHeight)
	{
		x = newX;
		y = newY;
		width = newWidth;
		height = newHeight;
	}

	void set(f32 newX, f32 newY, f32 newWidth, f32 newHeight)
	{
		x = newX;
		y = newY;
		width = newWidth;
		height = newHeight;
	}

	inline bool isZero() const
	{
		return x == 0.0f && y == 0.0f && width == 0.0f && height == 0.0f;
	}

	inline f32 left() const { return x; }
	inline f32 top() const { return y; }
	inline f32 right() const { return x + width; }
	inline f32 bottom() const { return y + height; }
	inline Point topLeft() const { return Point(x, y); }
	inline Point topRight() const { return Point(x + width, y); }
	inline Point bottomLeft() const { return Point(x, y + height); }
	inline Point bottomRight() const { return Point(x + width, y + height); }
	inline Point center() const { return Point(x + width / 2, y + height / 2); }
	inline bool contains(const Point& pt) const
	{
		return pt.x >= x && pt.x < (x + width) && pt.y >= y && (pt.y < y + height);
	}

	inline bool contains(f32 X, f32 Y) const
	{
		return X >= x && X < (x + width) && Y >= y && Y < (y + height);
	}

	inline bool contains(const Rect& other) const
	{
		return x <= other.x && (other.right()) < right()
			&& y <= other.y && (other.bottom()) < bottom();
	}

	inline bool outside(const Rect& other) const
	{
		return (x > other.right() || right() < other.x)
			|| (y > other.bottom() || bottom() < other.y);
	}

	Rect clipInside(const Rect& parentRect) const
	{
		Rect newRect = *this;

		if (parentRect.x > newRect.x)
		{
			newRect.width -= parentRect.x - newRect.x;
			newRect.x = parentRect.x;
		}

		if (parentRect.y > newRect.y)
		{
			newRect.height -= parentRect.y - newRect.y;
			newRect.y = parentRect.y;
		}

		if (parentRect.right() < right())
		{
			newRect.width -= right() - parentRect.right();
		}

		if (parentRect.bottom() < bottom())
		{
			newRect.height -= bottom() - parentRect.bottom();
		}

		if (newRect.width < 0) newRect.width = 0;
		if (newRect.height < 0) newRect.height = 0;

		return newRect;
	}

	inline Rect expand(f32 amount) const
	{
		return {
			x - amount,
			y - amount,
			width + 2.0f * amount,
			height + 2.0f * amount
		};
	}

	inline Rect contract(f32 amount) const
	{
		return expand(-amount);
	}

	inline Rect contract(const Point& amount) const
	{
		return expand(amount.getNegated());
	}

	inline Rect expand(const Point& amount) const
	{
		return {
			x - amount.x,
			y - amount.y,
			width + 2.0f * amount.x,
			height + 2.0f * amount.y
		};
	}

	inline Point getSize() const
	{
		return { width, height };
	}

	inline Rect operator + (const Point& pt) const
	{
		return { x + pt.x, y + pt.y, width, height };
	}

	inline Rect& operator += (const Point& pt)
	{
		x += pt.x;
		y += pt.y;
		return *this;
	}

	inline Rect operator - (const Point& pt) const
	{
		return { x - pt.x, y - pt.y, width, height };
	}

	inline Rect& operator -= (const Point& pt)
	{
		x -= pt.x;
		y -= pt.y;
		return *this;
	}

	inline Rect& operator *= (f32 amount)
	{
		width *= amount;
		height *= amount;
		return *this;
	}

	inline bool operator != (const Rect& other) const
	{
		constexpr f32 epsilon = 0.00001f;
		return fabsf(x - other.x) > epsilon
			|| fabsf(y - other.y) > epsilon
			|| fabsf(width - other.width) > epsilon
			|| fabsf(height - other.height) > epsilon;
	}

	inline Rect operator * (f32 amount)
	{
		return Rect(x, y, width * amount, height * amount);
	}
};

/// Callback used by the custom file dialog to draw a preview of the currently selected entry.
/// When provided, the dialog shows a preview panel on the right side of the entries list.
/// \param path the full absolute path of the currently selected entry
/// \param previewRect the rectangle where the preview should be drawn (in window coordinates)
/// \param userData the user data passed to customFileDialog
typedef void (*CustomFileDialogPreviewCallback)(const char* path, const Rect& previewRect, void* userData);

/// An input event, pushed to the input event queue by input providers and read with inputEventGet
struct InputEvent
{
	enum class Type
	{
		None,
		MouseMove,
		MouseDown,
		MouseUp,
		MouseWheel,
		Key,
		Text,
		TextEditing,
		WindowMoved,
		WindowResized,
		WindowGotFocus,
		WindowLostFocus,
		WindowMouseEnter,
		WindowMouseLeave,
		WindowClose,
		OsDragDrop
	};

	struct MouseData
	{
		MouseButton button = MouseButton::Left;
		u32 clickCount = 1;
		Point point;
		Point wheel;
		i32 wheelDelta = 0;
		KeyModifiers modifiers = KeyModifiers::None;
	};

	struct KeyData
	{
		bool down = false;
		KeyCode code = KeyCode::None;
		KeyModifiers modifiers = KeyModifiers::None;
	};

	struct TextData
	{
		static const u32 maxTextBufferSize = 64;
		char text[maxTextBufferSize] = { 0 };
		i32 start = 0; /// cursor byte offset within the text, only for IME composition (TextEditing) events
		i32 length = 0; /// selection length in bytes, only for IME composition (TextEditing) events
	};

	struct OsDragDropData
	{
		enum class Type
		{
			None,
			DropFile,
			DropText,
			DropBegin,
			DropComplete
		};

		Type type = Type::None;
		u32 timestamp = 0;
		char* filename = nullptr;
		HNativeWindow window = 0;
	};

	union
	{
		MouseData mouse = {};
		KeyData key;
		TextData text;
		OsDragDropData drop;
	};

	InputEvent()
	{}

	~InputEvent()
	{
		clearDropFilename();
	}

	InputEvent(const InputEvent& ev)
	{
		type = Type::None;
		*this = ev;
	}

	InputEvent& operator = (const InputEvent& other)
	{
		if (this == &other)
			return *this;

		clearDropFilename();

		type = other.type;
		window = other.window;

		switch (type)
		{
		case Type::MouseMove:
		case Type::MouseDown:
		case Type::MouseUp:
		case Type::MouseWheel:
			mouse = other.mouse;
			break;
		case Type::Key:
			key = other.key;
			break;
		case Type::Text:
		case Type::TextEditing:
			text = other.text;
			break;
		case Type::OsDragDrop:
			drop = other.drop;
			drop.filename = nullptr;

			if (other.drop.filename)
			{
				size_t len = strlen(other.drop.filename);
				drop.filename = new char[len + 1];
				memcpy(drop.filename, other.drop.filename, len + 1);
			}
			break;
		default:
			mouse = MouseData{};
			break;
		}

		return *this;
	}

	void clearDropFilename()
	{
		if (type == Type::OsDragDrop && drop.filename)
		{
			delete[] drop.filename;
			drop.filename = nullptr;
		}
	}

	Type type = Type::None;
	HNativeWindow window = 0;
};

/// A color with the RGBA channels in the 0..1 float range
struct HUI_STRUCT_API Color
{
	Color() {}
	Color(u32 color)
	{
		setFromRgba(color);
	}

	Color(f32 R, f32 G, f32 B, f32 A)
		: r(R), g(G), b(B), a(A)
	{}

	static Color fromU8(u8 R, u8 G, u8 B, u8 A = 255)
	{
		return Color(R / 255.0f, G / 255.0f, B / 255.0f, A / 255.0f);
	}

	u32 getRgba() const;
	u32 getArgb() const;

	void setFromRgba(u32 value)
	{
		u8 *color = (u8*)&value;

		r = (f32)color[0] / 255.0f;
		g = (f32)color[1] / 255.0f;
		b = (f32)color[2] / 255.0f;
		a = (f32)color[3] / 255.0f;
	}

	Color operator * (f32 other) const
	{
		return { r * other, g * other, b * other, a * other };
	}

	Color operator * (const Color& other) const
	{
		return { r * other.r, g * other.g, b * other.b, a * other.a };
	}

	Color operator - (const Color& other) const
	{
		return { r - other.r, g - other.g, b - other.b, a - other.a };
	}

	Color operator + (const Color& other) const
	{
		return { r + other.r, g + other.g, b + other.b, a + other.a };
	}

	operator Rgba32() const
	{
		return getRgba();
	}

	static Color random();
	static const Color transparent;
	static const Color white;
	static const Color black;
	static const Color red;
	static const Color darkRed;
	static const Color veryDarkRed;
	static const Color green;
	static const Color darkGreen;
	static const Color veryDarkGreen;
	static const Color blue;
	static const Color darkBlue;
	static const Color veryDarkBlue;
	static const Color yellow;
	static const Color darkYellow;
	static const Color veryDarkYellow;
	static const Color magenta;
	static const Color cyan;
	static const Color darkCyan;
	static const Color veryDarkCyan;
	static const Color orange;
	static const Color darkOrange;
	static const Color darkGray;
	static const Color gray;
	static const Color lightGray;
	static const Color sky;

	f32 r = 0.0f, g = 0.0f, b = 0.0f, a = 1.0f;
};

/// A broken down date and time value, used by the date time picker widget
struct HUI_STRUCT_API DateTime
{
	DateTime() {}
	DateTime(i32 newYear, i32 newMonth, i32 newDay, i32 newHour = 0, i32 newMinute = 0, i32 newSecond = 0)
		: year(newYear)
		, month(newMonth)
		, day(newDay)
		, hour(newHour)
		, minute(newMinute)
		, second(newSecond)
	{}

	i32 year = 2000; /// the full year, starting with 1
	i32 month = 1; /// the month, 1 to 12
	i32 day = 1; /// the day of the month, 1 to 31
	i32 hour = 0; /// the hour, 0 to 23
	i32 minute = 0; /// the minute, 0 to 59
	i32 second = 0; /// the second, 0 to 59
};

/// Line drawing style
struct LineStyle
{
	LineStyle() {}
	LineStyle(const Color& newColor, f32 newWidth, bool newUseStipple = false)
		: color(newColor)
		, width(newWidth)
		, useStipple(newUseStipple)
	{}
	static const u32 stipplePatternMaxCount = 8;

	Color color = Color::white;
	f32 width = 1.0f;
	f32 miterLimit = 4.0f; /// maximum miter join length relative to half the line width
	bool useStipple = false;
	bool useAntiAliasing = false; /// force anti-aliasing for this line even when Settings::lineAntiAliasing is off
	f32 stipplePattern[stipplePatternMaxCount] = {5, 5}; /// first value is the dash size, second is empty space size and so on, toggle
	u32 stipplePatternCount = 2;
	f32 stipplePhase = 0.0f;

	/// Create a dashed line style (dash-gap-dash-gap...)
	static LineStyle dashed(const Color& newColor, f32 newWidth, f32 dashSize = 10.0f, f32 gapSize = 5.0f)
	{
		LineStyle ls(newColor, newWidth, true);
		ls.stipplePattern[0] = dashSize;
		ls.stipplePattern[1] = gapSize;
		ls.stipplePatternCount = 2;
		return ls;
	}

	/// Create a dotted line style (dot-gap-dot-gap...)
	static LineStyle dotted(const Color& newColor, f32 newWidth, f32 dotSize = 3.0f, f32 gapSize = 3.0f)
	{
		LineStyle ls(newColor, newWidth, true);
		ls.stipplePattern[0] = dotSize;
		ls.stipplePattern[1] = gapSize;
		ls.stipplePatternCount = 2;
		return ls;
	}

	/// Create a dash-dot line style (dash-gap-dot-gap...)
	static LineStyle dashDot(const Color& newColor, f32 newWidth, f32 dashSize = 10.0f, f32 gapSize = 5.0f, f32 dotSize = 3.0f)
	{
		LineStyle ls(newColor, newWidth, true);
		ls.stipplePattern[0] = dashSize;
		ls.stipplePattern[1] = gapSize;
		ls.stipplePattern[2] = dotSize;
		ls.stipplePattern[3] = gapSize;
		ls.stipplePatternCount = 4;
		return ls;
	}

	/// Create a dash-dot-dot line style (dash-gap-dot-gap-dot-gap...)
	static LineStyle dashDotDot(const Color& newColor, f32 newWidth, f32 dashSize = 10.0f, f32 gapSize = 5.0f, f32 dotSize = 3.0f)
	{
		LineStyle ls(newColor, newWidth, true);
		ls.stipplePattern[0] = dashSize;
		ls.stipplePattern[1] = gapSize;
		ls.stipplePattern[2] = dotSize;
		ls.stipplePattern[3] = gapSize;
		ls.stipplePattern[4] = dotSize;
		ls.stipplePattern[5] = gapSize;
		ls.stipplePatternCount = 6;
		return ls;
	}
};

/// Filled primitives style
struct FillStyle
{
	FillStyle() {}
	FillStyle(const Color& newColor)
		: color(newColor)
	{}

	Color color = Color::white;
	HImage image = 0;
	Point scale;
};

/// A syntax highlighting keyword info, used with the multiline text input widget
struct KeywordInfo
{
	enum class Type
	{
		Keyword,
		Delimiter
	};

	const char* keyword = nullptr;
	Color color = Color::white;
	Type type = Type::Keyword;
};

/// A range highlight for the syntax highlighting, colors a range of text between two keywords
struct RangeHighlight
{
	const char* beginKeyword = nullptr;
	const char* endKeyword = nullptr;
	Color color = Color::white;
	const char* escapeKeyword = nullptr;
};

/// Image data info
struct ImageData
{
	Rgba32* pixels = nullptr;
	u32 width = 0;
	u32 height = 0;
};

/// Text shadow settings for embossed/outline text effects
struct TextShadow
{
	Color color;
	f32 offsetX = 1.0f;
	f32 offsetY = 1.0f;
	bool enabled = false;
};

/// Info about a widget element
struct WidgetElementInfo
{
	/// the image from the theme, used to draw the element
	HImage image = 0;
	/// the border size used to draw 9-cell resizable element
	u32 border = 0;
	/// the color of the element
	Color color;
	/// the text color of the element
	Color textColor;
	/// the font used for this element
	HFont font = 0;
	/// the pixel width of the element (not its image)
	f32 width = 0;
	/// the pixel height of the element (not its image)
	f32 height = 0;
	/// text shadow settings for embossed/outline text effects
	TextShadow textShadow;
};

/// Holds the state and computed visible window of a virtual list, use with virtualListContentBegin
struct VirtualScrollInfo
{
	VirtualScrollInfo(u32 itemCount = 0)
	{
		totalItemCount = itemCount;
	}

	u32 totalItemCount = 0; /// total number of items in the list
	f32 itemHeight = 0.0f; /// height of each item in pixels (0 = auto)

	// Results computed by nextStep()
	u32 startIndex = 0; /// inclusive index of the first item to render in the current step
	u32 endIndex = 0;   /// inclusive index of the last item to render in the current step
	f32 scrollOffsetY = 0.0f; /// current scroll offset in pixels

	bool _started = false;         // overall finished flag (nextStep returns false after complete)
	int _step = 0;                 // 0 = not started, 1 = measured-first-item, 2 = final range issued
	f32 _measureStartY = 0.0f;     // recorded y before first item drawing (for automatic measurement)
	f32 _measuredItemHeight = 0.0f;// measured item height from first item (if auto)

	bool nextStep();
};

/// Info about a monitor/display
struct DisplayInfo
{
	std::string name;
	u32 index = 0;
	Rect bounds;
	Rect usableBounds;
	f32 scale = 1.0f;
	//TODO: these worked in SDL2, SDL3 not, use scale
	//f32 diagonalDpi = 0, horizontalDpi = 0, verticalDpi = 0;
};

/// A vertex struct for rendering UI
struct Vertex
{
	Point position;
	Point uv;
	u32 color = 0xFFFFFFFF;
};

/// A render batch is a single drawcall, which renders the whole UI or part of it.
/// More render batches are generated when the various parts of the UI cannot be rendered together,
/// for example when a different texture is used or different render states
struct RenderBatch
{
	enum class PrimitiveType
	{
		TriangleList,
		TriangleStrip,
		TriangleFan
	};

	PrimitiveType primitiveType = PrimitiveType::TriangleList;
	HTexture texture = nullptr; /// which texture to use for rendering
	u32 startVertexIndex = 0; /// where to start rendering
	u32 vertexCount = 0; /// how many vertices to use for rendering the primitives
};

/// A rectangle desiring a spot in a texture atlas, used with the packRects service
struct PackedRect
{
	u64 id = 0; // used to identify the rect, because the rect pack might reorder them in the rect array
	Rect rect;
	bool packedOk = false;
};

/// Info about a rasterized font glyph, filled by the rasterizeFontGlyph service
struct FontGlyph
{
	HImage image = 0; // will be created by atlas
	GlyphCode code = 0;
	f32 bearingX = 0.0f;
	f32 bearingY = 0.0f;
	f32 advanceX = 0.0f;
	f32 advanceY = 0.0f;
	i32 bitmapLeft = 0;
	i32 bitmapTop = 0;
	u32 pixelWidth = 0;
	u32 pixelHeight = 0;
	i32 pixelX = 0;
	i32 pixelY = 0;
	Rgba32* rgbaBuffer = nullptr;
};

/// The metrics of a font face
struct FontMetrics
{
	f32 height = 0;
	f32 ascender = 0;
	f32 descender = 0;
	f32 underlinePosition = 0;
	f32 underlineThickness = 0;
};

/// The resulting size of a text, from computing the text size with a font
struct FontTextSize
{
	f32 width = 0;
	f32 height = 0;
	f32 maxBearingY = 0;
	f32 maxGlyphHeight = 0;
	u32 maxLength = 0; // valid with maxWidth argument of computeTextSize is valid (!= -1)
};

/// Info about a loaded font face
struct FontInfo
{
	HFontFace fontFace = 0;
	FontMetrics metrics;
};

/// The saved state of the window docking layout, used with dockingStateSaveInMemory and dockingStateLoadFromMemory
struct WindowsDockingState
{
	struct WindowInfo
	{
		std::string id, title;
		u32 flags = 0; /// the window flags, moved with the state so the chrome windows are recognized on load
	};

	struct DockNodeInfo
	{
		i32 parentIndex = -1; /// the index of the parent node in dockNodes, -1 for a root node
		i32 nativeWindowIndex = 0; /// the index of the native window in nativeWindows
		DockNodeType type = DockNodeType::None; /// the node type, tabs or a vertical/horizontal split
		Rect rect; /// the node rect in native window coordinates
		size_t selectedTabIndex = 0; /// the selected tab of a tabs node
		std::vector<WindowInfo> windows; /// the windows docked in the node, in tab order
	};

	struct NativeWindowInfo
	{
		Rect rect; /// the native window rect in screen coordinates
		bool floating = false; /// true if the native window was created by the docking system for floating windows
	};

	struct ClosedWindowInfo
	{
		std::string id; /// the id of the closed window
		Rect rect; /// the last screen rect of the window, used when it is shown again as floating
		i32 parentIndex = -1; /// the index of the dock node the window was docked in when it was closed, -1 if unknown
		i32 slotParentIndex = -1; /// the index of the split node that contained the removed dock node, used to dock the window back
		i32 slotIndex = 0; /// the index the removed dock node had within the slot parent children
		bool slotVertical = false; /// true if the slot parent was a vertical split
		f32 slotFraction = 0.5f; /// the size of the removed dock node relative to its parent, 0..1
		bool slotFloating = false; /// true if the window belonged to a floating native window tree
	};

	u32 version = 0; /// the layout version, saved in the JSON so older layouts can be rejected by the app
	std::vector<NativeWindowInfo> nativeWindows; /// the native windows, each one holds a dock node tree
	std::vector<DockNodeInfo> dockNodes; /// all the dock nodes of all the native windows
	std::vector<ClosedWindowInfo> closedWindows; /// the windows closed by the user, kept hidden when the state is loaded
	i32 dockAreaNodeIndex = -1; /// the index of the dock area node in dockNodes, -1 when docking is not restricted
};

/// Dock zone for overlay toolbars
enum class OverlayDockZone
{
	None,
	TopToolbar,
	BottomToolbar,
	LeftToolbar,
	RightToolbar,
	Floating,
};

/// Overlay toolbar layout mode
enum class OverlayToolbarLayout
{
	Horizontal,
	Vertical,
	Panel,
};

/// The function pointer services that HorusUI uses to connect to the OS, graphics, fonts, etc.
/// Hook your implementation here in the Settings, you can use the built-in backends
struct Services
{
	// Input
	void (*startTextInput)(HNativeWindow window, const Rect& imeRect, i32 cursorOffset) = nullptr;
	void (*stopTextInput)() = nullptr;
	bool (*clipboardSetText)(const char* text) = nullptr;
	bool (*clipboardGetText)(char* outText, u32 maxTextSize) = nullptr;
	void (*processWindowEvents)(u32 timeoutMs) = nullptr;
	void (*setCurrentWindow)(HNativeWindow window) = nullptr;
	HNativeWindow (*getCurrentWindow)() = nullptr;
	HNativeWindow (*getFocusedWindow)() = nullptr;
	HNativeWindow (*getHoveredWindow)() = nullptr;
	HNativeWindow (*createWindow)(const char* title, NativeWindowFlags flags, NativeWindowState state, const Rect& rect) = nullptr;
	void (*setWindowTitle)(HNativeWindow window, const char* title) = nullptr;
	u32 (*getWindowDisplayIndex)(HNativeWindow window) = nullptr;
	u32(*getDisplayCount)() = nullptr;
	DisplayInfo(*getDisplayInfo)(u32 displayIndex) = nullptr;
	void (*setWindowSize)(HNativeWindow window, const Point& size) = nullptr;
	Point(*getWindowSize)(HNativeWindow window) = nullptr;
	void (*setWindowPosition)(HNativeWindow window, const Point& pos) = nullptr;
	Point(*getWindowPosition)(HNativeWindow window) = nullptr;
	NativeWindowState(*getWindowState)(HNativeWindow window) = nullptr;
	void (*presentWindow)(HNativeWindow window) = nullptr;
	void (*destroyWindow)(HNativeWindow window) = nullptr;
	void (*showWindow)(HNativeWindow window) = nullptr;
	void (*hideWindow)(HNativeWindow window) = nullptr;
	void (*raiseWindow)(HNativeWindow window) = nullptr;
	void (*maximizeWindow)(HNativeWindow window) = nullptr;
	void (*minimizeWindow)(HNativeWindow window) = nullptr;
	void (*setCapture)(HNativeWindow window) = nullptr;
	void (*releaseCapture)() = nullptr;
	Point (*getAbsoluteMousePosition)() = nullptr;
	void (*setAbsoluteMousePosition)(const Point& pos) = nullptr;
	bool (*isMouseButtonDownNow)(MouseButton button) = nullptr;
	/// Returns true when the windowing backend can position its own toplevel windows and
	/// read the global cursor; false on Wayland, where docking stays inside one native window
	bool (*hasDesktopCoordinates)() = nullptr;
	void (*setCursor)(MouseCursorType type) = nullptr;
	HMouseCursor (*createCustomCursor)(Rgba32* pixels, u32 width, u32 height, u32 hotX, u32 hotY) = nullptr;
	void (*deleteCustomCursor)(HMouseCursor cursor) = nullptr;
	void (*setCustomCursor)(HMouseCursor cursor) = nullptr;
	void (*hideMouseCursor)() = nullptr;
	void (*showMouseCursor)() = nullptr;

	// Graphics
	const char* (*getGfxApiName)() = nullptr;
	void (*setViewport)(const Point& windowSize, const Rect& viewport) = nullptr;
	void (*clearBackbuffer)(const Color& color) = nullptr;
	void (*draw)(Vertex* vertices, u32 vertexCount, struct RenderBatch* batches, u32 count) = nullptr;

	// Rect packing
	bool (*packRects)(PackedRect* rects, size_t rectCount, u32 atlasWidth, u32 atlasHeight) = nullptr;

	// Fonts
	bool (*loadFont)(const char* path, u32 faceSize, FontInfo& fontInfo) = nullptr;
	bool (*loadFontFromMemory)(const void* data, size_t size, u32 faceSize, FontInfo& fontInfo) = nullptr;
	void (*freeFont)(HFontFace fontFace) = nullptr;
	f32 (*getFontKerning)(HFontFace fontFace, GlyphCode leftGlyphCode, GlyphCode rightGlyphCode) = nullptr;
	bool (*rasterizeFontGlyph)(HFontFace fontFace, GlyphCode glyphCode, FontGlyph& outGlyph) = nullptr;

	// Text encoding
	bool (*utf8To32)(const char* utf8Str, Utf32String& outUtf32Str) = nullptr;
	bool (*utf32To8)(const Utf32String& utf32Str, char** outUtf8Str) = nullptr;
	bool (*utf32To8NoAlloc)(const u32* utf32Str, size_t utf32StrSize, const char* outUtf8Str, size_t maxOutUtf8StrSize) = nullptr;
	size_t (*utf8Length)(const char* utf8Str) = nullptr;

	// File I/O
	HFile (*open)(const char* path, const char* mode) = nullptr;
	size_t (*read)(HFile file, void* outData, size_t bytesToRead) = nullptr;
	size_t (*write)(HFile file, void* data, size_t bytesToWrite) = nullptr;
	void (*close)(HFile file) = nullptr;
	bool (*seek)(HFile file, FileSeekMode mode, size_t pos) = nullptr;
	size_t (*tell)(HFile file) = nullptr;

	bool allInputFunctionsSet() const
	{
		return
			startTextInput != nullptr &&
			stopTextInput != nullptr &&
			clipboardSetText != nullptr &&
			clipboardGetText != nullptr &&
			processWindowEvents != nullptr &&
			setCurrentWindow != nullptr &&
			getCurrentWindow != nullptr &&
			getFocusedWindow != nullptr &&
			getHoveredWindow != nullptr &&
			createWindow != nullptr &&
			setWindowTitle != nullptr &&
			getWindowDisplayIndex != nullptr &&
			getDisplayCount != nullptr &&
			getDisplayInfo != nullptr &&
			setWindowSize != nullptr &&
			getWindowSize != nullptr &&
			setWindowPosition != nullptr &&
			getWindowPosition != nullptr &&
			getWindowState != nullptr &&
			presentWindow != nullptr &&
			destroyWindow != nullptr &&
			showWindow != nullptr &&
			hideWindow != nullptr &&
			raiseWindow != nullptr &&
			maximizeWindow != nullptr &&
			minimizeWindow != nullptr &&
			setCapture != nullptr &&
			releaseCapture != nullptr &&
			getAbsoluteMousePosition != nullptr &&
			setAbsoluteMousePosition != nullptr &&
			isMouseButtonDownNow != nullptr &&
			setCursor != nullptr &&
			createCustomCursor != nullptr &&
			deleteCustomCursor != nullptr &&
			setCustomCursor != nullptr &&
			hideMouseCursor != nullptr &&
			showMouseCursor != nullptr;
	}

	bool allGfxFunctionsSet() const
	{
		return getGfxApiName != nullptr &&
			setViewport != nullptr &&
			clearBackbuffer != nullptr &&
			draw != nullptr;
	}

	bool allFontFunctionsSet() const
	{
		return
			loadFont != nullptr &&
			loadFontFromMemory != nullptr &&
			freeFont != nullptr &&
			getFontKerning != nullptr &&
			rasterizeFontGlyph != nullptr;
	}

	bool allTextEncodingFunctionsSet() const
	{
		return
			utf8To32 != nullptr &&
			utf32To8 != nullptr &&
			utf32To8NoAlloc != nullptr &&
			utf8Length != nullptr;
	}

	bool allFileIoFunctionsSet() const
	{
		return
			open != nullptr &&
			read != nullptr &&
			write != nullptr &&
			close != nullptr &&
			seek != nullptr &&
			tell != nullptr;
	}

	bool allFunctionsSet() const
	{
		return allInputFunctionsSet() && allGfxFunctionsSet() && allFontFunctionsSet() && allTextEncodingFunctionsSet() && allFileIoFunctionsSet()
			&& packRects != nullptr;
	}
};

/// Settings for overlay toolbars
struct OverlayToolbarSettings
{
	f32 defaultThickness = 32; /// the thickness of a docked toolbar in pixels
	f32 elementPadding = 2; /// the padding around each toolbar element
	f32 elementSpacing = 2; /// the spacing between toolbar elements
	f32 iconButtonSize = 26; /// the size of an icon-only toolbar button
	f32 gripSize = 16; /// the size of the toolbar grip handle
	u32 roundRectBorder = 4; /// the 9-cell corner size of the round-rect toolbar button background
	f32 insertionHintThickness = 2.5f; /// the thickness of the strip insertion hint bar
	Color insertionHintColor = Color::fromU8(70, 130, 220, 200); /// the color of the strip insertion hint bar
	Color toolbarBackgroundColor = Color::fromU8(120, 125, 135, 80); /// the translucent gray tint of the toolbar background
	Color gripBackgroundColor = Color::fromU8(70, 75, 85, 180); /// the background color of the drag handle area
	f32 toolbarBorderThickness = 1.0f; /// the thickness of the border drawn around the toolbar while dragging, in pixels (scaled by the ui scale)
	Color toolbarBorderColor = Color::fromU8(120, 125, 135, 170); /// the color of the border drawn around the toolbar while dragging
	Color buttonPressedColor = Color::fromU8(180, 95, 20); /// the color of a toolbar button while pressed or toggled on
	f32 dragStartDistance = 5; /// the mouse distance after which a toolbar drag starts
	Color dockPreviewColor = Color::fromU8(70, 130, 220, 110); /// the color of the dock zone preview
	f32 floatingGridSize = 0; /// grid size for snapping floating toolbars (0 = disabled)
};

/// The data type of an Animation editor channel
enum class AnimationEditorKeyType
{
	Float, /// one float component
	Int, /// one int component
	Vec2, /// two float components
	Vec3, /// three float components
	Vec4, /// four float components
	Bool, /// one boolean component
};

/// The view mode of an Animation editor widget
enum class AnimationEditorViewMode
{
	Keyframes, /// dope sheet view, keys are edited on the time axis
	Curves, /// curve view, keys are edited on the time and value axes
};

/// A key of an Animation editor channel
struct AnimationEditorKey
{
	static const u32 maxTagSize = 64;

	f32 time = 0.0f; /// the key time in seconds
	f32 value[4] = { 0, 0, 0, 0 }; /// the key value, one entry per channel component
	f32 inTangent[4] = { 0, 0, 0, 0 }; /// the tangent entering the key, in value units per second, used when tangentAuto is false
	f32 outTangent[4] = { 0, 0, 0, 0 }; /// the tangent leaving the key, in value units per second, used when tangentAuto is false
	bool tangentAuto = true; /// true if the tangents are computed automatically from the neighbouring keys
	bool selected = false; /// true if the key is selected
	u32 components = 0; /// bit mask of the components this key belongs to, zero means all components
	u32 selectedComponents = 0; /// bit mask of the individually selected components of this key
	char tag[maxTagSize] = { 0 }; /// optional text label drawn next to the key
};

/// A channel of an Animation editor widget
struct AnimationEditorChannel
{
	std::string name; /// the channel name shown in the channels list
	AnimationEditorKeyType type = AnimationEditorKeyType::Float; /// the channel data type
	bool enabled = true; /// false if the channel is disabled (not evaluated)
	bool selected = true; /// true if the whole channel is selected (all its components are visible)
	bool expanded = true; /// true if the component sub-channels are shown in the list
	u32 selectedComponents = 0; /// bit mask of individually selected components, used when the whole channel is not selected
	std::vector<AnimationEditorKey> keys; /// the channel keys, kept sorted by time
};

/// The state of an Animation editor widget, owned by the caller and passed to the animationEditor() function
struct AnimationEditorState
{
	std::vector<AnimationEditorChannel> channels; /// the Animation editor channels
	AnimationEditorViewMode viewMode = AnimationEditorViewMode::Keyframes; /// the current view mode
	f32 startTime = 0.0f; /// the start of the Animation editor time range
	f32 endTime = 5.0f; /// the end of the Animation editor time range
	f32 cursorTime = 0.0f; /// the current time cursor
	f32 pixelsPerSecond = 160.0f; /// horizontal zoom in pixels per second at 100% UI scale
	f32 scrollTime = 0.0f; /// the time at the left edge of the Animation editor view
	f32 channelScroll = 0.0f; /// the vertical channel list scroll offset in pixels at 100% UI scale
	f32 valueMin = 0.0f; /// the minimum value shown in curves mode when autoValueRange is false
	f32 valueMax = 1.0f; /// the maximum value shown in curves mode when autoValueRange is false
	bool autoValueRange = true; /// if true the curves mode value range is computed from the selected channel components
	i32 selectedChannel = -1; /// the selected channel index, -1 if none
	f32 frameRate = 30.0f; /// the frame rate used for snapping
	bool snapToFrames = false; /// if true key times and the cursor snap to frames
	bool playing = false; /// true while the Animation editor is playing back
	bool loopPlayback = true; /// true if playback wraps back to startTime when reaching endTime
	bool repeat = false; /// true if the curves are drawn as repeating after endTime
	bool ripple = false; /// true if moving keys shifts the keys after them in time
	bool push = false; /// true if dragging keys pushes the keys they reach instead of passing through them
	bool extendEndTime = false; /// true if moving keys past endTime grows endTime
};

/// Settings for the Animation editor widget
struct AnimationEditorSettings
{
	bool useThemeColors = true; /// if true, the Animation editor colors are derived from the current theme
	f32 defaultHeight = 320; /// the default widget height when no height is provided
	f32 channelListWidth = 240; /// the width of the channels list panel
	f32 rulerHeight = 24; /// the height of the time ruler
	f32 rowHeight = 22; /// the height of a channel row
	f32 channelScrollbarWidth = 8; /// the width of the channel list scrollbar
	f32 channelScrollbarMinThumbSize = 24; /// the minimum height of the channel list scrollbar thumb
	f32 keySize = 6; /// the radius of a key marker
	f32 keyHitRadius = 8; /// the mouse hit radius of a key marker
	f32 playheadWidth = 2.0f; /// the width of the time cursor line
	f32 endTimeLineWidth = 2.0f; /// the width of the line drawn at the end of the time range
	Color endTimeLineColor = Color::fromU8(160, 165, 175, 110); /// the color of the line drawn at the end of the time range
	f32 curveLineWidth = 2.0f; /// the width of a curve line in the curves view
	f32 keyframeLineWidth = 2.0f; /// the width of the line connecting the keys in the keyframes view
	f32 tangentHandleLength = 40; /// the horizontal length of a tangent handle in pixels
	f32 tangentHandleRadius = 4; /// the radius of a tangent handle marker in pixels
	f32 valueAxisWidth = 54; /// the width of the value axis shown in curves mode
	f32 minPixelsPerSecond = 10; /// the minimum horizontal zoom
	f32 maxPixelsPerSecond = 4000; /// the maximum horizontal zoom
	f32 defaultPixelsPerSecond = 160; /// the horizontal zoom used when the state has no valid zoom
	f32 zoomStep = 1.25f; /// the zoom multiplier for a single zoom step
	Color backgroundColor = Color::fromU8(16, 18, 22); /// the Animation editor background color
	Color channelListColor = Color::fromU8(22, 25, 30); /// the channels list background color
	Color headerColor = Color::fromU8(30, 34, 40); /// the toolbar and header background color
	Color rowAlternateColor = Color::fromU8(20, 23, 28); /// the alternate channel row background color
	Color rowSelectedColor = Color::fromU8(55, 125, 185, 150); /// the selected channel row background color
	Color gridColor = Color::fromU8(44, 48, 56); /// the minor grid color
	Color gridStrongColor = Color::fromU8(62, 68, 78); /// the major grid color
	Color textColor = Color::fromU8(220, 224, 230); /// the primary text color
	Color dimTextColor = Color::fromU8(140, 146, 156); /// the secondary text color
	Color keySelectedColor = Color::fromU8(55, 185, 255); /// the selected key color
	Color playheadColor = Color::white; /// the time cursor color
	Color selectionFillColor = Color::fromU8(55, 185, 255, 35); /// the box selection fill color
	Color selectionBorderColor = Color::fromU8(55, 185, 255, 180); /// the box selection border color
	Color disabledOverlayColor = Color::fromU8(0, 0, 0, 90); /// the overlay drawn over a disabled Animation editor
};

/// Flags for the Lottie player widget
enum class LottiePlayerFlags : u32
{
	None = 0,
	Stretch = HUI_BIT(0), /// stretch the animation to fill the widget rectangle instead of keeping its aspect ratio
	NoClip = HUI_BIT(1) /// do not clip the animation to the widget rectangle
};
HUI_ENUM_AS_FLAGS(LottiePlayerFlags);

/// The playback state of a Lottie player widget, owned by the caller and passed to lottiePlayer()
struct LottiePlayerState
{
	f32 time = 0.0f; /// the current playback time in seconds
	f32 speed = 1.0f; /// the playback speed multiplier, negative values play backwards
	bool playing = true; /// true if playback advances using Settings::deltaTime
	bool loop = true; /// true if playback wraps at the animation end
};

/// Settings for the Lottie player widget
struct LottieSettings
{
	f32 defaultHeight = 240.0f; /// the default widget height when no height is provided
	f32 curveTolerance = 1.5f; /// the maximum distance in pixels between curve samples
};

/// A segment (clip) of a sequencer track
struct SequencerSegment
{
	static const u32 maxTagSize = 64;

	f32 start = 0.0f; /// the segment start time in seconds
	f32 end = 1.0f; /// the segment end time in seconds, always greater than start
	Color color = Color::fromU8(0, 0, 0, 0); /// the segment fill color, when alpha is zero the track color is used
	bool selected = false; /// true if the segment is selected
	char tag[maxTagSize] = { 0 }; /// optional text label drawn on the segment
};

/// A track of the sequencer widget
struct SequencerTrack
{
	std::string name; /// the track name shown in the tracks list
	bool enabled = true; /// false if the track is disabled (its segments are dimmed and not editable)
	bool locked = false; /// true if the track segments cannot be selected or edited
	Color color = Color::fromU8(70, 160, 255); /// the default segment color
	std::vector<SequencerSegment> segments; /// the track segments, kept sorted by start time
};

/// The state of a sequencer widget, owned by the caller and passed to the sequencer() function
struct SequencerState
{
	std::vector<SequencerTrack> tracks; /// the sequencer tracks
	f32 startTime = 0.0f; /// the start of the sequencer time range
	f32 endTime = 5.0f; /// the end of the sequencer time range
	f32 cursorTime = 0.0f; /// the current time cursor
	f32 pixelsPerSecond = 160.0f; /// horizontal zoom in pixels per second at 100% UI scale
	f32 scrollTime = 0.0f; /// the time at the left edge of the sequencer view
	f32 trackScroll = 0.0f; /// the vertical track list scroll offset in pixels at 100% UI scale
	i32 selectedTrack = -1; /// the selected track index, -1 if none
	f32 frameRate = 30.0f; /// the frame rate used for snapping
	bool snapToFrames = false; /// if true segment edges and the cursor snap to frames
	bool snapToSegments = true; /// if true dragged and resized segment edges snap to other segment edges
	bool playing = false; /// true while the sequencer is playing back
	bool loopPlayback = true; /// true if playback wraps back to startTime when reaching endTime
	bool push = false; /// if true, dragged and resized segments push the segments blocking them instead of stopping at them
	bool extendEndTime = false; /// true if moving segments past endTime grows endTime instead of clamping them
};

/// Settings for the sequencer widget
struct SequencerSettings
{
	bool useThemeColors = true; /// if true, the sequencer colors are derived from the current theme
	bool showToolbar = true; /// if false the built in toolbar is hidden, use sequencerAction for a custom toolbar
	f32 defaultHeight = 320; /// the default widget height when no height is provided
	f32 trackListWidth = 240; /// the width of the tracks list panel
	f32 toolbarHeight = 30; /// the height of the toolbar
	f32 rulerHeight = 24; /// the height of the time ruler
	f32 rowHeight = 26; /// the height of a track row
	f32 trackScrollbarWidth = 8; /// the width of the track list scrollbar
	f32 trackScrollbarMinThumbSize = 24; /// the minimum height of the track list scrollbar thumb
	f32 segmentHeight = 18; /// the height of a segment inside its track row
	f32 segmentGap = 2; /// the horizontal gap between adjacent segments on the same track, in pixels, scaled by the ui scale
	f32 minSegmentDuration = 0.05f; /// the minimum segment duration in seconds
	f32 segmentEdgeHitWidth = 6; /// the mouse hit width of the segment resize edges
	f32 playheadWidth = 2.0f; /// the width of the time cursor line
	f32 endTimeLineWidth = 2.0f; /// the width of the line drawn at the end of the time range
	Color endTimeLineColor = Color::fromU8(160, 165, 175, 110); /// the color of the line drawn at the end of the time range
	f32 minPixelsPerSecond = 10; /// the minimum horizontal zoom
	f32 maxPixelsPerSecond = 4000; /// the maximum horizontal zoom
	f32 defaultPixelsPerSecond = 160; /// the horizontal zoom used when the state has no valid zoom
	f32 zoomStep = 1.25f; /// the zoom multiplier for a single zoom step
	Color backgroundColor = Color::fromU8(16, 18, 22); /// the sequencer background color
	Color trackListColor = Color::fromU8(22, 25, 30); /// the tracks list background color
	Color headerColor = Color::fromU8(30, 34, 40); /// the toolbar and header background color
	Color rowAlternateColor = Color::fromU8(20, 23, 28); /// the alternate track row background color
	Color rowSelectedColor = Color::fromU8(55, 125, 185, 150); /// the selected track row background color
	Color gridColor = Color::fromU8(44, 48, 56); /// the minor grid color
	Color gridStrongColor = Color::fromU8(62, 68, 78); /// the major grid color
	Color textColor = Color::fromU8(220, 224, 230); /// the primary text color
	Color dimTextColor = Color::fromU8(140, 146, 156); /// the secondary text color
	Color segmentOutlineColor = Color::fromU8(0, 0, 0, 120); /// the segment outline color
	Color segmentTextShadowColor = Color::fromU8(0, 0, 0, 140); /// the shadow color drawn behind the segment labels
	f32 segmentTextShadowOffset = 1; /// the shadow offset of the segment labels in pixels, scaled by the ui scale
	f32 segmentColorDarkness = 0.35; /// how much the segment fill colors are darkened, 0..1, so the labels stay readable
	f32 snapDistance = 8; /// the snap distance of segment edges to other segment edges, in pixels, scaled by the ui scale
	Color toolbarToggleColor = Color::fromU8(150, 75, 20); /// the background of a toggled-on sequencer toolbar button
	Color playheadColor = Color::white; /// the time cursor color
	Color selectionFillColor = Color::fromU8(55, 185, 255, 35); /// the box selection fill color
	Color selectionBorderColor = Color::fromU8(55, 185, 255, 180); /// the box selection border color
	Color disabledOverlayColor = Color::fromU8(0, 0, 0, 90); /// the overlay drawn over a disabled sequencer
};

/// A timed block (marker) recorded by the performance profiler
struct PerfProfilerBlock
{
	std::string name; /// the block name
	std::string file; /// the source file captured by the marker macros
	std::string threadName; /// the name of the thread that recorded the block
	u64 threadId = 0; /// the id of the thread that recorded the block
	f32 start = 0.0f; /// the block start time in seconds, relative to the frame start
	f32 duration = 0.0f; /// the block duration in seconds
	u32 depth = 0; /// the nesting depth of the block on its thread
	u32 line = 0; /// the source line captured by the marker macros
	Color color = Color::transparent; /// optional block color, generated from the name when transparent
};

/// One captured frame of the performance profiler
struct PerfProfilerFrame
{
	u32 number = 0; /// the frame number, incremented for each captured frame
	std::string name; /// the frame name passed to perfProfilerFrameBegin
	f64 timestamp = 0.0; /// the frame start time in seconds, from a monotonic clock
	f32 duration = 0.0f; /// the frame duration in seconds
	std::vector<PerfProfilerBlock> blocks; /// the blocks recorded during the frame
};

/// The state of a performance profiler widget, owned by the caller and passed to perfProfiler()
struct PerfProfilerState
{
	std::vector<PerfProfilerFrame> frames; /// the captured frames, oldest first
	u32 maxFrames = 240; /// the maximum number of frames kept by the state
	u32 selectedFrame = 0; /// the number of the selected frame, ignored while followLatest is true
	i32 selectedBlock = -1; /// the selected block index in the selected frame, -1 if none
	f32 viewStart = 0.0f; /// the time at the left edge of the graph in seconds
	f32 viewDuration = 0.0f; /// the visible time range in seconds, 0 until the view is fitted
	f32 scrollY = 0.0f; /// the vertical scroll offset of the thread lanes in pixels
	bool followLatest = true; /// if true the newest frame is always selected
	bool fitView = true; /// if true the whole selected frame is visible
	bool paused = false; /// if true new frames are not added to the state
	u32 lastFrameNumber = 0; /// internal, the last captured frame number copied into this state
	u32 viewFrameNumber = 0; /// internal, the frame number the view was last clamped to
};

/// Settings for the performance profiler widget
struct PerfProfilerSettings
{
	bool useThemeColors = true; /// if true the colors are read from the perf profiler theme element
	bool showToolbar = true; /// if false the built in toolbar is hidden, use perfProfilerAction for a custom toolbar
	f32 defaultHeight = 320; /// the default widget height when no height is provided
	f32 toolbarHeight = 30; /// the height of the toolbar
	f32 rulerHeight = 22; /// the height of the time ruler
	f32 statusBarHeight = 20; /// the height of the bottom status bar
	f32 threadListWidth = 140; /// the width of the thread names panel
	f32 rowHeight = 20; /// the height of a block row
	f32 rowGap = 2; /// the vertical gap between block rows
	f32 lanePadding = 3; /// the vertical padding of a thread lane
	f32 blockLabelMinWidth = 40; /// the minimum block width that shows its label
	f32 blockLabelPadding = 4; /// the horizontal block label padding
	f32 blockTextShadowOffset = 1; /// the shadow offset of the block labels in pixels
	f32 blockColorDarkness = 0.35; /// how much the block fill colors are darkened so the labels stay readable
	f32 wheelZoomStep = 1.25f; /// the zoom multiplier for a single wheel step
	f32 minViewDuration = 0.000001f; /// the minimum visible time range in seconds
	u32 maxFinishedFrames = 240; /// the number of finished frames kept by the profiler capture
	u32 maxBlocksPerFrame = 50000; /// the maximum number of blocks recorded in one frame
	Color backgroundColor = Color::fromU8(18, 19, 22); /// the graph background color
	Color threadListColor = Color::fromU8(22, 25, 30); /// the thread names panel color
	Color headerColor = Color::fromU8(30, 34, 40); /// the toolbar, ruler and status bar color
	Color gridColor = Color::fromU8(44, 48, 56); /// the minor grid color
	Color gridStrongColor = Color::fromU8(62, 68, 78); /// the major grid color
	Color textColor = Color::fromU8(220, 224, 230); /// the primary text color
	Color dimTextColor = Color::fromU8(140, 146, 156); /// the secondary text color
	Color blockOutlineColor = Color::fromU8(0, 0, 0, 120); /// the block outline color
	Color blockTextShadowColor = Color::fromU8(0, 0, 0, 150); /// the shadow color drawn behind the block labels
	Color selectionColor = Color::fromU8(255, 220, 120); /// the selected and hovered block outline color
	Color toolbarToggleColor = Color::fromU8(150, 75, 20); /// the background of a toggled-on toolbar button
	Color disabledOverlayColor = Color::fromU8(0, 0, 0, 90); /// the overlay drawn over a disabled profiler
};

/// Reserved flowgraph slot type used by logic signal slots.
/// Signal slots connect only to other signal slots, and each signal output and input has at most one connection.
constexpr u32 flowGraphSignalSlotType = 0xFFFFFFFFu;

/// The shape of a flowgraph connection
enum class FlowGraphLinkStyle
{
	Curve, /// smooth cubic curve with horizontal tangents at both slots
	RightAngle, /// orthogonal segments with right angle corners
	Diagonal, /// short straight stubs at the slots joined by a diagonal line
};

/// A type compatibility rule for flowgraph slots, used to validate new connections
struct FlowGraphConnectionRule
{
	u32 outputType = 0; /// the output slot type this rule matches
	u32 inputType = 0; /// the input slot type this rule matches
};

/// A slot (pin) of a flowgraph node
struct FlowGraphSlot
{
	std::string name; /// the slot label drawn next to the slot
	u32 type = 0; /// user defined slot type, use flowGraphSignalSlotType for a one-to-one logic signal slot
	bool oneToOne = false; /// if true the slot can have at most one connection, older output links are replaced when a new one is made
};

struct FlowGraphNode;

/// Draws the custom preview of a flowgraph node, called while the flowgraph is drawn
/// \param node the node being drawn
/// \param rect the preview rectangle in window coordinates, draw with the render API
typedef void (*FlowGraphNodePreviewCallback)(const FlowGraphNode& node, const Rect& rect);

/// A node of a flowgraph widget
struct FlowGraphNode
{
	std::string title; /// the node title, renamed in place by double clicking it
	Point position; /// the node position in graph coordinates
	bool isGroup = false; /// if true this is a background group node that visually groups the nodes over it
	bool collapsed = false; /// if true only the title bar is drawn and the slots are hidden
	Point groupSize = { 320, 220 }; /// the size of a group node in graph coordinates at 100% UI scale, ignored for normal nodes
	f32 previewHeight = 0; /// height of the preview area in pixels at 100% UI scale, 0 hides it
	FlowGraphNodePreviewCallback drawPreview = nullptr; /// optional callback that draws the node preview
	void* userData = nullptr; /// user data not touched by the widget
	std::vector<FlowGraphSlot> inputs; /// input slots, drawn on the left
	std::vector<FlowGraphSlot> outputs; /// output slots, drawn on the right
};

/// A node available in the flowgraph create popup, grouped by category
struct FlowGraphNodeTemplate
{
	std::string name; /// the node name shown in the popup
	std::string category; /// the popup category group
	FlowGraphNode node; /// the node prototype, its position is ignored
};

/// A connection between an output slot and an input slot of two flowgraph nodes
struct FlowGraphLink
{
	i32 fromNode = -1; /// the index of the source node in FlowGraphState::nodes
	i32 fromSlot = 0; /// the index of the source output slot
	i32 toNode = -1; /// the index of the target node in FlowGraphState::nodes
	i32 toSlot = 0; /// the index of the target input slot
};

/// A color assigned to all slots of a flowgraph slot type
struct FlowGraphSlotTypeColor
{
	u32 type = 0; /// the slot type
	Color color = Color::white; /// the color of the slots with this type
};

/// The state of a flowgraph widget, owned by the caller and passed to the flowgraph() function
struct FlowGraphState
{
	std::vector<FlowGraphNode> nodes; /// the graph nodes
	std::vector<FlowGraphLink> links; /// the node connections
	Point pan = { 0, 0 }; /// the view pan in screen pixels
	f32 zoom = 1.0f; /// the view zoom
	bool snapToGrid = false; /// if true moved nodes and resized groups snap to the flowgraph grid
	bool signalOneToOne = true; /// if true each signal output is limited to one connection
	FlowGraphLinkStyle linkStyle = FlowGraphLinkStyle::Curve; /// the shape used by every connection in this flowgraph
	Rect viewRect; /// the last widget rect in window coordinates, filled by the widget for flowgraphFitAll
	i32 selectedNode = -1; /// the primary selected node index, -1 if none
	std::vector<i32> selectedNodes; /// all selected node indices, used by rectangle selection and multi drag
	std::vector<FlowGraphConnectionRule> connectionRules; /// allowed output/input slot type pairs, empty allows any connection
	std::vector<FlowGraphSlotTypeColor> slotTypeColors; /// slot colors by slot type, missing types use the theme element colors
	std::vector<FlowGraphNodeTemplate> nodeTemplates; /// nodes shown in the create popup when a connection is dropped on empty space
	bool flowAnimationPlaying = false; /// true while the flow animation travels from the selected node down the connections
	f32 flowAnimationTime = 0.0f; /// the flow animation time in seconds, advanced by the widget while playing
};

/// Settings for the flowgraph widget
struct FlowGraphSettings
{
	bool useThemeColors = true; /// if true the colors are read from the flowgraph theme elements
	f32 defaultHeight = 420; /// the default widget height when no height is provided
	f32 minZoom = 0.25f; /// the minimum view zoom
	f32 maxZoom = 2.0f; /// the maximum view zoom
	f32 zoomStep = 1.15f; /// the zoom multiplier for a single wheel step
	f32 gridSpacing = 32; /// the graph space spacing of the minor grid
	u32 gridStrongEvery = 4; /// every N minor grid lines is a stronger line
	f32 minGridScreenSpacing = 8; /// the adaptive grid keeps at least this many screen pixels between lines
	f32 nodeMinWidth = 150; /// the minimum node width at 100% UI scale
	f32 nodePaddingX = 10; /// the horizontal node padding at 100% UI scale
	f32 nodePaddingY = 8; /// the vertical node padding at 100% UI scale
	f32 headerHeight = 24; /// the node title bar height at 100% UI scale
	f32 slotSize = 10; /// the slot marker size at 100% UI scale
	f32 slotSpacing = 24; /// the vertical distance between slot rows at 100% UI scale
	f32 slotLabelGap = 6; /// the horizontal gap between a slot and its label at 100% UI scale
	f32 slotLabelMinScale = 0.55f; /// slot labels are hidden when the text scale is below this
	f32 slotHitSize = 4; /// extra mouse hit size around a slot at 100% UI scale
	f32 unconnectedSlotAlpha = 0.35f; /// the alpha multiplier of a slot that has no connection
	f32 groupBodyAlpha = 0.45f; /// the alpha multiplier of a group node body
	f32 groupHeaderAlpha = 0.85f; /// the alpha multiplier of a group node title bar
	Color groupBodyColor = Color::fromU8(42, 52, 44); /// the body fill color of group nodes, distinct from normal nodes
	Color groupHeaderColor = Color::fromU8(64, 88, 66); /// the title bar color of group nodes, distinct from normal nodes
	f32 groupMinWidth = 100; /// the minimum width of a group node at 100% UI scale
	f32 groupMinHeight = 80; /// the minimum height of a group node at 100% UI scale
	f32 groupResizeHandleSize = 12; /// the size of the triangular bottom-right group resize handle at 100% UI scale
	f32 connectionWidth = 2.0f; /// the connection line width at 100% UI scale
	f32 connectionStub = 18; /// the horizontal stub length of right angle and diagonal connections at 100% UI scale
	f32 connectionHitDistance = 6; /// the mouse distance to a connection path that highlights it, at 100% UI scale
	Color backgroundColor = Color::fromU8(18, 20, 24); /// the canvas background color
	Color gridColor = Color::fromU8(255, 255, 255, 12); /// the minor grid color
	Color gridStrongColor = Color::fromU8(255, 255, 255, 24); /// the major grid color
	Color connectionColor = Color::fromU8(200, 205, 215); /// the connection color
	Color validConnectionColor = Color::fromU8(90, 200, 110); /// the color of a valid connection preview while dragging a link
	Color connectionHighlightColor = Color::fromU8(255, 220, 120); /// the color of hovered connections and connections touching the hovered slot
	Color flowAnimationColor = Color::fromU8(255, 160, 60); /// the color of the animated flow pulse and dots
	f32 flowAnimationSpeed = 1.0f; /// the flow animation speed multiplier
	f32 flowAnimationCycle = 1.4f; /// the duration of one flow pulse in seconds
	f32 flowAnimationDepthDelay = 0.18f; /// the delay per connection chain depth in seconds
	f32 flowAnimationWidth = 1.5f; /// extra line width of a fully bright flow pulse at 100% UI scale
	u32 flowAnimationDotCount = 2; /// the number of moving dots on each animated connection
	f32 flowAnimationDotRadius = 3.0f; /// the radius of a moving flow dot at 100% UI scale
	f32 flowAnimationDotSpeed = 120.0f; /// the dot speed along the connection in screen pixels per second at 100% UI scale
	Color textColor = Color::fromU8(220, 224, 230); /// the node title and slot label color
	Color dimTextColor = Color::fromU8(140, 146, 156); /// the slot label color
	Color selectionColor = Color::fromU8(240, 150, 60); /// the selected node outline and marquee border color
	Color selectionFillColor = Color::fromU8(240, 150, 60, 35); /// the marquee selection fill color
	Color invalidConnectionColor = Color::fromU8(220, 80, 70); /// the color of an invalid connection preview
	Color disabledOverlayColor = Color::fromU8(0, 0, 0, 90); /// the overlay drawn over a disabled flowgraph
};

/// Various flags for the plot widget
enum class PlotFlags : u32
{
	None = 0,
	NoTitle = HUI_BIT(0), /// hide the plot title
	NoLegend = HUI_BIT(1), /// hide the legend
	NoMouseText = HUI_BIT(2), /// hide the text showing the mouse plot coordinates
	NoMenus = HUI_BIT(3), /// reserved for plot context menus
	NoBoxSelect = HUI_BIT(4), /// reserved for plot box selection
	NoZoom = HUI_BIT(5), /// disable mouse wheel zooming
	NoPan = HUI_BIT(6), /// disable mouse panning
	Crosshairs = HUI_BIT(7), /// draw crosshair lines at the mouse position
	NoFrame = HUI_BIT(8) /// do not draw the plot area frame and grid
};
HUI_ENUM_AS_FLAGS(PlotFlags);

/// Various flags for a plot axis
enum class PlotAxisFlags : u32
{
	None = 0,
	NoLabel = HUI_BIT(0), /// hide the axis label
	NoGridLines = HUI_BIT(1), /// do not draw the grid lines for this axis
	NoTickMarks = HUI_BIT(2), /// do not draw the tick marks for this axis
	NoTickLabels = HUI_BIT(3), /// do not draw the tick labels for this axis
	Opposite = HUI_BIT(4), /// draw the axis on the opposite side of the plot
	Invert = HUI_BIT(5), /// invert the axis direction
	Lock = HUI_BIT(6), /// prevent panning and zooming this axis
	AutoFit = HUI_BIT(7) /// always fit the axis to the plotted data
};
HUI_ENUM_AS_FLAGS(PlotAxisFlags);

/// Various flags for the plot legend
enum class PlotLegendFlags : u32
{
	None = 0,
	NoHighlight = HUI_BIT(0), /// do not highlight the legend entry under the mouse
	Horizontal = HUI_BIT(1) /// lay the legend entries out horizontally
};
HUI_ENUM_AS_FLAGS(PlotLegendFlags);

/// When the plot axes limits are applied
enum class PlotLimitsCond
{
	Once, /// apply the given limits only the first time, later they can be panned and zoomed
	Always, /// apply the given limits every frame
	AutoFit /// fit the axes to the plotted data every frame
};

/// A corner or side of the plot area, used by the legend and the mouse text
enum class PlotLocation
{
	NorthWest,
	North,
	NorthEast,
	West,
	Center,
	East,
	SouthWest,
	South,
	SouthEast
};

/// Settings for the plot widget
struct PlotSettings
{
	bool useThemeColors = true; /// if true the colors are read from the plot theme element
	f32 defaultHeight = 320; /// the default widget height when no height is provided
	f32 padding = 8; /// the outer padding at 100% UI scale
	f32 tickLength = 4; /// the tick mark length at 100% UI scale
	f32 labelSpacing = 4; /// the space between axis parts at 100% UI scale
	f32 titleHeight = 24; /// the title band height at 100% UI scale
	f32 legendPadding = 6; /// the legend padding at 100% UI scale
	f32 legendSwatchWidth = 18; /// the legend color swatch width at 100% UI scale
	f32 legendRowHeight = 20; /// the legend row height at 100% UI scale
	f32 mouseTextPadding = 6; /// the mouse coordinates text padding at 100% UI scale
	f32 zoomStep = 1.2f; /// the zoom multiplier for a single wheel step
	f32 minRange = 0.000001f; /// the minimum visible axis range
	f32 autoFitPadding = 0.05f; /// the relative padding added around the auto fitted data
	f32 scatterSize = 3; /// the scatter marker size at 100% UI scale
	f32 lineWidth = 1.5f; /// the default plot line width at 100% UI scale
	f32 barWidth = 0.67f; /// the default bar width in plot units
	f32 stemMarkerSize = 3; /// the stem and error bar cap size at 100% UI scale
	u32 maxLinePoints = 4096; /// the maximum number of points drawn for a single line or scatter series
	Color backgroundColor = Color::fromU8(24, 25, 29); /// the outer plot background color
	Color plotBackgroundColor = Color::fromU8(18, 19, 22); /// the plot area background color
	Color gridColor = Color::fromU8(255, 255, 255, 12); /// the minor grid color
	Color gridStrongColor = Color::fromU8(255, 255, 255, 28); /// the major grid color
	Color axisColor = Color::fromU8(90, 95, 105); /// the axis frame and tick color
	Color textColor = Color::fromU8(220, 224, 230); /// the title and axis label color
	Color dimTextColor = Color::fromU8(150, 155, 165); /// the tick label color
	Color legendBackgroundColor = Color::fromU8(30, 32, 38, 210); /// the legend background color
	Color legendBorderColor = Color::fromU8(255, 255, 255, 28); /// the legend border color
	Color crosshairColor = Color::fromU8(255, 255, 255, 70); /// the crosshair line color
	Color disabledOverlayColor = Color::fromU8(0, 0, 0, 90); /// the overlay drawn over a disabled plot
	Color heatmapColors[5] = {
		Color::fromU8(45, 60, 150),
		Color::fromU8(60, 180, 220),
		Color::fromU8(80, 200, 100),
		Color::fromU8(245, 210, 80),
		Color::fromU8(220, 65, 55)
	}; /// the heatmap gradient stops, from the lowest to the highest value
};

/// Various flags for the 3D plot widget
enum class Plot3DFlags : u32
{
	None = 0,
	NoTitle = HUI_BIT(0), /// hide the plot title
	NoLegend = HUI_BIT(1), /// hide the legend
	NoMouseText = HUI_BIT(2), /// hide the text showing the mouse plot coordinates
	NoZoom = HUI_BIT(3), /// disable mouse wheel zooming
	NoOrbit = HUI_BIT(4), /// disable orbit camera dragging
	NoPan = HUI_BIT(5), /// disable camera panning
	NoGrid = HUI_BIT(6), /// do not draw the wall grids
	NoBox = HUI_BIT(7), /// do not draw the bounding box
	NoAxes = HUI_BIT(8) /// do not draw the axis labels and tick labels
};
HUI_ENUM_AS_FLAGS(Plot3DFlags);

/// Various flags for a 3D plot axis
enum class Plot3DAxisFlags : u32
{
	None = 0,
	NoLabel = HUI_BIT(0), /// hide the axis label
	NoGridLines = HUI_BIT(1), /// do not draw the grid lines for this axis
	NoTickLabels = HUI_BIT(2), /// do not draw the tick labels for this axis
	Lock = HUI_BIT(3), /// prevent this axis from being changed by auto fitting
	AutoFit = HUI_BIT(4) /// always fit the axis to the plotted data
};
HUI_ENUM_AS_FLAGS(Plot3DAxisFlags);

/// Settings for the 3D plot widget
struct Plot3DSettings
{
	bool useThemeColors = true; /// if true the colors are read from the 3D plot theme element
	f32 defaultHeight = 380; /// the default widget height when no height is provided
	f32 padding = 8; /// the outer padding at 100% UI scale
	f32 titleHeight = 24; /// the title band height at 100% UI scale
	f32 legendPadding = 6; /// the legend padding at 100% UI scale
	f32 legendSwatchWidth = 18; /// the legend color swatch width at 100% UI scale
	f32 legendRowHeight = 20; /// the legend row height at 100% UI scale
	f32 labelSpacing = 4; /// the space between the legend swatch and its label at 100% UI scale
	f32 mouseTextPadding = 6; /// the mouse coordinates text padding at 100% UI scale
	f32 zoomStep = 1.15f; /// the camera zoom multiplier for a single wheel step
	f32 minZoom = 0.5f; /// the minimum camera zoom, lower values move the camera closer
	f32 maxZoom = 4.0f; /// the maximum camera zoom, higher values move the camera farther
	f32 cameraDistance = 1.8f; /// the camera distance in bounding box diagonals at zoom 1
	f32 projectionScale = 1.1f; /// the perspective projection scale relative to the smaller view side
	f32 nearPlane = 0.01f; /// the near clipping distance relative to the camera distance
	f32 autoFitPadding = 0.05f; /// the relative padding added around the auto fitted data
	f32 minAxisRange = 0.0001f; /// the minimum visible axis range
	f32 gridPixelSize = 70; /// the approximate screen spacing of the axis ticks
	f32 lineWidth = 1.5f; /// the default line width at 100% UI scale
	f32 pointSize = 4.0f; /// the default scatter point size at 100% UI scale
	f32 barSize = 0.3f; /// the default bar size in plot units
	u32 maxLinePoints = 4096; /// the maximum number of points drawn for a single 3D line series
	f32 ambientLight = 0.45f; /// the ambient light amount of the solid series, 0..1
	Point3 lightDirection = { 0.35f, 0.8f, 0.45f }; /// the light direction used to shade the solid series
	f32 defaultYaw = 0.7f; /// the default camera yaw in radians
	f32 defaultPitch = 0.45f; /// the default camera pitch in radians
	f32 minPitch = -1.5f; /// the minimum camera pitch in radians
	f32 maxPitch = 1.5f; /// the maximum camera pitch in radians
	Color backgroundColor = Color::fromU8(24, 25, 29); /// the plot background color
	Color gridColor = Color::fromU8(255, 255, 255, 12); /// the minor wall grid color
	Color gridStrongColor = Color::fromU8(255, 255, 255, 28); /// the major wall grid color
	Color axisColor = Color::fromU8(90, 95, 105); /// the box edge and tick color
	Color boxColor = Color::fromU8(70, 75, 85); /// the bounding box color
	Color textColor = Color::fromU8(220, 224, 230); /// the title and axis label color
	Color dimTextColor = Color::fromU8(150, 155, 165); /// the tick label color
	Color legendBackgroundColor = Color::fromU8(30, 32, 38, 210); /// the legend and mouse text background color
	Color legendBorderColor = Color::fromU8(255, 255, 255, 28); /// the legend and mouse text border color
	Color disabledOverlayColor = Color::fromU8(0, 0, 0, 90); /// the overlay drawn over a disabled plot
};

/// Settings for the markdown widget, the fonts are theme font names
struct MarkdownSettings
{
	bool useThemeColors = true; /// if true the colors are read from the markdown theme element
	const char* bodyFont = "normal"; /// the theme font used for the body text
	const char* boldFont = "normal-bold"; /// the theme font used for bold text
	const char* italicFont = "normal-italic"; /// the theme font used for italic text
	const char* boldItalicFont = "normal-bold"; /// the theme font used for bold italic text
	const char* codeFont = "markdown-code"; /// the theme font used for inline and block code
	const char* headingFonts[6] = { "large-bold", "title", "heading", "medium-bold", "normal-bold", "small-bold" }; /// the theme fonts for heading levels 1 to 6
	Color textColor = Color::fromU8(220, 224, 230); /// the body text color
	Color headingColor = Color::fromU8(240, 242, 246); /// the heading text color
	Color linkColor = Color::fromU8(110, 170, 255); /// the link text and underline color
	Color linkHoverColor = Color::fromU8(160, 205, 255); /// the link color while hovered
	Color codeTextColor = Color::fromU8(240, 200, 150); /// the inline and block code text color
	Color codeBackgroundColor = Color::fromU8(255, 255, 255, 12); /// the code block background color
	Color quoteBarColor = Color::fromU8(120, 130, 145); /// the block quote bar color
	Color quoteTextColor = Color::fromU8(180, 186, 196); /// the block quote text color
	Color ruleColor = Color::fromU8(255, 255, 255, 45); /// the horizontal rule color
	Color bulletColor = Color::fromU8(180, 186, 196); /// the list bullet color
	f32 lineSpacing = 3; /// extra spacing between the lines of a block at 100% ui scale
	f32 blockSpacing = 10; /// spacing between blocks at 100% ui scale
	f32 headingSpacing = 6; /// extra spacing above a heading at 100% ui scale
	f32 listIndent = 20; /// list item indentation per level at 100% ui scale
	f32 quoteIndent = 14; /// block quote content indentation at 100% ui scale
	f32 quoteBarWidth = 3; /// block quote bar width at 100% ui scale
	f32 codePadding = 8; /// code block background padding at 100% ui scale
	f32 codeLineSpacing = 0; /// spacing between the lines of a code block at 100% ui scale
	f32 ruleSpacing = 10; /// the height of the horizontal rule row at 100% ui scale
	f32 bulletRadius = 2.0f; /// the list bullet radius at 100% ui scale
	Color tableBorderColor = Color::fromU8(255, 255, 255, 36); /// the table grid color
	Color tableHeaderBackgroundColor = Color::fromU8(255, 255, 255, 16); /// the table header row background color
	Color findMatchColor = Color::fromU8(255, 205, 80, 80); /// the background of every find match
	Color taskBoxColor = Color::fromU8(170, 178, 190); /// the task list checkbox frame color
	Color taskCheckColor = Color::fromU8(120, 200, 140); /// the task list checkbox check color
	Color codeButtonColor = Color::fromU8(255, 255, 255, 26); /// the code block copy button background color
	Color codeButtonTextColor = Color::fromU8(210, 215, 225); /// the code block copy button text color
	f32 tableCellPaddingX = 8; /// the horizontal table cell padding at 100% ui scale
	f32 tableCellPaddingY = 4; /// the vertical table cell padding at 100% ui scale
	f32 tableMinColumnWidth = 32; /// the minimum table column content width at 100% ui scale
	f32 taskBoxSize = 11; /// the task list checkbox size at 100% ui scale
	f32 codeButtonPadding = 6; /// the code block copy button padding at 100% ui scale
	f32 codeButtonMargin = 8; /// the code block copy button margin from the panel corner at 100% ui scale
};

/// Settings for the table widget
struct TableSettings
{
	f32 defaultColumnWidth = 100; /// the initial column width at 100% ui scale
	f32 minColumnWidth = 10; /// the minimum column width at 100% ui scale
	f32 resizeHandleWidth = 4; /// the column resize hit area width at 100% ui scale
};

/// Settings for the hierarchy widget
struct HierarchySettings
{
	f32 autoScrollEdge = 24; /// the height of the top and bottom edge zone that triggers auto scroll while dragging a row, at 100% ui scale
	f32 autoScrollSpeed = 600; /// the maximum auto scroll speed while dragging a row, in pixels per second at 100% ui scale
};

/// Various HorusUI per-context global settings
struct Settings
{
	Services services;
	f32 textCaretBlinkSpeed = 2.0f;
	bool textCaretBlinkEnable = true;
	f32 textScrollStepAmount = 30; /// scroll pixel amount when moving inside text input
	u32 defaultAtlasSize = 4096; /// default atlas textures size in pixels
	OverlayToolbarSettings overlayToolbars; /// settings for overlay toolbars
	AnimationEditorSettings animationEditor; /// settings for the Animation editor widget
	LottieSettings lottie; /// settings for the Lottie player widget
	SequencerSettings sequencer; /// settings for the sequencer widget
	PerfProfilerSettings perfProfiler; /// settings for the performance profiler widget
	FlowGraphSettings flowgraph; /// settings for the flowgraph widget
	PlotSettings plot; /// settings for the plot widget
	Plot3DSettings plot3d; /// settings for the 3D plot widget
	MarkdownSettings markdown; /// settings for the markdown widget
	TableSettings table; /// settings for the table widget
	HierarchySettings hierarchy; /// settings for the hierarchy widget
	Point defaultLayoutPadding = {10, 10};
	Point defaultScrollViewPadding = { 10, 10 };
	Point defaultWidgetPadding = { 0, 0 };
	f32 defaultWidgetWidth = 150;
	u32 textBufferMaxSize = 1024 * 1024 * 5;/// 5MB of text on screen at once its more than enough for now
	u32 pointBufferMaxSize = 500000; /// more than enough for a full screen of lines, around 5MB
	SliderDragDirection sliderDragDirection = SliderDragDirection::Any; /// allows to change slider value from any direction drag, vertical or horizontal
	bool sliderInvertVerticalDragAmount = false; /// if true and vertical sliding allowed, it will invert the drag amount
	f32 dragStartDistance = 3; /// the max distance after which a dragging operation starts to occur when mouse down and moved, in pixels
	f32 whiteImageUvBorder = 0.001f; /// this value is subtracted from the white image used to draw lines, to avoid black border artifacts
	bool lineAntiAliasing = false; /// if true, lines will have anti-aliasing applied to their edges
	f32 lineAntiAliasingSkirtWidthPixels = 1.0f; /// width of the anti-aliasing skirt in pixels
	f32 lineHeight = 26; /// the total height of a widget line, including padding, before ui scaling; overrides theme heights unless widgetSetNextHeight() or an explicit height argument is used. Set to 0 to use theme heights.
	f32 minScrollViewHandleSize = 20.0f; /// the minimum allowed scroll handle size (height)
	f32 deltaTime = 0; /// you need to set this if you want to use the built in animations, otherwise they will not animate because they rely on this value to compute animation progress. This is the time elapsed between the current frame and the previous frame, in seconds
	bool scaleScrollViewHeight = false;
	bool scaleLayouts = true;
	DockingGuidesStyle dockingStyle = DockingGuidesStyle::Auto; /// resolves to native windows guides when the platform can position toplevel windows and read the global cursor, otherwise inside-native-windows guides (e.g. on Wayland)
	//TODO: this could be per native window
	bool platformDesktopCoordinates = true; /// true when the platform can position toplevel windows and read the global cursor, resolved at contextCreate from Services::hasDesktopCoordinates; false on Wayland
	bool dockAllowUndockingToNewNativeWindow = true; /// allow view tabs to be undocked as native OS windows, outside of the main window, else windows will only be allowed to dock in their owner OS windows; forced false when platformDesktopCoordinates is false
	f32 dockNodeSpacing = 3;
	f32 dockNodeResizeSplitterHitSize = 6;
	f32 dockNodeMinSize = 100;
	f32 dockIndicatorBoxScale = 1.0f;
	f32 dockIndicatorBoxSpacing = 4;
	f32 dockNodeDockingSizeRatio = 0.33f; /// ratio of the new size of a docked node in regard to the node we're docking in (if dockNodeProportionalResize is true)
	f32 dockNodeRootDockingHitSize = 40;
	f32 dockNodeDockingHitSizeRatio = 0.5f; /// unit percent from the size of a window used for the docking hit box
	f32 dockTabImageTextSpacing = 4;
	f32 movePopupMaxDistanceTrigger = 5; /// distance of dragging with mouse for when to initiate popup dragging
	f32 customFileDialogWidth = 460; /// the popup width of the custom file dialog
	f32 customFileDialogEntriesHeight = 220; /// the height of the entries list of the custom file dialog
	f32 colorPickerPopupWidth = 520; /// the popup width of the color picker
	f32 dateTimePickerPopupWidth = 300; /// the popup width of the date time picker
	f32 customFileDialogPreviewWidth = 250; /// the width of the preview panel in the custom file dialog (when a preview callback is provided)
	f32 defaultBulletTextSpacing = 5; /// space size between bullet/check/radio and the label, might get overriden by the theme settings
	f32 defaultButtonGroupLabelSideSpacing = 6; /// horizontal spacing between text and segment border in button groups, might get overriden by the theme settings
	f32 defaultCircularSliderLabelSpacing = 4; /// space between the circular slider circle and the label under it, might get overriden by the theme settings
	u32 tabSize = 4; /// tab size in spaces
	u32 historyMaxEntries = 200; /// maximum number of undoable entries kept in the history at context creation, zero means unlimited, use historySetMaxEntries to change it at runtime
	bool fpsThrottleEnable = false; /// if true, the UI will throttle the FPS when there is no activity
	u32 fpsThrottleMinFps = 10; /// the minimum FPS to throttle to when idle
	u32 fpsThrottleMaxFps = 60; /// the maximum FPS to run at when there is activity
	f32 fpsThrottleGradualTime = 1.0f; /// the time it takes to reach the minimum FPS when idle, in seconds
};

/// A named value substituted in a translated text at runtime, where the text contains {{name}} tokens.
/// The value can be a string or any common numeric type.
struct HUI_STRUCT_API TranslationVar
{
	TranslationVar(const char* name, const char* value);
	TranslationVar(const char* name, const std::string& value);
	TranslationVar(const char* name, bool value);
	TranslationVar(const char* name, i32 value);
	TranslationVar(const char* name, u32 value);
	TranslationVar(const char* name, i64 value);
	TranslationVar(const char* name, u64 value);
	TranslationVar(const char* name, f32 value);
	TranslationVar(const char* name, f64 value);

	std::string name;
	std::string value;
};

/// Options for the icon button
enum class IconButtonFlags
{
	None = 0,
	DropDownArrow = 1 << 0, /// draw a drop down arrow on the right side of the button
	LinkedArrow = 1 << 1, /// the arrow and the button share hover and both return Button when pressed
};
HUI_ENUM_AS_FLAGS(IconButtonFlags);

/// What part of an icon button was pressed
enum class IconButtonResult
{
	None = 0,
	Button = 1,
	Arrow = 2,
};
/// The maximum number of custom icons drawn in the left gutter of a hierarchy row
static constexpr u32 hierarchyMaxLeftIcons = 8;
/// The maximum number of custom buttons drawn after a hierarchy row label
static constexpr u32 hierarchyMaxRowButtons = 4;

/// Flags for a hierarchy row, resolved by the data source for each row
enum class HierarchyItemFlags : u32
{
	None = 0,
	HasChildren = HUI_BIT(0),
	Expanded = HUI_BIT(1),
	Selected = HUI_BIT(2),
	Disabled = HUI_BIT(3)
};
HUI_ENUM_AS_FLAGS(HierarchyItemFlags);

/// An icon drawn in the left gutter of a hierarchy row, before the indentation
struct HierarchyLeftIcon
{
	HImage image = 0;
	bool visible = true; /// false hides it unless the row is hovered, useful for editor flags like visibility or lock
	bool dimmed = false; /// draw at reduced alpha while the flag is off
};

/// A button drawn after a hierarchy row label
struct HierarchyRowButton
{
	HImage image = 0;
};

/// The data supplied by the application for one hierarchy row
struct HierarchyItemInfo
{
	const char* label = nullptr;
	HImage icon = 0; /// object icon drawn before the label
	HImage iconOverlay = 0; /// optional icon drawn over the object icon at the same size, for status overlays like locked or added
	HImage endIcon = 0; /// optional icon drawn at the far right of the row
	Color textColor = Color::transparent; /// optional custom label color, transparent keeps the theme color
	HierarchyItemFlags flags = HierarchyItemFlags::None;
	u32 depth = 0; /// the indentation level of the row
	HierarchyLeftIcon leftIcons[hierarchyMaxLeftIcons];
	u32 leftIconCount = 0;
	HierarchyRowButton buttons[hierarchyMaxRowButtons];
	u32 buttonCount = 0;
};

/// The application data source of the hierarchy widget, all rows are addressed by their visible index
struct HierarchyDataSource
{
	void* userData = nullptr;
	/// Returns the number of visible rows, the flattened expanded hierarchy
	u32 (*getItemCount)(void* userData) = nullptr;
	/// Fills the info for a row index, return false to skip the row
	bool (*getItem)(void* userData, u32 index, HierarchyItemInfo& outItem) = nullptr;
	/// The number of left gutter icon slots reserved for every row, 0 for none
	u32 leftIconCount = 0;
};

/// The in-place rename state of a hierarchy row, drawn instead of the row label
struct HierarchyRenameState
{
	i32 index = -1; /// the row index being renamed, -1 when no rename is active
	char* text = nullptr; /// the text buffer edited by the user
	u32 textSize = 0; /// the size of the text buffer
	bool started = false; /// set true to focus the input and select all its text
	bool cancelled = false; /// [out] true when the rename was cancelled with Esc
	bool finished = false; /// [out] true when the rename input lost focus
	bool hadFocus = false; /// internal, tracks that the input got focus at least once
};

/// How a dragged hierarchy row would be dropped relative to the target row
enum class HierarchyDropMode : u32
{
	None = 0,
	Before, /// insert before the target row
	After, /// insert after the target row
	Into /// become a child of the target row
};

/// The drag and reorder state of a hierarchy widget, owned by the caller and kept between frames
struct HierarchyDragState
{
	bool dragging = false; /// true while a row is dragged past the start threshold
	i32 draggedRow = -1; /// the row index the drag started on, -1 when idle
	i32 hoveredRow = -1; /// the row under the mouse while dragging
	HierarchyDropMode dropMode = HierarchyDropMode::None; /// how the dragged row would be dropped on hoveredRow
	Rect indicatorRect; /// screen rect of the drop indicator line drawn this frame
	Point dragStartMouse; /// internal, the mouse position at the drag start
};

/// A reorder reported by the hierarchy widget, the application applies it to its data source
struct HierarchyMove
{
	bool moved = false; /// true when a drop was reported this frame
	i32 fromRow = -1; /// the row the drag started on
	i32 toRow = -1; /// the row it was dropped on
	HierarchyDropMode mode = HierarchyDropMode::None; /// before/after/into the target row
};

/// The interaction result of a hierarchy widget frame
struct HierarchyResult
{
	i32 clicked = -1; /// the row clicked in the label/row area
	i32 doubleClicked = -1; /// the row double clicked
	bool doubleClickedOnLabel = false; /// the double click was on the label part of the row
	i32 rightClicked = -1; /// the row right clicked
	i32 pressed = -1; /// the row that received a left mouse down this frame
	bool pressedOnLabel = false; /// the mouse down was on the label part of the row
	i32 arrowClicked = -1; /// the row whose expand/collapse arrow was clicked
	i32 hovered = -1; /// the row under the mouse
	i32 leftIconClicked = -1; /// the row whose left gutter icon was clicked
	u32 leftIconIndex = 0; /// the index of the left gutter icon that was clicked
	i32 buttonClicked = -1; /// the row whose trailing button was clicked
	u32 buttonIndex = 0; /// the index of the trailing button that was clicked
	i32 endIconClicked = -1; /// the row whose far right end icon was clicked
	HierarchyMove move; /// a reorder reported on drop, only when a drag state is passed
	bool focused = false; /// true while this widget owns the keyboard focus (taken on a row press) and its dock window/tab is the focused one
	i32 keyFocusRow = -1; /// the row keyboard navigation (up/down) moved to, the app should select it
	i32 keyCollapseRow = -1; /// the row to collapse (left arrow on an expanded row)
	i32 keyExpandRow = -1; /// the row to expand (right arrow on a collapsed row)
	i32 keyRenameRow = -1; /// the row to start renaming (F2), the selected row or the one under the mouse
	// layout values in screen pixels, so applications can position overlays and drop indicators
	f32 rowHeight = 0.0f;
	f32 iconSize = 0.0f;
	f32 leftGutterWidth = 0.0f;
	f32 indentWidth = 0.0f;
	i32 firstVisible = 0;
	i32 lastVisible = -1;
	Rect contentRect; /// the rect of the row area, the row at index i starts at contentRect.y + i * rowHeight
};
/// The property types supported by the inspector widget
enum class InspectorPropertyType : u32
{
	U8, I8, U16, I16, U32, I32, U64, I64,
	F32, F64,
	Vec2, Vec3, Vec4, /// f32 components
	Vec2D, Vec3D, Vec4D, /// f64 components
	Bool,
	String, /// char buffer with textSize
	Ref, /// object reference with drop support
	ColorFloat, /// Color with float channels
	ColorByte, /// packed 0xAABBGGRR u32
	Enum, /// dropdown from items
	Label, /// read only text, the value pointer is the const char* text
	Custom, /// custom value widget supplied by the caller
	Count
};

/// A single property row drawn by the inspector
struct InspectorPropertyInfo
{
	const char* name = nullptr;
	InspectorPropertyType type = InspectorPropertyType::F32;
	void* value = nullptr; /// pointer to the edited value
	const void* defaultValue = nullptr; /// copied back on Reset from the label context menu, nullptr disables reset
	f32 minValue = 0.0f; /// ranged editors when minValue < maxValue
	f32 maxValue = 0.0f;
	f32 scrollStep = 0.01f; /// slider drag step
	const char* formatStr = nullptr; /// printf format for numeric displays, nullptr uses defaults
	const char* indeterminateStr = nullptr; /// shown when the value differs across a multi selection
	// enum
	const char** enumItems = nullptr;
	u32 enumItemCount = 0;
	// string
	u32 textSize = 0;
	// ref
	const char* refTypeName = nullptr;
	const char* refValueAsString = nullptr;
	HImage refTargetIcon = 0;
	HImage refClearIcon = 0;
	HImage refObjectIcon = 0;
	u32 refObjectType = 0;
	bool* refModified = nullptr;
	// custom value widget drawn in the value column, both parameters are passed through
	void (*customValueWidget)(void* userData, void* value);
	void* userData = nullptr;
	// out: the value changed this frame
	bool changed = false;
};

/// A named group of properties, drawn as an expandable section, expanded by default
struct InspectorGroup
{
	const char* name = nullptr; /// nullptr draws the properties without an expandable wrapper
	bool* expanded = nullptr; /// nullptr uses internal state, expanded by default
	InspectorPropertyInfo* properties = nullptr;
	u32 propertyCount = 0;
};

/// The parameters of an inspector widget
struct InspectorParams
{
	const char* id = "inspector"; /// unique id, seeds the scroll and internal state
	InspectorGroup* groups = nullptr;
	u32 groupCount = 0;
	f32 height = 0.0f; /// 0 fills the remaining layout height
	f32 labelColumnWidth = 110.0f;
	Point* scrollOffset = nullptr; /// persistent scroll position, nullptr uses internal state
};
/// The animation editor toolbar actions, used by the application to build its own toolbar
enum class AnimationEditorAction
{
	Play, /// toggles playback, restarts from the beginning when the cursor is at the end
	KeyframesMode, /// switches to the keyframes view
	CurvesMode, /// switches to the curves view
	AddKey, /// adds a key at the playhead on the selected or first enabled channel
	DeleteSelected, /// deletes the selected keys
	ToggleSnap, /// toggles snapping to frames
	ZoomOut, /// zooms the time axis out
	ZoomIn, /// zooms the time axis in
	FitView, /// fits the whole time range in the visible width
};
/// The sequencer toolbar actions, can be used to build a custom toolbar when
/// the built in one is hidden with SequencerSettings::showToolbar
enum class SequencerAction
{
	Play, /// toggles playback, restarts from the beginning when the cursor is at the end
	AddSegment, /// adds a segment at the playhead on the selected or first track
	DeleteSelected, /// deletes the selected segments
	ToggleSnap, /// toggles snapping to frames
	ZoomOut, /// zooms the time axis out
	ZoomIn, /// zooms the time axis in
	FitView, /// fits the whole time range in the visible width
};
/// The performance profiler toolbar actions, can be used to build a custom toolbar
/// when the built in one is hidden with PerfProfilerSettings::showToolbar
enum class PerfProfilerAction
{
	PreviousFrame, /// selects the frame before the selected one
	NextFrame, /// selects the frame after the selected one
	LatestFrame, /// selects the newest frame and follows it
	FitView, /// fits the whole selected frame in the visible width
	TogglePause, /// stops or resumes adding new frames to the state
	Clear, /// clears the state frames and the profiler capture
};
/// An automatic marker scope, begins a marker on construction and ends it on destruction
struct HUI_STRUCT_API PerfProfilerScope
{
	PerfProfilerScope(const char* name, const Color& color = Color::transparent);
	PerfProfilerScope(const char* name, const char* file, u32 line, const Color& color = Color::transparent);
	~PerfProfilerScope();
	PerfProfilerScope(const PerfProfilerScope&) = delete;
	PerfProfilerScope& operator=(const PerfProfilerScope&) = delete;
};
/// An automatic frame scope, begins a profiler frame on construction and ends it on destruction
struct HUI_STRUCT_API PerfProfilerFrameScope
{
	explicit PerfProfilerFrameScope(const char* name = nullptr);
	~PerfProfilerFrameScope();
	PerfProfilerFrameScope(const PerfProfilerFrameScope&) = delete;
	PerfProfilerFrameScope& operator=(const PerfProfilerFrameScope&) = delete;
};

#define HUI_PERF_CONCAT_INNER(a, b) a##b
#define HUI_PERF_CONCAT(a, b) HUI_PERF_CONCAT_INNER(a, b)
/// Automatically profile the current scope with a named marker, capturing the file and line
#define HUI_PERF_SCOPE(name) hui::PerfProfilerScope HUI_PERF_CONCAT(huiPerfScope, __COUNTER__)(name, __FILE__, __LINE__)
/// Automatically profile the current scope with a named and colored marker, capturing the file and line
#define HUI_PERF_SCOPE_COLOR(name, color) hui::PerfProfilerScope HUI_PERF_CONCAT(huiPerfScope, __COUNTER__)(name, __FILE__, __LINE__, color)
/// Automatically profile the current function, capturing the file and line
#define HUI_PERF_FUNCTION() HUI_PERF_SCOPE(__FUNCTION__)
/// Automatically profile the current application frame
#define HUI_PERF_FRAME(name) hui::PerfProfilerFrameScope HUI_PERF_CONCAT(huiPerfFrame, __COUNTER__)(name)

/// Callback used by the undo history to revert or reapply an entry
/// \param userData the user data provided to historyPush
typedef void (*HistoryCallback)(void* userData);

/// Callback used by the undo history to release the user data of an entry that is discarded
/// Called when an entry is cleared, replaced by a newer action or removed by the history limit
/// \param userData the user data provided to historyPush
typedef void (*HistoryDiscardCallback)(void* userData);

//////////////////////////////////////////////////////////////////////////
// Core
//////////////////////////////////////////////////////////////////////////

/// Create a new context
/// \param settings the startup context user defined settings
/// \return the created context handle
HUI_API HContext contextCreate(const Settings& settings);

/// Set the current context
/// \param ctx the context
HUI_API void contextSet(HContext ctx);

/// \return the current context
HUI_API HContext contextGet();

/// Delete a context
/// \param ctx the context to be deleted
HUI_API void contextDestroy(HContext ctx);

/// \return the context settings reference so you can read/modify them in realtime
HUI_API Settings& contextGetSettings();

/// Update the UI context, process input events, update animations, etc. This must be called once per frame, before frameBegin()
HUI_API void contextUpdate();

/// Begin a frame which means the rendering of UI across one or many windows. This must be called first when rendering UI
HUI_API void frameBegin();

/// Ends an UI frame
HUI_API void frameEnd();

/// Begin the UI render commands, called between frameBegin/frameEnd to render the UI
HUI_API void renderBegin();
/// End the UI render commands
HUI_API void renderEnd();

/// Get the duration of the last UI frame in milliseconds
HUI_API f32 frameTimeGetLastMs();

/// Get the peak (maximum) UI frame time in milliseconds since app start
HUI_API f32 frameTimeGetPeakMs();

/// Get the average UI frame time in milliseconds (rolling one second window)
HUI_API f32 frameTimeGetAvgMs();

/// Add a render callback at the current UI command list position 
/// A render callback is called when the UI is rendered, used to issue custom rendering commands
/// \param callback the callback, called with the native window the commands are rendered on
HUI_API void renderCallbackAdd(RenderCallback callback);

/// \return true if there is nothing to do in the UI (like redrawing or layout computations), used to not render continuously when its not needed, for applications that do not need realtime continuous rendering
HUI_API bool hasNothingToDo();

/// This will disable rendering functions, used when only widget logic needs to be run, but no drawing, used mostly internally for layout computations
/// \param disable if true, disable the rendering functions
HUI_API void skipRenderingThisFrame(bool disable);

/// Call this when you need to repaint the UI, due to data/layout changes
HUI_API void forceRepaint();

/// If called, rendering and input will be ignored until the frameEnd and the loop will redraw again, used mostly internally when layout is computed
HUI_API void skipFrame();

/// Copy UTF8 text to the clipboard
/// \param text the null ended UTF8 text
/// \return true if text was copied to clipboard
HUI_API bool clipboardSetText(const char* text);

/// Paste UTF8 from clipboard
/// \param outText a pointer to a buffer where to store the text, provided by user
/// \param maxTextSize the available text buffer size
/// \return true if text was pasted
HUI_API bool clipboardGetText(char* outText, u32 maxTextSize);

/// \return the current input event which was popped from the event queue
HUI_API const InputEvent& inputEventGet();

/// Cancel the current event, after this function call the event will be null, so no widget/window will react
HUI_API void inputEventCancel();

/// Add an input event to the queue, usually used by input providers to push events to event queue
/// \param event the input event to add
HUI_API void inputEventAdd(const InputEvent& event);

/// Signal that the mouse was moved, used by input providers
/// \param moved true if the mouse moved since the last frame
HUI_API void inputSetMouseMoved(bool moved);

/// \return the input event count in the event queue
HUI_API size_t inputEventGetCount();

/// \return the input event at the index
/// \param index the event index (maximum is getInputEventCount())
HUI_API InputEvent inputEventGetAtIndex(size_t index);

/// Set the current input event, usually called by input providers
/// \param event the event to be set
HUI_API void inputEventSet(const InputEvent& event);

/// Clear the input event queue, usually called by input providers
HUI_API void inputEventClearQueue();

/// Set the current mouse cursor type
/// \param type the cursor type
HUI_API void mouseCursorSetType(MouseCursorType type);

/// Create a mouse cursor from a bitmap
/// \param pixels the 32bit color bitmap, RGBA
/// \param width width of the cursor bitmap
/// \param height height of the cursor bitmap
/// \param hotSpotX the cursor pointer hot spot X coordinate, relative to the bitmap size
/// \param hotSpotY the cursor pointer hot spot Y coordinate, relative to the bitmap size
/// \return the created mouse cursor
HUI_API HMouseCursor mouseCursorCreate(Rgba32* pixels, u32 width, u32 height, u32 hotSpotX = 0, u32 hotSpotY = 0);

/// Delete a custom mouse cursor
/// \param cursor the cursor to be deleted
HUI_API void mouseCursorDestroy(HMouseCursor cursor);

/// Set the current custom mouse cursor
/// \param cursor the custom mouse cursor to be set
HUI_API void mouseCursorSet(HMouseCursor cursor);

//////////////////////////////////////////////////////////////////////////
// Windowing & docking functions
//////////////////////////////////////////////////////////////////////////

/// Set the current native OS window, used before drawing its docking layout
/// \param nativeWnd the native window handle
HUI_API void nativeWindowSetCurrent(HNativeWindow nativeWnd);
/// Create the root dock node of a native window, all windows must be docked in a node tree under this root
/// \param nativeWnd the native window handle
/// \return the id of the root dock node
HUI_API DockNodeId dockNodeCreateRoot(HNativeWindow nativeWnd);
/// Delete all the children nodes of a root dock node, removing the windows docked in them
/// \param rootNodeId the root dock node id
HUI_API void dockNodeDeleteChildren(DockNodeId rootNodeId);
/// Split a dock node into two sibling nodes
/// \param nodeId the dock node id to split
/// \param splitType the split direction
/// \param firstNodeSizeUnitPercent the size of the first node in unit percent (0..1)
/// \param outNodeId1 receives the id of the first resulting node
/// \param outNodeId2 receives the id of the second resulting node
HUI_API void dockNodeSplit(DockNodeId nodeId, DockNodeSplitType splitType, f32 firstNodeSizeUnitPercent, DockNodeId* outNodeId1, DockNodeId* outNodeId2);
/// Assign a window to a dock node, must be called before windowBegin for the window
/// \param parentNode the dock node id where the window will be docked
/// \param windowId the window id
HUI_API void dockNodeSetWindow(DockNodeId parentNode, const char* windowId);
/// Recalculate the dock node layout sizes based on the native window sizes
HUI_API void dockNodeLayoutRecalculate();
/// Restrict docking to a dock node subtree, so windows can only be docked inside it.
/// Used to keep chrome windows pinned: windows cannot be docked into or around the chrome
/// windows, the native window edges dock relative to the dock area, and dropping on a chrome
/// window docks next to the dock area in that direction. The content area can still be split
/// full width or full height (top below the toolbars, bottom of the window). Set the dock area
/// to the root child that holds the content, below the menu/toolbar windows.
/// The dock area is saved and restored with the docking layout state.
/// \param nodeId the dock node acting as the dock area, 0 to allow docking anywhere
HUI_API void dockNodeSetDockArea(DockNodeId nodeId);
/// Restrict docking to the highest dock node below the native window root that contains the window.
/// Useful after loading a layout, when the node ids are not known
/// \param windowId the window id, it must be docked
HUI_API void dockNodeSetDockAreaByWindow(const char* windowId);
/// \return the dock area dock node id, 0 if docking is not restricted
HUI_API DockNodeId dockNodeGetDockArea();

/// Begin a dockable window widget, must be called inside a layout
/// \param windowId the unique window id
/// \param title the window title
/// \param initialRect optional initial window rect, in window coordinates
/// \param img optional window icon image
/// \return true if the window is visible and its layout was begun
HUI_API bool windowBegin(const char* windowId, const char* title, Rect* initialRect = nullptr, HImage img = 0);
/// End the window widget
HUI_API void windowEnd();
/// Set a window visible or hidden
/// \param windowId the window id
/// \param visible true to show, false to hide the window
HUI_API void windowSetVisible(const char* windowId, bool visible);
/// \return true if the window is not closed, it will be shown on the next frame when windowBegin is called
/// \param windowId the window id
HUI_API bool windowIsVisible(const char* windowId);
/// Set the flags for the next window drawn
/// \param flags the window flags
HUI_API void windowSetNextFlags(WindowFlags flags);
/// Set a fixed size for the next window drawn, the dock node will keep this size instead of scaling with the native window, 0 means auto for that axis
/// Call this every frame only for windows that must stay fixed, such as menu/toolbar chrome. Setting it every frame for a resizable panel forces it back to this size on each dock layout recalculation, overriding the user's splitter position.
/// \param width the fixed width, 0 for auto
/// \param height the fixed height, 0 for auto
HUI_API void windowSetNextSize(f32 width, f32 height);
/// Give keyboard focus to a window
/// \param windowId the window id
HUI_API void windowSetFocus(const char* windowId);
/// Dock a window into another window
/// \param windowId the window id to dock
/// \param targetWindowId the target window id where to dock into
/// \param dockType the docking mode
HUI_API void windowDock(const char* windowId, const char* targetWindowId, DockType dockType);
/// Undock a window, making it floating
/// \param windowId the window id
/// \param windowPos optional position of the undocked window, in window coordinates
HUI_API void windowUndock(const char* windowId, const Point& windowPos = Point());
/// Debug print the docking layout to stdout
HUI_API void windowDebugPrint();
/// \return true if the mouse is over the current window
HUI_API bool windowIsMouseOver();
/// Capture the mouse input to the current window
HUI_API void windowSetCapture();
/// Release the mouse capture from the current window
HUI_API void windowReleaseCapture();
/// \return the window client rect
HUI_API Rect windowGetClientRect();
/// \param windowId the id of the window to get the client rect of
/// \return the window client rect, used usually to render custom scenes
HUI_API Rect windowGetClientRectByWindowId(const char* windowId);
/// Save the current docking layout to a state object in memory
/// Existing windows not present in a later loaded state are left untouched
/// Save before the window close event is processed, the closing native window's docking layout is destroyed in frameBegin
/// \param dockingState the state object to save into
HUI_API void dockingStateSaveInMemory(WindowsDockingState& dockingState);
/// Load a saved docking layout state, reattaching the existing windows and creating the saved ones
/// Existing windows that are not part of the state are left untouched
/// Do not call between windowBegin and windowEnd
/// \param dockingState the state object to load
/// \return true if the state was valid and was loaded
HUI_API bool dockingStateLoadFromMemory(const WindowsDockingState& dockingState);

///////////////////////////////////////////////////////////////////////////
// Overlay toolbar functions (immediate mode dockable toolbars over a client rect)
///////////////////////////////////////////////////////////////////////////

/// Begin the overlay toolbar system for a viewport rect
/// \param viewportRect the viewport rect in window coordinates
HUI_API void overlayToolbarsBegin(const Rect& viewportRect);

/// End the overlay toolbar system
HUI_API void overlayToolbarsEnd();

/// Begin an overlay toolbar. Returns true if the toolbar is open/visible.
/// \param id the unique toolbar id
/// \param title the toolbar title (shown when collapsed)
/// \param dockZone the dock zone (default Floating)
/// \param layout the toolbar layout (default Horizontal)
/// \return true if toolbar is open, false if collapsed/hidden
HUI_API bool overlayToolbarBegin(const char* id, const char* title, OverlayDockZone dockZone = OverlayDockZone::Floating, OverlayToolbarLayout layout = OverlayToolbarLayout::Horizontal);

/// End the current overlay toolbar
HUI_API void overlayToolbarEnd();

/// Add a button to the current toolbar
/// \param elementId the unique element id inside the toolbar
/// \param label the button label
/// \param icon the button icon image
/// \param onClick the function called when clicked
/// \param tooltip the button tooltip text
/// \return true if clicked
HUI_API bool overlayToolbarButton(const char* elementId, const char* label, HImage icon = 0, void (*onClick)() = nullptr, const char* tooltip = nullptr);

/// Add a toggle button to the current toolbar
/// \param elementId the unique element id inside the toolbar
/// \param label the toggle label
/// \param iconOff the image shown when the toggle is off
/// \param iconOn the image shown when the toggle is on
/// \param toggleValue the bool value of the toggle
/// \param onToggle callback when the toggle value changes (receives the new value)
/// \param tooltip the toggle tooltip text
/// \return true if toggled
HUI_API bool overlayToolbarToggle(const char* elementId, const char* label, HImage iconOff, HImage iconOn, bool* toggleValue, void (*onToggle)(bool) = nullptr, const char* tooltip = nullptr);

/// Add a dropdown list button to the current toolbar, showing the selected item.
/// The chosen item is reported through the onSelect callback
/// \param elementId the unique element id inside the toolbar
/// \param items the array of item labels
/// \param itemCount the number of items
/// \param selectedIndex the currently selected item index (in/out)
/// \param onSelect callback when an item is selected (receives the new index)
/// \param icon optional icon shown before the text
/// \param tooltip the dropdown tooltip text
HUI_API void overlayToolbarDropdown(const char* elementId, const char** items, u32 itemCount, i32* selectedIndex, void (*onSelect)(i32) = nullptr, HImage icon = 0, const char* tooltip = nullptr);

/// Add a separator to the current toolbar
HUI_API void overlayToolbarSeparator();

/// Add a space to the current toolbar
HUI_API void overlayToolbarSpace();

/// Add a grip to the current toolbar (for dragging)
HUI_API void overlayToolbarGrip();

/// Set grid snapping for floating toolbars
/// \param enable true to enable grid snapping
/// \param gridSize the grid size in pixels (0 to use the global setting)
HUI_API void overlayToolbarSetGridAlignment(bool enable, f32 gridSize = 0);

/// Set a custom size for the current floating toolbar
/// \param size the custom size (width, height)
/// \param useCustomSize true to use custom size, false to use content-based size
HUI_API void overlayToolbarSetCustomSize(const Point& size, bool useCustomSize = true);

/// Set the floating position for the current floating toolbar, the pixel distance
/// to the closest viewport edges is kept when the viewport is resized
/// \param pos the position relative to the viewport
HUI_API void overlayToolbarSetFloatingPosition(const Point& pos);

/// \return the floating position of the current floating toolbar relative to the viewport (updated after a drag)
HUI_API Point overlayToolbarGetFloatingPosition();

/// Set collapsed state for the current toolbar
/// \param collapsed true to collapse the toolbar
HUI_API void overlayToolbarSetCollapsed(bool collapsed);

/// \return true if the current toolbar is collapsed
HUI_API bool overlayToolbarIsCollapsed();

/// \return true if a widget has already consumed the current click (prevents other handlers from processing it)
HUI_API bool inputWasConsumed();

/// \return the rect of a dock zone inside a viewport rect
/// \param viewportRect the viewport rect
/// \param zone the dock zone
/// \param toolbarThickness the thickness of the toolbar in the dock zone
HUI_API Rect overlayToolbarGetDockZoneRect(const Rect& viewportRect, OverlayDockZone zone, f32 toolbarThickness = 32.0f);

/// \return true if the point is inside a dock zone rect
/// \param viewportRect the viewport rect
/// \param pt the point to test
/// \param zone the dock zone
/// \param toolbarThickness the thickness of the toolbar in the dock zone
HUI_API bool overlayToolbarPointInDockZone(const Rect& viewportRect, const Point& pt, OverlayDockZone zone, f32 toolbarThickness = 32.0f);

/// \return true if a point relative to the overlayToolbarBegin viewport rect is inside any visible toolbar
/// or an open dropdown popup of a toolbar
/// \param viewportPoint the point relative to the overlayToolbarBegin viewport rect
HUI_API bool overlayToolbarContainsPoint(const Point& viewportPoint);

///////////////////////////////////////////////////////////////////////////////
// Application functions
///////////////////////////////////////////////////////////////////////////////

/// Present the contents of the backbuffer for each OS native window, called after all rendering is done
HUI_API void present();

/// Present the contents of the backbuffer for a custom OS native window, called after all rendering is done
/// \param nativeWnd the native window to present
HUI_API void presentNativeWindow(HNativeWindow nativeWnd);

/// Shut down the library
HUI_API void shutdown();

///////////////////////////////////////////////////////////////////////////////
// Translations
///////////////////////////////////////////////////////////////////////////////

/// Load all translation files from a folder. Every .json file is loaded as one language,
/// the language code is the file name without extension (for example en-us.json).
/// The previously loaded languages are replaced. If no language is selected, en-us is
/// selected when present, otherwise the first language found.
/// \param folderPath the folder containing the translation json files
/// \return true if at least one valid translation file was loaded
HUI_API bool translationLoadFolder(const char* folderPath);

/// Load or replace a single translation json file. The language code is read from the
/// optional "code" field, otherwise it is taken from the file name without extension.
/// \param filePath the translation json file
/// \return true if the file was loaded
HUI_API bool translationLoadFile(const char* filePath);

/// Set the current translation language.
/// \param code the language code (en-us, ro, jp, ...) or the language display name
/// \return true if the language exists and was selected
HUI_API bool translationSetLanguage(const char* code);

/// \return the current language code, empty string when no language is loaded
HUI_API const char* translationGetLanguageCode();

/// \return the current language display name, empty string when no language is loaded
HUI_API const char* translationGetLanguageName();

/// \return the loaded language count
HUI_API u32 translationGetLanguageCount();

/// \param index the language index, between 0 and translationGetLanguageCount()
/// \return the code of the language at the given index, empty string when out of range
HUI_API const char* translationGetLanguageCodeAt(u32 index);

/// \param index the language index, between 0 and translationGetLanguageCount()
/// \return the display name of the language at the given index, empty string when out of range
HUI_API const char* translationGetLanguageNameAt(u32 index);

/// Translate a label key with optional inline variables. Missing labels return the key itself.
/// Example: tr("score_message", { {"score", 100}, {"type", "gold"} })
/// \param labelKey the label key from the translation files
/// \param vars named values replacing the {{name}} tokens in the translated text
/// \return the translated text, valid until the next few tr calls, copy it if you need to keep it
HUI_API const char* tr(const char* labelKey, std::initializer_list<TranslationVar> vars = {});

/// Precache the glyphs of all labels in the current language on a font, usually called after
/// switching the language and before rebuilding the theme atlas, so the new glyphs get packed
/// \param font the font to cache the glyphs on
HUI_API void translationPrecacheLabels(HFont font);

//////////////////////////////////////////////////////////////////////////
// Themes
//////////////////////////////////////////////////////////////////////////

/// Set the current theme
/// \param theme the theme to be set as current
HUI_API void themeSet(HTheme theme);

/// \return the current theme
HUI_API HTheme themeGet();

/// \return the image data (pixels, width, height) of the current theme's atlas texture
HUI_API ImageData themeGetAtlasImageData();
/// Set the current theme's atlas texture to a custom texture, usually used when the theme was built once and the atlas texture was moved to video memory
/// \param texture the texture handle
HUI_API void themeSetAtlasTexture(HTexture texture);
/// \return the atlas texture of the current theme
HUI_API HTexture themeGetAtlasTexture();

/// Create a new theme
/// \param atlasTextureSize the width and height of the atlas texture, where theme images are kept
/// \return the newly created theme
HUI_API HTheme themeCreate(u32 atlasTextureSize);
/// Create a new builtin theme
/// \param atlasTextureSize the width and height of the atlas texture, where theme images are kept
/// \return the newly created theme
HUI_API HTheme createBuiltinTheme(u32 atlasTextureSize);
/// Delete a theme
/// \param theme the theme to be deleted, if this is the current theme it will be set to null
HUI_API void themeDestroy(HTheme theme);
/// Set a user setting on a theme
/// \param theme the theme handle
/// \param name the setting name
/// \param value the setting value
HUI_API void themeSetUserSetting(HTheme theme, const char* name, const char* value);
/// Get a user setting from a theme
/// \param theme the theme handle
/// \param name the setting name
/// \return the setting value or null if it doesn't exist
HUI_API const char* themeGetUserSetting(HTheme theme, const char* name);
/// Add an image to a theme, must be called before the theme is built
/// \param theme the theme handle
/// \param id the unique image id
/// \param imgData the image data to add
/// \return the image handle added
HUI_API HImage themeAddImage(HTheme theme, const char* id, const ImageData& imgData);
/// Get an image from a theme by id
/// \param theme the theme handle
/// \param id the image id
/// \return the image handle or null
HUI_API HImage themeGetImage(HTheme theme, const char* id);
/// Set the current style of a widget type, used by subsequent widgets
/// \param widgetType the widget type
/// \param styleName the style name
HUI_API void widgetSetStyle(WidgetType widgetType, const char* styleName);
/// Push the current style of a widget type and sets a new one
/// \param widgetType the widget type
/// \param styleName the style name
HUI_API void widgetPushStyle(WidgetType widgetType, const char* styleName);
/// Pop the previously pushed style of a widget type
HUI_API void widgetPopStyle();
/// Set the current style of a widget element
/// \param widgetElementId the widget element
/// \param styleName the style name
HUI_API void widgetSetElementStyle(WidgetElementId widgetElementId, const char* styleName);
/// Set a widget type to its default style
/// \param widgetType the widget type
HUI_API void widgetSetDefaultStyle(WidgetType widgetType);
/// Set a widget element to its default style
/// \param widgetElementId the widget element
HUI_API void widgetSetDefaultElementStyle(WidgetElementId widgetElementId);
/// Set the style of a user (custom) widget element
/// \param elementName the user element name
/// \param styleName the style name
HUI_API void widgetSetUserElementStyle(const char* elementName, const char* styleName);

/// Set a theme's widget element info
/// \param theme the theme of the widget element
/// \param elementId the element to be set
/// \param widgetStateType which state to be set
/// \param elementInfo the element info to be set
/// \param styleName the style name to set the element on
HUI_API void themeSetWidgetElement(
	HTheme theme,
	WidgetElementId elementId,
	WidgetStateType widgetStateType,
	const WidgetElementInfo& elementInfo,
	const char* styleName = "default");

/// Build a theme after images were added to its atlas, respectively packing the theme's image atlas
/// \param theme the theme to be built
HUI_API void themeBuild(HTheme theme);

/// Rebuild the theme's image atlas if it was marked dirty (e.g. after adding images dynamically)
/// \param theme the theme to be rebuilt
/// \return true if the atlas was rebuilt, false if it was already up to date
HUI_API bool themeRebuildAtlas(HTheme theme);

/// Set a theme's user widget element info
/// \param theme the theme of the widget element
/// \param userElementName the element name
/// \param widgetStateType which state to be set
/// \param elementInfo the element info to be set
/// \param styleName the style name to set the element on
HUI_API void themeSetUserWidgetElement(
	HTheme theme,
	const char* userElementName,
	WidgetStateType widgetStateType,
	const WidgetElementInfo& elementInfo,
	const char* styleName = "default");

/// Return current theme widget element's info
/// \param elementId the widget element id
/// \param state the element state
/// \param outInfo returned element info
/// \param styleName the style name
HUI_API void themeGetWidgetElementInfo(WidgetElementId elementId, WidgetStateType state, WidgetElementInfo& outInfo, const char* styleName = "default");
/// Return current theme user widget element's info
/// \param userElementName the user element name
/// \param state the element state
/// \param outInfo returned element info
/// \param styleName the style name
HUI_API void themeGetUserWidgetElementInfo(const char* userElementName, WidgetStateType state, WidgetElementInfo& outInfo, const char* styleName = "default");
/// Set a parameter of a theme widget element style
/// \param theme the theme handle
/// \param elementId the widget element
/// \param styleName the style name
/// \param paramName the parameter name
/// \param paramValue the parameter value
HUI_API void themeSetWidgetElementParameter(HTheme theme, WidgetElementId elementId, const char* styleName, const char* paramName, const char* paramValue);
/// Get a string parameter of a theme widget element style
/// \param theme the theme handle
/// \param elementId the widget element
/// \param styleName the style name
/// \param paramName the parameter name
/// \param defaultValue the default value if the parameter doesn't exist
/// \return the parameter value
HUI_API const char* themeGetWidgetElementParameterString(HTheme theme, WidgetElementId elementId, const char* styleName, const char* paramName, const char* defaultValue = "");
/// Get a float parameter of a theme widget element style
/// \param theme the theme handle
/// \param elementId the widget element
/// \param styleName the style name
/// \param paramName the parameter name
/// \param defaultValue the default value if the parameter doesn't exist
/// \return the parameter value
HUI_API f32 themeGetWidgetElementParameterFloat(HTheme theme, WidgetElementId elementId, const char* styleName, const char* paramName, f32 defaultValue = 0.0f);
/// Get a color parameter of a theme widget element style, the parameter value must be a color string
/// \param theme the theme handle
/// \param elementId the widget element
/// \param styleName the style name
/// \param paramName the parameter name
/// \param defaultValue the default value if the parameter doesn't exist
/// \return the parameter value
HUI_API Color themeGetWidgetElementParameterColor(HTheme theme, WidgetElementId elementId, const char* styleName, const char* paramName, const Color& defaultValue = Color());
/// Set a parameter of a user widget element style
/// \param theme the theme handle
/// \param userElementName the user element name
/// \param styleName the style name
/// \param paramName the parameter name
/// \param paramValue the parameter value
HUI_API void themeSetUserWidgetElementParameter(HTheme theme, const char* userElementName, const char* styleName, const char* paramName, const char* paramValue);
/// Get a string parameter of a user widget element style
/// \param theme the theme handle
/// \param userElementName the user element name
/// \param styleName the style name
/// \param paramName the parameter name
/// \param defaultValue the default value if the parameter doesn't exist
/// \return the parameter value
HUI_API const char* themeGetUserWidgetElementParameterString(HTheme theme, const char* userElementName, const char* styleName, const char* paramName, const char* defaultValue = "");
/// Get a float parameter of a user widget element style
/// \param theme the theme handle
/// \param userElementName the user element name
/// \param styleName the style name
/// \param paramName the parameter name
/// \param defaultValue the default value if the parameter doesn't exist
/// \return the parameter value
HUI_API f32 themeGetUserWidgetElementParameterFloat(HTheme theme, const char* userElementName, const char* styleName, const char* paramName, f32 defaultValue = 0.0f);
/// Get a color parameter of a user widget element style, the parameter value must be a color string
/// \param theme the theme handle
/// \param userElementName the user element name
/// \param styleName the style name
/// \param paramName the parameter name
/// \param defaultValue the default value if the parameter doesn't exist
/// \return the parameter value
HUI_API Color themeGetUserWidgetElementParameterColor(HTheme theme, const char* userElementName, const char* styleName, const char* paramName, const Color& defaultValue = Color());

/// Create a new font object
/// \param theme the theme where to place the font
/// \param name the name of the font (a given name like for example: 'smallItalic')
/// \param fontFilename the TTF/OTF font filename, relative to executable
/// \param faceSize the font face size in font units
/// \return the newly created font handle
HUI_API HFont themeFontCreate(HTheme theme, const char* name, const char* fontFilename, u32 faceSize);

/// Release font reference, if font usage is zero, the font is deleted
/// \param theme the theme handle
/// \param font the font to be reference released
HUI_API void themeFontDestroy(HTheme theme, HFont font);

/// \return the font by name, from the current theme
/// \param themeFontName the name of the font as it is in the theme
HUI_API HFont themeFontGet(const char* themeFontName);

/// \param theme the theme handle
/// \param themeFontName the font name, as set when the font was created
/// \return the font by name, from the specified theme
HUI_API HFont themeFontGetFromTheme(HTheme theme, const char* themeFontName);

/// Precache all the glyphs of a UTF8 text on a font. The glyphs are packed into the theme atlas
/// the next time the theme atlas is rebuilt.
/// \param font the font to cache the glyphs on
/// \param text the UTF8 text
HUI_API void fontPrecacheText(HFont font, const char* text);

/// \param font the font to measure the text with
/// \param text the text to measure
/// \return the pixel size of the given text when rendered with the given font
HUI_API Point fontGetTextSize(HFont font, const char* text);

/// \param font the font to get the metrics of
/// \return the line metrics (height, ascender, descender) of the given font
HUI_API FontMetrics fontGetMetrics(HFont font);

/// Push a font on the font stack, text widgets drawn afterwards use it until fontPop is called
/// \param font the font to use, pushing a null font has no effect
HUI_API void fontPush(HFont font);

/// Pop the font pushed with fontPush, restoring the previous pushed font if any
HUI_API void fontPop();

/// \param image the image to get the dimensions of
/// \return the pixel width and height of the given image, {0, 0} if the image is null
HUI_API Point imageGetDimensions(HImage image);

/// \return the horizontal spacing (unscaled) used between widgets on the same line
HUI_API f32 sameLineSpacingGet();

//////////////////////////////////////////////////////////////////////////
// Layouts
//////////////////////////////////////////////////////////////////////////

/// Begin a layout area, an invisible rectangle on the current window area where widgets will be laid out
/// \param rect the layout rectangle, in window coordinates
HUI_API void layoutBegin(const Rect& rect);
/// End the current layout area
HUI_API void layoutEnd();
/// Push the current layout state (position, size, spacing and same-line state) and start a new one, helper for nested layouts
HUI_API void layoutPush();
/// Pop the previously pushed layout state, restoring the outer layout
HUI_API void layoutPop();
/// Push an id on the id stack, all widgets after this will have ids generated under this scope
/// \param id the id to push
HUI_API void idPush(const char* id);
/// Push a widget id on the id stack, all widgets after this will have ids generated under this scope
/// \param id the widget id to push
HUI_API void idPush(WidgetId id);
/// Push a pointer id on the id stack, all widgets after this will have ids generated under this scope
/// \param id the pointer id to push
HUI_API void idPush(void* id);
/// Pop the previously pushed id from the id stack
HUI_API void idPop();

/// Begin a table widget
/// \param id the unique widget id
/// \param columnCount the number of columns
/// \param height the table body height, if greater than zero the body scrolls vertically at this height, otherwise the table grows to fit its rows
/// \param flags the table flags
/// \return true if there is space to draw the table and its layout was begun
HUI_API bool tableBegin(const char* id, u32 columnCount, f32 height = -1, TableFlags flags = TableFlags::None);
/// End the current table widget
HUI_API void tableEnd();
/// Start the table header row, all cells drawn after this until the first tableRowNext make the header row
HUI_API void tableStartHeader();
/// Configure a table column. The size is in ui units and is auto-detected:
/// 0 fills the remaining space, values up to 1 are fill weights and values above 1 are fixed sizes.
/// \param columnIndex the column index to configure
/// \param size the column size or fill weight
/// \param flags the column flags (default TableColumnFlags::None)
HUI_API void tableColumnSetup(u32 columnIndex, f32 size, TableColumnFlags flags = TableColumnFlags::None);
/// End the current table row and move to the next one. When the table has no header, call this once after
/// tableBegin to start the first row.
HUI_API void tableRowNext();
/// Set the background color of the current table row
/// \param color the row color
HUI_API void tableRowSetColor(const Color& color);
/// Move to the next cell in the current table row. When columnSpan is greater than 1 the current
/// cell is expanded to span that many columns instead of advancing to a new cell; call it before
/// drawing the content of the expanded cell.
/// \param columnSpan the number of columns this cell spans (default 1)
HUI_API void tableCellNext(u32 columnSpan = 1);
/// \return the rect of the current table cell, in window coordinates
HUI_API Rect tableCellGetRect();
/// Set the background color of the current table cell
/// \param color the cell color
HUI_API void tableCellSetColor(const Color& color);
/// Push the current cell padding and set a new one
/// \param paddingX the new horizontal cell padding at 100% ui scale
/// \param paddingY the new vertical cell padding at 100% ui scale
HUI_API void tableCellPaddingPush(f32 paddingX, f32 paddingY);
/// Pop the previous cell padding
HUI_API void tableCellPaddingPop();

/// Get the remaining height in the current layout from current position to bottom
HUI_API f32 layoutGetRemainingHeight();

/// Get the remaining width in the current layout from current position to right edge
HUI_API f32 layoutGetRemainingWidth();
/// \return the size of the current layout in unscaled pixels
HUI_API Point layoutGetSize();

/// Begin a scroll view area widget
/// \param id the unique widget id
/// \param height the height of the scroll area
/// \param scrollPosition the current scroll position (given by endScrollView)
/// \param virtualHeight the virtual inside scroll height, if its zero then its automatically calculated from the child widgets inside this area
/// \param flags the scroll view flags
HUI_API void scrollViewBegin(const char* id, f32 height, f32 scrollPosition, f32 virtualHeight, ScrollViewFlags flags);
/// Convenience overload of scrollViewBegin with a single f32 scroll position and no flags
/// \param id the unique widget id
/// \param size the scroll view size (height)
/// \param scrollPos the current scroll position
HUI_API void scrollViewBegin(const char* id, f32 size, f32 scrollPos);
/// Convenience overload of scrollViewBegin with a virtual height and no flags
/// \param id the unique widget id
/// \param size the scroll view size (height)
/// \param scrollPos the current scroll position
/// \param virtualHeight the virtual inside scroll height
HUI_API void scrollViewBegin(const char* id, f32 size, f32 scrollPos, f32 virtualHeight);
/// Convenience overload of scrollViewBegin with flags and a virtual height
/// \param id the unique widget id
/// \param height the scroll view size (height)
/// \param scrollOffset the current scroll offset
/// \param virtualSize the virtual inside size of the scroll contents
/// \param flags the scroll view flags
HUI_API void scrollViewBegin(const char* id, f32 height, Point scrollOffset, Point virtualSize, ScrollViewFlags flags);

/// Ends a scroll view area widget
/// \return the current scroll position (offset)
HUI_API Point scrollViewEnd();

/// Scroll the view to the bounds of the last submitted widget (or a specific widget if id is provided).
/// When called inside a virtual list (between virtualListContentBegin/End), `id` is interpreted as the `virtualItemIndex`.
/// \param id the widget id to scroll to, or zero for the last submitted widget
/// \param mode how the target widget is aligned inside the scroll view
HUI_API void scrollViewScrollToWidget(WidgetId id = 0, ScrollToItemSnapMode mode = ScrollToItemSnapMode::Minimal);

/// Begin a virtual list content area, used for many items, inside the beginScrollView/endScrollView
/// \param totalRowCount the number of rows
/// \param itemHeight the height of one item
/// \param scrollPosition the current scroll offset of the scroll view widget
HUI_API void virtualListContentBegin(u32 totalRowCount, f32 itemHeight, f32 scrollPosition);

/// Begin a virtual list content area using VirtualScrollInfo, used for many items, inside the beginScrollView/endScrollView
/// \param info the virtual scroll information (computed by VirtualScrollInfo::nextStep)
HUI_API void virtualListContentBegin(VirtualScrollInfo& info);

/// End a virtual list content area
HUI_API void virtualListContentEnd();

/// Push the old padding and set a new one, padding is the left and right side horizontal spacing for widgets
/// \param type which padding stack to push onto
/// \param newPadding the new horizontal padding value
HUI_API void paddingPush(PaddingType type, const Point& newPadding);
/// Push the old widget padding and set a new one, only affects subsequent widgets
/// \param newPadding the new widget padding
HUI_API void widgetPaddingPush(const Point& newPadding);

/// Pop the previous padding value from stack and set it as current
/// \param type which padding stack to pop
HUI_API void paddingPop(PaddingType type);
/// Pop the previous widget padding
HUI_API void widgetPaddingPop();

/// \return the current vertical spacing value
HUI_API f32 spacingGet();

/// \return the current widget line height in unscaled ui units, including padding
HUI_API f32 lineGetHeight();

/// \param type which padding stack to read
/// \return the current horizontal left and right side padding value
HUI_API const Point& paddingGet(PaddingType type);

/// Begin a same-line group where all widgets get equal width from available layout width
/// \param widgetCount the number of widgets that will be in this group
HUI_API void sameLineGroupBegin(u32 widgetCount);

/// Move to the next widget position in the same-line group
HUI_API void sameLineGroupNext();

/// End the same-line group
HUI_API void sameLineGroupEnd();

/// \return the current widget padding, shorthand for paddingGet(PaddingType::Widget)
HUI_API const Point& widgetGetPadding();

/// Push the old spacing value to stack and set a new spacing value, spacing is the vertical space between widgets
/// \param newSpacing the new vertical spacing value
HUI_API void spacingPush(f32 newSpacing);

/// Pop old spacing value from stack and set it as current
HUI_API void spacingPop();

/// Set the global UI scale, this will scale all the elements from widgets to text
/// \param scale a value, use with consideration, will regenerate font atlas, slow
HUI_API void scaleSet(f32 scale);

/// \return the current global UI scale
HUI_API f32 scaleGet();

/// Push and set a new tinting color on stack, to colorize the next widget on specific parts
/// \param color the tint color
/// \param type what elements of the widget to tint
/// \param opType how the tint color is combined with the element color
HUI_API void tintPush(const Color& color, TintColorType type = TintColorType::All, TintColorOpType opType = TintColorOpType::Multiply);

/// Pop the old tint color from stack
HUI_API void tintPop();

/// Apply the current tint color to a color
/// \param originalColor the color to apply the tint to
/// \param type the tint color type
/// \return the tinted color
HUI_API Color tintApply(const Color& originalColor, TintColorType type);

/// Draw a delayed tooltip widget near the previous widget
/// \param text the label of the tooltip
/// \return true if the tooltip is visible now
HUI_API bool tooltip(const char* text);

/// Begin drawing a custom tooltip (delayed), which contains other widgets like image and labels etc.
/// \param width the tooltip width
/// \return true if the tooltip is visible now
HUI_API bool customTooltipBegin(f32 width);

/// End drawing a custom tooltip
HUI_API void customTooltipEnd();

/// Begin draw a box, which may contain other widgets
/// \param id the box id
/// \param tintColor the box tint color
/// \param widgetElementId the widget element id image to use when drawing the box
/// \param state the widget element state to draw with
/// \param customHeight a forced custom height, otherwise auto calculated from the total height the child widgets have
HUI_API void boxBegin(
	const char* id,
	const Color& tintColor,
	WidgetElementId widgetElementId = WidgetElementId::BoxBody,
	WidgetStateType state = WidgetStateType::Normal,
	f32 customHeight = 0.0f);

/// Begin draw a box, which may contain other widgets
/// \param id the box id
/// \param tintColor the box tint color
/// \param userElementName the user widget element name whose image to use when drawing the box
/// \param state the widget element state to draw with
/// \param customHeight a forced custom height, otherwise auto calculated from the total height the child widgets have
HUI_API void boxBeginUserElement(
	const char* id,
	const Color& tintColor,
	const char* userElementName,
	WidgetStateType state = WidgetStateType::Normal,
	f32 customHeight = 0.0f);

/// End the box layout
HUI_API bool boxEnd();

/// Begin drawing a modal popup widget on top of all other popups or widgets
/// \param id the popup id
/// \param width the width of the popup, scaled by the current UI scale unless PopupFlags::NoScale is set
/// \param flags the popup flags
/// \param position when custom position, this is the window coordinates of the popup
/// \param widgetElementId will use this element's theme to draw the popup body
HUI_API void popupBegin(
	const char* id,
	f32 width,
	PopupFlags flags = PopupFlags::BelowLastWidget,
	const Point& position = Point(),
	WidgetElementId widgetElementId = WidgetElementId::PopupBody);

/// End a popup widget
HUI_API void popupEnd();

/// Close the current popup, used inside begin/endPopup
HUI_API void popupClose();

/// \return true if the popup must be closed, due to user input, used inside begin/endPopup
HUI_API bool popupMustClose();

/// \return true if the user clicked outside popup's rect, used inside begin/end popup
HUI_API bool popupClickedOutside();

/// \return true if mouse is outside popup's rect, used inside begin/end popup
HUI_API bool popupMouseOutside();

/// \return true if the user pressed escape while current popup is active, used inside begin/endPopup
HUI_API bool popupPressedEscape();

/// Draw a message box popup
/// \param title the message box title
/// \param message the message
/// \param buttons the visible buttons flags in the message box
/// \param img the image of the message box
/// \param width the width of the message box
/// \param customImg the custom image, if set in the image param
/// \return the pushed button in the message box
HUI_API MessageBoxButtons messageBox(
	const char* title,
	const char* message,
	MessageBoxButtons buttons = MessageBoxButtons::Ok,
	MessageBoxImage img = MessageBoxImage::Info,
	u32 width = 400,
	HImage customImg = 0);

/// Set the next widget as disabled
/// \param disabled true to disable the next widget
HUI_API void widgetSetNextDisabled(bool disabled = true);

/// Nest the disabled state, all widgets inside will be disabled
/// \param disabled true to disable the widgets inside
HUI_API void widgetPushDisabled(bool disabled = true);

/// Pop the disabled nesting state
HUI_API void widgetPopDisabled();

/// Returns true if the next widget will be disabled (either by parent or next-state)
HUI_API bool widgetGetDisabled();

/// Set next widget as focused
HUI_API void widgetSetNextFocused();

/// Set whether the next widget can receive keyboard focus, buttons are not focusable by default
/// \param focusable true if the next widget can receive keyboard focus
HUI_API void widgetSetNextFocusable(bool focusable = true);

/// Draw a button widget
/// \param label the button text
/// \return true if button was pressed
HUI_API bool button(const char* label);
/// Draw a group of segment buttons, only one is selected at a time
/// \param id the unique widget id
/// \param labels the array of button labels
/// \param count the number of buttons
/// \param currentIndex the current selected button index, in/out
/// \return true if the selected index changed
HUI_API bool buttonGroup(const char* id, const char** labels, u32 count, u32* currentIndex);
/// Draw a group of segment buttons, only one is selected at a time
/// \param id the unique widget id
/// \param labels the array of button labels
/// \param count the number of buttons
/// \param currentIndex the current selected button index, in/out
/// \param fullWidth if true the buttons share the full available layout width equally, otherwise they take their text width
/// \return true if the selected index changed
HUI_API bool buttonGroup(const char* id, const char** labels, u32 count, u32* currentIndex, bool fullWidth);

/// Draw a button with an image on it
/// \param img the image
/// \param width the button width
/// \param height the button height, if zero then it takes the image's height
/// \param disabledImg the image drawn when disabled, zero uses img
/// \param down if true the button is in the pressed state
/// \return true if the button was pressed
HUI_API bool imageButton(HImage img, f32 width, f32 height, HImage disabledImg = 0, bool down = false);

/// Draw a button with an image and an optional drop down arrow on the right
/// \param img the image
/// \param width the main icon button width; the drop down arrow adds its own width
/// \param height the button height
/// \param flags the button options
/// \param disabledImg the image drawn when disabled
/// \param down if true the button is in the pressed state
/// \return the pressed part, or None
HUI_API IconButtonResult iconButton(HImage img, f32 width, f32 height, IconButtonFlags flags = IconButtonFlags::None, HImage disabledImg = 0, bool down = false);

/// Draw a text input widget
/// \param id unique widget id
/// \param text the text to be edited, provided by user
/// \param maxTextSize the max size of the text buffer
/// \param flags various flags for text input
/// \param defaultText the grayed default text when there is no text value
/// \param img the image drawn in the widget
/// \param password if true the text is drawn masked with passwordChar
/// \param passwordChar the mask character used when password is true
/// \param textColor optional color override for the drawn text, null uses the theme color
/// \return true if the text was modified
HUI_API bool textInput(const char* id, char* text, u32 maxTextSize, TextInputFlags flags = TextInputFlags::None, const char* defaultText = nullptr, HImage img = 0, bool password = false, const char* passwordChar = "*", const Color* textColor = nullptr);

/// Start editing a text input by id, as if it had just been clicked
/// \param id the id of the text input to start editing
HUI_API void textInputStartEdit(const char* id);

/// Multi-line text input widget. Enter key creates a new line instead of submitting.
/// \param id unique widget id
/// \param text the text to be edited, provided by user
/// \param maxTextSize the max size of the text buffer
/// \param visibleLines the number of text lines visible at once
/// \param flags various flags for the multiline text input
/// \param keywords optional syntax highlighting keywords
/// \param keywordCount the number of keywords
/// \param rangeHighlights optional range highlights, coloring text between two keywords
/// \param rangeHighlightCount the number of range highlights
/// \return true if the text was modified
HUI_API bool textInputMultiline(const char* id, char* text, u32 maxTextSize, u32 visibleLines = 10, MultilineTextInputFlags flags = MultilineTextInputFlags::None, const KeywordInfo* keywords = nullptr, u32 keywordCount = 0, const RangeHighlight* rangeHighlights = nullptr, u32 rangeHighlightCount = 0);

/// Draw an integer number slider widget
/// \param id unique widget id
/// \param minVal the minimum value
/// \param maxVal the maximum value
/// \param value the value ref
/// \param useStep use stepping when moving slider
/// \param step if useStep is true, then this is the step size
/// \return true if value was modified
HUI_API bool sliderInt(const char* id, i32 minVal, i32 maxVal, i32& value, bool useStep = false, i32 step = 0);

/// Draw a float number slider widget
/// \param id unique widget id
/// \param minVal the minimum value
/// \param maxVal the maximum value
/// \param value the value ref
/// \param useStep use stepping when moving slider
/// \param step if useStep is true, then this is the step size
/// \return true if value was modified
HUI_API bool sliderFloat(const char* id, f32 minVal, f32 maxVal, f32& value, bool useStep = false, f32 step = 0);

/// Draw an integer combo slider widget
/// \param value pointer to the value, pass nullptr to show an indeterminate state that starts from 0 and is fully editable until the caller provides a value pointer
/// \param stepsPerPixel how much the value changes per dragged pixel
/// \param arrowStep how much the value changes when an arrow button is pressed
/// \param formatStr optional printf format for the displayed value, null uses the default
/// \param indeterminateStr optional text shown in the middle while the slider still has no edited value
/// \param id optional explicit widget id, required to keep multiple indeterminate sliders distinct
HUI_API bool comboSliderInt(i32* value, f32 stepsPerPixel = 1.0f, i32 arrowStep = 1, const char* formatStr = nullptr, const char* indeterminateStr = nullptr, const char* id = nullptr);

/// Draw an integer combo slider widget with a min/max range
/// \param value pointer to the value, pass nullptr to show an indeterminate state that starts from 0 and is fully editable until the caller provides a value pointer
/// \param minVal the minimum value
/// \param maxVal the maximum value
/// \param stepsPerPixel how much the value changes per dragged pixel
/// \param arrowStep how much the value changes when an arrow button is pressed
/// \param formatStr optional printf format for the displayed value, null uses the default
/// \param indeterminateStr optional text shown in the middle while the slider still has no edited value
/// \param id optional explicit widget id, required to keep multiple indeterminate sliders distinct
HUI_API bool comboSliderIntRanged(i32* value, i32 minVal, i32 maxVal, f32 stepsPerPixel = 1, i32 arrowStep = 1.0f, const char* formatStr = nullptr, const char* indeterminateStr = nullptr, const char* id = nullptr);

/// Draw a float combo slider widget
/// \param value pointer to the value, pass nullptr to show an indeterminate state that starts from 0 and is fully editable until the caller provides a value pointer
/// \param stepsPerPixel how much the value changes per dragged pixel
/// \param arrowStep how much the value changes when an arrow button is pressed
/// \param formatStr optional printf format for the displayed value, null uses the default
/// \param indeterminateStr optional text shown in the middle while the slider still has no edited value
/// \param id optional explicit widget id, required to keep multiple indeterminate sliders distinct
HUI_API bool comboSliderFloat(f32* value, f32 stepsPerPixel = 1.0f, f32 arrowStep = 1.0f, const char* formatStr = nullptr, const char* indeterminateStr = nullptr, const char* id = nullptr);

/// Draw a float combo slider widget with a min/max range
/// \param value pointer to the value, pass nullptr to show an indeterminate state that starts from 0 and is fully editable until the caller provides a value pointer
/// \param minVal the minimum value
/// \param maxVal the maximum value
/// \param stepsPerPixel how much the value changes per dragged pixel
/// \param arrowStep how much the value changes when an arrow button is pressed
/// \param formatStr optional printf format for the displayed value, null uses the default
/// \param indeterminateStr optional text shown in the middle while the slider still has no edited value
/// \param id optional explicit widget id, required to keep multiple indeterminate sliders distinct
HUI_API bool comboSliderFloatRanged(f32* value, f32 minVal, f32 maxVal, f32 stepsPerPixel = 1.0f, f32 arrowStep = 1.0f, const char* formatStr = nullptr, const char* indeterminateStr = nullptr, const char* id = nullptr);
/// Draw a circular slider widget, the value is changed by rotating the mouse around the slider
/// \param label the widget label
/// \param value the value pointer
/// \param minVal the minimum value
/// \param maxVal the maximum value
/// \param step the step per mouse rotation amount
/// \param twoSide if true the slider is two sided (angle 180 degrees)
/// \param fineStepDivideFactor divides the step for fine control when a modifier key is held
/// \param flags the circular slider flags
/// \return true if the value was modified
HUI_API bool circularSliderFloat(const char* label, f32* value, f32 minVal, f32 maxVal, f32 step, bool twoSide = false, f32 fineStepDivideFactor = 10.f, CircularSliderFlags flags = CircularSliderFlags::Normal);

/// Draw a image widget
/// \param image the image to draw
/// \param height the height of the image, if zero then the actual image height will be used
/// \param horizontalAlign the horizontal image align mode
/// \param verticalAlign the vertical image align mode
/// \param fit how the image is fitted in the rectangle, resize mode
/// \return true if it was clicked on
HUI_API bool image(HImage image, f32 height = 0, HAlignType horizontalAlign = HAlignType::Center, VAlignType verticalAlign = VAlignType::Center, ImageFitType fit = ImageFitType::KeepAspect);

/// Draw a texture widget
/// \param texture the texture to draw
/// \param textureWidth the texture width in pixels
/// \param textureHeight the texture height in pixels
/// \param height the height of the image, if zero then the actual image height will be used
/// \param horizontalAlign the horizontal image align mode
/// \param verticalAlign the vertical image align mode
/// \param fit how the image is fitted in the rectangle, resize mode
/// \return true if it was clicked on
HUI_API bool texture(HTexture texture, f32 textureWidth, f32 textureHeight, f32 height = 0, HAlignType horizontalAlign = HAlignType::Center, VAlignType verticalAlign = VAlignType::Center, ImageFitType fit = ImageFitType::KeepAspect);

/// Draw a progress bar widget
/// \param value the progress as a percentage, or the current value when maxValue is set
/// \param maxValue the maximum value, when zero value is treated as a percentage
/// \param showText draw the progress text on the bar
/// \param showRealValues show the value/maxValue numbers instead of the percentage
/// \param indeterminateText text shown while the progress is indeterminate
HUI_API void progress(f32 value, f32 maxValue = 0.0f, bool showText = false, bool showRealValues = true, const char* indeterminateText = nullptr);

/// Draw a loading spinner widget, the spinner always animates and requests a repaint
/// \param style the spinner animation style
/// \param size the spinner diameter, if zero it uses the current line height
/// \param speed the animation speed multiplier
HUI_API void spinner(SpinnerStyle style = SpinnerStyle::Arc, f32 size = 0.0f, f32 speed = 1.0f);

/// Draw a check box widget
/// \param label the check's label
/// \param checkVar the check state, true if it has check mark on
/// \param indeterminate optional tri-state flag, when true the check shows the
/// indeterminate mark (minus sign) and clicking it checks the box
/// \return true if it was changed, result put in checkVar
HUI_API bool check(const char* label, bool* checkVar, bool* indeterminate = nullptr);

/// Draw a check box that toggles a single bit in a u32 flag value
/// \param label the check's label
/// \param flags the bit flag value to modify
/// \param mask the bit mask this check represents
/// \return true if it was changed, the flag bit is toggled in place
HUI_API bool checkFlag(const char* label, u32* flags, u32 mask);

/// Draw a toggle switch widget
/// \param label the toggle's label
/// \param value true if the switch is on
/// \return true if it was changed, result put in value
HUI_API bool toggle(const char* label, bool* value);

/// Draw a radio box widget
/// \param label the radio's label
/// \param currentRadioValue location of the current value of the radio group
/// \param thisValue the value of this radio button
/// \return true if it was changed, result put in checked
HUI_API bool radio(const char* label, i32* currentRadioValue, i32 thisValue);

/// Draw a label text widget
/// \param label the label's text
/// \param horizontalAlign the text align mode horizontally in the current layout rectangle
/// \return true if it was clicked on
HUI_API bool label(const char* label, HAlignType horizontalAlign = HAlignType::Left);

/// Draw a multiline label text widget (involves more logic than a single lined label)
/// \param label the label's text
/// \param horizontalAlign the text align mode horizontally in the current layout rectangle
/// \return true if it was clicked on
HUI_API bool labelMultiline(const char* label, HAlignType horizontalAlign);

/// Draw a label text widget with a custom color
/// \param label the label's text
/// \param color the text color
/// \param horizontalAlign the text align mode horizontally in the current layout rectangle
/// \return true if it was clicked on
HUI_API bool labelCustomColor(const char* label, const Color& color, HAlignType horizontalAlign = HAlignType::Left);

/// Draw a multiline label text widget with a custom color
/// \param label the label's text
/// \param color the text color
/// \param horizontalAlign the text align mode horizontally in the current layout rectangle
/// \return true if it was clicked on
HUI_API bool labelCustomColorMultiline(const char* label, const Color& color, HAlignType horizontalAlign = HAlignType::Left);

/// Draw a markdown document. The whole document is laid out and drawn by this single widget, so a selection can span
/// headings, paragraphs, lists and code blocks, and the copied text keeps the document order.
/// \param id the unique widget id
/// \param text the markdown source, UTF-8
/// \param flags the markdown flags
/// \param clickedLink if not null, receives the href of the link clicked this frame, valid until the document changes
/// \return true if a link was clicked this frame
HUI_API bool markdown(const char* id, const char* text, MarkdownFlags flags = MarkdownFlags::None, const char** clickedLink = nullptr);

/// Draw a scrollable markdown document, a scroll view and a markdown widget wrapped together
/// \param id the unique widget id
/// \param text the markdown source, UTF-8
/// \param height the scroll view height
/// \param scrollPos the scroll position, returned by the function so it persists between frames
/// \param flags the markdown flags
/// \param clickedLink if not null, receives the href of the link clicked this frame
/// \return the new scroll position
HUI_API Point markdownView(const char* id, const char* text, f32 height, const Point& scrollPos, MarkdownFlags flags = MarkdownFlags::Selectable, const char** clickedLink = nullptr);

/// Draw a expandable widget
/// \param label the text of the widget
/// \param expandedVar keeps true if its expanded
/// \return true if the state changed
HUI_API bool expandable(const char* label, bool* expandedVar = nullptr);
/// Begin an expandable section, call expandableEnd after drawing the content inside it
/// \param label the text of the widget
/// \param expandedVar keeps true if its expanded
/// \return true if the section is expanded, use it in an if() to draw the content
HUI_API bool expandableBegin(const char* label, bool* expandedVar = nullptr);
/// End the currently open expandable section
HUI_API void expandableEnd();

/// Draw a tree node widget
/// \param label the text of the widget
/// \param expandedVar keeps true if its expanded
/// \param stateFlags the selection state flags of the node
/// \param treeFlags the tree node flags
/// \return true if the node is expanded/clicked
HUI_API bool treeNode(const char* label, bool* expandedVar = nullptr, SelectableFlags stateFlags = SelectableFlags::Normal, TreeNodeFlags treeFlags = TreeNodeFlags::Normal);
/// Begin a tree node section, call treeNodeEnd after drawing the content inside it
/// \param label the text of the widget
/// \param expandedVar keeps true if its expanded
/// \param stateFlags the selection state flags of the node
/// \param treeFlags the tree node flags
/// \return true if the node is expanded, use it in an if() to draw the content
HUI_API bool treeNodeBegin(const char* label, bool* expandedVar = nullptr, SelectableFlags stateFlags = SelectableFlags::Normal, TreeNodeFlags treeFlags = TreeNodeFlags::Normal);
/// End the currently open tree node section
HUI_API void treeNodeEnd();

/// Draw a virtualized scene hierarchy widget, rows are supplied by the data source
/// \param id unique widget id
/// \param dataSource the application rows provider
/// \param scrollOffset the persistent scroll offset, stored by the caller
/// \param height the height of the widget in ui units, 0 fills the remaining layout height
/// \param rowHeight the row height in ui units, 0 uses the theme line height
/// \param rename optional in-place rename state, drawn instead of the row label
/// \param drag optional drag and reorder state, when passed the widget handles row dragging,
/// draws the drop indicator and reports a HierarchyMove in the result on drop
/// \return the interaction result of this frame
HUI_API HierarchyResult hierarchy(const char* id, HierarchyDataSource& dataSource, Point& scrollOffset, f32 height = 0.0f, f32 rowHeight = 0.0f, HierarchyRenameState* rename = nullptr, HierarchyDragState* drag = nullptr);

/// Draw a property inspector, every property is a row with a label column and a
/// value column. Right clicking a label opens a context menu with Copy/Paste/Reset.
/// \param params the groups and properties to draw
HUI_API void inspector(const InspectorParams& params);

/// Draw a dropdown widget
/// \param id unique widget id
/// \param selectedIndex the current selected item index
/// \param items an array of strings for the items
/// \param itemCount the number of items in the list
/// \param maxVisibleDropDownItems the maximum number of visible items in the drop down list, if ~0 then its automatic
/// \param indeterminateStr optional text shown when no item is selected (selectedIndex is -1)
/// \return true if it the selection changed
HUI_API bool dropdown(const char* id, i32& selectedIndex, const char** items, u32 itemCount, u32 maxVisibleDropDownItems = ~0, const char* indeterminateStr = nullptr);

/// Draw a list box widget
/// \param id unique widget id
/// \param selectedItems array of bools for selection state of each item
/// \param selectionType single or multiple selection mode
/// \param items array of item label strings
/// \param itemCount number of items
/// \param height widget height
/// \param dragDropUserType when non-zero enables drag-drop (items are drag sources, list accepts drops of same type)
/// \return true if selection changed
HUI_API bool list(const char* id, bool* selectedItems, ListSelectionMode selectionType, const char** items, u32 itemCount, f32 height = 200.0f, u32 dragDropUserType = 0);

/// Draw an animation editor widget with a channels list, time ruler, keyframe and curve editing.
/// Vector channels can be expanded into component lanes, shown in both view modes. The AddKey
/// action and the double click add a key at the playhead or the clicked position; when
/// specific sub-channels are selected, the new key belongs only to them (the key's components
/// mask), otherwise it covers all the channel components.
/// \param id unique widget id
/// \param state the Animation editor state, owned by the caller and passed to the widget every frame
/// \param height the widget height, if zero it takes the remaining layout height or the settings default
/// \return true if the Animation editor state changed (keys moved/added/removed, cursor moved, view changed, etc.)
HUI_API bool animationEditor(const char* id, AnimationEditorState* state, f32 height = 0.0f);

/// Applies an animation editor toolbar action to the state
/// \param state the Animation editor state
/// \param action the action to apply
/// \param viewWidth the visible widget width in pixels, used by the zoom and fit actions
/// \return true if the state changed
HUI_API bool animationEditorAction(AnimationEditorState* state, AnimationEditorAction action, f32 viewWidth = 0.0f);

/// Draw a sequencer widget with a tracks list, time ruler, and start/end segments on each track.
/// Segments can be selected, moved and resized by dragging, box selected on empty lanes, and
/// deleted with the Delete key or the toolbar button. The + Seg toolbar button adds a one second
/// segment at the playhead, and double clicking an empty lane adds one at the clicked position;
/// the segment is placed in the nearest free gap, on the first track with room. Segments cannot
/// overlap each other: moves and resizes stop at the neighbouring segments, but a dragged segment
/// crosses to the other side of a neighbour when there is free space for it there, swapping the order.
/// Dragged and resized edges snap to the closest segment edges on all the tracks within
/// snapDistance, a dashed guide line shows the snapped position. The mouse wheel zooms around
/// the cursor, dragging the ruler scrubs the playhead, and middle dragging pans the view.
/// Playback advances the cursor with deltaTime and wraps when loopPlayback is set.
/// \param id unique widget id
/// \param state the sequencer state, owned by the caller and passed to the widget every frame
/// \param height the widget height, if zero it takes the remaining layout height or the settings default
/// \return true if the sequencer state changed (segments moved/added/removed, cursor moved, view changed, etc.)
HUI_API bool sequencer(const char* id, SequencerState* state, f32 height = 0.0f);

/// Applies a sequencer toolbar action to the state
/// \param state the sequencer state
/// \param action the action to apply
/// \param viewWidth the visible widget width in pixels, used by the zoom and fit actions
/// \return true if the state changed
HUI_API bool sequencerAction(SequencerState* state, SequencerAction action, f32 viewWidth = 0.0f);

/// Begin a new performance profiler frame, any frame still open is finished first.
/// The finished frames are picked up by the perfProfiler() widget, which shows the
/// last complete frames, so normally you begin and end a frame around your whole
/// application frame. When markers are recorded without an open frame, a frame is
/// started automatically and it is finished by the next frame begin or at draw time.
/// \param name optional frame name, shown in the profiler toolbar
HUI_API void perfProfilerFrameBegin(const char* name = nullptr);

/// End the current performance profiler frame, closing any still open markers at the current time
HUI_API void perfProfilerFrameEnd();

/// Begin a named marker (block) on the current thread. Must be paired with perfProfilerEnd,
/// or use PerfProfilerScope / HUI_PERF_SCOPE for automatic pairing. A frame is started
/// automatically when none is open.
/// \param name the block name shown in the graph
/// \param color optional block color, generated from the name when transparent
/// \param file optional source file shown in the block tooltip
/// \param line optional source line shown in the block tooltip
HUI_API void perfProfilerBegin(
	const char* name,
	const Color& color = Color::transparent,
	const char* file = nullptr,
	u32 line = 0);

/// End the last marker opened on the current thread
HUI_API void perfProfilerEnd();

/// Add a complete block to the current frame without pairing begin/end calls, useful for
/// data recorded by external profilers or worker systems.
/// \param name the block name
/// \param start the block start time in seconds, relative to the frame start
/// \param duration the block duration in seconds
/// \param threadName optional thread name, the calling thread name is used when null
/// \param depth optional nesting depth, 0 is used when negative
/// \param color optional block color, generated from the name when transparent
/// \param file optional source file shown in the block tooltip
/// \param line optional source line shown in the block tooltip
HUI_API void perfProfilerAddBlock(
	const char* name,
	f32 start,
	f32 duration,
	const char* threadName = nullptr,
	i32 depth = -1,
	const Color& color = Color::transparent,
	const char* file = nullptr,
	u32 line = 0);

/// Set the name of the calling thread, shown on the profiler thread lanes.
/// When it is never set the profiler tries to read the OS thread name.
/// \param name the thread name, an empty or null value clears it
HUI_API void perfProfilerSetThreadName(const char* name);

/// Get the name of the calling thread used by the profiler, never returns null
HUI_API const char* perfProfilerGetThreadName();

/// Clear all the captured frames and any open markers, the profiler state frames must be cleared by the caller
HUI_API void perfProfilerClear();

/// Applies a performance profiler toolbar action to the state
/// \param state the profiler state
/// \param action the action to apply
/// \return true if the state changed
HUI_API bool perfProfilerAction(PerfProfilerState* state, PerfProfilerAction action);

/// Draw a single frame performance profiler widget with a time ruler, one lane per
/// thread, nested linear blocks, zoom and pan. The mouse wheel zooms around the cursor,
/// middle dragging pans, clicking a block selects it and the arrow keys navigate frames.
/// The frames are collected with perfProfilerFrameBegin/perfProfilerFrameEnd and the
/// markers with perfProfilerBegin/perfProfilerEnd, PerfProfilerScope or perfProfilerAddBlock.
/// \param id unique widget id
/// \param state the profiler state, owned by the caller and passed to the widget every frame
/// \param height the widget height, if zero it takes the remaining layout height or the settings default
/// \return true if the profiler state changed (new frames, selection, view, pause, etc.)
HUI_API bool perfProfiler(const char* id, PerfProfilerState* state, f32 height = 0.0f);

/// Draw a flowgraph node editor widget. Nodes are moved with the left mouse button and
/// clicking one brings it to the front. Output slots can be dragged to compatible input
/// slots to create connections; dragging a connected input slot detaches that link so it
/// can be dropped on another input. The middle mouse button pans the view, the mouse wheel
/// zooms around the cursor, and double clicking a node title renames it in place. Grid, node, slot and title bar
/// visuals come from the flowgraph theme elements; slot labels are hidden when the
/// text becomes too small. Connections are validated with the state connection rules.
/// \param id unique widget id
/// \param state the flowgraph state, owned by the caller and passed to the widget every frame
/// \param height the widget height, if zero it takes the remaining layout height or the settings default
/// \return true if the flowgraph state changed (nodes moved, selection changed, links added/removed, etc.)
HUI_API bool flowgraph(const char* id, FlowGraphState* state, f32 height = 0.0f);

/// Fit all flowgraph nodes in the last visible widget rect recorded in FlowGraphState::viewRect
/// \param state the flowgraph state
/// \return true if the view was changed
HUI_API bool flowgraphFitAll(FlowGraphState* state);

//////////////////////////////////////////////////////////////////////////
// Plots
//////////////////////////////////////////////////////////////////////////

/// Begin a 2D plot widget, inspired by implot. Call the plotXxx functions between
/// plotBegin and plotEnd to add the series for the current frame. The widget keeps its
/// own persistent view state (axes limits, pan and zoom, hidden legend entries) keyed by id.
/// Pan with the left or middle mouse button, zoom with the mouse wheel around the cursor, double click
/// to fit the axes to the data again. Holding Shift zooms/pans only the X axis, holding
/// Control only the Y axis.
/// \param id unique widget id
/// \param height the widget height, if zero it takes the remaining layout height or the settings default
/// \param flags the plot flags
/// \return true, plotEnd must always be called after a successful plotBegin
HUI_API bool plotBegin(const char* id, f32 height = 0.0f, PlotFlags flags = PlotFlags::None);

/// End the current plot and draw all the series added since plotBegin
HUI_API void plotEnd();

/// Set the title shown on top of the current plot
/// \param title the plot title
HUI_API void plotSetupTitle(const char* title);

/// Set the axis labels and flags of the current plot
/// \param xLabel the X axis label
/// \param yLabel the Y axis label
/// \param xFlags the X axis flags
/// \param yFlags the Y axis flags
HUI_API void plotSetupAxes(
	const char* xLabel = nullptr,
	const char* yLabel = nullptr,
	PlotAxisFlags xFlags = PlotAxisFlags::None,
	PlotAxisFlags yFlags = PlotAxisFlags::None);

/// Set the axis limits of the current plot
/// \param xMin the minimum X axis value
/// \param xMax the maximum X axis value
/// \param yMin the minimum Y axis value
/// \param yMax the maximum Y axis value
/// \param cond when the limits are applied
HUI_API void plotSetupAxesLimits(
	f32 xMin,
	f32 xMax,
	f32 yMin,
	f32 yMax,
	PlotLimitsCond cond = PlotLimitsCond::Once);

/// Set the legend location and flags of the current plot
/// \param location where the legend is drawn inside the plot area
/// \param flags the legend flags
HUI_API void plotSetupLegend(
	PlotLocation location = PlotLocation::NorthWest,
	PlotLegendFlags flags = PlotLegendFlags::None);

/// Set the location of the mouse coordinates text of the current plot
/// \param location where the mouse text is drawn inside the plot area
HUI_API void plotSetupMouseText(PlotLocation location = PlotLocation::SouthEast);

/// \return true if the last drawn plot is hovered
HUI_API bool plotIsHovered();

/// Get the visible limits of the last drawn plot
/// \param xMin [out] the minimum X axis limit
/// \param xMax [out] the maximum X axis limit
/// \param yMin [out] the minimum Y axis limit
/// \param yMax [out] the maximum Y axis limit
/// \return true if there is a last drawn plot
HUI_API bool plotGetLimits(f32* xMin, f32* xMax, f32* yMin, f32* yMax);

/// Get the mouse position in plot coordinates of the last drawn plot
/// \param x [out] the mouse X position in plot coordinates
/// \param y [out] the mouse Y position in plot coordinates
/// \return true if the mouse is over the plot area
HUI_API bool plotGetMousePosition(f32* x, f32* y);

/// Add a line series to the current plot
/// \param label the series label shown in the legend, optional
/// \param xs the X values, must contain count elements
/// \param ys the Y values, must contain count elements
/// \param count the number of points
/// \param color the line color
/// \param lineWidth the line width at 100% UI scale
HUI_API void plotLine(
	const char* label,
	const f32* xs,
	const f32* ys,
	u32 count,
	const Color& color = Color::white,
	f32 lineWidth = 1.0f);

/// Add a scatter series to the current plot
/// \param label the series label shown in the legend, optional
/// \param xs the X values, must contain count elements
/// \param ys the Y values, must contain count elements
/// \param count the number of points
/// \param color the marker color
/// \param markerSize the marker size at 100% UI scale, zero uses the settings default
HUI_API void plotScatter(
	const char* label,
	const f32* xs,
	const f32* ys,
	u32 count,
	const Color& color = Color::white,
	f32 markerSize = 0.0f);

/// Add a stairs (step) series to the current plot
/// \param label the series label shown in the legend, optional
/// \param xs the X values, must contain count elements
/// \param ys the Y values, must contain count elements
/// \param count the number of points
/// \param color the line color
/// \param lineWidth the line width at 100% UI scale
HUI_API void plotStairs(
	const char* label,
	const f32* xs,
	const f32* ys,
	u32 count,
	const Color& color = Color::white,
	f32 lineWidth = 1.0f);

/// Add a filled area between the series and a reference Y value
/// \param label the series label shown in the legend, optional
/// \param xs the X values, must contain count elements
/// \param ys the Y values, must contain count elements
/// \param count the number of points
/// \param yReference the Y value the area is filled from
/// \param color the fill color, use its alpha channel for transparency
HUI_API void plotShaded(
	const char* label,
	const f32* xs,
	const f32* ys,
	u32 count,
	f32 yReference,
	const Color& color = Color::fromU8(80, 150, 240, 70));

/// Add a bar series to the current plot
/// \param label the series label shown in the legend, optional
/// \param xs the bar centers, must contain count elements
/// \param ys the bar values, must contain count elements
/// \param count the number of bars
/// \param barWidth the bar width in plot units
/// \param color the bar color
HUI_API void plotBars(
	const char* label,
	const f32* xs,
	const f32* ys,
	u32 count,
	f32 barWidth = 0.67f,
	const Color& color = Color::white);

/// Add grouped bars to the current plot. The values are laid out item-major:
/// values[item * groupCount + group]. Each item gets its own legend entry and color.
/// \param labels the item labels, must contain itemCount elements
/// \param values the values, must contain itemCount * groupCount elements
/// \param itemCount the number of bars per group
/// \param groupCount the number of groups
/// \param groupWidth the width of a whole group in plot units
/// \param shift the offset of the whole group along X in plot units
HUI_API void plotBarGroups(
	const char* const* labels,
	const f32* values,
	u32 itemCount,
	u32 groupCount,
	f32 groupWidth = 0.67f,
	f32 shift = 0.0f);

/// Add error bars to the current plot
/// \param label the series label shown in the legend, optional
/// \param xs the X values, must contain count elements
/// \param ys the Y values, must contain count elements
/// \param errNeg the negative errors, must contain count elements
/// \param errPos the positive errors, must contain count elements
/// \param count the number of points
/// \param color the error bar color
HUI_API void plotErrorBars(
	const char* label,
	const f32* xs,
	const f32* ys,
	const f32* errNeg,
	const f32* errPos,
	u32 count,
	const Color& color = Color::white);

/// Add stem series to the current plot, a line from the reference value to each point
/// \param label the series label shown in the legend, optional
/// \param xs the X values, must contain count elements
/// \param ys the Y values, must contain count elements
/// \param count the number of points
/// \param yReference the Y value the stems start from
/// \param color the stem and marker color
HUI_API void plotStems(
	const char* label,
	const f32* xs,
	const f32* ys,
	u32 count,
	f32 yReference = 0.0f,
	const Color& color = Color::white);

/// Add lines spanning the whole plot at the given positions
/// \param label the series label shown in the legend, optional
/// \param values the positions, must contain count elements
/// \param count the number of lines
/// \param color the line color
/// \param horizontal true to draw horizontal lines, false for vertical lines
HUI_API void plotInfiniteLines(
	const char* label,
	const f32* values,
	u32 count,
	const Color& color = Color::white,
	bool horizontal = false);

/// Add a heatmap to the current plot. The values are row-major, rows * cols elements.
/// The heatmap covers the plot area from X = 0 to cols and Y = 0 to rows.
/// \param label the series label shown in the legend, optional
/// \param values the heatmap values, must contain rows * cols elements
/// \param rows the number of rows
/// \param cols the number of columns
/// \param scaleMin the value mapped to the low end of the color ramp, >= scaleMax to auto detect
/// \param scaleMax the value mapped to the high end of the color ramp, <= scaleMin to auto detect
HUI_API void plotHeatmap(
	const char* label,
	const f32* values,
	u32 rows,
	u32 cols,
	f32 scaleMin = 0.0f,
	f32 scaleMax = 0.0f);

/// Add a histogram of the given samples to the current plot
/// \param label the series label shown in the legend, optional
/// \param values the samples, must contain count elements
/// \param count the number of samples
/// \param bins the number of histogram bins, zero uses a bin count based on the sample count
/// \param cumulative true to accumulate the bin counts
/// \param color the bar color
HUI_API void plotHistogram(
	const char* label,
	const f32* values,
	u32 count,
	u32 bins = 0,
	bool cumulative = false,
	const Color& color = Color::white);

/// Add a digital (logic) series to the current plot, values above 0.5 are drawn high
/// \param label the series label shown in the legend, optional
/// \param xs the X values, must contain count elements
/// \param ys the logic levels, must contain count elements
/// \param count the number of points
/// \param color the line color
HUI_API void plotDigital(
	const char* label,
	const f32* xs,
	const f32* ys,
	u32 count,
	const Color& color = Color::white);

/// Draw text at a plot position
/// \param x the X plot coordinate
/// \param y the Y plot coordinate
/// \param text the text to draw
/// \param color the text color
HUI_API void plotText(f32 x, f32 y, const char* text, const Color& color = Color::white);

/// Add a legend only entry to the current plot, without drawing anything
/// \param label the series label shown in the legend
/// \param color the legend swatch color
HUI_API void plotDummy(const char* label, const Color& color = Color::white);

/// Begin a 3D plot widget. Add the series for the current frame with the plot3dXxx functions,
/// then call plot3dEnd. The widget keeps its own persistent view state keyed by id: axis limits,
/// auto fitting, the orbit camera and hidden legend entries. Drag with the left mouse button to
/// orbit the camera, drag with the right or middle mouse button to pan, and use the wheel to zoom.
/// Double click or press A to reset the view and fit the data again.
/// \param id unique widget id
/// \param height the widget height, if zero it takes the remaining layout height or the settings default
/// \param flags the 3D plot flags
/// \return true, plot3dEnd must always be called after a successful plot3dBegin
HUI_API bool plot3dBegin(const char* id, f32 height = 0.0f, Plot3DFlags flags = Plot3DFlags::None);

/// End the current 3D plot and draw all the series added since plot3dBegin
HUI_API void plot3dEnd();

/// Set the title shown on top of the current 3D plot
/// \param title the plot title
HUI_API void plot3dSetupTitle(const char* title);

/// Set the axis labels and flags of the current 3D plot
/// \param xLabel the X axis label
/// \param yLabel the Y axis label
/// \param zLabel the Z axis label
/// \param xFlags the X axis flags
/// \param yFlags the Y axis flags
/// \param zFlags the Z axis flags
HUI_API void plot3dSetupAxes(
	const char* xLabel = nullptr,
	const char* yLabel = nullptr,
	const char* zLabel = nullptr,
	Plot3DAxisFlags xFlags = Plot3DAxisFlags::None,
	Plot3DAxisFlags yFlags = Plot3DAxisFlags::None,
	Plot3DAxisFlags zFlags = Plot3DAxisFlags::None);

/// Set the axis limits of the current 3D plot
/// \param xMin the minimum X axis value
/// \param xMax the maximum X axis value
/// \param yMin the minimum Y axis value
/// \param yMax the maximum Y axis value
/// \param zMin the minimum Z axis value
/// \param zMax the maximum Z axis value
/// \param cond when the limits are applied
HUI_API void plot3dSetupAxesLimits(
	f32 xMin,
	f32 xMax,
	f32 yMin,
	f32 yMax,
	f32 zMin,
	f32 zMax,
	PlotLimitsCond cond = PlotLimitsCond::Once);

/// Set the legend location and flags of the current 3D plot
/// \param location where the legend is drawn inside the plot area
/// \param flags the legend flags
HUI_API void plot3dSetupLegend(
	PlotLocation location = PlotLocation::NorthWest,
	PlotLegendFlags flags = PlotLegendFlags::None);

/// Set the location of the mouse coordinates text of the current 3D plot
/// \param location where the mouse text is drawn inside the plot area
HUI_API void plot3dSetupMouseText(PlotLocation location = PlotLocation::SouthEast);

/// \return true if the last drawn 3D plot is hovered
HUI_API bool plot3dIsHovered();

/// Get the visible limits of the last drawn 3D plot
/// \param xMin [out] the minimum X axis limit
/// \param xMax [out] the maximum X axis limit
/// \param yMin [out] the minimum Y axis limit
/// \param yMax [out] the maximum Y axis limit
/// \param zMin [out] the minimum Z axis limit
/// \param zMax [out] the maximum Z axis limit
/// \return true if there is a last drawn 3D plot
HUI_API bool plot3dGetLimits(
	f32* xMin,
	f32* xMax,
	f32* yMin,
	f32* yMax,
	f32* zMin,
	f32* zMax);

/// Get the mouse position in 3D plot coordinates on the view plane through the plot center
/// \param x [out] the mouse X position in plot coordinates
/// \param y [out] the mouse Y position in plot coordinates
/// \param z [out] the mouse Z position in plot coordinates
/// \return true if the mouse is over the plot area
HUI_API bool plot3dGetMousePosition(f32* x, f32* y, f32* z);

/// Get the camera yaw, pitch and zoom of the last drawn 3D plot
/// \param yaw [out] the camera yaw angle in radians
/// \param pitch [out] the camera pitch angle in radians
/// \param zoom [out] the camera zoom
/// \return true if there is a last drawn 3D plot
HUI_API bool plot3dGetCamera(f32* yaw, f32* pitch, f32* zoom);

/// Set the camera yaw, pitch and zoom of the current or last 3D plot
/// \param yaw the camera yaw angle in radians
/// \param pitch the camera pitch angle in radians
/// \param zoom the camera zoom
HUI_API void plot3dSetCamera(f32 yaw, f32 pitch, f32 zoom);

/// Reset the camera and fit the axes of the current or last 3D plot to its data
HUI_API void plot3dResetView();

/// Add a 3D line series to the current plot
/// \param label the series label shown in the legend, optional
/// \param points the points, must contain count elements
/// \param count the number of points
/// \param color the line color
/// \param lineWidth the line width at 100% UI scale
HUI_API void plot3dLine(
	const char* label,
	const Point3* points,
	u32 count,
	const Color& color = Color::white,
	f32 lineWidth = 1.0f);

/// Add a 3D scatter series to the current plot
/// \param label the series label shown in the legend, optional
/// \param points the points, must contain count elements
/// \param count the number of points
/// \param color the marker color
/// \param markerSize the marker size at 100% UI scale, zero uses the settings default
HUI_API void plot3dScatter(
	const char* label,
	const Point3* points,
	u32 count,
	const Color& color = Color::white,
	f32 markerSize = 0.0f);

/// Add 3D bars to the current plot, each bar starts at a base point and extends along the Y axis
/// \param label the series label shown in the legend, optional
/// \param bases the bar base points, must contain count elements
/// \param heights the bar heights along Y, must contain count elements
/// \param count the number of bars
/// \param barSize the square bar footprint size in plot units
/// \param color the bar color
HUI_API void plot3dBars(
	const char* label,
	const Point3* bases,
	const f32* heights,
	u32 count,
	f32 barSize = 0.3f,
	const Color& color = Color::white);

/// Add a 3D surface built from a row-major grid of points
/// \param label the series label shown in the legend, optional
/// \param points the grid points, must contain rows * cols elements, row-major
/// \param rows the number of grid rows
/// \param cols the number of grid columns
/// \param color the surface color, shaded by the surface normal
/// \param wireframe true to draw only the surface grid lines
HUI_API void plot3dSurface(
	const char* label,
	const Point3* points,
	u32 rows,
	u32 cols,
	const Color& color = Color::white,
	bool wireframe = false);

/// Add a 3D triangle mesh to the current plot
/// \param label the series label shown in the legend, optional
/// \param vertices the mesh vertices, must contain vertexCount elements
/// \param vertexCount the number of vertices
/// \param indices the triangle indices, must contain indexCount elements
/// \param indexCount the number of indices, a multiple of three
/// \param color the mesh color, shaded by the triangle normals
/// \param cullBackFaces true to cull back facing triangles, the mesh must use counter-clockwise outward winding
HUI_API void plot3dMesh(
	const char* label,
	const Point3* vertices,
	u32 vertexCount,
	const u32* indices,
	u32 indexCount,
	const Color& color = Color::white,
	bool cullBackFaces = true);

/// Draw text at a 3D plot position
/// \param position the 3D plot position
/// \param text the text to draw
/// \param color the text color
HUI_API void plot3dText(const Point3& position, const char* text, const Color& color = Color::white);

/// Add a legend only entry to the current 3D plot, without drawing anything
/// \param label the series label shown in the legend
/// \param color the legend swatch color
HUI_API void plot3dDummy(const char* label, const Color& color = Color::white);

/// Draw a selectable label
/// \param label the selectable's text
/// \param stateFlags the state of the selectable widget
/// \return true if it is selected
HUI_API bool selectable(const char* label, SelectableFlags stateFlags = SelectableFlags::Normal);

/// Draw a hyperlink text widget
/// \param label the link text
/// \param horizontalAlign the text align mode horizontally in the current layout rectangle
/// \return true if the link was clicked
HUI_API bool link(const char* label, HAlignType horizontalAlign = HAlignType::Left);

//////////////////////////////////////////////////////////////////////////
// Separators
//////////////////////////////////////////////////////////////////////////

/// Draw a horizontal line widget
HUI_API void line();

/// Leave a normal space between previous widget and next one
/// \param customSpacing custom spacing amount, zero uses the current widget spacing
HUI_API void space(f32 customSpacing = 0.0f);

/// Make the next widget appear on the same line as the previous widget (Dear ImGui style)
/// Call this after a widget to position the next widget horizontally
/// After each widget, same-line mode automatically ends, so you must call sameLine() again for each subsequent widget
/// \param offsetX optional additional horizontal offset
/// \param spacing optional spacing between widgets, if 0 uses default spacing
HUI_API void sameLine(f32 offsetX = 0.0f, f32 spacing = 0.0f);

/// Set the width of the next widget drawn, overriding the default widget width
/// \param width the next widget width
HUI_API void widgetSetNextWidth(f32 width);

/// Set the height of the next widget drawn, overriding Settings::lineHeight and the default widget height, the value is the total widget height including padding
/// \param height the next widget height
HUI_API void widgetSetNextHeight(f32 height);

/// Begin a custom user viewport area
/// \param id unique widget id
/// \param height the height of the viewport, if zero, it will take the entire remaining container height
/// \return the rectangle in window coordinates of the actual viewport area, use this to draw your custom things in
HUI_API Rect viewportBegin(const char* id, f32 height = 0);

/// End the current user viewport
HUI_API void viewportEnd();

//////////////////////////////////////////////////////////////////////////
// Menus
//////////////////////////////////////////////////////////////////////////

/// Begin a menu bar widget
HUI_API bool menuBarBegin();

/// End the current menu bar widget
HUI_API void menuBarEnd();

/// Begin a menu widget (it will show up only when clicked)
/// \param label the menu text
/// \param flags the menu flags
/// \return true if the menu is visible, use it in a if() statement to show menu items
HUI_API bool menuBegin(const char* label, SelectableFlags flags = SelectableFlags::Normal);

/// End the current menu
HUI_API void menuEnd();

/// Begin drawing a context menu which will open on right click on the previous widget
/// \param flags the context menu flags
/// \return true if the menu is opened/visible
HUI_API bool contextMenuBegin(ContextMenuFlags flags = ContextMenuFlags::None);

/// End the current context menu
HUI_API void contextMenuEnd();

/// Draw a menu item widget, use inside begin/end menu (or context menu)
/// \param label the menu item text
/// \param shortcut the key shortcut text
/// \param img the menu item left side image
/// \param flags the menu item flags
/// \return true if the menu item was clicked on
HUI_API bool menuItem(const char* label, const char* shortcut = "", HImage img = 0, SelectableFlags flags = SelectableFlags::Normal);

/// Draw a menu item separator
HUI_API void menuSeparator();

//////////////////////////////////////////////////////////////////////////
// Tabs
//////////////////////////////////////////////////////////////////////////

/// Start a tab group
/// \param selectedIndex the selected tab index
HUI_API void tabGroupBegin(TabIndex selectedIndex);

/// Draw a tab widget
/// \param label the text of the tab
/// \param img the image of the tab
HUI_API void tab(const char* label, HImage img);

/// End the tab group
HUI_API TabIndex tabGroupEnd();

//////////////////////////////////////////////////////////////////////////
// Immediate state query for the last widget
//////////////////////////////////////////////////////////////////////////

/// \return true if the previous widget is hovered
HUI_API bool widgetIsHovered();

/// \return true if the previous widget is focused
HUI_API bool widgetIsFocused();

/// \return true if the previous widget is pressed down
HUI_API bool widgetIsPressed();

/// \return true if the previous widget is clicked
HUI_API bool widgetIsClicked();

/// \return true if the previous widget is visible
HUI_API bool widgetIsVisible();

/// \return true if the change for the widget's value ended, used for undo systems to add the undo action only after the drag/edit ended
HUI_API bool widgetIsChangeEnded();

/// \return the current widget id (the next widget's id)
HUI_API WidgetId widgetGetId();

/// \return the current drawing position of widgets in the current layout, in unscaled pixels
HUI_API Point widgetGetPosition();
/// Set the drawing position of the next widget
/// \param position the new widget position
HUI_API void widgetSetPosition(const Point& position);
/// Push the current widget drawing position, after this you can move the widget position and restore it later
HUI_API void widgetPushPosition();
/// Pop the previously pushed widget drawing position
HUI_API void widgetPopPosition();
/// \return the rectangle of the previous widget, in window coordinates
HUI_API Rect widgetGetRect();

/// \return the current mouse position inside current window
HUI_API Point mouseGetPosition();

/// Set the mouse position in screen coordinates
/// \param pos the position to set
HUI_API void mouseSetPosition(const Point& pos);

//////////////////////////////////////////////////////////////////////////
// Undo / redo history
//////////////////////////////////////////////////////////////////////////

/// Add an undoable action to the history, clearing all redoable entries
/// \param name the action name, shown in custom history UIs
/// \param undo callback that reverts the action, called by historyUndo
/// \param redo callback that reapplies the action, called by historyRedo
/// \param userData user data passed to the callbacks
/// \param discard optional callback that releases userData when the entry is discarded
HUI_API void historyPush(const char* name, HistoryCallback undo, HistoryCallback redo, void* userData, HistoryDiscardCallback discard = nullptr);

/// Undo the last action
/// \return true if an action was undone
HUI_API bool historyUndo();

/// Redo the last undone action
/// \return true if an action was redone
HUI_API bool historyRedo();

/// \return true if there is an action to undo
HUI_API bool historyCanUndo();

/// \return true if there is an action to redo
HUI_API bool historyCanRedo();

/// Remove all history entries, discarding their user data
HUI_API void historyClear();

/// Set the maximum number of entries kept in the history, older entries are discarded
/// \param maxEntries the maximum entry count, zero keeps an unlimited amount of entries
HUI_API void historySetMaxEntries(u32 maxEntries);

/// \return the maximum number of entries kept in the history, zero means unlimited
HUI_API u32 historyGetMaxEntries();

/// \return the number of undoable entries
HUI_API u32 historyGetUndoCount();

/// \return the number of redoable entries
HUI_API u32 historyGetRedoCount();

/// \return the total number of entries, undoable and redoable
HUI_API u32 historyGetCount();

/// \return the index of the current position in the history, entries before it are applied
HUI_API u32 historyGetPosition();

/// \param index the entry index, the oldest entry has index zero
/// \return the name of the entry at index, empty string on invalid index
/// The returned string is valid until the history changes
HUI_API const char* historyGetEntryName(u32 index);

/// \return the name of the action that historyUndo will revert, empty string if none
/// The returned string is valid until the history changes
HUI_API const char* historyGetUndoName();

/// \return the name of the action that historyRedo will reapply, empty string if none
/// The returned string is valid until the history changes
HUI_API const char* historyGetRedoName();

//////////////////////////////////////////////////////////////////////////
// Drag and drop logic support
//////////////////////////////////////////////////////////////////////////

/// \return true if there is a drag intent
HUI_API bool dragDropWantsTo();

/// set the mouse cursor to be used when dropping allowed
/// \param dropAllowedCursor the mouse cursor
HUI_API void dragDropSetMouseCursor(HMouseCursor dropAllowedCursor);

/// Begin dragging an object
/// \param dragObjectUserType the user type for the object
/// \param dragObject the user object to drag as payload
HUI_API void dragDropBegin(u32 dragObjectUserType, void* dragObject);

/// End drag and drop operation
HUI_API void dragDropEnd();

/// Allow drag drop for the next widgets
HUI_API void dragDropAllow();

/// Disallow drop for the next widgets
HUI_API void dragDropDisallow();

/// \return true if the user dropped payload on previous widget
HUI_API bool dragDropDroppedOnWidget();

/// \return the drag drop payload user object pointer
HUI_API void* dragDropGetObject();

/// \return the drag drop payload user object type
HUI_API u32 dragDropGetObjectType();

//////////////////////////////////////////////////////////////////////////
// Custom widgets
//////////////////////////////////////////////////////////////////////////

/// Begin drawing a custom widget
/// \param id unique widget id
/// \param height the widget height
/// \return the widget rectangle in window coordinates
HUI_API Rect customWidgetBegin(const char* id, f32 height = 0.0f);

/// End custom widget drawing
HUI_API void customWidgetEnd();

/// Increment the current UI layer index, used to draw widgets in higher layers (drawn on top)
HUI_API void layerIndexIncrement();
/// Decrement the current UI layer index
/// \return the layer index after decrementing
HUI_API u32 layerIndexDecrement();
/// Decrement the maximum layer index of the current window, used internally when a window's layer stack ends
HUI_API void layerDecrementWindowMaxLayerIndex();

/// Returns true if the current layer is the topmost input layer, used by custom widgets to ignore mouse events under popups and menus
HUI_API bool layerIsActive();

/// Set the renderer font used by subsequent custom render text calls
/// \param font the font to use, null is ignored
HUI_API void rendererFontSet(HFont font);
/// Push the current renderer font and set a new one for subsequent custom render text calls
/// \param font the font to use, null is ignored
HUI_API void rendererFontPush(HFont font);
/// Restore the renderer font pushed with rendererFontPush
HUI_API void rendererFontPop();
/// Draw text inside a rectangle, aligned within it
/// \param text the text to draw (UTF-8)
/// \param rect the rectangle to draw the text in (window coordinates)
/// \param horizontalAlign the horizontal text alignment
/// \param verticalAlign the vertical text alignment
HUI_API void renderDrawTextInBox(const char* text, const Rect& rect, HAlignType horizontalAlign, VAlignType verticalAlign);
/// \return the pixel size (width, height) of the given text with the current font
/// \param text the text to measure
HUI_API Point renderGetTextSize(const char* text);
/// Fit an image inside a view rectangle while keeping its aspect ratio.
/// The image is only shrunk when it does not fit; it is never enlarged.
/// \param imageWidth the source image width in pixels
/// \param imageHeight the source image height in pixels
/// \param viewWidth the maximum available width in pixels
/// \param viewHeight the maximum available height in pixels
/// \param newWidth receives the fitted width
/// \param newHeight receives the fitted height
/// \param ignoreHeight when true, the view height does not constrain the result
/// \param ignoreWidth when true, the view width does not constrain the result
/// \return true if the image had to be resized to fit
HUI_API bool viewportImageSizeFit(
	f32 imageWidth, f32 imageHeight,
	f32 viewWidth, f32 viewHeight,
	f32& newWidth, f32& newHeight,
	bool ignoreHeight, bool ignoreWidth);

/// Draw an image at a position with a given scale
/// \param image the image to draw
/// \param position the draw position
/// \param scale the draw scale
HUI_API void renderDrawImage(HImage image, const Point& position, f32 scale);
/// Draw an image stretched to fill a rectangle
/// \param image the image to draw
/// \param rect the rectangle to fill
HUI_API void renderDrawStretchedImage(HImage image, const Rect& rect);
/// Draw a 9-cell border image to fill a rectangle
/// \param image the image to draw
/// \param border the border size of the 9-cell image, in pixels
/// \param rect the rectangle to fill
HUI_API void renderDrawBorderedImage(HImage image, u32 border, const Rect& rect);
/// Set the current line drawing style, used by the render drawing functions
/// \param style the line style
HUI_API void renderSetLineStyle(const LineStyle& style);
/// Set the current fill drawing style, used by the render drawing functions
/// \param style the fill style
HUI_API void renderSetFillStyle(const FillStyle& style);
/// Set the current render color, used by the render drawing functions
/// \param color the render color
HUI_API void renderSetColor(const Color& color);
/// Draw a line between two points
/// \param a the first point
/// \param b the second point
HUI_API void renderDrawLine(const Point& a, const Point& b);
/// Draw a connected line through the given points
/// \param points the array of points
/// \param pointCount the number of points
/// \param closed if true the polyline is closed (connects the last point to the first)
HUI_API void renderDrawPolyLine(const Point* points, u32 pointCount, bool closed = false);
/// Draw a circle outline
/// \param center the circle center
/// \param radius the circle radius
/// \param segments the number of segments to approximate the circle
HUI_API void renderDrawCircle(const Point& center, f32 radius, u32 segments = 32);
/// Draw an ellipse outline
/// \param center the ellipse center
/// \param radiusX the horizontal radius
/// \param radiusY the vertical radius
/// \param segments the number of segments to approximate the ellipse
HUI_API void renderDrawEllipse(const Point& center, f32 radiusX, f32 radiusY, u32 segments = 32);
/// Draw a solid (filled) circle
/// \param center the circle center
/// \param radius the circle radius
/// \param segments the number of segments to approximate the circle
HUI_API void renderDrawSolidCircle(const Point& center, f32 radius, u32 segments = 32);
/// Draw a solid (filled) pie, a circle sector from startAngle to endAngle
/// \param center the pie center
/// \param radius the pie radius
/// \param startAngle the sector start angle in radians (0 points right, increases clockwise)
/// \param endAngle the sector end angle in radians (must be greater than startAngle)
/// \param segments the number of segments to approximate the arc
HUI_API void renderDrawSolidPie(const Point& center, f32 radius, f32 startAngle, f32 endAngle, u32 segments = 32);
/// Draw a pie outline, an arc from startAngle to endAngle with two lines to the center
/// \param center the pie center
/// \param radius the pie radius
/// \param startAngle the arc start angle in radians (0 points right, increases clockwise)
/// \param endAngle the arc end angle in radians (must be greater than startAngle)
/// \param segments the number of segments to approximate the arc
HUI_API void renderDrawPie(const Point& center, f32 radius, f32 startAngle, f32 endAngle, u32 segments = 32);
/// Draw a rectangle outline
/// \param rc the rectangle
HUI_API void renderDrawRectangle(const Rect& rc);
/// Draw a solid (filled) rectangle
/// \param rc the rectangle
HUI_API void renderDrawSolidRectangle(const Rect& rc);
/// Draw a spline through the given control points
/// \param points the array of spline control points
/// \param count the number of control points
/// \param type the interpolation algorithm used to build the curve
/// \param segmentSize the length in pixels of each spline segment
/// \param closed whether the curve loops back from the last control point to the first
HUI_API void renderDrawSpline(SplineControlPoint* points, u32 count, SplineType type = SplineType::Hermite, f32 segmentSize = 15, bool closed = false);
/// Sample a spline into an output buffer of 2d points. Returns number of points written.
/// If outPoints is null, returns how many points would be generated with given params.
/// \param points the spline control points
/// \param count the number of control points
/// \param type the spline interpolation algorithm
/// \param segmentSize the distance between sampled points
/// \param closed true to join the last point back to the first one
/// \param outPoints optional output buffer, null to only query the point count
/// \param maxPoints the capacity of outPoints, in points
/// \return the number of points written, or the number of points that would be generated
HUI_API u32 splineSample(const SplineControlPoint* points, u32 count, SplineType type = SplineType::Hermite, f32 segmentSize = 15, bool closed = false, Point* outPoints = nullptr, u32 maxPoints = 0);
/// Draw an arrow from a start point to an end point
/// \param startPoint the arrow start point
/// \param endPoint the arrow tip point
/// \param tipLength the length of the arrow head
/// \param tipWidth the width of the arrow head
/// \param drawBodyLine if true the arrow body line is drawn
HUI_API void renderDrawArrow(const Point& startPoint, const Point& endPoint, f32 tipLength, f32 tipWidth, bool drawBodyLine = true);
/// Draw a solid (filled) triangle
/// \param p1 the first triangle point
/// \param p2 the second triangle point
/// \param p3 the third triangle point
HUI_API void renderDrawSolidTriangle(const Point& p1, const Point& p2, const Point& p3);

//////////////////////////////////////////////////////////////////////////
// Utility and complex/combined widgets
//////////////////////////////////////////////////////////////////////////

/// Draw an inline color picker widget
/// \param id unique widget id
/// \param inOutColor the color to edit (in/out)
/// \param flags the color picker flags
/// \param oldColor optional previous color for comparison
/// \param customColors optional array of custom swatch colors (requires ShowPalette flag)
/// \param customColorCount pointer to number of custom colors (in/out)
/// \param maxCustomColors max capacity of the customColors array
/// \return true if the color was changed
HUI_API bool colorPicker(const char* id, Color* inOutColor, ColorPickerFlags flags = (ColorPickerFlags)0, const Color* oldColor = nullptr, Color* customColors = nullptr, u32* customColorCount = nullptr, u32 maxCustomColors = 0);

/// Draw a color picker popup (a color swatch that opens a full color picker in a popup on click)
/// \param id unique widget id
/// \param inOutColor the color to edit (in/out)
/// \param flags the color picker flags
/// \param oldColor optional previous color for comparison
/// \param customColors optional array of custom swatch colors (requires ShowPalette flag)
/// \param customColorCount pointer to number of custom colors (in/out)
/// \param maxCustomColors max capacity of the customColors array
/// \return true if the color was changed
HUI_API bool colorPickerPopup(const char* id, Color* inOutColor, ColorPickerFlags flags = (ColorPickerFlags)0, const Color* oldColor = nullptr, Color* customColors = nullptr, u32* customColorCount = nullptr, u32 maxCustomColors = 0);

/// Draw a date time picker widget, with an inline calendar and optional time fields
/// \param id unique widget id
/// \param inOutDateTime the date and time to edit (in/out)
/// \param flags the date time picker flags, use ShowDate and/or ShowTime to choose the visible parts
/// \return true if the date or time was changed
HUI_API bool dateTimePicker(const char* id, DateTime* inOutDateTime, DateTimePickerFlags flags = DateTimePickerFlags::None);

/// Draw a date time picker popup (a date time button that opens the full date time picker in a popup on click)
/// \param id unique widget id
/// \param inOutDateTime the date and time to edit (in/out)
/// \param flags the date time picker flags, use ShowDate and/or ShowTime to choose the visible parts
/// \return true while the popup is open
HUI_API bool dateTimePickerPopup(const char* id, DateTime* inOutDateTime, DateTimePickerFlags flags = DateTimePickerFlags::None);

/// Draw a custom file dialog widget, a popup like the OS file dialogs, that navigates
/// a virtual file system provided by the listCallback
/// \param id unique widget id
/// \param listCallback the callback that lists the contents of a path, called every time the dialog needs the entries of a path
/// \param userData user data passed to the listCallback
/// \param outResult buffer where the chosen path is written when the dialog is confirmed.
/// \param resultBufferSize the size of the outResult buffer in bytes
/// \param flags the dialog flags
/// \param previewCallback optional callback to draw a preview of the selected entry; when non-null a preview panel is shown on the right side of the entries list
/// \param previewUserData user data passed to previewCallback
/// \param createFolderCallback optional callback that creates a folder in the current path; when non-null a "New folder" button is shown
/// \param createFolderUserData user data passed to createFolderCallback
/// \return true when a path was chosen, in this case outResult is filled with the chosen path
HUI_API bool customFileDialog(const char* id, CustomFileDialogListCallback listCallback, void* userData, char* outResult, u32 resultBufferSize, CustomFileDialogFlags flags = CustomFileDialogFlags::None, CustomFileDialogPreviewCallback previewCallback = nullptr, void* previewUserData = nullptr, CustomFileDialogCreateFolderCallback createFolderCallback = nullptr, void* createFolderUserData = nullptr);

/// Load a Lottie animation from a JSON file
/// \param path the path to the Lottie JSON file
/// \return the loaded animation handle, or null on failure
HUI_API HLottieAnimation lottieAnimationLoadFromFile(const char* path);

/// Load a Lottie animation from an in-memory JSON string
/// \param jsonText the Lottie JSON text
/// \param jsonSize the size of the JSON text in bytes
/// \return the loaded animation handle, or null on failure
HUI_API HLottieAnimation lottieAnimationLoadFromMemory(const char* jsonText, u32 jsonSize);

/// Destroy a loaded Lottie animation
/// \param animation the animation handle to destroy
HUI_API void lottieAnimationDestroy(HLottieAnimation animation);

/// \return the width of the Lottie animation in composition units
HUI_API f32 lottieAnimationGetWidth(HLottieAnimation animation);
/// \return the height of the Lottie animation in composition units
HUI_API f32 lottieAnimationGetHeight(HLottieAnimation animation);
/// \return the duration of the Lottie animation in seconds
HUI_API f32 lottieAnimationGetDuration(HLottieAnimation animation);
/// \return the frame rate of the Lottie animation
HUI_API f32 lottieAnimationGetFrameRate(HLottieAnimation animation);
/// \return the number of frames in the Lottie animation
HUI_API f32 lottieAnimationGetTotalFrames(HLottieAnimation animation);

/// Draw a Lottie animation player widget. The animation is scaled to fit the widget
/// rectangle and clipped to it, unless disabled by the flags. Lottie support is limited:
/// shape layers (groups, rect, ellipse, star, paths, solid and gradient fills and strokes,
/// trim paths, transforms, parenting, solid layers, precompositions and basic alpha mattes)
/// are supported; text, image, masks, effects, blend modes, merge paths, round corners,
/// offset paths, expressions and other advanced features are not.
/// \param id unique widget id
/// \param animation the loaded Lottie animation
/// \param state the playback state, owned by the caller; may be null to draw the first frame statically
/// \param height the widget height, if zero it takes the settings default height
/// \param flags the player flags
/// \return true if the widget was clicked
HUI_API bool lottiePlayer(
	const char* id,
	HLottieAnimation animation,
	LottiePlayerState* state = nullptr,
	f32 height = 0.0f,
	LottiePlayerFlags flags = LottiePlayerFlags::None);

/// Draw a 3D double vector editor widget
/// \param id unique widget id
/// \param x the X component (in/out)
/// \param y the Y component (in/out)
/// \param z the Z component (in/out)
/// \param scrollStep how much the value changes per scrolled pixel
/// \param flags the vector editor flags
/// \param precision the number of displayed decimal places
/// \param indeterminateStr text shown for components flagged with the Indeterminate* flags
/// \return true if any component was changed
HUI_API bool vec3Editor(const char* id, f64& x, f64& y, f64& z, f64 scrollStep = 0.03f, VectorEditorFlags flags = VectorEditorFlags::None, u32 precision = 6, const char* indeterminateStr = "Indeterminate");

/// Draw a 3D float vector editor widget
/// \param id unique widget id
/// \param x the X component (in/out)
/// \param y the Y component (in/out)
/// \param z the Z component (in/out)
/// \param scrollStep how much the value changes per scrolled pixel
/// \param flags the vector editor flags
/// \param precision the number of displayed decimal places
/// \param indeterminateStr text shown for components flagged with the Indeterminate* flags
/// \return true if any component was changed
HUI_API bool vec3Editor(const char* id, f32& x, f32& y, f32& z, f32 scrollStep = 0.03f, VectorEditorFlags flags = VectorEditorFlags::None, u32 precision = 6, const char* indeterminateStr = "Indeterminate");

/// Draw a 2D double vector editor widget
/// \param id unique widget id
/// \param x the X component (in/out)
/// \param y the Y component (in/out)
/// \param scrollStep how much the value changes per scrolled pixel
/// \param flags the vector editor flags
/// \param precision the number of displayed decimal places
/// \param indeterminateStr text shown for components flagged with the Indeterminate* flags
/// \return true if any component was changed
HUI_API bool vec2Editor(const char* id, f64& x, f64& y, f64 scrollStep = 0.03f, VectorEditorFlags flags = VectorEditorFlags::None, u32 precision = 6, const char* indeterminateStr = "Indeterminate");

/// Draw a 2D float vector editor widget
/// \param id unique widget id
/// \param x the X component (in/out)
/// \param y the Y component (in/out)
/// \param scrollStep how much the value changes per scrolled pixel
/// \param flags the vector editor flags
/// \param precision the number of displayed decimal places
/// \param indeterminateStr text shown for components flagged with the Indeterminate* flags
/// \return true if any component was changed
HUI_API bool vec2Editor(const char* id, f32& x, f32& y, f32 scrollStep = 0.03f, VectorEditorFlags flags = VectorEditorFlags::None, u32 precision = 6, const char* indeterminateStr = "Indeterminate");

/// Draw a 4D double vector editor widget
/// \param id unique widget id
/// \param x the X component (in/out)
/// \param y the Y component (in/out)
/// \param z the Z component (in/out)
/// \param w the W component (in/out)
/// \param scrollStep how much the value changes per scrolled pixel
/// \param flags the vector editor flags
/// \param precision the number of displayed decimal places
/// \param indeterminateStr text shown for components flagged with the Indeterminate* flags
/// \return true if any component was changed
HUI_API bool vec4Editor(const char* id, f64& x, f64& y, f64& z, f64& w, f64 scrollStep = 0.03f, VectorEditorFlags flags = VectorEditorFlags::None, u32 precision = 6, const char* indeterminateStr = "Indeterminate");

/// Draw a 4D float vector editor widget
/// \param id unique widget id
/// \param x the X component (in/out)
/// \param y the Y component (in/out)
/// \param z the Z component (in/out)
/// \param w the W component (in/out)
/// \param scrollStep how much the value changes per scrolled pixel
/// \param flags the vector editor flags
/// \param precision the number of displayed decimal places
/// \param indeterminateStr text shown for components flagged with the Indeterminate* flags
/// \return true if any component was changed
HUI_API bool vec4Editor(const char* id, f32& x, f32& y, f32& z, f32& w, f32 scrollStep = 0.03f, VectorEditorFlags flags = VectorEditorFlags::None, u32 precision = 6, const char* indeterminateStr = "Indeterminate");

/// Draw an object reference editor
/// \param id unique widget id
/// \param targetImg the target/crosshair button image, zero uses the theme image
/// \param clearImg the clear button image, zero uses the theme image
/// \param iconImg optional icon of the referenced object, drawn before its name
/// \param objectTypeName the object type name, shown when no object is assigned
/// \param valueAsString the text shown for the current object
/// \param objectType the drag-drop user type accepted by the editor
/// \param outObject the referenced object (in/out), null when nothing is assigned
/// \param objectValueWasModified [out] set true when the reference changed this frame
/// \param refCount the number of optional entries in the reference drop down
/// \param refNames the names of the optional reference entries
/// \param refValues the values of the optional reference entries
/// \param iconSize the size of iconImg, zero derives it from the row height
/// \param indeterminateStr optional text shown when no object is assigned (instead of "None (TypeName)")
HUI_API bool objectRefEditor(const char* id, HImage targetImg, HImage clearImg, HImage iconImg, const char* objectTypeName, const char* valueAsString, u32 objectType, void** outObject, bool* objectValueWasModified, u32 refCount = 0, const char** refNames = nullptr, void** refValues = nullptr, f32 iconSize = 0, const char* indeterminateStr = nullptr);

//////////////////////////////////////////////////////////////////////////
// Utility functions
//////////////////////////////////////////////////////////////////////////

/// Convert an int value to string
/// \param value the value to convert
/// \param outString the buffer where the string is written
/// \param outStringMaxSize the size of the outString buffer in bytes
/// \param fillerZeroesCount the minimum number of digits, padded with leading zeroes
HUI_API void stringFromI32(i32 value, char* outString, u32 outStringMaxSize, u32 fillerZeroesCount = 0);

/// Convert a float value to string
/// \param value the value to convert
/// \param outString the buffer where the string is written
/// \param outStringMaxSize the size of the outString buffer in bytes
/// \param decimalPlaces the number of decimal places, ~0 uses a default
HUI_API void stringFromF32(f32 value, char* outString, u32 outStringMaxSize, i32 decimalPlaces = ~0);

/// Create a color from a text string, supports named colors (like "red", "darkBlue") and "r g b a" components (0-255)
/// \param colorText the color text
/// \return the parsed color, white if the text can't be parsed
HUI_API Color colorFromText(const char* colorText);
/// Create a color from a hex string like "#RRGGBB" or "RRGGBBAA"
/// \param hexText the hex color string
/// \return the parsed color, white if the text can't be parsed
HUI_API Color colorFromHex(const char* hexText);
/// Create an RGBA color value from a hex string like "#RRGGBB" or "RRGGBBAA"
/// \param hexText the hex color string
/// \return the RGBA color value
HUI_API u32 colorIntFromHex(const char* hexText);
/// Convert a color to an 8-digit uppercase RRGGBBAA hex string without a '#' prefix
/// \param color the color to convert
/// \return the hex color string
HUI_API std::string colorToHex(const Color& color);
/// Convert an RGBA color value to an 8-digit uppercase RRGGBBAA hex string without a '#' prefix
/// \param color the RGBA color value to convert
/// \return the hex color string
HUI_API std::string colorIntToHex(const u32 color);
/// Convert a color from HSV to RGB, the hue in the H channel, the saturation in the S channel and the value in the V channel
/// \param hsv the HSV color with channels in the 0..1 range
/// \return the RGB color
HUI_API Color colorHsvToRgb(const Color& hsv);
/// Convert a color from RGB to HSV, the hue in the H channel, the saturation in the S channel and the value in the V channel
/// \param rgb the RGB color with channels in the 0..1 range
/// \return the HSV color
HUI_API Color colorRgbToHsv(const Color& rgb);
/// Create a color from a hue
/// \param h the hue value in the 0..1 range
/// \param alpha the alpha channel value
/// \return the RGB color
HUI_API Color colorHueToRgb(f32 h, f32 alpha);

//////////////////////////////////////////////////////////////////////////
// Demo
//////////////////////////////////////////////////////////////////////////

/// Draw a demo window showcasing all widgets in all argument modes, organized in expandable sections
HUI_API void showDemo();

}
