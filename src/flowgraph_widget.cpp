#include <ctype.h>
#include <math.h>
#include <cmath>
#include <stdio.h>
#include <string.h>
#include <algorithm>
#include <vector>
#include "context.h"
#include "theme.h"
#include "renderer.h"
#include "font.h"
#include "util.h"

namespace hui
{
struct FlowGraphNodeLayout
{
	Rect rect;
	Rect header;
	Rect preview;
	Rect collapseButton;
	std::vector<Point> inputSlots;
	std::vector<Point> outputSlots;
	std::vector<Rect> inputLabels;
	std::vector<Rect> outputLabels;
	f32 slotRadius = 0;
};

static void flowGraphApplyThemeColors(FlowGraphSettings& settings)
{
	auto& bodyElem = ctx->theme->getElement(WidgetElementId::FlowGraphBody);
	auto* bodyStyle = bodyElem.currentStyle;

	if (bodyStyle)
	{
		settings.backgroundColor = bodyStyle->getColorParameter("backgroundColor", settings.backgroundColor);
		settings.gridColor = bodyStyle->getColorParameter("gridColor", settings.gridColor);
		settings.gridStrongColor = bodyStyle->getColorParameter("gridStrongColor", settings.gridStrongColor);
		settings.connectionColor = bodyStyle->getColorParameter("connectionColor", settings.connectionColor);
		settings.validConnectionColor = bodyStyle->getColorParameter("validConnectionColor", settings.validConnectionColor);
		settings.connectionHighlightColor = bodyStyle->getColorParameter("connectionHighlightColor", settings.connectionHighlightColor);
		settings.selectionColor = bodyStyle->getColorParameter("selectionColor", settings.selectionColor);
		settings.invalidConnectionColor = bodyStyle->getColorParameter("invalidConnectionColor", settings.invalidConnectionColor);
		settings.groupBodyColor = bodyStyle->getColorParameter("groupBodyColor", settings.groupBodyColor);
		settings.groupHeaderColor = bodyStyle->getColorParameter("groupHeaderColor", settings.groupHeaderColor);
	}

	auto& nodeBodyElem = ctx->theme->getElement(WidgetElementId::FlowGraphNodeBody);
	auto* nodeBodyStyle = nodeBodyElem.currentStyle;

	if (nodeBodyStyle)
	{
		settings.textColor = nodeBodyElem.normalState().textColor;
		settings.dimTextColor = nodeBodyStyle->getColorParameter("dimTextColor",
			Color{ settings.textColor.r, settings.textColor.g, settings.textColor.b, settings.textColor.a * 0.75f });
	}
}

// measures a decoded text with the given scale, including kerning
static f32 flowGraphTextWidth(Font* font, const Utf32String& glyphs, f32 scale)
{
	if (!font || glyphs.empty())
		return 0;

	f32 width = 0;
	GlyphCode previous = 0;

	for (auto code : glyphs)
	{
		auto glyph = font->getGlyph(code);

		if (!glyph)
			continue;

		width += font->getKerning(previous, code) * scale;
		width += glyph->advanceX * scale;
		previous = code;
	}

	return width;
}

// draws text with an arbitrary scale, using the glyph atlas directly; used by the
// graph so the text can follow the view zoom without rebuilding fonts
static void flowGraphDrawText(Font* font, const char* text, const Rect& rect, const Color& color, HAlignType align, f32 scale)
{
	if (!font || !text || !text[0] || scale <= 0.0f || rect.width <= 0.0f)
		return;

	Utf32String glyphs;

	if (!ctx->settings.services.utf8To32 || !ctx->settings.services.utf8To32(text, glyphs) || glyphs.empty())
		return;

	f32 width = flowGraphTextWidth(font, glyphs, scale);

	if (width > rect.width)
	{
		const GlyphCode ellipsisCode = 0x2026;
		Utf32String ellipsis;

		if (font->getGlyph(ellipsisCode) && font->getGlyphImage(ellipsisCode))
		{
			ellipsis.push_back(ellipsisCode);
			f32 ellipsisWidth = flowGraphTextWidth(font, ellipsis, scale);

			while (!glyphs.empty() && flowGraphTextWidth(font, glyphs, scale) + ellipsisWidth > rect.width)
				glyphs.pop_back();

			glyphs.push_back(ellipsisCode);
		}
		else
		{
			while (!glyphs.empty() && flowGraphTextWidth(font, glyphs, scale) > rect.width)
				glyphs.pop_back();
		}

		width = flowGraphTextWidth(font, glyphs, scale);
	}

	if (glyphs.empty())
		return;

	const auto& metrics = font->getMetrics();
	f32 ascender = metrics.ascender * scale;
	f32 descender = metrics.descender * scale;
	f32 x = rect.x;

	if (align == HAlignType::Right)
		x = rect.right() - width;
	else if (align == HAlignType::Center)
		x = rect.x + (rect.width - width) * 0.5f;

	f32 baseline = rect.y + (rect.height - (ascender - descender)) * 0.5f + ascender;

	x = roundf(x);
	baseline = roundf(baseline);

	ctx->renderer.cmdSetColor(color);

	GlyphCode previous = 0;

	for (auto code : glyphs)
	{
		auto glyph = font->getGlyph(code);
		auto image = font->getGlyphImage(code);

		if (!glyph)
			continue;

		x += font->getKerning(previous, code) * scale;

		if (image)
		{
			ctx->renderer.cmdDrawImage(image, Rect{
				x + glyph->bitmapLeft * scale,
				baseline - glyph->bitmapTop * scale,
				image->rect.width * scale,
				image->rect.height * scale
			});
		}

		x += glyph->advanceX * scale;
		previous = code;
	}
}

static void flowGraphDrawCircle(const Point& center, f32 radius, const Color& color)
{
	if (radius <= 0.0f)
		return;

	const u32 segmentCount = 20;
	Point points[segmentCount];

	for (u32 i = 0; i < segmentCount; i++)
	{
		f32 angle = (f32)i / (f32)segmentCount * 2.0f * 3.14159265f;

		points[i] = { center.x + cosf(angle) * radius, center.y + sinf(angle) * radius };
	}

	for (u32 i = 0; i < segmentCount; i++)
	{
		ctx->renderer.cmdDrawSolidTriangle(center, points[i], points[(i + 1) % segmentCount], color, color, color);
	}
}

static void flowGraphDrawGroupResizeHandle(const Rect& rect, const Color& color)
{
	Point corner = { rect.right(), rect.bottom() };
	Point left = { rect.x, rect.bottom() };
	Point top = { rect.right(), rect.y };

	ctx->renderer.cmdDrawSolidTriangle(corner, left, top, color, color, color);
}

static void flowGraphDrawCollapseArrow(const Rect& rect, bool collapsed, const Color& color)
{
	if (rect.width <= 0.0f || rect.height <= 0.0f)
		return;

	f32 insetX = rect.width * 0.24f;
	f32 insetY = rect.height * 0.24f;
	Point top = { rect.x + insetX, rect.y + insetY };
	Point bottom = { rect.x + insetX, rect.bottom() - insetY };
	Point right = { rect.right() - insetX, rect.y + rect.height * 0.5f };
	Point topRight = { rect.right() - insetX, rect.y + insetY };
	Point bottomCenter = { rect.x + rect.width * 0.5f, rect.bottom() - insetY };

	if (collapsed)
		ctx->renderer.cmdDrawSolidTriangle(top, bottom, right, color, color, color);
	else
		ctx->renderer.cmdDrawSolidTriangle(top, topRight, bottomCenter, color, color, color);
}

static void flowGraphDrawSlot(const ThemeElement::State& state, const Point& center, f32 radius, const Color& color, f32 borderScale)
{
	if (state.image && state.image != ctx->theme->whiteImage)
	{
		Rect rect = { center.x - radius, center.y - radius, radius * 2.0f, radius * 2.0f };

		ctx->renderer.cmdSetColor(color);
		ctx->renderer.cmdDrawImageBordered(state.image, state.border, rect, borderScale);
	}
	else
	{
		flowGraphDrawCircle(center, radius, color);
	}
}

static Color flowGraphFadeColor(const Color& color, f32 alpha)
{
	Color result = color;

	result.a *= alpha;
	return result;
}

static Color flowGraphLightenColor(const Color& color, f32 amount)
{
	return {
		color.r + (1.0f - color.r) * amount,
		color.g + (1.0f - color.g) * amount,
		color.b + (1.0f - color.b) * amount,
		color.a
	};
}

static bool flowGraphFindSlotTypeColor(const FlowGraphState& state, u32 type, Color& outColor)
{
	for (const auto& typeColor : state.slotTypeColors)
	{
		if (typeColor.type == type)
		{
			outColor = typeColor.color;
			return true;
		}
	}

	return false;
}

static bool flowGraphInputConnected(const FlowGraphState& state, i32 node, i32 slot)
{
	for (const auto& link : state.links)
	{
		if (link.toNode == node && link.toSlot == slot)
			return true;
	}

	return false;
}

static bool flowGraphOutputConnected(const FlowGraphState& state, i32 node, i32 slot)
{
	for (const auto& link : state.links)
	{
		if (link.fromNode == node && link.fromSlot == slot)
			return true;
	}

	return false;
}

static Color flowGraphResolveSlotColor(const FlowGraphState& state, const FlowGraphSettings& settings, const ThemeElement& element,
	u32 type, bool connected, bool highlighted)
{
	Color color;

	if (!flowGraphFindSlotTypeColor(state, type, color))
		color = highlighted ? element.hoveredState().color : element.normalState().color;

	if (!connected && !highlighted)
		color = flowGraphFadeColor(color, settings.unconnectedSlotAlpha);

	if (highlighted)
		color = flowGraphLightenColor(color, 0.25f);

	return color;
}

static bool flowGraphNodeSelected(const FlowGraphState& state, i32 index)
{
	if (state.selectedNode == index)
		return true;

	for (auto selected : state.selectedNodes)
	{
		if (selected == index)
			return true;
	}

	return false;
}

static void flowGraphClearSelection(FlowGraphState& state)
{
	state.selectedNode = -1;
	state.selectedNodes.clear();
}

static void flowGraphSelectOnly(FlowGraphState& state, i32 index)
{
	state.selectedNode = index;
	state.selectedNodes.clear();
}

static bool flowGraphRectsOverlap(const Rect& a, const Rect& b)
{
	return a.x < b.right() && a.right() > b.x && a.y < b.bottom() && a.bottom() > b.y;
}

static Rect flowGraphGroupResizeHandle(const Rect& groupRect, const FlowGraphSettings& settings, f32 uiScale, f32 zoom)
{
	f32 size = (std::max)(settings.groupResizeHandleSize * uiScale * zoom, 6.0f * uiScale);

	return { groupRect.right() - size, groupRect.bottom() - size, size, size };
}

static Color flowGraphMixColor(const Color& from, const Color& to, f32 amount)
{
	amount = (std::max)(0.0f, (std::min)(1.0f, amount));

	return {
		from.r + (to.r - from.r) * amount,
		from.g + (to.g - from.g) * amount,
		from.b + (to.b - from.b) * amount,
		from.a + (to.a - from.a) * amount
	};
}

static i32 flowGraphAnimationStartNode(const FlowGraphState& state)
{
	if (state.selectedNode >= 0 && state.selectedNode < (i32)state.nodes.size())
		return state.selectedNode;

	for (auto selected : state.selectedNodes)
	{
		if (selected >= 0 && selected < (i32)state.nodes.size())
			return selected;
	}

	return -1;
}

static void flowGraphCollectDownstreamLinks(const FlowGraphState& state, i32 startNode, std::vector<i32>& linkDepths)
{
	linkDepths.assign(state.links.size(), -1);

	if (startNode < 0 || startNode >= (i32)state.nodes.size())
		return;

	std::vector<char> visited(state.nodes.size(), 0);
	std::vector<i32> nodeQueue;
	std::vector<i32> depthQueue;

	visited[startNode] = 1;
	nodeQueue.push_back(startNode);
	depthQueue.push_back(0);

	for (size_t head = 0; head < nodeQueue.size(); head++)
	{
		i32 node = nodeQueue[head];
		i32 depth = depthQueue[head];

		for (size_t i = 0; i < state.links.size(); i++)
		{
			const auto& link = state.links[i];

			if (link.fromNode != node)
				continue;

			if (linkDepths[i] < 0 || linkDepths[i] > depth)
				linkDepths[i] = depth;

			if (link.toNode >= 0 && link.toNode < (i32)state.nodes.size() && !visited[link.toNode])
			{
				visited[link.toNode] = 1;
				nodeQueue.push_back(link.toNode);
				depthQueue.push_back(depth + 1);
			}
		}
	}
}

static bool flowGraphTextMatches(const char* text, const char* filter)
{
	if (!filter || !filter[0])
		return true;

	std::string haystack = text ? text : "";
	std::string needle = filter;

	for (auto& c : haystack)
		c = (char)tolower((unsigned char)c);

	for (auto& c : needle)
		c = (char)tolower((unsigned char)c);

	return haystack.find(needle) != std::string::npos;
}

static void flowGraphBuildConnection(Point from, Point to, f32 stub, f32 channelOffset, FlowGraphLinkStyle style, std::vector<Point>& points)
{
	points.clear();

	switch (style)
	{
	case FlowGraphLinkStyle::RightAngle:
	{
		if (fabsf(to.y - from.y) < 1.0f)
		{
			// a nearly horizontal connection needs no extra vertical detour
			points.push_back(from);
			points.push_back(to);
			break;
		}

		if (to.x >= from.x + stub * 2.0f)
		{
			f32 middleX = (from.x + to.x) * 0.5f + channelOffset;

			points.push_back(from);
			points.push_back({ from.x + stub, from.y });
			points.push_back({ middleX, from.y });
			points.push_back({ middleX, to.y });
			points.push_back({ to.x - stub, to.y });
			points.push_back(to);
		}
		else
		{
			// backwards or overlapping slots: route through a middle Y so the
			// horizontal segments never fold back over themselves
			f32 middleY = (from.y + to.y) * 0.5f + channelOffset;

			points.push_back(from);
			points.push_back({ from.x + stub, from.y });
			points.push_back({ from.x + stub, middleY });
			points.push_back({ to.x - stub, middleY });
			points.push_back({ to.x - stub, to.y });
			points.push_back(to);
		}

		break;
	}
	case FlowGraphLinkStyle::Diagonal:
		points.push_back(from);
		points.push_back({ from.x + stub, from.y });
		points.push_back({ to.x - stub, to.y });
		points.push_back(to);
		break;
	case FlowGraphLinkStyle::Curve:
	default:
	{
		f32 controlDistance = (std::max)(fabsf(to.x - from.x) * 0.5f, stub);
		Point control1 = { from.x + controlDistance, from.y };
		Point control2 = { to.x - controlDistance, to.y };
		const u32 segmentCount = 24;

		for (u32 i = 0; i <= segmentCount; i++)
		{
			f32 t = (f32)i / (f32)segmentCount;
			f32 invT = 1.0f - t;
			f32 x = invT * invT * invT * from.x + 3.0f * invT * invT * t * control1.x
				+ 3.0f * invT * t * t * control2.x + t * t * t * to.x;
			f32 y = invT * invT * invT * from.y + 3.0f * invT * invT * t * control1.y
				+ 3.0f * invT * t * t * control2.y + t * t * t * to.y;

			points.push_back({ x, y });
		}
		break;
	}
	}
}

static void flowGraphBuildConnectionPath(Point from, Point to, f32 stub, f32 channelOffset, FlowGraphLinkStyle style, std::vector<Point>& path)
{
	std::vector<Point> points;

	flowGraphBuildConnection(from, to, stub, channelOffset, style, points);

	std::vector<Point> drawPoints;

	drawPoints.reserve(points.size());

	for (const auto& point : points)
	{
		if (drawPoints.empty()
			|| fabsf(point.x - drawPoints.back().x) > 0.01f
			|| fabsf(point.y - drawPoints.back().y) > 0.01f)
		{
			drawPoints.push_back(point);
		}
	}

	// drop points that lie on the previous segment; the line renderer only handles
	// 180 degree reversals, not collinear forward points, which would degenerate
	path.clear();
	path.reserve(drawPoints.size());

	for (const auto& point : drawPoints)
	{
		while (path.size() >= 2)
		{
			const Point& a = path[path.size() - 2];
			const Point& b = path.back();
			f32 cross = (b.x - a.x) * (point.y - b.y) - (b.y - a.y) * (point.x - b.x);
			f32 dot = (b.x - a.x) * (point.x - b.x) + (b.y - a.y) * (point.y - b.y);

			if (fabsf(cross) <= 0.01f && dot >= 0.0f)
				path.pop_back();
			else
				break;
		}

		path.push_back(point);
	}
}

static f32 flowGraphPointSegmentDistance(const Point& point, const Point& a, const Point& b)
{
	Point segment = b - a;
	f32 lengthSquared = segment.x * segment.x + segment.y * segment.y;

	if (lengthSquared <= 0.0001f)
		return point.getDistance(a);

	f32 t = ((point.x - a.x) * segment.x + (point.y - a.y) * segment.y) / lengthSquared;

	t = (std::max)(0.0f, (std::min)(1.0f, t));

	Point closest = { a.x + segment.x * t, a.y + segment.y * t };

	return point.getDistance(closest);
}

static f32 flowGraphConnectionPathDistance(const std::vector<Point>& path, const Point& point)
{
	f32 best = 1e30f;

	for (size_t i = 1; i < path.size(); i++)
		best = (std::min)(best, flowGraphPointSegmentDistance(point, path[i - 1], path[i]));

	return best;
}

static void flowGraphDrawConnection(Point from, Point to, f32 stub, f32 channelOffset, FlowGraphLinkStyle style, const Color& color, f32 width)
{
	std::vector<Point> path;

	flowGraphBuildConnectionPath(from, to, stub, channelOffset, style, path);

	if (path.size() < 2)
		return;

	LineStyle lineStyle(color, width);

	lineStyle.useAntiAliasing = true;
	ctx->renderer.cmdSetLineStyle(lineStyle);
	ctx->renderer.cmdDrawPolyLine(path.data(), (u32)path.size(), false);
}

static f32 flowGraphConnectionPathLength(const std::vector<Point>& path)
{
	f32 totalLength = 0.0f;

	for (size_t i = 1; i < path.size(); i++)
		totalLength += path[i - 1].getDistance(path[i]);

	return totalLength;
}

static bool flowGraphSampleConnectionPath(const std::vector<Point>& path, f32 t, Point& outPoint)
{
	if (path.size() < 2)
		return false;

	t = (std::max)(0.0f, (std::min)(1.0f, t));

	f32 totalLength = flowGraphConnectionPathLength(path);

	if (totalLength <= 0.0001f)
	{
		outPoint = path[0];
		return true;
	}

	f32 targetLength = totalLength * t;
	f32 walked = 0.0f;

	for (size_t i = 1; i < path.size(); i++)
	{
		f32 segmentLength = path[i - 1].getDistance(path[i]);

		if (walked + segmentLength >= targetLength)
		{
			f32 localT = segmentLength > 0.0001f ? (targetLength - walked) / segmentLength : 0.0f;

			outPoint = path[i - 1] + (path[i] - path[i - 1]) * localT;
			return true;
		}

		walked += segmentLength;
	}

	outPoint = path.back();
	return true;
}

static f32 flowGraphLinkChannelOffset(const FlowGraphState& state, i32 fromNode, i32 fromSlot, i32 toNode, i32 toSlot,
	const FlowGraphSettings& settings, f32 uiScale, f32 zoom)
{
	if (fromNode < 0 || fromNode >= (i32)state.nodes.size()
		|| toNode < 0 || toNode >= (i32)state.nodes.size())
		return 0.0f;

	const auto& fromNodeData = state.nodes[fromNode];
	const auto& toNodeData = state.nodes[toNode];

	if (fromSlot < 0 || fromSlot >= (i32)fromNodeData.outputs.size()
		|| toSlot < 0 || toSlot >= (i32)toNodeData.inputs.size())
		return 0.0f;

	f32 fromCenter = ((f32)fromNodeData.outputs.size() - 1.0f) * 0.5f;
	f32 toCenter = ((f32)toNodeData.inputs.size() - 1.0f) * 0.5f;
	f32 lane = ((f32)fromSlot - fromCenter) + ((f32)toSlot - toCenter);

	return lane * settings.slotSpacing * 0.5f * uiScale * zoom;
}

static bool flowGraphCanConnectTypes(const FlowGraphState& state, u32 outputType, u32 inputType)
{
	bool outputSignal = outputType == flowGraphSignalSlotType;
	bool inputSignal = inputType == flowGraphSignalSlotType;

	// signal slots are the logic flow pins: only signal to signal, one to one
	if (outputSignal || inputSignal)
		return outputSignal && inputSignal;

	if (state.connectionRules.empty())
		return true;

	for (const auto& rule : state.connectionRules)
	{
		if (rule.outputType == outputType && rule.inputType == inputType)
			return true;
	}

	return false;
}

static bool flowGraphReachesNode(const FlowGraphState& state, i32 fromNode, i32 targetNode)
{
	if (fromNode == targetNode)
		return true;

	std::vector<i32> stack;
	std::vector<bool> visited(state.nodes.size(), false);

	stack.push_back(fromNode);
	visited[fromNode] = true;

	while (!stack.empty())
	{
		i32 node = stack.back();

		stack.pop_back();

		for (const auto& link : state.links)
		{
			if (link.fromNode != node)
				continue;

			if (link.toNode == targetNode)
				return true;

			if (link.toNode >= 0 && link.toNode < (i32)visited.size() && !visited[link.toNode])
			{
				visited[link.toNode] = true;
				stack.push_back(link.toNode);
			}
		}
	}

	return false;
}

static bool flowGraphCanConnect(const FlowGraphState& state, i32 fromNode, i32 fromSlot, i32 toNode, i32 toSlot)
{
	if (fromNode < 0 || fromNode >= (i32)state.nodes.size()
		|| toNode < 0 || toNode >= (i32)state.nodes.size())
		return false;

	if (fromNode == toNode)
		return false;

	const auto& fromNodeData = state.nodes[fromNode];
	const auto& toNodeData = state.nodes[toNode];

	if (fromNodeData.isGroup || toNodeData.isGroup)
		return false;

	if (fromSlot < 0 || fromSlot >= (i32)fromNodeData.outputs.size()
		|| toSlot < 0 || toSlot >= (i32)toNodeData.inputs.size())
		return false;

	if (!flowGraphCanConnectTypes(state, fromNodeData.outputs[fromSlot].type, toNodeData.inputs[toSlot].type))
		return false;

	// reject links that would close a cycle through existing connections
	if (flowGraphReachesNode(state, toNode, fromNode))
		return false;

	return true;
}

static void flowGraphInsertLink(FlowGraphState& state, i32 fromNode, i32 fromSlot, i32 toNode, i32 toSlot)
{
	if (fromNode < 0 || fromNode >= (i32)state.nodes.size()
		|| toNode < 0 || toNode >= (i32)state.nodes.size())
		return;

	const auto& fromNodeData = state.nodes[fromNode];
	const auto& toNodeData = state.nodes[toNode];

	if (fromNodeData.isGroup || toNodeData.isGroup)
		return;

	if (fromSlot < 0 || fromSlot >= (i32)fromNodeData.outputs.size()
		|| toSlot < 0 || toSlot >= (i32)toNodeData.inputs.size())
		return;

	bool signal = fromNodeData.outputs[fromSlot].type == flowGraphSignalSlotType
		|| toNodeData.inputs[toSlot].type == flowGraphSignalSlotType;

	for (size_t i = 0; i < state.links.size();)
	{
		const auto& link = state.links[i];
		bool targetInputLink = link.toNode == toNode && link.toSlot == toSlot;
		bool sourceOutputLink = (state.signalOneToOne && signal || fromNodeData.outputs[fromSlot].oneToOne)
			&& link.fromNode == fromNode && link.fromSlot == fromSlot;

		if (targetInputLink || sourceOutputLink)
			state.links.erase(state.links.begin() + i);
		else
			i++;
	}

	FlowGraphLink link;

	link.fromNode = fromNode;
	link.fromSlot = fromSlot;
	link.toNode = toNode;
	link.toSlot = toSlot;
	state.links.push_back(link);
}

static i32 flowGraphFindInputLink(const FlowGraphState& state, i32 node, i32 slot)
{
	for (i32 i = (i32)state.links.size() - 1; i >= 0; i--)
	{
		if (state.links[i].toNode == node && state.links[i].toSlot == slot)
			return i;
	}

	return -1;
}

static f32 flowGraphSnapValue(f32 value, f32 spacing)
{
	if (spacing <= 0.0001f)
		return value;

	return roundf(value / spacing) * spacing;
}

static void flowGraphComputeLayout(const FlowGraphState& state, const FlowGraphSettings& settings, const Point& origin, f32 uiScale, std::vector<FlowGraphNodeLayout>& layouts)
{
	auto& nodeBodyElem = ctx->theme->getElement(WidgetElementId::FlowGraphNodeBody);
	auto& nodeHeaderElem = ctx->theme->getElement(WidgetElementId::FlowGraphNodeHeader);
	auto& inputSlotElem = ctx->theme->getElement(WidgetElementId::FlowGraphInputSlot);
	auto& outputSlotElem = ctx->theme->getElement(WidgetElementId::FlowGraphOutputSlot);

	auto* nodeBodyStyle = nodeBodyElem.currentStyle;
	Font* bodyFont = nodeBodyElem.normalState().font;
	Font* titleFont = nodeHeaderElem.normalState().font;

	if (!bodyFont)
		bodyFont = ctx->theme->getElement(WidgetElementId::LabelBody).normalState().font;

	if (!titleFont)
		titleFont = bodyFont;

	f32 paddingX = (nodeBodyStyle ? nodeBodyStyle->getParameter("paddingX", settings.nodePaddingX) : settings.nodePaddingX) * uiScale;
	f32 paddingY = (nodeBodyStyle ? nodeBodyStyle->getParameter("paddingY", settings.nodePaddingY) : settings.nodePaddingY) * uiScale;
	f32 slotDiameter = (std::max)((std::max)(inputSlotElem.normalState().width, inputSlotElem.normalState().height),
		(std::max)(outputSlotElem.normalState().width, outputSlotElem.normalState().height));

	if (slotDiameter <= 0.0f)
		slotDiameter = settings.slotSize;

	slotDiameter *= uiScale;

	f32 headerHeight = nodeHeaderElem.normalState().height * uiScale;

	if (headerHeight <= 0.0f)
		headerHeight = settings.headerHeight * uiScale;

	f32 titleTextHeight = titleFont ? titleFont->getMetrics().height : 0.0f;

	headerHeight = (std::max)(headerHeight, titleTextHeight + 6.0f * uiScale);

	f32 bodyTextHeight = bodyFont ? bodyFont->getMetrics().height : 0.0f;
	f32 rowHeight = (std::max)(settings.slotSpacing * uiScale, (std::max)(slotDiameter, bodyTextHeight) + 2.0f * uiScale);
	f32 labelGap = settings.slotLabelGap * uiScale;
	f32 slotRadius = slotDiameter * 0.5f;
	f32 zoom = (std::max)(state.zoom, 0.0001f);

	layouts.clear();
	layouts.resize(state.nodes.size());

	for (size_t index = 0; index < state.nodes.size(); index++)
	{
		const auto& node = state.nodes[index];
		auto& layout = layouts[index];

		if (node.isGroup)
		{
			f32 groupWidth = (std::max)(node.groupSize.x * uiScale, 40.0f * uiScale);
			f32 groupHeight = (std::max)(node.groupSize.y * uiScale, headerHeight + 20.0f * uiScale);
			Point nodePosition = {
				origin.x + state.pan.x + node.position.x * zoom,
				origin.y + state.pan.y + node.position.y * zoom
			};

			layout.rect = { nodePosition.x, nodePosition.y, groupWidth * zoom, groupHeight * zoom };
			layout.header = { layout.rect.x, layout.rect.y, layout.rect.width, headerHeight * zoom };
			continue;
		}

		f32 titleWidth = titleFont ? titleFont->computeTextSize(node.title.c_str()).width : 0.0f;
		f32 maxInputWidth = 0.0f;
		f32 maxOutputWidth = 0.0f;

		for (const auto& input : node.inputs)
			if (bodyFont)
				maxInputWidth = (std::max)(maxInputWidth, bodyFont->computeTextSize(input.name.c_str()).width);

		for (const auto& output : node.outputs)
			if (bodyFont)
				maxOutputWidth = (std::max)(maxOutputWidth, bodyFont->computeTextSize(output.name.c_str()).width);

		f32 contentWidth = paddingX * 2.0f + slotDiameter * 2.0f + labelGap * 2.0f + maxInputWidth + maxOutputWidth;
		f32 collapseWidth = headerHeight * 0.5f + 4.0f * uiScale;
		f32 titleSpace = titleWidth + paddingX * 2.0f + collapseWidth;
		f32 nodeWidth = node.collapsed
			? (std::max)(settings.nodeMinWidth * uiScale, titleSpace)
			: (std::max)(settings.nodeMinWidth * uiScale, (std::max)(titleSpace, contentWidth));
		u32 rowCount = node.collapsed ? 0u : (u32)(std::max)(node.inputs.size(), node.outputs.size());
		f32 previewHeight = node.collapsed ? 0.0f : node.previewHeight * uiScale;
		f32 nodeHeight = node.collapsed
			? headerHeight
			: headerHeight + paddingY * 2.0f + (f32)rowCount * rowHeight + (previewHeight > 0.0f ? previewHeight + paddingY : 0.0f);

		Point nodePosition = {
			origin.x + state.pan.x + node.position.x * zoom,
			origin.y + state.pan.y + node.position.y * zoom
		};

		layout.rect = { nodePosition.x, nodePosition.y, nodeWidth * zoom, nodeHeight * zoom };
		layout.header = { layout.rect.x, layout.rect.y, layout.rect.width, headerHeight * zoom };
		layout.slotRadius = slotRadius * zoom;

		f32 collapseSize = (std::min)(headerHeight * 0.5f * zoom, layout.header.height - 4.0f * uiScale * zoom);
		f32 collapsePadding = 4.0f * uiScale * zoom;

		if (collapseSize < 4.0f * uiScale * zoom)
			collapseSize = layout.header.height;

		layout.collapseButton = {
			layout.header.right() - collapseSize - collapsePadding,
			layout.header.y + (layout.header.height - collapseSize) * 0.5f,
			collapseSize,
			collapseSize
		};

		layout.inputSlots.reserve(node.inputs.size());
		layout.outputSlots.reserve(node.outputs.size());
		layout.inputLabels.reserve(node.inputs.size());
		layout.outputLabels.reserve(node.outputs.size());

		if (node.collapsed)
		{
			f32 anchorY = layout.header.y + layout.header.height * 0.5f;

			for (size_t slot = 0; slot < node.inputs.size(); slot++)
				layout.inputSlots.push_back({ layout.rect.x, anchorY });

			for (size_t slot = 0; slot < node.outputs.size(); slot++)
				layout.outputSlots.push_back({ layout.rect.right(), anchorY });

			continue;
		}

		f32 contentTop = layout.rect.y + (headerHeight + paddingY) * zoom;
		f32 inputSlotX = layout.rect.x + paddingX * zoom;
		f32 outputSlotX = layout.rect.right() - paddingX * zoom;

		for (size_t slot = 0; slot < node.inputs.size(); slot++)
		{
			f32 rowY = contentTop + ((f32)slot + 0.5f) * rowHeight * zoom;
			f32 labelStart = inputSlotX + layout.slotRadius + labelGap * zoom;
			f32 labelEnd = layout.rect.x + layout.rect.width * 0.5f - 2.0f * zoom;

			layout.inputSlots.push_back({ inputSlotX, rowY });
			layout.inputLabels.push_back({ labelStart, rowY - rowHeight * zoom * 0.5f, (std::max)(0.0f, labelEnd - labelStart), rowHeight * zoom });
		}

		for (size_t slot = 0; slot < node.outputs.size(); slot++)
		{
			f32 rowY = contentTop + ((f32)slot + 0.5f) * rowHeight * zoom;
			f32 labelStart = layout.rect.x + layout.rect.width * 0.5f + 2.0f * zoom;
			f32 labelEnd = outputSlotX - layout.slotRadius - labelGap * zoom;

			layout.outputSlots.push_back({ outputSlotX, rowY });
			layout.outputLabels.push_back({ labelStart, rowY - rowHeight * zoom * 0.5f, (std::max)(0.0f, labelEnd - labelStart), rowHeight * zoom });
		}

		if (previewHeight > 0.0f)
		{
			layout.preview = {
				layout.rect.x + paddingX * zoom,
				layout.rect.y + (headerHeight + paddingY + (f32)rowCount * rowHeight + paddingY) * zoom,
				(layout.rect.width / zoom - paddingX * 2.0f) * zoom,
				previewHeight * zoom
			};
		}
	}
}

bool flowgraph(const char* id, FlowGraphState* state, f32 height)
{
	if (!state)
		return false;

	FlowGraphSettings settings = ctx->settings.flowgraph;

	if (settings.useThemeColors)
		flowGraphApplyThemeColors(settings);

	if (state->flowAnimationPlaying && !widgetGetDisabled())
	{
		f32 deltaTime = (std::max)(ctx->settings.deltaTime, 0.0f);

		state->flowAnimationTime += deltaTime * settings.flowAnimationSpeed;
		forceRepaint();
	}

	if (height <= 0.0f)
	{
		height = (ctx->layout.height - (ctx->position.y - ctx->layout.savedPosition.y)) / ctx->scale;

		if (height <= 0.0f)
			height = settings.defaultHeight;
	}

	ctx->id = genId(id);
	WidgetId flowGraphId = ctx->id;

	if (!ctx->widget.hasNextFocusable)
		widgetSetNextFocusable();

	addWidget(height, false);

	if (ctx->widget.focusable)
		widgetSetFocusable();

	Rect outerRect = ctx->widget.rect;
	bool widgetDisabled = ctx->widget.disabled;
	f32 uiScale = ctx->scale;

	state->viewRect = outerRect;
	Point origin = outerRect.topLeft();
	FlowGraphWidgetState& runtime = ctx->flowGraphStates[flowGraphId];

	auto releaseStaleCapture = [&]()
	{
		if (ctx->widget.captureId == flowGraphId)
		{
			ctx->widget.captureId = 0;
			windowReleaseCapture();
		}
	};

	if (runtime.editingNode >= (i32)state->nodes.size())
	{
		runtime.editingNode = -1;
		runtime.renameJustStarted = false;
		runtime.renameCancelled = false;
	}

	if (runtime.dragType == FlowGraphWidgetState::DragType::Node && runtime.dragNode >= (i32)state->nodes.size())
	{
		runtime.dragType = FlowGraphWidgetState::DragType::None;
		runtime.dragNode = -1;
		runtime.dragNodes.clear();
		releaseStaleCapture();
	}

	if (runtime.resizeNode >= (i32)state->nodes.size())
	{
		runtime.dragType = FlowGraphWidgetState::DragType::None;
		runtime.resizeNode = -1;
		releaseStaleCapture();
	}

	// the draw order is kept internal so dragging a node to the front does not
	// reorder the caller node list, which would invalidate the link indices
	auto syncDrawOrder = [&]()
	{
		bool valid = runtime.drawOrder.size() == state->nodes.size();

		if (valid)
		{
			std::vector<i32> sorted = runtime.drawOrder;
			std::sort(sorted.begin(), sorted.end());

			for (size_t i = 0; i < sorted.size(); i++)
			{
				if (sorted[i] != (i32)i)
				{
					valid = false;
					break;
				}
			}
		}

		if (!valid)
		{
			runtime.drawOrder.resize(state->nodes.size());

			for (size_t i = 0; i < state->nodes.size(); i++)
				runtime.drawOrder[i] = (i32)i;
		}
	};

	auto bringToFront = [&](i32 nodeIndex)
	{
		if (nodeIndex < 0 || nodeIndex >= (i32)state->nodes.size())
			return;

		auto iter = std::find(runtime.drawOrder.begin(), runtime.drawOrder.end(), nodeIndex);

		if (iter != runtime.drawOrder.end() && iter + 1 != runtime.drawOrder.end())
		{
			runtime.drawOrder.erase(iter);
			runtime.drawOrder.push_back(nodeIndex);
			forceRepaint();
		}
	};

	syncDrawOrder();

	std::vector<FlowGraphNodeLayout> layouts;
	flowGraphComputeLayout(*state, settings, origin, uiScale, layouts);

	Point mouse = ctx->mousePosition;
	bool canInteract = !ctx->widget.captureId || ctx->widget.captureId == flowGraphId;
	bool mouseInWidget = outerRect.contains(mouse) && ctx->hoveringThisWindow && ctx->isActiveLayer() && canInteract;
	bool changed = false;
	bool layoutDirty = false;

	if (mouseInWidget && !ctx->widget.captureId)
	{
		ctx->widget.hoveredId = flowGraphId;
		ctx->widget.hovered = true;
		ctx->widget.hoveredWidgetRect = outerRect;
	}

	i32 hoverNode = -1;
	i32 hoverGroupResizeNode = -1;
	i32 hoverCollapseNode = -1;
	i32 hoverInputNode = -1;
	i32 hoverInputSlot = -1;
	i32 hoverOutputNode = -1;
	i32 hoverOutputSlot = -1;
	i32 hoverInputLabelNode = -1;
	i32 hoverInputLabelSlot = -1;
	i32 hoverOutputLabelNode = -1;
	i32 hoverOutputLabelSlot = -1;
	i32 hoverLink = -1;

	if (mouseInWidget)
	{
		// normal nodes always take priority over the background groups
		for (i32 orderIndex = (i32)runtime.drawOrder.size() - 1; orderIndex >= 0; orderIndex--)
		{
			i32 i = runtime.drawOrder[orderIndex];

			if (!state->nodes[i].isGroup && layouts[i].rect.contains(mouse))
			{
				hoverNode = i;
				break;
			}
		}

		if (hoverNode < 0)
		{
			for (i32 orderIndex = (i32)runtime.drawOrder.size() - 1; orderIndex >= 0; orderIndex--)
			{
				i32 i = runtime.drawOrder[orderIndex];

				if (state->nodes[i].isGroup && layouts[i].rect.contains(mouse))
				{
					hoverNode = i;
					break;
				}
			}
		}

		f32 handleZoom = (std::max)(state->zoom, 0.0001f);

		if (hoverNode < 0 || state->nodes[hoverNode].isGroup)
		{
			for (i32 orderIndex = (i32)runtime.drawOrder.size() - 1; orderIndex >= 0; orderIndex--)
			{
				i32 i = runtime.drawOrder[orderIndex];

				if (!state->nodes[i].isGroup)
					continue;

				if (flowGraphGroupResizeHandle(layouts[i].rect, settings, uiScale, handleZoom).contains(mouse))
				{
					hoverGroupResizeNode = i;
					hoverNode = i;
					break;
				}
			}
		}

		if (hoverNode >= 0 && !state->nodes[hoverNode].isGroup
			&& layouts[hoverNode].collapseButton.contains(mouse))
			hoverCollapseNode = hoverNode;
	}

	f32 slotHitSize = settings.slotHitSize * uiScale;
	bool slotLabelsVisible = (std::min)(state->zoom, 1.0f) >= settings.slotLabelMinScale;

	if (mouseInWidget)
	{
		for (i32 orderIndex = (i32)runtime.drawOrder.size() - 1; orderIndex >= 0; orderIndex--)
		{
			i32 i = runtime.drawOrder[orderIndex];
			const auto& node = state->nodes[i];
			const auto& layout = layouts[i];

			if (node.isGroup || node.collapsed)
				continue;

			if (hoverOutputNode < 0)
			{
				for (i32 slot = 0; slot < (i32)node.outputs.size(); slot++)
				{
					const Point& center = layout.outputSlots[slot];
					f32 hitRadius = (std::max)(layout.slotRadius, 3.0f * uiScale) + slotHitSize;
					bool overCircle = fabsf(mouse.x - center.x) <= hitRadius && fabsf(mouse.y - center.y) <= hitRadius;

					if (overCircle)
					{
						hoverOutputNode = i;
						hoverOutputSlot = slot;
						break;
					}
				}
			}

			if (hoverInputNode < 0)
			{
				for (i32 slot = 0; slot < (i32)node.inputs.size(); slot++)
				{
					const Point& center = layout.inputSlots[slot];
					f32 hitRadius = (std::max)(layout.slotRadius, 3.0f * uiScale) + slotHitSize;
					bool overCircle = fabsf(mouse.x - center.x) <= hitRadius && fabsf(mouse.y - center.y) <= hitRadius;

					if (overCircle)
					{
						hoverInputNode = i;
						hoverInputSlot = slot;
						break;
					}
				}
			}
		}

		// labels only contribute to connection highlighting, never to link creation
		if (slotLabelsVisible)
		{
			for (i32 orderIndex = (i32)runtime.drawOrder.size() - 1; orderIndex >= 0; orderIndex--)
			{
				i32 i = runtime.drawOrder[orderIndex];
				const auto& node = state->nodes[i];
				const auto& layout = layouts[i];

				if (node.isGroup || node.collapsed)
					continue;

				if (hoverOutputNode < 0 && hoverOutputLabelNode < 0)
				{
					for (i32 slot = 0; slot < (i32)node.outputs.size(); slot++)
					{
						if (layout.outputLabels[slot].contains(mouse))
						{
							hoverOutputLabelNode = i;
							hoverOutputLabelSlot = slot;
							break;
						}
					}
				}

				if (hoverInputNode < 0 && hoverInputLabelNode < 0)
				{
					for (i32 slot = 0; slot < (i32)node.inputs.size(); slot++)
					{
						if (layout.inputLabels[slot].contains(mouse))
						{
							hoverInputLabelNode = i;
							hoverInputLabelSlot = slot;
							break;
						}
					}
				}
			}
		}

		// connections are hovered along their actual curve, but not while a real
		// node covers them; background groups draw behind links and stay hoverable
		bool overNormalNode = hoverNode >= 0 && !state->nodes[hoverNode].isGroup;

		if (runtime.dragType == FlowGraphWidgetState::DragType::None
			&& !runtime.createMenuOpen
			&& !overNormalNode
			&& hoverInputNode < 0 && hoverOutputNode < 0
			&& hoverInputLabelNode < 0 && hoverOutputLabelNode < 0)
		{
			f32 hitDistance = (std::max)(settings.connectionHitDistance, 1.0f) * uiScale;
			f32 bestDistance = hitDistance;
			f32 hoverZoom = (std::max)(state->zoom, 0.0001f);

			for (size_t i = 0; i < state->links.size(); i++)
			{
				const auto& link = state->links[i];

				if (link.fromNode < 0 || link.fromNode >= (i32)state->nodes.size()
					|| link.toNode < 0 || link.toNode >= (i32)state->nodes.size())
					continue;

				const auto& fromNode = state->nodes[link.fromNode];
				const auto& toNode = state->nodes[link.toNode];

				if (fromNode.isGroup || toNode.isGroup)
					continue;

				if (link.fromSlot < 0 || link.fromSlot >= (i32)fromNode.outputs.size()
					|| link.toSlot < 0 || link.toSlot >= (i32)toNode.inputs.size())
					continue;

				if (layouts[link.fromNode].outputSlots.size() <= (size_t)link.fromSlot
					|| layouts[link.toNode].inputSlots.size() <= (size_t)link.toSlot)
					continue;

				Point from = layouts[link.fromNode].outputSlots[link.fromSlot];
				Point to = layouts[link.toNode].inputSlots[link.toSlot];
				f32 channelOffset = flowGraphLinkChannelOffset(*state, link.fromNode, link.fromSlot,
					link.toNode, link.toSlot, settings, uiScale, hoverZoom);
				std::vector<Point> path;

				flowGraphBuildConnectionPath(from, to, settings.connectionStub * uiScale, channelOffset,
					state->linkStyle, path);

				f32 distance = flowGraphConnectionPathDistance(path, mouse);

				if (distance <= bestDistance)
				{
					bestDistance = distance;
					hoverLink = (i32)i;
				}
			}
		}
	}

	auto focusFlowGraph = [&]()
	{
		ctx->widget.focusedId = flowGraphId;
		ctx->widget.focused = true;
		ctx->focusChanged = true;
	};

	auto beginCapture = [&]()
	{
		focusFlowGraph();
		ctx->widget.captureId = flowGraphId;
		windowSetCapture();
	};

	auto endCapture = [&]()
	{
		if (ctx->widget.captureId == flowGraphId)
		{
			ctx->widget.captureId = 0;
			windowReleaseCapture();
		}
	};

	auto resetPendingLink = [&]()
	{
		runtime.linkNode = -1;
		runtime.linkSlot = -1;
		runtime.linkFromInput = false;
	};

	auto closeCreateMenu = [&]()
	{
		runtime.createMenuOpen = false;
		runtime.createMenuJustOpened = false;
		runtime.createMenuFilter[0] = 0;
		resetPendingLink();
	};

	auto openCreateMenu = [&](const Point& position)
	{
		if (state->nodeTemplates.empty())
			return false;

		runtime.createMenuOpen = true;
		runtime.createMenuJustOpened = true;
		runtime.createMenuPosition = position;
		runtime.createMenuRect = { 0, 0, 0, 0 };
		runtime.createMenuScroll = { 0, 0 };
		runtime.createMenuFilter[0] = 0;

		return true;
	};

	auto zoomView = [&](f32 factor)
	{
		f32 oldZoom = (std::max)(state->zoom, 0.0001f);
		f32 newZoom = (std::max)(settings.minZoom, (std::min)(settings.maxZoom, oldZoom * factor));
		Point world = (mouse - origin - state->pan) / oldZoom;

		state->zoom = newZoom;
		state->pan = mouse - origin - world * newZoom;
		changed = true;
		layoutDirty = true;
	};

	if (widgetDisabled)
	{
		closeCreateMenu();
		runtime.editingNode = -1;
		runtime.renameJustStarted = false;
		runtime.renameCancelled = false;
		runtime.dragType = FlowGraphWidgetState::DragType::None;
		runtime.dragNode = -1;
		runtime.resizeNode = -1;
		runtime.dragNodes.clear();
		endCapture();
	}

	InputEvent event = ctx->event;
	bool consumed = false;

	bool menuWasOpen = runtime.createMenuOpen;

	if (menuWasOpen)
	{
		bool closeMenu = event.type == InputEvent::Type::Key
			&& event.key.down
			&& event.key.code == KeyCode::Esc;

		if (event.type == InputEvent::Type::MouseDown
			&& runtime.createMenuRect.width > 0.0f
			&& !runtime.createMenuRect.contains(mouse))
		{
			closeMenu = true;
		}

		if (closeMenu)
		{
			closeCreateMenu();
			forceRepaint();
			consumed = true;
		}
	}

	if (!menuWasOpen && !widgetDisabled && runtime.editingNode < 0)
	{
		if (event.type == InputEvent::Type::MouseWheel && mouseInWidget
			&& event.mouse.wheel.y != 0.0f && std::isfinite(event.mouse.wheel.y))
		{
			f32 zoomStep = (std::isfinite(settings.zoomStep) && settings.zoomStep > 0.0f) ? settings.zoomStep : 1.0f;
			zoomView(event.mouse.wheel.y > 0.0f ? zoomStep : 1.0f / zoomStep);
			consumed = true;
		}

		if (event.type == InputEvent::Type::MouseDown && mouseInWidget
			&& runtime.dragType == FlowGraphWidgetState::DragType::None)
		{
			if (event.mouse.button == MouseButton::Left)
			{
				if (hoverGroupResizeNode >= 0)
				{
					bringToFront(hoverGroupResizeNode);
					runtime.dragType = FlowGraphWidgetState::DragType::GroupResize;
					runtime.resizeNode = hoverGroupResizeNode;
					runtime.resizeStartMouse = mouse;
					runtime.resizeStartSize = state->nodes[hoverGroupResizeNode].groupSize;
					beginCapture();
					consumed = true;
				}
				else if (hoverCollapseNode >= 0)
				{
					bringToFront(hoverCollapseNode);
					state->nodes[hoverCollapseNode].collapsed = !state->nodes[hoverCollapseNode].collapsed;
					flowGraphSelectOnly(*state, hoverCollapseNode);
					changed = true;
					layoutDirty = true;
					focusFlowGraph();
					forceRepaint();
					consumed = true;
				}
				else if (hoverInputNode >= 0)
				{
					i32 inputLink = flowGraphFindInputLink(*state, hoverInputNode, hoverInputSlot);

					bringToFront(hoverInputNode);

					if (inputLink >= 0)
					{
						FlowGraphLink link = state->links[inputLink];

						// detach the whole input, even if a stale state had several links there
						for (size_t i = 0; i < state->links.size();)
						{
							if (state->links[i].toNode == hoverInputNode && state->links[i].toSlot == hoverInputSlot)
								state->links.erase(state->links.begin() + i);
							else
								i++;
						}

						runtime.dragType = FlowGraphWidgetState::DragType::Link;
						runtime.linkFromInput = false;
						runtime.linkNode = link.fromNode;
						runtime.linkSlot = link.fromSlot;
						beginCapture();
						changed = true;
						forceRepaint();
					}
					else
					{
						// start a new connection from the empty input, dragging toward an output
						runtime.dragType = FlowGraphWidgetState::DragType::Link;
						runtime.linkFromInput = true;
						runtime.linkNode = hoverInputNode;
						runtime.linkSlot = hoverInputSlot;
						beginCapture();
						consumed = true;
					}

					consumed = true;
				}
				else if (hoverOutputNode >= 0)
				{
					bringToFront(hoverOutputNode);

					runtime.dragType = FlowGraphWidgetState::DragType::Link;
					runtime.linkFromInput = false;
					runtime.linkNode = hoverOutputNode;
					runtime.linkSlot = hoverOutputSlot;
					beginCapture();
					consumed = true;
				}
				else if (hoverNode >= 0)
				{
					bool overHeader = layouts[hoverNode].header.contains(mouse);

					bringToFront(hoverNode);

					if (overHeader && event.mouse.clickCount >= 2)
					{
						endCapture();
						runtime.dragType = FlowGraphWidgetState::DragType::None;
						runtime.editingNode = hoverNode;
						runtime.renameJustStarted = true;
						runtime.renameCancelled = false;
						snprintf(runtime.renameText, sizeof(runtime.renameText), "%s", state->nodes[hoverNode].title.c_str());

						flowGraphSelectOnly(*state, hoverNode);
						changed = true;
						focusFlowGraph();
						consumed = true;
					}
					else
					{
						if (!flowGraphNodeSelected(*state, hoverNode))
						{
							flowGraphSelectOnly(*state, hoverNode);
							changed = true;
						}
						else
						{
							state->selectedNode = hoverNode;
						}

						runtime.dragType = FlowGraphWidgetState::DragType::Node;
						runtime.dragNode = hoverNode;
						runtime.dragStartMouse = mouse;
						runtime.dragNodes.clear();

						for (i32 i = 0; i < (i32)state->nodes.size(); i++)
						{
							if (flowGraphNodeSelected(*state, i))
								runtime.dragNodes.push_back({ i, state->nodes[i].position });
						}

						// moving a group carries every node whose center is inside it
						if (state->nodes[hoverNode].isGroup)
						{
							const Rect& groupRect = layouts[hoverNode].rect;

							for (i32 i = 0; i < (i32)state->nodes.size(); i++)
							{
								if (i == hoverNode || !groupRect.contains(layouts[i].rect.center()))
									continue;

								bool alreadyDragged = false;

								for (const auto& item : runtime.dragNodes)
									if (item.node == i)
										alreadyDragged = true;

								if (!alreadyDragged)
									runtime.dragNodes.push_back({ i, state->nodes[i].position });
							}
						}

						if (runtime.dragNodes.empty())
							runtime.dragNodes.push_back({ hoverNode, state->nodes[hoverNode].position });

						beginCapture();
						consumed = true;
					}
				}
				else
				{
					if (state->selectedNode != -1 || !state->selectedNodes.empty())
					{
						flowGraphClearSelection(*state);
						changed = true;
					}

					runtime.dragType = FlowGraphWidgetState::DragType::BoxSelect;
					runtime.boxStart = mouse;
					runtime.boxEnd = mouse;
					beginCapture();
					consumed = true;
				}
			}
			else if (event.mouse.button == MouseButton::Right)
			{
				if (hoverInputNode >= 0)
				{
					bool removed = false;

					bringToFront(hoverInputNode);

					for (size_t i = 0; i < state->links.size();)
					{
						if (state->links[i].toNode == hoverInputNode && state->links[i].toSlot == hoverInputSlot)
						{
							state->links.erase(state->links.begin() + i);
							removed = true;
						}
						else
						{
							i++;
						}
					}

					if (removed)
					{
						changed = true;
						forceRepaint();
					}

					consumed = true;
				}
				else if (hoverOutputNode >= 0)
				{
					bool removed = false;

					bringToFront(hoverOutputNode);

					for (size_t i = 0; i < state->links.size();)
					{
						if (state->links[i].fromNode == hoverOutputNode && state->links[i].fromSlot == hoverOutputSlot)
						{
							state->links.erase(state->links.begin() + i);
							removed = true;
						}
						else
						{
							i++;
						}
					}

					if (removed)
					{
						changed = true;
						forceRepaint();
					}

					consumed = true;
				}
				else
				{
					// right click opens the node create popup on release, it does not pan
					runtime.dragType = FlowGraphWidgetState::DragType::RightClick;
					runtime.dragStartMouse = mouse;
					beginCapture();
					consumed = true;
				}
			}
			else if (event.mouse.button == MouseButton::Middle)
			{
				// middle mouse drag pans the view
				runtime.dragType = FlowGraphWidgetState::DragType::Pan;
				runtime.panStart = state->pan;
				runtime.dragStartMouse = mouse;
				beginCapture();
				consumed = true;
			}
		}

		if (event.type == InputEvent::Type::MouseMove && ctx->widget.captureId == flowGraphId)
		{
			if (runtime.dragType == FlowGraphWidgetState::DragType::Node && runtime.dragNode >= 0)
			{
				f32 zoom = (std::max)(state->zoom, 0.0001f);
				Point delta = (mouse - runtime.dragStartMouse) / zoom;

				if (state->snapToGrid)
				{
					f32 gridSpacing = settings.gridSpacing * uiScale;
					Point primaryPosition = state->nodes[runtime.dragNode].position;

					for (const auto& item : runtime.dragNodes)
					{
						if (item.node == runtime.dragNode)
						{
							primaryPosition = item.position;
							break;
						}
					}

					delta = {
						flowGraphSnapValue(primaryPosition.x + delta.x, gridSpacing) - primaryPosition.x,
						flowGraphSnapValue(primaryPosition.y + delta.y, gridSpacing) - primaryPosition.y
					};
				}

				for (auto& item : runtime.dragNodes)
				{
					if (item.node >= 0 && item.node < (i32)state->nodes.size())
						state->nodes[item.node].position = item.position + delta;
				}

				changed = true;
				layoutDirty = true;
				consumed = true;
			}
			else if (runtime.dragType == FlowGraphWidgetState::DragType::GroupResize
				&& runtime.resizeNode >= 0
				&& runtime.resizeNode < (i32)state->nodes.size())
			{
				f32 resizeZoom = (std::max)(state->zoom, 0.0001f);
				f32 resizeScale = (std::max)(uiScale * resizeZoom, 0.0001f);
				Point size = runtime.resizeStartSize + (mouse - runtime.resizeStartMouse) / resizeScale;

				if (state->snapToGrid)
				{
					f32 gridSpacing = settings.gridSpacing * uiScale;
					const Point& position = state->nodes[runtime.resizeNode].position;
					f32 snappedRight = flowGraphSnapValue(position.x + size.x * uiScale, gridSpacing);
					f32 snappedBottom = flowGraphSnapValue(position.y + size.y * uiScale, gridSpacing);

					size = {
						(snappedRight - position.x) / uiScale,
						(snappedBottom - position.y) / uiScale
					};
				}

				state->nodes[runtime.resizeNode].groupSize = {
					(std::max)(size.x, settings.groupMinWidth),
					(std::max)(size.y, settings.groupMinHeight)
				};

				changed = true;
				layoutDirty = true;
				consumed = true;
			}
			else if (runtime.dragType == FlowGraphWidgetState::DragType::Pan)
			{
				state->pan = runtime.panStart + (mouse - runtime.dragStartMouse);
				changed = true;
				layoutDirty = true;
				consumed = true;
			}
			else if (runtime.dragType == FlowGraphWidgetState::DragType::RightClick)
			{
				consumed = true;
			}
			else if (runtime.dragType == FlowGraphWidgetState::DragType::Link)
			{
				consumed = true;
			}
			else if (runtime.dragType == FlowGraphWidgetState::DragType::BoxSelect)
			{
				runtime.boxEnd = mouse;
				forceRepaint();
				consumed = true;
			}
		}

		if (event.type == InputEvent::Type::MouseUp)
		{
			if (event.mouse.button == MouseButton::Left)
			{
				if (runtime.dragType == FlowGraphWidgetState::DragType::Link)
				{
					bool created = false;

					if (runtime.linkFromInput)
					{
						if (hoverOutputNode >= 0
							&& flowGraphCanConnect(*state, hoverOutputNode, hoverOutputSlot, runtime.linkNode, runtime.linkSlot))
						{
							flowGraphInsertLink(*state, hoverOutputNode, hoverOutputSlot, runtime.linkNode, runtime.linkSlot);
							changed = true;
							created = true;
						}
					}
					else if (hoverInputNode >= 0
						&& flowGraphCanConnect(*state, runtime.linkNode, runtime.linkSlot, hoverInputNode, hoverInputSlot))
					{
						flowGraphInsertLink(*state, runtime.linkNode, runtime.linkSlot, hoverInputNode, hoverInputSlot);
						changed = true;
						created = true;
					}

					runtime.dragType = FlowGraphWidgetState::DragType::None;

					// dropping on a node body counts as empty space unless an actual
					// slot is under the mouse, so the create popup still shows up
					bool menuOpened = !created
						&& hoverInputNode < 0 && hoverOutputNode < 0
						&& openCreateMenu(mouse);

					if (!menuOpened)
						resetPendingLink();

					endCapture();
					forceRepaint();
					consumed = true;
				}
				else if (runtime.dragType == FlowGraphWidgetState::DragType::Node)
				{
					runtime.dragType = FlowGraphWidgetState::DragType::None;
					runtime.dragNode = -1;
					runtime.dragNodes.clear();
					endCapture();
					forceRepaint();
					consumed = true;
				}
				else if (runtime.dragType == FlowGraphWidgetState::DragType::GroupResize)
				{
					runtime.dragType = FlowGraphWidgetState::DragType::None;
					runtime.resizeNode = -1;
					endCapture();
					forceRepaint();
					consumed = true;
				}
				else if (runtime.dragType == FlowGraphWidgetState::DragType::BoxSelect)
				{
					Rect selectionRect = {
						(std::min)(runtime.boxStart.x, runtime.boxEnd.x),
						(std::min)(runtime.boxStart.y, runtime.boxEnd.y),
						fabsf(runtime.boxEnd.x - runtime.boxStart.x),
						fabsf(runtime.boxEnd.y - runtime.boxStart.y)
					};

					state->selectedNodes.clear();

					if (selectionRect.width > 0.0f && selectionRect.height > 0.0f)
					{
						for (i32 i = 0; i < (i32)state->nodes.size(); i++)
						{
							if (flowGraphRectsOverlap(layouts[i].rect, selectionRect))
								state->selectedNodes.push_back(i);
						}
					}

					state->selectedNode = state->selectedNodes.empty() ? -1 : state->selectedNodes.back();
					runtime.dragType = FlowGraphWidgetState::DragType::None;
					endCapture();
					changed = true;
					forceRepaint();
					consumed = true;
				}
			}
			else if (event.mouse.button == MouseButton::Right
				&& runtime.dragType == FlowGraphWidgetState::DragType::RightClick)
			{
				Point move = mouse - runtime.dragStartMouse;
				bool clicked = fabsf(move.x) <= 2.0f && fabsf(move.y) <= 2.0f;

				runtime.dragType = FlowGraphWidgetState::DragType::None;

				// right click without dragging opens the node create popup
				if (clicked)
				{
					resetPendingLink();
					openCreateMenu(runtime.dragStartMouse);
				}

				endCapture();
				forceRepaint();
				consumed = true;
			}
			else if (event.mouse.button == MouseButton::Middle
				&& runtime.dragType == FlowGraphWidgetState::DragType::Pan)
			{
				runtime.dragType = FlowGraphWidgetState::DragType::None;
				endCapture();
				forceRepaint();
				consumed = true;
			}
		}

		if (event.type == InputEvent::Type::Key && event.key.down && ctx->widget.focusedId == flowGraphId)
		{
			if (event.key.code == KeyCode::Delete)
			{
				std::vector<char> remove(state->nodes.size(), 0);
				bool anySelected = false;

				for (i32 i = 0; i < (i32)state->nodes.size(); i++)
				{
					if (flowGraphNodeSelected(*state, i))
					{
						remove[i] = 1;
						anySelected = true;
					}
				}

				if (anySelected)
				{
					std::vector<i32> remap(state->nodes.size(), -1);
					std::vector<FlowGraphNode> newNodes;

					newNodes.reserve(state->nodes.size());

					for (i32 i = 0; i < (i32)state->nodes.size(); i++)
					{
						if (!remove[i])
						{
							remap[i] = (i32)newNodes.size();
							newNodes.push_back(state->nodes[i]);
						}
					}

					state->nodes = newNodes;

					for (size_t i = 0; i < state->links.size();)
					{
						auto& link = state->links[i];
						bool validFrom = link.fromNode >= 0 && link.fromNode < (i32)remap.size() && remap[link.fromNode] >= 0;
						bool validTo = link.toNode >= 0 && link.toNode < (i32)remap.size() && remap[link.toNode] >= 0;

						if (!validFrom || !validTo)
						{
							state->links.erase(state->links.begin() + i);
							continue;
						}

						link.fromNode = remap[link.fromNode];
						link.toNode = remap[link.toNode];
						i++;
					}

					if (runtime.editingNode >= 0 && runtime.editingNode < (i32)remap.size())
						runtime.editingNode = remap[runtime.editingNode];

					flowGraphClearSelection(*state);
					runtime.dragType = FlowGraphWidgetState::DragType::None;
					runtime.dragNode = -1;
					runtime.resizeNode = -1;
					runtime.dragNodes.clear();
					resetPendingLink();
					endCapture();
					changed = true;
					layoutDirty = true;
					forceRepaint();
					consumed = true;
				}
			}
			else if (event.key.code == KeyCode::Esc)
			{
				runtime.dragType = FlowGraphWidgetState::DragType::None;
				runtime.linkNode = -1;
				runtime.linkSlot = -1;
				runtime.linkFromInput = false;
				runtime.resizeNode = -1;
				runtime.dragNodes.clear();
				endCapture();
				consumed = true;
			}
		}
	}

	if (widgetDisabled
		&& event.type == InputEvent::Type::MouseUp
		&& runtime.dragType != FlowGraphWidgetState::DragType::None)
	{
		runtime.dragType = FlowGraphWidgetState::DragType::None;
		runtime.dragNode = -1;
		runtime.resizeNode = -1;
		runtime.linkNode = -1;
		runtime.linkSlot = -1;
		runtime.linkFromInput = false;
		runtime.dragNodes.clear();
		endCapture();
	}

	if (event.type == InputEvent::Type::WindowLostFocus)
	{
		runtime.dragType = FlowGraphWidgetState::DragType::None;
		runtime.dragNode = -1;
		runtime.resizeNode = -1;
		runtime.linkNode = -1;
		runtime.linkSlot = -1;
		runtime.linkFromInput = false;
		runtime.dragNodes.clear();

		if (runtime.createMenuOpen)
			closeCreateMenu();

		endCapture();
	}

	if (layoutDirty)
		flowGraphComputeLayout(*state, settings, origin, uiScale, layouts);

	syncDrawOrder();

	f32 viewZoom = (std::max)(state->zoom, 0.0001f);

	if (consumed)
	{
		if (event.type == InputEvent::Type::MouseDown)
		{
			ctx->alreadyClickedOnSomething = true;

			if (ctx->popupIndex > 0)
				ctx->popupStack[ctx->popupIndex - 1].alreadyClickedOnSomething = true;
		}

		inputEventCancel();
	}

	// ------------------------------------------------------------------
	// drawing
	// ------------------------------------------------------------------

	ctx->renderer.pushClipRect(outerRect);

	ctx->renderer.cmdSetColor(settings.backgroundColor);
	ctx->renderer.cmdDrawFilledRectangle(outerRect);

	f32 gridSpacing = settings.gridSpacing * uiScale;

	if (gridSpacing <= 0.0f)
		gridSpacing = 1.0f;

	while (gridSpacing * viewZoom < settings.minGridScreenSpacing)
		gridSpacing *= 2.0f;

	while (gridSpacing * viewZoom > settings.minGridScreenSpacing * 8.0f)
		gridSpacing *= 0.5f;

	f32 screenSpacing = gridSpacing * viewZoom;

	if (screenSpacing > 0.0f)
	{
		i32 strongEvery = (i32)(std::max)(1u, settings.gridStrongEvery);
		i32 firstColumn = (i32)floorf(-state->pan.x / screenSpacing);
		i32 lastColumn = firstColumn + (i32)ceilf(outerRect.width / screenSpacing) + 1;
		i32 firstRow = (i32)floorf(-state->pan.y / screenSpacing);
		i32 lastRow = firstRow + (i32)ceilf(outerRect.height / screenSpacing) + 1;

		for (i32 column = firstColumn; column <= lastColumn; column++)
		{
			bool strong = (column % strongEvery) == 0;
			f32 x = outerRect.x + state->pan.x + (f32)column * screenSpacing;

			if (x < outerRect.x || x > outerRect.right())
				continue;

			ctx->renderer.cmdSetLineStyle(LineStyle(strong ? settings.gridStrongColor : settings.gridColor, 1.0f));
			ctx->renderer.cmdDrawLine({ x, outerRect.y }, { x, outerRect.bottom() });
		}

		for (i32 row = firstRow; row <= lastRow; row++)
		{
			bool strong = (row % strongEvery) == 0;
			f32 y = outerRect.y + state->pan.y + (f32)row * screenSpacing;

			if (y < outerRect.y || y > outerRect.bottom())
				continue;

			ctx->renderer.cmdSetLineStyle(LineStyle(strong ? settings.gridStrongColor : settings.gridColor, 1.0f));
			ctx->renderer.cmdDrawLine({ outerRect.x, y }, { outerRect.right(), y });
		}
	}

	f32 textScale = (std::min)(viewZoom, 1.0f);

	// groups are background containers: draw them before links and normal nodes,
	// and only order them among themselves
	{
		auto& groupBodyElem = ctx->theme->getElement(WidgetElementId::FlowGraphNodeBody);
		auto& groupHeaderElem = ctx->theme->getElement(WidgetElementId::FlowGraphNodeHeader);
		Font* groupTitleFont = groupHeaderElem.normalState().font;

		if (!groupTitleFont)
			groupTitleFont = groupBodyElem.normalState().font;

		auto* groupBodyStyle = groupBodyElem.currentStyle;
		f32 groupPaddingX = (groupBodyStyle ? groupBodyStyle->getParameter("paddingX", settings.nodePaddingX) : settings.nodePaddingX) * uiScale;

		for (size_t orderIndex = 0; orderIndex < runtime.drawOrder.size(); orderIndex++)
		{
			i32 index = runtime.drawOrder[orderIndex];
			auto& node = state->nodes[index];

			if (!node.isGroup)
				continue;

			auto& layout = layouts[index];
			bool selected = flowGraphNodeSelected(*state, index);
			bool hovered = hoverNode == index;
			bool dragging = runtime.dragType == FlowGraphWidgetState::DragType::Node && runtime.dragNode == index;
			ThemeElement::State* bodyState = &groupBodyElem.normalState();
			ThemeElement::State* headerState = &groupHeaderElem.normalState();

			if (selected)
			{
				bodyState = &groupBodyElem.focusedState();
				headerState = &groupHeaderElem.focusedState();
			}
			else if (dragging)
			{
				bodyState = &groupBodyElem.pressedState();
				headerState = &groupHeaderElem.pressedState();
			}
			else if (hovered)
			{
				bodyState = &groupBodyElem.hoveredState();
				headerState = &groupHeaderElem.hoveredState();
			}

			Color bodyColor = settings.groupBodyColor;
			Color headerColor = settings.groupHeaderColor;

			bodyColor.a *= settings.groupBodyAlpha;
			headerColor.a *= settings.groupHeaderAlpha;

			Image* bodyImage = bodyState->image ? bodyState->image : ctx->theme->whiteImage;
			Image* headerImage = headerState->image ? headerState->image : ctx->theme->whiteImage;

			ctx->renderer.cmdSetColor(bodyColor);
			ctx->renderer.cmdDrawImageBordered(bodyImage, bodyState->border, layout.rect, uiScale * viewZoom);
			ctx->renderer.cmdSetColor(headerColor);
			ctx->renderer.cmdDrawImageBordered(headerImage, headerState->border, layout.header, uiScale * viewZoom);

			if (runtime.editingNode != index)
			{
				Rect titleRect = {
					layout.header.x + groupPaddingX * viewZoom,
					layout.header.y,
					(layout.header.width / viewZoom - groupPaddingX * 2.0f) * viewZoom,
					layout.header.height
				};

				flowGraphDrawText(groupTitleFont, node.title.c_str(), titleRect, headerState->textColor, HAlignType::Left, textScale);
			}

			if (selected)
			{
				ctx->renderer.cmdSetLineStyle(LineStyle(settings.selectionColor, 1.5f * uiScale));
				ctx->renderer.cmdDrawRectangle(layout.rect);
			}

			Rect handleRect = flowGraphGroupResizeHandle(layout.rect, settings, uiScale, viewZoom);
			Color handleColor = settings.selectionColor;

			handleColor.a = (selected || hovered) ? 0.9f : 0.3f;
			flowGraphDrawGroupResizeHandle(handleRect, handleColor);
		}
	}

	f32 connectionWidth = settings.connectionWidth * uiScale;
	f32 connectionStub = settings.connectionStub * uiScale;
	std::vector<f32> flowPulses(state->links.size(), 0.0f);
	std::vector<i32> flowDepths(state->links.size(), -1);

	if (state->flowAnimationPlaying)
	{
		i32 startNode = flowGraphAnimationStartNode(*state);

		flowGraphCollectDownstreamLinks(*state, startNode, flowDepths);

		f32 cycle = (std::max)(settings.flowAnimationCycle, 0.1f);

		for (size_t i = 0; i < state->links.size() && i < flowDepths.size(); i++)
		{
			if (flowDepths[i] < 0)
				continue;

			f32 localTime = state->flowAnimationTime - (f32)flowDepths[i] * settings.flowAnimationDepthDelay;

			if (localTime < 0.0f)
				continue;

			f32 phase = fmodf(localTime, cycle) / cycle;

			flowPulses[i] = 0.5f - 0.5f * cosf(phase * 2.0f * 3.14159265f);
		}
	}

	auto linkTouchesHoveredSlot = [&](const FlowGraphLink& link)
	{
		if (hoverInputNode >= 0 && link.toNode == hoverInputNode && link.toSlot == hoverInputSlot)
			return true;

		if (hoverInputLabelNode >= 0 && link.toNode == hoverInputLabelNode && link.toSlot == hoverInputLabelSlot)
			return true;

		if (hoverOutputNode >= 0 && link.fromNode == hoverOutputNode && link.fromSlot == hoverOutputSlot)
			return true;

		return hoverOutputLabelNode >= 0 && link.fromNode == hoverOutputLabelNode && link.fromSlot == hoverOutputLabelSlot;
	};

	auto drawGraphLink = [&](const FlowGraphLink& link, bool highlighted, f32 pulse)
	{
		if (link.fromNode < 0 || link.fromNode >= (i32)state->nodes.size()
			|| link.toNode < 0 || link.toNode >= (i32)state->nodes.size())
			return;

		const auto& fromNode = state->nodes[link.fromNode];
		const auto& toNode = state->nodes[link.toNode];

		if (fromNode.isGroup || toNode.isGroup)
			return;

		if (link.fromSlot < 0 || link.fromSlot >= (i32)fromNode.outputs.size()
			|| link.toSlot < 0 || link.toSlot >= (i32)toNode.inputs.size())
			return;

		if (layouts[link.fromNode].outputSlots.size() <= (size_t)link.fromSlot
			|| layouts[link.toNode].inputSlots.size() <= (size_t)link.toSlot)
			return;

		Point from = layouts[link.fromNode].outputSlots[link.fromSlot];
		Point to = layouts[link.toNode].inputSlots[link.toSlot];
		f32 channelOffset = flowGraphLinkChannelOffset(*state, link.fromNode, link.fromSlot, link.toNode, link.toSlot,
			settings, uiScale, viewZoom);
		Color color = highlighted ? settings.connectionHighlightColor : settings.connectionColor;
		f32 width = highlighted ? connectionWidth * 1.5f : connectionWidth;

		if (pulse > 0.0f)
		{
			color = flowGraphMixColor(color, settings.flowAnimationColor, pulse * 0.85f);
			width += pulse * settings.flowAnimationWidth * uiScale;
		}

		flowGraphDrawConnection(from, to, connectionStub, channelOffset, state->linkStyle, color, width);
	};

	auto linkHighlighted = [&](size_t index)
	{
		return (i32)index == hoverLink || linkTouchesHoveredSlot(state->links[index]);
	};

	for (size_t i = 0; i < state->links.size(); i++)
		if (!linkHighlighted(i))
			drawGraphLink(state->links[i], false, flowPulses[i]);

	for (size_t i = 0; i < state->links.size(); i++)
		if (linkHighlighted(i))
			drawGraphLink(state->links[i], true, flowPulses[i]);

	if (state->flowAnimationPlaying)
	{
		u32 dotCount = (std::max)(1u, settings.flowAnimationDotCount);
		f32 dotRadius = (std::max)(2.0f * uiScale, settings.flowAnimationDotRadius * uiScale * viewZoom);
		Color glowColor = settings.flowAnimationColor;

		glowColor.a *= 0.25f;

		for (size_t i = 0; i < state->links.size() && i < flowDepths.size(); i++)
		{
			if (flowDepths[i] < 0)
				continue;

			const auto& link = state->links[i];

			if (link.fromNode < 0 || link.fromNode >= (i32)state->nodes.size()
				|| link.toNode < 0 || link.toNode >= (i32)state->nodes.size())
				continue;

			const auto& fromNode = state->nodes[link.fromNode];
			const auto& toNode = state->nodes[link.toNode];

			if (fromNode.isGroup || toNode.isGroup)
				continue;

			if (link.fromSlot < 0 || link.fromSlot >= (i32)fromNode.outputs.size()
				|| link.toSlot < 0 || link.toSlot >= (i32)toNode.inputs.size())
				continue;

			if (layouts[link.fromNode].outputSlots.size() <= (size_t)link.fromSlot
				|| layouts[link.toNode].inputSlots.size() <= (size_t)link.toSlot)
				continue;

			f32 localTime = state->flowAnimationTime - (f32)flowDepths[i] * settings.flowAnimationDepthDelay;

			if (localTime < 0.0f)
				continue;

			Point from = layouts[link.fromNode].outputSlots[link.fromSlot];
			Point to = layouts[link.toNode].inputSlots[link.toSlot];
			f32 channelOffset = flowGraphLinkChannelOffset(*state, link.fromNode, link.fromSlot, link.toNode, link.toSlot,
				settings, uiScale, viewZoom);
			std::vector<Point> path;

			flowGraphBuildConnectionPath(from, to, connectionStub, channelOffset, state->linkStyle, path);

			f32 pathLength = flowGraphConnectionPathLength(path);

			if (pathLength <= 0.0001f)
				continue;

			f32 travel = localTime * settings.flowAnimationDotSpeed * uiScale;

			for (u32 dot = 0; dot < dotCount; dot++)
			{
				f32 distance = fmodf(travel + (f32)dot * pathLength / (f32)dotCount, pathLength);
				f32 t = distance / pathLength;
				Point position;

				if (!flowGraphSampleConnectionPath(path, t, position))
					continue;

				flowGraphDrawCircle(position, dotRadius * 2.0f, glowColor);
				flowGraphDrawCircle(position, dotRadius, settings.flowAnimationColor);
			}
		}
	}

	auto& nodeBodyElem = ctx->theme->getElement(WidgetElementId::FlowGraphNodeBody);
	auto& nodeHeaderElem = ctx->theme->getElement(WidgetElementId::FlowGraphNodeHeader);
	auto& inputSlotElem = ctx->theme->getElement(WidgetElementId::FlowGraphInputSlot);
	auto& outputSlotElem = ctx->theme->getElement(WidgetElementId::FlowGraphOutputSlot);

	Font* bodyFont = nodeBodyElem.normalState().font;
	Font* titleFont = nodeHeaderElem.normalState().font;

	if (!bodyFont)
		bodyFont = ctx->theme->getElement(WidgetElementId::LabelBody).normalState().font;

	if (!titleFont)
		titleFont = bodyFont;

	auto* nodeBodyStyle = nodeBodyElem.currentStyle;
	f32 paddingX = (nodeBodyStyle ? nodeBodyStyle->getParameter("paddingX", settings.nodePaddingX) : settings.nodePaddingX) * uiScale;

	// connected slots get an extra pin circle centered on the node edge and drawn
	// before the node body, so half of it stays visible outside the node
	for (size_t orderIndex = 0; orderIndex < runtime.drawOrder.size(); orderIndex++)
	{
		i32 index = runtime.drawOrder[orderIndex];
		auto& node = state->nodes[index];
		auto& layout = layouts[index];
		f32 pinRadius = layout.slotRadius;

		if (node.isGroup || node.collapsed)
			continue;

		for (size_t slot = 0; slot < node.inputs.size() && slot < layout.inputSlots.size(); slot++)
		{
			if (!flowGraphInputConnected(*state, index, (i32)slot))
				continue;

			Color pinColor = flowGraphResolveSlotColor(*state, settings, inputSlotElem, node.inputs[slot].type, true, false);
			flowGraphDrawSlot(inputSlotElem.normalState(), { layout.rect.x, layout.inputSlots[slot].y }, pinRadius, pinColor, uiScale * viewZoom);
		}

		for (size_t slot = 0; slot < node.outputs.size() && slot < layout.outputSlots.size(); slot++)
		{
			if (!flowGraphOutputConnected(*state, index, (i32)slot))
				continue;

			Color pinColor = flowGraphResolveSlotColor(*state, settings, outputSlotElem, node.outputs[slot].type, true, false);
			flowGraphDrawSlot(outputSlotElem.normalState(), { layout.rect.right(), layout.outputSlots[slot].y }, pinRadius, pinColor, uiScale * viewZoom);
		}
	}

	const FlowGraphLink* hoveredLink = hoverLink >= 0 && hoverLink < (i32)state->links.size()
		? &state->links[hoverLink]
		: nullptr;

	for (size_t orderIndex = 0; orderIndex < runtime.drawOrder.size(); orderIndex++)
	{
		i32 index = runtime.drawOrder[orderIndex];
		auto& node = state->nodes[index];

		if (node.isGroup)
			continue;

		auto& layout = layouts[index];
		bool selected = flowGraphNodeSelected(*state, (i32)index);
		bool hovered = hoverNode == (i32)index;
		bool dragging = runtime.dragType == FlowGraphWidgetState::DragType::Node && runtime.dragNode == (i32)index;
		ThemeElement::State* bodyState = &nodeBodyElem.normalState();
		ThemeElement::State* headerState = &nodeHeaderElem.normalState();

		if (selected)
		{
			bodyState = &nodeBodyElem.focusedState();
			headerState = &nodeHeaderElem.focusedState();
		}
		else if (dragging)
		{
			bodyState = &nodeBodyElem.pressedState();
			headerState = &nodeHeaderElem.pressedState();
		}
		else if (hovered)
		{
			bodyState = &nodeBodyElem.hoveredState();
			headerState = &nodeHeaderElem.hoveredState();
		}

		Image* bodyImage = bodyState->image ? bodyState->image : ctx->theme->whiteImage;
		Image* headerImage = headerState->image ? headerState->image : ctx->theme->whiteImage;

		ctx->renderer.cmdSetColor(bodyState->color);
		ctx->renderer.cmdDrawImageBordered(bodyImage, bodyState->border, layout.rect, uiScale * viewZoom);
		ctx->renderer.cmdSetColor(headerState->color);
		ctx->renderer.cmdDrawImageBordered(headerImage, headerState->border, layout.header, uiScale * viewZoom);

		if (!(runtime.editingNode == (i32)index))
		{
			f32 titleRight = layout.collapseButton.x - 4.0f * uiScale * viewZoom;
			Rect titleRect = {
				layout.header.x + paddingX * viewZoom,
				layout.header.y,
				(std::max)(0.0f, titleRight - (layout.header.x + paddingX * viewZoom)),
				layout.header.height
			};

			flowGraphDrawText(titleFont, node.title.c_str(), titleRect, headerState->textColor, HAlignType::Left, textScale);
		}

		Color collapseColor = headerState->textColor;

		collapseColor.a *= (selected || hovered) ? 0.9f : 0.45f;
		flowGraphDrawCollapseArrow(layout.collapseButton, node.collapsed, collapseColor);

		bool showSlotLabels = textScale >= settings.slotLabelMinScale;

		if (node.collapsed)
		{
			if (selected)
			{
				ctx->renderer.cmdSetLineStyle(LineStyle(settings.selectionColor, 1.5f * uiScale));
				ctx->renderer.cmdDrawRectangle(layout.rect);
			}

			continue;
		}

		for (size_t slot = 0; slot < node.inputs.size(); slot++)
		{
			const Point& center = layout.inputSlots[slot];
			bool linkFromThisInput = runtime.dragType == FlowGraphWidgetState::DragType::Link
				&& runtime.linkFromInput && runtime.linkNode == (i32)index && runtime.linkSlot == (i32)slot;
			bool linkTarget = runtime.dragType == FlowGraphWidgetState::DragType::Link
				&& !runtime.linkFromInput && hoverInputNode == (i32)index && hoverInputSlot == (i32)slot;
			bool hoveredSlot = (hoverInputNode == (i32)index && hoverInputSlot == (i32)slot)
				|| (hoverInputLabelNode == (i32)index && hoverInputLabelSlot == (i32)slot);
			bool hoveredLinkEndpoint = hoveredLink && hoveredLink->toNode == (i32)index && hoveredLink->toSlot == (i32)slot;
			bool connected = flowGraphInputConnected(*state, (i32)index, (i32)slot);
			bool highlighted = hoveredSlot || linkFromThisInput || linkTarget || hoveredLinkEndpoint;
			ThemeElement::State* slotState = highlighted ? &inputSlotElem.hoveredState() : &inputSlotElem.normalState();
			Color slotColor = flowGraphResolveSlotColor(*state, settings, inputSlotElem, node.inputs[slot].type, connected, highlighted);

			if (linkTarget
				&& !flowGraphCanConnect(*state, runtime.linkNode, runtime.linkSlot, hoverInputNode, hoverInputSlot))
			{
				slotColor = settings.invalidConnectionColor;
			}

			flowGraphDrawSlot(*slotState, center, layout.slotRadius, slotColor, uiScale * viewZoom);

			if (showSlotLabels)
			{
				Color labelColor = highlighted ? settings.textColor : settings.dimTextColor;
				flowGraphDrawText(bodyFont, node.inputs[slot].name.c_str(), layout.inputLabels[slot], labelColor, HAlignType::Left, textScale);
			}
		}

		for (size_t slot = 0; slot < node.outputs.size(); slot++)
		{
			const Point& center = layout.outputSlots[slot];
			bool linkSource = runtime.dragType == FlowGraphWidgetState::DragType::Link
				&& !runtime.linkFromInput && runtime.linkNode == (i32)index && runtime.linkSlot == (i32)slot;
			bool linkTarget = runtime.dragType == FlowGraphWidgetState::DragType::Link
				&& runtime.linkFromInput && hoverOutputNode == (i32)index && hoverOutputSlot == (i32)slot;
			bool hoveredSlot = (hoverOutputNode == (i32)index && hoverOutputSlot == (i32)slot)
				|| (hoverOutputLabelNode == (i32)index && hoverOutputLabelSlot == (i32)slot);
			bool hoveredLinkEndpoint = hoveredLink && hoveredLink->fromNode == (i32)index && hoveredLink->fromSlot == (i32)slot;
			bool connected = flowGraphOutputConnected(*state, (i32)index, (i32)slot);
			bool highlighted = linkSource || linkTarget || hoveredSlot || hoveredLinkEndpoint;
			ThemeElement::State* slotState = highlighted ? &outputSlotElem.hoveredState() : &outputSlotElem.normalState();
			Color slotColor = flowGraphResolveSlotColor(*state, settings, outputSlotElem, node.outputs[slot].type, connected, highlighted);

			if (linkTarget
				&& !flowGraphCanConnect(*state, hoverOutputNode, hoverOutputSlot, runtime.linkNode, runtime.linkSlot))
			{
				slotColor = settings.invalidConnectionColor;
			}

			flowGraphDrawSlot(*slotState, center, layout.slotRadius, slotColor, uiScale * viewZoom);

			if (showSlotLabels)
			{
				Color labelColor = highlighted ? settings.textColor : settings.dimTextColor;
				flowGraphDrawText(bodyFont, node.outputs[slot].name.c_str(), layout.outputLabels[slot], labelColor, HAlignType::Right, textScale);
			}
		}

		if (node.previewHeight > 0.0f && node.drawPreview)
		{
			ctx->renderer.pushClipRect(layout.preview);
			node.drawPreview(node, layout.preview);
			ctx->renderer.popClipRect();
		}

		if (selected)
		{
			ctx->renderer.cmdSetLineStyle(LineStyle(settings.selectionColor, 1.5f * uiScale));
			ctx->renderer.cmdDrawRectangle(layout.rect);
		}
	}

	if (runtime.dragType == FlowGraphWidgetState::DragType::Link
		&& runtime.linkNode >= 0 && runtime.linkNode < (i32)layouts.size())
	{
		if (runtime.linkFromInput)
		{
			const auto& node = state->nodes[runtime.linkNode];

			if (!node.isGroup && runtime.linkSlot >= 0 && runtime.linkSlot < (i32)node.inputs.size()
				&& (size_t)runtime.linkSlot < layouts[runtime.linkNode].inputSlots.size())
			{
				Point from = mouse;
				Point to = layouts[runtime.linkNode].inputSlots[runtime.linkSlot];
				bool validTarget = hoverOutputNode >= 0
					&& flowGraphCanConnect(*state, hoverOutputNode, hoverOutputSlot, runtime.linkNode, runtime.linkSlot);
				Color color = validTarget ? settings.validConnectionColor : settings.invalidConnectionColor;
				f32 channelOffset = validTarget
					? flowGraphLinkChannelOffset(*state, hoverOutputNode, hoverOutputSlot, runtime.linkNode, runtime.linkSlot,
						settings, uiScale, viewZoom)
					: 0.0f;

				if (validTarget && hoverOutputNode < (i32)layouts.size()
					&& (size_t)hoverOutputSlot < layouts[hoverOutputNode].outputSlots.size())
					from = layouts[hoverOutputNode].outputSlots[hoverOutputSlot];

				flowGraphDrawConnection(from, to, connectionStub, channelOffset, state->linkStyle, color, connectionWidth);
			}
		}
		else
		{
			const auto& node = state->nodes[runtime.linkNode];

			if (!node.isGroup && runtime.linkSlot >= 0 && runtime.linkSlot < (i32)node.outputs.size()
				&& (size_t)runtime.linkSlot < layouts[runtime.linkNode].outputSlots.size())
			{
				Point from = layouts[runtime.linkNode].outputSlots[runtime.linkSlot];
				Point to = mouse;
				bool validTarget = hoverInputNode >= 0
					&& flowGraphCanConnect(*state, runtime.linkNode, runtime.linkSlot, hoverInputNode, hoverInputSlot);
				Color color = validTarget ? settings.validConnectionColor : settings.invalidConnectionColor;
				f32 channelOffset = validTarget
					? flowGraphLinkChannelOffset(*state, runtime.linkNode, runtime.linkSlot, hoverInputNode, hoverInputSlot,
						settings, uiScale, viewZoom)
					: 0.0f;

				if (validTarget && hoverInputNode < (i32)layouts.size()
					&& (size_t)hoverInputSlot < layouts[hoverInputNode].inputSlots.size())
					to = layouts[hoverInputNode].inputSlots[hoverInputSlot];

				flowGraphDrawConnection(from, to, connectionStub, channelOffset, state->linkStyle, color, connectionWidth);
			}
		}
	}

	if (runtime.dragType == FlowGraphWidgetState::DragType::BoxSelect)
	{
		Rect selectionRect = {
			(std::min)(runtime.boxStart.x, runtime.boxEnd.x),
			(std::min)(runtime.boxStart.y, runtime.boxEnd.y),
			fabsf(runtime.boxEnd.x - runtime.boxStart.x),
			fabsf(runtime.boxEnd.y - runtime.boxStart.y)
		};

		if (selectionRect.width > 0.0f && selectionRect.height > 0.0f)
		{
			ctx->renderer.cmdSetColor(settings.selectionFillColor);
			ctx->renderer.cmdDrawFilledRectangle(selectionRect);
			ctx->renderer.cmdSetLineStyle(LineStyle(settings.selectionColor, 1.0f * uiScale));
			ctx->renderer.cmdDrawRectangle(selectionRect);
		}
	}

	if (runtime.editingNode >= 0 && runtime.editingNode < (i32)state->nodes.size())
	{
		Rect titleRect = layouts[runtime.editingNode].header;
		char renameInputId[64];
		snprintf(renameInputId, sizeof(renameInputId), "##flowgraphRename_%llu", (unsigned long long)flowGraphId);

		if (ctx->event.type == InputEvent::Type::Key
			&& ctx->event.key.down
			&& ctx->event.key.code == KeyCode::Esc)
		{
			runtime.renameCancelled = true;
		}

		if (runtime.renameJustStarted)
		{
			textInputStartEdit(renameInputId);
			runtime.renameJustStarted = false;
		}

		Point savedPosition = ctx->position;
		WidgetId savedId = ctx->id;

		widgetPushPosition();
		widgetSetPosition({ titleRect.x + paddingX * viewZoom, titleRect.y + 2.0f * uiScale });
		widgetSetNextWidth((std::max)(1.0f, (titleRect.width - paddingX * 2.0f * viewZoom) / uiScale));
		widgetSetNextHeight((std::max)(1.0f, titleRect.height / uiScale - 4.0f));

		textInput(renameInputId, runtime.renameText, sizeof(runtime.renameText), TextInputFlags::AutoSelectAll);

		bool focused = widgetIsFocused() && !widgetIsChangeEnded();

		widgetPopPosition();
		ctx->position = savedPosition;
		ctx->id = savedId;

		if (!focused)
		{
			if (!runtime.renameCancelled && runtime.renameText[0])
			{
				state->nodes[runtime.editingNode].title = runtime.renameText;
				changed = true;
			}

			runtime.editingNode = -1;
			runtime.renameCancelled = false;
			forceRepaint();
		}
	}

	if (widgetDisabled)
	{
		ctx->renderer.cmdSetColor(settings.disabledOverlayColor);
		ctx->renderer.cmdDrawFilledRectangle(outerRect);
	}

	ctx->renderer.popClipRect();

	if (!runtime.createMenuOpen && runtime.dragType == FlowGraphWidgetState::DragType::None)
	{
		std::string slotTip;

		if (hoverInputNode >= 0)
		{
			for (const auto& link : state->links)
			{
				if (link.toNode != hoverInputNode || link.toSlot != hoverInputSlot)
					continue;

				if (link.fromNode < 0 || link.fromNode >= (i32)state->nodes.size())
					continue;

				const auto& connectedNode = state->nodes[link.fromNode];

				if (link.fromSlot < 0 || link.fromSlot >= (i32)connectedNode.outputs.size())
					continue;

				if (!slotTip.empty())
					slotTip += ", ";

				slotTip += connectedNode.title;
				slotTip += " / ";
				slotTip += connectedNode.outputs[link.fromSlot].name;
			}
		}
		else if (hoverOutputNode >= 0)
		{
			for (const auto& link : state->links)
			{
				if (link.fromNode != hoverOutputNode || link.fromSlot != hoverOutputSlot)
					continue;

				if (link.toNode < 0 || link.toNode >= (i32)state->nodes.size())
					continue;

				const auto& connectedNode = state->nodes[link.toNode];

				if (link.toSlot < 0 || link.toSlot >= (i32)connectedNode.inputs.size())
					continue;

				if (!slotTip.empty())
					slotTip += ", ";

				slotTip += connectedNode.title;
				slotTip += " / ";
				slotTip += connectedNode.inputs[link.toSlot].name;
			}
		}

		if (!slotTip.empty())
		{
			char tooltipId[96];
			i32 tipNode = hoverInputNode >= 0 ? hoverInputNode : hoverOutputNode;
			i32 tipSlot = hoverInputNode >= 0 ? hoverInputSlot : hoverOutputSlot;

			snprintf(tooltipId, sizeof(tooltipId), "##flowGraphSlotTip_%llu_%d_%d_%d",
				(unsigned long long)flowGraphId, tipNode, tipSlot, hoverInputNode >= 0 ? 0 : 1);

			WidgetId savedId = ctx->id;
			WidgetId savedHoveredId = ctx->widget.hoveredId;

			ctx->id = genId(tooltipId);
			ctx->widget.hoveredId = ctx->id;
			tooltip(slotTip.c_str());
			ctx->id = savedId;
			ctx->widget.hoveredId = savedHoveredId;
		}
	}

	if (runtime.createMenuOpen)
	{
		bool hasFixedSlot = runtime.linkNode >= 0;
		bool fixedValid = true;

		if (hasFixedSlot)
		{
			fixedValid = runtime.linkNode < (i32)state->nodes.size();

			if (fixedValid && runtime.linkFromInput)
				fixedValid = runtime.linkSlot >= 0 && runtime.linkSlot < (i32)state->nodes[runtime.linkNode].inputs.size();
			else if (fixedValid)
				fixedValid = runtime.linkSlot >= 0 && runtime.linkSlot < (i32)state->nodes[runtime.linkNode].outputs.size();
		}

		if (!fixedValid)
		{
			closeCreateMenu();
		}
		else
		{
			u32 fixedType = hasFixedSlot
				? (runtime.linkFromInput
					? state->nodes[runtime.linkNode].inputs[runtime.linkSlot].type
					: state->nodes[runtime.linkNode].outputs[runtime.linkSlot].type)
				: 0u;

			auto templateCompatible = [&](const FlowGraphNodeTemplate& nodeTemplate)
			{
				if (!hasFixedSlot)
					return true;

				if (runtime.linkFromInput)
				{
					for (const auto& output : nodeTemplate.node.outputs)
						if (flowGraphCanConnectTypes(*state, output.type, fixedType))
							return true;
				}
				else
				{
					for (const auto& input : nodeTemplate.node.inputs)
						if (flowGraphCanConnectTypes(*state, fixedType, input.type))
							return true;
				}

				return false;
			};

			auto templateMatches = [&](const FlowGraphNodeTemplate& nodeTemplate)
			{
				return flowGraphTextMatches(nodeTemplate.name.c_str(), runtime.createMenuFilter)
					|| flowGraphTextMatches(nodeTemplate.category.c_str(), runtime.createMenuFilter);
			};

			i32 chosenTemplate = -1;

			char createMenuId[64];
			char createFilterId[64];
			char createScrollId[64];
			snprintf(createMenuId, sizeof(createMenuId), "##flowGraphCreateMenu_%llu", (unsigned long long)flowGraphId);
			snprintf(createFilterId, sizeof(createFilterId), "##flowGraphCreateFilter_%llu", (unsigned long long)flowGraphId);
			snprintf(createScrollId, sizeof(createScrollId), "##flowGraphCreateScroll_%llu", (unsigned long long)flowGraphId);

			popupBegin(createMenuId, 280.0f,
				PopupFlags::CustomPosition | PopupFlags::TopMost, runtime.createMenuPosition);

			if (runtime.createMenuJustOpened)
			{
				textInputStartEdit(createFilterId);
				runtime.createMenuJustOpened = false;
			}

			textInput(createFilterId, runtime.createMenuFilter, sizeof(runtime.createMenuFilter),
				TextInputFlags::None, "Filter nodes...");
			line();

			scrollViewBegin(createScrollId, 220.0f, runtime.createMenuScroll.y, 0.0f,
				ScrollViewFlags::NoHorizontalScroll | ScrollViewFlags::NoBorder | ScrollViewFlags::NoPadding);

			std::vector<std::string> categories;
			bool anyShown = false;

			for (const auto& nodeTemplate : state->nodeTemplates)
			{
				if (!templateCompatible(nodeTemplate) || !templateMatches(nodeTemplate))
					continue;

				bool knownCategory = false;

				for (const auto& category : categories)
					if (category == nodeTemplate.category)
						knownCategory = true;

				if (!knownCategory)
					categories.push_back(nodeTemplate.category);
			}

			for (const auto& category : categories)
			{
				bool categoryHasItems = false;

				for (const auto& nodeTemplate : state->nodeTemplates)
				{
					if (nodeTemplate.category == category && templateCompatible(nodeTemplate) && templateMatches(nodeTemplate))
					{
						categoryHasItems = true;
						break;
					}
				}

				if (!categoryHasItems)
					continue;

				anyShown = true;

				if (treeNodeBegin(category.c_str()))
				{
					for (size_t i = 0; i < state->nodeTemplates.size(); i++)
					{
						const auto& nodeTemplate = state->nodeTemplates[i];

						if (nodeTemplate.category != category || !templateCompatible(nodeTemplate) || !templateMatches(nodeTemplate))
							continue;

						idPush((void*)(uintptr_t)i);

						if (selectable(nodeTemplate.name.c_str()))
							chosenTemplate = (i32)i;

						idPop();
					}

					treeNodeEnd();
				}
			}

			if (!anyShown)
				label("No compatible nodes");

			runtime.createMenuScroll = scrollViewEnd();
			popupEnd();

			auto& closedPopup = ctx->popupStack[ctx->popupIndex];
			runtime.createMenuRect = { closedPopup.position.x, closedPopup.position.y, closedPopup.width, closedPopup.height };

			if (chosenTemplate >= 0 && chosenTemplate < (i32)state->nodeTemplates.size())
			{
				const auto& nodeTemplate = state->nodeTemplates[chosenTemplate];
				FlowGraphNode newNode = nodeTemplate.node;

				newNode.position = (runtime.createMenuPosition - origin - state->pan) / viewZoom;
				state->nodes.push_back(newNode);

				i32 newNodeIndex = (i32)state->nodes.size() - 1;

				if (hasFixedSlot && runtime.linkFromInput)
				{
					for (size_t slot = 0; slot < newNode.outputs.size(); slot++)
					{
						if (!flowGraphCanConnectTypes(*state, newNode.outputs[slot].type, fixedType))
							continue;

						flowGraphInsertLink(*state, newNodeIndex, (i32)slot, runtime.linkNode, runtime.linkSlot);
						break;
					}
				}
				else if (hasFixedSlot)
				{
					for (size_t slot = 0; slot < newNode.inputs.size(); slot++)
					{
						if (!flowGraphCanConnectTypes(*state, fixedType, newNode.inputs[slot].type))
							continue;

						flowGraphInsertLink(*state, runtime.linkNode, runtime.linkSlot, newNodeIndex, (i32)slot);
						break;
					}
				}

				state->selectedNode = newNodeIndex;
				state->selectedNodes.clear();
				closeCreateMenu();
				changed = true;
				forceRepaint();
			}
		}
	}

	return changed;
}

bool flowgraphFitAll(FlowGraphState* state)
{
	if (!state || state->nodes.empty()
		|| state->viewRect.width <= 0.0f || state->viewRect.height <= 0.0f)
		return false;

	FlowGraphSettings settings = ctx->settings.flowgraph;

	if (settings.useThemeColors)
		flowGraphApplyThemeColors(settings);

	FlowGraphState measure = *state;
	measure.pan = { 0, 0 };
	measure.zoom = 1.0f;

	std::vector<FlowGraphNodeLayout> layouts;

	flowGraphComputeLayout(measure, settings, { 0, 0 }, ctx->scale, layouts);

	if (layouts.empty())
		return false;

	Rect bounds = layouts[0].rect;
	f32 minX = bounds.x;
	f32 minY = bounds.y;
	f32 maxX = bounds.right();
	f32 maxY = bounds.bottom();

	for (size_t i = 1; i < layouts.size(); i++)
	{
		minX = (std::min)(minX, layouts[i].rect.x);
		minY = (std::min)(minY, layouts[i].rect.y);
		maxX = (std::max)(maxX, layouts[i].rect.right());
		maxY = (std::max)(maxY, layouts[i].rect.bottom());
	}

	f32 padding = 20.0f * ctx->scale;
	f32 contentWidth = (std::max)(maxX - minX, 1.0f);
	f32 contentHeight = (std::max)(maxY - minY, 1.0f);
	f32 zoomX = (state->viewRect.width - padding * 2.0f) / contentWidth;
	f32 zoomY = (state->viewRect.height - padding * 2.0f) / contentHeight;
	f32 zoom = (std::max)(settings.minZoom, (std::min)(settings.maxZoom, (std::min)(zoomX, zoomY)));
	Point center = { minX + contentWidth * 0.5f, minY + contentHeight * 0.5f };

	state->zoom = zoom;
	state->pan = {
		state->viewRect.width * 0.5f - center.x * zoom,
		state->viewRect.height * 0.5f - center.y * zoom
	};

	return true;
}

} // namespace hui
