#include "context.h"
#include "theme.h"
#include "renderer.h"
#include "font.h"
#include "util.h"
#include <algorithm>
#include <cerrno>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <limits>

namespace hui
{

static bool inspectorFloatFormatIsSafe(const char* format);

static u32 inspectorValueSize(InspectorPropertyType type)
{
	switch (type)
	{
	case InspectorPropertyType::U8:
	case InspectorPropertyType::I8: return 1;
	case InspectorPropertyType::U16:
	case InspectorPropertyType::I16: return 2;
	case InspectorPropertyType::U32:
	case InspectorPropertyType::I32:
	case InspectorPropertyType::F32: return 4;
	case InspectorPropertyType::U64:
	case InspectorPropertyType::I64:
	case InspectorPropertyType::F64: return 8;
	case InspectorPropertyType::Vec2: return 8;
	case InspectorPropertyType::Vec2D: return 16;
	case InspectorPropertyType::Vec3: return 12;
	case InspectorPropertyType::Vec3D: return 24;
	case InspectorPropertyType::Vec4: return 16;
	case InspectorPropertyType::Vec4D: return 32;
	case InspectorPropertyType::Bool: return sizeof(bool);
	case InspectorPropertyType::ColorFloat: return sizeof(Color);
	case InspectorPropertyType::ColorByte: return 4;
	case InspectorPropertyType::Enum: return 4;
	case InspectorPropertyType::Ref: return sizeof(void*);
	default: return 0;
	}
}

// serialize a property value to text, used by the label context menu Copy
static void inspectorValueToString(const InspectorPropertyInfo& prop, char* outText, u32 outTextSize)
{
	if (!prop.value)
	{
		outText[0] = 0;
		return;
	}

	switch (prop.type)
	{
	case InspectorPropertyType::U8: snprintf(outText, outTextSize, "%u", (u32)*(u8*)prop.value); break;
	case InspectorPropertyType::I8: snprintf(outText, outTextSize, "%d", (i32)*(i8*)prop.value); break;
	case InspectorPropertyType::U16: snprintf(outText, outTextSize, "%u", (u32)*(u16*)prop.value); break;
	case InspectorPropertyType::I16: snprintf(outText, outTextSize, "%d", (i32)*(i16*)prop.value); break;
	case InspectorPropertyType::U32: snprintf(outText, outTextSize, "%u", *(u32*)prop.value); break;
	case InspectorPropertyType::I32: snprintf(outText, outTextSize, "%d", *(i32*)prop.value); break;
	case InspectorPropertyType::U64: snprintf(outText, outTextSize, "%llu", (unsigned long long)*(u64*)prop.value); break;
	case InspectorPropertyType::I64: snprintf(outText, outTextSize, "%lld", (long long)*(i64*)prop.value); break;
	case InspectorPropertyType::F32: snprintf(outText, outTextSize, inspectorFloatFormatIsSafe(prop.formatStr) ? prop.formatStr : "%.4g", *(f32*)prop.value); break;
	case InspectorPropertyType::F64: snprintf(outText, outTextSize, inspectorFloatFormatIsSafe(prop.formatStr) ? prop.formatStr : "%.6g", *(f64*)prop.value); break;
	case InspectorPropertyType::Vec2:
	case InspectorPropertyType::Vec3:
	case InspectorPropertyType::Vec4:
	{
		f32* v = (f32*)prop.value;
		u32 count = 2 + (u32)(prop.type == InspectorPropertyType::Vec3) + (u32)(prop.type == InspectorPropertyType::Vec4) * 2;
		char* p = outText;

		for (u32 i = 0; i < count; i++)
			p += snprintf(p, outTextSize - (u32)(p - outText), i ? " %.4g" : "%.4g", v[i]);
		break;
	}
	case InspectorPropertyType::Vec2D:
	case InspectorPropertyType::Vec3D:
	case InspectorPropertyType::Vec4D:
	{
		f64* v = (f64*)prop.value;
		u32 count = 2 + (u32)(prop.type == InspectorPropertyType::Vec3D) + (u32)(prop.type == InspectorPropertyType::Vec4D) * 2;
		char* p = outText;

		for (u32 i = 0; i < count; i++)
			p += snprintf(p, outTextSize - (u32)(p - outText), i ? " %.6g" : "%.6g", v[i]);
		break;
	}
	case InspectorPropertyType::Bool:
		snprintf(outText, outTextSize, "%s", *(bool*)prop.value ? "true" : "false");
		break;
	case InspectorPropertyType::String:
		snprintf(outText, outTextSize, "%s", (const char*)prop.value);
		break;
	case InspectorPropertyType::Ref:
		snprintf(outText, outTextSize, "%s", prop.refValueAsString ? prop.refValueAsString : "");
		break;
	case InspectorPropertyType::ColorFloat:
	{
		Color* c = (Color*)prop.value;

		snprintf(outText, outTextSize, "%.3g %.3g %.3g %.3g", c->r, c->g, c->b, c->a);
		break;
	}
	case InspectorPropertyType::ColorByte:
	{
		u32 v = *(u32*)prop.value;

		snprintf(outText, outTextSize, "%u %u %u %u", v & 0xFF, (v >> 8) & 0xFF, (v >> 16) & 0xFF, (v >> 24) & 0xFF);
		break;
	}
	case InspectorPropertyType::Enum:
	{
		i32 index = *(i32*)prop.value;

		if (prop.enumItems && index >= 0 && index < (i32)prop.enumItemCount)
			snprintf(outText, outTextSize, "%s", prop.enumItems[index]);
		else
			snprintf(outText, outTextSize, "%d", index);
		break;
	}
	case InspectorPropertyType::Label:
		snprintf(outText, outTextSize, "%s", (const char*)prop.value);
		break;
	default:
		outText[0] = 0;
		break;
	}
}

static const char* inspectorSkipSpace(const char* text)
{
	while (*text == ' ' || *text == '\t' || *text == '\r' || *text == '\n')
		++text;

	return text;
}

static bool inspectorParseSigned(const char* text, i64& out)
{
	if (!text)
		return false;

	const char* start = inspectorSkipSpace(text);

	if (!*start)
		return false;

	errno = 0;
	char* end = nullptr;
	long long value = strtoll(start, &end, 10);

	if (end == start || errno == ERANGE)
		return false;

	const char* tail = inspectorSkipSpace(end);

	if (*tail)
		return false;

	out = (i64)value;
	return true;
}

static bool inspectorParseFloat(const char* text, f64& out)
{
	if (!text)
		return false;

	const char* start = inspectorSkipSpace(text);

	if (!*start)
		return false;

	errno = 0;
	char* end = nullptr;
	double value = strtod(start, &end);

	if (end == start || errno == ERANGE || !std::isfinite(value))
		return false;

	const char* tail = inspectorSkipSpace(end);

	if (*tail)
		return false;

	out = value;
	return true;
}

static bool inspectorParseFloatList(const char* text, f64* out, u32 count)
{
	const char* cursor = inspectorSkipSpace(text);

	for (u32 i = 0; i < count; i++)
	{
		if (!*cursor)
			return false;

		errno = 0;
		char* end = nullptr;
		double value = strtod(cursor, &end);

		if (end == cursor || errno == ERANGE || !std::isfinite(value))
			return false;

		out[i] = value;
		cursor = inspectorSkipSpace(end);
	}

	return *cursor == 0;
}

static bool inspectorParseColorBytes(const char* text, u32* out)
{
	const char* cursor = inspectorSkipSpace(text);

	for (u32 i = 0; i < 4; i++)
	{
		if (!*cursor)
			return false;

		errno = 0;
		char* end = nullptr;
		unsigned long value = strtoul(cursor, &end, 10);

		if (end == cursor || errno == ERANGE || value > 255)
			return false;

		out[i] = (u32)value;
		cursor = inspectorSkipSpace(end);
	}

	return *cursor == 0;
}

static bool inspectorParseUnsigned(const char* text, u64 maxValue, u64& out)
{
	if (!text)
		return false;

	if (!*text)
	{
		out = 0;
		return true;
	}

	u64 value = 0;

	for (const char* p = text; *p; ++p)
	{
		if (*p < '0' || *p > '9')
			return false;

		u64 digit = (u64)(*p - '0');

		if (value > (maxValue - digit) / 10)
			return false;

		value = value * 10 + digit;
	}

	out = value;
	return true;
}

// parse text back into a property value, used by the label context menu Paste
static bool inspectorValueFromString(const InspectorPropertyInfo& prop, const char* text)
{
	if (!prop.value || !text)
		return false;

	switch (prop.type)
	{
	case InspectorPropertyType::U8:
	case InspectorPropertyType::U16:
	case InspectorPropertyType::U32:
	case InspectorPropertyType::U64:
	{
		u64 maxValue = prop.type == InspectorPropertyType::U8 ? 0xFFull
			: prop.type == InspectorPropertyType::U16 ? 0xFFFFull
			: prop.type == InspectorPropertyType::U32 ? 0xFFFFFFFFull
			: ~0ull;
		u64 parsed = 0;

		if (!inspectorParseUnsigned(text, maxValue, parsed))
			return false;

		switch (prop.type)
		{
		case InspectorPropertyType::U8: *(u8*)prop.value = (u8)parsed; break;
		case InspectorPropertyType::U16: *(u16*)prop.value = (u16)parsed; break;
		case InspectorPropertyType::U32: *(u32*)prop.value = (u32)parsed; break;
		case InspectorPropertyType::U64: *(u64*)prop.value = parsed; break;
		default: break;
		}
		return true;
	}
	case InspectorPropertyType::I8:
	case InspectorPropertyType::I16:
	case InspectorPropertyType::I32:
	case InspectorPropertyType::I64:
	{
		i64 parsed = 0;

		if (!inspectorParseSigned(text, parsed))
			return false;

		switch (prop.type)
		{
		case InspectorPropertyType::I8:
		case InspectorPropertyType::I16:
		case InspectorPropertyType::I32:
		{
			i64 minValue = prop.type == InspectorPropertyType::I8 ? -128ll
				: prop.type == InspectorPropertyType::I16 ? -32768ll
				: -2147483648ll;
			i64 maxValue = prop.type == InspectorPropertyType::I8 ? 127ll
				: prop.type == InspectorPropertyType::I16 ? 32767ll
				: 2147483647ll;

			if (parsed < minValue || parsed > maxValue)
				return false;

			if (prop.type == InspectorPropertyType::I8) *(i8*)prop.value = (i8)parsed;
			else if (prop.type == InspectorPropertyType::I16) *(i16*)prop.value = (i16)parsed;
			else *(i32*)prop.value = (i32)parsed;
			break;
		}
		case InspectorPropertyType::I64: *(i64*)prop.value = parsed; break;
		default: break;
		}
		return true;
	}
	case InspectorPropertyType::F32:
	case InspectorPropertyType::F64:
	{
		f64 parsed = 0;

		if (!inspectorParseFloat(text, parsed))
			return false;

		if (prop.type == InspectorPropertyType::F32) *(f32*)prop.value = (f32)parsed;
		else *(f64*)prop.value = parsed;

		return true;
	}
	case InspectorPropertyType::Vec2:
	case InspectorPropertyType::Vec3:
	case InspectorPropertyType::Vec4:
	{
		f32* v = (f32*)prop.value;
		u32 count = 2 + (u32)(prop.type == InspectorPropertyType::Vec3) + (u32)(prop.type == InspectorPropertyType::Vec4) * 2;
		double t[4] = { 0, 0, 0, 0 };

		if (!inspectorParseFloatList(text, t, count))
			return false;

		for (u32 i = 0; i < count; i++)
			v[i] = (f32)t[i];
		return true;
	}
	case InspectorPropertyType::Vec2D:
	case InspectorPropertyType::Vec3D:
	case InspectorPropertyType::Vec4D:
	{
		f64* v = (f64*)prop.value;
		u32 count = 2 + (u32)(prop.type == InspectorPropertyType::Vec3D) + (u32)(prop.type == InspectorPropertyType::Vec4D) * 2;
		double t[4] = { 0, 0, 0, 0 };

		if (!inspectorParseFloatList(text, t, count))
			return false;

		for (u32 i = 0; i < count; i++)
			v[i] = t[i];
		return true;
	}
	case InspectorPropertyType::Bool:
	{
		if (!strcmp(text, "true") || !strcmp(text, "1"))
		{
			*(bool*)prop.value = true;
			return true;
		}

		if (!strcmp(text, "false") || !strcmp(text, "0"))
		{
			*(bool*)prop.value = false;
			return true;
		}

		return false;
	}
	case InspectorPropertyType::String:
		if (prop.textSize <= 0)
			return false;

		snprintf((char*)prop.value, prop.textSize, "%s", text);
		return true;
	case InspectorPropertyType::ColorFloat:
	{
		Color* c = (Color*)prop.value;
		double t[4] = { 0, 0, 0, 1 };

		if (!inspectorParseFloatList(text, t, 4))
			return false;

		c->r = (f32)t[0];
		c->g = (f32)t[1];
		c->b = (f32)t[2];
		c->a = (f32)t[3];
		return true;
	}
	case InspectorPropertyType::ColorByte:
	{
		u32* v = (u32*)prop.value;
		u32 channels[4] = { 0, 0, 0, 255 };

		if (!inspectorParseColorBytes(text, channels))
			return false;

		*v = (channels[0] & 0xFF) | ((channels[1] & 0xFF) << 8)
			| ((channels[2] & 0xFF) << 16) | ((channels[3] & 0xFF) << 24);
		return true;
	}
	case InspectorPropertyType::Enum:
	{
		if (prop.enumItems)
		{
			for (u32 i = 0; i < prop.enumItemCount; i++)
			{
				if (!strcmp(text, prop.enumItems[i]))
				{
					*(i32*)prop.value = (i32)i;
					return true;
				}
			}
		}

		i64 parsed = 0;

		if (!inspectorParseSigned(text, parsed) || parsed < -2147483648ll || parsed > 2147483647ll)
			return false;

		*(i32*)prop.value = (i32)parsed;
		return true;
	}
	default:
		return false;
	}

	return true;
}

static u32 inspectorVecComponentCount(InspectorPropertyType type)
{
	switch (type)
	{
	case InspectorPropertyType::Vec2:
	case InspectorPropertyType::Vec2D: return 2;
	case InspectorPropertyType::Vec3:
	case InspectorPropertyType::Vec3D: return 3;
	case InspectorPropertyType::Vec4:
	case InspectorPropertyType::Vec4D: return 4;
	default: return 0;
	}
}

// a numeric text input kept in sync with a binary value, used for the types that
// do not fit in the f32 combo sliders
static bool inspectorFloatFormatIsSafe(const char* format)
{
	if (!format || !format[0])
		return false;

	u32 conversions = 0;

	for (const char* p = format; *p; ++p)
	{
		if (*p != '%')
			continue;

		++p;

		if (*p == '%')
			continue;

		while (*p && strchr("-+ #0'", *p)) ++p;

		if (*p == '*')
			return false;

		while (*p >= '0' && *p <= '9') ++p;

		if (*p == '.')
		{
			++p;

			if (*p == '*')
				return false;

			while (*p >= '0' && *p <= '9') ++p;
		}

		if (*p == 'l')
			++p;

		if (*p && strchr("hlLjzt", *p))
			return false;

		if (!*p || !strchr("eEfFgGaA", *p))
			return false;

		++conversions;
	}

	return conversions == 1;
}

static bool inspectorNumericTextInput(const char* id, InspectorPropertyType type, void* value, bool ranged, f32 minValue, f32 maxValue, const char* formatStr)
{
	WidgetId widgetId = genId(id);
	std::string& buffer = ctx->inspectorTextBuffers[widgetId];

	// keep the buffer in sync with the value unless the input is being edited
	// or editing just ended this frame (so the persisted edit can be committed)
	if (ctx->widget.focusedId != widgetId
		&& !ctx->focusChanged
		&& !(ctx->textInput.changeEndedId == widgetId && ctx->textInput.changeEndedFrame == ctx->frameCount)
		&& ctx->textInput.id != widgetId)
	{
		char text[64];
		const char* format = inspectorFloatFormatIsSafe(formatStr) ? formatStr : "%.6g";

		switch (type)
		{
		case InspectorPropertyType::U32: snprintf(text, sizeof(text), "%u", *(u32*)value); break;
		case InspectorPropertyType::I64: snprintf(text, sizeof(text), "%lld", (long long)*(i64*)value); break;
		case InspectorPropertyType::U64: snprintf(text, sizeof(text), "%llu", (unsigned long long)*(u64*)value); break;
		case InspectorPropertyType::F64: snprintf(text, sizeof(text), format, *(f64*)value); break;
		case InspectorPropertyType::Vec2D:
		case InspectorPropertyType::Vec3D:
		case InspectorPropertyType::Vec4D:
		{
			f64* v = (f64*)value;
			u32 count = inspectorVecComponentCount(type);
			char* p = text;

			for (u32 i = 0; i < count; i++)
				p += snprintf(p, sizeof(text) - (u32)(p - text), i ? " %g" : "%g", v[i]);
			break;
		}
		default:
			snprintf(text, sizeof(text), format, *(f64*)value);
			break;
		}

		if (buffer != text)
			buffer = text;
	}

	char bufferText[256];

	snprintf(bufferText, sizeof(bufferText), "%s", buffer.c_str());

	// unsigned inputs accept only decimal digits, float inputs keep the numeric filter
	TextInputFlags inputFlags = TextInputFlags::None;

	if (type == InspectorPropertyType::U32 || type == InspectorPropertyType::U64)
		inputFlags = TextInputFlags::UnsignedOnly;
	else if (type == InspectorPropertyType::F64)
		inputFlags = TextInputFlags::NumericOnly;

	textInput(id, bufferText, sizeof(bufferText), inputFlags);

	// persist the edited text so focus loss does not discard the last edit
	if (buffer != bufferText)
		buffer = bufferText;

	if (widgetIsChangeEnded())
	{
		// the input finished, parse the buffer back into the value and clamp it
		switch (type)
		{
		case InspectorPropertyType::U32:
		{
			u64 parsed = 0;

			if (inspectorParseUnsigned(bufferText, 0xFFFFFFFFull, parsed))
				*(u32*)value = (u32)parsed;
			break;
		}
		case InspectorPropertyType::I64: *(i64*)value = (i64)strtoll(bufferText, nullptr, 10); break;
		case InspectorPropertyType::U64:
		{
			u64 parsed = 0;

			if (inspectorParseUnsigned(bufferText, ~0ull, parsed))
				*(u64*)value = parsed;
			break;
		}
		case InspectorPropertyType::F64: *(f64*)value = strtod(bufferText, nullptr); break;
		case InspectorPropertyType::Vec2D:
		case InspectorPropertyType::Vec3D:
		case InspectorPropertyType::Vec4D:
		{
			f64* v = (f64*)value;
			u32 count = inspectorVecComponentCount(type);
			double t[4] = { 0, 0, 0, 0 };

			sscanf(bufferText, "%lf %lf %lf %lf", &t[0], &t[1], &t[2], &t[3]);

			for (u32 i = 0; i < count; i++)
				v[i] = t[i];
			break;
		}
		default:
			break;
		}

		if (ranged)
		{
			if (type == InspectorPropertyType::Vec2D
				|| type == InspectorPropertyType::Vec3D
				|| type == InspectorPropertyType::Vec4D)
			{
				f64* v = (f64*)value;
				u32 count = inspectorVecComponentCount(type);

				for (u32 i = 0; i < count; i++)
					v[i] = std::min(std::max(v[i], (f64)minValue), (f64)maxValue);
			}
			else
			{
				f64 v = type == InspectorPropertyType::F64 ? *(f64*)value : 0.0;

				switch (type)
				{
				case InspectorPropertyType::U32: v = (f64)*(u32*)value; break;
				case InspectorPropertyType::I64: v = (f64)*(i64*)value; break;
				case InspectorPropertyType::U64: v = (f64)*(u64*)value; break;
				case InspectorPropertyType::F64: v = *(f64*)value; break;
				default: break;
				}

				v = std::min(std::max(v, (f64)minValue), (f64)maxValue);

				switch (type)
				{
				case InspectorPropertyType::U32: *(u32*)value = (u32)v; break;
				case InspectorPropertyType::I64: *(i64*)value = (i64)v; break;
				case InspectorPropertyType::U64: *(u64*)value = (u64)v; break;
				case InspectorPropertyType::F64: *(f64*)value = v; break;
				default: break;
				}
			}
		}

		return true;
	}

	return false;
}

// draws the editor widget of one property in the value column
static void inspectorValueWidget(InspectorPropertyInfo& prop, u32 propertyIndex)
{
	char idBuf[64];

	snprintf(idBuf, sizeof(idBuf), "##inspectorProp%u", propertyIndex);

	bool ranged = prop.minValue < prop.maxValue;
	bool changed = false;

	switch (prop.type)
	{
	case InspectorPropertyType::U8:
	case InspectorPropertyType::I8:
	case InspectorPropertyType::U16:
	case InspectorPropertyType::I16:
	case InspectorPropertyType::I32:
	{
		i32 temp = 0;

		switch (prop.type)
		{
		case InspectorPropertyType::U8: temp = *(u8*)prop.value; break;
		case InspectorPropertyType::I8: temp = *(i8*)prop.value; break;
		case InspectorPropertyType::U16: temp = *(u16*)prop.value; break;
		case InspectorPropertyType::I16: temp = *(i16*)prop.value; break;
		case InspectorPropertyType::I32: temp = *(i32*)prop.value; break;
		default: break;
		}

		if (ranged)
			changed = comboSliderIntRanged(&temp, (i32)prop.minValue, (i32)prop.maxValue, 1.0f, (i32)prop.scrollStep, prop.formatStr, prop.indeterminateStr);
		else
			changed = comboSliderInt(&temp, 1.0f, (i32)prop.scrollStep, prop.formatStr, prop.indeterminateStr);

		switch (prop.type)
		{
		case InspectorPropertyType::U8: *(u8*)prop.value = (u8)temp; break;
		case InspectorPropertyType::I8: *(i8*)prop.value = (i8)temp; break;
		case InspectorPropertyType::U16: *(u16*)prop.value = (u16)temp; break;
		case InspectorPropertyType::I16: *(i16*)prop.value = (i16)temp; break;
		case InspectorPropertyType::I32: *(i32*)prop.value = temp; break;
		default: break;
		}
		break;
	}
	case InspectorPropertyType::U32:
	case InspectorPropertyType::U64:
	case InspectorPropertyType::I64:
		changed = inspectorNumericTextInput(idBuf, prop.type, prop.value, ranged, prop.minValue, prop.maxValue, prop.formatStr);
		break;
	case InspectorPropertyType::F32:
		if (ranged)
			changed = comboSliderFloatRanged((f32*)prop.value, prop.minValue, prop.maxValue, 1.0f, prop.scrollStep, prop.formatStr, prop.indeterminateStr);
		else
			changed = comboSliderFloat((f32*)prop.value, 1.0f, prop.scrollStep, prop.formatStr, prop.indeterminateStr);
		break;
	case InspectorPropertyType::F64:
		changed = inspectorNumericTextInput(idBuf, prop.type, prop.value, ranged, prop.minValue, prop.maxValue, prop.formatStr);
		break;
	case InspectorPropertyType::Vec2:
	{
		f32* v = (f32*)prop.value;

		if (ranged)
		{
			// vec editors do not clamp, fall back to per component sliders when ranged
			sameLineGroupBegin(2);

			for (u32 c = 0; c < 2; c++)
			{
				char componentId[72];

				snprintf(componentId, sizeof(componentId), "%s_%u", idBuf, c);
				changed |= comboSliderFloatRanged(&v[c], prop.minValue, prop.maxValue, 1.0f, prop.scrollStep, prop.formatStr, prop.indeterminateStr);

				if (c + 1 < 2)
					sameLineGroupNext();
			}

			sameLineGroupEnd();
		}
		else
		{
			changed = vec2Editor(idBuf, v[0], v[1], prop.scrollStep, VectorEditorFlags::None, 6, prop.indeterminateStr);
		}
		break;
	}
	case InspectorPropertyType::Vec3:
	{
		f32* v = (f32*)prop.value;

		if (ranged)
		{
			sameLineGroupBegin(3);

			for (u32 c = 0; c < 3; c++)
			{
				char componentId[72];

				snprintf(componentId, sizeof(componentId), "%s_%u", idBuf, c);
				changed |= comboSliderFloatRanged(&v[c], prop.minValue, prop.maxValue, 1.0f, prop.scrollStep, prop.formatStr, prop.indeterminateStr);

				if (c + 1 < 3)
					sameLineGroupNext();
			}

			sameLineGroupEnd();
		}
		else
		{
			changed = vec3Editor(idBuf, v[0], v[1], v[2], prop.scrollStep, VectorEditorFlags::None, 6, prop.indeterminateStr);
		}
		break;
	}
	case InspectorPropertyType::Vec4:
	{
		f32* v = (f32*)prop.value;

		if (ranged)
		{
			sameLineGroupBegin(4);

			for (u32 c = 0; c < 4; c++)
			{
				char componentId[72];

				snprintf(componentId, sizeof(componentId), "%s_%u", idBuf, c);
				changed |= comboSliderFloatRanged(&v[c], prop.minValue, prop.maxValue, 1.0f, prop.scrollStep, prop.formatStr, prop.indeterminateStr);

				if (c + 1 < 4)
					sameLineGroupNext();
			}

			sameLineGroupEnd();
		}
		else
		{
			changed = vec4Editor(idBuf, v[0], v[1], v[2], v[3], prop.scrollStep, VectorEditorFlags::None, 6, prop.indeterminateStr);
		}
		break;
	}
	case InspectorPropertyType::Vec2D:
	{
		f64* v = (f64*)prop.value;

		if (ranged)
		{
			changed = inspectorNumericTextInput(idBuf, prop.type, prop.value, ranged, prop.minValue, prop.maxValue, prop.formatStr);
		}
		else
		{
			changed = vec2Editor(idBuf, v[0], v[1], prop.scrollStep, VectorEditorFlags::None, 10, prop.indeterminateStr);
		}
		break;
	}
	case InspectorPropertyType::Vec3D:
	{
		f64* v = (f64*)prop.value;

		if (ranged)
		{
			changed = inspectorNumericTextInput(idBuf, prop.type, prop.value, ranged, prop.minValue, prop.maxValue, prop.formatStr);
		}
		else
		{
			changed = vec3Editor(idBuf, v[0], v[1], v[2], prop.scrollStep, VectorEditorFlags::None, 10, prop.indeterminateStr);
		}
		break;
	}
	case InspectorPropertyType::Vec4D:
	{
		f64* v = (f64*)prop.value;

		if (ranged)
		{
			changed = inspectorNumericTextInput(idBuf, prop.type, prop.value, ranged, prop.minValue, prop.maxValue, prop.formatStr);
		}
		else
		{
			changed = vec4Editor(idBuf, v[0], v[1], v[2], v[3], prop.scrollStep, VectorEditorFlags::None, 10, prop.indeterminateStr);
		}
		break;
	}
	case InspectorPropertyType::Bool:
		changed = check(idBuf, (bool*)prop.value, nullptr);
		break;
	case InspectorPropertyType::String:
		if (prop.textSize > 0)
			changed = textInput(idBuf, (char*)prop.value, prop.textSize);
		break;
	case InspectorPropertyType::Ref:
	{
		void* previousValue = prop.value ? *(void**)prop.value : nullptr;
		bool refModified = false;
		bool* modifiedOut = prop.refModified ? prop.refModified : &refModified;

		objectRefEditor(idBuf, prop.refTargetIcon, prop.refClearIcon, prop.refObjectIcon,
			prop.refTypeName, prop.refValueAsString, prop.refObjectType,
			(void**)prop.value, modifiedOut);

		changed = (modifiedOut && *modifiedOut)
			|| (prop.value && *(void**)prop.value != previousValue);
		break;
	}
	case InspectorPropertyType::ColorFloat:
		changed = colorPickerPopup(idBuf, (Color*)prop.value, ColorPickerFlags::ShowPalette);
		break;
	case InspectorPropertyType::ColorByte:
	{
		u32* v = (u32*)prop.value;
		Color color(
			(f32)(*v & 0xFF) / 255.0f,
			(f32)((*v >> 8) & 0xFF) / 255.0f,
			(f32)((*v >> 16) & 0xFF) / 255.0f,
			(f32)((*v >> 24) & 0xFF) / 255.0f);

		if (colorPickerPopup(idBuf, &color, ColorPickerFlags::ShowPalette))
		{
			*v = ((u32)(color.a * 255.0f + 0.5f) << 24)
				| ((u32)(color.b * 255.0f + 0.5f) << 16)
				| ((u32)(color.g * 255.0f + 0.5f) << 8)
				| (u32)(color.r * 255.0f + 0.5f);
			changed = true;
		}
		break;
	}
	case InspectorPropertyType::Enum:
		changed = dropdown(idBuf, *(i32*)prop.value, prop.enumItems, prop.enumItemCount);
		break;
	case InspectorPropertyType::Label:
		label((const char*)prop.value);
		break;
	case InspectorPropertyType::Custom:
		if (prop.customValueWidget)
			prop.customValueWidget(prop.userData, prop.value);
		break;
	default:
		break;
	}

	// inspectorValueWidget ORs into the existing changed flag so a context-menu Paste/Reset
	// action is not overwritten by the value widget's own result.
	prop.changed = prop.changed || changed;
}

void inspector(const InspectorParams& params)
{
	if (!params.id || !params.groups || params.groupCount == 0)
		return;

	f32 scale = ctx->scale;
	f32 widgetHeight = params.height > 0.0f ? params.height * scale : layoutGetRemainingHeight();

	if (widgetHeight <= 0.0f)
		return;

	WidgetId inspectorId = genId(params.id);

	Point scrollOffset = params.scrollOffset ? *params.scrollOffset : ctx->inspectorScrollState[inspectorId];

	scrollViewBegin(params.id, widgetHeight, scrollOffset, Point(0, 0),
		ScrollViewFlags::NoHorizontalScroll | ScrollViewFlags::NoBorder | ScrollViewFlags::NoPadding);

	char tableId[64];

	snprintf(tableId, sizeof(tableId), "##%sTable", params.id);

	// borderless property grid, label and value share one row
	if (tableBegin(tableId, 2, 0, TableFlags::Stretch | TableFlags::Resizable | TableFlags::FixedSize))
	{
		ctx->idStack.push_back(inspectorId);
		tableColumnSetup(0, params.labelColumnWidth, TableColumnFlags::FixedResize);
		tableColumnSetup(1, 0, TableColumnFlags::Stretch);
		tableCellPaddingPush(8.0f, 4.0f);

		// a global property index keeps the widget ids stable and unique, it
		// counts every property so collapsed groups do not shift the ids
		u32 propertyIndex = 0;

		for (u32 g = 0; g < params.groupCount; g++)
		{
			const InspectorGroup& group = params.groups[g];

			if (!group.properties || group.propertyCount == 0)
				continue;

			bool groupOpen = true;

			if (group.name)
			{
				tableRowNext();
				tableCellNext(2);

				if (group.expanded)
				{
					expandable(group.name, group.expanded);
					groupOpen = *group.expanded;
				}
				else
				{
					// internal expansion state, expanded by default
					WidgetId groupId = genId(group.name);
					auto iter = ctx->inspectorGroupExpanded.find(groupId);

					groupOpen = iter == ctx->inspectorGroupExpanded.end() ? true : iter->second;

					expandable(group.name, &groupOpen);
					ctx->inspectorGroupExpanded[groupId] = groupOpen;
				}
			}

			u32 baseIndex = propertyIndex;

			propertyIndex += group.propertyCount;

			if (!groupOpen)
			{
				for (u32 p = 0; p < group.propertyCount; p++)
					group.properties[p].changed = false;

				continue;
			}

			for (u32 p = 0; p < group.propertyCount; p++)
			{
				InspectorPropertyInfo& prop = group.properties[p];
				prop.changed = false;
				u32 rowIndex = baseIndex + p;

				tableRowNext();

				// the property index scopes the label and value widget ids, so
				// properties with the same name stay independent
				idPush(rowIndex + 1);

				label(prop.name ? prop.name : "", HAlignType::Right);

				// remember the first seen value, used as the reset target when the
				// property has no explicit default value
				bool canReset = prop.value
					&& (prop.type == InspectorPropertyType::String || inspectorValueSize(prop.type) > 0);

				const std::string* resetSnapshot = nullptr;

				if (canReset && prop.value)
				{
					auto snapshotIter = ctx->inspectorPropertyDefaults.find(prop.value);

					if (snapshotIter == ctx->inspectorPropertyDefaults.end())
					{
						char initialText[256];

						inspectorValueToString(prop, initialText, sizeof(initialText));
						snapshotIter = ctx->inspectorPropertyDefaults.emplace(prop.value, initialText).first;
					}

					resetSnapshot = &snapshotIter->second;
				}

				// right click on the label opens the copy/paste/reset menu
				if (contextMenuBegin())
				{
					if (menuItem("Copy"))
					{
						char copyText[256];

						inspectorValueToString(prop, copyText, sizeof(copyText));
						clipboardSetText(copyText);
					}

					if (menuItem("Paste"))
					{
						char pasteText[256];

						if (clipboardGetText(pasteText, sizeof(pasteText))
							&& inspectorValueFromString(prop, pasteText))
						{
							prop.changed = true;
							forceRepaint();
						}
					}

					bool hasReset = prop.defaultValue || resetSnapshot;

					widgetPushDisabled(!hasReset);
					if (menuItem("Reset"))
					{
						bool resetDone = false;

						if (prop.type == InspectorPropertyType::String)
						{
							if (prop.textSize > 0)
							{
								const char* resetText = prop.defaultValue ? (const char*)prop.defaultValue : resetSnapshot->c_str();

								snprintf((char*)prop.value, prop.textSize, "%s", resetText);
								resetDone = true;
							}
						}
						else if (prop.type == InspectorPropertyType::Ref && prop.defaultValue)
						{
							*(void**)prop.value = *(void* const*)prop.defaultValue;
							resetDone = true;
						}
						else if (prop.defaultValue)
						{
							memcpy(prop.value, prop.defaultValue, inspectorValueSize(prop.type));
							resetDone = true;
						}
						else if (inspectorValueFromString(prop, resetSnapshot->c_str()))
						{
							resetDone = true;
						}

						if (resetDone)
						{
							prop.changed = true;
							forceRepaint();
						}
					}
					widgetPopDisabled();

					contextMenuEnd();
				}

				tableCellNext();
				inspectorValueWidget(prop, rowIndex);

				idPop();
			}
		}

		ctx->idStack.pop_back();
		tableCellPaddingPop();
		tableEnd();
	}

	scrollOffset = scrollViewEnd();

	if (params.scrollOffset)
		*params.scrollOffset = scrollOffset;
	else
		ctx->inspectorScrollState[inspectorId] = scrollOffset;
}

}
