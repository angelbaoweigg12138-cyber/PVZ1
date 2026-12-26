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

"""Full v2.0 regression & parity suite (assets, fusions, CC, Almanac, Ladder, balance sim)."""

import hashlib
import os
import re
import subprocess
import sys
import unittest

REPO_ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), ".."))
ASSETS_FUSIONS_DIR = os.path.join(REPO_ROOT, "assets", "fusions")
BUILD_FUSIONS_DIR = os.path.join(REPO_ROOT, "build", "assets", "fusions")
BALANCE_SIM_PATH = os.path.join(REPO_ROOT, "tests", "sim", "v2_balance_sim.py")

V2_ASSET_STEMS = (
    "ice_fume",
    "ice_gloom",
    "butter_gloom",
    "cab_kernel",
    "trifrost_pult",
    "sun_pumpkin",
    "super_pult",
)
V2_SPRITE_FILES = tuple(f"v2_sprite_{stem}.png" for stem in V2_ASSET_STEMS)
V2_CARD_FILES = tuple(f"v2_card_{stem}.png" for stem in V2_ASSET_STEMS)
ALL_V2_PNG_FILES = V2_SPRITE_FILES + V2_CARD_FILES
SUN_PUMPKIN_PART_FILES = ("back.png", "front_1.png", "front_2.png", "front_3.png")
SUPER_PULT_PART_FILES = (
    "husk_base.png",
    "cup_back.png",
    "proj_melon.png",
    "cup_front.png",
    "arm.png",
    "body.png",
    "blink1.png",
    "blink2.png",
    "eyebrows.png",
)
SUPER_PULT_MOTHER_PROJ = "proj_super_mother.png"


def _read(rel_path: str) -> str:
    with open(os.path.join(REPO_ROOT, rel_path), "r", encoding="utf-8") as f:
        return f.read()


def _strip_cpp_comments(text: str) -> str:
    text = re.sub(r"/\*.*?\*/", "", text, flags=re.DOTALL)
    text = re.sub(r"//[^\n]*", "", text)
    return text


def _extract_cpp_function_body(text: str, signature_pattern: str) -> str:
    stripped = _strip_cpp_comments(text)
    match = re.search(signature_pattern, stripped, flags=re.DOTALL)
    if not match:
        raise AssertionError(f"Could not find function matching {signature_pattern!r}")
    brace_start = stripped.find("{", match.end() - 1)
    if brace_start == -1:
        raise AssertionError(f"Missing opening brace for {signature_pattern!r}")
    depth = 0
    in_string = False
    in_char = False
    escape = False
    for idx in range(brace_start, len(stripped)):
        ch = stripped[idx]
        if escape:
            escape = False
            continue
        if in_string:
            if ch == "\\":
                escape = True
            elif ch == '"':
                in_string = False
            continue
        if in_char:
            if ch == "\\":
                escape = True
            elif ch == "'":
                in_char = False
            continue
        if ch == '"':
            in_string = True
        elif ch == "'":
            in_char = True
        elif ch == "{":
            depth += 1
        elif ch == "}":
            depth -= 1
            if depth == 0:
                return stripped[brace_start : idx + 1]
    raise AssertionError(f"Unclosed function body for {signature_pattern!r}")


def _sha256_file(path: str) -> str:
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(65536), b""):
            h.update(chunk)
    return h.hexdigest()


