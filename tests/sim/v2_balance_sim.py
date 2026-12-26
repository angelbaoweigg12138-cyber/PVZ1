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

"""Deterministic 100 Hz headless combat & Sun-economy balance simulator for v2.0.

Zero external dependencies (Python 3 stdlib only). Synchronized directly with
``docs/balance/v2-master-balance.md`` and verified against baseline constants
in ``src/Lawn/{Plant,Projectile,Zombie}.cpp`` and
``src/Lawn/System/LevelingSystem.{h,cpp}``.

Exit codes:
    0  All mandatory balance gates PASS.
    1  One or more mandatory balance gates FAIL.
"""

from __future__ import annotations

import argparse
import dataclasses
from dataclasses import dataclass, field
import json
import math
import os
import random
import re
import sys
from typing import Dict, List, Optional, Sequence, Tuple


REPO_ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
DEFAULT_BALANCE_DOC = os.path.join(REPO_ROOT, "docs", "balance", "v2-master-balance.md")
DEFAULT_LEVELING_H = os.path.join(REPO_ROOT, "src", "Lawn", "System", "LevelingSystem.h")
DEFAULT_LEVELING_CPP = os.path.join(REPO_ROOT, "src", "Lawn", "System", "LevelingSystem.cpp")
DEFAULT_PLANT_CPP = os.path.join(REPO_ROOT, "src", "Lawn", "Plant.cpp")

TICKS_PER_SEC = 100  # 100 Hz engine loop (1 cs = 0.01 s)


# ============================================================================
# Configurable Balance Tables (synced 1:1 with docs/balance/v2-master-balance.md)
# ============================================================================

@dataclass
class LevelCurveConfig:
    xp_thresholds: Tuple[int, ...] = (0, 160, 480, 1100, 2400)
    level_up_heal_pct: Tuple[int, ...] = (0, 15, 20, 20, 25)
    damage_per_xp: int = 15
    splash_xp_weight: float = 0.50
    kill_xp_per_value: int = 5
    imp_value_cap: int = 2
    attacker_xp_cap_per_s: float = 4.0
    sun_xp_cap_per_s: float = 3.0
    wall_xp_cap_per_s: float = 4.0
    sunflower_xp_per_drop: int = 35
    twin_sunflower_xp_per_sun: int = 22  # 44 XP per cycle
    wall_dmg_per_xp: int = 15
    wall_vault_xp: int = 40
    wall_garg_smash_xp: int = 60
    chomper_swallow_xp: int = 80
    chomper_garg_bite_xp: int = 30
    chomper_xp_cap_per_s: float = 3.0
    magnet_steal_xp: int = 60
    magnet_xp_cap_per_s: float = 4.0

    # Role A: Attackers (Shooters / Lobbers / Spray / Homing / Fusions)
    attacker_dmg_mult: Tuple[float, ...] = (1.00, 1.05, 1.10, 1.15, 1.20)
    attacker_interval_mult: Tuple[float, ...] = (1.00, 0.96, 0.92, 0.88, 0.85)
    attacker_hp_mult: Tuple[float, ...] = (1.00, 1.05, 1.10, 1.16, 1.22)

    # Role B: Sun Producers
    sun_interval_mult: Tuple[float, ...] = (1.00, 0.95, 0.91, 0.87, 0.84)
    sun_hp_mult: Tuple[float, ...] = (1.00, 1.08, 1.16, 1.24, 1.32)
    sun_bonus_cycle_lv3: int = 5
    sun_bonus_cycle_lv5: int = 4
    sunflower_bonus_sun: int = 15
    twin_sunflower_bonus_sun: int = 25
    sunshroom_mature_s_lv1: float = 120.0
    sunshroom_mature_mult_lv3: float = 0.85

    # Role C: Defensive Walls
    wall_hp_mult: Tuple[float, ...] = (1.00, 1.12, 1.25, 1.40, 1.55)
    wall_thorns_dps_lv3: float = 6.0
    wall_regen_hp_s_lv5: float = 12.0
    wall_regen_ooc_s: float = 5.0

    # Sun Pumpkin (FUSION_V2_SUN_PUMPKIN = 45)
    sun_pumpkin_interval_cs: int = 2400
    sun_pumpkin_regen_lv1: float = 10.0
    sun_pumpkin_regen_lv5: float = 18.0
    sun_pumpkin_drop_heal_lv1: int = 200
    sun_pumpkin_drop_heal_lv3: int = 300
    sun_pumpkin_inner_heal_lv1: int = 100
    sun_pumpkin_inner_heal_lv3: int = 150
    sun_pumpkin_bonus_cycle_lv5: int = 3
    sun_pumpkin_bonus_sun_lv5: int = 25

    # Role D: Close-range / Traps / Support
    chomper_chew_mult: Tuple[float, ...] = (1.00, 0.94, 0.88, 0.82, 0.76)
    chomper_garg_bite: Tuple[int, ...] = (40, 44, 48, 52, 58)
    magnet_cd_mult: Tuple[float, ...] = (1.00, 0.94, 0.88, 0.83, 0.78)
    spikerock_hp: Tuple[int, ...] = (450, 450, 500, 500, 550)

    # Zombie Symmetrical Curve (Lv.1-5)
    zombie_body_hp_mult: Tuple[float, ...] = (1.00, 1.10, 1.22, 1.35, 1.46)
    zombie_armor_hp_mult: Tuple[float, ...] = (1.00, 1.10, 1.20, 1.32, 1.45)
    zombie_eat_mult: Tuple[float, ...] = (1.00, 1.06, 1.12, 1.18, 1.24)
    zombie_speed_mult: Tuple[float, ...] = (1.00, 1.02, 1.04, 1.06, 1.08)
    zombie_armored_dr_lv3: float = 0.08  # -8% non-piercing direct dmg while helm/shield intact
    zombie_chill_spd_lv1: float = 0.40
    zombie_chill_spd_lv3: float = 0.45

    # Unified Anti-Stunlock Rules
    frost_threshold: int = 100
    butter_normal_immune_cs: int = 350   # 3.5s
    butter_heavy_stun_cs: int = 150      # 1.5s
    butter_heavy_immune_cs: int = 550    # 5.5s
    # True = immune timer starts when freeze/stun ENDS (prevents overlap).
    # False = immune timer starts immediately when freeze/stun begins.
    cc_immune_starts_after_end: bool = True

    # Gate Thresholds (Section 7 of docs/balance/v2-master-balance.md)
    gate_pure_dps_lv5_max: float = 1.43
    gate_trait_dps_lv5_max: float = 1.48
    gate_ttk_prompt_min: float = 0.80
    gate_ttk_prompt_max: float = 1.25
    gate_ttk_strict_min: float = 0.90
    gate_ttk_strict_max: float = 1.12
    gate_ttk_bucket_counter_max: float = 1.15
    gate_sun_lv5_max: float = 1.40
    gate_wall_nut_min_s: float = 40.0
    gate_wall_nut_max_s: float = 52.0
    gate_tall_nut_min_s: float = 80.0
    gate_tall_nut_max_s: float = 104.0
    gate_fusion_dps_per_sun_ratio_max: float = 2.05
    gate_trifrost_dps_ratio_min: float = 1.90
    gate_trifrost_dps_ratio_max: float = 2.05
    gate_freeze_uptime_max: float = 0.45
    gate_butter_normal_uptime_max: float = 0.42
    gate_butter_heavy_uptime_max: float = 0.22


@dataclass(frozen=True)
class PlantSpec:
    id: str
    name_zh: str
    name_en: str
    total_sun: int
    base_hp: int
    interval_cs: int
    role: str  # "pea", "chill", "cabbage", "kernel", "melon", "winter_melon", "spray", "gloom", "spike", "spikerock", "sun", "twin_sun", "sunshroom", "wall", "tall_wall", "garlic", "fusion_*"
    shots: Tuple[Tuple[str, int, float, int], ...] = ()
    # Tuple of (kind, base_dmg, prob, splash_dmg_base):
    #   kind in {"direct", "pierce", "lob", "butter", "melon", "frost_melon", "frost_cabbage", "fusion_butter"}
    chill_cs: int = 0
    frost_per_shot: int = 0  # applied per projectile/tick that hits
    freeze_cs: int = 0
    freeze_immune_cs: int = 0
    butter_stun_cs: int = 0
    butter_every_n: int = 0
    butter_bonus_dmg: int = 0
    sun_per_cycle: int = 0
    is_fusion: bool = False
    ingredients: Tuple[Tuple[str, int, float], ...] = ()  # (name, sun, nominal_single_target_dps)
    trait_lv3_desc: str = ""
    trait_lv5_desc: str = ""


@dataclass(frozen=True)
class ZombieSpec:
    id: str
    name: str
    body_hp: int
    armor_hp: int
    armor_kind: str  # "none", "helm", "shield", "fly"
    value: int
    is_heavy: bool = False  # Gargantuar / Giga-Gargantuar / Zomboni
    is_boss: bool = False
    level_locked: bool = False


@dataclass
class GateResult:
    gate_id: str
    name: str
    passed: bool
    summary: str
    details: List[str] = field(default_factory=list)
    warnings: List[str] = field(default_factory=list)


# ============================================================================
# Canonical Plant & Zombie Catalogs
# ============================================================================

