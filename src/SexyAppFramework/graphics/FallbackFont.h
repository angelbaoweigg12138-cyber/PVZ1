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

#ifndef PVZP_SEXYAPPFRAMEWORK_GRAPHICS_FALLBACKFONT_H
#define PVZP_SEXYAPPFRAMEWORK_GRAPHICS_FALLBACKFONT_H

#include "misc/Rect.h"
#include <cstdint>

namespace Sexy
{

class MemoryImage;

struct FallbackGlyph
{
	MemoryImage*	mImage = nullptr;
	Rect			mSrcRect;
	int				mOffsetX = 0; // relative to pen X
	int				mOffsetY = 0; // relative to baseline Y (Y-down: negative is above baseline)
	int				mAdvance = 0;
	bool			mHasImage = false;
};

class FallbackFont
{
public:
	static bool				IsAvailable();
	static int				GetCharAdvance(char32_t theChar, uint16_t thePixelSize, bool theBold);
	static bool				GetGlyph(char32_t theChar, uint16_t thePixelSize, bool theBold, bool theOutline, FallbackGlyph& theOutGlyph);
	static void				Shutdown();
};

}

#endif // PVZP_SEXYAPPFRAMEWORK_GRAPHICS_FALLBACKFONT_H
