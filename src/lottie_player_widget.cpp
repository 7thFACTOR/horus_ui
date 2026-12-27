#include "context.h"
#include "theme.h"
#include "renderer.h"
#include "util.h"
#include <json/json.h>
#include <json/reader.h>
#include <algorithm>
#include <cfloat>
#include <cmath>
#include <fstream>
#include <initializer_list>
#include <iterator>
#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

namespace hui
{
static constexpr f32 lottiePi = 3.14159265358979323846f;
static constexpr f32 lottieDegToRad = lottiePi / 180.0f;
static constexpr f32 lottieCircleKappa = 0.55228474983079339840f;
static constexpr f32 lottieMinDistance = 0.0001f;
static constexpr u32 lottieMaxRenderDepth = 64;

struct Matrix2D
{
	f32 a = 1.0f, b = 0.0f, c = 0.0f, d = 1.0f, tx = 0.0f, ty = 0.0f;
};

static Matrix2D matIdentity()
{
	return { 1.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f };
}

static Matrix2D matTranslate(f32 x, f32 y)
{
	return { 1.0f, 0.0f, 0.0f, 1.0f, x, y };
}

static Matrix2D matScale(f32 sx, f32 sy)
{
	return { sx, 0.0f, 0.0f, sy, 0.0f, 0.0f };
}

static Matrix2D matRotate(f32 radians)
{
	f32 c = cosf(radians);
	f32 s = sinf(radians);

	return { c, s, -s, c, 0.0f, 0.0f };
}

static Matrix2D matMul(const Matrix2D& left, const Matrix2D& right)
{
	return {
		left.a * right.a + left.c * right.b,
		left.b * right.a + left.d * right.b,
		left.a * right.c + left.c * right.d,
		left.b * right.c + left.d * right.d,
		left.a * right.tx + left.c * right.ty + left.tx,
		left.b * right.tx + left.d * right.ty + left.ty
	};
}

static Point matApplyPoint(const Matrix2D& matrix, const Point& point)
{
	return {
		matrix.a * point.x + matrix.c * point.y + matrix.tx,
		matrix.b * point.x + matrix.d * point.y + matrix.ty
	};
}

static Point matApplyVector(const Matrix2D& matrix, const Point& vector)
{
	return {
		matrix.a * vector.x + matrix.c * vector.y,
		matrix.b * vector.x + matrix.d * vector.y
	};
}

static bool invertMatrix2D(const Matrix2D& matrix, Matrix2D& out)
{
	f32 det = matrix.a * matrix.d - matrix.b * matrix.c;

	if (fabsf(det) <= 0.000001f)
		return false;

	f32 invDet = 1.0f / det;

	out.a = matrix.d * invDet;
	out.b = -matrix.b * invDet;
	out.c = -matrix.c * invDet;
	out.d = matrix.a * invDet;
	out.tx = -(out.a * matrix.tx + out.c * matrix.ty);
	out.ty = -(out.b * matrix.tx + out.d * matrix.ty);
	return true;
}

static Matrix2D matSkew(f32 skewDegrees, f32 axisDegrees)
{
	if (fabsf(skewDegrees) <= lottieMinDistance)
		return matIdentity();

	// shear along the axis, matching the after effects skew transform
	f32 shear = tanf(skewDegrees * lottieDegToRad);
	f32 axis = axisDegrees * lottieDegToRad;
	Matrix2D shearMatrix = { 1.0f, 0.0f, shear, 1.0f, 0.0f, 0.0f };

	return matMul(matMul(matRotate(axis), shearMatrix), matRotate(-axis));
}

struct LottieBezierPath
{
	struct Vertex
	{
		Point point;
		Point inTangent;
		Point outTangent;
	};

	std::vector<Vertex> vertices;
	bool closed = false;
};

struct LottieKeyframe
{
	f32 time = 0.0f;
	std::vector<f32> startValue;
	std::vector<f32> endValue;
	std::vector<f32> spatialOut;
	std::vector<f32> spatialIn;
	std::vector<f32> outX, outY, inX, inY;
	bool hasStart = false;
	bool hasEnd = false;
	bool hold = false;
};

struct LottieProperty
{
	std::vector<f32> value;
	std::vector<LottieKeyframe> keyframes;
};

struct LottiePathKeyframe
{
	f32 time = 0.0f;
	LottieBezierPath startPath;
	LottieBezierPath endPath;
	std::vector<f32> outX, outY, inX, inY;
	bool hasStart = false;
	bool hasEnd = false;
	bool hold = false;
};

struct LottiePathProperty
{
	LottieBezierPath value;
	std::vector<LottiePathKeyframe> keyframes;
};

struct LottieGradientColorStop
{
	f32 position = 0.0f;
	Color color = Color::white;
};

struct LottieGradientAlphaStop
{
	f32 position = 0.0f;
	f32 alpha = 1.0f;
};

struct LottieGradient
{
	bool isRadial = false;
	LottieProperty start;
	LottieProperty end;
	LottieProperty opacity;
	std::vector<LottieGradientColorStop> colorStops;
	std::vector<LottieGradientAlphaStop> alphaStops;
	std::vector<f32> stopBreaks;
};

struct LottieTransform
{
	LottieProperty anchor;
	LottieProperty position;
	LottieProperty positionX;
	LottieProperty positionY;
	LottieProperty scale;
	LottieProperty rotation;
	LottieProperty opacity;
	LottieProperty skew;
	LottieProperty skewAxis;
	bool splitPosition = false;
};

struct LottieShapeItem
{
	enum class Type
	{
		Unknown,
		Group,
		Path,
		Rect,
		Ellipse,
		Star,
		Fill,
		Stroke,
		GradientFill,
		GradientStroke,
		Trim,
		Transform
	};

	Type type = Type::Unknown;
	std::string name;
	bool hidden = false;

	LottiePathProperty path;
	LottieProperty position;
	LottieProperty size;
	LottieProperty roundness;
	LottieProperty rotation;
	LottieProperty pointCount;
	LottieProperty outerRadius;
	LottieProperty innerRadius;
	LottieProperty outerRoundness;
	LottieProperty innerRoundness;
	LottieProperty color;
	LottieProperty opacity;
	LottieProperty strokeWidth;
	LottieProperty trimStart;
	LottieProperty trimEnd;
	LottieProperty trimOffset;
	std::vector<LottieProperty> dashValues;
	LottieProperty dashOffset;
	LottieGradient gradient;

	i32 fillRule = 1;
	i32 lineCap = 2;
	i32 lineJoin = 2;
	f32 miterLimit = 4.0f;
	i32 starType = 1;
	i32 direction = 1;
	i32 trimMultiple = 1;

