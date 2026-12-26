/*
 * Copyright (C) 2026 Zhou Qiankang <wszqkzqk@qq.com>
 *
 * SPDX-License-Identifier: LGPL-3.0-or-later
 *
 * This file is part of PvZ-Portable.
 *
 * PvZ-Portable is free software: you can redistribute it and/or modify
 * it under the terms of the GNU Lesser General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * PvZ-Portable is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU Lesser General Public License for more details.
 *
 * You should have received a copy of the GNU Lesser General Public License
 * along with PvZ-Portable. If not, see <https://www.gnu.org/licenses/>.
 */

#include "FallbackFont.h"

#ifdef _WIN32

#include "MemoryImage.h"
#include "SexyAppBase.h"

#include <algorithm>
#include <cstddef>
#include <memory>
#include <mutex>
#include <unordered_map>
#include <vector>

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#ifdef DrawText
#undef DrawText
#endif

namespace Sexy
{

namespace
{

constexpr int kAtlasSize = 512;
constexpr int kAtlasGutter = 1;

struct AdvanceKey
{
	char32_t	mChar;
	uint16_t	mPixelSize;
	bool		mBold;

	bool operator==(const AdvanceKey& theOther) const = default;
};

struct AdvanceKeyHash
{
	size_t operator()(const AdvanceKey& theKey) const noexcept
	{
		const uint64_t aBits =
			(static_cast<uint64_t>(theKey.mChar) << 17) |
			(static_cast<uint64_t>(theKey.mPixelSize) << 1) |
			(theKey.mBold ? 1ULL : 0ULL);
		return std::hash<uint64_t>{}(aBits);
	}
};

struct GlyphKey
{
	char32_t	mChar;
	uint16_t	mPixelSize;
	bool		mBold;
	bool		mOutline;

	bool operator==(const GlyphKey& theOther) const = default;
};

struct GlyphKeyHash
{
	size_t operator()(const GlyphKey& theKey) const noexcept
	{
		const uint64_t aBits =
			(static_cast<uint64_t>(theKey.mChar) << 18) |
			(static_cast<uint64_t>(theKey.mPixelSize) << 2) |
			(theKey.mBold ? 2ULL : 0ULL) |
			(theKey.mOutline ? 1ULL : 0ULL);
		return std::hash<uint64_t>{}(aBits);
	}
};

struct AtlasPage
{
	std::unique_ptr<MemoryImage>	mImage;
	int								mCursorX = kAtlasGutter;
	int								mCursorY = kAtlasGutter;
	int								mRowHeight = 0;
};

struct FallbackFontState
{
	HDC											mMemoryDC = nullptr;
	HFONT										mOriginalFont = nullptr;
	std::unordered_map<uint32_t, HFONT>			mFonts;
	std::vector<AtlasPage>						mPages;
	std::unordered_map<AdvanceKey, int, AdvanceKeyHash>			mAdvances;
	std::unordered_map<GlyphKey, FallbackGlyph, GlyphKeyHash>	mGlyphs;

	~FallbackFontState()
	{
		ReleaseGDI();
	}

