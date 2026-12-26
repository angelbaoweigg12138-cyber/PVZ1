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

#include "LevelingVfx.h"

#include "../../GameConstants.h"
#include "../../LawnApp.h"
#include "LevelingSystem.h"
#include "../Board.h"
#include "../Plant.h"
#include "../../SexyAppFramework/imagelib/ImageLib.h"
#include "SexyAppBase.h"
#include "graphics/Graphics.h"
#include "graphics/MemoryImage.h"
#include "graphics/TriVertex.h"
#include "misc/SexyMatrix.h"

#include <SDL3/SDL_filesystem.h>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <format>
#include <string>

namespace LevelingVfx
{
namespace
{

constexpr float kPi = 3.14159265358979323846f;
constexpr float kTwoPi = 6.28318530717958647692f;
constexpr float kHalfPi = 1.57079632679489661923f;
constexpr uint32_t kDefaultRngSeed = 0x5A17C93Du;
constexpr int kGlowTexSize = 64;
constexpr int kWhiteTexSize = 4;

VfxManager* gActiveVfxHead = nullptr;

inline float Clamp01(float v) noexcept
{
	return std::clamp(v, 0.0f, 1.0f);
}

inline int ClampByte(int v) noexcept
{
	return std::clamp(v, 0, 255);
}

inline int RoundToInt(float v) noexcept
{
	return static_cast<int>(std::lround(v));
}

inline float SmoothStep(float t) noexcept
{
	const float c = Clamp01(t);
	return c * c * (3.0f - 2.0f * c);
}

inline float EaseOutCubic(float t) noexcept
{
	const float inv = 1.0f - Clamp01(t);
	return 1.0f - inv * inv * inv;
}

inline float EaseOutQuart(float t) noexcept
{
	const float inv = 1.0f - Clamp01(t);
	const float inv2 = inv * inv;
	return 1.0f - inv2 * inv2;
}

inline Sexy::Color MakeColor(int r, int g, int b, int a) noexcept
{
	return Sexy::Color(ClampByte(r), ClampByte(g), ClampByte(b), ClampByte(a));
}

inline Sexy::Color ScaleAlpha(const Sexy::Color& c, float factor) noexcept
{
	return MakeColor(c.mRed, c.mGreen, c.mBlue, static_cast<int>(static_cast<float>(c.mAlpha) * Clamp01(factor) + 0.5f));
}

inline Sexy::Color WithAlpha(const Sexy::Color& c, int a) noexcept
{
	return MakeColor(c.mRed, c.mGreen, c.mBlue, a);
}

inline Sexy::Color LerpColor(const Sexy::Color& a, const Sexy::Color& b, float t) noexcept
{
	const float k = Clamp01(t);
	const float ik = 1.0f - k;
	return MakeColor(
		static_cast<int>(static_cast<float>(a.mRed) * ik + static_cast<float>(b.mRed) * k + 0.5f),
		static_cast<int>(static_cast<float>(a.mGreen) * ik + static_cast<float>(b.mGreen) * k + 0.5f),
		static_cast<int>(static_cast<float>(a.mBlue) * ik + static_cast<float>(b.mBlue) * k + 0.5f),
		static_cast<int>(static_cast<float>(a.mAlpha) * ik + static_cast<float>(b.mAlpha) * k + 0.5f));
}

// Warm ivory lift gives highlights a sunlit botanical glow instead of cold sterile white.
inline Sexy::Color Brighten(const Sexy::Color& c, float amount) noexcept
{
	const Sexy::Color ivory(255, 252, 240, c.mAlpha);
	return LerpColor(c, ivory, amount);
}

inline Sexy::Color Deepen(const Sexy::Color& c, float amount) noexcept
{
	const Sexy::Color velvet(18, 22, 34, c.mAlpha);
	return LerpColor(c, velvet, amount);
}

inline Sexy::Color Desaturate(const Sexy::Color& c, float amount) noexcept
{
	const float lum = 0.299f * static_cast<float>(c.mRed)
		+ 0.587f * static_cast<float>(c.mGreen)
		+ 0.114f * static_cast<float>(c.mBlue);
	const Sexy::Color gray(ClampByte(RoundToInt(lum)), ClampByte(RoundToInt(lum)), ClampByte(RoundToInt(lum)), c.mAlpha);
	return LerpColor(c, gray, amount);
}

inline Sexy::Color StyleIconColor(const Sexy::Color& c, bool ready) noexcept
{
	if (ready)
		return c;
	return ScaleAlpha(Desaturate(c, 0.42f), 0.72f);
}

inline Sexy::Color StyleIconOutline(const Sexy::Color& c, bool ready) noexcept
{
	if (ready)
		return c;
	return ScaleAlpha(Desaturate(c, 0.36f), 0.78f);
}

// GLRenderer treats TriVertex::color == 0 as "use fallback color".
// Encode fully transparent black as 0x00010101 so alpha remains 0 and fallback is never substituted.
inline uint32_t PackTriColor(const Sexy::Color& c) noexcept
{
	const uint32_t r = static_cast<uint32_t>(ClampByte(c.mRed));
	const uint32_t g = static_cast<uint32_t>(ClampByte(c.mGreen));
	const uint32_t b = static_cast<uint32_t>(ClampByte(c.mBlue));
	const uint32_t a = static_cast<uint32_t>(ClampByte(c.mAlpha));
	const uint32_t argb = (a << 24) | (r << 16) | (g << 8) | b;
	return argb == 0u ? 0x00010101u : argb;
}

inline uint32_t PackTriColorZeroAlpha(const Sexy::Color& c) noexcept
{
	return PackTriColor(WithAlpha(c, 0));
}

inline Sexy::Image* GetActiveWhiteTex()
{
	return gActiveVfxHead != nullptr ? static_cast<Sexy::Image*>(gActiveVfxHead->EnsureWhiteImage()) : nullptr;
}

inline Sexy::Image* GetActiveGlowTex()
{
	return gActiveVfxHead != nullptr ? static_cast<Sexy::Image*>(gActiveVfxHead->EnsureGlowImage()) : nullptr;
}

inline bool RectIntersectsClip(const Sexy::Graphics* g, float x, float y, float w, float h) noexcept
{
	const float dx = x + g->mTransX;
	const float dy = y + g->mTransY;
	const float cx0 = static_cast<float>(g->mClipRect.mX);
	const float cy0 = static_cast<float>(g->mClipRect.mY);
	const float cx1 = cx0 + static_cast<float>(g->mClipRect.mWidth);
	const float cy1 = cy0 + static_cast<float>(g->mClipRect.mHeight);
	return (dx + w) > cx0 && dx < cx1 && (dy + h) > cy0 && dy < cy1;
}

inline bool RectFullyInsideClip(const Sexy::Graphics* g, float x, float y, float w, float h) noexcept
{
	const float dx = x + g->mTransX;
	const float dy = y + g->mTransY;
	const float cx0 = static_cast<float>(g->mClipRect.mX);
	const float cy0 = static_cast<float>(g->mClipRect.mY);
	const float cx1 = cx0 + static_cast<float>(g->mClipRect.mWidth);
	const float cy1 = cy0 + static_cast<float>(g->mClipRect.mHeight);
	return dx >= cx0 && dy >= cy0 && (dx + w) <= cx1 && (dy + h) <= cy1;
}

class TriBatcher
{
	static constexpr int kCapacity = 256;
	Sexy::Graphics* mG;
	Sexy::Image* mTex;
	Sexy::TriVertex mTris[kCapacity][3];
	int mCount = 0;

public:
	TriBatcher(Sexy::Graphics* g, Sexy::Image* tex) noexcept
		: mG(g), mTex(tex)
	{
	}

	~TriBatcher()
	{
		Flush();
	}

	TriBatcher(const TriBatcher&) = delete;
	TriBatcher& operator=(const TriBatcher&) = delete;

	void AddTri(
		float x0, float y0, uint32_t c0, float u0, float v0,
		float x1, float y1, uint32_t c1, float u1, float v1,
		float x2, float y2, uint32_t c2, float u2, float v2)
	{
		if (mTex == nullptr)
			return;
		if (mCount == kCapacity)
			Flush();
		Sexy::TriVertex* t = mTris[mCount++];
		t[0] = Sexy::TriVertex(x0, y0, u0, v0, c0);
		t[1] = Sexy::TriVertex(x1, y1, u1, v1, c1);
		t[2] = Sexy::TriVertex(x2, y2, u2, v2, c2);
	}

	void AddTriFlat(
		float x0, float y0, uint32_t c0,
		float x1, float y1, uint32_t c1,
		float x2, float y2, uint32_t c2)
	{
		AddTri(x0, y0, c0, 0.5f, 0.5f, x1, y1, c1, 0.5f, 0.5f, x2, y2, c2, 0.5f, 0.5f);
	}

	void AddQuad(
		float x0, float y0, uint32_t c0, float u0, float v0,
		float x1, float y1, uint32_t c1, float u1, float v1,
		float x2, float y2, uint32_t c2, float u2, float v2,
		float x3, float y3, uint32_t c3, float u3, float v3)
	{
		AddTri(x0, y0, c0, u0, v0, x1, y1, c1, u1, v1, x2, y2, c2, u2, v2);
		AddTri(x0, y0, c0, u0, v0, x2, y2, c2, u2, v2, x3, y3, c3, u3, v3);
	}

	void AddQuadFlat(
		float x0, float y0, uint32_t c0,
		float x1, float y1, uint32_t c1,
		float x2, float y2, uint32_t c2,
		float x3, float y3, uint32_t c3)
	{
		AddQuad(x0, y0, c0, 0.5f, 0.5f, x1, y1, c1, 0.5f, 0.5f, x2, y2, c2, 0.5f, 0.5f, x3, y3, c3, 0.5f, 0.5f);
	}

	void AddGlowSprite(float cx, float cy, float rx, float ry, uint32_t color)
	{
		AddQuad(
			cx - rx, cy - ry, color, 0.0f, 0.0f,
			cx + rx, cy - ry, color, 1.0f, 0.0f,
			cx + rx, cy + ry, color, 1.0f, 1.0f,
			cx - rx, cy + ry, color, 0.0f, 1.0f);
	}

	void Flush()
	{
		if (mCount > 0 && mTex != nullptr)
		{
			mG->DrawTrianglesTex(mTex, mTris, mCount);
			mCount = 0;
		}
	}
};

struct ContourPoint
{
	float x;
	float y;
	float nx;
	float ny;
};

int BuildRoundedRectContour(float x, float y, float w, float h, float radius, ContourPoint out[32]) noexcept
{
	const float maxR = std::min(w, h) * 0.5f;
	const float r = std::clamp(radius, 0.0f, maxR);
	if (r <= 0.25f)
	{
		// Slight corner normals give a crisp even AA fringe.
		constexpr float kDiag = 0.70710678f;
		out[0] = { x,     y,     -kDiag, -kDiag };
		out[1] = { x + w, y,      kDiag, -kDiag };
		out[2] = { x + w, y + h,  kDiag,  kDiag };
		out[3] = { x,     y + h, -kDiag,  kDiag };
		return 4;
	}

	const int segs = r >= 3.0f ? 6 : 4;
	const float cx[4] = { x + w - r, x + w - r, x + r,     x + r };
	const float cy[4] = { y + r,     y + h - r, y + h - r, y + r };
	const float a0[4] = { -kHalfPi,  0.0f,      kHalfPi,   kPi };

	int count = 0;
	for (int corner = 0; corner < 4; ++corner)
	{
		for (int s = 0; s <= segs; ++s)
		{
			const float ang = a0[corner] + (kHalfPi * static_cast<float>(s)) / static_cast<float>(segs);
			const float ca = std::cos(ang);
			const float sa = std::sin(ang);
			out[count++] = { cx[corner] + ca * r, cy[corner] + sa * r, ca, sa };
		}
	}
	return count;
}

int BuildTopArcBandContour(float x, float y, float w, float h, float radius, float bandH, ContourPoint out[32]) noexcept
{
	const float bh = std::min(h, bandH);
	if (w <= 0.5f || bh <= 0.5f)
		return 0;

	const float maxR = std::min(w * 0.5f, h * 0.5f);
	const float r = std::clamp(radius, 0.0f, maxR);
	if (r <= 0.25f)
	{
		constexpr float kDiag = 0.70710678f;
		out[0] = { x,     y,      -kDiag, -kDiag };
		out[1] = { x + w, y,       kDiag, -kDiag };
		out[2] = { x + w, y + bh,  kDiag,  kDiag };
		out[3] = { x,     y + bh, -kDiag,  kDiag };
		return 4;
	}

	const int segs = r >= 3.0f ? 6 : 4;
	// If the band cuts through the top rounded arcs, stop cleanly at the exact chord y = y + bh.
	const float maxAng = (bh < r) ? std::acos(std::clamp((r - bh) / r, -1.0f, 1.0f)) : kHalfPi;
	int count = 0;

	// Right top arc: from -pi/2 down to -pi/2 + maxAng.
	for (int s = 0; s <= segs; ++s)
	{
		const float ang = -kHalfPi + (maxAng * static_cast<float>(s)) / static_cast<float>(segs);
		const float ca = std::cos(ang);
		const float sa = std::sin(ang);
		out[count++] = { x + w - r + ca * r, y + r + sa * r, ca, sa };
	}
	if (bh > r + 0.2f)
	{
		out[count++] = { x + w, y + bh, 1.0f, 0.0f };
		out[count++] = { x,     y + bh, -1.0f, 0.0f };
	}
	// Left top arc: from -pi/2 - maxAng up to -pi/2.
	for (int s = 0; s <= segs; ++s)
	{
		const float ang = (-kHalfPi - maxAng) + (maxAng * static_cast<float>(s)) / static_cast<float>(segs);
		const float ca = std::cos(ang);
		const float sa = std::sin(ang);
		out[count++] = { x + r + ca * r, y + r + sa * r, ca, sa };
	}
	return count;
}

void EmitRoundedFillVertGrad(
	TriBatcher& batch,
	const ContourPoint* pts,
	int count,
	float topY,
	float height,
	const Sexy::Color& fillTop,
	const Sexy::Color& fillBottom,
	float featherPx)
{
	if (count < 3 || height <= 0.0f)
		return;

	float sumX = 0.0f;
	float sumY = 0.0f;
	for (int i = 0; i < count; ++i)
	{
		sumX += pts[i].x;
		sumY += pts[i].y;
	}
	const float inv = 1.0f / static_cast<float>(count);
	const float cx = sumX * inv;
	const float cy = sumY * inv;
	const uint32_t centerCol = PackTriColor(LerpColor(fillTop, fillBottom, (cy - topY) / height));

	for (int i = 0; i < count; ++i)
	{
		const int j = (i + 1) % count;
		const Sexy::Color ci = LerpColor(fillTop, fillBottom, (pts[i].y - topY) / height);
		const Sexy::Color cj = LerpColor(fillTop, fillBottom, (pts[j].y - topY) / height);
		const uint32_t pci = PackTriColor(ci);
		const uint32_t pcj = PackTriColor(cj);

		batch.AddTriFlat(cx, cy, centerCol, pts[i].x, pts[i].y, pci, pts[j].x, pts[j].y, pcj);

		if (featherPx > 0.0f)
		{
			const float ox0 = pts[i].x + pts[i].nx * featherPx;
			const float oy0 = pts[i].y + pts[i].ny * featherPx;
			const float ox1 = pts[j].x + pts[j].nx * featherPx;
			const float oy1 = pts[j].y + pts[j].ny * featherPx;
			batch.AddQuadFlat(
				pts[i].x, pts[i].y, pci,
				pts[j].x, pts[j].y, pcj,
				ox1, oy1, PackTriColorZeroAlpha(cj),
				ox0, oy0, PackTriColorZeroAlpha(ci));
		}
	}
}

void EmitContourStroke(
	TriBatcher& batch,
	const ContourPoint* pts,
	int count,
	float halfThickness,
	const Sexy::Color& color)
{
	if (count < 3 || color.mAlpha <= 0 || halfThickness <= 0.0f)
		return;

	const float feather = std::max(0.55f, halfThickness * 0.65f);
	const float innerOff = -halfThickness;
	const float outerOff = halfThickness;
	const uint32_t cCore = PackTriColor(color);
	const uint32_t cZero = PackTriColorZeroAlpha(color);

	for (int i = 0; i < count; ++i)
	{
		const int j = (i + 1) % count;
		const ContourPoint& a = pts[i];
		const ContourPoint& b = pts[j];

		const float axInFade = a.x + a.nx * (innerOff - feather);
		const float ayInFade = a.y + a.ny * (innerOff - feather);
		const float axIn = a.x + a.nx * innerOff;
		const float ayIn = a.y + a.ny * innerOff;
		const float axOut = a.x + a.nx * outerOff;
		const float ayOut = a.y + a.ny * outerOff;
		const float axOutFade = a.x + a.nx * (outerOff + feather);
		const float ayOutFade = a.y + a.ny * (outerOff + feather);

		const float bxInFade = b.x + b.nx * (innerOff - feather);
		const float byInFade = b.y + b.ny * (innerOff - feather);
		const float bxIn = b.x + b.nx * innerOff;
		const float byIn = b.y + b.ny * innerOff;
		const float bxOut = b.x + b.nx * outerOff;
		const float byOut = b.y + b.ny * outerOff;
		const float bxOutFade = b.x + b.nx * (outerOff + feather);
		const float byOutFade = b.y + b.ny * (outerOff + feather);

		batch.AddQuadFlat(axInFade, ayInFade, cZero, bxInFade, byInFade, cZero, bxIn, byIn, cCore, axIn, ayIn, cCore);
		batch.AddQuadFlat(axIn, ayIn, cCore, bxIn, byIn, cCore, bxOut, byOut, cCore, axOut, ayOut, cCore);
		batch.AddQuadFlat(axOut, ayOut, cCore, bxOut, byOut, cCore, bxOutFade, byOutFade, cZero, axOutFade, ayOutFade, cZero);
	}
}

void EmitSegmentAA(
	TriBatcher& batch,
	float x0, float y0, float x1, float y1,
	float halfWidth,
	const Sexy::Color& c0,
	const Sexy::Color& c1)
{
	const float dx = x1 - x0;
	const float dy = y1 - y0;
	const float len = std::sqrt(dx * dx + dy * dy);
	if (len <= 0.001f)
		return;

	const float nx = -dy / len;
	const float ny = dx / len;
	const float feather = 0.65f;

	const uint32_t p0 = PackTriColor(c0);
	const uint32_t p1 = PackTriColor(c1);
	const uint32_t z0 = PackTriColorZeroAlpha(c0);
	const uint32_t z1 = PackTriColorZeroAlpha(c1);

	const float iOff = halfWidth;
	const float oOff = halfWidth + feather;

	batch.AddQuadFlat(
		x0 - nx * oOff, y0 - ny * oOff, z0,
		x1 - nx * oOff, y1 - ny * oOff, z1,
		x1 - nx * iOff, y1 - ny * iOff, p1,
		x0 - nx * iOff, y0 - ny * iOff, p0);
	batch.AddQuadFlat(
		x0 - nx * iOff, y0 - ny * iOff, p0,
		x1 - nx * iOff, y1 - ny * iOff, p1,
		x1 + nx * iOff, y1 + ny * iOff, p1,
		x0 + nx * iOff, y0 + ny * iOff, p0);
	batch.AddQuadFlat(
		x0 + nx * iOff, y0 + ny * iOff, p0,
		x1 + nx * iOff, y1 + ny * iOff, p1,
		x1 + nx * oOff, y1 + ny * oOff, z1,
		x0 + nx * oOff, y0 + ny * oOff, z0);
}

void EmitDiamond(TriBatcher& batch, float cx, float cy, float rx, float ry, float angle, const Sexy::Color& color)
{
	const float ca = std::cos(angle);
	const float sa = std::sin(angle);
	auto rot = [cx, cy, ca, sa](float lx, float ly, float& ox, float& oy) noexcept {
		ox = cx + lx * ca - ly * sa;
		oy = cy + lx * sa + ly * ca;
	};

	float tx, ty, bx, by, lx, ly, rxp, ryp;
	rot(0.0f, -ry, tx, ty);
	rot(0.0f,  ry, bx, by);
	rot(-rx, 0.0f, lx, ly);
	rot( rx, 0.0f, rxp, ryp);

	const uint32_t cCenter = PackTriColor(Brighten(color, 0.55f));
	const uint32_t cLit = PackTriColor(Brighten(color, 0.25f));
	const uint32_t cMid = PackTriColor(color);
	const uint32_t cDeep = PackTriColor(Deepen(color, 0.14f));

	batch.AddTriFlat(cx, cy, cCenter, tx, ty, cLit, lx, ly, cLit);
	batch.AddTriFlat(cx, cy, cCenter, rxp, ryp, cMid, tx, ty, cLit);
	batch.AddTriFlat(cx, cy, cCenter, bx, by, cDeep, rxp, ryp, cMid);
	batch.AddTriFlat(cx, cy, cCenter, lx, ly, cLit, bx, by, cDeep);
}

void EmitTwinkleStar4(TriBatcher& batch, float cx, float cy, float outerR, float innerR, float angle, const Sexy::Color& color)
{
	const uint32_t cCenter = PackTriColor(Brighten(color, 0.72f));
	const uint32_t cTip = PackTriColor(Brighten(color, 0.30f));
	const uint32_t cVal = PackTriColor(color);

	float px[8];
	float py[8];
	for (int i = 0; i < 8; ++i)
	{
		const float r = (i % 2 == 0) ? outerR : innerR;
		const float a = angle + static_cast<float>(i) * (kPi * 0.25f);
		px[i] = cx + std::cos(a) * r;
		py[i] = cy + std::sin(a) * r;
	}
	for (int i = 0; i < 8; ++i)
	{
		const int j = (i + 1) & 7;
		batch.AddTriFlat(
			cx, cy, cCenter,
			px[i], py[i], (i % 2 == 0) ? cTip : cVal,
			px[j], py[j], (j % 2 == 0) ? cTip : cVal);
	}
}

void EmitPetal(TriBatcher& batch, float cx, float cy, float length, float width, float angle, const Sexy::Color& color)
{
	const float ca = std::cos(angle);
	const float sa = std::sin(angle);
	auto rot = [cx, cy, ca, sa](float lx, float ly, float& ox, float& oy) noexcept {
		ox = cx + lx * ca - ly * sa;
		oy = cy + lx * sa + ly * ca;
	};

	// Graceful tapered botanical petal silhouette (6 perimeter verts around center).
	float x[6];
	float y[6];
	rot(0.0f, -length * 0.58f, x[0], y[0]);               // base stem
	rot(width * 0.46f, -length * 0.14f, x[1], y[1]);      // right lower cheek
	rot(width * 0.50f,  length * 0.24f, x[2], y[2]);      // right upper curve
	rot(0.0f,  length * 0.62f, x[3], y[3]);               // delicate tip
	rot(-width * 0.50f,  length * 0.24f, x[4], y[4]);     // left upper curve
	rot(-width * 0.46f, -length * 0.14f, x[5], y[5]);     // left lower cheek

	const uint32_t cCore = PackTriColor(Brighten(color, 0.22f));
	const uint32_t cBase = PackTriColor(Deepen(color, 0.16f));
	const uint32_t cTip = PackTriColor(Brighten(color, 0.46f));
	const uint32_t cLeft = PackTriColor(Brighten(color, 0.18f));
	const uint32_t cRight = PackTriColor(color);
	const uint32_t pc[6] = { cBase, cRight, cTip, cTip, cLeft, cLeft };

	for (int i = 0; i < 6; ++i)
	{
		const int j = (i + 1) % 6;
		batch.AddTriFlat(cx, cy, cCore, x[i], y[i], pc[i], x[j], y[j], pc[j]);
	}
}

void EmitSnowflake(TriBatcher& batch, float cx, float cy, float radius, float angle, const Sexy::Color& color)
{
	const float halfW = std::max(0.45f, radius * 0.10f);
	const Sexy::Color tipCol = Brighten(color, 0.42f);
	const float barbStart = radius * 0.56f;
	const float barbLen = radius * 0.34f;

	for (int i = 0; i < 6; ++i)
	{
		const float a = angle + static_cast<float>(i) * (kTwoPi / 6.0f);
		const float dx = std::cos(a);
		const float dy = std::sin(a);
		const float ex = cx + dx * radius;
		const float ey = cy + dy * radius;
		EmitSegmentAA(batch, cx, cy, ex, ey, halfW, color, tipCol);

		// Symmetric crystal side barbs.
		const float bx = cx + dx * barbStart;
		const float by = cy + dy * barbStart;
		const float blA = a + 0.85f;
		const float brA = a - 0.85f;
		EmitSegmentAA(batch, bx, by, bx + std::cos(blA) * barbLen, by + std::sin(blA) * barbLen, halfW * 0.72f, color, ScaleAlpha(tipCol, 0.8f));
		EmitSegmentAA(batch, bx, by, bx + std::cos(brA) * barbLen, by + std::sin(brA) * barbLen, halfW * 0.72f, color, ScaleAlpha(tipCol, 0.8f));
	}
}

void EmitSparkStreak(
	TriBatcher& batch,
	float cx,
	float cy,
	float vx,
	float vy,
	float angleFallback,
	float length,
	float halfWidth,
	const Sexy::Color& color)
{
	const float speedSq = vx * vx + vy * vy;
	float dx = 0.0f;
	float dy = 0.0f;
	if (speedSq > 1e-4f)
	{
		const float invLen = 1.0f / std::sqrt(speedSq);
		dx = vx * invLen;
		dy = vy * invLen;
	}
	else
	{
		dx = std::cos(angleFallback);
		dy = std::sin(angleFallback);
	}
	const float nx = -dy;
	const float ny = dx;

	const float headX = cx + dx * (length * 0.42f);
	const float headY = cy + dy * (length * 0.42f);
	const float midX = cx - dx * (length * 0.06f);
	const float midY = cy - dy * (length * 0.06f);
	const float tailX = cx - dx * (length * 0.82f);
	const float tailY = cy - dy * (length * 0.82f);

	const float shLx = midX + nx * halfWidth;
	const float shLy = midY + ny * halfWidth;
	const float shRx = midX - nx * halfWidth;
	const float shRy = midY - ny * halfWidth;

	const uint32_t cHead = PackTriColor(Brighten(color, 0.62f));
	const uint32_t cCore = PackTriColor(Brighten(color, 0.30f));
	const uint32_t cSide = PackTriColor(color);
	const uint32_t cTail = PackTriColorZeroAlpha(color);

	batch.AddTriFlat(cx, cy, cCore, headX, headY, cHead, shLx, shLy, cSide);
	batch.AddTriFlat(cx, cy, cCore, shRx, shRy, cSide, headX, headY, cHead);
	batch.AddTriFlat(cx, cy, cCore, shLx, shLy, cSide, tailX, tailY, cTail);
	batch.AddTriFlat(cx, cy, cCore, tailX, tailY, cTail, shRx, shRy, cSide);
}

// Pure-Graphics scanline fallback for rounded rectangles (auto-clips via Graphics::FillRect).
void FillRoundedRectScanlines(
	Sexy::Graphics* g,
	int x,
	int y,
	int w,
	int h,
	int radius,
	const Sexy::Color& fillTop,
	const Sexy::Color& fillBottom)
{
	if (w <= 0 || h <= 0)
		return;
	const int r = std::clamp(radius, 0, std::min(w, h) / 2);
	const float invH = h > 1 ? 1.0f / static_cast<float>(h - 1) : 0.0f;
	for (int row = 0; row < h; ++row)
	{
		int inset = 0;
		if (r > 0)
		{
			if (row < r)
			{
				const float dy = static_cast<float>(r) - (static_cast<float>(row) + 0.5f);
				inset = r - static_cast<int>(std::ceil(std::sqrt(std::max(0.0f, static_cast<float>(r * r) - dy * dy))));
			}
			else if (row >= h - r)
			{
				const float dy = (static_cast<float>(row) + 0.5f) - static_cast<float>(h - r);
				inset = r - static_cast<int>(std::ceil(std::sqrt(std::max(0.0f, static_cast<float>(r * r) - dy * dy))));
			}
		}
		inset = std::clamp(inset, 0, (w - 1) / 2);
		g->SetColor(LerpColor(fillTop, fillBottom, static_cast<float>(row) * invH));
		g->FillRect(x + inset, y + row, w - inset * 2, 1);
	}
}

void DrawRoundedBorderScanlines(
	Sexy::Graphics* g,
	int x,
	int y,
	int w,
	int h,
	int radius,
	const Sexy::Color& borderColor)
{
	if (w <= 1 || h <= 1 || borderColor.mAlpha <= 0)
		return;
	const int r = std::clamp(radius, 0, std::min(w, h) / 2);
	g->SetColor(borderColor);
	g->FillRect(x + r, y, w - r * 2, 1);
	g->FillRect(x + r, y + h - 1, w - r * 2, 1);
	g->FillRect(x, y + r, 1, h - r * 2);
	g->FillRect(x + w - 1, y + r, 1, h - r * 2);
	for (int row = 0; row < r; ++row)
	{
		const float dy = static_cast<float>(r) - (static_cast<float>(row) + 0.5f);
		const int inset = std::clamp(
			r - static_cast<int>(std::ceil(std::sqrt(std::max(0.0f, static_cast<float>(r * r) - dy * dy)))),
			0, (w - 1) / 2);
		g->FillRect(x + inset, y + row, 1, 1);
		g->FillRect(x + w - 1 - inset, y + row, 1, 1);
		g->FillRect(x + inset, y + h - 1 - row, 1, 1);
		g->FillRect(x + w - 1 - inset, y + h - 1 - row, 1, 1);
	}
}

// Emits a single horizontal elliptical arc ribbon pass (feather -> core -> feather).
void EmitEllipseRibbon(
	TriBatcher& batch,
	float cx,
	float cy,
	float rx,
	float ry,
	float rotationPhase,
	float halfThickness,
	float feather,
	const Sexy::Color& color,
	float shimmerStrength)
{
	constexpr int kSegs = 32;
	const float rxBase = std::max(1.0f, rx);
	const float ryBase = std::max(1.0f, ry);

	for (int i = 0; i < kSegs; ++i)
	{
		const float t0 = (static_cast<float>(i) * kTwoPi) / static_cast<float>(kSegs);
		const float t1 = (static_cast<float>(i + 1) * kTwoPi) / static_cast<float>(kSegs);

		const float c0 = std::cos(t0), s0 = std::sin(t0);
		const float c1 = std::cos(t1), s1 = std::sin(t1);

		const float x0 = cx + c0 * rxBase, y0 = cy + s0 * ryBase;
		const float x1 = cx + c1 * rxBase, y1 = cy + s1 * ryBase;

		// Outward unit normal for ellipse (x/rx^2, y/ry^2).
		float n0x = c0 / rxBase, n0y = s0 / ryBase;
		const float n0l = std::sqrt(n0x * n0x + n0y * n0y);
		if (n0l > 1e-5f) { n0x /= n0l; n0y /= n0l; }

		float n1x = c1 / rxBase, n1y = s1 / ryBase;
		const float n1l = std::sqrt(n1x * n1x + n1y * n1y);
		if (n1l > 1e-5f) { n1x /= n1l; n1y /= n1l; }

		const float sh0 = 1.0f - shimmerStrength + shimmerStrength * (0.5f + 0.5f * std::cos(2.0f * (t0 - rotationPhase)));
		const float sh1 = 1.0f - shimmerStrength + shimmerStrength * (0.5f + 0.5f * std::cos(2.0f * (t1 - rotationPhase)));
		const Sexy::Color col0 = ScaleAlpha(color, sh0);
		const Sexy::Color col1 = ScaleAlpha(color, sh1);
		const uint32_t pc0 = PackTriColor(col0);
		const uint32_t pc1 = PackTriColor(col1);
		const uint32_t pz0 = PackTriColorZeroAlpha(col0);
		const uint32_t pz1 = PackTriColorZeroAlpha(col1);

		const float inner = -halfThickness;
		const float outer = halfThickness;
		const float innerF = inner - feather;
		const float outerF = outer + feather;

		batch.AddQuadFlat(
			x0 + n0x * innerF, y0 + n0y * innerF, pz0,
			x1 + n1x * innerF, y1 + n1y * innerF, pz1,
			x1 + n1x * inner,  y1 + n1y * inner,  pc1,
			x0 + n0x * inner,  y0 + n0y * inner,  pc0);
		batch.AddQuadFlat(
			x0 + n0x * inner, y0 + n0y * inner, pc0,
			x1 + n1x * inner, y1 + n1y * inner, pc1,
			x1 + n1x * outer, y1 + n1y * outer, pc1,
			x0 + n0x * outer, y0 + n0y * outer, pc0);
		batch.AddQuadFlat(
			x0 + n0x * outer,  y0 + n0y * outer,  pc0,
			x1 + n1x * outer,  y1 + n1y * outer,  pc1,
			x1 + n1x * outerF, y1 + n1y * outerF, pz1,
			x0 + n0x * outerF, y0 + n0y * outerF, pz0);
	}
}

void EmitLightCurtain(
	TriBatcher& batch,
	float cx,
	float bottomY,
	float baseWidth,
	float topWidth,
	float height,
	const Sexy::Color& color,
	float alphaScale)
{
	// 4 vertical gradient bands flare gently near the base and fade silkily into the sky.
	constexpr int kBands = 4;
	static constexpr float kYFrac[kBands + 1] = { 0.0f, 0.14f, 0.45f, 0.78f, 1.0f };
	static constexpr float kAlphaCurve[kBands + 1] = { 0.12f, 1.00f, 0.68f, 0.24f, 0.0f };

	for (int b = 0; b < kBands; ++b)
	{
		const float f0 = kYFrac[b];
		const float f1 = kYFrac[b + 1];
		const float y0 = bottomY - height * f0;
		const float y1 = bottomY - height * f1;
		const float hw0 = (baseWidth + (topWidth - baseWidth) * f0) * 0.5f;
		const float hw1 = (baseWidth + (topWidth - baseWidth) * f1) * 0.5f;

		const Sexy::Color c0 = ScaleAlpha(color, alphaScale * kAlphaCurve[b]);
		const Sexy::Color c1 = ScaleAlpha(color, alphaScale * kAlphaCurve[b + 1]);
		const uint32_t m0 = PackTriColor(c0);
		const uint32_t m1 = PackTriColor(c1);
		const uint32_t e0 = PackTriColorZeroAlpha(c0);
		const uint32_t e1 = PackTriColorZeroAlpha(c1);

		// Left half: edge(0) -> center(m)
		batch.AddQuadFlat(cx - hw0, y0, e0, cx, y0, m0, cx, y1, m1, cx - hw1, y1, e1);
		// Right half: center(m) -> edge(0)
		batch.AddQuadFlat(cx, y0, m0, cx + hw0, y0, e0, cx + hw1, y1, e1, cx, y1, m1);
	}
}

void EmitDiagonalSweepBand(
	TriBatcher& batch,
	float xLeftTop,
	float xLeftBottom,
	float width,
	float topY,
	float bottomY,
	const Sexy::Color& coreColor)
{
	const float hw = width * 0.5f;
	const uint32_t cZero = PackTriColorZeroAlpha(coreColor);
	const uint32_t cEdge = PackTriColor(ScaleAlpha(coreColor, 0.42f));
	const uint32_t cCore = PackTriColor(coreColor);

	const float lt = xLeftTop;
	const float lb = xLeftBottom;

	batch.AddQuadFlat(lt - hw, topY, cZero, lt - hw * 0.25f, topY, cEdge, lb - hw * 0.25f, bottomY, cEdge, lb - hw, bottomY, cZero);
	batch.AddQuadFlat(lt - hw * 0.25f, topY, cEdge, lt, topY, cCore, lb, bottomY, cCore, lb - hw * 0.25f, bottomY, cEdge);
	batch.AddQuadFlat(lt, topY, cCore, lt + hw * 0.25f, topY, cEdge, lb + hw * 0.25f, bottomY, cEdge, lb, bottomY, cCore);
	batch.AddQuadFlat(lt + hw * 0.25f, topY, cEdge, lt + hw, topY, cZero, lb + hw, bottomY, cZero, lb + hw * 0.25f, bottomY, cEdge);
}

void EmitDiscFan(
	TriBatcher& batch,
	float cx,
	float cy,
	float rx,
	float ry,
	int segs,
	const Sexy::Color& centerCol,
	const Sexy::Color& edgeCol,
	float featherPx)
{
	if (segs < 6 || rx <= 0.1f || ry <= 0.1f)
		return;
	const uint32_t pcCenter = PackTriColor(centerCol);
	const uint32_t pcEdge = PackTriColor(edgeCol);
	const uint32_t pcZero = PackTriColorZeroAlpha(edgeCol);

	for (int i = 0; i < segs; ++i)
	{
		const float a0 = (static_cast<float>(i) * kTwoPi) / static_cast<float>(segs);
		const float a1 = (static_cast<float>(i + 1) * kTwoPi) / static_cast<float>(segs);
		const float ca0 = std::cos(a0), sa0 = std::sin(a0);
		const float ca1 = std::cos(a1), sa1 = std::sin(a1);
		const float x0 = cx + ca0 * rx, y0 = cy + sa0 * ry;
		const float x1 = cx + ca1 * rx, y1 = cy + sa1 * ry;

		batch.AddTriFlat(cx, cy, pcCenter, x0, y0, pcEdge, x1, y1, pcEdge);

		if (featherPx > 0.0f)
		{
			const float ox0 = cx + ca0 * (rx + featherPx);
			const float oy0 = cy + sa0 * (ry + featherPx);
			const float ox1 = cx + ca1 * (rx + featherPx);
			const float oy1 = cy + sa1 * (ry + featherPx);
			batch.AddQuadFlat(x0, y0, pcEdge, x1, y1, pcEdge, ox1, oy1, pcZero, ox0, oy0, pcZero);
		}
	}
}

void EmitDiscRing(
	TriBatcher& batch,
	float cx,
	float cy,
	float innerR,
	float outerR,
	int segs,
	const Sexy::Color& color,
	float featherPx)
{
	if (segs < 6 || outerR <= innerR)
		return;
	const uint32_t pc = PackTriColor(color);
	const uint32_t pz = PackTriColorZeroAlpha(color);

	for (int i = 0; i < segs; ++i)
	{
		const float a0 = (static_cast<float>(i) * kTwoPi) / static_cast<float>(segs);
		const float a1 = (static_cast<float>(i + 1) * kTwoPi) / static_cast<float>(segs);
		const float ca0 = std::cos(a0), sa0 = std::sin(a0);
		const float ca1 = std::cos(a1), sa1 = std::sin(a1);

		const float ix0 = cx + ca0 * innerR, iy0 = cy + sa0 * innerR;
		const float ix1 = cx + ca1 * innerR, iy1 = cy + sa1 * innerR;
		const float ox0 = cx + ca0 * outerR, oy0 = cy + sa0 * outerR;
		const float ox1 = cx + ca1 * outerR, oy1 = cy + sa1 * outerR;

		batch.AddQuadFlat(ix0, iy0, pc, ox0, oy0, pc, ox1, oy1, pc, ix1, iy1, pc);
		if (featherPx > 0.0f)
		{
			const float oxf0 = cx + ca0 * (outerR + featherPx), oyf0 = cy + sa0 * (outerR + featherPx);
			const float oxf1 = cx + ca1 * (outerR + featherPx), oyf1 = cy + sa1 * (outerR + featherPx);
			batch.AddQuadFlat(ox0, oy0, pc, oxf0, oyf0, pz, oxf1, oyf1, pz, ox1, oy1, pc);
		}
	}
}

void EmitPlusShape(
	TriBatcher& batch,
	float cx,
	float cy,
	float halfLen,
	float halfT,
	float bevel,
	const Sexy::Color& topCol,
	const Sexy::Color& botCol,
	float featherPx)
{
	const float b = std::clamp(bevel, 0.0f, std::min(halfT * 0.45f, halfLen - halfT - 0.1f));
	// 20-vertex unified star-shaped beveled cross (zero overlap at center for any alpha).
	constexpr int kVerts = 20;
	const float vx[kVerts] = {
		cx + halfLen,     cx + halfLen,     cx + halfLen - b, cx + halfT,     cx + halfT,
		cx + halfT - b,   cx - halfT + b,   cx - halfT,       cx - halfT,     cx - halfLen + b,
		cx - halfLen,     cx - halfLen,     cx - halfLen + b, cx - halfT,     cx - halfT,
		cx - halfT + b,   cx + halfT - b,   cx + halfT,       cx + halfT,     cx + halfLen - b
	};
	const float vy[kVerts] = {
		cy - halfT + b,   cy + halfT - b,   cy + halfT,       cy + halfT,     cy + halfLen - b,
		cy + halfLen,     cy + halfLen,     cy + halfLen - b, cy + halfT,     cy + halfT,
		cy + halfT - b,   cy - halfT + b,   cy - halfT,       cy - halfT,     cy - halfLen + b,
		cy - halfLen,     cy - halfLen,     cy - halfLen + b, cy - halfT,     cy - halfT
	};
	constexpr float kD = 0.70710678f;
	static constexpr float nx[kVerts] = {
		 0.92f,  0.92f,  0.38f,  kD,    0.92f,
		 0.38f, -0.38f, -0.92f, -kD,   -0.38f,
		-0.92f, -0.92f, -0.38f, -kD,   -0.92f,
		-0.38f,  0.38f,  0.92f,  kD,    0.38f
	};
	static constexpr float ny[kVerts] = {
		-0.38f,  0.38f,  0.92f,  kD,    0.38f,
		 0.92f,  0.92f,  0.38f,  kD,    0.92f,
		 0.38f, -0.38f, -0.92f, -kD,   -0.38f,
		-0.92f, -0.92f, -0.38f, -kD,   -0.92f
	};

	const float invSpan = halfLen > 0.001f ? 1.0f / (halfLen * 2.0f) : 0.0f;
	const uint32_t cCenter = PackTriColor(LerpColor(topCol, botCol, 0.5f));
	for (int i = 0; i < kVerts; ++i)
	{
		const int j = (i + 1) % kVerts;
		const Sexy::Color ci = LerpColor(topCol, botCol, (vy[i] - (cy - halfLen)) * invSpan);
		const Sexy::Color cj = LerpColor(topCol, botCol, (vy[j] - (cy - halfLen)) * invSpan);
		const uint32_t pci = PackTriColor(ci);
		const uint32_t pcj = PackTriColor(cj);
		batch.AddTriFlat(cx, cy, cCenter, vx[i], vy[i], pci, vx[j], vy[j], pcj);
		if (featherPx > 0.0f)
		{
			batch.AddQuadFlat(
				vx[i], vy[i], pci,
				vx[j], vy[j], pcj,
				vx[j] + nx[j] * featherPx, vy[j] + ny[j] * featherPx, PackTriColorZeroAlpha(cj),
				vx[i] + nx[i] * featherPx, vy[i] + ny[i] * featherPx, PackTriColorZeroAlpha(ci));
		}
	}
}

void EmitBoltPolygon(
	TriBatcher& batch,
	float cx,
	float cy,
	float scale,
	const Sexy::Color& topCol,
	const Sexy::Color& midCol,
	const Sexy::Color& botCol,
	bool applySheen = true)
{
	// Non-overlapping 3-piece split across the horizontal waist [-0.10, +0.06].
	const float p0x = cx + 0.28f * scale,  p0y = cy - 0.94f * scale;
	const float p1x = cx - 0.54f * scale,  p1y = cy + 0.06f * scale;
	const float p2x = cx - 0.04f * scale,  p2y = cy + 0.06f * scale;
	const float p3x = cx - 0.30f * scale,  p3y = cy + 0.94f * scale;
	const float p4x = cx + 0.56f * scale,  p4y = cy - 0.10f * scale;
	const float p5x = cx + 0.08f * scale,  p5y = cy - 0.10f * scale;
	const float q1x = cx - 0.409f * scale, q1y = cy - 0.10f * scale;
	const float q4x = cx + 0.428f * scale, q4y = cy + 0.06f * scale;

	const uint32_t cTop = PackTriColor(topCol);
	const uint32_t cMidLit = PackTriColor(applySheen ? Brighten(midCol, 0.22f) : midCol);
	const uint32_t cMid = PackTriColor(midCol);
	const uint32_t cBot = PackTriColor(botCol);

	// Upper blade
	batch.AddTriFlat(p0x, p0y, cTop, p5x, p5y, cMid, q1x, q1y, cMidLit);
	// Center horizontal waist trapezoid
	batch.AddQuadFlat(q1x, q1y, cMidLit, p4x, p4y, cMid, q4x, q4y, cMid, p1x, p1y, cMidLit);
	// Lower blade
	batch.AddTriFlat(p2x, p2y, cMidLit, q4x, q4y, cMid, p3x, p3y, cBot);
}

void EmitArrowShape(
	TriBatcher& batch,
	float x1,
	float y,
	float x2,
	float neckX,
	float notchX,
	float shaftTailHalf,
	float shaftNeckHalf,
	float headHalfH,
	const Sexy::Color& tailCol,
	const Sexy::Color& topCol,
	const Sexy::Color& botCol,
	const Sexy::Color& tipCol,
	float featherPx,
	bool applyBevelTint = true)
{
	const Sexy::Color wingTopCol = applyBevelTint ? Brighten(topCol, 0.14f) : topCol;
	const Sexy::Color wingBotCol = applyBevelTint ? Deepen(botCol, 0.10f) : botCol;
	const uint32_t cTailTop = PackTriColor(LerpColor(tailCol, topCol, 0.35f));
	const uint32_t cTailBot = PackTriColor(LerpColor(tailCol, botCol, 0.35f));
	const uint32_t cNeckTop = PackTriColor(topCol);
	const uint32_t cNeckBot = PackTriColor(botCol);
	const uint32_t cWingTop = PackTriColor(wingTopCol);
	const uint32_t cWingBot = PackTriColor(wingBotCol);
	const uint32_t cTip = PackTriColor(tipCol);

	// 1. Tapering shaft (x1 -> notchX)
	batch.AddQuadFlat(
		x1, y - shaftTailHalf, cTailTop,
		notchX, y - shaftNeckHalf, cNeckTop,
		notchX, y + shaftNeckHalf, cNeckBot,
		x1, y + shaftTailHalf, cTailBot);

	// 2. Non-overlapping swept arrowhead (upper wing, center nose, lower wing)
	batch.AddTriFlat(notchX, y - shaftNeckHalf, cNeckTop, neckX, y - headHalfH, cWingTop, x2, y, cTip);
	batch.AddTriFlat(notchX, y - shaftNeckHalf, cNeckTop, x2, y, cTip, notchX, y + shaftNeckHalf, cNeckBot);
	batch.AddTriFlat(notchX, y + shaftNeckHalf, cNeckBot, x2, y, cTip, neckX, y + headHalfH, cWingBot);

	if (featherPx > 0.0f)
	{
		// Subtle anti-aliased edge fringe along all 7 outer edges.
		const float vx[7] = { x1, notchX, neckX, x2, neckX, notchX, x1 };
		const float vy[7] = {
			y - shaftTailHalf, y - shaftNeckHalf, y - headHalfH, y,
			y + headHalfH, y + shaftNeckHalf, y + shaftTailHalf
		};
		const uint32_t pc[7] = { cTailTop, cNeckTop, cWingTop, cTip, cWingBot, cNeckBot, cTailBot };
		const uint32_t pz[7] = {
			PackTriColorZeroAlpha(LerpColor(tailCol, topCol, 0.35f)),
			PackTriColorZeroAlpha(topCol),
			PackTriColorZeroAlpha(wingTopCol),
			PackTriColorZeroAlpha(tipCol),
			PackTriColorZeroAlpha(wingBotCol),
			PackTriColorZeroAlpha(botCol),
			PackTriColorZeroAlpha(LerpColor(tailCol, botCol, 0.35f))
		};
		for (int i = 0; i < 7; ++i)
		{
			const int j = (i + 1) % 7;
			const float dx = vx[j] - vx[i];
			const float dy = vy[j] - vy[i];
			const float len = std::sqrt(dx * dx + dy * dy);
			if (len <= 0.001f)
				continue;
			// CW polygon in screen coords (y down): outward normal is (dy, -dx) / len.
			const float onx = dy / len;
			const float ony = -dx / len;
			batch.AddQuadFlat(
				vx[i], vy[i], pc[i],
				vx[j], vy[j], pc[j],
				vx[j] + onx * featherPx, vy[j] + ony * featherPx, pz[j],
				vx[i] + onx * featherPx, vy[i] + ony * featherPx, pz[i]);
		}
	}
}

} // namespace

// ---------------------------------------------------------------------------
// Procedural UI Primitives
// ---------------------------------------------------------------------------

void DrawSoftShadow(
	Sexy::Graphics* g,
	int theX,
	int theY,
	int theW,
	int theH,
	int theRadius,
	int theAlpha)
{
	if (g == nullptr || theW <= 0 || theH <= 0 || theAlpha <= 0)
		return;
	if (!RectIntersectsClip(g, static_cast<float>(theX - 2), static_cast<float>(theY - 1),
			static_cast<float>(theW + 8), static_cast<float>(theH + 8)))
		return;

	Sexy::GraphicsStateGuard aGuard(*g);
	g->SetDrawMode(Sexy::Graphics::DRAWMODE_NORMAL);
	g->SetColorizeImages(false);
	g->SetLinearBlend(true);

	const int outerAlpha = ClampByte(static_cast<int>(static_cast<float>(theAlpha) * 0.42f + 0.5f));
	const int innerAlpha = ClampByte(static_cast<int>(static_cast<float>(theAlpha) * 0.68f + 0.5f));
	const Sexy::Color shadowOuter(8, 12, 20, outerAlpha);
	const Sexy::Color shadowInner(6, 10, 18, innerAlpha);

	Sexy::Image* white = GetActiveWhiteTex();
	if (white != nullptr && RectFullyInsideClip(g, static_cast<float>(theX - 2), static_cast<float>(theY - 1),
			static_cast<float>(theW + 8), static_cast<float>(theH + 8)))
	{
		TriBatcher batch(g, white);
		ContourPoint pts[32];

		// Step 1: broad soft ambient feather (+1, +2)
		const int outerCount = BuildRoundedRectContour(
			static_cast<float>(theX),
			static_cast<float>(theY + 1),
			static_cast<float>(theW + 2),
			static_cast<float>(theH + 3),
			static_cast<float>(theRadius + 2),
			pts);
		EmitRoundedFillVertGrad(batch, pts, outerCount, static_cast<float>(theY + 1),
			static_cast<float>(theH + 3), shadowOuter, shadowOuter, 2.2f);

		// Step 2: tighter grounded shadow (+1, +2)
		const int innerCount = BuildRoundedRectContour(
			static_cast<float>(theX + 1),
			static_cast<float>(theY + 2),
			static_cast<float>(theW),
			static_cast<float>(theH),
			static_cast<float>(theRadius),
			pts);
		EmitRoundedFillVertGrad(batch, pts, innerCount, static_cast<float>(theY + 2),
			static_cast<float>(theH), shadowInner, shadowInner, 1.3f);
		return;
	}

	FillRoundedRectScanlines(g, theX, theY + 1, theW + 2, theH + 3, theRadius + 2, shadowOuter, shadowOuter);
	FillRoundedRectScanlines(g, theX + 1, theY + 2, theW, theH, theRadius, shadowInner, shadowInner);
}

void DrawRoundedPanel(
	Sexy::Graphics* g,
	int theX,
	int theY,
	int theW,
	int theH,
	int theRadius,
	const Sexy::Color& theFillTop,
	const Sexy::Color& theFillBottom,
	const Sexy::Color& theBorderColor,
	const Sexy::Color& theInnerHighlight)
{
	if (g == nullptr || theW <= 0 || theH <= 0)
		return;
	if (!RectIntersectsClip(g, static_cast<float>(theX - 2), static_cast<float>(theY - 2),
			static_cast<float>(theW + 4), static_cast<float>(theH + 4)))
		return;

	Sexy::GraphicsStateGuard aGuard(*g);
	g->SetDrawMode(Sexy::Graphics::DRAWMODE_NORMAL);
	g->SetColorizeImages(false);
	g->SetLinearBlend(true);

	const float x = static_cast<float>(theX);
	const float y = static_cast<float>(theY);
	const float w = static_cast<float>(theW);
	const float h = static_cast<float>(theH);
	const float r = std::clamp(static_cast<float>(theRadius), 0.0f, std::min(w, h) * 0.5f);

	Sexy::Image* white = GetActiveWhiteTex();
	if (white != nullptr && RectFullyInsideClip(g, x - 2.0f, y - 2.0f, w + 4.0f, h + 4.0f))
	{
		TriBatcher batch(g, white);
		ContourPoint pts[32];
		const int count = BuildRoundedRectContour(x, y, w, h, r, pts);

		// Base rich two-stop glass gradient with smooth AA outer edge.
		EmitRoundedFillVertGrad(batch, pts, count, y, h, theFillTop, theFillBottom, 0.8f);

		// Subtle frosted upper glass reflection band (exact top-arc contour, zero corner spill).
		if (theInnerHighlight.mAlpha > 0 && h >= 8.0f && w >= 8.0f)
		{
			ContourPoint glassPts[32];
			const float gx = x + 1.0f;
			const float gy = y + 1.0f;
			const float gw = w - 2.0f;
			const float gh = std::min(h * 0.44f, 18.0f);
			const int glassCount = BuildTopArcBandContour(gx, gy, gw, h - 2.0f, std::max(0.0f, r - 1.0f), gh, glassPts);
			const Sexy::Color sheenTop = ScaleAlpha(theInnerHighlight, 0.72f);
			const Sexy::Color sheenBot = WithAlpha(theInnerHighlight, 0);
			EmitRoundedFillVertGrad(batch, glassPts, glassCount, gy, gh, sheenTop, sheenBot, 0.25f);

			// Delicate 1px inner top specular hairline hugging the top contour.
			const float hlLeft = x + std::max(1.5f, r * 0.65f);
			const float hlRight = x + w - std::max(1.5f, r * 0.65f);
			if (hlRight > hlLeft + 1.0f)
			{
				const uint32_t cEdge = PackTriColorZeroAlpha(theInnerHighlight);
				const uint32_t cMid = PackTriColor(theInnerHighlight);
				const float hlMid = (hlLeft + hlRight) * 0.5f;
				batch.AddQuadFlat(hlLeft, y + 1.0f, cEdge, hlMid, y + 1.0f, cMid, hlMid, y + 2.0f, cMid, hlLeft, y + 2.0f, cEdge);
				batch.AddQuadFlat(hlMid, y + 1.0f, cMid, hlRight, y + 1.0f, cEdge, hlRight, y + 2.0f, cEdge, hlMid, y + 2.0f, cMid);
			}
		}

		// Subtle recessed bottom inner shade for porcelain depth.
		if (h >= 10.0f && w >= 8.0f)
		{
			const float shLeft = x + std::max(1.5f, r * 0.65f);
			const float shRight = x + w - std::max(1.5f, r * 0.65f);
			if (shRight > shLeft + 1.0f)
			{
				const Sexy::Color darkRim(6, 10, 16, 48);
				const uint32_t cEdge = PackTriColorZeroAlpha(darkRim);
				const uint32_t cMid = PackTriColor(darkRim);
				const float shMid = (shLeft + shRight) * 0.5f;
				batch.AddQuadFlat(shLeft, y + h - 2.0f, cEdge, shMid, y + h - 2.0f, cMid, shMid, y + h - 1.0f, cMid, shLeft, y + h - 1.0f, cEdge);
				batch.AddQuadFlat(shMid, y + h - 2.0f, cMid, shRight, y + h - 2.0f, cEdge, shRight, y + h - 1.0f, cEdge, shMid, y + h - 1.0f, cMid);
			}
		}

		// Crisp refined outer border rim.
		EmitContourStroke(batch, pts, count, 0.52f, theBorderColor);
		return;
	}

	FillRoundedRectScanlines(g, theX, theY, theW, theH, theRadius, theFillTop, theFillBottom);
	if (theInnerHighlight.mAlpha > 0 && theW > 4 && theH > 4)
	{
		const int inset = std::max(2, theRadius);
		if (theW > inset * 2)
		{
			g->SetColor(theInnerHighlight);
			g->FillRect(theX + inset, theY + 1, theW - inset * 2, 1);
		}
	}
	DrawRoundedBorderScanlines(g, theX, theY, theW, theH, theRadius, theBorderColor);
}

void DrawGlossyBar(
	Sexy::Graphics* g,
	int theX,
	int theY,
	int theW,
	int theH,
	float theRatio,
	const Sexy::Color& theTrackColor,
	const Sexy::Color& theFillBright,
	const Sexy::Color& theFillDeep,
	float theShimmerPhase)
{
	if (g == nullptr || theW <= 0 || theH <= 0)
		return;
	if (!RectIntersectsClip(g, static_cast<float>(theX - 4), static_cast<float>(theY - 4),
			static_cast<float>(theW + 8), static_cast<float>(theH + 8)))
		return;

	const float ratio = Clamp01(theRatio);
	Sexy::GraphicsStateGuard aGuard(*g);
	g->SetDrawMode(Sexy::Graphics::DRAWMODE_NORMAL);
	g->SetColorizeImages(false);
	g->SetLinearBlend(true);

	const float x = static_cast<float>(theX);
	const float y = static_cast<float>(theY);
	const float w = static_cast<float>(theW);
	const float h = static_cast<float>(theH);
	const float r = std::min(h * 0.5f, 7.0f);

	Sexy::Image* white = GetActiveWhiteTex();
	Sexy::Image* glow = GetActiveGlowTex();

	if (white != nullptr && RectFullyInsideClip(g, x - 3.0f, y - 3.0f, w + 6.0f, h + 6.0f))
	{
		{
			TriBatcher batch(g, white);
			ContourPoint trackPts[32];
			const int trackCount = BuildRoundedRectContour(x, y, w, h, r, trackPts);

			// Recessed capsule track: darker top groove -> slightly lighter bottom lip.
			const Sexy::Color trackTop = Deepen(theTrackColor, 0.42f);
			const Sexy::Color trackBot = Brighten(theTrackColor, 0.06f);
			EmitRoundedFillVertGrad(batch, trackPts, trackCount, y, h, trackTop, trackBot, 0.65f);

			if (ratio > 0.002f)
			{
				const float pad = (h >= 6.0f && w >= 6.0f) ? 1.0f : 0.0f;
				const float innerW = std::max(0.0f, w - pad * 2.0f);
				const float innerH = std::max(1.0f, h - pad * 2.0f);
				const float fillX = x + pad;
				const float fillY = y + pad;
				const float minCap = std::min(innerW, std::max(2.0f, innerH));
				const float fillW = std::clamp(innerW * ratio, ratio > 0.02f ? minCap : innerW * ratio, innerW);
				const float fillR = std::min(innerH * 0.5f, fillW * 0.5f);

				if (fillW > 0.5f)
				{
					ContourPoint fillPts[32];
					const int fillCount = BuildRoundedRectContour(fillX, fillY, fillW, innerH, fillR, fillPts);
					EmitRoundedFillVertGrad(batch, fillPts, fillCount, fillY, innerH, theFillBright, theFillDeep, 0.4f);

					// Top specular enamel sheen covering the upper ~44% (zero corner spill).
					const float sheenH = std::max(1.0f, innerH * 0.44f);
					const float sheenW = std::max(0.0f, fillW - 1.0f);
					if (sheenW > 1.2f)
					{
						ContourPoint sheenPts[32];
						const int sheenCount = BuildTopArcBandContour(
							fillX + 0.5f,
							fillY + 0.4f,
							sheenW,
							std::max(1.0f, innerH - 0.8f),
							fillR,
							sheenH,
							sheenPts);
						const Sexy::Color sheenTop(255, 253, 244, 118);
						const Sexy::Color sheenBot(255, 253, 244, 8);
						EmitRoundedFillVertGrad(batch, sheenPts, sheenCount, fillY + 0.4f, sheenH, sheenTop, sheenBot, 0.2f);
					}

					// Sweeping additive white-gold shimmer glint clipped neatly inside the fill span.
					if (theShimmerPhase >= 0.0f && theShimmerPhase <= 1.0f && fillW > 4.0f)
					{
						const float leftBound = fillX + fillR * 0.35f;
						const float rightBound = fillX + fillW - fillR * 0.35f;
						if (leftBound < rightBound)
						{
							batch.Flush();
							g->SetDrawMode(Sexy::Graphics::DRAWMODE_ADDITIVE);
							const float slant = innerH * 0.65f;
							const float bandW = std::clamp(innerW * 0.28f, 10.0f, 34.0f);
							const float center = fillX - bandW + (innerW + bandW * 2.0f) * theShimmerPhase;

							constexpr int kSlices = 6;
							for (int s = 0; s < kSlices; ++s)
							{
								const float sx0 = fillX + (fillW * static_cast<float>(s)) / static_cast<float>(kSlices);
								const float sx1 = fillX + (fillW * static_cast<float>(s + 1)) / static_cast<float>(kSlices);
								if (sx1 <= leftBound || sx0 >= rightBound)
									continue;
								const float cx0 = std::max(sx0, leftBound);
								const float cx1 = std::min(sx1, rightBound);
								const float d0 = std::abs((cx0 - center) / (bandW * 0.5f));
								const float d1 = std::abs((cx1 - center) / (bandW * 0.5f));
								const float a0 = std::max(0.0f, 1.0f - d0);
								const float a1 = std::max(0.0f, 1.0f - d1);
								if (a0 <= 0.001f && a1 <= 0.001f)
									continue;

								const float dt0 = std::abs((cx0 - slant * 0.5f - center) / (bandW * 0.5f));
								const float dt1 = std::abs((cx1 - slant * 0.5f - center) / (bandW * 0.5f));
								const uint32_t c0Top = PackTriColor(MakeColor(255, 250, 224, static_cast<int>(165.0f * std::max(0.0f, 1.0f - dt0))));
								const uint32_t c1Top = PackTriColor(MakeColor(255, 250, 224, static_cast<int>(165.0f * std::max(0.0f, 1.0f - dt1))));
								const uint32_t c0Bot = PackTriColor(MakeColor(255, 240, 195, static_cast<int>(110.0f * a0)));
								const uint32_t c1Bot = PackTriColor(MakeColor(255, 240, 195, static_cast<int>(110.0f * a1)));
								batch.AddQuadFlat(cx0, fillY, c0Top, cx1, fillY, c1Top, cx1, fillY + innerH, c1Bot, cx0, fillY + innerH, c0Bot);
							}
							batch.Flush();
							g->SetDrawMode(Sexy::Graphics::DRAWMODE_NORMAL);
						}
					}

					// Soft meniscus jewel sparkle at the charging leading edge.
					if (glow != nullptr && ratio > 0.03f && ratio < 0.992f)
					{
						batch.Flush();
						g->SetDrawMode(Sexy::Graphics::DRAWMODE_ADDITIVE);
						TriBatcher glowBatch(g, glow);
						const float capR = std::max(3.2f, innerH * 0.92f);
						const Sexy::Color capCol = Brighten(theFillBright, 0.55f);
						glowBatch.AddGlowSprite(fillX + fillW - 1.0f, fillY + innerH * 0.5f, capR, capR * 0.85f,
							PackTriColor(WithAlpha(capCol, 145)));
						glowBatch.Flush();
						g->SetDrawMode(Sexy::Graphics::DRAWMODE_NORMAL);
					}
				}
			}

			// Delicate muted metallic rim embracing the capsule.
			const Sexy::Color rimCol = MakeColor(255, 248, 228, 72);
			EmitContourStroke(batch, trackPts, trackCount, 0.48f, rimCol);
		}
		return;
	}

	// Pure-Graphics scanline fallback.
	const int rInt = RoundToInt(r);
	FillRoundedRectScanlines(g, theX, theY, theW, theH, rInt, Deepen(theTrackColor, 0.35f), theTrackColor);
	if (ratio > 0.002f)
	{
		const int pad = (theH >= 6 && theW >= 6) ? 1 : 0;
		const int innerW = std::max(0, theW - pad * 2);
		const int innerH = std::max(1, theH - pad * 2);
		const int fillW = std::clamp(RoundToInt(static_cast<float>(innerW) * ratio), 1, innerW);
		FillRoundedRectScanlines(g, theX + pad, theY + pad, fillW, innerH, std::min(innerH / 2, fillW / 2),
			theFillBright, theFillDeep);
		if (innerH >= 3 && fillW > 2)
		{
			g->SetColor(MakeColor(255, 252, 238, 95));
			g->FillRect(theX + pad + 1, theY + pad, fillW - 2, 1);
		}
		if (theShimmerPhase >= 0.0f && theShimmerPhase <= 1.0f && fillW > 4)
		{
			const int sx = theX + pad + RoundToInt(static_cast<float>(fillW) * theShimmerPhase);
			g->SetDrawMode(Sexy::Graphics::DRAWMODE_ADDITIVE);
			g->SetColor(MakeColor(255, 250, 220, 120));
			g->FillRect(std::clamp(sx - 2, theX + pad, theX + pad + fillW - 1), theY + pad,
				std::min(4, theX + pad + fillW - std::clamp(sx - 2, theX + pad, theX + pad + fillW - 1)), innerH);
			g->SetDrawMode(Sexy::Graphics::DRAWMODE_NORMAL);
		}
	}
	DrawRoundedBorderScanlines(g, theX, theY, theW, theH, rInt, MakeColor(255, 248, 228, 66));
}

void DrawStarGem(
	Sexy::Graphics* g,
	float theCx,
	float theCy,
	float theOuterR,
	const Sexy::Color& theCoreColor,
	const Sexy::Color& theRimColor,
	bool theFilled,
	float thePulse)
{
	if (g == nullptr || theOuterR <= 0.5f)
		return;

	const float pad = theOuterR * 2.4f;
	if (!RectIntersectsClip(g, theCx - pad, theCy - pad, pad * 2.0f, pad * 2.0f))
		return;

	Sexy::GraphicsStateGuard aGuard(*g);
	g->SetColorizeImages(false);
	g->SetLinearBlend(true);

	const float innerR = theOuterR * 0.43f;
	const float pulse = Clamp01(thePulse);
	float vx[10];
	float vy[10];
	for (int i = 0; i < 10; ++i)
	{
		const float rad = (i % 2 == 0) ? theOuterR : innerR;
		const float ang = -kHalfPi + static_cast<float>(i) * (kPi / 5.0f);
		vx[i] = theCx + std::cos(ang) * rad;
		vy[i] = theCy + std::sin(ang) * rad;
	}

	Sexy::Image* white = GetActiveWhiteTex();
	Sexy::Image* glow = GetActiveGlowTex();

	if (white != nullptr)
	{
		// Soft additive bloom halo behind filled stars (stronger during pulse).
		if (theFilled && glow != nullptr)
		{
			g->SetDrawMode(Sexy::Graphics::DRAWMODE_ADDITIVE);
			TriBatcher glowBatch(g, glow);
			const float haloR = theOuterR * (1.55f + 0.75f * pulse);
			const int haloAlpha = ClampByte(static_cast<int>(54.0f + 125.0f * pulse));
			glowBatch.AddGlowSprite(theCx, theCy, haloR, haloR,
				PackTriColor(WithAlpha(Brighten(theCoreColor, 0.35f), haloAlpha)));
			glowBatch.Flush();
		}

		g->SetDrawMode(Sexy::Graphics::DRAWMODE_NORMAL);
		TriBatcher batch(g, white);

		if (theFilled)
		{
			// 5-pointed faceted jewel: alternating sunlit left facet and deeper right facet.
			const Sexy::Color sunlitCore = Brighten(theCoreColor, 0.48f);
			const Sexy::Color sunlitTip = Brighten(theCoreColor, 0.28f);
			const Sexy::Color shadowFacet = Deepen(theCoreColor, 0.22f);
			const Sexy::Color midValley = LerpColor(theCoreColor, shadowFacet, 0.35f);

			const uint32_t cCenter = PackTriColor(sunlitCore);
			for (int p = 0; p < 5; ++p)
			{
				const int tip = p * 2;
				const int prevVal = (tip + 9) % 10;
				const int nextVal = (tip + 1) % 10;

				// Sunlit facet on the upper/left side relative to light direction.
				const float facetShade = (p == 0 || p == 4) ? 0.32f : ((p == 1 || p == 3) ? 0.08f : -0.10f);
				const Sexy::Color cLeft = facetShade >= 0.0f
					? Brighten(theCoreColor, facetShade + 0.14f)
					: Deepen(theCoreColor, -facetShade);
				const Sexy::Color cRight = facetShade >= 0.0f
					? LerpColor(theCoreColor, shadowFacet, 0.38f)
					: Deepen(theCoreColor, 0.28f);

				batch.AddTriFlat(
					theCx, theCy, cCenter,
					vx[prevVal], vy[prevVal], PackTriColor(sunlitTip),
					vx[tip], vy[tip], PackTriColor(cLeft));
				batch.AddTriFlat(
					theCx, theCy, cCenter,
					vx[tip], vy[tip], PackTriColor(cRight),
					vx[nextVal], vy[nextVal], PackTriColor(midValley));
			}
		}
		else
		{
			// Hollow bezel socket: dark translucent slate-jade interior so unfilled stars feel crafted.
			const uint32_t cCenter = PackTriColor(MakeColor(24, 30, 38, 170));
			const uint32_t cEdge = PackTriColor(MakeColor(14, 18, 24, 190));
			for (int i = 0; i < 10; ++i)
			{
				const int j = (i + 1) % 10;
				batch.AddTriFlat(theCx, theCy, cCenter, vx[i], vy[i], cEdge, vx[j], vy[j], cEdge);
			}
		}

		// Refined crisp metallic rim around all 10 star edges.
		const float rimHalf = std::clamp(theOuterR * 0.075f, 0.42f, 0.95f);
		for (int i = 0; i < 10; ++i)
		{
			const int j = (i + 1) % 10;
			EmitSegmentAA(batch, vx[i], vy[i], vx[j], vy[j], rimHalf, theRimColor, theRimColor);
		}

		// Tiny ivory specular sparkle near center + delicate flare during pulse.
		if (theFilled)
		{
			batch.Flush();
			g->SetDrawMode(Sexy::Graphics::DRAWMODE_ADDITIVE);
			const float glScale = theOuterR * (0.28f + 0.32f * pulse);
			const Sexy::Color sparkleCol = MakeColor(255, 253, 244, static_cast<int>(165.0f + 85.0f * pulse));
			EmitTwinkleStar4(batch, theCx - theOuterR * 0.06f, theCy - theOuterR * 0.08f,
				glScale, glScale * 0.28f, 0.0f, sparkleCol);
		}
		batch.Flush();
		return;
	}

	// Pure-Graphics fallback: layered diamond star + crisp outline.
	if (theFilled)
	{
		g->SetDrawMode(Sexy::Graphics::DRAWMODE_NORMAL);
		g->SetColor(theCoreColor);
		const int rInt = std::max(1, RoundToInt(innerR));
		g->FillRect(RoundToInt(theCx - rInt), RoundToInt(theCy - rInt), rInt * 2, rInt * 2);
		g->SetColor(Brighten(theCoreColor, 0.45f));
		g->FillRect(RoundToInt(theCx) - 1, RoundToInt(theCy) - 1, 2, 2);
	}
	g->SetColor(theRimColor);
	for (int i = 0; i < 10; ++i)
	{
		const int j = (i + 1) % 10;
		g->DrawLine(RoundToInt(vx[i]), RoundToInt(vy[i]), RoundToInt(vx[j]), RoundToInt(vy[j]));
	}
}

void DrawHeroCrown(
	Sexy::Graphics* g,
	float theCx,
	float theCy,
	float theScale,
	float thePhase,
	const Sexy::Color& theGoldColor,
	const Sexy::Color& theGemColor)
{
	if (g == nullptr || theScale <= 0.05f)
		return;

	const float s = theScale;
	const float bobY = std::sin(thePhase * 2.1f) * 2.2f * s;
	const float cx = theCx;
	const float cy = theCy + bobY;
	const float pulse = 0.5f + 0.5f * std::sin(thePhase * 3.2f);

	if (!RectIntersectsClip(g, cx - 28.0f * s, cy - 26.0f * s, 56.0f * s, 44.0f * s))
		return;

	Sexy::GraphicsStateGuard aGuard(*g);
	g->SetColorizeImages(false);
	g->SetLinearBlend(true);

	const Sexy::Color goldLight = Brighten(theGoldColor, 0.42f);
	const Sexy::Color goldMid = theGoldColor;
	const Sexy::Color goldDark = Deepen(theGoldColor, 0.30f);
	const Sexy::Color outlineCol = Deepen(theGoldColor, 0.62f);

	// 3-peak royal crown geometry centered around (cx, cy).
	const float bxL = cx - 9.8f * s;
	const float bxR = cx + 9.8f * s;
	const float byB = cy + 6.0f * s;
	const float byT = cy + 1.8f * s;

	const float txL = cx - 12.6f * s;
	const float tyL = cy - 7.8f * s;
	const float vxL = cx - 5.2f * s;
	const float vyL = cy - 1.6f * s;

	const float txC = cx;
	const float tyC = cy - 12.2f * s;

	const float vxR = cx + 5.2f * s;
	const float vyR = cy - 1.6f * s;
	const float txR = cx + 12.6f * s;
	const float tyR = cy - 7.8f * s;

	Sexy::Image* white = GetActiveWhiteTex();
	Sexy::Image* glow = GetActiveGlowTex();

	if (white != nullptr)
	{
		if (glow != nullptr)
		{
			g->SetDrawMode(Sexy::Graphics::DRAWMODE_ADDITIVE);
			TriBatcher glowBatch(g, glow);
			glowBatch.AddGlowSprite(cx, cy - 2.0f * s, 21.0f * s, 16.0f * s,
				PackTriColor(WithAlpha(goldMid, static_cast<int>(56.0f + 38.0f * pulse))));
			glowBatch.AddGlowSprite(cx, cy - 12.5f * s, 7.0f * s, 7.0f * s,
				PackTriColor(WithAlpha(Brighten(theGemColor, 0.3f), static_cast<int>(65.0f + 45.0f * pulse))));
			glowBatch.Flush();
		}

		g->SetDrawMode(Sexy::Graphics::DRAWMODE_NORMAL);
		TriBatcher batch(g, white);

		// Soft contact shadow directly below headband.
		const uint32_t cShad = PackTriColor(MakeColor(14, 10, 8, 80));
		const uint32_t cShad0 = PackTriColor(MakeColor(14, 10, 8, 0));
		batch.AddQuadFlat(bxL, byB, cShad, bxR, byB, cShad, bxR + 1.0f * s, byB + 3.0f * s, cShad0, bxL - 1.0f * s, byB + 3.0f * s, cShad0);

		// Exact headband top corners align pixel-perfectly with the flared side peak outlines.
		const float sideSlope = (byT - byB) / (tyL - byB);
		const float sxL = (bxL - 0.2f * s) + (txL - (bxL - 0.2f * s)) * sideSlope;
		const float sxR = (bxR + 0.2f * s) + (txR - (bxR + 0.2f * s)) * sideSlope;

		// Left peak (sunlit bevel).
		batch.AddTriFlat(txL, tyL, PackTriColor(goldLight), vxL, vyL, PackTriColor(goldMid), cx - 4.0f * s, byT, PackTriColor(goldMid));
		batch.AddTriFlat(txL, tyL, PackTriColor(goldLight), cx - 4.0f * s, byT, PackTriColor(goldMid), sxL, byT, PackTriColor(goldLight));

		// Right peak (rich bronze bevel).
		batch.AddTriFlat(txR, tyR, PackTriColor(goldMid), sxR, byT, PackTriColor(goldDark), cx + 4.0f * s, byT, PackTriColor(goldDark));
		batch.AddTriFlat(txR, tyR, PackTriColor(goldMid), cx + 4.0f * s, byT, PackTriColor(goldDark), vxR, vyR, PackTriColor(goldMid));

		// Center spire split down the spine for unmistakable 3D regal facets.
		batch.AddTriFlat(txC, tyC, PackTriColor(goldLight), cx, byT, PackTriColor(goldMid), vxL, vyL, PackTriColor(goldLight));
		batch.AddTriFlat(txC, tyC, PackTriColor(goldMid), vxR, vyR, PackTriColor(goldDark), cx, byT, PackTriColor(goldDark));

		// Inner fill bridges joining valleys seamlessly into the headband.
		batch.AddTriFlat(vxL, vyL, PackTriColor(goldMid), cx, byT, PackTriColor(goldMid), cx - 4.0f * s, byT, PackTriColor(goldMid));
		batch.AddTriFlat(cx, byT, PackTriColor(goldMid), vxR, vyR, PackTriColor(goldDark), cx + 4.0f * s, byT, PackTriColor(goldDark));

		// Graceful metallic headband with warm vertical sheen.
		batch.AddQuadFlat(
			sxL, byT, PackTriColor(goldLight),
			cx, byT, PackTriColor(Brighten(goldLight, 0.25f)),
			cx, byB, PackTriColor(goldDark),
			bxL - 0.2f * s, byB, PackTriColor(goldDark));
		batch.AddQuadFlat(
			cx, byT, PackTriColor(Brighten(goldLight, 0.25f)),
			sxR, byT, PackTriColor(goldMid),
			bxR + 0.2f * s, byB, PackTriColor(goldDark),
			cx, byB, PackTriColor(goldDark));

		// Refined contour outline so the crown stays crisp on both bright grass and dark roofs.
		const float lineHalf = std::max(0.45f, 0.62f * s);
		EmitSegmentAA(batch, bxL - 0.2f * s, byB, bxR + 0.2f * s, byB, lineHalf, outlineCol, outlineCol);
		EmitSegmentAA(batch, bxL - 0.2f * s, byB, txL, tyL, lineHalf, outlineCol, outlineCol);
		EmitSegmentAA(batch, txL, tyL, vxL, vyL, lineHalf, outlineCol, outlineCol);
		EmitSegmentAA(batch, vxL, vyL, txC, tyC, lineHalf, outlineCol, outlineCol);
		EmitSegmentAA(batch, txC, tyC, vxR, vyR, lineHalf, outlineCol, outlineCol);
		EmitSegmentAA(batch, vxR, vyR, txR, tyR, lineHalf, outlineCol, outlineCol);
		EmitSegmentAA(batch, txR, tyR, bxR + 0.2f * s, byB, lineHalf, outlineCol, outlineCol);

		// Floating pearl/gold tip orbs.
		EmitDiamond(batch, txL, tyL - 1.5f * s, 1.8f * s, 1.8f * s, 0.0f, goldLight);
		EmitDiamond(batch, txR, tyR - 1.5f * s, 1.8f * s, 1.8f * s, 0.0f, goldMid);
		EmitDiamond(batch, txC, tyC - 2.0f * s, 2.3f * s, 2.3f * s, 0.0f, Brighten(theGemColor, 0.3f));

		// Embedded headband jewels (larger diamond centerpiece + flanking rivets).
		const float gemY = (byT + byB) * 0.5f;
		EmitDiamond(batch, cx, gemY, 2.6f * s, 2.0f * s, 0.0f, theGemColor);
		EmitDiamond(batch, cx - 5.6f * s, gemY, 1.35f * s, 1.35f * s, 0.0f, Brighten(theGemColor, 0.2f));
		EmitDiamond(batch, cx + 5.6f * s, gemY, 1.35f * s, 1.35f * s, 0.0f, Brighten(theGemColor, 0.2f));

		// Wandering celestial glint hopping across the crown tips.
		batch.Flush();
		g->SetDrawMode(Sexy::Graphics::DRAWMODE_ADDITIVE);
		const float glintCycle = std::fmod(std::abs(thePhase * 0.6f), 3.0f);
		float gx = txC;
		float gy = tyC - 2.0f * s;
		float ga = 0.0f;
		if (glintCycle < 1.0f)
		{
			gx = txL;
			gy = tyL - 1.5f * s;
			ga = std::sin(glintCycle * kPi);
		}
		else if (glintCycle < 2.0f)
		{
			gx = txC;
			gy = tyC - 2.0f * s;
			ga = std::sin((glintCycle - 1.0f) * kPi);
		}
		else
		{
			gx = txR;
			gy = tyR - 1.5f * s;
			ga = std::sin((glintCycle - 2.0f) * kPi);
		}
		if (ga > 0.04f)
		{
			EmitTwinkleStar4(batch, gx, gy, 5.2f * s * ga, 1.15f * s * ga, thePhase * 0.7f,
				MakeColor(255, 253, 240, static_cast<int>(230.0f * ga)));
		}
		batch.Flush();
		return;
	}

	// Pure-Graphics fallback.
	g->SetDrawMode(Sexy::Graphics::DRAWMODE_NORMAL);
	g->SetColor(goldMid);
	g->FillRect(RoundToInt(bxL), RoundToInt(byT), RoundToInt(bxR - bxL), RoundToInt(byB - byT));
	g->SetColor(outlineCol);
	g->DrawLine(RoundToInt(bxL), RoundToInt(byB), RoundToInt(txL), RoundToInt(tyL));
	g->DrawLine(RoundToInt(txL), RoundToInt(tyL), RoundToInt(vxL), RoundToInt(vyL));
	g->DrawLine(RoundToInt(vxL), RoundToInt(vyL), RoundToInt(txC), RoundToInt(tyC));
	g->DrawLine(RoundToInt(txC), RoundToInt(tyC), RoundToInt(vxR), RoundToInt(vyR));
	g->DrawLine(RoundToInt(vxR), RoundToInt(vyR), RoundToInt(txR), RoundToInt(tyR));
	g->DrawLine(RoundToInt(txR), RoundToInt(tyR), RoundToInt(bxR), RoundToInt(byB));
	g->DrawLine(RoundToInt(bxL), RoundToInt(byB), RoundToInt(bxR), RoundToInt(byB));
	g->SetColor(theGemColor);
	g->FillRect(RoundToInt(cx - 2.0f * s), RoundToInt((byT + byB) * 0.5f - 1.5f * s),
		std::max(2, RoundToInt(4.0f * s)), std::max(2, RoundToInt(3.0f * s)));
}

void DrawRadiantRing(
	Sexy::Graphics* g,
	float theCx,
	float theCy,
	float theRadiusX,
	float theRadiusY,
	float theRotationRad,
	const Sexy::Color& theColor,
	int theOrbCount,
	float theThickness)
{
	if (g == nullptr || theRadiusX <= 0.5f || theRadiusY <= 0.5f || theColor.mAlpha <= 0)
		return;

	const float pad = std::max(theRadiusX, theRadiusY) + theThickness * 5.0f + 16.0f;
	if (!RectIntersectsClip(g, theCx - pad, theCy - pad, pad * 2.0f, pad * 2.0f))
		return;

	Sexy::GraphicsStateGuard aGuard(*g);
	g->SetDrawMode(Sexy::Graphics::DRAWMODE_ADDITIVE);
	g->SetColorizeImages(false);
	g->SetLinearBlend(true);

	const float thick = std::max(0.6f, theThickness);
	Sexy::Image* white = GetActiveWhiteTex();
	Sexy::Image* glow = GetActiveGlowTex();

	if (white != nullptr)
	{
		TriBatcher batch(g, white);

		// Soft wide halo pass.
		EmitEllipseRibbon(batch, theCx, theCy, theRadiusX, theRadiusY, theRotationRad,
			thick * 1.45f, thick * 2.6f, ScaleAlpha(theColor, 0.34f), 0.38f);

		// Crisp luminous core pass tinted slightly toward warm ivory.
		EmitEllipseRibbon(batch, theCx, theCy, theRadiusX, theRadiusY, theRotationRad,
			thick * 0.5f, 0.85f, Brighten(theColor, 0.32f), 0.25f);

		// Optional orbiting star-motes with fading comet trails.
		if (theOrbCount > 0)
		{
			const int orbs = std::min(theOrbCount, 16);
			for (int i = 0; i < orbs; ++i)
			{
				const float ang = theRotationRad + (kTwoPi * static_cast<float>(i)) / static_cast<float>(orbs);
				// Delicate 4-step fading comet arc behind each orb.
				for (int step = 0; step < 4; ++step)
				{
					const float a0 = ang - 0.14f * static_cast<float>(step);
					const float a1 = ang - 0.14f * static_cast<float>(step + 1);
					const float tx0 = theCx + std::cos(a0) * theRadiusX;
					const float ty0 = theCy + std::sin(a0) * theRadiusY;
					const float tx1 = theCx + std::cos(a1) * theRadiusX;
					const float ty1 = theCy + std::sin(a1) * theRadiusY;
					const float f0 = 1.0f - static_cast<float>(step) * 0.24f;
					const float f1 = 1.0f - static_cast<float>(step + 1) * 0.24f;
					EmitSegmentAA(batch, tx0, ty0, tx1, ty1, thick * 0.65f * f0,
						ScaleAlpha(Brighten(theColor, 0.45f), 0.72f * f0),
						ScaleAlpha(theColor, 0.72f * f1));
				}

				const float ox = theCx + std::cos(ang) * theRadiusX;
				const float oy = theCy + std::sin(ang) * theRadiusY;
				EmitTwinkleStar4(batch, ox, oy, 3.8f + thick * 1.1f, 1.0f + thick * 0.25f,
					theRotationRad * 1.3f, Brighten(theColor, 0.62f));
			}
			batch.Flush();

			if (glow != nullptr)
			{
				TriBatcher glowBatch(g, glow);
				const float orbGlowR = 6.5f + thick * 2.2f;
				const uint32_t gCol = PackTriColor(ScaleAlpha(Brighten(theColor, 0.3f), 0.75f));
				for (int i = 0; i < orbs; ++i)
				{
					const float ang = theRotationRad + (kTwoPi * static_cast<float>(i)) / static_cast<float>(orbs);
					glowBatch.AddGlowSprite(
						theCx + std::cos(ang) * theRadiusX,
						theCy + std::sin(ang) * theRadiusY,
						orbGlowR, orbGlowR, gCol);
				}
			}
		}
		batch.Flush();
		return;
	}

	// Pure-Graphics 32-segment fallback.
	constexpr int kSegs = 32;
	g->SetColor(theColor);
	for (int i = 0; i < kSegs; ++i)
	{
		const float t0 = (static_cast<float>(i) * kTwoPi) / static_cast<float>(kSegs);
		const float t1 = (static_cast<float>(i + 1) * kTwoPi) / static_cast<float>(kSegs);
		g->DrawLine(
			RoundToInt(theCx + std::cos(t0) * theRadiusX),
			RoundToInt(theCy + std::sin(t0) * theRadiusY),
			RoundToInt(theCx + std::cos(t1) * theRadiusX),
			RoundToInt(theCy + std::sin(t1) * theRadiusY));
	}
}

void DrawMythicUltimateFrame(
	Sexy::Graphics* g,
	int x,
	int y,
	int w,
	int h,
	int r,
	const Sexy::Color& theAccent,
	float theTimeSec,
	bool theSelected)
{
	if (g == nullptr || w <= 4 || h <= 4)
		return;
	if (!RectIntersectsClip(g, static_cast<float>(x - 10), static_cast<float>(y - 14),
			static_cast<float>(w + 20), static_cast<float>(h + 24)))
		return;

	Sexy::GraphicsStateGuard aGuard(*g);
	g->SetColorizeImages(false);
	g->SetLinearBlend(true);

	const float fx = static_cast<float>(x);
	const float fy = static_cast<float>(y);
	const float fw = static_cast<float>(w);
	const float fh = static_cast<float>(h);
	const float fr = std::clamp(static_cast<float>(r), 0.0f, std::min(fw, fh) * 0.5f);
	const float pulse = 0.5f + 0.5f * std::sin(theTimeSec * 3.4f);

	const Sexy::Color goldDeep(172, 118, 28, 255);
	const Sexy::Color goldRich(244, 198, 76, 255);
	const Sexy::Color goldIvory(255, 248, 196, 255);
	const Sexy::Color inkBronze(54, 30, 14, 245);
	const Sexy::Color accentBright = Brighten(theAccent, 0.36f);

	// Rich deep obsidian-amethyst interior gradient with subtle accent warmth.
	const Sexy::Color bgTop = LerpColor(MakeColor(32, 20, 56, 248), WithAlpha(theAccent, 248), theSelected ? 0.16f : 0.08f);
	const Sexy::Color bgBot = LerpColor(MakeColor(12, 8, 24, 252), WithAlpha(Deepen(theAccent, 0.55f), 252), theSelected ? 0.22f : 0.12f);

	Sexy::Image* white = GetActiveWhiteTex();
	Sexy::Image* glow = GetActiveGlowTex();

	if (white != nullptr)
	{
		// 1. Subtle outer mythic aura glow around the rounded frame.
		ContourPoint outerPts[32];
		const int outerCount = BuildRoundedRectContour(fx, fy, fw, fh, fr, outerPts);
		{
			g->SetDrawMode(Sexy::Graphics::DRAWMODE_ADDITIVE);
			TriBatcher auraBatch(g, white);
			const int auraAlpha = ClampByte(RoundToInt((theSelected ? 96.0f : 48.0f) + (theSelected ? 46.0f : 22.0f) * pulse));
			const Sexy::Color auraCol = WithAlpha(LerpColor(goldRich, accentBright, 0.35f + 0.25f * pulse), auraAlpha);
			EmitContourStroke(auraBatch, outerPts, outerCount, theSelected ? 2.8f : 1.7f, auraCol);
			auraBatch.Flush();
		}

		// 2. Obsidian-amethyst interior + upper glass reflection + diagonal foil sweep.
		g->SetDrawMode(Sexy::Graphics::DRAWMODE_NORMAL);
		{
			TriBatcher batch(g, white);
			EmitRoundedFillVertGrad(batch, outerPts, outerCount, fy, fh, bgTop, bgBot, 0.7f);

			// Upper frosted royal-amethyst glass sheen.
			if (fh >= 12.0f && fw >= 12.0f)
			{
				ContourPoint glassPts[32];
				const float gh = std::min(fh * 0.38f, 24.0f);
				const int glassCount = BuildTopArcBandContour(fx + 1.5f, fy + 1.5f, fw - 3.0f, fh - 3.0f, std::max(0.0f, fr - 1.5f), gh, glassPts);
				EmitRoundedFillVertGrad(batch, glassPts, glassCount, fy + 1.5f, gh,
					MakeColor(235, 215, 255, theSelected ? 48 : 30), MakeColor(235, 215, 255, 0), 0.2f);
			}

			// Recessed soft bottom vignette tint.
			if (fh >= 16.0f && fw >= 12.0f)
			{
				const float vigH = std::min(fh * 0.30f, 20.0f);
				const uint32_t cVig0 = PackTriColor(MakeColor(8, 4, 18, 0));
				const uint32_t cVig1 = PackTriColor(MakeColor(8, 4, 18, 72));
				const float pad = std::max(2.0f, fr * 0.5f);
				batch.AddQuadFlat(fx + pad, fy + fh - vigH, cVig0, fx + fw - pad, fy + fh - vigH, cVig0,
					fx + fw - pad, fy + fh - 1.5f, cVig1, fx + pad, fy + fh - 1.5f, cVig1);
			}
			batch.Flush();
		}

		// Subtle radial accent core wash behind the frame centerpiece.
		if (glow != nullptr)
		{
			g->SetDrawMode(Sexy::Graphics::DRAWMODE_ADDITIVE);
			TriBatcher glowBatch(g, glow);
			const float gx = fx + fw * 0.5f;
			const float gy = fy + fh * 0.48f;
			glowBatch.AddGlowSprite(gx, gy, fw * 0.52f, fh * 0.50f,
				PackTriColor(WithAlpha(theAccent, ClampByte(RoundToInt((theSelected ? 52.0f : 32.0f) + 18.0f * pulse)))));
			glowBatch.Flush();
		}

		// Animated diagonal specular foil sweep strictly clamped inside the rounded frame.
		{
			g->SetDrawMode(Sexy::Graphics::DRAWMODE_ADDITIVE);
			TriBatcher foilBatch(g, white);
			const float cycle = std::fmod(std::abs(theTimeSec * 0.34f), 2.15f);
			if (cycle < 1.15f && fw >= 14.0f && fh >= 12.0f)
			{
				const float prog = cycle / 1.15f;
				const float slant = fh * 0.46f;
				const float bandW = std::clamp(fw * 0.24f, 12.0f, 38.0f);
				const float sweepCenter = fx - slant - bandW + (fw + slant + bandW * 2.0f) * prog;
				constexpr int kRows = 8;
				const float yStart = fy + 2.0f;
				const float yEnd = fy + fh - 2.0f;
				const float innerH = yEnd - yStart;
				for (int row = 0; row < kRows; ++row)
				{
					const float t0 = static_cast<float>(row) / static_cast<float>(kRows);
					const float t1 = static_cast<float>(row + 1) / static_cast<float>(kRows);
					const float ry0 = yStart + innerH * t0;
					const float ry1 = yStart + innerH * t1;
					const float ins0 = [&]() noexcept {
						const float dy = std::min(ry0 - fy, fy + fh - ry0);
						if (dy >= fr || fr <= 0.5f) return 2.0f;
						return std::max(2.0f, fr - std::sqrt(std::max(0.0f, fr * fr - (fr - dy) * (fr - dy))) + 1.2f);
					}();
					const float ins1 = [&]() noexcept {
						const float dy = std::min(ry1 - fy, fy + fh - ry1);
						if (dy >= fr || fr <= 0.5f) return 2.0f;
						return std::max(2.0f, fr - std::sqrt(std::max(0.0f, fr * fr - (fr - dy) * (fr - dy))) + 1.2f);
					}();
					const float cx0 = sweepCenter - slant * t0;
					const float cx1 = sweepCenter - slant * t1;
					const float l0 = std::max(fx + ins0, cx0 - bandW * 0.5f);
					const float r0 = std::min(fx + fw - ins0, cx0 + bandW * 0.5f);
					const float l1 = std::max(fx + ins1, cx1 - bandW * 0.5f);
					const float r1 = std::min(fx + fw - ins1, cx1 + bandW * 0.5f);
					if (r0 <= l0 || r1 <= l1)
						continue;
					const float m0 = std::clamp(cx0, l0, r0);
					const float m1 = std::clamp(cx1, l1, r1);
					const int peakA = theSelected ? 78 : 52;
					const Sexy::Color foilPeak = LerpColor(goldIvory, accentBright, 0.30f);
					const uint32_t cPeak = PackTriColor(WithAlpha(foilPeak, peakA));
					const uint32_t cL0 = PackTriColor(WithAlpha(foilPeak, ClampByte(RoundToInt(static_cast<float>(peakA) * std::max(0.0f, 1.0f - std::abs(l0 - cx0) / (bandW * 0.5f))))));
					const uint32_t cR0 = PackTriColor(WithAlpha(foilPeak, ClampByte(RoundToInt(static_cast<float>(peakA) * std::max(0.0f, 1.0f - std::abs(r0 - cx0) / (bandW * 0.5f))))));
					const uint32_t cL1 = PackTriColor(WithAlpha(foilPeak, ClampByte(RoundToInt(static_cast<float>(peakA) * std::max(0.0f, 1.0f - std::abs(l1 - cx1) / (bandW * 0.5f))))));
					const uint32_t cR1 = PackTriColor(WithAlpha(foilPeak, ClampByte(RoundToInt(static_cast<float>(peakA) * std::max(0.0f, 1.0f - std::abs(r1 - cx1) / (bandW * 0.5f))))));
					foilBatch.AddQuadFlat(l0, ry0, cL0, m0, ry0, cPeak, m1, ry1, cPeak, l1, ry1, cL1);
					foilBatch.AddQuadFlat(m0, ry0, cPeak, r0, ry0, cR0, r1, ry1, cR1, m1, ry1, cPeak);
				}
			}
			foilBatch.Flush();
		}

		// 3. Double metallic gold-prismatic rim.
		g->SetDrawMode(Sexy::Graphics::DRAWMODE_NORMAL);
		{
			TriBatcher rimBatch(g, white);

			// Dark umber outer seating edge for razor contrast against lawn/parchment.
			EmitContourStroke(rimBatch, outerPts, outerCount, theSelected ? 1.55f : 1.25f, inkBronze);

			// Primary outer metallic gold-prismatic shimmering rim segment-by-segment.
			const float rimHalf = theSelected ? 1.05f : 0.80f;
			for (int i = 0; i < outerCount; ++i)
			{
				const int j = (i + 1) % outerCount;
				const float phase0 = static_cast<float>(i) * 0.38f - theTimeSec * 2.2f;
				const float phase1 = static_cast<float>(j) * 0.38f - theTimeSec * 2.2f;
				const float w0 = 0.5f + 0.5f * std::sin(phase0);
				const float w1 = 0.5f + 0.5f * std::sin(phase1);
				const Sexy::Color p0 = w0 > 0.62f
					? LerpColor(goldRich, LerpColor(goldIvory, accentBright, 0.38f), (w0 - 0.62f) / 0.38f)
					: LerpColor(goldDeep, goldRich, w0 / 0.62f);
				const Sexy::Color p1 = w1 > 0.62f
					? LerpColor(goldRich, LerpColor(goldIvory, accentBright, 0.38f), (w1 - 0.62f) / 0.38f)
					: LerpColor(goldDeep, goldRich, w1 / 0.62f);
				EmitSegmentAA(rimBatch, outerPts[i].x, outerPts[i].y, outerPts[j].x, outerPts[j].y, rimHalf, p0, p1);
			}

			// Fine inset inner prismatic hairline rim.
			if (fw >= 14.0f && fh >= 14.0f)
			{
				ContourPoint innerPts[32];
				const float inset = 2.6f;
				const int innerCount = BuildRoundedRectContour(fx + inset, fy + inset, fw - inset * 2.0f, fh - inset * 2.0f,
					std::max(0.0f, fr - inset), innerPts);
				const Sexy::Color innerCol = WithAlpha(LerpColor(accentBright, goldIvory, 0.42f + 0.25f * pulse), theSelected ? 225 : 170);
				EmitContourStroke(rimBatch, innerPts, innerCount, 0.44f, innerCol);
			}

			// 4. Four sculpted golden corner filigree chevrons + inlaid diamonds.
			const float filLen = std::clamp(std::min(fw, fh) * 0.24f, 6.0f, 13.0f);
			const float filOff = 0.4f;
			const float corners[4][4] = {
				{ fx + filOff,      fy + filOff,       1.0f,  1.0f }, // TL
				{ fx + fw - filOff, fy + filOff,      -1.0f,  1.0f }, // TR
				{ fx + fw - filOff, fy + fh - filOff, -1.0f, -1.0f }, // BR
				{ fx + filOff,      fy + fh - filOff,  1.0f, -1.0f }  // BL
			};
			for (int c = 0; c < 4; ++c)
			{
				const float cx0 = corners[c][0];
				const float cy0 = corners[c][1];
				const float dx = corners[c][2];
				const float dy = corners[c][3];
				const float tipHx = cx0 + dx * filLen;
				const float tipHy = cy0 + dy * 1.4f;
				const float tipVx = cx0 + dx * 1.4f;
				const float tipVy = cy0 + dy * filLen;
				const float elbowX = cx0 + dx * 3.8f;
				const float elbowY = cy0 + dy * 3.8f;

				// Dark under-bevel + sunlit gold filigree chevron wings.
				EmitSegmentAA(rimBatch, cx0, cy0, tipHx, tipHy, 1.45f, inkBronze, inkBronze);
				EmitSegmentAA(rimBatch, cx0, cy0, tipVx, tipVy, 1.45f, inkBronze, inkBronze);
				EmitSegmentAA(rimBatch, cx0, cy0, tipHx, tipHy, 0.85f, goldIvory, goldRich);
				EmitSegmentAA(rimBatch, cx0, cy0, tipVx, tipVy, 0.85f, goldIvory, goldRich);
				EmitSegmentAA(rimBatch, cx0 + dx * (filLen * 0.52f), cy0 + dy * 1.6f, elbowX, elbowY, 0.55f, goldDeep, goldRich);
				EmitSegmentAA(rimBatch, cx0 + dx * 1.6f, cy0 + dy * (filLen * 0.52f), elbowX, elbowY, 0.55f, goldDeep, goldRich);

				// Inlaid corner jewel diamond.
				const float jx = cx0 + dx * 2.2f;
				const float jy = cy0 + dy * 2.2f;
				EmitDiamond(rimBatch, jx, jy, 2.55f, 2.55f, 0.0f, inkBronze);
				EmitDiamond(rimBatch, jx, jy, 1.80f, 1.80f, 0.0f, LerpColor(accentBright, goldIvory, 0.25f));
			}

			// 5. Top-center miniature sculpted diamond crown accent.
			if (fw >= 28.0f)
			{
				const float cs = std::clamp(fw / 92.0f, 0.72f, 1.18f);
				const float ccx = fx + fw * 0.5f;
				const float ccy = fy - 0.5f;
				const float cBase = ccy + 2.6f * cs;

				const float ptX[7] = {
					ccx - 7.4f * cs, ccx - 9.2f * cs, ccx - 3.6f * cs,
					ccx,
					ccx + 3.6f * cs, ccx + 9.2f * cs, ccx + 7.4f * cs
				};
				const float ptY[7] = {
					cBase, ccy - 3.4f * cs, ccy - 0.4f * cs,
					ccy - 6.8f * cs,
					ccy - 0.4f * cs, ccy - 3.4f * cs, cBase
				};
				const uint32_t cBaseCol = PackTriColor(goldDeep);
				const uint32_t cMidCol = PackTriColor(goldRich);
				const uint32_t cTopCol = PackTriColor(goldIvory);
				// Left & right wing peaks + tall central diamond spire.
				rimBatch.AddTriFlat(ptX[0], ptY[0], cBaseCol, ptX[1], ptY[1], cTopCol, ptX[2], ptY[2], cMidCol);
				rimBatch.AddTriFlat(ptX[0], ptY[0], cBaseCol, ptX[2], ptY[2], cMidCol, ccx, cBase, cMidCol);
				rimBatch.AddTriFlat(ptX[2], ptY[2], cMidCol, ptX[3], ptY[3], cTopCol, ccx, cBase, cMidCol);
				rimBatch.AddTriFlat(ccx, cBase, cMidCol, ptX[3], ptY[3], cTopCol, ptX[4], ptY[4], cBaseCol);
				rimBatch.AddTriFlat(ccx, cBase, cMidCol, ptX[4], ptY[4], cMidCol, ptX[6], ptY[6], cBaseCol);
				rimBatch.AddTriFlat(ptX[4], ptY[4], cMidCol, ptX[5], ptY[5], cTopCol, ptX[6], ptY[6], cBaseCol);

				for (int i = 0; i < 6; ++i)
					EmitSegmentAA(rimBatch, ptX[i], ptY[i], ptX[i + 1], ptY[i + 1], 0.55f, inkBronze, inkBronze);
				EmitSegmentAA(rimBatch, ptX[6], ptY[6], ptX[0], ptY[0], 0.55f, inkBronze, inkBronze);

				// Center crown diamond gem.
				EmitDiamond(rimBatch, ccx, ccy - 1.2f * cs, 2.5f * cs, 3.0f * cs, 0.0f, inkBronze);
				EmitDiamond(rimBatch, ccx, ccy - 1.2f * cs, 1.8f * cs, 2.2f * cs, 0.0f, accentBright);
				rimBatch.Flush();

				g->SetDrawMode(Sexy::Graphics::DRAWMODE_ADDITIVE);
				TriBatcher sparkBatch(g, white);
				const float twinkle = 0.45f + 0.55f * std::sin(theTimeSec * 4.8f);
				EmitTwinkleStar4(sparkBatch, ccx, ccy - 6.8f * cs, (3.2f + 2.4f * twinkle) * cs, 0.85f * cs,
					theTimeSec * 0.8f, WithAlpha(goldIvory, ClampByte(RoundToInt(185.0f + 65.0f * twinkle))));
				sparkBatch.Flush();
			}
			else
			{
				rimBatch.Flush();
			}
		}
		return;
	}

	// Pure-Graphics fallback.
	FillRoundedRectScanlines(g, x, y, w, h, r, bgTop, bgBot);
	DrawRoundedBorderScanlines(g, x, y, w, h, r, goldRich);
	if (w > 8 && h > 8)
		DrawRoundedBorderScanlines(g, x + 2, y + 2, w - 4, h - 4, std::max(0, r - 2), accentBright);
	DrawStarGem(g, fx + fw * 0.5f, fy, 4.5f, accentBright, goldDeep, true, pulse);
}

void DrawUltimateWingedBadge(
	Sexy::Graphics* g,
	int theCenterX,
	int theCenterY,
	int theWidth,
	int theHeight,
	const Sexy::Color& theAccent,
	float theTimeSec)
{
	if (g == nullptr || theWidth <= 4 || theHeight <= 4)
		return;

	const float cx = static_cast<float>(theCenterX);
	const float cy = static_cast<float>(theCenterY);
	const float halfW = static_cast<float>(theWidth) * 0.5f;
	const float halfH = static_cast<float>(theHeight) * 0.5f;
	if (!RectIntersectsClip(g, cx - halfW - 14.0f, cy - halfH - 12.0f,
			static_cast<float>(theWidth) + 28.0f, static_cast<float>(theHeight) + 24.0f))
		return;

	Sexy::GraphicsStateGuard aGuard(*g);
	g->SetColorizeImages(false);
	g->SetLinearBlend(true);

	const float pulse = 0.5f + 0.5f * std::sin(theTimeSec * 4.2f);
	const Sexy::Color goldDeep(162, 108, 22, 255);
	const Sexy::Color goldMid(242, 194, 72, 255);
	const Sexy::Color goldBright(255, 246, 184, 255);
	const Sexy::Color inkBronze(46, 24, 12, 248);
	const Sexy::Color coreTop = LerpColor(MakeColor(38, 24, 68, 246), WithAlpha(theAccent, 246), 0.16f);
	const Sexy::Color coreBot = LerpColor(MakeColor(14, 9, 26, 250), WithAlpha(Deepen(theAccent, 0.52f), 250), 0.18f);
	const Sexy::Color accentLit = Brighten(theAccent, 0.40f);

	const float wingSpan = 6.5f; // extends cleanly >= 6px left & right
	const float r = std::min(halfH, 5.0f);

	Sexy::Image* white = GetActiveWhiteTex();
	Sexy::Image* glow = GetActiveGlowTex();

	if (white != nullptr)
	{
		if (glow != nullptr)
		{
			g->SetDrawMode(Sexy::Graphics::DRAWMODE_ADDITIVE);
			TriBatcher glowBatch(g, glow);
			glowBatch.AddGlowSprite(cx, cy, halfW + wingSpan + 3.0f, halfH + 5.5f,
				PackTriColor(WithAlpha(LerpColor(goldMid, accentLit, 0.35f), ClampByte(RoundToInt(42.0f + 26.0f * pulse)))));
			glowBatch.Flush();
		}

		g->SetDrawMode(Sexy::Graphics::DRAWMODE_NORMAL);
		TriBatcher batch(g, white);

		// Soft contact shadow directly under the winged crest.
		ContourPoint shadPts[32];
		const int shadCount = BuildRoundedRectContour(cx - halfW, cy - halfH + 1.5f, static_cast<float>(theWidth), static_cast<float>(theHeight), r, shadPts);
		EmitRoundedFillVertGrad(batch, shadPts, shadCount, cy - halfH + 1.5f, static_cast<float>(theHeight),
			MakeColor(8, 5, 14, 118), MakeColor(8, 5, 14, 118), 1.6f);

		// Sculpted angled metallic gold side-wings extending left & right.
		for (int side = -1; side <= 1; side += 2)
		{
			const float s = static_cast<float>(side);
			const float rootX = cx + s * (halfW - 1.5f);

			// Lower secondary feather pinion (slightly tucked & deeper bronze-gold).
			const float loBaseY = cy + halfH * 0.25f;
			const float loTipX = cx + s * (halfW + wingSpan * 0.78f);
			const float loTipY = cy - halfH * 0.22f;
			const float loInY = cy + halfH * 0.72f;
			const float loOutY = cy + halfH * 0.08f;
			batch.AddTriFlat(rootX, loBaseY, PackTriColor(goldMid), loTipX, loTipY, PackTriColor(goldDeep), rootX, loInY, PackTriColor(goldDeep));
			batch.AddTriFlat(rootX, loOutY, PackTriColor(goldMid), loTipX, loTipY, PackTriColor(goldBright), rootX, loBaseY, PackTriColor(goldMid));
			EmitSegmentAA(batch, rootX, loOutY, loTipX, loTipY, 0.55f, inkBronze, inkBronze);
			EmitSegmentAA(batch, loTipX, loTipY, rootX, loInY, 0.55f, inkBronze, inkBronze);

			// Upper sweeping primary pinion extending full 6.5px past edge.
			const float upTopY = cy - halfH * 0.58f;
			const float upTipX = cx + s * (halfW + wingSpan);
			const float upTipY = cy - halfH * 0.92f;
			const float upLowY = cy + halfH * 0.22f;
			const float upRidgeY = cy - halfH * 0.24f;
			batch.AddTriFlat(rootX, upTopY, PackTriColor(goldBright), upTipX, upTipY, PackTriColor(goldBright), rootX, upRidgeY, PackTriColor(goldMid));
			batch.AddTriFlat(rootX, upRidgeY, PackTriColor(goldMid), upTipX, upTipY, PackTriColor(goldMid), rootX, upLowY, PackTriColor(goldDeep));
			EmitSegmentAA(batch, rootX, upTopY, upTipX, upTipY, 0.60f, inkBronze, inkBronze);
			EmitSegmentAA(batch, upTipX, upTipY, rootX, upLowY, 0.60f, inkBronze, inkBronze);
		}

		// Beveled dark royal obsidian-amethyst core.
		ContourPoint pts[32];
		const int count = BuildRoundedRectContour(cx - halfW, cy - halfH, static_cast<float>(theWidth), static_cast<float>(theHeight), r, pts);
		EmitRoundedFillVertGrad(batch, pts, count, cy - halfH, static_cast<float>(theHeight), coreTop, coreBot, 0.5f);

		// Crisp upper inner bevel glass highlight.
		if (theHeight >= 8 && theWidth >= 10)
		{
			ContourPoint glassPts[32];
			const float gh = std::max(2.0f, static_cast<float>(theHeight) * 0.42f);
			const int glassCount = BuildTopArcBandContour(cx - halfW + 1.0f, cy - halfH + 1.0f,
				static_cast<float>(theWidth) - 2.0f, static_cast<float>(theHeight) - 2.0f, std::max(0.0f, r - 1.0f), gh, glassPts);
			EmitRoundedFillVertGrad(batch, glassPts, glassCount, cy - halfH + 1.0f, gh,
				MakeColor(255, 245, 224, 62), MakeColor(255, 245, 224, 0), 0.15f);
		}

		// Double gold-prismatic rim around the obsidian core.
		EmitContourStroke(batch, pts, count, 0.95f, inkBronze);
		for (int i = 0; i < count; ++i)
		{
			const int j = (i + 1) % count;
			const float s0 = 0.5f + 0.5f * std::sin(static_cast<float>(i) * 0.45f - theTimeSec * 2.8f);
			const float s1 = 0.5f + 0.5f * std::sin(static_cast<float>(j) * 0.45f - theTimeSec * 2.8f);
			EmitSegmentAA(batch, pts[i].x, pts[i].y, pts[j].x, pts[j].y, 0.55f,
				LerpColor(goldMid, goldBright, s0), LerpColor(goldMid, goldBright, s1));
		}

		// Tiny left/right shoulder jewel rivets.
		EmitDiamond(batch, cx - halfW + 2.2f, cy, 1.55f, 1.55f, 0.0f, accentLit);
		EmitDiamond(batch, cx + halfW - 2.2f, cy, 1.55f, 1.55f, 0.0f, accentLit);

		// Top miniature crown pip perched on top-center edge.
		const float topY = cy - halfH;
		const float pX[5] = { cx - 4.4f, cx - 5.4f, cx, cx + 5.4f, cx + 4.4f };
		const float pY[5] = { topY + 0.8f, topY - 2.4f, topY - 4.8f, topY - 2.4f, topY + 0.8f };
		batch.AddTriFlat(pX[0], pY[0], PackTriColor(goldDeep), pX[1], pY[1], PackTriColor(goldBright), cx, topY - 0.8f, PackTriColor(goldMid));
		batch.AddTriFlat(cx, topY + 0.8f, PackTriColor(goldMid), pX[1], pY[1], PackTriColor(goldBright), pX[2], pY[2], PackTriColor(goldBright));
		batch.AddTriFlat(cx, topY + 0.8f, PackTriColor(goldMid), pX[2], pY[2], PackTriColor(goldBright), pX[3], pY[3], PackTriColor(goldMid));
		batch.AddTriFlat(pX[3], pY[3], PackTriColor(goldMid), pX[4], pY[4], PackTriColor(goldDeep), cx, topY + 0.8f, PackTriColor(goldDeep));
		for (int i = 0; i < 4; ++i)
			EmitSegmentAA(batch, pX[i], pY[i], pX[i + 1], pY[i + 1], 0.45f, inkBronze, inkBronze);
		EmitDiamond(batch, cx, topY - 1.4f, 1.45f, 1.75f, 0.0f, accentLit);
		batch.Flush();

		// Animated additive foil glint & crown sparkle.
		g->SetDrawMode(Sexy::Graphics::DRAWMODE_ADDITIVE);
		TriBatcher glintBatch(g, white);
		const float cyc = std::fmod(std::abs(theTimeSec * 0.55f), 2.0f);
		if (cyc < 0.72f)
		{
			const float gx = (cx - halfW + 2.0f) + (static_cast<float>(theWidth) - 4.0f) * (cyc / 0.72f);
			const float fade = std::sin((cyc / 0.72f) * kPi);
			EmitDiagonalSweepBand(glintBatch, gx + 2.2f, gx - 2.2f, 5.2f, cy - halfH + 1.2f, cy + halfH - 1.2f,
				WithAlpha(goldBright, ClampByte(RoundToInt(115.0f * fade))));
		}
		EmitTwinkleStar4(glintBatch, cx, topY - 4.8f, 2.2f + 1.5f * pulse, 0.6f, theTimeSec * 1.1f,
			WithAlpha(goldBright, ClampByte(RoundToInt(175.0f + 75.0f * pulse))));
		glintBatch.Flush();
		return;
	}

	// Pure-Graphics fallback.
	const int bx = RoundToInt(cx - halfW);
	const int by = RoundToInt(cy - halfH);
	FillRoundedRectScanlines(g, bx, by, theWidth, theHeight, RoundToInt(r), coreTop, coreBot);
	DrawRoundedBorderScanlines(g, bx, by, theWidth, theHeight, RoundToInt(r), goldMid);
	DrawStarGem(g, cx, cy - halfH - 1.5f, 3.2f, accentLit, goldDeep, true, pulse);
}

void DrawAstralHaloBack(
	Sexy::Graphics* g,
	float cx,
	float cy,
	float radiusX,
	float radiusY,
	const Sexy::Color& thePrimary,
	const Sexy::Color& theSecondary,
	float theTimeSec)
{
	if (g == nullptr || radiusX <= 1.0f || radiusY <= 1.0f)
		return;

	const float pad = std::max(radiusX, radiusY) + 38.0f;
	if (!RectIntersectsClip(g, cx - pad, cy - pad - 24.0f, pad * 2.0f, pad * 2.0f + 24.0f))
		return;

	Sexy::GraphicsStateGuard aGuard(*g);
	g->SetDrawMode(Sexy::Graphics::DRAWMODE_ADDITIVE);
	g->SetColorizeImages(false);
	g->SetLinearBlend(true);

	const float breath = 0.88f + 0.12f * std::sin(theTimeSec * 3.1f);
	const float rx = radiusX * breath;
	const float ry = radiusY * breath;
	Sexy::Image* white = GetActiveWhiteTex();
	Sexy::Image* glow = GetActiveGlowTex();

	if (white != nullptr)
	{
		// Soft luminous ground bloom under the astral circle.
		if (glow != nullptr)
		{
			TriBatcher glowBatch(g, glow);
			glowBatch.AddGlowSprite(cx, cy, rx * 1.28f, ry * 1.38f,
				PackTriColor(WithAlpha(thePrimary, 96)));
			glowBatch.AddGlowSprite(cx, cy, rx * 0.68f, ry * 0.72f,
				PackTriColor(WithAlpha(Brighten(theSecondary, 0.35f), 84)));
			glowBatch.Flush();
		}

		TriBatcher batch(g, white);

		// 1. Outer segmented rune arc ring (6 sweeping clockwise arcs + rune diamond pips in gaps).
		constexpr int kArcCount = 6;
		constexpr int kArcSubSegs = 6;
		const float outerRot = theTimeSec * 0.65f;
		const float arcSpan = (kTwoPi / static_cast<float>(kArcCount)) * 0.72f;
		const Sexy::Color outerGlowCol = ScaleAlpha(thePrimary, 0.38f);
		const Sexy::Color outerCoreCol = Brighten(thePrimary, 0.42f);

		for (int a = 0; a < kArcCount; ++a)
		{
			const float startA = outerRot + (static_cast<float>(a) * kTwoPi) / static_cast<float>(kArcCount);
			for (int s = 0; s < kArcSubSegs; ++s)
			{
				const float t0 = static_cast<float>(s) / static_cast<float>(kArcSubSegs);
				const float t1 = static_cast<float>(s + 1) / static_cast<float>(kArcSubSegs);
				const float ang0 = startA + arcSpan * t0;
				const float ang1 = startA + arcSpan * t1;
				const float env0 = std::sin(t0 * kPi);
				const float env1 = std::sin(t1 * kPi);
				const float x0 = cx + std::cos(ang0) * rx;
				const float y0 = cy + std::sin(ang0) * ry;
				const float x1 = cx + std::cos(ang1) * rx;
				const float y1 = cy + std::sin(ang1) * ry;

				EmitSegmentAA(batch, x0, y0, x1, y1, 2.2f * (0.4f + 0.6f * env0),
					ScaleAlpha(outerGlowCol, 0.35f + 0.65f * env0), ScaleAlpha(outerGlowCol, 0.35f + 0.65f * env1));
				EmitSegmentAA(batch, x0, y0, x1, y1, 0.85f * (0.35f + 0.65f * env0),
					ScaleAlpha(outerCoreCol, env0), ScaleAlpha(outerCoreCol, env1));
			}

			// Floating rune pip nestled inside each gap between outer arcs.
			const float gapAng = startA + arcSpan + (kTwoPi / static_cast<float>(kArcCount) - arcSpan) * 0.5f;
			const float px = cx + std::cos(gapAng) * rx;
			const float py = cy + std::sin(gapAng) * ry;
			EmitDiamond(batch, px, py, 2.7f, 2.1f, gapAng, Brighten(theSecondary, 0.45f));
		}

		// 2. Counter-rotating inner radiant core ring + 8 geometric rune ticks.
		const float innerRot = -theTimeSec * 1.05f;
		const float irx = rx * 0.72f;
		const float iry = ry * 0.72f;
		EmitEllipseRibbon(batch, cx, cy, irx, iry, innerRot, 1.5f, 2.2f, ScaleAlpha(theSecondary, 0.32f), 0.45f);
		EmitEllipseRibbon(batch, cx, cy, irx, iry, innerRot, 0.55f, 0.7f, Brighten(theSecondary, 0.45f), 0.30f);

		constexpr int kTicks = 8;
		for (int i = 0; i < kTicks; ++i)
		{
			const float ta = innerRot + (static_cast<float>(i) * kTwoPi) / static_cast<float>(kTicks);
			const float tx0 = cx + std::cos(ta) * (irx * 0.80f);
			const float ty0 = cy + std::sin(ta) * (iry * 0.80f);
			const float tx1 = cx + std::cos(ta) * (irx * 1.12f);
			const float ty1 = cy + std::sin(ta) * (iry * 1.12f);
			EmitSegmentAA(batch, tx0, ty0, tx1, ty1, (i % 2 == 0) ? 0.95f : 0.65f,
				ScaleAlpha(Brighten(theSecondary, 0.5f), 0.85f), ScaleAlpha(thePrimary, 0.25f));
		}

		// 3. Soft inner radiant core disc + harmonic twinkle.
		EmitDiscFan(batch, cx, cy, irx * 0.42f, iry * 0.42f, 16,
			WithAlpha(Brighten(theSecondary, 0.62f), 92), WithAlpha(thePrimary, 0), 1.8f);

		// 4. Deterministic rising elemental embers/sparkles looping upward from ring edge.
		constexpr int kEmbers = 7;
		for (int i = 0; i < kEmbers; ++i)
		{
			const float fi = static_cast<float>(i);
			const float speed = 0.42f + 0.055f * static_cast<float>(i % 3);
			const float life = std::fmod(std::abs(theTimeSec * speed + fi * 0.143f), 1.0f);
			const float spawnAng = fi * 2.39996323f + theTimeSec * 0.32f;
			const float swayX = std::sin(life * kTwoPi + fi * 1.7f) * 3.8f;
			const float ex = cx + std::cos(spawnAng) * (rx * 0.82f) + swayX;
			const float ey = cy + std::sin(spawnAng) * (ry * 0.82f) - life * (20.0f + 12.0f * static_cast<float>(i % 2));
			const float fade = std::sin(life * kPi);
			const Sexy::Color eCol = (i % 2 == 0) ? Brighten(thePrimary, 0.52f) : Brighten(theSecondary, 0.52f);
			EmitTwinkleStar4(batch, ex, ey, (2.2f + 1.8f * fade), 0.65f * fade,
				theTimeSec * 1.8f + fi, ScaleAlpha(eCol, 0.88f * fade));
		}
		batch.Flush();
		return;
	}

	DrawRadiantRing(g, cx, cy, rx, ry, theTimeSec * 0.65f, WithAlpha(thePrimary, 195), 4, 1.8f);
	DrawRadiantRing(g, cx, cy, rx * 0.72f, ry * 0.72f, -theTimeSec * 1.05f, WithAlpha(theSecondary, 175), 3, 1.2f);
}

void DrawOrbitingMythicRelics(
	Sexy::Graphics* g,
	float cx,
	float cy,
	float rx,
	float ry,
	int theCount,
	const Sexy::Color& thePrimary,
	const Sexy::Color& theCore,
	float theTimeSec,
	bool theFrontPass)
{
	if (g == nullptr || theCount <= 0 || rx <= 0.5f || ry <= 0.5f)
		return;

	const float pad = std::max(rx, ry) + 22.0f;
	if (!RectIntersectsClip(g, cx - pad, cy - pad, pad * 2.0f, pad * 2.0f))
		return;

	const int count = std::clamp(theCount, 1, 12);
	Sexy::GraphicsStateGuard aGuard(*g);
	g->SetColorizeImages(false);
	g->SetLinearBlend(true);

	Sexy::Image* white = GetActiveWhiteTex();
	Sexy::Image* glow = GetActiveGlowTex();

	if (white != nullptr)
	{
		// Pass 1: luminous comet trail tails & additive bloom halos.
		g->SetDrawMode(Sexy::Graphics::DRAWMODE_ADDITIVE);
		{
			TriBatcher trailBatch(g, white);
			for (int i = 0; i < count; ++i)
			{
				const float ang = theTimeSec * 2.15f + (kTwoPi * static_cast<float>(i)) / static_cast<float>(count);
				const float depth = std::sin(ang);
				if ((depth >= 0.0f) != theFrontPass)
					continue;

				const float depth01 = (depth + 1.0f) * 0.5f;
				const float sc = 0.70f + 0.44f * depth01;
				const float alpha01 = 0.58f + 0.42f * depth01;

				constexpr int kTrailSteps = 6;
				for (int s = 0; s < kTrailSteps; ++s)
				{
					const float a0 = ang - 0.115f * static_cast<float>(s);
					const float a1 = ang - 0.115f * static_cast<float>(s + 1);
					const float x0 = cx + std::cos(a0) * rx;
					const float y0 = cy + std::sin(a0) * ry;
					const float x1 = cx + std::cos(a1) * rx;
					const float y1 = cy + std::sin(a1) * ry;
					const float f0 = 1.0f - static_cast<float>(s) / static_cast<float>(kTrailSteps);
					const float f1 = 1.0f - static_cast<float>(s + 1) / static_cast<float>(kTrailSteps);
					EmitSegmentAA(trailBatch, x0, y0, x1, y1, 2.0f * sc * f0,
						ScaleAlpha(Brighten(thePrimary, 0.35f), 0.75f * alpha01 * f0),
						ScaleAlpha(thePrimary, 0.75f * alpha01 * f1));
				}
			}
			trailBatch.Flush();
		}

		if (glow != nullptr)
		{
			TriBatcher glowBatch(g, glow);
			for (int i = 0; i < count; ++i)
			{
				const float ang = theTimeSec * 2.15f + (kTwoPi * static_cast<float>(i)) / static_cast<float>(count);
				const float depth = std::sin(ang);
				if ((depth >= 0.0f) != theFrontPass)
					continue;
				const float depth01 = (depth + 1.0f) * 0.5f;
				const float sc = 0.70f + 0.44f * depth01;
				const float ox = cx + std::cos(ang) * rx;
				const float oy = cy + std::sin(ang) * ry;
				glowBatch.AddGlowSprite(ox, oy, 10.5f * sc, 10.5f * sc,
					PackTriColor(WithAlpha(thePrimary, ClampByte(RoundToInt(95.0f + 65.0f * depth01)))));
			}
			glowBatch.Flush();
		}

		// Pass 2: crisp sculpted faceted mythic satellite gems.
		g->SetDrawMode(Sexy::Graphics::DRAWMODE_NORMAL);
		{
			TriBatcher gemBatch(g, white);
			const Sexy::Color rimInk = Deepen(thePrimary, 0.68f);
			for (int i = 0; i < count; ++i)
			{
				const float ang = theTimeSec * 2.15f + (kTwoPi * static_cast<float>(i)) / static_cast<float>(count);
				const float depth = std::sin(ang);
				if ((depth >= 0.0f) != theFrontPass)
					continue;

				const float depth01 = (depth + 1.0f) * 0.5f;
				const float sc = 0.70f + 0.44f * depth01;
				const float alpha01 = 0.64f + 0.36f * depth01;
				const float ox = cx + std::cos(ang) * rx;
				const float oy = cy + std::sin(ang) * ry;
				const float spin = theTimeSec * 2.8f + static_cast<float>(i) * 1.1f;

				EmitDiamond(gemBatch, ox, oy, 4.7f * sc, 5.9f * sc, spin * 0.25f, ScaleAlpha(rimInk, alpha01));
				EmitDiamond(gemBatch, ox, oy, 3.6f * sc, 4.7f * sc, spin * 0.25f, ScaleAlpha(thePrimary, alpha01));
				EmitDiamond(gemBatch, ox, oy, 1.85f * sc, 2.5f * sc, spin * 0.25f, ScaleAlpha(Brighten(theCore, 0.45f), alpha01));
			}
			gemBatch.Flush();
		}

		// Pass 3: crisp front sparkle twinkle glints.
		g->SetDrawMode(Sexy::Graphics::DRAWMODE_ADDITIVE);
		{
			TriBatcher sparkBatch(g, white);
			for (int i = 0; i < count; ++i)
			{
				const float ang = theTimeSec * 2.15f + (kTwoPi * static_cast<float>(i)) / static_cast<float>(count);
				const float depth = std::sin(ang);
				if ((depth >= 0.0f) != theFrontPass)
					continue;
				const float depth01 = (depth + 1.0f) * 0.5f;
				const float sc = 0.70f + 0.44f * depth01;
				const float ox = cx + std::cos(ang) * rx;
				const float oy = cy + std::sin(ang) * ry;
				const float twinkle = 0.6f + 0.4f * std::sin(theTimeSec * 6.5f + static_cast<float>(i) * 2.1f);
				EmitTwinkleStar4(sparkBatch, ox, oy, (theFrontPass ? 5.6f : 3.8f) * sc * twinkle, 1.1f * sc,
					theTimeSec * 1.5f + static_cast<float>(i), WithAlpha(Brighten(theCore, 0.7f), ClampByte(RoundToInt((theFrontPass ? 225.0f : 145.0f) * twinkle))));
			}
			sparkBatch.Flush();
		}
		return;
	}

	// Pure-Graphics fallback.
	for (int i = 0; i < count; ++i)
	{
		const float ang = theTimeSec * 2.15f + (kTwoPi * static_cast<float>(i)) / static_cast<float>(count);
		const float depth = std::sin(ang);
		if ((depth >= 0.0f) != theFrontPass)
			continue;
		const float depth01 = (depth + 1.0f) * 0.5f;
		DrawStarGem(g, cx + std::cos(ang) * rx, cy + std::sin(ang) * ry,
			3.2f + 2.0f * depth01, theCore, thePrimary, true, depth01);
	}
}

void DrawLightBeam(
	Sexy::Graphics* g,
	float theCx,
	float theBottomY,
	float theWidth,
	float theHeight,
	float theAlpha01,
	const Sexy::Color& theColor)
{
	if (g == nullptr || theWidth <= 0.5f || theHeight <= 1.0f || theAlpha01 <= 0.004f || theColor.mAlpha <= 0)
		return;

	const float a = Clamp01(theAlpha01);
	if (!RectIntersectsClip(g, theCx - theWidth, theBottomY - theHeight - 8.0f,
			theWidth * 2.0f, theHeight + theWidth * 0.6f + 16.0f))
		return;

	Sexy::GraphicsStateGuard aGuard(*g);
	g->SetDrawMode(Sexy::Graphics::DRAWMODE_ADDITIVE);
	g->SetColorizeImages(false);
	g->SetLinearBlend(true);

	Sexy::Image* white = GetActiveWhiteTex();
	Sexy::Image* glow = GetActiveGlowTex();

	if (white != nullptr)
	{
		{
			TriBatcher batch(g, white);
			// 1. Wide dreamy outer halo curtain.
			EmitLightCurtain(batch, theCx, theBottomY, theWidth * 1.48f, theWidth * 1.08f, theHeight, theColor, a * 0.28f);
			// 2. Luminous core shaft.
			EmitLightCurtain(batch, theCx, theBottomY, theWidth * 0.72f, theWidth * 0.48f, theHeight * 0.96f,
				Brighten(theColor, 0.30f), a * 0.58f);
			// 3. Delicate ivory inner soul filament.
			EmitLightCurtain(batch, theCx, theBottomY, theWidth * 0.24f, theWidth * 0.14f, theHeight * 0.88f,
				Brighten(theColor, 0.78f), a * 0.82f);
		}

		// Ground pool of celestial light.
		if (glow != nullptr)
		{
			TriBatcher glowBatch(g, glow);
			glowBatch.AddGlowSprite(theCx, theBottomY, theWidth * 0.82f, theWidth * 0.26f,
				PackTriColor(ScaleAlpha(Brighten(theColor, 0.38f), a * 0.72f)));
			glowBatch.AddGlowSprite(theCx, theBottomY - 4.0f, theWidth * 0.42f, theWidth * 0.14f,
				PackTriColor(ScaleAlpha(Brighten(theColor, 0.75f), a * 0.85f)));
		}
		return;
	}

	// Pure-Graphics layered fallback.
	const int layers = 4;
	for (int i = 0; i < layers; ++i)
	{
		const float frac = static_cast<float>(i + 1) / static_cast<float>(layers);
		const int lw = std::max(1, RoundToInt(theWidth * frac));
		const int la = ClampByte(static_cast<int>(static_cast<float>(theColor.mAlpha) * a * (1.0f - frac * 0.55f) * 0.32f));
		g->SetColor(WithAlpha(Brighten(theColor, (1.0f - frac) * 0.6f), la));
		g->FillRect(RoundToInt(theCx) - lw / 2, RoundToInt(theBottomY - theHeight), lw, RoundToInt(theHeight));
	}
}

void DrawSkillIcon(
	Sexy::Graphics* g,
	int theSkillIndex,
	float theCx,
	float theCy,
	float theRadius,
	float thePhase,
	bool theReady)
{
	if (g == nullptr || theRadius <= 1.0f)
		return;

	const float r = theRadius;
	const float pad = r * 1.75f;
	if (!RectIntersectsClip(g, theCx - pad, theCy - pad, pad * 2.0f, pad * 2.0f))
		return;

	Sexy::GraphicsStateGuard aGuard(*g);
	g->SetColorizeImages(false);
	g->SetLinearBlend(true);

	const float breath = theReady ? (0.5f + 0.5f * std::sin(thePhase * 2.8f)) : 0.0f;

	// Case 3 reuses DrawHeroCrown directly, scaled cleanly to fit inside theRadius
	// (crown bounds span +-14.4*s horizontally and [-18.7*s, +11.2*s] vertically incl. bob).
	if (theSkillIndex == 3)
	{
		Sexy::Image* glow = GetActiveGlowTex();
		if (theReady && glow != nullptr && RectFullyInsideClip(g, theCx - pad, theCy - pad, pad * 2.0f, pad * 2.0f))
		{
			g->SetDrawMode(Sexy::Graphics::DRAWMODE_ADDITIVE);
			TriBatcher glowBatch(g, glow);
			glowBatch.AddGlowSprite(theCx, theCy, r * (1.42f + 0.14f * breath), r * (1.36f + 0.14f * breath),
				PackTriColor(MakeColor(255, 206, 82, static_cast<int>(84.0f + 42.0f * breath))));
			glowBatch.AddGlowSprite(theCx, theCy - r * 0.14f, r * 0.80f, r * 0.72f,
				PackTriColor(MakeColor(255, 242, 180, static_cast<int>(54.0f + 26.0f * breath))));
			glowBatch.Flush();
			g->SetDrawMode(Sexy::Graphics::DRAWMODE_NORMAL);
		}
		const Sexy::Color crownGold = StyleIconColor(Sexy::Color(255, 224, 102, 255), theReady);
		const Sexy::Color crownGem = StyleIconColor(Sexy::Color(110, 245, 255, 255), theReady);
		DrawHeroCrown(g, theCx, theCy + r * 0.18f, r * 0.060f, theReady ? thePhase : 0.0f, crownGold, crownGem);
		return;
	}

	Sexy::Image* white = GetActiveWhiteTex();
	Sexy::Image* glow = GetActiveGlowTex();

	if (white != nullptr && RectFullyInsideClip(g, theCx - pad, theCy - pad, pad * 2.0f, pad * 2.0f))
	{
		switch (theSkillIndex)
		{
		case 0: // Sun Surge: golden bloom + 8 slowly rotating rays + warm sun disc + pale specular highlight
		{
			if (theReady && glow != nullptr)
			{
				g->SetDrawMode(Sexy::Graphics::DRAWMODE_ADDITIVE);
				TriBatcher glowBatch(g, glow);
				glowBatch.AddGlowSprite(theCx, theCy, r * (1.46f + 0.14f * breath), r * (1.46f + 0.14f * breath),
					PackTriColor(MakeColor(255, 194, 64, static_cast<int>(92.0f + 44.0f * breath))));
				glowBatch.AddGlowSprite(theCx, theCy, r * 0.94f, r * 0.94f,
					PackTriColor(MakeColor(255, 242, 156, static_cast<int>(64.0f + 28.0f * breath))));
				glowBatch.Flush();
			}

			g->SetDrawMode(Sexy::Graphics::DRAWMODE_NORMAL);
			TriBatcher batch(g, white);

			const float rot = (theReady ? thePhase : 0.0f) * 0.4f;
			const Sexy::Color rayBase = StyleIconColor(Sexy::Color(248, 146, 26, 255), theReady);
			const Sexy::Color rayTip = StyleIconColor(Sexy::Color(255, 232, 108, 255), theReady);
			const Sexy::Color rayRidge = StyleIconColor(Sexy::Color(255, 248, 178, 255), theReady);
			const Sexy::Color rayOutline = StyleIconOutline(Sexy::Color(168, 86, 12, 185), theReady);

			// 8 slowly rotating faceted triangular rays (alternating primary & delicate secondary).
			for (int i = 0; i < 8; ++i)
			{
				const bool major = (i % 2 == 0);
				const float ang = rot + static_cast<float>(i) * (kTwoPi / 8.0f);
				const float halfAng = major ? 0.21f : 0.15f;
				const float baseR = r * 0.42f;
				const float tipR = r * (major ? (0.97f + 0.04f * breath) : (0.83f + 0.03f * breath));

				const float lx = theCx + std::cos(ang - halfAng) * baseR;
				const float ly = theCy + std::sin(ang - halfAng) * baseR;
				const float rxp = theCx + std::cos(ang + halfAng) * baseR;
				const float ryp = theCy + std::sin(ang + halfAng) * baseR;
				const float mx = theCx + std::cos(ang) * (baseR * 0.96f);
				const float my = theCy + std::sin(ang) * (baseR * 0.96f);
				const float tx = theCx + std::cos(ang) * tipR;
				const float ty = theCy + std::sin(ang) * tipR;

				// Subtle dark warm edge for crisp contrast on bright panels.
				const float edgeW = std::max(0.35f, r * 0.032f);
				EmitSegmentAA(batch, lx, ly, tx, ty, edgeW, rayOutline, ScaleAlpha(rayOutline, 0.55f));
				EmitSegmentAA(batch, rxp, ryp, tx, ty, edgeW, rayOutline, ScaleAlpha(rayOutline, 0.55f));

				// Two faceted halves per ray catching warm directional sunlight.
				batch.AddTriFlat(mx, my, PackTriColor(rayRidge), lx, ly, PackTriColor(rayBase), tx, ty, PackTriColor(rayTip));
				batch.AddTriFlat(mx, my, PackTriColor(rayRidge), tx, ty, PackTriColor(rayTip), rxp, ryp, PackTriColor(Deepen(rayBase, 0.12f)));
			}

			// Warm golden-orange sun disc with subtle bronze rim.
			const float discR = r * 0.47f;
			EmitDiscRing(batch, theCx, theCy, discR * 0.90f, discR * 1.07f, 20, rayOutline, 0.55f);
			EmitDiscFan(batch, theCx, theCy, discR, discR, 20,
				StyleIconColor(Sexy::Color(255, 240, 146, 255), theReady),
				StyleIconColor(Sexy::Color(246, 152, 30, 255), theReady),
				0.5f);

			// Bright pale-yellow specular core highlight.
			EmitDiscFan(batch, theCx - r * 0.11f, theCy - r * 0.12f, discR * 0.46f, discR * 0.34f, 12,
				StyleIconColor(Sexy::Color(255, 254, 224, 238), theReady),
				ScaleAlpha(StyleIconColor(Sexy::Color(255, 244, 176, 170), theReady), 0.35f),
				0.65f);

			if (theReady)
			{
				batch.Flush();
				g->SetDrawMode(Sexy::Graphics::DRAWMODE_ADDITIVE);
				const float glintR = r * (0.24f + 0.08f * breath);
				EmitTwinkleStar4(batch, theCx - r * 0.12f, theCy - r * 0.13f, glintR, glintR * 0.28f,
					thePhase * 0.6f, MakeColor(255, 254, 230, static_cast<int>(190.0f + 55.0f * breath)));
			}
			batch.Flush();
			break;
		}
		case 1: // Absolute Zero: ice-cyan bloom + 6-arm crystalline snowflake + V-barbs at 60% + center diamond
		{
			if (theReady && glow != nullptr)
			{
				g->SetDrawMode(Sexy::Graphics::DRAWMODE_ADDITIVE);
				TriBatcher glowBatch(g, glow);
				glowBatch.AddGlowSprite(theCx, theCy, r * (1.44f + 0.14f * breath), r * (1.44f + 0.14f * breath),
					PackTriColor(MakeColor(96, 212, 255, static_cast<int>(90.0f + 44.0f * breath))));
				glowBatch.AddGlowSprite(theCx, theCy, r * 0.86f, r * 0.86f,
					PackTriColor(MakeColor(214, 248, 255, static_cast<int>(64.0f + 28.0f * breath))));
				glowBatch.Flush();
			}

			g->SetDrawMode(Sexy::Graphics::DRAWMODE_NORMAL);
			TriBatcher batch(g, white);

			const float rot = -kHalfPi + (theReady ? (thePhase * 0.12f) : 0.0f);
			const float armLen = r * 0.94f;
			const float halfW = std::max(0.55f, r * 0.082f);
			const float barbStart = r * 0.564f; // 60% of 0.94r
			const float barbLen = r * 0.30f;
			const float webR = r * 0.34f;

			const Sexy::Color shadowCol = StyleIconOutline(Sexy::Color(14, 52, 88, 128), theReady);
			const Sexy::Color armCore = StyleIconColor(Sexy::Color(126, 220, 255, 255), theReady);
			const Sexy::Color armTip = StyleIconColor(Sexy::Color(238, 252, 255, 255), theReady);
			const Sexy::Color webCol = StyleIconColor(Sexy::Color(152, 232, 255, 185), theReady);

			// Subtle under-shadow for crisp contrast against light/frosted surfaces.
			for (int i = 0; i < 6; ++i)
			{
				const float a = rot + static_cast<float>(i) * (kTwoPi / 6.0f);
				const float dx = std::cos(a), dy = std::sin(a);
				const float sx = theCx, sy = theCy + r * 0.06f;
				EmitSegmentAA(batch, sx, sy, sx + dx * armLen, sy + dy * armLen, halfW * 1.15f, shadowCol, ScaleAlpha(shadowCol, 0.5f));
			}

			// Delicate hexagonal frost-web connecting the 6 arms.
			for (int i = 0; i < 6; ++i)
			{
				const float a0 = rot + static_cast<float>(i) * (kTwoPi / 6.0f);
				const float a1 = rot + static_cast<float>((i + 1) % 6) * (kTwoPi / 6.0f);
				EmitSegmentAA(batch,
					theCx + std::cos(a0) * webR, theCy + std::sin(a0) * webR,
					theCx + std::cos(a1) * webR, theCy + std::sin(a1) * webR,
					std::max(0.35f, halfW * 0.44f), webCol, webCol);
			}

			// 6 symmetrical crystalline arms + V-barbs at 60% radius + tiny tip crystals.
			for (int i = 0; i < 6; ++i)
			{
				const float a = rot + static_cast<float>(i) * (kTwoPi / 6.0f);
				const float dx = std::cos(a), dy = std::sin(a);
				const float ex = theCx + dx * armLen;
				const float ey = theCy + dy * armLen;
				EmitSegmentAA(batch, theCx, theCy, ex, ey, halfW, armCore, armTip);

				const float bx = theCx + dx * barbStart;
				const float by = theCy + dy * barbStart;
				const float blA = a + 0.86f;
				const float brA = a - 0.86f;
				EmitSegmentAA(batch, bx, by, bx + std::cos(blA) * barbLen, by + std::sin(blA) * barbLen,
					halfW * 0.72f, armCore, armTip);
				EmitSegmentAA(batch, bx, by, bx + std::cos(brA) * barbLen, by + std::sin(brA) * barbLen,
					halfW * 0.72f, armCore, armTip);

				EmitDiamond(batch, ex, ey, r * 0.078f, r * 0.105f, a + kHalfPi, armTip);
			}

			// Central bright white-cyan diamond crystal.
			EmitDiamond(batch, theCx, theCy, r * 0.25f, r * 0.30f, 0.0f,
				StyleIconColor(Sexy::Color(168, 240, 255, 255), theReady));
			EmitDiamond(batch, theCx, theCy, r * 0.14f, r * 0.19f, 0.0f,
				StyleIconColor(Sexy::Color(244, 254, 255, 255), theReady));

			if (theReady)
			{
				batch.Flush();
				g->SetDrawMode(Sexy::Graphics::DRAWMODE_ADDITIVE);
				const float glintR = r * (0.28f + 0.10f * breath);
				EmitTwinkleStar4(batch, theCx, theCy, glintR, glintR * 0.25f,
					thePhase * 0.4f, MakeColor(238, 254, 255, static_cast<int>(180.0f + 62.0f * breath)));
			}
			batch.Flush();
			break;
		}
		case 2: // Overdrive: amber bloom + stylized double-angled golden bolt + ivory core + 2 orbiting sparks
		{
			if (theReady && glow != nullptr)
			{
				g->SetDrawMode(Sexy::Graphics::DRAWMODE_ADDITIVE);
				TriBatcher glowBatch(g, glow);
				glowBatch.AddGlowSprite(theCx, theCy, r * (1.48f + 0.14f * breath), r * (1.48f + 0.14f * breath),
					PackTriColor(MakeColor(255, 168, 42, static_cast<int>(94.0f + 46.0f * breath))));
				glowBatch.AddGlowSprite(theCx, theCy, r * 0.90f, r * 0.90f,
					PackTriColor(MakeColor(255, 240, 148, static_cast<int>(70.0f + 32.0f * breath))));
				glowBatch.Flush();
			}

			g->SetDrawMode(Sexy::Graphics::DRAWMODE_NORMAL);
			TriBatcher batch(g, white);

			// Crisp dark-bronze outer rim hugging all 6 bolt edges for high legibility.
			const Sexy::Color boltRim = StyleIconOutline(Sexy::Color(124, 56, 8, 224), theReady);
			const float rimW = std::max(0.55f, r * 0.068f);
			const float bx[6] = {
				theCx + 0.28f * r, theCx + 0.08f * r, theCx + 0.56f * r,
				theCx - 0.30f * r, theCx - 0.04f * r, theCx - 0.54f * r
			};
			const float by[6] = {
				theCy - 0.94f * r, theCy - 0.10f * r, theCy - 0.10f * r,
				theCy + 0.94f * r, theCy + 0.06f * r, theCy + 0.06f * r
			};
			// Soft drop shadow offset downward.
			const Sexy::Color boltShadow = StyleIconOutline(Sexy::Color(20, 12, 6, 120), theReady);
			EmitBoltPolygon(batch, theCx, theCy + r * 0.07f, r * 1.01f, boltShadow, boltShadow, boltShadow, false);

			for (int i = 0; i < 6; ++i)
			{
				const int j = (i + 1) % 6;
				EmitSegmentAA(batch, bx[i], by[i], bx[j], by[j], rimW, boltRim, boltRim);
			}

			// Main shaded double-angled golden lightning bolt.
			EmitBoltPolygon(batch, theCx, theCy, r,
				StyleIconColor(Sexy::Color(255, 238, 108, 255), theReady),
				StyleIconColor(Sexy::Color(255, 190, 38, 255), theReady),
				StyleIconColor(Sexy::Color(246, 128, 18, 255), theReady));

			// Luminous ivory inner core.
			EmitBoltPolygon(batch, theCx, theCy - r * 0.01f, r * 0.56f,
				StyleIconColor(Sexy::Color(255, 254, 232, 250), theReady),
				StyleIconColor(Sexy::Color(255, 246, 192, 240), theReady),
				StyleIconColor(Sexy::Color(255, 224, 126, 220), theReady));

			// 2 tiny orbiting spark diamonds when ready.
			if (theReady)
			{
				batch.Flush();
				g->SetDrawMode(Sexy::Graphics::DRAWMODE_ADDITIVE);
				const float orbitA = thePhase * 2.15f;
				const float sx0 = theCx + std::cos(orbitA) * r * 0.84f;
				const float sy0 = theCy + std::sin(orbitA) * r * 0.62f;
				const float sx1 = theCx + std::cos(orbitA + kPi) * r * 0.84f;
				const float sy1 = theCy + std::sin(orbitA + kPi) * r * 0.62f;

				if (glow != nullptr)
				{
					TriBatcher sparkGlow(g, glow);
					const uint32_t gCol = PackTriColor(MakeColor(255, 232, 132, 165));
					sparkGlow.AddGlowSprite(sx0, sy0, r * 0.34f, r * 0.34f, gCol);
					sparkGlow.AddGlowSprite(sx1, sy1, r * 0.30f, r * 0.30f, gCol);
					sparkGlow.Flush();
				}

				EmitDiamond(batch, sx0, sy0, r * 0.11f, r * 0.17f, orbitA * 0.5f, Sexy::Color(255, 250, 206, 248));
				EmitDiamond(batch, sx1, sy1, r * 0.095f, r * 0.145f, -orbitA * 0.5f, Sexy::Color(255, 226, 124, 235));
			}
			batch.Flush();
			break;
		}
		default:
			DrawStarGem(g, theCx, theCy, r * 0.78f,
				StyleIconColor(Sexy::Color(255, 224, 112, 255), theReady),
				StyleIconOutline(Sexy::Color(148, 98, 22, 255), theReady),
				true, theReady ? breath : 0.0f);
			break;
		}
		return;
	}

	// Pure-Graphics clip-safe fallback for partially clipped or software targets.
	g->SetDrawMode(Sexy::Graphics::DRAWMODE_NORMAL);
	switch (theSkillIndex)
	{
	case 0:
	{
		const Sexy::Color rayCol = StyleIconColor(Sexy::Color(255, 212, 76, 255), theReady);
		const float rot = (theReady ? thePhase : 0.0f) * 0.4f;
		g->SetColor(rayCol);
		for (int i = 0; i < 8; ++i)
		{
			const float ang = rot + static_cast<float>(i) * (kTwoPi / 8.0f);
			const float len = r * ((i % 2 == 0) ? 0.96f : 0.80f);
			g->DrawLine(RoundToInt(theCx), RoundToInt(theCy),
				RoundToInt(theCx + std::cos(ang) * len), RoundToInt(theCy + std::sin(ang) * len));
		}
		const int dr = std::max(2, RoundToInt(r * 0.44f));
		g->SetColor(StyleIconColor(Sexy::Color(246, 152, 30, 255), theReady));
		g->FillRect(RoundToInt(theCx) - dr, RoundToInt(theCy) - dr, dr * 2, dr * 2);
		g->SetColor(StyleIconColor(Sexy::Color(255, 252, 210, 255), theReady));
		g->FillRect(RoundToInt(theCx) - dr / 2, RoundToInt(theCy) - dr / 2, std::max(2, dr), std::max(2, dr));
		break;
	}
	case 1:
	{
		const Sexy::Color iceCol = StyleIconColor(Sexy::Color(156, 232, 255, 255), theReady);
		const float rot = -kHalfPi + (theReady ? (thePhase * 0.12f) : 0.0f);
		g->SetColor(iceCol);
		for (int i = 0; i < 6; ++i)
		{
			const float a = rot + static_cast<float>(i) * (kTwoPi / 6.0f);
			const float dx = std::cos(a), dy = std::sin(a);
			g->DrawLine(RoundToInt(theCx), RoundToInt(theCy),
				RoundToInt(theCx + dx * r * 0.92f), RoundToInt(theCy + dy * r * 0.92f));
			const float bx = theCx + dx * r * 0.56f;
			const float by = theCy + dy * r * 0.56f;
			g->DrawLine(RoundToInt(bx), RoundToInt(by),
				RoundToInt(bx + std::cos(a + 0.86f) * r * 0.28f), RoundToInt(by + std::sin(a + 0.86f) * r * 0.28f));
			g->DrawLine(RoundToInt(bx), RoundToInt(by),
				RoundToInt(bx + std::cos(a - 0.86f) * r * 0.28f), RoundToInt(by + std::sin(a - 0.86f) * r * 0.28f));
		}
		g->SetColor(StyleIconColor(Sexy::Color(240, 254, 255, 255), theReady));
		g->FillRect(RoundToInt(theCx) - 2, RoundToInt(theCy) - 2, 4, 4);
		break;
	}
	case 2:
	{
		g->SetColor(StyleIconColor(Sexy::Color(255, 204, 52, 255), theReady));
		g->DrawLine(RoundToInt(theCx + 0.26f * r), RoundToInt(theCy - 0.92f * r),
			RoundToInt(theCx - 0.52f * r), RoundToInt(theCy + 0.06f * r));
		g->DrawLine(RoundToInt(theCx - 0.52f * r), RoundToInt(theCy + 0.06f * r),
			RoundToInt(theCx + 0.06f * r), RoundToInt(theCy + 0.06f * r));
		g->DrawLine(RoundToInt(theCx + 0.06f * r), RoundToInt(theCy + 0.06f * r),
			RoundToInt(theCx - 0.28f * r), RoundToInt(theCy + 0.92f * r));
		g->DrawLine(RoundToInt(theCx - 0.28f * r), RoundToInt(theCy + 0.92f * r),
			RoundToInt(theCx + 0.54f * r), RoundToInt(theCy - 0.10f * r));
		g->DrawLine(RoundToInt(theCx + 0.54f * r), RoundToInt(theCy - 0.10f * r),
			RoundToInt(theCx - 0.04f * r), RoundToInt(theCy - 0.10f * r));
		g->DrawLine(RoundToInt(theCx - 0.04f * r), RoundToInt(theCy - 0.10f * r),
			RoundToInt(theCx + 0.26f * r), RoundToInt(theCy - 0.92f * r));
		break;
	}
	default:
		DrawStarGem(g, theCx, theCy, r * 0.78f,
			StyleIconColor(Sexy::Color(255, 224, 112, 255), theReady),
			StyleIconOutline(Sexy::Color(148, 98, 22, 255), theReady),
			true, theReady ? breath : 0.0f);
		break;
	}
}

void DrawCodexBookIcon(
	Sexy::Graphics* g,
	float theCx,
	float theCy,
	float theRadius,
	float thePhase)
{
	if (g == nullptr || theRadius <= 1.0f)
		return;

	const float r = theRadius;
	const float pad = r * 1.65f;
	if (!RectIntersectsClip(g, theCx - pad, theCy - pad, pad * 2.0f, pad * 2.0f))
		return;

	Sexy::GraphicsStateGuard aGuard(*g);
	g->SetColorizeImages(false);
	g->SetLinearBlend(true);

	const float breath = 0.5f + 0.5f * std::sin(thePhase * 2.0f);
	Sexy::Image* white = GetActiveWhiteTex();
	Sexy::Image* glow = GetActiveGlowTex();

	if (white != nullptr && RectFullyInsideClip(g, theCx - pad, theCy - pad, pad * 2.0f, pad * 2.0f))
	{
		// Soft warm-cyan & antique-gold dual halo behind the open botanical codex.
		if (glow != nullptr)
		{
			g->SetDrawMode(Sexy::Graphics::DRAWMODE_ADDITIVE);
			TriBatcher glowBatch(g, glow);
			glowBatch.AddGlowSprite(theCx - r * 0.16f, theCy + r * 0.04f, r * (1.28f + 0.10f * breath), r * 1.12f,
				PackTriColor(MakeColor(96, 226, 218, static_cast<int>(42.0f + 20.0f * breath))));
			glowBatch.AddGlowSprite(theCx + r * 0.16f, theCy - r * 0.04f, r * (1.30f + 0.10f * breath), r * 1.14f,
				PackTriColor(MakeColor(255, 214, 110, static_cast<int>(54.0f + 24.0f * breath))));
			glowBatch.Flush();
		}

		g->SetDrawMode(Sexy::Graphics::DRAWMODE_NORMAL);
		TriBatcher batch(g, white);

		// Soft contact shadow directly beneath the folio.
		const uint32_t cShad = PackTriColor(MakeColor(14, 10, 6, 92));
		const uint32_t cShad0 = PackTriColor(MakeColor(14, 10, 6, 0));
		batch.AddQuadFlat(theCx - r * 0.90f, theCy + r * 0.48f, cShad,
			theCx + r * 0.90f, theCy + r * 0.48f, cShad,
			theCx + r * 0.96f, theCy + r * 0.68f, cShad0,
			theCx - r * 0.96f, theCy + r * 0.68f, cShad0);

		// Antique-gold leather cover wings flanking the center spine.
		const Sexy::Color coverGold(192, 140, 56, 255);
		const Sexy::Color coverDeep(116, 76, 28, 255);
		const Sexy::Color coverRim(244, 206, 120, 255);

		// Left cover
		batch.AddQuadFlat(
			theCx - r * 0.89f, theCy - r * 0.44f, PackTriColor(coverGold),
			theCx,             theCy - r * 0.30f, PackTriColor(coverDeep),
			theCx,             theCy + r * 0.56f, PackTriColor(coverDeep),
			theCx - r * 0.95f, theCy + r * 0.42f, PackTriColor(Deepen(coverGold, 0.20f)));
		// Right cover
		batch.AddQuadFlat(
			theCx,             theCy - r * 0.30f, PackTriColor(coverDeep),
			theCx + r * 0.89f, theCy - r * 0.44f, PackTriColor(coverGold),
			theCx + r * 0.95f, theCy + r * 0.42f, PackTriColor(Deepen(coverGold, 0.20f)),
			theCx,             theCy + r * 0.56f, PackTriColor(coverDeep));

		// Burnished cover rim strokes.
		const float rimW = std::max(0.42f, r * 0.048f);
		EmitSegmentAA(batch, theCx - r * 0.89f, theCy - r * 0.44f, theCx - r * 0.95f, theCy + r * 0.42f, rimW, coverRim, coverDeep);
		EmitSegmentAA(batch, theCx - r * 0.95f, theCy + r * 0.42f, theCx, theCy + r * 0.56f, rimW, coverGold, coverDeep);
		EmitSegmentAA(batch, theCx, theCy + r * 0.56f, theCx + r * 0.95f, theCy + r * 0.42f, rimW, coverDeep, coverGold);
		EmitSegmentAA(batch, theCx + r * 0.95f, theCy + r * 0.42f, theCx + r * 0.89f, theCy - r * 0.44f, rimW, coverDeep, coverRim);

		// Thick parchment page-stack underside strip.
		const Sexy::Color edgeTan(212, 192, 152, 255);
		const Sexy::Color edgeShade(152, 128, 92, 255);
		batch.AddQuadFlat(
			theCx - r * 0.84f, theCy + r * 0.28f, PackTriColor(edgeTan),
			theCx,             theCy + r * 0.41f, PackTriColor(edgeShade),
			theCx,             theCy + r * 0.49f, PackTriColor(edgeShade),
			theCx - r * 0.86f, theCy + r * 0.36f, PackTriColor(edgeTan));
		batch.AddQuadFlat(
			theCx,             theCy + r * 0.41f, PackTriColor(edgeShade),
			theCx + r * 0.84f, theCy + r * 0.28f, PackTriColor(edgeTan),
			theCx + r * 0.86f, theCy + r * 0.36f, PackTriColor(edgeTan),
			theCx,             theCy + r * 0.49f, PackTriColor(edgeShade));

		// Gently arched open ivory pages (4 curved segments per side).
		constexpr int kCols = 4;
		static constexpr float kArchY[kCols + 1] = { 0.08f, -0.09f, -0.15f, -0.12f, -0.05f };
		static constexpr float kShadeT[kCols + 1] = { 0.0f, 0.72f, 1.0f, 0.88f, 0.64f };
		const Sexy::Color pageCrease(198, 178, 140, 255);
		const Sexy::Color pageIvory(255, 250, 232, 255);
		const Sexy::Color pageEdgeCol(156, 128, 90, 190);

		for (int side = -1; side <= 1; side += 2)
		{
			const float dir = static_cast<float>(side);
			for (int c = 0; c < kCols; ++c)
			{
				const float t0 = static_cast<float>(c) / static_cast<float>(kCols);
				const float t1 = static_cast<float>(c + 1) / static_cast<float>(kCols);
				const float x0 = theCx + dir * t0 * r * 0.82f;
				const float x1 = theCx + dir * t1 * r * 0.82f;
				const float top0 = theCy - r * 0.36f + kArchY[c] * r;
				const float top1 = theCy - r * 0.36f + kArchY[c + 1] * r;
				const float bot0 = theCy + r * 0.34f + kArchY[c] * r;
				const float bot1 = theCy + r * 0.34f + kArchY[c + 1] * r;

				const Sexy::Color col0 = LerpColor(pageCrease, pageIvory, kShadeT[c]);
				const Sexy::Color col1 = LerpColor(pageCrease, pageIvory, kShadeT[c + 1]);
				const uint32_t pc0 = PackTriColor(col0);
				const uint32_t pc1 = PackTriColor(col1);
				const uint32_t pb0 = PackTriColor(Deepen(col0, 0.07f));
				const uint32_t pb1 = PackTriColor(Deepen(col1, 0.07f));

				if (side > 0)
					batch.AddQuadFlat(x0, top0, pc0, x1, top1, pc1, x1, bot1, pb1, x0, bot0, pb0);
				else
					batch.AddQuadFlat(x1, top1, pc1, x0, top0, pc0, x0, bot0, pb0, x1, bot1, pb1);

				// Delicate top/outer sepia border line along arched page crest.
				EmitSegmentAA(batch, x0, top0, x1, top1, std::max(0.30f, r * 0.028f), pageEdgeCol, pageEdgeCol);
			}
			// Outer vertical edge line of page.
			EmitSegmentAA(batch,
				theCx + dir * r * 0.82f, theCy - r * 0.36f + kArchY[kCols] * r,
				theCx + dir * r * 0.82f, theCy + r * 0.34f + kArchY[kCols] * r,
				std::max(0.30f, r * 0.028f), pageEdgeCol, pageEdgeCol);
		}

		// Tiny botanical flourish on left page + subtle sepia text strokes on right page.
		const Sexy::Color lineInk(146, 120, 84, 155);
		const float inkW = std::max(0.32f, r * 0.032f);
		for (int row = 0; row < 3; ++row)
		{
			const float ly = theCy - r * 0.24f + static_cast<float>(row) * r * 0.19f;
			const float endFrac = (row == 2) ? 0.54f : 0.68f;
			EmitSegmentAA(batch, theCx + r * 0.18f, ly - r * 0.02f, theCx + r * endFrac, ly - r * 0.01f, inkW, lineInk, lineInk);
		}
		EmitDiamond(batch, theCx - r * 0.44f, theCy - r * 0.12f, r * 0.14f, r * 0.20f, -0.35f, Sexy::Color(76, 184, 112, 235));
		EmitSegmentAA(batch, theCx - r * 0.60f, theCy + r * 0.13f, theCx - r * 0.24f, theCy + r * 0.10f, inkW, lineInk, lineInk);

		// Subtle dark center spine crease.
		const Sexy::Color creaseDark(88, 58, 28, 220);
		EmitSegmentAA(batch, theCx, theCy - r * 0.28f, theCx, theCy + r * 0.48f,
			std::max(0.45f, r * 0.048f), creaseDark, Deepen(creaseDark, 0.25f));

		// Tiny golden swallowtail ribbon bookmark peeking gracefully below the spine.
		const float ribX = theCx + r * 0.10f;
		const float ribW = r * 0.09f;
		const float ribTop = theCy + r * 0.28f;
		const float ribBot = theCy + r * 0.80f;
		const Sexy::Color ribBright(255, 214, 82, 255);
		const Sexy::Color ribDeep(212, 142, 34, 255);
		batch.AddTriFlat(ribX - ribW, ribTop, PackTriColor(ribBright), ribX + ribW, ribTop, PackTriColor(ribDeep),
			ribX, ribBot - r * 0.11f, PackTriColor(ribDeep));
		batch.AddTriFlat(ribX - ribW, ribTop, PackTriColor(ribBright), ribX, ribBot - r * 0.11f, PackTriColor(ribDeep),
			ribX - ribW, ribBot, PackTriColor(ribBright));
		batch.AddTriFlat(ribX + ribW, ribTop, PackTriColor(ribDeep), ribX + ribW, ribBot, PackTriColor(ribDeep),
			ribX, ribBot - r * 0.11f, PackTriColor(ribDeep));

		// Gentle floating glint above the open pages.
		const float glintPulse = 0.45f + 0.55f * std::sin(thePhase * 2.4f + 0.8f);
		if (glintPulse > 0.15f)
		{
			batch.Flush();
			g->SetDrawMode(Sexy::Graphics::DRAWMODE_ADDITIVE);
			const float gx = theCx + r * 0.42f;
			const float gy = theCy - r * 0.58f + std::sin(thePhase * 1.9f) * r * 0.05f;
			const float gr = r * 0.28f * glintPulse;
			EmitTwinkleStar4(batch, gx, gy, gr, gr * 0.28f, thePhase * 0.5f,
				MakeColor(255, 252, 224, static_cast<int>(215.0f * glintPulse)));
		}
		batch.Flush();
		return;
	}

	// Pure-Graphics clip-safe fallback.
	g->SetDrawMode(Sexy::Graphics::DRAWMODE_NORMAL);
	const int cw = std::max(4, RoundToInt(r * 1.80f));
	const int ch = std::max(4, RoundToInt(r * 0.90f));
	g->SetColor(Sexy::Color(178, 126, 46, 255));
	g->FillRect(RoundToInt(theCx) - cw / 2, RoundToInt(theCy - r * 0.36f), cw, ch);
	g->SetColor(Sexy::Color(255, 248, 228, 255));
	g->FillRect(RoundToInt(theCx - r * 0.78f), RoundToInt(theCy - r * 0.42f), std::max(2, RoundToInt(r * 0.74f)), std::max(2, RoundToInt(r * 0.74f)));
	g->FillRect(RoundToInt(theCx + r * 0.04f), RoundToInt(theCy - r * 0.42f), std::max(2, RoundToInt(r * 0.74f)), std::max(2, RoundToInt(r * 0.74f)));
	g->SetColor(Sexy::Color(92, 62, 32, 220));
	g->FillRect(RoundToInt(theCx) - 1, RoundToInt(theCy - r * 0.40f), 2, std::max(3, RoundToInt(r * 0.84f)));
	g->SetColor(Sexy::Color(255, 212, 82, 255));
	g->FillRect(RoundToInt(theCx + r * 0.05f), RoundToInt(theCy + r * 0.32f), std::max(2, RoundToInt(r * 0.16f)), std::max(2, RoundToInt(r * 0.40f)));
}

void DrawEnergyCrystalIcon(
	Sexy::Graphics* g,
	float theCx,
	float theCy,
	float theRadius,
	float thePhase)
{
	if (g == nullptr || theRadius <= 1.0f)
		return;

	const float r = theRadius;
	const float pad = r * 1.65f;
	if (!RectIntersectsClip(g, theCx - pad, theCy - pad, pad * 2.0f, pad * 2.0f))
		return;

	Sexy::GraphicsStateGuard aGuard(*g);
	g->SetColorizeImages(false);
	g->SetLinearBlend(true);

	const float breath = 0.5f + 0.5f * std::sin(thePhase * 2.5f);
	const float cy = theCy + std::sin(thePhase * 2.0f) * r * 0.04f;
	const float rx = r * 0.66f;
	const float ry = r * 0.90f;

	Sexy::Image* white = GetActiveWhiteTex();
	Sexy::Image* glow = GetActiveGlowTex();

	if (white != nullptr && RectFullyInsideClip(g, theCx - pad, theCy - pad, pad * 2.0f, pad * 2.0f))
	{
		// Soft breathing cyan + subtle pale-gold aura.
		if (glow != nullptr)
		{
			g->SetDrawMode(Sexy::Graphics::DRAWMODE_ADDITIVE);
			TriBatcher glowBatch(g, glow);
			glowBatch.AddGlowSprite(theCx, cy, r * (1.36f + 0.14f * breath), r * (1.42f + 0.14f * breath),
				PackTriColor(MakeColor(82, 214, 255, static_cast<int>(76.0f + 38.0f * breath))));
			glowBatch.AddGlowSprite(theCx + r * 0.16f, cy - r * 0.24f, r * 0.72f, r * 0.72f,
				PackTriColor(MakeColor(255, 236, 168, static_cast<int>(48.0f + 26.0f * breath))));
			glowBatch.Flush();
		}

		g->SetDrawMode(Sexy::Graphics::DRAWMODE_NORMAL);
		TriBatcher batch(g, white);

		const float tx = theCx,      ty = cy - ry;
		const float bx = theCx,      by = cy + ry;
		const float lx = theCx - rx, ly = cy;
		const float rxp = theCx + rx, ryp = cy;

		// Subtle drop shadow directly below bottom tip.
		const uint32_t cShad = PackTriColor(MakeColor(8, 22, 40, 88));
		const uint32_t cShad0 = PackTriColor(MakeColor(8, 22, 40, 0));
		batch.AddQuadFlat(lx * 0.5f + theCx * 0.5f, by - r * 0.04f, cShad,
			rxp * 0.5f + theCx * 0.5f, by - r * 0.04f, cShad,
			rxp * 0.55f + theCx * 0.45f, by + r * 0.14f, cShad0,
			lx * 0.55f + theCx * 0.45f, by + r * 0.14f, cShad0);

		// 4 crisp shaded triangular facets meeting at the luminous heart.
		const uint32_t cHeartTL = PackTriColor(Sexy::Color(214, 252, 255, 255));
		const uint32_t cHeartTR = PackTriColor(Sexy::Color(255, 248, 212, 255));
		const uint32_t cHeartBL = PackTriColor(Sexy::Color(68, 206, 236, 255));
		const uint32_t cHeartBR = PackTriColor(Sexy::Color(66, 146, 234, 255));

		// Top-left: bright sky-cyan
		batch.AddTriFlat(theCx, cy, cHeartTL, lx, ly, PackTriColor(Sexy::Color(88, 220, 255, 255)), tx, ty, PackTriColor(Sexy::Color(186, 248, 255, 255)));
		// Top-right: pale gold
		batch.AddTriFlat(theCx, cy, cHeartTR, tx, ty, PackTriColor(Sexy::Color(255, 242, 186, 255)), rxp, ryp, PackTriColor(Sexy::Color(232, 202, 118, 255)));
		// Bottom-left: deep teal
		batch.AddTriFlat(theCx, cy, cHeartBL, bx, by, PackTriColor(Sexy::Color(18, 108, 138, 255)), lx, ly, PackTriColor(Sexy::Color(34, 162, 194, 255)));
		// Bottom-right: rich sapphire
		batch.AddTriFlat(theCx, cy, cHeartBR, rxp, ryp, PackTriColor(Sexy::Color(44, 102, 196, 255)), bx, by, PackTriColor(Sexy::Color(20, 52, 130, 255)));

		// Refined crisp facet ridge & dark-sapphire outer contour.
		const Sexy::Color rimCol(18, 48, 86, 212);
		const float rimW = std::max(0.42f, r * 0.048f);
		EmitSegmentAA(batch, tx, ty, rxp, ryp, rimW, rimCol, rimCol);
		EmitSegmentAA(batch, rxp, ryp, bx, by, rimW, rimCol, rimCol);
		EmitSegmentAA(batch, bx, by, lx, ly, rimW, rimCol, rimCol);
		EmitSegmentAA(batch, lx, ly, tx, ty, rimW, rimCol, rimCol);

		const Sexy::Color ridgeLight(244, 254, 255, 190);
		EmitSegmentAA(batch, tx, ty, theCx, cy, std::max(0.32f, r * 0.032f), ridgeLight, ScaleAlpha(ridgeLight, 0.72f));
		EmitSegmentAA(batch, lx, ly, theCx, cy, std::max(0.30f, r * 0.028f), ScaleAlpha(ridgeLight, 0.78f), ScaleAlpha(ridgeLight, 0.50f));

		// Subtle additive specular sparkle near the top crest.
		batch.Flush();
		g->SetDrawMode(Sexy::Graphics::DRAWMODE_ADDITIVE);
		const float glintR = r * (0.28f + 0.12f * breath);
		EmitTwinkleStar4(batch, theCx - r * 0.08f, cy - r * 0.42f, glintR, glintR * 0.25f,
			thePhase * 0.55f, MakeColor(255, 254, 240, static_cast<int>(175.0f + 70.0f * breath)));
		batch.Flush();
		return;
	}

	// Pure-Graphics clip-safe fallback.
	g->SetDrawMode(Sexy::Graphics::DRAWMODE_NORMAL);
	g->SetColor(Sexy::Color(112, 232, 255, 255));
	g->DrawLine(RoundToInt(theCx), RoundToInt(cy - ry), RoundToInt(theCx - rx), RoundToInt(cy));
	g->SetColor(Sexy::Color(246, 224, 148, 255));
	g->DrawLine(RoundToInt(theCx), RoundToInt(cy - ry), RoundToInt(theCx + rx), RoundToInt(cy));
	g->SetColor(Sexy::Color(26, 138, 174, 255));
	g->DrawLine(RoundToInt(theCx - rx), RoundToInt(cy), RoundToInt(theCx), RoundToInt(cy + ry));
	g->SetColor(Sexy::Color(34, 82, 176, 255));
	g->DrawLine(RoundToInt(theCx + rx), RoundToInt(cy), RoundToInt(theCx), RoundToInt(cy + ry));
	const int core = std::max(2, RoundToInt(r * 0.34f));
	g->SetColor(Sexy::Color(168, 244, 255, 255));
	g->FillRect(RoundToInt(theCx) - core, RoundToInt(cy) - core, core, core);
	g->SetColor(Sexy::Color(255, 240, 180, 255));
	g->FillRect(RoundToInt(theCx), RoundToInt(cy) - core, core, core);
	g->SetColor(Sexy::Color(26, 138, 174, 255));
	g->FillRect(RoundToInt(theCx) - core, RoundToInt(cy), core, core);
	g->SetColor(Sexy::Color(36, 86, 182, 255));
	g->FillRect(RoundToInt(theCx), RoundToInt(cy), core, core);
}

void DrawPlusIcon(
	Sexy::Graphics* g,
	float theCx,
	float theCy,
	float theSize,
	const Sexy::Color& theColor)
{
	if (g == nullptr || theSize <= 1.0f || theColor.mAlpha <= 0)
		return;

	const float halfLen = theSize * 0.5f;
	const float thick = std::max(2.0f, theSize * 0.28f);
	const float halfT = std::min(thick * 0.5f, halfLen * 0.62f);
	const float shadowOff = std::max(1.0f, theSize * 0.08f);
	const float pad = halfLen + 4.0f;

	if (!RectIntersectsClip(g, theCx - pad, theCy - pad, pad * 2.0f, pad * 2.0f + shadowOff))
		return;

	Sexy::GraphicsStateGuard aGuard(*g);
	g->SetColorizeImages(false);
	g->SetLinearBlend(true);

	Sexy::Image* white = GetActiveWhiteTex();
	Sexy::Image* glow = GetActiveGlowTex();

	if (white != nullptr && RectFullyInsideClip(g, theCx - pad, theCy - pad, pad * 2.0f, pad * 2.0f + shadowOff))
	{
		if (glow != nullptr)
		{
			g->SetDrawMode(Sexy::Graphics::DRAWMODE_ADDITIVE);
			TriBatcher glowBatch(g, glow);
			glowBatch.AddGlowSprite(theCx, theCy, theSize * 0.78f, theSize * 0.78f,
				PackTriColor(ScaleAlpha(Brighten(theColor, 0.35f), 0.36f)));
			glowBatch.Flush();
		}

		g->SetDrawMode(Sexy::Graphics::DRAWMODE_NORMAL);
		TriBatcher batch(g, white);
		const float bevel = std::min(halfT * 0.42f, 1.8f);

		// Soft grounded drop shadow.
		const Sexy::Color shadowCol(8, 12, 18, ClampByte(static_cast<int>(static_cast<float>(theColor.mAlpha) * 0.50f)));
		EmitPlusShape(batch, theCx, theCy + shadowOff, halfLen + 0.3f, halfT + 0.3f, bevel, shadowCol, shadowCol, 1.15f);

		// Main crisp enameled '+' (unified contour — zero double-alpha center seam).
		EmitPlusShape(batch, theCx, theCy, halfLen, halfT, bevel,
			Brighten(theColor, 0.32f), Deepen(theColor, 0.14f), 0.55f);

		// Delicate top ivory highlight glint.
		const float hlHalf = std::max(0.8f, halfLen * 0.62f);
		const uint32_t cEdge = PackTriColorZeroAlpha(Brighten(theColor, 0.72f));
		const uint32_t cMid = PackTriColor(ScaleAlpha(Brighten(theColor, 0.72f), 0.58f));
		batch.AddQuadFlat(theCx - hlHalf, theCy - halfT + 0.4f, cEdge, theCx, theCy - halfT + 0.4f, cMid,
			theCx, theCy - halfT + 1.4f, cMid, theCx - hlHalf, theCy - halfT + 1.4f, cEdge);
		batch.AddQuadFlat(theCx, theCy - halfT + 0.4f, cMid, theCx + hlHalf, theCy - halfT + 0.4f, cEdge,
			theCx + hlHalf, theCy - halfT + 1.4f, cEdge, theCx, theCy - halfT + 1.4f, cMid);
		batch.Flush();
		return;
	}

	// Pure-Graphics clip-safe fallback.
	g->SetDrawMode(Sexy::Graphics::DRAWMODE_NORMAL);
	const int lenI = std::max(3, RoundToInt(theSize));
	const int thkI = std::max(2, RoundToInt(halfT * 2.0f));
	const int shI = RoundToInt(shadowOff);
	g->SetColor(Sexy::Color(8, 12, 18, ClampByte(static_cast<int>(static_cast<float>(theColor.mAlpha) * 0.50f))));
	g->FillRect(RoundToInt(theCx) - lenI / 2, RoundToInt(theCy) - thkI / 2 + shI, lenI, thkI);
	g->FillRect(RoundToInt(theCx) - thkI / 2, RoundToInt(theCy) - lenI / 2 + shI, thkI, lenI);
	g->SetColor(theColor);
	g->FillRect(RoundToInt(theCx) - lenI / 2, RoundToInt(theCy) - thkI / 2, lenI, thkI);
	g->FillRect(RoundToInt(theCx) - thkI / 2, RoundToInt(theCy) - lenI / 2, thkI, lenI);
}

void DrawArrowIcon(
	Sexy::Graphics* g,
	float theX1,
	float theY,
	float theX2,
	const Sexy::Color& theColor)
{
	if (g == nullptr || theColor.mAlpha <= 0)
		return;

	const float span = theX2 - theX1;
	if (span <= 2.0f)
		return;

	const float headLen = std::min(span * 0.72f, std::clamp(span * 0.42f, 4.5f, 11.0f));
	const float headHalfH = std::clamp(headLen * 0.72f, 3.5f, 8.5f);
	const float neckX = theX2 - headLen;
	const float notchX = neckX + headLen * 0.18f;
	const float shaftTailHalf = std::clamp(headHalfH * 0.22f, 0.9f, 1.8f);
	const float shaftNeckHalf = std::clamp(headHalfH * 0.38f, 1.4f, 3.0f);
	const float shadowOff = std::max(1.0f, headHalfH * 0.18f);

	const float pad = 4.0f;
	if (!RectIntersectsClip(g, theX1 - pad, theY - headHalfH - pad, span + pad * 2.0f, headHalfH * 2.0f + shadowOff + pad * 2.0f))
		return;

	Sexy::GraphicsStateGuard aGuard(*g);
	g->SetColorizeImages(false);
	g->SetLinearBlend(true);

	Sexy::Image* white = GetActiveWhiteTex();
	Sexy::Image* glow = GetActiveGlowTex();

	if (white != nullptr && RectFullyInsideClip(g, theX1 - pad, theY - headHalfH - pad,
			span + pad * 2.0f, headHalfH * 2.0f + shadowOff + pad * 2.0f))
	{
		if (glow != nullptr)
		{
			g->SetDrawMode(Sexy::Graphics::DRAWMODE_ADDITIVE);
			TriBatcher glowBatch(g, glow);
			glowBatch.AddGlowSprite(theX2 - headLen * 0.48f, theY, headHalfH * 1.40f, headHalfH * 1.25f,
				PackTriColor(ScaleAlpha(Brighten(theColor, 0.35f), 0.36f)));
			glowBatch.Flush();
		}

		g->SetDrawMode(Sexy::Graphics::DRAWMODE_NORMAL);
		TriBatcher batch(g, white);

		// Soft drop shadow.
		const Sexy::Color shadowCol(8, 12, 18, ClampByte(static_cast<int>(static_cast<float>(theColor.mAlpha) * 0.50f)));
		EmitArrowShape(batch, theX1, theY + shadowOff, theX2 + 0.3f, neckX, notchX,
			shaftTailHalf + 0.25f, shaftNeckHalf + 0.25f, headHalfH + 0.35f,
			shadowCol, shadowCol, shadowCol, shadowCol, 1.0f, false);

		// Sleek luminous tapering arrow pointing right at theX2.
		EmitArrowShape(batch, theX1, theY, theX2, neckX, notchX,
			shaftTailHalf, shaftNeckHalf, headHalfH,
			ScaleAlpha(theColor, 0.85f),
			Brighten(theColor, 0.34f),
			Deepen(theColor, 0.14f),
			Brighten(theColor, 0.52f),
			0.55f);

		batch.Flush();
		return;
	}

	// Pure-Graphics clip-safe fallback.
	g->SetDrawMode(Sexy::Graphics::DRAWMODE_NORMAL);
	const int yI = RoundToInt(theY);
	const int shI = RoundToInt(shadowOff);
	const int x1I = RoundToInt(theX1);
	const int x2I = RoundToInt(theX2);
	const int nxI = RoundToInt(neckX);
	const int hhI = std::max(3, RoundToInt(headHalfH));
	const int shH = std::max(2, RoundToInt(shaftNeckHalf * 1.8f));

	g->SetColor(Sexy::Color(8, 12, 18, ClampByte(static_cast<int>(static_cast<float>(theColor.mAlpha) * 0.50f))));
	g->FillRect(x1I, yI - shH / 2 + shI, std::max(1, nxI - x1I + 2), shH);
	g->DrawLine(nxI, yI - hhI + shI, x2I, yI + shI);
	g->DrawLine(nxI, yI + hhI + shI, x2I, yI + shI);

	g->SetColor(theColor);
	g->FillRect(x1I, yI - shH / 2, std::max(1, nxI - x1I + 2), shH);
	g->DrawLine(nxI, yI - hhI, x2I, yI);
	g->DrawLine(nxI, yI - hhI + 1, x2I, yI);
	g->DrawLine(nxI, yI + hhI, x2I, yI);
	g->DrawLine(nxI, yI + hhI - 1, x2I, yI);
}

void DrawFusionPortraitCard(
	Sexy::Graphics* g,
	int theSlot,
	int theCenterX,
	int theCenterY,
	int theW,
	int theH,
	const Sexy::Color& theAccentColor,
	float thePhase)
{
	if (g == nullptr || theW <= 0 || theH <= 0)
		return;

	const int aX = theCenterX - theW / 2;
	const int aY = theCenterY - theH / 2;
	constexpr int kBoundPad = 10;
	if (!RectIntersectsClip(g,
			static_cast<float>(aX - kBoundPad),
			static_cast<float>(aY - kBoundPad),
			static_cast<float>(theW + kBoundPad * 2),
			static_cast<float>(theH + kBoundPad * 2)))
		return;

	Sexy::GraphicsStateGuard aGuard(*g);
	g->SetDrawMode(Sexy::Graphics::DRAWMODE_NORMAL);
	g->SetColorizeImages(false);
	g->SetLinearBlend(true);

	const float aPulse = 0.5f + 0.5f * std::sin(thePhase * 3.0f);
	const Sexy::Color aAntiqueGoldTop(246, 214, 118, 255);
	const Sexy::Color aAntiqueGoldBot(156, 108, 36, 255);
	const Sexy::Color aCardTop = LerpColor(aAntiqueGoldTop, Brighten(theAccentColor, 0.28f), 0.28f);
	const Sexy::Color aCardBot = LerpColor(aAntiqueGoldBot, Deepen(theAccentColor, 0.22f), 0.26f);
	const Sexy::Color aCardBorder = Brighten(LerpColor(Sexy::Color(255, 232, 148, 255), theAccentColor, 0.25f), 0.20f);
	const Sexy::Color aCardHighlight(255, 252, 224, 118);

	// 1. Soft grounded drop shadow + accent-tinted outer glow rim.
	DrawSoftShadow(g, aX, aY, theW, theH, 5, 118);

	Sexy::Image* aWhite = GetActiveWhiteTex();
	Sexy::Image* aGlow = GetActiveGlowTex();
	if (aGlow != nullptr && RectFullyInsideClip(g,
			static_cast<float>(aX - 10), static_cast<float>(aY - 10),
			static_cast<float>(theW + 20), static_cast<float>(theH + 20)))
	{
		g->SetDrawMode(Sexy::Graphics::DRAWMODE_ADDITIVE);
		TriBatcher aGlowBatch(g, aGlow);
		const float aGx = static_cast<float>(theCenterX);
		const float aGy = static_cast<float>(theCenterY);
		aGlowBatch.AddGlowSprite(aGx, aGy,
			static_cast<float>(theW) * (0.72f + 0.06f * aPulse),
			static_cast<float>(theH) * (0.72f + 0.06f * aPulse),
			PackTriColor(ScaleAlpha(Brighten(theAccentColor, 0.22f), 0.34f + 0.14f * aPulse)));
		aGlowBatch.Flush();
		g->SetDrawMode(Sexy::Graphics::DRAWMODE_NORMAL);
	}

	const Sexy::Color aOuterRim = ScaleAlpha(Brighten(theAccentColor, 0.20f), 0.28f + 0.14f * aPulse);
	DrawRoundedPanel(g, aX - 1, aY - 1, theW + 2, theH + 2, 6, aOuterRim, aOuterRim,
		ScaleAlpha(aCardBorder, 0.42f + 0.18f * aPulse), Sexy::Color(0, 0, 0, 0));

	// 2. Radiant antique-gold / accent hybrid seed-card casing.
	DrawRoundedPanel(g, aX, aY, theW, theH, 5, aCardTop, aCardBot, aCardBorder, aCardHighlight);

	// 3. Inset portrait well leaving a sleek 7px golden fusion-accent bar at the bottom.
	const int aWellX = aX + 3;
	const int aWellY = aY + 3;
	const int aWellW = theW - 6;
	const int aWellH = theH - 10;

	if (aWellW > 0 && aWellH > 0)
	{
		const Sexy::Color aWellTop = LerpColor(Sexy::Color(44, 56, 68, 255), Deepen(theAccentColor, 0.34f), 0.42f);
		const Sexy::Color aWellBot = LerpColor(Sexy::Color(18, 24, 34, 255), Deepen(theAccentColor, 0.62f), 0.45f);
		const Sexy::Color aWellRim = LerpColor(Sexy::Color(86, 62, 26, 220), Deepen(theAccentColor, 0.22f), 0.35f);
		DrawRoundedPanel(g, aWellX, aWellY, aWellW, aWellH, 3, aWellTop, aWellBot, aWellRim, Sexy::Color(255, 250, 228, 42));

		Sexy::MemoryImage* aImg = gActiveVfxHead != nullptr
			? gActiveVfxHead->EnsureFusionPortrait(theSlot)
			: nullptr;
		if (aImg != nullptr && aImg->GetWidth() > 0 && aImg->GetHeight() > 0)
		{
			const int aSrcW = aImg->GetWidth();
			const int aSrcH = aImg->GetHeight();
			const float aScale = std::min(
				static_cast<float>(aWellW) / static_cast<float>(aSrcW),
				static_cast<float>(aWellH) / static_cast<float>(aSrcH));
			const int aFitW = std::max(1, RoundToInt(static_cast<float>(aSrcW) * aScale));
			const int aFitH = std::max(1, RoundToInt(static_cast<float>(aSrcH) * aScale));
			const Sexy::Rect aDstRect(
				aWellX + (aWellW - aFitW) / 2,
				aWellY + (aWellH - aFitH) / 2,
				aFitW,
				aFitH);

			g->SetDrawMode(Sexy::Graphics::DRAWMODE_NORMAL);
			g->SetColorizeImages(false);
			g->SetLinearBlend(true);
			g->DrawImage(aImg, aDstRect, Sexy::Rect(0, 0, aSrcW, aSrcH));

			// Subtle recessed bevel rim so the portrait sits crisply inside the gold frame.
			DrawRoundedBorderScanlines(g, aWellX, aWellY, aWellW, aWellH, 2, MakeColor(255, 240, 186, 78));
		}
		else
		{
			// Graceful procedural fallback: accented radial emblem + faceted StarGem.
			const float aWellCx = static_cast<float>(aWellX) + static_cast<float>(aWellW) * 0.5f;
			const float aWellCy = static_cast<float>(aWellY) + static_cast<float>(aWellH) * 0.5f;
			const float aEmblemR = static_cast<float>(std::min(aWellW, aWellH)) * 0.42f;

			if (aWhite != nullptr && RectFullyInsideClip(g,
					static_cast<float>(aWellX), static_cast<float>(aWellY),
					static_cast<float>(aWellW), static_cast<float>(aWellH)))
			{
				if (aGlow != nullptr)
				{
					g->SetDrawMode(Sexy::Graphics::DRAWMODE_ADDITIVE);
					TriBatcher aGlowBatch(g, aGlow);
					aGlowBatch.AddGlowSprite(aWellCx, aWellCy, aEmblemR * 1.15f, aEmblemR * 1.15f,
						PackTriColor(ScaleAlpha(Brighten(theAccentColor, 0.30f), 0.52f + 0.16f * aPulse)));
					aGlowBatch.Flush();
				}

				g->SetDrawMode(Sexy::Graphics::DRAWMODE_NORMAL);
				TriBatcher aBatch(g, aWhite);
				EmitDiscFan(aBatch, aWellCx, aWellCy, aEmblemR, aEmblemR, 20,
					ScaleAlpha(Brighten(theAccentColor, 0.25f), 0.40f),
					ScaleAlpha(Deepen(theAccentColor, 0.30f), 0.12f),
					0.8f);
				EmitDiscRing(aBatch, aWellCx, aWellCy, aEmblemR * 0.78f, aEmblemR * 0.94f, 20,
					ScaleAlpha(Brighten(theAccentColor, 0.48f), 0.72f), 0.45f);
				const float aSpokeRot = thePhase * 0.45f;
				for (int i = 0; i < 8; ++i)
				{
					const float aAng = aSpokeRot + (kTwoPi * static_cast<float>(i)) / 8.0f;
					EmitSegmentAA(aBatch,
						aWellCx + std::cos(aAng) * (aEmblemR * 0.42f),
						aWellCy + std::sin(aAng) * (aEmblemR * 0.42f),
						aWellCx + std::cos(aAng) * (aEmblemR * 0.88f),
						aWellCy + std::sin(aAng) * (aEmblemR * 0.88f),
						0.55f,
						ScaleAlpha(Brighten(theAccentColor, 0.55f), 0.58f),
						ScaleAlpha(Sexy::Color(255, 240, 178, 255), 0.24f));
				}
				aBatch.Flush();
			}
			else
			{
				const int aRingR = std::max(2, RoundToInt(aEmblemR * 0.78f));
				g->SetColor(ScaleAlpha(Brighten(theAccentColor, 0.25f), 0.55f));
				g->DrawRect(RoundToInt(aWellCx) - aRingR, RoundToInt(aWellCy) - aRingR, aRingR * 2, aRingR * 2);
			}

			DrawStarGem(g, aWellCx, aWellCy, std::max(3.5f, aEmblemR * 0.72f),
				Brighten(theAccentColor, 0.22f),
				Sexy::Color(255, 232, 152, 255),
				true, aPulse);
		}
	}

	// 4. Sleek glossy mini ribbon strip inside the 7px golden footer bar.
	if (theW > 8 && theH > 10)
	{
		float aShimmer = std::fmod(std::abs(thePhase * 0.28f), 1.6f);
		if (aShimmer > 1.0f)
			aShimmer = -1.0f;
		DrawGlossyBar(g,
			aX + 3,
			aY + theH - 6,
			theW - 6,
			4,
			1.0f,
			Deepen(theAccentColor, 0.55f),
			Brighten(theAccentColor, 0.36f),
			Deepen(theAccentColor, 0.16f),
			aShimmer);
	}

	// 5. Pulsing StarGem sparkle perched on the top-right corner.
	const float aSparkR = std::clamp(static_cast<float>(std::min(theW, theH)) * 0.14f, 4.0f, 7.5f);
	DrawStarGem(g,
		static_cast<float>(aX + theW - 2),
		static_cast<float>(aY + 2),
		aSparkR,
		Brighten(theAccentColor, 0.45f),
		Sexy::Color(255, 240, 178, 255),
		true,
		aPulse);
}

static constexpr int MapVisualSlotToBaseFusion(int theSlot) noexcept
{
	switch (theSlot)
	{
	case 11: return 1;  // SunPea variant
	case 12: return 2;  // ArmorPea variant
	case 13: return 3;  // Tall Sun Shield variant
	case 14: return 7;  // CherryPea variant
	case 15: return 8;  // Frost Spikerock variant
	case 16: return 9;  // Winter Frostfire Melon variant
	case 17: return 10; // VampireFume variant
	case 18: return 11; // BlueTorch
	case 19: return 12; // MagnetNut (Wall-nut)
	case 20: return 13; // FrostThreepeater
	case 21: return 12; // MagnetNut (Tall-nut)
	case 22: return 14; // UltimateBlueGatling
	case 23: return 15; // UltimateFrostfireTri
	case 24: return 16; // UltimateFrostfireMelon
	case 25: return 17; // UltimateSolarCannon
	case 26: return 18; // UltimateSolarMagnetAegis
	case 27: return 19; // UltimateIronDevourer
	case 28: return 20; // UltimateBloodGloom
	case 29: return 21; // UltimateGlacialSpike
	case 30:
	case 31:
	case 32:
	case 33:
	case 34:
	case 35: return theSlot; // Tier-3 Grand Apex Sovereigns map to themselves
	case 36: return 17; // UltimateSolarCannon (Twin Solar split)
	case 37: return 17; // UltimateSolarCannon (Armored Blast Cannon split)
	case 38: return 18; // UltimateSolarMagnetAegis (Tall-nut split)
	case 39: return 21; // UltimateGlacialSpike (Spikerock split)
	default: return theSlot;
	}
}

static Sexy::Color GetFusionMuzzleColor(int theSlot) noexcept
{
	switch (theSlot)
	{
	case 36: return Sexy::Color(255, 224, 96, 255);   // Twin Solar Cannon: blazing twin solar gold
	case 37: return Sexy::Color(255, 148, 72, 255);   // Armored Blast Cannon: forged ember-orange
	case 38: return Sexy::Color(255, 232, 132, 255);  // Tall Solar Magnet Aegis: radiant gilded gold-cyan
	case 39: return Sexy::Color(112, 238, 255, 255);  // Glacial Spikerock: deep glacial cyan
	default: break;
	}

	switch (MapVisualSlotToBaseFusion(theSlot))
	{
	case 1:  return Sexy::Color(255, 224, 92, 255);   // SunPea: golden
	case 2:  return Sexy::Color(196, 232, 118, 255);  // ArmorPea: warm bronze-emerald
	case 3:  return Sexy::Color(255, 206, 86, 255);   // SunShield: amber-gold
	case 4:  return Sexy::Color(72, 214, 255, 255);   // FrostFlame: electric sapphire blue-flame core
	case 5:  return Sexy::Color(120, 232, 255, 255);  // TwinFrost: ice-blue
	case 6:  return Sexy::Color(224, 238, 255, 255);  // IronChomper: gleaming steel-white
	case 7:  return Sexy::Color(255, 64, 78, 255);    // CherryPea: crimson
	case 8:  return Sexy::Color(132, 236, 255, 255);  // FrostSpike: glacial cyan
	case 9:  return Sexy::Color(68, 206, 255, 255);   // Blue Frostfire Melon: electric sapphire-cyan flame
	case 10: return Sexy::Color(206, 98, 255, 255);   // VampireFume: violet
	case 11: return Sexy::Color(62, 208, 255, 255);   // BlueTorch: sapphire frostfire
	case 12: return Sexy::Color(152, 224, 255, 255);  // MagnetNut: electric steel-cyan
	case 13: return Sexy::Color(128, 236, 255, 255);  // FrostThreepeater: crisp glacial cyan
	case 14: return Sexy::Color(68, 214, 255, 255);   // UltimateBlueGatling: superheated sapphire
	case 15: return Sexy::Color(86, 228, 255, 255);   // UltimateFrostfireTri: celestial frostfire
	case 16: return Sexy::Color(62, 200, 255, 255);   // UltimateFrostfireMelon: meteor frostfire
	case 17: return Sexy::Color(255, 206, 78, 255);   // UltimateSolarCannon: radiant solar gold
	case 18: return Sexy::Color(255, 224, 118, 255);  // UltimateSolarMagnetAegis: gilded magnet
	case 19: return Sexy::Color(216, 178, 255, 255);  // UltimateIronDevourer: iron-violet fang
	case 20: return Sexy::Color(224, 82, 214, 255);   // UltimateBloodGloom: blood-violet nova
	case 21: return Sexy::Color(122, 236, 255, 255);  // UltimateGlacialSpike: glacial emperor
	case 30: return Sexy::Color(92, 232, 255, 255);   // ApexOmniPea: celestial frostfire-gold
	case 31: return Sexy::Color(156, 224, 255, 255);  // ApexAstralMelon: galactic comet ice
	case 32: return Sexy::Color(255, 76, 168, 255);   // ApexAbyssalGloom: abyssal crimson-violet
	case 33: return Sexy::Color(112, 240, 255, 255);  // ApexEternalGlacierSpike: diamond glacier
	case 34: return Sexy::Color(255, 228, 108, 255);  // ApexImmortalAegis: sovereign solar gold
	case 35: return Sexy::Color(255, 92, 68, 255);    // ApexDevourerSovereign: molten obsidian-crimson
	default: return Sexy::Color(255, 236, 152, 255);
	}
}

void DrawPlantFusionOrnament(
	Sexy::Graphics* g,
	int theSlot,
	float theCx,
	float theCy,
	float thePhase)
{
	const int aBaseFusion = MapVisualSlotToBaseFusion(theSlot);
	if (g == nullptr || aBaseFusion < 1 || aBaseFusion > 13)
		return;

	constexpr float kPad = 56.0f;
	if (!RectIntersectsClip(g, theCx - kPad, theCy - kPad, kPad * 2.0f, kPad * 2.0f))
		return;

	Sexy::GraphicsStateGuard aGuard(*g);
	g->SetColorizeImages(false);
	g->SetLinearBlend(true);

	Sexy::Image* aWhite = GetActiveWhiteTex();
	Sexy::Image* aGlow = GetActiveGlowTex();
	const bool aBatchOk = (aWhite != nullptr) && RectFullyInsideClip(g, theCx - kPad, theCy - kPad, kPad * 2.0f, kPad * 2.0f);

	auto wrap01 = [](float v) noexcept {
		float w = std::fmod(v, 1.0f);
		return w < 0.0f ? w + 1.0f : w;
	};

	switch (aBaseFusion)
	{
	case 1: // SunPea: wide golden petal-diamond halo framing the sprite perimeter
	{
		const float aHy = theCy - 10.0f;
		const float aRx = 33.0f;
		const float aRy = 28.0f;
		const float aRot = thePhase * 0.72f;
		if (aBatchOk)
		{
			g->SetDrawMode(Sexy::Graphics::DRAWMODE_ADDITIVE);
			if (aGlow != nullptr)
			{
				TriBatcher aGlowBatch(g, aGlow);
				aGlowBatch.AddGlowSprite(theCx, aHy, 37.0f, 32.0f,
					PackTriColor(MakeColor(255, 212, 68, static_cast<int>(26.0f + 12.0f * std::sin(thePhase * 2.6f)))));
				aGlowBatch.Flush();
			}
			g->SetDrawMode(Sexy::Graphics::DRAWMODE_NORMAL);
			TriBatcher aBatch(g, aWhite);
			for (int i = 0; i < 8; ++i)
			{
				const float aAng = aRot + (kTwoPi * static_cast<float>(i)) / 8.0f;
				const float aPx = theCx + std::cos(aAng) * aRx;
				const float aPy = aHy + std::sin(aAng) * aRy;
				const Sexy::Color aCol = (i % 2 == 0)
					? Sexy::Color(255, 224, 72, 152)
					: Sexy::Color(248, 178, 36, 136);
				EmitDiamond(aBatch, aPx, aPy, 2.3f, 4.4f, aAng + kHalfPi, aCol);
			}
			aBatch.Flush();
			g->SetDrawMode(Sexy::Graphics::DRAWMODE_ADDITIVE);
			for (int i = 0; i < 2; ++i)
			{
				const float aAng = aRot + static_cast<float>(i) * kPi;
				const float aPx = theCx + std::cos(aAng) * aRx;
				const float aPy = aHy + std::sin(aAng) * aRy;
				EmitTwinkleStar4(aBatch, aPx, aPy, 3.8f, 0.95f, thePhase * 1.6f, Sexy::Color(255, 252, 212, 168));
			}
			aBatch.Flush();
		}
		else
		{
			g->SetDrawMode(Sexy::Graphics::DRAWMODE_NORMAL);
			for (int i = 0; i < 8; ++i)
			{
				const float aAng = aRot + (kTwoPi * static_cast<float>(i)) / 8.0f;
				const int aPx = RoundToInt(theCx + std::cos(aAng) * aRx);
				const int aPy = RoundToInt(aHy + std::sin(aAng) * aRy);
				g->SetColor((i % 2 == 0) ? Sexy::Color(255, 224, 72, 155) : Sexy::Color(248, 178, 36, 140));
				g->FillRect(aPx - 1, aPy - 1, 3, 3);
			}
		}
		break;
	}
	case 2: // ArmorPea: tucked outer-corner walnut-bronze crest accent (never covers chest/eyes)
	{
		const float aSx = theCx + 27.0f;
		const float aSy = theCy + 18.0f + std::sin(thePhase * 2.0f) * 1.0f;
		const float aHw = 6.2f;
		const float aTop = aSy - 6.0f;
		const float aMid = aSy + 0.5f;
		const float aBot = aSy + 7.2f;

		if (aBatchOk)
		{
			g->SetDrawMode(Sexy::Graphics::DRAWMODE_NORMAL);
			TriBatcher aBatch(g, aWhite);

			const uint32_t cShad = PackTriColor(MakeColor(18, 12, 8, 68));
			aBatch.AddQuadFlat(aSx - aHw, aTop + 1.5f, cShad, aSx + aHw, aTop + 1.5f, cShad,
				aSx + aHw * 0.85f, aMid + 1.5f, cShad, aSx - aHw * 0.85f, aMid + 1.5f, cShad);
			aBatch.AddTriFlat(aSx - aHw * 0.85f, aMid + 1.5f, cShad, aSx + aHw * 0.85f, aMid + 1.5f, cShad,
				aSx, aBot + 1.5f, cShad);

			const uint32_t cLeftTop = PackTriColor(Sexy::Color(190, 136, 78, 186));
			const uint32_t cLeftMid = PackTriColor(Sexy::Color(162, 110, 60, 186));
			const uint32_t cRightTop = PackTriColor(Sexy::Color(138, 92, 48, 186));
			const uint32_t cRightMid = PackTriColor(Sexy::Color(108, 68, 34, 186));
			const uint32_t cSpine = PackTriColor(Sexy::Color(172, 120, 66, 186));
			const uint32_t cTip = PackTriColor(Sexy::Color(92, 58, 28, 186));

			aBatch.AddQuadFlat(aSx - aHw, aTop, cLeftTop, aSx, aTop - 0.9f, cLeftTop,
				aSx, aMid, cSpine, aSx - aHw * 0.86f, aMid, cLeftMid);
			aBatch.AddQuadFlat(aSx, aTop - 0.9f, cRightTop, aSx + aHw, aTop, cRightTop,
				aSx + aHw * 0.86f, aMid, cRightMid, aSx, aMid, cSpine);
			aBatch.AddTriFlat(aSx - aHw * 0.86f, aMid, cLeftMid, aSx, aMid, cSpine, aSx, aBot, cTip);
			aBatch.AddTriFlat(aSx, aMid, cSpine, aSx + aHw * 0.86f, aMid, cRightMid, aSx, aBot, cTip);

			const Sexy::Color aGoldRim(248, 206, 98, 198);
			const Sexy::Color aGoldDark(198, 146, 52, 182);
			EmitSegmentAA(aBatch, aSx, aTop - 0.4f, aSx, aBot - 0.8f, 0.36f, ScaleAlpha(aGoldRim, 0.50f), ScaleAlpha(aGoldDark, 0.50f));
			EmitSegmentAA(aBatch, aSx - aHw, aTop, aSx, aTop - 0.9f, 0.62f, aGoldRim, Brighten(aGoldRim, 0.32f));
			EmitSegmentAA(aBatch, aSx, aTop - 0.9f, aSx + aHw, aTop, 0.62f, Brighten(aGoldRim, 0.32f), aGoldRim);
			EmitSegmentAA(aBatch, aSx + aHw, aTop, aSx + aHw * 0.86f, aMid, 0.62f, aGoldRim, aGoldDark);
			EmitSegmentAA(aBatch, aSx + aHw * 0.86f, aMid, aSx, aBot, 0.62f, aGoldDark, aGoldDark);
			EmitSegmentAA(aBatch, aSx, aBot, aSx - aHw * 0.86f, aMid, 0.62f, aGoldDark, aGoldRim);
			EmitSegmentAA(aBatch, aSx - aHw * 0.86f, aMid, aSx - aHw, aTop, 0.62f, aGoldRim, aGoldRim);

			const Sexy::Color aRivet(255, 232, 146, 205);
			EmitDiamond(aBatch, aSx - aHw + 1.8f, aTop + 1.8f, 0.95f, 0.95f, 0.0f, aRivet);
			EmitDiamond(aBatch, aSx + aHw - 1.8f, aTop + 1.8f, 0.95f, 0.95f, 0.0f, aRivet);
			aBatch.Flush();
		}
		else
		{
			g->SetDrawMode(Sexy::Graphics::DRAWMODE_NORMAL);
			const int aX = RoundToInt(aSx - aHw);
			const int aY = RoundToInt(aTop);
			g->SetColor(Sexy::Color(152, 102, 54, 180));
			g->FillRect(aX, aY, RoundToInt(aHw * 2.0f), RoundToInt(aMid - aTop));
			g->SetColor(Sexy::Color(248, 206, 98, 195));
			g->DrawRect(aX, aY, RoundToInt(aHw * 2.0f), RoundToInt(aMid - aTop));
		}
		break;
	}
	case 3: // SunShield: subtle wide golden-bronze perimeter shield ring with 4 warm sun-motes
	{
		DrawRadiantRing(g, theCx, theCy + 4.0f, 35.0f, 20.0f, thePhase * 0.85f,
			Sexy::Color(255, 206, 86, 148), 4, 1.35f);
		DrawRadiantRing(g, theCx, theCy + 4.0f, 39.0f, 23.0f, -thePhase * 0.48f,
			Sexy::Color(232, 162, 52, 68), 0, 0.92f);
		break;
	}
	case 4: // FrostFlame: wide perimeter orbit of cyan ice-diamond and orange-gold flame-star
	{
		const float aCy = theCy - 2.0f;
		const float aRx = 35.0f;
		const float aRy = 21.0f;
		const float aAngIce = thePhase * 1.85f;
		const float aAngFire = aAngIce + kPi;

		const float aIx = theCx + std::cos(aAngIce) * aRx;
		const float aIy = aCy + std::sin(aAngIce) * aRy;
		const float aFx = theCx + std::cos(aAngFire) * aRx;
		const float aFy = aCy + std::sin(aAngFire) * aRy;

		if (aBatchOk)
		{
			g->SetDrawMode(Sexy::Graphics::DRAWMODE_ADDITIVE);
			if (aGlow != nullptr)
			{
				TriBatcher aGlowBatch(g, aGlow);
				aGlowBatch.AddGlowSprite(aIx, aIy, 10.5f, 10.5f, PackTriColor(MakeColor(148, 242, 255, 108)));
				aGlowBatch.AddGlowSprite(aFx, aFy, 11.5f, 11.5f, PackTriColor(MakeColor(44, 152, 255, 118)));
				aGlowBatch.Flush();
			}
			TriBatcher aBatch(g, aWhite);
			const Sexy::Color aIceCol(156, 244, 255, 208);
			const Sexy::Color aFireCol(56, 178, 255, 214);
			for (int s = 0; s < 4; ++s)
			{
				const float aF0 = 1.0f - static_cast<float>(s) * 0.24f;
				const float aF1 = 1.0f - static_cast<float>(s + 1) * 0.24f;
				const float aStep0 = 0.15f * static_cast<float>(s);
				const float aStep1 = 0.15f * static_cast<float>(s + 1);
				EmitSegmentAA(aBatch,
					theCx + std::cos(aAngIce - aStep0) * aRx, aCy + std::sin(aAngIce - aStep0) * aRy,
					theCx + std::cos(aAngIce - aStep1) * aRx, aCy + std::sin(aAngIce - aStep1) * aRy,
					1.05f * aF0, ScaleAlpha(aIceCol, 0.56f * aF0), ScaleAlpha(aIceCol, 0.56f * aF1));
				EmitSegmentAA(aBatch,
					theCx + std::cos(aAngFire - aStep0) * aRx, aCy + std::sin(aAngFire - aStep0) * aRy,
					theCx + std::cos(aAngFire - aStep1) * aRx, aCy + std::sin(aAngFire - aStep1) * aRy,
					1.12f * aF0, ScaleAlpha(aFireCol, 0.60f * aF0), ScaleAlpha(aFireCol, 0.60f * aF1));
			}
			EmitDiamond(aBatch, aIx, aIy, 3.6f, 5.8f, aAngIce * 0.6f, aIceCol);
			EmitTwinkleStar4(aBatch, aIx, aIy, 5.8f, 1.3f, -aAngIce * 0.8f, Sexy::Color(232, 252, 255, 198));
			EmitTwinkleStar4(aBatch, aFx, aFy, 6.8f, 1.9f, aAngFire * 1.4f, aFireCol);
			EmitDiamond(aBatch, aFx, aFy, 2.6f, 3.5f, aAngFire * 0.5f, Sexy::Color(255, 244, 152, 215));
			aBatch.Flush();
		}
		else
		{
			g->SetDrawMode(Sexy::Graphics::DRAWMODE_ADDITIVE);
			g->SetColor(Sexy::Color(124, 236, 255, 195));
			g->FillRect(RoundToInt(aIx) - 2, RoundToInt(aIy) - 2, 5, 5);
			g->SetColor(Sexy::Color(255, 152, 42, 195));
			g->FillRect(RoundToInt(aFx) - 2, RoundToInt(aFy) - 2, 5, 5);
		}
		break;
	}
	case 5: // TwinFrost: flanking floating glacial icicle crystal shards kept cleanly off the faces
	{
		const float aBobL = std::sin(thePhase * 2.4f) * 2.2f;
		const float aBobR = std::sin(thePhase * 2.4f + 1.9f) * 2.2f;
		const float aPositions[2][3] = {
			{ theCx - 30.0f, theCy - 14.0f + aBobL, -0.26f },
			{ theCx + 30.0f, theCy - 12.0f + aBobR,  0.26f }
		};

		if (aBatchOk)
		{
			if (aGlow != nullptr)
			{
				g->SetDrawMode(Sexy::Graphics::DRAWMODE_ADDITIVE);
				TriBatcher aGlowBatch(g, aGlow);
				aGlowBatch.AddGlowSprite(aPositions[0][0], aPositions[0][1], 9.5f, 13.5f, PackTriColor(MakeColor(120, 228, 255, 72)));
				aGlowBatch.AddGlowSprite(aPositions[1][0], aPositions[1][1], 9.5f, 13.5f, PackTriColor(MakeColor(120, 228, 255, 72)));
				aGlowBatch.Flush();
			}
			g->SetDrawMode(Sexy::Graphics::DRAWMODE_NORMAL);
			TriBatcher aBatch(g, aWhite);
			const Sexy::Color aRim(46, 138, 206, 178);
			for (int s = 0; s < 2; ++s)
			{
				const float aSx = aPositions[s][0];
				const float aSy = aPositions[s][1];
				const float aAng = aPositions[s][2];
				const float aCa = std::cos(aAng);
				const float aSa = std::sin(aAng);
				auto rot = [aSx, aSy, aCa, aSa](float lx, float ly, float& ox, float& oy) noexcept {
					ox = aSx + lx * aCa - ly * aSa;
					oy = aSy + lx * aSa + ly * aCa;
				};
				float tx, ty, bx, by, lx, ly, rxp, ryp;
				rot(0.0f, -7.8f, tx, ty);
				rot(0.0f, 9.8f, bx, by);
				rot(-3.8f, -1.2f, lx, ly);
				rot(3.8f, -1.2f, rxp, ryp);

				const uint32_t cLit = PackTriColor(Sexy::Color(232, 252, 255, 198));
				const uint32_t cMid = PackTriColor(Sexy::Color(118, 220, 255, 188));
				const uint32_t cDeep = PackTriColor(Sexy::Color(62, 168, 232, 184));
				const uint32_t cCore = PackTriColor(Sexy::Color(246, 254, 255, 205));
				aBatch.AddTriFlat(aSx, aSy, cCore, tx, ty, cLit, lx, ly, cLit);
				aBatch.AddTriFlat(aSx, aSy, cCore, rxp, ryp, cMid, tx, ty, cLit);
				aBatch.AddTriFlat(aSx, aSy, cCore, bx, by, cDeep, rxp, ryp, cDeep);
				aBatch.AddTriFlat(aSx, aSy, cCore, lx, ly, cMid, bx, by, cDeep);
				EmitSegmentAA(aBatch, tx, ty, lx, ly, 0.42f, aRim, aRim);
				EmitSegmentAA(aBatch, lx, ly, bx, by, 0.42f, aRim, aRim);
				EmitSegmentAA(aBatch, bx, by, rxp, ryp, 0.42f, aRim, aRim);
				EmitSegmentAA(aBatch, rxp, ryp, tx, ty, 0.42f, aRim, aRim);
			}
			aBatch.Flush();

			g->SetDrawMode(Sexy::Graphics::DRAWMODE_ADDITIVE);
			const float aSpk0 = 0.45f + 0.55f * std::sin(thePhase * 4.2f);
			const float aSpk1 = 0.45f + 0.55f * std::sin(thePhase * 4.2f + 2.4f);
			EmitTwinkleStar4(aBatch, aPositions[0][0], aPositions[0][1] - 7.0f, 4.2f * aSpk0, 0.9f * aSpk0,
				thePhase * 0.9f, MakeColor(238, 254, 255, static_cast<int>(188.0f * aSpk0)));
			EmitTwinkleStar4(aBatch, aPositions[1][0], aPositions[1][1] - 7.0f, 4.2f * aSpk1, 0.9f * aSpk1,
				-thePhase * 0.9f, MakeColor(238, 254, 255, static_cast<int>(188.0f * aSpk1)));
			aBatch.Flush();
		}
		else
		{
			g->SetDrawMode(Sexy::Graphics::DRAWMODE_NORMAL);
			g->SetColor(Sexy::Color(138, 232, 255, 190));
			for (int s = 0; s < 2; ++s)
			{
				const int aSx = RoundToInt(aPositions[s][0]);
				const int aSy = RoundToInt(aPositions[s][1]);
				g->FillRect(aSx - 2, aSy - 6, 4, 12);
			}
		}
		break;
	}
	case 6: // IronChomper: subtle steel-bronze fang/crest accent tucked to the lower-right perimeter
	{
		const float aSx = theCx + 30.0f;
		const float aSy = theCy + 17.0f + std::sin(thePhase * 2.2f) * 1.1f;
		if (aBatchOk)
		{
			if (aGlow != nullptr)
			{
				g->SetDrawMode(Sexy::Graphics::DRAWMODE_ADDITIVE);
				TriBatcher aGlowBatch(g, aGlow);
				aGlowBatch.AddGlowSprite(aSx, aSy, 12.0f, 11.0f, PackTriColor(MakeColor(198, 214, 238, 52)));
				aGlowBatch.Flush();
			}
			g->SetDrawMode(Sexy::Graphics::DRAWMODE_NORMAL);
			TriBatcher aBatch(g, aWhite);

			const float aHw = 6.4f;
			const float aTop = aSy - 6.0f;
			const float aMid = aSy + 0.6f;
			const float aBot = aSy + 6.4f;
			const uint32_t cSteelL = PackTriColor(Sexy::Color(220, 228, 238, 192));
			const uint32_t cSteelR = PackTriColor(Sexy::Color(126, 136, 152, 192));
			const uint32_t cSteelD = PackTriColor(Sexy::Color(86, 94, 108, 192));
			aBatch.AddQuadFlat(aSx - aHw, aTop, cSteelL, aSx, aTop - 1.0f, cSteelL, aSx, aMid, cSteelR, aSx - aHw * 0.85f, aMid, cSteelL);
			aBatch.AddQuadFlat(aSx, aTop - 1.0f, cSteelR, aSx + aHw, aTop, cSteelR, aSx + aHw * 0.85f, aMid, cSteelD, aSx, aMid, cSteelR);
			aBatch.AddTriFlat(aSx - aHw * 0.85f, aMid, cSteelL, aSx, aMid, cSteelR, aSx, aBot, cSteelD);
			aBatch.AddTriFlat(aSx, aMid, cSteelR, aSx + aHw * 0.85f, aMid, cSteelD, aSx, aBot, cSteelD);

			const uint32_t cFangLit = PackTriColor(Sexy::Color(246, 250, 255, 204));
			const uint32_t cFangShade = PackTriColor(Sexy::Color(152, 166, 184, 196));
			aBatch.AddTriFlat(aSx - 3.6f, aMid + 0.8f, cFangLit, aSx - 0.8f, aMid + 0.8f, cFangShade, aSx - 2.0f, aMid + 7.0f, cFangLit);
			aBatch.AddTriFlat(aSx + 0.8f, aMid + 0.8f, cFangLit, aSx + 3.6f, aMid + 0.8f, cFangShade, aSx + 2.0f, aMid + 7.0f, cFangLit);

			const Sexy::Color aBronze(222, 168, 92, 202);
			const Sexy::Color aBronzeDark(144, 98, 42, 186);
			EmitSegmentAA(aBatch, aSx - aHw, aTop, aSx, aTop - 1.0f, 0.62f, aBronze, Brighten(aBronze, 0.36f));
			EmitSegmentAA(aBatch, aSx, aTop - 1.0f, aSx + aHw, aTop, 0.62f, Brighten(aBronze, 0.36f), aBronzeDark);
			EmitSegmentAA(aBatch, aSx + aHw, aTop, aSx + aHw * 0.85f, aMid, 0.56f, aBronzeDark, aBronzeDark);
			EmitSegmentAA(aBatch, aSx - aHw * 0.85f, aMid, aSx - aHw, aTop, 0.56f, aBronze, aBronze);
			aBatch.Flush();

			g->SetDrawMode(Sexy::Graphics::DRAWMODE_ADDITIVE);
			const float aG0 = std::max(0.0f, std::sin(thePhase * 3.8f));
			const float aG1 = std::max(0.0f, std::sin(thePhase * 3.8f + 2.1f));
			if (aG0 > 0.12f)
				EmitTwinkleStar4(aBatch, aSx - 4.0f, aTop + 0.8f, 4.4f * aG0, 0.95f * aG0, thePhase, MakeColor(246, 250, 255, static_cast<int>(195.0f * aG0)));
			if (aG1 > 0.12f)
				EmitTwinkleStar4(aBatch, aSx + 2.8f, aMid + 4.4f, 3.8f * aG1, 0.82f * aG1, -thePhase, MakeColor(255, 232, 168, static_cast<int>(184.0f * aG1)));
			aBatch.Flush();
		}
		else
		{
			g->SetDrawMode(Sexy::Graphics::DRAWMODE_NORMAL);
			g->SetColor(Sexy::Color(182, 192, 206, 188));
			g->FillRect(RoundToInt(aSx - 5.0f), RoundToInt(aSy - 5.0f), 10, 7);
			g->SetColor(Sexy::Color(222, 168, 92, 198));
			g->DrawRect(RoundToInt(aSx - 5.0f), RoundToInt(aSy - 5.0f), 10, 7);
		}
		break;
	}
	case 7: // CherryPea: outer glowing ruby-red twin cherry-sparks + raised flickering golden fuse-star
	{
		const float aLBob = std::sin(thePhase * 3.0f) * 2.2f;
		const float aRBob = std::sin(thePhase * 3.0f + kPi) * 2.2f;
		const float aLx = theCx - 28.0f;
		const float aLy = theCy - 4.0f + aLBob;
		const float aRx = theCx + 28.0f;
		const float aRy = theCy - 4.0f + aRBob;
		const float aFx = theCx - 12.0f + std::sin(thePhase * 3.1f) * 2.8f;
		const float aFy = theCy - 33.0f + std::sin(thePhase * 4.2f) * 1.8f;
		const float aFlicker = 0.68f + 0.32f * std::sin(thePhase * 11.0f);

		if (aBatchOk)
		{
			g->SetDrawMode(Sexy::Graphics::DRAWMODE_ADDITIVE);
			if (aGlow != nullptr)
			{
				TriBatcher aGlowBatch(g, aGlow);
				aGlowBatch.AddGlowSprite(aLx, aLy, 8.8f, 8.8f, PackTriColor(MakeColor(255, 52, 76, 102)));
				aGlowBatch.AddGlowSprite(aRx, aRy, 8.8f, 8.8f, PackTriColor(MakeColor(255, 52, 76, 102)));
				aGlowBatch.AddGlowSprite(aFx, aFy, 11.0f * aFlicker, 11.0f * aFlicker, PackTriColor(MakeColor(255, 206, 68, static_cast<int>(136.0f * aFlicker))));
				aGlowBatch.Flush();
			}
			TriBatcher aBatch(g, aWhite);
			const Sexy::Color aRuby(248, 48, 72, 198);
			const Sexy::Color aRubyLit(255, 168, 178, 212);
			EmitDiamond(aBatch, aLx, aLy, 3.6f, 3.6f, thePhase * 1.4f, aRuby);
			EmitDiamond(aBatch, aLx - 0.8f, aLy - 0.8f, 1.2f, 1.2f, 0.0f, aRubyLit);
			EmitDiamond(aBatch, aRx, aRy, 3.6f, 3.6f, -thePhase * 1.4f, aRuby);
			EmitDiamond(aBatch, aRx - 0.8f, aRy - 0.8f, 1.2f, 1.2f, 0.0f, aRubyLit);
			EmitTwinkleStar4(aBatch, aFx, aFy, 6.4f * aFlicker, 1.6f * aFlicker, thePhase * 2.4f,
				Sexy::Color(255, 232, 108, 218));
			EmitDiamond(aBatch, aFx + std::sin(thePhase * 5.0f) * 2.4f, aFy - 4.5f * wrap01(thePhase * 1.6f),
				1.4f, 1.9f, 0.0f, MakeColor(255, 198, 78, static_cast<int>(182.0f * (1.0f - wrap01(thePhase * 1.6f)))));
			aBatch.Flush();
		}
		else
		{
			g->SetDrawMode(Sexy::Graphics::DRAWMODE_ADDITIVE);
			g->SetColor(Sexy::Color(248, 48, 72, 195));
			g->FillRect(RoundToInt(aLx) - 2, RoundToInt(aLy) - 2, 5, 5);
			g->FillRect(RoundToInt(aRx) - 2, RoundToInt(aRy) - 2, 5, 5);
			g->SetColor(Sexy::Color(255, 224, 96, 215));
			g->FillRect(RoundToInt(aFx) - 2, RoundToInt(aFy) - 1, 5, 2);
			g->FillRect(RoundToInt(aFx) - 1, RoundToInt(aFy) - 2, 2, 5);
		}
		break;
	}
	case 8: // FrostSpike: subtle shimmering cyan glacial diamond crystals edging the lower perimeter
	{
		const float aOffsets[3][4] = {
			{ -26.0f, 22.0f, 3.6f, 6.4f },
			{   0.0f, 25.0f, 4.2f, 7.6f },
			{  26.0f, 22.0f, 3.6f, 6.4f }
		};
		if (aBatchOk)
		{
			if (aGlow != nullptr)
			{
				g->SetDrawMode(Sexy::Graphics::DRAWMODE_ADDITIVE);
				TriBatcher aGlowBatch(g, aGlow);
				for (int i = 0; i < 3; ++i)
				{
					const float aBob = std::sin(thePhase * 2.7f + static_cast<float>(i) * 1.4f) * 1.5f;
					aGlowBatch.AddGlowSprite(theCx + aOffsets[i][0], theCy + aOffsets[i][1] + aBob,
						aOffsets[i][2] * 2.0f, aOffsets[i][3] * 1.3f, PackTriColor(MakeColor(112, 228, 255, 68)));
				}
				aGlowBatch.Flush();
			}
			g->SetDrawMode(Sexy::Graphics::DRAWMODE_NORMAL);
			TriBatcher aBatch(g, aWhite);
			for (int i = 0; i < 3; ++i)
			{
				const float aBob = std::sin(thePhase * 2.7f + static_cast<float>(i) * 1.4f) * 1.5f;
				const float aPx = theCx + aOffsets[i][0];
				const float aPy = theCy + aOffsets[i][1] + aBob;
				const float aShimmer = 0.78f + 0.22f * std::sin(thePhase * 3.6f + static_cast<float>(i) * 2.1f);
				EmitDiamond(aBatch, aPx, aPy, aOffsets[i][2], aOffsets[i][3], 0.0f,
					ScaleAlpha(Sexy::Color(132, 232, 255, 168), aShimmer));
			}
			aBatch.Flush();

			g->SetDrawMode(Sexy::Graphics::DRAWMODE_ADDITIVE);
			for (int i = 0; i < 3; ++i)
			{
				const float aBob = std::sin(thePhase * 2.7f + static_cast<float>(i) * 1.4f) * 1.5f;
				const float aSpk = std::max(0.0f, std::sin(thePhase * 3.2f + static_cast<float>(i) * 2.094f));
				if (aSpk > 0.2f)
				{
					EmitTwinkleStar4(aBatch,
						theCx + aOffsets[i][0],
						theCy + aOffsets[i][1] + aBob - aOffsets[i][3] * 0.5f,
						3.8f * aSpk, 0.8f * aSpk, thePhase * 0.6f,
						MakeColor(236, 254, 255, static_cast<int>(184.0f * aSpk)));
				}
			}
			aBatch.Flush();
		}
		else
		{
			g->SetDrawMode(Sexy::Graphics::DRAWMODE_NORMAL);
			g->SetColor(Sexy::Color(132, 232, 255, 165));
			for (int i = 0; i < 3; ++i)
			{
				const int aPx = RoundToInt(theCx + aOffsets[i][0]);
				const int aPy = RoundToInt(theCy + aOffsets[i][1]);
				g->FillRect(aPx - 2, aPy - 3, 4, 6);
			}
		}
		break;
	}
	case 9: // Blue Frostfire Melon: electric sapphire ring + rising cyan-white frostfire diamonds
	{
		DrawRadiantRing(g, theCx, theCy + 10.0f, 35.0f, 17.0f, thePhase * 1.0f,
			Sexy::Color(62, 198, 255, 156), 0, 1.38f);

		if (aBatchOk)
		{
			g->SetDrawMode(Sexy::Graphics::DRAWMODE_ADDITIVE);
			if (aGlow != nullptr)
			{
				TriBatcher aGlowBatch(g, aGlow);
				for (int i = 0; i < 3; ++i)
				{
					const float u = wrap01(thePhase * 0.42f + static_cast<float>(i) * 0.33333f);
					const float aEnv = SmoothStep(u / 0.18f) * (1.0f - SmoothStep((u - 0.58f) / 0.42f));
					const float aEx = theCx + (static_cast<float>(i - 1) * 23.0f) + std::sin(thePhase * 2.1f + static_cast<float>(i) * 2.2f) * 3.8f;
					const float aEy = (theCy + 16.0f) - u * 44.0f;
					aGlowBatch.AddGlowSprite(aEx, aEy, 7.4f, 8.2f,
						PackTriColor(ScaleAlpha(Sexy::Color(58, 192, 255, 134), aEnv)));
				}
				aGlowBatch.Flush();
			}
			TriBatcher aBatch(g, aWhite);
			for (int i = 0; i < 3; ++i)
			{
				const float u = wrap01(thePhase * 0.42f + static_cast<float>(i) * 0.33333f);
				const float aEnv = SmoothStep(u / 0.18f) * (1.0f - SmoothStep((u - 0.58f) / 0.42f));
				const float aEx = theCx + (static_cast<float>(i - 1) * 23.0f) + std::sin(thePhase * 2.1f + static_cast<float>(i) * 2.2f) * 3.8f;
				const float aEy = (theCy + 16.0f) - u * 44.0f;
				const Sexy::Color aEmber = LerpColor(Sexy::Color(216, 252, 255, 214), Sexy::Color(46, 152, 255, 204), u);
				EmitDiamond(aBatch, aEx, aEy, 2.5f, 4.2f, std::sin(thePhase * 2.0f + static_cast<float>(i)) * 0.35f,
					ScaleAlpha(aEmber, aEnv));
			}
			aBatch.Flush();
		}
		else
		{
			g->SetDrawMode(Sexy::Graphics::DRAWMODE_ADDITIVE);
			for (int i = 0; i < 3; ++i)
			{
				const float u = wrap01(thePhase * 0.42f + static_cast<float>(i) * 0.33333f);
				const int aEx = RoundToInt(theCx + static_cast<float>(i - 1) * 23.0f);
				const int aEy = RoundToInt((theCy + 16.0f) - u * 44.0f);
				g->SetColor(ScaleAlpha(Sexy::Color(255, 166, 48, 190), 1.0f - u));
				g->FillRect(aEx - 2, aEy - 2, 4, 4);
			}
		}
		break;
	}
	case 10: // VampireFume: wide framing hypnotic violet/magenta rings kept off eyes and fangs
	{
		DrawRadiantRing(g, theCx, theCy + 2.0f, 36.0f, 19.0f, thePhase * 1.15f,
			Sexy::Color(186, 86, 255, 134), 2, 1.25f);
		DrawRadiantRing(g, theCx, theCy, 29.0f, 15.0f, -thePhase * 1.75f,
			Sexy::Color(255, 76, 212, 122), 2, 1.05f);
		break;
	}
	case 11: // BlueTorch: radiant sapphire frostfire aura + rising cyan flame motes
	{
		DrawRadiantRing(g, theCx, theCy + 8.0f, 34.0f, 17.0f, thePhase * 1.25f,
			Sexy::Color(56, 192, 255, 168), 3, 1.45f);
		DrawRadiantRing(g, theCx, theCy + 6.0f, 26.0f, 13.0f, -thePhase * 1.85f,
			Sexy::Color(178, 246, 255, 122), 2, 1.05f);
		break;
	}
	case 12: // MagnetNut: steel-cyan magnetic field ring + pulsing polar orbs
	{
		DrawRadiantRing(g, theCx, theCy + 4.0f, 36.0f, 20.0f, thePhase * 1.05f,
			Sexy::Color(138, 214, 255, 146), 2, 1.35f);
		DrawRadiantRing(g, theCx, theCy + 4.0f, 41.0f, 23.0f, -thePhase * 0.65f,
			Sexy::Color(238, 118, 124, 92), 2, 0.95f);
		break;
	}
	case 13: // FrostThreepeater: crisp 3-orb glacial ring
	{
		DrawRadiantRing(g, theCx, theCy + 4.0f, 35.0f, 18.0f, thePhase * 1.35f,
			Sexy::Color(118, 228, 255, 152), 3, 1.32f);
		break;
	}
	default:
		break;
	}
}

bool DrawAnimatedFusionPlant(
	Sexy::Graphics* g,
	int theSlot,
	float theFootX,
	float theFootY,
	float theWidth,
	float theHeight,
	const FusionPlantAnimState& theAnim,
	float* outHeadSwayX,
	float* outHeadBobY,
	VfxManager* theVfxOverride)
{
	if (g == nullptr || theWidth <= 0.0f || theHeight <= 0.0f)
		return false;

	VfxManager* aVfx = (theVfxOverride != nullptr) ? theVfxOverride : gActiveVfxHead;
	Sexy::MemoryImage* aImg = (aVfx != nullptr)
		? aVfx->EnsureFusionSprite(theSlot)
		: nullptr;
	if (aImg == nullptr || aImg->GetWidth() <= 0 || aImg->GetHeight() <= 0)
		return false;

	const float aTime = theAnim.mTimeSec;
	const float aBirth = Clamp01(theAnim.mBirthProgress);
	const float aWindup = Clamp01(theAnim.mWindup);
	const float aRecoil = Clamp01(theAnim.mAttackRecoil);
	const float aCharge = Clamp01(theAnim.mChargeGlow);
	const float aHit = Clamp01(theAnim.mHitFlash);
	const float aChew = Clamp01(theAnim.mChewPulse);

	// Classify ALL 39 visual slots explicitly so Tier-1 variants, Tier-2 Ultimates/splits, and Tier-3 Apexes
	// each get faithful PopCap kinematics (zero narrow-neck bending on walls/torch/spikes/melons!).
	const bool aIsGroundedSpike = (theSlot == 8 || theSlot == 15 || theSlot == 29 || theSlot == 33 || theSlot == 39);
	const bool aIsSturdyGrounded = (theSlot == 3 || theSlot == 13 || theSlot == 18 || theSlot == 19 ||
		theSlot == 21 || theSlot == 26 || theSlot == 34 || theSlot == 38);
	const bool aIsTallWall = (theSlot == 13 || theSlot == 21 || theSlot == 34 || theSlot == 38);
	const bool aIsTorch = (theSlot == 18);
	const bool aIsMelonCatapult = (theSlot == 9 || theSlot == 16 || theSlot == 24 || theSlot == 31);

	// 1. Elastic fusion birth metamorphosis: damped spring pops smoothly 0.35 -> 1.21 -> 0.96 -> 1.00.
	const float aBirthInv = 1.0f - aBirth;
	const float aBirthScale = (aBirth < 1.0f)
		? std::max(0.20f, 1.0f - 0.65f * aBirthInv * std::exp(-1.6f * aBirth) * std::cos(aBirth * kPi * 2.5f))
		: 1.0f;
	const float aBirthStretchY = (aBirth < 1.0f) ? (1.0f + 0.06f * std::sin(aBirth * kPi) * aBirthInv) : 1.0f;

	const float aBaseW = theWidth * aBirthScale;
	const float aBaseH = theHeight * aBirthScale * aBirthStretchY;
	const float aBaseHalfW = aBaseW * 0.5f;

	// Hit tremble (short crisp shudder, deterministic).
	const float aHitShake = aHit * std::sin(aTime * 55.0f) * 2.2f;

	// 2. PopCap 3-zone Flash-bone kinematics:
	//    Zone 1 [0.00, 0.22]: Grounded leaves (locked 100% to soil)
	//    Zone 2 [0.22, 0.48]: Flexible neck stem (smooth cubic Hermite bend)
	//    Zone 3 [0.48, 1.00]: Rigid pivoting head (zero horizontal shear/skew!)
	constexpr int kRigBands = 5;
	static constexpr float kUStops[kRigBands + 1] = { 0.0f, 0.22f, 0.31f, 0.40f, 0.48f, 1.0f };
	constexpr float kRootU = 0.22f;
	constexpr float kNeckU = 0.48f;

	float aLeftX[kRigBands + 1];
	float aLeftY[kRigBands + 1];
	float aRightX[kRigBands + 1];
	float aRightY[kRigBands + 1];
	float aTexV[kRigBands + 1];

	float aHeadMidX = theFootX;
	float aHeadMidY = theFootY - aBaseH * 0.74f;
	float aFallbackW = aBaseW;
	float aFallbackH = aBaseH;
	float aFallbackCx = theFootX;
	float aFallbackTopY = theFootY - aBaseH;

	if (aIsGroundedSpike)
	{
		// Grounded spikes (8, 15, 29, 33, 39): roots locked flat on soil, sturdy breathing & upward jab recoil!
		const float aBreathAmp = (theSlot == 33) ? 0.024f : 0.020f;
		const float aBreathWave = std::sin(aTime * 3.4f);
		float aBodyScaleX = 1.0f - aBreathWave * (aBreathAmp * 0.65f);
		float aBodyScaleY = 1.0f + aBreathWave * aBreathAmp;

		// Beat 1: Subtle crouch before jab.
		if (aWindup > 0.0f)
		{
			aBodyScaleX *= 1.0f + 0.06f * aWindup;
			aBodyScaleY *= 1.0f - 0.07f * aWindup;
		}

		// Beat 2: Sharp upward spike thrust / Beat 3: Damped spring settle (base always pinned to soil!).
		if (aRecoil > 0.58f)
		{
			const float p = (aRecoil - 0.58f) / 0.42f;
			const float k = 0.66f + 0.34f * std::sin(p * kHalfPi);
			aBodyScaleX *= 1.0f - 0.07f * k;
			aBodyScaleY *= 1.0f + 0.16f * k;
		}
		else if (aRecoil > 0.0f)
		{
			const float r = aRecoil / 0.58f;
			const float u = 1.0f - r;
			const float aSpring = std::exp(-4.2f * u) * std::cos(12.5f * u) * SmoothStep(r / 0.14f);
			aBodyScaleX *= 1.0f - 0.045f * aSpring;
			aBodyScaleY *= 1.0f + 0.105f * aSpring;
		}

		const float aChargeScale = 1.0f + 0.055f * aCharge;
		aBodyScaleX *= aChargeScale;
		aBodyScaleY *= aChargeScale;

		const float aDrawW = aBaseW * aBodyScaleX;
		const float aDrawH = aBaseH * aBodyScaleY;
		const float aHalfW = aDrawW * 0.5f;
		const float aCx = theFootX + aHitShake;

		for (int b = 0; b <= kRigBands; ++b)
		{
			const float u = kUStops[b];
			aLeftX[b] = aCx - aHalfW;
			aRightX[b] = aCx + aHalfW;
			aLeftY[b] = theFootY - aDrawH * u;
			aRightY[b] = aLeftY[b];
			aTexV[b] = 1.0f - u;
		}

		aHeadMidX = aCx;
		aHeadMidY = theFootY - aDrawH * 0.52f;
		aFallbackW = aDrawW;
		aFallbackH = aDrawH;
		aFallbackCx = aCx;
		aFallbackTopY = theFootY - aDrawH;

		if (outHeadSwayX != nullptr)
			*outHeadSwayX = aCx - theFootX;
		if (outHeadBobY != nullptr)
			*outHeadBobY = aHeadMidY - (theFootY - theHeight * 0.52f);
	}
	else if (aIsSturdyGrounded)
	{
		// Sturdy walls / shields / BlueTorch (3, 13, 18, 19, 21, 26, 34, 38):
		// Whole-body grounded sway + solid squash-and-stretch (ZERO awkward narrow-neck bending!).
		const float aBreathFreq = aIsTorch ? 4.4f : 2.3f;
		const float aBreathAmp = aIsTorch ? 0.026f : (aIsTallWall ? 0.014f : 0.019f);
		const float aBreathWave = std::sin(aTime * aBreathFreq);
		float aBodyScaleX = 1.0f - aBreathWave * (aBreathAmp * 0.65f);
		float aBodyScaleY = 1.0f + aBreathWave * aBreathAmp;
		float aSwayTopX = (theAnim.mIsAsleep ? 0.3f : (aIsTorch ? 1.1f : 0.75f)) * std::sin(aTime * 1.9f);

		// Hit impact squash-and-brace.
		if (aHit > 0.0f)
		{
			const float aBrace = aHit * (aIsTallWall ? 0.032f : 0.045f);
			aBodyScaleX *= 1.0f + aBrace;
			aBodyScaleY *= 1.0f - aBrace * 0.85f;
		}

		// Ignition / counter-shock / shield pulse recoil.
		if (aRecoil > 0.58f)
		{
			const float p = (aRecoil - 0.58f) / 0.42f;
			const float k = 0.64f + 0.36f * std::sin(p * kHalfPi);
			aBodyScaleX *= 1.0f - (aIsTallWall ? 0.035f : 0.048f) * k;
			aBodyScaleY *= 1.0f + (aIsTorch ? 0.11f : 0.065f) * k;
			if (aIsTorch)
				aSwayTopX += 1.6f * k;
		}
		else if (aRecoil > 0.0f)
		{
			const float r = aRecoil / 0.58f;
			const float u = 1.0f - r;
			const float aSpring = std::exp(-4.0f * u) * std::cos(11.0f * u) * SmoothStep(r / 0.14f);
			aBodyScaleX *= 1.0f - (aIsTallWall ? 0.022f : 0.030f) * aSpring;
			aBodyScaleY *= 1.0f + (aIsTorch ? 0.068f : 0.040f) * aSpring;
		}

		const float aChargeScale = 1.0f + (aIsTallWall ? 0.042f : 0.055f) * aCharge;
		aBodyScaleX *= aChargeScale;
		aBodyScaleY *= aChargeScale;

		const float aDrawW = aBaseW * aBodyScaleX;
		const float aDrawH = aBaseH * aBodyScaleY;
		const float aHalfW = aDrawW * 0.5f;
		const float aCxBase = theFootX + aHitShake;

		// Smooth bottom-pinned horizontal sway (0 at base u=0, gentle full sway at top u=1) so the shield stays heavy & planted.
		for (int b = 0; b <= kRigBands; ++b)
		{
			const float u = kUStops[b];
			const float aRowSway = aSwayTopX * (u * u);
			const float aRowCx = aCxBase + aRowSway;
			aLeftX[b] = aRowCx - aHalfW;
			aRightX[b] = aRowCx + aHalfW;
			aLeftY[b] = theFootY - aDrawH * u;
			aRightY[b] = aLeftY[b];
			aTexV[b] = 1.0f - u;
		}

		aHeadMidX = aCxBase + aSwayTopX * 0.6f;
		aHeadMidY = theFootY - aDrawH * 0.62f;
		aFallbackW = aDrawW;
		aFallbackH = aDrawH;
		aFallbackCx = aCxBase + aSwayTopX * 0.35f;
		aFallbackTopY = theFootY - aDrawH;

		if (outHeadSwayX != nullptr)
			*outHeadSwayX = aHeadMidX - theFootX;
		if (outHeadBobY != nullptr)
			*outHeadBobY = aHeadMidY - (theFootY - theHeight * 0.62f);
	}
	else if (aIsMelonCatapult)
	{
		// Catapult melons (9, 16, 24, 31): grounded breathing + crisp vertical lob hop-recoil!
		const float aBreathAmp = 0.025f;
		const float aBreathWave = std::sin(aTime * 3.6f);
		float aBodyScaleX = 1.0f - aBreathWave * (aBreathAmp * 0.72f);
		float aBodyScaleY = 1.0f + aBreathWave * aBreathAmp;
		float aHopY = 0.0f;
		const float aPeakHop = (theSlot == 31) ? 7.2f : ((theSlot == 24) ? 6.6f : 6.0f);

		// Beat 1: Grounded crouch anticipation.
		if (aWindup > 0.0f)
		{
			aBodyScaleX *= 1.0f + 0.075f * aWindup;
			aBodyScaleY *= 1.0f - 0.085f * aWindup;
		}

		// Beat 2: Crisp vertical lob hop-recoil / Beat 3: Damped spring landing settle.
		if (aRecoil > 0.58f)
		{
			const float p = (aRecoil - 0.58f) / 0.42f;
			const float k = 0.62f + 0.38f * std::sin(p * kHalfPi);
			aHopY -= aPeakHop * k;
			aBodyScaleX *= 1.0f - 0.06f * k;
			aBodyScaleY *= 1.0f + 0.12f * k;
		}
		else if (aRecoil > 0.0f)
		{
			const float r = aRecoil / 0.58f;
			const float u = 1.0f - r;
			const float aSpring = std::exp(-4.0f * u) * std::cos(12.0f * u) * SmoothStep(r / 0.14f);
			aHopY -= std::max(0.0f, aPeakHop * 0.62f * aSpring);
			aBodyScaleX *= 1.0f - 0.037f * aSpring;
			aBodyScaleY *= 1.0f + 0.074f * aSpring;
		}

		// Charge swell.
		const float aChargeScale = 1.0f + 0.065f * aCharge;
		aBodyScaleX *= aChargeScale;
		aBodyScaleY *= aChargeScale;

		const float aDrawW = aBaseW * aBodyScaleX;
		const float aDrawH = aBaseH * aBodyScaleY;
		const float aHalfW = aDrawW * 0.5f;
		const float aCx = theFootX + aHitShake;
		const float aFootAnchorY = theFootY + aHopY;

		for (int b = 0; b <= kRigBands; ++b)
		{
			const float u = kUStops[b];
			aLeftX[b] = aCx - aHalfW;
			aRightX[b] = aCx + aHalfW;
			aLeftY[b] = aFootAnchorY - aDrawH * u;
			aRightY[b] = aLeftY[b];
			aTexV[b] = 1.0f - u;
		}

		aHeadMidX = aCx;
		aHeadMidY = aFootAnchorY - aDrawH * 0.58f;
		aFallbackW = aDrawW;
		aFallbackH = aDrawH;
		aFallbackCx = aCx;
		aFallbackTopY = aFootAnchorY - aDrawH;

		if (outHeadSwayX != nullptr)
			*outHeadSwayX = aCx - theFootX;
		if (outHeadBobY != nullptr)
			*outHeadBobY = aHeadMidY - (theFootY - theHeight * 0.58f);
	}
	else
	{
		// Organic calm idle bob & gentle neck tilt (+/-0.032 rad — cohesive with vanilla PvZ1 rhythm).
		const float aIdleTiltAmp = theAnim.mIsAsleep ? 0.015f : 0.032f;
		const float aIdleSwayAmp = theAnim.mIsAsleep ? 0.5f : 1.4f;
		const float aBreathAmp = theAnim.mIsAsleep ? 0.010f : 0.022f;

		float aNeckOffsetX = std::sin(aTime * 2.1f - 0.4f) * aIdleSwayAmp + aHitShake;
		float aHeadDropY = std::sin(aTime * 3.8f + 0.3f) * (theAnim.mIsAsleep ? 0.45f : 1.05f);
		float aHeadAngleRad = std::sin(aTime * 2.1f) * aIdleTiltAmp + (theAnim.mIsAsleep ? 0.06f : 0.0f);

		const float aBreathWave = std::sin(aTime * 3.8f);
		float aHeadScaleX = 1.0f - aBreathWave * (aBreathAmp * 0.72f);
		float aHeadScaleY = 1.0f + aBreathWave * aBreathAmp;

		// Beat 1: Cheek-puff anticipation right before shooting.
		if (aWindup > 0.0f)
		{
			aNeckOffsetX += -3.5f * aWindup;
			aHeadAngleRad += -0.11f * aWindup;
			aHeadScaleX *= 1.0f + 0.08f * aWindup;
			aHeadScaleY *= 1.0f + 0.06f * aWindup;
			aHeadDropY += 1.2f * aWindup;
		}

		// Beat 2: Crisp firing snap (C0-continuous into Beat 3 at aRecoil == 0.58).
		if (aRecoil > 0.58f)
		{
			const float p = (aRecoil - 0.58f) / 0.42f;
			const float k = 0.62f + 0.38f * std::sin(p * kHalfPi);
			aNeckOffsetX += 6.5f * k;
			aHeadAngleRad += 0.09f * k;
			aHeadScaleX *= 1.0f + 0.15f * k;
			aHeadScaleY *= 1.0f - 0.10f * k;
		}
		else if (aRecoil > 0.0f)
		{
			// Beat 3: Damped cosine spring follow-through returning smoothly to idle.
			const float r = aRecoil / 0.58f;
			const float u = 1.0f - r;
			const float aSpring = std::exp(-4.0f * u) * std::cos(12.0f * u) * SmoothStep(r / 0.14f);
			aNeckOffsetX += 4.03f * aSpring;
			aHeadAngleRad += 0.0558f * aSpring;
			aHeadScaleX *= 1.0f + 0.093f * aSpring;
			aHeadScaleY *= 1.0f - 0.062f * aSpring;
		}

		// Sun charge swell focused cleanly on the head.
		const float aChargeScale = 1.0f + 0.07f * aCharge;
		aHeadScaleX *= aChargeScale;
		aHeadScaleY *= aChargeScale;

		// IronChomper rhythmic chewing bite bob.
		if (aChew > 0.0f)
		{
			const float aChewWave = std::sin(aTime * 9.5f);
			aHeadAngleRad += 0.055f * aChew * aChewWave;
			aHeadScaleX *= 1.0f + 0.05f * aChew * aChewWave;
			aHeadScaleY *= 1.0f - 0.04f * aChew * aChewWave;
		}

		const float aNeckX = theFootX + aNeckOffsetX;
		const float aNeckY = theFootY - aBaseH * kNeckU + aHeadDropY;
		const float aHeadHeight = aBaseH * (1.0f - kNeckU);
		const float aCos = std::cos(aHeadAngleRad);
		const float aSin = std::sin(aHeadAngleRad);

		auto transformHeadPoint = [aNeckX, aNeckY, aCos, aSin, aHeadScaleX, aHeadScaleY](float lx, float ly, float& ox, float& oy) noexcept {
			const float sx = lx * aHeadScaleX;
			const float sy = ly * aHeadScaleY;
			ox = aNeckX + sx * aCos - sy * aSin;
			oy = aNeckY + sx * aSin + sy * aCos;
		};

		// Zone 1 [0.00, 0.22]: Grounded leaves locked flat to soil.
		aLeftX[0] = theFootX - aBaseHalfW;
		aRightX[0] = theFootX + aBaseHalfW;
		aLeftY[0] = theFootY;
		aRightY[0] = theFootY;
		aTexV[0] = 1.0f;

		aLeftX[1] = theFootX - aBaseHalfW;
		aRightX[1] = theFootX + aBaseHalfW;
		aLeftY[1] = theFootY - aBaseH * kRootU;
		aRightY[1] = aLeftY[1];
		aTexV[1] = 1.0f - kRootU;

		// Zone 2 [0.22, 0.48]: Flexible neck stem via cubic Hermite ease.
		for (int b = 2; b <= 3; ++b)
		{
			const float u = kUStops[b];
			const float s = (u - kRootU) / (kNeckU - kRootU);
			const float w = s * s * (3.0f - 2.0f * s);
			const float aCx = theFootX + aNeckOffsetX * w;
			const float aCy = (theFootY - aBaseH * u) + aHeadDropY * w;
			const float aRowHalfW = aBaseHalfW * (1.0f + (aHeadScaleX - 1.0f) * w);
			const float aRowAng = aHeadAngleRad * w;
			const float aRowCos = std::cos(aRowAng);
			const float aRowSin = std::sin(aRowAng);
			aLeftX[b] = aCx - aRowHalfW * aRowCos;
			aLeftY[b] = aCy - aRowHalfW * aRowSin;
			aRightX[b] = aCx + aRowHalfW * aRowCos;
			aRightY[b] = aCy + aRowHalfW * aRowSin;
			aTexV[b] = 1.0f - u;
		}

		// Zone 3 [0.48, 1.00]: Pure rigid 2D head pivoting around (aNeckX, aNeckY).
		transformHeadPoint(-aBaseHalfW, 0.0f, aLeftX[4], aLeftY[4]);
		transformHeadPoint( aBaseHalfW, 0.0f, aRightX[4], aRightY[4]);
		aTexV[4] = 1.0f - kNeckU;

		transformHeadPoint(-aBaseHalfW, -aHeadHeight, aLeftX[5], aLeftY[5]);
		transformHeadPoint( aBaseHalfW, -aHeadHeight, aRightX[5], aRightY[5]);
		aTexV[5] = 0.0f;

		transformHeadPoint(0.0f, -aHeadHeight * 0.5f, aHeadMidX, aHeadMidY);
		aFallbackW = aBaseW * aHeadScaleX;
		aFallbackH = aBaseH * (kNeckU + (1.0f - kNeckU) * aHeadScaleY);
		aFallbackCx = theFootX + aNeckOffsetX * 0.5f;
		aFallbackTopY = theFootY - aFallbackH + aHeadDropY * 0.5f;

		if (outHeadSwayX != nullptr)
			*outHeadSwayX = aHeadMidX - theFootX;
		if (outHeadBobY != nullptr)
			*outHeadBobY = aHeadMidY - (theFootY - theHeight * 0.74f);
	}

	float aMinX = aLeftX[0];
	float aMaxX = aRightX[0];
	float aMinY = aLeftY[0];
	float aMaxY = aLeftY[0];
	for (int b = 0; b <= kRigBands; ++b)
	{
		aMinX = std::min(aMinX, std::min(aLeftX[b], aRightX[b]));
		aMaxX = std::max(aMaxX, std::max(aLeftX[b], aRightX[b]));
		aMinY = std::min(aMinY, std::min(aLeftY[b], aRightY[b]));
		aMaxY = std::max(aMaxY, std::max(aLeftY[b], aRightY[b]));
	}

	if (!RectIntersectsClip(g, aMinX - 36.0f, aMinY - 36.0f, (aMaxX - aMinX) + 72.0f, (aMaxY - aMinY) + 72.0f))
		return true;

	Sexy::GraphicsStateGuard aGuard(*g);
	g->SetLinearBlend(true);

	Sexy::Image* aGlow = (aVfx != nullptr)
		? static_cast<Sexy::Image*>(aVfx->EnsureGlowImage())
		: nullptr;
	const Sexy::Rect aSrcRect(0, 0, aImg->GetWidth(), aImg->GetHeight());
	const Sexy::Rect aDstRect(
		RoundToInt(aFallbackCx - aFallbackW * 0.5f),
		RoundToInt(aFallbackTopY),
		std::max(1, RoundToInt(aFallbackW)),
		std::max(1, RoundToInt(aFallbackH)));

	// Layer 1: Soft additive aura bloom behind the plant (sun charge / overdrive / hero).
	if (aGlow != nullptr && (aCharge > 0.05f || theAnim.mOverdrive || theAnim.mIsHero))
	{
		const float aPulse = 0.85f + 0.15f * std::sin(aTime * 5.2f);
		float aAuraAlpha01 = 0.0f;
		Sexy::Color aAuraColor(255, 228, 118, 255);
		if (aCharge > 0.05f)
		{
			aAuraAlpha01 = aCharge * 0.62f;
			aAuraColor = Sexy::Color(255, 232, 112, 255);
		}
		if (theAnim.mOverdrive && 0.36f * aPulse > aAuraAlpha01)
		{
			aAuraAlpha01 = 0.36f * aPulse;
			aAuraColor = Sexy::Color(255, 206, 92, 255);
		}
		if (theAnim.mIsHero && 0.44f * aPulse > aAuraAlpha01)
		{
			aAuraAlpha01 = 0.44f * aPulse;
			aAuraColor = Sexy::Color(255, 226, 124, 255);
		}

		const int aAuraAlpha = ClampByte(RoundToInt(aAuraAlpha01 * 255.0f));
		if (aAuraAlpha > 4)
		{
			const float aGlowCx = (theFootX + aHeadMidX) * 0.5f;
			const float aGlowCy = theFootY - aBaseH * 0.50f;
			const float aGlowRx = (aBaseHalfW * (1.28f + 0.25f * aCharge));
			const float aGlowRy = aBaseH * (0.62f + 0.12f * aCharge);
			const Sexy::Rect aGlowDst(
				RoundToInt(aGlowCx - aGlowRx),
				RoundToInt(aGlowCy - aGlowRy),
				std::max(1, RoundToInt(aGlowRx * 2.0f)),
				std::max(1, RoundToInt(aGlowRy * 2.0f)));
			const Sexy::Rect aGlowSrc(0, 0, aGlow->GetWidth(), aGlow->GetHeight());

			g->SetDrawMode(Sexy::Graphics::DRAWMODE_ADDITIVE);
			g->mFilter = Sexy::ImageFilter::None;
			g->SetColorizeImages(true);
			g->SetColor(WithAlpha(aAuraColor, aAuraAlpha));
			g->DrawImage(aGlow, aGlowDst, aGlowSrc);

			if (theAnim.mIsHero)
			{
				const float aHeroRx = aGlowRx * 0.78f;
				const float aHeroRy = aGlowRy * 0.78f;
				const Sexy::Rect aHeroDst(
					RoundToInt(aGlowCx - aHeroRx),
					RoundToInt(aGlowCy - aHeroRy),
					std::max(1, RoundToInt(aHeroRx * 2.0f)),
					std::max(1, RoundToInt(aHeroRy * 2.0f)));
				g->SetColor(MakeColor(126, 246, 255, ClampByte(RoundToInt(static_cast<float>(aAuraAlpha) * 0.45f))));
				g->DrawImage(aGlow, aHeroDst, aGlowSrc);
			}
		}
	}

	// Vertex color tint: normal white, cool dim blue-gray when asleep, warm golden sheen in overdrive.
	Sexy::Color aBaseTint = Sexy::Color::White;
	if (theAnim.mIsAsleep)
		aBaseTint = Sexy::Color(156, 174, 212, 232);
	else if (theAnim.mOverdrive)
		aBaseTint = Sexy::Color(255, 240, 198, 255);

	const bool aMeshFullyInClip = RectFullyInsideClip(
		g, aMinX - 1.0f, aMinY - 1.0f, (aMaxX - aMinX) + 2.0f, (aMaxY - aMinY) + 2.0f);

	Sexy::TriVertex aTris[kRigBands * 2][3];
	auto fillMeshColors = [&aLeftX, &aLeftY, &aRightX, &aRightY, &aTexV, &aTris](uint32_t theColor) noexcept {
		for (int b = 0; b < kRigBands; ++b)
		{
			const int t0 = b * 2;
			const int t1 = t0 + 1;
			aTris[t0][0] = Sexy::TriVertex(aLeftX[b],      aLeftY[b],      0.0f, aTexV[b],      theColor);
			aTris[t0][1] = Sexy::TriVertex(aRightX[b],     aRightY[b],     1.0f, aTexV[b],      theColor);
			aTris[t0][2] = Sexy::TriVertex(aRightX[b + 1], aRightY[b + 1], 1.0f, aTexV[b + 1],  theColor);
			aTris[t1][0] = Sexy::TriVertex(aLeftX[b],      aLeftY[b],      0.0f, aTexV[b],      theColor);
			aTris[t1][1] = Sexy::TriVertex(aRightX[b + 1], aRightY[b + 1], 1.0f, aTexV[b + 1],  theColor);
			aTris[t1][2] = Sexy::TriVertex(aLeftX[b + 1],  aLeftY[b + 1],  0.0f, aTexV[b + 1],  theColor);
		}
	};

	// Layer 2: Main 3-zone Flash-bone articulated hybrid plant sprite.
	g->SetDrawMode(Sexy::Graphics::DRAWMODE_NORMAL);
	g->mFilter = Sexy::ImageFilter::None;
	if (aMeshFullyInClip)
	{
		fillMeshColors(PackTriColor(aBaseTint));
		g->SetColorizeImages(false);
		g->DrawTrianglesTex(aImg, aTris, kRigBands * 2);
	}
	else
	{
		g->SetColorizeImages(true);
		g->SetColor(aBaseTint);
		g->DrawImage(aImg, aDstRect, aSrcRect);
	}

	// Layer 3: Silhouette white-gold flash (hit flash / hover highlight / fusion birth flash).
	const float aBirthFlash = (aBirth < 0.45f) ? (1.0f - aBirth / 0.45f) : 0.0f;
	const int aFlashAlpha = std::clamp(
		RoundToInt(aHit * 170.0f + (theAnim.mHighlighted ? 65.0f : 0.0f) + aBirthFlash * 190.0f),
		0, 220);
	if (aFlashAlpha > 4)
	{
		const Sexy::Color aFlashColor = MakeColor(255, 248, 226, aFlashAlpha);
		g->SetDrawMode(Sexy::Graphics::DRAWMODE_ADDITIVE);
		g->mFilter = Sexy::ImageFilter::White;
		if (aMeshFullyInClip)
		{
			fillMeshColors(PackTriColor(aFlashColor));
			g->SetColorizeImages(false);
			g->DrawTrianglesTex(aImg, aTris, kRigBands * 2);
		}
		else
		{
			g->SetColorizeImages(true);
			g->SetColor(aFlashColor);
			g->DrawImage(aImg, aDstRect, aSrcRect);
		}
		g->mFilter = Sexy::ImageFilter::None;
	}

	return true;
}

void DrawProjectileTrail(
	Sexy::Graphics* g,
	float theCx,
	float theCy,
	int theFusionEffect,
	bool theIsHeroUlt,
	float thePhase,
	float theAngleRad)
{
	if (g == nullptr || (theFusionEffect == 0 && !theIsHeroUlt))
		return;

	Sexy::Color aCoreColor(255, 248, 208, 255);
	Sexy::Color aOuterStart(255, 212, 74, 255);
	Sexy::Color aOuterEnd(255, 196, 62, 255);
	Sexy::Color aMoteColorB(255, 232, 132, 255);
	float aTrailLen = 34.0f;
	float aHalfH = 6.6f;
	float aOuterPeakAlpha = 0.44f;
	float aCorePeakAlpha = 0.56f;

	switch (theFusionEffect)
	{
	case 1: // SunPea: luminous golden comet
		aCoreColor = Sexy::Color(255, 250, 206, 255);
		aOuterStart = Sexy::Color(255, 212, 68, 255);
		aOuterEnd = Sexy::Color(255, 178, 42, 255);
		aMoteColorB = Sexy::Color(255, 242, 168, 255);
		aTrailLen = 34.0f;
		aHalfH = 6.5f;
		break;
	case 2: // ArmorPeaKnockback: heavy bronze-olive slipstream
		aCoreColor = Sexy::Color(238, 248, 216, 255);
		aOuterStart = Sexy::Color(178, 206, 126, 255);
		aOuterEnd = Sexy::Color(198, 168, 96, 255);
		aMoteColorB = Sexy::Color(226, 198, 118, 255);
		aTrailLen = 32.0f;
		aHalfH = 6.8f;
		aOuterPeakAlpha = 0.38f;
		aCorePeakAlpha = 0.48f;
		break;
	case 3: // FrostFlameShock: electric sapphire-to-cyan blue-flame comet
		aCoreColor = Sexy::Color(224, 252, 255, 255);
		aOuterStart = Sexy::Color(52, 184, 255, 255);
		aOuterEnd = Sexy::Color(28, 108, 248, 255);
		aMoteColorB = Sexy::Color(156, 244, 255, 255);
		aTrailLen = 42.0f;
		aHalfH = 7.8f;
		aOuterPeakAlpha = 0.54f;
		aCorePeakAlpha = 0.64f;
		break;
	case 4: // TwinFrost: sleek crystalline frost stream
		aCoreColor = Sexy::Color(232, 252, 255, 255);
		aOuterStart = Sexy::Color(102, 208, 255, 255);
		aOuterEnd = Sexy::Color(148, 232, 255, 255);
		aMoteColorB = Sexy::Color(220, 248, 255, 255);
		aTrailLen = 36.0f;
		aHalfH = 6.8f;
		break;
	case 5: // CherrySplash: hot crimson comet
		aCoreColor = Sexy::Color(255, 232, 186, 255);
		aOuterStart = Sexy::Color(255, 64, 72, 255);
		aOuterEnd = Sexy::Color(255, 138, 42, 255);
		aMoteColorB = Sexy::Color(255, 198, 92, 255);
		aTrailLen = 40.0f;
		aHalfH = 7.6f;
		aOuterPeakAlpha = 0.50f;
		aCorePeakAlpha = 0.60f;
		break;
	case 6: // Blue Frostfire Melon: heavy electric sapphire-cyan frostfire wake
		aCoreColor = Sexy::Color(228, 254, 255, 255);
		aOuterStart = Sexy::Color(62, 198, 255, 255);
		aOuterEnd = Sexy::Color(26, 106, 242, 255);
		aMoteColorB = Sexy::Color(158, 244, 255, 255);
		aTrailLen = 44.0f;
		aHalfH = 9.0f;
		aOuterPeakAlpha = 0.56f;
		aCorePeakAlpha = 0.64f;
		break;
	case 7: // FrostFlameChill: crisp pale-cyan breeze trail
		aCoreColor = Sexy::Color(236, 254, 255, 255);
		aOuterStart = Sexy::Color(118, 226, 255, 255);
		aOuterEnd = Sexy::Color(174, 244, 255, 255);
		aMoteColorB = Sexy::Color(232, 252, 255, 255);
		aTrailLen = 34.0f;
		aHalfH = 6.4f;
		break;
	case 8: // BlueFrostfire: supercharged BlueTorch sapphire-cyan plasma comet
		aCoreColor = Sexy::Color(232, 254, 255, 255);
		aOuterStart = Sexy::Color(64, 206, 255, 255);
		aOuterEnd = Sexy::Color(24, 110, 255, 255);
		aMoteColorB = Sexy::Color(180, 248, 255, 255);
		aTrailLen = 46.0f;
		aHalfH = 8.4f;
		aOuterPeakAlpha = 0.58f;
		aCorePeakAlpha = 0.68f;
		break;
	case 9: // UltimateBlueGatling: hyper-velocity sapphire-gold lance comet
		aCoreColor = Sexy::Color(240, 254, 255, 255);
		aOuterStart = Sexy::Color(68, 218, 255, 255);
		aOuterEnd = Sexy::Color(118, 86, 255, 255);
		aMoteColorB = Sexy::Color(255, 232, 128, 255);
		aTrailLen = 52.0f;
		aHalfH = 8.8f;
		aOuterPeakAlpha = 0.62f;
		aCorePeakAlpha = 0.74f;
		break;
	case 10: // UltimateFrostfireTri: celestial triple-lane frostfire comet
		aCoreColor = Sexy::Color(236, 254, 255, 255);
		aOuterStart = Sexy::Color(92, 230, 255, 255);
		aOuterEnd = Sexy::Color(48, 132, 255, 255);
		aMoteColorB = Sexy::Color(255, 238, 152, 255);
		aTrailLen = 50.0f;
		aHalfH = 8.8f;
		aOuterPeakAlpha = 0.60f;
		aCorePeakAlpha = 0.72f;
		break;
	case 11: // UltimateFrostfireMelon: massive sapphire-violet meteor wake
		aCoreColor = Sexy::Color(236, 254, 255, 255);
		aOuterStart = Sexy::Color(64, 212, 255, 255);
		aOuterEnd = Sexy::Color(114, 72, 255, 255);
		aMoteColorB = Sexy::Color(192, 248, 255, 255);
		aTrailLen = 56.0f;
		aHalfH = 10.6f;
		aOuterPeakAlpha = 0.64f;
		aCorePeakAlpha = 0.74f;
		break;
	case 12: // UltimateSolarCannon: golden-crimson solar plasma shell
		aCoreColor = Sexy::Color(255, 252, 216, 255);
		aOuterStart = Sexy::Color(255, 202, 66, 255);
		aOuterEnd = Sexy::Color(255, 76, 62, 255);
		aMoteColorB = Sexy::Color(255, 238, 132, 255);
		aTrailLen = 54.0f;
		aHalfH = 9.4f;
		aOuterPeakAlpha = 0.64f;
		aCorePeakAlpha = 0.74f;
		break;
	case 13: // ApexOmniBolt (Tier-3 ApexOmniPea): cyan-frostfire + solar-gold + cherry-crimson sovereign comet
		aCoreColor = Sexy::Color(255, 252, 224, 255);
		aOuterStart = Sexy::Color(86, 236, 255, 255);
		aOuterEnd = Sexy::Color(255, 94, 72, 255);
		aMoteColorB = Sexy::Color(255, 216, 92, 255);
		aTrailLen = 64.0f;
		aHalfH = 11.4f;
		aOuterPeakAlpha = 0.70f;
		aCorePeakAlpha = 0.80f;
		break;
	case 14: // ApexAstralComet (Tier-3 ApexAstralMelon): starlight-gold + astral-violet + celestial-cyan galactic meteor
		aCoreColor = Sexy::Color(255, 248, 218, 255);
		aOuterStart = Sexy::Color(162, 114, 255, 255);
		aOuterEnd = Sexy::Color(58, 214, 255, 255);
		aMoteColorB = Sexy::Color(255, 224, 118, 255);
		aTrailLen = 68.0f;
		aHalfH = 12.6f;
		aOuterPeakAlpha = 0.72f;
		aCorePeakAlpha = 0.82f;
		break;
	case 15: // ApexAbyssalSpore (Tier-3 ApexAbyssalGloom): orchid-crimson + abyssal-violet + void-indigo spiral vortex
		aCoreColor = Sexy::Color(255, 198, 244, 255);
		aOuterStart = Sexy::Color(224, 58, 146, 255);
		aOuterEnd = Sexy::Color(92, 42, 198, 255);
		aMoteColorB = Sexy::Color(255, 112, 152, 255);
		aTrailLen = 60.0f;
		aHalfH = 11.8f;
		aOuterPeakAlpha = 0.70f;
		aCorePeakAlpha = 0.78f;
		break;
	default:
		break;
	}

	if (theIsHeroUlt)
	{
		if (theFusionEffect == 0)
		{
			aCoreColor = Sexy::Color(255, 252, 218, 255);
			aOuterStart = Sexy::Color(255, 216, 78, 255);
			aOuterEnd = Sexy::Color(118, 240, 255, 255);
			aMoteColorB = Sexy::Color(255, 238, 142, 255);
			aTrailLen = 48.0f;
			aHalfH = 8.6f;
		}
		else
		{
			aCoreColor = LerpColor(aCoreColor, Sexy::Color(255, 252, 218, 255), 0.55f);
			aOuterStart = LerpColor(aOuterStart, Sexy::Color(255, 220, 86, 255), 0.42f);
			aTrailLen += 11.0f;
			aHalfH *= 1.18f;
		}
		aOuterPeakAlpha = std::max(aOuterPeakAlpha, std::min(0.76f, aOuterPeakAlpha + 0.12f));
		aCorePeakAlpha = std::max(aCorePeakAlpha, std::min(0.86f, aCorePeakAlpha + 0.14f));
	}

	const float aCosA = std::cos(theAngleRad);
	const float aSinA = std::sin(theAngleRad);
	auto rotX = [theCx, aCosA, aSinA](float dx, float dy) noexcept { return theCx + dx * aCosA - dy * aSinA; };
	auto rotY = [theCy, aCosA, aSinA](float dx, float dy) noexcept { return theCy + dx * aSinA + dy * aCosA; };

	const float aPadBox = aTrailLen + aHalfH * 2.0f + 14.0f;
	if (!RectIntersectsClip(g, theCx - aPadBox, theCy - aPadBox, aPadBox * 2.0f, aPadBox * 2.0f))
		return;

	Sexy::GraphicsStateGuard aGuard(*g);
	g->SetDrawMode(Sexy::Graphics::DRAWMODE_ADDITIVE);
	g->SetLinearBlend(true);
	g->mFilter = Sexy::ImageFilter::None;

	Sexy::Image* aWhite = GetActiveWhiteTex();
	Sexy::Image* aGlow = GetActiveGlowTex();

	auto wrap01 = [](float v) noexcept {
		const float w = std::fmod(v, 1.0f);
		return w < 0.0f ? w + 1.0f : w;
	};

	const bool aRibbonInClip = (aWhite != nullptr) &&
		RectFullyInsideClip(g, theCx - aPadBox, theCy - aPadBox, aPadBox * 2.0f, aPadBox * 2.0f);

	if (aRibbonInClip)
	{
		g->SetColorizeImages(false);
		TriBatcher aBatch(g, aWhite);

		constexpr int kSegs = 6;
		auto emitCometRibbon = [&](float theLen, float theHalfH, float thePeakAlpha, float theAlphaExp, bool theInnerCore) {
			float aXs[kSegs + 1];
			float aYs[kSegs + 1];
			float aNx[kSegs + 1];
			float aNy[kSegs + 1];
			uint32_t aColSpine[kSegs + 1];
			uint32_t aColEdge[kSegs + 1];

			for (int i = 0; i <= kSegs; ++i)
			{
				const float t = static_cast<float>(i) / static_cast<float>(kSegs);
				const float lx = 1.0f - theLen * t;
				const float ly = std::sin(thePhase * 5.2f - t * 4.5f) * (1.25f * t);
				const float hw = theHalfH * (1.0f - 0.84f * std::pow(t, 0.82f));
				aXs[i] = rotX(lx, ly);
				aYs[i] = rotY(lx, ly);
				aNx[i] = -aSinA * hw;
				aNy[i] = aCosA * hw;
				const float aFade = (i == kSegs) ? 0.0f : std::pow(1.0f - t, theAlphaExp);
				const Sexy::Color aBase = theInnerCore
					? aCoreColor
					: LerpColor(aOuterStart, aOuterEnd, SmoothStep(t * 1.15f));
				const Sexy::Color aCol = ScaleAlpha(aBase, thePeakAlpha * aFade);
				aColSpine[i] = PackTriColor(aCol);
				aColEdge[i] = PackTriColorZeroAlpha(aBase);
			}

			for (int i = 0; i < kSegs; ++i)
			{
				const int j = i + 1;
				aBatch.AddQuadFlat(
					aXs[i] - aNx[i], aYs[i] - aNy[i], aColEdge[i],
					aXs[j] - aNx[j], aYs[j] - aNy[j], aColEdge[j],
					aXs[j], aYs[j], aColSpine[j],
					aXs[i], aYs[i], aColSpine[i]);
				aBatch.AddQuadFlat(
					aXs[i], aYs[i], aColSpine[i],
					aXs[j], aYs[j], aColSpine[j],
					aXs[j] + aNx[j], aYs[j] + aNy[j], aColEdge[j],
					aXs[i] + aNx[i], aYs[i] + aNy[i], aColEdge[i]);
			}
		};

		emitCometRibbon(aTrailLen, aHalfH * 1.15f, aOuterPeakAlpha, 1.60f, false);
		if (theFusionEffect >= 13 && theFusionEffect <= 15)
		{
			// Tier-3 Grand Apex braided counter-phase sovereign ribbon (zero RNG, pure phase-driven).
			constexpr int kBraidSegs = 8;
			const float aBraidAmp = (theFusionEffect == 15) ? (aHalfH * 0.62f) : (aHalfH * 0.46f);
			const float aBraidFreq = (theFusionEffect == 15) ? 7.4f : 5.6f;
			for (int s = 0; s < kBraidSegs; ++s)
			{
				const float t0 = static_cast<float>(s) / static_cast<float>(kBraidSegs);
				const float t1 = static_cast<float>(s + 1) / static_cast<float>(kBraidSegs);
				const float x0 = -t0 * aTrailLen * 0.92f;
				const float x1 = -t1 * aTrailLen * 0.92f;
				const float env0 = std::sin(t0 * kPi);
				const float env1 = std::sin(t1 * kPi);
				const float y0 = std::sin(thePhase * 4.4f - t0 * aBraidFreq) * aBraidAmp * env0;
				const float y1 = std::sin(thePhase * 4.4f - t1 * aBraidFreq) * aBraidAmp * env1;
				const float aSegAlpha0 = (1.0f - t0) * aOuterPeakAlpha * 0.85f;
				const float aSegAlpha1 = (1.0f - t1) * aOuterPeakAlpha * 0.85f;
				const Sexy::Color aBraidCol0 = LerpColor(aMoteColorB, aOuterEnd, t0);
				const Sexy::Color aBraidCol1 = LerpColor(aMoteColorB, aOuterEnd, t1);
				EmitSegmentAA(aBatch, rotX(x0, y0), rotY(x0, y0), rotX(x1, y1), rotY(x1, y1),
					2.1f * (1.0f - 0.55f * t0), ScaleAlpha(aBraidCol0, aSegAlpha0), ScaleAlpha(aBraidCol1, aSegAlpha1));
				if (theFusionEffect == 15)
				{
					// Counter-rotating abyssal twin helix strand.
					EmitSegmentAA(aBatch, rotX(x0, -y0), rotY(x0, -y0), rotX(x1, -y1), rotY(x1, -y1),
						1.8f * (1.0f - 0.55f * t0), ScaleAlpha(aOuterStart, aSegAlpha0 * 0.88f), ScaleAlpha(aOuterEnd, aSegAlpha1 * 0.88f));
				}
			}
		}
		emitCometRibbon(aTrailLen * 0.72f, aHalfH * 0.44f, aCorePeakAlpha, 1.95f, true);
		aBatch.Flush();

		const int aMoteCount = (theFusionEffect >= 13 && theFusionEffect <= 15)
			? 4
			: ((theIsHeroUlt || theFusionEffect >= 8 || theFusionEffect == 3 || theFusionEffect == 5 || theFusionEffect == 6) ? 2 : 1);
		if (aGlow != nullptr)
		{
			TriBatcher aGlowBatch(g, aGlow);
			const float aHaloRx = aTrailLen * 0.34f;
			const float aHaloRy = aHalfH * 1.32f;
			const float aHaloAlpha = theIsHeroUlt ? 0.42f : 0.32f;
			aGlowBatch.AddGlowSprite(rotX(-3.5f, 0.0f), rotY(-3.5f, 0.0f), aHaloRx, aHaloRy,
				PackTriColor(ScaleAlpha(aOuterStart, aHaloAlpha)));

			for (int m = 0; m < aMoteCount; ++m)
			{
				const float u = wrap01(thePhase * 0.22f + static_cast<float>(m) * 0.50f);
				const float aEnv = SmoothStep(u / 0.24f) * (1.0f - SmoothStep((u - 0.52f) / 0.48f));
				if (aEnv <= 0.02f)
					continue;
				const float lmx = -(10.5f + u * (aTrailLen * 0.85f));
				const float lmy = std::sin(thePhase * 3.6f + static_cast<float>(m) * 2.9f + u * 4.0f) * (2.6f * (0.35f + 0.65f * u));
				const Sexy::Color aMoteCol = (m == 0) ? aCoreColor : aMoteColorB;
				const float aHaloR = (m == 0) ? 4.2f : 3.4f;
				aGlowBatch.AddGlowSprite(rotX(lmx, lmy), rotY(lmx, lmy), aHaloR, aHaloR,
					PackTriColor(ScaleAlpha(aMoteCol, aEnv * 0.48f)));
			}
			aGlowBatch.Flush();
		}

		for (int m = 0; m < aMoteCount; ++m)
		{
			const float u = wrap01(thePhase * 0.22f + static_cast<float>(m) * 0.50f);
			const float aEnv = SmoothStep(u / 0.24f) * (1.0f - SmoothStep((u - 0.52f) / 0.48f));
			if (aEnv <= 0.04f)
				continue;
			const float lmx = -(10.5f + u * (aTrailLen * 0.85f));
			const float lmy = std::sin(thePhase * 3.6f + static_cast<float>(m) * 2.9f + u * 4.0f) * (2.6f * (0.35f + 0.65f * u));
			const float aMx = rotX(lmx, lmy);
			const float aMy = rotY(lmx, lmy);
			const Sexy::Color aMoteCol = (m == 0) ? aCoreColor : aMoteColorB;
			const float aSz = (m == 0 ? 1.85f : 1.40f) * (0.55f + 0.45f * aEnv);
			EmitDiamond(aBatch, aMx, aMy, aSz * 1.15f, aSz * 0.78f, 0.0f, ScaleAlpha(aMoteCol, aEnv * 0.82f));
		}
		aBatch.Flush();
	}
	else if (aGlow != nullptr)
	{
		// Clip-safe soft additive glow wake when projectile crosses a clip edge.
		const Sexy::Rect aGlowSrc(0, 0, aGlow->GetWidth(), aGlow->GetHeight());
		g->SetColorizeImages(true);

		const float aTailRx = aTrailLen * 0.58f;
		const float aTailRy = aHalfH * 1.15f;
		g->SetColor(ScaleAlpha(aOuterStart, aOuterPeakAlpha * 0.72f));
		g->DrawImage(aGlow,
			Sexy::Rect(
				RoundToInt(theCx - aTailRx * 1.28f),
				RoundToInt(theCy - aTailRy),
				std::max(1, RoundToInt(aTailRx * 2.0f)),
				std::max(1, RoundToInt(aTailRy * 2.0f))),
			aGlowSrc);

		const float aHeadRx = aHalfH * 1.75f;
		const float aHeadRy = aHalfH * 1.20f;
		g->SetColor(ScaleAlpha(aCoreColor, aCorePeakAlpha * 0.65f));
		g->DrawImage(aGlow,
			Sexy::Rect(
				RoundToInt(theCx - aHeadRx * 1.15f),
				RoundToInt(theCy - aHeadRy),
				std::max(1, RoundToInt(aHeadRx * 2.0f)),
				std::max(1, RoundToInt(aHeadRy * 2.0f))),
			aGlowSrc);
	}
}

// ---------------------------------------------------------------------------
// VfxManager Lifecycle & Procedural Textures
// ---------------------------------------------------------------------------

namespace
{
void AdoptStandaloneV2FusionCache(VfxManager* theVfx);
}

VfxManager::VfxManager()
{
	mNextActive = gActiveVfxHead;
	if (gActiveVfxHead != nullptr)
		gActiveVfxHead->mPrevActive = this;
	gActiveVfxHead = this;
	// Adopt any V2 fusion PNGs preloaded while outside a live Board (e.g. Main Menu Almanac).
	AdoptStandaloneV2FusionCache(this);
}

VfxManager::~VfxManager()
{
	if (mPrevActive != nullptr)
		mPrevActive->mNextActive = mNextActive;
	else if (gActiveVfxHead == this)
		gActiveVfxHead = mNextActive;

	if (mNextActive != nullptr)
		mNextActive->mPrevActive = mPrevActive;

	mPrevActive = nullptr;
	mNextActive = nullptr;
}

void VfxManager::Clear()
{
	mParticleCount = 0;
	mRingCount = 0;
	mPillarCount = 0;
	mWashCount = 0;
	mImpactFx.Clear();
	mCosmeticRng = kDefaultRngSeed;
}

void VfxManager::TriggerImpactFx(
	int theFlashTicks,
	int theShakeTicks,
	float theShakeAmp,
	const Sexy::Color& theFlashCol)
{
	const int aFlashTicks = std::max(0, theFlashTicks);
	if (aFlashTicks > 0 && aFlashTicks >= mImpactFx.mFlashTicks)
	{
		mImpactFx.mFlashTicks = aFlashTicks;
		mImpactFx.mFlashMaxTicks = aFlashTicks;
		mImpactFx.mFlashColor = MakeColor(
			theFlashCol.mRed,
			theFlashCol.mGreen,
			theFlashCol.mBlue,
			std::min(ClampByte(theFlashCol.mAlpha), 115));
	}

	const int aShakeTicks = std::max(0, theShakeTicks);
	const float aShakeAmp = std::max(0.0f, theShakeAmp);
	float aCurRemAmp = 0.0f;
	if (mImpactFx.mShakeTicks > 0 && mImpactFx.mShakeMaxTicks > 0)
	{
		const float aRemRatio = Clamp01(
			static_cast<float>(mImpactFx.mShakeTicks) / static_cast<float>(mImpactFx.mShakeMaxTicks));
		aCurRemAmp = mImpactFx.mShakeAmp * aRemRatio * aRemRatio;
	}
	if (aShakeTicks > 0 && aShakeAmp > 0.0f && aShakeAmp >= aCurRemAmp)
	{
		mImpactFx.mShakeTicks = aShakeTicks;
		mImpactFx.mShakeMaxTicks = aShakeTicks;
		mImpactFx.mShakeAmp = aShakeAmp;
		mImpactFx.mShakePhase = 0.0f;
	}
}

void VfxManager::UpdateImpactFx() noexcept
{
	if (mImpactFx.mFlashTicks > 0)
	{
		--mImpactFx.mFlashTicks;
		if (mImpactFx.mFlashTicks <= 0)
		{
			mImpactFx.mFlashTicks = 0;
			mImpactFx.mFlashMaxTicks = 0;
		}
	}

	if (mImpactFx.mShakeTicks > 0)
	{
		--mImpactFx.mShakeTicks;
		mImpactFx.mShakePhase += 1.0f;
		if (mImpactFx.mShakeTicks <= 0)
		{
			mImpactFx.mShakeTicks = 0;
			mImpactFx.mShakeMaxTicks = 0;
			mImpactFx.mShakeAmp = 0.0f;
			mImpactFx.mShakePhase = 0.0f;
		}
	}
}

void VfxManager::GetShakeOffset(float& outX, float& outY) const noexcept
{
	if (mImpactFx.mShakeTicks <= 0 || mImpactFx.mShakeMaxTicks <= 0 || mImpactFx.mShakeAmp <= 0.0f)
	{
		outX = 0.0f;
		outY = 0.0f;
		return;
	}
	const float aRatio = Clamp01(
		static_cast<float>(mImpactFx.mShakeTicks) / static_cast<float>(mImpactFx.mShakeMaxTicks));
	const float aDecay = aRatio * aRatio;
	const float aAmp = mImpactFx.mShakeAmp * aDecay;
	const float aPhase = mImpactFx.mShakePhase;
	outX = std::sin(aPhase * 1.17f + 0.85f) * aAmp;
	outY = std::cos(aPhase * 1.49f + 0.35f) * (aAmp * 0.85f);
}

Sexy::MemoryImage* VfxManager::EnsureWhiteImage()
{
	if (mWhiteImage != nullptr && mWhiteImage->mBits != nullptr)
		return mWhiteImage.get();

	if (Sexy::gSexyAppBase == nullptr || Sexy::gSexyAppBase->mGLInterface == nullptr)
		return nullptr;

	if (mWhiteImage == nullptr)
		mWhiteImage = std::make_unique<Sexy::MemoryImage>(Sexy::gSexyAppBase);

	constexpr int kPixels = kWhiteTexSize * kWhiteTexSize;
	mWhiteImage->mWidth = kWhiteTexSize;
	mWhiteImage->mHeight = kWhiteTexSize;
	mWhiteImage->mBits = std::make_unique<uint32_t[]>(kPixels + 1);
	for (int i = 0; i < kPixels; ++i)
		mWhiteImage->mBits[i] = 0xFFFFFFFFu;
	mWhiteImage->mBits[kPixels] = Sexy::MEMORYCHECK_ID;
	mWhiteImage->mHasTrans = true;
	mWhiteImage->mHasAlpha = true;
	mWhiteImage->mPurgeBits = false;
	mWhiteImage->BitsChanged();
	return mWhiteImage.get();
}

Sexy::MemoryImage* VfxManager::EnsureGlowImage()
{
	if (mGlowImage != nullptr && mGlowImage->mBits != nullptr)
		return mGlowImage.get();

	if (Sexy::gSexyAppBase == nullptr || Sexy::gSexyAppBase->mGLInterface == nullptr)
		return nullptr;

	if (mGlowImage == nullptr)
		mGlowImage = std::make_unique<Sexy::MemoryImage>(Sexy::gSexyAppBase);

	constexpr int kPixels = kGlowTexSize * kGlowTexSize;
	mGlowImage->mWidth = kGlowTexSize;
	mGlowImage->mHeight = kGlowTexSize;
	mGlowImage->mBits = std::make_unique<uint32_t[]>(kPixels + 1);

	const float half = (static_cast<float>(kGlowTexSize) - 1.0f) * 0.5f;
	const float norm = half - 0.5f; // guarantees exact alpha == 0 along the 1px border
	for (int y = 0; y < kGlowTexSize; ++y)
	{
		const float dy = (static_cast<float>(y) - half) / norm;
		for (int x = 0; x < kGlowTexSize; ++x)
		{
			const float dx = (static_cast<float>(x) - half) / norm;
			const float r2 = dx * dx + dy * dy;
			uint32_t alpha = 0u;
			if (r2 < 1.0f)
			{
				const float r = std::sqrt(r2);
				const float gauss = std::exp(-3.8f * r2);
				const float edgeFade = SmoothStep((1.0f - r) / 0.28f);
				alpha = static_cast<uint32_t>(std::clamp(gauss * edgeFade * 255.0f + 0.5f, 0.0f, 255.0f));
			}
			mGlowImage->mBits[y * kGlowTexSize + x] = (alpha << 24) | 0x00FFFFFFu;
		}
	}
	mGlowImage->mBits[kPixels] = Sexy::MEMORYCHECK_ID;
	mGlowImage->mHasTrans = true;
	mGlowImage->mHasAlpha = true;
	mGlowImage->mPurgeBits = false;
	mGlowImage->BitsChanged();
	return mGlowImage.get();
}

Sexy::MemoryImage* VfxManager::EnsureFusionPortrait(int theSlot)
{
	if (theSlot < 1 || theSlot > FUSION_PORTRAIT_COUNT)
		return nullptr;

	const size_t aIdx = static_cast<size_t>(theSlot - 1);
	if (mFusionPortraits[aIdx] != nullptr && mFusionPortraits[aIdx]->mBits != nullptr)
		return mFusionPortraits[aIdx].get();
	if (mFusionPortraitAttempted[aIdx])
		return mFusionPortraits[aIdx].get();

	if (Sexy::gSexyAppBase == nullptr)
		return nullptr;

	mFusionPortraitAttempted[aIdx] = true;

	const std::string aPrimaryPath = std::format("assets/fusions/fusion_{:02d}.png", theSlot);
	std::unique_ptr<ImageLib::Image> aLoaded(ImageLib::GetImage(aPrimaryPath, false));
	if (!aLoaded)
	{
		const std::string aFallbackPath = std::format("../assets/fusions/fusion_{:02d}.png", theSlot);
		aLoaded.reset(ImageLib::GetImage(aFallbackPath, false));
	}
	if (!aLoaded || aLoaded->mWidth <= 0 || aLoaded->mHeight <= 0 || aLoaded->GetBits() == nullptr)
		return nullptr;

	const int aW = aLoaded->mWidth;
	const int aH = aLoaded->mHeight;
	const size_t aPixelCount = static_cast<size_t>(aW) * static_cast<size_t>(aH);

	auto aMemImg = std::make_unique<Sexy::MemoryImage>(Sexy::gSexyAppBase);
	aMemImg->Create(aW, aH);
	uint32_t* aDstBits = aMemImg->GetBits();
	if (aDstBits == nullptr)
		return nullptr;

	std::memcpy(aDstBits, aLoaded->GetBits(), aPixelCount * sizeof(uint32_t));
	aDstBits[aPixelCount] = Sexy::MEMORYCHECK_ID;
	aMemImg->mHasAlpha = true;
	aMemImg->mHasTrans = true;
	aMemImg->mPurgeBits = false;
	aMemImg->BitsChanged();

	mFusionPortraits[aIdx] = std::move(aMemImg);
	return mFusionPortraits[aIdx].get();
}

Sexy::MemoryImage* VfxManager::EnsureFusionSprite(int theSlot)
{
	if (theSlot < 1 || theSlot > FUSION_PORTRAIT_COUNT)
		return nullptr;

	const size_t aIdx = static_cast<size_t>(theSlot - 1);
	if (mFusionSprites[aIdx] != nullptr && mFusionSprites[aIdx]->mBits != nullptr)
		return mFusionSprites[aIdx].get();
	if (mFusionSpriteAttempted[aIdx])
		return mFusionSprites[aIdx].get();

	if (Sexy::gSexyAppBase == nullptr)
		return nullptr;

	mFusionSpriteAttempted[aIdx] = true;

	const std::string aPrimaryPath = std::format("assets/fusions/sprite_{:02d}.png", theSlot);
	std::unique_ptr<ImageLib::Image> aLoaded(ImageLib::GetImage(aPrimaryPath, false));
	if (!aLoaded)
	{
		const std::string aFallbackPath = std::format("../assets/fusions/sprite_{:02d}.png", theSlot);
		aLoaded.reset(ImageLib::GetImage(aFallbackPath, false));
	}
	if (!aLoaded || aLoaded->mWidth <= 0 || aLoaded->mHeight <= 0 || aLoaded->GetBits() == nullptr)
		return nullptr;

	const int aW = aLoaded->mWidth;
	const int aH = aLoaded->mHeight;
	const size_t aPixelCount = static_cast<size_t>(aW) * static_cast<size_t>(aH);

	auto aMemImg = std::make_unique<Sexy::MemoryImage>(Sexy::gSexyAppBase);
	aMemImg->Create(aW, aH);
	uint32_t* aDstBits = aMemImg->GetBits();
	if (aDstBits == nullptr)
		return nullptr;

	std::memcpy(aDstBits, aLoaded->GetBits(), aPixelCount * sizeof(uint32_t));
	aDstBits[aPixelCount] = Sexy::MEMORYCHECK_ID;
	aMemImg->mHasAlpha = true;
	aMemImg->mHasTrans = true;
	aMemImg->mPurgeBits = false;
	aMemImg->BitsChanged();

	mFusionSprites[aIdx] = std::move(aMemImg);
	return mFusionSprites[aIdx].get();
}

namespace
{

int GetV2FusionIndex(LevelingSystem::PlantFusionType theFusion) noexcept
{
	switch (theFusion)
	{
	case LevelingSystem::PlantFusionType::FUSION_V2_ICE_FUME:      return 0;
	case LevelingSystem::PlantFusionType::FUSION_V2_ICE_GLOOM:     return 1;
	case LevelingSystem::PlantFusionType::FUSION_V2_BUTTER_GLOOM:  return 2;
	case LevelingSystem::PlantFusionType::FUSION_V2_CAB_KERNEL:    return 3;
	case LevelingSystem::PlantFusionType::FUSION_V2_TRIFROST_PULT: return 4;
	case LevelingSystem::PlantFusionType::FUSION_V2_SUN_PUMPKIN:   return 5;
	case LevelingSystem::PlantFusionType::FUSION_V2_SUPER_PULT:    return 6;
	default:                                                       return -1;
	}
}

const char* GetV2FusionSpriteFilename(int theIdx) noexcept
{
	static constexpr const char* kSpriteFiles[VfxManager::V2_FUSION_ASSET_COUNT] = {
		"v2_sprite_ice_fume.png",
		"v2_sprite_ice_gloom.png",
		"v2_sprite_butter_gloom.png",
		"v2_sprite_cab_kernel.png",
		"v2_sprite_trifrost_pult.png",
		"v2_sprite_sun_pumpkin.png",
		"v2_sprite_super_pult.png"
	};
	return (theIdx >= 0 && theIdx < VfxManager::V2_FUSION_ASSET_COUNT) ? kSpriteFiles[theIdx] : nullptr;
}

const char* GetV2FusionCardFilename(int theIdx) noexcept
{
	static constexpr const char* kCardFiles[VfxManager::V2_FUSION_ASSET_COUNT] = {
		"v2_card_ice_fume.png",
		"v2_card_ice_gloom.png",
		"v2_card_butter_gloom.png",
		"v2_card_cab_kernel.png",
		"v2_card_trifrost_pult.png",
		"v2_card_sun_pumpkin.png",
		"v2_card_super_pult.png"
	};
	return (theIdx >= 0 && theIdx < VfxManager::V2_FUSION_ASSET_COUNT) ? kCardFiles[theIdx] : nullptr;
}

int GetV2BoneGlobalSlot(int theRigIdx, int thePartIndex) noexcept
{
	static constexpr int kOffsets[VfxManager::V2_FUSION_ASSET_COUNT] = { 0, 6, 14, 28, 39, 48, 52 };
	static constexpr int kCounts[VfxManager::V2_FUSION_ASSET_COUNT]  = { 6, 8, 14, 11, 9, 4, 9 };
	if (theRigIdx < 0 || theRigIdx >= VfxManager::V2_FUSION_ASSET_COUNT)
		return -1;
	if (thePartIndex < 0 || thePartIndex >= kCounts[theRigIdx])
		return -1;
	return kOffsets[theRigIdx] + thePartIndex;
}

const char* GetV2BoneRelPath(int theGlobalSlot) noexcept
{
	static constexpr const char* kBonePaths[VfxManager::V2_BONE_PART_COUNT] = {
		// FUSION_V2_ICE_FUME (0..5)
		"parts/ice_fume/stem.png",
		"parts/ice_fume/blink1.png",
		"parts/ice_fume/blink2.png",
		"parts/ice_fume/cap.png",
		"parts/ice_fume/spout.png",
		"parts/ice_fume/muzzle.png",
		// FUSION_V2_ICE_GLOOM (6..13)
		"parts/ice_gloom/base.png",
		"parts/ice_gloom/nozzles_back.png",
		"parts/ice_gloom/head_core.png",
		"parts/ice_gloom/nozzles_front1.png",
		"parts/ice_gloom/nozzles_front2.png",
		"parts/ice_gloom/nozzles_front3.png",
		"parts/ice_gloom/crystal_cap.png",
		"parts/ice_gloom/eyes_face.png",
		// FUSION_V2_BUTTER_GLOOM (14..27)
		"parts/butter_gloom/base.png",
		"parts/butter_gloom/head.png",
		"parts/butter_gloom/stem1.png",
		"parts/butter_gloom/stem2.png",
		"parts/butter_gloom/stem3.png",
		"parts/butter_gloom/shooter1y.png",
		"parts/butter_gloom/shooter2y.png",
		"parts/butter_gloom/shooter3y.png",
		"parts/butter_gloom/shooter4.png",
		"parts/butter_gloom/shooter5.png",
		"parts/butter_gloom/face1.png",
		"parts/butter_gloom/face2.png",
		"parts/butter_gloom/blink1.png",
		"parts/butter_gloom/blink2.png",
		// FUSION_V2_CAB_KERNEL (28..38)
		"parts/cab_kernel/base_back.png",
		"parts/cab_kernel/cup_back.png",
		"parts/cab_kernel/proj_cabbage.png",
		"parts/cab_kernel/proj_butter.png",
		"parts/cab_kernel/cup_front.png",
		"parts/cab_kernel/arm.png",
		"parts/cab_kernel/head.png",
		"parts/cab_kernel/blink1.png",
		"parts/cab_kernel/blink2.png",
		"parts/cab_kernel/eyebrows.png",
		"parts/cab_kernel/base_front.png",
		// FUSION_V2_TRIFROST_PULT (39..47)
		"parts/trifrost_pult/husk_base.png",
		"parts/trifrost_pult/cup_back.png",
		"parts/trifrost_pult/proj_melon.png",
		"parts/trifrost_pult/cup_front.png",
		"parts/trifrost_pult/arm.png",
		"parts/trifrost_pult/body.png",
		"parts/trifrost_pult/blink1.png",
		"parts/trifrost_pult/blink2.png",
		"parts/trifrost_pult/eyebrows.png",
		// FUSION_V2_SUN_PUMPKIN (48..51)
		"parts/sun_pumpkin/back.png",
		"parts/sun_pumpkin/front_1.png",
		"parts/sun_pumpkin/front_2.png",
		"parts/sun_pumpkin/front_3.png",
		// FUSION_V2_SUPER_PULT (52..60)
		"parts/super_pult/husk_base.png",
		"parts/super_pult/cup_back.png",
		"parts/super_pult/proj_melon.png",
		"parts/super_pult/cup_front.png",
		"parts/super_pult/arm.png",
		"parts/super_pult/body.png",
		"parts/super_pult/blink1.png",
		"parts/super_pult/blink2.png",
		"parts/super_pult/eyebrows.png"
	};
	return (theGlobalSlot >= 0 && theGlobalSlot < VfxManager::V2_BONE_PART_COUNT) ? kBonePaths[theGlobalSlot] : nullptr;
}

int GetV2ProjSpriteSlot(V2ProjectileSprite theSprite) noexcept
{
	const int aVal = static_cast<int>(theSprite);
	if (aVal < 1 || aVal > VfxManager::V2_PROJ_SPRITE_COUNT)
		return -1;
	return aVal - 1;
}

const char* GetV2ProjSpriteRelPath(int theSlot) noexcept
{
	static constexpr const char* kProjPaths[VfxManager::V2_PROJ_SPRITE_COUNT] = {
		"parts/proj_trifrost_mother.png",
		"parts/proj_ice_cabbage.png",
		"parts/proj_ice_butter.png",
		"parts/proj_ice_minimelon.png",
		"parts/proj_cab_kernel.png",
		"parts/proj_super_mother.png"
	};
	return (theSlot >= 0 && theSlot < VfxManager::V2_PROJ_SPRITE_COUNT) ? kProjPaths[theSlot] : nullptr;
}

float GetV2ProjSpriteTargetDiameter(V2ProjectileSprite theSprite) noexcept
{
	switch (theSprite)
	{
	case V2ProjectileSprite::TriFrostMother:  return 46.0f;
	case V2ProjectileSprite::IceCabbage:      return 32.0f;
	case V2ProjectileSprite::IceButter:       return 32.0f;
	case V2ProjectileSprite::IceMiniMelon:    return 33.0f;
	case V2ProjectileSprite::CabKernel:       return 36.0f;
	case V2ProjectileSprite::SuperPultMother: return 46.0f;
	default:                                  return 32.0f;
	}
}

void GetV2FusionCanonicalBox(int theIdx, float& outW, float& outH) noexcept
{
	switch (theIdx)
	{
	case 0:  outW = 86.0f; outH = 86.0f; break; // Ice Fume-shroom
	case 1:  outW = 86.0f; outH = 86.0f; break; // Ice Gloom-shroom
	case 2:  outW = 84.0f; outH = 84.0f; break; // Butter Gloom-shroom
	case 3:  outW = 88.0f; outH = 88.0f; break; // Cab-Corn Pult
	case 4:  outW = 96.0f; outH = 96.0f; break; // Tri-Frost Pult
	case 5:  outW = 96.0f; outH = 78.0f; break; // Sun Pumpkin
	case 6:  outW = 96.0f; outH = 96.0f; break; // Super Melon-pult
	default: outW = 84.0f; outH = 84.0f; break;
	}
}

Sexy::Rect GetV2SpriteTightSrcRect(int theIdx, int theImgW, int theImgH) noexcept
{
	if (theImgW != 160 || theImgH != 160)
		return Sexy::Rect(0, 0, theImgW, theImgH);

	// 2px-padded opaque bounding boxes measured directly from assets/fusions/v2_sprite_*.png
	switch (theIdx)
	{
	case 0:  return Sexy::Rect(6, 38, 148, 116);  // Ice Fume: opaque (8,40)-(151,151)
	case 1:  return Sexy::Rect(6, 30, 148, 124);  // Ice Gloom: opaque (8,32)-(151,151)
	case 2:  return Sexy::Rect(6, 6, 148, 148);   // Butter Gloom: opaque (8,8)-(151,151)
	case 3:  return Sexy::Rect(7, 4, 146, 150);   // Cab-Corn: opaque (9,6)-(150,151)
	case 4:  return Sexy::Rect(19, 4, 122, 150);  // Tri-Frost: opaque (21,6)-(138,151)
	case 5:  return Sexy::Rect(6, 55, 148, 95);   // Sun Pumpkin: 2px-padded around (8,57)-(152,148)
	case 6:  return Sexy::Rect(6, 43, 147, 111);  // Super Pult: 2px-padded around (8,45)-(151,152)
	default: return Sexy::Rect(0, 0, theImgW, theImgH);
	}
}

std::unique_ptr<Sexy::MemoryImage> LoadFusionPngFromAssets(const char* theFileName)
{
	if (theFileName == nullptr || *theFileName == '\0' || Sexy::gSexyAppBase == nullptr)
		return nullptr;

	// ImageLib::GetImage routes through p_fopen (PakInterface + Sexy::FileSystem),
	// working across Windows, Android, iOS, macOS, Linux, WASM, and Switch.
	const std::string aRelPath = std::string("assets/fusions/") + theFileName;
	std::unique_ptr<ImageLib::Image> aLoaded(ImageLib::GetImage(aRelPath, false));
	if (!aLoaded)
	{
		const std::string aParentPath = std::string("../assets/fusions/") + theFileName;
		aLoaded.reset(ImageLib::GetImage(aParentPath, false));
	}
	if (!aLoaded && !Sexy::gSexyAppBase->mResourceDir.empty())
	{
		std::string aResPath = Sexy::gSexyAppBase->mResourceDir;
		const char aLast = aResPath.back();
		if (aLast != '/' && aLast != '\\')
			aResPath.push_back('/');
		aResPath += aRelPath;
		aLoaded.reset(ImageLib::GetImage(aResPath, false));
	}
	if (!aLoaded)
	{
		// On iOS/macOS app bundles, mResourceDir points to user Documents/ while bundled
		// fusion assets live inside pvz-portable.app/assets/fusions/ (SDL_GetBasePath()).
		const char* aBasePath = SDL_GetBasePath();
		if (aBasePath != nullptr && *aBasePath != '\0')
		{
			std::string aBundlePath(aBasePath);
			const char aLast = aBundlePath.back();
			if (aLast != '/' && aLast != '\\')
				aBundlePath.push_back('/');
			aBundlePath += aRelPath;
			aLoaded.reset(ImageLib::GetImage(aBundlePath, false));
		}
	}
	if (!aLoaded || aLoaded->mWidth <= 0 || aLoaded->mHeight <= 0 || aLoaded->GetBits() == nullptr)
		return nullptr;

	const int aW = aLoaded->mWidth;
	const int aH = aLoaded->mHeight;
	const size_t aPixelCount = static_cast<size_t>(aW) * static_cast<size_t>(aH);

	auto aMemImg = std::make_unique<Sexy::MemoryImage>(Sexy::gSexyAppBase);
	aMemImg->Create(aW, aH);
	uint32_t* aDstBits = aMemImg->GetBits();
	if (aDstBits == nullptr)
		return nullptr;

	std::memcpy(aDstBits, aLoaded->GetBits(), aPixelCount * sizeof(uint32_t));
	aDstBits[aPixelCount] = Sexy::MEMORYCHECK_ID;
	aMemImg->mHasAlpha = true;
	aMemImg->mHasTrans = true;
	aMemImg->mPurgeBits = false;
	aMemImg->BitsChanged();
	return aMemImg;
}

// Holds V2 fusion PNGs if AlmanacDialog opens from Main Menu before any Board exists.
// Adopted into the first VfxManager constructed; releases safely if app exits first
// so MemoryImage::~MemoryImage never dereferences a destroyed gSexyAppBase.
struct V2StandaloneImageCache
{
	Sexy::SexyAppBase* mApp = nullptr;
	std::array<std::unique_ptr<Sexy::MemoryImage>, VfxManager::V2_FUSION_ASSET_COUNT> mCards;
	std::array<bool, VfxManager::V2_FUSION_ASSET_COUNT> mCardAttempted{};
	std::array<std::unique_ptr<Sexy::MemoryImage>, VfxManager::V2_FUSION_ASSET_COUNT> mSprites;
	std::array<bool, VfxManager::V2_FUSION_ASSET_COUNT> mSpriteAttempted{};
	std::array<std::unique_ptr<Sexy::MemoryImage>, VfxManager::V2_BONE_PART_COUNT> mBones;
	std::array<bool, VfxManager::V2_BONE_PART_COUNT> mBoneAttempted{};
	std::array<std::unique_ptr<Sexy::MemoryImage>, VfxManager::V2_PROJ_SPRITE_COUNT> mProjSprites;
	std::array<bool, VfxManager::V2_PROJ_SPRITE_COUNT> mProjSpriteAttempted{};

	~V2StandaloneImageCache()
	{
		if (Sexy::gSexyAppBase == nullptr || mApp != Sexy::gSexyAppBase)
		{
			for (auto& p : mCards)
				(void)p.release();
			for (auto& p : mSprites)
				(void)p.release();
			for (auto& p : mBones)
				(void)p.release();
			for (auto& p : mProjSprites)
				(void)p.release();
		}
	}

	void ResetIfAppChanged() noexcept
	{
		if (mApp != Sexy::gSexyAppBase)
		{
			for (auto& p : mCards)
				(void)p.release();
			for (auto& p : mSprites)
				(void)p.release();
			for (auto& p : mBones)
				(void)p.release();
			for (auto& p : mProjSprites)
				(void)p.release();
			mCardAttempted.fill(false);
			mSpriteAttempted.fill(false);
			mBoneAttempted.fill(false);
			mProjSpriteAttempted.fill(false);
			mApp = Sexy::gSexyAppBase;
		}
	}
};

V2StandaloneImageCache& GetStandaloneV2Cache() noexcept
{
	static V2StandaloneImageCache sCache;
	return sCache;
}

Sexy::MemoryImage* EnsureStandaloneV2Card(int theIdx)
{
	if (theIdx < 0 || theIdx >= VfxManager::V2_FUSION_ASSET_COUNT || Sexy::gSexyAppBase == nullptr)
		return nullptr;
	auto& aCache = GetStandaloneV2Cache();
	aCache.ResetIfAppChanged();
	const size_t aSlot = static_cast<size_t>(theIdx);
	if (aCache.mCards[aSlot] != nullptr && aCache.mCards[aSlot]->mBits != nullptr)
		return aCache.mCards[aSlot].get();
	if (aCache.mCardAttempted[aSlot])
		return aCache.mCards[aSlot].get();
	aCache.mCardAttempted[aSlot] = true;
	aCache.mCards[aSlot] = LoadFusionPngFromAssets(GetV2FusionCardFilename(theIdx));
	return aCache.mCards[aSlot].get();
}

Sexy::MemoryImage* EnsureStandaloneV2Sprite(int theIdx)
{
	if (theIdx < 0 || theIdx >= VfxManager::V2_FUSION_ASSET_COUNT || Sexy::gSexyAppBase == nullptr)
		return nullptr;
	auto& aCache = GetStandaloneV2Cache();
	aCache.ResetIfAppChanged();
	const size_t aSlot = static_cast<size_t>(theIdx);
	if (aCache.mSprites[aSlot] != nullptr && aCache.mSprites[aSlot]->mBits != nullptr)
		return aCache.mSprites[aSlot].get();
	if (aCache.mSpriteAttempted[aSlot])
		return aCache.mSprites[aSlot].get();
	aCache.mSpriteAttempted[aSlot] = true;
	aCache.mSprites[aSlot] = LoadFusionPngFromAssets(GetV2FusionSpriteFilename(theIdx));
	return aCache.mSprites[aSlot].get();
}

Sexy::MemoryImage* EnsureStandaloneV2Bone(int theGlobalSlot)
{
	if (theGlobalSlot < 0 || theGlobalSlot >= VfxManager::V2_BONE_PART_COUNT || Sexy::gSexyAppBase == nullptr)
		return nullptr;
	auto& aCache = GetStandaloneV2Cache();
	aCache.ResetIfAppChanged();
	const size_t aSlot = static_cast<size_t>(theGlobalSlot);
	if (aCache.mBones[aSlot] != nullptr && aCache.mBones[aSlot]->mBits != nullptr)
		return aCache.mBones[aSlot].get();
	if (aCache.mBoneAttempted[aSlot])
		return aCache.mBones[aSlot].get();
	aCache.mBoneAttempted[aSlot] = true;
	aCache.mBones[aSlot] = LoadFusionPngFromAssets(GetV2BoneRelPath(theGlobalSlot));
	return aCache.mBones[aSlot].get();
}

Sexy::MemoryImage* EnsureStandaloneV2ProjSprite(int theSlot)
{
	if (theSlot < 0 || theSlot >= VfxManager::V2_PROJ_SPRITE_COUNT || Sexy::gSexyAppBase == nullptr)
		return nullptr;
	auto& aCache = GetStandaloneV2Cache();
	aCache.ResetIfAppChanged();
	const size_t aIdx = static_cast<size_t>(theSlot);
	if (aCache.mProjSprites[aIdx] != nullptr && aCache.mProjSprites[aIdx]->mBits != nullptr)
		return aCache.mProjSprites[aIdx].get();
	if (aCache.mProjSpriteAttempted[aIdx])
		return aCache.mProjSprites[aIdx].get();
	aCache.mProjSpriteAttempted[aIdx] = true;
	aCache.mProjSprites[aIdx] = LoadFusionPngFromAssets(GetV2ProjSpriteRelPath(theSlot));
	return aCache.mProjSprites[aIdx].get();
}

} // namespace

namespace
{

void AdoptStandaloneV2FusionCache(VfxManager* theVfx)
{
	if (theVfx == nullptr)
		return;
	auto& aCache = GetStandaloneV2Cache();
	if (aCache.mApp == nullptr || aCache.mApp != Sexy::gSexyAppBase)
	{
		aCache.ResetIfAppChanged();
		return;
	}
	for (size_t i = 0; i < static_cast<size_t>(VfxManager::V2_FUSION_ASSET_COUNT); ++i)
	{
		if (theVfx->mV2FusionCards[i] == nullptr && aCache.mCards[i] != nullptr)
		{
			theVfx->mV2FusionCards[i] = std::move(aCache.mCards[i]);
			theVfx->mV2FusionCardAttempted[i] = aCache.mCardAttempted[i];
			aCache.mCardAttempted[i] = false;
		}
		if (theVfx->mV2FusionSprites[i] == nullptr && aCache.mSprites[i] != nullptr)
		{
			theVfx->mV2FusionSprites[i] = std::move(aCache.mSprites[i]);
			theVfx->mV2FusionSpriteAttempted[i] = aCache.mSpriteAttempted[i];
			aCache.mSpriteAttempted[i] = false;
		}
	}
	for (size_t i = 0; i < static_cast<size_t>(VfxManager::V2_BONE_PART_COUNT); ++i)
	{
		if (theVfx->mV2BoneImages[i] == nullptr && aCache.mBones[i] != nullptr)
		{
			theVfx->mV2BoneImages[i] = std::move(aCache.mBones[i]);
			theVfx->mV2BoneAttempted[i] = aCache.mBoneAttempted[i];
			aCache.mBoneAttempted[i] = false;
		}
	}
	for (size_t i = 0; i < static_cast<size_t>(VfxManager::V2_PROJ_SPRITE_COUNT); ++i)
	{
		if (theVfx->mV2ProjSprites[i] == nullptr && aCache.mProjSprites[i] != nullptr)
		{
			theVfx->mV2ProjSprites[i] = std::move(aCache.mProjSprites[i]);
			theVfx->mV2ProjSpriteAttempted[i] = aCache.mProjSpriteAttempted[i];
			aCache.mProjSpriteAttempted[i] = false;
		}
	}
}

} // namespace

Sexy::MemoryImage* VfxManager::EnsureV2FusionCard(LevelingSystem::PlantFusionType theFusion)
{
	const int aIdx = GetV2FusionIndex(theFusion);
	if (aIdx < 0)
		return nullptr;

	const size_t aSlot = static_cast<size_t>(aIdx);
	if (mV2FusionCards[aSlot] != nullptr && mV2FusionCards[aSlot]->mBits != nullptr)
		return mV2FusionCards[aSlot].get();
	if (mV2FusionCardAttempted[aSlot])
		return mV2FusionCards[aSlot].get();

	if (Sexy::gSexyAppBase == nullptr)
		return nullptr;

	mV2FusionCardAttempted[aSlot] = true;
	const LevelingSystem::V2FusionMeta* aMeta = LevelingSystem::GetV2FusionMeta(theFusion);
	const char* aFileName = (aMeta != nullptr && aMeta->mCardFile != nullptr)
		? aMeta->mCardFile
		: GetV2FusionCardFilename(aIdx);
	mV2FusionCards[aSlot] = LoadFusionPngFromAssets(aFileName);
	return mV2FusionCards[aSlot].get();
}

Sexy::MemoryImage* VfxManager::EnsureV2FusionSprite(LevelingSystem::PlantFusionType theFusion)
{
	const int aIdx = GetV2FusionIndex(theFusion);
	if (aIdx < 0)
		return nullptr;

	const size_t aSlot = static_cast<size_t>(aIdx);
	if (mV2FusionSprites[aSlot] != nullptr && mV2FusionSprites[aSlot]->mBits != nullptr)
		return mV2FusionSprites[aSlot].get();
	if (mV2FusionSpriteAttempted[aSlot])
		return mV2FusionSprites[aSlot].get();

	if (Sexy::gSexyAppBase == nullptr)
		return nullptr;

	mV2FusionSpriteAttempted[aSlot] = true;
	const LevelingSystem::V2FusionMeta* aMeta = LevelingSystem::GetV2FusionMeta(theFusion);
	const char* aFileName = (aMeta != nullptr && aMeta->mSpriteFile != nullptr)
		? aMeta->mSpriteFile
		: GetV2FusionSpriteFilename(aIdx);
	mV2FusionSprites[aSlot] = LoadFusionPngFromAssets(aFileName);
	return mV2FusionSprites[aSlot].get();
}

Sexy::MemoryImage* VfxManager::EnsureV2BoneImage(LevelingSystem::PlantFusionType theFusion, int thePartIndex)
{
	const int aGlobalSlot = GetV2BoneGlobalSlot(GetV2FusionIndex(theFusion), thePartIndex);
	if (aGlobalSlot < 0)
		return nullptr;

	const size_t aSlot = static_cast<size_t>(aGlobalSlot);
	if (mV2BoneImages[aSlot] != nullptr && mV2BoneImages[aSlot]->mBits != nullptr)
		return mV2BoneImages[aSlot].get();
	if (mV2BoneAttempted[aSlot])
		return mV2BoneImages[aSlot].get();

	if (Sexy::gSexyAppBase == nullptr)
		return nullptr;

	mV2BoneAttempted[aSlot] = true;
	mV2BoneImages[aSlot] = LoadFusionPngFromAssets(GetV2BoneRelPath(aGlobalSlot));
	return mV2BoneImages[aSlot].get();
}

Sexy::MemoryImage* VfxManager::EnsureV2ProjectileSprite(V2ProjectileSprite theSprite)
{
	const int aSlot = GetV2ProjSpriteSlot(theSprite);
	if (aSlot < 0)
		return nullptr;

	const size_t aIdx = static_cast<size_t>(aSlot);
	if (mV2ProjSprites[aIdx] != nullptr && mV2ProjSprites[aIdx]->mBits != nullptr)
		return mV2ProjSprites[aIdx].get();
	if (mV2ProjSpriteAttempted[aIdx])
		return mV2ProjSprites[aIdx].get();

	if (Sexy::gSexyAppBase == nullptr)
		return nullptr;

	mV2ProjSpriteAttempted[aIdx] = true;
	mV2ProjSprites[aIdx] = LoadFusionPngFromAssets(GetV2ProjSpriteRelPath(aSlot));
	return mV2ProjSprites[aIdx].get();
}

void VfxManager::SpawnTriFrostShatterBurst(float theX, float theY)
{
	const Sexy::Color aGlacialCyan(92, 204, 248, 255);
	const Sexy::Color aFrostMid(158, 228, 255, 255);
	const Sexy::Color aIceWhite(228, 249, 255, 255);

	// Expanding translucent glacial shockwave rings (crisp over bright Day grass, zero neon bloat).
	PushRing({ theX, theY + 4.0f, 12.0f, 108.0f, 0.58f, 0, 34, WithAlpha(aGlacialCyan, 220), true });
	PushRing({ theX, theY + 2.0f, 8.0f, 62.0f, 0.64f, 0, 20, WithAlpha(aIceWhite, 232), false });

	// 4 soft blue-white frost mist puffs framing the shatter core.
	for (int i = 0; i < 4; ++i)
	{
		const float aAng = (static_cast<float>(i) * kHalfPi) + RandRange(-0.28f, 0.28f);
		const float aSpd = RandRange(0.9f, 1.8f);
		SparkParticle p{};
		p.mX = theX + std::cos(aAng) * 8.0f;
		p.mY = theY + std::sin(aAng) * 5.0f;
		p.mVx = std::cos(aAng) * aSpd;
		p.mVy = std::sin(aAng) * aSpd * 0.65f - 0.35f;
		p.mSize = RandRange(14.0f, 19.0f);
		p.mAngle = 0.0f;
		p.mSpin = 0.0f;
		p.mAge = 0;
		p.mDuration = 22 + (i & 1) * 6;
		p.mColor = ((i & 1) == 0) ? WithAlpha(aFrostMid, 165) : WithAlpha(aIceWhite, 150);
		p.mShape = 5; // soft mist puff
		PushParticle(p);
	}

	// 10 crisp icy crystalline diamond shards bursting radially.
	for (int i = 0; i < 10; ++i)
	{
		const float aAng = (static_cast<float>(i) * kTwoPi) / 10.0f + RandRange(-0.18f, 0.18f);
		const float aSpd = RandRange(2.2f, 4.4f);
		SparkParticle p{};
		p.mX = theX + std::cos(aAng) * 6.0f;
		p.mY = theY + std::sin(aAng) * 4.0f;
		p.mVx = std::cos(aAng) * aSpd;
		p.mVy = std::sin(aAng) * aSpd * 0.72f - 1.15f;
		p.mSize = RandRange(4.2f, 6.8f);
		p.mAngle = aAng;
		p.mSpin = RandRange(-0.22f, 0.22f);
		p.mAge = 0;
		p.mDuration = 24 + (i % 3) * 5;
		p.mColor = (i % 3 == 0) ? aIceWhite : ((i & 1) == 0 ? aFrostMid : aGlacialCyan);
		p.mShape = 0; // diamond ice shard
		PushParticle(p);
	}

	// 6 delicate 6-point snowflakes drifting outward cleanly.
	for (int i = 0; i < 6; ++i)
	{
		const float aAng = (static_cast<float>(i) * kTwoPi) / 6.0f + 0.26f + RandRange(-0.15f, 0.15f);
		const float aSpd = RandRange(1.4f, 2.7f);
		SparkParticle p{};
		p.mX = theX + std::cos(aAng) * 8.0f;
		p.mY = theY + std::sin(aAng) * 5.0f;
		p.mVx = std::cos(aAng) * aSpd;
		p.mVy = std::sin(aAng) * aSpd * 0.65f - 0.75f;
		p.mSize = RandRange(4.6f, 6.2f);
		p.mAngle = RandRange(0.0f, kTwoPi);
		p.mSpin = RandRange(-0.12f, 0.12f);
		p.mAge = 0;
		p.mDuration = 30 + (i & 1) * 8;
		p.mColor = ((i & 1) == 0) ? aIceWhite : aFrostMid;
		p.mShape = 3; // snowflake
		PushParticle(p);
	}

	TriggerImpactFx(4, 7, 2.2f, MakeColor(148, 228, 255, 42));
}

void VfxManager::SpawnIceFumeSpray(float theNozzleX, float theNozzleY, float theReachPx)
{
	// PopCap-authentic 5-tile (400px / 440px Lv.5) icy frost bubble jet rendered in DrawAirLayer
	// ABOVE zombies & Pumpkins, lasting ~0.58s with zero edge-clipping dropouts.
	const float aReach = std::clamp(theReachPx, 240.0f, 500.0f);
	const float aMaxVx = aReach / 22.0f; // geometric drag sum (0.962^k over ~50 ticks) ~= 22.0
	const Sexy::Color aIceDeep(54, 186, 248, 225);
	const Sexy::Color aIceCyan(96, 216, 255, 220);
	const Sexy::Color aIceWhite(224, 248, 255, 215);

	// Crisp icy muzzle burst ring.
	PushRing({ theNozzleX + 8.0f, theNozzleY + 2.0f, 6.0f, 36.0f, 0.85f, 0, 20, WithAlpha(aIceCyan, 205), false });

	// 20 billowing translucent icy-blue fume bubbles spanning the full 5-tile reach.
	constexpr int kBubbles = 20;
	for (int i = 0; i < kBubbles; ++i)
	{
		const float aFrac = (static_cast<float>(i) + 0.5f) / static_cast<float>(kBubbles);
		const float aVx = aMaxVx * (0.14f + 0.88f * aFrac) * RandRange(0.92f, 1.08f);
		const float aSpreadY = RandRange(-1.15f, 1.15f) * (0.42f + 0.58f * aFrac);
		SparkParticle p{};
		p.mX = theNozzleX + RandRange(2.0f, 14.0f) + aFrac * 18.0f;
		p.mY = theNozzleY + RandRange(-7.0f, 7.0f);
		p.mVx = aVx;
		p.mVy = aSpreadY;
		p.mSize = (12.0f + 11.0f * aFrac) * RandRange(0.88f, 1.14f);
		p.mAngle = RandRange(0.0f, kTwoPi);
		p.mSpin = RandRange(-0.04f, 0.04f);
		p.mAge = 0;
		p.mDuration = 44 + static_cast<int>(aFrac * 16.0f) + (i % 3) * 3;
		p.mColor = (i % 4 == 0) ? aIceWhite : ((i % 2 == 0) ? aIceCyan : aIceDeep);
		p.mShape = 6; // PopCap translucent fume bubble
		PushParticle(p);
	}

	// 12 bright snowflakes & glacial diamond shards riding inside the frost stream.
	constexpr int kShards = 12;
	for (int i = 0; i < kShards; ++i)
	{
		const float aFrac = (static_cast<float>(i) + 0.5f) / static_cast<float>(kShards);
		const float aVx = aMaxVx * (0.18f + 0.84f * aFrac) * RandRange(0.90f, 1.10f);
		SparkParticle p{};
		p.mX = theNozzleX + RandRange(6.0f, 20.0f);
		p.mY = theNozzleY + RandRange(-12.0f, 12.0f);
		p.mVx = aVx;
		p.mVy = RandRange(-0.95f, 0.95f);
		p.mSize = RandRange(4.0f, 6.4f);
		p.mAngle = RandRange(0.0f, kTwoPi);
		p.mSpin = RandRange(-0.14f, 0.14f);
		p.mAge = 0;
		p.mDuration = 36 + static_cast<int>(aFrac * 14.0f);
		p.mColor = (i % 2 == 0) ? WithAlpha(aIceWhite, 240) : WithAlpha(aIceCyan, 230);
		p.mShape = (i % 2 == 0) ? 3 : 0; // 6-point snowflake / crystal diamond
		PushParticle(p);
	}
}

void VfxManager::SpawnIceGloomBurst(float theCx, float theCy)
{
	// Bold 8-nozzle 3x3 icy-blue gloom cloud burst rendered in DrawAirLayer ABOVE Pumpkins & zombies.
	const Sexy::Color aIceDeep(56, 188, 248, 220);
	const Sexy::Color aIceCyan(112, 224, 255, 212);
	const Sexy::Color aIceWhite(226, 249, 255, 210);

	PushRing({ theCx, theCy + 3.0f, 22.0f, 114.0f, 0.68f, 0, 26, WithAlpha(aIceCyan, 200), false });

	constexpr int kDirs = 8;
	for (int i = 0; i < kDirs; ++i)
	{
		const float aAng = (static_cast<float>(i) * kTwoPi) / static_cast<float>(kDirs) + RandRange(-0.14f, 0.14f);
		const float aSpd = RandRange(4.0f, 5.6f);
		SparkParticle p{};
		p.mX = theCx + std::cos(aAng) * 24.0f;
		p.mY = theCy + std::sin(aAng) * 16.0f;
		p.mVx = std::cos(aAng) * aSpd;
		p.mVy = std::sin(aAng) * aSpd * 0.68f;
		p.mSize = RandRange(14.0f, 20.0f);
		p.mAngle = aAng;
		p.mSpin = RandRange(-0.04f, 0.04f);
		p.mAge = 0;
		p.mDuration = 28 + (i & 1) * 6;
		p.mColor = (i % 3 == 0) ? aIceWhite : ((i % 2 == 0) ? aIceCyan : aIceDeep);
		p.mShape = 6; // PopCap translucent fume bubble
		PushParticle(p);
	}

	for (int i = 0; i < 8; ++i)
	{
		const float aAng = (static_cast<float>(i) * kTwoPi) / 8.0f + 0.39f + RandRange(-0.15f, 0.15f);
		const float aSpd = RandRange(3.6f, 5.8f);
		SparkParticle p{};
		p.mX = theCx + std::cos(aAng) * 22.0f;
		p.mY = theCy + std::sin(aAng) * 15.0f;
		p.mVx = std::cos(aAng) * aSpd;
		p.mVy = std::sin(aAng) * aSpd * 0.68f;
		p.mSize = RandRange(4.0f, 5.8f);
		p.mAngle = aAng;
		p.mSpin = RandRange(-0.15f, 0.15f);
		p.mAge = 0;
		p.mDuration = 24 + (i % 3) * 4;
		p.mColor = (i % 2 == 0) ? WithAlpha(aIceWhite, 238) : WithAlpha(aIceCyan, 228);
		p.mShape = (i % 2 == 0) ? 3 : 0;
		PushParticle(p);
	}
}

void VfxManager::SpawnButterGloomBurst(float theCx, float theCy, bool theIsButterVolley)
{
	// Bold 8-nozzle 3x3 golden butter-mist burst rendered in DrawAirLayer ABOVE Pumpkins & zombies.
	const Sexy::Color aGold(246, 196, 52, theIsButterVolley ? 220 : 196);
	const Sexy::Color aButter(255, 224, 112, 200);
	const Sexy::Color aCream(255, 246, 192, 205);

	PushRing({ theCx, theCy + 3.0f, 22.0f, 110.0f, 0.68f, 0, 24, WithAlpha(aGold, theIsButterVolley ? 205 : 170), false });

	constexpr int kDirs = 8;
	for (int i = 0; i < kDirs; ++i)
	{
		const float aAng = (static_cast<float>(i) * kTwoPi) / static_cast<float>(kDirs) + RandRange(-0.14f, 0.14f);
		const float aSpd = RandRange(3.8f, 5.4f);
		SparkParticle p{};
		p.mX = theCx + std::cos(aAng) * 24.0f;
		p.mY = theCy + std::sin(aAng) * 16.0f;
		p.mVx = std::cos(aAng) * aSpd;
		p.mVy = std::sin(aAng) * aSpd * 0.68f;
		p.mSize = RandRange(13.5f, 19.0f);
		p.mAngle = aAng;
		p.mSpin = RandRange(-0.04f, 0.04f);
		p.mAge = 0;
		p.mDuration = 26 + (i & 1) * 6;
		p.mColor = (i % 3 == 0) ? aCream : ((i % 2 == 0) ? aButter : aGold);
		p.mShape = 6;
		PushParticle(p);
	}

	const int aSparks = theIsButterVolley ? 8 : 5;
	for (int i = 0; i < aSparks; ++i)
	{
		const float aAng = (static_cast<float>(i) * kTwoPi) / static_cast<float>(aSparks) + RandRange(-0.18f, 0.18f);
		const float aSpd = RandRange(3.4f, 5.4f);
		SparkParticle p{};
		p.mX = theCx + std::cos(aAng) * 22.0f;
		p.mY = theCy + std::sin(aAng) * 15.0f;
		p.mVx = std::cos(aAng) * aSpd;
		p.mVy = std::sin(aAng) * aSpd * 0.68f;
		p.mSize = RandRange(3.8f, 5.4f);
		p.mAngle = aAng;
		p.mSpin = RandRange(-0.14f, 0.14f);
		p.mAge = 0;
		p.mDuration = 24 + (i & 1) * 5;
		p.mColor = (i % 2 == 0) ? WithAlpha(aCream, 232) : WithAlpha(aGold, 225);
		p.mShape = 1; // twinkling golden glint
		PushParticle(p);
	}
}

float VfxManager::RandFloat01()
{
	mCosmeticRng = mCosmeticRng * 1664525u + 1013904223u;
	return static_cast<float>((mCosmeticRng >> 8) & 0x00FFFFFFu) * (1.0f / 16777216.0f);
}

float VfxManager::RandRange(float theMin, float theMax)
{
	return theMin + (theMax - theMin) * RandFloat01();
}

void VfxManager::PushParticle(const SparkParticle& theParticle)
{
	if (mParticleCount < MAX_PARTICLES)
	{
		mParticles[mParticleCount++] = theParticle;
		return;
	}
	// Replace oldest particle so bursts never vanish when saturated.
	int oldestIdx = 0;
	float maxRatio = -1.0f;
	for (int i = 0; i < MAX_PARTICLES; ++i)
	{
		const float ratio = mParticles[i].mDuration > 0
			? static_cast<float>(mParticles[i].mAge) / static_cast<float>(mParticles[i].mDuration)
			: 1.0f;
		if (ratio > maxRatio)
		{
			maxRatio = ratio;
			oldestIdx = i;
		}
	}
	mParticles[oldestIdx] = theParticle;
}

void VfxManager::PushRing(const ShockwaveRing& theRing)
{
	if (mRingCount < MAX_RINGS)
	{
		mRings[mRingCount++] = theRing;
		return;
	}
	int oldestIdx = 0;
	float maxRatio = -1.0f;
	for (int i = 0; i < MAX_RINGS; ++i)
	{
		const float ratio = mRings[i].mDuration > 0
			? static_cast<float>(mRings[i].mAge) / static_cast<float>(mRings[i].mDuration)
			: 1.0f;
		if (ratio > maxRatio)
		{
			maxRatio = ratio;
			oldestIdx = i;
		}
	}
	mRings[oldestIdx] = theRing;
}

void VfxManager::PushPillar(const LightPillar& thePillar)
{
	if (mPillarCount < MAX_PILLARS)
	{
		mPillars[mPillarCount++] = thePillar;
		return;
	}
	int oldestIdx = 0;
	float maxRatio = -1.0f;
	for (int i = 0; i < MAX_PILLARS; ++i)
	{
		const float ratio = mPillars[i].mDuration > 0
			? static_cast<float>(mPillars[i].mAge) / static_cast<float>(mPillars[i].mDuration)
			: 1.0f;
		if (ratio > maxRatio)
		{
			maxRatio = ratio;
			oldestIdx = i;
		}
	}
	mPillars[oldestIdx] = thePillar;
}

void VfxManager::PushWash(const ScreenWash& theWash)
{
	if (mWashCount < MAX_WASHES)
	{
		mWashes[mWashCount++] = theWash;
		return;
	}
	int oldestIdx = 0;
	float maxRatio = -1.0f;
	for (int i = 0; i < MAX_WASHES; ++i)
	{
		const float ratio = mWashes[i].mDuration > 0
			? static_cast<float>(mWashes[i].mAge) / static_cast<float>(mWashes[i].mDuration)
			: 1.0f;
		if (ratio > maxRatio)
		{
			maxRatio = ratio;
			oldestIdx = i;
		}
	}
	mWashes[oldestIdx] = theWash;
}

// ---------------------------------------------------------------------------
// Romantic Preset Spawners
// ---------------------------------------------------------------------------

void VfxManager::SpawnLevelUpBurst(float theX, float theY, int theNewLevel, bool theIsZombie)
{
	const int lvl = std::clamp(theNewLevel, 1, 10);
	const float intensity = 0.85f + 0.12f * static_cast<float>(lvl);

	const Sexy::Color primary = theIsZombie
		? Sexy::Color(208, 118, 255, 255)
		: Sexy::Color(255, 224, 108, 255);
	const Sexy::Color secondary = theIsZombie
		? Sexy::Color(255, 102, 168, 255)
		: Sexy::Color(126, 250, 214, 255);

	PushRing({ theX, theY + 12.0f, 10.0f, 52.0f * intensity, 0.42f, 0, 56, primary, true });

	const int count = std::clamp(14 + (lvl - 2) * 2, 14, 20);
	for (int i = 0; i < count; ++i)
	{
		const float baseAng = (kTwoPi * static_cast<float>(i)) / static_cast<float>(count) + RandRange(-0.18f, 0.18f);
		const float speed = RandRange(0.95f, 2.35f) * (0.9f + 0.08f * static_cast<float>(lvl));
		const bool isStar = (i % 3 == 0);
		const Sexy::Color col = (i % 2 == 0) ? Brighten(primary, RandRange(0.0f, 0.3f)) : secondary;

		SparkParticle p{};
		p.mX = theX + std::cos(baseAng) * RandRange(4.0f, 16.0f);
		p.mY = theY + std::sin(baseAng) * RandRange(3.0f, 10.0f);
		p.mVx = std::cos(baseAng) * speed * 0.92f;
		p.mVy = std::sin(baseAng) * speed * 0.48f - RandRange(1.25f, 2.45f);
		p.mSize = isStar ? RandRange(4.6f, 7.6f) : RandRange(3.2f, 5.4f);
		p.mAngle = RandRange(0.0f, kTwoPi);
		p.mSpin = RandRange(-0.08f, 0.08f);
		p.mAge = 0;
		p.mDuration = static_cast<int>(RandRange(52.0f, 84.0f));
		p.mColor = col;
		p.mShape = isStar ? 1 : 0;
		PushParticle(p);
	}
}

void VfxManager::SpawnFusionBurst(float theX, float theY, const Sexy::Color& theColorA, const Sexy::Color& theColorB)
{
	const Sexy::Color blend = LerpColor(theColorA, theColorB, 0.5f);

	PushPillar({ theX, theY + 14.0f, 68.0f, 280.0f, 0, 72, Brighten(blend, 0.22f) });
	PushRing({ theX, theY + 12.0f, 8.0f, 74.0f, 0.42f, 0, 62, theColorA, true });
	PushRing({ theX, theY + 12.0f, 14.0f, 54.0f, 0.42f, 0, 50, theColorB, false });

	for (int i = 0; i < 24; ++i)
	{
		const float ang = (kTwoPi * static_cast<float>(i)) / 24.0f + RandRange(-0.14f, 0.14f);
		const float speed = RandRange(1.2f, 3.0f);
		const Sexy::Color col = (i % 2 == 0) ? Brighten(theColorA, 0.15f) : Brighten(theColorB, 0.15f);
		const uint8_t shape = (i % 3 == 0) ? 1 : 2; // star & swirling botanical petals

		SparkParticle p{};
		p.mX = theX + std::cos(ang) * RandRange(3.0f, 14.0f);
		p.mY = theY + std::sin(ang) * RandRange(2.0f, 9.0f);
		p.mVx = std::cos(ang) * speed;
		p.mVy = std::sin(ang) * speed * 0.42f - RandRange(1.1f, 2.5f);
		p.mSize = (shape == 2) ? RandRange(5.0f, 8.2f) : RandRange(4.8f, 7.6f);
		p.mAngle = ang + kHalfPi;
		p.mSpin = (i % 2 == 0 ? 1.0f : -1.0f) * RandRange(0.05f, 0.11f);
		p.mAge = 0;
		p.mDuration = static_cast<int>(RandRange(64.0f, 102.0f));
		p.mColor = col;
		p.mShape = shape;
		PushParticle(p);
	}
}

void VfxManager::SpawnHeroAscension(float theX, float theY, bool theIsBossZombie)
{
	const Sexy::Color beamCol = theIsBossZombie
		? Sexy::Color(238, 72, 128, 255)
		: Sexy::Color(255, 224, 114, 255);
	const Sexy::Color accentCol = theIsBossZombie
		? Sexy::Color(196, 112, 255, 255)
		: Sexy::Color(120, 248, 255, 255);

	PushPillar({ theX, theY + 14.0f, 96.0f, std::max(theY + 40.0f, 460.0f), 0, 96, beamCol });
	PushRing({ theX, theY + 12.0f, 10.0f, 94.0f, 0.42f, 0, 74, beamCol, true });
	PushRing({ theX, theY + 12.0f, 16.0f, 68.0f, 0.42f, 0, 58, accentCol, false });

	for (int i = 0; i < 30; ++i)
	{
		const float ang = (kTwoPi * static_cast<float>(i)) / 30.0f + RandRange(-0.12f, 0.12f);
		const float rad = RandRange(6.0f, 26.0f);
		const bool isStar = (i % 2 == 0);
		const Sexy::Color col = (i % 3 == 0) ? accentCol : Brighten(beamCol, RandRange(0.0f, 0.35f));

		SparkParticle p{};
		p.mX = theX + std::cos(ang) * rad;
		p.mY = theY + 8.0f - RandRange(0.0f, 28.0f);
		p.mVx = std::cos(ang) * RandRange(0.8f, 2.5f);
		p.mVy = -RandRange(1.4f, 3.6f);
		p.mSize = isStar ? RandRange(5.0f, 9.0f) : RandRange(3.6f, 6.2f);
		p.mAngle = RandRange(0.0f, kTwoPi);
		p.mSpin = RandRange(-0.09f, 0.09f);
		p.mAge = 0;
		p.mDuration = static_cast<int>(RandRange(68.0f, 114.0f));
		p.mColor = col;
		p.mShape = isStar ? 1 : 0;
		PushParticle(p);
	}
}

void VfxManager::SpawnSkillEffect(int theSkillIndex, float theTargetX, float theTargetY)
{
	switch (theSkillIndex)
	{
	case 0: // Sun Surge: warm golden dawn wash + rising sun motes
	{
		PushWash({ 0, 82, Sexy::Color(255, 224, 128, 72), 0 });
		PushRing({ 400.0f, 315.0f, 40.0f, 340.0f, 0.58f, 0, 72, Sexy::Color(255, 224, 108, 220), true });
		if (theTargetX > 0.0f || theTargetY > 0.0f)
			PushRing({ theTargetX, theTargetY, 12.0f, 76.0f, 0.45f, 0, 56, Sexy::Color(255, 240, 152, 240), false });

		for (int i = 0; i < 28; ++i)
		{
			SparkParticle p{};
			p.mX = RandRange(36.0f, static_cast<float>(BOARD_WIDTH - 36));
			p.mY = RandRange(180.0f, static_cast<float>(BOARD_HEIGHT - 20));
			p.mVx = RandRange(-0.35f, 0.35f);
			p.mVy = -RandRange(0.95f, 2.25f);
			p.mSize = RandRange(4.0f, 7.8f);
			p.mAngle = RandRange(0.0f, kTwoPi);
			p.mSpin = RandRange(-0.06f, 0.06f);
			p.mAge = 0;
			p.mDuration = static_cast<int>(RandRange(68.0f, 118.0f));
			p.mColor = (i % 3 == 0) ? Sexy::Color(255, 248, 198, 255) : Sexy::Color(255, 214, 96, 255);
			p.mShape = (i % 2 == 0) ? 1 : 0;
			PushParticle(p);
		}
		break;
	}
	case 1: // Absolute Zero: icy frost vignette + 36 drifting crystalline snowflakes
	{
		PushWash({ 0, 150, Sexy::Color(136, 218, 255, 112), 1 });
		const float rx = (theTargetX > 0.0f || theTargetY > 0.0f) ? theTargetX : 400.0f;
		const float ry = (theTargetX > 0.0f || theTargetY > 0.0f) ? theTargetY : 315.0f;
		PushRing({ rx, ry, 24.0f, 290.0f, 0.62f, 0, 74, Sexy::Color(172, 236, 255, 225), true });

		for (int i = 0; i < 36; ++i)
		{
			SparkParticle p{};
			p.mX = RandRange(16.0f, static_cast<float>(BOARD_WIDTH - 16));
			p.mY = RandRange(-24.0f, 430.0f);
			p.mVx = RandRange(-0.45f, 0.45f);
			p.mVy = RandRange(0.45f, 1.25f);
			p.mSize = RandRange(4.8f, 9.2f);
			p.mAngle = RandRange(0.0f, kTwoPi);
			p.mSpin = RandRange(-0.045f, 0.045f);
			p.mAge = 0;
			p.mDuration = static_cast<int>(RandRange(110.0f, 180.0f));
			p.mColor = (i % 2 == 0) ? Sexy::Color(224, 248, 255, 255) : Sexy::Color(148, 224, 255, 255);
			p.mShape = 3;
			PushParticle(p);
		}
		break;
	}
	case 2: // Overdrive: sweeping golden light wave across the 800x600 lawn
	{
		PushWash({ 0, 86, Sexy::Color(255, 218, 108, 128), 2 });
		PushRing({ 240.0f, 320.0f, 18.0f, 150.0f, 0.48f, 0, 56, Sexy::Color(255, 224, 114, 235), true });
		PushRing({ 540.0f, 320.0f, 18.0f, 150.0f, 0.48f, 0, 68, Sexy::Color(255, 198, 92, 225), true });

		for (int i = 0; i < 24; ++i)
		{
			const float px = 50.0f + (static_cast<float>(BOARD_WIDTH - 100) * static_cast<float>(i)) / 23.0f;
			SparkParticle p{};
			p.mX = px + RandRange(-18.0f, 18.0f);
			p.mY = RandRange(110.0f, 520.0f);
			p.mVx = RandRange(1.6f, 3.2f);
			p.mVy = RandRange(-0.9f, 0.5f);
			p.mSize = RandRange(4.4f, 8.0f);
			p.mAngle = RandRange(0.0f, kTwoPi);
			p.mSpin = RandRange(-0.10f, 0.10f);
			p.mAge = 0;
			p.mDuration = static_cast<int>(RandRange(48.0f, 88.0f));
			p.mColor = (i % 2 == 0) ? Sexy::Color(255, 240, 168, 255) : Sexy::Color(255, 196, 86, 255);
			p.mShape = (i % 2 == 0) ? 1 : 0;
			PushParticle(p);
		}
		break;
	}
	case 3: // Hero Ascension
	default:
		SpawnHeroAscension(theTargetX, theTargetY, false);
		break;
	}
}

void VfxManager::SpawnAmbientSparkle(float theX, float theY, const Sexy::Color& theColor)
{
	SparkParticle p{};
	p.mX = theX + RandRange(-12.0f, 12.0f);
	p.mY = theY + RandRange(-8.0f, 8.0f);
	p.mVx = RandRange(-0.22f, 0.22f);
	p.mVy = -RandRange(0.32f, 0.72f);
	p.mSize = RandRange(2.8f, 5.2f);
	p.mAngle = RandRange(0.0f, kTwoPi);
	p.mSpin = RandRange(-0.05f, 0.05f);
	p.mAge = 0;
	p.mDuration = static_cast<int>(RandRange(46.0f, 78.0f));
	p.mColor = Brighten(theColor, RandRange(0.08f, 0.36f));
	p.mShape = (RandFloat01() < 0.62f) ? 1 : 0;
	PushParticle(p);
}

void VfxManager::SpawnMuzzleBurst(float theX, float theY, int theSlot)
{
	const int aBaseFusion = MapVisualSlotToBaseFusion(theSlot);
	const Sexy::Color aPrimary = GetFusionMuzzleColor(aBaseFusion);
	Sexy::Color aSecondary = Brighten(aPrimary, 0.46f);
	int aCount = 6;
	float aRingEndR = 17.5f;
	int aRingDur = 16;

	switch (aBaseFusion)
	{
	case 1: // SunPea: crisp golden burst + bright ivory-gold petals
		aSecondary = Sexy::Color(255, 248, 186, 255);
		aCount = 6;
		break;
	case 2: // ArmorPea: bronze-emerald kinetic sparks
		aSecondary = Sexy::Color(232, 188, 96, 255);
		aRingEndR = 19.0f;
		aCount = 6;
		break;
	case 3: // SunShield: warm calm amber puff
		aSecondary = Sexy::Color(255, 242, 174, 255);
		aRingEndR = 15.5f;
		aCount = 5;
		break;
	case 4: // FrostFlame: electric sapphire blue-flame sparks & ice-white frost crystals
		aSecondary = Sexy::Color(192, 248, 255, 255);
		aRingEndR = 20.0f;
		aRingDur = 18;
		aCount = 7;
		break;
	case 5: // TwinFrost: icy snowflakes & sharp cyan shard streaks
		aSecondary = Sexy::Color(224, 250, 255, 255);
		aCount = 6;
		break;
	case 6: // IronChomper: gleaming steel-white & bronze snap sparks
		aSecondary = Sexy::Color(226, 182, 102, 255);
		aRingEndR = 19.5f;
		aCount = 6;
		break;
	case 7: // CherryPea: punchy crimson-gold fuse burst
		aSecondary = Sexy::Color(255, 224, 104, 255);
		aRingEndR = 20.5f;
		aRingDur = 17;
		aCount = 7;
		break;
	case 8: // FrostSpike: frosty micro shards
		aSecondary = Sexy::Color(228, 252, 255, 255);
		aRingEndR = 15.0f;
		aCount = 5;
		break;
	case 9: // Blue Frostfire Melon: electric sapphire-cyan frostfire sparks
		aSecondary = Sexy::Color(196, 248, 255, 255);
		aRingEndR = 21.0f;
		aRingDur = 18;
		aCount = 7;
		break;
	case 10: // VampireFume: mystic violet-magenta puff
		aSecondary = Sexy::Color(255, 112, 224, 255);
		aCount = 6;
		break;
	case 11: // BlueTorch: intense sapphire frostfire ignition burst
		aSecondary = Sexy::Color(204, 250, 255, 255);
		aRingEndR = 22.0f;
		aRingDur = 18;
		aCount = 7;
		break;
	case 12: // MagnetNut: steel-cyan magnetic shock spark
		aSecondary = Sexy::Color(246, 134, 142, 255);
		aRingEndR = 22.0f;
		aRingDur = 18;
		aCount = 7;
		break;
	case 13: // FrostThreepeater: crisp glacial snowflake burst
		aSecondary = Sexy::Color(226, 252, 255, 255);
		aCount = 6;
		break;
	default:
		break;
	}

	// Tiny soft popping puff ring right at muzzle exit.
	PushRing({ theX + 2.0f, theY, 3.0f, aRingEndR, 0.90f, 0, aRingDur, Brighten(aPrimary, 0.25f), false });

	// One soft radial glow puff to give the firing beat tactile volume.
	SparkParticle aPuff{};
	aPuff.mX = theX + 2.5f;
	aPuff.mY = theY;
	aPuff.mVx = RandRange(0.9f, 1.5f);
	aPuff.mVy = RandRange(-0.25f, 0.25f);
	aPuff.mSize = RandRange(8.0f, 10.5f);
	aPuff.mAngle = 0.0f;
	aPuff.mSpin = 0.0f;
	aPuff.mAge = 0;
	aPuff.mDuration = 15;
	aPuff.mColor = Brighten(aPrimary, 0.35f);
	aPuff.mShape = 5;
	PushParticle(aPuff);

	// 5-7 crisp directional particles shooting rightward in a tight cone (+/-0.46 rad).
	for (int i = 0; i < aCount; ++i)
	{
		const float aFrac = (aCount > 1) ? (static_cast<float>(i) / static_cast<float>(aCount - 1) - 0.5f) : 0.0f;
		const float aAng = aFrac * 0.72f + RandRange(-0.14f, 0.14f);
		const float aSpeed = RandRange(2.9f, 5.6f);

		uint8_t aShape = 4; // velocity-oriented tapered spark streak
		Sexy::Color aCol = (i % 2 == 0) ? aPrimary : aSecondary;
		float aSize = RandRange(3.6f, 5.6f);
		int aDur = static_cast<int>(RandRange(15.0f, 25.0f));

		if (aBaseFusion == 1 && (i == 1 || i == 4))
		{
			aShape = 2; // golden sun petals
			aSize = RandRange(3.6f, 5.0f);
			aDur = static_cast<int>(RandRange(20.0f, 28.0f));
		}
		else if ((aBaseFusion == 2 || aBaseFusion == 6) && (i == 1 || i == 4))
		{
			aShape = 0; // metallic glint diamonds
			aSize = RandRange(2.8f, 4.2f);
		}
		else if (aBaseFusion == 4 && (i == 2 || i == 5))
		{
			aShape = 3; // contrasting frost crystal in FrostFlame muzzle
			aCol = aSecondary;
			aSize = RandRange(4.0f, 5.4f);
			aDur = static_cast<int>(RandRange(18.0f, 26.0f));
		}
		else if ((aBaseFusion == 5 || aBaseFusion == 8) && (i % 2 == 1))
		{
			aShape = 3; // icy snowflakes
			aSize = RandRange(3.8f, 5.6f);
			aDur = static_cast<int>(RandRange(19.0f, 27.0f));
		}
		else if (aBaseFusion == 7 && (i == 2 || i == 4))
		{
			aShape = 1; // crisp hot fuse pop-stars
			aSize = RandRange(3.6f, 5.2f);
		}
		else if (aBaseFusion == 10 && (i == 1 || i == 4))
		{
			aShape = 2; // mystic violet petals
			aSize = RandRange(3.8f, 5.2f);
			aDur = static_cast<int>(RandRange(20.0f, 28.0f));
		}

		SparkParticle p{};
		p.mX = theX + std::cos(aAng) * RandRange(2.0f, 6.0f);
		p.mY = theY + std::sin(aAng) * RandRange(1.0f, 3.5f);
		p.mVx = std::cos(aAng) * aSpeed;
		p.mVy = std::sin(aAng) * aSpeed;
		p.mSize = aSize;
		p.mAngle = aAng;
		p.mSpin = RandRange(-0.14f, 0.14f);
		p.mAge = 0;
		p.mDuration = aDur;
		p.mColor = aCol;
		p.mShape = aShape;
		PushParticle(p);
	}
}

void VfxManager::SpawnProjectileImpact(float theX, float theY, int theFusionEffect, bool theIsHeroUlt)
{
	auto emitPuff = [this, theX, theY](const Sexy::Color& theCol, float theSize, int theDur) {
		SparkParticle p{};
		p.mX = theX;
		p.mY = theY;
		p.mVx = RandRange(-0.25f, 0.25f);
		p.mVy = -RandRange(0.10f, 0.35f);
		p.mSize = theSize;
		p.mAngle = 0.0f;
		p.mSpin = 0.0f;
		p.mAge = 0;
		p.mDuration = theDur;
		p.mColor = theCol;
		p.mShape = 5;
		PushParticle(p);
	};

	auto emitRadial = [this, theX, theY](int theCount, float theMinSpd, float theMaxSpd, float theVyBias,
		float theMinSz, float theMaxSz, int theMinDur, int theMaxDur,
		uint8_t theShapeA, uint8_t theShapeB, const Sexy::Color& theColA, const Sexy::Color& theColB) {
		for (int i = 0; i < theCount; ++i)
		{
			const float aAng = (kTwoPi * static_cast<float>(i)) / static_cast<float>(theCount) + RandRange(-0.28f, 0.28f);
			const float aSpd = RandRange(theMinSpd, theMaxSpd);
			const bool aUseA = (i % 2 == 0);
			SparkParticle p{};
			p.mX = theX + std::cos(aAng) * RandRange(2.0f, 6.0f);
			p.mY = theY + std::sin(aAng) * RandRange(2.0f, 6.0f);
			p.mVx = std::cos(aAng) * aSpd;
			p.mVy = std::sin(aAng) * aSpd + theVyBias;
			p.mSize = RandRange(theMinSz, theMaxSz);
			p.mAngle = aAng;
			p.mSpin = (aUseA ? 1.0f : -1.0f) * RandRange(0.06f, 0.14f);
			p.mAge = 0;
			p.mDuration = static_cast<int>(RandRange(static_cast<float>(theMinDur), static_cast<float>(theMaxDur)));
			p.mColor = aUseA ? theColA : theColB;
			p.mShape = aUseA ? theShapeA : theShapeB;
			PushParticle(p);
		}
	};

	switch (theFusionEffect)
	{
	case 1: // SunPea: warm golden sun-petals + bright ivory streaks
		PushRing({ theX, theY, 4.0f, 30.0f, 0.78f, 0, 22, Sexy::Color(255, 222, 92, 255), false });
		emitPuff(Sexy::Color(255, 240, 148, 255), 11.5f, 16);
		emitRadial(6, 1.5f, 3.3f, -0.55f, 3.8f, 5.8f, 22, 34, 2, 2,
			Sexy::Color(255, 214, 72, 255), Sexy::Color(255, 244, 152, 255));
		emitRadial(4, 2.6f, 4.6f, -0.25f, 3.4f, 4.8f, 14, 22, 4, 4,
			Sexy::Color(255, 248, 206, 255), Sexy::Color(255, 216, 86, 255));
		break;

	case 2: // ArmorPeaKnockback: bronze double shield shock-ring + metallic sparks
		PushRing({ theX, theY, 5.0f, 37.0f, 0.70f, 0, 24, Sexy::Color(226, 178, 92, 255), true });
		emitPuff(Sexy::Color(224, 232, 188, 255), 11.0f, 14);
		emitRadial(8, 2.2f, 4.8f, -0.20f, 3.2f, 5.0f, 14, 24, 4, 0,
			Sexy::Color(232, 192, 102, 255), Sexy::Color(196, 228, 154, 255));
		break;

	case 3: // FrostFlameShock: sapphire blue-flame + ice-cyan shock rings & frost crystals
		PushRing({ theX, theY, 5.0f, 44.0f, 0.74f, 0, 26, Sexy::Color(56, 178, 255, 255), false });
		PushRing({ theX, theY, 3.0f, 34.0f, 0.74f, 0, 20, Sexy::Color(168, 246, 255, 255), true });
		emitPuff(Sexy::Color(162, 238, 255, 255), 14.5f, 18);
		emitRadial(5, 2.6f, 5.2f, -0.45f, 4.0f, 6.0f, 16, 26, 4, 4,
			Sexy::Color(52, 168, 255, 255), Sexy::Color(152, 240, 255, 255));
		emitRadial(4, 1.6f, 3.6f, -0.15f, 4.4f, 6.4f, 22, 34, 3, 4,
			Sexy::Color(224, 252, 255, 255), Sexy::Color(92, 222, 255, 255));
		break;

	case 4: // TwinFrost: double icy ring + crystalline snowflakes + cyan shards
	case 7: // FrostFlameChill: crisp icy ring + crystalline snowflakes + pale cyan shards
		PushRing({ theX, theY, 4.0f, (theFusionEffect == 4) ? 31.0f : 27.0f, 0.76f, 0, 22,
			Sexy::Color(132, 232, 255, 255), (theFusionEffect == 4) });
		emitPuff(Sexy::Color(208, 244, 255, 255), 11.5f, 16);
		emitRadial((theFusionEffect == 4) ? 5 : 4, 1.2f, 2.9f, -0.10f, 4.4f, 6.6f, 24, 38, 3, 3,
			Sexy::Color(228, 252, 255, 255), Sexy::Color(126, 224, 255, 255));
		emitRadial(4, 2.4f, 4.4f, 0.0f, 3.2f, 4.6f, 14, 21, 4, 4,
			Sexy::Color(218, 250, 255, 255), Sexy::Color(112, 214, 255, 255));
		break;

	case 5: // CherrySplash: punchy crimson explosion ring + inner flash ring + embers & hot stars
		PushRing({ theX, theY, 6.0f, 48.0f, 0.72f, 0, 26, Sexy::Color(255, 62, 74, 255), true });
		PushRing({ theX, theY, 3.0f, 26.0f, 0.72f, 0, 15, Sexy::Color(255, 222, 108, 255), false });
		emitPuff(Sexy::Color(255, 138, 72, 255), 16.0f, 18);
		emitRadial(8, 2.8f, 5.8f, -0.55f, 4.0f, 6.4f, 16, 28, 4, 4,
			Sexy::Color(255, 76, 68, 255), Sexy::Color(255, 198, 76, 255));
		emitRadial(3, 1.4f, 3.0f, -0.75f, 4.2f, 5.8f, 16, 24, 1, 1,
			Sexy::Color(255, 240, 168, 255), Sexy::Color(255, 118, 86, 255));
		break;

	case 6: // Blue Frostfire Melon: wide ground-hugging sapphire frostfire blast + frost crystals
		PushRing({ theX, theY + 4.0f, 7.0f, 56.0f, 0.56f, 0, 30, Sexy::Color(54, 184, 255, 255), true });
		PushRing({ theX, theY + 4.0f, 4.0f, 38.0f, 0.56f, 0, 22, Sexy::Color(186, 248, 255, 255), false });
		emitPuff(Sexy::Color(124, 226, 255, 255), 17.5f, 20);
		emitRadial(8, 2.4f, 5.5f, -1.15f, 4.0f, 6.6f, 18, 32, 4, 4,
			Sexy::Color(168, 246, 255, 255), Sexy::Color(46, 152, 255, 255));
		emitRadial(4, 1.4f, 3.0f, -0.85f, 4.2f, 5.8f, 20, 30, 3, 0,
			Sexy::Color(224, 252, 255, 255), Sexy::Color(86, 214, 255, 255));
		break;

	case 8: // BlueFrostfire: supercharged sapphire frostfire ring + icy diamonds
	case 9: // UltimateBlueGatling
	case 10: // UltimateFrostfireTri
		PushRing({ theX, theY, 5.0f, (theFusionEffect >= 9) ? 54.0f : 48.0f, 0.72f, 0, 26, Sexy::Color(48, 174, 255, 255), true });
		PushRing({ theX, theY, 3.0f, 34.0f, 0.72f, 0, 18, (theFusionEffect >= 9) ? Sexy::Color(255, 232, 138, 255) : Sexy::Color(196, 250, 255, 255), false });
		emitPuff(Sexy::Color(142, 234, 255, 255), 16.0f, 18);
		emitRadial(6, 2.6f, 5.4f, -0.45f, 4.0f, 6.2f, 16, 28, 4, 4,
			Sexy::Color(54, 182, 255, 255), Sexy::Color(182, 248, 255, 255));
		emitRadial(4, 1.5f, 3.4f, -0.20f, 4.2f, 6.0f, 20, 32, 3, 0,
			Sexy::Color(228, 254, 255, 255), Sexy::Color(76, 212, 255, 255));
		break;

	case 11: // UltimateFrostfireMelon: giant sapphire-violet frostfire meteor crater burst
		PushRing({ theX, theY + 4.0f, 8.0f, 72.0f, 0.56f, 0, 34, Sexy::Color(62, 198, 255, 255), true });
		PushRing({ theX, theY + 4.0f, 5.0f, 48.0f, 0.56f, 0, 24, Sexy::Color(168, 118, 255, 255), false });
		emitPuff(Sexy::Color(142, 238, 255, 255), 21.0f, 22);
		emitRadial(10, 2.6f, 6.2f, -1.2f, 4.4f, 7.2f, 20, 34, 4, 3,
			Sexy::Color(178, 248, 255, 255), Sexy::Color(86, 152, 255, 255));
		break;

	case 12: // UltimateSolarCannon: golden-crimson solar supernova blast
		PushRing({ theX, theY, 8.0f, 66.0f, 0.72f, 0, 30, Sexy::Color(255, 206, 74, 255), true });
		PushRing({ theX, theY, 4.0f, 42.0f, 0.72f, 0, 20, Sexy::Color(255, 86, 68, 255), false });
		emitPuff(Sexy::Color(255, 230, 128, 255), 19.0f, 20);
		emitRadial(10, 2.8f, 6.2f, -0.6f, 4.2f, 6.8f, 18, 30, 4, 1,
			Sexy::Color(255, 222, 88, 255), Sexy::Color(255, 92, 68, 255));
		break;

	case 13: // ApexOmniBolt (Tier-3 ApexOmniPea): frostfire-solar-cherry prismatic detonation
		PushRing({ theX, theY, 9.0f, 76.0f, 0.72f, 0, 32, Sexy::Color(88, 236, 255, 255), true });
		PushRing({ theX, theY, 6.0f, 54.0f, 0.72f, 0, 24, Sexy::Color(255, 212, 86, 255), false });
		PushRing({ theX, theY, 4.0f, 34.0f, 0.72f, 0, 18, Sexy::Color(255, 96, 78, 255), false });
		emitPuff(Sexy::Color(210, 250, 255, 255), 22.0f, 22);
		emitRadial(8, 2.8f, 6.4f, -0.7f, 4.4f, 7.2f, 18, 30, 4, 3,
			Sexy::Color(118, 244, 255, 255), Sexy::Color(255, 218, 92, 255));
		emitRadial(6, 2.4f, 5.4f, -0.5f, 3.8f, 6.0f, 16, 26, 1, 4,
			Sexy::Color(255, 118, 86, 255), Sexy::Color(255, 248, 198, 255));
		break;

	case 14: // ApexAstralComet (Tier-3 ApexAstralMelon): galactic starfall crater shockwave
		PushRing({ theX, theY + 4.0f, 10.0f, 84.0f, 0.56f, 0, 36, Sexy::Color(164, 112, 255, 255), true });
		PushRing({ theX, theY + 4.0f, 6.0f, 60.0f, 0.56f, 0, 28, Sexy::Color(68, 224, 255, 255), false });
		PushRing({ theX, theY + 4.0f, 4.0f, 38.0f, 0.56f, 0, 20, Sexy::Color(255, 226, 112, 255), false });
		emitPuff(Sexy::Color(196, 168, 255, 255), 24.0f, 24);
		emitRadial(9, 2.6f, 6.6f, -1.2f, 4.6f, 7.6f, 20, 34, 1, 3,
			Sexy::Color(255, 236, 142, 255), Sexy::Color(116, 224, 255, 255));
		emitRadial(6, 2.0f, 4.8f, -0.8f, 3.8f, 6.2f, 18, 28, 4, 4,
			Sexy::Color(186, 132, 255, 255), Sexy::Color(255, 248, 216, 255));
		break;

	case 15: // ApexAbyssalSpore (Tier-3 ApexAbyssalGloom): crimson-violet abyssal nova
		PushRing({ theX, theY, 9.0f, 78.0f, 0.68f, 0, 32, Sexy::Color(226, 58, 146, 255), true });
		PushRing({ theX, theY, 6.0f, 54.0f, 0.68f, 0, 24, Sexy::Color(124, 62, 228, 255), false });
		PushRing({ theX, theY, 4.0f, 34.0f, 0.68f, 0, 18, Sexy::Color(255, 174, 234, 255), false });
		emitPuff(Sexy::Color(232, 108, 198, 255), 22.0f, 22);
		emitRadial(8, 2.4f, 6.0f, -0.5f, 4.2f, 6.8f, 18, 30, 4, 3,
			Sexy::Color(255, 126, 178, 255), Sexy::Color(142, 74, 242, 255));
		emitRadial(6, 2.0f, 4.6f, -0.4f, 3.6f, 5.8f, 16, 26, 1, 4,
			Sexy::Color(255, 212, 248, 255), Sexy::Color(220, 56, 132, 255));
		break;

	default:
		if (!theIsHeroUlt)
		{
			PushRing({ theX, theY, 3.0f, 18.0f, 0.80f, 0, 14, Sexy::Color(255, 244, 196, 255), false });
			emitRadial(3, 1.8f, 3.4f, -0.20f, 2.8f, 4.0f, 12, 18, 4, 4,
				Sexy::Color(255, 248, 214, 255), Sexy::Color(255, 226, 128, 255));
		}
		break;
	}

	// Radiant golden star-burst for Hero Ult (standalone or layered concisely onto a fusion hit).
	if (theIsHeroUlt)
	{
		PushRing({ theX, theY, 7.0f, 46.0f, 0.76f, 0, 28, Sexy::Color(255, 226, 108, 255), true });
		if (theFusionEffect == 0)
		{
			PushRing({ theX, theY, 4.0f, 32.0f, 0.76f, 0, 20, Sexy::Color(118, 242, 255, 255), false });
			emitPuff(Sexy::Color(255, 242, 168, 255), 16.0f, 19);
			emitRadial(6, 1.8f, 4.0f, -0.45f, 4.6f, 6.8f, 22, 34, 1, 1,
				Sexy::Color(255, 236, 126, 255), Sexy::Color(255, 252, 214, 255));
			emitRadial(5, 2.8f, 5.2f, -0.25f, 3.8f, 5.4f, 15, 24, 4, 4,
				Sexy::Color(255, 248, 198, 255), Sexy::Color(126, 244, 255, 255));
		}
		else
		{
			emitRadial(5, 2.2f, 4.4f, -0.50f, 4.4f, 6.4f, 20, 32, 1, 1,
				Sexy::Color(255, 234, 118, 255), Sexy::Color(255, 252, 212, 255));
		}
	}
}

// ---------------------------------------------------------------------------
// Update & Rendering Layers
// ---------------------------------------------------------------------------

void VfxManager::Update()
{
	for (int i = 0; i < mParticleCount;)
	{
		SparkParticle& p = mParticles[i];
		p.mAge++;
		if (p.mAge >= p.mDuration)
		{
			mParticles[i] = mParticles[--mParticleCount];
			continue;
		}

		const float phase = p.mSize * 13.7f + p.mSpin * 29.0f;
		switch (p.mShape)
		{
		case 2: // petal/leaf flutter
			p.mVx = p.mVx * 0.955f + std::sin(static_cast<float>(p.mAge) * 0.11f + phase) * 0.045f;
			p.mVy = p.mVy * 0.962f + 0.022f;
			break;
		case 3: // snowflake gentle breeze descent
			p.mVx = p.mVx * 0.96f + std::sin(static_cast<float>(p.mAge) * 0.055f + phase) * 0.026f;
			p.mVy = p.mVy * 0.985f + 0.012f;
			if (p.mVy > 1.15f)
				p.mVy = 1.15f;
			break;
		case 4: // directional velocity-driven spark/ember streak
			p.mVx *= 0.875f;
			p.mVy = p.mVy * 0.875f + 0.032f;
			if (std::abs(p.mVx) + std::abs(p.mVy) > 0.02f)
				p.mAngle = std::atan2(p.mVy, p.mVx);
			break;
		case 5: // soft expanding muzzle/impact puff orb
			p.mVx *= 0.88f;
			p.mVy = p.mVy * 0.88f - 0.012f;
			break;
		case 6: // PopCap translucent fume/gloom bubble cloud (level travel + gentle aerodynamic drag)
			p.mVx *= 0.962f;
			p.mVy *= 0.950f;
			break;
		default: // diamond & star buoyant drift
			p.mVx = p.mVx * 0.955f + std::sin(static_cast<float>(p.mAge) * 0.12f + phase) * 0.022f;
			p.mVy = p.mVy * 0.965f - 0.014f;
			break;
		}
		p.mX += p.mVx;
		p.mY += p.mVy;
		p.mAngle += p.mSpin;
		++i;
	}

	for (int i = 0; i < mRingCount;)
	{
		mRings[i].mAge++;
		if (mRings[i].mAge >= mRings[i].mDuration)
		{
			mRings[i] = mRings[--mRingCount];
			continue;
		}
		++i;
	}

	for (int i = 0; i < mPillarCount;)
	{
		mPillars[i].mAge++;
		if (mPillars[i].mAge >= mPillars[i].mDuration)
		{
			mPillars[i] = mPillars[--mPillarCount];
			continue;
		}
		++i;
	}

	for (int i = 0; i < mWashCount;)
	{
		mWashes[i].mAge++;
		if (mWashes[i].mAge >= mWashes[i].mDuration)
		{
			mWashes[i] = mWashes[--mWashCount];
			continue;
		}
		++i;
	}

	UpdateImpactFx();
}

void VfxManager::DrawGroundLayer(Sexy::Graphics* g)
{
	if (g == nullptr || mRingCount == 0)
		return;

	EnsureWhiteImage();
	EnsureGlowImage();

	Sexy::GraphicsStateGuard aGuard(*g);
	g->SetDrawMode(Sexy::Graphics::DRAWMODE_ADDITIVE);
	g->SetColorizeImages(false);
	g->SetLinearBlend(true);

	Sexy::Image* white = mWhiteImage.get();
	if (white != nullptr)
	{
		TriBatcher batch(g, white);
		for (int i = 0; i < mRingCount; ++i)
		{
			const ShockwaveRing& ring = mRings[i];
			if (ring.mDuration <= 0)
				continue;
			const float t = Clamp01(static_cast<float>(ring.mAge) / static_cast<float>(ring.mDuration));
			const float eased = EaseOutCubic(t);
			const float fadeIn = SmoothStep(t / 0.14f);
			const float fadeOut = 1.0f - SmoothStep((t - 0.18f) / 0.82f);
			const float alpha = fadeIn * fadeOut;
			if (alpha <= 0.005f)
				continue;

			const float rx = ring.mStartR + (ring.mEndR - ring.mStartR) * eased;
			const float ry = rx * ring.mAspectY;
			const float rot = t * 2.2f;
			const float thick = 2.6f * (1.0f - 0.55f * t);

			EmitEllipseRibbon(batch, ring.mX, ring.mY, rx, ry, rot,
				thick * 1.4f, thick * 2.5f, ScaleAlpha(ring.mColor, alpha * 0.34f), 0.30f);
			EmitEllipseRibbon(batch, ring.mX, ring.mY, rx, ry, rot,
				thick * 0.5f, 0.9f, ScaleAlpha(Brighten(ring.mColor, 0.36f), alpha * 0.92f), 0.25f);

			if (ring.mDoubleRing && t > 0.08f)
			{
				const float t2 = Clamp01((t - 0.08f) / 0.92f);
				const float r2 = ring.mStartR + (ring.mEndR * 0.72f - ring.mStartR) * EaseOutCubic(t2);
				const float a2 = (1.0f - SmoothStep((t2 - 0.1f) / 0.9f)) * fadeIn * 0.72f;
				if (a2 > 0.008f)
				{
					EmitEllipseRibbon(batch, ring.mX, ring.mY, r2, r2 * ring.mAspectY, -rot * 1.25f,
						0.85f, 1.35f, ScaleAlpha(Brighten(ring.mColor, 0.58f), a2), 0.40f);
				}
			}
		}
		batch.Flush();
		return;
	}

	for (int i = 0; i < mRingCount; ++i)
	{
		const ShockwaveRing& ring = mRings[i];
		if (ring.mDuration <= 0)
			continue;
		const float t = Clamp01(static_cast<float>(ring.mAge) / static_cast<float>(ring.mDuration));
		const float rx = ring.mStartR + (ring.mEndR - ring.mStartR) * EaseOutCubic(t);
		const float alpha = 1.0f - SmoothStep(t);
		DrawRadiantRing(g, ring.mX, ring.mY, rx, rx * ring.mAspectY, t * 2.2f,
			ScaleAlpha(ring.mColor, alpha), 0, 1.8f);
	}
}

void VfxManager::DrawAirLayer(Sexy::Graphics* g)
{
	if (g == nullptr || (mPillarCount == 0 && mParticleCount == 0 && mWashCount == 0 && mImpactFx.mFlashTicks <= 0))
		return;

	EnsureWhiteImage();
	EnsureGlowImage();

	Sexy::GraphicsStateGuard aGuard(*g);
	g->SetColorizeImages(false);
	g->SetLinearBlend(true);

	Sexy::Image* white = mWhiteImage.get();
	Sexy::Image* glow = mGlowImage.get();

	// 1. Celestial light pillars.
	for (int i = 0; i < mPillarCount; ++i)
	{
		const LightPillar& p = mPillars[i];
		if (p.mDuration <= 0)
			continue;
		const float t = Clamp01(static_cast<float>(p.mAge) / static_cast<float>(p.mDuration));
		const float fadeIn = SmoothStep(t / 0.16f);
		const float fadeOut = 1.0f - SmoothStep((t - 0.30f) / 0.70f);
		const float widthScale = 0.65f + 0.55f * EaseOutQuart(t);
		DrawLightBeam(g, p.mX, p.mBottomY, p.mWidth * widthScale, p.mHeight, fadeIn * fadeOut, p.mColor);
	}

	// 2. Botanical petals (NORMAL blend for rich translucent color body).
	if (white != nullptr && mParticleCount > 0)
	{
		g->SetDrawMode(Sexy::Graphics::DRAWMODE_NORMAL);
		TriBatcher petalBatch(g, white);
		for (int i = 0; i < mParticleCount; ++i)
		{
			const SparkParticle& p = mParticles[i];
			if (p.mShape != 2 || p.mDuration <= 0)
				continue;
			const float t = Clamp01(static_cast<float>(p.mAge) / static_cast<float>(p.mDuration));
			const float alpha = SmoothStep(t / 0.14f) * (1.0f - SmoothStep((t - 0.45f) / 0.55f));
			if (alpha <= 0.01f)
				continue;
			EmitPetal(petalBatch, p.mX, p.mY, p.mSize * 1.45f, p.mSize * 0.88f, p.mAngle, ScaleAlpha(p.mColor, alpha * 0.90f));
		}
		petalBatch.Flush();

		// 2B. PopCap-style translucent fume/gloom bubbles (NORMAL blend — crisp over bright lawn, Pumpkins & zombies).
		if (glow != nullptr)
		{
			g->SetDrawMode(Sexy::Graphics::DRAWMODE_NORMAL);
			TriBatcher bubbleBatch(g, glow);
			for (int i = 0; i < mParticleCount; ++i)
			{
				const SparkParticle& p = mParticles[i];
				if (p.mShape != 6 || p.mDuration <= 0)
					continue;
				const float t = Clamp01(static_cast<float>(p.mAge) / static_cast<float>(p.mDuration));
				const float aEnv = SmoothStep(t / 0.14f) * (1.0f - SmoothStep((t - 0.42f) / 0.58f));
				if (aEnv <= 0.01f)
					continue;
				const float aRad = p.mSize * (0.62f + 0.62f * EaseOutCubic(t));
				const float aRx = aRad * 1.12f;
				const float aRy = aRad * 0.94f;
				bubbleBatch.AddGlowSprite(p.mX, p.mY, aRx, aRy, PackTriColor(ScaleAlpha(p.mColor, aEnv)));
				bubbleBatch.AddGlowSprite(
					p.mX - aRx * 0.22f, p.mY - aRy * 0.22f, aRx * 0.44f, aRy * 0.40f,
					PackTriColor(MakeColor(246, 253, 255, ClampByte(RoundToInt(185.0f * aEnv)))));
			}
			bubbleBatch.Flush();

			// Crisp translucent bubble rim ring for unmistakable PopCap fume silhouette.
			TriBatcher rimBatch(g, white);
			for (int i = 0; i < mParticleCount; ++i)
			{
				const SparkParticle& p = mParticles[i];
				if (p.mShape != 6 || p.mDuration <= 0)
					continue;
				const float t = Clamp01(static_cast<float>(p.mAge) / static_cast<float>(p.mDuration));
				const float aEnv = SmoothStep(t / 0.14f) * (1.0f - SmoothStep((t - 0.42f) / 0.58f));
				if (aEnv <= 0.02f)
					continue;
				const float aRad = p.mSize * (0.62f + 0.62f * EaseOutCubic(t)) * 0.72f;
				EmitEllipseRibbon(rimBatch, p.mX, p.mY, aRad * 1.10f, aRad * 0.92f, p.mAngle, 1.5f, 2.0f,
					ScaleAlpha(Brighten(p.mColor, 0.35f), aEnv * 0.68f), 0.25f);
			}
			rimBatch.Flush();
		}

		// 3. Soft Gaussian glow blooms under all particles (ADDITIVE).
		g->SetDrawMode(Sexy::Graphics::DRAWMODE_ADDITIVE);
		if (glow != nullptr)
		{
			TriBatcher glowBatch(g, glow);
			for (int i = 0; i < mParticleCount; ++i)
			{
				const SparkParticle& p = mParticles[i];
				if (p.mShape == 6 || p.mDuration <= 0)
					continue;
				const float t = Clamp01(static_cast<float>(p.mAge) / static_cast<float>(p.mDuration));
				const float baseAlpha = SmoothStep(t / 0.14f) * (1.0f - SmoothStep((t - 0.42f) / 0.58f));
				if (baseAlpha <= 0.01f)
					continue;
				const float twinkle = (p.mShape == 1)
					? (0.72f + 0.28f * std::sin(static_cast<float>(p.mAge) * 0.34f + p.mSize * 5.1f))
					: 1.0f;
				const float glowFactor = (p.mShape == 5)
					? 0.46f
					: ((p.mShape == 4) ? 0.38f : ((p.mShape == 2) ? 0.36f : 0.62f));
				const float rad = (p.mShape == 5)
					? (p.mSize * (0.70f + 0.95f * EaseOutCubic(t)))
					: (p.mSize * (p.mShape == 4 ? 1.15f : (p.mShape == 3 ? 1.55f : 1.85f)));
				const float alphaForGlow = (p.mShape == 5)
					? (SmoothStep(t / 0.10f) * (1.0f - SmoothStep(t)))
					: baseAlpha;
				glowBatch.AddGlowSprite(p.mX, p.mY, rad, rad,
					PackTriColor(ScaleAlpha(Brighten(p.mColor, 0.28f), alphaForGlow * twinkle * glowFactor)));
			}
			glowBatch.Flush();
		}

		// 4. Crisp diamonds, 4-point twinkling stars, 6-point snowflakes, and velocity streaks (ADDITIVE).
		TriBatcher sparkBatch(g, white);
		for (int i = 0; i < mParticleCount; ++i)
		{
			const SparkParticle& p = mParticles[i];
			if (p.mShape == 2 || p.mShape == 5 || p.mShape == 6 || p.mDuration <= 0)
				continue;
			const float t = Clamp01(static_cast<float>(p.mAge) / static_cast<float>(p.mDuration));
			const float fadeIn = SmoothStep(t / 0.14f);
			const float fadeOut = 1.0f - SmoothStep((t - 0.40f) / 0.60f);
			const float twinkle = (p.mShape == 1)
				? (0.68f + 0.32f * std::sin(static_cast<float>(p.mAge) * 0.38f + p.mSize * 5.1f))
				: 1.0f;
			const float alpha = fadeIn * fadeOut * twinkle;
			if (alpha <= 0.01f)
				continue;

			const Sexy::Color col = ScaleAlpha(p.mColor, alpha);
			if (p.mShape == 0)
				EmitDiamond(sparkBatch, p.mX, p.mY, p.mSize * 0.68f, p.mSize * 1.15f, p.mAngle, col);
			else if (p.mShape == 1)
				EmitTwinkleStar4(sparkBatch, p.mX, p.mY, p.mSize * 1.15f, p.mSize * 0.26f, p.mAngle, col);
			else if (p.mShape == 3)
				EmitSnowflake(sparkBatch, p.mX, p.mY, p.mSize, p.mAngle, col);
			else if (p.mShape == 4)
			{
				const float spd = std::sqrt(p.mVx * p.mVx + p.mVy * p.mVy);
				const float len = p.mSize * (1.25f + std::min(2.6f, spd * 0.58f));
				const float hw = std::max(0.9f, p.mSize * 0.30f * (1.0f - 0.35f * t));
				const float streakAlpha = SmoothStep(t / 0.08f) * (1.0f - SmoothStep((t - 0.22f) / 0.78f));
				EmitSparkStreak(sparkBatch, p.mX, p.mY, p.mVx, p.mVy, p.mAngle, len, hw, ScaleAlpha(p.mColor, streakAlpha));
			}
		}
		sparkBatch.Flush();
	}
	else if (mParticleCount > 0)
	{
		g->SetDrawMode(Sexy::Graphics::DRAWMODE_ADDITIVE);
		for (int i = 0; i < mParticleCount; ++i)
		{
			const SparkParticle& p = mParticles[i];
			if (p.mDuration <= 0)
				continue;
			const float t = Clamp01(static_cast<float>(p.mAge) / static_cast<float>(p.mDuration));
			const float alpha = 1.0f - SmoothStep(t);
			const int s = std::max(2, RoundToInt(p.mSize));
			g->SetColor(ScaleAlpha(p.mColor, alpha));
			g->FillRect(RoundToInt(p.mX) - s / 2, RoundToInt(p.mY) - s / 2, s, s);
		}
	}

	// 5. Soft romantic screen washes, frost vignettes, and golden sweeping waves.
	if (mWashCount > 0)
	{
		const float bw = static_cast<float>(BOARD_WIDTH);
		const float bh = static_cast<float>(BOARD_HEIGHT);
		for (int i = 0; i < mWashCount; ++i)
		{
			const ScreenWash& w = mWashes[i];
			if (w.mDuration <= 0)
				continue;
			const float t = Clamp01(static_cast<float>(w.mAge) / static_cast<float>(w.mDuration));
			const float env = SmoothStep(t / 0.16f) * (1.0f - SmoothStep((t - 0.34f) / 0.66f));
			if (env <= 0.005f)
				continue;

			if (w.mStyle == 0) // warm golden dawn wash
			{
				g->SetDrawMode(Sexy::Graphics::DRAWMODE_ADDITIVE);
				if (white != nullptr)
				{
					TriBatcher washBatch(g, white);
					const Sexy::Color topCol = ScaleAlpha(Brighten(w.mColor, 0.35f), env * 1.15f);
					const Sexy::Color botCol = ScaleAlpha(w.mColor, env * 0.25f);
					washBatch.AddQuadFlat(0.0f, 0.0f, PackTriColor(topCol), bw, 0.0f, PackTriColor(topCol),
						bw, bh, PackTriColor(botCol), 0.0f, bh, PackTriColor(botCol));
				}
				else
				{
					g->SetColor(ScaleAlpha(w.mColor, env));
					g->FillRect(0, 0, BOARD_WIDTH, BOARD_HEIGHT);
				}
			}
			else if (w.mStyle == 1) // icy frost edge vignette
			{
				g->SetDrawMode(Sexy::Graphics::DRAWMODE_NORMAL);
				if (white != nullptr)
				{
					TriBatcher vigBatch(g, white);
					const uint32_t cEdge = PackTriColor(ScaleAlpha(w.mColor, env * 0.72f));
					const uint32_t cZero = PackTriColorZeroAlpha(w.mColor);
					const float bandX = 148.0f;
					const float bandY = 112.0f;

					// Top, bottom, left, and right feathered glacial frames.
					vigBatch.AddQuadFlat(0.0f, 0.0f, cEdge, bw, 0.0f, cEdge, bw, bandY, cZero, 0.0f, bandY, cZero);
					vigBatch.AddQuadFlat(0.0f, bh - bandY, cZero, bw, bh - bandY, cZero, bw, bh, cEdge, 0.0f, bh, cEdge);
					vigBatch.AddQuadFlat(0.0f, 0.0f, cEdge, bandX, 0.0f, cZero, bandX, bh, cZero, 0.0f, bh, cEdge);
					vigBatch.AddQuadFlat(bw - bandX, 0.0f, cZero, bw, 0.0f, cEdge, bw, bh, cEdge, bw - bandX, bh, cZero);
				}
				else
				{
					const int thick = 48;
					g->SetColor(ScaleAlpha(w.mColor, env * 0.65f));
					g->FillRect(0, 0, BOARD_WIDTH, thick);
					g->FillRect(0, BOARD_HEIGHT - thick, BOARD_WIDTH, thick);
					g->FillRect(0, thick, thick, BOARD_HEIGHT - thick * 2);
					g->FillRect(BOARD_WIDTH - thick, thick, thick, BOARD_HEIGHT - thick * 2);
				}
			}
			else // sweeping diagonal golden light wave across the 800x600 lawn
			{
				g->SetDrawMode(Sexy::Graphics::DRAWMODE_ADDITIVE);
				const float sweepT = EaseOutCubic(t);
				const float leadTop = -180.0f + (bw + 460.0f) * sweepT;
				const float leadBot = leadTop - 135.0f;
				const float waveEnv = SmoothStep(t / 0.12f) * (1.0f - SmoothStep((t - 0.52f) / 0.48f));
				if (white != nullptr)
				{
					TriBatcher sweepBatch(g, white);
					EmitDiagonalSweepBand(sweepBatch, leadTop, leadBot, 210.0f, 0.0f, bh,
						ScaleAlpha(w.mColor, waveEnv * 0.85f));
					EmitDiagonalSweepBand(sweepBatch, leadTop - 16.0f, leadBot - 16.0f, 64.0f, 0.0f, bh,
						ScaleAlpha(Brighten(w.mColor, 0.72f), waveEnv * 0.95f));
				}
				else
				{
					const int sx = RoundToInt(leadTop - 90.0f);
					g->SetColor(ScaleAlpha(w.mColor, waveEnv * 0.65f));
					g->FillRect(sx, 0, 120, BOARD_HEIGHT);
				}
			}
		}
	}

	// Deterministic zero-RNG impact screen flash overlay (quadratic decay).
	if (mImpactFx.mFlashTicks > 0 && mImpactFx.mFlashMaxTicks > 0)
	{
		const float aFlashT = Clamp01(
			static_cast<float>(mImpactFx.mFlashTicks) / static_cast<float>(mImpactFx.mFlashMaxTicks));
		const Sexy::Color aFlashCol = ScaleAlpha(mImpactFx.mFlashColor, aFlashT * aFlashT);
		if (aFlashCol.mAlpha > 0)
		{
			Sexy::GraphicsStateGuard aFlashGuard(*g);
			g->SetDrawMode(Sexy::Graphics::DRAWMODE_ADDITIVE);
			g->SetColor(aFlashCol);
			g->FillRect(0, 0, BOARD_WIDTH, BOARD_HEIGHT);
		}
	}
}

// ---------------------------------------------------------------------------
// M7: Roguelike Relic Icons, Synergy Bond Icons, Warcry VFX & Mutant Cues
// (STRICT: Zero RNG — purely deterministic math from coordinates & time!)
// ---------------------------------------------------------------------------

namespace
{

constexpr float kGoldenAngle = 2.39996323f;

inline Sexy::Color MakeInkOutline(const Sexy::Color& base = Sexy::Color(22, 16, 28, 242)) noexcept
{
	return base;
}

void EmitCrescent(
	TriBatcher& batch,
	float cx,
	float cy,
	float outerR,
	float rotRad,
	const Sexy::Color& colLit,
	const Sexy::Color& colDeep,
	const Sexy::Color& inkCol,
	float inkHalfW)
{
	constexpr int kSegs = 16;
	// Exact two-circle intersection: outer (0,0) R=1, inner (d,0) r_in=0.80, d=0.50.
	constexpr float kShift = 0.50f;
	constexpr float kInnerR = 0.80f;
	// Horns sit at (0.61, +/-0.7924) on unit outer circle.
	const float aOuterHorn = std::atan2(0.7924014f, 0.61f);
	const float aInnerHorn = std::atan2(0.7924014f, 0.61f - kShift);
	const float ca = std::cos(rotRad);
	const float sa = std::sin(rotRad);

	auto xform = [cx, cy, outerR, ca, sa](float lx, float ly, float& ox, float& oy) noexcept {
		ox = cx + (lx * ca - ly * sa) * outerR;
		oy = cy + (lx * sa + ly * ca) * outerR;
	};

	float ox[kSegs + 1];
	float oy[kSegs + 1];
	float ix[kSegs + 1];
	float iy[kSegs + 1];

	for (int i = 0; i <= kSegs; ++i)
	{
		const float t = static_cast<float>(i) / static_cast<float>(kSegs);
		// Sweep outer arc through the left belly (pi) from top horn to bottom horn.
		const float ao = aOuterHorn + (kTwoPi - 2.0f * aOuterHorn) * t;
		const float ai = aInnerHorn + (kTwoPi - 2.0f * aInnerHorn) * t;
		xform(std::cos(ao), std::sin(ao), ox[i], oy[i]);
		xform(kShift + std::cos(ai) * kInnerR, std::sin(ai) * kInnerR, ix[i], iy[i]);
	}

	for (int i = 0; i < kSegs; ++i)
	{
		const float t0 = static_cast<float>(i) / static_cast<float>(kSegs);
		const float t1 = static_cast<float>(i + 1) / static_cast<float>(kSegs);
		const Sexy::Color cO0 = LerpColor(colLit, colDeep, t0);
		const Sexy::Color cO1 = LerpColor(colLit, colDeep, t1);
		const Sexy::Color cI0 = Brighten(cO0, 0.24f);
		const Sexy::Color cI1 = Brighten(cO1, 0.24f);
		if (i == 0)
		{
			batch.AddTriFlat(ox[0], oy[0], PackTriColor(colLit),
				ox[1], oy[1], PackTriColor(cO1),
				ix[1], iy[1], PackTriColor(cI1));
		}
		else if (i == kSegs - 1)
		{
			batch.AddTriFlat(ox[i], oy[i], PackTriColor(cO0),
				ox[kSegs], oy[kSegs], PackTriColor(colDeep),
				ix[i], iy[i], PackTriColor(cI0));
		}
		else
		{
			batch.AddQuadFlat(
				ox[i], oy[i], PackTriColor(cO0),
				ox[i + 1], oy[i + 1], PackTriColor(cO1),
				ix[i + 1], iy[i + 1], PackTriColor(cI1),
				ix[i], iy[i], PackTriColor(cI0));
		}
	}

	if (inkCol.mAlpha > 0 && inkHalfW > 0.0f)
	{
		for (int i = 0; i < kSegs; ++i)
		{
			EmitSegmentAA(batch, ox[i], oy[i], ox[i + 1], oy[i + 1], inkHalfW, inkCol, inkCol);
			EmitSegmentAA(batch, ix[i], iy[i], ix[i + 1], iy[i + 1], inkHalfW * 0.85f, inkCol, inkCol);
		}
	}
}

void EmitKiteShield(
	TriBatcher& batch,
	float cx,
	float cy,
	float rx,
	float ry,
	const Sexy::Color& colLeft,
	const Sexy::Color& colRight,
	const Sexy::Color& rimCol,
	const Sexy::Color& inkCol,
	float inkHalfW)
{
	// 8-point symmetric heraldic kite shield split down the center spine.
	const float topY = cy - ry * 0.90f;
	const float browY = cy - ry * 0.66f;
	const float midY = cy + ry * 0.06f;
	const float lowY = cy + ry * 0.56f;
	const float tipY = cy + ry * 0.98f;

	const float lX[4] = { cx - rx * 0.86f, cx - rx * 0.92f, cx - rx * 0.62f, cx };
	const float lY[4] = { browY, midY, lowY, tipY };
	const float rX[4] = { cx + rx * 0.86f, cx + rx * 0.92f, cx + rx * 0.62f, cx };
	const float rY[4] = { browY, midY, lowY, tipY };

	const uint32_t cTopL = PackTriColor(Brighten(colLeft, 0.25f));
	const uint32_t cMidL = PackTriColor(colLeft);
	const uint32_t cBotL = PackTriColor(Deepen(colLeft, 0.16f));

	const uint32_t cTopR = PackTriColor(Brighten(colRight, 0.14f));
	const uint32_t cMidR = PackTriColor(colRight);
	const uint32_t cBotR = PackTriColor(Deepen(colRight, 0.26f));

	// Left half (sunlit bevel)
	batch.AddQuadFlat(cx, topY, cTopL, cx, midY, cMidL, lX[1], lY[1], cMidL, lX[0], lY[0], cTopL);
	batch.AddQuadFlat(cx, midY, cMidL, cx, lowY, cBotL, lX[2], lY[2], cBotL, lX[1], lY[1], cMidL);
	batch.AddTriFlat(cx, lowY, cBotL, cx, tipY, cBotL, lX[2], lY[2], cBotL);

	// Right half (shaded bevel)
	batch.AddQuadFlat(cx, topY, cTopR, rX[0], rY[0], cTopR, rX[1], rY[1], cMidR, cx, midY, cMidR);
	batch.AddQuadFlat(cx, midY, cMidR, rX[1], rY[1], cMidR, rX[2], rY[2], cBotR, cx, lowY, cBotR);
	batch.AddTriFlat(cx, lowY, cBotR, rX[2], rY[2], cBotR, cx, tipY, cBotR);

	// Inner metallic trim stroke + outer dark PopCap ink outline.
	const float px[8] = { cx, rX[0], rX[1], rX[2], cx, lX[2], lX[1], lX[0] };
	const float py[8] = { topY, rY[0], rY[1], rY[2], tipY, lY[2], lY[1], lY[0] };
	if (rimCol.mAlpha > 0)
	{
		for (int i = 0; i < 8; ++i)
		{
			const int j = (i + 1) & 7;
			EmitSegmentAA(batch, px[i], py[i], px[j], py[j], inkHalfW * 1.15f, rimCol, rimCol);
		}
	}
	if (inkCol.mAlpha > 0 && inkHalfW > 0.0f)
	{
		for (int i = 0; i < 8; ++i)
		{
			const int j = (i + 1) & 7;
			EmitSegmentAA(batch,
				cx + (px[i] - cx) * 1.07f, cy + (py[i] - cy) * 1.06f,
				cx + (px[j] - cx) * 1.07f, cy + (py[j] - cy) * 1.06f,
				inkHalfW, inkCol, inkCol);
		}
	}
}

void EmitFlameTongue(
	TriBatcher& batch,
	float cx,
	float cy,
	float rx,
	float ry,
	float sway,
	const Sexy::Color& colOuter,
	const Sexy::Color& colCore,
	const Sexy::Color& inkCol,
	float inkHalfW)
{
	// Non-overlapping vertical bands from rounded base up to flickering tip.
	constexpr int kBands = 6;
	static constexpr float kY[kBands + 1] = { 0.96f, 0.72f, 0.36f, -0.02f, -0.38f, -0.72f, -1.04f };
	static constexpr float kW[kBands + 1] = { 0.00f, 0.80f, 0.96f, 0.78f, 0.50f, 0.24f, 0.00f };
	static constexpr float kS[kBands + 1] = { 0.00f, -0.02f, 0.04f, -0.08f, 0.06f, -0.10f, 0.14f };

	float lx[kBands + 1], rxp[kBands + 1], yy[kBands + 1];
	for (int i = 0; i <= kBands; ++i)
	{
		const float shift = kS[i] * sway * rx;
		lx[i] = cx + shift - kW[i] * rx;
		rxp[i] = cx + shift + kW[i] * rx;
		yy[i] = cy + kY[i] * ry;
	}

	for (int i = 0; i < kBands; ++i)
	{
		const float t0 = static_cast<float>(i) / static_cast<float>(kBands);
		const float t1 = static_cast<float>(i + 1) / static_cast<float>(kBands);
		const Sexy::Color c0 = LerpColor(colOuter, Brighten(colOuter, 0.34f), t0);
		const Sexy::Color c1 = LerpColor(colOuter, Brighten(colOuter, 0.34f), t1);
		if (i == 0)
			batch.AddTriFlat(cx, yy[0], PackTriColor(c0), rxp[1], yy[1], PackTriColor(c1), lx[1], yy[1], PackTriColor(c1));
		else if (i == kBands - 1)
			batch.AddTriFlat(lx[i], yy[i], PackTriColor(c0), rxp[i], yy[i], PackTriColor(c0), lx[kBands], yy[kBands], PackTriColor(c1));
		else
			batch.AddQuadFlat(lx[i], yy[i], PackTriColor(c0), rxp[i], yy[i], PackTriColor(c0),
				rxp[i + 1], yy[i + 1], PackTriColor(c1), lx[i + 1], yy[i + 1], PackTriColor(c1));
	}

	if (inkCol.mAlpha > 0 && inkHalfW > 0.0f)
	{
		for (int i = 0; i < kBands; ++i)
		{
			EmitSegmentAA(batch, lx[i], yy[i], lx[i + 1], yy[i + 1], inkHalfW, inkCol, inkCol);
			EmitSegmentAA(batch, rxp[i], yy[i], rxp[i + 1], yy[i + 1], inkHalfW, inkCol, inkCol);
		}
	}

	if (colCore.mAlpha > 0)
	{
		const float crx = rx * 0.48f;
		const float cry = ry * 0.54f;
		const float ccy = cy + ry * 0.24f;
		EmitFlameTongue(batch, cx, ccy, crx, cry, -sway * 0.65f, colCore, Sexy::Color(0, 0, 0, 0), Sexy::Color(0, 0, 0, 0), 0.0f);
	}
}

void EmitGearCog(
	TriBatcher& batch,
	float cx,
	float cy,
	float outerR,
	float innerR,
	float holeR,
	int teeth,
	float rotRad,
	const Sexy::Color& colLit,
	const Sexy::Color& colDeep,
	const Sexy::Color& inkCol,
	float inkHalfW)
{
	const float step = kTwoPi / static_cast<float>(teeth);
	for (int i = 0; i < teeth; ++i)
	{
		const float aC = rotRad + static_cast<float>(i) * step;
		const float a0 = aC - step * 0.24f;
		const float a1 = aC + step * 0.24f;
		const float b0 = aC - step * 0.16f;
		const float b1 = aC + step * 0.16f;

		const float ix0 = cx + std::cos(a0) * innerR * 0.94f;
		const float iy0 = cy + std::sin(a0) * innerR * 0.94f;
		const float ix1 = cx + std::cos(a1) * innerR * 0.94f;
		const float iy1 = cy + std::sin(a1) * innerR * 0.94f;
		const float ox0 = cx + std::cos(b0) * outerR;
		const float oy0 = cy + std::sin(b0) * outerR;
		const float ox1 = cx + std::cos(b1) * outerR;
		const float oy1 = cy + std::sin(b1) * outerR;

		const float shade = 0.5f + 0.5f * std::sin(aC - 0.8f);
		const Sexy::Color cTooth = LerpColor(colDeep, colLit, shade);
		batch.AddQuadFlat(ix0, iy0, PackTriColor(cTooth), ox0, oy0, PackTriColor(Brighten(cTooth, 0.22f)),
			ox1, oy1, PackTriColor(Brighten(cTooth, 0.12f)), ix1, iy1, PackTriColor(Deepen(cTooth, 0.12f)));

		if (inkCol.mAlpha > 0 && inkHalfW > 0.0f)
		{
			EmitSegmentAA(batch, ix0, iy0, ox0, oy0, inkHalfW * 0.82f, inkCol, inkCol);
			EmitSegmentAA(batch, ox0, oy0, ox1, oy1, inkHalfW * 0.82f, inkCol, inkCol);
			EmitSegmentAA(batch, ox1, oy1, ix1, iy1, inkHalfW * 0.82f, inkCol, inkCol);
		}
	}

	EmitDiscRing(batch, cx, cy, holeR, innerR, 24, colLit, 0.4f);
	if (inkCol.mAlpha > 0 && inkHalfW > 0.0f)
	{
		EmitEllipseRibbon(batch, cx, cy, innerR, innerR, 0.0f, inkHalfW * 0.72f, 0.45f, inkCol, 0.0f);
		EmitEllipseRibbon(batch, cx, cy, holeR, holeR, 0.0f, inkHalfW * 0.72f, 0.45f, inkCol, 0.0f);
	}
}

void GetWarcryFusionPalette(int theFusionId, Sexy::Color& outPrimary, Sexy::Color& outSecondary, bool& outIsFrost) noexcept
{
	outIsFrost = false;
	switch (theFusionId)
	{
	// Cryo (寒冰): TwinFrost(5), FrostSpike(8), FrostThreepeater(13), UltimateGlacialSpike(21)
	case 5:
	case 8:
	case 13:
	case 21:
		outPrimary = Sexy::Color(118, 236, 255, 255);
		outSecondary = Sexy::Color(226, 252, 255, 255);
		outIsFrost = true;
		break;

	// Frostfire (冰焰): FrostFlame(4), MagmaMelon(9), BlueTorch(11), UBlueGatling(14), UFrostfireTri(15), UFrostfireMelon(16)
	case 4:
	case 9:
	case 11:
		outPrimary = Sexy::Color(56, 186, 255, 255);
		outSecondary = Sexy::Color(178, 246, 255, 255);
		outIsFrost = true;
		break;
	case 14:
	case 15:
	case 16:
		outPrimary = Sexy::Color(68, 210, 255, 255);
		outSecondary = Sexy::Color(176, 118, 255, 255);
		outIsFrost = true;
		break;

	// Solar & Blast (炽阳爆裂): SunPea(1), SunShield(3), CherryPea(7), UltimateSolarCannon(17)
	case 1:
	case 3:
	case 17:
		outPrimary = Sexy::Color(255, 216, 82, 255);
		outSecondary = Sexy::Color(255, 114, 62, 255);
		break;
	case 7:
		outPrimary = Sexy::Color(255, 72, 78, 255);
		outSecondary = Sexy::Color(255, 218, 92, 255);
		break;

	// Fortress & Magnet (钢铁磁暴): ArmorPea(2), IronChomper(6), MagnetNut(12), USolarMagnetAegis(18), UIronDevourer(19)
	case 2:
	case 6:
		outPrimary = Sexy::Color(216, 232, 204, 255);
		outSecondary = Sexy::Color(232, 186, 92, 255);
		break;
	case 12:
	case 18:
		outPrimary = Sexy::Color(138, 224, 255, 255);
		outSecondary = Sexy::Color(255, 216, 102, 255);
		break;
	case 19:
		outPrimary = Sexy::Color(216, 184, 255, 255);
		outSecondary = Sexy::Color(255, 216, 112, 255);
		break;

	// Shadow Devour (暗影吞噬): VampireFume(10), UltimateBloodGloom(20)
	case 10:
	case 20:
		outPrimary = Sexy::Color(208, 92, 255, 255);
		outSecondary = Sexy::Color(255, 68, 148, 255);
		break;

	// Tier-3 Grand Apex Sovereigns (30..35)
	case 30: // ApexOmniPea: frostfire-gold celestial
		outPrimary = Sexy::Color(72, 224, 255, 255);
		outSecondary = Sexy::Color(255, 222, 92, 255);
		outIsFrost = true;
		break;
	case 31: // ApexAstralMelon: galactic ice-violet
		outPrimary = Sexy::Color(96, 218, 255, 255);
		outSecondary = Sexy::Color(212, 138, 255, 255);
		outIsFrost = true;
		break;
	case 32: // ApexAbyssalGloom: crimson-violet sovereign
		outPrimary = Sexy::Color(255, 62, 148, 255);
		outSecondary = Sexy::Color(198, 86, 255, 255);
		break;
	case 33: // ApexEternalGlacierSpike: diamond-cobalt glacier
		outPrimary = Sexy::Color(108, 238, 255, 255);
		outSecondary = Sexy::Color(255, 224, 122, 255);
		outIsFrost = true;
		break;
	case 34: // ApexImmortalAegis: radiant solar-cyan fortress
		outPrimary = Sexy::Color(255, 224, 96, 255);
		outSecondary = Sexy::Color(84, 234, 255, 255);
		break;
	case 35: // ApexDevourerSovereign: obsidian-crimson molten gold
		outPrimary = Sexy::Color(255, 76, 54, 255);
		outSecondary = Sexy::Color(255, 206, 86, 255);
		break;

	default:
		outPrimary = Sexy::Color(255, 224, 108, 255);
		outSecondary = Sexy::Color(126, 240, 255, 255);
		break;
	}
}

} // namespace

void DrawRelicIcon(
	Sexy::Graphics* g,
	int theRelicId,
	float theCx,
	float theCy,
	float theRadius,
	float theTimeSec)
{
	if (g == nullptr || theRadius <= 1.0f)
		return;

	const float r = theRadius;
	const float pad = r * 1.65f;
	if (!RectIntersectsClip(g, theCx - pad, theCy - pad, pad * 2.0f, pad * 2.0f))
		return;

	Sexy::GraphicsStateGuard aGuard(*g);
	g->SetColorizeImages(false);
	g->SetLinearBlend(true);

	const float breath = 0.5f + 0.5f * std::sin(theTimeSec * 2.6f + static_cast<float>(theRelicId) * 0.7f);
	const float inkW = std::clamp(r * 0.082f, 0.42f, 1.55f);
	const Sexy::Color inkCol = MakeInkOutline();

	// Relic #8 (LordAscension): reuses DrawHeroCrown with soft golden-violet glow.
	if (theRelicId == 8)
	{
		Sexy::Image* glow = GetActiveGlowTex();
		if (glow != nullptr && RectFullyInsideClip(g, theCx - pad, theCy - pad, pad * 2.0f, pad * 2.0f))
		{
			g->SetDrawMode(Sexy::Graphics::DRAWMODE_ADDITIVE);
			TriBatcher glowBatch(g, glow);
			glowBatch.AddGlowSprite(theCx, theCy, r * (1.38f + 0.14f * breath), r * (1.28f + 0.14f * breath),
				PackTriColor(MakeColor(232, 168, 255, static_cast<int>(64.0f + 34.0f * breath))));
			glowBatch.AddGlowSprite(theCx, theCy - r * 0.10f, r * 0.85f, r * 0.85f,
				PackTriColor(MakeColor(255, 224, 108, static_cast<int>(68.0f + 30.0f * breath))));
			glowBatch.Flush();
			g->SetDrawMode(Sexy::Graphics::DRAWMODE_NORMAL);
		}
		DrawHeroCrown(g, theCx, theCy + r * 0.16f, r * 0.068f, theTimeSec,
			Sexy::Color(255, 224, 98, 255), Sexy::Color(232, 146, 255, 255));
		return;
	}

	Sexy::Image* white = GetActiveWhiteTex();
	Sexy::Image* glow = GetActiveGlowTex();

	if (white != nullptr && RectFullyInsideClip(g, theCx - pad, theCy - pad, pad * 2.0f, pad * 2.0f))
	{
		auto drawHalo = [&](const Sexy::Color& haloCol, float rxScale, float ryScale, int baseA) {
			if (glow == nullptr)
				return;
			g->SetDrawMode(Sexy::Graphics::DRAWMODE_ADDITIVE);
			TriBatcher glowBatch(g, glow);
			glowBatch.AddGlowSprite(theCx, theCy, r * rxScale, r * ryScale,
				PackTriColor(WithAlpha(haloCol, ClampByte(static_cast<int>(static_cast<float>(baseA) + 28.0f * breath)))));
			glowBatch.Flush();
			g->SetDrawMode(Sexy::Graphics::DRAWMODE_NORMAL);
		};

		switch (theRelicId)
		{
		case 1: // CryoChain: shattered ice snowflake
		{
			drawHalo(Sexy::Color(86, 224, 255, 255), 1.42f, 1.42f, 72);
			TriBatcher batch(g, white);
			const float rot = -kHalfPi + theTimeSec * 0.28f;
			// Bold dark ink silhouette behind snowflake arms.
			const Sexy::Color navyInk(14, 42, 74, 240);
			for (int i = 0; i < 6; ++i)
			{
				const float a = rot + static_cast<float>(i) * (kTwoPi / 6.0f);
				const float ex = theCx + std::cos(a) * r * 0.90f;
				const float ey = theCy + std::sin(a) * r * 0.90f;
				EmitSegmentAA(batch, theCx, theCy, ex, ey, inkW * 1.45f, navyInk, navyInk);
			}
			EmitSnowflake(batch, theCx, theCy, r * 0.88f, rot, Sexy::Color(126, 232, 255, 255));
			// Shattered orbiting ice shards emphasizing chain-reaction bursts.
			for (int k = 0; k < 3; ++k)
			{
				const float sa = rot + 0.52f + static_cast<float>(k) * (kTwoPi / 3.0f);
				const float sr = r * (0.78f + 0.08f * std::sin(theTimeSec * 3.0f + static_cast<float>(k)));
				const float sx = theCx + std::cos(sa) * sr;
				const float sy = theCy + std::sin(sa) * sr;
				EmitDiamond(batch, sx, sy, r * 0.14f, r * 0.20f, sa + kHalfPi, navyInk);
				EmitDiamond(batch, sx, sy, r * 0.095f, r * 0.145f, sa + kHalfPi, Sexy::Color(224, 252, 255, 255));
			}
			EmitDiamond(batch, theCx, theCy, r * 0.28f, r * 0.34f, 0.0f, navyInk);
			EmitDiamond(batch, theCx, theCy, r * 0.20f, r * 0.25f, 0.0f, Sexy::Color(238, 254, 255, 255));
			break;
		}
		case 2: // BlueFlameOverload: blazing blue-flame diamond
		{
			drawHalo(Sexy::Color(48, 178, 255, 255), 1.46f, 1.46f, 82);
			TriBatcher batch(g, white);
			const float sway = std::sin(theTimeSec * 4.2f);
			EmitFlameTongue(batch, theCx, theCy - r * 0.04f, r * 0.72f, r * 0.94f, sway,
				Sexy::Color(32, 134, 255, 255), Sexy::Color(118, 232, 255, 255), Sexy::Color(12, 34, 72, 245), inkW);
			// Inner faceted ice-white diamond core.
			EmitDiamond(batch, theCx, theCy + r * 0.10f, r * 0.42f, r * 0.56f, 0.0f, Sexy::Color(12, 42, 86, 245));
			EmitDiamond(batch, theCx, theCy + r * 0.10f, r * 0.32f, r * 0.44f, 0.0f, Sexy::Color(178, 248, 255, 255));
			EmitDiamond(batch, theCx, theCy + r * 0.10f, r * 0.15f, r * 0.23f, 0.0f, Sexy::Color(246, 254, 255, 255));
			break;
		}
		case 3: // PermafrostMark: permafrost rune crystal
		{
			drawHalo(Sexy::Color(102, 232, 255, 255), 1.38f, 1.48f, 70);
			TriBatcher batch(g, white);
			const Sexy::Color navyInk(14, 38, 68, 245);
			const float pw = r * 0.58f;
			const float topY = theCy - r * 0.94f;
			const float shY = theCy - r * 0.44f;
			const float loY = theCy + r * 0.44f;
			const float botY = theCy + r * 0.94f;

			// Hexagonal faceted crystal prism.
			const uint32_t cHi = PackTriColor(Sexy::Color(202, 248, 255, 255));
			const uint32_t cMid = PackTriColor(Sexy::Color(72, 198, 248, 255));
			const uint32_t cDeep = PackTriColor(Sexy::Color(30, 108, 186, 255));
			batch.AddTriFlat(theCx, topY, cHi, theCx, shY, cMid, theCx - pw, shY, cHi);
			batch.AddTriFlat(theCx, topY, cHi, theCx + pw, shY, cMid, theCx, shY, cDeep);
			batch.AddQuadFlat(theCx - pw, shY, cHi, theCx, shY, cMid, theCx, loY, cMid, theCx - pw, loY, cMid);
			batch.AddQuadFlat(theCx, shY, cDeep, theCx + pw, shY, cMid, theCx + pw, loY, cDeep, theCx, loY, cDeep);
			batch.AddTriFlat(theCx - pw, loY, cMid, theCx, loY, cDeep, theCx, botY, cDeep);
			batch.AddTriFlat(theCx, loY, cDeep, theCx + pw, loY, cDeep, theCx, botY, cDeep);

			// Bold PopCap ink outline.
			const float hx[6] = { theCx, theCx + pw, theCx + pw, theCx, theCx - pw, theCx - pw };
			const float hy[6] = { topY, shY, loY, botY, loY, shY };
			for (int i = 0; i < 6; ++i)
			{
				const int j = (i + 1) % 6;
				EmitSegmentAA(batch, hx[i], hy[i], hx[j], hy[j], inkW, navyInk, navyInk);
			}

			// Carved glowing permafrost rune cross inside crystal.
			const Sexy::Color runeCol = Brighten(Sexy::Color(156, 252, 255, 255), 0.35f * breath);
			const float rw = std::max(0.45f, r * 0.068f);
			EmitSegmentAA(batch, theCx, theCy - r * 0.56f, theCx, theCy + r * 0.56f, rw, runeCol, runeCol);
			EmitSegmentAA(batch, theCx - r * 0.30f, theCy - r * 0.22f, theCx, theCy + r * 0.02f, rw, runeCol, runeCol);
			EmitSegmentAA(batch, theCx + r * 0.30f, theCy - r * 0.22f, theCx, theCy + r * 0.02f, rw, runeCol, runeCol);
			EmitSegmentAA(batch, theCx - r * 0.26f, theCy + r * 0.24f, theCx + r * 0.26f, theCy + r * 0.24f, rw * 0.85f, runeCol, runeCol);
			break;
		}
		case 4: // ThornVampirism: spiked crimson-gold shield
		{
			drawHalo(Sexy::Color(255, 92, 108, 255), 1.44f, 1.44f, 68);
			TriBatcher batch(g, white);
			const Sexy::Color darkInk(38, 12, 18, 245);
			const Sexy::Color spikeLight(255, 224, 142, 255);
			const Sexy::Color spikeDark(178, 128, 52, 255);
			// 4 jutting perimeter thorns behind shield rim.
			static constexpr float kSpikeAng[4] = { -2.55f, -0.59f, 2.55f, 0.59f };
			for (int i = 0; i < 4; ++i)
			{
				const float a = kSpikeAng[i];
				const float ca = std::cos(a), sa = std::sin(a);
				const float nx = -sa, ny = ca;
				const float bx = theCx + ca * r * 0.56f;
				const float by = theCy + sa * r * 0.58f;
				const float tx = theCx + ca * r * 1.02f;
				const float ty = theCy + sa * r * 1.00f;
				const float hw = r * 0.16f;
				batch.AddTriFlat(bx + nx * hw, by + ny * hw, PackTriColor(spikeLight),
					tx, ty, PackTriColor(Brighten(spikeLight, 0.35f)),
					bx - nx * hw, by - ny * hw, PackTriColor(spikeDark));
				EmitSegmentAA(batch, bx + nx * hw, by + ny * hw, tx, ty, inkW * 0.72f, darkInk, darkInk);
				EmitSegmentAA(batch, tx, ty, bx - nx * hw, by - ny * hw, inkW * 0.72f, darkInk, darkInk);
			}
			EmitKiteShield(batch, theCx, theCy, r * 0.74f, r * 0.80f,
				Sexy::Color(214, 48, 72, 255), Sexy::Color(152, 26, 48, 255),
				Sexy::Color(255, 210, 92, 255), darkInk, inkW);
			// Gold vampiric cross boss & central blood gem.
			const float cw = std::max(0.45f, r * 0.085f);
			EmitSegmentAA(batch, theCx, theCy - r * 0.48f, theCx, theCy + r * 0.52f, cw,
				Sexy::Color(255, 218, 98, 255), Sexy::Color(226, 158, 46, 255));
			EmitSegmentAA(batch, theCx - r * 0.40f, theCy - r * 0.08f, theCx + r * 0.40f, theCy - r * 0.08f, cw,
				Sexy::Color(255, 218, 98, 255), Sexy::Color(226, 158, 46, 255));
			EmitDiamond(batch, theCx, theCy - r * 0.08f, r * 0.18f, r * 0.22f, 0.0f, Sexy::Color(255, 118, 148, 255));
			break;
		}
		case 5: // MagnetPulseGrid: horseshoe magnet pulse coil
		{
			drawHalo(Sexy::Color(92, 224, 255, 255), 1.44f, 1.40f, 70);
			TriBatcher batch(g, white);
			const Sexy::Color darkInk(20, 22, 36, 245);
			constexpr int kSegs = 14;
			const float uOuter = r * 0.72f;
			const float uInner = r * 0.36f;
			const float uCy = theCy - r * 0.08f;

			// Bottom U-arch of crimson horseshoe magnet.
			for (int i = 0; i < kSegs; ++i)
			{
				const float a0 = kPi * static_cast<float>(i) / static_cast<float>(kSegs);
				const float a1 = kPi * static_cast<float>(i + 1) / static_cast<float>(kSegs);
				const float ox0 = theCx + std::cos(a0) * uOuter, oy0 = uCy + std::sin(a0) * uOuter;
				const float ox1 = theCx + std::cos(a1) * uOuter, oy1 = uCy + std::sin(a1) * uOuter;
				const float ix0 = theCx + std::cos(a0) * uInner, iy0 = uCy + std::sin(a0) * uInner;
				const float ix1 = theCx + std::cos(a1) * uInner, iy1 = uCy + std::sin(a1) * uInner;
				const float shade = 0.5f + 0.5f * std::cos(a0 + 0.6f);
				const Sexy::Color cU = LerpColor(Sexy::Color(178, 36, 52, 255), Sexy::Color(246, 86, 86, 255), shade);
				batch.AddQuadFlat(ix0, iy0, PackTriColor(cU), ox0, oy0, PackTriColor(cU),
					ox1, oy1, PackTriColor(cU), ix1, iy1, PackTriColor(cU));
				EmitSegmentAA(batch, ox0, oy0, ox1, oy1, inkW * 0.85f, darkInk, darkInk);
				EmitSegmentAA(batch, ix0, iy0, ix1, iy1, inkW * 0.75f, darkInk, darkInk);
			}
			// Left & right straight arms + steel pole tips.
			const float armTop = uCy - r * 0.34f;
			const float tipTop = uCy - r * 0.66f;
			for (int s = -1; s <= 1; s += 2)
			{
				const float x0 = theCx + static_cast<float>(s) * uInner;
				const float x1 = theCx + static_cast<float>(s) * uOuter;
				const float loX = std::min(x0, x1);
				const float hiX = std::max(x0, x1);
				batch.AddQuadFlat(loX, armTop, PackTriColor(Sexy::Color(242, 78, 78, 255)),
					hiX, armTop, PackTriColor(Sexy::Color(206, 48, 62, 255)),
					hiX, uCy, PackTriColor(Sexy::Color(206, 48, 62, 255)),
					loX, uCy, PackTriColor(Sexy::Color(242, 78, 78, 255)));
				batch.AddQuadFlat(loX, tipTop, PackTriColor(Sexy::Color(242, 248, 255, 255)),
					hiX, tipTop, PackTriColor(Sexy::Color(172, 194, 218, 255)),
					hiX, armTop, PackTriColor(Sexy::Color(172, 194, 218, 255)),
					loX, armTop, PackTriColor(Sexy::Color(242, 248, 255, 255)));
				EmitSegmentAA(batch, loX, tipTop, hiX, tipTop, inkW * 0.85f, darkInk, darkInk);
				EmitSegmentAA(batch, loX, tipTop, loX, uCy, inkW * 0.85f, darkInk, darkInk);
				EmitSegmentAA(batch, hiX, tipTop, hiX, uCy, inkW * 0.85f, darkInk, darkInk);
				EmitSegmentAA(batch, loX, armTop, hiX, armTop, inkW * 0.65f, darkInk, darkInk);
			}
			// Electric cyan magnetic pulse arcs crackling between poles.
			const float pw = std::max(0.42f, r * 0.068f);
			const Sexy::Color arcCol = Brighten(Sexy::Color(92, 240, 255, 255), 0.3f * breath);
			const float wave = std::sin(theTimeSec * 8.0f) * r * 0.07f;
			EmitSegmentAA(batch, theCx - r * 0.32f, uCy - r * 0.50f, theCx, uCy - r * 0.58f + wave, pw, arcCol, arcCol);
			EmitSegmentAA(batch, theCx, uCy - r * 0.58f + wave, theCx + r * 0.32f, uCy - r * 0.50f, pw, arcCol, arcCol);
			EmitSegmentAA(batch, theCx - r * 0.24f, uCy - r * 0.26f, theCx, uCy - r * 0.32f - wave, pw * 0.8f, arcCol, arcCol);
			EmitSegmentAA(batch, theCx, uCy - r * 0.32f - wave, theCx + r * 0.24f, uCy - r * 0.26f, pw * 0.8f, arcCol, arcCol);
			break;
		}
		case 6: // UnbreakableWill: radiant golden dome
		{
			drawHalo(Sexy::Color(255, 214, 92, 255), 1.48f, 1.38f, 80);
			TriBatcher batch(g, white);
			const Sexy::Color bronzeInk(64, 42, 10, 245);
			const float baseY = theCy + r * 0.44f;
			const float domeR = r * 0.78f;
			constexpr int kSegs = 16;

			// Radiant aura rays fanning upward behind the golden dome.
			const Sexy::Color rayCol = ScaleAlpha(Sexy::Color(255, 240, 152, 255), 0.65f + 0.30f * breath);
			for (int i = 0; i < 5; ++i)
			{
				const float a = -kPi + 0.28f + static_cast<float>(i) * ((kPi - 0.56f) / 4.0f);
				EmitSegmentAA(batch,
					theCx + std::cos(a) * (domeR * 0.92f), baseY + std::sin(a) * (domeR * 0.92f),
					theCx + std::cos(a) * (r * 1.06f), baseY + std::sin(a) * (r * 1.06f),
					std::max(0.45f, r * 0.06f), rayCol, ScaleAlpha(rayCol, 0.25f));
			}

			// Upper golden hemisphere dome.
			for (int i = 0; i < kSegs; ++i)
			{
				const float a0 = kPi + kPi * static_cast<float>(i) / static_cast<float>(kSegs);
				const float a1 = kPi + kPi * static_cast<float>(i + 1) / static_cast<float>(kSegs);
				const float x0 = theCx + std::cos(a0) * domeR, y0 = baseY + std::sin(a0) * domeR;
				const float x1 = theCx + std::cos(a1) * domeR, y1 = baseY + std::sin(a1) * domeR;
				const Sexy::Color cRim = LerpColor(Sexy::Color(255, 236, 138, 255), Sexy::Color(218, 148, 32, 255),
					static_cast<float>(i) / static_cast<float>(kSegs));
				batch.AddTriFlat(theCx, baseY - domeR * 0.26f, PackTriColor(Sexy::Color(255, 252, 212, 255)),
					x0, y0, PackTriColor(cRim), x1, y1, PackTriColor(cRim));
				EmitSegmentAA(batch, x0, y0, x1, y1, inkW, bronzeInk, bronzeInk);
			}
			// Heavy armored base plinth.
			batch.AddQuadFlat(
				theCx - domeR * 1.06f, baseY, PackTriColor(Sexy::Color(255, 226, 114, 255)),
				theCx + domeR * 1.06f, baseY, PackTriColor(Sexy::Color(212, 148, 36, 255)),
				theCx + domeR * 0.98f, baseY + r * 0.24f, PackTriColor(Sexy::Color(168, 108, 22, 255)),
				theCx - domeR * 0.98f, baseY + r * 0.24f, PackTriColor(Sexy::Color(218, 158, 42, 255)));
			EmitSegmentAA(batch, theCx - domeR * 1.06f, baseY, theCx + domeR * 1.06f, baseY, inkW * 0.9f, bronzeInk, bronzeInk);
			EmitSegmentAA(batch, theCx - domeR * 0.98f, baseY + r * 0.24f, theCx + domeR * 0.98f, baseY + r * 0.24f, inkW * 0.9f, bronzeInk, bronzeInk);
			// Central star boss glint.
			EmitTwinkleStar4(batch, theCx, baseY - domeR * 0.42f, r * 0.28f, r * 0.09f, 0.0f, Sexy::Color(255, 254, 232, 255));
			break;
		}
		case 7: // SolarDynamo: spinning solar dynamo gear
		{
			drawHalo(Sexy::Color(255, 198, 56, 255), 1.46f, 1.46f, 82);
			TriBatcher batch(g, white);
			const Sexy::Color warmInk(82, 42, 8, 242);
			const float rot = theTimeSec * 0.9f;
			EmitGearCog(batch, theCx, theCy, r * 0.94f, r * 0.66f, r * 0.36f, 8, rot,
				Sexy::Color(255, 218, 72, 255), Sexy::Color(214, 128, 20, 255), warmInk, inkW);
			EmitDiscFan(batch, theCx, theCy, r * 0.36f, r * 0.36f, 16,
				Sexy::Color(255, 252, 214, 255), Sexy::Color(255, 166, 36, 255), 0.35f);
			EmitTwinkleStar4(batch, theCx, theCy, r * 0.26f, r * 0.08f, -rot * 1.5f, Sexy::Color(255, 254, 236, 255));
			break;
		}
		case 9: // EvolutionSubsidy: twin-star evolution arrow
		{
			drawHalo(Sexy::Color(156, 242, 168, 255), 1.42f, 1.42f, 70);
			TriBatcher batch(g, white);
			const Sexy::Color forestInk(20, 48, 30, 245);
			// Crisp upward beveled chevron arrow.
			const float ax0 = theCx, ay0 = theCy - r * 0.88f;
			const float axL = theCx - r * 0.72f, ayL = theCy - r * 0.02f;
			const float axR = theCx + r * 0.72f, ayR = theCy - r * 0.02f;
			const float nxL = theCx - r * 0.30f, nxR = theCx + r * 0.30f;
			const float botY = theCy + r * 0.84f;

			// Dark outer silhouette stroke.
			const float apx[7] = { ax0, axR, nxR, nxR, nxL, nxL, axL };
			const float apy[7] = { ay0, ayR, ayR, botY, botY, ayL, ayL };
			const uint32_t cTip = PackTriColor(Sexy::Color(255, 246, 152, 255));
			const uint32_t cMid = PackTriColor(Sexy::Color(126, 238, 134, 255));
			const uint32_t cBot = PackTriColor(Sexy::Color(56, 186, 118, 255));
			batch.AddTriFlat(ax0, ay0, cTip, axR, ayR, cMid, axL, ayL, cTip);
			batch.AddQuadFlat(nxL, ayL, cMid, nxR, ayR, cMid, nxR, botY, cBot, nxL, botY, cBot);
			for (int i = 0; i < 7; ++i)
			{
				const int j = (i + 1) % 7;
				EmitSegmentAA(batch, apx[i], apy[i], apx[j], apy[j], inkW, forestInk, forestInk);
			}
			// Twin golden evolution stars flanking the arrow.
			const float sPulse = 0.88f + 0.14f * breath;
			EmitTwinkleStar4(batch, theCx - r * 0.56f, theCy + r * 0.42f, r * 0.30f * sPulse, r * 0.10f,
				theTimeSec * 0.8f, Sexy::Color(255, 236, 118, 255));
			EmitTwinkleStar4(batch, theCx + r * 0.58f, theCy - r * 0.48f, r * 0.34f * sPulse, r * 0.11f,
				-theTimeSec * 0.8f, Sexy::Color(238, 178, 255, 255));
			break;
		}
		case 10: // BloodMoonPact: crimson blood-moon crescent
		{
			drawHalo(Sexy::Color(255, 48, 86, 255), 1.48f, 1.48f, 84);
			TriBatcher batch(g, white);
			const Sexy::Color bloodInk(42, 8, 20, 245);
			EmitCrescent(batch, theCx + r * 0.06f, theCy, r * 0.88f, -0.32f,
				Sexy::Color(255, 112, 134, 255), Sexy::Color(178, 18, 48, 255), bloodInk, inkW);
			// Small crimson-gold blood star hovering inside the crescent arc.
			EmitTwinkleStar4(batch, theCx + r * 0.38f, theCy - r * 0.14f,
				r * (0.28f + 0.06f * breath), r * 0.09f, theTimeSec * 0.9f, Sexy::Color(255, 214, 108, 255));
			break;
		}
		case 11: // EliteHunterBounty: horned skull bounty crest
		{
			drawHalo(Sexy::Color(255, 84, 118, 255), 1.44f, 1.44f, 70);
			TriBatcher batch(g, white);
			const Sexy::Color darkInk(34, 10, 22, 245);
			// Crimson bounty crest backing ring.
			EmitDiscRing(batch, theCx, theCy, r * 0.72f, r * 0.90f, 20, Sexy::Color(218, 52, 84, 238), 0.4f);
			EmitEllipseRibbon(batch, theCx, theCy, r * 0.90f, r * 0.90f, 0.0f, inkW * 0.78f, 0.45f, darkInk, 0.0f);

			// Curved twin horns flaring left and right.
			for (int s = -1; s <= 1; s += 2)
			{
				const float dir = static_cast<float>(s);
				const float hx0 = theCx + dir * r * 0.32f, hy0 = theCy - r * 0.36f;
				const float hx1 = theCx + dir * r * 0.74f, hy1 = theCy - r * 0.56f;
				const float hx2 = theCx + dir * r * 0.62f, hy2 = theCy - r * 0.90f;
				const float hx3 = theCx + dir * r * 0.22f, hy3 = theCy - r * 0.12f;
				batch.AddTriFlat(hx0, hy0, PackTriColor(Sexy::Color(255, 226, 152, 255)),
					hx1, hy1, PackTriColor(Sexy::Color(232, 184, 96, 255)),
					hx2, hy2, PackTriColor(Sexy::Color(255, 248, 212, 255)));
				batch.AddTriFlat(hx0, hy0, PackTriColor(Sexy::Color(226, 178, 92, 255)),
					hx3, hy3, PackTriColor(Sexy::Color(186, 134, 58, 255)),
					hx1, hy1, PackTriColor(Sexy::Color(232, 184, 96, 255)));
				EmitSegmentAA(batch, hx0, hy0, hx2, hy2, inkW * 0.78f, darkInk, darkInk);
				EmitSegmentAA(batch, hx3, hy3, hx1, hy1, inkW * 0.78f, darkInk, darkInk);
				EmitSegmentAA(batch, hx1, hy1, hx2, hy2, inkW * 0.78f, darkInk, darkInk);
			}
			// Stylized ivory cranium + jaw.
			EmitDiscFan(batch, theCx, theCy - r * 0.10f, r * 0.48f, r * 0.44f, 16,
				Sexy::Color(255, 250, 236, 255), Sexy::Color(224, 206, 186, 255), 0.35f);
			batch.AddQuadFlat(
				theCx - r * 0.30f, theCy + r * 0.16f, PackTriColor(Sexy::Color(246, 236, 214, 255)),
				theCx + r * 0.30f, theCy + r * 0.16f, PackTriColor(Sexy::Color(218, 198, 176, 255)),
				theCx + r * 0.24f, theCy + r * 0.54f, PackTriColor(Sexy::Color(202, 180, 158, 255)),
				theCx - r * 0.24f, theCy + r * 0.54f, PackTriColor(Sexy::Color(226, 208, 188, 255)));
			EmitEllipseRibbon(batch, theCx, theCy - r * 0.10f, r * 0.48f, r * 0.44f, 0.0f, inkW * 0.78f, 0.35f, darkInk, 0.0f);
			EmitSegmentAA(batch, theCx - r * 0.24f, theCy + r * 0.54f, theCx + r * 0.24f, theCy + r * 0.54f, inkW * 0.8f, darkInk, darkInk);

			// Hollow crimson-lit eye sockets & nose wedge.
			EmitDiscFan(batch, theCx - r * 0.18f, theCy - r * 0.04f, r * 0.13f, r * 0.14f, 10,
				Sexy::Color(255, 76, 104, 255), Sexy::Color(48, 12, 22, 255), 0.2f);
			EmitDiscFan(batch, theCx + r * 0.18f, theCy - r * 0.04f, r * 0.13f, r * 0.14f, 10,
				Sexy::Color(255, 76, 104, 255), Sexy::Color(48, 12, 22, 255), 0.2f);
			EmitDiamond(batch, theCx, theCy + r * 0.16f, r * 0.07f, r * 0.10f, 0.0f, darkInk);
			break;
		}
		case 12: // GlassCannonSurge: crackling overdrive bolt
		{
			drawHalo(Sexy::Color(255, 92, 132, 255), 1.48f, 1.48f, 84);
			TriBatcher batch(g, white);
			const Sexy::Color boltInk(48, 10, 26, 245);
			// Dark PopCap rim hugging bolt silhouette.
			const float bx[6] = {
				theCx + 0.28f * r, theCx + 0.08f * r, theCx + 0.56f * r,
				theCx - 0.30f * r, theCx - 0.04f * r, theCx - 0.54f * r
			};
			const float by[6] = {
				theCy - 0.94f * r, theCy - 0.10f * r, theCy - 0.10f * r,
				theCy + 0.94f * r, theCy + 0.06f * r, theCy + 0.06f * r
			};
			for (int i = 0; i < 6; ++i)
			{
				const int j = (i + 1) % 6;
				EmitSegmentAA(batch, bx[i], by[i], bx[j], by[j], inkW * 1.15f, boltInk, boltInk);
			}
			EmitBoltPolygon(batch, theCx, theCy, r,
				Sexy::Color(255, 244, 146, 255),
				Sexy::Color(255, 118, 68, 255),
				Sexy::Color(224, 38, 92, 255));
			EmitBoltPolygon(batch, theCx, theCy, r * 0.54f,
				Sexy::Color(255, 254, 232, 255),
				Sexy::Color(255, 236, 152, 255),
				Sexy::Color(255, 178, 112, 255));
			// Crackling electric side zaps pulsing deterministically.
			const float zap = std::sin(theTimeSec * 12.0f) * r * 0.06f;
			const Sexy::Color arcCol(255, 224, 126, 245);
			const float aw = std::max(0.42f, r * 0.055f);
			EmitSegmentAA(batch, theCx - r * 0.58f, theCy - r * 0.28f, theCx - r * 0.88f, theCy - r * 0.42f + zap, aw, arcCol, arcCol);
			EmitSegmentAA(batch, theCx + r * 0.56f, theCy + r * 0.22f, theCx + r * 0.90f, theCy + r * 0.34f - zap, aw, arcCol, arcCol);
			EmitSegmentAA(batch, theCx + r * 0.44f, theCy - r * 0.44f, theCx + r * 0.78f, theCy - r * 0.58f + zap, aw * 0.85f, arcCol, arcCol);
			break;
		}
		default:
			DrawStarGem(g, theCx, theCy, r * 0.78f,
				Sexy::Color(255, 224, 112, 255), inkCol, true, breath);
			break;
		}
		return;
	}

	// Pure-Graphics clip-safe fallback.
	g->SetDrawMode(Sexy::Graphics::DRAWMODE_NORMAL);
	Sexy::Color fallbackCol(255, 224, 112, 255);
	if (theRelicId >= 1 && theRelicId <= 3)
		fallbackCol = Sexy::Color(92, 224, 255, 255);
	else if (theRelicId >= 4 && theRelicId <= 6)
		fallbackCol = Sexy::Color(255, 206, 86, 255);
	else if (theRelicId >= 7 && theRelicId <= 9)
		fallbackCol = Sexy::Color(226, 152, 255, 255);
	else if (theRelicId >= 10 && theRelicId <= 12)
		fallbackCol = Sexy::Color(255, 86, 128, 255);
	DrawStarGem(g, theCx, theCy, r * 0.74f, fallbackCol, inkCol, true, breath * 0.5f);
}

void DrawSynergyIcon(
	Sexy::Graphics* g,
	int theBondId,
	float theCx,
	float theCy,
	float theRadius,
	float theTimeSec)
{
	if (g == nullptr || theRadius <= 1.0f)
		return;

	const float r = theRadius;
	const float pad = r * 1.60f;
	if (!RectIntersectsClip(g, theCx - pad, theCy - pad, pad * 2.0f, pad * 2.0f))
		return;

	Sexy::GraphicsStateGuard aGuard(*g);
	g->SetColorizeImages(false);
	g->SetLinearBlend(true);

	const float breath = 0.5f + 0.5f * std::sin(theTimeSec * 2.5f + static_cast<float>(theBondId) * 0.9f);
	const float inkW = std::clamp(r * 0.088f, 0.42f, 1.45f);
	const Sexy::Color inkCol = MakeInkOutline();

	Sexy::Image* white = GetActiveWhiteTex();
	Sexy::Image* glow = GetActiveGlowTex();

	if (white != nullptr && RectFullyInsideClip(g, theCx - pad, theCy - pad, pad * 2.0f, pad * 2.0f))
	{
		switch (theBondId)
		{
		case 0: // Frostfire: ice crystal left + blazing flame right
		{
			if (glow != nullptr)
			{
				g->SetDrawMode(Sexy::Graphics::DRAWMODE_ADDITIVE);
				TriBatcher glowBatch(g, glow);
				glowBatch.AddGlowSprite(theCx - r * 0.25f, theCy, r * 1.05f, r * 1.05f,
					PackTriColor(MakeColor(82, 224, 255, static_cast<int>(56.0f + 24.0f * breath))));
				glowBatch.AddGlowSprite(theCx + r * 0.25f, theCy, r * 1.05f, r * 1.05f,
					PackTriColor(MakeColor(255, 134, 48, static_cast<int>(56.0f + 24.0f * breath))));
				glowBatch.Flush();
				g->SetDrawMode(Sexy::Graphics::DRAWMODE_NORMAL);
			}
			TriBatcher batch(g, white);
			// Right half: flickering orange-gold flame.
			EmitFlameTongue(batch, theCx + r * 0.30f, theCy, r * 0.52f, r * 0.86f,
				std::sin(theTimeSec * 4.0f), Sexy::Color(255, 114, 38, 255),
				Sexy::Color(255, 226, 108, 255), Sexy::Color(68, 24, 12, 242), inkW);
			// Left half: crystalline ice shard.
			EmitDiamond(batch, theCx - r * 0.30f, theCy, r * 0.44f, r * 0.86f, -0.14f, Sexy::Color(14, 46, 78, 245));
			EmitDiamond(batch, theCx - r * 0.30f, theCy, r * 0.34f, r * 0.72f, -0.14f, Sexy::Color(112, 232, 255, 255));
			EmitDiamond(batch, theCx - r * 0.30f, theCy, r * 0.16f, r * 0.42f, -0.14f, Sexy::Color(238, 254, 255, 255));
			break;
		}
		case 1: // SolarAegis: golden sun rays behind faceted shield
		{
			if (glow != nullptr)
			{
				g->SetDrawMode(Sexy::Graphics::DRAWMODE_ADDITIVE);
				TriBatcher glowBatch(g, glow);
				glowBatch.AddGlowSprite(theCx, theCy - r * 0.10f, r * 1.38f, r * 1.38f,
					PackTriColor(MakeColor(255, 212, 78, static_cast<int>(64.0f + 26.0f * breath))));
				glowBatch.Flush();
				g->SetDrawMode(Sexy::Graphics::DRAWMODE_NORMAL);
			}
			TriBatcher batch(g, white);
			const Sexy::Color sunInk(92, 54, 8, 240);
			const float rot = theTimeSec * 0.45f;
			for (int i = 0; i < 6; ++i)
			{
				const float a = rot + static_cast<float>(i) * (kTwoPi / 6.0f);
				EmitSegmentAA(batch,
					theCx + std::cos(a) * r * 0.44f, theCy - r * 0.10f + std::sin(a) * r * 0.44f,
					theCx + std::cos(a) * r * 0.98f, theCy - r * 0.10f + std::sin(a) * r * 0.98f,
					std::max(0.45f, r * 0.085f), Sexy::Color(255, 224, 92, 255), Sexy::Color(255, 166, 36, 255));
			}
			EmitKiteShield(batch, theCx, theCy + r * 0.08f, r * 0.62f, r * 0.74f,
				Sexy::Color(255, 238, 146, 255), Sexy::Color(232, 168, 42, 255),
				Sexy::Color(255, 252, 216, 255), sunInk, inkW);
			EmitDiamond(batch, theCx, theCy + r * 0.04f, r * 0.18f, r * 0.24f, 0.0f, Sexy::Color(255, 254, 232, 255));
			break;
		}
		case 2: // ShadowDevour: violet crescent cradling twin sharp fangs
		{
			if (glow != nullptr)
			{
				g->SetDrawMode(Sexy::Graphics::DRAWMODE_ADDITIVE);
				TriBatcher glowBatch(g, glow);
				glowBatch.AddGlowSprite(theCx, theCy, r * 1.38f, r * 1.38f,
					PackTriColor(MakeColor(186, 98, 255, static_cast<int>(64.0f + 26.0f * breath))));
				glowBatch.Flush();
				g->SetDrawMode(Sexy::Graphics::DRAWMODE_NORMAL);
			}
			TriBatcher batch(g, white);
			const Sexy::Color plumInk(30, 10, 46, 245);
			EmitCrescent(batch, theCx - r * 0.02f, theCy, r * 0.88f, -0.45f,
				Sexy::Color(218, 142, 255, 255), Sexy::Color(118, 48, 214, 255), plumInk, inkW);
			// Twin ivory-violet fangs curving downward inside the crescent.
			for (int k = 0; k < 2; ++k)
			{
				const float fx = theCx + (k == 0 ? 0.08f : 0.44f) * r;
				const float fy = theCy - (k == 0 ? 0.26f : 0.08f) * r;
				const float tipX = fx - r * 0.10f;
				const float tipY = fy + r * (k == 0 ? 0.56f : 0.46f);
				const float fw = r * 0.14f;
				batch.AddTriFlat(fx - fw, fy, PackTriColor(Sexy::Color(255, 246, 255, 255)),
					fx + fw, fy, PackTriColor(Sexy::Color(218, 178, 255, 255)),
					tipX, tipY, PackTriColor(Sexy::Color(255, 118, 188, 255)));
				EmitSegmentAA(batch, fx - fw, fy, tipX, tipY, inkW * 0.72f, plumInk, plumInk);
				EmitSegmentAA(batch, fx + fw, fy, tipX, tipY, inkW * 0.72f, plumInk, plumInk);
			}
			break;
		}
		case 3: // Artillery: angled cannon shell + burst blast rays
		{
			if (glow != nullptr)
			{
				g->SetDrawMode(Sexy::Graphics::DRAWMODE_ADDITIVE);
				TriBatcher glowBatch(g, glow);
				glowBatch.AddGlowSprite(theCx + r * 0.12f, theCy - r * 0.08f, r * 1.38f, r * 1.38f,
					PackTriColor(MakeColor(255, 128, 48, static_cast<int>(64.0f + 26.0f * breath))));
				glowBatch.Flush();
				g->SetDrawMode(Sexy::Graphics::DRAWMODE_NORMAL);
			}
			TriBatcher batch(g, white);
			const Sexy::Color darkInk(52, 20, 12, 245);
			const float a = -0.68f;
			const float ca = std::cos(a), sa = std::sin(a);
			auto rot = [theCx, theCy, ca, sa](float lx, float ly, float& ox, float& oy) noexcept {
				ox = theCx + lx * ca - ly * sa;
				oy = theCy + lx * sa + ly * ca;
			};
			// Burst tail spark flare behind mortar shell.
			float bx, by;
			rot(-r * 0.62f, 0.0f, bx, by);
			EmitTwinkleStar4(batch, bx, by, r * (0.46f + 0.08f * breath), r * 0.16f, a, Sexy::Color(255, 224, 96, 255));

			// Brass-orange mortar shell body + rounded warhead tip.
			float p0x, p0y, p1x, p1y, p2x, p2y, p3x, p3y, tipX, tipY;
			rot(-r * 0.42f, -r * 0.28f, p0x, p0y);
			rot(r * 0.28f, -r * 0.28f, p1x, p1y);
			rot(r * 0.28f, r * 0.28f, p2x, p2y);
			rot(-r * 0.42f, r * 0.28f, p3x, p3y);
			rot(r * 0.84f, 0.0f, tipX, tipY);

			batch.AddQuadFlat(p0x, p0y, PackTriColor(Sexy::Color(255, 198, 92, 255)),
				p1x, p1y, PackTriColor(Sexy::Color(255, 138, 48, 255)),
				p2x, p2y, PackTriColor(Sexy::Color(186, 68, 28, 255)),
				p3x, p3y, PackTriColor(Sexy::Color(218, 102, 36, 255)));
			batch.AddTriFlat(p1x, p1y, PackTriColor(Sexy::Color(255, 224, 118, 255)),
				tipX, tipY, PackTriColor(Sexy::Color(255, 86, 62, 255)),
				p2x, p2y, PackTriColor(Sexy::Color(212, 68, 42, 255)));

			EmitSegmentAA(batch, p0x, p0y, p1x, p1y, inkW * 0.85f, darkInk, darkInk);
			EmitSegmentAA(batch, p1x, p1y, tipX, tipY, inkW * 0.85f, darkInk, darkInk);
			EmitSegmentAA(batch, tipX, tipY, p2x, p2y, inkW * 0.85f, darkInk, darkInk);
			EmitSegmentAA(batch, p2x, p2y, p3x, p3y, inkW * 0.85f, darkInk, darkInk);
			EmitSegmentAA(batch, p3x, p3y, p0x, p0y, inkW * 0.85f, darkInk, darkInk);
			break;
		}
		default:
			DrawStarGem(g, theCx, theCy, r * 0.72f, Sexy::Color(255, 224, 112, 255), inkCol, true, breath);
			break;
		}
		return;
	}

	g->SetDrawMode(Sexy::Graphics::DRAWMODE_NORMAL);
	Sexy::Color fallbackCol(255, 224, 112, 255);
	if (theBondId == 0) fallbackCol = Sexy::Color(76, 232, 255, 255);
	else if (theBondId == 1) fallbackCol = Sexy::Color(255, 216, 92, 255);
	else if (theBondId == 2) fallbackCol = Sexy::Color(184, 120, 255, 255);
	else if (theBondId == 3) fallbackCol = Sexy::Color(255, 140, 66, 255);
	DrawStarGem(g, theCx, theCy, r * 0.72f, fallbackCol, inkCol, true, breath * 0.5f);
}

void VfxManager::SpawnWarcryVfx(float theX, float theY, int theFusionId, bool theIsTier2)
{
	Sexy::Color aPrimary;
	Sexy::Color aSecondary;
	bool aIsFrost = false;
	GetWarcryFusionPalette(theFusionId, aPrimary, aSecondary, aIsFrost);

	const float aSeedPhase = std::fmod(
		std::abs(theX * 0.031f + theY * 0.047f + static_cast<float>(theFusionId) * 0.73f),
		kTwoPi);
	const float aFootY = theY + 12.0f;

	if (!theIsTier2)
	{
		// Tier-1 Entry Warcry: elemental shockwave ring + 8 golden-angle deterministic shards.
		PushRing({ theX, aFootY, 14.0f, 88.0f, 0.52f, 0, 45, aPrimary, false });

		constexpr int kShards = 8;
		for (int i = 0; i < kShards; ++i)
		{
			const float aAng = static_cast<float>(i) * kGoldenAngle + aSeedPhase;
			const float aSpd = 2.4f + 0.55f * static_cast<float>(i & 1) + 0.25f * std::sin(static_cast<float>(i) * 1.9f);
			const bool aEven = ((i & 1) == 0);
			uint8_t aShape = 4; // velocity streak
			if (aIsFrost && aEven)
				aShape = 3; // crystalline snowflake
			else if (aEven)
				aShape = 0; // elemental diamond

			SparkParticle p{};
			p.mX = theX + std::cos(aAng) * 8.0f;
			p.mY = theY + std::sin(aAng) * 5.0f;
			p.mVx = std::cos(aAng) * aSpd;
			p.mVy = std::sin(aAng) * aSpd * 0.62f - 0.35f;
			p.mSize = aEven ? 5.6f : 4.6f;
			p.mAngle = aAng;
			p.mSpin = aEven ? 0.08f : -0.07f;
			p.mAge = 0;
			p.mDuration = 28 + (i & 1) * 6;
			p.mColor = aEven ? Brighten(aPrimary, 0.20f) : Brighten(aSecondary, 0.14f);
			p.mShape = aShape;
			PushParticle(p);
		}
		return;
	}

	// Tier-2 Ultimate Warcry: edge vignette ScreenWash + dual concentric gold-violet/elemental rings + LightPillar + 16 radial shards.
	const Sexy::Color aGoldViolet = LerpColor(aSecondary, Sexy::Color(255, 224, 118, 255), 0.45f);
	const Sexy::Color aWashCol = WithAlpha(LerpColor(aPrimary, Sexy::Color(168, 96, 255, 255), 0.35f), 58);
	PushWash({ 0, 36, aWashCol, 1 });
	PushPillar({ theX, aFootY + 2.0f, 48.0f, 200.0f, 0, 48, Brighten(aPrimary, 0.26f) });
	PushRing({ theX, aFootY, 18.0f, 170.0f, 0.50f, 0, 60, aPrimary, true });
	PushRing({ theX, aFootY, 24.0f, 260.0f, 0.38f, 0, 72, aGoldViolet, false });

	constexpr int kShards = 16;
	for (int i = 0; i < kShards; ++i)
	{
		const float aAng = static_cast<float>(i) * kGoldenAngle + aSeedPhase + 0.19f;
		const bool aFast = ((i & 1) != 0);
		const float aSpd = aFast ? 4.0f : 2.2f;
		uint8_t aShape = 4;
		if (aIsFrost && (i % 4 == 0))
			aShape = 3;
		else if (i % 3 == 0)
			aShape = 1; // radiant 4-point star
		else if (!aFast)
			aShape = 0; // faceted diamond

		SparkParticle p{};
		p.mX = theX + std::cos(aAng) * 10.0f;
		p.mY = theY + std::sin(aAng) * 6.0f;
		p.mVx = std::cos(aAng) * aSpd;
		p.mVy = std::sin(aAng) * aSpd * 0.56f - (aFast ? 0.55f : 0.25f);
		p.mSize = aFast ? 6.6f : 5.4f;
		p.mAngle = aAng;
		p.mSpin = aFast ? 0.10f : -0.08f;
		p.mAge = 0;
		p.mDuration = 42;
		p.mColor = (i % 3 == 0) ? Sexy::Color(255, 242, 168, 255) : (aFast ? Brighten(aPrimary, 0.22f) : Brighten(aGoldViolet, 0.16f));
		p.mShape = aShape;
		PushParticle(p);
	}
}

void DrawPhantomAfterimages(
	Sexy::Graphics* g,
	float theX,
	float theY,
	float thePhase01,
	float theTimeSec)
{
	if (g == nullptr || thePhase01 <= 0.0f)
		return;

	const float aPhase = Clamp01(thePhase01);
	if (!RectIntersectsClip(g, theX - 36.0f, theY - 90.0f, 118.0f, 118.0f))
		return;

	Sexy::GraphicsStateGuard aGuard(*g);
	g->SetColorizeImages(false);
	g->SetLinearBlend(true);

	Sexy::Image* white = GetActiveWhiteTex();
	Sexy::Image* glow = GetActiveGlowTex();
	static constexpr float kTrailAlpha[3] = { 95.0f, 58.0f, 30.0f };

	if (white != nullptr)
	{
		for (int k = 1; k <= 3; ++k)
		{
			const float fk = static_cast<float>(k);
			const float ax = theX + fk * 14.0f;
			const float ay = theY + std::sin(theTimeSec * 7.5f + fk * 1.1f) * 3.0f;
			const float alpha01 = aPhase * (kTrailAlpha[k - 1] / 255.0f);
			const float silScale = 1.0f - (fk - 1.0f) * 0.08f;

			if (glow != nullptr)
			{
				g->SetDrawMode(Sexy::Graphics::DRAWMODE_ADDITIVE);
				TriBatcher glowBatch(g, glow);
				glowBatch.AddGlowSprite(ax, ay - 30.0f * silScale, 20.0f * silScale, 32.0f * silScale,
					PackTriColor(WithAlpha(Sexy::Color(156, 78, 255, 255), ClampByte(RoundToInt(alpha01 * 215.0f)))));
				glowBatch.Flush();
			}

			g->SetDrawMode(Sexy::Graphics::DRAWMODE_NORMAL);
			TriBatcher batch(g, white);

			const Sexy::Color bodyViolet = WithAlpha(Sexy::Color(156, 78, 255, 255), ClampByte(RoundToInt(alpha01 * 255.0f)));
			const Sexy::Color rimCyan = WithAlpha(Sexy::Color(92, 232, 255, 255), ClampByte(RoundToInt(alpha01 * 220.0f)));
			const Sexy::Color fadeFoot = WithAlpha(Sexy::Color(124, 54, 224, 255), 0);

			// Ghostly head + tapered spectral cloak capsule.
			EmitDiscFan(batch, ax, ay - 52.0f * silScale, 10.5f * silScale, 11.5f * silScale, 12,
				Brighten(bodyViolet, 0.25f), bodyViolet, 0.8f);
			batch.AddQuadFlat(
				ax - 12.0f * silScale, ay - 40.0f * silScale, PackTriColor(bodyViolet),
				ax + 12.0f * silScale, ay - 40.0f * silScale, PackTriColor(bodyViolet),
				ax + 18.0f * silScale, ay - 4.0f * silScale, PackTriColor(fadeFoot),
				ax - 8.0f * silScale, ay - 4.0f * silScale, PackTriColor(fadeFoot));

			// Sweeping curved violet-cyan spectral slipstream arc along leading edge.
			constexpr int kArcSegs = 8;
			for (int s = 0; s < kArcSegs; ++s)
			{
				const float t0 = static_cast<float>(s) / static_cast<float>(kArcSegs);
				const float t1 = static_cast<float>(s + 1) / static_cast<float>(kArcSegs);
				const float a0 = -kHalfPi - 0.95f + t0 * 1.90f;
				const float a1 = -kHalfPi - 0.95f + t1 * 1.90f;
				const float x0 = ax - 2.0f * silScale + std::sin(a0) * 16.0f * silScale;
				const float y0 = ay - 30.0f * silScale - std::cos(a0) * 32.0f * silScale;
				const float x1 = ax - 2.0f * silScale + std::sin(a1) * 16.0f * silScale;
				const float y1 = ay - 30.0f * silScale - std::cos(a1) * 32.0f * silScale;
				const float f0 = std::sin(t0 * kPi);
				const float f1 = std::sin(t1 * kPi);
				EmitSegmentAA(batch, x0, y0, x1, y1, std::max(0.55f, 1.35f * f0),
					ScaleAlpha(rimCyan, f0), ScaleAlpha(rimCyan, f1));
			}
			batch.Flush();
		}

		// Two deterministic orbiting ankle drift wisps.
		g->SetDrawMode(Sexy::Graphics::DRAWMODE_ADDITIVE);
		TriBatcher wispBatch(g, white);
		for (int w = 0; w < 2; ++w)
		{
			const float ang = theTimeSec * 5.4f + static_cast<float>(w) * kPi;
			const float wx = theX + std::cos(ang) * 22.0f;
			const float wy = theY - 6.0f + std::sin(ang) * 9.0f;
			EmitTwinkleStar4(wispBatch, wx, wy, 4.4f * aPhase, 1.3f * aPhase, ang,
				ScaleAlpha(w == 0 ? Sexy::Color(112, 240, 255, 255) : Sexy::Color(204, 128, 255, 255), aPhase * 0.85f));
		}
		wispBatch.Flush();
		return;
	}

	// Pure-Graphics clip-safe fallback.
	g->SetDrawMode(Sexy::Graphics::DRAWMODE_NORMAL);
	for (int k = 1; k <= 3; ++k)
	{
		const float fk = static_cast<float>(k);
		const int ax = RoundToInt(theX + fk * 14.0f);
		const int ay = RoundToInt(theY + std::sin(theTimeSec * 7.5f + fk * 1.1f) * 3.0f);
		g->SetColor(WithAlpha(Sexy::Color(156, 78, 255, 255), ClampByte(RoundToInt(kTrailAlpha[k - 1] * aPhase))));
		g->FillRect(ax - 10, ay - 56, 20, 48);
	}
}

void DrawDemolisherCoreAndRing(
	Sexy::Graphics* g,
	float theX,
	float theY,
	float theCharge01,
	float theTimeSec,
	bool theDisarmed)
{
	if (g == nullptr)
		return;

	const float aCharge = Clamp01(theCharge01);
	if (!RectIntersectsClip(g, theX - 110.0f, theY - 80.0f, 220.0f, 140.0f))
		return;

	Sexy::GraphicsStateGuard aGuard(*g);
	g->SetColorizeImages(false);
	g->SetLinearBlend(true);

	const float coreX = theX;
	const float coreY = theY - 26.0f;
	Sexy::Image* white = GetActiveWhiteTex();
	Sexy::Image* glow = GetActiveGlowTex();

	if (theDisarmed)
	{
		const float pulse = 0.5f + 0.5f * std::sin(theTimeSec * 4.2f);
		const Sexy::Color safeMint(56, 242, 168, 255);
		const Sexy::Color safeCyan(108, 232, 255, 255);
		const Sexy::Color safeInk(12, 56, 48, 240);

		if (white != nullptr)
		{
			// Subtle emerald-cyan ground safe ring.
			g->SetDrawMode(Sexy::Graphics::DRAWMODE_ADDITIVE);
			TriBatcher ringBatch(g, white);
			EmitEllipseRibbon(ringBatch, theX, theY, 54.0f, 27.0f, theTimeSec * 0.6f, 0.9f, 1.4f,
				WithAlpha(safeMint, static_cast<int>(86.0f + 34.0f * pulse)), 0.35f);
			ringBatch.Flush();

			if (glow != nullptr)
			{
				TriBatcher glowBatch(g, glow);
				glowBatch.AddGlowSprite(coreX, coreY, 16.0f + 3.0f * pulse, 16.0f + 3.0f * pulse,
					PackTriColor(WithAlpha(safeCyan, static_cast<int>(108.0f + 38.0f * pulse))));
				glowBatch.Flush();
			}

			// Crisp cool emerald-cyan "SAFE" core glint.
			g->SetDrawMode(Sexy::Graphics::DRAWMODE_NORMAL);
			TriBatcher coreBatch(g, white);
			EmitDiamond(coreBatch, coreX, coreY, 8.6f, 9.6f, 0.0f, safeInk);
			EmitDiamond(coreBatch, coreX, coreY, 6.4f, 7.2f, 0.0f, safeMint);
			EmitDiamond(coreBatch, coreX, coreY, 3.4f, 4.0f, 0.0f, Sexy::Color(222, 255, 248, 255));
			coreBatch.Flush();

			g->SetDrawMode(Sexy::Graphics::DRAWMODE_ADDITIVE);
			TriBatcher glintBatch(g, white);
			EmitTwinkleStar4(glintBatch, coreX, coreY, 10.5f + 2.5f * pulse, 2.2f,
				theTimeSec * 0.9f, WithAlpha(safeCyan, 225));
			glintBatch.Flush();
			return;
		}

		DrawRadiantRing(g, theX, theY, 54.0f, 27.0f, theTimeSec * 0.6f, WithAlpha(safeMint, 110), 0, 1.2f);
		DrawStarGem(g, coreX, coreY, 8.0f, safeMint, safeInk, true, pulse);
		return;
	}

	// Armed volatile core: pulse frequency escalates smoothly with danger/charge.
	const float phase = theTimeSec * (8.5f + 14.5f * aCharge);
	const float pulse = 0.5f + 0.5f * std::sin(phase);
	const float orbR = 7.0f + 2.5f * pulse + 2.0f * aCharge;
	const Sexy::Color warnAmber(255, 168, 48, 255);
	const Sexy::Color warnCrimson(255, 48, 68, 255);
	const Sexy::Color ringCol = LerpColor(warnAmber, warnCrimson, SmoothStep((aCharge - 0.15f) / 0.65f));
	const Sexy::Color orbCol = LerpColor(Sexy::Color(255, 110, 36, 255), Sexy::Color(184, 66, 255, 255), pulse);
	const Sexy::Color darkInk(42, 12, 24, 242);

	const float hazardRx = 92.0f;
	const float hazardRy = 46.0f;

	if (white != nullptr)
	{
		// Ground hazard fill & 12-segment pulsing warning ring.
		g->SetDrawMode(Sexy::Graphics::DRAWMODE_NORMAL);
		TriBatcher hazardBatch(g, white);
		const int fillAlpha = ClampByte(RoundToInt(20.0f + 48.0f * aCharge * pulse));
		EmitDiscFan(hazardBatch, theX, theY, hazardRx, hazardRy, 24,
			WithAlpha(ringCol, fillAlpha), WithAlpha(ringCol, fillAlpha / 4), 1.5f);

		const int segAlpha = ClampByte(RoundToInt(95.0f + 100.0f * aCharge));
		const Sexy::Color tickCol = WithAlpha(ringCol, segAlpha);
		const float rot = theTimeSec * (0.45f + 0.85f * aCharge);
		constexpr int kTicks = 12;
		for (int i = 0; i < kTicks; ++i)
		{
			const float a0 = rot + (static_cast<float>(i) * kTwoPi) / static_cast<float>(kTicks);
			const float a1 = a0 + (kTwoPi / static_cast<float>(kTicks)) * 0.62f;
			const float am = (a0 + a1) * 0.5f;
			EmitSegmentAA(hazardBatch,
				theX + std::cos(a0) * hazardRx, theY + std::sin(a0) * hazardRy,
				theX + std::cos(am) * hazardRx, theY + std::sin(am) * hazardRy,
				1.35f + 0.65f * aCharge, tickCol, tickCol);
			EmitSegmentAA(hazardBatch,
				theX + std::cos(am) * hazardRx, theY + std::sin(am) * hazardRy,
				theX + std::cos(a1) * hazardRx, theY + std::sin(a1) * hazardRy,
				1.35f + 0.65f * aCharge, tickCol, tickCol);
		}
		hazardBatch.Flush();

		// Pulsing volatile plasma halo behind torso core.
		if (glow != nullptr)
		{
			g->SetDrawMode(Sexy::Graphics::DRAWMODE_ADDITIVE);
			TriBatcher glowBatch(g, glow);
			glowBatch.AddGlowSprite(coreX, coreY, orbR * 2.4f, orbR * 2.4f,
				PackTriColor(WithAlpha(orbCol, ClampByte(RoundToInt(115.0f + 95.0f * aCharge)))));
			glowBatch.Flush();
		}

		// Outlined volatile orange-violet plasma orb + dual fast spinning orbit ringlets.
		g->SetDrawMode(Sexy::Graphics::DRAWMODE_NORMAL);
		TriBatcher orbBatch(g, white);
		EmitDiscFan(orbBatch, coreX, coreY, orbR + 1.4f, orbR + 1.4f, 16, darkInk, darkInk, 0.35f);
		EmitDiscFan(orbBatch, coreX, coreY, orbR, orbR, 16,
			Brighten(orbCol, 0.52f), Deepen(orbCol, 0.14f), 0.35f);
		orbBatch.Flush();

		g->SetDrawMode(Sexy::Graphics::DRAWMODE_ADDITIVE);
		TriBatcher flareBatch(g, white);
		EmitEllipseRibbon(flareBatch, coreX, coreY, orbR * 1.45f, orbR * 0.56f, theTimeSec * 4.8f,
			0.75f, 0.8f, WithAlpha(Brighten(orbCol, 0.4f), 205), 0.45f);
		EmitEllipseRibbon(flareBatch, coreX, coreY, orbR * 0.56f, orbR * 1.45f, -theTimeSec * 5.6f,
			0.65f, 0.7f, WithAlpha(Sexy::Color(255, 224, 152, 255), 185), 0.45f);

		// White-hot center glint intensifies strongly once charge >= 0.70.
		const float hotR = aCharge >= 0.70f ? (orbR * 1.25f) : (orbR * 0.72f);
		const int hotA = aCharge >= 0.70f ? 250 : 185;
		EmitTwinkleStar4(flareBatch, coreX, coreY, hotR, hotR * 0.24f,
			theTimeSec * 3.2f, MakeColor(255, 252, 236, hotA));
		flareBatch.Flush();
		return;
	}

	// Pure-Graphics clip-safe fallback.
	DrawRadiantRing(g, theX, theY, hazardRx, hazardRy, theTimeSec * 0.8f,
		WithAlpha(ringCol, ClampByte(RoundToInt(110.0f + 90.0f * aCharge))), 0, 1.8f);
	DrawStarGem(g, coreX, coreY, orbR, orbCol, darkInk, true, pulse);
}

// ---------------------------------------------------------------------------
// M9 Clean-Room Boss Raid & Garden Resonance Procedural VFX
// (Strictly zero RNG, zero per-frame heap allocation, GLES 2.0 + GL 2.1 safe)
// ---------------------------------------------------------------------------

namespace
{

constexpr float kM9LaneLeft = static_cast<float>(LAWN_XMIN);
constexpr float kM9LaneWidth = 720.0f;
constexpr float kM9LaneRight = kM9LaneLeft + kM9LaneWidth;

inline float TickCsToSec(int theTickCs) noexcept
{
	// Wrap in double before float cast so trig stays accurate even after long Endless runs.
	constexpr double kWrapSec = static_cast<double>(kTwoPi) * 1024.0;
	const double aRawSec = static_cast<double>(theTickCs) * 0.01;
	double aWrapped = std::fmod(aRawSec, kWrapSec);
	if (aWrapped < 0.0)
		aWrapped += kWrapSec;
	return static_cast<float>(aWrapped);
}

inline void ComputeTelegraphLaneBounds(int theRow, float& outTopY, float& outHeight, float& outCenterY) noexcept
{
	const int aRow = std::clamp(theRow, 0, 5);
	if (aRow == 5)
	{
		// 6-row Pool/Fog bottom lane stays cleanly within logical 800x600 bounds.
		outTopY = static_cast<float>(LAWN_YMIN) + 5.0f * 85.0f + 14.0f;
		outHeight = 64.0f;
	}
	else
	{
		outTopY = static_cast<float>(LAWN_YMIN) + static_cast<float>(aRow) * 100.0f + 18.0f;
		outHeight = 68.0f;
	}
	outCenterY = outTopY + outHeight * 0.5f;
}

void EmitRegularHexFill(
	TriBatcher& batch,
	float cx,
	float cy,
	float rx,
	float ry,
	float rotRad,
	const Sexy::Color& centerCol,
	const Sexy::Color& rimCol,
	float featherPx)
{
	if (rx <= 0.1f || ry <= 0.1f)
		return;

	float vx[6];
	float vy[6];
	float ca[6];
	float sa[6];
	for (int i = 0; i < 6; ++i)
	{
		const float a = rotRad + static_cast<float>(i) * (kTwoPi / 6.0f);
		ca[i] = std::cos(a);
		sa[i] = std::sin(a);
		vx[i] = cx + ca[i] * rx;
		vy[i] = cy + sa[i] * ry;
	}

	const uint32_t cCenter = PackTriColor(centerCol);
	const uint32_t cRim = PackTriColor(rimCol);
	const uint32_t cZero = PackTriColorZeroAlpha(rimCol);
	for (int i = 0; i < 6; ++i)
	{
		const int j = (i + 1) % 6;
		batch.AddTriFlat(cx, cy, cCenter, vx[i], vy[i], cRim, vx[j], vy[j], cRim);
		if (featherPx > 0.0f)
		{
			const float ox0 = cx + ca[i] * (rx + featherPx);
			const float oy0 = cy + sa[i] * (ry + featherPx);
			const float ox1 = cx + ca[j] * (rx + featherPx);
			const float oy1 = cy + sa[j] * (ry + featherPx);
			batch.AddQuadFlat(vx[i], vy[i], cRim, vx[j], vy[j], cRim, ox1, oy1, cZero, ox0, oy0, cZero);
		}
	}
}

void EmitRegularHexStroke(
	TriBatcher& batch,
	float cx,
	float cy,
	float rx,
	float ry,
	float rotRad,
	float halfWidth,
	const Sexy::Color& color)
{
	if (rx <= 0.1f || ry <= 0.1f || halfWidth <= 0.0f || color.mAlpha <= 0)
		return;

	float vx[6];
	float vy[6];
	for (int i = 0; i < 6; ++i)
	{
		const float a = rotRad + static_cast<float>(i) * (kTwoPi / 6.0f);
		vx[i] = cx + std::cos(a) * rx;
		vy[i] = cy + std::sin(a) * ry;
	}
	for (int i = 0; i < 6; ++i)
	{
		const int j = (i + 1) % 6;
		EmitSegmentAA(batch, vx[i], vy[i], vx[j], vy[j], halfWidth, color, color);
	}
}

void EmitHexSideGaugeSegment(
	TriBatcher& batch,
	float cx,
	float cy,
	float radius,
	float rotRad,
	int sideIdx,
	float frac01,
	float halfWidth,
	const Sexy::Color& colA,
	const Sexy::Color& colB)
{
	const float k = Clamp01(frac01);
	if (k <= 0.01f || halfWidth <= 0.0f)
		return;

	const float a0 = rotRad + static_cast<float>(sideIdx) * (kTwoPi / 6.0f);
	const float a1 = rotRad + static_cast<float>(sideIdx + 1) * (kTwoPi / 6.0f);
	const float x0 = cx + std::cos(a0) * radius;
	const float y0 = cy + std::sin(a0) * radius;
	const float x1 = cx + std::cos(a1) * radius;
	const float y1 = cy + std::sin(a1) * radius;
	// Tiny corner inset keeps all 6 gauge bars crisp and distinctly segmented.
	const float tStart = 0.08f;
	const float tEnd = tStart + 0.84f * k;
	EmitSegmentAA(
		batch,
		x0 + (x1 - x0) * tStart,
		y0 + (y1 - y0) * tStart,
		x0 + (x1 - x0) * tEnd,
		y0 + (y1 - y0) * tEnd,
		halfWidth,
		colA,
		LerpColor(colA, colB, k));
}

void EmitFilledChevron(
	TriBatcher& batch,
	float tipX,
	float tipY,
	float dirX,
	float dirY,
	float length,
	float halfWidth,
	const Sexy::Color& tipCol,
	const Sexy::Color& backCol)
{
	const float nx = -dirY;
	const float ny = dirX;
	const float tailX = tipX - dirX * length;
	const float tailY = tipY - dirY * length;
	const float notchX = tipX - dirX * (length * 0.62f);
	const float notchY = tipY - dirY * (length * 0.62f);

	const uint32_t cTip = PackTriColor(tipCol);
	const uint32_t cBack = PackTriColor(backCol);
	const uint32_t cNotch = PackTriColor(ScaleAlpha(backCol, 0.82f));

	batch.AddTriFlat(tipX, tipY, cTip, tailX + nx * halfWidth, tailY + ny * halfWidth, cBack, notchX, notchY, cNotch);
	batch.AddTriFlat(tipX, tipY, cTip, notchX, notchY, cNotch, tailX - nx * halfWidth, tailY - ny * halfWidth, cBack);
}

void EmitHexShardPlate(
	TriBatcher& batch,
	float cx,
	float cy,
	float size,
	float angleRad,
	const Sexy::Color& fillLit,
	const Sexy::Color& fillDeep,
	const Sexy::Color& inkCol,
	float inkHalfW)
{
	const float ca = std::cos(angleRad);
	const float sa = std::sin(angleRad);
	auto rot = [cx, cy, ca, sa](float lx, float ly, float& ox, float& oy) noexcept {
		ox = cx + lx * ca - ly * sa;
		oy = cy + lx * sa + ly * ca;
	};

	float px[4];
	float py[4];
	rot(-size * 0.72f, -size * 0.48f, px[0], py[0]);
	rot(size * 0.86f, -size * 0.28f, px[1], py[1]);
	rot(size * 0.56f, size * 0.56f, px[2], py[2]);
	rot(-size * 0.84f, size * 0.22f, px[3], py[3]);

	const uint32_t c0 = PackTriColor(fillLit);
	const uint32_t c1 = PackTriColor(Brighten(fillLit, 0.32f));
	const uint32_t c2 = PackTriColor(fillDeep);
	const uint32_t c3 = PackTriColor(LerpColor(fillLit, fillDeep, 0.45f));
	batch.AddQuadFlat(px[0], py[0], c0, px[1], py[1], c1, px[2], py[2], c2, px[3], py[3], c3);

	if (inkCol.mAlpha > 0 && inkHalfW > 0.0f)
	{
		for (int i = 0; i < 4; ++i)
		{
			const int j = (i + 1) & 3;
			EmitSegmentAA(batch, px[i], py[i], px[j], py[j], inkHalfW, inkCol, inkCol);
		}
	}
}

void GetRaidBossAegisPalette(
	int thePhase,
	Sexy::Color& outPrimary,
	Sexy::Color& outEdge,
	Sexy::Color& outDeep,
	Sexy::Color& outInk) noexcept
{
	switch (std::clamp(thePhase, 1, 4))
	{
	case 1: // P1: Glacial Cyan-Azure Bulwark
		outPrimary = Sexy::Color(68, 214, 255, 255);
		outEdge = Sexy::Color(208, 250, 255, 255);
		outDeep = Sexy::Color(22, 86, 168, 255);
		outInk = Sexy::Color(10, 32, 68, 245);
		break;
	case 2: // P2: Royal Amethyst-Violet Flux
		outPrimary = Sexy::Color(186, 108, 255, 255);
		outEdge = Sexy::Color(246, 216, 255, 255);
		outDeep = Sexy::Color(86, 32, 162, 255);
		outInk = Sexy::Color(36, 12, 64, 245);
		break;
	case 3: // P3: Molten Amber-Orange Siege
		outPrimary = Sexy::Color(255, 168, 48, 255);
		outEdge = Sexy::Color(255, 242, 168, 255);
		outDeep = Sexy::Color(168, 56, 16, 255);
		outInk = Sexy::Color(64, 20, 8, 245);
		break;
	case 4: // P4: Crimson-Magenta Apex Enrage
	default:
		outPrimary = Sexy::Color(255, 58, 108, 255);
		outEdge = Sexy::Color(255, 224, 238, 255);
		outDeep = Sexy::Color(138, 14, 52, 255);
		outInk = Sexy::Color(52, 8, 24, 248);
		break;
	}
}

void GetGardenResonancePalette(
	int theTier,
	Sexy::Color& outPrimary,
	Sexy::Color& outSecondary,
	Sexy::Color& outCore) noexcept
{
	switch (std::clamp(theTier, 1, 5))
	{
	case 1: // Spring Emerald-Mint
		outPrimary = Sexy::Color(92, 236, 134, 255);
		outSecondary = Sexy::Color(214, 255, 186, 255);
		outCore = Sexy::Color(244, 255, 230, 255);
		break;
	case 2: // Sky-Jade Blossom
		outPrimary = Sexy::Color(82, 226, 222, 255);
		outSecondary = Sexy::Color(255, 238, 146, 255);
		outCore = Sexy::Color(238, 255, 250, 255);
		break;
	case 3: // Sunlit Gold-Emerald
		outPrimary = Sexy::Color(255, 214, 86, 255);
		outSecondary = Sexy::Color(102, 246, 178, 255);
		outCore = Sexy::Color(255, 250, 212, 255);
		break;
	case 4: // Astral Sapphire-Rose
		outPrimary = Sexy::Color(112, 206, 255, 255);
		outSecondary = Sexy::Color(255, 166, 228, 255);
		outCore = Sexy::Color(248, 244, 255, 255);
		break;
	case 5: // Mythic Prismatic Solar-Violet
	default:
		outPrimary = Sexy::Color(255, 224, 108, 255);
		outSecondary = Sexy::Color(198, 132, 255, 255);
		outCore = Sexy::Color(255, 252, 236, 255);
		break;
	}
}

} // namespace

void DrawRaidBossTelegraphCrack(
	Sexy::Graphics* g,
	int theRow,
	float theBossX,
	float theBossY,
	int theTelegraphTimerCs,
	int theMaxTimerCs,
	int theTickCs)
{
	if (g == nullptr || theMaxTimerCs <= 0 || theTelegraphTimerCs <= 0)
		return;

	float aLaneTop = 0.0f;
	float aLaneH = 0.0f;
	float aLaneCy = 0.0f;
	ComputeTelegraphLaneBounds(theRow, aLaneTop, aLaneH, aLaneCy);
	const float aLaneBot = aLaneTop + aLaneH;

	const float aBossSafeX = std::isfinite(theBossX) ? theBossX : (kM9LaneRight - 60.0f);
	const float aBossSafeY = std::isfinite(theBossY) ? theBossY : aLaneCy;
	const float aClipTop = std::min(aLaneTop - 44.0f, aBossSafeY - 40.0f);
	const float aClipBot = std::max(aLaneBot + 44.0f, aBossSafeY + 40.0f);
	if (!RectIntersectsClip(g, 0.0f, aClipTop, static_cast<float>(BOARD_WIDTH), aClipBot - aClipTop))
		return;

	const float aProgress = Clamp01(1.0f - static_cast<float>(theTelegraphTimerCs) / static_cast<float>(theMaxTimerCs));
	const float aImminent = SmoothStep((aProgress - 0.68f) / 0.32f);
	const float aTimeSec = TickCsToSec(theTickCs);
	const float aPulseRate = 12.0f + 26.0f * aProgress;
	const float aPulse = 0.5f + 0.5f * std::sin(aTimeSec * aPulseRate);
	const float aFastStrobe = 0.5f + 0.5f * std::sin(aTimeSec * 42.0f);

	const float aOriginX = std::clamp(aBossSafeX, kM9LaneLeft + 100.0f, kM9LaneRight + 26.0f);
	const float aCrackEndX = kM9LaneLeft + 8.0f;
	const float aReachFrac = std::clamp(EaseOutCubic(std::min(1.0f, aProgress * 1.12f)), 0.14f, 1.0f);
	const float aCrackHeadX = aOriginX - (aOriginX - aCrackEndX) * aReachFrac;
	const float aReticleX = std::clamp(
		aOriginX - (aOriginX - kM9LaneLeft) * 0.56f,
		kM9LaneLeft + 92.0f,
		kM9LaneRight - 140.0f);

	const Sexy::Color aAmber(255, 174, 52, 255);
	const Sexy::Color aCrimson(238, 42, 50, 255);
	const Sexy::Color aHotGold(255, 236, 152, 255);
	const Sexy::Color aBasalt(30, 8, 12, 236);
	const Sexy::Color aBandCol = LerpColor(aAmber, aCrimson, SmoothStep(aProgress * 1.15f));
	const Sexy::Color aRailCol = LerpColor(aAmber, aHotGold, 0.35f * aPulse + 0.55f * aImminent);

	// Deterministic jagged primary seismic fissure racing leftward across the row.
	constexpr int kSpineSegs = 16;
	float aSpineX[kSpineSegs + 1];
	float aSpineY[kSpineSegs + 1];
	for (int i = 0; i <= kSpineSegs; ++i)
	{
		const float frac = static_cast<float>(i) / static_cast<float>(kSpineSegs);
		const float x = aOriginX - (aOriginX - aCrackEndX) * frac;
		const float edgeFade = std::sin(frac * kPi);
		const float jag = std::sin(static_cast<float>(i) * 2.35f + static_cast<float>(theRow) * 1.7f) * 9.5f
			+ std::cos(static_cast<float>(i) * 5.10f - static_cast<float>(theRow) * 0.9f) * 5.0f;
		const float tremor = (aImminent > 0.0f)
			? std::sin(aTimeSec * 52.0f + static_cast<float>(i) * 2.9f) * (2.6f * aImminent)
			: 0.0f;
		aSpineX[i] = x;
		aSpineY[i] = aLaneCy + (jag * (0.45f + 0.55f * aProgress) + tremor) * (0.35f + 0.65f * edgeFade);
	}

	Sexy::GraphicsStateGuard aGuard(*g);
	g->SetColorizeImages(false);
	g->SetLinearBlend(true);

	Sexy::Image* white = GetActiveWhiteTex();
	Sexy::Image* glow = GetActiveGlowTex();

	if (white != nullptr)
	{
		// Pass 1: NORMAL blend — dark contrast rails, amber-crimson wash, chevrons, basalt fissures & charge bar.
		g->SetDrawMode(Sexy::Graphics::DRAWMODE_NORMAL);
		TriBatcher baseBatch(g, white);

		// Soft scorched top/bottom edge bands guarantee visibility on Day grass, Night, and Pool water.
		const int aDarkAlpha = ClampByte(RoundToInt(48.0f + 56.0f * aProgress));
		const int aWashAlpha = ClampByte(RoundToInt(30.0f + 46.0f * aProgress + 34.0f * aPulse));
		const uint32_t cDark = PackTriColor(MakeColor(32, 6, 10, aDarkAlpha));
		const uint32_t cBandMid = PackTriColor(WithAlpha(aBandCol, aWashAlpha));
		const uint32_t cBandCore = PackTriColor(WithAlpha(LerpColor(aBandCol, aCrimson, 0.35f), ClampByte(RoundToInt(static_cast<float>(aWashAlpha) * 0.55f))));
		const float aEdgeH = 14.0f;

		baseBatch.AddQuadFlat(kM9LaneLeft, aLaneTop, cDark, kM9LaneRight, aLaneTop, cDark,
			kM9LaneRight, aLaneTop + aEdgeH, cBandMid, kM9LaneLeft, aLaneTop + aEdgeH, cBandMid);
		baseBatch.AddQuadFlat(kM9LaneLeft, aLaneTop + aEdgeH, cBandMid, kM9LaneRight, aLaneTop + aEdgeH, cBandMid,
			kM9LaneRight, aLaneBot - aEdgeH, cBandCore, kM9LaneLeft, aLaneBot - aEdgeH, cBandCore);
		baseBatch.AddQuadFlat(kM9LaneLeft, aLaneBot - aEdgeH, cBandMid, kM9LaneRight, aLaneBot - aEdgeH, cBandMid,
			kM9LaneRight, aLaneBot, cDark, kM9LaneLeft, aLaneBot, cDark);

		// Crisp scrolling hazard chevrons sweeping from the Boss leftward along the lane.
		constexpr float kChevStep = 64.0f;
		const float aScroll = std::fmod(aTimeSec * (86.0f + 130.0f * aProgress), kChevStep);
		const int aChevAlpha = ClampByte(RoundToInt(54.0f + 66.0f * aProgress + 42.0f * aPulse));
		const Sexy::Color aChevTip = WithAlpha(LerpColor(aAmber, aHotGold, aImminent), aChevAlpha);
		const Sexy::Color aChevTail = WithAlpha(aCrimson, ClampByte(RoundToInt(static_cast<float>(aChevAlpha) * 0.55f)));
		for (float cx = kM9LaneRight - aScroll; cx > kM9LaneLeft + 12.0f; cx -= kChevStep)
		{
			EmitFilledChevron(baseBatch, cx - 10.0f, aLaneCy, -1.0f, 0.0f, 18.0f, aLaneH * 0.34f, aChevTip, aChevTail);
		}

		// Top & bottom comic-inked amber-crimson danger rails.
		const float aRailHalfW = 1.6f + 0.9f * aImminent;
		EmitSegmentAA(baseBatch, kM9LaneLeft, aLaneTop, kM9LaneRight, aLaneTop, aRailHalfW + 1.0f,
			WithAlpha(aBasalt, ClampByte(RoundToInt(175.0f + 50.0f * aPulse))),
			WithAlpha(aBasalt, ClampByte(RoundToInt(175.0f + 50.0f * aPulse))));
		EmitSegmentAA(baseBatch, kM9LaneLeft, aLaneBot, kM9LaneRight, aLaneBot, aRailHalfW + 1.0f,
			WithAlpha(aBasalt, ClampByte(RoundToInt(175.0f + 50.0f * aPulse))),
			WithAlpha(aBasalt, ClampByte(RoundToInt(175.0f + 50.0f * aPulse))));
		EmitSegmentAA(baseBatch, kM9LaneLeft, aLaneTop, kM9LaneRight, aLaneTop, aRailHalfW * 0.72f,
			WithAlpha(aRailCol, ClampByte(RoundToInt(175.0f + 70.0f * aPulse))),
			WithAlpha(LerpColor(aRailCol, aHotGold, 0.4f), ClampByte(RoundToInt(205.0f + 50.0f * aPulse))));
		EmitSegmentAA(baseBatch, kM9LaneLeft, aLaneBot, kM9LaneRight, aLaneBot, aRailHalfW * 0.72f,
			WithAlpha(aRailCol, ClampByte(RoundToInt(175.0f + 70.0f * aPulse))),
			WithAlpha(LerpColor(aRailCol, aHotGold, 0.4f), ClampByte(RoundToInt(205.0f + 50.0f * aPulse))));

		// Dashed preview seismic fault line showing the entire threatened row immediately from tick 1.
		for (int i = 0; i < kSpineSegs; ++i)
		{
			if ((i & 1) == 0)
			{
				EmitSegmentAA(baseBatch, aSpineX[i], aSpineY[i], aSpineX[i + 1], aSpineY[i + 1], 1.15f,
					WithAlpha(aAmber, 68), WithAlpha(aCrimson, 52));
			}
		}

		// Charred basalt fissure outer ink behind the active molten crack & side branches.
		const float aActiveSegF = aReachFrac * static_cast<float>(kSpineSegs);
		const int aFullSegs = std::clamp(static_cast<int>(aActiveSegF), 0, kSpineSegs - 1);
		const float aFracSeg = Clamp01(aActiveSegF - static_cast<float>(aFullSegs));
		const Sexy::Color aInkCrack = WithAlpha(aBasalt, ClampByte(RoundToInt(200.0f + 50.0f * aProgress)));
		for (int i = 0; i <= aFullSegs; ++i)
		{
			const float segT = (i < aFullSegs) ? 1.0f : aFracSeg;
			if (segT <= 0.01f)
				continue;
			const float x0 = aSpineX[i];
			const float y0 = aSpineY[i];
			const float x1 = x0 + (aSpineX[i + 1] - x0) * segT;
			const float y1 = y0 + (aSpineY[i + 1] - y0) * segT;
			const float taper0 = 1.0f - (static_cast<float>(i) / static_cast<float>(kSpineSegs)) * 0.45f;
			const float hw = (4.2f + 2.4f * aProgress) * taper0;
			EmitSegmentAA(baseBatch, x0, y0, x1, y1, hw, aInkCrack, aInkCrack);
		}

		// 7 deterministic secondary fissure branches fanning up & down off the opened spine.
		for (int b = 0; b < 7; ++b)
		{
			const int nodeIdx = 2 + b * 2;
			if (nodeIdx >= kSpineSegs)
				continue;
			const float nodeFrac = static_cast<float>(nodeIdx) / static_cast<float>(kSpineSegs);
			if (aReachFrac <= nodeFrac + 0.02f)
				continue;
			const float bOpen = EaseOutCubic(Clamp01((aReachFrac - nodeFrac) / 0.22f));
			const float dirY = ((b & 1) == 0) ? -1.0f : 1.0f;
			const float bLen = (16.0f + 8.0f * static_cast<float>(b % 3)) * bOpen;
			const float bx0 = aSpineX[nodeIdx];
			const float by0 = aSpineY[nodeIdx];
			const float bx1 = bx0 - bLen * 0.58f;
			const float by1 = by0 + dirY * bLen * 0.62f;
			const float bx2 = bx1 - bLen * 0.46f + std::sin(static_cast<float>(b) * 2.1f) * 5.0f;
			const float by2 = by1 + dirY * bLen * 0.44f;
			EmitSegmentAA(baseBatch, bx0, by0, bx1, by1, 2.5f + 1.0f * aProgress, aInkCrack, aInkCrack);
			EmitSegmentAA(baseBatch, bx1, by1, bx2, by2, 1.55f + 0.5f * aProgress, aInkCrack, aInkCrack);
		}

		// Bottom-edge remaining slam progress bar anchored to Boss side -> left edge.
		const float aBarH = 7.0f;
		const float aBarY = aLaneBot - aBarH - 1.0f;
		const float aFillW = kM9LaneWidth * aProgress;
		baseBatch.AddQuadFlat(kM9LaneLeft, aBarY, PackTriColor(WithAlpha(aBasalt, 178)),
			kM9LaneRight, aBarY, PackTriColor(WithAlpha(aBasalt, 178)),
			kM9LaneRight, aBarY + aBarH, PackTriColor(WithAlpha(aBasalt, 205)),
			kM9LaneLeft, aBarY + aBarH, PackTriColor(WithAlpha(aBasalt, 205)));
		if (aFillW > 2.0f)
		{
			const uint32_t cFillL = PackTriColor(WithAlpha(LerpColor(aAmber, aHotGold, aImminent), 235));
			const uint32_t cFillR = PackTriColor(WithAlpha(aCrimson, 235));
			baseBatch.AddQuadFlat(kM9LaneRight - aFillW, aBarY + 1.0f, cFillL,
				kM9LaneRight, aBarY + 1.0f, cFillR,
				kM9LaneRight, aBarY + aBarH - 1.0f, cFillR,
				kM9LaneRight - aFillW, aBarY + aBarH - 1.0f, cFillL);
		}
		baseBatch.Flush();

		// Pass 2: Soft additive glow blooms along crack tip, Boss epicenter, and shrinking reticle.
		g->SetDrawMode(Sexy::Graphics::DRAWMODE_ADDITIVE);
		if (glow != nullptr)
		{
			TriBatcher glowBatch(g, glow);
			const int aTipGlowA = ClampByte(RoundToInt(115.0f + 95.0f * aPulse + 40.0f * aImminent));
			const float aHeadY = aSpineY[aFullSegs] + (aSpineY[aFullSegs + 1] - aSpineY[aFullSegs]) * aFracSeg;
			glowBatch.AddGlowSprite(aCrackHeadX, aHeadY, 34.0f + 16.0f * aPulse, 20.0f + 8.0f * aPulse,
				PackTriColor(WithAlpha(LerpColor(aAmber, aHotGold, 0.55f), aTipGlowA)));
			glowBatch.AddGlowSprite(aOriginX, aLaneCy, 42.0f + 12.0f * aProgress, 22.0f + 6.0f * aProgress,
				PackTriColor(WithAlpha(aCrimson, ClampByte(RoundToInt(88.0f + 80.0f * aProgress)))));
			glowBatch.AddGlowSprite(aReticleX, aLaneCy, 34.0f + 32.0f * (1.0f - aProgress), 16.0f + 14.0f * (1.0f - aProgress),
				PackTriColor(WithAlpha(LerpColor(aBandCol, aHotGold, aImminent), ClampByte(RoundToInt(70.0f + 95.0f * aProgress)))));
			glowBatch.Flush();
		}

		// Pass 3: ADDITIVE molten crack cores, embers, epicenter tether & shrinking target reticle.
		TriBatcher addBatch(g, white);

		// Molten magma core along primary spine & secondary branches.
		const Sexy::Color aMagmaBase = LerpColor(Sexy::Color(255, 118, 28, 255), aHotGold, 0.35f * aPulse + 0.50f * aImminent);
		for (int i = 0; i <= aFullSegs; ++i)
		{
			const float segT = (i < aFullSegs) ? 1.0f : aFracSeg;
			if (segT <= 0.01f)
				continue;
			const float x0 = aSpineX[i];
			const float y0 = aSpineY[i];
			const float x1 = x0 + (aSpineX[i + 1] - x0) * segT;
			const float y1 = y0 + (aSpineY[i + 1] - y0) * segT;
			const float frac = static_cast<float>(i) / static_cast<float>(kSpineSegs);
			const float taper = 1.0f - frac * 0.42f;
			const float coreHW = (1.9f + 1.4f * aProgress + 0.8f * aImminent * aFastStrobe) * taper;
			const Sexy::Color c0 = WithAlpha(LerpColor(aMagmaBase, aHotGold, frac * 0.45f), 240);
			const Sexy::Color c1 = WithAlpha(LerpColor(aMagmaBase, aHotGold, 0.65f + 0.35f * aImminent), 255);
			EmitSegmentAA(addBatch, x0, y0, x1, y1, coreHW, c0, (i == aFullSegs) ? c1 : c0);
		}
		for (int b = 0; b < 7; ++b)
		{
			const int nodeIdx = 2 + b * 2;
			if (nodeIdx >= kSpineSegs)
				continue;
			const float nodeFrac = static_cast<float>(nodeIdx) / static_cast<float>(kSpineSegs);
			if (aReachFrac <= nodeFrac + 0.02f)
				continue;
			const float bOpen = EaseOutCubic(Clamp01((aReachFrac - nodeFrac) / 0.22f));
			const float dirY = ((b & 1) == 0) ? -1.0f : 1.0f;
			const float bLen = (16.0f + 8.0f * static_cast<float>(b % 3)) * bOpen;
			const float bx0 = aSpineX[nodeIdx];
			const float by0 = aSpineY[nodeIdx];
			const float bx1 = bx0 - bLen * 0.58f;
			const float by1 = by0 + dirY * bLen * 0.62f;
			const float bx2 = bx1 - bLen * 0.46f + std::sin(static_cast<float>(b) * 2.1f) * 5.0f;
			const float by2 = by1 + dirY * bLen * 0.44f;
			EmitSegmentAA(addBatch, bx0, by0, bx1, by1, 1.15f + 0.5f * aProgress,
				WithAlpha(aAmber, 225), WithAlpha(aHotGold, 205));
			EmitSegmentAA(addBatch, bx1, by1, bx2, by2, 0.65f + 0.35f * aProgress,
				WithAlpha(aHotGold, 195), WithAlpha(aCrimson, 90));
		}

		// Optional molten vertical tether when Boss floats/raises arm above lane center.
		if (std::abs(aBossSafeY - aLaneCy) > 14.0f && aBossSafeX > -40.0f && aBossSafeX < static_cast<float>(BOARD_WIDTH) + 40.0f)
		{
			EmitSegmentAA(addBatch, aOriginX, aLaneCy, std::clamp(aBossSafeX, kM9LaneLeft, kM9LaneRight + 32.0f), aBossSafeY,
				1.35f + 0.7f * aPulse, WithAlpha(aHotGold, 205), WithAlpha(aCrimson, 85));
		}

		// Deterministic molten sparks rising upward from already-fissured ground.
		for (int s = 0; s < 8; ++s)
		{
			const float fracAnchor = 0.08f + static_cast<float>(s) * 0.11f;
			if (aReachFrac < fracAnchor)
				continue;
			const float life = std::fmod(aTimeSec * (1.25f + 0.18f * static_cast<float>(s % 3)) + static_cast<float>(s) * 0.37f, 1.0f);
			const float anchorX = aOriginX - (aOriginX - aCrackEndX) * fracAnchor + std::sin(life * kTwoPi + static_cast<float>(s)) * 7.0f;
			const float anchorY = aLaneCy - life * (22.0f + 16.0f * aProgress);
			const float sz = (2.6f + 1.8f * aProgress) * (1.0f - life * 0.65f);
			const Sexy::Color sparkCol = WithAlpha(LerpColor(aHotGold, aCrimson, life * 0.7f), ClampByte(RoundToInt(235.0f * (1.0f - life))));
			EmitDiamond(addBatch, anchorX, anchorY, sz * 0.62f, sz * 1.15f, life * 2.2f, sparkCol);
		}

		// Boss slam origin ground ring.
		EmitEllipseRibbon(addBatch, aOriginX, aLaneCy, 28.0f + 10.0f * aPulse, 12.0f + 4.0f * aPulse,
			-aTimeSec * 2.2f, 1.4f, 1.8f, WithAlpha(LerpColor(aCrimson, aHotGold, aPulse), 205), 0.35f);

		// Shrinking target-lane reticle ring converging sharply as theTelegraphTimerCs -> 0.
		const float aRetRx = 94.0f + (26.0f - 94.0f) * EaseOutCubic(aProgress);
		const float aRetRy = aRetRx * 0.42f;
		const float aRetRot = aTimeSec * (1.4f + 3.2f * aProgress);
		const Sexy::Color aRetOuter = WithAlpha(LerpColor(aAmber, aCrimson, aProgress * 0.8f),
			ClampByte(RoundToInt(175.0f + 75.0f * aPulse)));
		const Sexy::Color aRetInner = WithAlpha(LerpColor(aHotGold, Sexy::Color(255, 255, 240, 255), aImminent * aFastStrobe),
			ClampByte(RoundToInt(190.0f + 65.0f * aFastStrobe)));

		EmitEllipseRibbon(addBatch, aReticleX, aLaneCy, aRetRx, aRetRy, aRetRot, 2.0f + 0.8f * aImminent, 2.2f, aRetOuter, 0.42f);
		EmitEllipseRibbon(addBatch, aReticleX, aLaneCy, std::max(10.0f, aRetRx * 0.64f), std::max(5.0f, aRetRy * 0.64f),
			-aRetRot * 1.5f, 1.1f + 0.6f * aImminent, 1.2f, aRetInner, 0.30f);

		// 4 inward-sliding crosshair chevrons locking onto the impact lane center.
		const float aChevOffset = aRetRx + 10.0f * (1.0f - aProgress);
		const float aChevLen = 12.0f + 4.0f * aImminent;
		EmitFilledChevron(addBatch, aReticleX - aChevOffset * 0.78f, aLaneCy, 1.0f, 0.0f, aChevLen, 5.2f, aRetInner, aRetOuter);
		EmitFilledChevron(addBatch, aReticleX + aChevOffset * 0.78f, aLaneCy, -1.0f, 0.0f, aChevLen, 5.2f, aRetInner, aRetOuter);
		EmitFilledChevron(addBatch, aReticleX, aLaneCy - aChevOffset * 0.35f, 0.0f, 1.0f, aChevLen * 0.72f, 5.6f, aRetInner, aRetOuter);
		EmitFilledChevron(addBatch, aReticleX, aLaneCy + aChevOffset * 0.35f, 0.0f, -1.0f, aChevLen * 0.72f, 5.6f, aRetInner, aRetOuter);

		if (aImminent > 0.02f)
		{
			EmitTwinkleStar4(addBatch, aReticleX, aLaneCy, 16.0f + 10.0f * aFastStrobe, 3.2f,
				aTimeSec * 4.5f, WithAlpha(Sexy::Color(255, 252, 224, 255), ClampByte(RoundToInt(235.0f * aImminent))));
		}
		addBatch.Flush();
		return;
	}

	// Pure-Graphics clip-safe fallback (zero texture context).
	g->SetDrawMode(Sexy::Graphics::DRAWMODE_NORMAL);
	const int aLaneIntX = RoundToInt(kM9LaneLeft);
	const int aLaneIntY = RoundToInt(aLaneTop);
	const int aLaneIntW = RoundToInt(kM9LaneWidth);
	const int aLaneIntH = RoundToInt(aLaneH);
	g->SetColor(WithAlpha(aBandCol, ClampByte(RoundToInt(42.0f + 46.0f * aPulse))));
	g->FillRect(aLaneIntX, aLaneIntY, aLaneIntW, aLaneIntH);
	g->SetColor(WithAlpha(aRailCol, 215));
	g->FillRect(aLaneIntX, aLaneIntY, aLaneIntW, 3);
	g->FillRect(aLaneIntX, aLaneIntY + aLaneIntH - 3, aLaneIntW, 3);
	const int aFillW = RoundToInt(kM9LaneWidth * aProgress);
	if (aFillW > 2)
	{
		g->SetColor(WithAlpha(aHotGold, 225));
		g->FillRect(aLaneIntX + aLaneIntW - aFillW, aLaneIntY + aLaneIntH - 7, aFillW, 5);
	}
	const float aFallbackRx = 90.0f + (28.0f - 90.0f) * aProgress;
	DrawRadiantRing(g, aReticleX, aLaneCy, aFallbackRx, aFallbackRx * 0.42f, aTimeSec * 2.0f,
		WithAlpha(aHotGold, 220), 4, 2.2f);
}

void DrawRaidBossHexAegis(
	Sexy::Graphics* g,
	float theCenterX,
	float theCenterY,
	float theRadius,
	float theShieldFrac,
	int thePhase,
	int theTickCs,
	bool theExposed)
{
	if (g == nullptr || !std::isfinite(theCenterX) || !std::isfinite(theCenterY) || !std::isfinite(theRadius) || theRadius <= 1.0f)
		return;
	if (!theExposed && !(theShieldFrac > 0.0f))
		return;

	const float aFrac = std::isfinite(theShieldFrac) ? Clamp01(theShieldFrac) : 0.0f;
	const int aPhase = std::clamp(thePhase, 1, 4);
	const float aPad = theRadius * 1.72f + 18.0f;
	if (!RectIntersectsClip(g, theCenterX - aPad, theCenterY - aPad, aPad * 2.0f, aPad * 2.0f))
		return;

	const float aTimeSec = TickCsToSec(theTickCs);
	Sexy::Color aPrimary;
	Sexy::Color aEdge;
	Sexy::Color aDeep;
	Sexy::Color aInk;
	GetRaidBossAegisPalette(aPhase, aPrimary, aEdge, aDeep, aInk);

	Sexy::GraphicsStateGuard aGuard(*g);
	g->SetColorizeImages(false);
	g->SetLinearBlend(true);

	Sexy::Image* white = GetActiveWhiteTex();
	Sexy::Image* glow = GetActiveGlowTex();

	// -----------------------------------------------------------------------
	// Exposed Shatter Aura (cracked gold-white flashing vulnerability window)
	// -----------------------------------------------------------------------
	if (theExposed)
	{
		const float aStrobe = 0.5f + 0.5f * std::sin(aTimeSec * 21.0f);
		const float aDrift = 0.14f + 0.08f * std::sin(aTimeSec * 6.5f);
		const Sexy::Color aGold(255, 224, 96, 255);
		const Sexy::Color aHotWhite(255, 252, 232, 255);
		const Sexy::Color aBreakTint = LerpColor(aGold, aHotWhite, 0.35f + 0.65f * aStrobe);
		const Sexy::Color aBronzeInk(68, 38, 8, 240);

		if (white != nullptr)
		{
			if (glow != nullptr)
			{
				g->SetDrawMode(Sexy::Graphics::DRAWMODE_ADDITIVE);
				TriBatcher glowBatch(g, glow);
				glowBatch.AddGlowSprite(theCenterX, theCenterY,
					theRadius * (1.38f + 0.20f * aStrobe), theRadius * (1.32f + 0.20f * aStrobe),
					PackTriColor(WithAlpha(aGold, ClampByte(RoundToInt(74.0f + 78.0f * aStrobe)))));
				glowBatch.Flush();
			}

			// 6 drifting shattered hex-shard plates with comic ink borders.
			g->SetDrawMode(Sexy::Graphics::DRAWMODE_NORMAL);
			TriBatcher shardBatch(g, white);
			const float aShardBaseRot = aTimeSec * 0.65f;
			for (int i = 0; i < 6; ++i)
			{
				const float aAng = aShardBaseRot + static_cast<float>(i) * (kTwoPi / 6.0f);
				const float aDist = theRadius * (0.94f + aDrift + 0.05f * std::sin(aTimeSec * 8.0f + static_cast<float>(i) * 1.4f));
				const float sx = theCenterX + std::cos(aAng) * aDist;
				const float sy = theCenterY + std::sin(aAng) * aDist;
				const float sRot = aAng + 0.45f + std::sin(aTimeSec * 4.2f + static_cast<float>(i)) * 0.22f;
				EmitHexShardPlate(shardBatch, sx, sy, theRadius * 0.22f, sRot,
					WithAlpha(LerpColor(aGold, aHotWhite, 0.5f * aStrobe), ClampByte(RoundToInt(185.0f + 60.0f * aStrobe))),
					WithAlpha(LerpColor(aPrimary, aGold, 0.58f), 190),
					aBronzeInk, 1.15f);
			}
			shardBatch.Flush();

			// Radiating jagged gold-white shatter lightning cracks & orbiting break stars.
			g->SetDrawMode(Sexy::Graphics::DRAWMODE_ADDITIVE);
			TriBatcher crackBatch(g, white);
			EmitEllipseRibbon(crackBatch, theCenterX, theCenterY,
				theRadius * (1.02f + 0.05f * aStrobe), theRadius * (0.98f + 0.05f * aStrobe),
				-aTimeSec * 2.8f, 1.5f + 0.8f * aStrobe, 2.2f,
				WithAlpha(aBreakTint, ClampByte(RoundToInt(175.0f + 70.0f * aStrobe))), 0.48f);

			for (int i = 0; i < 6; ++i)
			{
				const float aAng = -aTimeSec * 1.1f + static_cast<float>(i) * (kTwoPi / 6.0f) + 0.26f;
				const float ca = std::cos(aAng);
				const float sa = std::sin(aAng);
				const float nx = -sa;
				const float ny = ca;
				const float r0 = theRadius * 0.46f;
				const float r1 = theRadius * (0.78f + 0.08f * aStrobe);
				const float r2 = theRadius * (1.18f + 0.14f * aStrobe);
				const float zig = ((i & 1) == 0 ? 1.0f : -1.0f) * theRadius * 0.08f;
				const Sexy::Color cRay = WithAlpha(aBreakTint, ClampByte(RoundToInt(170.0f + 80.0f * aStrobe)));
				EmitSegmentAA(crackBatch, theCenterX + ca * r0, theCenterY + sa * r0,
					theCenterX + ca * r1 + nx * zig, theCenterY + sa * r1 + ny * zig, 1.5f, cRay, cRay);
				EmitSegmentAA(crackBatch, theCenterX + ca * r1 + nx * zig, theCenterY + sa * r1 + ny * zig,
					theCenterX + ca * r2, theCenterY + sa * r2, 1.1f, cRay, ScaleAlpha(cRay, 0.18f));

				EmitTwinkleStar4(crackBatch,
					theCenterX + ca * (theRadius * 1.24f), theCenterY + sa * (theRadius * 1.24f),
					theRadius * (0.14f + 0.06f * aStrobe), theRadius * 0.036f,
					aTimeSec * 3.8f + static_cast<float>(i), WithAlpha(aHotWhite, 235));
			}
			crackBatch.Flush();
			return;
		}

		DrawRadiantRing(g, theCenterX, theCenterY, theRadius * 1.04f, theRadius * 1.00f,
			aTimeSec * 2.5f, WithAlpha(aBreakTint, 220), 6, 2.4f);
		return;
	}

	// -----------------------------------------------------------------------
	// Active Rotating Translucent Hex-Crystal Barrier (scaled to P1-P4 & HP)
	// -----------------------------------------------------------------------
	const float aSpinSpeed = 0.34f + 0.18f * static_cast<float>(aPhase);
	const float aRot = aTimeSec * aSpinSpeed;
	const float aBreath = 0.5f + 0.5f * std::sin(aTimeSec * (3.0f + 1.1f * static_cast<float>(aPhase)));
	const float aVisR = theRadius * (0.86f + 0.14f * aFrac) * (1.0f + 0.025f * aBreath);
	const float aLowWarn = SmoothStep((0.42f - aFrac) / 0.42f);
	const float aEnragePulse = (aPhase == 4) ? (0.5f + 0.5f * std::sin(aTimeSec * 12.0f)) : 0.0f;
	const Sexy::Color aRimCol = LerpColor(aEdge, Sexy::Color(255, 248, 210, 255), aLowWarn * aBreath * 0.55f + aEnragePulse * 0.35f);

	if (white != nullptr)
	{
		// Layer 1: Soft additive phase aura behind the hex crystal shell.
		if (glow != nullptr)
		{
			g->SetDrawMode(Sexy::Graphics::DRAWMODE_ADDITIVE);
			TriBatcher glowBatch(g, glow);
			glowBatch.AddGlowSprite(theCenterX, theCenterY, aVisR * 1.42f, aVisR * 1.38f,
				PackTriColor(WithAlpha(aPrimary, ClampByte(RoundToInt((48.0f + 36.0f * aFrac + 22.0f * aBreath))))));
			glowBatch.Flush();
		}

		// Layer 2: Translucent 7-cell honeycomb crystal barrier & dark bevel rim (NORMAL).
		g->SetDrawMode(Sexy::Graphics::DRAWMODE_NORMAL);
		TriBatcher hexBatch(g, white);

		const int aShellAlpha = ClampByte(RoundToInt(30.0f + 46.0f * aFrac + 14.0f * aBreath));
		EmitRegularHexFill(hexBatch, theCenterX, theCenterY, aVisR, aVisR * 0.96f, aRot,
			WithAlpha(Brighten(aPrimary, 0.18f), ClampByte(RoundToInt(static_cast<float>(aShellAlpha) * 0.42f))),
			WithAlpha(aDeep, aShellAlpha), 3.0f);

		// Center honeycomb cell + 6 outer petal hex cells scaled/dimmed by remaining shield fraction.
		const float aCellR = aVisR * 0.30f;
		const float aCenterLit = SmoothStep(aFrac / 0.16f);
		EmitRegularHexFill(hexBatch, theCenterX, theCenterY, aCellR, aCellR * 0.96f, aRot + kPi / 6.0f,
			WithAlpha(aEdge, ClampByte(RoundToInt(58.0f * aCenterLit))),
			WithAlpha(aPrimary, ClampByte(RoundToInt(74.0f * aCenterLit))), 0.8f);
		EmitRegularHexStroke(hexBatch, theCenterX, theCenterY, aCellR, aCellR * 0.96f, aRot + kPi / 6.0f,
			0.75f, WithAlpha(aRimCol, ClampByte(RoundToInt(70.0f * aCenterLit + 20.0f))));

		for (int i = 0; i < 6; ++i)
		{
			const float aCellFrac = Clamp01(aFrac * 6.0f - static_cast<float>(i));
			if (aCellFrac <= 0.02f)
				continue;
			const float aAng = aRot + static_cast<float>(i) * (kTwoPi / 6.0f) + kPi / 6.0f;
			const float cx = theCenterX + std::cos(aAng) * (aVisR * 0.56f);
			const float cy = theCenterY + std::sin(aAng) * (aVisR * 0.56f) * 0.96f;
			const float glint = 0.65f + 0.35f * std::cos(aAng - aTimeSec * 2.2f);
			const float rCell = aCellR * (0.76f + 0.24f * aCellFrac);
			EmitRegularHexFill(hexBatch, cx, cy, rCell, rCell * 0.96f, aRot,
				WithAlpha(LerpColor(aPrimary, aEdge, 0.55f * glint), ClampByte(RoundToInt(42.0f + 56.0f * aCellFrac * glint))),
				WithAlpha(aDeep, ClampByte(RoundToInt(58.0f * aCellFrac))), 0.8f);
			EmitRegularHexStroke(hexBatch, cx, cy, rCell, rCell * 0.96f, aRot,
				0.72f, WithAlpha(aRimCol, ClampByte(RoundToInt(95.0f * aCellFrac))));
		}

		// High-contrast dark ink silhouette framing the rotating hex shell.
		EmitRegularHexStroke(hexBatch, theCenterX, theCenterY, aVisR + 1.8f, (aVisR + 1.8f) * 0.96f, aRot,
			2.1f, WithAlpha(aInk, ClampByte(RoundToInt(175.0f + 55.0f * aFrac))));

		// Faint dark ghost track for outer 6-segment shield HP gauge.
		const float aGaugeR = aVisR * 1.14f;
		const float aGaugeRot = -aRot * 0.55f;
		for (int i = 0; i < 6; ++i)
		{
			EmitHexSideGaugeSegment(hexBatch, theCenterX, theCenterY, aGaugeR, aGaugeRot, i, 1.0f,
				1.9f, WithAlpha(aInk, 128), WithAlpha(aInk, 128));
		}

		// Low-shield crack ink shadows (< 50% finite shield remaining).
		if (aFrac < 0.50f)
		{
			const int aCrackCount = (aFrac < 0.25f) ? 4 : 2;
			for (int c = 0; c < aCrackCount; ++c)
			{
				const float cAng = aRot + static_cast<float>(c) * (kTwoPi / static_cast<float>(aCrackCount)) + 0.4f;
				const float ca = std::cos(cAng), sa = std::sin(cAng);
				const float nx = -sa, ny = ca;
				const float p0x = theCenterX + ca * (aVisR * 0.18f), p0y = theCenterY + sa * (aVisR * 0.18f);
				const float p1x = theCenterX + ca * (aVisR * 0.54f) + nx * 6.5f, p1y = theCenterY + sa * (aVisR * 0.54f) + ny * 6.5f;
				const float p2x = theCenterX + ca * (aVisR * 0.94f) - nx * 4.5f, p2y = theCenterY + sa * (aVisR * 0.94f) - ny * 4.5f;
				EmitSegmentAA(hexBatch, p0x, p0y, p1x, p1y, 1.65f, WithAlpha(aInk, 210), WithAlpha(aInk, 210));
				EmitSegmentAA(hexBatch, p1x, p1y, p2x, p2y, 1.25f, WithAlpha(aInk, 210), WithAlpha(aInk, 180));
			}
		}
		hexBatch.Flush();

		// Layer 3: Additive specular hex bevel, glowing HP segments, orbital diamond pylons & fracture glow.
		g->SetDrawMode(Sexy::Graphics::DRAWMODE_ADDITIVE);
		TriBatcher addBatch(g, white);

		EmitRegularHexStroke(addBatch, theCenterX, theCenterY, aVisR, aVisR * 0.96f, aRot,
			1.45f + 0.55f * aEnragePulse, WithAlpha(aRimCol, ClampByte(RoundToInt(180.0f + 65.0f * aBreath))));
		EmitRegularHexStroke(addBatch, theCenterX, theCenterY, aVisR * 0.88f, aVisR * 0.84f, aRot,
			0.75f, WithAlpha(aPrimary, ClampByte(RoundToInt(110.0f + 60.0f * aFrac))));

		// Live diegetic 6-side shield HP bar around the Boss.
		for (int i = 0; i < 6; ++i)
		{
			const float segFrac = Clamp01(aFrac * 6.0f - static_cast<float>(i));
			if (segFrac > 0.01f)
			{
				EmitHexSideGaugeSegment(addBatch, theCenterX, theCenterY, aGaugeR, aGaugeRot, i, segFrac,
					1.35f + 0.35f * aEnragePulse,
					WithAlpha(aPrimary, 232), WithAlpha(aRimCol, 248));
			}
		}

		// 6 orbiting crystal diamond pylons on the main hexagon vertices.
		for (int i = 0; i < 6; ++i)
		{
			const float aAng = aRot + static_cast<float>(i) * (kTwoPi / 6.0f);
			const float vx = theCenterX + std::cos(aAng) * aVisR;
			const float vy = theCenterY + std::sin(aAng) * (aVisR * 0.96f);
			const bool aLit = (static_cast<float>(i) / 6.0f) < aFrac;
			const float sz = aLit ? (5.2f + 1.4f * aBreath) : 3.0f;
			EmitDiamond(addBatch, vx, vy, sz * 0.68f, sz * 1.12f, aAng + kHalfPi,
				WithAlpha(aLit ? aRimCol : aDeep, aLit ? 236 : 95));
		}

		// Glowing fracture seams intensify white-gold when shield nears breaking.
		if (aFrac < 0.50f)
		{
			const int aCrackCount = (aFrac < 0.25f) ? 4 : 2;
			const Sexy::Color aCrackGlow = WithAlpha(
				LerpColor(Sexy::Color(255, 224, 112, 255), Sexy::Color(255, 255, 242, 255), aBreath),
				ClampByte(RoundToInt(175.0f + 80.0f * aLowWarn)));
			for (int c = 0; c < aCrackCount; ++c)
			{
				const float cAng = aRot + static_cast<float>(c) * (kTwoPi / static_cast<float>(aCrackCount)) + 0.4f;
				const float ca = std::cos(cAng), sa = std::sin(cAng);
				const float nx = -sa, ny = ca;
				const float p0x = theCenterX + ca * (aVisR * 0.18f), p0y = theCenterY + sa * (aVisR * 0.18f);
				const float p1x = theCenterX + ca * (aVisR * 0.54f) + nx * 6.5f, p1y = theCenterY + sa * (aVisR * 0.54f) + ny * 6.5f;
				const float p2x = theCenterX + ca * (aVisR * 0.94f) - nx * 4.5f, p2y = theCenterY + sa * (aVisR * 0.94f) - ny * 4.5f;
				EmitSegmentAA(addBatch, p0x, p0y, p1x, p1y, 0.85f + 0.45f * aLowWarn, aCrackGlow, aCrackGlow);
				EmitSegmentAA(addBatch, p1x, p1y, p2x, p2y, 0.65f + 0.35f * aLowWarn, aCrackGlow, ScaleAlpha(aCrackGlow, 0.5f));
			}
		}
		addBatch.Flush();
		return;
	}

	// Pure-Graphics clip-safe fallback.
	DrawRadiantRing(g, theCenterX, theCenterY, aVisR, aVisR * 0.96f, aRot,
		WithAlpha(aPrimary, ClampByte(RoundToInt(140.0f + 90.0f * aFrac))), 6, 2.2f);
	DrawRadiantRing(g, theCenterX, theCenterY, aVisR * 1.12f, aVisR * 1.08f, -aRot * 0.6f,
		WithAlpha(aRimCol, ClampByte(RoundToInt(110.0f + 80.0f * aFrac))), 0, 1.4f);
}

void SpawnSlamShockwave(float theX, float theY, int theRow)
{
	VfxManager* aVfx = gActiveVfxHead;
	if (aVfx == nullptr)
		return;

	float aLaneTop = 0.0f;
	float aLaneH = 0.0f;
	float aLaneCy = 0.0f;
	ComputeTelegraphLaneBounds(theRow, aLaneTop, aLaneH, aLaneCy);

	const float aX = std::isfinite(theX) ? std::clamp(theX, 60.0f, 790.0f) : 640.0f;
	const float aImpactY = (std::isfinite(theY) && theY > 10.0f) ? theY : aLaneCy;
	const float aRippleY = (std::abs(aImpactY - aLaneCy) < 60.0f) ? aImpactY : aLaneCy;
	const float aSeed = static_cast<float>(std::clamp(theRow, 0, 5)) * 0.91f + aX * 0.017f;

	const Sexy::Color aCrimson(246, 56, 48, 255);
	const Sexy::Color aAmber(255, 178, 56, 255);
	const Sexy::Color aHotGold(255, 240, 168, 255);

	// Bounded impact rings (4 / MAX_RINGS=32): crater blast + 2 down-lane ripples moving leftward.
	aVfx->PushRing({ aX, aImpactY + 6.0f, 16.0f, 138.0f, 0.44f, 0, 38, aCrimson, true });
	aVfx->PushRing({ aX, aImpactY + 6.0f, 10.0f, 78.0f, 0.48f, 0, 22, aHotGold, false });
	const float aRip1X = std::max(kM9LaneLeft + 90.0f, aX - 145.0f);
	const float aRip2X = std::max(kM9LaneLeft + 46.0f, aX - 310.0f);
	aVfx->PushRing({ aRip1X, aRippleY + 6.0f, 12.0f, 102.0f, 0.40f, 0, 32, aAmber, false });
	aVfx->PushRing({ aRip2X, aRippleY + 6.0f, 10.0f, 84.0f, 0.36f, 0, 28, aCrimson, false });

	// 1 fiery impact pillar + 1 brief crimson edge vignette wash.
	aVfx->PushPillar({ aX, aImpactY + 10.0f, 54.0f, 195.0f, 0, 30, aAmber });
	aVfx->PushWash({ 0, 22, WithAlpha(aCrimson, 44), 1 });

	// 18 deterministic shockwave particles (zero RNG).
	for (int i = 0; i < 8; ++i)
	{
		const float aAng = kPi + (static_cast<float>(i) / 7.0f - 0.5f) * 1.48f; // sweeping leftward cone
		const float aSpd = 4.2f + 0.72f * static_cast<float>(i % 3);
		SparkParticle p{};
		p.mX = aX + std::cos(aAng) * 14.0f;
		p.mY = aImpactY + std::sin(aAng) * 8.0f;
		p.mVx = std::cos(aAng) * aSpd;
		p.mVy = std::sin(aAng) * aSpd * 0.52f - 0.85f;
		p.mSize = 4.8f + 0.8f * static_cast<float>(i & 1);
		p.mAngle = aAng;
		p.mSpin = 0.0f;
		p.mAge = 0;
		p.mDuration = 22 + (i & 1) * 7;
		p.mColor = ((i & 1) == 0) ? aHotGold : aAmber;
		p.mShape = 4; // velocity spark streak
		aVfx->PushParticle(p);
	}
	for (int i = 0; i < 6; ++i)
	{
		const float aAng = static_cast<float>(i) * kGoldenAngle + aSeed;
		const float aSpd = 2.6f + 0.65f * static_cast<float>(i % 3);
		SparkParticle p{};
		p.mX = aX + std::cos(aAng) * 10.0f;
		p.mY = aImpactY + std::sin(aAng) * 6.0f;
		p.mVx = std::cos(aAng) * aSpd;
		p.mVy = std::sin(aAng) * aSpd * 0.58f - 1.1f;
		p.mSize = 5.4f + 0.9f * static_cast<float>(i & 1);
		p.mAngle = aAng;
		p.mSpin = ((i & 1) == 0) ? 0.11f : -0.09f;
		p.mAge = 0;
		p.mDuration = 28 + (i % 3) * 5;
		p.mColor = (i % 3 == 0) ? aCrimson : aAmber;
		p.mShape = 0; // basalt/amber shard diamond
		aVfx->PushParticle(p);
	}
	for (int i = 0; i < 4; ++i)
	{
		const float aOff = (static_cast<float>(i) - 1.5f) * 28.0f;
		SparkParticle p{};
		p.mX = aX + aOff;
		p.mY = aImpactY + 4.0f;
		p.mVx = -1.4f + 0.45f * static_cast<float>(i);
		p.mVy = -0.35f - 0.12f * static_cast<float>(i & 1);
		p.mSize = 16.0f + 3.5f * static_cast<float>(i & 1);
		p.mAngle = 0.0f;
		p.mSpin = 0.0f;
		p.mAge = 0;
		p.mDuration = 24 + i * 3;
		p.mColor = LerpColor(aAmber, aCrimson, static_cast<float>(i) / 3.0f);
		p.mShape = 5; // soft blast puff
		aVfx->PushParticle(p);
	}

	aVfx->TriggerImpactFx(8, 18, 5.5f, MakeColor(255, 134, 54, 72));
}

void SpawnGardenResonanceWave(float theX, float theY, int theTier)
{
	VfxManager* aVfx = gActiveVfxHead;
	if (aVfx == nullptr)
		return;

	const int aTier = std::clamp(theTier, 1, 5);
	const float aX = std::isfinite(theX) ? theX : static_cast<float>(BOARD_WIDTH) * 0.5f;
	const float aY = std::isfinite(theY) ? theY : static_cast<float>(BOARD_HEIGHT) * 0.5f;
	const float aFt = static_cast<float>(aTier);
	const float aSeed = aFt * 1.13f + aX * 0.013f + aY * 0.019f;

	Sexy::Color aPrimary;
	Sexy::Color aSecondary;
	Sexy::Color aCore;
	GetGardenResonancePalette(aTier, aPrimary, aSecondary, aCore);

	// Bounded concentric resonance rings (2..3 / MAX_RINGS=32).
	aVfx->PushRing({ aX, aY + 10.0f, 16.0f, 128.0f + 26.0f * aFt, 0.48f, 0, 44 + aTier * 4, aPrimary, true });
	aVfx->PushRing({ aX, aY + 10.0f, 10.0f, 88.0f + 18.0f * aFt, 0.52f, 0, 34 + aTier * 3, aSecondary, false });
	if (aTier >= 3)
		aVfx->PushRing({ aX, aY + 10.0f, 24.0f, 220.0f + 22.0f * aFt, 0.42f, 0, 58, aCore, false });

	if (aTier >= 2)
	{
		aVfx->PushPillar({ aX, aY + 12.0f, 40.0f + 8.0f * aFt, 168.0f + 24.0f * aFt, 0, 38 + aTier * 3, Brighten(aPrimary, 0.25f) });
		aVfx->PushWash({ 0, 30 + aTier * 4, WithAlpha(LerpColor(aPrimary, aSecondary, 0.4f), ClampByte(32 + aTier * 5)), 2 });
		aVfx->TriggerImpactFx(5 + aTier, 6, 1.5f + 0.5f * aFt, WithAlpha(aPrimary, 46));
	}

	// 10 + 4*tier deterministic botanical petals, twinkling stars, and dew puffs (max 30 / MAX_PARTICLES=256).
	const int aCount = 10 + aTier * 4;
	for (int i = 0; i < aCount; ++i)
	{
		const float aAng = static_cast<float>(i) * kGoldenAngle + aSeed;
		const float aSpd = 1.6f + 0.36f * static_cast<float>(i % 4) + 0.22f * aFt;
		uint8_t aShape = 2; // fluttering botanical petal
		Sexy::Color aCol = aPrimary;
		float aSz = 4.8f + 0.35f * aFt;
		int aDur = 36 + (i % 3) * 7;

		if (i % 5 == 0)
		{
			aShape = 5; // soft glowing pollen puff
			aCol = aCore;
			aSz = 10.5f + 1.2f * aFt;
			aDur = 24 + (i % 2) * 6;
		}
		else if (i % 3 == 0)
		{
			aShape = 1; // 4-point twinkling resonance star
			aCol = aSecondary;
			aSz = 5.2f + 0.45f * aFt;
		}
		else if (aTier >= 4 && (i % 4 == 1))
		{
			aShape = 0; // astral prism diamond
			aCol = aCore;
			aSz = 4.8f + 0.3f * aFt;
		}

		SparkParticle p{};
		p.mX = aX + std::cos(aAng) * 12.0f;
		p.mY = aY + std::sin(aAng) * 7.0f;
		p.mVx = std::cos(aAng) * aSpd;
		p.mVy = std::sin(aAng) * aSpd * 0.54f - (aShape == 1 ? 0.65f : 0.38f);
		p.mSize = aSz;
		p.mAngle = aAng;
		p.mSpin = ((i & 1) == 0 ? 0.08f : -0.07f);
		p.mAge = 0;
		p.mDuration = aDur;
		p.mColor = aCol;
		p.mShape = aShape;
		aVfx->PushParticle(p);
	}
}

// ============================================================================
// v2.0 Clean-Room 5-Fusion Card, Sprite & Tailored Attack VFX
// ============================================================================

namespace
{

Sexy::MemoryImage* GetOrLoadV2FusionCard(LevelingSystem::PlantFusionType theFusion)
{
	const int aIdx = GetV2FusionIndex(theFusion);
	if (aIdx < 0)
		return nullptr;
	if (gActiveVfxHead != nullptr)
		return gActiveVfxHead->EnsureV2FusionCard(theFusion);
	return EnsureStandaloneV2Card(aIdx);
}

} // namespace

Sexy::MemoryImage* GetV2FusionSpriteImage(LevelingSystem::PlantFusionType theFusion)
{
	const int aIdx = GetV2FusionIndex(theFusion);
	if (aIdx < 0)
		return nullptr;
	if (gActiveVfxHead != nullptr)
		return gActiveVfxHead->EnsureV2FusionSprite(theFusion);
	return EnsureStandaloneV2Sprite(aIdx);
}

Sexy::MemoryImage* GetV2BoneImage(LevelingSystem::PlantFusionType theFusion, int thePartIndex)
{
	const int aGlobalSlot = GetV2BoneGlobalSlot(GetV2FusionIndex(theFusion), thePartIndex);
	if (aGlobalSlot < 0)
		return nullptr;
	if (gActiveVfxHead != nullptr)
		return gActiveVfxHead->EnsureV2BoneImage(theFusion, thePartIndex);
	return EnsureStandaloneV2Bone(aGlobalSlot);
}

namespace
{

constexpr float kV2SpriteFootV = 151.0f / 160.0f;

// Soft elliptical mist puff via Glow image (uses normal alpha blend for readable mist over bright grass).
void DrawSoftMistPuff(
	Sexy::Graphics* g,
	Sexy::Image* theGlowTex,
	float theCx,
	float theCy,
	float theRx,
	float theRy,
	const Sexy::Color& theCol)
{
	if (theGlowTex == nullptr || theRx <= 0.6f || theRy <= 0.6f || theCol.mAlpha <= 2)
		return;
	const float aW = theRx * 2.0f;
	const float aH = theRy * 2.0f;
	if (!RectIntersectsClip(g, theCx - theRx, theCy - theRy, aW, aH))
		return;
	const Sexy::Rect aDst(
		RoundToInt(theCx - theRx),
		RoundToInt(theCy - theRy),
		std::max(1, RoundToInt(aW)),
		std::max(1, RoundToInt(aH)));
	const Sexy::Rect aSrc(0, 0, theGlowTex->GetWidth(), theGlowTex->GetHeight());
	g->SetColor(theCol);
	g->DrawImage(theGlowTex, aDst, aSrc);
}

// Smooth tapered butter-droplet polygon for Butter Gloom bursts.
void EmitButterDroplet(
	TriBatcher& batch,
	float theCx,
	float theCy,
	float theSize,
	float theAngleRad,
	const Sexy::Color& theFill,
	const Sexy::Color& theHighlight)
{
	const float ca = std::cos(theAngleRad);
	const float sa = std::sin(theAngleRad);
	auto rot = [theCx, theCy, ca, sa](float lx, float ly, float& ox, float& oy) noexcept {
		ox = theCx + lx * ca - ly * sa;
		oy = theCy + lx * sa + ly * ca;
	};

	float xTip, yTip, xR1, yR1, xR2, yR2, xBot, yBot, xL2, yL2, xL1, yL1;
	rot(0.0f, -theSize * 1.15f, xTip, yTip);
	rot(theSize * 0.56f, -theSize * 0.12f, xR1, yR1);
	rot(theSize * 0.64f, theSize * 0.45f, xR2, yR2);
	rot(0.0f, theSize * 0.88f, xBot, yBot);
	rot(-theSize * 0.64f, theSize * 0.45f, xL2, yL2);
	rot(-theSize * 0.56f, -theSize * 0.12f, xL1, yL1);

	const uint32_t cCore = PackTriColor(Brighten(theFill, 0.18f));
	const uint32_t cEdge = PackTriColor(Deepen(theFill, 0.14f));
	const uint32_t cHi = PackTriColor(theHighlight);
	batch.AddTriFlat(theCx, theCy, cCore, xTip, yTip, cHi, xR1, yR1, cEdge);
	batch.AddTriFlat(theCx, theCy, cCore, xR1, yR1, cEdge, xR2, yR2, cEdge);
	batch.AddTriFlat(theCx, theCy, cCore, xR2, yR2, cEdge, xBot, yBot, cEdge);
	batch.AddTriFlat(theCx, theCy, cCore, xBot, yBot, cEdge, xL2, yL2, cEdge);
	batch.AddTriFlat(theCx, theCy, cCore, xL2, yL2, cEdge, xL1, yL1, cHi);
	batch.AddTriFlat(theCx, theCy, cCore, xL1, yL1, cHi, xTip, yTip, cHi);
}

// Compact rounded butter pat for Butter Gloom butter-burst volleys.
void EmitMiniButterPat(
	TriBatcher& batch,
	float theCx,
	float theCy,
	float theSize,
	float theAngleRad,
	float theAlpha01)
{
	const float ca = std::cos(theAngleRad);
	const float sa = std::sin(theAngleRad);
	auto rot = [theCx, theCy, ca, sa](float lx, float ly, float& ox, float& oy) noexcept {
		ox = theCx + lx * ca - ly * sa;
		oy = theCy + lx * sa + ly * ca;
	};

	const float hw = theSize;
	const float hh = theSize * 0.68f;
	float x0, y0, x1, y1, x2, y2, x3, y3;
	rot(-hw, -hh, x0, y0);
	rot( hw, -hh, x1, y1);
	rot( hw,  hh, x2, y2);
	rot(-hw,  hh, x3, y3);

	const int a = ClampByte(RoundToInt(235.0f * theAlpha01));
	const uint32_t cOut = PackTriColor(MakeColor(122, 74, 18, a));
	const uint32_t cTop = PackTriColor(MakeColor(255, 240, 152, a));
	const uint32_t cBot = PackTriColor(MakeColor(242, 188, 52, a));

	float o0x, o0y, o1x, o1y, o2x, o2y, o3x, o3y;
	rot(-hw - 1.1f, -hh - 1.1f, o0x, o0y);
	rot( hw + 1.1f, -hh - 1.1f, o1x, o1y);
	rot( hw + 1.1f,  hh + 1.1f, o2x, o2y);
	rot(-hw - 1.1f,  hh + 1.1f, o3x, o3y);
	batch.AddQuadFlat(o0x, o0y, cOut, o1x, o1y, cOut, o2x, o2y, cOut, o3x, o3y, cOut);
	batch.AddQuadFlat(x0, y0, cTop, x1, y1, cTop, x2, y2, cBot, x3, y3, cBot);
}

void DrawIceFumeAttackVfx(Sexy::Graphics* g, const Plant* thePlant, float theTimeSec)
{
	const int aShoot = thePlant->mShootingCounter;
	Sexy::Image* aGlow = GetActiveGlowTex();
	Sexy::Image* aWhite = GetActiveWhiteTex();
	const float aPhaseSeed = static_cast<float>(thePlant->mPlantCol * 7 + thePlant->mRow * 11) * 0.53f;

	// Subtle idle cold-breath puff from frosty snout (charming, low clutter).
	if (aShoot <= 0)
	{
		if (thePlant->mIsAsleep || aGlow == nullptr)
			return;
		const float aCycle = std::fmod(theTimeSec + aPhaseSeed, 2.4f);
		if (aCycle > 0.72f)
			return;
		const float t = aCycle / 0.72f;
		const float aEnv = std::sin(t * kPi);
		Sexy::GraphicsStateGuard aGuard(*g);
		g->SetDrawMode(Sexy::Graphics::DRAWMODE_NORMAL);
		g->SetColorizeImages(true);
		g->SetLinearBlend(true);
		const float aPx = 76.0f + 16.0f * EaseOutCubic(t);
		const float aPy = 30.0f - 4.0f * t + std::sin(t * kPi * 1.5f) * 1.8f;
		DrawSoftMistPuff(g, aGlow, aPx, aPy, 5.0f + 5.5f * t, 4.0f + 3.8f * t,
			MakeColor(220, 246, 255, ClampByte(RoundToInt(48.0f * aEnv))));
		return;
	}

	// Active spray window centered on vanilla PARTICLE_FUMECLOUD spawn at mShootingCounter == 15.
	if (aShoot > 24 || aShoot < 1)
		return;

	const float aReach = (thePlant->mPlantLevel >= 5) ? 430.0f : 390.0f;
	if (!RectIntersectsClip(g, 56.0f, -18.0f, aReach + 48.0f, 112.0f))
		return;

	const float aRawT = static_cast<float>(24 - aShoot) / 23.0f;
	const float aRise = SmoothStep(aRawT / 0.24f);
	const float aFade = (aRawT < 0.56f) ? 1.0f : (1.0f - SmoothStep((aRawT - 0.56f) / 0.44f));
	const float aEnv = aRise * aFade;
	if (aEnv <= 0.02f)
		return;

	const float aCurLen = aReach * (0.30f + 0.70f * EaseOutCubic(std::min(1.0f, aRawT * 1.25f)));
	const float aNozzleX = 76.0f;
	const float aNozzleY = 30.0f;

	Sexy::GraphicsStateGuard aGuard(*g);
	g->SetLinearBlend(true);

	// Layer 1: Feathered volumetric pale-cyan frost cone (readable over bright green lawn;
	// uses RectIntersectsClip so columns 4..8 near the right edge NEVER drop the spray!).
	if (aWhite != nullptr && RectIntersectsClip(g, aNozzleX - 4.0f, aNozzleY - 42.0f, aCurLen + 20.0f, 84.0f))
	{
		g->SetDrawMode(Sexy::Graphics::DRAWMODE_NORMAL);
		g->SetColorizeImages(false);
		TriBatcher aBatch(g, aWhite);

		constexpr int kSegs = 5;
		const Sexy::Color aCoreCol(182, 236, 255, 255);
		const Sexy::Color aMidCol(96, 198, 244, 255);
		for (int i = 0; i < kSegs; ++i)
		{
			const float u0 = static_cast<float>(i) / static_cast<float>(kSegs);
			const float u1 = static_cast<float>(i + 1) / static_cast<float>(kSegs);
			const float x0 = aNozzleX + aCurLen * u0;
			const float x1 = aNozzleX + aCurLen * u1;
			const float hw0 = 9.0f + 26.0f * u0;
			const float hw1 = 9.0f + 26.0f * u1;
			const float sway0 = std::sin(u0 * 4.5f - theTimeSec * 9.0f) * 2.5f * u0;
			const float sway1 = std::sin(u1 * 4.5f - theTimeSec * 9.0f) * 2.5f * u1;
			const float a0 = (1.0f - u0 * 0.85f) * aEnv;
			const float a1 = (1.0f - u1 * 0.85f) * aEnv;
			const uint32_t cC0 = PackTriColor(WithAlpha(aCoreCol, ClampByte(RoundToInt(64.0f * a0))));
			const uint32_t cC1 = PackTriColor(WithAlpha(aCoreCol, ClampByte(RoundToInt(64.0f * a1))));
			const uint32_t cE0 = PackTriColorZeroAlpha(aMidCol);
			const uint32_t cE1 = PackTriColorZeroAlpha(aMidCol);

			aBatch.AddQuadFlat(x0, aNozzleY + sway0 - hw0, cE0, x1, aNozzleY + sway1 - hw1, cE1,
				x1, aNozzleY + sway1, cC1, x0, aNozzleY + sway0, cC0);
			aBatch.AddQuadFlat(x0, aNozzleY + sway0, cC0, x1, aNozzleY + sway1, cC1,
				x1, aNozzleY + sway1 + hw1, cE1, x0, aNozzleY + sway0 + hw0, cE0);
		}
		aBatch.Flush();
	}

	// Layer 2: Soft billowing pale-cyan mist puffs marching rightward.
	if (aGlow != nullptr)
	{
		g->SetDrawMode(Sexy::Graphics::DRAWMODE_NORMAL);
		g->SetColorizeImages(true);
		constexpr int kPuffs = 7;
		for (int i = 0; i < kPuffs; ++i)
		{
			const float fi = static_cast<float>(i);
			const float aLocal = std::clamp(aRawT * 1.42f - fi * 0.08f, 0.0f, 1.0f);
			if (aLocal <= 0.01f || aLocal >= 0.99f)
				continue;
			const float aPuffEnv = std::sin(aLocal * kPi);
			const float aDist = 14.0f + (aReach - 28.0f) * (0.14f + 0.86f * EaseOutCubic(aLocal)) * (0.72f + 0.045f * fi);
			const float aSpread = ((i % 2 == 0) ? 1.0f : -1.0f) * (4.0f + fi * 2.1f) * aLocal;
			const float aPx = aNozzleX + aDist;
			const float aPy = aNozzleY + aSpread + std::sin(theTimeSec * 8.0f + fi * 1.7f) * 3.0f;
			const float aRx = (12.0f + fi * 2.2f) * (0.65f + 0.65f * aLocal);
			const float aRy = (9.0f + fi * 1.6f) * (0.60f + 0.58f * aLocal);
			const Sexy::Color aCol = (i % 2 == 0)
				? MakeColor(218, 246, 255, ClampByte(RoundToInt(98.0f * aPuffEnv)))
				: MakeColor(102, 206, 248, ClampByte(RoundToInt(84.0f * aPuffEnv)));
			DrawSoftMistPuff(g, aGlow, aPx, aPy, aRx, aRy, aCol);
		}
	}

	// Layer 3: Tiny additive 6-point ice crystals & sparkle glints inside the cone.
	if (aWhite != nullptr && RectIntersectsClip(g, aNozzleX - 10.0f, aNozzleY - 46.0f, aCurLen + 28.0f, 92.0f))
	{
		g->SetDrawMode(Sexy::Graphics::DRAWMODE_ADDITIVE);
		g->SetColorizeImages(false);
		TriBatcher aBatch(g, aWhite);
		constexpr int kCrystals = 8;
		for (int i = 0; i < kCrystals; ++i)
		{
			const float fi = static_cast<float>(i);
			const float aLocal = std::clamp(aRawT * 1.38f - fi * 0.06f, 0.0f, 1.0f);
			if (aLocal <= 0.02f || aLocal >= 0.98f)
				continue;
			const float aE = std::sin(aLocal * kPi);
			const float aDist = 18.0f + aCurLen * (0.18f + 0.78f * aLocal) * (0.78f + 0.06f * static_cast<float>(i % 4));
			const float aYOff = (std::sin(fi * 2.39996f + aPhaseSeed) * 18.0f) * (0.35f + 0.65f * aLocal);
			const float aCx = aNozzleX + aDist;
			const float aCy = aNozzleY + aYOff;
			const int aAlpha = ClampByte(RoundToInt(205.0f * aE));
			if (i % 2 == 0)
				EmitSnowflake(aBatch, aCx, aCy, 3.8f + 1.4f * static_cast<float>(i % 3), theTimeSec * 2.8f + fi, MakeColor(220, 250, 255, aAlpha));
			else
				EmitDiamond(aBatch, aCx, aCy, 3.2f, 2.2f, theTimeSec * 4.0f + fi, MakeColor(148, 232, 255, aAlpha));
		}
		aBatch.Flush();
	}
}

void DrawRadialGloomBurstVfx(Sexy::Graphics* g, const Plant* thePlant, bool theIsButter, float theTimeSec)
{
	const int aShoot = thePlant->mShootingCounter;
	if (aShoot <= 0 || aShoot > 142 || aShoot < 16)
		return;
	if (!RectIntersectsClip(g, -110.0f, -66.0f, 300.0f, 212.0f))
		return;

	Sexy::Image* aGlow = GetActiveGlowTex();
	Sexy::Image* aWhite = GetActiveWhiteTex();
	const float aCx = 40.0f;
	const float aCy = 37.0f;
	const float aPhaseSeed = static_cast<float>(thePlant->mPlantCol * 13 + thePlant->mRow * 5) * 0.61f;
	const bool aExtraButterVolley = theIsButter && (
		thePlant->mState == PlantState::STATE_KERNELPULT_BUTTER ||
		(thePlant->mVolleyCounter > 0 && (thePlant->mVolleyCounter % 3 == 0)));

	// Matches exact vanilla Plant.cpp Gloom-shroom 4-beat cloud puffs (136, 108, 80, 52).
	static constexpr int kBeatStarts[4] = { 136, 108, 80, 52 };
	constexpr float kBeatWindow = 36.0f;

	Sexy::GraphicsStateGuard aGuard(*g);
	g->SetLinearBlend(true);

	// Layer 1: Expanding translucent 3x3 mist rings (normal blend; RectIntersectsClip so edge tiles never drop!).
	if (aWhite != nullptr && RectIntersectsClip(g, aCx - 134.0f, aCy - 96.0f, 268.0f, 192.0f))
	{
		g->SetDrawMode(Sexy::Graphics::DRAWMODE_NORMAL);
		g->SetColorizeImages(false);
		TriBatcher aRingBatch(g, aWhite);

		for (int b = 0; b < 4; ++b)
		{
			const float aAge = static_cast<float>(kBeatStarts[b] - aShoot);
			if (aAge < 0.0f || aAge > kBeatWindow)
				continue;
			const float t = aAge / kBeatWindow;
			const float aEnv = SmoothStep(t / 0.16f) * (1.0f - SmoothStep((t - 0.35f) / 0.65f));
			if (aEnv <= 0.02f)
				continue;
			const float aRx = 30.0f + 92.0f * EaseOutCubic(t);
			const float aRy = aRx * 0.68f;
			const Sexy::Color aRingCol = theIsButter
				? MakeColor(246, 200, 74, ClampByte(RoundToInt((aExtraButterVolley ? 74.0f : 58.0f) * aEnv)))
				: MakeColor(112, 212, 250, ClampByte(RoundToInt(66.0f * aEnv)));
			EmitEllipseRibbon(aRingBatch, aCx, aCy + 2.0f, aRx, aRy, theTimeSec * 2.2f + static_cast<float>(b), 3.6f + 3.2f * t, 9.0f, aRingCol, 0.32f);
		}
		aRingBatch.Flush();
	}

	// Find the most recent active beat for directional puffs & shards/droplets.
	int aBestBeat = -1;
	float aBestAge = 999.0f;
	for (int b = 0; b < 4; ++b)
	{
		const float aAge = static_cast<float>(kBeatStarts[b] - aShoot);
		if (aAge >= 0.0f && aAge <= kBeatWindow && aAge < aBestAge)
		{
			aBestAge = aAge;
			aBestBeat = b;
		}
	}
	if (aBestBeat < 0)
		return;

	const float aT = aBestAge / kBeatWindow;
	const float aEnv = SmoothStep(aT / 0.14f) * (1.0f - SmoothStep((aT - 0.32f) / 0.68f));
	if (aEnv <= 0.02f)
		return;

	// Layer 2: 8 soft radial mist puffs clearing the mushroom eyes/butter pat (r >= 28px).
	if (aGlow != nullptr)
	{
		g->SetDrawMode(Sexy::Graphics::DRAWMODE_NORMAL);
		g->SetColorizeImages(true);
		constexpr int kPuffs = 8;
		for (int i = 0; i < kPuffs; ++i)
		{
			const float aAng = (static_cast<float>(i) * kTwoPi) / static_cast<float>(kPuffs) + static_cast<float>(aBestBeat) * 0.24f;
			const float aDist = 32.0f + 78.0f * EaseOutCubic(aT) * ((i & 1) == 0 ? 1.0f : 0.84f);
			const float aPx = aCx + std::cos(aAng) * aDist;
			const float aPy = aCy + std::sin(aAng) * aDist * 0.66f;
			const float aRad = 13.0f + 16.0f * aT;
			const Sexy::Color aCol = theIsButter
				? ((i & 1) == 0
					? MakeColor(248, 204, 78, ClampByte(RoundToInt((aExtraButterVolley ? 82.0f : 64.0f) * aEnv)))
					: MakeColor(255, 242, 184, ClampByte(RoundToInt(60.0f * aEnv))))
				: ((i & 1) == 0
					? MakeColor(102, 208, 250, ClampByte(RoundToInt(74.0f * aEnv)))
					: MakeColor(218, 246, 255, ClampByte(RoundToInt(68.0f * aEnv))));
			DrawSoftMistPuff(g, aGlow, aPx, aPy, aRad * 1.18f, aRad * 0.88f, aCol);
		}
	}

	// Layer 3: Glacial crystal shards / snowflakes OR shimmering golden butter droplets!
	if (aWhite != nullptr && RectIntersectsClip(g, aCx - 134.0f, aCy - 102.0f, 268.0f, 198.0f))
	{
		if (theIsButter)
		{
			g->SetDrawMode(Sexy::Graphics::DRAWMODE_NORMAL);
			g->SetColorizeImages(false);
			TriBatcher aBatch(g, aWhite);
			const int aDrops = aExtraButterVolley ? 10 : 8;
			for (int i = 0; i < aDrops; ++i)
			{
				const float fi = static_cast<float>(i);
				const float aAng = (fi * kTwoPi) / static_cast<float>(aDrops) + static_cast<float>(aBestBeat) * 0.37f + aPhaseSeed * 0.2f;
				const float aArc = 4.0f * aT * (1.0f - aT);
				const float aDist = 30.0f + 82.0f * EaseOutCubic(aT) * (0.82f + 0.12f * static_cast<float>(i % 3));
				const float aDx = aCx + std::cos(aAng) * aDist;
				const float aDy = aCy + std::sin(aAng) * aDist * 0.65f - 18.0f * aArc;
				const int aAlpha = ClampByte(RoundToInt(225.0f * aEnv));
				const Sexy::Color aGold(246, 198, 52, aAlpha);
				const Sexy::Color aCream(255, 248, 200, aAlpha);
				EmitButterDroplet(aBatch, aDx, aDy, 3.6f + 0.8f * static_cast<float>(i & 1), aAng + kHalfPi, aGold, aCream);
			}
			if (aExtraButterVolley)
			{
				for (int i = 0; i < 4; ++i)
				{
					const float aAng = (static_cast<float>(i) * kHalfPi) + 0.65f + static_cast<float>(aBestBeat) * 0.22f;
					const float aArc = 4.0f * aT * (1.0f - aT);
					const float aDist = 28.0f + 76.0f * EaseOutCubic(aT);
					EmitMiniButterPat(aBatch,
						aCx + std::cos(aAng) * aDist,
						aCy + std::sin(aAng) * aDist * 0.66f - 28.0f * aArc,
						4.4f, theTimeSec * 4.5f + static_cast<float>(i), aEnv);
				}
			}
			aBatch.Flush();

			// Crisp shimmering glints on the butter mist.
			g->SetDrawMode(Sexy::Graphics::DRAWMODE_ADDITIVE);
			TriBatcher aGlintBatch(g, aWhite);
			for (int i = 0; i < 4; ++i)
			{
				const float aAng = (static_cast<float>(i) * kHalfPi) + 0.28f + static_cast<float>(aBestBeat) * 0.52f;
				const float aDist = 36.0f + 68.0f * aT;
				EmitTwinkleStar4(aGlintBatch,
					aCx + std::cos(aAng) * aDist,
					aCy + std::sin(aAng) * aDist * 0.62f - 8.0f * aT,
					3.8f, 1.0f, theTimeSec * 5.0f + static_cast<float>(i),
					MakeColor(255, 240, 152, ClampByte(RoundToInt(175.0f * aEnv))));
			}
			aGlintBatch.Flush();
		}
		else
		{
			g->SetDrawMode(Sexy::Graphics::DRAWMODE_ADDITIVE);
			g->SetColorizeImages(false);
			TriBatcher aBatch(g, aWhite);
			constexpr int kShards = 8;
			for (int i = 0; i < kShards; ++i)
			{
				const float fi = static_cast<float>(i);
				const float aAng = (fi * kTwoPi) / static_cast<float>(kShards) + static_cast<float>(aBestBeat) * 0.41f + aPhaseSeed * 0.15f;
				const float aDist = 32.0f + 84.0f * EaseOutCubic(aT) * (0.85f + 0.12f * static_cast<float>(i % 2));
				const float aSx = aCx + std::cos(aAng) * aDist;
				const float aSy = aCy + std::sin(aAng) * aDist * 0.66f;
				const int aAlpha = ClampByte(RoundToInt(215.0f * aEnv));
				if (i % 2 == 0)
					EmitSnowflake(aBatch, aSx, aSy, 4.4f + 1.0f * static_cast<float>(aBestBeat & 1), theTimeSec * 2.6f + fi, MakeColor(224, 250, 255, aAlpha));
				else
					EmitDiamond(aBatch, aSx, aSy, 4.2f, 2.1f, aAng, MakeColor(118, 224, 255, aAlpha));
			}
			aBatch.Flush();
		}
	}
}

void DrawCatapultLaunchPuffVfx(Sexy::Graphics* g, const Plant* thePlant, bool theIsTriFrost, float theTimeSec)
{
	const int aShoot = thePlant->mShootingCounter;
	float aProgress = -1.0f;
	const int aLaunchWin = 14;
	if (aShoot >= 1 && aShoot <= aLaunchWin)
	{
		aProgress = static_cast<float>(aLaunchWin - aShoot) / static_cast<float>(aLaunchWin + 14);
	}
	else if (aShoot == 0 && thePlant->mLaunchRate >= 200)
	{
		const int aElapsed = thePlant->mLaunchRate - thePlant->mLaunchCounter;
		constexpr int aFireAt = 32;
		const int aTail = aElapsed - aFireAt;
		if (aTail >= 0 && aTail <= 26)
			aProgress = static_cast<float>(aLaunchWin + aTail) / static_cast<float>(aLaunchWin + 26);
	}

	Sexy::Image* aGlow = GetActiveGlowTex();
	Sexy::Image* aWhite = GetActiveWhiteTex();
	const float aBasketX = theIsTriFrost ? 48.0f : 50.0f;
	const float aBasketY = theIsTriFrost ? 14.0f : 12.0f;
	const float aPhaseSeed = static_cast<float>(thePlant->mPlantCol * 11 + thePlant->mRow * 7) * 0.47f;

	// Subtle idle frost wisp off Tri-Frost Pult's icy basket.
	if (aProgress < 0.0f)
	{
		if (!theIsTriFrost || thePlant->mIsAsleep || aGlow == nullptr)
			return;
		const float aCycle = std::fmod(theTimeSec + aPhaseSeed, 2.8f);
		if (aCycle > 0.85f)
			return;
		const float t = aCycle / 0.85f;
		const float aEnv = std::sin(t * kPi);
		Sexy::GraphicsStateGuard aGuard(*g);
		g->SetDrawMode(Sexy::Graphics::DRAWMODE_NORMAL);
		g->SetColorizeImages(true);
		g->SetLinearBlend(true);
		DrawSoftMistPuff(g, aGlow,
			aBasketX + 4.0f + 8.0f * t,
			aBasketY - 10.0f * t,
			5.5f + 5.0f * t,
			4.0f + 3.5f * t,
			MakeColor(218, 246, 255, ClampByte(RoundToInt(42.0f * aEnv))));
		return;
	}

	if (!RectIntersectsClip(g, aBasketX - 54.0f, aBasketY - 54.0f, 128.0f, 108.0f))
		return;

	const float aT = std::clamp(aProgress, 0.0f, 1.0f);
	const float aEnv = SmoothStep(aT / 0.16f) * (1.0f - SmoothStep((aT - 0.30f) / 0.70f));
	if (aEnv <= 0.02f)
		return;

	Sexy::GraphicsStateGuard aGuard(*g);
	g->SetLinearBlend(true);

	// Soft launch puff billows.
	if (aGlow != nullptr)
	{
		g->SetDrawMode(Sexy::Graphics::DRAWMODE_NORMAL);
		g->SetColorizeImages(true);
		const int aPuffs = theIsTriFrost ? 4 : 3;
		for (int i = 0; i < aPuffs; ++i)
		{
			const float fi = static_cast<float>(i);
			const float aAng = -1.1f + fi * 0.62f;
			const float aDist = 8.0f + 28.0f * EaseOutCubic(aT);
			const Sexy::Color aCol = theIsTriFrost
				? MakeColor(202, 242, 255, ClampByte(RoundToInt(74.0f * aEnv)))
				: MakeColor(226, 240, 196, ClampByte(RoundToInt(60.0f * aEnv)));
			DrawSoftMistPuff(g, aGlow,
				aBasketX + std::cos(aAng) * aDist,
				aBasketY + std::sin(aAng) * aDist * 0.75f,
				8.0f + 9.0f * aT,
				6.5f + 7.0f * aT,
				aCol);
		}
	}

	// Snowflakes (Tri-Frost) or delicate leaf/butter flecks (Cab-Corn).
	if (aWhite != nullptr && RectFullyInsideClip(g, aBasketX - 50.0f, aBasketY - 50.0f, 120.0f, 100.0f))
	{
		g->SetDrawMode(theIsTriFrost ? Sexy::Graphics::DRAWMODE_ADDITIVE : Sexy::Graphics::DRAWMODE_NORMAL);
		g->SetColorizeImages(false);
		TriBatcher aBatch(g, aWhite);
		const int aCount = theIsTriFrost ? 8 : 5;
		for (int i = 0; i < aCount; ++i)
		{
			const float fi = static_cast<float>(i);
			const float aAng = -1.85f + (fi / static_cast<float>(aCount - 1)) * 1.95f;
			const float aArc = 4.0f * aT * (1.0f - aT);
			const float aDist = 10.0f + 38.0f * EaseOutCubic(aT) * (0.76f + 0.12f * static_cast<float>(i % 3));
			const float aPx = aBasketX + std::cos(aAng) * aDist;
			const float aPy = aBasketY + std::sin(aAng) * aDist - 12.0f * aArc;
			const int aAlpha = ClampByte(RoundToInt(208.0f * aEnv));
			if (theIsTriFrost)
			{
				if (i == 2 || i == 6)
					EmitDiamond(aBatch, aPx, aPy, 3.0f, 2.2f, theTimeSec * 4.2f + fi, MakeColor(255, 224, 112, aAlpha));
				else
					EmitSnowflake(aBatch, aPx, aPy, 3.8f + 0.9f * static_cast<float>(i & 1), theTimeSec * 3.0f + fi, MakeColor(220, 250, 255, aAlpha));
			}
			else
			{
				const Sexy::Color aCol = ((i & 1) == 0)
					? MakeColor(118, 198, 72, aAlpha)
					: MakeColor(248, 206, 78, aAlpha);
				EmitPetal(aBatch, aPx, aPy, 6.2f, 3.4f, aAng + theTimeSec * 3.5f, aCol);
			}
		}
		aBatch.Flush();
	}
}

float ComputeSunPumpkinGlow01(const Plant* thePlant) noexcept
{
	if (thePlant == nullptr || thePlant->mIsAsleep)
		return 0.0f;
	// Plant.h has no mLightCounter field. Contract with Plant.cpp:
	// pre-drop glow ramps on mLaunchCounter <= 100, post-drop pulse on
	// mLaunchCounter >= mLaunchRate - 70 (gated to avoid tick-0 false glow),
	// and sun-drop flash raises mEatenFlashCountdown up to 65 (bite flash <= 25).
	float aGlow = 0.0f;
	if (thePlant->mLaunchRate > 0 && thePlant->mLaunchCounter >= 0 && thePlant->mLaunchCounter <= 100)
		aGlow = std::max(aGlow, Clamp01(static_cast<float>(100 - thePlant->mLaunchCounter) / 100.0f));
	if (thePlant->mLaunchRate > 100 && thePlant->mLaunchCounter >= thePlant->mLaunchRate - 70 &&
		(thePlant->mCycleCounter > 0 || thePlant->mEatenFlashCountdown > 25))
		aGlow = std::max(aGlow, Clamp01(static_cast<float>(thePlant->mLaunchCounter - (thePlant->mLaunchRate - 70)) / 70.0f));
	if (thePlant->mEatenFlashCountdown > 25)
		aGlow = std::max(aGlow, Clamp01(static_cast<float>(thePlant->mEatenFlashCountdown) / 65.0f));
	return Clamp01(aGlow);
}

void DrawSunPumpkinVfx(Sexy::Graphics* g, const Plant* thePlant, float theTimeSec)
{
	const float aGlow01 = ComputeSunPumpkinGlow01(thePlant);
	const bool aHealing = (!thePlant->mIsAsleep && thePlant->mPlantHealth > 0 &&
		thePlant->mPlantHealth < thePlant->mPlantMaxHealth);
	if (aGlow01 <= 0.01f && !aHealing)
		return;
	if (!RectIntersectsClip(g, -22.0f, -18.0f, 124.0f, 114.0f))
		return;

	Sexy::Image* aGlow = GetActiveGlowTex();
	Sexy::Image* aWhite = GetActiveWhiteTex();
	const float aPhaseSeed = static_cast<float>(thePlant->mPlantCol * 7 + thePlant->mRow * 13) * 0.37f;
	const bool aCanBatch = RectFullyInsideClip(g, -18.0f, -14.0f, 116.0f, 108.0f);

	Sexy::GraphicsStateGuard aGuard(*g);
	g->SetLinearBlend(true);

	// Warm golden solar aura when producing/charging sun.
	if (aGlow01 > 0.01f)
	{
		const float aPulse = 0.86f + 0.14f * std::sin(theTimeSec * 8.5f);
		if (aGlow != nullptr)
		{
			g->SetDrawMode(Sexy::Graphics::DRAWMODE_ADDITIVE);
			g->SetColorizeImages(true);
			DrawSoftMistPuff(g, aGlow, 40.0f, 52.0f, 48.0f, 31.0f,
				MakeColor(255, 208, 68, ClampByte(RoundToInt(92.0f * aGlow01 * aPulse))));
			DrawSoftMistPuff(g, aGlow, 40.0f, 50.0f, 29.0f, 19.0f,
				MakeColor(255, 244, 178, ClampByte(RoundToInt(78.0f * aGlow01 * aPulse))));
		}
		if (aWhite != nullptr && aCanBatch)
		{
			g->SetDrawMode(Sexy::Graphics::DRAWMODE_ADDITIVE);
			g->SetColorizeImages(false);
			TriBatcher aBatch(g, aWhite);
			static constexpr float kRimAngles[4] = { -2.55f, -0.58f, -2.18f, -0.96f };
			for (int i = 0; i < 4; ++i)
			{
				const float fi = static_cast<float>(i);
				const float t = std::fmod(theTimeSec * 1.15f + fi * 0.27f + aPhaseSeed, 1.0f);
				const float aEnv = std::sin(t * kPi) * aGlow01;
				if (aEnv <= 0.04f)
					continue;
				const float aAng = kRimAngles[i] + std::sin(theTimeSec * 3.0f + fi) * 0.08f;
				const float aSx = 40.0f + std::cos(aAng) * (34.0f + 5.0f * t);
				const float aSy = 54.0f + std::sin(aAng) * 20.0f - 10.0f * t;
				EmitTwinkleStar4(aBatch, aSx, aSy, 3.6f + 1.4f * aEnv, 1.0f,
					theTimeSec * 3.8f + fi,
					MakeColor(255, 240, 152, ClampByte(RoundToInt(205.0f * aEnv))));
			}
			aBatch.Flush();
		}
	}

	// Soft green/gold upward healing motes along the shell rim while self-mending.
	if (aHealing)
	{
		static constexpr float kMoteSides[5] = { -35.0f, 34.0f, -24.0f, 25.0f, 0.0f };
		constexpr int kMotes = 5;
		if (aGlow != nullptr)
		{
			g->SetDrawMode(Sexy::Graphics::DRAWMODE_NORMAL);
			g->SetColorizeImages(true);
			for (int i = 0; i < kMotes; ++i)
			{
				const float fi = static_cast<float>(i);
				const float t = std::fmod(theTimeSec * 0.62f + fi * 0.21f + aPhaseSeed, 1.0f);
				const float aEnv = std::sin(t * kPi);
				const float aMx = 40.0f + kMoteSides[i] + std::sin(t * kTwoPi + fi * 1.4f) * 3.2f;
				const float aMy = ((i == 4) ? 42.0f : 69.0f) - ((i == 4) ? 24.0f : 42.0f) * t;
				const Sexy::Color aHalo = ((i & 1) == 0)
					? MakeColor(112, 232, 114, ClampByte(RoundToInt(96.0f * aEnv)))
					: MakeColor(255, 224, 92, ClampByte(RoundToInt(92.0f * aEnv)));
				DrawSoftMistPuff(g, aGlow, aMx, aMy, 4.8f + 1.8f * aEnv, 4.8f + 1.8f * aEnv, aHalo);
			}
		}
		if (aWhite != nullptr && aCanBatch)
		{
			g->SetDrawMode(Sexy::Graphics::DRAWMODE_ADDITIVE);
			g->SetColorizeImages(false);
			TriBatcher aBatch(g, aWhite);
			for (int i = 0; i < kMotes; ++i)
			{
				const float fi = static_cast<float>(i);
				const float t = std::fmod(theTimeSec * 0.62f + fi * 0.21f + aPhaseSeed, 1.0f);
				const float aEnv = std::sin(t * kPi);
				if (aEnv <= 0.05f)
					continue;
				const float aMx = 40.0f + kMoteSides[i] + std::sin(t * kTwoPi + fi * 1.4f) * 3.2f;
				const float aMy = ((i == 4) ? 42.0f : 69.0f) - ((i == 4) ? 24.0f : 42.0f) * t;
				const int aAlpha = ClampByte(RoundToInt(192.0f * aEnv));
				if ((i & 1) == 0)
				{
					const Sexy::Color aGreen(138, 248, 134, aAlpha);
					EmitSegmentAA(aBatch, aMx - 2.3f, aMy, aMx + 2.3f, aMy, 0.7f, aGreen, aGreen);
					EmitSegmentAA(aBatch, aMx, aMy - 2.3f, aMx, aMy + 2.3f, 0.7f, aGreen, aGreen);
				}
				else
				{
					EmitDiamond(aBatch, aMx, aMy, 2.5f, 2.5f, theTimeSec * 2.4f + fi, MakeColor(255, 236, 128, aAlpha));
				}
			}
			aBatch.Flush();
		}
	}
}

} // namespace

void DrawV2FusionCard(
	Sexy::Graphics* g,
	LevelingSystem::PlantFusionType theFusion,
	int theX,
	int theY,
	int theW,
	int theH)
{
	if (g == nullptr || theW <= 0 || theH <= 0)
		return;
	const int aIdx = GetV2FusionIndex(theFusion);
	if (aIdx < 0)
		return;
	if (!RectIntersectsClip(g, static_cast<float>(theX - 3), static_cast<float>(theY - 3),
			static_cast<float>(theW + 6), static_cast<float>(theH + 6)))
		return;

	// Ensure both the card PNG and sprite PNG are lazily loaded & cached.
	Sexy::MemoryImage* aCardImg = GetOrLoadV2FusionCard(theFusion);
	Sexy::MemoryImage* aSpriteImg = GetV2FusionSpriteImage(theFusion);

	Sexy::GraphicsStateGuard aGuard(*g);
	g->SetDrawMode(Sexy::Graphics::DRAWMODE_NORMAL);
	g->SetColorizeImages(false);
	g->SetLinearBlend(true);

	const bool aIsCool = (aIdx == 0 || aIdx == 1 || aIdx == 4);
	const Sexy::Color aBorderCol = aIsCool ? Sexy::Color(54, 72, 86, 255) : Sexy::Color(76, 68, 44, 255);
	const Sexy::Color aBevelTop = aIsCool ? Sexy::Color(198, 222, 232, 255) : Sexy::Color(214, 204, 168, 255);
	const Sexy::Color aSkyTop = aIsCool ? Sexy::Color(186, 232, 252, 255) : Sexy::Color(196, 236, 252, 255);
	const Sexy::Color aLawnBot = aIsCool ? Sexy::Color(116, 174, 186, 255) : Sexy::Color(134, 188, 134, 255);

	// 1. Subtle grounded shadow matching vanilla seed packets.
	DrawSoftShadow(g, theX, theY, theW, theH, 3, 66);

	// 2. Classic PopCap muted olive-bark / slate seed packet border (zero neon glow!).
	g->SetColor(aBorderCol);
	g->FillRect(theX, theY, theW, theH);
	if (theW > 2 && theH > 2)
	{
		g->SetColor(aBevelTop);
		g->FillRect(theX + 1, theY + 1, theW - 2, theH - 2);
	}

	const bool aPortraitAspect = (theH * 100 > theW * 115) && (theH >= 44);
	const int aFooterH = aPortraitAspect ? std::clamp(RoundToInt(static_cast<float>(theH) * 0.17f), 8, 14) : 0;
	const int aWellX = theX + 2;
	const int aWellY = theY + 2;
	const int aWellW = theW - 4;
	const int aWellH = theH - 4 - aFooterH;

	if (aWellW > 0 && aWellH > 0)
	{
		// 3. Smooth sky-to-meadow vertical gradient backdrop.
		Sexy::Image* aWhite = GetActiveWhiteTex();
		if (aWhite != nullptr && RectFullyInsideClip(g,
				static_cast<float>(aWellX), static_cast<float>(aWellY),
				static_cast<float>(aWellW), static_cast<float>(aWellH)))
		{
			TriBatcher aBatch(g, aWhite);
			const uint32_t cTop = PackTriColor(aSkyTop);
			const uint32_t cBot = PackTriColor(aLawnBot);
			const float wx0 = static_cast<float>(aWellX);
			const float wy0 = static_cast<float>(aWellY);
			const float wx1 = static_cast<float>(aWellX + aWellW);
			const float wy1 = static_cast<float>(aWellY + aWellH);
			aBatch.AddQuadFlat(wx0, wy0, cTop, wx1, wy0, cTop, wx1, wy1, cBot, wx0, wy1, cBot);
			aBatch.Flush();
		}
		else
		{
			const float aInvH = (aWellH > 1) ? 1.0f / static_cast<float>(aWellH - 1) : 0.0f;
			for (int row = 0; row < aWellH; ++row)
			{
				g->SetColor(LerpColor(aSkyTop, aLawnBot, static_cast<float>(row) * aInvH));
				g->FillRect(aWellX, aWellY + row, aWellW, 1);
			}
		}

		// 4. Crisp 1:1 sprite cutout (guarantees exact match to live animated plant
		//    across every aspect ratio with zero crop/seam distortion). Falls back to
		//    v2_card_*.png clipped cleanly if sprite image is ever missing.
		if (aSpriteImg != nullptr && aSpriteImg->GetWidth() > 0 && aSpriteImg->GetHeight() > 0)
		{
			const Sexy::Rect aSrc = GetV2SpriteTightSrcRect(aIdx, aSpriteImg->GetWidth(), aSpriteImg->GetHeight());
			const int aPadX = (aWellW >= 32) ? 2 : 1;
			const int aPadTop = (aWellH >= 32) ? 3 : 1;
			const int aPadBot = (aWellH >= 32) ? 4 : 1;
			const float aAvailW = static_cast<float>(std::max(1, aWellW - aPadX * 2));
			const float aAvailH = static_cast<float>(std::max(1, aWellH - aPadTop - aPadBot));
			const float aScale = std::min(aAvailW / static_cast<float>(aSrc.mWidth), aAvailH / static_cast<float>(aSrc.mHeight));
			const int aDstW = std::max(1, RoundToInt(static_cast<float>(aSrc.mWidth) * aScale));
			const int aDstH = std::max(1, RoundToInt(static_cast<float>(aSrc.mHeight) * aScale));
			const int aDstX = aWellX + (aWellW - aDstW) / 2;
			const int aDstY = aWellY + aWellH - aPadBot - aDstH;

			// Soft contact shadow grounded under the plant inside the card well.
			Sexy::Image* aGlow = GetActiveGlowTex();
			if (aGlow != nullptr)
			{
				g->SetColorizeImages(true);
				DrawSoftMistPuff(g, aGlow,
					static_cast<float>(aWellX + aWellW / 2),
					static_cast<float>(aWellY + aWellH - aPadBot - 1),
					static_cast<float>(aDstW) * 0.42f,
					std::max(2.0f, static_cast<float>(aDstH) * 0.08f),
					MakeColor(28, 42, 34, 72));
				g->SetColorizeImages(false);
			}
			g->DrawImage(aSpriteImg, Sexy::Rect(aDstX, aDstY, aDstW, aDstH), aSrc);
		}
		else if (aCardImg != nullptr && aCardImg->GetWidth() > 0 && aCardImg->GetHeight() > 0)
		{
			const int aSrcW = aCardImg->GetWidth();
			const int aSrcH = aCardImg->GetHeight();
			const float aScale = std::min(
				static_cast<float>(aWellW) / static_cast<float>(aSrcW),
				static_cast<float>(aWellH) / static_cast<float>(aSrcH));
			const int aDstW = std::max(1, RoundToInt(static_cast<float>(aSrcW) * aScale));
			const int aDstH = std::max(1, RoundToInt(static_cast<float>(aSrcH) * aScale));
			const int aDstX = aWellX + (aWellW - aDstW) / 2;
			const int aDstY = aWellY + aWellH - aDstH;
			g->DrawImage(aCardImg, Sexy::Rect(aDstX, aDstY, aDstW, aDstH), Sexy::Rect(0, 0, aSrcW, aSrcH));
		}

		// Subtle recessed border hairline inside the portrait well.
		g->SetColor(WithAlpha(aBorderCol, 150));
		g->FillRect(aWellX, aWellY, aWellW, 1);
		g->FillRect(aWellX, aWellY, 1, aWellH);
		g->FillRect(aWellX + aWellW - 1, aWellY, 1, aWellH);
	}

	// 5. Classic blank parchment footer strip for portrait-aspect seed packets
	//    so AlmanacDialog can optionally overlay the Sun cost crisply beside vanilla cards.
	if (aFooterH > 0)
	{
		const int aFootY = theY + theH - 2 - aFooterH;
		g->SetColor(WithAlpha(aBorderCol, 220));
		g->FillRect(theX + 2, aFootY, theW - 4, 1);
		g->SetColor(Sexy::Color(232, 226, 200, 255));
		g->FillRect(theX + 2, aFootY + 1, theW - 4, aFooterH - 1);
	}
}

void DrawV2FusionSprite(
	Sexy::Graphics* g,
	LevelingSystem::PlantFusionType theFusion,
	float theX,
	float theY,
	float theScale,
	float theAlpha)
{
	if (g == nullptr || theScale <= 0.001f || theAlpha <= 0.001f)
		return;
	const int aIdx = GetV2FusionIndex(theFusion);
	if (aIdx < 0)
		return;

	Sexy::MemoryImage* aImg = GetV2FusionSpriteImage(theFusion);
	if (aImg == nullptr || aImg->GetWidth() <= 0 || aImg->GetHeight() <= 0)
		return;

	float aBaseW = 86.0f;
	float aBaseH = 86.0f;
	GetV2FusionCanonicalBox(aIdx, aBaseW, aBaseH);
	const float aDrawW = aBaseW * theScale;
	const float aDrawH = aBaseH * theScale;
	const float aDstX = theX - aDrawW * 0.5f;
	const float aDstY = theY - aDrawH * kV2SpriteFootV;

	if (!RectIntersectsClip(g, aDstX, aDstY, aDrawW, aDrawH))
		return;

	Sexy::GraphicsStateGuard aGuard(*g);
	g->SetDrawMode(Sexy::Graphics::DRAWMODE_NORMAL);
	g->SetLinearBlend(true);
	if (theAlpha < 0.999f)
	{
		g->SetColorizeImages(true);
		g->SetColor(MakeColor(255, 255, 255, ClampByte(RoundToInt(255.0f * Clamp01(theAlpha)))));
	}
	else
	{
		g->SetColorizeImages(false);
	}

	g->DrawImage(
		aImg,
		Sexy::Rect(RoundToInt(aDstX), RoundToInt(aDstY), std::max(1, RoundToInt(aDrawW)), std::max(1, RoundToInt(aDrawH))),
		Sexy::Rect(0, 0, aImg->GetWidth(), aImg->GetHeight()));
}

void DrawV2FusionAttackVfx(Sexy::Graphics* g, const Plant* thePlant)
{
	if (g == nullptr || thePlant == nullptr)
		return;
	const int aIdx = GetV2FusionIndex(static_cast<LevelingSystem::PlantFusionType>(thePlant->mFusionType));
	if (aIdx < 0)
		return;

	const uint32_t aTicks = (thePlant->mBoard != nullptr)
		? thePlant->mBoard->mBoardUpdateCounter
		: (thePlant->mApp != nullptr ? thePlant->mApp->mAppCounter : 0u);
	const float aTimeSec = static_cast<float>(aTicks) * 0.01f;

	switch (aIdx)
	{
	case 0:  DrawIceFumeAttackVfx(g, thePlant, aTimeSec); break;
	case 1:  DrawRadialGloomBurstVfx(g, thePlant, false, aTimeSec); break;
	case 2:  DrawRadialGloomBurstVfx(g, thePlant, true, aTimeSec); break;
	case 3:  DrawCatapultLaunchPuffVfx(g, thePlant, false, aTimeSec); break;
	case 4:  DrawCatapultLaunchPuffVfx(g, thePlant, true, aTimeSec); break;
	case 5:  DrawSunPumpkinVfx(g, thePlant, aTimeSec); break;
	case 6:  DrawCatapultLaunchPuffVfx(g, thePlant, false, aTimeSec); break;
	default: break;
	}
}

bool DrawV2ProjectileSprite(
	Sexy::Graphics* g,
	V2ProjectileSprite theSprite,
	float theCenterX,
	float theCenterY,
	float theRotationRad,
	float theScale)
{
	if (g == nullptr || theScale <= 0.001f)
		return false;
	const int aSlot = GetV2ProjSpriteSlot(theSprite);
	if (aSlot < 0)
		return false;

	Sexy::MemoryImage* aImg = (gActiveVfxHead != nullptr)
		? gActiveVfxHead->EnsureV2ProjectileSprite(theSprite)
		: EnsureStandaloneV2ProjSprite(aSlot);
	if (aImg == nullptr || aImg->GetWidth() <= 0 || aImg->GetHeight() <= 0)
		return false;

	const float aTargetDiam = GetV2ProjSpriteTargetDiameter(theSprite) * theScale;
	const float aImgMax = static_cast<float>(std::max(aImg->GetWidth(), aImg->GetHeight()));
	const float aDrawScale = aTargetDiam / aImgMax;
	const float aCullR = aTargetDiam * 0.9f;
	if (!RectIntersectsClip(g, theCenterX - aCullR, theCenterY - aCullR, aCullR * 2.0f, aCullR * 2.0f))
		return true;

	Sexy::GraphicsStateGuard aGuard(*g);
	g->SetLinearBlend(true);

	Sexy::Image* aGlow = GetActiveGlowTex();
	Sexy::Image* aWhite = GetActiveWhiteTex();

	// Subtle mist wisp behind projectiles (cool frost for Tri-Frost/children, warm green-gold for SuperMelon).
	if (aGlow != nullptr && theSprite != V2ProjectileSprite::CabKernel)
	{
		g->SetDrawMode(Sexy::Graphics::DRAWMODE_NORMAL);
		g->SetColorizeImages(true);
		const float aPulse = 0.88f + 0.12f * std::sin(theRotationRad * 2.0f);
		if (theSprite == V2ProjectileSprite::TriFrostMother)
		{
			const float aR = aTargetDiam * 0.68f * aPulse;
			DrawSoftMistPuff(g, aGlow, theCenterX - 3.0f, theCenterY + 1.0f, aR * 1.12f, aR * 0.92f,
				MakeColor(168, 228, 255, 76));
		}
		else if (theSprite == V2ProjectileSprite::SuperPultMother)
		{
			const float aR = aTargetDiam * 0.64f * aPulse;
			DrawSoftMistPuff(g, aGlow, theCenterX - 3.0f, theCenterY + 1.0f, aR * 1.10f, aR * 0.90f,
				MakeColor(152, 224, 112, 62));
		}
		else if (theSprite == V2ProjectileSprite::IceMiniMelon || theSprite == V2ProjectileSprite::IceButter)
		{
			const float aR = aTargetDiam * 0.58f * aPulse;
			DrawSoftMistPuff(g, aGlow, theCenterX - 2.0f, theCenterY, aR, aR * 0.88f,
				MakeColor(184, 236, 255, 52));
		}
		else if (theSprite == V2ProjectileSprite::IceCabbage)
		{
			const float aR = aTargetDiam * 0.52f * aPulse;
			DrawSoftMistPuff(g, aGlow, theCenterX - 2.0f, theCenterY, aR, aR * 0.86f,
				MakeColor(196, 242, 255, 42));
		}
	}

	// Centered spinning rigid PNG via SexyMatrix3 + DrawImageMatrix (GLES2, GL2.1, & software safe).
	g->SetDrawMode(Sexy::Graphics::DRAWMODE_NORMAL);
	g->SetColorizeImages(false);
	g->mFilter = Sexy::ImageFilter::None;

	const float c = std::cos(theRotationRad);
	const float s = std::sin(theRotationRad);
	Sexy::SexyMatrix3 aMat;
	aMat.LoadIdentity();
	aMat.m00 = c * aDrawScale;
	aMat.m01 = -s * aDrawScale;
	aMat.m10 = s * aDrawScale;
	aMat.m11 = c * aDrawScale;
	g->DrawImageMatrix(aImg, aMat, theCenterX, theCenterY);

	// Crisp deterministic sparkle glint on mother melons & split icy children.
	if (aWhite != nullptr &&
		(theSprite == V2ProjectileSprite::TriFrostMother ||
		 theSprite == V2ProjectileSprite::SuperPultMother ||
		 theSprite == V2ProjectileSprite::IceMiniMelon ||
		 theSprite == V2ProjectileSprite::IceButter) &&
		RectFullyInsideClip(g, theCenterX - aCullR, theCenterY - aCullR, aCullR * 2.0f, aCullR * 2.0f))
	{
		g->SetDrawMode(Sexy::Graphics::DRAWMODE_ADDITIVE);
		g->SetColorizeImages(false);
		TriBatcher aBatch(g, aWhite);
		const bool aIsMother = (theSprite == V2ProjectileSprite::TriFrostMother ||
			theSprite == V2ProjectileSprite::SuperPultMother);
		const bool aIsSuper = (theSprite == V2ProjectileSprite::SuperPultMother);
		const float aGlintAng = theRotationRad * 1.3f - 0.8f;
		const float aOrbR = aTargetDiam * (aIsMother ? 0.42f : 0.34f);
		const float aGx = theCenterX + std::cos(aGlintAng) * aOrbR;
		const float aGy = theCenterY + std::sin(aGlintAng) * aOrbR;
		const float aStarR = aIsMother ? 5.2f : 3.4f;
		const Sexy::Color aStarCol = aIsSuper ? MakeColor(224, 250, 152, 180) : MakeColor(222, 248, 255, 190);
		EmitTwinkleStar4(aBatch, aGx, aGy, aStarR, aStarR * 0.28f, theRotationRad * 0.8f, aStarCol);
		if (aIsMother)
		{
			const float aGx2 = theCenterX + std::cos(aGlintAng + kPi * 0.88f) * (aOrbR * 0.92f);
			const float aGy2 = theCenterY + std::sin(aGlintAng + kPi * 0.88f) * (aOrbR * 0.92f);
			const Sexy::Color aGemCol = aIsSuper ? MakeColor(255, 224, 118, 160) : MakeColor(148, 230, 255, 175);
			EmitDiamond(aBatch, aGx2, aGy2, 3.2f, 2.2f, theRotationRad * -1.4f, aGemCol);
		}
		aBatch.Flush();
	}

	return true;
}

} // namespace LevelingVfx