	LottieTransform transform;
	std::vector<LottieShapeItem> items;
};

struct LottieLayer
{
	i32 type = 0;
	i32 ind = 0;
	i32 parent = -1;
	std::string name;
	std::string refId;
	f32 ip = 0.0f;
	f32 op = 0.0f;
	f32 st = 0.0f;
	f32 sr = 1.0f;
	bool hidden = false;
	i32 trackMatteType = 0;
	bool isMatteSource = false;
	Color solidColor = Color::white;
	f32 solidWidth = 0.0f;
	f32 solidHeight = 0.0f;
	LottieTransform transform;
	std::vector<LottieShapeItem> shapes;
};

struct LottieAsset
{
	std::string id;
	f32 width = 0.0f;
	f32 height = 0.0f;
	std::vector<LottieLayer> layers;
};

struct LottieAnimationData
{
	f32 width = 0.0f;
	f32 height = 0.0f;
	f32 frameRate = 30.0f;
	f32 inFrame = 0.0f;
	f32 outFrame = 0.0f;
	std::vector<LottieLayer> layers;
	std::vector<LottieAsset> assets;
	std::unordered_map<std::string, size_t> assetIndexById;
};

struct LottieContour
{
	std::vector<Point> points;
	bool closed = false;
};

static bool jsonBool(const Json::Value& value, bool defaultValue = false)
{
	if (value.isBool())
		return value.asBool();

	if (value.isNumeric())
		return value.asInt() != 0;

	return defaultValue;
}

static void collectNumbers(const Json::Value& value, std::vector<f32>& out)
{
	if (value.isNumeric())
	{
		out.push_back(value.asFloat());
		return;
	}

	if (value.isArray())
	{
		for (Json::ArrayIndex i = 0; i < value.size(); ++i)
			collectNumbers(value[i], out);
	}
}

static void parseEasingAxis(const Json::Value& node, const char* axisKey, std::vector<f32>& out, f32 defaultValue)
{
	out.clear();

	if (node.isObject())
	{
		const Json::Value& axisValue = node[axisKey];

		if (axisValue.isNumeric())
			out.push_back(axisValue.asFloat());
		else if (axisValue.isArray())
		{
			for (Json::ArrayIndex i = 0; i < axisValue.size(); ++i)
			{
				if (axisValue[i].isNumeric())
					out.push_back(axisValue[i].asFloat());
			}
		}
	}

	if (out.empty())
		out.push_back(defaultValue);
}

static LottieProperty parseProperty(const Json::Value& node, std::initializer_list<f32> defaults = {})
{
	LottieProperty prop;

	prop.value.assign(defaults.begin(), defaults.end());

	if (!node.isObject())
	{
		if (node.isNumeric() || node.isArray())
		{
			prop.value.clear();
			collectNumbers(node, prop.value);
		}

		return prop;
	}

	const Json::Value& k = node["k"];

	if (k.isNull())
		return prop;

	bool animated = false;

	if (k.isArray() && k.size() > 0)
	{
		const Json::Value& first = k[(Json::ArrayIndex)0];

		if (first.isObject() && first.isMember("t"))
			animated = true;
	}

	if (!animated)
	{
		prop.value.clear();
		collectNumbers(k, prop.value);

		if (prop.value.empty())
			prop.value.assign(defaults.begin(), defaults.end());

		return prop;
	}

	for (Json::ArrayIndex i = 0; i < k.size(); ++i)
	{
		const Json::Value& keyNode = k[i];
		LottieKeyframe keyframe;

		if (!keyNode.isObject())
			continue;

		if (keyNode["t"].isNumeric())
			keyframe.time = keyNode["t"].asFloat();

		keyframe.hold = jsonBool(keyNode["h"], false);

		if (keyNode.isMember("s") && !keyNode["s"].isNull())
		{
			keyframe.hasStart = true;
			collectNumbers(keyNode["s"], keyframe.startValue);
		}

		if (keyNode.isMember("e") && !keyNode["e"].isNull())
		{
			keyframe.hasEnd = true;
			collectNumbers(keyNode["e"], keyframe.endValue);
		}

		if (keyNode.isMember("to"))
			collectNumbers(keyNode["to"], keyframe.spatialOut);

		if (keyNode.isMember("ti"))
			collectNumbers(keyNode["ti"], keyframe.spatialIn);

		parseEasingAxis(keyNode["o"], "x", keyframe.outX, 0.0f);
		parseEasingAxis(keyNode["o"], "y", keyframe.outY, 0.0f);
		parseEasingAxis(keyNode["i"], "x", keyframe.inX, 1.0f);
		parseEasingAxis(keyNode["i"], "y", keyframe.inY, 1.0f);

		prop.keyframes.push_back(std::move(keyframe));
	}

	for (size_t i = 0; i < prop.keyframes.size(); ++i)
	{
		LottieKeyframe& keyframe = prop.keyframes[i];

		if (!keyframe.hasStart)
		{
			if (i > 0 && !prop.keyframes[i - 1].endValue.empty())
				keyframe.startValue = prop.keyframes[i - 1].endValue;
			else if (i > 0)
				keyframe.startValue = prop.keyframes[i - 1].startValue;
			else
				keyframe.startValue.assign(defaults.begin(), defaults.end());
		}

		if (!keyframe.hasEnd)
		{
			if (i + 1 < prop.keyframes.size() && prop.keyframes[i + 1].hasStart)
				keyframe.endValue = prop.keyframes[i + 1].startValue;
			else
				keyframe.endValue = keyframe.startValue;
		}
	}

	return prop;
}

static LottieBezierPath parsePathData(const Json::Value& node)
{
	LottieBezierPath path;

	if (!node.isObject())
		return path;

	path.closed = jsonBool(node["c"], false);

	const Json::Value& vertices = node["v"];
	const Json::Value& inTangents = node["i"];
	const Json::Value& outTangents = node["o"];

	if (!vertices.isArray())
		return path;

	path.vertices.reserve(vertices.size());

	for (Json::ArrayIndex i = 0; i < vertices.size(); ++i)
	{
		LottieBezierPath::Vertex vertex;

		if (vertices[i].isArray() && vertices[i].size() >= 2
			&& vertices[i][0].isNumeric() && vertices[i][1].isNumeric())
			vertex.point = Point(vertices[i][0].asFloat(), vertices[i][1].asFloat());

		if (inTangents.isArray() && i < inTangents.size() && inTangents[i].isArray() && inTangents[i].size() >= 2
			&& inTangents[i][0].isNumeric() && inTangents[i][1].isNumeric())
			vertex.inTangent = Point(inTangents[i][0].asFloat(), inTangents[i][1].asFloat());

		if (outTangents.isArray() && i < outTangents.size() && outTangents[i].isArray() && outTangents[i].size() >= 2
			&& outTangents[i][0].isNumeric() && outTangents[i][1].isNumeric())
			vertex.outTangent = Point(outTangents[i][0].asFloat(), outTangents[i][1].asFloat());

		path.vertices.push_back(vertex);
	}

	return path;
}

static LottieBezierPath parsePathValue(const Json::Value& node)
{
	if (node.isObject() && node.isMember("v"))
		return parsePathData(node);

	if (node.isArray() && node.size() > 0)
	{
		const Json::Value& first = node[(Json::ArrayIndex)0];

		if (first.isObject() && first.isMember("v"))
			return parsePathData(first);
	}

	return LottieBezierPath();
}

static LottiePathProperty parsePathProperty(const Json::Value& node)
{
	LottiePathProperty prop;

	if (!node.isObject())
		return prop;

	const Json::Value& k = node["k"];

	if (k.isNull())
		return prop;

	if (k.isObject())
	{
		prop.value = parsePathData(k);
		return prop;
	}

	if (!k.isArray())
		return prop;

	if (k.size() > 0 && k[0].isObject() && k[0].isMember("t"))
	{
		for (Json::ArrayIndex i = 0; i < k.size(); ++i)
		{
			const Json::Value& keyNode = k[i];

			if (!keyNode.isObject())
				continue;

			LottiePathKeyframe keyframe;

			if (keyNode["t"].isNumeric())
				keyframe.time = keyNode["t"].asFloat();

			keyframe.hold = jsonBool(keyNode["h"], false);

			if (keyNode.isMember("s") && !keyNode["s"].isNull())
			{
				keyframe.hasStart = true;
				keyframe.startPath = parsePathValue(keyNode["s"]);
			}

			if (keyNode.isMember("e") && !keyNode["e"].isNull())
			{
				keyframe.hasEnd = true;
				keyframe.endPath = parsePathValue(keyNode["e"]);
			}

			parseEasingAxis(keyNode["o"], "x", keyframe.outX, 0.0f);
			parseEasingAxis(keyNode["o"], "y", keyframe.outY, 0.0f);
			parseEasingAxis(keyNode["i"], "x", keyframe.inX, 1.0f);
			parseEasingAxis(keyNode["i"], "y", keyframe.inY, 1.0f);

			prop.keyframes.push_back(std::move(keyframe));
		}

		for (size_t i = 0; i < prop.keyframes.size(); ++i)
		{
			LottiePathKeyframe& keyframe = prop.keyframes[i];

			if (!keyframe.hasStart)
			{
				if (i > 0 && prop.keyframes[i - 1].hasEnd)
					keyframe.startPath = prop.keyframes[i - 1].endPath;
				else if (i > 0)
					keyframe.startPath = prop.keyframes[i - 1].startPath;
			}

			if (!keyframe.hasEnd)
			{
				if (i + 1 < prop.keyframes.size() && prop.keyframes[i + 1].hasStart)
					keyframe.endPath = prop.keyframes[i + 1].startPath;
				else
					keyframe.endPath = keyframe.startPath;
			}
		}

		return prop;
	}

	if (k.size() == 1 && k[0].isObject() && k[0].isMember("v"))
		prop.value = parsePathData(k[0]);

	return prop;
}

static LottieTransform parseTransform(const Json::Value& node)
{
	LottieTransform transform;

	transform.anchor = parseProperty(node["a"], { 0.0f, 0.0f });

	const Json::Value& positionNode = node["p"];
	bool split = false;

	if (positionNode.isObject())
	{
		bool splitFlag = false;
		const Json::Value& splitNode = positionNode["s"];

		if (splitNode.isBool())
			splitFlag = splitNode.asBool();
		else if (splitNode.isNumeric())
			splitFlag = splitNode.asInt() != 0;

		if (splitFlag && positionNode.isMember("x") && positionNode.isMember("y"))
		{
			split = true;
			transform.positionX = parseProperty(positionNode["x"], { 0.0f });
			transform.positionY = parseProperty(positionNode["y"], { 0.0f });
		}
	}

	transform.splitPosition = split;

	if (!split)
		transform.position = parseProperty(positionNode, { 0.0f, 0.0f });

	transform.scale = parseProperty(node["s"], { 100.0f, 100.0f });

	if (node.isObject() && node.isMember("r"))
		transform.rotation = parseProperty(node["r"], { 0.0f });
	else if (node.isObject() && node.isMember("rz"))
		transform.rotation = parseProperty(node["rz"], { 0.0f });
	else
		transform.rotation = parseProperty(Json::Value(), { 0.0f });

	transform.opacity = parseProperty(node["o"], { 100.0f });
	transform.skew = parseProperty(node["sk"], { 0.0f });
	transform.skewAxis = parseProperty(node["sa"], { 0.0f });

	return transform;
}

static void parseGradientStops(const Json::Value& node, LottieGradient& gradient)
{
	const Json::Value& gradientData = node["g"];

	if (!gradientData.isObject())
		return;

	i32 stopCount = gradientData["p"].isNumeric() ? gradientData["p"].asInt() : 0;
	const Json::Value& k = gradientData["k"];
	std::vector<f32> values;

	if (k.isArray())
	{
		if (k.size() > 0 && k[0].isObject() && k[0].isMember("t"))
		{
			if (k[0].isMember("s"))
				collectNumbers(k[0]["s"], values);
		}
		else
		{
			collectNumbers(k, values);
		}
	}
	else if (k.isObject())
	{
		const Json::Value& value = k["k"];

		if (value.isArray() && value.size() > 0 && value[0].isObject() && value[0].isMember("t"))
		{
			if (value[0].isMember("s"))
				collectNumbers(value[0]["s"], values);
		}
		else
		{
			collectNumbers(value, values);
		}
	}

	if (values.empty())
		return;

	if (stopCount <= 0)
		stopCount = (i32)(values.size() / 4);

	if (stopCount <= 0)
		return;

	for (i32 i = 0; i < stopCount; ++i)
	{
		size_t base = (size_t)i * 4;

		if (base + 3 >= values.size())
			break;

		f32 r = values[base + 1];
		f32 g = values[base + 2];
		f32 b = values[base + 3];

		if (r > 1.5f || g > 1.5f || b > 1.5f)
		{
			r /= 255.0f;
			g /= 255.0f;
			b /= 255.0f;
		}

		LottieGradientColorStop stop;

		stop.position = values[base];
		stop.color = Color(r, g, b, 1.0f);
		gradient.colorStops.push_back(stop);
	}

	size_t alphaOffset = (size_t)stopCount * 4;

	while (alphaOffset + 1 < values.size())
	{
		LottieGradientAlphaStop stop;

		stop.position = values[alphaOffset];
		stop.alpha = values[alphaOffset + 1];

		if (stop.alpha > 1.5f)
			stop.alpha /= 255.0f;

		gradient.alphaStops.push_back(stop);
		alphaOffset += 2;
	}

	std::sort(gradient.colorStops.begin(), gradient.colorStops.end(), [](const LottieGradientColorStop& left, const LottieGradientColorStop& right)
	{
		return left.position < right.position;
	});

	std::sort(gradient.alphaStops.begin(), gradient.alphaStops.end(), [](const LottieGradientAlphaStop& left, const LottieGradientAlphaStop& right)
	{
		return left.position < right.position;
	});

	gradient.stopBreaks.clear();
	gradient.stopBreaks.push_back(0.0f);
	gradient.stopBreaks.push_back(1.0f);

	for (const LottieGradientColorStop& stop : gradient.colorStops)
		gradient.stopBreaks.push_back(std::clamp(stop.position, 0.0f, 1.0f));

	for (const LottieGradientAlphaStop& stop : gradient.alphaStops)
		gradient.stopBreaks.push_back(std::clamp(stop.position, 0.0f, 1.0f));

	std::sort(gradient.stopBreaks.begin(), gradient.stopBreaks.end());

	std::vector<f32> uniqueBreaks;

	uniqueBreaks.reserve(gradient.stopBreaks.size());

	for (f32 position : gradient.stopBreaks)
	{
		if (uniqueBreaks.empty() || fabsf(position - uniqueBreaks.back()) > lottieMinDistance)
			uniqueBreaks.push_back(position);
	}

	gradient.stopBreaks = std::move(uniqueBreaks);
}

static LottieGradient parseGradient(const Json::Value& node)
{
	LottieGradient gradient;

	gradient.isRadial = node["t"].isNumeric() && node["t"].asInt() == 2;
	gradient.start = parseProperty(node["s"], { 0.0f, 0.0f });
	gradient.end = parseProperty(node["e"], { 0.0f, 0.0f });
	gradient.opacity = parseProperty(node["o"], { 100.0f });
	parseGradientStops(node, gradient);
	return gradient;
}

static LottieShapeItem parseShapeItem(const Json::Value& node)
{
	LottieShapeItem item;

	if (!node.isObject())
		return item;

	std::string type = node["ty"].isString() ? node["ty"].asString() : "";

	item.name = node["nm"].isString() ? node["nm"].asString() : "";
	item.hidden = jsonBool(node["hd"], false);

	if (type == "gr")
	{
		item.type = LottieShapeItem::Type::Group;

		const Json::Value& items = node["it"];

		if (items.isArray())
		{
			for (Json::ArrayIndex i = 0; i < items.size(); ++i)
			{
				if (!items[i].isObject())
					continue;

				std::string childType = items[i]["ty"].isString() ? items[i]["ty"].asString() : "";

				if (childType == "tr")
					item.transform = parseTransform(items[i]);
				else
					item.items.push_back(parseShapeItem(items[i]));
			}
		}
	}
	else if (type == "tr")
	{
		item.type = LottieShapeItem::Type::Transform;
		item.transform = parseTransform(node);
	}
	else if (type == "sh")
	{
		item.type = LottieShapeItem::Type::Path;
		item.path = parsePathProperty(node["ks"]);
	}
	else if (type == "rc")
	{
		item.type = LottieShapeItem::Type::Rect;
		item.position = parseProperty(node["p"], { 0.0f, 0.0f });
		item.size = parseProperty(node["s"], { 0.0f, 0.0f });
		item.roundness = parseProperty(node["r"], { 0.0f });
		item.direction = node["d"].isNumeric() ? node["d"].asInt() : 1;
	}
	else if (type == "el")
	{
		item.type = LottieShapeItem::Type::Ellipse;
		item.position = parseProperty(node["p"], { 0.0f, 0.0f });
		item.size = parseProperty(node["s"], { 0.0f, 0.0f });
		item.direction = node["d"].isNumeric() ? node["d"].asInt() : 1;
	}
	else if (type == "sr")
	{
		item.type = LottieShapeItem::Type::Star;
		item.position = parseProperty(node["p"], { 0.0f, 0.0f });
		item.rotation = parseProperty(node["r"], { 0.0f });
		item.pointCount = parseProperty(node["pt"], { 5.0f });
		item.outerRadius = parseProperty(node["or"], { 0.0f });
		item.innerRadius = parseProperty(node["ir"], { 0.0f });
		item.outerRoundness = parseProperty(node["os"], { 0.0f });
		item.innerRoundness = parseProperty(node["is"], { 0.0f });
		item.starType = node["sy"].isNumeric() ? node["sy"].asInt() : 1;
		item.direction = node["d"].isNumeric() ? node["d"].asInt() : 1;
	}
	else if (type == "fl")
	{
		item.type = LottieShapeItem::Type::Fill;
		item.color = parseProperty(node["c"], { 0.0f, 0.0f, 0.0f, 1.0f });
		item.opacity = parseProperty(node["o"], { 100.0f });
		item.fillRule = node["r"].isNumeric() ? node["r"].asInt() : 1;
	}
	else if (type == "st")
	{
		item.type = LottieShapeItem::Type::Stroke;
		item.color = parseProperty(node["c"], { 0.0f, 0.0f, 0.0f, 1.0f });
		item.opacity = parseProperty(node["o"], { 100.0f });
		item.strokeWidth = parseProperty(node["w"], { 1.0f });
		item.lineCap = node["lc"].isNumeric() ? node["lc"].asInt() : 2;
		item.lineJoin = node["lj"].isNumeric() ? node["lj"].asInt() : 2;
		item.miterLimit = node["ml"].isNumeric() ? node["ml"].asFloat() : 4.0f;

		const Json::Value& dash = node["d"];

		if (dash.isArray())
		{
			for (Json::ArrayIndex i = 0; i < dash.size(); ++i)
			{
				if (dash[i].isObject() && dash[i].isMember("n") && dash[i]["n"].isString()
					&& dash[i]["n"].asString() == "o")
				{
					if (dash[i].isMember("v"))
						item.dashOffset = parseProperty(dash[i]["v"], { 0.0f });

					continue;
				}

				if (dash[i].isObject() && dash[i].isMember("v"))
					item.dashValues.push_back(parseProperty(dash[i]["v"], { 0.0f }));
				else
					item.dashValues.push_back(parseProperty(dash[i], { 0.0f }));
			}
		}
	}
	else if (type == "gf")
	{
		item.type = LottieShapeItem::Type::GradientFill;
		item.gradient = parseGradient(node);
		item.fillRule = node["r"].isNumeric() ? node["r"].asInt() : 1;
	}
	else if (type == "gs")
	{
		item.type = LottieShapeItem::Type::GradientStroke;
		item.gradient = parseGradient(node);
		item.strokeWidth = parseProperty(node["w"], { 1.0f });
		item.lineCap = node["lc"].isNumeric() ? node["lc"].asInt() : 2;
		item.lineJoin = node["lj"].isNumeric() ? node["lj"].asInt() : 2;
		item.miterLimit = node["ml"].isNumeric() ? node["ml"].asFloat() : 4.0f;

		const Json::Value& dash = node["d"];

		if (dash.isArray())
		{
			for (Json::ArrayIndex i = 0; i < dash.size(); ++i)
			{
				if (dash[i].isObject() && dash[i].isMember("n") && dash[i]["n"].isString()
					&& dash[i]["n"].asString() == "o")
				{
					if (dash[i].isMember("v"))
						item.dashOffset = parseProperty(dash[i]["v"], { 0.0f });

					continue;
				}

				if (dash[i].isObject() && dash[i].isMember("v"))
					item.dashValues.push_back(parseProperty(dash[i]["v"], { 0.0f }));
				else
					item.dashValues.push_back(parseProperty(dash[i], { 0.0f }));
			}
		}
	}
	else if (type == "tm")
	{
		item.type = LottieShapeItem::Type::Trim;
		item.trimStart = parseProperty(node["s"], { 0.0f });
		item.trimEnd = parseProperty(node["e"], { 100.0f });
		item.trimOffset = parseProperty(node["o"], { 0.0f });
		item.trimMultiple = node["m"].isNumeric() ? node["m"].asInt() : 1;
	}

	return item;
}

static LottieLayer parseLayer(const Json::Value& node)
{
	LottieLayer layer;

	if (!node.isObject())
		return layer;

	layer.type = node["ty"].isNumeric() ? node["ty"].asInt() : 0;
	layer.ind = node["ind"].isNumeric() ? node["ind"].asInt() : 0;
	layer.parent = node["parent"].isNumeric() ? node["parent"].asInt() : -1;
	layer.name = node["nm"].isString() ? node["nm"].asString() : "";
	layer.refId = node["refId"].isString() ? node["refId"].asString() : "";
	layer.ip = node["ip"].isNumeric() ? node["ip"].asFloat() : 0.0f;
	layer.op = node["op"].isNumeric() ? node["op"].asFloat() : 0.0f;
	layer.st = node["st"].isNumeric() ? node["st"].asFloat() : 0.0f;
	layer.sr = node["sr"].isNumeric() ? node["sr"].asFloat() : 1.0f;
	layer.hidden = jsonBool(node["hd"], false);
	layer.trackMatteType = node["tt"].isNumeric() ? node["tt"].asInt() : 0;
	layer.isMatteSource = jsonBool(node["td"], false);

	if (fabsf(layer.sr) <= lottieMinDistance)
		layer.sr = 1.0f;

	layer.transform = parseTransform(node["ks"]);

	if (layer.type == 1)
	{
		layer.solidColor = node["sc"].isString() ? colorFromHex(node["sc"].asString().c_str()) : Color::white;
		layer.solidWidth = node["sw"].isNumeric() ? node["sw"].asFloat() : 0.0f;
		layer.solidHeight = node["sh"].isNumeric() ? node["sh"].asFloat() : 0.0f;
	}

	const Json::Value& shapes = node["shapes"];

	if (shapes.isArray())
	{
		layer.shapes.reserve(shapes.size());

		for (Json::ArrayIndex i = 0; i < shapes.size(); ++i)
		{
			if (shapes[i].isObject())
				layer.shapes.push_back(parseShapeItem(shapes[i]));
		}
	}

	return layer;
}

static void parseLayersArray(const Json::Value& array, std::vector<LottieLayer>& out)
{
	if (!array.isArray())
		return;

	out.reserve(out.size() + array.size());

	for (Json::ArrayIndex i = 0; i < array.size(); ++i)
	{
		if (array[i].isObject())
			out.push_back(parseLayer(array[i]));
	}
}

static void parseAnimationData(const Json::Value& root, LottieAnimationData& anim)
{
	anim.width = root["w"].isNumeric() ? root["w"].asFloat() : 0.0f;
	anim.height = root["h"].isNumeric() ? root["h"].asFloat() : 0.0f;
	anim.frameRate = root["fr"].isNumeric() ? root["fr"].asFloat() : 30.0f;
	anim.inFrame = root["ip"].isNumeric() ? root["ip"].asFloat() : 0.0f;
	anim.outFrame = root["op"].isNumeric() ? root["op"].asFloat() : 0.0f;

	if (anim.frameRate <= lottieMinDistance)
		anim.frameRate = 30.0f;

	parseLayersArray(root["layers"], anim.layers);

	const Json::Value& assets = root["assets"];

	if (assets.isArray())
	{
		for (Json::ArrayIndex i = 0; i < assets.size(); ++i)
		{
			const Json::Value& assetNode = assets[i];

			if (!assetNode.isObject() || !assetNode["layers"].isArray())
				continue;

			LottieAsset asset;

			asset.id = assetNode["id"].isString() ? assetNode["id"].asString() : "";
			asset.width = assetNode["w"].isNumeric() ? assetNode["w"].asFloat() : 0.0f;
			asset.height = assetNode["h"].isNumeric() ? assetNode["h"].asFloat() : 0.0f;
			parseLayersArray(assetNode["layers"], asset.layers);

			size_t index = anim.assets.size();

			anim.assets.push_back(std::move(asset));

			if (!anim.assets[index].id.empty())
				anim.assetIndexById[anim.assets[index].id] = index;
		}
	}
}

static Point cubicBezierPoint(const Point& p0, const Point& p1, const Point& p2, const Point& p3, f32 t)
{
	f32 inv = 1.0f - t;
	f32 b0 = inv * inv * inv;
	f32 b1 = 3.0f * inv * inv * t;
	f32 b2 = 3.0f * inv * t * t;
	f32 b3 = t * t * t;

	return {
		p0.x * b0 + p1.x * b1 + p2.x * b2 + p3.x * b3,
		p0.y * b0 + p1.y * b1 + p2.y * b2 + p3.y * b3
	};
}

static f32 cubicBezierEase(f32 t, f32 x1, f32 y1, f32 x2, f32 y2)
{
	if (t <= 0.0f)
		return 0.0f;

	if (t >= 1.0f)
		return 1.0f;

	x1 = std::clamp(x1, 0.0f, 1.0f);
	x2 = std::clamp(x2, 0.0f, 1.0f);

	auto bezier = [](f32 p1, f32 p2, f32 u) -> f32
	{
		f32 inv = 1.0f - u;
		return 3.0f * inv * inv * u * p1 + 3.0f * inv * u * u * p2 + u * u * u;
	};

	f32 lo = 0.0f;
	f32 hi = 1.0f;

	for (u32 i = 0; i < 24; ++i)
	{
		f32 mid = (lo + hi) * 0.5f;

		if (bezier(x1, x2, mid) < t)
			lo = mid;
		else
			hi = mid;
	}

	return bezier(y1, y2, (lo + hi) * 0.5f);
}

static f32 easeWithVectors(
	f32 t,
	size_t component,
	const std::vector<f32>& outX,
	const std::vector<f32>& outY,
	const std::vector<f32>& inX,
	const std::vector<f32>& inY)
{
	auto at = [component](const std::vector<f32>& values, f32 defaultValue) -> f32
	{
		if (values.empty())
			return defaultValue;

		size_t index = component < values.size() ? component : values.size() - 1;

		return values[index];
	};

	return cubicBezierEase(t, at(outX, 0.0f), at(outY, 0.0f), at(inX, 1.0f), at(inY, 1.0f));
}

static void evaluateProperty(const LottieProperty& prop, f32 frame, std::vector<f32>& out)
{
	out.clear();

	if (prop.keyframes.empty())
	{
		out = prop.value;
		return;
	}

	const auto& keys = prop.keyframes;

	if (frame <= keys.front().time)
	{
		out = keys.front().startValue;
		return;
	}

	for (size_t i = 0; i < keys.size(); ++i)
	{
		const LottieKeyframe& keyframe = keys[i];
		f32 nextTime = i + 1 < keys.size() ? keys[i + 1].time : keyframe.time;

		if (frame >= keyframe.time && (i + 1 >= keys.size() || frame < nextTime))
		{
			if (keyframe.hold || nextTime <= keyframe.time + lottieMinDistance)
			{
				out = keyframe.startValue;
				return;
			}

			f32 t = std::clamp((frame - keyframe.time) / (nextTime - keyframe.time), 0.0f, 1.0f);
			size_t count = std::max(keyframe.startValue.size(), keyframe.endValue.size());

			out.resize(count, 0.0f);

			auto startAt = [&keyframe](size_t j) -> f32
			{
				if (keyframe.startValue.empty())
					return 0.0f;

				return keyframe.startValue[j < keyframe.startValue.size() ? j : keyframe.startValue.size() - 1];
			};

			auto endAt = [&keyframe](size_t j) -> f32
			{
				if (keyframe.endValue.empty())
					return 0.0f;

				return keyframe.endValue[j < keyframe.endValue.size() ? j : keyframe.endValue.size() - 1];
			};

			f32 toX = keyframe.spatialOut.size() > 0 ? keyframe.spatialOut[0] : 0.0f;
			f32 toY = keyframe.spatialOut.size() > 1 ? keyframe.spatialOut[1] : 0.0f;
			f32 tiX = keyframe.spatialIn.size() > 0 ? keyframe.spatialIn[0] : 0.0f;
			f32 tiY = keyframe.spatialIn.size() > 1 ? keyframe.spatialIn[1] : 0.0f;
			f32 spatialMagnitude = toX * toX + toY * toY + tiX * tiX + tiY * tiY;
			bool spatial = count >= 2 && spatialMagnitude > 0.000001f;

			if (spatial)
			{
				f32 ease = easeWithVectors(t, 0, keyframe.outX, keyframe.outY, keyframe.inX, keyframe.inY);
				Point p0(startAt(0), startAt(1));
				Point p1(p0.x + toX, p0.y + toY);
				Point p2(endAt(0) + tiX, endAt(1) + tiY);
				Point p3(endAt(0), endAt(1));
				Point point = cubicBezierPoint(p0, p1, p2, p3, ease);

				out[0] = point.x;
				out[1] = point.y;

				for (size_t j = 2; j < count; ++j)
				{
					f32 componentEase = easeWithVectors(t, j, keyframe.outX, keyframe.outY, keyframe.inX, keyframe.inY);
					out[j] = startAt(j) + (endAt(j) - startAt(j)) * componentEase;
				}
			}
			else
			{
				for (size_t j = 0; j < count; ++j)
				{
					f32 ease = easeWithVectors(t, j, keyframe.outX, keyframe.outY, keyframe.inX, keyframe.inY);
					out[j] = startAt(j) + (endAt(j) - startAt(j)) * ease;
				}
			}

			return;
		}
	}

	out = keys.back().endValue.empty() ? keys.back().startValue : keys.back().endValue;
}

static f32 evaluateNumber(const LottieProperty& prop, f32 frame, f32 defaultValue)
{
	std::vector<f32> values;

	evaluateProperty(prop, frame, values);

	if (!values.empty())
		return values[0];

	return defaultValue;
}

static Point evaluatePoint(const LottieProperty& prop, f32 frame, const Point& defaultValue)
{
	std::vector<f32> values;

	evaluateProperty(prop, frame, values);

	Point point = defaultValue;

	if (values.size() > 0)
		point.x = values[0];

	if (values.size() > 1)
		point.y = values[1];

	return point;
}

static Color evaluateColor(const LottieProperty& prop, f32 frame, const Color& defaultValue)
{
	std::vector<f32> values;

	evaluateProperty(prop, frame, values);

	if (values.empty())
		return defaultValue;

	f32 r = values.size() > 0 ? values[0] : defaultValue.r;
	f32 g = values.size() > 1 ? values[1] : defaultValue.g;
	f32 b = values.size() > 2 ? values[2] : defaultValue.b;
	f32 a = values.size() > 3 ? values[3] : 1.0f;

	if (r > 1.5f || g > 1.5f || b > 1.5f)
	{
		r /= 255.0f;
		g /= 255.0f;
		b /= 255.0f;
	}

	if (a > 1.5f)
		a /= 255.0f;

	return Color(r, g, b, a);
}

static LottieBezierPath interpolatePath(const LottieBezierPath& a, const LottieBezierPath& b, f32 t)
{
	if (a.vertices.empty())
		return b;

	if (b.vertices.empty())
		return a;

	if (a.vertices.size() != b.vertices.size())
		return t < 0.5f ? a : b;

	LottieBezierPath result;

	result.closed = a.closed;
	result.vertices.resize(a.vertices.size());

	auto lerpPoint = [t](const Point& p0, const Point& p1) -> Point
	{
		return { p0.x + (p1.x - p0.x) * t, p0.y + (p1.y - p0.y) * t };
	};

	for (size_t i = 0; i < a.vertices.size(); ++i)
	{
		result.vertices[i].point = lerpPoint(a.vertices[i].point, b.vertices[i].point);
		result.vertices[i].inTangent = lerpPoint(a.vertices[i].inTangent, b.vertices[i].inTangent);
		result.vertices[i].outTangent = lerpPoint(a.vertices[i].outTangent, b.vertices[i].outTangent);
	}

	return result;
}

static LottieBezierPath evaluatePathProperty(const LottiePathProperty& prop, f32 frame)
{
	if (prop.keyframes.empty())
		return prop.value;

	const auto& keys = prop.keyframes;

	if (frame <= keys.front().time)
		return keys.front().startPath;

	for (size_t i = 0; i < keys.size(); ++i)
	{
		const LottiePathKeyframe& keyframe = keys[i];
		f32 nextTime = i + 1 < keys.size() ? keys[i + 1].time : keyframe.time;

		if (frame >= keyframe.time && (i + 1 >= keys.size() || frame < nextTime))
		{
			if (keyframe.hold || nextTime <= keyframe.time + lottieMinDistance)
				return keyframe.startPath;

			f32 t = std::clamp((frame - keyframe.time) / (nextTime - keyframe.time), 0.0f, 1.0f);
			f32 ease = easeWithVectors(t, 0, keyframe.outX, keyframe.outY, keyframe.inX, keyframe.inY);

			return interpolatePath(keyframe.startPath, keyframe.endPath, ease);
		}
	}

	return keys.back().endPath;
}

static Matrix2D evaluateTransform(const LottieTransform& transform, f32 frame, f32& outOpacity)
{
	Point anchor = evaluatePoint(transform.anchor, frame, Point(0.0f, 0.0f));
	Point position;

	if (transform.splitPosition)
	{
		position.x = evaluateNumber(transform.positionX, frame, 0.0f);
		position.y = evaluateNumber(transform.positionY, frame, 0.0f);
	}
	else
	{
		position = evaluatePoint(transform.position, frame, Point(0.0f, 0.0f));
	}

	Point scale = evaluatePoint(transform.scale, frame, Point(100.0f, 100.0f));
	f32 rotation = evaluateNumber(transform.rotation, frame, 0.0f);
	f32 opacity = evaluateNumber(transform.opacity, frame, 100.0f);
	f32 skew = evaluateNumber(transform.skew, frame, 0.0f);
	f32 skewAxis = evaluateNumber(transform.skewAxis, frame, 0.0f);

	outOpacity = std::clamp(opacity / 100.0f, 0.0f, 1.0f);

	Matrix2D matrix = matTranslate(position.x, position.y);

	matrix = matMul(matrix, matRotate(rotation * lottieDegToRad));
	matrix = matMul(matrix, matSkew(skew, skewAxis));
	matrix = matMul(matrix, matScale(scale.x / 100.0f, scale.y / 100.0f));
	matrix = matMul(matrix, matTranslate(-anchor.x, -anchor.y));

	return matrix;
}

static void applyLottiePathDirection(const LottieShapeItem& item, LottieBezierPath& path)
{
	if (item.direction == 1)
		return;

	std::reverse(path.vertices.begin(), path.vertices.end());

	for (auto& vertex : path.vertices)
		std::swap(vertex.inTangent, vertex.outTangent);
}

static LottieBezierPath makeRectPath(const LottieShapeItem& item, f32 frame)
{
	Point position = evaluatePoint(item.position, frame, Point(0.0f, 0.0f));
	Point size = evaluatePoint(item.size, frame, Point(0.0f, 0.0f));
	f32 roundness = evaluateNumber(item.roundness, frame, 0.0f);
	f32 halfW = fabsf(size.x) * 0.5f;
	f32 halfH = fabsf(size.y) * 0.5f;
	f32 corner = std::clamp(roundness, 0.0f, std::min(halfW, halfH));
	LottieBezierPath path;

	path.closed = true;

	auto addVertex = [&](f32 x, f32 y, const Point& inTangent = Point(), const Point& outTangent = Point())
	{
		LottieBezierPath::Vertex vertex;

		vertex.point = Point(position.x + x, position.y + y);
		vertex.inTangent = inTangent;
		vertex.outTangent = outTangent;
		path.vertices.push_back(vertex);
	};

	if (corner <= lottieMinDistance)
	{
		addVertex(-halfW, -halfH);
		addVertex(halfW, -halfH);
		addVertex(halfW, halfH);
		addVertex(-halfW, halfH);
	}
	else
	{
		f32 k = lottieCircleKappa * corner;

		addVertex(-halfW + corner, -halfH, Point(-k, 0.0f));
		addVertex(halfW - corner, -halfH, Point(), Point(k, 0.0f));
		addVertex(halfW, -halfH + corner, Point(0.0f, -k));
		addVertex(halfW, halfH - corner, Point(), Point(0.0f, k));
		addVertex(halfW - corner, halfH, Point(k, 0.0f));
		addVertex(-halfW + corner, halfH, Point(), Point(-k, 0.0f));
		addVertex(-halfW, halfH - corner, Point(0.0f, k));
		addVertex(-halfW, -halfH + corner, Point(), Point(0.0f, -k));
	}

	applyLottiePathDirection(item, path);

	return path;
}

static LottieBezierPath makeEllipsePath(const LottieShapeItem& item, f32 frame)
{
	Point position = evaluatePoint(item.position, frame, Point(0.0f, 0.0f));
	Point size = evaluatePoint(item.size, frame, Point(0.0f, 0.0f));
	f32 rx = fabsf(size.x) * 0.5f;
	f32 ry = fabsf(size.y) * 0.5f;
	f32 kx = lottieCircleKappa * rx;
	f32 ky = lottieCircleKappa * ry;
	LottieBezierPath path;

	path.closed = true;
	path.vertices.resize(4);
	path.vertices[0] = { Point(position.x, position.y - ry), Point(-kx, 0.0f), Point(kx, 0.0f) };
	path.vertices[1] = { Point(position.x + rx, position.y), Point(0.0f, -ky), Point(0.0f, ky) };
	path.vertices[2] = { Point(position.x, position.y + ry), Point(kx, 0.0f), Point(-kx, 0.0f) };
	path.vertices[3] = { Point(position.x - rx, position.y), Point(0.0f, ky), Point(0.0f, -ky) };

	applyLottiePathDirection(item, path);

	return path;
}

static LottieBezierPath makeStarPath(const LottieShapeItem& item, f32 frame)
{
	Point position = evaluatePoint(item.position, frame, Point(0.0f, 0.0f));
	f32 rotation = evaluateNumber(item.rotation, frame, 0.0f) * lottieDegToRad;
	f32 rawPointCount = evaluateNumber(item.pointCount, frame, 5.0f);

	if (!std::isfinite(rawPointCount))
		rawPointCount = 5.0f;

	rawPointCount = std::clamp(rawPointCount, 2.0f, 1024.0f);
	i32 pointCount = (i32)std::lround(rawPointCount);
	f32 outerRadius = evaluateNumber(item.outerRadius, frame, 0.0f);
	f32 innerRadius = evaluateNumber(item.innerRadius, frame, 0.0f);
	f32 outerRoundness = std::clamp(evaluateNumber(item.outerRoundness, frame, 0.0f), 0.0f, 100.0f);
	f32 innerRoundness = std::clamp(evaluateNumber(item.innerRoundness, frame, 0.0f), 0.0f, 100.0f);
	bool isStar = item.starType == 1;
	u32 totalPoints = isStar ? (u32)pointCount * 2 : (u32)pointCount;

	if (totalPoints == 0)
		return LottieBezierPath();

	f32 startAngle = rotation - lottiePi * 0.5f;
	f32 step = 2.0f * lottiePi / (f32)totalPoints;
	f32 roundFactor = 1.3333333f * tanf(lottiePi / (2.0f * (f32)totalPoints));
	LottieBezierPath path;

	path.closed = true;
	path.vertices.reserve(totalPoints);

	for (u32 i = 0; i < totalPoints; ++i)
	{
		bool isInner = isStar && (i & 1) != 0;
		f32 radius = isInner ? innerRadius : outerRadius;
		f32 roundness = isInner ? innerRoundness : outerRoundness;
		f32 angle = startAngle + step * (f32)i;
		f32 cosAngle = cosf(angle);
		f32 sinAngle = sinf(angle);
		Point tangent(-sinAngle, cosAngle);
		f32 tangentLength = (roundness / 100.0f) * fabsf(radius) * roundFactor;
		LottieBezierPath::Vertex vertex;

		vertex.point = Point(position.x + cosAngle * radius, position.y + sinAngle * radius);
		vertex.outTangent = tangent * tangentLength;
		vertex.inTangent = tangent * -tangentLength;
		path.vertices.push_back(vertex);
	}

	applyLottiePathDirection(item, path);

	return path;
}

static void removeDuplicateContourPoints(LottieContour& contour)
{
	if (contour.points.size() < 2)
		return;

	std::vector<Point> cleaned;

	cleaned.reserve(contour.points.size());

	for (const Point& point : contour.points)
	{
		if (cleaned.empty() || !cleaned.back().isAlmosEqual(point, lottieMinDistance))
			cleaned.push_back(point);
	}

	if (contour.closed && cleaned.size() > 1 && cleaned.front().isAlmosEqual(cleaned.back(), lottieMinDistance))
		cleaned.pop_back();

	contour.points.swap(cleaned);
}

static void appendFlattenedPath(const LottieBezierPath& path, const Matrix2D& matrix, std::vector<LottieContour>& out)
{
	size_t vertexCount = path.vertices.size();

	if (vertexCount < 2)
		return;

	struct ScreenVertex
	{
		Point point;
		Point inTangent;
		Point outTangent;
	};

	std::vector<ScreenVertex> screenVertices(vertexCount);

	for (size_t i = 0; i < vertexCount; ++i)
	{
		screenVertices[i].point = matApplyPoint(matrix, path.vertices[i].point);
		screenVertices[i].inTangent = matApplyVector(matrix, path.vertices[i].inTangent);
		screenVertices[i].outTangent = matApplyVector(matrix, path.vertices[i].outTangent);
	}

	f32 tolerance = ctx->settings.lottie.curveTolerance;

	if (tolerance < 0.25f)
		tolerance = 0.25f;

	LottieContour contour;

	contour.closed = path.closed;

	size_t segmentCount = path.closed ? vertexCount : vertexCount - 1;

	for (size_t segment = 0; segment < segmentCount; ++segment)
	{
		size_t i = segment;
		size_t j = (segment + 1) % vertexCount;
		Point p0 = screenVertices[i].point;
		Point p1 = screenVertices[j].point;

		if (segment == 0)
			contour.points.push_back(p0);

		Point c1 = p0 + screenVertices[i].outTangent;
		Point c2 = p1 + screenVertices[j].inTangent;
		bool straight = screenVertices[i].outTangent.getSquaredLength() <= lottieMinDistance
			&& screenVertices[j].inTangent.getSquaredLength() <= lottieMinDistance;

		if (straight)
		{
			if (!(path.closed && segment == segmentCount - 1))
				contour.points.push_back(p1);
		}
		else
		{
			f32 length = p0.getDistance(c1) + c1.getDistance(c2) + c2.getDistance(p1);
			u32 steps = (u32)ceilf(length / tolerance);

			steps = std::clamp<u32>(steps, 2, 64);

			for (u32 step = 1; step <= steps; ++step)
			{
				if (path.closed && segment == segmentCount - 1 && step == steps)
					continue;

				contour.points.push_back(cubicBezierPoint(p0, c1, c2, p1, (f32)step / (f32)steps));
			}
		}
	}

	removeDuplicateContourPoints(contour);
	out.push_back(std::move(contour));
}

static void appendGeometryItem(const LottieShapeItem& item, const Matrix2D& matrix, f32 frame, std::vector<LottieContour>& out)
{
	if (item.hidden)
		return;

	switch (item.type)
	{
	case LottieShapeItem::Type::Path:
		appendFlattenedPath(evaluatePathProperty(item.path, frame), matrix, out);
		break;
	case LottieShapeItem::Type::Rect:
		appendFlattenedPath(makeRectPath(item, frame), matrix, out);
		break;
	case LottieShapeItem::Type::Ellipse:
		appendFlattenedPath(makeEllipsePath(item, frame), matrix, out);
		break;
	case LottieShapeItem::Type::Star:
		appendFlattenedPath(makeStarPath(item, frame), matrix, out);
		break;
	default:
		break;
	}
}

static void collectGeometry(const std::vector<LottieShapeItem>& items, const Matrix2D& matrix, f32 frame, std::vector<LottieContour>& out, u32 depth)
{
	if (depth > lottieMaxRenderDepth)
		return;

	for (const LottieShapeItem& item : items)
	{
		if (item.hidden)
			continue;

		if (item.type == LottieShapeItem::Type::Group)
		{
			f32 opacity = 1.0f;
			Matrix2D childMatrix = evaluateTransform(item.transform, frame, opacity);

			collectGeometry(item.items, matMul(matrix, childMatrix), frame, out, depth + 1);
		}
		else
		{
			appendGeometryItem(item, matrix, frame, out);
		}
	}
}

static f32 contourLength(const LottieContour& contour)
{
	if (contour.points.size() < 2)
		return 0.0f;

	f32 length = 0.0f;
	size_t count = contour.points.size();
	size_t segments = contour.closed ? count : count - 1;

	for (size_t i = 0; i < segments; ++i)
		length += contour.points[i].getDistance(contour.points[(i + 1) % count]);

	return length;
}

static LottieContour extractContourRange(const LottieContour& contour, f32 startDistance, f32 endDistance)
{
	LottieContour result;
	f32 total = contourLength(contour);

	if (total <= lottieMinDistance || endDistance <= startDistance)
		return result;

	startDistance = std::clamp(startDistance, 0.0f, total);
	endDistance = std::clamp(endDistance, 0.0f, total);

	if (endDistance - startDistance <= lottieMinDistance)
		return result;

	if (contour.closed && startDistance <= lottieMinDistance && endDistance >= total - lottieMinDistance)
		return contour;

	size_t count = contour.points.size();
	size_t segments = contour.closed ? count : count - 1;
	f32 accumulated = 0.0f;
	bool started = false;

	for (size_t i = 0; i < segments; ++i)
	{
		Point a = contour.points[i];
		Point b = contour.points[(i + 1) % count];
		f32 segmentLength = a.getDistance(b);

		if (segmentLength <= lottieMinDistance)
			continue;

		f32 segmentStart = accumulated;
		f32 segmentEnd = accumulated + segmentLength;

		accumulated = segmentEnd;

		if (segmentEnd <= startDistance + lottieMinDistance || segmentStart >= endDistance - lottieMinDistance)
			continue;

		f32 localStart = std::max(startDistance, segmentStart) - segmentStart;
		f32 localEnd = std::min(endDistance, segmentEnd) - segmentStart;
		f32 t0 = std::clamp(localStart / segmentLength, 0.0f, 1.0f);
		f32 t1 = std::clamp(localEnd / segmentLength, 0.0f, 1.0f);
		Point p0 = a + (b - a) * t0;
		Point p1 = a + (b - a) * t1;

		if (!started)
		{
			result.points.push_back(p0);
			started = true;
		}

		if (result.points.empty() || !result.points.back().isAlmosEqual(p1, lottieMinDistance))
			result.points.push_back(p1);
	}

	return result;
}

static void dashContour(const LottieContour& contour, const std::vector<f32>& pattern, f32 phase, std::vector<LottieContour>& out)
{
	if (pattern.empty())
		return;

	f32 patternLength = 0.0f;

	for (f32 value : pattern)
		patternLength += value;

	if (patternLength <= lottieMinDistance)
		return;

	f32 length = contourLength(contour);

	if (length <= lottieMinDistance)
		return;

	phase = fmodf(phase, patternLength);

	if (phase < 0.0f)
		phase += patternLength;

	u32 patternIndex = 0;
	f32 segmentLength = pattern[0];
	bool drawing = true;
	f32 remainingPhase = phase;

	while (remainingPhase >= segmentLength && segmentLength > lottieMinDistance)
	{
		remainingPhase -= segmentLength;
		patternIndex = (patternIndex + 1) % (u32)pattern.size();
		drawing = !drawing;
		segmentLength = pattern[patternIndex];
	}

	f32 remaining = segmentLength - remainingPhase;
	f32 position = 0.0f;

	while (position < length - lottieMinDistance)
	{
		f32 step = std::min(remaining, length - position);

		if (drawing && step > lottieMinDistance)
		{
			LottieContour dash = extractContourRange(contour, position, position + step);

			if (dash.points.size() >= 2)
				out.push_back(std::move(dash));
		}

		position += step;
		patternIndex = (patternIndex + 1) % (u32)pattern.size();
		drawing = !drawing;
		remaining = pattern[patternIndex];
	}
}

static void trimContours(std::vector<LottieContour>& contours, const LottieShapeItem& trim, f32 frame)
{
	f32 start = evaluateNumber(trim.trimStart, frame, 0.0f) / 100.0f;
	f32 end = evaluateNumber(trim.trimEnd, frame, 100.0f) / 100.0f;
	f32 offset = evaluateNumber(trim.trimOffset, frame, 0.0f) / 360.0f;

	if (end < start)
		std::swap(start, end);

	start = std::clamp(start, 0.0f, 1.0f);
	end = std::clamp(end, 0.0f, 1.0f);

	f32 range = end - start;

	if (range <= 0.00001f)
	{
		contours.clear();
		return;
	}

	if (range >= 0.99999f)
		return;

	if (trim.trimMultiple == 2)
	{
		for (LottieContour& contour : contours)
		{
			f32 total = contourLength(contour);

			if (total <= lottieMinDistance)
			{
				contour = LottieContour();
				continue;
			}

			f32 startFraction = start + offset;
			f32 endFraction = end + offset;

			if (contour.closed)
			{
				startFraction = fmodf(startFraction, 1.0f);

				if (startFraction < 0.0f)
					startFraction += 1.0f;

				f32 localEnd = startFraction + range;

				if (localEnd <= 1.0f)
				{
					contour = extractContourRange(contour, startFraction * total, localEnd * total);
				}
				else
				{
					LottieContour firstPart = extractContourRange(contour, startFraction * total, total);
					LottieContour secondPart = extractContourRange(contour, 0.0f, (localEnd - 1.0f) * total);

					if (firstPart.points.empty())
					{
						contour = std::move(secondPart);
					}
					else
					{
						size_t firstIndex = 0;

						if (!secondPart.points.empty() && !firstPart.points.empty()
							&& firstPart.points.back().isAlmosEqual(secondPart.points.front(), lottieMinDistance))
							firstIndex = 1;

						for (size_t i = firstIndex; i < secondPart.points.size(); ++i)
							firstPart.points.push_back(secondPart.points[i]);

						contour = std::move(firstPart);
					}
				}
			}
			else
			{
				startFraction = std::clamp(startFraction, 0.0f, 1.0f);
				endFraction = std::clamp(endFraction, 0.0f, 1.0f);

				if (endFraction <= startFraction)
				{
					contour = LottieContour();
					continue;
				}

				contour = extractContourRange(contour, startFraction * total, endFraction * total);
			}
		}
	}
	else
	{
		std::vector<f32> lengths(contours.size(), 0.0f);
		f32 totalLength = 0.0f;

		for (size_t i = 0; i < contours.size(); ++i)
		{
			lengths[i] = contourLength(contours[i]);
			totalLength += lengths[i];
		}

		if (totalLength <= lottieMinDistance)
		{
			contours.clear();
			return;
		}

		f32 startFraction = start + offset;
		f32 endFraction = end + offset;

		if (fabsf(offset) > 0.00001f)
		{
			startFraction = fmodf(startFraction, 1.0f);

			if (startFraction < 0.0f)
				startFraction += 1.0f;

			endFraction = startFraction + range;
		}

		std::vector<LottieContour> result;

		auto processRange = [&](f32 globalStart, f32 globalEnd)
		{
			if (globalEnd <= globalStart)
				return;

			f32 accumulated = 0.0f;

			for (size_t i = 0; i < contours.size(); ++i)
			{
				f32 length = lengths[i];
				f32 contourStart = accumulated;
				f32 contourEnd = accumulated + length;

				accumulated = contourEnd;

				if (length <= lottieMinDistance)
					continue;

				f32 overlapStart = std::max(globalStart, contourStart);
				f32 overlapEnd = std::min(globalEnd, contourEnd);

				if (overlapEnd <= overlapStart + lottieMinDistance)
					continue;

				LottieContour rangeContour = extractContourRange(contours[i], overlapStart - contourStart, overlapEnd - contourStart);

				if (rangeContour.points.size() >= 2)
					result.push_back(std::move(rangeContour));
			}
		};

		if (endFraction <= 1.0f)
		{
			processRange(startFraction * totalLength, endFraction * totalLength);
		}
		else
		{
			processRange(startFraction * totalLength, totalLength);
			processRange(0.0f, (endFraction - 1.0f) * totalLength);
		}

		contours = std::move(result);
	}
}

static void applyTrims(
	std::vector<LottieContour>& contours,
	const std::vector<const LottieShapeItem*>& trims,
	f32 frame)
{
	for (const LottieShapeItem* trim : trims)
	{
		if (contours.empty())
			break;

		trimContours(contours, *trim, frame);
	}
}

struct LottieFillEdge
{
	Point a;
	Point b;
};

struct LottieFillCrossing
{
	const LottieFillEdge* edge;
	f32 x;
	i32 direction;
};

struct LottieFillInterval
{
	const LottieFillEdge* leftEdge;
	const LottieFillEdge* rightEdge;
	f32 leftX;
	f32 rightX;
};

static void collectFillEdges(const std::vector<LottieContour>& contours, std::vector<LottieFillEdge>& edges, std::vector<f32>& ys)
{
	for (const LottieContour& contour : contours)
	{
		if (contour.points.size() < 3)
			continue;

		size_t count = contour.points.size();

		for (size_t i = 0; i < count; ++i)
		{
			const Point& a = contour.points[i];
			const Point& b = contour.points[(i + 1) % count];

			if (fabsf(a.y - b.y) <= lottieMinDistance)
				continue;

			edges.push_back({ a, b });
			ys.push_back(a.y);
			ys.push_back(b.y);
		}
	}
}

static void computeFillIntervals(
	const std::vector<LottieFillEdge>& edges,
	f32 midY,
	i32 fillRule,
	std::vector<LottieFillCrossing>& crossings,
	std::vector<LottieFillInterval>& intervals)
{
	crossings.clear();
	intervals.clear();

	for (const LottieFillEdge& edge : edges)
	{
		f32 minY = std::min(edge.a.y, edge.b.y);
		f32 maxY = std::max(edge.a.y, edge.b.y);

		if (midY <= minY || midY >= maxY)
			continue;

		f32 t = (midY - edge.a.y) / (edge.b.y - edge.a.y);
		f32 x = edge.a.x + (edge.b.x - edge.a.x) * t;
		i32 direction = edge.b.y > edge.a.y ? 1 : -1;

		crossings.push_back({ &edge, x, direction });
	}

	if (crossings.size() < 2)
		return;

	std::sort(crossings.begin(), crossings.end(), [](const LottieFillCrossing& left, const LottieFillCrossing& right)
	{
		return left.x < right.x;
	});

	i32 winding = 0;

	for (size_t i = 0; i + 1 < crossings.size(); ++i)
	{
		winding += crossings[i].direction;

		bool inside = fillRule == 2 ? ((std::abs(winding) % 2) != 0) : (winding != 0);

		if (!inside)
			continue;

		intervals.push_back({
			crossings[i].edge,
			crossings[i + 1].edge,
			crossings[i].x,
			crossings[i + 1].x
		});
	}
}

static f32 fillEdgeXAt(const LottieFillEdge& edge, f32 y)
{
	f32 dy = edge.b.y - edge.a.y;

	if (fabsf(dy) <= lottieMinDistance)
		return edge.a.x;

	return edge.a.x + (edge.b.x - edge.a.x) * ((y - edge.a.y) / dy);
}

struct LottieGradientRuntime
{
	const LottieGradient* gradient = nullptr;
	Matrix2D screenToLocal;
	Point startLocal;
	Point directionLocal;
	f32 directionLengthSq = 0.0f;
	f32 radialRadius = 0.0f;
	f32 opacity = 1.0f;

