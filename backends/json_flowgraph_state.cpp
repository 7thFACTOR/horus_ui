#include "json_flowgraph_state.h"
#include <json/json.h>
#include <json/reader.h>
#include <json/writer.h>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace hui
{
static std::string readFlowGraphStateFile(const char* path)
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

static bool writeFlowGraphStateFile(const char* path, const std::string& text)
{
	auto file = contextGetSettings().services.open(path, "wb");

	if (!file)
		return false;

	auto written = contextGetSettings().services.write(file, (void*)text.data(), text.size());

	contextGetSettings().services.close(file);

	return written == text.size();
}

static Json::Value pointToJson(const Point& point)
{
	Json::Value value(Json::arrayValue);

	value.append(point.x);
	value.append(point.y);

	return value;
}

static Point pointFromJson(const Json::Value& value, const Point& fallback)
{
	if (!value.isArray() || value.size() != 2
		|| !value[0].isNumeric() || !value[1].isNumeric())
		return fallback;

	f32 x = value[0].asFloat();
	f32 y = value[1].asFloat();

	if (!std::isfinite(x) || !std::isfinite(y))
		return fallback;

	return { x, y };
}

static Json::Value colorToJson(const Color& color)
{
	Json::Value value(Json::arrayValue);

	value.append(color.r);
	value.append(color.g);
	value.append(color.b);
	value.append(color.a);

	return value;
}

static Color colorFromJson(const Json::Value& value, const Color& fallback)
{
	if (!value.isArray() || value.size() != 4
		|| !value[0].isNumeric() || !value[1].isNumeric()
		|| !value[2].isNumeric() || !value[3].isNumeric())
		return fallback;

	Color color{ value[0].asFloat(), value[1].asFloat(), value[2].asFloat(), value[3].asFloat() };

	if (!std::isfinite(color.r) || !std::isfinite(color.g)
		|| !std::isfinite(color.b) || !std::isfinite(color.a))
		return fallback;

	return color;
}

static const char* linkStyleToText(FlowGraphLinkStyle style)
{
	switch (style)
	{
	case FlowGraphLinkStyle::RightAngle: return "rightAngle";
	case FlowGraphLinkStyle::Diagonal: return "diagonal";
	default: return "curve";
	}
}

static FlowGraphLinkStyle linkStyleFromText(const std::string& text)
{
	if (text == "rightAngle")
		return FlowGraphLinkStyle::RightAngle;

	if (text == "diagonal")
		return FlowGraphLinkStyle::Diagonal;

	return FlowGraphLinkStyle::Curve;
}

static Json::Value slotToJson(const FlowGraphSlot& slot)
{
	Json::Value value;

	value["name"] = slot.name;
	value["type"] = (Json::UInt)slot.type;
	value["oneToOne"] = slot.oneToOne;

	return value;
}

static FlowGraphSlot slotFromJson(const Json::Value& value)
{
	FlowGraphSlot slot;

	if (!value.isObject())
		return slot;

	slot.name = value.get("name", "").asString();
	slot.type = value.get("type", 0u).asUInt();
	slot.oneToOne = value.get("oneToOne", slot.oneToOne).asBool();

	return slot;
}

static Json::Value nodeToJson(const FlowGraphNode& node)
{
	Json::Value value;

	value["title"] = node.title;
	value["position"] = pointToJson(node.position);
	value["isGroup"] = node.isGroup;
	value["collapsed"] = node.collapsed;
	value["groupSize"] = pointToJson(node.groupSize);
	value["previewHeight"] = node.previewHeight;

	Json::Value inputs(Json::arrayValue);

	for (const auto& input : node.inputs)
		inputs.append(slotToJson(input));

	value["inputs"] = inputs;

	Json::Value outputs(Json::arrayValue);

	for (const auto& output : node.outputs)
		outputs.append(slotToJson(output));

	value["outputs"] = outputs;

	return value;
}

static FlowGraphNode nodeFromJson(const Json::Value& value)
{
	FlowGraphNode node;

	if (!value.isObject())
		return node;

	node.title = value.get("title", "").asString();
	node.position = pointFromJson(value["position"], node.position);
	node.isGroup = value.get("isGroup", false).asBool();
	node.collapsed = value.get("collapsed", false).asBool();
	node.groupSize = pointFromJson(value["groupSize"], node.groupSize);

	if (value.isMember("previewHeight") && value["previewHeight"].isNumeric())
	{
		f32 previewHeight = value["previewHeight"].asFloat();

		if (std::isfinite(previewHeight) && previewHeight > 0.0f)
			node.previewHeight = previewHeight;
	}

	const auto& inputs = value["inputs"];

	if (inputs.isArray())
	{
		for (const auto& input : inputs)
			node.inputs.push_back(slotFromJson(input));
	}

	const auto& outputs = value["outputs"];

	if (outputs.isArray())
	{
		for (const auto& output : outputs)
			node.outputs.push_back(slotFromJson(output));
	}

	return node;
}

static Json::Value linkToJson(const FlowGraphLink& link)
{
	Json::Value value;

	value["fromNode"] = link.fromNode;
	value["fromSlot"] = link.fromSlot;
	value["toNode"] = link.toNode;
	value["toSlot"] = link.toSlot;

	return value;
}

static FlowGraphLink linkFromJson(const Json::Value& value)
{
	FlowGraphLink link;

	if (!value.isObject())
		return link;

	link.fromNode = value.get("fromNode", -1).asInt();
	link.fromSlot = value.get("fromSlot", 0).asInt();
	link.toNode = value.get("toNode", -1).asInt();
	link.toSlot = value.get("toSlot", 0).asInt();

	return link;
}

std::string flowGraphStateToJson(const FlowGraphState& state)
{
	Json::Value root;

	root["version"] = 1;
	root["pan"] = pointToJson(state.pan);
	root["zoom"] = state.zoom;
	root["snapToGrid"] = state.snapToGrid;
	root["signalOneToOne"] = state.signalOneToOne;
	root["linkStyle"] = linkStyleToText(state.linkStyle);

	Json::Value connectionRules(Json::arrayValue);

	for (const auto& rule : state.connectionRules)
	{
		Json::Value value;

		value["outputType"] = (Json::UInt)rule.outputType;
		value["inputType"] = (Json::UInt)rule.inputType;
		connectionRules.append(value);
	}

	root["connectionRules"] = connectionRules;

	Json::Value slotTypeColors(Json::arrayValue);

	for (const auto& slotTypeColor : state.slotTypeColors)
	{
		Json::Value value;

		value["type"] = (Json::UInt)slotTypeColor.type;
		value["color"] = colorToJson(slotTypeColor.color);
		slotTypeColors.append(value);
	}

	root["slotTypeColors"] = slotTypeColors;

	Json::Value nodes(Json::arrayValue);

	for (const auto& node : state.nodes)
		nodes.append(nodeToJson(node));

	root["nodes"] = nodes;

	Json::Value links(Json::arrayValue);

	for (const auto& link : state.links)
		links.append(linkToJson(link));

	root["links"] = links;

	Json::StreamWriterBuilder builder;

	builder["indentation"] = "\t";

	return Json::writeString(builder, root);
}

bool flowGraphStateFromJson(FlowGraphState& state, const char* json)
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

		FlowGraphState loaded = state;
		std::vector<FlowGraphNode> nodes = loaded.nodes;

		if (root.isMember("nodes"))
		{
			if (!root["nodes"].isArray())
				return false;

			nodes.clear();

			for (const auto& node : root["nodes"])
				nodes.push_back(nodeFromJson(node));
		}

		std::vector<FlowGraphLink> links = loaded.links;

		if (root.isMember("links"))
		{
			if (!root["links"].isArray())
				return false;

			links.clear();

			for (const auto& linkValue : root["links"])
			{
				FlowGraphLink link = linkFromJson(linkValue);

				if (link.fromNode < 0 || link.fromNode >= (i32)nodes.size()
					|| link.toNode < 0 || link.toNode >= (i32)nodes.size())
					continue;

				const auto& fromNode = nodes[link.fromNode];
				const auto& toNode = nodes[link.toNode];

				if (link.fromSlot < 0 || link.fromSlot >= (i32)fromNode.outputs.size()
					|| link.toSlot < 0 || link.toSlot >= (i32)toNode.inputs.size())
					continue;

				links.push_back(link);
			}
		}

		if (root.isMember("nodes") && !root.isMember("links"))
			links.clear();

		loaded.pan = pointFromJson(root["pan"], loaded.pan);

		if (root.isMember("zoom"))
		{
			f32 zoom = root["zoom"].asFloat();

			if (std::isfinite(zoom))
				loaded.zoom = (std::max)(0.001f, zoom);
		}

		loaded.snapToGrid = root.get("snapToGrid", loaded.snapToGrid).asBool();
		loaded.signalOneToOne = root.get("signalOneToOne", loaded.signalOneToOne).asBool();

		if (root.isMember("linkStyle"))
			loaded.linkStyle = linkStyleFromText(root["linkStyle"].asString());

		loaded.nodes = std::move(nodes);
		loaded.links = std::move(links);

		if (root.isMember("connectionRules"))
		{
			if (!root["connectionRules"].isArray())
				return false;

			loaded.connectionRules.clear();

			for (const auto& value : root["connectionRules"])
			{
				if (!value.isObject())
					return false;

				if (value.isMember("outputType") && !value["outputType"].isUInt())
					return false;

				if (value.isMember("inputType") && !value["inputType"].isUInt())
					return false;

				FlowGraphConnectionRule rule;

				rule.outputType = value.get("outputType", 0u).asUInt();
				rule.inputType = value.get("inputType", 0u).asUInt();
				loaded.connectionRules.push_back(rule);
			}
		}

		if (root.isMember("slotTypeColors"))
		{
			if (!root["slotTypeColors"].isArray())
				return false;

			loaded.slotTypeColors.clear();

			for (const auto& value : root["slotTypeColors"])
			{
				if (!value.isObject())
					return false;

				if (value.isMember("type") && !value["type"].isUInt())
					return false;

				if (value.isMember("color"))
				{
					const auto& color = value["color"];

					if (!color.isArray() || color.size() != 4)
						return false;

					for (Json::ArrayIndex i = 0; i < color.size(); i++)
					{
						if (!color[i].isNumeric())
							return false;
					}
				}

				FlowGraphSlotTypeColor slotTypeColor;

				slotTypeColor.type = value.get("type", 0u).asUInt();
				slotTypeColor.color = colorFromJson(value["color"], slotTypeColor.color);
				loaded.slotTypeColors.push_back(slotTypeColor);
			}
		}

		loaded.selectedNode = -1;
		loaded.selectedNodes.clear();
		loaded.flowAnimationPlaying = false;
		loaded.flowAnimationTime = 0.0f;

		state = std::move(loaded);
		return true;
	}

	catch (const Json::Exception&)
	{
		return false;
	}
}

bool flowGraphStateSaveToFile(const FlowGraphState& state, const char* filename)
{
	if (!filename)
		return false;

	return writeFlowGraphStateFile(filename, flowGraphStateToJson(state));
}

bool flowGraphStateLoadFromFile(FlowGraphState& state, const char* filename)
{
	if (!filename)
		return false;

	auto text = readFlowGraphStateFile(filename);

	if (text.empty())
		return false;

	return flowGraphStateFromJson(state, text.c_str());
}
}
