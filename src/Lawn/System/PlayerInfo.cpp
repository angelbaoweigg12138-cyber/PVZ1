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

#include <bit>
#include <cstring>
#include <format>

#include "zlib.h"
#include "DataSync.h"
#include <algorithm>
#include "PlayerInfo.h"
#include "../LawnCommon.h"
#include "../../PvzpLib/PvzpLog.h"
#include "../Widget/ChallengeScreen.h"
#include "../../PvzpLib/PvzpDebug.h"
#include "../../PvzpLib/PvzpCommon.h"
#include "FileSystem.h"
#include "misc/Buffer.h"
#include "../../SexyAppFramework/SexyAppBase.h"

static int gUserVersion = 12;

namespace
{
constexpr char USER_EXT_FILE_MAGIC[12] = "PVZP_UEXT1";
constexpr uint32_t USER_EXT_FILE_VERSION = 1U;
constexpr uint32_t USER_EXT_MAX_SEEDS = 256U;
constexpr uint32_t USER_EXT_GARDEN_META_SIZE = 20U;
constexpr uint8_t USER_EXT_MAX_GARDEN_DEFENSE_TIER = 3U;

struct UserExtHeaderV1
{
	char		mMagic[12];
	uint32_t	mVersion;
	uint32_t	mPayloadSize;
	uint32_t	mPayloadCrc;
};
static_assert(sizeof(UserExtHeaderV1) == 24);

enum UserExtFieldTag : uint32_t
{
	UEXT_FIELD_LEVEL_SYSTEM_ENABLED = 1U,
	UEXT_FIELD_PLANT_MASTERY_XP = 2U,
	UEXT_FIELD_SHOW_COMBAT_STATS = 3U,
	UEXT_FIELD_AUTO_COLLECT_SUN = 4U,
	UEXT_FIELD_GARDEN_META = 5U
};

std::string GetUserExtFileName(uint32_t theId)
{
	return GetAppDataPath(std::format("userdata/user{}_ext.v4", theId));
}

void AppendU16LE(std::vector<uint8_t>& theOut, uint16_t theValue)
{
	theOut.push_back(static_cast<uint8_t>(theValue & 0xFFU));
	theOut.push_back(static_cast<uint8_t>((theValue >> 8U) & 0xFFU));
}

void AppendU32LE(std::vector<uint8_t>& theOut, uint32_t theValue)
{
	const uint32_t aLE = ToLE32(theValue);
	const uint8_t* aBytes = reinterpret_cast<const uint8_t*>(&aLE);
	theOut.insert(theOut.end(), aBytes, aBytes + sizeof(aLE));
}

bool ReadU8(const uint8_t* theData, size_t theSize, size_t& thePos, uint8_t& theValue)
{
	if (thePos >= theSize)
	{
		theValue = 0U;
		return false;
	}
	theValue = theData[thePos++];
	return true;
}

bool ReadU16LE(const uint8_t* theData, size_t theSize, size_t& thePos, uint16_t& theValue)
{
	if (thePos > theSize || theSize - thePos < sizeof(uint16_t))
	{
		theValue = 0U;
		return false;
	}
	theValue = static_cast<uint16_t>(theData[thePos]) |
		static_cast<uint16_t>(static_cast<uint16_t>(theData[thePos + 1]) << 8U);
	thePos += sizeof(uint16_t);
	return true;
}

bool ReadU32LE(const uint8_t* theData, size_t theSize, size_t& thePos, uint32_t& theValue)
{
	if (thePos > theSize || theSize - thePos < sizeof(uint32_t))
	{
		theValue = 0U;
		return false;
	}
	uint32_t aRaw = 0U;
	memcpy(&aRaw, theData + thePos, sizeof(aRaw));
	thePos += sizeof(aRaw);
	theValue = FromLE32(aRaw);
	return true;
}

uint32_t ComputePayloadCrc32(const uint8_t* thePayload, uint32_t thePayloadSize)
{
	uLong aCrc = crc32(0L, Z_NULL, 0);
	if (thePayloadSize > 0U)
	{
		aCrc = crc32(aCrc, reinterpret_cast<const Bytef*>(thePayload), static_cast<uInt>(thePayloadSize));
	}
	return static_cast<uint32_t>(aCrc);
}
} // namespace

