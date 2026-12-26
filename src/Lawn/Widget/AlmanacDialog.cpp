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

#include <algorithm>
#include <array>
#include <cmath>
#include <format>
#include <memory>
#include <string>
#include "../Board.h"
#include "../Plant.h"
#include "../Zombie.h"
#include "GameButton.h"
#include "../SeedPacket.h"
#include "../../LawnApp.h"
#include "AlmanacDialog.h"
#include "../../Resources.h"
#include "../System/LevelingSystem.h"
#include "../System/LevelingVfx.h"
#include "../System/Music.h"
#include "../../GameConstants.h"
#include "../System/PlayerInfo.h"
#include "../System/PoolEffect.h"
#include "../System/ReanimationLawn.h"
#include "../../PvzpLib/PvzpStringFile.h"
#include "graphics/Font.h"
#include "widget/WidgetManager.h"

namespace
{
constexpr int ALMANAC_DESC_PLANT_X = 485;
constexpr int ALMANAC_DESC_PLANT_Y = 309;
constexpr int ALMANAC_DESC_PLANT_W = 258;
constexpr int ALMANAC_DESC_PLANT_H = 205;

constexpr int ALMANAC_DESC_ZOMBIE_X = 484;
constexpr int ALMANAC_DESC_ZOMBIE_Y = 377;
constexpr int ALMANAC_DESC_ZOMBIE_Y_ZAMBONI = 372;
constexpr int ALMANAC_DESC_ZOMBIE_W = 258;
constexpr int ALMANAC_DESC_ZOMBIE_H = 168;

constexpr int ALMANAC_SCROLLBAR_X = 746;
constexpr int ALMANAC_SCROLLBAR_W = 4;
constexpr int ALMANAC_SCROLL_STEP_WHEEL = 18;
constexpr int ALMANAC_SCROLL_STEP_KEY = 24;

struct FusionCardSlot
{
	LevelingSystem::PlantFusionType mFusion;
	int mX;
	int mY;
	int mW;
	int mH;
};

struct FusionIngredientSlot
{
	SeedType mSeed;
	int mX;
	int mY;
	int mW;
	int mH;
};

constexpr std::array<FusionCardSlot, LevelingSystem::V2_FUSION_COUNT> kFusionOutputSlots = { {
	{ LevelingSystem::PlantFusionType::FUSION_V2_ICE_FUME,      152,  96, 44, 60 },
	{ LevelingSystem::PlantFusionType::FUSION_V2_ICE_GLOOM,     152, 169, 44, 60 },
	{ LevelingSystem::PlantFusionType::FUSION_V2_BUTTER_GLOOM,  152, 242, 44, 60 },
	{ LevelingSystem::PlantFusionType::FUSION_V2_CAB_KERNEL,    128, 316, 40, 58 },
	{ LevelingSystem::PlantFusionType::FUSION_V2_SUPER_PULT,    234, 316, 40, 58 },
	{ LevelingSystem::PlantFusionType::FUSION_V2_TRIFROST_PULT, 340, 316, 40, 58 },
	{ LevelingSystem::PlantFusionType::FUSION_V2_SUN_PUMPKIN,   152, 388, 44, 60 },
} };

constexpr std::array<FusionIngredientSlot, 12> kFusionIngredientSlots = { {
	// Row 1: Fume-shroom + Ice-shroom -> Ice Fume-shroom
	{ SEED_FUMESHROOM,    32,  98, 40, 56 },
	{ SEED_ICESHROOM,     92,  98, 40, 56 },
	// Row 2: Gloom-shroom + Ice-shroom -> Ice Gloom-shroom
	{ SEED_GLOOMSHROOM,   32, 171, 40, 56 },
	{ SEED_ICESHROOM,     92, 171, 40, 56 },
	// Row 3: Gloom-shroom + Kernel-pult -> Butter Gloom-shroom
	{ SEED_GLOOMSHROOM,   32, 244, 40, 56 },
	{ SEED_KERNELPULT,    92, 244, 40, 56 },
	// Row 4: Cabbage-pult + Kernel-pult -> Cab-Corn Pult + Melon-pult -> Super Pult + Winter Melon -> Tri-Frost Pult
	{ SEED_CABBAGEPULT,   28, 319, 36, 52 },
	{ SEED_KERNELPULT,    78, 319, 36, 52 },
	{ SEED_MELONPULT,    184, 319, 36, 52 },
	{ SEED_WINTERMELON,  290, 319, 36, 52 },
	// Row 5: Pumpkin + Sunflower -> Sun Pumpkin
	{ SEED_PUMPKINSHELL,  32, 390, 40, 56 },
	{ SEED_SUNFLOWER,     92, 390, 40, 56 },
} };

std::string StripTrailingNewlines(std::string_view theText)
{
	while (!theText.empty() && (theText.back() == '\n' || theText.back() == '\r'))
		theText.remove_suffix(1);
	return std::string(theText);
}

void DrawWoodChamferPanel(
	Graphics* g,
	int theX,
	int theY,
	int theW,
	int theH,
	const Color& theBorder,
	const Color& theTopFill,
	const Color& theBottomFill,
	const Color& theInnerHighlight,
	const Color& theInnerShade)
{
	if (theW <= 4 || theH <= 4)
		return;

	// Outer dark wood border with 1px chamfered PopCap corners
	g->SetColor(theBorder);
	g->FillRect(theX + 1, theY, theW - 2, theH);
	g->FillRect(theX, theY + 1, theW, theH - 2);

	// Split warm top / bottom body fill
	int aInnerX = theX + 1;
	int aInnerY = theY + 1;
	int aInnerW = theW - 2;
	int aInnerH = theH - 2;
	int aMidH = aInnerH / 2;
	g->SetColor(theTopFill);
	g->FillRect(aInnerX, aInnerY, aInnerW, aMidH);
	g->SetColor(theBottomFill);
	g->FillRect(aInnerX, aInnerY + aMidH, aInnerW, aInnerH - aMidH);

	// Subtle top/left inner bevel highlight and bottom/right inner shade
	g->SetColor(theInnerHighlight);
	g->FillRect(aInnerX + 1, aInnerY, aInnerW - 2, 1);
	g->FillRect(aInnerX, aInnerY + 1, 1, aInnerH - 2);
	g->SetColor(theInnerShade);
	g->FillRect(aInnerX + 1, aInnerY + aInnerH - 1, aInnerW - 2, 1);
	g->FillRect(aInnerX + aInnerW - 1, aInnerY + 1, 1, aInnerH - 2);
}

void DrawSeedPacketScaled(Graphics* g, float theX, float theY, int theW, int theH, SeedType theSeedType, int theGrayness)
{
	Graphics aPacketG(*g);
	aPacketG.mScaleX = static_cast<float>(theW) / static_cast<float>(SEED_PACKET_WIDTH);
	aPacketG.mScaleY = static_cast<float>(theH) / static_cast<float>(SEED_PACKET_HEIGHT);
	DrawSeedPacket(&aPacketG, theX, theY, theSeedType, SeedType::SEED_NONE, 0.0f, theGrayness, true, false);
}

void DrawRecipeGlyph(Graphics* g, const char* theGlyph, int theCenterX, int theCenterY)
{
	_Font* aFont = Sexy::FONT_BRIANNETOD12;
	int aBaselineY = theCenterY + (aFont->GetAscent() - aFont->GetAscentPadding()) / 2;
	PvzpDrawString(g, theGlyph, theCenterX + 1, aBaselineY + 1, aFont, Color(28, 18, 10, 180), DS_ALIGN_CENTER);
	PvzpDrawString(g, theGlyph, theCenterX, aBaselineY, aFont, Color(238, 214, 152, 255), DS_ALIGN_CENTER);
}

void DrawLadderToolIcon(Graphics* g, int theX, int theY, int theW, int theH)
{
	if (Sexy::IMAGE_REANIM_ZOMBIE_LADDER_5 != nullptr &&
		Sexy::IMAGE_REANIM_ZOMBIE_LADDER_5->mWidth > 0 &&
		Sexy::IMAGE_REANIM_ZOMBIE_LADDER_5->mHeight > 0)
	{
		float aScaleX = static_cast<float>(theW) / static_cast<float>(Sexy::IMAGE_REANIM_ZOMBIE_LADDER_5->mWidth);
		float aScaleY = static_cast<float>(theH) / static_cast<float>(Sexy::IMAGE_REANIM_ZOMBIE_LADDER_5->mHeight);
		float aScale = std::min(aScaleX, aScaleY);
		float aDrawW = static_cast<float>(Sexy::IMAGE_REANIM_ZOMBIE_LADDER_5->mWidth) * aScale;
		float aDrawH = static_cast<float>(Sexy::IMAGE_REANIM_ZOMBIE_LADDER_5->mHeight) * aScale;
		float aDrawX = static_cast<float>(theX) + (static_cast<float>(theW) - aDrawW) * 0.5f;
		float aDrawY = static_cast<float>(theY) + (static_cast<float>(theH) - aDrawH) * 0.5f;
		PvzpDrawImageScaledF(g, Sexy::IMAGE_REANIM_ZOMBIE_LADDER_5, aDrawX, aDrawY, aScale, aScale);
		return;
	}

	// Clean metallic ladder fallback if sprite unavailable
	int aLeftX = theX + 10;
	int aRightX = theX + theW - 14;
	g->SetColor(Color(42, 46, 52));
	g->FillRect(aLeftX - 1, theY + 3, 6, theH - 6);
	g->FillRect(aRightX - 1, theY + 3, 6, theH - 6);
	g->SetColor(Color(168, 178, 188));
	g->FillRect(aLeftX, theY + 4, 4, theH - 8);
	g->FillRect(aRightX, theY + 4, 4, theH - 8);
	for (int i = 0; i < 4; ++i)
	{
		int aRungY = theY + 11 + i * 11;
		g->SetColor(Color(42, 46, 52));
		g->FillRect(aLeftX, aRungY - 1, aRightX - aLeftX + 4, 6);
		g->SetColor(Color(196, 206, 214));
		g->FillRect(aLeftX + 1, aRungY, aRightX - aLeftX + 2, 4);
	}
}

std::string BuildMissingIngredientsNote(LawnApp* theApp, const LevelingSystem::V2FusionMeta* theMeta, bool theIsChinese)
{
	if (!theApp || !theMeta)
		return {};

	std::array<SeedType, 4> aSeeds = { SEED_NONE, SEED_NONE, SEED_NONE, SEED_NONE };
	int aCount = 0;
	if (theMeta->mType == LevelingSystem::PlantFusionType::FUSION_V2_TRIFROST_PULT)
	{
		aSeeds[static_cast<size_t>(aCount++)] = SEED_CABBAGEPULT;
		aSeeds[static_cast<size_t>(aCount++)] = SEED_KERNELPULT;
		aSeeds[static_cast<size_t>(aCount++)] = SEED_MELONPULT;
		aSeeds[static_cast<size_t>(aCount++)] = SEED_WINTERMELON;
	}
	else if (theMeta->mType == LevelingSystem::PlantFusionType::FUSION_V2_SUPER_PULT)
	{
		aSeeds[static_cast<size_t>(aCount++)] = SEED_CABBAGEPULT;
		aSeeds[static_cast<size_t>(aCount++)] = SEED_KERNELPULT;
		aSeeds[static_cast<size_t>(aCount++)] = SEED_MELONPULT;
	}
	else
	{
		aSeeds[static_cast<size_t>(aCount++)] = theMeta->mHostSeed;
		aSeeds[static_cast<size_t>(aCount++)] = theMeta->mCatalystSeed;
	}

	std::string aMissing;
	for (int i = 0; i < aCount; ++i)
	{
		SeedType aSeed = aSeeds[static_cast<size_t>(i)];
		if (aSeed != SEED_NONE && !theApp->HasSeedType(aSeed))
		{
			if (!aMissing.empty())
				aMissing += theIsChinese ? "、" : ", ";
			aMissing += Plant::GetNameString(aSeed, SEED_NONE);
		}
	}

	if (aMissing.empty())
		return {};

	if (theIsChinese)
		return std::format("{{NOCTURNAL}}（未获得：{}）{{NORMAL}}\n", aMissing);
	return std::format("{{NOCTURNAL}}(Locked: {}){{NORMAL}}\n", aMissing);
}

std::string BuildFusionFlavorText(LawnApp* theApp, const LevelingSystem::V2FusionMeta* theMeta, bool theIsChinese)
{
	if (!theMeta)
		return {};

	std::string aOut;
	if (theIsChinese)
	{
		aOut += std::format("{{FLAVOR}}{}{{NORMAL}}\n\n", theMeta->mFlavorZh);
		aOut += std::format("{{NORMAL}}{}{{NORMAL}}\n", theMeta->mDescZh);
		aOut += std::format("{{KEYWORD}}配方：{{NORMAL}}{}（总{}阳光）{{NORMAL}}\n", theMeta->mRecipeZh, theMeta->mTotalSunCost);
		aOut += BuildMissingIngredientsNote(theApp, theMeta, true);
		aOut += std::format("{{AQUATIC}}提示：{{NORMAL}}{}{{NORMAL}}\n", theMeta->mNoteZh);
	}
	else
	{
		aOut += std::format("{{FLAVOR}}{}{{NORMAL}}\n\n", theMeta->mFlavorEn);
		aOut += std::format("{{NORMAL}}{}{{NORMAL}}\n", theMeta->mDescEn);
		aOut += std::format("{{KEYWORD}}Recipe: {{NORMAL}}{} ({} Sun){{NORMAL}}\n", theMeta->mRecipeEn, theMeta->mTotalSunCost);
		aOut += BuildMissingIngredientsNote(theApp, theMeta, false);
		aOut += std::format("{{AQUATIC}}Tip: {{NORMAL}}{}{{NORMAL}}\n", theMeta->mNoteEn);
	}
	return aOut;
}

} // namespace

