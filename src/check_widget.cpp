#include "context.h"
#include "theme.h"
#include "font.h"
#include "util.h"

namespace hui
{
bool check(const char* label, bool* checkVar, bool* indeterminate)
{
	auto& checkBodyElem = ctx->theme->getElement(WidgetElementId::CheckBody);
	auto& checkMarkElem = ctx->theme->getElement(WidgetElementId::CheckMark);
	auto& checkMarkIndeterminateElem = ctx->theme->getElement(WidgetElementId::CheckMarkIndeterminate);

	ctx->setLabelAndId(label);

	Font* useFont = fontGetCurrent(checkBodyElem.normalState().font);
	auto textSize = useFont ? useFont->computeTextSize(ctx->widgetLabel.c_str()) : FontTextSize();
	auto& padding = widgetGetPadding();
	f32 bulletTextSpacingParam = checkBodyElem.currentStyle->getParameter("bulletTextSpacing", ctx->settings.defaultBulletTextSpacing);
	f32 bulletTextSpacing = bulletTextSpacingParam * ctx->scale;
	f32 markWidth = padding.x * 2.0f + checkBodyElem.normalState().width;
	f32 markHeight = padding.y * 2.0f + checkBodyElem.normalState().height;

	// shrink the bullet to fit the global line height, so it doesn't overflow the row
	if (ctx->settings.lineHeight > 0 && markHeight > ctx->settings.lineHeight)
	{
		f32 ratio = ctx->settings.lineHeight / markHeight;
		markWidth *= ratio;
		markHeight *= ratio;
	}

	f32 markWidthScaled = markWidth * ctx->scale;
	f32 markHeightScaled = markHeight * ctx->scale;

	// height is the same as bullet width, since its square, so we use height
	// customWidth and the height passed to addWidget() are scaled internally, so avoid double scaling here
	if (!ctx->widget.hasNextWidth)
	{
		ctx->widget.customWidth = (markWidthScaled + textSize.width + bulletTextSpacing) / ctx->scale;
		ctx->widget.hasCustomWidth = true;
	}

	addWidget(std::max(textSize.height, markHeightScaled) / ctx->scale);

	buttonBehavior(false, ctx->widget.focusable);
	ctx->widget.changeEnded = false;

	if (ctx->widget.focusable)
		widgetSetFocusable();

	bool isChecked = checkVar != nullptr && *checkVar;
	bool isIndeterminate = indeterminate != nullptr && *indeterminate;

	if (ctx->widget.clicked)
	{
		bool changed = false;

		// clicking an indeterminate check marks it as checked, clicking a
		// checked or unchecked one clears the indeterminate state
		if (isIndeterminate)
		{
			if (checkVar)
			{
				*checkVar = true;
				changed = true;
			}

			if (indeterminate)
			{
				*indeterminate = false;
				changed = true;
			}
		}
		else
		{
			if (checkVar)
			{
				*checkVar = !*checkVar;
				changed = true;
			}

			if (indeterminate && *indeterminate)
			{
				*indeterminate = false;
				changed = true;
			}
		}

		if (changed)
		{
			forceRepaint();
			ctx->widget.changeEnded = true;
		}
	}

	auto checkBodyElemState = &checkBodyElem.normalState();
	auto checkMarkElemState = &checkMarkElem.normalState();
	auto checkMarkIndeterminateElemState = &checkMarkIndeterminateElem.normalState();

	if (ctx->widget.disabled)
	{
		checkBodyElemState = &checkBodyElem.getState(WidgetStateType::Disabled);
		checkMarkElemState = &checkMarkElem.getState(WidgetStateType::Disabled);
		checkMarkIndeterminateElemState = &checkMarkIndeterminateElem.getState(WidgetStateType::Disabled);
	}
	else if (isChecked || isIndeterminate)
	{
		checkBodyElemState = &checkBodyElem.getState(WidgetStateType::Pressed);
		checkMarkElemState = &checkMarkElem.getState(WidgetStateType::Pressed);
		checkMarkIndeterminateElemState = &checkMarkIndeterminateElem.getState(WidgetStateType::Pressed);
	}
	else if (ctx->widget.hovered)
	{
		checkBodyElemState = &checkBodyElem.getState(WidgetStateType::Hovered);
		checkMarkElemState = &checkMarkElem.getState(WidgetStateType::Hovered);
		checkMarkIndeterminateElemState = &checkMarkIndeterminateElem.getState(WidgetStateType::Hovered);
	}

	ctx->renderer.cmdSetColor(checkBodyElemState->color);

	Image* bodyImage = checkBodyElemState->image;

	if (ctx->widget.disabled && !bodyImage)
		bodyImage = checkBodyElem.normalState().image;

	// keep the box vertically centered on the label
	f32 boxY = ctx->widget.rect.y + (ctx->widget.rect.height - markHeightScaled) * 0.5f;

	ctx->renderer.cmdDrawImageBordered(
		bodyImage, checkBodyElemState->border,
		{
			ctx->widget.rect.x,
			boxY,
			markWidthScaled,
			markHeightScaled
		}, ctx->scale);

	if (isChecked || isIndeterminate)
	{
		auto* markElemState = isIndeterminate ? checkMarkIndeterminateElemState : checkMarkElemState;

		if (markElemState->image)
		{
			auto markImage = markElemState->image;
			ctx->renderer.cmdSetColor(markElemState->color);
			ctx->renderer.cmdDrawImageBordered(
				markImage,
				markElemState->border,
				{
					ctx->widget.rect.x + (markWidth - markImage->width) / 2.0f * ctx->scale,
					boxY + (markHeight - markImage->height) / 2.0f * ctx->scale,
					markImage->width * ctx->scale,
					markImage->height * ctx->scale
				}, ctx->scale);
		}
	}

	if (useFont)
	{
		ctx->renderer.cmdSetColor(checkBodyElemState->textColor);
		ctx->renderer.cmdSetFont(useFont);
		f32 textX = ctx->widget.rect.x + markWidthScaled + bulletTextSpacing;
		ctx->renderer.cmdDrawTextInBox(
			ctx->widgetLabel.c_str(),
			Rect(
				textX,
				ctx->widget.rect.y,
				ctx->widget.rect.right() > textX ? ctx->widget.rect.right() - textX : 0.0f,
				ctx->widget.rect.height),
			HAlignType::Left,
			VAlignType::Center, true);
	}

	return ctx->widget.changeEnded;
}

bool checkFlag(const char* label, u32* flags, u32 mask)
{
	if (!flags)
		return check(label, nullptr);

	bool isChecked = (*flags & mask) != 0;

	bool changed = check(label, &isChecked);

	if (changed)
		*flags ^= mask;

	return changed;
}

}