// Convert PottedPlant between little-endian file format and native byte order.
// No-op on little-endian machines (entire function optimized away at compile time).
static inline void PottedPlantFromLE(PottedPlant& p)
{
	if constexpr (std::endian::native == std::endian::little)
		return;

	p.mSeedType = static_cast<SeedType>(FromLE32(static_cast<uint32_t>(p.mSeedType)));
	p.mWhichZenGarden = static_cast<GardenType>(FromLE32(static_cast<uint32_t>(p.mWhichZenGarden)));
	p.mX = static_cast<int32_t>(FromLE32(static_cast<uint32_t>(p.mX)));
	p.mY = static_cast<int32_t>(FromLE32(static_cast<uint32_t>(p.mY)));
	p.mFacing = static_cast<PottedPlant::FacingDirection>(FromLE32(static_cast<uint32_t>(p.mFacing)));
	p.mLastWateredTime = static_cast<int64_t>(FromLE64(static_cast<uint64_t>(p.mLastWateredTime)));
	p.mDrawVariation = static_cast<DrawVariation>(FromLE32(static_cast<uint32_t>(p.mDrawVariation)));
	p.mPlantAge = static_cast<PottedPlantAge>(FromLE32(static_cast<uint32_t>(p.mPlantAge)));
	p.mTimesFed = static_cast<int32_t>(FromLE32(static_cast<uint32_t>(p.mTimesFed)));
	p.mFeedingsPerGrow = static_cast<int32_t>(FromLE32(static_cast<uint32_t>(p.mFeedingsPerGrow)));
	p.mPlantNeed = static_cast<PottedPlantNeed>(FromLE32(static_cast<uint32_t>(p.mPlantNeed)));
	p.mLastNeedFulfilledTime = static_cast<int64_t>(FromLE64(static_cast<uint64_t>(p.mLastNeedFulfilledTime)));
	p.mLastFertilizedTime = static_cast<int64_t>(FromLE64(static_cast<uint64_t>(p.mLastFertilizedTime)));
	p.mLastChocolateTime = static_cast<int64_t>(FromLE64(static_cast<uint64_t>(p.mLastChocolateTime)));
	p.mFutureAttribute[0] = static_cast<int64_t>(FromLE64(static_cast<uint64_t>(p.mFutureAttribute[0])));
}

// ToLE is identical to FromLE for byte swapping (both swap on big-endian, no-op on little-endian)
static inline void PottedPlantToLE(PottedPlant& p) { PottedPlantFromLE(p); }

PlayerInfo::PlayerInfo()
{
	Reset();
}

void PlayerInfo::SyncSummary(DataSync& theSync)
{
	theSync.SyncString(mName);
	theSync.SyncUInt32(mUseSeq);
	theSync.SyncUInt32(mId);
}