class TestV2AssetsIntegrity(unittest.TestCase):
    def test_v2_fourteen_unique_pngs_and_build_mirror_parity(self):
        self.assertTrue(os.path.isdir(ASSETS_FUSIONS_DIR), "Missing assets/fusions/")
        self.assertTrue(os.path.isdir(BUILD_FUSIONS_DIR), "Missing build/assets/fusions/")

        digests: dict[str, list[str]] = {}
        for filename in ALL_V2_PNG_FILES:
            src_path = os.path.join(ASSETS_FUSIONS_DIR, filename)
            dst_path = os.path.join(BUILD_FUSIONS_DIR, filename)
            with self.subTest(file=filename):
                self.assertTrue(os.path.isfile(src_path), f"Missing source asset: {src_path}")
                self.assertTrue(os.path.isfile(dst_path), f"Missing mirrored build asset: {dst_path}")
                with open(src_path, "rb") as f:
                    src_bytes = f.read()
                with open(dst_path, "rb") as f:
                    dst_bytes = f.read()
                self.assertGreater(len(src_bytes), 0, f"Empty PNG: {src_path}")
                self.assertTrue(src_bytes.startswith(b"\x89PNG\r\n\x1a\n"), f"Invalid PNG magic: {src_path}")
                self.assertEqual(src_bytes, dst_bytes, f"Byte mismatch between assets/ and build/assets/: {filename}")
                digest = hashlib.sha256(src_bytes).hexdigest()
                digests.setdefault(digest, []).append(filename)

        duplicates = {d: files for d, files in digests.items() if len(files) > 1}
        self.assertEqual(duplicates, {}, f"Duplicate SHA-256 hashes among v2 PNGs: {duplicates}")
        self.assertEqual(len(digests), 14)

    def test_super_pult_parts_and_mother_proj_mirror_parity(self):
        src_dir = os.path.join(ASSETS_FUSIONS_DIR, "parts", "super_pult")
        dst_dir = os.path.join(BUILD_FUSIONS_DIR, "parts", "super_pult")
        self.assertTrue(os.path.isdir(src_dir), f"Missing {src_dir}")
        self.assertTrue(os.path.isdir(dst_dir), f"Missing {dst_dir}")

        digests: dict[str, list[str]] = {}
        for filename in SUPER_PULT_PART_FILES:
            src_path = os.path.join(src_dir, filename)
            dst_path = os.path.join(dst_dir, filename)
            with self.subTest(part=filename):
                self.assertTrue(os.path.isfile(src_path), f"Missing source part: {src_path}")
                self.assertTrue(os.path.isfile(dst_path), f"Missing build mirror part: {dst_path}")
                with open(src_path, "rb") as f:
                    src_bytes = f.read()
                with open(dst_path, "rb") as f:
                    dst_bytes = f.read()
                self.assertGreater(len(src_bytes), 0, f"Empty PNG: {src_path}")
                self.assertTrue(src_bytes.startswith(b"\x89PNG\r\n\x1a\n"), f"Invalid PNG magic: {src_path}")
                self.assertEqual(src_bytes, dst_bytes, f"Byte mismatch on super_pult part: {filename}")
                digest = hashlib.sha256(src_bytes).hexdigest()
                digests.setdefault(digest, []).append(filename)

        duplicates = {d: files for d, files in digests.items() if len(files) > 1}
        self.assertEqual(duplicates, {}, f"Duplicate SHA-256 hashes among super_pult parts: {duplicates}")
        self.assertEqual(len(digests), 9)

        src_proj = os.path.join(ASSETS_FUSIONS_DIR, "parts", SUPER_PULT_MOTHER_PROJ)
        dst_proj = os.path.join(BUILD_FUSIONS_DIR, "parts", SUPER_PULT_MOTHER_PROJ)
        self.assertTrue(os.path.isfile(src_proj), f"Missing {src_proj}")
        self.assertTrue(os.path.isfile(dst_proj), f"Missing {dst_proj}")
        with open(src_proj, "rb") as f:
            src_bytes = f.read()
        with open(dst_proj, "rb") as f:
            dst_bytes = f.read()
        self.assertTrue(src_bytes.startswith(b"\x89PNG\r\n\x1a\n"))
        self.assertEqual(src_bytes, dst_bytes)

    def test_sun_pumpkin_shell_parts_and_mirror_parity(self):
        src_dir = os.path.join(ASSETS_FUSIONS_DIR, "parts", "sun_pumpkin")
        dst_dir = os.path.join(BUILD_FUSIONS_DIR, "parts", "sun_pumpkin")
        self.assertTrue(os.path.isdir(src_dir), f"Missing {src_dir}")
        self.assertTrue(os.path.isdir(dst_dir), f"Missing {dst_dir}")

        digests: dict[str, list[str]] = {}
        for filename in SUN_PUMPKIN_PART_FILES:
            src_path = os.path.join(src_dir, filename)
            dst_path = os.path.join(dst_dir, filename)
            with self.subTest(part=filename):
                self.assertTrue(os.path.isfile(src_path), f"Missing source part: {src_path}")
                self.assertTrue(os.path.isfile(dst_path), f"Missing build mirror part: {dst_path}")
                with open(src_path, "rb") as f:
                    src_bytes = f.read()
                with open(dst_path, "rb") as f:
                    dst_bytes = f.read()
                self.assertGreater(len(src_bytes), 0, f"Empty PNG: {src_path}")
                self.assertTrue(src_bytes.startswith(b"\x89PNG\r\n\x1a\n"), f"Invalid PNG magic: {src_path}")
                self.assertEqual(src_bytes, dst_bytes, f"Byte mismatch on sun_pumpkin part: {filename}")
                digest = hashlib.sha256(src_bytes).hexdigest()
                digests.setdefault(digest, []).append(filename)

        duplicates = {d: files for d, files in digests.items() if len(files) > 1}
        self.assertEqual(duplicates, {}, f"Duplicate SHA-256 hashes among sun_pumpkin parts: {duplicates}")
        self.assertEqual(len(digests), 4)

    def test_v2_png_filenames_synced_in_leveling_and_vfx(self):
        lv_cpp = _read("src/Lawn/System/LevelingSystem.cpp")
        vfx_cpp = _read("src/Lawn/System/LevelingVfx.cpp")
        for filename in ALL_V2_PNG_FILES:
            self.assertIn(f'"{filename}"', lv_cpp, f"{filename} missing from kV2Fusions in LevelingSystem.cpp")
            self.assertIn(f'"{filename}"', vfx_cpp, f"{filename} missing from LevelingVfx.cpp")


