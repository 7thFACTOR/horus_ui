#include "context.h"
#include "font.h"
#include <algorithm>
#include <filesystem>
#include <fstream>
#include <iterator>
#include <json/json.h>
#include <json/reader.h>
#include <memory>

namespace hui
{
namespace fs = std::filesystem;

static std::string toLowerAscii(std::string text)
{
	for (auto& c : text)
	{
		if (c >= 'A' && c <= 'Z')
			c = (char)(c - 'A' + 'a');
	}

	return text;
}

static std::string normalizedLanguageCode(std::string code)
{
	code = toLowerAscii(std::move(code));

	for (auto& c : code)
	{
		if (c == '_' || c == ' ')
			c = '-';
	}

	return code;
}

static std::string languageCodeFromPath(const fs::path& path)
{
	auto stem = path.stem().string();

	return normalizedLanguageCode(stem);
}

static bool parseTranslationFile(const fs::path& path, TranslationLanguage& outLanguage)
{
	std::ifstream file(path, std::ios::binary);

	if (!file)
		return false;

	std::string text((std::istreambuf_iterator<char>(file)), std::istreambuf_iterator<char>());

	file.close();

	// skip the UTF8 byte order mark, it is not accepted by the JSON parser
	if (text.size() >= 3
		&& (u8)text[0] == 0xEF
		&& (u8)text[1] == 0xBB
		&& (u8)text[2] == 0xBF)
	{
		text.erase(0, 3);
	}

	Json::CharReaderBuilder builder;
	std::unique_ptr<Json::CharReader> reader(builder.newCharReader());
	Json::Value root;
	std::string errors;

	try
	{
		if (!reader->parse(text.data(), text.data() + text.size(), &root, &errors) || !root.isObject())
			return false;

		const Json::Value& labels = root["labels"];

		if (!labels.isObject())
			return false;

		outLanguage = TranslationLanguage();
		outLanguage.code = languageCodeFromPath(path);

		if (root["code"].isString() && !root["code"].asString().empty())
			outLanguage.code = normalizedLanguageCode(root["code"].asString());

		if (outLanguage.code.empty())
			return false;

		if (root["language"].isString())
			outLanguage.name = root["language"].asString();

		if (outLanguage.name.empty())
			outLanguage.name = outLanguage.code;

		for (auto iter = labels.begin(); iter != labels.end(); ++iter)
		{
			if (!iter.key().isString() || !iter->isString())
				continue;

			outLanguage.labels[iter.key().asString()] = iter->asString();
		}

		return !outLanguage.labels.empty();
	}
	catch (const Json::Exception&)
	{
		return false;
	}
}

static void addOrReplaceLanguage(TranslationState& state, TranslationLanguage&& language)
{
	for (auto& existing : state.languages)
	{
		if (existing.code == language.code)
		{
			existing = std::move(language);

			return;
		}
	}

	state.languages.push_back(std::move(language));
}

static void selectDefaultLanguage(TranslationState& state)
{
	if (state.currentLanguageIndex >= 0
		&& state.currentLanguageIndex < (i32)state.languages.size())
	{
		return;
	}

	state.currentLanguageIndex = state.languages.empty() ? -1 : 0;

	for (size_t i = 0; i < state.languages.size(); i++)
	{
		if (state.languages[i].code == "en-us")
		{
			state.currentLanguageIndex = (i32)i;

			break;
		}
	}
}

bool translationLoadFolder(const char* folderPath)
{
	if (!ctx || !folderPath)
		return false;

	std::error_code errorCode;

	if (!fs::is_directory(folderPath, errorCode))
	{
		HUI_LOG("translation folder not found: %s", folderPath);

		return false;
	}

	TranslationState& state = ctx->translations;
	std::string selectedCode;

	if (state.currentLanguageIndex >= 0
		&& state.currentLanguageIndex < (i32)state.languages.size())
	{
		selectedCode = state.languages[state.currentLanguageIndex].code;
	}

	std::vector<TranslationLanguage> loadedLanguages;

	for (auto iter = fs::directory_iterator(folderPath, errorCode); iter != fs::directory_iterator(); iter.increment(errorCode))
	{
		if (errorCode)
			break;

		if (!iter->is_regular_file())
			continue;

		auto path = iter->path();
		auto extension = toLowerAscii(path.extension().string());

		if (extension != ".json")
			continue;

		TranslationLanguage language;

		if (parseTranslationFile(path, language))
		{
			bool replaced = false;

			for (auto& existing : loadedLanguages)
			{
				if (existing.code == language.code)
				{
					existing = std::move(language);
					replaced = true;
					break;
				}
			}

			if (!replaced)
				loadedLanguages.push_back(std::move(language));
		}
	}

	if (errorCode)
		return false;

	if (loadedLanguages.empty())
		return false;

	std::sort(loadedLanguages.begin(), loadedLanguages.end(), [](const TranslationLanguage& a, const TranslationLanguage& b)
		{
			return a.code < b.code;
		});

	state.folder = folderPath;
	state.languages = std::move(loadedLanguages);
	state.currentLanguageIndex = -1;

	if (!selectedCode.empty())
		translationSetLanguage(selectedCode.c_str());

	selectDefaultLanguage(state);

	return true;
}

bool translationLoadFile(const char* filePath)
{
	if (!ctx || !filePath)
		return false;

	TranslationLanguage language;

	if (!parseTranslationFile(fs::path(filePath), language))
		return false;

	TranslationState& state = ctx->translations;
	std::string selectedCode;

	if (state.currentLanguageIndex >= 0
		&& state.currentLanguageIndex < (i32)state.languages.size())
	{
		selectedCode = state.languages[state.currentLanguageIndex].code;
	}

	addOrReplaceLanguage(state, std::move(language));

	std::sort(state.languages.begin(), state.languages.end(), [](const TranslationLanguage& a, const TranslationLanguage& b)
		{
			return a.code < b.code;
		});

	if (!selectedCode.empty())
		translationSetLanguage(selectedCode.c_str());

	selectDefaultLanguage(state);

	return true;
}

bool translationSetLanguage(const char* code)
{
	if (!ctx || !code || !*code)
		return false;

	TranslationState& state = ctx->translations;
	std::string normalizedCode = normalizedLanguageCode(code);
	std::string lowerName = toLowerAscii(code);

	for (size_t i = 0; i < state.languages.size(); i++)
	{
		if (state.languages[i].code == normalizedCode
			|| toLowerAscii(state.languages[i].name) == lowerName)
		{
			state.currentLanguageIndex = (i32)i;

			return true;
		}
	}

	return false;
}

const char* translationGetLanguageCode()
{
	if (!ctx
		|| ctx->translations.currentLanguageIndex < 0
		|| ctx->translations.currentLanguageIndex >= (i32)ctx->translations.languages.size())
	{
		return "";
	}

	return ctx->translations.languages[ctx->translations.currentLanguageIndex].code.c_str();
}

const char* translationGetLanguageName()
{
	if (!ctx
		|| ctx->translations.currentLanguageIndex < 0
		|| ctx->translations.currentLanguageIndex >= (i32)ctx->translations.languages.size())
	{
		return "";
	}

	return ctx->translations.languages[ctx->translations.currentLanguageIndex].name.c_str();
}

u32 translationGetLanguageCount()
{
	if (!ctx)
		return 0;

	return (u32)ctx->translations.languages.size();
}

const char* translationGetLanguageCodeAt(u32 index)
{
	if (!ctx || (size_t)index >= ctx->translations.languages.size())
		return "";

	return ctx->translations.languages[index].code.c_str();
}

const char* translationGetLanguageNameAt(u32 index)
{
	if (!ctx || (size_t)index >= ctx->translations.languages.size())
		return "";

	return ctx->translations.languages[index].name.c_str();
}

static void replaceAll(std::string& text, const std::string& token, const std::string& value)
{
	if (token.empty())
		return;

	size_t position = 0;

	while ((position = text.find(token, position)) != std::string::npos)
	{
		text.replace(position, token.size(), value);
		position += value.size();
	}
}

const char* tr(const char* labelKey, std::initializer_list<TranslationVar> vars)
{
	if (!ctx || !labelKey)
		return labelKey ? labelKey : "";

	TranslationState& state = ctx->translations;
	std::string result = labelKey;

	if (state.currentLanguageIndex >= 0
		&& state.currentLanguageIndex < (i32)state.languages.size())
	{
		const auto& labels = state.languages[state.currentLanguageIndex].labels;
		auto iter = labels.find(labelKey);

		if (iter != labels.end())
			result = iter->second;
	}

	for (const auto& var : vars)
	{
		if (var.name.empty())
			continue;

		replaceAll(result, std::string("{{") + var.name + "}}", var.value);
	}

	std::string& buffer = state.resultBuffers[state.resultBufferIndex % TranslationState::resultBufferCount];
	state.resultBufferIndex++;
	buffer = std::move(result);

	return buffer.c_str();
}

void translationPrecacheLabels(HFont font)
{
	if (!ctx || !font)
		return;

	TranslationState& state = ctx->translations;

	if (state.currentLanguageIndex < 0
		|| state.currentLanguageIndex >= (i32)state.languages.size())
	{
		return;
	}

	for (const auto& labelPair : state.languages[state.currentLanguageIndex].labels)
	{
		fontPrecacheText(font, labelPair.second.c_str());
	}
}

TranslationVar::TranslationVar(const char* name, const char* value)
	: name(name ? name : "")
	, value(value ? value : "")
{}

TranslationVar::TranslationVar(const char* name, const std::string& value)
	: name(name ? name : "")
	, value(value)
{}

TranslationVar::TranslationVar(const char* name, bool value)
	: name(name ? name : "")
	, value(value ? "true" : "false")
{}

TranslationVar::TranslationVar(const char* name, i32 value)
	: name(name ? name : "")
	, value(std::to_string(value))
{}

TranslationVar::TranslationVar(const char* name, u32 value)
	: name(name ? name : "")
	, value(std::to_string(value))
{}

TranslationVar::TranslationVar(const char* name, i64 value)
	: name(name ? name : "")
	, value(std::to_string(value))
{}

TranslationVar::TranslationVar(const char* name, u64 value)
	: name(name ? name : "")
	, value(std::to_string(value))
{}

TranslationVar::TranslationVar(const char* name, f32 value)
	: name(name ? name : "")
{
	char buffer[64];
	snprintf(buffer, sizeof(buffer), "%.6g", value);
	this->value = buffer;
}

TranslationVar::TranslationVar(const char* name, f64 value)
	: name(name ? name : "")
{
	char buffer[64];
	snprintf(buffer, sizeof(buffer), "%.6g", value);
	this->value = buffer;
}

}
