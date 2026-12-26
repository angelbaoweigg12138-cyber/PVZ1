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

"""Automated zero-dependency regression suite for Leveling System & .v4 chunk 21."""

import base64
import contextlib
import hashlib
import importlib.util
import io
import os
import re
import struct
import sys
import types
import unittest
import unittest.mock
import zlib

REPO_ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), ".."))
CONVERTER_PATH = os.path.join(REPO_ROOT, "scripts", "pvzp-v4-converter.py")
SAVEGAME_CPP_PATH = os.path.join(REPO_ROOT, "src", "Lawn", "System", "SaveGame.cpp")
LEVELING_H_PATH = os.path.join(REPO_ROOT, "src", "Lawn", "System", "LevelingSystem.h")
LEVELING_CPP_PATH = os.path.join(REPO_ROOT, "src", "Lawn", "System", "LevelingSystem.cpp")
LEVELING_VFX_H_PATH = os.path.join(REPO_ROOT, "src", "Lawn", "System", "LevelingVfx.h")
LEVELING_VFX_CPP_PATH = os.path.join(REPO_ROOT, "src", "Lawn", "System", "LevelingVfx.cpp")
FUSION_RIG_H_PATH = os.path.join(REPO_ROOT, "src", "Lawn", "System", "FusionRig.h")
FUSION_RIG_CPP_PATH = os.path.join(REPO_ROOT, "src", "Lawn", "System", "FusionRig.cpp")
PLAYERINFO_CPP_PATH = os.path.join(REPO_ROOT, "src", "Lawn", "System", "PlayerInfo.cpp")
CONSTENUMS_H_PATH = os.path.join(REPO_ROOT, "src", "ConstEnums.h")
FALLBACK_FONT_H_PATH = os.path.join(
    REPO_ROOT, "src", "SexyAppFramework", "graphics", "FallbackFont.h"
)
FALLBACK_FONT_CPP_PATH = os.path.join(
    REPO_ROOT, "src", "SexyAppFramework", "graphics", "FallbackFont.cpp"
)
CHALLENGE_CPP_PATH = os.path.join(REPO_ROOT, "src", "Lawn", "Challenge.cpp")
BOARD_CPP_PATH = os.path.join(REPO_ROOT, "src", "Lawn", "Board.cpp")
ALMANAC_DIALOG_H_PATH = os.path.join(REPO_ROOT, "src", "Lawn", "Widget", "AlmanacDialog.h")
ALMANAC_DIALOG_CPP_PATH = os.path.join(REPO_ROOT, "src", "Lawn", "Widget", "AlmanacDialog.cpp")
ZEN_GARDEN_H_PATH = os.path.join(REPO_ROOT, "src", "Lawn", "ZenGarden.h")
ZEN_GARDEN_CPP_PATH = os.path.join(REPO_ROOT, "src", "Lawn", "ZenGarden.cpp")
LAWNAPP_CPP_PATH = os.path.join(REPO_ROOT, "src", "LawnApp.cpp")
ZOMBIE_CPP_PATH = os.path.join(REPO_ROOT, "src", "Lawn", "Zombie.cpp")
PVZP_FOLEY_H_PATH = os.path.join(REPO_ROOT, "src", "PvzpLib", "PvzpFoley.h")
PVZP_FOLEY_CPP_PATH = os.path.join(REPO_ROOT, "src", "PvzpLib", "PvzpFoley.cpp")
ASSETS_FUSIONS_DIR = os.path.join(REPO_ROOT, "assets", "fusions")
BUILD_FUSIONS_DIR = os.path.join(REPO_ROOT, "build", "assets", "fusions")


def _read_text(path: str) -> str:
    with open(path, "r", encoding="utf-8") as f:
        return f.read()


def _make_yaml_stub() -> types.ModuleType:
    """Create a minimal in-test PyYAML stub when PyYAML is not installed."""
    stub = types.ModuleType("yaml")

    class SafeDumper:
        pass

    stub.SafeDumper = SafeDumper
    stub.add_representer = lambda *args, **kwargs: None
    stub.dump = lambda *args, **kwargs: ""
    stub.safe_load = lambda *args, **kwargs: {}
    return stub


def _load_converter_module():
    """Import scripts/pvzp-v4-converter.py with isolated yaml stub if needed."""
    spec = importlib.util.spec_from_file_location("pvzp_v4_converter", CONVERTER_PATH)
    if spec is None or spec.loader is None:
        raise RuntimeError(f"Unable to load converter from {CONVERTER_PATH}")
    module = importlib.util.module_from_spec(spec)
    try:
        import yaml  # noqa: F401
        spec.loader.exec_module(module)
    except ModuleNotFoundError:
        with unittest.mock.patch.dict(sys.modules, {"yaml": _make_yaml_stub()}):
            spec.loader.exec_module(module)
    return module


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


def _extract_switch_return_false_cases(fn_body: str, switch_expr: str) -> set[str]:
    pattern = rf"switch\s*\(\s*{re.escape(switch_expr)}\s*\)\s*\{{(.*?)\}}"
    match = re.search(pattern, fn_body, flags=re.DOTALL)
    if not match:
        raise AssertionError(f"Could not find switch ({switch_expr}) in function body")
    switch_body = match.group(1)
    false_cases: set[str] = set()
    for block in re.finditer(r"((?:case\s+\w+\s*:\s*)+)return\s+false\s*;", switch_body):
        false_cases.update(re.findall(r"case\s+(\w+)\s*:", block.group(1)))
    return false_cases


def _parse_cpp_enum(text: str, enum_name: str) -> dict[str, int]:
    pattern = rf"enum(?:\s+class)?\s+{re.escape(enum_name)}(?:\s*:\s*[^\{{\n]+)?\s*\{{(.*?)\}};"
    match = re.search(pattern, text, flags=re.DOTALL)
    if not match:
        raise AssertionError(f"Could not find enum {enum_name}")
    body = _strip_cpp_comments(match.group(1))
    result: dict[str, int] = {}
    next_val = 0
    for raw_entry in body.split(","):
        entry = raw_entry.strip()
        if not entry:
            continue
        if "=" in entry:
            name, expr = entry.split("=", 1)
            name = name.strip()
            expr = expr.strip()
            # Handle simple integer literals (including negative or U suffix) or prior enum names.
            cleaned = expr.rstrip("uUlL")
            if re.fullmatch(r"-?(?:0x[0-9a-fA-F]+|\d+)", cleaned):
                val = int(cleaned, 0)
            elif cleaned in result:
                val = result[cleaned]
            else:
                raise AssertionError(f"Unsupported enum initializer {expr!r} for {name}")
        else:
            name = entry
            val = next_val
        result[name] = val
        next_val = val + 1
    return result


def _encode_tlv_fields(pairs: list[tuple[int, bytes]]) -> bytes:
    buf = bytearray()
    for tag_id, payload in pairs:
        buf.extend(struct.pack("<II", tag_id, len(payload)))
        buf.extend(payload)
    return bytes(buf)


def _wrap_tlv_chunk(chunk_inner_blob: bytes) -> bytes:
    # Chunk format: chunk_version(1), field_layout(1), inner_len, [tlv_blob_len, tlv_blob]
    tlv_blob = struct.pack("<I", len(chunk_inner_blob)) + chunk_inner_blob
    return struct.pack("<III", 1, 1, len(tlv_blob)) + tlv_blob


def _build_v4_envelope(conv, chunks: list[tuple[int, bytes]]) -> bytes:
    payload = bytearray()
    for chunk_type, chunk_data in chunks:
        payload.extend(struct.pack("<II", chunk_type, len(chunk_data)))
        payload.extend(chunk_data)
    payload_bytes = bytes(payload)
    crc = zlib.crc32(payload_bytes) & 0xFFFFFFFF
    return (
        conv.SAVE_MAGIC
        + struct.pack("<III", conv.SAVE_VERSION, len(payload_bytes), crc)
        + payload_bytes
    )


def _build_synthetic_board_chunk(conv) -> bytes:
    # Minimal sparse BOARD_BASE TLV fields: level=5, background=1 (Night), sun_money=350,
    # current_wave=4, num_waves=10, total_spawned_waves=4.
    board_tlv = _encode_tlv_fields([
        (25, struct.pack("<i", 1)),
        (26, struct.pack("<i", 5)),
        (30, struct.pack("<i", 350)),
        (31, struct.pack("<i", 10)),
        (37, struct.pack("<i", 4)),
        (38, struct.pack("<i", 4)),
    ])
    return _wrap_tlv_chunk(board_tlv)


def _build_synthetic_leveling_blob(
    enabled: bool = True,
    flag_elites: int = 3,
    pending_xp: list[int] | None = None,
    plants: list[tuple] | None = None,
    zombies: list[tuple] | None = None,
    projectiles: list[tuple] | None = None,
    fusions: list[tuple] | None = None,
    fusion_projectiles: list[tuple] | None = None,
    hero_skills: tuple | None = None,
    hero_plants: list[tuple] | None = None,
    boss_zombies: list[tuple] | None = None,
    m6_board_state: tuple | None = None,
    mutant_zombies: list[tuple] | None = None,
    fusion_partners: list[tuple] | None = None,
    hero_projectiles: list[tuple] | None = None,
    m7_roguelike: tuple | None = None,
    plant_specs: list[tuple] | None = None,
    boss_raid_state: tuple | None = None,
    zen_defense_state: tuple[tuple, list[int]] | None = None,
    ladder_cooldown_cs: int | None = None,
    v2_plant_fusions: list[tuple[int, int]] | None = None,
    v2_plant_volley_counters: list[tuple[int, int]] | None = None,
    v2_zombie_levels: list[tuple[int, int]] | None = None,
    v2_zombie_frost_buildup: list[tuple[int, int]] | None = None,
    v2_zombie_frost_immune: list[tuple[int, int]] | None = None,
    v2_zombie_butter_immune: list[tuple[int, int]] | None = None,
    extra_tags: list[tuple[int, bytes]] | None = None,
) -> bytes:
    pairs: list[tuple[int, bytes]] = [
        (1, struct.pack("<B", 1 if enabled else 0)),
        (2, struct.pack("<i", flag_elites)),
    ]

    if pending_xp is None:
        pending_xp = [0] * 53
        pending_xp[0] = 42
        pending_xp[5] = 120
        pending_xp[39] = 300
    pending_bytes = bytearray(struct.pack("<I", len(pending_xp)))
    for xp in pending_xp:
        pending_bytes.extend(struct.pack("<i", xp))
    pairs.append((3, bytes(pending_bytes)))

    if plants is None:
        plants = [
            (0x03E90000, 3, 210, 14, 45, 1200, 300),
            (0x03EA0001, 5, 705, 0, 0, 950, 4000),
        ]
    plant_bytes = bytearray(struct.pack("<I", len(plants)))
    for rec in plants:
        plant_bytes.extend(struct.pack("<Iiiiiii", *rec))
    pairs.append((4, bytes(plant_bytes)))

    if zombies is None:
        zombies = [
            (0x03EB0000, 4, 2, 2, 110, 15, 22, 60, 0, 0, 270, 370, 0, 0),
            (0x03EC0001, 5, 5, 0, 0, 0, 0, 0, 180, 1, 3000, 0, 1100, 0),
        ]
    zombie_bytes = bytearray(struct.pack("<I", len(zombies)))
    for rec in zombies:
        zombie_bytes.extend(struct.pack("<IiiiiiiiiBiiii", *rec))
    pairs.append((5, bytes(zombie_bytes)))

    if projectiles is None:
        projectiles = [
            (0x03ED0000, 0x03E90000, 3, 2, 1, 1, 0x03EB0000),
            (0x03EE0001, 0x03EA0001, 5, 5, 0, 0, 0),
        ]
    proj_bytes = bytearray(struct.pack("<I", len(projectiles)))
    for rec in projectiles:
        proj_bytes.extend(struct.pack("<IIiiBiI", *rec))
    pairs.append((6, bytes(proj_bytes)))

    if fusions is not None:
        fusion_bytes = bytearray(struct.pack("<I", len(fusions)))
        for rec in fusions:
            fusion_bytes.extend(struct.pack("<Iiii", *rec))
        pairs.append((7, bytes(fusion_bytes)))

    if fusion_projectiles is not None:
        fp_bytes = bytearray(struct.pack("<I", len(fusion_projectiles)))
        for rec in fusion_projectiles:
            fp_bytes.extend(struct.pack("<IB", *rec))
        pairs.append((8, bytes(fp_bytes)))

    if hero_skills is not None:
        pairs.append((9, struct.pack("<8i", *hero_skills)))

    if hero_plants is not None:
        hp_bytes = bytearray(struct.pack("<I", len(hero_plants)))
        for rec in hero_plants:
            hp_bytes.extend(struct.pack("<IBii", *rec))
        pairs.append((10, bytes(hp_bytes)))

    if boss_zombies is not None:
        bz_bytes = bytearray(struct.pack("<I", len(boss_zombies)))
        for rec in boss_zombies:
            bz_bytes.extend(struct.pack("<IBiB", *rec))
        pairs.append((11, bytes(bz_bytes)))

    if m6_board_state is not None:
        pairs.append((12, struct.pack("<Iiiii", *m6_board_state)))

    if mutant_zombies is not None:
        mz_bytes = bytearray(struct.pack("<I", len(mutant_zombies)))
        for rec in mutant_zombies:
            mz_bytes.extend(struct.pack("<IIiiiii", *rec))
        pairs.append((13, bytes(mz_bytes)))

    if fusion_partners is not None:
        fp_bytes = bytearray(struct.pack("<I", len(fusion_partners)))
        for rec in fusion_partners:
            fp_bytes.extend(struct.pack("<Ii", *rec))
        pairs.append((14, bytes(fp_bytes)))

    if hero_projectiles is not None:
        hp_bytes = bytearray(struct.pack("<I", len(hero_projectiles)))
        for rec in hero_projectiles:
            hp_bytes.extend(struct.pack("<I", *rec))
        pairs.append((15, bytes(hp_bytes)))

    if m7_roguelike is not None:
        pairs.append((16, struct.pack("<IIIIIii", *m7_roguelike)))

    if plant_specs is not None:
        ps_bytes = bytearray(struct.pack("<I", len(plant_specs)))
        for rec in plant_specs:
            ps_bytes.extend(struct.pack("<IBBH", *rec))
        pairs.append((17, bytes(ps_bytes)))

    if boss_raid_state is not None:
        pairs.append((18, struct.pack("<IBBBBiiiiiiiiii", *boss_raid_state)))

    if zen_defense_state is not None:
        zen_header, pot_ids = zen_defense_state
        zd_bytes = bytearray(struct.pack("<BBBBBBBBIIII", *zen_header))
        zd_bytes.extend(struct.pack("<I", len(pot_ids)))
        for pot_id in pot_ids:
            zd_bytes.extend(struct.pack("<I", pot_id))
        pairs.append((19, bytes(zd_bytes)))

    if ladder_cooldown_cs is not None:
        pairs.append((20, struct.pack("<i", ladder_cooldown_cs)))

    if v2_plant_fusions is not None:
        v2f_bytes = bytearray(struct.pack("<I", len(v2_plant_fusions)))
        for rec in v2_plant_fusions:
            v2f_bytes.extend(struct.pack("<IB", *rec))
        pairs.append((21, bytes(v2f_bytes)))

    if v2_plant_volley_counters is not None:
        v2v_bytes = bytearray(struct.pack("<I", len(v2_plant_volley_counters)))
        for rec in v2_plant_volley_counters:
            v2v_bytes.extend(struct.pack("<Ii", *rec))
        pairs.append((22, bytes(v2v_bytes)))

    if v2_zombie_levels is not None:
        v2zl_bytes = bytearray(struct.pack("<I", len(v2_zombie_levels)))
        for rec in v2_zombie_levels:
            v2zl_bytes.extend(struct.pack("<IB", *rec))
        pairs.append((23, bytes(v2zl_bytes)))

    if v2_zombie_frost_buildup is not None:
        v2fb_bytes = bytearray(struct.pack("<I", len(v2_zombie_frost_buildup)))
        for rec in v2_zombie_frost_buildup:
            v2fb_bytes.extend(struct.pack("<Ii", *rec))
        pairs.append((24, bytes(v2fb_bytes)))

    if v2_zombie_frost_immune is not None:
        v2fi_bytes = bytearray(struct.pack("<I", len(v2_zombie_frost_immune)))
        for rec in v2_zombie_frost_immune:
            v2fi_bytes.extend(struct.pack("<Ii", *rec))
        pairs.append((25, bytes(v2fi_bytes)))

    if v2_zombie_butter_immune is not None:
        v2bi_bytes = bytearray(struct.pack("<I", len(v2_zombie_butter_immune)))
        for rec in v2_zombie_butter_immune:
            v2bi_bytes.extend(struct.pack("<Ii", *rec))
        pairs.append((26, bytes(v2bi_bytes)))

    if extra_tags:
        pairs.extend(extra_tags)

    return _encode_tlv_fields(pairs)


