#include <float.h>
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
struct Plot3DCamera
{
	Point3 eye, right, up, forward;
	Point center;
	f32 focal = 1.0f;
	f32 nearPlane = 0.01f;

	Point3 toCamera(const Point3& point) const
	{
		Point3 relative = point - eye;

		return { relative.dot(right), relative.dot(up), relative.dot(forward) };
	}

	Point projectCamera(const Point3& cameraPoint) const
	{
		return {
			center.x + cameraPoint.x / cameraPoint.z * focal,
			center.y - cameraPoint.y / cameraPoint.z * focal
		};
	}
};

struct Plot3DPrimitive
{
	enum class Type
	{
		Triangle,
		Line,
		Point
	};

	Type type = Type::Triangle;
	Point p0, p1, p2;
	Color color = Color::white;
	f32 depth = 0.0f;
	f32 width = 1.0f;
	f32 size = 2.0f;
};

struct Plot3DLegendEntry
{
	std::string label;
	Color color = Color::white;
	bool hidden = false;
};

struct Plot3DLegendLayout
{
	Rect rect;
	std::vector<Rect> rows;
};

static void plot3dApplyThemeColors(Plot3DSettings& settings)
{
	auto& bodyElem = ctx->theme->getElement(WidgetElementId::Plot3DBody);
	auto* bodyStyle = bodyElem.currentStyle;

	if (bodyStyle)
	{
		settings.backgroundColor = bodyStyle->getColorParameter("backgroundColor", settings.backgroundColor);
		settings.gridColor = bodyStyle->getColorParameter("gridColor", settings.gridColor);
		settings.gridStrongColor = bodyStyle->getColorParameter("gridStrongColor", settings.gridStrongColor);
		settings.axisColor = bodyStyle->getColorParameter("axisColor", settings.axisColor);
		settings.boxColor = bodyStyle->getColorParameter("boxColor", settings.boxColor);
		settings.legendBackgroundColor = bodyStyle->getColorParameter("legendBackgroundColor", settings.legendBackgroundColor);
		settings.legendBorderColor = bodyStyle->getColorParameter("legendBorderColor", settings.legendBorderColor);
	}

	settings.textColor = bodyElem.normalState().textColor;
	settings.dimTextColor = bodyStyle
		? bodyStyle->getColorParameter("dimTextColor", settings.dimTextColor)
		: settings.dimTextColor;
}

static Point plot3dTextSize(Font* font, const char* text)
{
	if (!font || !text || !text[0])
		return { 0, 0 };

	FontTextSize size = ctx->renderer.computeSizeOrDrawText(
		text,
		Rect(0, 0, FLT_MAX, FLT_MAX),
		HAlignType::Left,
		VAlignType::Top,
		false,
		font);

	return { size.width, size.height };
}

static void plot3dDrawText(
	Font* font,
	const char* text,
	const Rect& rect,
	const Color& color,
	HAlignType hAlign = HAlignType::Left,
	VAlignType vAlign = VAlignType::Center)
{
	if (!font || !text || !text[0])
		return;

	ctx->renderer.cmdSetFont(font);
	ctx->renderer.cmdSetColor(color);
	ctx->renderer.cmdDrawTextInBox(text, rect, hAlign, vAlign, true, true);
}

static f32 plot3dNiceStep(f32 rawStep)
{
	if (rawStep <= 0.0f || !std::isfinite(rawStep))
		return 1.0f;

	f32 exponent = floorf(log10f(rawStep));
	f32 base = powf(10.0f, exponent);
	f32 fraction = rawStep / base;
	f32 nice = fraction <= 1.0f ? 1.0f : fraction <= 2.0f ? 2.0f : fraction <= 5.0f ? 5.0f : 10.0f;

	return nice * base;
}

static void plot3dBuildTicks(f32 min, f32 max, f32 step, std::vector<f32>& ticks)
{
	ticks.clear();

	if (step <= 0.0f || !std::isfinite(step) || max <= min)
		return;

	f32 start = ceilf(min / step) * step;

	if (start < min)
		start += step;

	u32 guard = 0;

	for (f32 value = start; value <= max + step * 0.001f && guard < 256; value += step, guard++)
	{
		ticks.push_back(value);
	}
}

static void plot3dFormatValue(char* outText, u32 maxSize, f32 value, f32 step)
{
	i32 decimals = (i32)ceilf(-log10f(step > 0.0f ? step : 1.0f));
	decimals = std::max(0, std::min(decimals, 6));

	if (fabsf(value) < step * 0.0001f)
		value = 0.0f;

	f32 absValue = fabsf(value);

	if (absValue >= 10000000.0f || (absValue > 0.0f && absValue < 0.00001f))
		snprintf(outText, maxSize, "%.3g", value);
	else
		snprintf(outText, maxSize, "%.*f", decimals, value);
}

static Rect plot3dLocationRect(const Rect& area, const Point& size, PlotLocation location, f32 padding)
{
	f32 x = area.x + padding;
	f32 y = area.y + padding;

	switch (location)
	{
	case PlotLocation::North:
	case PlotLocation::Center:
	case PlotLocation::South:
		x = area.x + (area.width - size.x) * 0.5f;
		break;
	case PlotLocation::NorthEast:
	case PlotLocation::East:
	case PlotLocation::SouthEast:
		x = area.right() - size.x - padding;
		break;
	default:
		break;
	}

	switch (location)
	{
	case PlotLocation::West:
	case PlotLocation::Center:
	case PlotLocation::East:
		y = area.y + (area.height - size.y) * 0.5f;
		break;
	case PlotLocation::SouthWest:
	case PlotLocation::South:
	case PlotLocation::SouthEast:
		y = area.bottom() - size.y - padding;
		break;
	default:
		break;
	}

	return { x, y, size.x, size.y };
}

static Plot3DCamera plot3dBuildCamera(
	const Plot3DWidgetState& state,
	const Plot3DSettings& settings,
	const Rect& plotRect)
{
	f32 dx = state.xMax - state.xMin;
	f32 dy = state.yMax - state.yMin;
	f32 dz = state.zMax - state.zMin;
	f32 diagonal = sqrtf(dx * dx + dy * dy + dz * dz);

	if (diagonal < 0.0001f)
		diagonal = 1.0f;

	Point3 target = {
		(state.xMin + state.xMax) * 0.5f,
		(state.yMin + state.yMax) * 0.5f,
		(state.zMin + state.zMax) * 0.5f
	};

	f32 cp = cosf(state.pitch);
	f32 sp = sinf(state.pitch);
	f32 cy = cosf(state.yaw);
	f32 sy = sinf(state.yaw);
	Point3 direction = { cp * cy, sp, cp * sy };
	f32 distance = diagonal * settings.cameraDistance * state.zoom;

	Plot3DCamera camera;

	camera.eye = target + direction * distance;
	camera.forward = (target - camera.eye).getNormalized();

	Point3 worldUp = { 0, 1, 0 };
	camera.right = camera.forward.cross(worldUp).getNormalized();

	if (camera.right.getSquaredLength() < 0.000001f)
		camera.right = { 1, 0, 0 };

	camera.up = camera.right.cross(camera.forward).getNormalized();
	camera.center = plotRect.center() + state.pan;
	camera.focal = (std::min)(plotRect.width, plotRect.height) * settings.projectionScale;
	camera.nearPlane = (std::max)(distance * settings.nearPlane, 0.0001f);

	return camera;
}

static bool plot3dProjectPoint(const Plot3DCamera& camera, const Point3& point, Point& outPoint, f32& outDepth)
{
	Point3 cameraPoint = camera.toCamera(point);

	if (cameraPoint.z <= camera.nearPlane)
		return false;

	outPoint = camera.projectCamera(cameraPoint);
	outDepth = cameraPoint.z;

	return true;
}

