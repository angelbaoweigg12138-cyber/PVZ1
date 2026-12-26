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

#include "Board.h"
#include "Plant.h"
#include "Zombie.h"
#include "Cutscene.h"
#include "Projectile.h"
#include "../LawnApp.h"
#include "../Resources.h"
#include "../GameConstants.h"
#include "../PvzpLib/PvzpFoley.h"
#include "../PvzpLib/PvzpDebug.h"
#include "../PvzpLib/Reanimator.h"
#include "../PvzpLib/Attachment.h"
#include "System/LevelingSystem.h"
#include "System/LevelingVfx.h"
#include "Widget/AchievementsScreen.h"
#include <algorithm>
#include <cmath>
#include <vector>
#include "../PvzpLib/PvzpCommon.h"
#include "graphics/Graphics.h"

namespace
{
struct CobTargetSnapshot
{
	ZombieID mID;
	int mHpBefore;
};

int GetTotalZombieHp(const Zombie* theZombie)
{
	if (!theZombie)
		return 0;

	return std::max(0, static_cast<int>(theZombie->mBodyHealth)) +
		std::max(0, static_cast<int>(theZombie->mHelmHealth)) +
		std::max(0, static_cast<int>(theZombie->mShieldHealth)) +
		std::max(0, static_cast<int>(theZombie->mFlyingHealth));
}

bool IsHeavyButterTarget(const Zombie* theZombie)
{
	if (!theZombie)
		return false;
	return theZombie->mZombieType == ZombieType::ZOMBIE_GARGANTUAR ||
		theZombie->mZombieType == ZombieType::ZOMBIE_REDEYE_GARGANTUAR ||
		theZombie->mZombieType == ZombieType::ZOMBIE_ZAMBONI;
}

int ScaleProjectileDamageForLevel(const Projectile* theProj, int theBaseDamage, float theExtraTraitMult = 1.0f)
{
	if (!theProj || !theProj->mBoard || !theProj->mBoard->IsPlantLevelingActive())
		return theBaseDamage;
	if (theProj->mProjectileType == ProjectileType::PROJECTILE_ZOMBIE_PEA ||
		theProj->mProjectileType == ProjectileType::PROJECTILE_BASKETBALL ||
		theProj->mProjectileType == ProjectileType::PROJECTILE_COBBIG)
		return theBaseDamage;

	const auto aFusion = static_cast<LevelingSystem::PlantFusionType>(theProj->mSourceFusionType);
	SeedType aEffSeed = theProj->mSourceSeedType;
	if (aEffSeed == SeedType::SEED_NONE && theProj->mSourcePlantID != PlantID::PLANTID_NULL)
	{
		if (Plant* aSrc = theProj->mBoard->mPlants.DataArrayTryToGet(static_cast<unsigned int>(theProj->mSourcePlantID)))
		{
			aEffSeed = (aSrc->mSeedType == SeedType::SEED_IMITATER && aSrc->mImitaterType != SeedType::SEED_NONE)
				? aSrc->mImitaterType
				: aSrc->mSeedType;
		}
	}
	if (aEffSeed == SeedType::SEED_NONE)
		aEffSeed = SeedType::SEED_PEASHOOTER;

	const float aLvMult = (theProj->mSourcePlantLevel > 1)
		? LevelingSystem::GetPlantDamageMultForSeed(aEffSeed, theProj->mSourcePlantLevel, aFusion)
		: 1.0f;
	const float aTotalMult = aLvMult * theProj->mDamageTraitMult * theExtraTraitMult;
	if (aTotalMult == 1.0f)
		return theBaseDamage;

	return std::max(1, static_cast<int>(std::lround(static_cast<float>(theBaseDamage) * aTotalMult)));
}

void AwardProjectileHitXp(Projectile* theProj, Zombie* theZombie, int theHpBefore, bool theWasAlive, bool theIsSecondary = false)
{
	if (!theProj || !theProj->mBoard || !theProj->mBoard->IsPlantLevelingActive())
		return;
	if (!theZombie || theProj->mSourcePlantID == PlantID::PLANTID_NULL)
		return;

	Plant* aSrc = theProj->mBoard->mPlants.DataArrayTryToGet(static_cast<unsigned int>(theProj->mSourcePlantID));
	if (!aSrc || aSrc->mDead)
		return;

	const int aActualDmg = std::max(0, theHpBefore - GetTotalZombieHp(theZombie));
	if (aActualDmg > 0)
	{
		aSrc->GrantCappedDamageXp(aActualDmg, theIsSecondary || theProj->mIsSecondaryVolleyShot);
	}
	if (theWasAlive && theZombie->IsDeadOrDying())
	{
		const int aKillXp = LevelingSystem::GetZombieKillBonusXp(
			theZombie->mZombieType,
			GetZombieDefinition(theZombie->mZombieType).mZombieValue);
		aSrc->GrantLevelXp(aKillXp);
	}
}
} // namespace

constinit const ProjectileDefinition gProjectileDefinition[] = {
	{ .mProjectileType = ProjectileType::PROJECTILE_PEA, .mImageRow = 0, .mDamage = 20 },
	{ .mProjectileType = ProjectileType::PROJECTILE_SNOWPEA, .mImageRow = 0, .mDamage = 20 },
	{ .mProjectileType = ProjectileType::PROJECTILE_CABBAGE, .mImageRow = 0, .mDamage = 40 },
	{ .mProjectileType = ProjectileType::PROJECTILE_MELON, .mImageRow = 0, .mDamage = 80 },
	{ .mProjectileType = ProjectileType::PROJECTILE_PUFF, .mImageRow = 0, .mDamage = 20 },
	{ .mProjectileType = ProjectileType::PROJECTILE_WINTERMELON, .mImageRow = 0, .mDamage = 80 },
	{ .mProjectileType = ProjectileType::PROJECTILE_FIREBALL, .mImageRow = 0, .mDamage = 40 },
	{ .mProjectileType = ProjectileType::PROJECTILE_STAR, .mImageRow = 0, .mDamage = 20 },
	{ .mProjectileType = ProjectileType::PROJECTILE_SPIKE, .mImageRow = 0, .mDamage = 20 },
	{ .mProjectileType = ProjectileType::PROJECTILE_BASKETBALL, .mImageRow = 0, .mDamage = 75 },
	{ .mProjectileType = ProjectileType::PROJECTILE_KERNEL, .mImageRow = 0, .mDamage = 20 },
	{ .mProjectileType = ProjectileType::PROJECTILE_COBBIG, .mImageRow = 0, .mDamage = 300 },
	{ .mProjectileType = ProjectileType::PROJECTILE_BUTTER, .mImageRow = 0, .mDamage = 40 },
	{ .mProjectileType = ProjectileType::PROJECTILE_ZOMBIE_PEA, .mImageRow = 0, .mDamage = 20 }
};

Projectile::Projectile()
{
}

Projectile::~Projectile()
{
	AttachmentDie(mAttachmentID);
}

void Projectile::ProjectileInitialize(int theX, int theY, int theRenderOrder, int theRow, ProjectileType theProjectileType)
{
	int aGridX = mBoard->PixelToGridXKeepOnBoard(theX, theY);
	mProjectileType = theProjectileType;
	mPosX = theX;
	mPosY = theY;
	mPosZ = 0.0f;
	mVelX = 0.0f;
	mVelY = 0.0f;
	mVelZ = 0.0f;
	mAccZ = 0.0f;
	mShadowY = mBoard->GridToPixelY(aGridX, theRow) + 67.0f;
	mHitTorchwoodGridX = -1;
	mMotionType = ProjectileMotion::MOTION_STRAIGHT;
	mFrame = 0;
	mNumFrames = 1;
	mRow = theRow;
	mCobTargetX = 0.0f;
	mDamageRangeFlags = 0;
	mDead = false;
	mAttachmentID = AttachmentID::ATTACHMENTID_NULL;
	mCobTargetRow = 0;
	mTargetZombieID = ZombieID::ZOMBIEID_NULL;
	mSourcePlantID = PlantID::PLANTID_NULL;
	mSourcePlantLevel = 1;
	mSourceSeedType = SeedType::SEED_NONE;
	mSourceFusionType = 0;
	mTorchwoodLevel = 0;
	mDamageTraitMult = 1.0f;
	mFrostBuildupOnHit = 0;
	mFrostFreezeCs = 0;
	mFrostImmuneCs = 0;
	mChillDurationCs = 0;
	mButterStunCs = 0;
	mButterStunHeavyCs = 0;
	mButterImmuneCs = 0;
	mButterImmuneHeavyCs = 0;
	mButterGloomProjectile = false;
	mIsSecondaryVolleyShot = false;
	mMiniFrostSplash = false;
	mV2VisualSprite = 0;
	mTriFrostMother = false;
	mTriFrostSplitChild = false;
	mApplyIceButterStun = false;
	mCustomBaseDamage = 0;
	mCustomSplashDamage = 0;
	mSplitSourceVolley = 0;
	mOnHighGround = mBoard->mGridSquareType[aGridX][theRow] == GridSquareType::GRIDSQUARE_HIGH_GROUND;
	if (mBoard->StageHasRoof() && theX < 480)
	{
		mShadowY -= 12.0f;
	}
	mRenderOrder = theRenderOrder;
	mRotation = 0.0f;
	mRotationSpeed = 0.0f;
	mWidth = 40;
	mHeight = 40;
	mProjectileAge = 0;
	mClickBackoffCounter = 0;
	mAnimTicksPerFrame = 0;

	switch (mProjectileType)
	{
	case ProjectileType::PROJECTILE_CABBAGE:
	case ProjectileType::PROJECTILE_BUTTER:
		mRotation = -7 * PI / 25;  // DEG_TO_RAD(-50.4f);
		mRotationSpeed = RandRangeFloat(-0.08f, -0.02f);
		break;
	case ProjectileType::PROJECTILE_MELON:
	case ProjectileType::PROJECTILE_WINTERMELON:
		mRotation = -2 * PI / 5;  // DEG_TO_RAD(-72.0f);
		mRotationSpeed = RandRangeFloat(-0.08f, -0.02f);
		break;
	case ProjectileType::PROJECTILE_KERNEL:
		mRotation = 0.0f;
		mRotationSpeed = RandRangeFloat(-0.2f, -0.08f);
		break;
	case ProjectileType::PROJECTILE_SNOWPEA:
	{
		PvzpParticleSystem* aParticle = mApp->AddPvzpParticle(mPosX + 8.0f, mPosY + 13.0f, 400000, ParticleEffect::PARTICLE_SNOWPEA_TRAIL);
		AttachParticle(mAttachmentID, aParticle, 8.0f, 13.0f);
		break;
	}
	case ProjectileType::PROJECTILE_FIREBALL:
		PVZP_ASSERT(false);
		break;
	case ProjectileType::PROJECTILE_COBBIG:
		mWidth = IMAGE_REANIM_COBCANNON_COB->GetWidth();
		mHeight = IMAGE_REANIM_COBCANNON_COB->GetHeight();
		mRotation = PI / 2;
		break;
	case ProjectileType::PROJECTILE_PUFF:
	{
		PvzpParticleSystem* aParticle = mApp->AddPvzpParticle(mPosX + 13.0f, mPosY + 13.0f, 400000, ParticleEffect::PARTICLE_PUFFSHROOM_TRAIL);
		AttachParticle(mAttachmentID, aParticle, 13.0f, 13.0f);
		break;
	}
	case ProjectileType::PROJECTILE_BASKETBALL:
		mRotation = RandRangeFloat(0.0f, 2 * PI);
		mRotationSpeed = RandRangeFloat(0.05f, 0.1f);
		break;
	case ProjectileType::PROJECTILE_STAR:
		mShadowY += 15.0f;
		mRotationSpeed = RandRangeFloat(0.05f, 0.1f);
		if (Rand(2) == 0)
		{
			mRotationSpeed = -mRotationSpeed;
		}
		break;
	default:
		break;
	}

	mAnimCounter = 0;
	mX = static_cast<int>(mPosX);
	mY = static_cast<int>(mPosY);
}