class TestLevelingSchemaParity(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.conv = _load_converter_module()
        cls.savegame_cpp = _read_text(SAVEGAME_CPP_PATH)
        cls.leveling_h = _read_text(LEVELING_H_PATH)
        cls.playerinfo_cpp = _read_text(PLAYERINFO_CPP_PATH)
        cls.constenums_h = _read_text(CONSTENUMS_H_PATH)

    def test_save4_chunk_types_parity(self):
        cpp_chunks = _parse_cpp_enum(self.savegame_cpp, "SaveChunkTypeV4")
        self.assertEqual(cpp_chunks["SAVE4_CHUNK_LEVELING"], 21)
        self.assertEqual(self.conv.CHUNK_TYPES[21], "LEVELING")
        self.assertEqual(self.conv.CHUNK_IDS["LEVELING"], 21)

        # Verify every chunk ID 1..21 matches between SaveGame.cpp and pvzp-v4-converter.py.
        self.assertEqual(len(cpp_chunks), len(self.conv.CHUNK_TYPES))
        for cpp_name, cid in cpp_chunks.items():
            short_name = cpp_name.removeprefix("SAVE4_CHUNK_")
            self.assertIn(cid, self.conv.CHUNK_TYPES)
            self.assertEqual(self.conv.CHUNK_TYPES[cid], short_name)

    def test_leveling_tlv_tags_and_record_sizes_parity(self):
        cpp_tags = _parse_cpp_enum(self.savegame_cpp, "LevelingFieldIdV4")
        expected_tags = {
            "LEVELING_FIELD_ENABLED": 1,
            "LEVELING_FIELD_FLAG_ELITES_SPAWNED": 2,
            "LEVELING_FIELD_PENDING_MASTERY_XP": 3,
            "LEVELING_FIELD_PLANTS": 4,
            "LEVELING_FIELD_ZOMBIES": 5,
            "LEVELING_FIELD_PROJECTILES": 6,
            "LEVELING_FIELD_FUSIONS": 7,
            "LEVELING_FIELD_FUSION_PROJECTILES": 8,
            "LEVELING_FIELD_HERO_SKILLS": 9,
            "LEVELING_FIELD_HERO_PLANTS": 10,
            "LEVELING_FIELD_BOSS_ZOMBIES": 11,
            "LEVELING_FIELD_M6_BOARD_STATE": 12,
            "LEVELING_FIELD_MUTANT_ZOMBIES": 13,
            "LEVELING_FIELD_FUSION_PARTNERS": 14,
            "LEVELING_FIELD_HERO_PROJECTILES": 15,
            "LEVELING_FIELD_M7_ROGUELIKE": 16,
            "LEVELING_FIELD_PLANT_SPECS": 17,
            "LEVELING_FIELD_BOSS_RAID_STATE": 18,
            "LEVELING_FIELD_ZEN_DEFENSE_STATE": 19,
            "LEVELING_FIELD_V2_LADDER_COOLDOWN": 20,
            "LEVELING_FIELD_V2_PLANT_FUSIONS": 21,
            "LEVELING_FIELD_V2_PLANT_VOLLEY_COUNTERS": 22,
            "LEVELING_FIELD_V2_ZOMBIE_LEVELS": 23,
            "LEVELING_FIELD_V2_ZOMBIE_FROST_BUILDUP": 24,
            "LEVELING_FIELD_V2_ZOMBIE_FROST_IMMUNE": 25,
            "LEVELING_FIELD_V2_ZOMBIE_BUTTER_IMMUNE": 26,
        }
        self.assertEqual(cpp_tags, expected_tags)
        self.assertEqual(len(set(cpp_tags.values())), 26)
        self.assertEqual(sorted(cpp_tags.values()), list(range(1, 27)))

        # Verify constants in SaveGame.cpp match Python converter constants.
        cpp_constants = {}
        for name in (
            "LEVELING_MAX_SEED_COUNT",
            "LEVELING_PLANT_RECORD_SIZE",
            "LEVELING_ZOMBIE_RECORD_SIZE",
            "LEVELING_PROJECTILE_RECORD_SIZE",
            "LEVELING_FUSION_RECORD_SIZE",
            "LEVELING_FUSION_PROJ_RECORD_SIZE",
            "LEVELING_HERO_SKILLS_SIZE",
            "LEVELING_HERO_PLANT_RECORD_SIZE",
            "LEVELING_BOSS_ZOMBIE_RECORD_SIZE",
            "LEVELING_M6_BOARD_STATE_SIZE",
            "LEVELING_MUTANT_ZOMBIE_RECORD_SIZE",
            "LEVELING_FUSION_PARTNER_RECORD_SIZE",
            "LEVELING_HERO_PROJ_RECORD_SIZE",
            "LEVELING_M7_ROGUELIKE_SIZE",
            "LEVELING_MAX_MUTANT_ZOMBIE_TYPE",
            "LEVELING_V2_LADDER_COOLDOWN_SIZE",
            "LEVELING_V2_PLANT_FUSION_RECORD_SIZE",
            "LEVELING_V2_PLANT_VOLLEY_RECORD_SIZE",
            "LEVELING_V2_ZOMBIE_LEVEL_RECORD_SIZE",
            "LEVELING_V2_ZOMBIE_FROST_BUILDUP_RECORD_SIZE",
            "LEVELING_V2_ZOMBIE_FROST_IMMUNE_RECORD_SIZE",
            "LEVELING_V2_ZOMBIE_BUTTER_IMMUNE_RECORD_SIZE",
            "LEVELING_V2_ZOMBIE_CC_MAX_VALUE",
        ):
            m = re.search(rf"{name}\s*=\s*(\d+)U?;", self.savegame_cpp)
            self.assertIsNotNone(m, f"Missing {name} in SaveGame.cpp")
            cpp_constants[name] = int(m.group(1))
        for name in (
            "LEVELING_PLANT_SPEC_RECORD_SIZE",
            "LEVELING_BOSS_RAID_STATE_SIZE",
            "LEVELING_ZEN_DEFENSE_HEADER_SIZE",
            "LEVELING_ZEN_DEFENSE_POT_RECORD_SIZE",
            "LADDER_TOOL_COOLDOWN_CS",
        ):
            m = re.search(rf"{name}\s*=\s*(\d+)U?;", self.leveling_h)
            self.assertIsNotNone(m, f"Missing {name} in LevelingSystem.h")
            cpp_constants[name] = int(m.group(1))
        self.assertRegex(
            self.savegame_cpp,
            r"LEVELING_V2_LADDER_COOLDOWN_MAX_CS\s*=\s*static_cast<uint32_t>\(LevelingSystem::LADDER_TOOL_COOLDOWN_CS\)",
        )
        self.assertEqual(cpp_constants["LADDER_TOOL_COOLDOWN_CS"], self.conv.LEVELING_V2_LADDER_COOLDOWN_MAX_CS)

        self.assertEqual(cpp_constants["LEVELING_MAX_SEED_COUNT"], self.conv.LEVELING_MAX_SEED_COUNT)
        self.assertEqual(
            cpp_constants["LEVELING_PLANT_RECORD_SIZE"], self.conv.LEVELING_PLANT_RECORD_SIZE
        )
        self.assertEqual(
            cpp_constants["LEVELING_ZOMBIE_RECORD_SIZE"], self.conv.LEVELING_ZOMBIE_RECORD_SIZE
        )
        self.assertEqual(
            cpp_constants["LEVELING_PROJECTILE_RECORD_SIZE"],
            self.conv.LEVELING_PROJECTILE_RECORD_SIZE,
        )
        self.assertEqual(
            cpp_constants["LEVELING_FUSION_RECORD_SIZE"], self.conv.LEVELING_FUSION_RECORD_SIZE
        )
        self.assertEqual(
            cpp_constants["LEVELING_FUSION_PROJ_RECORD_SIZE"],
            self.conv.LEVELING_FUSION_PROJ_RECORD_SIZE,
        )
        self.assertEqual(
            cpp_constants["LEVELING_HERO_SKILLS_SIZE"], self.conv.LEVELING_HERO_SKILLS_SIZE
        )
        self.assertEqual(
            cpp_constants["LEVELING_HERO_PLANT_RECORD_SIZE"],
            self.conv.LEVELING_HERO_PLANT_RECORD_SIZE,
        )
        self.assertEqual(
            cpp_constants["LEVELING_BOSS_ZOMBIE_RECORD_SIZE"],
            self.conv.LEVELING_BOSS_ZOMBIE_RECORD_SIZE,
        )
        self.assertEqual(
            cpp_constants["LEVELING_M6_BOARD_STATE_SIZE"],
            self.conv.LEVELING_M6_BOARD_STATE_SIZE,
        )
        self.assertEqual(
            cpp_constants["LEVELING_MUTANT_ZOMBIE_RECORD_SIZE"],
            self.conv.LEVELING_MUTANT_ZOMBIE_RECORD_SIZE,
        )
        self.assertEqual(
            cpp_constants["LEVELING_FUSION_PARTNER_RECORD_SIZE"],
            self.conv.LEVELING_FUSION_PARTNER_RECORD_SIZE,
        )
        self.assertEqual(
            cpp_constants["LEVELING_HERO_PROJ_RECORD_SIZE"],
            self.conv.LEVELING_HERO_PROJ_RECORD_SIZE,
        )
        self.assertEqual(
            cpp_constants["LEVELING_M7_ROGUELIKE_SIZE"],
            self.conv.LEVELING_M7_ROGUELIKE_SIZE,
        )
        self.assertEqual(
            cpp_constants["LEVELING_PLANT_SPEC_RECORD_SIZE"],
            self.conv.LEVELING_PLANT_SPEC_RECORD_SIZE,
        )
        self.assertEqual(
            cpp_constants["LEVELING_BOSS_RAID_STATE_SIZE"],
            self.conv.LEVELING_BOSS_RAID_STATE_SIZE,
        )
        self.assertEqual(
            cpp_constants["LEVELING_ZEN_DEFENSE_HEADER_SIZE"],
            self.conv.LEVELING_ZEN_DEFENSE_HEADER_SIZE,
        )
        self.assertEqual(
            cpp_constants["LEVELING_ZEN_DEFENSE_POT_RECORD_SIZE"],
            self.conv.LEVELING_ZEN_DEFENSE_POT_RECORD_SIZE,
        )
        self.assertEqual(self.conv.LEVELING_MAX_ZEN_DEFENSE_POTS, 200)
        self.assertEqual(
            cpp_constants["LEVELING_MAX_MUTANT_ZOMBIE_TYPE"],
            self.conv.LEVELING_MAX_MUTANT_ZOMBIE_TYPE,
        )
        self.assertEqual(self.conv.LEVELING_MAX_MUTANT_ZOMBIE_TYPE, 7)
        self.assertEqual(self.conv.LEVELING_RELIC_VALID_MASK, 0x00001FFE)
        self.assertEqual(self.conv.LEVELING_MAX_ROGUELIKE_RELIC_ID, 12)
        self.assertEqual(self.conv.LEVELING_MAX_ROGUELIKE_OFFERS, 3)
        self.assertEqual(
            cpp_constants["LEVELING_V2_LADDER_COOLDOWN_SIZE"],
            self.conv.LEVELING_V2_LADDER_COOLDOWN_SIZE,
        )
        self.assertEqual(
            cpp_constants["LEVELING_V2_PLANT_FUSION_RECORD_SIZE"],
            self.conv.LEVELING_V2_PLANT_FUSION_RECORD_SIZE,
        )
        self.assertEqual(
            cpp_constants["LEVELING_V2_PLANT_VOLLEY_RECORD_SIZE"],
            self.conv.LEVELING_V2_PLANT_VOLLEY_RECORD_SIZE,
        )
        self.assertEqual(
            cpp_constants["LEVELING_V2_ZOMBIE_LEVEL_RECORD_SIZE"],
            self.conv.LEVELING_V2_ZOMBIE_LEVEL_RECORD_SIZE,
        )
        self.assertEqual(
            cpp_constants["LEVELING_V2_ZOMBIE_FROST_BUILDUP_RECORD_SIZE"],
            self.conv.LEVELING_V2_ZOMBIE_FROST_BUILDUP_RECORD_SIZE,
        )
        self.assertEqual(
            cpp_constants["LEVELING_V2_ZOMBIE_FROST_IMMUNE_RECORD_SIZE"],
            self.conv.LEVELING_V2_ZOMBIE_FROST_IMMUNE_RECORD_SIZE,
        )
        self.assertEqual(
            cpp_constants["LEVELING_V2_ZOMBIE_BUTTER_IMMUNE_RECORD_SIZE"],
            self.conv.LEVELING_V2_ZOMBIE_BUTTER_IMMUNE_RECORD_SIZE,
        )
        self.assertEqual(
            cpp_constants["LEVELING_V2_ZOMBIE_CC_MAX_VALUE"],
            self.conv.LEVELING_V2_ZOMBIE_CC_MAX_VALUE,
        )

        # Verify record field byte sizes sum to exact C++ record sizes.
        kind_sizes = {"u32": 4, "i32": 4, "u16": 2, "bool": 1, "u8": 1}
        self.assertEqual(
            sum(kind_sizes[kind] for _, kind in self.conv.LEVELING_PLANT_FIELDS),
            cpp_constants["LEVELING_PLANT_RECORD_SIZE"],
        )
        self.assertEqual(
            sum(kind_sizes[kind] for _, kind in self.conv.LEVELING_ZOMBIE_FIELDS),
            cpp_constants["LEVELING_ZOMBIE_RECORD_SIZE"],
        )
        self.assertEqual(
            sum(kind_sizes[kind] for _, kind in self.conv.LEVELING_PROJECTILE_FIELDS),
            cpp_constants["LEVELING_PROJECTILE_RECORD_SIZE"],
        )
        self.assertEqual(
            sum(kind_sizes[kind] for _, kind in self.conv.LEVELING_FUSION_FIELDS),
            cpp_constants["LEVELING_FUSION_RECORD_SIZE"],
        )
        self.assertEqual(
            sum(kind_sizes[kind] for _, kind in self.conv.LEVELING_FUSION_PROJ_FIELDS),
            cpp_constants["LEVELING_FUSION_PROJ_RECORD_SIZE"],
        )
        self.assertEqual(
            sum(kind_sizes[kind] for _, kind in self.conv.LEVELING_HERO_SKILLS_FIELDS),
            cpp_constants["LEVELING_HERO_SKILLS_SIZE"],
        )
        self.assertEqual(
            sum(kind_sizes[kind] for _, kind in self.conv.LEVELING_HERO_PLANT_FIELDS),
            cpp_constants["LEVELING_HERO_PLANT_RECORD_SIZE"],
        )
        self.assertEqual(
            sum(kind_sizes[kind] for _, kind in self.conv.LEVELING_BOSS_ZOMBIE_FIELDS),
            cpp_constants["LEVELING_BOSS_ZOMBIE_RECORD_SIZE"],
        )
        self.assertEqual(
            sum(kind_sizes[kind] for _, kind in self.conv.LEVELING_M6_BOARD_STATE_FIELDS),
            cpp_constants["LEVELING_M6_BOARD_STATE_SIZE"],
        )
        self.assertEqual(
            sum(kind_sizes[kind] for _, kind in self.conv.LEVELING_MUTANT_ZOMBIE_FIELDS),
            cpp_constants["LEVELING_MUTANT_ZOMBIE_RECORD_SIZE"],
        )
        self.assertEqual(
            sum(kind_sizes[kind] for _, kind in self.conv.LEVELING_FUSION_PARTNER_FIELDS),
            cpp_constants["LEVELING_FUSION_PARTNER_RECORD_SIZE"],
        )
        self.assertEqual(
            sum(kind_sizes[kind] for _, kind in self.conv.LEVELING_HERO_PROJ_FIELDS),
            cpp_constants["LEVELING_HERO_PROJ_RECORD_SIZE"],
        )
        self.assertEqual(
            sum(kind_sizes[kind] for _, kind in self.conv.LEVELING_M7_ROGUELIKE_FIELDS),
            cpp_constants["LEVELING_M7_ROGUELIKE_SIZE"],
        )
        self.assertEqual(
            sum(kind_sizes[kind] for _, kind in self.conv.LEVELING_PLANT_SPEC_FIELDS),
            cpp_constants["LEVELING_PLANT_SPEC_RECORD_SIZE"],
        )
        self.assertEqual(
            sum(kind_sizes[kind] for _, kind in self.conv.LEVELING_BOSS_RAID_STATE_FIELDS),
            cpp_constants["LEVELING_BOSS_RAID_STATE_SIZE"],
        )
        self.assertEqual(
            sum(kind_sizes[kind] for _, kind in self.conv.LEVELING_ZEN_DEFENSE_HEADER_FIELDS),
            cpp_constants["LEVELING_ZEN_DEFENSE_HEADER_SIZE"],
        )
        self.assertEqual(
            sum(kind_sizes[kind] for _, kind in self.conv.LEVELING_V2_PLANT_FUSION_FIELDS),
            cpp_constants["LEVELING_V2_PLANT_FUSION_RECORD_SIZE"],
        )
        self.assertEqual(
            sum(kind_sizes[kind] for _, kind in self.conv.LEVELING_V2_PLANT_VOLLEY_FIELDS),
            cpp_constants["LEVELING_V2_PLANT_VOLLEY_RECORD_SIZE"],
        )
        self.assertEqual(
            sum(kind_sizes[kind] for _, kind in self.conv.LEVELING_V2_ZOMBIE_LEVEL_FIELDS),
            cpp_constants["LEVELING_V2_ZOMBIE_LEVEL_RECORD_SIZE"],
        )
        self.assertEqual(
            sum(kind_sizes[kind] for _, kind in self.conv.LEVELING_V2_ZOMBIE_FROST_BUILDUP_FIELDS),
            cpp_constants["LEVELING_V2_ZOMBIE_FROST_BUILDUP_RECORD_SIZE"],
        )
        self.assertEqual(
            sum(kind_sizes[kind] for _, kind in self.conv.LEVELING_V2_ZOMBIE_FROST_IMMUNE_FIELDS),
            cpp_constants["LEVELING_V2_ZOMBIE_FROST_IMMUNE_RECORD_SIZE"],
        )
        self.assertEqual(
            sum(kind_sizes[kind] for _, kind in self.conv.LEVELING_V2_ZOMBIE_BUTTER_IMMUNE_FIELDS),
            cpp_constants["LEVELING_V2_ZOMBIE_BUTTER_IMMUNE_RECORD_SIZE"],
        )

        # Verify Sync* order in WriteLevelingChunkV4 matches Python record field lists.
        write_fn_match = re.search(
            r"static bool WriteLevelingChunkV4\(.*?\n\}\n",
            self.savegame_cpp,
            flags=re.DOTALL,
        )
        self.assertIsNotNone(write_fn_match)
        write_fn_body = write_fn_match.group(0)

        # Verify v2.0 writes active plant leveling + v2 runtime state tags (1, 4, 6, 20..26); legacy tags stay load-compatible.
        written_tags = re.findall(r"AppendFieldWithSync\(aBlob,\s*(LEVELING_FIELD_\w+)", write_fn_body)
        self.assertEqual(
            written_tags,
            [
                "LEVELING_FIELD_ENABLED",
                "LEVELING_FIELD_PLANTS",
                "LEVELING_FIELD_PROJECTILES",
                "LEVELING_FIELD_V2_LADDER_COOLDOWN",
                "LEVELING_FIELD_V2_PLANT_FUSIONS",
                "LEVELING_FIELD_V2_PLANT_VOLLEY_COUNTERS",
                "LEVELING_FIELD_V2_ZOMBIE_LEVELS",
                "LEVELING_FIELD_V2_ZOMBIE_FROST_BUILDUP",
                "LEVELING_FIELD_V2_ZOMBIE_FROST_IMMUNE",
                "LEVELING_FIELD_V2_ZOMBIE_BUTTER_IMMUNE",
            ],
        )
        apply_fn_match = re.search(
            r"static bool ApplyLevelingTagV4\(.*?\n\}\n",
            self.savegame_cpp,
            flags=re.DOTALL,
        )
        self.assertIsNotNone(apply_fn_match)
        handled_tags = set(re.findall(r"case\s+(LEVELING_FIELD_\w+):", apply_fn_match.group(0)))
        self.assertEqual(handled_tags, set(expected_tags.keys()))

        # Verify field sync types inside each entity record block match Python specs.
        sync_kind_map = {
            "SyncUInt32": "u32", "SyncInt32": "i32", "SyncUInt16": "u16", "SyncBool": "bool", "SyncUInt8": "u8"
        }
        for field_name, py_spec in (
            ("LEVELING_FIELD_PLANTS", self.conv.LEVELING_PLANT_FIELDS),
            ("LEVELING_FIELD_PROJECTILES", self.conv.LEVELING_PROJECTILE_FIELDS),
            ("LEVELING_FIELD_V2_PLANT_FUSIONS", self.conv.LEVELING_V2_PLANT_FUSION_FIELDS),
            ("LEVELING_FIELD_V2_PLANT_VOLLEY_COUNTERS", self.conv.LEVELING_V2_PLANT_VOLLEY_FIELDS),
            ("LEVELING_FIELD_V2_ZOMBIE_LEVELS", self.conv.LEVELING_V2_ZOMBIE_LEVEL_FIELDS),
            ("LEVELING_FIELD_V2_ZOMBIE_FROST_BUILDUP", self.conv.LEVELING_V2_ZOMBIE_FROST_BUILDUP_FIELDS),
            ("LEVELING_FIELD_V2_ZOMBIE_FROST_IMMUNE", self.conv.LEVELING_V2_ZOMBIE_FROST_IMMUNE_FIELDS),
            ("LEVELING_FIELD_V2_ZOMBIE_BUTTER_IMMUNE", self.conv.LEVELING_V2_ZOMBIE_BUTTER_IMMUNE_FIELDS),
        ):
            block_match = re.search(
                rf"AppendFieldWithSync\(aBlob,\s*{field_name}",
                write_fn_body,
            )
            self.assertIsNotNone(block_match, f"Could not locate AppendFieldWithSync for {field_name}")
            # Isolate only the single enclosing block before AppendFieldWithSync.
            block_text = write_fn_body[: block_match.start()].rsplit("DataWriter aRecs;", 1)[-1]
            cpp_sync_kinds = [sync_kind_map[s] for s in re.findall(r"aRecCtx\.(Sync\w+)\(", block_text)]
            py_kinds = [kind for _, kind in py_spec]
            self.assertEqual(cpp_sync_kinds, py_kinds, f"Field sequence mismatch for {field_name}")

        # Verify converter parse_leveling handles tags 1..26 and preserves unknown tags.
        conv_src = _read_text(CONVERTER_PATH)
        for tag_id in range(1, 27):
            self.assertRegex(conv_src, rf"\bif field_id == {tag_id}\b|\belif field_id == {tag_id}\b")

    def test_leveling_system_enums_contract_parity(self):
        fusion_enum = _parse_cpp_enum(self.leveling_h, "PlantFusionType")
        self.assertEqual(
            fusion_enum,
            {
                "None": 0,
                "SunPea": 1,
                "ArmorPea": 2,
                "SunShield": 3,
                "FrostFlame": 4,
                "TwinFrost": 5,
                "IronChomper": 6,
                "CherryPea": 7,
                "FrostSpike": 8,
                "MagmaMelon": 9,
                "VampireFume": 10,
                "BlueTorch": 11,
                "MagnetNut": 12,
                "FrostThreepeater": 13,
                "UltimateBlueGatling": 14,
                "UltimateFrostfireTri": 15,
                "UltimateFrostfireMelon": 16,
                "UltimateSolarCannon": 17,
                "UltimateSolarMagnetAegis": 18,
                "UltimateIronDevourer": 19,
                "UltimateBloodGloom": 20,
                "UltimateGlacialSpike": 21,
                "ApexOmniPea": 30,
                "ApexAstralMelon": 31,
                "ApexAbyssalGloom": 32,
                "ApexEternalGlacierSpike": 33,
                "ApexImmortalAegis": 34,
                "ApexDevourerSovereign": 35,
                "FUSION_V2_ICE_FUME": 40,
                "FUSION_V2_ICE_GLOOM": 41,
                "FUSION_V2_BUTTER_GLOOM": 42,
                "FUSION_V2_CAB_KERNEL": 43,
                "FUSION_V2_TRIFROST_PULT": 44,
                "FUSION_V2_SUN_PUMPKIN": 45,
                "FUSION_V2_SUPER_PULT": 46,
                "Count": 47,
            },
        )
        self.assertRegex(
            self.leveling_h,
            r"inline\s+constexpr\s+uint32_t\s+LEVELING_MAX_FUSION_TYPE\s*=\s*46U\s*;",
        )
        self.assertEqual(self.conv.LEVELING_MAX_PLANT_FUSION_TYPE, 46)
        expected_fusion_table = {val: name for name, val in fusion_enum.items() if name != "Count"}
        self.assertEqual(self.conv.PLANT_FUSION_TYPE, expected_fusion_table)

        proj_fusion_enum = _parse_cpp_enum(self.leveling_h, "ProjectileFusionEffect")
        self.assertEqual(
            proj_fusion_enum,
            {
                "None": 0,
                "SunPea": 1,
                "ArmorPeaKnockback": 2,
                "FrostFlameShock": 3,
                "TwinFrost": 4,
                "CherrySplash": 5,
                "MagmaMelon": 6,
                "FrostFlameChill": 7,
                "BlueFrostfire": 8,
                "UltimateBlueGatling": 9,
                "UltimateFrostfireTri": 10,
                "UltimateFrostfireMelon": 11,
                "UltimateSolarCannon": 12,
                "ApexOmniBolt": 13,
                "ApexAstralComet": 14,
                "ApexAbyssalSpore": 15,
                "Count": 16,
            },
        )
        self.assertEqual(self.conv.LEVELING_MAX_PROJECTILE_FUSION_EFFECT, 15)
        self.assertEqual(self.conv.LEVELING_MAX_TACTICAL_ENERGY, 150)
        self.assertRegex(
            self.savegame_cpp,
            r"LEVELING_MAX_PROJECTILE_FUSION_EFFECT\s*=\s*static_cast<uint8_t>\(LevelingSystem::LEVELING_MAX_PROJECTILE_FUSION_EFFECT\)",
        )
        self.assertRegex(
            self.leveling_h,
            r"inline\s+constexpr\s+int\s+MAX_TACTICAL_ENERGY\s*=\s*150\s*;",
        )

        self.assertEqual(
            _parse_cpp_enum(self.leveling_h, "FusionTier"),
            {"None": 0, "Tier1": 1, "Tier2Ultimate": 2, "Tier3Apex": 3},
        )
        self.assertEqual(
            _parse_cpp_enum(self.leveling_h, "EvolutionCheckStatus"),
            {
                "NoRecipe": 0,
                "Ready": 1,
                "NeedLevel3": 2,
                "NeedSun": 3,
                "InvalidTerrain": 4,
                "NeedLevel4": 5,
            },
        )
        self.assertEqual(
            _parse_cpp_enum(self.leveling_h, "DifficultyTier"),
            {"Standard": 0, "Hard": 1, "Inferno": 2, "Count": 3},
        )
        self.assertEqual(
            _parse_cpp_enum(self.leveling_h, "MutantZombieType"),
            {
                "None": 0,
                "FrostplateElite": 1,
                "BlackFootballVanguard": 2,
                "BerserkFlagBearer": 3,
                "MechaSummonerLord": 4,
                "AdaptiveOverlordBoss": 5,
                "ShadowPhantomRider": 6,
                "SiegeDemolisher": 7,
                "Count": 8,
            },
        )
        relic_enum = _parse_cpp_enum(self.leveling_h, "RoguelikeRelicId")
        self.assertEqual(
            relic_enum,
            {
                "None": 0,
                "CryoChain": 1,
                "BlueFlameOverload": 2,
                "PermafrostMark": 3,
                "ThornVampirism": 4,
                "MagnetPulseGrid": 5,
                "UnbreakableWill": 6,
                "SolarDynamo": 7,
                "LordAscension": 8,
                "EvolutionSubsidy": 9,
                "BloodMoonPact": 10,
                "EliteHunterBounty": 11,
                "GlassCannonSurge": 12,
                "Count": 13,
            },
        )
        self.assertEqual(
            _parse_cpp_enum(self.leveling_h, "SynergyBondId"),
            {
                "FrostfireBond": 0,
                "SolarAegisBond": 1,
                "ShadowDevourBond": 2,
                "ArtilleryBond": 3,
                "Count": 4,
            },
        )
        self.assertEqual(
            _parse_cpp_enum(self.leveling_h, "SkillComboId"),
            {
                "None": 0,
                "GlacialSunburst": 1,
                "SolarFrenzy": 2,
                "FrostOverdrive": 3,
                "SovereignAscent": 4,
                "ImperialFreeze": 5,
                "ApexBarrage": 6,
            },
        )

        # v2.0 keeps legacy 1..35 unrenumbered and appends FUSION_V2_* cleanly at 40..46.
        self.assertEqual(fusion_enum["Count"], 47)

        skill_enum = _parse_cpp_enum(self.leveling_h, "TacticalSkillId")
        self.assertEqual(
            skill_enum,
            {
                "SunSurge": 0,
                "AbsoluteZero": 1,
                "Overdrive": 2,
                "CrownHero": 3,
                "Count": 4,
            },
        )

        hero_role_enum = _parse_cpp_enum(self.leveling_h, "HeroPlantRole")
        self.assertEqual(
            hero_role_enum,
            {
                "Attacker": 0,
                "Producer": 1,
                "Tank": 2,
            },
        )

    def test_mastery_star_thresholds_parity(self):
        expected_thresholds = [150, 500, 1200, 2500, 4500]

        h_match = re.search(
            r"MASTERY_STAR_XP_THRESHOLDS\[MAX_MASTERY_STARS\s*\+\s*1\]\s*=\s*\{([^}]+)\}",
            self.leveling_h,
        )
        self.assertIsNotNone(h_match, "MASTERY_STAR_XP_THRESHOLDS not found in LevelingSystem.h")
        h_values = [int(x.strip()) for x in h_match.group(1).split(",")]
        self.assertEqual(h_values, [0] + expected_thresholds)

        fn_match = re.search(
            r"int PlayerInfo::GetPlantMasteryStars\(SeedType theSeedType\) const\s*\{(.*?)\n\}",
            self.playerinfo_cpp,
            flags=re.DOTALL,
        )
        self.assertIsNotNone(fn_match, "PlayerInfo::GetPlantMasteryStars not found")
        # v2.0 Step 1: Mastery stars are stripped from gameplay and must always return 0.
        self.assertRegex(fn_match.group(1), r"return\s+0\s*;")

    def test_const_enums_not_renumbered(self):
        seed_enums = _parse_cpp_enum(self.constenums_h, "SeedType")
        self.assertEqual(seed_enums["SEED_PEASHOOTER"], 0)
        self.assertEqual(seed_enums["SEED_SUNFLOWER"], 1)
        self.assertEqual(seed_enums["SEED_CHERRYBOMB"], 2)
        self.assertEqual(seed_enums["SEED_IMITATER"], 48)
        self.assertEqual(seed_enums["SEED_EXPLODE_O_NUT"], 49)
        self.assertEqual(seed_enums["SEED_LEFTPEATER"], 52)
        self.assertEqual(seed_enums["NUM_SEED_TYPES"], 53)
        self.assertEqual(seed_enums["SEED_ZOMBIE_IMP"], 74)

        # Verify Python SEED_TYPE table matches ConstEnums.h SeedType exactly.
        for val, name in self.conv.SEED_TYPE.items():
            if val == -1:
                self.assertEqual(name, "SEED_NONE")
                continue
            self.assertEqual(seed_enums.get(name), val, f"SeedType drift for {name}")

        zombie_enums = _parse_cpp_enum(self.constenums_h, "ZombieType")
        self.assertEqual(zombie_enums["ZOMBIE_NORMAL"], 0)
        self.assertEqual(zombie_enums["ZOMBIE_REDEYE_GARGANTUAR"], 32)
        self.assertEqual(zombie_enums["NUM_ZOMBIE_TYPES"], 33)

        proj_enums = _parse_cpp_enum(self.constenums_h, "ProjectileType")
        self.assertEqual(proj_enums["PROJECTILE_PEA"], 0)
        self.assertEqual(proj_enums["NUM_PROJECTILES"], 14)

        mode_enums = _parse_cpp_enum(self.constenums_h, "GameMode")
        self.assertEqual(mode_enums["GAMEMODE_ADVENTURE"], 0)
        self.assertGreaterEqual(mode_enums["NUM_GAME_MODES"], 71)

        cursor_enums = _parse_cpp_enum(self.constenums_h, "CursorType")
        self.assertEqual(cursor_enums["CURSOR_TYPE_TREE_FOOD"], 17)
        self.assertEqual(cursor_enums["CURSOR_TYPE_LADDER"], 18)
        self.assertEqual(self.conv.CURSOR_TYPE[18], "CURSOR_TYPE_LADDER")
        self.assertEqual({val: name for name, val in cursor_enums.items()}, self.conv.CURSOR_TYPE)


class TestV4LevelingRoundtripAndFuzz(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.conv = _load_converter_module()

    def test_legacy_v4_without_chunk_21_roundtrip(self):
        legacy_bytes = _build_v4_envelope(self.conv, [
            (1, _build_synthetic_board_chunk(self.conv)),
        ])
        doc = self.conv.parse_save_file(legacy_bytes)
        self.assertEqual(doc["chunk_order"], ["BOARD_BASE"])
        self.assertNotIn("leveling", doc["sections"])
        self.assertEqual(doc["binary_chunks"], {})

        warnings = []
        rebuilt = self.conv.write_save_file(doc, warnings)
        self.assertEqual(warnings, [])
        self.assertEqual(rebuilt, legacy_bytes)

        buf = io.StringIO()
        with contextlib.redirect_stdout(buf):
            self.conv.print_info(doc, len(legacy_bytes))
        output = buf.getvalue()
        self.assertIn("[Game State]", output)
        self.assertNotIn("[Leveling]", output)

    def test_leveling_v4_chunk_21_roundtrip_and_export_import(self):
        unknown_payload = b"\xDE\xAD\xBE\xEF\x01\x02\x03\x04"
        leveling_blob = _build_synthetic_leveling_blob(
            extra_tags=[(99, unknown_payload)],
        )
        raw_bytes = _build_v4_envelope(self.conv, [
            (1, _build_synthetic_board_chunk(self.conv)),
            (21, _wrap_tlv_chunk(leveling_blob)),
        ])

        doc = self.conv.parse_save_file(raw_bytes)
        self.assertEqual(doc["chunk_order"], ["BOARD_BASE", "LEVELING"])
        self.assertEqual(doc["binary_chunks"], {})
        leveling = doc["sections"]["leveling"]
        self.assertTrue(leveling["enabled"])
        self.assertEqual(leveling["flag_wave_elites_spawned"], 3)
        self.assertEqual(len(leveling["pending_mastery_xp"]), 53)
        self.assertEqual(leveling["pending_mastery_xp"][0], 42)
        self.assertEqual(leveling["pending_mastery_xp"][39], 300)
        self.assertEqual(len(leveling["plants"]), 2)
        self.assertEqual(leveling["plants"][0]["level"], 3)
        self.assertEqual(leveling["plants"][1]["base_max_health"], 4000)
        self.assertEqual(len(leveling["zombies"]), 2)
        self.assertFalse(leveling["zombies"][0]["overlord_death_triggered"])
        self.assertTrue(leveling["zombies"][1]["overlord_death_triggered"])
        self.assertEqual(len(leveling["projectiles"]), 2)
        self.assertTrue(leveling["projectiles"][0]["is_crit"])
        self.assertEqual(leveling["projectiles"][0]["pierce_remaining"], 1)
        self.assertEqual(
            base64.b64decode(leveling["_unknown_99"]),
            unknown_payload,
        )

        # Direct parse -> write roundtrip is byte-for-byte identical.
        warnings = []
        rebuilt = self.conv.write_save_file(doc, warnings)
        self.assertEqual(warnings, [])
        self.assertEqual(rebuilt, raw_bytes)

        # export_document -> import_document -> write_save_file roundtrip is byte-for-byte identical.
        exported = self.conv.export_document(doc)
        import_warnings = []
        reimported = self.conv.import_document(exported, import_warnings)
        self.assertEqual(import_warnings, [])
        rebuilt_from_export = self.conv.write_save_file(reimported, import_warnings)
        self.assertEqual(import_warnings, [])
        self.assertEqual(rebuilt_from_export, raw_bytes)

        # print_info succeeds and summarizes leveling data.
        buf = io.StringIO()
        with contextlib.redirect_stdout(buf):
            self.conv.print_info(doc, len(raw_bytes))
        output = buf.getvalue()
        self.assertIn("[Leveling]", output)
        self.assertIn("Enabled: yes", output)
        self.assertIn("Flag wave elites spawned: 3", output)
        self.assertIn("2 plants, 2 zombies, 2 projectiles", output)

    def test_legacy_chunk_21_tags_1_to_6_only_roundtrip(self):
        legacy_blob = _build_synthetic_leveling_blob()
        raw_bytes = _build_v4_envelope(self.conv, [
            (1, _build_synthetic_board_chunk(self.conv)),
            (21, _wrap_tlv_chunk(legacy_blob)),
        ])

        doc = self.conv.parse_save_file(raw_bytes)
        leveling = doc["sections"]["leveling"]
        for absent_key in (
            "fusions",
            "fusion_projectiles",
            "hero_skills",
            "hero_plants",
            "boss_zombies",
            "m6_board_state",
            "mutant_zombies",
            "fusion_partners",
            "hero_projectiles",
            "m7_roguelike",
            "plant_specs",
            "boss_raid_state",
            "zen_defense_state",
        ):
            self.assertNotIn(absent_key, leveling)

        rebuilt = self.conv.write_save_file(doc, [])
        self.assertEqual(rebuilt, raw_bytes)

        export_warnings = []
        exported = self.conv.export_document(doc)
        reimported = self.conv.import_document(exported, export_warnings)
        self.assertEqual(export_warnings, [])
        self.assertEqual(self.conv.write_save_file(reimported, []), raw_bytes)

        buf = io.StringIO()
        with contextlib.redirect_stdout(buf):
            self.conv.print_info(doc, len(raw_bytes))
        output = buf.getvalue()
        self.assertIn("[Leveling]", output)
        self.assertNotIn("Fusions:", output)
        self.assertNotIn("Heroes:", output)

    def test_leveling_v4_chunk_21_all_tags_1_to_11_roundtrip(self):
        unknown_payload = b"\xCA\xFE\xBA\xBE\x00\x11\x22\x33"
        leveling_blob = _build_synthetic_leveling_blob(
            fusions=[
                (0x03E90000, 4, 175, 42),
                (0x03EA0001, 9, 0, 128),
                (0x03EB0002, 11, 4, 0),
                (0x03EC0003, 12, 320, 0),
                (0x03ED0004, 13, 6, 0),
            ],
            fusion_projectiles=[
                (0x03ED0000, 3),
                (0x03EE0001, 6),
                (0x03EF0002, 8),
            ],
            hero_skills=(85, 0, 1450, 2200, 600, 420, 110, 4),
            hero_plants=[
                (0x03E90000, 1, 780, 45),
                (0x03EA0001, 1, 120, 99),
            ],
            boss_zombies=[
                (0x03EC0001, 1, 640, 1),
            ],
            extra_tags=[(99, unknown_payload)],
        )
        raw_bytes = _build_v4_envelope(self.conv, [
            (1, _build_synthetic_board_chunk(self.conv)),
            (21, _wrap_tlv_chunk(leveling_blob)),
        ])

        doc = self.conv.parse_save_file(raw_bytes)
        self.assertEqual(doc["chunk_order"], ["BOARD_BASE", "LEVELING"])
        self.assertEqual(doc["binary_chunks"], {})

        leveling = doc["sections"]["leveling"]
        self.assertEqual(len(leveling["fusions"]), 5)
        self.assertEqual(leveling["fusions"][0], {
            "plant_id": 0x03E90000,
            "fusion_type": 4,
            "fusion_counter": 175,
            "fusion_damage_accum": 42,
        })
        self.assertEqual(leveling["fusions"][1]["fusion_type"], 9)
        self.assertEqual(leveling["fusions"][2]["fusion_type"], 11)
        self.assertEqual(leveling["fusions"][3]["fusion_type"], 12)
        self.assertEqual(leveling["fusions"][4]["fusion_type"], 13)

        self.assertEqual(leveling["fusion_projectiles"], [
            {"proj_id": 0x03ED0000, "fusion_effect": 3},
            {"proj_id": 0x03EE0001, "fusion_effect": 6},
            {"proj_id": 0x03EF0002, "fusion_effect": 8},
        ])

        self.assertEqual(leveling["hero_skills"], {
            "tactical_energy": 85,
            "skill_cooldown_0": 0,
            "skill_cooldown_1": 1450,
            "skill_cooldown_2": 2200,
            "skill_cooldown_3": 600,
            "overdrive_timer": 420,
            "energy_trickle_timer": 110,
            "last_boss_hero_wave": 4,
        })

        self.assertEqual(leveling["hero_plants"], [
            {"plant_id": 0x03E90000, "is_hero": True, "hero_ult_timer": 780, "hero_aura_timer": 45},
            {"plant_id": 0x03EA0001, "is_hero": True, "hero_ult_timer": 120, "hero_aura_timer": 99},
        ])

        self.assertEqual(leveling["boss_zombies"], [
            {"zombie_id": 0x03EC0001, "is_boss_hero": True, "boss_warcry_timer": 640, "boss_bounty_triggered": True},
        ])
        for absent_m6_key in ("m6_board_state", "mutant_zombies", "fusion_partners", "hero_projectiles", "m7_roguelike"):
            self.assertNotIn(absent_m6_key, leveling)
        self.assertEqual(base64.b64decode(leveling["_unknown_99"]), unknown_payload)

        # Binary decode -> encode byte-for-byte parity.
        write_warnings = []
        rebuilt = self.conv.write_save_file(doc, write_warnings)
        self.assertEqual(write_warnings, [])
        self.assertEqual(rebuilt, raw_bytes)

        # export_document -> import_document -> write_save_file byte-for-byte parity.
        exported = self.conv.export_document(doc)
        import_warnings = []
        reimported = self.conv.import_document(exported, import_warnings)
        self.assertEqual(import_warnings, [])
        rebuilt_from_export = self.conv.write_save_file(reimported, import_warnings)
        self.assertEqual(import_warnings, [])
        self.assertEqual(rebuilt_from_export, raw_bytes)

        buf = io.StringIO()
        with contextlib.redirect_stdout(buf):
            self.conv.print_info(doc, len(raw_bytes))
        output = buf.getvalue()
        self.assertIn("Fusions: 5 plants, 3 projectiles", output)
        self.assertIn("Tactical energy: 85/150", output)
        self.assertIn("Heroes: 2 plants, 1 boss zombies", output)

    def test_leveling_v4_tier2_ultimates_and_overcharge_roundtrip(self):
        fusions = [(0x03E90000 + i, 14 + i, i * 10, i * 5) for i in range(8)]
        fusion_projectiles = [(0x03ED0000 + i, 9 + i) for i in range(4)]
        leveling_blob = _build_synthetic_leveling_blob(
            fusions=fusions,
            fusion_projectiles=fusion_projectiles,
            hero_skills=(140, 0, 500, 1200, 400, 200, 90, 6),
        )
        raw_bytes = _build_v4_envelope(self.conv, [
            (1, _build_synthetic_board_chunk(self.conv)),
            (21, _wrap_tlv_chunk(leveling_blob)),
        ])

        doc = self.conv.parse_save_file(raw_bytes)
        leveling = doc["sections"]["leveling"]
        self.assertEqual([r["fusion_type"] for r in leveling["fusions"]], list(range(14, 22)))
        self.assertEqual(
            [r["fusion_effect"] for r in leveling["fusion_projectiles"]],
            list(range(9, 13)),
        )
        self.assertEqual(leveling["hero_skills"]["tactical_energy"], 140)

        rebuilt = self.conv.write_save_file(doc, [])
        self.assertEqual(rebuilt, raw_bytes)

        exported = self.conv.export_document(doc)
        import_warnings = []
        reimported = self.conv.import_document(exported, import_warnings)
        self.assertEqual(import_warnings, [])
        self.assertEqual(self.conv.write_save_file(reimported, []), raw_bytes)

        buf = io.StringIO()
        with contextlib.redirect_stdout(buf):
            self.conv.print_info(doc, len(raw_bytes))
        self.assertIn("Tactical energy: 140/150", buf.getvalue())

    def test_fuzz_and_corruption_bounds(self):
        # 1. Invalid magic, truncated header, and CRC mismatch.
        with self.assertRaises(self.conv.ConvError):
            self.conv.parse_save_file(b"NOT_A_SAVE")
        with self.assertRaises(self.conv.ConvError):
            self.conv.parse_save_file(b"BAD_MAGIC\x00\x00\x00" + b"\x00" * 12)

        valid = _build_v4_envelope(self.conv, [(21, _wrap_tlv_chunk(_build_synthetic_leveling_blob()))])
        corrupted_crc = valid[:-1] + bytes([valid[-1] ^ 0xFF])
        with self.assertRaises(self.conv.ConvError):
            self.conv.parse_save_file(corrupted_crc)

        # Truncated outer chunk envelope.
        truncated_outer = valid[:-3]
        with self.assertRaises(self.conv.ConvError):
            self.conv.parse_save_file(truncated_outer)

        # 2. Truncated chunk 21 inner TLV payloads -> ConvError in parse_leveling
        #    and safe binary preservation without crash in parse_save_file.
        truncated_cases = [
            _encode_tlv_fields([(3, b"\x01\x00")]),  # pending_mastery_xp < 4 bytes
            _encode_tlv_fields([(4, b"\x01\x00")]),  # plants < 4 bytes
            _encode_tlv_fields([(5, b"\x01\x00\x00\x00" + b"\x00" * 10)]),  # truncated zombie record
            _encode_tlv_fields([(6, b"\x01\x00\x00\x00" + b"\x00" * 5)]),   # truncated projectile record
        ]
        for bad_blob in truncated_cases:
            with self.assertRaises(self.conv.ConvError):
                self.conv.parse_leveling(bad_blob)
            save_bytes = _build_v4_envelope(self.conv, [(21, _wrap_tlv_chunk(bad_blob))])
            doc = self.conv.parse_save_file(save_bytes)
            self.assertIn("LEVELING", doc["binary_chunks"])
            self.assertNotIn("leveling", doc["sections"])
            self.assertEqual(self.conv.write_save_file(doc, []), save_bytes)

        # Truncated inner chunk length header inside chunk 21.
        truncated_inner_chunk = struct.pack("<III", 1, 1, 16) + b"\x04\x00\x00\x00"
        save_trunc_inner = _build_v4_envelope(self.conv, [(21, truncated_inner_chunk)])
        doc_trunc = self.conv.parse_save_file(save_trunc_inner)
        self.assertIn("LEVELING", doc_trunc["binary_chunks"])
        self.assertEqual(self.conv.write_save_file(doc_trunc, []), save_trunc_inner)

        # 3. Oversized counts: pending_mastery_xp > 256, entity count > 65536.
        oversized_pending_blob = _encode_tlv_fields([
            (3, struct.pack("<I", 257) + b"\x00" * (257 * 4)),
        ])
        with self.assertRaises(self.conv.ConvError):
            self.conv.parse_leveling(oversized_pending_blob)
        with self.assertRaises(self.conv.ConvError):
            self.conv.write_leveling({"pending_mastery_xp": [0] * 257}, "leveling")

        save_oversized_pending = _build_v4_envelope(
            self.conv, [(21, _wrap_tlv_chunk(oversized_pending_blob))]
        )
        doc_over_pending = self.conv.parse_save_file(save_oversized_pending)
        self.assertIn("LEVELING", doc_over_pending["binary_chunks"])

        for tag_id, rec_size, key in (
            (4, self.conv.LEVELING_PLANT_RECORD_SIZE, "plants"),
            (5, self.conv.LEVELING_ZOMBIE_RECORD_SIZE, "zombies"),
            (6, self.conv.LEVELING_PROJECTILE_RECORD_SIZE, "projectiles"),
        ):
            # Declared count 65537 even with mismatched or full payload must fail cleanly.
            oversized_entity_blob = _encode_tlv_fields([(tag_id, struct.pack("<I", 65537))])
            with self.assertRaises(self.conv.ConvError):
                self.conv.parse_leveling(oversized_entity_blob)
            save_over_ent = _build_v4_envelope(
                self.conv, [(21, _wrap_tlv_chunk(oversized_entity_blob))]
            )
            doc_over_ent = self.conv.parse_save_file(save_over_ent)
            self.assertIn("LEVELING", doc_over_ent["binary_chunks"])

            # write_leveling must also reject > 65536 items.
            with self.assertRaises(self.conv.ConvError):
                self.conv.write_leveling({key: [{}] * 65537}, "leveling")

            # Count mismatch against actual byte length (says 2, provides 1 record).
            mismatch_blob = _encode_tlv_fields([
                (tag_id, struct.pack("<I", 2) + b"\x00" * rec_size),
            ])
            with self.assertRaises(self.conv.ConvError):
                self.conv.parse_leveling(mismatch_blob)

        # 4. Invalid scalar tag lengths (tag 1 != 1 byte, tag 2 != 4 bytes, tag 3 length mismatch).
        invalid_length_cases = [
            _encode_tlv_fields([(1, b"")]),
            _encode_tlv_fields([(1, b"\x01\x00")]),
            _encode_tlv_fields([(2, b"\x01\x00")]),
            _encode_tlv_fields([(2, b"\x01\x00\x00\x00\x00")]),
            _encode_tlv_fields([(3, struct.pack("<II", 2, 10))]),
        ]
        for bad_blob in invalid_length_cases:
            with self.assertRaises(self.conv.ConvError):
                self.conv.parse_leveling(bad_blob)
            save_bad_len = _build_v4_envelope(self.conv, [(21, _wrap_tlv_chunk(bad_blob))])
            doc_bad_len = self.conv.parse_save_file(save_bad_len)
            self.assertIn("LEVELING", doc_bad_len["binary_chunks"])

    def test_iter234_malformed_records_and_u8_bounds(self):
        # 1. Truncated, mismatched-count, and oversized lists for Tags 7, 8, 10, 11.
        for tag_id, rec_size, key in (
            (7, self.conv.LEVELING_FUSION_RECORD_SIZE, "fusions"),
            (8, self.conv.LEVELING_FUSION_PROJ_RECORD_SIZE, "fusion_projectiles"),
            (10, self.conv.LEVELING_HERO_PLANT_RECORD_SIZE, "hero_plants"),
            (11, self.conv.LEVELING_BOSS_ZOMBIE_RECORD_SIZE, "boss_zombies"),
        ):
            truncated_header = _encode_tlv_fields([(tag_id, b"\x01\x00")])
            partial_record = _encode_tlv_fields([
                (tag_id, struct.pack("<I", 1) + b"\x00" * (rec_size - 1)),
            ])
            count_mismatch = _encode_tlv_fields([
                (tag_id, struct.pack("<I", 2) + b"\x00" * rec_size),
            ])
            oversized_count = _encode_tlv_fields([(tag_id, struct.pack("<I", 65537))])

            for bad_blob in (truncated_header, partial_record, count_mismatch, oversized_count):
                with self.assertRaises(self.conv.ConvError):
                    self.conv.parse_leveling(bad_blob)
                save_bytes = _build_v4_envelope(self.conv, [(21, _wrap_tlv_chunk(bad_blob))])
                doc = self.conv.parse_save_file(save_bytes)
                self.assertIn("LEVELING", doc["binary_chunks"])
                self.assertNotIn("leveling", doc["sections"])
                self.assertEqual(self.conv.write_save_file(doc, []), save_bytes)

            with self.assertRaises(self.conv.ConvError):
                self.conv.write_leveling({key: [{}] * 65537}, "leveling")
            with self.assertRaises(self.conv.ConvError):
                self.conv.write_leveling({key: [{}]}, "leveling")
            with self.assertRaises(self.conv.ConvError):
                self.conv.write_leveling({key: "not_a_list"}, "leveling")

        # 2. Tag 9 (hero_skills) invalid byte lengths (expected 32 bytes) and missing fields.
        for bad_len in (0, 4, 31, 33, 64):
            bad_hero_blob = _encode_tlv_fields([(9, b"\x00" * bad_len)])
            with self.assertRaises(self.conv.ConvError):
                self.conv.parse_leveling(bad_hero_blob)
            save_bad_hero = _build_v4_envelope(self.conv, [(21, _wrap_tlv_chunk(bad_hero_blob))])
            doc_bad_hero = self.conv.parse_save_file(save_bad_hero)
            self.assertIn("LEVELING", doc_bad_hero["binary_chunks"])

        with self.assertRaises(self.conv.ConvError):
            self.conv.write_leveling({"hero_skills": {"tactical_energy": 10}}, "leveling")
        with self.assertRaises(self.conv.ConvError):
            self.conv.write_leveling({"hero_skills": []}, "leveling")

        # 3. Out-of-range and wrong-type u8 values for Tag 8 fusion_effect.
        for bad_u8 in (-1, -128, 256, 65535, True, "3", 1.5):
            with self.assertRaises(self.conv.ConvError):
                self.conv.write_leveling(
                    {"fusion_projectiles": [{"proj_id": 1, "fusion_effect": bad_u8}]},
                    "leveling",
                )

        # Valid u8 boundaries (0 and 255) encode and decode cleanly.
        boundary_blob = self.conv.write_leveling(
            {
                "fusion_projectiles": [
                    {"proj_id": 1, "fusion_effect": 0},
                    {"proj_id": 2, "fusion_effect": 255},
                ]
            },
            "leveling",
        )
        parsed_boundary = self.conv.parse_leveling(boundary_blob)
        self.assertEqual(parsed_boundary["fusion_projectiles"][0]["fusion_effect"], 0)
        self.assertEqual(parsed_boundary["fusion_projectiles"][1]["fusion_effect"], 255)

    def test_m6_tags_12_to_15_roundtrip_and_malformed_bounds(self):
        # 1. Full roundtrip with Inferno difficulty (2), FrostplateElite (1) & AdaptiveOverlordBoss (5),
        #    SunShield (3) + SEED_TALLNUT (23) fusion partner, and mIsHeroUltShot projectile.
        leveling_blob = _build_synthetic_leveling_blob(
            fusions=[(0x03E90000, 3, 250, 0)],
            m6_board_state=(2, 1, 450, 620, 180),
            mutant_zombies=[
                (0x03EB0000, 1, 750, 900, 0, 60, 0),
                (0x03EC0001, 5, 0, 0, 120, 0, 2),
            ],
            fusion_partners=[(0x03E90000, 23)],
            hero_projectiles=[(0x03ED0000,)],
        )
        raw_bytes = _build_v4_envelope(self.conv, [
            (1, _build_synthetic_board_chunk(self.conv)),
            (21, _wrap_tlv_chunk(leveling_blob)),
        ])

        doc = self.conv.parse_save_file(raw_bytes)
        self.assertEqual(doc["binary_chunks"], {})
        leveling = doc["sections"]["leveling"]
        self.assertEqual(leveling["m6_board_state"], {
            "difficulty_tier": 2,
            "last_skill_cast_id": 1,
            "skill_combo_timer": 450,
            "command_order_cooldown": 620,
            "overcharge_decay_timer": 180,
        })
        self.assertEqual(leveling["mutant_zombies"], [
            {
                "zombie_id": 0x03EB0000,
                "mutant_type": 1,
                "frostplate_health": 750,
                "frostplate_max_health": 900,
                "ability_timer": 0,
                "stagger_timer": 60,
                "phase": 0,
            },
            {
                "zombie_id": 0x03EC0001,
                "mutant_type": 5,
                "frostplate_health": 0,
                "frostplate_max_health": 0,
                "ability_timer": 120,
                "stagger_timer": 0,
                "phase": 2,
            },
        ])
        self.assertEqual(leveling["fusion_partners"], [
            {"plant_id": 0x03E90000, "partner_seed": 23},
        ])
        self.assertEqual(self.conv.SEED_TYPE[23], "SEED_TALLNUT")
        self.assertEqual(leveling["hero_projectiles"], [
            {"proj_id": 0x03ED0000},
        ])

        # Direct binary decode -> encode roundtrip.
        warnings = []
        self.assertEqual(self.conv.write_save_file(doc, warnings), raw_bytes)
        self.assertEqual(warnings, [])

        # export_document -> import_document -> write_save_file roundtrip.
        exported = self.conv.export_document(doc)
        import_warnings = []
        reimported = self.conv.import_document(exported, import_warnings)
        self.assertEqual(import_warnings, [])
        self.assertEqual(self.conv.write_save_file(reimported, []), raw_bytes)

        # print_info summary includes M6 state and entity counts.
        buf = io.StringIO()
        with contextlib.redirect_stdout(buf):
            self.conv.print_info(doc, len(raw_bytes))
        output = buf.getvalue()
        self.assertIn("Difficulty: Inferno", output)
        self.assertIn("M6 entities: 2 mutants, 1 fusion partners, 1 hero projectiles", output)

        # 2. Malformed Tag 12 (m6_board_state) lengths, missing keys, and out-of-range u32.
        for bad_len in (0, 4, 19, 21, 32):
            bad_m6_blob = _encode_tlv_fields([(12, b"\x00" * bad_len)])
            with self.assertRaises(self.conv.ConvError):
                self.conv.parse_leveling(bad_m6_blob)
            save_bad_m6 = _build_v4_envelope(self.conv, [(21, _wrap_tlv_chunk(bad_m6_blob))])
            doc_bad_m6 = self.conv.parse_save_file(save_bad_m6)
            self.assertIn("LEVELING", doc_bad_m6["binary_chunks"])
            self.assertNotIn("leveling", doc_bad_m6["sections"])
            self.assertEqual(self.conv.write_save_file(doc_bad_m6, []), save_bad_m6)

        with self.assertRaises(self.conv.ConvError):
            self.conv.write_leveling({"m6_board_state": {"difficulty_tier": 2}}, "leveling")
        with self.assertRaises(self.conv.ConvError):
            self.conv.write_leveling({"m6_board_state": []}, "leveling")
        with self.assertRaises(self.conv.ConvError):
            self.conv.write_leveling({
                "m6_board_state": {
                    "difficulty_tier": -1,
                    "last_skill_cast_id": -1,
                    "skill_combo_timer": 0,
                    "command_order_cooldown": 0,
                    "overcharge_decay_timer": 0,
                }
            }, "leveling")

        # 3. Malformed Tags 13, 14, 15 (truncated header, partial record, count mismatch, oversized).
        for tag_id, rec_size, key in (
            (13, self.conv.LEVELING_MUTANT_ZOMBIE_RECORD_SIZE, "mutant_zombies"),
            (14, self.conv.LEVELING_FUSION_PARTNER_RECORD_SIZE, "fusion_partners"),
            (15, self.conv.LEVELING_HERO_PROJ_RECORD_SIZE, "hero_projectiles"),
        ):
            truncated_header = _encode_tlv_fields([(tag_id, b"\x01\x00")])
            partial_record = _encode_tlv_fields([
                (tag_id, struct.pack("<I", 1) + b"\x00" * (rec_size - 1)),
            ])
            count_mismatch = _encode_tlv_fields([
                (tag_id, struct.pack("<I", 2) + b"\x00" * rec_size),
            ])
            oversized_count = _encode_tlv_fields([(tag_id, struct.pack("<I", 65537))])

            for bad_blob in (truncated_header, partial_record, count_mismatch, oversized_count):
                with self.assertRaises(self.conv.ConvError):
                    self.conv.parse_leveling(bad_blob)
                save_bytes = _build_v4_envelope(self.conv, [(21, _wrap_tlv_chunk(bad_blob))])
                doc_bad = self.conv.parse_save_file(save_bytes)
                self.assertIn("LEVELING", doc_bad["binary_chunks"])
                self.assertNotIn("leveling", doc_bad["sections"])
                self.assertEqual(self.conv.write_save_file(doc_bad, []), save_bytes)

            with self.assertRaises(self.conv.ConvError):
                self.conv.write_leveling({key: [{}] * 65537}, "leveling")
            with self.assertRaises(self.conv.ConvError):
                self.conv.write_leveling({key: [{}]}, "leveling")
            with self.assertRaises(self.conv.ConvError):
                self.conv.write_leveling({key: "not_a_list"}, "leveling")

        # Negative / overflow mutant_type rejected by write_leveling.
        for bad_u32 in (-1, 0x100000000, True, "1"):
            with self.assertRaises(self.conv.ConvError):
                self.conv.write_leveling({
                    "mutant_zombies": [{
                        "zombie_id": 1,
                        "mutant_type": bad_u32,
                        "frostplate_health": 0,
                        "frostplate_max_health": 0,
                        "ability_timer": 0,
                        "stagger_timer": 0,
                        "phase": 0,
                    }]
                }, "leveling")

    def test_m7_tag_16_roguelike_roundtrip_and_export_import(self):
        for mask, expected_relic_count in ((0x00001FFE, 12), (0x0000010A, 3)):
            with self.subTest(mask=hex(mask)):
                leveling_blob = _build_synthetic_leveling_blob(
                    m7_roguelike=(mask, 3, 2, 7, 12, 4, 175),
                )
                raw_bytes = _build_v4_envelope(self.conv, [
                    (1, _build_synthetic_board_chunk(self.conv)),
                    (21, _wrap_tlv_chunk(leveling_blob)),
                ])

                doc = self.conv.parse_save_file(raw_bytes)
                self.assertEqual(doc["chunk_order"], ["BOARD_BASE", "LEVELING"])
                self.assertEqual(doc["binary_chunks"], {})
                leveling = doc["sections"]["leveling"]
                self.assertEqual(leveling["m7_roguelike"], {
                    "acquired_relic_mask": mask,
                    "pending_offer_count": 3,
                    "pending_offer_id_0": 2,
                    "pending_offer_id_1": 7,
                    "pending_offer_id_2": 12,
                    "last_draft_flag_wave": 4,
                    "solar_dynamo_sun_accum": 175,
                })

                # Byte-exact parse -> write roundtrip.
                warnings = []
                self.assertEqual(self.conv.write_save_file(doc, warnings), raw_bytes)
                self.assertEqual(warnings, [])

                # Byte-exact export -> import -> write roundtrip with zero warnings.
                exported = self.conv.export_document(doc)
                import_warnings = []
                reimported = self.conv.import_document(exported, import_warnings)
                self.assertEqual(import_warnings, [])
                self.assertEqual(self.conv.write_save_file(reimported, import_warnings), raw_bytes)
                self.assertEqual(import_warnings, [])

                # print_info summarizes relic count, pending offers, wave, and sun accumulator.
                buf = io.StringIO()
                with contextlib.redirect_stdout(buf):
                    self.conv.print_info(doc, len(raw_bytes))
                output = buf.getvalue()
                self.assertIn(f"{expected_relic_count} relics", output)
                self.assertIn("pending offers: 3", output)
                self.assertIn("last draft wave: 4", output)
                self.assertIn("solar accum: 175", output)

    def test_m7_tag_16_backward_compat_and_malformed_bounds(self):
        # 1. Legacy M1-M6 chunk 21 containing Tags 1..15 (without Tag 16) stays compatible & byte-exact.
        m6_blob = _build_synthetic_leveling_blob(
            fusions=[(0x03E90000, 4, 175, 42)],
            fusion_projectiles=[(0x03ED0000, 3)],
            hero_skills=(85, 0, 1450, 2200, 600, 420, 110, 4),
            hero_plants=[(0x03E90000, 1, 780, 45)],
            boss_zombies=[(0x03EC0001, 1, 640, 1)],
            m6_board_state=(2, 1, 450, 620, 180),
            mutant_zombies=[(0x03EB0000, 1, 750, 900, 0, 60, 0)],
            fusion_partners=[(0x03E90000, 23)],
            hero_projectiles=[(0x03ED0000,)],
        )
        m6_bytes = _build_v4_envelope(self.conv, [
            (1, _build_synthetic_board_chunk(self.conv)),
            (21, _wrap_tlv_chunk(m6_blob)),
        ])
        doc = self.conv.parse_save_file(m6_bytes)
        self.assertEqual(doc["binary_chunks"], {})
        self.assertNotIn("m7_roguelike", doc["sections"]["leveling"])
        self.assertEqual(self.conv.write_save_file(doc, []), m6_bytes)

        # 2. Invalid Tag 16 payload lengths raise ConvError in parse_leveling and stay opaque in parse_save_file.
        for bad_len in (0, 4, 24, 27, 29, 32):
            bad_m7_blob = _encode_tlv_fields([(16, b"\x00" * bad_len)])
            with self.assertRaises(self.conv.ConvError):
                self.conv.parse_leveling(bad_m7_blob)
            save_bad = _build_v4_envelope(self.conv, [(21, _wrap_tlv_chunk(bad_m7_blob))])
            doc_bad = self.conv.parse_save_file(save_bad)
            self.assertIn("LEVELING", doc_bad["binary_chunks"])
            self.assertNotIn("leveling", doc_bad["sections"])
            self.assertEqual(self.conv.write_save_file(doc_bad, []), save_bad)

        # 3. write_leveling rejects non-dict, missing any of the 7 keys, and out-of-range/wrong-type values.
        valid_m7 = {
            "acquired_relic_mask": 0x0000010A,
            "pending_offer_count": 3,
            "pending_offer_id_0": 2,
            "pending_offer_id_1": 7,
            "pending_offer_id_2": 12,
            "last_draft_flag_wave": 4,
            "solar_dynamo_sun_accum": 175,
        }
        for bad_obj in ([], "bad", 123, None):
            with self.assertRaises(self.conv.ConvError):
                self.conv.write_leveling({"m7_roguelike": bad_obj}, "leveling")
        for key, _kind in self.conv.LEVELING_M7_ROGUELIKE_FIELDS:
            missing = dict(valid_m7)
            del missing[key]
            with self.assertRaises(self.conv.ConvError):
                self.conv.write_leveling({"m7_roguelike": missing}, "leveling")
        for u32_key in (
            "acquired_relic_mask",
            "pending_offer_count",
            "pending_offer_id_0",
            "pending_offer_id_1",
            "pending_offer_id_2",
        ):
            for bad_u32 in (-1, 0x100000000, True, "1"):
                bad = dict(valid_m7)
                bad[u32_key] = bad_u32
                with self.assertRaises(self.conv.ConvError):
                    self.conv.write_leveling({"m7_roguelike": bad}, "leveling")
        for i32_key in ("last_draft_flag_wave", "solar_dynamo_sun_accum"):
            for bad_i32 in (-0x80000001, 0x80000000, True, "0"):
                bad = dict(valid_m7)
                bad[i32_key] = bad_i32
                with self.assertRaises(self.conv.ConvError):
                    self.conv.write_leveling({"m7_roguelike": bad}, "leveling")

        # 4. import_document warns on unknown keys and rejects non-dict m7_roguelike.
        base_doc = self.conv.export_document(doc)
        bad_doc = dict(base_doc)
        bad_doc["leveling"] = dict(base_doc["leveling"], m7_roguelike=["not", "a", "dict"])
        with self.assertRaises(self.conv.ConvError):
            self.conv.import_document(bad_doc, [])
        warn_doc = dict(base_doc)
        warn_m7 = dict(valid_m7, extra_future_key=1)
        warn_doc["leveling"] = dict(base_doc["leveling"], m7_roguelike=warn_m7)
        import_warnings = []
        self.conv.import_document(warn_doc, import_warnings)
        self.assertTrue(any("extra_future_key" in w for w in import_warnings))

    def test_m7_mutant_types_6_7_tag_13_roundtrip_and_bounds(self):
        leveling_blob = _build_synthetic_leveling_blob(
            mutant_zombies=[
                (0x03EB0000, 1, 750, 900, 0, 60, 0),
                (0x03EC0001, 5, 0, 0, 120, 0, 2),
                (0x03ED0002, 6, 0, 0, 240, 30, 1),  # ShadowPhantomRider
                (0x03EE0003, 7, 0, 0, 310, 45, 2),  # SiegeDemolisher
            ],
        )
        raw_bytes = _build_v4_envelope(self.conv, [
            (1, _build_synthetic_board_chunk(self.conv)),
            (21, _wrap_tlv_chunk(leveling_blob)),
        ])

        doc = self.conv.parse_save_file(raw_bytes)
        self.assertEqual(doc["binary_chunks"], {})
        mutants = doc["sections"]["leveling"]["mutant_zombies"]
        self.assertEqual([m["mutant_type"] for m in mutants], [1, 5, 6, 7])
        self.assertEqual(mutants[2], {
            "zombie_id": 0x03ED0002,
            "mutant_type": 6,
            "frostplate_health": 0,
            "frostplate_max_health": 0,
            "ability_timer": 240,
            "stagger_timer": 30,
            "phase": 1,
        })
        self.assertEqual(mutants[3], {
            "zombie_id": 0x03EE0003,
            "mutant_type": 7,
            "frostplate_health": 0,
            "frostplate_max_health": 0,
            "ability_timer": 310,
            "stagger_timer": 45,
            "phase": 2,
        })

        self.assertEqual(self.conv.write_save_file(doc, []), raw_bytes)
        exported = self.conv.export_document(doc)
        import_warnings = []
        reimported = self.conv.import_document(exported, import_warnings)
        self.assertEqual(import_warnings, [])
        self.assertEqual(self.conv.write_save_file(reimported, []), raw_bytes)

        leveling_h = _read_text(LEVELING_H_PATH)
        mutant_enum = _parse_cpp_enum(leveling_h, "MutantZombieType")
        self.assertEqual(self.conv.LEVELING_MAX_MUTANT_ZOMBIE_TYPE, mutant_enum["Count"] - 1)
        self.assertEqual(mutant_enum["ShadowPhantomRider"], 6)
        self.assertEqual(mutant_enum["SiegeDemolisher"], 7)

        savegame_cpp = _read_text(SAVEGAME_CPP_PATH)
        self.assertRegex(
            savegame_cpp,
            r"static_assert\(\s*LEVELING_MAX_MUTANT_ZOMBIE_TYPE\s*\+\s*1U\s*==\s*"
            r"static_cast<uint32_t>\(LevelingSystem::MutantZombieType::Count\)",
        )

    @unittest.skip("v1.0 feature stripped in v2.0 Step 1 (archived on milestone/v1-prototype-m9.1)")
    def test_m8_apex_tier3_fusions_and_reserved_gap_rejection(self):
        # 1. Tier-3 Apex plant fusions (30..35) & projectiles (13..15) roundtrip byte-for-byte.
        fusions = [(0x03E90000 + i, 30 + i, 100 + i, 50 + i) for i in range(6)]
        fusion_projectiles = [(0x03ED0000 + i, 13 + i) for i in range(3)]
        leveling_blob = _build_synthetic_leveling_blob(
            fusions=fusions,
            fusion_projectiles=fusion_projectiles,
        )
        raw_bytes = _build_v4_envelope(self.conv, [
            (1, _build_synthetic_board_chunk(self.conv)),
            (21, _wrap_tlv_chunk(leveling_blob)),
        ])

        doc = self.conv.parse_save_file(raw_bytes)
        self.assertEqual(doc["binary_chunks"], {})
        leveling = doc["sections"]["leveling"]
        self.assertEqual([r["fusion_type"] for r in leveling["fusions"]], list(range(30, 36)))
        self.assertEqual(
            [r["fusion_effect"] for r in leveling["fusion_projectiles"]],
            [13, 14, 15],
        )
        self.assertEqual(self.conv.write_save_file(doc, []), raw_bytes)

        exported = self.conv.export_document(doc)
        import_warnings = []
        reimported = self.conv.import_document(exported, import_warnings)
        self.assertEqual(import_warnings, [])
        self.assertEqual(self.conv.write_save_file(reimported, []), raw_bytes)

        # 2. Reserved split-variant gap (22..29) and invalid IDs (0, 36, -1) MUST be rejected.
        for bad_ft in [0, -1, 22, 23, 24, 25, 26, 27, 28, 29, 36, 99]:
            with self.subTest(bad_fusion_type=bad_ft):
                bad_blob = _build_synthetic_leveling_blob(fusions=[(0x03E90000, bad_ft, 0, 0)])
                with self.assertRaises(self.conv.ConvError):
                    self.conv.parse_leveling(bad_blob)
                save_bad = _build_v4_envelope(self.conv, [(21, _wrap_tlv_chunk(bad_blob))])
                doc_bad = self.conv.parse_save_file(save_bad)
                self.assertIn("LEVELING", doc_bad["binary_chunks"])
                self.assertEqual(self.conv.write_save_file(doc_bad, []), save_bad)

                with self.assertRaises(self.conv.ConvError):
                    self.conv.write_leveling(
                        {
                            "fusions": [{
                                "plant_id": 0x03E90000,
                                "fusion_type": bad_ft,
                                "fusion_counter": 0,
                                "fusion_damage_accum": 0,
                            }]
                        },
                        "leveling",
                    )

        # 3. Verify SaveGame.cpp validates Tag 7 with LevelingSystem::IsValidFusionType.
        savegame_cpp = _strip_cpp_comments(_read_text(SAVEGAME_CPP_PATH))
        self.assertIn("LevelingSystem::IsValidFusionType(", savegame_cpp)

    def test_m8_tag_17_plant_specs_roundtrip_and_bounds(self):
        # Exact 8B LE record: <IBBH (plant_id, spec_branch, reserved, respec_cd)
        self.assertEqual(struct.calcsize("<IBBH"), 8)
        leveling_blob = _build_synthetic_leveling_blob(
            plant_specs=[
                (0x03E90000, 1, 0, 0),
                (0x03EA0001, 2, 0, 500),
                (0x03EB0002, 0, 0, 5000),
            ],
        )
        raw_bytes = _build_v4_envelope(self.conv, [
            (1, _build_synthetic_board_chunk(self.conv)),
            (21, _wrap_tlv_chunk(leveling_blob)),
        ])

        doc = self.conv.parse_save_file(raw_bytes)
        self.assertEqual(doc["binary_chunks"], {})
        specs = doc["sections"]["leveling"]["plant_specs"]
        self.assertEqual(specs, [
            {"plant_id": 0x03E90000, "spec_branch": 1, "reserved": 0, "respec_cd": 0},
            {"plant_id": 0x03EA0001, "spec_branch": 2, "reserved": 0, "respec_cd": 500},
            {"plant_id": 0x03EB0002, "spec_branch": 0, "reserved": 0, "respec_cd": 5000},
        ])
        self.assertEqual(self.conv.write_save_file(doc, []), raw_bytes)

        exported = self.conv.export_document(doc)
        import_warnings = []
        reimported = self.conv.import_document(exported, import_warnings)
        self.assertEqual(import_warnings, [])
        self.assertEqual(self.conv.write_save_file(reimported, []), raw_bytes)

        buf = io.StringIO()
        with contextlib.redirect_stdout(buf):
            self.conv.print_info(doc, len(raw_bytes))
        self.assertIn("M8 plant specs: 3 plants", buf.getvalue())

        # Malformed Tag 17 payloads fail cleanly and remain binary-preserved.
        for bad_blob in (
            _encode_tlv_fields([(17, b"\x01\x00")]),
            _encode_tlv_fields([(17, struct.pack("<I", 1) + b"\x00" * 7)]),
            _encode_tlv_fields([(17, struct.pack("<I", 2) + b"\x00" * 8)]),
            _encode_tlv_fields([(17, struct.pack("<I", 65537))]),
        ):
            with self.assertRaises(self.conv.ConvError):
                self.conv.parse_leveling(bad_blob)
            save_bad = _build_v4_envelope(self.conv, [(21, _wrap_tlv_chunk(bad_blob))])
            doc_bad = self.conv.parse_save_file(save_bad)
            self.assertIn("LEVELING", doc_bad["binary_chunks"])
            self.assertEqual(self.conv.write_save_file(doc_bad, []), save_bad)

        # Out-of-range u16 respec_cd & u8 spec_branch rejected in write_leveling.
        for bad_cd in (-1, 65536, True, "500"):
            with self.assertRaises(self.conv.ConvError):
                self.conv.write_leveling({
                    "plant_specs": [{
                        "plant_id": 1, "spec_branch": 1, "reserved": 0, "respec_cd": bad_cd
                    }]
                }, "leveling")
        for bad_branch in (-1, 256, True, "1"):
            with self.assertRaises(self.conv.ConvError):
                self.conv.write_leveling({
                    "plant_specs": [{
                        "plant_id": 1, "spec_branch": bad_branch, "reserved": 0, "respec_cd": 0
                    }]
                }, "leveling")

    def test_m8_tag_18_boss_raid_state_roundtrip_and_bounds(self):
        # Exact 48B LE: <IBBBBiiiiiiiiii
        self.assertEqual(struct.calcsize("<IBBBBiiiiiiiiii"), 48)
        raid_tuple = (1, 2, 0x05, 0, 0, 450, 12000, 800, 1500, 3, 250000, 0, 0, 0, 0)
        leveling_blob = _build_synthetic_leveling_blob(boss_raid_state=raid_tuple)
        raw_bytes = _build_v4_envelope(self.conv, [
            (1, _build_synthetic_board_chunk(self.conv)),
            (21, _wrap_tlv_chunk(leveling_blob)),
        ])

        doc = self.conv.parse_save_file(raw_bytes)
        self.assertEqual(doc["binary_chunks"], {})
        raid = doc["sections"]["leveling"]["boss_raid_state"]
        self.assertEqual(raid, {
            "raid_active": 1,
            "raid_phase": 2,
            "raid_flags": 0x05,
            "reserved_0": 0,
            "reserved_1": 0,
            "exposed_timer": 450,
            "enrage_timer": 12000,
            "slam_cooldown": 800,
            "summon_cooldown": 1500,
            "phase_break_count": 3,
            "boss_max_hp_cap": 250000,
            "reserved_2": 0,
            "reserved_3": 0,
            "reserved_4": 0,
            "reserved_5": 0,
        })
        self.assertEqual(self.conv.write_save_file(doc, []), raw_bytes)

        exported = self.conv.export_document(doc)
        import_warnings = []
        reimported = self.conv.import_document(exported, import_warnings)
        self.assertEqual(import_warnings, [])
        self.assertEqual(self.conv.write_save_file(reimported, []), raw_bytes)

        buf = io.StringIO()
        with contextlib.redirect_stdout(buf):
            self.conv.print_info(doc, len(raw_bytes))
        self.assertIn("M8 boss raid: active=1  phase=2  breaks=3", buf.getvalue())

        # Invalid payload lengths rejected cleanly.
        for bad_len in (0, 4, 47, 49, 64):
            bad_blob = _encode_tlv_fields([(18, b"\x00" * bad_len)])
            with self.assertRaises(self.conv.ConvError):
                self.conv.parse_leveling(bad_blob)
            save_bad = _build_v4_envelope(self.conv, [(21, _wrap_tlv_chunk(bad_blob))])
            doc_bad = self.conv.parse_save_file(save_bad)
            self.assertIn("LEVELING", doc_bad["binary_chunks"])
            self.assertEqual(self.conv.write_save_file(doc_bad, []), save_bad)

        # Missing keys / non-dict rejected in write_leveling; unknown keys warned in import_document.
        with self.assertRaises(self.conv.ConvError):
            self.conv.write_leveling({"boss_raid_state": []}, "leveling")
        for key, _kind in self.conv.LEVELING_BOSS_RAID_STATE_FIELDS:
            missing = dict(raid)
            del missing[key]
            with self.assertRaises(self.conv.ConvError):
                self.conv.write_leveling({"boss_raid_state": missing}, "leveling")

        warn_doc = dict(exported)
        warn_doc["leveling"] = dict(exported["leveling"], boss_raid_state=dict(raid, future_raid_field=1))
        ws = []
        self.conv.import_document(warn_doc, ws)
        self.assertTrue(any("future_raid_field" in w for w in ws))

    def test_m8_tag_19_zen_defense_state_roundtrip_and_bounds(self):
        # Exact 24B header LE: <BBBBBBBBIIII + u32 pot_count + pot_count * 4B
        self.assertEqual(struct.calcsize("<BBBBBBBBIIII"), 24)
        for pots in ([], [101, 202, 303], list(range(1, 201))):
            with self.subTest(pot_count=len(pots)):
                header = (1, 3, 2, 4, 25, 1, 100, 12, 0x00000105, 0, 0, 0)
                leveling_blob = _build_synthetic_leveling_blob(zen_defense_state=(header, pots))
                raw_bytes = _build_v4_envelope(self.conv, [
                    (1, _build_synthetic_board_chunk(self.conv)),
                    (21, _wrap_tlv_chunk(leveling_blob)),
                ])

                doc = self.conv.parse_save_file(raw_bytes)
                self.assertEqual(doc["binary_chunks"], {})
                zen = doc["sections"]["leveling"]["zen_defense_state"]
                self.assertEqual(zen["pot_ids"], pots)
                self.assertEqual(zen["garden_defense_active"], 1)
                self.assertEqual(zen["garden_defense_wave"], 3)
                self.assertEqual(zen["trophy_earned_run_mask"], 0x00000105)
                self.assertEqual(self.conv.write_save_file(doc, []), raw_bytes)

                exported = self.conv.export_document(doc)
                import_warnings = []
                reimported = self.conv.import_document(exported, import_warnings)
                self.assertEqual(import_warnings, [])
                self.assertEqual(self.conv.write_save_file(reimported, []), raw_bytes)

                buf = io.StringIO()
                with contextlib.redirect_stdout(buf):
                    self.conv.print_info(doc, len(raw_bytes))
                self.assertIn(f"M8 zen defense: active=1  wave=3  pots={len(pots)}", buf.getvalue())

        # Truncated, mismatched, and oversized pot_count (> 200) rejected cleanly.
        valid_hdr = struct.pack("<BBBBBBBBIIII", 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0)
        for bad_payload in (
            b"\x00" * 23,
            valid_hdr + b"\x00\x00\x00",
            valid_hdr + struct.pack("<I", 2) + struct.pack("<I", 99),
            valid_hdr + struct.pack("<I", 201) + b"\x00" * (201 * 4),
        ):
            bad_blob = _encode_tlv_fields([(19, bad_payload)])
            with self.assertRaises(self.conv.ConvError):
                self.conv.parse_leveling(bad_blob)
            save_bad = _build_v4_envelope(self.conv, [(21, _wrap_tlv_chunk(bad_blob))])
            doc_bad = self.conv.parse_save_file(save_bad)
            self.assertIn("LEVELING", doc_bad["binary_chunks"])
            self.assertEqual(self.conv.write_save_file(doc_bad, []), save_bad)

        valid_zen = {
            "garden_defense_active": 1, "garden_defense_wave": 1, "garden_defense_diff": 0,
            "harmony_tier": 1, "starting_en_bonus": 10, "blessing_avail": 1,
            "starting_sun_bonus": 50, "resonance_hp_pct": 5, "trophy_earned_run_mask": 1,
            "reserved_0": 0, "reserved_1": 0, "reserved_2": 0, "pot_ids": [1, 2],
        }
        over_zen = dict(valid_zen, pot_ids=list(range(201)))
        with self.assertRaises(self.conv.ConvError):
            self.conv.write_leveling({"zen_defense_state": over_zen}, "leveling")
        missing_pots = dict(valid_zen)
        del missing_pots["pot_ids"]
        with self.assertRaises(self.conv.ConvError):
            self.conv.write_leveling({"zen_defense_state": missing_pots}, "leveling")

    def test_v2_tags_20_to_26_roundtrip_bounds_and_migration(self):
        # 1. Exact record byte layouts for v2.0 Tags 20..26.
        self.assertEqual(struct.calcsize("<i"), 4)   # Tag 20: ladder_cooldown_cs
        self.assertEqual(struct.calcsize("<IB"), 5)  # Tag 21/23: fusion / zombie level
        self.assertEqual(struct.calcsize("<Ii"), 8)  # Tag 22/24/25/26: volley / frost / immunes

        leveling_blob = _build_synthetic_leveling_blob(
            ladder_cooldown_cs=1234,
            v2_plant_fusions=[
                (0x03E90000, 40),
                (0x03EA0001, 41),
                (0x03EB0002, 42),
                (0x03EC0003, 43),
                (0x03ED0004, 44),
                (0x03EE0005, 45),
                (0x03EF0006, 46),
            ],
            v2_plant_volley_counters=[
                (0x03E90000, 6),
                (0x03EB0002, 2),
                (0x03ED0004, 4),
            ],
            v2_zombie_levels=[
                (0x03F00000, 1),
                (0x03F10001, 2),
                (0x03F20002, 3),
                (0x03F30003, 4),
                (0x03F40004, 5),
            ],
            v2_zombie_frost_buildup=[
                (0x03F10001, 45),
                (0x03F40004, 90),
            ],
            v2_zombie_frost_immune=[
                (0x03F20002, 600),
            ],
            v2_zombie_butter_immune=[
                (0x03F30003, 550),
            ],
        )
        raw_bytes = _build_v4_envelope(self.conv, [
            (1, _build_synthetic_board_chunk(self.conv)),
            (21, _wrap_tlv_chunk(leveling_blob)),
        ])

        doc = self.conv.parse_save_file(raw_bytes)
        self.assertEqual(doc["binary_chunks"], {})
        leveling = doc["sections"]["leveling"]
        self.assertEqual(leveling["ladder_cooldown_cs"], 1234)
        self.assertEqual(
            [r["fusion_type"] for r in leveling["v2_plant_fusions"]],
            [40, 41, 42, 43, 44, 45, 46],
        )
        self.assertEqual(leveling["v2_plant_volley_counters"], [
            {"plant_id": 0x03E90000, "volley_counter": 6},
            {"plant_id": 0x03EB0002, "volley_counter": 2},
            {"plant_id": 0x03ED0004, "volley_counter": 4},
        ])
        self.assertEqual(
            [r["zombie_level"] for r in leveling["v2_zombie_levels"]],
            [1, 2, 3, 4, 5],
        )
        self.assertEqual(leveling["v2_zombie_frost_buildup"], [
            {"zombie_id": 0x03F10001, "frost_buildup": 45},
            {"zombie_id": 0x03F40004, "frost_buildup": 90},
        ])
        self.assertEqual(leveling["v2_zombie_frost_immune"], [
            {"zombie_id": 0x03F20002, "frost_freeze_immune_timer": 600},
        ])
        self.assertEqual(leveling["v2_zombie_butter_immune"], [
            {"zombie_id": 0x03F30003, "butter_stun_immune_timer": 550},
        ])

        # Byte-exact parse -> write and export -> import -> write roundtrips.
        warnings = []
        self.assertEqual(self.conv.write_save_file(doc, warnings), raw_bytes)
        self.assertEqual(warnings, [])
        exported = self.conv.export_document(doc)
        import_warnings = []
        reimported = self.conv.import_document(exported, import_warnings)
        self.assertEqual(import_warnings, [])
        self.assertEqual(self.conv.write_save_file(reimported, []), raw_bytes)

        buf = io.StringIO()
        with contextlib.redirect_stdout(buf):
            self.conv.print_info(doc, len(raw_bytes))
        info_out = buf.getvalue()
        self.assertIn("v2.0 ladder cooldown: 1234 cs", info_out)
        self.assertIn("v2.0 fusions: 7", info_out)
        self.assertIn("v2.0 state: 3 volley counters, 5 zombie levels, 2 frost buildups, 1 frost immunes, 1 butter immunes", info_out)

        # 2. Boundary & malformed payload validation for Tag 20 (ladder_cooldown_cs).
        for valid_cd in (0, 1500):
            cd_blob = self.conv.write_leveling({"ladder_cooldown_cs": valid_cd}, "leveling")
            self.assertEqual(self.conv.parse_leveling(cd_blob)["ladder_cooldown_cs"], valid_cd)
        for bad_cd in (-1, 1501, 9999, True, "50"):
            with self.assertRaises(self.conv.ConvError):
                self.conv.write_leveling({"ladder_cooldown_cs": bad_cd}, "leveling")
        for bad_len in (0, 2, 3, 5, 8):
            bad_blob = _encode_tlv_fields([(20, b"\x00" * bad_len)])
            with self.assertRaises(self.conv.ConvError):
                self.conv.parse_leveling(bad_blob)
            save_bad = _build_v4_envelope(self.conv, [(21, _wrap_tlv_chunk(bad_blob))])
            doc_bad = self.conv.parse_save_file(save_bad)
            self.assertIn("LEVELING", doc_bad["binary_chunks"])
            self.assertEqual(self.conv.write_save_file(doc_bad, []), save_bad)

        # 3. Tag 21 (v2_plant_fusions): allow 0 and 40..46; reject obsolete v1 1..35, reserved 36..39, and 47+.
        zero_blob = self.conv.write_leveling(
            {"v2_plant_fusions": [{"plant_id": 1, "fusion_type": 0}]}, "leveling"
        )
        self.assertEqual(self.conv.parse_leveling(zero_blob)["v2_plant_fusions"][0]["fusion_type"], 0)
        for bad_ft in [1, 13, 14, 21, 22, 29, 30, 35, 36, 39, 47, 99, -1, 256, True]:
            with self.subTest(bad_v2_fusion=bad_ft):
                with self.assertRaises(self.conv.ConvError):
                    self.conv.write_leveling(
                        {"v2_plant_fusions": [{"plant_id": 1, "fusion_type": bad_ft}]},
                        "leveling",
                    )
                if isinstance(bad_ft, int) and not isinstance(bad_ft, bool) and 0 <= bad_ft <= 255:
                    bad_blob = _build_synthetic_leveling_blob(v2_plant_fusions=[(1, bad_ft)])
                    with self.assertRaises(self.conv.ConvError):
                        self.conv.parse_leveling(bad_blob)

        # 4. Tag 23 (v2_zombie_levels): strictly 1..5.
        for bad_lv in (0, 6, 255, -1, True, "3"):
            with self.assertRaises(self.conv.ConvError):
                self.conv.write_leveling(
                    {"v2_zombie_levels": [{"zombie_id": 1, "zombie_level": bad_lv}]},
                    "leveling",
                )
        for raw_bad_lv in (0, 6, 99):
            bad_blob = _build_synthetic_leveling_blob(v2_zombie_levels=[(1, raw_bad_lv)])
            with self.assertRaises(self.conv.ConvError):
                self.conv.parse_leveling(bad_blob)

        # 5. Truncated / mismatched / oversized list guards across Tags 21..26.
        for tag_id, rec_size in (
            (21, self.conv.LEVELING_V2_PLANT_FUSION_RECORD_SIZE),
            (22, self.conv.LEVELING_V2_PLANT_VOLLEY_RECORD_SIZE),
            (23, self.conv.LEVELING_V2_ZOMBIE_LEVEL_RECORD_SIZE),
            (24, self.conv.LEVELING_V2_ZOMBIE_FROST_BUILDUP_RECORD_SIZE),
            (25, self.conv.LEVELING_V2_ZOMBIE_FROST_IMMUNE_RECORD_SIZE),
            (26, self.conv.LEVELING_V2_ZOMBIE_BUTTER_IMMUNE_RECORD_SIZE),
        ):
            for bad_blob in (
                _encode_tlv_fields([(tag_id, b"\x01\x00")]),
                _encode_tlv_fields([(tag_id, struct.pack("<I", 1) + b"\x00" * (rec_size - 1))]),
                _encode_tlv_fields([(tag_id, struct.pack("<I", 2) + b"\x00" * rec_size)]),
                _encode_tlv_fields([(tag_id, struct.pack("<I", 65537))]),
            ):
                with self.assertRaises(self.conv.ConvError):
                    self.conv.parse_leveling(bad_blob)
                save_bad = _build_v4_envelope(self.conv, [(21, _wrap_tlv_chunk(bad_blob))])
                doc_bad = self.conv.parse_save_file(save_bad)
                self.assertIn("LEVELING", doc_bad["binary_chunks"])
                self.assertEqual(self.conv.write_save_file(doc_bad, []), save_bad)

        # 6. Verify SaveGame.cpp safely migrates obsolete v1 fusion IDs (1..35) to FUSION_NONE in both Tag 7 and Tag 21.
        savegame_cpp = _read_text(SAVEGAME_CPP_PATH)
        apply_body = _extract_cpp_function_body(
            savegame_cpp, r"static\s+bool\s+ApplyLevelingTagV4\s*\("
        )
        migration_pattern = (
            r"aPlant->mFusionType\s*=\s*\(LevelingSystem::IsValidFusionType\(aFusion\)\s*&&\s*"
            r"LevelingSystem::IsV2Fusion\(aFusion\)\)\s*\?\s*aFusion\s*:\s*LevelingSystem::FUSION_NONE\s*;"
        )
        self.assertEqual(len(re.findall(migration_pattern, apply_body)), 2)

        # 7. Legacy Tag 7 still accepts v1 IDs 1..21, 30..35, and now accepts v2 IDs 40..46 while rejecting gaps 22..29 / 36..39.
        for valid_ft in (1, 13, 14, 21, 30, 35, 40, 44, 45, 46):
            ok_blob = _build_synthetic_leveling_blob(fusions=[(1, valid_ft, 0, 0)])
            self.assertEqual(self.conv.parse_leveling(ok_blob)["fusions"][0]["fusion_type"], valid_ft)
        for gap_ft in (0, 22, 29, 36, 39, 47):
            gap_blob = _build_synthetic_leveling_blob(fusions=[(1, gap_ft, 0, 0)])
            with self.assertRaises(self.conv.ConvError):
                self.conv.parse_leveling(gap_blob)

    @unittest.skip("v1.0 feature stripped in v2.0 Step 1 (archived on milestone/v1-prototype-m9.1)")
    def test_m8_playerinfo_uext_garden_meta_tag_5_and_reset_guards(self):
        # 1. Exact 20B LE wire layout for PlayerInfo UEXT_FIELD_GARDEN_META = 5.
        self.assertEqual(struct.calcsize("<BBHIIiI"), 20)
        playerinfo_cpp = _read_text(PLAYERINFO_CPP_PATH)
        self.assertRegex(playerinfo_cpp, r"\bUEXT_FIELD_GARDEN_META\s*=\s*5U\b")
        self.assertRegex(playerinfo_cpp, r"\bUSER_EXT_GARDEN_META_SIZE\s*=\s*20U\b")
        self.assertRegex(playerinfo_cpp, r"\bUSER_EXT_MAX_GARDEN_DEFENSE_TIER\s*=\s*3U\b")

        load_body = _extract_cpp_function_body(playerinfo_cpp, r"\bvoid\s+PlayerInfo::LoadExtDetails\s*\(\s*\)")
        save_body = _extract_cpp_function_body(playerinfo_cpp, r"\bvoid\s+PlayerInfo::SaveExtDetails\s*\(\s*\)")
        for field_name in (
            "mZenResonanceEnabled",
            "mGardenDefenseBestTier",
            "mGardenDefenseTrophyMask",
            "mGardenDefenseTotalClears",
            "mGardenDefenseDailyCount",
            "mGardenDefenseLastDayStamp",
            "mGardenDefenseBestScore",
        ):
            self.assertIn(field_name, load_body, f"Missing {field_name} in LoadExtDetails")
            self.assertIn(field_name, save_body, f"Missing {field_name} in SaveExtDetails")
        self.assertIn("case UEXT_FIELD_GARDEN_META:", load_body)
        self.assertIn("aFieldSize != USER_EXT_GARDEN_META_SIZE", load_body)
        self.assertIn("AppendU32LE(aPayload, UEXT_FIELD_GARDEN_META)", save_body)
        self.assertIn("AppendU32LE(aPayload, USER_EXT_GARDEN_META_SIZE)", save_body)
        self.assertIn("AppendU16LE(aPayload, mGardenDefenseTrophyMask)", save_body)
        self.assertIn("ReadU16LE(aPayload, aFieldEnd, aFieldPos, aTrophyMask)", load_body)

        # 2. SaveGame.cpp ResetBoardLevelingState & ShouldWriteLevelingChunkV4 M8 guards.
        savegame_cpp = _read_text(SAVEGAME_CPP_PATH)
        reset_body = _extract_cpp_function_body(
            savegame_cpp, r"\bstatic\s+void\s+ResetBoardLevelingState\s*\(\s*Board\*\s+theBoard\s*\)"
        )
        for token in (
            "theBoard->mM8BossRaid = LevelingSystem::M8BossRaidState{};",
            "theBoard->mM8ZenDefense = LevelingSystem::M8ZenDefenseState{};",
            "theBoard->mZenResonanceTier = 0;",
            "aPlant->mSpecBranch = LevelingSystem::PlantSpecBranch::None;",
            "aPlant->mSpecRespecCooldown = 0;",
        ):
            self.assertIn(token, reset_body)

        has_raid_body = _extract_cpp_function_body(
            savegame_cpp, r"\bstatic\s+bool\s+HasNonDefaultM8BossRaidV4\s*\(\s*const\s+Board\*\s+theBoard\s*\)"
        )
        self.assertIn("mRaidActive != 0U ||", has_raid_body)
        self.assertIn("mRaidPhase != 0U", has_raid_body)
        self.assertIn("mExposedTimer != 0", has_raid_body)
        self.assertIn("mBossMaxHpCap != 0", has_raid_body)

        should_write_body = _extract_cpp_function_body(
            savegame_cpp, r"\bstatic\s+bool\s+ShouldWriteLevelingChunkV4\s*\(\s*Board\*\s+theBoard\s*\)"
        )
        self.assertIn("HasNonDefaultM8BossRaidV4(theBoard)", should_write_body)
        self.assertIn("HasNonDefaultM8ZenDefenseV4(theBoard)", should_write_body)
        self.assertIn("aPlant->mSpecBranch != LevelingSystem::PlantSpecBranch::None", should_write_body)


class TestCleanRoomAndLicenseHeaders(unittest.TestCase):
    def test_spdx_lgpl_headers_present(self):
        required_files = [
            LEVELING_H_PATH,
            LEVELING_CPP_PATH,
            LEVELING_VFX_H_PATH,
            LEVELING_VFX_CPP_PATH,
            FUSION_RIG_H_PATH,
            FUSION_RIG_CPP_PATH,
            FALLBACK_FONT_H_PATH,
            FALLBACK_FONT_CPP_PATH,
            __file__,
        ]
        for path in required_files:
            with self.subTest(path=os.path.relpath(path, REPO_ROOT)):
                self.assertTrue(os.path.isfile(path), f"Missing expected source file: {path}")
                header = _read_text(path)[:1024]
                self.assertIn("SPDX-License-Identifier: LGPL-3.0-or-later", header)

    def test_leveling_vfx_never_calls_gameplay_rng(self):
        for path in (LEVELING_VFX_H_PATH, LEVELING_VFX_CPP_PATH, FUSION_RIG_H_PATH, FUSION_RIG_CPP_PATH):
            with self.subTest(path=os.path.relpath(path, REPO_ROOT)):
                stripped = _strip_cpp_comments(_read_text(path))
                self.assertNotRegex(stripped, r"\bSexy::Rand\b")
                self.assertNotRegex(stripped, r"\bMTRand\b")
                self.assertNotRegex(stripped, r"\bstd::rand\b")
                self.assertNotRegex(stripped, r"\bsrand\s*\(")
                self.assertNotRegex(stripped, r"(?<![A-Za-z0-9_:])Rand\s*\(")

    @unittest.skip("v1.0 feature stripped in v2.0 Step 1 (archived on milestone/v1-prototype-m9.1)")
    def test_m7_roguelike_demo_and_rng_guards(self):
        # Pure helpers, VFX, animation rigs, and .v4 serialization must never use RNG or wall-clock APIs.
        for path in (SAVEGAME_CPP_PATH, LEVELING_CPP_PATH, LEVELING_VFX_CPP_PATH, FUSION_RIG_CPP_PATH):
            with self.subTest(path=os.path.relpath(path, REPO_ROOT)):
                stripped = _strip_cpp_comments(_read_text(path))
                self.assertNotRegex(stripped, r"\bSexy::Rand\b")
                self.assertNotRegex(stripped, r"\bMTRand\b")
                self.assertNotRegex(stripped, r"\bstd::rand\b")
                self.assertNotRegex(stripped, r"\bsrand\s*\(")
                self.assertNotRegex(stripped, r"\b(?:std::)?mt19937\b")
                self.assertNotRegex(stripped, r"\b(?:std::)?random_device\b")
                self.assertNotRegex(stripped, r"\bSDL_GetTicks\b")
                self.assertNotRegex(stripped, r"\btime\s*\(")

        # SaveGame.cpp M7 persistence, sanitization, reset, and live synergy recompute contracts.
        savegame_cpp = _strip_cpp_comments(_read_text(SAVEGAME_CPP_PATH))
        self.assertIn("LEVELING_FIELD_M7_ROGUELIKE", savegame_cpp)
        self.assertIn("HasNonDefaultM7RoguelikeV4", savegame_cpp)
        self.assertIn("LevelingSystem::RELIC_VALID_MASK", savegame_cpp)
        self.assertIn("LevelingSystem::MAX_ROGUELIKE_RELIC_ID", savegame_cpp)
        self.assertIn("mRoguelikeDraftOpen = false", savegame_cpp)
        self.assertIn("theBoard->RecomputeSynergyBonds();", savegame_cpp)


class TestM7SupervisorBlockerRegressions(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.constenums_h = _read_text(CONSTENUMS_H_PATH)
        cls.leveling_cpp = _read_text(LEVELING_CPP_PATH)
        cls.challenge_cpp = _read_text(CHALLENGE_CPP_PATH)
        cls.board_cpp = _read_text(BOARD_CPP_PATH)
        cls.lawnapp_cpp = _read_text(LAWNAPP_CPP_PATH)
        cls.zombie_cpp = _read_text(ZOMBIE_CPP_PATH)
        cls.foley_h = _read_text(PVZP_FOLEY_H_PATH)
        cls.foley_cpp = _read_text(PVZP_FOLEY_CPP_PATH)

    def test_mode_exclusion_matrix_parity(self):
        mode_enums = _parse_cpp_enum(self.constenums_h, "GameMode")
        excluded_all_leveling = {
            "GAMEMODE_CHALLENGE_SLOT_MACHINE",
            "GAMEMODE_CHALLENGE_SHOVEL",
            "GAMEMODE_CHALLENGE_SQUIRREL",
            "GAMEMODE_CHALLENGE_ICE",
        }
        excluded_plant_leveling = {"GAMEMODE_CHALLENGE_SEEING_STARS"}
        for mode_name in excluded_all_leveling | excluded_plant_leveling:
            self.assertIn(mode_name, mode_enums, f"Missing {mode_name} in ConstEnums.h")

        all_fn_body = _extract_cpp_function_body(
            self.leveling_cpp, r"\bbool\s+IsLevelingAllowedInGameMode\s*\(\s*GameMode\s+theMode\s*\)"
        )
        all_false_cases = _extract_switch_return_false_cases(all_fn_body, "theMode")
        self.assertTrue(
            excluded_all_leveling.issubset(all_false_cases),
            f"Missing excluded modes in IsLevelingAllowedInGameMode: "
            f"{sorted(excluded_all_leveling - all_false_cases)}",
        )

        plant_fn_body = _extract_cpp_function_body(
            self.leveling_cpp,
            r"\bbool\s+IsPlantLevelingAllowedInGameMode\s*\(\s*GameMode\s+theMode\s*\)",
        )
        self.assertRegex(
            plant_fn_body,
            r"if\s*\(\s*!IsLevelingAllowedInGameMode\s*\(\s*theMode\s*\)\s*\)\s*return\s+false\s*;",
        )
        plant_false_cases = _extract_switch_return_false_cases(plant_fn_body, "theMode")
        self.assertTrue(
            excluded_plant_leveling.issubset(plant_false_cases),
            f"Missing excluded modes in IsPlantLevelingAllowedInGameMode: "
            f"{sorted(excluded_plant_leveling - plant_false_cases)}",
        )

    @unittest.skip("v1.0 feature stripped in v2.0 Step 1 (archived on milestone/v1-prototype-m9.1)")
    def test_challenge_spawn_level_award_boss_safe_sweep(self):
        fn_body = _extract_cpp_function_body(
            self.challenge_cpp,
            r"\bvoid\s+Challenge::SpawnLevelAward\s*\(\s*int\s+theGridX\s*,\s*int\s+theGridY\s*\)",
        )
        self.assertNotIn("TakeDamage(1800", fn_body)
        self.assertNotRegex(fn_body, r"\bTakeDamage\s*\(\s*1800\b")
        sweep_match = re.search(
            r"if\s*\(\s*!aZombie->IsDeadOrDying\s*\(\s*\)\s*\)\s*\{(.*?)\}",
            fn_body,
            flags=re.DOTALL,
        )
        self.assertIsNotNone(sweep_match, "Missing !aZombie->IsDeadOrDying() sweep block")
        sweep_body = sweep_match.group(1)
        self.assertRegex(sweep_body, r"\baZombie->mMutantFrostplateHealth\s*=\s*0\s*;")
        self.assertRegex(sweep_body, r"\baZombie->mOverlordDeathTriggered\s*=\s*true\s*;")
        self.assertRegex(sweep_body, r"\baZombie->DieNoLoot\s*\(\s*\)\s*;")

    @unittest.skip("v1.0 feature stripped in v2.0 Step 1 (archived on milestone/v1-prototype-m9.1)")
    def test_f1_codex_four_tabs_and_m7_guide(self):
        board_stripped = _strip_cpp_comments(self.board_cpp)
        self.assertRegex(board_stripped, r"\bconstexpr\s+int\s+kCodexTabCount\s*=\s*4\s*;")

        title_body = _extract_cpp_function_body(
            self.leveling_cpp, r"\bstd::string\s+GetCodexTitle\s*\(\s*int\s+theTab\s*\)"
        )
        tab_label_body = _extract_cpp_function_body(
            self.leveling_cpp, r"\bstd::string\s+GetCodexTabLabel\s*\(\s*int\s+theTab\s*\)"
        )
        self.assertRegex(title_body, r"\bif\s*\(\s*theTab\s*==\s*3\s*\)")
        self.assertRegex(tab_label_body, r"\bif\s*\(\s*theTab\s*==\s*3\s*\)")

        # Verify Board.cpp clamps active tab to kCodexTabCount - 1 (0..3) and routes tab 3 into the else branch.
        clamp_pos = board_stripped.find("const int aActiveTab = std::clamp(mCodexTab, 0, kCodexTabCount - 1);")
        self.assertNotEqual(clamp_pos, -1, "Missing aActiveTab clamp in Board.cpp")
        tab0_pos = board_stripped.find("if (aActiveTab == 0)", clamp_pos)
        tab1_pos = board_stripped.find("else if (aActiveTab == 1)", tab0_pos)
        tab2_pos = board_stripped.find("else if (aActiveTab == 2)", tab1_pos)
        self.assertTrue(0 < tab0_pos < tab1_pos < tab2_pos, "Missing Codex tabs 0/1/2 chain")

        tab3_marker = "const int aOwnedCount = LevelingSystem::CountAcquiredRelics(mM7.mAcquiredRelicMask);"
        tab3_pos = board_stripped.find(tab3_marker, tab2_pos)
        self.assertNotEqual(tab3_pos, -1, "Missing Tab 3 M7 relic/synergy branch in Board.cpp")
        before_tab3 = board_stripped[tab2_pos:tab3_pos]
        self.assertRegex(before_tab3, r"\belse\s*\{\s*$")
        codex_end = board_stripped.find("void Board::TriggerQuickWin()", tab3_pos)
        self.assertNotEqual(codex_end, -1, "Could not bound end of Codex render function")
        tab3_body = board_stripped[tab3_pos:codex_end]

        self.assertIn("MAX_ROGUELIKE_RELIC_ID", tab3_body)
        self.assertIn("SYNERGY_BOND_COUNT", tab3_body)
        self.assertIn("DrawRelicIcon", tab3_body)
        self.assertIn("DrawSynergyIcon", tab3_body)

    @unittest.skip("v1.0 feature stripped in v2.0 Step 1 (archived on milestone/v1-prototype-m9.1)")
    def test_m7_audio_signatures_and_demo_safety(self):
        cue_enum = _parse_cpp_enum(self.foley_h, "M7AudioCue")
        expected_cues = {
            "RelicDraftOpen": 0,
            "RelicPick": 1,
            "RelicPickPact": 2,
            "SynergyTier1": 3,
            "SynergyTier2": 4,
            "WarcryTier1": 5,
            "WarcryTier2": 6,
            "PhantomBlink": 7,
            "PhantomReveal": 8,
            "DemolisherDefuse": 9,
            "DemolisherDetonate": 10,
        }
        self.assertEqual(cue_enum, expected_cues)
        self.assertRegex(
            _strip_cpp_comments(self.foley_h),
            r"\bconstexpr\s+int\s+M7_AUDIO_CUE_COUNT\s*=\s*11\s*;",
        )
        self.assertRegex(
            _strip_cpp_comments(self.foley_cpp),
            r"static_assert\s*\(\s*static_cast<int>\(\s*M7AudioCue::DemolisherDetonate\s*\)\s*\+\s*1\s*==\s*M7_AUDIO_CUE_COUNT\s*\)",
        )

        play_cue_body = _extract_cpp_function_body(
            self.foley_cpp, r"\bvoid\s+PvzpFoley::PlayM7Cue\s*\(\s*M7AudioCue\s+theCue\s*\)"
        )
        self.assertIn("GetGameSpeedMultiplier()", play_cue_body)
        self.assertRegex(
            play_cue_body,
            r"aCooldownTicks\s*=\s*aDef\.mDebounceTicks\s*\*\s*aSpeedMult\s*;",
        )

        app_play_body = _extract_cpp_function_body(
            self.lawnapp_cpp, r"\bvoid\s+LawnApp::PlayM7AudioCue\s*\(\s*M7AudioCue\s+theCue\s*\)"
        )
        demo_guard_pos = app_play_body.find("IsInDemoMode()")
        dispatch_pos = app_play_body.find("mSoundSystem->PlayM7Cue(theCue)")
        self.assertNotEqual(demo_guard_pos, -1, "LawnApp::PlayM7AudioCue must guard IsInDemoMode()")
        self.assertGreater(dispatch_pos, demo_guard_pos, "IsInDemoMode() must guard PlayM7Cue dispatch")

        board_stripped = _strip_cpp_comments(self.board_cpp)
        zombie_stripped = _strip_cpp_comments(self.zombie_cpp)
        board_cues = set()
        for call in re.findall(r"PlayM7AudioCue\s*\(([^;]+)\);", board_stripped):
            board_cues.update(re.findall(r"M7AudioCue::\w+", call))
        zombie_cues = set()
        for call in re.findall(r"PlayM7AudioCue\s*\(([^;]+)\);", zombie_stripped):
            zombie_cues.update(re.findall(r"M7AudioCue::\w+", call))

        expected_board_cues = {
            "M7AudioCue::RelicDraftOpen",
            "M7AudioCue::RelicPick",
            "M7AudioCue::RelicPickPact",
            "M7AudioCue::SynergyTier1",
            "M7AudioCue::SynergyTier2",
            "M7AudioCue::WarcryTier1",
            "M7AudioCue::WarcryTier2",
        }
        expected_zombie_cues = {
            "M7AudioCue::PhantomBlink",
            "M7AudioCue::PhantomReveal",
            "M7AudioCue::DemolisherDefuse",
            "M7AudioCue::DemolisherDetonate",
        }
        self.assertEqual(board_cues, expected_board_cues)
        self.assertEqual(zombie_cues, expected_zombie_cues)

    @unittest.skip("v1.0 feature stripped in v2.0 Step 1 (archived on milestone/v1-prototype-m9.1)")
    def test_m8_branchb_reload_zen_toggle_and_apex_parity(self):
        with open(os.path.join(REPO_ROOT, "src", "Lawn", "System", "SaveGame.cpp"), "r", encoding="utf-8") as f:
            savegame_cpp = f.read()
        with open(os.path.join(REPO_ROOT, "src", "Lawn", "Widget", "NewOptionsDialog.cpp"), "r", encoding="utf-8") as f:
            options_cpp = f.read()
        with open(os.path.join(REPO_ROOT, "src", "Lawn", "Projectile.cpp"), "r", encoding="utf-8") as f:
            proj_cpp = f.read()
        with open(os.path.join(REPO_ROOT, "src", "Lawn", "System", "LevelingVfx.cpp"), "r", encoding="utf-8") as f:
            vfx_cpp = f.read()

        refresh_body = _extract_cpp_function_body(
            savegame_cpp, r"\bstatic\s+void\s+RefreshLoadedLevelingStats\s*\("
        )
        self.assertIn("PlantSpecBranch::BranchB", refresh_body)
        self.assertIn("1.22f", refresh_body)
        self.assertIn("1.18f", refresh_body)

        self.assertIn("NewOptionsDialog_ZenResonance", options_cpp)
        self.assertIn("mZenResonanceEnabled", options_cpp)

        self.assertIn("PlantFusionType::ApexOmniPea", proj_cpp)
        self.assertIn("ApexOmniBolt", vfx_cpp)
        self.assertIn("ApexAstralComet", vfx_cpp)
        self.assertIn("ApexAbyssalSpore", vfx_cpp)

    @unittest.skip("v1.0 feature stripped in v2.0 Step 1 (archived on milestone/v1-prototype-m9.1)")
    def test_m8_audio_signatures_and_demo_safety(self):
        cue_enum = _parse_cpp_enum(self.foley_h, "M8AudioCue")
        expected_cues = {
            "ApexAwakenFrostfire": 0,
            "ApexAwakenCosmic": 1,
            "ApexAwakenAbyssal": 2,
            "RelicDuoResonance": 3,
            "SpecBranchToggle": 4,
            "BossPhaseBreak": 5,
            "BossRaidEnrage": 6,
            "GardenResonanceWave": 7,
            "BossSlamTelegraph": 8,
            "BossSlamImpact": 9,
            "BossExposedBreak": 10,
            "BossEnragePulse": 11,
        }
        self.assertEqual(cue_enum, expected_cues)
        self.assertRegex(
            _strip_cpp_comments(self.foley_h),
            r"\bconstexpr\s+int\s+M8_AUDIO_CUE_COUNT\s*=\s*12\s*;",
        )
        foley_cpp_stripped = _strip_cpp_comments(self.foley_cpp)
        self.assertRegex(
            foley_cpp_stripped,
            r"static_assert\s*\(\s*static_cast<int>\(\s*M8AudioCue::GardenResonanceWave\s*\)\s*==\s*7\s*\)",
        )
        self.assertRegex(
            foley_cpp_stripped,
            r"static_assert\s*\(\s*static_cast<int>\(\s*M8AudioCue::BossEnragePulse\s*\)\s*\+\s*1\s*==\s*M8_AUDIO_CUE_COUNT\s*\)",
        )
        play_cue_body = _extract_cpp_function_body(
            self.foley_cpp, r"\bvoid\s+PvzpFoley::PlayM8Cue\s*\(\s*M8AudioCue\s+theCue\s*\)"
        )
        self.assertIn("GetGameSpeedMultiplier()", play_cue_body)
        app_play_body = _extract_cpp_function_body(
            self.lawnapp_cpp, r"\bvoid\s+LawnApp::PlayM8AudioCue\s*\(\s*M8AudioCue\s+theCue\s*\)"
        )
        demo_guard_pos = app_play_body.find("IsInDemoMode()")
        dispatch_pos = app_play_body.find("mSoundSystem->PlayM8Cue(theCue)")
        self.assertNotEqual(demo_guard_pos, -1, "LawnApp::PlayM8AudioCue must guard IsInDemoMode()")
        self.assertGreater(dispatch_pos, demo_guard_pos, "IsInDemoMode() must guard PlayM8Cue dispatch")

        board_stripped = _strip_cpp_comments(self.board_cpp)
        zombie_stripped = _strip_cpp_comments(self.zombie_cpp)
        board_cues = set()
        for call in re.findall(r"PlayM8AudioCue\s*\(([^;]+)\);", board_stripped):
            board_cues.update(re.findall(r"M8AudioCue::\w+", call))
        zombie_cues = set()
        for call in re.findall(r"PlayM8AudioCue\s*\(([^;]+)\);", zombie_stripped):
            zombie_cues.update(re.findall(r"M8AudioCue::\w+", call))

        self.assertEqual(
            board_cues,
            {
                "M8AudioCue::ApexAwakenFrostfire",
                "M8AudioCue::ApexAwakenCosmic",
                "M8AudioCue::ApexAwakenAbyssal",
                "M8AudioCue::RelicDuoResonance",
                "M8AudioCue::SpecBranchToggle",
                "M8AudioCue::GardenResonanceWave",
            },
        )
        self.assertEqual(
            zombie_cues,
            {
                "M8AudioCue::BossPhaseBreak",
                "M8AudioCue::BossRaidEnrage",
                "M8AudioCue::BossSlamTelegraph",
                "M8AudioCue::BossSlamImpact",
                "M8AudioCue::BossExposedBreak",
                "M8AudioCue::BossEnragePulse",
            },
        )

    @unittest.skip("v1.0 feature stripped in v2.0 Step 1 (archived on milestone/v1-prototype-m9.1)")
    def test_m8_1_strict_1_to_1_recipes_no_caps_and_39_slots(self):
        with open(os.path.join(REPO_ROOT, "src", "Lawn", "System", "LevelingVfx.h"), "r", encoding="utf-8") as f:
            vfx_h = f.read()
        with open(os.path.join(REPO_ROOT, "src", "Lawn", "System", "FusionRig.cpp"), "r", encoding="utf-8") as f:
            rig_cpp = f.read()
        with open(os.path.join(REPO_ROOT, "src", "Lawn", "Widget", "AlmanacDialog.cpp"), "r", encoding="utf-8") as f:
            almanac_cpp = f.read()
        with open(os.path.join(REPO_ROOT, "src", "Lawn", "System", "LevelingSystem.cpp"), "r", encoding="utf-8") as f:
            lv_cpp = f.read()

        self.assertIn("FUSION_PORTRAIT_COUNT = 39", vfx_h)
        self.assertIn("DrawAnimatedFusionPlant(", rig_cpp)
        self.assertIn("EnsureFusionSprite(theVisualSlot)", rig_cpp)

        # Zero single-hit % max-HP damage caps on zombies/bosses.
        self.assertNotIn("aBossHitCap", self.zombie_cpp)
        self.assertNotIn("aSpikeCap", self.zombie_cpp)
        self.assertNotIn("单击上限15%", almanac_cpp)
        self.assertNotIn("单次受伤上限15%", almanac_cpp)

        # Strict 1-Recipe-1-Identity: zero grab-bag catalysts; Cactus integrated into ApexOmniPea.
        self.assertNotIn("缺失催化", lv_cpp)
        self.assertNotIn("玉米/卷心菜", lv_cpp)
        self.assertIn("mRequiredHostSeed", lv_cpp)
        self.assertIn("SEED_CACTUS", lv_cpp)
        with open(os.path.join(REPO_ROOT, "src", "Lawn", "Plant.cpp"), "r", encoding="utf-8") as f:
            plant_cpp = f.read()
        dmg_range_body = _extract_cpp_function_body(
            plant_cpp, r"\bint\s+Plant::GetDamageRangeFlags\s*\(\s*PlantWeapon\s+thePlantWeapon\s*\)"
        )
        self.assertIn("ApexOmniPea", dmg_range_body)
        self.assertIn("return 3;", dmg_range_body)


def _sha256_file(path: str) -> str:
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(65536), b""):
            h.update(chunk)
    return h.hexdigest()


def _parse_cpp_brace_rows(text: str, table_name: str) -> list[list[str]]:
    match = re.search(rf"\b{re.escape(table_name)}\s*=\s*\{{\s*\{{(.*?)\}}\s*\}};", text, flags=re.DOTALL)
    if not match:
        raise AssertionError(f"Could not find table {table_name!r}")
    body = _strip_cpp_comments(match.group(1))
    return [[cell.strip() for cell in row.split(",")] for row in re.findall(r"\{([^{}]+)\}", body)]


def _parse_cpp_string_table_identities(text: str, table_name: str) -> list[tuple[str, str, str, str]]:
    match = re.search(rf"\b{re.escape(table_name)}\s*=\s*\{{\s*\{{(.*?)\}}\s*\}};", text, flags=re.DOTALL)
    if not match:
        raise AssertionError(f"Could not find string table {table_name!r}")
    body = _strip_cpp_comments(match.group(1))
    return re.findall(
        r'\{\s*"([^"]+)"\s*,\s*"([^"]+)"\s*,\s*"([^"]+)"\s*,\s*"([^"]+)"',
        body,
    )


class TestM9Wave1Invariants(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.leveling_cpp = _read_text(LEVELING_CPP_PATH)
        cls.zombie_cpp = _read_text(ZOMBIE_CPP_PATH)
        cls.board_cpp = _read_text(BOARD_CPP_PATH)
        cls.almanac_cpp = _read_text(ALMANAC_DIALOG_CPP_PATH)

    def test_m9_fusion_assets_39_unique_sha256(self):
        for prefix in ("sprite", "fusion"):
            with self.subTest(prefix=prefix):
                digest_to_files: dict[str, list[str]] = {}
                for slot in range(1, 40):
                    name = f"{prefix}_{slot:02d}.png"
                    src = os.path.join(ASSETS_FUSIONS_DIR, name)
                    self.assertTrue(os.path.isfile(src), f"Missing fusion asset: {src}")
                    self.assertGreater(os.path.getsize(src), 0, f"Empty fusion asset: {src}")
                    digest_to_files.setdefault(_sha256_file(src), []).append(name)
                duplicates = {d: files for d, files in digest_to_files.items() if len(files) > 1}
                self.assertEqual(duplicates, {}, f"Duplicate SHA-256 hashes for {prefix}: {duplicates}")
                self.assertEqual(len(digest_to_files), 39)

    def test_v2_tuned_damages_and_super_pult_assets_parity(self):
        # 1. Verify tuned base damages (30/30/30/100/80) and Super Pult + Sun Pumpkin entries in kV2Fusions.
        table_match = re.search(
            r"kV2Fusions\s*=\s*\{\s*\{(.*?)\}\s*\};",
            self.leveling_cpp,
            flags=re.DOTALL,
        )
        self.assertIsNotNone(table_match)
        table_body = _strip_cpp_comments(table_match.group(1))
        self.assertRegex(
            table_body,
            r"PlantFusionType::FUSION_V2_ICE_FUME,\s*SEED_FUMESHROOM,\s*PlantFusionType::None,\s*"
            r"SEED_ICESHROOM,\s*SEED_FUMESHROOM,\s*75,\s*0,\s*150,\s*5000,\s*300,\s*150,\s*30,",
        )
        self.assertRegex(
            table_body,
            r"PlantFusionType::FUSION_V2_ICE_GLOOM,\s*SEED_GLOOMSHROOM,\s*PlantFusionType::None,\s*"
            r"SEED_ICESHROOM,\s*SEED_GLOOMSHROOM,\s*75,\s*0,\s*300,\s*5000,\s*300,\s*200,\s*30,",
        )
        self.assertRegex(
            table_body,
            r"PlantFusionType::FUSION_V2_BUTTER_GLOOM,\s*SEED_GLOOMSHROOM,\s*PlantFusionType::None,\s*"
            r"SEED_KERNELPULT,\s*SEED_GLOOMSHROOM,\s*100,\s*0,\s*325,\s*750,\s*300,\s*200,\s*30,\s*30,",
        )
        self.assertRegex(
            table_body,
            r"PlantFusionType::FUSION_V2_TRIFROST_PULT,\s*SEED_CABBAGEPULT,\s*PlantFusionType::FUSION_V2_SUPER_PULT,\s*"
            r"SEED_WINTERMELON,\s*SEED_WINTERMELON,\s*200,\s*0,\s*700,\s*5000,\s*360,\s*290,\s*120,\s*48,\s*64,\s*3,\s*40,",
        )
        self.assertRegex(
            table_body,
            r"PlantFusionType::FUSION_V2_SUPER_PULT,\s*SEED_CABBAGEPULT,\s*PlantFusionType::FUSION_V2_CAB_KERNEL,\s*"
            r"SEED_MELONPULT,\s*SEED_MELONPULT,\s*300,\s*0,\s*500,\s*750,\s*340,\s*290,\s*80,\s*32,\s*44,\s*3,\s*26,",
        )
        self.assertIn("PlantFusionType::FUSION_V2_SUN_PUMPKIN", table_body)

        # 2. Verify Sun Pumpkin + Super Pult sprites, cards, mother proj, and parts exist with unique SHA-256 hashes.
        rel_assets = [
            "v2_sprite_sun_pumpkin.png",
            "v2_card_sun_pumpkin.png",
            "parts/sun_pumpkin/back.png",
            "parts/sun_pumpkin/front_1.png",
            "parts/sun_pumpkin/front_2.png",
            "parts/sun_pumpkin/front_3.png",
            "v2_sprite_super_pult.png",
            "v2_card_super_pult.png",
            "parts/proj_super_mother.png",
            "parts/super_pult/husk_base.png",
            "parts/super_pult/cup_back.png",
            "parts/super_pult/proj_melon.png",
            "parts/super_pult/cup_front.png",
            "parts/super_pult/arm.png",
            "parts/super_pult/body.png",
            "parts/super_pult/blink1.png",
            "parts/super_pult/blink2.png",
            "parts/super_pult/eyebrows.png",
        ]
        hashes: set[str] = set()
        for rel in rel_assets:
            src = os.path.join(ASSETS_FUSIONS_DIR, rel)
            with self.subTest(asset=rel):
                self.assertTrue(os.path.isfile(src), f"Missing asset: {src}")
                self.assertGreater(os.path.getsize(src), 0, f"Empty asset: {src}")
                digest = _sha256_file(src)
                self.assertNotIn(digest, hashes, f"Duplicate SHA-256 for {rel}")
                hashes.add(digest)
                if os.path.isdir(BUILD_FUSIONS_DIR):
                    dst = os.path.join(BUILD_FUSIONS_DIR, rel)
                    self.assertTrue(os.path.isfile(dst), f"Missing build mirror: {dst}")
                    self.assertEqual(digest, _sha256_file(dst), f"Mirror mismatch: {rel}")

    def test_m9_fusion_assets_build_mirror_parity(self):
        if not os.path.isdir(BUILD_FUSIONS_DIR):
            self.skipTest("build/assets/fusions/ not present in this environment")
        mismatches: list[str] = []
        for prefix in ("sprite", "fusion"):
            for slot in range(1, 40):
                name = f"{prefix}_{slot:02d}.png"
                src = os.path.join(ASSETS_FUSIONS_DIR, name)
                dst = os.path.join(BUILD_FUSIONS_DIR, name)
                if not os.path.isfile(dst):
                    mismatches.append(f"{name}:missing")
                    continue
                if _sha256_file(src) != _sha256_file(dst):
                    mismatches.append(f"{name}:sha256_mismatch")
        self.assertEqual(mismatches, [], f"Mirror mismatch with build/assets/fusions/: {mismatches}")

    @unittest.skip("v1.0 feature stripped in v2.0 Step 1 (archived on milestone/v1-prototype-m9.1)")
    def test_m9_strict_1_recipe_1_identity_no_duplicates(self):
        # 1. Tier-1 kFusionRecipes: 20 exact 1-Recipe-1-Identity rows with ZERO ordered or unordered collisions.
        fusion_recipes = _parse_cpp_brace_rows(self.leveling_cpp, "kFusionRecipes")
        self.assertEqual(len(fusion_recipes), 20)
        ordered_keys = [(row[1], row[2]) for row in fusion_recipes]
        self.assertEqual(len(ordered_keys), len(set(ordered_keys)), "Duplicate (host, catalyst) in kFusionRecipes")

        unordered_map: dict[tuple[str, str], list[tuple[str, str, str]]] = {}
        for row in fusion_recipes:
            unordered_key = tuple(sorted((row[1], row[2])))
            unordered_map.setdefault(unordered_key, []).append((row[0], row[1], row[2]))
        unordered_collisions = {k: v for k, v in unordered_map.items() if len(v) > 1}
        self.assertEqual(
            unordered_collisions,
            {},
            f"Unexpected unordered recipe collision in kFusionRecipes: {unordered_collisions}",
        )

        # 2. Tier-1 & Tier-2 codex recipe tables: unique inputs and unique output identities.
        t1_codex = _parse_cpp_brace_rows(self.leveling_cpp, "kFusionCodexInfos")
        self.assertEqual(len(t1_codex), 13)
        self.assertEqual(len({(row[1], row[2]) for row in t1_codex}), len(t1_codex))
        self.assertEqual(len({row[0] for row in t1_codex}), len(t1_codex))

        t2_codex = _parse_cpp_brace_rows(self.leveling_cpp, "kEvolutionCodexInfos")
        self.assertEqual(len(t2_codex), 8)
        self.assertEqual(len({(row[1], row[2]) for row in t2_codex}), len(t2_codex))
        self.assertEqual(len({row[0] for row in t2_codex}), len(t2_codex))

        # 3. Tier-2/Tier-3 kEvolutionRecipes: unique (parent, host, catalyst); 6/6 unique Apex targets.
        evo_recipes = _parse_cpp_brace_rows(self.leveling_cpp, "kEvolutionRecipes")
        self.assertEqual(len(evo_recipes), 15)
        evo_keys = [(row[1], row[7] if len(row) > 7 else "SEED_NONE", row[2]) for row in evo_recipes]
        self.assertEqual(len(evo_keys), len(set(evo_keys)), "Duplicate (parent, host, catalyst) in kEvolutionRecipes")
        evo_pair_keys = [(row[1], row[2]) for row in evo_recipes]
        self.assertEqual(len(evo_pair_keys), len(set(evo_pair_keys)), "Duplicate (parent, catalyst) in kEvolutionRecipes")

        apex_targets = [row[0] for row in evo_recipes if row[0].startswith("PlantFusionType::Apex")]
        self.assertEqual(len(apex_targets), 6)
        self.assertEqual(len(set(apex_targets)), 6, "Duplicate Tier-3 Apex target in kEvolutionRecipes")

        t2_target_counts: dict[str, int] = {}
        for row in evo_recipes:
            if row[0].startswith("PlantFusionType::Ultimate"):
                t2_target_counts[row[0]] = t2_target_counts.get(row[0], 0) + 1
        dup_t2_targets = {t: c for t, c in t2_target_counts.items() if c > 1}
        self.assertEqual(
            dup_t2_targets,
            {"PlantFusionType::UltimateSolarCannon": 2},
            f"Unexpected duplicate Tier-2 target in kEvolutionRecipes: {dup_t2_targets}",
        )

        # 4. Canonical variant tables (T1 + T2 = 32, T3 = 6 -> 38): unique formulas, slots, and names.
        fv_rows = _parse_cpp_brace_rows(self.leveling_cpp, "kFusionVariants")
        av_rows = _parse_cpp_brace_rows(self.leveling_cpp, "kApexVariants")
        self.assertEqual(len(fv_rows), 32)
        self.assertEqual(len(av_rows), 6)

        t1_variants = [row for row in fv_rows if row[3] == "PlantFusionType::None"]
        t2_variants = [row for row in fv_rows if row[3] != "PlantFusionType::None"]
        self.assertEqual(len(t1_variants), 20)
        self.assertEqual(len(t2_variants), 12)
        self.assertEqual(len({(row[1], row[2]) for row in t1_variants}), 20)
        self.assertEqual(len({(row[3], row[1], row[2]) for row in t2_variants}), 12)
        self.assertEqual(len({(row[3], row[1], row[2]) for row in av_rows}), 6)

        all_variants = fv_rows + av_rows
        self.assertEqual(len({(row[1], row[2], row[3]) for row in all_variants}), 38)
        self.assertEqual(len({(row[0], row[1], row[2], row[3]) for row in all_variants}), 38)
        visual_slots = [int(row[4]) for row in all_variants]
        self.assertEqual(len(visual_slots), len(set(visual_slots)), "Duplicate mVisualSlot across fusion variants")
        self.assertTrue(all(1 <= slot <= 39 for slot in visual_slots), f"Out-of-range visual slot: {visual_slots}")

        all_strings = (
            _parse_cpp_string_table_identities(self.leveling_cpp, "kFusionVariantStrings")
            + _parse_cpp_string_table_identities(self.leveling_cpp, "kApexVariantStrings")
        )
        self.assertEqual(len(all_strings), 38)
        for idx, label in enumerate(("displayZh", "displayEn", "cardZh", "cardEn")):
            vals = [entry[idx] for entry in all_strings]
            self.assertEqual(len(vals), len(set(vals)), f"Duplicate {label} identity across fusion variants")

    def test_m9_extended_anti_damage_cap_guard(self):
        forbidden_literals = ("单次掉血上限", "0.15f * ", "0.22f * ", "0.34f * ")
        forbidden_regex = re.compile(r"(?:0\.15|0\.22|0\.34)f\s*\*")
        for label, content in (
            ("src/Lawn/Zombie.cpp", self.zombie_cpp),
            ("src/Lawn/System/LevelingSystem.cpp", self.leveling_cpp),
        ):
            stripped = _strip_cpp_comments(content)
            for token in forbidden_literals:
                with self.subTest(file=label, token=token):
                    self.assertNotIn(token, content, f"Forbidden cap literal {token!r} found in {label}")
            with self.subTest(file=label, pattern=forbidden_regex.pattern):
                self.assertIsNone(
                    forbidden_regex.search(stripped),
                    f"Forbidden max-HP single-hit multiplier pattern found in {label}",
                )

    @unittest.skip("v1.0 feature stripped in v2.0 Step 1 (archived on milestone/v1-prototype-m9.1)")
    def test_m9_dual_visual_synthesis_tree_parity(self):
        board_stripped = _strip_cpp_comments(self.board_cpp)
        almanac_stripped = _strip_cpp_comments(self.almanac_cpp)

        for token in (
            "void DrawCodexSynthesisTree(",
            "DrawCodexSynthesisTree(g, this,",
            "BuildCodexTreeLayout(",
            "mCodexTreeMode",
            '"查看合成树"',
            '"Synth Tree"',
        ):
            with self.subTest(file="Board.cpp", token=token):
                self.assertIn(token, board_stripped)

        for token in (
            "struct SynthesisTreeNode",
            "int BuildSynthesisTreeNodes(",
            "void AlmanacDialog::DrawSynthesisTree(",
            "DrawSynthesisTree(g);",
            "mShowSynthesisTree",
            "CanOpenSynthesisTreeForSelection()",
            "OpenSynthesisTreeForSelection()",
            "可视化合成树",
            "Synthesis Tree",
        ):
            with self.subTest(file="AlmanacDialog.cpp", token=token):
                self.assertIn(token, almanac_stripped)


class TestM9Iter9SixScenarios(unittest.TestCase):
    """Automated regression guards for the 6 mandatory M9 iter9 GDD §5.2 scenarios.

    Intentionally avoids asserting on sibling-edited Board.cpp / Plant.cpp /
    LevelingVfx.* / PvzpFoley.* / pvzp-v4-converter.py.
    """

    @classmethod
    def setUpClass(cls):
        cls.zombie_cpp = _read_text(ZOMBIE_CPP_PATH)
        cls.zen_h = _read_text(ZEN_GARDEN_H_PATH)
        cls.zen_cpp = _read_text(ZEN_GARDEN_CPP_PATH)
        cls.lawnapp_cpp = _read_text(LAWNAPP_CPP_PATH)
        cls.leveling_cpp = _read_text(LEVELING_CPP_PATH)
        cls.almanac_h = _read_text(ALMANAC_DIALOG_H_PATH)
        cls.almanac_cpp = _read_text(ALMANAC_DIALOG_CPP_PATH)

    @unittest.skip("v1.0 feature stripped in v2.0 Step 1 (archived on milestone/v1-prototype-m9.1)")
    def test_s1_uncapped_shield_overflow_mowdown_and_zero_pct_caps(self):
        # 1. Source invariants: uncapped overflow in TakeShieldDamage / TakeFrostfireDamage / TakeDamage.
        shield_body = _extract_cpp_function_body(
            self.zombie_cpp,
            r"\bint\s+Zombie::TakeShieldDamage\s*\(\s*int\s+theDamage\s*,\s*unsigned\s+int\s+theDamageFlags\s*\)",
        )
        self.assertRegex(shield_body, r"aDamageActual\s*=\s*std::min\s*\(\s*mShieldHealth\s*,\s*theDamage\s*\)\s*;")
        self.assertRegex(shield_body, r"aDamageRemaining\s*=\s*theDamage\s*-\s*aDamageActual\s*;")
        self.assertRegex(shield_body, r"if\s*\(\s*mShieldHealth\s*==\s*0\s*\)\s*\{\s*DropShield\(theDamageFlags\);\s*return\s+aDamageRemaining;\s*\}")

        frostfire_body = _extract_cpp_function_body(
            self.zombie_cpp,
            r"\bvoid\s+Zombie::TakeFrostfireDamage\s*\(\s*int\s+theDamage\s*,\s*unsigned\s+int\s+theDamageFlags\s*\)",
        )
        self.assertIn("aDamageRemaining = std::max(0, aDamageRemaining - aConsumed);", frostfire_body)
        self.assertIn("BreakFrostplate(false);", frostfire_body)
        self.assertIn("TakeBodyDamage(aDamageRemaining, theDamageFlags);", frostfire_body)

        take_dmg_body = _extract_cpp_function_body(
            self.zombie_cpp,
            r"\bvoid\s+Zombie::TakeDamage\s*\(\s*int\s+theDamage\s*,\s*unsigned\s+int\s+theDamageFlags\s*\)",
        )
        self.assertIn("const int aConsumed = mMutantFrostplateHealth * 2;", take_dmg_body)
        self.assertIn("aDamageRemaining = std::max(0, aDamageRemaining - aConsumed);", take_dmg_body)
        self.assertIn("BreakFrostplate(false);", take_dmg_body)
        self.assertIn("TakeBodyDamage(aDamageRemaining, theDamageFlags);", take_dmg_body)

        # 2. Pure-math uncapped overflow checks (3000 vs 1400 shield -> 1600 body overflow).
        def sim_shield_overflow(dmg: int, shield_hp: int) -> tuple[int, int]:
            actual = min(shield_hp, dmg)
            return shield_hp - actual, dmg - actual

        self.assertEqual(sim_shield_overflow(3000, 1400), (0, 1600))
        self.assertEqual(sim_shield_overflow(1400, 1400), (0, 0))
        self.assertEqual(sim_shield_overflow(900, 1400), (500, 0))

        # Frostplate DR overflow (TakeDamage 50% DR: 1400 plate absorbs 2800 -> 200 uncapped overflow).
        self.assertEqual(max(0, 3000 - (1400 * 2)), 200)
        # Frostfire 2.5x plate break: round(1400 / 2.5) = 560 consumed -> 2440 uncapped overflow.
        self.assertEqual(max(0, 3000 - round(1400 / 2.5)), 2440)

        # 3. MowDown() bypasses TakeDamage, shields, Frostplate, and Exposed gating.
        mow_body = _extract_cpp_function_body(self.zombie_cpp, r"\bvoid\s+Zombie::MowDown\s*\(\s*\)")
        self.assertNotIn("TakeDamage(", mow_body)
        self.assertNotIn("mMutantFrostplateHealth", mow_body)
        self.assertNotIn("mShieldHealth", mow_body)
        self.assertNotIn("mExposedTimer", mow_body)
        self.assertIn("TriggerZombieKillRewards(this, true);", mow_body)
        self.assertIn("DieWithLoot();", mow_body)

        # 4. Zero single-hit % max-HP damage caps.
        cap_regex = re.compile(r"(?:0\.15|0\.22|0\.34)f\s*\*")
        for label, src in (("Zombie.cpp", self.zombie_cpp), ("LevelingSystem.cpp", self.leveling_cpp)):
            with self.subTest(file=label):
                self.assertNotIn("单次掉血上限", src)
                self.assertNotIn("aBossHitCap", src)
                self.assertNotIn("aSpikeCap", src)
                self.assertIsNone(cap_regex.search(_strip_cpp_comments(src)))

    @unittest.skip("v1.0 feature stripped in v2.0 Step 1 (archived on milestone/v1-prototype-m9.1)")
    def test_s2_garden_defense_3_per_day_cap_and_zero_loss_resting(self):
        # 1. Cap constant == 3.
        self.assertRegex(
            _strip_cpp_comments(self.zen_h),
            r"\bZEN_DEFENSE_DAILY_FULL_REWARD_CAP\s*=\s*3\s*;",
        )

        # 2. RecordGardenDefenseOutcome uses GetNowTime() + GetLocalTime(), zero raw time()/localtime().
        record_body = _extract_cpp_function_body(
            self.zen_cpp,
            r"\bGardenDefenseRewardSummary\s+ZenGarden::RecordGardenDefenseOutcome\s*\(",
        )
        self.assertIn("mApp->GetNowTime()", record_body)
        self.assertIn("mApp->GetLocalTime(aNowTime)", record_body)
        self.assertNotRegex(record_body, r"\btime\s*\(")
        self.assertNotRegex(record_body, r"\blocaltime\s*\(")
        self.assertIn("ZEN_DEFENSE_DAILY_FULL_REWARD_CAP", record_body)
        self.assertIn("mRestingAfterDefense[", record_body)

        # Across all of ZenGarden.cpp: zero localtime(), and the only time() is inside ZenGarden::ZenGarden().
        zen_stripped = _strip_cpp_comments(self.zen_cpp)
        self.assertIsNone(re.search(r"\blocaltime\s*\(", zen_stripped))
        ctor_body = _extract_cpp_function_body(self.zen_cpp, r"\bZenGarden::ZenGarden\s*\(\s*\)")
        self.assertEqual(len(re.findall(r"\btime\s*\(", zen_stripped)), len(re.findall(r"\btime\s*\(", ctor_body)))
        self.assertEqual(len(re.findall(r"\btime\s*\(", ctor_body)), 1)

        # 3. Hard zero-loss PottedPlant link sever & watering clears resting state.
        self.assertIn("aClone->mPottedPlantIndex = -1;", zen_stripped)
        watered_body = _extract_cpp_function_body(
            self.zen_cpp, r"\bvoid\s+ZenGarden::PlantWatered\s*\(\s*Plant\*\s+thePlant\s*\)"
        )
        self.assertIn("ClearRestingStateOnWater(thePlant->mPottedPlantIndex);", watered_body)

        # 4. Pure-math 3/day cap simulation matching RecordGardenDefenseOutcome (diff=0: 1500 coins, 150 XP).
        def sim_daily_reward(daily_count: int, diff: int = 0) -> tuple[bool, int, int, bool]:
            capped = daily_count >= 3
            coins = 5000 if diff == 2 else (3000 if diff == 1 else 1500)
            xp = 450 if diff == 2 else (280 if diff == 1 else 150)
            if capped:
                coins = (coins * 30) // 100
                xp = 50
            return capped, coins, xp, not capped

        for full_idx in (0, 1, 2):
            self.assertEqual(sim_daily_reward(full_idx, 0), (False, 1500, 150, True))
        self.assertEqual(sim_daily_reward(3, 0), (True, 450, 50, False))
        self.assertEqual(sim_daily_reward(4, 2), (True, 1500, 50, False))

    @unittest.skip("v1.0 feature stripped in v2.0 Step 1 (archived on milestone/v1-prototype-m9.1)")
    def test_s3_gdef_v4_isolation_and_pending_flag_cleanup_order(self):
        # 1. FinishGardenDefenseAndReturn sets terminal BOARDRESULT_WON / BOARDRESULT_LOST.
        finish_body = _extract_cpp_function_body(
            self.zen_cpp,
            r"\bvoid\s+ZenGarden::FinishGardenDefenseAndReturn\s*\(\s*Board\*\s+theBoard\s*,\s*bool\s+theWon\s*\)",
        )
        self.assertRegex(
            finish_body,
            r"mApp->mBoardResult\s*=\s*theWon\s*\?\s*BoardResult::BOARDRESULT_WON\s*:\s*BoardResult::BOARDRESULT_LOST\s*;",
        )

        # 2. ExecutePendingGardenDefenseReturn clears pending flags BEFORE MakeNewBoard()
        #    and preserves terminal mBoardResult across MakeNewBoard(), resetting ONLY after.
        exec_body = _extract_cpp_function_body(
            self.zen_cpp,
            r"\bbool\s+ZenGarden::ExecutePendingGardenDefenseReturn\s*\(\s*\)",
        )
        pos_pending = exec_body.find("mGardenDefenseReturnPending = false;")
        pos_recorded = exec_body.find("mGardenDefenseOutcomeRecorded = false;")
        pos_restart_guard = exec_body.find("mApp->mBoardResult = BoardResult::BOARDRESULT_RESTART;")
        pos_make_new = exec_body.find("mApp->MakeNewBoard();")
        pos_reset_none = exec_body.find("mApp->mBoardResult = BoardResult::BOARDRESULT_NONE;")
        for name, pos in (
            ("mGardenDefenseReturnPending = false;", pos_pending),
            ("mGardenDefenseOutcomeRecorded = false;", pos_recorded),
            ("BOARDRESULT_RESTART", pos_restart_guard),
            ("MakeNewBoard()", pos_make_new),
            ("BOARDRESULT_NONE", pos_reset_none),
        ):
            self.assertNotEqual(pos, -1, f"Missing {name} in ExecutePendingGardenDefenseReturn")
        self.assertLess(pos_pending, pos_make_new)
        self.assertLess(pos_recorded, pos_make_new)
        self.assertLess(pos_restart_guard, pos_make_new)
        self.assertGreater(pos_reset_none, pos_make_new)

        # 3. LawnApp::KillBoard erases game{id}_gdef.v4 strictly when mGardenDefenseActive != 0U.
        kill_body = _extract_cpp_function_body(self.lawnapp_cpp, r"\bvoid\s+LawnApp::KillBoard\s*\(\s*\)")
        self.assertRegex(
            kill_body,
            r'if\s*\(\s*mBoard->mM8ZenDefense\.mGardenDefenseActive\s*!=\s*0U\s*\)\s*\{\s*'
            r'EraseFile\s*\(\s*GetAppDataPath\s*\(\s*std::format\s*\(\s*"userdata/game\{\}_gdef\.v4"\s*,\s*mPlayerInfo->mId\s*\)\s*\)\s*\)\s*;\s*\}\s*else\s*\{',
        )
        gdef_pos = kill_body.find("userdata/game{}_gdef.v4")
        adv_pos = kill_body.find("GetSavedGameName(mGameMode, mPlayerInfo->mId)")
        self.assertGreater(adv_pos, gdef_pos)

    @unittest.skip("v1.0 feature stripped in v2.0 Step 1 (archived on milestone/v1-prototype-m9.1)")
    def test_s4_no_apex_sprite_cache_and_astral_melon_900_hp(self):
        # 1. Zero mApexSpriteCache references (raw or commented) in AlmanacDialog.{h,cpp}.
        self.assertNotIn("mApexSpriteCache", self.almanac_h)
        self.assertNotIn("mApexSpriteCache", self.almanac_cpp)

        # 2. ApexAstralMelon 900 HP consistency across kApexVariants, override fn, and strings.
        apex_rows = _parse_cpp_brace_rows(self.leveling_cpp, "kApexVariants")
        astral_rows = [row for row in apex_rows if row[0] == "PlantFusionType::ApexAstralMelon"]
        self.assertEqual(len(astral_rows), 1)
        self.assertEqual(int(astral_rows[0][7]), 900)

        hp_body = _extract_cpp_function_body(
            self.leveling_cpp,
            r"\bint\s+GetFusionBaseMaxHealthOverride\s*\(\s*PlantFusionType\s+theFusion\s*\)",
        )
        self.assertRegex(hp_body, r"case\s+PlantFusionType::ApexAstralMelon\s*:\s*return\s+900\s*;")

        apex_str_match = re.search(
            r"\bkApexVariantStrings\s*=\s*\{\s*\{(.*?)\}\s*\};", self.leveling_cpp, flags=re.DOTALL
        )
        self.assertIsNotNone(apex_str_match)
        self.assertIn("900血", apex_str_match.group(1))
        self.assertIn("900 HP", apex_str_match.group(1))

        self.assertRegex(
            _strip_cpp_comments(self.leveling_cpp),
            r'case\s+PlantFusionType::ApexAstralMelon\s*:\s*return\s+aZh\s*\?\s*"900血[^"]*"\s*:\s*"900 HP[^"]*"\s*;',
        )

    @unittest.skip("v1.0 feature stripped in v2.0 Step 1 (archived on milestone/v1-prototype-m9.1)")
    def test_s5_thorn_vampirism_30_60_cap(self):
        fn_body = _extract_cpp_function_body(
            self.zombie_cpp,
            r"\bint\s+ApplyThornVampHealWithCap\s*\(\s*Board\*\s+theBoard\s*,\s*Plant\*\s+thePlant\s*,\s*int\s+theRawHeal\s*\)",
        )
        self.assertIn("LevelingSystem::RelicDuoId::ThornAegisReprisal", fn_body)
        self.assertRegex(fn_body, r"\bconst\s+int\s+aCap\s*=\s*aHasThornDuo\s*\?\s*60\s*:\s*30\s*;")
        self.assertIn(">= 100U", fn_body)

        self.assertRegex(
            _strip_cpp_comments(self.leveling_cpp),
            r"HasRelicInMask\s*\(\s*aMask\s*,\s*RoguelikeRelicId::ThornVampirism\s*\)\s*\)\s*\{\s*"
            r"aMods\.mThornsDmgMult\s*=\s*2\.0f\s*;\s*aMods\.mThornsVampHealRatio\s*=\s*0\.25f\s*;\s*\}",
        )

        # Pure-math 100-tick sliding window verification for solo (30) and duo (60).
        def sim_thorn_window(heals: list[tuple[int, int]], has_duo: bool) -> list[int]:
            cap = 60 if has_duo else 30
            win_start = -1000
            healed = 0
            out: list[int] = []
            for tick, raw in heals:
                if tick < win_start or (tick - win_start) >= 100:
                    win_start = tick
                    healed = 0
                applied = min(raw, max(0, cap - healed))
                healed += applied
                out.append(applied)
            return out

        self.assertEqual(sim_thorn_window([(10, 20), (40, 20), (90, 20), (110, 20)], False), [20, 10, 0, 20])
        self.assertEqual(sim_thorn_window([(10, 25), (40, 25), (90, 25), (110, 25)], True), [25, 25, 10, 25])

    @unittest.skip("v1.0 feature stripped in v2.0 Step 1 (archived on milestone/v1-prototype-m9.1)")
    def test_s6_boss_raid_no_auto_exposed_on_phase_threshold(self):
        # 1. Phase transition MUST reset mExposedTimer = 0 and NEVER call TriggerRaidBossExposed.
        phase_body = _extract_cpp_function_body(
            self.zombie_cpp,
            r"\bvoid\s+CheckAdaptiveBossPhaseTransition\s*\(\s*Zombie\*\s+theBoss\s*\)",
        )
        self.assertNotIn("TriggerRaidBossExposed(", phase_body)
        self.assertRegex(
            phase_body,
            r"if\s*\(\s*aNewRaidPhase\s*>\s*aRaid\.mRaidPhase\s*\)\s*\{[^}]*aRaid\.mExposedTimer\s*=\s*0\s*;",
        )

        # 2. All TriggerRaidBossExposed call sites are strictly shield-break or interrupt handlers.
        zombie_stripped = _strip_cpp_comments(self.zombie_cpp)
        all_calls = len(re.findall(r"\bTriggerRaidBossExposed\s*\(", zombie_stripped))
        allowed_fns = (
            r"\bvoid\s+TriggerRaidBossExposed\s*\(\s*Zombie\*\s+theBoss\s*,\s*bool\s+theFromInterrupt\s*\)",
            r"\bvoid\s+UpdateRaidBossActiveSkills\s*\(\s*Zombie\*\s+theBoss\s*\)",
            r"\bvoid\s+Zombie::HitIceTrap\s*\(\s*\)",
            r"\bvoid\s+Zombie::BreakFrostplate\s*\(\s*bool\s+theFromMagnet\s*\)",
            r"\bvoid\s+Zombie::OnMetalStripped\s*\(\s*bool\s+theFromMagnet\s*\)",
        )
        per_fn_hits = [len(re.findall(r"\bTriggerRaidBossExposed\s*\(", _extract_cpp_function_body(self.zombie_cpp, sig))) for sig in allowed_fns]
        # Note: _extract_cpp_function_body returns from '{', so definition signature itself contributes 0.
        self.assertEqual(per_fn_hits, [0, 1, 1, 1, 1])
        self.assertEqual(all_calls, 1 + sum(per_fn_hits))


if __name__ == "__main__":
    unittest.main()
