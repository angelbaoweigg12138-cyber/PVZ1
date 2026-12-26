#!/usr/bin/env python3
# Copyright (C) 2026 Zhou Qiankang <wszqkzqk@qq.com>
#
# SPDX-License-Identifier: LGPL-3.0-or-later
#
# This file is part of PvZ-Portable.
#
# PvZ-Portable is free software: you can redistribute it and/or modify
# it under the terms of the GNU Lesser General Public License as published by
# the Free Software Foundation, either version 3 of the License, or
# (at your option) any later version.
#
# PvZ-Portable is distributed in the hope that it will be useful,
# but WITHOUT ANY WARRANTY; without even the implied warranty of
# MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
# GNU Lesser General Public License for more details.
#
# You should have received a copy of the GNU Lesser General Public License
# along with PvZ-Portable. If not, see <https://www.gnu.org/licenses/>.

"""Automated regression suite for PvZ-Portable v2.0 Step 1 pure baseline."""

import os
import re
import shutil
import subprocess
import unittest

REPO_ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), ".."))


def _read(rel_path: str) -> str:
    with open(os.path.join(REPO_ROOT, rel_path), "r", encoding="utf-8") as f:
        return f.read()


class TestV2Step1Baseline(unittest.TestCase):
    def test_harder_plant_leveling_curve_and_restrained_stats(self):
        hdr = _read("src/Lawn/System/LevelingSystem.h")
        cpp = _read("src/Lawn/System/LevelingSystem.cpp")

        self.assertRegex(hdr, r"PLANT_LEVEL_XP_THRESHOLDS\[MAX_ENTITY_LEVEL\]\s*=\s*\{\s*0,\s*160,\s*480,\s*1100,\s*2400\s*\}")
        self.assertRegex(hdr, r"DAMAGE_PER_XP\s*=\s*15\s*;")
        self.assertRegex(hdr, r"PLANT_UPGRADE_XP_BONUS\s*=\s*20\s*;")
        self.assertRegex(hdr, r"TANK_XP_MAX_PER_SECOND\s*=\s*4\s*;")
        self.assertRegex(hdr, r"ATTACKER_XP_MAX_PER_SECOND\s*=\s*4\s*;")
        self.assertRegex(hdr, r"SUN_PRODUCER_XP_MAX_PER_SECOND\s*=\s*3\s*;")
        self.assertRegex(hdr, r"SUPPORT_XP_MAX_PER_SECOND\s*=\s*3\s*;")
        self.assertRegex(hdr, r"MASTERY_STARTING_XP\[MAX_MASTERY_STARS\s*\+\s*1\]\s*=\s*\{\s*0,\s*0,\s*0,\s*0,\s*0,\s*0\s*\}")

        self.assertRegex(cpp, r"kPlantLevelUpHealPct\s*=\s*\{\s*0,\s*15,\s*20,\s*20,\s*25\s*\}")
        self.assertRegex(cpp, r"kAttackerDmgMult\s*=\s*\{\s*1\.00f,\s*1\.05f,\s*1\.10f,\s*1\.15f,\s*1\.20f\s*\}")
        self.assertRegex(cpp, r"kAttackerIntMult\s*=\s*\{\s*1\.00f,\s*0\.96f,\s*0\.92f,\s*0\.88f,\s*0\.85f\s*\}")
        self.assertRegex(cpp, r"kAttackerHpMult\s*=\s*\{\s*1\.00f,\s*1\.05f,\s*1\.10f,\s*1\.16f,\s*1\.22f\s*\}")
        self.assertRegex(cpp, r"kSunIntMult\s*=\s*\{\s*1\.00f,\s*0\.95f,\s*0\.91f,\s*0\.87f,\s*0\.84f\s*\}")
        self.assertRegex(cpp, r"kSunHpMult\s*=\s*\{\s*1\.00f,\s*1\.08f,\s*1\.16f,\s*1\.24f,\s*1\.32f\s*\}")
        self.assertRegex(cpp, r"kWallHpMult\s*=\s*\{\s*1\.00f,\s*1\.12f,\s*1\.25f,\s*1\.40f,\s*1\.55f\s*\}")
        self.assertRegex(cpp, r"kZombieBodyHpMult\s*=\s*\{\s*1\.00f,\s*1\.10f,\s*1\.22f,\s*1\.35f,\s*1\.46f\s*\}")
        self.assertRegex(cpp, r"kZombieArmorHpMult\s*=\s*\{\s*1\.00f,\s*1\.10f,\s*1\.20f,\s*1\.32f,\s*1\.45f\s*\}")
        self.assertRegex(cpp, r"kZombieChewDpsMult\s*=\s*\{\s*1\.00f,\s*1\.06f,\s*1\.12f,\s*1\.18f,\s*1\.24f\s*\}")
        self.assertRegex(cpp, r"kZombieSpeedMult\s*=\s*\{\s*1\.00f,\s*1\.02f,\s*1\.04f,\s*1\.06f,\s*1\.08f\s*\}")
        self.assertRegex(cpp, r"return\s+5\s*\*\s*aEffectiveValue\s*;")

    def test_v1_systems_neutralized_in_leveling_system(self):
        cpp = _read("src/Lawn/System/LevelingSystem.cpp")
        for pattern in [
            r"bool IsZombieDevourAllowedInGameMode\(GameMode theMode\)\s*\{\s*\(void\)theMode;\s*return false;\s*\}",
            r"float GetMasteryBonusMult\(int theMasteryStars\)\s*\{\s*\(void\)theMasteryStars;\s*return 1\.0f;\s*\}",
            r"float GetInstantRechargeMult\(int theMasteryStars\)\s*\{\s*\(void\)theMasteryStars;\s*return 1\.0f;\s*\}",
            r"bool CanPlantBecomeHero\(SeedType theSeedType\)\s*\{\s*\(void\)theSeedType;\s*return false;\s*\}",
            r"bool CanZombieBeBossHero\(ZombieType theType\)\s*\{\s*\(void\)theType;\s*return false;\s*\}",
            r"bool CanSeedParticipateInAnyFusion\(SeedType theSeedType\)\s*\{\s*return CanSeedParticipateInV2Fusion\(theSeedType\);\s*\}",
            r"bool CanSeedActAsEvolutionCatalyst\(SeedType theSeedType\)\s*\{\s*\(void\)theSeedType;\s*return false;\s*\}",
            r"int GetFusionRecipeCount\(\)\s*\{\s*return 0;\s*\}",
            r"int GetEvolutionRecipeCount\(\)\s*\{\s*return 0;\s*\}",
            r"int GetFusionVariantCount\(\)\s*\{\s*return 0;\s*\}",
            r"int GetApexVariantCount\(\)\s*\{\s*return 0;\s*\}",
            r"int GetCodexGuideLineCount\(\)\s*\{\s*return 0;\s*\}",
            r"float GetFusionDamageMult\(PlantFusionType theFusion\)\s*\{\s*\(void\)theFusion;\s*return 1\.0f;\s*\}",
            r"int GetFlagWaveEliteCount\([^)]*\)\s*\{[^}]*return 0;\s*\}",
            r"bool IsZombieImmuneToLeveling\(ZombieType theZombieType\)\s*\{\s*return theZombieType == ZOMBIE_BOSS;\s*\}",
        ]:
            self.assertRegex(cpp, pattern)

    def test_vanilla_zombies_and_clean_modes(self):
        git_bin = shutil.which("git")
        self.assertIsNotNone(git_bin, "git executable not found on PATH")
        diff_clean = subprocess.check_output(
            [git_bin, "diff", "main", "--",
             "src/Lawn/ZenGarden.h", "src/Lawn/ZenGarden.cpp"],
            cwd=REPO_ROOT,
            text=True,
        )
        self.assertEqual(diff_clean, "", f"Expected 100% vanilla ZenGarden files vs main, got diff:\n{diff_clean[:600]}")

        challenge_cpp = _read("src/Lawn/Challenge.cpp")
        self.assertIn("aZombie->DieNoLoot();", challenge_cpp)
        for forbidden in ["mMutant", "mBossRaid", "mRoguelike", "mGardenDefense"]:
            self.assertNotIn(forbidden, challenge_cpp)

        zombie_cpp = _read("src/Lawn/Zombie.cpp")
        for forbidden in ["mMutant", "mIsBossHero", "mBossRaid", "mOverlord", "DrawMutant", "DrawBossRaid", "PlayM7AudioCue", "PlayM8AudioCue"]:
            self.assertNotIn(forbidden, zombie_cpp)
        self.assertIn("mZombieLevel", zombie_cpp)
        self.assertIn("GrantTankDamageXp", zombie_cpp)

    def test_zero_stripped_leftovers_across_gameplay_and_ui(self):
        forbidden = [
            "mFusionPartnerSeed",
            "mPendingMasteryXp",
            "mRoguelikeDraftOpen",
            "mSynergyCounts",
            "mTacticalEnergy",
            "mShowCodexOverlay",
            "mM8BossRaid",
            "mM8ZenDefense",
            "mZenResonanceCheckbox",
            "mHeroSelectMode",
            "mSpecBranch",
            "mDifficultyTier",
            "PlayM7AudioCue",
            "PlayM8AudioCue",
            "GetEffectiveMasteryStars",
        ]
        files = [
            "src/Lawn/Board.h",
            "src/Lawn/Board.cpp",
            "src/Lawn/Plant.h",
            "src/Lawn/Plant.cpp",
            "src/Lawn/Projectile.h",
            "src/Lawn/Projectile.cpp",
            "src/Lawn/SeedPacket.cpp",
            "src/Lawn/Zombie.h",
            "src/Lawn/Zombie.cpp",
            "src/Lawn/Widget/AlmanacDialog.h",
            "src/Lawn/Widget/AlmanacDialog.cpp",
            "src/Lawn/Widget/NewOptionsDialog.h",
            "src/Lawn/Widget/NewOptionsDialog.cpp",
            "src/LawnApp.h",
            "src/LawnApp.cpp",
        ]
        for rel in files:
            text = _read(rel)
            for token in forbidden:
                self.assertNotIn(token, text, f"Leftover '{token}' found in {rel}")

    def test_qol_features_preserved(self):
        self.assertIn("kPacketKeyLabels", _read("src/Lawn/SeedPacket.cpp"))
        self.assertIn("mAutoCollectSun", _read("src/Lawn/Coin.cpp"))
        self.assertIn("kSpeedToggleRect", _read("src/Lawn/Board.cpp"))
        self.assertIn("CycleGameSpeed", _read("src/Lawn/Board.cpp"))
        self.assertIn("mRepickLastButton", _read("src/Lawn/Widget/SeedChooserScreen.cpp"))
        self.assertIn("ApplyExternalAdventureClear", _read("src/Lawn/Widget/GameSelector.cpp"))
        self.assertIn("IsSurvivalEndless", _read("src/Lawn/Widget/ChallengeScreen.cpp"))
        self.assertIn("Clear All Non-Endless", _read("src/Lawn/Widget/ChallengeScreen.cpp"))

    def test_plant_sun_yield_matches_perk_summary(self):
        plant_cpp = _read("src/Lawn/Plant.cpp")
        leveling_cpp = _read("src/Lawn/System/LevelingSystem.cpp")
        self.assertIn("LevelingSystem::GetSunProducerBonusCycle(mPlantLevel)", plant_cpp)
        self.assertIn("if (theLevel >= 5) return 4;", leveling_cpp)
        self.assertIn("if (theLevel >= 3) return 5;", leveling_cpp)
        self.assertIn("if (theSeedType == SEED_TWINSUNFLOWER) return 25;", leveling_cpp)
        self.assertIn("if (theSeedType == SEED_SUNFLOWER || theSeedType == SEED_SUNSHROOM) return 15;", leveling_cpp)
        self.assertIn("LevelingSystem::SUN_PRODUCER_DROP_XP", plant_cpp)
        self.assertIn("LevelingSystem::TWIN_SUNFLOWER_DROP_XP", plant_cpp)
        self.assertIn("产速+{}% · 生命+{}%", leveling_cpp)
        self.assertIn("Sun +{}% · HP +{}%", leveling_cpp)

    def test_board_grant_level_xp_single_arg_and_upgrade_guard(self):
        board_cpp = _read("src/Lawn/Board.cpp")
        self.assertIn("aPlant->GrantLevelXp(aXpBurst);", board_cpp)
        self.assertNotIn("aPlant->GrantLevelXp(aXpBurst, false, false);", board_cpp)
        self.assertEqual(board_cpp.count("if (aIsUpgradePlant && aPlant && IsPlantLevelingActive())"), 2)

    def test_savegame_writes_active_tags_and_recomputes_level_from_xp(self):
        sg = _read("src/Lawn/System/SaveGame.cpp")
        self.assertIn("aPlant->mPlantLevel = LevelingSystem::GetPlantLevelForXp(aPlant->mPlantXp);", sg)
        self.assertIn("mPlayerInfo->mLevelSystemEnabled", _read("src/Lawn/Board.cpp"))
        self.assertIn("return 0;", re.search(
            r"int PlayerInfo::GetPlantMasteryStars\(SeedType theSeedType\) const\s*\{(.*?)\n\}",
            _read("src/Lawn/System/PlayerInfo.cpp"),
            flags=re.DOTALL,
        ).group(1))

    def test_spdx_headers_on_modified_sources(self):
        for rel in [
            "src/Lawn/System/LevelingSystem.h",
            "src/Lawn/System/LevelingSystem.cpp",
            "src/Lawn/System/SaveGame.cpp",
            "src/Lawn/System/PlayerInfo.cpp",
            "src/Lawn/System/FusionRig.cpp",
            "src/Lawn/Board.h",
            "src/Lawn/Board.cpp",
            "src/Lawn/Plant.h",
            "src/Lawn/Plant.cpp",
            "src/Lawn/Projectile.h",
            "src/Lawn/Projectile.cpp",
            "src/Lawn/SeedPacket.cpp",
            "src/Lawn/Zombie.h",
            "src/Lawn/Zombie.cpp",
            "src/Lawn/Widget/NewOptionsDialog.h",
            "src/Lawn/Widget/NewOptionsDialog.cpp",
            "src/LawnApp.h",
            "src/LawnApp.cpp",
        ]:
            self.assertIn("SPDX-License-Identifier: LGPL-3.0-or-later", _read(rel), f"Missing SPDX in {rel}")


if __name__ == "__main__":
    unittest.main()
