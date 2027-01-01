#pragma execution_character_set("utf-8")
#include "horus.h"
#include "../common/material_icon_atlas.h"

#define _USE_MATH_DEFINES
#include <cmath>
#include <cstring>
#include <cstdio>
#include <cctype>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>
#include <algorithm>
#include <initializer_list>
#include <fstream>
#include <random>
#include <unordered_set>
#include <unordered_map>
#include <utility>

#include <json/json.h>
#include <json/reader.h>
#include <json/writer.h>

// backends
#include "sdl3_input.h"
#include "opengl_graphics.h"
#ifdef _WINDOWS
#include "dx11_graphics.h"
#include "dx12_graphics.h"
#endif
#include "vulkan_graphics.h"
#include "json_theme_loader.h"
#include "json_docking_state.h"
#include "stb_rectpack.h"
#include "freetype_fonts.h"
#include "native_file_dialogs.h"
#include "stdio_fileio.h"
#include "utfcpp.h"
#include "../common/dpi_awareness.h"

// all names loaded from the Material icon atlas, used by the icon browser window
static std::vector<std::string> materialIconNames;

// separate from the asset drag type so tree drags never look like asset drops
static const u32 assetDragDropType = 100;
static const u32 materialDragDropType = 102;
static const u32 levelEditorLayoutVersion = 3;

static const f32 uiScaleSteps[] = { 0.75f, 1.0f, 1.25f, 1.5f, 2.0f };

static const char* appStateFilename = "app_state.json";
static const char* translationFolderPath = "../themes/translations";
static const char* japaneseFontPath = "../themes/fonts/NotoSansJP.ttf";
static const u32 menuFontFaceSize = 15;
static const char* editorThemeNames[] = { "Builtin", "Default", "Roundflat", "Godot", "Win94" };
static const char* editorThemePaths[] = { nullptr, "../themes/default.theme.json", "../themes/roundflat.theme.json", "../themes/godot.theme.json", "../themes/win94.theme.json" };
static constexpr u32 editorThemeCount = 5;

// a dummy object in the edited scene graph, purely for the example
struct SceneObject
{
	u64 id = 0;
	char name[64] = { 0 };
	const char* type = "Entity";
	SceneObject* parent = nullptr;
	std::vector<SceneObject*> children;
	f32 position[3] = { 0, 0, 0 };
	f32 rotation[3] = { 0, 0, 0 };
	f32 scale[3] = { 1, 1, 1 };
	hui::Color color = hui::Color::white;
	bool visible = true;
	bool locked = false;
	bool isStatic = false;
	bool isPrefab = false;
	bool collision = true;
	bool trigger = false;
	bool expanded = true;
	bool transformExpanded = true;
	bool renderingExpanded = true;
	bool physicsExpanded = true;
	i32 meshIndex = 0;
};

// a saved copy of an object and its hierarchy links, used by the undo history
struct SceneObjectSnapshot
{
	SceneObject data;
	u64 id = 0;
	u64 parentId = 0;
	std::vector<u64> childrenIds;
};

// the state of the scene at a point in time, all history entries store whole scenes
struct SceneSnapshot
{
	std::vector<SceneObjectSnapshot> objects;
	std::vector<u64> rootIds;
	u64 selectedObjectId = 0;
	u64 treeSelectionAnchorId = 0;
	std::vector<u64> selectionIds;
	u32 newObjectCounter = 0;
	u64 nextObjectId = 1;
};

// a flattened visible scene tree row, used by the virtualized tree
struct SceneTreeRow
{
	SceneObject* object = nullptr;
	u32 depth = 0;
};

// a dummy log line
struct LogEntry
{
	enum class Level
	{
		Info,
		Warning,
		Error
	};

	Level level = Level::Info;
	std::string text;
	std::vector<std::string> links;
	bool selected = false;
};

// a dummy asset shown in the asset browser
struct AssetItem
{
	std::string name;
	const char* type = "Texture";
	u32 folder = 0;
	hui::HImage thumb = 0;
};

struct ViewportDragItem
{
	SceneObject* object = nullptr;
	f32 startPos[3] = { 0, 0, 0 };
};

enum class SceneTreeDropMode
{
	None,
	Before,
	After,
	Into
};

struct SceneTreeDropTarget
{
	SceneObject* object = nullptr;
	SceneObject* parent = nullptr;
	i32 index = -1;
	SceneTreeDropMode mode = SceneTreeDropMode::None;
};

// all the level editor state, kept in one place instead of file globals
struct LevelEditorState
{
	std::vector<std::unique_ptr<SceneObject>> objects;
	std::vector<SceneObject*> roots;
	SceneObject* selectedObject = nullptr;
	u32 newObjectCounter = 0;
	u64 nextObjectId = 1;
	hui::Point treeScroll = 0;
	std::vector<SceneTreeRow> treeRows;
	hui::Point inspectorScroll = 0;
	char objectSearch[128] = { 0 };

	std::vector<LogEntry> log;
	hui::Point logScroll = 0;
	f32 logRowHeight = 0.0f;
	bool logShowInfo = true;
	bool logShowWarning = true;
	bool logShowError = true;
	bool logAutoScroll = true;
	f32 logTimer = 0;
	u32 logMessageIndex = 0;
	i32 logSelectionAnchor = -1;
	bool logCollapse = false;
	bool logErrorPause = false;
	i32 logEditorIndex = 0;
	char logSearch[128] = { 0 };

	static const u32 folderCount = 13;
	const char* folders[folderCount] =
	{
		"Textures", "Meshes", "Materials", "Audio", "Prefabs",
		"Characters", "Environment", "UI", "Props", "Weapons",
		"Common", "Music", "SFX"
	};
	i32 folderParents[folderCount] = { -1, -1, -1, -1, -1, 0, 0, 0, 1, 1, 2, 3, 3 };
	bool folderExpanded[folderCount] = { true, true, true, true, true };
	std::vector<AssetItem> assets;
	std::vector<bool> assetSelected;
	u32 selectedFolder = 0;
	i32 assetJumpIndex = -1;
	i32 assetJumpFrames = 0;
	i32 assetSelectionAnchor = -1;
	char assetFilter[128] = { 0 };
	hui::Point assetFolderScroll = 0;
	hui::Point assetScroll = 0;
	f32 assetFolderWidth = 170.0f;
	f32 assetFolderResizeStartMouseX = 0.0f;
	f32 assetFolderResizeStartWidth = 0.0f;
	bool assetFolderResizing = false;
	hui::Point assetRectStart = 0;
	hui::Point assetRectEnd = 0;
	bool assetRectSelecting = false;
	bool assetRectAdditive = false;

	f32 uiScale = hui::scaleGet();
	f32 pendingUiScale = 0;
	i32 themeIndex = 1;
	i32 pendingThemeIndex = -1;
	std::string languageCode = "en-us";
	std::string pendingLanguageCode;
	i32 toolIndex = 0;
	bool gridVisible = true;
	bool snapEnabled = true;
	bool playing = false;
	f32 viewZoom = 1.0f;
	hui::Point viewPan = 0;
	bool viewportPanning = false;
	hui::Point viewportPanStartMouse = 0;
	hui::Point viewportPanStartValue = 0;
	hui::Point lastViewportOrigin = 0;
	bool viewportToolSelect = true;
	bool viewportToolMove = false;
	bool viewportToolRotate = false;
	bool viewportToolScale = false;
	hui::Point viewportCreateToolbarPos = { 70, 60 };
	bool viewportDragging = false;
	std::vector<ViewportDragItem> viewportDragItems;
	hui::Point viewportDragStartMouse = 0;
	SceneSnapshot viewportDragSnapshot;
	bool viewportDragSnapshotValid = false;

	bool viewportRectSelecting = false;
	hui::Point viewportRectStart = 0;
	hui::Point viewportRectEnd = 0;
	std::vector<SceneObject*> sceneSelection;

	hui::HierarchyDragState treeDrag;
	std::vector<SceneObject*> treeDragObjects;
	SceneTreeDropTarget treeDropTarget;

	SceneObject* treeSelectionAnchor = nullptr;
	SceneObject* treePendingClickCollapse = nullptr;
	SceneObject* treeRenameObject = nullptr;
	SceneObject* treeRenameOnRelease = nullptr;
	char treeRenameText[64] = { 0 };
	bool treeRenameCancelled = false;
	bool treeRenameJustStarted = false;
	bool treeRenameHadFocus = false;

	bool showSceneTree = true;
	bool showInspector = true;
	bool showAssetBrowser = true;
	bool showIconBrowser = true;
	bool iconBrowserDocked = false;
	bool showGameButtons = true;
	bool gameButtonsDocked = false;
	bool showLog = true;
	bool showViewport = true;
	bool showFlowGraph = true;
	bool flowGraphDocked = false;
	hui::FlowGraphState flowGraphState;
	bool flowGraphInitialized = false;

	char iconFilter[128] = { 0 };
	hui::Point iconBrowserScroll = 0;
	hui::Point gameButtonsScroll = 0;

	bool toolbarSplitPopup = false;
	bool toolbarLinkedPopup = false;
	bool toolbarPopupAddCamera = true;
	i32 toolbarPopupGridSize = 32;
	u32 toolbarPopupSelection = 0;

	bool saveLayoutRequested = false;
	bool loadLayoutRequested = false;
	bool resetLayoutRequested = false;

	hui::HImage iconMenu = 0;
	hui::HImage iconToolbar = 0;
	hui::HImage iconTree = 0;
	hui::HImage iconInspector = 0;
	hui::HImage iconViewport = 0;
	hui::HImage iconAssets = 0;
	hui::HImage iconLog = 0;
	hui::HImage iconNew = 0;
	hui::HImage iconOpen = 0;
	hui::HImage iconSave = 0;
	hui::HImage iconUndo = 0;
	hui::HImage iconRedo = 0;
	hui::HImage iconVisible = 0;
	hui::HImage iconLocked = 0;
	hui::HImage iconObject = 0;
	hui::HImage iconArrowClosed = 0;
	hui::HImage iconArrowOpen = 0;
	hui::HImage iconTarget = 0;
	hui::HImage iconClear = 0;
	hui::HImage iconMaterial = 0;
	hui::HImage iconSelectTool = 0;
	hui::HImage iconMoveTool = 0;
	hui::HImage iconRotateTool = 0;
	hui::HImage iconScaleTool = 0;
	hui::HImage iconGridOn = 0;
	hui::HImage iconGridOff = 0;
	hui::HImage iconSnap = 0;
	hui::HImage iconPlay = 0;
	hui::HImage iconStop = 0;
	hui::HImage iconFit = 0;
	hui::HImage iconDelete = 0;
	hui::HImage iconCamera = 0;
	hui::HImage iconLight = 0;
	f32 iconButtonSize = 48;
	f32 toolbarButtonSpacing = 2;
	f32 toolbarGroupSpacing = 8;
	hui::HImage thumbLena = 0;
	hui::HImage thumbFolder = 0;
	hui::HImage thumbSettings = 0;
	hui::HImage thumbData = 0;
	hui::HImage thumbStacks = 0;
	hui::HImage thumbMaterialDefault = 0;
	hui::HImage thumbMaterialGlass = 0;
	hui::HImage thumbMaterialAsphalt = 0;
	hui::HImage thumbMaterialMetal = 0;
	hui::HImage thumbMaterialCeramic = 0;
	void* materialRef = nullptr;
	bool materialModified = false;
	bool focusAssetBrowser = false;
};

// capture the whole scene so an undo entry can restore it later
static SceneSnapshot captureSceneSnapshot(LevelEditorState& state)
{
	SceneSnapshot snapshot;

	snapshot.objects.reserve(state.objects.size());

	for (auto& objectPtr : state.objects)
	{
		SceneObject* object = objectPtr.get();
		SceneObjectSnapshot objectSnapshot;

		objectSnapshot.data = *object;
		objectSnapshot.id = object->id;
		objectSnapshot.parentId = object->parent ? object->parent->id : 0;

		for (SceneObject* child : object->children)
			objectSnapshot.childrenIds.push_back(child->id);

		objectSnapshot.data.parent = nullptr;
		std::vector<SceneObject*>().swap(objectSnapshot.data.children);
		snapshot.objects.push_back(std::move(objectSnapshot));
	}

	for (SceneObject* root : state.roots)
		snapshot.rootIds.push_back(root->id);

	snapshot.selectedObjectId = state.selectedObject ? state.selectedObject->id : 0;
	snapshot.treeSelectionAnchorId = state.treeSelectionAnchor ? state.treeSelectionAnchor->id : 0;

	for (SceneObject* selected : state.sceneSelection)
		snapshot.selectionIds.push_back(selected->id);

	snapshot.newObjectCounter = state.newObjectCounter;
	snapshot.nextObjectId = state.nextObjectId;

	return snapshot;
}

// clear transient interactions that reference scene objects
static void resetSceneInteractions(LevelEditorState& state)
{
	state.selectedObject = nullptr;
	state.sceneSelection.clear();
	state.treeSelectionAnchor = nullptr;
	state.viewportDragging = false;
	state.viewportDragItems.clear();
	state.viewportDragSnapshot = SceneSnapshot();
	state.viewportDragSnapshotValid = false;
	state.viewportRectSelecting = false;
	state.treeDrag = hui::HierarchyDragState();
	state.treeDragObjects.clear();
	state.treeDropTarget = SceneTreeDropTarget();
	state.treePendingClickCollapse = nullptr;
	state.treeRenameObject = nullptr;
	state.treeRenameOnRelease = nullptr;
	state.treeRenameCancelled = false;
	state.treeRenameJustStarted = false;
	state.treeRenameHadFocus = false;
	state.treeRows.clear();
}

// rebuild the scene from a snapshot and remap the hierarchy and selection links
static void restoreSceneSnapshot(LevelEditorState& state, const SceneSnapshot& snapshot)
{
	resetSceneInteractions(state);

	state.roots.clear();
	state.objects.clear();

	std::unordered_map<u64, SceneObject*> remap;

	remap.reserve(snapshot.objects.size());

	for (const SceneObjectSnapshot& objectSnapshot : snapshot.objects)
	{
		std::unique_ptr<SceneObject> object = std::make_unique<SceneObject>();

		*object = objectSnapshot.data;
		object->id = objectSnapshot.id;
		object->parent = nullptr;
		object->children.clear();
		remap[objectSnapshot.id] = object.get();
		state.objects.push_back(std::move(object));
	}

	for (const SceneObjectSnapshot& objectSnapshot : snapshot.objects)
	{
		SceneObject* object = remap[objectSnapshot.id];
		auto parentIt = remap.find(objectSnapshot.parentId);

		if (parentIt != remap.end())
			object->parent = parentIt->second;

		for (u64 childId : objectSnapshot.childrenIds)
		{
			auto childIt = remap.find(childId);

			if (childIt != remap.end())
				object->children.push_back(childIt->second);
		}
	}

	for (u64 rootId : snapshot.rootIds)
	{
		auto rootIt = remap.find(rootId);

		if (rootIt != remap.end())
			state.roots.push_back(rootIt->second);
	}

	auto selectedIt = remap.find(snapshot.selectedObjectId);

	if (selectedIt != remap.end())
		state.selectedObject = selectedIt->second;

	for (u64 selectedId : snapshot.selectionIds)
	{
		auto selectedObjectIt = remap.find(selectedId);

		if (selectedObjectIt != remap.end())
			state.sceneSelection.push_back(selectedObjectIt->second);
	}

	auto anchorIt = remap.find(snapshot.treeSelectionAnchorId);

	if (anchorIt != remap.end())
		state.treeSelectionAnchor = anchorIt->second;

	state.newObjectCounter = snapshot.newObjectCounter;
	state.nextObjectId = snapshot.nextObjectId;
}

struct SceneHistoryOperation
{
	LevelEditorState* state = nullptr;
	SceneSnapshot before;
	SceneSnapshot after;
};

static void sceneHistoryUndo(void* userData)
{
	SceneHistoryOperation* operation = (SceneHistoryOperation*)userData;

	restoreSceneSnapshot(*operation->state, operation->before);
}

static void sceneHistoryRedo(void* userData)
{
	SceneHistoryOperation* operation = (SceneHistoryOperation*)userData;

	restoreSceneSnapshot(*operation->state, operation->after);
}

static void sceneHistoryDiscard(void* userData)
{
	delete (SceneHistoryOperation*)userData;
}

// push the current scene as the after state of an undoable operation
static void pushSceneHistory(LevelEditorState& state, const char* name, SceneSnapshot&& before)
{
	SceneHistoryOperation* operation = new SceneHistoryOperation();

	operation->state = &state;
	operation->before = std::move(before);
	operation->after = captureSceneSnapshot(state);
	hui::historyPush(name, sceneHistoryUndo, sceneHistoryRedo, operation, sceneHistoryDiscard);
}

static bool isObjectSelected(const LevelEditorState& state, const SceneObject* obj)
{
	if (state.selectedObject == obj)
		return true;

	for (SceneObject* selected : state.sceneSelection)
	{
		if (selected == obj)
			return true;
	}

	return false;
}

static u32 sceneSelectionCount(const LevelEditorState& state)
{
	u32 count = state.selectedObject ? 1 : 0;

	for (SceneObject* selected : state.sceneSelection)
	{
		if (selected != state.selectedObject)
			count++;
	}

	return count;
}

// returns the whole selection, primary object first, without duplicates
static std::vector<SceneObject*> sceneSelectionList(const LevelEditorState& state)
{
	std::vector<SceneObject*> selection;

	auto addObject = [&selection](SceneObject* obj)
	{
		if (obj && std::find(selection.begin(), selection.end(), obj) == selection.end())
			selection.push_back(obj);
	};

	addObject(state.selectedObject);

	for (SceneObject* selected : state.sceneSelection)
		addObject(selected);

	return selection;
}

// store a selection, keeping the primary object separate from the extra selected ones
static void setSceneSelection(LevelEditorState& state, const std::vector<SceneObject*>& selection, SceneObject* primary = nullptr)
{
	std::vector<SceneObject*> uniqueSelection;

	for (SceneObject* obj : selection)
	{
		if (obj && std::find(uniqueSelection.begin(), uniqueSelection.end(), obj) == uniqueSelection.end())
			uniqueSelection.push_back(obj);
	}

	if (!primary || std::find(uniqueSelection.begin(), uniqueSelection.end(), primary) == uniqueSelection.end())
		primary = uniqueSelection.empty() ? nullptr : uniqueSelection.back();

	state.selectedObject = primary;
	state.sceneSelection.clear();

	for (SceneObject* obj : uniqueSelection)
	{
		if (obj != primary)
			state.sceneSelection.push_back(obj);
	}
}

static i32 sceneTreeRowIndex(const LevelEditorState& state, const SceneObject* obj)
{
	for (i32 i = 0; i < (i32)state.treeRows.size(); i++)
	{
		if (state.treeRows[i].object == obj)
			return i;
	}

	return -1;
}

static void selectSceneTreeSingle(LevelEditorState& state, SceneObject* obj)
{
	setSceneSelection(state, { obj }, obj);
	state.treeSelectionAnchor = obj;
}

static void toggleSceneTreeSelection(LevelEditorState& state, SceneObject* obj)
{
	std::vector<SceneObject*> selection = sceneSelectionList(state);
	auto iter = std::find(selection.begin(), selection.end(), obj);

	if (iter != selection.end())
	{
		bool wasPrimary = state.selectedObject == obj;

		selection.erase(iter);
		setSceneSelection(state, selection, wasPrimary ? nullptr : state.selectedObject);
	}
	else
	{
		selection.push_back(obj);
		setSceneSelection(state, selection, obj);
	}

	state.treeSelectionAnchor = obj;
}

static void selectSceneTreeRange(LevelEditorState& state, SceneObject* obj, bool additive)
{
	i32 targetIndex = sceneTreeRowIndex(state, obj);
	SceneObject* anchor = state.treeSelectionAnchor ? state.treeSelectionAnchor : state.selectedObject;
	i32 anchorIndex = sceneTreeRowIndex(state, anchor);

	if (!state.treeSelectionAnchor)
		state.treeSelectionAnchor = anchor;

	if (targetIndex < 0 || anchorIndex < 0)
	{
		// the anchor is not visible anymore, fall back to a normal click
		selectSceneTreeSingle(state, obj);
		return;
	}

	if (anchorIndex > targetIndex)
		std::swap(anchorIndex, targetIndex);

	std::vector<SceneObject*> selection;

	if (additive)
		selection = sceneSelectionList(state);

	for (i32 i = anchorIndex; i <= targetIndex; i++)
	{
		SceneObject* rowObject = state.treeRows[i].object;

		if (std::find(selection.begin(), selection.end(), rowObject) == selection.end())
			selection.push_back(rowObject);
	}

	setSceneSelection(state, selection, obj);
}

void appendLog(LevelEditorState& state, LogEntry::Level level, const std::string& text, std::vector<std::string> links = {});

// undo the last scene operation and log its action name
static void undoSceneOperation(LevelEditorState& state)
{
	const char* actionName = hui::historyGetUndoName();

	if (!actionName[0])
	{
		appendLog(state, LogEntry::Level::Info, "Nothing to undo");
		return;
	}

	std::string action = actionName;

	if (hui::historyUndo())
		appendLog(state, LogEntry::Level::Info, "Undo: " + action);
}

// redo the last undone scene operation and log its action name
static void redoSceneOperation(LevelEditorState& state)
{
	const char* actionName = hui::historyGetRedoName();

	if (!actionName[0])
	{
		appendLog(state, LogEntry::Level::Info, "Nothing to redo");
		return;
	}

	std::string action = actionName;

	if (hui::historyRedo())
		appendLog(state, LogEntry::Level::Info, "Redo: " + action);
}

// true when 'ancestor' is 'obj' or lies above it in the hierarchy
static bool isAncestorOf(SceneObject* ancestor, SceneObject* obj)
{
	for (SceneObject* p = obj; p; p = p->parent)
	{
		if (p == ancestor)
			return true;
	}

	return false;
}

static std::vector<SceneObject*>& sceneChildren(LevelEditorState& state, SceneObject* parent)
{
	return parent ? parent->children : state.roots;
}

static i32 sceneObjectIndex(LevelEditorState& state, SceneObject* obj)
{
	if (!obj)
		return -1;

	std::vector<SceneObject*>& list = sceneChildren(state, obj->parent);
	auto it = std::find(list.begin(), list.end(), obj);

	return it == list.end() ? -1 : (i32)(it - list.begin());
}

static void detachSceneObject(LevelEditorState& state, SceneObject* obj)
{
	if (!obj)
		return;

	if (obj->parent)
	{
		auto& siblings = obj->parent->children;
		siblings.erase(std::remove(siblings.begin(), siblings.end(), obj), siblings.end());
	}
	else
	{
		state.roots.erase(std::remove(state.roots.begin(), state.roots.end(), obj), state.roots.end());
	}

	obj->parent = nullptr;
}

static bool performSceneTreeDrop(LevelEditorState& state)
{
	const SceneTreeDropTarget& target = state.treeDropTarget;

	if (state.treeDragObjects.empty() || target.mode == SceneTreeDropMode::None || !target.object)
		return false;

	// never drop an object into itself or into one of its descendants
	for (SceneObject* obj : state.treeDragObjects)
	{
		if (isAncestorOf(obj, target.object))
			return false;

		if (target.mode != SceneTreeDropMode::Into && isAncestorOf(obj, target.parent))
			return false;
	}

	SceneSnapshot before = captureSceneSnapshot(state);

	for (SceneObject* obj : state.treeDragObjects)
	{
		SceneObject* parent = target.mode == SceneTreeDropMode::Into ? target.object : target.parent;
		i32 index = -1;

		if (target.mode == SceneTreeDropMode::Into)
		{
			index = (i32)parent->children.size();
		}
		else
		{
			index = sceneObjectIndex(state, target.object);

			if (index < 0)
				continue;

			if (target.mode == SceneTreeDropMode::After)
				++index;
		}

		detachSceneObject(state, obj);

		std::vector<SceneObject*>& list = sceneChildren(state, parent);

		if (index < 0 || index > (i32)list.size())
			index = (i32)list.size();

		list.insert(list.begin() + index, obj);
		obj->parent = parent;
	}

	if (target.mode == SceneTreeDropMode::Into)
		target.object->expanded = true;

	const char* where = target.mode == SceneTreeDropMode::Into ? "into" :
		(target.mode == SceneTreeDropMode::Before ? "before" : "after");

	appendLog(state, LogEntry::Level::Info,
		std::string("Moved '") + state.treeDragObjects.front()->name + "' " + where + " '" + target.object->name + "'");

	pushSceneHistory(state, state.treeDragObjects.size() > 1 ? "Reparent Objects" : "Reparent Object", std::move(before));

	return true;
}