	f32 coordinate(const Point& screenPoint) const
	{
		Point local = matApplyPoint(screenToLocal, screenPoint);

		if (gradient->isRadial)
		{
			if (radialRadius <= lottieMinDistance)
				return 1.0f;

			return local.getDistance(startLocal) / radialRadius;
		}

		if (directionLengthSq <= lottieMinDistance)
			return 0.0f;

		return ((local.x - startLocal.x) * directionLocal.x + (local.y - startLocal.y) * directionLocal.y) / directionLengthSq;
	}

	Color colorFromT(f32 t) const
	{
		Color color = Color::white;
		const auto& colorStops = gradient->colorStops;

		if (!colorStops.empty())
		{
			if (t <= colorStops.front().position)
			{
				color = colorStops.front().color;
			}
			else if (t >= colorStops.back().position)
			{
				color = colorStops.back().color;
			}
			else
			{
				for (size_t i = 0; i + 1 < colorStops.size(); ++i)
				{
					const LottieGradientColorStop& left = colorStops[i];
					const LottieGradientColorStop& right = colorStops[i + 1];

					if (t <= right.position)
					{
						f32 span = right.position - left.position;
						f32 f = span > lottieMinDistance ? (t - left.position) / span : 0.0f;

						f = std::clamp(f, 0.0f, 1.0f);
						color = Color(
							left.color.r + (right.color.r - left.color.r) * f,
							left.color.g + (right.color.g - left.color.g) * f,
							left.color.b + (right.color.b - left.color.b) * f,
							1.0f);
						break;
					}
				}
			}
		}

		f32 alpha = 1.0f;
		const auto& alphaStops = gradient->alphaStops;

		if (!alphaStops.empty())
		{
			if (t <= alphaStops.front().position)
			{
				alpha = alphaStops.front().alpha;
			}
			else if (t >= alphaStops.back().position)
			{
				alpha = alphaStops.back().alpha;
			}
			else
			{
				for (size_t i = 0; i + 1 < alphaStops.size(); ++i)
				{
					const LottieGradientAlphaStop& left = alphaStops[i];
					const LottieGradientAlphaStop& right = alphaStops[i + 1];

					if (t <= right.position)
					{
						f32 span = right.position - left.position;
						f32 f = span > lottieMinDistance ? (t - left.position) / span : 0.0f;

						f = std::clamp(f, 0.0f, 1.0f);
						alpha = left.alpha + (right.alpha - left.alpha) * f;
						break;
					}
				}
			}
		}

		color.a = alpha * opacity;
		return color;
	}

