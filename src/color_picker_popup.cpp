#include "context.h"
#include "theme.h"
#include "util.h"
#include "font.h"
#include <algorithm>
#include <limits.h>
#include <math.h>
#include <cstring>

namespace hui
{
static i32 colorPickerChannelToInt(f32 value)
{
	f32 scaled = value * 255.0f;

	if (isnan(scaled))
		return 0;

	if (scaled >= (f32)INT_MAX)
		return INT_MAX;

	if (scaled <= (f32)INT_MIN)
		return INT_MIN;

	return (i32)lroundf(scaled);
}

static f32 colorPickerIntToChannel(i32 value)
{
	return (f32)value / 255.0f;
}

static bool colorPickerColorsEqual(const Color& a, const Color& b)
{
	return a.r == b.r && a.g == b.g && a.b == b.b && a.a == b.a;
}

static f32 colorPickerButtonHeight()
{
	if (ctx->widget.hasNextHeight)
		return ctx->widget.nextHeight;

	if (ctx->settings.lineHeight > 0)
		return ctx->settings.lineHeight;

	return 22.0f;
}

static void drawEdgeTrianglesAt(
	const Rect& rc,
	f32 tNormalized,
	f32 triWidth,
	f32 triHeight,
	f32 exteriorOffset,
	const Color& fillColor,
	const Color& outlineColor = Color::black,
	f32 outlineWidth = 1.0f,
	bool drawLeft = true,
	bool drawRight = true)
{
	// compute vertical center and clamp inside rect
	f32 centerY = rc.y + tNormalized * rc.height;
	f32 halfH = triHeight * 0.5f;

	if (centerY < rc.y) centerY = rc.y;
	if (centerY > rc.bottom()) centerY = rc.bottom() ;

	// inset the tip so it sits slightly inside the rect
	f32 insetInside = triWidth * 0.75f;

	// set fill color and enqueue fill triangles
	ctx->renderer.cmdSetColor(fillColor);
	Rgba32 fillCol = ctx->renderer.currentColor;

	if (drawLeft)
	{
		// left triangle points right (tip inside rect)
		Point leftTip = { rc.x + insetInside, centerY };
		Point leftBaseTop = { rc.x - exteriorOffset, centerY - halfH };
		Point leftBaseBottom = { rc.x - exteriorOffset, centerY + halfH };

		// draw filled triangle
		ctx->renderer.cmdDrawSolidTriangle(leftBaseTop, leftBaseBottom, leftTip, fillCol, fillCol, fillCol);

		// draw outline
		Point outlinePts[3] = { leftBaseTop, leftBaseBottom, leftTip };
		LineStyle oldLs = ctx->renderer.currentLineStyle;
		LineStyle ls(outlineColor, outlineWidth);
		ctx->renderer.cmdSetLineStyle(ls);
		ctx->renderer.cmdDrawPolyLine(outlinePts, 3, true);
		// restore previous line style
		ctx->renderer.cmdSetLineStyle(oldLs);
	}

	if (drawRight)
	{
		// right triangle points left (tip inside rect)
		Point rightTip = { rc.right() - insetInside, centerY };
		Point rightBaseTop = { rc.right() + exteriorOffset, centerY - halfH };
		Point rightBaseBottom = { rc.right() + exteriorOffset, centerY + halfH };

		// draw filled triangle
		ctx->renderer.cmdSetColor(fillColor);
		fillCol = ctx->renderer.currentColor;
		ctx->renderer.cmdDrawSolidTriangle(rightTip, rightBaseTop, rightBaseBottom, fillCol, fillCol, fillCol);

		// draw outline
		Point outlinePts[3] = { rightTip, rightBaseTop, rightBaseBottom };
		LineStyle oldLs = ctx->renderer.currentLineStyle;
		LineStyle ls(outlineColor, outlineWidth);
		ctx->renderer.cmdSetLineStyle(ls);
		ctx->renderer.cmdDrawPolyLine(outlinePts, 3, true);
		// restore previous line style
		ctx->renderer.cmdSetLineStyle(oldLs);
	}
}

static Rect colorPreviewSampleRect(const Rect& rc, const char* text)
{
	auto& colorPickerState = ctx->theme->getElement(WidgetElementId::ColorPickerBody).normalState();
	Font* font = fontGetCurrent(colorPickerState.font);
	auto tsize = font ? font->computeTextSize(text) : FontTextSize();

	return {
		rc.x,
		rc.y + tsize.height + 5.0f * ctx->scale,
		64 * ctx->scale,
		32.0f * ctx->scale
	};
}

static void drawColorPreviewSwatch(const Rect& rc, const Color& color, const char* text, bool showAlpha = true)
{
	auto& colorPickerState = ctx->theme->getElement(WidgetElementId::ColorPickerBody).normalState();
	auto& colorPickerCheckersState = ctx->theme->getElement(WidgetElementId::ColorPickerCheckers).normalState();
	Font* font = fontGetCurrent(colorPickerState.font);
	auto tsize = font ? font->computeTextSize(text) : FontTextSize();

	ctx->renderer.cmdSetColor(colorPickerState.textColor);

	if (font)
	{
		ctx->renderer.cmdSetFont(font);
		ctx->renderer.cmdDrawTextInBox(
			text,
			{
				rc.x,
				rc.y,
				rc.width,
				tsize.height
			},
			HAlignType::Left,
			VAlignType::Center);
	}

	Rect rcSample = colorPreviewSampleRect(rc, text);

	auto rcSampleNoAlpha = rcSample;
	auto rcSampleWithAlpha = rcSample;

	rcSampleNoAlpha.width = rcSample.width / 2.0f;
	rcSampleWithAlpha.width = rcSample.width / 2.0f;
	rcSampleWithAlpha.x = rcSampleNoAlpha.right();

	if (showAlpha)
	{
		ctx->renderer.cmdSetColor(Color::white);
		ctx->renderer.cmdDrawImageTiled(
			colorPickerCheckersState.image,
			rcSample, Point(), ctx->scale * 0.25f);
		ctx->renderer.cmdSetColor(Color{ color.r, color.g, color.b, 1 });
		ctx->renderer.cmdDrawFilledRectangle(rcSampleNoAlpha);
		ctx->renderer.cmdSetColor(color);
		ctx->renderer.cmdDrawFilledRectangle(rcSampleWithAlpha);
	}
	else
	{
		ctx->renderer.cmdSetColor(color);
		ctx->renderer.cmdDrawFilledRectangle(rcSample);
	}
}

static bool colorPickerInternal(const char* id, Color* inOutColor, ColorPickerFlags flags, const Color* oldColor, Color* customColors, u32* customColorCount, u32 maxCustomColors, Rect* outButtonsArea)
{
	if (!inOutColor)
		return false;

	//TODO: move constants to settings or theme
	const f32 indicatorSize = 20.0f * ctx->scale;
	Color initialColor = *inOutColor;
	Color crtColor = *inOutColor;
	i32 crtIntR = colorPickerChannelToInt(crtColor.r);
	i32 crtIntG = colorPickerChannelToInt(crtColor.g);
	i32 crtIntB = colorPickerChannelToInt(crtColor.b);
	i32 crtIntA = colorPickerChannelToInt(crtColor.a);
	Color hsv = colorRgbToHsv(crtColor);
	f32 height = ctx->layout.width * 0.5f / ctx->scale + 20.0f;

	ctx->id = genId(id);
	
	auto pickerId = ctx->id;
	bool showAlpha = !has(flags, ColorPickerFlags::NoAlpha);

	std::string& hexColor = ctx->colorPickerState.hexColors[pickerId];

	if (hexColor.size() != ColorPickerState::maxHexColorSize)
		hexColor.resize(ColorPickerState::maxHexColorSize, '\0');

	if (!ctx->widget.hasNextFocusable)
		widgetSetNextFocusable(true);

	idPush(id);
	addWidget(height, false);
	buttonBehavior(false, ctx->widget.focusable);

	if (ctx->widget.focusable)
		widgetSetFocusable();

	if (ctx->colorPickerState.currentEditingId == pickerId)
	{
		if (!colorPickerColorsEqual(ctx->colorPickerState.currentRgb, *inOutColor))
		{
			ctx->colorPickerState.currentEditingId = 0;

			if (ctx->colorPickerState.draggingElementId != ~0u)
			{
				ctx->colorPickerState.draggingElementId = ~0u;
				ctx->widget.pressed = false;

				if (ctx->widget.captureId == ctx->id || ctx->widget.captureId == 0)
				{
					ctx->widget.captureId = 0;
					windowReleaseCapture();
				}
			}
		}
		else
		{
			hsv = ctx->colorPickerState.currentHsv;
			crtColor = ctx->colorPickerState.currentRgb;
			crtIntR = ctx->colorPickerState.intR;
			crtIntG = ctx->colorPickerState.intG;
			crtIntB = ctx->colorPickerState.intB;
			crtIntA = ctx->colorPickerState.intA;
		}
	}

	WidgetId hexInputId = genId("colorPicker_hexColorEdit");
	
	if (ctx->textInput.id != hexInputId)
	{
		std::string hexColorStr;
		hexColorStr = colorToHex(crtColor);
		std::snprintf(hexColor.data(), ColorPickerState::maxHexColorSize, hexColorStr.c_str());
	}

	auto rcSV = ctx->widget.rect;
	auto clippedRc = ctx->widget.rect.clipInside(ctx->renderer.getClipRect());
	
	rcSV.x += indicatorSize / 2.0f + 1.0f;
	rcSV.y += indicatorSize / 2.0f;
	rcSV.width *= 0.5f;
	rcSV.height = rcSV.width; // make it square

	auto rcH = rcSV;
	
	rcH.x = rcSV.right() + 10.0f * ctx->scale;
	rcH.width = 32.0f * ctx->scale;

	auto rcAlpha = rcH;

	rcAlpha.x = rcH.right() + 10.0f * ctx->scale;
	rcAlpha.width = showAlpha ? 32.0f * ctx->scale : 0.0f;

	auto clippedRcSV = rcSV.clipInside(ctx->renderer.getClipRect());
	auto clippedRcHue = rcH.clipInside(ctx->renderer.getClipRect());
	auto clippedRcAlpha = rcAlpha.clipInside(ctx->renderer.getClipRect());

	if (outButtonsArea)
	{
		// the empty region below the preview/old swatches, above the sliders
		auto& pickerBodyState = ctx->theme->getElement(WidgetElementId::ColorPickerBody).normalState();
		Font* textFont = fontGetCurrent(pickerBodyState.font);
		f32 textHeight = textFont ? textFont->computeTextSize("Old").height : 0.0f;
		f32 swatchHeight = 32.0f * ctx->scale;
		f32 previewY = rcAlpha.y;
		f32 oldY = previewY + 64.0f * ctx->scale;
		f32 swatchBottom = (oldColor ? oldY : previewY) + textHeight + 5.0f * ctx->scale + swatchHeight;
		f32 areaX = rcAlpha.right() + 10.0f * ctx->scale;
		f32 areaY = swatchBottom + 8.0f * ctx->scale;
		f32 areaRight = ctx->widget.rect.right() - 4.0f * ctx->scale;
		f32 areaBottom = rcSV.bottom();

		*outButtonsArea = Rect(
			areaX,
			areaY,
			(std::max)(areaRight - areaX, 0.0f),
			(std::max)(areaBottom - areaY, 0.0f));
	}

	// the old color swatch is clickable, it restores the old color into the picker
	Rect oldSampleRect;
	Rect clippedOldSample;

	if (oldColor)
	{
		oldSampleRect = colorPreviewSampleRect(
			{ rcAlpha.right() + 10.0f * ctx->scale, rcAlpha.y + 64.0f * ctx->scale, 64, 64 },
			"Old");
		clippedOldSample = oldSampleRect.clipInside(ctx->renderer.getClipRect());
	}

	auto setPickedColor = [&](const Color& color)
	{
		crtColor = color;

		if (!showAlpha)
			crtColor.a = hsv.a;

		hsv = colorRgbToHsv(crtColor);
		crtIntA = colorPickerChannelToInt(crtColor.a);

		if (!has(flags, ColorPickerFlags::Float))
		{
			crtIntR = colorPickerChannelToInt(crtColor.r);
			crtIntG = colorPickerChannelToInt(crtColor.g);
			crtIntB = colorPickerChannelToInt(crtColor.b);
		}

		std::string hexColorStr = colorToHex(crtColor);
		std::snprintf(hexColor.data(), ColorPickerState::maxHexColorSize, hexColorStr.c_str());
		ctx->colorPickerState.currentHsv = hsv;
		ctx->colorPickerState.currentRgb = crtColor;
		ctx->colorPickerState.currentEditingId = pickerId;
	};

	if (ctx->isActiveLayer() && oldColor && clippedOldSample.contains(ctx->mousePosition))
		ctx->mouseCursor = MouseCursorType::HandPointing;

	if (ctx->isActiveLayer()
		&& ctx->event.type == InputEvent::Type::MouseDown
		&& ctx->event.mouse.button == MouseButton::Left
		&& !ctx->widget.disabled
		&& ctx->hoveringThisWindow)
	{
		if (clippedRcSV.contains(ctx->mousePosition))
		{
			ctx->colorPickerState.currentEditingId = ctx->id;
			ctx->colorPickerState.draggingElementId = 0;
			ctx->widget.captureId = ctx->id;
			windowSetCapture();
		}
		else if (clippedRcHue.contains(ctx->mousePosition))
		{
			ctx->colorPickerState.currentEditingId = ctx->id;
			ctx->colorPickerState.draggingElementId = 1;
			ctx->widget.captureId = ctx->id;
			windowSetCapture();
		}
		else if (showAlpha && clippedRcAlpha.contains(ctx->mousePosition))
		{
			ctx->colorPickerState.currentEditingId = ctx->id;
			ctx->colorPickerState.draggingElementId = 2;
			ctx->widget.captureId = ctx->id;
			windowSetCapture();
		}
		else if (oldColor
			&& clippedOldSample.contains(ctx->mousePosition))
		{
			setPickedColor(*oldColor);
			ctx->colorPickerState.draggingElementId = ~0;
			ctx->widget.captureId = 0;
		}
		else if(clippedRc.contains(ctx->mousePosition))
		{
			ctx->colorPickerState.draggingElementId = ~0;
			ctx->widget.captureId = 0;
		}
	}

	if (ctx->colorPickerState.draggingElementId != ~0u
		&& ctx->colorPickerState.currentEditingId == ctx->id
		&& (ctx->widget.disabled
			|| !ctx->isActiveLayer()
			|| ctx->event.type == InputEvent::Type::WindowLostFocus))
	{
		ctx->colorPickerState.draggingElementId = ~0u;
		ctx->widget.pressed = false;

		if (ctx->widget.captureId == ctx->id || ctx->widget.captureId == 0)
		{
			ctx->widget.captureId = 0;
			windowReleaseCapture();
		}
	}

	bool hueChanged = false;
	bool svChanged = false;
	bool alphaChanged = false;

	if (ctx->isActiveLayer()
		&& ctx->widget.pressed
		&& ctx->colorPickerState.draggingElementId != ~0u
		&& ctx->colorPickerState.currentEditingId == ctx->id)
	{
		if (ctx->colorPickerState.draggingElementId == 0)
		{
			hsv.g = (ctx->mousePosition.x - rcSV.x) / (rcSV.width > 0.0f ? rcSV.width : 1.0f);
			hsv.b = 1.0f - (ctx->mousePosition.y - rcSV.y) / (rcSV.height > 0.0f ? rcSV.height : 1.0f);

			clampValue(hsv.g, 0.0f, 1.0f);
			clampValue(hsv.b, 0.0f, 1.0f);
			svChanged = true;
		}
		else if (ctx->colorPickerState.draggingElementId == 1)
		{
			// compute normalized t and clamp immediately to avoid out-of-range hue
			hsv.r = (ctx->mousePosition.y - rcH.y) / (rcH.height > 0.0f ? rcH.height : 1.0f);
			clampValue(hsv.r, 0.0f, 1.0f);
			hueChanged = true;
		}
		else if (showAlpha && ctx->colorPickerState.draggingElementId == 2)
		{
			hsv.a = 1.0f - (ctx->mousePosition.y - rcAlpha.y) / (rcAlpha.height > 0.0f ? rcAlpha.height : 1.0f);
			clampValue(hsv.a, 0.0f, 1.0f);
			alphaChanged = true;
		}

		if (hueChanged || svChanged || alphaChanged)
		{
			crtColor = colorHsvToRgb(hsv);

			if (!has(flags, ColorPickerFlags::Float))
			{
				ctx->colorPickerState.intR = crtIntR = colorPickerChannelToInt(crtColor.r);
				ctx->colorPickerState.intG = crtIntG = colorPickerChannelToInt(crtColor.g);
				ctx->colorPickerState.intB = crtIntB = colorPickerChannelToInt(crtColor.b);
				ctx->colorPickerState.intA = crtIntA = colorPickerChannelToInt(crtColor.a);
			}

			std::string hexColorStr = colorToHex(crtColor);
			std::snprintf(hexColor.data(), ColorPickerState::maxHexColorSize, hexColorStr.c_str());
		}
	}

	if (ctx->event.type == InputEvent::Type::MouseUp
		&& ctx->event.mouse.button == MouseButton::Left
		&& ctx->colorPickerState.draggingElementId != ~0u
		&& ctx->colorPickerState.currentEditingId == ctx->id)
	{
		ctx->colorPickerState.draggingElementId = ~0u;
		ctx->widget.pressed = false;

		if (ctx->widget.captureId == ctx->id || ctx->widget.captureId == 0)
		{
			ctx->widget.captureId = 0;
			windowReleaseCapture();
		}
	}

	auto clampedHsv = hsv;

	clampedHsv.r = clampValue01(clampedHsv.r);
	clampedHsv.g = clampValue01(clampedHsv.g);
	clampedHsv.b = clampValue01(clampedHsv.b);

	Color hueOnlyColor = colorHueToRgb(clampedHsv.r, 1);

	ctx->renderer.cmdDrawRectangle4Colors(
		rcSV
		, Color::white, hueOnlyColor
		, hueOnlyColor, Color::white);
	ctx->renderer.cmdDrawRectangle4Colors(
		rcSV
		, Color::transparent, Color::transparent
		, Color::black, Color::black);

	static const Color hueColors[6] = {
		Color::red,
		Color::yellow,
		Color::green,
		Color::cyan,
		Color::blue,
		Color::magenta
	};

	for (i32 i = 0; i < 6; i++)
	{
		f32 segmentHeight = rcH.height / 6.0f;
		ctx->renderer.cmdDrawRectangle4Colors(
			{
				rcH.x,
				rcH.y + i * segmentHeight,
				rcH.width,
				segmentHeight
			},
			hueColors[i], hueColors[i],
			hueColors[(i + 1) % 6], hueColors[(i + 1) % 6]);
	}

	auto& colorPickerCheckersElem = ctx->theme->getElement(WidgetElementId::ColorPickerCheckers);
	auto& colorPickerCheckersImg = colorPickerCheckersElem.normalState().image;
	Color colorForAlphaBar = colorHsvToRgb({ clampedHsv.r, clampedHsv.g, clampedHsv.b, 1 });

	if (showAlpha)
	{
		ctx->renderer.cmdSetColor(Color::white);
		ctx->renderer.cmdDrawImageTiled(
			colorPickerCheckersImg,
			rcAlpha, Point(), ctx->scale * 0.25f);
		ctx->renderer.cmdDrawRectangle4Colors(rcAlpha,
			colorForAlphaBar,
			colorForAlphaBar,
			Color::transparent,
			Color::transparent);
	}

	// draw white triangles for hue (rcH) and alpha (rcAlpha).
	// triangles are slightly larger; parameters tuned and scaled by ctx->scale.
	{
		f32 triW = 8.0f * ctx->scale;
		f32 triH = 15.0f * ctx->scale;
		f32 exterior = 4.0f * ctx->scale;
		f32 outlineW = 1.0f * ctx->scale;

		// hue indicators: use displayHue (preserved while dragging)
		drawEdgeTrianglesAt(rcH, clampedHsv.r, triW, triH, exterior, Color::white, Color::black, outlineW, true, true);

		if (showAlpha)
		{
			// alpha indicator: use current color alpha normalized (0..1)
			f32 alphaNorm = 1.0f - (f32)clampedHsv.a;
			drawEdgeTrianglesAt(rcAlpha, alphaNorm, triW, triH, exterior, Color::white, Color::black, outlineW, true, true);
		}
	}

	drawColorPreviewSwatch(
		{
			rcAlpha.right() + 10.0f * ctx->scale,
			rcAlpha.y,
			64,
			64
		},
		colorHsvToRgb(clampedHsv),
		"Preview",
		showAlpha);

	if (oldColor)
	{
		drawColorPreviewSwatch(
			{
				rcAlpha.right() + 10.0f * ctx->scale,
				rcAlpha.y + 64 * ctx->scale,
				64,
				64
			},
			*oldColor,
			"Old",
			showAlpha);
	}

	Rect rcCurrentSVIndicator = rcSV;

	rcCurrentSVIndicator.x = rcSV.x + clampedHsv.g * rcSV.width - indicatorSize / 2.0f;
	rcCurrentSVIndicator.y = rcSV.y + (1.0f - clampedHsv.b) * rcSV.height - indicatorSize / 2.0f;
	rcCurrentSVIndicator.width = indicatorSize;
	rcCurrentSVIndicator.height = indicatorSize;
	ctx->renderer.cmdSetColor(colorHsvToRgb({ clampedHsv.r, clampedHsv.g, clampedHsv.b, 1 }));
	ctx->renderer.cmdDrawFilledRectangle(rcCurrentSVIndicator);
	ctx->renderer.cmdSetLineStyle(LineStyle(Color::black, 3));
	ctx->renderer.cmdDrawRectangle(rcCurrentSVIndicator);
	ctx->renderer.cmdSetLineStyle(LineStyle(Color::white, 1));
	ctx->renderer.cmdDrawRectangle(rcCurrentSVIndicator);

	bool hsvChanged = false;

	hui::sameLineGroupBegin(3);

	if (hui::comboSliderFloat(&hsv.r, 0.001f, 0.001f, "H: %.4f"))
	{
		hsvChanged = true;
	}

	hui::sameLineGroupNext();

	if (hui::comboSliderFloat(&hsv.g, 0.001f, 0.001f, "S: %.4f"))
	{
		hsvChanged = true;
	}

	hui::sameLineGroupNext();

	if (hui::comboSliderFloat(&hsv.b, 0.001f, 0.001f, "V: %.4f"))
	{
		hsvChanged = true;
	}

	hui::sameLineGroupEnd();

	if (hsvChanged)
	{
		ctx->colorPickerState.currentEditingId = pickerId;

		if (!(flags & ColorPickerFlags::Hdr))
		{
			hsv.r = clampValue01(hsv.r);
		}

		if (!(flags & ColorPickerFlags::Hdr))
		{
			hsv.g = clampValue01(hsv.g);
		}

		if (!(flags & ColorPickerFlags::Hdr))
		{
			hsv.b = clampValue01(hsv.b);
		}

		crtColor = colorHsvToRgb(hsv);

		std::string hexColorStr;

		if (!has(flags, ColorPickerFlags::Float))
		{
			ctx->colorPickerState.intR = crtIntR = colorPickerChannelToInt(crtColor.r);
			ctx->colorPickerState.intG = crtIntG = colorPickerChannelToInt(crtColor.g);
			ctx->colorPickerState.intB = crtIntB = colorPickerChannelToInt(crtColor.b);
			ctx->colorPickerState.intA = crtIntA = colorPickerChannelToInt(crtColor.a);
		}

		hexColorStr = colorToHex(crtColor);
		std::snprintf(hexColor.data(), ColorPickerState::maxHexColorSize, hexColorStr.c_str());
	}

	bool rgbaChanged = false;
	i32 prevIntR = crtIntR;
	i32 prevIntG = crtIntG;
	i32 prevIntB = crtIntB;
	i32 prevIntA = crtIntA;

	if (has(flags, ColorPickerFlags::Float))
	{
		if (has(flags, ColorPickerFlags::Hdr))
		{
			hui::sameLineGroupBegin(showAlpha ? 4 : 3);

			if (hui::comboSliderFloat(&crtColor.r, 0.001f, 0.001f, "R: %.4f"))
			{
				rgbaChanged = true;
			}

			hui::sameLineGroupNext();

			if (hui::comboSliderFloat(&crtColor.g, 0.001f, 0.001f, "G: %.4f"))
			{
				rgbaChanged = true;
			}

			hui::sameLineGroupNext();

			if (hui::comboSliderFloat(&crtColor.b, 0.001f, 0.001f, "B: %.4f"))
			{
				rgbaChanged = true;
			}

			if (showAlpha)
			{
				hui::sameLineGroupNext();

				if (hui::comboSliderFloat(&crtColor.a, 0.001f, 0.001f, "A: %.4f"))
				{
					rgbaChanged = true;
				}
			}

			hui::sameLineGroupEnd();
		}
		else
		{
			hui::sameLineGroupBegin(showAlpha ? 4 : 3);

			if (hui::comboSliderFloatRanged(&crtColor.r, 0, 1, 0.001f, 0.001f, "R: %.4f"))
			{
				rgbaChanged = true;
			}

			hui::sameLineGroupNext();

			if (hui::comboSliderFloatRanged(&crtColor.g, 0, 1, 0.001f, 0.001f, "G: %.4f"))
			{
				rgbaChanged = true;
			}

			hui::sameLineGroupNext();

			if (hui::comboSliderFloatRanged(&crtColor.b, 0, 1, 0.001f, 0.001f, "B: %.4f"))
			{
				rgbaChanged = true;
			}

			if (showAlpha)
			{
				hui::sameLineGroupNext();

				if (hui::comboSliderFloatRanged(&crtColor.a, 0, 1, 0.001f, 0.001f, "A: %.4f"))
				{
					rgbaChanged = true;
				}
			}

			hui::sameLineGroupEnd();
		}
	}
	else
	{
		if (has(flags, ColorPickerFlags::Hdr))
		{
			hui::sameLineGroupBegin(showAlpha ? 4 : 3);

			if (hui::comboSliderInt(&crtIntR, 0.1f, 1, "R: %.0f"))
			{
				rgbaChanged = true;
			}

			hui::sameLineGroupNext();

			if (hui::comboSliderInt(&crtIntG, 0.1f, 1, "G: %.0f"))
			{
				rgbaChanged = true;
			}

			hui::sameLineGroupNext();

			if (hui::comboSliderInt(&crtIntB, 0.1f, 1, "B: %.0f"))
			{
				rgbaChanged = true;
			}

			if (showAlpha)
			{
				hui::sameLineGroupNext();

				if (hui::comboSliderInt(&crtIntA, 0.1f, 1, "A: %.0f"))
				{
					rgbaChanged = true;
				}
			}

			hui::sameLineGroupEnd();
		}
		else
		{
			hui::sameLineGroupBegin(showAlpha ? 4 : 3);

			if (hui::comboSliderIntRanged(&crtIntR, 0, 255, 0.1f, 1, "R: %.0f"))
			{
				rgbaChanged = true;
			}

			hui::sameLineGroupNext();

			if (hui::comboSliderIntRanged(&crtIntG, 0, 255, 0.1f, 1, "G: %.0f"))
			{
				rgbaChanged = true;
			}

			hui::sameLineGroupNext();

			if (hui::comboSliderIntRanged(&crtIntB, 0, 255, 0.1f, 1, "B: %.0f"))
			{
				rgbaChanged = true;
			}

			if (showAlpha)
			{
				hui::sameLineGroupNext();

				if (hui::comboSliderIntRanged(&crtIntA, 0, 255, 0.1f, 1, "A: %.0f"))
				{
					rgbaChanged = true;
				}
			}

			hui::sameLineGroupEnd();
		}
	}

	if (rgbaChanged)
	{
		if (!has(flags, ColorPickerFlags::Float))
		{
			ctx->colorPickerState.intR = crtIntR;
			ctx->colorPickerState.intG = crtIntG;
			ctx->colorPickerState.intB = crtIntB;
			ctx->colorPickerState.intA = crtIntA;

			if (crtIntR != prevIntR)
				crtColor.r = colorPickerIntToChannel(crtIntR);

			if (crtIntG != prevIntG)
				crtColor.g = colorPickerIntToChannel(crtIntG);

			if (crtIntB != prevIntB)
				crtColor.b = colorPickerIntToChannel(crtIntB);

			if (showAlpha && crtIntA != prevIntA)
				crtColor.a = colorPickerIntToChannel(crtIntA);
		}

		ctx->colorPickerState.currentHsv = hsv = colorRgbToHsv(crtColor);
		ctx->colorPickerState.currentEditingId = pickerId;
		std::string hexColorStr;

		hexColorStr = colorToHex(crtColor);
		std::snprintf(hexColor.data(), ColorPickerState::maxHexColorSize, hexColorStr.c_str());
	}

	if (hui::textInput("colorPicker_hexColorEdit", hexColor.data(), ColorPickerState::maxHexColorSize, TextInputFlags::HexOnly))
	{
		size_t hexLen = std::strlen(hexColor.c_str());
		if (hexLen >= 1 && hexLen <= 8)
		{
			f32 previousAlpha = crtColor.a;
			crtColor = colorFromHex(hexColor.c_str());

			if (!showAlpha)
				crtColor.a = previousAlpha;

			ctx->colorPickerState.currentHsv = hsv = colorRgbToHsv(crtColor);

			if (!has(flags, ColorPickerFlags::Float))
			{
				ctx->colorPickerState.intR = crtIntR = colorPickerChannelToInt(crtColor.r);
				ctx->colorPickerState.intG = crtIntG = colorPickerChannelToInt(crtColor.g);
				ctx->colorPickerState.intB = crtIntB = colorPickerChannelToInt(crtColor.b);
				ctx->colorPickerState.intA = crtIntA = colorPickerChannelToInt(crtColor.a);
			}

			ctx->colorPickerState.currentRgb = crtColor;
		}
		ctx->colorPickerState.currentEditingId = pickerId;
	}

	if (has(flags, ColorPickerFlags::ShowPalette))
	{
		line();
		space();

		f32 paddingY = widgetGetPadding().y;
		f32 btnH = colorPickerButtonHeight();
		f32 swatchSize = btnH + paddingY * 2.0f;

		static const Color defaultPalette[] = {
			Color::black,
			Color::darkGray,
			Color::gray,
			Color::lightGray,
			Color::white,
			Color::fromU8(128, 64, 0),
			Color::red,
			Color::darkRed,
			Color::orange,
			Color::yellow,
			Color::fromU8(128, 255, 0),
			Color::green,
			Color::cyan,
			Color::darkCyan,
			Color::fromU8(0, 128, 255),
			Color::blue,
			Color::darkBlue,
			Color::fromU8(128, 0, 255),
			Color::magenta,
			Color::fromU8(255, 0, 128),
			Color::sky,
		};
		static const u32 defaultPaletteCount = sizeof(defaultPalette) / sizeof(defaultPalette[0]);

		label("Palette");

		auto selectColor = [&](const Color& color)
		{
			setPickedColor(color);
		};

		for (u32 i = 0; i < defaultPaletteCount; i++)
		{
			if (i % 7 != 0)
				sameLine();

			char swatchId[48];
			std::snprintf(swatchId, sizeof(swatchId), "##dpal_%u", i);
			ctx->setLabelAndId(swatchId);
			ctx->widget.customWidth = swatchSize;
			ctx->widget.hasCustomWidth = true;
			addWidget(btnH, false);
			buttonBehavior(false, false);

			ctx->renderer.cmdSetColor(defaultPalette[i]);
			ctx->renderer.cmdDrawFilledRectangle(ctx->widget.rect);

			if (ctx->widget.hovered)
			{
				ctx->renderer.cmdSetLineStyle(LineStyle(Color::black, 3));
				ctx->renderer.cmdDrawRectangle(ctx->widget.rect);
				ctx->renderer.cmdSetLineStyle(LineStyle(Color::white, 1));
				ctx->renderer.cmdDrawRectangle(ctx->widget.rect);
			}

			if (ctx->widget.clicked)
			{
				selectColor(defaultPalette[i]);
			}
		}

		if (customColors && customColorCount)
		{
			space();
			label("Custom");

			bool justRemoved = false;
			u32 i = 0;
			while (i < *customColorCount)
			{
				if (i % 7 != 0)
					sameLine();

				char swatchId[48];
				std::snprintf(swatchId, sizeof(swatchId), "##csw_%u", i);
				ctx->setLabelAndId(swatchId);
				ctx->widget.customWidth = swatchSize;
				ctx->widget.hasCustomWidth = true;
				addWidget(btnH, false);
				buttonBehavior(false, false);

				ctx->renderer.cmdSetColor(customColors[i]);
				ctx->renderer.cmdDrawFilledRectangle(ctx->widget.rect);

				if (ctx->widget.hovered)
				{
					ctx->renderer.cmdSetLineStyle(LineStyle(Color::black, 3));
					ctx->renderer.cmdDrawRectangle(ctx->widget.rect);
					ctx->renderer.cmdSetLineStyle(LineStyle(Color::white, 1));
					ctx->renderer.cmdDrawRectangle(ctx->widget.rect);
				}

				if (ctx->widget.clicked)
				{
					selectColor(customColors[i]);
				}

				// the menu draws its own widgets and leaves the current widget rect
				// pointing at a menu item; restore it so sameLine() keeps using this
				// swatch height for the rest of the row
				Rect swatchRect = ctx->widget.rect;

				if (!justRemoved && contextMenuBegin())
				{
					if (menuItem("Remove"))
					{
						for (u32 j = i; j < *customColorCount - 1; j++)
							customColors[j] = customColors[j + 1];
						(*customColorCount)--;
						contextMenuEnd();
						ctx->widget.rect = swatchRect;
						ctx->event.type = InputEvent::Type::None;
						ctx->contextMenuActive = false;
						ctx->contextMenuClicked = false;
						ctx->contextMenuWidgetId = 0;
						ctx->activeMenuBarItemWidgetId = 0;
						justRemoved = true;
						continue;
					}
					contextMenuEnd();
				}

				ctx->widget.rect = swatchRect;
				i++;
			}

			if (*customColorCount < maxCustomColors)
			{
				if (*customColorCount % 7 != 0)
					sameLine();

				// the plus button is wider than its text, so it reads as a swatch slot
				widgetSetNextWidth(swatchSize * 1.5f);

				if (button(" + ##addCustom"))
				{
					customColors[*customColorCount] = crtColor;
					(*customColorCount)++;
				}
			}
		}
	}

	if (ctx->colorPickerState.currentEditingId == pickerId)
	{
		ctx->colorPickerState.currentHsv = hsv;
		ctx->colorPickerState.currentRgb = crtColor;
		ctx->colorPickerState.intR = crtIntR;
		ctx->colorPickerState.intG = crtIntG;
		ctx->colorPickerState.intB = crtIntB;
		ctx->colorPickerState.intA = crtIntA;
	}

	*inOutColor = crtColor;

	idPop();

	return !colorPickerColorsEqual(initialColor, crtColor);
}

bool colorPicker(const char* id, Color* inOutColor, ColorPickerFlags flags, const Color* oldColor, Color* customColors, u32* customColorCount, u32 maxCustomColors)
{
	if (!inOutColor)
		return false;

	return colorPickerInternal(id, inOutColor, flags, oldColor, customColors, customColorCount, maxCustomColors, nullptr);
}

bool colorPickerPopup(const char* id, Color* inOutColor, ColorPickerFlags flags, const Color* oldColor, Color* customColors, u32* customColorCount, u32 maxCustomColors)
{
	if (!inOutColor)
		return false;

	ctx->setLabelAndId(id);
	auto pickerId = ctx->id;
	bool changed = false;
	char popupId[64];

	std::snprintf(popupId, sizeof(popupId), "##cpPopup_%llu", (unsigned long long)pickerId);

	auto& btnBodyElem = ctx->theme->getElement(WidgetElementId::ColorPickerButtonBody);
	auto& colorPickerCheckersState = ctx->theme->getElement(WidgetElementId::ColorPickerCheckers).normalState();
	bool showAlpha = !has(flags, ColorPickerFlags::NoAlpha);
	f32 swatchHeight = colorPickerButtonHeight();

	ctx->widget.customWidth = swatchHeight * 3.0f;
	ctx->widget.hasCustomWidth = true;

	if (!ctx->widget.hasNextFocusable)
		widgetSetNextFocusable(true);

	addWidget(swatchHeight, false);
	buttonBehavior(false, ctx->widget.focusable);

	if (ctx->widget.focusable)
		widgetSetFocusable();

	if (ctx->widget.visible)
	{
		auto bodyRect = ctx->widget.rect;
		// the frame image is a 9-cell rounded outline, the swatch fills up to its 2px border
		Rect colorRect = bodyRect.contract(2.0f * ctx->scale);
		auto rcNoAlpha = colorRect;
		auto rcWithAlpha = colorRect;
		rcNoAlpha.width = colorRect.width / 2.0f;
		rcWithAlpha.width = colorRect.width / 2.0f;
		rcWithAlpha.x = rcNoAlpha.right();

		if (showAlpha)
		{
			ctx->renderer.cmdSetColor(Color::white);
			ctx->renderer.cmdDrawImageTiled(
				colorPickerCheckersState.image,
				colorRect, Point(), ctx->scale * 0.25f);
			ctx->renderer.cmdSetColor(Color{ inOutColor->r, inOutColor->g, inOutColor->b, 1 });
			ctx->renderer.cmdDrawFilledRectangle(rcNoAlpha);
			ctx->renderer.cmdSetColor(*inOutColor);
			ctx->renderer.cmdDrawFilledRectangle(rcWithAlpha);
		}
		else
		{
			ctx->renderer.cmdSetColor(*inOutColor);
			ctx->renderer.cmdDrawFilledRectangle(colorRect);
		}

		// draw the frame on top so the rounded border stays intact over the swatch
		if (btnBodyElem.normalState().image)
		{
			ctx->renderer.cmdSetColor(Color::white);
			ctx->renderer.cmdDrawImageBordered(
				btnBodyElem.normalState().image,
				btnBodyElem.normalState().border,
				bodyRect, ctx->scale);
		}
	}

	ctx->widgetBools[pickerId + 1];
	auto& wbs = ctx->widgetBools[pickerId];

	// reset popup state if the picker was not rendered for at least one whole frame
	if (wbs.lastUsedFrame != 0 && wbs.lastUsedFrame + 1 < ctx->frameCount)
	{
		wbs.value = false;
		ctx->widgetBools[pickerId + 1].value = false;
	}

	wbs.lastUsedFrame = ctx->frameCount;
	bool& popupOpen = wbs.value;

	if (ctx->widget.disabled && popupOpen)
	{
		popupOpen = false;
		ctx->widgetBools[pickerId + 1].value = false;
		ctx->colorPickerState.currentEditingId = 0;
		ctx->colorPickerState.draggingElementId = ~0u;
	}

	if (ctx->widget.clicked && !popupOpen)
	{
		popupOpen = true;
		ctx->widgetBools[pickerId + 1].value = true;
		ctx->colorPickerState.oldColor = *inOutColor;
		ctx->colorPickerState.popupColor = *inOutColor;
		ctx->colorPickerState.currentEditingId = 0;
	}

	if (popupOpen)
	{
		f32 pickerWidth = ctx->settings.colorPickerPopupWidth;
		popupBegin(popupId, pickerWidth, PopupFlags::BelowLastWidget);
		idPush(popupId);

		bool hasApplyButtons = has(flags, ColorPickerFlags::PopupApplyButtons);
		bool mustClose = popupMustClose()
			|| ctx->event.type == InputEvent::Type::WindowResized;

		if (hasApplyButtons)
		{
			if (ctx->widgetBools[pickerId + 1].value)
			{
				ctx->colorPickerState.currentEditingId = 0;
				ctx->widgetBools[pickerId + 1].value = false;
			}

			if (mustClose)
			{
				popupClose();
				popupOpen = false;
			}
			else
			{
				Color originalColor = *inOutColor;
				Color& tempColor = ctx->colorPickerState.popupColor;
				Rect applyArea;
				colorPickerInternal("##cpInner", &tempColor, flags, &originalColor, customColors, customColorCount, maxCustomColors, &applyArea);

				// place the optional OK/Cancel buttons in the empty region below the
				// preview swatches, when there is enough room, otherwise below the picker
				f32 buttonGap = 8.0f * ctx->scale;
				f32 buttonWidth = (applyArea.width - buttonGap) * 0.5f;
				f32 buttonHeight = colorPickerButtonHeight() * ctx->scale;

				if (buttonWidth >= 56.0f * ctx->scale && applyArea.height >= buttonHeight + 4.0f * ctx->scale)
				{
					Point savedPosition = ctx->position;
					f32 savedLayoutWidth = ctx->layout.width;

					ctx->layout.width = applyArea.width;

					f32 buttonY = applyArea.bottom() - buttonHeight - 4.0f * ctx->scale;

					// start a fresh line so the buttons land in the apply area
					ctx->sameLine.enabled = false;
					ctx->sameLine.wasEnabled = false;
					ctx->sameLine.maxHeight = 0;
					ctx->sameLine.lastLineWidth = 0;

					ctx->position = { applyArea.x, buttonY };
					widgetSetNextWidth(buttonWidth / ctx->scale);

					if (button("OK"))
					{
						if (!colorPickerColorsEqual(originalColor, tempColor))
							changed = true;

						*inOutColor = tempColor;
						popupClose();
						popupOpen = false;
					}

					ctx->sameLine.enabled = false;
					ctx->sameLine.wasEnabled = false;
					ctx->sameLine.maxHeight = 0;
					ctx->sameLine.lastLineWidth = 0;

					ctx->position = { applyArea.x + buttonWidth + buttonGap, buttonY };
					widgetSetNextWidth(buttonWidth / ctx->scale);

					if (button("Cancel"))
					{
						popupClose();
						popupOpen = false;
					}

					ctx->position = savedPosition;
					ctx->layout.width = savedLayoutWidth;
					ctx->sameLine.enabled = false;
					ctx->sameLine.wasEnabled = false;
					ctx->sameLine.maxHeight = 0;
					ctx->sameLine.lastLineWidth = 0;
				}
				else
				{
					space(10);
					line();
					space(10);

					if (button("OK"))
					{
						if (!colorPickerColorsEqual(originalColor, tempColor))
							changed = true;

						*inOutColor = tempColor;
						popupClose();
						popupOpen = false;
					}

					sameLine();

					if (button("Cancel"))
					{
						popupClose();
						popupOpen = false;
					}

					space(10);
				}
			}
		}
		else
		{
			if (mustClose)
			{
				popupClose();
				popupOpen = false;
			}
			else
			{
				const Color* popupOldColor = oldColor ? oldColor : &ctx->colorPickerState.oldColor;

				if (colorPicker("##cpInner", inOutColor, flags, popupOldColor, customColors, customColorCount, maxCustomColors))
					changed = true;
			}
		}
		idPop();
		space();
		popupEnd();
	}

	return changed;
}

}