// start an in-place rename of the object, drawn by the hierarchy widget instead of the row label
static void beginSceneTreeRename(LevelEditorState& state, SceneObject* obj)
{
	state.treeRenameObject = obj;
	state.treeRenameOnRelease = nullptr;
	snprintf(state.treeRenameText, sizeof(state.treeRenameText), "%s", obj->name);

	state.treeDrag = hui::HierarchyDragState();
	state.treeDragObjects.clear();
	state.treeDropTarget = SceneTreeDropTarget();
	state.treeRenameCancelled = false;
	state.treeRenameJustStarted = true;
	state.treeRenameHadFocus = false;
	hui::forceRepaint();
}

SceneObject* createObject(LevelEditorState& state, const char* name, const char* type, SceneObject* parent)
{
	state.objects.push_back(std::make_unique<SceneObject>());
	SceneObject* obj = state.objects.back().get();

	obj->id = state.nextObjectId++;
	snprintf(obj->name, sizeof(obj->name), "%s", name);
	obj->type = type;

	if (parent)
	{
		obj->parent = parent;
		parent->children.push_back(obj);
	}
	else
	{
		state.roots.push_back(obj);
	}

	return obj;
}

void deleteObject(LevelEditorState& state, SceneObject* obj)
{
	if (!obj)
		return;

	state.viewportDragItems.erase(std::remove_if(state.viewportDragItems.begin(), state.viewportDragItems.end(),
		[obj](const ViewportDragItem& item) { return item.object == obj; }), state.viewportDragItems.end());

	if (state.viewportDragItems.empty())
		state.viewportDragging = false;

	state.treeDragObjects.erase(std::remove(state.treeDragObjects.begin(), state.treeDragObjects.end(), obj),
		state.treeDragObjects.end());

	if (state.treeDrag.draggedRow >= 0 && state.treeDrag.draggedRow < (i32)state.treeRows.size()
		&& state.treeRows[state.treeDrag.draggedRow].object == obj)
	{
		state.treeDrag = hui::HierarchyDragState();
		state.treeDragObjects.clear();
		state.treeDropTarget = SceneTreeDropTarget();
		hui::windowReleaseCapture();
	}

	if (state.treeRenameObject == obj)
		state.treeRenameObject = nullptr;

	if (state.treeSelectionAnchor == obj)
		state.treeSelectionAnchor = nullptr;

	if (state.treePendingClickCollapse == obj)
		state.treePendingClickCollapse = nullptr;

	// keep the children alive, re-parent them to the deleted object's parent
	for (SceneObject* child : obj->children)
	{
		child->parent = obj->parent;

		if (obj->parent)
			obj->parent->children.push_back(child);
		else
			state.roots.push_back(child);
	}

	if (obj->parent)
	{
		auto& siblings = obj->parent->children;
		siblings.erase(std::remove(siblings.begin(), siblings.end(), obj), siblings.end());
	}
	else
	{
		auto& r = state.roots;
		r.erase(std::remove(r.begin(), r.end(), obj), r.end());
	}

	state.objects.erase(std::remove_if(state.objects.begin(), state.objects.end(),
		[obj](const std::unique_ptr<SceneObject>& p) { return p.get() == obj; }), state.objects.end());

	state.sceneSelection.erase(std::remove(state.sceneSelection.begin(), state.sceneSelection.end(), obj), state.sceneSelection.end());

	if (state.selectedObject == obj)
		state.selectedObject = nullptr;
}

void deleteSelection(LevelEditorState& state)
{
	// copy: deleteObject() mutates both selectedObject and sceneSelection
	std::vector<SceneObject*> objects = state.sceneSelection;

	if (state.selectedObject && std::find(objects.begin(), objects.end(), state.selectedObject) == objects.end())
		objects.push_back(state.selectedObject);

	for (SceneObject* obj : objects)
		deleteObject(state, obj);
}

// delete the current selection as a single undoable operation
static void deleteSelectionUndoable(LevelEditorState& state)
{
	u32 selectionCount = sceneSelectionCount(state);

	if (selectionCount == 0)
		return;

	SceneSnapshot before = captureSceneSnapshot(state);

	deleteSelection(state);

	char actionName[64];

	if (selectionCount > 1)
		snprintf(actionName, sizeof(actionName), "Delete %u Objects", selectionCount);
	else
		snprintf(actionName, sizeof(actionName), "Delete Object");

	pushSceneHistory(state, actionName, std::move(before));
}

void buildDummyScene(LevelEditorState& state)
{
	SceneObject* world = createObject(state, "World", "Scene", nullptr);
	world->color = hui::Color::lightGray;

	SceneObject* terrain = createObject(state, "Terrain", "Entity", world);
	terrain->position[0] = -140;
	terrain->position[2] = 70;
	terrain->scale[0] = 3;
	terrain->scale[2] = 3;
	terrain->color = hui::Color::fromU8(90, 120, 80);
	terrain->isStatic = true;

	SceneObject* city = createObject(state, "CityBlock", "Entity", world);
	city->position[0] = 30;
	city->position[2] = -20;
	city->color = hui::Color::fromU8(120, 130, 160);

	SceneObject* bldgA = createObject(state, "Building_A", "Entity", city);
	bldgA->position[0] = 30;
	bldgA->position[2] = -20;
	bldgA->scale[0] = 1.6f;
	bldgA->scale[2] = 1.6f;
	bldgA->color = hui::Color::fromU8(160, 150, 130);

	SceneObject* bldgB = createObject(state, "Building_B", "Entity", city);
	bldgB->position[0] = 90;
	bldgB->position[2] = 5;
	bldgB->color = hui::Color::fromU8(150, 140, 120);
	bldgB->visible = false;

	SceneObject* lamp1 = createObject(state, "StreetLamp_01", "Light", city);
	lamp1->position[0] = 10;
	lamp1->position[2] = 30;
	lamp1->color = hui::Color::yellow;

	SceneObject* lamp2 = createObject(state, "StreetLamp_02", "Light", city);
	lamp2->position[0] = 60;
	lamp2->position[2] = 30;
	lamp2->color = hui::Color::yellow;

	// a prefab instance, it shows a custom text color and a go to prefab icon in the tree
	SceneObject* crate = createObject(state, "Crate (Prefab)", "Prefab", city);
	crate->position[0] = 40;
	crate->position[2] = 5;
	crate->isPrefab = true;
	crate->color = hui::Color::fromU8(180, 200, 120);

	SceneObject* spawn = createObject(state, "PlayerSpawn", "Marker", world);
	spawn->position[0] = -40;
	spawn->position[2] = -60;
	spawn->color = hui::Color::green;

	SceneObject* camera = createObject(state, "MainCamera", "Camera", world);
	camera->position[0] = 0;
	camera->position[2] = -100;
	camera->color = hui::Color::sky;

	SceneObject* sun = createObject(state, "SunLight", "Light", world);
	sun->position[0] = -100;
	sun->position[2] = -80;
	sun->color = hui::Color::orange;

	// stress test the scene tree with a thousand rows spread over random nested
	// folders; the objects stay hidden so the viewport is not flooded
	SceneObject* stressTest = createObject(state, "StressTest", "Group", world);
	stressTest->color = hui::Color::gray;
	stressTest->visible = false;

	const char* stressFolderNames[] = { "Group", "Zone", "Props", "Lights", "Env", "Batch", "Cluster" };
	constexpr u32 stressFolderNameCount = sizeof(stressFolderNames) / sizeof(stressFolderNames[0]);
	constexpr u32 stressFolderLimit = 80;
	constexpr u32 stressFolderDepthLimit = 4;

	std::mt19937 rng(20240607);
	std::vector<SceneTreeRow> stressFolders;
	stressFolders.push_back({ stressTest, 0 });

	u32 stressFolderCounter = 1;
	u32 stressObjectCounter = 0;

	for (u32 i = 0; i < 1000; i++)
	{
		const SceneTreeRow parentRow = stressFolders[rng() % stressFolders.size()];
		bool makeFolder = parentRow.depth < stressFolderDepthLimit
			&& stressFolderCounter < stressFolderLimit
			&& (rng() % 100) < 35;

		char name[64];

		if (makeFolder)
		{
			snprintf(name, sizeof(name), "%s_%03u",
				stressFolderNames[rng() % stressFolderNameCount], stressFolderCounter++);
		}
		else
		{
			snprintf(name, sizeof(name), "SceneObject_%04u", ++stressObjectCounter);
		}

		SceneObject* obj = createObject(state, name, makeFolder ? "Group" : "Entity", parentRow.object);
		obj->position[0] = (f32)(rng() % 2000) * 0.5f - 500.0f;
		obj->position[2] = (f32)(rng() % 2000) * 0.5f - 500.0f;
		obj->color = hui::Color::fromU8(120, 130, 160);
		obj->visible = false;

		if (makeFolder)
			stressFolders.push_back({ obj, parentRow.depth + 1 });
	}

	state.selectedObject = city;
	state.treeSelectionAnchor = city;
}

void appendLog(LevelEditorState& state, LogEntry::Level level, const std::string& text, std::vector<std::string> links)
{
	if (state.log.size() >= 200)
	{
		state.log.erase(state.log.begin());

		if (state.logSelectionAnchor > 0)
			state.logSelectionAnchor--;
		else
			state.logSelectionAnchor = -1;
	}

	LogEntry entry;
	entry.level = level;
	entry.text = text;
	entry.links = links;
	entry.selected = false;
	state.log.push_back(entry);

	if (state.logAutoScroll)
		state.logScroll.y = 1e9f;
}

static void clearLogSelection(LevelEditorState& state)
{
	for (LogEntry& entry : state.log)
		entry.selected = false;

	state.logSelectionAnchor = -1;
}

static void copySelectedLogEntries(const LevelEditorState& state)
{
	std::string text;

	for (const LogEntry& entry : state.log)
	{
		if (!entry.selected)
			continue;

		const char* typeName = "Info";

		if (entry.level == LogEntry::Level::Warning)
			typeName = "Warning";
		else if (entry.level == LogEntry::Level::Error)
			typeName = "Error";

		if (!text.empty())
			text += "\n";

		text += "[";
		text += typeName;
		text += "] ";
		text += entry.text;
	}

	if (!text.empty())
		hui::clipboardSetText(text.c_str());
}

static void selectLogRow(LevelEditorState& state, const std::vector<u32>& visibleIndices, u32 visibleIndex, u32 logIndex, bool ctrl, bool shift)
{
	if (shift && state.logSelectionAnchor >= 0)
	{
		int anchorVisible = -1;

		for (u32 v = 0; v < visibleIndices.size(); v++)
		{
			if ((i32)visibleIndices[v] == state.logSelectionAnchor)
			{
				anchorVisible = (int)v;
				break;
			}
		}

		if (anchorVisible >= 0)
		{
			if (!ctrl)
				clearLogSelection(state);

			int from = (std::min)(anchorVisible, (int)visibleIndex);
			int to = (std::max)(anchorVisible, (int)visibleIndex);

			for (int v = from; v <= to; v++)
			{
				u32 idx = visibleIndices[(u32)v];

				if (idx < state.log.size())
					state.log[idx].selected = true;
			}

			return;
		}
	}

	if (ctrl)
	{
		state.log[logIndex].selected = !state.log[logIndex].selected;
		state.logSelectionAnchor = (i32)logIndex;
		return;
	}

	clearLogSelection(state);
	state.log[logIndex].selected = true;
	state.logSelectionAnchor = (i32)logIndex;
}

void appendNextDummyLog(LevelEditorState& state)
{
	static const char* messages[] = {
		"Streaming level chunk 12",
		"Rebuilding navigation mesh...",
		"Actor 'Building_A' bound to layer Static",
		"Imported texture T_CityWall_D (2048x2048)",
		"Light bake completed in 1.42s",
		"WARNING: Material 'M_Glass' missing UV channel 2",
		"ERROR: Failed to load mesh 'SM_Bridge_LOD2'",
		"Saved scene to /Content/Levels/Blockout.level",
	};
	static const char* linkPool[] = {
		"Blockout.level",
		"main.cpp",
		"Project Settings",
		"Inspector",
		"SunLight",
		"CityBlock",
		"Building_A",
		"SM_Bridge_LOD2",
		"M_Glass",
		"T_CityWall_D",
	};
	static const LogEntry::Level levels[] = {
		LogEntry::Level::Info,
		LogEntry::Level::Info,
		LogEntry::Level::Info,
		LogEntry::Level::Info,
		LogEntry::Level::Info,
		LogEntry::Level::Warning,
		LogEntry::Level::Error,
		LogEntry::Level::Info,
	};

	constexpr u32 count = sizeof(messages) / sizeof(messages[0]);
	constexpr u32 linkPoolCount = sizeof(linkPool) / sizeof(linkPool[0]);
	u32 index = state.logMessageIndex % count;

	// periodic messages get a random set of links too, not just the startup ones
	std::mt19937 rng(state.logMessageIndex * 2654435761u + 1013904223u);
	std::uniform_int_distribution<u32> linkCountDist(0, 2);
	std::uniform_int_distribution<u32> linkDist(0, linkPoolCount - 1);

	std::vector<std::string> links;
	u32 linkCount = linkCountDist(rng);
	links.reserve(linkCount);

	while (links.size() < linkCount)
	{
		const char* candidate = linkPool[linkDist(rng)];
		bool duplicate = false;

		for (const std::string& link : links)
		{
			if (link == candidate)
			{
				duplicate = true;
				break;
			}
		}

		if (!duplicate)
			links.push_back(candidate);
	}

	appendLog(state, levels[index], messages[index], links);
	state.logMessageIndex++;
}

bool containsInsensitive(const std::string& haystack, const char* needle)
{
	if (!needle || !needle[0])
		return true;

	std::string hay = haystack;
	std::string ned = needle;

	std::transform(hay.begin(), hay.end(), hay.begin(), [](unsigned char c) { return (char)std::tolower(c); });
	std::transform(ned.begin(), ned.end(), ned.begin(), [](unsigned char c) { return (char)std::tolower(c); });

	return hay.find(ned) != std::string::npos;
}

// Demo helper: get one of the atlas icons by its lowercase_underscore name.
hui::HImage materialIcon(const char* name)
{
	return hui::themeGetImage(hui::themeGet(), name);
}

static hui::Color themeLabelTextColor()
{
	hui::WidgetElementInfo info;
	hui::themeGetWidgetElementInfo(hui::WidgetElementId::LabelBody, hui::WidgetStateType::Normal, info);
	return info.textColor;
}

static bool themeUsesLightText()
{
	hui::Color c = themeLabelTextColor();
	return (c.r + c.g + c.b) > 1.5f;
}

static bool languageUsesJapaneseFont(const std::string& languageCode)
{
	return languageCode == "jp" || languageCode == "ja" || languageCode == "ja-jp";
}

static void setWidgetElementFont(hui::HTheme theme, hui::WidgetElementId elementId, hui::HFont font)
{
	for (u32 i = 0; i < (u32)hui::WidgetStateType::Count; i++)
	{
		hui::WidgetElementInfo info;
		hui::themeGetWidgetElementInfo(elementId, (hui::WidgetStateType)i, info);
		info.font = font;
		hui::themeSetWidgetElement(theme, elementId, (hui::WidgetStateType)i, info);
	}
}

// japanese glyphs are not covered by the Latin theme fonts, so the menu uses a free
// (SIL OFL) Noto Sans JP face when a japanese translation is active
static void applyMenuLanguageFont(LevelEditorState& state, hui::HTheme theme)
{
	hui::HFont menuFont = hui::themeFontGetFromTheme(theme, "menu");

	// the builtin theme has no dedicated menu font, its menu elements use the normal one
	if (!menuFont)
		menuFont = hui::themeFontGetFromTheme(theme, "normal");

	if (languageUsesJapaneseFont(state.languageCode))
	{
		hui::HFont japaneseFont = hui::themeFontCreate(theme, "menu-jp", japaneseFontPath, menuFontFaceSize);

		if (japaneseFont)
			menuFont = japaneseFont;
	}

	if (!menuFont)
		return;

	setWidgetElementFont(theme, hui::WidgetElementId::MenuBarItem, menuFont);
	setWidgetElementFont(theme, hui::WidgetElementId::MenuItemBody, menuFont);
	setWidgetElementFont(theme, hui::WidgetElementId::MenuItemShortcut, menuFont);
	hui::translationPrecacheLabels(menuFont);
}

static bool applyLanguage(LevelEditorState& state, hui::HTheme theme, const char* languageCode)
{
	if (!hui::translationSetLanguage(languageCode))
		return false;

	state.languageCode = hui::translationGetLanguageCode();
	applyMenuLanguageFont(state, theme);

	return true;
}

// the filter edit keeps 45% of the row, the label gets the rest and ellipsizes
static void labelAndFilter(const char* label, const hui::Color& color, const char* inputId, char* text, u32 maxLength, const char* hint)
{
	f32 layoutWidth = (std::max)(hui::layoutGetSize().x, 1.0f);
	f32 spacing = hui::sameLineSpacingGet() * hui::scaleGet();
	f32 labelFraction = (layoutWidth * 0.55f - spacing) / layoutWidth;
	labelFraction = (std::max)(labelFraction, 0.01f);

	hui::widgetSetNextWidth(labelFraction);
	hui::labelCustomColor(label, color);
	hui::sameLine();
	hui::widgetSetNextWidth(0.45f);
	hui::textInput(inputId, text, maxLength, hui::TextInputFlags::None, hint);
}

void loadThemeImages(LevelEditorState& state)
{
	auto theme = hui::themeGet();

	state.iconMenu = materialIcon("menu");
	state.iconToolbar = materialIcon("build");
	state.iconTree = materialIcon("account_tree");
	state.iconInspector = materialIcon("settings");
	state.iconViewport = materialIcon("crop_free");
	state.iconAssets = materialIcon("folder_open");
	state.iconLog = materialIcon("article");
	state.iconNew = materialIcon("add");
	state.iconOpen = materialIcon("folder_open");
	state.iconSave = materialIcon("save");
	state.iconUndo = materialIcon("undo");
	state.iconRedo = materialIcon("redo");

	// hierarchy icons
	state.iconVisible = materialIcon("visibility_off");
	state.iconLocked = materialIcon("lock");
	state.iconObject = hui::loadThemeImage(theme, "../themes/default/cube_3d.png");
	state.iconArrowClosed = materialIcon("chevron_right");
	state.iconArrowOpen = materialIcon("expand_more");
	state.iconTarget = materialIcon("my_location");
	state.iconClear = materialIcon("close");
	state.iconMaterial = materialIcon("palette");

	// viewport overlay toolbar icons
	state.iconSelectTool = materialIcon("near_me");
	state.iconMoveTool = materialIcon("open_with");
	state.iconRotateTool = materialIcon("rotate_right");
	state.iconScaleTool = materialIcon("zoom_out_map");
	state.iconGridOn = materialIcon("grid_on");
	state.iconGridOff = materialIcon("grid_off");
	state.iconSnap = materialIcon("grid_4x4");
	state.iconPlay = materialIcon("play_arrow");
	state.iconStop = materialIcon("stop");
	state.iconFit = materialIcon("fit_screen");
	state.iconDelete = materialIcon("delete");
	state.iconCamera = materialIcon("videocam");
	state.iconLight = materialIcon("light_mode");

	state.thumbLena = hui::loadThemeImage(theme, "../themes/default/lena.png");
	state.thumbFolder = materialIcon("folder_open");
	state.thumbSettings = materialIcon("settings");
	state.thumbData = materialIcon("fact_check");
	state.thumbStacks = materialIcon("layers");

	// material preview spheres
	state.thumbMaterialDefault = hui::loadThemeImage(theme, "../themes/default/mat_default.png");
	state.thumbMaterialGlass = hui::loadThemeImage(theme, "../themes/default/mat_glass.png");
	state.thumbMaterialAsphalt = hui::loadThemeImage(theme, "../themes/default/mat_asphalt.png");
	state.thumbMaterialMetal = hui::loadThemeImage(theme, "../themes/default/mat_metal.png");
	state.thumbMaterialCeramic = hui::loadThemeImage(theme, "../themes/default/mat_ceramic.png");
}

// add the ornate game button style at runtime, so it also exists in the
// builtin theme which has no JSON file to describe it
void setupGameButtonStyle()
{
	auto theme = hui::themeGet();

	if (!theme)
		return;

	const char* imagePath = "../themes/common/game_btn.png";
	auto image = hui::themeGetImage(theme, imagePath);

	if (!image)
		image = hui::loadThemeImage(theme, imagePath);

	if (!image)
		return;

	auto fontLarge = hui::themeFontGetFromTheme(theme, "large");
	auto fontLargeBold = hui::themeFontGetFromTheme(theme, "large-bold");

	if (!fontLarge)
		fontLarge = hui::themeFontGetFromTheme(theme, "normal");

	if (!fontLargeBold)
		fontLargeBold = fontLarge;

	auto makeInfo = [&](const hui::Color& color, const hui::Color& textColor, hui::HFont font)
	{
		hui::WidgetElementInfo info;
		info.image = image;
		info.border = 18;
		info.width = 0;
		info.height = 64;
		info.color = color;
		info.textColor = textColor;
		info.font = font;
		info.textShadow.enabled = true;
		info.textShadow.color = hui::Color::black;
		info.textShadow.offsetX = 2.0f;
		info.textShadow.offsetY = 2.0f;
		return info;
	};

	hui::themeSetWidgetElement(theme, hui::WidgetElementId::ButtonBody, hui::WidgetStateType::Normal,
		makeInfo(hui::Color::white, hui::Color::fromU8(255, 245, 200), fontLargeBold), "game");
	hui::themeSetWidgetElement(theme, hui::WidgetElementId::ButtonBody, hui::WidgetStateType::Hovered,
		makeInfo(hui::Color::fromU8(120, 180, 255), hui::Color::white, fontLargeBold), "game");
	hui::themeSetWidgetElement(theme, hui::WidgetElementId::ButtonBody, hui::WidgetStateType::Pressed,
		makeInfo(hui::Color::fromU8(190, 180, 160), hui::Color::fromU8(255, 235, 180), fontLargeBold), "game");
	hui::themeSetWidgetElement(theme, hui::WidgetElementId::ButtonBody, hui::WidgetStateType::Focused,
		makeInfo(hui::Color::fromU8(255, 245, 210), hui::Color::white, fontLargeBold), "game");
	hui::themeSetWidgetElement(theme, hui::WidgetElementId::ButtonBody, hui::WidgetStateType::Disabled,
		makeInfo(hui::Color::fromU8(110, 110, 110), hui::Color::fromU8(180, 180, 180), fontLargeBold), "game");
}

void buildDummyAssets(LevelEditorState& state)
{
	auto add = [&state](const char* name, const char* type, u32 folder, hui::HImage thumb)
	{
		AssetItem item;
		item.name = name;
		item.type = type;
		item.folder = folder;
		item.thumb = thumb;
		state.assets.push_back(item);
	};

	add("T_CityWall_D.png", "Texture", 6, state.thumbLena);
	add("T_Road_Albedo.png", "Texture", 6, state.thumbLena);
	add("T_Grass_D.png", "Texture", 6, state.thumbLena);
	add("T_Sky_HDRI.exr", "Texture", 6, state.thumbData);
	add("T_Metal_Rough.png", "Texture", 0, state.thumbLena);
	add("SM_Building_A.fbx", "Mesh", 8, state.thumbStacks);
	add("SM_Building_B.fbx", "Mesh", 8, state.thumbStacks);
	add("SM_StreetLamp.fbx", "Mesh", 8, state.thumbStacks);
	add("SM_Bridge_LOD2.fbx", "Mesh", 1, state.thumbStacks);
	add("M_Default.mat", "Material", 2, state.thumbMaterialDefault);
	add("M_Glass.mat", "Material", 2, state.thumbMaterialGlass);
	add("M_Asphalt.mat", "Material", 2, state.thumbMaterialAsphalt);
	add("M_Metal.mat", "Material", 2, state.thumbMaterialMetal);
	add("M_Ceramic.mat", "Material", 2, state.thumbMaterialCeramic);
	add("S_Ambient_01.wav", "Audio", 3, state.thumbData);
	add("S_Footstep.wav", "Audio", 12, state.thumbData);
	add("P_StreetLamp.prefab", "Prefab", 4, state.thumbFolder);
	add("P_Building.prefab", "Prefab", 4, state.thumbFolder);

	state.assetSelected.assign(state.assets.size(), false);
	state.assetSelectionAnchor = -1;
}

