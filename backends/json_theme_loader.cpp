#include "json_theme_loader.h"
#include <json/json.h>
#include <json/reader.h>
#include <unordered_map>
#include <filesystem>
#include <stb/stb_image.h>
#include <stb/stb_image_write.h>
#include <limits.h>
#include <cmath>

namespace hui
{
bool loadPngImage(const char* path, ImageData& outImage)
{
	deleteImageData(outImage);

	if (!path)
		return false;

	i32 width = 0;
	i32 height = 0;
	i32 comp = 0;
	stbi_uc* imgFileData = nullptr;
	HFile file = contextGetSettings().services.open(path, "rb");
	u64 fsize = 0;

	if (!file)
	{
		return false;
	}

	if (!contextGetSettings().services.seek(file, FileSeekMode::End, 0))
	{
		contextGetSettings().services.close(file);
		return false;
	}

	fsize = contextGetSettings().services.tell(file);

	if (fsize == 0 || fsize == (u64)-1 || fsize > (u64)INT_MAX)
	{
		contextGetSettings().services.close(file);
		return false;
	}

	if (!contextGetSettings().services.seek(file, FileSeekMode::Set, 0))
	{
		contextGetSettings().services.close(file);
		return false;
	}

	imgFileData = new stbi_uc[(size_t)fsize];
	auto readSize = contextGetSettings().services.read(file, imgFileData, (size_t)fsize);

	if (fsize != readSize)
	{
		delete[] imgFileData;
		contextGetSettings().services.close(file);

		return false;
	}

	contextGetSettings().services.close(file);

	stbi_uc* data = stbi_load_from_memory(imgFileData, (int)fsize, &width, &height, &comp, 4);

	bool result = !(!data || !width || !height || !comp);

	if (result)
	{
		u64 pixelCount = (u64)width * (u64)height;

		if (pixelCount > (u64)((size_t)-1) / sizeof(Rgba32))
		{
			result = false;
		}
		else
		{
			outImage.pixels = new Rgba32[(size_t)pixelCount];
			memcpy(outImage.pixels, (Rgba32*)data, sizeof(Rgba32) * (size_t)pixelCount);
			outImage.width = (u32)width;
			outImage.height = (u32)height;
		}
	}

	if (data)
	{
		stbi_image_free(data);
	}

	delete[] imgFileData;

	return result;
}

bool savePngImage(const char* path, const ImageData& image)
{
	struct PngWriteState
	{
		const char* path = nullptr;
		bool ok = false;
	};

	auto write_func = [](void* context, void* data, int size)
	{
		PngWriteState* state = (PngWriteState*)context;

		if (!state || !state->path || !data || size < 0)
			return;

		HFile file = contextGetSettings().services.open(state->path, "wb");

		if (!file)
			return;

		size_t written = contextGetSettings().services.write(file, data, (size_t)size);
		contextGetSettings().services.close(file);
		state->ok = written == (size_t)size;
	};

	PngWriteState state;
	state.path = path;

	if (!path || !image.pixels || !image.width || !image.height
		|| image.width > (u32)INT_MAX / 4 - 1
		|| (u64)image.width * 4 * image.height > (u64)INT_MAX)
		return false;

	if (0 == stbi_write_png_to_func(write_func, &state, (int)image.width, (int)image.height, 32 / 8, image.pixels, 0))
		return false;

	return state.ok;
}

void deleteImageData(ImageData& image)
{
	delete [] image.pixels;
	image.pixels = nullptr;
	image.width = 0;
	image.height = 0;
}

static std::string readTextFile(const char* path)
{
	auto file = contextGetSettings().services.open(path, "rb");

	if (!file)
		return std::string("");

	contextGetSettings().services.seek(file, FileSeekMode::End, 0);
	auto size = contextGetSettings().services.tell(file);
	std::string text;

	if (size != 0 && size != (size_t)-1
		&& contextGetSettings().services.seek(file, FileSeekMode::Set, 0))
	{
		char* buffer = new char[size + 1];
		memset(buffer, 0, size + 1);
		auto readBytes = contextGetSettings().services.read(file, buffer, size);

		if (readBytes == size)
			text = buffer;

		delete[] buffer;
	}

	contextGetSettings().services.close(file);

	return text;
}

static WidgetType getWidgetTypeFromName(std::string name)
{
	if (name == "window") return WidgetType::Window;
	if (name == "layout") return WidgetType::Layout;
	if (name == "tooltip") return WidgetType::Tooltip;
	if (name == "button") return WidgetType::Button;
	if (name == "buttonGroup") return WidgetType::ButtonGroup;
	if (name == "imageButton") return WidgetType::ImageButton;
	if (name == "textInput") return WidgetType::TextInput;
	if (name == "slider") return WidgetType::Slider;
	if (name == "progress") return WidgetType::Progress;
	if (name == "image") return WidgetType::Image;
	if (name == "check") return WidgetType::Check;
	if (name == "radio") return WidgetType::Radio;
	if (name == "label") return WidgetType::Label;
	if (name == "expandable") return WidgetType::Expandable;
	if (name == "treeNode") return WidgetType::TreeNode;
	if (name == "popup") return WidgetType::Popup;
	if (name == "dropdown") return WidgetType::Dropdown;
	if (name == "list") return WidgetType::List;
	if (name == "line") return WidgetType::Line;
	if (name == "space") return WidgetType::Space;
	if (name == "scrollView") return WidgetType::ScrollView;
	if (name == "menuBar") return WidgetType::MenuBar;
	if (name == "menu") return WidgetType::Menu;
	if (name == "tabGroup") return WidgetType::TabGroup;
	if (name == "tab") return WidgetType::Tab;
	if (name == "viewport") return WidgetType::Viewport;
	if (name == "messageBox") return WidgetType::MsgBox;
	if (name == "selectable") return WidgetType::Selectable;
	if (name == "box") return WidgetType::Box;
	if (name == "comboSlider") return WidgetType::ComboSlider;
	if (name == "circularSlider") return WidgetType::CircularSlider;
	if (name == "colorPicker") return WidgetType::ColorPicker;
	if (name == "table") return WidgetType::Table;
	if (name == "multilineTextInput") return WidgetType::MultilineTextInput;
	if (name == "link") return WidgetType::Link;
	if (name == "flowgraph") return WidgetType::FlowGraph;
	if (name == "plot") return WidgetType::Plot;
	if (name == "plot3d") return WidgetType::Plot3D;
	if (name == "spinner") return WidgetType::Spinner;
	if (name == "perfProfiler") return WidgetType::PerfProfiler;
	if (name == "toggle") return WidgetType::Toggle;
	if (name == "animationEditor") return WidgetType::AnimationEditor;
	if (name == "sequencer") return WidgetType::Sequencer;
	if (name == "markdown") return WidgetType::Markdown;

	return WidgetType::None;
}

static WidgetElementId getWidgetElementFromName(std::string name)
{
	if (name == "windowBody") return WidgetElementId::WindowBody;
	if (name == "buttonBody") return WidgetElementId::ButtonBody;
	if (name == "buttonGroupLeftBody") return WidgetElementId::ButtonGroupLeftBody;
	if (name == "buttonGroupMiddleBody") return WidgetElementId::ButtonGroupMiddleBody;
	if (name == "buttonGroupRightBody") return WidgetElementId::ButtonGroupRightBody;
	if (name == "imageButtonBody") return WidgetElementId::ImageButtonBody;
	if (name == "imageButtonDropDownArrow") return WidgetElementId::ImageButtonDropDownArrow;
	if (name == "checkBody") return WidgetElementId::CheckBody;
	if (name == "checkMark") return WidgetElementId::CheckMark;
	if (name == "checkMarkIndeterminate") return WidgetElementId::CheckMarkIndeterminate;
	if (name == "radioBody") return WidgetElementId::RadioBody;
	if (name == "radioMark") return WidgetElementId::RadioMark;
	if (name == "lineBody") return WidgetElementId::LineBody;
	if (name == "labelBody") return WidgetElementId::LabelBody;
	if (name == "expandableBody") return WidgetElementId::ExpandableBody;
	if (name == "expandableCollapsedArrow") return WidgetElementId::ExpandableCollapsedArrow;
	if (name == "expandableExpandedArrow") return WidgetElementId::ExpandableExpandedArrow;
	if (name == "treeNodeBody") return WidgetElementId::TreeNodeBody;
	if (name == "treeNodeCollapsedArrow") return WidgetElementId::TreeNodeCollapsedArrow;
	if (name == "treeNodeExpandedArrow") return WidgetElementId::TreeNodeExpandedArrow;
	if (name == "textInputBody") return WidgetElementId::TextInputBody;
	if (name == "textInputCaret") return WidgetElementId::TextInputCaret;
	if (name == "textInputSelection") return WidgetElementId::TextInputSelection;
	if (name == "textInputSelectedText") return WidgetElementId::TextInputSelectedText;
	if (name == "textInputDefaultText") return WidgetElementId::TextInputDefaultText;
	if (name == "textInputFilterClearImage") return WidgetElementId::TextInputFilterClearImage;
	if (name == "sliderBody") return WidgetElementId::SliderBody;
	if (name == "sliderBodyFilled") return WidgetElementId::SliderBodyFilled;
	if (name == "sliderKnob") return WidgetElementId::SliderKnob;
	if (name == "progressBack") return WidgetElementId::ProgressBack;
	if (name == "progressFill") return WidgetElementId::ProgressFill;
	if (name == "tooltipBody") return WidgetElementId::TooltipBody;
	if (name == "popupBody") return WidgetElementId::PopupBody;
	if (name == "popupBehind") return WidgetElementId::PopupBehind;
	if (name == "dropdownBody") return WidgetElementId::DropdownBody;
	if (name == "dropdownArrowBox") return WidgetElementId::DropdownArrowBox;
	if (name == "dropdownArrow") return WidgetElementId::DropdownArrow;
	if (name == "dropdownListBody") return WidgetElementId::DropdownListBody;
	if (name == "scrollViewBody") return WidgetElementId::ScrollViewBody;
	if (name == "scrollViewScrollBarV") return WidgetElementId::ScrollViewScrollBarV;
	if (name == "scrollViewScrollThumbV") return WidgetElementId::ScrollViewScrollThumbV;
	if (name == "scrollViewScrollBarH") return WidgetElementId::ScrollViewScrollBarH;
	if (name == "scrollViewScrollThumbH") return WidgetElementId::ScrollViewScrollThumbH;
	if (name == "tabGroupBody") return WidgetElementId::TabGroupBody;
	if (name == "tabBodyActive") return WidgetElementId::TabBodyActive;
	if (name == "tabBodyInactive") return WidgetElementId::TabBodyInactive;
	if (name == "windowHorizontalSplitter") return WidgetElementId::WindowHorizontalSplitter;
	if (name == "windowVerticalSplitter") return WidgetElementId::WindowVerticalSplitter;
	if (name == "windowDockGuideAsTab") return WidgetElementId::WindowDockGuideAsTab;
	if (name == "windowDockGuideVerticalSplit") return WidgetElementId::WindowDockGuideVerticalSplit;
	if (name == "windowDockGuideHorizontalSplit") return WidgetElementId::WindowDockGuideHorizontalSplit;
	if (name == "menuBarBody") return WidgetElementId::MenuBarBody;
	if (name == "menuBarItem") return WidgetElementId::MenuBarItem;
	if (name == "menuBody") return WidgetElementId::MenuBody;
	if (name == "menuItemSeparator") return WidgetElementId::MenuItemSeparator;
	if (name == "menuItemBody") return WidgetElementId::MenuItemBody;
	if (name == "menuItemShortcut") return WidgetElementId::MenuItemShortcut;
	if (name == "menuItemCheckMark") return WidgetElementId::MenuItemCheckMark;
	if (name == "menuItemNoCheckMark") return WidgetElementId::MenuItemNoCheckMark;
	if (name == "subMenuItemArrow") return WidgetElementId::SubMenuItemArrow;
	if (name == "errorImage") return WidgetElementId::MessageBoxImageError;
	if (name == "infoImage") return WidgetElementId::MessageBoxImageInfo;
	if (name == "questionImage") return WidgetElementId::MessageBoxImageQuestion;
	if (name == "warningImage") return WidgetElementId::MessageBoxImageWarning;
	if (name == "selectableBody") return WidgetElementId::SelectableBody;
	if (name == "boxBody") return WidgetElementId::BoxBody;
	if (name == "comboSliderLeftButton") return WidgetElementId::ComboSliderLeftButton;
	if (name == "comboSliderMiddleButton") return WidgetElementId::ComboSliderMiddleButton;
	if (name == "comboSliderRightButton") return WidgetElementId::ComboSliderRightButton;
	if (name == "comboSliderLeftArrow") return WidgetElementId::ComboSliderLeftArrow;
	if (name == "comboSliderRightArrow") return WidgetElementId::ComboSliderRightArrow;
	if (name == "comboSliderRangeBar") return WidgetElementId::ComboSliderRangeBar;
	if (name == "circularSliderBody") return WidgetElementId::CircularSliderBody;
	if (name == "circularSliderMark") return WidgetElementId::CircularSliderMark;
	if (name == "circularSliderValueDot") return WidgetElementId::CircularSliderValueDot;
	if (name == "colorPickerCheckers") return WidgetElementId::ColorPickerCheckers;
	if (name == "colorPickerBody") return WidgetElementId::ColorPickerBody;
	if (name == "colorPickerButtonBody") return WidgetElementId::ColorPickerButtonBody;
	if (name == "tableBody") return WidgetElementId::TableBody;
	if (name == "tableHeaderBody") return WidgetElementId::TableHeaderBody;
	if (name == "tableHeaderBodyLeft") return WidgetElementId::TableHeaderBodyLeft;
	if (name == "tableHeaderBodyRight") return WidgetElementId::TableHeaderBodyRight;
	if (name == "multilineTextInputBody") return WidgetElementId::MultilineTextInputBody;
	if (name == "multilineTextInputLineNumbers") return WidgetElementId::MultilineTextInputLineNumbers;
	if (name == "multilineTextInputCurrentLineHighlight") return WidgetElementId::MultilineTextInputCurrentLineHighlight;
	if (name == "multilineTextInputWordWrap") return WidgetElementId::MultilineTextInputWordWrap;
	if (name == "linkBody") return WidgetElementId::LinkBody;
	if (name == "flowGraphBody") return WidgetElementId::FlowGraphBody;
	if (name == "flowGraphNodeBody") return WidgetElementId::FlowGraphNodeBody;
	if (name == "flowGraphNodeHeader") return WidgetElementId::FlowGraphNodeHeader;
	if (name == "flowGraphInputSlot") return WidgetElementId::FlowGraphInputSlot;
	if (name == "flowGraphOutputSlot") return WidgetElementId::FlowGraphOutputSlot;
	if (name == "plotBody") return WidgetElementId::PlotBody;
	if (name == "plot3DBody") return WidgetElementId::Plot3DBody;
	if (name == "spinnerBody") return WidgetElementId::SpinnerBody;
	if (name == "spinnerTrack") return WidgetElementId::SpinnerTrack;
	if (name == "perfProfilerBody") return WidgetElementId::PerfProfilerBody;
	if (name == "toggleBody") return WidgetElementId::ToggleBody;
	if (name == "toggleKnob") return WidgetElementId::ToggleKnob;
	if (name == "animationEditorBody") return WidgetElementId::AnimationEditorBody;
	if (name == "sequencerBody") return WidgetElementId::SequencerBody;
	if (name == "markdownBody") return WidgetElementId::MarkdownBody;

	return WidgetElementId::Custom;
}

static std::string getPath(const std::string& fname)
{
	return std::filesystem::path(fname).parent_path().string();
}

static void setErrorText(char* errorTextBuffer, size_t errorTextBufferSize, const std::string& errorText)
{
	if (!errorTextBuffer || errorTextBufferSize == 0)
	{
		return;
	}

	size_t size = std::min(errorTextBufferSize - 1, errorText.size());
	memcpy(errorTextBuffer, errorText.c_str(), size);
	errorTextBuffer[size] = 0;
}

static i32 readThemeIntMember(const Json::Value& object, const char* key, i32 fallback, i32 maxValue = 100000)
{
	if (!object.isObject() || !key || !object.isMember(key) || !object[key].isInt())
		return fallback;

	i32 value = object[key].asInt();

	if (value < 0 || value > maxValue)
		return fallback;

	return value;
}

static HImage getFallbackImage(HTheme theme)
{
	return themeGetImage(theme, "__WHITEIMAGE__");
}

static WidgetElementInfo getElementInfoFromState(
	HTheme theme,
	const std::string& themePath,
	Json::Value state,
	const WidgetElementInfo& fallback,
	i32 width,
	i32 height)
{
	WidgetElementInfo elemInfo = fallback;

	if (!state.isObject())
	{
		if (!elemInfo.image)
		{
			elemInfo.image = getFallbackImage(theme);
		}

		return elemInfo;
	}

	if (state.isMember("image") && state["image"].isString())
	{
		auto imageName = state["image"].asString();
		auto imageFilename = themePath + imageName + ".png";
		HImage image = themeGetImage(theme, imageFilename.c_str());

		if (!image && !imageName.empty())
		{
			image = loadThemeImage(theme, imageFilename.c_str());
		}

		elemInfo.image = image;
	}

	if (!elemInfo.image)
	{
		elemInfo.image = getFallbackImage(theme);
	}

	elemInfo.border = (u32)readThemeIntMember(state, "border", (i32)elemInfo.border, 1000);

	if (state.isMember("color") && state["color"].isString())
		elemInfo.color = colorFromText(state["color"].asString().c_str());

	if (state.isMember("textColor") && state["textColor"].isString())
		elemInfo.textColor = colorFromText(state["textColor"].asString().c_str());

	if (state.isMember("font") && state["font"].isString())
		elemInfo.font = themeFontGetFromTheme(theme, state["font"].asString().c_str());

	elemInfo.width = readThemeIntMember(state, "width", (i32)elemInfo.width);
	elemInfo.height = readThemeIntMember(state, "height", (i32)elemInfo.height);

	// parse textShadow object if present
	if (state.isMember("textShadow") && state["textShadow"].isObject())
	{
		auto& ts = state["textShadow"];
		elemInfo.textShadow.enabled = true;
		
		if (ts.isMember("color") && ts["color"].isString())
			elemInfo.textShadow.color = colorFromText(ts["color"].asString().c_str());
		
		if (ts.isMember("offsetX") && ts["offsetX"].isNumeric())
		{
			f32 offsetX = ts["offsetX"].asFloat();

			if (std::isfinite(offsetX))
				elemInfo.textShadow.offsetX = offsetX;
		}

		if (ts.isMember("offsetY") && ts["offsetY"].isNumeric())
		{
			f32 offsetY = ts["offsetY"].asFloat();

			if (std::isfinite(offsetY))
				elemInfo.textShadow.offsetY = offsetY;
		}
	}

	return elemInfo;
}

static void setThemeElementInfo(
	HTheme theme,
	const char* styleName,
	WidgetElementId elemId,
	WidgetStateType widgetStateType,
	const WidgetElementInfo& elemInfo)
{
	themeSetWidgetElement(theme, elemId, widgetStateType, elemInfo, styleName);
}

static void setUserElementInfo(
	HTheme theme,
	const char* styleName,
	const std::string& elemName,
	WidgetStateType widgetStateType,
	const WidgetElementInfo& elemInfo)
{
	themeSetUserWidgetElement(theme, elemName.c_str(), widgetStateType, elemInfo, styleName);
}

static WidgetStateType widgetStateFromText(const std::string& stateName)
{
	if (stateName == "normal")
		return WidgetStateType::Normal;
	else if (stateName == "focused")
		return WidgetStateType::Focused;
	else if (stateName == "pressed")
		return WidgetStateType::Pressed;
	else if (stateName == "hovered")
		return  WidgetStateType::Hovered;
	else if (stateName == "disabled")
		return  WidgetStateType::Disabled;

	return WidgetStateType::Unknown;
}

HTheme loadThemeFromJson(const char* filename, char* errorTextBuffer, size_t errorTextBufferSize)
{
	if (!filename)
	{
		setErrorText(errorTextBuffer, errorTextBufferSize, "Filename is null");
		return 0;
	}

	HTheme theme = themeCreate(contextGetSettings().defaultAtlasSize);

	// initialize all elements with white image
	HImage whiteImage = getFallbackImage(theme);
	WidgetElementInfo defInfo;
	defInfo.image = whiteImage;
	defInfo.color = Color::white;
	defInfo.textColor = Color::white;
	defInfo.border = 0;
	defInfo.width = 0;
	defInfo.height = 0;
	defInfo.font = 0;

	for (u32 i = 0; i < (u32)WidgetElementId::Count; i++)
	{
		for (u32 j = 0; j < (u32)WidgetStateType::Count; j++)
		{
			themeSetWidgetElement(theme, (WidgetElementId)i, (WidgetStateType)j, defInfo, "default");
		}
	}

	Json::Reader reader;
	Json::Value root;
	auto json = readTextFile(filename);
	bool ok = false;

	try
	{
		ok = reader.parse(json, root);
	}
	catch (const Json::Exception&)
	{
		ok = false;
	}
	std::string themeDir = getPath(filename);
	std::string themePath = themeDir.empty() ? std::string() : themeDir + "/";

	if (!ok || json.empty())
	{
		setErrorText(errorTextBuffer, errorTextBufferSize, reader.getFormattedErrorMessages().c_str());
		// delete the empty theme created before
		themeDestroy(theme);
		return 0;
	}

	if (!root.isObject())
	{
		setErrorText(errorTextBuffer, errorTextBufferSize, "Theme JSON root must be an object.");
		themeDestroy(theme);
		return 0;
	}

	Json::Value fonts = root.get("fonts", Json::Value());
	if (fonts.isObject())
	{
		auto fontNames = fonts.getMemberNames();

		for (size_t i = 0; i < fontNames.size(); i++)
		{
			auto& name = fontNames[i];
			auto fnt = fonts.get(name.c_str(), Json::Value());

			if (!fnt.isObject())
				continue;

			if (!fnt.isMember("file") || !fnt["file"].isString()
				|| !fnt.isMember("size") || !fnt["size"].isUInt())
				continue;

			std::string fontFilename = fnt["file"].asString();
			u32 fontSize = fnt["size"].asUInt();

			if (fontFilename.empty() || fontSize == 0)
				continue;

			if (std::filesystem::path(fontFilename).is_relative())
			{
				fontFilename = themePath + fontFilename;
			}

			themeFontCreate(theme, name.c_str(), fontFilename.c_str(), fontSize);
		}
	}

	Json::Value settings = root.get("settings", Json::Value());
	if (settings.isObject())
	{
		auto settingNames = settings.getMemberNames();

		for (size_t i = 0; i < settingNames.size(); i++)
		{
			auto& name = settingNames[i];
			auto val = settings.get(name.c_str(), Json::Value());

			if (val.isString())
				themeSetUserSetting(theme, name.c_str(), val.asCString());
		}
	}

	Json::Value widgets = root.get("widgets", Json::Value());
	if (!widgets.isObject())
	{
		setErrorText(errorTextBuffer, errorTextBufferSize, "Theme JSON must contain a widgets object.");
		themeDestroy(theme);
		return 0;
	}

	auto widgetNames = widgets.getMemberNames();

	for (size_t i = 0; i < widgetNames.size(); i++)
	{
		auto& widgetName = widgetNames[i];
		auto widget = widgets.get(widgetName.c_str(), Json::Value());

		if (!widget.isObject())
			continue;

		WidgetType widgetType = getWidgetTypeFromName(widgetName);
		auto styles = widget.get("styles", Json::Value());

		auto readElements = [theme, themePath](const std::string& styleName, Json::Value& parentElem)
		{
			if (!parentElem.isObject())
				return;

			auto elementNames = parentElem.getMemberNames();
			// read all widget elements
			for (size_t l = 0; l < elementNames.size(); l++)
			{
				auto elemType = getWidgetElementFromName(elementNames[l]);
				auto elem = parentElem.get(elementNames[l], Json::Value());

				if (!elem.isObject())
					continue;

				auto width = readThemeIntMember(elem, "width", 0);
				auto height = readThemeIntMember(elem, "height", 0);
				auto elemStates = elem.getMemberNames();
				WidgetElementInfo defaultInfo;
				defaultInfo.color = Color::white;
				defaultInfo.textColor = Color::white;
				defaultInfo.width = width;
				defaultInfo.height = height;
				auto normalInfo = getElementInfoFromState(
					theme,
					themePath,
					elem.get("normal", Json::Value()),
					defaultInfo,
					width,
					height);
				bool stateSet[(u32)WidgetStateType::Unknown] = {};

				setThemeElementInfo(theme, styleName.c_str(), elemType, WidgetStateType::Normal, normalInfo);
				stateSet[(u32)WidgetStateType::Normal] = true;

				for (size_t m = 0; m < elemStates.size(); m++)
				{
					auto& stateName = elemStates[m];
					auto elemState = elem.get(stateName, Json::Value());
					auto widgetStateType = widgetStateFromText(stateName);

					if (widgetStateType != WidgetStateType::Unknown)
					{
						auto stateInfo = getElementInfoFromState(
							theme,
							themePath,
							elemState,
							normalInfo,
							width,
							height);
						setThemeElementInfo(theme, styleName.c_str(), elemType, widgetStateType, stateInfo);
						stateSet[(u32)widgetStateType] = true;
					}
					else
					{
						if (elemState.isString())
							themeSetWidgetElementParameter(theme, elemType, styleName.c_str(), stateName.c_str(), elemState.asString().c_str());
					}
				}

				for (u32 stateIndex = 0; stateIndex < (u32)WidgetStateType::Unknown; stateIndex++)
				{
					if (!stateSet[stateIndex])
					{
						setThemeElementInfo(theme, styleName.c_str(), elemType, (WidgetStateType)stateIndex, normalInfo);
					}
				}
			}
		};

		auto readUserElements = [theme, themePath](const std::string& styleName, Json::Value& parentElem)
		{
			if (!parentElem.isObject())
				return;

			auto elementNames = parentElem.getMemberNames();

			// read all widget elements
			for (size_t l = 0; l < elementNames.size(); l++)
			{
				auto& elementName = elementNames[l];
				auto elem = parentElem.get(elementName, Json::Value());

				if (!elem.isObject())
					continue;

				auto width = readThemeIntMember(elem, "width", 0);
				auto height = readThemeIntMember(elem, "height", 0);
				auto elemStates = elem.getMemberNames();
				WidgetElementInfo defaultInfo;
				defaultInfo.color = Color::white;
				defaultInfo.textColor = Color::white;
				defaultInfo.width = width;
				defaultInfo.height = height;
				auto normalInfo = getElementInfoFromState(
					theme,
					themePath,
					elem.get("normal", Json::Value()),
					defaultInfo,
					width,
					height);
				bool stateSet[(u32)WidgetStateType::Unknown] = {};

				setUserElementInfo(theme, styleName.c_str(), elementName, WidgetStateType::Normal, normalInfo);
				stateSet[(u32)WidgetStateType::Normal] = true;

				for (size_t m = 0; m < elemStates.size(); m++)
				{
					auto& stateName = elemStates[m];
					auto elemState = elem.get(stateName, Json::Value());
					auto widgetStateType = widgetStateFromText(stateName);

					if (widgetStateType != WidgetStateType::Unknown)
					{
						auto stateInfo = getElementInfoFromState(
							theme,
							themePath,
							elemState,
							normalInfo,
							width,
							height);
						setUserElementInfo(theme, styleName.c_str(), elementName, widgetStateType, stateInfo);
						stateSet[(u32)widgetStateType] = true;
					}
					else
					{
						if (elemState.isString())
							themeSetUserWidgetElementParameter(theme, elementName.c_str(), styleName.c_str(), stateName.c_str(), elemState.asString().c_str());
					}
				}

				for (u32 stateIndex = 0; stateIndex < (u32)WidgetStateType::Unknown; stateIndex++)
				{
					if (!stateSet[stateIndex])
					{
						setUserElementInfo(theme, styleName.c_str(), elementName, (WidgetStateType)stateIndex, normalInfo);
					}
				}
			}
		};

		if (styles.isObject())
		{
			auto styleNames = styles.getMemberNames();

			// read all styles
			for (size_t k = 0; k < styleNames.size(); k++)
			{
				auto& styleName = styleNames[k];
				auto styleElem = styles.get(styleName, Json::Value());

				if (widgetType != WidgetType::None)
				{
					readElements(styleName, styleElem);
				}
				else
				{
					readUserElements(styleName, styleElem);
				}
			}
		}
		else
		{
			if (widgetType != WidgetType::None)
				readElements("default", widget);
			else
				readUserElements("default", widget);
		}
	}

	// register the overlay toolbar helper images (9-cell rounded background and
	// grip handle) under the ids the toolbar queries, like the builtin theme does
	auto themeImagesFolder = std::filesystem::path(filename).stem().stem().string() + "/";

	struct ToolbarImage
	{
		const char* id;
		const char* filename;
	};

	ToolbarImage toolbarImages[] = {
		{ "flat/round_rect", "round_rect.png" },
		{ "flat/grip", "grip.png" },
	};

	for (auto& toolbarImage : toolbarImages)
	{
		ImageData imageData;

		if (loadPngImage((themePath + themeImagesFolder + toolbarImage.filename).c_str(), imageData) && imageData.pixels)
		{
			themeAddImage(theme, toolbarImage.id, imageData);
			deleteImageData(imageData);
		}
	}

	return theme;
}

HImage loadThemeImage(HTheme theme, const char* pngFilename)
{
	ImageData img;
	bool ret = loadPngImage(pngFilename, img);
	HImage image = 0;

	if (ret && img.pixels)
	{
		image = themeAddImage(theme, pngFilename, img);
		deleteImageData(img);
	}

	return image;
}


}
