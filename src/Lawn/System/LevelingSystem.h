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

#ifndef PVZP_LAWN_SYSTEM_LEVELINGSYSTEM_H
#define PVZP_LAWN_SYSTEM_LEVELINGSYSTEM_H

#include <cstdint>
#include <string>
#include <vector>
#include "../../ConstEnums.h"
#include "../../SexyAppFramework/graphics/Color.h"

namespace LevelingSystem
{

// ============================================================================
// v2.0 Master Constants & Cumulative XP Tables
// Single source of truth: docs/balance/v2-master-balance.md
// ============================================================================

inline constexpr int MAX_ENTITY_LEVEL = 5;
inline constexpr int MAX_ZOMBIE_BONUS_LEVELS = 2;
inline constexpr int MAX_MASTERY_STARS = 5;
inline constexpr int MAX_PENDING_MASTERY_XP_PER_SEED = 300;
inline constexpr int MAX_FLOATING_LEVEL_TEXTS = 64;

// Slow, earned XP economy (deterministic integer accumulators).
inline constexpr int DAMAGE_PER_XP = 15;
inline constexpr int ZOMBIE_DEVOUR_XP_PER_LEVEL = 45;
inline constexpr int PLANT_UPGRADE_XP_BONUS = 20;
inline constexpr int TANK_XP_MAX_PER_SECOND = 4;
inline constexpr int ATTACKER_XP_MAX_PER_SECOND = 4;
inline constexpr int SUN_PRODUCER_XP_MAX_PER_SECOND = 3;
inline constexpr int SUPPORT_XP_MAX_PER_SECOND = 3;

// Role-specific deterministic XP event amounts (v2-master-balance.md §1.1 & §1.5).
// Per-second caps apply ONLY to damage-tick XP (4 XP/s attackers/walls) and bite-dmg XP (3 XP/s sun producers).
// Kill bonuses (5 * val, Imp capped at 2) and natural sun-cycle drops bypass per-second caps.
inline constexpr int SUN_PRODUCER_DROP_XP = 35;
inline constexpr int TWIN_SUNFLOWER_DROP_XP = 22;
inline constexpr int SUN_PRODUCER_BITE_DAMAGE_PER_XP = 20;
inline constexpr int WALL_VAULT_BLOCK_XP = 40;
inline constexpr int WALL_SMASH_SURVIVE_XP = 60;
inline constexpr int GARLIC_REDIRECT_XP = 30;
inline constexpr int CHOMPER_SWALLOW_XP = 80;
inline constexpr int CHOMPER_GARG_BITE_XP = 30;
inline constexpr int SPIKE_VEHICLE_XP = 120;
inline constexpr int TORCHWOOD_IGNITE_XP = 2;
inline constexpr int MAGNET_STEAL_XP = 60;
inline constexpr int GOLD_MAGNET_COIN_XP = 10;
inline constexpr int MARIGOLD_COIN_XP = 45;
inline constexpr int UMBRELLA_DEFLECT_XP = 75;
inline constexpr int UMBRELLA_FLAG_XP = 10;
inline constexpr int PLANTERN_10S_XP = 10;
inline constexpr int CARRIER_10S_XP = 1;

// Global Battlefield Tool: Metal Ladder (next to Shovel, hotkey T).
inline constexpr int LADDER_TOOL_COST = 50;
inline constexpr int LADDER_TOOL_COOLDOWN_CS = 1500;

// Shared Frost / Chill / Stun baseline constants (zero fake % max-HP damage caps!).
// Critical Timer Rule: mFrostFreezeImmuneTimer and mButterStunImmuneTimer MUST start counting
// down ONLY AFTER freeze/stun expires (if ticked from impact, init to duration + immune_after).
inline constexpr bool CC_IMMUNE_STARTS_AFTER_EXPIRY = true;
inline constexpr int ZOMBIE_FROST_FREEZE_THRESHOLD = 100;
inline constexpr int ZOMBIE_CHILL_BASE_DURATION_CS = 1000;
inline constexpr int ZOMBIE_CHILL_EXTENDED_DURATION_CS = 1200;
inline constexpr float ZOMBIE_CHILL_SPEED_FACTOR = 0.40f;
inline constexpr float ZOMBIE_CHILL_WALKER_LV3_FACTOR = 0.45f;
inline constexpr float ZOMBIE_CHILL_VEHICLE_LV5_FACTOR = 0.48f;
inline constexpr int ICE_FUME_FREEZE_CS = 250;
inline constexpr int ICE_FUME_IMMUNE_AFTER_CS = 600;
inline constexpr int ICE_GLOOM_FREEZE_CS = 350;
inline constexpr int ICE_GLOOM_IMMUNE_AFTER_CS = 700;
inline constexpr int BUTTER_GLOOM_STUN_NORMAL_CS = 250;
inline constexpr int BUTTER_GLOOM_IMMUNE_NORMAL_AFTER_CS = 350;
inline constexpr int BUTTER_GLOOM_STUN_HEAVY_CS = 150;
inline constexpr int BUTTER_GLOOM_IMMUNE_HEAVY_AFTER_CS = 550;
inline constexpr int ZOMBIE_BASE_EAT_DPS = 100;
inline constexpr int ZOMBIE_BALLOON_FIXED_FLY_HP = 20;

// Cumulative XP required for Plant levels 1..5.
inline constexpr int PLANT_LEVEL_XP_THRESHOLDS[MAX_ENTITY_LEVEL] = { 0, 160, 480, 1100, 2400 };
inline constexpr int MAX_PLANT_XP = PLANT_LEVEL_XP_THRESHOLDS[MAX_ENTITY_LEVEL - 1];

// Legacy Mastery Star thresholds kept solely for .v4 save header/reader compatibility (disabled in v2.0).
inline constexpr int MASTERY_STAR_XP_THRESHOLDS[MAX_MASTERY_STARS + 1] = { 0, 150, 500, 1200, 2500, 4500 };
inline constexpr int MAX_MASTERY_XP = MASTERY_STAR_XP_THRESHOLDS[MAX_MASTERY_STARS];
inline constexpr int MASTERY_STARTING_XP[MAX_MASTERY_STARS + 1] = { 0, 0, 0, 0, 0, 0 };

int GetPlantLevelForXp(int theXp);
int GetPlantXpForLevel(int theLevel);
// Sets outCur/outNeed for the current level step; at max level (Lv.5), sets outCur = 0 and outNeed = 0.
void GetPlantXpProgress(int theXp, int& outCur, int& outNeed);

int GetMasteryStarsForXp(int theMasteryXp);
int GetMasteryXpForStars(int theStars);
int GetMasteryStartingXp(int theStars);
void GetMasteryXpProgress(int theMasteryXp, int& outCur, int& outNeed);

// ============================================================================
// GameMode Applicability
// ============================================================================

// Master gate: ON in Adventure, Survival (Normal/Hard/Endless), and standard Challenges;
// OFF in I, Zombie, Scary Potter, Zombiquarium, Whack-a-Zombie, Beghouled, Slot Machine,
// Ice, Shovel, Squirrel, Zen Garden, Tree of Wisdom, Upsell, and Intro.
bool IsLevelingAllowedInGameMode(GameMode theMode);
// Also excludes Wall-nut Bowling, Seeing Stars, Art Challenges, and Adventure conveyor/bowling
// (use IsPlantLevelingAllowedInStage for Adventure 1-5/1-10..5-10 exclusion!).
bool IsPlantLevelingAllowedInGameMode(GameMode theMode);
bool IsPlantLevelingAllowedInStage(GameMode theMode, int theAdventureLevel);
bool IsZombieDevourAllowedInGameMode(GameMode theMode);

// ============================================================================
// Plant Fusion Enum (Legacy 1..35 strictly unrenumbered; v2.0 appended at 40..44)
// ============================================================================

// Serialized by numeric value inside .v4 saves. NEVER renumber existing slots!
enum class PlantFusionType : int32_t
{
	None = 0,
	// Legacy v1 band (1..35) — kept strictly unrenumbered; v1 recipes disabled in v2.0.
	SunPea = 1,
	ArmorPea = 2,
	SunShield = 3,
	FrostFlame = 4,
	TwinFrost = 5,
	IronChomper = 6,
	CherryPea = 7,
	FrostSpike = 8,
	MagmaMelon = 9,
	VampireFume = 10,
	BlueTorch = 11,
	MagnetNut = 12,
	FrostThreepeater = 13,
	UltimateBlueGatling = 14,
	UltimateFrostfireTri = 15,
	UltimateFrostfireMelon = 16,
	UltimateSolarCannon = 17,
	UltimateSolarMagnetAegis = 18,
	UltimateIronDevourer = 19,
	UltimateBloodGloom = 20,
	UltimateGlacialSpike = 21,
	// Reserved Split-Variant Expansion Band (22..29) — intentionally unassigned.
	ApexOmniPea = 30,
	ApexAstralMelon = 31,
	ApexAbyssalGloom = 32,
	ApexEternalGlacierSpike = 33,
	ApexImmortalAegis = 34,
	ApexDevourerSovereign = 35,
	// Reserved gap (36..39) — intentionally unassigned.
	// v2.0 Clean-Room Fusion Lineup (40..46) — strict 1-Recipe-1-Identity, NO Cob Cannon!
	FUSION_V2_ICE_FUME = 40,
	FUSION_V2_ICE_GLOOM = 41,
	FUSION_V2_BUTTER_GLOOM = 42,
	FUSION_V2_CAB_KERNEL = 43,
	FUSION_V2_TRIFROST_PULT = 44,
	FUSION_V2_SUN_PUMPKIN = 45,
	FUSION_V2_SUPER_PULT = 46,
	Count = 47
};

inline constexpr PlantFusionType FUSION_NONE = PlantFusionType::None;
inline constexpr uint32_t LEVELING_MAX_FUSION_TYPE = 46U;
inline constexpr int V2_FUSION_COUNT = 7;
static_assert(static_cast<uint32_t>(PlantFusionType::Count) == LEVELING_MAX_FUSION_TYPE + 1U);

inline constexpr bool IsV2Fusion(PlantFusionType theFusion)
{
	const int32_t aValue = static_cast<int32_t>(theFusion);
	return aValue >= static_cast<int32_t>(PlantFusionType::FUSION_V2_ICE_FUME) &&
		aValue <= static_cast<int32_t>(PlantFusionType::FUSION_V2_SUPER_PULT);
}

inline constexpr bool IsValidFusionType(PlantFusionType theFusion)
{
	const int32_t aValue = static_cast<int32_t>(theFusion);
	if (aValue >= static_cast<int32_t>(PlantFusionType::SunPea) &&
		aValue <= static_cast<int32_t>(PlantFusionType::UltimateGlacialSpike))
		return true;
	if (aValue >= static_cast<int32_t>(PlantFusionType::ApexOmniPea) &&
		aValue <= static_cast<int32_t>(PlantFusionType::ApexDevourerSovereign))
		return true;
	return IsV2Fusion(theFusion);
}

// ============================================================================
// v2.0 Role-Differentiated Plant Growth Model (ALL 49 Vanilla + 5 Fusions)
// ============================================================================

enum class PlantGrowthRole : uint8_t
{
	ATTACKER = 0,
	SUN_PRODUCER = 1,
	DEFENSIVE_WALL = 2,
	SUPPORT_UTILITY = 3,
	INSTANT_LOCKED = 4
};

enum class PlantGrowthSubClass : uint8_t
{
	None = 0,
	PrecisionShooter,
	ChillShooter,
	DirectLobber,
	MelonLobber,
	PiercingSpray,
	SunProducer,
	DefensiveWall,
	Garlic,
	Chomper,
	Spike,
	Spikerock,
	Torchwood,
	MagnetShroom,
	GoldMagnet,
	Marigold,
	UmbrellaLeaf,
	Plantern,
	Carrier,
	InstantLocked,
	FusionIceFume,
	FusionIceGloom,
	FusionButterGloom,
	FusionCabKernel,
	FusionTriFrostPult,
	FusionSunPumpkin,
	FusionSuperPult
};

// Legacy enum kept for Plant/Board/SaveGame header compatibility.
enum class PlantLevelArchetype : int32_t
{
	PeaShooter,
	Chill,
	Lobber,
	Spray,
	Homing,
	Cob,
	SunProducer,
	DefenseTank,
	Spike,
	Chomper,
	Support,
	InstantAsh
};

// Caller must resolve SEED_IMITATER to its effective SeedType before calling.
PlantGrowthRole GetPlantGrowthRole(SeedType theSeedType);
PlantGrowthRole GetPlantGrowthRole(SeedType theSeedType, PlantFusionType theFusion);
PlantGrowthSubClass GetPlantGrowthSubClass(SeedType theSeedType, PlantFusionType theFusion = PlantFusionType::None);
PlantLevelArchetype GetPlantArchetype(SeedType theSeedType);

// Returns true ONLY for the 11 instant/one-shot plants (does NOT include Cob Cannon).
bool IsInstantAshPlant(SeedType theSeedType);
// Returns false for the 11 instants, SEED_COBCANNON (100% vanilla locked), and non-playable seeds.
bool CanPlantGainLevelXp(SeedType theSeedType);
int GetPlantXpCapPerSecond(SeedType theSeedType);

// Legacy compatibility accessors (bound to v2.0 ATTACKER role curves — zero v1 bloat!).
float GetMasteryBonusMult(int theMasteryStars);
float GetPlantDamageMult(int theLevel, int theMasteryStars);
float GetPlantIntervalMult(int theLevel);
float GetPlantMaxHealthMult(int theLevel, int theMasteryStars);
float GetInstantRechargeMult(int theMasteryStars);
int GetInstantExplosionDamage(int theBaseDamage, int theMasteryStars);
int GetPlantLevelUpHealPercent(int theNewLevel);

// Role-aware v2.0 multipliers (single-pass ownership; NEVER double-multiply!).
float GetPlantDamageMultForSeed(SeedType theSeedType, int theLevel, PlantFusionType theFusion = PlantFusionType::None);
float GetPlantIntervalMultForSeed(SeedType theSeedType, int theLevel, PlantFusionType theFusion = PlantFusionType::None);
float GetPlantMaxHealthMultForSeed(SeedType theSeedType, int theLevel, PlantFusionType theFusion = PlantFusionType::None);
int GetPlantBaseMaxHealth(SeedType theSeedType, PlantFusionType theFusion = PlantFusionType::None);
int GetSpikerockMaxHealthForLevel(int theLevel);

int GetPlantBaseAttackDamage(SeedType theSeedType);
int GetPlantEffectiveAttackDamage(SeedType theSeedType, int theLevel, int theMasteryStars, bool theLevelingActive);
float GetPlantEffectiveAttacksPerSec(SeedType theSeedType, int theLaunchRateCs, int theLevel, bool theLevelingActive);

// Role A — Attacker Sub-Class Lv.3 / Lv.5 Trait Getters (v2-master-balance.md §1.2)
float GetPrecisionEveryNthShotDmgMult(int theLevel); // 1.15f at Lv.3+, every 6th shot
int GetPrecisionFocusVolleyBonusDmg(SeedType theSeedType, int theLevel, bool theIsFlying); // +1 (+4 Cactus/Cattail vs flying)
int GetChillDurationCsForPlant(SeedType theSeedType, PlantFusionType theFusion, int theLevel); // 1000 or 1200
float GetSnowPeaBrittleBonusMult(int theLevel); // 1.20f at Lv.5+, every 4th chilled hit
float GetCabbageEvery4thThrowDmgMult(int theLevel); // 1.10f at Lv.3+, every 4th cabbage throw
int GetKernelButterChancePct(int theLevel, PlantFusionType theFusion = PlantFusionType::None); // 25->27 (28 CabKernel, 30 TriFrost)
float GetDirectLobArmorBonusMult(SeedType theSeedType, int theLevel); // Cabbage 1.02f / Kernel 1.03f at Lv.5+ vs intact helm
float GetMelonSplashRatio(int theLevel); // 0.33f -> 0.38f at Lv.3+
float GetMelonHeavyDirectBonusMult(int theLevel); // 1.04f at Lv.5+ vs bodyMaxHP >= 850
int GetFumeShieldBonusDmg(int theLevel); // +1 flat dmg vs shield at Lv.3+
int GetFumeExtraRangePx(int theLevel, PlantFusionType theFusion = PlantFusionType::None); // +40px at Lv.5+
float GetGloomFinaleBonusMult(int theLevel); // 1.04f at Lv.5+, 4th tick of every 4th volley

// Role B — Sun Producer Trait Getters (v2-master-balance.md §1.3)
int GetSunProducerBonusCycle(int theLevel); // 0 (Lv.1-2), 5 (Lv.3-4), 4 (Lv.5)
int GetSunProducerBonusAmount(SeedType theSeedType); // +15 Sunflower/Sun-shroom, +25 TwinSunflower
float GetSunShroomMatureMult(int theLevel); // 0.85f at Lv.3+

// Role C — Defensive Wall Trait Getters (v2-master-balance.md §1.4)
int GetWallThornsDps(SeedType theSeedType, int theLevel); // 6 (walls Lv.3+), 12 (Torchwood Lv.5+)
int GetWallRegenPerSec(SeedType theSeedType, int theLevel); // 12 (walls Lv.5+), 10 (Plantern Lv.5+ fog), 5 (Carrier Lv.3+ alone)
int GetWallRegenDelayCs(); // 500 cs (5.0s OOC)
int GetSunPumpkinPassiveRegenPerSec(int theLevel); // 10 HP/s (Lv.1-4), 18 HP/s (Lv.5)
int GetSunPumpkinDropSelfHeal(int theLevel); // +200 HP (Lv.1-2), +300 HP (Lv.3-5)
int GetSunPumpkinDropInnerHeal(int theLevel); // +100 HP (Lv.1-2), +150 HP (Lv.3-5)
int GetSunPumpkinBonusSunCycle(int theLevel); // 0 (Lv.1-4), 3 (Lv.5: extra +25 sun every 3rd drop)
int GetGarlicSlowDurationCs(int theLevel); // 150 cs at Lv.3+
float GetGarlicSlowFactor(); // 0.75f
int GetGarlicBiteDamage(int theLevel); // 10 flat dmg at Lv.5+

// Role D — Support / Trap / Close-Range Trait Getters (v2-master-balance.md §1.5)
float GetChomperChewTimeMult(int theLevel); // { 1.00, 0.94, 0.88, 0.82, 0.76 }
int GetChomperGargBiteDamage(int theLevel); // { 40, 44, 48, 52, 58 } (base before Lv.3 bonus)
int GetChomperHeavyBiteBonus(int theLevel); // +12 flat dmg at Lv.3+
float GetChomperQuickGulpMult(int theLevel); // 0.80f at Lv.5+ vs baseHP <= 300
int GetSpikeArmorBarbBonus(int theLevel); // +1 flat dmg at Lv.3+ vs armored/heavy
int GetSpikeSnagSlowDurationCs(int theLevel); // 150 cs at Lv.5+
float GetSpikeSnagSlowFactor(); // 0.80f
int GetSpikerockRegrowIntervalCs(int theLevel); // 4500 cs at Lv.5+
float GetTorchwoodSplashRatio(int theLevel); // 0.33f -> 0.42f at Lv.3+
float GetMagnetRechargeMult(int theLevel); // { 1.00, 0.94, 0.88, 0.83, 0.78 }
int GetMagnetPullShockDamage(int theLevel); // 25 flat dmg at Lv.3+
int GetMagnetExtraRadiusPx(int theLevel); // +40 px at Lv.5+
float GetGoldMagnetSweepCdMult(int theLevel); // { 1.00, 0.94, 0.88, 0.82, 0.76 }
float GetGoldMagnetCoinSpeedMult(int theLevel); // 1.20f at Lv.3+
int GetGoldMagnetMaxCoins(int theLevel); // 5 -> 6 at Lv.5+
int GetMarigoldGoldChancePct(int theLevel); // 10 -> 16 at Lv.3+
int GetMarigoldBonusSilverCycle(int theLevel); // 0 -> 6 at Lv.5+
int GetUmbrellaDeflectHeal(int theLevel); // +15 HP at Lv.3+
int GetUmbrellaBounceDamage(int theLevel); // 40 flat dmg at Lv.5+
int GetPlanternExtraFogPx(int theLevel); // +40 px at Lv.3+
float GetCarrierChewTakenMult(int theLevel); // 1.00f -> 0.80f at Lv.5+

// ============================================================================
// v2.0 Clean-Room Fusion Metadata & Strict 1-Recipe-1-Identity API
// ============================================================================

struct V2FusionMeta
{
	PlantFusionType mType;
	SeedType mHostSeed;
	PlantFusionType mHostFusion;      // None for T1, FUSION_V2_CAB_KERNEL for Tri-Frost Pult
	SeedType mCatalystSeed;
	SeedType mEffectiveBaseSeed;      // Closest vanilla seed for animation/ground/sound fallback
	int mCardCost;                    // Catalyst seed Sun cost
	int mExtraSunSurcharge;           // Additional Sun charged on fuse (300 for Tri-Frost, 0 others)
	int mTotalSunCost;                // Full cumulative investment (150 / 300 / 325 / 200 / 700)
	int mCatalystRechargeCs;          // 5000 (very slow) or 750 (fast)
	int mBaseHp;                      // 300 (40..43), 360 (44)
	int mBaseLaunchRateCs;            // 150 / 190 / 200 / 290 / 290
	int mPrimaryBaseDmg;              // 20 / 24 / 22 / 40 / 80
	int mSecondaryBaseDmg;            // 0 / 0 / 20 (butter) / 20 (kernel) / 40 (frost cabbage)
	int mTertiaryBaseDmg;             // 0 / 0 / 0 / 40 (butter) / 20 (kernel)
	int mHitsPerVolley;               // 1 / 4 / 4 / 2 / 3
	int mSplashBaseDmg;               // 0 / 0 / 0 / 0 / 26
	bool mIsNocturnal;                // true for 40..42 (sleeps by day, night Almanac ground)
	bool mPiercesShields;             // true for 40..42
	float mBaseRangeTiles;            // 4.0f (40), 1.5f (41..42 3x3), 9.0f (43..44 full lane)
	// Unified anti-stunlock Frost & Butter CC parameters (immune duration starts AFTER freeze/stun expires!)
	int mFrostPerHit;                 // 10 (40), 5 (41), 0 (42..43), 15 (44 icy melon)
	int mFrostPerHitLv3Bonus;         // +2 (40), +1 (41), 0 (42..43), +10 (44)
	int mFreezeDurationCs;            // 250 (40), 350 (41), 0 (42..43), 300 (44)
	int mFreezeImmuneCs;              // 600 after thaw (40), 700 after thaw (41), 0 (42..43), 650 after thaw (44)
	int mButterVolleyInterval;        // 3 (42), 0 otherwise
	int mButterTargetCount;           // 3 (42 Lv.1-2; Lv.3+ coats ALL in 3x3), 0 otherwise
	int mButterStunNormalCs;          // 250 (42), 400 (43..44 vanilla single-target)
	int mButterStunHeavyCs;           // 150 (42 vs Garg/Giga/Zomboni)
	int mButterImmuneNormalCs;        // 350 after stun (42)
	int mButterImmuneHeavyCs;         // 550 after stun (42)
	int mButterChanceBasePct;         // 25 (43..44), 0 otherwise
	int mButterChanceLv3Pct;          // 28 (43), 30 (44), 0 otherwise
	float mFrozenBonusDmgMult;        // 1.15f (41 at Lv.5), 1.0f otherwise
	float mButteredBonusDmgMult;      // 1.12f (42 at Lv.5), 1.0f otherwise
	int mBonusActionIntervalLv5;      // 8 (43 bonus kernel), 4 (44 mini frost cabbage splash), 0 others
	// Almanac preview centering offsets (docs/design/v2-almanac-and-fusions.md §4.1)
	int mAlmanacOffsetX;
	int mAlmanacOffsetY;
	// Clean-room overlay asset filenames inside assets/fusions/
	const char* mSpriteFile;
	const char* mCardFile;
	// Bilingual strings (UTF-8)
	const char* mNameZh;
	const char* mNameEn;
	const char* mShortNameZh;
	const char* mShortNameEn;
	const char* mBadgeZh;
	const char* mBadgeEn;
	const char* mRecipeZh;
	const char* mRecipeEn;
	const char* mRoleZh;
	const char* mRoleEn;
	const char* mDescZh;
	const char* mDescEn;
	const char* mFlavorZh;
	const char* mFlavorEn;
	const char* mTrait3NameZh;
	const char* mTrait3NameEn;
	const char* mTrait3DescZh;
	const char* mTrait3DescEn;
	const char* mTrait5NameZh;
	const char* mTrait5NameEn;
	const char* mTrait5DescZh;
	const char* mTrait5DescEn;
	const char* mNoteZh;
	const char* mNoteEn;
	Sexy::Color mTintColor;
	Sexy::Color mBadgeBgColor;
};

// Strict canonical 1-Recipe-1-Identity matcher (caller resolves SEED_IMITATER first).
PlantFusionType FindV2FusionMatch(
	SeedType theHostSeed,
	PlantFusionType theHostFusion,
	SeedType theCatalystSeed,
	int& outExtraSunCost);
const V2FusionMeta* GetV2FusionMeta(PlantFusionType theFusion);
const V2FusionMeta* GetV2FusionMetaByIndex(int theIndex); // 0..V2_FUSION_COUNT-1
bool CanSeedParticipateInV2Fusion(SeedType theSeedType);

// Dynamic single-source Almanac Growth tab formatters (closed with {NORMAL} on every line).
// Plant: strictly <= 10 lines; Zombie: strictly <= 8 lines.
std::string GetPlantAlmanacGrowthText(SeedType theSeedType, bool theIsChinese);
std::string GetV2FusionAlmanacGrowthText(PlantFusionType theFusion, bool theIsChinese);
std::string GetZombieAlmanacGrowthText(ZombieType theZombieType, bool theIsChinese);

// ============================================================================
// Symmetrical Zombie Lv.1-5 Growth & Archetype Traits (ZERO % Max-HP Caps!)
// ============================================================================

enum class ZombieGrowthFamily : uint8_t
{
	WALKER = 0,
	ARMORED = 1,
	SPRINTER = 2,
	DISRUPTOR = 3,
	HEAVY = 4,
	BOSS_LOCKED = 5
};

ZombieGrowthFamily GetZombieGrowthFamily(ZombieType theZombieType);
int GetZombieMaxAllowedLevel(ZombieType theZombieType); // Boss=1, Yeti=3, others=5
bool IsZombieImmuneToLeveling(ZombieType theZombieType);

// Exact symmetrical additive curves (v2-master-balance.md §2.1).
float GetZombieBodyHealthMult(int theLevel);
float GetZombieArmorHealthMult(int theLevel);
float GetZombieHealthMult(int theLevel); // Alias of GetZombieBodyHealthMult
float GetZombieBiteDamageMult(int theLevel);
float GetZombieSpeedMult(int theLevel);

// Base vanilla HP table (matching src/Lawn/Zombie.cpp verbatim, for Almanac & sim parity).
int GetZombieBaseBodyHealth(ZombieType theZombieType);
int GetZombieBaseArmorHealth(ZombieType theZombieType);
bool ZombieArmorIsShield(ZombieType theZombieType);

// Spawn level selector (deterministic: uses Sexy::Rand(100) if theRngRoll0To99 < 0).
int ComputeZombieSpawnLevel(
	GameMode theMode,
	int theLevel,
	int theWave,
	int theTotalWaves,
	int theEndlessFlags);
int ComputeZombieSpawnBaseLevel(
	GameMode theMode,
	int theAdventureLevel,
	int theSurvivalStage,
	int theCurrentWave,
	int theNumWaves,
	bool theIsFlagWave,
	bool theIsEliteLeader,
	int theRngRoll0To99);
int GetFlagWaveEliteCount(GameMode theMode, int theAdventureLevel, int theSurvivalStage);

// Numeric trait getters for Zombie.cpp (Lv.3 & Lv.5 restrained archetype perks).
float GetZombieChillSpeedFactor(ZombieType theZombieType, int theLevel); // 0.40 -> 0.45 Walker Lv3 / 0.48 Vehicle Lv5
float GetZombieFlagAuraSpeedMult(int theLevel); // 1.06f at Lv.3+ within 1 tile
float GetZombieArmoredDirectDmgTakenMult(ZombieType theZombieType, int theLevel, bool theHasIntactArmor); // 0.92f Lv.3+
float GetZombieScreenDoorSplashBleedMult(int theLevel); // 0.85f Lv.5+
int GetZombieArmorBreakLungeCs(int theLevel); // 150 cs Lv.5+
float GetZombieArmorBreakLungeSpeedMult(int theLevel); // 1.12f Lv.5+
int GetZombieLastBiteHasteCs(int theLevel); // 150 cs Lv.5+
float GetZombieLastBiteChewMult(int theLevel); // 1.10f Lv.5+
float GetZombieVaultSpeedMult(int theLevel); // 1.10f Lv.3+ (Pole/Dolphin/Pogo)
float GetZombieNewspaperEnrageSpeedMult(int theLevel); // 1.08f Lv.3+
int GetZombieNewspaperCcImmuneCs(int theLevel); // 100 cs Lv.5+
int GetZombieIceTrailExtraCs(int theLevel); // +500 cs Lv.3+ (Zomboni/Bobsled)
int GetZombiePostVaultBonusBites(int theLevel); // 2 bites Lv.5+
float GetZombiePostVaultBiteMult(int theLevel); // 1.15f Lv.5+
float GetZombieDisruptorSpeedMult(ZombieType theZombieType, int theLevel); // 1.08-1.10x Lv.3+
int GetZombieJackBlastRadiusPx(int theLevel); // 90 -> 99 px Lv.3+
int GetZombieCatapultExtraBalls(int theLevel); // 0 -> +2 balls Lv.5+
float GetZombieDancerSummonCdMult(int theLevel); // 0.85f Lv.3+
float GetZombieBackupBonusHpMult(int theDancerLevel); // 1.10f Lv.5+
float GetZombieBungeeDescendDmgTakenMult(int theLevel); // 0.90f Lv.5+
float GetZombieDiggerSurfaceChewMult(int theLevel); // 1.20f for 3s Lv.5+
int GetZombieDiggerSurfaceChewCs(int theLevel); // 300 cs Lv.5+
float GetZombieHeavySlamWindupMult(int theLevel); // 0.90f Lv.3+
float GetZombieHeavyEnrageHpThreshold(); // 0.35f
float GetZombieHeavyEnrageSpeedMult(int theLevel); // 1.10f Lv.5+

std::string GetZombieTraitSummary(ZombieType theZombieType, int theLevel, bool theIsChinese);
std::string GetZombieHoverTooltip(ZombieType theZombieType, int theLevel, bool theIsChinese);

// ============================================================================
// XP Calculation Helpers
// ============================================================================

int ComputeDamageXp(int theActualDamage, int& ioDamageAccum);
int ComputeDamageXpWithScale(int theActualDamage, bool theIsSecondarySplashOrPierce, int& ioDamageAccum);
int GetZombieKillBonusXp(ZombieType theZombieType, int theZombieValue);
int GetInstantAllyXpBurst(SeedType theSeedType);

// ============================================================================
// Visual Palette, Floating Text & Bilingual (CN/EN) Label Helpers
// ============================================================================

struct FloatingLevelText
{
	float mX = 0.0f;
	float mY = 0.0f;
	float mVelY = -0.35f;
	int mAge = 0;
	int mDuration = 85;
	uint32_t mColorRgba = 0xFFFFE66DU; // Packed 0xAARRGGBB (Sexy::Color::ToInt() layout).
	std::string mText;
};

Sexy::Color GetLevelBadgeColor(int theLevel, bool theIsZombie);
Sexy::Color GetLevelBadgeBorderColor(int theLevel, bool theIsZombie);

bool IsChineseLocaleActive();
std::string GetOptionsLevelSystemLabel();
std::string GetOptionsShowStatsLabel();
std::string GetOptionsAutoCollectSunLabel();
std::string GetOptionsZenResonanceLabel();
std::string GetLevelUpPopupText(bool theIsZombie);
std::string GetPlantPerkSummary(SeedType theSeedType, int theLevel, int theMasteryStars);
std::string GetPlantPerkSummary(SeedType theSeedType, int theLevel, PlantFusionType theFusion);
std::string GetZombiePerkSummary(int theLevel);
std::string GetMasterySummaryText(SeedType theSeedType, int theMasteryXp);

// ============================================================================
// Legacy SaveGame / FusionRig Compatibility Contracts (v1 Disabled -> No-Ops)
// ============================================================================

// Serialized by numeric value inside .v4 SAVE4_CHUNK_LEVELING Tag 8. NEVER renumber!
enum class ProjectileFusionEffect : uint8_t
{
	None = 0,
	SunPea = 1,
	ArmorPeaKnockback = 2,
	FrostFlameShock = 3,
	TwinFrost = 4,
	CherrySplash = 5,
	MagmaMelon = 6,
	FrostFlameChill = 7,
	BlueFrostfire = 8,
	UltimateBlueGatling = 9,
	UltimateFrostfireTri = 10,
	UltimateFrostfireMelon = 11,
	UltimateSolarCannon = 12,
	ApexOmniBolt = 13,
	ApexAstralComet = 14,
	ApexAbyssalSpore = 15,
	Count = 16
};

inline constexpr uint32_t LEVELING_MAX_PROJECTILE_FUSION_EFFECT = 15U;
static_assert(static_cast<uint32_t>(ProjectileFusionEffect::Count) == LEVELING_MAX_PROJECTILE_FUSION_EFFECT + 1U);

enum class FusionTier : uint8_t
{
	None = 0,
	Tier1 = 1,
	Tier2Ultimate = 2,
	Tier3Apex = 3
};

enum class EvolutionCheckStatus : uint8_t
{
	NoRecipe = 0,
	Ready = 1,
	NeedLevel3 = 2,
	NeedSun = 3,
	InvalidTerrain = 4,
	NeedLevel4 = 5
};

enum class DifficultyTier : uint8_t
{
	Standard = 0,
	Hard = 1,
	Inferno = 2,
	Count = 3
};

enum class MutantZombieType : uint8_t
{
	None = 0,
	FrostplateElite = 1,
	BlackFootballVanguard = 2,
	BerserkFlagBearer = 3,
	MechaSummonerLord = 4,
	AdaptiveOverlordBoss = 5,
	ShadowPhantomRider = 6,
	SiegeDemolisher = 7,
	Count = 8
};

enum class RelicArchetype : uint8_t
{
	Frostfire = 0,
	Fortress = 1,
	SolarHero = 2,
	BilateralPact = 3,
	Count = 4
};

enum class RoguelikeRelicId : uint8_t
{
	None = 0,
	CryoChain = 1,
	BlueFlameOverload = 2,
	PermafrostMark = 3,
	ThornVampirism = 4,
	MagnetPulseGrid = 5,
	UnbreakableWill = 6,
	SolarDynamo = 7,
	LordAscension = 8,
	EvolutionSubsidy = 9,
	BloodMoonPact = 10,
	EliteHunterBounty = 11,
	GlassCannonSurge = 12,
	Count = 13
};

enum class SynergyBondId : uint8_t
{
	FrostfireBond = 0,
	SolarAegisBond = 1,
	ShadowDevourBond = 2,
	ArtilleryBond = 3,
	Count = 4
};

enum class RelicDuoId : uint8_t
{
	FrostfireSuperconduct = 0,
	ThornAegisReprisal = 1,
	SolarSovereignty = 2,
	MagnetOverclock = 3,
	PermafrostBloodmoon = 4,
	AlchemistBounty = 5,
	Count = 6
};

enum class PlantSpecBranch : uint8_t
{
	None = 0,
	BranchA = 1,
	BranchB = 2
};

enum class SkillComboId : uint8_t
{
	None = 0,
	GlacialSunburst = 1,
	SolarFrenzy = 2,
	FrostOverdrive = 3,
	SovereignAscent = 4,
	ImperialFreeze = 5,
	ApexBarrage = 6
};

enum class TacticalSkillId : int32_t
{
	SunSurge = 0,
	AbsoluteZero = 1,
	Overdrive = 2,
	CrownHero = 3,
	Count = 4
};

enum class HeroPlantRole : int32_t
{
	Attacker = 0,
	Producer = 1,
	Tank = 2
};

inline constexpr int MAX_ACTIVE_RELICS = 6;
inline constexpr int RELIC_DRAFT_CHOICES = 3;
inline constexpr uint32_t MAX_ROGUELIKE_RELIC_ID = 12U;
inline constexpr uint32_t RELIC_VALID_MASK = 0x00001FFEu;
inline constexpr int SYNERGY_BOND_COUNT = 4;
inline constexpr int RELIC_DUO_COUNT = 6;
inline constexpr uint32_t MAX_PLANT_SPEC_BRANCH = 2U;
inline constexpr uint32_t LEVELING_PLANT_SPEC_RECORD_SIZE = 8U;
inline constexpr uint32_t LEVELING_BOSS_RAID_STATE_SIZE = 48U;
inline constexpr uint32_t LEVELING_ZEN_DEFENSE_HEADER_SIZE = 24U;
inline constexpr uint32_t LEVELING_ZEN_DEFENSE_POT_RECORD_SIZE = 4U;
inline constexpr int SKILL_COUNT = 4;
inline constexpr int MAX_TACTICAL_ENERGY = 150;
inline constexpr int TIER1_FUSION_COUNT = 13;
inline constexpr int TIER2_EVOLUTION_COUNT = 8;
inline constexpr int TIER3_APEX_COUNT = 6;
static_assert(static_cast<uint32_t>(RoguelikeRelicId::Count) == MAX_ROGUELIKE_RELIC_ID + 1U);
static_assert(static_cast<int>(SynergyBondId::Count) == SYNERGY_BOND_COUNT);
static_assert(static_cast<int>(RelicDuoId::Count) == RELIC_DUO_COUNT);
static_assert(static_cast<int>(TacticalSkillId::Count) == SKILL_COUNT);

struct M7BoardState
{
	uint32_t mAcquiredRelicMask = 0U;
	uint32_t mPendingOfferCount = 0U;
	uint32_t mPendingOfferIds[RELIC_DRAFT_CHOICES] = { 0U, 0U, 0U };
	int32_t mLastDraftFlagWave = -1;
	int32_t mSolarDynamoSunAccum = 0;
};

struct M8BossRaidState
{
	uint32_t mRaidActive = 0U;
	uint8_t mRaidPhase = 0U;
	uint8_t mRaidFlags = 0U;
	uint8_t mReserved0 = 0U;
	uint8_t mReserved1 = 0U;
	int32_t mExposedTimer = 0;
	int32_t mEnrageTimer = 0;
	int32_t mSlamCooldown = 0;
	int32_t mSummonCooldown = 0;
	int32_t mPhaseBreakCount = 0;
	int32_t mBossMaxHpCap = 0;
	int32_t mReserved2 = 0;
	int32_t mReserved3 = 0;
	int32_t mReserved4 = 0;
	int32_t mReserved5 = 0;
};
static_assert(sizeof(M8BossRaidState) == LEVELING_BOSS_RAID_STATE_SIZE);

struct M8ZenDefenseState
{
	uint8_t mGardenDefenseActive = 0U;
	uint8_t mGardenDefenseWave = 0U;
	uint8_t mGardenDefenseDiff = 0U;
	uint8_t mHarmonyTier = 0U;
	uint8_t mStartingEnBonus = 0U;
	uint8_t mBlessingAvail = 0U;
	uint8_t mStartingSunBonus = 0U;
	uint8_t mResonanceHpPct = 0U;
	uint32_t mTrophyEarnedRunMask = 0U;
	uint32_t mReserved0 = 0U;
	uint32_t mReserved1 = 0U;
	uint32_t mReserved2 = 0U;
	std::vector<uint32_t> mPotIds;
};

struct FusionVariantInfo
{
	PlantFusionType mFusion;
	SeedType mHostSeed;
	SeedType mPartnerSeed;
	PlantFusionType mParentTier1;
	int mVisualSlot;
	bool mIsUltimate;
	int mSunSurcharge;
	int mBaseHpOverride;
	bool mHeavyArmorVariant;
};

struct EvolutionCodexInfo
{
	PlantFusionType mTargetUltimate;
	PlantFusionType mParentTier1;
	SeedType mCatalystSeed;
	SeedType mResultHost;
	int mSunSurcharge;
};

struct FusionCodexInfo
{
	PlantFusionType mType;
	SeedType mSeedA;
	SeedType mSeedB;
	SeedType mResultHost;
};

struct TacticalSkillDef
{
	TacticalSkillId mId;
	int mCost;
	int mCooldownCs;
	Sexy::Color mAccentColor;
};

// Legacy fusion/evolution helpers (1..35 disabled — return safe no-ops / PlantFusionType::None).
FusionTier GetFusionTier(PlantFusionType theFusion);
bool IsUltimateFusion(PlantFusionType theFusion);
bool IsApexFusion(PlantFusionType theFusion);
PlantFusionType FindPlantEvolution(
	PlantFusionType theExistingFusion,
	SeedType theExistingHost,
	SeedType theIncomingSeed,
	SeedType* outResultHost = nullptr,
	int* outSunSurcharge = nullptr);
EvolutionCheckStatus EvaluateEvolutionEligibility(
	PlantFusionType theExistingFusion,
	SeedType theExistingHost,
	int theExistingLevel,
	SeedType theIncomingSeed,
	int theCurrentSun,
	bool theWaiveSunSurcharge,
	PlantFusionType* outResult = nullptr,
	SeedType* outResultHost = nullptr,
	int* outSunSurcharge = nullptr,
	bool theIsGroundTile = true,
	uint32_t theRelicMask = 0U);
int GetEvolutionRecipeCount();
EvolutionCodexInfo GetEvolutionCodexInfo(int theIndex);
bool CanSeedActAsEvolutionCatalyst(SeedType theSeedType);
std::string GetEvolutionHintText(EvolutionCheckStatus theStatus, int theMissingSun = 0);
std::string GetEvolutionPreviewPrompt(PlantFusionType theFusion);
std::string GetEvolutionPopupText(PlantFusionType theFusion);

PlantFusionType FindPlantFusion(SeedType theExisting, SeedType theIncoming, SeedType* outResultHost = nullptr);
bool CanSeedParticipateInAnyFusion(SeedType theSeedType);
int GetFusionRecipeCount();
FusionCodexInfo GetFusionCodexInfo(int theIndex);
int GetFusionVariantCount();
FusionVariantInfo GetFusionVariantInfo(int theIndex);
std::string GetFusionVariantDisplayName(int theIndex);
std::string GetFusionVariantCardLabel(int theIndex);
std::string GetFusionVariantRecipeText(int theIndex);
std::string GetFusionVariantEffectText(int theIndex);
int GetApexVariantCount();
FusionVariantInfo GetApexVariantInfo(int theApexIdx);
FusionVariantInfo GetApexInfo(int theApexIdx);
std::string GetApexVariantDisplayName(int theApexIdx);
std::string GetApexVariantCardLabel(int theApexIdx);
std::string GetApexVariantRecipeText(int theApexIdx);
std::string GetApexVariantEffectText(int theApexIdx);
int GetFusionVisualSlot(
	PlantFusionType theFusion,
	SeedType theHostSeed,
	SeedType thePartnerSeed,
	bool theHeavyArmorVariant = false);
std::string GetFusionRecipeCodexLine(int theIndex);
std::string GetFusionShortParentsLabel(PlantFusionType theFusion);
std::string GetFusionShortEffectLabel(PlantFusionType theFusion);

int GetFusionBaseMaxHealthOverride(PlantFusionType theFusion);
float GetFusionDamageMult(PlantFusionType theFusion);
int GetPlantEffectiveAttackDamage(
	SeedType theSeedType,
	int theLevel,
	int theMasteryStars,
	bool theLevelingActive,
	PlantFusionType theFusion);
int GetPlantEffectiveAttackDamage(
	SeedType theSeedType,
	int theLevel,
	int theMasteryStars,
	bool theLevelingActive,
	PlantFusionType theFusion,
	bool theIsHero);

// Fusion UI display helpers (active for FUSION_V2_* 40..44; empty/default for legacy 1..35).
std::string GetFusionDisplayName(PlantFusionType theFusion);
std::string GetFusionBadgeTag(PlantFusionType theFusion);
std::string GetFusionPreviewPrompt(PlantFusionType theFusion);
std::string GetFusionPopupText(PlantFusionType theFusion);
std::string GetFusionSummaryText(PlantFusionType theFusion);
std::string GetFusionBreakthroughSummary(PlantFusionType theFusion, int theLevel);
Sexy::Color GetFusionTintColor(PlantFusionType theFusion);
Sexy::Color GetFusionBadgeBgColor(PlantFusionType theFusion);

// Disabled v1 skill/hero helpers (retained strictly as link-safe no-ops).
const TacticalSkillDef& GetTacticalSkillDef(TacticalSkillId theSkillId);
std::string GetTacticalSkillShortName(TacticalSkillId theSkillId);
std::string GetTacticalSkillName(TacticalSkillId theSkillId);
std::string GetTacticalSkillDesc(TacticalSkillId theSkillId);
std::string GetTacticalSkillTooltip(TacticalSkillId theSkillId);
bool CanPlantBecomeHero(SeedType theSeedType);
bool CanZombieBeBossHero(ZombieType theType);
int GetCodexGuideLineCount();
std::string GetCodexGuideLine(int theIndex);

} // namespace LevelingSystem

#endif // PVZP_LAWN_SYSTEM_LEVELINGSYSTEM_H