def build_plant_catalog() -> Dict[str, PlantSpec]:
    return {
        # Vanilla Attackers
        "peashooter": PlantSpec(
            "peashooter", "豌豆射手", "Peashooter", 100, 300, 150, "pea",
            shots=(("direct", 20, 1.0, 0),),
            trait_lv3_desc="Every 6th shot +15% dmg",
            trait_lv5_desc="Every 3rd consecutive hit +1 flat dmg",
        ),
        "repeater": PlantSpec(
            "repeater", "双发射手", "Repeater", 200, 300, 150, "pea",
            shots=(("direct", 20, 1.0, 0), ("direct", 20, 1.0, 0)),
            trait_lv3_desc="Every 6th shot +15% dmg",
            trait_lv5_desc="Every 3rd consecutive hit +1 flat dmg",
        ),
        "snow_pea": PlantSpec(
            "snow_pea", "寒冰射手", "Snow Pea", 175, 300, 150, "chill",
            shots=(("direct", 20, 1.0, 0),),
            chill_cs=1000,
            trait_lv3_desc="Chill 10s -> 12s",
            trait_lv5_desc="Every 4th chilled hit +20% dmg",
        ),
        "fume_shroom": PlantSpec(
            "fume_shroom", "大喷菇", "Fume-shroom", 75, 300, 150, "spray",
            shots=(("pierce", 20, 1.0, 0),),
            trait_lv3_desc="+1 flat dmg vs shield",
            trait_lv5_desc="Range 4.0 -> 4.5 tiles",
        ),
        "gloom_shroom": PlantSpec(
            "gloom_shroom", "忧郁菇", "Gloom-shroom", 225, 300, 200, "gloom",
            shots=(("pierce", 20, 1.0, 0),) * 4,
            trait_lv3_desc="+1 flat dmg vs shield",
            trait_lv5_desc="Every 4th volley +4% finale tick",
        ),
        "cabbage_pult": PlantSpec(
            "cabbage_pult", "卷心菜投手", "Cabbage-pult", 100, 300, 300, "cabbage",
            shots=(("lob", 40, 1.0, 0),),
            trait_lv3_desc="Every 4th throw +10% dmg",
            trait_lv5_desc="+2% vs intact helm",
        ),
        "kernel_pult": PlantSpec(
            "kernel_pult", "玉米投手", "Kernel-pult", 100, 300, 300, "kernel",
            shots=(("lob", 20, 0.75, 0), ("butter", 40, 0.25, 0)),
            butter_stun_cs=400,
            trait_lv3_desc="Butter 25% -> 27%",
            trait_lv5_desc="+3% vs intact helm",
        ),
        "melon_pult": PlantSpec(
            "melon_pult", "西瓜投手", "Melon-pult", 300, 300, 300, "melon",
            shots=(("melon", 80, 1.0, 26),),
            trait_lv3_desc="Splash 33% -> 38%",
            trait_lv5_desc="+4% vs Garg/Zomboni/Catapult",
        ),
        "winter_melon": PlantSpec(
            "winter_melon", "冰西瓜投手", "Winter Melon", 500, 300, 300, "winter_melon",
            shots=(("frost_melon", 80, 1.0, 26),),
            chill_cs=1000,
            trait_lv3_desc="Splash 33% -> 38%",
            trait_lv5_desc="+4% vs heavy & chill 10s -> 12s",
        ),
        "spikeweed": PlantSpec(
            "spikeweed", "地刺", "Spikeweed", 100, 300, 100, "spike",
            shots=(("pierce", 20, 1.0, 0),),
            trait_lv3_desc="+1 flat dmg vs armored/heavy",
            trait_lv5_desc="1.5s 0.80x slow if unchilled",
        ),
        "spikerock": PlantSpec(
            "spikerock", "地刺王", "Spikerock", 225, 450, 100, "spikerock",
            shots=(("pierce", 20, 1.0, 0), ("pierce", 20, 1.0, 0)),
            trait_lv3_desc="+1 flat dmg vs armored/heavy",
            trait_lv5_desc="Regrow +50 HP / 45s out of crush",
        ),

        # Vanilla Sun Producers (nominal cycle avg 24.25s = 2425 cs)
        "sunflower": PlantSpec(
            "sunflower", "向日葵", "Sunflower", 50, 300, 2425, "sun",
            sun_per_cycle=25,
            trait_lv3_desc="Every 5th cycle +15 small sun",
            trait_lv5_desc="Every 4th cycle +15 small sun",
        ),
        "twin_sunflower": PlantSpec(
            "twin_sunflower", "双子向日葵", "Twin Sunflower", 200, 300, 2425, "twin_sun",
            sun_per_cycle=50,
            trait_lv3_desc="Every 5th cycle +25 bonus sun",
            trait_lv5_desc="Every 4th cycle +25 bonus sun",
        ),
        "sun_shroom": PlantSpec(
            "sun_shroom", "阳光菇", "Sun-shroom", 25, 300, 2425, "sunshroom",
            sun_per_cycle=25,  # matured big state
            trait_lv3_desc="Every 5th +15 sun & mature 15% faster",
            trait_lv5_desc="Every 4th cycle +15 small sun",
        ),

        # Vanilla Defensive Walls
        "wall_nut": PlantSpec(
            "wall_nut", "坚果墙", "Wall-nut", 50, 4000, 0, "wall",
            trait_lv3_desc="6 dmg/s thorns",
            trait_lv5_desc="12 HP/s regen after 5s OOC",
        ),
        "pumpkin": PlantSpec(
            "pumpkin", "南瓜头", "Pumpkin", 125, 4000, 0, "wall",
            trait_lv3_desc="6 dmg/s thorns",
            trait_lv5_desc="12 HP/s regen after 5s OOC",
        ),
        "tall_nut": PlantSpec(
            "tall_nut", "高坚果", "Tall-nut", 125, 8000, 0, "tall_wall",
            trait_lv3_desc="6 dmg/s thorns",
            trait_lv5_desc="12 HP/s regen after 5s OOC",
        ),
        "garlic": PlantSpec(
            "garlic", "大蒜", "Garlic", 50, 400, 0, "garlic",
            trait_lv3_desc="1.5s 0.75x stumble on lane swap",
            trait_lv5_desc="10 flat dmg on bite",
        ),

        # 7 New v2.0 Fusion Entries (Ice Fume, Ice Gloom, Butter Gloom, Cab-Corn, Super Pult, Tri-Frost, Sun Pumpkin)
        "ice_fume": PlantSpec(
            "ice_fume", "寒冰大喷菇", "Ice Fume-shroom", 150, 300, 150, "fusion_ice_fume",
            shots=(("pierce", 30, 1.0, 0),),
            chill_cs=1000,
            frost_per_shot=10,
            freeze_cs=250,
            freeze_immune_cs=600,
            is_fusion=True,
            ingredients=(("Fume-shroom", 75, 20.0 / 1.50), ("Ice-shroom", 75, 0.0)),
            trait_lv3_desc="+2 Frost/hit (10 -> 12)",
            trait_lv5_desc="Range 5.0 -> 5.5 & chill 10s -> 12s",
        ),
        "ice_gloom": PlantSpec(
            "ice_gloom", "寒冰忧郁菇", "Ice Gloom-shroom", 300, 300, 200, "fusion_ice_gloom",
            shots=(("pierce", 30, 1.0, 0),) * 4,
            chill_cs=1000,
            frost_per_shot=5,  # 20/volley
            freeze_cs=350,
            freeze_immune_cs=700,
            is_fusion=True,
            ingredients=(("Gloom-shroom", 225, 80.0 / 2.00), ("Ice-shroom", 75, 0.0)),
            trait_lv3_desc="+1 Frost/tick (5 -> 6, 24/volley)",
            trait_lv5_desc="+15% dmg vs Frozen",
        ),
        "butter_gloom": PlantSpec(
            "butter_gloom", "黄油忧郁菇", "Butter Gloom-shroom", 325, 300, 200, "fusion_butter_gloom",
            shots=(("pierce", 30, 1.0, 0),) * 4,
            butter_every_n=3,
            butter_bonus_dmg=30,
            butter_stun_cs=250,
            is_fusion=True,
            ingredients=(
                ("Gloom-shroom", 225, 80.0 / 2.00),
                ("Kernel-pult", 100, (0.75 * 20.0 + 0.25 * 40.0) / 3.00),
            ),
            trait_lv3_desc="Every 3rd butter coats ALL in 3x3 + 8-way 30/60",
            trait_lv5_desc="+12% mist dmg vs Buttered",
        ),
        "cab_corn": PlantSpec(
            "cab_corn", "卷玉双投", "Cab-Corn Pult", 200, 300, 290, "fusion_cab_corn",
            shots=(("lob", 40, 1.0, 0), ("lob", 20, 0.75, 0), ("butter", 40, 0.25, 0)),
            butter_stun_cs=400,
            is_fusion=True,
            ingredients=(
                ("Cabbage-pult", 100, 40.0 / 3.00),
                ("Kernel-pult", 100, 25.0 / 3.00),
            ),
            trait_lv3_desc="Butter 25% -> 28%",
            trait_lv5_desc="Every 8th volley +1 bonus Kernel",
        ),
        "super_pult": PlantSpec(
            "super_pult", "超级投手", "Super Pult", 500, 340, 290, "fusion_super_pult",
            shots=(
                ("melon", 80, 1.0, 26),             # Mother green super melon
                ("melon", 32, 1.0, 12),             # Split 1: mini melon
                ("lob", 44, 1.0, 0),                # Split 2: cabbage (Lv.5: +16 splash every 4th)
                ("lob", 28, 0.75, 0),               # Split 3a: kernel
                ("fusion_butter", 48, 0.25, 0),     # Split 3b: butter (TryApplyButterStun DR)
            ),
            butter_stun_cs=250,
            is_fusion=True,
            ingredients=(
                ("Cabbage-pult", 100, 40.0 / 3.00),
                ("Kernel-pult", 100, 25.0 / 3.00),
                ("Melon-pult", 300, 80.0 / 3.00),
            ),
            trait_lv3_desc="Split butter chance 25% -> 30%",
            trait_lv5_desc="Every 4th volley Cabbage +16 splash (AoE only)",
        ),
        "tri_frost": PlantSpec(
            "tri_frost", "寒冰超级投手", "Tri-Frost Pult", 700, 360, 290, "fusion_tri_frost",
            shots=(
                ("frost_melon", 120, 1.0, 40),      # Mother 寒冰超级瓜弹 (Fusion 4.2 aligned 120, Chill + Frost stack)
                ("mini_frost_melon", 48, 1.0, 20),  # Split 1: 小冰瓜 (Chill only, NO double Frost)
                ("frost_cabbage", 64, 1.0, 0),      # Split 2: 寒冰卷心菜 (Lv.5: +24 AoE splash every 4th)
                ("lob", 40, 0.75, 0),               # Split 3a: 寒冰玉米
                ("fusion_butter", 72, 0.25, 0),     # Split 3b: 寒冰黄油 (TryApplyButterStun DR)
            ),
            chill_cs=1000,
            frost_per_shot=15,  # Mother melon frost buildup per volley (Lv.3+: 25)
            freeze_cs=250,
            freeze_immune_cs=600,
            butter_stun_cs=250,
            is_fusion=True,
            ingredients=(
                ("Cabbage-pult", 100, 40.0 / 3.00),
                ("Kernel-pult", 100, 25.0 / 3.00),
                ("Winter Melon", 500, 80.0 / 3.00),
            ),
            trait_lv3_desc="Mother Frost 15 -> 25 & Butter 25% -> 30%",
            trait_lv5_desc="Every 4th volley Cabbage +24 mini frost splash (AoE only)",
        ),
        "sun_pumpkin": PlantSpec(
            "sun_pumpkin", "阳光南瓜", "Sun Pumpkin", 175, 4000, 2400, "fusion_sun_pumpkin",
            sun_per_cycle=25,
            is_fusion=True,
            ingredients=(("Pumpkin", 125, 0.0), ("Sunflower", 50, 0.0)),
            trait_lv3_desc="Drop heal 200->300 (inner 100->150) & 6 dmg/s thorns",
            trait_lv5_desc="Passive regen 10->18 HP/s & +25 Sun every 3rd drop",
        ),
    }


def build_zombie_catalog() -> Dict[str, ZombieSpec]:
    return {
        "basic": ZombieSpec("basic", "Basic", 270, 0, "none", 1),
        "conehead": ZombieSpec("conehead", "Conehead", 270, 370, "helm", 2),
        "buckethead": ZombieSpec("buckethead", "Buckethead", 270, 1100, "helm", 4),
        "screen_door": ZombieSpec("screen_door", "Screen Door", 270, 1100, "shield", 4),
        "football": ZombieSpec("football", "Football", 270, 1400, "helm", 7),
        "balloon": ZombieSpec("balloon", "Balloon", 270, 20, "fly", 2),
        "zomboni": ZombieSpec("zomboni", "Zomboni", 1350, 0, "none", 7, is_heavy=True),
        "gargantuar": ZombieSpec("gargantuar", "Gargantuar", 3000, 0, "none", 10, is_heavy=True),
        "giga_garg": ZombieSpec("giga_garg", "Giga-Gargantuar", 6000, 0, "none", 10, is_heavy=True),
        "boss": ZombieSpec("boss", "Dr. Zomboss (5-10)", 40000, 0, "none", 10, is_heavy=True, is_boss=True, level_locked=True),
    }


# ============================================================================
# Shared Deterministic Formulas
# ============================================================================

def round_half_away(x: float) -> int:
    # Matches C++ std::lround for non-negative values.
    return int(math.floor(x + 0.5))


def scaled_dmg(base_dmg: int, level: int, cfg: LevelCurveConfig) -> int:
    return max(1, round_half_away(base_dmg * cfg.attacker_dmg_mult[level - 1]))


def scaled_interval_cs(base_cs: int, level: int, cfg: LevelCurveConfig) -> int:
    return max(10, round_half_away(base_cs * cfg.attacker_interval_mult[level - 1]))


def scaled_hp(base_hp: int, level: int, cfg: LevelCurveConfig) -> int:
    return max(1, round_half_away(base_hp * cfg.attacker_hp_mult[level - 1]))


def zombie_stats(z: ZombieSpec, level: int, cfg: LevelCurveConfig) -> Tuple[int, int]:
    if z.level_locked or level <= 1:
        return z.body_hp, z.armor_hp
    body = round_half_away(z.body_hp * cfg.zombie_body_hp_mult[level - 1])
    if z.armor_kind == "fly":
        # Balloon flying HP is strictly fixed at 20 so Cactus/Cattail still 1-shots it.
        armor = z.armor_hp
    elif z.armor_hp > 0:
        armor = round_half_away(z.armor_hp * cfg.zombie_armor_hp_mult[level - 1])
    else:
        armor = 0
    return body, armor


def apply_damage_to_zombie(
    body_hp: int,
    armor_hp: int,
    armor_kind: str,
    dmg: int,
    is_piercing: bool,
    zombie_lv: int,
    cfg: LevelCurveConfig,
    *,
    bypass_armor_dr: bool = False,
) -> Tuple[int, int]:
    """Apply uncapped damage with PvZ1 armor absorption & overflow.

    Screen door shields are bypassed by piercing/lobbed attacks; helms absorb
    both direct and lobbed hits, while piercing spray bypasses both.
    Zombie Lv.3+ Armored Reinforced Plate reduces non-piercing direct hits by 8%
    while armor remains intact (explosive instants set bypass_armor_dr=True).
    """
    eff = float(dmg)
    if (
        zombie_lv >= 3
        and not is_piercing
        and not bypass_armor_dr
        and armor_kind in ("helm", "shield")
        and armor_hp > 0
    ):
        eff = max(1.0, eff * (1.0 - cfg.zombie_armored_dr_lv3))
    int_dmg = round_half_away(eff)

    if is_piercing or armor_kind in ("none", "fly") or armor_hp <= 0:
        return max(0, body_hp - int_dmg), armor_hp

    if int_dmg <= armor_hp:
        return body_hp, armor_hp - int_dmg
    overflow = int_dmg - armor_hp
    return max(0, body_hp - overflow), 0


def expected_volley_dmg(plant: PlantSpec, level: int, cfg: LevelCurveConfig) -> float:
    """Pure-stat expected single-target damage per volley (no Lv.3/5 traits)."""
    total = 0.0
    if plant.id == "cab_corn":
        total = scaled_dmg(40, level, cfg) + (
            0.75 * scaled_dmg(20, level, cfg) + 0.25 * scaled_dmg(40, level, cfg)
        )
    elif plant.id == "super_pult":
        # 1->3 shattering attack: Mother 80 + Mini Melon 32 + Cabbage 44 + (75% Kernel 28 / 25% Butter 48)
        total = (
            scaled_dmg(80, level, cfg)
            + scaled_dmg(32, level, cfg)
            + scaled_dmg(44, level, cfg)
            + (0.75 * scaled_dmg(28, level, cfg) + 0.25 * scaled_dmg(48, level, cfg))
        )
    elif plant.id == "tri_frost":
        # 1->3 shattering attack: Mother 120 + Mini Melon 48 + Ice Cabbage 64 + (75% Kernel 40 / 25% Butter 72)
        total = (
            scaled_dmg(120, level, cfg)
            + scaled_dmg(48, level, cfg)
            + scaled_dmg(64, level, cfg)
            + (0.75 * scaled_dmg(40, level, cfg) + 0.25 * scaled_dmg(72, level, cfg))
        )
    elif plant.id == "kernel_pult":
        total = 0.75 * scaled_dmg(20, level, cfg) + 0.25 * scaled_dmg(40, level, cfg)
    else:
        for _, base_dmg, prob, _ in plant.shots:
            total += prob * scaled_dmg(base_dmg, level, cfg)
        if plant.butter_every_n > 0 and plant.butter_bonus_dmg > 0:
            total += scaled_dmg(plant.butter_bonus_dmg, level, cfg) / plant.butter_every_n
    return total


