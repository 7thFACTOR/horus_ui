#include <algorithm>
#include <cmath>
#include "context.h"
#include "theme.h"
#include "util.h"

namespace hui
{
static void imageDiscardPendingState()
{
	ctx->widget.nextDisabled = false;
	ctx->widget.hasNextWidth = false;
	ctx->widget.hasNextHeight = false;
	ctx->widget.hasCustomWidth = false;
	ctx->widget.hasNextFocusable = false;
	ctx->widget.nextFocusable = false;
	ctx->widget.nextFocused = false;
}

static f32 imageSameLineRemainingWidth()
{
	f32 consumedX = ctx->position.x - ctx->sameLine.currentPosition.x;

	if (!ctx->sameLine.wasEnabled)
		consumedX += ctx->sameLine.lastLineWidth + ctx->sameLine.nextSpacing * ctx->scale;

	return std::max(ctx->layout.width - consumedX, 0.0f);
}

bool image(HImage img, f32 height, HAlignType horizontalAlign, VAlignType verticalAlign, ImageFitType fit)
{
	Image* imgPtr = (Image*)img;
	bool autoHeight = false;
	bool hasPendingWidth = ctx->widget.hasNextWidth;
	bool hasPendingHeight = ctx->widget.hasNextHeight;
	f32 pendingWidthPx = 0.0f;
	f32 pendingHeightPx = 0.0f;

	if (!imgPtr)
	{
		imageDiscardPendingState();
		return false;
	}

	auto& padding = widgetGetPadding();
	f32 paddingX = padding.x * 2.0f * ctx->scale;
	f32 paddingY = padding.y * 2.0f * ctx->scale;

	if (hasPendingWidth)
	{
		pendingWidthPx = ctx->widget.nextWidth > 1.0f
			? ctx->widget.nextWidth * ctx->scale
			: ctx->widget.nextWidth * ctx->layout.width;
	}

	if (hasPendingHeight)
		pendingHeightPx = ctx->widget.nextHeight * ctx->scale;

	if (hasPendingHeight)
	{
		height = std::max(pendingHeightPx - paddingY, 0.0f);
	}
	else if (height <= 0)
	{
		height = imgPtr->height * ctx->scale;
		autoHeight = true;
	}
	else
	{
		height *= ctx->scale;
	}

	f32 newWidth = imgPtr->width * ctx->scale;
	f32 newHeight = height;
	f32 availableWidth = hasPendingWidth
		? std::max(pendingWidthPx - paddingX, 0.0f)
		: ctx->layout.width - paddingX;

	if (!ctx->sameLine.enabled)
	{
		if (fit == ImageFitType::KeepAspect)
		{
			viewportImageSizeFit(
				imgPtr->width * ctx->scale,
				imgPtr->height * ctx->scale,
				availableWidth,
				height, newWidth, newHeight, false, false);
		}
		else if (fit == ImageFitType::Stretch || (hasPendingWidth && fit == ImageFitType::None))
		{
			newWidth = availableWidth;
		}
	}
	else
	{
		if (fit == ImageFitType::KeepAspect)
		{
			viewportImageSizeFit(
				imgPtr->width * ctx->scale,
				imgPtr->height * ctx->scale,
				hasPendingWidth ? availableWidth : 0.0f,
				height, newWidth, newHeight, false, !hasPendingWidth);
		}
		else if (fit == ImageFitType::Stretch)
		{
			newWidth = hasPendingWidth ? availableWidth : imageSameLineRemainingWidth();
		}
		else if (hasPendingWidth && fit == ImageFitType::None)
		{
			newWidth = availableWidth;
		}
	}

	if (autoHeight)
	{
		height = newHeight;
	}

	// in sameLine mode, or if aligned left, constrain widget width to image size.
	// in normal mode with Center/Right alignment, let the widget use the full layout width
	// so horizontal alignment can position the image within it.
	if (ctx->sameLine.enabled || horizontalAlign == HAlignType::Left)
	{
		ctx->widget.customWidth = newWidth / ctx->scale;
		ctx->widget.hasCustomWidth = true;
	}

	ctx->id = genIdFromPosition("image");
	// height is already scaled, so keep the row single scaled
	addWidget(height / ctx->scale, false);

	Point pos = ctx->widget.rect.topLeft();

	switch (horizontalAlign)
	{
	case hui::HAlignType::Right:
		pos.x = ctx->widget.rect.right() - newWidth;
		break;
	case hui::HAlignType::Center:
		pos.x += (ctx->widget.rect.width - newWidth) / 2.0f;
		break;
	}

	switch (verticalAlign)
	{
	case hui::VAlignType::Bottom:
		pos.y = ctx->widget.rect.bottom() - newHeight;
		break;
	case hui::VAlignType::Center:
		pos.y += (ctx->widget.rect.height - newHeight) / 2.0f;
		break;
	}

	ctx->widget.rect = { pos.x, pos.y, newWidth, newHeight };
	buttonBehavior(false, ctx->widget.focusable);

	if (ctx->widget.focusable)
		widgetSetFocusable();

	if (ctx->widget.visible)
	{
		ctx->renderer.cmdSetColor(Color::white);
		ctx->renderer.cmdDrawImage(imgPtr, ctx->widget.rect);
	}

	return ctx->widget.clicked;
}

bool texture(HTexture texture, f32 textureWidth, f32 textureHeight, f32 height, HAlignType horizontalAlign, VAlignType verticalAlign, ImageFitType fit)
{
	if (!texture || !std::isfinite(textureWidth) || !std::isfinite(textureHeight)
		|| !(textureWidth > 0.0f) || !(textureHeight > 0.0f))
	{
		imageDiscardPendingState();
		return false;
	}

	bool autoHeight = false;
	bool hasPendingWidth = ctx->widget.hasNextWidth;
	bool hasPendingHeight = ctx->widget.hasNextHeight;
	f32 pendingWidthPx = 0.0f;
	f32 pendingHeightPx = 0.0f;
	auto& padding = widgetGetPadding();
	f32 paddingX = padding.x * 2.0f * ctx->scale;
	f32 paddingY = padding.y * 2.0f * ctx->scale;

	if (hasPendingWidth)
	{
		pendingWidthPx = ctx->widget.nextWidth > 1.0f
			? ctx->widget.nextWidth * ctx->scale
			: ctx->widget.nextWidth * ctx->layout.width;
	}

	if (hasPendingHeight)
		pendingHeightPx = ctx->widget.nextHeight * ctx->scale;

	if (hasPendingHeight)
	{
		height = std::max(pendingHeightPx - paddingY, 0.0f);
	}
	else if (height <= 0)
	{
		height = textureHeight * ctx->scale;
		autoHeight = true;
	}
	else
	{
		height *= ctx->scale;
	}

	f32 newWidth = textureWidth * ctx->scale;
	f32 newHeight = height;
	f32 availableWidth = hasPendingWidth
		? std::max(pendingWidthPx - paddingX, 0.0f)
		: ctx->layout.width - paddingX;

	if (!ctx->sameLine.enabled)
	{
		if (fit == ImageFitType::KeepAspect)
		{
			viewportImageSizeFit(
				textureWidth * ctx->scale,
				textureHeight * ctx->scale,
				availableWidth,
				height, newWidth, newHeight, false, false);
		}
		else if (fit == ImageFitType::Stretch || (hasPendingWidth && fit == ImageFitType::None))
		{
			newWidth = availableWidth;
		}
	}
	else
	{
		if (fit == ImageFitType::KeepAspect)
		{
			viewportImageSizeFit(
				textureWidth * ctx->scale,
				textureHeight * ctx->scale,
				hasPendingWidth ? availableWidth : 0.0f,
				height, newWidth, newHeight, false, !hasPendingWidth);
		}
		else if (fit == ImageFitType::Stretch)
		{
			newWidth = hasPendingWidth ? availableWidth : imageSameLineRemainingWidth();
		}
		else if (hasPendingWidth && fit == ImageFitType::None)
		{
			newWidth = availableWidth;
		}
	}

	if (autoHeight)
	{
		height = newHeight;
	}

	if (ctx->sameLine.enabled || horizontalAlign == HAlignType::Left)
	{
		ctx->widget.customWidth = newWidth / ctx->scale;
		ctx->widget.hasCustomWidth = true;
	}

	ctx->id = genIdFromPosition("texture");
	// height is already scaled, so keep the row single scaled
	addWidget(height / ctx->scale, false);

	Point pos = ctx->widget.rect.topLeft();

	switch (horizontalAlign)
	{
	case hui::HAlignType::Right:
		pos.x = ctx->widget.rect.right() - newWidth;
		break;
	case hui::HAlignType::Center:
		pos.x += (ctx->widget.rect.width - newWidth) / 2.0f;
		break;
	}

	switch (verticalAlign)
	{
	case hui::VAlignType::Bottom:
		pos.y = ctx->widget.rect.bottom() - newHeight;
		break;
	case hui::VAlignType::Center:
		pos.y += (ctx->widget.rect.height - newHeight) / 2.0f;
		break;
	}

	ctx->widget.rect = { pos.x, pos.y, newWidth, newHeight };
	buttonBehavior(false, ctx->widget.focusable);

	if (ctx->widget.focusable)
		widgetSetFocusable();

	if (ctx->widget.visible)
	{
		ctx->renderer.cmdSetColor(Color::white);

		HTexture crtTex = ctx->renderer.currentTexture;
		u32 crtTexWidth = ctx->renderer.currentTextureWidth;
		u32 crtTexHeight = ctx->renderer.currentTextureHeight;
		ctx->renderer.cmdSetTexture(texture, textureWidth, textureHeight);
		Image img;
		img.uvRect.set(0, 0, 1, 1);
		ctx->renderer.cmdDrawImage(&img, ctx->widget.rect);

		if (crtTex)
			ctx->renderer.cmdSetTexture(crtTex, crtTexWidth, crtTexHeight);
	}

	return ctx->widget.clicked;
}

}