void PlayerInfo::SyncDetails(DataSync& theSync)
{
	if (theSync.GetReader())
	{
		Reset();
	}

	int aVersion = gUserVersion;
	theSync.SyncUInt32(aVersion);
	theSync.SetVersion(aVersion);
	if (aVersion != gUserVersion)
	{
		return;
	}

	theSync.SyncUInt32(mLevel);
	theSync.SyncUInt32(mCoins);
	theSync.SyncUInt32(mFinishedAdventure);
	for (int i = 0; i < 100; i++)
	{
		theSync.SyncUInt32(mChallengeRecords[i]);
	}
	for (int i = 0; i < 80; i++)
	{
		theSync.SyncUInt32(mPurchases[i]);
	}
	theSync.SyncUInt32(mPlayTimeActivePlayer);
	theSync.SyncUInt32(mPlayTimeInactivePlayer);
	theSync.SyncUInt32(mHasUsedCheatKeys);
	theSync.SyncUInt32(mHasWokenStinky);
	theSync.SyncUInt32(mDidntPurchasePacketUpgrade);
	theSync.SyncUInt32(mLastStinkyChocolateTime);
	theSync.SyncUInt32(mStinkyPosX);
	theSync.SyncUInt32(mStinkyPosY);
	theSync.SyncUInt32(mHasUnlockedMinigames);
	theSync.SyncUInt32(mHasUnlockedPuzzleMode);
	theSync.SyncUInt32(mHasNewMiniGame);
	theSync.SyncUInt32(mHasNewScaryPotter);
	theSync.SyncUInt32(mHasNewIZombie);
	theSync.SyncUInt32(mHasNewSurvival);
	theSync.SyncUInt32(mHasUnlockedSurvivalMode);
	theSync.SyncUInt32(mNeedsMessageOnGameSelector);
	theSync.SyncUInt32(mNeedsMagicTacoReward);
	theSync.SyncUInt32(mHasSeenStinky);
	theSync.SyncUInt32(mHasSeenUpsell);
	theSync.SyncUInt32(mPlaceHolderPlayerStats);
	theSync.SyncUInt32(mNumPottedPlants);

	PVZP_ASSERT(mNumPottedPlants <= MAX_POTTED_PLANTS);
	for (int i = 0; i < mNumPottedPlants; i++)
	{
		if (theSync.GetWriter())
			PottedPlantToLE(mPottedPlant[i]);
		theSync.SyncBytes(&mPottedPlant[i], sizeof(PottedPlant));
		PottedPlantFromLE(mPottedPlant[i]);
	}

	// achievements are stored as 20 x 16-bit values (0/1): https://plantsvszombies.fandom.com/wiki/User_file_format
	for (int i = 0; i < 20; i++)
	{
		uint16_t aAchievementValue = mEarnedAchievements[i] ? 1 : 0;
		theSync.SyncUInt16(aAchievementValue);
		if (theSync.GetReader())
		{
			mEarnedAchievements[i] = (aAchievementValue != 0);
			mShownAchievements[i] = mEarnedAchievements[i];
		}
	}

	if (theSync.GetReader())
	{
		try
		{
			uint8_t aZombatarAccepted = 0;
			theSync.SyncUInt8(aZombatarAccepted);
			mZombatarAccepted = aZombatarAccepted ? 1 : 0;

			uint32_t aZombatarHeadCount = 0;
			theSync.SyncUInt32(aZombatarHeadCount);
			if (aZombatarHeadCount > MAX_ZOMBATAR_HEADS)
			{
				throw DataReaderException();
			}

			mZombatarHeadCount = aZombatarHeadCount;
			mZombatarData.resize(static_cast<size_t>(mZombatarHeadCount) * ZOMBATAR_RECORD_SIZE);
			if (!mZombatarData.empty())
			{
				theSync.SyncBytes(mZombatarData.data(), static_cast<uint32_t>(mZombatarData.size()));
			}
			{
				uint8_t aMiniGameFlags[0x14]; // consumed and discarded: derived from mChallengeRecords on save
				theSync.SyncBytes(aMiniGameFlags, sizeof(aMiniGameFlags));
			}

			uint8_t aZombatarCreatedBefore = 0;
			theSync.SyncUInt8(aZombatarCreatedBefore);
			mZombatarCreatedBefore = aZombatarCreatedBefore ? 1 : 0;
		}
		catch (DataReaderException&)
		{
			mZombatarAccepted = 0;
			mZombatarHeadCount = 0;
			mZombatarData.clear();
			mZombatarCreatedBefore = 0;
		}
		return;
	}

	uint8_t aZombatarAccepted = mZombatarAccepted ? 1 : 0;
	theSync.SyncUInt8(aZombatarAccepted);
	mZombatarAccepted = aZombatarAccepted;

	mZombatarHeadCount = static_cast<uint32_t>(mZombatarData.size() / ZOMBATAR_RECORD_SIZE);
	if (mZombatarHeadCount > MAX_ZOMBATAR_HEADS)
	{
		mZombatarHeadCount = MAX_ZOMBATAR_HEADS;
		mZombatarData.resize(static_cast<size_t>(mZombatarHeadCount) * ZOMBATAR_RECORD_SIZE);
	}
	uint32_t aZombatarDataBytes = mZombatarHeadCount * ZOMBATAR_RECORD_SIZE;
	theSync.SyncUInt32(mZombatarHeadCount);
	if (aZombatarDataBytes > 0)
	{
		theSync.SyncBytes(mZombatarData.data(), aZombatarDataBytes);
	}
	{
		uint8_t aMiniGameFlags[0x14] = {};
		for (int i = 0; i < 20; i++)
		{
			aMiniGameFlags[i] = mChallengeRecords[i + 0x0F] > 0 ? 1 : 0;
		}
		theSync.SyncBytes(aMiniGameFlags, sizeof(aMiniGameFlags));
	}

	uint8_t aZombatarCreatedBefore = mZombatarCreatedBefore ? 1 : 0;
	theSync.SyncUInt8(aZombatarCreatedBefore);
	mZombatarCreatedBefore = aZombatarCreatedBefore;
}