static bool plot3dProjectSegment(
	const Plot3DCamera& camera,
	const Point3& a,
	const Point3& b,
	Point& outA,
	Point& outB,
	f32& outDepth)
{
	Point3 ca = camera.toCamera(a);
	Point3 cb = camera.toCamera(b);

	if (ca.z < camera.nearPlane && cb.z < camera.nearPlane)
		return false;

	if (ca.z < camera.nearPlane)
	{
		f32 t = (camera.nearPlane - ca.z) / (cb.z - ca.z);
		ca = ca + (cb - ca) * t;
		ca.z = camera.nearPlane;
	}
	else if (cb.z < camera.nearPlane)
	{
		f32 t = (camera.nearPlane - cb.z) / (ca.z - cb.z);
		cb = cb + (ca - cb) * t;
		cb.z = camera.nearPlane;
	}

	outA = camera.projectCamera(ca);
	outB = camera.projectCamera(cb);
	outDepth = (ca.z + cb.z) * 0.5f;

	return true;
}

static Color plot3dShadeColor(const Color& base, const Point3& normal, const Plot3DSettings& settings)
{
	Point3 light = settings.lightDirection.getNormalized();
	f32 amount = fabsf(normal.getNormalized().dot(light));
	f32 intensity = settings.ambientLight + (1.0f - settings.ambientLight) * amount;

	intensity = std::max(0.0f, std::min(intensity, 1.0f));

	return { base.r * intensity, base.g * intensity, base.b * intensity, base.a };
}

static void plot3dAddTriangle(
	std::vector<Plot3DPrimitive>& primitives,
	const Plot3DCamera& camera,
	const Plot3DSettings& settings,
	const Point3& a,
	const Point3& b,
	const Point3& c,
	const Color& color,
	bool cullBackFaces = false,
	f32 sortDepth = -1.0f)
{
	Point3 normal = (b - a).cross(c - a);

	if (normal.getSquaredLength() < 0.0000001f)
		return;

	if (cullBackFaces)
	{
		Point3 centroid = (a + b + c) / 3.0f;

		if (normal.dot(camera.eye - centroid) <= 0.0f)
			return;
	}

	Point3 input[3] = { camera.toCamera(a), camera.toCamera(b), camera.toCamera(c) };
	Point3 clipped[4];
	u32 clippedCount = 0;

	for (u32 i = 0; i < 3; i++)
	{
		const Point3& current = input[i];
		const Point3& previous = input[(i + 2) % 3];
		bool currentInside = current.z > camera.nearPlane;
		bool previousInside = previous.z > camera.nearPlane;

		if (currentInside != previousInside)
		{
			f32 t = (camera.nearPlane - previous.z) / (current.z - previous.z);
			clipped[clippedCount++] = previous + (current - previous) * t;
		}

		if (currentInside)
			clipped[clippedCount++] = current;
	}

	if (clippedCount < 3)
		return;

	Color triangleColor = plot3dShadeColor(color, normal, settings);
	f32 depth = sortDepth;

	if (depth < 0.0f)
	{
		depth = 0.0f;

		for (u32 i = 0; i < clippedCount; i++)
			depth += clipped[i].z;

		depth /= (f32)clippedCount;
	}

	for (u32 i = 1; i + 1 < clippedCount; i++)
	{
		Plot3DPrimitive primitive;

		primitive.type = Plot3DPrimitive::Type::Triangle;
		primitive.p0 = camera.projectCamera(clipped[0]);
		primitive.p1 = camera.projectCamera(clipped[i]);
		primitive.p2 = camera.projectCamera(clipped[i + 1]);
		primitive.color = triangleColor;
		primitive.depth = depth;
		primitives.push_back(primitive);
	}
}

static void plot3dAddLine(
	std::vector<Plot3DPrimitive>& primitives,
	const Plot3DCamera& camera,
	const Point3& a,
	const Point3& b,
	const Color& color,
	f32 width)
{
	Plot3DPrimitive primitive;
	f32 depth = 0.0f;

	if (!plot3dProjectSegment(camera, a, b, primitive.p0, primitive.p1, depth))
		return;

	primitive.type = Plot3DPrimitive::Type::Line;
	primitive.color = color;
	primitive.depth = depth;
	primitive.width = width;
	primitives.push_back(primitive);
}

static void plot3dAddPoint(
	std::vector<Plot3DPrimitive>& primitives,
	const Plot3DCamera& camera,
	const Point3& point,
	const Color& color,
	f32 size)
{
	Plot3DPrimitive primitive;
	f32 depth = 0.0f;

	if (!plot3dProjectPoint(camera, point, primitive.p0, depth))
		return;

	primitive.type = Plot3DPrimitive::Type::Point;
	primitive.color = color;
	primitive.depth = depth;
	primitive.size = size;
	primitives.push_back(primitive);
}