void refreshAssetThumbnails(LevelEditorState& state)
{
	for (auto& asset : state.assets)
	{
		if (strcmp(asset.type, "Texture") == 0)
			asset.thumb = strcmp(asset.name.c_str(), "T_Sky_HDRI.exr") == 0 ? state.thumbData : state.thumbLena;
		else if (strcmp(asset.type, "Mesh") == 0)
			asset.thumb = state.thumbStacks;
		else if (strcmp(asset.type, "Material") == 0)
		{
			if (strcmp(asset.name.c_str(), "M_Default.mat") == 0)
				asset.thumb = state.thumbMaterialDefault;
			else if (strcmp(asset.name.c_str(), "M_Glass.mat") == 0)
				asset.thumb = state.thumbMaterialGlass;
			else if (strcmp(asset.name.c_str(), "M_Asphalt.mat") == 0)
				asset.thumb = state.thumbMaterialAsphalt;
			else if (strcmp(asset.name.c_str(), "M_Metal.mat") == 0)
				asset.thumb = state.thumbMaterialMetal;
			else if (strcmp(asset.name.c_str(), "M_Ceramic.mat") == 0)
				asset.thumb = state.thumbMaterialCeramic;
			else
				asset.thumb = state.thumbSettings;
		}
		else if (strcmp(asset.type, "Audio") == 0)
			asset.thumb = state.thumbData;
		else if (strcmp(asset.type, "Prefab") == 0)
			asset.thumb = state.thumbFolder;
	}
}

void drawMainMenu(LevelEditorState& state, bool& exitNow)
{
	// keep the view toggles in sync with the windows, they can also be closed from
	// the tab bar (middle click) or by a layout load/reset
	state.showViewport = hui::windowIsVisible("viewport");
	state.showFlowGraph = hui::windowIsVisible("flowgraph");
	state.showSceneTree = hui::windowIsVisible("scene_tree");
	state.showInspector = hui::windowIsVisible("inspector");
	state.showAssetBrowser = hui::windowIsVisible("asset_browser");
	state.showIconBrowser = hui::windowIsVisible("icon_browser");
	state.showGameButtons = hui::windowIsVisible("game_buttons");
	state.showLog = hui::windowIsVisible("log");

	hui::Point menuBarPos = hui::widgetGetPosition();

	if (!hui::menuBarBegin())
		return;

	if (hui::menuBegin(hui::tr("menu.file")))
	{
		if (hui::menuItem(hui::tr("menu.file.new_scene"), "Ctrl+N"))
			appendLog(state, LogEntry::Level::Info, "New scene created");

		if (hui::menuItem(hui::tr("menu.file.open_scene"), "Ctrl+O"))
			appendLog(state, LogEntry::Level::Info, "Open scene requested");

		if (hui::menuItem(hui::tr("menu.file.save"), "Ctrl+S"))
			appendLog(state, LogEntry::Level::Info, "Scene saved");

		if (hui::menuItem(hui::tr("menu.file.save_as"), "Ctrl+Shift+S"))
			appendLog(state, LogEntry::Level::Info, "Save scene as requested");

		hui::menuSeparator();

		if (hui::menuItem(hui::tr("menu.file.exit"), "Alt+F4"))
			exitNow = true;

		hui::menuEnd();
	}

	if (hui::menuBegin(hui::tr("menu.edit")))
	{
		hui::widgetPushDisabled(!hui::historyCanUndo());
		if (hui::menuItem(hui::tr("menu.edit.undo"), "Ctrl+Z"))
			undoSceneOperation(state);
		hui::widgetPopDisabled();

		hui::widgetPushDisabled(!hui::historyCanRedo());
		if (hui::menuItem(hui::tr("menu.edit.redo"), "Ctrl+Y"))
			redoSceneOperation(state);
		hui::widgetPopDisabled();

		hui::menuSeparator();

		hui::menuItem(hui::tr("menu.edit.cut"), "Ctrl+X");
		hui::menuItem(hui::tr("menu.edit.copy"), "Ctrl+C");
		hui::menuItem(hui::tr("menu.edit.paste"), "Ctrl+V");

		hui::menuSeparator();

		if (hui::menuItem(hui::tr("menu.edit.delete"), "Del"))
			deleteSelectionUndoable(state);

		hui::menuEnd();
	}

	if (hui::menuBegin(hui::tr("menu.view")))
	{
		auto toggle = [](bool& value, const char* windowId)
		{
			value = !value;
			hui::windowSetVisible(windowId, value);
		};

		if (hui::menuItem(hui::tr("menu.view.viewport"), "", 0, state.showViewport ? hui::SelectableFlags::Checked : hui::SelectableFlags::Normal))
			toggle(state.showViewport, "viewport");

		if (hui::menuItem(hui::tr("menu.view.flowgraph"), "", 0, state.showFlowGraph ? hui::SelectableFlags::Checked : hui::SelectableFlags::Normal))
			toggle(state.showFlowGraph, "flowgraph");

		if (hui::menuItem(hui::tr("menu.view.scene_tree"), "", 0, state.showSceneTree ? hui::SelectableFlags::Checked : hui::SelectableFlags::Normal))
			toggle(state.showSceneTree, "scene_tree");

		if (hui::menuItem(hui::tr("menu.view.object_inspector"), "", 0, state.showInspector ? hui::SelectableFlags::Checked : hui::SelectableFlags::Normal))
			toggle(state.showInspector, "inspector");

		if (hui::menuItem(hui::tr("menu.view.asset_browser"), "", 0, state.showAssetBrowser ? hui::SelectableFlags::Checked : hui::SelectableFlags::Normal))
			toggle(state.showAssetBrowser, "asset_browser");

		if (hui::menuItem(hui::tr("menu.view.icon_browser"), "", 0, state.showIconBrowser ? hui::SelectableFlags::Checked : hui::SelectableFlags::Normal))
			toggle(state.showIconBrowser, "icon_browser");

		if (hui::menuItem(hui::tr("menu.view.game_buttons"), "", 0, state.showGameButtons ? hui::SelectableFlags::Checked : hui::SelectableFlags::Normal))
			toggle(state.showGameButtons, "game_buttons");

		if (hui::menuItem(hui::tr("menu.view.log"), "", 0, state.showLog ? hui::SelectableFlags::Checked : hui::SelectableFlags::Normal))
			toggle(state.showLog, "log");

		// the native windows docking style needs window positioning and global cursor coordinates
		bool dockSlotsAvailable = hui::contextGetSettings().platformDesktopCoordinates;
		bool dockSlotsEnabled = hui::contextGetSettings().dockingStyle == hui::DockingGuidesStyle::InsideNativeWindows;

		if (dockSlotsAvailable)
		{
			auto dockSlotsFlags = dockSlotsEnabled
				? hui::SelectableFlags::Checkable | hui::SelectableFlags::Checked
				: hui::SelectableFlags::Checkable;

			if (hui::menuItem(hui::tr("menu.view.docking_slots"), "", 0, dockSlotsFlags))
			{
				hui::contextGetSettings().dockingStyle = dockSlotsEnabled
					? hui::DockingGuidesStyle::NativeWindows
					: hui::DockingGuidesStyle::InsideNativeWindows;
				appendLog(state, LogEntry::Level::Info, dockSlotsEnabled ? "Docking slots disabled" : "Docking slots enabled");
				hui::forceRepaint();
			}
		}

		bool throttleEnabled = hui::contextGetSettings().fpsThrottleEnable;
		auto throttleFlags = throttleEnabled
			? hui::SelectableFlags::Checkable | hui::SelectableFlags::Checked
			: hui::SelectableFlags::Checkable;

		if (hui::menuItem(hui::tr("menu.view.fps_throttle"), "", 0, throttleFlags))
		{
			hui::contextGetSettings().fpsThrottleEnable = !throttleEnabled;
			hui::forceRepaint();
		}

		hui::menuSeparator();

		if (hui::menuBegin(hui::tr("menu.view.ui_scale")))
		{
			char label[16];

			for (f32 step : uiScaleSteps)
			{
				snprintf(label, sizeof(label), "%.0f%%", step * 100.0f);
				auto flags = std::fabs(step - state.uiScale) < 0.001f
					? hui::SelectableFlags::Checked
					: hui::SelectableFlags::Normal;

				if (hui::menuItem(label, "", 0, flags))
					state.pendingUiScale = step;
			}

			hui::menuEnd();
		}

		if (hui::menuBegin(hui::tr("menu.view.theme")))
		{
			for (u32 i = 0; i < editorThemeCount; i++)
			{
				auto flags = (i32)i == state.themeIndex
					? hui::SelectableFlags::Checked
					: hui::SelectableFlags::Normal;

				if (hui::menuItem(editorThemeNames[i], "", 0, flags))
					state.pendingThemeIndex = (i32)i;
			}

			hui::menuEnd();
		}

		if (hui::menuBegin(hui::tr("menu.view.language")))
		{
			for (u32 i = 0; i < hui::translationGetLanguageCount(); i++)
			{
				const char* languageCode = hui::translationGetLanguageCodeAt(i);
				std::string languageKey = std::string("language.") + languageCode;
				const char* languageName = hui::tr(languageKey.c_str());

				// fall back to the name stored in the translation file when the label is missing
				if (!strcmp(languageName, languageKey.c_str()))
					languageName = hui::translationGetLanguageNameAt(i);

				auto flags = state.languageCode == languageCode
					? hui::SelectableFlags::Checked
					: hui::SelectableFlags::Normal;

				if (hui::menuItem(languageName, "", 0, flags))
					state.pendingLanguageCode = languageCode;
			}

			hui::menuEnd();
		}

		hui::menuSeparator();

		if (hui::menuItem(hui::tr("menu.view.reset_layout")))
			state.resetLayoutRequested = true;

		hui::menuSeparator();

		if (hui::menuItem(hui::tr("menu.view.save_layout")))
			state.saveLayoutRequested = true;

		if (hui::menuItem(hui::tr("menu.view.load_layout")))
			state.loadLayoutRequested = true;

		hui::menuEnd();
	}

	if (hui::menuBegin(hui::tr("menu.gameobject")))
	{
		auto create = [&state](const char* name, const char* type)
		{
			SceneSnapshot before = captureSceneSnapshot(state);
			SceneObject* parent = state.selectedObject ? state.selectedObject : (state.roots.empty() ? nullptr : state.roots[0]);
			SceneObject* obj = createObject(state, name, type, parent);

			obj->position[0] = (f32)(state.newObjectCounter % 8) * 12.0f - 40.0f;
			obj->position[2] = (f32)(state.newObjectCounter % 5) * 12.0f - 20.0f;
			state.newObjectCounter++;
			selectSceneTreeSingle(state, obj);

			appendLog(state, LogEntry::Level::Info, std::string("Created '") + name + "'");

			char actionName[64];

			snprintf(actionName, sizeof(actionName), "Create '%s'", name);
			pushSceneHistory(state, actionName, std::move(before));
		};

		if (hui::menuItem(hui::tr("menu.gameobject.create_empty")))
			create("GameObject", "Entity");

		if (hui::menuItem(hui::tr("menu.gameobject.create_cube")))
			create("Cube", "Entity");

		if (hui::menuItem(hui::tr("menu.gameobject.create_sphere")))
			create("Sphere", "Entity");

		if (hui::menuItem(hui::tr("menu.gameobject.create_light")))
			create("PointLight", "Light");

		if (hui::menuItem(hui::tr("menu.gameobject.create_camera")))
			create("Camera", "Camera");

		hui::menuEnd();
	}

	if (hui::menuBegin(hui::tr("menu.help")))
	{
		hui::menuItem(hui::tr("menu.help.documentation"), "F1");
		hui::menuItem(hui::tr("menu.help.about"));
		hui::menuEnd();
	}

	hui::WidgetElementInfo menuBarBodyInfo;
	hui::themeGetWidgetElementInfo(hui::WidgetElementId::MenuBarBody, hui::WidgetStateType::Normal, menuBarBodyInfo);
	f32 menuBarHeight = menuBarBodyInfo.height * hui::scaleGet();
	hui::Rect client = hui::windowGetClientRect();
	char frameTimeValue[32];
	snprintf(frameTimeValue, sizeof(frameTimeValue), "%.2f", hui::frameTimeGetAvgMs());
	const char* frameTimeText = hui::tr("menu.frame_average", { { "ms", frameTimeValue } });
	hui::renderSetColor(themeLabelTextColor());
	hui::renderDrawTextInBox(
		frameTimeText,
		{
			menuBarPos.x,
			menuBarPos.y,
			client.right() - menuBarPos.x - 8.0f * hui::scaleGet(),
			menuBarHeight
		},
		hui::HAlignType::Right,
		hui::VAlignType::Center);

	hui::menuBarEnd();
}

static const char* editorWindowTitle(const char* windowId)
{
	if (!strcmp(windowId, "main_menu")) return "Main Menu";
	if (!strcmp(windowId, "scene_tree")) return "Scene Tree";
	if (!strcmp(windowId, "inspector")) return "Object Inspector";
	if (!strcmp(windowId, "viewport")) return "Viewport";
	if (!strcmp(windowId, "flowgraph")) return "Flowgraph";
	if (!strcmp(windowId, "asset_browser")) return "Asset Browser";
	if (!strcmp(windowId, "icon_browser")) return "Icon Browser";
	if (!strcmp(windowId, "game_buttons")) return "Game Buttons";
	if (!strcmp(windowId, "log")) return "Log";

	return windowId;
}

// true if the layout state knows about the window with the given id, docked or closed
static bool layoutStateHasWindow(const hui::WindowsDockingState& layoutState, const char* windowId)
{
	for (const auto& node : layoutState.dockNodes)
	{
		for (const auto& wnd : node.windows)
		{
			if (wnd.id == windowId)
				return true;
		}
	}

	for (const auto& wnd : layoutState.closedWindows)
	{
		if (wnd.id == windowId)
			return true;
	}

	return false;
}

static bool layoutWindowsShareNode(const hui::WindowsDockingState& layoutState, const char* windowIdA, const char* windowIdB)
{
	for (const auto& node : layoutState.dockNodes)
	{
		bool hasA = false;
		bool hasB = false;

		for (const auto& wnd : node.windows)
		{
			hasA = hasA || wnd.id == windowIdA;
			hasB = hasB || wnd.id == windowIdB;
		}

		if (hasA && hasB)
			return true;
	}

	return false;
}

hui::WindowsDockingState buildDefaultLayoutState()
{
	hui::WindowsDockingState state;
	hui::WindowsDockingState::NativeWindowInfo nativeWindow;

	nativeWindow.rect = hui::Rect(0, 0, 1000, 1000);
	nativeWindow.floating = false;
	state.nativeWindows.push_back(nativeWindow);

	auto addNode = [&state](i32 parentIndex, hui::DockNodeType type, const hui::Rect& rect, std::initializer_list<const char*> windowIds) -> i32
	{
		hui::WindowsDockingState::DockNodeInfo node;

		node.parentIndex = parentIndex;
		node.nativeWindowIndex = 0;
		node.type = type;
		node.rect = rect;

		for (auto windowId : windowIds)
			node.windows.push_back({ windowId, editorWindowTitle(windowId) });

		state.dockNodes.push_back(node);

		return (i32)state.dockNodes.size() - 1;
	};

	// root, the menu chrome on top and the content dock area below it
	addNode(-1, hui::DockNodeType::Vertical, hui::Rect(0, 0, 1000, 1000), {});
	addNode(0, hui::DockNodeType::Tabs, hui::Rect(0, 0, 1000, 68), { "main_menu" });
	addNode(0, hui::DockNodeType::Horizontal, hui::Rect(0, 71, 1000, 929), {});
	addNode(2, hui::DockNodeType::Tabs, hui::Rect(0, 71, 200, 929), { "scene_tree" });
	addNode(2, hui::DockNodeType::Horizontal, hui::Rect(201, 71, 799, 929), {});
	addNode(4, hui::DockNodeType::Vertical, hui::Rect(201, 71, 600, 929), {});
	addNode(5, hui::DockNodeType::Tabs, hui::Rect(201, 71, 600, 650), { "viewport", "flowgraph" });
	addNode(5, hui::DockNodeType::Tabs, hui::Rect(201, 721, 600, 279), { "asset_browser", "log", "game_buttons", "icon_browser" });
	addNode(4, hui::DockNodeType::Tabs, hui::Rect(803, 71, 197, 929), { "inspector" });

	// the chrome window is pinned, mark it with the same flags the app sets every frame
	state.dockNodes[1].windows[0].flags = (u32)(hui::WindowFlags::NoTab | hui::WindowFlags::NoResize | hui::WindowFlags::NoPadding);

	state.dockAreaNodeIndex = 2;

	return state;
}

void buildDefaultLayout(hui::DockNodeId root)
{
	hui::DockNodeId n1, n2;

	// top: the menu strip with the main toolbar right below it, in one chrome window
	hui::dockNodeSplit(root, hui::DockNodeSplitType::Top, 0.12f, &n1, &n2);
	hui::dockNodeSetWindow(n1, "main_menu");

	// windows are docked only inside the content area below the chrome window,
	// so the menu and toolbar always stay full width at the top
	hui::dockNodeSetDockArea(n2);

	// left: scene tree
	hui::dockNodeSplit(n2, hui::DockNodeSplitType::Left, 0.20f, &n1, &n2);
	hui::dockNodeSetWindow(n1, "scene_tree");

	// right: object inspector
	hui::dockNodeSplit(n2, hui::DockNodeSplitType::Right, 0.75f, &n1, &n2);
	hui::dockNodeSetWindow(n2, "inspector");

	// center: viewport and flowgraph on top, asset browser and log as tabs at the bottom
	hui::dockNodeSplit(n1, hui::DockNodeSplitType::Top, 0.70f, &n1, &n2);
	hui::dockNodeSetWindow(n1, "viewport");
	hui::dockNodeSetWindow(n1, "flowgraph");
	hui::dockNodeSetWindow(n2, "asset_browser");
	hui::dockNodeSetWindow(n2, "log");
	hui::dockNodeSetWindow(n2, "game_buttons");

	hui::dockNodeLayoutRecalculate();
}

void drawMainToolbar(LevelEditorState& state)
{
	static const char* toolItems[] = { "Select", "Move", "Rotate", "Scale" };

	if (hui::imageButton(state.iconNew, state.iconButtonSize, state.iconButtonSize))
		appendLog(state, LogEntry::Level::Info, "Toolbar: New");
	hui::tooltip("New Scene");

	hui::sameLine(0, state.toolbarButtonSpacing);

	if (hui::imageButton(state.iconOpen, state.iconButtonSize, state.iconButtonSize))
		appendLog(state, LogEntry::Level::Info, "Toolbar: Open");
	hui::tooltip("Open Scene");

	hui::sameLine(0, state.toolbarButtonSpacing);

	if (hui::imageButton(state.iconSave, state.iconButtonSize, state.iconButtonSize))
		appendLog(state, LogEntry::Level::Info, "Toolbar: Save");
	hui::tooltip("Save");

	hui::sameLine(0, state.toolbarButtonSpacing);

	hui::widgetPushDisabled(!hui::historyCanUndo());
	if (hui::imageButton(state.iconUndo, state.iconButtonSize, state.iconButtonSize))
		undoSceneOperation(state);
	hui::widgetPopDisabled();

	char undoTooltip[128];
	const char* undoName = hui::historyGetUndoName();

	if (undoName[0])
		snprintf(undoTooltip, sizeof(undoTooltip), "Undo: %s", undoName);
	else
		snprintf(undoTooltip, sizeof(undoTooltip), "Nothing to undo");

	hui::tooltip(undoTooltip);

	hui::sameLine(0, state.toolbarButtonSpacing);

	hui::widgetPushDisabled(!hui::historyCanRedo());
	if (hui::imageButton(state.iconRedo, state.iconButtonSize, state.iconButtonSize))
		redoSceneOperation(state);
	hui::widgetPopDisabled();

	char redoTooltip[128];
	const char* redoName = hui::historyGetRedoName();

	if (redoName[0])
		snprintf(redoTooltip, sizeof(redoTooltip), "Redo: %s", redoName);
	else
		snprintf(redoTooltip, sizeof(redoTooltip), "Nothing to redo");

	hui::tooltip(redoTooltip);

	hui::sameLine();
	hui::space(state.toolbarGroupSpacing);

	auto splitButtonResult = hui::iconButton(
		state.iconNew,
		state.iconButtonSize,
		state.iconButtonSize,
		hui::IconButtonFlags::DropDownArrow);

	hui::tooltip("Split icon button (separate arrow hover)");

	if (splitButtonResult == hui::IconButtonResult::Button)
		appendLog(state, LogEntry::Level::Info, "Toolbar: split button");
	else if (splitButtonResult == hui::IconButtonResult::Arrow)
		state.toolbarSplitPopup = true;

	// the arrow opens a custom popup with its own widgets
	if (state.toolbarSplitPopup)
	{
		hui::popupBegin("##toolbarSplitPopup", 230.0f, hui::PopupFlags::BelowLastWidget);
		hui::label("Quick create");

		auto createFromPopup = [&](const char* type)
		{
			SceneSnapshot before = captureSceneSnapshot(state);
			char name[64];
			snprintf(name, sizeof(name), "%s_%u", type, state.newObjectCounter++);

			SceneObject* parent = state.roots.empty() ? nullptr : state.roots[0];
			SceneObject* obj = createObject(state, name, type, parent);
			selectSceneTreeSingle(state, obj);

			appendLog(state, LogEntry::Level::Info, std::string("Created '") + name + "'");

			char actionName[64];

			snprintf(actionName, sizeof(actionName), "Create '%s'", name);
			pushSceneHistory(state, actionName, std::move(before));
		};

		bool chosen = false;

		if (hui::button("Empty Entity"))
		{
			createFromPopup("Entity");
			chosen = true;
		}

		if (hui::button("Camera"))
		{
			createFromPopup("Camera");
			chosen = true;
		}

		if (hui::button("Light"))
		{
			createFromPopup("Light");
			chosen = true;
		}

		hui::menuSeparator();
		hui::check("Add default components", &state.toolbarPopupAddCamera);
		hui::label("Grid size");
		hui::sliderInt("##toolbarPopupGridSize", 8, 128, state.toolbarPopupGridSize, true, 8);

		if (hui::button("Create") || chosen || hui::popupMustClose())
		{
			state.toolbarSplitPopup = false;
			hui::popupClose();
		}

		hui::popupEnd();
	}

	hui::sameLine(0, state.toolbarButtonSpacing);

	auto linkedButtonResult = hui::iconButton(
		state.iconToolbar,
		state.iconButtonSize,
		state.iconButtonSize,
		hui::IconButtonFlags::DropDownArrow | hui::IconButtonFlags::LinkedArrow);

	hui::tooltip("Linked icon button (shared arrow hover)");

	if (linkedButtonResult == hui::IconButtonResult::Button)
		state.toolbarLinkedPopup = true;

	// the linked button opens a dropdown list, both halves return Button
	if (state.toolbarLinkedPopup)
	{
		hui::popupBegin("##toolbarLinkedPopup", 190.0f, hui::PopupFlags::BelowLastWidget, hui::Point(), hui::WidgetElementId::MenuBody);

		bool chosen = false;

		if (hui::selectable("Toolbar", state.toolbarPopupSelection == 0 ? hui::SelectableFlags::Selected : hui::SelectableFlags::Normal))
		{
			state.toolbarPopupSelection = 0;
			chosen = true;
		}

		if (hui::selectable("Scene", state.toolbarPopupSelection == 1 ? hui::SelectableFlags::Selected : hui::SelectableFlags::Normal))
		{
			state.toolbarPopupSelection = 1;
			chosen = true;
		}

		if (hui::selectable("Inspector", state.toolbarPopupSelection == 2 ? hui::SelectableFlags::Selected : hui::SelectableFlags::Normal))
		{
			state.toolbarPopupSelection = 2;
			chosen = true;
		}

		if (hui::selectable("Log", state.toolbarPopupSelection == 3 ? hui::SelectableFlags::Selected : hui::SelectableFlags::Normal))
		{
			state.toolbarPopupSelection = 3;
			chosen = true;
		}

		hui::menuSeparator();

		if (hui::selectable("Reset Layout"))
		{
			state.resetLayoutRequested = true;
			chosen = true;
		}

		if (chosen || hui::popupMustClose())
		{
			state.toolbarLinkedPopup = false;
			hui::popupClose();
		}

		hui::popupEnd();
	}

	hui::sameLine();
	hui::space(state.toolbarGroupSpacing);

	hui::dropdown("##toolSelect", state.toolIndex, toolItems, 4);

	hui::sameLine();

	if (hui::check("Grid", &state.gridVisible))
		appendLog(state, LogEntry::Level::Info, state.gridVisible ? "Grid shown" : "Grid hidden");

	hui::sameLine();

	hui::check("Snap", &state.snapEnabled);

	hui::sameLine();

	hui::check("Play", &state.playing);

	hui::sameLine();

	if (hui::button("Reset"))
	{
		state.viewZoom = 1.0f;
		appendLog(state, LogEntry::Level::Info, "View reset");
	}
}

