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

#ifndef PVZP_LAWN_SYSTEM_PLAYERINFO_H
#define PVZP_LAWN_SYSTEM_PLAYERINFO_H

constexpr const int MAX_POTTED_PLANTS = 200;
constexpr const int PURCHASE_COUNT_OFFSET = 1000;
constexpr const int ZOMBATAR_RECORD_SIZE = 0x48;
constexpr const int MAX_ZOMBATAR_HEADS = 100;
constexpr const int MAX_PLANT_MASTERY_XP = 999999;

#include <cstdint>
#include <ctime>
#include <vector>
#include "../../ConstEnums.h"
#include "../../SexyAppFramework/Common.h"

class PottedPlant
{
public:
	enum FacingDirection : int32_t
	{
		FACING_RIGHT,
		FACING_LEFT
	};

public:
	SeedType            mSeedType;                  //+0x0
	GardenType          mWhichZenGarden;            //+0x4
	int32_t             mX;                         //+0x8
	int32_t             mY;                         //+0xC
	FacingDirection     mFacing;                    //+0x10
	uint32_t            mPadding1;                  //+0x14 for explicit alignment, unused
	int64_t             mLastWateredTime;           //+0x18
	DrawVariation       mDrawVariation;             //+0x20
	PottedPlantAge      mPlantAge;                  //+0x24
	int32_t             mTimesFed;                  //+0x28
	int32_t             mFeedingsPerGrow;           //+0x2C
	PottedPlantNeed     mPlantNeed;                 //+0x30
	uint32_t            mPadding2;                  //+0x34, for explicit alignment, unused
	int64_t             mLastNeedFulfilledTime;     //+0x38
	int64_t             mLastFertilizedTime;        //+0x40
	int64_t             mLastChocolateTime;         //+0x48
	int64_t             mFutureAttribute[1];        //+0x50

public:
	void                InitializePottedPlant(SeedType theSeedType);
};

class DataSync;
class PlayerInfo
{
public:
	std::string         mName;                              //+0x0
	uint32_t            mUseSeq;                            //+0x1C
	uint32_t            mId;                                //+0x20
	int32_t             mLevel;                             //+0x24
	int32_t             mCoins;                             //+0x28
	uint32_t            mFinishedAdventure;                 //+0x2C
	uint32_t            mChallengeRecords[100];             //+0x30
	uint32_t            mPurchases[80];                     //+0x1C0
	uint32_t            mPlayTimeActivePlayer;              //+0x300
	uint32_t            mPlayTimeInactivePlayer;            //+0x304
	int32_t             mHasUsedCheatKeys;                  //+0x308
	int32_t             mHasWokenStinky;                    //+0x30C
	int32_t             mDidntPurchasePacketUpgrade;        //+0x310
	uint32_t            mLastStinkyChocolateTime;           //+0x314
	int32_t             mStinkyPosX;                        //+0x318
	int32_t             mStinkyPosY;                        //+0x31C
	int32_t             mHasUnlockedMinigames;              //+0x320
	int32_t             mHasUnlockedPuzzleMode;             //+0x324
	int32_t             mHasNewMiniGame;                    //+0x328
	int32_t             mHasNewScaryPotter;                 //+0x32C
	int32_t             mHasNewIZombie;                     //+0x330
	int32_t             mHasNewSurvival;                    //+0x334
	int32_t             mHasUnlockedSurvivalMode;           //+0x338
	int32_t             mNeedsMessageOnGameSelector;        //+0x33C
	int32_t             mNeedsMagicTacoReward;              //+0x340
	int32_t             mHasSeenStinky;                     //+0x344
	int32_t             mHasSeenUpsell;                     //+0x348
	int32_t             mPlaceHolderPlayerStats;            //+0x??????
	int32_t             mNumPottedPlants;                   //+0x350
	PottedPlant         mPottedPlant[MAX_POTTED_PLANTS];    //+0x358
	bool                mEarnedAchievements[20];            //+0x24
	bool                mShownAchievements[20];
	uint8_t             mZombatarAccepted;                  //+0x28
	uint32_t            mZombatarHeadCount;                 //+0x29
	std::vector<uint8_t> mZombatarData;                     // raw 0x48 * count
	// mini-game completion flags (20 bytes in the save after the Zombatar records) are derived from mChallengeRecords at save time; no runtime field
	uint8_t             mZombatarCreatedBefore;             // created at least one Zombatar (0/1)
	bool                mLevelSystemEnabled;                // persisted in user{mId}_ext.v4 (default true)
	int                 mPlantMasteryXp[NUM_SEED_TYPES];    // persisted in user{mId}_ext.v4 (default 0)
	bool                mShowCombatStats;                   // persisted in user{mId}_ext.v4 (default true)
	bool                mAutoCollectSun;                    // persisted in user{mId}_ext.v4 (default true)
	bool                mZenResonanceEnabled = false;       // M8 opt-in Zen Resonance toggle (default off; UEXT_FIELD_GARDEN_META = 5)
	uint8_t             mGardenDefenseBestTier = 0;         // M8 highest cleared Garden Defense tier (0 = none, 1..3)
	uint16_t            mGardenDefenseTrophyMask = 0;       // M8 bits 0..4 = 5 trophies; bits 8..13 = 6 Tier-3 Apex Zen Specimens
	uint32_t            mGardenDefenseTotalClears = 0;      // M8 lifetime Garden Defense clears
	uint32_t            mGardenDefenseDailyCount = 0;       // M8 full-reward clears on mGardenDefenseLastDayStamp
	int32_t             mGardenDefenseLastDayStamp = 0;     // M8 YYYYMMDD via GetLocalTime() (.dmo safe)
	uint32_t            mGardenDefenseBestScore = 0;        // M8 highest Garden Defense score

public:
	PlayerInfo();

	void                Reset();
	void     AddCoins(int theAmount);
	void                SyncSummary(DataSync& theSync);
	void                SyncDetails(DataSync& theSync);
	void                DeleteUserFiles();
	void                LoadDetails();
	void                SaveDetails();
	void                LoadExtDetails();
	void                SaveExtDetails();
	int                 GetPlantMasteryXp(SeedType theSeedType) const;
	int                 GetPlantMasteryStars(SeedType theSeedType) const;
	void                AddPlantMasteryXp(SeedType theSeedType, int theDeltaXp);
	inline int          GetLevel() const { return mLevel; }
	inline void         SetLevel(int theLevel) { mLevel = theLevel; }
	void     ResetChallengeRecord(GameMode theGameMode);
};

#endif