void PlayerInfo::LoadDetails()
{
	try
	{
		Buffer aBuffer;
		std::string aFileName = GetAppDataPath(std::format("userdata/user{}.dat", mId));
		if (gSexyAppBase->ReadBufferFromFile(aFileName, &aBuffer))
		{
			DataReader aReader;
			aReader.OpenMemory(aBuffer.GetDataPtr(), aBuffer.GetDataLen(), false);
			DataSync aSync(aReader);
			SyncDetails(aSync);
		}
	}
	catch (DataReaderException&)
	{
		PvzpLogLn("Failed to player data, resetting it");
		Reset();
	}

	LoadExtDetails();
}

void PlayerInfo::SaveDetails()
{
	DataWriter aWriter;
	aWriter.OpenMemory();
	DataSync aSync(aWriter);
	SyncDetails(aSync);

	MkDir(GetAppDataPath("userdata"));
	std::string aFileName = GetAppDataPath(std::format("userdata/user{}.dat", mId));
	gSexyAppBase->WriteBytesToFile(aFileName, aWriter.GetDataPtr(), aWriter.GetDataLen());

	SaveExtDetails();
}

void PlayerInfo::LoadExtDetails()
{
	mLevelSystemEnabled = true;
	memset(mPlantMasteryXp, 0, sizeof(mPlantMasteryXp));
	mShowCombatStats = true;
	mAutoCollectSun = true;
	mZenResonanceEnabled = false;
	mGardenDefenseBestTier = 0U;
	mGardenDefenseTrophyMask = 0U;
	mGardenDefenseTotalClears = 0U;
	mGardenDefenseDailyCount = 0U;
	mGardenDefenseLastDayStamp = 0;
	mGardenDefenseBestScore = 0U;

	Buffer aBuffer;
	std::string aFileName = GetUserExtFileName(mId);
	if (!gSexyAppBase->ReadBufferFromFile(aFileName, &aBuffer))
	{
		return;
	}

	const int aRawLen = aBuffer.GetDataLen();
	if (aRawLen < static_cast<int>(sizeof(UserExtHeaderV1)))
	{
		PvzpLogLn("User ext file too small ({} bytes), falling back to defaults: {}", aRawLen, aFileName);
		return;
	}

	const size_t aFileSize = static_cast<size_t>(aRawLen);
	UserExtHeaderV1 aHeader{};
	memcpy(&aHeader, aBuffer.GetDataPtr(), sizeof(aHeader));
	aHeader.mVersion = FromLE32(aHeader.mVersion);
	aHeader.mPayloadSize = FromLE32(aHeader.mPayloadSize);
	aHeader.mPayloadCrc = FromLE32(aHeader.mPayloadCrc);

	if (memcmp(aHeader.mMagic, USER_EXT_FILE_MAGIC, sizeof(aHeader.mMagic)) != 0)
	{
		PvzpLogLn("Invalid user ext magic, falling back to defaults: {}", aFileName);
		return;
	}
	if (aHeader.mVersion != USER_EXT_FILE_VERSION)
	{
		PvzpLogLn("Unsupported user ext version ({}), falling back to defaults: {}", aHeader.mVersion, aFileName);
		return;
	}
	if (static_cast<size_t>(aHeader.mPayloadSize) != aFileSize - sizeof(UserExtHeaderV1))
	{
		PvzpLogLn("Corrupt user ext payload size ({}), falling back to defaults: {}", aHeader.mPayloadSize, aFileName);
		return;
	}

	const uint8_t* aPayload = aBuffer.GetDataPtr() + sizeof(UserExtHeaderV1);
	const uint32_t aCrc = ComputePayloadCrc32(aPayload, aHeader.mPayloadSize);
	if (aCrc != aHeader.mPayloadCrc)
	{
		PvzpLogLn("User ext CRC mismatch (expected {:#x}, got {:#x}), falling back to defaults: {}", aHeader.mPayloadCrc, aCrc, aFileName);
		return;
	}

	bool aLevelSystemEnabled = true;
	int aPlantMasteryXp[NUM_SEED_TYPES] = {};
	bool aShowCombatStats = true;
	bool aAutoCollectSun = true;
	bool aZenResonanceEnabled = false;
	uint8_t aGardenDefenseBestTier = 0U;
	uint16_t aGardenDefenseTrophyMask = 0U;
	uint32_t aGardenDefenseTotalClears = 0U;
	uint32_t aGardenDefenseDailyCount = 0U;
	int32_t aGardenDefenseLastDayStamp = 0;
	uint32_t aGardenDefenseBestScore = 0U;
	const size_t aPayloadSize = static_cast<size_t>(aHeader.mPayloadSize);
	size_t aPos = 0;

	while (aPos < aPayloadSize)
	{
		uint32_t aTagId = 0U;
		uint32_t aFieldSize = 0U;
		if (!ReadU32LE(aPayload, aPayloadSize, aPos, aTagId) ||
			!ReadU32LE(aPayload, aPayloadSize, aPos, aFieldSize))
		{
			PvzpLogLn("Truncated user ext TLV header, falling back to defaults: {}", aFileName);
			return;
		}
		if (static_cast<size_t>(aFieldSize) > aPayloadSize - aPos)
		{
			PvzpLogLn("Truncated user ext TLV field (tag {}, size {}), falling back to defaults: {}", aTagId, aFieldSize, aFileName);
			return;
		}

		const size_t aFieldEnd = aPos + static_cast<size_t>(aFieldSize);
		switch (aTagId)
		{
		case UEXT_FIELD_LEVEL_SYSTEM_ENABLED:
			if (aFieldSize != 1U)
			{
				PvzpLogLn("Invalid user ext level system toggle size ({}), falling back to defaults: {}", aFieldSize, aFileName);
				return;
			}
			aLevelSystemEnabled = (aPayload[aPos] != 0U);
			break;

		case UEXT_FIELD_PLANT_MASTERY_XP:
		{
			size_t aFieldPos = aPos;
			uint32_t aCount = 0U;
			if (!ReadU32LE(aPayload, aFieldEnd, aFieldPos, aCount) ||
				aCount > USER_EXT_MAX_SEEDS ||
				aFieldSize != 4U + 4U * aCount)
			{
				PvzpLogLn("Invalid user ext mastery XP field (count {}, size {}), falling back to defaults: {}", aCount, aFieldSize, aFileName);
				return;
			}

			memset(aPlantMasteryXp, 0, sizeof(aPlantMasteryXp));
			const uint32_t aCopyCount = std::min<uint32_t>(aCount, static_cast<uint32_t>(NUM_SEED_TYPES));
			for (uint32_t i = 0U; i < aCopyCount; i++)
			{
				uint32_t aRawXp = 0U;
				if (!ReadU32LE(aPayload, aFieldEnd, aFieldPos, aRawXp))
				{
					PvzpLogLn("Truncated user ext mastery XP entry, falling back to defaults: {}", aFileName);
					return;
				}
				const int32_t aXp = static_cast<int32_t>(aRawXp);
				aPlantMasteryXp[i] = static_cast<int>(std::clamp<int32_t>(aXp, 0, MAX_PLANT_MASTERY_XP));
			}
			break;
		}

		case UEXT_FIELD_SHOW_COMBAT_STATS:
			if (aFieldSize != 1U)
			{
				PvzpLogLn("Invalid user ext show combat stats toggle size ({}), falling back to defaults: {}", aFieldSize, aFileName);
				return;
			}
			aShowCombatStats = (aPayload[aPos] != 0U);
			break;

		case UEXT_FIELD_AUTO_COLLECT_SUN:
			if (aFieldSize != 1U)
			{
				PvzpLogLn("Invalid user ext auto collect sun toggle size ({}), falling back to defaults: {}", aFieldSize, aFileName);
				return;
			}
			aAutoCollectSun = (aPayload[aPos] != 0U);
			break;

		case UEXT_FIELD_GARDEN_META:
		{
			if (aFieldSize != USER_EXT_GARDEN_META_SIZE)
			{
				PvzpLogLn("Invalid user ext garden meta size ({}), falling back to defaults: {}", aFieldSize, aFileName);
				return;
			}
			size_t aFieldPos = aPos;
			uint8_t aZenResonanceRaw = 0U;
			uint8_t aBestTierRaw = 0U;
			uint16_t aTrophyMask = 0U;
			uint32_t aTotalClears = 0U;
			uint32_t aDailyCount = 0U;
			uint32_t aLastDayStampRaw = 0U;
			uint32_t aBestScore = 0U;
			if (!ReadU8(aPayload, aFieldEnd, aFieldPos, aZenResonanceRaw) ||
				!ReadU8(aPayload, aFieldEnd, aFieldPos, aBestTierRaw) ||
				!ReadU16LE(aPayload, aFieldEnd, aFieldPos, aTrophyMask) ||
				!ReadU32LE(aPayload, aFieldEnd, aFieldPos, aTotalClears) ||
				!ReadU32LE(aPayload, aFieldEnd, aFieldPos, aDailyCount) ||
				!ReadU32LE(aPayload, aFieldEnd, aFieldPos, aLastDayStampRaw) ||
				!ReadU32LE(aPayload, aFieldEnd, aFieldPos, aBestScore))
			{
				PvzpLogLn("Truncated user ext garden meta field, falling back to defaults: {}", aFileName);
				return;
			}
			aZenResonanceEnabled = (aZenResonanceRaw != 0U);
			aGardenDefenseBestTier = std::min<uint8_t>(aBestTierRaw, USER_EXT_MAX_GARDEN_DEFENSE_TIER);
			aGardenDefenseTrophyMask = aTrophyMask;
			aGardenDefenseTotalClears = aTotalClears;
			aGardenDefenseDailyCount = aDailyCount;
			aGardenDefenseLastDayStamp = static_cast<int32_t>(aLastDayStampRaw);
			aGardenDefenseBestScore = aBestScore;
			break;
		}

		default:
			break;
		}

		aPos = aFieldEnd;
	}

	mLevelSystemEnabled = aLevelSystemEnabled;
	memcpy(mPlantMasteryXp, aPlantMasteryXp, sizeof(mPlantMasteryXp));
	mShowCombatStats = aShowCombatStats;
	mAutoCollectSun = aAutoCollectSun;
	mZenResonanceEnabled = aZenResonanceEnabled;
	mGardenDefenseBestTier = aGardenDefenseBestTier;
	mGardenDefenseTrophyMask = aGardenDefenseTrophyMask;
	mGardenDefenseTotalClears = aGardenDefenseTotalClears;
	mGardenDefenseDailyCount = aGardenDefenseDailyCount;
	mGardenDefenseLastDayStamp = aGardenDefenseLastDayStamp;
	mGardenDefenseBestScore = aGardenDefenseBestScore;
}