bool gZombieDefeated[NUM_ZOMBIE_TYPES] = { false };

AlmanacDialog::AlmanacDialog(LawnApp* theApp) : LawnDialog(theApp, DIALOG_ALMANAC, true, theApp->GetString("ALMANAC_HEADER", "Almanac"), "", "", BUTTONS_NONE)
{
	mApp = (LawnApp*)gSexyAppBase;
	mOpenPage = ALMANAC_PAGE_INDEX;
	mSelectedSeed = SEED_PEASHOOTER;
	mSelectedZombie = ZOMBIE_NORMAL;
	mShowFusionTab = false;
	mShowGrowthStats = true;
	mSelectedFusion = LevelingSystem::PlantFusionType::FUSION_V2_ICE_FUME;
	mDescScrollY = 0;
	mDescContentHeight = 0;
	mDescViewHeight = 0;
	mDraggingDesc = false;
	mDragLastY = 0;
	mPressedFooterButton = -1;
	mAnimCounter = 0;
	mDrawStandardBack = false;
	mResourceGroups.Acquire("DelayLoad_Almanac");
	LawnDialog::Resize(0, 0, BOARD_WIDTH, BOARD_HEIGHT);

	mCloseButton = std::make_unique<GameButton>(AlmanacDialog::ALMANAC_BUTTON_CLOSE);
	mCloseButton->SetLabel("[CLOSE_BUTTON]");
	mCloseButton->mButtonImage = Sexy::IMAGE_ALMANAC_CLOSEBUTTON;
	mCloseButton->mOverImage = Sexy::IMAGE_ALMANAC_CLOSEBUTTONHIGHLIGHT;
	mCloseButton->mDownImage = nullptr;
	mCloseButton->SetFont(Sexy::FONT_BRIANNETOD12);
	Color aColor = Color(42, 42, 90);
	mCloseButton->SetLabelColor(aColor);
	mCloseButton->SetLabelHiliteColor(aColor);
	mCloseButton->Resize(676, 567, 89, 26);
	mCloseButton->mParentWidget = this;
	mCloseButton->mTextOffsetX = -8;
	mCloseButton->mTextOffsetY = 1;

	mIndexButton = std::make_unique<GameButton>(AlmanacDialog::ALMANAC_BUTTON_INDEX);
	mIndexButton->SetLabel("[ALMANAC_INDEX]");
	mIndexButton->mButtonImage = Sexy::IMAGE_ALMANAC_INDEXBUTTON;
	mIndexButton->mOverImage = Sexy::IMAGE_ALMANAC_INDEXBUTTONHIGHLIGHT;
	mIndexButton->mDownImage = nullptr;
	mIndexButton->SetFont(Sexy::FONT_BRIANNETOD12);
	mIndexButton->SetLabelColor(aColor);
	mIndexButton->SetLabelHiliteColor(aColor);
	mIndexButton->Resize(32, 567, 164, 26);
	mIndexButton->mParentWidget = this;
	mIndexButton->mTextOffsetX = 8;
	mIndexButton->mTextOffsetY = 1;

	mPlantButton = std::make_unique<GameButton>(AlmanacDialog::ALMANAC_BUTTON_PLANT);
	mPlantButton->SetLabel("[VIEW_PLANTS]");
	mPlantButton->mButtonImage = Sexy::IMAGE_SEEDCHOOSER_BUTTON;
	mPlantButton->mOverImage = nullptr;
	mPlantButton->mDownImage = nullptr;
	mPlantButton->mDisabledImage = Sexy::IMAGE_SEEDCHOOSER_BUTTON_DISABLED;
	mPlantButton->mOverOverlayImage = Sexy::IMAGE_SEEDCHOOSER_BUTTON_GLOW;
	mPlantButton->SetFont(Sexy::FONT_DWARVENTODCRAFT18YELLOW);
	mPlantButton->SetLabelColor(Color::White);
	mPlantButton->SetLabelHiliteColor(Color::White);
	mPlantButton->Resize(130, 345, 156, 42);
	mPlantButton->mTextOffsetY = -1;
	mPlantButton->mParentWidget = this;

	mZombieButton = std::make_unique<GameButton>(AlmanacDialog::ALMANAC_BUTTON_ZOMBIE);
	mZombieButton->SetLabel("[VIEW_ZOMBIES]");
	mZombieButton->Resize(487, 345, 210, 48);
	mZombieButton->mDrawStoneButton = true;
	mZombieButton->mParentWidget = this;

	SetPage(ALMANAC_PAGE_INDEX);
	if (!mApp->mBoard || !mApp->mBoard->mPaused)
		mApp->mMusic->MakeSureMusicIsPlaying(MUSIC_TUNE_CHOOSE_YOUR_SEEDS);
}

AlmanacDialog::~AlmanacDialog()
{
	ClearPlantsAndZombies();
}

void AlmanacDialog::ClearPlantsAndZombies()
{
	if (mPlant)
	{
		mPlant->Die();
		mPlant.reset();
	}
	if (mZombie)
	{
		mZombie->DieNoLoot();
		mZombie.reset();
	}
	for (std::unique_ptr<Zombie>& aZombie : mZombiePerfTest)
	{
		if (aZombie)
		{
			aZombie->DieNoLoot();
			aZombie.reset();
		}
	}
}

void AlmanacDialog::RemovedFromManager(WidgetManager* theWidgetManager)
{
	LawnDialog::RemovedFromManager(theWidgetManager);
	ClearPlantsAndZombies();
}

void AlmanacDialog::SetupPlant()
{
	ClearPlantsAndZombies();
	ResetDescScroll();

	float aPosX = ALMANAC_PLANT_POSITION_X;
	float aPosY = ALMANAC_PLANT_POSITION_Y;
	if (mSelectedSeed == SEED_TALLNUT)				aPosY += 18;
	else if (mSelectedSeed == SEED_COBCANNON)		aPosX -= 40;
	else if (mSelectedSeed == SEED_FLOWERPOT)		aPosY -= 20;
	else if (mSelectedSeed == SEED_INSTANT_COFFEE)	aPosY += 20;
	else if (mSelectedSeed == SEED_GRAVEBUSTER)		aPosY += 55;

	mPlant = std::make_unique<Plant>();
	mPlant->mBoard = nullptr;
	mPlant->mIsOnBoard = false;
	mPlant->PlantInitialize(0, 0, mSelectedSeed, SEED_NONE);
	mPlant->mX = aPosX;
	mPlant->mY = aPosY;
}

