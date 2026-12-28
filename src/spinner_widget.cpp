#include "context.h"
#include "renderer.h"
#include "theme.h"
#include "util.h"
#include <algorithm>
#include <math.h>
#include <cmath>

namespace hui
{
namespace
{
constexpr f32 pi = 3.14159265359f;
constexpr f32 twoPi = 6.28318530718f;
constexpr f32 arcSweep = 1.5f * pi;
constexpr f32 baseSpeed = 1.0f;
constexpr f32 fadeAmount = 0.85f;
constexpr f32 minThickness = 1.5f;
constexpr u32 arcSegments = 40;
constexpr u32 circleSegments = 16;
constexpr u32 dotCount = 8;
constexpr u32 barCount = 12;

Color colorLerp(const Color& a, const Color& b, f32 t)
{
	return {
		a.r + (b.r - a.r) * t,
		a.g + (b.g - a.g) * t,
		a.b + (b.b - a.b) * t,
		a.a + (b.a - a.a) * t };
}

Color colorAlpha(const Color& color, f32 alpha)
{
	Color out = color;

	out.a *= alpha;
	return out;
}

void drawFilledCircle(const Point& center, f32 radius, const Color& color)
{
	const f32 step = twoPi / (f32)circleSegments;
	Point prev(center.x + radius, center.y);

	for (u32 i = 1; i <= circleSegments; i++)
	{
		const f32 angle = step * (f32)i;
		Point next(center.x + cosf(angle) * radius, center.y + sinf(angle) * radius);

		ctx->renderer.cmdDrawSolidTriangle(center, prev, next, color, color, color);
		prev = next;
	}
}

void drawRingArc(
	const Point& center,
	f32 radius,
	f32 thickness,
	f32 startAngle,
	f32 endAngle,
	const Color& startColor,
	const Color& endColor)
{
	const f32 innerRadius = radius - thickness * 0.5f;
	const f32 outerRadius = radius + thickness * 0.5f;
	const f32 step = (endAngle - startAngle) / (f32)arcSegments;
	Point prevInner(center.x + cosf(startAngle) * innerRadius, center.y + sinf(startAngle) * innerRadius);
	Point prevOuter(center.x + cosf(startAngle) * outerRadius, center.y + sinf(startAngle) * outerRadius);
	Color prevColor = startColor;

	for (u32 i = 1; i <= arcSegments; i++)
	{
		const f32 angle = startAngle + step * (f32)i;
		Point nextInner(center.x + cosf(angle) * innerRadius, center.y + sinf(angle) * innerRadius);
		Point nextOuter(center.x + cosf(angle) * outerRadius, center.y + sinf(angle) * outerRadius);
		Color nextColor = colorLerp(startColor, endColor, (f32)i / (f32)arcSegments);

		ctx->renderer.cmdDrawSolidTriangle(prevInner, nextInner, nextOuter, prevColor, nextColor, nextColor);
		ctx->renderer.cmdDrawSolidTriangle(prevInner, nextOuter, prevOuter, prevColor, nextColor, prevColor);
		prevInner = nextInner;
		prevOuter = nextOuter;
		prevColor = nextColor;
	}
}

void drawBar(const Point& center, f32 angle, f32 innerRadius, f32 outerRadius, f32 halfWidth, const Color& color)
{
	const f32 dirX = cosf(angle);
	const f32 dirY = sinf(angle);
	const f32 normalX = -dirY;
	const f32 normalY = dirX;
	Point inner(center.x + dirX * innerRadius, center.y + dirY * innerRadius);
	Point outer(center.x + dirX * outerRadius, center.y + dirY * outerRadius);
	Point p0(inner.x - normalX * halfWidth, inner.y - normalY * halfWidth);
	Point p1(inner.x + normalX * halfWidth, inner.y + normalY * halfWidth);
	Point p2(outer.x + normalX * halfWidth, outer.y + normalY * halfWidth);
	Point p3(outer.x - normalX * halfWidth, outer.y - normalY * halfWidth);

	ctx->renderer.cmdDrawSolidTriangle(p0, p1, p2, color, color, color);
	ctx->renderer.cmdDrawSolidTriangle(p0, p2, p3, color, color, color);
}
} // namespace

void spinner(SpinnerStyle style, f32 size, f32 speed)
{
	auto& bodyElem = ctx->theme->getElement(WidgetElementId::SpinnerBody);
	auto& trackElem = ctx->theme->getElement(WidgetElementId::SpinnerTrack);

	ctx->setLabelAndId(nullptr);

	f32 diameter = size;
	bool hasNextHeight = ctx->widget.hasNextHeight;

	if (!std::isfinite(speed))
		speed = 1.0f;

	if (!std::isfinite(diameter))
		diameter = 0.0f;

	if (hasNextHeight)
	{
		diameter = ctx->widget.nextHeight;

		if (!std::isfinite(diameter))
			diameter = 0.0f;
	}
	else
	{
		if (diameter <= 0.0f)
		{
			diameter = ctx->settings.lineHeight > 0.0f
				? ctx->settings.lineHeight
				: bodyElem.normalState().height;
		}

		if (!std::isfinite(diameter) || diameter <= 0.0f)
			return;

		ctx->widget.nextHeight = diameter;
		ctx->widget.hasNextHeight = true;
	}

	if (diameter <= 0.0f)
	{
		if (hasNextHeight)
			ctx->widget.hasNextHeight = false;

		return;
	}

	if (!ctx->widget.hasNextWidth)
	{
		ctx->widget.customWidth = diameter;
		ctx->widget.hasCustomWidth = true;
	}

	addWidget(diameter, false);

	ctx->widget.visible = true;

	if (ctx->widget.rect.outside(ctx->renderer.getClipRect()))
	{
		ctx->widget.visible = false;
		return;
	}

	forceRepaint();

	auto bodyState = &bodyElem.normalState();
	auto trackState = &trackElem.normalState();

	if (ctx->widget.disabled)
	{
		bodyState = &bodyElem.getState(WidgetStateType::Disabled);
		trackState = &trackElem.getState(WidgetStateType::Disabled);
	}

	const Color bodyColor = tintApply(bodyState->color, TintColorType::Body);
	const Color trackColor = tintApply(trackState->color, TintColorType::Body);
	const Rect& rc = ctx->widget.rect;
	const Point center = rc.center();
	const f32 component = std::min(rc.width, rc.height);
	const f32 thickness = std::min(std::max(component * 0.1f, minThickness * ctx->scale), component * 0.5f);
	const f32 radius = component * 0.5f - thickness * 0.5f;

	if (radius <= 0.0f)
		return;

	const f32 rotation = fmodf(ctx->totalTime * speed * baseSpeed * twoPi, twoPi);

	switch (style)
	{
	case SpinnerStyle::Arc:
		drawRingArc(center, radius, thickness, 0.0f, twoPi, trackColor, trackColor);
		drawRingArc(center, radius, thickness, rotation, rotation + arcSweep,
			colorAlpha(bodyColor, 0.1f), bodyColor);
		break;

	case SpinnerStyle::Dots:
	{
		const f32 dotRadius = std::max(component * 0.09f, thickness * 0.75f);
		const f32 orbitRadius = std::max(radius - dotRadius, 0.0f);
		const f32 angleStep = twoPi / (f32)dotCount;

		for (u32 i = 0; i < dotCount; i++)
		{
			const f32 trail = (f32)i / (f32)dotCount;
			const f32 angle = rotation - angleStep * (f32)i;
			Point dotCenter(
				center.x + cosf(angle) * orbitRadius,
				center.y + sinf(angle) * orbitRadius);

			drawFilledCircle(dotCenter, dotRadius * (1.0f - trail * 0.5f),
				colorAlpha(bodyColor, 1.0f - trail * fadeAmount));
		}
	} break;

	case SpinnerStyle::Bars:
	{
		const f32 angleStep = twoPi / (f32)barCount;
		const f32 innerRadius = radius * 0.4f;
		const f32 halfWidth = std::max(component * 0.02f, 1.0f);

		for (u32 i = 0; i < barCount; i++)
		{
			const f32 trail = (f32)i / (f32)barCount;
			const f32 angle = rotation - angleStep * (f32)i;

			drawBar(center, angle, innerRadius, radius, halfWidth,
				colorAlpha(bodyColor, 1.0f - trail * fadeAmount));
		}
	} break;

	case SpinnerStyle::Pulse:
	{
		drawRingArc(center, radius, thickness, 0.0f, twoPi, trackColor, trackColor);

		const f32 phase = fmodf(ctx->totalTime * speed, 1.0f);

		for (u32 i = 0; i < 2; i++)
		{
			const f32 p = fmodf(phase + (f32)i * 0.5f, 1.0f);
			const f32 rippleRadius = radius * (0.2f + 0.8f * p);
			const f32 rippleThickness = std::min(std::max(thickness * (1.0f - p * 0.6f), minThickness * ctx->scale), rippleRadius * 0.9f);

			drawRingArc(center, rippleRadius, rippleThickness, 0.0f, twoPi,
				colorAlpha(bodyColor, 1.0f - p), colorAlpha(bodyColor, 1.0f - p));
		}
	} break;

	default:
		break;
	}
}

} // namespace hui
