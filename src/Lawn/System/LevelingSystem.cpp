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

#include "LevelingSystem.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <format>
#include <string_view>
#include "../../PvzpLib/PvzpStringFile.h"
#include "../../SexyAppFramework/Common.h"
#include "../../SexyAppFramework/SexyAppBase.h"

namespace LevelingSystem
{
namespace
{

// ============================================================================
// Authoritative v2.0 Additive Multiplier Curves (v2-master-balance.md)
// ============================================================================

constexpr std::array<int, MAX_ENTITY_LEVEL> kPlantLevelUpHealPct = { 0, 15, 20, 20, 25 };

// Role A: Attackers (Shooters / Lobbers / Piercing Spray / Homing / 5 v2 Fusions)
constexpr std::array<float, MAX_ENTITY_LEVEL> kAttackerDmgMult = { 1.00f, 1.05f, 1.10f, 1.15f, 1.20f };
constexpr std::array<float, MAX_ENTITY_LEVEL> kAttackerIntMult = { 1.00f, 0.96f, 0.92f, 0.88f, 0.85f };
constexpr std::array<float, MAX_ENTITY_LEVEL> kAttackerHpMult  = { 1.00f, 1.05f, 1.10f, 1.16f, 1.22f };

// Role B: Sun Producers (+ Marigold coin interval)
constexpr std::array<float, MAX_ENTITY_LEVEL> kSunIntMult = { 1.00f, 0.95f, 0.91f, 0.87f, 0.84f };
constexpr std::array<float, MAX_ENTITY_LEVEL> kSunHpMult  = { 1.00f, 1.08f, 1.16f, 1.24f, 1.32f };

// Role C: Defensive Walls (+ Torchwood / Umbrella / Plantern HP)
constexpr std::array<float, MAX_ENTITY_LEVEL> kWallHpMult = { 1.00f, 1.12f, 1.25f, 1.40f, 1.55f };

// Role D: Support / Trap / Close-Range specific curves
constexpr std::array<float, MAX_ENTITY_LEVEL> kChomperChewMult   = { 1.00f, 0.94f, 0.88f, 0.82f, 0.76f };
constexpr std::array<float, MAX_ENTITY_LEVEL> kChomperHpMult     = { 1.00f, 1.10f, 1.20f, 1.32f, 1.45f };
constexpr std::array<int, MAX_ENTITY_LEVEL>   kChomperGargBite   = { 40, 44, 48, 52, 58 };
constexpr std::array<int, MAX_ENTITY_LEVEL>   kSpikerockMaxHp    = { 450, 450, 500, 500, 550 };
constexpr std::array<float, MAX_ENTITY_LEVEL> kMagnetCdMult      = { 1.00f, 0.94f, 0.88f, 0.83f, 0.78f };
constexpr std::array<float, MAX_ENTITY_LEVEL> kGoldMagnetCdMult  = { 1.00f, 0.94f, 0.88f, 0.82f, 0.76f };

// Symmetrical Zombie Lv.1..5 Curves (v2-master-balance.md §2.1 — ZERO % max-HP caps!)
constexpr std::array<float, MAX_ENTITY_LEVEL> kZombieBodyHpMult  = { 1.00f, 1.10f, 1.22f, 1.35f, 1.46f };
constexpr std::array<float, MAX_ENTITY_LEVEL> kZombieArmorHpMult = { 1.00f, 1.10f, 1.20f, 1.32f, 1.45f };
constexpr std::array<float, MAX_ENTITY_LEVEL> kZombieChewDpsMult = { 1.00f, 1.06f, 1.12f, 1.18f, 1.24f };
constexpr std::array<float, MAX_ENTITY_LEVEL> kZombieSpeedMult   = { 1.00f, 1.02f, 1.04f, 1.06f, 1.08f };

// ============================================================================
// Single-Source 5 v2.0 Clean-Room Fusion Master Table (40..44)
// ============================================================================

constexpr std::array<V2FusionMeta, V2_FUSION_COUNT> kV2Fusions = { {
	// 40: Ice Fume-shroom (Fume-shroom + Ice-shroom)
	{
		PlantFusionType::FUSION_V2_ICE_FUME,
		SEED_FUMESHROOM, PlantFusionType::None, SEED_ICESHROOM, SEED_FUMESHROOM,
		75, 0, 150, 5000,
		300, 150,
		30, 0, 0, 1, 0,
		true, true, 5.0f,
		10, 2, ICE_FUME_FREEZE_CS, ICE_FUME_IMMUNE_AFTER_CS,
		0, 0, 0, 0, 0, 0, 0, 0,
		1.00f, 1.00f, 0,
		0, 0,
		"v2_sprite_ice_fume.png", "v2_card_ice_fume.png",
		"寒冰大喷菇", "Ice Fume-shroom",
		"冰大喷", "Ice Fume",
		"冰喷", "IFUM",
		"大喷菇 + 冰川菇", "Fume-shroom + Ice-shroom",
		"输出·寒冰喷雾", "Offense · Frost Spray",
		"5格穿透盾牌冰雾，减速10秒并叠加霜值冻结目标。",
		"5-tile shield-piercing frost mist that chills and builds freeze.",
		"以前它喷出的只是孢子雾，现在连隔壁墓碑都结上了白霜。",
		"It used to exhale harmless spores. Now even the nearby gravestones need sweaters.",
		"霜雾渗透", "Frost Seep",
		"每击霜值10→12(9击冻结)", "Frost +2/hit (10→12, 9-hit freeze)",
		"极寒穿透", "Deep Mist",
		"射程5→5.5格，减速10→12秒", "Range 5→5.5 tiles, chill 10→12s",
		"冰川菇落在大喷菇上拦截爆裂融合；冻后6s免再冻",
		"Ice-shroom fuses on drop; 6s freeze-immune after thaw.",
		Sexy::Color(92, 196, 242), Sexy::Color(23, 49, 79, 235)
	},
	// 41: Ice Gloom-shroom (Gloom-shroom + Ice-shroom)
	{
		PlantFusionType::FUSION_V2_ICE_GLOOM,
		SEED_GLOOMSHROOM, PlantFusionType::None, SEED_ICESHROOM, SEED_GLOOMSHROOM,
		75, 0, 300, 5000,
		300, 200,
		30, 0, 0, 4, 0,
		true, true, 1.5f,
		5, 1, ICE_GLOOM_FREEZE_CS, ICE_GLOOM_IMMUNE_AFTER_CS,
		0, 0, 0, 0, 0, 0, 0, 0,
		1.15f, 1.00f, 0,
		2, 4,
		"v2_sprite_ice_gloom.png", "v2_card_ice_gloom.png",
		"寒冰忧郁菇", "Ice Gloom-shroom",
		"冰曾", "Ice Gloom",
		"冰曾", "IGLM",
		"多嘴小蘑菇 + 冰川菇", "Gloom-shroom + Ice-shroom",
		"输出·范围寒冰雾", "Offense · AoE Frost Mist",
		"3×3四连破盾冰雾，减速10秒并快速积攒霜值冻结。",
		"3x3 4-tick shield-piercing frost mist that chills and freezes crowds.",
		"现在没人敢抱怨它喷出来的气味了——大家都忙着打喷嚏结冰呢。",
		"Nobody complains about its breath anymore—everyone is too busy sneezing ice cubes.",
		"寒雾扩域", "Frost Haze",
		"每击霜值5→6(单轮24霜)", "Frost +1/tick (24/volley)",
		"碎冰余威", "Shatter",
		"对冻结目标伤害+15%", "+15% damage vs frozen zombies",
		"唯一配方；白天需咖啡豆唤醒，冻后7s免再冻",
		"Only recipe; needs Coffee Bean by day. 7s freeze immunity.",
		Sexy::Color(70, 181, 232), Sexy::Color(22, 70, 109, 235)
	},
	// 42: Butter Gloom-shroom (Gloom-shroom + Kernel-pult)
	{
		PlantFusionType::FUSION_V2_BUTTER_GLOOM,
		SEED_GLOOMSHROOM, PlantFusionType::None, SEED_KERNELPULT, SEED_GLOOMSHROOM,
		100, 0, 325, 750,
		300, 200,
		30, 30, 0, 4, 0,
		true, true, 1.5f,
		0, 0, 0, 0,
		3, 3, BUTTER_GLOOM_STUN_NORMAL_CS, BUTTER_GLOOM_STUN_HEAVY_CS, BUTTER_GLOOM_IMMUNE_NORMAL_AFTER_CS, BUTTER_GLOOM_IMMUNE_HEAVY_AFTER_CS, 0, 0,
		1.00f, 1.12f, 0,
		2, 4,
		"v2_sprite_butter_gloom.png", "v2_card_butter_gloom.png",
		"黄油忧郁菇", "Butter Gloom-shroom",
		"黄油曾", "Butter Gloom",
		"黄油曾", "BGLM",
		"多嘴小蘑菇 + 玉米投手", "Gloom-shroom + Kernel-pult",
		"输出·范围黄油控", "Offense · AoE Butter CC",
		"3×3四连破盾雾 + 5×5索敌8向玉米环，每第3轮升级8向黄油与3×3泼溅定身。",
		"3x3 4-tick piercing mist + 5x5 8-way kernel ring; every 3rd volley fires 8-way butter + 3x3 stun.",
		"掉进黄油桶后他反而不再忧郁了——大家都很喜欢他的香甜黄油！",
		"After falling into a butter tub he stopped being gloomy—everyone loves his butter!",
		"黄油泼溅", "Full Coat",
		"第3轮黄油覆盖3×3全部", "3rd volley coats ALL in 3x3",
		"粘稠焦香", "Sticky Heat",
		"对黄油目标雾伤+12%", "+12% mist dmg vs buttered",
		"普通晕2.5s(免3.5s)；巨人/冰车1.5s(免5.5s)",
		"Stun 2.5s/3.5s imm (Garg/Zomboni 1.5s/5.5s imm).",
		Sexy::Color(245, 197, 66), Sexy::Color(62, 39, 18, 235)
	},
	// 43: Cab-Corn Pult (Cabbage-pult + Kernel-pult)
	{
		PlantFusionType::FUSION_V2_CAB_KERNEL,
		SEED_CABBAGEPULT, PlantFusionType::None, SEED_KERNELPULT, SEED_CABBAGEPULT,
		100, 0, 200, 750,
		300, 290,
		40, 20, 40, 2, 0,
		false, false, 9.0f,
		0, 0, 0, 0,
		0, 0, 400, 400, 0, 0, 25, 28,
		1.00f, 1.00f, 8,
		-4, 2,
		"v2_sprite_cab_kernel.png", "v2_card_cab_kernel.png",
		"卷玉双投", "Cab-Corn Pult",
		"卷玉双投", "Cab-Corn",
		"双投", "CBCN",
		"卷心菜投手 + 玉米投手", "Cabbage-pult + Kernel-pult",
		"输出·双发抛射", "Offense · Twin Lobber",
		"同轮连抛卷心菜与玉米粒(25%黄油)，无视盾牌。",
		"Fires both cabbage and kernel/butter (25%) per volley over shields.",
		"一只弹臂主打营养均衡，另一只专门负责把黄油扣在僵尸脸上。",
		"One sling handles balanced greens; the other handles buttering zombies.",
		"连抛稳控", "Steady Butter",
		"黄油触发率25%→28%", "Butter chance 25%→28%",
		"双倍蔬果", "Extra Kernel",
		"每8轮多投1颗玉米粒", "Every 8th volley +1 extra kernel",
		"可继续叠加西瓜升阶超级投手",
		"Can fuse with Melon-pult into Super Pult.",
		Sexy::Color(168, 198, 72), Sexy::Color(33, 61, 26, 235)
	},
	// 44: Tri-Frost Pult (Super Pult + Winter Melon, 0 surcharge — total 700 Sun)
	{
		PlantFusionType::FUSION_V2_TRIFROST_PULT,
		SEED_CABBAGEPULT, PlantFusionType::FUSION_V2_SUPER_PULT, SEED_WINTERMELON, SEED_WINTERMELON,
		200, 0, 700, 5000,
		360, 290,
		120, 48, 64, 3, 40,
		false, false, 9.0f,
		15, 10, 300, 650,
		0, 0, 250, 150, 350, 550, 25, 30,
		1.00f, 1.00f, 4,
		-10, 6,
		"v2_sprite_trifrost_pult.png", "v2_card_trifrost_pult.png",
		"寒冰超级投手", "Tri-Frost Pult",
		"三合一冰投", "Tri-Frost",
		"冰三", "TFRP",
		"超级投手 + 冰西瓜", "Super Pult + Winter Melon",
		"输出·究极寒冰投手", "Offense · Tri-Frost Lobber",
		"发射巨型寒冰瓜弹(120/溅40)，命中分裂小冰瓜(48)+冰菜(64)+冰玉/黄油(40/72)。",
		"Lobs a giant frost melon (120/spl 40) splitting into 3 icy shots (48+64+40/72).",
		"园艺学界至今争论它算三份沙拉还是一整台重型冰箱。",
		"Horticulturists still argue whether it counts as three salads or a walking fridge.",
		"极霜弹幕", "Frost Barrage",
		"母瓜霜15→25，黄油25→30%", "Mother frost 15→25, butter 25→30%",
		"冰蓝齐射", "Frost Cascade",
		"每4轮分裂冰卷心菜附24点溅射", "Every 4th split ice cabbage splashes 24",
		"由超级投手+冰西瓜升阶(总700无附加费)",
		"Upgrades from Super Pult + Winter Melon (700 total, 0 surcharge).",
		Sexy::Color(74, 180, 236), Sexy::Color(20, 52, 82, 235)
	},
	// 45: Sun Pumpkin (Pumpkin + Sunflower)
	{
		PlantFusionType::FUSION_V2_SUN_PUMPKIN,
		SEED_PUMPKINSHELL, PlantFusionType::None, SEED_SUNFLOWER, SEED_PUMPKINSHELL,
		50, 0, 175, 750,
		4000, 2400,
		25, 200, 10, 1, 0,
		false, false, 0.0f,
		0, 0, 0, 0,
		0, 0, 0, 0, 0, 0, 0, 0,
		1.00f, 1.00f, 3,
		0, 4,
		"v2_sprite_sun_pumpkin.png", "v2_card_sun_pumpkin.png",
		"阳光南瓜", "Sun Pumpkin",
		"阳光南瓜", "Sun Pumpkin",
		"阳瓜", "SPUM",
		"南瓜头 + 向日葵", "Pumpkin + Sunflower",
		"防御·产光自愈罩", "Defense · Solar Shell",
		"4000血外罩，每24秒产25阳光并自愈200血(内植+100)，持续缓回10血/秒。",
		"4000 HP shell: produces 25 Sun & heals +200 (+100 inner) per 24s, plus +10 HP/s.",
		"阳光南瓜最爱野营：既能护住里面的伙伴，还能顺手当一盏暖洋洋的小太阳。",
		"Sun Pumpkin loves camping: sturdy shelter for allies and a cozy portable sun.",
		"暖阳反刺", "Sunburst Mend",
		"产光自愈200→300(内植150)，啃咬反伤6/s", "Drop heal 200→300 (inner 150), 6/s thorns",
		"耀金庇护", "Solar Bulwark",
		"持续回血10→18/s，每3次产光多掉25阳光", "Passive regen 10→18/s, +25 Sun every 3rd drop",
		"向日葵落在南瓜头上融合(保留内植与等级)；坚果急救包修补保留融合",
		"Drop Sunflower onto Pumpkin to fuse (keeps inner plant & Lv); First Aid preserves fusion.",
		Sexy::Color(255, 214, 72), Sexy::Color(92, 62, 16, 235)
	},
	// 46: Super Pult (Cab-Corn Pult + Melon-pult, 0 surcharge — total 500 Sun)
	{
		PlantFusionType::FUSION_V2_SUPER_PULT,
		SEED_CABBAGEPULT, PlantFusionType::FUSION_V2_CAB_KERNEL, SEED_MELONPULT, SEED_MELONPULT,
		300, 0, 500, 750,
		340, 290,
		80, 32, 44, 3, 26,
		false, false, 9.0f,
		0, 0, 0, 0,
		0, 0, 250, 150, 350, 550, 25, 30,
		1.00f, 1.00f, 4,
		-10, 6,
		"v2_sprite_super_pult.png", "v2_card_super_pult.png",
		"超级投手", "Super Pult",
		"超级投手", "Super Pult",
		"超投", "SPRP",
		"卷玉双投 + 西瓜投手", "Cab-Corn Pult + Melon-pult",
		"输出·复合瓜类投手", "Offense · Super Lobber",
		"发射巨型超级瓜弹(80/溅26)，命中分裂小西瓜(32)+卷心菜(44)+玉米/黄油(28/48)。",
		"Lobs a giant super melon (80/spl 26) splitting into 3 shots (32+44+28/48).",
		"把卷心菜、玉米和西瓜揉成一颗重磅水果炸弹，再加冰西瓜就能寒冰化！",
		"Packs cabbage, corn, and melon into one heavy fruit bomb—add Winter Melon to chill it!",
		"重磅黄油", "Heavy Butter",
		"分裂黄油概率25%→30%", "Split butter chance 25%→30%",
		"丰收余震", "Harvest Splash",
		"每4轮分裂卷心菜附16点溅射", "Every 4th split cabbage splashes 16",
		"可继续叠加冰西瓜升阶寒冰超级投手(总700)",
		"Can upgrade with Winter Melon into Tri-Frost Pult (700 total).",
		Sexy::Color(116, 206, 74), Sexy::Color(28, 66, 26, 235)
	},
} };

static_assert(kV2Fusions.size() == V2_FUSION_COUNT);
static_assert(static_cast<int>(kV2Fusions[0].mType) == 40);
static_assert(static_cast<int>(kV2Fusions[6].mType) == 46);

// ============================================================================
// Internal Helpers
// ============================================================================

constexpr size_t ClampLevelIndex(int theLevel)
{
	return static_cast<size_t>(std::clamp(theLevel, 1, MAX_ENTITY_LEVEL) - 1);
}

inline int ScaleInt(int theBase, float theMult)
{
	return static_cast<int>(std::lround(static_cast<float>(theBase) * theMult));
}

constexpr bool IsSurvivalNormalMode(GameMode theMode)
{
	return theMode >= GAMEMODE_SURVIVAL_NORMAL_STAGE_1 && theMode <= GAMEMODE_SURVIVAL_NORMAL_STAGE_5;
}

constexpr bool IsSurvivalHardMode(GameMode theMode)
{
	return theMode >= GAMEMODE_SURVIVAL_HARD_STAGE_1 && theMode <= GAMEMODE_SURVIVAL_HARD_STAGE_5;
}

constexpr bool IsSurvivalEndlessMode(GameMode theMode)
{
	return theMode >= GAMEMODE_SURVIVAL_ENDLESS_STAGE_1 && theMode <= GAMEMODE_SURVIVAL_ENDLESS_STAGE_5;
}

constexpr bool IsAdventureConveyorOrBowlingStage(int theAdventureLevel)
{
	return theAdventureLevel == 5 ||
		theAdventureLevel == 10 ||
		theAdventureLevel == 20 ||
		theAdventureLevel == 30 ||
		theAdventureLevel == 40 ||
		theAdventureLevel == 50;
}

int RollLevelFromWeights(const std::array<int, MAX_ENTITY_LEVEL>& theWeights, int theRoll0To99)
{
	const int aRoll = std::clamp(theRoll0To99, 0, 99);
	int aAcc = 0;
	for (int i = 0; i < MAX_ENTITY_LEVEL; ++i)
	{
		aAcc += theWeights[static_cast<size_t>(i)];
		if (aRoll < aAcc)
			return i + 1;
	}
	return 1;
}

std::array<int, MAX_ENTITY_LEVEL> ShiftFlagBonus(std::array<int, MAX_ENTITY_LEVEL> theWeights)
{
	int aTop = MAX_ENTITY_LEVEL - 1;
	while (aTop > 0 && theWeights[static_cast<size_t>(aTop)] == 0)
	{
		--aTop;
	}
	if (aTop <= 0)
		return theWeights;

	int aShift = 10;
	for (int i = 0; i < aTop && aShift > 0; ++i)
	{
		const int aTake = std::min(theWeights[static_cast<size_t>(i)], aShift);
		theWeights[static_cast<size_t>(i)] -= aTake;
		theWeights[static_cast<size_t>(aTop)] += aTake;
		aShift -= aTake;
	}
	return theWeights;
}

int HighestUnlockedTier(const std::array<int, MAX_ENTITY_LEVEL>& theWeights)
{
	for (int i = MAX_ENTITY_LEVEL - 1; i >= 0; --i)
	{
		if (theWeights[static_cast<size_t>(i)] > 0)
			return i + 1;
	}
	return 1;
}

std::string FormatSeriesInt(int theBase, const std::array<float, MAX_ENTITY_LEVEL>& theMult)
{
	return std::format("{}/{}/{}/{}/{}",
		ScaleInt(theBase, theMult[0]),
		ScaleInt(theBase, theMult[1]),
		ScaleInt(theBase, theMult[2]),
		ScaleInt(theBase, theMult[3]),
		ScaleInt(theBase, theMult[4]));
}

std::string FormatIntervalSec(int theBaseCs, const std::array<float, MAX_ENTITY_LEVEL>& theMult)
{
	const float aS1 = static_cast<float>(std::max(10, ScaleInt(theBaseCs, theMult[0]))) / 100.0f;
	const float aS5 = static_cast<float>(std::max(10, ScaleInt(theBaseCs, theMult[4]))) / 100.0f;
	return std::format("{:.2f}→{:.2f}s", aS1, aS5);
}

int GetPlantVanillaCost(SeedType theSeedType)
{
	switch (theSeedType)
	{
	case SEED_PUFFSHROOM: return 0;
	case SEED_POTATOMINE:
	case SEED_SUNSHROOM:
	case SEED_SCAREDYSHROOM:
	case SEED_LILYPAD:
	case SEED_SEASHROOM:
	case SEED_PLANTERN:
	case SEED_FLOWERPOT: return 25;
	case SEED_SUNFLOWER:
	case SEED_WALLNUT:
	case SEED_SQUASH:
	case SEED_GARLIC:
	case SEED_MARIGOLD:
	case SEED_GOLD_MAGNET: return 50;
	case SEED_FUMESHROOM:
	case SEED_GRAVEBUSTER:
	case SEED_HYPNOSHROOM:
	case SEED_ICESHROOM:
	case SEED_INSTANT_COFFEE: return 75;
	case SEED_PEASHOOTER:
	case SEED_SPIKEWEED:
	case SEED_BLOVER:
	case SEED_MAGNETSHROOM:
	case SEED_CABBAGEPULT:
	case SEED_KERNELPULT:
	case SEED_UMBRELLA: return 100;
	case SEED_DOOMSHROOM:
	case SEED_JALAPENO:
	case SEED_CACTUS:
	case SEED_SPLITPEA:
	case SEED_STARFRUIT:
	case SEED_PUMPKINSHELL:
	case SEED_TALLNUT:
	case SEED_SPIKEROCK: return 125;
	case SEED_CHERRYBOMB:
	case SEED_CHOMPER:
	case SEED_TWINSUNFLOWER:
	case SEED_GLOOMSHROOM: return 150;
	case SEED_SNOWPEA:
	case SEED_TORCHWOOD: return 175;
	case SEED_REPEATER:
	case SEED_LEFTPEATER:
	case SEED_WINTERMELON: return 200;
	case SEED_CATTAIL: return 225;
	case SEED_GATLINGPEA: return 250;
	case SEED_MELONPULT: return 300;
	case SEED_THREEPEATER: return 325;
	case SEED_COBCANNON: return 500;
	case SEED_TANGLEKELP: return 25;
	default: return 0;
	}
}

int GetPlantVanillaLaunchRateCs(SeedType theSeedType)
{
	switch (theSeedType)
	{
	case SEED_GLOOMSHROOM: return 200;
	case SEED_CABBAGEPULT:
	case SEED_KERNELPULT:
	case SEED_MELONPULT:
	case SEED_WINTERMELON: return 300;
	case SEED_SUNFLOWER:
	case SEED_SUNSHROOM:
	case SEED_TWINSUNFLOWER:
	case SEED_MARIGOLD: return 2425; // avg RandRangeInt(2350, 2500)
	case SEED_SPIKEWEED:
	case SEED_SPIKEROCK: return 100;
	case SEED_MAGNETSHROOM: return 1500;
	case SEED_COBCANNON: return 600;
	case SEED_PEASHOOTER:
	case SEED_SNOWPEA:
	case SEED_REPEATER:
	case SEED_LEFTPEATER:
	case SEED_PUFFSHROOM:
	case SEED_FUMESHROOM:
	case SEED_SCAREDYSHROOM:
	case SEED_THREEPEATER:
	case SEED_SEASHROOM:
	case SEED_CACTUS:
	case SEED_SPLITPEA:
	case SEED_STARFRUIT:
	case SEED_GATLINGPEA:
	case SEED_CATTAIL: return 150;
	default: return 0;
	}
}

struct PlantRoleMeta
{
	const char* mRoleZh;
	const char* mRoleEn;
	const char* mTrait3Zh;
	const char* mTrait3En;
	const char* mTrait5Zh;
	const char* mTrait5En;
};

PlantRoleMeta GetPlantRoleMeta(SeedType theSeedType)
{
	const PlantGrowthSubClass aSub = GetPlantGrowthSubClass(theSeedType);
	switch (aSub)
	{
	case PlantGrowthSubClass::PrecisionShooter:
		if (theSeedType == SEED_CACTUS || theSeedType == SEED_CATTAIL)
		{
			return {
				"输出·防空射手", "Offense · Anti-Air",
				"精准破壳：每6发伤害+15%", "Armor Chip: 6th shot +15% dmg",
				"专注连射：连中3次+1(空+4)", "Focus Volley: 3rd hit +1 (fly +4)"
			};
		}
		return {
			"输出·直线射手", "Offense · Shooter",
			"精准破壳：每6发伤害+15%", "Armor Chip: 6th shot +15% dmg",
			"专注连射：连中同目标第3次+1", "Focus Volley: 3rd same-target +1"
		};
	case PlantGrowthSubClass::ChillShooter:
		return {
			"输出·寒冰射手", "Offense · Frost",
			"寒霜续航：减速10→12秒", "Deep Chill: chill 10→12s",
			"凛冬裂壳：每4发冰目标+20%", "Brittle Snap: 4th chilled +20%"
		};
	case PlantGrowthSubClass::DirectLobber:
		if (theSeedType == SEED_KERNELPULT)
		{
			return {
				"输出·直投控制", "Offense · Lobber",
				"稳投微调：黄油率25%→27%", "Steady Lob: butter 25%→27%",
				"高弧破甲：对戴头盔目标+3%", "High-Arc: +3% vs intact helm"
			};
		}
		return {
			"输出·直线投手", "Offense · Lobber",
			"稳投微调：每4发伤害+10%", "Steady Lob: 4th throw +10% dmg",
			"高弧破甲：对戴头盔目标+2%", "High-Arc: +2% vs intact helm"
		};
	case PlantGrowthSubClass::MelonLobber:
		if (theSeedType == SEED_WINTERMELON)
		{
			return {
				"输出·寒冰瓜投", "Offense · Frost Melon",
				"匀质溅射：溅射33%→38%", "Wider Splash: 33%→38% splash",
				"重瓜余震：直击重甲+4% 缓12s", "Core Crack: +4% heavy, 12s chill"
			};
		}
		return {
			"输出·范围瓜投", "Offense · Melon",
			"匀质溅射：溅射33%→38%", "Wider Splash: 33%→38% splash",
			"重瓜余震：直击巨人/车辆+4%", "Core Crack: +4% vs HP≥850"
		};
	case PlantGrowthSubClass::PiercingSpray:
		if (theSeedType == SEED_GLOOMSHROOM)
		{
			return {
				"输出·范围穿透", "Offense · AoE Spray",
				"雾幕加厚：对盾牌+1伤/击", "Dense Mist: +1 dmg vs shields",
				"余雾延长：每4轮末击+4%", "Lingering: 4th volley 4th tick +4%"
			};
		}
		return {
			"输出·穿透喷雾", "Offense · Spray",
			"雾幕加厚：对盾牌+1伤/击", "Dense Mist: +1 dmg vs shields",
			"余雾延长：射程4.0→4.5格", "Lingering: range 4.0→4.5 tiles"
		};
	case PlantGrowthSubClass::SunProducer:
		if (theSeedType == SEED_TWINSUNFLOWER)
		{
			return {
				"产能·双子阳光", "Eco · Twin Sun",
				"耀斑余辉：每5轮额外+25阳光", "Solar Spark: every 5th +25 sun",
				"光能丰沛：改为每4轮额外+25", "Radiant: every 4th +25 sun"
			};
		}
		if (theSeedType == SEED_SUNSHROOM)
		{
			return {
				"产能·夜间阳光", "Eco · Night Sun",
				"耀斑余辉：5轮+15 成长快15%", "Solar Spark: 5th +15, -15% grow",
				"光能丰沛：改为每4轮额外+15", "Radiant: every 4th +15 sun"
			};
		}
		return {
			"产能·基础阳光", "Eco · Sun Producer",
			"耀斑余辉：每5轮额外+15阳光", "Solar Spark: every 5th +15 sun",
			"光能丰沛：改为每4轮额外+15", "Radiant: every 4th +15 sun"
		};
	case PlantGrowthSubClass::DefensiveWall:
		return {
			"防御·重型壁垒", "Defense · Wall",
			"硬壳反刺：6伤/秒反伤啃咬者", "Shell Thorns: 6 dmg/s vs chewers",
			"厚壁自愈：脱战5s后12血/秒", "Slow Repair: 12 HP/s (5s OOC)"
		};
	case PlantGrowthSubClass::Garlic:
		return {
			"防御·换路驱离", "Defense · Redirect",
			"辛辣眩晕：换路缓速1.5s(0.75x)", "Pungent: 1.5s slow (0.75x)",
			"蒜汁灼口：咬后造成10点伤害", "Acrid Bite: 10 dmg on bite"
		};
	case PlantGrowthSubClass::Chomper:
		return {
			"近战·单体吞噬", "Trap · Devour",
			"强韧牙口：啃巨人/车辆+12伤", "Steel Jaw: +12 vs heavy/car",
			"快速反刍：吞基础怪咀嚼-20%", "Quick Gulp: -20% chew ≤300 HP"
		};
	case PlantGrowthSubClass::Spike:
		return {
			"陷阱·地面穿刺", "Trap · Ground Spike",
			"倒刺破甲：对甲/重型+1伤", "Armor Barb: +1 vs armor/heavy",
			"绊足荆棘：命中1.5s缓速0.8x", "Snag Thorn: 1.5s slow (0.80x)"
		};
	case PlantGrowthSubClass::Spikerock:
		return {
			"陷阱·抗碾地刺", "Trap · Spikerock",
			"倒刺破甲：对甲/重型+1伤", "Armor Barb: +1 vs armor/heavy",
			"再生棘刺：脱战45s恢复50血", "Regrow: +50 HP / 45s OOC"
		};
	case PlantGrowthSubClass::Torchwood:
		return {
			"辅助·火焰增幅", "Support · Torch",
			"炽燃余烬：火球溅射33%→42%", "Wide Ember: splash 33%→42%",
			"烈焰护盾：啃咬者受12伤/秒", "Flame Shell: 12 burn/s"
		};
	case PlantGrowthSubClass::MagnetShroom:
		return {
			"辅助·夺铁控制", "Support · Magnet",
			"强磁震荡：吸走金属造25伤害", "Pull Shock: 25 dmg on steal",
			"磁力扩域：吸附半径+0.5格", "Wide Field: +0.5 tile radius"
		};
	case PlantGrowthSubClass::GoldMagnet:
		return {
			"辅助·自动汇金", "Support · Coin",
			"加速汇金：金币飞行+20%", "Quick Pull: +20% coin speed",
			"磁容量增：单轮最多吸6枚", "Extra Slot: up to 6 coins"
		};
	case PlantGrowthSubClass::Marigold:
		return {
			"经济·产币花卉", "Eco · Coin Drop",
			"镀金花瓣：金币概率10%→16%", "Gilded: gold chance 10%→16%",
			"双辉偶滴：每6轮加掉1银币", "Bonus Silver: +1 every 6th"
		};
	case PlantGrowthSubClass::UmbrellaLeaf:
		return {
			"辅助·防空护伞", "Support · Shield",
			"弹性护伞：每次弹回自愈+15血", "Spring Heal: +15 HP/deflect",
			"回弹反击：弹回篮球反伤40", "Bounce Shot: 40 dmg return"
		};
	case PlantGrowthSubClass::Plantern:
		return {
			"辅助·驱雾照明", "Support · Light",
			"光辉延伸：照明半径+0.5格", "Bright Halo: +0.5 tile radius",
			"微光自愈：有雾时自愈10血/秒", "Dew Mend: 10 HP/s in fog"
		};
	case PlantGrowthSubClass::Carrier:
		return {
			"辅助·承托底座", "Support · Carrier",
			"稳固根基：空载受伤自愈5/秒", "Anchored: 5 HP/s when alone",
			"坚韧承托：自身受啃伤-20%", "Sturdy Base: -20% chew taken"
		};
	default:
		return {
			"一次性 / 原版锁定", "Instant / Vanilla",
			"—", "—", "—", "—"
		};
	}
}

struct ZombieAlmanacMeta
{
	const char* mFamilyZh;
	const char* mFamilyEn;
	const char* mSpeedZh;
	const char* mSpeedEn;
	const char* mTrait3Zh;
	const char* mTrait3En;
	const char* mTrait5Zh;
	const char* mTrait5En;
	const char* mCounterZh;
	const char* mCounterEn;
	const char* mAppearZh;
	const char* mAppearEn;
};

ZombieAlmanacMeta GetZombieMeta(ZombieType theZombieType)
{
	switch (theZombieType)
	{
	case ZOMBIE_FLAG:
		return {
			"标准步行族", "Walker", "较快", "Fast",
			"耐寒步行：减寒0.45x 邻+6%速", "Chill Grit: 0.45x, +6% aura",
			"顽强啃噬：断臂1.5s咬+10%", "Last Bite: 1.5s +10% chew",
			"常规输出 / 溅射 / 减速", "Any attacker / splash / chill",
			"旗帜波次 / 无尽最高Lv.5", "Flag waves / Endless max Lv.5"
		};
	case ZOMBIE_YETI:
		return {
			"标准步行族", "Walker", "标准", "Normal",
			"耐寒步行：减寒0.40→0.45x", "Chill Grit: 0.40→0.45x slow",
			"上限Lv.3（不触发Lv.5）", "Capped at Lv.3",
			"集火输出 / 黄油定身", "Burst DPS / Butter stun",
			"二周目4-10起 · 上限Lv.3", "NG+ 4-10+ · Capped Lv.3"
		};
	case ZOMBIE_IMP:
	case ZOMBIE_BACKUP_DANCER:
		return {
			"标准步行族", "Walker", "标准", "Normal",
			"耐寒步行：减寒0.40→0.45x", "Chill Grit: 0.40→0.45x slow",
			"顽强啃噬：断臂1.5s咬+10%", "Last Bite: 1.5s +10% chew",
			"溅射 / 范围寒雾 / 忧郁菇", "Splash / Frost mist / Gloom",
			"继承召唤者等级（上限Lv.5）", "Inherits summoner Lv (max 5)"
		};
	case ZOMBIE_DUCKY_TUBE:
	case ZOMBIE_SNORKEL:
	case ZOMBIE_NORMAL:
	case ZOMBIE_PEA_HEAD:
	case ZOMBIE_GATLING_HEAD:
		return {
			"标准步行族", "Walker",
			theZombieType == ZOMBIE_SNORKEL ? "标准" : "缓慢",
			theZombieType == ZOMBIE_SNORKEL ? "Normal" : "Slow",
			"耐寒步行：减寒0.40→0.45x", "Chill Grit: 0.40→0.45x slow",
			"顽强啃噬：断臂1.5s咬+10%", "Last Bite: 1.5s +10% chew",
			theZombieType == ZOMBIE_SNORKEL ? "投手 / 灰烬 / 寒雾" : "常规输出 / 溅射 / 减速",
			theZombieType == ZOMBIE_SNORKEL ? "Lobbers / Instants / Mist" : "Any attacker / splash / chill",
			"冒险1大关Lv.1 · 无尽Lv.5", "Adv W1 Lv.1 · Endless Lv.5"
		};
	case ZOMBIE_DOOR:
		return {
			"重甲坦克族", "Armored", "标准", "Normal",
			"加固护甲：甲完好减免8%直伤", "Reinforced: -8% direct dmg",
			"破甲狂奔：破甲冲刺 溅透-15%", "Shell Break: lunge, -15% splash",
			"大喷 / 忧郁 / 磁力 / 瓜类", "Fume / Gloom / Magnet / Melon",
			"冒险2-3起 · 无尽最高Lv.5", "Adv 2-3+ · Endless max Lv.5"
		};
	case ZOMBIE_TRAFFIC_CONE:
	case ZOMBIE_PAIL:
	case ZOMBIE_FOOTBALL:
	case ZOMBIE_WALLNUT_HEAD:
	case ZOMBIE_TALLNUT_HEAD:
		return {
			"重甲坦克族", "Armored",
			theZombieType == ZOMBIE_FOOTBALL ? "极快" : "标准",
			theZombieType == ZOMBIE_FOOTBALL ? "Very Fast" : "Normal",
			"加固护甲：甲完好减免8%直伤", "Reinforced: -8% direct dmg",
			"破甲狂奔：破甲1.5s+12%冲刺", "Shell Break: 1.5s +12% lunge",
			"磁力菇 / 穿透喷雾 / 瓜类", "Magnet / Pierce / Melons",
			"冒险渐升 · 无尽最高Lv.5", "Adv ramp · Endless max Lv.5"
		};
	case ZOMBIE_ZAMBONI:
	case ZOMBIE_BOBSLED:
		return {
			"冲刺载具族", "Vehicle", "快速", "Fast",
			"蓄势冲锋：冰道持续+5秒", "Sprint Surge: ice trail +5s",
			"惯性突破：减寒0.40→0.48x", "Momentum: chill 0.40→0.48x",
			"地刺 / 地刺王 / 灰烬瞬发", "Spikeweed / Spikerock / Ash",
			theZombieType == ZOMBIE_BOBSLED ? "继承领队 · 无尽最高Lv.5" : "冒险3-6起 · 无尽最高Lv.5",
			theZombieType == ZOMBIE_BOBSLED ? "Inherits lead · Max Lv.5" : "Adv 3-6+ · Endless max Lv.5"
		};
	case ZOMBIE_NEWSPAPER:
		return {
			"冲刺与载具族", "Sprinter", "快(怒)", "Fast(Mad)",
			"蓄势冲锋：狂暴移速+8%", "Sprint Surge: enraged +8% spd",
			"惯性突破：破报1秒免疫控制", "Momentum: 1s CC-imm on rip",
			"高坚果 / 穿透雾 / 冰控", "Tall-nut / Mist / Chill",
			"冒险2-1起 · 无尽最高Lv.5", "Adv 2-1+ · Endless max Lv.5"
		};
	case ZOMBIE_POLEVAULTER:
	case ZOMBIE_DOLPHIN_RIDER:
	case ZOMBIE_POGO:
		return {
			"冲刺与载具族", "Sprinter", "快速", "Fast",
			"蓄势冲锋：跳跃/奔跑+10%", "Sprint Surge: +10% vault/jump",
			"惯性突破：落地首2咬+15%", "Momentum: first 2 bites +15%",
			theZombieType == ZOMBIE_POGO ? "高坚果 / 磁力菇 / 倭瓜" : "高坚果 / 坚果诱跳 / 地刺",
			theZombieType == ZOMBIE_POGO ? "Tall-nut / Magnet / Squash" : "Tall-nut / Bait / Spikes",
			"冒险渐升 · 无尽最高Lv.5", "Adv ramp · Endless max Lv.5"
		};
	case ZOMBIE_BALLOON:
		return {
			"战术干扰族", "Disruptor", "较快", "Fast",
			"战术突袭：飞行速度+8%", "Tactical: +8% flight speed",
			"干扰强化：落地1.5s+10%速", "Disrupt+: 1.5s +10% drop spd",
			"仙人掌 / 香蒲 / 三叶草", "Cactus / Cattail / Blover",
			"飞球固定20血 · 无尽Lv.5", "Balloon fixed 20 HP · Max 5"
		};
	case ZOMBIE_DIGGER:
		return {
			"战术干扰族", "Disruptor", "较快", "Fast",
			"战术突袭：掘进速度+10%", "Tactical: +10% tunnel speed",
			"干扰强化：出土3s咬伤+20%", "Disrupt+: 3s +20% chew",
			"裂荚 / 忧郁菇 / 磁力菇", "Split Pea / Gloom / Magnet",
			"冒险4-6起 · 无尽最高Lv.5", "Adv 4-6+ · Endless max Lv.5"
		};
	case ZOMBIE_BUNGEE:
		return {
			"战术干扰族", "Disruptor", "空降", "Drop",
			"战术突袭：抓取耗时-10%", "Tactical: -10% grab time",
			"干扰强化：下降时减伤10%", "Disrupt+: -10% descend dmg",
			"叶子保护伞 / 寒冰瞬控", "Umbrella Leaf / Ice-shroom",
			"冒险5-1起 · 无尽最高Lv.5", "Adv 5-1+ · Endless max Lv.5"
		};
	case ZOMBIE_JACK_IN_THE_BOX:
		return {
			"战术干扰族", "Disruptor", "极快", "Very Fast",
			"战术突袭：爆炸半径90→99px", "Tactical: blast 90→99px",
			"干扰强化：<25%血0.8s前摇音", "Disrupt+: 0.8s low-HP cue",
			"磁力菇 / 高输出速杀", "Magnet-shroom / High DPS",
			"冒险4-1起 · 无尽最高Lv.5", "Adv 4-1+ · Endless max Lv.5"
		};
	case ZOMBIE_LADDER:
		return {
			"战术干扰族", "Disruptor", "快速", "Fast",
			"战术突袭：扛梯移速+8%", "Tactical: +8% carry speed",
			"干扰强化：爬梯获短暂+6%速", "Disrupt+: brief +6% climb",
			"磁力菇 / 大喷 / 忧郁菇", "Magnet / Fume / Gloom",
			"冒险5-3起 · 无尽最高Lv.5", "Adv 5-3+ · Endless max Lv.5"
		};
	case ZOMBIE_CATAPULT:
		return {
			"战术干扰族", "Disruptor", "缓慢", "Slow",
			"战术突袭：投石射速+10%", "Tactical: +10% fire rate",
			"干扰强化：备弹+2颗篮球", "Disrupt+: +2 basketballs",
			"叶子保护伞 / 地刺 / 灰烬", "Umbrella Leaf / Spikes / Ash",
			"冒险5-6起 · 无尽最高Lv.5", "Adv 5-6+ · Endless max Lv.5"
		};
	case ZOMBIE_DANCER:
		return {
			"战术干扰族", "Disruptor", "标准", "Normal",
			"战术突袭：召唤冷却-15%", "Tactical: -15% summon CD",
			"干扰强化：伴舞血量+10%", "Disrupt+: backups +10% HP",
			"忧郁菇 / 溅射瓜 / 寒冰菇", "Gloom / Splash / Ice-shroom",
			"冒险2-8起 · 无尽最高Lv.5", "Adv 2-8+ · Endless max Lv.5"
		};
	case ZOMBIE_GARGANTUAR:
	case ZOMBIE_REDEYE_GARGANTUAR:
		return {
			"重型巨尸族", "Heavy", "缓慢", "Slow",
			"沉重铁锤：砸击前摇快10%", "Heavy Slam: -10% wind-up",
			"巨尸狂怒：<35%血速/挥+10%", "Enrage: <35% HP +10% spd",
			"灰烬(全额1800) / 冰曾 / 刺王", "Instants(1800) / Ice / Spikerock",
			theZombieType == ZOMBIE_REDEYE_GARGANTUAR ? "无尽高压 · 无锁血" : "冒险5-8起 · 无锁血",
			theZombieType == ZOMBIE_REDEYE_GARGANTUAR ? "Endless · No dmg cap" : "Adv 5-8+ · No dmg cap"
		};
	case ZOMBIE_BOSS:
		return {
			"首领（锁定Lv.1）", "Boss (Lv.1)", "固定", "Fixed",
			"冒险5-10锁定Lv.1(40000血)", "Adv 5-10 locked Lv.1 (40k HP)",
			"无局内等级成长，无锁血上限", "No leveling, no dmg cap",
			"传送带辣椒 / 冰川菇反制", "Conveyor Jalapeno / Ice-shroom",
			"冒险5-10固定Lv.1", "Adv 5-10 fixed Lv.1"
		};
	default:
		return {
			"战术干扰族", "Disruptor", "标准", "Normal",
			"战术突袭：移速+8%", "Tactical: +8% speed",
			"干扰强化：强化突袭表现", "Disrupt+: enhanced threat",
			"针对性输出 / 瞬发", "Counter DPS / Instants",
			"特定关卡", "Special stages"
		};
	}
}

std::string MakeLine(const std::string& theBody)
{
	return theBody + "{NORMAL}\n";
}

} // namespace

// ============================================================================
// XP Threshold Helpers
// ============================================================================

int GetPlantLevelForXp(int theXp)
{
	for (int i = MAX_ENTITY_LEVEL - 1; i >= 1; --i)
	{
		if (theXp >= PLANT_LEVEL_XP_THRESHOLDS[i])
			return i + 1;
	}
	return 1;
}

int GetPlantXpForLevel(int theLevel)
{
	return PLANT_LEVEL_XP_THRESHOLDS[ClampLevelIndex(theLevel)];
}

void GetPlantXpProgress(int theXp, int& outCur, int& outNeed)
{
	const int aClampedXp = std::max(0, theXp);
	const int aLevel = GetPlantLevelForXp(aClampedXp);
	if (aLevel >= MAX_ENTITY_LEVEL)
	{
		outCur = 0;
		outNeed = 0;
		return;
	}

	const int aFloor = PLANT_LEVEL_XP_THRESHOLDS[aLevel - 1];
	const int aCeil = PLANT_LEVEL_XP_THRESHOLDS[aLevel];
	outCur = aClampedXp - aFloor;
	outNeed = aCeil - aFloor;
}

int GetMasteryStarsForXp(int theMasteryXp)
{
	for (int i = MAX_MASTERY_STARS; i >= 1; --i)
	{
		if (theMasteryXp >= MASTERY_STAR_XP_THRESHOLDS[i])
			return i;
	}
	return 0;
}

int GetMasteryXpForStars(int theStars)
{
	return MASTERY_STAR_XP_THRESHOLDS[std::clamp(theStars, 0, MAX_MASTERY_STARS)];
}

int GetMasteryStartingXp(int theStars)
{
	(void)theStars;
	return 0;
}

void GetMasteryXpProgress(int theMasteryXp, int& outCur, int& outNeed)
{
	const int aClampedXp = std::max(0, theMasteryXp);
	const int aStars = GetMasteryStarsForXp(aClampedXp);
	if (aStars >= MAX_MASTERY_STARS)
	{
		outCur = 0;
		outNeed = 0;
		return;
	}

	const int aFloor = MASTERY_STAR_XP_THRESHOLDS[aStars];
	const int aCeil = MASTERY_STAR_XP_THRESHOLDS[aStars + 1];
	outCur = aClampedXp - aFloor;
	outNeed = aCeil - aFloor;
}

// ============================================================================
// GameMode Applicability
// ============================================================================

bool IsLevelingAllowedInGameMode(GameMode theMode)
{
	if (theMode < 0 || theMode >= NUM_GAME_MODES)
		return false;

	switch (theMode)
	{
	case GAMEMODE_CHALLENGE_BEGHOULED:
	case GAMEMODE_CHALLENGE_BEGHOULED_TWIST:
	case GAMEMODE_CHALLENGE_SLOT_MACHINE:
	case GAMEMODE_CHALLENGE_ZOMBIQUARIUM:
	case GAMEMODE_CHALLENGE_WHACK_A_ZOMBIE:
	case GAMEMODE_CHALLENGE_ICE:
	case GAMEMODE_CHALLENGE_SHOVEL:
	case GAMEMODE_CHALLENGE_SQUIRREL:
	case GAMEMODE_CHALLENGE_ZEN_GARDEN:
	case GAMEMODE_TREE_OF_WISDOM:
	case GAMEMODE_SCARY_POTTER_1:
	case GAMEMODE_SCARY_POTTER_2:
	case GAMEMODE_SCARY_POTTER_3:
	case GAMEMODE_SCARY_POTTER_4:
	case GAMEMODE_SCARY_POTTER_5:
	case GAMEMODE_SCARY_POTTER_6:
	case GAMEMODE_SCARY_POTTER_7:
	case GAMEMODE_SCARY_POTTER_8:
	case GAMEMODE_SCARY_POTTER_9:
	case GAMEMODE_SCARY_POTTER_ENDLESS:
	case GAMEMODE_PUZZLE_I_ZOMBIE_1:
	case GAMEMODE_PUZZLE_I_ZOMBIE_2:
	case GAMEMODE_PUZZLE_I_ZOMBIE_3:
	case GAMEMODE_PUZZLE_I_ZOMBIE_4:
	case GAMEMODE_PUZZLE_I_ZOMBIE_5:
	case GAMEMODE_PUZZLE_I_ZOMBIE_6:
	case GAMEMODE_PUZZLE_I_ZOMBIE_7:
	case GAMEMODE_PUZZLE_I_ZOMBIE_8:
	case GAMEMODE_PUZZLE_I_ZOMBIE_9:
	case GAMEMODE_PUZZLE_I_ZOMBIE_ENDLESS:
	case GAMEMODE_UPSELL:
	case GAMEMODE_INTRO:
		return false;
	default:
		return true;
	}
}

bool IsPlantLevelingAllowedInGameMode(GameMode theMode)
{
	if (!IsLevelingAllowedInGameMode(theMode))
		return false;

	switch (theMode)
	{
	case GAMEMODE_CHALLENGE_WALLNUT_BOWLING:
	case GAMEMODE_CHALLENGE_WALLNUT_BOWLING_2:
	case GAMEMODE_CHALLENGE_SEEING_STARS:
	case GAMEMODE_CHALLENGE_ART_CHALLENGE_WALLNUT:
	case GAMEMODE_CHALLENGE_ART_CHALLENGE_SUNFLOWER:
		return false;
	default:
		return true;
	}
}

bool IsPlantLevelingAllowedInStage(GameMode theMode, int theAdventureLevel)
{
	if (!IsPlantLevelingAllowedInGameMode(theMode))
		return false;

	if (theMode == GAMEMODE_ADVENTURE && IsAdventureConveyorOrBowlingStage(theAdventureLevel))
		return false;

	if (theMode == GAMEMODE_CHALLENGE_FINAL_BOSS)
		return false;

	return true;
}

bool IsZombieDevourAllowedInGameMode(GameMode theMode)
{
	(void)theMode;
	return false;
}

// ============================================================================
// Plant Growth Role Classification (49 Vanilla + Leftpeater + 5 v2 Fusions)
// ============================================================================

PlantGrowthRole GetPlantGrowthRole(SeedType theSeedType)
{
	switch (theSeedType)
	{
	// Role A: Attackers (18 vanilla + SEED_LEFTPEATER)
	case SEED_PEASHOOTER:
	case SEED_SNOWPEA:
	case SEED_REPEATER:
	case SEED_LEFTPEATER:
	case SEED_THREEPEATER:
	case SEED_GATLINGPEA:
	case SEED_SPLITPEA:
	case SEED_STARFRUIT:
	case SEED_CACTUS:
	case SEED_PUFFSHROOM:
	case SEED_SCAREDYSHROOM:
	case SEED_SEASHROOM:
	case SEED_CATTAIL:
	case SEED_CABBAGEPULT:
	case SEED_KERNELPULT:
	case SEED_MELONPULT:
	case SEED_WINTERMELON:
	case SEED_FUMESHROOM:
	case SEED_GLOOMSHROOM:
		return PlantGrowthRole::ATTACKER;

	// Role B: Sun Producers (3)
	case SEED_SUNFLOWER:
	case SEED_SUNSHROOM:
	case SEED_TWINSUNFLOWER:
		return PlantGrowthRole::SUN_PRODUCER;

	// Role C: Defensive Walls (4)
	case SEED_WALLNUT:
	case SEED_TALLNUT:
	case SEED_PUMPKINSHELL:
	case SEED_GARLIC:
		return PlantGrowthRole::DEFENSIVE_WALL;

	// Role D: Support / Control / Traps / Close-Range (11)
	case SEED_CHOMPER:
	case SEED_SPIKEWEED:
	case SEED_SPIKEROCK:
	case SEED_TORCHWOOD:
	case SEED_MAGNETSHROOM:
	case SEED_GOLD_MAGNET:
	case SEED_MARIGOLD:
	case SEED_UMBRELLA:
	case SEED_PLANTERN:
	case SEED_LILYPAD:
	case SEED_FLOWERPOT:
		return PlantGrowthRole::SUPPORT_UTILITY;

	// Role E: Instants (11) + Cob Cannon (vanilla-locked) + Imitater + non-playable
	case SEED_CHERRYBOMB:
	case SEED_JALAPENO:
	case SEED_DOOMSHROOM:
	case SEED_SQUASH:
	case SEED_POTATOMINE:
	case SEED_TANGLEKELP:
	case SEED_ICESHROOM:
	case SEED_BLOVER:
	case SEED_HYPNOSHROOM:
	case SEED_GRAVEBUSTER:
	case SEED_INSTANT_COFFEE:
	case SEED_COBCANNON:
	case SEED_IMITATER:
	case SEED_EXPLODE_O_NUT:
	case SEED_GIANT_WALLNUT:
	case SEED_SPROUT:
	default:
		return PlantGrowthRole::INSTANT_LOCKED;
	}
}

PlantGrowthRole GetPlantGrowthRole(SeedType theSeedType, PlantFusionType theFusion)
{
	if (theFusion == PlantFusionType::FUSION_V2_SUN_PUMPKIN)
		return PlantGrowthRole::DEFENSIVE_WALL;
	if (IsV2Fusion(theFusion))
		return PlantGrowthRole::ATTACKER;
	return GetPlantGrowthRole(theSeedType);
}

PlantGrowthSubClass GetPlantGrowthSubClass(SeedType theSeedType, PlantFusionType theFusion)
{
	switch (theFusion)
	{
	case PlantFusionType::FUSION_V2_ICE_FUME:      return PlantGrowthSubClass::FusionIceFume;
	case PlantFusionType::FUSION_V2_ICE_GLOOM:     return PlantGrowthSubClass::FusionIceGloom;
	case PlantFusionType::FUSION_V2_BUTTER_GLOOM:  return PlantGrowthSubClass::FusionButterGloom;
	case PlantFusionType::FUSION_V2_CAB_KERNEL:    return PlantGrowthSubClass::FusionCabKernel;
	case PlantFusionType::FUSION_V2_TRIFROST_PULT: return PlantGrowthSubClass::FusionTriFrostPult;
	case PlantFusionType::FUSION_V2_SUN_PUMPKIN:   return PlantGrowthSubClass::FusionSunPumpkin;
	case PlantFusionType::FUSION_V2_SUPER_PULT:    return PlantGrowthSubClass::FusionSuperPult;
	default: break;
	}

	switch (theSeedType)
	{
	case SEED_PEASHOOTER:
	case SEED_REPEATER:
	case SEED_LEFTPEATER:
	case SEED_THREEPEATER:
	case SEED_GATLINGPEA:
	case SEED_SPLITPEA:
	case SEED_STARFRUIT:
	case SEED_CACTUS:
	case SEED_PUFFSHROOM:
	case SEED_SCAREDYSHROOM:
	case SEED_SEASHROOM:
	case SEED_CATTAIL:
		return PlantGrowthSubClass::PrecisionShooter;

	case SEED_SNOWPEA:
		return PlantGrowthSubClass::ChillShooter;

	case SEED_CABBAGEPULT:
	case SEED_KERNELPULT:
		return PlantGrowthSubClass::DirectLobber;

	case SEED_MELONPULT:
	case SEED_WINTERMELON:
		return PlantGrowthSubClass::MelonLobber;

	case SEED_FUMESHROOM:
	case SEED_GLOOMSHROOM:
		return PlantGrowthSubClass::PiercingSpray;

	case SEED_SUNFLOWER:
	case SEED_SUNSHROOM:
	case SEED_TWINSUNFLOWER:
		return PlantGrowthSubClass::SunProducer;

	case SEED_WALLNUT:
	case SEED_TALLNUT:
	case SEED_PUMPKINSHELL:
		return PlantGrowthSubClass::DefensiveWall;

	case SEED_GARLIC:       return PlantGrowthSubClass::Garlic;
	case SEED_CHOMPER:      return PlantGrowthSubClass::Chomper;
	case SEED_SPIKEWEED:    return PlantGrowthSubClass::Spike;
	case SEED_SPIKEROCK:    return PlantGrowthSubClass::Spikerock;
	case SEED_TORCHWOOD:    return PlantGrowthSubClass::Torchwood;
	case SEED_MAGNETSHROOM: return PlantGrowthSubClass::MagnetShroom;
	case SEED_GOLD_MAGNET:  return PlantGrowthSubClass::GoldMagnet;
	case SEED_MARIGOLD:     return PlantGrowthSubClass::Marigold;
	case SEED_UMBRELLA:     return PlantGrowthSubClass::UmbrellaLeaf;
	case SEED_PLANTERN:     return PlantGrowthSubClass::Plantern;
	case SEED_LILYPAD:
	case SEED_FLOWERPOT:    return PlantGrowthSubClass::Carrier;

	default:
		return PlantGrowthSubClass::InstantLocked;
	}
}

PlantLevelArchetype GetPlantArchetype(SeedType theSeedType)
{
	switch (theSeedType)
	{
	case SEED_PEASHOOTER:
	case SEED_REPEATER:
	case SEED_LEFTPEATER:
	case SEED_THREEPEATER:
	case SEED_SPLITPEA:
	case SEED_GATLINGPEA:
	case SEED_PUFFSHROOM:
	case SEED_SCAREDYSHROOM:
	case SEED_SEASHROOM:
	case SEED_CACTUS:
	case SEED_STARFRUIT:
		return PlantLevelArchetype::PeaShooter;
	case SEED_SNOWPEA:
	case SEED_WINTERMELON:
		return PlantLevelArchetype::Chill;
	case SEED_CABBAGEPULT:
	case SEED_KERNELPULT:
	case SEED_MELONPULT:
		return PlantLevelArchetype::Lobber;
	case SEED_FUMESHROOM:
	case SEED_GLOOMSHROOM:
		return PlantLevelArchetype::Spray;
	case SEED_CATTAIL:
		return PlantLevelArchetype::Homing;
	case SEED_COBCANNON:
		return PlantLevelArchetype::Cob;
	case SEED_SUNFLOWER:
	case SEED_TWINSUNFLOWER:
	case SEED_SUNSHROOM:
	case SEED_MARIGOLD:
		return PlantLevelArchetype::SunProducer;
	case SEED_WALLNUT:
	case SEED_TALLNUT:
	case SEED_PUMPKINSHELL:
		return PlantLevelArchetype::DefenseTank;
	case SEED_SPIKEWEED:
	case SEED_SPIKEROCK:
		return PlantLevelArchetype::Spike;
	case SEED_CHOMPER:
		return PlantLevelArchetype::Chomper;
	case SEED_CHERRYBOMB:
	case SEED_JALAPENO:
	case SEED_DOOMSHROOM:
	case SEED_SQUASH:
	case SEED_POTATOMINE:
	case SEED_ICESHROOM:
	case SEED_BLOVER:
	case SEED_HYPNOSHROOM:
	case SEED_GRAVEBUSTER:
	case SEED_INSTANT_COFFEE:
	case SEED_TANGLEKELP:
		return PlantLevelArchetype::InstantAsh;
	default:
		return PlantLevelArchetype::Support;
	}
}

bool IsInstantAshPlant(SeedType theSeedType)
{
	return GetPlantArchetype(theSeedType) == PlantLevelArchetype::InstantAsh;
}

bool CanPlantGainLevelXp(SeedType theSeedType)
{
	// Blocks all 11 instants, SEED_COBCANNON (100% vanilla locked), and unresolved SEED_IMITATER.
	return GetPlantGrowthRole(theSeedType) != PlantGrowthRole::INSTANT_LOCKED;
}

int GetPlantXpCapPerSecond(SeedType theSeedType)
{
	switch (GetPlantGrowthRole(theSeedType))
	{
	case PlantGrowthRole::ATTACKER:
	case PlantGrowthRole::DEFENSIVE_WALL:
		return 4;
	case PlantGrowthRole::SUN_PRODUCER:
		return 3;
	case PlantGrowthRole::SUPPORT_UTILITY:
		switch (theSeedType)
		{
		case SEED_SPIKEWEED:
		case SEED_SPIKEROCK:
		case SEED_TORCHWOOD:
		case SEED_MAGNETSHROOM:
			return 4;
		case SEED_PLANTERN:
		case SEED_LILYPAD:
		case SEED_FLOWERPOT:
			return 1;
		default:
			return 3; // Chomper, Gold Magnet, Marigold, Umbrella Leaf
		}
	case PlantGrowthRole::INSTANT_LOCKED:
	default:
		return 0;
	}
}

// ============================================================================
// Plant Multiplier Accessors (Single-Pass Ownership)
// ============================================================================

float GetMasteryBonusMult(int theMasteryStars)
{
	(void)theMasteryStars;
	return 1.0f;
}

float GetPlantDamageMult(int theLevel, int theMasteryStars)
{
	(void)theMasteryStars;
	return kAttackerDmgMult[ClampLevelIndex(theLevel)];
}

float GetPlantIntervalMult(int theLevel)
{
	return kAttackerIntMult[ClampLevelIndex(theLevel)];
}

float GetPlantMaxHealthMult(int theLevel, int theMasteryStars)
{
	(void)theMasteryStars;
	return kAttackerHpMult[ClampLevelIndex(theLevel)];
}

float GetInstantRechargeMult(int theMasteryStars)
{
	(void)theMasteryStars;
	return 1.0f;
}

int GetInstantExplosionDamage(int theBaseDamage, int theMasteryStars)
{
	(void)theMasteryStars;
	return theBaseDamage;
}

int GetPlantLevelUpHealPercent(int theNewLevel)
{
	return kPlantLevelUpHealPct[ClampLevelIndex(theNewLevel)];
}

float GetPlantDamageMultForSeed(SeedType theSeedType, int theLevel, PlantFusionType theFusion)
{
	const size_t aIdx = ClampLevelIndex(theLevel);
	if (theFusion == PlantFusionType::FUSION_V2_SUN_PUMPKIN)
		return 1.0f;
	if (IsV2Fusion(theFusion))
		return kAttackerDmgMult[aIdx];

	switch (GetPlantGrowthRole(theSeedType))
	{
	case PlantGrowthRole::ATTACKER:
		return kAttackerDmgMult[aIdx];
	case PlantGrowthRole::SUPPORT_UTILITY:
		if (theSeedType == SEED_SPIKEWEED || theSeedType == SEED_SPIKEROCK)
			return kAttackerDmgMult[aIdx];
		// Torchwood intentionally has NO damage multiplier to prevent double-scaling behind shooters!
		return 1.0f;
	default:
		return 1.0f;
	}
}

float GetPlantIntervalMultForSeed(SeedType theSeedType, int theLevel, PlantFusionType theFusion)
{
	const size_t aIdx = ClampLevelIndex(theLevel);
	if (theFusion == PlantFusionType::FUSION_V2_SUN_PUMPKIN)
		return kSunIntMult[aIdx];
	if (IsV2Fusion(theFusion))
		return kAttackerIntMult[aIdx];

	switch (GetPlantGrowthRole(theSeedType))
	{
	case PlantGrowthRole::ATTACKER:
		return kAttackerIntMult[aIdx];
	case PlantGrowthRole::SUN_PRODUCER:
		return kSunIntMult[aIdx];
	case PlantGrowthRole::SUPPORT_UTILITY:
		switch (theSeedType)
		{
		case SEED_SPIKEWEED:
		case SEED_SPIKEROCK:
			return kAttackerIntMult[aIdx];
		case SEED_CHOMPER:
			return kChomperChewMult[aIdx];
		case SEED_MAGNETSHROOM:
			return kMagnetCdMult[aIdx];
		case SEED_GOLD_MAGNET:
			return kGoldMagnetCdMult[aIdx];
		case SEED_MARIGOLD:
			return kSunIntMult[aIdx];
		default:
			return 1.0f;
		}
	default:
		return 1.0f;
	}
}

float GetPlantMaxHealthMultForSeed(SeedType theSeedType, int theLevel, PlantFusionType theFusion)
{
	const size_t aIdx = ClampLevelIndex(theLevel);
	if (theFusion == PlantFusionType::FUSION_V2_SUN_PUMPKIN)
		return kWallHpMult[aIdx];
	if (IsV2Fusion(theFusion))
		return kAttackerHpMult[aIdx];

	switch (GetPlantGrowthRole(theSeedType))
	{
	case PlantGrowthRole::ATTACKER:
		return kAttackerHpMult[aIdx];
	case PlantGrowthRole::SUN_PRODUCER:
		return kSunHpMult[aIdx];
	case PlantGrowthRole::DEFENSIVE_WALL:
		return kWallHpMult[aIdx];
	case PlantGrowthRole::SUPPORT_UTILITY:
		switch (theSeedType)
		{
		case SEED_CHOMPER:
			return kChomperHpMult[aIdx];
		case SEED_TORCHWOOD:
		case SEED_UMBRELLA:
		case SEED_PLANTERN:
			return kWallHpMult[aIdx];
		case SEED_MAGNETSHROOM:
		case SEED_GOLD_MAGNET:
		case SEED_MARIGOLD:
		case SEED_LILYPAD:
		case SEED_FLOWERPOT:
			return kSunHpMult[aIdx];
		case SEED_SPIKEROCK:
			return static_cast<float>(kSpikerockMaxHp[aIdx]) / 450.0f;
		case SEED_SPIKEWEED:
		default:
			return 1.0f;
		}
	default:
		return 1.0f;
	}
}

int GetPlantBaseMaxHealth(SeedType theSeedType, PlantFusionType theFusion)
{
	if (const V2FusionMeta* aMeta = GetV2FusionMeta(theFusion))
		return aMeta->mBaseHp;

	switch (theSeedType)
	{
	case SEED_WALLNUT:
	case SEED_PUMPKINSHELL:
		return 4000;
	case SEED_TALLNUT:
		return 8000;
	case SEED_GARLIC:
		return 400;
	case SEED_SPIKEROCK:
		return 450;
	default:
		return 300;
	}
}

int GetSpikerockMaxHealthForLevel(int theLevel)
{
	return kSpikerockMaxHp[ClampLevelIndex(theLevel)];
}

int GetPlantBaseAttackDamage(SeedType theSeedType)
{
	switch (theSeedType)
	{
	case SEED_PEASHOOTER:
	case SEED_SNOWPEA:
	case SEED_THREEPEATER:
	case SEED_SPLITPEA:
	case SEED_PUFFSHROOM:
	case SEED_SEASHROOM:
	case SEED_SCAREDYSHROOM:
	case SEED_FUMESHROOM:
	case SEED_STARFRUIT:
	case SEED_CACTUS:
	case SEED_SPIKEWEED:
	case SEED_KERNELPULT:
	case SEED_ICESHROOM:
		return 20;

	case SEED_REPEATER:
	case SEED_LEFTPEATER:
	case SEED_CABBAGEPULT:
	case SEED_CATTAIL:
	case SEED_SPIKEROCK:
		return 40;

	case SEED_GATLINGPEA:
	case SEED_MELONPULT:
	case SEED_WINTERMELON:
	case SEED_GLOOMSHROOM:
		return 80;

	case SEED_CHOMPER:
	case SEED_COBCANNON:
	case SEED_CHERRYBOMB:
	case SEED_JALAPENO:
	case SEED_DOOMSHROOM:
	case SEED_SQUASH:
	case SEED_POTATOMINE:
	case SEED_TANGLEKELP:
		return 1800;

	default:
		return 0;
	}
}

int GetPlantEffectiveAttackDamage(SeedType theSeedType, int theLevel, int theMasteryStars, bool theLevelingActive)
{
	return GetPlantEffectiveAttackDamage(theSeedType, theLevel, theMasteryStars, theLevelingActive, PlantFusionType::None, false);
}

int GetPlantEffectiveAttackDamage(
	SeedType theSeedType,
	int theLevel,
	int theMasteryStars,
	bool theLevelingActive,
	PlantFusionType theFusion)
{
	return GetPlantEffectiveAttackDamage(theSeedType, theLevel, theMasteryStars, theLevelingActive, theFusion, false);
}

int GetPlantEffectiveAttackDamage(
	SeedType theSeedType,
	int theLevel,
	int theMasteryStars,
	bool theLevelingActive,
	PlantFusionType theFusion,
	bool theIsHero)
{
	(void)theMasteryStars;
	(void)theIsHero;

	int aBase = 0;
	if (const V2FusionMeta* aMeta = GetV2FusionMeta(theFusion))
	{
		aBase = aMeta->mPrimaryBaseDmg;
	}
	else
	{
		aBase = GetPlantBaseAttackDamage(theSeedType);
	}

	if (aBase == 0)
		return 0;

	if (!theLevelingActive)
		return aBase;

	if (!IsV2Fusion(theFusion) && !CanPlantGainLevelXp(theSeedType))
		return aBase;

	// Chomper swallows deal uncapped 1800 instant dmg; Garg bite uses GetChomperGargBiteDamage.
	if (theSeedType == SEED_CHOMPER && !IsV2Fusion(theFusion))
		return aBase;

	const float aMult = GetPlantDamageMultForSeed(theSeedType, theLevel, theFusion);
	return std::max(1, ScaleInt(aBase, aMult));
}

float GetPlantEffectiveAttacksPerSec(SeedType theSeedType, int theLaunchRateCs, int theLevel, bool theLevelingActive)
{
	if (theLaunchRateCs <= 0)
		return 0.0f;

	if (GetPlantGrowthRole(theSeedType) != PlantGrowthRole::ATTACKER &&
		theSeedType != SEED_SPIKEWEED &&
		theSeedType != SEED_SPIKEROCK)
		return 0.0f;

	const float aEffectiveCs = theLevelingActive
		? std::max(10.0f, static_cast<float>(theLaunchRateCs) * GetPlantIntervalMultForSeed(theSeedType, theLevel))
		: static_cast<float>(theLaunchRateCs);
	return 100.0f / aEffectiveCs;
}

// ============================================================================
// Role A/B/C/D Lv.3 & Lv.5 Trait Getters
// ============================================================================

float GetPrecisionEveryNthShotDmgMult(int theLevel) { return theLevel >= 3 ? 1.15f : 1.00f; }

int GetPrecisionFocusVolleyBonusDmg(SeedType theSeedType, int theLevel, bool theIsFlying)
{
	if (theLevel < 5)
		return 0;
	if (theIsFlying && (theSeedType == SEED_CACTUS || theSeedType == SEED_CATTAIL))
		return 4;
	return 1;
}

int GetChillDurationCsForPlant(SeedType theSeedType, PlantFusionType theFusion, int theLevel)
{
	if (theFusion == PlantFusionType::FUSION_V2_ICE_FUME)
		return theLevel >= 5 ? ZOMBIE_CHILL_EXTENDED_DURATION_CS : ZOMBIE_CHILL_BASE_DURATION_CS;
	if (theSeedType == SEED_SNOWPEA)
		return theLevel >= 3 ? ZOMBIE_CHILL_EXTENDED_DURATION_CS : ZOMBIE_CHILL_BASE_DURATION_CS;
	if (theSeedType == SEED_WINTERMELON && !IsV2Fusion(theFusion))
		return theLevel >= 5 ? ZOMBIE_CHILL_EXTENDED_DURATION_CS : ZOMBIE_CHILL_BASE_DURATION_CS;
	return ZOMBIE_CHILL_BASE_DURATION_CS;
}

float GetSnowPeaBrittleBonusMult(int theLevel) { return theLevel >= 5 ? 1.20f : 1.00f; }
float GetCabbageEvery4thThrowDmgMult(int theLevel) { return theLevel >= 3 ? 1.10f : 1.00f; }

int GetKernelButterChancePct(int theLevel, PlantFusionType theFusion)
{
	if (const V2FusionMeta* aMeta = GetV2FusionMeta(theFusion))
	{
		if (aMeta->mButterChanceBasePct > 0)
			return theLevel >= 3 ? aMeta->mButterChanceLv3Pct : aMeta->mButterChanceBasePct;
	}
	return theLevel >= 3 ? 27 : 25;
}

float GetDirectLobArmorBonusMult(SeedType theSeedType, int theLevel)
{
	if (theLevel < 5)
		return 1.00f;
	if (theSeedType == SEED_KERNELPULT)
		return 1.03f;
	return 1.02f;
}

float GetMelonSplashRatio(int theLevel) { return theLevel >= 3 ? 0.38f : 0.33f; }
float GetMelonHeavyDirectBonusMult(int theLevel) { return theLevel >= 5 ? 1.04f : 1.00f; }
int GetFumeShieldBonusDmg(int theLevel) { return theLevel >= 3 ? 1 : 0; }

int GetFumeExtraRangePx(int theLevel, PlantFusionType theFusion)
{
	if (theLevel < 5)
		return 0;
	if (theFusion == PlantFusionType::FUSION_V2_ICE_FUME)
		return 40;
	if (!IsV2Fusion(theFusion))
		return 40;
	return 0;
}

float GetGloomFinaleBonusMult(int theLevel) { return theLevel >= 5 ? 1.04f : 1.00f; }

int GetSunProducerBonusCycle(int theLevel)
{
	if (theLevel >= 5) return 4;
	if (theLevel >= 3) return 5;
	return 0;
}

int GetSunProducerBonusAmount(SeedType theSeedType)
{
	if (theSeedType == SEED_TWINSUNFLOWER) return 25;
	if (theSeedType == SEED_SUNFLOWER || theSeedType == SEED_SUNSHROOM) return 15;
	return 0;
}

float GetSunShroomMatureMult(int theLevel) { return theLevel >= 3 ? 0.85f : 1.00f; }

int GetWallThornsDps(SeedType theSeedType, int theLevel)
{
	if (theSeedType == SEED_TORCHWOOD)
		return theLevel >= 5 ? 12 : 0;
	if (theSeedType == SEED_WALLNUT || theSeedType == SEED_TALLNUT || theSeedType == SEED_PUMPKINSHELL)
		return theLevel >= 3 ? 6 : 0;
	return 0;
}

int GetWallRegenPerSec(SeedType theSeedType, int theLevel)
{
	if (theSeedType == SEED_WALLNUT || theSeedType == SEED_TALLNUT || theSeedType == SEED_PUMPKINSHELL)
		return theLevel >= 5 ? 12 : 0;
	if (theSeedType == SEED_PLANTERN)
		return theLevel >= 5 ? 10 : 0;
	if (theSeedType == SEED_LILYPAD || theSeedType == SEED_FLOWERPOT)
		return theLevel >= 3 ? 5 : 0;
	return 0;
}

int GetWallRegenDelayCs() { return 500; }
int GetSunPumpkinPassiveRegenPerSec(int theLevel) { return theLevel >= 5 ? 18 : 10; }
int GetSunPumpkinDropSelfHeal(int theLevel) { return theLevel >= 3 ? 300 : 200; }
int GetSunPumpkinDropInnerHeal(int theLevel) { return theLevel >= 3 ? 150 : 100; }
int GetSunPumpkinBonusSunCycle(int theLevel) { return theLevel >= 5 ? 3 : 0; }
int GetGarlicSlowDurationCs(int theLevel) { return theLevel >= 3 ? 150 : 0; }
float GetGarlicSlowFactor() { return 0.75f; }
int GetGarlicBiteDamage(int theLevel) { return theLevel >= 5 ? 10 : 0; }

float GetChomperChewTimeMult(int theLevel) { return kChomperChewMult[ClampLevelIndex(theLevel)]; }
int GetChomperGargBiteDamage(int theLevel) { return kChomperGargBite[ClampLevelIndex(theLevel)]; }
int GetChomperHeavyBiteBonus(int theLevel) { return theLevel >= 3 ? 12 : 0; }
float GetChomperQuickGulpMult(int theLevel) { return theLevel >= 5 ? 0.80f : 1.00f; }
int GetSpikeArmorBarbBonus(int theLevel) { return theLevel >= 3 ? 1 : 0; }
int GetSpikeSnagSlowDurationCs(int theLevel) { return theLevel >= 5 ? 150 : 0; }
float GetSpikeSnagSlowFactor() { return 0.80f; }
int GetSpikerockRegrowIntervalCs(int theLevel) { return theLevel >= 5 ? 4500 : 0; }
float GetTorchwoodSplashRatio(int theLevel) { return theLevel >= 3 ? 0.42f : 0.33f; }
float GetMagnetRechargeMult(int theLevel) { return kMagnetCdMult[ClampLevelIndex(theLevel)]; }
int GetMagnetPullShockDamage(int theLevel) { return theLevel >= 3 ? 25 : 0; }
int GetMagnetExtraRadiusPx(int theLevel) { return theLevel >= 5 ? 40 : 0; }
float GetGoldMagnetSweepCdMult(int theLevel) { return kGoldMagnetCdMult[ClampLevelIndex(theLevel)]; }
float GetGoldMagnetCoinSpeedMult(int theLevel) { return theLevel >= 3 ? 1.20f : 1.00f; }
int GetGoldMagnetMaxCoins(int theLevel) { return theLevel >= 5 ? 6 : 5; }
int GetMarigoldGoldChancePct(int theLevel) { return theLevel >= 3 ? 16 : 10; }
int GetMarigoldBonusSilverCycle(int theLevel) { return theLevel >= 5 ? 6 : 0; }
int GetUmbrellaDeflectHeal(int theLevel) { return theLevel >= 3 ? 15 : 0; }
int GetUmbrellaBounceDamage(int theLevel) { return theLevel >= 5 ? 40 : 0; }
int GetPlanternExtraFogPx(int theLevel) { return theLevel >= 3 ? 40 : 0; }
float GetCarrierChewTakenMult(int theLevel) { return theLevel >= 5 ? 0.80f : 1.00f; }

// ============================================================================
// v2.0 Strict 1-Recipe-1-Identity Fusion API
// ============================================================================

PlantFusionType FindV2FusionMatch(
	SeedType theHostSeed,
	PlantFusionType theHostFusion,
	SeedType theCatalystSeed,
	int& outExtraSunCost)
{
	outExtraSunCost = 0;

	// Never fuse onto or with Cob Cannon (100% vanilla locked).
	if (theHostSeed == SEED_COBCANNON || theCatalystSeed == SEED_COBCANNON)
		return PlantFusionType::None;

	for (const V2FusionMeta& aMeta : kV2Fusions)
	{
		if (theHostFusion != aMeta.mHostFusion)
			continue;
		if (theCatalystSeed != aMeta.mCatalystSeed)
			continue;
		// For Step-2 fusion (Cab-Corn + Winter Melon), host fusion uniquely identifies the host plant.
		if (aMeta.mHostFusion == PlantFusionType::None && theHostSeed != aMeta.mHostSeed)
			continue;

		outExtraSunCost = aMeta.mExtraSunSurcharge;
		return aMeta.mType;
	}

	return PlantFusionType::None;
}

const V2FusionMeta* GetV2FusionMeta(PlantFusionType theFusion)
{
	if (!IsV2Fusion(theFusion))
		return nullptr;
	const size_t aIdx = static_cast<size_t>(static_cast<int32_t>(theFusion) - 40);
	return &kV2Fusions[aIdx];
}

const V2FusionMeta* GetV2FusionMetaByIndex(int theIndex)
{
	if (theIndex < 0 || theIndex >= V2_FUSION_COUNT)
		return nullptr;
	return &kV2Fusions[static_cast<size_t>(theIndex)];
}

bool CanSeedParticipateInV2Fusion(SeedType theSeedType)
{
	switch (theSeedType)
	{
	case SEED_FUMESHROOM:
	case SEED_GLOOMSHROOM:
	case SEED_ICESHROOM:
	case SEED_KERNELPULT:
	case SEED_CABBAGEPULT:
	case SEED_MELONPULT:
	case SEED_WINTERMELON:
	case SEED_PUMPKINSHELL:
	case SEED_SUNFLOWER:
		return true;
	default:
		return false;
	}
}

// ============================================================================
// Dynamic Single-Source Almanac Growth Formatters (<=10 Plant / <=8 Zombie lines)
// ============================================================================

std::string GetPlantAlmanacGrowthText(SeedType theSeedType, bool theIsChinese)
{
	const PlantGrowthRole aRole = GetPlantGrowthRole(theSeedType);
	const PlantRoleMeta aMeta = GetPlantRoleMeta(theSeedType);
	const int aCost = GetPlantVanillaCost(theSeedType);
	const int aBaseHp = GetPlantBaseMaxHealth(theSeedType);
	const int aHp5 = ScaleInt(aBaseHp, GetPlantMaxHealthMultForSeed(theSeedType, MAX_ENTITY_LEVEL));
	const int aBaseDmg = GetPlantBaseAttackDamage(theSeedType);
	const int aRateCs = GetPlantVanillaLaunchRateCs(theSeedType);

	std::string aOut;

	if (aRole == PlantGrowthRole::INSTANT_LOCKED)
	{
		if (theIsChinese)
		{
			aOut += MakeLine(std::format("{{KEYWORD}}定位：{{STAT}}{}  {{KEYWORD}}费用：{{STAT}}{}阳光", aMeta.mRoleZh, aCost));
			if (theSeedType == SEED_IMITATER)
			{
				aOut += MakeLine("{AQUATIC}说明：按所模仿植物的职业与等级成长");
			}
			else if (theSeedType == SEED_COBCANNON)
			{
				aOut += MakeLine("{KEYWORD}伤害：{STAT}1800(全额无上限)");
				aOut += MakeLine("{AQUATIC}说明：玉米加农炮保持100%原版(无等级/无融合)");
			}
			else if (aBaseDmg >= 1800)
			{
				aOut += MakeLine("{KEYWORD}伤害：{STAT}1800(全额无上限，无百分比锁血)");
				aOut += MakeLine("{AQUATIC}成长：一次性植物，保持原版(锁Lv.1)");
			}
			else
			{
				aOut += MakeLine("{AQUATIC}成长：一次性/辅助植物，保持原版(锁Lv.1)");
			}
		}
		else
		{
			aOut += MakeLine(std::format("{{KEYWORD}}Role: {{STAT}}{}  {{KEYWORD}}Cost: {{STAT}}{}", aMeta.mRoleEn, aCost));
			if (theSeedType == SEED_IMITATER)
			{
				aOut += MakeLine("{AQUATIC}Note: Mirrors the copied plant's role & Lv.1–5 curve.");
			}
			else if (theSeedType == SEED_COBCANNON)
			{
				aOut += MakeLine("{KEYWORD}Dmg: {STAT}1800 (uncapped)");
				aOut += MakeLine("{AQUATIC}Note: 100% vanilla locked (no levels, no fusion).");
			}
			else if (aBaseDmg >= 1800)
			{
				aOut += MakeLine("{KEYWORD}Dmg: {STAT}1800 (full uncapped)");
				aOut += MakeLine("{AQUATIC}Growth: Instant plant, locked Lv.1 vanilla.");
			}
			else
			{
				aOut += MakeLine("{AQUATIC}Growth: Instant utility, locked Lv.1 vanilla.");
			}
		}
		return aOut;
	}

	if (theIsChinese)
	{
		aOut += MakeLine(std::format("{{KEYWORD}}定位：{{STAT}}{}  {{KEYWORD}}血量：{{STAT}}{}→{}", aMeta.mRoleZh, aBaseHp, aHp5));

		if (aRole == PlantGrowthRole::ATTACKER)
		{
			aOut += MakeLine("{KEYWORD}成长：伤+5%/级 · 间隔-4%→-15% · 血+5~6%/级");
			if (theSeedType == SEED_WINTERMELON || theSeedType == SEED_MELONPULT)
			{
				aOut += MakeLine(std::format("{{KEYWORD}}Lv.1→5：{{STAT}}{}(溅26→32) · {}",
					FormatSeriesInt(aBaseDmg, kAttackerDmgMult), FormatIntervalSec(aRateCs, kAttackerIntMult)));
			}
			else
			{
				aOut += MakeLine(std::format("{{KEYWORD}}Lv.1→5：{{STAT}}伤{} · {}",
					FormatSeriesInt(aBaseDmg, kAttackerDmgMult), FormatIntervalSec(aRateCs, kAttackerIntMult)));
			}
		}
		else if (aRole == PlantGrowthRole::SUN_PRODUCER)
		{
			aOut += MakeLine("{KEYWORD}成长：产阳间隔-5%→-16% · 血量+8%/级");
			aOut += MakeLine(std::format("{{KEYWORD}}Lv.1→5：{{STAT}}间隔 {} · 血量 {}→{}",
				FormatIntervalSec(aRateCs, kSunIntMult), aBaseHp, aHp5));
		}
		else if (aRole == PlantGrowthRole::DEFENSIVE_WALL)
		{
			aOut += MakeLine("{KEYWORD}成长：生命+12%/+25%/+40%/+55%");
			aOut += MakeLine(std::format("{{KEYWORD}}Lv.1→5：{{STAT}}{}", FormatSeriesInt(aBaseHp, kWallHpMult)));
		}
		else if (theSeedType == SEED_SPIKEWEED)
		{
			aOut += MakeLine("{KEYWORD}成长：伤+5%/级 · 间隔-4%→-15%");
			aOut += MakeLine(std::format("{{KEYWORD}}Lv.1→5：{{STAT}}伤{} · {}",
				FormatSeriesInt(20, kAttackerDmgMult), FormatIntervalSec(100, kAttackerIntMult)));
		}
		else if (theSeedType == SEED_SPIKEROCK)
		{
			aOut += MakeLine("{KEYWORD}成长：伤+5%/级 · 抗碾9/9/10/10/11次");
			aOut += MakeLine(std::format("{{KEYWORD}}Lv.1→5：{{STAT}}2×{} · 血450→550", FormatSeriesInt(20, kAttackerDmgMult)));
		}
		else if (theSeedType == SEED_CHOMPER)
		{
			aOut += MakeLine("{KEYWORD}成长：咀嚼-6%→-24% · 血+10~45%");
			aOut += MakeLine(std::format("{{KEYWORD}}Lv.1→5：{{STAT}}40→30.4s · 咬巨人40→58"));
		}
		else if (theSeedType == SEED_MAGNETSHROOM)
		{
			aOut += MakeLine("{KEYWORD}成长：冷却-6%→-22% · 血+8%/级");
			aOut += MakeLine(std::format("{{KEYWORD}}Lv.1→5：{{STAT}}冷却 {}", FormatIntervalSec(1500, kMagnetCdMult)));
		}
		else if (theSeedType == SEED_GOLD_MAGNET)
		{
			aOut += MakeLine("{KEYWORD}成长：汇金冷却-6%→-24% · 血+8%/级");
			aOut += MakeLine(std::format("{{KEYWORD}}Lv.1→5：{{STAT}}血量 {}→{}", aBaseHp, aHp5));
		}
		else if (theSeedType == SEED_MARIGOLD)
		{
			aOut += MakeLine("{KEYWORD}成长：产币间隔-5%→-16% · 血+8%/级");
			aOut += MakeLine(std::format("{{KEYWORD}}Lv.1→5：{{STAT}}间隔 {}", FormatIntervalSec(aRateCs, kSunIntMult)));
		}
		else
		{
			aOut += MakeLine(std::format("{{KEYWORD}}Lv.1→5：{{STAT}}生命 {}→{}(无额外伤倍)", aBaseHp, aHp5));
		}

		aOut += MakeLine(std::format("{{KEYWORD}}Lv.3 {{NORMAL}}{}", aMeta.mTrait3Zh));
		aOut += MakeLine(std::format("{{KEYWORD}}Lv.5 {{NORMAL}}{}", aMeta.mTrait5Zh));
		if (theSeedType == SEED_TORCHWOOD || theSeedType == SEED_WALLNUT || theSeedType == SEED_TALLNUT || theSeedType == SEED_PUMPKINSHELL)
		{
			aOut += MakeLine("{AQUATIC}经验上限：4 XP/s · 升级阈值160/480/1100/2400");
		}
		else
		{
			aOut += MakeLine(std::format("{{AQUATIC}}经验上限：{} XP/s · 阈值160/480/1100/2400", GetPlantXpCapPerSecond(theSeedType)));
		}
	}
	else
	{
		aOut += MakeLine(std::format("{{KEYWORD}}Role: {{STAT}}{}  {{KEYWORD}}HP: {{STAT}}{}→{}", aMeta.mRoleEn, aBaseHp, aHp5));

		if (aRole == PlantGrowthRole::ATTACKER)
		{
			aOut += MakeLine("{KEYWORD}Scale: +5% dmg/Lv · -4%→-15% int · +5~6% HP");
			aOut += MakeLine(std::format("{{KEYWORD}}Lv.1→5: {{STAT}}{} · {}",
				FormatSeriesInt(aBaseDmg, kAttackerDmgMult), FormatIntervalSec(aRateCs, kAttackerIntMult)));
		}
		else if (aRole == PlantGrowthRole::SUN_PRODUCER)
		{
			aOut += MakeLine("{KEYWORD}Scale: -5%→-16% interval · +8% HP/Lv");
			aOut += MakeLine(std::format("{{KEYWORD}}Lv.1→5: {{STAT}}{} · HP {}→{}",
				FormatIntervalSec(aRateCs, kSunIntMult), aBaseHp, aHp5));
		}
		else if (aRole == PlantGrowthRole::DEFENSIVE_WALL)
		{
			aOut += MakeLine("{KEYWORD}Scale: HP +12%/+25%/+40%/+55%");
			aOut += MakeLine(std::format("{{KEYWORD}}Lv.1→5: {{STAT}}{}", FormatSeriesInt(aBaseHp, kWallHpMult)));
		}
		else if (theSeedType == SEED_SPIKEWEED)
		{
			aOut += MakeLine(std::format("{{KEYWORD}}Lv.1→5: {{STAT}}{} · {}",
				FormatSeriesInt(20, kAttackerDmgMult), FormatIntervalSec(100, kAttackerIntMult)));
		}
		else if (theSeedType == SEED_SPIKEROCK)
		{
			aOut += MakeLine(std::format("{{KEYWORD}}Lv.1→5: {{STAT}}2×{} · 9/9/10/10/11 crushes", FormatSeriesInt(20, kAttackerDmgMult)));
		}
		else if (theSeedType == SEED_CHOMPER)
		{
			aOut += MakeLine("{KEYWORD}Lv.1→5: {STAT}Chew 40→30.4s · Garg 40→58");
		}
		else if (theSeedType == SEED_MAGNETSHROOM)
		{
			aOut += MakeLine(std::format("{{KEYWORD}}Lv.1→5: {{STAT}}CD {}", FormatIntervalSec(1500, kMagnetCdMult)));
		}
		else
		{
			aOut += MakeLine(std::format("{{KEYWORD}}Lv.1→5: {{STAT}}HP {}→{} (no dmg mult)", aBaseHp, aHp5));
		}

		aOut += MakeLine(std::format("{{KEYWORD}}Lv.3 {{NORMAL}}{}", aMeta.mTrait3En));
		aOut += MakeLine(std::format("{{KEYWORD}}Lv.5 {{NORMAL}}{}", aMeta.mTrait5En));
		aOut += MakeLine(std::format("{{AQUATIC}}XP Cap: {}/s · Steps 160/480/1100/2400", GetPlantXpCapPerSecond(theSeedType)));
	}

	return aOut;
}

std::string GetV2FusionAlmanacGrowthText(PlantFusionType theFusion, bool theIsChinese)
{
	const V2FusionMeta* aMeta = GetV2FusionMeta(theFusion);
	if (!aMeta)
		return {};

	const bool aIsSunPumpkin = (theFusion == PlantFusionType::FUSION_V2_SUN_PUMPKIN);
	const int aHp5 = ScaleInt(aMeta->mBaseHp, aIsSunPumpkin ? kWallHpMult[MAX_ENTITY_LEVEL - 1] : kAttackerHpMult[MAX_ENTITY_LEVEL - 1]);
	const std::string aIntStr = FormatIntervalSec(aMeta->mBaseLaunchRateCs, aIsSunPumpkin ? kSunIntMult : kAttackerIntMult);
	std::string aOut;

	if (theIsChinese)
	{
		aOut += MakeLine(std::format("{{KEYWORD}}定位：{{STAT}}{}  {{KEYWORD}}血量：{{STAT}}{}→{}",
			aMeta->mRoleZh, aMeta->mBaseHp, aHp5));
		aOut += MakeLine(aIsSunPumpkin
			? "{KEYWORD}成长：血+12~15%/级 · 产光间隔-4%/级 · 持续回血"
			: "{KEYWORD}成长：伤+5%/级 · 间隔-4%→-15% · 血+5~6%/级");

		switch (theFusion)
		{
		case PlantFusionType::FUSION_V2_ICE_FUME:
			aOut += MakeLine(std::format("{{KEYWORD}}Lv.1→5：{{STAT}}{} · {}",
				FormatSeriesInt(aMeta->mPrimaryBaseDmg, kAttackerDmgMult), aIntStr));
			aOut += MakeLine("{AQUATIC}附效：5格穿透盾牌 · 减速10s · +10霜(10击冻2.5s)");
			break;
		case PlantFusionType::FUSION_V2_ICE_GLOOM:
			aOut += MakeLine(std::format("{{KEYWORD}}Lv.1→5：{{STAT}}4×{} · {}",
				FormatSeriesInt(aMeta->mPrimaryBaseDmg, kAttackerDmgMult), aIntStr));
			aOut += MakeLine("{AQUATIC}附效：3×3破盾 · 减速10s · +5霜/击(冻3.5s)");
			break;
		case PlantFusionType::FUSION_V2_BUTTER_GLOOM:
			aOut += MakeLine(std::format("{{KEYWORD}}Lv.1→5：{{STAT}}4×{} + 8向玉米/黄油 · {}",
				FormatSeriesInt(aMeta->mPrimaryBaseDmg, kAttackerDmgMult), aIntStr));
			aOut += MakeLine("{AQUATIC}附效：5×5索敌8向齐射，每3轮黄油定身2.5s");
			break;
		case PlantFusionType::FUSION_V2_CAB_KERNEL:
			aOut += MakeLine(std::format("{{KEYWORD}}Lv.1→5：{{STAT}}菜40→48 玉20/40→24/48 · {}", aIntStr));
			aOut += MakeLine("{AQUATIC}附效：同轮连抛卷心菜与玉米粒(25%黄油)");
			break;
		case PlantFusionType::FUSION_V2_SUPER_PULT:
			aOut += MakeLine("{KEYWORD}Lv.1→5：{STAT}80→96(溅26→31)+3路分裂(西瓜32+菜44+玉28/48)");
			aOut += MakeLine(std::format("{{KEYWORD}}间隔：{{STAT}}{} · 可再叠冰西瓜", aIntStr));
			break;
		case PlantFusionType::FUSION_V2_TRIFROST_PULT:
			aOut += MakeLine("{KEYWORD}Lv.1→5：{STAT}120→144(溅40→48)+3路分裂(冰瓜48+冰菜64+冰玉40/72)");
			aOut += MakeLine(std::format("{{KEYWORD}}间隔：{{STAT}}{} · 母瓜+15霜", aIntStr));
			break;
		case PlantFusionType::FUSION_V2_SUN_PUMPKIN:
			aOut += MakeLine(std::format("{{KEYWORD}}Lv.1→5：{{STAT}}产25阳光/{} · 缓回10→18血/s", aIntStr));
			aOut += MakeLine("{AQUATIC}附效：每次产光自愈200→300血(内植+100→150)");
			break;
		default: break;
		}

		aOut += MakeLine(std::format("{{KEYWORD}}Lv.3【{}】：{{NORMAL}}{}", aMeta->mTrait3NameZh, aMeta->mTrait3DescZh));
		aOut += MakeLine(std::format("{{KEYWORD}}Lv.5【{}】：{{NORMAL}}{}", aMeta->mTrait5NameZh, aMeta->mTrait5DescZh));
		aOut += MakeLine(std::format("{{KEYWORD}}配方：{{NORMAL}}{} · 总{}", aMeta->mRecipeZh, aMeta->mTotalSunCost));
		aOut += MakeLine(std::format("{{NOCTURNAL}}说明：{}", aMeta->mNoteZh));
	}
	else
	{
		aOut += MakeLine(std::format("{{KEYWORD}}Role: {{STAT}}{}  {{KEYWORD}}HP: {{STAT}}{}→{}",
			aMeta->mRoleEn, aMeta->mBaseHp, aHp5));
		aOut += MakeLine(aIsSunPumpkin
			? "{KEYWORD}Scale: +12~15% HP/Lv · -4% sun int/Lv · passive heal"
			: "{KEYWORD}Scale: +5% dmg/Lv · -4%→-15% int · +5~6% HP");

		switch (theFusion)
		{
		case PlantFusionType::FUSION_V2_ICE_FUME:
			aOut += MakeLine(std::format("{{KEYWORD}}Lv.1→5: {{STAT}}{} · {}",
				FormatSeriesInt(aMeta->mPrimaryBaseDmg, kAttackerDmgMult), aIntStr));
			aOut += MakeLine("{AQUATIC}FX: 5-tile pierce · Chill 10s · +10 frost (2.5s freeze)");
			break;
		case PlantFusionType::FUSION_V2_ICE_GLOOM:
			aOut += MakeLine(std::format("{{KEYWORD}}Lv.1→5: {{STAT}}4×{} · {}",
				FormatSeriesInt(aMeta->mPrimaryBaseDmg, kAttackerDmgMult), aIntStr));
			aOut += MakeLine("{AQUATIC}FX: 3x3 pierce · Chill 10s · +5 frost/tick");
			break;
		case PlantFusionType::FUSION_V2_BUTTER_GLOOM:
			aOut += MakeLine(std::format("{{KEYWORD}}Lv.1→5: {{STAT}}4×{} + 8-way · {}",
				FormatSeriesInt(aMeta->mPrimaryBaseDmg, kAttackerDmgMult), aIntStr));
			aOut += MakeLine("{AQUATIC}FX: 5x5 8-way kernels; 3rd volley 8-way butter 2.5s");
			break;
		case PlantFusionType::FUSION_V2_CAB_KERNEL:
			aOut += MakeLine(std::format("{{KEYWORD}}Lv.1→5: {{STAT}}Cab 40→48 Corn 20→24 · {}", aIntStr));
			aOut += MakeLine("{AQUATIC}FX: Twin lob (cabbage + 25% butter kernel)");
			break;
		case PlantFusionType::FUSION_V2_SUPER_PULT:
			aOut += MakeLine("{KEYWORD}Lv.1→5: {STAT}80→96(26→31)+3-way split (32+44+28/48)");
			aOut += MakeLine(std::format("{{KEYWORD}}Int: {{STAT}}{} · Upgrades w/ Winter Melon", aIntStr));
			break;
		case PlantFusionType::FUSION_V2_TRIFROST_PULT:
			aOut += MakeLine("{KEYWORD}Lv.1→5: {STAT}120→144(40→48)+3-way split (48+64+40/72)");
			aOut += MakeLine(std::format("{{KEYWORD}}Int: {{STAT}}{} · Mother +15 frost", aIntStr));
			break;
		case PlantFusionType::FUSION_V2_SUN_PUMPKIN:
			aOut += MakeLine(std::format("{{KEYWORD}}Lv.1→5: {{STAT}}25 Sun/{} · +10→18 HP/s", aIntStr));
			aOut += MakeLine("{AQUATIC}FX: Self-heals +200→300 (+100→150 inner) per sun drop");
			break;
		default: break;
		}

		aOut += MakeLine(std::format("{{KEYWORD}}Lv.3 [{}]: {{NORMAL}}{}", aMeta->mTrait3NameEn, aMeta->mTrait3DescEn));
		aOut += MakeLine(std::format("{{KEYWORD}}Lv.5 [{}]: {{NORMAL}}{}", aMeta->mTrait5NameEn, aMeta->mTrait5DescEn));
		aOut += MakeLine(std::format("{{KEYWORD}}Recipe: {{NORMAL}}{} · Total {}", aMeta->mRecipeEn, aMeta->mTotalSunCost));
		aOut += MakeLine(std::format("{{NOCTURNAL}}Note: {}", aMeta->mNoteEn));
	}

	return aOut;
}

std::string GetZombieAlmanacGrowthText(ZombieType theZombieType, bool theIsChinese)
{
	const ZombieAlmanacMeta aMeta = GetZombieMeta(theZombieType);
	const int aBody1 = GetZombieBaseBodyHealth(theZombieType);
	const int aArmor1 = GetZombieBaseArmorHealth(theZombieType);
	const int aMaxLv = GetZombieMaxAllowedLevel(theZombieType);
	const int aBodyMax = ScaleInt(aBody1, kZombieBodyHpMult[ClampLevelIndex(aMaxLv)]);
	const int aArmorMax = (aArmor1 > 0) ? ScaleInt(aArmor1, kZombieArmorHpMult[ClampLevelIndex(aMaxLv)]) : 0;
	const int aEatMax = ScaleInt(ZOMBIE_BASE_EAT_DPS, kZombieChewDpsMult[ClampLevelIndex(aMaxLv)]);

	std::string aOut;
	if (theIsChinese)
	{
		aOut += MakeLine(std::format("{{KEYWORD}}定位：{{STAT}}{}  {{KEYWORD}}速度：{{STAT}}{}", aMeta.mFamilyZh, aMeta.mSpeedZh));
		if (aMaxLv == 1)
		{
			aOut += MakeLine(std::format("{{KEYWORD}}数值：{{STAT}}本体{} · 无局内成长 · 无锁血", aBody1));
		}
		else
		{
			aOut += MakeLine("{KEYWORD}成长：血+10~46% · 护+10~45% · 咬+6~24% · 速+2~8%");
			if (aArmor1 > 0)
			{
				aOut += MakeLine(std::format("{{KEYWORD}}Lv.1→{}：{{STAT}}体{}→{} 护{}→{} 咬{}→{}/s",
					aMaxLv, aBody1, aBodyMax, aArmor1, aArmorMax, ZOMBIE_BASE_EAT_DPS, aEatMax));
			}
			else
			{
				aOut += MakeLine(std::format("{{KEYWORD}}Lv.1→{}：{{STAT}}本体{}→{} · 咬{}→{}/s",
					aMaxLv, aBody1, aBodyMax, ZOMBIE_BASE_EAT_DPS, aEatMax));
			}
		}
		aOut += MakeLine(std::format("{{KEYWORD}}Lv.3 {{NORMAL}}{}", aMeta.mTrait3Zh));
		aOut += MakeLine(std::format("{{KEYWORD}}Lv.5 {{NORMAL}}{}", aMeta.mTrait5Zh));
		aOut += MakeLine(std::format("{{KEYWORD}}出现：{{NORMAL}}{}", aMeta.mAppearZh));
		aOut += MakeLine(std::format("{{AQUATIC}}克制：{{NORMAL}}{}", aMeta.mCounterZh));
	}
	else
	{
		aOut += MakeLine(std::format("{{KEYWORD}}Type: {{STAT}}{}  {{KEYWORD}}Speed: {{STAT}}{}", aMeta.mFamilyEn, aMeta.mSpeedEn));
		if (aMaxLv == 1)
		{
			aOut += MakeLine(std::format("{{KEYWORD}}Stats: {{STAT}}HP {} · Locked Lv.1 · No cap", aBody1));
		}
		else
		{
			aOut += MakeLine("{KEYWORD}Scale: HP +10~46% · Arm +10~45% · Chew +6~24%");
			if (aArmor1 > 0)
			{
				aOut += MakeLine(std::format("{{KEYWORD}}Lv.1→{}: {{STAT}}{}→{} Arm {}→{} · {}→{}/s",
					aMaxLv, aBody1, aBodyMax, aArmor1, aArmorMax, ZOMBIE_BASE_EAT_DPS, aEatMax));
			}
			else
			{
				aOut += MakeLine(std::format("{{KEYWORD}}Lv.1→{}: {{STAT}}HP {}→{} · Chew {}→{}/s",
					aMaxLv, aBody1, aBodyMax, ZOMBIE_BASE_EAT_DPS, aEatMax));
			}
		}
		aOut += MakeLine(std::format("{{KEYWORD}}Lv.3 {{NORMAL}}{}", aMeta.mTrait3En));
		aOut += MakeLine(std::format("{{KEYWORD}}Lv.5 {{NORMAL}}{}", aMeta.mTrait5En));
		aOut += MakeLine(std::format("{{KEYWORD}}Spawns: {{NORMAL}}{}", aMeta.mAppearEn));
		aOut += MakeLine(std::format("{{AQUATIC}}Counter: {{NORMAL}}{}", aMeta.mCounterEn));
	}

	return aOut;
}

// ============================================================================
// Symmetrical Zombie Lv.1-5 Tables, Spawn Level & Traits
// ============================================================================

ZombieGrowthFamily GetZombieGrowthFamily(ZombieType theZombieType)
{
	switch (theZombieType)
	{
	case ZOMBIE_NORMAL:
	case ZOMBIE_FLAG:
	case ZOMBIE_DUCKY_TUBE:
	case ZOMBIE_BACKUP_DANCER:
	case ZOMBIE_IMP:
	case ZOMBIE_SNORKEL:
	case ZOMBIE_YETI:
	case ZOMBIE_PEA_HEAD:
	case ZOMBIE_GATLING_HEAD:
		return ZombieGrowthFamily::WALKER;

	case ZOMBIE_TRAFFIC_CONE:
	case ZOMBIE_PAIL:
	case ZOMBIE_DOOR:
	case ZOMBIE_FOOTBALL:
	case ZOMBIE_WALLNUT_HEAD:
	case ZOMBIE_TALLNUT_HEAD:
		return ZombieGrowthFamily::ARMORED;

	case ZOMBIE_POLEVAULTER:
	case ZOMBIE_NEWSPAPER:
	case ZOMBIE_ZAMBONI:
	case ZOMBIE_BOBSLED:
	case ZOMBIE_DOLPHIN_RIDER:
	case ZOMBIE_POGO:
		return ZombieGrowthFamily::SPRINTER;

	case ZOMBIE_BALLOON:
	case ZOMBIE_DIGGER:
	case ZOMBIE_BUNGEE:
	case ZOMBIE_JACK_IN_THE_BOX:
	case ZOMBIE_LADDER:
	case ZOMBIE_CATAPULT:
	case ZOMBIE_DANCER:
	case ZOMBIE_JALAPENO_HEAD:
	case ZOMBIE_SQUASH_HEAD:
		return ZombieGrowthFamily::DISRUPTOR;

	case ZOMBIE_GARGANTUAR:
	case ZOMBIE_REDEYE_GARGANTUAR:
		return ZombieGrowthFamily::HEAVY;

	case ZOMBIE_BOSS:
	default:
		return ZombieGrowthFamily::BOSS_LOCKED;
	}
}

int GetZombieMaxAllowedLevel(ZombieType theZombieType)
{
	if (theZombieType == ZOMBIE_BOSS) return 1;
	if (theZombieType == ZOMBIE_YETI) return 3;
	return MAX_ENTITY_LEVEL;
}

bool IsZombieImmuneToLeveling(ZombieType theZombieType)
{
	return theZombieType == ZOMBIE_BOSS;
}

float GetZombieBodyHealthMult(int theLevel) { return kZombieBodyHpMult[ClampLevelIndex(theLevel)]; }
float GetZombieArmorHealthMult(int theLevel) { return kZombieArmorHpMult[ClampLevelIndex(theLevel)]; }
float GetZombieHealthMult(int theLevel) { return GetZombieBodyHealthMult(theLevel); }
float GetZombieBiteDamageMult(int theLevel) { return kZombieChewDpsMult[ClampLevelIndex(theLevel)]; }
float GetZombieSpeedMult(int theLevel) { return kZombieSpeedMult[ClampLevelIndex(theLevel)]; }

int GetZombieBaseBodyHealth(ZombieType theZombieType)
{
	switch (theZombieType)
	{
	case ZOMBIE_POLEVAULTER:
	case ZOMBIE_DOLPHIN_RIDER:
	case ZOMBIE_JACK_IN_THE_BOX:
	case ZOMBIE_POGO:
	case ZOMBIE_DANCER:
	case ZOMBIE_LADDER:
		return 500;
	case ZOMBIE_BUNGEE:
		return 450;
	case ZOMBIE_CATAPULT:
		return 850;
	case ZOMBIE_YETI:
	case ZOMBIE_ZAMBONI:
		return 1350;
	case ZOMBIE_GARGANTUAR:
		return 3000;
	case ZOMBIE_REDEYE_GARGANTUAR:
		return 6000;
	case ZOMBIE_BOSS:
		return 40000;
	default:
		return 270;
	}
}

int GetZombieBaseArmorHealth(ZombieType theZombieType)
{
	switch (theZombieType)
	{
	case ZOMBIE_TRAFFIC_CONE: return 370;
	case ZOMBIE_PAIL:
	case ZOMBIE_DOOR:
	case ZOMBIE_WALLNUT_HEAD: return 1100;
	case ZOMBIE_TALLNUT_HEAD: return 2200;
	case ZOMBIE_FOOTBALL: return 1400;
	case ZOMBIE_NEWSPAPER: return 150;
	case ZOMBIE_DIGGER: return 100;
	case ZOMBIE_LADDER: return 500;
	case ZOMBIE_BOBSLED: return 300;
	default: return 0;
	}
}

bool ZombieArmorIsShield(ZombieType theZombieType)
{
	return theZombieType == ZOMBIE_DOOR ||
		theZombieType == ZOMBIE_NEWSPAPER ||
		theZombieType == ZOMBIE_LADDER;
}

int ComputeZombieSpawnBaseLevel(
	GameMode theMode,
	int theAdventureLevel,
	int theSurvivalStage,
	int theCurrentWave,
	int theNumWaves,
	bool theIsFlagWave,
	bool theIsEliteLeader,
	int theRngRoll0To99)
{
	if (!IsPlantLevelingAllowedInStage(theMode, theAdventureLevel))
		return 1;

	const int aRoll = (theRngRoll0To99 < 0) ? Sexy::Rand(100) : std::clamp(theRngRoll0To99, 0, 99);
	const bool aIsFinalFlag = theIsFlagWave && theNumWaves > 0 && (theCurrentWave >= theNumWaves - 1);

	std::array<int, MAX_ENTITY_LEVEL> aWeights = { 100, 0, 0, 0, 0 };

	if (theMode == GAMEMODE_ADVENTURE)
	{
		const int aLv = theAdventureLevel;
		if (aLv <= 10)
			aWeights = { 100, 0, 0, 0, 0 };
		else if (aLv <= 15) // 2-1..2-5
			aWeights = theIsFlagWave ? std::array<int, 5>{ 75, 25, 0, 0, 0 } : std::array<int, 5>{ 100, 0, 0, 0, 0 };
		else if (aLv <= 19) // 2-6..2-9
			aWeights = theIsFlagWave ? std::array<int, 5>{ 65, 35, 0, 0, 0 } : std::array<int, 5>{ 85, 15, 0, 0, 0 };
		else if (aLv <= 24) // 3-1..3-4
			aWeights = theIsFlagWave ? std::array<int, 5>{ 60, 40, 0, 0, 0 } : std::array<int, 5>{ 80, 20, 0, 0, 0 };
		else if (aLv <= 29) // 3-5..3-9 (Lv.3 preview only on 3-9 flag!)
		{
			if (theIsFlagWave)
				aWeights = (aLv == 29) ? std::array<int, 5>{ 30, 60, 10, 0, 0 } : std::array<int, 5>{ 40, 60, 0, 0, 0 };
			else
				aWeights = { 65, 35, 0, 0, 0 };
		}
		else if (aLv <= 34) // 4-1..4-4
			aWeights = theIsFlagWave ? std::array<int, 5>{ 40, 50, 10, 0, 0 } : std::array<int, 5>{ 45, 55, 0, 0, 0 };
		else if (aLv <= 39) // 4-5..4-9
			aWeights = theIsFlagWave ? std::array<int, 5>{ 25, 55, 20, 0, 0 } : std::array<int, 5>{ 35, 55, 10, 0, 0 };
		else if (aLv <= 44) // 5-1..5-4
			aWeights = theIsFlagWave ? std::array<int, 5>{ 10, 60, 30, 0, 0 } : std::array<int, 5>{ 20, 60, 20, 0, 0 };
		else if (aLv <= 49) // 5-5..5-9 (Lv.4 only on 5-8/5-9 final flag!)
		{
			if (theIsFlagWave)
				aWeights = (aLv >= 48 && aIsFinalFlag) ? std::array<int, 5>{ 0, 50, 40, 10, 0 } : std::array<int, 5>{ 0, 50, 50, 0, 0 };
			else
				aWeights = { 10, 50, 40, 0, 0 };
		}
		else
		{
			return 1;
		}
	}
	else if (IsSurvivalNormalMode(theMode))
	{
		if (theSurvivalStage <= 1)      aWeights = { 70, 30, 0, 0, 0 };
		else if (theSurvivalStage <= 3) aWeights = { 30, 55, 15, 0, 0 };
		else                            aWeights = { 10, 50, 35, 5, 0 };
		if (theIsFlagWave) aWeights = ShiftFlagBonus(aWeights);
	}
	else if (IsSurvivalHardMode(theMode))
	{
		if (theSurvivalStage <= 1)      aWeights = { 60, 40, 0, 0, 0 };
		else if (theSurvivalStage <= 4) aWeights = { 10, 55, 35, 0, 0 };
		else if (theSurvivalStage <= 7) aWeights = { 0, 30, 50, 20, 0 };
		else                            aWeights = { 0, 15, 45, 35, 5 };
		if (theIsFlagWave) aWeights = ShiftFlagBonus(aWeights);
	}
	else if (IsSurvivalEndlessMode(theMode))
	{
		if (theSurvivalStage <= 1)       aWeights = { 60, 40, 0, 0, 0 };
		else if (theSurvivalStage <= 4)  aWeights = { 5, 50, 45, 0, 0 };
		else if (theSurvivalStage <= 9)  aWeights = { 0, 25, 50, 25, 0 };
		else if (theSurvivalStage <= 19) aWeights = { 0, 0, 30, 50, 20 };
		else if (theSurvivalStage <= 39) aWeights = { 0, 0, 15, 40, 45 };
		else                             aWeights = { 0, 0, 0, 25, 75 };

		if (theIsEliteLeader)
			return HighestUnlockedTier(aWeights);
		if (theIsFlagWave)
			aWeights = ShiftFlagBonus(aWeights);
	}
	else if (theMode == GAMEMODE_CHALLENGE_LAST_STAND)
	{
		if (theSurvivalStage <= 1)      aWeights = { 80, 20, 0, 0, 0 };
		else if (theSurvivalStage <= 3) aWeights = { 40, 50, 10, 0, 0 };
		else                            aWeights = { 20, 50, 30, 0, 0 };
		if (theIsFlagWave) aWeights = ShiftFlagBonus(aWeights);
	}

	if (theIsEliteLeader)
		return HighestUnlockedTier(aWeights);

	return RollLevelFromWeights(aWeights, aRoll);
}

int ComputeZombieSpawnLevel(
	GameMode theMode,
	int theLevel,
	int theWave,
	int theTotalWaves,
	int theEndlessFlags)
{
	const bool aIsFlagWave = (theWave >= 0) && ((theWave % 10 == 9) || (theTotalWaves > 0 && theWave == theTotalWaves - 1));
	return ComputeZombieSpawnBaseLevel(
		theMode,
		theLevel,
		theEndlessFlags,
		theWave,
		theTotalWaves,
		aIsFlagWave,
		false,
		-1);
}

int GetFlagWaveEliteCount(GameMode theMode, int theAdventureLevel, int theSurvivalStage)
{
	(void)theMode;
	(void)theAdventureLevel;
	(void)theSurvivalStage;
	return 0;
}

// Numeric Lv.3 / Lv.5 zombie trait getters
float GetZombieChillSpeedFactor(ZombieType theZombieType, int theLevel)
{
	const ZombieGrowthFamily aFam = GetZombieGrowthFamily(theZombieType);
	if (aFam == ZombieGrowthFamily::WALKER && theLevel >= 3)
		return ZOMBIE_CHILL_WALKER_LV3_FACTOR;
	if ((theZombieType == ZOMBIE_ZAMBONI || theZombieType == ZOMBIE_BOBSLED) && theLevel >= 5)
		return ZOMBIE_CHILL_VEHICLE_LV5_FACTOR;
	return ZOMBIE_CHILL_SPEED_FACTOR;
}

float GetZombieFlagAuraSpeedMult(int theLevel) { return theLevel >= 3 ? 1.06f : 1.00f; }

float GetZombieArmoredDirectDmgTakenMult(ZombieType theZombieType, int theLevel, bool theHasIntactArmor)
{
	if (theLevel >= 3 && theHasIntactArmor && GetZombieGrowthFamily(theZombieType) == ZombieGrowthFamily::ARMORED)
		return 0.92f;
	return 1.00f;
}

float GetZombieScreenDoorSplashBleedMult(int theLevel) { return theLevel >= 5 ? 0.85f : 1.00f; }
int GetZombieArmorBreakLungeCs(int theLevel) { return theLevel >= 5 ? 150 : 0; }
float GetZombieArmorBreakLungeSpeedMult(int theLevel) { return theLevel >= 5 ? 1.12f : 1.00f; }
int GetZombieLastBiteHasteCs(int theLevel) { return theLevel >= 5 ? 150 : 0; }
float GetZombieLastBiteChewMult(int theLevel) { return theLevel >= 5 ? 1.10f : 1.00f; }
float GetZombieVaultSpeedMult(int theLevel) { return theLevel >= 3 ? 1.10f : 1.00f; }
float GetZombieNewspaperEnrageSpeedMult(int theLevel) { return theLevel >= 3 ? 1.08f : 1.00f; }
int GetZombieNewspaperCcImmuneCs(int theLevel) { return theLevel >= 5 ? 100 : 0; }
int GetZombieIceTrailExtraCs(int theLevel) { return theLevel >= 3 ? 500 : 0; }
int GetZombiePostVaultBonusBites(int theLevel) { return theLevel >= 5 ? 2 : 0; }
float GetZombiePostVaultBiteMult(int theLevel) { return theLevel >= 5 ? 1.15f : 1.00f; }

float GetZombieDisruptorSpeedMult(ZombieType theZombieType, int theLevel)
{
	if (theLevel < 3)
		return 1.00f;
	if (theZombieType == ZOMBIE_DIGGER) return 1.10f;
	if (theZombieType == ZOMBIE_BALLOON || theZombieType == ZOMBIE_LADDER) return 1.08f;
	return 1.00f;
}

int GetZombieJackBlastRadiusPx(int theLevel) { return theLevel >= 3 ? 99 : 90; }
int GetZombieCatapultExtraBalls(int theLevel) { return theLevel >= 5 ? 2 : 0; }
float GetZombieDancerSummonCdMult(int theLevel) { return theLevel >= 3 ? 0.85f : 1.00f; }
float GetZombieBackupBonusHpMult(int theDancerLevel) { return theDancerLevel >= 5 ? 1.10f : 1.00f; }
float GetZombieBungeeDescendDmgTakenMult(int theLevel) { return theLevel >= 5 ? 0.90f : 1.00f; }
float GetZombieDiggerSurfaceChewMult(int theLevel) { return theLevel >= 5 ? 1.20f : 1.00f; }
int GetZombieDiggerSurfaceChewCs(int theLevel) { return theLevel >= 5 ? 300 : 0; }
float GetZombieHeavySlamWindupMult(int theLevel) { return theLevel >= 3 ? 0.90f : 1.00f; }
float GetZombieHeavyEnrageHpThreshold() { return 0.35f; }
float GetZombieHeavyEnrageSpeedMult(int theLevel) { return theLevel >= 5 ? 1.10f : 1.00f; }

std::string GetZombieTraitSummary(ZombieType theZombieType, int theLevel, bool theIsChinese)
{
	const int aLv = std::clamp(theLevel, 1, GetZombieMaxAllowedLevel(theZombieType));
	if (aLv < 3)
		return theIsChinese ? "无特殊特性" : "No trait yet";

	const ZombieAlmanacMeta aMeta = GetZombieMeta(theZombieType);
	if (aLv >= 5)
		return theIsChinese ? aMeta.mTrait5Zh : aMeta.mTrait5En;
	return theIsChinese ? aMeta.mTrait3Zh : aMeta.mTrait3En;
}

std::string GetZombieHoverTooltip(ZombieType theZombieType, int theLevel, bool theIsChinese)
{
	const int aLv = std::clamp(theLevel, 1, GetZombieMaxAllowedLevel(theZombieType));
	const int aBodyPct = static_cast<int>(std::lround((kZombieBodyHpMult[aLv - 1] - 1.0f) * 100.0f));
	const int aArmPct = static_cast<int>(std::lround((kZombieArmorHpMult[aLv - 1] - 1.0f) * 100.0f));
	const int aEatPct = static_cast<int>(std::lround((kZombieChewDpsMult[aLv - 1] - 1.0f) * 100.0f));
	const bool aHasArmor = GetZombieBaseArmorHealth(theZombieType) > 0;

	if (theIsChinese)
	{
		if (aHasArmor)
			return std::format("L{} · 血+{}% 护+{}% 咬+{}%", aLv, aBodyPct, aArmPct, aEatPct);
		return std::format("L{} · 血+{}% 咬+{}%", aLv, aBodyPct, aEatPct);
	}
	if (aHasArmor)
		return std::format("L{} · HP+{}% Arm+{}% Eat+{}%", aLv, aBodyPct, aArmPct, aEatPct);
	return std::format("L{} · HP+{}% Eat+{}%", aLv, aBodyPct, aEatPct);
}

// ============================================================================
// XP Calculation Helpers
// ============================================================================

int ComputeDamageXp(int theActualDamage, int& ioDamageAccum)
{
	if (ioDamageAccum < 0)
		ioDamageAccum = 0;
	if (theActualDamage <= 0)
		return 0;

	const int64_t aTotal = static_cast<int64_t>(ioDamageAccum) + static_cast<int64_t>(theActualDamage);
	const int64_t aXp = aTotal / DAMAGE_PER_XP;
	ioDamageAccum = static_cast<int>(aTotal % DAMAGE_PER_XP);
	return static_cast<int>(aXp);
}

int ComputeDamageXpWithScale(int theActualDamage, bool theIsSecondarySplashOrPierce, int& ioDamageAccum)
{
	const int aScaled = theIsSecondarySplashOrPierce ? (theActualDamage / 2) : theActualDamage;
	return ComputeDamageXp(aScaled, ioDamageAccum);
}

int GetZombieKillBonusXp(ZombieType theZombieType, int theZombieValue)
{
	int aEffectiveValue = std::max(0, theZombieValue);
	if (theZombieType == ZOMBIE_IMP)
		aEffectiveValue = std::min(aEffectiveValue, 2);
	return 5 * aEffectiveValue;
}

int GetInstantAllyXpBurst(SeedType theSeedType)
{
	switch (theSeedType)
	{
	case SEED_DOOMSHROOM:     return 20;
	case SEED_CHERRYBOMB:
	case SEED_INSTANT_COFFEE: return 15;
	case SEED_JALAPENO:
	case SEED_SQUASH:
	case SEED_POTATOMINE:     return 12;
	case SEED_HYPNOSHROOM:
	case SEED_GRAVEBUSTER:
	case SEED_TANGLEKELP:     return 10;
	case SEED_ICESHROOM:      return 8;
	case SEED_BLOVER:         return 5;
	default:                  return 0;
	}
}

// ============================================================================
// Visual Palette, Floating Text & Bilingual (CN/EN) Label Helpers
// ============================================================================

Sexy::Color GetLevelBadgeColor(int theLevel, bool theIsZombie)
{
	switch (std::clamp(theLevel, 1, MAX_ENTITY_LEVEL))
	{
	case 2:  return Sexy::Color(140, 88, 42, 225);
	case 3:  return Sexy::Color(92, 108, 128, 235);
	case 4:  return Sexy::Color(198, 146, 22, 240);
	case 5:  return theIsZombie ? Sexy::Color(156, 30, 82, 245) : Sexy::Color(128, 44, 180, 245);
	default: return Sexy::Color(64, 72, 86, 200);
	}
}

Sexy::Color GetLevelBadgeBorderColor(int theLevel, bool theIsZombie)
{
	switch (std::clamp(theLevel, 1, MAX_ENTITY_LEVEL))
	{
	case 2:  return Sexy::Color(245, 207, 160, 255);
	case 3:  return Sexy::Color(235, 244, 255, 255);
	case 4:  return Sexy::Color(255, 247, 184, 255);
	case 5:  return theIsZombie ? Sexy::Color(255, 130, 165, 255) : Sexy::Color(255, 230, 120, 255);
	default: return Sexy::Color(210, 220, 230, 255);
	}
}

bool IsChineseLocaleActive()
{
	if (gSexyAppBase == nullptr)
		return false;

	const std::string_view aTranslated = PvzpStringTranslate("[PEASHOOTER]");
	for (const char aCh : aTranslated)
	{
		if (static_cast<unsigned char>(aCh) >= 0x80U)
			return true;
	}
	return false;
}

std::string GetOptionsLevelSystemLabel() { return IsChineseLocaleActive() ? "等级成长模式" : "Leveling Mode"; }
std::string GetOptionsShowStatsLabel() { return IsChineseLocaleActive() ? "悬停显示等级" : "Hover Level Info"; }
std::string GetOptionsAutoCollectSunLabel() { return IsChineseLocaleActive() ? "自动拾取阳光/金币" : "Auto-Collect Sun/Coins"; }
std::string GetOptionsZenResonanceLabel() { return IsChineseLocaleActive() ? "禅境共鸣加成" : "Zen Resonance"; }

std::string GetLevelUpPopupText(bool theIsZombie)
{
	(void)theIsZombie;
	return "LV↑";
}

std::string GetPlantPerkSummary(SeedType theSeedType, int theLevel, int theMasteryStars)
{
	(void)theMasteryStars;
	return GetPlantPerkSummary(theSeedType, theLevel, PlantFusionType::None);
}

std::string GetPlantPerkSummary(SeedType theSeedType, int theLevel, PlantFusionType theFusion)
{
	const bool aZh = IsChineseLocaleActive();
	const int aLv = std::clamp(theLevel, 1, MAX_ENTITY_LEVEL);
	if (!IsV2Fusion(theFusion) && !CanPlantGainLevelXp(theSeedType))
	{
		return aZh ? "原版锁定 · 无局内成长" : "Vanilla Locked · No Leveling";
	}

	const PlantGrowthRole aRole = GetPlantGrowthRole(theSeedType, theFusion);
	const int aHpPct = static_cast<int>(std::lround((GetPlantMaxHealthMultForSeed(theSeedType, aLv, theFusion) - 1.0f) * 100.0f));
	const int aDmgPct = static_cast<int>(std::lround((GetPlantDamageMultForSeed(theSeedType, aLv, theFusion) - 1.0f) * 100.0f));
	const int aSpdPct = static_cast<int>(std::lround((1.0f / GetPlantIntervalMultForSeed(theSeedType, aLv, theFusion) - 1.0f) * 100.0f));

	if (aRole == PlantGrowthRole::SUN_PRODUCER)
	{
		return aZh ? std::format("产速+{}% · 生命+{}%", aSpdPct, aHpPct)
		           : std::format("Sun +{}% · HP +{}%", aSpdPct, aHpPct);
	}
	if (aRole == PlantGrowthRole::DEFENSIVE_WALL)
	{
		return aZh ? std::format("生命+{}%", aHpPct) : std::format("HP +{}%", aHpPct);
	}
	if (aRole == PlantGrowthRole::SUPPORT_UTILITY && theSeedType != SEED_SPIKEWEED && theSeedType != SEED_SPIKEROCK)
	{
		return aZh ? std::format("效能+{}% · 生命+{}%", aSpdPct, aHpPct)
		           : std::format("Util +{}% · HP +{}%", aSpdPct, aHpPct);
	}
	return aZh ? std::format("伤+{}% · 速+{}% · 血+{}%", aDmgPct, aSpdPct, aHpPct)
	           : std::format("DMG +{}% · SPD +{}% · HP +{}%", aDmgPct, aSpdPct, aHpPct);
}

std::string GetZombiePerkSummary(int theLevel)
{
	const int aLv = std::clamp(theLevel, 1, MAX_ENTITY_LEVEL);
	const int aHpPct = static_cast<int>(std::lround((kZombieBodyHpMult[aLv - 1] - 1.0f) * 100.0f));
	const int aEatPct = static_cast<int>(std::lround((kZombieChewDpsMult[aLv - 1] - 1.0f) * 100.0f));
	return IsChineseLocaleActive()
		? std::format("血+{}% · 咬+{}%", aHpPct, aEatPct)
		: std::format("HP +{}% · Chew +{}%", aHpPct, aEatPct);
}

std::string GetMasterySummaryText(SeedType theSeedType, int theMasteryXp)
{
	(void)theSeedType;
	(void)theMasteryXp;
	return {};
}

// ============================================================================
// Fusion UI Helpers (Active ONLY for v2.0 40..44; legacy 1..35 are no-ops)
// ============================================================================

std::string GetFusionDisplayName(PlantFusionType theFusion)
{
	if (const V2FusionMeta* aMeta = GetV2FusionMeta(theFusion))
		return IsChineseLocaleActive() ? aMeta->mNameZh : aMeta->mNameEn;
	return {};
}

std::string GetFusionBadgeTag(PlantFusionType theFusion)
{
	if (const V2FusionMeta* aMeta = GetV2FusionMeta(theFusion))
		return IsChineseLocaleActive() ? aMeta->mBadgeZh : aMeta->mBadgeEn;
	return {};
}

std::string GetFusionPreviewPrompt(PlantFusionType theFusion)
{
	const V2FusionMeta* aMeta = GetV2FusionMeta(theFusion);
	if (!aMeta)
		return {};
	const bool aZh = IsChineseLocaleActive();
	if (aMeta->mExtraSunSurcharge > 0)
	{
		return aZh ? std::format("可融合 → {} (+{}阳光)", aMeta->mNameZh, aMeta->mExtraSunSurcharge)
		           : std::format("Fuse → {} (+{} Sun)", aMeta->mNameEn, aMeta->mExtraSunSurcharge);
	}
	return aZh ? std::format("可融合 → {}", aMeta->mNameZh)
	           : std::format("Fuse → {}", aMeta->mNameEn);
}

std::string GetFusionPopupText(PlantFusionType theFusion)
{
	if (const V2FusionMeta* aMeta = GetV2FusionMeta(theFusion))
	{
		return IsChineseLocaleActive()
			? std::format("融合! {}", aMeta->mNameZh)
			: std::format("FUSED! {}", aMeta->mNameEn);
	}
	return {};
}

std::string GetFusionSummaryText(PlantFusionType theFusion)
{
	if (const V2FusionMeta* aMeta = GetV2FusionMeta(theFusion))
		return IsChineseLocaleActive() ? aMeta->mDescZh : aMeta->mDescEn;
	return {};
}

std::string GetFusionBreakthroughSummary(PlantFusionType theFusion, int theLevel)
{
	const V2FusionMeta* aMeta = GetV2FusionMeta(theFusion);
	if (!aMeta)
		return {};
	const bool aZh = IsChineseLocaleActive();
	if (theLevel >= 5)
		return aZh ? std::format("Lv.5 {}: {}", aMeta->mTrait5NameZh, aMeta->mTrait5DescZh)
		           : std::format("Lv.5 {}: {}", aMeta->mTrait5NameEn, aMeta->mTrait5DescEn);
	if (theLevel >= 3)
		return aZh ? std::format("Lv.3 {}: {}", aMeta->mTrait3NameZh, aMeta->mTrait3DescZh)
		           : std::format("Lv.3 {}: {}", aMeta->mTrait3NameEn, aMeta->mTrait3DescEn);
	return {};
}

Sexy::Color GetFusionTintColor(PlantFusionType theFusion)
{
	if (const V2FusionMeta* aMeta = GetV2FusionMeta(theFusion))
		return aMeta->mTintColor;
	return Sexy::Color::White;
}

Sexy::Color GetFusionBadgeBgColor(PlantFusionType theFusion)
{
	if (const V2FusionMeta* aMeta = GetV2FusionMeta(theFusion))
		return aMeta->mBadgeBgColor;
	return Sexy::Color(18, 42, 54, 230);
}

// ============================================================================
// Legacy v1 Compatibility Stubs (Safe No-Ops — ZERO v1 Bloat Active)
// ============================================================================

namespace
{
constexpr TacticalSkillDef kDisabledSkillDef = {
	TacticalSkillId::Count, 0, 0, Sexy::Color(140, 148, 160, 255)
};
} // namespace

FusionTier GetFusionTier(PlantFusionType theFusion)
{
	if (theFusion == PlantFusionType::FUSION_V2_TRIFROST_PULT)
		return FusionTier::Tier2Ultimate;
	if (IsV2Fusion(theFusion))
		return FusionTier::Tier1;
	return FusionTier::None;
}

bool IsUltimateFusion(PlantFusionType theFusion)
{
	(void)theFusion;
	return false;
}

bool IsApexFusion(PlantFusionType theFusion)
{
	(void)theFusion;
	return false;
}

PlantFusionType FindPlantEvolution(
	PlantFusionType theExistingFusion,
	SeedType theExistingHost,
	SeedType theIncomingSeed,
	SeedType* outResultHost,
	int* outSunSurcharge)
{
	(void)theExistingFusion;
	(void)theExistingHost;
	(void)theIncomingSeed;
	if (outResultHost) *outResultHost = SEED_NONE;
	if (outSunSurcharge) *outSunSurcharge = 0;
	return PlantFusionType::None;
}

EvolutionCheckStatus EvaluateEvolutionEligibility(
	PlantFusionType theExistingFusion,
	SeedType theExistingHost,
	int theExistingLevel,
	SeedType theIncomingSeed,
	int theCurrentSun,
	bool theWaiveSunSurcharge,
	PlantFusionType* outResult,
	SeedType* outResultHost,
	int* outSunSurcharge,
	bool theIsGroundTile,
	uint32_t theRelicMask)
{
	(void)theExistingFusion;
	(void)theExistingHost;
	(void)theExistingLevel;
	(void)theIncomingSeed;
	(void)theCurrentSun;
	(void)theWaiveSunSurcharge;
	(void)theIsGroundTile;
	(void)theRelicMask;
	if (outResult) *outResult = PlantFusionType::None;
	if (outResultHost) *outResultHost = SEED_NONE;
	if (outSunSurcharge) *outSunSurcharge = 0;
	return EvolutionCheckStatus::NoRecipe;
}

int GetEvolutionRecipeCount() { return 0; }
EvolutionCodexInfo GetEvolutionCodexInfo(int theIndex)
{
	(void)theIndex;
	return { PlantFusionType::None, PlantFusionType::None, SEED_NONE, SEED_NONE, 0 };
}
bool CanSeedActAsEvolutionCatalyst(SeedType theSeedType)
{
	(void)theSeedType;
	return false;
}
std::string GetEvolutionHintText(EvolutionCheckStatus theStatus, int theMissingSun)
{
	(void)theStatus;
	(void)theMissingSun;
	return {};
}
std::string GetEvolutionPreviewPrompt(PlantFusionType theFusion)
{
	(void)theFusion;
	return {};
}
std::string GetEvolutionPopupText(PlantFusionType theFusion)
{
	(void)theFusion;
	return {};
}

PlantFusionType FindPlantFusion(SeedType theExisting, SeedType theIncoming, SeedType* outResultHost)
{
	(void)theExisting;
	(void)theIncoming;
	if (outResultHost) *outResultHost = SEED_NONE;
	return PlantFusionType::None;
}

bool CanSeedParticipateInAnyFusion(SeedType theSeedType)
{
	return CanSeedParticipateInV2Fusion(theSeedType);
}

int GetFusionRecipeCount() { return 0; }
FusionCodexInfo GetFusionCodexInfo(int theIndex)
{
	(void)theIndex;
	return { PlantFusionType::None, SEED_NONE, SEED_NONE, SEED_NONE };
}
int GetFusionVariantCount() { return 0; }
FusionVariantInfo GetFusionVariantInfo(int theIndex)
{
	(void)theIndex;
	return { PlantFusionType::None, SEED_NONE, SEED_NONE, PlantFusionType::None, 0, false, 0, 0, false };
}
std::string GetFusionVariantDisplayName(int theIndex) { (void)theIndex; return {}; }
std::string GetFusionVariantCardLabel(int theIndex) { (void)theIndex; return {}; }
std::string GetFusionVariantRecipeText(int theIndex) { (void)theIndex; return {}; }
std::string GetFusionVariantEffectText(int theIndex) { (void)theIndex; return {}; }
int GetApexVariantCount() { return 0; }
FusionVariantInfo GetApexVariantInfo(int theApexIdx)
{
	(void)theApexIdx;
	return { PlantFusionType::None, SEED_NONE, SEED_NONE, PlantFusionType::None, 0, false, 0, 0, false };
}
FusionVariantInfo GetApexInfo(int theApexIdx) { return GetApexVariantInfo(theApexIdx); }
std::string GetApexVariantDisplayName(int theApexIdx) { (void)theApexIdx; return {}; }
std::string GetApexVariantCardLabel(int theApexIdx) { (void)theApexIdx; return {}; }
std::string GetApexVariantRecipeText(int theApexIdx) { (void)theApexIdx; return {}; }
std::string GetApexVariantEffectText(int theApexIdx) { (void)theApexIdx; return {}; }

int GetFusionVisualSlot(PlantFusionType theFusion, SeedType theHostSeed, SeedType thePartnerSeed, bool theHeavyArmorVariant)
{
	(void)theHostSeed;
	(void)thePartnerSeed;
	(void)theHeavyArmorVariant;
	if (IsV2Fusion(theFusion))
		return static_cast<int>(theFusion);
	return 0;
}

std::string GetFusionRecipeCodexLine(int theIndex) { (void)theIndex; return {}; }
std::string GetFusionShortParentsLabel(PlantFusionType theFusion)
{
	if (const V2FusionMeta* aMeta = GetV2FusionMeta(theFusion))
		return IsChineseLocaleActive() ? aMeta->mRecipeZh : aMeta->mRecipeEn;
	return {};
}
std::string GetFusionShortEffectLabel(PlantFusionType theFusion) { return GetFusionSummaryText(theFusion); }

int GetFusionBaseMaxHealthOverride(PlantFusionType theFusion)
{
	if (const V2FusionMeta* aMeta = GetV2FusionMeta(theFusion))
		return aMeta->mBaseHp;
	return 0;
}

float GetFusionDamageMult(PlantFusionType theFusion)
{
	(void)theFusion;
	return 1.0f;
}

const TacticalSkillDef& GetTacticalSkillDef(TacticalSkillId theSkillId)
{
	(void)theSkillId;
	return kDisabledSkillDef;
}
std::string GetTacticalSkillShortName(TacticalSkillId theSkillId) { (void)theSkillId; return {}; }
std::string GetTacticalSkillName(TacticalSkillId theSkillId) { (void)theSkillId; return {}; }
std::string GetTacticalSkillDesc(TacticalSkillId theSkillId) { (void)theSkillId; return {}; }
std::string GetTacticalSkillTooltip(TacticalSkillId theSkillId) { (void)theSkillId; return {}; }
bool CanPlantBecomeHero(SeedType theSeedType) { (void)theSeedType; return false; }
bool CanZombieBeBossHero(ZombieType theType) { (void)theType; return false; }
int GetCodexGuideLineCount() { return 0; }
std::string GetCodexGuideLine(int theIndex) { (void)theIndex; return {}; }

} // namespace LevelingSystem
