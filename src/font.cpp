#include "horus.h"
#include "font.h"
#include "util.h"
#include "theme.h"
#include <string.h>
#include "context.h"

namespace hui
{
Font::Font(const std::string& fontFilename, u32 faceSize)
{
	load(fontFilename, faceSize);
}

void Font::load(const std::string& fontFilename, u32 facePointSize)
{
	filename = fontFilename;
	faceSize = facePointSize;
	fontData = nullptr;
	fontDataSize = 0;

	// clear cached glyphs/kerning when switching to a different face, unless
	// resetFaceSize is rebuilding the atlas in place for the current glyphs
	if (!resizeFaceMode)
		deleteGlyphs();

	if (fontInfo.fontFace)
	{
		if (ctx->settings.services.freeFont)
			ctx->settings.services.freeFont(fontInfo.fontFace);
		fontInfo.fontFace = 0;
	}

	if (!ctx->settings.services.loadFont)
		return;

	if (!ctx->settings.services.loadFont(fontFilename.c_str(), facePointSize, fontInfo))
		return;
}

void Font::loadFromMemory(const void* data, size_t size, u32 facePointSize)
{
	fontData = data;
	fontDataSize = size;
	faceSize = facePointSize;

	if (!resizeFaceMode)
		deleteGlyphs();

	if (fontInfo.fontFace)
	{
		if (ctx->settings.services.freeFont)
			ctx->settings.services.freeFont(fontInfo.fontFace);
		fontInfo.fontFace = 0;
	}

	if (!ctx->settings.services.loadFontFromMemory)
		return;

	if (!ctx->settings.services.loadFontFromMemory(data, size, facePointSize, fontInfo))
		return;
}

void Font::resetFaceSize(u32 fontFaceSize)
{
	faceSize = fontFaceSize;
	resizeFaceMode = true;

	if (fontData)
		loadFromMemory(fontData, fontDataSize, faceSize);
	else
		load(filename, faceSize);

	kerningPairs.clear();

	for (auto& glyph : glyphs)
	{
		cacheGlyph(glyph.first);
	}

	resizeFaceMode = false;
}

Font::~Font()
{
	if (fontInfo.fontFace)
	{
		if (ctx && ctx->settings.services.freeFont)
			ctx->settings.services.freeFont(fontInfo.fontFace);
	}

	deleteGlyphs();
}

FontGlyph* Font::getGlyph(GlyphCode glyphCode)
{
	auto iter = glyphs.find(glyphCode);

	// glyph not cached, do it
	if (iter == glyphs.end())
	{
		return cacheGlyph(glyphCode);
	}

	return iter->second;
}

f32 Font::getKerning(GlyphCode leftGlyphCode, GlyphCode rightGlyphCode)
{
	if (!ctx || !fontInfo.fontFace || !ctx->settings.services.getFontKerning)
		return 0;

	// compose a 64-bit key: left in high 32 bits, right in low 32 bits.
	// parentheses are required because << has lower precedence than +.
	u64 hash = (((u64)leftGlyphCode) << 32) | (u64)rightGlyphCode;
	auto iter = kerningPairs.find(hash);

	if (iter != kerningPairs.end())
	{
		return iter->second;
	}
	else
	{
		auto kern = ctx->settings.services.getFontKerning(fontInfo.fontFace, leftGlyphCode, rightGlyphCode);
		kerningPairs[hash] = kern;

		return kern;
	}

	return 0;
}

bool Font::precacheGlyphs(const Utf32String& glyphCodes)
{
	size_t previousCount = glyphs.size();

	for (auto glyphCode : glyphCodes)
	{
		cacheGlyph(glyphCode);
	}

	return glyphs.size() != previousCount;
}

bool Font::precacheGlyphs(u32* glyphs, u32 glyphCount)
{
	size_t previousCount = this->glyphs.size();

	for (size_t i = 0; i < glyphCount; i++)
	{
		cacheGlyph(glyphs[i]);
	}

	return this->glyphs.size() != previousCount;
}

void Font::precacheLatinAlphabetGlyphs()
{
	static const char alphabet[] = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ1234567890!@#$%^&*()_+-=~`[]{};':\",./<>?\\|? ";

	for (size_t i = 0; alphabet[i]; i++)
	{
		cacheGlyph((GlyphCode)(u8)alphabet[i]);
	}

	// registered trademark and copyright are multi-byte UTF-8 in source, cache their code points explicitly
	cacheGlyph(0x00AE);
	cacheGlyph(0x00A9);
}

FontGlyph* Font::cacheGlyph(GlyphCode glyphCode)
{
	if (!fontInfo.fontFace || !ctx || !ctx->settings.services.rasterizeFontGlyph)
	{
		return nullptr;
	}

	auto iter = glyphs.find(glyphCode);

	if (iter != glyphs.end() && !resizeFaceMode)
		return iter->second;

	FontGlyph* fontGlyph = resizeFaceMode ? iter->second : new FontGlyph();

	if (resizeFaceMode)
	{
		delete[] fontGlyph->rgbaBuffer;
		fontGlyph->rgbaBuffer = nullptr;
	}

	auto ret = ctx->settings.services.rasterizeFontGlyph(fontInfo.fontFace, glyphCode, *fontGlyph);

	if (!ret)
	{
		if (!resizeFaceMode)
			delete fontGlyph;

		return nullptr;
	}

	// if we do not currently resizing the font glyphs
	if (!resizeFaceMode)
	{
		glyphs.insert(std::make_pair(glyphCode, fontGlyph));

		if (!fontGlyph->image)
		{
			Image* glyphImage = new Image();
			glyphImage->width = fontGlyph->pixelWidth;
			glyphImage->height = fontGlyph->pixelHeight;
			size_t pixelCount = (size_t)fontGlyph->pixelWidth * fontGlyph->pixelHeight;
			glyphImage->pixels.resize(pixelCount);

			if (pixelCount && fontGlyph->rgbaBuffer)
				memcpy(glyphImage->pixels.data(), fontGlyph->rgbaBuffer, pixelCount * sizeof(Rgba32));

			fontGlyph->image = glyphImage;
		}

		for (auto* theme : ctx->themes)
		{
			if (!theme)
				continue;

			for (auto& fontVar : theme->fonts)
			{
				if (&fontVar->font == this)
				{
					theme->atlasDirty = true;
					break;
				}
			}
		}
	}
	else
	{
		// if we are in resize mode, then just contextUpdate the image buffer for the glyph and its size
		auto img = (Image*)fontGlyph->image;

		if (img)
		{
			img->pixels.clear();
			size_t pixelCount = (size_t)fontGlyph->pixelWidth * fontGlyph->pixelHeight;
			img->pixels.resize(pixelCount);
			img->width = fontGlyph->pixelWidth;
			img->height = fontGlyph->pixelHeight;

			if (pixelCount && fontGlyph->rgbaBuffer)
			{
				memcpy(img->pixels.data(), fontGlyph->rgbaBuffer, pixelCount * sizeof(Rgba32));
			}
		}
	}

	return fontGlyph;
}

Image* Font::getGlyphImage(GlyphCode glyphCode)
{
	auto iter = glyphs.find(glyphCode);

	if (iter == glyphs.end())
		return nullptr;

	return (Image*)iter->second->image;
}

void Font::deleteGlyphs()
{
	for (auto& glyph : glyphs)
	{
		delete[] glyph.second->rgbaBuffer;
		delete (Image*)glyph.second->image;
		delete glyph.second;
	}

	kerningPairs.clear();
	glyphs.clear();
}

FontTextSize Font::computeTextSize(const GlyphCode* const text, u32 size, u32 maxWidth)
{
	FontTextSize fsize;

	if (ctx)
	{
		return ctx->renderer.computeSizeOrDrawText(text, size, Rect(0, 0, (f32)maxWidth, FLT_MAX), HAlignType::Left, VAlignType::Top, false, this);
	}
	
	return fsize;
}

FontTextSize Font::computeTextSize(const Utf32String& text)
{
	FontTextSize fsize;

	if (ctx)
	{
		return ctx->renderer.computeSizeOrDrawText(text.data(), (u32)text.size(), Rect(0, 0, FLT_MAX, FLT_MAX), HAlignType::Left, VAlignType::Top, false, this);
	}

	return fsize;
}

FontTextSize Font::computeTextSize(const char* text, u32 maxWidth)
{
	FontTextSize fsize;

	if (ctx)
	{
		return ctx->renderer.computeSizeOrDrawText(text, Rect(0, 0, maxWidth, FLT_MAX), HAlignType::Left, VAlignType::Top, false, this);
	}
	
	return fsize;
}

}