def pure_dps(plant: PlantSpec, level: int, cfg: LevelCurveConfig) -> float:
    interval_s = scaled_interval_cs(plant.interval_cs, level, cfg) / TICKS_PER_SEC
    return expected_volley_dmg(plant, level, cfg) / interval_s


def effective_trait_dps_mult(
    plant: PlantSpec,
    level: int,
    cfg: LevelCurveConfig,
    *,
    target_shielded: bool = False,
    target_helm: bool = False,
    target_heavy: bool = False,
    freeze_uptime: Optional[float] = None,
    butter_uptime: Optional[float] = None,
) -> float:
    """Estimate Lv.3/Lv.5 trait-inclusive DPS multiplier relative to Lv.1 pure DPS.

    Uses exact closed-form steady-state cycles over the discrete Lv.N damage and
    interval values. Conditional traits activate only on matching target tags.
    """
    base_lv1 = pure_dps(plant, 1, cfg)
    interval_s = scaled_interval_cs(plant.interval_cs, level, cfg) / TICKS_PER_SEC
    volley_dmg = expected_volley_dmg(plant, level, cfg)

    if plant.role == "pea":
        per_shot = scaled_dmg(20, level, cfg)
        num_shots = len(plant.shots)
        if level >= 3:
            # Every 6th projectile deals +15% dmg -> +2.5% avg.
            per_shot_avg = per_shot * (1.0 + 0.15 / 6.0)
        else:
            per_shot_avg = float(per_shot)
        if level >= 5:
            # Every 3rd consecutive hit on the same target adds +1 flat dmg.
            per_shot_avg += 1.0 / 3.0
        volley_dmg = per_shot_avg * num_shots
    elif plant.role == "chill":
        d = float(scaled_dmg(20, level, cfg))
        if level >= 5:
            # Every 4th hit on chilled target deals +20% dmg.
            d *= 1.0 + 0.20 / 4.0
        volley_dmg = d
    elif plant.role == "cabbage":
        d = float(scaled_dmg(40, level, cfg))
        if level >= 3:
            d *= 1.0 + 0.10 / 4.0
        if level >= 5 and target_helm:
            d *= 1.02
        volley_dmg = d
    elif plant.role == "kernel":
        butter_p = 0.27 if level >= 3 else 0.25
        d = (1.0 - butter_p) * scaled_dmg(20, level, cfg) + butter_p * scaled_dmg(40, level, cfg)
        if level >= 5 and target_helm:
            d *= 1.03
        volley_dmg = d
    elif plant.role in ("melon", "winter_melon"):
        d = float(scaled_dmg(80, level, cfg))
        if level >= 5 and target_heavy:
            d *= 1.04
        volley_dmg = d
    elif plant.role == "spray":
        d = float(scaled_dmg(20, level, cfg))
        if level >= 3 and target_shielded:
            d += 1.0
        volley_dmg = d
    elif plant.role == "gloom":
        d = float(scaled_dmg(20, level, cfg))
        if level >= 3 and target_shielded:
            d += 1.0
        volley_dmg = 4.0 * d
        if level >= 5:
            # Every 4th volley adds +4% on the 4th finale tick (+0.25% avg).
            volley_dmg += (d * 0.04) / 4.0
    elif plant.role in ("spike", "spikerock"):
        n = len(plant.shots)
        d = float(scaled_dmg(20, level, cfg))
        if level >= 3 and (target_helm or target_heavy):
            d += 1.0
        volley_dmg = n * d
    elif plant.id == "ice_gloom":
        d = 4.0 * scaled_dmg(30, level, cfg)
        if level >= 5:
            fu = freeze_uptime if freeze_uptime is not None else 0.18
            d *= 1.0 + 0.15 * fu
        volley_dmg = d
    elif plant.id == "butter_gloom":
        mist = 4.0 * scaled_dmg(30, level, cfg)
        if level >= 5:
            bu = butter_uptime if butter_uptime is not None else 0.30
            mist *= 1.0 + 0.12 * bu
        volley_dmg = mist + scaled_dmg(30, level, cfg) / 3.0
    elif plant.id == "cab_corn":
        butter_p = 0.28 if level >= 3 else 0.25
        volley_dmg = scaled_dmg(40, level, cfg) + (
            (1.0 - butter_p) * scaled_dmg(20, level, cfg) + butter_p * scaled_dmg(40, level, cfg)
        )
        if level >= 5:
            # Every 8th volley fires 1 bonus non-butter Kernel.
            volley_dmg += scaled_dmg(20, level, cfg) / 8.0
    elif plant.id == "super_pult":
        butter_p = 0.30 if level >= 3 else 0.25
        volley_dmg = (
            scaled_dmg(80, level, cfg)
            + scaled_dmg(32, level, cfg)
            + scaled_dmg(44, level, cfg)
            + ((1.0 - butter_p) * scaled_dmg(28, level, cfg) + butter_p * scaled_dmg(48, level, cfg))
        )
    elif plant.id == "tri_frost":
        butter_p = 0.30 if level >= 3 else 0.25
        volley_dmg = (
            scaled_dmg(120, level, cfg)
            + scaled_dmg(48, level, cfg)
            + scaled_dmg(64, level, cfg)
            + ((1.0 - butter_p) * scaled_dmg(40, level, cfg) + butter_p * scaled_dmg(72, level, cfg))
        )

    return (volley_dmg / interval_s) / base_lv1


# ============================================================================
# Discrete 100 Hz Combat Simulation Engine (TTK & CC Uptime)
# ============================================================================

@dataclass
class SimPlantState:
    spec: PlantSpec
    level: int
    cooldown_cs: int
    shot_count: int = 0
    volley_count: int = 0
    consecutive_hits: int = 0


def simulate_ttk(
    plants: Sequence[Tuple[PlantSpec, int]],
    zombie: ZombieSpec,
    zombie_lv: int,
    cfg: LevelCurveConfig,
    seed: int = 42,
    max_s: float = 180.0,
) -> float:
    """Exact 100 Hz deterministic TTK simulation for one target zombie."""
    rng = random.Random(seed)
    body_hp, armor_hp = zombie_stats(zombie, zombie_lv, cfg)
    max_ticks = int(max_s * TICKS_PER_SEC)

    states = [
        SimPlantState(spec=p, level=lv, cooldown_cs=0)
        for p, lv in plants
    ]

    chilled_cs = 0
    frozen_cs = 0
    frost_buildup = 0
    frost_imm_cs = 0
    pending_frost_imm_cs = 0
    butter_cs = 0
    butter_imm_cs = 0
    pending_butter_imm_cs = 0

    for tick in range(max_ticks):
        # Update CC timers (immune starts after CC ends when configured).
        if chilled_cs > 0:
            chilled_cs -= 1
        if frozen_cs > 0:
            frozen_cs -= 1
            if not cfg.cc_immune_starts_after_end and frost_imm_cs > 0:
                frost_imm_cs -= 1
            if frozen_cs == 0 and cfg.cc_immune_starts_after_end:
                frost_imm_cs = max(frost_imm_cs, pending_frost_imm_cs)
                pending_frost_imm_cs = 0
        elif frost_imm_cs > 0:
            frost_imm_cs -= 1
        if butter_cs > 0:
            butter_cs -= 1
            if not cfg.cc_immune_starts_after_end and butter_imm_cs > 0:
                butter_imm_cs -= 1
            if butter_cs == 0 and cfg.cc_immune_starts_after_end:
                butter_imm_cs = max(butter_imm_cs, pending_butter_imm_cs)
                pending_butter_imm_cs = 0
        elif butter_imm_cs > 0:
            butter_imm_cs -= 1

        for st in states:
            if st.cooldown_cs > 0:
                st.cooldown_cs -= 1
                if st.cooldown_cs > 0:
                    continue

            st.cooldown_cs = scaled_interval_cs(st.spec.interval_cs, st.level, cfg)
            st.volley_count += 1
            p = st.spec

            # Determine volley projectiles
            shots_to_fire: List[Tuple[str, int, bool]] = []  # (kind, dmg, is_butter)
            if p.role in ("kernel", "fusion_cab_corn", "fusion_super_pult", "fusion_tri_frost"):
                if p.role == "kernel":
                    butter_p = 0.27 if st.level >= 3 else 0.25
                elif p.role == "fusion_cab_corn":
                    butter_p = 0.28 if st.level >= 3 else 0.25
                else:
                    butter_p = 0.30 if st.level >= 3 else 0.25
                if p.role == "fusion_cab_corn":
                    shots_to_fire.append(("lob", scaled_dmg(40, st.level, cfg), False))
                    if rng.random() < butter_p:
                        shots_to_fire.append(("butter", scaled_dmg(40, st.level, cfg), True))
                    else:
                        shots_to_fire.append(("lob", scaled_dmg(20, st.level, cfg), False))
                    if st.level >= 5 and st.volley_count % 8 == 0:
                        shots_to_fire.append(("lob", scaled_dmg(20, st.level, cfg), False))
                elif p.role == "fusion_super_pult":
                    # 1->3 split: Mother green melon + Mini melon + Cabbage + Kernel/Butter (DR)
                    shots_to_fire.append(("melon", scaled_dmg(80, st.level, cfg), False))
                    shots_to_fire.append(("melon", scaled_dmg(32, st.level, cfg), False))
                    shots_to_fire.append(("lob", scaled_dmg(44, st.level, cfg), False))
                    if rng.random() < butter_p:
                        shots_to_fire.append(("fusion_butter", scaled_dmg(48, st.level, cfg), True))
                    else:
                        shots_to_fire.append(("lob", scaled_dmg(28, st.level, cfg), False))
                elif p.role == "fusion_tri_frost":
                    # 1->3 split: Mother melon (Frost+Chill) + Mini ice melon (Chill only) + Ice cabbage + Kernel/Icy butter (DR)
                    shots_to_fire.append(("frost_melon", scaled_dmg(120, st.level, cfg), False))
                    shots_to_fire.append(("mini_frost_melon", scaled_dmg(48, st.level, cfg), False))
                    shots_to_fire.append(("frost_cabbage", scaled_dmg(64, st.level, cfg), False))
                    if rng.random() < butter_p:
                        shots_to_fire.append(("fusion_butter", scaled_dmg(72, st.level, cfg), True))
                    else:
                        shots_to_fire.append(("lob", scaled_dmg(40, st.level, cfg), False))
                else:
                    if rng.random() < butter_p:
                        shots_to_fire.append(("butter", scaled_dmg(40, st.level, cfg), True))
                    else:
                        shots_to_fire.append(("lob", scaled_dmg(20, st.level, cfg), False))
            elif p.role == "fusion_butter_gloom":
                for _ in range(4):
                    shots_to_fire.append(("pierce", scaled_dmg(30, st.level, cfg), False))
                if st.volley_count % p.butter_every_n == 0:
                    shots_to_fire.append(("fusion_butter", scaled_dmg(p.butter_bonus_dmg, st.level, cfg), True))
            else:
                for kind, base_d, _, _ in p.shots:
                    shots_to_fire.append((kind, scaled_dmg(base_d, st.level, cfg), False))

            for tick_idx, (kind, dmg, is_butter) in enumerate(shots_to_fire):
                st.shot_count += 1
                st.consecutive_hits += 1
                is_piercing = kind == "pierce"
                d = float(dmg)

                # Sub-class Lv.3 & Lv.5 traits
                if p.role == "pea":
                    if st.level >= 3 and st.shot_count % 6 == 0:
                        d *= 1.15
                    if st.level >= 5 and st.consecutive_hits % 3 == 0:
                        d += 1.0
                elif p.role == "chill":
                    if st.level >= 5 and chilled_cs > 0 and st.shot_count % 4 == 0:
                        d *= 1.20
                elif p.role == "cabbage":
                    if st.level >= 3 and st.volley_count % 4 == 0:
                        d *= 1.10
                    if st.level >= 5 and zombie.armor_kind == "helm" and armor_hp > 0:
                        d *= 1.02
                elif p.role == "kernel":
                    if st.level >= 5 and zombie.armor_kind == "helm" and armor_hp > 0:
                        d *= 1.03
                elif p.role in ("melon", "winter_melon"):
                    if st.level >= 5 and zombie.is_heavy:
                        d *= 1.04
                elif p.role == "spray":
                    if st.level >= 3 and zombie.armor_kind == "shield" and armor_hp > 0:
                        d += 1.0
                elif p.role == "gloom":
                    if st.level >= 3 and zombie.armor_kind == "shield" and armor_hp > 0:
                        d += 1.0
                    if st.level >= 5 and st.volley_count % 4 == 0 and tick_idx == len(shots_to_fire) - 1:
                        d *= 1.04
                elif p.role in ("spike", "spikerock"):
                    if st.level >= 3 and (armor_hp > 0 or zombie.is_heavy):
                        d += 1.0
                elif p.id == "ice_gloom":
                    if st.level >= 5 and frozen_cs > 0:
                        d *= 1.15
                elif p.id == "butter_gloom":
                    if st.level >= 5 and butter_cs > 0 and kind == "pierce":
                        d *= 1.12

                body_hp, armor_hp = apply_damage_to_zombie(
                    body_hp, armor_hp, zombie.armor_kind,
                    round_half_away(d), is_piercing, zombie_lv, cfg,
                )

                # Chill / Frost buildup
                if p.chill_cs > 0 and (
                    p.role in ("chill", "winter_melon", "fusion_ice_fume", "fusion_ice_gloom")
                    or kind in ("frost_melon", "mini_frost_melon")
                ):
                    eff_chill = p.chill_cs
                    if st.level >= 3 and p.role == "chill":
                        eff_chill = 1200
                    elif st.level >= 5 and p.role in ("winter_melon", "fusion_ice_fume"):
                        eff_chill = 1200
                    chilled_cs = max(chilled_cs, eff_chill)

                if p.frost_per_shot > 0 and (
                    p.role in ("fusion_ice_fume", "fusion_ice_gloom") or kind == "frost_melon"
                ):
                    if frozen_cs == 0 and frost_imm_cs == 0:
                        frost_add = p.frost_per_shot
                        if st.level >= 3:
                            if p.id == "ice_fume":
                                frost_add = 12
                            elif p.id == "ice_gloom":
                                frost_add = 6
                            elif p.id == "tri_frost":
                                frost_add = 25
                        frost_buildup += frost_add
                        if frost_buildup >= cfg.frost_threshold:
                            frost_buildup = 0
                            frozen_cs = p.freeze_cs
                            if cfg.cc_immune_starts_after_end:
                                pending_frost_imm_cs = p.freeze_immune_cs
                            else:
                                frost_imm_cs = p.freeze_immune_cs

                if is_butter:
                    if kind == "fusion_butter":
                        if butter_cs == 0 and butter_imm_cs == 0:
                            if zombie.is_heavy:
                                butter_cs = cfg.butter_heavy_stun_cs
                                imm = cfg.butter_heavy_immune_cs
                            else:
                                butter_cs = p.butter_stun_cs
                                imm = cfg.butter_normal_immune_cs
                            if cfg.cc_immune_starts_after_end:
                                pending_butter_imm_cs = imm
                            else:
                                butter_imm_cs = imm
                    else:
                        # Vanilla single-target Kernel-pult / Cab-Corn butter
                        butter_cs = max(butter_cs, p.butter_stun_cs)

                if body_hp <= 0:
                    return tick / TICKS_PER_SEC

    return max_s


