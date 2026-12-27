#include "json_docking_state.h"
#include <json/json.h>
#include <json/reader.h>
#include <json/writer.h>
#include <cstring>
#include <memory>
#include <utility>

namespace hui
{
static std::string readDockingStateFile(const char* path)
{
	auto& services = contextGetSettings().services;
	auto file = services.open(path, "rb");

	if (!file)
		return std::string();

	if (!services.seek(file, FileSeekMode::End, 0))
	{
		services.close(file);
		return std::string();
	}

	auto size = services.tell(file);

	if (size == 0 || size == (size_t)-1)
	{
		services.close(file);
		return std::string();
	}

	std::string text;

	if (!services.seek(file, FileSeekMode::Set, 0))
	{
		services.close(file);
		return std::string();
	}

	std::vector<char> buffer(size + 1, 0);

	if (services.read(file, buffer.data(), size) == size)
		text.assign(buffer.data(), size);

	services.close(file);

	return text;
}

static bool writeDockingStateFile(const char* path, const std::string& text)
{
	auto file = contextGetSettings().services.open(path, "wb");

	if (!file)
		return false;

	auto written = contextGetSettings().services.write(file, (void*)text.data(), text.size());

	contextGetSettings().services.close(file);

	return written == text.size();
}

static Json::Value rectToJson(const Rect& rect)
{
	Json::Value value(Json::arrayValue);

	value.append(rect.x);
	value.append(rect.y);
	value.append(rect.width);
	value.append(rect.height);

	return value;
}

static Rect rectFromJson(const Json::Value& value)
{
	Rect rect;

	if (value.isArray() && value.size() == 4)
		rect.set(value[0].asFloat(), value[1].asFloat(), value[2].asFloat(), value[3].asFloat());

	return rect;
}

static const char* dockNodeTypeToText(DockNodeType type)
{
	switch (type)
	{
	case DockNodeType::Tabs: return "tabs";
	case DockNodeType::Vertical: return "vertical";
	case DockNodeType::Horizontal: return "horizontal";
	default: return "none";
	}
}

static DockNodeType dockNodeTypeFromText(const std::string& text)
{
	if (text == "tabs") return DockNodeType::Tabs;
	if (text == "vertical") return DockNodeType::Vertical;
	if (text == "horizontal") return DockNodeType::Horizontal;

	return DockNodeType::None;
}

std::string dockingStateToJson(const WindowsDockingState& dockingState)
{
	Json::Value root;

	root["version"] = dockingState.version;

	Json::Value nativeWindows(Json::arrayValue);

	for (const auto& info : dockingState.nativeWindows)
	{
		Json::Value nativeWindow;

		nativeWindow["rect"] = rectToJson(info.rect);
		nativeWindow["floating"] = info.floating;
		nativeWindows.append(nativeWindow);
	}

	root["nativeWindows"] = nativeWindows;

	Json::Value dockNodes(Json::arrayValue);

	for (const auto& info : dockingState.dockNodes)
	{
		Json::Value node;

		node["parent"] = info.parentIndex;
		node["nativeWindow"] = info.nativeWindowIndex;
		node["type"] = dockNodeTypeToText(info.type);
		node["rect"] = rectToJson(info.rect);
		node["selectedTab"] = (Json::UInt)info.selectedTabIndex;

		Json::Value windows(Json::arrayValue);

		for (const auto& wndInfo : info.windows)
		{
			Json::Value wnd;

			wnd["id"] = wndInfo.id;
			wnd["title"] = wndInfo.title;
			wnd["flags"] = wndInfo.flags;
			windows.append(wnd);
		}

		node["windows"] = windows;
		dockNodes.append(node);
	}

	root["dockNodes"] = dockNodes;

	Json::Value closedWindows(Json::arrayValue);

	for (const auto& info : dockingState.closedWindows)
	{
		Json::Value closedWindow;

		closedWindow["id"] = info.id;
		closedWindow["rect"] = rectToJson(info.rect);
		closedWindow["parent"] = info.parentIndex;
		closedWindow["slotParent"] = info.slotParentIndex;
		closedWindow["slotIndex"] = info.slotIndex;
		closedWindow["slotVertical"] = info.slotVertical;
		closedWindow["slotFraction"] = info.slotFraction;
		closedWindow["slotFloating"] = info.slotFloating;
		closedWindows.append(closedWindow);
	}

	root["closedWindows"] = closedWindows;

	if (dockingState.dockAreaNodeIndex >= 0)
		root["dockArea"] = dockingState.dockAreaNodeIndex;

	Json::StreamWriterBuilder builder;

	builder["indentation"] = "\t";

	return Json::writeString(builder, root);
}

bool dockingStateFromJson(WindowsDockingState& dockingState, const char* json)
{
	if (!json)
		return false;

	try
	{
		Json::CharReaderBuilder builder;
		std::unique_ptr<Json::CharReader> reader(builder.newCharReader());
		Json::Value root;
		std::string errors;
		bool parsed = reader->parse(json, json + strlen(json), &root, &errors);

		if (!parsed || !root.isObject())
			return false;

		auto nativeWindows = root["nativeWindows"];
		auto dockNodes = root["dockNodes"];

		if (!nativeWindows.isArray() || !dockNodes.isArray())
			return false;

		WindowsDockingState loaded;
		loaded.version = root["version"].asUInt();

		for (const auto& nativeWindowValue : nativeWindows)
		{
			WindowsDockingState::NativeWindowInfo info;

			info.rect = rectFromJson(nativeWindowValue["rect"]);
			info.floating = nativeWindowValue["floating"].asBool();
			loaded.nativeWindows.push_back(info);
		}

		for (const auto& nodeValue : dockNodes)
		{
			WindowsDockingState::DockNodeInfo info;

			info.parentIndex = nodeValue["parent"].asInt();
			info.nativeWindowIndex = nodeValue["nativeWindow"].asInt();
			info.type = dockNodeTypeFromText(nodeValue["type"].asString());
			info.rect = rectFromJson(nodeValue["rect"]);
			info.selectedTabIndex = nodeValue["selectedTab"].asUInt();

			auto windows = nodeValue["windows"];

			if (windows.isArray())
			{
				for (const auto& wndValue : windows)
				{
					WindowsDockingState::WindowInfo wndInfo;

					wndInfo.id = wndValue["id"].asString();
					wndInfo.title = wndValue["title"].asString();
					wndInfo.flags = wndValue["flags"].asUInt();
					info.windows.push_back(wndInfo);
				}
			}

			loaded.dockNodes.push_back(info);
		}

		auto closedWindows = root["closedWindows"];

		if (closedWindows.isArray())
		{
			for (const auto& closedValue : closedWindows)
			{
				WindowsDockingState::ClosedWindowInfo info;

				info.id = closedValue["id"].asString();
				info.rect = rectFromJson(closedValue["rect"]);
				info.parentIndex = closedValue.get("parent", info.parentIndex).asInt();
				info.slotParentIndex = closedValue.get("slotParent", info.slotParentIndex).asInt();
				info.slotIndex = closedValue.get("slotIndex", info.slotIndex).asInt();
				info.slotVertical = closedValue.get("slotVertical", info.slotVertical).asBool();
				info.slotFraction = closedValue.get("slotFraction", info.slotFraction).asFloat();
				info.slotFloating = closedValue.get("slotFloating", info.slotFloating).asBool();
				loaded.closedWindows.push_back(info);
			}
		}

		if (root.isMember("dockArea"))
			loaded.dockAreaNodeIndex = root["dockArea"].asInt();

		if (loaded.nativeWindows.empty() || loaded.dockNodes.empty())
			return false;

		dockingState = std::move(loaded);
		return true;
	}

	catch (const Json::Exception&)
	{
		return false;
	}
}

bool dockingStateSaveToFile(const char* filename, u32 version)
{
	if (!filename || !*filename)
		return false;

	WindowsDockingState dockingState;

	dockingStateSaveInMemory(dockingState);
	dockingState.version = version;

	return writeDockingStateFile(filename, dockingStateToJson(dockingState));
}

bool dockingStateLoadFromFile(const char* filename, u32 minVersion)
{
	if (!filename || !*filename)
		return false;

	auto text = readDockingStateFile(filename);

	if (text.empty())
		return false;

	WindowsDockingState dockingState;

	if (!dockingStateFromJson(dockingState, text.c_str()))
		return false;

	if (dockingState.version < minVersion)
		return false;

	return dockingStateLoadFromMemory(dockingState);
}

}
