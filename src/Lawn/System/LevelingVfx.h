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

#ifndef PVZP_LAWN_SYSTEM_LEVELINGVFX_H
#define PVZP_LAWN_SYSTEM_LEVELINGVFX_H

#include "graphics/Color.h"
#include <array>
#include <cstdint>
#include <memory>

class Plant;
namespace Sexy
{
class Graphics;
class MemoryImage;
}
namespace LevelingSystem
{
enum class PlantFusionType : int32_t;
}

namespace LevelingVfx
{

// ---------------------------------------------------------------------------
// Elegant Procedural UI Drawing Primitives (Clean-Room, zero external textures)
// ---------------------------------------------------------------------------

void DrawSoftShadow(
	Sexy::Graphics* g,
	int theX,
	int theY,
	int theW,
	int theH,
	int theRadius = 4,
	int theAlpha = 95);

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
	const Sexy::Color& theInnerHighlight = Sexy::Color(255, 255, 255, 34));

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
	float theShimmerPhase = -1.0f);

void DrawStarGem(
	Sexy::Graphics* g,
	float theCx,
	float theCy,
	float theOuterR,
	const Sexy::Color& theCoreColor,
	const Sexy::Color& theRimColor,
	bool theFilled = true,
	float thePulse = 0.0f);

void DrawHeroCrown(
	Sexy::Graphics* g,
	float theCx,
	float theCy,
	float theScale,
	float thePhase,
	const Sexy::Color& theGoldColor = Sexy::Color(255, 224, 102, 255),
	const Sexy::Color& theGemColor = Sexy::Color(110, 245, 255, 255));

void DrawRadiantRing(
	Sexy::Graphics* g,
	float theCx,
	float theCy,
	float theRadiusX,
	float theRadiusY,
	float theRotationRad,
	const Sexy::Color& theColor,
	int theOrbCount = 0,
	float theThickness = 1.6f);

// Mythic Tier-2 Ultimate UI & 60fps VFX Primitives (100% deterministic, zero gameplay RNG)
void DrawMythicUltimateFrame(
	Sexy::Graphics* g,
	int x,
	int y,
	int w,
	int h,
	int r,
	const Sexy::Color& theAccent,
	float theTimeSec,
	bool theSelected = false);

void DrawUltimateWingedBadge(
	Sexy::Graphics* g,
	int theCenterX,
	int theCenterY,
	int theWidth,
	int theHeight,
	const Sexy::Color& theAccent,
	float theTimeSec);

void DrawAstralHaloBack(
	Sexy::Graphics* g,
	float cx,
	float cy,
	float radiusX,
	float radiusY,
	const Sexy::Color& thePrimary,
	const Sexy::Color& theSecondary,
	float theTimeSec);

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
	bool theFrontPass);

void DrawLightBeam(
	Sexy::Graphics* g,
	float theCx,
	float theBottomY,
	float theWidth,
	float theHeight,
	float theAlpha01,
	const Sexy::Color& theColor);

void DrawSkillIcon(
	Sexy::Graphics* g,
	int theSkillIndex,
	float theCx,
	float theCy,
	float theRadius,
	float thePhase,
	bool theReady);

void DrawCodexBookIcon(
	Sexy::Graphics* g,
	float theCx,
	float theCy,
	float theRadius,
	float thePhase);

void DrawEnergyCrystalIcon(
	Sexy::Graphics* g,
	float theCx,
	float theCy,
	float theRadius,
	float thePhase);

void DrawPlusIcon(
	Sexy::Graphics* g,
	float theCx,
	float theCy,
	float theSize,
	const Sexy::Color& theColor);

void DrawArrowIcon(
	Sexy::Graphics* g,
	float theX1,
	float theY,
	float theX2,
	const Sexy::Color& theColor);

struct VfxManager;

void DrawFusionPortraitCard(
	Sexy::Graphics* g,
	int theSlot, // 1..VfxManager::FUSION_PORTRAIT_COUNT (1..39)
	int theCenterX,
	int theCenterY,
	int theW,
	int theH,
	const Sexy::Color& theAccentColor,
	float thePhase);

