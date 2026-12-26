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

#ifndef PVZP_LAWN_SYSTEM_FUSIONRIG_H
#define PVZP_LAWN_SYSTEM_FUSIONRIG_H

class Plant;
namespace Sexy
{
class Graphics;
}
namespace LevelingVfx
{
struct VfxManager;
}

namespace FusionRig
{

// Draws any v2.0 fused plant (FUSION_V2_* 40..45) using its exact articulated local bones,
// soft contact shadow, fluid 100Hz PopCap-authentic kinematics synchronized to
// mLaunchCounter / mShootingCounter / mState, and tailored restrained attack VFX.
// Coordinate space: plant-local (Plant::Draw translates g to (mX, mY), foot at (40, 74)).
// Returns false if thePlant is null, not a v2.0 fusion, or sprite is unavailable.
bool DrawLiveFusedPlant(
	Sexy::Graphics* g,
	const Plant* thePlant,
	float theOffsetX = 0.0f,
	float theOffsetY = 0.0f,
	float* outHeadSwayX = nullptr,
	float* outHeadBobY = nullptr,
	LevelingVfx::VfxManager* theVfxOverride = nullptr);

// Draws the back half of FUSION_V2_SUN_PUMPKIN behind any plant housed inside the shell.
bool DrawSunPumpkinBack(
	Sexy::Graphics* g,
	const Plant* thePumpkin,
	float theOffsetX = 0.0f,
	float theOffsetY = 0.0f);

// Legacy overload: Draws the live native host Reanimation with temporary per-fusion track styling
// + bone-locked hybrid accessories (also routes v2.0 fusion IDs 40..44 into the v2.0 renderer).
// Also outputs live head sway/bob for DrawLevelOverlay positioning.
// Pass theVfxOverride when drawing outside a live Board (e.g. AlmanacDialog showcase).
bool DrawLiveFusedPlant(
	Sexy::Graphics* g,
	Plant* thePlant,
	int theFusionId,
	int theVisualSlot,
	float theOffsetX,
	float theOffsetY,
	float* outHeadSwayX,
	float* outHeadBobY,
	LevelingVfx::VfxManager* theVfxOverride = nullptr);

// Returns exact board-space muzzle/jaw/basket/flame emitter world pos from live native bones!
bool GetMuzzleWorldPos(
	const Plant* thePlant,
	int theFusionId,
	int theHeadOrLaneIndex,
	float& outWorldX,
	float& outWorldY);

} // namespace FusionRig

#endif // PVZP_LAWN_SYSTEM_FUSIONRIG_H
