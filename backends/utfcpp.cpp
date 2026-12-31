#include "utfcpp.h"
#include <utf8.h>
#include <algorithm>
#include <string.h>

namespace hui
{
static bool utf8To32(const char* utf8Str, Utf32String& outUtf32Str)
{
	outUtf32Str.clear();

	if (!utf8Str)
		return false;

	try
	{
		utf8::utf8to32(
			(char*)utf8Str,
			(char*)(utf8Str + strlen(utf8Str)),
			std::back_inserter(outUtf32Str));
	}

	catch (const utf8::exception&)
	{
		outUtf32Str.clear();
		return false;
	}

	return true;
}

static bool utf32To8(const Utf32String& utf32Str, char** outUtf8Str)
{
	if (!outUtf8Str)
		return false;

	*outUtf8Str = nullptr;

	std::vector<char> chars;

	try
	{
		utf8::utf32to8(
			utf32Str.begin(),
			utf32Str.end(),
			std::back_inserter(chars));
	}

	catch (const utf8::exception&)
	{
		return false;
	}

	auto str = new char[chars.size() + 1];
	memset(str, 0, chars.size() + 1);

	for (size_t i = 0; i < chars.size(); i++)
	{
		str[i] = chars[i];
	}

	*outUtf8Str = str;
	return true;
}

static bool utf32To8NoAlloc(const Utf32String& utf32Str, const char* outUtf8Str, size_t maxUtf8StrLen)
{
	if (!outUtf8Str)
		return false;

	if (maxUtf8StrLen > 0)
		((char*)outUtf8Str)[0] = 0;

	std::vector<char> chars;

	try
	{
		utf8::utf32to8(
			utf32Str.begin(),
			utf32Str.end(),
			std::back_inserter(chars));
	}

	catch (const utf8::exception&)
	{
		if (maxUtf8StrLen > 0)
			((char*)outUtf8Str)[0] = 0;

		return false;
	}

	if (chars.empty())
	{
		if (maxUtf8StrLen > 0)
			((char*)outUtf8Str)[0] = 0;

		return true;
	}

	size_t copyCount = maxUtf8StrLen > 0
		? std::min(maxUtf8StrLen - 1, chars.size())
		: 0;

	while (copyCount > 0 && copyCount < chars.size()
		&& (((u8)chars[copyCount]) & 0xC0) == 0x80)
		--copyCount;

	for (size_t i = 0; i < copyCount; i++)
	{
		((char*)outUtf8Str)[i] = chars[i];
	}

	if (maxUtf8StrLen > 0)
		((char*)outUtf8Str)[copyCount] = 0;

	return true;
}

static size_t utf8Length(const char* utf8Str)
{
	if (!utf8Str)
		return 0;

	const char* current = utf8Str;
	const char* end = utf8Str + strlen(utf8Str);
	size_t count = 0;

	while (current < end)
	{
		try
		{
			const char* next = current;

			utf8::next(next, end);
			current = next;
		}

		catch (const utf8::exception&)
		{
			// malformed bytes still represent visible characters for masking
			++current;
		}

		++count;
	}

	return count;
}

static bool utf32To8NoAlloc(const u32* utf32Str, size_t utf32StrSize, const char* outUtf8Str, size_t maxOutUtf8StrSize)
{
	if (!outUtf8Str)
		return false;

	if (maxOutUtf8StrSize > 0)
		((char*)outUtf8Str)[0] = 0;

	if (!utf32Str)
		return utf32StrSize == 0;

	if (utf32StrSize == 0)
		return true;

	std::vector<char> chars;

	try
	{
		utf8::utf32to8(
			utf32Str,
			utf32Str + utf32StrSize,
			std::back_inserter(chars));
	}

	catch (const utf8::exception&)
	{
		return false;
	}

	if (chars.empty())
		return true;

	size_t copyCount = maxOutUtf8StrSize > 0
		? std::min(maxOutUtf8StrSize - 1, chars.size())
		: 0;

	while (copyCount > 0 && copyCount < chars.size()
		&& (((u8)chars[copyCount]) & 0xC0) == 0x80)
		--copyCount;

	for (size_t i = 0; i < copyCount; i++)
	{
		((char*)outUtf8Str)[i] = chars[i];
	}

	if (maxOutUtf8StrSize > 0)
		((char*)outUtf8Str)[copyCount] = 0;

	return true;
}

void initUtf(Services& services)
{
	services.utf32To8NoAlloc = utf32To8NoAlloc;
	services.utf8To32 = utf8To32;
	services.utf32To8 = utf32To8;
	services.utf8Length = utf8Length;
}

void shutdownUtf(Services& services)
{
	services.utf32To8NoAlloc = nullptr;
	services.utf8To32 = nullptr;
	services.utf32To8 = nullptr;
	services.utf8Length = nullptr;
}

}