static void plot3dCollectSeriesPrimitives(
	const Plot3DBuildState& build,
	const Plot3DCamera& camera,
	const Plot3DSettings& settings,
	f32 scale,
	std::vector<Plot3DPrimitive>& primitives)
{
	for (const auto& series : build.series)
	{
		if (series.hidden)
			continue;

		switch (series.type)
		{
		case Plot3DSeries::Type::Line:
		{
			if (series.count == 1)
			{
				plot3dAddPoint(primitives, camera, series.points[0], series.color, series.lineWidth * scale * 2.0f);
				break;
			}

			u32 step = settings.maxLinePoints > 1
				? std::max(1u, (series.count + settings.maxLinePoints - 1) / settings.maxLinePoints)
				: 1;

			for (u32 i = step; i < series.count; i += step)
				plot3dAddLine(primitives, camera, series.points[i - step], series.points[i], series.color, series.lineWidth * scale);

			if (series.count > 1 && (series.count - 1) % step != 0)
			{
				u32 last = ((series.count - 1) / step) * step;
				plot3dAddLine(primitives, camera, series.points[last], series.points[series.count - 1], series.color, series.lineWidth * scale);
			}

			break;
		}

		case Plot3DSeries::Type::Scatter:
		{
			u32 step = settings.maxLinePoints > 1
				? std::max(1u, (series.count + settings.maxLinePoints - 1) / settings.maxLinePoints)
				: 1;
			f32 size = series.markerSize > 0.0f ? series.markerSize * scale : settings.pointSize * scale;

			for (u32 i = 0; i < series.count; i += step)
				plot3dAddPoint(primitives, camera, series.points[i], series.color, size);

			if (series.count > 0 && (series.count - 1) % step != 0)
				plot3dAddPoint(primitives, camera, series.points[series.count - 1], series.color, size);

			break;
		}

		case Plot3DSeries::Type::Bars:
		{
			for (u32 i = 0; i < series.count; i++)
			{
				const Point3& base = series.points[i];
				f32 height = series.heights[i];
				f32 half = series.barSize * 0.5f;
				f32 y0 = std::min(base.y, base.y + height);
				f32 y1 = std::max(base.y, base.y + height);

				Point3 b0 = { base.x - half, y0, base.z - half };
				Point3 b1 = { base.x + half, y0, base.z - half };
				Point3 b2 = { base.x + half, y0, base.z + half };
				Point3 b3 = { base.x - half, y0, base.z + half };
				Point3 t0 = { b0.x, y1, b0.z };
				Point3 t1 = { b1.x, y1, b1.z };
				Point3 t2 = { b2.x, y1, b2.z };
				Point3 t3 = { b3.x, y1, b3.z };

				// all faces of one bar share the bar depth, so the painter sort orders
				// whole bars instead of individual triangles; back faces are culled so
				// the remaining front faces of a convex box never overlap.
				// sort by the base footprint depth, ignoring the bar height: using the
				// center would make tall bars behind appear closer than short bars in front
				f32 barDepth = camera.toCamera(base).z
					+ fabsf(camera.forward.x) * half
					+ fabsf(camera.forward.z) * half;

				if (barDepth <= camera.nearPlane)
					continue;

				plot3dAddTriangle(primitives, camera, settings, b0, b1, b2, series.color, true, barDepth);
				plot3dAddTriangle(primitives, camera, settings, b0, b2, b3, series.color, true, barDepth);
				plot3dAddTriangle(primitives, camera, settings, t0, t2, t1, series.color, true, barDepth);
				plot3dAddTriangle(primitives, camera, settings, t0, t3, t2, series.color, true, barDepth);
				plot3dAddTriangle(primitives, camera, settings, b0, t0, t1, series.color, true, barDepth);
				plot3dAddTriangle(primitives, camera, settings, b0, t1, b1, series.color, true, barDepth);
				plot3dAddTriangle(primitives, camera, settings, b1, t1, t2, series.color, true, barDepth);
				plot3dAddTriangle(primitives, camera, settings, b1, t2, b2, series.color, true, barDepth);
				plot3dAddTriangle(primitives, camera, settings, b2, t2, t3, series.color, true, barDepth);
				plot3dAddTriangle(primitives, camera, settings, b2, t3, b3, series.color, true, barDepth);
				plot3dAddTriangle(primitives, camera, settings, b3, t3, t0, series.color, true, barDepth);
				plot3dAddTriangle(primitives, camera, settings, b3, t0, b0, series.color, true, barDepth);
			}

			break;
		}

		case Plot3DSeries::Type::Surface:
		{
			if (!series.points || series.rows < 2 || series.cols < 2)
				break;

			if (series.wireframe)
			{
				for (u32 row = 0; row < series.rows; row++)
				{
					for (u32 col = 0; col + 1 < series.cols; col++)
					{
						u32 index = row * series.cols + col;
						plot3dAddLine(primitives, camera, series.points[index], series.points[index + 1], series.color, series.lineWidth * scale);
					}
				}

				for (u32 row = 0; row + 1 < series.rows; row++)
				{
					for (u32 col = 0; col < series.cols; col++)
					{
						u32 index = row * series.cols + col;
						plot3dAddLine(primitives, camera, series.points[index], series.points[index + series.cols], series.color, series.lineWidth * scale);
					}
				}

				break;
			}

			for (u32 row = 0; row + 1 < series.rows; row++)
			{
				for (u32 col = 0; col + 1 < series.cols; col++)
				{
					u32 i00 = row * series.cols + col;
					u32 i10 = i00 + 1;
					u32 i01 = i00 + series.cols;
					u32 i11 = i01 + 1;

					plot3dAddTriangle(primitives, camera, settings, series.points[i00], series.points[i10], series.points[i11], series.color);
					plot3dAddTriangle(primitives, camera, settings, series.points[i00], series.points[i11], series.points[i01], series.color);
				}
			}

			break;
		}

		case Plot3DSeries::Type::Mesh:
		{
			if (!series.points || !series.indices)
				break;

			for (u32 i = 0; i + 2 < series.indexCount; i += 3)
			{
				u32 i0 = series.indices[i];
				u32 i1 = series.indices[i + 1];
				u32 i2 = series.indices[i + 2];

				if (i0 >= series.vertexCount || i1 >= series.vertexCount || i2 >= series.vertexCount)
					continue;

				plot3dAddTriangle(primitives, camera, settings, series.points[i0], series.points[i1], series.points[i2], series.color, series.cullBackFaces);
			}

			break;
		}

		default:
			break;
		}
	}
}

static void plot3dDrawPrimitives(std::vector<Plot3DPrimitive>& primitives)
{
	std::sort(primitives.begin(), primitives.end(), [](const Plot3DPrimitive& a, const Plot3DPrimitive& b)
	{
		return a.depth > b.depth;
	});

	for (const auto& primitive : primitives)
	{
		switch (primitive.type)
		{
		case Plot3DPrimitive::Type::Triangle:
			ctx->renderer.cmdDrawSolidTriangle(primitive.p0, primitive.p1, primitive.p2, primitive.color, primitive.color, primitive.color);
			break;

		case Plot3DPrimitive::Type::Line:
			ctx->renderer.cmdSetLineStyle(LineStyle(primitive.color, primitive.width));
			ctx->renderer.cmdDrawLine(primitive.p0, primitive.p1);
			break;

		case Plot3DPrimitive::Type::Point:
			ctx->renderer.cmdSetColor(primitive.color);
			ctx->renderer.cmdDrawFilledRectangle({
				primitive.p0.x - primitive.size * 0.5f,
				primitive.p0.y - primitive.size * 0.5f,
				primitive.size,
				primitive.size
			});
			break;
		}
	}
}

static void plot3dFitData(
	const Plot3DBuildState& build,
	Plot3DWidgetState& state,
	const Plot3DSettings& settings,
	bool autoFitX,
	bool autoFitY,
	bool autoFitZ)
{
	bool hasX = false, hasY = false, hasZ = false;
	f32 xMin = FLT_MAX, xMax = -FLT_MAX;
	f32 yMin = FLT_MAX, yMax = -FLT_MAX;
	f32 zMin = FLT_MAX, zMax = -FLT_MAX;

	auto include = [&](const Point3& point)
	{
		if (!std::isfinite(point.x) || !std::isfinite(point.y) || !std::isfinite(point.z))
			return;

		xMin = std::min(xMin, point.x);
		xMax = std::max(xMax, point.x);
		yMin = std::min(yMin, point.y);
		yMax = std::max(yMax, point.y);
		zMin = std::min(zMin, point.z);
		zMax = std::max(zMax, point.z);
		hasX = hasY = hasZ = true;
	};

	for (const auto& series : build.series)
	{
		if (series.hidden)
			continue;

		switch (series.type)
		{
		case Plot3DSeries::Type::Line:
		case Plot3DSeries::Type::Scatter:
		case Plot3DSeries::Type::Surface:
			for (u32 i = 0; i < series.count; i++)
				include(series.points[i]);

			break;

		case Plot3DSeries::Type::Mesh:
			for (u32 i = 0; i < series.vertexCount; i++)
				include(series.points[i]);

			break;

		case Plot3DSeries::Type::Bars:
		{
			for (u32 i = 0; i < series.count; i++)
			{
				const Point3& base = series.points[i];
				f32 height = series.heights[i];
				f32 half = series.barSize * 0.5f;

				include({ base.x - half, base.y, base.z - half });
				include({ base.x + half, base.y, base.z + half });
				include({ base.x - half, base.y + height, base.z - half });
				include({ base.x + half, base.y + height, base.z + half });
			}

			break;
		}

		case Plot3DSeries::Type::Text:
			include(series.textPosition);
			break;

		default:
			break;
		}
	}

	auto applyAxis = [&](bool enabled, f32& minValue, f32& maxValue, const f32* valuesMin, const f32* valuesMax, bool hasValues)
	{
		if (!enabled || !hasValues)
			return;

		f32 valueMin = *valuesMin;
		f32 valueMax = *valuesMax;

		if (valueMax - valueMin < settings.minAxisRange)
		{
			f32 center = (valueMin + valueMax) * 0.5f;
			valueMin = center - 0.5f;
			valueMax = center + 0.5f;
		}
		else
		{
			f32 padding = (valueMax - valueMin) * settings.autoFitPadding;
			valueMin -= padding;
			valueMax += padding;
		}

		minValue = valueMin;
		maxValue = valueMax;
	};

	applyAxis(autoFitX, state.xMin, state.xMax, &xMin, &xMax, hasX);
	applyAxis(autoFitY, state.yMin, state.yMax, &yMin, &yMax, hasY);
	applyAxis(autoFitZ, state.zMin, state.zMax, &zMin, &zMax, hasZ);
}

static void plot3dCollectLegendEntries(
	const Plot3DBuildState& build,
	std::vector<Plot3DLegendEntry>& entries)
{
	entries.clear();

	for (const auto& series : build.series)
	{
		if (series.label.empty())
			continue;

		Plot3DLegendEntry entry;

		entry.label = series.label;
		entry.color = series.color;
		entry.hidden = series.hidden;
		entries.push_back(entry);
	}
}

