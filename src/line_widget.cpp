#include "context.h"
#include "renderer.h"
#include "theme.h"
#include "util.h"

namespace hui
{
void line()
{
	auto& bodyElemState = ctx->theme->getElement(WidgetElementId::LineBody).normalState();

	ctx->setLabelAndId(nullptr);
	f32 lineHeight = bodyElemState.image ? bodyElemState.image->height : 0.0f;
	addWidget(lineHeight, false);
	ctx->renderer.cmdSetColor(bodyElemState.color);

	if (bodyElemState.image)
	{
		ctx->renderer.cmdDrawImageBordered(bodyElemState.image, bodyElemState.border,
			{
				ctx->widget.rect.x,
				ctx->widget.rect.y,
				ctx->widget.rect.width,
				ctx->widget.rect.height }, ctx->scale);
	}
}

void space(f32 customSpacing)
{
	if (ctx->sameLine.enabled)
	{
		f32 spacing = customSpacing > 0 ? customSpacing : ctx->sameLine.spacing;

		ctx->position.x += spacing * ctx->scale;

		return;
	}

	if (!ctx->sameLine.enabled && ctx->sameLine.wasEnabled)
	{
		ctx->position.x = ctx->sameLine.currentPosition.x;
		ctx->position.y = ctx->sameLine.currentPosition.y + ctx->sameLine.maxHeight + ctx->spacing * ctx->scale;
		ctx->sameLine.wasEnabled = false;
		ctx->sameLine.maxHeight = 0;
		ctx->sameLine.lastLineWidth = 0;
	}

	f32 spacing = customSpacing > 0 ? customSpacing : ctx->spacing;
	ctx->position.y += spacing * ctx->scale;
}

void widgetSetNextWidth(f32 width)
{
	ctx->widget.nextWidth = width;
	ctx->widget.hasNextWidth = true;
}

void widgetSetNextHeight(f32 height)
{
	ctx->widget.nextHeight = height;
	ctx->widget.hasNextHeight = true;
}

void sameLine(f32 offsetX, f32 spacing)
{
	f32 actualSpacing = spacing > 0 ? spacing : ctx->sameLine.spacing;
	actualSpacing += offsetX;
	
	ctx->sameLine.nextSpacing = actualSpacing;

	// seed the same-line height with the widget already placed on it, so a taller
	// widget before the same-line group still reserves its full row height
	if (ctx->widget.rect.height > ctx->sameLine.maxHeight)
		ctx->sameLine.maxHeight = ctx->widget.rect.height;

	ctx->sameLine.enabled = true;
}

}