struct FusionPlantAnimState
{
	float mTimeSec = 0.0f;         // Continuous deterministic animation time (seconds)
	float mAttackRecoil = 0.0f;    // 0..1: 1.0 right at fire/bite snap, decays smoothly to 0
	float mChargeGlow = 0.0f;      // 0..1: rises smoothly right before sun drop or charged shot
	float mBirthProgress = 1.0f;   // 0..1: 0 right when fused -> 1 settled (elastic pop!)
	float mHitFlash = 0.0f;        // 0..1: white/gold flash & micro-tremble when bitten
	float mChewPulse = 0.0f;       // 0..1: active chewing pulse for IronChomper digesting
	bool mIsHero = false;
	bool mOverdrive = false;
	bool mHighlighted = false;
	bool mIsAsleep = false;
	float mWindup = 0.0f;          // 0..1: cheek-puff anticipation right before shooting
};

bool DrawAnimatedFusionPlant(
	Sexy::Graphics* g,
	int theSlot, // 1..VfxManager::FUSION_PORTRAIT_COUNT (1..39)
	float theFootX,
	float theFootY,
	float theWidth,
	float theHeight,
	const FusionPlantAnimState& theAnim,
	float* outHeadSwayX = nullptr,
	float* outHeadBobY = nullptr,
	VfxManager* theVfxOverride = nullptr);

void DrawPlantFusionOrnament(
	Sexy::Graphics* g,
	int theSlot, // 1..VfxManager::FUSION_PORTRAIT_COUNT (1..39)
	float theCx,
	float theCy,
	float thePhase);

void DrawProjectileTrail(
	Sexy::Graphics* g,
	float theCx,
	float theCy,
	int theFusionEffect,
	bool theIsHeroUlt,
	float thePhase,
	float theAngleRad = 0.0f);

void DrawRelicIcon(
	Sexy::Graphics* g,
	int theRelicId, // 1..12 (RoguelikeRelicId)
	float theCx,
	float theCy,
	float theRadius,
	float theTimeSec);

void DrawSynergyIcon(
	Sexy::Graphics* g,
	int theBondId, // 0=Frostfire, 1=SolarAegis, 2=ShadowDevour, 3=Artillery
	float theCx,
	float theCy,
	float theRadius,
	float theTimeSec);

void DrawPhantomAfterimages(
	Sexy::Graphics* g,
	float theX,
	float theY,
	float thePhase01,
	float theTimeSec);

void DrawDemolisherCoreAndRing(
	Sexy::Graphics* g,
	float theX,
	float theY,
	float theCharge01,
	float theTimeSec,
	bool theDisarmed);

// ---------------------------------------------------------------------------
// M9 Clean-Room Boss Raid & Garden Resonance Procedural VFX
// (Zero PopCap rips, zero Sexy::Rand, zero per-frame heap allocation;
//  GLES 2.0 + Desktop GL 2.1 safe via TriBatcher + Graphics fallback.)
// ---------------------------------------------------------------------------

// Coordinate space: logical 800x600 board coordinates.
// (If calling from Zombie::Draw*, translate by (-mX, -mY) first under a guard.)
// Timer range: theTelegraphTimerCs counts down from theMaxTimerCs (e.g. 150cs) -> 0.
void DrawRaidBossTelegraphCrack(
	Sexy::Graphics* g,
	int theRow,
	float theBossX,
	float theBossY,
	int theTelegraphTimerCs,
	int theMaxTimerCs,
	int theTickCs);

// Coordinate space: logical 800x600 board coordinates (or matching local center).
// Draws rotating P1-P4 hex-crystal Aegis scaled to finite theShieldFrac [0..1],
// or flashing cracked gold-white shatter aura when theExposed is true.
void DrawRaidBossHexAegis(
	Sexy::Graphics* g,
	float theCenterX,
	float theCenterY,
	float theRadius,
	float theShieldFrac,
	int thePhase,
	int theTickCs,
	bool theExposed);

// Pooled/bounded deterministic ring-wave spawners routed into the active VfxManager.
// No-op when no VfxManager is active; respects MAX_PARTICLES/MAX_RINGS/MAX_PILLARS/MAX_WASHES.
void SpawnSlamShockwave(float theX, float theY, int theRow);
void SpawnGardenResonanceWave(float theX, float theY, int theTier);