	void ReleaseGDI()
	{
		if (mMemoryDC != nullptr)
		{
			if (mOriginalFont != nullptr)
			{
				SelectObject(mMemoryDC, mOriginalFont);
				mOriginalFont = nullptr;
			}
			DeleteDC(mMemoryDC);
			mMemoryDC = nullptr;
		}
		for (auto& aEntry : mFonts)
		{
			if (aEntry.second != nullptr)
				DeleteObject(aEntry.second);
		}
		mFonts.clear();
	}
};

std::mutex gFallbackMutex;
FallbackFontState gFallbackState;

const MAT2 kIdentityMat2 = {
	{ 0, 1 },
	{ 0, 0 },
	{ 0, 0 },
	{ 0, 1 }
};

HDC SelectFallbackFont(uint16_t thePixelSize, bool theBold)
{
	if (gFallbackState.mMemoryDC == nullptr)
	{
		gFallbackState.mMemoryDC = CreateCompatibleDC(nullptr);
		if (gFallbackState.mMemoryDC == nullptr)
			return nullptr;
	}

	const uint32_t aFontKey = (static_cast<uint32_t>(thePixelSize) << 1) | (theBold ? 1u : 0u);
	auto anItr = gFallbackState.mFonts.find(aFontKey);
	HFONT aFont = nullptr;
	if (anItr != gFallbackState.mFonts.end())
	{
		aFont = anItr->second;
	}
	else
	{
		aFont = CreateFontW(
			-static_cast<int>(thePixelSize),
			0,
			0,
			0,
			theBold ? FW_BOLD : FW_NORMAL,
			FALSE,
			FALSE,
			FALSE,
			DEFAULT_CHARSET,
			OUT_TT_PRECIS,
			CLIP_DEFAULT_PRECIS,
			ANTIALIASED_QUALITY,
			DEFAULT_PITCH | FF_DONTCARE,
			L"Microsoft YaHei UI"
		);
		gFallbackState.mFonts.emplace(aFontKey, aFont);
	}

	if (aFont == nullptr)
		return nullptr;

	HGDIOBJ aPrevObj = SelectObject(gFallbackState.mMemoryDC, aFont);
	if (gFallbackState.mOriginalFont == nullptr && aPrevObj != nullptr && aPrevObj != HGDI_ERROR)
		gFallbackState.mOriginalFont = static_cast<HFONT>(aPrevObj);

	return gFallbackState.mMemoryDC;
}

bool AllocateAtlasRect(int theWidth, int theHeight, MemoryImage*& theOutImage, Rect& theOutRect)
{
	if (theWidth <= 0 || theHeight <= 0 ||
		theWidth + 2 * kAtlasGutter > kAtlasSize ||
		theHeight + 2 * kAtlasGutter > kAtlasSize)
	{
		return false;
	}

	if (gSexyAppBase == nullptr || gSexyAppBase->mGLInterface == nullptr)
		return false;

	auto aTryPackOnPage = [&](AtlasPage& thePage) -> bool
	{
		if (thePage.mCursorX + theWidth + kAtlasGutter <= kAtlasSize &&
			thePage.mCursorY + theHeight + kAtlasGutter <= kAtlasSize)
		{
			theOutImage = thePage.mImage.get();
			theOutRect = Rect(thePage.mCursorX, thePage.mCursorY, theWidth, theHeight);
			thePage.mCursorX += theWidth + kAtlasGutter;
			thePage.mRowHeight = std::max(thePage.mRowHeight, theHeight);
			return true;
		}

		const int aNextY = thePage.mCursorY + thePage.mRowHeight + kAtlasGutter;
		if (aNextY + theHeight + kAtlasGutter <= kAtlasSize)
		{
			thePage.mCursorX = kAtlasGutter;
			thePage.mCursorY = aNextY;
			thePage.mRowHeight = theHeight;
			theOutImage = thePage.mImage.get();
			theOutRect = Rect(thePage.mCursorX, thePage.mCursorY, theWidth, theHeight);
			thePage.mCursorX += theWidth + kAtlasGutter;
			return true;
		}

		return false;
	};

	if (!gFallbackState.mPages.empty() && aTryPackOnPage(gFallbackState.mPages.back()))
		return true;

	for (size_t i = 0; i + 1 < gFallbackState.mPages.size(); ++i)
	{
		if (aTryPackOnPage(gFallbackState.mPages[i]))
			return true;
	}

	AtlasPage aNewPage;
	aNewPage.mImage = std::make_unique<MemoryImage>(gSexyAppBase);
	aNewPage.mImage->Create(kAtlasSize, kAtlasSize);
	aNewPage.mImage->SetImageMode(true, true);

	uint32_t* aBits = aNewPage.mImage->GetBits();
	if (aBits == nullptr)
		return false;

	// Fill transparent white (0x00FFFFFF in 0xAARRGGBB) to prevent dark bilinear fringes around antialiased glyphs.
	std::fill_n(aBits, static_cast<size_t>(kAtlasSize) * kAtlasSize, 0x00FFFFFFu);
	aNewPage.mImage->BitsChanged();

	gFallbackState.mPages.push_back(std::move(aNewPage));
	return aTryPackOnPage(gFallbackState.mPages.back());
}

} // namespace

bool FallbackFont::IsAvailable()
{
	return true;
}

int FallbackFont::GetCharAdvance(char32_t theChar, uint16_t thePixelSize, bool theBold)
{
	if (theChar == 0 || theChar > 0xFFFFu || thePixelSize == 0)
		return 0;

	std::scoped_lock aLock(gFallbackMutex);

	const AdvanceKey aKey{ theChar, thePixelSize, theBold };
	auto anItr = gFallbackState.mAdvances.find(aKey);
	if (anItr != gFallbackState.mAdvances.end())
		return anItr->second;

	HDC aDC = SelectFallbackFont(thePixelSize, theBold);
	if (aDC == nullptr)
		return 0;

	GLYPHMETRICS aMetrics{};
	const DWORD aRes = GetGlyphOutlineW(
		aDC,
		static_cast<UINT>(theChar),
		GGO_METRICS,
		&aMetrics,
		0,
		nullptr,
		&kIdentityMat2
	);

	const int anAdvance = (aRes == GDI_ERROR) ? 0 : std::max(0, static_cast<int>(aMetrics.gmCellIncX));
	gFallbackState.mAdvances.emplace(aKey, anAdvance);
	return anAdvance;
}

bool FallbackFont::GetGlyph(char32_t theChar, uint16_t thePixelSize, bool theBold, bool theOutline, FallbackGlyph& theOutGlyph)
{
	if (theChar == 0 || theChar > 0xFFFFu || thePixelSize == 0)
		return false;

	std::scoped_lock aLock(gFallbackMutex);

	const GlyphKey aKey{ theChar, thePixelSize, theBold, theOutline };
	auto anItr = gFallbackState.mGlyphs.find(aKey);
	if (anItr != gFallbackState.mGlyphs.end())
	{
		theOutGlyph = anItr->second;
		return true;
	}

	HDC aDC = SelectFallbackFont(thePixelSize, theBold);
	if (aDC == nullptr)
		return false;

	GLYPHMETRICS aMetrics{};
	const DWORD aBufSize = GetGlyphOutlineW(
		aDC,
		static_cast<UINT>(theChar),
		GGO_GRAY8_BITMAP,
		&aMetrics,
		0,
		nullptr,
		&kIdentityMat2
	);

	const AdvanceKey anAdvKey{ theChar, thePixelSize, theBold };
	if (aBufSize == GDI_ERROR)
	{
		FallbackGlyph anEmpty{};
		gFallbackState.mAdvances.emplace(anAdvKey, 0);
		gFallbackState.mGlyphs.emplace(aKey, anEmpty);
		theOutGlyph = anEmpty;
		return false;
	}

	FallbackGlyph aGlyph{};
	aGlyph.mAdvance = std::max(0, static_cast<int>(aMetrics.gmCellIncX));
	gFallbackState.mAdvances[anAdvKey] = aGlyph.mAdvance;

	if (aBufSize == 0 || aMetrics.gmBlackBoxX == 0 || aMetrics.gmBlackBoxY == 0)
	{
		aGlyph.mHasImage = false;
		gFallbackState.mGlyphs.emplace(aKey, aGlyph);
		theOutGlyph = aGlyph;
		return true;
	}

	std::vector<uint8_t> aRawBits(aBufSize);
	const DWORD aReadRes = GetGlyphOutlineW(
		aDC,
		static_cast<UINT>(theChar),
		GGO_GRAY8_BITMAP,
		&aMetrics,
		aBufSize,
		aRawBits.data(),
		&kIdentityMat2
	);
	if (aReadRes == GDI_ERROR)
	{
		aGlyph.mHasImage = false;
		gFallbackState.mGlyphs.emplace(aKey, aGlyph);
		theOutGlyph = aGlyph;
		return true;
	}

	const int aGlyphW = static_cast<int>(aMetrics.gmBlackBoxX);
	const int aGlyphH = static_cast<int>(aMetrics.gmBlackBoxY);
	const int aPitch = (aGlyphW + 3) & ~3;
	if (static_cast<size_t>(aPitch) * static_cast<size_t>(aGlyphH) > aRawBits.size())
	{
		aGlyph.mHasImage = false;
		gFallbackState.mGlyphs.emplace(aKey, aGlyph);
		theOutGlyph = aGlyph;
		return true;
	}

	std::vector<uint8_t> aAlphaMap(static_cast<size_t>(aGlyphW) * static_cast<size_t>(aGlyphH));
	for (int y = 0; y < aGlyphH; ++y)
	{
		const uint8_t* aSrcRow = aRawBits.data() + static_cast<size_t>(y) * static_cast<size_t>(aPitch);
		uint8_t* aDstRow = aAlphaMap.data() + static_cast<size_t>(y) * static_cast<size_t>(aGlyphW);
		for (int x = 0; x < aGlyphW; ++x)
		{
			aDstRow[x] = static_cast<uint8_t>(std::min(255, (static_cast<int>(aSrcRow[x]) * 255 + 32) / 64));
		}
	}

	const int aPad = theOutline ? 1 : 0;
	const int aOutW = aGlyphW + 2 * aPad;
	const int aOutH = aGlyphH + 2 * aPad;

	MemoryImage* anAtlasImage = nullptr;
	Rect aPackedRect;
	if (!AllocateAtlasRect(aOutW, aOutH, anAtlasImage, aPackedRect))
	{
		aGlyph.mHasImage = false;
		// Only cache if the glyph itself cannot fit in an atlas page; otherwise allow retry once GLInterface is ready.
		if (aOutW + 2 * kAtlasGutter > kAtlasSize || aOutH + 2 * kAtlasGutter > kAtlasSize)
			gFallbackState.mGlyphs.emplace(aKey, aGlyph);
		theOutGlyph = aGlyph;
		return true;
	}

	uint32_t* anAtlasBits = anAtlasImage->GetBits();
	for (int oy = 0; oy < aOutH; ++oy)
	{
		uint32_t* aDstRow = anAtlasBits + static_cast<size_t>(aPackedRect.mY + oy) * kAtlasSize + aPackedRect.mX;
		for (int ox = 0; ox < aOutW; ++ox)
		{
			uint8_t aAlpha = 0;
			if (theOutline)
			{
				const int aCenterX = ox - 1;
				const int aCenterY = oy - 1;
				const int aMinY = std::max(0, aCenterY - 1);
				const int aMaxY = std::min(aGlyphH - 1, aCenterY + 1);
				const int aMinX = std::max(0, aCenterX - 1);
				const int aMaxX = std::min(aGlyphW - 1, aCenterX + 1);
				for (int sy = aMinY; sy <= aMaxY; ++sy)
				{
					const uint8_t* aAlphaRow = aAlphaMap.data() + static_cast<size_t>(sy) * static_cast<size_t>(aGlyphW);
					for (int sx = aMinX; sx <= aMaxX; ++sx)
					{
						if (aAlphaRow[sx] > aAlpha)
							aAlpha = aAlphaRow[sx];
					}
				}
			}
			else
			{
				aAlpha = aAlphaMap[static_cast<size_t>(oy) * static_cast<size_t>(aGlyphW) + static_cast<size_t>(ox)];
			}

			aDstRow[ox] = (static_cast<uint32_t>(aAlpha) << 24) | 0x00FFFFFFu;
		}
	}

	anAtlasImage->BitsChanged();

	aGlyph.mImage = anAtlasImage;
	aGlyph.mSrcRect = aPackedRect;
	aGlyph.mOffsetX = static_cast<int>(aMetrics.gmptGlyphOrigin.x) - aPad;
	aGlyph.mOffsetY = -static_cast<int>(aMetrics.gmptGlyphOrigin.y) - aPad;
	aGlyph.mHasImage = true;

	gFallbackState.mGlyphs.emplace(aKey, aGlyph);
	theOutGlyph = aGlyph;
	return true;
}

void FallbackFont::Shutdown()
{
	std::scoped_lock aLock(gFallbackMutex);

	gFallbackState.mGlyphs.clear();
	gFallbackState.mAdvances.clear();
	gFallbackState.mPages.clear();
	gFallbackState.ReleaseGDI();
}

} // namespace Sexy