Plant* Projectile::FindCollisionTargetPlant()
{
	Rect aProjectileRect = GetProjectileRect();

	for (Plant* aPlant : mBoard->mPlants)
	{
		if (aPlant->mDead)
			continue;
		if (aPlant->mRow != mRow)
			continue;

		if (mProjectileType == ProjectileType::PROJECTILE_ZOMBIE_PEA)
		{
			if (aPlant->mSeedType == SeedType::SEED_PUFFSHROOM ||
				aPlant->mSeedType == SeedType::SEED_SUNSHROOM ||
				aPlant->mSeedType == SeedType::SEED_POTATOMINE ||
				aPlant->mSeedType == SeedType::SEED_SPIKEWEED ||
				aPlant->mSeedType == SeedType::SEED_SPIKEROCK ||
				aPlant->mSeedType == SeedType::SEED_LILYPAD)  // zombie peas cannot hit low plants
				continue;
		}

		Rect aPlantRect = aPlant->GetPlantRect();
		if (GetRectOverlap(aProjectileRect, aPlantRect) > 8)
		{
			if (mProjectileType == ProjectileType::PROJECTILE_ZOMBIE_PEA)
			{
				return mBoard->GetTopPlantAt(aPlant->mPlantCol, aPlant->mRow, PlantPriority::TOPPLANT_EATING_ORDER);
			}
			else
			{
				return mBoard->GetTopPlantAt(aPlant->mPlantCol, aPlant->mRow, PlantPriority::TOPPLANT_CATAPULT_ORDER);
			}
		}
	}

	return nullptr;
}

bool Projectile::PeaAboutToHitTorchwood()
{
	if (mMotionType != ProjectileMotion::MOTION_STRAIGHT)
		return false;

	if (mProjectileType != ProjectileType::PROJECTILE_PEA && mProjectileType != ProjectileType::PROJECTILE_SNOWPEA)
		return false;

	for (Plant* aPlant : mBoard->mPlants)
	{
		if (aPlant->mDead)
			continue;
		if (aPlant->mSeedType == SeedType::SEED_TORCHWOOD && aPlant->mRow == mRow && !aPlant->NotOnGround() && mHitTorchwoodGridX != aPlant->mPlantCol)
		{
			Rect aPlantAttackRect = aPlant->GetPlantAttackRect(PlantWeapon::WEAPON_PRIMARY);
			Rect aProjectileRect = GetProjectileRect();
			aProjectileRect.mX += 40;

			if (GetRectOverlap(aPlantAttackRect, aProjectileRect) > 10)
			{
				return true;
			}
		}
	}

	return false;
}

Zombie* Projectile::FindCollisionTarget()
{
	if (PeaAboutToHitTorchwood())  // a pea about to hit a torchwood skips zombie collision ("torchwood clip" trick)
		return nullptr;

	Rect aProjectileRect = GetProjectileRect();
	Zombie* aBestZombie = nullptr;
	int aMinX = 0;

	for (Zombie* aZombie : mBoard->mZombies)
	{
		if (aZombie->mDead)
			continue;
		if ((aZombie->mZombieType == ZombieType::ZOMBIE_BOSS || aZombie->mRow == mRow) && aZombie->EffectedByDamage(static_cast<unsigned int>(mDamageRangeFlags)))
		{
			if (aZombie->mZombiePhase == ZombiePhase::PHASE_SNORKEL_WALKING_IN_POOL && mPosZ <= 45.0f)
			{
				continue;
			}

			if (mProjectileType == ProjectileType::PROJECTILE_STAR && mProjectileAge < 25 && mVelX >= 0.0f && aZombie->mZombieType == ZombieType::ZOMBIE_DIGGER)
			{
				continue;
			}

			Rect aZombieRect = aZombie->GetZombieRect();
			if (GetRectOverlap(aProjectileRect, aZombieRect) >= 0)
			{
				if (aBestZombie == nullptr || aZombie->mX < aMinX)
				{
					aBestZombie = aZombie;
					aMinX = aZombie->mX;
				}
			}
		}
	}

	return aBestZombie;
}

void Projectile::CheckForCollision()
{
	if (mMotionType == ProjectileMotion::MOTION_PUFF && mProjectileAge >= 75)
	{
		Die();
		return;
	}

	if (mPosX > WIDE_BOARD_WIDTH || mPosX + mWidth < 0.0f)
	{
		Die();
		return;
	}

	if (mMotionType == ProjectileMotion::MOTION_HOMING)
	{
		Zombie* aZombie = mBoard->ZombieTryToGet(mTargetZombieID);
		if (aZombie && aZombie->EffectedByDamage(static_cast<unsigned int>(mDamageRangeFlags)))
		{
			Rect aProjectileRect = GetProjectileRect();
			Rect aZombieRect = aZombie->GetZombieRect();
			if (GetRectOverlap(aProjectileRect, aZombieRect) >= 0 && mPosY > aZombieRect.mY&& mPosY < aZombieRect.mY + aZombieRect.mHeight)
			{
				DoImpact(aZombie);
			}
		}
		return;
	}

	if ((mProjectileType == ProjectileType::PROJECTILE_STAR && (mPosY > 600.0f || mPosY < 40.0f)) ||
		(mButterGloomProjectile && (mPosY > 640.0f || mPosY < -40.0f)))
	{
		Die();
		return;
	}

	if ((mProjectileType == ProjectileType::PROJECTILE_PEA || mProjectileType == ProjectileType::PROJECTILE_STAR) && mShadowY - mPosY > 90.0f)
	{
		return;
	}

	if (mMotionType == ProjectileMotion::MOTION_FLOAT_OVER)
	{
		return;
	}

	if (mProjectileType == ProjectileType::PROJECTILE_ZOMBIE_PEA)
	{
		Plant* aPlant = FindCollisionTargetPlant();
		if (aPlant)
		{
			const ProjectileDefinition& aProjectileDef = GetProjectileDef();
			aPlant->mPlantHealth -= aProjectileDef.mDamage;
			aPlant->GrantTankDamageXp(aProjectileDef.mDamage);
			aPlant->mEatenFlashCountdown = std::max(aPlant->mEatenFlashCountdown, 25);

			mApp->PlayFoley(FoleyType::FOLEY_SPLAT);
			mApp->AddPvzpParticle(mPosX - 3.0f, mPosY + 17.0f, mRenderOrder + 1, ParticleEffect::PARTICLE_PEA_SPLAT);
			Die();
		}
		return;
	}

	Zombie* aZombie = FindCollisionTarget();
	if (aZombie)
	{
		if (aZombie->mOnHighGround && CantHitHighGround())
		{
			return;
		}

		DoImpact(aZombie);
	}
}

bool Projectile::CantHitHighGround()
{
	if (mMotionType == ProjectileMotion::MOTION_BACKWARDS || mMotionType == ProjectileMotion::MOTION_HOMING || mButterGloomProjectile)
		return false;

	return (
		mProjectileType == ProjectileType::PROJECTILE_PEA ||
		mProjectileType == ProjectileType::PROJECTILE_SNOWPEA ||
		mProjectileType == ProjectileType::PROJECTILE_STAR ||
		mProjectileType == ProjectileType::PROJECTILE_PUFF ||
		mProjectileType == ProjectileType::PROJECTILE_FIREBALL
		) && !mOnHighGround;
}