def simulate_cc_uptime(
    plants: Sequence[Tuple[PlantSpec, int, int]],  # (spec, level, initial_delay_cs)
    is_heavy: bool,
    cfg: LevelCurveConfig,
    duration_s: float = 300.0,
    immune_starts_after_end: Optional[bool] = None,
    seed: int = 20261227,
) -> Dict[str, float]:
    """Simulate exact 100 Hz CC uptimes on an immortal target zombie."""
    rng = random.Random(seed)
    after_end = cfg.cc_immune_starts_after_end if immune_starts_after_end is None else immune_starts_after_end
    total_ticks = int(duration_s * TICKS_PER_SEC)

    states = [
        SimPlantState(spec=p, level=lv, cooldown_cs=delay)
        for p, lv, delay in plants
    ]

    chilled_cs = 0
    frozen_cs = 0
    pending_frost_imm_cs = 0
    frost_imm_cs = 0
    frost_buildup = 0

    butter_cs = 0
    pending_butter_imm_cs = 0
    butter_imm_cs = 0

    chill_ticks = 0
    freeze_ticks = 0
    butter_ticks = 0
    any_hard_cc_ticks = 0
    freeze_triggers = 0
    butter_triggers = 0

    for _ in range(total_ticks):
        if chilled_cs > 0:
            chill_ticks += 1
            chilled_cs -= 1

        is_hard_cc = False
        if frozen_cs > 0:
            freeze_ticks += 1
            is_hard_cc = True
            frozen_cs -= 1
            if not after_end and frost_imm_cs > 0:
                frost_imm_cs -= 1
            if frozen_cs == 0 and after_end:
                frost_imm_cs = max(frost_imm_cs, pending_frost_imm_cs)
                pending_frost_imm_cs = 0
        elif frost_imm_cs > 0:
            frost_imm_cs -= 1

        if butter_cs > 0:
            butter_ticks += 1
            is_hard_cc = True
            butter_cs -= 1
            if not after_end and butter_imm_cs > 0:
                butter_imm_cs -= 1
            if butter_cs == 0 and after_end:
                butter_imm_cs = max(butter_imm_cs, pending_butter_imm_cs)
                pending_butter_imm_cs = 0
        elif butter_imm_cs > 0:
            butter_imm_cs -= 1

        if is_hard_cc:
            any_hard_cc_ticks += 1

        for st in states:
            if st.cooldown_cs > 0:
                st.cooldown_cs -= 1
                if st.cooldown_cs > 0:
                    continue
            st.cooldown_cs = scaled_interval_cs(st.spec.interval_cs, st.level, cfg)
            st.volley_count += 1
            p = st.spec

            # Chill & frost stacks
            if p.chill_cs > 0:
                eff_chill = 1200 if (st.level >= 5 and p.id == "ice_fume") else p.chill_cs
                chilled_cs = max(chilled_cs, eff_chill)

            if p.frost_per_shot > 0:
                num_hits = 4 if p.id == "ice_gloom" else 1
                frost_add = p.frost_per_shot
                if st.level >= 3:
                    if p.id == "ice_fume":
                        frost_add = 12
                    elif p.id == "ice_gloom":
                        frost_add = 6
                    elif p.id == "tri_frost":
                        frost_add = 25
                for _h in range(num_hits):
                    if frozen_cs == 0 and frost_imm_cs == 0:
                        frost_buildup += frost_add
                        if frost_buildup >= cfg.frost_threshold:
                            frost_buildup = 0
                            frozen_cs = p.freeze_cs
                            freeze_triggers += 1
                            if after_end:
                                pending_frost_imm_cs = p.freeze_immune_cs
                            else:
                                frost_imm_cs = p.freeze_immune_cs

            # Fusion Butter Gloom stun + Tri-Frost Pult icy butter (both routed through TryApplyButterStun DR)
            apply_fusion_butter = (
                (p.id == "butter_gloom" and st.volley_count % p.butter_every_n == 0)
                or (p.id == "tri_frost" and rng.random() < (0.30 if st.level >= 3 else 0.25))
            )
            if apply_fusion_butter:
                if butter_cs == 0 and butter_imm_cs == 0:
                    butter_triggers += 1
                    if is_heavy:
                        butter_cs = cfg.butter_heavy_stun_cs
                        imm = cfg.butter_heavy_immune_cs
                    else:
                        butter_cs = p.butter_stun_cs
                        imm = cfg.butter_normal_immune_cs
                    if after_end:
                        pending_butter_imm_cs = imm
                    else:
                        butter_imm_cs = imm

    return {
        "chill_uptime": chill_ticks / total_ticks,
        "freeze_uptime": freeze_ticks / total_ticks,
        "butter_uptime": butter_ticks / total_ticks,
        "any_hard_cc_uptime": any_hard_cc_ticks / total_ticks,
        "freeze_triggers": float(freeze_triggers),
        "butter_triggers": float(butter_triggers),
    }


# ============================================================================
# Economy, Wall Survival & XP Pacing Simulators
# ============================================================================

def simulate_sun_economy(
    plant: PlantSpec,
    level: int,
    cfg: LevelCurveConfig,
    duration_s: float = 10000.0,
) -> float:
    """Deterministic sun/s over a long steady-state window."""
    interval_cs = max(10, round_half_away(plant.interval_cs * cfg.sun_interval_mult[level - 1]))
    total_cs = int(duration_s * TICKS_PER_SEC)
    bonus_every = 0
    bonus_sun = 0
    if plant.id == "sun_pumpkin":
        if level >= 5:
            bonus_every = cfg.sun_pumpkin_bonus_cycle_lv5
            bonus_sun = cfg.sun_pumpkin_bonus_sun_lv5
    else:
        if level >= 5:
            bonus_every = cfg.sun_bonus_cycle_lv5
        elif level >= 3:
            bonus_every = cfg.sun_bonus_cycle_lv3
        if plant.id == "twin_sunflower":
            bonus_sun = cfg.twin_sunflower_bonus_sun
        else:
            bonus_sun = cfg.sunflower_bonus_sun

    total_sun = 0
    cycles = 0
    t = interval_cs
    while t <= total_cs:
        cycles += 1
        total_sun += plant.sun_per_cycle
        if bonus_every > 0 and cycles % bonus_every == 0:
            total_sun += bonus_sun
        t += interval_cs
    return total_sun / duration_s


def simulate_wall_survival(
    wall: PlantSpec,
    level: int,
    cfg: LevelCurveConfig,
    num_zombies: int = 1,
) -> float:
    """Continuous same-level zombie chew duration (seconds) until wall breaks."""
    hp = round_half_away(wall.base_hp * cfg.wall_hp_mult[level - 1])
    chew_dps = 100.0 * cfg.zombie_eat_mult[level - 1] * num_zombies
    return hp / chew_dps


def xp_to_level(xp: int, cfg: LevelCurveConfig) -> int:
    for idx in range(len(cfg.xp_thresholds) - 1, 0, -1):
        if xp >= cfg.xp_thresholds[idx]:
            return idx + 1
    return 1