// data source callbacks for the generic hierarchy widget
u32 sceneTreeItemCount(void* userData)
{
	auto state = (LevelEditorState*)userData;

	return (u32)state->treeRows.size();
}

bool sceneTreeItemInfo(void* userData, u32 index, hui::HierarchyItemInfo& outItem)
{
	auto& state = *(LevelEditorState*)userData;

	if (index >= state.treeRows.size())
		return false;

	const SceneTreeRow& row = state.treeRows[index];
	SceneObject* obj = row.object;

	outItem.label = obj->name;
	outItem.icon = state.iconObject;
	outItem.depth = row.depth;
	outItem.flags = hui::HierarchyItemFlags::None;

	if (!obj->children.empty())
		outItem.flags = outItem.flags | hui::HierarchyItemFlags::HasChildren;

	if (obj->expanded)
		outItem.flags = outItem.flags | hui::HierarchyItemFlags::Expanded;

	if (isObjectSelected(state, obj))
		outItem.flags = outItem.flags | hui::HierarchyItemFlags::Selected;

	// the layer flags live in a fixed gutter on the left, off flags are dimmed
	// and only appear while hovering the row
	outItem.leftIconCount = 2;
	outItem.leftIcons[0].image = materialIcon("visibility_off");
	outItem.leftIcons[0].visible = !obj->visible;
	outItem.leftIcons[0].dimmed = obj->visible;
	outItem.leftIcons[1].image = materialIcon("lock");
	outItem.leftIcons[1].visible = obj->locked;
	outItem.leftIcons[1].dimmed = !obj->locked;

	// prefab instances stand out with a custom text color and a go to prefab end icon
	if (obj->isPrefab)
	{
		outItem.textColor = hui::Color::fromU8(102, 178, 255);
		outItem.endIcon = materialIcon("arrow_forward");
	}

	return true;
}

void drawSceneTree(LevelEditorState& state)
{
	const hui::InputEvent& ev = hui::inputEventGet();

	// recomputed every frame while dragging; the widget reports the drop on release
	state.treeDropTarget = SceneTreeDropTarget();

	f32 sceneBarScale = hui::scaleGet();
	f32 sceneBarSpacing = hui::sameLineSpacingGet() * sceneBarScale;
	f32 sceneBarWidth = hui::layoutGetSize().x;
	f32 sceneBarButtonWidth = sceneBarWidth * 0.21f;
	f32 sceneBarSearchWidth = (std::max)(sceneBarWidth - sceneBarButtonWidth * 2.0f - sceneBarSpacing * 2.0f, 1.0f) / sceneBarScale;

	hui::widgetSetNextWidth(sceneBarSearchWidth);
	hui::textInput("##objectSearch", state.objectSearch, 128, hui::TextInputFlags::None, "Search objects...");

	hui::sameLine();

	hui::widgetSetNextWidth(0.21f);

	if (hui::button("+ New"))
	{
		SceneSnapshot before = captureSceneSnapshot(state);
		SceneObject* parent = state.selectedObject ? state.selectedObject : (state.roots.empty() ? nullptr : state.roots[0]);
		char name[64];
		snprintf(name, sizeof(name), "GameObject_%u", state.newObjectCounter++);

		SceneObject* obj = createObject(state, name, "Entity", parent);
		obj->position[0] = (f32)(state.newObjectCounter % 6) * 14.0f - 35.0f;
		selectSceneTreeSingle(state, obj);

		appendLog(state, LogEntry::Level::Info, std::string("Created '") + name + "'");

		char actionName[64];

		snprintf(actionName, sizeof(actionName), "Create '%s'", name);
		pushSceneHistory(state, actionName, std::move(before));
	}

	hui::sameLine();

	hui::widgetSetNextWidth(0.21f);

	if (hui::button("Delete"))
		deleteSelectionUndoable(state);

	hui::line();

	// flatten the visible hierarchy so only the rows inside the viewport are
	// submitted; a thousand rows would otherwise flood the widget and draw lists
	state.treeRows.clear();

	if (state.objectSearch[0])
	{
		// when filtering, show the matches, their ancestors and the whole subtree
		// of a matching folder, so the tree reads like a filtered hierarchy
		std::unordered_set<SceneObject*> matchingSubtrees;

		auto collectMatchingSubtrees = [&](auto&& self, SceneObject* obj) -> bool
		{
			bool matches = containsInsensitive(obj->name, state.objectSearch);

			for (SceneObject* child : obj->children)
				matches = self(self, child) || matches;

			if (matches)
				matchingSubtrees.insert(obj);

			return matches;
		};

		for (SceneObject* root : state.roots)
			collectMatchingSubtrees(collectMatchingSubtrees, root);

		auto collectFilteredRows = [&](auto&& self, SceneObject* obj, u32 depth, bool ancestorMatches) -> void
		{
			bool selfMatches = containsInsensitive(obj->name, state.objectSearch);
			bool subtreeMatches = matchingSubtrees.count(obj) > 0;

			if (!ancestorMatches && !selfMatches && !subtreeMatches)
				return;

			state.treeRows.push_back({ obj, depth });

			bool childrenAncestorMatches = ancestorMatches || selfMatches;

			for (SceneObject* child : obj->children)
				self(self, child, depth + 1, childrenAncestorMatches);
		};

		for (SceneObject* root : state.roots)
			collectFilteredRows(collectFilteredRows, root, 0, false);
	}
	else
	{
		auto collectVisibleRows = [&state](auto&& self, SceneObject* obj, u32 depth) -> void
		{
			state.treeRows.push_back({ obj, depth });

			if (obj->expanded)
			{
				for (SceneObject* child : obj->children)
					self(self, child, depth + 1);
			}
		};

		for (SceneObject* root : state.roots)
			collectVisibleRows(collectVisibleRows, root, 0);
	}

	hui::HierarchyDataSource treeSource;
	treeSource.userData = &state;
	treeSource.getItemCount = sceneTreeItemCount;
	treeSource.getItem = sceneTreeItemInfo;
	treeSource.leftIconCount = 2;

	hui::HierarchyRenameState renameState;

	if (state.treeRenameObject && sceneTreeRowIndex(state, state.treeRenameObject) >= 0)
	{
		renameState.index = sceneTreeRowIndex(state, state.treeRenameObject);
		renameState.text = state.treeRenameText;
		renameState.textSize = (u32)sizeof(state.treeRenameText);
		renameState.started = state.treeRenameJustStarted;
		renameState.cancelled = state.treeRenameCancelled;
		renameState.hadFocus = state.treeRenameHadFocus;
	}

	hui::HierarchyResult tree = hui::hierarchy(
		"##sceneTreeHierarchy", treeSource, state.treeScroll, 0.0f, 0.0f,
		renameState.index >= 0 ? &renameState : nullptr, &state.treeDrag);

	if (state.treeRenameJustStarted)
		state.treeRenameJustStarted = false;

	// an active drag is a move, not a click, so a pending collapse is dropped
	if (state.treeDrag.dragging)
		state.treePendingClickCollapse = nullptr;

	// keep the cancel and focus flags across frames, the rename state struct is rebuilt every frame
	state.treeRenameCancelled = renameState.cancelled;
	state.treeRenameHadFocus = renameState.hadFocus;

	if (state.treeRenameObject && renameState.finished)
	{
		if (!renameState.cancelled && state.treeRenameText[0]
			&& strcmp(state.treeRenameObject->name, state.treeRenameText) != 0)
		{
			SceneSnapshot before = captureSceneSnapshot(state);

			snprintf(state.treeRenameObject->name, sizeof(state.treeRenameObject->name), "%s", state.treeRenameText);
			appendLog(state, LogEntry::Level::Info, std::string("Renamed object to '") + state.treeRenameObject->name + "'");
			pushSceneHistory(state, "Rename Object", std::move(before));
		}

		state.treeRenameObject = nullptr;
		state.treeRenameCancelled = false;
		state.treeRenameHadFocus = false;
		hui::forceRepaint();
	}

	// expand/collapse arrow, toggled on mouse down inside the widget
	if (tree.arrowClicked >= 0 && tree.arrowClicked < (i32)state.treeRows.size())
	{
		SceneObject* obj = state.treeRows[tree.arrowClicked].object;

		selectSceneTreeSingle(state, obj);
		obj->expanded = !obj->expanded;
		state.treePendingClickCollapse = nullptr;
		hui::windowReleaseCapture();
		hui::forceRepaint();
	}

	// left gutter flags: visibility then lock
	if (tree.leftIconClicked >= 0 && tree.leftIconClicked < (i32)state.treeRows.size())
	{
		SceneObject* obj = state.treeRows[tree.leftIconClicked].object;
		SceneSnapshot before = captureSceneSnapshot(state);

		if (tree.leftIconIndex == 0)
		{
			obj->visible = !obj->visible;
			pushSceneHistory(state, obj->visible ? "Show Object" : "Hide Object", std::move(before));
		}
		else if (tree.leftIconIndex == 1)
		{
			obj->locked = !obj->locked;
			pushSceneHistory(state, obj->locked ? "Lock Object" : "Unlock Object", std::move(before));
		}

		hui::forceRepaint();
	}

	// the end icon of a prefab row opens the prefab
	if (tree.endIconClicked >= 0 && tree.endIconClicked < (i32)state.treeRows.size())
	{
		SceneObject* obj = state.treeRows[tree.endIconClicked].object;

		selectSceneTreeSingle(state, obj);
		appendLog(state, LogEntry::Level::Info, std::string("Opened prefab '") + obj->name + "'");
	}

	// keyboard navigation: up/down move the selection, left/right collapse or expand
	if (tree.focused && ev.type == hui::InputEvent::Type::Key
		&& ev.key.down && ev.key.code == hui::KeyCode::Delete
		&& sceneSelectionCount(state) > 0)
	{
		deleteSelectionUndoable(state);
	}

	if (tree.keyFocusRow >= 0 && tree.keyFocusRow < (i32)state.treeRows.size())
		selectSceneTreeSingle(state, state.treeRows[tree.keyFocusRow].object);

	if (tree.keyCollapseRow >= 0 && tree.keyCollapseRow < (i32)state.treeRows.size())
	{
		state.treeRows[tree.keyCollapseRow].object->expanded = false;
		hui::forceRepaint();
	}

	if (tree.keyExpandRow >= 0 && tree.keyExpandRow < (i32)state.treeRows.size())
	{
		state.treeRows[tree.keyExpandRow].object->expanded = true;
		hui::forceRepaint();
	}

	// F2 starts an in-place rename on the selected (or hovered) row
	if (tree.keyRenameRow >= 0 && tree.keyRenameRow < (i32)state.treeRows.size()
		&& !state.treeRenameObject)
	{
		beginSceneTreeRename(state, state.treeRows[tree.keyRenameRow].object);
	}

	if (tree.pressed >= 0 && tree.pressed < (i32)state.treeRows.size() && !state.treeRenameObject)
	{
		SceneObject* obj = state.treeRows[tree.pressed].object;
		const hui::InputEvent& pressEv = hui::inputEventGet();
		bool ctrlDown = hui::has(pressEv.mouse.modifiers, hui::KeyModifiers::Control);
		bool shiftDown = hui::has(pressEv.mouse.modifiers, hui::KeyModifiers::Shift);

		// a click on an already selected row starts an in-place rename on release
		state.treeRenameOnRelease = (tree.pressedOnLabel && !ctrlDown && !shiftDown
			&& isObjectSelected(state, obj) && sceneSelectionCount(state) <= 1) ? obj : nullptr;

		// locked objects cannot be dragged, stop the widget from tracking a drag
		if (obj->locked)
			state.treeDrag = hui::HierarchyDragState();

		if (shiftDown)
		{
			// shift extends from the last clicked row to this one, ctrl+shift adds the range
			state.treePendingClickCollapse = nullptr;
			selectSceneTreeRange(state, obj, ctrlDown);
			hui::forceRepaint();
		}
		else if (ctrlDown)
		{
			// ctrl toggles a single row in or out of the selection
			state.treePendingClickCollapse = nullptr;
			toggleSceneTreeSelection(state, obj);
			hui::forceRepaint();
		}
		else if (tree.pressedOnLabel)
		{
			if (isObjectSelected(state, obj) && sceneSelectionCount(state) > 1)
			{
				// keep the multi-selection for a possible drag, but collapse it to
				// this row on a click without a drag, like a normal click
				setSceneSelection(state, sceneSelectionList(state), obj);
				state.treePendingClickCollapse = obj;
			}
			else
			{
				selectSceneTreeSingle(state, obj);
				state.treePendingClickCollapse = nullptr;
			}
		}
		else
		{
			// clicking the arrow or an icon only focuses the row
			selectSceneTreeSingle(state, obj);
			state.treePendingClickCollapse = nullptr;
		}
	}

	// a click without a drag collapses a kept multi-selection to the clicked row,
	// and a click on the already selected row starts an in-place rename
	if (tree.clicked >= 0 && tree.clicked < (i32)state.treeRows.size())
	{
		if (state.treePendingClickCollapse)
		{
			selectSceneTreeSingle(state, state.treePendingClickCollapse);
			state.treePendingClickCollapse = nullptr;
		}

		if (state.treeRenameOnRelease
			&& state.treeRenameOnRelease == state.treeRows[tree.clicked].object
			&& !state.treeRenameObject)
		{
			beginSceneTreeRename(state, state.treeRenameOnRelease);
		}

		state.treeRenameOnRelease = nullptr;
	}

	// the widget handled the drag and reports the drop, apply it to the scene
	if (tree.move.moved
		&& tree.move.fromRow >= 0 && tree.move.fromRow < (i32)state.treeRows.size()
		&& tree.move.toRow >= 0 && tree.move.toRow < (i32)state.treeRows.size())
	{
		SceneObject* dragged = state.treeRows[tree.move.fromRow].object;
		SceneObject* target = state.treeRows[tree.move.toRow].object;

		if (!target->locked)
		{
			state.treeDragObjects.clear();

			// dragging any row of a multi-selection moves the whole selection
			std::vector<SceneObject*> selection = sceneSelectionList(state);
			bool dragIsSelected = std::find(selection.begin(), selection.end(), dragged) != selection.end();

			if (dragIsSelected)
			{
				for (SceneObject* obj : selection)
					if (obj && !obj->locked)
						state.treeDragObjects.push_back(obj);
			}

			if (state.treeDragObjects.empty())
				state.treeDragObjects.push_back(dragged);

			state.treeDropTarget.object = target;
			state.treeDropTarget.parent = target->parent;
			state.treeDropTarget.index = sceneObjectIndex(state, target);
			state.treeDropTarget.mode = tree.move.mode == hui::HierarchyDropMode::Before
				? SceneTreeDropMode::Before
				: (tree.move.mode == hui::HierarchyDropMode::After ? SceneTreeDropMode::After : SceneTreeDropMode::Into);

			performSceneTreeDrop(state);

			state.treeDragObjects.clear();
			state.treeDropTarget = SceneTreeDropTarget();
			state.treePendingClickCollapse = nullptr;
			hui::forceRepaint();
		}
	}
}

// select an asset and reveal its folder, used by the reference editor target button
static void revealAssetInBrowser(LevelEditorState& state, u32 assetIndex)
{
	if (assetIndex >= state.assets.size())
		return;

	const AssetItem& asset = state.assets[assetIndex];

	state.selectedFolder = asset.folder;
	state.assetFilter[0] = 0;
	std::fill(state.assetSelected.begin(), state.assetSelected.end(), false);

	if (assetIndex < state.assetSelected.size())
		state.assetSelected[assetIndex] = true;

	state.assetSelectionAnchor = (i32)assetIndex;
	state.assetJumpIndex = (i32)assetIndex;

	// reveal the folder in the tree as well
	i32 folderIndex = (i32)asset.folder;

	while (folderIndex >= 0)
	{
		state.folderExpanded[folderIndex] = true;
		folderIndex = state.folderParents[folderIndex];
	}
}

// the custom value widget of the Material property, keeps the reference editor
// and the asset browser reveal logic
static void inspectorMaterialWidget(void* userData, void* value)
{
	auto& state = *(LevelEditorState*)userData;

	const char* materialName = "None";
	hui::HImage materialIconImage = state.iconMaterial;

	if (state.materialRef)
	{
		u32 materialIndex = (u32)(uintptr_t)state.materialRef;

		if (materialIndex < state.assets.size())
		{
			materialName = state.assets[materialIndex].name.c_str();
			materialIconImage = state.assets[materialIndex].thumb;
		}
	}

	bool targetClicked = hui::objectRefEditor("##materialRef", state.iconTarget, state.iconClear, materialIconImage,
		"Material", materialName, materialDragDropType, &state.materialRef, &state.materialModified);

	if (targetClicked)
	{
		// reveal and focus the asset browser so the user can pick a material
		hui::windowSetVisible("asset_browser", true);
		state.focusAssetBrowser = true;

		// jump to the assigned material and select it in the browser
		if (state.materialRef)
		{
			revealAssetInBrowser(state, (u32)(uintptr_t)state.materialRef);
			state.assetJumpFrames = 2;
		}
	}

	if (state.materialModified)
	{
		state.materialModified = false;

		// resolve the new reference after the drop
		std::string newMaterialName = "None";

		if (state.materialRef)
		{
			u32 materialIndex = (u32)(uintptr_t)state.materialRef;

			if (materialIndex < state.assets.size())
				newMaterialName = state.assets[materialIndex].name;
		}

		appendLog(state, LogEntry::Level::Info, "Material set to '" + newMaterialName + "'");
	}
}

void drawInspector(LevelEditorState& state)
{
	SceneObject* obj = state.selectedObject;

	if (!obj)
	{
		hui::space();
		hui::label("No object selected", hui::HAlignType::Center);
		hui::labelCustomColor("Select an object in the Scene Tree to edit it.", themeLabelTextColor(), hui::HAlignType::Center);
		return;
	}

	static const char* meshItems[] = { "None", "Cube", "Sphere", "Cylinder", "Plane", "Custom" };
	u32 selectionCount = sceneSelectionCount(state);

	if (selectionCount > 1)
	{
		char selectionText[128];
		snprintf(selectionText, sizeof(selectionText), "%u objects selected - editing '%s'", selectionCount, obj->name);
		hui::labelCustomColor(selectionText, themeLabelTextColor());
		hui::line();
	}

	// Object group: identity properties without an expandable wrapper
	hui::InspectorPropertyInfo objectProps[2] = {};

	objectProps[0].name = "Name";
	objectProps[0].type = hui::InspectorPropertyType::String;
	objectProps[0].value = obj->name;
	objectProps[0].textSize = sizeof(obj->name);
	objectProps[1].name = "Type";
	objectProps[1].type = hui::InspectorPropertyType::Label;
	objectProps[1].value = (void*)obj->type;

	hui::InspectorPropertyInfo transformProps[3] = {};

	transformProps[0].name = "Position";
	transformProps[0].type = hui::InspectorPropertyType::Vec3;
	transformProps[0].value = obj->position;
	transformProps[0].scrollStep = 0.05f;
	transformProps[1].name = "Rotation";
	transformProps[1].type = hui::InspectorPropertyType::Vec3;
	transformProps[1].value = obj->rotation;
	transformProps[1].scrollStep = 0.5f;
	transformProps[2].name = "Scale";
	transformProps[2].type = hui::InspectorPropertyType::Vec3;
	transformProps[2].value = obj->scale;
	transformProps[2].scrollStep = 0.02f;

	hui::InspectorPropertyInfo renderingProps[5] = {};

	renderingProps[0].name = "Mesh";
	renderingProps[0].type = hui::InspectorPropertyType::Enum;
	renderingProps[0].value = &obj->meshIndex;
	renderingProps[0].enumItems = meshItems;
	renderingProps[0].enumItemCount = 6;
	renderingProps[1].name = "Material";
	renderingProps[1].type = hui::InspectorPropertyType::Custom;
	renderingProps[1].customValueWidget = inspectorMaterialWidget;
	renderingProps[1].userData = &state;
	renderingProps[2].name = "Tint Color";
	renderingProps[2].type = hui::InspectorPropertyType::ColorFloat;
	renderingProps[2].value = &obj->color;
	renderingProps[3].name = "Visible";
	renderingProps[3].type = hui::InspectorPropertyType::Bool;
	renderingProps[3].value = &obj->visible;
	renderingProps[4].name = "Static";
	renderingProps[4].type = hui::InspectorPropertyType::Bool;
	renderingProps[4].value = &obj->isStatic;

	// the warning note below the flags only shows when both are enabled
	hui::InspectorPropertyInfo physicsProps[3] = {};
	u32 physicsPropCount = 2;

	physicsProps[0].name = "Generate Collision";
	physicsProps[0].type = hui::InspectorPropertyType::Bool;
	physicsProps[0].value = &obj->collision;
	physicsProps[1].name = "Is Trigger";
	physicsProps[1].type = hui::InspectorPropertyType::Bool;
	physicsProps[1].value = &obj->trigger;

	if (obj->collision && obj->trigger)
	{
		physicsProps[2].name = "Collision Note";
		physicsProps[2].type = hui::InspectorPropertyType::Label;
		physicsProps[2].value = (void*)"Triggers are not solid, overlap events only.";
		physicsPropCount = 3;
	}

	hui::InspectorGroup groups[4] = {};

	groups[0].name = nullptr;
	groups[0].properties = objectProps;
	groups[0].propertyCount = 2;
	groups[1].name = "Transform";
	groups[1].expanded = &obj->transformExpanded;
	groups[1].properties = transformProps;
	groups[1].propertyCount = 3;
	groups[2].name = "Rendering";
	groups[2].expanded = &obj->renderingExpanded;
	groups[2].properties = renderingProps;
	groups[2].propertyCount = 5;
	groups[3].name = "Physics";
	groups[3].expanded = &obj->physicsExpanded;
	groups[3].properties = physicsProps;
	groups[3].propertyCount = physicsPropCount;

	hui::InspectorParams params;

	params.id = "inspector";
	params.groups = groups;
	params.groupCount = 4;
	params.scrollOffset = &state.inspectorScroll;

	hui::inspector(params);
}

static hui::Point sceneWorldToView(const hui::Rect& vp, f32 zoom, const hui::Point& pan, f32 x, f32 z)
{
	hui::Point origin = vp.center() + pan;

	return { origin.x + x * zoom, origin.y + z * zoom };
}

static void sceneViewToWorld(const hui::Rect& vp, f32 zoom, const hui::Point& pan, const hui::Point& p, f32& outX, f32& outZ)
{
	hui::Point origin = vp.center() + pan;

	outX = (p.x - origin.x) / zoom;
	outZ = (p.y - origin.y) / zoom;
}

static hui::Rect rectFromPoints(const hui::Point& a, const hui::Point& b)
{
	return { a.x < b.x ? a.x : b.x,
		a.y < b.y ? a.y : b.y,
		a.x > b.x ? a.x - b.x : b.x - a.x,
		a.y > b.y ? a.y - b.y : b.y - a.y };
}

static void drawDashedRect(const hui::Rect& rc, const hui::Color& color, f32 width, f32 dash, f32 gap)
{
	hui::LineStyle style(color, width, true);
	style.stipplePattern[0] = dash;
	style.stipplePattern[1] = gap;
	hui::renderSetLineStyle(style);
	hui::renderDrawRectangle(rc);
}