void Projectile::CheckForHighGround()
{
	float aShadowDelta = mShadowY - mPosY;

	if (mProjectileType == ProjectileType::PROJECTILE_PEA ||
		mProjectileType == ProjectileType::PROJECTILE_SNOWPEA ||
		mProjectileType == ProjectileType::PROJECTILE_FIREBALL ||
		mProjectileType == ProjectileType::PROJECTILE_SPIKE ||
		mProjectileType == ProjectileType::PROJECTILE_COBBIG)
	{
		if (aShadowDelta < 28.0f)
		{
			DoImpact(nullptr);
			return;
		}
	}

	if (mProjectileType == ProjectileType::PROJECTILE_PUFF && aShadowDelta < 0.0f)
	{
		DoImpact(nullptr);
		return;
	}

	if (mProjectileType == ProjectileType::PROJECTILE_STAR && aShadowDelta < 23.0f)
	{
		DoImpact(nullptr);
		return;
	}

	if (CantHitHighGround())
	{
		int aGridX = mBoard->PixelToGridXKeepOnBoard(mPosX + 30, mPosY);
		if (mBoard->mGridSquareType[aGridX][mRow] == GridSquareType::GRIDSQUARE_HIGH_GROUND)
		{
			DoImpact(nullptr);
		}
	}
}

bool Projectile::IsSplashDamage(Zombie* theZombie)
{
	if (mProjectileType == ProjectileType::PROJECTILE_FIREBALL && theZombie && theZombie->IsFireResistant())
		return false;

	return
		mProjectileType == ProjectileType::PROJECTILE_MELON ||
		mProjectileType == ProjectileType::PROJECTILE_WINTERMELON ||
		mProjectileType == ProjectileType::PROJECTILE_FIREBALL;
}

unsigned int Projectile::GetDamageFlags(Zombie* theZombie)
{
	unsigned int aDamageFlags = 0U;

	if (IsSplashDamage(theZombie))
	{
		SetBit(aDamageFlags, static_cast<int>(DamageFlags::DAMAGE_HITS_SHIELD_AND_BODY), true);
	}
	else if (mMotionType == ProjectileMotion::MOTION_LOBBED || mMotionType == ProjectileMotion::MOTION_BACKWARDS)
	{
		SetBit(aDamageFlags, static_cast<int>(DamageFlags::DAMAGE_BYPASSES_SHIELD), true);
	}
	else if (mMotionType == ProjectileMotion::MOTION_STAR && mVelX < 0.0f)
	{
		SetBit(aDamageFlags, static_cast<int>(DamageFlags::DAMAGE_BYPASSES_SHIELD), true);
	}

	if (mProjectileType == ProjectileType::PROJECTILE_SNOWPEA || mProjectileType == ProjectileType::PROJECTILE_WINTERMELON)
	{
		SetBit(aDamageFlags, static_cast<int>(DamageFlags::DAMAGE_FREEZE), true);
	}

	return aDamageFlags;
}

bool Projectile::IsZombieHitBySplash(Zombie* theZombie)
{
	Rect aProjectileRect = GetProjectileRect();
	if (mProjectileType == ProjectileType::PROJECTILE_FIREBALL)
	{
		aProjectileRect.mWidth = 100;
	}

	int aRowDeviation = theZombie->mRow - mRow;
	Rect aZombieRect = theZombie->GetZombieRect();
	if (theZombie->IsFireResistant() && mProjectileType == ProjectileType::PROJECTILE_FIREBALL)
	{
		return false;
	}

	if (theZombie->mZombieType == ZombieType::ZOMBIE_BOSS)
	{
		aRowDeviation = 0;
	}
	if (mProjectileType == ProjectileType::PROJECTILE_FIREBALL)
	{
		if (aRowDeviation != 0)
		{
			return false;
		}
	}
	else if (aRowDeviation > 1 || aRowDeviation < -1)
	{
		return false;
	}

	return theZombie->EffectedByDamage(static_cast<unsigned int>(mDamageRangeFlags)) && GetRectOverlap(aProjectileRect, aZombieRect) >= 0;
}

void Projectile::DoSplashDamage(Zombie* theZombie)
{
	const ProjectileDefinition& aProjectileDef = GetProjectileDef();

	int aZombiesGetSplashed = 0;
	for (Zombie* aZombie : mBoard->mZombies)
	{
		if (aZombie->mDead)
			continue;
		if (aZombie != theZombie && IsZombieHitBySplash(aZombie))
		{
			aZombiesGetSplashed++;
		}
	}

	const bool aLevelingActive = mBoard && mBoard->IsPlantLevelingActive();
	const int aBaseDirect = (mCustomBaseDamage > 0) ? mCustomBaseDamage : aProjectileDef.mDamage;
	int aOriginalDamage = ScaleProjectileDamageForLevel(this, aBaseDirect);
	int aSplashDamage = (mCustomSplashDamage > 0)
		? ScaleProjectileDamageForLevel(this, mCustomSplashDamage)
		: (aOriginalDamage / 3);
	if (aLevelingActive && mCustomSplashDamage <= 0)
	{
		if (mProjectileType == ProjectileType::PROJECTILE_FIREBALL && mTorchwoodLevel >= 3)
		{
			const float aRatio = LevelingSystem::GetTorchwoodSplashRatio(mTorchwoodLevel);
			aSplashDamage = std::max(1, static_cast<int>(std::lround(static_cast<float>(aOriginalDamage) * aRatio)));
		}
		else if ((mProjectileType == ProjectileType::PROJECTILE_MELON || mProjectileType == ProjectileType::PROJECTILE_WINTERMELON) &&
			mSourcePlantLevel >= 3)
		{
			const float aRatio = LevelingSystem::GetMelonSplashRatio(mSourcePlantLevel);
			aSplashDamage = std::max(1, static_cast<int>(std::lround(static_cast<float>(aOriginalDamage) * aRatio)));
		}
	}
	int aMaxSplashDamageAmount = aOriginalDamage * 7;
	if (mProjectileType == ProjectileType::PROJECTILE_FIREBALL)
	{
		aMaxSplashDamageAmount = aOriginalDamage;
	}
	int aSplashDamageAmount = aSplashDamage * aZombiesGetSplashed;
	if (aSplashDamageAmount > aMaxSplashDamageAmount && aZombiesGetSplashed > 0)
	{
		aSplashDamage = std::max(1, aMaxSplashDamageAmount / aZombiesGetSplashed);
	}

	const bool aIsMelon = (mProjectileType == ProjectileType::PROJECTILE_MELON || mProjectileType == ProjectileType::PROJECTILE_WINTERMELON);
	const auto aFusion = static_cast<LevelingSystem::PlantFusionType>(mSourceFusionType);
	const bool aCanCoreCrack = aLevelingActive && aIsMelon && !LevelingSystem::IsV2Fusion(aFusion) && mSourcePlantLevel >= 5;

	for (Zombie* aZombie : mBoard->mZombies)
	{
		if (aZombie->mDead)
			continue;
		if (IsZombieHitBySplash(aZombie))
		{
			const int aHpBefore = GetTotalZombieHp(aZombie);
			const bool aWasAlive = !aZombie->IsDeadOrDying();
			unsigned int aDamageFlags = GetDamageFlags(aZombie);
			if (aZombie == theZombie)
			{
				int aDirectDmg = aOriginalDamage;
				if (aCanCoreCrack && aZombie->mBodyMaxHealth >= 850)
				{
					aDirectDmg = ScaleProjectileDamageForLevel(
						this, aBaseDirect, LevelingSystem::GetMelonHeavyDirectBonusMult(mSourcePlantLevel));
				}
				aZombie->TakeDamage(aDirectDmg, aDamageFlags);
				if (mProjectileType == ProjectileType::PROJECTILE_WINTERMELON && mFrostBuildupOnHit > 0 && !aZombie->IsDeadOrDying())
				{
					aZombie->AddFrostBuildup(mFrostBuildupOnHit, mFrostFreezeCs, mFrostImmuneCs);
				}
			}
			else
			{
				aZombie->TakeDamage(aSplashDamage, aDamageFlags);
			}
			if (mProjectileType == ProjectileType::PROJECTILE_WINTERMELON && mChillDurationCs > 1000 && aZombie->CanBeChilled())
			{
				if (aZombie->mChilledCounter < mChillDurationCs)
				{
					aZombie->mChilledCounter = mChillDurationCs;
					aZombie->UpdateAnimSpeed();
				}
			}
			AwardProjectileHitXp(this, aZombie, aHpBefore, aWasAlive, aZombie != theZombie);
		}
	}
}