// ---------------------------------------------------------------------------
// v2.0 Clean-Room 5-Fusion Card, Sprite & Attack VFX API
// (Zero gameplay RNG, zero per-frame heap allocation; GLES 2.0 + GL 2.1 safe.
//  Works both in-game via Board::mLevelVfx and in Main Menu Almanac.)
// ---------------------------------------------------------------------------

// Draws a PopCap-authentic seed-packet card for FUSION_V2_* (40..44) inside
// logical canvas rect [theX, theY, theW, theH], matching the live sprite 1:1.
// Lazily loads & caches both v2_card_*.png and v2_sprite_*.png from assets/fusions/.
void DrawV2FusionCard(
	Sexy::Graphics* g,
	LevelingSystem::PlantFusionType theFusion,
	int theX,
	int theY,
	int theW,
	int theH);

// Draws the v2.0 fusion sprite cutout (40..44) with its opaque foot baseline
// (y=151/160) anchored at (theX, theY) in current Graphics coordinates.
// theScale = 1.0f renders at canonical PvZ1 tile proportion (84..96px box).
void DrawV2FusionSprite(
	Sexy::Graphics* g,
	LevelingSystem::PlantFusionType theFusion,
	float theX,
	float theY,
	float theScale = 1.0f,
	float theAlpha = 1.0f);

// Returns the cached v2_sprite_*.png MemoryImage for FUSION_V2_* (40..44),
// loading lazily via Board's active VfxManager or standalone Almanac cache.
Sexy::MemoryImage* GetV2FusionSpriteImage(LevelingSystem::PlantFusionType theFusion);

// Returns a lazily loaded & cached articulated bone PNG from assets/fusions/parts/<rig>/<file>.
// thePartIndex indexes the rig's manifest.json part list (0-based):
//   FUSION_V2_ICE_FUME (40):      0..5  (6 parts)
//   FUSION_V2_ICE_GLOOM (41):     0..7  (8 parts)
//   FUSION_V2_BUTTER_GLOOM (42):  0..13 (14 parts)
//   FUSION_V2_CAB_KERNEL (43):    0..10 (11 parts)
//   FUSION_V2_TRIFROST_PULT (44): 0..8  (9 parts)
// Works both in-game via VfxManager and standalone (e.g. Main Menu Almanac).
Sexy::MemoryImage* GetV2BoneImage(
	LevelingSystem::PlantFusionType theFusion,
	int thePartIndex);

// Renders tailored, restrained attack VFX for an active v2.0 fused plant
// (directional frost mist cone, 3x3 glacial/butter mist burst, catapult puffs)
// in plant-local coordinates (origin = plant tile top-left, 80x80 cell).
// Triggered automatically by FusionRig::DrawLiveFusedPlant; callers using
// FusionRig::DrawLiveFusedPlant should NOT call this a second time.
// Synced strictly to mShootingCounter / mLaunchCounter / mState (zero RNG).
void DrawV2FusionAttackVfx(
	Sexy::Graphics* g,
	const Plant* thePlant);

// 6 real Fusion Mod 4.2 projectile sprites extracted into assets/fusions/parts/.
enum class V2ProjectileSprite : uint8_t
{
	None = 0,
	TriFrostMother = 1,  // assets/fusions/parts/proj_trifrost_mother.png (96x96)
	IceCabbage = 2,      // assets/fusions/parts/proj_ice_cabbage.png (64x64)
	IceButter = 3,       // assets/fusions/parts/proj_ice_butter.png (64x64)
	IceMiniMelon = 4,    // assets/fusions/parts/proj_ice_minimelon.png (64x64)
	CabKernel = 5,       // assets/fusions/parts/proj_cab_kernel.png (72x72)
	SuperPultMother = 6  // assets/fusions/parts/proj_super_mother.png (96x96)
};

// Draws a centered, spinning v2.0 projectile PNG via SexyMatrix3 + DrawImageMatrix
// with subtle frost mist/glint accents (deterministic, zero RNG, GLES2 + GL2.1 safe).
// Returns false if sprite is None or asset failed to load.
bool DrawV2ProjectileSprite(
	Sexy::Graphics* g,
	V2ProjectileSprite theSprite,
	float theCenterX,
	float theCenterY,
	float theRotationRad,
	float theScale = 1.0f);

// ---------------------------------------------------------------------------
// Cosmetic Particle & Shockwave VFX System (zero gameplay / demo RNG impact)
// ---------------------------------------------------------------------------