#elif defined(__APPLE__)

#include "MemoryImage.h"
#include "SexyAppBase.h"

#include <CoreFoundation/CoreFoundation.h>
#include <CoreGraphics/CoreGraphics.h>
#include <CoreText/CoreText.h>

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <memory>
#include <mutex>
#include <unordered_map>
#include <vector>

namespace Sexy
{

namespace
{

constexpr int kAppleAtlasSize = 512;
constexpr int kAppleAtlasGutter = 1;

struct AppleAdvanceKey
{
	char32_t	mChar;
	uint16_t	mPixelSize;
	bool		mBold;

	bool operator==(const AppleAdvanceKey& theOther) const = default;
};

struct AppleAdvanceKeyHash
{
	size_t operator()(const AppleAdvanceKey& theKey) const noexcept
	{
		const uint64_t aBits =
			(static_cast<uint64_t>(theKey.mChar) << 17) |
			(static_cast<uint64_t>(theKey.mPixelSize) << 1) |
			(theKey.mBold ? 1ULL : 0ULL);
		return std::hash<uint64_t>{}(aBits);
	}
};

struct AppleGlyphKey
{
	char32_t	mChar;
	uint16_t	mPixelSize;
	bool		mBold;
	bool		mOutline;

	bool operator==(const AppleGlyphKey& theOther) const = default;
};

struct AppleGlyphKeyHash
{
	size_t operator()(const AppleGlyphKey& theKey) const noexcept
	{
		const uint64_t aBits =
			(static_cast<uint64_t>(theKey.mChar) << 18) |
			(static_cast<uint64_t>(theKey.mPixelSize) << 2) |
			(theKey.mBold ? 2ULL : 0ULL) |
			(theKey.mOutline ? 1ULL : 0ULL);
		return std::hash<uint64_t>{}(aBits);
	}
};

struct AppleFontKey
{
	uint16_t	mPixelSize;
	bool		mBold;