void Projectile::UpdateLobMotion()
{
	if (mProjectileType == ProjectileType::PROJECTILE_COBBIG && mPosZ < -700.0f)
	{
		mVelZ = 8.0f;
		mRow = mCobTargetRow;
		mPosX = mCobTargetX;
		int aCobTargetCol = mBoard->PixelToGridXKeepOnBoard(mCobTargetX, 0);
		mPosY = mBoard->GridToPixelY(aCobTargetCol, mCobTargetRow);
		mShadowY = mPosY + 67.0f;
		mRotation = -PI / 2;
	}

	mVelZ += mAccZ;
	if (mApp->mGameMode == GameMode::GAMEMODE_CHALLENGE_HIGH_GRAVITY)
	{
		mVelZ += mAccZ;
	}
	mPosX += mVelX;
	mPosY += mVelY;
	mPosZ += mVelZ;

	bool isRising = mVelZ < 0.0f;
	if (mTriFrostSplitChild && (isRising || mProjectileAge < 12))
	{
		return;
	}
	if (isRising && (mProjectileType == ProjectileType::PROJECTILE_BASKETBALL || mProjectileType == ProjectileType::PROJECTILE_COBBIG))
	{
		return;
	}
	if (mProjectileAge > 20)
	{
		if (isRising)
		{
			return;
		}

		float aMinCollisionZ = 0.0f;
		if (mProjectileType == ProjectileType::PROJECTILE_BUTTER)
		{
			aMinCollisionZ = -32.0f;
		}
		else if (mProjectileType == ProjectileType::PROJECTILE_BASKETBALL)
		{
			aMinCollisionZ = 60.0f;
		}
		else if (mProjectileType == ProjectileType::PROJECTILE_MELON || mProjectileType == ProjectileType::PROJECTILE_WINTERMELON)
		{
			aMinCollisionZ = -35.0f;
		}
		else if (mProjectileType == ProjectileType::PROJECTILE_CABBAGE || mProjectileType == ProjectileType::PROJECTILE_KERNEL)
		{
			aMinCollisionZ = -30.0f;
		}
		else if (mProjectileType == ProjectileType::PROJECTILE_COBBIG)
		{
			aMinCollisionZ = -60.0f;
		}
		if (mBoard->mPlantRow[mRow] == PlantRowType::PLANTROW_POOL)
		{
			aMinCollisionZ += 40.0f;
		}

		if (mPosZ <= aMinCollisionZ)
		{
			return;
		}
	}

	Plant* aPlant = nullptr;
	Zombie* aZombie = nullptr;
	if (mProjectileType == ProjectileType::PROJECTILE_BASKETBALL || mProjectileType == ProjectileType::PROJECTILE_ZOMBIE_PEA)
	{
		aPlant = FindCollisionTargetPlant();
	}
	else
	{
		aZombie = FindCollisionTarget();
	}

	float aGroundZ = 80.0f;
	if (mProjectileType == ProjectileType::PROJECTILE_COBBIG)
	{
		aGroundZ = -40.0f;
	}
	bool hitGround = mPosZ > aGroundZ;
	if (aZombie == nullptr && aPlant == nullptr && !hitGround)
	{
		return;
	}

	if (aPlant)
	{
		Plant* aUmbrellaPlant = mBoard->FindUmbrellaPlant(aPlant->mPlantCol, aPlant->mRow);
		if (aUmbrellaPlant)
		{
			if (aUmbrellaPlant->mState == PlantState::STATE_UMBRELLA_REFLECTING)
			{
				mApp->PlayFoley(FoleyType::FOLEY_SPLAT);
				int aRenderPosition = Board::MakeRenderOrder(RenderLayer::RENDER_LAYER_TOP, 0, 1);
				mApp->AddPvzpParticle(mPosX + 20.0f, mPosY + 20.0f, aRenderPosition, ParticleEffect::PARTICLE_UMBRELLA_REFLECT);
				if (mBoard->IsPlantLevelingActive())
				{
					aUmbrellaPlant->GrantLevelXp(LevelingSystem::UMBRELLA_DEFLECT_XP);
					const int aHeal = LevelingSystem::GetUmbrellaDeflectHeal(aUmbrellaPlant->mPlantLevel);
					if (aHeal > 0)
					{
						aUmbrellaPlant->mPlantHealth = std::min(aUmbrellaPlant->mPlantMaxHealth, aUmbrellaPlant->mPlantHealth + aHeal);
					}
					const int aBounceDmg = LevelingSystem::GetUmbrellaBounceDamage(aUmbrellaPlant->mPlantLevel);
					if (aBounceDmg > 0)
					{
						std::vector<Zombie*> aCandidates;
						for (Zombie* aCand : mBoard->mZombies)
						{
							if (aCand && !aCand->mDead && !aCand->IsDeadOrDying() && !aCand->mMindControlled && aCand->mPosX <= BOARD_WIDTH)
							{
								aCandidates.push_back(aCand);
							}
						}
						if (!aCandidates.empty())
						{
							Zombie* aTarget = aCandidates[static_cast<size_t>(Sexy::Rand(static_cast<int>(aCandidates.size())))];
							aTarget->TakeDamage(aBounceDmg, static_cast<unsigned int>(1U << DamageFlags::DAMAGE_BYPASSES_SHIELD));
						}
					}
				}
				Die();
			}
			else if (aUmbrellaPlant->mState != PlantState::STATE_UMBRELLA_TRIGGERED)
			{
				mApp->PlayFoley(FoleyType::FOLEY_UMBRELLA);
				aUmbrellaPlant->DoSpecial();
			}
		}
		else
		{
			const int aDmg = GetProjectileDef().mDamage;
			aPlant->mPlantHealth -= aDmg;
			aPlant->GrantTankDamageXp(aDmg);
			aPlant->mEatenFlashCountdown = std::max(aPlant->mEatenFlashCountdown, 25);
			mApp->PlayFoley(FoleyType::FOLEY_SPLAT);
			Die();
		}
	}
	else if (mProjectileType == ProjectileType::PROJECTILE_COBBIG)
	{
		std::vector<CobTargetSnapshot> aSnapshots;
		const bool aTrackXp = mBoard->IsPlantLevelingActive() && mSourcePlantID != PlantID::PLANTID_NULL;
		if (aTrackXp)
		{
			for (Zombie* aZ : mBoard->mZombies)
			{
				if (!aZ->mDead && !aZ->IsDeadOrDying())
				{
					aSnapshots.push_back({ mBoard->ZombieGetID(aZ), GetTotalZombieHp(aZ) });
				}
			}
		}
		int aBeforeGargantuarCount = mBoard->GetLiveGargantuarCount();
		mBoard->KillAllZombiesInRadius(mRow, mPosX + 80, mPosY + 40, 115, 1, true, mDamageRangeFlags);
		if (aTrackXp)
		{
			for (const CobTargetSnapshot& aSnap : aSnapshots)
			{
				Zombie* aZ = mBoard->ZombieTryToGet(aSnap.mID);
				if (aZ)
				{
					AwardProjectileHitXp(this, aZ, aSnap.mHpBefore, true);
				}
			}
		}
		int aAfterGargantuarCount = mBoard->GetLiveGargantuarCount();
		mBoard->mGargantuarsKillsByCornCob += aBeforeGargantuarCount - aAfterGargantuarCount;
		if (mBoard->mGargantuarsKillsByCornCob >= 2)
			ReportAchievement::GiveAchievement(mApp, PopcornParty, true);

		DoImpact(nullptr);
	}
	else
	{
		DoImpact(aZombie);
	}
}

void Projectile::UpdateNormalMotion()
{
	if (mMotionType == ProjectileMotion::MOTION_BACKWARDS)
	{
		mPosX -= 3.33f;
	}
	else if (mMotionType == ProjectileMotion::MOTION_HOMING)
	{
		Zombie* aZombie = mBoard->ZombieTryToGet(mTargetZombieID);
		if (aZombie && aZombie->EffectedByDamage(static_cast<unsigned int>(mDamageRangeFlags)))
		{
			Rect aZombieRect = aZombie->GetZombieRect();
			SexyVector2 aTargetCenter(aZombie->ZombieTargetLeadX(0.0f), aZombieRect.mY + aZombieRect.mHeight / 2);
			SexyVector2 aProjectileCenter(mPosX + mWidth / 2, mPosY + mHeight / 2);
			SexyVector2 aToTarget = (aTargetCenter - aProjectileCenter).Normalize();
			SexyVector2 aMotion(mVelX, mVelY);

			aMotion += aToTarget * (0.001f * mProjectileAge);
			aMotion = aMotion.Normalize();
			aMotion *= 2.0f;

			mVelX = aMotion.x;
			mVelY = aMotion.y;
			mRotation = -atan2(mVelY, mVelX);
		}

		mPosY += mVelY;
		mPosX += mVelX;
		mShadowY += mVelY;
		mRow = mBoard->PixelToGridYKeepOnBoard(mPosX, mPosY);
	}
	else if (mMotionType == ProjectileMotion::MOTION_STAR)
	{
		mPosY += mVelY;
		mPosX += mVelX;
		mShadowY += mVelY;

		if (mVelY != 0.0f)
		{
			mRow = mBoard->PixelToGridYKeepOnBoard(mPosX, mPosY);
		}
	}
	else if (mMotionType == ProjectileMotion::MOTION_BEE)
	{
		if (mProjectileAge < 60)
		{
			mPosY -= 0.5f;
		}
		mPosX += 3.33f;
	}
	else if (mMotionType == ProjectileMotion::MOTION_FLOAT_OVER)
	{
		if (mVelZ < 0.0f)
		{
			mVelZ += 0.002f;
			mVelZ = std::min(mVelZ, 0.0f);
			mPosY += mVelZ;
			mRotation = 0.3f - 0.7f * mVelZ * PI * 0.25f;
		}
		mPosX += 0.4f;
	}
	else if (mMotionType == ProjectileMotion::MOTION_BEE_BACKWARDS)
	{
		if (mProjectileAge < 60)
		{
			mPosY -= 0.5f;
		}
		mPosX -= 3.33f;
	}
	else if (mMotionType == ProjectileMotion::MOTION_THREEPEATER)
	{
		mPosX += 3.33f;
		mPosY += mVelY;
		mVelY *= 0.97f;
		mShadowY += mVelY;
	}
	else
	{
		mPosX += 3.33f;
	}

	if (mApp->mGameMode == GameMode::GAMEMODE_CHALLENGE_HIGH_GRAVITY)
	{
		if (mMotionType == ProjectileMotion::MOTION_FLOAT_OVER)
		{
			mVelZ += 0.004f;
		}
		else
		{
			mVelZ += 0.2f;
		}

		mPosY += mVelZ;
	}

	CheckForCollision();
	CheckForHighGround();
}