void AlmanacDialog::SetupZombie()
{
	ClearPlantsAndZombies();
	ResetDescScroll();

	mZombie = std::make_unique<Zombie>();
	mZombie->mBoard = nullptr;
	mZombie->ZombieInitialize(0, mSelectedZombie, false, nullptr, Zombie::ZOMBIE_WAVE_UI);
	mZombie->mPosX = ALMANAC_ZOMBIE_POSITION_X;
	mZombie->mPosY = ALMANAC_ZOMBIE_POSITION_Y;
}

void AlmanacDialog::SetPage(AlmanacPage thePage)
{
	mOpenPage = thePage;
	mPressedFooterButton = -1;
	ResetDescScroll();
	ClearPlantsAndZombies();

	if (mOpenPage == AlmanacPage::ALMANAC_PAGE_INDEX)
	{
		mPlant = std::make_unique<Plant>();
		mPlant->mBoard = nullptr;
		mPlant->mIsOnBoard = false;
		mPlant->PlantInitialize(0, 0, SeedType::SEED_SUNFLOWER, SeedType::SEED_NONE);
		mPlant->mX = ALMANAC_INDEXPLANT_POSITION_X;
		mPlant->mY = ALMANAC_INDEXPLANT_POSITION_Y;

		mZombie = std::make_unique<Zombie>();
		mZombie->mBoard = nullptr;
		mZombie->ZombieInitialize(0, ZombieType::ZOMBIE_NORMAL, false, nullptr, Zombie::ZOMBIE_WAVE_UI);
		mZombie->mPosX = ALMANAC_INDEXZOMBIE_POSITION_X;
		mZombie->mPosY = ALMANAC_INDEXZOMBIE_POSITION_Y;

		mIndexButton->mBtnNoDraw = true;
		mPlantButton->mBtnNoDraw = false;
		mZombieButton->mBtnNoDraw = false;
	}
	else
	{
		if (mOpenPage == AlmanacPage::ALMANAC_PAGE_PLANTS)
			SetupPlant();
		else if (mOpenPage == AlmanacPage::ALMANAC_PAGE_ZOMBIES)
			SetupZombie();
		else return;

		mIndexButton->mBtnNoDraw = false;
		mPlantButton->mBtnNoDraw = true;
		mZombieButton->mBtnNoDraw = true;
	}
}

void AlmanacDialog::ShowPlant(SeedType theSeedType)
{
	mShowFusionTab = false;
	mSelectedSeed = theSeedType;
	SetPage(ALMANAC_PAGE_PLANTS);
}

void AlmanacDialog::ShowZombie(ZombieType theZombieType)
{
	mSelectedZombie = theZombieType;
	SetPage(ALMANAC_PAGE_ZOMBIES);
}

void AlmanacDialog::ResetDescScroll()
{
	mDescScrollY = 0;
	mDescContentHeight = 0;
	mDescViewHeight = 0;
	mDraggingDesc = false;
}

void AlmanacDialog::ClampDescScroll()
{
	int aMaxScroll = std::max(0, mDescContentHeight - mDescViewHeight);
	mDescScrollY = std::clamp(mDescScrollY, 0, aMaxScroll);
}

Rect AlmanacDialog::GetDescClipRect() const
{
	if (mOpenPage == AlmanacPage::ALMANAC_PAGE_ZOMBIES)
	{
		return Rect(
			ALMANAC_DESC_ZOMBIE_X,
			mSelectedZombie == ZombieType::ZOMBIE_ZAMBONI ? ALMANAC_DESC_ZOMBIE_Y_ZAMBONI : ALMANAC_DESC_ZOMBIE_Y,
			ALMANAC_DESC_ZOMBIE_W,
			ALMANAC_DESC_ZOMBIE_H
		);
	}
	return Rect(ALMANAC_DESC_PLANT_X, ALMANAC_DESC_PLANT_Y, ALMANAC_DESC_PLANT_W, ALMANAC_DESC_PLANT_H);
}

Rect AlmanacDialog::GetFooterButtonVisualRect(int theButtonId) const
{
	switch (theButtonId)
	{
	case ALMANAC_BUTTON_TAB_VANILLA:	return Rect(212, 563, 104, 30);
	case ALMANAC_BUTTON_TAB_FUSION:		return Rect(324, 563, 104, 30);
	case ALMANAC_BUTTON_CARD_STATS:		return Rect(476, 563, 90, 30);
	case ALMANAC_BUTTON_CARD_FLAVOR:	return Rect(574, 563, 90, 30);
	default:							return Rect(0, 0, 0, 0);
	}
}

Rect AlmanacDialog::GetFooterButtonHitRect(int theButtonId) const
{
	switch (theButtonId)
	{
	case ALMANAC_BUTTON_TAB_VANILLA:	return Rect(208, 555, 112, 44);
	case ALMANAC_BUTTON_TAB_FUSION:		return Rect(320, 555, 112, 44);
	case ALMANAC_BUTTON_CARD_STATS:		return Rect(472, 555, 98, 44);
	case ALMANAC_BUTTON_CARD_FLAVOR:	return Rect(570, 555, 98, 44);
	default:							return Rect(0, 0, 0, 0);
	}
}

bool AlmanacDialog::IsFooterButtonVisible(int theButtonId) const
{
	if (mOpenPage == AlmanacPage::ALMANAC_PAGE_PLANTS)
	{
		return theButtonId >= ALMANAC_BUTTON_TAB_VANILLA && theButtonId <= ALMANAC_BUTTON_CARD_FLAVOR;
	}
	if (mOpenPage == AlmanacPage::ALMANAC_PAGE_ZOMBIES)
	{
		return theButtonId == ALMANAC_BUTTON_CARD_STATS || theButtonId == ALMANAC_BUTTON_CARD_FLAVOR;
	}
	return false;
}

int AlmanacDialog::FooterButtonHitTest(int x, int y) const
{
	if (!mMouseVisible)
		return -1;

	for (int aId = ALMANAC_BUTTON_TAB_VANILLA; aId <= ALMANAC_BUTTON_CARD_FLAVOR; ++aId)
	{
		if (IsFooterButtonVisible(aId) && GetFooterButtonHitRect(aId).Contains(x, y))
			return aId;
	}
	return -1;
}

LevelingSystem::PlantFusionType AlmanacDialog::FusionCardHitTest(int x, int y) const
{
	if (!mMouseVisible || mOpenPage != AlmanacPage::ALMANAC_PAGE_PLANTS || !mShowFusionTab)
		return LevelingSystem::PlantFusionType::None;

	for (const FusionCardSlot& aSlot : kFusionOutputSlots)
	{
		if (Rect(aSlot.mX, aSlot.mY, aSlot.mW, aSlot.mH).Contains(x, y))
			return aSlot.mFusion;
	}
	return LevelingSystem::PlantFusionType::None;
}

SeedType AlmanacDialog::FusionIngredientHitTest(int x, int y) const
{
	if (!mMouseVisible || mOpenPage != AlmanacPage::ALMANAC_PAGE_PLANTS || !mShowFusionTab)
		return SeedType::SEED_NONE;

	for (const FusionIngredientSlot& aSlot : kFusionIngredientSlots)
	{
		if (Rect(aSlot.mX, aSlot.mY, aSlot.mW, aSlot.mH).Contains(x, y))
			return aSlot.mSeed;
	}
	return SeedType::SEED_NONE;
}

void AlmanacDialog::DrawFooterToggleButton(Graphics* g, int theButtonId, const std::string& theLabel, bool theActive, bool theHovered, bool thePressed)
{
	Rect aVis = GetFooterButtonVisualRect(theButtonId);
	int aOffsetY = thePressed ? 1 : 0;

	if (theActive)
	{
		// Warm PopCap cream/parchment active tab with subtle gold accent bevel
		DrawWoodChamferPanel(
			g,
			aVis.mX, aVis.mY + aOffsetY, aVis.mWidth, aVis.mHeight,
			Color(56, 36, 18, 255),
			Color(238, 224, 186, 255),
			Color(214, 194, 146, 255),
			Color(255, 248, 222, 200),
			Color(168, 132, 74, 210)
		);
		g->SetColor(Color(208, 158, 52, 210));
		g->FillRect(aVis.mX + 4, aVis.mY + aVis.mHeight - 4 + aOffsetY, aVis.mWidth - 8, 2);
	}
	else
	{
		// Muted walnut wood inactive tab
		DrawWoodChamferPanel(
			g,
			aVis.mX, aVis.mY + aOffsetY, aVis.mWidth, aVis.mHeight,
			Color(38, 24, 14, 255),
			Color(108, 78, 50, 255),
			Color(78, 54, 34, 255),
			Color(156, 120, 82, 130),
			Color(46, 30, 18, 190)
		);
	}

	if (theHovered)
	{
		g->SetColor(theActive ? Color(255, 250, 228, 42) : Color(255, 236, 190, 38));
		g->FillRect(aVis.mX + 2, aVis.mY + 2 + aOffsetY, aVis.mWidth - 4, aVis.mHeight - 4);
	}

	_Font* aFont = Sexy::FONT_BRIANNETOD12;
	int aBaselineY = aVis.mY + aOffsetY + (aVis.mHeight - aFont->GetAscent() / 6 + aFont->GetAscent() - 1) / 2 + 1;
	Color aTextColor = theActive ? Color(48, 34, 18, 255) : Color(230, 212, 176, 255);
	if (!theActive)
	{
		PvzpDrawString(g, theLabel, aVis.mX + aVis.mWidth / 2 + 1, aBaselineY + 1, aFont, Color(30, 18, 10, 175), DS_ALIGN_CENTER);
	}
	PvzpDrawString(g, theLabel, aVis.mX + aVis.mWidth / 2, aBaselineY, aFont, aTextColor, DS_ALIGN_CENTER);
}