	bool operator==(const AppleFontKey& theOther) const = default;
};

struct AppleFontKeyHash
{
	size_t operator()(const AppleFontKey& theKey) const noexcept
	{
		return std::hash<uint32_t>{}((static_cast<uint32_t>(theKey.mPixelSize) << 1) | (theKey.mBold ? 1U : 0U));
	}
};

struct AppleAtlasPage
{
	std::unique_ptr<MemoryImage> mImage;
	int mCursorX = kAppleAtlasGutter;
	int mCursorY = kAppleAtlasGutter;
	int mRowHeight = 0;
};

struct AppleFallbackState
{
	std::unordered_map<AppleFontKey, CTFontRef, AppleFontKeyHash> mFonts;
	std::vector<AppleAtlasPage> mPages;
	std::unordered_map<AppleAdvanceKey, int, AppleAdvanceKeyHash> mAdvances;
	std::unordered_map<AppleGlyphKey, FallbackGlyph, AppleGlyphKeyHash> mGlyphs;

	void ReleaseFonts()
	{
		for (auto& aPair : mFonts)
		{
			if (aPair.second != nullptr)
				CFRelease(aPair.second);
		}
		mFonts.clear();
	}

	~AppleFallbackState()
	{
		ReleaseFonts();
	}
};

std::mutex gAppleFallbackMutex;
AppleFallbackState gAppleFallbackState;

CTFontRef GetAppleBaseFont(uint16_t thePixelSize, bool theBold)
{
	const AppleFontKey aKey{ thePixelSize, theBold };
	auto anItr = gAppleFallbackState.mFonts.find(aKey);
	if (anItr != gAppleFallbackState.mFonts.end())
		return anItr->second;

	const CGFloat aSize = static_cast<CGFloat>(thePixelSize);
	const CFStringRef kCandidatesBold[] = {
		CFSTR("PingFangSC-Semibold"),
		CFSTR("PingFangSC-Medium"),
		CFSTR("STHeitiSC-Medium"),
		CFSTR("HiraginoSansGB-W6"),
	};
	const CFStringRef kCandidatesRegular[] = {
		CFSTR("PingFangSC-Regular"),
		CFSTR("STHeitiSC-Light"),
		CFSTR("HiraginoSansGB-W3"),
	};

	CTFontRef aFont = nullptr;
	if (theBold)
	{
		for (CFStringRef aName : kCandidatesBold)
		{
			aFont = CTFontCreateWithName(aName, aSize, nullptr);
			if (aFont != nullptr)
				break;
		}
	}
	if (aFont == nullptr)
	{
		for (CFStringRef aName : kCandidatesRegular)
		{
			aFont = CTFontCreateWithName(aName, aSize, nullptr);
			if (aFont != nullptr)
				break;
		}
	}
	if (aFont == nullptr)
	{
		aFont = CTFontCreateUIFontForLanguage(kCTFontUIFontSystem, aSize, CFSTR("zh-Hans"));
	}

	gAppleFallbackState.mFonts.emplace(aKey, aFont);
	return aFont;
}

bool ResolveAppleGlyph(
	char32_t theChar,
	uint16_t thePixelSize,
	bool theBold,
	CTFontRef& outFont,
	bool& outOwnsFont,
	CGGlyph& outGlyph)
{
	outFont = nullptr;
	outOwnsFont = false;
	outGlyph = 0;

	CTFontRef aBaseFont = GetAppleBaseFont(thePixelSize, theBold);
	if (aBaseFont == nullptr)
		return false;

	UniChar aUtf16[2] = { 0, 0 };
	CFIndex aLen = 0;
	if (theChar <= 0xFFFFu)
	{
		aUtf16[0] = static_cast<UniChar>(theChar);
		aLen = 1;
	}
	else if (theChar <= 0x10FFFFu)
	{
		const char32_t aAdj = theChar - 0x10000u;
		aUtf16[0] = static_cast<UniChar>(0xD800u + (aAdj >> 10));
		aUtf16[1] = static_cast<UniChar>(0xDC00u + (aAdj & 0x3FFu));
		aLen = 2;
	}
	else
	{
		return false;
	}

	CGGlyph aGlyphs[2] = { 0, 0 };
	if (CTFontGetGlyphsForCharacters(aBaseFont, aUtf16, aGlyphs, aLen) && aGlyphs[0] != 0)
	{
		outFont = aBaseFont;
		outOwnsFont = false;
		outGlyph = aGlyphs[0];
		return true;
	}

	CFStringRef aStr = CFStringCreateWithCharacters(kCFAllocatorDefault, aUtf16, aLen);
	if (aStr == nullptr)
		return false;
	CTFontRef aFallback = CTFontCreateForString(aBaseFont, aStr, CFRangeMake(0, aLen));
	CFRelease(aStr);
	if (aFallback == nullptr)
		return false;

	if (CTFontGetGlyphsForCharacters(aFallback, aUtf16, aGlyphs, aLen) && aGlyphs[0] != 0)
	{
		outFont = aFallback;
		outOwnsFont = true;
		outGlyph = aGlyphs[0];
		return true;
	}

	CFRelease(aFallback);
	return false;
}

bool AllocateAppleAtlasRect(int theWidth, int theHeight, MemoryImage*& theOutImage, Rect& theOutRect)
{
	if (gSexyAppBase == nullptr || gSexyAppBase->mGLInterface == nullptr)
		return false;

	if (theWidth <= 0 || theHeight <= 0 ||
		theWidth + 2 * kAppleAtlasGutter > kAppleAtlasSize ||
		theHeight + 2 * kAppleAtlasGutter > kAppleAtlasSize)
	{
		return false;
	}

	auto aTryPackOnPage = [&](AppleAtlasPage& thePage) -> bool {
		if (thePage.mCursorX + theWidth + kAppleAtlasGutter > kAppleAtlasSize)
		{
			thePage.mCursorX = kAppleAtlasGutter;
			thePage.mCursorY += thePage.mRowHeight + kAppleAtlasGutter;
			thePage.mRowHeight = 0;
		}
		if (thePage.mCursorY + theHeight + kAppleAtlasGutter > kAppleAtlasSize)
			return false;

		theOutImage = thePage.mImage.get();
		theOutRect = Rect(thePage.mCursorX, thePage.mCursorY, theWidth, theHeight);
		thePage.mCursorX += theWidth + kAppleAtlasGutter;
		if (theHeight > thePage.mRowHeight)
			thePage.mRowHeight = theHeight;
		return true;
	};

	for (AppleAtlasPage& aPage : gAppleFallbackState.mPages)
	{
		if (aTryPackOnPage(aPage))
			return true;
	}

	AppleAtlasPage aNewPage;
	aNewPage.mImage = std::make_unique<MemoryImage>(gSexyAppBase);
	aNewPage.mImage->Create(kAppleAtlasSize, kAppleAtlasSize);
	aNewPage.mImage->mHasAlpha = true;
	aNewPage.mImage->mHasTrans = true;
	aNewPage.mImage->mPurgeBits = false;
	aNewPage.mImage->Clear();
	aNewPage.mImage->BitsChanged();

	gAppleFallbackState.mPages.push_back(std::move(aNewPage));
	return aTryPackOnPage(gAppleFallbackState.mPages.back());
}

} // namespace

bool FallbackFont::IsAvailable()
{
	return true;
}

int FallbackFont::GetCharAdvance(char32_t theChar, uint16_t thePixelSize, bool theBold)
{
	if (theChar == 0 || theChar > 0x10FFFFu || thePixelSize == 0)
		return 0;

	std::scoped_lock aLock(gAppleFallbackMutex);

	const AppleAdvanceKey aKey{ theChar, thePixelSize, theBold };
	auto anItr = gAppleFallbackState.mAdvances.find(aKey);
	if (anItr != gAppleFallbackState.mAdvances.end())
		return anItr->second;

	CTFontRef aFont = nullptr;
	bool aOwnsFont = false;
	CGGlyph aGlyph = 0;
	if (!ResolveAppleGlyph(theChar, thePixelSize, theBold, aFont, aOwnsFont, aGlyph))
	{
		gAppleFallbackState.mAdvances.emplace(aKey, 0);
		return 0;
	}

	CGSize aAdvSize{};
	const double aAdv = CTFontGetAdvancesForGlyphs(aFont, kCTFontOrientationHorizontal, &aGlyph, &aAdvSize, 1);
	if (aOwnsFont)
		CFRelease(aFont);

	const int anAdvance = std::max(0, static_cast<int>(std::lround(aAdv)));
	gAppleFallbackState.mAdvances.emplace(aKey, anAdvance);
	return anAdvance;
}

bool FallbackFont::GetGlyph(char32_t theChar, uint16_t thePixelSize, bool theBold, bool theOutline, FallbackGlyph& theOutGlyph)
{
	if (theChar == 0 || theChar > 0x10FFFFu || thePixelSize == 0)
		return false;

	std::scoped_lock aLock(gAppleFallbackMutex);

	const AppleGlyphKey aKey{ theChar, thePixelSize, theBold, theOutline };
	auto anItr = gAppleFallbackState.mGlyphs.find(aKey);
	if (anItr != gAppleFallbackState.mGlyphs.end())
	{
		theOutGlyph = anItr->second;
		return true;
	}

	CTFontRef aFont = nullptr;
	bool aOwnsFont = false;
	CGGlyph aCgGlyph = 0;
	const AppleAdvanceKey anAdvKey{ theChar, thePixelSize, theBold };
	if (!ResolveAppleGlyph(theChar, thePixelSize, theBold, aFont, aOwnsFont, aCgGlyph))
	{
		FallbackGlyph anEmpty{};
		gAppleFallbackState.mAdvances.emplace(anAdvKey, 0);
		gAppleFallbackState.mGlyphs.emplace(aKey, anEmpty);
		theOutGlyph = anEmpty;
		return false;
	}

	CGSize aAdvSize{};
	const double aAdv = CTFontGetAdvancesForGlyphs(aFont, kCTFontOrientationHorizontal, &aCgGlyph, &aAdvSize, 1);
	CGRect aBBox = CTFontGetBoundingRectsForGlyphs(aFont, kCTFontOrientationHorizontal, &aCgGlyph, nullptr, 1);

	FallbackGlyph aGlyph{};
	aGlyph.mAdvance = std::max(0, static_cast<int>(std::lround(aAdv)));
	gAppleFallbackState.mAdvances[anAdvKey] = aGlyph.mAdvance;

	if (aBBox.size.width <= 0.01 || aBBox.size.height <= 0.01)
	{
		if (aOwnsFont)
			CFRelease(aFont);
		aGlyph.mHasImage = false;
		gAppleFallbackState.mGlyphs.emplace(aKey, aGlyph);
		theOutGlyph = aGlyph;
		return true;
	}

	const int aMinX = static_cast<int>(std::floor(aBBox.origin.x)) - 1;
	const int aMinY = static_cast<int>(std::floor(aBBox.origin.y)) - 1;
	const int aMaxX = static_cast<int>(std::ceil(aBBox.origin.x + aBBox.size.width)) + 1;
	const int aMaxY = static_cast<int>(std::ceil(aBBox.origin.y + aBBox.size.height)) + 1;
	const int aGlyphW = std::max(1, aMaxX - aMinX);
	const int aGlyphH = std::max(1, aMaxY - aMinY);

	std::vector<uint8_t> aAlphaMap(static_cast<size_t>(aGlyphW) * static_cast<size_t>(aGlyphH), 0);
	CGContextRef aCtx = CGBitmapContextCreate(
		aAlphaMap.data(),
		static_cast<size_t>(aGlyphW),
		static_cast<size_t>(aGlyphH),
		8,
		static_cast<size_t>(aGlyphW),
		nullptr,
		kCGImageAlphaOnly
	);
	if (aCtx == nullptr)
	{
		if (aOwnsFont)
			CFRelease(aFont);
		aGlyph.mHasImage = false;
		gAppleFallbackState.mGlyphs.emplace(aKey, aGlyph);
		theOutGlyph = aGlyph;
		return true;
	}

	CGContextSetAllowsAntialiasing(aCtx, true);
	CGContextSetShouldAntialias(aCtx, true);
	CGContextSetAllowsFontSmoothing(aCtx, false);
	CGContextSetAlpha(aCtx, 1.0);

	// CoreGraphics bitmap origin is bottom-left; pen sits at (-aMinX, -aMinY).
	const CGPoint aPos = CGPointMake(static_cast<CGFloat>(-aMinX), static_cast<CGFloat>(-aMinY));
	CTFontDrawGlyphs(aFont, &aCgGlyph, &aPos, 1, aCtx);
	CGContextRelease(aCtx);
	if (aOwnsFont)
		CFRelease(aFont);

	const int aPad = theOutline ? 1 : 0;
	const int aOutW = aGlyphW + 2 * aPad;
	const int aOutH = aGlyphH + 2 * aPad;

	MemoryImage* anAtlasImage = nullptr;
	Rect aPackedRect;
	if (!AllocateAppleAtlasRect(aOutW, aOutH, anAtlasImage, aPackedRect))
	{
		aGlyph.mHasImage = false;
		if (aOutW + 2 * kAppleAtlasGutter > kAppleAtlasSize || aOutH + 2 * kAppleAtlasGutter > kAppleAtlasSize)
			gAppleFallbackState.mGlyphs.emplace(aKey, aGlyph);
		theOutGlyph = aGlyph;
		return true;
	}

	uint32_t* anAtlasBits = anAtlasImage->GetBits();
	for (int oy = 0; oy < aOutH; ++oy)
	{
		uint32_t* aDstRow = anAtlasBits + static_cast<size_t>(aPackedRect.mY + oy) * kAppleAtlasSize + aPackedRect.mX;
		for (int ox = 0; ox < aOutW; ++ox)
		{
			uint8_t aAlpha = 0;
			if (theOutline)
			{
				const int aCenterX = ox - 1;
				const int aCenterY = oy - 1;
				const int aSy0 = std::max(0, aCenterY - 1);
				const int aSy1 = std::min(aGlyphH - 1, aCenterY + 1);
				const int aSx0 = std::max(0, aCenterX - 1);
				const int aSx1 = std::min(aGlyphW - 1, aCenterX + 1);
				for (int sy = aSy0; sy <= aSy1; ++sy)
				{
					const uint8_t* aAlphaRow = aAlphaMap.data() + static_cast<size_t>(sy) * static_cast<size_t>(aGlyphW);
					for (int sx = aSx0; sx <= aSx1; ++sx)
					{
						if (aAlphaRow[sx] > aAlpha)
							aAlpha = aAlphaRow[sx];
					}
				}
			}
			else
			{
				aAlpha = aAlphaMap[static_cast<size_t>(oy) * static_cast<size_t>(aGlyphW) + static_cast<size_t>(ox)];
			}

			aDstRow[ox] = (static_cast<uint32_t>(aAlpha) << 24) | 0x00FFFFFFu;
		}
	}

	anAtlasImage->BitsChanged();

	// Row 0 of CGBitmapContext corresponds to top of bbox (y = aMaxY above baseline in CG Y-up -> -aMaxY in Y-down).
	aGlyph.mImage = anAtlasImage;
	aGlyph.mSrcRect = aPackedRect;
	aGlyph.mOffsetX = aMinX - aPad;
	aGlyph.mOffsetY = -aMaxY - aPad;
	aGlyph.mHasImage = true;

	gAppleFallbackState.mGlyphs.emplace(aKey, aGlyph);
	theOutGlyph = aGlyph;
	return true;
}

void FallbackFont::Shutdown()
{
	std::scoped_lock aLock(gAppleFallbackMutex);

	gAppleFallbackState.mGlyphs.clear();
	gAppleFallbackState.mAdvances.clear();
	gAppleFallbackState.mPages.clear();
	gAppleFallbackState.ReleaseFonts();
}

} // namespace Sexy

#else

namespace Sexy
{

bool FallbackFont::IsAvailable()
{
	return false;
}

int FallbackFont::GetCharAdvance([[maybe_unused]] char32_t theChar, [[maybe_unused]] uint16_t thePixelSize, [[maybe_unused]] bool theBold)
{
	return 0;
}

bool FallbackFont::GetGlyph([[maybe_unused]] char32_t theChar, [[maybe_unused]] uint16_t thePixelSize, [[maybe_unused]] bool theBold, [[maybe_unused]] bool theOutline, [[maybe_unused]] FallbackGlyph& theOutGlyph)
{
	return false;
}

void FallbackFont::Shutdown()
{
}

} // namespace Sexy

#endif