static Plot3DLegendLayout plot3dLayoutLegend(
	const Plot3DBuildState& build,
	const Plot3DSettings& settings,
	const Rect& plotRect,
	f32 scale,
	Font* font,
	const std::vector<Plot3DLegendEntry>& entries)
{
	Plot3DLegendLayout layout;

	if (entries.empty())
		return layout;

	f32 rowHeight = settings.legendRowHeight * scale;
	f32 swatchWidth = settings.legendSwatchWidth * scale;
	f32 padding = settings.legendPadding * scale;
	f32 spacing = settings.labelSpacing * scale;
	bool horizontal = has(build.legendFlags, PlotLegendFlags::Horizontal);
	f32 maxTextWidth = 0.0f;

	for (const auto& entry : entries)
	{
		Point textSize = plot3dTextSize(font, entry.label.c_str());
		maxTextWidth = std::max(maxTextWidth, textSize.x);
	}

	if (horizontal)
	{
		f32 width = padding * 2.0f;

		for (size_t i = 0; i < entries.size(); i++)
		{
			Point textSize = plot3dTextSize(font, entries[i].label.c_str());
			width += swatchWidth + spacing + textSize.x;

			if (i + 1 < entries.size())
				width += padding;
		}

		layout.rect = plot3dLocationRect(plotRect, { width, rowHeight + padding * 2.0f }, build.legendLocation, padding);
		f32 x = layout.rect.x + padding;
		f32 y = layout.rect.y + padding;

		for (const auto& entry : entries)
		{
			Point textSize = plot3dTextSize(font, entry.label.c_str());

			layout.rows.push_back({ x, y, swatchWidth + spacing + textSize.x, rowHeight });
			x += swatchWidth + spacing + textSize.x + padding;
		}
	}
	else
	{
		f32 width = padding * 2.0f + swatchWidth + spacing + maxTextWidth;
		f32 height = padding * 2.0f + rowHeight * (f32)entries.size();

		layout.rect = plot3dLocationRect(plotRect, { width, height }, build.legendLocation, padding);
		f32 y = layout.rect.y + padding;

		for (size_t i = 0; i < entries.size(); i++)
		{
			layout.rows.push_back({ layout.rect.x + padding, y, width - padding * 2.0f, rowHeight });
			y += rowHeight;
		}
	}

	return layout;
}

static void plot3dDrawWallGrid(
	const Plot3DWidgetState& state,
	const Plot3DSettings& settings,
	const Plot3DCamera& camera,
	const Plot3DBuildState& build,
	const std::vector<f32>& xMinorTicks,
	const std::vector<f32>& xMajorTicks,
	const std::vector<f32>& yMinorTicks,
	const std::vector<f32>& yMajorTicks,
	const std::vector<f32>& zMinorTicks,
	const std::vector<f32>& zMajorTicks,
	f32 scale)
{
	auto drawLine = [&](const Point3& a, const Point3& b, const Color& color)
	{
		Point pa, pb;
		f32 depth = 0.0f;

		if (!plot3dProjectSegment(camera, a, b, pa, pb, depth))
			return;

		ctx->renderer.cmdSetLineStyle(LineStyle(color, scale));
		ctx->renderer.cmdDrawLine(pa, pb);
	};

	f32 xWall = camera.eye.x < (state.xMin + state.xMax) * 0.5f ? state.xMax : state.xMin;
	f32 yWall = camera.eye.y < (state.yMin + state.yMax) * 0.5f ? state.yMax : state.yMin;
	f32 zWall = camera.eye.z < (state.zMin + state.zMax) * 0.5f ? state.zMax : state.zMin;

	bool xGrid = !has(build.xFlags, Plot3DAxisFlags::NoGridLines);
	bool yGrid = !has(build.yFlags, Plot3DAxisFlags::NoGridLines);
	bool zGrid = !has(build.zFlags, Plot3DAxisFlags::NoGridLines);

	if (!has(build.flags, Plot3DFlags::NoGrid))
	{
		// Y wall grid
		if (yGrid)
		{
			if (xGrid)
			{
				for (f32 value : xMinorTicks)
					drawLine({ value, yWall, state.zMin }, { value, yWall, state.zMax }, settings.gridColor);

				for (f32 value : xMajorTicks)
					drawLine({ value, yWall, state.zMin }, { value, yWall, state.zMax }, settings.gridStrongColor);
			}

			if (zGrid)
			{
				for (f32 value : zMinorTicks)
					drawLine({ state.xMin, yWall, value }, { state.xMax, yWall, value }, settings.gridColor);

				for (f32 value : zMajorTicks)
					drawLine({ state.xMin, yWall, value }, { state.xMax, yWall, value }, settings.gridStrongColor);
			}
		}

		// X wall grid
		if (xGrid)
		{
			if (yGrid)
			{
				for (f32 value : yMinorTicks)
					drawLine({ xWall, value, state.zMin }, { xWall, value, state.zMax }, settings.gridColor);

				for (f32 value : yMajorTicks)
					drawLine({ xWall, value, state.zMin }, { xWall, value, state.zMax }, settings.gridStrongColor);
			}

			if (zGrid)
			{
				for (f32 value : zMinorTicks)
					drawLine({ xWall, state.yMin, value }, { xWall, state.yMax, value }, settings.gridColor);

				for (f32 value : zMajorTicks)
					drawLine({ xWall, state.yMin, value }, { xWall, state.yMax, value }, settings.gridStrongColor);
			}
		}

		// Z wall grid
		if (zGrid)
		{
			if (xGrid)
			{
				for (f32 value : xMinorTicks)
					drawLine({ value, state.yMin, zWall }, { value, state.yMax, zWall }, settings.gridColor);

				for (f32 value : xMajorTicks)
					drawLine({ value, state.yMin, zWall }, { value, state.yMax, zWall }, settings.gridStrongColor);
			}

			if (yGrid)
			{
				for (f32 value : yMinorTicks)
					drawLine({ state.xMin, value, zWall }, { state.xMax, value, zWall }, settings.gridColor);

				for (f32 value : yMajorTicks)
					drawLine({ state.xMin, value, zWall }, { state.xMax, value, zWall }, settings.gridStrongColor);
			}
		}
	}

	if (!has(build.flags, Plot3DFlags::NoBox))
	{
		Point3 corners[8] = {
			{ state.xMin, state.yMin, state.zMin },
			{ state.xMax, state.yMin, state.zMin },
			{ state.xMax, state.yMax, state.zMin },
			{ state.xMin, state.yMax, state.zMin },
			{ state.xMin, state.yMin, state.zMax },
			{ state.xMax, state.yMin, state.zMax },
			{ state.xMax, state.yMax, state.zMax },
			{ state.xMin, state.yMax, state.zMax }
		};

		const u32 edges[12][2] = {
			{ 0, 1 }, { 1, 2 }, { 2, 3 }, { 3, 0 },
			{ 4, 5 }, { 5, 6 }, { 6, 7 }, { 7, 4 },
			{ 0, 4 }, { 1, 5 }, { 2, 6 }, { 3, 7 }
		};

		for (u32 i = 0; i < 12; i++)
			drawLine(corners[edges[i][0]], corners[edges[i][1]], settings.boxColor);
	}
}

