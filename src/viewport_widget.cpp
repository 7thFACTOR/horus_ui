#include "context.h"
#include "theme.h"
#include "util.h"
#include "renderer.h"
#include <cmath>

namespace hui
{
Rect viewportBegin(const char* id, f32 height)
{
	if (!std::isfinite(height))
		height = 0.0f;

	if (height <= 0)
	{
		height = (ctx->layout.height - (ctx->position.y - ctx->layout.savedPosition.y)) / ctx->scale;

		if (!std::isfinite(height) || height < 0.0f)
			height = 0.0f;
	}

	ctx->setLabelAndId(id);
	addWidget(height, false);
	buttonBehavior(false, ctx->widget.focusable);

	if (ctx->widget.focusable)
		widgetSetFocusable();

	ctx->renderer.pushClipRect(ctx->widget.rect);

	// the returned rect is in window coordinates; draw content using it directly,
	// the pushed clip rect only restricts drawing of content inside the viewport.
	return ctx->widget.rect;
}

void viewportEnd()
{
	ctx->renderer.popClipRect();
}

}