void Projectile::UpdateMotion()
{
	if (mAnimTicksPerFrame > 0)
	{
		mAnimCounter = (mAnimCounter + 1) % (mNumFrames * mAnimTicksPerFrame);
		mFrame = mAnimCounter / mAnimTicksPerFrame;
	}

	int aOldRow = mRow;
	float aOldY = mBoard->GetPosYBasedOnRow(mPosX, mRow);
	if (mMotionType == ProjectileMotion::MOTION_LOBBED)
	{
		UpdateLobMotion();
	}
	else
	{
		UpdateNormalMotion();
	}

	float aSlopeHeightChange = mBoard->GetPosYBasedOnRow(mPosX, aOldRow) - aOldY;
	if (mProjectileType == ProjectileType::PROJECTILE_COBBIG)
	{
		aSlopeHeightChange = 0.0f;  // Fix The Roof Offset Bug of Corn Cob
	}
	if (mMotionType == ProjectileMotion::MOTION_FLOAT_OVER)
	{
		mPosY += aSlopeHeightChange;
	}
	if (mMotionType == ProjectileMotion::MOTION_LOBBED)
	{
		mPosY += aSlopeHeightChange;
		mPosZ -= aSlopeHeightChange;
	}
	mShadowY += aSlopeHeightChange;
	mX = static_cast<int>(mPosX);
	mY = static_cast<int>(mPosY + mPosZ);
}

void Projectile::PlayImpactSound(Zombie* theZombie)
{
	bool aPlayHelmSound = true;
	bool aPlaySplatSound = true;
	if (mProjectileType == ProjectileType::PROJECTILE_KERNEL)
	{
		mApp->PlayFoley(FoleyType::FOLEY_KERNEL_SPLAT);
		aPlayHelmSound = false;
		aPlaySplatSound = false;
	}
	else if (mProjectileType == ProjectileType::PROJECTILE_BUTTER)
	{
		mApp->PlayFoley(FoleyType::FOLEY_BUTTER);
		aPlaySplatSound = false;
	}
	else if (mProjectileType == ProjectileType::PROJECTILE_FIREBALL && IsSplashDamage(theZombie))
	{
		mApp->PlayFoley(FoleyType::FOLEY_IGNITE);
		aPlayHelmSound = false;
		aPlaySplatSound = false;
	}
	else if (mProjectileType == ProjectileType::PROJECTILE_MELON || mProjectileType == ProjectileType::PROJECTILE_WINTERMELON)
	{
		mApp->PlayFoley(FoleyType::FOLEY_MELONIMPACT);
		aPlaySplatSound = false;
	}

	if (aPlayHelmSound && theZombie)
	{
		if (theZombie->mHelmType == HELMTYPE_PAIL)
		{
			mApp->PlayFoley(FoleyType::FOLEY_SHIELD_HIT);
			aPlaySplatSound = false;
		}
		else if (theZombie->mHelmType == HELMTYPE_TRAFFIC_CONE || theZombie->mHelmType == HELMTYPE_DIGGER || theZombie->mHelmType == HELMTYPE_FOOTBALL)
		{
			mApp->PlayFoley(FoleyType::FOLEY_PLASTIC_HIT);
		}
	}

	if (aPlaySplatSound)
	{
		mApp->PlayFoley(FoleyType::FOLEY_SPLAT);
	}
}