void AlmanacDialog::DrawClippedDescription(Graphics* g, const std::string& theText, const Rect& theRect, DrawStringJustification theAlign)
{
	std::string aTranslated(PvzpStringTranslate(theText));
	aTranslated = StripTrailingNewlines(aTranslated);

	_Font* aFont = Sexy::FONT_BRIANNETOD12;
	const Color aDefaultColor(40, 50, 90);

	// Measure BEFORE applying clip rect so PvzpDrawStringWrappedHelper does not skip off-screen lines.
	int aContentHeight = PvzpDrawStringWrappedHelper(g, aTranslated, theRect, aFont, aDefaultColor, theAlign, false);
	mDescContentHeight = std::max(0, aContentHeight);
	mDescViewHeight = theRect.mHeight;
	ClampDescScroll();

	Rect aDrawRect = theRect;
	if (theAlign == DS_ALIGN_CENTER_VERTICAL_MIDDLE && mDescContentHeight <= theRect.mHeight)
	{
		aDrawRect.mY += (theRect.mHeight - mDescContentHeight) / 2;
	}
	else
	{
		aDrawRect.mY -= mDescScrollY;
	}

	g->SetClipRect(theRect);
	PvzpDrawStringWrappedHelper(g, aTranslated, aDrawRect, aFont, aDefaultColor, theAlign, true);
	g->ClearClipRect();

	// Subtle 4px wooden scrollbar when content overflows the safe parchment box.
	if (mDescContentHeight > mDescViewHeight && mDescViewHeight > 0)
	{
		int aMaxScroll = mDescContentHeight - mDescViewHeight;
		g->SetColor(Color(76, 52, 30, 105));
		g->FillRect(ALMANAC_SCROLLBAR_X, theRect.mY, ALMANAC_SCROLLBAR_W, theRect.mHeight);
		g->SetColor(Color(52, 34, 18, 120));
		g->FillRect(ALMANAC_SCROLLBAR_X, theRect.mY, ALMANAC_SCROLLBAR_W, 1);
		g->FillRect(ALMANAC_SCROLLBAR_X, theRect.mY + theRect.mHeight - 1, ALMANAC_SCROLLBAR_W, 1);

		int aThumbH = std::max(20, (theRect.mHeight * theRect.mHeight) / mDescContentHeight);
		int aTravel = std::max(1, theRect.mHeight - aThumbH);
		int aThumbY = theRect.mY + (mDescScrollY * aTravel) / aMaxScroll;
		g->SetColor(Color(112, 78, 42, 220));
		g->FillRect(ALMANAC_SCROLLBAR_X, aThumbY, ALMANAC_SCROLLBAR_W, aThumbH);
		g->SetColor(Color(198, 162, 102, 215));
		g->FillRect(ALMANAC_SCROLLBAR_X + 1, aThumbY + 1, ALMANAC_SCROLLBAR_W - 2, std::max(1, aThumbH - 2));
	}
}

void AlmanacDialog::DrawFusionGrid(Graphics* g, bool theIsChinese)
{
	// Subtle translucent walnut inset tray preserving the native Almanac wood grain.
	DrawWoodChamferPanel(
		g,
		22, 88, 422, 372,
		Color(58, 38, 22, 190),
		Color(54, 38, 22, 108),
		Color(44, 30, 18, 128),
		Color(172, 136, 86, 95),
		Color(32, 20, 12, 140)
	);

	// Soft parchment-tone horizontal row dividers between the 5 recipe rows.
	g->SetColor(Color(186, 152, 102, 110));
	g->FillRect(32, 164, 402, 1);
	g->FillRect(32, 237, 402, 1);
	g->FillRect(32, 310, 402, 1);
	g->FillRect(32, 383, 402, 1);

	int aMouseX = mApp->mWidgetManager->mLastMouseX;
	int aMouseY = mApp->mWidgetManager->mLastMouseY;
	LevelingSystem::PlantFusionType aHoverFusion = FusionCardHitTest(aMouseX, aMouseY);
	SeedType aHoverIngSeed = FusionIngredientHitTest(aMouseX, aMouseY);

	// Draw clickable mini vanilla ingredient packets (dimmed if not yet unlocked, never hidden).
	for (const FusionIngredientSlot& aSlot : kFusionIngredientSlots)
	{
		bool aUnlocked = mApp->HasSeedType(aSlot.mSeed);
		DrawSeedPacketScaled(
			g,
			static_cast<float>(aSlot.mX),
			static_cast<float>(aSlot.mY),
			aSlot.mW,
			aSlot.mH,
			aSlot.mSeed,
			aUnlocked ? 255 : 145
		);
		if (aSlot.mSeed == aHoverIngSeed && Rect(aSlot.mX, aSlot.mY, aSlot.mW, aSlot.mH).Contains(aMouseX, aMouseY))
		{
			g->SetDrawMode(Graphics::DRAWMODE_ADDITIVE);
			g->SetColor(Color(255, 240, 190, 90));
			g->FillRect(aSlot.mX, aSlot.mY, aSlot.mW, aSlot.mH);
			g->SetDrawMode(Graphics::DRAWMODE_NORMAL);
		}
	}

	// Row operator glyphs ('+', '=', '→') centered on exact card midlines.
	DrawRecipeGlyph(g, "+",  82, 126);
	DrawRecipeGlyph(g, "=", 142, 126);
	DrawRecipeGlyph(g, "+",  82, 199);
	DrawRecipeGlyph(g, "=", 142, 199);
	DrawRecipeGlyph(g, "+",  82, 272);
	DrawRecipeGlyph(g, "=", 142, 272);
	DrawRecipeGlyph(g, "+",  71, 345);
	DrawRecipeGlyph(g, "→", 121, 345);
	DrawRecipeGlyph(g, "+", 176, 345);
	DrawRecipeGlyph(g, "→", 227, 345);
	DrawRecipeGlyph(g, "+", 282, 345);
	DrawRecipeGlyph(g, "=", 333, 345);
	DrawRecipeGlyph(g, "+",  82, 418);
	DrawRecipeGlyph(g, "=", 142, 418);

	// Draw all 7 v2 fusion output cards using LevelingVfx::DrawV2FusionCard.
	for (const FusionCardSlot& aSlot : kFusionOutputSlots)
	{
		bool aSelected = (aSlot.mFusion == mSelectedFusion);
		bool aHovered = (aSlot.mFusion == aHoverFusion);

		if (aSelected)
		{
			g->SetColor(Color(246, 208, 102, 235));
			g->FillRect(aSlot.mX - 2, aSlot.mY - 2, aSlot.mW + 4, aSlot.mH + 4);
			g->SetColor(Color(72, 46, 20, 255));
			g->FillRect(aSlot.mX - 1, aSlot.mY - 1, aSlot.mW + 2, aSlot.mH + 2);
		}

		LevelingVfx::DrawV2FusionCard(g, aSlot.mFusion, aSlot.mX, aSlot.mY, aSlot.mW, aSlot.mH);

		if ((aSelected || aHovered) && Sexy::IMAGE_SEEDPACKETFLASH != nullptr &&
			Sexy::IMAGE_SEEDPACKETFLASH->mWidth > 0 && Sexy::IMAGE_SEEDPACKETFLASH->mHeight > 0)
		{
			g->SetDrawMode(Graphics::DRAWMODE_ADDITIVE);
			g->SetColorizeImages(true);
			g->SetColor(Color(255, 244, 198, aHovered ? 135 : 85));
			g->DrawImage(
				Sexy::IMAGE_SEEDPACKETFLASH,
				Rect(aSlot.mX, aSlot.mY, aSlot.mW, aSlot.mH),
				Rect(0, 0, Sexy::IMAGE_SEEDPACKETFLASH->mWidth, Sexy::IMAGE_SEEDPACKETFLASH->mHeight)
			);
			g->SetColorizeImages(false);
			g->SetDrawMode(Graphics::DRAWMODE_NORMAL);
		}
	}

	// Right-side row annotations (name + total Sun cost)
	_Font* aFont = Sexy::FONT_BRIANNETOD12;
	const Color aTitleCol(248, 232, 186, 255);
	const Color aSubCol(210, 224, 240, 255);
	const Color aShadowCol(28, 18, 10, 185);
	const auto aDrawRowText = [&](int theX, int theY, const std::string& theText, const Color& theColor) {
		PvzpDrawString(g, theText, theX + 1, theY + 1, aFont, aShadowCol, DS_ALIGN_LEFT);
		PvzpDrawString(g, theText, theX, theY, aFont, theColor, DS_ALIGN_LEFT);
	};

	const LevelingSystem::V2FusionMeta* aM0 = LevelingSystem::GetV2FusionMetaByIndex(0);
	const LevelingSystem::V2FusionMeta* aM1 = LevelingSystem::GetV2FusionMetaByIndex(1);
	const LevelingSystem::V2FusionMeta* aM2 = LevelingSystem::GetV2FusionMetaByIndex(2);
	const LevelingSystem::V2FusionMeta* aM3 = LevelingSystem::GetV2FusionMetaByIndex(3);
	const LevelingSystem::V2FusionMeta* aM4 = LevelingSystem::GetV2FusionMetaByIndex(4);
	const LevelingSystem::V2FusionMeta* aM5 = LevelingSystem::GetV2FusionMetaByIndex(5);
	const LevelingSystem::V2FusionMeta* aM6 = LevelingSystem::GetV2FusionMetaByIndex(6);

	if (aM0)
	{
		aDrawRowText(208, 120, theIsChinese ? std::format("① {}", aM0->mNameZh) : std::format("1. {}", aM0->mNameEn), aTitleCol);
		aDrawRowText(208, 140, theIsChinese ? std::format("{}总价 · 穿透霜雾", aM0->mTotalSunCost) : std::format("{} Sun · Frost Mist", aM0->mTotalSunCost), aSubCol);
	}
	if (aM1)
	{
		aDrawRowText(208, 193, theIsChinese ? std::format("② {}", aM1->mNameZh) : std::format("2. {}", aM1->mNameEn), aTitleCol);
		aDrawRowText(208, 213, theIsChinese ? std::format("{}总价 · 3×3冰雾", aM1->mTotalSunCost) : std::format("{} Sun · 3x3 Frost", aM1->mTotalSunCost), aSubCol);
	}
	if (aM2)
	{
		aDrawRowText(208, 266, theIsChinese ? std::format("③ {}", aM2->mNameZh) : std::format("3. {}", aM2->mNameEn), aTitleCol);
		aDrawRowText(208, 286, theIsChinese ? std::format("{}总价 · 3×3雾+8向黄油", aM2->mTotalSunCost) : std::format("{} Sun · 3x3+8-Way", aM2->mTotalSunCost), aSubCol);
	}
	if (aM3 && aM6 && aM4)
	{
		aDrawRowText(386, 338, theIsChinese ? "④ 三阶" : "4. T3", aTitleCol);
		aDrawRowText(386, 358, theIsChinese ? std::format("总{}", aM4->mTotalSunCost) : std::format("{}", aM4->mTotalSunCost), aSubCol);
	}
	if (aM5)
	{
		aDrawRowText(208, 412, theIsChinese ? std::format("⑤ {}", aM5->mNameZh) : std::format("5. {}", aM5->mNameEn), aTitleCol);
		aDrawRowText(208, 432, theIsChinese ? std::format("{}总价 · 产光+回血", aM5->mTotalSunCost) : std::format("{} Sun · Sun+Heal", aM5->mTotalSunCost), aSubCol);
	}

	// Bottom 80px PopCap parchment-in-wood info banner documenting the Global Metal Ladder Tool.
	// Using light cream parchment ensures native {KEYWORD}/{STAT}/{AQUATIC}/{NORMAL} colors remain high-contrast.
	DrawWoodChamferPanel(
		g,
		26, 468, 414, 80,
		Color(56, 36, 18, 255),
		Color(242, 228, 192, 246),
		Color(226, 208, 166, 248),
		Color(255, 250, 232, 210),
		Color(178, 146, 98, 210)
	);
	g->SetColor(Color(168, 134, 84, 135));
	g->DrawRect(30, 472, 406, 72);

	DrawLadderToolIcon(g, 36, 480, 44, 56);

	const int aLadderCdSec = LevelingSystem::LADDER_TOOL_COOLDOWN_CS / 100;
	std::string aBannerText;
	if (theIsChinese)
	{
		aBannerText = std::format(
			"{{KEYWORD}}全局道具【铁梯】：{{STAT}}键 T{{NORMAL}} · {{STAT}}{}阳光 / {}s冷却{{NORMAL}}\n"
			"{{NORMAL}}用法：架在南瓜/坚果/高坚果；点梯或铲子优先拆梯{{NORMAL}}\n"
			"{{AQUATIC}}提示：我方磁力菇仍会吸梯 · 玉米加农炮保持原版{{NORMAL}}",
			LevelingSystem::LADDER_TOOL_COST,
			aLadderCdSec
		);
	}
	else
	{
		aBannerText = std::format(
			"{{KEYWORD}}Global Tool [Ladder]: {{STAT}}Key T{{NORMAL}} · {{STAT}}{} Sun / {}s CD{{NORMAL}}\n"
			"{{NORMAL}}Use: Pumpkin/Nut; click ladder or Shovel removes first{{NORMAL}}\n"
			"{{AQUATIC}}Note: Magnet-shroom pulls ladders · Cob stays vanilla{{NORMAL}}",
			LevelingSystem::LADDER_TOOL_COST,
			aLadderCdSec
		);
	}
	g->SetClipRect(Rect(88, 476, 344, 66));
	PvzpDrawStringWrapped(g, aBannerText, Rect(88, 478, 344, 64), Sexy::FONT_BRIANNETOD12, Color(40, 50, 90), DS_ALIGN_LEFT);
	g->ClearClipRect();
}

