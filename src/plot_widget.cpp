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
struct PlotTransform
{
	Rect rect;
	f32 xMin = 0, xMax = 1, yMin = 0, yMax = 1;
	bool invertX = false, invertY = false;

	f32 x(f32 value) const
	{
		f32 range = xMax - xMin;

		if (range <= 0.0f)
			return rect.x;

		f32 t = (value - xMin) / range;

		return invertX ? rect.right() - t * rect.width : rect.x + t * rect.width;
	}

	f32 y(f32 value) const
	{
		f32 range = yMax - yMin;

		if (range <= 0.0f)
			return rect.bottom();

		f32 t = (value - yMin) / range;

		return invertY ? rect.y + t * rect.height : rect.bottom() - t * rect.height;
	}
};

struct PlotLegendEntry
{
	std::string label;
	Color color = Color::white;
	bool hidden = false;
};

struct PlotLegendLayout
{
	Rect rect;
	std::vector<Rect> rows;
};

struct PlotHistogramData
{
	u32 bins = 0;
	f32 min = 0, max = 1;
	std::vector<u32> counts;
};

static void plotApplyThemeColors(PlotSettings& settings)
{
	auto& bodyElem = ctx->theme->getElement(WidgetElementId::PlotBody);
	auto* bodyStyle = bodyElem.currentStyle;

	if (bodyStyle)
	{
		settings.backgroundColor = bodyStyle->getColorParameter("backgroundColor", settings.backgroundColor);
		settings.plotBackgroundColor = bodyStyle->getColorParameter("plotBackgroundColor", settings.plotBackgroundColor);
		settings.gridColor = bodyStyle->getColorParameter("gridColor", settings.gridColor);
		settings.gridStrongColor = bodyStyle->getColorParameter("gridStrongColor", settings.gridStrongColor);
		settings.axisColor = bodyStyle->getColorParameter("axisColor", settings.axisColor);
		settings.legendBackgroundColor = bodyStyle->getColorParameter("legendBackgroundColor", settings.legendBackgroundColor);
		settings.legendBorderColor = bodyStyle->getColorParameter("legendBorderColor", settings.legendBorderColor);
		settings.crosshairColor = bodyStyle->getColorParameter("crosshairColor", settings.crosshairColor);
	}

	settings.textColor = bodyElem.normalState().textColor;
	settings.dimTextColor = bodyStyle
		? bodyStyle->getColorParameter("dimTextColor", settings.dimTextColor)
		: settings.dimTextColor;
}

static Point plotTextSize(Font* font, const char* text)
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

static void plotDrawText(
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

static f32 plotNiceStep(f32 rawStep)
{
	if (rawStep <= 0.0f || !std::isfinite(rawStep))
		return 1.0f;

	f32 exponent = floorf(log10f(rawStep));
	f32 base = powf(10.0f, exponent);
	f32 fraction = rawStep / base;
	f32 nice = fraction <= 1.0f ? 1.0f : fraction <= 2.0f ? 2.0f : fraction <= 5.0f ? 5.0f : 10.0f;

	return nice * base;
}

static void plotBuildTicks(f32 min, f32 max, f32 step, std::vector<f32>& ticks)
{
	ticks.clear();

	if (step <= 0.0f || !std::isfinite(step) || max <= min)
		return;

	f32 start = ceilf(min / step) * step;

	if (start < min)
		start += step;

	u32 guard = 0;

	for (f32 value = start; value <= max + step * 0.001f && guard < 512; value += step, guard++)
	{
		ticks.push_back(value);
	}
}

static void plotFormatValue(char* outText, u32 maxSize, f32 value, f32 step)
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

static Color plotItemColor(u32 index, f32 alpha = 1.0f)
{
	Color color = colorHueToRgb(fmodf(0.08f + (f32)index * 0.61803398875f, 1.0f), alpha);
	f32 contrast = themeColorContrastFactor();

	return { color.r * contrast, color.g * contrast, color.b * contrast, alpha };
}

static Color plotMixColor(const Color& from, const Color& to, f32 amount)
{
	amount = std::max(0.0f, std::min(amount, 1.0f));

	return {
		from.r + (to.r - from.r) * amount,
		from.g + (to.g - from.g) * amount,
		from.b + (to.b - from.b) * amount,
		from.a + (to.a - from.a) * amount
	};
}

static Color plotHeatmapColor(f32 t, const Color* stops)
{
	t = std::max(0.0f, std::min(t, 1.0f));

	f32 scaled = t * 4.0f;
	u32 index = std::min((u32)scaled, 3u);

	return plotMixColor(stops[index], stops[index + 1], scaled - (f32)index);
}

static Rect plotLocationRect(const Rect& area, const Point& size, PlotLocation location, f32 padding)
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

static void plotCollectLegendEntries(
	const PlotBuildState& build,
	PlotWidgetState& state,
	const PlotSettings& settings,
	std::vector<PlotLegendEntry>& entries)
{
	entries.clear();

	for (const auto& series : build.series)
	{
		if (series.type == PlotSeries::Type::BarGroups)
		{
			for (u32 item = 0; item < series.itemCount; item++)
			{
				const char* label = series.labels ? series.labels[item] : nullptr;

				if (!label || !label[0])
					continue;

				PlotLegendEntry entry;
				entry.label = label;
				entry.color = plotItemColor(item);
				entry.hidden = state.legendHidden[label];
				entries.push_back(entry);
			}

			continue;
		}

		if (series.label.empty())
			continue;

		PlotLegendEntry entry;
		entry.label = series.label;
		entry.color = series.color;
		entry.hidden = series.hidden;

		if (series.type == PlotSeries::Type::Heatmap)
			entry.color = settings.heatmapColors[2];

		entries.push_back(entry);
	}
}

static PlotLegendLayout plotLayoutLegend(
	const PlotBuildState& build,
	const PlotSettings& settings,
	const Rect& plotRect,
	f32 scale,
	Font* font,
	const std::vector<PlotLegendEntry>& entries)
{
	PlotLegendLayout layout;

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
		Point textSize = plotTextSize(font, entry.label.c_str());
		maxTextWidth = std::max(maxTextWidth, textSize.x);
	}

	if (horizontal)
	{
		f32 width = padding * 2.0f;

		for (size_t i = 0; i < entries.size(); i++)
		{
			Point textSize = plotTextSize(font, entries[i].label.c_str());
			width += swatchWidth + spacing + textSize.x;

			if (i + 1 < entries.size())
				width += padding;
		}

		layout.rect = plotLocationRect(plotRect, { width, rowHeight + padding * 2.0f }, build.legendLocation, settings.legendPadding * scale);
		f32 x = layout.rect.x + padding;
		f32 y = layout.rect.y + padding;

		for (const auto& entry : entries)
		{
			Point textSize = plotTextSize(font, entry.label.c_str());

			layout.rows.push_back({ x, y, swatchWidth + spacing + textSize.x, rowHeight });
			x += swatchWidth + spacing + textSize.x + padding;
		}
	}
	else
	{
		f32 width = padding * 2.0f + swatchWidth + spacing + maxTextWidth;
		f32 height = padding * 2.0f + rowHeight * (f32)entries.size();

		layout.rect = plotLocationRect(plotRect, { width, height }, build.legendLocation, settings.legendPadding * scale);
		f32 y = layout.rect.y + padding;

		for (size_t i = 0; i < entries.size(); i++)
		{
			layout.rows.push_back({ layout.rect.x + padding, y, width - padding * 2.0f, rowHeight });
			y += rowHeight;
		}
	}

	return layout;
}