static void plot3dDrawAxesText(
	const Plot3DWidgetState& state,
	const Plot3DSettings& settings,
	const Plot3DCamera& camera,
	const Plot3DBuildState& build,
	Font* font,
	const std::vector<f32>& xMajorTicks,
	const std::vector<f32>& yMajorTicks,
	const std::vector<f32>& zMajorTicks,
	f32 xStep,
	f32 yStep,
	f32 zStep,
	f32 fontHeight,
	f32 scale)
{
	if (has(build.flags, Plot3DFlags::NoAxes))
		return;

	f32 xWall = camera.eye.x < (state.xMin + state.xMax) * 0.5f ? state.xMax : state.xMin;
	f32 yWall = camera.eye.y < (state.yMin + state.yMax) * 0.5f ? state.yMax : state.yMin;
	f32 zWall = camera.eye.z < (state.zMin + state.zMax) * 0.5f ? state.zMax : state.zMin;

	auto drawLabel = [&](const Point3& position, const char* text, const Color& color, f32 offset)
	{
		Point screen;
		f32 depth = 0.0f;

		if (!plot3dProjectPoint(camera, position, screen, depth))
			return;

		Point direction = screen - camera.center;
		f32 length = direction.getLength();

		if (length < 0.001f)
			direction = { 0, 1 };
		else
			direction = direction / length;

		Point center = screen + direction * offset;
		Rect rect = { center.x - 50.0f * scale, center.y - fontHeight * 0.5f, 100.0f * scale, fontHeight };

		plot3dDrawText(font, text, rect, color, HAlignType::Center);
	};

	char textBuffer[64];

	if (!has(build.xFlags, Plot3DAxisFlags::NoTickLabels))
	{
		for (f32 value : xMajorTicks)
		{
			plot3dFormatValue(textBuffer, sizeof(textBuffer), value, xStep);
			drawLabel({ value, yWall, zWall }, textBuffer, settings.dimTextColor, 12.0f * scale);
		}
	}

	if (!has(build.yFlags, Plot3DAxisFlags::NoTickLabels))
	{
		for (f32 value : yMajorTicks)
		{
			plot3dFormatValue(textBuffer, sizeof(textBuffer), value, yStep);
			drawLabel({ xWall, value, zWall }, textBuffer, settings.dimTextColor, 12.0f * scale);
		}
	}

	if (!has(build.zFlags, Plot3DAxisFlags::NoTickLabels))
	{
		for (f32 value : zMajorTicks)
		{
			plot3dFormatValue(textBuffer, sizeof(textBuffer), value, zStep);
			drawLabel({ xWall, yWall, value }, textBuffer, settings.dimTextColor, 12.0f * scale);
		}
	}

	if (!has(build.xFlags, Plot3DAxisFlags::NoLabel) && !build.xLabel.empty())
		drawLabel({ state.xMax, yWall, zWall }, build.xLabel.c_str(), settings.textColor, 28.0f * scale);

	if (!has(build.yFlags, Plot3DAxisFlags::NoLabel) && !build.yLabel.empty())
		drawLabel({ xWall, state.yMax, zWall }, build.yLabel.c_str(), settings.textColor, 28.0f * scale);

	if (!has(build.zFlags, Plot3DAxisFlags::NoLabel) && !build.zLabel.empty())
		drawLabel({ xWall, yWall, state.zMax }, build.zLabel.c_str(), settings.textColor, 28.0f * scale);
}

static Plot3DSeries& plot3dAddSeries(Plot3DSeries::Type type, const char* label, const Color& color)
{
	Plot3DBuildState& build = ctx->plot3dBuild;
	build.series.push_back(Plot3DSeries());
	Plot3DSeries& series = build.series.back();

	series.type = type;
	series.color = color;

	if (label)
		series.label = label;

	if (!series.label.empty())
	{
		auto iter = ctx->plot3dStates.find(build.id);

		if (iter != ctx->plot3dStates.end())
			series.hidden = iter->second.legendHidden[series.label];
	}

	return series;
}

bool plot3dBegin(const char* id, f32 height, Plot3DFlags flags)
{
	Plot3DBuildState& build = ctx->plot3dBuild;

	build = Plot3DBuildState();
	build.active = true;
	build.flags = flags;
	build.id = genId(id);
	ctx->id = build.id;
	ctx->lastPlot3DId = build.id;

	Plot3DWidgetState& state = ctx->plot3dStates[build.id];

	if (state.lastRect.isZero())
	{
		state.yaw = ctx->settings.plot3d.defaultYaw;
		state.pitch = ctx->settings.plot3d.defaultPitch;
	}

	build.title = state.title;
	build.xLabel = state.xLabel;
	build.yLabel = state.yLabel;
	build.zLabel = state.zLabel;
	build.xFlags = state.xFlags;
	build.yFlags = state.yFlags;
	build.zFlags = state.zFlags;
	build.legendSetup = state.legendSetup;
	build.legendLocation = state.legendLocation;
	build.legendFlags = state.legendFlags;
	build.mouseTextSetup = state.mouseTextSetup;
	build.mouseTextLocation = state.mouseTextLocation;

	if (height <= 0.0f)
	{
		height = (ctx->layout.height - (ctx->position.y - ctx->layout.savedPosition.y)) / ctx->scale;

		if (height <= 0.0f)
			height = ctx->settings.plot3d.defaultHeight;
	}

	if (!ctx->widget.hasNextFocusable)
		widgetSetNextFocusable();

	addWidget(height, false);

	if (ctx->widget.focusable)
		widgetSetFocusable();

	build.rect = ctx->widget.rect;
	state.hovered = build.rect.contains(ctx->mousePosition) && ctx->hoveringThisWindow && ctx->isActiveLayer();

	return true;
}