struct SparkParticle
{
	float mX;
	float mY;
	float mVx;
	float mVy;
	float mSize;
	float mAngle;
	float mSpin;
	int mAge;
	int mDuration;
	Sexy::Color mColor;
	uint8_t mShape; // 0=diamond, 1=star, 2=petal/leaf, 3=snowflake, 4=velocity streak, 5=soft puff
};

struct ShockwaveRing
{
	float mX;
	float mY;
	float mStartR;
	float mEndR;
	float mAspectY;
	int mAge;
	int mDuration;
	Sexy::Color mColor;
	bool mDoubleRing;
};

struct LightPillar
{
	float mX;
	float mBottomY;
	float mWidth;
	float mHeight;
	int mAge;
	int mDuration;
	Sexy::Color mColor;
};

struct ScreenWash
{
	int mAge;
	int mDuration;
	Sexy::Color mColor;
	uint8_t mStyle; // 0=full warm wash, 1=frost vignette, 2=golden wave sweep
};

// Deterministic zero-RNG visual impact flash & micro-shake state (M8).
struct ImpactFxState
{
	int mFlashTicks = 0;
	int mFlashMaxTicks = 0;
	int mShakeTicks = 0;
	int mShakeMaxTicks = 0;
	float mShakeAmp = 0.0f;
	float mShakePhase = 0.0f;
	Sexy::Color mFlashColor = Sexy::Color(255, 236, 152, 115);

	void Clear() noexcept
	{
		mFlashTicks = 0;
		mFlashMaxTicks = 0;
		mShakeTicks = 0;
		mShakeMaxTicks = 0;
		mShakeAmp = 0.0f;
		mShakePhase = 0.0f;
		mFlashColor = Sexy::Color(255, 236, 152, 115);
	}
};

struct VfxManager
{
	static constexpr int MAX_PARTICLES = 512;
	static constexpr int MAX_RINGS = 64;
	static constexpr int MAX_PILLARS = 12;
	static constexpr int MAX_WASHES = 4;
	static constexpr int FUSION_PORTRAIT_COUNT = 39; // 1..10 base + 11..17 variants + 18..21 iter#5 + 22..29 Tier-2 Ultimates + 30..35 Tier-3 Grand Apex Sovereigns + 36..39 Tier-2 split forms
	static constexpr int V2_FUSION_ASSET_COUNT = 7;  // FUSION_V2_ICE_FUME (40) .. FUSION_V2_SUPER_PULT (46)
	static constexpr int V2_BONE_PART_COUNT = 61;    // 6 + 8 + 14 + 11 + 9 + 4 + 9 articulated bone PNGs
	static constexpr int V2_PROJ_SPRITE_COUNT = 6;   // TriFrostMother .. SuperPultMother

	std::array<SparkParticle, MAX_PARTICLES> mParticles{};
	std::array<ShockwaveRing, MAX_RINGS> mRings{};
	std::array<LightPillar, MAX_PILLARS> mPillars{};
	std::array<ScreenWash, MAX_WASHES> mWashes{};
	ImpactFxState mImpactFx{};

	int mParticleCount = 0;
	int mRingCount = 0;
	int mPillarCount = 0;
	int mWashCount = 0;
	uint32_t mCosmeticRng = 0x5A17C93Du;

	// Lazily created procedural textures (4x4 white + 64x64 Gaussian bloom)
	// and lazily loaded clean-room fusion portrait cards.
	// Registered as active provider while alive so free primitives share batching.
	std::unique_ptr<Sexy::MemoryImage> mWhiteImage;
	std::unique_ptr<Sexy::MemoryImage> mGlowImage;
	std::array<std::unique_ptr<Sexy::MemoryImage>, FUSION_PORTRAIT_COUNT> mFusionPortraits;
	std::array<bool, FUSION_PORTRAIT_COUNT> mFusionPortraitAttempted{};
	std::array<std::unique_ptr<Sexy::MemoryImage>, FUSION_PORTRAIT_COUNT> mFusionSprites;
	std::array<bool, FUSION_PORTRAIT_COUNT> mFusionSpriteAttempted{};
	std::array<std::unique_ptr<Sexy::MemoryImage>, V2_FUSION_ASSET_COUNT> mV2FusionCards;
	std::array<bool, V2_FUSION_ASSET_COUNT> mV2FusionCardAttempted{};
	std::array<std::unique_ptr<Sexy::MemoryImage>, V2_FUSION_ASSET_COUNT> mV2FusionSprites;
	std::array<bool, V2_FUSION_ASSET_COUNT> mV2FusionSpriteAttempted{};
	std::array<std::unique_ptr<Sexy::MemoryImage>, V2_BONE_PART_COUNT> mV2BoneImages;
	std::array<bool, V2_BONE_PART_COUNT> mV2BoneAttempted{};
	std::array<std::unique_ptr<Sexy::MemoryImage>, V2_PROJ_SPRITE_COUNT> mV2ProjSprites;
	std::array<bool, V2_PROJ_SPRITE_COUNT> mV2ProjSpriteAttempted{};
	VfxManager* mPrevActive = nullptr;
	VfxManager* mNextActive = nullptr;

