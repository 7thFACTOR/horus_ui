#include "horus.h"
#include "theme.h"
#include "builtin_font_data.h"
#include "builtin_image_data.h"
#include "util.h"
#include <cmath>
#include <math.h>

namespace hui {

#define HUI_DEFAULT_STYLE(elId) theme->getElement(WidgetElementId::elId).styles["default"]

static void drawPixel(Image* img, int x, int y, Rgba32 col)
{
	if (x >= 0 && x < (int)img->width && y >= 0 && y < (int)img->height)
	{
		img->pixels[y * img->width + x] = col;
	}
}

// Alpha blend pixel
static void blendPixel(Image* img, int x, int y, Color col)
{
	if (x >= 0 && x < (int)img->width && y >= 0 && y < (int)img->height)
	{
		Rgba32 dst = img->pixels[y * img->width + x];
		Color dstCol = Color::fromU8(dst & 0xFF, (dst >> 8) & 0xFF, (dst >> 16) & 0xFF, (dst >> 24) & 0xFF);
		
		f32 outA = col.a + dstCol.a * (1.0f - col.a);
		if (outA > 0.0001f)
		{
			f32 outR = (col.r * col.a + dstCol.r * dstCol.a * (1.0f - col.a)) / outA;
			f32 outG = (col.g * col.a + dstCol.g * dstCol.a * (1.0f - col.a)) / outA;
			f32 outB = (col.b * col.a + dstCol.b * dstCol.a * (1.0f - col.a)) / outA;
			Color out(outR, outG, outB, outA);
			img->pixels[y * img->width + x] = out.getRgba();
		}
	}
}

static void drawAALine(Image* img, f32 x0, f32 y0, f32 x1, f32 y1, f32 thickness, Color color)
{
	// Simple distance-based anti-aliased line rendering
	int xmin = std::max(0, (int)std::floor(std::min(x0, x1) - thickness - 1));
	int xmax = std::min((int)img->width - 1, (int)std::ceil(std::max(x0, x1) + thickness + 1));
	int ymin = std::max(0, (int)std::floor(std::min(y0, y1) - thickness - 1));
	int ymax = std::min((int)img->height - 1, (int)std::ceil(std::max(y0, y1) + thickness + 1));

	f32 dx = x1 - x0;
	f32 dy = y1 - y0;
	f32 lenSq = dx * dx + dy * dy;
	
	for (int y = ymin; y <= ymax; y++)
	{
		for (int x = xmin; x <= xmax; x++)
		{
			f32 px = x + 0.5f;
			f32 py = y + 0.5f;
			
			f32 t = 0.0f;
			if (lenSq > 0.00001f)
				t = std::max(0.0f, std::min(1.0f, ((px - x0) * dx + (py - y0) * dy) / lenSq));
				
			f32 projX = x0 + t * dx;
			f32 projY = y0 + t * dy;
			
			f32 dist = std::sqrt((px - projX) * (px - projX) + (py - projY) * (py - projY));
			f32 distToEdge = dist - thickness / 2.0f;
			
			f32 alpha = 1.0f - std::max(0.0f, std::min(1.0f, distToEdge + 0.5f));
			if (alpha > 0)
			{
				Color c = color;
				c.a *= alpha;
				blendPixel(img, x, y, c);
			}
		}
	}
}

static void drawAADashedLine(Image* img, f32 x0, f32 y0, f32 x1, f32 y1, f32 thickness, f32 dashLength, f32 gapLength, Color color)
{
	f32 dx = x1 - x0;
	f32 dy = y1 - y0;
	f32 len = std::sqrt(dx * dx + dy * dy);

	if (len <= 0.0f)
		return;

	f32 ux = dx / len;
	f32 uy = dy / len;
	f32 step = dashLength + gapLength;

	for (f32 t = 0.0f; t < len; t += step)
	{
		f32 dashEnd = std::min(t + dashLength, len);
		drawAALine(img, x0 + ux * t, y0 + uy * t, x0 + ux * dashEnd, y0 + uy * dashEnd, thickness, color);
	}
}

static void drawAACircle(Image* img, f32 cx, f32 cy, f32 r, f32 thickness, bool fill, Color color)
{
	int xmin = std::max(0, (int)std::floor(cx - r - thickness - 1));
	int xmax = std::min((int)img->width - 1, (int)std::ceil(cx + r + thickness + 1));
	int ymin = std::max(0, (int)std::floor(cy - r - thickness - 1));
	int ymax = std::min((int)img->height - 1, (int)std::ceil(cy + r + thickness + 1));
	
	for (int y = ymin; y <= ymax; y++)
	{
		for (int x = xmin; x <= xmax; x++)
		{
			f32 px = x + 0.5f;
			f32 py = y + 0.5f;
			f32 dist = std::sqrt((px - cx) * (px - cx) + (py - cy) * (py - cy));
			f32 alpha = 0.0f;
			
			if (fill)
			{
				alpha = 1.0f - std::max(0.0f, std::min(1.0f, dist - r + 0.5f));
			}
			else
			{
				f32 distToEdge = std::abs(dist - r) - thickness / 2.0f;
				alpha = 1.0f - std::max(0.0f, std::min(1.0f, distToEdge + 0.5f));
			}
			
			if (alpha > 0)
			{
				Color c = color;
				c.a *= alpha;
				blendPixel(img, x, y, c);
			}
		}
	}
}

static void drawAARoundRectOutline(Image* img, f32 radius, f32 thickness, Color color)
{
	f32 hx = img->width * 0.5f;
	f32 hy = img->height * 0.5f;

	for (int y = 0; y < (int)img->height; y++)
	{
		for (int x = 0; x < (int)img->width; x++)
		{
			f32 px = std::abs(x + 0.5f - hx);
			f32 py = std::abs(y + 0.5f - hy);
			f32 qx = px - (hx - radius);
			f32 qy = py - (hy - radius);
			f32 ox = std::max(qx, 0.0f);
			f32 oy = std::max(qy, 0.0f);
			f32 d = std::sqrt(ox * ox + oy * oy) + std::min(std::max(qx, qy), 0.0f) - radius;
			f32 distToEdge = std::abs(d) - thickness * 0.5f;
			f32 alpha = 1.0f - std::max(0.0f, std::min(1.0f, distToEdge + 0.5f));

			if (alpha > 0)
			{
				Color c = color;
				c.a *= alpha;
				blendPixel(img, x, y, c);
			}
		}
	}
}

static void drawAARoundRect(Image* img, f32 radius, Color color)
{
	// signed distance of a rounded box (Inigo Quilez), anti-aliased fill
	f32 hx = img->width * 0.5f;
	f32 hy = img->height * 0.5f;

	for (int y = 0; y < (int)img->height; y++)
	{
		for (int x = 0; x < (int)img->width; x++)
		{
			f32 px = std::abs(x + 0.5f - hx);
			f32 py = std::abs(y + 0.5f - hy);
			f32 qx = px - (hx - radius);
			f32 qy = py - (hy - radius);
			f32 ox = std::max(qx, 0.0f);
			f32 oy = std::max(qy, 0.0f);
			f32 d = std::sqrt(ox * ox + oy * oy) + std::min(std::max(qx, qy), 0.0f) - radius;
			f32 alpha = 1.0f - std::max(0.0f, std::min(1.0f, d + 0.5f));

			if (alpha > 0)
			{
				Color c = color;
				c.a *= alpha;
				blendPixel(img, x, y, c);
			}
		}
	}
}

static Image* createProceduralImage(Theme* theme, const char* name, u32 width, u32 height)
{
	Image* img = new Image();
	img->id = hashString(name);
	img->width = width;
	img->height = height;
	img->pixels.resize(width * height, 0); // Transparent black
	theme->images[img->id] = img;
	return img;
}

static Image* createImageFromPixels(Theme* theme, const char* name, const u32* pixels, u32 width, u32 height)
{
	Image* img = new Image();
	img->id = hashString(name);
	img->width = width;
	img->height = height;
	img->pixels.assign(pixels, pixels + width * height);
	theme->images[img->id] = img;
	return img;
}

static void addUserElementImage(Theme* theme, const char* name, Image* img, f32 width = 0, f32 height = 0)
{
	ThemeElement* elem = new ThemeElement();
	auto& style = elem->styles["default"];

	for (u32 j = 0; j < (u32)WidgetStateType::Count; j++)
	{
		style.states[j].image = img;
		style.states[j].width = width;
		style.states[j].height = height;
	}

	elem->setDefaultStyle();
	theme->userElements[name] = elem;
}

HTheme createBuiltinTheme(u32 atlasTextureSize)
{
	Theme* theme = (Theme*)themeCreate(atlasTextureSize);

	Font* font = theme->createFontFromMemory("normal", roboto_regular_data, roboto_regular_data_size, 15);
	Font* fontBold = theme->createFontFromMemory("normal-bold", roboto_regular_data, roboto_regular_data_size, 15); // fallback to same font
	Font* fontLarge = theme->createFontFromMemory("large", roboto_regular_data, roboto_regular_data_size, 25);
	Font* fontTab = theme->createFontFromMemory("window-tab", roboto_regular_data, roboto_regular_data_size, 17);

	// Generate Procedural Images
	Image* imgRadioBody = createProceduralImage(theme, "flat/radio_body", 22, 22);
	drawAACircle(imgRadioBody, 11, 11, 7, 2, false, Color::white);

	Image* imgRadioMark = createProceduralImage(theme, "flat/radio_mark", 22, 22);
	drawAACircle(imgRadioMark, 11, 11, 4.5f, 0, true, Color::white);
	
	Image* imgCheckMark = createProceduralImage(theme, "flat/check_mark", 22, 22);
	drawAALine(imgCheckMark, 5, 12, 10, 16, 2.5f, Color::white);
	drawAALine(imgCheckMark, 10, 16, 17, 6, 2.5f, Color::white);

	Image* imgCheckMarkIndeterminate = createProceduralImage(theme, "flat/check_mark_indeterminate", 22, 22);
	drawAALine(imgCheckMarkIndeterminate, 6, 11, 16, 11, 3.0f, Color::white);

	// menu checkboxes use a small X mark, matching the shipped themes
	Image* imgMenuCheckMark = createProceduralImage(theme, "flat/menu_item_checkmark", 6, 6);
	drawAALine(imgMenuCheckMark, 1, 1, 4, 4, 1.25f, Color::white);
	drawAALine(imgMenuCheckMark, 4, 1, 1, 4, 1.25f, Color::white);
	
	// the filled dropdown arrow is an embedded image, white tinted by the element color
	Image* imgDropdownArrow = createImageFromPixels(theme, "flat/dropdown_arrow", dropdownArrowPixels, 20, 22);
	
	// the collapsed/expanded arrows are embedded images, white tinted by the element color
	Image* imgExpandableCollapsed = createImageFromPixels(theme, "flat/expandable_collapsed_arrow", expandableCollapsedArrowPixels, 9, 9);
	Image* imgExpandableExpanded = createImageFromPixels(theme, "flat/expandable_expanded_arrow", expandableExpandedArrowPixels, 9, 9);
	
	// the filled combo slider arrows are embedded images, white tinted by the element color
	Image* imgComboSliderLeftArrow = createImageFromPixels(theme, "flat/comboslider_left_arrow", combosliderLeftArrowPixels, 22, 20);
	Image* imgComboSliderRightArrow = createImageFromPixels(theme, "flat/comboslider_right_arrow", combosliderRightArrowPixels, 22, 20);

	Image* imgCircularSliderBody = createProceduralImage(theme, "flat/circularslider_body", 90, 90);
	drawAACircle(imgCircularSliderBody, 45, 45, 30, 4.0f, false, Color::white);

	Image* imgCircularSliderValueDot = createProceduralImage(theme, "flat/circularslider_value_dot", 20, 20);
	drawAACircle(imgCircularSliderValueDot, 10, 10, 5, 0, true, Color::white);

	Image* imgCircularSliderMark = createProceduralImage(theme, "flat/circularslider_mark", 20, 20);
	drawAALine(imgCircularSliderMark, 10, 2, 10, 8, 2.0f, Color::white);

	// the thin rail of the slider, tinted by the element color, kept 16px tall so the widget height stays unchanged
	Image* imgSliderRail = createProceduralImage(theme, "flat/slider", 3, 16);
	drawAALine(imgSliderRail, 0, 8, 3, 8, 4.0f, Color::white);

	Image* imgSliderKnob = createProceduralImage(theme, "flat/slider_knob", 16, 16);
	drawAACircle(imgSliderKnob, 8, 8, 5, 0, true, Color::white);

	// The checkers pattern for color picker, same 32px tile as the json themes
	Image* imgCheckers = createProceduralImage(theme, "flat/checkers", 32, 32);
	for (int y = 0; y < 32; y++)
		for (int x = 0; x < 32; x++)
			drawPixel(imgCheckers, x, y, (((x / 16) + (y / 16)) % 2 == 0) ? Color::fromU8(200, 200, 200).getRgba() : Color::white.getRgba());

	// white rounded rectangle, tinted by the widget color, stretched as a 9-cell image
	Image* imgRoundRect = createProceduralImage(theme, "flat/round_rect", 16, 16);
	drawAARoundRect(imgRoundRect, 4.0f, Color::white);

	// square 2px frame for the color picker swatch button
	Image* imgColorButton = createProceduralImage(theme, "flat/color_button", 32, 32);
	drawAARoundRectOutline(imgColorButton, 0.0f, 2.0f, Color::black);

	// 1px white image used for lines and separators
	Image* imgPixel = createProceduralImage(theme, "flat/pixel", 1, 1);
	drawPixel(imgPixel, 0, 0, Color::white.getRgba());

	// docking location overlay boxes, tinted per state; the split variants get a
	// dashed line through the middle so they match the shipped themes
	Color dockGuideFill = Color::fromU8(150, 150, 150);

	Image* imgDockGuideVerticalSplit = createProceduralImage(theme, "flat/window_dock_guide_vertical_split", 64, 64);
	drawAARoundRect(imgDockGuideVerticalSplit, 10.0f, dockGuideFill);
	drawAADashedLine(imgDockGuideVerticalSplit, 32, 10, 32, 54, 2.0f, 5.0f, 4.0f, Color::white);

	Image* imgDockGuideHorizontalSplit = createProceduralImage(theme, "flat/window_dock_guide_horizontal_split", 64, 64);
	drawAARoundRect(imgDockGuideHorizontalSplit, 10.0f, dockGuideFill);
	drawAADashedLine(imgDockGuideHorizontalSplit, 10, 32, 54, 32, 2.0f, 5.0f, 4.0f, Color::white);

	Image* imgDockGuideAsTab = createProceduralImage(theme, "flat/window_dock_guide_as_tab", 64, 64);
	drawAARoundRect(imgDockGuideAsTab, 10.0f, dockGuideFill);

	// the white grip dots of the overlay toolbar handle, tinted by the element color
	Image* imgGrip = createProceduralImage(theme, "flat/grip", 16, 16);
	drawAACircle(imgGrip, 4, 5, 2, 0, true, Color::white);
	drawAACircle(imgGrip, 8, 5, 2, 0, true, Color::white);
	drawAACircle(imgGrip, 12, 5, 2, 0, true, Color::white);
	drawAACircle(imgGrip, 4, 11, 2, 0, true, Color::white);
	drawAACircle(imgGrip, 8, 11, 2, 0, true, Color::white);
	drawAACircle(imgGrip, 12, 11, 2, 0, true, Color::white);

	// the axis icons of the vector editor, embedded so the builtin theme matches the json themes
	Image* imgXAxis = createImageFromPixels(theme, "flat/xaxis", xaxisPixels, 11, 22);
	Image* imgYAxis = createImageFromPixels(theme, "flat/yaxis", yaxisPixels, 11, 22);
	Image* imgZAxis = createImageFromPixels(theme, "flat/zaxis", zaxisPixels, 11, 22);
	Image* imgWAxis = createImageFromPixels(theme, "flat/waxis", waxisPixels, 11, 22);

	addUserElementImage(theme, "axisBoxXImage", imgXAxis);
	addUserElementImage(theme, "axisBoxYImage", imgYAxis);
	addUserElementImage(theme, "axisBoxZImage", imgZAxis);
	addUserElementImage(theme, "axisBoxWImage", imgWAxis);

	// the select/clear reference icons and the row height of the object reference editor
	Image* imgTarget = createImageFromPixels(theme, "flat/target", targetPixels, 14, 14);
	Image* imgClear = createImageFromPixels(theme, "flat/clear", clearPixels, 14, 14);

	addUserElementImage(theme, "objectRefEditorBody", theme->whiteImage, 0, 22);
	addUserElementImage(theme, "objectRefEditorTargetButton", imgTarget);
	addUserElementImage(theme, "objectRefEditorClearButton", imgClear);
	theme->userElements["objectRefEditorBody"]->styles["default"].states[(u32)WidgetStateType::Pressed].textColor = Color::cyan;

	// scene tree row colors used by the level editor
	addUserElementImage(theme, "sceneTreeRow", theme->whiteImage);
	theme->userElements["sceneTreeRow"]->styles["default"].cachedColorParameters["hoverColor"] = Color::fromU8(58, 58, 63);
	theme->userElements["sceneTreeRow"]->styles["default"].cachedColorParameters["selectedColor"] = Color::fromU8(235, 145, 55);
	
	// gray and orange color scheme
	Color cBodyNormal = Color::fromU8(44, 44, 48);
	Color cBodyHovered = Color::fromU8(58, 58, 63);
	Color cBodyPressed = Color::fromU8(36, 36, 40);
	Color cBodyFocused = Color::fromU8(58, 58, 63);
	Color cBodyDisabled = Color::fromU8(44, 44, 48, 128);

	Color cButtonNormal = Color::fromU8(58, 58, 63);
	Color cButtonHovered = Color::fromU8(72, 72, 78);
	Color cButtonPressed = Color::fromU8(44, 44, 49);
	Color cButtonFocused = Color::fromU8(66, 64, 60);
	
	Color cAccent = Color::fromU8(235, 145, 55);
	Color cAccentHovered = Color::fromU8(250, 165, 80);

	Color cText = Color::white;
	Color cTextDisabled = Color::fromU8(130, 130, 135);

	for (u32 i = 0; i < (u32)WidgetElementId::Count; i++)
	{
		WidgetElementId id = (WidgetElementId)i;
		ThemeElement& elem = theme->getElement(id);

		for (u32 j = 0; j < (u32)WidgetStateType::Count; j++)
		{
			WidgetStateType state = (WidgetStateType)j;
			ThemeElement::State& s = elem.styles["default"].states[j];

			s.image = theme->whiteImage;
			s.font = font;
			s.textColor = cText;
			s.color = cBodyNormal;

			if (state == WidgetStateType::Hovered) s.color = cBodyHovered;
			if (state == WidgetStateType::Pressed) s.color = cBodyPressed;
			if (state == WidgetStateType::Focused) s.color = cBodyFocused;
			if (state == WidgetStateType::Disabled) { s.color = cBodyDisabled; s.textColor = cTextDisabled; }
		}
	}

	auto setSize = [&](WidgetElementId id, f32 width, f32 height, u32 border = 0)
	{
		ThemeElement& elem = theme->getElement(id);
		auto& style = elem.styles["default"];
		for (u32 j = 0; j < (u32)WidgetStateType::Count; j++)
		{
			style.states[j].width = width;
			style.states[j].height = height;
			style.states[j].border = border;
		}
	};

	auto setElementColors = [&](WidgetElementId id, Color n, Color h, Color p, Color f, Color d)
	{
		auto& style = theme->getElement(id).styles["default"];
		style.states[(u32)WidgetStateType::Normal].color = n;
		style.states[(u32)WidgetStateType::Hovered].color = h;
		style.states[(u32)WidgetStateType::Pressed].color = p;
		style.states[(u32)WidgetStateType::Focused].color = f;
		style.states[(u32)WidgetStateType::Disabled].color = d;
	};

	auto setElementImage = [&](WidgetElementId id, Image* img)
	{
		auto& style = theme->getElement(id).styles["default"];
		for (u32 j = 0; j < (u32)WidgetStateType::Count; j++)
			style.states[j].image = img;
	};

	auto setElementFont = [&](WidgetElementId id, Font* f)
	{
		auto& style = theme->getElement(id).styles["default"];
		for (u32 j = 0; j < (u32)WidgetStateType::Count; j++)
			style.states[j].font = f;
	};

	// --- Buttons ---
	setSize(WidgetElementId::ButtonBody, 0, 22, 3);
	setElementColors(WidgetElementId::ButtonBody, cButtonNormal, cButtonHovered, cButtonPressed, cButtonFocused, Color::fromU8(58, 58, 63, 128));

	setSize(WidgetElementId::ButtonGroupLeftBody, 0, 22, 0);
	setElementColors(WidgetElementId::ButtonGroupLeftBody, cButtonNormal, cButtonHovered, cButtonPressed, cButtonFocused, Color::fromU8(58, 58, 63, 128));
	
	setSize(WidgetElementId::ButtonGroupMiddleBody, 0, 22, 0);
	setElementColors(WidgetElementId::ButtonGroupMiddleBody, cButtonNormal, cButtonHovered, cButtonPressed, cButtonFocused, Color::fromU8(58, 58, 63, 128));
	
	setSize(WidgetElementId::ButtonGroupRightBody, 0, 22, 0);
	setElementColors(WidgetElementId::ButtonGroupRightBody, cButtonNormal, cButtonHovered, cButtonPressed, cButtonFocused, Color::fromU8(58, 58, 63, 128));
	
	setSize(WidgetElementId::ImageButtonBody, 0, 22, 0);
	setElementColors(WidgetElementId::ImageButtonBody, cButtonNormal, cButtonHovered, cButtonPressed, cButtonFocused, Color::fromU8(58, 58, 63, 128));

	setSize(WidgetElementId::ImageButtonDropDownArrow, 20, 22, 0);
	setElementImage(WidgetElementId::ImageButtonDropDownArrow, imgDropdownArrow);
	setElementColors(WidgetElementId::ImageButtonDropDownArrow, Color::white, Color::white, Color::white, Color::white, Color::fromU8(105, 105, 112));

	// --- Inputs ---
	setSize(WidgetElementId::TextInputBody, 0, 22, 0);
	setElementColors(WidgetElementId::TextInputBody, Color::fromU8(38, 38, 42), Color::fromU8(48, 48, 54), Color::fromU8(48, 48, 54), Color::fromU8(42, 48, 56), Color::fromU8(38, 38, 42, 128));
	
	setSize(WidgetElementId::MultilineTextInputBody, 0, 0, 0);
	setElementColors(WidgetElementId::MultilineTextInputBody, Color::fromU8(34, 34, 38), Color::fromU8(34, 34, 38), Color::fromU8(34, 34, 38), Color::fromU8(42, 42, 48), Color::fromU8(34, 34, 38, 128));

	setSize(WidgetElementId::TextInputCaret, 2, 3, 0);
	setElementColors(WidgetElementId::TextInputCaret, cAccent, cAccent, cAccent, cAccent, cAccent);

	setSize(WidgetElementId::TextInputSelection, 0, 24, 0);
	setElementColors(WidgetElementId::TextInputSelection, Color::fromU8(235, 145, 55, 120), Color::fromU8(235, 145, 55, 120), Color::fromU8(235, 145, 55, 120), Color::fromU8(235, 145, 55, 120), Color::fromU8(235, 145, 55, 120));

	// --- Sliders ---
	setSize(WidgetElementId::SliderBody, 0, 16, 0);
	setElementImage(WidgetElementId::SliderBody, imgSliderRail);
	setElementColors(WidgetElementId::SliderBody, Color::fromU8(52, 52, 56), Color::fromU8(52, 52, 56), Color::fromU8(52, 52, 56), Color::fromU8(52, 52, 56), Color::fromU8(52, 52, 56, 128));
	
	setSize(WidgetElementId::SliderBodyFilled, 0, 16, 0);
	setElementImage(WidgetElementId::SliderBodyFilled, imgSliderRail);
	setElementColors(WidgetElementId::SliderBodyFilled, Color::fromU8(200, 125, 45), Color::fromU8(200, 125, 45), Color::fromU8(200, 125, 45), Color::fromU8(200, 125, 45), Color::fromU8(200, 125, 45, 128));

	setSize(WidgetElementId::SliderKnob, 16, 16, 0);
	setElementImage(WidgetElementId::SliderKnob, imgSliderKnob);
	setElementColors(WidgetElementId::SliderKnob, cAccent, cAccentHovered, cAccent, cAccentHovered, Color::fromU8(235, 145, 55, 128));

	// --- Check & Radio ---
	setSize(WidgetElementId::CheckBody, 22, 22, 0);
	setSize(WidgetElementId::CheckMark, 22, 22, 0);
	setElementImage(WidgetElementId::CheckMark, imgCheckMark);
	setElementColors(WidgetElementId::CheckMark, cAccent, cAccentHovered, cAccent, cAccent, Color::fromU8(235, 145, 55, 128));

	setSize(WidgetElementId::CheckMarkIndeterminate, 22, 22, 0);
	setElementImage(WidgetElementId::CheckMarkIndeterminate, imgCheckMarkIndeterminate);
	setElementColors(WidgetElementId::CheckMarkIndeterminate, cAccent, cAccentHovered, cAccent, cAccent, Color::fromU8(235, 145, 55, 128));

	setSize(WidgetElementId::RadioBody, 22, 22, 0);
	setElementImage(WidgetElementId::RadioBody, imgRadioBody);
	
	setSize(WidgetElementId::RadioMark, 22, 22, 0);
	setElementImage(WidgetElementId::RadioMark, imgRadioMark);
	setElementColors(WidgetElementId::RadioMark, cAccent, cAccentHovered, cAccent, cAccent, Color::fromU8(235, 145, 55, 128));

	// --- Toggle ---
	setSize(WidgetElementId::ToggleBody, 40, 20, 0);
	setElementColors(WidgetElementId::ToggleBody, Color::fromU8(52, 52, 56), Color::fromU8(62, 62, 68), cAccent, Color::fromU8(52, 52, 56), Color::fromU8(52, 52, 56, 128));

	setSize(WidgetElementId::ToggleKnob, 16, 16, 0);
	setElementColors(WidgetElementId::ToggleKnob, Color::fromU8(210, 210, 215), Color::white, Color::white, Color::white, Color::fromU8(150, 150, 155, 128));

	// --- Animation editor / sequencer / markdown bodies ---
	setSize(WidgetElementId::AnimationEditorBody, 0, 0, 0);
	setElementColors(WidgetElementId::AnimationEditorBody, Color::fromU8(34, 34, 38), Color::fromU8(34, 34, 38),
		Color::fromU8(34, 34, 38), Color::fromU8(34, 34, 38), Color::fromU8(34, 34, 38));
	HUI_DEFAULT_STYLE(AnimationEditorBody).states[(u32)WidgetStateType::Normal].textColor = cText;

	setSize(WidgetElementId::SequencerBody, 0, 0, 0);
	setElementColors(WidgetElementId::SequencerBody, Color::fromU8(34, 34, 38), Color::fromU8(34, 34, 38),
		Color::fromU8(34, 34, 38), Color::fromU8(34, 34, 38), Color::fromU8(34, 34, 38));
	HUI_DEFAULT_STYLE(SequencerBody).states[(u32)WidgetStateType::Normal].textColor = cText;

	setSize(WidgetElementId::MarkdownBody, 0, 0, 0);
	setElementColors(WidgetElementId::MarkdownBody, Color::transparent, Color::transparent,
		Color::transparent, Color::transparent, Color::transparent);
	HUI_DEFAULT_STYLE(MarkdownBody).states[(u32)WidgetStateType::Normal].textColor = Color::fromU8(220, 224, 230);
	HUI_DEFAULT_STYLE(MarkdownBody).cachedColorParameters["textColor"] = Color::fromU8(220, 224, 230);
	HUI_DEFAULT_STYLE(MarkdownBody).cachedColorParameters["headingColor"] = Color::fromU8(240, 242, 246);
	HUI_DEFAULT_STYLE(MarkdownBody).cachedColorParameters["linkColor"] = Color::fromU8(110, 170, 255);
	HUI_DEFAULT_STYLE(MarkdownBody).cachedColorParameters["linkHoverColor"] = Color::fromU8(160, 205, 255);
	HUI_DEFAULT_STYLE(MarkdownBody).cachedColorParameters["codeTextColor"] = Color::fromU8(240, 200, 150);
	HUI_DEFAULT_STYLE(MarkdownBody).cachedColorParameters["codeBackgroundColor"] = Color::fromU8(255, 255, 255, 12);
	HUI_DEFAULT_STYLE(MarkdownBody).cachedColorParameters["quoteBarColor"] = Color::fromU8(120, 130, 145);
	HUI_DEFAULT_STYLE(MarkdownBody).cachedColorParameters["quoteTextColor"] = Color::fromU8(180, 186, 196);
	HUI_DEFAULT_STYLE(MarkdownBody).cachedColorParameters["ruleColor"] = Color::fromU8(255, 255, 255, 45);
	HUI_DEFAULT_STYLE(MarkdownBody).cachedColorParameters["bulletColor"] = Color::fromU8(180, 186, 196);
	HUI_DEFAULT_STYLE(MarkdownBody).cachedColorParameters["tableBorderColor"] = Color::fromU8(255, 255, 255, 36);
	HUI_DEFAULT_STYLE(MarkdownBody).cachedColorParameters["tableHeaderBackgroundColor"] = Color::fromU8(255, 255, 255, 16);
	HUI_DEFAULT_STYLE(MarkdownBody).cachedColorParameters["findMatchColor"] = Color::fromU8(255, 205, 80, 80);
	HUI_DEFAULT_STYLE(MarkdownBody).cachedColorParameters["taskBoxColor"] = Color::fromU8(170, 178, 190);
	HUI_DEFAULT_STYLE(MarkdownBody).cachedColorParameters["taskCheckColor"] = Color::fromU8(120, 200, 140);
	HUI_DEFAULT_STYLE(MarkdownBody).cachedColorParameters["codeButtonColor"] = Color::fromU8(255, 255, 255, 26);
	HUI_DEFAULT_STYLE(MarkdownBody).cachedColorParameters["codeButtonTextColor"] = Color::fromU8(210, 215, 225);

	// --- Dropdown ---
	setSize(WidgetElementId::DropdownBody, 0, 22, 0);
	setSize(WidgetElementId::DropdownArrowBox, 20, 22, 0);
	setElementColors(WidgetElementId::DropdownArrowBox, cButtonNormal, cButtonHovered, cButtonPressed, cButtonFocused, Color::fromU8(58, 58, 63, 128));
	
	setSize(WidgetElementId::DropdownArrow, 20, 22, 0);
	setElementImage(WidgetElementId::DropdownArrow, imgDropdownArrow);
	setElementColors(WidgetElementId::DropdownArrow, Color::white, Color::white, Color::white, Color::white, Color::fromU8(105, 105, 112));

	// --- Expandable & Tree ---
	setSize(WidgetElementId::ExpandableBody, 0, 22, 0);
	HUI_DEFAULT_STYLE(ExpandableBody).states[(u32)WidgetStateType::Normal].font = fontBold;
	
	setSize(WidgetElementId::ExpandableCollapsedArrow, 22, 22, 0);
	setElementImage(WidgetElementId::ExpandableCollapsedArrow, imgExpandableCollapsed);
	setElementColors(WidgetElementId::ExpandableCollapsedArrow, Color::fromU8(200, 200, 205), cAccent, cAccent, cAccent, Color::fromU8(125, 125, 132, 128));
	
	setSize(WidgetElementId::ExpandableExpandedArrow, 22, 22, 0);
	setElementImage(WidgetElementId::ExpandableExpandedArrow, imgExpandableExpanded);
	setElementColors(WidgetElementId::ExpandableExpandedArrow, Color::fromU8(200, 200, 205), cAccent, cAccent, cAccent, Color::fromU8(125, 125, 132, 128));

	setSize(WidgetElementId::TreeNodeCollapsedArrow, 22, 22, 0);
	setElementImage(WidgetElementId::TreeNodeCollapsedArrow, imgExpandableCollapsed); // reuse expandable arrow for tree node
	setElementColors(WidgetElementId::TreeNodeCollapsedArrow, Color::fromU8(200, 200, 205), cAccent, cAccent, cAccent, Color::fromU8(125, 125, 132, 128));
	
	setSize(WidgetElementId::TreeNodeExpandedArrow, 22, 22, 0);
	setElementImage(WidgetElementId::TreeNodeExpandedArrow, imgExpandableExpanded);
	setElementColors(WidgetElementId::TreeNodeExpandedArrow, Color::fromU8(200, 200, 205), cAccent, cAccent, cAccent, Color::fromU8(125, 125, 132, 128));

	// --- ComboSlider ---
	setSize(WidgetElementId::ComboSliderLeftButton, 22, 20, 0);
	setSize(WidgetElementId::ComboSliderMiddleButton, 0, 20, 0);
	setSize(WidgetElementId::ComboSliderRightButton, 22, 20, 0);
	
	setSize(WidgetElementId::ComboSliderLeftArrow, 22, 20, 0);
	setElementImage(WidgetElementId::ComboSliderLeftArrow, imgComboSliderLeftArrow);
	setElementColors(WidgetElementId::ComboSliderLeftArrow, Color::fromU8(200, 200, 205), cAccent, cAccent, cAccent, Color::fromU8(125, 125, 132, 128));

	setSize(WidgetElementId::ComboSliderRightArrow, 22, 20, 0);
	setElementImage(WidgetElementId::ComboSliderRightArrow, imgComboSliderRightArrow);
	setElementColors(WidgetElementId::ComboSliderRightArrow, Color::fromU8(200, 200, 205), cAccent, cAccent, cAccent, Color::fromU8(125, 125, 132, 128));
	
	setSize(WidgetElementId::ComboSliderRangeBar, 0, 2, 0);
	setElementColors(WidgetElementId::ComboSliderRangeBar, cAccent, cAccent, cAccent, cAccent, Color::fromU8(235, 145, 55, 55));

	// --- CircularSlider ---
	setSize(WidgetElementId::CircularSliderBody, 90, 90, 0);
	setElementImage(WidgetElementId::CircularSliderBody, imgCircularSliderBody);
	
	setSize(WidgetElementId::CircularSliderMark, 20, 10, 0);
	setElementImage(WidgetElementId::CircularSliderMark, imgCircularSliderMark);
	setElementColors(WidgetElementId::CircularSliderMark, Color::fromU8(125, 125, 132), Color::fromU8(125, 125, 132), Color::fromU8(125, 125, 132), Color::fromU8(125, 125, 132), Color::fromU8(125, 125, 132, 128));
	
	setSize(WidgetElementId::CircularSliderValueDot, 20, 20, 0);
	setElementImage(WidgetElementId::CircularSliderValueDot, imgCircularSliderValueDot);
	setElementColors(WidgetElementId::CircularSliderValueDot, Color::fromU8(125, 125, 132), Color::fromU8(125, 125, 132), Color::fromU8(255, 180, 60), Color::fromU8(125, 125, 132), Color::fromU8(125, 125, 132, 128));
	
	// Set specific properties requested by CircularSlider
	HUI_DEFAULT_STYLE(CircularSliderBody).cachedFloatParameters["labelSpacing"] = 8;
	HUI_DEFAULT_STYLE(CircularSliderMark).cachedFloatParameters["placementRadius"] = 20;
	HUI_DEFAULT_STYLE(CircularSliderValueDot).cachedFloatParameters["count"] = 30;
	HUI_DEFAULT_STYLE(CircularSliderValueDot).cachedFloatParameters["placementRadius"] = 36;
	HUI_DEFAULT_STYLE(CircularSliderValueDot).cachedColorParameters["negativeColor"] = Color::fromU8(220, 60, 60);
	HUI_DEFAULT_STYLE(CircularSliderValueDot).cachedColorParameters["positiveColor"] = Color::fromU8(235, 145, 55);

	// --- Other layout and containers ---
	setSize(WidgetElementId::MenuBarBody, 0, 30, 0);
	setElementColors(WidgetElementId::MenuBarBody, Color::fromU8(38, 38, 42), Color::fromU8(38, 38, 42), Color::fromU8(38, 38, 42), Color::fromU8(38, 38, 42), Color::fromU8(38, 38, 42));

	setSize(WidgetElementId::MenuBarItem, 0, 30, 0);
	setElementColors(WidgetElementId::MenuBarItem, Color::transparent, cButtonNormal, cButtonPressed, cButtonNormal, Color::transparent);

	Color dockGuideNormal = Color::fromU8(78, 155, 220, 128);
	Color dockGuideHovered = Color::fromU8(78, 155, 220, 220);

	setSize(WidgetElementId::WindowDockGuideVerticalSplit, 64, 64, 0);
	setElementImage(WidgetElementId::WindowDockGuideVerticalSplit, imgDockGuideVerticalSplit);
	setElementColors(WidgetElementId::WindowDockGuideVerticalSplit, dockGuideNormal, dockGuideHovered, dockGuideHovered, dockGuideHovered, Color::transparent);

	setSize(WidgetElementId::WindowDockGuideHorizontalSplit, 64, 64, 0);
	setElementImage(WidgetElementId::WindowDockGuideHorizontalSplit, imgDockGuideHorizontalSplit);
	setElementColors(WidgetElementId::WindowDockGuideHorizontalSplit, dockGuideNormal, dockGuideHovered, dockGuideHovered, dockGuideHovered, Color::transparent);

	setSize(WidgetElementId::WindowDockGuideAsTab, 64, 64, 0);
	setElementImage(WidgetElementId::WindowDockGuideAsTab, imgDockGuideAsTab);
	setElementColors(WidgetElementId::WindowDockGuideAsTab, dockGuideNormal, dockGuideHovered, dockGuideHovered, dockGuideHovered, Color::transparent);

	setSize(WidgetElementId::MenuBody, 0, 0, 0);
	setElementColors(WidgetElementId::MenuBody, Color::fromU8(48, 48, 52, 240), Color::fromU8(48, 48, 52, 240), Color::fromU8(48, 48, 52, 240), Color::fromU8(48, 48, 52, 240), Color::fromU8(48, 48, 52, 240));

	setSize(WidgetElementId::MenuItemBody, 0, 20, 0);
	setElementColors(WidgetElementId::MenuItemBody, Color::fromU8(36, 36, 40), cAccent, cAccent, cAccent, Color::fromU8(36, 36, 40));
	HUI_DEFAULT_STYLE(MenuItemBody).states[(u32)WidgetStateType::Hovered].textColor = Color::black;
	HUI_DEFAULT_STYLE(MenuItemBody).states[(u32)WidgetStateType::Pressed].textColor = Color::black;
	HUI_DEFAULT_STYLE(MenuItemBody).states[(u32)WidgetStateType::Focused].textColor = Color::black;

	setSize(WidgetElementId::SubMenuItemArrow, 22, 22, 0);
	setElementImage(WidgetElementId::SubMenuItemArrow, imgExpandableCollapsed); // Reuse right arrow
	
	setSize(WidgetElementId::MenuItemCheckMark, 6, 6, 0);
	setElementImage(WidgetElementId::MenuItemCheckMark, imgMenuCheckMark);
	HUI_DEFAULT_STYLE(MenuItemCheckMark).states[(u32)WidgetStateType::Normal].color = Color::white;
	HUI_DEFAULT_STYLE(MenuItemCheckMark).states[(u32)WidgetStateType::Hovered].color = Color::black;
	HUI_DEFAULT_STYLE(MenuItemCheckMark).states[(u32)WidgetStateType::Pressed].color = Color::black;
	HUI_DEFAULT_STYLE(MenuItemCheckMark).states[(u32)WidgetStateType::Focused].color = Color::black;
	HUI_DEFAULT_STYLE(MenuItemCheckMark).states[(u32)WidgetStateType::Disabled].color = Color::fromU8(128, 128, 128);
	
	setSize(WidgetElementId::SelectableBody, 0, 20, 0);
	setElementColors(WidgetElementId::SelectableBody, Color::transparent, cAccent, cAccent, Color::transparent, Color::fromU8(255, 255, 255, 128));
	HUI_DEFAULT_STYLE(SelectableBody).states[(u32)WidgetStateType::Hovered].textColor = Color::black;
	HUI_DEFAULT_STYLE(SelectableBody).states[(u32)WidgetStateType::Pressed].textColor = Color::black;

	setSize(WidgetElementId::ProgressBack, 0, 20, 0);
	setElementColors(WidgetElementId::ProgressBack, Color::fromU8(36, 36, 40), Color::fromU8(36, 36, 40), Color::fromU8(36, 36, 40), Color::fromU8(36, 36, 40), Color::fromU8(36, 36, 40, 128));
	
	setSize(WidgetElementId::ProgressFill, 0, 19, 0);
	setElementColors(WidgetElementId::ProgressFill, cAccent, cAccent, cAccent, cAccent, Color::fromU8(235, 145, 55, 128));

	setSize(WidgetElementId::SpinnerBody, 22, 22, 0);
	setElementColors(WidgetElementId::SpinnerBody, cAccent, cAccent, cAccent, cAccent, Color::fromU8(235, 145, 55, 80));

	setSize(WidgetElementId::SpinnerTrack, 22, 22, 0);
	setElementColors(WidgetElementId::SpinnerTrack, Color::fromU8(235, 145, 55, 50), Color::fromU8(235, 145, 55, 50), Color::fromU8(235, 145, 55, 50), Color::fromU8(235, 145, 55, 50), Color::fromU8(235, 145, 55, 25));

	setSize(WidgetElementId::PerfProfilerBody, 0, 0, 0);
	setElementColors(WidgetElementId::PerfProfilerBody, Color::fromU8(18, 19, 22), Color::fromU8(18, 19, 22), Color::fromU8(18, 19, 22), Color::fromU8(18, 19, 22), Color::fromU8(18, 19, 22));
	HUI_DEFAULT_STYLE(PerfProfilerBody).states[(u32)WidgetStateType::Normal].textColor = cText;
	HUI_DEFAULT_STYLE(PerfProfilerBody).cachedColorParameters["backgroundColor"] = Color::fromU8(18, 19, 22);
	HUI_DEFAULT_STYLE(PerfProfilerBody).cachedColorParameters["threadListColor"] = Color::fromU8(22, 25, 30);
	HUI_DEFAULT_STYLE(PerfProfilerBody).cachedColorParameters["headerColor"] = Color::fromU8(30, 34, 40);
	HUI_DEFAULT_STYLE(PerfProfilerBody).cachedColorParameters["gridColor"] = Color::fromU8(44, 48, 56);
	HUI_DEFAULT_STYLE(PerfProfilerBody).cachedColorParameters["gridStrongColor"] = Color::fromU8(62, 68, 78);
	HUI_DEFAULT_STYLE(PerfProfilerBody).cachedColorParameters["dimTextColor"] = Color::fromU8(140, 146, 156);

	setSize(WidgetElementId::TableHeaderBodyLeft, 0, 25, 0);
	setElementColors(WidgetElementId::TableHeaderBodyLeft, cButtonNormal, cButtonNormal, cButtonNormal, cButtonNormal, cButtonNormal);
	
	setSize(WidgetElementId::TableHeaderBodyRight, 0, 25, 0);
	setElementColors(WidgetElementId::TableHeaderBodyRight, cButtonNormal, cButtonNormal, cButtonNormal, cButtonNormal, cButtonNormal);

	setSize(WidgetElementId::TableHeaderBody, 0, 25, 0);
	setElementColors(WidgetElementId::TableHeaderBody, cButtonNormal, cButtonNormal, cButtonNormal, cButtonNormal, cButtonNormal);
	HUI_DEFAULT_STYLE(TableHeaderBody).cachedColorParameters["borderColorV"] = Color::fromU8(200, 125, 45);
	HUI_DEFAULT_STYLE(TableHeaderBody).cachedColorParameters["borderColorH"] = Color::fromU8(48, 48, 54);

	HUI_DEFAULT_STYLE(TableBody).cachedColorParameters["innerBorderColorV"] = Color::fromU8(48, 48, 54);
	HUI_DEFAULT_STYLE(TableBody).cachedColorParameters["innerBorderColorH"] = Color::fromU8(48, 48, 54);
	HUI_DEFAULT_STYLE(TableBody).cachedColorParameters["outerBorderColorV"] = Color::fromU8(200, 125, 45);
	HUI_DEFAULT_STYLE(TableBody).cachedColorParameters["outerBorderColorH"] = Color::fromU8(200, 125, 45);
	HUI_DEFAULT_STYLE(TableBody).cachedColorParameters["columnResizeLineColor"] = Color::fromU8(235, 145, 55);

	setSize(WidgetElementId::TabGroupBody, 0, 37, 0);
	setElementColors(WidgetElementId::TabGroupBody, Color::fromU8(34, 34, 38), Color::fromU8(34, 34, 38), Color::fromU8(34, 34, 38), Color::fromU8(34, 34, 38), Color::fromU8(34, 34, 38));
	themeSetWidgetElementParameter(theme, WidgetElementId::TabGroupBody, "default", "tabAccentColor", "44 93 195 255");

	setSize(WidgetElementId::TabBodyActive, 100, 30, 0);
	setElementColors(WidgetElementId::TabBodyActive, cButtonNormal, cButtonHovered, cButtonPressed, cButtonNormal, cButtonNormal);
	setElementFont(WidgetElementId::TabBodyActive, fontTab);
	HUI_DEFAULT_STYLE(TabBodyActive).cachedFloatParameters["paddingX"] = 16;
	HUI_DEFAULT_STYLE(TabBodyActive).cachedFloatParameters["paddingY"] = 3;
	
	setSize(WidgetElementId::TabBodyInactive, 100, 30, 0);
	setElementColors(WidgetElementId::TabBodyInactive, Color::fromU8(36, 36, 40), Color::fromU8(56, 56, 62), Color::fromU8(60, 60, 66), Color::fromU8(60, 60, 66), Color::fromU8(36, 36, 40));
	setElementFont(WidgetElementId::TabBodyInactive, fontTab);

	setSize(WidgetElementId::TooltipBody, 0, 0, 0);
	setElementColors(WidgetElementId::TooltipBody, Color::fromU8(46, 46, 50), Color::fromU8(46, 46, 50), Color::fromU8(46, 46, 50), Color::fromU8(46, 46, 50), Color::fromU8(46, 46, 50));

	setSize(WidgetElementId::PopupBody, 0, 0, 0);
	setElementColors(WidgetElementId::PopupBody, Color::fromU8(50, 50, 54), Color::fromU8(50, 50, 54), Color::fromU8(50, 50, 54), Color::fromU8(50, 50, 54), Color::fromU8(50, 50, 54));
	HUI_DEFAULT_STYLE(PopupBody).cachedFloatParameters["paddingX"] = 6;
	HUI_DEFAULT_STYLE(PopupBody).cachedFloatParameters["paddingY"] = 6;

	// fade layer drawn behind a popup, translucent so the view underneath stays visible
	setSize(WidgetElementId::PopupBehind, 0, 0, 0);
	setElementColors(WidgetElementId::PopupBehind, Color::fromU8(0, 0, 0, 180), Color::fromU8(0, 0, 0, 180), Color::fromU8(0, 0, 0, 180), Color::fromU8(0, 0, 0, 180), Color::fromU8(0, 0, 0, 180));

	setSize(WidgetElementId::WindowBody, 0, 0, 0);
	setElementColors(WidgetElementId::WindowBody, Color::fromU8(34, 34, 38), Color::fromU8(34, 34, 38), Color::fromU8(34, 34, 38), Color::fromU8(34, 34, 38), Color::fromU8(34, 34, 38));
	HUI_DEFAULT_STYLE(WindowBody).cachedFloatParameters["paddingX"] = 5;
	HUI_DEFAULT_STYLE(WindowBody).cachedFloatParameters["paddingY"] = 5;

	// lists sit darker than the window body so they read as an inset
	setElementColors(WidgetElementId::ScrollViewBody, Color::fromU8(28, 28, 31), Color::fromU8(28, 28, 31), Color::fromU8(28, 28, 31), Color::fromU8(28, 28, 31), Color::fromU8(28, 28, 31));

	setSize(WidgetElementId::ScrollViewScrollBarV, 18, 0, 0);
	setElementColors(WidgetElementId::ScrollViewScrollBarV, Color::fromU8(36, 36, 40), Color::fromU8(36, 36, 40), Color::fromU8(36, 36, 40), Color::fromU8(36, 36, 40), Color::fromU8(36, 36, 40));
	setSize(WidgetElementId::ScrollViewScrollThumbV, 11, 0, 0);
	setElementColors(WidgetElementId::ScrollViewScrollThumbV, Color::fromU8(80, 80, 88), Color::fromU8(110, 110, 118), Color::fromU8(200, 125, 45), Color::fromU8(110, 110, 118), Color::fromU8(80, 80, 88, 128));

	setSize(WidgetElementId::ScrollViewScrollBarH, 0, 18, 0);
	setElementColors(WidgetElementId::ScrollViewScrollBarH, Color::fromU8(36, 36, 40), Color::fromU8(36, 36, 40), Color::fromU8(36, 36, 40), Color::fromU8(36, 36, 40), Color::fromU8(36, 36, 40));
	setSize(WidgetElementId::ScrollViewScrollThumbH, 0, 11, 0);
	setElementColors(WidgetElementId::ScrollViewScrollThumbH, Color::fromU8(80, 80, 88), Color::fromU8(110, 110, 118), Color::fromU8(200, 125, 45), Color::fromU8(110, 110, 118), Color::fromU8(80, 80, 88, 128));

	setElementColors(WidgetElementId::DropdownListBody, Color::fromU8(28, 28, 31), Color::fromU8(28, 28, 31), Color::fromU8(28, 28, 31), Color::fromU8(28, 28, 31), Color::fromU8(28, 28, 31));

	setSize(WidgetElementId::BoxBody, 0, 0, 0);
	setElementColors(WidgetElementId::BoxBody, Color::fromU8(36, 36, 40), Color::fromU8(36, 36, 40), Color::fromU8(36, 36, 40), Color::fromU8(36, 36, 40), Color::fromU8(36, 36, 40));

	setSize(WidgetElementId::LineBody, 0, 1, 0);
	setElementImage(WidgetElementId::LineBody, imgPixel);
	setElementColors(WidgetElementId::LineBody, Color::fromU8(52, 52, 56), Color::fromU8(52, 52, 56), Color::fromU8(52, 52, 56), Color::fromU8(52, 52, 56), Color::fromU8(52, 52, 56, 128));
	
	setSize(WidgetElementId::ColorPickerCheckers, 16, 16, 0);
	setElementImage(WidgetElementId::ColorPickerCheckers, imgCheckers);
	
	setSize(WidgetElementId::ColorPickerButtonBody, 0, 0, 6);
	setElementImage(WidgetElementId::ColorPickerButtonBody, imgColorButton);
	setElementColors(WidgetElementId::ColorPickerButtonBody, cButtonNormal, cButtonHovered, cButtonPressed, cButtonFocused, Color::fromU8(58, 58, 63, 128));
	
	HUI_DEFAULT_STYLE(LinkBody).states[(u32)WidgetStateType::Normal].textColor = Color::fromU8(235, 145, 55);
	HUI_DEFAULT_STYLE(LinkBody).states[(u32)WidgetStateType::Hovered].textColor = Color::fromU8(250, 165, 80);
	HUI_DEFAULT_STYLE(LinkBody).states[(u32)WidgetStateType::Disabled].textColor = Color::fromU8(130, 130, 135);

	// --- Plot ---
	setSize(WidgetElementId::PlotBody, 0, 0, 0);
	setElementColors(WidgetElementId::PlotBody, Color::fromU8(24, 25, 29), Color::fromU8(24, 25, 29), Color::fromU8(24, 25, 29), Color::fromU8(24, 25, 29), Color::fromU8(24, 25, 29));
	HUI_DEFAULT_STYLE(PlotBody).states[(u32)WidgetStateType::Normal].textColor = cText;
	HUI_DEFAULT_STYLE(PlotBody).cachedColorParameters["backgroundColor"] = Color::fromU8(24, 25, 29);
	HUI_DEFAULT_STYLE(PlotBody).cachedColorParameters["plotBackgroundColor"] = Color::fromU8(18, 19, 22);
	HUI_DEFAULT_STYLE(PlotBody).cachedColorParameters["gridColor"] = Color::fromU8(255, 255, 255, 12);
	HUI_DEFAULT_STYLE(PlotBody).cachedColorParameters["gridStrongColor"] = Color::fromU8(255, 255, 255, 28);
	HUI_DEFAULT_STYLE(PlotBody).cachedColorParameters["axisColor"] = Color::fromU8(90, 95, 105);
	HUI_DEFAULT_STYLE(PlotBody).cachedColorParameters["dimTextColor"] = Color::fromU8(150, 155, 165);
	HUI_DEFAULT_STYLE(PlotBody).cachedColorParameters["legendBackgroundColor"] = Color::fromU8(30, 32, 38, 210);
	HUI_DEFAULT_STYLE(PlotBody).cachedColorParameters["legendBorderColor"] = Color::fromU8(255, 255, 255, 28);
	HUI_DEFAULT_STYLE(PlotBody).cachedColorParameters["crosshairColor"] = Color::fromU8(255, 255, 255, 70);

	// --- 3D plot ---
	setSize(WidgetElementId::Plot3DBody, 0, 0, 0);
	setElementColors(WidgetElementId::Plot3DBody, Color::fromU8(24, 25, 29), Color::fromU8(24, 25, 29), Color::fromU8(24, 25, 29), Color::fromU8(24, 25, 29), Color::fromU8(24, 25, 29));
	HUI_DEFAULT_STYLE(Plot3DBody).states[(u32)WidgetStateType::Normal].textColor = cText;
	HUI_DEFAULT_STYLE(Plot3DBody).cachedColorParameters["backgroundColor"] = Color::fromU8(24, 25, 29);
	HUI_DEFAULT_STYLE(Plot3DBody).cachedColorParameters["gridColor"] = Color::fromU8(255, 255, 255, 12);
	HUI_DEFAULT_STYLE(Plot3DBody).cachedColorParameters["gridStrongColor"] = Color::fromU8(255, 255, 255, 28);
	HUI_DEFAULT_STYLE(Plot3DBody).cachedColorParameters["axisColor"] = Color::fromU8(90, 95, 105);
	HUI_DEFAULT_STYLE(Plot3DBody).cachedColorParameters["boxColor"] = Color::fromU8(70, 75, 85);
	HUI_DEFAULT_STYLE(Plot3DBody).cachedColorParameters["dimTextColor"] = Color::fromU8(150, 155, 165);
	HUI_DEFAULT_STYLE(Plot3DBody).cachedColorParameters["legendBackgroundColor"] = Color::fromU8(30, 32, 38, 210);
	HUI_DEFAULT_STYLE(Plot3DBody).cachedColorParameters["legendBorderColor"] = Color::fromU8(255, 255, 255, 28);

	// --- Flowgraph ---
	setSize(WidgetElementId::FlowGraphBody, 0, 0, 0);
	setElementColors(WidgetElementId::FlowGraphBody, Color::fromU8(24, 25, 29), Color::fromU8(24, 25, 29), Color::fromU8(24, 25, 29), Color::fromU8(24, 25, 29), Color::fromU8(24, 25, 29));
	HUI_DEFAULT_STYLE(FlowGraphBody).cachedColorParameters["backgroundColor"] = Color::fromU8(24, 25, 29);
	HUI_DEFAULT_STYLE(FlowGraphBody).cachedColorParameters["gridColor"] = Color::fromU8(255, 255, 255, 12);
	HUI_DEFAULT_STYLE(FlowGraphBody).cachedColorParameters["gridStrongColor"] = Color::fromU8(255, 255, 255, 24);
	HUI_DEFAULT_STYLE(FlowGraphBody).cachedColorParameters["connectionColor"] = Color::fromU8(200, 205, 215);
	HUI_DEFAULT_STYLE(FlowGraphBody).cachedColorParameters["validConnectionColor"] = Color::fromU8(90, 200, 110);
	HUI_DEFAULT_STYLE(FlowGraphBody).cachedColorParameters["connectionHighlightColor"] = Color::fromU8(255, 220, 120);
	HUI_DEFAULT_STYLE(FlowGraphBody).cachedColorParameters["selectionColor"] = cAccent;
	HUI_DEFAULT_STYLE(FlowGraphBody).cachedColorParameters["invalidConnectionColor"] = Color::fromU8(220, 80, 70);
	HUI_DEFAULT_STYLE(FlowGraphBody).cachedColorParameters["groupBodyColor"] = Color::fromU8(42, 52, 44);
	HUI_DEFAULT_STYLE(FlowGraphBody).cachedColorParameters["groupHeaderColor"] = Color::fromU8(64, 88, 66);

	setSize(WidgetElementId::FlowGraphNodeBody, 0, 0, 4);
	setElementImage(WidgetElementId::FlowGraphNodeBody, imgRoundRect);
	setElementColors(WidgetElementId::FlowGraphNodeBody, Color::fromU8(47, 49, 56), Color::fromU8(60, 63, 72), Color::fromU8(40, 42, 48), Color::fromU8(58, 64, 76), Color::fromU8(38, 39, 44, 200));
	HUI_DEFAULT_STYLE(FlowGraphNodeBody).cachedFloatParameters["paddingX"] = 10;
	HUI_DEFAULT_STYLE(FlowGraphNodeBody).cachedFloatParameters["paddingY"] = 8;
	HUI_DEFAULT_STYLE(FlowGraphNodeBody).cachedColorParameters["dimTextColor"] = Color::fromU8(150, 155, 165);

	setSize(WidgetElementId::FlowGraphNodeHeader, 0, 24, 4);
	setElementImage(WidgetElementId::FlowGraphNodeHeader, imgRoundRect);
	setElementFont(WidgetElementId::FlowGraphNodeHeader, fontBold);
	setElementColors(WidgetElementId::FlowGraphNodeHeader, Color::fromU8(62, 90, 120), Color::fromU8(76, 108, 143), Color::fromU8(52, 78, 104), cAccent, Color::fromU8(52, 60, 70, 200));

	setSize(WidgetElementId::FlowGraphInputSlot, 10, 10, 0);
	setElementColors(WidgetElementId::FlowGraphInputSlot, Color::fromU8(120, 190, 255), Color::fromU8(180, 220, 255), Color::fromU8(120, 190, 255), Color::fromU8(180, 220, 255), Color::fromU8(120, 190, 255, 128));

	setSize(WidgetElementId::FlowGraphOutputSlot, 10, 10, 0);
	setElementColors(WidgetElementId::FlowGraphOutputSlot, Color::fromU8(245, 170, 80), Color::fromU8(255, 205, 130), Color::fromU8(245, 170, 80), Color::fromU8(255, 205, 130), Color::fromU8(245, 170, 80, 128));

	// Some specific widget text colors Overrides
	HUI_DEFAULT_STYLE(TabBodyActive).states[(u32)WidgetStateType::Normal].textColor = Color::fromU8(220, 220, 222);
	HUI_DEFAULT_STYLE(TabBodyInactive).states[(u32)WidgetStateType::Normal].textColor = Color::fromU8(150, 150, 155);

	theme->build();

	return (HTheme)theme;
}

#undef HUI_DEFAULT_STYLE

}