void AlmanacDialog::DrawFusionDetailCard(Graphics* g, bool theIsChinese)
{
	const LevelingSystem::V2FusionMeta* aMeta = LevelingSystem::GetV2FusionMeta(mSelectedFusion);
	if (!aMeta)
		aMeta = LevelingSystem::GetV2FusionMetaByIndex(0);
	if (!aMeta)
		return;

	// Native Almanac day/night backdrop matching the fusion plant's habitat.
	g->DrawImage(aMeta->mIsNocturnal ? Sexy::IMAGE_ALMANAC_GROUNDNIGHT : Sexy::IMAGE_ALMANAC_GROUNDDAY, 521, 107);

	// Gentle deterministic 100Hz idle breathing (zero RNG, zero opaque portrait stickers).
	float aTimeSec = static_cast<float>(mAnimCounter) * 0.01f;
	float aBreath = std::sin(aTimeSec * 2.4f);
	float aScale = 1.0f + aBreath * 0.018f;
	// Bottom-center foot anchor aligned with plant shadow (212..224).
	float aCenterX = 618.0f + static_cast<float>(aMeta->mAlmanacOffsetX);
	float aFootY = 222.0f + static_cast<float>(aMeta->mAlmanacOffsetY);

	if (Sexy::IMAGE_PLANTSHADOW != nullptr)
	{
		g->SetColorizeImages(true);
		g->SetColor(Color(255, 255, 255, 165));
		float aShadowW = static_cast<float>(Sexy::IMAGE_PLANTSHADOW->mWidth);
		g->DrawImageF(Sexy::IMAGE_PLANTSHADOW, aCenterX - aShadowW * 0.5f, 212.0f + static_cast<float>(aMeta->mAlmanacOffsetY));
		g->SetColorizeImages(false);
	}

	g->SetClipRect(Rect(521, 107, 195, 148));
	LevelingVfx::DrawV2FusionSprite(g, mSelectedFusion, aCenterX, aFootY, aScale, 1.0f);
	g->ClearClipRect();

	g->DrawImage(Sexy::IMAGE_ALMANAC_PLANTCARD, 459, 86);

	std::string aName = theIsChinese ? aMeta->mNameZh : aMeta->mNameEn;
	PvzpDrawString(g, aName, 617, 288, Sexy::FONT_DWARVENTODCRAFT18YELLOW, Color::White, DS_ALIGN_CENTER);

	std::string aBody;
	if (mShowGrowthStats)
	{
		aBody = LevelingSystem::GetV2FusionAlmanacGrowthText(mSelectedFusion, theIsChinese);
		aBody += BuildMissingIngredientsNote(mApp, aMeta, theIsChinese);
	}
	else
	{
		aBody = BuildFusionFlavorText(mApp, aMeta, theIsChinese);
	}
	DrawClippedDescription(g, aBody, Rect(ALMANAC_DESC_PLANT_X, ALMANAC_DESC_PLANT_Y, ALMANAC_DESC_PLANT_W, ALMANAC_DESC_PLANT_H), DS_ALIGN_LEFT);

	std::string aCostStr = theIsChinese
		? std::format("{{KEYWORD}}总价：{{STAT}}{}{{NORMAL}}", aMeta->mTotalSunCost)
		: std::format("{{KEYWORD}}Total: {{STAT}}{}{{NORMAL}}", aMeta->mTotalSunCost);
	PvzpDrawStringWrapped(g, aCostStr, Rect(485, 520, 134, 50), Sexy::FONT_BRIANNETOD12, Color::White, DS_ALIGN_LEFT);

	std::string aRechargeStr = PvzpReplaceString(
		"{KEYWORD}{WAIT_TIME}: {STAT}{WAIT_TIME_LENGTH}",
		"{WAIT_TIME_LENGTH}",
		aMeta->mCatalystRechargeCs == 750 ? "[WAIT_TIME_SHORT]" : aMeta->mCatalystRechargeCs == 3000 ? "[WAIT_TIME_LONG]" : "[WAIT_TIME_VERY_LONG]"
	);
	aRechargeStr = PvzpReplaceString(aRechargeStr, "{WAIT_TIME}", "[WAIT_TIME]");
	PvzpDrawStringWrapped(g, aRechargeStr, Rect(600, 520, 139, 50), Sexy::FONT_BRIANNETOD12, Color(40, 50, 90), DS_ALIGN_RIGHT);
}

void AlmanacDialog::Update()
{
	++mAnimCounter;
	mCloseButton->Update();
	mIndexButton->Update();
	mPlantButton->Update();
	mZombieButton->Update();
	if (mPlant) mPlant->Update();
	if (mZombie) mZombie->Update();
	for (const std::unique_ptr<Zombie>& aZombie : mZombiePerfTest)
	{
		if (aZombie)
		{
			aZombie->Update();
		}
	}

	int aMouseX = mApp->mWidgetManager->mLastMouseX;
	int aMouseY = mApp->mWidgetManager->mLastMouseY;
	if (SeedHitTest(aMouseX, aMouseY) != SeedType::SEED_NONE ||
		ZombieHitTest(aMouseX, aMouseY) != ZombieType::ZOMBIE_INVALID ||
		FooterButtonHitTest(aMouseX, aMouseY) >= 0 ||
		FusionCardHitTest(aMouseX, aMouseY) != LevelingSystem::PlantFusionType::None ||
		FusionIngredientHitTest(aMouseX, aMouseY) != SeedType::SEED_NONE ||
		mCloseButton->IsMouseOver() || mIndexButton->IsMouseOver() || mPlantButton->IsMouseOver() || mZombieButton->IsMouseOver())
	{
		mApp->SetCursor(CURSOR_HAND);
	}
	else
	{
		mApp->SetCursor(CURSOR_POINTER);
	}

	mApp->mPoolEffect->PoolEffectUpdate();
	MarkDirty();
}

ZombieType AlmanacDialog::GetZombieType(int theIndex)
{
	return theIndex < NUM_ZOMBIE_TYPES ? (ZombieType)theIndex : ZOMBIE_INVALID;
}

void AlmanacDialog::DrawIndex(Graphics* g)
{
	g->DrawImage(Sexy::IMAGE_ALMANAC_INDEXBACK, 0, 0);
	PvzpDrawString(g, "[SUBURBAN_ALMANAC_INDEX]", BOARD_WIDTH / 2, 60, Sexy::FONT_HOUSEOFTERROR28, Color(220, 220, 220), DrawStringJustification::DS_ALIGN_CENTER);

	if (mPlant)
	{
		Graphics aPlantGraphics = Graphics(*g);
		mPlant->BeginDraw(&aPlantGraphics);
		mPlant->Draw(&aPlantGraphics);
	}
	if (mZombie)
	{
		Graphics aZombieGraphics = Graphics(*g);
		mZombie->BeginDraw(&aZombieGraphics);
		mZombie->Draw(&aZombieGraphics);
	}
}