class TestV2FusionAndRegressionGuards(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.leveling_h = _read("src/Lawn/System/LevelingSystem.h")
        cls.leveling_cpp = _read("src/Lawn/System/LevelingSystem.cpp")
        cls.zombie_cpp = _read("src/Lawn/Zombie.cpp")
        cls.plant_cpp = _read("src/Lawn/Plant.cpp")
        cls.proj_cpp = _read("src/Lawn/Projectile.cpp")
        cls.almanac_h = _read("src/Lawn/Widget/AlmanacDialog.h")
        cls.almanac_cpp = _read("src/Lawn/Widget/AlmanacDialog.cpp")
        cls.board_h = _read("src/Lawn/Board.h")
        cls.board_cpp = _read("src/Lawn/Board.cpp")
        cls.constenums_h = _read("src/ConstEnums.h")

    def test_seven_canonical_v2_fusion_recipes_strict_1_to_1(self):
        table_match = re.search(
            r"kV2Fusions\s*=\s*\{\s*\{(.*?)\}\s*\};",
            self.leveling_cpp,
            flags=re.DOTALL,
        )
        self.assertIsNotNone(table_match, "Missing kV2Fusions table in LevelingSystem.cpp")
        table_body = _strip_cpp_comments(table_match.group(1))

        entry_pattern = re.compile(
            r"\{\s*(PlantFusionType::FUSION_V2_\w+),\s*"
            r"(SEED_\w+),\s*(PlantFusionType::\w+),\s*(SEED_\w+),\s*(SEED_\w+),\s*"
            r"(\d+),\s*(\d+),\s*(\d+),\s*(\d+),\s*"
            r"(\d+),\s*(\d+),\s*"
            r"(\d+),",
            flags=re.DOTALL,
        )
        entries = entry_pattern.findall(table_body)
        self.assertEqual(len(entries), 7, f"Expected exactly 7 canonical v2 fusion entries, got {len(entries)}")

        expected = [
            ("PlantFusionType::FUSION_V2_ICE_FUME", "SEED_FUMESHROOM", "PlantFusionType::None", "SEED_ICESHROOM", 150, 0, 300),
            ("PlantFusionType::FUSION_V2_ICE_GLOOM", "SEED_GLOOMSHROOM", "PlantFusionType::None", "SEED_ICESHROOM", 300, 0, 300),
            ("PlantFusionType::FUSION_V2_BUTTER_GLOOM", "SEED_GLOOMSHROOM", "PlantFusionType::None", "SEED_KERNELPULT", 325, 0, 300),
            ("PlantFusionType::FUSION_V2_CAB_KERNEL", "SEED_CABBAGEPULT", "PlantFusionType::None", "SEED_KERNELPULT", 200, 0, 300),
            ("PlantFusionType::FUSION_V2_TRIFROST_PULT", "SEED_CABBAGEPULT", "PlantFusionType::FUSION_V2_SUPER_PULT", "SEED_WINTERMELON", 700, 0, 360),
            ("PlantFusionType::FUSION_V2_SUN_PUMPKIN", "SEED_PUMPKINSHELL", "PlantFusionType::None", "SEED_SUNFLOWER", 175, 0, 4000),
            ("PlantFusionType::FUSION_V2_SUPER_PULT", "SEED_CABBAGEPULT", "PlantFusionType::FUSION_V2_CAB_KERNEL", "SEED_MELONPULT", 500, 0, 340),
        ]
        parsed_summary = [
            (e[0], e[1], e[2], e[3], int(e[7]), int(e[6]), int(e[9]))
            for e in entries
        ]
        self.assertEqual(parsed_summary, expected)

        # Regression guards for tuned base damages (30, 30, 30, 120, 80) & Ice Fume Lv.5 range 5 -> 5.5.
        self.assertEqual(int(entries[0][11]), 30, "Ice Fume-shroom base damage must be 30")
        self.assertEqual(int(entries[1][11]), 30, "Ice Gloom-shroom base damage must be 30")
        self.assertEqual(int(entries[2][11]), 30, "Butter Gloom-shroom base damage must be 30")
        self.assertEqual(int(entries[4][11]), 120, "Tri-Frost Pult mother damage must be 120")
        self.assertEqual(int(entries[6][11]), 80, "Super Pult mother damage must be 80")
        self.assertIn("Range 5→5.5 tiles", table_body)

        # Strict 1-Recipe-1-Identity: unique outputs, unique canonical recipe tuples, and zero Cob Cannon involvement.
        self.assertEqual(len({e[0] for e in entries}), 7)
        self.assertEqual(len({(e[1], e[2], e[3]) for e in entries}), 7)
        for e in entries:
            self.assertNotIn("SEED_COBCANNON", e[:5])

        # Verify unique sprite/card filename assignments inside kV2Fusions.
        sprites = re.findall(r'"(v2_sprite_[^"]+\.png)"', table_body)
        cards = re.findall(r'"(v2_card_[^"]+\.png)"', table_body)
        self.assertEqual(len(sprites), 7)
        self.assertEqual(len(cards), 7)
        self.assertEqual(len(set(sprites)), 7)
        self.assertEqual(len(set(cards)), 7)

        # Verify FindV2FusionMatch explicitly rejects Cob Cannon & requires exact host+catalyst.
        match_body = _extract_cpp_function_body(
            self.leveling_cpp,
            r"PlantFusionType\s+FindV2FusionMatch\s*\(",
        )
        self.assertIn("SEED_COBCANNON", match_body)
        self.assertIn("return PlantFusionType::None;", match_body)
        self.assertIn("theCatalystSeed != aMeta.mCatalystSeed", match_body)
        self.assertIn("theHostFusion != aMeta.mHostFusion", match_body)
        self.assertIn("theHostSeed != aMeta.mHostSeed", match_body)

        # Verify CanSeedParticipateInV2Fusion allows strictly the 9 exact ingredients.
        part_body = _extract_cpp_function_body(
            self.leveling_cpp,
            r"bool\s+CanSeedParticipateInV2Fusion\s*\(",
        )
        allowed_seeds = set(re.findall(r"case\s+(SEED_\w+)\s*:", part_body))
        self.assertEqual(
            allowed_seeds,
            {
                "SEED_FUMESHROOM",
                "SEED_GLOOMSHROOM",
                "SEED_ICESHROOM",
                "SEED_KERNELPULT",
                "SEED_CABBAGEPULT",
                "SEED_MELONPULT",
                "SEED_WINTERMELON",
                "SEED_PUMPKINSHELL",
                "SEED_SUNFLOWER",
            },
        )
        self.assertNotIn("SEED_COBCANNON", allowed_seeds)

    def test_cobcannon_locked_lv1_and_uncapped_1800_instants(self):
        role_body = _extract_cpp_function_body(
            self.leveling_cpp,
            r"PlantGrowthRole\s+GetPlantGrowthRole\s*\(\s*SeedType\s+theSeedType\s*\)",
        )
        locked_section = role_body.split("case PlantGrowthRole::SUPPORT_UTILITY:", 1)[-1]
        self.assertIn("case SEED_COBCANNON:", locked_section)
        self.assertIn("return PlantGrowthRole::INSTANT_LOCKED;", locked_section)

        can_gain_body = _extract_cpp_function_body(
            self.leveling_cpp,
            r"bool\s+CanPlantGainLevelXp\s*\(",
        )
        self.assertIn("GetPlantGrowthRole(theSeedType) != PlantGrowthRole::INSTANT_LOCKED", can_gain_body)

        grant_body = _extract_cpp_function_body(
            self.plant_cpp,
            r"void\s+Plant::GrantLevelXp\s*\(",
        )
        self.assertIn("LevelingSystem::CanPlantGainLevelXp(aEffSeed)", grant_body)

        base_dmg_body = _extract_cpp_function_body(
            self.leveling_cpp,
            r"int\s+GetPlantBaseAttackDamage\s*\(",
        )
        block_1800 = re.search(r"((?:case\s+SEED_\w+\s*:\s*)+)return\s+1800\s*;", base_dmg_body)
        self.assertIsNotNone(block_1800, "Missing 1800 damage block in GetPlantBaseAttackDamage")
        seeds_1800 = set(re.findall(r"SEED_\w+", block_1800.group(1)))
        for instant_seed in (
            "SEED_COBCANNON",
            "SEED_CHERRYBOMB",
            "SEED_JALAPENO",
            "SEED_DOOMSHROOM",
            "SEED_SQUASH",
            "SEED_POTATOMINE",
            "SEED_TANGLEKELP",
        ):
            self.assertIn(instant_seed, seeds_1800)

        almanac_text_body = _extract_cpp_function_body(
            self.leveling_cpp,
            r"std::string\s+GetPlantAlmanacGrowthText\s*\(",
        )
        self.assertIn("SEED_COBCANNON", almanac_text_body)
        self.assertIn("1800", almanac_text_body)
        self.assertIn("100%原版", almanac_text_body)
        self.assertIn("100% vanilla locked", almanac_text_body)

    def test_zero_pct_max_hp_damage_caps_and_cc_immune_expiry_order(self):
        forbidden_literals = ("单次掉血上限", "单击上限15%", "单次受伤上限15%", "aBossHitCap", "aSpikeCap")
        cap_regex = re.compile(r"(?:0\.15|0\.22|0\.34)f\s*\*")
        for rel, text in (
            ("src/Lawn/Zombie.cpp", self.zombie_cpp),
            ("src/Lawn/System/LevelingSystem.cpp", self.leveling_cpp),
            ("src/Lawn/Plant.cpp", self.plant_cpp),
            ("src/Lawn/Projectile.cpp", self.proj_cpp),
            ("src/Lawn/Widget/AlmanacDialog.cpp", self.almanac_cpp),
        ):
            stripped = _strip_cpp_comments(text)
            for token in forbidden_literals:
                with self.subTest(file=rel, token=token):
                    self.assertNotIn(token, text, f"Forbidden cap token {token!r} in {rel}")
            with self.subTest(file=rel, pattern=cap_regex.pattern):
                self.assertIsNone(cap_regex.search(stripped), f"Forbidden % cap multiplier in {rel}")

        take_dmg_body = _extract_cpp_function_body(
            self.zombie_cpp,
            r"void\s+Zombie::TakeDamage\s*\(",
        )
        self.assertIn("aIsInstantOrAsh = (theDamage >= 1000)", take_dmg_body)
        self.assertNotIn("mBodyMaxHealth *", take_dmg_body)
        self.assertNotIn("mHelmMaxHealth *", take_dmg_body)

        # Critical anti-stunlock rule: immunity timers tick ONLY in else-if after active freeze/stun ends.
        zombie_stripped = _strip_cpp_comments(self.zombie_cpp)
        self.assertRegex(
            zombie_stripped,
            re.compile(
                r"if\s*\(\s*mIceTrapCounter\s*>\s*0\s*\)\s*\{\s*mIceTrapCounter--;\s*if\s*\(\s*mIceTrapCounter\s*==\s*0\s*\)\s*\{[^}]*\}\s*\}\s*else\s+if\s*\(\s*mFrostFreezeImmuneTimer\s*>\s*0\s*\)\s*\{\s*mFrostFreezeImmuneTimer--;\s*\}",
                re.DOTALL,
            ),
            msg="mFrostFreezeImmuneTimer must decrement only after mIceTrapCounter reaches 0",
        )
        self.assertRegex(
            zombie_stripped,
            re.compile(
                r"if\s*\(\s*mButteredCounter\s*>\s*0\s*\)\s*\{\s*mButteredCounter--;\s*if\s*\(\s*mButteredCounter\s*==\s*0\s*\)\s*\{[^}]*\}\s*\}\s*else\s+if\s*\(\s*mButterStunImmuneTimer\s*>\s*0\s*\)\s*\{\s*mButterStunImmuneTimer--;\s*\}",
                re.DOTALL,
            ),
            msg="mButterStunImmuneTimer must decrement only after mButteredCounter reaches 0",
        )

    def test_dual_almanac_tabs_clip_rect_scroll_and_formatters(self):
        for symbol in (
            "ALMANAC_BUTTON_TAB_VANILLA",
            "ALMANAC_BUTTON_TAB_FUSION",
            "ALMANAC_BUTTON_CARD_STATS",
            "ALMANAC_BUTTON_CARD_FLAVOR",
            "mShowFusionTab",
            "mShowGrowthStats",
            "mSelectedFusion",
            "mDescScrollY",
            "mDescContentHeight",
            "mDescViewHeight",
        ):
            self.assertIn(symbol, self.almanac_h, f"Missing {symbol} in AlmanacDialog.h")

        almanac_stripped = _strip_cpp_comments(self.almanac_cpp)
        for formatter in (
            "LevelingSystem::GetPlantAlmanacGrowthText(",
            "LevelingSystem::GetV2FusionAlmanacGrowthText(",
            "LevelingSystem::GetZombieAlmanacGrowthText(",
        ):
            self.assertIn(formatter, almanac_stripped)

        clip_body = _extract_cpp_function_body(
            self.almanac_cpp,
            r"void\s+AlmanacDialog::DrawClippedDescription\s*\(",
        )
        self.assertIn("g->SetClipRect(theRect);", clip_body)
        self.assertIn("g->ClearClipRect();", clip_body)
        self.assertIn("mDescScrollY", clip_body)

        clamp_body = _extract_cpp_function_body(
            self.almanac_cpp,
            r"void\s+AlmanacDialog::ClampDescScroll\s*\(",
        )
        self.assertIn("std::clamp(mDescScrollY, 0, aMaxScroll)", clamp_body)

        self.assertIn("case ALMANAC_BUTTON_TAB_VANILLA:", almanac_stripped)
        self.assertIn("case ALMANAC_BUTTON_TAB_FUSION:", almanac_stripped)
        self.assertIn("case ALMANAC_BUTTON_CARD_STATS:", almanac_stripped)
        self.assertIn("case ALMANAC_BUTTON_CARD_FLAVOR:", almanac_stripped)
        self.assertIn("AlmanacDialog::MouseWheel(", almanac_stripped)

        # Verify all 3 formatters close lines with {NORMAL}\n via MakeLine.
        self.assertIn('return theBody + "{NORMAL}\\n";', self.leveling_cpp)
        for sig in (
            r"std::string\s+GetPlantAlmanacGrowthText\s*\(",
            r"std::string\s+GetV2FusionAlmanacGrowthText\s*\(",
            r"std::string\s+GetZombieAlmanacGrowthText\s*\(",
        ):
            body = _extract_cpp_function_body(self.leveling_cpp, sig)
            self.assertIn("MakeLine(", body)
            self.assertIn("theIsChinese", body)

    def test_global_metal_ladder_tool_contract(self):
        self.assertRegex(self.constenums_h, r"\bCURSOR_TYPE_LADDER\b")
        self.assertRegex(self.leveling_h, r"LADDER_TOOL_COST\s*=\s*50\s*;")
        self.assertRegex(self.leveling_h, r"LADDER_TOOL_COOLDOWN_CS\s*=\s*1500\s*;")
        self.assertRegex(self.board_h, r"LADDER_TOOL_COST\s*=\s*50\s*;")
        self.assertRegex(self.board_h, r"LADDER_TOOL_COOLDOWN_CS\s*=\s*1500\s*;")
        self.assertRegex(self.board_h, r"\bint32_t\s+mLadderCooldownCs\s*=\s*0\s*;")

        board_stripped = _strip_cpp_comments(self.board_cpp)
        for token in (
            "CursorType::CURSOR_TYPE_LADDER",
            "CanShowLadderTool()",
            "GetLadderButtonRect()",
            "CanPlaceLadderAt(",
            "TakeSunMoney(LADDER_TOOL_COST)",
            "mLadderCooldownCs = LADDER_TOOL_COOLDOWN_CS;",
            "AddALadder(aGridX, aGridY);",
            "mLadderCooldownCs--;",
            "OBJECT_TYPE_LADDER",
        ):
            self.assertIn(token, board_stripped, f"Missing {token} in Board.cpp")

        key_body = _extract_cpp_function_body(self.board_cpp, r"void\s+Board::KeyDown\s*\(")
        self.assertIn("static_cast<KeyCode>('T')", key_body)
        self.assertIn("static_cast<KeyCode>('t')", key_body)
        self.assertIn("OBJECT_TYPE_LADDER", key_body)

    def test_v2_balance_sim_all_8_gates_pass(self):
        self.assertTrue(os.path.isfile(BALANCE_SIM_PATH), f"Missing {BALANCE_SIM_PATH}")
        proc = subprocess.run(
            [sys.executable, BALANCE_SIM_PATH],
            cwd=REPO_ROOT,
            capture_output=True,
            text=True,
            check=False,
        )
        self.assertEqual(
            proc.returncode,
            0,
            f"v2_balance_sim.py failed (exit={proc.returncode}):\n{proc.stdout}\n{proc.stderr}",
        )
        for gate_num in range(1, 9):
            self.assertRegex(
                proc.stdout,
                re.compile(rf"^## G{gate_num}\b.*\[PASS\]$", re.MULTILINE),
                msg=f"Balance gate G{gate_num} did not report PASS in v2_balance_sim.py",
            )


if __name__ == "__main__":
    unittest.main()
