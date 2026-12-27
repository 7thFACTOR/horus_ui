#include <string.h>
#include <algorithm>
#include <string_view>
#include "context.h"
#include "theme.h"
#include "renderer.h"
#include "font.h"
#include <cmath>
#include "util.h"

namespace hui
{
static void multilineInputLoadText(MultilineTextInputState& state, const char* text)
{
	Utf32String fullText;
	Utf32String currentLine;

	ctx->settings.services.utf8To32(text, fullText);
	state.lines.clear();

	for (u32 ch : fullText)
	{
		if (ch == '\n')
		{
			state.lines.push_back(currentLine);
			currentLine.clear();
		}
		else
		{
			currentLine.push_back(ch);
		}
	}

	state.lines.push_back(currentLine);

	if (state.lines.empty())
		state.lines.push_back(Utf32String());

	state.totalTextLength = 0;

	for (const auto& line : state.lines)
		state.totalTextLength += utf8StringByteLength(line);

	if (state.lines.size() > 1)
		state.totalTextLength += state.lines.size() - 1; // newlines

	state.clampCaretAndSelection();
	state.visualLines.clear();
	state.lineVisuals.clear();
	state.caretVisualLineIndex = (size_t)-1;
	state.firstDirtyLine = 0;
	state.forceLayoutUpdate = true;
}

bool textInputMultiline(
	const char* id,
	char* text,
	u32 maxLength,
	u32 visibleLines,
	MultilineTextInputFlags flags,
	const KeywordInfo* keywords,
	u32 keywordCount,
	const RangeHighlight* rangeHighlights,
	u32 rangeHighlightCount)
{
	auto bodyElem = &ctx->theme->getElement(WidgetElementId::MultilineTextInputBody);
	auto& lineNumbersElem = ctx->theme->getElement(WidgetElementId::MultilineTextInputLineNumbers);
	auto& bodyTextCaretElemState = ctx->theme->getElement(WidgetElementId::TextInputCaret).normalState();
	auto& bodyTextSelectionElemState = ctx->theme->getElement(WidgetElementId::TextInputSelection).normalState();
	auto& bodyTextSelectedTextElemState = ctx->theme->getElement(WidgetElementId::TextInputSelectedText).normalState();
	auto& currentLineHighlightElemState = ctx->theme->getElement(WidgetElementId::MultilineTextInputCurrentLineHighlight).normalState();
	auto& padding = widgetGetPadding();
	ctx->id = genId(id);
	WidgetId multilineId = ctx->id;
	auto& state = ctx->textMultilineInput[ctx->id];

	state.visibleLineCount = visibleLines;

	if (!ctx->widget.hasNextWidth)
	{
		ctx->widget.customWidth = ctx->layout.width / ctx->scale;
		ctx->widget.hasCustomWidth = true;
	}

	if (!ctx->widget.hasNextFocusable)
		widgetSetNextFocusable(true);

	// calculate height based on visible line count
	Font* font = fontGetCurrent(bodyElem->normalState().font);
	f32 lineHeight = font ? font->getMetrics().height : 20.0f;
	f32 border = bodyElem->normalState().border;
	f32 totalHeight = visibleLines * lineHeight + (padding.y + border) * 2.0f;

	// totalHeight is already scaled, so keep the row single scaled
	addWidget(totalHeight / ctx->scale, false);
	state.disabled = ctx->widget.disabled;
	buttonBehavior(false, ctx->widget.focusable);

	// report edit end for the widget whose editor was dismissed by clicking outside
	bool changeEnded = state.changeEndedId == ctx->id && state.changeEndedFrame == ctx->frameCount;

	if (state.changeEndedId == ctx->id)
		state.changeEndedId = 0;

	if (ctx->widget.disabled && state.id == ctx->id)
	{
		changeEnded = true;
		state.id = 0;

		if (ctx->activeMultilineInputId == ctx->id)
			ctx->activeMultilineInputId = 0;

		state.editNow = false;
		state.composing = false;
		state.compositionText.clear();

		if (ctx->textInput.id == 0 && ctx->activeMultilineInputId == 0)
			ctx->settings.services.stopTextInput();

		ctx->widget.pressed = false;

		if (ctx->widget.captureId == ctx->id || ctx->widget.captureId == 0)
			windowReleaseCapture();
	}

	// pre-calculate scroll ID for focus checks
	std::string scrollIdName = std::string(id) + ".scroller";
	WidgetId scrollId = genId(scrollIdName.c_str());

	// always keep the scroll ID so wheel scrolling works even before the widget
	// is focused/clicked (otherwise the persisted offset is never read back)
	state.scrollId = scrollId;

	if (ctx->focusChanged
		&& ctx->id != ctx->widget.focusedId
		&& ctx->widget.focusedId != state.scrollId
		&& state.id == ctx->id)
	{
		changeEnded = true;

		// focus moved away from this editor, stop the OS text input
		state.id = 0;

		if (ctx->activeMultilineInputId == ctx->id)
			ctx->activeMultilineInputId = 0;

		state.composing = false;
		state.compositionText.clear();

		if (ctx->textInput.id == 0 && ctx->activeMultilineInputId == 0)
			ctx->settings.services.stopTextInput();
	}

	auto bodyElemState = &bodyElem->normalState();
	bool isEditingThis =
		(ctx->id == state.id || state.id == ctx->widget.focusedId)
		&& (ctx->widget.focused || ctx->widget.focusedId == state.scrollId)
		&& ctx->isActiveLayer()
		&& !ctx->widget.disabled;

	state.themeElement = bodyElem;
	state.font = font;

	if (ctx->widget.disabled)
		bodyElemState = &bodyElem->getState(WidgetStateType::Disabled);
	else if (ctx->widget.focused)
		bodyElemState = &bodyElem->getState(WidgetStateType::Focused);

	auto clipRect = Rect(
		ctx->widget.rect.x + (bodyElemState->border + padding.x) * ctx->scale,
		ctx->widget.rect.y + (bodyElemState->border + padding.y) * ctx->scale,
		ctx->widget.rect.width - (bodyElemState->border + padding.x) * 2.0f * ctx->scale,
		ctx->widget.rect.height - (bodyElemState->border + padding.y) * 2.0f * ctx->scale);

	state.editNow = false;

	// handle Enter key differently don't end editing
	if (ctx->event.type == InputEvent::Type::Key
		&& ctx->event.key.down
		&& ctx->widget.focused
		&& !ctx->widget.disabled)
	{
		if (ctx->event.key.code == KeyCode::Esc)
		{
			state.id = 0;

			if (ctx->activeMultilineInputId == ctx->id)
				ctx->activeMultilineInputId = 0;

			state.editNow = false;
			state.composing = false;
			state.compositionText.clear();
			ctx->settings.services.stopTextInput();
			isEditingThis = false;
			ctx->widget.focusedId = 0;
			changeEnded = true;
			ctx->widget.pressed = false;
		}
	}

	if (ctx->focusChanged && ctx->id == ctx->widget.focusedId)
	{
		state.editNow = true;
		isEditingThis = ctx->isActiveLayer() && !ctx->widget.disabled;
		state.selectAllOnFocus = true;

		if (isEditingThis)
		{
			state.id = ctx->id;
			ctx->activeMultilineInputId = ctx->id;
		}
	}

	if (ctx->widget.pressed && ctx->widget.captureId == ctx->id && ctx->id != state.id)
	{
		state.id = ctx->id;
		ctx->activeMultilineInputId = ctx->id;
		state.editNow = true;
		isEditingThis = true;
		state.selectAllOnFocus = true;
		state.firstMouseDown = true;
	}

	bool flagsChanged = state.flags != flags;

	if (flagsChanged)
	{
		state.flags = flags;
		state.visualLines.clear();
		state.lineVisuals.clear();
		state.caretVisualLineIndex = (size_t)-1;
		state.firstDirtyLine = 0;
		state.forceLayoutUpdate = true;
	}

	if (state.id == ctx->id)
	{
		u32 newMaxTextLength = maxLength > 0 ? maxLength - 1 : 0;

		if (state.maxTextLength != newMaxTextLength)
		{
			state.maxTextLength = newMaxTextLength;

			if (state.truncateToMaxTextLength())
			{
				state.textChanged = true;
				state.undoTypingActive = false;
				state.undoTypingLine = -1;
				state.undoTypingNextColumn = -1;
				state.undoStack.clear();
				state.pushUndoSnapshot();
			}
		}
	}

	size_t currentTextHash = std::hash<std::string_view>{}(text);
	if (currentTextHash != state.lastTextHash || state.lines.empty())
	{
		state.lastTextHash = currentTextHash;
		multilineInputLoadText(state, text);
		state.undoStack.clear();
		state.undoTypingActive = false;
		state.pushUndoSnapshot();
	}

	if (state.editNow)
	{
		state.rect = ctx->widget.rect;
		state.clipRect = clipRect;
		state.selectionActive = false;

		if (state.selectAllOnFocus && has(flags, MultilineTextInputFlags::AutoSelectAll))
		{
			state.selectAll();
		}
		else
		{
			state.selectionActive = false;

			if (ctx->widget.pressed && ctx->widget.captureId == ctx->id)
			{
				state.ensureCaretVisible();
				state.getCharIndexAtPoint(ctx->mousePosition);
				state.mouseDown = true;
				state.mouseDownSelectionStartLine = state.currentLine;
				state.mouseDownSelectionStartColumn = state.caretColumn;
				// reset selection start/end to current cursor position to ensure drag selection starts correctly
				state.selectionStartLine = state.selectionEndLine = state.currentLine;
				state.selectionStartColumn = state.selectionEndColumn = state.caretColumn;
				state.mouseMoved = false;
				state.selectingWithMouse = false;
				state.ensureCaretVisible();
				windowSetCapture();
			}
			else
			{
				state.clampCaretAndSelection();
				state.selectionStartLine = state.selectionEndLine = state.currentLine;
				state.selectionStartColumn = state.selectionEndColumn = state.caretColumn;
				state.mouseDown = false;
				state.mouseMoved = false;
				state.selectingWithMouse = false;
				state.ensureCaretVisible();
			}
		}

		// anchor the OS IME composition/candidate window at the caret position
		i32 caretOffset = (i32)std::clamp(
			state.getCaretScreenPosition().x - ctx->widget.rect.x,
			0.0f,
			ctx->widget.rect.width);

		Rect rc;

		rc.x = ctx->widget.rect.x;
		rc.y = ctx->widget.rect.y;
		rc.width = ctx->widget.rect.width;
		rc.height = ctx->widget.rect.height;
		ctx->settings.services.startTextInput(ctx->lastHoveredNativeWindow, rc, caretOffset);
		bodyElemState = &bodyElem->getState(WidgetStateType::Focused);
		forceRepaint();
		state.editNow = false;
	}

	if (ctx->widget.hovered)
		mouseCursorSetType(MouseCursorType::IBeam);

	if (isEditingThis && state.textChanged)
	{
		// write back to text buffer
		Utf32String fullText;
		
		for (size_t i = 0; i < state.lines.size(); i++)
		{
			fullText.insert(fullText.end(), state.lines[i].begin(), state.lines[i].end());

			if (i < state.lines.size() - 1)
				fullText.push_back('\n');
		}

		size_t fullByteLength = utf8StringByteLength(fullText);

		ctx->settings.services.utf32To8NoAlloc(fullText.data(), (u32)fullText.size(), text, maxLength);

		// keep the editor model in sync with the caller buffer if the value had to be truncated
		if (maxLength > 0 && fullByteLength >= maxLength)
			multilineInputLoadText(state, text);

		state.lastTextHash = std::hash<std::string_view>{}(text);
	}

	// calculate sidebar width based on line count
	f32 sidebarWidth = 0.0f;
	Rect originalClipRect = clipRect;

	if (has(flags, MultilineTextInputFlags::LineNumbers))
	{
		auto digitCount = [](int n) {
			if (n == 0) return 1;
			return (int)(std::floor(std::log10(std::abs(n))) + 1);
		};

		u32 digits = digitCount(state.lines.size());
		Font* lineNumFont = fontGetCurrent(lineNumbersElem.normalState().font);
		f32 charWidth = lineNumFont ? lineNumFont->computeTextSize("0", 1).width : 0.0f;
		
		sidebarWidth = digits * charWidth + 10.0f; //TODO: make padding configurable in theme

		// adjust clip rect to exclude sidebar
		f32 sidebarTextGap = 5.0f * ctx->scale; //TODO: make this configurable in theme
		
		clipRect.x += sidebarWidth + sidebarTextGap;
		clipRect.width -= (sidebarWidth + sidebarTextGap);
	}

	// contextUpdate state rects every frame so ensureCaretVisible works correctly
	if (state.id == ctx->id)
	{
		state.rect = ctx->widget.rect;
		state.clipRect = clipRect;
	}

	state.updateSyntaxHighlighting(rangeHighlights, rangeHighlightCount, keywords, keywordCount);

	auto& breakLineElem = ctx->theme->getElement(WidgetElementId::MultilineTextInputWordWrap);
	f32 markerWidth = breakLineElem.normalState().width * ctx->scale;
	if (markerWidth <= 0) markerWidth = 4.0f * ctx->scale;
	f32 markerGap = 4.0f * ctx->scale; // gap between text and marker, and right edge //TODO: make these configurable in theme
	f32 markerHeight = breakLineElem.normalState().height * ctx->scale;
	if (markerHeight <= 0) { Font* markerFont = fontGetCurrent(bodyElemState->font); markerHeight = (markerFont ? markerFont->getMetrics().height : 20.0f) * 0.2f; }
	f32 overhangBuffer = 4.0f * ctx->scale; // extra buffer to prevent layout oscillation when scrollbar appears/disappears. this accounts for small discrepancies in scrollbar width calculations and ensures we don't keep toggling scrollbar visibility due to minor width changes //TODO: make this configurable in theme
	f32 indicatorMargin = markerGap + markerWidth + overhangBuffer;
	f32 vBarWidth = 0.0f;

	if (state.lastHasScrollbarV && has(flags, MultilineTextInputFlags::WordWrap))
	{
		auto& sbV_check = ctx->theme->getElement(WidgetElementId::ScrollViewScrollBarV).normalState();
		
		vBarWidth = std::ceil(sbV_check.width * ctx->scale);
	}

	f32 effectiveWidth = std::floor(clipRect.width - indicatorMargin - vBarWidth);

	if (state.textChanged || std::abs(state.lastLayoutWidth - effectiveWidth) > 0.5f || state.visualLines.empty() || state.forceLayoutUpdate)
	{
		state.computeVisualLines(font, effectiveWidth, rangeHighlights, rangeHighlightCount, keywords, keywordCount);
		state.lastLayoutWidth = effectiveWidth;
	}

	// calculate content height and VBar need for correct wrapping
	f32 totalContentHeight = state.visualLines.size() * lineHeight;
	f32 scrollAreaV = clipRect.height;
	bool hasVerticalScrollbar = totalContentHeight > scrollAreaV;
	
	state.lastHasScrollbarV = hasVerticalScrollbar;

	// if we need VBar but didn't account for it, or don't need it but did account for it, re-compute
	if (has(flags, MultilineTextInputFlags::WordWrap))
	{
		f32 actualWidth = std::floor(clipRect.width - indicatorMargin - (hasVerticalScrollbar ? vBarWidth : 0.0f));
		
		if (std::abs(state.lastLayoutWidth - actualWidth) > 0.5f)
		{
			state.computeVisualLines(font, actualWidth, rangeHighlights, rangeHighlightCount, keywords, keywordCount);
			state.lastLayoutWidth = actualWidth;
			// height might change after re-wrap
			totalContentHeight = state.visualLines.size() * lineHeight;
		}
	}

	// draw background
	ctx->renderer.cmdSetColor(bodyElemState->color);

	Image* bodyImage = bodyElemState->image;

	if (ctx->widget.disabled && !bodyImage)
	{
		bodyImage = bodyElem->normalState().image;
	}

	if (bodyImage)
		ctx->renderer.cmdDrawImageBordered(bodyImage, bodyElemState->border, ctx->widget.rect, ctx->scale);
	else
		ctx->renderer.cmdDrawFilledRectangle(ctx->widget.rect);

	// used cached maxLineWidth
	f32 maxLineWidth = state.maxLineWidth;
	f32 scrollAreaH = clipRect.width;
	
	hasVerticalScrollbar = false;
	
	bool hasHorizontalScrollbar = false;
	auto& sbV = ctx->theme->getElement(WidgetElementId::ScrollViewScrollBarV).normalState();
	auto& sbH = ctx->theme->getElement(WidgetElementId::ScrollViewScrollBarH).normalState();

	// check if horizontal scrollbar is needed first (simplified logic from ScrollView)
	if (!has(flags, MultilineTextInputFlags::WordWrap) && (maxLineWidth + indicatorMargin) > scrollAreaH)
	{
		hasHorizontalScrollbar = true;
		scrollAreaV -= sbH.height * ctx->scale;
	}

	// check if vertical scrollbar is needed
	if (totalContentHeight > scrollAreaV)
	{
		hasVerticalScrollbar = true;
		scrollAreaH -= sbV.width * ctx->scale;
	}

	// re-check horizontal with reduced width
	if (!hasHorizontalScrollbar && (maxLineWidth + indicatorMargin) > scrollAreaH)
	{
		hasHorizontalScrollbar = true;
		scrollAreaV -= sbH.height * ctx->scale;

		// re-check vertical with reduced height
		if (!hasVerticalScrollbar && totalContentHeight > scrollAreaV)
		{
			hasVerticalScrollbar = true;
		}
	}

	// draw sidebar background
	Rect sidebarRect = originalClipRect;

	if (has(flags, MultilineTextInputFlags::LineNumbers))
	{
		ctx->renderer.pushClipRect(originalClipRect);		
		sidebarRect.width = sidebarWidth;
		
		auto& lnState = lineNumbersElem.normalState();
	
		ctx->renderer.cmdSetColor(lnState.color);

		if (lnState.image)
			ctx->renderer.cmdDrawImageBordered(lnState.image, lnState.border, sidebarRect, ctx->scale);
		else
			ctx->renderer.cmdDrawFilledRectangle(sidebarRect);
	}
	else
	{
		// if no sidebar, push clip rect anyway to match popping later and for safety
		ctx->renderer.pushClipRect(originalClipRect);
	}

	ctx->renderer.cmdSetColor(bodyElemState->textColor);

	if (font)
		ctx->renderer.cmdSetFont(font);

	// gets current scroll state to use for sidebar culling
	auto& scrollStateEarly = ctx->scrollViewState[state.scrollId];
	f32 currentScrollYEarly = scrollStateEarly.scrollOffset.y;
	i32 startLine = (i32)(currentScrollYEarly / lineHeight);
	i32 endLine = startLine + visibleLines + 2;

	// draw line highlights and numbers
	for (i32 i = startLine; i < endLine && i < state.visualLines.size(); i++)
	{
		const auto vl = state.visualLines[i];

		// defensive: skip invalid visual lines
		if (!vl)
			continue;

		if ((size_t)vl->logicalLineIndex >= state.lines.size())
			continue;

		f32 yPos = clipRect.y + i * lineHeight - currentScrollYEarly;

		// use originalClipRect for visibility check because clipRect is indented
		if (yPos + lineHeight < originalClipRect.y || yPos > originalClipRect.bottom())
			continue;

		// current line highlighting
		if (vl->logicalLineIndex == state.currentLine && isEditingThis)
		{
			ctx->renderer.cmdSetColor(currentLineHighlightElemState.color);

			// line number highlight
			if (has(flags, MultilineTextInputFlags::LineNumbers))
			{
				Rect lineNumRect = sidebarRect;
			
				lineNumRect.y = yPos;
				lineNumRect.height = lineHeight;
				ctx->renderer.cmdDrawFilledRectangle(lineNumRect);
			}

			// text highlight
			if (has(flags, MultilineTextInputFlags::HighlightCurrentLine))
			{
				Rect lineTextRect = clipRect;
				
				lineTextRect.y = yPos;
				lineTextRect.height = lineHeight;

				// trim highlight width to avoid drawing under vertical scrollbar
				if (hasVerticalScrollbar)
				{
					lineTextRect.width -= sbV.width * ctx->scale;
				}

				// clip the highlight to the text area (using clipRect)
				ctx->renderer.cmdDrawFilledRectangle(lineTextRect);
			}
		}
	}

	ctx->renderer.popClipRect();

	// set cursor to IBeam only if not hovering over scrollbars
	if (ctx->widget.hovered)
	{
		bool overScrollbar = false;
		auto& sbV = ctx->theme->getElement(WidgetElementId::ScrollViewScrollBarV).normalState();
		auto& sbH = ctx->theme->getElement(WidgetElementId::ScrollViewScrollBarH).normalState();
		f32 scrollAreaV = clipRect.height;
		f32 availableWidth = clipRect.width;
		bool hasHorizontalScrollbar = false;
		bool hasVerticalScrollbar = false;

		if ((maxLineWidth + indicatorMargin) > availableWidth)
		{
			hasHorizontalScrollbar = true;
			scrollAreaV -= sbH.height * ctx->scale;
		}

		if (totalContentHeight > scrollAreaV)
		{
			hasVerticalScrollbar = true;
			availableWidth -= sbV.width * ctx->scale;
		}

		// re-evaluate Horizontal with reduced available width if Vertical is present
		if (!hasHorizontalScrollbar && (maxLineWidth + indicatorMargin) > availableWidth)
		{
			hasHorizontalScrollbar = true;
			scrollAreaV -= sbH.height * ctx->scale;

			// re-evaluate Vertical with reduced height (optional, but consistent)
			if (!hasVerticalScrollbar && totalContentHeight > scrollAreaV)
				hasVerticalScrollbar = true;
		}

		// vertical scrollbar rect (right side of clipRect)
		Rect vRect;

		if (hasVerticalScrollbar)
		{
			// vertical scrollbar rect (right side of clipRect)
			vRect = clipRect;
			vRect.x = vRect.right() - sbV.width * ctx->scale;
			vRect.width = sbV.width * ctx->scale;
		
			// be careful: ScrollView might deduce height if H-scroll is present
			if (hasHorizontalScrollbar)
				vRect.height -= sbH.height * ctx->scale;

			if (vRect.contains(ctx->mousePosition))
				overScrollbar = true;
		}

		Rect hRect;
		
		if (hasHorizontalScrollbar)
		{
			// horizontal scrollbar rect (bottom of clipRect)
			hRect = clipRect;
			hRect.y = hRect.bottom() - sbH.height * ctx->scale;
			hRect.height = sbH.height * ctx->scale;

			if (hasVerticalScrollbar)
				hRect.width -= sbV.width * ctx->scale;

			if (hRect.contains(ctx->mousePosition))
				overScrollbar = true;
		}

		if (state.id == ctx->id)
		{
			state.scrollbarRectV = hasVerticalScrollbar ? vRect : Rect();
			state.scrollbarRectH = hasHorizontalScrollbar ? hRect : Rect();
		}

		if (overScrollbar)
			mouseCursorSetType(MouseCursorType::Arrow);
		else
			mouseCursorSetType(MouseCursorType::IBeam);
	}

	layoutPush();

	// begin ScrollView (it handles layout, scrollbars, and inputs)
	// we must reset position to inside the wrapper because addWidget() moved it to the bottom
	Point wrapperEndPos = ctx->position;
	Rect editorRect = ctx->widget.rect;
	f32 editorWidth = ctx->widget.width;
	f32 editorCustomWidth = ctx->widget.customWidth;
	bool editorDisabled = ctx->widget.disabled;
	bool editorFocusable = ctx->widget.focusable;
	bool editorHasCustomWidth = ctx->widget.hasCustomWidth;
	SameLineState editorSameLine = ctx->sameLine;
	
	ctx->position = { clipRect.x, clipRect.y };

	// keep the editor's own width for the inner ScrollView so its end-of-layout
	// addWidget() reports a rect that stays inside the wrapper (otherwise it would
	// use the full parent width and trigger a horizontal scrollbar on the parent)
	ctx->layout.width = clipRect.width;

	// scale height down because scrollViewBegin scales it up again (double-scaling fix)
	f32 scrollViewHeight = clipRect.height;
	
	if (ctx->settings.scaleScrollViewHeight)
		scrollViewHeight /= ctx->scale;

	// use existing scroll offset to persist scrolling
	Point initialScroll = ctx->scrollViewState[state.scrollId].scrollOffset;

	// sync state scroll offset immediately so subsequent calculations (like getCaretScreenPosition) are correct for this frame
	state.scrollOffsetX = initialScroll.x;
	state.scrollOffsetY = initialScroll.y;

	f32 viewPixelHeight = clipRect.height;

	if (totalContentHeight > viewPixelHeight)
	{
		if (totalContentHeight < initialScroll.y + viewPixelHeight)
		{
			// smart Drift Buffer
			i32 visibleNonEmptyLines = 0;
			size_t caretVisualLineIndex = state.caretVisualLineIndex;

			if (lineHeight > 0)
			{
				// use VISUAL lines for iteration, not logical lines directly,
				// because scroll position is in visual units.
				size_t firstVisualLineIndex = (size_t)(initialScroll.y / lineHeight);

				// limit scan to N lines to avoid O(N) hit on 100k+ line files
				size_t scanLimit = std::min(state.visualLines.size(), firstVisualLineIndex + 20); //TODO: make this configurable in theme or settings

				for (size_t i = firstVisualLineIndex; i < scanLimit; ++i)
				{
					const auto vl = state.visualLines[i];
					
					// defensive: skip invalid visual lines
					if (!vl)
						continue;
					
					if ((size_t)vl->logicalLineIndex >= state.lines.size())
						continue;
					
					const auto& lineText = state.lines[vl->logicalLineIndex];

					// check if this visual segment has meaningful content
					// we need to check the specific substring for this visual line
					bool hasContent = false;

					// optimization: Just check if the segment length > 0 and if it contains non-whitespace
					if (vl->length > 0)
					{
						for (size_t c = 0; c < vl->length; c++)
						{
							u32 ch = lineText[vl->startColumn + c];
							
							if (ch > 32 && ch != 160) //TODO: const for non-breaking space and other whitespace chars?
							{
								hasContent = true;
								break;
							}
						}
					}

					// force content if caret is here
					if (isEditingThis && i == caretVisualLineIndex)
					{
						hasContent = true;
					}

					if (hasContent)
					{
						visibleNonEmptyLines++;
						
						if (visibleNonEmptyLines >= 2)
							break;
					}
				}
			}

			// check if caret is at the top of the visible area (Top 2.5 lines to be safe and generous)
			bool caretAtTop = false;
			Point caretPos = state.getCaretScreenPosition();
			
			if (caretPos.y < clipRect.y + lineHeight * 2.5f)
				caretAtTop = true;

			// freeze ONLY if we have context AND the caret is not at the top edge (user sees context above).
			if (visibleNonEmptyLines >= 2 && !caretAtTop)
			{
				totalContentHeight = initialScroll.y + viewPixelHeight; // freeze
			}
			else
			{
				// "drift Up": Reduce padding to allow scroll to decrease by 1 line/frame
				// until we find content + buffer (2 non-empty lines) OR until caret is not at top.
				f32 paddedHeight = initialScroll.y + viewPixelHeight - lineHeight;
				
				if (paddedHeight > totalContentHeight)
					totalContentHeight = paddedHeight;
			}
		}
	}

	scrollViewBegin(scrollIdName.c_str(), scrollViewHeight, initialScroll, { maxLineWidth + indicatorMargin, totalContentHeight }, ScrollViewFlags::NoBorder | ScrollViewFlags::NoPadding);

	// contextUpdate state clip rect to the inner clip rect (excluding scrollbars)
	// this prevents drawing over scrollbars and ensures clicks on scrollbars aren't handled as text input
	Rect contentClipRect = clipRect;

	// exclude the scrollbar gutters from the content area
	if (hasVerticalScrollbar)
	{
		contentClipRect.width -= sbV.width * ctx->scale;
	}

	if (hasHorizontalScrollbar)
	{
		contentClipRect.height -= sbH.height * ctx->scale;
	}

	if (state.id == ctx->id)
	{
		state.clipRect = contentClipRect;
		state.rect = ctx->widget.rect;
	}

	// keep the widget's own rect as the drawing baseline: the renderer clip rect is already
	// clamped to the visible area by outer scroll views, so intersecting with it would anchor
	// the content to the viewport top instead of scrolling together with the widget
	clipRect = contentClipRect;

	// gets current scroll state to use for culling
	auto& scrollState = ctx->scrollViewState[state.scrollId];
	f32 currentScrollY = scrollState.scrollOffset.y;
	f32 currentScrollX = scrollState.scrollOffset.x;

	ctx->renderer.cmdSetColor(bodyElemState->textColor);

	// draw visible lines
	i32 firstLine = (i32)(currentScrollY / lineHeight);
	i32 lastLine = firstLine + visibleLines + 2; // +buffer

	// draw selection
	if (isEditingThis && state.selectionActive && !state.composing)
	{
		i32 startLine = state.selectionStartLine;
		i32 startCol = state.selectionStartColumn;
		i32 endLine = state.selectionEndLine;
		i32 endCol = state.selectionEndColumn;

		if (startLine > endLine || (startLine == endLine && startCol > endCol))
		{
			std::swap(startLine, endLine);
			std::swap(startCol, endCol);
		}

		for (i32 i = firstLine; i < lastLine && i < (i32)state.visualLines.size(); i++)
		{
			const auto vl = state.visualLines[i];

			// defensive: skip invalid visual lines
			if (!vl)
				continue;

			if ((size_t)vl->logicalLineIndex >= state.lines.size())
				continue;

			f32 yPos = clipRect.y + i * lineHeight - currentScrollY;

			if (yPos + lineHeight < clipRect.y || yPos > clipRect.bottom())
				continue;

			// check if this visual line is within the selection range
			if (vl->logicalLineIndex < startLine || vl->logicalLineIndex > endLine)
				continue;

			i32 selStartOnLine = 0;
			i32 selEndOnLine = vl->length;

			if (vl->logicalLineIndex == startLine)
			{
				// allow the newline marker of an empty start line, the selection
				// starts right at its beginning so it must be highlighted too
				if (startCol > vl->startColumn + vl->length)
					continue; // selection starts after this segment
				
				selStartOnLine = std::max(0, startCol - vl->startColumn);
			}

			if (vl->logicalLineIndex == endLine)
			{
				if (endCol <= vl->startColumn)
					continue; // selection ends before this segment
				
				selEndOnLine = std::min(vl->length, endCol - vl->startColumn);
			}

			auto& logicalLine = state.lines[vl->logicalLineIndex];
			bool isLastSegment = (vl->startColumn + vl->length == (i32)logicalLine.size());
			bool selectingNewline = false;

			if (vl->logicalLineIndex < endLine && isLastSegment)
			{
				// we are selecting past this line, so we are selecting the newline
				selectingNewline = true;
			}
			else if (vl->logicalLineIndex == endLine && (size_t)endCol == logicalLine.size() && isLastSegment)
			{
				// explicitly selecting to end of line
				selectingNewline = false;
			}

			if (selStartOnLine >= selEndOnLine && !selectingNewline)
				continue;

			Utf32String textToStart(logicalLine.begin() + vl->startColumn, logicalLine.begin() + vl->startColumn + selStartOnLine);
			Utf32String selectedText(logicalLine.begin() + vl->startColumn + selStartOnLine, logicalLine.begin() + vl->startColumn + selEndOnLine);
			FontTextSize toStartSize = font ? font->computeTextSize(textToStart.data(), (u32)textToStart.size()) : FontTextSize();
			FontTextSize selectedSize = font ? font->computeTextSize(selectedText.data(), (u32)selectedText.size()) : FontTextSize();
			Rect selRect;

			selRect.x = clipRect.x + toStartSize.width - currentScrollX;
			selRect.y = yPos;
			selRect.width = selectedSize.width;
			selRect.height = lineHeight;

			if (selectingNewline && font)
				selRect.width += font->computeTextSize(" ", 1).width;

			if (selRect.width <= 0.001f && selectingNewline && font)
				selRect.width = font->computeTextSize(" ", 1).width;

			if (selRect.width > 0)
			{
				ctx->renderer.cmdSetColor(bodyTextSelectionElemState.color);
				ctx->renderer.cmdDrawFilledRectangle(selRect);
			}
		}
	}

	// draw caret
	if (isEditingThis && !state.composing
		&& (!ctx->settings.textCaretBlinkEnable || (state.caretBlinkTimer >= 0 && state.caretBlinkTimer <= 1)))
	{
		Point caretPos = state.getCaretScreenPosition();
		const f32 cursorWidth = bodyTextCaretElemState.width;
		const f32 cursorBorder = bodyTextCaretElemState.border;
		Rect cursorRect;
		
		cursorRect.x = caretPos.x;
		cursorRect.y = caretPos.y + cursorBorder;
		cursorRect.width = cursorWidth;
		cursorRect.height = lineHeight - cursorBorder * 2;

		// ensure caret is drawn within clip rect (ScrollView handles clipping too, but we draw explicitly)
		if (cursorRect.y + cursorRect.height > clipRect.y && cursorRect.y < clipRect.bottom())
		{
			ctx->renderer.cmdSetColor(bodyTextCaretElemState.color);
			ctx->renderer.cmdDrawFilledRectangle(cursorRect);
		}
	}

	// draw line numbers
	if (has(flags, MultilineTextInputFlags::LineNumbers))
	{
		ctx->renderer.popClipRect(); // pop inner clip to draw in sidebar

		// ensure we clip line numbers to the widget's vertical bounds to avoid drawing outside
		Rect sidebarClip = originalClipRect;
		
		sidebarClip.x = originalClipRect.x - sidebarWidth; // include sidebar in clip X
		sidebarClip.width += sidebarWidth;
		ctx->renderer.pushClipRect(sidebarClip);

		auto& lnState = lineNumbersElem.normalState();
		
		ctx->renderer.cmdSetColor(lnState.textColor);

		if (lnState.font)
			ctx->renderer.cmdSetFont(lnState.font);

		char numStr[32];
		Rect lnRect;

		for (i32 i = firstLine; i < lastLine && i < (i32)state.visualLines.size(); i++)
		{
			const auto vl = state.visualLines[i];

			// defensive: skip invalid visual lines
			if (!vl)
				continue;

			if ((size_t)vl->logicalLineIndex >= state.lines.size())
				continue;

			f32 yPos = clipRect.y + i * lineHeight - currentScrollY;

			if (yPos + lineHeight < clipRect.y || yPos > clipRect.bottom())
				continue;

			// only draw line number for the first segment of a logical line
			if (vl->startColumn == 0)
			{
				sprintf(numStr, "%d", vl->logicalLineIndex + 1);
				lnRect.x = clipRect.x - sidebarWidth + 5.0f;
				lnRect.y = yPos;
				lnRect.width = sidebarWidth - 10.0f;
				lnRect.height = lineHeight;
				ctx->renderer.cmdDrawTextInBox(
					numStr,
					lnRect,
					HAlignType::Right,
					VAlignType::Bottom, false, true);
			}
		}

		ctx->renderer.popClipRect(); // pop sidebar clip

		if (font)
			ctx->renderer.cmdSetFont(font); // restore font

		ctx->renderer.pushClipRect(clipRect); // restore inner clip
	}

	// draw text
	Rect textRect;

	for (i32 i = firstLine; i < lastLine && i < (i32)state.visualLines.size(); i++)
	{
		const auto vl = state.visualLines[i];

		// defensive: skip invalid visual lines
		if (!vl)
			continue;

		if ((size_t)vl->logicalLineIndex >= state.lines.size())
			continue;

		f32 yPos = clipRect.y + i * lineHeight - currentScrollY;

		// double check visibility
		if (yPos + lineHeight < clipRect.y || yPos > clipRect.bottom())
			continue;

		textRect.x = clipRect.x - currentScrollX;
		textRect.y = yPos;
		textRect.width = clipRect.width;
		textRect.height = lineHeight;

		ctx->renderer.cmdSetColor(bodyElemState->textColor);

		// extract segment text
		auto& logicLine = state.lines[vl->logicalLineIndex];

		if ((size_t)vl->startColumn >= logicLine.size())
			continue; // nothing to draw for this visual segment (defensive)

		size_t safelyEnd = std::min(logicLine.size(), (size_t)(vl->startColumn + vl->length));
		size_t segmentLength = safelyEnd - vl->startColumn;

		// nothing to draw for an empty visual segment, the shared buffer still
		// holds the text of the previous line
		if (segmentLength == 0)
			continue;
		
		// use persistent buffer to avoid per-line allocations
		state.utf8LineBuffer.resize(segmentLength * 4 + 1);
		
		char* lineText = state.utf8LineBuffer.data();
		lineText[0] = 0;
		
		ctx->settings.services.utf32To8NoAlloc(logicLine.data() + vl->startColumn, (u32)segmentLength, lineText, (u32)state.utf8LineBuffer.size());

		if (lineText && lineText[0])
		{
			f32 currentX = textRect.x;
			i32 vsegOffset = 0;

			for (const auto& vseg : vl->segments)
			{
				if (vseg.length <= 0)
					continue;

				char* vsegTextBuf = state.utf8LineBuffer.data();

				// use the persistent buffer for this specific segment to ensure null-termination
				ctx->settings.services.utf32To8NoAlloc(logicLine.data() + vl->startColumn + vsegOffset, (u32)vseg.length, vsegTextBuf, (u32)state.utf8LineBuffer.size());

				ctx->renderer.cmdSetColor(vseg.color);

				Rect segRect = textRect;

				segRect.x = currentX;
				
				ctx->renderer.cmdDrawTextInBox(
					vsegTextBuf,
					segRect,
					HAlignType::Left,
					VAlignType::Bottom, false, true);

				if (font)
					currentX += font->computeTextSize(vsegTextBuf).width;

				vsegOffset += vseg.length;
			}
		}

		// draw continuation symbol if this segment is followed by more content on the same logical line
		if (vl->startColumn + vl->length < (i32)logicLine.size())
		{
			// draw simple filled rect at end of line
			// x position is fixed to the right side of the view area

			Rect contRect;
			// draw it exactly at the right boundary of the measured visual layout (which grows/shrinks cleanly using the scrollbar checks at the start of frame)
			contRect.x = clipRect.x + state.lastLayoutWidth + markerGap;
			contRect.y = yPos + (lineHeight - markerHeight) / 2.0f;
			contRect.width = markerWidth;
			contRect.height = markerHeight;

			ctx->renderer.cmdSetColor(breakLineElem.normalState().color);

			if (breakLineElem.normalState().image)
			{
				ctx->renderer.cmdDrawImage(breakLineElem.normalState().image, contRect);
			}
			else
			{
				ctx->renderer.cmdDrawFilledRectangle(contRect);
			}
		}
	}

	// draw IME composition preview (underlined) at the caret, the caret follows
	// the OS composition cursor offset
	if (isEditingThis && state.composing && !state.compositionText.empty())
	{
		Point caretPos;

		if (state.selectionActive)
		{
			i32 previewLine = state.selectionStartLine;
			i32 previewColumn = state.selectionStartColumn;

			if (state.selectionEndLine < previewLine
				|| (state.selectionEndLine == previewLine && state.selectionEndColumn < previewColumn))
			{
				previewLine = state.selectionEndLine;
				previewColumn = state.selectionEndColumn;
			}

			i32 savedLine = state.currentLine;
			i32 savedColumn = state.caretColumn;
			size_t savedVisualLine = state.caretVisualLineIndex;

			state.currentLine = previewLine;
			state.caretColumn = previewColumn;
			state.caretVisualLineIndex = (size_t)-1;
			caretPos = state.getCaretScreenPosition();
			state.currentLine = savedLine;
			state.caretColumn = savedColumn;
			state.caretVisualLineIndex = savedVisualLine;
		}
		else
		{
			caretPos = state.getCaretScreenPosition();
		}

		i32 compCursor = std::clamp(state.compositionCursorChars, 0, (i32)state.compositionText.size());
		Utf32String compBeforeCursor(state.compositionText.begin(), state.compositionText.begin() + compCursor);

		char compUtf8[1024] = "";
		char compBeforeCursorUtf8[1024] = "";

		ctx->settings.services.utf32To8NoAlloc(state.compositionText.data(), state.compositionText.size(), compUtf8, sizeof(compUtf8));
		ctx->settings.services.utf32To8NoAlloc(compBeforeCursor.data(), compBeforeCursor.size(), compBeforeCursorUtf8, sizeof(compBeforeCursorUtf8));

		Font* compFont = fontGetCurrent(bodyElemState->font);
		FontTextSize compSize = compFont ? compFont->computeTextSize(compUtf8) : FontTextSize();
		FontTextSize compBeforeCursorSize = compFont ? compFont->computeTextSize(compBeforeCursorUtf8) : FontTextSize();

		const f32 cursorWidth = bodyTextCaretElemState.width;
		const f32 cursorBorder = bodyTextCaretElemState.border;

		Rect compRect(
			caretPos.x,
			caretPos.y,
			compSize.width,
			lineHeight);

		ctx->renderer.cmdSetColor(bodyElemState->textColor);
		ctx->renderer.cmdSetTextUnderline(true);
		ctx->renderer.cmdDrawTextInBox(compUtf8, compRect, HAlignType::Left, VAlignType::Top, false, true);
		ctx->renderer.cmdSetTextUnderline(false);

		Rect cursorRect(
			caretPos.x + compBeforeCursorSize.width,
			caretPos.y + cursorBorder,
			cursorWidth,
			lineHeight - cursorBorder * 2);

		if ((!ctx->settings.textCaretBlinkEnable || (state.caretBlinkTimer >= 0 && state.caretBlinkTimer <= 1))
			&& cursorRect.y + cursorRect.height > clipRect.y && cursorRect.y < clipRect.bottom())
		{
			ctx->renderer.cmdSetColor(bodyTextCaretElemState.color);
			ctx->renderer.cmdDrawFilledRectangle(cursorRect);
		}
	}

	// draw selected text on top with selected text color
	if (isEditingThis && state.selectionActive && !state.composing)
	{
		i32 startLine = state.selectionStartLine;
		i32 startCol = state.selectionStartColumn;
		i32 endLine = state.selectionEndLine;
		i32 endCol = state.selectionEndColumn;

		if (startLine > endLine || (startLine == endLine && startCol > endCol))
		{
			std::swap(startLine, endLine);
			std::swap(startCol, endCol);
		}

		ctx->renderer.cmdSetColor(bodyTextSelectedTextElemState.textColor);

		if (font)
			ctx->renderer.cmdSetFont(font);

		for (i32 i = firstLine; i < lastLine && i < (i32)state.visualLines.size(); i++)
		{
			const auto vl = state.visualLines[i];

			if (!vl)
				continue;

			if ((size_t)vl->logicalLineIndex >= state.lines.size())
				continue;

			f32 yPos = clipRect.y + i * lineHeight - currentScrollY;

			if (yPos + lineHeight < clipRect.y || yPos > clipRect.bottom())
				continue;

			if (vl->logicalLineIndex < startLine || vl->logicalLineIndex > endLine)
				continue;

			i32 selStartOnLine = 0;
			i32 selEndOnLine = vl->length;

			if (vl->logicalLineIndex == startLine)
			{
				if (startCol > vl->startColumn + vl->length)
					continue;
				
				selStartOnLine = std::max(0, startCol - vl->startColumn);
			}

			if (vl->logicalLineIndex == endLine)
			{
				if (endCol <= vl->startColumn)
					continue;
				
				selEndOnLine = std::min(vl->length, endCol - vl->startColumn);
			}

			auto& logicalLine = state.lines[vl->logicalLineIndex];
			bool isLastSegment = (vl->startColumn + vl->length == (i32)logicalLine.size());
			bool selectingNewline = false;

			if (vl->logicalLineIndex < endLine && isLastSegment)
			{
				selectingNewline = true;
			}
			else if (vl->logicalLineIndex == endLine && (size_t)endCol == logicalLine.size() && isLastSegment)
			{
				selectingNewline = false;
				
				if (startLine != endLine) selectingNewline = true;
			}

			if (selStartOnLine >= selEndOnLine && !selectingNewline)
				continue;

			Utf32String textToStart(logicalLine.begin() + vl->startColumn, logicalLine.begin() + vl->startColumn + selStartOnLine);
			Utf32String selectedText(logicalLine.begin() + vl->startColumn + selStartOnLine, logicalLine.begin() + vl->startColumn + selEndOnLine);
			FontTextSize toStartSize = font ? font->computeTextSize(textToStart.data(), (u32)textToStart.size()) : FontTextSize();
			FontTextSize selectedSize = font ? font->computeTextSize(selectedText.data(), (u32)selectedText.size()) : FontTextSize();

			f32 selX = clipRect.x + toStartSize.width - currentScrollX;

			// empty selections only draw the highlight above, the stale line buffer
			// must not be reused for them because the utf32 to utf8 conversion
			// leaves the output untouched when there is nothing to convert
			if (!selectedText.empty())
			{
				state.utf8LineBuffer.resize((selectedText.size() + 1) * 4);
				char* selTextUtf8 = state.utf8LineBuffer.data();
				selTextUtf8[0] = 0;
				ctx->settings.services.utf32To8NoAlloc(selectedText.data(), (u32)selectedText.size(), selTextUtf8, (u32)state.utf8LineBuffer.size());

				if (selTextUtf8[0])
				{
					Rect selTextRect;
					selTextRect.x = selX;
					selTextRect.y = yPos;
					selTextRect.width = selectedSize.width;
					selTextRect.height = lineHeight;
					
					ctx->renderer.cmdDrawTextInBox(selTextUtf8, selTextRect, HAlignType::Left, VAlignType::Bottom, false, true);
				}
			}
		}
	}

	// advance layout position so ScrollView knows the content height
	ctx->position.y += totalContentHeight;
	scrollViewEnd();
	ctx->position = wrapperEndPos; // restore layout position
	ctx->sameLine = editorSameLine;
	ctx->widget.rect = editorRect;
	ctx->widget.width = editorWidth;
	ctx->widget.customWidth = editorCustomWidth;
	ctx->widget.disabled = editorDisabled;
	ctx->widget.focusable = editorFocusable;
	ctx->widget.hasCustomWidth = editorHasCustomWidth;
	// scrollViewEnd() leaves ctx->id pointing at the inner scroll view, register
	// the editor widget itself so keyboard focus reaches the multiline input
	ctx->id = multilineId;

	if (ctx->widget.focusable)
		widgetSetFocusable();

	if (ctx->settings.textCaretBlinkSpeed > 0 && ctx->widget.focused)
	{
		state.caretBlinkTimer += ctx->settings.deltaTime * ctx->settings.textCaretBlinkSpeed;

		if (state.caretBlinkTimer > 2.0f)
			state.caretBlinkTimer = 0;
	}

	layoutPop();

	bool changed = state.textChanged;
	
	state.textChanged = false;
	state.firstDirtyLine = -1;
	state.forceLayoutUpdate = false;
	ctx->widget.changeEnded = changeEnded;
	
	return changed;
}

}