static bool sceneObjectHitTest(SceneObject* obj, const hui::Rect& vp, f32 zoom, const hui::Point& pan, const hui::Point& mouse)
{
	if (!obj || !obj->visible)
		return false;

	hui::Point p = sceneWorldToView(vp, zoom, pan, obj->position[0], obj->position[2]);

	if (strcmp(obj->type, "Light") == 0 || strcmp(obj->type, "Camera") == 0 || strcmp(obj->type, "Marker") == 0)
	{
		f32 dx = mouse.x - p.x;
		f32 dy = mouse.y - p.y;

		return (dx * dx + dy * dy) <= 18.0f * 18.0f;
	}

	f32 half = 16.0f * obj->scale[0] * zoom;
	if (half < 8.0f)
		half = 8.0f;

	hui::Rect rc = { p.x - half, p.y - half, half * 2.0f, half * 2.0f };

	return rc.contains(mouse);
}

static SceneObject* pickSceneObject(LevelEditorState& state, const hui::Rect& vp, f32 zoom, const hui::Point& mouse)
{
	SceneObject* picked = nullptr;

	for (auto& objPtr : state.objects)
	{
		SceneObject* obj = objPtr.get();

		if (sceneObjectHitTest(obj, vp, zoom, state.viewPan, mouse))
			picked = obj;
	}

	return picked;
}

static i32 meshIndexFromAssetName(const std::string& name)
{
	std::string lower = name;

	std::transform(lower.begin(), lower.end(), lower.begin(), [](unsigned char c) { return (char)std::tolower(c); });

	if (lower.find("cube") != std::string::npos)
		return 1;

	if (lower.find("sphere") != std::string::npos)
		return 2;

	if (lower.find("cylinder") != std::string::npos)
		return 3;

	if (lower.find("plane") != std::string::npos)
		return 4;

	return 5;
}

static SceneObject* createObjectFromAsset(LevelEditorState& state, u32 assetIndex, const hui::Rect& vp, f32 zoom, const hui::Point& dropPos)
{
	if (assetIndex >= state.assets.size())
		return nullptr;

	const AssetItem& asset = state.assets[assetIndex];

	if (strcmp(asset.type, "Mesh") != 0 && strcmp(asset.type, "Prefab") != 0)
		return nullptr;

	f32 worldX = 0.0f;
	f32 worldZ = 0.0f;
	sceneViewToWorld(vp, zoom, state.viewPan, dropPos, worldX, worldZ);

	if (state.snapEnabled)
	{
		worldX = roundf(worldX / 40.0f) * 40.0f;
		worldZ = roundf(worldZ / 40.0f) * 40.0f;
	}

	SceneObject* parent = state.selectedObject ? state.selectedObject : (state.roots.empty() ? nullptr : state.roots[0]);
	SceneObject* obj = nullptr;

	SceneSnapshot before = captureSceneSnapshot(state);

	if (strcmp(asset.type, "Prefab") == 0)
	{
		obj = createObject(state, asset.name.c_str(), "Prefab", parent);
		obj->isPrefab = true;
		obj->color = hui::Color::fromU8(180, 200, 120);
	}
	else
	{
		obj = createObject(state, asset.name.c_str(), "Entity", parent);
		obj->meshIndex = meshIndexFromAssetName(asset.name);
		obj->color = hui::Color::fromU8(140, 150, 170);
	}

	obj->position[0] = worldX;
	obj->position[2] = worldZ;
	selectSceneTreeSingle(state, obj);

	appendLog(state, LogEntry::Level::Info, std::string("Dropped '") + asset.name + "' into scene");

	std::string actionName = std::string("Create '") + asset.name + "'";

	pushSceneHistory(state, actionName.c_str(), std::move(before));

	return obj;
}

enum EditorFlowSlotType : u32
{
	EditorFlowSlotFloat = 1,
	EditorFlowSlotVector,
	EditorFlowSlotColor,
	EditorFlowSlotTexture
};

static hui::FlowGraphSlot editorFlowSlot(const char* name, u32 type)
{
	hui::FlowGraphSlot slot;

	slot.name = name;
	slot.type = type;

	return slot;
}

static void editorFlowPreviewChecker(const hui::FlowGraphNode& node, const hui::Rect& rect)
{
	(void)node;

	hui::renderSetFillStyle(hui::Color::fromU8(24, 26, 30));
	hui::renderDrawSolidRectangle(rect);

	const u32 cellCount = 6;
	f32 cellWidth = rect.width / (f32)cellCount;
	f32 cellHeight = rect.height / (f32)cellCount;

	for (u32 y = 0; y < cellCount; y++)
	{
		for (u32 x = 0; x < cellCount; x++)
		{
			if (((x + y) & 1) == 0)
				continue;

			hui::Rect cell = {
				rect.x + (f32)x * cellWidth + 1.0f,
				rect.y + (f32)y * cellHeight + 1.0f,
				cellWidth - 2.0f,
				cellHeight - 2.0f
			};

			hui::renderSetFillStyle(hui::Color::fromU8(70, 115, 165));
			hui::renderDrawSolidRectangle(cell);
		}
	}

	hui::renderSetLineStyle(hui::LineStyle(hui::Color::fromU8(90, 96, 108), 1.0f));
	hui::renderDrawRectangle(rect);
}

static hui::FlowGraphNode editorFlowNode(i32 nodeType)
{
	hui::FlowGraphNode node;

	switch (nodeType)
	{
	case 0:
		node.title = "Texture Sample";
		node.inputs = {
			editorFlowSlot("UVs", EditorFlowSlotVector),
			editorFlowSlot("Tex", EditorFlowSlotTexture),
			editorFlowSlot("MipBias", EditorFlowSlotFloat)
		};
		node.outputs = {
			editorFlowSlot("RGB", EditorFlowSlotColor),
			editorFlowSlot("R", EditorFlowSlotFloat),
			editorFlowSlot("G", EditorFlowSlotFloat),
			editorFlowSlot("B", EditorFlowSlotFloat),
			editorFlowSlot("A", EditorFlowSlotFloat)
		};
		node.previewHeight = 78;
		node.drawPreview = editorFlowPreviewChecker;
		break;

	case 1:
		node.title = "Multiply";
		node.inputs = { editorFlowSlot("A", EditorFlowSlotFloat), editorFlowSlot("B", EditorFlowSlotFloat) };
		node.outputs = { editorFlowSlot("Out", EditorFlowSlotFloat) };
		break;

	case 2:
		node.title = "Constant";
		node.outputs = { editorFlowSlot("Value", EditorFlowSlotFloat) };
		break;

	case 3:
		node.title = "Material Output";
		node.inputs = {
			editorFlowSlot("Base Color", EditorFlowSlotColor),
			editorFlowSlot("Metallic", EditorFlowSlotFloat),
			editorFlowSlot("Roughness", EditorFlowSlotFloat),
			editorFlowSlot("Emissive", EditorFlowSlotColor),
			editorFlowSlot("Normal", EditorFlowSlotVector)
		};
		break;

	case 4:
		node.title = "Add";
		node.inputs = { editorFlowSlot("A", EditorFlowSlotFloat), editorFlowSlot("B", EditorFlowSlotFloat) };
		node.outputs = { editorFlowSlot("Out", EditorFlowSlotFloat) };
		break;

	default:
		node.title = "Preview";
		node.inputs = { editorFlowSlot("In", EditorFlowSlotColor) };
		node.previewHeight = 78;
		node.drawPreview = editorFlowPreviewChecker;
		break;
	}

	return node;
}

static void editorAddFlowGraphNode(LevelEditorState& state)
{
	i32 nodeCount = (i32)state.flowGraphState.nodes.size();
	hui::FlowGraphNode node = editorFlowNode(nodeCount % 6);

	node.position = {
		80.0f + (f32)(nodeCount % 4) * 180.0f,
		430.0f + (f32)((nodeCount / 4) % 2) * 80.0f
	};

	state.flowGraphState.nodes.push_back(node);
	state.flowGraphState.selectedNode = (i32)state.flowGraphState.nodes.size() - 1;
}

static void editorInitFlowGraph(LevelEditorState& state)
{
	hui::FlowGraphState& graph = state.flowGraphState;

	graph = hui::FlowGraphState();
	graph.zoom = 1.0f;
	graph.pan = { 0, 0 };
	graph.selectedNode = -1;
	graph.linkStyle = hui::FlowGraphLinkStyle::Curve;

	graph.connectionRules.push_back({ EditorFlowSlotFloat, EditorFlowSlotFloat });
	graph.connectionRules.push_back({ EditorFlowSlotFloat, EditorFlowSlotVector });
	graph.connectionRules.push_back({ EditorFlowSlotVector, EditorFlowSlotVector });
	graph.connectionRules.push_back({ EditorFlowSlotColor, EditorFlowSlotColor });

	graph.slotTypeColors.push_back({ EditorFlowSlotFloat, hui::Color::fromU8(120, 190, 255) });
	graph.slotTypeColors.push_back({ EditorFlowSlotVector, hui::Color::fromU8(120, 220, 160) });
	graph.slotTypeColors.push_back({ EditorFlowSlotColor, hui::Color::fromU8(245, 170, 80) });
	graph.slotTypeColors.push_back({ EditorFlowSlotTexture, hui::Color::fromU8(210, 130, 250) });

	for (i32 i = 0; i < 6; i++)
	{
		hui::FlowGraphNodeTemplate nodeTemplate;
		hui::FlowGraphNode node = editorFlowNode(i);

		nodeTemplate.name = node.title;
		nodeTemplate.category = i == 0 ? "Input" : (i == 3 ? "Output" : "Math");
		nodeTemplate.node = node;
		graph.nodeTemplates.push_back(nodeTemplate);
	}

	auto addNode = [&graph](hui::FlowGraphNode node, f32 x, f32 y)
	{
		node.position = { x, y };
		graph.nodes.push_back(node);

		return (i32)graph.nodes.size() - 1;
	};

	i32 texture = addNode(editorFlowNode(0), 40.0f, 50.0f);
	i32 multiply = addNode(editorFlowNode(1), 340.0f, 120.0f);
	i32 constant = addNode(editorFlowNode(2), 340.0f, 290.0f);
	i32 material = addNode(editorFlowNode(3), 600.0f, 30.0f);

	auto addLink = [&graph](i32 fromNode, i32 fromSlot, i32 toNode, i32 toSlot)
	{
		hui::FlowGraphLink link;

		link.fromNode = fromNode;
		link.fromSlot = fromSlot;
		link.toNode = toNode;
		link.toSlot = toSlot;
		graph.links.push_back(link);
	};

	addLink(texture, 1, multiply, 0);
	addLink(constant, 0, multiply, 1);
	addLink(multiply, 0, material, 2);
	addLink(texture, 0, material, 0);

	hui::FlowGraphNode groupNode;

	groupNode.title = "Math";
	groupNode.isGroup = true;
	groupNode.position = { 320.0f, 100.0f };
	groupNode.groupSize = { 220.0f, 300.0f };
	graph.nodes.push_back(groupNode);
}

void drawFlowGraphWindow(LevelEditorState& state)
{
	if (!state.flowGraphInitialized)
	{
		state.flowGraphInitialized = true;
		editorInitFlowGraph(state);
	}

	if (hui::button("Add Node##flowgraph"))
	{
		editorAddFlowGraphNode(state);
		hui::forceRepaint();
	}

	hui::sameLine();

	if (hui::button("Reset##flowgraph"))
	{
		editorInitFlowGraph(state);
		hui::forceRepaint();
	}

	hui::sameLine();

	if (hui::button(state.flowGraphState.flowAnimationPlaying ? "Stop##flowgraph" : "Play##flowgraph"))
	{
		state.flowGraphState.flowAnimationPlaying = !state.flowGraphState.flowAnimationPlaying;

		if (state.flowGraphState.flowAnimationPlaying)
			state.flowGraphState.flowAnimationTime = 0.0f;

		hui::forceRepaint();
	}

	hui::tooltip(state.flowGraphState.flowAnimationPlaying ? "Stop the flow animation" : "Animate the flow along the connections");

	hui::sameLine();

	static const char* linkStyleItems[] = { "Curve", "Right Angle", "Diagonal" };
	i32 linkStyle = (i32)state.flowGraphState.linkStyle;

	hui::widgetSetNextWidth(130.0f / hui::scaleGet());

	if (hui::dropdown("##flowgraphLinkStyle", linkStyle, linkStyleItems, 3))
		state.flowGraphState.linkStyle = (hui::FlowGraphLinkStyle)linkStyle;

	hui::sameLine();

	hui::check("Snap##flowgraph", &state.flowGraphState.snapToGrid);

	hui::sameLine();

	if (hui::button("Fit All##flowgraph"))
		hui::flowgraphFitAll(&state.flowGraphState);

	hui::label("Drag nodes, drag slots to connect, drop on empty space or RMB click to create, RMB drags the view, wheel zooms.");

	hui::flowgraph("##levelEditorFlowgraph", &state.flowGraphState, 0.0f);
}

// the overlay toolbar callbacks take no user data, so this points at the
// editor state that drawViewport is currently using
static LevelEditorState* viewportToolbarState = nullptr;

static void viewportToolbarNew()
{
	if (viewportToolbarState)
		appendLog(*viewportToolbarState, LogEntry::Level::Info, "Toolbar: New");
}

static void viewportToolbarOpen()
{
	if (viewportToolbarState)
		appendLog(*viewportToolbarState, LogEntry::Level::Info, "Toolbar: Open");
}

static void viewportToolbarSave()
{
	if (viewportToolbarState)
		appendLog(*viewportToolbarState, LogEntry::Level::Info, "Toolbar: Save");
}

static void viewportToolbarUndo()
{
	if (viewportToolbarState)
		undoSceneOperation(*viewportToolbarState);
}

static void viewportToolbarRedo()
{
	if (viewportToolbarState)
		redoSceneOperation(*viewportToolbarState);
}

static void viewportToolbarResetView()
{
	if (!viewportToolbarState)
		return;

	viewportToolbarState->viewPan = 0;
	viewportToolbarState->viewZoom = 1.0f;
	hui::forceRepaint();
}

static void viewportToolbarCreate(const char* type)
{
	if (!viewportToolbarState)
		return;

	LevelEditorState& state = *viewportToolbarState;
	SceneSnapshot before = captureSceneSnapshot(state);

	char name[64];
	snprintf(name, sizeof(name), "%s_%u", type, state.newObjectCounter++);

	SceneObject* parent = state.roots.empty() ? nullptr : state.roots[0];
	SceneObject* obj = createObject(state, name, type, parent);

	selectSceneTreeSingle(state, obj);
	appendLog(state, LogEntry::Level::Info, std::string("Created '") + name + "'");

	char actionName[64];
	snprintf(actionName, sizeof(actionName), "Create '%s'", name);
	pushSceneHistory(state, actionName, std::move(before));

	hui::forceRepaint();
}

static void viewportToolbarAddEntity()
{
	viewportToolbarCreate("Entity");
}

static void viewportToolbarAddCamera()
{
	viewportToolbarCreate("Camera");
}

static void viewportToolbarAddLight()
{
	viewportToolbarCreate("Light");
}

static void viewportToolbarDelete()
{
	if (!viewportToolbarState)
		return;

	deleteSelectionUndoable(*viewportToolbarState);
	hui::forceRepaint();
}