	Color colorAt(const Point& screenPoint) const
	{
		return colorFromT(coordinate(screenPoint));
	}
};

static bool setupGradientRuntime(
	const LottieGradient& gradient,
	const Matrix2D& matrix,
	f32 frame,
	f32 alpha,
	LottieGradientRuntime& runtime)
{
	if (gradient.colorStops.empty())
		return false;

	if (!invertMatrix2D(matrix, runtime.screenToLocal))
		return false;

	runtime.gradient = &gradient;
	runtime.startLocal = evaluatePoint(gradient.start, frame, Point(0.0f, 0.0f));

	Point endLocal = evaluatePoint(gradient.end, frame, Point(0.0f, 0.0f));

	runtime.directionLocal = endLocal - runtime.startLocal;
	runtime.directionLengthSq = runtime.directionLocal.getSquaredLength();
	runtime.radialRadius = endLocal.getDistance(runtime.startLocal);

	f32 gradientOpacity = evaluateNumber(gradient.opacity, frame, 100.0f) / 100.0f;

	runtime.opacity = std::clamp(alpha * gradientOpacity, 0.0f, 1.0f);
	return runtime.opacity > 0.001f;
}

struct LottieGradientVertex
{
	Point point;
	f32 t = 0.0f;
};

static u32 clipGradientPolygon(
	const LottieGradientVertex* input,
	u32 inputCount,
	f32 bound,
	bool keepGreater,
	LottieGradientVertex* output)
{
	u32 outputCount = 0;

	if (inputCount == 0)
		return 0;

	for (u32 i = 0; i < inputCount; ++i)
	{
		const LottieGradientVertex& a = input[i];
		const LottieGradientVertex& b = input[(i + 1) % inputCount];
		bool aInside = keepGreater ? a.t >= bound : a.t <= bound;
		bool bInside = keepGreater ? b.t >= bound : b.t <= bound;

		if (aInside && bInside)
		{
			output[outputCount++] = b;
		}
		else if (aInside && !bInside)
		{
			f32 denominator = b.t - a.t;
			f32 f = fabsf(denominator) > 0.000001f ? (bound - a.t) / denominator : 0.0f;

			f = std::clamp(f, 0.0f, 1.0f);
			output[outputCount++] = { a.point + (b.point - a.point) * f, bound };
		}
		else if (!aInside && bInside)
		{
			f32 denominator = b.t - a.t;
			f32 f = fabsf(denominator) > 0.000001f ? (bound - a.t) / denominator : 0.0f;

			f = std::clamp(f, 0.0f, 1.0f);
			output[outputCount++] = { a.point + (b.point - a.point) * f, bound };
			output[outputCount++] = b;
		}
	}

	return outputCount;
}

static void emitColoredTriangle(const Point& p1, const Point& p2, const Point& p3, const Color& c1, const Color& c2, const Color& c3)
{
	ctx->renderer.cmdDrawSolidTriangle(p1, p2, p3, c1.getRgba(), c2.getRgba(), c3.getRgba());
}

static f32 gradientColorDifference(const Color& a, const Color& b)
{
	return std::max(
		std::max(fabsf(a.r - b.r), fabsf(a.g - b.g)),
		std::max(fabsf(a.b - b.b), fabsf(a.a - b.a)));
}

static Color gradientColorAverage(const Color& a, const Color& b)
{
	return Color((a.r + b.r) * 0.5f, (a.g + b.g) * 0.5f, (a.b + b.b) * 0.5f, (a.a + b.a) * 0.5f);
}

static void emitRadialGradientTriangleRecursive(
	const Point& a,
	const Point& b,
	const Point& c,
	const Color& ca,
	const Color& cb,
	const Color& cc,
	const LottieGradientRuntime& gradient,
	u32 depth)
{
	Point mAB((a.x + b.x) * 0.5f, (a.y + b.y) * 0.5f);
	Point mBC((b.x + c.x) * 0.5f, (b.y + c.y) * 0.5f);
	Point mCA((c.x + a.x) * 0.5f, (c.y + a.y) * 0.5f);
	Color cAB = gradient.colorAt(mAB);
	Color cBC = gradient.colorAt(mBC);
	Color cCA = gradient.colorAt(mCA);
	const f32 tolerance = 0.02f;
	bool split = depth < 5 && (
		gradientColorDifference(cAB, gradientColorAverage(ca, cb)) > tolerance
		|| gradientColorDifference(cBC, gradientColorAverage(cb, cc)) > tolerance
		|| gradientColorDifference(cCA, gradientColorAverage(cc, ca)) > tolerance);

	if (!split)
	{
		emitColoredTriangle(a, b, c, ca, cb, cc);
		return;
	}

	emitRadialGradientTriangleRecursive(a, mAB, mCA, ca, cAB, cCA, gradient, depth + 1);
	emitRadialGradientTriangleRecursive(mAB, b, mBC, cAB, cb, cBC, gradient, depth + 1);
	emitRadialGradientTriangleRecursive(mCA, mBC, c, cCA, cBC, cc, gradient, depth + 1);
	emitRadialGradientTriangleRecursive(mAB, mBC, mCA, cAB, cBC, cCA, gradient, depth + 1);
}

static void emitGradientTriangle(
	const Point& p1,
	const Point& p2,
	const Point& p3,
	const LottieGradientRuntime& gradient)
{
	if (!gradient.gradient)
		return;

	if (!gradient.gradient->isRadial)
	{
		f32 t1 = std::clamp(gradient.coordinate(p1), 0.0f, 1.0f);
		f32 t2 = std::clamp(gradient.coordinate(p2), 0.0f, 1.0f);
		f32 t3 = std::clamp(gradient.coordinate(p3), 0.0f, 1.0f);
		LottieGradientVertex polygon[8] = {
			{ p1, t1 },
			{ p2, t2 },
			{ p3, t3 }
		};
		const std::vector<f32>& breaks = gradient.gradient->stopBreaks;
		f32 minT = std::min(t1, std::min(t2, t3));
		f32 maxT = std::max(t1, std::max(t2, t3));

		for (size_t i = 0; i + 1 < breaks.size(); ++i)
		{
			if (breaks[i + 1] < minT || breaks[i] > maxT)
				continue;

			LottieGradientVertex lower[8];
			LottieGradientVertex clipped[8];
			u32 lowerCount = clipGradientPolygon(polygon, 3, breaks[i], true, lower);

			if (lowerCount < 3)
				continue;

			u32 clippedCount = clipGradientPolygon(lower, lowerCount, breaks[i + 1], false, clipped);

			if (clippedCount < 3)
				continue;

			Color c0 = gradient.colorFromT(clipped[0].t);

			for (u32 k = 1; k + 1 < clippedCount; ++k)
			{
				Color c1 = gradient.colorFromT(clipped[k].t);
				Color c2 = gradient.colorFromT(clipped[k + 1].t);

				emitColoredTriangle(clipped[0].point, clipped[k].point, clipped[k + 1].point, c0, c1, c2);
			}
		}

		return;
	}

	Color c1 = gradient.colorAt(p1);
	Color c2 = gradient.colorAt(p2);
	Color c3 = gradient.colorAt(p3);

	emitRadialGradientTriangleRecursive(p1, p2, p3, c1, c2, c3, gradient, 0);
}

static void drawFilledContours(
	const std::vector<LottieContour>& contours,
	const Color& color,
	i32 fillRule,
	const std::vector<LottieContour>* clipContours = nullptr,
	const LottieGradientRuntime* gradient = nullptr)
{
	std::vector<LottieFillEdge> edges;
	std::vector<f32> ys;

	collectFillEdges(contours, edges, ys);

	if (edges.empty())
		return;

	std::vector<LottieFillEdge> clipEdges;
	std::vector<f32> clipYs;
	const bool hasClip = clipContours && !clipContours->empty();

	if (hasClip)
	{
		collectFillEdges(*clipContours, clipEdges, clipYs);

		if (clipEdges.empty())
			return;

		ys.insert(ys.end(), clipYs.begin(), clipYs.end());
	}

	std::sort(ys.begin(), ys.end());

	std::vector<f32> uniqueYs;

	uniqueYs.reserve(ys.size());

	for (f32 y : ys)
	{
		if (uniqueYs.empty() || fabsf(y - uniqueYs.back()) > lottieMinDistance)
			uniqueYs.push_back(y);
	}

	if (uniqueYs.size() < 2)
		return;

	Rgba32 rgba = color.getRgba();
	std::vector<LottieFillCrossing> crossings;
	std::vector<LottieFillInterval> intervals;
	std::vector<LottieFillCrossing> clipCrossings;
	std::vector<LottieFillInterval> clipIntervals;

	auto emitTriangle = [&](const Point& a, const Point& b, const Point& c)
	{
		if (gradient)
			emitGradientTriangle(a, b, c, *gradient);
		else
			ctx->renderer.cmdDrawSolidTriangle(a, b, c, rgba, rgba, rgba);
	};

	for (size_t k = 0; k + 1 < uniqueYs.size(); ++k)
	{
		f32 y0 = uniqueYs[k];
		f32 y1 = uniqueYs[k + 1];

		if (y1 - y0 <= lottieMinDistance)
			continue;

		f32 midY = (y0 + y1) * 0.5f;

		computeFillIntervals(edges, midY, fillRule, crossings, intervals);

		if (intervals.empty())
			continue;

		if (hasClip)
		{
			computeFillIntervals(clipEdges, midY, 1, clipCrossings, clipIntervals);

			for (const LottieFillInterval& fillInterval : intervals)
			{
				for (const LottieFillInterval& clipInterval : clipIntervals)
				{
					f32 leftX = std::max(fillInterval.leftX, clipInterval.leftX);
					f32 rightX = std::min(fillInterval.rightX, clipInterval.rightX);

					if (rightX - leftX <= lottieMinDistance)
						continue;

					const LottieFillEdge* leftEdge = fillInterval.leftX >= clipInterval.leftX
						? fillInterval.leftEdge
						: clipInterval.leftEdge;
					const LottieFillEdge* rightEdge = fillInterval.rightX <= clipInterval.rightX
						? fillInterval.rightEdge
						: clipInterval.rightEdge;
					Point leftTop(fillEdgeXAt(*leftEdge, y0), y0);
					Point leftBottom(fillEdgeXAt(*leftEdge, y1), y1);
					Point rightTop(fillEdgeXAt(*rightEdge, y0), y0);
					Point rightBottom(fillEdgeXAt(*rightEdge, y1), y1);

					if (rightTop.x - leftTop.x <= lottieMinDistance && rightBottom.x - leftBottom.x <= lottieMinDistance)
						continue;

					emitTriangle(leftTop, leftBottom, rightBottom);
					emitTriangle(leftTop, rightBottom, rightTop);
				}
			}
		}
		else
		{
			for (const LottieFillInterval& interval : intervals)
			{
				Point leftTop(fillEdgeXAt(*interval.leftEdge, y0), y0);
				Point leftBottom(fillEdgeXAt(*interval.leftEdge, y1), y1);
				Point rightTop(fillEdgeXAt(*interval.rightEdge, y0), y0);
				Point rightBottom(fillEdgeXAt(*interval.rightEdge, y1), y1);

				if (rightTop.x - leftTop.x <= lottieMinDistance && rightBottom.x - leftBottom.x <= lottieMinDistance)
					continue;

				emitTriangle(leftTop, leftBottom, rightBottom);
				emitTriangle(leftTop, rightBottom, rightTop);
			}
		}
	}
}

static void appendStrokeSegmentQuads(const LottieContour& contour, f32 halfWidth, std::vector<LottieContour>& out)
{
	size_t count = contour.points.size();

	if (count < 2 || halfWidth <= lottieMinDistance)
		return;

	size_t segments = contour.closed ? count : count - 1;

	for (size_t i = 0; i < segments; i++)
	{
		const Point& a = contour.points[i];
		const Point& b = contour.points[(i + 1) % count];
		Point delta = b - a;
		f32 length = delta.getLength();

		if (length <= lottieMinDistance)
			continue;

		Point normal(-delta.y / length * halfWidth, delta.x / length * halfWidth);
		LottieContour quad;
		quad.closed = true;
		quad.points.push_back(a + normal);
		quad.points.push_back(b + normal);
		quad.points.push_back(b - normal);
		quad.points.push_back(a - normal);
		out.push_back(std::move(quad));
	}
}

static void invertClipContours(std::vector<LottieContour>& contours)
{
	if (contours.empty())
		return;

	f32 minX = FLT_MAX;
	f32 minY = FLT_MAX;
	f32 maxX = -FLT_MAX;
	f32 maxY = -FLT_MAX;

	for (const LottieContour& contour : contours)
	{
		for (const Point& point : contour.points)
		{
			minX = std::min(minX, point.x);
			minY = std::min(minY, point.y);
			maxX = std::max(maxX, point.x);
			maxY = std::max(maxY, point.y);
		}
	}

	if (minX > maxX || minY > maxY)
		return;

	f32 margin = std::max(std::max(maxX - minX, maxY - minY), 1.0f) * 4.0f + 1000.0f;
	LottieContour outer;
	outer.closed = true;
	outer.points.push_back(Point(minX - margin, minY - margin));
	outer.points.push_back(Point(maxX + margin, minY - margin));
	outer.points.push_back(Point(maxX + margin, maxY + margin));
	outer.points.push_back(Point(minX - margin, maxY + margin));
	contours.push_back(std::move(outer));
}

static void intersectFillContours(
	const std::vector<LottieContour>& contours,
	const std::vector<LottieContour>& clipContours,
	std::vector<LottieContour>& out)
{
	if (contours.empty() || clipContours.empty())
		return;

	std::vector<LottieFillEdge> edges;
	std::vector<LottieFillEdge> clipEdges;
	std::vector<f32> ys;
	std::vector<f32> clipYs;

	collectFillEdges(contours, edges, ys);
	collectFillEdges(clipContours, clipEdges, clipYs);

	if (edges.empty() || clipEdges.empty())
		return;

	ys.insert(ys.end(), clipYs.begin(), clipYs.end());
	std::sort(ys.begin(), ys.end());

	std::vector<f32> uniqueYs;

	for (f32 y : ys)
	{
		if (uniqueYs.empty() || fabsf(y - uniqueYs.back()) > lottieMinDistance)
			uniqueYs.push_back(y);
	}

	std::vector<LottieFillCrossing> crossings;
	std::vector<LottieFillCrossing> clipCrossings;
	std::vector<LottieFillInterval> intervals;
	std::vector<LottieFillInterval> clipIntervals;

	for (size_t k = 0; k + 1 < uniqueYs.size(); ++k)
	{
		f32 y0 = uniqueYs[k];
		f32 y1 = uniqueYs[k + 1];

		if (y1 - y0 <= lottieMinDistance)
			continue;

		f32 midY = (y0 + y1) * 0.5f;

		computeFillIntervals(edges, midY, 1, crossings, intervals);
		computeFillIntervals(clipEdges, midY, 1, clipCrossings, clipIntervals);

		for (const LottieFillInterval& interval : intervals)
		{
			for (const LottieFillInterval& clipInterval : clipIntervals)
			{
				f32 leftX = std::max(interval.leftX, clipInterval.leftX);
				f32 rightX = std::min(interval.rightX, clipInterval.rightX);

				if (rightX - leftX <= lottieMinDistance)
					continue;

				const LottieFillEdge* leftEdge = interval.leftX >= clipInterval.leftX
					? interval.leftEdge
					: clipInterval.leftEdge;
				const LottieFillEdge* rightEdge = interval.rightX <= clipInterval.rightX
					? interval.rightEdge
					: clipInterval.rightEdge;

				LottieContour piece;
				piece.closed = true;
				piece.points.push_back(Point(fillEdgeXAt(*leftEdge, y0), y0));
				piece.points.push_back(Point(fillEdgeXAt(*leftEdge, y1), y1));
				piece.points.push_back(Point(fillEdgeXAt(*rightEdge, y1), y1));
				piece.points.push_back(Point(fillEdgeXAt(*rightEdge, y0), y0));
				out.push_back(std::move(piece));
			}
		}
	}
}

static bool pointInContours(const std::vector<LottieContour>& contours, const Point& point)
{
	bool inside = false;

	for (const LottieContour& contour : contours)
	{
		size_t count = contour.points.size();

		if (count < 2)
			continue;

		for (size_t i = 0, j = count - 1; i < count; j = i++)
		{
			const Point& a = contour.points[j];
			const Point& b = contour.points[i];

			if ((a.y > point.y) != (b.y > point.y))
			{
				f32 x = a.x + (b.x - a.x) * ((point.y - a.y) / (b.y - a.y));

				if (x > point.x)
					inside = !inside;
			}
		}
	}

	return inside;
}

static void clipSegmentToContours(
	const Point& a,
	const Point& b,
	const std::vector<LottieContour>& clipContours,
	std::vector<LottieContour>& out)
{
	Point ab = b - a;
	std::vector<f32> splits;

	splits.push_back(0.0f);
	splits.push_back(1.0f);

	for (const LottieContour& contour : clipContours)
	{
		size_t count = contour.points.size();

		if (count < 2)
			continue;

		for (size_t i = 0; i < count; ++i)
		{
			const Point& p = contour.points[i];
			const Point& q = contour.points[(i + 1) % count];
			Point pq = q - p;
			Point ap = p - a;
			f32 denom = ab.x * pq.y - ab.y * pq.x;

			if (fabsf(denom) <= 0.000001f)
				continue;

			f32 t = (ap.x * pq.y - ap.y * pq.x) / denom;
			f32 u = (ap.x * ab.y - ap.y * ab.x) / denom;

			if (t > 0.0001f && t < 0.9999f && u >= -0.0001f && u <= 1.0001f)
				splits.push_back(t);
		}
	}

	std::sort(splits.begin(), splits.end());

	for (size_t i = 0; i + 1 < splits.size(); ++i)
	{
		f32 t0 = splits[i];
		f32 t1 = splits[i + 1];

		if (fabsf(t1 - t0) <= 0.0001f)
			continue;

		Point mid = a + ab * ((t0 + t1) * 0.5f);

		if (!pointInContours(clipContours, mid))
			continue;

		LottieContour segment;

		segment.points.push_back(a + ab * t0);
		segment.points.push_back(a + ab * t1);
		out.push_back(std::move(segment));
	}
}

static void clipStrokeContours(
	const std::vector<LottieContour>& contours,
	const std::vector<LottieContour>& clipContours,
	std::vector<LottieContour>& out)
{
	for (const LottieContour& contour : contours)
	{
		size_t count = contour.points.size();

		if (count < 2)
			continue;

		size_t segments = contour.closed ? count : count - 1;
		std::vector<LottieContour> contourOut;

		for (size_t i = 0; i < segments; ++i)
		{
			std::vector<LottieContour> pieces;
			clipSegmentToContours(contour.points[i], contour.points[(i + 1) % count], clipContours, pieces);

			for (auto& piece : pieces)
			{
				if (!contourOut.empty() && !contourOut.back().points.empty()
					&& contourOut.back().points.back().isAlmosEqual(piece.points.front(), lottieMinDistance))
				{
					contourOut.back().points.insert(contourOut.back().points.end(), piece.points.begin() + 1, piece.points.end());
				}
				else
				{
					contourOut.push_back(std::move(piece));
				}
			}
		}

		for (auto& piece : contourOut)
			out.push_back(std::move(piece));
	}
}

static void drawFilledCircle(const Point& center, f32 radius, const Rgba32 color)
{
	if (radius <= 0.0f)
		return;

	const u32 segments = 12;
	Point previous(center.x + radius, center.y);

	for (u32 i = 1; i <= segments; ++i)
	{
		f32 angle = 2.0f * lottiePi * (f32)i / (f32)segments;
		Point current(center.x + cosf(angle) * radius, center.y + sinf(angle) * radius);

		ctx->renderer.cmdDrawSolidTriangle(center, previous, current, color, color, color);
		previous = current;
	}
}

static void drawSolidSquareCap(
	const Point& center,
	const Point& intoDirection,
	f32 halfWidth,
	const Rgba32 color)
{
	Point direction = intoDirection.getNormalized();

	if (direction.getSquaredLength() <= lottieMinDistance)
		return;

	Point normal(-direction.y, direction.x);
	Point back = center - direction * halfWidth;
	Point a = center + normal * halfWidth;
	Point b = center - normal * halfWidth;
	Point c = back - normal * halfWidth;
	Point d = back + normal * halfWidth;

	ctx->renderer.cmdDrawSolidTriangle(a, b, c, color, color, color);
	ctx->renderer.cmdDrawSolidTriangle(a, c, d, color, color, color);
}

static Point gradientRotateVector(const Point& vector, f32 radians)
{
	f32 c = cosf(radians);
	f32 s = sinf(radians);

	return { vector.x * c - vector.y * s, vector.x * s + vector.y * c };
}

static void drawGradientRoundCap(
	const Point& center,
	const Point& intoDirection,
	f32 halfWidth,
	const LottieGradientRuntime& gradient)
{
	Point direction = intoDirection.getNormalized();

	if (direction.getSquaredLength() <= lottieMinDistance)
		return;

	Point normal(-direction.y, direction.x);
	const u32 segments = 12;
	Point previous = center + normal * halfWidth;

	for (u32 i = 1; i <= segments; ++i)
	{
		f32 angle = lottiePi * (f32)i / (f32)segments;
		Point current = center + gradientRotateVector(normal, angle) * halfWidth;

		emitGradientTriangle(center, previous, current, gradient);
		previous = current;
	}
}

static void drawGradientSquareCap(
	const Point& center,
	const Point& intoDirection,
	f32 halfWidth,
	const LottieGradientRuntime& gradient)
{
	Point direction = intoDirection.getNormalized();

	if (direction.getSquaredLength() <= lottieMinDistance)
		return;

	Point normal(-direction.y, direction.x);
	Point back = center - direction * halfWidth;
	Point a = center + normal * halfWidth;
	Point b = center - normal * halfWidth;
	Point c = back - normal * halfWidth;
	Point d = back + normal * halfWidth;

	emitGradientTriangle(a, b, c, gradient);
	emitGradientTriangle(a, c, d, gradient);
}

static void drawGradientStrokeContour(
	const LottieContour& contour,
	f32 width,
	i32 lineCap,
	i32 lineJoin,
	f32 miterLimit,
	const LottieGradientRuntime& gradient)
{
	size_t count = contour.points.size();

	if (count < 2)
		return;

	f32 halfWidth = width * 0.5f;

	if (halfWidth <= lottieMinDistance)
		return;

	std::vector<Point> leftPoints(count);
	std::vector<Point> rightPoints(count);

	for (size_t i = 0; i < count; ++i)
	{
		Point previousDirection;
		Point nextDirection;
		bool hasPrevious = false;
		bool hasNext = false;

		if (contour.closed || i > 0)
		{
			Point previous = contour.points[(i + count - 1) % count];
			Point current = contour.points[i];

			previousDirection = current - previous;
			hasPrevious = previousDirection.getSquaredLength() > lottieMinDistance;

			if (hasPrevious)
				previousDirection.normalize();
		}

		if (contour.closed || i + 1 < count)
		{
			Point current = contour.points[i];
			Point next = contour.points[(i + 1) % count];

			nextDirection = next - current;
			hasNext = nextDirection.getSquaredLength() > lottieMinDistance;

			if (hasNext)
				nextDirection.normalize();
		}

		Point previousNormal = hasPrevious ? Point(-previousDirection.y, previousDirection.x) : Point();
		Point nextNormal = hasNext ? Point(-nextDirection.y, nextDirection.x) : Point();
		Point offset;

		if (hasPrevious && hasNext)
		{
			Point normalSum = previousNormal + nextNormal;
			f32 length = normalSum.getLength();
			Point miter = length > lottieMinDistance ? normalSum.getNormalized() : nextNormal;
			f32 scale = 1.0f;

			if (lineJoin == 1)
			{
				f32 dot = miter.dot(nextNormal);

				if (fabsf(dot) > 0.0001f)
					scale = 1.0f / dot;

				f32 limit = miterLimit > 0.0f ? miterLimit : 4.0f;

				scale = std::clamp(scale, -limit, limit);
			}

			offset = miter * (halfWidth * scale);
		}
		else if (hasNext)
		{
			offset = nextNormal * halfWidth;
		}
		else if (hasPrevious)
		{
			offset = previousNormal * halfWidth;
		}

		leftPoints[i] = contour.points[i] + offset;
		rightPoints[i] = contour.points[i] - offset;
	}

	size_t segmentCount = contour.closed ? count : count - 1;

	for (size_t segment = 0; segment < segmentCount; ++segment)
	{
		size_t i = segment;
		size_t j = (segment + 1) % count;
		Point left0 = leftPoints[i];
		Point right0 = rightPoints[i];
		Point left1 = leftPoints[j];
		Point right1 = rightPoints[j];

		emitGradientTriangle(left0, right0, right1, gradient);
		emitGradientTriangle(left0, right1, left1, gradient);
	}

	if (!contour.closed && lineCap != 1)
	{
		Point startDirection = contour.points[1] - contour.points[0];
		Point endDirection = contour.points[count - 2] - contour.points[count - 1];

		if (lineCap == 2)
		{
			drawGradientRoundCap(contour.points.front(), startDirection, halfWidth, gradient);
			drawGradientRoundCap(contour.points.back(), endDirection, halfWidth, gradient);
		}
		else if (lineCap == 3)
		{
			drawGradientSquareCap(contour.points.front(), startDirection, halfWidth, gradient);
			drawGradientSquareCap(contour.points.back(), endDirection, halfWidth, gradient);
		}
	}
}

static void renderPaint(
	const LottieShapeItem& item,
	const std::vector<LottieContour>& contours,
	const Matrix2D& matrix,
	f32 alpha,
	f32 frame,
	const std::vector<LottieContour>* clipContours)
{
	if (contours.empty())
		return;

	bool isGradientPaint = item.type == LottieShapeItem::Type::GradientFill
		|| item.type == LottieShapeItem::Type::GradientStroke;
	const LottieProperty& opacityProperty = isGradientPaint ? item.gradient.opacity : item.opacity;
	f32 opacity = evaluateNumber(opacityProperty, frame, 100.0f) / 100.0f;
	f32 combinedAlpha = std::clamp(alpha * opacity, 0.0f, 1.0f);

	if (combinedAlpha <= 0.001f)
		return;

	if (item.type == LottieShapeItem::Type::Fill)
	{
		Color color = evaluateColor(item.color, frame, Color::white);

		color.a *= combinedAlpha;

		if (color.a <= 0.001f)
			return;

		drawFilledContours(contours, color, item.fillRule, clipContours);
	}
	else if (item.type == LottieShapeItem::Type::GradientFill)
	{
		LottieGradientRuntime gradient;

		if (!setupGradientRuntime(item.gradient, matrix, frame, alpha, gradient))
			return;

		drawFilledContours(contours, Color::white, item.fillRule, clipContours, &gradient);
	}
	else if (item.type == LottieShapeItem::Type::Stroke)
	{
		f32 determinant = matrix.a * matrix.d - matrix.b * matrix.c;
		f32 matrixScale = sqrtf(fabsf(determinant));

		if (matrixScale <= lottieMinDistance)
			matrixScale = 1.0f;

		f32 width = evaluateNumber(item.strokeWidth, frame, 1.0f) * matrixScale;

		if (width <= lottieMinDistance)
			return;

		Color color = evaluateColor(item.color, frame, Color::white);

		color.a *= combinedAlpha;

		if (color.a <= 0.001f)
			return;

		LineStyle lineStyle(color, std::max(width, 0.5f));

		lineStyle.miterLimit = (item.lineJoin == 2 || item.lineJoin == 3)
			? 1.0f
			: (item.miterLimit > 0.0f ? item.miterLimit : 4.0f);
		lineStyle.useAntiAliasing = true;

		lineStyle.stipplePhase = evaluateNumber(item.dashOffset, frame, 0.0f) * matrixScale;

		if (!item.dashValues.empty())
		{
			u32 dashCount = std::min<u32>((u32)item.dashValues.size(), LineStyle::stipplePatternMaxCount);
			bool valid = dashCount > 0;

			for (u32 i = 0; i < dashCount; ++i)
			{
				f32 dash = evaluateNumber(item.dashValues[i], frame, 0.0f) * matrixScale;

				if (dash <= lottieMinDistance)
				{
					valid = false;
					break;
				}

				lineStyle.stipplePattern[i] = dash;
			}

			if (valid)
			{
				lineStyle.stipplePatternCount = dashCount;
				lineStyle.useStipple = true;
			}
		}

		ctx->renderer.cmdSetLineStyle(lineStyle);

		Rgba32 capColor = color.getRgba();

		if (clipContours && !clipContours->empty())
		{
			std::vector<LottieContour> sourceContours;

			if (lineStyle.useStipple)
			{
				std::vector<f32> pattern(lineStyle.stipplePattern, lineStyle.stipplePattern + lineStyle.stipplePatternCount);

				for (const LottieContour& contour : contours)
					dashContour(contour, pattern, lineStyle.stipplePhase, sourceContours);
			}
			else
			{
				sourceContours = contours;
			}

			std::vector<LottieContour> quads;
			std::vector<LottieContour> clippedQuads;

			for (const LottieContour& contour : sourceContours)
				appendStrokeSegmentQuads(contour, std::max(width, 0.5f) * 0.5f, quads);

			intersectFillContours(quads, *clipContours, clippedQuads);

			if (!clippedQuads.empty())
				drawFilledContours(clippedQuads, color, 1);

			return;
		}

		for (const LottieContour& contour : contours)
		{
			if (contour.points.size() < 2)
				continue;

			ctx->renderer.cmdDrawPolyLine(contour.points.data(), (u32)contour.points.size(), contour.closed);

			if (!lineStyle.useStipple && !contour.closed && (item.lineCap == 2 || item.lineCap == 3))
			{
				f32 halfWidth = width * 0.5f;
				Point startDirection = contour.points[1] - contour.points[0];
				Point endDirection = contour.points[contour.points.size() - 2] - contour.points.back();

				if (item.lineCap == 2)
				{
					drawFilledCircle(contour.points.front(), halfWidth, capColor);
					drawFilledCircle(contour.points.back(), halfWidth, capColor);
				}
				else
				{
					drawSolidSquareCap(contour.points.front(), startDirection, halfWidth, capColor);
					drawSolidSquareCap(contour.points.back(), endDirection, halfWidth, capColor);
				}
			}
		}
	}
	else if (item.type == LottieShapeItem::Type::GradientStroke)
	{
		f32 determinant = matrix.a * matrix.d - matrix.b * matrix.c;
		f32 matrixScale = sqrtf(fabsf(determinant));

		if (matrixScale <= lottieMinDistance)
			matrixScale = 1.0f;

		f32 width = evaluateNumber(item.strokeWidth, frame, 1.0f) * matrixScale;

		if (width <= lottieMinDistance)
			return;

		LottieGradientRuntime gradient;

		if (!setupGradientRuntime(item.gradient, matrix, frame, alpha, gradient))
			return;

		std::vector<f32> dashPattern;
		f32 dashOffset = evaluateNumber(item.dashOffset, frame, 0.0f) * matrixScale;

		if (!item.dashValues.empty())
		{
			bool validDash = true;

			for (const LottieProperty& dashValue : item.dashValues)
			{
				f32 dash = evaluateNumber(dashValue, frame, 0.0f) * matrixScale;

				if (dash <= lottieMinDistance)
				{
					validDash = false;
					break;
				}

				dashPattern.push_back(dash);
			}

			if (validDash && dashPattern.size() % 2 != 0)
			{
				size_t dashCount = dashPattern.size();

				for (size_t i = 0; i < dashCount; i++)
					dashPattern.push_back(dashPattern[i]);
			}

			if (!validDash)
				dashPattern.clear();
		}

		if (clipContours && !clipContours->empty())
		{
			std::vector<LottieContour> sourceContours;

			for (const LottieContour& contour : contours)
			{
				if (!dashPattern.empty())
					dashContour(contour, dashPattern, dashOffset, sourceContours);
				else
					sourceContours.push_back(contour);
			}

			std::vector<LottieContour> quads;
			std::vector<LottieContour> clippedQuads;

			for (const LottieContour& contour : sourceContours)
				appendStrokeSegmentQuads(contour, width * 0.5f, quads);

			intersectFillContours(quads, *clipContours, clippedQuads);

			if (!clippedQuads.empty())
				drawFilledContours(clippedQuads, Color::white, 1, nullptr, &gradient);

			return;
		}

		i32 lineCap = item.lineCap;

		for (const LottieContour& contour : contours)
		{
			if (!dashPattern.empty())
			{
				std::vector<LottieContour> dashedContours;
				dashContour(contour, dashPattern, dashOffset, dashedContours);

				for (const LottieContour& dash : dashedContours)
					drawGradientStrokeContour(dash, width, lineCap, item.lineJoin, item.miterLimit, gradient);
			}
			else
			{
				drawGradientStrokeContour(contour, width, lineCap, item.lineJoin, item.miterLimit, gradient);
			}
		}
	}
}

static void renderScope(
	const std::vector<LottieShapeItem>& items,
	const Matrix2D& matrix,
	f32 alpha,
	f32 frame,
	const std::vector<const LottieShapeItem*>& inheritedTrims,
	const std::vector<LottieContour>* clipContours,
	u32 depth)
{
	if (depth > lottieMaxRenderDepth)
		return;

	std::vector<const LottieShapeItem*> localTrims = inheritedTrims;

	for (const LottieShapeItem& item : items)
	{
		if (!item.hidden && item.type == LottieShapeItem::Type::Trim)
			localTrims.push_back(&item);
	}

	std::vector<LottieContour> contours;

	collectGeometry(items, matrix, frame, contours, depth);
	applyTrims(contours, localTrims, frame);

	// lottie stores shape items top to bottom, draw them from the last to the first
	for (size_t i = items.size(); i-- > 0;)
	{
		const LottieShapeItem& item = items[i];

		if (item.hidden)
			continue;

		if (item.type == LottieShapeItem::Type::Fill
			|| item.type == LottieShapeItem::Type::Stroke
			|| item.type == LottieShapeItem::Type::GradientFill
			|| item.type == LottieShapeItem::Type::GradientStroke)
		{
			renderPaint(item, contours, matrix, alpha, frame, clipContours);
		}
		else if (item.type == LottieShapeItem::Type::Group)
		{
			f32 childOpacity = 1.0f;
			Matrix2D childTransform = evaluateTransform(item.transform, frame, childOpacity);
			Matrix2D childMatrix = matMul(matrix, childTransform);

			renderScope(item.items, childMatrix, alpha * childOpacity, frame, localTrims, clipContours, depth + 1);
		}
	}
}

static void collectScopeGeometryDirect(
	const std::vector<LottieShapeItem>& items,
	const Matrix2D& matrix,
	f32 frame,
	std::vector<LottieContour>& out)
{
	for (const LottieShapeItem& item : items)
	{
		if (item.hidden || item.type == LottieShapeItem::Type::Group)
			continue;

		appendGeometryItem(item, matrix, frame, out);
	}
}

static void collectShapeScopeContours(
	const std::vector<LottieShapeItem>& items,
	const Matrix2D& matrix,
	f32 frame,
	const std::vector<const LottieShapeItem*>& inheritedTrims,
	std::vector<LottieContour>& out,
	u32 depth)
{
	if (depth > lottieMaxRenderDepth)
		return;

	std::vector<const LottieShapeItem*> localTrims = inheritedTrims;
	bool hasPaint = false;

	for (const LottieShapeItem& item : items)
	{
		if (item.hidden)
			continue;

		if (item.type == LottieShapeItem::Type::Trim)
		{
			localTrims.push_back(&item);
		}
		else if (item.type == LottieShapeItem::Type::Fill)
		{
			f32 paintOpacity = evaluateNumber(item.opacity, frame, 100.0f) / 100.0f;
			Color paintColor = evaluateColor(item.color, frame, Color::white);

			if (paintOpacity * paintColor.a > 0.001f)
				hasPaint = true;
		}
		else if (item.type == LottieShapeItem::Type::GradientFill)
		{
			f32 paintOpacity = evaluateNumber(item.gradient.opacity, frame, 100.0f) / 100.0f;

			if (paintOpacity > 0.001f)
				hasPaint = true;
		}
	}

	if (hasPaint)
	{
		std::vector<LottieContour> contours;
		collectScopeGeometryDirect(items, matrix, frame, contours);
		applyTrims(contours, localTrims, frame);
		out.insert(out.end(), contours.begin(), contours.end());
	}

	for (const LottieShapeItem& item : items)
	{
		if (item.hidden || item.type != LottieShapeItem::Type::Group)
			continue;

		f32 childOpacity = 1.0f;
		Matrix2D childTransform = evaluateTransform(item.transform, frame, childOpacity);

		if (childOpacity <= 0.001f)
			continue;

		collectShapeScopeContours(item.items, matMul(matrix, childTransform), frame, localTrims, out, depth + 1);
	}
}

static bool findLayerIndexByInd(const std::vector<LottieLayer>& layers, i32 ind, size_t& outIndex)
{
	for (size_t i = 0; i < layers.size(); ++i)
	{
		if (layers[i].ind == ind)
		{
			outIndex = i;
			return true;
		}
	}

	return false;
}

static Matrix2D getLayerChainMatrix(
	const std::vector<LottieLayer>& layers,
	size_t index,
	f32 frame,
	f32& outOpacity,
	u32 depth)
{
	if (depth > 64 || index >= layers.size())
	{
		outOpacity = 1.0f;
		return matIdentity();
	}

	const LottieLayer& layer = layers[index];
	Matrix2D localMatrix = evaluateTransform(layer.transform, frame, outOpacity);

	if (layer.parent >= 0)
	{
		size_t parentIndex = 0;

		if (findLayerIndexByInd(layers, layer.parent, parentIndex) && parentIndex != index)
		{
			// parenting passes the transform down, the parent layer opacity is not inherited
			f32 parentOpacity = 1.0f;
			Matrix2D parentMatrix = getLayerChainMatrix(layers, parentIndex, frame, parentOpacity, depth + 1);

			localMatrix = matMul(parentMatrix, localMatrix);
		}
	}

	return localMatrix;
}

static void collectLayerContentContours(
	const LottieAnimationData* animation,
	const LottieLayer& layer,
	f32 frame,
	const Matrix2D& matrix,
	std::vector<LottieContour>& out,
	std::vector<size_t>& activeAssets,
	u32 depth);

static void collectLayerListContours(
	const LottieAnimationData* animation,
	const std::vector<LottieLayer>& layers,
	f32 frame,
	const Matrix2D& baseMatrix,
	std::vector<LottieContour>& out,
	std::vector<size_t>& activeAssets,
	u32 depth)
{
	if (depth > lottieMaxRenderDepth)
		return;

	for (size_t i = layers.size(); i-- > 0;)
	{
		const LottieLayer& layer = layers[i];

		if (layer.hidden || layer.isMatteSource)
			continue;

		if (frame < layer.ip || frame >= layer.op)
			continue;

		if (layer.type == 3)
			continue;

		f32 opacity = 1.0f;
		Matrix2D localMatrix = getLayerChainMatrix(layers, i, frame, opacity, 0);

		if (opacity <= 0.001f)
			continue;

		Matrix2D matrix = matMul(baseMatrix, localMatrix);

		if (layer.trackMatteType != 0)
		{
			if (i == 0)
				continue;

			const LottieLayer& matteLayer = layers[i - 1];

			if (matteLayer.hidden || frame < matteLayer.ip || frame >= matteLayer.op || matteLayer.type == 3)
				continue;

			f32 matteOpacity = 1.0f;
			Matrix2D matteLocal = getLayerChainMatrix(layers, i - 1, frame, matteOpacity, 0);

			if (matteOpacity <= 0.001f)
				continue;

			Matrix2D matteMatrix = matMul(baseMatrix, matteLocal);
			std::vector<LottieContour> targetContours;
			std::vector<LottieContour> matteContours;

			collectLayerContentContours(animation, layer, frame, matrix, targetContours, activeAssets, depth);
			collectLayerContentContours(animation, matteLayer, frame, matteMatrix, matteContours, activeAssets, depth);

			if (layer.trackMatteType == 2 || layer.trackMatteType == 4)
				invertClipContours(matteContours);

			if (!targetContours.empty() && !matteContours.empty())
				intersectFillContours(targetContours, matteContours, out);
		}
		else
		{
			collectLayerContentContours(animation, layer, frame, matrix, out, activeAssets, depth);
		}
	}
}

static void collectLayerContentContours(
	const LottieAnimationData* animation,
	const LottieLayer& layer,
	f32 frame,
	const Matrix2D& matrix,
	std::vector<LottieContour>& out,
	std::vector<size_t>& activeAssets,
	u32 depth)
{
	if (depth > lottieMaxRenderDepth)
		return;

	if (layer.type == 4)
	{
		std::vector<const LottieShapeItem*> inheritedTrims;
		collectShapeScopeContours(layer.shapes, matrix, frame, inheritedTrims, out, 0);
	}
	else if (layer.type == 1)
	{
		if (layer.solidWidth <= lottieMinDistance || layer.solidHeight <= lottieMinDistance)
			return;

		LottieContour contour;
		contour.points.push_back(matApplyPoint(matrix, Point(0.0f, 0.0f)));
		contour.points.push_back(matApplyPoint(matrix, Point(layer.solidWidth, 0.0f)));
		contour.points.push_back(matApplyPoint(matrix, Point(layer.solidWidth, layer.solidHeight)));
		contour.points.push_back(matApplyPoint(matrix, Point(0.0f, layer.solidHeight)));
		contour.closed = true;
		out.push_back(contour);
	}
	else if (layer.type == 0)
	{
		auto assetIter = animation->assetIndexById.find(layer.refId);

		if (assetIter == animation->assetIndexById.end())
			return;

		const size_t assetIndex = assetIter->second;

		if (std::find(activeAssets.begin(), activeAssets.end(), assetIndex) != activeAssets.end())
			return;

		const LottieAsset& asset = animation->assets[assetIndex];
		f32 childFrame = frame;

		if (fabsf(layer.st) > lottieMinDistance)
			childFrame -= layer.st;

		if (fabsf(layer.sr - 1.0f) > lottieMinDistance)
			childFrame /= layer.sr;

		activeAssets.push_back(assetIndex);
		collectLayerListContours(animation, asset.layers, childFrame, matrix, out, activeAssets, depth + 1);
		activeAssets.pop_back();
	}
}

static void drawSolidLayer(const LottieLayer& layer, const Matrix2D& matrix, f32 alpha, const std::vector<LottieContour>* clipContours)
{
	if (layer.solidWidth <= lottieMinDistance || layer.solidHeight <= lottieMinDistance)
		return;

	Color color = layer.solidColor;

	color.a *= alpha;

	if (color.a <= 0.001f)
		return;

	Point p0 = matApplyPoint(matrix, Point(0.0f, 0.0f));
	Point p1 = matApplyPoint(matrix, Point(layer.solidWidth, 0.0f));
	Point p2 = matApplyPoint(matrix, Point(layer.solidWidth, layer.solidHeight));
	Point p3 = matApplyPoint(matrix, Point(0.0f, layer.solidHeight));

	if (clipContours && !clipContours->empty())
	{
		LottieContour rect;
		rect.closed = true;
		rect.points = { p0, p1, p2, p3 };
		std::vector<LottieContour> rectContours;
		rectContours.push_back(rect);
		drawFilledContours(rectContours, color, 1, clipContours);
		return;
	}

	Rgba32 rgba = color.getRgba();
	ctx->renderer.cmdDrawSolidTriangle(p0, p1, p2, rgba, rgba, rgba);
	ctx->renderer.cmdDrawSolidTriangle(p0, p2, p3, rgba, rgba, rgba);
}

static void renderLayers(
	const LottieAnimationData* animation,
	const std::vector<LottieLayer>& layers,
	f32 frame,
	const Matrix2D& baseMatrix,
	f32 baseAlpha,
	u32 depth,
	std::vector<size_t>& activeAssets,
	const std::vector<LottieContour>* inheritedClipContours = nullptr)
{
	if (depth > lottieMaxRenderDepth)
		return;

	// lottie stores layers top to bottom, draw them from the last to the first
	for (size_t i = layers.size(); i-- > 0;)
	{
		const LottieLayer& layer = layers[i];

		if (layer.hidden || layer.isMatteSource)
			continue;

		if (frame < layer.ip || frame >= layer.op)
			continue;

		if (layer.type == 3)
			continue;

		f32 opacity = 1.0f;
		Matrix2D localMatrix = getLayerChainMatrix(layers, i, frame, opacity, 0);
		Matrix2D matrix = matMul(baseMatrix, localMatrix);
		f32 alpha = baseAlpha * opacity;

		if (alpha <= 0.001f)
			continue;

		const std::vector<LottieContour>* clipContours = inheritedClipContours;
		std::vector<LottieContour> matteContours;

		if (layer.trackMatteType != 0)
		{
			if (i == 0)
				continue;

			const LottieLayer& matteLayer = layers[i - 1];

			if (!matteLayer.hidden && frame >= matteLayer.ip && frame < matteLayer.op
				&& (matteLayer.type == 4 || matteLayer.type == 1 || matteLayer.type == 0))
			{
				f32 matteOpacity = 1.0f;
				Matrix2D matteLocal = getLayerChainMatrix(layers, i - 1, frame, matteOpacity, 0);

				if (matteOpacity > 0.001f)
				{
					Matrix2D matteMatrix = matMul(baseMatrix, matteLocal);

					collectLayerContentContours(animation, matteLayer, frame, matteMatrix, matteContours, activeAssets, depth + 1);
				}
			}

			// alpha/luma matte with a missing or unsupported source hides the target
			if (matteContours.empty())
				continue;

			if (layer.trackMatteType == 2 || layer.trackMatteType == 4)
				invertClipContours(matteContours);

			if (inheritedClipContours && !inheritedClipContours->empty())
			{
				std::vector<LottieContour> combinedClip;
				intersectFillContours(matteContours, *inheritedClipContours, combinedClip);
				matteContours = std::move(combinedClip);

				if (matteContours.empty())
					continue;
			}

			clipContours = &matteContours;
		}

		switch (layer.type)
		{
		case 4:
		{
			std::vector<const LottieShapeItem*> noTrims;

			renderScope(layer.shapes, matrix, alpha, frame, noTrims, clipContours, 0);
			break;
		}
		case 1:
			drawSolidLayer(layer, matrix, alpha, clipContours);
			break;
		case 0:
		{
			auto assetIter = animation->assetIndexById.find(layer.refId);

			if (assetIter == animation->assetIndexById.end())
				break;

			const size_t assetIndex = assetIter->second;

			if (std::find(activeAssets.begin(), activeAssets.end(), assetIndex) != activeAssets.end())
				break;

			const LottieAsset& asset = animation->assets[assetIndex];
			f32 childFrame = frame;

			if (fabsf(layer.st) > lottieMinDistance)
				childFrame -= layer.st;

			if (fabsf(layer.sr - 1.0f) > lottieMinDistance)
				childFrame /= layer.sr;

			activeAssets.push_back(assetIndex);
			renderLayers(animation, asset.layers, childFrame, matrix, alpha, depth + 1, activeAssets, clipContours);
			activeAssets.pop_back();
			break;
		}
		default:
			break;
		}
	}
}

HLottieAnimation lottieAnimationLoadFromMemory(const char* jsonText, u32 jsonSize)
{
	if (!jsonText || jsonSize == 0)
		return nullptr;

	const char* start = jsonText;
	size_t length = jsonSize;

	if (length >= 3
		&& (u8)start[0] == 0xEF
		&& (u8)start[1] == 0xBB
		&& (u8)start[2] == 0xBF)
	{
		start += 3;
		length -= 3;
	}

	Json::CharReaderBuilder builder;
	std::unique_ptr<Json::CharReader> reader(builder.newCharReader());
	Json::Value root;
	std::string errors;

	try
	{
		if (!reader->parse(start, start + length, &root, &errors) || !root.isObject())
			return nullptr;

		std::unique_ptr<LottieAnimationData> animation(new LottieAnimationData());

		parseAnimationData(root, *animation);

		return animation.release();
	}
	catch (const Json::Exception&)
	{
		return nullptr;
	}
}

HLottieAnimation lottieAnimationLoadFromFile(const char* path)
{
	if (!path)
		return nullptr;

	std::ifstream file(path, std::ios::binary);

	if (!file)
		return nullptr;

	std::string text((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());

	if (text.empty())
		return nullptr;

	return lottieAnimationLoadFromMemory(text.data(), (u32)text.size());
}

void lottieAnimationDestroy(HLottieAnimation animation)
{
	delete (LottieAnimationData*)animation;
}

f32 lottieAnimationGetWidth(HLottieAnimation animation)
{
	LottieAnimationData* data = (LottieAnimationData*)animation;

	return data ? data->width : 0.0f;
}

f32 lottieAnimationGetHeight(HLottieAnimation animation)
{
	LottieAnimationData* data = (LottieAnimationData*)animation;

	return data ? data->height : 0.0f;
}

f32 lottieAnimationGetFrameRate(HLottieAnimation animation)
{
	LottieAnimationData* data = (LottieAnimationData*)animation;

	return data ? data->frameRate : 0.0f;
}

f32 lottieAnimationGetTotalFrames(HLottieAnimation animation)
{
	LottieAnimationData* data = (LottieAnimationData*)animation;

	if (!data)
		return 0.0f;

	return std::max(data->outFrame - data->inFrame, 0.0f);
}

f32 lottieAnimationGetDuration(HLottieAnimation animation)
{
	LottieAnimationData* data = (LottieAnimationData*)animation;

	if (!data || data->frameRate <= lottieMinDistance)
		return 0.0f;

	return std::max(data->outFrame - data->inFrame, 0.0f) / data->frameRate;
}

bool lottiePlayer(
	const char* id,
	HLottieAnimation animation,
	LottiePlayerState* state,
	f32 height,
	LottiePlayerFlags flags)
{
	LottieAnimationData* data = (LottieAnimationData*)animation;
	f32 duration = lottieAnimationGetDuration(animation);

	if (state && duration > 0.0f && state->playing)
	{
		state->time += ctx->settings.deltaTime * state->speed;

		if (state->loop)
		{
			state->time = fmodf(state->time, duration);

			if (state->time < 0.0f)
				state->time += duration;
		}
		else if (state->time >= duration)
		{
			state->time = duration;
			state->playing = false;
		}
		else if (state->time < 0.0f)
		{
			state->time = 0.0f;
			state->playing = false;
		}

		forceRepaint();
	}

	if (height <= 0.0f)
		height = ctx->settings.lottie.defaultHeight;

	Rect widgetRect = customWidgetBegin(id, height);
	bool clicked = ctx->widget.clicked;
	bool visible = ctx->widget.visible;

	if (!data || !visible)
		return clicked;

	f32 animWidth = data->width > lottieMinDistance ? data->width : 1.0f;
	f32 animHeight = data->height > lottieMinDistance ? data->height : 1.0f;
	f32 scaleX = 1.0f;
	f32 scaleY = 1.0f;

	if (has(flags, LottiePlayerFlags::Stretch))
	{
		scaleX = widgetRect.width / animWidth;
		scaleY = widgetRect.height / animHeight;
	}
	else
	{
		f32 scale = std::min(widgetRect.width / animWidth, widgetRect.height / animHeight);

		scaleX = scale;
		scaleY = scale;
	}

	f32 offsetX = widgetRect.x + (widgetRect.width - animWidth * scaleX) * 0.5f;
	f32 offsetY = widgetRect.y + (widgetRect.height - animHeight * scaleY) * 0.5f;
	Matrix2D viewMatrix = matMul(matTranslate(offsetX, offsetY), matScale(scaleX, scaleY));
	f32 frame = data->inFrame;

	if (state)
		frame += state->time * data->frameRate;

	if (data->outFrame > data->inFrame)
	{
		f32 lastFrame = std::max(data->inFrame, data->outFrame - 0.0001f);

		frame = std::clamp(frame, data->inFrame, lastFrame);
	}

	LineStyle savedLineStyle = ctx->renderer.currentLineStyle;
	Rgba32 savedColor = ctx->renderer.currentColor;

	if (!has(flags, LottiePlayerFlags::NoClip))
		ctx->renderer.pushClipRect(widgetRect);

	std::vector<size_t> activeAssets;
	renderLayers(data, data->layers, frame, viewMatrix, 1.0f, 0, activeAssets);

	ctx->renderer.cmdSetLineStyle(savedLineStyle);
	ctx->renderer.cmdSetColor(savedColor);

	if (!has(flags, LottiePlayerFlags::NoClip))
		ctx->renderer.popClipRect();

	return clicked;
}

}