static void plotHistogramCompute(const PlotSeries& series, PlotHistogramData& outData)
{
	outData = PlotHistogramData();

	if (!series.values || series.count == 0)
		return;

	f32 minValue = FLT_MAX;
	f32 maxValue = -FLT_MAX;

	for (u32 i = 0; i < series.count; i++)
	{
		f32 value = series.values[i];

		if (!std::isfinite(value))
			continue;

		minValue = std::min(minValue, value);
		maxValue = std::max(maxValue, value);
	}

	if (minValue > maxValue)
		return;

	if (maxValue - minValue < 0.000001f)
	{
		minValue -= 0.5f;
		maxValue += 0.5f;
	}

	u32 bins = series.bins;

	if (bins == 0)
	{
		bins = (u32)(sqrtf((f32)series.count) * 0.5f);
		bins = std::max(1u, std::min(bins, 128u));
	}
	else
	{
		bins = std::min(bins, 512u);
	}

	outData.bins = bins;
	outData.min = minValue;
	outData.max = maxValue;
	outData.counts.assign(bins, 0);

	f32 range = maxValue - minValue;

	for (u32 i = 0; i < series.count; i++)
	{
		f32 value = series.values[i];

		if (!std::isfinite(value))
			continue;

		u32 bin = (u32)((value - minValue) / range * (f32)bins);

		if (bin >= bins)
			bin = bins - 1;

		outData.counts[bin]++;
	}

	if (series.cumulative)
	{
		u32 total = 0;

		for (u32 i = 0; i < bins; i++)
		{
			total += outData.counts[i];
			outData.counts[i] = total;
		}
	}
}

static void plotDrawLineSeries(
	const PlotTransform& transform,
	const PlotSeries& series,
	const PlotSettings& settings,
	f32 scale)
{
	u32 step = settings.maxLinePoints > 1
		? std::max(1u, (series.count + settings.maxLinePoints - 1) / settings.maxLinePoints)
		: 1;

	std::vector<Point> points;
	points.reserve(series.count / step + 2);

	for (u32 i = 0; i < series.count; i += step)
	{
		points.push_back({ transform.x(series.xs[i]), transform.y(series.ys[i]) });
	}

	if (series.count > 0 && (series.count - 1) % step != 0)
		points.push_back({ transform.x(series.xs[series.count - 1]), transform.y(series.ys[series.count - 1]) });

	if (points.empty())
		return;

	if (points.size() == 1)
	{
		f32 size = std::max(settings.scatterSize * scale, 2.0f);

		ctx->renderer.cmdSetColor(series.color);
		ctx->renderer.cmdDrawFilledRectangle({ points[0].x - size * 0.5f, points[0].y - size * 0.5f, size, size });
		return;
	}

	ctx->renderer.cmdSetLineStyle(LineStyle(series.color, series.lineWidth * scale));
	ctx->renderer.cmdDrawPolyLine(points.data(), (u32)points.size(), false);
}

static void plotDrawScatterSeries(
	const PlotTransform& transform,
	const PlotSeries& series,
	const PlotSettings& settings,
	f32 scale)
{
	u32 step = settings.maxLinePoints > 1
		? std::max(1u, (series.count + settings.maxLinePoints - 1) / settings.maxLinePoints)
		: 1;
	f32 markerSize = series.markerSize > 0.0f ? series.markerSize * scale : settings.scatterSize * scale;
	f32 half = markerSize * 0.5f;

	ctx->renderer.cmdSetColor(series.color);

	for (u32 i = 0; i < series.count; i += step)
	{
		Point p = { transform.x(series.xs[i]), transform.y(series.ys[i]) };

		ctx->renderer.cmdDrawFilledRectangle({ p.x - half, p.y - half, markerSize, markerSize });
	}

	if (series.count > 0 && (series.count - 1) % step != 0)
	{
		u32 last = series.count - 1;
		Point p = { transform.x(series.xs[last]), transform.y(series.ys[last]) };

		ctx->renderer.cmdDrawFilledRectangle({ p.x - half, p.y - half, markerSize, markerSize });
	}
}

static void plotDrawStairsSeries(
	const PlotTransform& transform,
	const PlotSeries& series,
	const PlotSettings& settings,
	f32 scale)
{
	if (series.count < 2)
	{
		plotDrawLineSeries(transform, series, settings, scale);
		return;
	}

	std::vector<Point> points;
	points.reserve(series.count * 2);
	points.push_back({ transform.x(series.xs[0]), transform.y(series.ys[0]) });

	for (u32 i = 1; i < series.count; i++)
	{
		f32 x = transform.x(series.xs[i]);
		points.push_back({ x, transform.y(series.ys[i - 1]) });
		points.push_back({ x, transform.y(series.ys[i]) });
	}

	ctx->renderer.cmdSetLineStyle(LineStyle(series.color, series.lineWidth * scale));
	ctx->renderer.cmdDrawPolyLine(points.data(), (u32)points.size(), false);
}

static void plotDrawShadedSeries(
	const PlotTransform& transform,
	const PlotSeries& series)
{
	if (series.count < 2)
		return;

	ctx->renderer.cmdSetColor(series.color);

	Color color = series.color;
	f32 baseY = transform.y(series.yReference);

	for (u32 i = 0; i + 1 < series.count; i++)
	{
		f32 x0 = transform.x(series.xs[i]);
		f32 x1 = transform.x(series.xs[i + 1]);
		f32 y0 = transform.y(series.ys[i]);
		f32 y1 = transform.y(series.ys[i + 1]);

		ctx->renderer.cmdDrawSolidTriangle(
			{ x0, baseY }, { x0, y0 }, { x1, y1 },
			color, color, color);
		ctx->renderer.cmdDrawSolidTriangle(
			{ x0, baseY }, { x1, y1 }, { x1, baseY },
			color, color, color);
	}
}

static void plotDrawBarsSeries(
	const PlotTransform& transform,
	const PlotSeries& series)
{
	ctx->renderer.cmdSetColor(series.color);

	for (u32 i = 0; i < series.count; i++)
	{
		f32 x0 = transform.x(series.xs[i] - series.barWidth * 0.5f);
		f32 x1 = transform.x(series.xs[i] + series.barWidth * 0.5f);
		f32 y0 = transform.y(series.yReference);
		f32 y1 = transform.y(series.ys[i]);

		Rect rect = {
			std::min(x0, x1),
			std::min(y0, y1),
			fabsf(x1 - x0),
			fabsf(y1 - y0)
		};

		ctx->renderer.cmdDrawFilledRectangle(rect);
	}
}

static void plotDrawBarGroupsSeries(
	const PlotTransform& transform,
	const PlotSeries& series,
	PlotWidgetState& state)
{
	if (series.itemCount == 0 || series.groupCount == 0 || !series.values)
		return;

	f32 barWidth = series.groupWidth / (f32)series.itemCount;

	for (u32 item = 0; item < series.itemCount; item++)
	{
		const char* label = series.labels ? series.labels[item] : nullptr;

		if (label && state.legendHidden[label])
			continue;

		Color color = plotItemColor(item);

		ctx->renderer.cmdSetColor(color);

		for (u32 group = 0; group < series.groupCount; group++)
		{
			f32 value = series.values[item * series.groupCount + group];
			f32 center = (f32)group + series.shift + ((f32)item - ((f32)series.itemCount - 1.0f) * 0.5f) * barWidth;
			f32 x0 = transform.x(center - barWidth * 0.5f);
			f32 x1 = transform.x(center + barWidth * 0.5f);
			f32 y0 = transform.y(0.0f);
			f32 y1 = transform.y(value);

			ctx->renderer.cmdDrawFilledRectangle({
				std::min(x0, x1),
				std::min(y0, y1),
				fabsf(x1 - x0),
				fabsf(y1 - y0)
			});
		}
	}
}