void drawViewport(LevelEditorState& state)
{
	viewportToolbarState = &state;

	hui::Point mouse = hui::mouseGetPosition();

	// the overlay toolbars float above the viewport, so disable the viewport
	// widget while the mouse is over one to let the toolbar buttons take the
	// click; the rects come from the previous frame as they are only known
	// after the toolbars have been drawn
	bool overToolbar = hui::overlayToolbarContainsPoint(mouse - state.lastViewportOrigin);

	hui::widgetSetNextDisabled(overToolbar);
	hui::Rect vp = hui::viewportBegin("##levelViewport", 0);
	bool hovered = hui::widgetIsHovered();

	state.lastViewportOrigin = vp.topLeft();

	hui::renderSetFillStyle(hui::FillStyle(hui::Color::fromU8(28, 30, 36)));
	hui::renderDrawSolidRectangle(vp);

	const hui::InputEvent& ev = hui::inputEventGet();
	bool mouseDownNow = HUI_SERVICES.isMouseButtonDownNow && HUI_SERVICES.isMouseButtonDownNow(hui::MouseButton::Left);
	bool middleDownNow = HUI_SERVICES.isMouseButtonDownNow && HUI_SERVICES.isMouseButtonDownNow(hui::MouseButton::Middle);

	// middle-mouse drag pans the view
	if (hovered && !overToolbar && ev.type == hui::InputEvent::Type::MouseDown && ev.mouse.button == hui::MouseButton::Middle)
	{
		state.viewportPanning = true;
		state.viewportPanStartMouse = mouse;
		state.viewportPanStartValue = state.viewPan;
		hui::inputEventCancel();
	}

	if (state.viewportPanning)
	{
		if (!middleDownNow)
		{
			state.viewportPanning = false;
		}
		else
		{
			state.viewPan = state.viewportPanStartValue + (mouse - state.viewportPanStartMouse);
			hui::inputEventCancel();
			hui::forceRepaint();
		}
	}

	// mouse wheel zooms around the point under the cursor
	if (hovered && !overToolbar && !state.viewportPanning && ev.type == hui::InputEvent::Type::MouseWheel)
	{
		f32 wheel = ev.mouse.wheel.y;

		if (fabsf(wheel) > 0.0f)
		{
			f32 oldZoom = state.viewZoom;
			f32 newZoom = oldZoom * (1.0f + 0.1f * wheel);

			if (newZoom < 0.1f)
				newZoom = 0.1f;
			if (newZoom > 10.0f)
				newZoom = 10.0f;

			if (newZoom != oldZoom)
			{
				hui::Point origin = vp.center() + state.viewPan;
				f32 worldX = (mouse.x - origin.x) / oldZoom;
				f32 worldZ = (mouse.y - origin.y) / oldZoom;

				state.viewPan = mouse - vp.center() - hui::Point(worldX * newZoom, worldZ * newZoom);
				state.viewZoom = newZoom;
				hui::inputEventCancel();
				hui::forceRepaint();
			}
		}
	}

	hui::Point center = vp.center() + state.viewPan;
	f32 zoom = state.viewZoom;
	f32 gridStep = 40.0f * zoom;

	if (gridStep < 4.0f)
		gridStep = 4.0f;

	// ground grid
	if (state.gridVisible)
	{
		hui::renderSetLineStyle(hui::LineStyle(hui::Color::fromU8(52, 56, 66), 1.0f));

		f32 startX = center.x;

		while (startX - gridStep >= vp.left())
			startX -= gridStep;

		for (f32 x = startX; x <= vp.right(); x += gridStep)
			hui::renderDrawLine({ x, vp.top() }, { x, vp.bottom() });

		f32 startY = center.y;

		while (startY - gridStep >= vp.top())
			startY -= gridStep;

		for (f32 y = startY; y <= vp.bottom(); y += gridStep)
			hui::renderDrawLine({ vp.left(), y }, { vp.right(), y });
	}

	// world axes
	hui::renderSetLineStyle(hui::LineStyle(hui::Color::fromU8(150, 60, 60), 2.0f));
	hui::renderDrawLine({ vp.left(), center.y }, { vp.right(), center.y });

	hui::renderSetLineStyle(hui::LineStyle(hui::Color::fromU8(60, 150, 70), 2.0f));
	hui::renderDrawLine({ center.x, vp.top() }, { center.x, vp.bottom() });

	// drag and drop assets into the scene
	if (hovered && !overToolbar && hui::dragDropGetObjectType() == assetDragDropType)
	{
		u32 assetIndex = (u32)(uintptr_t)hui::dragDropGetObject();

		if (assetIndex < state.assets.size())
		{
			const AssetItem& asset = state.assets[assetIndex];

			if (strcmp(asset.type, "Mesh") == 0 || strcmp(asset.type, "Prefab") == 0)
			{
				hui::dragDropAllow();

				if (hui::dragDropDroppedOnWidget())
				{
					createObjectFromAsset(state, assetIndex, vp, zoom, mouse);
					hui::dragDropEnd();
					hui::forceRepaint();
				}
			}
		}
	}

	// selection and moving
	if (!hui::dragDropGetObject() && hovered && !overToolbar && !state.viewportPanning && ev.type == hui::InputEvent::Type::MouseDown && ev.mouse.button == hui::MouseButton::Left)
	{
		SceneObject* picked = pickSceneObject(state, vp, zoom, mouse);
		bool pickedAlreadySelected = picked && isObjectSelected(state, picked);

		if (!pickedAlreadySelected)
		{
			if (picked)
				setSceneSelection(state, { picked }, picked);
			else
				setSceneSelection(state, {}, nullptr);
		}
		else
		{
			// keep the multi-selection and make the clicked object the primary one
			setSceneSelection(state, sceneSelectionList(state), picked);
		}

		state.treeSelectionAnchor = picked;

		// Select and Move tools both allow dragging objects with the mouse
		if (picked && !picked->locked && (state.toolIndex == 0 || state.toolIndex == 1))
		{
			std::vector<SceneObject*> objectsToDrag;

			if (pickedAlreadySelected)
				objectsToDrag = sceneSelectionList(state);
			else
				objectsToDrag.push_back(picked);

			state.viewportDragItems.clear();
			state.viewportDragStartMouse = mouse;

			for (SceneObject* obj : objectsToDrag)
			{
				if (!obj || obj->locked)
					continue;

				ViewportDragItem item;
				item.object = obj;
				item.startPos[0] = obj->position[0];
				item.startPos[1] = obj->position[1];
				item.startPos[2] = obj->position[2];
				state.viewportDragItems.push_back(item);
			}

			state.viewportDragging = !state.viewportDragItems.empty();

			if (state.viewportDragging)
			{
				state.viewportDragSnapshot = captureSceneSnapshot(state);
				state.viewportDragSnapshotValid = true;
			}
		}
		else if (!picked && state.toolIndex == 0)
		{
			// drag on empty space with the Select tool -> marquee selection
			state.viewportRectSelecting = true;
			state.viewportRectStart = mouse;
			state.viewportRectEnd = mouse;
		}
	}

	if (state.viewportDragging)
	{
		if (!mouseDownNow)
		{
			bool moved = false;

			for (const ViewportDragItem& item : state.viewportDragItems)
			{
				if (item.object->position[0] != item.startPos[0]
					|| item.object->position[1] != item.startPos[1]
					|| item.object->position[2] != item.startPos[2])
				{
					moved = true;
					break;
				}
			}

			if (moved && state.viewportDragSnapshotValid)
				pushSceneHistory(state, state.viewportDragItems.size() > 1 ? "Move Objects" : "Move Object", std::move(state.viewportDragSnapshot));

			state.viewportDragSnapshotValid = false;
			state.viewportDragSnapshot = SceneSnapshot();
			state.viewportDragging = false;
			state.viewportDragItems.clear();
		}
		else
		{
			f32 dx = (mouse.x - state.viewportDragStartMouse.x) / zoom;
			f32 dz = (mouse.y - state.viewportDragStartMouse.y) / zoom;

			// free movement while dragging - no grid snapping
			for (const ViewportDragItem& item : state.viewportDragItems)
			{
				item.object->position[0] = item.startPos[0] + dx;
				item.object->position[2] = item.startPos[2] + dz;
			}
		}
	}

	if (state.viewportRectSelecting)
	{
		if (!mouseDownNow)
		{
			const hui::Rect rect = rectFromPoints(state.viewportRectStart, state.viewportRectEnd);
			std::vector<SceneObject*> objectsInRect;

			for (auto& objPtr : state.objects)
			{
				SceneObject* obj = objPtr.get();

				if (!obj->visible)
					continue;

				const hui::Point p = sceneWorldToView(vp, zoom, state.viewPan, obj->position[0], obj->position[2]);

				if (rect.contains(p))
					objectsInRect.push_back(obj);
			}

			setSceneSelection(state, objectsInRect, objectsInRect.empty() ? nullptr : objectsInRect.front());
			state.treeSelectionAnchor = state.selectedObject;
			state.viewportRectSelecting = false;
			hui::forceRepaint();
		}
		else
		{
			state.viewportRectEnd = mouse;
		}
	}

	// entities
	for (auto& objPtr : state.objects)
	{
		SceneObject* obj = objPtr.get();

		if (!obj->visible)
			continue;

		hui::Point p = sceneWorldToView(vp, zoom, state.viewPan, obj->position[0], obj->position[2]);
		bool selected = isObjectSelected(state, obj);

		// bounds used for the selection outline; a little larger than the object itself
		f32 outlinePad = 6.0f * hui::scaleGet();
		hui::Rect outline = { p.x - 12.0f - outlinePad, p.y - 12.0f - outlinePad,
			24.0f + 2.0f * outlinePad, 24.0f + 2.0f * outlinePad };

		if (strcmp(obj->type, "Light") == 0)
		{
			hui::renderSetFillStyle(hui::FillStyle(obj->color));
			hui::renderDrawSolidCircle(p, 8.0f, 16);

			hui::renderSetLineStyle(hui::LineStyle(hui::Color::white, 1.0f));
			hui::renderDrawLine({ p.x - 12, p.y }, { p.x + 12, p.y });
			hui::renderDrawLine({ p.x, p.y - 12 }, { p.x, p.y + 12 });
		}
		else if (strcmp(obj->type, "Camera") == 0)
		{
			hui::Point a = { p.x, p.y - 14 };
			hui::Point b = { p.x - 14, p.y + 12 };
			hui::Point c = { p.x + 14, p.y + 12 };

			hui::renderSetFillStyle(hui::FillStyle(obj->color));
			hui::renderDrawSolidTriangle(a, b, c);
		}
		else if (strcmp(obj->type, "Marker") == 0)
		{
			hui::renderSetLineStyle(hui::LineStyle(obj->color, 2.0f));
			hui::renderDrawLine({ p.x, p.y - 12 }, { p.x + 12, p.y });
			hui::renderDrawLine({ p.x + 12, p.y }, { p.x, p.y + 12 });
			hui::renderDrawLine({ p.x, p.y + 12 }, { p.x - 12, p.y });
			hui::renderDrawLine({ p.x - 12, p.y }, { p.x, p.y - 12 });
		}
		else
		{
			f32 half = 16.0f * obj->scale[0] * zoom;
			hui::Rect rc = { p.x - half, p.y - half, half * 2.0f, half * 2.0f };
			outline = { rc.x - outlinePad, rc.y - outlinePad,
				rc.width + 2.0f * outlinePad, rc.height + 2.0f * outlinePad };

			hui::renderSetFillStyle(hui::FillStyle(obj->color));
			hui::renderDrawSolidRectangle(rc);
			hui::renderSetLineStyle(hui::LineStyle(hui::Color::fromU8(20, 20, 24), 1.0f));
			hui::renderDrawRectangle(rc);
		}

		if (selected)
		{
			const hui::Color outlineColor = obj->locked ? hui::Color::red : hui::Color::orange;
			drawDashedRect(outline, outlineColor, 1.5f, 4.0f, 4.0f);
		}

		hui::renderSetColor(selected ? hui::Color::orange : hui::Color::lightGray);
		hui::renderDrawTextInBox(obj->name, { p.x - 60, p.y + 18, 120, 16 }, hui::HAlignType::Center, hui::VAlignType::Top);
	}

	if (state.viewportRectSelecting)
	{
		const hui::Rect marquee = rectFromPoints(state.viewportRectStart, state.viewportRectEnd);

		if (marquee.width > 0.5f || marquee.height > 0.5f)
		{
			hui::renderSetFillStyle(hui::FillStyle(hui::Color::fromU8(70, 140, 220, 40)));
			hui::renderDrawSolidRectangle(marquee);
			drawDashedRect(marquee, hui::Color::fromU8(120, 190, 255), 1.5f, 4.0f, 4.0f);
		}
	}

	// status overlay
	const char* toolName = "Select";

	if (state.toolIndex == 1)
		toolName = "Move";
	else if (state.toolIndex == 2)
		toolName = "Rotate";
	else if (state.toolIndex == 3)
		toolName = "Scale";

	char selectionText[128];
	u32 selectionCount = sceneSelectionCount(state);

	if (selectionCount > 1)
		snprintf(selectionText, sizeof(selectionText), "%u selected", selectionCount);
	else
		snprintf(selectionText, sizeof(selectionText), "%s", state.selectedObject ? state.selectedObject->name : "no selection");

	char status[192];
	snprintf(status, sizeof(status), "Objects: %u    Zoom: %.2fx    Tool: %s    %s    %s    Wheel: zoom    MMB: pan",
		(u32)state.objects.size(), state.viewZoom,
		toolName,
		state.snapEnabled ? "SNAP ON" : "SNAP OFF",
		selectionText);

	hui::renderSetColor(hui::Color::fromU8(190, 195, 205));

	// keep the status text clear of the docked and floating toolbars: above the
	// bottom strip and between the left and right strips
	f32 overlayThickness = hui::contextGetSettings().overlayToolbars.defaultThickness * hui::scaleGet();
	hui::Rect leftDock = hui::overlayToolbarGetDockZoneRect(vp, hui::OverlayDockZone::LeftToolbar, overlayThickness);
	hui::Rect rightDock = hui::overlayToolbarGetDockZoneRect(vp, hui::OverlayDockZone::RightToolbar, overlayThickness);
	hui::Rect bottomDock = hui::overlayToolbarGetDockZoneRect(vp, hui::OverlayDockZone::BottomToolbar, overlayThickness);
	hui::Rect statusRect = {
		leftDock.right() + 10.0f * hui::scaleGet(),
		bottomDock.y - 26.0f * hui::scaleGet(),
		(std::max)(rightDock.x - leftDock.right() - 20.0f * hui::scaleGet(), 0.0f),
		20.0f * hui::scaleGet()
	};

	hui::renderDrawTextInBox(status, statusRect, hui::HAlignType::Left, hui::VAlignType::Top);

	// overlay toolbars, they float above the scene and can be docked on any edge
	// by dragging their grip
	hui::overlayToolbarsBegin(vp);

	// keep the tool toggles in sync with the tool selected in the main toolbar
	state.viewportToolSelect = state.toolIndex == 0;
	state.viewportToolMove = state.toolIndex == 1;
	state.viewportToolRotate = state.toolIndex == 2;
	state.viewportToolScale = state.toolIndex == 3;

	bool toolSelectBefore = state.viewportToolSelect;
	bool toolMoveBefore = state.viewportToolMove;
	bool toolRotateBefore = state.viewportToolRotate;
	bool toolScaleBefore = state.viewportToolScale;

	if (hui::overlayToolbarBegin("levelViewportMainToolbar", "Main", hui::OverlayDockZone::TopToolbar, hui::OverlayToolbarLayout::Horizontal))
	{
		hui::overlayToolbarGrip();
		hui::overlayToolbarButton("new", "", state.iconNew, viewportToolbarNew, "New Scene");
		hui::overlayToolbarButton("open", "", state.iconOpen, viewportToolbarOpen, "Open Scene");
		hui::overlayToolbarButton("save", "", state.iconSave, viewportToolbarSave, "Save");
		hui::overlayToolbarSeparator();
		hui::overlayToolbarButton("undo", "", state.iconUndo, viewportToolbarUndo, "Undo");
		hui::overlayToolbarButton("redo", "", state.iconRedo, viewportToolbarRedo, "Redo");
		hui::overlayToolbarSeparator();
		hui::overlayToolbarToggle("play", "", state.iconPlay, state.iconStop, &state.playing, nullptr, "Play / stop the scene");
		hui::overlayToolbarSeparator();
		hui::overlayToolbarToggle("selectTool", "", state.iconSelectTool, 0, &state.viewportToolSelect, nullptr, "Select tool");
		hui::overlayToolbarToggle("moveTool", "", state.iconMoveTool, 0, &state.viewportToolMove, nullptr, "Move tool");
		hui::overlayToolbarToggle("rotateTool", "", state.iconRotateTool, 0, &state.viewportToolRotate, nullptr, "Rotate tool");
		hui::overlayToolbarToggle("scaleTool", "", state.iconScaleTool, 0, &state.viewportToolScale, nullptr, "Scale tool");
		hui::overlayToolbarEnd();
	}

	if (hui::overlayToolbarBegin("levelViewportToolsToolbar", "Tools", hui::OverlayDockZone::LeftToolbar, hui::OverlayToolbarLayout::Vertical))
	{
		hui::overlayToolbarGrip();
		hui::overlayToolbarButton("fit", "", state.iconFit, viewportToolbarResetView, "Reset the view");
		hui::overlayToolbarSeparator();
		hui::overlayToolbarToggle("grid", "", state.iconGridOff, state.iconGridOn, &state.gridVisible, nullptr, "Show the grid");
		hui::overlayToolbarToggle("snap", "", state.iconSnap, state.iconSnap, &state.snapEnabled, nullptr, "Snap to the grid");
		hui::overlayToolbarEnd();
	}

	if (hui::overlayToolbarBegin("levelViewportCreateToolbar", "Create", hui::OverlayDockZone::Floating, hui::OverlayToolbarLayout::Panel))
	{
		hui::overlayToolbarGrip();
		hui::overlayToolbarSetFloatingPosition(state.viewportCreateToolbarPos);
		hui::overlayToolbarButton("addEntity", "Entity", state.iconNew, viewportToolbarAddEntity, "Add an empty entity");
		hui::overlayToolbarButton("addCamera", "Camera", state.iconCamera, viewportToolbarAddCamera, "Add a camera");
		hui::overlayToolbarButton("addLight", "Light", state.iconLight, viewportToolbarAddLight, "Add a light");
		hui::overlayToolbarSeparator();
		hui::overlayToolbarButton("delete", "Delete", state.iconDelete, viewportToolbarDelete, "Delete the selection");
		state.viewportCreateToolbarPos = hui::overlayToolbarGetFloatingPosition();
		hui::overlayToolbarEnd();
	}

	hui::overlayToolbarsEnd();

	// a tool toggle click activates that tool, the toggles are re-synced next frame
	if (toolSelectBefore != state.viewportToolSelect && state.viewportToolSelect)
		state.toolIndex = 0;
	else if (toolMoveBefore != state.viewportToolMove && state.viewportToolMove)
		state.toolIndex = 1;
	else if (toolRotateBefore != state.viewportToolRotate && state.viewportToolRotate)
		state.toolIndex = 2;
	else if (toolScaleBefore != state.viewportToolScale && state.viewportToolScale)
		state.toolIndex = 3;

	hui::viewportEnd();
}

static void drawAssetFolderTree(LevelEditorState& state, i32 parent)
{
	f32 scale = hui::scaleGet();

	for (u32 i = 0; i < LevelEditorState::folderCount; i++)
	{
		if (state.folderParents[i] != parent)
			continue;

		// leading spaces reserve room for the folder icon drawn over the label
		char label[128];
		snprintf(label, sizeof(label), "      %s", state.folders[i]);

		hui::idPush((void*)(uintptr_t)(i + 1));

		bool hasChildren = false;

		for (u32 j = 0; j < LevelEditorState::folderCount; j++)
		{
			if (state.folderParents[j] == (i32)i)
			{
				hasChildren = true;
				break;
			}
		}

		bool expanded = hui::treeNodeBegin(
			label,
			&state.folderExpanded[i],
			i == state.selectedFolder ? hui::SelectableFlags::Selected : hui::SelectableFlags::Normal,
			hasChildren ? hui::TreeNodeFlags::Normal : hui::TreeNodeFlags::NoArrow);

		hui::Rect labelRect = hui::widgetGetRect();
		f32 iconSize = 14.0f * scale;
		hui::HImage folderIcon = materialIcon(state.folderExpanded[i] ? "folder_open" : "folder");

		if (folderIcon)
		{
			hui::renderSetColor(themeLabelTextColor());
			hui::renderDrawStretchedImage(folderIcon,
				{
					labelRect.x + 2.0f * scale,
					labelRect.y + (labelRect.height - iconSize) * 0.5f,
					iconSize,
					iconSize
				});
		}

		if (hui::widgetIsClicked())
		{
			state.selectedFolder = i;
			std::fill(state.assetSelected.begin(), state.assetSelected.end(), false);
			state.assetSelectionAnchor = -1;
		}

		if (expanded)
		{
			drawAssetFolderTree(state, (i32)i);
			hui::treeNodeEnd();
		}

		hui::idPop();
	}
}

void drawAssetBrowser(LevelEditorState& state)
{
	// reveal the asset the reference editor asked for and select it
	if (state.assetJumpIndex >= 0)
		revealAssetInBrowser(state, (u32)state.assetJumpIndex);

	u32 selectedCount = 0;
	i32 lastSelected = -1;

	for (u32 i = 0; i < state.assetSelected.size(); i++)
	{
		if (state.assetSelected[i])
		{
			selectedCount++;
			lastSelected = (i32)i;
		}
	}

	std::string path = "/ Content / Assets";

	if (state.selectedFolder < LevelEditorState::folderCount)
		path += " / " + std::string(state.folders[state.selectedFolder]);

	if (selectedCount == 1 && lastSelected >= 0 && (u32)lastSelected < state.assets.size())
		path += " / " + state.assets[lastSelected].name;
	else if (selectedCount > 1)
		path += " / (" + std::to_string(selectedCount) + " selected)";

	labelAndFilter(path.c_str(), themeLabelTextColor(), "##assetFilter", state.assetFilter, 128, "Filter assets...");

	hui::line();

	hui::Rect client = hui::windowGetClientRect();
	hui::Point cursor = hui::widgetGetPosition();

	f32 paneHeight = client.bottom() - cursor.y - 10.0f;

	if (paneHeight < 60.0f)
		paneHeight = 60.0f;

	const hui::InputEvent& ev = hui::inputEventGet();
	hui::Point mouse = hui::mouseGetPosition();
	bool leftDownNow = HUI_SERVICES.isMouseButtonDownNow && HUI_SERVICES.isMouseButtonDownNow(hui::MouseButton::Left);
	f32 uiScale = hui::scaleGet();
	f32 splitterWidth = 6.0f * uiScale;
	f32 minLeftWidth = 90.0f * uiScale;
	f32 maxLeftWidth = (std::max)(minLeftWidth, client.right() - cursor.x - 220.0f * uiScale);
	f32 leftWidth = state.assetFolderWidth * uiScale;
	leftWidth = (std::max)(minLeftWidth, (std::min)(leftWidth, maxLeftWidth));
	hui::Rect splitterRect(cursor.x + leftWidth - splitterWidth * 0.5f, cursor.y, splitterWidth, paneHeight);
	bool splitterHovered = splitterRect.contains(mouse);

	if (ev.type == hui::InputEvent::Type::MouseDown
		&& ev.mouse.button == hui::MouseButton::Left
		&& hui::layerIsActive()
		&& hui::windowIsMouseOver()
		&& splitterHovered)
	{
		state.assetFolderResizing = true;
		state.assetFolderResizeStartMouseX = mouse.x;
		state.assetFolderResizeStartWidth = state.assetFolderWidth;
	}

	if (state.assetFolderResizing)
	{
		if (leftDownNow)
		{
			f32 newWidth = state.assetFolderResizeStartWidth + (mouse.x - state.assetFolderResizeStartMouseX) / uiScale;
			newWidth = (std::max)(minLeftWidth / uiScale, (std::min)(newWidth, maxLeftWidth / uiScale));
			state.assetFolderWidth = newWidth;
			leftWidth = newWidth * uiScale;
			splitterRect.x = cursor.x + leftWidth - splitterWidth * 0.5f;
			splitterHovered = splitterRect.contains(mouse);
		}
		else
		{
			state.assetFolderResizing = false;
		}
	}

	f32 rightX = cursor.x + leftWidth + 8.0f;
	f32 rightWidth = client.right() - rightX - 10.0f;

	if (rightWidth < 40.0f)
		rightWidth = 40.0f;

	hui::paddingPush(hui::PaddingType::Layout, 0);

	// folders pane, drawn as a tree with a folder icon on every node
	hui::layoutBegin({ cursor.x, cursor.y, leftWidth, paneHeight });
	hui::scrollViewBegin("##assetFolderScroll", paneHeight, state.assetFolderScroll, hui::Point(0, 0), hui::ScrollViewFlags::NoHorizontalScroll);
	drawAssetFolderTree(state, -1);
	state.assetFolderScroll = hui::scrollViewEnd();
	hui::layoutEnd();

	// assets pane
	hui::layoutBegin({ rightX, cursor.y, rightWidth, paneHeight });

	std::vector<u32> visibleAssets;

	for (u32 i = 0; i < state.assets.size(); i++)
	{
		const AssetItem& asset = state.assets[i];

		if (asset.folder != state.selectedFolder)
			continue;

		if (!containsInsensitive(asset.name, state.assetFilter))
			continue;

		visibleAssets.push_back(i);
	}

	// scroll the grid so the jumped-to asset becomes visible
	if (state.assetJumpIndex >= 0)
	{
		auto jumpIter = std::find(visibleAssets.begin(), visibleAssets.end(), (u32)state.assetJumpIndex);

		if (jumpIter != visibleAssets.end())
		{
			f32 jumpScale = hui::scaleGet();
			f32 jumpSpacing = hui::sameLineSpacingGet() * jumpScale;
			f32 jumpButtonSize = 72.0f * jumpScale;
			f32 jumpCellWidth = jumpButtonSize + 18.0f * jumpScale;
			f32 jumpRowHeight = (72.0f + hui::widgetGetPadding().y * 2.0f) * jumpScale + 30.0f * jumpScale + jumpSpacing;
			f32 jumpAvailableWidth = (std::max)(rightWidth - 16.0f * jumpScale, 1.0f);
			u32 jumpColumns = (u32)(std::max)(1.0f, std::floor((jumpAvailableWidth + jumpSpacing) / (jumpCellWidth + jumpSpacing)));
			jumpColumns = (std::min)(jumpColumns, 4u);

			u32 jumpVisibleIndex = (u32)(jumpIter - visibleAssets.begin());
			u32 jumpRow = jumpVisibleIndex / jumpColumns;
			f32 jumpScrollY = (f32)jumpRow * jumpRowHeight - (paneHeight - jumpRowHeight) * 0.5f;
			state.assetScroll.y = (std::max)(jumpScrollY, 0.0f);
		}

		// apply the scroll for two frames: the first pass may be clamped by the
		// previous folder's scroll range, the second uses the freshly measured one
		if (state.assetJumpFrames > 0)
			state.assetJumpFrames--;

		if (state.assetJumpFrames <= 0)
			state.assetJumpIndex = -1;
	}

	hui::Rect assetsPaneRect(rightX, cursor.y, rightWidth, paneHeight);
	hui::Rect assetsSelectArea = assetsPaneRect;
	assetsSelectArea.width = (std::max)(assetsSelectArea.width - 16.0f * hui::scaleGet(), 1.0f);
	hui::scrollViewBegin("##assetScroll", paneHeight, state.assetScroll, hui::Point(0, 0), hui::ScrollViewFlags::NoHorizontalScroll);

	hui::Point contentStart = hui::widgetGetPosition();
	f32 scale = hui::scaleGet();
	f32 spacing = hui::sameLineSpacingGet() * scale;
	f32 buttonSize = 72.0f * scale;
	f32 buttonHeight = (72.0f + hui::widgetGetPadding().y * 2.0f) * scale;
	f32 labelHeight = 30.0f * scale;
	f32 rowHeight = buttonHeight + labelHeight + spacing;
	f32 availableWidth = hui::layoutGetSize().x;
	f32 cellWidth = buttonSize + 18.0f * scale;
	u32 columns = (u32)(std::max)(1.0f, std::floor((availableWidth + spacing) / (cellWidth + spacing)));
	columns = (std::min)(columns, 4u);

	u32 totalRows = (u32)((visibleAssets.size() + columns - 1) / columns);
	f32 scrollOffset = (std::max)(state.assetScroll.y, 0.0f);
	u32 firstRow = totalRows > 0 ? (u32)(std::max)((f32)0.0f, std::floor(scrollOffset / rowHeight) - 1.0f) : 0;
	u32 lastRow = (u32)(std::min)((f32)totalRows, std::ceil((scrollOffset + paneHeight) / rowHeight) + 1.0f);

	if (firstRow > totalRows)
		firstRow = totalRows;

	if (lastRow < firstRow)
		lastRow = firstRow;

	struct AssetCellRect
	{
		u32 assetIndex = 0;
		u32 visibleIndex = 0;
		hui::Rect rect;
		hui::Rect hitRect;
		hui::Rect labelRect;
	};

	std::vector<AssetCellRect> cellRects;
	cellRects.reserve((lastRow - firstRow) * columns);

	auto selectAsset = [&](u32 assetIndex, u32 visibleIndex)
	{
		const hui::InputEvent& ev = hui::inputEventGet();
		bool ctrl = hui::has(ev.mouse.modifiers, hui::KeyModifiers::Control);
		bool shift = hui::has(ev.mouse.modifiers, hui::KeyModifiers::Shift);

		if (shift && state.assetSelectionAnchor >= 0)
		{
			int anchorVisible = -1;
			int clickedVisible = (int)visibleIndex;

			for (u32 v = 0; v < visibleAssets.size(); v++)
			{
				if ((i32)visibleAssets[v] == state.assetSelectionAnchor)
				{
					anchorVisible = (int)v;
					break;
				}
			}

			if (anchorVisible >= 0)
			{
				int from = (std::min)(anchorVisible, clickedVisible);
				int to = (std::max)(anchorVisible, clickedVisible);

				if (!ctrl)
					std::fill(state.assetSelected.begin(), state.assetSelected.end(), false);

				for (int v = from; v <= to; v++)
				{
					u32 idx = visibleAssets[(u32)v];

					if (idx < state.assetSelected.size())
						state.assetSelected[idx] = true;
				}
			}
			else
			{
				if (!ctrl)
					std::fill(state.assetSelected.begin(), state.assetSelected.end(), false);

				if (assetIndex < state.assetSelected.size())
					state.assetSelected[assetIndex] = true;

				state.assetSelectionAnchor = (i32)assetIndex;
			}
		}
		else if (ctrl)
		{
			if (assetIndex < state.assetSelected.size())
				state.assetSelected[assetIndex] = !state.assetSelected[assetIndex];

			state.assetSelectionAnchor = (i32)assetIndex;
		}
		else
		{
			std::fill(state.assetSelected.begin(), state.assetSelected.end(), false);

			if (assetIndex < state.assetSelected.size())
				state.assetSelected[assetIndex] = true;

			state.assetSelectionAnchor = (i32)assetIndex;
		}
	};

	for (u32 row = firstRow; row < lastRow; row++)
	{
		for (u32 column = 0; column < columns; column++)
		{
			u32 visibleIndex = row * columns + column;

			if (visibleIndex >= visibleAssets.size())
				break;

			u32 i = visibleAssets[visibleIndex];
			const AssetItem& asset = state.assets[i];
			bool selected = (i < state.assetSelected.size()) ? state.assetSelected[i] : false;

			f32 cellX = contentStart.x + (f32)column * cellWidth;
			f32 cellY = contentStart.y + (f32)row * rowHeight;

			hui::Rect iconRect(cellX + (cellWidth - buttonSize) * 0.5f, cellY, buttonSize, buttonSize);
			hui::Rect labelRect(iconRect.x, iconRect.y + buttonHeight, iconRect.width, labelHeight);

			// no button body for assets, only a highlight behind the selected icon
			if (selected)
			{
				hui::renderSetColor(hui::Color::fromU8(0, 140, 195, 72));
				hui::renderDrawSolidRectangle(iconRect);
				hui::renderSetLineStyle(hui::LineStyle(hui::Color::fromU8(0, 140, 195, 220), 1.5f * scale));
				hui::renderDrawRectangle(iconRect);
				hui::renderSetLineStyle(hui::LineStyle(hui::Color::white, 1.0f));
				hui::renderSetColor(hui::Color::white);
			}

			hui::widgetPushPosition();
			hui::widgetSetPosition({ iconRect.x, iconRect.y });

			hui::idPush((u32)i);

			hui::widgetSetNextWidth(72.0f);

			if (hui::image(asset.thumb, 72.0f, hui::HAlignType::Center, hui::VAlignType::Center))
				selectAsset(i, visibleIndex);

			if (hui::dragDropWantsTo())
			{
				if (strcmp(asset.type, "Mesh") == 0 || strcmp(asset.type, "Prefab") == 0)
					hui::dragDropBegin(assetDragDropType, (void*)(uintptr_t)i);
				else if (strcmp(asset.type, "Material") == 0)
					hui::dragDropBegin(materialDragDropType, (void*)(uintptr_t)i);
			}

			hui::tooltip(asset.name.c_str());
			hui::idPop();

			hui::renderSetColor(themeLabelTextColor());
			hui::renderDrawTextInBox(asset.name.c_str(), labelRect, hui::HAlignType::Center, hui::VAlignType::Top);

			cellRects.push_back({
				i,
				visibleIndex,
				hui::Rect(cellX, cellY, cellWidth, rowHeight),
				hui::Rect(iconRect.x, iconRect.y, iconRect.width, buttonHeight + labelHeight),
				labelRect
			});
			hui::widgetPopPosition();
		}
	}

	hui::widgetSetPosition({ contentStart.x, contentStart.y + (f32)totalRows * rowHeight });

	bool overAsset = false;

	for (const AssetCellRect& cell : cellRects)
	{
		if (cell.hitRect.contains(mouse))
		{
			overAsset = true;
			break;
		}
	}

	if (ev.type == hui::InputEvent::Type::MouseUp
		&& ev.mouse.button == hui::MouseButton::Left
		&& !state.assetRectSelecting)
	{
		for (const AssetCellRect& cell : cellRects)
		{
			if (cell.labelRect.contains(mouse))
			{
				selectAsset(cell.assetIndex, cell.visibleIndex);
				break;
			}
		}
	}

	if (ev.type == hui::InputEvent::Type::MouseDown
		&& ev.mouse.button == hui::MouseButton::Left
		&& hui::layerIsActive()
		&& hui::windowIsMouseOver()
		&& assetsSelectArea.contains(mouse)
		&& !overAsset)
	{
		state.assetRectSelecting = true;
		state.assetRectStart = mouse;
		state.assetRectEnd = mouse;
		state.assetRectAdditive = hui::has(ev.mouse.modifiers, hui::KeyModifiers::Control);

		if (!state.assetRectAdditive)
			std::fill(state.assetSelected.begin(), state.assetSelected.end(), false);

		state.assetSelectionAnchor = -1;
	}

	if (state.assetRectSelecting)
	{
		state.assetRectEnd = mouse;

		f32 selX0 = (std::min)(state.assetRectStart.x, state.assetRectEnd.x);
		f32 selY0 = (std::min)(state.assetRectStart.y, state.assetRectEnd.y);
		f32 selW = std::fabs(state.assetRectEnd.x - state.assetRectStart.x);
		f32 selH = std::fabs(state.assetRectEnd.y - state.assetRectStart.y);

		if (!leftDownNow)
		{
			if (!state.assetRectAdditive)
				std::fill(state.assetSelected.begin(), state.assetSelected.end(), false);

			if (selW >= 4.0f * scale || selH >= 4.0f * scale)
			{
				hui::Rect selRect(selX0, selY0, selW, selH);
				i32 last = -1;

				for (const AssetCellRect& cell : cellRects)
				{
					if (!cell.rect.outside(selRect))
					{
						if (cell.assetIndex < state.assetSelected.size())
							state.assetSelected[cell.assetIndex] = true;

						last = (i32)cell.assetIndex;
					}
				}

				state.assetSelectionAnchor = last;
			}

			state.assetRectSelecting = false;
		}
		else
		{
			hui::renderSetColor(hui::Color::fromU8(90, 180, 255, 220));
			hui::renderDrawRectangle({ selX0, selY0, selW, selH });
		}
	}

	state.assetScroll = hui::scrollViewEnd();

	hui::layoutEnd();

	hui::Color splitterColor = (splitterHovered || state.assetFolderResizing)
		? hui::Color::fromU8(90, 180, 255, 255)
		: hui::Color::fromU8(80, 80, 90, 255);

	if (splitterHovered || state.assetFolderResizing)
		hui::mouseCursorSetType(hui::MouseCursorType::SizeWE);

	hui::renderSetLineStyle(hui::LineStyle(splitterColor, 2.0f * uiScale));
	hui::renderDrawLine({ cursor.x + leftWidth, cursor.y }, { cursor.x + leftWidth, cursor.y + paneHeight });
	hui::renderSetLineStyle(hui::LineStyle(hui::Color::white, 1.0f));

	hui::paddingPop(hui::PaddingType::Layout);
}

