# HorusUI vs Dear ImGui — what is missing

HorusUI already has more widgets than Dear ImGui core (markdown, 2D/3D plots, flowgraph,
animation editor, sequencer, performance profiler, inspector, hierarchy, docking, overlay
toolbars, custom file dialog, JSON themes, translations, undo history). The gaps are mostly
the "glue" APIs that make ImGui composable.

Status legend: `missing` = not available, `partial` = available under a different name or
with fewer options.

## 1. Item query / last-item state — missing (biggest gap)

Current API: `widgetIsHovered`, `widgetIsPressed`, `widgetIsClicked`, `widgetIsFocused`,
`widgetIsVisible`, `widgetIsChangeEnded`, `widgetGetRect`.

Missing:

- `IsItemActive`, `IsItemActivated`, `IsItemDeactivated`, `IsItemDeactivatedAfterEdit`
- `IsItemEdited`, `IsItemToggledOpen`, `IsItemToggledSelection`
- `IsAnyItemHovered`, `IsAnyItemActive`, `IsAnyItemFocused`
- `IsItemHovered(flags)` with flags such as `HoveredRectOnly`,
  `AllowWhenBlockedByPopup`, `AllowWhenBlockedByActiveItem`, `AllowWhenDisabled`
- `GetItemRectMin`, `GetItemRectMax`, `GetItemRectSize`
- `SetNextItemAllowOverlap`
- `SetItemKeyOwner`

Without these, custom widgets and widget composition are hard to write.

## 2. Style stacks — missing

Current API: `tintPush`/`tintPop` (global tint), `spacingPush`/`spacingPop`,
`paddingPush`/`paddingPop`, `widgetPushStyle`/`widgetPopStyle` (theme style name).

Missing:

- `PushStyleColor`/`PopStyleColor` per element (Text, TextDisabled, Button, FrameBg,
  Border, CheckMark, SliderGrab, ...)
- `PushStyleVar`/`PopStyleVar` (rounding, border size, item spacing, frame padding,
  alpha, indent spacing, ...)
- an editable runtime `ImGuiStyle`-like struct

Right now any per-widget color requires changing the theme or switching the element style.

## 3. Layout / cursor helpers — partial

Current API: `layoutPush`/`layoutPop`, `layoutBegin`/`layoutEnd`, `widgetSetNextWidth`,
`space`, `sameLine`, `line`, `layoutGetSize`, `layoutGetRemaining*`.

Missing:

- `Indent`/`Unindent`
- `PushItemWidth`/`PopItemWidth` (only a next-width setter exists, no stack)
- `PushTextWrapPos`/`PopTextWrapPos`
- `BeginGroup`/`EndGroup`
- `AlignTextToFramePadding`
- `GetCursorPos`, `GetCursorScreenPos`, `SetCursorPos`, `SetCursorScreenPos`,
  `SetCursorX`, `SetCursorY`
- `GetContentRegionAvail` (there is `layoutGetRemaining*`, but not identical semantics)
- `GetTextLineHeight`, `GetFrameHeight`, `GetFrameHeightWithSpacing`

## 4. Input query and shortcut routing — partial

Current API: `inputEventGet`, `inputEventCancel`, `inputWasConsumed`, `mouseGetPosition`.

Missing:

- `IsKeyDown`, `IsKeyPressed`, `IsKeyReleased`, `GetKeyName`
- `IsMouseDown`, `IsMouseClicked`, `IsMouseDoubleClicked`, `IsMouseReleased`,
  `IsMouseDragging`, `IsMouseHoveringRect`
- `GetMouseDragDelta`, `ResetMouseDragDelta`, `GetMouseWheel`
- `Shortcut`, `SetKeyOwner`, `TestKeyOwner`, `GetKeyOwner`, `SetNextItemShortcut`
- `SetNextFrameWantCaptureMouse`, `SetNextFrameWantCaptureKeyboard`

Functionality exists through the raw event, but there is no convenient, routed API.

## 5. Window control — partial

Current API: `windowBegin`/`windowEnd`, `windowSetNextSize`, `windowSetNextFlags`,
`windowSetVisible`, `windowSetFocus`, `windowGetClientRect`, `windowIsMouseOver`.

Missing:

- `SetNextWindowPos`, `SetNextWindowCollapsed`, `SetNextWindowFocus`,
  `SetNextWindowBgAlpha`, `SetNextWindowScroll`
- `SetWindowPos`, `SetWindowSize`, `SetWindowCollapse`, `SetWindowScrollY`
- `GetWindowPos`, `GetWindowSize`, `GetWindowScrollX/Y`
- `IsWindowCollapsed`, `IsWindowAppearing`, `IsWindowFocused`
- `BeginChild`/`EndChild` (scrollView/box exist, but not a classic child window)
- `PushClipRect`/`PopClipRect`
- `GetWindowDrawList`, `GetBackgroundDrawList`, `GetForegroundDrawList`
- `SetWindowFontScale`, `PushFont`/`PopFont`

## 6. Advanced table — partial

Current API: columns, resize, reorder, borders, scroll, row/cell colors, header.

Missing:

- sorting (`TableGetSortSpecs`, `TableSortSpecs`, `NoSort`, `DefaultSort`,
  `PreferSortAscending`)