static void plotDrawErrorBarsSeries(
	const PlotTransform& transform,
	const PlotSeries& series,
	const PlotSettings& settings,
	f32 scale)
{
	if (!series.errNeg || !series.errPos)
		return;

	f32 capSize = settings.stemMarkerSize * scale;

	ctx->renderer.cmdSetLineStyle(LineStyle(series.color, series.lineWidth * scale));

	for (u32 i = 0; i < series.count; i++)
	{
		f32 x = transform.x(series.xs[i]);
		f32 y0 = transform.y(series.ys[i] - series.errNeg[i]);
		f32 y1 = transform.y(series.ys[i] + series.errPos[i]);

		ctx->renderer.cmdDrawLine({ x, y0 }, { x, y1 });
		ctx->renderer.cmdDrawLine({ x - capSize, y0 }, { x + capSize, y0 });
		ctx->renderer.cmdDrawLine({ x - capSize, y1 }, { x + capSize, y1 });
	}
}

static void plotDrawStemsSeries(
	const PlotTransform& transform,
	const PlotSeries& series,
	const PlotSettings& settings,
	f32 scale)
{
	f32 markerSize = settings.stemMarkerSize * scale;

	ctx->renderer.cmdSetLineStyle(LineStyle(series.color, series.lineWidth * scale));
	ctx->renderer.cmdSetColor(series.color);

	for (u32 i = 0; i < series.count; i++)
	{
		f32 x = transform.x(series.xs[i]);
		f32 y = transform.y(series.ys[i]);
		f32 baseY = transform.y(series.yReference);

		ctx->renderer.cmdDrawLine({ x, baseY }, { x, y });
		ctx->renderer.cmdDrawFilledRectangle({ x - markerSize * 0.5f, y - markerSize * 0.5f, markerSize, markerSize });
	}
}

static void plotDrawInfiniteLinesSeries(
	const PlotTransform& transform,
	const PlotSeries& series,
	f32 scale)
{
	ctx->renderer.cmdSetLineStyle(LineStyle(series.color, series.lineWidth * scale));

	for (u32 i = 0; i < series.count; i++)
	{
		if (series.horizontal)
		{
			f32 y = transform.y(series.values[i]);
			ctx->renderer.cmdDrawLine({ transform.rect.x, y }, { transform.rect.right(), y });
		}
		else
		{
			f32 x = transform.x(series.values[i]);
			ctx->renderer.cmdDrawLine({ x, transform.rect.y }, { x, transform.rect.bottom() });
		}
	}
}

static void plotDrawHeatmapSeries(
	const PlotTransform& transform,
	const PlotSeries& series,
	const PlotSettings& settings)
{
	if (!series.values || series.rows == 0 || series.cols == 0)
		return;

	f32 scaleMin = series.scaleMin;
	f32 scaleMax = series.scaleMax;

	if (scaleMax <= scaleMin)
	{
		scaleMin = FLT_MAX;
		scaleMax = -FLT_MAX;

		for (u32 i = 0; i < series.rows * series.cols; i++)
		{
			f32 value = series.values[i];

			if (!std::isfinite(value))
				continue;

			scaleMin = std::min(scaleMin, value);
			scaleMax = std::max(scaleMax, value);
		}

		if (scaleMin > scaleMax)
		{
			scaleMin = 0.0f;
			scaleMax = 1.0f;
		}

		if (scaleMax - scaleMin < 0.000001f)
			scaleMax = scaleMin + 1.0f;
	}

	f32 range = scaleMax - scaleMin;

	for (u32 row = 0; row < series.rows; row++)
	{
		for (u32 col = 0; col < series.cols; col++)
		{
			f32 value = series.values[row * series.cols + col];

			if (!std::isfinite(value))
				continue;

			f32 x0 = transform.x((f32)col);
			f32 x1 = transform.x((f32)col + 1.0f);
			f32 y0 = transform.y((f32)row);
			f32 y1 = transform.y((f32)row + 1.0f);

			ctx->renderer.cmdSetColor(plotHeatmapColor((value - scaleMin) / range, settings.heatmapColors));
			ctx->renderer.cmdDrawFilledRectangle({
				std::min(x0, x1),
				std::min(y0, y1),
				fabsf(x1 - x0) + 0.5f,
				fabsf(y1 - y0) + 0.5f
			});
		}
	}
}

static void plotDrawHistogramSeries(
	const PlotTransform& transform,
	const PlotSeries& series)
{
	PlotHistogramData data;
	plotHistogramCompute(series, data);

	if (data.bins == 0)
		return;

	f32 binWidth = (data.max - data.min) / (f32)data.bins;

	ctx->renderer.cmdSetColor(series.color);

	for (u32 i = 0; i < data.bins; i++)
	{
		f32 x0 = transform.x(data.min + (f32)i * binWidth);
		f32 x1 = transform.x(data.min + (f32)(i + 1) * binWidth);
		f32 y0 = transform.y(0.0f);
		f32 y1 = transform.y((f32)data.counts[i]);

		ctx->renderer.cmdDrawFilledRectangle({
			std::min(x0, x1),
			std::min(y0, y1),
			fabsf(x1 - x0),
			fabsf(y1 - y0)
		});
	}
}

static void plotDrawDigitalSeries(
	const PlotTransform& transform,
	const PlotSeries& series,
	f32 scale)
{
	if (series.count < 2)
		return;

	std::vector<Point> points;
	points.reserve(series.count * 2);

	f32 low = 0.0f;
	f32 high = 1.0f;

	for (u32 i = 0; i < series.count; i++)
	{
		f32 x = transform.x(series.xs[i]);
		f32 y = transform.y(series.ys[i] > 0.5f ? high : low);

		if (i > 0)
		{
			f32 previousY = transform.y(series.ys[i - 1] > 0.5f ? high : low);
			points.push_back({ x, previousY });
		}

		points.push_back({ x, y });
	}

	ctx->renderer.cmdSetLineStyle(LineStyle(series.color, series.lineWidth * scale));
	ctx->renderer.cmdDrawPolyLine(points.data(), (u32)points.size(), false);
}

static void plotDrawSeries(
	const PlotBuildState& build,
	PlotWidgetState& state,
	const PlotTransform& transform,
	const PlotSettings& settings,
	f32 scale)
{
	for (const auto& series : build.series)
	{
		if (series.hidden)
			continue;

		switch (series.type)
		{
		case PlotSeries::Type::Line:
			plotDrawLineSeries(transform, series, settings, scale);
			break;
		case PlotSeries::Type::Scatter:
			plotDrawScatterSeries(transform, series, settings, scale);
			break;
		case PlotSeries::Type::Stairs:
			plotDrawStairsSeries(transform, series, settings, scale);
			break;
		case PlotSeries::Type::Shaded:
			plotDrawShadedSeries(transform, series);
			break;
		case PlotSeries::Type::Bars:
			plotDrawBarsSeries(transform, series);
			break;
		case PlotSeries::Type::BarGroups:
			plotDrawBarGroupsSeries(transform, series, state);
			break;
		case PlotSeries::Type::ErrorBars:
			plotDrawErrorBarsSeries(transform, series, settings, scale);
			break;
		case PlotSeries::Type::Stems:
			plotDrawStemsSeries(transform, series, settings, scale);
			break;
		case PlotSeries::Type::InfiniteLines:
			plotDrawInfiniteLinesSeries(transform, series, scale);
			break;
		case PlotSeries::Type::Heatmap:
			plotDrawHeatmapSeries(transform, series, settings);
			break;
		case PlotSeries::Type::Histogram:
			plotDrawHistogramSeries(transform, series);
			break;
		case PlotSeries::Type::Digital:
			plotDrawDigitalSeries(transform, series, scale);
			break;
		case PlotSeries::Type::Text:
			plotDrawText(
				ctx->theme->getElement(WidgetElementId::LabelBody).normalState().font,
				series.text.c_str(),
				{ transform.x(series.textPosition.x), transform.y(series.textPosition.y) - 10.0f * scale, 400.0f * scale, 20.0f * scale },
				series.color,
				HAlignType::Left);
			break;
		default:
			break;
		}
	}
}