void drawGameButtonsWindow(LevelEditorState& state)
{
	hui::labelCustomColor("Game button style using themes/common/game_btn.png", themeLabelTextColor());
	hui::line();

	f32 viewHeight = hui::layoutGetRemainingHeight();

	if (viewHeight < 60.0f)
		viewHeight = 60.0f;

	hui::scrollViewBegin("##gameButtonsScroll", viewHeight, state.gameButtonsScroll, hui::Point(0, 0), hui::ScrollViewFlags::NoHorizontalScroll);

	static const char* labels[] = { "START GAME", "CONTINUE", "LEVEL SELECT", "OPTIONS", "CREDITS", "QUIT" };

	hui::widgetPushStyle(hui::WidgetType::Button, "game");

	f32 scale = hui::scaleGet();
	f32 buttonWidth = 280.0f;
	f32 buttonHeight = 64.0f;
	f32 layoutWidth = hui::layoutGetSize().x;
	f32 offsetX = (layoutWidth - buttonWidth * scale) * 0.5f;

	if (offsetX < 0.0f)
		offsetX = 0.0f;

	for (const char* label : labels)
	{
		hui::Point pos = hui::widgetGetPosition();
		hui::widgetSetPosition({ pos.x + offsetX, pos.y });
		hui::widgetSetNextWidth(buttonWidth);
		hui::widgetSetNextHeight(buttonHeight);

		if (hui::button(label))
			appendLog(state, LogEntry::Level::Info, (std::string("Game button: ") + label).c_str());

		hui::widgetSetPosition({ pos.x, hui::widgetGetPosition().y });
		hui::space(10.0f);
	}

	hui::widgetPopStyle();
	state.gameButtonsScroll = hui::scrollViewEnd();
}

void drawIconBrowser(LevelEditorState& state)
{
	bool darkTheme = themeUsesLightText();

	labelAndFilter("Click an icon to copy its name", themeLabelTextColor(), "##iconFilter", state.iconFilter, (u32)sizeof(state.iconFilter), "Filter icons...");
	hui::line();

	std::vector<const std::string*> visibleIcons;

	for (const std::string& name : materialIconNames)
	{
		if (!containsInsensitive(name, state.iconFilter))
			continue;

		visibleIcons.push_back(&name);
	}

	char countText[64];
	snprintf(countText, sizeof(countText), "%u icons", (u32)visibleIcons.size());
	hui::label(countText);
	hui::line();

	hui::Rect client = hui::windowGetClientRect();
	hui::Point cursor = hui::widgetGetPosition();
	f32 paneHeight = client.bottom() - cursor.y - 10.0f;

	if (paneHeight < 60.0f)
		paneHeight = 60.0f;

	hui::paddingPush(hui::PaddingType::Layout, 0);

	hui::scrollViewBegin("##iconBrowserScroll", paneHeight, state.iconBrowserScroll, hui::Point(0, 0), hui::ScrollViewFlags::NoHorizontalScroll);

	f32 scale = hui::scaleGet();
	f32 spacing = hui::sameLineSpacingGet() * scale;
	f32 cellWidth = 40.0f * scale + spacing;
	u32 columns = (u32)(std::max)(1.0f, std::floor((hui::layoutGetSize().x + spacing) / cellWidth));

	u32 totalRows = (u32)((visibleIcons.size() + columns - 1) / columns);
	f32 rowHeight = 40.0f * scale + spacing;
	f32 scrollOffset = (std::max)(state.iconBrowserScroll.y, 0.0f);
	u32 firstRow = totalRows > 0 ? (u32)(std::max)((f32)0.0f, std::floor(scrollOffset / rowHeight) - 1.0f) : 0;
	u32 lastRow = (u32)(std::min)((f32)totalRows, std::ceil((scrollOffset + paneHeight) / rowHeight) + 1.0f);
	hui::Point contentStart = hui::widgetGetPosition();

	for (u32 row = firstRow; row < lastRow; row++)
	{
		for (u32 column = 0; column < columns; column++)
		{
			u32 iconIndex = row * columns + column;

			if (iconIndex >= visibleIcons.size())
				break;

			const std::string* name = visibleIcons[iconIndex];

			hui::widgetPushPosition();
			hui::widgetSetPosition({ contentStart.x + column * cellWidth, contentStart.y + row * rowHeight });

			hui::idPush(name->c_str());

			hui::HImage icon = materialIcon(name->c_str());

			if (icon && hui::imageButton(icon, 40.0f, 40.0f))
			{
				if (hui::clipboardSetText(name->c_str()))
					appendLog(state, LogEntry::Level::Info, ("Copied icon name: " + *name).c_str());
			}

			// dark themes keep the dark preview tooltip; light themes use their
			// default tooltip background as-is
			hui::WidgetElementInfo tooltipBodyInfo;
			hui::themeGetWidgetElementInfo(hui::WidgetElementId::TooltipBody, hui::WidgetStateType::Normal, tooltipBodyInfo);
			const hui::Color originalTooltipColor = tooltipBodyInfo.color;

			if (darkTheme)
			{
				tooltipBodyInfo.color = hui::Color::fromU8(45, 45, 48);
				hui::themeSetWidgetElement(hui::themeGet(), hui::WidgetElementId::TooltipBody, hui::WidgetStateType::Normal, tooltipBodyInfo);
			}

			if (hui::customTooltipBegin(140.0f))
			{
				if (icon)
				{
					f32 s = hui::scaleGet();
					f32 iconSize = 48.0f * s;
					hui::Point iconPos = hui::widgetGetPosition();
					f32 layoutWidth = hui::layoutGetSize().x;
					iconPos.x += (layoutWidth - iconSize) * 0.5f;
					hui::renderSetColor(darkTheme ? hui::Color::white : hui::Color::black);
					hui::renderDrawStretchedImage(icon, { iconPos.x, iconPos.y, iconSize, iconSize });
					hui::space(48.0f);
				}
				hui::labelCustomColor(name->c_str(), hui::Color::white);
				hui::customTooltipEnd();
			}

			if (darkTheme)
			{
				tooltipBodyInfo.color = originalTooltipColor;
				hui::themeSetWidgetElement(hui::themeGet(), hui::WidgetElementId::TooltipBody, hui::WidgetStateType::Normal, tooltipBodyInfo);
			}

			hui::idPop();
			hui::widgetPopPosition();
		}
	}

	hui::widgetSetPosition({ contentStart.x, contentStart.y + totalRows * rowHeight });

	state.iconBrowserScroll = hui::scrollViewEnd();

	hui::paddingPop(hui::PaddingType::Layout);
}

void drawLogWindow(LevelEditorState& state)
{
	hui::Color labelTextColor = themeLabelTextColor();
	bool lightText = themeUsesLightText();
	u32 infoCount = 0;
	u32 warningCount = 0;
	u32 errorCount = 0;

	for (const LogEntry& entry : state.log)
	{
		if (entry.level == LogEntry::Level::Warning)
			warningCount++;
		else if (entry.level == LogEntry::Level::Error)
			errorCount++;
		else
			infoCount++;
	}

	hui::Color infoColor = themeLabelTextColor();
	hui::Color warningColor = lightText ? hui::Color::yellow : hui::Color::fromU8(150, 100, 0);
	hui::Color errorColor = lightText ? hui::Color::red : hui::Color::fromU8(170, 0, 0);

	bool clearClicked = hui::button("Clear");
	hui::Rect clearButtonRect = hui::widgetGetRect();

	if (clearClicked)
	{
		state.log.clear();
		state.logSelectionAnchor = -1;
	}

	hui::sameLine(0, 2);

	// match the clear button height so the dropdown arrow is not a tiny square
	f32 clearArrowHeight = clearButtonRect.height / hui::scaleGet();
	hui::imageButton(materialIcon("arrow_drop_down"), clearArrowHeight * 0.75f, clearArrowHeight);
	hui::sameLine(0, 4);

	if (hui::button("Collapse"))
		state.logCollapse = !state.logCollapse;

	hui::sameLine(0, 4);

	if (hui::button("Error Pause"))
		state.logErrorPause = !state.logErrorPause;

	hui::sameLine(0, 4);

	static const char* editorItems[] = { "Open C# Project", "Open Project Settings", "Open Editor Log" };
	hui::dropdown("##logEditorTarget", state.logEditorIndex, editorItems, 3);

	hui::sameLine(0, 6);
	hui::widgetSetNextWidth(0.35f);
	hui::textInput("##logSearch", state.logSearch, (u32)sizeof(state.logSearch), hui::TextInputFlags::None, "Search");

	hui::sameLine(0, 6);

	f32 countsWidth = 3.0f * 52.0f * hui::scaleGet();
	f32 countsX = hui::widgetGetPosition().x;
	f32 countsPad = (std::max)(hui::windowGetClientRect().right() - countsX - countsWidth, 0.0f);
	hui::space(countsPad / hui::scaleGet());

	auto logCount = [&](hui::HImage icon, u32 count, const hui::Color& color, bool& filter)
	{
		hui::Color iconColor = color;
		if (!filter)
			iconColor.a *= 0.35f;

		hui::tintPush(iconColor, hui::TintColorType::Text);
		if (hui::imageButton(icon, 16, 16))
			filter = !filter;
		hui::tintPop();

		hui::sameLine(0, 2);

		char countText[16];
		snprintf(countText, sizeof(countText), "%u", count);
		hui::labelCustomColor(countText, iconColor);
	};

	logCount(materialIcon("info"), infoCount, infoColor, state.logShowInfo);
	hui::sameLine(0, 8);
	logCount(materialIcon("warning"), warningCount, warningColor, state.logShowWarning);
	hui::sameLine(0, 8);
	logCount(materialIcon("error"), errorCount, errorColor, state.logShowError);

	hui::line();

	f32 viewHeight = hui::layoutGetRemainingHeight();
	if (viewHeight <= 0) viewHeight = 200.0f;
	hui::Point logViewTop = hui::widgetGetPosition();
	hui::scrollViewBegin("##logScroll", viewHeight, state.logScroll, hui::Point(0, 0), hui::ScrollViewFlags::NoBorder | hui::ScrollViewFlags::NoPadding | hui::ScrollViewFlags::NoHorizontalScroll);

	hui::Point contentStart = hui::widgetGetPosition();
	f32 logScale = hui::scaleGet();
	f32 logViewHeight = hui::layoutGetSize().y;
	f32 logScrollOffset = (std::max)(logViewTop.y - contentStart.y, 0.0f);

	std::vector<u32> visibleLogIndices;
	const LogEntry* lastVisibleEntry = nullptr;

	for (u32 i = 0; i < state.log.size(); i++)
	{
		const LogEntry& entry = state.log[i];

		if (entry.level == LogEntry::Level::Info && !state.logShowInfo)
			continue;

		if (entry.level == LogEntry::Level::Warning && !state.logShowWarning)
			continue;

		if (entry.level == LogEntry::Level::Error && !state.logShowError)
			continue;

		if (state.logSearch[0])
		{
			bool matches = containsInsensitive(entry.text, state.logSearch);

			for (const std::string& link : entry.links)
			{
				if (matches)
					break;

				matches = containsInsensitive(link, state.logSearch);
			}

			if (!matches)
				continue;
		}

		if (state.logCollapse && lastVisibleEntry
			&& lastVisibleEntry->level == entry.level
			&& lastVisibleEntry->text == entry.text)
			continue;

		visibleLogIndices.push_back(i);
		lastVisibleEntry = &entry;
	}

	auto drawLogContextMenu = [&]()
	{
		if (hui::contextMenuBegin())
		{
			bool anySelected = false;

			for (const LogEntry& entry : state.log)
			{
				if (entry.selected)
				{
					anySelected = true;
					break;
				}
			}

			hui::widgetPushDisabled(!anySelected);

			if (hui::menuItem("Copy", "Ctrl+C"))
				copySelectedLogEntries(state);

			hui::widgetPopDisabled();
			hui::contextMenuEnd();
		}
	};

	std::string clickedLogLink;

	// virtualize the rows: only the ones inside the viewport are submitted
	f32 logRowHeight = state.logRowHeight > 0.0f
		? state.logRowHeight
		: (hui::contextGetSettings().lineHeight > 0.0f ? hui::contextGetSettings().lineHeight : 16.0f) * logScale;
	u32 totalRows = (u32)visibleLogIndices.size();
	u32 firstRow = totalRows > 0
		? (u32)(std::max)(0.0f, std::floor(logScrollOffset / logRowHeight) - 1.0f)
		: 0;
	u32 lastRow = (u32)(std::min)((f32)totalRows, std::ceil((logScrollOffset + logViewHeight) / logRowHeight) + 1.0f);

	if (firstRow > totalRows)
		firstRow = totalRows;

	if (lastRow < firstRow)
		lastRow = firstRow;

	hui::widgetSetPosition({ contentStart.x, contentStart.y + (f32)firstRow * logRowHeight });

	f32 prevRowTop = 0.0f;
	bool havePrevRowTop = false;
	f32 tableTop = contentStart.y;

	// rows table, same column setup as the header so the dividers line up
	if (hui::tableBegin("##logTableBody", 2, 0, hui::TableFlags::BordersInner | hui::TableFlags::Stretch))
	{
		hui::tableColumnSetup(0, 80.0f, hui::TableColumnFlags::Fixed);
		hui::tableColumnSetup(1, 0.0f, hui::TableColumnFlags::Stretch);
		hui::tableCellPaddingPush(6.0f, 0.0f);
		tableTop = hui::widgetGetPosition().y;

		for (u32 visibleIndex = firstRow; visibleIndex < lastRow; visibleIndex++)
		{
			u32 i = visibleLogIndices[visibleIndex];
			LogEntry& entry = state.log[i];

			hui::tableRowNext();
			hui::idPush((u32)i);

			hui::Rect typeCellRect = hui::tableCellGetRect();
			f32 rowTop = typeCellRect.y;

			if (havePrevRowTop)
			{
				f32 rowPitch = rowTop - prevRowTop;

				if (rowPitch > 1.0f)
					state.logRowHeight = rowPitch;
			}

			prevRowTop = rowTop;
			havePrevRowTop = true;

			hui::Color highlight = hui::Color::fromU8(0, 140, 195, 255); // dark azure

			if (entry.selected)
			{
				hui::tableRowSetColor(highlight);
				hui::tableCellSetColor(highlight);
			}

			const char* typeName = "Info";
			hui::Color color = labelTextColor;

			if (entry.level == LogEntry::Level::Warning)
			{
				typeName = "Warning";
				color = lightText ? hui::Color::yellow : hui::Color::fromU8(150, 100, 0);
			}
			else if (entry.level == LogEntry::Level::Error)
			{
				typeName = "Error";
				color = lightText ? hui::Color::red : hui::Color::fromU8(170, 0, 0);
			}

			// force the label to span the whole cell so clicks anywhere on the row register,
			// not just on the text glyphs (labels otherwise shrink to text width)
			hui::widgetSetNextWidth((typeCellRect.width - 2.0f * hui::scaleGet()) / hui::scaleGet());
			hui::labelCustomColor(typeName, color);
			bool typeClicked = hui::widgetIsClicked();
			bool typeHovered = hui::widgetIsHovered();
			drawLogContextMenu();

			hui::tableCellNext();

			if (entry.selected)
				hui::tableCellSetColor(highlight);

			hui::Rect msgCellRect = hui::tableCellGetRect();
			const hui::Point mousePos = hui::mouseGetPosition();
			const hui::InputEvent& mouseEv = hui::inputEventGet();
			bool msgClicked = false;
			bool msgHovered = false;
			bool linkHovered = false;

			if (entry.links.empty())
			{
				// force the label to span the whole cell so clicks anywhere on the row register
				hui::widgetSetNextWidth((msgCellRect.width - 2.0f * hui::scaleGet()) / hui::scaleGet());
				hui::labelCustomColor(entry.text.c_str(), labelTextColor);
				msgClicked = hui::widgetIsClicked();
				msgHovered = hui::widgetIsHovered();
			}
			else
			{
				// use the natural width so the links can follow the message on the same line
				hui::labelCustomColor(entry.text.c_str(), labelTextColor);
				msgClicked = hui::widgetIsClicked();
				msgHovered = hui::widgetIsHovered();

				hui::Rect labelRect = hui::widgetGetRect();
				hui::Point linkPos = { labelRect.right() + 6.0f * hui::scaleGet(), labelRect.y };

				for (u32 linkIndex = 0; linkIndex < (u32)entry.links.size(); linkIndex++)
				{
					const std::string& linkText = entry.links[linkIndex];

					hui::widgetPushPosition();
					hui::widgetSetPosition(linkPos);
					hui::widgetSetNextHeight(labelRect.height / hui::scaleGet());
					hui::idPush(linkIndex);

					if (hui::link(linkText.c_str()))
						clickedLogLink = linkText;

					hui::Rect linkRect = hui::widgetGetRect();
					linkHovered = linkHovered || linkRect.contains(mousePos);
					linkPos.x = linkRect.right() + 8.0f * hui::scaleGet();

					hui::idPop();
					hui::widgetPopPosition();
				}

				// links are narrow widgets, keep the rest of the message cell selectable
				msgClicked = msgClicked || (!linkHovered
					&& mouseEv.type == hui::InputEvent::Type::MouseDown
					&& mouseEv.mouse.button == hui::MouseButton::Left
					&& msgCellRect.contains(mousePos));
				msgHovered = msgHovered || msgCellRect.contains(mousePos);
			}

			drawLogContextMenu();

			const hui::InputEvent& ev = hui::inputEventGet();
			bool ctrl = hui::has(ev.mouse.modifiers, hui::KeyModifiers::Control);
			bool shift = hui::has(ev.mouse.modifiers, hui::KeyModifiers::Shift);

			if (typeClicked || msgClicked)
			{
				selectLogRow(state, visibleLogIndices, visibleIndex, i, ctrl, shift);
			}
			else if ((typeHovered || msgHovered)
				&& ev.type == hui::InputEvent::Type::MouseDown
				&& ev.mouse.button == hui::MouseButton::Right
				&& !entry.selected)
			{
				// right-clicking an already selected row keeps the multi-selection intact
				selectLogRow(state, visibleLogIndices, visibleIndex, i, false, false);
			}

			hui::idPop();
		}

		hui::tableEnd();
		hui::tableCellPaddingPop();
	}

	// report the full virtual height so the scrollbar covers every row
	hui::widgetSetPosition({ contentStart.x, tableTop + (f32)(totalRows - firstRow) * logRowHeight });

	hui::Point contentEnd = hui::widgetGetPosition();
	state.logScroll = hui::scrollViewEnd();

	// append after the rows are submitted so the log vector is not modified mid-draw
	if (!clickedLogLink.empty())
		appendLog(state, LogEntry::Level::Info, "Link clicked: " + clickedLogLink);

	f32 contentHeight = contentEnd.y - contentStart.y;
	f32 maxScroll = (std::max)(0.0f, contentHeight - logViewHeight);
	state.logAutoScroll = (state.logScroll.y >= maxScroll - 5.0f);
}

static bool loadAppState(LevelEditorState& state)
{
	std::ifstream file(appStateFilename, std::ios::binary);

	if (!file)
		return false;

	Json::Value root;
	Json::CharReaderBuilder builder;
	std::string errors;

	if (!Json::parseFromStream(builder, file, &root, &errors))
		return false;

	state.themeIndex = root.get("themeIndex", state.themeIndex).asInt();
	state.uiScale = root.get("uiScale", (double)state.uiScale).asFloat();
	state.viewZoom = root.get("viewZoom", (double)state.viewZoom).asFloat();
	state.viewPan.x = root.get("viewPanX", (double)state.viewPan.x).asFloat();
	state.viewPan.y = root.get("viewPanY", (double)state.viewPan.y).asFloat();
	state.toolIndex = root.get("toolIndex", state.toolIndex).asInt();
	state.gridVisible = root.get("gridVisible", state.gridVisible).asBool();
	state.snapEnabled = root.get("snapEnabled", state.snapEnabled).asBool();
	state.assetFolderWidth = root.get("assetFolderWidth", (double)state.assetFolderWidth).asFloat();
	state.logShowInfo = root.get("logShowInfo", state.logShowInfo).asBool();
	state.logShowWarning = root.get("logShowWarning", state.logShowWarning).asBool();
	state.logShowError = root.get("logShowError", state.logShowError).asBool();
	state.logCollapse = root.get("logCollapse", state.logCollapse).asBool();
	state.logErrorPause = root.get("logErrorPause", state.logErrorPause).asBool();
	state.languageCode = root.get("language", state.languageCode).asString();

	if (root.isMember("dockingSlots"))
	{
		// a layout saved on a platform with native windows falls back to the in-window
		// style when the current platform cannot position its own windows
		bool nativeWindowsStyle = !root["dockingSlots"].asBool()
			&& hui::contextGetSettings().platformDesktopCoordinates;
		hui::contextGetSettings().dockingStyle = nativeWindowsStyle
			? hui::DockingGuidesStyle::NativeWindows
			: hui::DockingGuidesStyle::InsideNativeWindows;
	}

	if (root.isMember("fpsThrottle"))
		hui::contextGetSettings().fpsThrottleEnable = root["fpsThrottle"].asBool();

	if (state.themeIndex < 0)
		state.themeIndex = 0;
	else if (state.themeIndex >= (i32)editorThemeCount)
		state.themeIndex = (i32)editorThemeCount - 1;

	if (state.uiScale <= 0.0f)
		state.uiScale = 1.0f;

	if (state.viewZoom <= 0.0f)
		state.viewZoom = 1.0f;

	if (state.toolIndex < 0 || state.toolIndex > 3)
		state.toolIndex = 0;

	return true;
}