void AlmanacDialog::DrawPlants(Graphics* g)
{
	g->DrawImage(Sexy::IMAGE_ALMANAC_PLANTBACK, 0, 0);
	PvzpDrawString(g, "[SUBURBAN_ALMANAC_PLANTS]", BOARD_WIDTH / 2, 48, Sexy::FONT_HOUSEOFTERROR20, Color(213, 159, 43), DrawStringJustification::DS_ALIGN_CENTER);

	const bool aIsChinese = LevelingSystem::IsChineseLocaleActive();
	if (mShowFusionTab)
	{
		DrawFusionGrid(g, aIsChinese);
		DrawFusionDetailCard(g, aIsChinese);
		return;
	}

	SeedType aSeedMouseOn = SeedHitTest(mApp->mWidgetManager->mLastMouseX, mApp->mWidgetManager->mLastMouseY);
	for (SeedType aSeedType = SeedType::SEED_PEASHOOTER; aSeedType < NUM_ALMANAC_SEEDS; aSeedType = (SeedType)(aSeedType + 1))
	{
		int aPosX, aPosY;
		GetSeedPosition(aSeedType, aPosX, aPosY);
		if (mApp->HasSeedType(aSeedType))
		{
			if (aSeedType == SeedType::SEED_IMITATER)
			{
				if (aSeedType == aSeedMouseOn)
					g->DrawImage(Sexy::IMAGE_ALMANAC_IMITATER, aPosX, aPosY);
				g->DrawImage(Sexy::IMAGE_ALMANAC_IMITATER, aPosX, aPosY);
			}
			else
			{
				DrawSeedPacket(g, aPosX, aPosY, aSeedType, SeedType::SEED_NONE, 0, 255, true, false);
				if (aSeedType == aSeedMouseOn)
					g->DrawImage(Sexy::IMAGE_SEEDPACKETFLASH, aPosX, aPosY);
			}
		}
	}

	if (mSelectedSeed == SeedType::SEED_LILYPAD || mSelectedSeed == SeedType::SEED_TANGLEKELP ||
		mSelectedSeed == SeedType::SEED_CATTAIL || mSelectedSeed == SeedType::SEED_SEASHROOM)
	{
		bool aNight = mSelectedSeed == SeedType::SEED_SEASHROOM;
		g->DrawImage(aNight ? Sexy::IMAGE_ALMANAC_GROUNDNIGHTPOOL : Sexy::IMAGE_ALMANAC_GROUNDPOOL, 521, 107);

		if (mApp->Is3DAccelerated())
		{
			g->SetClipRect(475, 0, 397, 500);
			g->mTransY -= 145;
			mApp->mPoolEffect->PoolEffectDraw(g, aNight);
			g->mTransY += 145;
			g->ClearClipRect();
		}
	}
	else
	{
		g->DrawImage(
			Plant::IsNocturnal(mSelectedSeed) || mSelectedSeed == SeedType::SEED_GRAVEBUSTER || mSelectedSeed == SeedType::SEED_PLANTERN ? Sexy::IMAGE_ALMANAC_GROUNDNIGHT :
			mSelectedSeed == SeedType::SEED_FLOWERPOT ? Sexy::IMAGE_ALMANAC_GROUNDROOF : Sexy::IMAGE_ALMANAC_GROUNDDAY,
			521, 107
		);
	}

	if (mPlant)
	{
		Graphics aPlantGraphics = Graphics(*g);
		mPlant->BeginDraw(&aPlantGraphics);
		mPlant->Draw(&aPlantGraphics);
	}

	g->DrawImage(Sexy::IMAGE_ALMANAC_PLANTCARD, 459, 86);
	const PlantDefinition& aPlantDef = GetPlantDefinition(mSelectedSeed);
	std::string aName = Plant::GetNameString(mSelectedSeed, SEED_NONE);
	PvzpDrawString(g, aName, 617, 288, Sexy::FONT_DWARVENTODCRAFT18YELLOW, Color::White, DS_ALIGN_CENTER);

	std::string aDescriptionText = mShowGrowthStats
		? LevelingSystem::GetPlantAlmanacGrowthText(mSelectedSeed, aIsChinese)
		: std::format("[{}_DESCRIPTION]", aPlantDef.mPlantName);
	DrawClippedDescription(g, aDescriptionText, Rect(ALMANAC_DESC_PLANT_X, ALMANAC_DESC_PLANT_Y, ALMANAC_DESC_PLANT_W, ALMANAC_DESC_PLANT_H), DS_ALIGN_LEFT);

	if (mSelectedSeed != SeedType::SEED_IMITATER)
	{
		std::string aCostStr = PvzpReplaceString(std::format("{{KEYWORD}}{{COST}}:{{STAT}} {}", aPlantDef.mSeedCost), "{COST}", "[COST]");
		PvzpDrawStringWrapped(g, aCostStr, Rect(485, 520, 134, 50), Sexy::FONT_BRIANNETOD12, Color::White, DS_ALIGN_LEFT);

		std::string aRechargeStr = PvzpReplaceString(
			"{KEYWORD}{WAIT_TIME}: {STAT}{WAIT_TIME_LENGTH}",
			"{WAIT_TIME_LENGTH}",
			aPlantDef.mRefreshTime == 750 ? "[WAIT_TIME_SHORT]" : aPlantDef.mRefreshTime == 3000 ? "[WAIT_TIME_LONG]" : "[WAIT_TIME_VERY_LONG]"
		);
		aRechargeStr = PvzpReplaceString(aRechargeStr, "{WAIT_TIME}", "[WAIT_TIME]");
		PvzpDrawStringWrapped(g, aRechargeStr, Rect(600, 520, 139, 50), Sexy::FONT_BRIANNETOD12, Color(40, 50, 90), DS_ALIGN_RIGHT);
	}
}

void AlmanacDialog::DrawZombies(Graphics* g)
{
	g->DrawImage(Sexy::IMAGE_ALMANAC_ZOMBIEBACK, 0, 0);
	PvzpDrawString(g, "[SUBURBAN_ALMANAC_ZOMBIES]", BOARD_WIDTH / 2, 54, Sexy::FONT_DWARVENTODCRAFT24, Color(0, 196, 0), DS_ALIGN_CENTER);

	ZombieType aZombieMouseOn = ZombieHitTest(mApp->mWidgetManager->mLastMouseX, mApp->mWidgetManager->mLastMouseY);
	for (int i = 0; i < NUM_ALMANAC_ZOMBIES; i++)
	{
		ZombieType aZombieType = GetZombieType(i);
		int aPosX, aPosY;
		GetZombiePosition(aZombieType, aPosX, aPosY);
		if (aZombieType != ZombieType::ZOMBIE_INVALID)
		{
			if (!ZombieIsShown(aZombieType))
				g->DrawImage(Sexy::IMAGE_ALMANAC_ZOMBIEBLANK, aPosX, aPosY);
			else
			{
				g->DrawImage(Sexy::IMAGE_ALMANAC_ZOMBIEWINDOW, aPosX, aPosY);
				if (aZombieType == aZombieMouseOn)
				{
					g->SetDrawMode(Graphics::DRAWMODE_ADDITIVE);
					g->SetColor(Color(255, 255, 255, 48));
					g->SetColorizeImages(true);
					g->DrawImage(Sexy::IMAGE_ALMANAC_ZOMBIEWINDOW, aPosX, aPosY);
					g->SetDrawMode(Graphics::DRAWMODE_NORMAL);
					g->SetColorizeImages(false);
				}

				ZombieType aZombieTypeToDraw = aZombieType;
				Graphics aZombieGraphics = Graphics(*g);
				aZombieGraphics.SetClipRect(aPosX + 2, aPosY + 2, 72, 72);
				aZombieGraphics.Translate(aPosX + 1, aPosY - 6);
				aZombieGraphics.mScaleX = 0.5f;
				aZombieGraphics.mScaleY = 0.5f;
				switch (aZombieType)
				{
				case ZombieType::ZOMBIE_POLEVAULTER:
					aZombieGraphics.TranslateF(2, -3);
					aZombieTypeToDraw = ZombieType::ZOMBIE_CACHED_POLEVAULTER_WITH_POLE;		break;
				case ZombieType::ZOMBIE_FLAG:			aZombieGraphics.TranslateF(2, 10);	break;
				case ZombieType::ZOMBIE_TRAFFIC_CONE:	aZombieGraphics.TranslateF(0, 12);	break;
				case ZombieType::ZOMBIE_PAIL:			aZombieGraphics.TranslateF(0, 9);		break;
				case ZombieType::ZOMBIE_FOOTBALL:		aZombieGraphics.TranslateF(-15, -1);	break;
				case ZombieType::ZOMBIE_ZAMBONI:		aZombieGraphics.TranslateF(0, 3);		break;
				case ZombieType::ZOMBIE_DOLPHIN_RIDER:	aZombieGraphics.TranslateF(-2, -10);	break;
				case ZombieType::ZOMBIE_POGO:			aZombieGraphics.TranslateF(0, -3);	break;
				case ZombieType::ZOMBIE_GARGANTUAR:		aZombieGraphics.TranslateF(15, 17);	break;
				case ZombieType::ZOMBIE_IMP:			aZombieGraphics.TranslateF(-8, -7);	break;
				case ZombieType::ZOMBIE_BUNGEE:			aZombieGraphics.TranslateF(-4, 3);	break;
				case ZombieType::ZOMBIE_DANCER:			aZombieGraphics.TranslateF(0, 15);	break;
				case ZombieType::ZOMBIE_BACKUP_DANCER:	aZombieGraphics.TranslateF(-4, 20);	break;
				case ZombieType::ZOMBIE_SNORKEL:		aZombieGraphics.TranslateF(-10, 0);	break;
				case ZombieType::ZOMBIE_YETI:			aZombieGraphics.TranslateF(0, 4);		break;
				case ZombieType::ZOMBIE_CATAPULT:		aZombieGraphics.TranslateF(-24, -1);	break;
				case ZombieType::ZOMBIE_BOBSLED:		aZombieGraphics.TranslateF(0, -8);	break;
				case ZombieType::ZOMBIE_LADDER:			aZombieGraphics.TranslateF(0, -3);	break;
				default: break;
				}
				if (ZombieHasSilhouette(aZombieType))
				{
					aZombieGraphics.SetColor(Color(0, 0, 0, 40));
					aZombieGraphics.SetColorizeImages(true);
				}
				mApp->mReanimatorCache->DrawCachedZombie(&aZombieGraphics, 0, 0, aZombieTypeToDraw);
				aZombieGraphics.SetColorizeImages(false);

				g->DrawImage(Sexy::IMAGE_ALMANAC_ZOMBIEWINDOW2, aPosX, aPosY);
				if (aZombieType == aZombieMouseOn)
				{
					g->SetDrawMode(Graphics::DRAWMODE_ADDITIVE);
					g->SetColor(Color(255, 255, 255, 48));
					g->SetColorizeImages(true);
					g->DrawImage(Sexy::IMAGE_ALMANAC_ZOMBIEWINDOW2, aPosX, aPosY);
					g->SetDrawMode(Graphics::DRAWMODE_NORMAL);
					g->SetColorizeImages(false);
				}
			}
		}
	}

	g->DrawImage(mZombie->mZombieType == ZombieType::ZOMBIE_ZAMBONI || mZombie->mZombieType == ZombieType::ZOMBIE_BOBSLED ?
		Sexy::IMAGE_ALMANAC_GROUNDICE : Sexy::IMAGE_ALMANAC_GROUNDDAY, 518, 110);
	if (mZombie && !ZombieHasSilhouette(mZombie->mZombieType))
	{
		Graphics aZombieGraphics = Graphics(*g);
		mZombie->BeginDraw(&aZombieGraphics);
		aZombieGraphics.SetClipRect(-42, -51, 197, 187);
		switch (mZombie->mZombieType)
		{
		case ZombieType::ZOMBIE_ZAMBONI:		aZombieGraphics.TranslateF(-30, 5);		break;
		case ZombieType::ZOMBIE_GARGANTUAR:		aZombieGraphics.TranslateF(0, 40);		break;
		case ZombieType::ZOMBIE_FOOTBALL:		aZombieGraphics.TranslateF(-10, 0);		break;
		case ZombieType::ZOMBIE_BALLOON:		aZombieGraphics.TranslateF(0, -20);		break;
		case ZombieType::ZOMBIE_BUNGEE:			aZombieGraphics.TranslateF(15, 0);		break;
		case ZombieType::ZOMBIE_CATAPULT:		aZombieGraphics.TranslateF(-10, 0);		break;
		case ZombieType::ZOMBIE_BOSS:			aZombieGraphics.TranslateF(-540, -175);	break;
		default: break;
		}
		if (mZombie->mZombieType != ZombieType::ZOMBIE_BUNGEE && mZombie->mZombieType != ZombieType::ZOMBIE_BOSS &&
			mZombie->mZombieType != ZombieType::ZOMBIE_ZAMBONI && mZombie->mZombieType != ZombieType::ZOMBIE_CATAPULT)
			mZombie->DrawShadow(&aZombieGraphics);
		mZombie->Draw(&aZombieGraphics);
	}
	g->DrawImage(Sexy::IMAGE_ALMANAC_ZOMBIECARD, 455, 78);

	const ZombieDefinition& aZombieDef = GetZombieDefinition(mSelectedZombie);
	std::string aName = ZombieHasSilhouette(mSelectedZombie) ? "???" : std::format("[{}]", aZombieDef.mZombieName);
	PvzpDrawString(g, aName, 613, 362, Sexy::FONT_DWARVENTODCRAFT18GREENINSET, Color(190, 255, 235, 255), DS_ALIGN_CENTER);

	const bool aIsChinese = LevelingSystem::IsChineseLocaleActive();
	std::string aDescription;
	DrawStringJustification aAlign;
	if (ZombieHasDescription(mSelectedZombie))
	{
		if (mShowGrowthStats)
			aDescription = LevelingSystem::GetZombieAlmanacGrowthText(mSelectedZombie, aIsChinese);
		else
			aDescription = PvzpStringTranslate(std::format("[{}_DESCRIPTION]", aZombieDef.mZombieName));
		aAlign = DS_ALIGN_LEFT;
	}
	else
	{
		aDescription = "[NOT_ENCOUNTERED_YET]";
		aAlign = DS_ALIGN_CENTER_VERTICAL_MIDDLE;
	}
	for (PvzpStringListFormat& aFormat : gLawnStringFormats)
	{
		if (TestBit(aFormat.mFormatFlags, PvzpStringFormatFlag::PVZP_FORMAT_HIDE_UNTIL_MAGNETSHROOM))
		{
			if (mApp->HasSeedType(SeedType::SEED_MAGNETSHROOM))
			{
				aFormat.mNewColor.mAlpha = 255;
				aFormat.mLineSpacingOffset = 0;
			}
			else
			{
				aFormat.mNewColor.mAlpha = 0;
				aFormat.mLineSpacingOffset = -17;
			}
		}
	}
	// Clipped + scrollable parchment box (fixes PvzpDrawStringWrapped overflow and keeps bottom <= 545).
	DrawClippedDescription(
		g,
		aDescription,
		Rect(ALMANAC_DESC_ZOMBIE_X, mSelectedZombie == ZombieType::ZOMBIE_ZAMBONI ? ALMANAC_DESC_ZOMBIE_Y_ZAMBONI : ALMANAC_DESC_ZOMBIE_Y, ALMANAC_DESC_ZOMBIE_W, ALMANAC_DESC_ZOMBIE_H),
		aAlign
	);
}