static void plotFitData(
	const PlotBuildState& build,
	PlotWidgetState& state,
	const PlotSettings& settings,
	bool autoFitX,
	bool autoFitY)
{
	bool hasX = false, hasY = false;
	f32 xMin = FLT_MAX, xMax = -FLT_MAX;
	f32 yMin = FLT_MAX, yMax = -FLT_MAX;

	auto includeX = [&](f32 value)
	{
		if (!std::isfinite(value))
			return;

		xMin = std::min(xMin, value);
		xMax = std::max(xMax, value);
		hasX = true;
	};

	auto includeY = [&](f32 value)
	{
		if (!std::isfinite(value))
			return;

		yMin = std::min(yMin, value);
		yMax = std::max(yMax, value);
		hasY = true;
	};

	auto include = [&](f32 x, f32 y)
	{
		includeX(x);
		includeY(y);
	};

	for (const auto& series : build.series)
	{
		if (series.hidden)
			continue;

		switch (series.type)
		{
		case PlotSeries::Type::Line:
		case PlotSeries::Type::Scatter:
		case PlotSeries::Type::Stairs:
		case PlotSeries::Type::Digital:
			for (u32 i = 0; i < series.count; i++)
				include(series.xs[i], series.ys[i]);
			break;

		case PlotSeries::Type::Shaded:
			for (u32 i = 0; i < series.count; i++)
				include(series.xs[i], series.ys[i]);

			includeY(series.yReference);
			break;

		case PlotSeries::Type::Bars:
			for (u32 i = 0; i < series.count; i++)
			{
				includeX(series.xs[i] - series.barWidth * 0.5f);
				includeX(series.xs[i] + series.barWidth * 0.5f);
				includeY(series.yReference);
				includeY(series.ys[i]);
			}
			break;

		case PlotSeries::Type::BarGroups:
			if (series.values && series.itemCount > 0)
			{
				for (u32 group = 0; group < series.groupCount; group++)
				{
					includeX((f32)group - series.groupWidth * 0.5f + series.shift);
					includeX((f32)group + series.groupWidth * 0.5f + series.shift);
					includeY(0.0f);
				}

				for (u32 item = 0; item < series.itemCount; item++)
				{
					const char* label = series.labels ? series.labels[item] : nullptr;

					if (label && state.legendHidden[label])
						continue;

					for (u32 group = 0; group < series.groupCount; group++)
						includeY(series.values[item * series.groupCount + group]);
				}
			}
			break;

		case PlotSeries::Type::ErrorBars:
			for (u32 i = 0; i < series.count; i++)
			{
				includeX(series.xs[i]);
				includeY(series.ys[i]);

				if (series.errNeg)
					includeY(series.ys[i] - series.errNeg[i]);

				if (series.errPos)
					includeY(series.ys[i] + series.errPos[i]);
			}
			break;

		case PlotSeries::Type::Stems:
			for (u32 i = 0; i < series.count; i++)
			{
				includeX(series.xs[i]);
				includeY(series.ys[i]);
			}

			includeY(series.yReference);
			break;

		case PlotSeries::Type::InfiniteLines:
			for (u32 i = 0; i < series.count; i++)
			{
				if (series.horizontal)
					includeY(series.values[i]);
				else
					includeX(series.values[i]);
			}
			break;

		case PlotSeries::Type::Heatmap:
			includeX(0.0f);
			includeX((f32)series.cols);
			includeY(0.0f);
			includeY((f32)series.rows);
			break;

		case PlotSeries::Type::Histogram:
		{
			PlotHistogramData data;
			plotHistogramCompute(series, data);

			if (data.bins > 0)
			{
				includeX(data.min);
				includeX(data.max);
				includeY(0.0f);

				u32 maxCount = 0;

				for (auto count : data.counts)
					maxCount = std::max(maxCount, count);

				includeY((f32)maxCount);
			}

			break;
		}

		case PlotSeries::Type::Text:
			include(series.textPosition.x, series.textPosition.y);
			break;

		default:
			break;
		}
	}

	if (autoFitX && hasX)
	{
		if (xMax - xMin < settings.minRange)
		{
			xMin -= 0.5f;
			xMax += 0.5f;
		}
		else
		{
			f32 padding = (xMax - xMin) * settings.autoFitPadding;
			xMin -= padding;
			xMax += padding;
		}

		state.xMin = xMin;
		state.xMax = xMax;
	}

	if (autoFitY && hasY)
	{
		if (yMax - yMin < settings.minRange)
		{
			yMin -= 0.5f;
			yMax += 0.5f;
		}
		else
		{
			f32 padding = (yMax - yMin) * settings.autoFitPadding;
			yMin -= padding;
			yMax += padding;
		}

		state.yMin = yMin;
		state.yMax = yMax;
	}
}

static PlotSeries& plotAddSeries(PlotSeries::Type type, const char* label, const Color& color)
{
	PlotBuildState& build = ctx->plotBuild;
	build.series.push_back(PlotSeries());
	PlotSeries& series = build.series.back();

	series.type = type;
	series.color = color;

	if (label)
		series.label = label;

	if (!series.label.empty())
	{
		auto iter = ctx->plotStates.find(build.id);

		if (iter != ctx->plotStates.end())
			series.hidden = iter->second.legendHidden[series.label];
	}

	return series;
}