void plot3dEnd()
{
	Plot3DBuildState& build = ctx->plot3dBuild;

	if (!build.active)
		return;

	build.active = false;
	ctx->lastPlot3DId = build.id;

	Plot3DSettings settings = ctx->settings.plot3d;
	f32 scale = ctx->scale;

	if (settings.useThemeColors)
		plot3dApplyThemeColors(settings);

	Plot3DWidgetState& state = ctx->plot3dStates[build.id];
	Rect outerRect = build.rect;

	state.flags = build.flags;
	state.title = build.title;
	state.xLabel = build.xLabel;
	state.yLabel = build.yLabel;
	state.zLabel = build.zLabel;
	state.xFlags = build.xFlags;
	state.yFlags = build.yFlags;
	state.zFlags = build.zFlags;
	state.legendSetup = build.legendSetup;
	state.legendLocation = build.legendLocation;
	state.legendFlags = build.legendFlags;
	state.mouseTextSetup = build.mouseTextSetup;
	state.mouseTextLocation = build.mouseTextLocation;
	state.lastRect = outerRect;
	state.hovered = outerRect.contains(ctx->mousePosition) && ctx->hoveringThisWindow && ctx->isActiveLayer();

	if (build.hasLimits)
	{
		if (build.limitsCond == PlotLimitsCond::Once)
		{
			if (!state.limitsInitialized)
			{
				state.xMin = build.xMin;
				state.xMax = build.xMax;
				state.yMin = build.yMin;
				state.yMax = build.yMax;
				state.zMin = build.zMin;
				state.zMax = build.zMax;
				state.autoFitX = state.autoFitY = state.autoFitZ = false;
				state.limitsInitialized = true;
			}
		}
		else if (build.limitsCond == PlotLimitsCond::Always)
		{
			state.xMin = build.xMin;
			state.xMax = build.xMax;
			state.yMin = build.yMin;
			state.yMax = build.yMax;
			state.zMin = build.zMin;
			state.zMax = build.zMax;
			state.autoFitX = state.autoFitY = state.autoFitZ = false;
			state.limitsInitialized = true;
		}
		else
		{
			state.autoFitX = state.autoFitY = state.autoFitZ = true;
			state.limitsInitialized = true;
		}
	}

	if (has(build.xFlags, Plot3DAxisFlags::Lock))
		state.autoFitX = false;
	else if (has(build.xFlags, Plot3DAxisFlags::AutoFit))
		state.autoFitX = true;

	if (has(build.yFlags, Plot3DAxisFlags::Lock))
		state.autoFitY = false;
	else if (has(build.yFlags, Plot3DAxisFlags::AutoFit))
		state.autoFitY = true;

	if (has(build.zFlags, Plot3DAxisFlags::Lock))
		state.autoFitZ = false;
	else if (has(build.zFlags, Plot3DAxisFlags::AutoFit))
		state.autoFitZ = true;

	plot3dFitData(build, state, settings, state.autoFitX, state.autoFitY, state.autoFitZ);

	if (state.xMax - state.xMin < settings.minAxisRange)
		state.xMax = state.xMin + settings.minAxisRange;

	if (state.yMax - state.yMin < settings.minAxisRange)
		state.yMax = state.yMin + settings.minAxisRange;

	if (state.zMax - state.zMin < settings.minAxisRange)
		state.zMax = state.zMin + settings.minAxisRange;

	Font* font = ctx->theme->getElement(WidgetElementId::LabelBody).normalState().font;
	Point textCharSize = plot3dTextSize(font, "0");
	f32 fontHeight = textCharSize.y > 0.0f ? textCharSize.y : 12.0f * scale;
	f32 padding = settings.padding * scale;
	Rect content = outerRect.contract(padding);

	if (content.width < 1.0f || content.height < 1.0f)
	{
		state.hovered = false;
		state.mouseInPlot = false;
		state.mousePositionValid = false;
		state.dragMode = Plot3DWidgetState::DragMode::None;

		if (ctx->widget.captureId == build.id)
		{
			ctx->widget.captureId = 0;
			windowReleaseCapture();
		}

		return;
	}

	bool noTitle = has(build.flags, Plot3DFlags::NoTitle) || build.title.empty();
	f32 topBand = noTitle ? 0.0f : settings.titleHeight * scale;

	Rect plotRect = content;
	plotRect.y += topBand;
	plotRect.height -= topBand;
	plotRect.width = std::max(plotRect.width, 1.0f);
	plotRect.height = std::max(plotRect.height, 1.0f);

	Point mouse = ctx->mousePosition;
	bool widgetDisabled = ctx->widget.disabled;
	bool canInteract = !ctx->widget.captureId || ctx->widget.captureId == build.id;
	bool mouseInWidget = outerRect.contains(mouse) && ctx->hoveringThisWindow && ctx->isActiveLayer() && canInteract;
	bool mouseInPlot = plotRect.contains(mouse) && mouseInWidget;

	state.hovered = mouseInWidget;
	state.mouseInPlot = mouseInPlot;

	if (mouseInWidget && !ctx->widget.captureId)
	{
		ctx->widget.hoveredId = build.id;
		ctx->widget.hovered = true;
		ctx->widget.hoveredWidgetRect = outerRect;
	}

	std::vector<Plot3DLegendEntry> legendEntries;
	Plot3DLegendLayout legendLayout;

	if (!has(build.flags, Plot3DFlags::NoLegend))
	{
		plot3dCollectLegendEntries(build, legendEntries);
		legendLayout = plot3dLayoutLegend(build, settings, plotRect, scale, font, legendEntries);
	}

	bool consumed = false;
	InputEvent event = ctx->event;

	auto focusPlot = [&]()
	{
		ctx->widget.focusedId = build.id;
		ctx->widget.focused = true;
		ctx->focusChanged = true;
	};

	auto beginCapture = [&]()
	{
		focusPlot();
		ctx->widget.captureId = build.id;
		windowSetCapture();
	};

	auto endCapture = [&]()
	{
		if (ctx->widget.captureId == build.id)
		{
			ctx->widget.captureId = 0;
			windowReleaseCapture();
		}
	};

	auto setCursor = [&](MouseCursorType type)
	{
		if (mouseInWidget && !ctx->widget.captureId)
			mouseCursorSetType(type);
	};

	if (state.dragMode != Plot3DWidgetState::DragMode::None)
	{
		if ((event.type == InputEvent::Type::MouseUp && event.mouse.button == state.dragButton)
			|| event.type == InputEvent::Type::WindowLostFocus
			|| widgetDisabled
			|| !ctx->isActiveLayer())
		{
			state.dragMode = Plot3DWidgetState::DragMode::None;
			endCapture();
			consumed = true;
		}
		else if (event.type == InputEvent::Type::MouseMove)
		{
			Point delta = mouse - state.dragStartMouse;

			if (state.dragMode == Plot3DWidgetState::DragMode::Orbit)
			{
				state.yaw = state.dragStartYaw - delta.x * 0.01f;
				state.pitch = std::max(settings.minPitch, std::min(settings.maxPitch, state.dragStartPitch + delta.y * 0.01f));
			}
			else
			{
				state.pan = state.dragStartPan + delta;
			}

			consumed = true;
			forceRepaint();
		}

		setCursor(MouseCursorType::SizeAll);
	}
	else if (mouseInWidget && !widgetDisabled)
	{
		if (!legendLayout.rect.isZero() && legendLayout.rect.contains(mouse))
			setCursor(MouseCursorType::HandPointing);
		else if (mouseInPlot)
			setCursor(MouseCursorType::SizeAll);

		if (event.type == InputEvent::Type::MouseWheel && mouseInPlot
			&& !has(build.flags, Plot3DFlags::NoZoom)
			&& event.mouse.wheel.y != 0.0f && std::isfinite(event.mouse.wheel.y))
		{
			f32 zoomStep = (std::isfinite(settings.zoomStep) && settings.zoomStep > 0.0f) ? settings.zoomStep : 1.0f;
			f32 factor = event.mouse.wheel.y > 0.0f ? 1.0f / zoomStep : zoomStep;

			state.zoom = std::max(settings.minZoom, std::min(settings.maxZoom, state.zoom * factor));
			consumed = true;
			forceRepaint();
		}
		else if (event.type == InputEvent::Type::MouseDown)
		{
			bool legendHit = false;

			if (event.mouse.button == MouseButton::Left)
			{
				for (size_t i = 0; i < legendLayout.rows.size() && i < legendEntries.size(); i++)
				{
					if (!legendLayout.rows[i].contains(mouse))
						continue;

					state.legendHidden[legendEntries[i].label] = !legendEntries[i].hidden;

					for (auto& series : build.series)
					{
						if (series.label == legendEntries[i].label)
							series.hidden = state.legendHidden[legendEntries[i].label];
					}

					legendEntries[i].hidden = state.legendHidden[legendEntries[i].label];
					legendHit = true;
					consumed = true;
					forceRepaint();
					break;
				}
			}

			if (!legendHit && mouseInPlot)
			{
				if (event.mouse.button == MouseButton::Left && event.mouse.clickCount == 2)
				{
					state.yaw = settings.defaultYaw;
					state.pitch = settings.defaultPitch;
					state.zoom = 1.0f;
					state.pan = { 0, 0 };
					state.autoFitX = state.autoFitY = state.autoFitZ = true;
					consumed = true;
					forceRepaint();
				}
				else if (event.mouse.button == MouseButton::Left && !has(build.flags, Plot3DFlags::NoOrbit))
				{
					state.dragMode = Plot3DWidgetState::DragMode::Orbit;
					state.dragButton = event.mouse.button;
					state.dragStartMouse = mouse;
					state.dragStartYaw = state.yaw;
					state.dragStartPitch = state.pitch;
					beginCapture();
					consumed = true;
				}
				else if ((event.mouse.button == MouseButton::Right || event.mouse.button == MouseButton::Middle)
					&& !has(build.flags, Plot3DFlags::NoPan))
				{
					state.dragMode = Plot3DWidgetState::DragMode::Pan;
					state.dragButton = event.mouse.button;
					state.dragStartMouse = mouse;
					state.dragStartPan = state.pan;
					beginCapture();
					consumed = true;
				}
			}
		}
		else if (event.type == InputEvent::Type::Key && event.key.down
			&& event.key.code == KeyCode::A
			&& ctx->widget.focusedId == build.id
			&& !ctx->textInput.id
			&& !has(event.key.modifiers, KeyModifiers::Control)
			&& !has(event.key.modifiers, KeyModifiers::Alt))
		{
			state.yaw = settings.defaultYaw;
			state.pitch = settings.defaultPitch;
			state.zoom = 1.0f;
			state.pan = { 0, 0 };
			state.autoFitX = state.autoFitY = state.autoFitZ = true;
			consumed = true;
			forceRepaint();
		}
	}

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

	Plot3DCamera camera = plot3dBuildCamera(state, settings, plotRect);

	f32 xRange = state.xMax - state.xMin;
	f32 yRange = state.yMax - state.yMin;
	f32 zRange = state.zMax - state.zMin;
	f32 tickPixelSize = (std::max)(settings.gridPixelSize * scale, 1.0f);
	f32 tickCount = (std::max)(2.0f, floorf((std::min)(plotRect.width, plotRect.height) / tickPixelSize));
	f32 xStep = plot3dNiceStep(xRange / tickCount);
	f32 yStep = plot3dNiceStep(yRange / tickCount);
	f32 zStep = plot3dNiceStep(zRange / tickCount);

	std::vector<f32> xMajorTicks, xMinorTicks, yMajorTicks, yMinorTicks, zMajorTicks, zMinorTicks;
	plot3dBuildTicks(state.xMin, state.xMax, xStep, xMajorTicks);
	plot3dBuildTicks(state.xMin, state.xMax, xStep / 5.0f, xMinorTicks);
	plot3dBuildTicks(state.yMin, state.yMax, yStep, yMajorTicks);
	plot3dBuildTicks(state.yMin, state.yMax, yStep / 5.0f, yMinorTicks);
	plot3dBuildTicks(state.zMin, state.zMax, zStep, zMajorTicks);
	plot3dBuildTicks(state.zMin, state.zMax, zStep / 5.0f, zMinorTicks);

	// mouse position on the view plane through the plot center
	state.mousePositionValid = false;

	if (mouseInPlot && camera.focal > 0.0001f)
	{
		Point3 target = {
			(state.xMin + state.xMax) * 0.5f,
			(state.yMin + state.yMax) * 0.5f,
			(state.zMin + state.zMax) * 0.5f
		};
		f32 screenX = (mouse.x - camera.center.x) / camera.focal;
		f32 screenY = -(mouse.y - camera.center.y) / camera.focal;
		Point3 rayDirection = camera.forward + camera.right * screenX + camera.up * screenY;
		rayDirection.normalize();

		f32 denominator = rayDirection.dot(camera.forward);

		if (fabsf(denominator) > 0.000001f)
		{
			f32 t = (target - camera.eye).dot(camera.forward) / denominator;

			if (t > 0.0f)
			{
				state.mousePlotPosition = camera.eye + rayDirection * t;
				state.mousePositionValid = true;
			}
		}
	}

	ctx->renderer.pushClipRect(outerRect);
	ctx->renderer.cmdSetColor(settings.backgroundColor);
	ctx->renderer.cmdDrawFilledRectangle(outerRect);
	ctx->renderer.pushClipRect(plotRect);

	plot3dDrawWallGrid(state, settings, camera, build, xMinorTicks, xMajorTicks, yMinorTicks, yMajorTicks, zMinorTicks, zMajorTicks, scale);

	std::vector<Plot3DPrimitive> primitives;
	plot3dCollectSeriesPrimitives(build, camera, settings, scale, primitives);
	plot3dDrawPrimitives(primitives);

	// 3D text annotations are drawn after the depth sorted primitives
	for (const auto& series : build.series)
	{
		if (series.type != Plot3DSeries::Type::Text || series.hidden)
			continue;

		Point screen;
		f32 depth = 0.0f;

		if (!plot3dProjectPoint(camera, series.textPosition, screen, depth))
			continue;

		plot3dDrawText(
			font,
			series.text.c_str(),
			{ screen.x, screen.y - fontHeight, 400.0f * scale, fontHeight },
			series.color,
			HAlignType::Left);
	}

	ctx->renderer.popClipRect();
	plot3dDrawAxesText(state, settings, camera, build, font, xMajorTicks, yMajorTicks, zMajorTicks, xStep, yStep, zStep, fontHeight, scale);

	if (!noTitle)
	{
		plot3dDrawText(font, build.title.c_str(), { content.x, content.y, content.width, topBand }, settings.textColor, HAlignType::Center);
	}

	if (!has(build.flags, Plot3DFlags::NoLegend) && !legendLayout.rect.isZero())
	{
		ctx->renderer.cmdSetColor(settings.legendBackgroundColor);
		ctx->renderer.cmdDrawFilledRectangle(legendLayout.rect);
		ctx->renderer.cmdSetLineStyle(LineStyle(settings.legendBorderColor, scale));
		ctx->renderer.cmdDrawRectangle(legendLayout.rect);

		f32 swatchWidth = settings.legendSwatchWidth * scale;
		f32 spacing = settings.labelSpacing * scale;

		for (size_t i = 0; i < legendEntries.size() && i < legendLayout.rows.size(); i++)
		{
			const Rect& rowRect = legendLayout.rows[i];

			if (!has(build.legendFlags, PlotLegendFlags::NoHighlight) && rowRect.contains(mouse))
			{
				Color highlightColor = settings.textColor;
				highlightColor.a = 0.07f;
				ctx->renderer.cmdSetColor(highlightColor);
				ctx->renderer.cmdDrawFilledRectangle(rowRect);
			}

			Rect swatchRect = { rowRect.x, rowRect.y + (rowRect.height - 3.0f * scale) * 0.5f, swatchWidth, 3.0f * scale };
			Color swatchColor = legendEntries[i].color;

			if (legendEntries[i].hidden)
				swatchColor.a *= 0.3f;

			ctx->renderer.cmdSetColor(swatchColor);
			ctx->renderer.cmdDrawFilledRectangle(swatchRect);

			Color textColor = legendEntries[i].hidden ? settings.dimTextColor : settings.textColor;

			plot3dDrawText(
				font,
				legendEntries[i].label.c_str(),
				{ swatchRect.right() + spacing, rowRect.y, rowRect.width - swatchWidth - spacing + settings.legendPadding * scale, rowRect.height },
				textColor,
				HAlignType::Left);
		}
	}

	if (!has(build.flags, Plot3DFlags::NoMouseText) && mouseInPlot && state.mousePositionValid)
	{
		char xText[64], yText[64], zText[64], mouseText[192];

		plot3dFormatValue(xText, sizeof(xText), state.mousePlotPosition.x, xStep);
		plot3dFormatValue(yText, sizeof(yText), state.mousePlotPosition.y, yStep);
		plot3dFormatValue(zText, sizeof(zText), state.mousePlotPosition.z, zStep);
		snprintf(mouseText, sizeof(mouseText), "%s, %s, %s", xText, yText, zText);

		Point textSize = plot3dTextSize(font, mouseText);
		f32 boxPadding = settings.mouseTextPadding * scale;
		Rect boxRect = plot3dLocationRect(
			plotRect,
			{ textSize.x + boxPadding * 2.0f, textSize.y + boxPadding * 2.0f },
			build.mouseTextLocation,
			boxPadding);

		ctx->renderer.cmdSetColor(settings.legendBackgroundColor);
		ctx->renderer.cmdDrawFilledRectangle(boxRect);
		ctx->renderer.cmdSetLineStyle(LineStyle(settings.legendBorderColor, scale));
		ctx->renderer.cmdDrawRectangle(boxRect);
		plot3dDrawText(font, mouseText, boxRect, settings.textColor, HAlignType::Center);
	}

	if (widgetDisabled)
	{
		ctx->renderer.cmdSetColor(settings.disabledOverlayColor);
		ctx->renderer.cmdDrawFilledRectangle(outerRect);
	}

	ctx->renderer.popClipRect();
}