void PlayerInfo::SaveExtDetails()
{
	std::vector<uint8_t> aPayload;
	aPayload.reserve(8U + 1U + 8U + 4U + 4U * static_cast<size_t>(NUM_SEED_TYPES) + 8U + 1U + 8U + 1U + 8U + USER_EXT_GARDEN_META_SIZE);

	AppendU32LE(aPayload, UEXT_FIELD_LEVEL_SYSTEM_ENABLED);
	AppendU32LE(aPayload, 1U);
	aPayload.push_back(mLevelSystemEnabled ? 1U : 0U);

	const uint32_t aSeedCount = static_cast<uint32_t>(NUM_SEED_TYPES);
	AppendU32LE(aPayload, UEXT_FIELD_PLANT_MASTERY_XP);
	AppendU32LE(aPayload, 4U + 4U * aSeedCount);
	AppendU32LE(aPayload, aSeedCount);
	for (int i = 0; i < NUM_SEED_TYPES; i++)
	{
		const int32_t aXp = static_cast<int32_t>(std::clamp(mPlantMasteryXp[i], 0, MAX_PLANT_MASTERY_XP));
		AppendU32LE(aPayload, static_cast<uint32_t>(aXp));
	}

	AppendU32LE(aPayload, UEXT_FIELD_SHOW_COMBAT_STATS);
	AppendU32LE(aPayload, 1U);
	aPayload.push_back(mShowCombatStats ? 1U : 0U);

	AppendU32LE(aPayload, UEXT_FIELD_AUTO_COLLECT_SUN);
	AppendU32LE(aPayload, 1U);
	aPayload.push_back(mAutoCollectSun ? 1U : 0U);

	AppendU32LE(aPayload, UEXT_FIELD_GARDEN_META);
	AppendU32LE(aPayload, USER_EXT_GARDEN_META_SIZE);
	aPayload.push_back(mZenResonanceEnabled ? 1U : 0U);
	aPayload.push_back(std::min<uint8_t>(mGardenDefenseBestTier, USER_EXT_MAX_GARDEN_DEFENSE_TIER));
	AppendU16LE(aPayload, mGardenDefenseTrophyMask);
	AppendU32LE(aPayload, mGardenDefenseTotalClears);
	AppendU32LE(aPayload, mGardenDefenseDailyCount);
	AppendU32LE(aPayload, static_cast<uint32_t>(mGardenDefenseLastDayStamp));
	AppendU32LE(aPayload, mGardenDefenseBestScore);

	const uint32_t aPayloadSize = static_cast<uint32_t>(aPayload.size());
	UserExtHeaderV1 aHeader{};
	memcpy(aHeader.mMagic, USER_EXT_FILE_MAGIC, sizeof(aHeader.mMagic));
	aHeader.mVersion = ToLE32(USER_EXT_FILE_VERSION);
	aHeader.mPayloadSize = ToLE32(aPayloadSize);
	aHeader.mPayloadCrc = ToLE32(ComputePayloadCrc32(aPayload.data(), aPayloadSize));

	std::vector<uint8_t> aOutBuffer;
	aOutBuffer.resize(sizeof(aHeader) + aPayload.size());
	memcpy(aOutBuffer.data(), &aHeader, sizeof(aHeader));
	if (!aPayload.empty())
	{
		memcpy(aOutBuffer.data() + sizeof(aHeader), aPayload.data(), aPayload.size());
	}

	MkDir(GetAppDataPath("userdata"));
	std::string aFileName = GetUserExtFileName(mId);
	if (!gSexyAppBase->WriteBytesToFile(aFileName, aOutBuffer.data(), aOutBuffer.size()))
	{
		PvzpLogLn("Failed to save user ext data: {}", aFileName);
	}
}