static void saveAppState(const LevelEditorState& state)
{
	Json::Value root;
	root["themeIndex"] = state.themeIndex;
	root["uiScale"] = (double)state.uiScale;
	root["viewZoom"] = (double)state.viewZoom;
	root["viewPanX"] = (double)state.viewPan.x;
	root["viewPanY"] = (double)state.viewPan.y;
	root["toolIndex"] = state.toolIndex;
	root["gridVisible"] = state.gridVisible;
	root["snapEnabled"] = state.snapEnabled;
	root["assetFolderWidth"] = (double)state.assetFolderWidth;
	root["dockingSlots"] = hui::contextGetSettings().dockingStyle == hui::DockingGuidesStyle::InsideNativeWindows;
	root["fpsThrottle"] = hui::contextGetSettings().fpsThrottleEnable;
	root["logShowInfo"] = state.logShowInfo;
	root["logShowWarning"] = state.logShowWarning;
	root["logShowError"] = state.logShowError;
	root["logCollapse"] = state.logCollapse;
	root["logErrorPause"] = state.logErrorPause;
	root["language"] = state.languageCode;

	Json::StreamWriterBuilder builder;
	builder["indentation"] = "  ";

	std::string text = Json::writeString(builder, root);
	std::ofstream file(appStateFilename, std::ios::binary);

	if (file)
		file.write(text.c_str(), (std::streamsize)text.size());
}

int main(int argc, char** args)
{
	horusExamples::makeProcessDpiAware();

	// initialize SDL input provider
	hui::Sdl3InitParams sdlParams;

	sdlParams.vSync = true;
#ifdef _LINUX
	// prefer the x11 driver so floating dock windows can position themselves and
	// read the global cursor on wayland sessions too (through xwayland), with a
	// wayland fallback when x11/xwayland is not available
	sdlParams.videoDriverHint = "x11,wayland";
#endif
	//sdlParams.gfxApi = hui::Sdl3GfxApi::OpenGL;
	//sdlParams.gfxApi = hui::Sdl3GfxApi::DX11;
	//sdlParams.gfxApi = hui::Sdl3GfxApi::DX12;
	sdlParams.gfxApi = hui::Sdl3GfxApi::Vulkan;

	// setup a Horus UI context, with given service providers
	hui::Settings settings;

	settings.dockNodeSpacing = 3;
	settings.dockNodeResizeSplitterHitSize = 8;
	settings.fpsThrottleEnable = true;
	settings.historyMaxEntries = 50; // whole-scene snapshots are kept per object operation

	hui::initStdioFileIO(settings.services);
	hui::initFreetype(settings.services);
	hui::initSdl3(settings.services, sdlParams);
	hui::initStbRectPack(settings.services);
	hui::initUtf(settings.services);

	std::string gfxApiName;

	switch (sdlParams.gfxApi)
	{
	case hui::Sdl3GfxApi::OpenGL:
		gfxApiName = "OpenGL";
		hui::initOpenGL(settings.services);
		break;
#ifdef _WINDOWS
	case hui::Sdl3GfxApi::DX11:
		gfxApiName = "DX11";
		hui::initDx11(settings.services);
		break;
	case hui::Sdl3GfxApi::DX12:
		gfxApiName = "DX12";
		hui::initDx12(settings.services);
		break;
#endif
	case hui::Sdl3GfxApi::Vulkan:
		gfxApiName = "Vulkan";
		hui::initVulkan(settings.services);
		break;
	}

	auto huiContext = hui::contextCreate(settings);
	hui::contextSet(huiContext); // set as current context

	// create the main window (this will also create a graphics (GL/VK/D3D/etc.) context)
	auto mainWnd = hui::contextGetSettings().services.createWindow((std::string("Horus Example - Level Editor - ") + gfxApiName).c_str(), hui::NativeWindowFlags::Resizable, hui::NativeWindowState::Maximized, hui::Rect(0, 0, 1500, 850));

	// create a main dock node for the main window, so we can dock windows in there
	hui::DockNodeId mainDockNode = hui::dockNodeCreateRoot(mainWnd);

	// build the editor layout by splitting dock nodes around
	buildDefaultLayout(mainDockNode);

	LevelEditorState state;
	state.gameButtonsDocked = true; // the default layout already places it

	// restore per-session editor state (theme, scale, zoom, docking slots, ...)
	bool appStateLoaded = loadAppState(state);
	hui::scaleSet(state.uiScale);

	// load a theme
	const u32 errSize = 2048;
	char err[errSize] = { 0 };

	const char* initialThemePath = editorThemePaths[state.themeIndex];
	auto theme = initialThemePath
		? hui::loadThemeFromJson(initialThemePath, err, errSize)
		: hui::createBuiltinTheme(hui::contextGetSettings().defaultAtlasSize);

	if (!theme)
	{
		printf("Theme JSON error: %s\n", err);
		theme = hui::themeCreate(hui::contextGetSettings().defaultAtlasSize);

		// initialize all elements with white image
		hui::WidgetElementInfo defInfo;
		defInfo.image = hui::themeGetImage(theme, "__WHITEIMAGE__");
		defInfo.color = hui::Color::white;
		defInfo.textColor = hui::Color::white;

		for (u32 i = 0; i < (u32)hui::WidgetElementId::Count; i++)
		{
			for (u32 j = 0; j < (u32)hui::WidgetStateType::Count; j++)
			{
				hui::themeSetWidgetElement(theme, (hui::WidgetElementId)i, (hui::WidgetStateType)j, defInfo);
			}
		}
	}

	hui::themeSet(theme);

	if (!loadMaterialIconAtlas("../themes/icons/material_icons.png", "../themes/icons/material_icons.json", &materialIconNames))
		printf("Warning: could not load the Material icon atlas\n");

	loadThemeImages(state);
	setupGameButtonStyle();

	// load the translation files, then select the saved language or the first available one
	hui::translationLoadFolder(translationFolderPath);

	if (!applyLanguage(state, theme, state.languageCode.c_str()) && hui::translationGetLanguageCount() > 0)
	{
		state.languageCode = hui::translationGetLanguageCodeAt(0);
		applyLanguage(state, theme, state.languageCode.c_str());
	}

	// build the theme into the atlas after all images and language glyphs were added
	hui::themeBuild(theme);

	// the main menu window must be exactly as tall as the menu bar drawn inside it
	hui::WidgetElementInfo menuBarInfo;
	hui::themeGetWidgetElementInfo(hui::WidgetElementId::MenuBarBody, hui::WidgetStateType::Normal, menuBarInfo);

	hui::OpenGLTexture texAtlasGL;
#ifdef _WINDOWS
	hui::Dx11Texture texAtlasDX11;
	hui::Dx12Texture texAtlasDX12;
#endif
	hui::VulkanTexture texAtlasVK;

	auto uploadThemeAtlas = [&]()
	{
		switch (sdlParams.gfxApi)
		{
		case hui::Sdl3GfxApi::OpenGL:
			texAtlasGL.resize(hui::themeGetAtlasImageData().width, hui::themeGetAtlasImageData().height);
			texAtlasGL.updateData(hui::themeGetAtlasImageData().pixels);
			hui::themeSetAtlasTexture(texAtlasGL.getHandle());
			break;
#ifdef _WINDOWS
		case hui::Sdl3GfxApi::DX11:
			texAtlasDX11.resize(hui::themeGetAtlasImageData().width, hui::themeGetAtlasImageData().height);
			texAtlasDX11.updateData(hui::themeGetAtlasImageData().pixels);
			hui::themeSetAtlasTexture(texAtlasDX11.getHandle());
			break;
		case hui::Sdl3GfxApi::DX12:
			texAtlasDX12.resize(hui::themeGetAtlasImageData().width, hui::themeGetAtlasImageData().height);
			texAtlasDX12.updateData(hui::themeGetAtlasImageData().pixels);
			hui::themeSetAtlasTexture(texAtlasDX12.getHandle());
			break;
#endif
		case hui::Sdl3GfxApi::Vulkan:
			texAtlasVK.resize(hui::themeGetAtlasImageData().width, hui::themeGetAtlasImageData().height);
			texAtlasVK.updateData(hui::themeGetAtlasImageData().pixels);
			hui::themeSetAtlasTexture(texAtlasVK.getHandle());
			break;
		}
	};

	uploadThemeAtlas();

	if (appStateLoaded)
		hui::dockNodeLayoutRecalculate();

	buildDummyScene(state);
	buildDummyAssets(state);

	appendLog(state, LogEntry::Level::Info, "Level editor started");
	appendLog(state, LogEntry::Level::Info, "Loaded scene:", { "Blockout.level" });
	appendLog(state, LogEntry::Level::Info, "Open tool:", { "Project Settings" });
	appendLog(state, LogEntry::Level::Info, "Selected object:", { "SunLight" });
	appendLog(state, LogEntry::Level::Info, "Jump to:", { "main.cpp", "Inspector", "CityBlock" });
	appendLog(state, LogEntry::Level::Warning, "WARNING: 3 objects use deprecated LOD settings");

	if (appStateLoaded)
		appendLog(state, LogEntry::Level::Info, "App state restored");

	// restore the docking layout saved in the previous session, if there is one
	const char* layoutFilename = "docking_state.json";

	if (hui::dockingStateLoadFromFile(layoutFilename, levelEditorLayoutVersion))
	{
		appendLog(state, LogEntry::Level::Info, "Docking layout restored");

		// layouts saved before the dock area existed do not carry it
		if (!hui::dockNodeGetDockArea())
			hui::dockNodeSetDockAreaByWindow("viewport");

		// older layouts had a separate toolbar window, it is merged into the menu now
		hui::windowSetVisible("main_toolbar", false);

		// the one-time icon browser dock below must not override a layout that already
		// places it properly; if it ended up in the menu chrome node, redock it
		hui::WindowsDockingState loadedLayout;
		hui::dockingStateSaveInMemory(loadedLayout);
		state.iconBrowserDocked = layoutStateHasWindow(loadedLayout, "icon_browser")
			&& !layoutWindowsShareNode(loadedLayout, "icon_browser", "main_menu");
		state.gameButtonsDocked = layoutStateHasWindow(loadedLayout, "game_buttons")
			&& !layoutWindowsShareNode(loadedLayout, "game_buttons", "main_menu");
		state.flowGraphDocked = layoutStateHasWindow(loadedLayout, "flowgraph")
			&& !layoutWindowsShareNode(loadedLayout, "flowgraph", "main_menu");
	}
	else
	{
		// the default layout already places the flowgraph next to the viewport
		state.flowGraphDocked = true;
	}

	// sync the View menu toggles with the restored layout
	state.showViewport = hui::windowIsVisible("viewport");
	state.showFlowGraph = hui::windowIsVisible("flowgraph");
	state.showSceneTree = hui::windowIsVisible("scene_tree");
	state.showInspector = hui::windowIsVisible("inspector");
	state.showAssetBrowser = hui::windowIsVisible("asset_browser");
	state.showIconBrowser = hui::windowIsVisible("icon_browser");
	state.showGameButtons = hui::windowIsVisible("game_buttons");
	state.showLog = hui::windowIsVisible("log");

	bool exitNow = false;
	bool layoutSavedOnClose = false;

	while (!exitNow)
	{
		HUI_SERVICES.setCurrentWindow(mainWnd);
		HUI_SERVICES.clearBackbuffer({ 0.10f, 0.10f, 0.12f, 1 });

		hui::contextGetSettings().deltaTime = hui::getSdl3DeltaTime();

		f32 dt = hui::contextGetSettings().deltaTime;

		state.logTimer += dt;

		if (state.logTimer >= 1.75f)
		{
			state.logTimer = 0;
			appendNextDummyLog(state);
			hui::forceRepaint();
		}

		// get the events from SDL or whatever input provider is set, it will fill a queue of events
		hui::contextUpdate();

		auto eventCount = hui::inputEventGetCount();

		// the main frame rendering and input handling
		auto doFrame = [&](bool lastEventInQueue)
		{
			if (state.pendingThemeIndex >= 0)
			{
				i32 newThemeIndex = state.pendingThemeIndex;
				state.pendingThemeIndex = -1;

				if (newThemeIndex != state.themeIndex && newThemeIndex < (i32)editorThemeCount)
				{
					const char* newThemePath = editorThemePaths[newThemeIndex];
					hui::HTheme newTheme = newThemePath
						? hui::loadThemeFromJson(newThemePath, err, errSize)
						: hui::createBuiltinTheme(hui::contextGetSettings().defaultAtlasSize);

					if (newTheme)
					{
						auto oldTheme = hui::themeGet();
						hui::themeSet(newTheme);
						loadMaterialIconAtlas("../themes/icons/material_icons.png", "../themes/icons/material_icons.json", &materialIconNames);
						loadThemeImages(state);
						setupGameButtonStyle();
						applyLanguage(state, newTheme, state.languageCode.c_str());
						hui::themeBuild(newTheme);
						uploadThemeAtlas();

						hui::themeGetWidgetElementInfo(
							hui::WidgetElementId::MenuBarBody,
							hui::WidgetStateType::Normal,
							menuBarInfo);

						refreshAssetThumbnails(state);

						if (oldTheme && oldTheme != newTheme)
							hui::themeDestroy(oldTheme);

						hui::themeSet(newTheme);
						theme = newTheme;
						state.themeIndex = newThemeIndex;

						// the new theme may use different row heights
						state.logRowHeight = 0.0f;

						appendLog(state, LogEntry::Level::Info, (std::string("Theme changed to ") + editorThemeNames[newThemeIndex]).c_str());
					}
					else
					{
						appendLog(state, LogEntry::Level::Warning, "Failed to load the selected theme");
					}
				}
			}

			if (!state.pendingLanguageCode.empty())
			{
				std::string newLanguageCode = state.pendingLanguageCode;
				state.pendingLanguageCode.clear();

				if (applyLanguage(state, theme, newLanguageCode.c_str()))
				{
					// the menu font may have changed, so the new glyphs must be packed into the atlas
					hui::themeBuild(theme);
					uploadThemeAtlas();

					state.logRowHeight = 0.0f;

					hui::themeGetWidgetElementInfo(
						hui::WidgetElementId::MenuBarBody,
						hui::WidgetStateType::Normal,
						menuBarInfo);

					hui::dockNodeLayoutRecalculate();
					hui::forceRepaint();

					appendLog(state, LogEntry::Level::Info, (std::string("Language changed to ") + newLanguageCode).c_str());
				}
			}

			if (state.pendingUiScale > 0)
			{
				state.uiScale = state.pendingUiScale;
				state.pendingUiScale = 0;

				hui::scaleSet(state.uiScale);
				applyMenuLanguageFont(state, theme);
				hui::themeBuild(theme);
				uploadThemeAtlas();

				// row heights are in scaled pixels, the old measurement is stale
				state.logRowHeight = 0.0f;

				hui::themeGetWidgetElementInfo(
					hui::WidgetElementId::MenuBarBody,
					hui::WidgetStateType::Normal,
					menuBarInfo);

				// the fixed menu/toolbar window size is logical, so apply the new scale to the docking layout
				hui::dockNodeLayoutRecalculate();

				char scaleLog[64];
				snprintf(scaleLog, sizeof(scaleLog), "UI scale set to %.0f%%", state.uiScale * 100.0f);
				appendLog(state, LogEntry::Level::Info, scaleLog);
			}

			hui::frameBegin();
			hui::skipRenderingThisFrame(!lastEventInQueue);

			// the menu strip and toolbar share one dockable chrome window, without a tab bar
			hui::windowSetNextFlags(hui::WindowFlags::NoTab | hui::WindowFlags::NoResize | hui::WindowFlags::NoPadding);
			hui::windowSetNextSize(0, menuBarInfo.height + state.iconButtonSize);

			if (hui::windowBegin("main_menu", "Main Menu", nullptr, state.iconMenu))
			{
				drawMainMenu(state, exitNow);
				drawMainToolbar(state);
				hui::windowEnd();
			}

			if (hui::windowBegin("log", "Log", nullptr, state.iconLog))
			{
				drawLogWindow(state);
				hui::windowEnd();
			}

			if (hui::windowBegin("scene_tree", "Scene Tree", nullptr, state.iconTree))
			{
				drawSceneTree(state);
				hui::windowEnd();
			}

			if (hui::windowBegin("viewport", "Viewport", nullptr, state.iconViewport))
			{
				drawViewport(state);
				hui::windowEnd();
			}

			if (hui::windowBegin("flowgraph", "Flowgraph", nullptr, materialIcon("schema")))
			{
				drawFlowGraphWindow(state);
				hui::windowEnd();
			}

			if (hui::windowBegin("inspector", "Object Inspector", nullptr, state.iconInspector))
			{
				drawInspector(state);
				hui::windowEnd();
			}

			if (hui::windowBegin("asset_browser", "Asset Browser", nullptr, state.iconAssets))
			{
				drawAssetBrowser(state);
				hui::windowEnd();
			}

			if (hui::windowBegin("icon_browser", "Icon Browser", nullptr, materialIcon("search")))
			{
				drawIconBrowser(state);
				hui::windowEnd();
			}

			if (hui::windowBegin("game_buttons", "Game Buttons", nullptr, materialIcon("sports_esports")))
			{
				drawGameButtonsWindow(state);
				hui::windowEnd();
			}

			if (state.focusAssetBrowser)
			{
				state.focusAssetBrowser = false;
				hui::windowSetFocus("asset_browser");
				hui::forceRepaint();
			}

			hui::frameEnd();

			// a layout saved before the icon browser existed cannot place it, so dock it once
			if (!state.flowGraphDocked && hui::windowIsVisible("flowgraph"))
			{
				hui::windowDock("flowgraph", "viewport", hui::DockType::AsTab);
				state.flowGraphDocked = true;
			}

			if (!state.iconBrowserDocked && hui::windowIsVisible("icon_browser"))
			{
				hui::windowDock("icon_browser", "asset_browser", hui::DockType::Bottom);
				state.iconBrowserDocked = true;
			}

			if (!state.gameButtonsDocked && hui::windowIsVisible("game_buttons"))
			{
				hui::windowDock("game_buttons", "asset_browser", hui::DockType::AsTab);
				state.gameButtonsDocked = true;
			}

			// the layout save and load must happen outside the window pass
			if (state.saveLayoutRequested)
			{
				state.saveLayoutRequested = false;

				if (hui::dockingStateSaveToFile(layoutFilename, levelEditorLayoutVersion))
					appendLog(state, LogEntry::Level::Info, "Docking layout saved");
				else
					appendLog(state, LogEntry::Level::Warning, "Failed to save the docking layout");
			}

			if (state.loadLayoutRequested)
			{
				state.loadLayoutRequested = false;

				if (hui::dockingStateLoadFromFile(layoutFilename, levelEditorLayoutVersion))
				{
					appendLog(state, LogEntry::Level::Info, "Docking layout loaded");

					// layouts saved before the dock area existed do not carry it
					if (!hui::dockNodeGetDockArea())
						hui::dockNodeSetDockAreaByWindow("viewport");

					// older layouts had a separate toolbar window, it is merged into the menu now
					hui::windowSetVisible("main_toolbar", false);

					// sync the View menu toggles with the loaded layout
					state.showViewport = hui::windowIsVisible("viewport");
					state.showFlowGraph = hui::windowIsVisible("flowgraph");
					state.showSceneTree = hui::windowIsVisible("scene_tree");
					state.showInspector = hui::windowIsVisible("inspector");
					state.showAssetBrowser = hui::windowIsVisible("asset_browser");
					state.showIconBrowser = hui::windowIsVisible("icon_browser");
					state.showLog = hui::windowIsVisible("log");
				}
				else
				{
					appendLog(state, LogEntry::Level::Warning, "Docking layout is missing or older than this version, resetting to default");
					state.resetLayoutRequested = true;
				}
			}

			if (state.resetLayoutRequested)
			{
				state.resetLayoutRequested = false;

				static const char* layoutWindows[] = { "main_menu", "scene_tree", "inspector", "viewport", "flowgraph", "asset_browser", "icon_browser", "game_buttons", "log" };

				// show all the windows again, then apply the default layout state
				for (auto windowId : layoutWindows)
					hui::windowSetVisible(windowId, true);

				if (hui::dockingStateLoadFromMemory(buildDefaultLayoutState()))
				{
					// the default state already places both windows in the bottom
					// tab group, prevent the one-time docking pass from moving them
					state.iconBrowserDocked = true;
					state.gameButtonsDocked = true;
					state.flowGraphDocked = true;

					state.showSceneTree = true;
					state.showInspector = true;
					state.showAssetBrowser = true;
					state.showIconBrowser = true;
					state.showGameButtons = true;
					state.showLog = true;
					state.showViewport = true;
					state.showFlowGraph = true;

					appendLog(state, LogEntry::Level::Info, "Docking layout reset");
				}
			}

			if (lastEventInQueue)
				hui::present();
		};

		// if we have events, then go through all of them and call the frame render and input
		if (eventCount)
		{
			for (int i = 0; i < eventCount; i++)
			{
				hui::InputEvent ev = hui::inputEventGetAtIndex(i);
				hui::inputEventSet(ev);

				if (ev.type == hui::InputEvent::Type::WindowClose)
				{
					if (ev.window == mainWnd)
					{
						// frameBegin tears down the closed native window's docking
						// layout, so save it before the frame is drawn
						hui::dockingStateSaveToFile(layoutFilename, levelEditorLayoutVersion);
						layoutSavedOnClose = true;
						exitNow = true;
					}
				}
				else if (ev.type == hui::InputEvent::Type::Key && ev.key.down)
				{
					// copy selected log lines to clipboard
					if (ev.key.code == hui::KeyCode::C && hui::has(ev.key.modifiers, hui::KeyModifiers::Control))
						copySelectedLogEntries(state);
					else if (ev.key.code == hui::KeyCode::Z && hui::has(ev.key.modifiers, hui::KeyModifiers::Control))
						undoSceneOperation(state);
					else if (ev.key.code == hui::KeyCode::Y && hui::has(ev.key.modifiers, hui::KeyModifiers::Control))
						redoSceneOperation(state);
				}

				doFrame(i == eventCount - 1);
			}
		}
		else
		{
			doFrame(true);
		}
	}

	// remember the docking layout for the next session, unless the app was closed
	// with the OS close button, in which case it was saved before the teardown
	if (!layoutSavedOnClose)
		hui::dockingStateSaveToFile(layoutFilename, levelEditorLayoutVersion);

	saveAppState(state);

	hui::contextDestroy(huiContext);

	hui::shutdownStdioFileIO(settings.services);
	hui::shutdownFreetype(settings.services);
	hui::shutdownSdl3(settings.services);
	hui::shutdownStbRectPack(settings.services);
	hui::shutdownUtf(settings.services);

	switch (sdlParams.gfxApi)
	{
	case hui::Sdl3GfxApi::OpenGL:
		hui::shutdownOpenGL(settings.services);
		break;
#ifdef _WINDOWS
	case hui::Sdl3GfxApi::DX11:
		hui::shutdownDx11(settings.services);
		break;
	case hui::Sdl3GfxApi::DX12:
		hui::shutdownDx12(settings.services);
		break;
#endif
	case hui::Sdl3GfxApi::Vulkan:
		hui::shutdownVulkan(settings.services);
		break;
	}

	hui::shutdown();

	return 0;
}