	VfxManager();
	~VfxManager();

	VfxManager(const VfxManager&) = delete;
	VfxManager& operator=(const VfxManager&) = delete;

	void Clear();
	void Update(); // Automatically calls UpdateImpactFx() once per tick.
	void DrawGroundLayer(Sexy::Graphics* g);
	void DrawAirLayer(Sexy::Graphics* g);

	void TriggerImpactFx(
		int theFlashTicks,
		int theShakeTicks,
		float theShakeAmp,
		const Sexy::Color& theFlashCol = Sexy::Color(255, 236, 152, 115));
	void UpdateImpactFx() noexcept;
	void GetShakeOffset(float& outX, float& outY) const noexcept;

	void SpawnLevelUpBurst(float theX, float theY, int theNewLevel, bool theIsZombie);
	void SpawnFusionBurst(float theX, float theY, const Sexy::Color& theColorA, const Sexy::Color& theColorB);
	void SpawnHeroAscension(float theX, float theY, bool theIsBossZombie);
	void SpawnSkillEffect(int theSkillIndex, float theTargetX, float theTargetY);
	void SpawnAmbientSparkle(float theX, float theY, const Sexy::Color& theColor);
	void SpawnMuzzleBurst(float theX, float theY, int theSlot); // 1..FUSION_PORTRAIT_COUNT (1..39)
	void SpawnProjectileImpact(float theX, float theY, int theFusionEffect, bool theIsHeroUlt);
	void SpawnWarcryVfx(float theX, float theY, int theFusionId, bool theIsTier2);
	void SpawnTriFrostShatterBurst(float theX, float theY);
	void SpawnIceFumeSpray(float theNozzleX, float theNozzleY, float theReachPx);
	void SpawnIceGloomBurst(float theCx, float theCy);
	void SpawnButterGloomBurst(float theCx, float theCy, bool theIsButterVolley);

	Sexy::MemoryImage* EnsureWhiteImage();
	Sexy::MemoryImage* EnsureGlowImage();
	Sexy::MemoryImage* EnsureFusionPortrait(int theSlot); // 1..FUSION_PORTRAIT_COUNT (1..39)
	Sexy::MemoryImage* EnsureFusionSprite(int theSlot);   // 1..FUSION_PORTRAIT_COUNT (1..39)
	Sexy::MemoryImage* EnsureV2FusionCard(LevelingSystem::PlantFusionType theFusion);   // 40..44
	Sexy::MemoryImage* EnsureV2FusionSprite(LevelingSystem::PlantFusionType theFusion); // 40..44
	Sexy::MemoryImage* EnsureV2BoneImage(LevelingSystem::PlantFusionType theFusion, int thePartIndex); // 0..count-1
	Sexy::MemoryImage* EnsureV2ProjectileSprite(V2ProjectileSprite theSprite); // 1..5

private:
	friend void SpawnSlamShockwave(float theX, float theY, int theRow);
	friend void SpawnGardenResonanceWave(float theX, float theY, int theTier);

	float RandFloat01();
	float RandRange(float theMin, float theMax);
	void PushParticle(const SparkParticle& theParticle);
	void PushRing(const ShockwaveRing& theRing);
	void PushPillar(const LightPillar& thePillar);
	void PushWash(const ScreenWash& theWash);
};

} // namespace LevelingVfx

#endif // PVZP_LAWN_SYSTEM_LEVELINGVFX_H
