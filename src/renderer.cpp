#include <string.h>
#include <algorithm>
#include <cmath>
#include <limits>
#include "context.h"
#include "renderer.h"
#include "atlas.h"
#include "font.h"
#include "theme.h"
#include "util.h"

namespace hui
{
enum LineClipBit
{
	Inside = 0,
	Left = 1,
	Right = 2,
	Bottom = 4,
	Top = 8
};

// function to compute region code for a point(x, y)
static i32 computeLineClipCode(const Point& p, const Rect& rect)
{
	// initialized as being inside
	i32 code = LineClipBit::Inside;

	if (p.x < rect.left())       // to the left of rectangle
		code |= LineClipBit::Left;
	else if (p.x > rect.right())  // to the right of rectangle
		code |= LineClipBit::Right;
	if (p.y < rect.top())       // below the rectangle
		code |= LineClipBit::Bottom;
	else if (p.y > rect.bottom())  // above the rectangle
		code |= LineClipBit::Top;

	return code;
}

static bool clipLineToRect(
	const Point& p1, const Point& p2,
	const Point& uv1, const Point& uv2,
	const Rect& rect,
	Point& newP1, Point& newP2,
	Point& newUv1, Point& newUv2)
{
	// compute region codes for P1, P2
	i32 code1 = computeLineClipCode(p1, rect);
	i32 code2 = computeLineClipCode(p2, rect);

	// initialize line as outside the rectangular window
	bool accept = false;

	newUv1 = uv1;
	newUv2 = uv2;

	while (true)
	{
		if ((code1 == 0) && (code2 == 0))
		{
			// if both endpoints lie within rectangle
			accept = true;
			newP1 = p1;
			newP2 = p2;
			newUv1 = uv1;
			newUv2 = uv2;
			break;
		}
		else if (code1 & code2)
		{
			// if both endpoints are outside rectangle,
			// in same region
			break;
		}
		else
		{
			// some segment of line lies within the
			// rectangle
			i32 code_out = 0;
			f32 x = 0, y = 0;
			Point uv = uv1;

			// at least one endpoint is outside the
			// rectangle, pick it.
			if (code1 != 0)
				code_out = code1;
			else
				code_out = code2;

			// find intersection point;
			// using formulas y = y1 + slope * (x - x1),
			// x = x1 + (1 / slope) * (y - y1)
			if (code_out & LineClipBit::Top)
			{
				// point is above the clip rectangle
				auto t = (rect.bottom() - p1.y) / (p2.y - p1.y);
				x = p1.x + (p2.x - p1.x) * t;
				y = rect.bottom();
				uv = uv1 + (uv2 - uv1) * t;
			}
			else if (code_out & LineClipBit::Bottom)
			{
				// point is below the rectangle
				auto t = (rect.top() - p1.y) / (p2.y - p1.y);
				x = p1.x + (p2.x - p1.x) * t;
				y = rect.top();
				uv = uv1 + (uv2 - uv1) * t;
			}
			else if (code_out & LineClipBit::Right)
			{
				// point is to the right of rectangle
				auto t = (rect.right() - p1.x) / (p2.x - p1.x);
				y = p1.y + (p2.y - p1.y) * t;
				x = rect.right();
				uv = uv1 + (uv2 - uv1) * t;
			}
			else if (code_out & LineClipBit::Left)
			{
				// point is to the left of rectangle
				auto t = (rect.left() - p1.x) / (p2.x - p1.x);
				y = p1.y + (p2.y - p1.y) * t;
				x = rect.left();
				uv = uv1 + (uv2 - uv1) * t;
			}

			// now intersection point x,y is found
			// we replace point outside rectangle
			// by intersection point
			if (code_out == code1)
			{
				newP1.x = x;
				newP1.y = y;
				newUv1 = uv;
				code1 = computeLineClipCode(newP1, rect);
			}
			else
			{
				newP2.x = x;
				newP2.y = y;
				newUv2 = uv;
				code2 = computeLineClipCode(newP2, rect);
			}
		}
	}

	return accept;
}

static void clipLeft(const Rect& rect, Point* inPoints, Point* inUvPoints, Rgba32* inColors, u32 inCount, Point* outPoints, Point* outUvPoints, Rgba32* outColors, u32& outCount)
{
	Point* pp1;
	Point* pp2;
	Point* uvpp1;
	Point* uvpp2;
	Rgba32* cpp1;
	Rgba32* cpp2;

	for (u32 i = 0; i < inCount; i++)
	{
		if (i == inCount - 1)
		{
			pp1 = &inPoints[i];
			pp2 = &inPoints[0];
			uvpp1 = &inUvPoints[i];
			uvpp2 = &inUvPoints[0];
			cpp1 = &inColors[i];
			cpp2 = &inColors[0];
		}
		else
		{
			pp1 = &inPoints[i];
			pp2 = &inPoints[i + 1];
			uvpp1 = &inUvPoints[i];
			uvpp2 = &inUvPoints[i + 1];
			cpp1 = &inColors[i];
			cpp2 = &inColors[i + 1];
		}

		const Point& p1 = *pp1;
		const Point& p2 = *pp2;
		const Point& uvp1 = *uvpp1;
		const Point& uvp2 = *uvpp2;
		const Color cp1 = *cpp1;
		const Color cp2 = *cpp2;

		// inside
		if (p1.x >= rect.x && p2.x >= rect.x)
		{
			outUvPoints[outCount] = uvp2;
			outColors[outCount] = cp2;
			outPoints[outCount++] = p2;
		}

		// exit
		if (p1.x >= rect.x && p2.x < rect.x)
		{
			// point is to the left of rectangle
			auto t = (rect.x - p1.x) / (p2.x - p1.x);
			auto y = p1.y + (p2.y - p1.y) * t;
			auto x = rect.x;
			outUvPoints[outCount] = uvp1 + (uvp2 - uvp1) * t;
			outColors[outCount] = cp1 + (cp2 - cp1) * t;
			outPoints[outCount++] = { x, y };
		}

		// enter
		if (p1.x < rect.x && p2.x >= rect.x)
		{
			// point is to the left of rectangle
			auto t = (rect.x - p1.x) / (p2.x - p1.x);
			auto y = p1.y + (p2.y - p1.y) * t;
			auto x = rect.x;
			outUvPoints[outCount] = uvp1 + (uvp2 - uvp1) * t;
			outUvPoints[outCount + 1] = uvp2;
			outColors[outCount] = cp1 + (cp2 - cp1) * t;
			outColors[outCount + 1] = cp2;
			outPoints[outCount++] = { x, y };
			outPoints[outCount++] = p2;
		}
	}
}

static void clipRight(const Rect& rect, Point* inPoints, Point* inUvPoints, Rgba32* inColors, u32 inCount, Point* outPoints, Point* outUvPoints, Rgba32* outColors, u32& outCount)
{
	Point* pp1;
	Point* pp2;
	Point* uvpp1;
	Point* uvpp2;
	Rgba32* cpp1;
	Rgba32* cpp2;

	for (u32 i = 0; i < inCount; i++)
	{
		if (i == inCount - 1)
		{
			pp1 = &inPoints[i];
			pp2 = &inPoints[0];
			uvpp1 = &inUvPoints[i];
			uvpp2 = &inUvPoints[0];
			cpp1 = &inColors[i];
			cpp2 = &inColors[0];
		}
		else
		{
			pp1 = &inPoints[i];
			pp2 = &inPoints[i + 1];
			uvpp1 = &inUvPoints[i];
			uvpp2 = &inUvPoints[i + 1];
			cpp1 = &inColors[i];
			cpp2 = &inColors[i + 1];
		}

		const Point& p1 = *pp1;
		const Point& p2 = *pp2;
		const Point& uvp1 = *uvpp1;
		const Point& uvp2 = *uvpp2;
		const Color cp1 = *cpp1;
		const Color cp2 = *cpp2;

		// inside
		if (p1.x <= rect.right() && p2.x <= rect.right())
		{
			outUvPoints[outCount] = uvp2;
			outColors[outCount] = cp2;
			outPoints[outCount++] = p2;
		}

		// exit
		if (p1.x <= rect.right() && p2.x > rect.right())
		{
			// point is to the right of rectangle
			auto t = (rect.right() - p1.x) / (p2.x - p1.x);
			auto y = p1.y + (p2.y - p1.y) * t;
			auto x = rect.right();
			outUvPoints[outCount] = uvp1 + (uvp2 - uvp1) * t;
			outColors[outCount] = cp1 + (cp2 - cp1) * t;
			outPoints[outCount++] = { x, y };
		}

		// enter
		if (p1.x > rect.right() && p2.x <= rect.right())
		{
			// point is to the right of rectangle
			auto t = (rect.right() - p1.x) / (p2.x - p1.x);
			auto y = p1.y + (p2.y - p1.y) * t;
			auto x = rect.right();
			outUvPoints[outCount] = uvp1 + (uvp2 - uvp1) * t;
			outUvPoints[outCount + 1] = uvp2;
			outColors[outCount] = cp1 + (cp2 - cp1) * t;
			outColors[outCount + 1] = cp2;
			outPoints[outCount++] = { x, y };
			outPoints[outCount++] = p2;
		}
	}
}

static void clipTop(const Rect& rect, Point* inPoints, Point* inUvPoints, Rgba32* inColors, u32 inCount, Point* outPoints, Point* outUvPoints, Rgba32* outColors, u32& outCount)
{
	Point* pp1;
	Point* pp2;
	Point* uvpp1;
	Point* uvpp2;
	Rgba32* cpp1;
	Rgba32* cpp2;

	for (u32 i = 0; i < inCount; i++)
	{
		if (i == inCount - 1)
		{
			pp1 = &inPoints[i];
			pp2 = &inPoints[0];
			uvpp1 = &inUvPoints[i];
			uvpp2 = &inUvPoints[0];
			cpp1 = &inColors[i];
			cpp2 = &inColors[0];
		}
		else
		{
			pp1 = &inPoints[i];
			pp2 = &inPoints[i + 1];
			uvpp1 = &inUvPoints[i];
			uvpp2 = &inUvPoints[i + 1];
			cpp1 = &inColors[i];
			cpp2 = &inColors[i + 1];
		}

		const Point& p1 = *pp1;
		const Point& p2 = *pp2;
		const Point& uvp1 = *uvpp1;
		const Point& uvp2 = *uvpp2;
		const Color cp1 = *cpp1;
		const Color cp2 = *cpp2;

		// inside
		if (p1.y >= rect.top() && p2.y >= rect.top())
		{
			outUvPoints[outCount] = uvp2;
			outColors[outCount] = cp2;
			outPoints[outCount++] = p2;
		}

		// exit
		if (p1.y >= rect.top() && p2.y < rect.top())
		{
			// point is above the clip rectangle
			auto  t = (rect.top() - p1.y) / (p2.y - p1.y);
			auto x = p1.x + (p2.x - p1.x) * t;
			auto y = rect.top();
			outUvPoints[outCount] = uvp1 + (uvp2 - uvp1) * t;
			outColors[outCount] = cp1 + (cp2 - cp1) * t;
			outPoints[outCount++] = { x, y };
		}

		// enter
		if (p1.y < rect.top() && p2.y >= rect.top())
		{
			// point is above the clip rectangle
			auto t = (rect.top() - p1.y) / (p2.y - p1.y);
			auto x = p1.x + (p2.x - p1.x) * t;
			auto y = rect.top();
			outUvPoints[outCount] = uvp1 + (uvp2 - uvp1) * t;
			outUvPoints[outCount + 1] = uvp2;
			outColors[outCount] = cp1 + (cp2 - cp1) * t;
			outColors[outCount + 1] = cp2;
			outPoints[outCount++] = { x, y };
			outPoints[outCount++] = p2;
		}
	}
}

static void clipBottom(const Rect& rect, Point* inPoints, Point* inUvPoints, Rgba32* inColors, u32 inCount, Point* outPoints, Point* outUvPoints, Rgba32* outColors, u32& outCount)
{
	Point* pp1;
	Point* pp2;
	Point* uvpp1;
	Point* uvpp2;
	Rgba32* cpp1;
	Rgba32* cpp2;

	for (u32 i = 0; i < inCount; i++)
	{
		if (i == inCount - 1)
		{
			pp1 = &inPoints[i];
			pp2 = &inPoints[0];
			uvpp1 = &inUvPoints[i];
			uvpp2 = &inUvPoints[0];
			cpp1 = &inColors[i];
			cpp2 = &inColors[0];
		}
		else
		{
			pp1 = &inPoints[i];
			pp2 = &inPoints[i + 1];
			uvpp1 = &inUvPoints[i];
			uvpp2 = &inUvPoints[i + 1];
			cpp1 = &inColors[i];
			cpp2 = &inColors[i + 1];
		}

		const Point& p1 = *pp1;
		const Point& p2 = *pp2;
		const Point& uvp1 = *uvpp1;
		const Point& uvp2 = *uvpp2;
		const Color cp1 = *cpp1;
		const Color cp2 = *cpp2;

		// inside
		if (p1.y <= rect.bottom() && p2.y <= rect.bottom())
		{
			outUvPoints[outCount] = uvp2;
			outColors[outCount] = cp2;
			outPoints[outCount++] = p2;
		}

		// exit
		if (p1.y <= rect.bottom() && p2.y > rect.bottom())
		{
			// point is below the rectangle
			auto t = (rect.bottom() - p1.y) / (p2.y - p1.y);
			auto x = p1.x + (p2.x - p1.x) * t;
			auto y = rect.bottom();
			outUvPoints[outCount] = uvp1 + (uvp2 - uvp1) * t;
			outColors[outCount] = cp1 + (cp2 - cp1) * t;
			outPoints[outCount++] = { x, y };
		}

		// enter
		if (p1.y > rect.bottom() && p2.y <= rect.bottom())
		{
			// point is below the rectangle
			auto t = (rect.bottom() - p1.y) / (p2.y - p1.y);
			auto x = p1.x + (p2.x - p1.x) * t;
			auto y = rect.bottom();
			outUvPoints[outCount] = uvp1 + (uvp2 - uvp1) * t;
			outUvPoints[outCount + 1] = uvp2;
			outColors[outCount] = cp1 + (cp2 - cp1) * t;
			outColors[outCount + 1] = cp2;
			outPoints[outCount++] = { x, y };
			outPoints[outCount++] = p2;
		}
	}
}

static bool clipTriangleToRect(
	const Point& p1, const Point& p2, const Point& p3,
	const Point& uv1, const Point& uv2, const Point& uv3,
	const Rgba32 c1, const Rgba32 c2, const Rgba32 c3,
	const Rect& rect,
	Point* outPoints, Point* outUvPoints, Rgba32* outColors, u32& outCount)
{
	outCount = 0;
	auto clip1 = computeLineClipCode(p1, rect);
	auto clip2 = computeLineClipCode(p2, rect);
	auto clip3 = computeLineClipCode(p3, rect);

	if (clip1 == LineClipBit::Inside
		&& clip2 == LineClipBit::Inside
		&& clip3 == LineClipBit::Inside)
	{
		outPoints[0] = p1;
		outPoints[1] = p2;
		outPoints[2] = p3;
		outUvPoints[0] = uv1;
		outUvPoints[1] = uv2;
		outUvPoints[2] = uv3;
		outColors[0] = c1;
		outColors[1] = c2;
		outColors[2] = c3;
		outCount = 3;

		return true;
	}

	Point inPoints[] = {p1, p2, p3, Point(), Point(), Point(), Point(), Point(), Point(), Point(), Point(), Point() };
	Point inUvPoints[] = { uv1, uv2, uv3, Point(), Point(), Point(), Point(), Point(), Point(), Point(), Point(), Point() };
	Rgba32 inColors[] = { c1, c2, c3, 0, 0, 0, 0, 0, 0, 0, 0, 0 };
	u32 inCount = 3;

	outCount = 0;
	clipLeft(rect, inPoints, inUvPoints, inColors, inCount, outPoints, outUvPoints, outColors, outCount);
	inCount = 0;
	clipTop(rect, outPoints, outUvPoints, outColors, outCount, inPoints, inUvPoints, inColors, inCount);
	outCount = 0;
	clipRight(rect, inPoints, inUvPoints, inColors, inCount, outPoints, outUvPoints, outColors, outCount);
	inCount = 0;
	clipBottom(rect, outPoints, outUvPoints, outColors, outCount, inPoints, inUvPoints, inColors, inCount);

	for (u32 i = 0; i < inCount; i++)
	{
		outPoints[i] = inPoints[i];
		outUvPoints[i] = inUvPoints[i];
		outColors[i] = inColors[i];
	}

	outCount = inCount;

	return true;
}

DrawCmdLayerSplitter::DrawCmdLayerSplitter()
{}

DrawCmdLayerSplitter::~DrawCmdLayerSplitter()
{}

void DrawCmdLayerSplitter::clear()
{
	for (auto& layer : layers)
	{
		layer.clear();
	}

	currentLayerIndex = 0;
}

void DrawCmdLayerSplitter::split(u32 layerCount)
{
	auto prevCount = layers.size();

	if (layers.size() != layerCount)
	{
		layers.resize(layerCount);
	}

	for (size_t i = 0; i < layers.size(); i++)
	{
		layers[i].clear();
	}
}

void DrawCmdLayerSplitter::merge()
{
	if (layers.empty())
		return;

	setLayer(0);

	for (u32 i = 1; i < layers.size(); i++)
	{
		auto& layer = layers[i];
		layers[0].insert(layers[0].end(), layer.begin(), layer.end());
		layer.clear();
	}

	HUI_ASSERT(ctx->renderer.currentDrawCmdLayer);
	ctx->renderer.currentDrawCmdLayer->insert(ctx->renderer.currentDrawCmdLayer->end(), layers[0].begin(), layers[0].end());
}

void DrawCmdLayerSplitter::setLayer(u32 index)
{
	if (index == currentLayerIndex)
		return;

	HUI_ASSERT(ctx->renderer.currentDrawCmdLayer);
	layers[currentLayerIndex].swap(*ctx->renderer.currentDrawCmdLayer);
	currentLayerIndex = index;
	ctx->renderer.currentDrawCmdLayer->swap(layers[currentLayerIndex]);
}

Renderer::Renderer()
{}

Renderer::~Renderer()
{}

void Renderer::nativeWindowSetCurrent(HNativeWindow wnd)
{
	currentWindow = wnd;
	auto iter = windowContexts.find(wnd);

	if (iter == windowContexts.end())
	{
		windowContexts.insert({ wnd, NativeWindowRenderContext() });
		auto& wndCtx = windowContexts[wnd];
		wndCtx.textBuffer.resize(ctx->settings.textBufferMaxSize);
		wndCtx.pointBuffer.resize(ctx->settings.pointBufferMaxSize);
	}

	currentWindowContext = &windowContexts[wnd];
	currentDrawCmdLayer = &currentWindowContext->drawCmdLayers[(u32)currentWindowContext->currentDrawCmdLayer];
}

void Renderer::windowContextRemove(HNativeWindow wnd)
{
	auto iter = windowContexts.find(wnd);

	if (iter == windowContexts.end())
		return;

	if (currentWindow == wnd)
	{
		currentWindow = nullptr;
		currentWindowContext = nullptr;
		currentDrawCmdLayer = nullptr;
	}

	windowContexts.erase(iter);
}

void Renderer::executeDrawCommands(HNativeWindow wnd)
{
	//TODO: should these be per window ?
	if (disableRendering || skipRender)
		return;

	currentWindowContext = &windowContexts[wnd];
	currentTexture = nullptr;
	currentTextureWidth = 0;
	currentTextureHeight = 0;
	currentBatch = nullptr;
	currentWindowContext->batches.clear();
	vertexBufferData.drawVertexCount = 0;
	currentWindow = wnd;

	for (auto& layerCmds : currentWindowContext->drawCmdLayers)
	{
		for (auto& cmd : layerCmds)
		{
			switch (cmd.type)
			{
			case DrawCommand::Type::DrawImageBordered:
				drawImageBordered(cmd.data.drawImageBordered.image, cmd.data.drawImageBordered.border, cmd.data.drawImageBordered.rect, cmd.data.drawImageBordered.scale);
				break;
			case DrawCommand::Type::DrawQuad:
				drawQuad(cmd.data.drawQuad.image, cmd.data.drawQuad.corners[0], cmd.data.drawQuad.corners[1], cmd.data.drawQuad.corners[2], cmd.data.drawQuad.corners[3]);
				break;
			case DrawCommand::Type::DrawRect:
			{
				if (cmd.data.drawRect.texture && cmd.data.drawRect.texture != currentTexture)
				{
					addBatch();
					currentTexture = cmd.data.drawRect.texture;
				}

				if (clipRect(cmd.data.drawRect.rotated, cmd.data.drawRect.rect, cmd.data.drawRect.uvRect))
				{
					if (cmd.data.drawRect.rotated)
					{
						drawQuadRot90(cmd.data.drawRect.rect, cmd.data.drawRect.uvRect);
					}
					else
					{
						drawQuad(cmd.data.drawRect.rect, cmd.data.drawRect.uvRect);
					}
				}
				break;
			}
			case DrawCommand::Type::DrawText:
				computeSizeOrDrawText(cmd.data.drawText.text, cmd.data.drawText.rect, cmd.data.drawText.horizAlign, cmd.data.drawText.vertAlign, true, cmd.data.drawText.font ? cmd.data.drawText.font : currentFont, cmd.data.drawText.singleLineEllipsis, cmd.data.drawText.noWordWrap);
				break;
			case DrawCommand::Type::SetColor:
				currentColor = cmd.data.color;
				break;
			case DrawCommand::Type::SetFont:
				currentFont = cmd.data.font;
				break;
			case DrawCommand::Type::ClipRect:
				currentClipRect = cmd.data.clipRect;
				break;
			case DrawCommand::Type::SetTextStyle:
				currentTextStyle = cmd.data.textStyle;
				break;
			case DrawCommand::Type::SetLineStyle:
				currentLineStyle = cmd.data.lineStyle;
				break;
			case DrawCommand::Type::SetFillStyle:
				currentFillStyle = cmd.data.fillStyle;
				break;
			case DrawCommand::Type::DrawLine:
				currentColor = currentLineStyle.color;
				drawLine(cmd.data.drawLine.a, cmd.data.drawLine.b);
				break;
			case DrawCommand::Type::DrawPolyLine:
				currentColor = currentLineStyle.color;
				drawPolyLine(cmd.data.drawPolyLine.points, cmd.data.drawPolyLine.count, cmd.data.drawPolyLine.closed);
				break;
			case DrawCommand::Type::DrawSolidTriangle:
				drawTriangle(
					cmd.data.drawTriangle.p1,
					cmd.data.drawTriangle.p2,
					cmd.data.drawTriangle.p3,
					cmd.data.drawTriangle.uv1,
					cmd.data.drawTriangle.uv2,
					cmd.data.drawTriangle.uv3,
					cmd.data.drawTriangle.c1,
					cmd.data.drawTriangle.c2,
					cmd.data.drawTriangle.c3,
					cmd.data.drawTriangle.image);
				break;
			case DrawCommand::Type::DrawQuad4Colors:
				drawQuad4Colors(
					cmd.data.drawQuad4Colors.rect,
					cmd.data.drawQuad4Colors.uvRect.contract({ ctx->settings.whiteImageUvBorder, ctx->settings.whiteImageUvBorder }),
					cmd.data.drawQuad4Colors.topLeft,
					cmd.data.drawQuad4Colors.topRight,
					cmd.data.drawQuad4Colors.bottomRight,
					cmd.data.drawQuad4Colors.bottomLeft);
				break;
			case DrawCommand::Type::SetTexture:
				HUI_ASSERT(cmd.data.setTexture.texture);
				HUI_ASSERT(cmd.data.setTexture.width);
				HUI_ASSERT(cmd.data.setTexture.height);

				if (currentTexture != cmd.data.setTexture.texture && cmd.data.setTexture.texture)
				{
					currentTexture = cmd.data.setTexture.texture;
					currentTextureWidth = cmd.data.setTexture.width;
					currentTextureHeight = cmd.data.setTexture.height;
					addBatch();
				}
				break;
			case DrawCommand::Type::ClearBackground:
				ctx->settings.services.clearBackbuffer(cmd.data.color);
				break;
			case DrawCommand::Type::Callback:
				cmd.data.callback(currentWindow);
				break;
			default:
				break;
			}
		}

		layerCmds.clear();
	}

	auto& batches = currentWindowContext->batches;

	// terminate the vertex stream with a degenerate transparent triangle, so that the
	// real geometry is never the last primitive of the frame (some drivers/backends
	// drop the final triangle, which clipped the last glyph of the last drawn text)
	if (vertexBufferData.drawVertexCount > 0 && !batches.empty())
	{
		needToAddVertexCount(3);
		u32 firstDummyVertex = vertexBufferData.drawVertexCount;

		for (u32 i = 0; i < 3; i++)
		{
			vertexBufferData.vertices[firstDummyVertex + i].position = Point(0.0f, 0.0f);
			vertexBufferData.vertices[firstDummyVertex + i].uv = Point(0.0f, 0.0f);
			vertexBufferData.vertices[firstDummyVertex + i].color = 0;
		}

		vertexBufferData.drawVertexCount = firstDummyVertex + 3;
	}

	// recompute every batch range from its start index, a stale or short vertex count
	// would silently drop the tail of a batch
	for (u32 i = 0; i < batches.size(); i++)
	{
		u32 batchEnd = i + 1 < batches.size() ? batches[i + 1].startVertexIndex : vertexBufferData.drawVertexCount;

		batches[i].vertexCount = batchEnd > batches[i].startVertexIndex ? batchEnd - batches[i].startVertexIndex : 0;
	}

	HUI_ASSERT(batches.size());
	ctx->settings.services.draw(vertexBufferData.vertices.data(), vertexBufferData.drawVertexCount, batches.data(), batches.size());
}

void Renderer::cmdCallback(RenderCallback callback)
{
	DrawCommand cmd(DrawCommand::Type::Callback);

	cmd.data.callback = callback;
	addDrawCommand(cmd);
}

void Renderer::cmdClearBackground(const Rgba32 color)
{
	DrawCommand cmd(DrawCommand::Type::ClearBackground);

	cmd.data.color = color;
	addDrawCommand(cmd);
}

Rect Renderer::pushClipRect(const Rect& rect, bool clipToParent)
{
	auto oldRect = currentClipRect;
	currentWindowContext->clipRectStack.push_back(currentClipRect);
	auto newRect = clipToParent ? rect.clipInside(oldRect) : rect;
	currentClipRect = newRect;

	DrawCommand cmd(DrawCommand::Type::ClipRect);

	cmd.data.clipRect = currentClipRect;
	addDrawCommand(cmd);

	return newRect;
}

void Renderer::popClipRect()
{
	if (currentWindowContext->clipRectStack.empty())
	{
		return;
	}

	currentClipRect = currentWindowContext->clipRectStack.back();
	currentWindowContext->clipRectStack.pop_back();

	DrawCommand cmd(DrawCommand::Type::ClipRect);

	cmd.data.clipRect = currentClipRect;
	addDrawCommand(cmd);
}

void Renderer::setWindowSize(const Point& size)
{
	windowSize = size;
	currentClipRect = { 0, 0, windowSize.x, windowSize.y };
	ctx->settings.services.setViewport(windowSize, currentClipRect);
}

void Renderer::pushWindowDrawCmdLayer(DrawCmdLayerType type)
{
	HUI_ASSERT(currentWindowContext);
	currentWindowContext->drawCmdLayerTypeStack.push_back(currentWindowContext->currentDrawCmdLayer);
	currentWindowContext->currentDrawCmdLayer = type;
	currentDrawCmdLayer = &currentWindowContext->drawCmdLayers[(u32)type];
}

void Renderer::popWindowDrawCmdLayer()
{
	HUI_ASSERT(currentWindowContext);
	currentWindowContext->currentDrawCmdLayer = currentWindowContext->drawCmdLayerTypeStack.back();
	currentWindowContext->drawCmdLayerTypeStack.pop_back();
	currentDrawCmdLayer = &currentWindowContext->drawCmdLayers[(u32)currentWindowContext->currentDrawCmdLayer];
}

void Renderer::resetWindowContexts()
{
	for (auto& wc : windowContexts)
	{
		wc.second.batches.clear();
		wc.second.clipRectStack.clear();
		wc.second.currentDrawCmdLayer = DrawCmdLayerType::Normal;
		wc.second.pointBufferPosition = 0;
		wc.second.textBufferPosition = 0;
		wc.second.textBuffer.resize(ctx->settings.textBufferMaxSize);
		wc.second.pointBuffer.resize(ctx->settings.pointBufferMaxSize);

		for (auto& layer : wc.second.drawCmdLayers)
		{
			layer.clear();
		}
	}
}

void Renderer::clearFontReferences(Font* font)
{
	if (!font)
		return;

	if (currentFont == font)
		currentFont = nullptr;

	for (auto& contextEntry : windowContexts)
	{
		auto& context = contextEntry.second;

		for (auto& layer : context.drawCmdLayers)
		{
			for (auto& cmd : layer)
			{
				if (cmd.type == DrawCommand::Type::SetFont && cmd.data.font == font)
					cmd.data.font = nullptr;
				else if (cmd.type == DrawCommand::Type::DrawText && cmd.data.drawText.font == font)
					cmd.data.drawText.font = nullptr;
			}
		}
	}
}

void Renderer::begin()
{
	cmdSetTexture(
		ctx->theme->texture,
		ctx->theme->atlas.width,
		ctx->theme->atlas.height);
}

void Renderer::end()
{
}

void Renderer::cmdSetColor(const Rgba32 newColor)
{
	DrawCommand cmd(DrawCommand::Type::SetColor);

	currentColor = newColor;
	cmd.data.color = newColor;
	addDrawCommand(cmd);
}

void Renderer::cmdSetTexture(HTexture textureHandle, u32 width, u32 height)
{
	DrawCommand cmd(DrawCommand::Type::SetTexture);
	
	HUI_ASSERT(textureHandle);
	HUI_ASSERT(width);
	HUI_ASSERT(height);
	cmd.data.setTexture.texture = textureHandle;
	cmd.data.setTexture.width = width;
	cmd.data.setTexture.height = height;
	currentTexture = textureHandle;
	currentTextureWidth = width;
	currentTextureHeight = height;
	addDrawCommand(cmd);
}

void Renderer::cmdSetFont(Font* font)
{
	HUI_ASSERT(font);

	DrawCommand cmd(DrawCommand::Type::SetFont);

	cmd.data.font = font;
	currentFont = font;
	addDrawCommand(cmd);
}

void Renderer::cmdSetTextUnderline(bool underline)
{
	DrawCommand cmd(DrawCommand::Type::SetTextStyle);

	currentTextStyle.underline = underline;
	cmd.data.textStyle = currentTextStyle;
	addDrawCommand(cmd);
}

void Renderer::cmdSetTextBackfill(bool backfill)
{
	DrawCommand cmd(DrawCommand::Type::SetTextStyle);

	currentTextStyle.backFill = backfill;
	cmd.data.textStyle = currentTextStyle;
	addDrawCommand(cmd);
}

void Renderer::cmdSetTextBackfillColor(const Rgba32 color)
{
	DrawCommand cmd(DrawCommand::Type::SetTextStyle);

	currentTextStyle.backFillColor = color;
	cmd.data.textStyle = currentTextStyle;
	addDrawCommand(cmd);
}

void Renderer::cmdSetLineStyle(const LineStyle& style)
{
	DrawCommand cmd(DrawCommand::Type::SetLineStyle);

	currentLineStyle = cmd.data.lineStyle = style;
	addDrawCommand(cmd);
}

void Renderer::cmdSetFillStyle(const FillStyle& style)
{
	DrawCommand cmd(DrawCommand::Type::SetFillStyle);

	currentFillStyle = cmd.data.fillStyle = style;
	addDrawCommand(cmd);
}

void Renderer::cmdDrawImage(Image* image, const Point& position, f32 scale)
{
	if (!image)
		return;

	DrawCommand cmd(DrawCommand::Type::DrawRect);

	cmd.data.drawRect.rect = Rect(position.x, position.y, image->rect.width * scale, image->rect.height * scale);
	cmd.data.drawRect.uvRect = image->uvRect;
	cmd.data.drawRect.rotated = image->rotated;
	cmd.data.drawRect.texture = 0;
	addDrawCommand(cmd);
}

void Renderer::cmdDrawImage(Image* image, const Rect& rect)
{
	if (!image)
		return;

	DrawCommand cmd(DrawCommand::Type::DrawRect);

	cmd.data.drawRect.rect = rect;
	cmd.data.drawRect.uvRect = image->uvRect;
	cmd.data.drawRect.rotated = image->rotated;
	cmd.data.drawRect.texture = 0;
	addDrawCommand(cmd);
}

void Renderer::cmdDrawImage(Image* image, const Rect& rect, const Rect& uvRect)
{
	if (!image)
		return;

	DrawCommand cmd(DrawCommand::Type::DrawRect);

	cmd.data.drawRect.rect = rect;
	cmd.data.drawRect.uvRect = uvRect;
	cmd.data.drawRect.rotated = image->rotated;
	cmd.data.drawRect.texture = 0;
	addDrawCommand(cmd);
}

void Renderer::cmdDrawQuad(Image* image, const Point& p1, const Point& p2, const Point& p3, const Point& p4)
{
	if (!image)
		return;

	DrawCommand cmd(DrawCommand::Type::DrawQuad);

	cmd.data.drawQuad.corners[0] = p1;
	cmd.data.drawQuad.corners[1] = p2;
	cmd.data.drawQuad.corners[2] = p3;
	cmd.data.drawQuad.corners[3] = p4;
	cmd.data.drawQuad.image = image;
	addDrawCommand(cmd);
}

void Renderer::cmdDrawImageBordered(Image* image, u32 border, const Rect& rect, f32 scale)
{
	if (!image)
		return;

	DrawCommand cmd(DrawCommand::Type::DrawImageBordered);

	cmd.data.drawImageBordered.rect = rect;
	cmd.data.drawImageBordered.image = image;
	cmd.data.drawImageBordered.border = border;
	cmd.data.drawImageBordered.scale = scale;
	addDrawCommand(cmd);
}

void Renderer::cmdDrawImageScaledAligned(Image* image, const Rect& rect, HAlignType halign, VAlignType valign, f32 scale)
{
	if (!image)
		return;

	f32 newWidth = image->rect.width * scale;
	f32 newHeight = image->rect.height * scale;
	Rect newRect = { rect.x, rect.y, newWidth, newHeight };

	switch (halign)
	{
	case hui::HAlignType::Left:
		break;
	case hui::HAlignType::Right:
		newRect.x = rect.right() - newWidth;
		break;
	case hui::HAlignType::Center:
		newRect.x = newRect.x + (rect.width - newWidth) / 2.0f;
		break;
	default:
		break;
	}

	switch (valign)
	{
	case hui::VAlignType::Top:
		break;
	case hui::VAlignType::Bottom:
		newRect.y = rect.bottom() - newHeight;
		break;
	case hui::VAlignType::Center:
		newRect.y = newRect.y + (rect.height - newHeight) / 2.0f;
		break;
	default:
		break;
	}

	cmdDrawImage(image, newRect);
}

void Renderer::cmdDrawImageTiled(Image* image, const Rect& destRect, const Point& offset, const Point& scale)
{
    if (!image)
        return;

    f32 imageWidth = image->rect.width * scale.x;
    f32 imageHeight = image->rect.height * scale.y;

    if (!(imageWidth > 0.0f) || !(imageHeight > 0.0f)
        || !(destRect.width > 0.0f) || !(destRect.height > 0.0f)
        || !std::isfinite(imageWidth) || !std::isfinite(imageHeight)
        || !std::isfinite(destRect.x) || !std::isfinite(destRect.y)
        || !std::isfinite(destRect.width) || !std::isfinite(destRect.height)
        || !std::isfinite(offset.x) || !std::isfinite(offset.y))
        return;

    // normalize offset into [0, imageWidth) / [0, imageHeight)
    f32 ox = fmodf(offset.x, imageWidth);
    f32 oy = fmodf(offset.y, imageHeight);
    if (ox < 0) ox += imageWidth;
    if (oy < 0) oy += imageHeight;

    // start tiling so pattern is shifted by offset
    f64 startX = (f64)destRect.x - ox;
    f64 startY = (f64)destRect.y - oy;
    f64 tileCountXf = std::ceil(((f64)destRect.width + (f64)ox) / (f64)imageWidth);
    f64 tileCountYf = std::ceil(((f64)destRect.height + (f64)oy) / (f64)imageHeight);

    if (!(tileCountXf > 0.0) || !(tileCountYf > 0.0)
        || !std::isfinite(tileCountXf) || !std::isfinite(tileCountYf)
        || tileCountXf > (f64)(std::numeric_limits<u32>::max)()
        || tileCountYf > (f64)(std::numeric_limits<u32>::max)())
        return;

    u32 tileCountX = (u32)tileCountXf;
    u32 tileCountY = (u32)tileCountYf;

    for (u32 iy = 0; iy < tileCountY; iy++)
    {
        f32 y = (f32)(startY + (f64)iy * imageHeight);

        for (u32 ix = 0; ix < tileCountX; ix++)
        {
            f32 x = (f32)(startX + (f64)ix * imageWidth);

            // full tile rect (may extend outside destRect)
            Rect tileRect = { x, y, imageWidth, imageHeight };

            // compute intersection with destRect -> this is the visible portion we need to draw
            Rect visibleRect = tileRect.clipInside(destRect);

            if (visibleRect.width <= 0.0f || visibleRect.height <= 0.0f)
                continue;

            // compute UV mapping for visibleRect.
            // tileRect maps to the whole image UV; visibleRect is an offset sub-rect of tileRect.
            // compute fraction of tile that is visible on each axis
            f32 visOffsetX = visibleRect.x - tileRect.x; // pixels into the tile
            f32 visOffsetY = visibleRect.y - tileRect.y;
            f32 visW = visibleRect.width;
            f32 visH = visibleRect.height;

            // base UV for the tile (full tile)
            f32 u0 = image->uvRect.x;
            f32 v0 = image->uvRect.y;
            f32 uScale = image->uvRect.width / imageWidth;
            f32 vScale = image->uvRect.height / imageHeight;

            Rect tileUvRect = {
                u0 + visOffsetX * uScale,
                v0 + visOffsetY * vScale,
                visW * uScale,
                visH * vScale
            };

            // issue clipped tile using computed UVs
            cmdDrawImage(image, visibleRect, tileUvRect);
        }
    }
}

void Renderer::cmdDrawRectangle(const Rect& rect)
{
	Point pts[4] = {
		rect.topLeft(),
		rect.topRight(),
		rect.bottomRight(),
		rect.bottomLeft()
	};

	cmdDrawPolyLine(pts, 4, true);
}

void Renderer::cmdDrawFilledRectangle(const Rect& rect)
{
	auto image = ctx->theme->whiteImage;
	auto uvRect = image->uvRect;
	uvRect = uvRect.contract(ctx->settings.whiteImageUvBorder);
	cmdDrawImage(image, rect, uvRect);
}

void Renderer::cmdDrawRectangle4Colors(const Rect& rect, const Rgba32 topLeft, const Rgba32 topRight, const Rgba32 bottomRight, const Rgba32 bottomLeft)
{
	DrawCommand cmd(DrawCommand::Type::DrawQuad4Colors);

	cmd.data.drawQuad4Colors.rect = rect;
	cmd.data.drawQuad4Colors.uvRect = ctx->theme->whiteImage->uvRect.contract({ ctx->settings.whiteImageUvBorder, ctx->settings.whiteImageUvBorder });
	cmd.data.drawQuad4Colors.image = ctx->theme->whiteImage;
	cmd.data.drawQuad4Colors.bottomLeft = bottomLeft;
	cmd.data.drawQuad4Colors.bottomRight = bottomRight;
	cmd.data.drawQuad4Colors.topLeft = topLeft;
	cmd.data.drawQuad4Colors.topRight = topRight;
	addDrawCommand(cmd);
}

void Renderer::cmdDrawLine(const Point& a, const Point& b)
{
	DrawCommand cmd(DrawCommand::Type::DrawLine);

	cmd.data.drawLine.a = a;
	cmd.data.drawLine.b = b;
	addDrawCommand(cmd);
}

void Renderer::cmdDrawPolyLine(const Point* points, u32 pointCount, bool closed)
{
	if (!points || pointCount < 2)
		return;

	auto& pointBuffer = currentWindowContext->pointBuffer;
	u32 position = currentWindowContext->pointBufferPosition;

	// the buffer cannot be grown, stored command pointers would dangle
	if (position >= (u32)pointBuffer.size())
		return;

	u32 count = std::min(pointCount, (u32)pointBuffer.size() - position);

	DrawCommand cmd(DrawCommand::Type::DrawPolyLine);

	cmd.data.drawPolyLine.count = count;
	cmd.data.drawPolyLine.closed = closed;
	cmd.data.drawPolyLine.points = pointBuffer.data() + position;
	memcpy(pointBuffer.data() + position, points, count * sizeof(Point));
	currentWindowContext->pointBufferPosition += count;
	addDrawCommand(cmd);
}

void Renderer::cmdDrawSolidTriangle(const Point& p1, const Point& p2, const Point& p3, const Rgba32 c1, const Rgba32 c2, const Rgba32 c3)
{
	DrawCommand cmd(DrawCommand::Type::DrawSolidTriangle);

	cmd.data.drawTriangle.p1 = p1;
	cmd.data.drawTriangle.p2 = p2;
	cmd.data.drawTriangle.p3 = p3;
	auto uvRc = ctx->theme->whiteImage->uvRect;
	uvRc = uvRc.contract(ctx->settings.whiteImageUvBorder);
	cmd.data.drawTriangle.uv1 = uvRc.topLeft();
	cmd.data.drawTriangle.uv2 = uvRc.topRight();
	cmd.data.drawTriangle.uv3 = uvRc.bottomRight();
	cmd.data.drawTriangle.c1 = c1;
	cmd.data.drawTriangle.c2 = c2;
	cmd.data.drawTriangle.c3 = c3;
	cmd.data.drawTriangle.image = ctx->theme->whiteImage;
	addDrawCommand(cmd);
}

FontTextSize Renderer::computeSizeOrDrawText(
	const char* text,
	const Rect& rect,
	HAlignType horizAlign,
	VAlignType vertAlign,
	bool doDraw,
	Font* font,
	bool singleLineEllipsis,
	bool noWordWrap)
{
	if (!text || !strcmp(text, ""))
	{
		return FontTextSize();
	}

	Utf32String uniText;

	ctx->settings.services.utf8To32(text, uniText);

	return computeSizeOrDrawText(uniText.data(), (u32)uniText.size(), rect, horizAlign, vertAlign, doDraw, font, singleLineEllipsis, noWordWrap);
}

FontTextSize Renderer::computeSizeOrDrawText(
	const GlyphCode* const text,
	u32 size,
	const Rect& rect,
	HAlignType horizAlign,
	VAlignType vertAlign,
	bool doDraw,
	Font* font,
	bool singleLineEllipsis,
	bool noWordWrap)
{
	FontTextSize fsize;
	Font* fnt = font ? font : currentFont;

	if (!fnt || size == 0)
	{
		return fsize;
	}

	f32 spaceWidth = 0.0f;
	auto gSpace = fnt->getGlyph(' ');
	if (gSpace) spaceWidth = gSpace->advanceX;
	f32 tabWidth = spaceWidth * (f32)ctx->settings.tabSize;

	// helper: compute ellipsis width (prefer single U+2026 glyph, fall back to three dots)
	auto computeEllipsisWidth = [&](Font* ff) -> f32 {
		const GlyphCode uniEll = 0x2026;
		auto gEll = ff->getGlyph(uniEll);

		if (gEll)
			return gEll->advanceX;

		// fallback to three ASCII dots, include basic kerning conservatively
		auto gDot = ff->getGlyph((GlyphCode)'.');

		if (!gDot) return 0.0f;

		// approximate three dots advance (simple approximation)
		return gDot->advanceX * 3.0f;
	};

	// if singleLineEllipsis is requested, produce measurement/draw for exactly one line
	if (singleLineEllipsis)
	{
		// find end of first logical line (stop at \n or end)
		u32 lineEnd = 0;

		while (lineEnd < size && text[lineEnd] != '\n') ++lineEnd;

		// defensive: zero width rect -> nothing to draw
		if (rect.width <= 0.0f)
		{
			// still provide height for one line
			fsize.height = fnt->getMetrics().height;
			fsize.width = 0.0f;

			return fsize;
		}

		// measure the raw character prefix that fits when appending an ellipsis if truncated
		f32 ellWidth = computeEllipsisWidth(fnt);
		u32 lastChr = 0;
		f32 currWidth = 0.0f;
		u32 fitCount = 0;
		bool forceTruncationLogic = false;

		// 1. check if the entire line fits without truncation.
		{
			f32 w = 0.0f;
			u32 lChr = 0;

			for (u32 i = 0; i < lineEnd; ++i)
			{
				auto chr = text[i];
				auto glyph = fnt->getGlyph(chr);

				if (!glyph && chr != '\t') continue;

				auto kern = fnt->getKerning(lChr, chr);
				f32 adv = 0;

				if (chr == '\t')
				{
					adv = tabWidth;
				}
				else
				{
					adv = glyph->advanceX + kern;
				}

				w += adv;
				lChr = chr;
			}

			// tolerance for floating point precision issues
			if (w <= rect.width + 0.001f)
			{
				currWidth = w;
				fitCount = lineEnd;
			}
			else
			{
				forceTruncationLogic = true;
			}
		}

		if (forceTruncationLogic)
		{
			currWidth = 0.0f;
			fitCount = 0;
			lastChr = 0;
			bool broke = false;

			// determine the raw character prefix that can be drawn while leaving room for ellipsis if needed
			for (u32 i = 0; i < lineEnd; ++i)
			{
				auto chr = text[i];
				auto glyph = fnt->getGlyph(chr);

				if (!glyph && chr != '\t')
					continue;

				auto kern = fnt->getKerning(lastChr, chr);
				f32 adv = 0;

				if (chr == '\t')
				{
					adv = tabWidth;
				}
				else
				{
					adv = glyph->advanceX + kern;
				}

				bool hasMore = (i + 1 < lineEnd);
				f32 allowedWidth = hasMore ? (rect.width - ellWidth) : rect.width;

				if (allowedWidth < 0.0f)
					allowedWidth = 0.0f;

				if (currWidth + adv > allowedWidth + 0.001f)
				{
					broke = true;
					break;
				}

				currWidth += adv;
				lastChr = chr;
				fitCount = i + 1;
			}

			if (!broke)
				fitCount = lineEnd;
		}

		// decide final displayed width:
		bool didTruncate = fitCount < lineEnd;
		f32 displayedWidth = currWidth;

		if (didTruncate)
		{
			// if nothing fits but ellipsis fits, display only ellipsis
			if (fitCount == 0)
			{
				displayedWidth = std::min(ellWidth, rect.width);
			}
			else
			{
				displayedWidth = currWidth + ellWidth;
				if (displayedWidth > rect.width) displayedWidth = rect.width;
			}
		}
		else
		{
			// no truncation, displayedWidth is full measured width (currWidth) but ensure not exceeding rect
			if (displayedWidth > rect.width) displayedWidth = rect.width;
		}

		// fill FontTextSize results
		fsize.width = displayedWidth;
		fsize.height = fnt->getMetrics().height;
		fsize.maxLength = fitCount;

		// draw pass: draw the single aligned line with optional ellipsis
		if (doDraw)
		{
			Point pos;

			// vertical align: place baseline based on requested vertAlign (single line)
			switch (vertAlign)
			{
			case hui::VAlignType::Top:
				pos.y = rect.y + fnt->getMetrics().ascender;
				break;
			case hui::VAlignType::Bottom:
				pos.y = rect.bottom() + fnt->getMetrics().descender;
				break;
			case hui::VAlignType::Center:
				pos.y = rect.y + (rect.height - fnt->getMetrics().height) * .5f + fnt->getMetrics().ascender;
				break;
			default:
				pos.y = rect.y + fnt->getMetrics().ascender;
				break;
			}

			// horizontal align based on displayedWidth (includes ellipsis if truncated)
			switch (horizAlign)
			{
			case hui::HAlignType::Left:
				pos.x = rect.x;
				break;
			case hui::HAlignType::Right:
				pos.x = rect.right() - displayedWidth;
				break;
			case hui::HAlignType::Center:
				pos.x = rect.x + (rect.width - displayedWidth) / 2.0f;
				break;
			default:
				pos.x = rect.x;
				break;
			}

			pos.x = round(pos.x);
			pos.y = round(pos.y);
			const f32 lineStartX = pos.x;

			// draw the fitted glyphs
			GlyphCode lastDrawChr = 0;
			for (u32 j = 0; j < fitCount; ++j)
			{
				auto chr = text[j];
				auto glyph = fnt->getGlyph(chr);
				auto img = fnt->getGlyphImage(chr);

				if (!glyph && chr != '\t') continue;
				auto kern = fnt->getKerning(lastDrawChr, chr);
				pos.x += kern;

				if (chr == '\t')
				{
					pos.x += tabWidth;
				}
				else
				{
					if (img) drawTextGlyph(img, { pos.x + glyph->bitmapLeft, pos.y - glyph->bitmapTop });
					pos.x += glyph->advanceX;
				}

				lastDrawChr = chr;
			}

			// draw ellipsis if truncated
			if (didTruncate)
			{
				const GlyphCode uniEll = 0x2026;
				auto gEll = fnt->getGlyph(uniEll);
				if (gEll && fnt->getGlyphImage(uniEll))
				{
					auto kern = fnt->getKerning(lastDrawChr, uniEll);
					pos.x += kern;
					drawTextGlyph(fnt->getGlyphImage(uniEll), { pos.x + gEll->bitmapLeft, pos.y - gEll->bitmapTop });
					// advance x not needed further
				}
				else
				{
					// fallback: draw up to three '.' glyphs as ellipsis
					auto gDot = fnt->getGlyph((GlyphCode)'.');
					auto imgDot = fnt->getGlyphImage((GlyphCode)'.');
					for (int d = 0; d < 3; ++d)
					{
						if (!gDot) break;
						auto kern = fnt->getKerning(lastDrawChr, (GlyphCode)'.');
						pos.x += kern;
						if (imgDot) drawTextGlyph(imgDot, { pos.x + gDot->bitmapLeft, pos.y - gDot->bitmapTop });
						pos.x += gDot->advanceX;
						lastDrawChr = (GlyphCode)'.';
					}
				}
			}

			if (currentTextStyle.underline)
			{
				auto image = ctx->theme->whiteImage;

				if (image)
				{
					Rect underlineRect(
						lineStartX,
						pos.y - fnt->getMetrics().underlinePosition,
						displayedWidth,
						fnt->getMetrics().underlineThickness);

					drawAtlasRegion(image->rotated, underlineRect, image->uvRect);
				}
			}
		}

		return fsize;
	}

	// measurement with wrapping (port of original Font::computeTextSize)
	u32 lastChr = 0;
	u32 lineCount = 1;
	f32 crtLineWidth = 0.0f;
	f32 crtWordWidth = 0.0f;
	u32 currentLineChars = 0;
	u32 longestLineChars = 0;
	u32 lastWordIndex = 0;
	u32 lineStart = 0;

	lines.clear();

	for (u32 i = 0; i < size; ++i)
	{
		auto chr = text[i];

		// explicit newline -> finish current line and start new one
		// skip newline handling if noWordWrap is enabled - treat as space instead
		if (!noWordWrap && chr == '\n')
		{
			// finalize this line
			f32 segmentWidth = crtLineWidth;
			u32 lineLen = i > lineStart ? i - lineStart : 0;
			lines.push_back({ lineStart, lineLen, segmentWidth });

			if (fsize.width < segmentWidth)
				fsize.width = segmentWidth;

			if (longestLineChars < lineLen)
				longestLineChars = lineLen;

			// reset for next line
			crtLineWidth = 0.0f;
			crtWordWidth = 0.0f;
			currentLineChars = 0;
			lastChr = 0;
			lastWordIndex = i + 1;
			lineStart = i + 1;
			++lineCount;
			continue;
		}
		else if (noWordWrap && chr == '\n')
		{
			// when noWordWrap is enabled, treat newlines as spaces
			chr = ' ';
		}

		auto glyph = fnt->getGlyph(chr);
		if (!glyph && chr != '\t')
			continue;

		// track word boundaries
		if (chr == ' ' || chr == '\t')
		{
			lastWordIndex = i + 1;
			crtWordWidth = 0.0f;
		}

		// compute advance including kerning with previous glyph on same line
		auto kern = fnt->getKerning(lastChr, chr);
		f32 glyphAdvance = 0;

		if (chr == '\t')
		{
			glyphAdvance = tabWidth;
		}
		else
		{
			glyphAdvance = glyph->advanceX + kern;
		}

		f32 projectedLineWidth = crtLineWidth + glyphAdvance;
		f32 projectedWordWidth = crtWordWidth + glyphAdvance;

		// wrapping when maxWidth specified (rect.width used as constraint)
		// skip wrapping if noWordWrap is enabled - render as single line
		if (!noWordWrap && projectedLineWidth > rect.width)
		{
			// if we are at start of line we must break inside word (force at least one glyph)
			if (currentLineChars == 0 || projectedWordWidth >= rect.width)
			{
				// find break position inside the word (from lastWordIndex to i)
				f32 wordSize = 0.0f;
				u32 breakPos = lastWordIndex;
				GlyphCode localLast = 0;

				for (u32 k = lastWordIndex; k <= i; ++k)
				{
					auto g2 = fnt->getGlyph(text[k]);
					if (!g2 && text[k] != '\t') continue;

					auto kern2 = fnt->getKerning(localLast, text[k]);
					f32 cw = 0;

					if (text[k] == '\t')
					{
						cw = tabWidth;
					}
					else
					{
						cw = g2->advanceX + kern2;
					}

					wordSize += cw;

					if (wordSize >= (f32)rect.width)
					{
						// break AFTER k so that we place glyphs up to k in this line
						breakPos = k + 1;
						break;
					}

					localLast = text[k];
				}

				// ensure we advance at least one glyph if breakPos didn't move
				if (breakPos <= lineStart)
					breakPos = lineStart + 1;

				// finalize current line [lineStart .. breakPos-1]
				u32 lineLen = breakPos > lineStart ? breakPos - lineStart : 0;

				// compute actual width for the pushed segment to contextUpdate fsize.width correctly
				f32 segmentWidth = 0.0f;
				GlyphCode segLast = 0;
				for (u32 k = lineStart; k < lineStart + lineLen && k < size; ++k)
				{
					auto g2 = fnt->getGlyph(text[k]);
					if (!g2 && text[k] != '\t') continue;
					auto kern2 = fnt->getKerning(segLast, text[k]);

					if (text[k] == '\t')
					{
						segmentWidth += tabWidth;
					}
					else
					{
						segmentWidth += g2->advanceX + kern2;
					}

					segLast = text[k];
				}

				lines.push_back({ lineStart, lineLen, segmentWidth });

				if (fsize.width < segmentWidth) fsize.width = segmentWidth;

				if (longestLineChars < lineLen) longestLineChars = lineLen;
				++lineCount;

				// start new line at breakPos
				crtLineWidth = 0.0f;
				crtWordWidth = 0.0f;
				currentLineChars = 0;
				lastChr = 0;
				lineStart = breakPos;
				lastWordIndex = breakPos;

				// advance lineStart to first non-space to avoid leading spaces
				while (lineStart < size && text[lineStart] == ' ')
					++lineStart;

				lastWordIndex = lineStart;

				// set iterator so loop will process lineStart next
				if (lineStart > 0) i = lineStart - 1;
				else i = lineStart;

				continue;
			}
			else
			{
				// move whole word to next line (only valid when there's already content on current line)
				// avoid pushing zero-length lines
				// previously we pushed `currentLineChars` which could include a partial word.
				// instead push only up to the last word boundary (lastWordIndex).
				u32 pushLen = 0;
				if (lastWordIndex > lineStart)
					pushLen = lastWordIndex - lineStart;

				if (pushLen > 0)
				{
					// compute actual width for the pushed segment (lineStart .. lineStart+pushLen-1)
					f32 segmentWidth = 0.0f;
					GlyphCode segLast = 0;
					for (u32 k = lineStart; k < lineStart + pushLen && k < size; ++k)
					{
						auto g2 = fnt->getGlyph(text[k]);
						if (!g2 && text[k] != '\t') continue;
						auto kern2 = fnt->getKerning(segLast, text[k]);

						if (text[k] == '\t')
						{
							segmentWidth += tabWidth;
						}
						else
						{
							segmentWidth += g2->advanceX + kern2;
						}

						segLast = text[k];
					}

					lines.push_back({ lineStart, pushLen, segmentWidth });

					if (fsize.width < segmentWidth) fsize.width = segmentWidth;

					if (longestLineChars < pushLen) longestLineChars = pushLen;
					++lineCount;
				}

				// start new line at lastWordIndex (skip leading spaces)
				crtLineWidth = 0.0f;
				crtWordWidth = 0.0f;
				currentLineChars = 0;
				lastChr = 0;

				u32 newStart = lastWordIndex;
				while (newStart < size && text[newStart] == ' ')
					++newStart;

				lineStart = newStart;
				lastWordIndex = newStart;

				if (lineStart > 0) i = lineStart - 1;
				else i = lineStart;

				continue;
			}
		}

		// accept glyph into current line
		crtLineWidth = projectedLineWidth;
		crtWordWidth = projectedWordWidth;
		++currentLineChars;
		lastChr = chr;

		// keep vertical metrics for centering
		if (glyph)
		{
			f32 top = glyph->bearingY;
			f32 bottom = -(glyph->pixelHeight - glyph->bearingY);
			f32 glyphHeight = fabs(top - bottom);

			if (fsize.maxGlyphHeight < glyphHeight) fsize.maxGlyphHeight = glyphHeight;
			if (fsize.maxBearingY < glyph->bearingY) fsize.maxBearingY = glyph->bearingY;
		}
	}

	// finalize last line
	if (fsize.width < crtLineWidth) fsize.width = crtLineWidth;
	u32 finalLineLen = size > lineStart ? size - lineStart : 0;
	lines.push_back({ lineStart, finalLineLen, crtLineWidth });

	// if text ends with a trailing newline, remove the artificially pushed empty line
	if (!noWordWrap && size > 0 && text[size - 1] == '\n')
	{
		if (lineCount > 0) --lineCount;
	}

	// finalize longest line char count with the last line
	if (longestLineChars < finalLineLen) longestLineChars = finalLineLen;

	// total height = number of lines * metrics.height
	fsize.height = (f32)lineCount * fnt->getMetrics().height;
	fsize.maxLength = longestLineChars;

	// draw pass (if requested) - iterate lines and draw glyphs per-line
	if (doDraw)
	{
		Point pos;
		const f32 lineHeight = fnt->getMetrics().height;

		switch (vertAlign)
		{
		case hui::VAlignType::Top:
			pos.y = rect.y + fnt->getMetrics().ascender;
			break;
		case hui::VAlignType::Bottom:
			pos.y = rect.bottom() + fnt->getMetrics().descender - (f32)(lineCount > 0 ? lineCount - 1 : 0) * lineHeight;
			break;
		case hui::VAlignType::Center:
			pos.y = rect.y + (rect.height - lineHeight * (f32)lineCount) * .5f + fnt->getMetrics().ascender;
			break;
		default:
			pos.y = rect.y;
			break;
		}

		pos.y = round(pos.y);
		const f32 underlineBaselineY = pos.y;

		for (size_t li = 0; li < lines.size(); ++li)
		{
			auto start = lines[li].start;
			auto len = lines[li].len;
			auto lineWidth = lines[li].width;

			switch (horizAlign)
			{
			case hui::HAlignType::Left:
				pos.x = rect.x;
				break;
			case hui::HAlignType::Right:
				pos.x = rect.right() - lineWidth;
				break;
			case hui::HAlignType::Center:
				pos.x = rect.x + (rect.width - lineWidth) / 2.0f;
				break;
			default:
				pos.x = rect.x;
				break;
			}

			pos.x = round(pos.x);
			const f32 startX = pos.x;

			// if the last line can be an empty line created by trailing newline, skip drawing glyphs for zero len
			if (len == 0)
			{
				pos.x = startX;
				pos.y += lineHeight;
				continue;
			}

			GlyphCode lastDrawChr = 0;

			// draw glyphs in the line
			for (u32 j = 0; j < len; ++j)
			{
				u32 idx = start + j;
				if (idx >= size) break;
				auto chr = text[idx];

				if (noWordWrap && chr == '\n')
					chr = ' ';

				auto glyph = fnt->getGlyph(chr);
				auto img = fnt->getGlyphImage(chr);

				if (!glyph && chr != '\t')
				{
					continue;
				}

				auto kern = fnt->getKerning(lastDrawChr, chr);
				pos.x += kern;

				if (chr == '\t')
				{
					pos.x += tabWidth;
				}
				else
				{
					if (img) drawTextGlyph(img, { pos.x + glyph->bitmapLeft, pos.y - glyph->bitmapTop });
					pos.x += glyph->advanceX;
				}

				lastDrawChr = chr;
			}

			// move to next line baseline
			pos.y += lineHeight;
		}

		// render underline (single continuous underline across computed width)
		if (currentTextStyle.underline)
		{
			auto image = ctx->theme->whiteImage;

			if (image)
			{
				f32 underlineX = rect.x;

				if (horizAlign == HAlignType::Right)
					underlineX = rect.right() - fsize.width;
				else if (horizAlign == HAlignType::Center)
					underlineX = rect.x + (rect.width - fsize.width) * 0.5f;

				// underline spans the whole measured width (max line width)
				Rect underlineRect(
					underlineX,
					underlineBaselineY - fnt->getMetrics().underlinePosition,
					fsize.width,
					fnt->getMetrics().underlineThickness);

				drawAtlasRegion(image->rotated, underlineRect, image->uvRect);
			}
		}
	}

	return fsize;
}

void Renderer::drawAtlasRegion(bool rotated, const Rect& rect, const Rect& uvRect)
{
	Rect newRect = rect, newUvRect = uvRect;

	if (!clipRect(rotated, newRect, newUvRect))
	{
		return;
	}

	if (rotated)
		drawQuadRot90(newRect, newUvRect);
	else
		drawQuad(newRect, newUvRect);
}

void Renderer::drawTextGlyph(Image* image, const Point& position)
{
	Rect rect = Rect(
		position.x,
		position.y,
		image->rect.width,
		image->rect.height);
	Rect uvRect = image->uvRect;

	if (!clipRect(image->rotated, rect, uvRect))
		return;

	if (image->rotated)
		drawQuadRot90(rect, uvRect);
	else
		drawQuad(rect, uvRect);
}

void Renderer::drawQuad(Image* image, const Point& p1, const Point& p2, const Point& p3, const Point& p4)
{
	drawTriangle(p1, p2, p3, image->uvRect.topLeft(), image->uvRect.topRight(), image->uvRect.bottomRight(), currentColor, currentColor, currentColor, image);
	drawTriangle(p1, p3, p4, image->uvRect.topLeft(), image->uvRect.bottomRight(), image->uvRect.bottomLeft(), currentColor, currentColor, currentColor, image);
}

void Renderer::drawQuad(const Rect& rect, const Rect& uvRect)
{
	needToAddVertexCount(6);

	u32 i = vertexBufferData.drawVertexCount;

	vertexBufferData.vertices[i].position = rect.topLeft();
	vertexBufferData.vertices[i].uv = uvRect.topLeft();
	vertexBufferData.vertices[i].color = currentColor;
	i++;

	vertexBufferData.vertices[i].position = rect.topRight();
	vertexBufferData.vertices[i].uv = uvRect.topRight();
	vertexBufferData.vertices[i].color = currentColor;
	i++;

	vertexBufferData.vertices[i].position = rect.bottomLeft();
	vertexBufferData.vertices[i].uv = uvRect.bottomLeft();
	vertexBufferData.vertices[i].color = currentColor;
	i++;

	// 2nd triangle
	vertexBufferData.vertices[i].position = rect.topRight();
	vertexBufferData.vertices[i].uv = uvRect.topRight();
	vertexBufferData.vertices[i].color = currentColor;
	i++;

	vertexBufferData.vertices[i].position = rect.bottomRight();
	vertexBufferData.vertices[i].uv = uvRect.bottomRight();
	vertexBufferData.vertices[i].color = currentColor;
	i++;

	vertexBufferData.vertices[i].position = rect.bottomLeft();
	vertexBufferData.vertices[i].uv = uvRect.bottomLeft();
	vertexBufferData.vertices[i].color = currentColor;
	i++;

	vertexBufferData.drawVertexCount = i;
	HUI_ASSERT(currentBatch);
	
	if (currentBatch) currentBatch->vertexCount += 6;
}

void Renderer::drawQuad4Colors(const Rect& rect, const Rect& uvRect, const Rgba32 colTopLeft, const Rgba32 colTopRight, const Rgba32 colBottomRight, const Rgba32 colBottomLeft)
{
	drawTriangle(rect.topLeft(), rect.topRight(), rect.bottomRight(),
		uvRect.topLeft(), uvRect.topRight(), uvRect.bottomRight(),
		colTopLeft, colTopRight, colBottomRight, ctx->theme->whiteImage);
	drawTriangle(rect.topLeft(), rect.bottomRight(), rect.bottomLeft(),
		uvRect.topLeft(), uvRect.bottomRight(), uvRect.bottomLeft(),
		colTopLeft, colBottomRight, colBottomLeft, ctx->theme->whiteImage);
}

void Renderer::drawQuadRot90(const Rect& rect, const Rect& uvRect)
{
	needToAddVertexCount(6);

	u32 i = vertexBufferData.drawVertexCount;
	Point t0(uvRect.topLeft());
	Point t1(uvRect.topRight());
	Point t2(uvRect.bottomRight());
	Point t3(uvRect.bottomLeft());

	// t3-------t0
	// |     /  |
	// |  /     |
	// t2-------t1

	vertexBufferData.vertices[i].position = rect.topLeft();
	vertexBufferData.vertices[i].uv = t3;
	vertexBufferData.vertices[i].color = currentColor;
	i++;

	vertexBufferData.vertices[i].position = rect.topRight();
	vertexBufferData.vertices[i].uv = t0;
	vertexBufferData.vertices[i].color = currentColor;
	i++;

	vertexBufferData.vertices[i].position = rect.bottomLeft();
	vertexBufferData.vertices[i].uv = t2;
	vertexBufferData.vertices[i].color = currentColor;
	i++;

	// 2nd triangle

	vertexBufferData.vertices[i].position = rect.topRight();
	vertexBufferData.vertices[i].uv = t0;
	vertexBufferData.vertices[i].color = currentColor;
	i++;

	vertexBufferData.vertices[i].position = rect.bottomRight();
	vertexBufferData.vertices[i].uv = t1;
	vertexBufferData.vertices[i].color = currentColor;
	i++;

	vertexBufferData.vertices[i].position = rect.bottomLeft();
	vertexBufferData.vertices[i].uv = t2;
	vertexBufferData.vertices[i].color = currentColor;
	i++;

	vertexBufferData.drawVertexCount = i;
	HUI_ASSERT(currentBatch);
	
	if (currentBatch)
		currentBatch->vertexCount += 6;
}

void Renderer::drawImageBordered(Image* image, u32 border, const Rect& rect, f32 scale)
{
	Rect screenRect = rect;

	screenRect.x = round(screenRect.x);
	screenRect.y = round(screenRect.y);
	screenRect.width = round(screenRect.width);
	screenRect.height = round(screenRect.height);

	HUI_ASSERT(image);
	HUI_ASSERT(currentTextureWidth);
	HUI_ASSERT(currentTextureHeight);

	if (screenRect.width < 1
		|| screenRect.height < 1
		|| !image
		|| !currentTextureWidth
		|| !currentTextureHeight)
	{
		return;
	}

	f32 borderW = border * scale;
	f32 borderH = border * scale;

	// resize border if rect is smaller than the border x 2
	if (screenRect.width < borderW * 2.f)
	{
		borderW = (f32)screenRect.width / 2.0f;
	}

	if (screenRect.height < borderH * 2.f)
	{
		borderH = (f32)screenRect.height / 2.0f;
	}

	//TODO: optimize this, maybe special shader for 9 cell?
	// compute the UV sizes for the border corners
	f32 fborder = (f32)border;
	f32 borderU = fborder / (f32)currentTextureWidth;
	f32 borderV = fborder / (f32)currentTextureHeight;
	// this is the double size, two borders used in computations
	f32 borderU2 = borderU * 2.0f;
	f32 borderV2 = borderV * 2.0f;

	Rect topLeftUV;
	Rect topMiddleUV;
	Rect topRightUV;
	Rect middleLeftUV;
	Rect middleCenterUV;
	Rect middleRightUV;
	Rect bottomLeftUV;
	Rect bottomMiddleUV;
	Rect bottomRightUV;

	if (!image->rotated)
	{
		topLeftUV = { image->uvRect.x, image->uvRect.y, borderU, borderV };
		topMiddleUV = { image->uvRect.x + borderU, image->uvRect.y, image->uvRect.width - borderU2, borderV };
		topRightUV = { image->uvRect.right() - borderU, image->uvRect.y, borderU, borderV };

		middleLeftUV = { image->uvRect.x, image->uvRect.y + borderV, borderU, image->uvRect.height - borderV2 };
		middleCenterUV = { image->uvRect.x + borderU, image->uvRect.y + borderV, image->uvRect.width - borderU2, image->uvRect.height - borderV2 };
		middleRightUV = { image->uvRect.right() - borderU, image->uvRect.y + borderV, borderU, image->uvRect.height - borderV2 };

		bottomLeftUV = { image->uvRect.x, image->uvRect.bottom() - borderV, borderU, borderV };
		bottomMiddleUV = { image->uvRect.x + borderU, image->uvRect.bottom() - borderV, image->uvRect.width - borderU2, borderV };
		bottomRightUV = { image->uvRect.right() - borderU, image->uvRect.bottom() - borderV, borderU, borderV };
	}
	else
	{
		auto texCoords = image->uvRect;

		topLeftUV = { texCoords.x, texCoords.bottom() - borderV, borderU, borderV };
		topMiddleUV = { texCoords.x, texCoords.y + borderV, borderU, texCoords.height - borderV2 };
		topRightUV = { texCoords.x, texCoords.y, borderU, borderV };

		middleLeftUV = { texCoords.x + borderU, texCoords.bottom() - borderV, texCoords.width - borderU2, borderV };
		middleCenterUV = { texCoords.x + borderU, texCoords.y + borderV, texCoords.width - borderU2, texCoords.height - borderV2 };
		middleRightUV = { texCoords.x + borderU, texCoords.y, texCoords.width - borderU2, borderV };

		bottomLeftUV = { texCoords.right() - borderU, texCoords.bottom() - borderV, borderU, borderV };
		bottomMiddleUV = { texCoords.right() - borderU, texCoords.y + borderV, borderU, texCoords.height - borderV2 };
		bottomRightUV = { texCoords.right() - borderU, texCoords.y, borderU, borderV };
	}

	f32 borderW2 = borderW * 2.0f;
	f32 borderH2 = borderH * 2.0f;

	Rect topLeft = { 0, 0, borderW, borderH };
	Rect topMiddle = { 0, 0, screenRect.width - borderW2, borderH };
	Rect topRight = { 0, 0, borderW, borderH };

	Rect middleLeft = { 0, 0, borderW, screenRect.height - borderH2 };
	Rect middleCenter = { 0, 0, screenRect.width - borderW2, screenRect.height - borderH2 };
	Rect middleRight = { 0, 0, borderW, screenRect.height - borderH2 };

	Rect bottomLeft = { 0, 0, borderW, borderH };
	Rect bottomMiddle = { 0, 0, screenRect.width - borderW2, borderH };
	Rect bottomRight = { 0, 0, borderW, borderH };

	// top row
	drawAtlasRegion(
		image->rotated,
		Rect(
			screenRect.x, screenRect.y,
			topLeft.width, topLeft.height),
		topLeftUV);
	drawAtlasRegion(
		image->rotated,
		Rect(
			screenRect.x + topLeft.width,
			screenRect.y,
			screenRect.width - topLeft.width - topRight.width,
			topMiddle.height),
		topMiddleUV);
	drawAtlasRegion(
		image->rotated,
		Rect(
			screenRect.right() - topRight.width,
			screenRect.y,
			topRight.width,
			topRight.height),
		topRightUV);

	// middle row

	{
		drawAtlasRegion(
			image->rotated,
			Rect(
				screenRect.x,
				screenRect.y + topLeft.height,
				middleLeft.width,
				screenRect.height - topLeft.height - bottomLeft.height),
			middleLeftUV);

		drawAtlasRegion(
			image->rotated,
			Rect(
				screenRect.x + topLeft.width,
				screenRect.y + topLeft.height,
				screenRect.width - middleLeft.width - middleRight.width,
				screenRect.height - topMiddle.height - bottomMiddle.height),
			middleCenterUV);

		drawAtlasRegion(
			image->rotated,
			Rect(
				screenRect.right() - middleRight.width,
				screenRect.y + topRight.height,
				middleRight.width,
				screenRect.height - topRight.height - bottomRight.height),
			middleRightUV);
	}

	// bottom row
	drawAtlasRegion(
		image->rotated,
		Rect(
			screenRect.x,
			screenRect.bottom() - bottomLeft.height,
			bottomLeft.width, bottomLeft.height),
		bottomLeftUV);
	drawAtlasRegion(
		image->rotated,
		Rect(
			screenRect.x + bottomLeft.width,
			screenRect.bottom() - bottomMiddle.height,
			screenRect.width - bottomLeft.width - bottomRight.width,
			bottomMiddle.height),
		bottomMiddleUV);
	drawAtlasRegion(
		image->rotated,
		Rect(
			screenRect.right() - bottomRight.width,
			screenRect.bottom() - bottomRight.height,
			bottomRight.width,
			bottomRight.height),
		bottomRightUV);
}

void Renderer::drawLine(const Point& a, const Point& b)
{
	// shift endpoints by half a pixel so the line center lands on a pixel center,
	// which keeps horizontal and vertical lines crisp without special casing them
	Point pts[] = { Point(a.x + 0.5f, a.y + 0.5f), Point(b.x + 0.5f, b.y + 0.5f) };
	drawPolyLine(pts, 2, false);
}

// true when the line style has a stipple pattern with a usable total size
static bool hasValidStipplePattern(const LineStyle& style)
{
	if (style.stipplePatternCount == 0
		|| style.stipplePatternCount > LineStyle::stipplePatternMaxCount)
	{
		return false;
	}

	f32 totalSize = 0;

	for (u32 j = 0; j < style.stipplePatternCount; j++)
	{
		if (!(style.stipplePattern[j] > 0.0f))
			return false;

		totalSize += style.stipplePattern[j];
	}

	return totalSize > 0.0f;
}

void Renderer::drawPolyLine(const Point* points, u32 pointCount, bool closed)
{
	if (!points || pointCount < 2)
		return;

	std::vector<Point> stippleLines;
	std::vector<bool> stippleLinesSkip;
	Point* pts = (Point*)points;
	bool useStipple = currentLineStyle.useStipple && hasValidStipplePattern(currentLineStyle);

	if (useStipple)
	{
		stippleLines.clear();
		stippleLinesSkip.clear();
		f32 remainder = 0;
		u32 oldJ = 0;
		bool skip = false;
		f32 totalsize = 0;

		for (u32 j = 0; j < currentLineStyle.stipplePatternCount; j++)
		{
			totalsize += currentLineStyle.stipplePattern[j];
		}

		f32 offs = fmodf(currentLineStyle.stipplePhase, totalsize);

		if (offs < 0.0f)
			offs += totalsize;
		f32 tot = 0;

		if (offs > 0.0f)
		{
			for (u32 j = 0; j < currentLineStyle.stipplePatternCount; j++)
			{
				// if its in this stipple cell
				if (offs >= tot && offs < (tot + currentLineStyle.stipplePattern[j]))
				{
					oldJ = j;
					remainder = (tot + currentLineStyle.stipplePattern[j]) - offs;
					break;
				}

				tot += currentLineStyle.stipplePattern[j];
				skip = !skip;
			}
		}

		bool bail = false;
		Point line;
		f32 totalLineLength;
		f32 currentLength;
		u32 idx;

		for (u32 i = 0; i < pointCount; i++)
		{
			if (stippleLines.empty() ||
				(stippleLines.size() && points[i] != stippleLines.back()))
			{
				stippleLines.push_back(points[i]);
				stippleLinesSkip.push_back(skip);
			}

			idx = i + 1;

			if (i == pointCount - 1)
			{
				if (!closed) break;
				idx = 0;
			}

			line = points[idx] - points[i];
			totalLineLength = line.getLength();

			bail = false;

			if (totalLineLength > 0.0f)
			{
				currentLength = remainder;
				remainder = 0.0f;
				u32 j = oldJ;
				bool partialFirstCell = currentLength > 0.0f;

				while (!bail)
				{
					f32 boundaryLength = currentLength + (partialFirstCell ? 0.0f : currentLineStyle.stipplePattern[j]);

					if (boundaryLength > totalLineLength)
					{
						oldJ = j;
						remainder = boundaryLength - totalLineLength;
						bail = true;
						break;
					}

					currentLength = boundaryLength;

					f32 t = currentLength / totalLineLength;
					Point pt = points[i] + line * t;

					if (stippleLines.empty()
						|| (stippleLines.size() && pt != stippleLines.back()))
					{
						stippleLines.push_back(pt);
						// toggle pattern skip for next segment
						skip = !skip;
						stippleLinesSkip.push_back(skip);
					}

					partialFirstCell = false;
					j = (j + 1) % currentLineStyle.stipplePatternCount;
				}
			}

			if (bail && ((i == pointCount - 2 && !closed) || (i == pointCount - 1 && closed)) )
			{
				break;
			}
		}

		// always add the final endpoint for open lines to ensure line reaches its destination
		// use current skip state (state for the last segment)
		if (!closed && (stippleLines.empty() || stippleLines.back() != points[pointCount - 1]))
		{
			stippleLines.push_back(points[pointCount - 1]);
			stippleLinesSkip.push_back(skip);
		}

		pts = stippleLines.data();
		pointCount = stippleLines.size();

		if (pointCount < 2)
			return;
	}

	Point d1;
	Point d2;
	Point n1;
	Point n2;
	Point lastP11, lastP12;
	Point lastN2;
	Point p11;
	Point p12;
	Point p21;
	Point p22;
	auto whiteImage = ctx->theme->whiteImage;
	const auto color = currentLineStyle.color;
	auto rcUv = whiteImage->uvRect;

	rcUv.x += ctx->settings.whiteImageUvBorder;
	rcUv.y += ctx->settings.whiteImageUvBorder;
	rcUv.width -= ctx->settings.whiteImageUvBorder * 2.0f;
	rcUv.height -= ctx->settings.whiteImageUvBorder * 2.0f;

	const auto uv11 = rcUv.topLeft();
	const auto uv12 = rcUv.topRight();
	const auto uv22 = rcUv.bottomRight();
	const auto uv21 = rcUv.bottomLeft();
	const bool lineAA = ctx->settings.lineAntiAliasing || currentLineStyle.useAntiAliasing;
	const f32 fringeWidth = lineAA ? ctx->settings.lineAntiAliasingSkirtWidthPixels : 0.0f;
	const f32 half = currentLineStyle.width * 0.5f;

	// lines up to lineTexMaxWidth sample a baked coverage texture that already contains the
	// solid core plus an anti-aliasing fringe of half a pixel per side, so the geometry only
	// needs to be one pixel wider than the line width
	Image* lineTex = nullptr;
	Point lineUv0;
	Point lineUv1;

	if (lineAA
		&& currentLineStyle.width >= 1.0f
		&& currentLineStyle.width <= (f32)lineTexMaxWidth
		&& ctx->theme->lineImage
		&& ctx->theme->lineImage->rect.width > 0.0f)
	{
		lineTex = ctx->theme->lineImage;

		const u32 row = (u32)(currentLineStyle.width + 0.5f);
		const f32 texWidth = (f32)ctx->theme->atlas.width;
		const f32 texHeight = (f32)ctx->theme->atlas.height;
		const f32 profileStart = lineTex->rect.x + (f32)lineTexPad;
		const f32 profileLength = (f32)(lineTexFringeTexels * 2 + row * lineTexSupersample);

		lineUv0 = Point(profileStart / texWidth, (lineTex->rect.y + (f32)row + 0.5f) / texHeight);
		lineUv1 = Point((profileStart + profileLength) / texWidth, lineUv0.y);
	}

	const f32 bodyHalf = lineTex ? half + 0.5f : half;
	const f32 minJointSinAngle = 0.0001f;
	const f32 miterLimit = currentLineStyle.miterLimit > 0.0f ? currentLineStyle.miterLimit : 4.0f;

	auto jointExtrudeScale = [minJointSinAngle, miterLimit](f32 sinAngle) -> f32
	{
		if (fabsf(sinAngle) < minJointSinAngle)
			return 1.0f;

		f32 scale = 1.0f / sinAngle;
		scale = std::isfinite(scale) ? scale : 1.0f;
		return std::clamp(scale, -miterLimit, miterLimit);
	};

	// p11----------P21
	// |            |
	// p12----------P22
	f32 extrudeScale1 = 1;
	f32 extrudeScale2 = 1;
	f32 lastExtrudeScale1 = 1;
	f32 lastExtrudeScale2 = 1;
	f32 firstExtrudeScale = 1;
	f32 sinAngle = 0;
	Point firstN;
	Point seg1, seg2;
	bool stippleToggle = true;

	for (auto p = 0; p < pointCount; p++)
	{
		extrudeScale1 = 1;
		extrudeScale2 = 1;

		if (!closed && p == pointCount - 1)
			break;

		if (p == 0)
		{
			if (closed)
			{
				seg1 = Point(pts[pointCount - 1].x - pts[p].x, pts[pointCount - 1].y - pts[p].y);
				seg2 = Point(pts[p + 1].x - pts[p].x, pts[p + 1].y - pts[p].y);
				seg1.normalize();
				seg2.normalize();
				d1 = seg1 + seg2;
				d1.normalize();
				sinAngle = (d1.x * seg2.y - d1.y * seg2.x);
				auto a = seg1.dot(seg2);

				if (a < -0.9f || fabsf(sinAngle) < minJointSinAngle)
				{
					d1 = Point(pts[p + 1].x - pts[p].x, pts[p + 1].y - pts[p].y);
					n1 = Point(d1.y, -d1.x).getNormalized();
					extrudeScale1 = 1;
				}
				else
				{
					extrudeScale1 = jointExtrudeScale(sinAngle);
					n1 = d1;
				}

				firstN = n1;
				firstExtrudeScale = extrudeScale1;
			}
			else
			{
				d1 = Point(pts[1].x - pts[0].x, pts[1].y - pts[0].y);
				n1 = Point(d1.y, -d1.x);
				n1.normalize();
			}

			// a 2 point path has no interior vertex to derive the second normal from
			if (pointCount == 2)
			{
				n2 = n1;
				lastN2 = n2;
				extrudeScale2 = extrudeScale1;
			}
			else
			{
				seg1 = Point(pts[p].x - pts[p + 1].x, pts[p].y - pts[p + 1].y);
				seg2 = Point(pts[p + 2].x - pts[p + 1].x, pts[p + 2].y - pts[p + 1].y);
				seg1.normalize();
				seg2.normalize();
				d1 = seg1 + seg2;
				d1.normalize();
				sinAngle = (d1.x * seg2.y - d1.y * seg2.x);
				auto a = seg1.dot(seg2);

				if (a < -0.9f || fabsf(sinAngle) < minJointSinAngle)
				{
					d1 = Point(pts[1].x - pts[0].x, pts[1].y - pts[0].y);
					n2 = Point(d1.y, -d1.x);
					n2.normalize();
					extrudeScale2 = 1;
				}
				else
				{
					extrudeScale2 = jointExtrudeScale(sinAngle);
					n2 = d1;
				}

				lastN2 = n2;
			}
		}
		// if last point and its closed
		else if (p == pointCount - 1 && closed)
		{
			n1 = lastN2;
			extrudeScale1 = lastExtrudeScale2;

			n2 = firstN;
			extrudeScale2 = firstExtrudeScale;
		}
		// if almost last one
		else if (p == pointCount - 2)
		{
			n1 = lastN2;
			extrudeScale1 = lastExtrudeScale2;

			if (closed)
			{
				seg1 = Point(pts[p].x - pts[p + 1].x, pts[p].y - pts[p + 1].y);
				seg2 = Point(pts[0].x - pts[p + 1].x, pts[0].y - pts[p + 1].y);
				seg1.normalize();
				seg2.normalize();
				d1 = seg1 + seg2;
				d1.normalize();
				sinAngle = (d1.x * seg2.y - d1.y * seg2.x);
				auto a = seg1.dot(seg2);

				if (a < -0.9f || fabsf(sinAngle) < minJointSinAngle)
				{
					d1 = Point(pts[p + 1].x - pts[p].x, pts[p + 1].y - pts[p].y);
					n2 = Point(d1.y, -d1.x).getNormalized();
					extrudeScale2 = 1;
				}
				else
				{
					extrudeScale2 = jointExtrudeScale(sinAngle);
					n2 = d1;
				}

				lastN2 = n2;
			}
			else
			{
				d1 = Point(pts[p + 1].x - pts[p].x, pts[p + 1].y - pts[p].y);
				n2 = Point(d1.y, -d1.x).getNormalized();
				lastN2 = n2;
				extrudeScale2 = 1;
			}
		}
		else if (p < pointCount - 2)
		{
			n1 = lastN2;
			extrudeScale1 = lastExtrudeScale2;

			seg1 = Point(pts[p].x - pts[p + 1].x, pts[p].y - pts[p + 1].y);
			seg2 = Point(pts[p + 2].x - pts[p + 1].x, pts[p + 2].y - pts[p + 1].y);
			seg1.normalize();
			seg2.normalize();
			d1 = seg1 + seg2;
			d1.normalize();
			sinAngle = (d1.x * seg2.y - d1.y * seg2.x);
			auto a = seg1.dot(seg2);

			if (a < -0.9f || fabsf(sinAngle) < minJointSinAngle)
			{
				d1 = Point(pts[p + 1].x - pts[p].x, pts[p + 1].y - pts[p].y);
				n2 = Point(d1.y, -d1.x).getNormalized();
				extrudeScale2 = 1;
			}
			else
			{
				extrudeScale2 = jointExtrudeScale(sinAngle);
				n2 = d1;
			}

			lastN2 = n2;
		}

		// skirt directions must follow the extruded edge; a negative extrude scale
		// (concave joint) flips the edge to the other side, so flip ux as well
		Point ux1 = extrudeScale1 < 0.0f ? n1 * -1.0f : n1;
		Point ux2 = extrudeScale2 < 0.0f ? n2 * -1.0f : n2;

		n1 *= bodyHalf * extrudeScale1;
		n2 *= bodyHalf * extrudeScale2;
		lastExtrudeScale1 = extrudeScale1;
		lastExtrudeScale2 = extrudeScale2;

		if (p > 0)
		{
			p11 = lastP11;
			p12 = lastP12;
		}
		else
		{
			p11 = Point(pts[p].x + n1.x, pts[p].y + n1.y);
			p12 = Point(pts[p].x - n1.x, pts[p].y - n1.y);
		}

		if (p == pointCount - 1 && closed)
		{
			p21 = Point(pts[0].x + n2.x, pts[0].y + n2.y);
			p22 = Point(pts[0].x - n2.x, pts[0].y - n2.y);
		}
		else
		{
			p21 = Point(pts[p + 1].x + n2.x, pts[p + 1].y + n2.y);
			p22 = Point(pts[p + 1].x - n2.x, pts[p + 1].y - n2.y);
		}

		lastP11 = p21;
		lastP12 = p22;

		bool drawIt = true;

		if (useStipple)
		{
			drawIt = !stippleLinesSkip[p];
		}

		if (drawIt)
		{
			if (lineTex)
			{
				// sample across the baked coverage profile of the selected line width: the two
				// edges of each point span the profile, the length does not
				drawTriangle(p11, p21, p22, lineUv0, lineUv0, lineUv1, currentColor, currentColor, currentColor, lineTex);
				drawTriangle(p11, p22, p12, lineUv0, lineUv1, lineUv1, currentColor, currentColor, currentColor, lineTex);
			}
			else
			{
				drawTriangle(p11, p21, p22, uv11, uv21, uv22, currentColor, currentColor, currentColor, whiteImage);
				drawTriangle(p11, p22, p12, uv11, uv22, uv12, currentColor, currentColor, currentColor, whiteImage);

				if (lineAA)
				{
					u32 cFull = currentColor;
					u32 cFade = cFull & 0x00FFFFFFu;

					// top skirt
					Point p11s = p11 + ux1 * fringeWidth;
					Point p21s = p21 + ux2 * fringeWidth;
					drawTriangle(p11s, p21s, p21, uv11, uv21, uv22, cFade, cFade, cFull, whiteImage);
					drawTriangle(p11s, p21, p11, uv11, uv22, uv12, cFade, cFull, cFull, whiteImage);

					// bottom skirt
					Point p12s = p12 - ux1 * fringeWidth;
					Point p22s = p22 - ux2 * fringeWidth;
					drawTriangle(p12, p22, p22s, uv11, uv21, uv22, cFull, cFull, cFade, whiteImage);
					drawTriangle(p12, p22s, p12s, uv11, uv22, uv12, cFull, cFade, cFade, whiteImage);
				}
			}
		}
	}
}

void Renderer::drawTriangle(
	const Point& p1, const Point& p2, const Point& p3,
	const Point& uv1, const Point& uv2, const Point& uv3,
	const Rgba32 c1, const Rgba32 c2, const Rgba32 c3,
	Image* image)
{
	//TODO: not thread safe, but we dont support MT anyway, so should be fine for now, just avoid recursive calls to drawTriangle
	static Point pts[12];
	static Point uvPts[12];
	static Rgba32 colors[12];
	static u32 pointCount;
	static Point newUv1, newUv2, newUv3;

	newUv1 = uv1;
	newUv2 = uv2;
	newUv3 = uv3;

	clipTriangleToRect(
		p1, p2, p3, newUv1, newUv2, newUv3, c1, c2, c3,
		currentClipRect, pts, uvPts, colors, pointCount);

	if (!pointCount)
		return;

	Point& firstPoint = pts[0];
	Point& firstUv = uvPts[0];
	Rgba32 firstColor = colors[0];

	needToAddVertexCount((pointCount - 2) * 3);
	u32 i = vertexBufferData.drawVertexCount;

	for (int k = 1; k < pointCount - 1; k++)
	{
		vertexBufferData.vertices[i].position = firstPoint;
		vertexBufferData.vertices[i].color = firstColor;
		vertexBufferData.vertices[i].uv = firstUv;
		i++;

		vertexBufferData.vertices[i].position = pts[k];
		vertexBufferData.vertices[i].color = colors[k];
		vertexBufferData.vertices[i].uv = uvPts[k];
		i++;

		vertexBufferData.vertices[i].position = pts[k+1];
		vertexBufferData.vertices[i].color = colors[k+1];
		vertexBufferData.vertices[i].uv = uvPts[k+1];
		i++;
	}

	if (currentBatch)
		currentBatch->vertexCount += (pointCount - 2) * 3;
	vertexBufferData.drawVertexCount = i;
}

bool Renderer::clipRectNoRot(Rect& rect, Rect& uvRect, Rgba32* colors) const
{
	if (rect.width <= 0.0f || rect.height <= 0.0f)
		return false;

	if (rect.outside(currentClipRect))
		return false;

	auto newRect = rect.clipInside(currentClipRect);
	auto oldUvRect = uvRect;

	// clip left and top UVs
	auto tx = (newRect.x - rect.x) / rect.width;
	auto ty = (newRect.y - rect.y) / rect.height;

	// left clip
	uvRect.x += uvRect.width * tx;
	uvRect.width -= uvRect.width * tx;

	// top clip
	uvRect.y += uvRect.height * ty;
	uvRect.height -= uvRect.height * ty;

	// clip right and bottom UVs
	tx = (rect.right() - newRect.right()) / rect.width;
	ty = (rect.bottom() - newRect.bottom()) / rect.height;

	uvRect.width -= oldUvRect.width * tx;
	uvRect.height -= oldUvRect.height * ty;

	// if a color array is provided, treat it as in/out and contextUpdate corners.
	// colors layout: [0]=topLeft, [1]=topRight, [2]=bottomRight, [3]=bottomLeft
	if (colors && rect.width > 0.0f && rect.height > 0.0f)
	{
		// normalized X positions of new left/right within original rect
		f32 topT = (newRect.y - rect.y) / rect.height;
		f32 bottomT = (rect.bottom() - newRect.bottom()) / rect.height;
		f32 leftT = (newRect.x - rect.x) / rect.width;
		f32 rightT = (newRect.right() - rect.x) / rect.width;

		Color tl = colors[0];
		Color tr = colors[1];
		Color br = colors[2];
		Color bl = colors[3];

		// interpolate vertical clipping on both edges first
		Color topLeft = tl + (bl - tl) * topT;
		Color topRight = tr + (br - tr) * topT;
		Color bottomLeft = bl + (tl - bl) * bottomT;
		Color bottomRight = br + (tr - br) * bottomT;

		// then interpolate top and bottom edges at the new left/right bounds
		Color newTL = topLeft + (topRight - topLeft) * leftT;
		Color newTR = topLeft + (topRight - topLeft) * rightT;
		Color newBL = bottomLeft + (bottomRight - bottomLeft) * leftT;
		Color newBR = bottomLeft + (bottomRight - bottomLeft) * rightT;

		// write back (Rgba32 supports assignment from Color)
		colors[0] = newTL;
		colors[1] = newTR;
		colors[2] = newBR;
		colors[3] = newBL;
	}

	rect = newRect;

	return true;
}

bool Renderer::clipRectRot(Rect& rect, Rect& uvRect, Rgba32* colors) const
{
	if (rect.width <= 0.0f || rect.height <= 0.0f)
		return false;

	if (rect.outside(currentClipRect))
		return false;

	auto newRect = rect.clipInside(currentClipRect);
	auto oldUvRect = uvRect;

	// screen Y maps to U and screen X maps to reversed V on rotated quads
	f32 leftClip = (newRect.x - rect.x) / rect.width;
	f32 rightClip = (rect.right() - newRect.right()) / rect.width;
	f32 topClip = (newRect.y - rect.y) / rect.height;
	f32 bottomClip = (rect.bottom() - newRect.bottom()) / rect.height;

	uvRect.x = oldUvRect.x + oldUvRect.width * topClip;
	uvRect.width = oldUvRect.width * (1.0f - topClip - bottomClip);
	uvRect.y = oldUvRect.y + oldUvRect.height * rightClip;
	uvRect.height = oldUvRect.height * (1.0f - leftClip - rightClip);

	// if a color array is provided, treat it as in/out and contextUpdate corners.
	// colors layout: [0]=topLeft, [1]=topRight, [2]=bottomRight, [3]=bottomLeft
	if (colors && rect.width > 0.0f && rect.height > 0.0f)
	{
		// normalized X positions of new left/right within original rect
		f32 leftT = (newRect.x - rect.x) / rect.width;
		f32 rightT = (newRect.right() - rect.x) / rect.width;

		Color tl = colors[0];
		Color tr = colors[1];
		Color br = colors[2];
		Color bl = colors[3];

		// interpolate vertical clipping on both edges first
		Color topLeft = tl + (bl - tl) * topClip;
		Color topRight = tr + (br - tr) * topClip;
		Color bottomLeft = bl + (tl - bl) * bottomClip;
		Color bottomRight = br + (tr - br) * bottomClip;

		// then interpolate top and bottom edges at the new left/right bounds
		Color newTL = topLeft + (topRight - topLeft) * leftT;
		Color newTR = topLeft + (topRight - topLeft) * rightT;
		Color newBL = bottomLeft + (bottomRight - bottomLeft) * leftT;
		Color newBR = bottomLeft + (bottomRight - bottomLeft) * rightT;

		colors[0] = newTL;
		colors[1] = newTR;
		colors[2] = newBR;
		colors[3] = newBL;
	}

	rect = newRect;

	return true;
}

bool Renderer::clipRect(bool rotated, Rect& rect, Rect& uvRect, Rgba32* colors) const
{
	if (!rotated)
	{
		return clipRectNoRot(rect, uvRect, colors);
	}

	return clipRectRot(rect, uvRect, colors);
}

void Renderer::needToAddVertexCount(u32 count)
{
	if (vertexBufferData.drawVertexCount + count < (u32)vertexBufferData.vertices.size())
	{
		// already have space available
		return;
	}

	vertexBufferData.vertices.resize(vertexBufferData.vertices.size() * vertexBufferData.vertexCountGrowFactor + count);
}

char* Renderer::addUtf8TextToBuffer(const char* text, u32 sizeBytes)
{
	u32 bufferSize = (u32)currentWindowContext->textBuffer.size();

	if (currentWindowContext->textBufferPosition >= bufferSize
		|| sizeBytes >= bufferSize - currentWindowContext->textBufferPosition)
	{
		return nullptr;
	}

	auto textAddr = currentWindowContext->textBuffer.data() + currentWindowContext->textBufferPosition;

	memcpy(textAddr, text, sizeBytes + 1); // and zero
	currentWindowContext->textBufferPosition += sizeBytes + 1;

	return textAddr;
}

void Renderer::addBatch()
{
	currentWindowContext->batches.push_back(RenderBatch());
	currentBatch = &currentWindowContext->batches.back();
	currentBatch->primitiveType = RenderBatch::PrimitiveType::TriangleList;
	currentBatch->startVertexIndex = vertexBufferData.drawVertexCount;
	currentBatch->texture = currentTexture;
}

void Renderer::addDrawCommand(const DrawCommand& cmd)
{
	if (disableRendering || skipRender)
		return;

	HUI_ASSERT(currentDrawCmdLayer);
	currentDrawCmdLayer->push_back(cmd);
}

void Renderer::cmdDrawTextAt(
	const char* text,
	const Point& position)
{
	if (!text)
		return;

	DrawCommand cmd(DrawCommand::Type::DrawText);
	cmd.data.drawText.rect = Rect(position.x, position.y, 0, 0);
	cmd.data.drawText.horizAlign = HAlignType::Left;
	cmd.data.drawText.vertAlign = VAlignType::Top;
	cmd.data.drawText.singleLineEllipsis = false;
	cmd.data.drawText.noWordWrap = true;
	cmd.data.drawText.font = currentFont;
	cmd.data.drawText.text = addUtf8TextToBuffer(text, (u32)strlen(text));

	if (cmd.data.drawText.text)
	{
		addDrawCommand(cmd);
	}
}

void Renderer::cmdDrawTextInBox(
	const char* text,
	const Rect& rect,
	HAlignType horizAlign,
	VAlignType vertAlign,
	bool singleLineEllipsis,
	bool noWordWrap)
{
	if (!text)
		return;

	DrawCommand cmd(DrawCommand::Type::DrawText);

	cmd.data.drawText.rect = rect;
	cmd.data.drawText.horizAlign = horizAlign;
	cmd.data.drawText.vertAlign = vertAlign;
	cmd.data.drawText.text = addUtf8TextToBuffer(text, (u32)strlen(text));
	cmd.data.drawText.singleLineEllipsis = singleLineEllipsis;
	cmd.data.drawText.noWordWrap = noWordWrap;
	cmd.data.drawText.font = currentFont;

	if (cmd.data.drawText.text)
	{
		addDrawCommand(cmd);
	}
}

}