void PlayerInfo::DeleteUserFiles()
{
	std::string aFilename = GetAppDataPath(std::format("userdata/user{}.dat", mId));
	gSexyAppBase->EraseFile(aFilename);
	std::string aExtFilename = GetUserExtFileName(mId);
	gSexyAppBase->EraseFile(aExtFilename);

	for (int i = 0; i < static_cast<int>(GameMode::NUM_GAME_MODES); i++)
	{
		std::string aFileName = GetSavedGameName((GameMode)i, mId);
		gSexyAppBase->EraseFile(aFileName);
		std::string aLegacyFileName = GetLegacySavedGameName((GameMode)i, mId);
		gSexyAppBase->EraseFile(aLegacyFileName);
	}
}

void PlayerInfo::Reset()
{
	mLevel = 1;
	mCoins = 0;
	mFinishedAdventure = 0;
	memset(mChallengeRecords, 0, sizeof(mChallengeRecords));
	memset(mPurchases, 0, sizeof(mPurchases));
	mPlayTimeActivePlayer = 0;
	mPlayTimeInactivePlayer = 0;
	mHasUsedCheatKeys = 0;
	mHasWokenStinky = 0;
	mDidntPurchasePacketUpgrade = 0;
	mLastStinkyChocolateTime = 0;
	mStinkyPosX = 0;
	mStinkyPosY = 0;
	mHasUnlockedMinigames = 0;
	mHasUnlockedPuzzleMode = 0;
	mHasNewMiniGame = 0;
	mHasNewScaryPotter = 0;
	mHasNewIZombie = 0;
	mHasNewSurvival = 0;
	mHasUnlockedSurvivalMode = 0;
	mNeedsMessageOnGameSelector = 0;
	mNeedsMagicTacoReward = 0;
	mHasSeenStinky = 0;
	mHasSeenUpsell = 0;
	mPlaceHolderPlayerStats = 0;
	memset(mPottedPlant, 0, sizeof(mPottedPlant));
	mNumPottedPlants = 0;
	memset(mEarnedAchievements, 0, sizeof(mEarnedAchievements));
	memset(mShownAchievements, 0, sizeof(mShownAchievements));
	mZombatarAccepted = 0;
	mZombatarHeadCount = 0;
	mZombatarData.clear();
	mZombatarCreatedBefore = 0;
	mLevelSystemEnabled = true;
	memset(mPlantMasteryXp, 0, sizeof(mPlantMasteryXp));
	mShowCombatStats = true;
	mAutoCollectSun = true;
	mZenResonanceEnabled = false;
	mGardenDefenseBestTier = 0;
	mGardenDefenseTrophyMask = 0;
	mGardenDefenseTotalClears = 0;
	mGardenDefenseDailyCount = 0;
	mGardenDefenseLastDayStamp = 0;
	mGardenDefenseBestScore = 0;
}