void Projectile::DoImpact(Zombie* theZombie)
{
	PlayImpactSound(theZombie);

	if (IsSplashDamage(theZombie))
	{
		if (mProjectileType == ProjectileType::PROJECTILE_FIREBALL && theZombie)
		{
			theZombie->RemoveColdEffects();
		}

		DoSplashDamage(theZombie);
	}
	else if (theZombie)
	{
		const int aHpBefore = GetTotalZombieHp(theZombie);
		const bool aWasAlive = !theZombie->IsDeadOrDying();
		const bool aWasChilledOrFrozen = (theZombie->mChilledCounter > 0 || theZombie->mIceTrapCounter > 0);
		unsigned int aDamageFlags = GetDamageFlags(theZombie);

		float aCondMult = 1.0f;
		int aFlatBonus = 0;
		const auto aFusion = static_cast<LevelingSystem::PlantFusionType>(mSourceFusionType);
		SeedType aEffSeed = mSourceSeedType;
		Plant* aSrc = (mSourcePlantID != PlantID::PLANTID_NULL)
			? mBoard->mPlants.DataArrayTryToGet(static_cast<unsigned int>(mSourcePlantID))
			: nullptr;
		if (aEffSeed == SeedType::SEED_NONE && aSrc)
		{
			aEffSeed = (aSrc->mSeedType == SeedType::SEED_IMITATER && aSrc->mImitaterType != SeedType::SEED_NONE)
				? aSrc->mImitaterType
				: aSrc->mSeedType;
		}

		if (mBoard && mBoard->IsPlantLevelingActive() && mSourcePlantLevel >= 5)
		{
			const auto aSub = LevelingSystem::GetPlantGrowthSubClass(aEffSeed, aFusion);
			if (aSub == LevelingSystem::PlantGrowthSubClass::PrecisionShooter && aSrc && !aSrc->mDead)
			{
				const int32_t aTargetId = static_cast<int32_t>(mBoard->ZombieGetID(theZombie));
				if (aSrc->mLastTargetZombieID == aTargetId)
				{
					aSrc->mConsecutiveTargetHits++;
				}
				else
				{
					aSrc->mLastTargetZombieID = aTargetId;
					aSrc->mConsecutiveTargetHits = 1;
				}
				if (aSrc->mConsecutiveTargetHits > 0 && (aSrc->mConsecutiveTargetHits % 3 == 0))
				{
					aFlatBonus += LevelingSystem::GetPrecisionFocusVolleyBonusDmg(aEffSeed, mSourcePlantLevel, theZombie->IsFlying());
				}
			}
			else if (mProjectileType == ProjectileType::PROJECTILE_SNOWPEA && aWasChilledOrFrozen && aSrc && !aSrc->mDead)
			{
				aSrc->mShotCounter++;
				if (aSrc->mShotCounter % 4 == 0)
				{
					aCondMult *= LevelingSystem::GetSnowPeaBrittleBonusMult(mSourcePlantLevel);
				}
			}
			else if (aSub == LevelingSystem::PlantGrowthSubClass::DirectLobber && theZombie->mHelmHealth > 0)
			{
				aCondMult *= LevelingSystem::GetDirectLobArmorBonusMult(aEffSeed, mSourcePlantLevel);
			}
		}

		const int aBaseDirect = (mCustomBaseDamage > 0) ? mCustomBaseDamage : GetProjectileDef().mDamage;
		const int aDmg = ScaleProjectileDamageForLevel(this, aBaseDirect, aCondMult) + aFlatBonus;
		theZombie->TakeDamage(aDmg, aDamageFlags);

		if (mProjectileType == ProjectileType::PROJECTILE_SNOWPEA && mChillDurationCs > 1000 && theZombie->CanBeChilled())
		{
			if (theZombie->mChilledCounter < mChillDurationCs)
			{
				theZombie->mChilledCounter = mChillDurationCs;
				theZombie->UpdateAnimSpeed();
			}
		}
		if (mFrostBuildupOnHit > 0 && !theZombie->IsDeadOrDying())
		{
			theZombie->AddFrostBuildup(mFrostBuildupOnHit, mFrostFreezeCs, mFrostImmuneCs);
		}
		AwardProjectileHitXp(this, theZombie, aHpBefore, aWasAlive, false);

		// Tri-Frost Pult Lv.5 Frost Cascade (20 frost splash) / Super Pult Lv.5 Harvest Splash (16 non-frost splash).
		if (mMiniFrostSplash && mProjectileType == ProjectileType::PROJECTILE_CABBAGE)
		{
			const bool aIsFrostCascade =
				static_cast<LevelingSystem::PlantFusionType>(mSourceFusionType) == LevelingSystem::PlantFusionType::FUSION_V2_TRIFROST_PULT;
			const int aMiniDmg = (mCustomSplashDamage > 0)
				? mCustomSplashDamage
				: std::max(1, static_cast<int>(std::lround(static_cast<float>(aDmg) * 0.25f)));
			Rect aMiniRect(mX - 40, mY - 20, mWidth + 80, mHeight + 40);
			unsigned int aSplashFlags = 0U;
			SetBit(aSplashFlags, static_cast<int>(DamageFlags::DAMAGE_HITS_SHIELD_AND_BODY), true);
			if (aIsFrostCascade)
			{
				SetBit(aSplashFlags, static_cast<int>(DamageFlags::DAMAGE_FREEZE), true);
			}
			for (Zombie* aSplashZ : mBoard->mZombies)
			{
				if (!aSplashZ || aSplashZ->mDead || aSplashZ == theZombie)
					continue;
				const int aRowDiff = (aSplashZ->mZombieType == ZombieType::ZOMBIE_BOSS) ? 0 : (aSplashZ->mRow - mRow);
				if (aRowDiff < -1 || aRowDiff > 1)
					continue;
				if (!aSplashZ->EffectedByDamage(static_cast<unsigned int>(mDamageRangeFlags)))
					continue;
				if (GetRectOverlap(aMiniRect, aSplashZ->GetZombieRect()) >= 0)
				{
					const int aSHpBefore = GetTotalZombieHp(aSplashZ);
					const bool aSWasAlive = !aSplashZ->IsDeadOrDying();
					aSplashZ->TakeDamage(aMiniDmg, aSplashFlags);
					if (aIsFrostCascade && aSplashZ->CanBeChilled())
						aSplashZ->ApplyChill(false);
					AwardProjectileHitXp(this, aSplashZ, aSHpBefore, aSWasAlive, true);
				}
			}
			mApp->AddPvzpParticle(
				mPosX + 12.0f,
				mPosY + 12.0f,
				mRenderOrder + 1,
				aIsFrostCascade ? ParticleEffect::PARTICLE_SNOWPEA_SPLAT : ParticleEffect::PARTICLE_CABBAGE_SPLAT);
		}
	}

	float aLastPosX = mPosX - mVelX;
	float aLastPosY = mPosY + mPosZ - mVelY - mVelZ;
	ParticleEffect aEffect = ParticleEffect::PARTICLE_NONE;
	float aSplatPosX = mPosX + 12.0f;
	float aSplatPosY = mPosY + 12.0f;
	switch (mProjectileType)
	{
	case ProjectileType::PROJECTILE_MELON:
		mApp->AddPvzpParticle(aLastPosX + 30.0f, aLastPosY + 30.0f, mRenderOrder + 1, ParticleEffect::PARTICLE_MELONSPLASH);
		break;
	case ProjectileType::PROJECTILE_WINTERMELON:
		if (mTriFrostMother)
		{
			// Mother impact uses pure icy-cyan SpawnTriFrostShatterBurst (no vanilla red-flesh watermelon chunks!).
			mApp->AddPvzpParticle(aLastPosX + 22.0f, aLastPosY + 22.0f, mRenderOrder + 1, ParticleEffect::PARTICLE_SNOWPEA_PUFF);
		}
		else if (mTriFrostSplitChild)
		{
			mApp->AddPvzpParticle(aLastPosX + 20.0f, aLastPosY + 20.0f, mRenderOrder + 1, ParticleEffect::PARTICLE_SNOWPEA_PUFF);
			mApp->AddPvzpParticle(aLastPosX + 20.0f, aLastPosY + 20.0f, mRenderOrder + 1, ParticleEffect::PARTICLE_SNOWPEA_SPLAT);
		}
		else
		{
			mApp->AddPvzpParticle(aLastPosX + 30.0f, aLastPosY + 30.0f, mRenderOrder + 1, ParticleEffect::PARTICLE_WINTERMELON);
		}
		break;
	case ProjectileType::PROJECTILE_COBBIG:
	{
		int aRenderOrder = Board::MakeRenderOrder(RenderLayer::RENDER_LAYER_GROUND, mCobTargetRow, 2);
		mApp->AddPvzpParticle(mPosX + 80.0f, mPosY + 40.0f, aRenderOrder, ParticleEffect::PARTICLE_BLASTMARK);
		mApp->AddPvzpParticle(mPosX + 80.0f, mPosY + 40.0f, mRenderOrder + 1, ParticleEffect::PARTICLE_POPCORNSPLASH);
		mApp->PlaySample(SOUND_DOOMSHROOM);
		mBoard->ShakeBoard(3, -4);
		break;
	}
	case ProjectileType::PROJECTILE_PEA:
		aSplatPosX -= 15.0f;
		aEffect = ParticleEffect::PARTICLE_PEA_SPLAT;
		break;
	case ProjectileType::PROJECTILE_SNOWPEA:
		aSplatPosX -= 15.0f;
		aEffect = ParticleEffect::PARTICLE_SNOWPEA_SPLAT;
		break;
	case ProjectileType::PROJECTILE_FIREBALL:
	{
		if (IsSplashDamage(theZombie))
		{
			Reanimation* aFireReanim = mApp->AddReanimation(mPosX + 38.0f, mPosY - 20.0f, mRenderOrder + 1, ReanimationType::REANIM_JALAPENO_FIRE);
			aFireReanim->mAnimTime = 0.25f;
			aFireReanim->mAnimRate = 24.0f;
			aFireReanim->OverrideScale(0.7f, 0.4f);
		}
		break;
	}
	case ProjectileType::PROJECTILE_STAR:
		aEffect = ParticleEffect::PARTICLE_STAR_SPLAT;
		break;
	case ProjectileType::PROJECTILE_PUFF:
		aSplatPosX -= 20.0f;
		aEffect = ParticleEffect::PARTICLE_PUFF_SPLAT;
		break;
	case ProjectileType::PROJECTILE_CABBAGE:
	{
		aSplatPosX = aLastPosX - 38.0f;
		aSplatPosY = aLastPosY + 23.0f;
		const bool aIsIceCabbage = mTriFrostSplitChild &&
			static_cast<LevelingSystem::PlantFusionType>(mSourceFusionType) == LevelingSystem::PlantFusionType::FUSION_V2_TRIFROST_PULT;
		aEffect = aIsIceCabbage ? ParticleEffect::PARTICLE_SNOWPEA_SPLAT : ParticleEffect::PARTICLE_CABBAGE_SPLAT;
		break;
	}
	case ProjectileType::PROJECTILE_BUTTER:
		aSplatPosX = aLastPosX - 20.0f;
		aSplatPosY = aLastPosY + 63.0f;
		if (mTriFrostSplitChild &&
			static_cast<LevelingSystem::PlantFusionType>(mSourceFusionType) == LevelingSystem::PlantFusionType::FUSION_V2_TRIFROST_PULT)
		{
			mApp->AddPvzpParticle(aLastPosX + 16.0f, aLastPosY + 16.0f, mRenderOrder + 1, ParticleEffect::PARTICLE_SNOWPEA_PUFF);
		}
		aEffect = ParticleEffect::PARTICLE_BUTTER_SPLAT;

		if (theZombie)
		{
			if (mButterGloomProjectile || mApplyIceButterStun)
			{
				const bool aIsHeavy = IsHeavyButterTarget(theZombie);
				theZombie->TryApplyButterStun(
					aIsHeavy ? mButterStunHeavyCs : mButterStunCs,
					aIsHeavy ? mButterImmuneHeavyCs : mButterImmuneCs);
			}
			else
			{
				theZombie->ApplyButter();
			}
		}
		break;
	default:
		break;
	}

	if (aEffect != ParticleEffect::PARTICLE_NONE)
	{
		if (theZombie)
		{
			float aPosX = aSplatPosX + 52.0f - theZombie->mX;
			float aPosY = aSplatPosY - theZombie->mY;
			if (theZombie->mZombiePhase == ZombiePhase::PHASE_SNORKEL_WALKING_IN_POOL || theZombie->mZombiePhase == ZombiePhase::PHASE_DOLPHIN_WALKING_IN_POOL)
			{
				aPosY += 60.0f;
			}
			if (mMotionType == ProjectileMotion::MOTION_BACKWARDS)
			{
				aPosX -= 80.0f;
			}
			else if (mPosX > theZombie->mX + 40 && mMotionType != ProjectileMotion::MOTION_LOBBED)
			{
				aPosX -= 60.0f;
			}

			aPosY = std::clamp(aPosY, 20.0f, 100.0f);
			theZombie->AddAttachedParticle(aPosX, aPosY, aEffect);
		}
		else
		{
			mApp->AddPvzpParticle(aSplatPosX, aSplatPosY, mRenderOrder + 1, aEffect);
		}
	}

	if (mTriFrostMother)
	{
		mTriFrostMother = false;
		const float aImpactX = mPosX + 20.0f;
		const float aImpactY = mPosY + mPosZ + 20.0f;
		if (mProjectileType == ProjectileType::PROJECTILE_WINTERMELON)
		{
			mBoard->mLevelVfx.SpawnTriFrostShatterBurst(aImpactX, aImpactY);
			mApp->PlaySample(SOUND_FROZEN);
		}
		else if (mProjectileType == ProjectileType::PROJECTILE_MELON)
		{
			mApp->PlaySample(SOUND_MELONIMPACT);
			mBoard->mLevelVfx.SpawnAmbientSparkle(aImpactX, aImpactY, Color(138, 224, 78, 255));
			mBoard->mLevelVfx.SpawnAmbientSparkle(aImpactX + 10.0f, aImpactY - 8.0f, Color(245, 206, 82, 255));
			mApp->AddPvzpParticle(aImpactX, aImpactY, mRenderOrder + 1, ParticleEffect::PARTICLE_MELONSPLASH);
		}
		SpawnTriFrostSplitChildren(aImpactX, aImpactY, theZombie);
	}

	Die();
}