void AlmanacDialog::Draw(Graphics* g)
{
	g->SetLinearBlend(true);
	switch (mOpenPage)
	{
	case AlmanacPage::ALMANAC_PAGE_INDEX:	DrawIndex(g);	break;
	case AlmanacPage::ALMANAC_PAGE_PLANTS:	DrawPlants(g);	break;
	case AlmanacPage::ALMANAC_PAGE_ZOMBIES:	DrawZombies(g);	break;
	}

	for (const std::unique_ptr<Zombie>& aZombie : mZombiePerfTest)
	{
		if (aZombie)
		{
			Graphics aTestGraphics = Graphics(*g);
			aZombie->Draw(&aTestGraphics);
		}
	}

	mCloseButton->Draw(g);
	mIndexButton->Draw(g);
	mPlantButton->Draw(g);
	mZombieButton->Draw(g);

	if (mOpenPage == AlmanacPage::ALMANAC_PAGE_PLANTS || mOpenPage == AlmanacPage::ALMANAC_PAGE_ZOMBIES)
	{
		const bool aIsChinese = LevelingSystem::IsChineseLocaleActive();
		int aHoverBtn = FooterButtonHitTest(mApp->mWidgetManager->mLastMouseX, mApp->mWidgetManager->mLastMouseY);
		if (mOpenPage == AlmanacPage::ALMANAC_PAGE_PLANTS)
		{
			DrawFooterToggleButton(
				g,
				ALMANAC_BUTTON_TAB_VANILLA,
				aIsChinese ? "原版(49)" : "Classic",
				!mShowFusionTab,
				aHoverBtn == ALMANAC_BUTTON_TAB_VANILLA,
				mPressedFooterButton == ALMANAC_BUTTON_TAB_VANILLA && aHoverBtn == ALMANAC_BUTTON_TAB_VANILLA
			);
			DrawFooterToggleButton(
				g,
				ALMANAC_BUTTON_TAB_FUSION,
				aIsChinese
					? std::format("融合({})", LevelingSystem::V2_FUSION_COUNT)
					: std::format("Fusions({})", LevelingSystem::V2_FUSION_COUNT),
				mShowFusionTab,
				aHoverBtn == ALMANAC_BUTTON_TAB_FUSION,
				mPressedFooterButton == ALMANAC_BUTTON_TAB_FUSION && aHoverBtn == ALMANAC_BUTTON_TAB_FUSION
			);
		}
		DrawFooterToggleButton(
			g,
			ALMANAC_BUTTON_CARD_STATS,
			aIsChinese ? "成长" : "Stats",
			mShowGrowthStats,
			aHoverBtn == ALMANAC_BUTTON_CARD_STATS,
			mPressedFooterButton == ALMANAC_BUTTON_CARD_STATS && aHoverBtn == ALMANAC_BUTTON_CARD_STATS
		);
		DrawFooterToggleButton(
			g,
			ALMANAC_BUTTON_CARD_FLAVOR,
			aIsChinese ? "简介" : "Lore",
			!mShowGrowthStats,
			aHoverBtn == ALMANAC_BUTTON_CARD_FLAVOR,
			mPressedFooterButton == ALMANAC_BUTTON_CARD_FLAVOR && aHoverBtn == ALMANAC_BUTTON_CARD_FLAVOR
		);
	}
}

void AlmanacDialog::GetSeedPosition(SeedType theSeedType, int& x, int& y)
{
	if (theSeedType == SeedType::SEED_IMITATER)
		x = 20, y = 23;
	else
	{
		x = theSeedType % 8 * 52 + 26;
		y = theSeedType / 8 * 78 + 92;
	}
}

SeedType AlmanacDialog::SeedHitTest(int x, int y)
{
	if (mMouseVisible && mOpenPage == AlmanacPage::ALMANAC_PAGE_PLANTS && !mShowFusionTab)
	{
		for (SeedType aSeedType = SeedType::SEED_PEASHOOTER; aSeedType < NUM_ALMANAC_SEEDS; aSeedType = (SeedType)(aSeedType + 1))
		{
			if (mApp->HasSeedType(aSeedType))
			{
				int aSeedX, aSeedY;
				GetSeedPosition(aSeedType, aSeedX, aSeedY);
				Rect aSeedRect = aSeedType == SeedType::SEED_IMITATER ? Rect(aSeedX, aSeedY, 34, 46) : Rect(aSeedX, aSeedY, SEED_PACKET_WIDTH, SEED_PACKET_HEIGHT);
				if (aSeedRect.Contains(x, y)) return aSeedType;
			}
		}
	}
	return SeedType::SEED_NONE;
}

bool AlmanacDialog::ZombieHasSilhouette(ZombieType theZombieType)
{
	// only the Yeti can be a silhouette, and not once it can spawn
	if (theZombieType != ZombieType::ZOMBIE_YETI || mApp->CanSpawnYetis())
		return false;

	// the silhouette shows once adventure is finished or the Yeti's debut level is passed
	return mApp->HasFinishedAdventure() || mApp->mPlayerInfo->GetLevel() > GetZombieDefinition(ZombieType::ZOMBIE_YETI).mStartingLevel;
}