void plot3dSetupTitle(const char* title)
{
	if (!ctx->plot3dBuild.active)
		return;

	ctx->plot3dBuild.title = title ? title : "";
}

void plot3dSetupAxes(
	const char* xLabel,
	const char* yLabel,
	const char* zLabel,
	Plot3DAxisFlags xFlags,
	Plot3DAxisFlags yFlags,
	Plot3DAxisFlags zFlags)
{
	if (!ctx->plot3dBuild.active)
		return;

	ctx->plot3dBuild.xLabel = xLabel ? xLabel : "";
	ctx->plot3dBuild.yLabel = yLabel ? yLabel : "";
	ctx->plot3dBuild.zLabel = zLabel ? zLabel : "";
	ctx->plot3dBuild.xFlags = xFlags;
	ctx->plot3dBuild.yFlags = yFlags;
	ctx->plot3dBuild.zFlags = zFlags;
}

void plot3dSetupAxesLimits(
	f32 xMin,
	f32 xMax,
	f32 yMin,
	f32 yMax,
	f32 zMin,
	f32 zMax,
	PlotLimitsCond cond)
{
	if (!ctx->plot3dBuild.active)
		return;

	ctx->plot3dBuild.hasLimits = true;
	ctx->plot3dBuild.xMin = xMin;
	ctx->plot3dBuild.xMax = xMax;
	ctx->plot3dBuild.yMin = yMin;
	ctx->plot3dBuild.yMax = yMax;
	ctx->plot3dBuild.zMin = zMin;
	ctx->plot3dBuild.zMax = zMax;
	ctx->plot3dBuild.limitsCond = cond;
}

