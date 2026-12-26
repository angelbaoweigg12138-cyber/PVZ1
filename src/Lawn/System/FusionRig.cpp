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

#include "FusionRig.h"

#include "LevelingSystem.h"
#include "LevelingVfx.h"
#include "../Board.h"
#include "../Plant.h"
#include "../../LawnApp.h"
#include "../../PvzpLib/PvzpCommon.h"
#include "../../PvzpLib/Reanimator.h"
#include "graphics/Graphics.h"
#include "graphics/MemoryImage.h"
#include "graphics/TriVertex.h"
#include "misc/SexyMatrix.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <iterator>

namespace FusionRig
{
namespace
{

constexpr float kPi = 3.14159265358979323846f;
constexpr float kTwoPi = 6.28318530717958647692f;
constexpr float kHalfPi = 1.57079632679489661923f;
constexpr int kMaxSavedTracks = 96;
constexpr int kMaxSavedReanims = 5;

inline float Clamp01(float v) noexcept
{
	return std::clamp(v, 0.0f, 1.0f);
}

inline int ClampByte(int v) noexcept
{
	return std::clamp(v, 0, 255);
}

inline Sexy::Color MakeColor(int r, int g, int b, int a = 255) noexcept
{
	return Sexy::Color(ClampByte(r), ClampByte(g), ClampByte(b), ClampByte(a));
}

inline Sexy::Color WithAlpha(const Sexy::Color& c, int a) noexcept
{
	return MakeColor(c.mRed, c.mGreen, c.mBlue, a);
}

inline Sexy::Color ScaleAlpha(const Sexy::Color& c, float f) noexcept
{
	return MakeColor(c.mRed, c.mGreen, c.mBlue, static_cast<int>(static_cast<float>(c.mAlpha) * Clamp01(f) + 0.5f));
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

// GLRenderer treats TriVertex::color == 0 as "use fallback color".
inline uint32_t PackColor(const Sexy::Color& c) noexcept
{
	const uint32_t r = static_cast<uint32_t>(ClampByte(c.mRed));
	const uint32_t g = static_cast<uint32_t>(ClampByte(c.mGreen));
	const uint32_t b = static_cast<uint32_t>(ClampByte(c.mBlue));
	const uint32_t a = static_cast<uint32_t>(ClampByte(c.mAlpha));
	const uint32_t argb = (a << 24) | (r << 16) | (g << 8) | b;
	return argb == 0u ? 0x00010101u : argb;
}

inline char ToLowerAscii(char c) noexcept
{
	return (c >= 'A' && c <= 'Z') ? static_cast<char>(c + ('a' - 'A')) : c;
}

bool ContainsIgnoreCase(const char* theHaystack, const char* theNeedle) noexcept
{
	if (theHaystack == nullptr || theNeedle == nullptr || *theNeedle == '\0')
		return false;
	for (const char* p = theHaystack; *p != '\0'; ++p)
	{
		const char* a = p;
		const char* b = theNeedle;
		while (*a != '\0' && *b != '\0' && ToLowerAscii(*a) == ToLowerAscii(*b))
		{
			++a;
			++b;
		}
		if (*b == '\0')
			return true;
	}
	return false;
}

bool MatchesAnyTrackKeyword(const char* theTrackName, const char* const* theKeywords, int theCount) noexcept
{
	for (int i = 0; i < theCount; ++i)
	{
		if (ContainsIgnoreCase(theTrackName, theKeywords[i]))
			return true;
	}
	return false;
}

// Deterministic hash-like smooth flicker wave (zero RNG, zero wall-clock).
inline float Wave(float t, float freq, float phase) noexcept
{
	return std::sin(t * freq + phase);
}

inline float Pulse01(float t, float freq, float phase) noexcept
{
	return 0.5f + 0.5f * std::sin(t * freq + phase);
}

inline bool IsApexFusionId(int theFusionId) noexcept
{
	return LevelingSystem::IsApexFusion(static_cast<LevelingSystem::PlantFusionType>(theFusionId));
}

// ============================================================================
// Lightweight Triangle Batcher (256-tri GPU single-draw bursts)
// ============================================================================

class TriBatch
{
	static constexpr int kCapacity = 256;
	Sexy::Graphics* mG;
	Sexy::Image* mTex;
	Sexy::TriVertex mTris[kCapacity][3];
	int mCount = 0;

public:
	TriBatch(Sexy::Graphics* g, Sexy::Image* tex) noexcept
		: mG(g), mTex(tex)
	{
	}

	~TriBatch()
	{
		Flush();
	}

	TriBatch(const TriBatch&) = delete;
	TriBatch& operator=(const TriBatch&) = delete;

	bool Valid() const noexcept { return mTex != nullptr; }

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

	void AddQuadFlat(
		float x0, float y0, uint32_t c0,
		float x1, float y1, uint32_t c1,
		float x2, float y2, uint32_t c2,
		float x3, float y3, uint32_t c3)
	{
		AddTriFlat(x0, y0, c0, x1, y1, c1, x2, y2, c2);
		AddTriFlat(x0, y0, c0, x2, y2, c2, x3, y3, c3);
	}

	void AddGlowSprite(float cx, float cy, float rx, float ry, const Sexy::Color& col)
	{
		if (mTex == nullptr || rx <= 0.1f || ry <= 0.1f || col.mAlpha <= 0)
			return;
		const uint32_t pc = PackColor(col);
		AddTri(cx - rx, cy - ry, pc, 0.0f, 0.0f, cx + rx, cy - ry, pc, 1.0f, 0.0f, cx + rx, cy + ry, pc, 1.0f, 1.0f);
		AddTri(cx - rx, cy - ry, pc, 0.0f, 0.0f, cx + rx, cy + ry, pc, 1.0f, 1.0f, cx - rx, cy + ry, pc, 0.0f, 1.0f);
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

struct Vec2
{
	float x;
	float y;
};

void EmitLine(TriBatch& batch, float x0, float y0, float x1, float y1, float halfW, const Sexy::Color& c0, const Sexy::Color& c1)
{
	const float dx = x1 - x0;
	const float dy = y1 - y0;
	const float len = std::hypot(dx, dy);
	if (len <= 0.001f || halfW <= 0.02f)
		return;
	const float nx = (-dy / len) * halfW;
	const float ny = (dx / len) * halfW;
	const uint32_t pc0 = PackColor(c0);
	const uint32_t pc1 = PackColor(c1);
	batch.AddQuadFlat(x0 + nx, y0 + ny, pc0, x1 + nx, y1 + ny, pc1, x1 - nx, y1 - ny, pc1, x0 - nx, y0 - ny, pc0);
}

void EmitLine(TriBatch& batch, float x0, float y0, float x1, float y1, float halfW, const Sexy::Color& c)
{
	EmitLine(batch, x0, y0, x1, y1, halfW, c, c);
}

void EmitDisc(TriBatch& batch, float cx, float cy, float rx, float ry, int segs, const Sexy::Color& cCenter, const Sexy::Color& cEdge)
{
	if (segs < 6 || rx <= 0.05f || ry <= 0.05f)
		return;
	const uint32_t pcC = PackColor(cCenter);
	const uint32_t pcE = PackColor(cEdge);
	for (int i = 0; i < segs; ++i)
	{
		const float a0 = (static_cast<float>(i) * kTwoPi) / static_cast<float>(segs);
		const float a1 = (static_cast<float>(i + 1) * kTwoPi) / static_cast<float>(segs);
		batch.AddTriFlat(
			cx, cy, pcC,
			cx + std::cos(a0) * rx, cy + std::sin(a0) * ry, pcE,
			cx + std::cos(a1) * rx, cy + std::sin(a1) * ry, pcE);
	}
}

void EmitEllipseOutline(TriBatch& batch, float cx, float cy, float rx, float ry, int segs, float halfW, const Sexy::Color& col)
{
	if (segs < 6 || rx <= 0.05f || ry <= 0.05f || halfW <= 0.02f)
		return;
	const uint32_t pc = PackColor(col);
	for (int i = 0; i < segs; ++i)
	{
		const float a0 = (static_cast<float>(i) * kTwoPi) / static_cast<float>(segs);
		const float a1 = (static_cast<float>(i + 1) * kTwoPi) / static_cast<float>(segs);
		const float c0 = std::cos(a0), s0 = std::sin(a0);
		const float c1 = std::cos(a1), s1 = std::sin(a1);
		batch.AddQuadFlat(
			cx + c0 * (rx - halfW), cy + s0 * (ry - halfW), pc,
			cx + c0 * (rx + halfW), cy + s0 * (ry + halfW), pc,
			cx + c1 * (rx + halfW), cy + s1 * (ry + halfW), pc,
			cx + c1 * (rx - halfW), cy + s1 * (ry - halfW), pc);
	}
}

void EmitRoundDot(TriBatch& batch, float cx, float cy, float r, const Sexy::Color& fill, const Sexy::Color& outline, float outlineW = 0.9f)
{
	if (outlineW > 0.05f && outline.mAlpha > 0)
		EmitDisc(batch, cx, cy, r + outlineW, r + outlineW, 10, outline, outline);
	EmitDisc(batch, cx, cy, r, r, 10, fill, fill);
}

void EmitPolyOutlined(TriBatch& batch, const Vec2* pts, int count, const Sexy::Color& fillTop, const Sexy::Color& fillBot, const Sexy::Color& outline, float outlineW)
{
	if (count < 3)
		return;
	float cx = 0.0f, cy = 0.0f;
	float minY = pts[0].y, maxY = pts[0].y;
	for (int i = 0; i < count; ++i)
	{
		cx += pts[i].x;
		cy += pts[i].y;
		minY = std::min(minY, pts[i].y);
		maxY = std::max(maxY, pts[i].y);
	}
	cx /= static_cast<float>(count);
	cy /= static_cast<float>(count);
	const float spanY = std::max(0.001f, maxY - minY);
	const uint32_t pcCenter = PackColor(LerpColor(fillTop, fillBot, (cy - minY) / spanY));

	for (int i = 0; i < count; ++i)
	{
		const int j = (i + 1) % count;
		const uint32_t ci = PackColor(LerpColor(fillTop, fillBot, (pts[i].y - minY) / spanY));
		const uint32_t cj = PackColor(LerpColor(fillTop, fillBot, (pts[j].y - minY) / spanY));
		batch.AddTriFlat(cx, cy, pcCenter, pts[i].x, pts[i].y, ci, pts[j].x, pts[j].y, cj);
	}
	if (outlineW > 0.02f && outline.mAlpha > 0)
	{
		for (int i = 0; i < count; ++i)
		{
			const int j = (i + 1) % count;
			EmitLine(batch, pts[i].x, pts[i].y, pts[j].x, pts[j].y, outlineW, outline);
		}
	}
}

void EmitDiamond(TriBatch& batch, float cx, float cy, float rx, float ry, float rotRad, const Sexy::Color& colTop, const Sexy::Color& colBot, const Sexy::Color& outline, float outlineW)
{
	const float ca = std::cos(rotRad);
	const float sa = std::sin(rotRad);
	const Vec2 pts[4] = {
		{ cx + sa * ry,  cy - ca * ry },
		{ cx + ca * rx,  cy + sa * rx },
		{ cx - sa * ry,  cy + ca * ry },
		{ cx - ca * rx,  cy - sa * rx }
	};
	EmitPolyOutlined(batch, pts, 4, colTop, colBot, outline, outlineW);
}

void EmitStar(TriBatch& batch, float cx, float cy, float outerR, float innerR, int points, float rotRad, const Sexy::Color& colCore, const Sexy::Color& colTip, const Sexy::Color& outline, float outlineW)
{
	if (points < 3)
		return;
	const int verts = points * 2;
	const uint32_t pcC = PackColor(colCore);
	const uint32_t pcT = PackColor(colTip);
	const uint32_t pcI = PackColor(LerpColor(colCore, colTip, 0.45f));
	for (int i = 0; i < verts; ++i)
	{
		const int j = (i + 1) % verts;
		const float a0 = rotRad + (static_cast<float>(i) * kTwoPi) / static_cast<float>(verts);
		const float a1 = rotRad + (static_cast<float>(j) * kTwoPi) / static_cast<float>(verts);
		const bool isOuter0 = (i % 2 == 0);
		const float r0 = isOuter0 ? outerR : innerR;
		const float r1 = (j % 2 == 0) ? outerR : innerR;
		const float x0 = cx + std::cos(a0) * r0;
		const float y0 = cy + std::sin(a0) * r0;
		const float x1 = cx + std::cos(a1) * r1;
		const float y1 = cy + std::sin(a1) * r1;
		batch.AddTriFlat(cx, cy, pcC, x0, y0, isOuter0 ? pcT : pcI, x1, y1, isOuter0 ? pcI : pcT);
		if (outlineW > 0.02f && outline.mAlpha > 0)
			EmitLine(batch, x0, y0, x1, y1, outlineW, outline);
	}
}

void EmitPetal(TriBatch& batch, float cx, float cy, float angle, float innerDist, float length, float halfWidth, const Sexy::Color& colBase, const Sexy::Color& colTip, const Sexy::Color& outline, float outlineW)
{
	const float dx = std::cos(angle);
	const float dy = std::sin(angle);
	const float px = -dy;
	const float py = dx;
	const float bx = cx + dx * innerDist;
	const float by = cy + dy * innerDist;
	const float midDist = innerDist + length * 0.52f;
	const float tipDist = innerDist + length;
	const Vec2 pts[5] = {
		{ bx, by },
		{ cx + dx * (innerDist + length * 0.25f) + px * halfWidth * 0.78f, cy + dy * (innerDist + length * 0.25f) + py * halfWidth * 0.78f },
		{ cx + dx * midDist + px * halfWidth, cy + dy * midDist + py * halfWidth },
		{ cx + dx * tipDist, cy + dy * tipDist },
		{ cx + dx * midDist - px * halfWidth, cy + dy * midDist - py * halfWidth }
	};
	// Symmetrical 6-point rounded petal silhouette.
	const Vec2 symPts[6] = {
		pts[0],
		pts[1],
		pts[2],
		pts[3],
		pts[4],
		{ cx + dx * (innerDist + length * 0.25f) - px * halfWidth * 0.78f, cy + dy * (innerDist + length * 0.25f) - py * halfWidth * 0.78f }
	};
	EmitPolyOutlined(batch, symPts, 6, colTip, colBase, outline, outlineW);
}

void EmitFlameTongue(
	TriBatch& batch,
	float baseX,
	float baseY,
	float angleRad,
	float halfW,
	float height,
	float swayPx,
	const Sexy::Color& colOuter,
	const Sexy::Color& colMid,
	const Sexy::Color& colCore,
	const Sexy::Color& colOutline)
{
	const float dx = std::cos(angleRad);
	const float dy = std::sin(angleRad);
	const float px = -dy;
	const float py = dx;

	auto buildTongue = [&](float wScale, float hScale, float swScale, const Sexy::Color& cTop, const Sexy::Color& cBot, const Sexy::Color& cOut, float outW)
	{
		const float hw = halfW * wScale;
		const float h = height * hScale;
		const float sw = swayPx * swScale;
		const Vec2 pts[7] = {
			{ baseX - px * hw * 0.55f, baseY - py * hw * 0.55f },
			{ baseX - px * hw + dx * h * 0.28f, baseY - py * hw + dy * h * 0.28f },
			{ baseX - px * hw * 0.62f + dx * h * 0.66f + px * sw * 0.55f, baseY - py * hw * 0.62f + dy * h * 0.66f + py * sw * 0.55f },
			{ baseX + dx * h + px * sw, baseY + dy * h + py * sw },
			{ baseX + px * hw * 0.62f + dx * h * 0.66f + px * sw * 0.55f, baseY + py * hw * 0.62f + dy * h * 0.66f + py * sw * 0.55f },
			{ baseX + px * hw + dx * h * 0.28f, baseY + py * hw + dy * h * 0.28f },
			{ baseX + px * hw * 0.55f, baseY + py * hw * 0.55f }
		};
		EmitPolyOutlined(batch, pts, 7, cTop, cBot, cOut, outW);
	};

	buildTongue(1.00f, 1.00f, 1.00f, colOuter, LerpColor(colOuter, colOutline, 0.35f), colOutline, 0.9f);
	buildTongue(0.68f, 0.78f, 0.85f, colMid, colOuter, Sexy::Color(0, 0, 0, 0), 0.0f);
	buildTongue(0.36f, 0.50f, 0.55f, colCore, colMid, Sexy::Color(0, 0, 0, 0), 0.0f);
}

void EmitIceCrystal(
	TriBatch& batch,
	float baseX,
	float baseY,
	float angleRad,
	float halfW,
	float height,
	const Sexy::Color& colLight,
	const Sexy::Color& colDark,
	const Sexy::Color& colOutline)
{
	const float dx = std::cos(angleRad);
	const float dy = std::sin(angleRad);
	const float px = -dy;
	const float py = dx;

	const float bLx = baseX - px * halfW * 0.72f;
	const float bLy = baseY - py * halfW * 0.72f;
	const float bRx = baseX + px * halfW * 0.72f;
	const float bRy = baseY + py * halfW * 0.72f;
	const float sLx = baseX - px * halfW + dx * height * 0.42f;
	const float sLy = baseY - py * halfW + dy * height * 0.42f;
	const float sRx = baseX + px * halfW + dx * height * 0.42f;
	const float sRy = baseY + py * halfW + dy * height * 0.42f;
	const float tipX = baseX + dx * height;
	const float tipY = baseY + dy * height;
	const float midX = baseX + dx * height * 0.42f;
	const float midY = baseY + dy * height * 0.42f;

	// Left facet (sunlit ice).
	const uint32_t cL1 = PackColor(colLight);
	const uint32_t cL2 = PackColor(LerpColor(colLight, colDark, 0.35f));
	batch.AddQuadFlat(bLx, bLy, cL2, sLx, sLy, cL1, tipX, tipY, cL1, midX, midY, cL2);
	// Right facet (deep glacial bevel).
	const uint32_t cD1 = PackColor(colDark);
	const uint32_t cD2 = PackColor(LerpColor(colDark, colOutline, 0.28f));
	batch.AddQuadFlat(midX, midY, cD1, tipX, tipY, cL2, sRx, sRy, cD1, bRx, bRy, cD2);

	// Crisp specular ridge.
	EmitLine(batch, midX, midY, tipX, tipY, 0.65f, MakeColor(235, 252, 255, 220));
	// PopCap navy contour.
	EmitLine(batch, bLx, bLy, sLx, sLy, 0.95f, colOutline);
	EmitLine(batch, sLx, sLy, tipX, tipY, 0.95f, colOutline);
	EmitLine(batch, tipX, tipY, sRx, sRy, 0.95f, colOutline);
	EmitLine(batch, sRx, sRy, bRx, bRy, 0.95f, colOutline);
	EmitLine(batch, bRx, bRy, bLx, bLy, 0.95f, colOutline);
}

void EmitLightningArc(
	TriBatch& batch,
	float x0,
	float y0,
	float x1,
	float y1,
	int segs,
	float jitterPx,
	float phase,
	const Sexy::Color& colOuter,
	const Sexy::Color& colCore,
	float thickness = 1.4f)
{
	if (segs < 2)
		return;
	const float dx = x1 - x0;
	const float dy = y1 - y0;
	const float len = std::hypot(dx, dy);
	if (len <= 0.5f)
		return;
	const float px = -dy / len;
	const float py = dx / len;

	float prevX = x0;
	float prevY = y0;
	for (int i = 1; i <= segs; ++i)
	{
		const float t = static_cast<float>(i) / static_cast<float>(segs);
		float curX = x0 + dx * t;
		float curY = y0 + dy * t;
		if (i < segs)
		{
			const float env = std::sin(t * kPi);
			const float j = (std::sin(phase * 19.0f + static_cast<float>(i) * 4.37f) * 0.65f +
				std::cos(phase * 31.0f - static_cast<float>(i) * 2.91f) * 0.35f) * jitterPx * env;
			curX += px * j;
			curY += py * j;
		}
		EmitLine(batch, prevX, prevY, curX, curY, thickness * 1.45f, colOuter);
		EmitLine(batch, prevX, prevY, curX, curY, thickness * 0.55f, colCore);
		prevX = curX;
		prevY = curY;
	}
}

void EmitRivet(TriBatch& batch, float cx, float cy, float r, const Sexy::Color& fill, const Sexy::Color& outline)
{
	EmitRoundDot(batch, cx, cy, r, fill, outline, 0.75f);
	EmitDisc(batch, cx - r * 0.28f, cy - r * 0.28f, r * 0.35f, r * 0.35f, 6, MakeColor(255, 250, 230, 230), MakeColor(255, 250, 230, 120));
}

void EmitTwinkle(TriBatch& batch, float cx, float cy, float r, float rotRad, const Sexy::Color& col)
{
	const float inner = r * 0.22f;
	EmitStar(batch, cx, cy, r, inner, 4, rotRad, MakeColor(255, 255, 255, col.mAlpha), col, Sexy::Color(0, 0, 0, 0), 0.0f);
}

// ============================================================================
// Temporary Scoped Reanimation Color / Track-Style Guard (Zero State Mutation!)
// ============================================================================

struct SavedTrackState
{
	int mIndex = -1;
	Sexy::Color mTrackColor;
	bool mIgnoreColorOverride = false;
	bool mIgnoreExtraAdditive = false;
};

struct SavedReanimState
{
	Reanimation* mReanim = nullptr;
	Sexy::Color mColorOverride;
	Sexy::Color mExtraAdditiveColor;
	bool mEnableExtraAdditiveDraw = false;
	Sexy::Color mExtraOverlayColor;
	bool mEnableExtraOverlayDraw = false;
	FilterEffect mFilterEffect = FilterEffect::FILTER_EFFECT_NONE;
	std::array<SavedTrackState, kMaxSavedTracks> mTracks{};
	int mSavedTrackCount = 0;

	void Capture(Reanimation* r)
	{
		mReanim = r;
		if (r == nullptr)
			return;
		mColorOverride = r->mColorOverride;
		mExtraAdditiveColor = r->mExtraAdditiveColor;
		mEnableExtraAdditiveDraw = r->mEnableExtraAdditiveDraw;
		mExtraOverlayColor = r->mExtraOverlayColor;
		mEnableExtraOverlayDraw = r->mEnableExtraOverlayDraw;
		mFilterEffect = r->mFilterEffect;
		mSavedTrackCount = 0;
	}

	void SetTrackStyle(int trackIdx, const Sexy::Color& trackColor, bool ignoreOverride, bool ignoreExtraAdditive = false)
	{
		if (mReanim == nullptr || mReanim->mDefinition == nullptr || mReanim->mTrackInstances == nullptr)
			return;
		if (trackIdx < 0 || trackIdx >= mReanim->mDefinition->mTracks.count)
			return;
		for (int i = 0; i < mSavedTrackCount; ++i)
		{
			if (mTracks[static_cast<size_t>(i)].mIndex == trackIdx)
			{
				ReanimatorTrackInstance& inst = mReanim->mTrackInstances[trackIdx];
				inst.mTrackColor = trackColor;
				inst.mIgnoreColorOverride = ignoreOverride;
				inst.mIgnoreExtraAdditiveColor = ignoreExtraAdditive;
				return;
			}
		}
		if (mSavedTrackCount < kMaxSavedTracks)
		{
			ReanimatorTrackInstance& inst = mReanim->mTrackInstances[trackIdx];
			SavedTrackState& s = mTracks[static_cast<size_t>(mSavedTrackCount++)];
			s.mIndex = trackIdx;
			s.mTrackColor = inst.mTrackColor;
			s.mIgnoreColorOverride = inst.mIgnoreColorOverride;
			s.mIgnoreExtraAdditive = inst.mIgnoreExtraAdditiveColor;
			inst.mTrackColor = trackColor;
			inst.mIgnoreColorOverride = ignoreOverride;
			inst.mIgnoreExtraAdditiveColor = ignoreExtraAdditive;
		}
	}

	void Restore()
	{
		if (mReanim == nullptr)
			return;
		mReanim->mColorOverride = mColorOverride;
		mReanim->mExtraAdditiveColor = mExtraAdditiveColor;
		mReanim->mEnableExtraAdditiveDraw = mEnableExtraAdditiveDraw;
		mReanim->mExtraOverlayColor = mExtraOverlayColor;
		mReanim->mEnableExtraOverlayDraw = mEnableExtraOverlayDraw;
		mReanim->mFilterEffect = mFilterEffect;
		if (mReanim->mDefinition != nullptr && mReanim->mTrackInstances != nullptr)
		{
			for (int i = 0; i < mSavedTrackCount; ++i)
			{
				const SavedTrackState& s = mTracks[static_cast<size_t>(i)];
				if (s.mIndex >= 0 && s.mIndex < mReanim->mDefinition->mTracks.count)
				{
					ReanimatorTrackInstance& inst = mReanim->mTrackInstances[s.mIndex];
					inst.mTrackColor = s.mTrackColor;
					inst.mIgnoreColorOverride = s.mIgnoreColorOverride;
					inst.mIgnoreExtraAdditiveColor = s.mIgnoreExtraAdditive;
				}
			}
		}
		mReanim = nullptr;
		mSavedTrackCount = 0;
	}
};

class ScopedReanimStyle
{
	std::array<SavedReanimState, kMaxSavedReanims> mEntries{};
	int mCount = 0;

public:
	ScopedReanimStyle() = default;
	~ScopedReanimStyle() { RestoreAll(); }

	ScopedReanimStyle(const ScopedReanimStyle&) = delete;
	ScopedReanimStyle& operator=(const ScopedReanimStyle&) = delete;

	SavedReanimState* Add(Reanimation* r)
	{
		if (r == nullptr || mCount >= kMaxSavedReanims)
			return nullptr;
		SavedReanimState& e = mEntries[static_cast<size_t>(mCount++)];
		e.Capture(r);
		return &e;
	}

	void RestoreAll()
	{
		for (int i = mCount - 1; i >= 0; --i)
		{
			mEntries[static_cast<size_t>(i)].Restore();
		}
		mCount = 0;
	}
};

// ============================================================================
// Safe Reanimation & Bone Extraction Helpers
// ============================================================================

inline const Reanimation* TryGetReanimConst(const Plant* thePlant, ReanimationID theId)
{
	if (thePlant == nullptr || thePlant->mApp == nullptr || theId == ReanimationID::REANIMATIONID_NULL)
		return nullptr;
	return const_cast<const Reanimation*>(thePlant->mApp->ReanimationTryToGet(theId));
}

inline Reanimation* TryGetReanim(Plant* thePlant, ReanimationID theId)
{
	if (thePlant == nullptr || thePlant->mApp == nullptr || theId == ReanimationID::REANIMATIONID_NULL)
		return nullptr;
	return thePlant->mApp->ReanimationTryToGet(theId);
}

struct BonePose
{
	bool mValid = false;
	float mX = 40.0f;
	float mY = 40.0f;
	float mDirX = 1.0f;   // +1 facing right, -1 facing left (SEED_LEFTPEATER / Zen Garden)
	float mScaleX = 1.0f;
	float mScaleY = 1.0f;
	float mRotRad = 0.0f;
};

BonePose PoseFromMatrix(const SexyTransform2D& m, float cx, float cy)
{
	BonePose p{};
	p.mValid = true;
	const SexyVector2 worldPt = m * SexyVector2(cx, cy);
	p.mX = worldPt.x;
	p.mY = worldPt.y;
	const float sx = std::hypot(m.m00, m.m10);
	const float sy = std::hypot(m.m01, m.m11);
	p.mDirX = (m.m00 < 0.0f) ? -1.0f : 1.0f;
	p.mScaleX = std::clamp(sx, 0.35f, 2.2f);
	p.mScaleY = std::clamp(sy, 0.35f, 2.2f);
	p.mRotRad = (p.mDirX >= 0.0f) ? std::atan2(m.m10, m.m00) : std::atan2(-m.m10, -m.m00);
	return p;
}

bool IsPoseInPlantBounds(const BonePose& p, float offX, float offY) noexcept
{
	const float lx = p.mX - offX;
	const float ly = p.mY - offY;
	return lx >= -12.0f && lx <= 98.0f && ly >= -32.0f && ly <= 96.0f;
}

bool TryResolveBoneCandidates(const Reanimation* r, const char* const* names, int count, BonePose& outPose, float offX = 0.0f, float offY = 0.0f)
{
	if (r == nullptr || r->mDead || r->mDefinition == nullptr || r->mDefinition->mTracks.tracks == nullptr)
		return false;

	for (int i = 0; i < count; ++i)
	{
		const int idx = r->FindTrackIndexOptional(names[i]);
		if (idx < 0)
			continue;
		SexyTransform2D mat;
		float cx = 0.0f, cy = 0.0f, alpha = 0.0f;
		if (r->GetTrackBoneMatrix(idx, mat, cx, cy, alpha))
		{
			const BonePose cand = PoseFromMatrix(mat, cx, cy);
			if (IsPoseInPlantBounds(cand, offX, offY))
			{
				outPose = cand;
				return true;
			}
		}
	}
	return false;
}

bool TryResolveBoneByKeyword(const Reanimation* r, const char* const* keywords, int count, BonePose& outPose, float offX = 0.0f, float offY = 0.0f)
{
	if (r == nullptr || r->mDead || r->mDefinition == nullptr || r->mDefinition->mTracks.tracks == nullptr)
		return false;

	for (int k = 0; k < count; ++k)
	{
		for (int i = 0; i < r->mDefinition->mTracks.count; ++i)
		{
			const char* name = r->mDefinition->mTracks.tracks[i].mName;
			if (ContainsIgnoreCase(name, "shadow") || ContainsIgnoreCase(name, "blink"))
				continue;
			if (!ContainsIgnoreCase(name, keywords[k]))
				continue;
			SexyTransform2D mat;
			float cx = 0.0f, cy = 0.0f, alpha = 0.0f;
			if (r->GetTrackBoneMatrix(i, mat, cx, cy, alpha))
			{
				const BonePose cand = PoseFromMatrix(mat, cx, cy);
				if (IsPoseInPlantBounds(cand, offX, offY))
				{
					outPose = cand;
					return true;
				}
			}
		}
	}
	return false;
}

bool TryResolveFirstVisibleBone(const Reanimation* r, BonePose& outPose, float offX = 0.0f, float offY = 0.0f)
{
	if (r == nullptr || r->mDead || r->mDefinition == nullptr || r->mDefinition->mTracks.tracks == nullptr)
		return false;

	for (int i = 0; i < r->mDefinition->mTracks.count; ++i)
	{
		const char* name = r->mDefinition->mTracks.tracks[i].mName;
		if (ContainsIgnoreCase(name, "shadow") || ContainsIgnoreCase(name, "blink"))
			continue;
		SexyTransform2D mat;
		float cx = 0.0f, cy = 0.0f, alpha = 0.0f;
		if (r->GetTrackBoneMatrix(i, mat, cx, cy, alpha))
		{
			const BonePose cand = PoseFromMatrix(mat, cx, cy);
			if (IsPoseInPlantBounds(cand, offX, offY))
			{
				outPose = cand;
				return true;
			}
		}
	}
	return false;
}

BonePose MakeFallbackPose(float x, float y, const Plant* thePlant)
{
	BonePose p{};
	p.mValid = false;
	p.mX = x;
	p.mY = y;
	p.mDirX = (thePlant != nullptr && thePlant->mSeedType == SeedType::SEED_LEFTPEATER) ? -1.0f : 1.0f;
	p.mScaleX = 1.0f;
	p.mScaleY = 1.0f;
	p.mRotRad = 0.0f;
	return p;
}

BonePose ResolveHeadPose(const Plant* thePlant, int headSlot, float offX, float offY)
{
	const Reanimation* body = TryGetReanimConst(thePlant, thePlant->mBodyReanimID);
	ReanimationID headId = thePlant->mHeadReanimID;
	if (headSlot == 1) headId = thePlant->mHeadReanimID2;
	else if (headSlot == 2) headId = thePlant->mHeadReanimID3;
	const Reanimation* head = TryGetReanimConst(thePlant, headId);

	BonePose pose{};
	if (head != nullptr)
	{
		// Prefer real drawable head sprite bones (GetTrackBoneMatrix now rejects empty anim_* marker tracks!).
		static constexpr const char* kHeadTracks[] = {
			"PeaShooter_Head", "anim_face", "SnowPea_head", "Repeater_head",
			"GatlingPea_head", "Threepeater_head1", "Threepeater_head2", "Threepeater_head3"
		};
		if (TryResolveBoneCandidates(head, kHeadTracks, static_cast<int>(std::size(kHeadTracks)), pose, offX, offY))
			return pose;
		static constexpr const char* kHeadKeys[] = { "head", "face", "mouth", "helmet", "eyebrow" };
		if (TryResolveBoneByKeyword(head, kHeadKeys, static_cast<int>(std::size(kHeadKeys)), pose, offX, offY))
			return pose;
		if (TryResolveFirstVisibleBone(head, pose, offX, offY))
			return pose;
	}

	if (body != nullptr)
	{
		if (thePlant->mSeedType == SeedType::SEED_THREEPEATER)
		{
			const char* trackName = (headSlot == 0) ? "anim_head1" : (headSlot == 1) ? "anim_head2" : "anim_head3";
			if (TryResolveBoneCandidates(body, &trackName, 1, pose, offX, offY))
				return pose;
		}
		static constexpr const char* kBodyKeys[] = { "head", "face", "cap", "mouth", "stem" };
		if (TryResolveBoneByKeyword(body, kBodyKeys, static_cast<int>(std::size(kBodyKeys)), pose, offX, offY))
			return pose;
		if (TryResolveFirstVisibleBone(body, pose, offX, offY))
			return pose;
	}

	float fx = 42.0f + offX;
	float fy = 28.0f + offY;
	if (thePlant->mSeedType == SeedType::SEED_THREEPEATER)
	{
		fx = (headSlot == 0) ? 46.0f + offX : (headSlot == 1) ? 34.0f + offX : 54.0f + offX;
		fy = (headSlot == 0) ? 16.0f + offY : (headSlot == 1) ? 30.0f + offY : 40.0f + offY;
	}
	return MakeFallbackPose(fx, fy, thePlant);
}

BonePose ResolveBodyPose(const Plant* thePlant, float offX, float offY)
{
	const Reanimation* body = TryGetReanimConst(thePlant, thePlant->mBodyReanimID);
	BonePose pose{};
	if (body != nullptr)
	{
		static constexpr const char* kBodyKeys[] = { "body", "wallnut", "tallnut", "melon", "sunflower", "cap", "stump", "spike", "face", "stem" };
		if (TryResolveBoneByKeyword(body, kBodyKeys, static_cast<int>(std::size(kBodyKeys)), pose, offX, offY))
			return pose;
		if (TryResolveFirstVisibleBone(body, pose, offX, offY))
			return pose;
	}
	return MakeFallbackPose(40.0f + offX, 46.0f + offY, thePlant);
}

BonePose ResolveCatapultBasketPose(const Plant* thePlant, float offX, float offY)
{
	const Reanimation* body = TryGetReanimConst(thePlant, thePlant->mBodyReanimID);
	BonePose pose{};
	if (body != nullptr)
	{
		static constexpr const char* kArmTracks[] = {
			"Cornpult_arm", "Melonpult_arm", "WinterMelon_arm", "Melonpult_basket",
			"WinterMelon_basket", "Melonpult_melon", "anim_arm", "anim_melon", "basket"
		};
		if (TryResolveBoneCandidates(body, kArmTracks, static_cast<int>(std::size(kArmTracks)), pose, offX, offY))
			return pose;
		static constexpr const char* kArmKeys[] = { "melon", "basket", "arm", "pult", "sling" };
		if (TryResolveBoneByKeyword(body, kArmKeys, static_cast<int>(std::size(kArmKeys)), pose, offX, offY))
			return pose;
	}
	return ResolveBodyPose(thePlant, offX, offY);
}

BonePose ResolveTorchFlamePose(const Plant* thePlant, float offX, float offY)
{
	const Reanimation* body = TryGetReanimConst(thePlant, thePlant->mBodyReanimID);
	BonePose pose{};
	if (body != nullptr)
	{
		static constexpr const char* kFireKeys[] = { "fire", "flame", "top", "glow", "spark" };
		if (TryResolveBoneByKeyword(body, kFireKeys, static_cast<int>(std::size(kFireKeys)), pose, offX, offY))
			return pose;
	}
	BonePose fallback = ResolveBodyPose(thePlant, offX, offY);
	fallback.mY -= 22.0f;
	return fallback;
}

BonePose ResolveChomperJawPose(const Plant* thePlant, float offX, float offY)
{
	const Reanimation* body = TryGetReanimConst(thePlant, thePlant->mBodyReanimID);
	BonePose pose{};
	if (body != nullptr)
	{
		static constexpr const char* kJawTracks[] = {
			"anim_bite", "Chomper_topjaw", "Chomper_head", "Chomper_bottomjaw", "anim_head", "anim_stem"
		};
		if (TryResolveBoneCandidates(body, kJawTracks, static_cast<int>(std::size(kJawTracks)), pose, offX, offY))
			return pose;
		static constexpr const char* kJawKeys[] = { "jaw", "head", "mouth", "stem" };
		if (TryResolveBoneByKeyword(body, kJawKeys, static_cast<int>(std::size(kJawKeys)), pose, offX, offY))
			return pose;
	}
	BonePose fallback = ResolveBodyPose(thePlant, offX, offY);
	fallback.mY -= 12.0f;
	return fallback;
}

BonePose ResolveFumeCapPose(const Plant* thePlant, float offX, float offY)
{
	const Reanimation* body = TryGetReanimConst(thePlant, thePlant->mBodyReanimID);
	BonePose pose{};
	if (body != nullptr)
	{
		static constexpr const char* kCapKeys[] = { "cap", "head", "nozzle", "mouth", "face" };
		if (TryResolveBoneByKeyword(body, kCapKeys, static_cast<int>(std::size(kCapKeys)), pose, offX, offY))
			return pose;
		static constexpr const char* kCapTracks[] = { "anim_idle", "anim_shooting" };
		if (TryResolveBoneCandidates(body, kCapTracks, static_cast<int>(std::size(kCapTracks)), pose, offX, offY))
			return pose;
	}
	return ResolveBodyPose(thePlant, offX, offY);
}

inline Vec2 BoneLocal(const BonePose& p, float lx, float ly) noexcept
{
	const float sx = lx * p.mScaleX * p.mDirX;
	const float sy = ly * p.mScaleY;
	const float ca = std::cos(p.mRotRad);
	const float sa = std::sin(p.mRotRad);
	return { p.mX + sx * ca - sy * sa, p.mY + sx * sa + sy * ca };
}

// ============================================================================
// Temporary Per-Fusion Track Styling (Always Restored on Return!)
// ============================================================================

struct FusionPalette
{
	Sexy::Color mBodyTint;
	Sexy::Color mHeadTint;
	Sexy::Color mGlowColor;
	Sexy::Color mAccentColor;
	FilterEffect mBodyFilter;
	FilterEffect mHeadFilter;
	bool mIsUltimate;
};

FusionPalette GetFusionPalette(int theFusionId, SeedType theSeedType) noexcept
{
	const bool alreadyIceBlue = (theSeedType == SeedType::SEED_SNOWPEA || theSeedType == SeedType::SEED_WINTERMELON);
	const FilterEffect iceFilter = alreadyIceBlue ? FilterEffect::FILTER_EFFECT_NONE : FilterEffect::FILTER_EFFECT_WASHED_OUT;
	switch (theFusionId)
	{
	// Tier-1 Fusions (1..13): true hardware hue-shift via FILTER_EFFECT_WASHED_OUT / LESS_WASHED_OUT so green hosts turn authentic Snow-Pea blue / Sunflower gold / Cherry crimson / Steel / Shadow!
	case 1:  return { MakeColor(224, 245, 138), MakeColor(255, 224,  62), MakeColor(255, 218,  72), MakeColor(255, 192,  42), FilterEffect::FILTER_EFFECT_NONE,            FilterEffect::FILTER_EFFECT_WASHED_OUT,      false }; // SunPea
	case 2:  return { MakeColor(202, 194, 152), MakeColor(222, 178, 118), MakeColor(225, 182, 108), MakeColor(168, 134,  88), FilterEffect::FILTER_EFFECT_NONE,            FilterEffect::FILTER_EFFECT_WASHED_OUT,      false }; // ArmorPea
	case 3:  return { MakeColor(255, 226, 112), MakeColor(255, 236, 148), MakeColor(255, 208,  68), MakeColor(238, 174,  52), FilterEffect::FILTER_EFFECT_NONE,            FilterEffect::FILTER_EFFECT_NONE,            false }; // SunShield
	case 4:  return { MakeColor( 76, 208, 255), MakeColor( 62, 204, 255), MakeColor( 54, 216, 255), MakeColor(180, 244, 255), iceFilter,                                   iceFilter,                                   false }; // FrostFlame
	case 5:  return { MakeColor( 78, 214, 255), MakeColor( 68, 210, 255), MakeColor( 96, 218, 255), MakeColor(196, 244, 255), iceFilter,                                   iceFilter,                                   false }; // TwinFrost
	case 6:  return { MakeColor(178, 194, 216), MakeColor(174, 190, 214), MakeColor(200, 212, 232), MakeColor(138, 148, 168), FilterEffect::FILTER_EFFECT_LESS_WASHED_OUT, FilterEffect::FILTER_EFFECT_LESS_WASHED_OUT, false }; // IronChomper
	case 7:  return { MakeColor(224, 158, 132), MakeColor(255,  76,  72), MakeColor(255,  88,  52), MakeColor(232,  48,  58), FilterEffect::FILTER_EFFECT_NONE,            FilterEffect::FILTER_EFFECT_WASHED_OUT,      false }; // CherryPea
	case 8:  return { MakeColor( 72, 214, 255), MakeColor( 72, 214, 255), MakeColor( 86, 212, 255), MakeColor(204, 246, 255), FilterEffect::FILTER_EFFECT_WASHED_OUT,      FilterEffect::FILTER_EFFECT_WASHED_OUT,      false }; // FrostSpike
	case 9:  return { MakeColor( 96, 214, 255), MakeColor( 82, 208, 255), MakeColor( 48, 204, 255), MakeColor(168, 238, 255), iceFilter,                                   iceFilter,                                   false }; // MagmaMelon (Frostfire)
	case 10: return { MakeColor(214,  86, 245), MakeColor(204,  74, 242), MakeColor(196,  72, 255), MakeColor(255,  72, 182), FilterEffect::FILTER_EFFECT_WASHED_OUT,      FilterEffect::FILTER_EFFECT_WASHED_OUT,      false }; // VampireFume
	case 11: return { MakeColor(126, 204, 248), MakeColor( 48, 216, 255), MakeColor( 48, 212, 255), MakeColor(188, 248, 255), FilterEffect::FILTER_EFFECT_WASHED_OUT,      FilterEffect::FILTER_EFFECT_WASHED_OUT,      false }; // BlueTorch
	case 12: return { MakeColor(182, 202, 226), MakeColor(186, 208, 232), MakeColor( 82, 224, 255), MakeColor(224,  64,  76), FilterEffect::FILTER_EFFECT_LESS_WASHED_OUT, FilterEffect::FILTER_EFFECT_LESS_WASHED_OUT, false }; // MagnetNut
	case 13: return { MakeColor( 72, 212, 255), MakeColor( 64, 208, 255), MakeColor( 82, 218, 255), MakeColor(198, 246, 255), iceFilter,                                   iceFilter,                                   false }; // FrostThreepeater
	// Tier-2 Ultimates (14..21): unmistakable high-saturation hero hue matching every F1 portrait!
	case 14: return { MakeColor( 54, 196, 255), MakeColor( 42, 192, 255), MakeColor( 64, 224, 255), MakeColor(255, 224,  96), iceFilter,                                   iceFilter,                                   true  }; // UltimateBlueGatling
	case 15: return { MakeColor( 56, 198, 255), MakeColor( 44, 194, 255), MakeColor( 72, 222, 255), MakeColor(255, 216, 102), iceFilter,                                   iceFilter,                                   true  }; // UltimateFrostfireTri
	case 16: return { MakeColor( 84, 196, 255), MakeColor( 72, 192, 255), MakeColor( 62, 214, 255), MakeColor(218, 132, 255), iceFilter,                                   iceFilter,                                   true  }; // UltimateFrostfireMelon
	case 17: return { MakeColor(255, 192,  82), MakeColor(255, 118,  48), MakeColor(255, 192,  58), MakeColor(255,  72,  76), FilterEffect::FILTER_EFFECT_WASHED_OUT,      FilterEffect::FILTER_EFFECT_WASHED_OUT,      true  }; // UltimateSolarCannon
	case 18: return { MakeColor(255, 216, 102), MakeColor(255, 224, 122), MakeColor( 96, 236, 255), MakeColor(255, 214,  76), FilterEffect::FILTER_EFFECT_WASHED_OUT,      FilterEffect::FILTER_EFFECT_WASHED_OUT,      true  }; // UltimateSolarMagnetAegis
	case 19: return { MakeColor(168, 178, 206), MakeColor(158, 168, 198), MakeColor(255, 138,  48), MakeColor(216, 152, 255), FilterEffect::FILTER_EFFECT_LESS_WASHED_OUT, FilterEffect::FILTER_EFFECT_LESS_WASHED_OUT, true  }; // UltimateIronDevourer
	case 20: return { MakeColor(214,  54, 146), MakeColor(204,  44, 132), MakeColor(255,  62, 142), MakeColor(210, 112, 255), FilterEffect::FILTER_EFFECT_WASHED_OUT,      FilterEffect::FILTER_EFFECT_WASHED_OUT,      true  }; // UltimateBloodGloom
	case 21: return { MakeColor( 54, 204, 255), MakeColor( 46, 206, 255), MakeColor( 76, 232, 255), MakeColor(224, 172, 255), FilterEffect::FILTER_EFFECT_WASHED_OUT,      FilterEffect::FILTER_EFFECT_WASHED_OUT,      true  }; // UltimateGlacialSpike
	// Tier-3 Grand Apex Sovereigns (30..35): iridescent sovereign radiance above Tier-2!
	case 30: return { MakeColor( 52, 206, 255), MakeColor( 44, 212, 255), MakeColor( 86, 234, 255), MakeColor(255, 224,  92), iceFilter,                                   iceFilter,                                   true  }; // ApexOmniPea
	case 31: return { MakeColor( 78, 198, 255), MakeColor( 66, 204, 255), MakeColor(112, 220, 255), MakeColor(255, 214,  96), iceFilter,                                   iceFilter,                                   true  }; // ApexAstralMelon
	case 32: return { MakeColor(218,  52, 152), MakeColor(208,  42, 138), MakeColor(255,  72, 162), MakeColor(255, 212,  92), FilterEffect::FILTER_EFFECT_WASHED_OUT,      FilterEffect::FILTER_EFFECT_WASHED_OUT,      true  }; // ApexAbyssalGloom
	case 33: return { MakeColor( 58, 218, 255), MakeColor( 48, 222, 255), MakeColor( 96, 240, 255), MakeColor(255, 228, 118), FilterEffect::FILTER_EFFECT_WASHED_OUT,      FilterEffect::FILTER_EFFECT_WASHED_OUT,      true  }; // ApexEternalGlacierSpike
	case 34: return { MakeColor(255, 222, 108), MakeColor(255, 232, 136), MakeColor(112, 240, 255), MakeColor(255, 218,  78), FilterEffect::FILTER_EFFECT_WASHED_OUT,      FilterEffect::FILTER_EFFECT_WASHED_OUT,      true  }; // ApexImmortalAegis
	case 35: return { MakeColor(172, 152, 178), MakeColor(162, 138, 168), MakeColor(255,  86,  52), MakeColor(255, 206,  86), FilterEffect::FILTER_EFFECT_LESS_WASHED_OUT, FilterEffect::FILTER_EFFECT_LESS_WASHED_OUT, true  }; // ApexDevourerSovereign
	default: return { MakeColor(255, 255, 255), MakeColor(255, 255, 255), MakeColor(255, 255, 255), MakeColor(255, 255, 255), FilterEffect::FILTER_EFFECT_NONE,            FilterEffect::FILTER_EFFECT_NONE,            false };
	}
}

void ApplyTempReanimStyling(ScopedReanimStyle& style, Plant* thePlant, int theFusionId, const FusionPalette& pal, float attack01, float timeSec)
{
	Reanimation* body = TryGetReanim(thePlant, thePlant->mBodyReanimID);
	if (body == nullptr)
		return;

	const bool preserveFlash = (thePlant->mHighlighted || thePlant->mEatenFlashCountdown > 0 ||
		thePlant->mBeghouledFlashCountdown > 0 || thePlant->mLevelUpFlashCounter > 0);

	auto tintReanim = [&](Reanimation* r, const Sexy::Color& baseColor, FilterEffect filterEff, bool isHead)
	{
		if (r == nullptr)
			return;
		SavedReanimState* s = style.Add(r);
		if (s == nullptr)
			return;

		// Preserve highlight/damage/levelup white-gold flashes while applying true hardware hue shift!
		r->mColorOverride = baseColor;
		if (filterEff != FilterEffect::FILTER_EFFECT_NONE && r->mFilterEffect == FilterEffect::FILTER_EFFECT_NONE)
		{
			r->mFilterEffect = filterEff;
		}

		if (theFusionId == 11 && r == body && r->mDefinition != nullptr && r->mDefinition->mTracks.tracks != nullptr)
		{
			// BlueTorch: frosted ice-bark trunk + blazing electric sapphire-cyan live fire tracks!
			static constexpr const char* kFireWords[] = { "fire", "flame", "glow", "spark", "ember", "light", "burn", "smoke", "top" };
			const float flicker = Pulse01(timeSec, 18.0f, 0.4f);
			const Sexy::Color blueFire = LerpColor(MakeColor(38, 206, 255), MakeColor(148, 246, 255), flicker * 0.6f + attack01 * 0.4f);
			for (int i = 0; i < r->mDefinition->mTracks.count; ++i)
			{
				const char* tName = r->mDefinition->mTracks.tracks[i].mName;
				if (MatchesAnyTrackKeyword(tName, kFireWords, static_cast<int>(std::size(kFireWords))))
				{
					s->SetTrackStyle(i, blueFire, true, false);
				}
				else
				{
					s->SetTrackStyle(i, MakeColor(138, 198, 238), true, true);
				}
			}
			if (!preserveFlash)
			{
				r->mExtraAdditiveColor = MakeColor(48, 208, 255, static_cast<int>(135.0f + 95.0f * attack01 + 35.0f * flicker));
				r->mEnableExtraAdditiveDraw = true;
			}
		}
		else if (!preserveFlash && (isHead || theFusionId == 8 || theFusionId == 9 || theFusionId == 16 || theFusionId == 21 || theFusionId == 31 || theFusionId == 33) &&
			(theFusionId == 4 || theFusionId == 5 || theFusionId == 8 || theFusionId == 9 || theFusionId == 13 || pal.mIsUltimate))
		{
			const bool isApex = IsApexFusionId(theFusionId);
			const float glow = (isApex ? 68.0f : (pal.mIsUltimate ? 54.0f : 32.0f)) + (isApex ? 56.0f : 52.0f) * attack01;
			r->mExtraAdditiveColor = WithAlpha(pal.mGlowColor, static_cast<int>(glow));
			r->mEnableExtraAdditiveDraw = true;
		}
		else if (!preserveFlash && (theFusionId == 9 || theFusionId == 16 || theFusionId == 31) && r == body && r->mDefinition != nullptr && r->mDefinition->mTracks.tracks != nullptr)
		{
			// Frostfire Melon: light up projectile melon / basket track brighter cyan!
			static constexpr const char* kMelonWords[] = { "melon", "winter", "projectile" };
			for (int i = 0; i < r->mDefinition->mTracks.count; ++i)
			{
				if (MatchesAnyTrackKeyword(r->mDefinition->mTracks.tracks[i].mName, kMelonWords, static_cast<int>(std::size(kMelonWords))))
				{
					s->SetTrackStyle(i, MakeColor(92, 224, 255), true, false);
				}
			}
		}
	};

	tintReanim(body, pal.mBodyTint, pal.mBodyFilter, false);
	tintReanim(TryGetReanim(thePlant, thePlant->mHeadReanimID), pal.mHeadTint, pal.mHeadFilter, true);
	tintReanim(TryGetReanim(thePlant, thePlant->mHeadReanimID2), pal.mHeadTint, pal.mHeadFilter, true);
	tintReanim(TryGetReanim(thePlant, thePlant->mHeadReanimID3), pal.mHeadTint, pal.mHeadFilter, true);
	tintReanim(TryGetReanim(thePlant, thePlant->mBlinkReanimID), pal.mHeadTint, pal.mHeadFilter, true);
}

// ============================================================================
// Common Procedural Motifs (Crisp PopCap Cel-Shaded Botanical Art)
// ============================================================================

struct AnimContext
{
	float mTime = 0.0f;
	float mAttack = 0.0f;   // 0..1 decaying recoil/ignite surge
	float mWindup = 0.0f;   // 0..1 pre-shot windup
	float mCharge = 0.0f;   // 0..1 sun charge
	float mChew = 0.0f;     // 0..1 chomper chew rhythm
	bool mEyesOpen = true;
	bool mIsTallNut = false;
	bool mIsSpikeRock = false;
	int mActiveMagnetCount = 0;
};

void DrawSunPetalCollar(TriBatch& wb, TriBatch* gb, const BonePose& p, float radius, int petalCount, float rotSpeed, float timeSec, float charge01, bool ultimate)
{
	const Vec2 center = BoneLocal(p, -2.0f, -1.0f);
	const float s = (p.mScaleX + p.mScaleY) * 0.5f;
	const float r = radius * s;

	if (gb != nullptr)
	{
		const int glowA = static_cast<int>(58.0f + 78.0f * charge01 + (ultimate ? 34.0f : 0.0f));
		gb->AddGlowSprite(center.x, center.y, r * 1.48f, r * 1.42f, MakeColor(255, 212, 62, glowA));
	}

	const float baseRot = timeSec * rotSpeed;
	const Sexy::Color colBase = ultimate ? MakeColor(255, 168, 28) : MakeColor(246, 178, 24);
	const Sexy::Color colTip = ultimate ? MakeColor(255, 248, 152) : MakeColor(255, 232, 76);
	const Sexy::Color colOutline = MakeColor(112, 58, 14);
	const float pulseLen = 1.0f + 0.14f * charge01 + 0.04f * std::sin(timeSec * 3.8f);

	for (int i = 0; i < petalCount; ++i)
	{
		const float ang = baseRot + (static_cast<float>(i) * kTwoPi) / static_cast<float>(petalCount);
		const float altLen = (i % 2 == 0) ? 1.0f : 0.88f;
		EmitPetal(wb, center.x, center.y, ang, r * 0.36f, r * 0.78f * altLen * pulseLen, r * 0.21f, colBase, colTip, colOutline, 0.95f * s);
	}
	// Inner warm golden collar disc.
	EmitDisc(wb, center.x, center.y, r * 0.44f, r * 0.44f, 12, MakeColor(255, 242, 130), MakeColor(224, 146, 22));
}

void DrawBlueFlameMane(TriBatch& wb, TriBatch* gb, const BonePose& p, float scale, float timeSec, float surge01, bool behindHead)
{
	const float s = (p.mScaleX + p.mScaleY) * 0.5f * scale;
	const Vec2 crown = BoneLocal(p, behindHead ? -6.0f : -2.0f, behindHead ? -14.0f : -16.0f);
	const float tallMult = 1.0f + 0.55f * surge01;

	if (gb != nullptr)
	{
		const int gA = static_cast<int>(82.0f + 98.0f * surge01 + 26.0f * Pulse01(timeSec, 11.0f, 0.5f));
		gb->AddGlowSprite(crown.x, crown.y - 6.0f * s * tallMult, 20.0f * s * tallMult, 22.0f * s * tallMult, MakeColor(48, 206, 255, gA));
	}

	const Sexy::Color cOutline = MakeColor(18, 48, 108);
	const Sexy::Color cOuter = MakeColor(32, 138, 255);
	const Sexy::Color cMid = MakeColor(78, 224, 255);
	const Sexy::Color cCore = MakeColor(232, 254, 255);

	const int count = behindHead ? 5 : 3;
	for (int i = 0; i < count; ++i)
	{
		const float frac = static_cast<float>(i) - static_cast<float>(count - 1) * 0.5f;
		const float baseAng = -kHalfPi - frac * (behindHead ? 0.36f : 0.42f) * p.mDirX;
		const float flicker = 0.86f + 0.24f * Pulse01(timeSec, 14.0f + static_cast<float>(i) * 2.1f, static_cast<float>(i) * 1.4f);
		const float sway = Wave(timeSec, 9.0f + static_cast<float>(i) * 1.5f, static_cast<float>(i) * 0.9f) * 3.2f * s;
		const float h = (behindHead ? 20.0f : 14.0f) * s * (1.0f - std::abs(frac) * 0.14f) * flicker * tallMult;
		const float hw = (behindHead ? 6.2f : 4.8f) * s;
		const Vec2 root = BoneLocal(p, (behindHead ? -6.0f : -2.0f) + frac * 6.2f, (behindHead ? -11.0f : -15.0f) + std::abs(frac) * 2.5f);
		EmitFlameTongue(wb, root.x, root.y, baseAng, hw, h, sway, cOuter, cMid, cCore, cOutline);
	}
}

void DrawIceCrystalCrown(TriBatch& wb, TriBatch* gb, const BonePose& p, float scale, float timeSec, float attack01, int count)
{
	const float s = (p.mScaleX + p.mScaleY) * 0.5f * scale;
	const Sexy::Color cOutline = MakeColor(24, 62, 112);
	const Sexy::Color cLight = LerpColor(MakeColor(186, 246, 255), MakeColor(255, 255, 255), 0.35f * attack01);
	const Sexy::Color cDark = MakeColor(74, 178, 242);

	if (gb != nullptr)
	{
		const Vec2 glowPos = BoneLocal(p, -4.0f, -12.0f);
		gb->AddGlowSprite(glowPos.x, glowPos.y, 16.0f * s, 14.0f * s, MakeColor(86, 218, 255, static_cast<int>(54.0f + 56.0f * attack01)));
	}

	for (int i = 0; i < count; ++i)
	{
		const float frac = static_cast<float>(i) - static_cast<float>(count - 1) * 0.5f;
		const float ang = -kHalfPi - p.mDirX * (0.42f + frac * 0.48f) + p.mRotRad * 0.5f;
		const float len = (i == count / 2 ? 15.5f : 12.0f) * s * (1.0f + 0.12f * attack01);
		const float hw = (i == count / 2 ? 4.4f : 3.5f) * s;
		const Vec2 root = BoneLocal(p, -7.0f - std::abs(frac) * 1.5f, -9.0f + frac * 5.2f);
		EmitIceCrystal(wb, root.x, root.y, ang, hw, len, cLight, cDark, cOutline);
	}
	// Glint diamond jumping across crystals deterministically.
	const float glintT = Pulse01(timeSec, 5.2f, p.mY * 0.05f);
	if (glintT > 0.65f)
	{
		const Vec2 gp = BoneLocal(p, -10.0f, -16.0f);
		EmitTwinkle(wb, gp.x, gp.y, 5.0f * s * (glintT - 0.65f) / 0.35f, timeSec * 1.4f, MakeColor(225, 252, 255, 235));
	}
}

void DrawArmorHelmet(TriBatch& wb, const BonePose& p, float scale, bool goldTrim)
{
	const float s = (p.mScaleX + p.mScaleY) * 0.5f * scale;
	const Sexy::Color cOutline = goldTrim ? MakeColor(68, 42, 16) : MakeColor(56, 38, 22);
	const Sexy::Color cTop = goldTrim ? MakeColor(168, 186, 206) : MakeColor(186, 138, 86);
	const Sexy::Color cBot = goldTrim ? MakeColor(96, 112, 132) : MakeColor(118, 78, 42);
	const Sexy::Color cTrim = goldTrim ? MakeColor(255, 214, 88) : MakeColor(196, 162, 108);

	// Riveted walnut-bronze dome locked onto head bone.
	const Vec2 dome[7] = {
		BoneLocal(p, -16.0f * scale, -4.0f * scale),
		BoneLocal(p, -14.0f * scale, -14.0f * scale),
		BoneLocal(p, -6.0f * scale, -21.0f * scale),
		BoneLocal(p,  4.0f * scale, -21.5f * scale),
		BoneLocal(p, 12.0f * scale, -15.0f * scale),
		BoneLocal(p, 14.0f * scale, -6.0f * scale),
		BoneLocal(p,  0.0f * scale, -3.0f * scale)
	};
	EmitPolyOutlined(wb, dome, 7, cTop, cBot, cOutline, 1.25f * s);

	// Bold flared brow visor strip.
	const Vec2 visor[4] = {
		BoneLocal(p, -17.0f * scale, -5.0f * scale),
		BoneLocal(p,  16.0f * scale, -7.5f * scale),
		BoneLocal(p,  15.0f * scale, -2.5f * scale),
		BoneLocal(p, -16.0f * scale, -0.5f * scale)
	};
	EmitPolyOutlined(wb, visor, 4, cTrim, LerpColor(cTrim, cBot, 0.45f), cOutline, 1.0f * s);

	// Specular gleam slash across dome.
	const Vec2 glA = BoneLocal(p, -7.0f * scale, -16.5f * scale);
	const Vec2 glB = BoneLocal(p,  3.5f * scale, -17.0f * scale);
	EmitLine(wb, glA.x, glA.y, glB.x, glB.y, 1.6f * s, MakeColor(255, 248, 224, 155));

	// Riveted chin guard plate.
	const Vec2 chin[4] = {
		BoneLocal(p, -12.0f * scale, 10.0f * scale),
		BoneLocal(p,   6.0f * scale, 11.5f * scale),
		BoneLocal(p,   3.0f * scale, 16.5f * scale),
		BoneLocal(p, -10.5f * scale, 15.0f * scale)
	};
	EmitPolyOutlined(wb, chin, 4, cTrim, cBot, cOutline, 1.0f * s);

	// Rivets.
	const Vec2 r1 = BoneLocal(p, -12.0f * scale, -3.2f * scale);
	const Vec2 r2 = BoneLocal(p,  -1.0f * scale, -4.4f * scale);
	const Vec2 r3 = BoneLocal(p,  10.5f * scale, -5.2f * scale);
	const Vec2 r4 = BoneLocal(p,  -7.5f * scale, 13.0f * scale);
	const Vec2 r5 = BoneLocal(p,   1.0f * scale, 13.8f * scale);
	EmitRivet(wb, r1.x, r1.y, 1.7f * s, cTrim, cOutline);
	EmitRivet(wb, r2.x, r2.y, 1.7f * s, cTrim, cOutline);
	EmitRivet(wb, r3.x, r3.y, 1.7f * s, cTrim, cOutline);
	EmitRivet(wb, r4.x, r4.y, 1.4f * s, cTrim, cOutline);
	EmitRivet(wb, r5.x, r5.y, 1.4f * s, cTrim, cOutline);
}

void DrawCherryPodsAndFuse(TriBatch& wb, TriBatch* gb, const BonePose& p, float scale, float timeSec, float windup01, float attack01, bool goldTrim)
{
	const float s = (p.mScaleX + p.mScaleY) * 0.5f * scale;
	const float swing = std::sin(timeSec * 4.4f) * (2.6f + 4.8f * attack01) * s;
	const Vec2 stemBase = BoneLocal(p, -10.0f * scale, -6.0f * scale);
	const Vec2 c1 = { stemBase.x - 10.5f * s * p.mDirX + swing, stemBase.y + 16.0f * s };
	const Vec2 c2 = { stemBase.x - 2.0f * s * p.mDirX - swing * 0.65f, stemBase.y + 21.0f * s };

	// Curved cherry stems.
	const Sexy::Color cStem = MakeColor(62, 118, 34);
	EmitLine(wb, stemBase.x, stemBase.y, c1.x, c1.y, 1.3f * s, cStem);
	EmitLine(wb, stemBase.x, stemBase.y, c2.x, c2.y, 1.3f * s, cStem);

	// Glossy twin cherry pods.
	const Sexy::Color cOut = MakeColor(78, 12, 18);
	const Sexy::Color cTop = MakeColor(255, 62, 74);
	const Sexy::Color cBot = MakeColor(168, 16, 28);
	auto drawPod = [&](const Vec2& pos, float rad)
	{
		EmitDisc(wb, pos.x, pos.y, rad + 1.1f * s, rad + 1.1f * s, 12, cOut, cOut);
		EmitDisc(wb, pos.x, pos.y, rad, rad, 12, cTop, cBot);
		EmitDisc(wb, pos.x - rad * 0.34f, pos.y - rad * 0.34f, rad * 0.32f, rad * 0.24f, 8, MakeColor(255, 224, 228, 220), MakeColor(255, 190, 196, 0));
	};
	drawPod(c1, 6.4f * s);
	drawPod(c2, 5.8f * s);

	// Animated sparking fuse sprouting from crown.
	const Vec2 fuseBase = BoneLocal(p, -2.0f * scale, -14.0f * scale);
	const Vec2 fuseMid = { fuseBase.x - 5.0f * s * p.mDirX, fuseBase.y - 8.5f * s };
	const Vec2 fuseTip = { fuseMid.x - 6.0f * s * p.mDirX + Wave(timeSec, 11.0f, 0.2f) * 1.4f * s, fuseMid.y - 2.5f * s };
	EmitLine(wb, fuseBase.x, fuseBase.y, fuseMid.x, fuseMid.y, 1.9f * s, MakeColor(52, 34, 18));
	EmitLine(wb, fuseBase.x, fuseBase.y, fuseMid.x, fuseMid.y, 1.0f * s, goldTrim ? MakeColor(235, 192, 92) : MakeColor(196, 152, 92));
	EmitLine(wb, fuseMid.x, fuseMid.y, fuseTip.x, fuseTip.y, 1.9f * s, MakeColor(52, 34, 18));
	EmitLine(wb, fuseMid.x, fuseMid.y, fuseTip.x, fuseTip.y, 1.0f * s, goldTrim ? MakeColor(235, 192, 92) : MakeColor(196, 152, 92));

	const float sparkBoost = 1.0f + 0.55f * windup01 + 0.75f * attack01;
	if (gb != nullptr)
	{
		gb->AddGlowSprite(fuseTip.x, fuseTip.y, 9.5f * s * sparkBoost, 9.5f * s * sparkBoost, MakeColor(255, 188, 56, 165));
	}
	EmitStar(wb, fuseTip.x, fuseTip.y, 5.2f * s * sparkBoost, 2.0f * s * sparkBoost, 6, timeSec * 9.0f,
		MakeColor(255, 255, 224), MakeColor(255, 128, 32), MakeColor(138, 36, 12), 0.5f);
}

void DrawNutArmorBand(TriBatch& wb, const BonePose& p, float halfW, float centerYOffset, bool goldTrim, bool isTallNut)
{
	const float s = (p.mScaleX + p.mScaleY) * 0.5f;
	const Sexy::Color cOutline = goldTrim ? MakeColor(62, 46, 18) : MakeColor(32, 42, 58);
	const Sexy::Color cTop = goldTrim ? MakeColor(255, 228, 122) : MakeColor(178, 196, 214);
	const Sexy::Color cBot = goldTrim ? MakeColor(192, 138, 34) : MakeColor(98, 118, 138);

	auto drawBand = [&](float yOff, float bandH)
	{
		const Vec2 band[4] = {
			BoneLocal(p, -halfW, yOff - bandH * 0.5f),
			BoneLocal(p,  halfW, yOff - bandH * 0.5f),
			BoneLocal(p,  halfW * 0.96f, yOff + bandH * 0.5f),
			BoneLocal(p, -halfW * 0.96f, yOff + bandH * 0.5f)
		};
		EmitPolyOutlined(wb, band, 4, cTop, cBot, cOutline, 1.15f * s);
		// Rivets along steel strap.
		for (int i = -2; i <= 2; ++i)
		{
			const Vec2 rv = BoneLocal(p, static_cast<float>(i) * (halfW * 0.36f), yOff);
			EmitRivet(wb, rv.x, rv.y, 1.85f * s, goldTrim ? MakeColor(255, 244, 178) : MakeColor(218, 232, 246), cOutline);
		}
	};

	drawBand(centerYOffset, 7.5f);
	if (isTallNut)
	{
		drawBand(centerYOffset - 22.0f, 6.5f);
	}
}

void DrawHorseshoeMagnetCrown(TriBatch& wb, TriBatch* gb, const BonePose& p, float yOffset, float scale, float timeSec, float chargeBoost, bool goldVariant)
{
	const float s = (p.mScaleX + p.mScaleY) * 0.5f * scale;
	const Vec2 base = BoneLocal(p, 0.0f, yOffset);
	const Sexy::Color cOut = MakeColor(36, 26, 46);
	const Sexy::Color cRedTop = goldVariant ? MakeColor(255, 214, 72) : MakeColor(246, 72, 82);
	const Sexy::Color cRedBot = goldVariant ? MakeColor(196, 128, 18) : MakeColor(172, 28, 42);
	const Sexy::Color cSilverTop = MakeColor(232, 244, 255);
	const Sexy::Color cSilverBot = MakeColor(126, 148, 172);

	// Left & right arms of classic upright U-magnet (horseshoe crown!).
	const float spread = 13.5f * s;
	const float armH = 18.0f * s;
	const float armW = 6.2f * s;

	// Bottom bridge.
	const Vec2 bridge[4] = {
		{ base.x - spread - armW * 0.5f, base.y },
		{ base.x + spread + armW * 0.5f, base.y },
		{ base.x + spread + armW * 0.35f, base.y + armW * 0.92f },
		{ base.x - spread - armW * 0.35f, base.y + armW * 0.92f }
	};
	EmitPolyOutlined(wb, bridge, 4, cRedTop, cRedBot, cOut, 1.1f * s);

	// Left red arm + silver tip.
	const Vec2 leftArm[4] = {
		{ base.x - spread - armW * 0.5f, base.y - armH * 0.65f },
		{ base.x - spread + armW * 0.5f, base.y - armH * 0.65f },
		{ base.x - spread + armW * 0.5f, base.y + 1.0f * s },
		{ base.x - spread - armW * 0.5f, base.y + 1.0f * s }
	};
	const Vec2 leftTip[4] = {
		{ base.x - spread - armW * 0.55f, base.y - armH },
		{ base.x - spread + armW * 0.55f, base.y - armH },
		{ base.x - spread + armW * 0.55f, base.y - armH * 0.62f },
		{ base.x - spread - armW * 0.55f, base.y - armH * 0.62f }
	};
	EmitPolyOutlined(wb, leftArm, 4, cRedTop, cRedBot, cOut, 1.05f * s);
	EmitPolyOutlined(wb, leftTip, 4, cSilverTop, cSilverBot, cOut, 1.05f * s);

	// Right red/blue arm + silver tip.
	const Sexy::Color cRightTop = goldVariant ? MakeColor(78, 224, 255) : cRedTop;
	const Sexy::Color cRightBot = goldVariant ? MakeColor(24, 134, 212) : cRedBot;
	const Vec2 rightArm[4] = {
		{ base.x + spread - armW * 0.5f, base.y - armH * 0.65f },
		{ base.x + spread + armW * 0.5f, base.y - armH * 0.65f },
		{ base.x + spread + armW * 0.5f, base.y + 1.0f * s },
		{ base.x + spread - armW * 0.5f, base.y + 1.0f * s }
	};
	const Vec2 rightTip[4] = {
		{ base.x + spread - armW * 0.55f, base.y - armH },
		{ base.x + spread + armW * 0.55f, base.y - armH },
		{ base.x + spread + armW * 0.55f, base.y - armH * 0.62f },
		{ base.x + spread - armW * 0.55f, base.y - armH * 0.62f }
	};
	EmitPolyOutlined(wb, rightArm, 4, cRightTop, cRightBot, cOut, 1.05f * s);
	EmitPolyOutlined(wb, rightTip, 4, cSilverTop, cSilverBot, cOut, 1.05f * s);

	// Live crackling cyan lightning arc between the magnet poles!
	const float lx0 = base.x - spread + armW * 0.4f;
	const float rx1 = base.x + spread - armW * 0.4f;
	const float poleY = base.y - armH * 0.85f;
	const float arcJitter = (3.4f + 3.2f * chargeBoost) * s;
	if (gb != nullptr)
	{
		gb->AddGlowSprite(base.x, poleY, 17.0f * s, 9.5f * s, MakeColor(62, 224, 255, static_cast<int>(82.0f + 92.0f * chargeBoost)));
	}
	EmitLightningArc(wb, lx0, poleY, rx1, poleY, 6, arcJitter, timeSec,
		MakeColor(48, 198, 255, 225), MakeColor(232, 255, 255, 255), (1.15f + 0.55f * chargeBoost) * s);
	if (chargeBoost > 0.1f)
	{
		EmitLightningArc(wb, lx0, poleY - 1.5f * s, rx1, poleY - 1.5f * s, 5, arcJitter * 1.25f, timeSec * 1.6f + 2.1f,
			MakeColor(168, 128, 255, 190), MakeColor(255, 255, 255, 240), 0.9f * s);
	}
}

void DrawVampireFangsAndEyes(TriBatch& wb, TriBatch* gb, const BonePose& p, const AnimContext& ctx, bool bloodMode)
{
	const float s = (p.mScaleX + p.mScaleY) * 0.5f;
	const Sexy::Color cGlow = bloodMode ? MakeColor(255, 58, 138) : MakeColor(255, 76, 228);
	const Sexy::Color cOutline = MakeColor(48, 12, 62);

	// Twin ivory fangs peeking at snout/lower face.
	const Vec2 f1Base = BoneLocal(p, 8.0f, 6.0f);
	const Vec2 f2Base = BoneLocal(p, 15.0f, 6.0f);
	const Vec2 fang1[3] = { { f1Base.x - 2.6f * s, f1Base.y }, { f1Base.x + 2.6f * s, f1Base.y }, { f1Base.x + 0.4f * s * p.mDirX, f1Base.y + 7.2f * s } };
	const Vec2 fang2[3] = { { f2Base.x - 2.4f * s, f2Base.y }, { f2Base.x + 2.4f * s, f2Base.y }, { f2Base.x + 0.4f * s * p.mDirX, f2Base.y + 6.4f * s } };
	EmitPolyOutlined(wb, fang1, 3, MakeColor(255, 250, 255), MakeColor(224, 210, 232), cOutline, 0.85f * s);
	EmitPolyOutlined(wb, fang2, 3, MakeColor(255, 250, 255), MakeColor(224, 210, 232), cOutline, 0.85f * s);

	// Glowing magenta vampire eye-glints (automatically hidden when asleep or blinking!).
	if (ctx.mEyesOpen)
	{
		const float eyePulse = 0.72f + 0.28f * Pulse01(ctx.mTime, 6.0f, 0.0f);
		const Vec2 e1 = BoneLocal(p, 1.0f, -4.5f);
		const Vec2 e2 = BoneLocal(p, 10.5f, -4.5f);
		if (gb != nullptr)
		{
			gb->AddGlowSprite(e1.x, e1.y, 7.5f * s, 5.5f * s, WithAlpha(cGlow, static_cast<int>(130.0f * eyePulse)));
			gb->AddGlowSprite(e2.x, e2.y, 6.5f * s, 5.0f * s, WithAlpha(cGlow, static_cast<int>(125.0f * eyePulse)));
		}
		EmitDisc(wb, e1.x, e1.y, 2.7f * s, 2.2f * s, 8, MakeColor(255, 240, 255), cGlow);
		EmitDisc(wb, e2.x, e2.y, 2.3f * s, 2.0f * s, 8, MakeColor(255, 240, 255), cGlow);
	}

	// Swirling royal-violet siphon wisps orbiting the cap.
	const int wisps = bloodMode ? 4 : 3;
	for (int i = 0; i < wisps; ++i)
	{
		const float a = ctx.mTime * 2.4f + (static_cast<float>(i) * kTwoPi) / static_cast<float>(wisps);
		const Vec2 wp = BoneLocal(p, std::cos(a) * 26.0f, std::sin(a) * 11.0f - 6.0f);
		if (gb != nullptr)
			gb->AddGlowSprite(wp.x, wp.y, 6.2f * s, 6.2f * s, WithAlpha(cGlow, 118));
		EmitTwinkle(wb, wp.x, wp.y, 4.4f * s, -ctx.mTime * 2.5f + static_cast<float>(i), WithAlpha(cGlow, 235));
	}
}

void DrawSpikeFrostGlints(TriBatch& wb, TriBatch* gb, const BonePose& p, const AnimContext& ctx, bool ultimate)
{
	const int spikeCount = ultimate ? 7 : (ctx.mIsSpikeRock ? 6 : 5);
	const float spanW = ultimate ? 68.0f : (ctx.mIsSpikeRock ? 64.0f : 56.0f);
	const float baseH = ultimate ? 21.0f : (ctx.mIsSpikeRock ? 16.0f : 12.5f);
	const Sexy::Color cOut = ultimate ? MakeColor(24, 34, 92) : MakeColor(22, 62, 112);
	const Sexy::Color cLight = ultimate ? MakeColor(226, 248, 255) : MakeColor(192, 246, 255);
	const Sexy::Color cDark = ultimate ? MakeColor(102, 154, 255) : MakeColor(66, 178, 242);

	if (gb != nullptr)
	{
		// Cold ground mist beneath spikes.
		gb->AddGlowSprite(p.mX, p.mY + 12.0f, spanW * 0.65f, 12.0f, MakeColor(78, 218, 255, ultimate ? 115 : 82));
	}

	for (int i = 0; i < spikeCount; ++i)
	{
		const float u = (static_cast<float>(i) / static_cast<float>(spikeCount - 1)) - 0.5f;
		const float waveLift = std::max(0.0f, std::sin(ctx.mTime * 5.6f - static_cast<float>(i) * 0.9f)) * (3.5f + 9.0f * ctx.mAttack);
		const float sx = p.mX + u * spanW;
		const float sy = p.mY + 12.0f + ((i % 2 == 0) ? 2.5f : -2.0f);
		const float h = baseH + waveLift + ((i == spikeCount / 2) ? 4.5f : 0.0f);
		const float hw = ultimate ? 6.2f : 4.8f;
		EmitIceCrystal(wb, sx, sy, -kHalfPi, hw, h, cLight, cDark, cOut);
		const float glint = Pulse01(ctx.mTime, 6.2f, static_cast<float>(i) * 1.15f);
		if (glint > 0.72f)
		{
			EmitTwinkle(wb, sx, sy - h * 0.92f, 4.6f * (glint - 0.72f) / 0.28f, ctx.mTime * 1.8f, MakeColor(235, 254, 255, 240));
		}
	}
}

// ============================================================================
// Mythic Tier-2 Ultimate Signature 60fps VFX Helpers (100% deterministic!)
// ============================================================================

void GetUltimateHaloColors(int theFusionId, Sexy::Color& outPrimary, Sexy::Color& outSecondary, Sexy::Color& outCore) noexcept
{
	switch (theFusionId)
	{
	case 14: // UltimateBlueGatling
		outPrimary = MakeColor(38, 212, 255);
		outSecondary = MakeColor(255, 224, 96);
		outCore = MakeColor(232, 254, 255);
		break;
	case 15: // UltimateFrostfireTri
		outPrimary = MakeColor(58, 224, 255);
		outSecondary = MakeColor(255, 138, 52);
		outCore = MakeColor(255, 248, 208);
		break;
	case 16: // UltimateFrostfireMelon
		outPrimary = MakeColor(72, 214, 255);
		outSecondary = MakeColor(212, 118, 255);
		outCore = MakeColor(240, 248, 255);
		break;
	case 17: // UltimateSolarCannon
		outPrimary = MakeColor(255, 198, 48);
		outSecondary = MakeColor(255, 68, 52);
		outCore = MakeColor(255, 252, 206);
		break;
	case 18: // UltimateSolarMagnetAegis
		outPrimary = MakeColor(255, 222, 82);
		outSecondary = MakeColor(74, 232, 255);
		outCore = MakeColor(255, 252, 224);
		break;
	case 19: // UltimateIronDevourer
		outPrimary = MakeColor(255, 72, 54);
		outSecondary = MakeColor(255, 186, 58);
		outCore = MakeColor(255, 232, 178);
		break;
	case 20: // UltimateBloodGloom
		outPrimary = MakeColor(255, 58, 146);
		outSecondary = MakeColor(188, 72, 255);
		outCore = MakeColor(255, 222, 244);
		break;
	case 21: // UltimateGlacialSpike
		outPrimary = MakeColor(86, 234, 255);
		outSecondary = MakeColor(214, 158, 255);
		outCore = MakeColor(244, 254, 255);
		break;
	case 30: // ApexOmniPea
		outPrimary = MakeColor(56, 224, 255);
		outSecondary = MakeColor(255, 218, 84);
		outCore = MakeColor(255, 252, 226);
		break;
	case 31: // ApexAstralMelon
		outPrimary = MakeColor(88, 216, 255);
		outSecondary = MakeColor(218, 128, 255);
		outCore = MakeColor(255, 244, 186);
		break;
	case 32: // ApexAbyssalGloom
		outPrimary = MakeColor(255, 58, 148);
		outSecondary = MakeColor(196, 74, 255);
		outCore = MakeColor(255, 224, 118);
		break;
	case 33: // ApexEternalGlacierSpike
		outPrimary = MakeColor(96, 238, 255);
		outSecondary = MakeColor(255, 224, 108);
		outCore = MakeColor(244, 254, 255);
		break;
	case 34: // ApexImmortalAegis
		outPrimary = MakeColor(255, 224, 88);
		outSecondary = MakeColor(72, 234, 255);
		outCore = MakeColor(255, 254, 230);
		break;
	case 35: // ApexDevourerSovereign
	default:
		outPrimary = MakeColor(255, 68, 48);
		outSecondary = MakeColor(255, 198, 66);
		outCore = MakeColor(255, 238, 182);
		break;
	}
}

void DrawFrostPlasmaShells(Sexy::Graphics* g, Sexy::Image* white, Sexy::Image* glow, float cx, float cy, float rx, float ry, float timeSec, float dirX, bool frontPass)
{
	if (white == nullptr)
		return;
	constexpr int kCount = 3;
	const float speed = 2.4f;

	if (glow != nullptr)
	{
		Sexy::GraphicsStateGuard guard(*g);
		g->SetDrawMode(Sexy::Graphics::DRAWMODE_ADDITIVE);
		TriBatch gb(g, glow);
		for (int i = 0; i < kCount; ++i)
		{
			const float ang = timeSec * speed + (static_cast<float>(i) * kTwoPi) / static_cast<float>(kCount);
			const float depth = std::sin(ang);
			if ((depth >= 0.0f) != frontPass)
				continue;
			const float d01 = (depth + 1.0f) * 0.5f;
			const float sc = 0.72f + 0.42f * d01;
			gb.AddGlowSprite(cx + std::cos(ang) * rx, cy + std::sin(ang) * ry,
				11.0f * sc, 9.0f * sc, MakeColor(48, 214, 255, static_cast<int>(82.0f + 68.0f * d01)));
		}
		gb.Flush();
	}

	// Luminous orbital plasma wake behind each shell.
	{
		Sexy::GraphicsStateGuard guard(*g);
		g->SetDrawMode(Sexy::Graphics::DRAWMODE_ADDITIVE);
		TriBatch tb(g, white);
		for (int i = 0; i < kCount; ++i)
		{
			const float ang = timeSec * speed + (static_cast<float>(i) * kTwoPi) / static_cast<float>(kCount);
			const float depth = std::sin(ang);
			if ((depth >= 0.0f) != frontPass)
				continue;
			const float d01 = (depth + 1.0f) * 0.5f;
			const float sc = 0.72f + 0.42f * d01;
			for (int s = 0; s < 5; ++s)
			{
				const float a0 = ang - 0.12f * static_cast<float>(s);
				const float a1 = ang - 0.12f * static_cast<float>(s + 1);
				const float f = 1.0f - static_cast<float>(s) / 5.0f;
				EmitLine(tb, cx + std::cos(a0) * rx, cy + std::sin(a0) * ry,
					cx + std::cos(a1) * rx, cy + std::sin(a1) * ry,
					2.1f * sc * f,
					MakeColor(168, 246, 255, static_cast<int>(185.0f * f)),
					MakeColor(38, 178, 255, static_cast<int>(125.0f * f)));
			}
		}
		tb.Flush();
	}

	// Sculpted miniature frost-plasma shell projectile oriented forward along dirX.
	{
		Sexy::GraphicsStateGuard guard(*g);
		g->SetDrawMode(Sexy::Graphics::DRAWMODE_NORMAL);
		TriBatch wb(g, white);
		const Sexy::Color cInk = MakeColor(18, 42, 86);
		const Sexy::Color cBodyTop = MakeColor(168, 242, 255);
		const Sexy::Color cBodyBot = MakeColor(36, 134, 218);
		const Sexy::Color cGold = MakeColor(255, 224, 96);
		for (int i = 0; i < kCount; ++i)
		{
			const float ang = timeSec * speed + (static_cast<float>(i) * kTwoPi) / static_cast<float>(kCount);
			const float depth = std::sin(ang);
			if ((depth >= 0.0f) != frontPass)
				continue;
			const float d01 = (depth + 1.0f) * 0.5f;
			const float sc = 0.72f + 0.42f * d01;
			const float sx = cx + std::cos(ang) * rx;
			const float sy = cy + std::sin(ang) * ry;
			const float sDir = dirX;
			const Vec2 shell[5] = {
				{ sx - 6.0f * sc * sDir, sy - 2.6f * sc },
				{ sx + 1.8f * sc * sDir, sy - 3.0f * sc },
				{ sx + 7.2f * sc * sDir, sy },
				{ sx + 1.8f * sc * sDir, sy + 3.0f * sc },
				{ sx - 6.0f * sc * sDir, sy + 2.6f * sc }
			};
			EmitPolyOutlined(wb, shell, 5, cBodyTop, cBodyBot, cInk, 0.8f * sc);
			EmitLine(wb, sx - 2.2f * sc * sDir, sy - 2.8f * sc, sx - 2.2f * sc * sDir, sy + 2.8f * sc, 1.0f * sc, cGold);
			EmitDisc(wb, sx + 2.8f * sc * sDir, sy - 0.5f * sc, 2.0f * sc, 1.5f * sc, 8, MakeColor(238, 254, 255), MakeColor(78, 224, 255));
		}
		wb.Flush();
	}
}

void DrawTriStarAstralSigil(Sexy::Graphics* g, Sexy::Image* white, float cx, float cy, float rx, float ry, float timeSec)
{
	if (white == nullptr)
		return;
	Sexy::GraphicsStateGuard guard(*g);
	g->SetDrawMode(Sexy::Graphics::DRAWMODE_ADDITIVE);
	TriBatch tb(g, white);

	const float rotA = timeSec * 0.85f;
	const float rotB = -timeSec * 0.85f + kPi;
	const Sexy::Color cIce = MakeColor(64, 226, 255, 195);
	const Sexy::Color cFire = MakeColor(255, 152, 54, 185);

	auto emitTri = [&](float baseRot, const Sexy::Color& col)
	{
		Vec2 pts[3];
		for (int i = 0; i < 3; ++i)
		{
			const float a = baseRot + (static_cast<float>(i) * kTwoPi) / 3.0f;
			pts[i] = { cx + std::cos(a) * rx, cy + std::sin(a) * ry };
		}
		for (int i = 0; i < 3; ++i)
		{
			const int j = (i + 1) % 3;
			EmitLine(tb, pts[i].x, pts[i].y, pts[j].x, pts[j].y, 1.75f, ScaleAlpha(col, 0.35f));
			EmitLine(tb, pts[i].x, pts[i].y, pts[j].x, pts[j].y, 0.72f, LerpColor(col, MakeColor(255, 255, 255), 0.45f));
		}
		for (int i = 0; i < 3; ++i)
			EmitTwinkle(tb, pts[i].x, pts[i].y, 4.2f, baseRot, col);
	};

	emitTri(rotA, cIce);
	emitTri(rotB, cFire);
	tb.Flush();
}

void DrawTiltedCometRing(Sexy::Graphics* g, Sexy::Image* white, Sexy::Image* glow, float cx, float cy, float rx, float ry, float tiltRad, float timeSec, bool frontPass)
{
	if (white == nullptr)
		return;
	const float ct = std::cos(tiltRad);
	const float st = std::sin(tiltRad);
	auto ringPt = [&](float ang) noexcept -> Vec2 {
		const float lx = std::cos(ang) * rx;
		const float ly = std::sin(ang) * ry;
		return { cx + lx * ct - ly * st, cy + lx * st + ly * ct };
	};

	// Tilted planetary ring ribbon half (back: sin(ang) < 0, front: sin(ang) >= 0).
	{
		Sexy::GraphicsStateGuard guard(*g);
		g->SetDrawMode(Sexy::Graphics::DRAWMODE_ADDITIVE);
		TriBatch tb(g, white);
		constexpr int kSegs = 28;
		for (int i = 0; i < kSegs; ++i)
		{
			const float a0 = (static_cast<float>(i) * kTwoPi) / static_cast<float>(kSegs);
			const float a1 = (static_cast<float>(i + 1) * kTwoPi) / static_cast<float>(kSegs);
			const float midSin = std::sin((a0 + a1) * 0.5f);
			if ((midSin >= 0.0f) != frontPass)
				continue;
			const Vec2 p0 = ringPt(a0);
			const Vec2 p1 = ringPt(a1);
			const float sh = 0.55f + 0.45f * std::cos(a0 * 3.0f - timeSec * 2.2f);
			const Sexy::Color cOuter = LerpColor(MakeColor(68, 214, 255, 130), MakeColor(196, 118, 255, 130), sh);
			const Sexy::Color cCore = LerpColor(MakeColor(224, 252, 255, 225), MakeColor(246, 206, 255, 225), sh);
			const float alphaDepth = frontPass ? 1.0f : 0.62f;
			EmitLine(tb, p0.x, p0.y, p1.x, p1.y, frontPass ? 2.6f : 1.9f, ScaleAlpha(cOuter, alphaDepth));
			EmitLine(tb, p0.x, p0.y, p1.x, p1.y, frontPass ? 0.9f : 0.65f, ScaleAlpha(cCore, alphaDepth));
		}

		// Comet fragment fading debris tails.
		constexpr int kComets = 3;
		const float orbitSpeed = 2.0f;
		for (int c = 0; c < kComets; ++c)
		{
			const float ang = timeSec * orbitSpeed + (static_cast<float>(c) * kTwoPi) / static_cast<float>(kComets);
			const float depth = std::sin(ang);
			if ((depth >= 0.0f) != frontPass)
				continue;
			const float d01 = (depth + 1.0f) * 0.5f;
			const float sc = 0.72f + 0.42f * d01;
			for (int s = 0; s < 6; ++s)
			{
				const Vec2 p0 = ringPt(ang - 0.12f * static_cast<float>(s));
				const Vec2 p1 = ringPt(ang - 0.12f * static_cast<float>(s + 1));
				const float f = 1.0f - static_cast<float>(s) / 6.0f;
				const Sexy::Color tailC = (c % 2 == 0) ? MakeColor(86, 228, 255) : MakeColor(218, 128, 255);
				EmitLine(tb, p0.x, p0.y, p1.x, p1.y, 2.4f * sc * f,
					WithAlpha(LerpColor(tailC, MakeColor(255, 255, 255), 0.35f), static_cast<int>(190.0f * f)),
					WithAlpha(tailC, static_cast<int>(105.0f * f)));
			}
		}
		tb.Flush();
	}

	// Glowing comet fragments.
	if (glow != nullptr)
	{
		Sexy::GraphicsStateGuard guard(*g);
		g->SetDrawMode(Sexy::Graphics::DRAWMODE_ADDITIVE);
		TriBatch gb(g, glow);
		constexpr int kComets = 3;
		const float orbitSpeed = 2.0f;
		for (int c = 0; c < kComets; ++c)
		{
			const float ang = timeSec * orbitSpeed + (static_cast<float>(c) * kTwoPi) / static_cast<float>(kComets);
			if ((std::sin(ang) >= 0.0f) != frontPass)
				continue;
			const Vec2 pos = ringPt(ang);
			const float d01 = (std::sin(ang) + 1.0f) * 0.5f;
			const float sc = 0.72f + 0.42f * d01;
			gb.AddGlowSprite(pos.x, pos.y, 11.5f * sc, 11.5f * sc,
				(c % 2 == 0) ? MakeColor(78, 224, 255, 138) : MakeColor(214, 122, 255, 138));
		}
		gb.Flush();
	}
	{
		Sexy::GraphicsStateGuard guard(*g);
		g->SetDrawMode(Sexy::Graphics::DRAWMODE_NORMAL);
		TriBatch wb(g, white);
		constexpr int kComets = 3;
		const float orbitSpeed = 2.0f;
		const Sexy::Color cInk = MakeColor(24, 28, 76);
		for (int c = 0; c < kComets; ++c)
		{
			const float ang = timeSec * orbitSpeed + (static_cast<float>(c) * kTwoPi) / static_cast<float>(kComets);
			const float depth = std::sin(ang);
			if ((depth >= 0.0f) != frontPass)
				continue;
			const Vec2 pos = ringPt(ang);
			const float d01 = (depth + 1.0f) * 0.5f;
			const float sc = 0.72f + 0.42f * d01;
			const Sexy::Color cTop = (c % 2 == 0) ? MakeColor(224, 252, 255) : MakeColor(248, 224, 255);
			const Sexy::Color cBot = (c % 2 == 0) ? MakeColor(52, 168, 248) : MakeColor(168, 78, 248);
			EmitDiamond(wb, pos.x, pos.y, 5.2f * sc, 4.4f * sc, ang + timeSec * 1.4f, cTop, cBot, cInk, 0.85f * sc);
			EmitTwinkle(wb, pos.x, pos.y, 4.6f * sc, -timeSec * 2.1f, MakeColor(255, 255, 255, 235));
		}
		wb.Flush();
	}
}

void DrawSolarCoronaRays(Sexy::Graphics* g, Sexy::Image* white, Sexy::Image* glow, float cx, float cy, float innerR, float outerR, float timeSec, float surge01)
{
	if (white == nullptr)
		return;
	const float pulse = 1.0f + 0.16f * surge01 + 0.06f * std::sin(timeSec * 4.5f);
	if (glow != nullptr)
	{
		Sexy::GraphicsStateGuard guard(*g);
		g->SetDrawMode(Sexy::Graphics::DRAWMODE_ADDITIVE);
		TriBatch gb(g, glow);
		gb.AddGlowSprite(cx, cy, outerR * 1.18f * pulse, outerR * 1.15f * pulse, MakeColor(255, 138, 36, 118));
		gb.AddGlowSprite(cx, cy, outerR * 0.72f * pulse, outerR * 0.72f * pulse, MakeColor(255, 228, 108, 128));
		gb.Flush();
	}

	Sexy::GraphicsStateGuard guard(*g);
	g->SetDrawMode(Sexy::Graphics::DRAWMODE_ADDITIVE);
	TriBatch tb(g, white);
	constexpr int kRays = 12;
	const float baseRot = timeSec * 0.72f;
	for (int i = 0; i < kRays; ++i)
	{
		const bool major = (i % 2 == 0);
		const float ang = baseRot + (static_cast<float>(i) * kTwoPi) / static_cast<float>(kRays);
		const float dx = std::cos(ang), dy = std::sin(ang);
		const float px = -dy, py = dx;
		const float rayLen = (major ? outerR : outerR * 0.76f) * pulse *
			(0.92f + 0.12f * std::sin(timeSec * 5.2f + static_cast<float>(i) * 1.3f));
		const float hw = major ? 5.8f : 3.6f;
		const uint32_t cBase = PackColor(major ? MakeColor(255, 228, 118, 195) : MakeColor(255, 116, 46, 170));
		const uint32_t cMid = PackColor(major ? MakeColor(255, 148, 38, 150) : MakeColor(255, 62, 42, 125));
		const uint32_t cTip = PackColor(MakeColor(255, 72, 32, 0));
		const float bx = cx + dx * innerR;
		const float by = cy + dy * innerR;
		const float tx = cx + dx * rayLen;
		const float ty = cy + dy * rayLen;
		tb.AddTriFlat(bx - px * hw, by - py * hw, cMid, tx, ty, cTip, bx, by, cBase);
		tb.AddTriFlat(bx, by, cBase, tx, ty, cTip, bx + px * hw, by + py * hw, cMid);
	}
	EmitEllipseOutline(tb, cx, cy, innerR + 4.0f, innerR + 4.0f, 24, 1.35f, MakeColor(255, 232, 122, 185));
	tb.Flush();
}

void DrawAegisEnergyDome(Sexy::Graphics* g, Sexy::Image* white, Sexy::Image* glow, float cx, float baseY, float rx, float ry, float timeSec, bool frontPass)
{
	if (white == nullptr)
		return;
	const float pulse = 0.78f + 0.22f * std::sin(timeSec * 3.8f);

	if (!frontPass)
	{
		if (glow != nullptr)
		{
			Sexy::GraphicsStateGuard guard(*g);
			g->SetDrawMode(Sexy::Graphics::DRAWMODE_ADDITIVE);
			TriBatch gb(g, glow);
			gb.AddGlowSprite(cx, baseY - ry * 0.45f, rx * 1.18f, ry * 0.78f,
				MakeColor(82, 224, 255, static_cast<int>(54.0f * pulse)));
			gb.Flush();
		}
		return;
	}

	Sexy::GraphicsStateGuard guard(*g);
	g->SetDrawMode(Sexy::Graphics::DRAWMODE_ADDITIVE);
	TriBatch tb(g, white);

	// Outer shimmering arched golden-cyan barrier shell.
	constexpr int kArcSegs = 20;
	for (int i = 0; i < kArcSegs; ++i)
	{
		const float t0 = static_cast<float>(i) / static_cast<float>(kArcSegs);
		const float t1 = static_cast<float>(i + 1) / static_cast<float>(kArcSegs);
		const float a0 = kPi + t0 * kPi;
		const float a1 = kPi + t1 * kPi;
		const float x0 = cx + std::cos(a0) * rx;
		const float y0 = baseY + std::sin(a0) * ry;
		const float x1 = cx + std::cos(a1) * rx;
		const float y1 = baseY + std::sin(a1) * ry;
		const float shimmer = 0.5f + 0.5f * std::sin(t0 * 8.0f - timeSec * 4.0f);
		const Sexy::Color rimCol = LerpColor(MakeColor(72, 228, 255), MakeColor(255, 226, 98), shimmer);
		EmitLine(tb, x0, y0, x1, y1, 2.2f, WithAlpha(rimCol, static_cast<int>(82.0f * pulse)));
		EmitLine(tb, x0, y0, x1, y1, 0.72f, WithAlpha(LerpColor(rimCol, MakeColor(255, 255, 255), 0.48f), static_cast<int>(192.0f * pulse)));
	}

	// Subtle hexagonal shield ribs curving gracefully across the arch shoulders.
	const float hexAlpha = 0.24f + 0.16f * pulse;
	const Sexy::Color hexCol = ScaleAlpha(MakeColor(102, 236, 255), hexAlpha);
	const Sexy::Color goldRib = ScaleAlpha(MakeColor(255, 224, 108), hexAlpha * 0.9f);
	for (int k = -1; k <= 1; ++k)
	{
		const float ang = -kHalfPi + static_cast<float>(k) * 0.62f;
		const float hx = cx + std::cos(ang) * (rx * 0.74f);
		const float hy = baseY + std::sin(ang) * (ry * 0.78f);
		const float hr = 8.2f;
		for (int s = 0; s < 6; ++s)
		{
			const float ha0 = (static_cast<float>(s) * kTwoPi) / 6.0f + kHalfPi * 0.5f;
			const float ha1 = (static_cast<float>(s + 1) * kTwoPi) / 6.0f + kHalfPi * 0.5f;
			EmitLine(tb, hx + std::cos(ha0) * hr, hy + std::sin(ha0) * hr * 0.85f,
				hx + std::cos(ha1) * hr, hy + std::sin(ha1) * hr * 0.85f,
				0.55f, (k == 0) ? goldRib : hexCol);
		}
	}

	// Twin base anchor diamond pips securing the barrier arch to the ground.
	EmitTwinkle(tb, cx - rx, baseY, 4.8f, timeSec * 1.4f, MakeColor(255, 228, 118, 220));
	EmitTwinkle(tb, cx + rx, baseY, 4.8f, -timeSec * 1.4f, MakeColor(96, 236, 255, 220));
	tb.Flush();
}

void DrawSteelFangAuraRing(Sexy::Graphics* g, Sexy::Image* white, float cx, float cy, float rx, float ry, float timeSec)
{
	if (white == nullptr)
		return;
	Sexy::GraphicsStateGuard guard(*g);
	g->SetDrawMode(Sexy::Graphics::DRAWMODE_NORMAL);
	TriBatch wb(g, white);
	constexpr int kFangs = 12;
	const float rot = timeSec * 0.52f;
	const Sexy::Color cInk = MakeColor(28, 14, 22);
	const Sexy::Color cSteel = MakeColor(92, 92, 112);
	const Sexy::Color cEdge = MakeColor(255, 76, 56);
	const Sexy::Color cTip = MakeColor(255, 206, 102);
	for (int i = 0; i < kFangs; ++i)
	{
		const float a = rot + (static_cast<float>(i) * kTwoPi) / static_cast<float>(kFangs);
		const float dx = std::cos(a), dy = std::sin(a);
		const float px = -dy, py = dx;
		const float flare = (i % 2 == 0) ? 1.0f : 0.72f;
		const float len = (7.5f + 2.5f * std::sin(timeSec * 5.0f + static_cast<float>(i))) * flare;
		const float bx = cx + dx * rx;
		const float by = cy + dy * ry;
		const Vec2 fang[3] = {
			{ bx - px * 4.2f, by - py * 2.2f },
			{ bx + dx * len, by + dy * (len * 0.45f) - 2.4f * flare },
			{ bx + px * 4.2f, by + py * 2.2f }
		};
		EmitPolyOutlined(wb, fang, 3, (i % 2 == 0) ? cTip : cEdge, cSteel, cInk, 0.75f);
	}
	wb.Flush();
}

void DrawOrbitingSpikeShards(Sexy::Graphics* g, Sexy::Image* white, Sexy::Image* glow, float cx, float cy, float rx, float ry, float timeSec, bool frontPass)
{
	if (white == nullptr)
		return;
	constexpr int kShards = 4;
	const float speed = 2.35f;

	if (glow != nullptr)
	{
		Sexy::GraphicsStateGuard guard(*g);
		g->SetDrawMode(Sexy::Graphics::DRAWMODE_ADDITIVE);
		TriBatch gb(g, glow);
		for (int i = 0; i < kShards; ++i)
		{
			const float ang = timeSec * speed + (static_cast<float>(i) * kTwoPi) / static_cast<float>(kShards);
			if ((std::sin(ang) >= 0.0f) != frontPass)
				continue;
			const float sc = 0.72f + 0.40f * ((std::sin(ang) + 1.0f) * 0.5f);
			gb.AddGlowSprite(cx + std::cos(ang) * rx, cy + std::sin(ang) * ry,
				9.5f * sc, 9.5f * sc, MakeColor(255, 76, 48, 118));
		}
		gb.Flush();
	}

	Sexy::GraphicsStateGuard guard(*g);
	g->SetDrawMode(Sexy::Graphics::DRAWMODE_NORMAL);
	TriBatch wb(g, white);
	const Sexy::Color cInk = MakeColor(28, 14, 18);
	const Sexy::Color cSteelLight = MakeColor(218, 212, 224);
	const Sexy::Color cSteelDark = MakeColor(66, 62, 78);
	const Sexy::Color cCrimson = MakeColor(255, 72, 52);
	for (int i = 0; i < kShards; ++i)
	{
		const float ang = timeSec * speed + (static_cast<float>(i) * kTwoPi) / static_cast<float>(kShards);
		const float depth = std::sin(ang);
		if ((depth >= 0.0f) != frontPass)
			continue;
		const float d01 = (depth + 1.0f) * 0.5f;
		const float sc = 0.72f + 0.40f * d01;
		const float sx = cx + std::cos(ang) * rx;
		const float sy = cy + std::sin(ang) * ry;
		EmitIceCrystal(wb, sx, sy, -kHalfPi + std::cos(ang) * 0.55f, 3.6f * sc, 11.5f * sc,
			LerpColor(cSteelLight, cCrimson, 0.25f), cSteelDark, cInk);
		EmitDiamond(wb, sx, sy - 2.0f * sc, 2.0f * sc, 2.0f * sc, ang, MakeColor(255, 216, 102), cCrimson, cInk, 0.5f);
	}
	wb.Flush();
}

void DrawAbyssalMandala(Sexy::Graphics* g, Sexy::Image* white, float cx, float cy, float rx, float ry, float timeSec)
{
	if (white == nullptr)
		return;
	Sexy::GraphicsStateGuard guard(*g);
	g->SetDrawMode(Sexy::Graphics::DRAWMODE_ADDITIVE);
	TriBatch tb(g, white);

	const float rotA = timeSec * 0.55f;
	const float rotB = -timeSec * 0.85f;
	const Sexy::Color cViolet = MakeColor(192, 74, 255, 165);
	const Sexy::Color cCrimson = MakeColor(255, 52, 132, 185);

	// 8-point intersecting abyssal octagram squares.
	for (int sq = 0; sq < 2; ++sq)
	{
		const float baseR = (sq == 0) ? rotA : (rotA + kPi * 0.25f);
		const Sexy::Color col = (sq == 0) ? cCrimson : cViolet;
		for (int i = 0; i < 4; ++i)
		{
			const float a0 = baseR + static_cast<float>(i) * kHalfPi;
			const float a1 = baseR + static_cast<float>(i + 1) * kHalfPi;
			EmitLine(tb, cx + std::cos(a0) * rx, cy + std::sin(a0) * ry,
				cx + std::cos(a1) * rx, cy + std::sin(a1) * ry, 1.0f, col);
		}
	}

	// 8 glowing lotus petal pips radiating around the inner ring.
	for (int i = 0; i < 8; ++i)
	{
		const float a = rotB + (static_cast<float>(i) * kTwoPi) / 8.0f;
		const float px = cx + std::cos(a) * (rx * 0.72f);
		const float py = cy + std::sin(a) * (ry * 0.72f);
		EmitDiamond(tb, px, py, 3.2f, 2.2f, a, MakeColor(255, 152, 212, 215), cViolet, Sexy::Color(0, 0, 0, 0), 0.0f);
	}
	tb.Flush();
}

void DrawPhantomSoulWisps(Sexy::Graphics* g, Sexy::Image* white, Sexy::Image* glow, float cx, float cy, float rx, float ry, float timeSec, bool frontPass)
{
	if (white == nullptr)
		return;
	constexpr int kWisps = 4;
	const float speed = 1.85f;

	if (glow != nullptr)
	{
		Sexy::GraphicsStateGuard guard(*g);
		g->SetDrawMode(Sexy::Graphics::DRAWMODE_ADDITIVE);
		TriBatch gb(g, glow);
		for (int i = 0; i < kWisps; ++i)
		{
			const float ang = timeSec * speed + (static_cast<float>(i) * kTwoPi) / static_cast<float>(kWisps);
			if ((std::sin(ang) >= 0.0f) != frontPass)
				continue;
			const float d01 = (std::sin(ang) + 1.0f) * 0.5f;
			const float sc = 0.74f + 0.36f * d01;
			const float wx = cx + std::cos(ang) * rx;
			const float wy = cy + std::sin(ang) * ry + std::sin(timeSec * 4.5f + static_cast<float>(i) * 1.9f) * 3.5f;
			gb.AddGlowSprite(wx, wy, 11.5f * sc, 11.5f * sc, MakeColor(214, 52, 168, 128));
		}
		gb.Flush();
	}

	// Trailing spectral comet tails.
	{
		Sexy::GraphicsStateGuard guard(*g);
		g->SetDrawMode(Sexy::Graphics::DRAWMODE_ADDITIVE);
		TriBatch tb(g, white);
		for (int i = 0; i < kWisps; ++i)
		{
			const float ang = timeSec * speed + (static_cast<float>(i) * kTwoPi) / static_cast<float>(kWisps);
			if ((std::sin(ang) >= 0.0f) != frontPass)
				continue;
			const float d01 = (std::sin(ang) + 1.0f) * 0.5f;
			const float sc = 0.74f + 0.36f * d01;
			for (int s = 0; s < 5; ++s)
			{
				const float a0 = ang - 0.13f * static_cast<float>(s);
				const float a1 = ang - 0.13f * static_cast<float>(s + 1);
				const float yOff0 = std::sin(timeSec * 4.5f + static_cast<float>(i) * 1.9f - 0.3f * static_cast<float>(s)) * 3.5f;
				const float yOff1 = std::sin(timeSec * 4.5f + static_cast<float>(i) * 1.9f - 0.3f * static_cast<float>(s + 1)) * 3.5f;
				const float f = 1.0f - static_cast<float>(s) / 5.0f;
				EmitLine(tb, cx + std::cos(a0) * rx, cy + std::sin(a0) * ry + yOff0,
					cx + std::cos(a1) * rx, cy + std::sin(a1) * ry + yOff1,
					2.6f * sc * f,
					MakeColor(232, 92, 212, static_cast<int>(165.0f * f)),
					MakeColor(124, 34, 186, static_cast<int>(90.0f * f)));
			}
		}
		tb.Flush();
	}

	// Dark-amethyst ghostly wisp heads + 2 glowing crimson-white pinpoint eyes!
	{
		Sexy::GraphicsStateGuard guard(*g);
		g->SetDrawMode(Sexy::Graphics::DRAWMODE_NORMAL);
		TriBatch wb(g, white);
		const Sexy::Color cRim = MakeColor(255, 76, 172);
		const Sexy::Color cBody = MakeColor(48, 12, 68, 240);
		const Sexy::Color cEye = MakeColor(255, 232, 248);
		for (int i = 0; i < kWisps; ++i)
		{
			const float ang = timeSec * speed + (static_cast<float>(i) * kTwoPi) / static_cast<float>(kWisps);
			const float depth = std::sin(ang);
			if ((depth >= 0.0f) != frontPass)
				continue;
			const float d01 = (depth + 1.0f) * 0.5f;
			const float sc = 0.74f + 0.36f * d01;
			const float wx = cx + std::cos(ang) * rx;
			const float wy = cy + std::sin(ang) * ry + std::sin(timeSec * 4.5f + static_cast<float>(i) * 1.9f) * 3.5f;
			EmitDisc(wb, wx, wy, 5.4f * sc, 5.8f * sc, 10, cRim, WithAlpha(cRim, 140));
			EmitDisc(wb, wx, wy, 4.4f * sc, 4.8f * sc, 10, MakeColor(102, 24, 118, 244), cBody);
			// Glowing mischievous eyes on each orbiting phantom wisp!
			EmitDisc(wb, wx - 1.6f * sc, wy - 0.6f * sc, 1.35f * sc, 1.1f * sc, 6, cEye, MakeColor(255, 62, 138));
			EmitDisc(wb, wx + 1.6f * sc, wy - 0.6f * sc, 1.35f * sc, 1.1f * sc, 6, cEye, MakeColor(255, 62, 138));
		}
		wb.Flush();
	}
}

void DrawGlacierSpireAura(Sexy::Graphics* g, Sexy::Image* white, Sexy::Image* glow, float cx, float baseY, float timeSec)
{
	if (white == nullptr)
		return;
	static constexpr float kOffsets[5] = { -28.0f, -15.0f, 0.0f, 15.0f, 28.0f };
	static constexpr float kHeights[5] = { 34.0f, 48.0f, 64.0f, 48.0f, 34.0f };
	static constexpr float kWidths[5]  = { 4.2f, 5.4f, 7.2f, 5.4f, 4.2f };

	if (glow != nullptr)
	{
		Sexy::GraphicsStateGuard guard(*g);
		g->SetDrawMode(Sexy::Graphics::DRAWMODE_ADDITIVE);
		TriBatch gb(g, glow);
		gb.AddGlowSprite(cx, baseY - 26.0f, 38.0f, 34.0f, MakeColor(86, 224, 255, 84));
		gb.AddGlowSprite(cx, baseY - 38.0f, 18.0f, 38.0f, MakeColor(208, 178, 255, 76));
		gb.Flush();
	}

	Sexy::GraphicsStateGuard guard(*g);
	g->SetDrawMode(Sexy::Graphics::DRAWMODE_ADDITIVE);
	TriBatch tb(g, white);

	// 5 towering translucent crystalline cyan-diamond light pillars.
	for (int i = 0; i < 5; ++i)
	{
		const float shimmer = 0.72f + 0.28f * std::sin(timeSec * 3.8f + static_cast<float>(i) * 1.2f);
		const float px = cx + kOffsets[i];
		const float h = kHeights[i] * (0.94f + 0.08f * shimmer);
		const float hw = kWidths[i];
		const uint32_t cBase = PackColor(MakeColor(82, 228, 255, static_cast<int>(130.0f * shimmer)));
		const uint32_t cMid = PackColor(i == 2
			? MakeColor(216, 178, 255, static_cast<int>(92.0f * shimmer))
			: MakeColor(112, 238, 255, static_cast<int>(82.0f * shimmer)));
		const uint32_t cTop = PackColor(MakeColor(232, 252, 255, 0));
		tb.AddTriFlat(px - hw, baseY, cBase, px, baseY - h, cTop, px + hw, baseY, cBase);
		tb.AddQuadFlat(px - hw * 0.45f, baseY, cMid, px + hw * 0.45f, baseY, cMid,
			px + hw * 0.25f, baseY - h * 0.85f, cTop, px - hw * 0.25f, baseY - h * 0.85f, cTop);
		EmitLine(tb, px, baseY, px, baseY - h * 0.92f, 0.75f,
			MakeColor(238, 254, 255, static_cast<int>(175.0f * shimmer)), MakeColor(238, 254, 255, 0));
	}

	// Swirling frost vortex: 3 crisp spiral wind-ribbons around the base.
	for (int r = 0; r < 3; ++r)
	{
		const float baseAng = timeSec * 3.2f + (static_cast<float>(r) * kTwoPi) / 3.0f;
		for (int s = 0; s < 6; ++s)
		{
			const float a0 = baseAng - 0.22f * static_cast<float>(s);
			const float a1 = baseAng - 0.22f * static_cast<float>(s + 1);
			const float f = 1.0f - static_cast<float>(s) / 6.0f;
			const float radX0 = 36.0f - static_cast<float>(s) * 2.2f;
			const float radX1 = 36.0f - static_cast<float>(s + 1) * 2.2f;
			EmitLine(tb, cx + std::cos(a0) * radX0, baseY + 2.0f + std::sin(a0) * 10.5f,
				cx + std::cos(a1) * radX1, baseY + 2.0f + std::sin(a1) * 10.5f,
				1.6f * f, MakeColor(218, 252, 255, static_cast<int>(185.0f * f)),
				MakeColor(86, 224, 255, static_cast<int>(90.0f * f)));
		}
	}
	tb.Flush();
}

// ============================================================================
// M8 Tier-3 Grand Apex Sovereign 60fps VFX Helpers (100% deterministic!)
// ============================================================================

void DrawSovereignApexHaloBack(
	Sexy::Graphics* g,
	Sexy::Image* white,
	Sexy::Image* glow,
	float cx,
	float cy,
	const Sexy::Color& primary,
	const Sexy::Color& secondary,
	float timeSec)
{
	// Base astral circle slightly expanded for Sovereign presence.
	LevelingVfx::DrawAstralHaloBack(g, cx, cy, 48.0f, 16.0f, primary, secondary, timeSec);

	// Soft single-tap ApexPrismatic radial bloom (mGlowImage Gaussian mask only!).
	if (glow != nullptr)
	{
		Sexy::GraphicsStateGuard guard(*g);
		g->SetDrawMode(Sexy::Graphics::DRAWMODE_ADDITIVE);
		g->SetImageFilter(Sexy::ImageFilter::ApexPrismatic);
		TriBatch gb(g, glow);
		const float pulse = 0.90f + 0.10f * std::sin(timeSec * 3.4f);
		gb.AddGlowSprite(cx, cy - 2.0f, 56.0f * pulse, 21.0f * pulse, WithAlpha(primary, 92));
		gb.AddGlowSprite(cx, cy - 18.0f, 34.0f * pulse, 30.0f * pulse, WithAlpha(secondary, 48));
		gb.Flush();
	}

	if (white == nullptr)
		return;

	Sexy::GraphicsStateGuard guard(*g);
	g->SetDrawMode(Sexy::Graphics::DRAWMODE_ADDITIVE);
	TriBatch tb(g, white);

	// Outer golden solar-violet crown ring (counter-rotating 12-segment dodecagram halo).
	const float rx = 54.0f + 2.0f * std::sin(timeSec * 2.8f);
	const float ry = 18.0f + 0.8f * std::sin(timeSec * 2.8f);
	const float rot = -timeSec * 0.42f;
	const Sexy::Color cGold = MakeColor(255, 226, 98, 205);
	const Sexy::Color cViolet = MakeColor(204, 118, 255, 185);
	constexpr int kArcs = 12;
	const float arcStep = kTwoPi / static_cast<float>(kArcs);
	const float arcLen = arcStep * 0.68f;
	for (int i = 0; i < kArcs; ++i)
	{
		const float a0 = rot + static_cast<float>(i) * arcStep;
		const float a1 = a0 + arcLen;
		const Sexy::Color col = (i % 2 == 0) ? cGold : cViolet;
		const float x0 = cx + std::cos(a0) * rx;
		const float y0 = cy + std::sin(a0) * ry;
		const float x1 = cx + std::cos(a1) * rx;
		const float y1 = cy + std::sin(a1) * ry;
		EmitLine(tb, x0, y0, x1, y1, 1.85f, ScaleAlpha(col, 0.42f));
		EmitLine(tb, x0, y0, x1, y1, 0.68f, LerpColor(col, MakeColor(255, 255, 255, 230), 0.45f));

		const float pipA = a1 + (arcStep - arcLen) * 0.5f;
		const float px = cx + std::cos(pipA) * (rx + 1.5f);
		const float py = cy + std::sin(pipA) * (ry + 0.5f);
		EmitDiamond(tb, px, py, 2.4f, 1.9f, pipA, col, ScaleAlpha(col, 0.55f), Sexy::Color(0, 0, 0, 0), 0.0f);
	}

	// Radiant ascending motes looping smoothly around the Sovereign ring.
	constexpr int kMotes = 10;
	for (int i = 0; i < kMotes; ++i)
	{
		const float fi = static_cast<float>(i);
		const float speed = 0.44f + 0.05f * static_cast<float>(i % 4);
		const float life = std::fmod(std::abs(timeSec * speed + fi * 0.10f), 1.0f);
		const float a = fi * 2.39996323f + timeSec * 0.30f;
		const float mx = cx + std::cos(a) * (rx * 0.88f) + std::sin(life * kTwoPi + fi) * 4.5f;
		const float my = cy + std::sin(a) * (ry * 0.82f) - life * (44.0f + 16.0f * static_cast<float>(i % 2));
		const float fade = std::sin(life * kPi);
		const Sexy::Color mc = (i % 3 == 0) ? cGold : ((i % 3 == 1) ? primary : cViolet);
		EmitTwinkle(tb, mx, my, (2.4f + 2.8f * fade), timeSec * 2.1f + fi, ScaleAlpha(LerpColor(mc, MakeColor(255, 255, 255), 0.42f), fade));
	}
	tb.Flush();
}

void DrawTriProngedCelestialHalo(Sexy::Graphics* g, Sexy::Image* white, Sexy::Image* glow, float cx, float cy, float radius, float timeSec, float attack01)
{
	if (white == nullptr)
		return;
	const float pulse = 1.0f + 0.12f * attack01 + 0.05f * std::sin(timeSec * 4.2f);
	const float r = radius * pulse;

	if (glow != nullptr)
	{
		Sexy::GraphicsStateGuard guard(*g);
		g->SetDrawMode(Sexy::Graphics::DRAWMODE_ADDITIVE);
		g->SetImageFilter(Sexy::ImageFilter::ApexPrismatic);
		TriBatch gb(g, glow);
		gb.AddGlowSprite(cx, cy, r * 1.15f, r * 1.05f, MakeColor(68, 224, 255, 110));
		gb.Flush();
	}

	Sexy::GraphicsStateGuard guard(*g);
	g->SetDrawMode(Sexy::Graphics::DRAWMODE_ADDITIVE);
	TriBatch tb(g, white);

	const float baseRot = timeSec * 0.62f;
	for (int p = 0; p < 3; ++p)
	{
		const float prongA = baseRot + (static_cast<float>(p) * kTwoPi) / 3.0f;
		const Sexy::Color pCol = (p == 0) ? MakeColor(68, 226, 255, 215)
			: (p == 1) ? MakeColor(255, 218, 86, 215)
			: MakeColor(255, 86, 98, 205);
		const float dx = std::cos(prongA), dy = std::sin(prongA);
		const float px = -dy, py = dx;
		const float bx = cx + dx * (r * 0.46f);
		const float by = cy + dy * (r * 0.46f);
		const float tx = cx + dx * (r * 1.24f);
		const float ty = cy + dy * (r * 1.24f);
		const float hw = 6.4f;

		// Tapered celestial prong blade.
		tb.AddTriFlat(bx - px * hw, by - py * hw, PackColor(ScaleAlpha(pCol, 0.35f)),
			tx, ty, PackColor(MakeColor(255, 252, 232, 0)),
			bx, by, PackColor(pCol));
		tb.AddTriFlat(bx, by, PackColor(pCol),
			tx, ty, PackColor(MakeColor(255, 252, 232, 0)),
			bx + px * hw, by + py * hw, PackColor(ScaleAlpha(pCol, 0.35f)));
		EmitLine(tb, bx, by, tx, ty, 1.0f, LerpColor(pCol, MakeColor(255, 255, 255), 0.55f));
		EmitTwinkle(tb, tx, ty, 5.4f, prongA + timeSec * 2.2f, pCol);

		// Sweeping curved arc linking neighboring prongs.
		constexpr int kSegs = 7;
		const float span = kTwoPi / 3.0f * 0.72f;
		for (int s = 0; s < kSegs; ++s)
		{
			const float a0 = prongA + 0.14f + span * (static_cast<float>(s) / static_cast<float>(kSegs));
			const float a1 = prongA + 0.14f + span * (static_cast<float>(s + 1) / static_cast<float>(kSegs));
			const float f = std::sin(((static_cast<float>(s) + 0.5f) / static_cast<float>(kSegs)) * kPi);
			EmitLine(tb, cx + std::cos(a0) * r, cy + std::sin(a0) * r,
				cx + std::cos(a1) * r, cy + std::sin(a1) * r,
				1.6f * (0.4f + 0.6f * f), ScaleAlpha(pCol, 0.75f * f));
		}
	}
	tb.Flush();
}

void DrawApexOmniTriOrbs(Sexy::Graphics* g, Sexy::Image* white, Sexy::Image* glow, float cx, float cy, float rx, float ry, float timeSec, bool frontPass)
{
	if (white == nullptr)
		return;
	constexpr int kOrbs = 6;
	const float speed = 2.15f;

	if (glow != nullptr)
	{
		Sexy::GraphicsStateGuard guard(*g);
		g->SetDrawMode(Sexy::Graphics::DRAWMODE_ADDITIVE);
		g->SetImageFilter(Sexy::ImageFilter::ApexPrismatic);
		TriBatch gb(g, glow);
		for (int i = 0; i < kOrbs; ++i)
		{
			const float ang = timeSec * speed + (static_cast<float>(i) * kTwoPi) / static_cast<float>(kOrbs);
			const float depth = std::sin(ang);
			if ((depth >= 0.0f) != frontPass)
				continue;
			const float d01 = (depth + 1.0f) * 0.5f;
			const float sc = 0.72f + 0.42f * d01;
			const Sexy::Color orbGlow = (i % 3 == 0) ? MakeColor(52, 222, 255, 138)
				: (i % 3 == 1) ? MakeColor(255, 68, 78, 132)
				: MakeColor(255, 222, 76, 138);
			gb.AddGlowSprite(cx + std::cos(ang) * rx, cy + std::sin(ang) * ry, 10.5f * sc, 10.5f * sc, orbGlow);
		}
		gb.Flush();
	}

	Sexy::GraphicsStateGuard guard(*g);
	g->SetDrawMode(Sexy::Graphics::DRAWMODE_NORMAL);
	TriBatch wb(g, white);
	for (int i = 0; i < kOrbs; ++i)
	{
		const float ang = timeSec * speed + (static_cast<float>(i) * kTwoPi) / static_cast<float>(kOrbs);
		const float depth = std::sin(ang);
		if ((depth >= 0.0f) != frontPass)
			continue;
		const float d01 = (depth + 1.0f) * 0.5f;
		const float sc = 0.72f + 0.42f * d01;
		const float ox = cx + std::cos(ang) * rx;
		const float oy = cy + std::sin(ang) * ry;
		if (i % 3 == 0)
		{
			// Blue-flame orb
			EmitRoundDot(wb, ox, oy, 4.4f * sc, MakeColor(76, 226, 255), MakeColor(18, 52, 118), 0.85f * sc);
			EmitDisc(wb, ox, oy - 1.2f * sc, 2.2f * sc, 2.8f * sc, 8, MakeColor(236, 254, 255), MakeColor(56, 198, 255));
		}
		else if (i % 3 == 1)
		{
			// Cherry-blast orb
			EmitRoundDot(wb, ox, oy, 4.3f * sc, MakeColor(255, 62, 74), MakeColor(84, 14, 22), 0.85f * sc);
			EmitDisc(wb, ox - 1.2f * sc, oy - 1.2f * sc, 1.5f * sc, 1.2f * sc, 6, MakeColor(255, 224, 228), MakeColor(255, 118, 128));
			EmitTwinkle(wb, ox + 1.5f * sc, oy - 4.2f * sc, 2.8f * sc, timeSec * 8.0f + static_cast<float>(i), MakeColor(255, 214, 86, 235));
		}
		else
		{
			// Sun-core orb
			EmitRoundDot(wb, ox, oy, 4.4f * sc, MakeColor(255, 224, 72), MakeColor(118, 66, 14), 0.85f * sc);
			EmitStar(wb, ox, oy, 3.8f * sc, 1.8f * sc, 6, timeSec * 3.0f + static_cast<float>(i),
				MakeColor(255, 254, 228), MakeColor(255, 192, 38), MakeColor(126, 68, 14), 0.4f);
		}
	}
	wb.Flush();
}

void DrawApexOmniTripleBarrelAura(Sexy::Graphics* g, Sexy::Image* white, Sexy::Image* glow, const BonePose& headPose, float timeSec, float attack01)
{
	const Vec2 mz = BoneLocal(headPose, 25.0f, -1.5f);
	if (glow != nullptr)
	{
		Sexy::GraphicsStateGuard guard(*g);
		g->SetDrawMode(Sexy::Graphics::DRAWMODE_ADDITIVE);
		g->SetImageFilter(Sexy::ImageFilter::ApexPrismatic);
		TriBatch gb(g, glow);
		const float br = 22.0f + 11.0f * attack01 + 2.5f * std::sin(timeSec * 8.0f);
		gb.AddGlowSprite(mz.x, mz.y, br, br, MakeColor(62, 226, 255, static_cast<int>(148.0f + 82.0f * attack01)));
		gb.Flush();
	}

	if (white == nullptr)
		return;

	Sexy::GraphicsStateGuard guard(*g);
	g->SetDrawMode(Sexy::Graphics::DRAWMODE_ADDITIVE);
	TriBatch tb(g, white);

	// Blazing triple concentric sapphire-gold muzzle aura rings.
	const float r1 = 8.5f + 4.5f * attack01;
	const float r2 = 13.0f + 6.0f * attack01;
	const float r3 = 17.5f + 7.5f * attack01;
	EmitEllipseOutline(tb, mz.x, mz.y, r1, r1, 16, 1.15f, MakeColor(224, 252, 255, 225));
	EmitEllipseOutline(tb, mz.x, mz.y, r2, r2, 18, 0.95f, MakeColor(255, 222, 92, 200));
	EmitEllipseOutline(tb, mz.x, mz.y, r3, r3, 20, 0.72f, MakeColor(56, 212, 255, 165));

	// 3 rotating sapphire-gold barrel flare prongs matching the 3-lane fan.
	const float spin = timeSec * (4.6f + 9.0f * attack01);
	for (int k = 0; k < 3; ++k)
	{
		const float a = spin + (static_cast<float>(k) * kTwoPi) / 3.0f;
		const float px = mz.x + std::cos(a) * r2;
		const float py = mz.y + std::sin(a) * r2;
		EmitTwinkle(tb, px, py, 5.2f + 3.2f * attack01, a, (k == 0) ? MakeColor(255, 232, 118, 240) : MakeColor(148, 246, 255, 235));
	}
	EmitTwinkle(tb, mz.x, mz.y, 7.6f + 5.8f * attack01, -timeSec * 4.5f, MakeColor(255, 252, 228, 240));
	tb.Flush();
}

void DrawButterStarCrown(Sexy::Graphics* g, Sexy::Image* white, Sexy::Image* glow, float cx, float cy, float timeSec, float attack01)
{
	if (white == nullptr)
		return;
	constexpr int kStars = 5;
	if (glow != nullptr)
	{
		Sexy::GraphicsStateGuard guard(*g);
		g->SetDrawMode(Sexy::Graphics::DRAWMODE_ADDITIVE);
		g->SetImageFilter(Sexy::ImageFilter::ApexPrismatic);
		TriBatch gb(g, glow);
		gb.AddGlowSprite(cx, cy - 8.0f, 30.0f, 16.0f, MakeColor(255, 224, 92, static_cast<int>(92.0f + 56.0f * attack01)));
		gb.Flush();
	}

	Sexy::GraphicsStateGuard guard(*g);
	g->SetDrawMode(Sexy::Graphics::DRAWMODE_NORMAL);
	TriBatch wb(g, white);
	const Sexy::Color cInk = MakeColor(112, 68, 14);
	const Sexy::Color cButterTop = MakeColor(255, 250, 178);
	const Sexy::Color cButterBot = MakeColor(246, 192, 42);
	for (int i = 0; i < kStars; ++i)
	{
		const float u = static_cast<float>(i) - 2.0f;
		const float bob = std::sin(timeSec * 3.8f + static_cast<float>(i) * 0.85f) * 2.4f;
		const float sx = cx + u * 11.5f;
		const float sy = cy - 10.0f + std::abs(u) * 3.8f + bob;
		const float rOut = (i == 2 ? 7.6f : 5.6f) * (1.0f + 0.14f * attack01);
		EmitStar(wb, sx, sy, rOut, rOut * 0.44f, 4, timeSec * 1.1f * (i % 2 == 0 ? 1.0f : -1.0f),
			cButterTop, cButterBot, cInk, 0.72f);
		EmitDiamond(wb, sx, sy, rOut * 0.28f, rOut * 0.28f, 0.0f, MakeColor(232, 252, 255), MakeColor(96, 226, 255), Sexy::Color(0, 0, 0, 0), 0.0f);
	}
	wb.Flush();
}

void DrawFrostfireStardustCascade(Sexy::Graphics* g, Sexy::Image* white, float cx, float cy, float timeSec)
{
	if (white == nullptr)
		return;
	Sexy::GraphicsStateGuard guard(*g);
	g->SetDrawMode(Sexy::Graphics::DRAWMODE_ADDITIVE);
	TriBatch tb(g, white);
	constexpr int kDust = 14;
	for (int i = 0; i < kDust; ++i)
	{
		const float fi = static_cast<float>(i);
		const float speed = 0.50f + 0.06f * static_cast<float>(i % 4);
		const float life = std::fmod(std::abs(timeSec * speed + fi * 0.0714f), 1.0f);
		const float spanX = std::sin(fi * 2.39996f + timeSec * 0.22f) * 48.0f;
		const float dx = spanX + std::sin(life * kTwoPi + fi) * 5.0f;
		const float dy = -34.0f + life * 72.0f;
		const float fade = std::sin(life * kPi);
		const Sexy::Color dc = (i % 3 == 0) ? MakeColor(122, 238, 255)
			: (i % 3 == 1) ? MakeColor(224, 146, 255)
			: MakeColor(255, 232, 128);
		EmitTwinkle(tb, cx + dx, cy + dy, (2.2f + 2.6f * fade), timeSec * 2.4f + fi, ScaleAlpha(dc, fade));
	}
	tb.Flush();
}

void DrawGrandAbyssalMandala(Sexy::Graphics* g, Sexy::Image* white, Sexy::Image* glow, float cx, float cy, float rx, float ry, float timeSec)
{
	DrawAbyssalMandala(g, white, cx, cy, rx, ry, timeSec);
	if (white == nullptr)
		return;

	if (glow != nullptr)
	{
		Sexy::GraphicsStateGuard guard(*g);
		g->SetDrawMode(Sexy::Graphics::DRAWMODE_ADDITIVE);
		g->SetImageFilter(Sexy::ImageFilter::ApexPrismatic);
		TriBatch gb(g, glow);
		gb.AddGlowSprite(cx, cy - 26.0f, 24.0f, 24.0f, MakeColor(255, 212, 86, 126));
		gb.Flush();
	}

	Sexy::GraphicsStateGuard guard(*g);
	g->SetDrawMode(Sexy::Graphics::DRAWMODE_ADDITIVE);
	TriBatch tb(g, white);

	// 8 grand crimson-violet rays fanning from the abyssal mandala edge.
	const float rot = timeSec * 0.45f;
	for (int i = 0; i < 8; ++i)
	{
		const float a = rot + (static_cast<float>(i) * kTwoPi) / 8.0f;
		const float dx = std::cos(a), dy = std::sin(a);
		const float px = -dy, py = dx;
		const float bx = cx + dx * (rx * 0.72f);
		const float by = cy + dy * (ry * 0.72f);
		const float len = (i % 2 == 0) ? 1.24f : 1.08f;
		const float tx = cx + dx * (rx * len);
		const float ty = cy + dy * (ry * len);
		const Sexy::Color rCol = (i % 2 == 0) ? MakeColor(255, 62, 146, 200) : MakeColor(198, 78, 255, 190);
		tb.AddTriFlat(bx - px * 4.2f, by - py * 2.2f, PackColor(ScaleAlpha(rCol, 0.35f)),
			tx, ty, PackColor(ScaleAlpha(rCol, 0.0f)),
			bx + px * 4.2f, by + py * 2.2f, PackColor(ScaleAlpha(rCol, 0.35f)));
		EmitLine(tb, bx, by, tx, ty, 0.85f, LerpColor(rCol, MakeColor(255, 224, 128), 0.35f));
	}

	// Golden solar core heart hovering behind the mushroom cap.
	const float hy = cy - 28.0f;
	const float hp = 1.0f + 0.14f * std::sin(timeSec * 5.0f);
	EmitStar(tb, cx, hy, 16.0f * hp, 6.2f * hp, 8, -timeSec * 1.15f,
		MakeColor(255, 252, 224, 230), MakeColor(255, 198, 56, 175), Sexy::Color(0, 0, 0, 0), 0.0f);
	EmitEllipseOutline(tb, cx, hy, 10.5f * hp, 10.5f * hp, 18, 0.95f, MakeColor(255, 226, 108, 215));
	tb.Flush();
}

void DrawApexPhantomSoulWisps(Sexy::Graphics* g, Sexy::Image* white, Sexy::Image* glow, float cx, float cy, float rx, float ry, float timeSec, bool frontPass)
{
	if (white == nullptr)
		return;
	constexpr int kWisps = 6;
	const float speed = 1.75f;

	if (glow != nullptr)
	{
		Sexy::GraphicsStateGuard guard(*g);
		g->SetDrawMode(Sexy::Graphics::DRAWMODE_ADDITIVE);
		g->SetImageFilter(Sexy::ImageFilter::ApexPrismatic);
		TriBatch gb(g, glow);
		for (int i = 0; i < kWisps; ++i)
		{
			const float ang = timeSec * speed + (static_cast<float>(i) * kTwoPi) / static_cast<float>(kWisps);
			if ((std::sin(ang) >= 0.0f) != frontPass)
				continue;
			const float d01 = (std::sin(ang) + 1.0f) * 0.5f;
			const float sc = 0.72f + 0.38f * d01;
			const float wx = cx + std::cos(ang) * rx;
			const float wy = cy + std::sin(ang) * ry + std::sin(timeSec * 4.5f + static_cast<float>(i) * 1.5f) * 4.0f;
			gb.AddGlowSprite(wx, wy, 12.0f * sc, 12.0f * sc,
				(i % 2 == 0) ? MakeColor(214, 52, 168, 134) : MakeColor(255, 198, 72, 120));
		}
		gb.Flush();
	}

	{
		Sexy::GraphicsStateGuard guard(*g);
		g->SetDrawMode(Sexy::Graphics::DRAWMODE_ADDITIVE);
		TriBatch tb(g, white);
		for (int i = 0; i < kWisps; ++i)
		{
			const float ang = timeSec * speed + (static_cast<float>(i) * kTwoPi) / static_cast<float>(kWisps);
			if ((std::sin(ang) >= 0.0f) != frontPass)
				continue;
			const float d01 = (std::sin(ang) + 1.0f) * 0.5f;
			const float sc = 0.72f + 0.38f * d01;
			for (int s = 0; s < 5; ++s)
			{
				const float a0 = ang - 0.12f * static_cast<float>(s);
				const float a1 = ang - 0.12f * static_cast<float>(s + 1);
				const float yOff0 = std::sin(timeSec * 4.5f + static_cast<float>(i) * 1.5f - 0.3f * static_cast<float>(s)) * 4.0f;
				const float yOff1 = std::sin(timeSec * 4.5f + static_cast<float>(i) * 1.5f - 0.3f * static_cast<float>(s + 1)) * 4.0f;
				const float f = 1.0f - static_cast<float>(s) / 5.0f;
				EmitLine(tb, cx + std::cos(a0) * rx, cy + std::sin(a0) * ry + yOff0,
					cx + std::cos(a1) * rx, cy + std::sin(a1) * ry + yOff1,
					2.4f * sc * f,
					MakeColor(238, 102, 218, static_cast<int>(170.0f * f)),
					MakeColor(255, 206, 86, static_cast<int>(90.0f * f)));
			}
		}
		tb.Flush();
	}

	{
		Sexy::GraphicsStateGuard guard(*g);
		g->SetDrawMode(Sexy::Graphics::DRAWMODE_NORMAL);
		TriBatch wb(g, white);
		const Sexy::Color cRim = MakeColor(255, 76, 172);
		const Sexy::Color cGoldRim = MakeColor(255, 224, 96);
		const Sexy::Color cBody = MakeColor(44, 10, 64, 244);
		const Sexy::Color cEye = MakeColor(255, 240, 178);
		for (int i = 0; i < kWisps; ++i)
		{
			const float ang = timeSec * speed + (static_cast<float>(i) * kTwoPi) / static_cast<float>(kWisps);
			const float depth = std::sin(ang);
			if ((depth >= 0.0f) != frontPass)
				continue;
			const float d01 = (depth + 1.0f) * 0.5f;
			const float sc = 0.72f + 0.38f * d01;
			const float wx = cx + std::cos(ang) * rx;
			const float wy = cy + std::sin(ang) * ry + std::sin(timeSec * 4.5f + static_cast<float>(i) * 1.5f) * 4.0f;
			const Sexy::Color rim = (i % 2 == 0) ? cRim : cGoldRim;
			EmitDisc(wb, wx, wy, 5.2f * sc, 5.6f * sc, 10, rim, WithAlpha(rim, 145));
			EmitDisc(wb, wx, wy, 4.1f * sc, 4.5f * sc, 10, MakeColor(106, 22, 128, 246), cBody);
			EmitDisc(wb, wx - 1.5f * sc, wy - 0.6f * sc, 1.3f * sc, 1.1f * sc, 6, cEye, MakeColor(255, 62, 138));
			EmitDisc(wb, wx + 1.5f * sc, wy - 0.6f * sc, 1.3f * sc, 1.1f * sc, 6, cEye, MakeColor(255, 62, 138));
		}
		wb.Flush();
	}
}

void DrawApexGlacierSpireAura(Sexy::Graphics* g, Sexy::Image* white, Sexy::Image* glow, float cx, float baseY, float timeSec)
{
	if (white == nullptr)
		return;
	static constexpr float kOffsets[7] = { -42.0f, -28.0f, -14.0f, 0.0f, 14.0f, 28.0f, 42.0f };
	static constexpr float kHeights[7] = { 32.0f, 48.0f, 62.0f, 78.0f, 62.0f, 48.0f, 32.0f };
	static constexpr float kWidths[7]  = { 3.8f, 4.8f, 5.8f, 7.6f, 5.8f, 4.8f, 3.8f };

	if (glow != nullptr)
	{
		Sexy::GraphicsStateGuard guard(*g);
		g->SetDrawMode(Sexy::Graphics::DRAWMODE_ADDITIVE);
		g->SetImageFilter(Sexy::ImageFilter::ApexPrismatic);
		TriBatch gb(g, glow);
		gb.AddGlowSprite(cx, baseY - 30.0f, 50.0f, 38.0f, MakeColor(86, 228, 255, 98));
		gb.AddGlowSprite(cx, baseY - 46.0f, 22.0f, 44.0f, MakeColor(148, 198, 255, 88));
		gb.Flush();
	}

	Sexy::GraphicsStateGuard guard(*g);
	g->SetDrawMode(Sexy::Graphics::DRAWMODE_ADDITIVE);
	TriBatch tb(g, white);
	for (int i = 0; i < 7; ++i)
	{
		const float shimmer = 0.72f + 0.28f * std::sin(timeSec * 4.0f + static_cast<float>(i) * 0.95f);
		const float px = cx + kOffsets[i];
		const float h = kHeights[i] * (0.94f + 0.08f * shimmer);
		const float hw = kWidths[i];
		const uint32_t cBase = PackColor(i == 3
			? MakeColor(255, 224, 108, static_cast<int>(138.0f * shimmer))
			: MakeColor(68, 198, 255, static_cast<int>(138.0f * shimmer)));
		const uint32_t cMid = PackColor(i % 2 == 0
			? MakeColor(96, 178, 255, static_cast<int>(94.0f * shimmer))
			: MakeColor(168, 242, 255, static_cast<int>(94.0f * shimmer)));
		const uint32_t cTop = PackColor(MakeColor(238, 254, 255, 0));
		tb.AddTriFlat(px - hw, baseY, cBase, px, baseY - h, cTop, px + hw, baseY, cBase);
		tb.AddQuadFlat(px - hw * 0.45f, baseY, cMid, px + hw * 0.45f, baseY, cMid,
			px + hw * 0.24f, baseY - h * 0.88f, cTop, px - hw * 0.24f, baseY - h * 0.88f, cTop);
		EmitLine(tb, px, baseY, px, baseY - h * 0.94f, 0.80f,
			MakeColor(244, 254, 255, static_cast<int>(185.0f * shimmer)), MakeColor(244, 254, 255, 0));
	}
	tb.Flush();
}

void DrawApexGlacierLightningAndBlizzard(Sexy::Graphics* g, Sexy::Image* white, float cx, float baseY, float timeSec, float attack01)
{
	if (white == nullptr)
		return;
	Sexy::GraphicsStateGuard guard(*g);
	g->SetDrawMode(Sexy::Graphics::DRAWMODE_ADDITIVE);
	TriBatch tb(g, white);

	// Crackling cyan-gold magnetic lightning arcs jumping across the 7 pillar crests.
	static constexpr float kOffsets[7] = { -42.0f, -28.0f, -14.0f, 0.0f, 14.0f, 28.0f, 42.0f };
	static constexpr float kTopY[7]    = { -28.0f, -44.0f, -56.0f, -72.0f, -56.0f, -44.0f, -28.0f };
	for (int i = 0; i < 6; ++i)
	{
		const bool goldArc = (i % 2 == 1);
		EmitLightningArc(tb,
			cx + kOffsets[i], baseY + kTopY[i],
			cx + kOffsets[i + 1], baseY + kTopY[i + 1],
			4, 3.8f + 2.8f * attack01, timeSec * 1.45f + static_cast<float>(i) * 1.1f,
			goldArc ? MakeColor(255, 224, 96, 225) : MakeColor(78, 236, 255, 225),
			MakeColor(246, 254, 255, 255), 1.05f + 0.35f * attack01);
	}

	// Swirling blizzard vortex: 5 counter-spinning frost-wind ribbons.
	for (int r = 0; r < 5; ++r)
	{
		const float dir = (r % 2 == 0) ? 1.0f : -1.0f;
		const float baseAng = dir * timeSec * (3.0f + 0.45f * static_cast<float>(r)) + (static_cast<float>(r) * kTwoPi) / 5.0f;
		const float baseLift = static_cast<float>(r % 3) * 10.0f;
		for (int s = 0; s < 6; ++s)
		{
			const float a0 = baseAng - dir * 0.24f * static_cast<float>(s);
			const float a1 = baseAng - dir * 0.24f * static_cast<float>(s + 1);
			const float f = 1.0f - static_cast<float>(s) / 6.0f;
			const float radX0 = 46.0f - static_cast<float>(s) * 2.5f;
			const float radX1 = 46.0f - static_cast<float>(s + 1) * 2.5f;
			EmitLine(tb, cx + std::cos(a0) * radX0, baseY - baseLift + std::sin(a0) * 11.5f,
				cx + std::cos(a1) * radX1, baseY - baseLift + std::sin(a1) * 11.5f,
				1.65f * f,
				WithAlpha(LerpColor(MakeColor(224, 252, 255), MakeColor(96, 222, 255), static_cast<float>(r) / 5.0f), static_cast<int>(195.0f * f)),
				WithAlpha(MakeColor(86, 224, 255), static_cast<int>(88.0f * f)));
		}
	}

	// 12 crisp drifting blizzard crystal motes.
	for (int m = 0; m < 12; ++m)
	{
		const float fm = static_cast<float>(m);
		const float a = timeSec * 2.6f + fm * 0.5236f;
		const float lift = std::fmod(std::abs(timeSec * 0.72f + fm * 0.083f), 1.0f);
		const float mx = cx + std::cos(a) * (24.0f + lift * 26.0f);
		const float my = baseY - lift * 62.0f;
		const float fade = std::sin(lift * kPi);
		EmitTwinkle(tb, mx, my, 3.6f * fade + 1.0f, timeSec * 3.0f + fm, MakeColor(232, 254, 255, static_cast<int>(235.0f * fade)));
	}
	tb.Flush();
}

void DrawApexAegisDome(Sexy::Graphics* g, Sexy::Image* white, Sexy::Image* glow, float cx, float baseY, float rx, float ry, float timeSec, bool frontPass)
{
	if (!frontPass)
	{
		if (glow != nullptr)
		{
			Sexy::GraphicsStateGuard guard(*g);
			g->SetDrawMode(Sexy::Graphics::DRAWMODE_ADDITIVE);
			g->SetImageFilter(Sexy::ImageFilter::ApexPrismatic);
			TriBatch gb(g, glow);
			const float pulse = 0.85f + 0.15f * std::sin(timeSec * 3.4f);
			gb.AddGlowSprite(cx, baseY - ry * 0.48f, rx * 1.24f, ry * 0.86f,
				MakeColor(255, 224, 108, static_cast<int>(76.0f * pulse)));
			gb.Flush();
		}
		return;
	}

	DrawAegisEnergyDome(g, white, glow, cx, baseY, rx, ry, timeSec, true);
	if (white == nullptr)
		return;

	Sexy::GraphicsStateGuard guard(*g);
	g->SetDrawMode(Sexy::Graphics::DRAWMODE_ADDITIVE);
	TriBatch tb(g, white);

	const float pulse = 0.78f + 0.22f * std::sin(timeSec * 4.2f);
	// 5 interlocking golden-cyan hexagonal fortress plates arcing across the colossal dome.
	for (int k = -2; k <= 2; ++k)
	{
		const float ang = -kHalfPi + static_cast<float>(k) * 0.46f;
		const float hx = cx + std::cos(ang) * (rx * 0.86f);
		const float hy = baseY + std::sin(ang) * (ry * 0.84f);
		const float hr = 9.2f;
		const Sexy::Color col = (k % 2 == 0)
			? MakeColor(255, 228, 108, static_cast<int>(158.0f * pulse))
			: MakeColor(86, 236, 255, static_cast<int>(150.0f * pulse));
		for (int s = 0; s < 6; ++s)
		{
			const float ha0 = (static_cast<float>(s) * kTwoPi) / 6.0f + kHalfPi * 0.5f;
			const float ha1 = (static_cast<float>(s + 1) * kTwoPi) / 6.0f + kHalfPi * 0.5f;
			EmitLine(tb, hx + std::cos(ha0) * hr, hy + std::sin(ha0) * hr * 0.85f,
				hx + std::cos(ha1) * hr, hy + std::sin(ha1) * hr * 0.85f,
				0.72f, col);
		}
	}
	// Radiant apex keystone star pinning the top of the dome.
	EmitTwinkle(tb, cx, baseY - ry, 7.6f * pulse, timeSec * 1.6f, MakeColor(255, 242, 168, 240));
	tb.Flush();
}

void DrawDragonFangVortexRing(Sexy::Graphics* g, Sexy::Image* white, Sexy::Image* glow, float cx, float cy, float rx, float ry, float timeSec)
{
	if (white == nullptr)
		return;
	if (glow != nullptr)
	{
		Sexy::GraphicsStateGuard guard(*g);
		g->SetDrawMode(Sexy::Graphics::DRAWMODE_ADDITIVE);
		g->SetImageFilter(Sexy::ImageFilter::ApexPrismatic);
		TriBatch gb(g, glow);
		gb.AddGlowSprite(cx, cy, rx * 1.25f, ry * 1.45f, MakeColor(255, 68, 42, 118));
		gb.Flush();
	}

	{
		Sexy::GraphicsStateGuard guard(*g);
		g->SetDrawMode(Sexy::Graphics::DRAWMODE_ADDITIVE);
		TriBatch tb(g, white);
		EmitEllipseOutline(tb, cx, cy, rx + 2.0f, ry + 1.0f, 32, 1.55f, MakeColor(255, 196, 66, 175));
		tb.Flush();
	}

	// 16 serrated obsidian-crimson dragon-fang blades spiraling fiercely!
	Sexy::GraphicsStateGuard guard(*g);
	g->SetDrawMode(Sexy::Graphics::DRAWMODE_NORMAL);
	TriBatch wb(g, white);
	constexpr int kBlades = 16;
	const float rot = timeSec * 0.82f;
	const Sexy::Color cInk = MakeColor(24, 8, 14);
	const Sexy::Color cObsidian = MakeColor(58, 44, 62);
	const Sexy::Color cCrimson = MakeColor(255, 58, 42);
	const Sexy::Color cMolten = MakeColor(255, 214, 92);
	for (int i = 0; i < kBlades; ++i)
	{
		const float a = rot + (static_cast<float>(i) * kTwoPi) / static_cast<float>(kBlades);
		const float dx = std::cos(a), dy = std::sin(a);
		const float px = -dy, py = dx;
		const float flare = (i % 2 == 0) ? 1.18f : 0.82f;
		const float len = (10.5f + 3.2f * std::sin(timeSec * 6.0f + static_cast<float>(i))) * flare;
		const float bx = cx + dx * rx;
		const float by = cy + dy * ry;
		// Swept serrated blade angled slightly forward along vortex rotation.
		const Vec2 blade[4] = {
			{ bx - px * 4.2f, by - py * 2.2f },
			{ bx + dx * (len * 0.55f) - px * 2.2f, by + dy * (len * 0.25f) - 2.0f * flare },
			{ bx + dx * len + px * 2.8f, by + dy * (len * 0.45f) - 4.2f * flare },
			{ bx + px * 4.0f, by + py * 2.2f }
		};
		EmitPolyOutlined(wb, blade, 4, (i % 2 == 0) ? cMolten : cCrimson, cObsidian, cInk, 0.78f);
	}
	wb.Flush();
}

void DrawApexSteelSpikes(Sexy::Graphics* g, Sexy::Image* white, Sexy::Image* glow, float cx, float cy, float rx, float ry, float timeSec, bool frontPass)
{
	if (white == nullptr)
		return;
	constexpr int kSpikes = 6;
	const float speed = 2.55f;

	if (glow != nullptr)
	{
		Sexy::GraphicsStateGuard guard(*g);
		g->SetDrawMode(Sexy::Graphics::DRAWMODE_ADDITIVE);
		TriBatch gb(g, glow);
		for (int i = 0; i < kSpikes; ++i)
		{
			const float ang = timeSec * speed + (static_cast<float>(i) * kTwoPi) / static_cast<float>(kSpikes);
			if ((std::sin(ang) >= 0.0f) != frontPass)
				continue;
			const float sc = 0.74f + 0.40f * ((std::sin(ang) + 1.0f) * 0.5f);
			gb.AddGlowSprite(cx + std::cos(ang) * rx, cy + std::sin(ang) * ry,
				11.0f * sc, 11.0f * sc, MakeColor(255, 86, 48, 128));
		}
		gb.Flush();
	}

	Sexy::GraphicsStateGuard guard(*g);
	g->SetDrawMode(Sexy::Graphics::DRAWMODE_NORMAL);
	TriBatch wb(g, white);
	const Sexy::Color cInk = MakeColor(24, 10, 16);
	const Sexy::Color cSteelLight = MakeColor(228, 220, 232);
	const Sexy::Color cSteelDark = MakeColor(58, 52, 68);
	const Sexy::Color cMolten = MakeColor(255, 206, 86);
	const Sexy::Color cCrimson = MakeColor(255, 62, 42);
	for (int i = 0; i < kSpikes; ++i)
	{
		const float ang = timeSec * speed + (static_cast<float>(i) * kTwoPi) / static_cast<float>(kSpikes);
		const float depth = std::sin(ang);
		if ((depth >= 0.0f) != frontPass)
			continue;
		const float d01 = (depth + 1.0f) * 0.5f;
		const float sc = 0.74f + 0.40f * d01;
		const float sx = cx + std::cos(ang) * rx;
		const float sy = cy + std::sin(ang) * ry;
		EmitIceCrystal(wb, sx, sy, -kHalfPi + std::cos(ang) * 0.62f, 4.0f * sc, 13.5f * sc,
			LerpColor(cSteelLight, cCrimson, 0.28f), cSteelDark, cInk);
		EmitRivet(wb, sx, sy - 2.2f * sc, 1.9f * sc, cMolten, cInk);
	}
	wb.Flush();
}

void DrawElevatedApexCrown(Sexy::Graphics* g, Sexy::Image* white, Sexy::Image* glow, float topX, float topY, const Sexy::Color& primary, float timeSec)
{
	if (glow != nullptr)
	{
		Sexy::GraphicsStateGuard guard(*g);
		g->SetDrawMode(Sexy::Graphics::DRAWMODE_ADDITIVE);
		g->SetImageFilter(Sexy::ImageFilter::ApexPrismatic);
		TriBatch gb(g, glow);
		const float pulse = 0.90f + 0.14f * std::sin(timeSec * 3.8f);
		gb.AddGlowSprite(topX, topY - 4.0f, 24.0f * pulse, 20.0f * pulse, WithAlpha(primary, 132));
		gb.Flush();
	}

	{
		Sexy::GraphicsStateGuard guard(*g);
		LevelingVfx::DrawHeroCrown(g, topX, topY, 1.08f, timeSec, MakeColor(255, 228, 108), primary);
	}

	if (white != nullptr)
	{
		Sexy::GraphicsStateGuard guard(*g);
		g->SetDrawMode(Sexy::Graphics::DRAWMODE_ADDITIVE);
		TriBatch tb(g, white);
		const float bobY = std::sin(timeSec * 2.1f) * 2.38f;
		const float gleam = 0.65f + 0.35f * std::sin(timeSec * 5.2f);
		EmitTwinkle(tb, topX, topY + bobY - 15.0f, 7.6f * gleam, timeSec * 1.9f, MakeColor(255, 254, 232, static_cast<int>(245.0f * gleam)));
		tb.Flush();
	}
}

void DrawBehindLayer(Sexy::Graphics* g, Plant* thePlant, LevelingVfx::VfxManager* theVfx, int theFusionId, const AnimContext& ctx, const FusionPalette& pal, float offX, float offY)
{
	if (theVfx == nullptr)
		return;
	Sexy::Image* white = theVfx->EnsureWhiteImage();
	Sexy::Image* glow = theVfx->EnsureGlowImage();
	if (white == nullptr)
		return;

	const BonePose bodyPose = ResolveBodyPose(thePlant, offX, offY);
	const BonePose headPose = ResolveHeadPose(thePlant, 0, offX, offY);
	const float groundX = 40.0f + offX;
	const float groundY = 65.0f + offY;

	// Soft ground contact elemental light pool (Tier-1), Mythic Astral Halo (Tier-2), or Dual-Prismatic Sovereign Halo (Tier-3 Grand Apex!).
	if (IsApexFusionId(theFusionId))
	{
		Sexy::Color apexPrimary, apexSecondary, apexCore;
		GetUltimateHaloColors(theFusionId, apexPrimary, apexSecondary, apexCore);
		DrawSovereignApexHaloBack(g, white, glow, groundX, groundY, apexPrimary, apexSecondary, ctx.mTime);

		switch (theFusionId)
		{
		case 30: // ApexOmniPea: tri-pronged celestial halo + 6 back prismatic satellites + 6 back tri-element orbs!
			DrawTriProngedCelestialHalo(g, white, glow, headPose.mX - 2.0f * headPose.mDirX, headPose.mY - 4.0f, 39.0f, ctx.mTime, ctx.mAttack);
			LevelingVfx::DrawOrbitingMythicRelics(g, groundX, 30.0f + offY, 47.0f, 14.5f, 6, apexPrimary, apexSecondary, ctx.mTime, false);
			DrawApexOmniTriOrbs(g, white, glow, groundX, bodyPose.mY - 8.0f, 40.0f, 12.5f, ctx.mTime * 1.15f + 0.5f, false);
			break;
		case 31: // ApexAstralMelon: huge tilted double galactic ice-comet planetary rings + 5 back satellites!
			DrawTiltedCometRing(g, white, glow, bodyPose.mX, bodyPose.mY - 6.0f, 50.0f, 15.5f, -0.34f, ctx.mTime, false);
			DrawTiltedCometRing(g, white, glow, bodyPose.mX, bodyPose.mY - 6.0f, 45.0f, 13.0f, 0.28f, -ctx.mTime * 0.92f + 1.0f, false);
			LevelingVfx::DrawOrbitingMythicRelics(g, bodyPose.mX, bodyPose.mY - 12.0f, 46.0f, 14.0f, 5, apexPrimary, apexCore, ctx.mTime, false);
			break;
		case 32: // ApexAbyssalGloom: grand 8-ray abyssal mandala + golden solar core heart + 6 back hypnotic soul-wisps + 6 back relics!
			DrawGrandAbyssalMandala(g, white, glow, groundX, groundY, 52.0f, 17.5f, ctx.mTime);
			LevelingVfx::DrawOrbitingMythicRelics(g, groundX, bodyPose.mY - 12.0f, 47.0f, 14.5f, 6, apexPrimary, apexCore, -ctx.mTime * 0.85f, false);
			DrawApexPhantomSoulWisps(g, white, glow, groundX, bodyPose.mY - 8.0f, 40.0f, 12.5f, ctx.mTime, false);
			break;
		case 33: // ApexEternalGlacierSpike: 7 towering diamond-cobalt glacier light pillars + 5 back satellites!
			DrawApexGlacierSpireAura(g, white, glow, groundX, groundY - 1.0f, ctx.mTime);
			LevelingVfx::DrawOrbitingMythicRelics(g, bodyPose.mX, bodyPose.mY - 10.0f, 44.0f, 12.5f, 5, apexPrimary, apexSecondary, ctx.mTime, false);
			break;
		case 34: // ApexImmortalAegis: colossal dome back-glow + 6 back gold-cyan satellites!
			DrawApexAegisDome(g, white, glow, bodyPose.mX, groundY + 1.0f, ctx.mIsTallNut ? 46.0f : 42.0f, ctx.mIsTallNut ? 94.0f : 72.0f, ctx.mTime, false);
			LevelingVfx::DrawOrbitingMythicRelics(g, bodyPose.mX, bodyPose.mY - (ctx.mIsTallNut ? 18.0f : 8.0f), 47.0f, 14.5f, 6, apexSecondary, apexCore, ctx.mTime, false);
			break;
		case 35: // ApexDevourerSovereign: 16-blade serrated obsidian-crimson dragon-fang vortex ring + 6 back steel spikes + 5 back relics!
			DrawDragonFangVortexRing(g, white, glow, groundX, groundY, 46.0f, 15.5f, ctx.mTime);
			LevelingVfx::DrawOrbitingMythicRelics(g, groundX, bodyPose.mY - 14.0f, 47.0f, 14.0f, 5, apexSecondary, apexCore, -ctx.mTime * 0.9f, false);
			DrawApexSteelSpikes(g, white, glow, groundX, bodyPose.mY - 8.0f, 40.0f, 12.5f, ctx.mTime, false);
			break;
		default:
			break;
		}
	}
	else if (pal.mIsUltimate)
	{
		Sexy::Color ultPrimary, ultSecondary, ultCore;
		GetUltimateHaloColors(theFusionId, ultPrimary, ultSecondary, ultCore);
		LevelingVfx::DrawAstralHaloBack(g, groundX, groundY, 42.0f, 14.0f, ultPrimary, ultSecondary, ctx.mTime);

		// Per-Ultimate behind-body iconic signatures & 2.5D back-arc satellites!
		switch (theFusionId)
		{
		case 14: // UltimateBlueGatling: back-arc frost-plasma shells!
			DrawFrostPlasmaShells(g, white, glow, groundX, bodyPose.mY - 8.0f, 38.0f, 11.5f, ctx.mTime, headPose.mDirX, false);
			break;
		case 15: // UltimateFrostfireTri: tri-star astral ice-fire sigil + 3 back orbiting frostfire orbs!
			DrawTriStarAstralSigil(g, white, groundX, groundY, 40.0f, 13.0f, ctx.mTime);
			LevelingVfx::DrawOrbitingMythicRelics(g, groundX, 34.0f + offY, 39.0f, 12.5f, 3, ultPrimary, ultSecondary, ctx.mTime, false);
			break;
		case 16: // UltimateFrostfireMelon: tilted icy planetary comet ring back half!
			DrawTiltedCometRing(g, white, glow, bodyPose.mX, bodyPose.mY - 6.0f, 41.0f, 12.5f, -0.32f, ctx.mTime, false);
			break;
		case 17: // UltimateSolarCannon: blazing golden-crimson solar corona rays + back orbiting sun flares!
			DrawSolarCoronaRays(g, white, glow, headPose.mX - 4.0f * headPose.mDirX, headPose.mY - 2.0f, 14.0f, 46.0f, ctx.mTime, std::max(ctx.mCharge, ctx.mAttack));
			LevelingVfx::DrawOrbitingMythicRelics(g, groundX, 36.0f + offY, 39.0f, 12.0f, 3, ultSecondary, ultCore, ctx.mTime, false);
			break;
		case 18: // UltimateSolarMagnetAegis: dome back-glow + back orbiting gold-cyan relics!
			DrawAegisEnergyDome(g, white, glow, bodyPose.mX, groundY + 1.0f, ctx.mIsTallNut ? 38.0f : 35.0f, ctx.mIsTallNut ? 84.0f : 62.0f, ctx.mTime, false);
			LevelingVfx::DrawOrbitingMythicRelics(g, bodyPose.mX, bodyPose.mY - (ctx.mIsTallNut ? 18.0f : 8.0f), 40.0f, 12.5f, 3, ultSecondary, ultCore, ctx.mTime, false);
			break;
		case 19: // UltimateIronDevourer: jagged obsidian-crimson steel-fang ring + 4 back metallic spike shards!
			DrawSteelFangAuraRing(g, white, groundX, groundY, 39.0f, 13.0f, ctx.mTime);
			DrawOrbitingSpikeShards(g, white, glow, groundX, bodyPose.mY - 8.0f, 39.0f, 12.0f, ctx.mTime, false);
			break;
		case 20: // UltimateBloodGloom: abyssal mandala circle + 4 back phantom soul-wisps with glowing eyes!
			DrawAbyssalMandala(g, white, groundX, groundY, 40.0f, 13.5f, ctx.mTime);
			DrawPhantomSoulWisps(g, white, glow, groundX, bodyPose.mY - 8.0f, 38.0f, 12.0f, ctx.mTime, false);
			break;
		case 21: // UltimateGlacialSpike: towering crystalline diamond light pillars + back frost-diamond shards!
			DrawGlacierSpireAura(g, white, glow, groundX, groundY - 1.0f, ctx.mTime);
			LevelingVfx::DrawOrbitingMythicRelics(g, bodyPose.mX, bodyPose.mY - 8.0f, 37.0f, 10.5f, 4, ultPrimary, ultCore, ctx.mTime, false);
			break;
		default:
			break;
		}
	}
	else if (glow != nullptr)
	{
		Sexy::GraphicsStateGuard guard(*g);
		g->SetDrawMode(Sexy::Graphics::DRAWMODE_ADDITIVE);
		TriBatch gb(g, glow);
		const float breath = 0.85f + 0.15f * Pulse01(ctx.mTime, 3.0f, bodyPose.mX * 0.05f);
		gb.AddGlowSprite(groundX, groundY + 1.0f, 34.0f * breath, 11.5f * breath, WithAlpha(pal.mGlowColor, 66));
		gb.Flush();
	}

	// Behind-host additive glows.
	if (glow != nullptr)
	{
		Sexy::GraphicsStateGuard guard(*g);
		g->SetDrawMode(Sexy::Graphics::DRAWMODE_ADDITIVE);
		TriBatch gb(g, glow);

		if (theFusionId == 11)
		{
			const BonePose flamePose = ResolveTorchFlamePose(thePlant, offX, offY);
			const float surge = 1.0f + 0.55f * std::sin(ctx.mAttack * kHalfPi);
			gb.AddGlowSprite(flamePose.mX, flamePose.mY - 6.0f * surge, 30.0f * surge, 34.0f * surge, MakeColor(40, 204, 255, 118));
		}
		gb.Flush();
	}

	// Behind-host crisp outlined vector parts.
	{
		Sexy::GraphicsStateGuard guard(*g);
		g->SetDrawMode(Sexy::Graphics::DRAWMODE_NORMAL);
		TriBatch wb(g, white);

		switch (theFusionId)
		{
		case 1: // SunPea: rotating golden 12-petal sunflower collar BEHIND live head bone!
			DrawSunPetalCollar(wb, nullptr, headPose, 24.0f, 12, 0.55f, ctx.mTime, ctx.mCharge, false);
			break;
		case 3: // SunShield: golden sunburst halo behind nut/sunflower body!
			DrawSunPetalCollar(wb, nullptr, bodyPose, ctx.mIsTallNut ? 34.0f : 31.0f, 12, 0.45f, ctx.mTime, ctx.mCharge, false);
			break;
		case 4: // FrostFlame: roaring rear multi-layer sapphire-cyan blue flame mane!
			DrawBlueFlameMane(wb, nullptr, headPose, 1.05f, ctx.mTime, ctx.mAttack, true);
			break;
		case 5: // TwinFrost: flanking twin jagged crystalline ice crests behind head!
			DrawIceCrystalCrown(wb, nullptr, headPose, 1.05f, ctx.mTime, ctx.mAttack, 3);
			break;
		case 13: // FrostThreepeater: 3 separate glowing ice-crystal manes on anim_head1/2/3!
			for (int h = 0; h < 3; ++h)
			{
				const BonePose hp = ResolveHeadPose(thePlant, h, offX, offY);
				DrawIceCrystalCrown(wb, nullptr, hp, 0.88f, ctx.mTime + static_cast<float>(h) * 0.7f, ctx.mAttack, 3);
			}
			break;
		case 14: // UltimateBlueGatling: blazing triple-layer sapphire flame halo!
			DrawBlueFlameMane(wb, nullptr, headPose, 1.32f, ctx.mTime, std::max(ctx.mAttack, 0.25f), true);
			break;
		case 15: // UltimateFrostfireTri: 3 independent blazing frostfire manes!
			for (int h = 0; h < 3; ++h)
			{
				const BonePose hp = ResolveHeadPose(thePlant, h, offX, offY);
				DrawBlueFlameMane(wb, nullptr, hp, 0.86f, ctx.mTime + static_cast<float>(h) * 0.55f, ctx.mAttack, true);
				DrawIceCrystalCrown(wb, nullptr, hp, 0.84f, ctx.mTime + static_cast<float>(h) * 0.8f, ctx.mAttack, 3);
			}
			break;
		case 17: // UltimateSolarCannon: giant rotating golden solar condenser behind cannon breech!
			DrawSunPetalCollar(wb, nullptr, headPose, 31.0f, 14, 0.9f, ctx.mTime, std::max(ctx.mCharge, ctx.mWindup), true);
			break;
		case 18: // UltimateSolarMagnetAegis: colossal golden-sun halo behind fortress wall!
			DrawSunPetalCollar(wb, nullptr, bodyPose, ctx.mIsTallNut ? 40.0f : 35.0f, 14, 0.6f, ctx.mTime, std::max(ctx.mCharge, 0.3f), true);
			break;
		case 20: // UltimateBloodGloom: 8-direction crimson-violet halo nozzles behind cap!
		case 32: // ApexAbyssalGloom: grand 8-direction abyssal nozzles behind cap!
		{
			const BonePose cap = ResolveFumeCapPose(thePlant, offX, offY);
			const Sexy::Color cOut = MakeColor(42, 8, 52);
			const float rot = ctx.mTime * 0.5f;
			const bool isApex = (theFusionId == 32);
			for (int i = 0; i < 8; ++i)
			{
				const float a = rot + (static_cast<float>(i) * kTwoPi) / 8.0f;
				const float len = (isApex ? 22.0f : 18.0f) + 4.5f * Pulse01(ctx.mTime, 6.0f, static_cast<float>(i) * 0.8f) + (isApex ? 7.0f : 6.0f) * ctx.mAttack;
				EmitPetal(wb, cap.mX, cap.mY, a, 12.0f, len, isApex ? 6.0f : 5.2f,
					isApex ? MakeColor(168, 26, 118) : MakeColor(148, 22, 92),
					isApex && (i % 2 == 0) ? MakeColor(255, 214, 92) : MakeColor(255, 78, 168), cOut, 1.0f);
			}
			break;
		}
		case 30: // ApexOmniPea: golden 16-petal sovereign collar + roaring sapphire flame mane!
			DrawSunPetalCollar(wb, nullptr, headPose, 30.0f, 16, 0.78f, ctx.mTime, std::max(ctx.mCharge, 0.35f), true);
			DrawBlueFlameMane(wb, nullptr, headPose, 1.42f, ctx.mTime, std::max(ctx.mAttack, 0.32f), true);
			break;
		case 34: // ApexImmortalAegis: colossal 16-petal golden sun halo behind fortress wall!
			DrawSunPetalCollar(wb, nullptr, bodyPose, ctx.mIsTallNut ? 46.0f : 40.0f, 16, 0.65f, ctx.mTime, std::max(ctx.mCharge, 0.42f), true);
			break;
		default:
			break;
		}
		wb.Flush();
	}
}

void DrawFrontLayer(Sexy::Graphics* g, Plant* thePlant, LevelingVfx::VfxManager* theVfx, int theFusionId, const AnimContext& ctx, float offX, float offY)
{
	if (theVfx == nullptr)
		return;
	Sexy::Image* white = theVfx->EnsureWhiteImage();
	Sexy::Image* glow = theVfx->EnsureGlowImage();
	if (white == nullptr)
		return;

	const BonePose bodyPose = ResolveBodyPose(thePlant, offX, offY);
	const BonePose headPose = ResolveHeadPose(thePlant, 0, offX, offY);

	// 1) Crisp bold-outlined front accessories locked directly to live host bones.
	{
		Sexy::GraphicsStateGuard guard(*g);
		g->SetDrawMode(Sexy::Graphics::DRAWMODE_NORMAL);
		TriBatch wb(g, white);

		switch (theFusionId)
		{
		case 1: // SunPea: warm forehead sun-gem + charging core glint on muzzle/cheek!
		{
			const Vec2 gem = BoneLocal(headPose, -1.0f, -13.5f);
			EmitDiamond(wb, gem.x, gem.y, 4.4f, 4.4f, ctx.mTime * 0.8f, MakeColor(255, 250, 178), MakeColor(255, 186, 36), MakeColor(118, 62, 12), 0.9f);
			if (ctx.mCharge > 0.05f || ctx.mAttack > 0.05f)
			{
				const float pwr = std::max(ctx.mCharge, ctx.mAttack);
				const Vec2 tip = BoneLocal(headPose, 20.0f, -2.0f);
				EmitTwinkle(wb, tip.x, tip.y, 7.2f * pwr, ctx.mTime * 4.5f, MakeColor(255, 240, 118, static_cast<int>(240.0f * pwr)));
			}
			break;
		}
		case 2: // ArmorPea: riveted walnut-bronze helmet dome & chin plate on head bone!
			DrawArmorHelmet(wb, headPose, 1.0f, false);
			break;
		case 3: // SunShield: golden-bronze nut armor collar + orbiting sunlit shield crest!
		{
			DrawNutArmorBand(wb, bodyPose, ctx.mIsTallNut ? 25.0f : 23.0f, 12.0f, true, ctx.mIsTallNut);
			const float orbA = ctx.mTime * 1.15f;
			const Vec2 crest = BoneLocal(bodyPose, std::cos(orbA) * 24.0f, -14.0f + std::sin(orbA * 2.0f) * 3.5f);
			EmitDisc(wb, crest.x, crest.y, 8.2f, 8.2f, 10, MakeColor(122, 68, 18), MakeColor(122, 68, 18));
			EmitDisc(wb, crest.x, crest.y, 6.8f, 6.8f, 10, MakeColor(255, 246, 152), MakeColor(246, 172, 28));
			EmitStar(wb, crest.x, crest.y, 5.2f, 2.5f, 6, ctx.mTime * 2.2f, MakeColor(255, 255, 224), MakeColor(255, 198, 42), MakeColor(138, 72, 16), 0.55f);
			break;
		}
		case 4: // FrostFlame: front electric sapphire flame tongue tips & icy brow crest!
			DrawBlueFlameMane(wb, nullptr, headPose, 0.82f, ctx.mTime + 0.5f, ctx.mAttack, false);
			DrawIceCrystalCrown(wb, nullptr, headPose, 0.78f, ctx.mTime, ctx.mAttack, 2);
			break;
		case 5: // TwinFrost: front icy brow crest & twin muzzle frost diamonds!
		{
			const Vec2 cTip = BoneLocal(headPose, 12.0f, -11.0f);
			EmitIceCrystal(wb, cTip.x, cTip.y, -kHalfPi + 0.35f * headPose.mDirX, 3.6f, 10.5f, MakeColor(218, 252, 255), MakeColor(78, 188, 248), MakeColor(22, 62, 114));
			const Vec2 mz1 = BoneLocal(headPose, 20.0f, -5.0f);
			const Vec2 mz2 = BoneLocal(headPose, 20.0f,  2.5f);
			EmitTwinkle(wb, mz1.x, mz1.y, 3.8f + 3.2f * ctx.mAttack, ctx.mTime * 2.6f, MakeColor(196, 246, 255, 230));
			EmitTwinkle(wb, mz2.x, mz2.y, 3.2f + 2.8f * ctx.mAttack, -ctx.mTime * 2.2f, MakeColor(196, 246, 255, 220));
			break;
		}
		case 6: // IronChomper: spiked walnut-steel brow crest & riveted stem cuff!
		{
			const BonePose jaw = ResolveChomperJawPose(thePlant, offX, offY);
			const Sexy::Color cOut = MakeColor(36, 42, 54);
			const Sexy::Color cSteelTop = MakeColor(204, 214, 228);
			const Sexy::Color cSteelBot = MakeColor(108, 118, 136);
			// Spiked brow crest on head/jaw bone.
			for (int i = -1; i <= 1; ++i)
			{
				const Vec2 sp = BoneLocal(jaw, static_cast<float>(i) * 8.5f - 4.0f, -14.0f);
				EmitIceCrystal(wb, sp.x, sp.y, -kHalfPi + static_cast<float>(i) * 0.35f, 3.8f, (i == 0 ? 12.5f : 9.5f), cSteelTop, cSteelBot, cOut);
			}
			// Riveted stem cuff near root/stem.
			DrawNutArmorBand(wb, bodyPose, 14.0f, 16.0f, false, false);
			if (ctx.mChew > 0.1f)
			{
				const Vec2 ch = BoneLocal(jaw, 14.0f, 2.0f);
				EmitTwinkle(wb, ch.x, ch.y, 5.5f * ctx.mChew, ctx.mTime * 8.0f, MakeColor(255, 238, 178, 220));
			}
			break;
		}
		case 7: // CherryPea: twin dangling cherry pods & live animated sparking fuse!
			DrawCherryPodsAndFuse(wb, nullptr, headPose, 1.0f, ctx.mTime, ctx.mWindup, ctx.mAttack, false);
			break;
		case 8: // FrostSpike: glittering crystalline ice-spike glints wave!
			DrawSpikeFrostGlints(wb, nullptr, bodyPose, ctx, false);
			break;
		case 9: // MagmaMelon (Frostfire Melon): pulsing electric cyan glowing cracks + blue flame halo on basket bone!
		{
			const BonePose basket = ResolveCatapultBasketPose(thePlant, offX, offY);
			const float crackPulse = 0.55f + 0.45f * Pulse01(ctx.mTime, 5.0f, 0.2f);
			const Sexy::Color cCrack = LerpColor(MakeColor(38, 178, 255), MakeColor(196, 252, 255), crackPulse);
			// Glowing cracks across shell body.
			EmitLightningArc(wb, bodyPose.mX - 18.0f, bodyPose.mY + 12.0f, bodyPose.mX - 3.0f, bodyPose.mY - 4.0f, 3, 2.6f, 0.7f, cCrack, MakeColor(232, 254, 255), 1.35f);
			EmitLightningArc(wb, bodyPose.mX + 16.0f, bodyPose.mY + 10.0f, bodyPose.mX + 2.0f, bodyPose.mY - 2.0f, 3, 2.6f, 1.9f, cCrack, MakeColor(232, 254, 255), 1.25f);
			// Blue flame halo locked directly to live catapult arm/basket bone!
			DrawBlueFlameMane(wb, nullptr, basket, 0.78f, ctx.mTime, std::max(ctx.mAttack, crackPulse * 0.35f), false);
			break;
		}
		case 10: // VampireFume: glowing magenta eye-glint, twin fangs & violet siphon wisps!
			DrawVampireFangsAndEyes(wb, nullptr, ResolveFumeCapPose(thePlant, offX, offY), ctx, false);
			break;
		case 11: // BlueTorch: crystalline ice spikes rigidly anchored at stump roots + 1.55x sapphire flame roar tips!
		{
			const BonePose flamePose = ResolveTorchFlamePose(thePlant, offX, offY);
			const float surge = std::sin(ctx.mAttack * kHalfPi); // 0 -> 1 on pea ignition -> 1.55x flame height!
			DrawBlueFlameMane(wb, nullptr, flamePose, 1.05f, ctx.mTime, surge, false);
			// Rigid crystalline ice spikes flanking stump base (no rubber bend!).
			const Sexy::Color cOut = MakeColor(18, 56, 112);
			const Sexy::Color cL = MakeColor(204, 250, 255);
			const Sexy::Color cD = MakeColor(58, 178, 248);
			const float rootX = 40.0f + offX;
			const float rootY = 63.0f + offY;
			EmitIceCrystal(wb, rootX - 20.0f, rootY, -kHalfPi - 0.55f, 4.4f, 13.0f, cL, cD, cOut);
			EmitIceCrystal(wb, rootX - 13.0f, rootY + 2.0f, -kHalfPi - 0.25f, 3.8f, 9.5f, cL, cD, cOut);
			EmitIceCrystal(wb, rootX + 13.0f, rootY + 2.0f, -kHalfPi + 0.25f, 3.8f, 9.5f, cL, cD, cOut);
			EmitIceCrystal(wb, rootX + 20.0f, rootY, -kHalfPi + 0.55f, 4.4f, 13.0f, cL, cD, cOut);
			break;
		}
		case 12: // MagnetNut: steel armor band + crackling red/silver horseshoe magnet crown!
		{
			const float bandY = ctx.mIsTallNut ? 18.0f : 12.0f;
			const float crownY = ctx.mIsTallNut ? -40.0f : -26.0f;
			DrawNutArmorBand(wb, bodyPose, ctx.mIsTallNut ? 25.0f : 23.0f, bandY, false, ctx.mIsTallNut);
			const float magBoost = std::max(ctx.mAttack, ctx.mActiveMagnetCount > 0 ? 0.75f : 0.0f);
			DrawHorseshoeMagnetCrown(wb, nullptr, bodyPose, crownY, 1.0f, ctx.mTime, magBoost, false);
			break;
		}
		case 13: // FrostThreepeater: 3 crisp frost cheek-gems / muzzle glints on anim_head1/2/3!
			for (int h = 0; h < 3; ++h)
			{
				const BonePose hp = ResolveHeadPose(thePlant, h, offX, offY);
				const Vec2 gem = BoneLocal(hp, -2.0f, -10.5f);
				EmitDiamond(wb, gem.x, gem.y, 3.2f, 4.2f, 0.0f, MakeColor(224, 252, 255), MakeColor(62, 186, 248), MakeColor(22, 62, 114), 0.8f);
				const Vec2 mz = BoneLocal(hp, 16.0f, -1.0f);
				EmitTwinkle(wb, mz.x, mz.y, 3.0f + 3.0f * ctx.mAttack, ctx.mTime * 2.5f + static_cast<float>(h), MakeColor(196, 246, 255, 225));
			}
			break;
		case 14: // UltimateBlueGatling: armored helm + twin blue-flame crown plumes + 4-barrel rotating gatling + cyan muzzle aura!
		{
			DrawArmorHelmet(wb, headPose, 1.08f, true);
			// Roaring twin blue-flame crown plumes flaring left & right atop helm!
			const Vec2 plumeL = BoneLocal(headPose, -12.0f, -18.5f);
			const Vec2 plumeR = BoneLocal(headPose,  10.0f, -18.5f);
			const float pf = 1.0f + 0.35f * ctx.mAttack + 0.14f * Pulse01(ctx.mTime, 12.0f, 0.2f);
			EmitFlameTongue(wb, plumeL.x, plumeL.y, -kHalfPi - 0.55f * headPose.mDirX, 4.4f, 16.5f * pf,
				Wave(ctx.mTime, 11.0f, 0.0f) * 2.5f, MakeColor(30, 148, 255), MakeColor(82, 228, 255), MakeColor(232, 254, 255), MakeColor(18, 48, 108));
			EmitFlameTongue(wb, plumeR.x, plumeR.y, -kHalfPi + 0.42f * headPose.mDirX, 4.0f, 14.5f * pf,
				Wave(ctx.mTime, 10.0f, 1.1f) * 2.2f, MakeColor(30, 148, 255), MakeColor(82, 228, 255), MakeColor(232, 254, 255), MakeColor(18, 48, 108));

			const Vec2 snout = BoneLocal(headPose, 23.0f, -1.5f);
			EmitDisc(wb, snout.x, snout.y, 9.6f, 10.0f, 12, MakeColor(28, 42, 76), MakeColor(28, 42, 76));
			EmitDisc(wb, snout.x, snout.y, 7.9f, 8.3f, 12, MakeColor(138, 232, 255), MakeColor(48, 122, 198));
			// Golden muzzle bezel collar + 4 rotating barrels.
			EmitEllipseOutline(wb, snout.x, snout.y, 8.4f, 8.8f, 14, 0.9f, MakeColor(255, 224, 96));
			const float spin = ctx.mTime * (3.8f + 11.0f * ctx.mAttack);
			for (int b = 0; b < 4; ++b)
			{
				const float a = spin + static_cast<float>(b) * kHalfPi;
				const float bx = snout.x + std::cos(a) * 3.9f;
				const float by = snout.y + std::sin(a) * 4.1f;
				EmitRoundDot(wb, bx, by, 1.95f, MakeColor(18, 36, 72), MakeColor(224, 248, 255), 0.65f);
			}
			DrawBlueFlameMane(wb, nullptr, headPose, 0.92f, ctx.mTime + 0.4f, std::max(ctx.mAttack, 0.22f), false);
			break;
		}
		case 15: // UltimateFrostfireTri: 3 crowned frostfire heads + shimmering snow-flame motes!
			for (int h = 0; h < 3; ++h)
			{
				const BonePose hp = ResolveHeadPose(thePlant, h, offX, offY);
				DrawBlueFlameMane(wb, nullptr, hp, 0.68f, ctx.mTime + static_cast<float>(h) * 0.6f, std::max(ctx.mAttack, 0.18f), false);
				const Vec2 gem = BoneLocal(hp, -1.0f, -11.0f);
				EmitDiamond(wb, gem.x, gem.y, 3.8f, 4.8f, 0.0f, MakeColor(255, 244, 152), MakeColor(62, 206, 255), MakeColor(36, 52, 108), 0.85f);
				const Vec2 mz = BoneLocal(hp, 17.0f, -1.0f);
				EmitTwinkle(wb, mz.x, mz.y, 3.5f + 3.2f * ctx.mAttack, ctx.mTime * 2.8f + static_cast<float>(h),
					(h % 2 == 0) ? MakeColor(148, 244, 255, 230) : MakeColor(255, 212, 118, 230));
			}
			break;
		case 16: // UltimateFrostfireMelon: giant obsidian-sapphire fissures + roaring frostfire halo on basket + crystalline frostfire crown!
		{
			const BonePose basket = ResolveCatapultBasketPose(thePlant, offX, offY);
			const float pulse = 0.55f + 0.45f * Pulse01(ctx.mTime, 5.5f, 0.0f);
			const Sexy::Color cCrack = LerpColor(MakeColor(82, 188, 255), MakeColor(232, 168, 255), pulse);
			EmitLightningArc(wb, bodyPose.mX - 20.0f, bodyPose.mY + 14.0f, bodyPose.mX - 2.0f, bodyPose.mY - 6.0f, 4, 3.2f, 0.5f, cCrack, MakeColor(255, 255, 255), 1.6f);
			EmitLightningArc(wb, bodyPose.mX + 20.0f, bodyPose.mY + 12.0f, bodyPose.mX + 2.0f, bodyPose.mY - 6.0f, 4, 3.2f, 1.7f, cCrack, MakeColor(255, 255, 255), 1.6f);
			DrawBlueFlameMane(wb, nullptr, basket, 1.08f, ctx.mTime, std::max(ctx.mAttack, 0.35f), false);
			// Crystalline frostfire crown perched over the melon body!
			const BonePose crownPose = bodyPose;
			DrawIceCrystalCrown(wb, nullptr, crownPose, 0.96f, ctx.mTime, std::max(ctx.mAttack, pulse * 0.4f), 3);
			break;
		}
		case 17: // UltimateSolarCannon: twin cherry pods + sizzling fuse + gilded breech collar!
			DrawArmorHelmet(wb, headPose, 1.02f, true);
			DrawCherryPodsAndFuse(wb, nullptr, headPose, 1.15f, ctx.mTime, ctx.mWindup, ctx.mAttack, true);
			break;
		case 18: // UltimateSolarMagnetAegis: fortress gold-steel wall + radiant sun medallion + horseshoe crown + floating twin magnetic coils with crackling blue-gold arcs!
		{
			const float bandY = ctx.mIsTallNut ? 18.0f : 12.0f;
			const float crownY = ctx.mIsTallNut ? -42.0f : -28.0f;
			DrawNutArmorBand(wb, bodyPose, ctx.mIsTallNut ? 27.0f : 25.0f, bandY, true, ctx.mIsTallNut);
			// Giant golden sun-core shield medallion.
			const Vec2 med = BoneLocal(bodyPose, 0.0f, bandY);
			EmitDisc(wb, med.x, med.y, 11.2f, 11.2f, 12, MakeColor(102, 58, 12), MakeColor(102, 58, 12));
			EmitDisc(wb, med.x, med.y, 9.4f, 9.4f, 12, MakeColor(255, 252, 198), MakeColor(255, 178, 28));
			EmitStar(wb, med.x, med.y, 7.4f, 3.4f, 8, ctx.mTime * 1.8f, MakeColor(255, 255, 240), MakeColor(255, 204, 42), MakeColor(128, 66, 12), 0.55f);
			const float magBoost = std::max(0.50f, std::max(ctx.mAttack, ctx.mActiveMagnetCount > 0 ? 1.0f : 0.0f));
			DrawHorseshoeMagnetCrown(wb, nullptr, bodyPose, crownY, 1.18f, ctx.mTime, magBoost, true);

			// Twin floating gold-cyan magnetic pylon coils snapping arcs to the magnet crown!
			const float coilBobL = std::sin(ctx.mTime * 3.6f) * 3.0f;
			const float coilBobR = std::sin(ctx.mTime * 3.6f + kPi) * 3.0f;
			const Vec2 coilL = { bodyPose.mX - 31.0f, bodyPose.mY + crownY * 0.55f + coilBobL };
			const Vec2 coilR = { bodyPose.mX + 31.0f, bodyPose.mY + crownY * 0.55f + coilBobR };
			const Vec2 crownTop = BoneLocal(bodyPose, 0.0f, crownY - 12.0f);
			const Sexy::Color cInk = MakeColor(32, 26, 48);
			for (int side = 0; side < 2; ++side)
			{
				const Vec2& cp = (side == 0) ? coilL : coilR;
				EmitDiamond(wb, cp.x, cp.y, 4.8f, 6.2f, 0.0f,
					side == 0 ? MakeColor(255, 232, 118) : MakeColor(118, 242, 255),
					side == 0 ? MakeColor(218, 146, 26) : MakeColor(28, 148, 224),
					cInk, 0.85f);
				EmitLightningArc(wb, cp.x, cp.y - 3.0f, crownTop.x + (side == 0 ? -12.0f : 12.0f), crownTop.y,
					5, 3.6f + 2.0f * magBoost, ctx.mTime * 1.4f + static_cast<float>(side) * 1.8f,
					side == 0 ? MakeColor(255, 214, 72, 225) : MakeColor(68, 228, 255, 225),
					MakeColor(246, 254, 255, 255), 1.1f);
			}
			break;
		}
		case 19: // UltimateIronDevourer: spiked furnace-steel jaw armor + crimson-gold energy pulses!
		{
			const BonePose jaw = ResolveChomperJawPose(thePlant, offX, offY);
			const Sexy::Color cOut = MakeColor(36, 26, 36);
			const Sexy::Color cSteelTop = MakeColor(222, 214, 196);
			const Sexy::Color cSteelBot = MakeColor(104, 102, 118);
			for (int i = -2; i <= 2; ++i)
			{
				const Vec2 sp = BoneLocal(jaw, static_cast<float>(i) * 6.4f - 2.0f, -15.5f);
				EmitIceCrystal(wb, sp.x, sp.y, -kHalfPi + static_cast<float>(i) * 0.28f, 3.9f, (i == 0 ? 15.5f : 11.5f), cSteelTop, cSteelBot, cOut);
			}
			// Glowing furnace ember slits.
			const float ember = 0.65f + 0.35f * Pulse01(ctx.mTime, 7.5f, 0.0f) + 0.4f * ctx.mChew;
			const Vec2 v1 = BoneLocal(jaw, -6.0f, 3.0f);
			const Vec2 v2 = BoneLocal(jaw,  4.0f, 4.0f);
			EmitDisc(wb, v1.x, v1.y, 4.2f * ember, 2.7f * ember, 8, MakeColor(255, 240, 148), MakeColor(255, 76, 24));
			EmitDisc(wb, v2.x, v2.y, 3.8f * ember, 2.5f * ember, 8, MakeColor(255, 240, 148), MakeColor(255, 76, 24));
			DrawNutArmorBand(wb, bodyPose, 17.0f, 15.0f, true, false);
			break;
		}
		case 20: // UltimateBloodGloom: crimson-violet fangs, glowing eyes & siphon tendrils!
			DrawVampireFangsAndEyes(wb, nullptr, ResolveFumeCapPose(thePlant, offX, offY), ctx, true);
			break;
		case 21: // UltimateGlacialSpike: giant glacier crown impale wave + glittering ice shards!
			DrawSpikeFrostGlints(wb, nullptr, bodyPose, ctx, true);
			break;
		case 30: // ApexOmniPea: gilded helm + twin sapphire plumes + cherry pods & fuse + 4-barrel gatling collar!
		{
			DrawArmorHelmet(wb, headPose, 1.12f, true);
			DrawCherryPodsAndFuse(wb, nullptr, headPose, 1.18f, ctx.mTime, ctx.mWindup, ctx.mAttack, true);
			const Vec2 plumeL = BoneLocal(headPose, -12.0f, -19.5f);
			const Vec2 plumeR = BoneLocal(headPose,  10.0f, -19.5f);
			const float pf = 1.0f + 0.38f * ctx.mAttack + 0.16f * Pulse01(ctx.mTime, 12.0f, 0.2f);
			EmitFlameTongue(wb, plumeL.x, plumeL.y, -kHalfPi - 0.55f * headPose.mDirX, 4.8f, 18.5f * pf,
				Wave(ctx.mTime, 11.0f, 0.0f) * 2.6f, MakeColor(30, 148, 255), MakeColor(86, 232, 255), MakeColor(255, 248, 206), MakeColor(18, 48, 108));
			EmitFlameTongue(wb, plumeR.x, plumeR.y, -kHalfPi + 0.42f * headPose.mDirX, 4.4f, 16.5f * pf,
				Wave(ctx.mTime, 10.0f, 1.1f) * 2.3f, MakeColor(30, 148, 255), MakeColor(86, 232, 255), MakeColor(255, 248, 206), MakeColor(18, 48, 108));
			const Vec2 snout = BoneLocal(headPose, 24.0f, -1.5f);
			EmitDisc(wb, snout.x, snout.y, 10.6f, 11.0f, 12, MakeColor(28, 38, 72), MakeColor(28, 38, 72));
			EmitDisc(wb, snout.x, snout.y, 8.8f, 9.2f, 12, MakeColor(148, 238, 255), MakeColor(48, 122, 206));
			EmitEllipseOutline(wb, snout.x, snout.y, 9.4f, 9.8f, 14, 1.05f, MakeColor(255, 224, 92));
			const float spin = ctx.mTime * (4.4f + 12.0f * ctx.mAttack);
			for (int b = 0; b < 4; ++b)
			{
				const float a = spin + static_cast<float>(b) * kHalfPi;
				EmitRoundDot(wb, snout.x + std::cos(a) * 4.4f, snout.y + std::sin(a) * 4.6f, 2.15f, MakeColor(18, 36, 72), MakeColor(255, 242, 168), 0.7f);
			}
			DrawBlueFlameMane(wb, nullptr, headPose, 0.96f, ctx.mTime + 0.4f, std::max(ctx.mAttack, 0.28f), false);
			break;
		}
		case 31: // ApexAstralMelon: galactic cobalt fissures + roaring frostfire basket mane + ice crown!
		{
			const BonePose basket = ResolveCatapultBasketPose(thePlant, offX, offY);
			const float pulse = 0.55f + 0.45f * Pulse01(ctx.mTime, 5.8f, 0.0f);
			const Sexy::Color cCrack = LerpColor(MakeColor(82, 212, 255), MakeColor(255, 222, 108), pulse);
			EmitLightningArc(wb, bodyPose.mX - 22.0f, bodyPose.mY + 14.0f, bodyPose.mX - 2.0f, bodyPose.mY - 6.0f, 4, 3.4f, 0.5f, cCrack, MakeColor(255, 255, 255), 1.65f);
			EmitLightningArc(wb, bodyPose.mX + 22.0f, bodyPose.mY + 12.0f, bodyPose.mX + 2.0f, bodyPose.mY - 6.0f, 4, 3.4f, 1.7f, cCrack, MakeColor(255, 255, 255), 1.65f);
			DrawBlueFlameMane(wb, nullptr, basket, 1.18f, ctx.mTime, std::max(ctx.mAttack, 0.40f), false);
			DrawIceCrystalCrown(wb, nullptr, bodyPose, 1.04f, ctx.mTime, std::max(ctx.mAttack, pulse * 0.45f), 3);
			break;
		}
		case 32: // ApexAbyssalGloom: crimson-violet fangs, hypnotic glowing eyes + golden solar forehead heart!
		{
			const BonePose cap = ResolveFumeCapPose(thePlant, offX, offY);
			DrawVampireFangsAndEyes(wb, nullptr, cap, ctx, true);
			const Vec2 heart = BoneLocal(cap, 0.0f, -15.5f);
			EmitStar(wb, heart.x, heart.y, 7.6f, 3.4f, 8, ctx.mTime * 1.6f,
				MakeColor(255, 254, 224), MakeColor(255, 198, 48), MakeColor(92, 28, 62), 0.72f);
			break;
		}
		case 33: // ApexEternalGlacierSpike: glacial crown spikes + extra cobalt outer flank spikes!
		{
			DrawSpikeFrostGlints(wb, nullptr, bodyPose, ctx, true);
			const Sexy::Color cOut = MakeColor(16, 28, 86);
			EmitIceCrystal(wb, bodyPose.mX - 38.0f, bodyPose.mY + 12.0f, -kHalfPi - 0.36f, 5.2f, 22.0f, MakeColor(224, 248, 255), MakeColor(78, 168, 255), cOut);
			EmitIceCrystal(wb, bodyPose.mX + 38.0f, bodyPose.mY + 12.0f, -kHalfPi + 0.36f, 5.2f, 22.0f, MakeColor(224, 248, 255), MakeColor(78, 168, 255), cOut);
			break;
		}
		case 34: // ApexImmortalAegis: double gold-steel bands + blazing 12-ray sun medallion + gilded magnet crown + twin levitating pylon coils!
		{
			const float bandY = ctx.mIsTallNut ? 18.0f : 12.0f;
			const float crownY = ctx.mIsTallNut ? -44.0f : -30.0f;
			DrawNutArmorBand(wb, bodyPose, ctx.mIsTallNut ? 29.0f : 27.0f, bandY, true, ctx.mIsTallNut);
			const Vec2 med = BoneLocal(bodyPose, 0.0f, bandY);
			EmitDisc(wb, med.x, med.y, 13.5f, 13.5f, 14, MakeColor(98, 52, 10), MakeColor(98, 52, 10));
			EmitDisc(wb, med.x, med.y, 11.4f, 11.4f, 14, MakeColor(255, 252, 206), MakeColor(255, 178, 28));
			EmitStar(wb, med.x, med.y, 9.6f, 4.2f, 12, ctx.mTime * 1.9f, MakeColor(255, 255, 244), MakeColor(255, 208, 42), MakeColor(124, 62, 10), 0.58f);
			const float magBoost = std::max(0.65f, std::max(ctx.mAttack, ctx.mActiveMagnetCount > 0 ? 1.0f : 0.0f));
			DrawHorseshoeMagnetCrown(wb, nullptr, bodyPose, crownY, 1.28f, ctx.mTime, magBoost, true);

			const float coilBobL = std::sin(ctx.mTime * 3.8f) * 3.8f;
			const float coilBobR = std::sin(ctx.mTime * 3.8f + kPi) * 3.8f;
			const Vec2 coilL = { bodyPose.mX - 38.0f, bodyPose.mY + crownY * 0.52f + coilBobL };
			const Vec2 coilR = { bodyPose.mX + 38.0f, bodyPose.mY + crownY * 0.52f + coilBobR };
			const Vec2 crownTop = BoneLocal(bodyPose, 0.0f, crownY - 14.0f);
			const Sexy::Color cInk = MakeColor(32, 26, 48);
			for (int side = 0; side < 2; ++side)
			{
				const Vec2& cp = (side == 0) ? coilL : coilR;
				EmitDiamond(wb, cp.x, cp.y, 5.8f, 8.2f, 0.0f,
					side == 0 ? MakeColor(255, 236, 126) : MakeColor(126, 246, 255),
					side == 0 ? MakeColor(218, 146, 24) : MakeColor(24, 148, 226),
					cInk, 0.9f);
				EmitRivet(wb, cp.x, cp.y, 2.1f, MakeColor(255, 252, 232), cInk);
				// Dual live solar-gold + electric-cyan lightning arcs from each levitating pylon!
				EmitLightningArc(wb, cp.x, cp.y - 4.0f, crownTop.x + (side == 0 ? -14.0f : 14.0f), crownTop.y,
					5, 4.2f + 2.2f * magBoost, ctx.mTime * 1.6f + static_cast<float>(side) * 1.9f,
					side == 0 ? MakeColor(255, 218, 72, 235) : MakeColor(72, 234, 255, 235),
					MakeColor(248, 254, 255, 255), 1.3f);
				EmitLightningArc(wb, cp.x, cp.y + 4.0f, med.x + (side == 0 ? -11.0f : 11.0f), med.y,
					4, 2.8f, -ctx.mTime * 1.9f + static_cast<float>(side),
					side == 0 ? MakeColor(72, 234, 255, 195) : MakeColor(255, 218, 72, 195),
					MakeColor(246, 254, 255, 240), 0.9f);
			}
			break;
		}
		case 35: // ApexDevourerSovereign: 7 serrated forged steel-crimson jaw fangs + molten gold furnace slits!
		{
			const BonePose jaw = ResolveChomperJawPose(thePlant, offX, offY);
			const Sexy::Color cOut = MakeColor(26, 12, 18);
			const Sexy::Color cSteelTop = MakeColor(236, 224, 206);
			const Sexy::Color cSteelBot = MakeColor(76, 68, 86);
			for (int i = -3; i <= 3; ++i)
			{
				const Vec2 sp = BoneLocal(jaw, static_cast<float>(i) * 5.2f - 2.0f, -15.5f);
				const float h = (i == 0) ? 19.0f : ((std::abs(i) == 1) ? 15.0f : 12.0f);
				EmitIceCrystal(wb, sp.x, sp.y, -kHalfPi + static_cast<float>(i) * 0.24f, 4.1f, h,
					LerpColor(cSteelTop, MakeColor(255, 86, 56), (i % 2 == 0) ? 0.10f : 0.42f), cSteelBot, cOut);
			}
			const float ember = 0.72f + 0.35f * Pulse01(ctx.mTime, 8.2f, 0.0f) + 0.45f * ctx.mChew;
			const Vec2 v1 = BoneLocal(jaw, -6.5f, 3.0f);
			const Vec2 v2 = BoneLocal(jaw,  4.5f, 4.0f);
			EmitDisc(wb, v1.x, v1.y, 4.8f * ember, 3.1f * ember, 8, MakeColor(255, 246, 168), MakeColor(255, 72, 24));
			EmitDisc(wb, v2.x, v2.y, 4.4f * ember, 2.8f * ember, 8, MakeColor(255, 246, 168), MakeColor(255, 72, 24));
			DrawNutArmorBand(wb, bodyPose, 19.0f, 15.0f, true, false);
			break;
		}
		default:
			break;
		}
		wb.Flush();
	}

	// 2) Additive elemental bloom pass on top (flames, sun core, lightning, vampire eye-glints!).
	if (glow != nullptr)
	{
		Sexy::GraphicsStateGuard guard(*g);
		g->SetDrawMode(Sexy::Graphics::DRAWMODE_ADDITIVE);
		TriBatch gb(g, glow);

		if (theFusionId == 1 && (ctx.mCharge > 0.05f || ctx.mAttack > 0.05f))
		{
			const float pwr = std::max(ctx.mCharge, ctx.mAttack);
			const Vec2 tip = BoneLocal(headPose, 19.0f, -2.0f);
			gb.AddGlowSprite(tip.x, tip.y, 16.0f * pwr, 16.0f * pwr, MakeColor(255, 218, 68, static_cast<int>(130.0f * pwr)));
		}
		else if (theFusionId == 3 || theFusionId == 18)
		{
			const float glowA = 64.0f + 74.0f * ctx.mCharge;
			gb.AddGlowSprite(bodyPose.mX, bodyPose.mY - 4.0f, ctx.mIsTallNut ? 32.0f : 28.0f, ctx.mIsTallNut ? 38.0f : 30.0f, MakeColor(255, 214, 72, static_cast<int>(glowA)));
		}
		else if (theFusionId == 5 || theFusionId == 13 || theFusionId == 21)
		{
			gb.AddGlowSprite(headPose.mX, headPose.mY - 6.0f, 18.0f, 16.0f, MakeColor(96, 224, 255, static_cast<int>(64.0f + 60.0f * ctx.mAttack)));
		}
		else if (theFusionId == 7 || theFusionId == 17)
		{
			const float pwr = std::max(ctx.mWindup, ctx.mAttack);
			const Vec2 fuse = BoneLocal(headPose, -12.0f, -24.0f);
			gb.AddGlowSprite(fuse.x, fuse.y, 12.0f + 8.0f * pwr, 12.0f + 8.0f * pwr, MakeColor(255, 168, 48, static_cast<int>(92.0f + 95.0f * pwr)));
		}
		else if (theFusionId == 4 || theFusionId == 14 || theFusionId == 15)
		{
			const Vec2 crown = BoneLocal(headPose, -4.0f, -15.0f);
			gb.AddGlowSprite(crown.x, crown.y, 20.0f, 18.0f, MakeColor(48, 212, 255, static_cast<int>(78.0f + 85.0f * ctx.mAttack)));
		}
		else if (theFusionId == 9 || theFusionId == 16)
		{
			const BonePose basket = ResolveCatapultBasketPose(thePlant, offX, offY);
			gb.AddGlowSprite(basket.mX, basket.mY, 22.0f, 22.0f, MakeColor(48, 210, 255, static_cast<int>(92.0f + 80.0f * ctx.mAttack)));
		}
		else if (theFusionId == 11)
		{
			const BonePose flamePose = ResolveTorchFlamePose(thePlant, offX, offY);
			const float surge = 1.0f + 0.55f * std::sin(ctx.mAttack * kHalfPi);
			gb.AddGlowSprite(flamePose.mX, flamePose.mY - 8.0f * surge, 24.0f * surge, 28.0f * surge, MakeColor(112, 238, 255, static_cast<int>(105.0f + 95.0f * ctx.mAttack)));
		}
		else if ((theFusionId == 10 || theFusionId == 20 || theFusionId == 32) && ctx.mEyesOpen)
		{
			const BonePose cap = ResolveFumeCapPose(thePlant, offX, offY);
			const Sexy::Color cG = (theFusionId == 20 || theFusionId == 32) ? MakeColor(255, 58, 138, 118) : MakeColor(232, 72, 255, 102);
			const Vec2 e1 = BoneLocal(cap, 1.0f, -4.5f);
			const Vec2 e2 = BoneLocal(cap, 10.5f, -4.5f);
			gb.AddGlowSprite(e1.x, e1.y, 7.0f, 5.5f, cG);
			gb.AddGlowSprite(e2.x, e2.y, 6.5f, 5.0f, cG);
		}
		if (theFusionId == 12 || theFusionId == 18 || theFusionId == 34)
		{
			const float crownY = ctx.mIsTallNut ? -44.0f : -30.0f;
			const Vec2 pole = BoneLocal(bodyPose, 0.0f, crownY - 14.0f);
			gb.AddGlowSprite(pole.x, pole.y, 22.0f, 12.0f, MakeColor(62, 226, 255, static_cast<int>(84.0f + 92.0f * std::max(ctx.mAttack, ctx.mActiveMagnetCount > 0 ? 0.65f : 0.0f))));
		}
		gb.Flush();
	}

	// 3) Tier-3 Grand Apex Sovereign Front-Pass: 2.5D satellites, bespoke lineage VFX & elevated 1.08f Royal Crown!
	if (IsApexFusionId(theFusionId))
	{
		const float groundX = 40.0f + offX;
		const float groundY = 65.0f + offY;
		Sexy::Color apexPrimary, apexSecondary, apexCore;
		GetUltimateHaloColors(theFusionId, apexPrimary, apexSecondary, apexCore);

		switch (theFusionId)
		{
		case 30: // ApexOmniPea: 6 front prismatic satellites + 6 front blue-flame/cherry/sun orbs + blazing sapphire-gold triple barrel aura!
			LevelingVfx::DrawOrbitingMythicRelics(g, groundX, 30.0f + offY, 47.0f, 14.5f, 6, apexPrimary, apexSecondary, ctx.mTime, true);
			DrawApexOmniTriOrbs(g, white, glow, groundX, bodyPose.mY - 8.0f, 40.0f, 12.5f, ctx.mTime * 1.15f + 0.5f, true);
			DrawApexOmniTripleBarrelAura(g, white, glow, headPose, ctx.mTime, ctx.mAttack);
			break;
		case 31: // ApexAstralMelon: front double galactic comet rings + 5 front satellites + golden butter-star crown + cascading frostfire stardust!
			DrawTiltedCometRing(g, white, glow, bodyPose.mX, bodyPose.mY - 6.0f, 50.0f, 15.5f, -0.34f, ctx.mTime, true);
			DrawTiltedCometRing(g, white, glow, bodyPose.mX, bodyPose.mY - 6.0f, 45.0f, 13.0f, 0.28f, -ctx.mTime * 0.92f + 1.0f, true);
			LevelingVfx::DrawOrbitingMythicRelics(g, bodyPose.mX, bodyPose.mY - 12.0f, 46.0f, 14.0f, 5, apexPrimary, apexCore, ctx.mTime, true);
			DrawButterStarCrown(g, white, glow, bodyPose.mX, bodyPose.mY - 22.0f, ctx.mTime, ctx.mAttack);
			DrawFrostfireStardustCascade(g, white, bodyPose.mX, bodyPose.mY, ctx.mTime);
			break;
		case 32: // ApexAbyssalGloom: 6 front hypnotic soul-wisps + 6 front relics + rising golden-violet abyssal motes!
		{
			LevelingVfx::DrawOrbitingMythicRelics(g, groundX, bodyPose.mY - 12.0f, 47.0f, 14.5f, 6, apexPrimary, apexCore, -ctx.mTime * 0.85f, true);
			DrawApexPhantomSoulWisps(g, white, glow, groundX, bodyPose.mY - 8.0f, 40.0f, 12.5f, ctx.mTime, true);
			Sexy::GraphicsStateGuard guard(*g);
			g->SetDrawMode(Sexy::Graphics::DRAWMODE_ADDITIVE);
			TriBatch tb(g, white);
			for (int i = 0; i < 10; ++i)
			{
				const float fi = static_cast<float>(i);
				const float life = std::fmod(std::abs(ctx.mTime * (0.50f + 0.06f * static_cast<float>(i % 3)) + fi * 0.10f), 1.0f);
				const float spawnA = fi * 2.39996f + ctx.mTime * 0.30f;
				const float ex = groundX + std::cos(spawnA) * 34.0f + std::sin(life * kTwoPi + fi) * 4.5f;
				const float ey = groundY - 4.0f - life * 50.0f;
				const float fade = std::sin(life * kPi);
				const Sexy::Color sc = (i % 3 == 0) ? MakeColor(255, 224, 96) : ((i % 3 == 1) ? MakeColor(212, 86, 255) : MakeColor(255, 58, 146));
				EmitDisc(tb, ex, ey, 2.7f * fade + 0.6f, 2.7f * fade + 0.6f, 8, WithAlpha(MakeColor(255, 240, 220), static_cast<int>(220.0f * fade)), WithAlpha(sc, 0));
			}
			tb.Flush();
			break;
		}
		case 33: // ApexEternalGlacierSpike: 5 front satellites + crackling cyan-gold magnetic lightning arcs + swirling blizzard vortex!
			LevelingVfx::DrawOrbitingMythicRelics(g, bodyPose.mX, bodyPose.mY - 10.0f, 44.0f, 12.5f, 5, apexPrimary, apexSecondary, ctx.mTime, true);
			DrawApexGlacierLightningAndBlizzard(g, white, groundX, groundY - 1.0f, ctx.mTime, ctx.mAttack);
			break;
		case 34: // ApexImmortalAegis: colossal golden-cyan hexagonal fortress dome + 6 front satellites!
			DrawApexAegisDome(g, white, glow, bodyPose.mX, groundY + 1.0f, ctx.mIsTallNut ? 46.0f : 42.0f, ctx.mIsTallNut ? 94.0f : 72.0f, ctx.mTime, true);
			LevelingVfx::DrawOrbitingMythicRelics(g, bodyPose.mX, bodyPose.mY - (ctx.mIsTallNut ? 18.0f : 8.0f), 47.0f, 14.5f, 6, apexSecondary, apexCore, ctx.mTime, true);
			break;
		case 35: // ApexDevourerSovereign: 6 front forged steel spikes + 5 front satellites + 3 molten gold-crimson roar waves!
		{
			LevelingVfx::DrawOrbitingMythicRelics(g, groundX, bodyPose.mY - 14.0f, 47.0f, 14.0f, 5, apexSecondary, apexCore, -ctx.mTime * 0.9f, true);
			DrawApexSteelSpikes(g, white, glow, groundX, bodyPose.mY - 8.0f, 40.0f, 12.5f, ctx.mTime, true);
			Sexy::GraphicsStateGuard guard(*g);
			g->SetDrawMode(Sexy::Graphics::DRAWMODE_ADDITIVE);
			TriBatch tb(g, white);
			for (int w = 0; w < 3; ++w)
			{
				const float wave = std::fmod(std::abs(ctx.mTime * 1.15f + static_cast<float>(w) / 3.0f), 1.0f);
				const float fade = 1.0f - wave;
				const Sexy::Color rCol = LerpColor(MakeColor(255, 212, 82), MakeColor(255, 58, 38), wave);
				EmitEllipseOutline(tb, groundX, groundY, 22.0f + 36.0f * wave, 7.0f + 13.0f * wave, 24, 1.85f * fade,
					WithAlpha(rCol, static_cast<int>(225.0f * fade)));
			}
			tb.Flush();
			break;
		}
		default:
			break;
		}

		// Elevated floating Royal Sovereign Crown (scale 1.08f + ApexPrismatic shimmer gleam!).
		Vec2 top{ headPose.mX, headPose.mY - 38.0f };
		if (theFusionId == 31)
		{
			top = { bodyPose.mX, bodyPose.mY - 46.0f };
		}
		else if (theFusionId == 32)
		{
			const BonePose cap = ResolveFumeCapPose(thePlant, offX, offY);
			top = { cap.mX, cap.mY - 38.0f };
		}
		else if (theFusionId == 33)
		{
			top = { groundX, groundY - 76.0f };
		}
		else if (theFusionId == 34)
		{
			top = { bodyPose.mX, groundY - (ctx.mIsTallNut ? 94.0f : 72.0f) - 2.0f };
		}
		top.x = std::clamp(top.x, 12.0f + offX, 70.0f + offX);
		top.y = std::clamp(top.y, -34.0f + offY, 26.0f + offY);
		DrawElevatedApexCrown(g, white, glow, top.x, top.y, apexPrimary, ctx.mTime);
	}
	// 4) Tier-2 Ultimate Front-Pass 2.5D Orbiting Satellites, Signature Motes & Sculpted Crown Crest!
	else if (theFusionId >= 14 && theFusionId <= 21)
	{
		const float groundX = 40.0f + offX;
		const float groundY = 65.0f + offY;
		Sexy::Color ultPrimary, ultSecondary, ultCore;
		GetUltimateHaloColors(theFusionId, ultPrimary, ultSecondary, ultCore);

		switch (theFusionId)
		{
		case 14: // Front-pass frost-plasma shells + bright ice-cyan muzzle aura!
		{
			DrawFrostPlasmaShells(g, white, glow, groundX, bodyPose.mY - 8.0f, 38.0f, 11.5f, ctx.mTime, headPose.mDirX, true);
			const Vec2 mz = BoneLocal(headPose, 26.0f, -1.5f);
			if (glow != nullptr)
			{
				Sexy::GraphicsStateGuard guard(*g);
				g->SetDrawMode(Sexy::Graphics::DRAWMODE_ADDITIVE);
				TriBatch gb(g, glow);
				gb.AddGlowSprite(mz.x, mz.y, 17.0f + 9.0f * ctx.mAttack, 17.0f + 9.0f * ctx.mAttack, MakeColor(78, 232, 255, static_cast<int>(130.0f + 85.0f * ctx.mAttack)));
				gb.Flush();
			}
			Sexy::GraphicsStateGuard guard(*g);
			g->SetDrawMode(Sexy::Graphics::DRAWMODE_ADDITIVE);
			TriBatch tb(g, white);
			EmitEllipseOutline(tb, mz.x, mz.y, 8.5f + 4.5f * ctx.mAttack, 8.5f + 4.5f * ctx.mAttack, 16, 0.8f, MakeColor(168, 248, 255, 195));
			EmitTwinkle(tb, mz.x, mz.y, 6.5f + 5.5f * ctx.mAttack, ctx.mTime * 5.2f, MakeColor(232, 254, 255, 235));
			tb.Flush();
			break;
		}
		case 15: // Front-pass tri-colored frostfire orbs + shimmering snow-flame motes!
		{
			LevelingVfx::DrawOrbitingMythicRelics(g, groundX, 34.0f + offY, 39.0f, 12.5f, 3, ultPrimary, ultSecondary, ctx.mTime, true);
			Sexy::GraphicsStateGuard guard(*g);
			g->SetDrawMode(Sexy::Graphics::DRAWMODE_ADDITIVE);
			TriBatch tb(g, white);
			for (int i = 0; i < 6; ++i)
			{
				const float fi = static_cast<float>(i);
				const float life = std::fmod(std::abs(ctx.mTime * (0.55f + 0.08f * static_cast<float>(i % 3)) + fi * 0.167f), 1.0f);
				const float mx = groundX + std::sin(fi * 2.1f + ctx.mTime * 1.4f) * 24.0f;
				const float my = 52.0f + offY - life * 48.0f;
				const float fade = std::sin(life * kPi);
				const Sexy::Color mc = (i % 2 == 0) ? MakeColor(122, 240, 255, static_cast<int>(220.0f * fade)) : MakeColor(255, 184, 76, static_cast<int>(220.0f * fade));
				EmitTwinkle(tb, mx, my, 3.8f * fade, ctx.mTime * 2.4f + fi, mc);
			}
			tb.Flush();
			break;
		}
		case 16: // Front half of tilted icy planetary comet ring + front glowing comet fragments!
			DrawTiltedCometRing(g, white, glow, bodyPose.mX, bodyPose.mY - 6.0f, 41.0f, 12.5f, -0.32f, ctx.mTime, true);
			break;
		case 17: // Front-pass orbiting sun flares + rising molten ember trail!
		{
			LevelingVfx::DrawOrbitingMythicRelics(g, groundX, 36.0f + offY, 39.0f, 12.0f, 3, ultSecondary, ultCore, ctx.mTime, true);
			const Vec2 mz = BoneLocal(headPose, 20.0f, -2.0f);
			Sexy::GraphicsStateGuard guard(*g);
			g->SetDrawMode(Sexy::Graphics::DRAWMODE_ADDITIVE);
			TriBatch tb(g, white);
			for (int i = 0; i < 8; ++i)
			{
				const float fi = static_cast<float>(i);
				const float life = std::fmod(std::abs(ctx.mTime * (0.72f + 0.09f * static_cast<float>(i % 3)) + fi * 0.125f), 1.0f);
				const float ex = mz.x + std::sin(fi * 1.9f + life * 4.5f) * 8.0f + life * 10.0f * headPose.mDirX;
				const float ey = mz.y - life * 34.0f;
				const float fade = std::sin(life * kPi);
				const Sexy::Color ec = LerpColor(MakeColor(255, 240, 128), MakeColor(255, 68, 42), life);
				EmitDisc(tb, ex, ey, (2.4f - 1.1f * life), (2.4f - 1.1f * life), 8, WithAlpha(ec, static_cast<int>(230.0f * fade)), WithAlpha(ec, 0));
			}
			tb.Flush();
			break;
		}
		case 18: // Front-pass shimmering hexagonal golden-cyan energy dome + front relics!
			DrawAegisEnergyDome(g, white, glow, bodyPose.mX, groundY + 1.0f, ctx.mIsTallNut ? 38.0f : 35.0f, ctx.mIsTallNut ? 84.0f : 62.0f, ctx.mTime, true);
			LevelingVfx::DrawOrbitingMythicRelics(g, bodyPose.mX, bodyPose.mY - (ctx.mIsTallNut ? 18.0f : 8.0f), 40.0f, 12.5f, 3, ultSecondary, ultCore, ctx.mTime, true);
			break;
		case 19: // Front-pass orbiting metallic spike shards + menacing crimson-gold energy pulse!
		{
			DrawOrbitingSpikeShards(g, white, glow, groundX, bodyPose.mY - 8.0f, 39.0f, 12.0f, ctx.mTime, true);
			const float wave = std::fmod(std::abs(ctx.mTime * 0.92f), 1.0f);
			const float fade = 1.0f - wave;
			Sexy::GraphicsStateGuard guard(*g);
			g->SetDrawMode(Sexy::Graphics::DRAWMODE_ADDITIVE);
			TriBatch tb(g, white);
			const Sexy::Color pCol = LerpColor(MakeColor(255, 68, 52), MakeColor(255, 196, 66), wave);
			EmitEllipseOutline(tb, groundX, groundY, 22.0f + 26.0f * wave, 7.0f + 10.0f * wave, 22, 1.4f * fade, WithAlpha(pCol, static_cast<int>(210.0f * fade)));
			tb.Flush();
			break;
		}
		case 20: // Front-pass 4 phantom soul-wisps with glowing eyes + rising dark-violet spore embers!
		{
			DrawPhantomSoulWisps(g, white, glow, groundX, bodyPose.mY - 8.0f, 38.0f, 12.0f, ctx.mTime, true);
			Sexy::GraphicsStateGuard guard(*g);
			g->SetDrawMode(Sexy::Graphics::DRAWMODE_ADDITIVE);
			TriBatch tb(g, white);
			for (int i = 0; i < 8; ++i)
			{
				const float fi = static_cast<float>(i);
				const float life = std::fmod(std::abs(ctx.mTime * (0.48f + 0.06f * static_cast<float>(i % 3)) + fi * 0.125f), 1.0f);
				const float spawnA = fi * 2.39996f + ctx.mTime * 0.28f;
				const float ex = groundX + std::cos(spawnA) * 28.0f + std::sin(life * kTwoPi + fi) * 4.0f;
				const float ey = groundY - 4.0f - life * 44.0f;
				const float fade = std::sin(life * kPi);
				const Sexy::Color sc = (i % 2 == 0) ? MakeColor(212, 86, 255) : MakeColor(255, 58, 146);
				EmitDisc(tb, ex, ey, 2.5f * fade + 0.6f, 2.5f * fade + 0.6f, 8, WithAlpha(MakeColor(255, 224, 248), static_cast<int>(215.0f * fade)), WithAlpha(sc, 0));
			}
			tb.Flush();
			break;
		}
		case 21: // Front-pass orbiting frost-diamond shards + glittering prismatic ice sparkles!
		{
			LevelingVfx::DrawOrbitingMythicRelics(g, bodyPose.mX, bodyPose.mY - 8.0f, 37.0f, 10.5f, 4, ultPrimary, ultCore, ctx.mTime, true);
			Sexy::GraphicsStateGuard guard(*g);
			g->SetDrawMode(Sexy::Graphics::DRAWMODE_ADDITIVE);
			TriBatch tb(g, white);
			for (int i = 0; i < 6; ++i)
			{
				const float fi = static_cast<float>(i);
				const float tw = Pulse01(ctx.mTime, 5.2f + fi * 0.7f, fi * 1.35f);
				if (tw < 0.45f)
					continue;
				const float amp = (tw - 0.45f) / 0.55f;
				const float sx = groundX + std::sin(fi * 2.4f) * 31.0f;
				const float sy = groundY - 12.0f - std::abs(std::cos(fi * 1.7f)) * 42.0f;
				EmitTwinkle(tb, sx, sy, 4.8f * amp, ctx.mTime * 2.0f + fi, MakeColor(232, 252, 255, static_cast<int>(235.0f * amp)));
			}
			tb.Flush();
			break;
		}
		default:
			break;
		}

		// Sculpted floating royal Mythic Crown crest locked cleanly above each Ultimate!
		{
			Sexy::GraphicsStateGuard guard(*g);
			Vec2 top{ headPose.mX, headPose.mY - 30.0f };
			if (theFusionId == 15)
			{
				const BonePose h1 = ResolveHeadPose(thePlant, 0, offX, offY);
				const BonePose h2 = ResolveHeadPose(thePlant, 1, offX, offY);
				const BonePose h3 = ResolveHeadPose(thePlant, 2, offX, offY);
				top = { (h1.mX + h2.mX + h3.mX) / 3.0f, std::min({ h1.mY, h2.mY, h3.mY }) - 22.0f };
			}
			else if (theFusionId == 16)
			{
				top = { bodyPose.mX, bodyPose.mY - 36.0f };
			}
			else if (theFusionId == 18)
			{
				top = { bodyPose.mX, groundY - (ctx.mIsTallNut ? 84.0f : 62.0f) - 2.0f };
			}
			else if (theFusionId == 21)
			{
				top = { groundX, groundY - 62.0f };
			}
			else if (theFusionId == 20)
			{
				const BonePose cap = ResolveFumeCapPose(thePlant, offX, offY);
				top = { cap.mX, cap.mY - 31.0f };
			}
			top.x = std::clamp(top.x, 12.0f + offX, 70.0f + offX);
			top.y = std::clamp(top.y, -26.0f + offY, 32.0f + offY);
			LevelingVfx::DrawHeroCrown(g, top.x, top.y, 0.72f, ctx.mTime, MakeColor(255, 224, 96), ultPrimary);
		}
	}
}

void DrawSpriteBehindAura(
	Sexy::Graphics* g,
	LevelingVfx::VfxManager* theVfx,
	int theFusionId,
	const AnimContext& ctx,
	const FusionPalette& pal,
	float groundX,
	float groundY,
	float orbitY,
	float orbitRx,
	float orbitRy,
	bool isApex,
	bool isUltimate)
{
	if (theVfx == nullptr)
		return;
	Sexy::Image* white = theVfx->EnsureWhiteImage();
	Sexy::Image* glow = theVfx->EnsureGlowImage();

	if (isApex && white != nullptr)
	{
		Sexy::Color apexPrimary, apexSecondary, apexCore;
		GetUltimateHaloColors(theFusionId, apexPrimary, apexSecondary, apexCore);
		DrawSovereignApexHaloBack(g, white, glow, groundX, groundY, apexPrimary, apexSecondary, ctx.mTime);
		LevelingVfx::DrawOrbitingMythicRelics(g, groundX, orbitY, orbitRx, orbitRy, 6, apexPrimary, apexSecondary, ctx.mTime, false);
	}
	else if (isUltimate)
	{
		Sexy::Color ultPrimary, ultSecondary, ultCore;
		GetUltimateHaloColors(theFusionId, ultPrimary, ultSecondary, ultCore);
		LevelingVfx::DrawAstralHaloBack(g, groundX, groundY, 42.0f, 14.0f, ultPrimary, ultSecondary, ctx.mTime);
		LevelingVfx::DrawOrbitingMythicRelics(g, groundX, orbitY, orbitRx, orbitRy, 3, ultPrimary, ultSecondary, ctx.mTime, false);
	}
	else if (glow != nullptr)
	{
		Sexy::GraphicsStateGuard guard(*g);
		g->SetDrawMode(Sexy::Graphics::DRAWMODE_ADDITIVE);
		TriBatch gb(g, glow);
		const float breath = 0.85f + 0.15f * Pulse01(ctx.mTime, 3.0f, groundX * 0.05f);
		gb.AddGlowSprite(groundX, groundY + 1.0f, 34.0f * breath, 11.5f * breath, WithAlpha(pal.mGlowColor, 72));
		gb.Flush();
	}
}

void DrawSpriteFrontAura(
	Sexy::Graphics* g,
	LevelingVfx::VfxManager* theVfx,
	int theFusionId,
	const AnimContext& ctx,
	const FusionPalette& pal,
	float groundX,
	float orbitY,
	float orbitRx,
	float orbitRy,
	float footY,
	float drawH,
	bool isApex,
	bool isUltimate)
{
	if (theVfx == nullptr)
		return;
	Sexy::Image* white = theVfx->EnsureWhiteImage();
	Sexy::Image* glow = theVfx->EnsureGlowImage();

	// Front orbiting satellites (Tier-2 Mythic / Tier-3 Sovereign) — keeps the painted face completely unobstructed!
	if (isApex)
	{
		Sexy::Color apexPrimary, apexSecondary, apexCore;
		GetUltimateHaloColors(theFusionId, apexPrimary, apexSecondary, apexCore);
		LevelingVfx::DrawOrbitingMythicRelics(g, groundX, orbitY, orbitRx, orbitRy, 6, apexPrimary, apexSecondary, ctx.mTime, true);

		// Subtle sovereign crown glint hovering delicately near the top edge (zero face overlap).
		if (white != nullptr || glow != nullptr)
		{
			const float crownX = groundX;
			const float crownY = footY - drawH * 0.94f + std::sin(ctx.mTime * 2.2f) * 1.8f;
			const float gleam = 0.65f + 0.35f * std::sin(ctx.mTime * 5.0f);
			Sexy::GraphicsStateGuard guard(*g);
			g->SetDrawMode(Sexy::Graphics::DRAWMODE_ADDITIVE);
			if (glow != nullptr)
			{
				TriBatch gb(g, glow);
				gb.AddGlowSprite(crownX, crownY, 13.0f * gleam, 10.0f * gleam, WithAlpha(apexPrimary, static_cast<int>(105.0f * gleam)));
				gb.Flush();
			}
			if (white != nullptr)
			{
				TriBatch tb(g, white);
				EmitTwinkle(tb, crownX, crownY, 6.2f * gleam, ctx.mTime * 1.8f, MakeColor(255, 252, 224, static_cast<int>(235.0f * gleam)));
				tb.Flush();
			}
		}
	}
	else if (isUltimate)
	{
		Sexy::Color ultPrimary, ultSecondary, ultCore;
		GetUltimateHaloColors(theFusionId, ultPrimary, ultSecondary, ultCore);
		LevelingVfx::DrawOrbitingMythicRelics(g, groundX, orbitY, orbitRx, orbitRy, 3, ultPrimary, ultSecondary, ctx.mTime, true);
	}

	// Subtle charge / muzzle energy sparks on attack/charge/ambient (Tier-2/Tier-3 ambient shimmer, Tier-1 active-only).
	const float activeEnergy = std::max(ctx.mCharge, ctx.mAttack);
	if (white != nullptr && (activeEnergy > 0.05f || isApex || isUltimate))
	{
		const Sexy::Color sparkBase = (isApex || isUltimate)
			? [&]() {
				Sexy::Color p, s, c;
				GetUltimateHaloColors(theFusionId, p, s, c);
				return p;
			}()
			: pal.mGlowColor;
		const int sparkCount = (activeEnergy > 0.05f) ? 4 : (isApex ? 3 : 2);
		Sexy::GraphicsStateGuard guard(*g);
		g->SetDrawMode(Sexy::Graphics::DRAWMODE_ADDITIVE);
		TriBatch tb(g, white);
		for (int i = 0; i < sparkCount; ++i)
		{
			const float fi = static_cast<float>(i);
			const float life = std::fmod(std::abs(ctx.mTime * (0.72f + 0.14f * fi) + fi * 0.27f), 1.0f);
			const float fade = std::sin(life * kPi);
			const float ang = fi * 2.15f + ctx.mTime * (isApex ? 1.35f : 1.0f);
			const float sx = groundX + std::cos(ang) * (orbitRx * (0.76f + 0.14f * activeEnergy));
			const float sy = (footY - drawH * 0.34f) - life * (drawH * 0.42f);
			const float amp = fade * (0.55f + 0.70f * activeEnergy);
			if (amp <= 0.12f)
				continue;
			const Sexy::Color col = WithAlpha(LerpColor(sparkBase, MakeColor(255, 254, 232), 0.45f), static_cast<int>(215.0f * std::min(1.0f, amp)));
			EmitTwinkle(tb, sx, sy, 3.8f * amp, ctx.mTime * 2.6f + fi, col);
		}
		tb.Flush();
	}
}

inline float SmoothStep01(float t) noexcept
{
	const float c = Clamp01(t);
	return c * c * (3.0f - 2.0f * c);
}

// ============================================================================
// v2.0 True Multi-Bone Articulated Skeletal Rig Renderer (FUSION_V2_* 40..44)
// Zero horizontal slicing / zero TriVertex strips! Every bone renders as an
// intact rigid affine-transformed sprite via SexyMatrix3 + DrawImageMatrix.
// Exact 71-frame pvzHE v3.15 GloomShroom Reanimator table for Butter Gloom.
// ============================================================================

constexpr float kDegToRad = 3.14159265358979323846f / 180.0f;

constexpr int kButterGloomTrackCount = 17;
constexpr int kButterGloomFrameCount = 71;
struct ButterGloomKeyframe { float mX, mY, mKx, mKy, mSx, mSy; int8_t mFrameVis, mImgIdx; };
inline constexpr ButterGloomKeyframe kButterGloomFrames[kButterGloomTrackCount][kButterGloomFrameCount] = {
	{ // [0] GloomShroom_base
		{0.0f,0.0f,0.0f,0.0f,1.000f,1.000f,-1,-1}, {0.0f,0.0f,0.0f,0.0f,1.000f,1.000f,-1,-1}, {0.0f,0.0f,0.0f,0.0f,1.000f,1.000f,-1,-1}, {0.0f,0.0f,0.0f,0.0f,1.000f,1.000f,-1,-1}, {0.0f,0.0f,0.0f,0.0f,1.000f,1.000f,-1,-1}, {12.5f,40.3f,0.0f,0.0f,0.800f,0.800f,0,0},
		{12.4f,40.5f,0.0f,0.0f,0.804f,0.793f,0,0}, {12.2f,40.9f,0.0f,0.0f,0.808f,0.787f,0,0}, {12.1f,41.1f,0.0f,0.0f,0.812f,0.780f,0,0}, {11.9f,41.5f,0.0f,0.0f,0.815f,0.773f,0,0}, {11.9f,41.6f,0.0f,0.0f,0.819f,0.767f,0,0}, {11.7f,42.0f,0.0f,0.0f,0.823f,0.760f,0,0},
		{11.6f,42.2f,0.0f,0.0f,0.827f,0.753f,0,0}, {11.4f,42.5f,0.0f,0.0f,0.831f,0.746f,0,0}, {11.2f,42.8f,0.0f,0.0f,0.835f,0.740f,0,0}, {11.3f,42.5f,0.0f,0.0f,0.831f,0.746f,0,0}, {11.5f,42.3f,0.0f,0.0f,0.827f,0.753f,0,0}, {11.6f,42.0f,0.0f,0.0f,0.823f,0.760f,0,0},
		{11.8f,41.6f,0.0f,0.0f,0.819f,0.767f,0,0}, {11.8f,41.4f,0.0f,0.0f,0.815f,0.773f,0,0}, {12.0f,41.1f,0.0f,0.0f,0.812f,0.780f,0,0}, {12.1f,40.9f,0.0f,0.0f,0.808f,0.787f,0,0}, {12.3f,40.5f,0.0f,0.0f,0.804f,0.793f,0,0}, {12.5f,40.3f,0.0f,0.0f,0.800f,0.800f,0,0},
		{12.5f,40.3f,0.0f,0.0f,0.800f,0.800f,0,0}, {12.4f,40.5f,0.0f,0.0f,0.804f,0.793f,0,0}, {12.2f,40.9f,0.0f,0.0f,0.808f,0.787f,0,0}, {12.1f,41.1f,0.0f,0.0f,0.812f,0.780f,0,0}, {11.9f,41.5f,0.0f,0.0f,0.815f,0.773f,0,0}, {11.9f,41.6f,0.0f,0.0f,0.819f,0.767f,0,0},
		{11.7f,42.0f,0.0f,0.0f,0.823f,0.760f,0,0}, {11.6f,42.2f,0.0f,0.0f,0.827f,0.753f,0,0}, {11.4f,42.5f,0.0f,0.0f,0.831f,0.746f,0,0}, {11.2f,42.8f,0.0f,0.0f,0.835f,0.740f,0,0}, {11.3f,42.5f,0.0f,0.0f,0.831f,0.746f,0,0}, {11.5f,42.3f,0.0f,0.0f,0.827f,0.753f,0,0},
		{11.6f,42.0f,0.0f,0.0f,0.823f,0.760f,0,0}, {11.8f,41.6f,0.0f,0.0f,0.819f,0.767f,0,0}, {11.8f,41.4f,0.0f,0.0f,0.815f,0.773f,0,0}, {12.0f,41.1f,0.0f,0.0f,0.812f,0.780f,0,0}, {12.1f,40.9f,0.0f,0.0f,0.808f,0.787f,0,0}, {12.3f,40.5f,0.0f,0.0f,0.804f,0.793f,0,0},
		{12.5f,40.3f,0.0f,0.0f,0.800f,0.800f,0,0}, {12.5f,40.3f,0.0f,0.0f,0.800f,0.800f,0,0}, {12.5f,40.3f,0.0f,0.0f,0.800f,0.800f,0,0}, {12.5f,40.3f,0.0f,0.0f,0.800f,0.800f,0,0}, {12.5f,40.3f,0.0f,0.0f,0.800f,0.800f,0,0}, {12.5f,40.3f,0.0f,0.0f,0.800f,0.800f,0,0},
		{12.5f,40.3f,0.0f,0.0f,0.800f,0.800f,0,0}, {12.5f,40.3f,0.0f,0.0f,0.800f,0.800f,0,0}, {12.5f,40.3f,0.0f,0.0f,0.800f,0.800f,0,0}, {12.5f,40.3f,0.0f,0.0f,0.800f,0.800f,0,0}, {12.5f,40.3f,0.0f,0.0f,0.800f,0.800f,0,0}, {12.5f,40.3f,0.0f,0.0f,0.800f,0.800f,0,0},
		{12.5f,40.3f,0.0f,0.0f,0.800f,0.800f,0,0}, {12.5f,40.3f,0.0f,0.0f,0.800f,0.800f,0,0}, {12.5f,40.3f,0.0f,0.0f,0.800f,0.800f,0,0}, {12.5f,40.3f,0.0f,0.0f,0.800f,0.800f,0,0}, {12.5f,40.3f,0.0f,0.0f,0.800f,0.800f,0,0}, {12.5f,40.3f,0.0f,0.0f,0.800f,0.800f,0,0},
		{12.5f,40.3f,0.0f,0.0f,0.800f,0.800f,0,0}, {12.5f,40.3f,0.0f,0.0f,0.800f,0.800f,0,0}, {12.5f,40.3f,0.0f,0.0f,0.800f,0.800f,0,0}, {12.5f,40.3f,0.0f,0.0f,0.800f,0.800f,0,0}, {12.5f,40.3f,0.0f,0.0f,0.800f,0.800f,0,0}, {12.5f,40.3f,0.0f,0.0f,0.800f,0.800f,0,0},
		{12.5f,40.3f,0.0f,0.0f,0.800f,0.800f,0,0}, {12.5f,40.3f,0.0f,0.0f,0.800f,0.800f,0,0}, {12.5f,40.3f,0.0f,0.0f,0.800f,0.800f,0,0}, {12.5f,40.3f,0.0f,0.0f,0.800f,0.800f,0,0}, {12.5f,40.3f,0.0f,0.0f,0.800f,0.800f,0,0}
	},
	{ // [1] GloomShroom_shooter4
		{0.0f,0.0f,0.0f,0.0f,1.000f,1.000f,-1,-1}, {0.0f,0.0f,0.0f,0.0f,1.000f,1.000f,-1,-1}, {0.0f,0.0f,0.0f,0.0f,1.000f,1.000f,-1,-1}, {0.0f,0.0f,0.0f,0.0f,1.000f,1.000f,-1,-1}, {0.0f,0.0f,0.0f,0.0f,1.000f,1.000f,-1,-1}, {7.5f,3.3f,0.0f,0.0f,0.800f,0.800f,0,8},
		{8.0f,1.9f,0.0f,0.0f,0.789f,0.813f,0,8}, {8.5f,0.7f,0.0f,0.0f,0.777f,0.825f,0,8}, {8.9f,-0.6f,0.0f,0.0f,0.766f,0.838f,0,8}, {8.7f,0.8f,0.0f,0.0f,0.772f,0.831f,0,8}, {8.5f,2.3f,0.0f,0.0f,0.777f,0.825f,0,8}, {8.3f,3.8f,0.0f,0.0f,0.783f,0.819f,0,8},
		{8.1f,5.3f,0.0f,0.0f,0.789f,0.813f,0,8}, {7.8f,6.8f,0.0f,0.0f,0.794f,0.806f,0,8}, {7.6f,8.3f,0.0f,0.0f,0.800f,0.800f,0,8}, {7.3f,8.3f,0.0f,0.0f,0.806f,0.796f,0,8}, {7.1f,8.3f,0.0f,0.0f,0.813f,0.792f,0,8}, {6.8f,8.3f,0.0f,0.0f,0.819f,0.788f,0,8},
		{6.8f,7.4f,0.0f,0.0f,0.816f,0.790f,0,8}, {7.0f,6.6f,0.0f,0.0f,0.813f,0.792f,0,8}, {7.1f,5.7f,0.0f,0.0f,0.810f,0.794f,0,8}, {7.3f,4.9f,0.0f,0.0f,0.806f,0.796f,0,8}, {7.3f,4.0f,0.0f,0.0f,0.803f,0.798f,0,8}, {7.5f,3.3f,0.0f,0.0f,0.800f,0.800f,0,8},
		{7.5f,3.3f,0.0f,0.0f,0.800f,0.800f,0,8}, {8.0f,1.9f,0.0f,0.0f,0.789f,0.813f,0,8}, {8.5f,0.7f,0.0f,0.0f,0.777f,0.825f,0,8}, {8.9f,-0.6f,0.0f,0.0f,0.766f,0.838f,0,8}, {8.7f,0.8f,0.0f,0.0f,0.772f,0.831f,0,8}, {8.5f,2.3f,0.0f,0.0f,0.777f,0.825f,0,8},
		{8.3f,3.8f,0.0f,0.0f,0.783f,0.819f,0,8}, {8.1f,5.3f,0.0f,0.0f,0.789f,0.813f,0,8}, {7.8f,6.8f,0.0f,0.0f,0.794f,0.806f,0,8}, {7.6f,8.3f,0.0f,0.0f,0.800f,0.800f,0,8}, {7.3f,8.3f,0.0f,0.0f,0.806f,0.796f,0,8}, {7.1f,8.3f,0.0f,0.0f,0.813f,0.792f,0,8},
		{6.8f,8.3f,0.0f,0.0f,0.819f,0.788f,0,8}, {6.8f,7.4f,0.0f,0.0f,0.816f,0.790f,0,8}, {7.0f,6.6f,0.0f,0.0f,0.813f,0.792f,0,8}, {7.1f,5.7f,0.0f,0.0f,0.810f,0.794f,0,8}, {7.3f,4.9f,0.0f,0.0f,0.806f,0.796f,0,8}, {7.3f,4.0f,0.0f,0.0f,0.803f,0.798f,0,8},
		{7.5f,3.3f,0.0f,0.0f,0.800f,0.800f,0,8}, {7.5f,3.3f,0.0f,0.0f,0.800f,0.800f,0,8}, {7.7f,3.5f,0.0f,0.0f,0.794f,0.793f,0,8}, {8.0f,3.7f,0.0f,0.0f,0.789f,0.787f,0,8}, {8.2f,4.0f,0.0f,0.0f,0.783f,0.780f,0,8}, {8.4f,4.3f,0.0f,0.0f,0.777f,0.773f,0,8},
		{8.6f,4.5f,0.0f,0.0f,0.772f,0.766f,0,8}, {8.9f,4.7f,0.0f,0.0f,0.766f,0.760f,0,8}, {6.3f,3.0f,0.0f,0.0f,0.824f,0.817f,0,8}, {3.8f,1.3f,0.0f,0.0f,0.881f,0.874f,0,8}, {1.4f,-0.2f,0.0f,0.0f,0.939f,0.931f,0,8}, {2.5f,0.5f,0.0f,0.0f,0.910f,0.903f,0,8},
		{3.8f,1.3f,0.0f,0.0f,0.881f,0.874f,0,8}, {2.5f,0.5f,0.0f,0.0f,0.910f,0.903f,0,8}, {1.4f,-0.2f,0.0f,0.0f,0.939f,0.931f,0,8}, {2.5f,0.5f,0.0f,0.0f,0.910f,0.903f,0,8}, {3.8f,1.3f,0.0f,0.0f,0.881f,0.874f,0,8}, {2.5f,0.5f,0.0f,0.0f,0.910f,0.903f,0,8},
		{1.4f,-0.2f,0.0f,0.0f,0.939f,0.931f,0,8}, {2.5f,0.5f,0.0f,0.0f,0.910f,0.903f,0,8}, {3.8f,1.3f,0.0f,0.0f,0.881f,0.874f,0,8}, {2.5f,0.5f,0.0f,0.0f,0.910f,0.903f,0,8}, {1.4f,-0.2f,0.0f,0.0f,0.939f,0.931f,0,8}, {2.5f,0.5f,0.0f,0.0f,0.910f,0.903f,0,8},
		{3.8f,1.3f,0.0f,0.0f,0.881f,0.874f,0,8}, {4.8f,1.8f,0.0f,0.0f,0.861f,0.856f,0,8}, {5.7f,2.2f,0.0f,0.0f,0.841f,0.837f,0,8}, {6.6f,2.8f,0.0f,0.0f,0.820f,0.819f,0,8}, {7.5f,3.3f,0.0f,0.0f,0.800f,0.800f,0,8}
	},
	{ // [2] GloomShroom_shooter42
		{0.0f,0.0f,0.0f,0.0f,1.000f,1.000f,-1,-1}, {0.0f,0.0f,0.0f,0.0f,1.000f,1.000f,-1,-1}, {0.0f,0.0f,0.0f,0.0f,1.000f,1.000f,-1,-1}, {0.0f,0.0f,0.0f,0.0f,1.000f,1.000f,-1,-1}, {0.0f,0.0f,0.0f,0.0f,1.000f,1.000f,-1,-1}, {75.3f,3.5f,180.0f,0.0f,0.800f,0.800f,0,8},
		{74.8f,2.1f,180.0f,0.0f,0.789f,0.813f,0,8}, {74.3f,0.9f,180.0f,0.0f,0.777f,0.825f,0,8}, {73.8f,-0.3f,180.0f,0.0f,0.766f,0.838f,0,8}, {74.1f,1.1f,180.0f,0.0f,0.772f,0.831f,0,8}, {74.3f,2.5f,180.0f,0.0f,0.777f,0.825f,0,8}, {74.6f,4.1f,180.0f,0.0f,0.783f,0.819f,0,8},
		{74.8f,5.5f,180.0f,0.0f,0.789f,0.813f,0,8}, {75.1f,7.0f,180.0f,0.0f,0.794f,0.806f,0,8}, {75.3f,8.5f,180.0f,0.0f,0.800f,0.800f,0,8}, {75.6f,8.5f,180.0f,0.0f,0.806f,0.796f,0,8}, {75.8f,8.6f,180.0f,0.0f,0.813f,0.792f,0,8}, {76.2f,8.6f,180.0f,0.0f,0.819f,0.788f,0,8},
		{76.0f,7.7f,180.0f,0.0f,0.816f,0.790f,0,8}, {75.8f,6.8f,180.0f,0.0f,0.813f,0.792f,0,8}, {75.7f,6.0f,180.0f,0.0f,0.810f,0.794f,0,8}, {75.6f,5.2f,180.0f,0.0f,0.806f,0.796f,0,8}, {75.3f,4.3f,180.0f,0.0f,0.803f,0.798f,0,8}, {75.3f,3.5f,180.0f,0.0f,0.800f,0.800f,0,8},
		{75.3f,3.5f,180.0f,0.0f,0.800f,0.800f,0,8}, {74.8f,2.1f,180.0f,0.0f,0.789f,0.813f,0,8}, {74.3f,0.9f,180.0f,0.0f,0.777f,0.825f,0,8}, {73.8f,-0.3f,180.0f,0.0f,0.766f,0.838f,0,8}, {74.1f,1.1f,180.0f,0.0f,0.772f,0.831f,0,8}, {74.3f,2.5f,180.0f,0.0f,0.777f,0.825f,0,8},
		{74.6f,4.1f,180.0f,0.0f,0.783f,0.819f,0,8}, {74.8f,5.5f,180.0f,0.0f,0.789f,0.813f,0,8}, {75.1f,7.0f,180.0f,0.0f,0.794f,0.806f,0,8}, {75.3f,8.5f,180.0f,0.0f,0.800f,0.800f,0,8}, {75.6f,8.5f,180.0f,0.0f,0.806f,0.796f,0,8}, {75.8f,8.6f,180.0f,0.0f,0.813f,0.792f,0,8},
		{76.2f,8.6f,180.0f,0.0f,0.819f,0.788f,0,8}, {76.0f,7.7f,180.0f,0.0f,0.816f,0.790f,0,8}, {75.8f,6.8f,180.0f,0.0f,0.813f,0.792f,0,8}, {75.7f,6.0f,180.0f,0.0f,0.810f,0.794f,0,8}, {75.6f,5.2f,180.0f,0.0f,0.806f,0.796f,0,8}, {75.3f,4.3f,180.0f,0.0f,0.803f,0.798f,0,8},
		{75.3f,3.5f,180.0f,0.0f,0.800f,0.800f,0,8}, {75.3f,3.5f,180.0f,0.0f,0.800f,0.800f,0,8}, {75.0f,3.7f,180.0f,0.0f,0.794f,0.793f,0,8}, {74.8f,4.0f,180.0f,0.0f,0.789f,0.787f,0,8}, {74.5f,4.3f,180.0f,0.0f,0.783f,0.780f,0,8}, {74.2f,4.5f,180.0f,0.0f,0.777f,0.773f,0,8},
		{74.0f,4.7f,180.0f,0.0f,0.772f,0.766f,0,8}, {73.8f,5.0f,180.0f,0.0f,0.766f,0.760f,0,8}, {76.1f,3.3f,180.0f,0.0f,0.824f,0.817f,0,8}, {78.5f,1.6f,180.0f,0.0f,0.881f,0.874f,0,8}, {80.8f,0.0f,180.0f,0.0f,0.939f,0.931f,0,8}, {79.7f,0.8f,180.0f,0.0f,0.910f,0.903f,0,8},
		{78.5f,1.6f,180.0f,0.0f,0.881f,0.874f,0,8}, {79.7f,0.7f,180.0f,0.0f,0.910f,0.903f,0,8}, {80.8f,0.0f,180.0f,0.0f,0.939f,0.931f,0,8}, {79.7f,0.8f,180.0f,0.0f,0.910f,0.903f,0,8}, {78.5f,1.6f,180.0f,0.0f,0.881f,0.874f,0,8}, {79.7f,0.7f,180.0f,0.0f,0.910f,0.903f,0,8},
		{80.8f,0.0f,180.0f,0.0f,0.939f,0.931f,0,8}, {79.7f,0.8f,180.0f,0.0f,0.910f,0.903f,0,8}, {78.5f,1.6f,180.0f,0.0f,0.881f,0.874f,0,8}, {79.7f,0.7f,180.0f,0.0f,0.910f,0.903f,0,8}, {80.8f,0.0f,180.0f,0.0f,0.939f,0.931f,0,8}, {79.7f,0.8f,180.0f,0.0f,0.910f,0.903f,0,8},
		{78.5f,1.6f,180.0f,0.0f,0.881f,0.874f,0,8}, {77.7f,2.1f,180.0f,0.0f,0.861f,0.856f,0,8}, {76.9f,2.5f,180.0f,0.0f,0.841f,0.837f,0,8}, {76.1f,3.0f,180.0f,0.0f,0.820f,0.819f,0,8}, {75.3f,3.5f,180.0f,0.0f,0.800f,0.800f,0,8}
	},
	{ // [3] GloomShroom_shooter5
		{0.0f,0.0f,0.0f,0.0f,1.000f,1.000f,-1,-1}, {0.0f,0.0f,0.0f,0.0f,1.000f,1.000f,-1,-1}, {0.0f,0.0f,0.0f,0.0f,1.000f,1.000f,-1,-1}, {0.0f,0.0f,0.0f,0.0f,1.000f,1.000f,-1,-1}, {0.0f,0.0f,0.0f,0.0f,1.000f,1.000f,-1,-1}, {28.3f,-1.5f,0.0f,0.0f,0.800f,0.800f,0,9},
		{28.4f,-2.8f,0.0f,0.0f,0.792f,0.810f,0,9}, {28.6f,-4.1f,0.0f,0.0f,0.785f,0.819f,0,9}, {28.7f,-5.5f,0.0f,0.0f,0.777f,0.829f,0,9}, {28.5f,-3.8f,0.0f,0.0f,0.786f,0.820f,0,9}, {28.3f,-2.3f,0.0f,0.0f,0.796f,0.810f,0,9}, {28.2f,-0.7f,0.0f,0.0f,0.805f,0.801f,0,9},
		{28.1f,0.8f,0.0f,0.0f,0.815f,0.792f,0,9}, {27.9f,2.4f,0.0f,0.0f,0.824f,0.783f,0,9}, {27.8f,3.9f,0.0f,0.0f,0.834f,0.774f,0,9}, {27.8f,3.9f,0.0f,0.0f,0.837f,0.773f,0,9}, {27.8f,3.9f,0.0f,0.0f,0.840f,0.772f,0,9}, {27.7f,3.8f,0.0f,0.0f,0.842f,0.771f,0,9},
		{27.8f,2.9f,0.0f,0.0f,0.835f,0.776f,0,9}, {27.8f,2.0f,0.0f,0.0f,0.828f,0.781f,0,9}, {28.0f,1.1f,0.0f,0.0f,0.821f,0.786f,0,9}, {28.1f,0.1f,0.0f,0.0f,0.814f,0.790f,0,9}, {28.1f,-0.6f,0.0f,0.0f,0.807f,0.795f,0,9}, {28.3f,-1.5f,0.0f,0.0f,0.800f,0.800f,0,9},
		{28.3f,-1.5f,0.0f,0.0f,0.800f,0.800f,0,9}, {28.4f,-2.8f,0.0f,0.0f,0.792f,0.810f,0,9}, {28.6f,-4.1f,0.0f,0.0f,0.785f,0.819f,0,9}, {28.7f,-5.5f,0.0f,0.0f,0.777f,0.829f,0,9}, {28.5f,-3.8f,0.0f,0.0f,0.786f,0.820f,0,9}, {28.3f,-2.3f,0.0f,0.0f,0.796f,0.810f,0,9},
		{28.2f,-0.7f,0.0f,0.0f,0.805f,0.801f,0,9}, {28.1f,0.8f,0.0f,0.0f,0.815f,0.792f,0,9}, {27.9f,2.4f,0.0f,0.0f,0.824f,0.783f,0,9}, {27.8f,3.9f,0.0f,0.0f,0.834f,0.774f,0,9}, {27.8f,3.9f,0.0f,0.0f,0.837f,0.773f,0,9}, {27.8f,3.9f,0.0f,0.0f,0.840f,0.772f,0,9},
		{27.7f,3.8f,0.0f,0.0f,0.842f,0.771f,0,9}, {27.8f,2.9f,0.0f,0.0f,0.835f,0.776f,0,9}, {27.8f,2.0f,0.0f,0.0f,0.828f,0.781f,0,9}, {28.0f,1.1f,0.0f,0.0f,0.821f,0.786f,0,9}, {28.1f,0.1f,0.0f,0.0f,0.814f,0.790f,0,9}, {28.1f,-0.6f,0.0f,0.0f,0.807f,0.795f,0,9},
		{28.3f,-1.5f,0.0f,0.0f,0.800f,0.800f,0,9}, {28.3f,-1.5f,0.0f,0.0f,0.800f,0.800f,0,9}, {28.4f,-1.2f,0.0f,0.0f,0.794f,0.793f,0,9}, {28.5f,-0.8f,0.0f,0.0f,0.789f,0.787f,0,9}, {28.6f,-0.6f,0.0f,0.0f,0.783f,0.780f,0,9}, {28.6f,-0.3f,0.0f,0.0f,0.777f,0.773f,0,9},
		{28.7f,-0.0f,0.0f,0.0f,0.772f,0.766f,0,9}, {28.8f,0.2f,0.0f,0.0f,0.766f,0.760f,0,9}, {28.4f,-2.9f,0.0f,0.0f,0.791f,0.785f,0,9}, {28.1f,-6.3f,0.0f,0.0f,0.816f,0.810f,0,9}, {27.7f,-9.5f,0.0f,0.0f,0.841f,0.835f,0,9}, {27.9f,-7.9f,0.0f,0.0f,0.829f,0.822f,0,9},
		{28.1f,-6.3f,0.0f,0.0f,0.816f,0.810f,0,9}, {27.9f,-7.8f,0.0f,0.0f,0.829f,0.822f,0,9}, {27.7f,-9.5f,0.0f,0.0f,0.841f,0.835f,0,9}, {27.9f,-7.9f,0.0f,0.0f,0.829f,0.822f,0,9}, {28.1f,-6.3f,0.0f,0.0f,0.816f,0.810f,0,9}, {27.9f,-7.8f,0.0f,0.0f,0.829f,0.822f,0,9},
		{27.7f,-9.5f,0.0f,0.0f,0.841f,0.835f,0,9}, {27.9f,-7.9f,0.0f,0.0f,0.829f,0.822f,0,9}, {28.1f,-6.3f,0.0f,0.0f,0.816f,0.810f,0,9}, {27.9f,-7.8f,0.0f,0.0f,0.829f,0.822f,0,9}, {27.7f,-9.5f,0.0f,0.0f,0.841f,0.835f,0,9}, {27.9f,-7.9f,0.0f,0.0f,0.829f,0.822f,0,9},
		{28.1f,-6.3f,0.0f,0.0f,0.816f,0.810f,0,9}, {28.2f,-5.0f,0.0f,0.0f,0.812f,0.807f,0,9}, {28.2f,-3.8f,0.0f,0.0f,0.808f,0.805f,0,9}, {28.3f,-2.6f,0.0f,0.0f,0.804f,0.802f,0,9}, {28.3f,-1.5f,0.0f,0.0f,0.800f,0.800f,0,9}
	},
	{ // [4] anim_face
		{0.0f,0.0f,0.0f,0.0f,1.000f,1.000f,-1,-1}, {0.0f,0.0f,0.0f,0.0f,1.000f,1.000f,-1,-1}, {0.0f,0.0f,0.0f,0.0f,1.000f,1.000f,-1,-1}, {0.0f,0.0f,0.0f,0.0f,1.000f,1.000f,-1,-1}, {0.0f,0.0f,0.0f,0.0f,1.000f,1.000f,-1,-1}, {7.2f,5.7f,0.0f,0.0f,0.800f,0.800f,0,1},
		{7.5f,4.8f,0.0f,0.0f,0.792f,0.810f,0,1}, {7.8f,3.8f,0.0f,0.0f,0.785f,0.819f,0,1}, {8.1f,2.9f,0.0f,0.0f,0.777f,0.829f,0,1}, {7.7f,4.0f,0.0f,0.0f,0.786f,0.820f,0,1}, {7.3f,5.1f,0.0f,0.0f,0.796f,0.810f,0,1}, {6.9f,6.3f,0.0f,0.0f,0.805f,0.801f,0,1},
		{6.6f,7.5f,0.0f,0.0f,0.815f,0.792f,0,1}, {6.2f,8.6f,0.0f,0.0f,0.824f,0.783f,0,1}, {5.8f,9.7f,0.0f,0.0f,0.834f,0.774f,0,1}, {5.7f,9.5f,0.0f,0.0f,0.837f,0.773f,0,1}, {5.5f,9.4f,0.0f,0.0f,0.840f,0.772f,0,1}, {5.4f,9.3f,0.0f,0.0f,0.842f,0.771f,0,1},
		{5.7f,8.7f,0.0f,0.0f,0.835f,0.776f,0,1}, {6.0f,8.0f,0.0f,0.0f,0.828f,0.781f,0,1}, {6.3f,7.5f,0.0f,0.0f,0.821f,0.786f,0,1}, {6.6f,6.8f,0.0f,0.0f,0.814f,0.790f,0,1}, {6.8f,6.2f,0.0f,0.0f,0.807f,0.795f,0,1}, {7.2f,5.7f,0.0f,0.0f,0.800f,0.800f,0,1},
		{7.2f,5.7f,0.0f,0.0f,0.800f,0.800f,0,1}, {7.5f,4.8f,0.0f,0.0f,0.792f,0.810f,0,1}, {7.8f,3.8f,0.0f,0.0f,0.785f,0.819f,0,1}, {8.1f,2.9f,0.0f,0.0f,0.777f,0.829f,0,1}, {7.7f,4.0f,0.0f,0.0f,0.786f,0.820f,0,1}, {7.3f,5.1f,0.0f,0.0f,0.796f,0.810f,0,1},
		{6.9f,6.3f,0.0f,0.0f,0.805f,0.801f,0,1}, {6.6f,7.5f,0.0f,0.0f,0.815f,0.792f,0,1}, {6.2f,8.6f,0.0f,0.0f,0.824f,0.783f,0,1}, {5.8f,9.7f,0.0f,0.0f,0.834f,0.774f,0,1}, {5.7f,9.5f,0.0f,0.0f,0.837f,0.773f,0,1}, {5.5f,9.4f,0.0f,0.0f,0.840f,0.772f,0,1},
		{5.4f,9.3f,0.0f,0.0f,0.842f,0.771f,0,1}, {5.7f,8.7f,0.0f,0.0f,0.835f,0.776f,0,1}, {6.0f,8.0f,0.0f,0.0f,0.828f,0.781f,0,1}, {6.3f,7.5f,0.0f,0.0f,0.821f,0.786f,0,1}, {6.6f,6.8f,0.0f,0.0f,0.814f,0.790f,0,1}, {6.8f,6.2f,0.0f,0.0f,0.807f,0.795f,0,1},
		{7.2f,5.7f,0.0f,0.0f,0.800f,0.800f,0,1}, {7.2f,5.7f,0.0f,0.0f,0.800f,0.800f,0,1}, {7.3f,5.9f,0.0f,0.0f,0.794f,0.793f,0,1}, {7.6f,6.2f,0.0f,0.0f,0.789f,0.787f,0,1}, {7.8f,6.3f,0.0f,0.0f,0.783f,0.780f,0,1}, {8.1f,6.6f,0.0f,0.0f,0.777f,0.773f,0,1},
		{8.3f,6.8f,0.0f,0.0f,0.772f,0.766f,0,1}, {8.6f,7.0f,0.0f,0.0f,0.766f,0.760f,0,1}, {7.5f,6.2f,0.0f,0.0f,0.791f,0.785f,0,1}, {6.4f,5.3f,0.0f,0.0f,0.816f,0.810f,0,1}, {5.4f,4.5f,0.0f,0.0f,0.841f,0.835f,0,1}, {5.9f,4.9f,0.0f,0.0f,0.829f,0.822f,0,1},
		{6.4f,5.3f,0.0f,0.0f,0.816f,0.810f,0,1}, {5.8f,4.8f,0.0f,0.0f,0.829f,0.822f,0,1}, {5.4f,4.5f,0.0f,0.0f,0.841f,0.835f,0,1}, {5.9f,4.9f,0.0f,0.0f,0.829f,0.822f,0,1}, {6.4f,5.3f,0.0f,0.0f,0.816f,0.810f,0,1}, {5.8f,4.8f,0.0f,0.0f,0.829f,0.822f,0,1},
		{5.4f,4.5f,0.0f,0.0f,0.841f,0.835f,0,1}, {5.9f,4.9f,0.0f,0.0f,0.829f,0.822f,0,1}, {6.4f,5.3f,0.0f,0.0f,0.816f,0.810f,0,1}, {5.8f,4.8f,0.0f,0.0f,0.829f,0.822f,0,1}, {5.4f,4.5f,0.0f,0.0f,0.841f,0.835f,0,1}, {5.9f,4.9f,0.0f,0.0f,0.829f,0.822f,0,1},
		{6.4f,5.3f,0.0f,0.0f,0.816f,0.810f,0,1}, {6.6f,5.3f,0.0f,0.0f,0.812f,0.807f,0,1}, {6.8f,5.5f,0.0f,0.0f,0.808f,0.805f,0,1}, {7.0f,5.6f,0.0f,0.0f,0.804f,0.802f,0,1}, {7.2f,5.7f,0.0f,0.0f,0.800f,0.800f,0,1}
	},
	{ // [5] GloomShroom_stem1
		{0.0f,0.0f,0.0f,0.0f,1.000f,1.000f,-1,-1}, {0.0f,0.0f,0.0f,0.0f,1.000f,1.000f,-1,-1}, {0.0f,0.0f,0.0f,0.0f,1.000f,1.000f,-1,-1}, {0.0f,0.0f,0.0f,0.0f,1.000f,1.000f,-1,-1}, {0.0f,0.0f,0.0f,0.0f,1.000f,1.000f,-1,-1}, {31.4f,49.4f,0.0f,0.0f,0.800f,0.800f,0,2},
		{31.5f,48.9f,0.0f,0.0f,0.792f,0.810f,0,2}, {31.6f,48.5f,0.0f,0.0f,0.785f,0.819f,0,2}, {31.8f,48.1f,0.0f,0.0f,0.777f,0.829f,0,2}, {31.7f,48.7f,0.0f,0.0f,0.786f,0.820f,0,2}, {31.6f,49.4f,0.0f,0.0f,0.796f,0.810f,0,2}, {31.5f,50.0f,0.0f,0.0f,0.805f,0.801f,0,2},
		{31.4f,50.6f,0.0f,0.0f,0.815f,0.792f,0,2}, {31.2f,51.3f,0.0f,0.0f,0.824f,0.783f,0,2}, {31.1f,52.0f,0.0f,0.0f,0.834f,0.774f,0,2}, {31.0f,51.8f,0.0f,0.0f,0.837f,0.773f,0,2}, {31.0f,51.5f,0.0f,0.0f,0.840f,0.772f,0,2}, {31.0f,51.4f,0.0f,0.0f,0.842f,0.771f,0,2},
		{31.1f,51.0f,0.0f,0.0f,0.835f,0.776f,0,2}, {31.2f,50.7f,0.0f,0.0f,0.828f,0.781f,0,2}, {31.3f,50.4f,0.0f,0.0f,0.821f,0.786f,0,2}, {31.4f,50.0f,0.0f,0.0f,0.814f,0.790f,0,2}, {31.4f,49.8f,0.0f,0.0f,0.807f,0.795f,0,2}, {31.4f,49.4f,0.0f,0.0f,0.800f,0.800f,0,2},
		{31.4f,49.4f,0.0f,0.0f,0.800f,0.800f,0,2}, {31.5f,48.9f,0.0f,0.0f,0.792f,0.810f,0,2}, {31.6f,48.5f,0.0f,0.0f,0.785f,0.819f,0,2}, {31.8f,48.1f,0.0f,0.0f,0.777f,0.829f,0,2}, {31.7f,48.7f,0.0f,0.0f,0.786f,0.820f,0,2}, {31.6f,49.4f,0.0f,0.0f,0.796f,0.810f,0,2},
		{31.5f,50.0f,0.0f,0.0f,0.805f,0.801f,0,2}, {31.4f,50.6f,0.0f,0.0f,0.815f,0.792f,0,2}, {31.2f,51.3f,0.0f,0.0f,0.824f,0.783f,0,2}, {31.1f,52.0f,0.0f,0.0f,0.834f,0.774f,0,2}, {31.0f,51.8f,0.0f,0.0f,0.837f,0.773f,0,2}, {31.0f,51.5f,0.0f,0.0f,0.840f,0.772f,0,2},
		{31.0f,51.4f,0.0f,0.0f,0.842f,0.771f,0,2}, {31.1f,51.0f,0.0f,0.0f,0.835f,0.776f,0,2}, {31.2f,50.7f,0.0f,0.0f,0.828f,0.781f,0,2}, {31.3f,50.4f,0.0f,0.0f,0.821f,0.786f,0,2}, {31.4f,50.0f,0.0f,0.0f,0.814f,0.790f,0,2}, {31.4f,49.8f,0.0f,0.0f,0.807f,0.795f,0,2},
		{31.4f,49.4f,0.0f,0.0f,0.800f,0.800f,0,2}, {31.4f,49.4f,0.0f,0.0f,0.800f,0.800f,0,2}, {31.5f,49.2f,0.0f,0.0f,0.794f,0.793f,0,2}, {31.6f,49.0f,0.0f,0.0f,0.789f,0.787f,0,2}, {31.6f,49.0f,0.0f,0.0f,0.783f,0.780f,0,2}, {31.7f,48.8f,0.0f,0.0f,0.777f,0.773f,0,2},
		{31.7f,48.6f,0.0f,0.0f,0.772f,0.766f,0,2}, {31.8f,48.5f,0.0f,0.0f,0.766f,0.760f,0,2}, {31.5f,49.0f,0.0f,0.0f,0.791f,0.785f,0,2}, {31.2f,49.5f,0.0f,0.0f,0.816f,0.810f,0,2}, {30.9f,50.0f,0.0f,0.0f,0.841f,0.835f,0,2}, {31.1f,49.9f,0.0f,0.0f,0.829f,0.822f,0,2},
		{31.2f,49.5f,0.0f,0.0f,0.816f,0.810f,0,2}, {31.1f,49.8f,0.0f,0.0f,0.829f,0.822f,0,2}, {30.9f,50.0f,0.0f,0.0f,0.841f,0.835f,0,2}, {31.1f,49.9f,0.0f,0.0f,0.829f,0.822f,0,2}, {31.2f,49.5f,0.0f,0.0f,0.816f,0.810f,0,2}, {31.1f,49.8f,0.0f,0.0f,0.829f,0.822f,0,2},
		{30.9f,50.0f,0.0f,0.0f,0.841f,0.835f,0,2}, {31.1f,49.9f,0.0f,0.0f,0.829f,0.822f,0,2}, {31.2f,49.5f,0.0f,0.0f,0.816f,0.810f,0,2}, {31.1f,49.8f,0.0f,0.0f,0.829f,0.822f,0,2}, {30.9f,50.0f,0.0f,0.0f,0.841f,0.835f,0,2}, {31.1f,49.9f,0.0f,0.0f,0.829f,0.822f,0,2},
		{31.2f,49.5f,0.0f,0.0f,0.816f,0.810f,0,2}, {31.2f,49.5f,0.0f,0.0f,0.812f,0.807f,0,2}, {31.3f,49.5f,0.0f,0.0f,0.808f,0.805f,0,2}, {31.3f,49.4f,0.0f,0.0f,0.804f,0.802f,0,2}, {31.4f,49.4f,0.0f,0.0f,0.800f,0.800f,0,2}
	},
	{ // [6] GloomShroom_shooter1
		{0.0f,0.0f,0.0f,0.0f,1.000f,1.000f,-1,-1}, {0.0f,0.0f,0.0f,0.0f,1.000f,1.000f,-1,-1}, {0.0f,0.0f,0.0f,0.0f,1.000f,1.000f,-1,-1}, {0.0f,0.0f,0.0f,0.0f,1.000f,1.000f,-1,-1}, {0.0f,0.0f,0.0f,0.0f,1.000f,1.000f,-1,-1}, {29.3f,51.1f,0.0f,0.0f,0.800f,0.800f,0,5},
		{29.4f,50.5f,0.0f,0.0f,0.792f,0.810f,0,5}, {29.5f,50.0f,0.0f,0.0f,0.785f,0.819f,0,5}, {29.6f,49.4f,0.0f,0.0f,0.777f,0.829f,0,5}, {29.5f,50.4f,0.0f,0.0f,0.786f,0.820f,0,5}, {29.3f,51.4f,0.0f,0.0f,0.796f,0.810f,0,5}, {29.2f,52.3f,0.0f,0.0f,0.805f,0.801f,0,5},
		{29.0f,53.3f,0.0f,0.0f,0.815f,0.792f,0,5}, {28.9f,54.2f,0.0f,0.0f,0.824f,0.783f,0,5}, {28.8f,55.2f,0.0f,0.0f,0.834f,0.774f,0,5}, {28.8f,55.1f,0.0f,0.0f,0.837f,0.773f,0,5}, {28.8f,55.0f,0.0f,0.0f,0.840f,0.772f,0,5}, {28.7f,54.9f,0.0f,0.0f,0.842f,0.771f,0,5},
		{28.9f,54.3f,0.0f,0.0f,0.835f,0.776f,0,5}, {28.9f,53.6f,0.0f,0.0f,0.828f,0.781f,0,5}, {29.0f,53.0f,0.0f,0.0f,0.821f,0.786f,0,5}, {29.1f,52.4f,0.0f,0.0f,0.814f,0.790f,0,5}, {29.1f,51.8f,0.0f,0.0f,0.807f,0.795f,0,5}, {29.3f,51.1f,0.0f,0.0f,0.800f,0.800f,0,5},
		{29.3f,51.1f,0.0f,0.0f,0.800f,0.800f,0,5}, {29.4f,50.5f,0.0f,0.0f,0.792f,0.810f,0,5}, {29.5f,50.0f,0.0f,0.0f,0.785f,0.819f,0,5}, {29.6f,49.4f,0.0f,0.0f,0.777f,0.829f,0,5}, {29.5f,50.4f,0.0f,0.0f,0.786f,0.820f,0,5}, {29.3f,51.4f,0.0f,0.0f,0.796f,0.810f,0,5},
		{29.2f,52.3f,0.0f,0.0f,0.805f,0.801f,0,5}, {29.0f,53.3f,0.0f,0.0f,0.815f,0.792f,0,5}, {28.9f,54.2f,0.0f,0.0f,0.824f,0.783f,0,5}, {28.8f,55.2f,0.0f,0.0f,0.834f,0.774f,0,5}, {28.8f,55.1f,0.0f,0.0f,0.837f,0.773f,0,5}, {28.8f,55.0f,0.0f,0.0f,0.840f,0.772f,0,5},
		{28.7f,54.9f,0.0f,0.0f,0.842f,0.771f,0,5}, {28.9f,54.3f,0.0f,0.0f,0.835f,0.776f,0,5}, {28.9f,53.6f,0.0f,0.0f,0.828f,0.781f,0,5}, {29.0f,53.0f,0.0f,0.0f,0.821f,0.786f,0,5}, {29.1f,52.4f,0.0f,0.0f,0.814f,0.790f,0,5}, {29.1f,51.8f,0.0f,0.0f,0.807f,0.795f,0,5},
		{29.3f,51.1f,0.0f,0.0f,0.800f,0.800f,0,5}, {29.3f,51.1f,0.0f,0.0f,0.800f,0.800f,0,5}, {29.3f,51.0f,0.0f,0.0f,0.794f,0.793f,0,5}, {29.4f,50.8f,0.0f,0.0f,0.789f,0.787f,0,5}, {29.5f,50.7f,0.0f,0.0f,0.783f,0.780f,0,5}, {29.6f,50.5f,0.0f,0.0f,0.777f,0.773f,0,5},
		{29.7f,50.4f,0.0f,0.0f,0.772f,0.766f,0,5}, {29.7f,50.2f,0.0f,0.0f,0.766f,0.760f,0,5}, {28.9f,52.0f,0.0f,0.0f,0.828f,0.821f,0,5}, {27.9f,53.8f,0.0f,0.0f,0.890f,0.883f,0,5}, {27.0f,55.5f,0.0f,0.0f,0.952f,0.944f,0,5}, {27.5f,54.6f,0.0f,0.0f,0.921f,0.913f,0,5},
		{27.9f,53.8f,0.0f,0.0f,0.890f,0.883f,0,5}, {27.5f,54.7f,0.0f,0.0f,0.921f,0.913f,0,5}, {27.0f,55.5f,0.0f,0.0f,0.952f,0.944f,0,5}, {27.5f,54.6f,0.0f,0.0f,0.921f,0.913f,0,5}, {27.9f,53.8f,0.0f,0.0f,0.890f,0.883f,0,5}, {27.5f,54.7f,0.0f,0.0f,0.921f,0.913f,0,5},
		{27.0f,55.5f,0.0f,0.0f,0.952f,0.944f,0,5}, {27.5f,54.6f,0.0f,0.0f,0.921f,0.913f,0,5}, {27.9f,53.8f,0.0f,0.0f,0.890f,0.883f,0,5}, {27.5f,54.7f,0.0f,0.0f,0.921f,0.913f,0,5}, {27.0f,55.5f,0.0f,0.0f,0.952f,0.944f,0,5}, {27.5f,54.6f,0.0f,0.0f,0.921f,0.913f,0,5},
		{27.9f,53.8f,0.0f,0.0f,0.890f,0.883f,0,5}, {28.2f,53.1f,0.0f,0.0f,0.868f,0.862f,0,5}, {28.6f,52.5f,0.0f,0.0f,0.845f,0.841f,0,5}, {28.9f,51.9f,0.0f,0.0f,0.822f,0.821f,0,5}, {29.3f,51.1f,0.0f,0.0f,0.800f,0.800f,0,5}
	},
	{ // [7] GloomShroom_stem2
		{0.0f,0.0f,0.0f,0.0f,1.000f,1.000f,-1,-1}, {0.0f,0.0f,0.0f,0.0f,1.000f,1.000f,-1,-1}, {0.0f,0.0f,0.0f,0.0f,1.000f,1.000f,-1,-1}, {0.0f,0.0f,0.0f,0.0f,1.000f,1.000f,-1,-1}, {0.0f,0.0f,0.0f,0.0f,1.000f,1.000f,-1,-1}, {9.2f,40.3f,0.0f,0.0f,0.800f,0.800f,0,3},
		{9.6f,39.8f,0.0f,0.0f,0.789f,0.813f,0,3}, {10.1f,39.1f,0.0f,0.0f,0.777f,0.825f,0,3}, {10.5f,38.6f,0.0f,0.0f,0.766f,0.838f,0,3}, {10.3f,39.3f,0.0f,0.0f,0.772f,0.831f,0,3}, {10.0f,40.0f,0.0f,0.0f,0.777f,0.825f,0,3}, {9.8f,40.8f,0.0f,0.0f,0.783f,0.819f,0,3},
		{9.6f,41.5f,0.0f,0.0f,0.789f,0.813f,0,3}, {9.4f,42.1f,0.0f,0.0f,0.794f,0.806f,0,3}, {9.2f,42.9f,0.0f,0.0f,0.800f,0.800f,0,3}, {8.9f,42.7f,0.0f,0.0f,0.806f,0.796f,0,3}, {8.7f,42.6f,0.0f,0.0f,0.813f,0.792f,0,3}, {8.4f,42.5f,0.0f,0.0f,0.819f,0.788f,0,3},
		{8.6f,42.1f,0.0f,0.0f,0.816f,0.790f,0,3}, {8.7f,41.8f,0.0f,0.0f,0.813f,0.792f,0,3}, {8.8f,41.4f,0.0f,0.0f,0.810f,0.794f,0,3}, {8.9f,41.0f,0.0f,0.0f,0.806f,0.796f,0,3}, {9.1f,40.6f,0.0f,0.0f,0.803f,0.798f,0,3}, {9.2f,40.3f,0.0f,0.0f,0.800f,0.800f,0,3},
		{9.2f,40.3f,0.0f,0.0f,0.800f,0.800f,0,3}, {9.6f,39.8f,0.0f,0.0f,0.789f,0.813f,0,3}, {10.1f,39.1f,0.0f,0.0f,0.777f,0.825f,0,3}, {10.5f,38.6f,0.0f,0.0f,0.766f,0.838f,0,3}, {10.3f,39.3f,0.0f,0.0f,0.772f,0.831f,0,3}, {10.0f,40.0f,0.0f,0.0f,0.777f,0.825f,0,3},
		{9.8f,40.8f,0.0f,0.0f,0.783f,0.819f,0,3}, {9.6f,41.5f,0.0f,0.0f,0.789f,0.813f,0,3}, {9.4f,42.1f,0.0f,0.0f,0.794f,0.806f,0,3}, {9.2f,42.9f,0.0f,0.0f,0.800f,0.800f,0,3}, {8.9f,42.7f,0.0f,0.0f,0.806f,0.796f,0,3}, {8.7f,42.6f,0.0f,0.0f,0.813f,0.792f,0,3},
		{8.4f,42.5f,0.0f,0.0f,0.819f,0.788f,0,3}, {8.6f,42.1f,0.0f,0.0f,0.816f,0.790f,0,3}, {8.7f,41.8f,0.0f,0.0f,0.813f,0.792f,0,3}, {8.8f,41.4f,0.0f,0.0f,0.810f,0.794f,0,3}, {8.9f,41.0f,0.0f,0.0f,0.806f,0.796f,0,3}, {9.1f,40.6f,0.0f,0.0f,0.803f,0.798f,0,3},
		{9.2f,40.3f,0.0f,0.0f,0.800f,0.800f,0,3}, {9.2f,40.3f,0.0f,0.0f,0.800f,0.800f,0,3}, {9.4f,40.2f,0.0f,0.0f,0.794f,0.793f,0,3}, {9.6f,40.1f,0.0f,0.0f,0.789f,0.787f,0,3}, {9.9f,40.1f,0.0f,0.0f,0.783f,0.780f,0,3}, {10.1f,40.0f,0.0f,0.0f,0.777f,0.773f,0,3},
		{10.3f,40.0f,0.0f,0.0f,0.772f,0.766f,0,3}, {10.5f,39.9f,0.0f,0.0f,0.766f,0.760f,0,3}, {9.5f,40.1f,0.0f,0.0f,0.791f,0.785f,0,3}, {8.6f,40.4f,0.0f,0.0f,0.816f,0.810f,0,3}, {7.6f,40.5f,0.0f,0.0f,0.841f,0.835f,0,3}, {8.1f,40.5f,0.0f,0.0f,0.829f,0.822f,0,3},
		{8.6f,40.4f,0.0f,0.0f,0.816f,0.810f,0,3}, {8.1f,40.5f,0.0f,0.0f,0.829f,0.822f,0,3}, {7.6f,40.5f,0.0f,0.0f,0.841f,0.835f,0,3}, {8.1f,40.5f,0.0f,0.0f,0.829f,0.822f,0,3}, {8.6f,40.4f,0.0f,0.0f,0.816f,0.810f,0,3}, {8.1f,40.5f,0.0f,0.0f,0.829f,0.822f,0,3},
		{7.6f,40.5f,0.0f,0.0f,0.841f,0.835f,0,3}, {8.1f,40.5f,0.0f,0.0f,0.829f,0.822f,0,3}, {8.6f,40.4f,0.0f,0.0f,0.816f,0.810f,0,3}, {8.1f,40.5f,0.0f,0.0f,0.829f,0.822f,0,3}, {7.6f,40.5f,0.0f,0.0f,0.841f,0.835f,0,3}, {8.1f,40.5f,0.0f,0.0f,0.829f,0.822f,0,3},
		{8.6f,40.4f,0.0f,0.0f,0.816f,0.810f,0,3}, {8.7f,40.4f,0.0f,0.0f,0.812f,0.807f,0,3}, {8.8f,40.4f,0.0f,0.0f,0.808f,0.805f,0,3}, {9.0f,40.4f,0.0f,0.0f,0.804f,0.802f,0,3}, {9.2f,40.3f,0.0f,0.0f,0.800f,0.800f,0,3}
	},
	{ // [8] GloomShroom_stem22
		{0.0f,0.0f,0.0f,0.0f,1.000f,1.000f,-1,-1}, {0.0f,0.0f,0.0f,0.0f,1.000f,1.000f,-1,-1}, {0.0f,0.0f,0.0f,0.0f,1.000f,1.000f,-1,-1}, {0.0f,0.0f,0.0f,0.0f,1.000f,1.000f,-1,-1}, {0.0f,0.0f,0.0f,0.0f,1.000f,1.000f,-1,-1}, {72.0f,41.5f,180.0f,0.0f,0.800f,0.800f,0,3},
		{71.6f,41.0f,180.0f,0.0f,0.789f,0.813f,0,3}, {71.1f,40.4f,180.0f,0.0f,0.777f,0.825f,0,3}, {70.7f,39.9f,180.0f,0.0f,0.766f,0.838f,0,3}, {70.8f,40.6f,180.0f,0.0f,0.772f,0.831f,0,3}, {71.1f,41.3f,180.0f,0.0f,0.777f,0.825f,0,3}, {71.3f,42.1f,180.0f,0.0f,0.783f,0.819f,0,3},
		{71.5f,42.7f,180.0f,0.0f,0.789f,0.813f,0,3}, {71.7f,43.4f,180.0f,0.0f,0.794f,0.806f,0,3}, {72.0f,44.1f,180.0f,0.0f,0.800f,0.800f,0,3}, {72.3f,44.0f,180.0f,0.0f,0.806f,0.796f,0,3}, {72.5f,43.9f,180.0f,0.0f,0.813f,0.792f,0,3}, {72.8f,43.7f,180.0f,0.0f,0.819f,0.788f,0,3},
		{72.6f,43.3f,180.0f,0.0f,0.816f,0.790f,0,3}, {72.5f,43.0f,180.0f,0.0f,0.813f,0.792f,0,3}, {72.3f,42.6f,180.0f,0.0f,0.810f,0.794f,0,3}, {72.3f,42.3f,180.0f,0.0f,0.806f,0.796f,0,3}, {72.1f,41.9f,180.0f,0.0f,0.803f,0.798f,0,3}, {72.0f,41.5f,180.0f,0.0f,0.800f,0.800f,0,3},
		{72.0f,41.5f,180.0f,0.0f,0.800f,0.800f,0,3}, {71.6f,41.0f,180.0f,0.0f,0.789f,0.813f,0,3}, {71.1f,40.4f,180.0f,0.0f,0.777f,0.825f,0,3}, {70.7f,39.9f,180.0f,0.0f,0.766f,0.838f,0,3}, {70.8f,40.6f,180.0f,0.0f,0.772f,0.831f,0,3}, {71.1f,41.3f,180.0f,0.0f,0.777f,0.825f,0,3},
		{71.3f,42.1f,180.0f,0.0f,0.783f,0.819f,0,3}, {71.5f,42.7f,180.0f,0.0f,0.789f,0.813f,0,3}, {71.7f,43.4f,180.0f,0.0f,0.794f,0.806f,0,3}, {72.0f,44.1f,180.0f,0.0f,0.800f,0.800f,0,3}, {72.3f,44.0f,180.0f,0.0f,0.806f,0.796f,0,3}, {72.5f,43.9f,180.0f,0.0f,0.813f,0.792f,0,3},
		{72.8f,43.7f,180.0f,0.0f,0.819f,0.788f,0,3}, {72.6f,43.3f,180.0f,0.0f,0.816f,0.790f,0,3}, {72.5f,43.0f,180.0f,0.0f,0.813f,0.792f,0,3}, {72.3f,42.6f,180.0f,0.0f,0.810f,0.794f,0,3}, {72.3f,42.3f,180.0f,0.0f,0.806f,0.796f,0,3}, {72.1f,41.9f,180.0f,0.0f,0.803f,0.798f,0,3},
		{72.0f,41.5f,180.0f,0.0f,0.800f,0.800f,0,3}, {72.0f,41.5f,180.0f,0.0f,0.800f,0.800f,0,3}, {71.8f,41.5f,180.0f,0.0f,0.794f,0.793f,0,3}, {71.6f,41.4f,180.0f,0.0f,0.789f,0.787f,0,3}, {71.3f,41.4f,180.0f,0.0f,0.783f,0.780f,0,3}, {71.1f,41.3f,180.0f,0.0f,0.777f,0.773f,0,3},
		{70.8f,41.1f,180.0f,0.0f,0.772f,0.766f,0,3}, {70.7f,41.1f,180.0f,0.0f,0.766f,0.760f,0,3}, {71.7f,41.4f,180.0f,0.0f,0.791f,0.785f,0,3}, {72.6f,41.6f,180.0f,0.0f,0.816f,0.810f,0,3}, {73.6f,41.9f,180.0f,0.0f,0.841f,0.835f,0,3}, {73.1f,41.8f,180.0f,0.0f,0.829f,0.822f,0,3},
		{72.6f,41.6f,180.0f,0.0f,0.816f,0.810f,0,3}, {73.1f,41.8f,180.0f,0.0f,0.829f,0.822f,0,3}, {73.6f,41.9f,180.0f,0.0f,0.841f,0.835f,0,3}, {73.1f,41.8f,180.0f,0.0f,0.829f,0.822f,0,3}, {72.6f,41.6f,180.0f,0.0f,0.816f,0.810f,0,3}, {73.1f,41.8f,180.0f,0.0f,0.829f,0.822f,0,3},
		{73.6f,41.9f,180.0f,0.0f,0.841f,0.835f,0,3}, {73.1f,41.8f,180.0f,0.0f,0.829f,0.822f,0,3}, {72.6f,41.6f,180.0f,0.0f,0.816f,0.810f,0,3}, {73.1f,41.8f,180.0f,0.0f,0.829f,0.822f,0,3}, {73.6f,41.9f,180.0f,0.0f,0.841f,0.835f,0,3}, {73.1f,41.8f,180.0f,0.0f,0.829f,0.822f,0,3},
		{72.6f,41.6f,180.0f,0.0f,0.816f,0.810f,0,3}, {72.4f,41.6f,180.0f,0.0f,0.812f,0.807f,0,3}, {72.3f,41.6f,180.0f,0.0f,0.808f,0.805f,0,3}, {72.1f,41.6f,180.0f,0.0f,0.804f,0.802f,0,3}, {72.0f,41.5f,180.0f,0.0f,0.800f,0.800f,0,3}
	},
	{ // [9] GloomShroom_shooter2
		{0.0f,0.0f,0.0f,0.0f,1.000f,1.000f,-1,-1}, {0.0f,0.0f,0.0f,0.0f,1.000f,1.000f,-1,-1}, {0.0f,0.0f,0.0f,0.0f,1.000f,1.000f,-1,-1}, {0.0f,0.0f,0.0f,0.0f,1.000f,1.000f,-1,-1}, {0.0f,0.0f,0.0f,0.0f,1.000f,1.000f,-1,-1}, {8.1f,41.4f,0.0f,0.0f,0.800f,0.800f,0,6},
		{8.2f,40.3f,0.0f,0.0f,0.797f,0.813f,0,6}, {8.3f,39.3f,0.0f,0.0f,0.793f,0.825f,0,6}, {8.5f,38.2f,0.0f,0.0f,0.790f,0.838f,0,6}, {8.3f,39.3f,0.0f,0.0f,0.791f,0.831f,0,6}, {8.3f,40.4f,0.0f,0.0f,0.793f,0.825f,0,6}, {8.3f,41.5f,0.0f,0.0f,0.795f,0.819f,0,6},
		{8.2f,42.6f,0.0f,0.0f,0.797f,0.813f,0,6}, {8.1f,43.8f,0.0f,0.0f,0.798f,0.806f,0,6}, {8.1f,44.9f,0.0f,0.0f,0.800f,0.800f,0,6}, {7.8f,44.9f,0.0f,0.0f,0.806f,0.796f,0,6}, {7.5f,44.9f,0.0f,0.0f,0.813f,0.792f,0,6}, {7.3f,44.9f,0.0f,0.0f,0.819f,0.788f,0,6},
		{7.4f,44.3f,0.0f,0.0f,0.816f,0.790f,0,6}, {7.5f,43.7f,0.0f,0.0f,0.813f,0.792f,0,6}, {7.7f,43.1f,0.0f,0.0f,0.810f,0.794f,0,6}, {7.8f,42.5f,0.0f,0.0f,0.806f,0.796f,0,6}, {7.9f,41.9f,0.0f,0.0f,0.803f,0.798f,0,6}, {8.1f,41.4f,0.0f,0.0f,0.800f,0.800f,0,6},
		{8.1f,41.4f,0.0f,0.0f,0.800f,0.800f,0,6}, {8.2f,40.3f,0.0f,0.0f,0.797f,0.813f,0,6}, {8.3f,39.3f,0.0f,0.0f,0.793f,0.825f,0,6}, {8.5f,38.2f,0.0f,0.0f,0.790f,0.838f,0,6}, {8.3f,39.3f,0.0f,0.0f,0.791f,0.831f,0,6}, {8.3f,40.4f,0.0f,0.0f,0.793f,0.825f,0,6},
		{8.3f,41.5f,0.0f,0.0f,0.795f,0.819f,0,6}, {8.2f,42.6f,0.0f,0.0f,0.797f,0.813f,0,6}, {8.1f,43.8f,0.0f,0.0f,0.798f,0.806f,0,6}, {8.1f,44.9f,0.0f,0.0f,0.800f,0.800f,0,6}, {7.8f,44.9f,0.0f,0.0f,0.806f,0.796f,0,6}, {7.5f,44.9f,0.0f,0.0f,0.813f,0.792f,0,6},
		{7.3f,44.9f,0.0f,0.0f,0.819f,0.788f,0,6}, {7.4f,44.3f,0.0f,0.0f,0.816f,0.790f,0,6}, {7.5f,43.7f,0.0f,0.0f,0.813f,0.792f,0,6}, {7.7f,43.1f,0.0f,0.0f,0.810f,0.794f,0,6}, {7.8f,42.5f,0.0f,0.0f,0.806f,0.796f,0,6}, {7.9f,41.9f,0.0f,0.0f,0.803f,0.798f,0,6},
		{8.1f,41.4f,0.0f,0.0f,0.800f,0.800f,0,6}, {8.1f,41.4f,0.0f,0.0f,0.800f,0.800f,0,6}, {8.3f,41.3f,0.0f,0.0f,0.794f,0.793f,0,6}, {8.5f,41.2f,0.0f,0.0f,0.789f,0.787f,0,6}, {8.7f,41.1f,0.0f,0.0f,0.783f,0.780f,0,6}, {9.0f,41.0f,0.0f,0.0f,0.777f,0.773f,0,6},
		{9.2f,41.0f,0.0f,0.0f,0.772f,0.766f,0,6}, {9.4f,40.9f,0.0f,0.0f,0.766f,0.760f,0,6}, {7.8f,41.3f,0.0f,0.0f,0.810f,0.841f,0,6}, {6.0f,41.6f,0.0f,0.0f,0.853f,0.922f,0,6}, {4.3f,41.9f,0.0f,0.0f,0.897f,1.004f,0,6}, {5.2f,41.8f,0.0f,0.0f,0.875f,0.963f,0,6},
		{6.0f,41.6f,0.0f,0.0f,0.853f,0.922f,0,6}, {5.2f,41.8f,0.0f,0.0f,0.875f,0.963f,0,6}, {4.3f,41.9f,0.0f,0.0f,0.897f,1.004f,0,6}, {5.2f,41.8f,0.0f,0.0f,0.875f,0.963f,0,6}, {6.0f,41.6f,0.0f,0.0f,0.853f,0.922f,0,6}, {5.2f,41.8f,0.0f,0.0f,0.875f,0.963f,0,6},
		{4.3f,41.9f,0.0f,0.0f,0.897f,1.004f,0,6}, {5.2f,41.8f,0.0f,0.0f,0.875f,0.963f,0,6}, {6.0f,41.6f,0.0f,0.0f,0.853f,0.922f,0,6}, {5.2f,41.8f,0.0f,0.0f,0.875f,0.963f,0,6}, {4.3f,41.9f,0.0f,0.0f,0.897f,1.004f,0,6}, {5.2f,41.8f,0.0f,0.0f,0.875f,0.963f,0,6},
		{6.0f,41.6f,0.0f,0.0f,0.853f,0.922f,0,6}, {6.5f,41.5f,0.0f,0.0f,0.840f,0.892f,0,6}, {7.1f,41.5f,0.0f,0.0f,0.827f,0.861f,0,6}, {7.6f,41.4f,0.0f,0.0f,0.813f,0.831f,0,6}, {8.1f,41.4f,0.0f,0.0f,0.800f,0.800f,0,6}
	},
	{ // [10] GloomShroom_shooter22
		{0.0f,0.0f,0.0f,0.0f,1.000f,1.000f,-1,-1}, {0.0f,0.0f,0.0f,0.0f,1.000f,1.000f,-1,-1}, {0.0f,0.0f,0.0f,0.0f,1.000f,1.000f,-1,-1}, {0.0f,0.0f,0.0f,0.0f,1.000f,1.000f,-1,-1}, {0.0f,0.0f,0.0f,0.0f,1.000f,1.000f,-1,-1}, {73.2f,42.6f,180.0f,0.0f,0.800f,0.800f,0,6},
		{73.0f,41.5f,180.0f,0.0f,0.797f,0.813f,0,6}, {72.8f,40.5f,180.0f,0.0f,0.793f,0.825f,0,6}, {72.7f,39.5f,180.0f,0.0f,0.790f,0.838f,0,6}, {72.8f,40.6f,180.0f,0.0f,0.791f,0.831f,0,6}, {72.8f,41.7f,180.0f,0.0f,0.793f,0.825f,0,6}, {72.9f,42.8f,180.0f,0.0f,0.795f,0.819f,0,6},
		{73.0f,43.9f,180.0f,0.0f,0.797f,0.813f,0,6}, {73.0f,45.0f,180.0f,0.0f,0.798f,0.806f,0,6}, {73.2f,46.1f,180.0f,0.0f,0.800f,0.800f,0,6}, {73.4f,46.0f,180.0f,0.0f,0.806f,0.796f,0,6}, {73.7f,46.0f,180.0f,0.0f,0.813f,0.792f,0,6}, {73.9f,46.0f,180.0f,0.0f,0.819f,0.788f,0,6},
		{73.8f,45.5f,180.0f,0.0f,0.816f,0.790f,0,6}, {73.7f,44.9f,180.0f,0.0f,0.813f,0.792f,0,6}, {73.5f,44.4f,180.0f,0.0f,0.810f,0.794f,0,6}, {73.4f,43.7f,180.0f,0.0f,0.806f,0.796f,0,6}, {73.3f,43.1f,180.0f,0.0f,0.803f,0.798f,0,6}, {73.2f,42.6f,180.0f,0.0f,0.800f,0.800f,0,6},
		{73.2f,42.6f,180.0f,0.0f,0.800f,0.800f,0,6}, {73.0f,41.5f,180.0f,0.0f,0.797f,0.813f,0,6}, {72.8f,40.5f,180.0f,0.0f,0.793f,0.825f,0,6}, {72.7f,39.5f,180.0f,0.0f,0.790f,0.838f,0,6}, {72.8f,40.6f,180.0f,0.0f,0.791f,0.831f,0,6}, {72.8f,41.7f,180.0f,0.0f,0.793f,0.825f,0,6},
		{72.9f,42.8f,180.0f,0.0f,0.795f,0.819f,0,6}, {73.0f,43.9f,180.0f,0.0f,0.797f,0.813f,0,6}, {73.0f,45.0f,180.0f,0.0f,0.798f,0.806f,0,6}, {73.2f,46.1f,180.0f,0.0f,0.800f,0.800f,0,6}, {73.4f,46.0f,180.0f,0.0f,0.806f,0.796f,0,6}, {73.7f,46.0f,180.0f,0.0f,0.813f,0.792f,0,6},
		{73.9f,46.0f,180.0f,0.0f,0.819f,0.788f,0,6}, {73.8f,45.5f,180.0f,0.0f,0.816f,0.790f,0,6}, {73.7f,44.9f,180.0f,0.0f,0.813f,0.792f,0,6}, {73.5f,44.4f,180.0f,0.0f,0.810f,0.794f,0,6}, {73.4f,43.7f,180.0f,0.0f,0.806f,0.796f,0,6}, {73.3f,43.1f,180.0f,0.0f,0.803f,0.798f,0,6},
		{73.2f,42.6f,180.0f,0.0f,0.800f,0.800f,0,6}, {73.2f,42.6f,180.0f,0.0f,0.800f,0.800f,0,6}, {72.9f,42.5f,180.0f,0.0f,0.794f,0.793f,0,6}, {72.7f,42.5f,180.0f,0.0f,0.789f,0.787f,0,6}, {72.5f,42.4f,180.0f,0.0f,0.783f,0.780f,0,6}, {72.2f,42.3f,180.0f,0.0f,0.777f,0.773f,0,6},
		{72.0f,42.1f,180.0f,0.0f,0.772f,0.766f,0,6}, {71.8f,42.1f,180.0f,0.0f,0.766f,0.760f,0,6}, {73.6f,42.6f,180.0f,0.0f,0.810f,0.841f,0,6}, {75.5f,43.0f,180.0f,0.0f,0.853f,0.922f,0,6}, {77.3f,43.5f,180.0f,0.0f,0.897f,1.004f,0,6}, {76.4f,43.3f,180.0f,0.0f,0.875f,0.963f,0,6},
		{75.5f,43.0f,180.0f,0.0f,0.853f,0.922f,0,6}, {76.4f,43.3f,180.0f,0.0f,0.875f,0.963f,0,6}, {77.3f,43.5f,180.0f,0.0f,0.897f,1.004f,0,6}, {76.4f,43.3f,180.0f,0.0f,0.875f,0.963f,0,6}, {75.5f,43.0f,180.0f,0.0f,0.853f,0.922f,0,6}, {76.4f,43.3f,180.0f,0.0f,0.875f,0.963f,0,6},
		{77.3f,43.5f,180.0f,0.0f,0.897f,1.004f,0,6}, {76.4f,43.3f,180.0f,0.0f,0.875f,0.963f,0,6}, {75.5f,43.0f,180.0f,0.0f,0.853f,0.922f,0,6}, {76.4f,43.3f,180.0f,0.0f,0.875f,0.963f,0,6}, {77.3f,43.5f,180.0f,0.0f,0.897f,1.004f,0,6}, {76.4f,43.3f,180.0f,0.0f,0.875f,0.963f,0,6},
		{75.5f,43.0f,180.0f,0.0f,0.853f,0.922f,0,6}, {74.8f,43.0f,180.0f,0.0f,0.840f,0.892f,0,6}, {74.3f,42.8f,180.0f,0.0f,0.827f,0.861f,0,6}, {73.7f,42.7f,180.0f,0.0f,0.813f,0.831f,0,6}, {73.2f,42.6f,180.0f,0.0f,0.800f,0.800f,0,6}
	},
	{ // [11] GloomShroom_stem3
		{0.0f,0.0f,0.0f,0.0f,1.000f,1.000f,-1,-1}, {0.0f,0.0f,0.0f,0.0f,1.000f,1.000f,-1,-1}, {0.0f,0.0f,0.0f,0.0f,1.000f,1.000f,-1,-1}, {0.0f,0.0f,0.0f,0.0f,1.000f,1.000f,-1,-1}, {0.0f,0.0f,0.0f,0.0f,1.000f,1.000f,-1,-1}, {2.3f,23.9f,0.0f,0.0f,0.800f,0.800f,0,4},
		{2.8f,23.1f,0.0f,0.0f,0.790f,0.813f,0,4}, {3.2f,22.2f,0.0f,0.0f,0.781f,0.825f,0,4}, {3.6f,21.4f,0.0f,0.0f,0.771f,0.838f,0,4}, {3.3f,22.4f,0.0f,0.0f,0.778f,0.831f,0,4}, {3.0f,23.5f,0.0f,0.0f,0.785f,0.825f,0,4}, {2.5f,24.6f,0.0f,0.0f,0.793f,0.819f,0,4},
		{2.3f,25.7f,0.0f,0.0f,0.800f,0.813f,0,4}, {2.0f,26.7f,0.0f,0.0f,0.807f,0.806f,0,4}, {1.6f,27.8f,0.0f,0.0f,0.815f,0.800f,0,4}, {1.4f,27.7f,0.0f,0.0f,0.819f,0.796f,0,4}, {1.1f,27.7f,0.0f,0.0f,0.824f,0.792f,0,4}, {0.9f,27.7f,0.0f,0.0f,0.829f,0.788f,0,4},
		{1.2f,27.1f,0.0f,0.0f,0.824f,0.790f,0,4}, {1.4f,26.4f,0.0f,0.0f,0.819f,0.792f,0,4}, {1.6f,25.8f,0.0f,0.0f,0.815f,0.794f,0,4}, {1.8f,25.1f,0.0f,0.0f,0.810f,0.796f,0,4}, {2.1f,24.5f,0.0f,0.0f,0.805f,0.798f,0,4}, {2.3f,23.9f,0.0f,0.0f,0.800f,0.800f,0,4},
		{2.3f,23.9f,0.0f,0.0f,0.800f,0.800f,0,4}, {2.8f,23.1f,0.0f,0.0f,0.790f,0.813f,0,4}, {3.2f,22.2f,0.0f,0.0f,0.781f,0.825f,0,4}, {3.6f,21.4f,0.0f,0.0f,0.771f,0.838f,0,4}, {3.3f,22.4f,0.0f,0.0f,0.778f,0.831f,0,4}, {3.0f,23.5f,0.0f,0.0f,0.785f,0.825f,0,4},
		{2.5f,24.6f,0.0f,0.0f,0.793f,0.819f,0,4}, {2.3f,25.7f,0.0f,0.0f,0.800f,0.813f,0,4}, {2.0f,26.7f,0.0f,0.0f,0.807f,0.806f,0,4}, {1.6f,27.8f,0.0f,0.0f,0.815f,0.800f,0,4}, {1.4f,27.7f,0.0f,0.0f,0.819f,0.796f,0,4}, {1.1f,27.7f,0.0f,0.0f,0.824f,0.792f,0,4},
		{0.9f,27.7f,0.0f,0.0f,0.829f,0.788f,0,4}, {1.2f,27.1f,0.0f,0.0f,0.824f,0.790f,0,4}, {1.4f,26.4f,0.0f,0.0f,0.819f,0.792f,0,4}, {1.6f,25.8f,0.0f,0.0f,0.815f,0.794f,0,4}, {1.8f,25.1f,0.0f,0.0f,0.810f,0.796f,0,4}, {2.1f,24.5f,0.0f,0.0f,0.805f,0.798f,0,4},
		{2.3f,23.9f,0.0f,0.0f,0.800f,0.800f,0,4}, {2.3f,23.9f,0.0f,0.0f,0.800f,0.800f,0,4}, {2.5f,24.0f,0.0f,0.0f,0.794f,0.793f,0,4}, {2.8f,24.1f,0.0f,0.0f,0.789f,0.787f,0,4}, {3.1f,24.1f,0.0f,0.0f,0.783f,0.780f,0,4}, {3.4f,24.2f,0.0f,0.0f,0.777f,0.773f,0,4},
		{3.6f,24.3f,0.0f,0.0f,0.772f,0.766f,0,4}, {3.9f,24.4f,0.0f,0.0f,0.766f,0.760f,0,4}, {2.7f,24.1f,0.0f,0.0f,0.791f,0.785f,0,4}, {1.5f,23.8f,0.0f,0.0f,0.816f,0.810f,0,4}, {0.3f,23.5f,0.0f,0.0f,0.841f,0.835f,0,4}, {0.9f,23.7f,0.0f,0.0f,0.829f,0.822f,0,4},
		{1.5f,23.8f,0.0f,0.0f,0.816f,0.810f,0,4}, {0.9f,23.7f,0.0f,0.0f,0.829f,0.822f,0,4}, {0.3f,23.5f,0.0f,0.0f,0.841f,0.835f,0,4}, {0.9f,23.7f,0.0f,0.0f,0.829f,0.822f,0,4}, {1.5f,23.8f,0.0f,0.0f,0.816f,0.810f,0,4}, {0.9f,23.7f,0.0f,0.0f,0.829f,0.822f,0,4},
		{0.3f,23.5f,0.0f,0.0f,0.841f,0.835f,0,4}, {0.9f,23.7f,0.0f,0.0f,0.829f,0.822f,0,4}, {1.5f,23.8f,0.0f,0.0f,0.816f,0.810f,0,4}, {0.9f,23.7f,0.0f,0.0f,0.829f,0.822f,0,4}, {0.3f,23.5f,0.0f,0.0f,0.841f,0.835f,0,4}, {0.9f,23.7f,0.0f,0.0f,0.829f,0.822f,0,4},
		{1.5f,23.8f,0.0f,0.0f,0.816f,0.810f,0,4}, {1.7f,23.9f,0.0f,0.0f,0.812f,0.807f,0,4}, {1.9f,23.9f,0.0f,0.0f,0.808f,0.805f,0,4}, {2.0f,23.9f,0.0f,0.0f,0.804f,0.802f,0,4}, {2.3f,23.9f,0.0f,0.0f,0.800f,0.800f,0,4}
	},
	{ // [12] GloomShroom_stem32
		{0.0f,0.0f,0.0f,0.0f,1.000f,1.000f,-1,-1}, {0.0f,0.0f,0.0f,0.0f,1.000f,1.000f,-1,-1}, {0.0f,0.0f,0.0f,0.0f,1.000f,1.000f,-1,-1}, {0.0f,0.0f,0.0f,0.0f,1.000f,1.000f,-1,-1}, {0.0f,0.0f,0.0f,0.0f,1.000f,1.000f,-1,-1}, {78.9f,25.2f,180.0f,0.0f,0.800f,0.800f,0,4},
		{78.4f,24.3f,180.0f,0.0f,0.790f,0.813f,0,4}, {78.0f,23.5f,180.0f,0.0f,0.781f,0.825f,0,4}, {77.5f,22.7f,180.0f,0.0f,0.771f,0.838f,0,4}, {77.8f,23.7f,180.0f,0.0f,0.778f,0.831f,0,4}, {78.2f,24.8f,180.0f,0.0f,0.785f,0.825f,0,4}, {78.5f,25.9f,180.0f,0.0f,0.793f,0.819f,0,4},
		{78.8f,26.9f,180.0f,0.0f,0.800f,0.813f,0,4}, {79.2f,28.0f,180.0f,0.0f,0.807f,0.806f,0,4}, {79.6f,29.1f,180.0f,0.0f,0.815f,0.800f,0,4}, {79.8f,29.0f,180.0f,0.0f,0.819f,0.796f,0,4}, {80.1f,29.0f,180.0f,0.0f,0.824f,0.792f,0,4}, {80.3f,28.9f,180.0f,0.0f,0.829f,0.788f,0,4},
		{80.1f,28.3f,180.0f,0.0f,0.824f,0.790f,0,4}, {79.8f,27.7f,180.0f,0.0f,0.819f,0.792f,0,4}, {79.6f,27.1f,180.0f,0.0f,0.815f,0.794f,0,4}, {79.3f,26.4f,180.0f,0.0f,0.810f,0.796f,0,4}, {79.2f,25.8f,180.0f,0.0f,0.805f,0.798f,0,4}, {78.9f,25.2f,180.0f,0.0f,0.800f,0.800f,0,4},
		{78.9f,25.2f,180.0f,0.0f,0.800f,0.800f,0,4}, {78.4f,24.3f,180.0f,0.0f,0.790f,0.813f,0,4}, {78.0f,23.5f,180.0f,0.0f,0.781f,0.825f,0,4}, {77.5f,22.7f,180.0f,0.0f,0.771f,0.838f,0,4}, {77.8f,23.7f,180.0f,0.0f,0.778f,0.831f,0,4}, {78.2f,24.8f,180.0f,0.0f,0.785f,0.825f,0,4},
		{78.5f,25.9f,180.0f,0.0f,0.793f,0.819f,0,4}, {78.8f,26.9f,180.0f,0.0f,0.800f,0.813f,0,4}, {79.2f,28.0f,180.0f,0.0f,0.807f,0.806f,0,4}, {79.6f,29.1f,180.0f,0.0f,0.815f,0.800f,0,4}, {79.8f,29.0f,180.0f,0.0f,0.819f,0.796f,0,4}, {80.1f,29.0f,180.0f,0.0f,0.824f,0.792f,0,4},
		{80.3f,28.9f,180.0f,0.0f,0.829f,0.788f,0,4}, {80.1f,28.3f,180.0f,0.0f,0.824f,0.790f,0,4}, {79.8f,27.7f,180.0f,0.0f,0.819f,0.792f,0,4}, {79.6f,27.1f,180.0f,0.0f,0.815f,0.794f,0,4}, {79.3f,26.4f,180.0f,0.0f,0.810f,0.796f,0,4}, {79.2f,25.8f,180.0f,0.0f,0.805f,0.798f,0,4},
		{78.9f,25.2f,180.0f,0.0f,0.800f,0.800f,0,4}, {78.9f,25.2f,180.0f,0.0f,0.800f,0.800f,0,4}, {78.6f,25.2f,180.0f,0.0f,0.794f,0.793f,0,4}, {78.3f,25.3f,180.0f,0.0f,0.789f,0.787f,0,4}, {78.1f,25.3f,180.0f,0.0f,0.783f,0.780f,0,4}, {77.8f,25.4f,180.0f,0.0f,0.777f,0.773f,0,4},
		{77.5f,25.5f,180.0f,0.0f,0.772f,0.766f,0,4}, {77.3f,25.5f,180.0f,0.0f,0.766f,0.760f,0,4}, {78.5f,25.3f,180.0f,0.0f,0.791f,0.785f,0,4}, {79.7f,25.1f,180.0f,0.0f,0.816f,0.810f,0,4}, {80.8f,24.8f,180.0f,0.0f,0.841f,0.835f,0,4}, {80.3f,24.9f,180.0f,0.0f,0.829f,0.822f,0,4},
		{79.7f,25.1f,180.0f,0.0f,0.816f,0.810f,0,4}, {80.3f,25.0f,180.0f,0.0f,0.829f,0.822f,0,4}, {80.8f,24.8f,180.0f,0.0f,0.841f,0.835f,0,4}, {80.3f,24.9f,180.0f,0.0f,0.829f,0.822f,0,4}, {79.7f,25.1f,180.0f,0.0f,0.816f,0.810f,0,4}, {80.3f,25.0f,180.0f,0.0f,0.829f,0.822f,0,4},
		{80.8f,24.8f,180.0f,0.0f,0.841f,0.835f,0,4}, {80.3f,24.9f,180.0f,0.0f,0.829f,0.822f,0,4}, {79.7f,25.1f,180.0f,0.0f,0.816f,0.810f,0,4}, {80.3f,25.0f,180.0f,0.0f,0.829f,0.822f,0,4}, {80.8f,24.8f,180.0f,0.0f,0.841f,0.835f,0,4}, {80.3f,24.9f,180.0f,0.0f,0.829f,0.822f,0,4},
		{79.7f,25.1f,180.0f,0.0f,0.816f,0.810f,0,4}, {79.4f,25.1f,180.0f,0.0f,0.812f,0.807f,0,4}, {79.2f,25.2f,180.0f,0.0f,0.808f,0.805f,0,4}, {79.0f,25.2f,180.0f,0.0f,0.804f,0.802f,0,4}, {78.9f,25.2f,180.0f,0.0f,0.800f,0.800f,0,4}
	},
	{ // [13] GloomShroom_shooter3
		{0.0f,0.0f,0.0f,0.0f,1.000f,1.000f,-1,-1}, {0.0f,0.0f,0.0f,0.0f,1.000f,1.000f,-1,-1}, {0.0f,0.0f,0.0f,0.0f,1.000f,1.000f,-1,-1}, {0.0f,0.0f,0.0f,0.0f,1.000f,1.000f,-1,-1}, {0.0f,0.0f,0.0f,0.0f,1.000f,1.000f,-1,-1}, {-0.5f,22.5f,0.0f,0.0f,0.800f,0.800f,0,7},
		{-0.0f,21.5f,0.0f,0.0f,0.790f,0.813f,0,7}, {0.3f,20.5f,0.0f,0.0f,0.781f,0.825f,0,7}, {0.9f,19.5f,0.0f,0.0f,0.771f,0.838f,0,7}, {0.5f,20.6f,0.0f,0.0f,0.778f,0.831f,0,7}, {0.2f,21.7f,0.0f,0.0f,0.785f,0.825f,0,7}, {-0.2f,22.8f,0.0f,0.0f,0.793f,0.819f,0,7},
		{-0.5f,23.8f,0.0f,0.0f,0.800f,0.813f,0,7}, {-0.8f,24.9f,0.0f,0.0f,0.807f,0.806f,0,7}, {-1.2f,26.0f,0.0f,0.0f,0.815f,0.800f,0,7}, {-1.5f,26.4f,0.0f,0.0f,0.819f,0.796f,0,7}, {-1.7f,26.8f,0.0f,0.0f,0.824f,0.792f,0,7}, {-1.9f,27.3f,0.0f,0.0f,0.829f,0.788f,0,7},
		{-1.7f,26.5f,0.0f,0.0f,0.824f,0.790f,0,7}, {-1.4f,25.7f,0.0f,0.0f,0.819f,0.792f,0,7}, {-1.2f,24.9f,0.0f,0.0f,0.815f,0.794f,0,7}, {-1.0f,24.1f,0.0f,0.0f,0.810f,0.796f,0,7}, {-0.7f,23.3f,0.0f,0.0f,0.805f,0.798f,0,7}, {-0.5f,22.5f,0.0f,0.0f,0.800f,0.800f,0,7},
		{-0.5f,22.5f,0.0f,0.0f,0.800f,0.800f,0,7}, {-0.0f,21.5f,0.0f,0.0f,0.790f,0.813f,0,7}, {0.3f,20.5f,0.0f,0.0f,0.781f,0.825f,0,7}, {0.9f,19.5f,0.0f,0.0f,0.771f,0.838f,0,7}, {0.5f,20.6f,0.0f,0.0f,0.778f,0.831f,0,7}, {0.2f,21.7f,0.0f,0.0f,0.785f,0.825f,0,7},
		{-0.2f,22.8f,0.0f,0.0f,0.793f,0.819f,0,7}, {-0.5f,23.8f,0.0f,0.0f,0.800f,0.813f,0,7}, {-0.8f,24.9f,0.0f,0.0f,0.807f,0.806f,0,7}, {-1.2f,26.0f,0.0f,0.0f,0.815f,0.800f,0,7}, {-1.5f,26.4f,0.0f,0.0f,0.819f,0.796f,0,7}, {-1.7f,26.8f,0.0f,0.0f,0.824f,0.792f,0,7},
		{-1.9f,27.3f,0.0f,0.0f,0.829f,0.788f,0,7}, {-1.7f,26.5f,0.0f,0.0f,0.824f,0.790f,0,7}, {-1.4f,25.7f,0.0f,0.0f,0.819f,0.792f,0,7}, {-1.2f,24.9f,0.0f,0.0f,0.815f,0.794f,0,7}, {-1.0f,24.1f,0.0f,0.0f,0.810f,0.796f,0,7}, {-0.7f,23.3f,0.0f,0.0f,0.805f,0.798f,0,7},
		{-0.5f,22.5f,0.0f,0.0f,0.800f,0.800f,0,7}, {-0.5f,22.5f,0.0f,0.0f,0.800f,0.800f,0,7}, {-0.2f,22.5f,0.0f,0.0f,0.794f,0.793f,0,7}, {0.0f,22.6f,0.0f,0.0f,0.789f,0.787f,0,7}, {0.3f,22.7f,0.0f,0.0f,0.783f,0.780f,0,7}, {0.6f,22.8f,0.0f,0.0f,0.777f,0.773f,0,7},
		{0.9f,22.9f,0.0f,0.0f,0.772f,0.766f,0,7}, {1.2f,23.0f,0.0f,0.0f,0.766f,0.760f,0,7}, {-2.1f,21.8f,0.0f,0.0f,0.831f,0.853f,0,7}, {-5.5f,20.5f,0.0f,0.0f,0.897f,0.947f,0,7}, {-8.8f,19.1f,0.0f,0.0f,0.962f,1.040f,0,7}, {-7.2f,19.8f,0.0f,0.0f,0.929f,0.994f,0,7},
		{-5.5f,20.5f,0.0f,0.0f,0.897f,0.947f,0,7}, {-7.1f,19.8f,0.0f,0.0f,0.929f,0.994f,0,7}, {-8.8f,19.1f,0.0f,0.0f,0.962f,1.040f,0,7}, {-7.2f,19.8f,0.0f,0.0f,0.929f,0.994f,0,7}, {-5.5f,20.5f,0.0f,0.0f,0.897f,0.947f,0,7}, {-7.1f,19.8f,0.0f,0.0f,0.929f,0.994f,0,7},
		{-8.8f,19.1f,0.0f,0.0f,0.962f,1.040f,0,7}, {-7.2f,19.8f,0.0f,0.0f,0.929f,0.994f,0,7}, {-5.5f,20.5f,0.0f,0.0f,0.897f,0.947f,0,7}, {-7.1f,19.8f,0.0f,0.0f,0.929f,0.994f,0,7}, {-8.8f,19.1f,0.0f,0.0f,0.962f,1.040f,0,7}, {-7.2f,19.8f,0.0f,0.0f,0.929f,0.994f,0,7},
		{-5.5f,20.5f,0.0f,0.0f,0.897f,0.947f,0,7}, {-4.2f,21.0f,0.0f,0.0f,0.872f,0.910f,0,7}, {-2.9f,21.5f,0.0f,0.0f,0.848f,0.873f,0,7}, {-1.7f,22.0f,0.0f,0.0f,0.824f,0.837f,0,7}, {-0.5f,22.5f,0.0f,0.0f,0.800f,0.800f,0,7}
	},
	{ // [14] GloomShroom_shooter32
		{0.0f,0.0f,0.0f,0.0f,1.000f,1.000f,-1,-1}, {0.0f,0.0f,0.0f,0.0f,1.000f,1.000f,-1,-1}, {0.0f,0.0f,0.0f,0.0f,1.000f,1.000f,-1,-1}, {0.0f,0.0f,0.0f,0.0f,1.000f,1.000f,-1,-1}, {0.0f,0.0f,0.0f,0.0f,1.000f,1.000f,-1,-1}, {81.8f,23.7f,180.0f,0.0f,0.800f,0.800f,0,7},
		{81.3f,22.7f,180.0f,0.0f,0.790f,0.813f,0,7}, {80.8f,21.7f,180.0f,0.0f,0.781f,0.825f,0,7}, {80.3f,20.8f,180.0f,0.0f,0.771f,0.838f,0,7}, {80.7f,21.9f,180.0f,0.0f,0.778f,0.831f,0,7}, {81.0f,22.9f,180.0f,0.0f,0.785f,0.825f,0,7}, {81.3f,24.1f,180.0f,0.0f,0.793f,0.819f,0,7},
		{81.7f,25.0f,180.0f,0.0f,0.800f,0.813f,0,7}, {82.2f,26.1f,180.0f,0.0f,0.807f,0.806f,0,7}, {82.5f,27.2f,180.0f,0.0f,0.815f,0.800f,0,7}, {82.8f,27.6f,180.0f,0.0f,0.819f,0.796f,0,7}, {83.0f,28.0f,180.0f,0.0f,0.824f,0.792f,0,7}, {83.3f,28.5f,180.0f,0.0f,0.829f,0.788f,0,7},
		{83.1f,27.7f,180.0f,0.0f,0.824f,0.790f,0,7}, {82.8f,26.9f,180.0f,0.0f,0.819f,0.792f,0,7}, {82.5f,26.1f,180.0f,0.0f,0.815f,0.794f,0,7}, {82.3f,25.3f,180.0f,0.0f,0.810f,0.796f,0,7}, {82.1f,24.5f,180.0f,0.0f,0.805f,0.798f,0,7}, {81.8f,23.7f,180.0f,0.0f,0.800f,0.800f,0,7},
		{81.8f,23.7f,180.0f,0.0f,0.800f,0.800f,0,7}, {81.3f,22.7f,180.0f,0.0f,0.790f,0.813f,0,7}, {80.8f,21.7f,180.0f,0.0f,0.781f,0.825f,0,7}, {80.3f,20.8f,180.0f,0.0f,0.771f,0.838f,0,7}, {80.7f,21.9f,180.0f,0.0f,0.778f,0.831f,0,7}, {81.0f,22.9f,180.0f,0.0f,0.785f,0.825f,0,7},
		{81.3f,24.1f,180.0f,0.0f,0.793f,0.819f,0,7}, {81.7f,25.0f,180.0f,0.0f,0.800f,0.813f,0,7}, {82.2f,26.1f,180.0f,0.0f,0.807f,0.806f,0,7}, {82.5f,27.2f,180.0f,0.0f,0.815f,0.800f,0,7}, {82.8f,27.6f,180.0f,0.0f,0.819f,0.796f,0,7}, {83.0f,28.0f,180.0f,0.0f,0.824f,0.792f,0,7},
		{83.3f,28.5f,180.0f,0.0f,0.829f,0.788f,0,7}, {83.1f,27.7f,180.0f,0.0f,0.824f,0.790f,0,7}, {82.8f,26.9f,180.0f,0.0f,0.819f,0.792f,0,7}, {82.5f,26.1f,180.0f,0.0f,0.815f,0.794f,0,7}, {82.3f,25.3f,180.0f,0.0f,0.810f,0.796f,0,7}, {82.1f,24.5f,180.0f,0.0f,0.805f,0.798f,0,7},
		{81.8f,23.7f,180.0f,0.0f,0.800f,0.800f,0,7}, {81.8f,23.7f,180.0f,0.0f,0.800f,0.800f,0,7}, {81.5f,23.8f,180.0f,0.0f,0.794f,0.793f,0,7}, {81.2f,23.9f,180.0f,0.0f,0.789f,0.787f,0,7}, {80.9f,23.9f,180.0f,0.0f,0.783f,0.780f,0,7}, {80.6f,24.0f,180.0f,0.0f,0.777f,0.773f,0,7},
		{80.3f,24.1f,180.0f,0.0f,0.772f,0.766f,0,7}, {80.0f,24.1f,180.0f,0.0f,0.766f,0.760f,0,7}, {83.4f,23.1f,180.0f,0.0f,0.831f,0.853f,0,7}, {86.8f,22.0f,180.0f,0.0f,0.897f,0.947f,0,7}, {90.1f,20.8f,180.0f,0.0f,0.962f,1.040f,0,7}, {88.5f,21.4f,180.0f,0.0f,0.929f,0.994f,0,7},
		{86.8f,22.0f,180.0f,0.0f,0.897f,0.947f,0,7}, {88.5f,21.4f,180.0f,0.0f,0.929f,0.994f,0,7}, {90.1f,20.8f,180.0f,0.0f,0.962f,1.040f,0,7}, {88.5f,21.4f,180.0f,0.0f,0.929f,0.994f,0,7}, {86.8f,22.0f,180.0f,0.0f,0.897f,0.947f,0,7}, {88.5f,21.4f,180.0f,0.0f,0.929f,0.994f,0,7},
		{90.1f,20.8f,180.0f,0.0f,0.962f,1.040f,0,7}, {88.5f,21.4f,180.0f,0.0f,0.929f,0.994f,0,7}, {86.8f,22.0f,180.0f,0.0f,0.897f,0.947f,0,7}, {88.5f,21.4f,180.0f,0.0f,0.929f,0.994f,0,7}, {90.1f,20.8f,180.0f,0.0f,0.962f,1.040f,0,7}, {88.5f,21.4f,180.0f,0.0f,0.929f,0.994f,0,7},
		{86.8f,22.0f,180.0f,0.0f,0.897f,0.947f,0,7}, {85.6f,22.5f,180.0f,0.0f,0.872f,0.910f,0,7}, {84.3f,22.9f,180.0f,0.0f,0.848f,0.873f,0,7}, {83.1f,23.3f,180.0f,0.0f,0.824f,0.837f,0,7}, {81.8f,23.7f,180.0f,0.0f,0.800f,0.800f,0,7}
	},
	{ // [15] GloomShroom_face
		{0.0f,0.0f,0.0f,0.0f,1.000f,1.000f,-1,-1}, {0.0f,0.0f,0.0f,0.0f,1.000f,1.000f,-1,-1}, {0.0f,0.0f,0.0f,0.0f,1.000f,1.000f,-1,-1}, {0.0f,0.0f,0.0f,0.0f,1.000f,1.000f,-1,-1}, {0.0f,0.0f,0.0f,0.0f,1.000f,1.000f,-1,-1}, {0.0f,0.0f,0.0f,0.0f,1.000f,1.000f,-1,-1},
		{0.0f,0.0f,0.0f,0.0f,1.000f,1.000f,-1,-1}, {0.0f,0.0f,0.0f,0.0f,1.000f,1.000f,-1,-1}, {0.0f,0.0f,0.0f,0.0f,1.000f,1.000f,-1,-1}, {0.0f,0.0f,0.0f,0.0f,1.000f,1.000f,-1,-1}, {0.0f,0.0f,0.0f,0.0f,1.000f,1.000f,-1,-1}, {0.0f,0.0f,0.0f,0.0f,1.000f,1.000f,-1,-1},
		{0.0f,0.0f,0.0f,0.0f,1.000f,1.000f,-1,-1}, {0.0f,0.0f,0.0f,0.0f,1.000f,1.000f,-1,-1}, {0.0f,0.0f,0.0f,0.0f,1.000f,1.000f,-1,-1}, {0.0f,0.0f,0.0f,0.0f,1.000f,1.000f,-1,-1}, {0.0f,0.0f,0.0f,0.0f,1.000f,1.000f,-1,-1}, {0.0f,0.0f,0.0f,0.0f,1.000f,1.000f,-1,-1},
		{0.0f,0.0f,0.0f,0.0f,1.000f,1.000f,-1,-1}, {0.0f,0.0f,0.0f,0.0f,1.000f,1.000f,-1,-1}, {0.0f,0.0f,0.0f,0.0f,1.000f,1.000f,-1,-1}, {0.0f,0.0f,0.0f,0.0f,1.000f,1.000f,-1,-1}, {0.0f,0.0f,0.0f,0.0f,1.000f,1.000f,-1,-1}, {0.0f,0.0f,0.0f,0.0f,1.000f,1.000f,-1,-1},
		{0.0f,0.0f,0.0f,0.0f,1.000f,1.000f,-1,-1}, {0.0f,0.0f,0.0f,0.0f,1.000f,1.000f,-1,-1}, {0.0f,0.0f,0.0f,0.0f,1.000f,1.000f,-1,-1}, {0.0f,0.0f,0.0f,0.0f,1.000f,1.000f,-1,-1}, {0.0f,0.0f,0.0f,0.0f,1.000f,1.000f,-1,-1}, {0.0f,0.0f,0.0f,0.0f,1.000f,1.000f,-1,-1},
		{0.0f,0.0f,0.0f,0.0f,1.000f,1.000f,-1,-1}, {0.0f,0.0f,0.0f,0.0f,1.000f,1.000f,-1,-1}, {0.0f,0.0f,0.0f,0.0f,1.000f,1.000f,-1,-1}, {0.0f,0.0f,0.0f,0.0f,1.000f,1.000f,-1,-1}, {0.0f,0.0f,0.0f,0.0f,1.000f,1.000f,-1,-1}, {0.0f,0.0f,0.0f,0.0f,1.000f,1.000f,-1,-1},
		{0.0f,0.0f,0.0f,0.0f,1.000f,1.000f,-1,-1}, {0.0f,0.0f,0.0f,0.0f,1.000f,1.000f,-1,-1}, {0.0f,0.0f,0.0f,0.0f,1.000f,1.000f,-1,-1}, {0.0f,0.0f,0.0f,0.0f,1.000f,1.000f,-1,-1}, {0.0f,0.0f,0.0f,0.0f,1.000f,1.000f,-1,-1}, {0.0f,0.0f,0.0f,0.0f,1.000f,1.000f,-1,-1},
		{0.0f,0.0f,0.0f,0.0f,1.000f,1.000f,-1,-1}, {0.0f,0.0f,0.0f,0.0f,1.000f,1.000f,-1,-1}, {0.0f,0.0f,0.0f,0.0f,1.000f,1.000f,-1,-1}, {0.0f,0.0f,0.0f,0.0f,1.000f,1.000f,-1,-1}, {0.0f,0.0f,0.0f,0.0f,1.000f,1.000f,-1,-1}, {0.0f,0.0f,0.0f,0.0f,1.000f,1.000f,-1,-1},
		{0.0f,0.0f,0.0f,0.0f,1.000f,1.000f,-1,-1}, {0.0f,0.0f,0.0f,0.0f,1.000f,1.000f,-1,-1}, {0.0f,0.0f,0.0f,0.0f,1.000f,1.000f,-1,-1}, {11.6f,7.4f,0.0f,0.0f,0.816f,0.810f,0,10}, {10.7f,7.0f,0.0f,0.0f,0.841f,0.835f,0,11}, {11.1f,7.3f,0.0f,0.0f,0.828f,0.822f,0,11},
		{11.6f,7.7f,0.0f,0.0f,0.816f,0.810f,0,11}, {11.2f,7.3f,0.0f,0.0f,0.828f,0.822f,0,11}, {10.7f,7.0f,0.0f,0.0f,0.841f,0.835f,0,11}, {11.1f,7.3f,0.0f,0.0f,0.828f,0.822f,0,11}, {11.6f,7.7f,0.0f,0.0f,0.816f,0.810f,0,11}, {11.2f,7.3f,0.0f,0.0f,0.828f,0.822f,0,11},
		{10.7f,7.0f,0.0f,0.0f,0.841f,0.835f,0,11}, {11.1f,7.3f,0.0f,0.0f,0.828f,0.822f,0,11}, {11.6f,7.7f,0.0f,0.0f,0.816f,0.810f,0,11}, {11.2f,7.3f,0.0f,0.0f,0.828f,0.822f,0,11}, {10.7f,7.0f,0.0f,0.0f,0.841f,0.835f,0,11}, {11.1f,7.3f,0.0f,0.0f,0.828f,0.822f,0,11},
		{11.6f,7.7f,0.0f,0.0f,0.816f,0.810f,0,11}, {11.6f,7.4f,0.0f,0.0f,0.816f,0.810f,0,10}, {11.6f,7.4f,0.0f,0.0f,0.816f,0.810f,-1,10}, {11.6f,7.4f,0.0f,0.0f,0.816f,0.810f,-1,10}, {11.6f,7.4f,0.0f,0.0f,0.816f,0.810f,-1,10}
	},
	{ // [16] blink
		{0.0f,0.0f,0.0f,0.0f,1.000f,1.000f,-1,-1}, {15.0f,12.0f,0.0f,0.0f,0.800f,0.800f,0,12}, {15.0f,11.9f,0.0f,0.0f,0.800f,0.800f,0,13}, {15.0f,12.0f,0.0f,0.0f,0.800f,0.800f,0,12}, {15.0f,12.0f,0.0f,0.0f,0.800f,0.800f,-1,12}, {15.0f,12.0f,0.0f,0.0f,0.800f,0.800f,-1,12},
		{15.0f,12.0f,0.0f,0.0f,0.800f,0.800f,-1,12}, {15.0f,12.0f,0.0f,0.0f,0.800f,0.800f,-1,12}, {15.0f,12.0f,0.0f,0.0f,0.800f,0.800f,-1,12}, {15.0f,12.0f,0.0f,0.0f,0.800f,0.800f,-1,12}, {15.0f,12.0f,0.0f,0.0f,0.800f,0.800f,-1,12}, {15.0f,12.0f,0.0f,0.0f,0.800f,0.800f,-1,12},
		{15.0f,12.0f,0.0f,0.0f,0.800f,0.800f,-1,12}, {15.0f,12.0f,0.0f,0.0f,0.800f,0.800f,-1,12}, {15.0f,12.0f,0.0f,0.0f,0.800f,0.800f,-1,12}, {15.0f,12.0f,0.0f,0.0f,0.800f,0.800f,-1,12}, {15.0f,12.0f,0.0f,0.0f,0.800f,0.800f,-1,12}, {15.0f,12.0f,0.0f,0.0f,0.800f,0.800f,-1,12},
		{15.0f,12.0f,0.0f,0.0f,0.800f,0.800f,-1,12}, {15.0f,12.0f,0.0f,0.0f,0.800f,0.800f,-1,12}, {15.0f,12.0f,0.0f,0.0f,0.800f,0.800f,-1,12}, {15.0f,12.0f,0.0f,0.0f,0.800f,0.800f,-1,12}, {15.0f,12.0f,0.0f,0.0f,0.800f,0.800f,-1,12}, {15.0f,12.0f,0.0f,0.0f,0.800f,0.800f,-1,12},
		{15.0f,11.9f,0.0f,0.0f,0.800f,0.800f,0,13}, {15.2f,11.2f,0.0f,0.0f,0.793f,0.810f,0,13}, {15.5f,10.6f,0.0f,0.0f,0.787f,0.819f,0,13}, {15.7f,9.9f,0.0f,0.0f,0.780f,0.829f,0,13}, {15.5f,10.9f,0.0f,0.0f,0.789f,0.820f,0,13}, {15.3f,11.8f,0.0f,0.0f,0.798f,0.811f,0,13},
		{15.0f,12.8f,0.0f,0.0f,0.807f,0.801f,0,13}, {14.7f,13.8f,0.0f,0.0f,0.816f,0.792f,0,13}, {14.5f,14.8f,0.0f,0.0f,0.825f,0.783f,0,13}, {14.2f,15.7f,0.0f,0.0f,0.834f,0.774f,0,13}, {14.0f,15.5f,0.0f,0.0f,0.837f,0.773f,0,13}, {13.9f,15.3f,0.0f,0.0f,0.839f,0.772f,0,13},
		{13.7f,15.2f,0.0f,0.0f,0.842f,0.771f,0,13}, {13.9f,14.7f,0.0f,0.0f,0.835f,0.776f,0,13}, {14.2f,14.1f,0.0f,0.0f,0.828f,0.781f,0,13}, {14.4f,13.6f,0.0f,0.0f,0.821f,0.785f,0,13}, {14.6f,13.0f,0.0f,0.0f,0.814f,0.790f,0,13}, {14.8f,12.5f,0.0f,0.0f,0.807f,0.795f,0,13},
		{15.0f,11.9f,0.0f,0.0f,0.800f,0.800f,0,13}, {15.0f,11.9f,0.0f,0.0f,0.800f,0.800f,-1,13}, {15.0f,11.9f,0.0f,0.0f,0.800f,0.800f,-1,13}, {15.0f,11.9f,0.0f,0.0f,0.800f,0.800f,-1,13}, {15.0f,11.9f,0.0f,0.0f,0.800f,0.800f,-1,13}, {15.0f,11.9f,0.0f,0.0f,0.800f,0.800f,-1,13},
		{15.0f,11.9f,0.0f,0.0f,0.800f,0.800f,-1,13}, {15.0f,11.9f,0.0f,0.0f,0.800f,0.800f,-1,13}, {15.0f,11.9f,0.0f,0.0f,0.800f,0.800f,-1,13}, {15.0f,11.9f,0.0f,0.0f,0.800f,0.800f,-1,13}, {15.0f,11.9f,0.0f,0.0f,0.800f,0.800f,-1,13}, {15.0f,11.9f,0.0f,0.0f,0.800f,0.800f,-1,13},
		{15.0f,11.9f,0.0f,0.0f,0.800f,0.800f,-1,13}, {15.0f,11.9f,0.0f,0.0f,0.800f,0.800f,-1,13}, {15.0f,11.9f,0.0f,0.0f,0.800f,0.800f,-1,13}, {15.0f,11.9f,0.0f,0.0f,0.800f,0.800f,-1,13}, {15.0f,11.9f,0.0f,0.0f,0.800f,0.800f,-1,13}, {15.0f,11.9f,0.0f,0.0f,0.800f,0.800f,-1,13},
		{15.0f,11.9f,0.0f,0.0f,0.800f,0.800f,-1,13}, {15.0f,11.9f,0.0f,0.0f,0.800f,0.800f,-1,13}, {15.0f,11.9f,0.0f,0.0f,0.800f,0.800f,-1,13}, {15.0f,11.9f,0.0f,0.0f,0.800f,0.800f,-1,13}, {15.0f,11.9f,0.0f,0.0f,0.800f,0.800f,-1,13}, {15.0f,11.9f,0.0f,0.0f,0.800f,0.800f,-1,13},
		{15.0f,11.9f,0.0f,0.0f,0.800f,0.800f,-1,13}, {15.0f,11.9f,0.0f,0.0f,0.800f,0.800f,-1,13}, {15.0f,11.9f,0.0f,0.0f,0.800f,0.800f,-1,13}, {15.0f,11.9f,0.0f,0.0f,0.800f,0.800f,-1,13}, {15.0f,11.9f,0.0f,0.0f,0.800f,0.800f,-1,13}
	},
};

struct UnityBoneDef
{
	int mPartIdx;
	float mPivotNormX;
	float mPivotNormY;
	float mOffsetX;
	float mOffsetY;
};

// Exact bone definitions from assets/fusions/parts/<id>/manifest.json
inline constexpr UnityBoneDef kIceFumeStem    = { 0, 0.5f, 0.92f,   3.98f,  -4.59f };
inline constexpr UnityBoneDef kIceFumeBlink1  = { 1, 0.5f, 0.5f,   26.14f, -29.19f };
inline constexpr UnityBoneDef kIceFumeBlink2  = { 2, 0.5f, 0.5f,   26.14f, -28.63f };
inline constexpr UnityBoneDef kIceFumeCap     = { 3, 0.5f, 0.5f,   -5.25f, -85.50f };
inline constexpr UnityBoneDef kIceFumeSpout   = { 4, 0.5f, 0.5f,   51.61f, -78.60f };
inline constexpr UnityBoneDef kIceFumeMuzzle  = { 5, 0.5f, 0.5f,   62.15f, -79.45f };

inline constexpr UnityBoneDef kIceGloomBase   = { 0, 0.5f, 0.92f,  -1.18f,  -4.58f };
inline constexpr UnityBoneDef kIceGloomNozB   = { 1, 0.5f, 0.5f,   -0.74f, -93.94f };
inline constexpr UnityBoneDef kIceGloomHead   = { 2, 0.5f, 0.5f,   -1.83f, -63.54f };
inline constexpr UnityBoneDef kIceGloomNozF1  = { 3, 0.5f, 0.5f,   -0.87f, -26.26f };
inline constexpr UnityBoneDef kIceGloomNozF2  = { 4, 0.5f, 0.5f,   -1.68f, -35.83f };
inline constexpr UnityBoneDef kIceGloomNozF3  = { 5, 0.5f, 0.5f,   -1.56f, -62.04f };
inline constexpr UnityBoneDef kIceGloomCap    = { 6, 0.5f, 0.5f,    0.12f, -75.25f };
inline constexpr UnityBoneDef kIceGloomFace   = { 7, 0.5f, 0.5f,   -2.33f, -64.42f };

inline constexpr UnityBoneDef kCabBaseBack    = {  0, 0.5f,    0.92f,    28.04f, -15.51f };
inline constexpr UnityBoneDef kCabCupBack     = {  1, 0.5f,    0.5f,    -38.54f, -82.81f };
inline constexpr UnityBoneDef kCabProjCab     = {  2, 0.5f,    0.5f,    -41.43f, -92.88f };
inline constexpr UnityBoneDef kCabProjButter  = {  3, 0.5f,    0.5f,    -41.43f, -92.85f };
inline constexpr UnityBoneDef kCabCupFront    = {  4, 0.5f,    0.5f,    -39.12f, -76.88f };
inline constexpr UnityBoneDef kCabArm         = {  5, 0.7563f, 0.9946f,  24.78f, -60.69f };
inline constexpr UnityBoneDef kCabHead        = {  6, 0.5f,    0.5f,     28.08f, -43.84f };
inline constexpr UnityBoneDef kCabBlink1      = {  7, 0.5f,    0.5f,     44.24f, -34.74f };
inline constexpr UnityBoneDef kCabBlink2      = {  8, 0.5f,    0.5f,     44.24f, -34.74f };
inline constexpr UnityBoneDef kCabEyebrows    = {  9, 0.5f,    0.5f,     43.55f, -44.01f };
inline constexpr UnityBoneDef kCabBaseFront   = { 10, 0.5f,    0.92f,    30.44f,  -1.70f };

inline constexpr UnityBoneDef kTriHuskBase    = { 0, 0.5f,    0.92f,    22.91f,  -1.78f };
inline constexpr UnityBoneDef kTriCupBack     = { 1, 0.5f,    0.5f,    -34.50f, -64.44f };
inline constexpr UnityBoneDef kTriProjMelon   = { 2, 0.5f,    0.5f,    -40.12f, -78.88f };
inline constexpr UnityBoneDef kTriCupFront    = { 3, 0.5f,    0.5f,    -34.50f, -60.13f };
inline constexpr UnityBoneDef kTriArm         = { 4, 0.8887f, 0.9539f,  20.01f, -53.66f };
inline constexpr UnityBoneDef kTriBody        = { 5, 0.5f,    0.5f,     19.95f, -34.44f };
inline constexpr UnityBoneDef kTriBlink1      = { 6, 0.5f,    0.5f,     32.64f, -31.90f };
inline constexpr UnityBoneDef kTriBlink2      = { 7, 0.5f,    0.5f,     32.64f, -31.90f };
inline constexpr UnityBoneDef kTriEyebrows    = { 8, 0.5f,    0.5f,     30.86f, -41.78f };

inline float EaseOutBack01(float t) noexcept
{
	constexpr float c1 = 1.70158f;
	constexpr float c3 = c1 + 1.0f;
	const float p = Clamp01(t) - 1.0f;
	return std::max(0.0f, 1.0f + c3 * p * p * p + c1 * p * p);
}

inline int EvalBlinkState(uint32_t theTicks, int theCol, int theRow, bool theAsleep) noexcept
{
	if (theAsleep)
		return 2; // blink2: eyes shut continuously while asleep
	const uint32_t aPeriod = 370u + static_cast<uint32_t>((std::abs(theCol) * 31 + std::abs(theRow) * 47) % 130);
	const uint32_t aPhase = static_cast<uint32_t>((std::abs(theCol) * 97 + std::abs(theRow) * 173) % static_cast<int>(aPeriod));
	const uint32_t aT = (theTicks + aPhase) % aPeriod;
	if (aT < 6u)
		return 1; // half-blink 60ms
	if (aT < 15u)
		return 2; // full-blink 90ms
	if (aT < 21u)
		return 1; // half-blink 60ms
	return 0;
}

inline float LerpAngleNoFlip(float a, float b, float t) noexcept
{
	if (std::abs(b - a) > 90.0f)
		return a;
	return a + (b - a) * t;
}

inline Sexy::MemoryImage* FetchV2Bone(
	LevelingVfx::VfxManager* theVfx,
	LevelingSystem::PlantFusionType theFusion,
	int thePartIdx)
{
	return (theVfx != nullptr)
		? theVfx->EnsureV2BoneImage(theFusion, thePartIdx)
		: LevelingVfx::GetV2BoneImage(theFusion, thePartIdx);
}

// Draws an intact rigid bone sprite so its pixel pivot (w*pivotNormX, h*pivotNormY)
// lands exactly on screen coordinate (thePivX, thePivY) with zero slicing/tearing.
void DrawUnityBoneMatrix(
	Sexy::Graphics* g,
	Sexy::MemoryImage* theImg,
	float thePivX,
	float thePivY,
	float thePivotNormX,
	float thePivotNormY,
	float theTexToScreenScale,
	float theRotRad,
	float theScaleX,
	float theScaleY)
{
	if (theImg == nullptr || theImg->GetWidth() <= 0 || theImg->GetHeight() <= 0)
		return;
	if (theScaleX <= 0.002f || theScaleY <= 0.002f)
		return;

	const float aSx = theTexToScreenScale * theScaleX;
	const float aSy = theTexToScreenScale * theScaleY;
	const float c = std::cos(theRotRad);
	const float s = std::sin(theRotRad);

	Sexy::SexyMatrix3 aMat;
	aMat.LoadIdentity();
	aMat.m00 = c * aSx;
	aMat.m01 = -s * aSy;
	aMat.m10 = s * aSx;
	aMat.m11 = c * aSy;

	const float aDx = static_cast<float>(theImg->GetWidth()) * (0.5f - thePivotNormX);
	const float aDy = static_cast<float>(theImg->GetHeight()) * (0.5f - thePivotNormY);
	const float aDestCx = thePivX + aMat.m00 * aDx + aMat.m01 * aDy;
	const float aDestCy = thePivY + aMat.m10 * aDx + aMat.m11 * aDy;

	g->DrawImageMatrix(theImg, aMat, aDestCx, aDestCy);
}

// Draws a PopCap Reanimator-space top-left-origin bone frame via exact MatrixFromTransform.
void DrawReanimBoneMatrix(
	Sexy::Graphics* g,
	Sexy::MemoryImage* theImg,
	float theOriginX,
	float theOriginY,
	float theRigScale,
	const ButterGloomKeyframe& theFrame,
	float theExtraScale = 1.0f)
{
	if (theImg == nullptr || theImg->GetWidth() <= 0 || theImg->GetHeight() <= 0)
		return;
	if (theFrame.mFrameVis < 0 || theFrame.mImgIdx < 0)
		return;

	const float aRadX = -kDegToRad * theFrame.mKx;
	const float aRadY = -kDegToRad * theFrame.mKy;
	const float aSx = theFrame.mSx * theRigScale * theExtraScale;
	const float aSy = theFrame.mSy * theRigScale * theExtraScale;

	Sexy::SexyMatrix3 aMat;
	aMat.LoadIdentity();
	aMat.m00 = std::cos(aRadX) * aSx;
	aMat.m10 = -std::sin(aRadX) * aSx;
	aMat.m01 = std::sin(aRadY) * aSy;
	aMat.m11 = std::cos(aRadY) * aSy;

	const float aCx = static_cast<float>(theImg->GetWidth()) * 0.5f;
	const float aCy = static_cast<float>(theImg->GetHeight()) * 0.5f;
	const float aInvExtra = 1.0f / std::max(0.01f, theExtraScale);
	const float aDestCx = theOriginX + theFrame.mX * theRigScale + (aMat.m00 * aCx + aMat.m01 * aCy) * aInvExtra;
	const float aDestCy = theOriginY + theFrame.mY * theRigScale + (aMat.m10 * aCx + aMat.m11 * aCy) * aInvExtra;

	g->DrawImageMatrix(theImg, aMat, aDestCx, aDestCy);
}

void DrawContactShadow(
	Sexy::Graphics* g,
	LevelingVfx::VfxManager* theVfx,
	float theFootX,
	float theFootY,
	float theRx,
	float theRy,
	int theAlpha)
{
	Sexy::Image* aGlow = (theVfx != nullptr) ? static_cast<Sexy::Image*>(theVfx->EnsureGlowImage()) : nullptr;
	if (aGlow == nullptr)
		return;
	Sexy::GraphicsStateGuard aGuard(*g);
	g->SetDrawMode(Sexy::Graphics::DRAWMODE_NORMAL);
	g->SetColorizeImages(true);
	g->SetLinearBlend(true);
	g->SetColor(MakeColor(18, 28, 18, theAlpha));
	const Sexy::Rect aDst(
		static_cast<int>(std::lround(theFootX - theRx)),
		static_cast<int>(std::lround(theFootY - 3.0f - theRy)),
		std::max(1, static_cast<int>(std::lround(theRx * 2.0f))),
		std::max(1, static_cast<int>(std::lround(theRy * 2.0f))));
	g->DrawImage(aGlow, aDst, Sexy::Rect(0, 0, aGlow->GetWidth(), aGlow->GetHeight()));
}

void ApplyPassState(Sexy::Graphics* g, bool theAsleep, int thePass, int theFlashAlpha)
{
	g->SetLinearBlend(true);
	if (thePass == 0)
	{
		g->SetDrawMode(Sexy::Graphics::DRAWMODE_NORMAL);
		g->mFilter = Sexy::ImageFilter::None;
		if (theAsleep)
		{
			g->SetColorizeImages(true);
			g->SetColor(MakeColor(162, 180, 214, 240));
		}
		else
		{
			g->SetColorizeImages(false);
		}
	}
	else
	{
		g->SetDrawMode(Sexy::Graphics::DRAWMODE_ADDITIVE);
		g->mFilter = Sexy::ImageFilter::White;
		g->SetColorizeImages(true);
		g->SetColor(MakeColor(255, 248, 224, theFlashAlpha));
	}
}

void DrawRigidFallbackSprite(
	Sexy::Graphics* g,
	Sexy::MemoryImage* theSprite,
	float theFootX,
	float theFootY,
	float theBaseW,
	float theScaleX,
	float theScaleY,
	float theRotRad,
	bool theAsleep,
	int theFlashAlpha)
{
	if (theSprite == nullptr || theSprite->GetWidth() <= 0 || theSprite->GetHeight() <= 0)
		return;
	constexpr float kFootNormY = 151.0f / 160.0f;
	const float aTexToScreen = theBaseW / static_cast<float>(theSprite->GetWidth());
	const int aPasses = (theFlashAlpha > 4) ? 2 : 1;
	for (int p = 0; p < aPasses; ++p)
	{
		ApplyPassState(g, theAsleep, p, theFlashAlpha);
		DrawUnityBoneMatrix(g, theSprite, theFootX, theFootY, 0.5f, kFootNormY, aTexToScreen, theRotRad, theScaleX, theScaleY);
	}
	g->mFilter = Sexy::ImageFilter::None;
}

bool DrawIceFumeRig(
	Sexy::Graphics* g,
	LevelingVfx::VfxManager* theVfx,
	const Plant* thePlant,
	float theFootX,
	float theFootY,
	float theTime,
	uint32_t theTicks,
	int theFlashAlpha,
	float* outSwayX,
	float* outBobY)
{
	constexpr auto kFusion = LevelingSystem::PlantFusionType::FUSION_V2_ICE_FUME;
	Sexy::MemoryImage* aImgs[6];
	for (int i = 0; i < 6; ++i)
		aImgs[i] = FetchV2Bone(theVfx, kFusion, i);
	if (!aImgs[0] || !aImgs[3] || !aImgs[4] || !aImgs[5])
		return false;

	constexpr float kRigScale = 0.56f;
	constexpr float kTexScale = 0.5f * kRigScale; // tex_supersample = 2.0
	const bool aAsleep = thePlant->mIsAsleep;
	const int aShoot = thePlant->mShootingCounter;
	const int aBlink = EvalBlinkState(theTicks, thePlant->mPlantCol, thePlant->mRow, aAsleep);

	// 1. Stem: subtle idle squash (sx/sy +/-3% @ 1.4Hz).
	const float aStemWave = std::sin(theTime * (aAsleep ? 5.0f : 8.796f));
	const float aStemAmp = aAsleep ? 0.012f : 0.030f;
	float aStemSx = 1.0f - aStemWave * aStemAmp;
	float aStemSy = 1.0f + aStemWave * aStemAmp;

	// 2. Cap: breathe bob +/-2.2px, tilt +/-2 deg; inhale + recoil -6px/+4 deg on fire.
	float aCapOffX = 0.0f;
	float aCapOffY = std::sin(theTime * (aAsleep ? 2.2f : 4.4f)) * (aAsleep ? 0.9f : 2.2f);
	float aCapRot = std::sin(theTime * (aAsleep ? 1.4f : 2.4f)) * (aAsleep ? 0.015f : 2.0f * kDegToRad) + (aAsleep ? 0.055f : 0.0f);
	float aCapSx = 1.0f;
	float aCapSy = 1.0f;

	// 3. Spout & Muzzle independent pump.
	float aSpoutExtraX = 0.0f;
	float aMuzzleSx = 1.0f;
	float aMuzzleSy = 1.0f;

	if (aShoot >= 16 && aShoot <= 50)
	{
		// Inhale windup: cap swells, spout pulls back -5px.
		const float w = SmoothStep01(static_cast<float>(50 - aShoot) / 34.0f);
		aCapOffX += 2.0f * w;
		aCapRot += -2.5f * kDegToRad * w;
		aCapSx *= 1.0f + 0.06f * w;
		aCapSy *= 1.0f + 0.04f * w;
		aStemSx *= 1.0f + 0.04f * w;
		aStemSy *= 1.0f - 0.03f * w;
		aSpoutExtraX = -5.0f * w;
		aMuzzleSx = 1.0f - 0.06f * w;
		aMuzzleSy = 1.0f + 0.04f * w;
	}
	else if (aShoot >= 1 && aShoot <= 15)
	{
		// Puff release: cap recoils -6px/+4 deg, spout snaps +7px, muzzle flares sy=1.18, sx=0.88.
		const float u = static_cast<float>(15 - aShoot) / 14.0f;
		const float aSnap = std::exp(-3.4f * u) * std::cos(9.0f * u);
		aCapOffX += -6.0f * aSnap;
		aCapRot += 4.0f * kDegToRad * aSnap;
		aCapSx *= 1.0f - 0.05f * aSnap;
		aCapSy *= 1.0f + 0.06f * aSnap;
		aSpoutExtraX = 7.0f * aSnap;
		const float aFlare = std::max(0.0f, aSnap);
		aMuzzleSx = 1.0f - 0.12f * aFlare;
		aMuzzleSy = 1.0f + 0.18f * aFlare;
	}

	const float aStemPivX = theFootX + kIceFumeStem.mOffsetX * kRigScale;
	const float aStemPivY = theFootY + kIceFumeStem.mOffsetY * kRigScale;
	const float aCapPivX = theFootX + (kIceFumeCap.mOffsetX + aCapOffX) * kRigScale;
	const float aCapPivY = theFootY + (kIceFumeCap.mOffsetY + aCapOffY) * kRigScale;

	auto drawBoneWithCap = [&](const UnityBoneDef& d, float extraX, float sx, float sy)
	{
		const float rx = (d.mOffsetX - kIceFumeCap.mOffsetX + extraX) * kRigScale * aCapSx;
		const float ry = (d.mOffsetY - kIceFumeCap.mOffsetY) * kRigScale * aCapSy;
		const float c = std::cos(aCapRot);
		const float s = std::sin(aCapRot);
		const float px = aCapPivX + rx * c - ry * s;
		const float py = aCapPivY + rx * s + ry * c;
		DrawUnityBoneMatrix(g, aImgs[d.mPartIdx], px, py, d.mPivotNormX, d.mPivotNormY, kTexScale, aCapRot, sx * aCapSx, sy * aCapSy);
	};

	const int aPasses = (theFlashAlpha > 4) ? 2 : 1;
	for (int p = 0; p < aPasses; ++p)
	{
		ApplyPassState(g, aAsleep, p, theFlashAlpha);
		DrawUnityBoneMatrix(g, aImgs[0], aStemPivX, aStemPivY, kIceFumeStem.mPivotNormX, kIceFumeStem.mPivotNormY, kTexScale, 0.0f, aStemSx, aStemSy);
		if (aBlink == 1 && aImgs[1])
		{
			const float bx = aStemPivX + (kIceFumeBlink1.mOffsetX - kIceFumeStem.mOffsetX) * kRigScale * aStemSx;
			const float by = aStemPivY + (kIceFumeBlink1.mOffsetY - kIceFumeStem.mOffsetY) * kRigScale * aStemSy;
			DrawUnityBoneMatrix(g, aImgs[1], bx, by, kIceFumeBlink1.mPivotNormX, kIceFumeBlink1.mPivotNormY, kTexScale, 0.0f, aStemSx, aStemSy);
		}
		else if (aBlink == 2 && aImgs[2])
		{
			const float bx = aStemPivX + (kIceFumeBlink2.mOffsetX - kIceFumeStem.mOffsetX) * kRigScale * aStemSx;
			const float by = aStemPivY + (kIceFumeBlink2.mOffsetY - kIceFumeStem.mOffsetY) * kRigScale * aStemSy;
			DrawUnityBoneMatrix(g, aImgs[2], bx, by, kIceFumeBlink2.mPivotNormX, kIceFumeBlink2.mPivotNormY, kTexScale, 0.0f, aStemSx, aStemSy);
		}
		DrawUnityBoneMatrix(g, aImgs[3], aCapPivX, aCapPivY, kIceFumeCap.mPivotNormX, kIceFumeCap.mPivotNormY, kTexScale, aCapRot, aCapSx, aCapSy);
		drawBoneWithCap(kIceFumeSpout, aSpoutExtraX, 1.0f, 1.0f);
		drawBoneWithCap(kIceFumeMuzzle, aSpoutExtraX, aMuzzleSx, aMuzzleSy);
	}
	g->mFilter = Sexy::ImageFilter::None;

	if (outSwayX != nullptr) *outSwayX = std::clamp(aCapOffX * kRigScale, -10.0f, 10.0f);
	if (outBobY != nullptr)  *outBobY  = std::clamp(aCapOffY * kRigScale, -8.0f, 8.0f);
	return true;
}

bool DrawIceGloomRig(
	Sexy::Graphics* g,
	LevelingVfx::VfxManager* theVfx,
	const Plant* thePlant,
	float theFootX,
	float theFootY,
	float theTime,
	int theFlashAlpha,
	float* outSwayX,
	float* outBobY)
{
	constexpr auto kFusion = LevelingSystem::PlantFusionType::FUSION_V2_ICE_GLOOM;
	Sexy::MemoryImage* aImgs[8];
	for (int i = 0; i < 8; ++i)
		aImgs[i] = FetchV2Bone(theVfx, kFusion, i);
	if (!aImgs[0] || !aImgs[1] || !aImgs[2] || !aImgs[3] || !aImgs[4] || !aImgs[5] || !aImgs[6])
		return false;

	constexpr float kRigScale = 0.58f;
	constexpr float kTexScale = 0.5f * kRigScale;
	const bool aAsleep = thePlant->mIsAsleep;
	const int aShoot = thePlant->mShootingCounter;

	const float aBreath = std::sin(theTime * (aAsleep ? 2.0f : 3.2f));
	float aBaseSx = 1.0f - aBreath * (aAsleep ? 0.010f : 0.025f);
	float aBaseSy = 1.0f + aBreath * (aAsleep ? 0.010f : 0.025f);
	float aHeadBob = std::sin(theTime * (aAsleep ? 2.0f : 3.2f) + 0.35f) * (aAsleep ? 0.7f : 1.8f);
	float aCapBob = std::sin(theTime * (aAsleep ? 2.0f : 3.2f) + 0.65f) * (aAsleep ? 0.8f : 2.2f);
	float aTilt = std::sin(theTime * 1.9f) * (aAsleep ? 0.012f : 0.022f);

	float aInflate = 0.0f;
	float aPulse = 0.0f;
	bool aShowFaceFlash = false;

	if (aShoot >= 137 && aShoot <= 200)
	{
		aInflate = SmoothStep01(static_cast<float>(200 - aShoot) / 63.0f);
	}
	else if (aShoot >= 25 && aShoot <= 136)
	{
		const int aBeatIdx = std::clamp((136 - aShoot) / 28, 0, 3);
		const float aLocal = static_cast<float>((136 - aBeatIdx * 28) - aShoot) / 28.0f;
		aPulse = std::exp(-3.2f * aLocal) * std::cos(10.0f * aLocal);
		aShowFaceFlash = (aLocal < 0.45f);
	}
	else if (aShoot >= 1 && aShoot <= 24)
	{
		aInflate = 0.25f * static_cast<float>(aShoot) / 24.0f;
	}

	const float aHeadScale = 1.0f + 0.05f * aInflate + 0.08f * aPulse;
	const float aNozBackScale = 1.0f + 0.05f * aInflate + 0.14f * std::max(0.0f, aPulse);
	const float aNozF1Scale = 1.0f + 0.04f * aInflate + 0.15f * std::max(0.0f, aPulse);
	const float aNozF1Drop = 3.5f * std::max(0.0f, aPulse);
	const float aNozF2Sx = 1.0f + 0.05f * aInflate + 0.14f * std::max(0.0f, aPulse);
	const float aNozF3Sx = 1.0f + 0.06f * aInflate + 0.16f * std::max(0.0f, aPulse);
	const float aCapScale = 1.0f + 0.05f * aInflate + 0.10f * std::max(0.0f, aPulse);

	aBaseSx *= 1.0f + 0.04f * aInflate + 0.05f * aPulse;
	aBaseSy *= 1.0f - 0.03f * aInflate - 0.04f * aPulse;

	auto drawPart = [&](const UnityBoneDef& d, float ox, float oy, float rot, float sx, float sy)
	{
		DrawUnityBoneMatrix(g, aImgs[d.mPartIdx],
			theFootX + (d.mOffsetX + ox) * kRigScale,
			theFootY + (d.mOffsetY + oy) * kRigScale,
			d.mPivotNormX, d.mPivotNormY, kTexScale, rot, sx, sy);
	};

	const int aPasses = (theFlashAlpha > 4) ? 2 : 1;
	for (int p = 0; p < aPasses; ++p)
	{
		ApplyPassState(g, aAsleep, p, theFlashAlpha);
		drawPart(kIceGloomBase,  0.0f, 0.0f,                      0.0f,  aBaseSx,       aBaseSy);
		drawPart(kIceGloomNozB,  0.0f, aHeadBob,                  aTilt, aNozBackScale, aNozBackScale);
		drawPart(kIceGloomHead,  0.0f, aHeadBob,                  aTilt, aHeadScale,    aHeadScale);
		drawPart(kIceGloomNozF1, 0.0f, aHeadBob + aNozF1Drop,     aTilt, aNozF1Scale,   aNozF1Scale);
		drawPart(kIceGloomNozF2, 0.0f, aHeadBob + 0.8f * aPulse,  aTilt, aNozF2Sx,      1.0f + 0.05f * aPulse);
		drawPart(kIceGloomNozF3, 0.0f, aHeadBob,                  aTilt, aNozF3Sx,      1.0f + 0.06f * aPulse);
		drawPart(kIceGloomCap,   0.0f, aCapBob - 1.4f * aPulse,   aTilt, aCapScale,     aCapScale);
		if (aShowFaceFlash && aImgs[7])
			drawPart(kIceGloomFace, 0.0f, aHeadBob, aTilt, aHeadScale, aHeadScale);
	}
	g->mFilter = Sexy::ImageFilter::None;

	if (outSwayX != nullptr) *outSwayX = 0.0f;
	if (outBobY != nullptr)  *outBobY  = std::clamp(aCapBob * kRigScale, -8.0f, 8.0f);
	return true;
}

bool DrawButterGloomRig(
	Sexy::Graphics* g,
	LevelingVfx::VfxManager* theVfx,
	const Plant* thePlant,
	float theFootX,
	float theFootY,
	uint32_t theTicks,
	int theFlashAlpha,
	float* outSwayX,
	float* outBobY)
{
	constexpr auto kFusion = LevelingSystem::PlantFusionType::FUSION_V2_BUTTER_GLOOM;
	Sexy::MemoryImage* aImgs[14];
	for (int i = 0; i < 14; ++i)
		aImgs[i] = FetchV2Bone(theVfx, kFusion, i);
	if (!aImgs[0] || !aImgs[1] || !aImgs[5] || !aImgs[6] || !aImgs[7] || !aImgs[8] || !aImgs[9])
		return false;

	// Scale pvzHE GloomShroom reanim (82x75 opaque) to match vanilla tile size (~84x76).
	constexpr float kRigScale = 1.02f;
	const float aOriginX = theFootX - 40.9f * kRigScale;
	const float aOriginY = theFootY - 73.1f * kRigScale;
	const bool aAsleep = thePlant->mIsAsleep;
	const int aShoot = thePlant->mShootingCounter;
	const bool aButterBurst = (thePlant->mState == PlantState::STATE_KERNELPULT_BUTTER) ||
		(thePlant->mVolleyCounter > 0 && (thePlant->mVolleyCounter % 3) == 0);

	// Select exact 12fps PopCap animation range & sub-frame lerp factor.
	int aF0 = 5;
	int aF1 = 5;
	float aFrac = 0.0f;
	bool aOverlayBlink = false;
	int aBlinkFrame = 1;

	if (aAsleep)
	{
		// anim_sleep: 24..42 (19 frames @ 12fps)
		const float aT = std::fmod(static_cast<float>(theTicks) * 0.12f + static_cast<float>(thePlant->mPlantCol * 3 + thePlant->mRow * 5), 19.0f);
		aF0 = 24 + static_cast<int>(aT);
		aF1 = (aF0 >= 42) ? 24 : (aF0 + 1);
		aFrac = aT - std::floor(aT);
	}
	else if (aShoot >= 1 && aShoot <= 200)
	{
		// anim_shooting: 43..70 (28 frames synced 1:1 to mShootingCounter 200->1)
		const float aNorm = static_cast<float>(200 - aShoot) / 199.0f;
		const float aAnimF = 43.0f + aNorm * 27.0f;
		aF0 = std::clamp(static_cast<int>(aAnimF), 43, 70);
		aF1 = std::min(70, aF0 + 1);
		aFrac = aAnimF - static_cast<float>(aF0);
	}
	else
	{
		// anim_idle: 5..23 (19 frames @ 12fps) + periodic anim_blink (1..3)
		const float aT = std::fmod(static_cast<float>(theTicks) * 0.12f + static_cast<float>(thePlant->mPlantCol * 7 + thePlant->mRow * 11) * 0.43f, 19.0f);
		aF0 = 5 + static_cast<int>(aT);
		aF1 = (aF0 >= 23) ? 5 : (aF0 + 1);
		aFrac = aT - std::floor(aT);

		const int aBlink = EvalBlinkState(theTicks, thePlant->mPlantCol, thePlant->mRow, false);
		if (aBlink == 1) { aOverlayBlink = true; aBlinkFrame = 1; }
		else if (aBlink == 2) { aOverlayBlink = true; aBlinkFrame = 2; }
	}

	float aNozzleBurstScale = 1.0f;
	if (aButterBurst && aShoot >= 25 && aShoot <= 136)
	{
		const int aBeatIdx = std::clamp((136 - aShoot) / 28, 0, 3);
		const float aLocal = static_cast<float>((136 - aBeatIdx * 28) - aShoot) / 28.0f;
		aNozzleBurstScale = 1.0f + 0.08f * std::max(0.0f, std::exp(-3.4f * aLocal) * std::cos(10.0f * aLocal));
	}

	auto sampleFrame = [&](int tr) -> ButterGloomKeyframe
	{
		const ButterGloomKeyframe& f0 = kButterGloomFrames[tr][aF0];
		const ButterGloomKeyframe& f1 = kButterGloomFrames[tr][aF1];
		if (f0.mFrameVis < 0 || f0.mImgIdx < 0)
			return f0;
		if (f1.mFrameVis < 0 || f1.mImgIdx != f0.mImgIdx)
			return f0;
		ButterGloomKeyframe out;
		out.mX = f0.mX + (f1.mX - f0.mX) * aFrac;
		out.mY = f0.mY + (f1.mY - f0.mY) * aFrac;
		out.mKx = LerpAngleNoFlip(f0.mKx, f1.mKx, aFrac);
		out.mKy = LerpAngleNoFlip(f0.mKy, f1.mKy, aFrac);
		out.mSx = f0.mSx + (f1.mSx - f0.mSx) * aFrac;
		out.mSy = f0.mSy + (f1.mSy - f0.mSy) * aFrac;
		out.mFrameVis = 0;
		out.mImgIdx = f0.mImgIdx;
		return out;
	};

	const int aPasses = (theFlashAlpha > 4) ? 2 : 1;
	for (int p = 0; p < aPasses; ++p)
	{
		ApplyPassState(g, aAsleep, p, theFlashAlpha);
		for (int tr = 0; tr < kButterGloomTrackCount; ++tr)
		{
			ButterGloomKeyframe fr = (tr == 16 && aOverlayBlink)
				? kButterGloomFrames[16][aBlinkFrame]
				: sampleFrame(tr);
			if (fr.mFrameVis < 0 || fr.mImgIdx < 0 || fr.mImgIdx >= 14)
				continue;
			const bool aIsNozzle = (fr.mImgIdx >= 5 && fr.mImgIdx <= 9);
			DrawReanimBoneMatrix(g, aImgs[fr.mImgIdx], aOriginX, aOriginY, kRigScale, fr, aIsNozzle ? aNozzleBurstScale : 1.0f);
		}
	}
	g->mFilter = Sexy::ImageFilter::None;

	const ButterGloomKeyframe aHead = sampleFrame(4);
	if (outSwayX != nullptr) *outSwayX = std::clamp((aHead.mX - 7.2f) * kRigScale, -8.0f, 8.0f);
	if (outBobY != nullptr)  *outBobY  = std::clamp((aHead.mY - 5.7f) * kRigScale, -8.0f, 8.0f);
	return true;
}

bool DrawCatapultRig(
	Sexy::Graphics* g,
	LevelingVfx::VfxManager* theVfx,
	const Plant* thePlant,
	LevelingSystem::PlantFusionType theFusion,
	float theFootX,
	float theFootY,
	float theTime,
	uint32_t theTicks,
	int theFlashAlpha,
	float* outSwayX,
	float* outBobY)
{
	const bool theIsTriFrost = (theFusion == LevelingSystem::PlantFusionType::FUSION_V2_TRIFROST_PULT ||
		theFusion == LevelingSystem::PlantFusionType::FUSION_V2_SUPER_PULT);
	const int aPartCount = theIsTriFrost ? 9 : 11;
	Sexy::MemoryImage* aImgs[11]{};
	for (int i = 0; i < aPartCount; ++i)
		aImgs[i] = FetchV2Bone(theVfx, theFusion, i);

	if (theIsTriFrost)
	{
		if (!aImgs[0] || !aImgs[1] || !aImgs[2] || !aImgs[3] || !aImgs[4] || !aImgs[5])
			return false;
	}
	else
	{
		if (!aImgs[0] || !aImgs[1] || !aImgs[2] || !aImgs[4] || !aImgs[5] || !aImgs[6] || !aImgs[10])
			return false;
	}

	const float aRigScale = theIsTriFrost ? 0.60f : 0.58f;
	const float aTexScale = 0.5f * aRigScale; // tex_supersample = 2.0
	const bool aAsleep = thePlant->mIsAsleep;
	const int aShoot = thePlant->mShootingCounter;
	const int aBlink = EvalBlinkState(theTicks, thePlant->mPlantCol, thePlant->mRow, aAsleep);

	// Idle rhythm: calm organic squash/bob & gentle arm sway.
	const float aBaseWave = std::sin(theTime * (theIsTriFrost ? 2.8f : 3.1f));
	const float aBaseAmp = theIsTriFrost ? 0.018f : 0.015f;
	const float aBaseSx = 1.0f - aBaseWave * aBaseAmp;
	const float aBaseSy = 1.0f + aBaseWave * aBaseAmp;
	const float aBaseTilt = std::sin(theTime * 1.9f) * (1.0f * kDegToRad);

	float aHeadBobY = std::sin(theTime * (theIsTriFrost ? 2.8f : 3.1f) + 0.3f) * (theIsTriFrost ? 1.8f : 1.6f);
	float aHeadSx = 1.0f;
	float aHeadSy = 1.0f;
	float aBrowOffY = 0.0f;

	// Hierarchical catapult arm rotation (negative = coil back/down, positive = whip up/forward).
	const float aIdleArmDeg = std::sin(theTime * (theIsTriFrost ? 2.2f : 2.5f)) * (theIsTriFrost ? 4.0f : 3.5f);
	const float aWindupDeg = theIsTriFrost ? -30.0f : -32.0f;
	const float aWhipDeg   = theIsTriFrost ?  50.0f :  52.0f;
	float aArmDeg = aIdleArmDeg;

	// Projectile hide & regrow state (hidden at launch release, smoothly regrows 0 -> 1.0).
	bool aShowProj = true;
	float aProjScale = 1.0f;
	const bool aUseButterProj = !theIsTriFrost && (thePlant->mState == PlantState::STATE_KERNELPULT_BUTTER) && (aImgs[3] != nullptr);

	constexpr int aStartShoot = 32; // matches Plant.cpp:981 for both CAB_KERNEL & TRIFROST_PULT
	constexpr int aCoilEnd = 12;
	if (aShoot >= aCoilEnd && aShoot <= aStartShoot)
	{
		const float w = SmoothStep01(static_cast<float>(aStartShoot - aShoot) / static_cast<float>(aStartShoot - aCoilEnd));
		aArmDeg = aIdleArmDeg + (aWindupDeg - aIdleArmDeg) * w;
		aHeadSx = 1.0f + 0.04f * w;
		aHeadSy = 1.0f - 0.04f * w;
		aHeadBobY += 1.4f * w;
		aBrowOffY = -2.5f * w;
	}
	else if (aShoot >= 1 && aShoot < aCoilEnd)
	{
		const float p = SmoothStep01(static_cast<float>(aCoilEnd - aShoot) / static_cast<float>(aCoilEnd - 1));
		aArmDeg = aWindupDeg + (aWhipDeg - aWindupDeg) * p;
		aHeadSx = 1.0f - 0.03f * p + 0.04f * (1.0f - p);
		aHeadSy = 1.0f + 0.04f * p - 0.04f * (1.0f - p);
		aBrowOffY = -2.5f + 4.3f * p; // lifts -> furrows on release
		if (aShoot <= 2)
			aShowProj = false;
	}
	else if (aShoot == 0 && thePlant->mLaunchRate >= 200)
	{
		const int aElapsed = thePlant->mLaunchRate - thePlant->mLaunchCounter;
		const int aTail = aElapsed - aStartShoot;
		const int aRegrowCs = theIsTriFrost ? 50 : 45;
		if (aTail >= 0 && aTail <= aRegrowCs + 12)
		{
			if (aTail <= 34)
			{
				const float u = static_cast<float>(aTail) / 34.0f;
				const float aSpring = std::exp(-4.2f * u) * std::cos(11.5f * u);
				aArmDeg = aIdleArmDeg + (aWhipDeg - aIdleArmDeg) * aSpring;
				aHeadSx = 1.0f + 0.035f * aSpring;
				aHeadSy = 1.0f - 0.035f * aSpring;
				aBrowOffY = 1.8f * std::max(0.0f, aSpring);
			}
			if (aTail < 7)
			{
				aShowProj = false;
			}
			else if (aTail < 7 + aRegrowCs)
			{
				const float rt = static_cast<float>(aTail - 7) / static_cast<float>(aRegrowCs);
				aProjScale = EaseOutBack01(rt);
			}
		}
	}

	const UnityBoneDef& aArmDef = theIsTriFrost ? kTriArm : kCabArm;
	const UnityBoneDef& aCupBackDef = theIsTriFrost ? kTriCupBack : kCabCupBack;
	const UnityBoneDef& aProjDef = theIsTriFrost ? kTriProjMelon : (aUseButterProj ? kCabProjButter : kCabProjCab);
	const UnityBoneDef& aCupFrontDef = theIsTriFrost ? kTriCupFront : kCabCupFront;
	const UnityBoneDef& aHeadDef = theIsTriFrost ? kTriBody : kCabHead;
	const UnityBoneDef& aBlink1Def = theIsTriFrost ? kTriBlink1 : kCabBlink1;
	const UnityBoneDef& aBlink2Def = theIsTriFrost ? kTriBlink2 : kCabBlink2;
	const UnityBoneDef& aBrowDef = theIsTriFrost ? kTriEyebrows : kCabEyebrows;

	const float aArmRot = aArmDeg * kDegToRad;
	const float aArmCos = std::cos(aArmRot);
	const float aArmSin = std::sin(aArmRot);
	const float aArmPivX = theFootX + aArmDef.mOffsetX * aRigScale;
	const float aArmPivY = theFootY + (aArmDef.mOffsetY + aHeadBobY * 0.55f) * aRigScale;

	auto drawArmChild = [&](const UnityBoneDef& d, float extraScale)
	{
		const float rx = (d.mOffsetX - aArmDef.mOffsetX) * aRigScale;
		const float ry = (d.mOffsetY - aArmDef.mOffsetY) * aRigScale;
		const float px = aArmPivX + rx * aArmCos - ry * aArmSin;
		const float py = aArmPivY + rx * aArmSin + ry * aArmCos;
		DrawUnityBoneMatrix(g, aImgs[d.mPartIdx], px, py, d.mPivotNormX, d.mPivotNormY, aTexScale, aArmRot, extraScale, extraScale);
	};

	const float aHeadPivX = theFootX + aHeadDef.mOffsetX * aRigScale;
	const float aHeadPivY = theFootY + (aHeadDef.mOffsetY + aHeadBobY) * aRigScale;
	auto drawHeadChild = [&](const UnityBoneDef& d, float extraY)
	{
		const float px = aHeadPivX + (d.mOffsetX - aHeadDef.mOffsetX) * aRigScale * aHeadSx;
		const float py = aHeadPivY + (d.mOffsetY - aHeadDef.mOffsetY + extraY) * aRigScale * aHeadSy;
		DrawUnityBoneMatrix(g, aImgs[d.mPartIdx], px, py, d.mPivotNormX, d.mPivotNormY, aTexScale, 0.0f, aHeadSx, aHeadSy);
	};

	const int aPasses = (theFlashAlpha > 4) ? 2 : 1;
	for (int p = 0; p < aPasses; ++p)
	{
		ApplyPassState(g, aAsleep, p, theFlashAlpha);
		if (!theIsTriFrost)
			DrawUnityBoneMatrix(g, aImgs[kCabBaseBack.mPartIdx], theFootX + kCabBaseBack.mOffsetX * aRigScale, theFootY + kCabBaseBack.mOffsetY * aRigScale, kCabBaseBack.mPivotNormX, kCabBaseBack.mPivotNormY, aTexScale, aBaseTilt, aBaseSx, aBaseSy);
		else
			DrawUnityBoneMatrix(g, aImgs[kTriHuskBase.mPartIdx], theFootX + kTriHuskBase.mOffsetX * aRigScale, theFootY + kTriHuskBase.mOffsetY * aRigScale, kTriHuskBase.mPivotNormX, kTriHuskBase.mPivotNormY, aTexScale, 0.0f, aBaseSx, aBaseSy);

		// Arm + cup + projectile (tucked cleanly behind body/head).
		drawArmChild(aCupBackDef, 1.0f);
		if (aShowProj && aProjScale > 0.02f)
			drawArmChild(aProjDef, aProjScale);
		drawArmChild(aCupFrontDef, 1.0f);
		DrawUnityBoneMatrix(g, aImgs[aArmDef.mPartIdx], aArmPivX, aArmPivY, aArmDef.mPivotNormX, aArmDef.mPivotNormY, aTexScale, aArmRot, 1.0f, 1.0f);

		// Body / head + blinks + expressive eyebrows.
		DrawUnityBoneMatrix(g, aImgs[aHeadDef.mPartIdx], aHeadPivX, aHeadPivY, aHeadDef.mPivotNormX, aHeadDef.mPivotNormY, aTexScale, 0.0f, aHeadSx, aHeadSy);
		if (aBlink == 1 && aImgs[aBlink1Def.mPartIdx])
			drawHeadChild(aBlink1Def, 0.0f);
		else if (aBlink == 2 && aImgs[aBlink2Def.mPartIdx])
			drawHeadChild(aBlink2Def, 0.0f);
		if (aImgs[aBrowDef.mPartIdx])
			drawHeadChild(aBrowDef, aBrowOffY);

		if (!theIsTriFrost)
			DrawUnityBoneMatrix(g, aImgs[kCabBaseFront.mPartIdx], theFootX + kCabBaseFront.mOffsetX * aRigScale, theFootY + kCabBaseFront.mOffsetY * aRigScale, kCabBaseFront.mPivotNormX, kCabBaseFront.mPivotNormY, aTexScale, 0.0f, aBaseSx, aBaseSy);
	}
	g->mFilter = Sexy::ImageFilter::None;

	if (outSwayX != nullptr) *outSwayX = 0.0f;
	if (outBobY != nullptr)  *outBobY  = std::clamp(aHeadBobY * aRigScale, -8.0f, 8.0f);
	return true;
}

struct SunPumpkinMotion
{
	float mTime = 0.0f;
	float mScaleX = 1.0f;
	float mScaleY = 1.0f;
	float mHitShake = 0.0f;
	float mGlow01 = 0.0f;
};

SunPumpkinMotion ComputeSunPumpkinMotion(const Plant* thePlant) noexcept
{
	SunPumpkinMotion m{};
	if (thePlant == nullptr)
		return m;
	const uint32_t aTicks = (thePlant->mBoard != nullptr)
		? thePlant->mBoard->mBoardUpdateCounter
		: (thePlant->mApp != nullptr ? thePlant->mApp->mAppCounter : 0u);
	m.mTime = static_cast<float>(aTicks) * 0.01f +
		static_cast<float>(thePlant->mPlantCol * 13 + thePlant->mRow * 7) * 0.41f;
	const float aBreath = std::sin(m.mTime * 2.6f) * 0.022f;
	m.mScaleX = 1.0f + aBreath;
	m.mScaleY = 1.0f - aBreath;
	if (!thePlant->mIsAsleep)
	{
		// Plant.h has no mLightCounter field. Contract with Plant.cpp:
		// pre-drop glow ramps on mLaunchCounter <= 100, post-drop pulse on
		// mLaunchCounter >= mLaunchRate - 70 (gated to avoid tick-0 false glow),
		// and sun-drop flash raises mEatenFlashCountdown up to 65 (bite flash <= 25).
		if (thePlant->mLaunchRate > 0 && thePlant->mLaunchCounter >= 0 && thePlant->mLaunchCounter <= 100)
			m.mGlow01 = std::max(m.mGlow01, Clamp01(static_cast<float>(100 - thePlant->mLaunchCounter) / 100.0f));
		if (thePlant->mLaunchRate > 100 && thePlant->mLaunchCounter >= thePlant->mLaunchRate - 70 &&
			(thePlant->mCycleCounter > 0 || thePlant->mEatenFlashCountdown > 25))
			m.mGlow01 = std::max(m.mGlow01, Clamp01(static_cast<float>(thePlant->mLaunchCounter - (thePlant->mLaunchRate - 70)) / 70.0f));
		if (thePlant->mEatenFlashCountdown > 25)
			m.mGlow01 = std::max(m.mGlow01, Clamp01(static_cast<float>(thePlant->mEatenFlashCountdown) / 65.0f));
	}
	// Apply micro-shake only on zombie bites (<= 25), not steady golden sun-drop glow.
	if (thePlant->mEatenFlashCountdown > 0 && thePlant->mEatenFlashCountdown <= 25 && m.mGlow01 <= 0.05f)
	{
		const float aHit = Clamp01(static_cast<float>(thePlant->mEatenFlashCountdown) / 25.0f);
		m.mHitShake = aHit * std::sin(m.mTime * 58.0f) * 1.8f;
	}
	return m;
}

bool DrawSunPumpkinPart(
	Sexy::Graphics* g,
	Sexy::MemoryImage* theImg,
	float theAnchorX,
	float theFootY,
	const SunPumpkinMotion& theMotion,
	bool theAsleep,
	int theFlashAlpha)
{
	if (theImg == nullptr || theImg->GetWidth() <= 0 || theImg->GetHeight() <= 0)
		return false;

	constexpr float kTexToScreenScale = 0.53f;
	Sexy::GraphicsStateGuard aGuard(*g);
	ApplyPassState(g, theAsleep, 0, 0);
	DrawUnityBoneMatrix(g, theImg, theAnchorX, theFootY, 0.5f, 1.0f, kTexToScreenScale, 0.0f, theMotion.mScaleX, theMotion.mScaleY);

	if (theMotion.mGlow01 > 0.01f)
	{
		const int aGlowAlpha = std::clamp(static_cast<int>(std::lround(theMotion.mGlow01 * 124.0f)), 0, 150);
		if (aGlowAlpha > 2)
		{
			g->SetDrawMode(Sexy::Graphics::DRAWMODE_ADDITIVE);
			g->mFilter = Sexy::ImageFilter::None;
			g->SetColorizeImages(true);
			g->SetLinearBlend(true);
			g->SetColor(MakeColor(255, 224, 96, aGlowAlpha));
			DrawUnityBoneMatrix(g, theImg, theAnchorX, theFootY, 0.5f, 1.0f, kTexToScreenScale, 0.0f, theMotion.mScaleX, theMotion.mScaleY);
		}
	}

	if (theFlashAlpha > 4)
	{
		ApplyPassState(g, theAsleep, 1, theFlashAlpha);
		DrawUnityBoneMatrix(g, theImg, theAnchorX, theFootY, 0.5f, 1.0f, kTexToScreenScale, 0.0f, theMotion.mScaleX, theMotion.mScaleY);
	}

	g->mFilter = Sexy::ImageFilter::None;
	return true;
}

bool DrawSunPumpkinRig(
	Sexy::Graphics* g,
	LevelingVfx::VfxManager* theVfx,
	const Plant* thePlant,
	float theFootX,
	float theFootY,
	const SunPumpkinMotion& theMotion,
	int theFlashAlpha,
	float* outSwayX,
	float* outBobY)
{
	constexpr auto kFusion = LevelingSystem::PlantFusionType::FUSION_V2_SUN_PUMPKIN;
	const int64_t aHp = static_cast<int64_t>(thePlant->mPlantHealth);
	const int64_t aMaxHp = static_cast<int64_t>(std::max(1, thePlant->mPlantMaxHealth));
	int aFrontPart = 3; // parts/sun_pumpkin/front_3.png (<= 1/3 HP)
	if (aHp * 3 > aMaxHp * 2)
		aFrontPart = 1; // parts/sun_pumpkin/front_1.png (> 2/3 HP)
	else if (aHp * 3 > aMaxHp)
		aFrontPart = 2; // parts/sun_pumpkin/front_2.png (> 1/3 HP)

	Sexy::MemoryImage* aFrontImg = FetchV2Bone(theVfx, kFusion, aFrontPart);
	if (!DrawSunPumpkinPart(g, aFrontImg, theFootX, theFootY, theMotion, thePlant->mIsAsleep, theFlashAlpha))
		return false;

	if (outSwayX != nullptr) *outSwayX = 0.0f;
	if (outBobY != nullptr)  *outBobY = (theMotion.mScaleY - 1.0f) * 14.0f;
	return true;
}

bool DrawV2LiveFusedPlant(
	Sexy::Graphics* g,
	const Plant* thePlant,
	LevelingSystem::PlantFusionType theFusion,
	float theOffsetX,
	float theOffsetY,
	float* outHeadSwayX,
	float* outHeadBobY,
	LevelingVfx::VfxManager* theVfxOverride)
{
	if (outHeadSwayX != nullptr) *outHeadSwayX = 0.0f;
	if (outHeadBobY != nullptr) *outHeadBobY = 0.0f;

	if (g == nullptr || thePlant == nullptr || !LevelingSystem::IsV2Fusion(theFusion))
		return false;

	LevelingVfx::VfxManager* aVfx = (thePlant->mBoard != nullptr)
		? &thePlant->mBoard->mLevelVfx
		: theVfxOverride;

	const uint32_t aTicks = (thePlant->mBoard != nullptr)
		? thePlant->mBoard->mBoardUpdateCounter
		: (thePlant->mApp != nullptr ? thePlant->mApp->mAppCounter : 0u);
	const float aTime = static_cast<float>(aTicks) * 0.01f +
		static_cast<float>(thePlant->mPlantCol * 13 + thePlant->mRow * 7) * 0.41f;

	const bool aIsSunPumpkin = (theFusion == LevelingSystem::PlantFusionType::FUSION_V2_SUN_PUMPKIN);
	const SunPumpkinMotion aSunPumpkinMotion = aIsSunPumpkin ? ComputeSunPumpkinMotion(thePlant) : SunPumpkinMotion{};
	const float aHit = Clamp01(static_cast<float>(thePlant->mEatenFlashCountdown) / 25.0f);
	const float aHitShake = aIsSunPumpkin ? aSunPumpkinMotion.mHitShake : (aHit * std::sin(aTime * 58.0f) * 1.8f);
	const int aFlashAlpha = aIsSunPumpkin
		? std::clamp(
			((thePlant->mEatenFlashCountdown > 0) ? (thePlant->mEatenFlashCountdown * 3) : 0) +
			(thePlant->mHighlighted ? 60 : 0),
			0, 220)
		: std::clamp(
			static_cast<int>(std::lround(aHit * 155.0f + (thePlant->mHighlighted ? 60.0f : 0.0f))),
			0, 200);

	const float aFootX = 40.0f + theOffsetX + aHitShake;
	float aBaseFootY = 74.0f;
	if (theFusion == LevelingSystem::PlantFusionType::FUSION_V2_CAB_KERNEL ||
		theFusion == LevelingSystem::PlantFusionType::FUSION_V2_TRIFROST_PULT ||
		theFusion == LevelingSystem::PlantFusionType::FUSION_V2_SUPER_PULT)
		aBaseFootY = 75.0f;
	else if (aIsSunPumpkin)
		aBaseFootY = 78.0f;
	const float aFootY = aBaseFootY + theOffsetY;

	// Grounded soft contact shadow.
	DrawContactShadow(g, aVfx, aFootX, aFootY, aIsSunPumpkin ? 39.0f : 31.0f, aIsSunPumpkin ? 11.0f : 9.5f, (thePlant->mBoard != nullptr) ? 46 : 88);

	bool aDrewRig = false;
	{
		Sexy::GraphicsStateGuard aBodyGuard(*g);
		switch (theFusion)
		{
		case LevelingSystem::PlantFusionType::FUSION_V2_ICE_FUME:
			aDrewRig = DrawIceFumeRig(g, aVfx, thePlant, aFootX, aFootY, aTime, aTicks, aFlashAlpha, outHeadSwayX, outHeadBobY);
			break;
		case LevelingSystem::PlantFusionType::FUSION_V2_ICE_GLOOM:
			aDrewRig = DrawIceGloomRig(g, aVfx, thePlant, aFootX, aFootY, aTime, aFlashAlpha, outHeadSwayX, outHeadBobY);
			break;
		case LevelingSystem::PlantFusionType::FUSION_V2_BUTTER_GLOOM:
			aDrewRig = DrawButterGloomRig(g, aVfx, thePlant, aFootX, aFootY, aTicks, aFlashAlpha, outHeadSwayX, outHeadBobY);
			break;
		case LevelingSystem::PlantFusionType::FUSION_V2_CAB_KERNEL:
		case LevelingSystem::PlantFusionType::FUSION_V2_TRIFROST_PULT:
		case LevelingSystem::PlantFusionType::FUSION_V2_SUPER_PULT:
			aDrewRig = DrawCatapultRig(g, aVfx, thePlant, theFusion, aFootX, aFootY, aTime, aTicks, aFlashAlpha, outHeadSwayX, outHeadBobY);
			break;
		case LevelingSystem::PlantFusionType::FUSION_V2_SUN_PUMPKIN:
			aDrewRig = DrawSunPumpkinRig(g, aVfx, thePlant, aFootX, aFootY, aSunPumpkinMotion, aFlashAlpha, outHeadSwayX, outHeadBobY);
			break;
		default:
			break;
		}

		// Safe intact rigid fallback (NEVER slice horizontally!) if any bone PNG is missing.
		if (!aDrewRig)
		{
			Sexy::MemoryImage* aSprite = (aVfx != nullptr)
				? aVfx->EnsureV2FusionSprite(theFusion)
				: LevelingVfx::GetV2FusionSpriteImage(theFusion);
			if (aSprite == nullptr)
				return false;
			const float aBreath = std::sin(aTime * 3.0f) * 0.022f;
			const float aTilt = std::sin(aTime * 2.0f) * 0.020f;
			const float aBox = (theFusion == LevelingSystem::PlantFusionType::FUSION_V2_SUPER_PULT) ? 96.0f
				: ((theFusion == LevelingSystem::PlantFusionType::FUSION_V2_TRIFROST_PULT) ? 94.0f
				: (aIsSunPumpkin ? 96.0f : 86.0f));
			DrawRigidFallbackSprite(g, aSprite, aFootX, aFootY, aBox, 1.0f - aBreath * 0.7f, 1.0f + aBreath, aTilt, thePlant->mIsAsleep, aFlashAlpha);
		}
	}

	// Tailored, restrained attack VFX translated cleanly with theOffsetX/theOffsetY.
	{
		Sexy::GraphicsStateGuard aVfxGuard(*g);
		g->mTransX += theOffsetX;
		g->mTransY += theOffsetY;
		LevelingVfx::DrawV2FusionAttackVfx(g, thePlant);
	}

	return true;
}

} // namespace

// ============================================================================
// Public FusionRig API
// ============================================================================

bool DrawLiveFusedPlant(
	Sexy::Graphics* g,
	const Plant* thePlant,
	float theOffsetX,
	float theOffsetY,
	float* outHeadSwayX,
	float* outHeadBobY,
	LevelingVfx::VfxManager* theVfxOverride)
{
	if (thePlant == nullptr)
	{
		if (outHeadSwayX != nullptr) *outHeadSwayX = 0.0f;
		if (outHeadBobY != nullptr) *outHeadBobY = 0.0f;
		return false;
	}
	const auto aFusion = static_cast<LevelingSystem::PlantFusionType>(thePlant->mFusionType);
	if (!LevelingSystem::IsV2Fusion(aFusion))
	{
		if (outHeadSwayX != nullptr) *outHeadSwayX = 0.0f;
		if (outHeadBobY != nullptr) *outHeadBobY = 0.0f;
		return false;
	}
	return DrawV2LiveFusedPlant(g, thePlant, aFusion, theOffsetX, theOffsetY, outHeadSwayX, outHeadBobY, theVfxOverride);
}

bool DrawSunPumpkinBack(
	Sexy::Graphics* g,
	const Plant* thePumpkin,
	float theOffsetX,
	float theOffsetY)
{
	if (g == nullptr || thePumpkin == nullptr ||
		thePumpkin->mFusionType != LevelingSystem::PlantFusionType::FUSION_V2_SUN_PUMPKIN)
		return false;

	LevelingVfx::VfxManager* aVfx = (thePumpkin->mBoard != nullptr)
		? &thePumpkin->mBoard->mLevelVfx
		: nullptr;
	Sexy::MemoryImage* aBackImg = FetchV2Bone(aVfx, LevelingSystem::PlantFusionType::FUSION_V2_SUN_PUMPKIN, 0);
	if (aBackImg == nullptr)
		return false;

	const SunPumpkinMotion aMotion = ComputeSunPumpkinMotion(thePumpkin);
	const int aFlashAlpha = std::clamp(
		((thePumpkin->mEatenFlashCountdown > 0) ? (thePumpkin->mEatenFlashCountdown * 3) : 0) +
		(thePumpkin->mHighlighted ? 60 : 0),
		0, 220);
	const float aAnchorX = 40.0f + theOffsetX + aMotion.mHitShake;
	const float aBackFootY = 75.0f + theOffsetY;
	return DrawSunPumpkinPart(g, aBackImg, aAnchorX, aBackFootY, aMotion, thePumpkin->mIsAsleep, aFlashAlpha);
}

bool DrawLiveFusedPlant(
	Sexy::Graphics* g,
	Plant* thePlant,
	int theFusionId,
	int theVisualSlot,
	float theOffsetX,
	float theOffsetY,
	float* outHeadSwayX,
	float* outHeadBobY,
	LevelingVfx::VfxManager* theVfxOverride)
{
	if (outHeadSwayX != nullptr) *outHeadSwayX = 0.0f;
	if (outHeadBobY != nullptr) *outHeadBobY = 0.0f;

	if (g == nullptr || thePlant == nullptr || thePlant->mApp == nullptr)
		return false;
	const auto aPassedFusion = static_cast<LevelingSystem::PlantFusionType>(theFusionId);
	if (LevelingSystem::IsV2Fusion(aPassedFusion))
		return DrawV2LiveFusedPlant(g, thePlant, aPassedFusion, theOffsetX, theOffsetY, outHeadSwayX, outHeadBobY, theVfxOverride);
	const auto aPlantFusion = static_cast<LevelingSystem::PlantFusionType>(thePlant->mFusionType);
	if (LevelingSystem::IsV2Fusion(aPlantFusion))
		return DrawV2LiveFusedPlant(g, thePlant, aPlantFusion, theOffsetX, theOffsetY, outHeadSwayX, outHeadBobY, theVfxOverride);
	LevelingVfx::VfxManager* aVfx = (thePlant->mBoard != nullptr) ? &thePlant->mBoard->mLevelVfx : theVfxOverride;
	if (aVfx == nullptr)
		return false;
	const bool aIsApex = IsApexFusionId(theFusionId);
	if ((theFusionId < 1 || theFusionId > 21) && !aIsApex)
		return false;

	// Build strictly deterministic animation context (zero RNG, zero wall-clock).
	AnimContext ctx{};
	const uint32_t aTicks = (thePlant->mBoard != nullptr)
		? static_cast<uint32_t>(thePlant->mBoard->mBoardUpdateCounter)
		: thePlant->mApp->mAppCounter;
	ctx.mTime = static_cast<float>(aTicks) * 0.01f +
		static_cast<float>(thePlant->mPlantCol * 13 + thePlant->mRow * 7) * 0.41f;
	ctx.mAttack = 0.0f;
	if (thePlant->mShootingCounter > 0)
	{
		const float maxWind = (thePlant->mSeedType == SeedType::SEED_FUMESHROOM || thePlant->mSeedType == SeedType::SEED_GLOOMSHROOM) ? 50.0f : 36.0f;
		ctx.mWindup = Clamp01(1.0f - static_cast<float>(thePlant->mShootingCounter) / maxWind);
	}
	else if ((theFusionId == 6 || theFusionId == 19 || theFusionId == 35) && thePlant->mState == PlantState::STATE_CHOMPER_BITING)
	{
		ctx.mWindup = Clamp01(1.0f - static_cast<float>(thePlant->mStateCountdown) / 45.0f);
	}
	ctx.mCharge = 0.0f;
	if (thePlant->MakesSun() && thePlant->mLaunchCounter > 0 && thePlant->mLaunchCounter <= 100)
	{
		ctx.mCharge = std::max(ctx.mCharge, Clamp01(1.0f - static_cast<float>(thePlant->mLaunchCounter) / 100.0f));
	}
	if ((theFusionId == 6 || theFusionId == 19 || theFusionId == 35) && thePlant->mState == PlantState::STATE_CHOMPER_DIGESTING)
	{
		ctx.mChew = Pulse01(ctx.mTime, 9.0f, 0.0f);
	}
	ctx.mEyesOpen = !thePlant->mIsAsleep && (thePlant->mBlinkReanimID == ReanimationID::REANIMATIONID_NULL);
	ctx.mIsTallNut = (thePlant->mSeedType == SeedType::SEED_TALLNUT) ||
		(theVisualSlot == 13 || theVisualSlot == 21 || theVisualSlot == 38 || theVisualSlot == 34);
	ctx.mIsSpikeRock = (thePlant->mSeedType == SeedType::SEED_SPIKEROCK) ||
		(theVisualSlot == 15 || theVisualSlot == 29 || theVisualSlot == 33 || theVisualSlot == 39);
	for (int i = 0; i < MAX_MAGNET_ITEMS; ++i)
	{
		if (thePlant->mMagnetItems[i].mItemType != MagnetItemType::MAGNET_ITEM_NONE)
			ctx.mActiveMagnetCount++;
	}

	const FusionPalette pal = GetFusionPalette(theFusionId, thePlant->mSeedType);
	const bool aIsUltimate = !aIsApex && (theFusionId >= 14 && theFusionId <= 21);

	// ------------------------------------------------------------------------
	// PRIMARY PATH: 1:1 Painted Sprite Cutout (sprite_01..39.png) alive at 60fps!
	// Matches card art identically on both live lawn AND Almanac showcase stage.
	// ------------------------------------------------------------------------
	Sexy::MemoryImage* aSprite = aVfx->EnsureFusionSprite(theVisualSlot);
	if (aSprite != nullptr)
	{
		const bool aIsSpikeSlot = (theVisualSlot == 8 || theVisualSlot == 15 ||
			theVisualSlot == 29 || theVisualSlot == 33 || theVisualSlot == 39);
		const bool aIsTallNutSlot = (theVisualSlot == 13 || theVisualSlot == 21 ||
			theVisualSlot == 38 || theVisualSlot == 34);
		const bool aIsTier2Slot = (theVisualSlot >= 22 && theVisualSlot <= 29) ||
			(theVisualSlot >= 36 && theVisualSlot <= 39);
		const bool aIsTier3Slot = (theVisualSlot >= 30 && theVisualSlot <= 35);

		const float aFootX = 40.0f + theOffsetX;
		const float aFootY = (aIsSpikeSlot ? 78.0f : 74.0f) + theOffsetY;
		float aDrawW = 84.0f;
		float aDrawH = 84.0f;
		if (aIsSpikeSlot)
		{
			if (aIsTier3Slot)      { aDrawW = 100.0f; aDrawH = 88.0f; }
			else if (aIsTier2Slot) { aDrawW = 94.0f;  aDrawH = 74.0f; }
			else                   { aDrawW = 86.0f;  aDrawH = 68.0f; }
		}
		else if (aIsTallNutSlot)
		{
			if (aIsTier3Slot)      { aDrawW = 98.0f; aDrawH = 106.0f; }
			else if (aIsTier2Slot) { aDrawW = 94.0f; aDrawH = 102.0f; }
			else                   { aDrawW = 88.0f; aDrawH = 96.0f; }
		}
		else if (aIsTier3Slot)
		{
			aDrawW = 102.0f;
			aDrawH = 102.0f;
		}
		else if (aIsTier2Slot)
		{
			aDrawW = 94.0f;
			aDrawH = 94.0f;
		}

		const float aGroundY = (aIsSpikeSlot ? 69.0f : 65.0f) + theOffsetY;
		const float aOrbitY = aFootY - aDrawH * (aIsSpikeSlot ? 0.36f : 0.44f);
		const float aOrbitRx = aIsApex ? 47.0f : (aIsUltimate ? 42.0f : 36.0f);
		const float aOrbitRy = aIsApex ? 14.0f : (aIsUltimate ? 12.5f : 11.0f);

		// LAYER 0 (Behind): Clean ground aura + Tier-2 Mythic / Tier-3 Sovereign astral circle + rear satellites.
		DrawSpriteBehindAura(g, aVfx, theFusionId, ctx, pal, aFootX, aGroundY, aOrbitY, aOrbitRx, aOrbitRy, aIsApex, aIsUltimate);

		// LAYER 1 (Body): 1:1 painted sprite alive with 60fps PopCap Flash-bone kinematics!
		LevelingVfx::FusionPlantAnimState aAnim{};
		aAnim.mTimeSec = ctx.mTime;
		aAnim.mAttackRecoil = ctx.mAttack;
		aAnim.mWindup = ctx.mWindup;
		aAnim.mChargeGlow = ctx.mCharge;
		aAnim.mBirthProgress = 1.0f;
		aAnim.mHitFlash = Clamp01(static_cast<float>(thePlant->mEatenFlashCountdown) / 25.0f);
		aAnim.mChewPulse = ctx.mChew;
		aAnim.mIsHero = false;
		aAnim.mOverdrive = false;
		aAnim.mHighlighted = thePlant->mHighlighted;
		aAnim.mIsAsleep = thePlant->mIsAsleep;

		if (LevelingVfx::DrawAnimatedFusionPlant(
			g, theVisualSlot, aFootX, aFootY, aDrawW, aDrawH, aAnim, outHeadSwayX, outHeadBobY, aVfx))
		{
			// LAYER 2 (Front): Clean front orbiting satellites + sovereign crown glint + subtle charge/muzzle sparks.
			DrawSpriteFrontAura(g, aVfx, theFusionId, ctx, pal, aFootX, aOrbitY, aOrbitRx, aOrbitRy, aFootY, aDrawH, aIsApex, aIsUltimate);
			return true;
		}
	}

	// ------------------------------------------------------------------------
	// AUTOMATIC FALLBACK: Legacy live native host Reanimation (only if sprite_XX.png missing).
	// ------------------------------------------------------------------------
	Reanimation* aBodyReanim = TryGetReanim(thePlant, thePlant->mBodyReanimID);
	if (aBodyReanim == nullptr || aBodyReanim->mDead)
		return false;

	// LAYER 0: Ground elemental pool & behind-head bone-locked accessories.
	DrawBehindLayer(g, thePlant, aVfx, theFusionId, ctx, pal, theOffsetX, theOffsetY);

	// LAYER 1: LIVE native host PopCap Reanimation with scoped draw-time-only styling (ALWAYS restored!).
	{
		ScopedReanimStyle styleGuard;
		ApplyTempReanimStyling(styleGuard, thePlant, theFusionId, pal, ctx.mAttack, ctx.mTime);
		aBodyReanim->Draw(g);
	}

	// LAYER 2: Front-head bone-locked hybrid accessories & additive elemental glints.
	DrawFrontLayer(g, thePlant, aVfx, theFusionId, ctx, theOffsetX, theOffsetY);

	// Output live sway/bob delta from active head/body bone for DrawLevelOverlay positioning.
	if (outHeadSwayX != nullptr || outHeadBobY != nullptr)
	{
		const BonePose overlayPose = (theFusionId == 3 || theFusionId == 8 || theFusionId == 12 || theFusionId == 18 || theFusionId == 21 || theFusionId == 33 || theFusionId == 34)
			? ResolveBodyPose(thePlant, theOffsetX, theOffsetY)
			: ResolveHeadPose(thePlant, 0, theOffsetX, theOffsetY);
		const float restX = 40.0f + theOffsetX;
		const float restY = (theFusionId == 8 || theFusionId == 21 || theFusionId == 33) ? (52.0f + theOffsetY) : (36.0f + theOffsetY);
		if (outHeadSwayX != nullptr)
			*outHeadSwayX = std::clamp(overlayPose.mX - restX, -14.0f, 14.0f);
		if (outHeadBobY != nullptr)
			*outHeadBobY = std::clamp(overlayPose.mY - restY, -16.0f, 10.0f);
	}

	return true;
}

bool GetMuzzleWorldPos(
	const Plant* thePlant,
	int theFusionId,
	int theHeadOrLaneIndex,
	float& outWorldX,
	float& outWorldY)
{
	if (thePlant == nullptr)
	{
		outWorldX = 0.0f;
		outWorldY = 0.0f;
		return false;
	}

	const float baseX = static_cast<float>(thePlant->mX);
	const float baseY = static_cast<float>(thePlant->mY);
	const int headIdx = std::clamp(theHeadOrLaneIndex, 0, 2);

	switch (theFusionId)
	{
	case 40: // FUSION_V2_ICE_FUME -> articulated frosty muzzle tip
		outWorldX = baseX + 75.0f;
		outWorldY = baseY + 30.0f;
		return true;
	case 41: // FUSION_V2_ICE_GLOOM -> cap center
	case 42: // FUSION_V2_BUTTER_GLOOM -> cap center
		outWorldX = baseX + 40.0f;
		outWorldY = baseY + 37.0f;
		return true;
	case 43: // FUSION_V2_CAB_KERNEL -> released sling cup arc
		outWorldX = baseX + 50.0f;
		outWorldY = baseY + 12.0f;
		return true;
	case 44: // FUSION_V2_TRIFROST_PULT -> released frost sling cup arc
	case 46: // FUSION_V2_SUPER_PULT -> released melon sling cup arc
		outWorldX = baseX + 48.0f;
		outWorldY = baseY + 14.0f;
		return true;
	case 9:  // MagmaMelon (Frostfire Melon) -> live catapult basket bone!
	case 16: // UltimateFrostfireMelon
	case 31: // ApexAstralMelon
	{
		const BonePose p = ResolveCatapultBasketPose(thePlant, 0.0f, 0.0f);
		if (p.mValid)
		{
			const Vec2 tip = BoneLocal(p, 0.0f, -10.0f);
			outWorldX = baseX + tip.x;
			outWorldY = baseY + tip.y;
			return true;
		}
		outWorldX = baseX + 34.0f;
		outWorldY = baseY - 22.0f;
		return true;
	}
	case 11: // BlueTorch -> live flame core center!
	{
		const BonePose p = ResolveTorchFlamePose(thePlant, 0.0f, 0.0f);
		if (p.mValid)
		{
			outWorldX = baseX + p.mX;
			outWorldY = baseY + p.mY - 6.0f;
			return true;
		}
		outWorldX = baseX + 40.0f;
		outWorldY = baseY + 24.0f;
		return true;
	}
	case 6:  // IronChomper -> live jaw snap center!
	case 19: // UltimateIronDevourer
	case 35: // ApexDevourerSovereign
	{
		const BonePose p = ResolveChomperJawPose(thePlant, 0.0f, 0.0f);
		if (p.mValid)
		{
			const Vec2 jawTip = BoneLocal(p, 24.0f, 0.0f);
			outWorldX = baseX + jawTip.x;
			outWorldY = baseY + jawTip.y;
			return true;
		}
		outWorldX = baseX + 68.0f;
		outWorldY = baseY + 28.0f;
		return true;
	}
	case 10: // VampireFume -> live snout funnel!
	case 20: // UltimateBloodGloom
	case 32: // ApexAbyssalGloom
	{
		const BonePose p = ResolveFumeCapPose(thePlant, 0.0f, 0.0f);
		if (p.mValid)
		{
			const Vec2 snout = BoneLocal(p, (theFusionId == 20 || theFusionId == 32) ? 0.0f : 26.0f, 2.0f);
			outWorldX = baseX + snout.x;
			outWorldY = baseY + snout.y;
			return true;
		}
		outWorldX = baseX + ((theFusionId == 20 || theFusionId == 32) ? 40.0f : 68.0f);
		outWorldY = baseY + 34.0f;
		return true;
	}
	case 8:  // FrostSpike
	case 21: // UltimateGlacialSpike
	case 33: // ApexEternalGlacierSpike
	{
		const BonePose p = ResolveBodyPose(thePlant, 0.0f, 0.0f);
		outWorldX = baseX + p.mX;
		outWorldY = baseY + p.mY + 6.0f;
		return true;
	}
	case 3:  // SunShield
	case 12: // MagnetNut
	case 18: // UltimateSolarMagnetAegis
	case 34: // ApexImmortalAegis
	{
		const BonePose p = ResolveBodyPose(thePlant, 0.0f, 0.0f);
		const float yShift = (theFusionId == 3) ? -12.0f : ((thePlant->mSeedType == SeedType::SEED_TALLNUT) ? -48.0f : -34.0f);
		outWorldX = baseX + p.mX;
		outWorldY = baseY + p.mY + yShift;
		return true;
	}
	case 13: // FrostThreepeater -> per-lane live head bone (0/1/2)!
	case 15: // UltimateFrostfireTri
	{
		const BonePose p = ResolveHeadPose(thePlant, headIdx, 0.0f, 0.0f);
		if (p.mValid)
		{
			const Vec2 tip = BoneLocal(p, 19.0f, -1.0f);
			outWorldX = baseX + tip.x;
			outWorldY = baseY + tip.y;
			return true;
		}
		outWorldX = baseX + 64.0f;
		outWorldY = baseY + 20.0f + static_cast<float>(headIdx) * 14.0f;
		return true;
	}
	default: // Shooters (SunPea, ArmorPea, FrostFlame, TwinFrost, CherryPea, BlueGatling, SolarCannon)
	{
		const BonePose p = ResolveHeadPose(thePlant, (thePlant->mSeedType == SeedType::SEED_SPLITPEA && headIdx == 1) ? 1 : 0, 0.0f, 0.0f);
		if (p.mValid)
		{
			const float barrelX = (theFusionId == 14 || theFusionId == 30 || thePlant->mSeedType == SeedType::SEED_GATLINGPEA) ? 26.0f : 22.0f;
			const Vec2 tip = BoneLocal(p, barrelX, -2.0f);
			outWorldX = baseX + tip.x;
			outWorldY = baseY + tip.y;
			return true;
		}
		const float dir = (thePlant->mSeedType == SeedType::SEED_LEFTPEATER) ? -1.0f : 1.0f;
		outWorldX = baseX + 40.0f + 24.0f * dir;
		outWorldY = baseY + 32.0f;
		return true;
	}
	}
}

} // namespace FusionRig