bool AlmanacDialog::ZombieIsShown(ZombieType theZombieType)
{
	// trial mode only shows zombies up to the Snorkel Zombie
	if (mApp->IsTrialStageLocked() && theZombieType > ZombieType::ZOMBIE_SNORKEL)
		return false;

	// the Yeti is shown once it can spawn, or earlier as a silhouette
	if (theZombieType == ZombieType::ZOMBIE_YETI)
		return mApp->CanSpawnYetis() || ZombieHasSilhouette(ZombieType::ZOMBIE_YETI);

	// zombies encountered in adventure mode
	if (theZombieType <= ZombieType::ZOMBIE_BOSS)
	{
		// once adventure is finished, every zombie is shown
		if (mApp->HasFinishedAdventure())
			return true;

		int aLevel = mApp->mPlayerInfo->GetLevel();
		int aStart = GetZombieDefinition(theZombieType).mStartingLevel;
		// must have reached the zombie's debut level; spawn-only zombies also require passing it or defeating the zombie once
		return aStart <= aLevel && (aStart != aLevel || !Board::IsZombieTypeSpawnedOnly(theZombieType) || gZombieDefeated[theZombieType]);
	}

	return false;
}

bool AlmanacDialog::ZombieHasDescription(ZombieType theZombieType)
{
	int aLevel = mApp->mPlayerInfo->GetLevel();
	int aStart = GetZombieDefinition(theZombieType).mStartingLevel;

	if (theZombieType == ZombieType::ZOMBIE_YETI)
	{
		// no description until the Yeti can spawn
		if (!mApp->CanSpawnYetis())
			return false;
		// from the third playthrough on, the description always shows
		if (mApp->mPlayerInfo->mFinishedAdventure >= 2)
			return true;
	}
	// other zombies always show their description once adventure is finished
	else if (mApp->HasFinishedAdventure())
		return true;

	// otherwise require reaching the zombie's debut level, plus passing it or defeating the zombie
	return aStart <= aLevel && (aStart != aLevel || gZombieDefeated[theZombieType]);
}

void AlmanacDialog::GetZombiePosition(ZombieType theZombieType, int& x, int& y)
{
	if (theZombieType == ZombieType::ZOMBIE_BOSS)
		x = 192, y = 486;
	else
	{
		x = theZombieType % 5 * 85 + 22;
		y = theZombieType / 5 * 80 + 86;
	}
}

ZombieType AlmanacDialog::ZombieHitTest(int x, int y)
{
	if (mMouseVisible && mOpenPage == AlmanacPage::ALMANAC_PAGE_ZOMBIES)
	{
		for (int i = 0; i < NUM_ALMANAC_ZOMBIES; i++)
		{
			ZombieType aZombieType = GetZombieType(i);
			if (aZombieType != ZombieType::ZOMBIE_INVALID && ZombieIsShown(aZombieType))
			{
				int aZombieX, aZombieY;
				GetZombiePosition(aZombieType, aZombieX, aZombieY);
				if (Rect(aZombieX, aZombieY, 76, 76).Contains(x, y))
					return aZombieType;
			}
		}
	}
	return ZombieType::ZOMBIE_INVALID;
}

void AlmanacDialog::MouseUp(int x, int y, [[maybe_unused]] int theClickCount)
{
	mDraggingDesc = false;

	int aPressedBtn = mPressedFooterButton;
	mPressedFooterButton = -1;
	if (aPressedBtn >= 0 && FooterButtonHitTest(x, y) == aPressedBtn)
	{
		switch (aPressedBtn)
		{
		case ALMANAC_BUTTON_TAB_VANILLA:
			if (mShowFusionTab)
			{
				mShowFusionTab = false;
				SetupPlant();
			}
			return;
		case ALMANAC_BUTTON_TAB_FUSION:
			if (!mShowFusionTab)
			{
				mShowFusionTab = true;
				ResetDescScroll();
			}
			return;
		case ALMANAC_BUTTON_CARD_STATS:
			if (!mShowGrowthStats)
			{
				mShowGrowthStats = true;
				ResetDescScroll();
			}
			return;
		case ALMANAC_BUTTON_CARD_FLAVOR:
			if (mShowGrowthStats)
			{
				mShowGrowthStats = false;
				ResetDescScroll();
			}
			return;
		default:
			break;
		}
	}

	if (mPlantButton->IsMouseOver())		SetPage(ALMANAC_PAGE_PLANTS);
	else if (mZombieButton->IsMouseOver())	SetPage(ALMANAC_PAGE_ZOMBIES);
	else if (mCloseButton->IsMouseOver())	mApp->KillAlmanacDialog();
	else if (mIndexButton->IsMouseOver())	SetPage(ALMANAC_PAGE_INDEX);
}

void AlmanacDialog::MouseDown(int x, int y, [[maybe_unused]] int theClickCount)
{
	int aFooterBtn = FooterButtonHitTest(x, y);
	if (aFooterBtn >= 0)
	{
		mPressedFooterButton = aFooterBtn;
		mApp->PlaySample(Sexy::SOUND_TAP);
		return;
	}

	if (mPlantButton->IsMouseOver() || mCloseButton->IsMouseOver() || mIndexButton->IsMouseOver())
		mApp->PlaySample(Sexy::SOUND_TAP);
	if (mZombieButton->IsMouseOver())
		mApp->PlaySample(Sexy::SOUND_GRAVEBUTTON);

	if ((mOpenPage == AlmanacPage::ALMANAC_PAGE_PLANTS || mOpenPage == AlmanacPage::ALMANAC_PAGE_ZOMBIES) &&
		mDescContentHeight > mDescViewHeight)
	{
		Rect aDragRect = GetDescClipRect();
		aDragRect.mWidth += 14; // Include the 4px wooden scrollbar lane for easy touch dragging.
		if (aDragRect.Contains(x, y))
		{
			mDraggingDesc = true;
			mDragLastY = y;
			return;
		}
	}

	if (mOpenPage == AlmanacPage::ALMANAC_PAGE_PLANTS && mShowFusionTab)
	{
		LevelingSystem::PlantFusionType aFusion = FusionCardHitTest(x, y);
		if (aFusion != LevelingSystem::PlantFusionType::None)
		{
			if (aFusion != mSelectedFusion)
			{
				mSelectedFusion = aFusion;
				ResetDescScroll();
			}
			mApp->PlaySample(Sexy::SOUND_TAP);
			return;
		}

		SeedType aIngSeed = FusionIngredientHitTest(x, y);
		if (aIngSeed != SeedType::SEED_NONE)
		{
			mShowFusionTab = false;
			mSelectedSeed = aIngSeed;
			SetupPlant();
			mApp->PlaySample(Sexy::SOUND_TAP);
			return;
		}
	}

	SeedType aSeedType = SeedHitTest(x, y);
	if (aSeedType != SeedType::SEED_NONE && aSeedType != mSelectedSeed)
	{
		mSelectedSeed = aSeedType;
		SetupPlant();
		mApp->PlaySample(Sexy::SOUND_TAP);
	}
	ZombieType aZombieType = ZombieHitTest(x, y);
	if (aZombieType != ZombieType::ZOMBIE_INVALID && aZombieType != mSelectedZombie)
	{
		mSelectedZombie = aZombieType;
		SetupZombie();
		mApp->PlaySample(Sexy::SOUND_TAP);
	}
}

void AlmanacDialog::MouseDrag([[maybe_unused]] int x, int y)
{
	if (!mDraggingDesc)
		return;

	int aDeltaY = y - mDragLastY;
	mDragLastY = y;
	mDescScrollY -= aDeltaY;
	ClampDescScroll();
	MarkDirty();
}

void AlmanacDialog::MouseWheel(int theDelta)
{
	if ((mOpenPage != AlmanacPage::ALMANAC_PAGE_PLANTS && mOpenPage != AlmanacPage::ALMANAC_PAGE_ZOMBIES) ||
		mDescContentHeight <= mDescViewHeight)
		return;

	mDescScrollY -= theDelta * ALMANAC_SCROLL_STEP_WHEEL;
	ClampDescScroll();
	MarkDirty();
}

void AlmanacDialog::KeyDown(KeyCode theKey)
{
	if (theKey == KeyCode::KEYCODE_ESCAPE)
	{
		if (mOpenPage == AlmanacPage::ALMANAC_PAGE_INDEX)
			mApp->KillAlmanacDialog();
		else
			SetPage(AlmanacPage::ALMANAC_PAGE_INDEX);
		return;
	}

	if (mOpenPage == AlmanacPage::ALMANAC_PAGE_PLANTS && theKey == KeyCode::KEYCODE_TAB)
	{
		mShowFusionTab = !mShowFusionTab;
		if (!mShowFusionTab)
			SetupPlant();
		else
			ResetDescScroll();
		mApp->PlaySample(Sexy::SOUND_TAP);
		return;
	}

	if (mOpenPage == AlmanacPage::ALMANAC_PAGE_PLANTS || mOpenPage == AlmanacPage::ALMANAC_PAGE_ZOMBIES)
	{
		if (theKey == static_cast<KeyCode>('Q') || theKey == static_cast<KeyCode>('q'))
		{
			if (!mShowGrowthStats)
			{
				mShowGrowthStats = true;
				ResetDescScroll();
				mApp->PlaySample(Sexy::SOUND_TAP);
			}
			return;
		}
		if (theKey == static_cast<KeyCode>('E') || theKey == static_cast<KeyCode>('e'))
		{
			if (mShowGrowthStats)
			{
				mShowGrowthStats = false;
				ResetDescScroll();
				mApp->PlaySample(Sexy::SOUND_TAP);
			}
			return;
		}
		if (theKey == KeyCode::KEYCODE_UP && mDescContentHeight > mDescViewHeight)
		{
			mDescScrollY -= ALMANAC_SCROLL_STEP_KEY;
			ClampDescScroll();
			MarkDirty();
			return;
		}
		if (theKey == KeyCode::KEYCODE_DOWN && mDescContentHeight > mDescViewHeight)
		{
			mDescScrollY += ALMANAC_SCROLL_STEP_KEY;
			ClampDescScroll();
			MarkDirty();
			return;
		}
	}

	LawnDialog::KeyDown(theKey);
}

void AlmanacInitForPlayer()
{
	for (int i = 0; i < ZombieType::NUM_ZOMBIE_TYPES; i++)
		gZombieDefeated[i] = false;
}

void AlmanacPlayerDefeatedZombie(ZombieType theZombieType)
{
	gZombieDefeated[theZombieType] = true;
}