void plot3dSetupLegend(PlotLocation location, PlotLegendFlags flags)
{
	if (!ctx->plot3dBuild.active)
		return;

	ctx->plot3dBuild.legendSetup = true;
	ctx->plot3dBuild.legendLocation = location;
	ctx->plot3dBuild.legendFlags = flags;
}

void plot3dSetupMouseText(PlotLocation location)
{
	if (!ctx->plot3dBuild.active)
		return;

	ctx->plot3dBuild.mouseTextSetup = true;
	ctx->plot3dBuild.mouseTextLocation = location;
}

static Plot3DWidgetState* plot3dQueryState()
{
	if (ctx->plot3dBuild.active)
		return &ctx->plot3dStates[ctx->plot3dBuild.id];

	if (ctx->lastPlot3DId)
	{
		auto iter = ctx->plot3dStates.find(ctx->lastPlot3DId);

		if (iter != ctx->plot3dStates.end())
			return &iter->second;
	}

	return nullptr;
}

bool plot3dIsHovered()
{
	Plot3DWidgetState* state = plot3dQueryState();

	return state ? state->hovered : false;
}

bool plot3dGetLimits(f32* xMin, f32* xMax, f32* yMin, f32* yMax, f32* zMin, f32* zMax)
{
	Plot3DWidgetState* state = plot3dQueryState();

	if (!state)
		return false;

	if (xMin)
		*xMin = state->xMin;

	if (xMax)
		*xMax = state->xMax;

	if (yMin)
		*yMin = state->yMin;

	if (yMax)
		*yMax = state->yMax;

	if (zMin)
		*zMin = state->zMin;

	if (zMax)
		*zMax = state->zMax;

	return true;
}

bool plot3dGetMousePosition(f32* x, f32* y, f32* z)
{
	Plot3DWidgetState* state = plot3dQueryState();

	if (!state || !state->mousePositionValid)
		return false;

	if (x)
		*x = state->mousePlotPosition.x;

	if (y)
		*y = state->mousePlotPosition.y;

	if (z)
		*z = state->mousePlotPosition.z;

	return true;
}

bool plot3dGetCamera(f32* yaw, f32* pitch, f32* zoom)
{
	Plot3DWidgetState* state = plot3dQueryState();

	if (!state)
		return false;

	if (yaw)
		*yaw = state->yaw;

	if (pitch)
		*pitch = state->pitch;

	if (zoom)
		*zoom = state->zoom;

	return true;
}

void plot3dSetCamera(f32 yaw, f32 pitch, f32 zoom)
{
	Plot3DWidgetState* state = plot3dQueryState();

	if (!state)
		return;

	Plot3DSettings settings = ctx->settings.plot3d;

	state->yaw = yaw;
	state->pitch = std::max(settings.minPitch, std::min(settings.maxPitch, pitch));
	state->zoom = std::max(settings.minZoom, std::min(settings.maxZoom, zoom));
	forceRepaint();
}

void plot3dResetView()
{
	Plot3DWidgetState* state = plot3dQueryState();

	if (!state)
		return;

	Plot3DSettings settings = ctx->settings.plot3d;

	state->yaw = settings.defaultYaw;
	state->pitch = settings.defaultPitch;
	state->zoom = 1.0f;
	state->pan = { 0, 0 };
	state->autoFitX = state->autoFitY = state->autoFitZ = true;
	forceRepaint();
}

void plot3dLine(
	const char* label,
	const Point3* points,
	u32 count,
	const Color& color,
	f32 lineWidth)
{
	if (!ctx->plot3dBuild.active || !points || count == 0)
		return;

	Plot3DSeries& series = plot3dAddSeries(Plot3DSeries::Type::Line, label, color);

	series.points = points;
	series.count = count;
	series.lineWidth = lineWidth > 0.0f ? lineWidth : ctx->settings.plot3d.lineWidth;
}

void plot3dScatter(
	const char* label,
	const Point3* points,
	u32 count,
	const Color& color,
	f32 markerSize)
{
	if (!ctx->plot3dBuild.active || !points || count == 0)
		return;

	Plot3DSeries& series = plot3dAddSeries(Plot3DSeries::Type::Scatter, label, color);

	series.points = points;
	series.count = count;
	series.markerSize = markerSize;
}

void plot3dBars(
	const char* label,
	const Point3* bases,
	const f32* heights,
	u32 count,
	f32 barSize,
	const Color& color)
{
	if (!ctx->plot3dBuild.active || !bases || !heights || count == 0)
		return;

	Plot3DSeries& series = plot3dAddSeries(Plot3DSeries::Type::Bars, label, color);

	series.points = bases;
	series.heights = heights;
	series.count = count;
	series.barSize = barSize > 0.0f ? barSize : ctx->settings.plot3d.barSize;
}

void plot3dSurface(
	const char* label,
	const Point3* points,
	u32 rows,
	u32 cols,
	const Color& color,
	bool wireframe)
{
	if (!ctx->plot3dBuild.active || !points || rows < 2 || cols < 2)
		return;

	Plot3DSeries& series = plot3dAddSeries(Plot3DSeries::Type::Surface, label, color);

	series.points = points;
	series.count = rows * cols;
	series.rows = rows;
	series.cols = cols;
	series.wireframe = wireframe;
	series.lineWidth = ctx->settings.plot3d.lineWidth;
}

void plot3dMesh(
	const char* label,
	const Point3* vertices,
	u32 vertexCount,
	const u32* indices,
	u32 indexCount,
	const Color& color,
	bool cullBackFaces)
{
	if (!ctx->plot3dBuild.active || !vertices || !indices || vertexCount == 0 || indexCount < 3)
		return;

	Plot3DSeries& series = plot3dAddSeries(Plot3DSeries::Type::Mesh, label, color);

	series.points = vertices;
	series.vertexCount = vertexCount;
	series.indices = indices;
	series.indexCount = indexCount;
	series.cullBackFaces = cullBackFaces;
}

void plot3dText(const Point3& position, const char* text, const Color& color)
{
	if (!ctx->plot3dBuild.active || !text || !text[0])
		return;

	Plot3DSeries& series = plot3dAddSeries(Plot3DSeries::Type::Text, nullptr, color);

	series.textPosition = position;
	series.text = text;
}

void plot3dDummy(const char* label, const Color& color)
{
	if (!ctx->plot3dBuild.active)
		return;

	plot3dAddSeries(Plot3DSeries::Type::Dummy, label, color);
}

}