- column hide/show (`TableSetColumnEnabled`, `NoHide`, `Hideable`)
- freeze rows/columns (`TableSetupScrollFreeze`)
- nested tables, context menu in body
- `TableGetColumnName/Width/Index/Flags`, `TableGetHoveredColumn`
- sizing/padding flags (`NoHostExtendX/Y`, `NoKeepColumnsVisible`, `PadOuterX`,
  `NoPadOuterX`, `NoPadInnerX`, `SizingStretchProp`, ...)

## 7. InputText — partial

Current API: password mode, numeric/hex/custom filters, auto select all, multiline with
syntax highlighting, line numbers, word wrap and current-line highlight.

Missing:

- callback API (`ImGuiInputTextCallbackData`: insert/delete/select, cursor, buffer,
  filter/validate)
- read-only, allow tab, Ctrl+Enter newline, no horizontal scroll, always overwrite
- general charset filters (numeric/hex only today)
- `InputScalar`, `DragScalar*`, `SliderScalar*`, `VSlider`, `SliderAngle`
- `InputTextWithHint` (`defaultText` exists, but is not a real hint)

## 8. Popups / modals — partial

Current API: `popupBegin`/`popupEnd`, `popupClose`, `contextMenuBegin`,
`popupMustClose`, `popupClickedOutside`, `popupPressedEscape`, `messageBox`.
`PopupFlags::Modal` blocks closing by clicking outside or pressing escape, so the popup
can only be closed by the application.

Missing:

- named popup stack: `OpenPopup`, `CloseCurrentPopup`, `IsPopupOpen`
- `BeginPopupContextItem`, `BeginPopupContextWindow`, `BeginPopupContextVoid`
- `SetNextWindow*` for popups

## 9. Generic drag and drop — partial

Current API: typed object drag/drop (`dragDropBegin`, `dragDropGetObject`,
`dragDropWantsTo`, `dragDropAllow`, `dragDropDroppedOnWidget`).

Missing:

- generic payload (`SetDragDropPayload`, `AcceptDragDropPayload`,
  `GetDragDropPayload`, `ImGuiPayload`)
- flags (`SourceNoPreviewTooltip`, `SourceNoDisableHover`, `AcceptBeforeDelivery`,
  `AcceptNoDrawDefaultRect`, `AcceptPeekOnly`, `PayloadAutoExpire`, ...)
- preview tooltip

## 10. Fonts — partial

Current API: `themeFontCreate` from file, `themeFontGet`, `fontGetMetrics`,
`fontGetTextSize`, `fontPrecacheText`.

Missing:

- `PushFont`/`PopFont` (only `labelCustomFont` and `selectableCustomFont` exist)
- glyph ranges builder (`ImFontGlyphRangesBuilder`), `MergeMode`, `GlyphOffset`,
  `GlyphMinAdvanceX`
- `SetWindowFontScale`
- `CalcTextSizeA`, `CalcWordWrapPositionA`

## 11. Layout persistence (ini) — partial

Current API: JSON themes and `dockingStateSaveInMemory`/`dockingStateLoadFromMemory`.

Missing:

- saving/loading window positions and sizes, table column widths, tree/expandable
  state, scroll positions
- `SaveIniSettingsToMemory`, `LoadIniSettingsFromMemory`, `IniFilename`,
  `IniSavingRate`

## 12. Debug and metrics tools — partial

Current API: `showDemo` and the performance profiler.

Missing:

- `ShowMetricsWindow`, `ShowDebugLogWindow`, `ShowIDStackToolWindow`
- `ShowStyleEditor`, `ShowAboutWindow`, `ShowFontSelector`
- `DebugFlashStyleColor`, `DebugStartItemPicker`, `DebugLog`, `DebugTextEncoding`

## 13. Generic multi-select and typing select — missing

Selection exists per widget (list, table, hierarchy), but there is no generic API:

- `BeginMultiSelect`/`EndMultiSelect`, `SetNextItemSelectionUserData`,
  `ImGuiSelectionBasicStorage`, `ImGuiSelectionExternalStorage`
- `BeginTypingSelect`/`TypingSelectNext`

## 14. Logging — missing

- `LogToTTY`, `LogToFile`, `LogToClipboard`, `LogText`, `LogButtons`, `LogFinish`
- `ImGuiTextBuffer` / debug log window

## 15. Small utilities — missing

- `GetID`, `PushOverrideID`, `ImHashStr`
- `ImGuiTextFilter`, `ImGuiStorage`
- `SetAllocatorFunctions`, `MemAlloc`, `MemFree`
- `GetVersion`, `GetTime`, `GetFrameCount`
- text helpers: `TextUnformatted`, `TextColored`, `TextDisabled`, `TextWrapped`,
  `Bullet`, `BulletText`, `SeparatorText`, `LabelText`

## Suggested priority

1. Item query and hover flags — unblocks custom widgets and composition.
2. `PushStyleColor`/`PushStyleVar` — visual consistency without theme switching.
3. Layout/cursor helpers (Indent, PushItemWidth, BeginGroup, clip rects, draw lists).
4. Input query and shortcut routing.
5. Window control (pos/size/collapse/focus/bg alpha, child windows, PushFont).
6. Table sorting and advanced flags.
7. InputText callbacks.
8. Modal and named popups.
9. Generic drag-drop payloads.
10. Ini persistence.

Nice to have: debug tools, generic multi-select, logging, font glyph ranges.