void Projectile::SpawnTriFrostSplitChildren(float theImpactX, float theImpactY, Zombie* thePrimaryZombie)
{
	if (!mBoard)
		return;

	constexpr float kSplitRadiusPx = 200.0f; // 2.5 tiles
	std::vector<std::pair<float, Zombie*>> aCandidates;
	for (Zombie* aZ : mBoard->mZombies)
	{
		if (!aZ || aZ->mDead || aZ->IsDeadOrDying() || aZ->mMindControlled)
			continue;
		const int aRowDiff = (aZ->mZombieType == ZombieType::ZOMBIE_BOSS) ? 0 : (aZ->mRow - mRow);
		if (aRowDiff < -1 || aRowDiff > 1)
			continue;
		if (!aZ->EffectedByDamage(static_cast<unsigned int>(mDamageRangeFlags)))
			continue;
		const Rect aZRect = aZ->GetZombieRect();
		const float aZx = static_cast<float>(aZRect.mX + aZRect.mWidth / 2);
		const float aZy = static_cast<float>(aZRect.mY + aZRect.mHeight / 2);
		const float aDist = Distance2D(theImpactX, theImpactY, aZx, aZy);
		if (aZ == thePrimaryZombie || aDist <= kSplitRadiusPx)
		{
			aCandidates.push_back({ (aZ == thePrimaryZombie) ? -1.0f : aDist, aZ });
		}
	}
	std::sort(aCandidates.begin(), aCandidates.end(), [](const auto& a, const auto& b) { return a.first < b.first; });

	const bool aIsIce = (mProjectileType == ProjectileType::PROJECTILE_WINTERMELON);
	const auto aSourceFusion = aIsIce
		? LevelingSystem::PlantFusionType::FUSION_V2_TRIFROST_PULT
		: LevelingSystem::PlantFusionType::FUSION_V2_SUPER_PULT;
	const bool aLevelingActive = mBoard->IsPlantLevelingActive();
	const int aButterChance = aLevelingActive
		? LevelingSystem::GetKernelButterChancePct(mSourcePlantLevel, aSourceFusion)
		: 25;
	const bool aRollButter = (Sexy::Rand(100) < aButterChance);
	const bool aLv5Cascade = aLevelingActive && mSourcePlantLevel >= 5 && mSplitSourceVolley > 0 && (mSplitSourceVolley % 4 == 0);

	constexpr float kScatterX[3] = { -58.0f, 18.0f, 68.0f };
	constexpr float kScatterY[3] = { -22.0f, 4.0f, 24.0f };
	constexpr float kFlightFrames[3] = { 42.0f, 50.0f, 58.0f };
	constexpr float kGravityZ = 0.24f;

	for (int i = 0; i < 3; ++i)
	{
		ProjectileType aType = aIsIce ? ProjectileType::PROJECTILE_WINTERMELON : ProjectileType::PROJECTILE_MELON;
		uint8_t aSprite = aIsIce
			? static_cast<uint8_t>(LevelingVfx::V2ProjectileSprite::IceMiniMelon)
			: static_cast<uint8_t>(LevelingVfx::V2ProjectileSprite::None);
		int32_t aBaseDmg = aIsIce ? 48 : 32;
		int32_t aSplashDmg = aIsIce ? 20 : 12;
		bool aMiniCascade = false;
		bool aIceButterStun = false;

		if (i == 1)
		{
			aType = ProjectileType::PROJECTILE_CABBAGE;
			aSprite = aIsIce
				? static_cast<uint8_t>(LevelingVfx::V2ProjectileSprite::IceCabbage)
				: static_cast<uint8_t>(LevelingVfx::V2ProjectileSprite::None);
			aBaseDmg = aIsIce ? 64 : 44;
			aSplashDmg = aLv5Cascade ? (aIsIce ? 24 : 16) : 0;
			aMiniCascade = aLv5Cascade;
		}
		else if (i == 2)
		{
			if (aRollButter)
			{
				aType = ProjectileType::PROJECTILE_BUTTER;
				aSprite = aIsIce
					? static_cast<uint8_t>(LevelingVfx::V2ProjectileSprite::IceButter)
					: static_cast<uint8_t>(LevelingVfx::V2ProjectileSprite::None);
				aBaseDmg = aIsIce ? 72 : 48;
				aSplashDmg = 0;
				aIceButterStun = true;
			}
			else
			{
				aType = ProjectileType::PROJECTILE_KERNEL;
				aSprite = static_cast<uint8_t>(LevelingVfx::V2ProjectileSprite::None);
				aBaseDmg = aIsIce ? 40 : 28;
				aSplashDmg = 0;
			}
		}

		float aTargetX = theImpactX + kScatterX[i];
		float aTargetY = mPosY + kScatterY[i];
		int aTargetRow = mRow;
		if (!aCandidates.empty())
		{
			Zombie* aTargetZ = aCandidates[static_cast<size_t>(i) % aCandidates.size()].second;
			const Rect aZRect = aTargetZ->GetZombieRect();
			aTargetX = aTargetZ->ZombieTargetLeadX(kFlightFrames[i] * 0.5f) - 20.0f;
			aTargetY = static_cast<float>(aZRect.mY);
			if (aCandidates.size() == 1)
			{
				aTargetX += kScatterX[i] * 0.35f;
			}
			aTargetRow = (aTargetZ->mZombieType == ZombieType::ZOMBIE_BOSS) ? mRow : aTargetZ->mRow;
		}

		const float aStartX = theImpactX - 20.0f;
		const float aStartY = mPosY;
		const float aStartZ = std::min(mPosZ, -10.0f);
		const float aT = kFlightFrames[i];
		const int aRenderOrder = Board::MakeRenderOrder(RenderLayer::RENDER_LAYER_PROJECTILE, aTargetRow, 1 + i);

		Projectile* aChild = mBoard->AddProjectile(
			static_cast<int>(aStartX),
			static_cast<int>(aStartY),
			aRenderOrder,
			aTargetRow,
			aType);
		if (!aChild)
			continue;

		aChild->mPosX = aStartX;
		aChild->mPosY = aStartY;
		aChild->mPosZ = aStartZ;
		aChild->mX = static_cast<int>(aStartX);
		aChild->mY = static_cast<int>(aStartY + aStartZ);
		aChild->mMotionType = ProjectileMotion::MOTION_LOBBED;
		aChild->mVelX = (aTargetX - aStartX) / aT;
		aChild->mVelY = (aTargetY - aStartY) / aT;
		aChild->mAccZ = kGravityZ;
		aChild->mVelZ = std::clamp((-aStartZ - 0.5f * kGravityZ * aT * aT) / aT, -8.2f, -5.8f);
		const int aTargetCol = mBoard->PixelToGridXKeepOnBoard(static_cast<int>(aTargetX), static_cast<int>(aTargetY));
		aChild->mShadowY = mBoard->GridToPixelY(aTargetCol, aTargetRow) + 67.0f;
		if (mBoard->StageHasRoof() && aTargetX < 480.0f)
		{
			aChild->mShadowY -= 12.0f;
		}

		aChild->mSourcePlantID = mSourcePlantID;
		aChild->mSourcePlantLevel = mSourcePlantLevel;
		aChild->mSourceSeedType = mSourceSeedType;
		aChild->mSourceFusionType = mSourceFusionType;
		aChild->mDamageRangeFlags = mDamageRangeFlags;
		aChild->mV2VisualSprite = aSprite;
		aChild->mTriFrostSplitChild = true;
		aChild->mIsSecondaryVolleyShot = true;
		aChild->mCustomBaseDamage = aBaseDmg;
		aChild->mCustomSplashDamage = aSplashDmg;
		aChild->mMiniFrostSplash = aMiniCascade;
		aChild->mChillDurationCs = (i == 0 && aIsIce) ? LevelingSystem::ZOMBIE_CHILL_BASE_DURATION_CS : 0;
		aChild->mFrostBuildupOnHit = 0; // Mini-melon chills only; never double-stacks Frost!
		aChild->mApplyIceButterStun = aIceButterStun;
		if (aIceButterStun)
		{
			aChild->mButterStunCs = LevelingSystem::BUTTER_GLOOM_STUN_NORMAL_CS;
			aChild->mButterStunHeavyCs = LevelingSystem::BUTTER_GLOOM_STUN_HEAVY_CS;
			aChild->mButterImmuneCs = LevelingSystem::BUTTER_GLOOM_IMMUNE_NORMAL_AFTER_CS;
			aChild->mButterImmuneHeavyCs = LevelingSystem::BUTTER_GLOOM_IMMUNE_HEAVY_AFTER_CS;
		}
	}
}

void Projectile::Update()
{
	mProjectileAge++;
	if (mApp->mGameScene != GameScenes::SCENE_PLAYING && !mBoard->mCutScene->ShouldRunUpsellBoard())
		return;

	int aTime = 20;
	if (mProjectileType == ProjectileType::PROJECTILE_PEA ||
		mProjectileType == ProjectileType::PROJECTILE_SNOWPEA ||
		mProjectileType == ProjectileType::PROJECTILE_CABBAGE ||
		mProjectileType == ProjectileType::PROJECTILE_MELON ||
		mProjectileType == ProjectileType::PROJECTILE_WINTERMELON ||
		mProjectileType == ProjectileType::PROJECTILE_KERNEL ||
		mProjectileType == ProjectileType::PROJECTILE_BUTTER ||
		mProjectileType == ProjectileType::PROJECTILE_COBBIG ||
		mProjectileType == ProjectileType::PROJECTILE_ZOMBIE_PEA ||
		mProjectileType == ProjectileType::PROJECTILE_SPIKE)
	{
		aTime = 0;
	}
	if (mProjectileAge > aTime)
	{
		mRenderOrder = Board::MakeRenderOrder(RenderLayer::RENDER_LAYER_PROJECTILE, mRow, 0);
	}

	if (mClickBackoffCounter > 0)
	{
		mClickBackoffCounter--;
	}
	mRotation += mRotationSpeed;

	UpdateMotion();
	AttachmentUpdateAndMove(mAttachmentID, mPosX, mPosY + mPosZ);
}

