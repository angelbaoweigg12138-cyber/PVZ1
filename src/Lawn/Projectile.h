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

#ifndef PVZP_LAWN_PROJECTILE_H
#define PVZP_LAWN_PROJECTILE_H

#include <cstdint>
#include "../ConstEnums.h"
#include "misc/Rect.h"
#include "GameObject.h"

class Plant;
class Zombie;
namespace Sexy
{
class Graphics;
};
using namespace Sexy;

class ProjectileDefinition
{
public:
	ProjectileType          mProjectileType;
	int32_t                 mImageRow;
	int32_t                 mDamage;
};
extern const ProjectileDefinition gProjectileDefinition[NUM_PROJECTILES];

class Projectile : public GameObject
{
public:
	int32_t                 mFrame;
	int32_t                 mNumFrames;
	int32_t                 mAnimCounter;
	float                   mPosX;
	float                   mPosY;
	float                   mPosZ;
	float                   mVelX;
	float                   mVelY;
	float                   mVelZ;
	float                   mAccZ;
	float                   mShadowY;
	bool                    mDead;
	int32_t                 mAnimTicksPerFrame;
	ProjectileMotion        mMotionType;
	ProjectileType          mProjectileType;
	int32_t                 mProjectileAge;
	int32_t                 mClickBackoffCounter;
	float                   mRotation;
	float                   mRotationSpeed;
	bool                    mOnHighGround;
	int32_t                 mDamageRangeFlags;
	int32_t                 mHitTorchwoodGridX;
	AttachmentID            mAttachmentID;
	float                   mCobTargetX;
	int32_t                 mCobTargetRow;
	ZombieID                mTargetZombieID;
	int32_t                 mLastPortalX;
	PlantID                 mSourcePlantID = PlantID::PLANTID_NULL;
	int                     mSourcePlantLevel = 1;
	SeedType                mSourceSeedType = SeedType::SEED_NONE;
	uint8_t                 mSourceFusionType = 0;
	int32_t                 mTorchwoodLevel = 0;
	float                   mDamageTraitMult = 1.0f;
	int32_t                 mFrostBuildupOnHit = 0;
	int32_t                 mFrostFreezeCs = 0;
	int32_t                 mFrostImmuneCs = 0;
	int32_t                 mChillDurationCs = 0;
	int32_t                 mButterStunCs = 0;
	int32_t                 mButterStunHeavyCs = 0;
	int32_t                 mButterImmuneCs = 0;
	int32_t                 mButterImmuneHeavyCs = 0;
	bool                    mButterGloomProjectile = false;
	bool                    mIsSecondaryVolleyShot = false;
	bool                    mMiniFrostSplash = false;
	uint8_t                 mV2VisualSprite = 0;
	bool                    mTriFrostMother = false;
	bool                    mTriFrostSplitChild = false;
	bool                    mApplyIceButterStun = false;
	int32_t                 mCustomBaseDamage = 0;
	int32_t                 mCustomSplashDamage = 0;
	int32_t                 mSplitSourceVolley = 0;

public:
	Projectile();
	~Projectile();

	void                    ProjectileInitialize(int theX, int theY, int theRenderOrder, int theRow, ProjectileType theProjectileType);
	void                    Update();
	void                    Draw(Graphics* g);
	void                    DrawShadow(Graphics* g);
	void                    Die();
	void                    DoImpact(Zombie* theZombie);
	void                    UpdateMotion();
	void                    CheckForCollision();
	Zombie*                 FindCollisionTarget();
	void                    UpdateLobMotion();
	void                    CheckForHighGround();
	bool                    CantHitHighGround();
	void                    DoSplashDamage(Zombie* theZombie);
	const ProjectileDefinition&   GetProjectileDef();
	unsigned int            GetDamageFlags(Zombie* theZombie/* = nullptr*/);
	Rect                    GetProjectileRect();
	void                    UpdateNormalMotion();
	Plant*                  FindCollisionTargetPlant();
	void                    ConvertToFireball(int theGridX);
	void                    ConvertToPea(int theGridX);
	bool                    IsSplashDamage(Zombie* theZombie/* = nullptr*/);
	void                    PlayImpactSound(Zombie* theZombie);
	bool                    IsZombieHitBySplash(Zombie* theZombie);
	bool                    PeaAboutToHitTorchwood();
	void                    SpawnTriFrostSplitChildren(float theImpactX, float theImpactY, Zombie* thePrimaryZombie);

};

#endif
