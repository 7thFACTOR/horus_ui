#include <algorithm>
#include <float.h>
#include <cstring>
#include "context.h"
#include "theme.h"
#include "util.h"

namespace hui
{
static const char* vecEditorAxisImages[4] = { "axisBoxXImage", "axisBoxYImage", "axisBoxZImage", "axisBoxWImage" };
static const f32 vecEditorAxisIconHeight = 22;

static Image* vecEditorAxisImage(const char* name)
{
	auto iter = ctx->theme->userElements.find(name);

	if (iter == ctx->theme->userElements.end() || !iter->second)
		return nullptr;

	return iter->second->normalState().image;
}

static bool vecEditorInternal(f64& x, f64& y, f64& z, f64& w, f64 scrollStep, u32 axisCount, VectorEditorFlags flags, u32 precision, const char* indeterminateStr)
{
	WidgetId editorId = ctx->idStack.back();
	auto& editIndeterminate = ctx->vecEditor;

	bool modified = false;
	bool changedEnded[4] = { false, false, false, false };
	bool editorDisabled = ctx->widget.nextDisabled || (ctx->disabledNesting > 0);

	ctx->widget.nextDisabled = false;

	if (editorDisabled)
		widgetPushDisabled(true);

	auto endDrag = [&](bool markChangeEnded)
	{
		if (!editIndeterminate.draggingValue
			|| (editIndeterminate.draggedEditorId != 0 && editIndeterminate.draggedEditorId != editorId))
			return;

		WidgetId draggedId = editIndeterminate.draggedId;
		editIndeterminate.draggingValue = false;
		editIndeterminate.draggedId = 0;
		editIndeterminate.draggedEditorId = 0;
		ctx->widget.pressed = false;
		ctx->settings.services.setAbsoluteMousePosition(editIndeterminate.hiddenCursorPos);
		ctx->settings.services.showMouseCursor();

		if (ctx->widget.captureId == draggedId || ctx->widget.captureId == 0)
		{
			ctx->widget.captureId = 0;
			hui::windowReleaseCapture();
		}

		if (markChangeEnded)
			changedEnded[0] = changedEnded[1] = changedEnded[2] = changedEnded[3] = true;
	};

	char fmt[16];
	snprintf(fmt, sizeof(fmt), "%%.%ug", precision);

	f32 spacing = ctx->sameLine.spacing * ctx->scale;

	f32 consumedX = 0.0f;

	if (ctx->sameLine.enabled)
		consumedX = ctx->sameLine.wasEnabled
			? ctx->position.x - ctx->sameLine.currentPosition.x
			: ctx->sameLine.lastLineWidth + ctx->sameLine.nextSpacing * ctx->scale;

	f32 rowWidthPx = ctx->layout.width - std::max(consumedX, 0.0f);

	f32 iconsWidthPx = 0.0f;
	for (u32 i = 0; i < axisCount; i++)
	{
		Image* axisImage = vecEditorAxisImage(vecEditorAxisImages[i]);

		if (axisImage)
			iconsWidthPx += axisImage->width * ctx->scale;
	}

	// only the gaps between axes use spacing, each axis icon is glued to its edit
	f32 spacingsWidth = ((f32)axisCount - 1.0f) * spacing;

	f32 inputWidthPx = std::max((rowWidthPx - iconsWidthPx - spacingsWidth) / (f32)axisCount, 2.0f);
	f32 inputWidthUnscaled = inputWidthPx / ctx->scale;

	if (editIndeterminate.draggingValue
		&& (!ctx->isActiveLayer()
			|| ctx->event.type == InputEvent::Type::WindowLostFocus
			|| (ctx->event.type == InputEvent::Type::MouseUp
				&& ctx->event.mouse.button == MouseButton::Left)))
	{
		endDrag(true);
	}

	f64* vals[4] = { &x, &y, &z, &w };
	char* strs[4] = { editIndeterminate.strX, editIndeterminate.strY, editIndeterminate.strZ, editIndeterminate.strW };
	const char* inputIds[4] = { "axisEditX", "axisEditY", "axisEditZ", "axisEditW" };

	for (u32 i = 0; i < axisCount; i++)
	{
		if (i > 0)
			hui::sameLine(-ctx->sameLine.spacing, 0);

		const char* imgName = vecEditorAxisImages[i];
		const char* inputId = inputIds[i];
		char* strAxis = strs[i];
		f64* val = vals[i];
		bool* changeEnded = &changedEnded[i];

		bool indeterminateAxis = (i == 0) ? has(flags, VectorEditorFlags::IndeterminateX)
			: (i == 1) ? has(flags, VectorEditorFlags::IndeterminateY)
			: (i == 2) ? has(flags, VectorEditorFlags::IndeterminateZ)
			: has(flags, VectorEditorFlags::IndeterminateW);
		bool editingIndeterminate = (editIndeterminate.editingIndeterminateEditor == editorId) && editIndeterminate.editingIndeterminate[i];

		if (!indeterminateAxis && editingIndeterminate)
		{
			editIndeterminate.editingIndeterminate[i] = false;

			if (editIndeterminate.editingIndeterminateEditor == editorId)
			{
				for (auto& flag : editIndeterminate.editingIndeterminate)
					flag = false;

				editIndeterminate.editingIndeterminateEditor = 0;
			}

			editingIndeterminate = false;
		}

		const char* hint = (indeterminateAxis && !editingIndeterminate) ? (indeterminateStr ? indeterminateStr : "Indeterminate") : nullptr;

		if (indeterminateAxis && !editingIndeterminate)
			strAxis[0] = 0;
		else if (!editingIndeterminate)
			snprintf(strAxis, VectorEditorState::maxStrSize, fmt, *val);

		Image* axisImage = vecEditorAxisImage(imgName);
		bool imageWasSameLine = ctx->sameLine.enabled;
		f32 imageSpacing = ctx->sameLine.nextSpacing * ctx->scale;
		WidgetId imageWidgetId = 0;
		bool imageHovered = false;
		bool imagePressed = false;

		if (axisImage)
		{
			hui::image(axisImage, vecEditorAxisIconHeight, hui::HAlignType::Left,
				hui::VAlignType::Center, hui::ImageFitType::None);
			imageWidgetId = ctx->id;
			imageHovered = hui::widgetIsHovered();
			imagePressed = hui::widgetIsPressed();

			if (editIndeterminate.draggingValue
				&& editIndeterminate.draggedId == imageWidgetId
				&& (editorDisabled || ctx->widget.disabled))
			{
				endDrag(true);
				imageHovered = false;
				imagePressed = false;
			}

			// cancel the spacing applied after the icon, so it is glued to its edit
			if (imageWasSameLine)
				ctx->position.x -= imageSpacing;
		}

		hui::sameLine(-ctx->sameLine.spacing, 0);
		hui::widgetSetNextWidth(inputWidthUnscaled);
		auto tiFlags = has(flags, VectorEditorFlags::AutoSelectAll) ? TextInputFlags::AutoSelectAll : TextInputFlags::None;
		bool axisModified = hui::textInput(inputId, strAxis, VectorEditorState::maxStrSize, tiFlags, hint);

		if (axisModified)
			modified = true;

		// keep the default spacing between axis groups and after the last edit,
		// since the icon is glued to its edit
		ctx->position.x += spacing;

		if (indeterminateAxis && !editingIndeterminate && ctx->widget.focused)
		{
			editIndeterminate.editingIndeterminateEditor = editorId;
			editIndeterminate.editingIndeterminate[i] = true;
			editIndeterminate.indeterminateText[i][0] = 0;
		}

		if (!indeterminateAxis
			&& (imageHovered || (editIndeterminate.draggingValue && editIndeterminate.draggedId == imageWidgetId)))
		{
			hui::mouseCursorSetType(hui::MouseCursorType::SizeWE);

			if (imagePressed && !editIndeterminate.draggingValue)
			{
				editIndeterminate.draggingValue = true;
				editIndeterminate.draggedId = imageWidgetId;
				editIndeterminate.draggedEditorId = editorId;
				editIndeterminate.lastMousePos = ctx->mousePosition;
				editIndeterminate.hiddenCursorPos = ctx->settings.services.getAbsoluteMousePosition();
				ctx->settings.services.hideMouseCursor();
				ctx->widget.pressed = false;
				hui::windowSetCapture();
			}
		}

		if (!indeterminateAxis
			&& editIndeterminate.draggingValue
			&& editIndeterminate.draggedId == imageWidgetId
			&& ctx->isActiveLayer())
		{
			f32 dx = ctx->mousePosition.x - editIndeterminate.lastMousePos.x;
			f64 previousValue = *val;

			if (dx != 0.0f)
				*val += (f64)dx * scrollStep;

			editIndeterminate.lastMousePos = ctx->mousePosition;

			if (ctx->lastHoveredNativeWindow)
			{
				auto wndPos = ctx->settings.services.getWindowPosition(ctx->lastHoveredNativeWindow);
				auto wndSize = ctx->settings.services.getWindowSize(ctx->lastHoveredNativeWindow);
				auto absPos = ctx->settings.services.getAbsoluteMousePosition();
				const f32 margin = 2.0f;

				if (absPos.x <= wndPos.x + margin || absPos.x >= wndPos.x + wndSize.x - margin)
				{
					Point centerScreen(wndPos.x + wndSize.x * 0.5f, absPos.y);
					ctx->settings.services.setAbsoluteMousePosition(centerScreen);
					Point warpDelta = centerScreen - absPos;
					editIndeterminate.lastMousePos += warpDelta;
					ctx->mousePosition += warpDelta;
				}
			}

			if (*val != previousValue)
			{
				snprintf(strAxis, VectorEditorState::maxStrSize, fmt, *val);
				modified = true;
			}
		}

		if (widgetIsChangeEnded())
			*changeEnded = true;

		if (indeterminateAxis && editingIndeterminate)
		{
			if (ctx->widget.focused && ctx->id == ctx->textInput.id && strcmp(strAxis, editIndeterminate.indeterminateText[i]) != 0)
			{
				strncpy(editIndeterminate.indeterminateText[i], strAxis, VectorEditorState::maxStrSize - 1);
				editIndeterminate.indeterminateText[i][VectorEditorState::maxStrSize - 1] = 0;
			}

			if (!ctx->widget.focused)
			{
				editIndeterminate.editingIndeterminate[i] = false;
				editIndeterminate.editingIndeterminateEditor = 0;

				if (editIndeterminate.indeterminateText[i][0] == 0)
					*val = FLT_MAX;
				else
					*val = atof(editIndeterminate.indeterminateText[i]);

				modified = true;
			}
		}
		else if (axisModified && !indeterminateAxis)
		{
			*val = atof(strAxis);
		}
	}

	ctx->widget.changeEnded = changedEnded[0] || changedEnded[1] || changedEnded[2] || changedEnded[3];

	if (editorDisabled)
		widgetPopDisabled();

	return modified;
}

bool vec3Editor(const char* id, f64& x, f64& y, f64& z, f64 scrollStep, VectorEditorFlags flags, u32 precision, const char* indeterminateStr)
{
	idPush(id);
	f64 w = 0;
	bool ret = vecEditorInternal(x, y, z, w, scrollStep, 3, flags, precision, indeterminateStr);
	idPop();

	return ret;
}

bool vec3Editor(const char* id, f32& x, f32& y, f32& z, f32 scrollStep, VectorEditorFlags flags, u32 precision, const char* indeterminateStr)
{
	f64 xx = x, yy = y, zz = z;

	idPush(id);
	f64 w = 0;
	auto ret = vecEditorInternal(xx, yy, zz, w, scrollStep, 3, flags, precision, indeterminateStr);
	idPop();

	x = (f32)xx;
	y = (f32)yy;
	z = (f32)zz;

	return ret;
}

bool vec2Editor(const char* id, f64& x, f64& y, f64 scrollStep, VectorEditorFlags flags, u32 precision, const char* indeterminateStr)
{
	idPush(id);
	f64 z = 0, w = 0;
	bool ret = vecEditorInternal(x, y, z, w, scrollStep, 2, flags, precision, indeterminateStr);
	idPop();

	return ret;
}

bool vec2Editor(const char* id, f32& x, f32& y, f32 scrollStep, VectorEditorFlags flags, u32 precision, const char* indeterminateStr)
{
	f64 xx = x, yy = y;

	idPush(id);
	f64 z = 0, w = 0;
	auto ret = vecEditorInternal(xx, yy, z, w, scrollStep, 2, flags, precision, indeterminateStr);
	idPop();

	x = (f32)xx;
	y = (f32)yy;

	return ret;
}

bool vec4Editor(const char* id, f64& x, f64& y, f64& z, f64& w, f64 scrollStep, VectorEditorFlags flags, u32 precision, const char* indeterminateStr)
{
	idPush(id);
	bool ret = vecEditorInternal(x, y, z, w, scrollStep, 4, flags, precision, indeterminateStr);
	idPop();

	return ret;
}

bool vec4Editor(const char* id, f32& x, f32& y, f32& z, f32& w, f32 scrollStep, VectorEditorFlags flags, u32 precision, const char* indeterminateStr)
{
	f64 xx = x, yy = y, zz = z, ww = w;

	idPush(id);
	auto ret = vecEditorInternal(xx, yy, zz, ww, scrollStep, 4, flags, precision, indeterminateStr);
	idPop();

	x = (f32)xx;
	y = (f32)yy;
	z = (f32)zz;
	w = (f32)ww;

	return ret;
}

}
