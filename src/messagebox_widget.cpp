#include "context.h"
#include "theme.h"
#include "font.h"
#include "util.h"
#include <algorithm>

namespace hui
{
MessageBoxButtons messageBox(
	const char* title,
	const char* message,
	MessageBoxButtons buttons,
	MessageBoxImage img,
	u32 width,
	HImage customImg)
{
	ThemeElement* imageElem = nullptr;
	HImage imageHandle = customImg;

	switch (img)
	{
	case hui::MessageBoxImage::Error:
		imageElem = &ctx->theme->getElement(WidgetElementId::MessageBoxImageError);
		break;
	case hui::MessageBoxImage::Info:
		imageElem = &ctx->theme->getElement(WidgetElementId::MessageBoxImageInfo);
		break;
	case hui::MessageBoxImage::Question:
		imageElem = &ctx->theme->getElement(WidgetElementId::MessageBoxImageQuestion);
		break;
	case hui::MessageBoxImage::Warning:
		imageElem = &ctx->theme->getElement(WidgetElementId::MessageBoxImageWarning);
		break;
	case hui::MessageBoxImage::Custom:
		break;
	default:
		imageElem = nullptr;
		break;
	}

	if (imageElem)
		imageHandle = (HImage)imageElem->normalState().image;

	if (width == 0)
		width = 400;

	hui::popupBegin(title, (f32)width, PopupFlags::FadeBackground | PopupFlags::Centered | PopupFlags::Modal);
	auto fnt = ctx->theme->getFont("title");
	hui::tintPush(Color::cyan);

	if (fnt)
	{
		hui::fontPush(fnt);
		hui::label(title);
		hui::fontPop();
	}
	else
	{
		hui::label(title);
	}

	hui::tintPop();
	hui::line();

	// body and image, a borderless table with two columns keeps the image at the top of the body
	if (tableBegin("##messageBoxBody", 2, 0, TableFlags::Stretch))
	{
		tableColumnSetup(0, 0.8f);
		tableColumnSetup(1, 0.2f);
		tableRowNext();
		markdown("##messageBoxBodyMarkdown", message, MarkdownFlags::Selectable);
		tableCellNext();

		if (imageHandle)
			image(imageHandle, 0, HAlignType::Right, VAlignType::Top);

		tableEnd();
	}

	hui::space(10);

	MessageBoxButtons returnBtns = MessageBoxButtons::None;

	struct MessageBoxButtonDef
	{
		const char* label;
		MessageBoxButtons result;
	};

	MessageBoxButtonDef buttonDefs[6];
	u32 buttonCount = 0;

	if (!!(buttons & MessageBoxButtons::Ok))
		buttonDefs[buttonCount++] = { "OK", MessageBoxButtons::Ok };

	if (!!(buttons & MessageBoxButtons::Yes))
		buttonDefs[buttonCount++] = { "Yes", MessageBoxButtons::Yes };

	if (!!(buttons & MessageBoxButtons::No))
		buttonDefs[buttonCount++] = { "No", MessageBoxButtons::No };

	if (!!(buttons & MessageBoxButtons::Cancel))
		buttonDefs[buttonCount++] = { "Cancel", MessageBoxButtons::Cancel };

	if (!!(buttons & MessageBoxButtons::Retry))
		buttonDefs[buttonCount++] = { "Retry", MessageBoxButtons::Retry };

	if (!!(buttons & MessageBoxButtons::Abort))
		buttonDefs[buttonCount++] = { "Abort", MessageBoxButtons::Abort };

	// all buttons use the same fixed width, based on the widest possible label,
	// so the width does not change with the current button set
	static const char* messageBoxAllLabels[] = { "OK", "Yes", "No", "Cancel", "Retry", "Abort" };

	auto& btnBodyState = ctx->theme->getElement(WidgetElementId::ButtonBody).normalState();
	Font* btnFont = fontGetCurrent(btnBodyState.font);
	f32 buttonWidth = 0.0f;

	for (const char* label : messageBoxAllLabels)
	{
		f32 textWidth = btnFont ? btnFont->computeTextSize(label).width / ctx->scale : 0.0f;
		f32 width = btnBodyState.border * 2.0f + textWidth;

		buttonWidth = std::max(buttonWidth, width);
	}

	for (u32 i = 0; i < buttonCount; i++)
	{
		if (i > 0)
			hui::sameLine();

		widgetSetNextWidth(buttonWidth);

		if (hui::button(buttonDefs[i].label))
			returnBtns |= buttonDefs[i].result;
	}

	if (!!returnBtns)
	{
		popupClose();
	}
	else if (popupMustClose())
	{
		// escape returns the closest cancel-like button available
		if (!!(buttons & MessageBoxButtons::Ok))
			returnBtns = MessageBoxButtons::Ok;
		else if (!!(buttons & MessageBoxButtons::Cancel))
			returnBtns = MessageBoxButtons::Cancel;
		else if (!!(buttons & MessageBoxButtons::No))
			returnBtns = MessageBoxButtons::No;
		else if (!!(buttons & MessageBoxButtons::Abort))
			returnBtns = MessageBoxButtons::Abort;
		else
			returnBtns = MessageBoxButtons::ClosedByEscape;

		popupClose();
	}

	hui::popupEnd();

	return returnBtns;
}

}