bool plotBegin(const char* id, f32 height, PlotFlags flags)
{
	PlotBuildState& build = ctx->plotBuild;

	build = PlotBuildState();
	build.active = true;
	build.flags = flags;
	build.id = genId(id);
	ctx->id = build.id;
	ctx->lastPlotId = build.id;

	PlotWidgetState& state = ctx->plotStates[build.id];

	// keep the previous setup unless the caller overrides it again this frame
	build.title = state.title;
	build.xLabel = state.xLabel;
	build.yLabel = state.yLabel;
	build.xFlags = state.xFlags;
	build.yFlags = state.yFlags;
	build.legendSetup = state.legendSetup;
	build.legendLocation = state.legendLocation;
	build.legendFlags = state.legendFlags;
	build.mouseTextSetup = state.mouseTextSetup;
	build.mouseTextLocation = state.mouseTextLocation;

	if (height <= 0.0f)
	{
		height = (ctx->layout.height - (ctx->position.y - ctx->layout.savedPosition.y)) / ctx->scale;

		if (height <= 0.0f)
			height = ctx->settings.plot.defaultHeight;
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

void plotEnd()
{
	PlotBuildState& build = ctx->plotBuild;

	if (!build.active)
		return;

	build.active = false;
	ctx->lastPlotId = build.id;

	PlotSettings settings = ctx->settings.plot;
	f32 scale = ctx->scale;

	if (settings.useThemeColors)
		plotApplyThemeColors(settings);

	PlotWidgetState& state = ctx->plotStates[build.id];
	Rect outerRect = build.rect;

	state.flags = build.flags;
	state.title = build.title;
	state.xLabel = build.xLabel;
	state.yLabel = build.yLabel;
	state.xFlags = build.xFlags;
	state.yFlags = build.yFlags;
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
				state.autoFitX = false;
				state.autoFitY = false;
				state.limitsInitialized = true;
			}
		}
		else if (build.limitsCond == PlotLimitsCond::Always)
		{
			state.xMin = build.xMin;
			state.xMax = build.xMax;
			state.yMin = build.yMin;
			state.yMax = build.yMax;
			state.autoFitX = false;
			state.autoFitY = false;
			state.limitsInitialized = true;
		}
		else
		{
			state.autoFitX = true;
			state.autoFitY = true;
			state.limitsInitialized = true;
		}
	}

	if (has(build.xFlags, PlotAxisFlags::AutoFit))
		state.autoFitX = true;

	if (has(build.yFlags, PlotAxisFlags::AutoFit))
		state.autoFitY = true;

	plotFitData(build, state, settings, state.autoFitX, state.autoFitY);

	if (state.xMax - state.xMin < settings.minRange)
		state.xMax = state.xMin + settings.minRange;

	if (state.yMax - state.yMin < settings.minRange)
		state.yMax = state.yMin + settings.minRange;

	Font* font = ctx->theme->getElement(WidgetElementId::LabelBody).normalState().font;
	Point textCharSize = plotTextSize(font, "0");
	f32 fontHeight = textCharSize.y > 0.0f ? textCharSize.y : 12.0f * scale;
	f32 padding = settings.padding * scale;
	f32 labelSpacing = settings.labelSpacing * scale;
	f32 tickLength = settings.tickLength * scale;
	Rect content = outerRect.contract(padding);

	if (content.width < 1.0f || content.height < 1.0f)
	{
		state.hovered = false;
		state.mouseInPlot = false;
		state.dragging = false;

		if (ctx->widget.captureId == build.id)
		{
			ctx->widget.captureId = 0;
			windowReleaseCapture();
		}

		return;
	}

	bool xOpposite = has(build.xFlags, PlotAxisFlags::Opposite);
	bool yOpposite = has(build.yFlags, PlotAxisFlags::Opposite);
	bool xNoLabels = has(build.xFlags, PlotAxisFlags::NoTickLabels);
	bool yNoLabels = has(build.yFlags, PlotAxisFlags::NoTickLabels);
	bool xNoLabel = has(build.xFlags, PlotAxisFlags::NoLabel) || build.xLabel.empty();
	bool yNoLabel = has(build.yFlags, PlotAxisFlags::NoLabel) || build.yLabel.empty();
	bool noTitle = has(build.flags, PlotFlags::NoTitle) || build.title.empty();

	f32 topBand = 0.0f;

	if (!noTitle)
		topBand = std::max(topBand, settings.titleHeight * scale);

	if (!yNoLabel)
		topBand = std::max(topBand, fontHeight + labelSpacing);

	f32 xRange = state.xMax - state.xMin;
	f32 yRange = state.yMax - state.yMin;
	f32 xStep = plotNiceStep(xRange / std::max(2.0f, floorf((content.width - 60.0f * scale) / (70.0f * scale))));
	f32 yStep = plotNiceStep(yRange / std::max(2.0f, floorf((content.height - 30.0f * scale) / (34.0f * scale))));

	std::vector<f32> xMajorTicks, xMinorTicks, yMajorTicks, yMinorTicks;
	plotBuildTicks(state.xMin, state.xMax, xStep, xMajorTicks);
	plotBuildTicks(state.xMin, state.xMax, xStep / 5.0f, xMinorTicks);
	plotBuildTicks(state.yMin, state.yMax, yStep, yMajorTicks);
	plotBuildTicks(state.yMin, state.yMax, yStep / 5.0f, yMinorTicks);

	f32 yLabelWidth = 0.0f;

	if (!yNoLabels)
	{
		char tickText[64];

		for (f32 value : yMajorTicks)
		{
			plotFormatValue(tickText, sizeof(tickText), value, yStep);
			yLabelWidth = std::max(yLabelWidth, plotTextSize(font, tickText).x);
		}
	}

	f32 xAxisMargin = tickLength
		+ (xNoLabels ? 0.0f : fontHeight + labelSpacing)
		+ (xNoLabel ? 0.0f : fontHeight + labelSpacing);
	f32 yAxisMargin = tickLength
		+ (yNoLabels ? 0.0f : yLabelWidth + labelSpacing);

	yAxisMargin = std::min(yAxisMargin, content.width * 0.45f);
	xAxisMargin = std::min(xAxisMargin, content.height * 0.45f);

	Rect plotRect = content;
	plotRect.y += topBand;
	plotRect.height -= topBand;

	if (xOpposite)
	{
		plotRect.y += xAxisMargin;
		plotRect.height -= xAxisMargin;
	}
	else
	{
		plotRect.height -= xAxisMargin;
	}

	if (yOpposite)
	{
		plotRect.width -= yAxisMargin;
	}
	else
	{
		plotRect.x += yAxisMargin;
		plotRect.width -= yAxisMargin;
	}

	plotRect.width = std::max(plotRect.width, 1.0f);
	plotRect.height = std::max(plotRect.height, 1.0f);

	// recompute the steps with the final plot area
	xStep = plotNiceStep(xRange / std::max(2.0f, floorf(plotRect.width / (70.0f * scale))));
	yStep = plotNiceStep(yRange / std::max(2.0f, floorf(plotRect.height / (34.0f * scale))));
	plotBuildTicks(state.xMin, state.xMax, xStep, xMajorTicks);
	plotBuildTicks(state.xMin, state.xMax, xStep / 5.0f, xMinorTicks);
	plotBuildTicks(state.yMin, state.yMax, yStep, yMajorTicks);
	plotBuildTicks(state.yMin, state.yMax, yStep / 5.0f, yMinorTicks);

	PlotTransform transform;
	transform.rect = plotRect;
	transform.xMin = state.xMin;
	transform.xMax = state.xMax;
	transform.yMin = state.yMin;
	transform.yMax = state.yMax;
	transform.invertX = has(build.xFlags, PlotAxisFlags::Invert);
	transform.invertY = has(build.yFlags, PlotAxisFlags::Invert);

	Point mouse = ctx->mousePosition;
	bool widgetDisabled = ctx->widget.disabled;
	bool canInteract = !ctx->widget.captureId || ctx->widget.captureId == build.id;
	bool mouseInWidget = outerRect.contains(mouse) && ctx->hoveringThisWindow && ctx->isActiveLayer() && canInteract;
	bool mouseInPlot = plotRect.contains(mouse) && mouseInWidget;

	state.hovered = mouseInWidget;
	state.mouseInPlot = mouseInPlot;
	state.mousePlotPosition = {
		transform.xMin + (mouse.x - plotRect.x) / plotRect.width * (transform.xMax - transform.xMin),
		transform.yMin + (plotRect.bottom() - mouse.y) / plotRect.height * (transform.yMax - transform.yMin)
	};

	if (has(build.xFlags, PlotAxisFlags::Invert))
		state.mousePlotPosition.x = transform.xMin + (plotRect.right() - mouse.x) / plotRect.width * (transform.xMax - transform.xMin);

	if (has(build.yFlags, PlotAxisFlags::Invert))
		state.mousePlotPosition.y = transform.yMin + (mouse.y - plotRect.y) / plotRect.height * (transform.yMax - transform.yMin);

	if (mouseInWidget && !ctx->widget.captureId)
	{
		ctx->widget.hoveredId = build.id;
		ctx->widget.hovered = true;
		ctx->widget.hoveredWidgetRect = outerRect;
	}

	std::vector<PlotLegendEntry> legendEntries;
	PlotLegendLayout legendLayout;

	if (!has(build.flags, PlotFlags::NoLegend))
	{
		plotCollectLegendEntries(build, state, settings, legendEntries);
		legendLayout = plotLayoutLegend(build, settings, plotRect, scale, font, legendEntries);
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

	if (state.dragging)
	{
		if (event.type == InputEvent::Type::WindowLostFocus
			|| widgetDisabled
			|| !ctx->isActiveLayer()
			|| (event.type == InputEvent::Type::MouseUp && event.mouse.button == state.dragButton))
		{
			state.dragging = false;
			endCapture();
			consumed = true;
		}
		else if (event.type == InputEvent::Type::MouseMove)
		{
			bool shiftOnly = has(event.mouse.modifiers, KeyModifiers::Shift);
			bool controlOnly = has(event.mouse.modifiers, KeyModifiers::Control);
			f32 dx = (mouse.x - state.dragStartMouse.x) / plotRect.width;
			f32 dy = (mouse.y - state.dragStartMouse.y) / plotRect.height;

			if (!has(build.xFlags, PlotAxisFlags::Lock) && !has(build.flags, PlotFlags::NoPan) && !controlOnly)
			{
				f32 delta = dx * (state.dragStartXMax - state.dragStartXMin) * (transform.invertX ? 1.0f : -1.0f);
				state.xMin = state.dragStartXMin + delta;
				state.xMax = state.dragStartXMax + delta;
			}

			if (!has(build.yFlags, PlotAxisFlags::Lock) && !has(build.flags, PlotFlags::NoPan) && !shiftOnly)
			{
				f32 delta = dy * (state.dragStartYMax - state.dragStartYMin) * (transform.invertY ? -1.0f : 1.0f);
				state.yMin = state.dragStartYMin + delta;
				state.yMax = state.dragStartYMax + delta;
			}

			consumed = true;
			forceRepaint();
		}

		setCursor(MouseCursorType::SizeAll);
	}
	else if (mouseInWidget && !widgetDisabled)
	{
		if (!legendLayout.rect.isZero() && legendLayout.rect.contains(mouse))
		{
			setCursor(MouseCursorType::HandPointing);
		}
		else if (mouseInPlot)
		{
			setCursor(has(build.flags, PlotFlags::Crosshairs) ? MouseCursorType::CrossHair : MouseCursorType::SizeAll);
		}

		if (event.type == InputEvent::Type::MouseWheel && mouseInPlot
			&& !has(build.flags, PlotFlags::NoZoom)
			&& event.mouse.wheel.y != 0.0f && std::isfinite(event.mouse.wheel.y))
		{
			bool shiftOnly = has(event.mouse.modifiers, KeyModifiers::Shift);
			bool controlOnly = has(event.mouse.modifiers, KeyModifiers::Control);
			f32 zoomStep = (std::isfinite(settings.zoomStep) && settings.zoomStep > 0.0f) ? settings.zoomStep : 1.0f;
			f32 factor = event.mouse.wheel.y > 0.0f ? 1.0f / zoomStep : zoomStep;
			f32 mx = state.mousePlotPosition.x;
			f32 my = state.mousePlotPosition.y;

			if (!has(build.xFlags, PlotAxisFlags::Lock) && !controlOnly)
			{
				state.autoFitX = false;
				state.xMin = mx + (state.xMin - mx) * factor;
				state.xMax = mx + (state.xMax - mx) * factor;

				if (state.xMax - state.xMin < settings.minRange)
				{
					f32 center = (state.xMin + state.xMax) * 0.5f;
					state.xMin = center - settings.minRange * 0.5f;
					state.xMax = center + settings.minRange * 0.5f;
				}
			}

			if (!has(build.yFlags, PlotAxisFlags::Lock) && !shiftOnly)
			{
				state.autoFitY = false;
				state.yMin = my + (state.yMin - my) * factor;
				state.yMax = my + (state.yMax - my) * factor;

				if (state.yMax - state.yMin < settings.minRange)
				{
					f32 center = (state.yMin + state.yMax) * 0.5f;
					state.yMin = center - settings.minRange * 0.5f;
					state.yMax = center + settings.minRange * 0.5f;
				}
			}

			consumed = true;
			forceRepaint();
		}
		else if (event.type == InputEvent::Type::MouseDown
			&& (event.mouse.button == MouseButton::Left || event.mouse.button == MouseButton::Middle))
		{
			bool legendHit = false;

			// the legend is toggled with the left mouse button only
			if (event.mouse.button == MouseButton::Left)
			{
				for (size_t i = 0; i < legendLayout.rows.size() && i < legendEntries.size(); i++)
				{
					if (!legendLayout.rows[i].contains(mouse))
						continue;

					state.legendHidden[legendEntries[i].label] = !legendEntries[i].hidden;

					for (auto& series : build.series)
					{
						if (series.type == PlotSeries::Type::BarGroups || series.label != legendEntries[i].label)
							continue;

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
					state.autoFitX = true;
					state.autoFitY = true;
					consumed = true;
					forceRepaint();
				}
				else if (!has(build.flags, PlotFlags::NoPan)
					&& (!has(build.xFlags, PlotAxisFlags::Lock) || !has(build.yFlags, PlotAxisFlags::Lock)))
				{
					state.dragging = true;
					state.dragButton = event.mouse.button;
					state.dragStartMouse = mouse;
					state.dragStartXMin = state.xMin;
					state.dragStartXMax = state.xMax;
					state.dragStartYMin = state.yMin;
					state.dragStartYMax = state.yMax;
					state.autoFitX = false;
					state.autoFitY = false;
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
			state.autoFitX = true;
			state.autoFitY = true;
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

	transform.xMin = state.xMin;
	transform.xMax = state.xMax;
	transform.yMin = state.yMin;
	transform.yMax = state.yMax;

	ctx->renderer.pushClipRect(outerRect);

	// background
	ctx->renderer.cmdSetColor(settings.backgroundColor);
	ctx->renderer.cmdDrawFilledRectangle(outerRect);
	ctx->renderer.cmdSetColor(settings.plotBackgroundColor);
	ctx->renderer.cmdDrawFilledRectangle(plotRect);

	// grid
	if (!has(build.flags, PlotFlags::NoFrame))
	{
		ctx->renderer.pushClipRect(plotRect);

		if (!has(build.xFlags, PlotAxisFlags::NoGridLines))
		{
			for (f32 value : xMinorTicks)
			{
				f32 x = transform.x(value);

				ctx->renderer.cmdSetLineStyle(LineStyle(settings.gridColor, scale));
				ctx->renderer.cmdDrawLine({ x, plotRect.y }, { x, plotRect.bottom() });
			}

			for (f32 value : xMajorTicks)
			{
				f32 x = transform.x(value);

				ctx->renderer.cmdSetLineStyle(LineStyle(settings.gridStrongColor, scale));
				ctx->renderer.cmdDrawLine({ x, plotRect.y }, { x, plotRect.bottom() });
			}
		}

		if (!has(build.yFlags, PlotAxisFlags::NoGridLines))
		{
			for (f32 value : yMinorTicks)
			{
				f32 y = transform.y(value);

				ctx->renderer.cmdSetLineStyle(LineStyle(settings.gridColor, scale));
				ctx->renderer.cmdDrawLine({ plotRect.x, y }, { plotRect.right(), y });
			}

			for (f32 value : yMajorTicks)
			{
				f32 y = transform.y(value);

				ctx->renderer.cmdSetLineStyle(LineStyle(settings.gridStrongColor, scale));
				ctx->renderer.cmdDrawLine({ plotRect.x, y }, { plotRect.right(), y });
			}
		}

		ctx->renderer.popClipRect();
		ctx->renderer.cmdSetLineStyle(LineStyle(settings.axisColor, scale));
		ctx->renderer.cmdDrawRectangle(plotRect);
	}

	// series
	ctx->renderer.pushClipRect(plotRect);
	plotDrawSeries(build, state, transform, settings, scale);
	ctx->renderer.popClipRect();

	// crosshairs
	if (has(build.flags, PlotFlags::Crosshairs) && mouseInPlot)
	{
		ctx->renderer.pushClipRect(plotRect);
		ctx->renderer.cmdSetLineStyle(LineStyle(settings.crosshairColor, scale));
		ctx->renderer.cmdDrawLine({ mouse.x, plotRect.y }, { mouse.x, plotRect.bottom() });
		ctx->renderer.cmdDrawLine({ plotRect.x, mouse.y }, { plotRect.right(), mouse.y });
		ctx->renderer.popClipRect();
	}

	// axes ticks and labels
	{
		char tickText[64];

		if (!has(build.xFlags, PlotAxisFlags::NoTickMarks))
		{
			for (f32 value : xMajorTicks)
			{
				f32 x = transform.x(value);

				ctx->renderer.cmdSetLineStyle(LineStyle(settings.axisColor, scale));

				if (xOpposite)
					ctx->renderer.cmdDrawLine({ x, plotRect.y - tickLength }, { x, plotRect.y });
				else
					ctx->renderer.cmdDrawLine({ x, plotRect.bottom() }, { x, plotRect.bottom() + tickLength });
			}
		}

		if (!has(build.yFlags, PlotAxisFlags::NoTickMarks))
		{
			for (f32 value : yMajorTicks)
			{
				f32 y = transform.y(value);

				ctx->renderer.cmdSetLineStyle(LineStyle(settings.axisColor, scale));

				if (yOpposite)
					ctx->renderer.cmdDrawLine({ plotRect.right(), y }, { plotRect.right() + tickLength, y });
				else
					ctx->renderer.cmdDrawLine({ plotRect.x - tickLength, y }, { plotRect.x, y });
			}
		}

		if (!xNoLabels)
		{
			f32 labelY = xOpposite
				? plotRect.y - tickLength - fontHeight
				: plotRect.bottom() + tickLength;

			for (f32 value : xMajorTicks)
			{
				f32 x = transform.x(value);

				plotFormatValue(tickText, sizeof(tickText), value, xStep);
				plotDrawText(font, tickText, { x - 50.0f * scale, labelY, 100.0f * scale, fontHeight }, settings.dimTextColor, HAlignType::Center);
			}
		}

		if (!yNoLabels)
		{
			for (f32 value : yMajorTicks)
			{
				f32 y = transform.y(value);

				plotFormatValue(tickText, sizeof(tickText), value, yStep);

				if (yOpposite)
				{
					plotDrawText(font, tickText, { plotRect.right() + tickLength, y - fontHeight * 0.5f, yLabelWidth, fontHeight }, settings.dimTextColor, HAlignType::Left);
				}
				else
				{
					plotDrawText(font, tickText, { plotRect.x - tickLength - yLabelWidth, y - fontHeight * 0.5f, yLabelWidth, fontHeight }, settings.dimTextColor, HAlignType::Right);
				}
			}
		}
	}

	// title
	if (!noTitle)
	{
		plotDrawText(font, build.title.c_str(), { content.x, content.y, content.width, topBand }, settings.textColor, HAlignType::Center);
	}

	// y axis label, drawn horizontally in the top band
	if (!yNoLabel)
	{
		plotDrawText(font, build.yLabel.c_str(), { content.x, content.y, content.width, topBand }, settings.dimTextColor, HAlignType::Left);
	}

	// x axis label
	if (!xNoLabel)
	{
		f32 labelY = xOpposite
			? plotRect.y - tickLength - (xNoLabels ? 0.0f : fontHeight + labelSpacing) - fontHeight - labelSpacing
			: plotRect.bottom() + tickLength + (xNoLabels ? 0.0f : fontHeight + labelSpacing);

		plotDrawText(font, build.xLabel.c_str(), { plotRect.x, labelY, plotRect.width, fontHeight }, settings.dimTextColor, HAlignType::Center);
	}

	// legend
	if (!has(build.flags, PlotFlags::NoLegend) && !legendLayout.rect.isZero())
	{
		ctx->renderer.cmdSetColor(settings.legendBackgroundColor);
		ctx->renderer.cmdDrawFilledRectangle(legendLayout.rect);
		ctx->renderer.cmdSetLineStyle(LineStyle(settings.legendBorderColor, scale));
		ctx->renderer.cmdDrawRectangle(legendLayout.rect);

		f32 swatchWidth = settings.legendSwatchWidth * scale;
		f32 spacing = settings.labelSpacing * scale;
		f32 rowPadding = settings.legendPadding * scale;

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

			plotDrawText(
				font,
				legendEntries[i].label.c_str(),
				{ swatchRect.right() + spacing, rowRect.y, rowRect.width - swatchWidth - spacing + rowPadding, rowRect.height },
				textColor,
				HAlignType::Left);
		}
	}

	// mouse text
	if (!has(build.flags, PlotFlags::NoMouseText) && mouseInPlot && !state.dragging)
	{
		char xText[64], yText[64], mouseText[160];

		plotFormatValue(xText, sizeof(xText), state.mousePlotPosition.x, xStep);
		plotFormatValue(yText, sizeof(yText), state.mousePlotPosition.y, yStep);
		snprintf(mouseText, sizeof(mouseText), "%s, %s", xText, yText);

		Point textSize = plotTextSize(font, mouseText);
		f32 boxPadding = settings.mouseTextPadding * scale;
		Rect boxRect = plotLocationRect(
			plotRect,
			{ textSize.x + boxPadding * 2.0f, textSize.y + boxPadding * 2.0f },
			build.mouseTextLocation,
			boxPadding);

		ctx->renderer.cmdSetColor(settings.legendBackgroundColor);
		ctx->renderer.cmdDrawFilledRectangle(boxRect);
		ctx->renderer.cmdSetLineStyle(LineStyle(settings.legendBorderColor, scale));
		ctx->renderer.cmdDrawRectangle(boxRect);
		plotDrawText(font, mouseText, boxRect, settings.textColor, HAlignType::Center);
	}

	if (widgetDisabled)
	{
		ctx->renderer.cmdSetColor(settings.disabledOverlayColor);
		ctx->renderer.cmdDrawFilledRectangle(outerRect);
	}

	ctx->renderer.popClipRect();
}

void plotSetupTitle(const char* title)
{
	if (!ctx->plotBuild.active)
		return;

	ctx->plotBuild.title = title ? title : "";
}

void plotSetupAxes(const char* xLabel, const char* yLabel, PlotAxisFlags xFlags, PlotAxisFlags yFlags)
{
	if (!ctx->plotBuild.active)
		return;

	ctx->plotBuild.xLabel = xLabel ? xLabel : "";
	ctx->plotBuild.yLabel = yLabel ? yLabel : "";
	ctx->plotBuild.xFlags = xFlags;
	ctx->plotBuild.yFlags = yFlags;
}

void plotSetupAxesLimits(f32 xMin, f32 xMax, f32 yMin, f32 yMax, PlotLimitsCond cond)
{
	if (!ctx->plotBuild.active)
		return;

	ctx->plotBuild.hasLimits = true;
	ctx->plotBuild.xMin = xMin;
	ctx->plotBuild.xMax = xMax;
	ctx->plotBuild.yMin = yMin;
	ctx->plotBuild.yMax = yMax;
	ctx->plotBuild.limitsCond = cond;
}

void plotSetupLegend(PlotLocation location, PlotLegendFlags flags)
{
	if (!ctx->plotBuild.active)
		return;

	ctx->plotBuild.legendSetup = true;
	ctx->plotBuild.legendLocation = location;
	ctx->plotBuild.legendFlags = flags;
}

void plotSetupMouseText(PlotLocation location)
{
	if (!ctx->plotBuild.active)
		return;

	ctx->plotBuild.mouseTextSetup = true;
	ctx->plotBuild.mouseTextLocation = location;
}

static PlotWidgetState* plotQueryState()
{
	if (ctx->plotBuild.active)
		return &ctx->plotStates[ctx->plotBuild.id];

	if (ctx->lastPlotId)
	{
		auto iter = ctx->plotStates.find(ctx->lastPlotId);

		if (iter != ctx->plotStates.end())
			return &iter->second;
	}

	return nullptr;
}

bool plotIsHovered()
{
	if (ctx->plotBuild.active)
		return ctx->plotStates[ctx->plotBuild.id].hovered;

	PlotWidgetState* state = plotQueryState();

	return state ? state->hovered : false;
}

bool plotGetLimits(f32* xMin, f32* xMax, f32* yMin, f32* yMax)
{
	PlotWidgetState* state = plotQueryState();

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

	return true;
}

bool plotGetMousePosition(f32* x, f32* y)
{
	PlotWidgetState* state = plotQueryState();

	if (!state || !state->mouseInPlot)
		return false;

	if (x)
		*x = state->mousePlotPosition.x;

	if (y)
		*y = state->mousePlotPosition.y;

	return true;
}

void plotLine(const char* label, const f32* xs, const f32* ys, u32 count, const Color& color, f32 lineWidth)
{
	if (!ctx->plotBuild.active || !xs || !ys || count == 0)
		return;

	PlotSeries& series = plotAddSeries(PlotSeries::Type::Line, label, color);
	series.xs = xs;
	series.ys = ys;
	series.count = count;
	series.lineWidth = lineWidth > 0.0f ? lineWidth : ctx->settings.plot.lineWidth;
}

void plotScatter(const char* label, const f32* xs, const f32* ys, u32 count, const Color& color, f32 markerSize)
{
	if (!ctx->plotBuild.active || !xs || !ys || count == 0)
		return;

	PlotSeries& series = plotAddSeries(PlotSeries::Type::Scatter, label, color);
	series.xs = xs;
	series.ys = ys;
	series.count = count;
	series.markerSize = markerSize;
}

void plotStairs(const char* label, const f32* xs, const f32* ys, u32 count, const Color& color, f32 lineWidth)
{
	if (!ctx->plotBuild.active || !xs || !ys || count == 0)
		return;

	PlotSeries& series = plotAddSeries(PlotSeries::Type::Stairs, label, color);
	series.xs = xs;
	series.ys = ys;
	series.count = count;
	series.lineWidth = lineWidth > 0.0f ? lineWidth : ctx->settings.plot.lineWidth;
}

void plotShaded(const char* label, const f32* xs, const f32* ys, u32 count, f32 yReference, const Color& color)
{
	if (!ctx->plotBuild.active || !xs || !ys || count == 0)
		return;

	PlotSeries& series = plotAddSeries(PlotSeries::Type::Shaded, label, color);
	series.xs = xs;
	series.ys = ys;
	series.count = count;
	series.yReference = yReference;
}

void plotBars(const char* label, const f32* xs, const f32* ys, u32 count, f32 barWidth, const Color& color)
{
	if (!ctx->plotBuild.active || !xs || !ys || count == 0)
		return;

	PlotSeries& series = plotAddSeries(PlotSeries::Type::Bars, label, color);
	series.xs = xs;
	series.ys = ys;
	series.count = count;
	series.barWidth = barWidth > 0.0f ? barWidth : ctx->settings.plot.barWidth;
	series.yReference = 0.0f;
}

void plotBarGroups(const char* const* labels, const f32* values, u32 itemCount, u32 groupCount, f32 groupWidth, f32 shift)
{
	if (!ctx->plotBuild.active || !values || itemCount == 0 || groupCount == 0)
		return;

	PlotSeries& series = plotAddSeries(PlotSeries::Type::BarGroups, nullptr, Color::white);
	series.labels = labels;
	series.values = values;
	series.itemCount = itemCount;
	series.groupCount = groupCount;
	series.groupWidth = groupWidth > 0.0f ? groupWidth : ctx->settings.plot.barWidth;
	series.shift = shift;
}

void plotErrorBars(
	const char* label,
	const f32* xs,
	const f32* ys,
	const f32* errNeg,
	const f32* errPos,
	u32 count,
	const Color& color)
{
	if (!ctx->plotBuild.active || !xs || !ys || !errNeg || !errPos || count == 0)
		return;

	PlotSeries& series = plotAddSeries(PlotSeries::Type::ErrorBars, label, color);
	series.xs = xs;
	series.ys = ys;
	series.errNeg = errNeg;
	series.errPos = errPos;
	series.count = count;
	series.lineWidth = ctx->settings.plot.lineWidth;
}

void plotStems(const char* label, const f32* xs, const f32* ys, u32 count, f32 yReference, const Color& color)
{
	if (!ctx->plotBuild.active || !xs || !ys || count == 0)
		return;

	PlotSeries& series = plotAddSeries(PlotSeries::Type::Stems, label, color);
	series.xs = xs;
	series.ys = ys;
	series.count = count;
	series.yReference = yReference;
	series.lineWidth = ctx->settings.plot.lineWidth;
}

void plotInfiniteLines(const char* label, const f32* values, u32 count, const Color& color, bool horizontal)
{
	if (!ctx->plotBuild.active || !values || count == 0)
		return;

	PlotSeries& series = plotAddSeries(PlotSeries::Type::InfiniteLines, label, color);
	series.values = values;
	series.count = count;
	series.horizontal = horizontal;
	series.lineWidth = ctx->settings.plot.lineWidth;
}

void plotHeatmap(const char* label, const f32* values, u32 rows, u32 cols, f32 scaleMin, f32 scaleMax)
{
	if (!ctx->plotBuild.active || !values || rows == 0 || cols == 0)
		return;

	PlotSeries& series = plotAddSeries(PlotSeries::Type::Heatmap, label, Color::white);
	series.values = values;
	series.rows = rows;
	series.cols = cols;
	series.scaleMin = scaleMin;
	series.scaleMax = scaleMax;
}

void plotHistogram(const char* label, const f32* values, u32 count, u32 bins, bool cumulative, const Color& color)
{
	if (!ctx->plotBuild.active || !values || count == 0)
		return;

	PlotSeries& series = plotAddSeries(PlotSeries::Type::Histogram, label, color);
	series.values = values;
	series.count = count;
	series.bins = bins;
	series.cumulative = cumulative;
}

void plotDigital(const char* label, const f32* xs, const f32* ys, u32 count, const Color& color)
{
	if (!ctx->plotBuild.active || !xs || !ys || count == 0)
		return;

	PlotSeries& series = plotAddSeries(PlotSeries::Type::Digital, label, color);
	series.xs = xs;
	series.ys = ys;
	series.count = count;
	series.lineWidth = ctx->settings.plot.lineWidth;
}

void plotText(f32 x, f32 y, const char* text, const Color& color)
{
	if (!ctx->plotBuild.active || !text || !text[0])
		return;

	PlotSeries& series = plotAddSeries(PlotSeries::Type::Text, nullptr, color);
	series.textPosition = { x, y };
	series.text = text;
}

void plotDummy(const char* label, const Color& color)
{
	if (!ctx->plotBuild.active)
		return;

	plotAddSeries(PlotSeries::Type::Dummy, label, color);
}

}