def simulate_plant_xp_timeline(
    role: str,
    cfg: LevelCurveConfig,
    duration_s: float,
    *,
    combat_uptime: float = 1.0,
    num_targets_splash: int = 1,
    base_dps_lv1: float = 13.333,
    avg_zombie_ehp: float = 270.0,
    avg_zombie_value: float = 1.0,
    initial_sun_delay_s: float = 7.75,
    wall_dps_taken: float = 35.0,
    chomper_swallows_per_min: float = 1.35,
    magnet_steals_per_min: float = 2.6,
) -> Dict[str, Optional[float]]:
    """Simulate second-by-second XP accumulation with strict per-second caps."""
    total_s = int(duration_s)
    xp = 0
    dmg_accum = 0.0
    reached: Dict[int, Optional[float]] = {2: None, 3: None, 4: None, 5: None}

    next_sun_t = initial_sun_delay_s
    sun_cycle_xp = 0.0

    for sec in range(1, total_s + 1):
        lv = xp_to_level(xp, cfg)
        earned = 0.0
        if role == "attacker":
            raw_dps = base_dps_lv1 * (cfg.attacker_dmg_mult[lv - 1] / cfg.attacker_interval_mult[lv - 1])
            eff_dps = raw_dps * (1.0 + cfg.splash_xp_weight * max(0, num_targets_splash - 1)) * combat_uptime
            dmg_accum += eff_dps
            dmg_xp = int(dmg_accum // cfg.damage_per_xp)
            dmg_accum -= dmg_xp * cfg.damage_per_xp
            kill_xp = (raw_dps * combat_uptime / avg_zombie_ehp) * (cfg.kill_xp_per_value * avg_zombie_value)
            earned = min(cfg.attacker_xp_cap_per_s, dmg_xp + kill_xp)
        elif role == "sunflower":
            interval_s = (2425.0 * cfg.sun_interval_mult[lv - 1]) / TICKS_PER_SEC
            if sec >= next_sun_t:
                sun_cycle_xp += cfg.sunflower_xp_per_drop
                next_sun_t += interval_s
            grant = min(cfg.sun_xp_cap_per_s, sun_cycle_xp)
            sun_cycle_xp -= grant
            earned = grant
        elif role == "wall":
            dmg_accum += wall_dps_taken * combat_uptime
            dmg_xp = int(dmg_accum // cfg.wall_dmg_per_xp)
            dmg_accum -= dmg_xp * cfg.wall_dmg_per_xp
            earned = min(cfg.wall_xp_cap_per_s, float(dmg_xp))
        elif role == "chomper":
            # Swallow XP amortised smoothly with real cap
            dmg_accum += (chomper_swallows_per_min / 60.0) * cfg.chomper_swallow_xp * combat_uptime
            earned = min(cfg.chomper_xp_cap_per_s, dmg_accum)
            dmg_accum -= earned
        elif role == "magnet":
            dmg_accum += (magnet_steals_per_min / 60.0) * cfg.magnet_steal_xp * combat_uptime
            earned = min(cfg.magnet_xp_cap_per_s, dmg_accum)
            dmg_accum -= earned

        xp += int(round(earned)) if role == "attacker" and sec % 2 == 0 else int(earned)
        new_lv = xp_to_level(xp, cfg)
        for target_lv in (2, 3, 4, 5):
            if reached[target_lv] is None and new_lv >= target_lv:
                reached[target_lv] = float(sec)

    return {
        "final_xp": float(xp),
        "final_lv": float(xp_to_level(xp, cfg)),
        "t_lv2_min": reached[2] / 60.0 if reached[2] is not None else None,
        "t_lv3_min": reached[3] / 60.0 if reached[3] is not None else None,
        "t_lv4_min": reached[4] / 60.0 if reached[4] is not None else None,
        "t_lv5_min": reached[5] / 60.0 if reached[5] is not None else None,
    }


def simulate_sunflower_xp_exact(cfg: LevelCurveConfig, duration_s: float = 1800.0, initial_delay_s: float = 7.75) -> Dict[str, Optional[float]]:
    """Exact cycle-based Sunflower XP pacing (no per-second rounding loss)."""
    xp = 0
    reached: Dict[int, Optional[float]] = {2: None, 3: None, 4: None, 5: None}
    t = initial_delay_s
    while t <= duration_s:
        lv = xp_to_level(xp, cfg)
        xp += cfg.sunflower_xp_per_drop
        new_lv = xp_to_level(xp, cfg)
        for target_lv in (2, 3, 4, 5):
            if reached[target_lv] is None and new_lv >= target_lv:
                reached[target_lv] = t
        lv = new_lv
        interval_s = (2425.0 * cfg.sun_interval_mult[lv - 1]) / TICKS_PER_SEC
        t += interval_s
    return {
        "final_xp": float(xp),
        "final_lv": float(xp_to_level(xp, cfg)),
        "t_lv2_min": reached[2] / 60.0 if reached[2] is not None else None,
        "t_lv3_min": reached[3] / 60.0 if reached[3] is not None else None,
        "t_lv4_min": reached[4] / 60.0 if reached[4] is not None else None,
        "t_lv5_min": reached[5] / 60.0 if reached[5] is not None else None,
    }


def simulate_attacker_xp_exact(
    cfg: LevelCurveConfig,
    plant: PlantSpec,
    zombie: ZombieSpec,
    zombie_lv: int,
    duration_s: float,
    combat_uptime: float = 1.0,
    num_targets_splash: int = 1,
) -> Dict[str, Optional[float]]:
    """Exact discrete damage-accumulator + kill-bonus XP pacing for attackers."""
    body_max, armor_max = zombie_stats(zombie, zombie_lv, cfg)
    eff_value = min(cfg.imp_value_cap, zombie.value) if zombie.id == "imp" else zombie.value
    total_s = int(duration_s)

    xp = 0
    dmg_accum = 0.0
    kill_progress = 0.0
    reached: Dict[int, Optional[float]] = {2: None, 3: None, 4: None, 5: None}

    for sec in range(1, total_s + 1):
        lv = xp_to_level(xp, cfg)
        dps = pure_dps(plant, lv, cfg) * combat_uptime
        primary_dmg = dps
        total_weighted_dmg = primary_dmg * (1.0 + cfg.splash_xp_weight * max(0, num_targets_splash - 1))
        dmg_accum += total_weighted_dmg
        dmg_xp = int(dmg_accum // cfg.damage_per_xp)
        dmg_accum -= dmg_xp * cfg.damage_per_xp

        kill_xp = 0
        kill_progress += primary_dmg
        ehp = body_max + armor_max
        while kill_progress >= ehp:
            kill_progress -= ehp
            kill_xp += cfg.kill_xp_per_value * eff_value

        # Per-second cap applies ONLY to damage-tick XP; kill bonus is uncapped.
        capped_dmg_xp = min(cfg.attacker_xp_cap_per_s, float(dmg_xp))
        xp += int(capped_dmg_xp) + kill_xp
        new_lv = xp_to_level(xp, cfg)
        for target_lv in (2, 3, 4, 5):
            if reached[target_lv] is None and new_lv >= target_lv:
                reached[target_lv] = float(sec)

    return {
        "final_xp": float(xp),
        "final_lv": float(xp_to_level(xp, cfg)),
        "t_lv2_min": reached[2] / 60.0 if reached[2] is not None else None,
        "t_lv3_min": reached[3] / 60.0 if reached[3] is not None else None,
        "t_lv4_min": reached[4] / 60.0 if reached[4] is not None else None,
        "t_lv5_min": reached[5] / 60.0 if reached[5] is not None else None,
    }


# ============================================================================
# Master-Balance Document Parity & Step-1 src/ Drift Checks
# ============================================================================

def check_master_balance_doc_parity(cfg: LevelCurveConfig, doc_path: str) -> List[str]:
    """Return list of mismatches between cfg and docs/balance/v2-master-balance.md."""
    if not os.path.exists(doc_path):
        return [f"Missing master balance doc: {doc_path}"]
    with open(doc_path, "r", encoding="utf-8") as f:
        text = f.read()

    mismatches: List[str] = []
    checks = [
        ("XP thresholds", " / ".join(str(x) for x in cfg.xp_thresholds), r"0\s*/\s*160\s*/\s*480\s*/\s*1100\s*/\s*2400"),
        ("DAMAGE_PER_XP", str(cfg.damage_per_xp), rf"per\s+\*\*`{cfg.damage_per_xp}`\*\*"),
        ("Attacker Lv.5 dmg", f"{cfg.attacker_dmg_mult[-1]:.2f}", r"\*\*Lv\.5\*\*\s*\|\s*`1\.20×`"),
        ("Attacker Lv.5 int", f"{cfg.attacker_interval_mult[-1]:.2f}", r"\*\*Lv\.5\*\*\s*\|\s*`1\.20×`\s*\|\s*`0\.85×`"),
        ("Zombie Lv.5 body", f"{cfg.zombie_body_hp_mult[-1]:.2f}", r"\*\*Lv\.5\*\*\s*\|\s*`1\.46×`\s*\|\s*`1\.45×`"),
        ("Sun Lv.5 int", f"{cfg.sun_interval_mult[-1]:.2f}", r"\*\*Lv\.5\*\*\s*\|\s*`0\.84×`"),
        ("Wall Lv.5 HP", f"{cfg.wall_hp_mult[-1]:.2f}", r"\*\*Lv\.5\*\*\s*\|\s*`1\.55×`"),
        ("Ice Fume 30 / 1.50s", "30/1.50s=20.0", r"`30`\s*/\s*`1\.50s`\s*\(\*\*`20\.0 DPS`\*\*\)"),
        ("Butter Gloom 4x30 + 30", "130/2.00s=65.0", r"4×30`\s*/\s*`2\.00s`\s*\+.*`\+30`.*`65\.0 DPS`"),
        ("Super Pult 500 sun", "500", r"超级投手.*\*\*`500`\*\*"),
        ("Super Pult 80+32+44+33.0", "189.0/2.90s", r"`80\+32\+44\+33\.0`\s*/\s*`2\.90s`"),
        ("Tri-Frost 700 sun", "700", r"寒冰超级投手.*\*\*`700`\*\*"),
        ("Tri-Frost 120+48+64+48.0", "280.0/2.90s", r"`120\+48\+64\+48\.0`\s*/\s*`2\.90s`"),
        ("Ice Gloom 300 sun", "300", r"寒冰忧郁菇.*\*\*`300`\*\*"),
        ("Ice Gloom 4x30 / 2.00s", "4x30/2.00s", r"4×30`\s*/\s*`2\.00s"),
        ("Sun Pumpkin 175 sun", "175", r"阳光南瓜.*\*\*`175`\*\*"),
        ("Sun Pumpkin 4000 HP & 20.2s", "4000/20.2s", r"\*\*阳光南瓜\*\*\s*\(`4000`\).*25 / 20\.2s"),
        ("Sun Pumpkin 32.8 HP/s max sustain", "32.8", r"32\.8 HP/s"),
        ("Sunflower +35 XP", "35", r"\+35 XP`\*\*\s*per natural sun drop"),
    ]
    for label, expected, pattern in checks:
        if not re.search(pattern, text):
            mismatches.append(f"Doc parity drift on {label} (expected {expected})")
    return mismatches


def inspect_step1_src_drift() -> List[str]:
    """Read-only informational comparison between current Step-1 src/ and v2.0 spec."""
    notes: List[str] = []
    if os.path.exists(DEFAULT_LEVELING_CPP):
        with open(DEFAULT_LEVELING_CPP, "r", encoding="utf-8") as f:
            cpp = f.read()
        m_dmg = re.search(r"kPlantDamageMult\s*=\s*\{([^}]+)\}", cpp)
        m_int = re.search(r"kPlantIntervalMult\s*=\s*\{([^}]+)\}", cpp)
        if m_dmg and m_int:
            notes.append(f"Step-1 src/ still at kPlantDamageMult={{{m_dmg.group(1).strip()}}}, kPlantIntervalMult={{{m_int.group(1).strip()}}} (Lv.5 raw = 1.68x vs v2.0 1.41x).")
        if "GetZombieHealthMult(int theLevel)\n{\n\t(void)theLevel;\n\treturn 1.0f;" in cpp:
            notes.append("Step-1 src/ Zombie leveling locked 1.00x (pending Step 3).")
    if os.path.exists(DEFAULT_LEVELING_H):
        with open(DEFAULT_LEVELING_H, "r", encoding="utf-8") as f:
            hdr = f.read()
        m_dxp = re.search(r"DAMAGE_PER_XP\s*=\s*(\d+)", hdr)
        if m_dxp and m_dxp.group(1) != "15":
            notes.append(f"Step-1 src/ DAMAGE_PER_XP={m_dxp.group(1)} (v2.0 spec = 15).")
    if os.path.exists(DEFAULT_PLANT_CPP):
        with open(DEFAULT_PLANT_CPP, "r", encoding="utf-8") as f:
            pcpp = f.read()
        if "std::max(165, aNextLaunch)" in pcpp:
            notes.append("Plant.cpp:1010 floors SEED_GLOOMSHROOM interval at 165 cs (ok for vanilla 170 cs & Ice Gloom Lv.5 179 cs).")
        if "GrantLevelXp(6)" in pcpp:
            notes.append("Plant.cpp:1110/1115 grants +6 XP/sun (v2.0 spec = +35 XP/sun, Twin +22/sun).")
    return notes


# ============================================================================
# Gate Runners (All 8 Mandatory Gates + Vanilla Baseline + Stage Sweep)
# ============================================================================

def run_vanilla_baseline(plants: Dict[str, PlantSpec], zombies: Dict[str, ZombieSpec], cfg: LevelCurveConfig, seed: int) -> List[str]:
    rows = [
        "| Plant | Cost | Base DPS | Basic (270) | Cone (640) | Bucket (1370) | Football (1670) | Garg (3000) |",
        "| :--- | :---: | :---: | :---: | :---: | :---: | :---: | :---: |",
    ]
    baseline_plants = [
        "peashooter", "repeater", "snow_pea", "fume_shroom",
        "gloom_shroom", "cabbage_pult", "kernel_pult", "winter_melon",
    ]
    for pid in baseline_plants:
        p = plants[pid]
        d = pure_dps(p, 1, cfg)
        ttks = [
            f"{simulate_ttk(tuple([(p, 1)]), zombies[zid], 1, cfg, seed=seed):.2f}s"
            for zid in ("basic", "conehead", "buckethead", "football", "gargantuar")
        ]
        rows.append(f"| {p.name_en} | {p.total_sun} | {d:.1f} | " + " | ".join(ttks) + " |")
    rows.append("")
    rows.append(
        "Vanilla Economy & Walls: "
        f"Sunflower `{simulate_sun_economy(plants['sunflower'], 1, cfg):.3f} sun/s`, "
        f"Twin Sunflower `{simulate_sun_economy(plants['twin_sunflower'], 1, cfg):.3f} sun/s`, "
        f"Wall-nut/Pumpkin `{simulate_wall_survival(plants['wall_nut'], 1, cfg):.1f}s`, "
        f"Tall-nut `{simulate_wall_survival(plants['tall_nut'], 1, cfg):.1f}s`."
    )
    return rows


def gate_1_attacker_power_budget(plants: Dict[str, PlantSpec], cfg: LevelCurveConfig) -> GateResult:
    attacker_ids = [
        "peashooter", "repeater", "snow_pea", "fume_shroom", "gloom_shroom",
        "cabbage_pult", "kernel_pult", "melon_pult", "winter_melon",
        "spikeweed", "spikerock",
        "ice_fume", "ice_gloom", "butter_gloom", "cab_corn", "super_pult", "tri_frost",
    ]
    # Measure solo worst-case freeze/butter uptimes from exact 100 Hz CC sim.
    ice_gloom_solo_fu = simulate_cc_uptime([(plants["ice_gloom"], 5, 0)], is_heavy=False, cfg=cfg)["freeze_uptime"]
    ice_gloom_team_fu = simulate_cc_uptime(
        [(plants["ice_fume"], 5, 0), (plants["ice_gloom"], 5, 45), (plants["tri_frost"], 5, 90)],
        is_heavy=False, cfg=cfg,
    )["freeze_uptime"]
    butter_gloom_solo_bu = simulate_cc_uptime([(plants["butter_gloom"], 5, 0)], is_heavy=False, cfg=cfg)["butter_uptime"]
    butter_gloom_4x_bu = simulate_cc_uptime(
        [(plants["butter_gloom"], 5, i * 127) for i in range(4)], is_heavy=False, cfg=cfg,
    )["butter_uptime"]

    details = [
        "| Plant | Lv.1 DPS | Lv.5 Pure DPS | Pure Mult | Lv.5 Trait Mult (Solo) | Status |",
        "| :--- | :---: | :---: | :---: | :---: | :---: |",
    ]
    warnings: List[str] = []
    passed = True
    max_pure = 0.0
    max_trait = 0.0

    for pid in attacker_ids:
        p = plants[pid]
        d1 = pure_dps(p, 1, cfg)
        d5 = pure_dps(p, 5, cfg)
        pm = d5 / d1
        tm = effective_trait_dps_mult(
            p, 5, cfg,
            target_shielded=True,
            target_helm=True,
            target_heavy=True,
            freeze_uptime=ice_gloom_solo_fu,
            butter_uptime=butter_gloom_solo_bu,
        )
        ok = (pm <= cfg.gate_pure_dps_lv5_max) and (tm <= cfg.gate_trait_dps_lv5_max)
        if not ok:
            passed = False
        max_pure = max(max_pure, pm)
        max_trait = max(max_trait, tm)
        details.append(f"| {p.name_en} | {d1:.2f} | {d5:.2f} | {pm:.3f}x | {tm:.3f}x | {'PASS' if ok else 'FAIL'} |")

    # Team synergy stacking inflation guard (worst-case CC uptime)
    ig_team_tm = effective_trait_dps_mult(plants["ice_gloom"], 5, cfg, freeze_uptime=ice_gloom_team_fu)
    bg_team_tm = effective_trait_dps_mult(plants["butter_gloom"], 5, cfg, butter_uptime=butter_gloom_4x_bu)
    if ig_team_tm > cfg.gate_trait_dps_lv5_max:
        warnings.append(
            f"Team synergy warning: Ice Gloom Lv.5 w/ Ice Fume + Tri-Frost (freeze uptime {ice_gloom_team_fu*100:.1f}%) "
            f"reaches {ig_team_tm:.3f}x effective DPS (vs {cfg.gate_trait_dps_lv5_max:.2f}x cap)."
        )
    if bg_team_tm > cfg.gate_trait_dps_lv5_max:
        warnings.append(
            f"Team synergy warning: Butter Gloom Lv.5 w/ 4x Butter Gloom (stun uptime {butter_gloom_4x_bu*100:.1f}%) "
            f"reaches {bg_team_tm:.3f}x effective DPS (vs {cfg.gate_trait_dps_lv5_max:.2f}x cap)."
        )
    details.append(
        f"\nTeam CC-uptime check: Ice Gloom Lv.5 @ {ice_gloom_team_fu*100:.1f}% freeze -> `{ig_team_tm:.3f}x`; "
        f"Butter Gloom Lv.5 @ {butter_gloom_4x_bu*100:.1f}% stun -> `{bg_team_tm:.3f}x`."
    )

    return GateResult(
        "G1", "Attacker Power Budget (Lv.5)", passed,
        f"max pure `{max_pure:.3f}x` (<= {cfg.gate_pure_dps_lv5_max:.2f}x), max solo trait `{max_trait:.3f}x` (<= {cfg.gate_trait_dps_lv5_max:.2f}x)",
        details, warnings,
    )


def gate_2_symmetrical_ttk(plants: Dict[str, PlantSpec], zombies: Dict[str, ZombieSpec], cfg: LevelCurveConfig, seed: int) -> GateResult:
    # (comp_label, [(plant_id, count)], zombie_id, is_strict_basic_or_garg, is_bucket_counter)
    scenarios = [
        ("1x Peashooter", [("peashooter", 1)], "basic", True, False),
        ("1x Snow Pea", [("snow_pea", 1)], "basic", True, False),
        ("1x Cabbage-pult", [("cabbage_pult", 1)], "basic", True, False),
        ("1x Fume-shroom", [("fume_shroom", 1)], "basic", True, False),
        ("1x Repeater", [("repeater", 1)], "conehead", False, False),
        ("2x Fume-shroom", [("fume_shroom", 2)], "buckethead", False, True),
        ("1x Winter Melon", [("winter_melon", 1)], "buckethead", False, True),
        ("1x Repeater (non-ctr)", [("repeater", 1)], "buckethead", False, False),
        ("2x Fume-shroom", [("fume_shroom", 2)], "football", False, False),
        ("1x Winter Melon", [("winter_melon", 1)], "football", False, False),
        ("2x Winter Melon", [("winter_melon", 2)], "gargantuar", True, False),
        ("1x Gloom-shroom", [("gloom_shroom", 1)], "gargantuar", True, False),
        ("1x Super Pult", [("super_pult", 1)], "gargantuar", True, False),
        ("1x Tri-Frost Pult", [("tri_frost", 1)], "gargantuar", True, False),
    ]
    # Use multi-seed mean for RNG lobbers (Kernel / Super Pult / Tri-Frost).
    rng_seeds = [seed + i for i in range(1, 21)]

    def mean_ttk(comp: List[Tuple[str, int]], zid: str, lv: int) -> float:
        spec_list = [(plants[pid], lv) for pid, cnt in comp for _ in range(cnt)]
        uses_rng = any(plants[pid].role in ("kernel", "fusion_cab_corn", "fusion_super_pult", "fusion_tri_frost") for pid, _ in comp)
        if not uses_rng:
            return simulate_ttk(spec_list, zombies[zid], lv, cfg, seed=seed)
        return sum(simulate_ttk(spec_list, zombies[zid], lv, cfg, seed=s) for s in rng_seeds) / len(rng_seeds)

    details = [
        "| Comp vs Zombie | Lv.1 TTK | Lv.3 TTK (ratio) | Lv.5 TTK (ratio) | Band | Status |",
        "| :--- | :---: | :---: | :---: | :---: | :---: |",
    ]
    passed = True
    worst_low = 99.0
    worst_high = 0.0

    for label, comp, zid, is_strict, is_bucket_ctr in scenarios:
        t1 = mean_ttk(comp, zid, 1)
        t3 = mean_ttk(comp, zid, 3)
        t5 = mean_ttk(comp, zid, 5)
        r3, r5 = t3 / t1, t5 / t1
        worst_low = min(worst_low, r3, r5)
        worst_high = max(worst_high, r3, r5)

        lo, hi = cfg.gate_ttk_prompt_min, cfg.gate_ttk_prompt_max
        if is_strict:
            lo = max(lo, cfg.gate_ttk_strict_min)
            hi = min(hi, cfg.gate_ttk_strict_max)
        elif is_bucket_ctr:
            hi = min(hi, cfg.gate_ttk_bucket_counter_max)

        ok = (lo <= r3 <= hi) and (lo <= r5 <= hi)
        if not ok:
            passed = False
        band = f"{lo:.2f}-{hi:.2f}x"
        details.append(f"| {label} vs {zombies[zid].name} | {t1:.2f}s | {t3:.2f}s ({r3:.3f}x) | {t5:.2f}s ({r5:.3f}x) | {band} | {'PASS' if ok else 'FAIL'} |")

    return GateResult(
        "G2", "Symmetrical TTK Stability (Lv.1/3/5)", passed,
        f"ratio span `{worst_low:.3f}x - {worst_high:.3f}x` across all 14 matchups",
        details,
    )


def gate_3_sun_economy(plants: Dict[str, PlantSpec], cfg: LevelCurveConfig) -> GateResult:
    details = [
        "| Producer | Lv.1 sun/s | Lv.2 sun/s | Lv.3 sun/s | Lv.4 sun/s | Lv.5 sun/s | Lv.5/Lv.1 | Status |",
        "| :--- | :---: | :---: | :---: | :---: | :---: | :---: | :---: |",
    ]
    passed = True
    max_ratio = 0.0
    for pid in ("sunflower", "twin_sunflower", "sun_shroom"):
        p = plants[pid]
        rates = [simulate_sun_economy(p, lv, cfg) for lv in range(1, 6)]
        ratio = rates[4] / rates[0]
        max_ratio = max(max_ratio, ratio)
        ok = ratio <= cfg.gate_sun_lv5_max
        if not ok:
            passed = False
        details.append(
            f"| {p.name_en} | " + " | ".join(f"{r:.3f}" for r in rates) + f" | {ratio:.3f}x | {'PASS' if ok else 'FAIL'} |"
        )
    mature_lv3 = cfg.sunshroom_mature_s_lv1 * cfg.sunshroom_mature_mult_lv3
    details.append(f"\nSun-shroom mature time: Lv.1 `{cfg.sunshroom_mature_s_lv1:.0f}s` -> Lv.3 `{mature_lv3:.0f}s`.")

    # Sun Pumpkin economy bound check (defense+eco fusion, 175 Sun; verify bounded sun/s per Sun).
    sp = plants["sun_pumpkin"]
    sp_rates = [simulate_sun_economy(sp, lv, cfg) for lv in range(1, 6)]
    sp_eff_lv5 = sp_rates[4] / sp.total_sun
    twin_eff_lv5 = simulate_sun_economy(plants["twin_sunflower"], 5, cfg) / plants["twin_sunflower"].total_sun
    sf_eff_lv5 = simulate_sun_economy(plants["sunflower"], 5, cfg) / plants["sunflower"].total_sun
    sp_eco_ok = (sp_rates[4] <= simulate_sun_economy(plants["twin_sunflower"], 5, cfg)) and (sp_eff_lv5 < twin_eff_lv5)
    if not sp_eco_ok:
        passed = False
    details.append(
        f"Sun Pumpkin (175 Sun, defense+eco): "
        + " / ".join(f"{r:.3f}" for r in sp_rates)
        + f" sun/s (Lv.5 `{sp_eff_lv5:.4f}` sun/s/Sun < Twin `{twin_eff_lv5:.4f}` < SF `{sf_eff_lv5:.4f}` — {'PASS' if sp_eco_ok else 'FAIL'})."
    )
    return GateResult(
        "G3", "Sun Economy Ceiling (Lv.5/Lv.1)", passed,
        f"max `{max_ratio:.3f}x` (<= {cfg.gate_sun_lv5_max:.2f}x)",
        details,
    )


def gate_4_wall_survival(plants: Dict[str, PlantSpec], cfg: LevelCurveConfig) -> GateResult:
    details = [
        "| Wall | Lv.1 | Lv.2 | Lv.3 | Lv.4 | Lv.5 | Band | Status |",
        "| :--- | :---: | :---: | :---: | :---: | :---: | :---: | :---: |",
    ]
    warnings: List[str] = []
    passed = True
    checks = [
        ("wall_nut", cfg.gate_wall_nut_min_s, cfg.gate_wall_nut_max_s),
        ("pumpkin", cfg.gate_wall_nut_min_s, cfg.gate_wall_nut_max_s),
        ("tall_nut", cfg.gate_tall_nut_min_s, cfg.gate_tall_nut_max_s),
    ]
    for pid, lo, hi in checks:
        w = plants[pid]
        times = [simulate_wall_survival(w, lv, cfg) for lv in range(1, 6)]
        ok = all(lo <= t <= hi for t in times)
        if not ok:
            passed = False
        details.append(
            f"| {w.name_en} | " + " | ".join(f"{t:.1f}s" for t in times) + f" | {lo:.0f}-{hi:.0f}s | {'PASS' if ok else 'FAIL'} |"
        )

    # Sun Pumpkin anti-immortality sustain audit (must stay strictly below single-zombie chew 100->124 HP/s).
    sp = plants["sun_pumpkin"]
    sp_rows: List[str] = []
    sp_ok_all = True
    for lv in range(1, 6):
        hp = round_half_away(sp.base_hp * cfg.wall_hp_mult[lv - 1])
        int_s = round_half_away(cfg.sun_pumpkin_interval_cs * cfg.sun_interval_mult[lv - 1]) / TICKS_PER_SEC
        passive = cfg.sun_pumpkin_regen_lv5 if lv >= 5 else cfg.sun_pumpkin_regen_lv1
        drop_heal = cfg.sun_pumpkin_drop_heal_lv3 if lv >= 3 else cfg.sun_pumpkin_drop_heal_lv1
        inner_heal = cfg.sun_pumpkin_inner_heal_lv3 if lv >= 3 else cfg.sun_pumpkin_inner_heal_lv1
        sustain = passive + drop_heal / int_s
        chew = 100.0 * cfg.zombie_eat_mult[lv - 1]
        net_dmg = chew - sustain
        ok_lv = net_dmg > 0.0 and sustain < 0.40 * chew
        if not ok_lv:
            sp_ok_all = False
            passed = False
        surv_s = hp / net_dmg if net_dmg > 0 else float("inf")
        sp_rows.append(
            f"Lv.{lv}: `{hp} HP`, `{int_s:.2f}s`, sustain `{sustain:.2f} HP/s` << chew `{chew:.0f} HP/s` "
            f"(net `{net_dmg:.2f} HP/s`, `{surv_s:.1f}s`, inner `+{inner_heal}`)"
        )
    details.append(
        f"\nSun Pumpkin anti-immortality check ({'PASS' if sp_ok_all else 'FAIL'} — sustain < 40% single-zombie chew):\n"
        + "\n".join(f"- {row}" for row in sp_rows)
    )

    # Note interaction of Lv.3 6 dmg/s thorns vs a single Basic zombie
    if 89.3 * cfg.wall_thorns_dps_lv3 >= round_half_away(270 * cfg.zombie_body_hp_mult[2]):
        warnings.append("Note: Lv.3 Tall-nut (6 dmg/s thorns) kills a lone Lv.3 Basic (329 HP) in ~54.8s before the wall falls; raw chew band uses sustained 100->124 HP/s.")
    return GateResult(
        "G4", "Wall Survival Band (Same-Lv Single Bite)", passed,
        "Wall-nut/Pumpkin 40.0-50.0s, Tall-nut 80.0-100.0s",
        details, warnings,
    )


def gate_5_fusion_cost_honesty(plants: Dict[str, PlantSpec], cfg: LevelCurveConfig) -> GateResult:
    fusion_ids = ["ice_fume", "ice_gloom", "butter_gloom", "cab_corn", "super_pult", "tri_frost"]
    peer_map = {
        "ice_fume": ("snow_pea", "Snow Pea"),
        "ice_gloom": ("gloom_shroom", "Gloom-shroom"),
        "butter_gloom": ("gloom_shroom", "Gloom-shroom"),
        "cab_corn": ("cabbage_pult", "Cabbage-pult"),
        "super_pult": ("melon_pult", "Melon-pult"),
        "tri_frost": ("winter_melon", "Winter Melon"),
    }
    details = [
        "| Fusion | Cost | Lv.1 DPS | Comb. Ing. DPS | Fusion DPS/Sun | Ing. DPS/Sun | Ratio (vs Comb.) | Peer Ratio | Status |",
        "| :--- | :---: | :---: | :---: | :---: | :---: | :---: | :---: | :---: |",
    ]
    warnings: List[str] = []
    passed = True
    failed_items: List[str] = []

    for fid in fusion_ids:
        f = plants[fid]
        fdps = pure_dps(f, 1, cfg)
        f_eff = fdps / f.total_sun
        ing_sun = sum(s for _, s, _ in f.ingredients)
        ing_dps = sum(d for _, _, d in f.ingredients)
        ing_eff = ing_dps / ing_sun
        comb_ratio = f_eff / ing_eff

        peer_id, peer_name = peer_map[fid]
        peer_eff = pure_dps(plants[peer_id], 1, cfg) / plants[peer_id].total_sun
        peer_ratio = f_eff / peer_eff

        ok = (ing_sun == f.total_sun) and (comb_ratio <= cfg.gate_fusion_dps_per_sun_ratio_max)
        if fid == "tri_frost":
            dps_ratio = fdps / ing_dps
            ok = ok and (cfg.gate_trifrost_dps_ratio_min <= dps_ratio <= cfg.gate_trifrost_dps_ratio_max)
        if not ok:
            passed = False
            failed_items.append(f"{f.name_en} ({comb_ratio:.3f}x vs combined)")

        if fid == "ice_gloom" and comb_ratio > cfg.gate_fusion_dps_per_sun_ratio_max:
            warnings.append(
                f"Ice Gloom-shroom costs 300 Sun (225 Gloom + 75 Ice) and deals {fdps:.2f} DPS "
                f"({f_eff:.4f} DPS/Sun vs combined 40.0/300={ing_eff:.4f} -> {comb_ratio:.3f}x > {cfg.gate_fusion_dps_per_sun_ratio_max:.2f}x). "
                "Vs Gloom-shroom alone (0.1778 DPS/Sun) it IS fair (0.947x). Suggest either raising Ice Gloom interval to 2.10s / dmg 23x4 (~43.8 DPS = 1.095x) or clarifying Gate #5 peer wording."
            )

        details.append(
            f"| {f.name_en} | {f.total_sun} | {fdps:.2f} | {ing_dps:.2f} | {f_eff:.4f} | {ing_eff:.4f} | "
            f"{comb_ratio:.3f}x | {peer_ratio:.3f}x vs {peer_name} | {'PASS' if ok else 'FAIL'} |"
        )

    # Splash-adjusted Tri-Frost check (1 primary + 2 adjacent splash targets: Mother 40 + Mini 20 = 60)
    tf_spl = pure_dps(plants["tri_frost"], 1, cfg) + (2 * (40.0 + 20.0)) / 2.90
    ing_spl = (80.0 / 3.0 + 40.0 / 3.0 + 25.0 / 3.0) + (2 * 26.0) / 3.00
    details.append(
        f"\nTri-Frost Pult 3-target splash-adjusted DPS (Lv.1): `{tf_spl:.2f}` vs ingredients `{ing_spl:.2f}` (`{tf_spl/ing_spl:.3f}x`)."
    )

    summary = "all fusions honest" if passed else ("FAIL: " + ", ".join(failed_items))
    return GateResult("G5", "Fusion Cost Honesty (DPS/Sun)", passed, summary, details, warnings)


def gate_6_zero_stunlock(plants: Dict[str, PlantSpec], cfg: LevelCurveConfig) -> GateResult:
    # Stagger 4x Butter Gloom across the FULL 3-volley butter cycle (600 cs @ Lv.1, 510 cs @ Lv.5)
    # to test true worst-case staggered coverage, not single-volley clustering.
    bg_lv1_stagger = [i * 150 for i in range(4)]
    bg_lv5_stagger = [i * 127 for i in range(4)]
    cases = [
        ("Ice Fume + Ice Gloom + Tri-Frost (Lv.1)", [("ice_fume", 1, 0), ("ice_gloom", 1, 45), ("tri_frost", 1, 90)], False, "freeze_uptime", cfg.gate_freeze_uptime_max),
        ("Ice Fume + Ice Gloom + Tri-Frost (Lv.5)", [("ice_fume", 5, 0), ("ice_gloom", 5, 45), ("tri_frost", 5, 90)], False, "freeze_uptime", cfg.gate_freeze_uptime_max),
        ("Ice Fume + Ice Gloom + Tri-Frost (Lv.5, Garg)", [("ice_fume", 5, 0), ("ice_gloom", 5, 45), ("tri_frost", 5, 90)], True, "freeze_uptime", cfg.gate_freeze_uptime_max),
        ("4x Butter Gloom (Lv.1, Normal, 3-volley stag)", [("butter_gloom", 1, d) for d in bg_lv1_stagger], False, "butter_uptime", cfg.gate_butter_normal_uptime_max),
        ("4x Butter Gloom (Lv.5, Normal, 3-volley stag)", [("butter_gloom", 5, d) for d in bg_lv5_stagger], False, "butter_uptime", cfg.gate_butter_normal_uptime_max),
        ("4x Butter Gloom (Lv.5, Garg, 3-volley stag)", [("butter_gloom", 5, d) for d in bg_lv5_stagger], True, "butter_uptime", cfg.gate_butter_heavy_uptime_max),
        ("Single Ice Fume (Lv.5, Garg)", [("ice_fume", 5, 0)], True, "freeze_uptime", cfg.gate_freeze_uptime_max),
        ("Single Ice Gloom (Lv.5, Garg)", [("ice_gloom", 5, 0)], True, "freeze_uptime", cfg.gate_freeze_uptime_max),
        ("Single Butter Gloom (Lv.5, Garg)", [("butter_gloom", 5, 0)], True, "butter_uptime", cfg.gate_butter_heavy_uptime_max),
    ]
    details = [
        "| Setup | Chill | Freeze | Butter | Any Hard CC | Limit | Status |",
        "| :--- | :---: | :---: | :---: | :---: | :---: | :---: |",
    ]
    warnings: List[str] = []
    passed = True

    for label, specs, is_heavy, metric, limit in cases:
        res = simulate_cc_uptime([(plants[pid], lv, d) for pid, lv, d in specs], is_heavy=is_heavy, cfg=cfg, immune_starts_after_end=True)
        val = res[metric]
        ok = val <= limit
        if not ok:
            passed = False
        details.append(
            f"| {label} | {res['chill_uptime']*100:.1f}% | {res['freeze_uptime']*100:.1f}% | "
            f"{res['butter_uptime']*100:.1f}% | {res['any_hard_cc_uptime']*100:.1f}% | <= {limit*100:.0f}% | {'PASS' if ok else 'FAIL'} |"
        )

    # Diagnostic check: what if Step 5 mistakenly starts immunity ON application instead of AFTER CC ends?
    alt_bg_norm = simulate_cc_uptime(
        [(plants["butter_gloom"], 5, d) for d in bg_lv5_stagger],
        is_heavy=False, cfg=cfg, immune_starts_after_end=False,
    )["butter_uptime"]
    alt_bg_garg = simulate_cc_uptime(
        [(plants["butter_gloom"], 5, d) for d in bg_lv5_stagger],
        is_heavy=True, cfg=cfg, immune_starts_after_end=False,
    )["butter_uptime"]
    alt_ice_trio = simulate_cc_uptime(
        [(plants["ice_fume"], 5, 0), (plants["ice_gloom"], 5, 45), (plants["tri_frost"], 5, 90)],
        is_heavy=False, cfg=cfg, immune_starts_after_end=False,
    )["freeze_uptime"]
    breach = (alt_bg_norm > cfg.gate_butter_normal_uptime_max) or (alt_bg_garg > cfg.gate_butter_heavy_uptime_max)
    verdict_note = "BREACHES 42%/22% limits!" if breach else "within limits"
    warnings.append(
        f"Step-5 implementation invariant: mButterStunImmuneTimer / mFrostFreezeImmuneTimer semantics check — "
        f"if started ON apply (instead of AFTER CC ends), 4x Butter Gloom Lv.5 (full 3-volley stagger) hits "
        f"{alt_bg_norm*100:.1f}% Normal / {alt_bg_garg*100:.1f}% Garg ({verdict_note}); Ice Trio hits {alt_ice_trio*100:.1f}% freeze."
    )

    # Cross-fusion hard-CC stack diagnostic (informational)
    combo_garg = simulate_cc_uptime(
        [(plants["ice_fume"], 5, 0), (plants["ice_gloom"], 5, 45), (plants["tri_frost"], 5, 90)]
        + [(plants["butter_gloom"], 5, d) for d in bg_lv5_stagger],
        is_heavy=True, cfg=cfg, immune_starts_after_end=True,
    )
    combo_norm = simulate_cc_uptime(
        [(plants["ice_fume"], 5, 0), (plants["ice_gloom"], 5, 45), (plants["tri_frost"], 5, 90)]
        + [(plants["butter_gloom"], 5, d) for d in bg_lv5_stagger],
        is_heavy=False, cfg=cfg, immune_starts_after_end=True,
    )
    if combo_norm["any_hard_cc_uptime"] > 0.50:
        warnings.append(
            f"Combined Ice Trio + 4x Butter Gloom (1450+ Sun) reaches {combo_norm['any_hard_cc_uptime']*100:.1f}% "
            f"combined hard-CC on Normal ({combo_garg['any_hard_cc_uptime']*100:.1f}% on Gargantuar) because Frost & Butter use separate immunity timers."
        )

    return GateResult(
        "G6", "Zero Stunlock Proof (100 Hz CC Sim)", passed,
        "post-CC immunity keeps Freeze <= 45% and 4x Butter <= 42% Normal / <= 22% Heavy",
        details, warnings,
    )


def gate_7_uncapped_instants(zombies: Dict[str, ZombieSpec], cfg: LevelCurveConfig) -> GateResult:
    instant_dmg = 1800
    checks = [
        ("buckethead", 5, 1989, 189),
        ("zomboni", 5, 1971, 171),
        ("football", 5, 2424, 624),
        ("gargantuar", 5, 4380, 2580),
        ("giga_garg", 5, 8760, 6960),
        ("boss", 5, 40000, 38200),  # level-locked at Lv.1
    ]
    details = [
        "| Target (Lv.5) | Total EHP | Damage Applied | Remaining HP | % Max HP | Status |",
        "| :--- | :---: | :---: | :---: | :---: | :---: |",
    ]
    passed = True
    for zid, lv, exp_ehp, exp_rem in checks:
        z = zombies[zid]
        body, armor = zombie_stats(z, lv, cfg)
        total = body + armor
        # Explosive instants hit armor->body with full overflow and bypass Lv.3 non-piercing direct DR.
        body_after, armor_after = apply_damage_to_zombie(
            body, armor, z.armor_kind, instant_dmg, is_piercing=False, zombie_lv=lv, cfg=cfg,
            bypass_armor_dr=True,
        )
        rem = body_after + armor_after
        dealt = total - rem
        ok = (total == exp_ehp) and (dealt == instant_dmg) and (rem == exp_rem)
        if not ok:
            passed = False
        details.append(
            f"| {z.name} | {total} | {dealt} | {rem} | {dealt / total * 100:.1f}% | {'PASS' if ok else 'FAIL'} |"
        )
    return GateResult(
        "G7", "Zero Fake % Max-HP Single-Hit Caps", passed,
        "exact uncapped 1800 dmg on Lv.5 Bucket/Zomboni/Football/Garg/Giga-Garg & locked Boss",
        details,
    )


def gate_8_xp_pacing(plants: Dict[str, PlantSpec], zombies: Dict[str, ZombieSpec], cfg: LevelCurveConfig) -> GateResult:
    # Steady-state Section 7 Gate #8 checks
    pea_steady = simulate_attacker_xp_exact(cfg, plants["peashooter"], zombies["basic"], 1, 2400.0, combat_uptime=1.0)
    sun_steady = simulate_sunflower_xp_exact(cfg, duration_s=1800.0, initial_delay_s=7.75)
    wall_steady = simulate_plant_xp_timeline("wall", cfg, 1800.0, combat_uptime=1.0, wall_dps_taken=50.0)
    chomp_steady = simulate_plant_xp_timeline("chomper", cfg, 1800.0, combat_uptime=1.0, chomper_swallows_per_min=1.5)
    mag_steady = simulate_plant_xp_timeline("magnet", cfg, 1800.0, combat_uptime=1.0, magnet_steals_per_min=4.0)

    # Adventure short 2-flag (~3.0 min), 3-flag (~5.0 min), and Endless 8-flag (~18 min)
    adv_2flag_pea = simulate_attacker_xp_exact(cfg, plants["peashooter"], zombies["conehead"], 1, 180.0, combat_uptime=0.65)
    adv_3flag_pea = simulate_attacker_xp_exact(cfg, plants["peashooter"], zombies["conehead"], 2, 300.0, combat_uptime=0.70)
    adv_2flag_sun = simulate_sunflower_xp_exact(cfg, duration_s=180.0, initial_delay_s=7.75)
    endless_gloom = simulate_attacker_xp_exact(cfg, plants["gloom_shroom"], zombies["buckethead"], 4, 1200.0, combat_uptime=0.85, num_targets_splash=3)
    endless_wmelon = simulate_attacker_xp_exact(cfg, plants["winter_melon"], zombies["gargantuar"], 4, 1200.0, combat_uptime=0.90, num_targets_splash=3)

    def fmt(v: Optional[float]) -> str:
        return f"{v:.2f}m" if v is not None else ">max"

    def in_range(v: Optional[float], lo: float, hi: Optional[float]) -> bool:
        if v is None:
            return hi is None
        return v >= lo and (hi is None or v <= hi)

    checks = [
        ("Peashooter Lv.2 (steady)", pea_steady["t_lv2_min"], 1.5, 3.5),
        ("Peashooter Lv.3 (steady)", pea_steady["t_lv3_min"], 4.0, 7.0),
        ("Peashooter Lv.5 (steady)", pea_steady["t_lv5_min"], 10.0, None),
        ("Sunflower Lv.2 (exact)", sun_steady["t_lv2_min"], 1.5, 2.5),
        ("Sunflower Lv.3 (exact)", sun_steady["t_lv3_min"], 4.0, 6.0),
        ("Sunflower Lv.5 (exact)", sun_steady["t_lv5_min"], 18.0, None),
        ("Wall-nut Lv.5 (50 HP/s)", wall_steady["t_lv5_min"], 9.0, None),
        ("Chomper Lv.5 (1.5/min)", chomp_steady["t_lv5_min"], 9.0, None),
        ("Magnet Lv.5 (4.0/min)", mag_steady["t_lv5_min"], 9.0, None),
    ]

    details = [
        "| Plant / Scenario | T->Lv.2 | T->Lv.3 | T->Lv.4 | T->Lv.5 | Rule | Status |",
        "| :--- | :---: | :---: | :---: | :---: | :---: | :---: |",
    ]
    warnings: List[str] = []
    passed = True

    row_data = [
        ("Peashooter (steady Basic)", pea_steady, "Lv2 1.5-3.5m / Lv3 4-7m / Lv5 >=10m",
         in_range(pea_steady["t_lv2_min"], 1.5, 3.5) and in_range(pea_steady["t_lv3_min"], 4.0, 7.0) and in_range(pea_steady["t_lv5_min"], 10.0, None)),
        ("Sunflower (exact drops)", sun_steady, "Lv2 1.5-2.5m / Lv3 4-6m / Lv5 >=18m",
         in_range(sun_steady["t_lv2_min"], 1.5, 2.5) and in_range(sun_steady["t_lv3_min"], 4.0, 6.0) and in_range(sun_steady["t_lv5_min"], 18.0, None)),
        ("Wall-nut (50 HP/s steady)", wall_steady, "Lv5 >=9.0m", in_range(wall_steady["t_lv5_min"], 9.0, None)),
        ("Chomper (1.5 sw/min)", chomp_steady, "Lv5 >=9.0m", in_range(chomp_steady["t_lv5_min"], 9.0, None)),
        ("Magnet-shroom (4.0/min)", mag_steady, "Lv5 >=9.0m", in_range(mag_steady["t_lv5_min"], 9.0, None)),
    ]

    for label, res, rule, ok in row_data:
        if not ok:
            passed = False
        details.append(
            f"| {label} | {fmt(res['t_lv2_min'])} | {fmt(res['t_lv3_min'])} | {fmt(res['t_lv4_min'])} | {fmt(res['t_lv5_min'])} | {rule} | {'PASS' if ok else 'FAIL'} |"
        )

    # Check Adventure short stage ceiling & Endless multi-flag earning
    adv_ok = (adv_2flag_pea["final_lv"] <= 3 and adv_2flag_sun["final_lv"] <= 3 and adv_3flag_pea["final_lv"] <= 3)
    endless_ok = (endless_gloom["final_lv"] >= 4 and endless_wmelon["final_lv"] >= 4)
    if not (adv_ok and endless_ok):
        passed = False

    details.extend([
        f"| Adventure 2-Flag Pea (3m, 65% up) | {fmt(adv_2flag_pea['t_lv2_min'])} | {fmt(adv_2flag_pea['t_lv3_min'])} | - | - | End Lv.{int(adv_2flag_pea['final_lv'])} (<=3) | {'PASS' if adv_2flag_pea['final_lv'] <= 3 else 'FAIL'} |",
        f"| Adventure 2-Flag Sun (3m) | {fmt(adv_2flag_sun['t_lv2_min'])} | {fmt(adv_2flag_sun['t_lv3_min'])} | - | - | End Lv.{int(adv_2flag_sun['final_lv'])} (<=3) | {'PASS' if adv_2flag_sun['final_lv'] <= 3 else 'FAIL'} |",
        f"| Adventure 3-Flag Pea (5m, 70% up) | {fmt(adv_3flag_pea['t_lv2_min'])} | {fmt(adv_3flag_pea['t_lv3_min'])} | - | - | End Lv.{int(adv_3flag_pea['final_lv'])} (<=3) | {'PASS' if adv_3flag_pea['final_lv'] <= 3 else 'FAIL'} |",
        f"| Endless 3-tgt Gloom (20m) | {fmt(endless_gloom['t_lv2_min'])} | {fmt(endless_gloom['t_lv3_min'])} | {fmt(endless_gloom['t_lv4_min'])} | {fmt(endless_gloom['t_lv5_min'])} | End Lv.{int(endless_gloom['final_lv'])} (>=4) | {'PASS' if endless_gloom['final_lv'] >= 4 else 'FAIL'} |",
        f"| Endless 3-tgt W-Melon (20m) | {fmt(endless_wmelon['t_lv2_min'])} | {fmt(endless_wmelon['t_lv3_min'])} | {fmt(endless_wmelon['t_lv4_min'])} | {fmt(endless_wmelon['t_lv5_min'])} | End Lv.{int(endless_wmelon['final_lv'])} (>=4) | {'PASS' if endless_wmelon['final_lv'] >= 4 else 'FAIL'} |",
    ])

    for label, val, lo, hi in checks:
        if not in_range(val, lo, hi):
            warnings.append(f"{label} = {fmt(val)} outside target [{lo}, {hi if hi is not None else 'inf'}] min.")

    return GateResult(
        "G8", "XP Pacing (Adventure vs Endless)", passed,
        "Adventure <= Lv.3, Endless >= Lv.4-5, exact Section 7 Gate #8 bands",
        details, warnings,
    )


def run_stage_curve_sweep(plants: Dict[str, PlantSpec], zombies: Dict[str, ZombieSpec], cfg: LevelCurveConfig, seed: int) -> List[str]:
    stages = [
        ("1-1 (Opening)", 1, 1, None, None, 2),
        ("2-9 (Night End)", 2, 2, ("fume_shroom", 2), None, 4),
        ("3-9 (Pool End)", 2, 2, ("fume_shroom", 2), None, 5),
        ("4-9 (Fog End)", 3, 3, ("fume_shroom", 2), None, 6),
        ("5-9 (Roof End)", 3, 3, ("winter_melon", 1), ("melon_pult", 2), 6),
        ("Endless Flag 5", 4, 3, ("winter_melon", 1), ("winter_melon", 2), 8),
        ("Endless Flag 10", 4, 4, ("winter_melon", 1), ("winter_melon", 2), 10),
        ("Endless Flag 20", 5, 5, ("winter_melon", 1), ("winter_melon", 2), 10),
        ("Endless Flag 40", 5, 5, ("winter_melon", 1), ("tri_frost", 2), 10),
    ]
    rows = [
        "| Stage | Plant Lv | Zombie Lv | Basic (1x Pea) | Buckethead | Gargantuar | Row Sun/s (Twin/SF) |",
        "| :--- | :---: | :---: | :---: | :---: | :---: | :---: |",
    ]
    for label, plv, zlv, bucket_comp, garg_comp, prod_n in stages:
        basic_t = simulate_ttk([(plants["peashooter"], plv)], zombies["basic"], zlv, cfg, seed=seed)
        if bucket_comp:
            bp, bc = bucket_comp
            b_str = f"{simulate_ttk([(plants[bp], plv)] * bc, zombies['buckethead'], zlv, cfg, seed=seed):.1f}s ({bc}x {plants[bp].name_en})"
        else:
            b_str = "-"
        if garg_comp:
            gp, gc = garg_comp
            g_str = f"{simulate_ttk([(plants[gp], plv)] * gc, zombies['gargantuar'], zlv, cfg, seed=seed):.1f}s ({gc}x {plants[gp].name_en})"
        else:
            g_str = "-"
        sun_rate = simulate_sun_economy(plants["sunflower"], plv, cfg) * prod_n
        rows.append(f"| {label} | Lv.{plv} | Lv.{zlv} | {basic_t:.1f}s | {b_str} | {g_str} | {sun_rate:.2f} ({prod_n}x SF) |")
    return rows


# ============================================================================
# CLI & Markdown Report Assembly
# ============================================================================

def apply_json_override(cfg: LevelCurveConfig, path: str) -> LevelCurveConfig:
    with open(path, "r", encoding="utf-8") as f:
        data = json.load(f)
    fields = dataclasses.asdict(cfg)
    for k, v in data.items():
        if k not in fields:
            raise KeyError(f"Unknown config override key: {k}")
        default_val = getattr(cfg, k)
        if isinstance(default_val, tuple):
            fields[k] = tuple(v)
        else:
            fields[k] = v
    return LevelCurveConfig(**fields)


def run_all(cfg: LevelCurveConfig, seed: int = 20261227, doc_path: str = DEFAULT_BALANCE_DOC) -> Tuple[bool, str, List[GateResult]]:
    plants = build_plant_catalog()
    zombies = build_zombie_catalog()

    doc_mismatches = check_master_balance_doc_parity(cfg, doc_path)
    src_notes = inspect_step1_src_drift()

    gates = [
        gate_1_attacker_power_budget(plants, cfg),
        gate_2_symmetrical_ttk(plants, zombies, cfg, seed),
        gate_3_sun_economy(plants, cfg),
        gate_4_wall_survival(plants, cfg),
        gate_5_fusion_cost_honesty(plants, cfg),
        gate_6_zero_stunlock(plants, cfg),
        gate_7_uncapped_instants(zombies, cfg),
        gate_8_xp_pacing(plants, zombies, cfg),
    ]
    all_pass = (not doc_mismatches) and all(g.passed for g in gates)

    lines = [
        "# PvZ-Portable v2.0 Headless Combat & Economy Simulation Report",
        "",
        f"- **Seed**: `{seed}` | **Tick Rate**: `{TICKS_PER_SEC} Hz` | **Overall Verdict**: **{'PASS' if all_pass else 'FAIL'}**",
        f"- **Master Balance Doc Parity**: **{'PASS' if not doc_mismatches else 'FAIL'}**",
    ]
    if doc_mismatches:
        for m in doc_mismatches:
            lines.append(f"  - MISMATCH: {m}")
    lines.extend([
        "",
        "## Gate Verdict Summary",
        "",
        "| Gate | Verification Check | Verdict | Summary |",
        "| :---: | :--- | :---: | :--- |",
    ])
    for g in gates:
        lines.append(f"| **{g.gate_id}** | {g.name} | **{'PASS' if g.passed else 'FAIL'}** | {g.summary} |")

    if src_notes:
        lines.extend(["", "## Informational: Step-1 `src/` vs v2.0 Spec (Pending Step 3/5)", ""])
        for n in src_notes:
            lines.append(f"- {n}")

    lines.extend(["", "## Vanilla PvZ1 Baseline (Lv.1)", ""])
    lines.extend(run_vanilla_baseline(plants, zombies, cfg, seed))

    for g in gates:
        lines.extend(["", f"## {g.gate_id} — {g.name} [{'PASS' if g.passed else 'FAIL'}]", ""])
        lines.extend(g.details)
        if g.warnings:
            lines.append("")
            for w in g.warnings:
                lines.append(f"> **WARNING**: {w}")

    lines.extend(["", "## Stage Progression Curve Sweep (Section 6)", ""])
    lines.extend(run_stage_curve_sweep(plants, zombies, cfg, seed))

    return all_pass, "\n".join(lines) + "\n", gates


def main(argv: Optional[Sequence[str]] = None) -> int:
    parser = argparse.ArgumentParser(description="PvZ-Portable v2.0 Headless Combat & Economy Simulator")
    parser.add_argument("--seed", type=int, default=20261227, help="Deterministic RNG seed")
    parser.add_argument("--config", type=str, default=None, help="Optional JSON override for LevelCurveConfig")
    parser.add_argument("--doc", type=str, default=DEFAULT_BALANCE_DOC, help="Path to v2-master-balance.md")
    parser.add_argument("--markdown-out", type=str, default=None, help="Write full Markdown report to file")
    parser.add_argument("--json", action="store_true", help="Emit concise JSON verdict summary instead of Markdown")
    args = parser.parse_args(argv)

    cfg = LevelCurveConfig()
    if args.config:
        cfg = apply_json_override(cfg, args.config)

    all_pass, report, gates = run_all(cfg, seed=args.seed, doc_path=args.doc)

    if args.markdown_out:
        os.makedirs(os.path.dirname(os.path.abspath(args.markdown_out)), exist_ok=True)
        with open(args.markdown_out, "w", encoding="utf-8") as f:
            f.write(report)

    if args.json:
        payload = {
            "passed": all_pass,
            "seed": args.seed,
            "gates": [
                {"id": g.gate_id, "name": g.name, "passed": g.passed, "summary": g.summary, "warnings": g.warnings}
                for g in gates
            ],
        }
        print(json.dumps(payload, ensure_ascii=False, indent=2))
    else:
        print(report)

    return 0 if all_pass else 1


if __name__ == "__main__":
    sys.exit(main())