int PlayerInfo::GetPlantMasteryXp(SeedType theSeedType) const
{
	const int aIndex = static_cast<int>(theSeedType);
	if (aIndex < 0 || aIndex >= NUM_SEED_TYPES)
		return 0;
	return mPlantMasteryXp[aIndex];
}

int PlayerInfo::GetPlantMasteryStars(SeedType theSeedType) const
{
	(void)theSeedType;
	// v2.0 Step 1: Mastery stars stripped from gameplay (dormant legacy XP preserved in ext save).
	return 0;
}

void PlayerInfo::AddPlantMasteryXp(SeedType theSeedType, int theDeltaXp)
{
	const int aIndex = static_cast<int>(theSeedType);
	if (aIndex < 0 || aIndex >= NUM_SEED_TYPES)
		return;
	const int64_t aNewXp = static_cast<int64_t>(mPlantMasteryXp[aIndex]) + static_cast<int64_t>(theDeltaXp);
	mPlantMasteryXp[aIndex] = static_cast<int>(std::clamp<int64_t>(aNewXp, 0, MAX_PLANT_MASTERY_XP));
}

void PlayerInfo::AddCoins(int theAmount)
{
	mCoins += theAmount;
	mCoins = std::clamp(mCoins, 0, 99999);
}

void PlayerInfo::ResetChallengeRecord(GameMode theGameMode)
{
	int aGameMode = static_cast<int>(theGameMode) - static_cast<int>(GameMode::GAMEMODE_SURVIVAL_NORMAL_STAGE_1);
	PVZP_ASSERT(aGameMode >= 0 && aGameMode <= NUM_CHALLENGE_MODES);
	mChallengeRecords[aGameMode] = 0;
}

void PottedPlant::InitializePottedPlant(SeedType theSeedType)
{
	memset(this, 0, sizeof(PottedPlant));
	mSeedType = theSeedType;
	mDrawVariation = DrawVariation::VARIATION_NORMAL;
	mLastWateredTime = 0;
	mFacing = static_cast<FacingDirection>(RandRangeInt(static_cast<int>(FacingDirection::FACING_RIGHT), static_cast<int>(FacingDirection::FACING_LEFT)));
	mPlantAge = PottedPlantAge::PLANTAGE_SPROUT;
	mTimesFed = 0;
	mWhichZenGarden = GardenType::GARDEN_MAIN;
	mFeedingsPerGrow = RandRangeInt(3, 5);
	mPlantNeed = PottedPlantNeed::PLANTNEED_NONE;
	mLastNeedFulfilledTime = 0;
	mLastFertilizedTime = 0;
	mLastChocolateTime = 0;
}