void Projectile::Draw(Graphics* g)
{
	if (mV2VisualSprite != 0)
	{
		float aV2Scale = 1.0f;
		const auto aV2Sprite = static_cast<LevelingVfx::V2ProjectileSprite>(mV2VisualSprite);
		if (aV2Sprite == LevelingVfx::V2ProjectileSprite::IceMiniMelon)
			aV2Scale = 0.82f;
		else if (aV2Sprite == LevelingVfx::V2ProjectileSprite::IceCabbage ||
			aV2Sprite == LevelingVfx::V2ProjectileSprite::IceButter)
			aV2Scale = 0.88f;

		const float aCenterX = mPosX - static_cast<float>(mX) + static_cast<float>(mWidth) * 0.5f;
		const float aCenterY = mPosY + mPosZ - static_cast<float>(mY) + static_cast<float>(mHeight) * 0.5f;
		LevelingVfx::DrawV2ProjectileSprite(g, aV2Sprite, aCenterX, aCenterY, mRotation, aV2Scale);
		if (mAttachmentID != AttachmentID::ATTACHMENTID_NULL)
		{
			Graphics theParticleGraphics(*g);
			MakeParentGraphicsFrame(&theParticleGraphics);
			AttachmentDraw(mAttachmentID, &theParticleGraphics, false);
		}
		return;
	}

	const ProjectileDefinition& aProjectileDef = GetProjectileDef();

	Image* aImage = nullptr;
	float aScale = 1.0f;
	switch (mProjectileType)
	{
	case ProjectileType::PROJECTILE_COBBIG:
		aImage = IMAGE_REANIM_COBCANNON_COB;
		aScale = 0.9f;
		break;
	case ProjectileType::PROJECTILE_PEA:
	case ProjectileType::PROJECTILE_ZOMBIE_PEA:
		aImage = IMAGE_PROJECTILEPEA;
		break;
	case ProjectileType::PROJECTILE_SNOWPEA:
		aImage = IMAGE_PROJECTILESNOWPEA;
		break;
	case ProjectileType::PROJECTILE_FIREBALL:
		aImage = nullptr;
		break;
	case ProjectileType::PROJECTILE_SPIKE:
		aImage = IMAGE_PROJECTILECACTUS;
		break;
	case ProjectileType::PROJECTILE_STAR:
		aImage = IMAGE_PROJECTILE_STAR;
		break;
	case ProjectileType::PROJECTILE_PUFF:
		aImage = IMAGE_PUFFSHROOM_PUFF1;
		aScale = PvzpAnimateCurveFloat(0, 30, mProjectileAge, 0.3f, 1.0f, PvzpCurves::CURVE_LINEAR);
		break;
	case ProjectileType::PROJECTILE_BASKETBALL:
		aImage = IMAGE_REANIM_ZOMBIE_CATAPULT_BASKETBALL;
		aScale = 1.1f;
		break;
	case ProjectileType::PROJECTILE_CABBAGE:
		aImage = IMAGE_REANIM_CABBAGEPULT_CABBAGE;
		aScale = mTriFrostSplitChild ? 0.88f : 1.0f;
		break;
	case ProjectileType::PROJECTILE_KERNEL:
		aImage = IMAGE_REANIM_CORNPULT_KERNAL;
		aScale = 0.95f;
		break;
	case ProjectileType::PROJECTILE_BUTTER:
		aImage = IMAGE_REANIM_CORNPULT_BUTTER;
		aScale = 0.8f;
		break;
	case ProjectileType::PROJECTILE_MELON:
		aImage = IMAGE_REANIM_MELONPULT_MELON;
		aScale = mTriFrostSplitChild ? 0.82f : 1.0f;
		break;
	case ProjectileType::PROJECTILE_WINTERMELON:
		aImage = IMAGE_REANIM_WINTERMELON_PROJECTILE;
		aScale = 1.0f;
		break;
	default:
		PVZP_ASSERT(false);
		break;
	}

	bool aMirror = false;
	if (mMotionType == ProjectileMotion::MOTION_BEE_BACKWARDS)
	{
		aMirror = true;
	}

	if (aImage)
	{
		PVZP_ASSERT(aProjectileDef.mImageRow < aImage->mNumRows);
		PVZP_ASSERT(mFrame < aImage->mNumCols);

		int aCelWidth = aImage->GetCelWidth();
		int aCelHeight = aImage->GetCelHeight();
		Rect aSrcRect(aCelWidth * mFrame, aCelHeight * aProjectileDef.mImageRow, aCelWidth, aCelHeight);
		if (FloatApproxEqual(mRotation, 0.0f) && FloatApproxEqual(aScale, 1.0f))
		{
			Rect aDestRect(0, 0, aCelWidth, aCelHeight);
			g->DrawImageMirror(aImage, aDestRect, aSrcRect, aMirror);
		}
		else
		{
			float aOffsetX = mPosX + aCelWidth * 0.5f;
			float aOffsetY = mPosZ + mPosY + aCelHeight * 0.5f;
			SexyTransform2D aTransform;
			PvzpScaleRotateTransformMatrix(aTransform, aOffsetX + mBoard->mX, aOffsetY + mBoard->mY, mRotation, aScale, aScale);
			PvzpBltMatrix(g, aImage, aTransform, g->mClipRect, Color::White, g->mDrawMode, aSrcRect, g->mFilter);
		}
	}

	if (mAttachmentID != AttachmentID::ATTACHMENTID_NULL)
	{
		Graphics theParticleGraphics(*g);
		MakeParentGraphicsFrame(&theParticleGraphics);
		AttachmentDraw(mAttachmentID, &theParticleGraphics, false);
	}
}

void Projectile::DrawShadow(Graphics* g)
{
	int aCelCol = 0;
	float aScale = 1.0f;
	float aStretch = 1.0f;
	float aOffsetX = mPosX - mX;
	float aOffsetY = mPosY - mY;

	int aGridX = mBoard->PixelToGridXKeepOnBoard(mX, mY);
	bool isHighGround = false;
	if (mBoard->mGridSquareType[aGridX][mRow] == GridSquareType::GRIDSQUARE_HIGH_GROUND)
	{
		isHighGround = true;
	}
	if (mOnHighGround && !isHighGround)
	{
		aOffsetY += HIGH_GROUND_HEIGHT;
	}
	else if (!mOnHighGround && isHighGround)
	{
		aOffsetY -= HIGH_GROUND_HEIGHT;
	}

	if (mBoard->StageIsNight())
	{
		aCelCol = 1;
	}

	switch (mProjectileType)
	{
	case ProjectileType::PROJECTILE_PEA:
	case ProjectileType::PROJECTILE_ZOMBIE_PEA:
		aOffsetX += 3.0f;
		break;

	case ProjectileType::PROJECTILE_SNOWPEA:
		aOffsetX += -1.0f;
		aScale = 1.3f;
		break;

	case ProjectileType::PROJECTILE_STAR:
		aOffsetX += 7.0f;
		break;

	case ProjectileType::PROJECTILE_CABBAGE:
	case ProjectileType::PROJECTILE_KERNEL:
	case ProjectileType::PROJECTILE_BUTTER:
	case ProjectileType::PROJECTILE_MELON:
	case ProjectileType::PROJECTILE_WINTERMELON:
		aOffsetX += 3.0f;
		aOffsetY += 10.0f;
		aScale = 1.6f;
		break;

	case ProjectileType::PROJECTILE_PUFF:
		return;

	case ProjectileType::PROJECTILE_COBBIG:
		aScale = 1.0f;
		aStretch = 3.0f;
		aOffsetX += 57.0f;
		break;

	case ProjectileType::PROJECTILE_FIREBALL:
		aScale = 1.4f;
		break;
	default:
		break;
	}

	if (mMotionType == ProjectileMotion::MOTION_LOBBED)
	{
		float aHeight = std::clamp(-mPosZ, 0.0f, 200.0f);
		aScale *= 200.0f / (aHeight + 200.0f);
	}

	PvzpDrawImageCelScaledF(g, IMAGE_PEA_SHADOWS, aOffsetX, (mShadowY - mPosY + aOffsetY), aCelCol, 0, aScale * aStretch, aScale);
}

void Projectile::Die()
{
	mDead = true;

	if (mProjectileType == ProjectileType::PROJECTILE_PUFF || mProjectileType == ProjectileType::PROJECTILE_SNOWPEA)
	{
		AttachmentCrossFade(mAttachmentID, "FadeOut");
		AttachmentDetach(mAttachmentID);
	}
	else
	{
		AttachmentDie(mAttachmentID);
	}
}

Rect Projectile::GetProjectileRect()
{
	if (mProjectileType == ProjectileType::PROJECTILE_PEA ||
		mProjectileType == ProjectileType::PROJECTILE_SNOWPEA ||
		mProjectileType == ProjectileType::PROJECTILE_ZOMBIE_PEA)
	{
		return Rect(mX - 15, mY, mWidth + 15, mHeight);
	}
	else if (mProjectileType == ProjectileType::PROJECTILE_COBBIG)
	{
		return Rect(mX + mWidth / 2 - 115, mY + mHeight / 2 - 115, 230, 230);
	}
	else if (mProjectileType == ProjectileType::PROJECTILE_MELON || mProjectileType == ProjectileType::PROJECTILE_WINTERMELON)
	{
		return Rect(mX + 20, mY, 60, mHeight);
	}
	else if (mProjectileType == ProjectileType::PROJECTILE_FIREBALL)
	{
		return Rect(mX, mY, mWidth - 10, mHeight);
	}
	else if (mProjectileType == ProjectileType::PROJECTILE_SPIKE)
	{
		return Rect(mX - 25, mY, mWidth + 25, mHeight);
	}
	else
	{
		return Rect(mX, mY, mWidth, mHeight);
	}
}

void Projectile::ConvertToFireball(int theGridX)
{
	if (mHitTorchwoodGridX == theGridX)
		return;

	mProjectileType = ProjectileType::PROJECTILE_FIREBALL;
	mHitTorchwoodGridX = theGridX;
	mApp->PlayFoley(FoleyType::FOLEY_FIREPEA);

	float aOffsetX = -25.0f;
	float aOffsetY = -25.0f;
	Reanimation* aFirePeaReanim = mApp->AddReanimation(0.0f, 0.0f, 0, ReanimationType::REANIM_FIRE_PEA);
	if (mMotionType == ProjectileMotion::MOTION_BACKWARDS)
	{
		aFirePeaReanim->OverrideScale(-1.0f, 1.0f);
		aOffsetX += 80.0f;
	}

	aFirePeaReanim->SetPosition(mPosX + aOffsetX, mPosY + aOffsetY);
	aFirePeaReanim->mLoopType = ReanimLoopType::REANIM_LOOP;
	aFirePeaReanim->mAnimRate = RandRangeFloat(50.0f, 80.0f);
	AttachReanim(mAttachmentID, aFirePeaReanim, aOffsetX, aOffsetY);
}

void Projectile::ConvertToPea(int theGridX)
{
	if (mHitTorchwoodGridX == theGridX)
		return;

	AttachmentDie(mAttachmentID);
	mProjectileType = ProjectileType::PROJECTILE_PEA;
	mHitTorchwoodGridX = theGridX;
	mChillDurationCs = 0;
	mFrostBuildupOnHit = 0;
	mFrostFreezeCs = 0;
	mFrostImmuneCs = 0;
	mTorchwoodLevel = 0;
	mV2VisualSprite = 0;
	mTriFrostMother = false;
	mTriFrostSplitChild = false;
	mApplyIceButterStun = false;
	mCustomBaseDamage = 0;
	mCustomSplashDamage = 0;
	mSplitSourceVolley = 0;
	mApp->PlayFoley(FoleyType::FOLEY_THROW);
}

const ProjectileDefinition& Projectile::GetProjectileDef()
{
	const ProjectileDefinition& aProjectileDef = gProjectileDefinition[mProjectileType];
	PVZP_ASSERT(aProjectileDef.mProjectileType == mProjectileType);

	return aProjectileDef;
}
