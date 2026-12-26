<!--
Copyright (C) 2026 Zhou Qiankang <wszqkzqk@qq.com>
SPDX-License-Identifier: LGPL-3.0-or-later
-->

# Tier-3 Grand Apex System — 六大系全能终极合体 (Six Lineage Sovereigns)

| Metadata | Value |
| :--- | :--- |
| **Document ID** | `GDD-M8-APEX-001` (Iteration #8 Endgame Pillar) |
| **Target File** | `docs/design/iter8-six-lineage-apex-ultimates.md` |
| **Classification** | **New Content / Toggleable Feature** (gated cleanly behind `Board::IsPlantLevelingActive()` and `!mApp->mPlayingDemoBuffer`; coexists cleanly with vanilla GOTY 1.2.0.1073 Adventure saves & `.dmo` v8 replays; **NOT** `#ifdef PVZP_DO_FIX_BUGS`) |
| **Verified Live Baseline** | `src/Lawn/System/LevelingSystem.{h,cpp}` (`PlantFusionType 0..21`, `ProjectileFusionEffect 0..12`), `src/Lawn/System/SaveGame.cpp` (`SAVE4_CHUNK_LEVELING = 21`, Tags `1..16`), `scripts/pvzp-v4-converter.py`, `tests/test_leveling_v4_parity.py`, `src/Lawn/System/LevelingVfx.h` (`FUSION_PORTRAIT_COUNT = 29`), `src/Lawn/System/FusionRig.h`, `src/Lawn/Board.cpp` (`ExecutePlantEvolutionAt`, `TriggerFusionEntryWarcry`), `src/Lawn/Plant.cpp` (`ApplyFusion`), `docs/design/iter8-garden-defense-talents-boss-raid.md`, `docs/design/iter8-dual-glsl-hitstop-glow-spec.md` |
| **Vanilla Anchors** | Tick rate: `100 Hz` (`100 cs = 1.0 s`) · Canvas: `800×600` · Sun: `25` normal / `15` small / `50` big · Pea: `20` dmg · Melon/Winter: `80` dmg · Zombie HP: Basic `200+70` (`270`), Cone `+370`, Bucket `+1100`, Football `+1400`, Gargantuar `3000`, Red-eye `6000` · Cob Cannon baseline: `700` sun (`200+500`) · Refresh: `750 cs` fast / `3000 cs` slow / `5000 cs` very slow |
| **Platform Cadence** | **Phase 1**: Windows PC first (C++20, dual GLSL ES 1.00 / 1.20, explicit LE `.v4`, touch-ready UX). **Phase 2**: Android/iOS packaging & device verification **only on explicit user trigger**. |
| **Clean-Room Policy** | **100% Clean-Room** — 6 new custom overlay slots (`sprite_30..35.png`, `fusion_30..35.png` under `assets/fusions/`), procedural `FusionRig` sacred geometry & `LevelingVfx` shaders; zero copyrighted PopCap/EA assets. |
| **Author** | `pvz-game-designer` |

---

## 0. Executive Vision & Live-Codebase Alignment

Players asked for the true endgame climax of fusion gameplay: instead of leaving late-game synergies fragmented across separate specialized variants (`BlueGatling` vs `FrostfireTri` vs `SolarCannon`), **each of the 6 core plant lineages MUST converge into ONE Mythic Tier-3 Grand Apex Sovereign** that unifies its entire lineage's fantasy into a single awe-inspiring unit:

```mermaid
flowchart LR
    T1["Tier-1 Hybrids\n(Live: 1..13 / 21 visual slots\nReserved target: 20 split variants)"]
    T2["Tier-2 Ultimates\n(Live: 14..21 / 8 visual slots\nReserved target: 12 split variants)"]
    T3["Tier-3 Grand Apex\n(IDs 30..35: 6 Lineage Sovereigns)"]
    T1 --> T2 --> T3
```

### Mandatory Codebase Reconciliation Note (`0..21` Live vs `22..29` Reserved vs `30..35` Locked)

Before any C++ specialist writes code, note the **exact verified state on disk** vs. the **target split-variant append contract**:

| Enum Range | Verified Live Disk State (`LevelingSystem.h`) | Target Full Tree Allocation | Lock Rule |
| :--- | :--- | :--- | :--- |
| **`0`** | `PlantFusionType::None` | `None` | **IMMUTABLE** |
| **`1..13`** | **13 Tier-1 Fusions** (`SunPea..FrostThreepeater`) — rendered via **21 visual slots** (`assets/fusions/sprite_01..21.png`) | Tier-1 Core Hybrids | **NEVER renumber** |
| **`14..21`** | **8 Tier-2 Ultimates** (`UltimateBlueGatling..UltimateGlacialSpike`) — rendered via **8 visual slots** (`assets/fusions/sprite_22..29.png`) | Tier-2 Core Ultimates | **NEVER renumber** |
| **`22..29`** | *Not yet assigned on disk* (`PlantFusionType::Count == 22`, `LEVELING_MAX_PLANT_FUSION_TYPE == 21`) | **Reserved for Split-Variant Expansion** (`7` Tier-1 + `4` Tier-2 expansion slots / aliases, keeping `0..29` closed!) | **DO NOT collide — leave gap explicitly reserved!** |
| **`30..35`** | **NEW — This GDD** | **6 Tier-3 Grand Apex Sovereigns** (`ApexOmniPea..ApexDevourerSovereign`) | **Appended at `30..35`, `Count = 36`, `MAX = 35U`!** |

> **Tech Lead Zero-Omission Guard**: Because `SaveGame.cpp:2867` checks `aFusionType > 0 && aFusionType < static_cast<int32_t>(PlantFusionType::Count)`, if `30..35` ship **before** `22..29` are implemented, `IsValidFusionType()` and `GetFusionTier()` MUST explicitly return `false` / `FusionTier::None` for unassigned gap IDs `22..29` (until populated), so corrupted or synthetic saves containing `22..29` safely fall back to `PlantFusionType::None` rather than rendering blank boxes.

---

## 1. Exact Enum, `.v4` TLV & Parity Contracts

### 1.1 `PlantFusionType` Append Contract (`src/Lawn/System/LevelingSystem.h`)

**NEVER renumber `0..29`.** Append `30..35` verbatim:

```cpp
// Serialized by numeric value inside .v4 SAVE4_CHUNK_LEVELING Tag 7. NEVER renumber!
enum class PlantFusionType : int32_t
{
    None = 0,
    // --- Existing Tier-1 Fusions (1..13) — UNCHANGED ---
    SunPea = 1,
    ArmorPea = 2,
    SunShield = 3,
    FrostFlame = 4,
    TwinFrost = 5,
    IronChomper = 6,
    CherryPea = 7,
    FrostSpike = 8,
    MagmaMelon = 9,
    VampireFume = 10,
    BlueTorch = 11,
    MagnetNut = 12,
    FrostThreepeater = 13,
    // --- Existing Tier-2 Ultimates (14..21) — UNCHANGED ---
    UltimateBlueGatling = 14,
    UltimateFrostfireTri = 15,
    UltimateFrostfireMelon = 16,
    UltimateSolarCannon = 17,
    UltimateSolarMagnetAegis = 18,
    UltimateIronDevourer = 19,
    UltimateBloodGloom = 20,
    UltimateGlacialSpike = 21,
    // --- Reserved Split-Variant Expansion Band (22..29) — DO NOT reuse for Tier-3! ---
    // Populated by split-variant expansion track (returns None/invalid until assigned).
    // --- Tier-3 Grand Apex Sovereigns (30..35) — NEW ---
    ApexOmniPea = 30,              // 鸿蒙全能豌豆神 (Pea Lineage)
    ApexAstralMelon = 31,          // 苍穹星陨神瓜王 (Lobbed/Melon Lineage)
    ApexAbyssalGloom = 32,         // 永夜深渊魔菇皇 (Fume/Shadow Lineage)
    ApexEternalGlacierSpike = 33,  // 永恒霜雷地刺皇 (Spike Lineage)
    ApexImmortalAegis = 34,        // 不朽圣光高坚神 (Wall-nut/Fortress Lineage)
    ApexDevourerSovereign = 35,    // 混沌铁壁吞天巨兽 (Chomper/Melee Lineage)
    Count = 36
};

inline constexpr uint32_t LEVELING_MAX_FUSION_TYPE = 35U;
static_assert(static_cast<uint32_t>(PlantFusionType::Count) == LEVELING_MAX_FUSION_TYPE + 1U);
```

### 1.2 `FusionTier`, `ProjectileFusionEffect` & `EvolutionCheckStatus`

```cpp
enum class FusionTier : uint8_t
{
    None = 0,
    Tier1 = 1,
    Tier2Ultimate = 2,
    Tier3Apex = 3       // NEW — never renumber 0..2
};

// Serialized by numeric value inside .v4 SAVE4_CHUNK_LEVELING Tag 8. NEVER renumber 0..12!
enum class ProjectileFusionEffect : uint8_t
{
    None = 0,
    SunPea = 1,
    ArmorPeaKnockback = 2,
    FrostFlameShock = 3,
    TwinFrost = 4,
    CherrySplash = 5,
    MagmaMelon = 6,
    FrostFlameChill = 7,
    BlueFrostfire = 8,
    UltimateBlueGatling = 9,
    UltimateFrostfireTri = 10,
    UltimateFrostfireMelon = 11,
    UltimateSolarCannon = 12,
    // --- Tier-3 Grand Apex Projectiles (13..15) — NEW ---
    ApexOmniPea = 13,        // 3-lane x 4-bolt blue frostfire + zero-thaw cherry AoE + pierce + knockback
    ApexAstralMelon = 14,    // 140px blue frostfire meteor + chill pool + butter stun proc
    ApexAstralBarrage = 15   // Bonus adjacent-lane cabbage/kernel lob (65% dmg + butter proc)
};

// Update EvolutionCheckStatus (append only; keep 0..4 unchanged!):
enum class EvolutionCheckStatus : uint8_t
{
    NoRecipe = 0,
    Ready = 1,
    NeedLevel3 = 2,
    NeedSun = 3,
    InvalidTerrain = 4,
    NeedLevel4 = 5          // NEW — Tier-3 Apex requires Lv.4+ (Lv.3 w/ Alchemy Duo charge)
};
```

> **Note**: `ApexAbyssalGloom` (`32`), `ApexEternalGlacierSpike` (`33`), `ApexImmortalAegis` (`34`), and `ApexDevourerSovereign` (`35`) resolve attacks directly in `Plant` spray / spike / magnet / melee loops (identical pattern to Tier-2 `18..21`), so zero unused `ProjectileFusionEffect` IDs are allocated.

### 1.3 `.v4` Save Schema & Converter Parity (`SaveGame.cpp` + `scripts/pvzp-v4-converter.py`)

| File / Tag | Exact Change | Wire Size Change? |
| :--- | :--- | :-: |
| `SAVE4_CHUNK_LEVELING (21)` **Tag `7`** (`LEVELING_FIELD_FUSIONS`) | Accept `PlantFusionType` IDs `30..35` (`1..21` & `30..35`; reject `22..29` until assigned, then `1..35`). In `SaveGame.cpp`, validate `IsValidFusionType(static_cast<PlantFusionType>(aFusionType))` + `Plant::ApplyFusion` timer restoration for `30, 32, 34` (`mLaunchRate`)! | **0 bytes** (`16B/rec` unchanged!) |
| `SAVE4_CHUNK_LEVELING (21)` **Tag `8`** (`LEVELING_FIELD_FUSION_PROJECTILES`) | Bump `LEVELING_MAX_PROJECTILE_FUSION_EFFECT` from `UltimateSolarCannon (12)` → **`ApexAstralBarrage (15)`**. | **0 bytes** (`5B/rec` unchanged!) |
| `SAVE4_CHUNK_LEVELING (21)` **Tag `14`** (`LEVELING_FIELD_FUSION_PARTNERS`) | Unchanged (`8B/rec` stores `mFusionPartnerSeed`, which supports all vanilla catalysts). | **0 bytes** |
| `SAVE4_CHUNK_LEVELING (21)` **Tag `15`** (`LEVELING_FIELD_HERO_PROJECTILES`) | Unchanged (`4B/rec`). | **0 bytes** |
| `user{mId}_ext.v4` **`UEXT_FIELD_GARDEN_META = 5`** | Reuse spare upper bits **`8..13`** of existing `uint32_t mUnlockedSpecimenMask` for Tier-3 Apex Specimen Conservatory unlocks (`bit 8 = 30 .. bit 13 = 35`). | **0 bytes** (`32B` unchanged!) |
| `scripts/pvzp-v4-converter.py` | Line 74: `LEVELING_MAX_PLANT_FUSION_TYPE = 35` (alias comment noting C++ `LEVELING_MAX_FUSION_TYPE = 35U`); Line 75: `LEVELING_MAX_PROJECTILE_FUSION_EFFECT = 15`. Add gap check rejecting unassigned `22..29` *only if* `strict_active_only` flag or allow `0..35` cleanly so converter never chokes on expansion commits! Recommend: validate `0 <= v <= 35` in converter (matches `LEVELING_MAX_PLANT_FUSION_TYPE = 35`), and warn if in `22..29` while unpopulated. | **0 bytes** |
| `tests/test_leveling_v4_parity.py` | Update `test_leveling_system_enums_contract_parity` for `30..35` (`Count = 36`), `ProjectileFusionEffect 13..15`, `FusionTier::Tier3Apex = 3`, `EvolutionCheckStatus::NeedLevel4 = 5`, `LEVELING_MAX_PLANT_FUSION_TYPE == 35`, `LEVELING_MAX_PROJECTILE_FUSION_EFFECT == 15`, and verify 100% of live Tier-2 Ultimates (`14..21`) converge into a Tier-3 Apex! | Test update |

> **Transient Ground Hazards (Zero Extra Tag)**: `ApexAstralMelon`'s persistent **Chill Scorch Pools** (`max 8` active on board) are stored as a transient `Board` array (`mChillPools[8]`, max `3.5s` lifetime). Reloading mid-save clears pools harmlessly — zero save-schema bloat and zero dangling state.

---

## 2. Tier-3 Grand Apex Convergence Rules (Level, Catalyst, Sun & Inheritance)

### 2.1 Core Pacing Constants (`LevelingSystem.h`)

```cpp
inline constexpr int TIER3_APEX_COUNT = 6;
inline constexpr int APEX_REQUIRED_LEVEL = 4;            // 365 XP (Lv.3 w/ M8 Alchemy Duo charge!)
inline constexpr int APEX_BASE_XP_BONUS = 160;           // Rewards reaching Apex & fuels push to Lv.5 (705 XP)
inline constexpr int APEX_MASTERY_XP_BONUS = 100;        // Granted to BOTH host seed & catalyst seed
inline constexpr int TACTICAL_ENERGY_APEX = 40;          // Replaces TACTICAL_ENERGY_EVOLUTION (25)
inline constexpr int MAX_CHILL_POOLS_GLOBAL = 8;         // Mobile perf guard for ApexAstralMelon
inline constexpr int MAX_CHILL_POOLS_PER_ROW = 3;
inline constexpr int APEX_HYPNO_CAP_PER_SEC = 2;         // Anti-lag cap for ApexAbyssalGloom
inline constexpr int APEX_SUN_BURST_CAP_PER_10S = 150;   // Per-unit anti-inflation cap
```

### 2.2 Why `Lv.4 + Missing Lineage Catalyst + 450–650 Sun Surcharge` Hits the Sweet Spot

| Game Mode / Stage | Typical Economy & XP State | Apex Accessibility |
| :--- | :--- | :--- |
| **Adventure `1-1` to `2-5` (2-Flag Early)** | `~600–1,000` total spare sun; plants `Lv.1–3` | **Naturally Locked** — preserves classic progression & prevents trivializing early stages! |
| **Adventure `3-x` to `5-9` (Late 2–3 Flag)** | `~1,400–2,600` cumulative sun; core Tier-2 reaches `Lv.4` by Wave 12–16 (or `Lv.3` w/ `[Q] Sun Surge`!) | **1st Sovereign achievable right before Final Wave!** Epic climax moment! |
| **Survival Normal / Hard (`5–10` Flags)** | Rich Twin-Sun economy; multiple `Lv.4–5` Tier-2s | **2–4 Lineage Sovereigns** form the core dream squad against Hard/Inferno Raid Bosses! |
| **Survival Endless / Garden Defense Wave 3** | High wave income + Relics (`EvolutionSubsidy -40%`, `ApexBountyAlchemy -60% & Lv.3!`) | **All 6 Lineages active together** (`1,200–1,800` cumulative sun each ≈ `1.7×–2.6×` Cob Cannon)! |

### 2.3 Exact `Board::CanPlantAt` Precedence (Upgrade Catalyst Safe!)

Extend `Board::CanPlantAt(col, row, theSeedType)` and `ExecutePlantEvolutionAt` cleanly — **NO separate cursor mode needed**:

1. **Check #0 (Vanilla Upgrade)**: `aNormalPlant->IsUpgradableTo(theSeedType)` — ONLY when `aNormalPlant->mFusionType == None`.
2. **Check #1 (Tier-1 Fusion)**: `mFusionType == None` and `FindPlantFusion(...) != None` → `PLANTING_OK`.
3. **Check #2 (Tier-2 Evolution)**: `GetFusionTier(mFusionType) == Tier1` and `FindPlantEvolution(...)` → `PLANTING_OK` iff `Ready`.
4. **Check #3 (Tier-3 Grand Apex Convergence — BEFORE `Plant::IsUpgrade`!)**:
   - `GetFusionTier(aNormalPlant->mFusionType) == FusionTier::Tier2Ultimate`
   - `FindPlantApex(mFusionType, mSeedType, aIncomingSeed, ...)` != `None`
   - Allows upgrade catalysts (`SEED_GATLINGPEA`, `SEED_TWINSUNFLOWER`, `SEED_WINTERMELON`, `SEED_GLOOMSHROOM`, `SEED_SPIKEROCK`, `SEED_GOLD_MAGNET`) **without** triggering `PLANTING_NEEDS_UPGRADE`!
   - Returns `PLANTING_OK` **only** when `EvaluateApexEligibility(...) == EvolutionCheckStatus::Ready`. Otherwise returns `PLANTING_NOT_HERE` (zero sun spent, zero cooldown!) while showing a **Prismatic Locked Target Ring** (`"需4级"` / `"缺阳XXX"` / `"仅限陆地"`).
5. **Check #4 (Tier-3 Hard Cap)**: `GetFusionTier(mFusionType) == FusionTier::Tier3Apex` → always reject normal planting (`PLANTING_NOT_HERE`). **Pumpkin Shell, First-Aid on Pumpkin, and Coffee Bean wake-up remain 100% allowed!**

### 2.4 State Inheritance, Discount Stacking & Rewards

- **In-Place vs Host Promotion**: Preserves `mPlantXp`, `mPlantLevel`, `mIsHero`, `mHeroUltTimer`, `mHeroAuraTimer`, `mSpecBranch` + `mSpecSwapCdCs` (M8 `Lv.3` Spec!), `mBaseMaxHealth` (`std::max` with Apex override), and `mIsAsleep` + `mWakeUpCounter` (for nocturnal `ApexAbyssalGloom` — never puts an already-awakened Gloom back to sleep!).
- **Discount Stacking (reuses M7/M8 rules identically)**:
  - `EvolutionSubsidy`: `-40%` on Tier-3 Sun Surcharge (`0.60×`).
  - `Zen Blessing` (M8 Harmony Tier 2+): `-10%` on first evolution/convergence of match (`0.60 × 0.90 = 0.54×`, floor **`40%`**).
  - `ApexBountyAlchemy` Duo charge (M8): drops level gate **`Lv.4 → Lv.3`** and cuts surcharge **`-60%`** (`0.40×`, consumes 1 charge).
  - Usable-coin modes (Slot/Conveyor/Rain): surcharge waived (`0`).
- **No Hidden Board Cap**: Players may field **multiple Apex Sovereigns** in Endless (each paid in full); non-stacking aura floors (`DR floor 0.30×`, `interval floor 0.30×`) and global FX/pool caps preserve balance and 60 FPS!
- **One-Time First-Apex Triumph**: First time each Sovereign (`30..35`) is forged in a match, spawns `+15 EN` celebration bonus (`+55 EN` total that single time!) and unlocks its **Zen Garden Specimen slot** (`mUnlockedSpecimenMask` bits `8..13`) upon victory!

---

## 3. Complete Roster: The 6 Mythic Lineage Sovereigns (`30..35`)

> **Stat Convention**: All DMG/HP values below are **base Lv.1 pre-multiplier** values before `GetPlantDamageMult(Lv, ★)` (`Lv.4` = `×1.40` DMG / `×0.82` interval / `×1.50` HP; `Lv.5` = `×1.60` DMG / `×0.75` interval / `×1.75` HP; `Hero` adds `×1.50` DMG / `×0.80` interval / `×2.00` HP!). Every Apex lists its **Exact Primary `DamageBucket`** (for M8 Raid Boss Adaptive Resistance) and **exact Lineage Convergence Table**.

### Master Overview Matrix

| ID | Enum | CN / EN Sovereign Name | Lineage | Required Tier-2 Source(s) | Host `SeedType` | Total Cum. Sun Band | Base HP | Primary `DamageBucket` | Synergy Bonds | Hero Role |
| :-: | :--- | :--- | :--- | :--- | :--- | :-: | :-: | :--- | :--- | :--- |
| **`30`** | `ApexOmniPea` | **鸿蒙全能豌豆神**<br>*Apex Omni-Pea* | **Pea** | `14`, `15`, `17` *(+future Pea T2 splits)* | `SEED_GATLINGPEA` (or `SEED_THREEPEATER`) | `1,300–1,550` | **`3,800`** | `Cryo` *(+secondary `Blast`)* | `Frostfire` + `Artillery` + `SolarAegis` | `Attacker` |
| **`31`** | `ApexAstralMelon` | **苍穹星陨神瓜王**<br>*Apex Astral Melon* | **Lobbed** | `16` *(+future Lobbed T2 splits)* | `SEED_WINTERMELON` | `1,400–1,600` | **`1,600`** | `Blast` *(+`Cryo` chill)* | `Frostfire` + `Artillery` | `Attacker` |
| **`32`** | `ApexAbyssalGloom` | **永夜深渊魔菇皇**<br>*Apex Abyssal Gloom* | **Fume / Shadow** | `20` *(+future Shroom T2 splits)* | `SEED_FUMESHROOM` *(nocturnal)* | `1,150–1,350` | **`2,600`** | `Pierce` *(bypasses shields)* | `ShadowDevour` + `Frostfire` | `Attacker` |
| **`33`** | `ApexEternalGlacierSpike` | **永恒霜雷地刺皇**<br>*Apex Eternal Glacier-Spike* | **Spike** | `21` *(+future Spike T2 splits)* | `SEED_SPIKEROCK` *(ground-only)* | `1,200–1,450` | **`2,400`** *(12 charges)* | `Pierce` *(spike + shred)* | `Frostfire` + `ShadowDevour` | `Attacker` |
| **`34`** | `ApexImmortalAegis` | **不朽圣光高坚神**<br>*Apex Immortal Aegis* | **Wall-nut / Fortress** | `18` *(+future Nut T2 splits)* | `SEED_TALLNUT` | `1,150–1,400` | **`14,000`** | `Kinetic` *(EMP/thorns)* | `SolarAegis` | `Tank` |
| **`35`** | `ApexDevourerSovereign` | **混沌铁壁吞天巨兽**<br>*Apex Devourer Sovereign* | **Chomper / Melee** | `19` *(+future Chomper T2 splits)* | `SEED_CHOMPER` | `1,150–1,400` | **`8,400`** | `Pierce` *(maw/spikes)* | `ShadowDevour` + `SolarAegis` | `Tank` |

---

### 3.1 `ID 30` — `ApexOmniPea` · **鸿蒙全能豌豆神** (*Apex Omni-Pea Sovereign*)

- **Converged Fantasy**: *Every single Pea variant fused into one celestial sovereign* — Repeater/Gatling 4-shot barrel + Threepeater 3-lane fan + Snow/Blue-Torch frostfire (never thaws) + Cherry explosive splash + Sunflower/SunPea economy + ArmorPea fortress HP/knockback/thorns!
- **Convergence Recipes (`Lv.4+` required, missing-element catalysts)**:
  1. `UltimateBlueGatling (14)` + `SEED_CHERRYBOMB (150)` → Surcharge **`+550`** *(adds Cherry Blast + Solar Core; Total `~1,400`)*
  2. `UltimateBlueGatling (14)` + `SEED_TWINSUNFLOWER (150)` → Surcharge **`+500`** *(Total `~1,350`)*
  3. `UltimateBlueGatling (14)` + `SEED_THREEPEATER (325)` → Surcharge **`+400`** *(Total `~1,425`)*
  4. `UltimateFrostfireTri (15)` + `SEED_GATLINGPEA (250)` → Surcharge **`+450`** *(adds 4-barrel cadence; Total `~1,500`)*
  5. `UltimateFrostfireTri (15)` + `SEED_CHERRYBOMB (150)` → Surcharge **`+550`** *(Total `~1,500`)*
  6. `UltimateSolarCannon (17)` + `SEED_SNOWPEA (175)` → Surcharge **`+600`** *(adds Frostfire + 3-lane; Total `~1,375`)*
  7. `UltimateSolarCannon (17)` + `SEED_GATLINGPEA (250)` → Surcharge **`+525`** *(Total `~1,375`)*
  8. `UltimateSolarCannon (17)` + `SEED_TORCHWOOD (175)` → Surcharge **`+600`** *(Total `~1,375`)*
  *(Forward hook: any future Pea-lineage Tier-2 split IDs placed in `22..29` route cleanly into `ApexOmniPea` using the same rule: missing `{Frostfire, Tri/Gatling, Cherry/Solar}` catalyst!)*
- **Canonical Host**: `SEED_GATLINGPEA` (`mLaunchRate = 150` cs, `4` staggered bolts × `3` lanes!). *(Note: uses `mRow-1, mRow, mRow+1` straight-lane firing matching `Threepeater` lane validation!)*
- **Combat & Utility Stats (`Lv.1 base` → *effective `Lv.4 / Lv.5` at `★0`*)**:
  - **HP**: **`3,800`** base (`Lv.4`: `5,700`, `Lv.5`: `6,650`, `Hero Lv.5`: `13,300`!) · Gargantuar slam cap: **`1,200` DMG**.
  - **Primary Volley**: **`3` lanes × `4` bolts = `12` bolts/volley** (`ProjectileFusionEffect::ApexOmniPea`, `DAMAGE_FREEZE`, **NEVER thaws!**).
    - **Per-Bolt Base DMG**: **`42`** (`Lv.4`: `59` every `1.23s`; `Lv.5`: `67` every `1.125s`!).
    - **Chilled/Frozen Shatter**: **`+50%`** (`Lv.4`: `88`/bolt · **3-lane burst**: `352`/lane = `1,056` raw across 3 lanes!).
    - **Single-Target Check**: Only `4` bolts hit a single lane → `Lv.4` `~286 DPS` vs chilled (prevents instant Boss melt while dominating wide waves!).
    - **Pierce & Knockback**: Every `4th` bolt in each lane carries **`mPierceRemaining = 2`** (3 targets) + **`18px` micro-knockback** (`non-Boss`).
  - **Cherry Explosive Splash**: Every **`2nd` bolt** (2 per lane/volley) triggers an **`85px` zero-thaw Golden-Blue Plasma Blast** (`50%` bolt DMG, `±0.5` row / same lane + overlap; does **NOT** carry `PROJECTILE_FIREBALL` so it **never thaws** chilled foes!).
  - **Living Blue-Torch Conduit**: Any friendly `PEA`/`SNOWPEA`/`TwinFrost` passing over this tile ignites into **`2.6×` Blue Frostfire** (never thaws!).
  - **Periodic Sun Generation**: Produces **`1× COIN_SUN` (+25)** every **`14s` (`1400 cs`)** + **`35%` chance on kill** to drop **`COIN_SMALLSUN` (+15)** (capped `150` sun/`10s`/unit).
  - **Frostfire Thorns**: Biting zombies take **`45/s` `DAMAGE_SPIKE`** (`+10s` chill).
- **Lv.5 Sovereign Ascension**: Every `3rd` volley fires a **5-lane Nova** (adds `mRow-2, mRow+2` when valid) + bolt shatter bonus rises to **`+60%`** + `25%` chance on 4th bolt to flash-freeze (`1.2s`).
- **Mythic Hero Ultimate (`12s` CD — 鸿蒙万弹星潮 / *Omni-Pea Celestial Barrage*)**: Fires **`24` piercing `2.5×` Frostfire-Cherry Bolts** across all `5` (or `6` Pool) valid lanes (`4` per lane, `mPierceRemaining = 3`, `100%` crit, `1.5s` freeze on final bolt), drops **`2× COIN_SUN` (+50)**!
- **Primary `DamageBucket`**: `Cryo` (bolts) + secondary `Blast` (cherry splash procs) — naturally counters M8 P1 Adaptive Resistance AND P2 Frost-Ward (`2.5×/3.0×` vs Frostplate!).

---

### 3.2 `ID 31` — `ApexAstralMelon` · **苍穹星陨神瓜王** (*Apex Astral Melon Sovereign*)

- **Converged Fantasy**: *Every single Lobbed/Artillery plant fused into one orbital meteor king* — Winter Melon glacial mass + Magma/Cherry meteor blast + persistent Chill Scorch Pool + Kernel-pult **Butter Stun** + Cabbage/Corn **Multi-Lane Bonus Barrage**!
- **Convergence Recipes (`Lv.4+` required)**:
  1. `UltimateFrostfireMelon (16)` + `SEED_KERNELPULT (100)` → Surcharge **`+575`** *(canonical: adds Butter Stun + Barrage! Total `~1,550`)*
  2. `UltimateFrostfireMelon (16)` + `SEED_CABBAGEPULT (100)` → Surcharge **`+575`** *(Total `~1,550`)*
  3. `UltimateFrostfireMelon (16)` + `SEED_WINTERMELON (200)` → Surcharge **`+475`** *(Total `~1,550`)*
  4. `UltimateFrostfireMelon (16)` + `SEED_COBCANNON (500)` → Surcharge **`+250`** *(bonus **`+80` XP** & instant `Lv.5` push! Total `~1,625`)*
- **Canonical Host**: `SEED_WINTERMELON` (`mLaunchRate = 280` cs, `MOTION_LOBBED` — natively arches over Roof slopes & hits submerged Snorkelers!).
- **Combat & Utility Stats (`Lv.1 base` → *effective `Lv.4 / Lv.5` at `★0`*)**:
  - **HP**: **`1,600`** base (`Lv.4`: `2,400`, `Lv.5`: `2,800`).
  - **Astral Glacial Meteor** (`ProjectileFusionEffect::ApexAstralMelon`, `DAMAGE_FREEZE`, never thaws):
    - **Direct Base DMG**: **`175`** (`Lv.4`: `245`, `Lv.5`: `280`).
    - **Splash AoE**: **`70%` (`123` base)** inside **`140px` radius, `±1` row**!
    - **Shatter Resonance**: **`+45%`** vs Chilled/Frozen (`Lv.4`: **`355` direct / `249` splash**!).
    - **Targets**: Highest-threat zombie in lane (or highest-density cluster when no zombie in `mRow`!).
  - **Persistent Chill Scorch Pool** (on EVERY meteor hit): Leaves a **`3.5s` (`350 cs`)** swirling cyan-starlight pool (`115px` radius, max `3/row`, **`8` global cap** — oldest recycles cleanly!) dealing **`45/s` `DAMAGE_FREEZE`** + extra **`-15%` chill slow**!
  - **Kernel-pult Butter Stun Proc**: **`25%` chance** on direct hit (`15%` inside splash, uses `Sexy::Rand`!) to encase zombies in **Astral Frost-Butter** for **`220 cs` (`2.2s`)** *(Boss cap: `90 cs`; bypasses normal freeze immunity? No — respects Raid Boss P2 Frostplate immunity until broken!)*.
  - **Bonus Multi-Lane Lobbed Barrage (Cabbage/Corn Synergy)**: Every **`2nd` volley**, fires **`+2` bonus `ApexAstralBarrage` lobs** (`65%` direct dmg = `114` base, `80px` splash, `25%` Butter chance!) automatically tracking the 2 highest-HP zombies in **`mRow-1` and `mRow+1`** (or doubling down on `mRow` if adjacent lanes are empty!).
- **Lv.5 Sovereign Ascension**: Every meteor spawns a **Twin-Impact Fragment** (`+1` extra bonus barrage lob every volley — **`3` total**!) + Butter proc climbs to **`35%`** + Scorch Pool applies **`20%` chance per sec** to flash-freeze (`1.0s`).
- **Mythic Hero Ultimate (`12s` CD — 苍穹星陨天罚 / *Astral Comet Cataclysm*)**: Drops **`5` guaranteed-crit `2.5×` Astral Comets** across the top 5 zombie clusters on the **entire lawn** (`165px` radius, `3.0s` Astral Butter-Freeze stun, guaranteed Scorch Pool, auto-skips empty zones!).
- **Primary `DamageBucket`**: `Blast` (meteor impact) + secondary `Cryo` (chill pool ticks).

---

### 3.3 `ID 32` — `ApexAbyssalGloom` · **永夜深渊魔菇皇** (*Apex Abyssal Gloom Sovereign*)

- **Converged Fantasy**: *Every single Mushroom & Shadow plant unified into an abyssal night monarch* — Gloom-shroom `3×3` rapid shield-piercing spray + Ice-shroom frost-shadow chill + VampireFume massive lifesteal + Hypno-shroom execute/charm army + Sun-shroom passive sun + Plantern anti-stealth reveal!
- **Convergence Recipes (`Lv.4+` required)**:
  1. `UltimateBloodGloom (20)` + `SEED_SUNSHROOM (25)` → Surcharge **`+600`** *(canonical: adds Sun-shroom econ! Total `~1,175`)*
  2. `UltimateBloodGloom (20)` + `SEED_ICESHROOM (75)` → Surcharge **`+550`** *(adds Frost-Shadow chill! Total `~1,175`)*
  3. `UltimateBloodGloom (20)` + `SEED_HYPNOSHROOM (75)` → Surcharge **`+550`** *(Total `~1,175`)*
  4. `UltimateBloodGloom (20)` + `SEED_PLANTERN (25)` → Surcharge **`+600`** *(anti-stealth reveal path! Total `~1,175`)*
  5. `UltimateBloodGloom (20)` + `SEED_GLOOMSHROOM (150)` → Surcharge **`+475`** *(Total `~1,225`)*
  6. `UltimateBloodGloom (20)` + `SEED_DOOMSHROOM (125)` → Surcharge **`+500`** *(Total `~1,225`)*
- **Canonical Host**: `SEED_FUMESHROOM` (**remains Nocturnal**: sleeps in Day unless woken by **Coffee Bean**; if evolved from an already-awake `UltimateBloodGloom`, **`mIsAsleep = false` is preserved verbatim!**).
- **Combat & Utility Stats (`Lv.1 base` → *effective `Lv.4 / Lv.5` at `★0`*)**:
  - **HP**: **`2,600`** base (`Lv.4`: `3,900`, `Lv.5`: `4,550`).
  - **Attack Pattern**: **`3×3` Omnidirectional Frost-Shadow Spray Ring** (`155px` radius, `±1` row, **`5` rapid shield-bypassing pulses/volley**, `mLaunchRate = 165` cs, `DAMAGE_BYPASSES_SHIELD | DAMAGE_FREEZE`!).
    - **Per-Pulse Base DMG**: **`48`** (`240`/volley base; `Lv.4`: `336`/volley every `1.35s` ≈ **`248 DPS` to EVERY zombie in `3×3`!**; `Lv.5`: `384`/volley every `1.24s` ≈ **`310 DPS` AoE**!).
    - **Chill + Execute**: Inflicts `6s` Chill (`+30%` vs Chilled/Frozen; **`+25%` shadow execute vs `<40%` HP Boss/Gargantuars**!).
  - **Strong Vampiric Self-Heal**: Each volley hitting `>= 1` zombie heals **self `+38 HP`** AND **all `3×3` allied plants `+22 HP`** (scales w/ `ShadowDevourBond` vamp mult; strictly respects `BlackFootballVanguard` `-85%` Anti-Heal!).
  - **Hypno-Charm Army**: Zombies below **`45%` HP** hit by pulses have **`30%` chance per volley** (`Sexy::Rand`) to turn **Hypnotized** (`+1` Level empowered violet ally!). **Cap: `APEX_HYPNO_CAP_PER_SEC = 2` charms/sec** (anti-lag + anti-cheese). *Bosses/Gargantuars/Vehicles immune — take `+25%` shadow execute dmg instead.*
  - **Sun-shroom Passive Economy**: Produces **`1× COIN_SUN` (+25)** every **`12s` (`1200 cs`)** + **`COIN_SMALLSUN` (+15)** every `3rd` kill (capped `150` sun/`10s`/unit) + **`+2 EN`** every `2` hitting volleys!
  - **Anti-Stealth Reveal (Plantern + Shadow Counter)**: Permanently **clears Fog** inside **`3×3` tiles** (like `Plantern`), **strips `60%` dodge & cancels blink** of `ShadowPhantomRider (6)` inside **`180px`**, inflicting **`150 cs` reveal stun**! Also exposes submerged Snorkelers in adjacent pool tiles (`DAMAGES_SUBMERGED`).
- **Lv.5 Sovereign Ascension**: Radius widens to **`175px`**, Hypno threshold jumps to **`55%` HP (`35%` chance)**, and **charmed allies radiate `-15%` chill slow** onto enemy zombies they bite!
- **Mythic Hero Ultimate (`12s` CD — 永夜蚀日魔潮 / *Abyssal Eclipse Dominion*)**: Fires a **`260px` Abyssal Vortex** dealing **`420` shield-bypassing frost-shadow dmg**, heals `3×3` allies **`+35%` Max HP**, grants **`+12 EN`**, reveals & stuns all `ShadowPhantomRiders` on board (`2.5s`), and **guarantees Hypnosis on the `2` highest-HP eligible zombies in range** (fallback: `750` execute dmg to nearest Boss/Gargantuar!).
- **Primary `DamageBucket`**: `Pierce` (shield-bypassing spray) + secondary `Cryo`.

---

### 3.4 `ID 33` — `ApexEternalGlacierSpike` · **永恒霜雷地刺皇** (*Apex Eternal Glacier-Spike Sovereign*)

- **Converged Fantasy**: *Every Ground-Spike, Cryo-Shred, and Magnetic-Detonation mechanic merged into one immortal lawn trap* — Spikerock multi-crush endurance + self-repair + AoE frost-freeze armor-shred + built-in Magnet metal strip + **`SiegeDemolisher` core-detonate** + underground Digger execution!
- **Convergence Recipes (`Lv.4+` required, strictly `GRIDSQUARE_GRASS / DIRT`!)**:
  1. `UltimateGlacialSpike (21)` + `SEED_SPIKEROCK (125)` → Surcharge **`+550`** *(canonical; promotes to `SEED_SPIKEROCK`! Total `~1,250`)*
  2. `UltimateGlacialSpike (21)` + `SEED_MAGNETSHROOM (100)` → Surcharge **`+575`** *(Total `~1,250`)*
  3. `UltimateGlacialSpike (21)` + `SEED_GOLD_MAGNET (50)` → Surcharge **`+625`** *(adds auto-coin sweep `3×3`! Total `~1,250`)*
  4. `UltimateGlacialSpike (21)` + `SEED_ICESHROOM (75)` → Surcharge **`+600`** *(Total `~1,250`)*
  5. `UltimateGlacialSpike (21)` + `SEED_WINTERMELON (200)` → Surcharge **`+475`** *(Total `~1,300`)*
- **Canonical Host**: `SEED_SPIKEROCK` (**STRICTLY GROUND-ONLY** — blocked on Pool water, Lily Pad, and Roof Flower Pot!).
- **Combat & Utility Stats (`Lv.1 base` → *effective `Lv.4 / Lv.5` at `★0`*)**:
  - **HP & Anti-Crush Endurance**: **`2,400`** base with **`12` reinforced strike charges** against Gargantuars/Zombonis/Catapults (absorbs smash for `1` charge instead of dying — **self-repairs `+1` charge every `10s` (`1000 cs`)** when below max!).
  - **Frost-Lightning Ground Tick (`100 cs` interval)**: **`85` base `DAMAGE_SPIKE`** (`+65%` vs armored/shielded zombies = **`140` base**; `Lv.4`: `196`/tick vs armor; `Lv.5`: `224`/tick!). **Ignores shields (`DAMAGE_BYPASSES_SHIELD`) & hits underground Digger (`DAMAGES_UNDERGROUND`)!**
  - **Permafrost Armor-Shred**: Applies **`10s` Chill** + **`35%` flash-freeze (`1.5s`)** per tick; **executes frozen/chilled non-boss zombies below `25%` HP**! *(Respects M8 P2 Frostplate: deals `2.5×` Frostfire bonus via `TakeFrostfireDamage` to shred plate!)*
  - **Built-in Cryo-Magnet & Demolisher Detonate**: Every **`3.5s` (`350 cs`)**, emits a **`1.8`-tile (`~144px`, `±1` row) Storm-Cryo Magnet Arc** that:
    - Strips up to **`2` metallic items** (Bucket, Door, Football Helm, Pogo, Ladder, Pickaxe, Jack-box) + triggers **`130` frost-lightning shatter DMG**!
    - **Automatically disarms & detonates `SiegeDemolisher (7)` armed cores** for **`600` friendly AoE DMG** (`120px`, zero damage to plants)!
  - **Zomboni / Catapult Crunch**: Pops tires instantaneously, **flash-freezes wreck (`2.5s`)**, deals **`200` shatter AoE** in `±1` row (`120px`), grants **`+3 EN`**!
- **Lv.5 Sovereign Ascension**: Strike charges climb to **`15`**, self-repair speeds to **`8s`**, flash-freeze chance climbs to **`50%`**, and Magnet arc chains across **`2.2` tiles** (`180px`, `1.2s` EMP stun!).
- **Mythic Hero Ultimate (`12s` CD — 永恒霜雷地脉裂 / *Glacier-Storm Rift Impale*)**: Erupts giant sapphire lightning-ice spikes across **`5` forward tiles (`mPlantCol..mPlantCol+4`)**, dealing **`520` `DAMAGE_SPIKE`** (`+65%` armor shred, hits underground Diggers!), **freezing all hit zombies for `3.0s`**, stripping ALL metal / Demolisher cores in those tiles, and **restoring `+4` strike charges**!
- **Primary `DamageBucket`**: `Pierce` (armor-shredding spikes) + secondary `Cryo`.

---

### 3.5 `ID 34` — `ApexImmortalAegis` · **不朽圣光高坚神** (*Apex Immortal Aegis Sovereign*)

- **Converged Fantasy**: *Every Fortress, Utility, Economy, and Guardian plant forged into an unbreakable bastion* — Tall-nut `14,000+` HP + blocks Vaulter/Dolphin/Pogo/ShadowPhantom blink + full-range dual Magnet strip + `3×3` `35%` DR aura + heavy sun generation + thorn counter-damage + self-regen!
- **Convergence Recipes (`Lv.4+` required)**:
  1. `UltimateSolarMagnetAegis (18)` + `SEED_TALLNUT (125)` → Surcharge **`+550`** *(canonical; promotes to `SEED_TALLNUT`! Total `~1,225`)*
  2. `UltimateSolarMagnetAegis (18)` + `SEED_TWINSUNFLOWER (150)` → Surcharge **`+525`** *(Total `~1,225`)*
  3. `UltimateSolarMagnetAegis (18)` + `SEED_GOLD_MAGNET (50)` → Surcharge **`+625`** *(auto-collects all lawn coins! Total `~1,225`)*
  4. `UltimateSolarMagnetAegis (18)` + `SEED_MAGNETSHROOM (100)` → Surcharge **`+575`** *(Total `~1,225`)*
  5. `UltimateSolarMagnetAegis (18)` + `SEED_PUMPKINSHELL (125)` → Surcharge **`+550`** *(Total `~1,225`)*
- **Canonical Host**: `SEED_TALLNUT` (`mLaunchRate = 1600` cs = `16s` solar timer, runs inside `Plant::Update` even on `SEED_TALLNUT` host!).
- **Combat & Utility Stats (`Lv.1 base` → *effective `Lv.4 / Lv.5` at `★0`*)**:
  - **Base HP**: **`14,000`** (`Lv.4`: **`21,000`**, `Lv.5`: **`24,500`**, `Hero Lv.5`: **`49,000`!**) · **Gargantuar slam cap: `1,200` DMG** (survives `17–40` slams!) · **Anti-Heal (`-85%`) still applies cleanly!**
  - **Absolute Height & Blink Wall**: Native Tall-nut block stops **Pole-Vaulter, Dolphin Rider, and Pogo Zombie**, **AND intercepts `ShadowPhantomRider (6)` blinks** trying to cross its tile — forcing the Phantom to drop directly in front with **`120 cs` stagger**!
  - **Full-Range Dual Magnet Strip**: Every **`3.5s` (`350 cs`)**, sweeps **`4.0` tiles (`320px`, `±1` row)** — rips up to **`2` metallic items OR `SiegeDemolisher` cores**, heals **`+800 HP`/strip** (`BlackFootball` anti-heal applies!), unleashes **`150` EMP shockwave (`190px`, `40px` knockback, `1.8s` stun)**, and drops **`COIN_SUN` (+25)**!
  - **`3×3` Guardian Aura**: Grants all allied plants inside `3×3` **`-35%` damage taken** (multiplies post-Pumpkin / post-`SolarAegisBond`; **global DR hard floor `0.30×` (`70%` max total DR)** so zero plant becomes invincible!).
  - **Heavy Sun Generation & Coin Sweep**: Generates **`2× COIN_SUN` (+50)** every **`16s` (`1600 cs`)** + **`COIN_SMALLSUN` (+15)** every **`250` HP absorbed** (capped `150` sun/`10s`/unit) + **auto-collects loose coins in `3×3`** (whole lawn if forged w/ `SEED_GOLD_MAGNET` or `mBaseMaxHealth` check!).
  - **Radiant Thorn Counter**: Biting zombies take **`65/s` `DAMAGE_SPIKE`** (`DAMAGE_BYPASSES_SHIELD`; scales w/ `ThornVampirism`!).
  - **Bastion Self-Regen**: Regenerates **`+90 HP/s`** continuously (reduced to `+13.5 HP/s` under `BlackFootball` Anti-Heal!).
- **Lv.5 Sovereign Ascension**: Magnet CD drops to **`2.8s`** (`3` items stripped per pulse!), **`2.2s` EMP stun**, and `3×3` aura **also heals adjacent allies `+20 HP/s`**!
- **Mythic Hero Ultimate (`12s` CD — 不朽圣光天穹 / *Immortal Aegis Sanctuary*)**: Restores **`+50%` Max HP** to all allied plants in `3×3` (and **`+25%`** lawn-wide!), rips **ALL metallic items & Demolisher cores within `5` tiles**, unleashes a **`360` DMG Golden-Cyan EMP Dome (`260px`, `75px` knockback, `3.0s` stun)**, and drops **`3× COIN_SUN` (+75)**!
- **Primary `DamageBucket`**: `Kinetic` (EMP/thorns).

---

### 3.6 `ID 35` — `ApexDevourerSovereign` · **混沌铁壁吞天巨兽** (*Apex Devourer Sovereign*)

- **Converged Fantasy**: *Every Melee, Bruiser, Armor, Spike, and Devour fantasy united in one terrifying apex predator* — `8,400+` armored HP + Spikerock steel thorns & anti-vehicle crunch + **ultra-fast `1.5s` devour** (executes armored elites!) + **shockwave AoE roar on chew finish** + devour self-heal & sun burst!
- **Convergence Recipes (`Lv.4+` required)**:
  1. `UltimateIronDevourer (19)` + `SEED_SPIKEROCK (125)` → Surcharge **`+550`** *(canonical; Total `~1,225`)*
  2. `UltimateIronDevourer (19)` + `SEED_TALLNUT (125)` → Surcharge **`+550`** *(Total `~1,225`)*
  3. `UltimateIronDevourer (19)` + `SEED_TWINSUNFLOWER (150)` → Surcharge **`+525`** *(Total `~1,225`)*
  4. `UltimateIronDevourer (19)` + `SEED_CHERRYBOMB (150)` → Surcharge **`+525`** *(Total `~1,225`)*
  5. `UltimateIronDevourer (19)` + `SEED_JALAPENO (125)` → Surcharge **`+550`** *(Total `~1,225`)*
- **Canonical Host**: `SEED_CHOMPER` (works seamlessly on Grass, Lily Pad, and Roof Flower Pot!).
- **Combat & Utility Stats (`Lv.1 base` → *effective `Lv.4 / Lv.5` at `★0`*)**:
  - **Base HP**: **`8,400`** (`Lv.4`: **`12,600`**, `Lv.5`: **`14,700`**, `Hero Lv.5`: **`29,400`!**) · **Gargantuar slam cap: `1,200` DMG**.
  - **Ultra-Fast `1.5s` (`150 cs`) Devour**:
    - Vanilla Chomper `4200 cs` → Tier-2 `1680 cs` → **Tier-3 Apex `150 cs` (`1.5s`)!** *(Floor `120 cs` with `ShadowDevourBond` — never `0` cs instant loop!)*
    - **Executes**: ALL standard zombies + **Buckethead, Football, Screen Door, Ladder, Digger, Pogo, Dancer, AND `FrostplateElite` / `BlackFootballVanguard` / `BerserkFlagBearer` / `ShadowPhantomRider` once below `75%` HP**!
    - **Heavy Bite vs Unswallowables (`Gargantuar`, `Red-eye`, `MechaSummonerLord`, `AdaptiveOverlordBoss`, `ZOMBIE_BOSS`)**: Deals **`720` base `DAMAGE_SPIKE | DAMAGE_BYPASSES_SHIELD`** every `1.5s` (`Lv.4`: `1,008` — respects Raid Boss `15%/22%` single-hit cap!).
  - **Spikerock Steel Thorns & Anti-Vehicle Crunch**:
    - Continuous **`110/s` `DAMAGE_SPIKE`** (`+50%` vs armor/shields) to every zombie biting or crossing its tile (even while chewing!).
    - **Instant Vehicle Execution**: Pops **Zomboni & Catapult** tires on contact — deals **`450` recoil DMG** (zero instant-crush death!).
  - **Shockwave AoE Roar (On Chew Finish)**: Every completed `1.5s` swallow triggers a **`180px`, `±1` row seismic roar**: **`220` DMG** (`DAMAGE_BYPASSES_SHIELD`), **`48px` knockback**, **`1.2s` stagger**!
  - **Devour Self-Heal & Sun Burst**: Each completed swallow restores **`+35%` Max HP** (respects Anti-Heal!) + drops **`1× COIN_SUN` (+25)** + grants **`+3 EN`** (throttled max `1` burst per `150 cs`).
- **Lv.5 Sovereign Ascension**: Heavy bite vs Gargantuars/Bosses rises to **`950` base**, swallow execute threshold on Elites rises to **`90%` HP**, and **Roar applies `1.0s` stun & cracks `Frostplate`!**
- **Mythic Hero Ultimate (`12s` CD — 混沌吞天万噬劫 / *Chaos Leviathan Feast*)**: Snaps forward **`2.2` tiles** ignoring chew lock, **instantly executes up to `3` non-Boss zombies** (or deals **`1,400` armor-shredding bite** capped by Boss phase cap!), heals **`+60%` HP**, drops **`2× COIN_SUN` (+50)**, and slams a **`240px` chaos shockwave (`320` DMG, `80px` knockback, `2.0s` stun)**!
- **Primary `DamageBucket`**: `Pierce` (maw/spikes).

---

## 4. Mythic Tier-3 Visual, Dual-GLSL Shader & Audio Identity

Tier-3 Grand Apex Sovereigns MUST look and sound **unmistakably a full tier ABOVE Tier-2 Ultimates** — zero muddy clutter, zero PopCap asset rips, zero extra VRAM/FBO passes!

### 4.1 Visual Escalation Ladder (`Tier-1` → `Tier-2` → `Tier-3 Grand Apex`)

| Visual Layer | Tier-1 (`1..13`) | Tier-2 Ultimate (`14..21`) | **Tier-3 Grand Apex (`30..35`)** |
| :--- | :--- | :--- | :--- |
| **Body Scale** | `1.00×` | `1.05×` | **`1.12×`** anchored at feet pivot *(Exception: `GlacialSpike` keeps low height `1.02×` height / `1.18×` ground-width rune halo so backline stays crisp!)* |
| **Backplate Geometry** (`FusionRig`) | Simple tinted leaf/halo | Single glowing crest / orbiting gems | **Dual Counter-Rotating Sacred Geometry**: outer dodecagram/rune halo (`+0.35 rad/s`) + inner elemental ring (`-0.55 rad/s`) drawn via batched `mWhiteImage`/`mGlowImage` |
| **Overlay Sprite Slot** | `assets/fusions/sprite_01..21.png` | `sprite_22..29.png` | **`sprite_30..35.png` & `fusion_30..35.png`** (`FUSION_PORTRAIT_COUNT: 29 → 35`) — strict **90° right-facing** Flash-vector ink outline + Sovereign crown! |
| **Shader Effect** (`GLRenderer.cpp`) | `ImageFilter::None (0)` | `FrostfireBloom (5)` / `CoreChargeGlow (6)` | **NEW `ImageFilter::ApexPrismatic (fx = 7, texMode = 15)`** — single-tap iridescent prismatic rim shimmer (gold → white-hot → elemental tint), **GLSL ES 1.00 + GLSL 1.20**, `sizeof(GLVertex) == 32` unchanged! |
| **Overhead Badge** | Single-char circle (`阳/甲/蓝`) | Gold-bordered crest (`究`) | **Animated Diamond-Crowned Sovereign Crest (`神` / `APX`)** — compact `20×20` px pill, never overlaps `Lv.5` / `Hero` star! |

### 4.2 Optional Dual-GLSL Uber-Shader Mode (`ImageFilter::ApexPrismatic = 7`)

Extends M8's existing `GLRenderer.cpp` fragment block (`iter8-dual-glsl-hitstop-glow-spec.md` §3.2 — **zero `GLVertex` growth, zero FBOs, zero extra draw calls!**):

```glsl
// Append cleanly inside GLRenderer.cpp SHADER_CODE (ES 1.00 & GL 1.20 safe):
// ImageFilter::ApexPrismatic = 7 -> texMode = 15, fx = floor(15.0 * 0.5) = 7.0
if (fx > 6.5) {
    float a = texel.a;
    float a2 = a * a;
    float core = a2 * a2;
    float rim = clamp(1.0 - abs(a - 0.50) * 4.0, 0.0, 1.0);
    vec3 gold = vec3(1.0, 0.88, 0.42);
    vec3 prism = mix(v_color.rgb, gold, rim * 0.65);
    vec3 col = mix(prism, vec3(1.0, 0.99, 0.94), clamp(core * 1.18, 0.0, 1.0));
    fragColor.rgb = clamp(col * (1.0 + 0.30 * core), 0.0, 1.0);
    fragColor.a = clamp(a * v_color.a * (1.08 + 0.25 * rim), 0.0, 1.0);
}
```
*Fallback check*: `MemoryImage` software path ignores `ImageFilter = 7` safely; `mediump float` range check: `texMode = 15 <= 2048` exact!

### 4.3 Mythic Audio Signature & Impact Hitstop (`Board::TriggerFusionEntryWarcry`)

- **Impact FX (M8 Zero-RNG Render Hitstop)**: Priority **`3`**, `6 cs` luminous golden-prismatic flash (`alpha <= 115/255`), damped micro-shake `(3.5, 4.0) px`, `18 cs` decay!
- **3-Beat Staggered Convergence Fanfare** (throttled via existing burst queue, `3×`-speed safe, `0` RNG):
  1. `t = 0 ms`: `FOLEY_PRIZE` (`+1.5` st, `vol 0.95`) + `SOUND_HUGE_WAVE` (`vol 0.55`)
  2. `t = +90 ms`: `FOLEY_CHIME` (`+4.0` st, `vol 0.85`)
  3. `t = +180 ms`: Elemental Resonance Chord:
     - `30/31/33` (Frostfire/Glacier): `FOLEY_FROZEN` (`+2.0` st) + `FOLEY_FLAME` (`-1.0` st)
     - `32` (Abyssal Gloom): `FOLEY_HYPNO` (`-2.0` st) + `FOLEY_FUME` (`-3.0` st)
     - `34` (Immortal Aegis): `FOLEY_MAGNETSHROOM` (`+2.0` st) + `FOLEY_SUN` (`+4.0` st)
     - `35` (Devourer): `FOLEY_BIGCHOMP` (`-2.0` st) + `FOLEY_THUMP` (`0.0` st)
- **Grand Entry Cataclysm (One-Shot on Forging!)**: Scaled Tier-2 Warcry × `1.5×` radius/damage (`360px` shockwave, `520` dmg bypassing shields, instant Frostplate crack + Demolisher disarm + `1.8s` board stun within `±2` rows!).

---

## 5. Edge-Case, Terrain, Synergy & Boss Counter-Balance Matrix

### 5.1 Complete Terrain & Vanilla Interaction Matrix

| Sovereign (ID) | Grass | Pool (Lily Pad) | Roof (Pot) | Pumpkin Wrap | Coffee Bean | Imitater Catalyst | Bungee (w/o Umbrella) | Gargantuar / Zomboni | Digger / Balloon |
| :--- | :-: | :-: | :-: | :-: | :-: | :-: | :--- | :--- | :--- |
| `ApexOmniPea` (30) | Yes | Yes | Yes (straight!) | Yes | N/A | Yes (50/50 ★) | Vulnerable | `1,200` smash cap, `3,800` HP, `45/s` chill thorns | 3-lane suppresses; cherry splash hits rear Digger |
| `ApexAstralMelon` (31) | Yes | Yes | Yes (**lobbed!**) | Yes | N/A | Yes (50/50 ★) | Vulnerable | Backline (`1,600` HP) | Hits **submerged Snorkel** + Roof slope! No Balloon |
| `ApexAbyssalGloom` (32) | Yes | Yes | Yes | Yes | **Needed (Day if asleep)** | Yes (50/50 ★) | Vulnerable | `2,600` HP + massive sustain; Boss immune to hypno | **`3×3` shreds Digger** & reveals `ShadowPhantom`! |
| `ApexEternalGlacierSpike` (33) | Yes | **NO** | **NO** | **NO** | N/A | Yes (50/50 ★) | **Immune** (ground!) | **`12` regen charges**, pops tires + `2.5s` freeze | **Hits tunneling Diggers** (`DAMAGES_UNDERGROUND`)! |
| `ApexImmortalAegis` (34) | Yes | Yes | Yes | Yes | N/A | Yes (50/50 ★) | Vulnerable | **`14,000` HP + `1,200` smash cap**, dual magnet | **Blocks Vaulter/Dolphin/Pogo/Phantom**, strips Pickaxe! |
| `ApexDevourerSovereign` (35) | Yes | Yes | Yes | Yes | N/A | Yes (50/50 ★) | Vulnerable | **Pops Zomboni (`450` recoil)**, `720` Garg bite! | **Snaps Digger** on rise in `1.5s`! |

> **Vanilla Mode Isolation**: **Almanac**, **Zen Garden** (except optional Trophy Specimens `bits 8..13` on victory!), **Store**, **I, Zombie**, **Vasebreaker**, **Wall-nut Bowling**, **Art Challenge**, and **`.dmo` v8 replays** remain **100% unaffected**. **F1 Quick Codex** gains a clean **Tier-3 Apex Sovereign Row** inside Tab 3 (`究极进化`) + click/tap 3-stage lineage flowchart (`T1 → T2 → T3`).

### 5.2 Mutant Elite & M8 4-Phase Boss Raid Counter-Balance Verification

| Threat | Balance Check vs. Tier-3 Grand Apex Squad | Verdict |
| :--- | :--- | :--- |
| **`M8 4-Phase Raid Boss`** (`2,496` Std / `12,600` Garg / **`24,000` Endless Cap**) | Single-hit cap (`15%` normal / `22%` Broken) & per-tick cap (`18%` / `25%` Broken) hold **100%**. Even **3 firing Apexes** (`OmniPea` `~286` single-lane + `AstralMelon` `~355` + `Devourer` `~1,008` bite) respect P1 Adaptive Resistance (`35–45%` DR on top bucket!), P2 Frost-Ward (`0.65×` normal chill, `2.5×` Blue Frostfire breaks!), P3 Anti-Heal (`-85%` cuts Aegis/Gloom/Devourer heal drastically!), and P4 Enrage (`22s`!). **Typical kill time: `14–28s` thrilling climax!** | **Balanced** |
| **Dynamic Endless Apex-Aware Boss Scaling** *(Optional M8 tuning knob, Flag `10+`)* | If `>= 3` Tier-3 Apex Sovereigns are alive simultaneously during Flag `10+` Raid Boss spawn, scale Boss Raid cap smoothly: `24,000 + 3,000 × min(4, apexCount - 2)` (max **`36,000`**), ensuring full-Apex Endless runs still feel heroic without spongy `100,000` HP stalls! | **Zero-wall scaling** |
| **`FrostplateElite (1)`** | Blocks freeze until broken; `OmniPea` / `AstralMelon` / `GlacierSpike` blue frostfire shreds plate at `2.5×/3.0×`! | **Rewarding counter** |
| **`BlackFootballVanguard (2)`** | `-85%` Anti-Heal cuts `ImmortalAegis` regen (`90 → 13.5/s`), `AbyssalGloom` lifesteal, and `Devourer` swallow heal until helm is stripped (`Aegis`/`GlacierSpike` Magnet counters cleanly!). | **Real threat** |
| **`ShadowPhantomRider (6)`** | `ImmortalAegis` physically blocks its blink; `AbyssalGloom` strips `60%` dodge + stuns `150 cs`! | **Clean synergy** |
| **`SiegeDemolisher (7)`** | `GlacierSpike` & `ImmortalAegis` auto-disarm/detonate its armed core for `600` friendly AoE! | **Clean counter** |
| **Catapult / Bungee / Zomboni** | Catapult still lobs over `ImmortalAegis` (pair w/ Umbrella Leaf!). Bungee still kidnaps non-Spike Apexes (protect w/ Umbrella Leaf!). | **Zero dead counters** |
| **Mobile FPS / Lag Guards** | Global Chill Pools capped **`8`** (`3/row`); Hypno capped **`2/s`**; Sun Burst capped **`150/10s/unit`**; single-batch `mGlowImage` shaders (`0` FBO passes!). | **60 FPS safe** |

### 5.3 Touchscreen Ergonomics (iOS & Android — Zero Hover-Only UI!)

- **Drag/Select Highlighting**: Selecting any Apex catalyst illuminates valid Tier-2 hosts:
  - **Ready (`Lv.4+` & Sun)**: Triple Spinning **Gold-Prismatic Crown Ring** (`"合体成神!"` / `"APEX!"`).
  - **Locked (`< Lv.4` / Short Sun / Non-Ground)**: Static Dashed **Magenta-Gold Ring** (`"需4级"` / `"缺阳XXX"` / `"仅陆地"`).
- **Preview Pill**: Offset **`-72px`** above finger/pointer, clamped inside `[8..792, 8..540]`, showing **Sovereign thumbnail + total surcharge + `"Lv.4+"` status badge** (thumb never covers text!).
- **Safe Release**: Releasing on a locked Tier-2 host plays muted tap + floating toast (`"需4级才可合体为终极神!"` / `"Need Lv.4 for Apex!"`) — **zero sun spent, zero recharge lost!**
- **Codex Tap Targets**: Tier-3 Apex cards `>= 44px` tall, tap any Sovereign card to open its full convergence path (`T1 → T2 → T3`) & consolidated ability badges (`zero hover required`).

---

## 6. Downstream Engineering Impact Table (Handoff Checklist)

| Agent / Subsystem | Exact Files & Required Changes |
| :--- | :--- |
| **`pvz-engine-core`** | `src/Lawn/System/LevelingSystem.{h,cpp}`: Append `PlantFusionType` **`30..35`** (`Count = 36`, `LEVELING_MAX_FUSION_TYPE = 35U`, gap `22..29` safely returning `None/invalid` until populated!), `FusionTier::Tier3Apex = 3`, `ProjectileFusionEffect` **`13..15`**, `EvolutionCheckStatus::NeedLevel4 = 5`, `kApexRecipes`, `FindPlantApex()`, `EvaluateApexEligibility()`, `GetApexCodexInfo()`, damage/HP overrides, synergy bond masks, CN/EN display names/warcry names/tags. |
| **`pvz-board-core`** | `src/Lawn/Board.{h,cpp}`: Add `Check #3 (Tier-3 Apex)` in `CanPlantAt()` before `Plant::IsUpgrade()`; extend `ExecutePlantEvolutionAt()` (or `ExecutePlantApexAt()`) for `Lv.4+` / `Alchemy Duo Lv.3` / `mSpecBranch` + `mIsAsleep` preservation / `+160 XP`, `+100 ★`, `+40 EN` (+`+15 EN` first-time triumph); add transient `mChillPools[8]` update/draw; extend `TriggerFusionEntryWarcry()` with Tier-3 Cataclysm; add Boss Apex-aware Endless cap (`24k → 36k` knob). |
| **`pvz-combat-plants`** | `src/Lawn/Plant.{h,cpp}`, `src/Lawn/Projectile.cpp`: Implement all 6 Sovereigns (`30..35`) — `30` 3×4 zero-thaw frostfire-cherry volley + Living Blue-Torch + sun + thorns; `31` `140px` meteor + chill pool + `25%` Butter + `2nd`-volley bonus barrage; `32` `3×3` 5-pulse piercing frost-shadow + vamp + `30%` hypno (`2/s` cap) + sun + Plantern fog/stealth reveal; `33` `12` self-repair charges + `85` shred + underground Digger + `3.5s` cryo-magnet & Demolisher detonate; `34` `14,000` Tall-nut + blink block + `3.5s` dual magnet + `3×3` `35%` DR (`0.30×` floor) + sun/coin sweep + `90/s` regen; `35` `8,400` armored HP + `1.5s` devour (`75%` elite execute / `720` Garg bite) + `110/s` steel thorns + vehicle crunch + AoE roar + heal/sun burst. Restore `mLaunchRate` on load for `30, 32, 34`. |
| **`pvz-combat-zombies`** | `src/Lawn/Zombie.cpp`: Hook `ShadowPhantomRider` blink intercept vs `ApexImmortalAegis` & dodge-strip/stun vs `ApexAbyssalGloom`; confirm `SiegeDemolisher` disarm/detonate from `33/34`; verify `Frostplate` & Raid Boss `15%/22%` single-hit / `18%/25%` tick caps hold against all 6 Apexes + `ApexAbyssalGloom` charm immunity on Boss/Garg. |
| **`pvz-modes-progression`** | `src/Lawn/ZenGarden.cpp`: Unlock Tier-3 Apex Specimens in Conservatory (`mUnlockedSpecimenMask` bits `8..13`) on match win with Sovereign deployed. |
| **`pvz-ui-widgets`** | `src/Lawn/Board.cpp` Codex / HUD, `ToolTipWidget`: Render Tier-3 **Triple Prismatic Crown Ring**, `-72px` mobile preview pill, `神/APX` badge, F1 Codex Tab 3 **3-tier lineage convergence tree (`T1 → T2 → T3`)**, tap-to-inspect cards (`>= 44dp` targets). Zero opaque stickers! |
| **`pvz-animation-effects`** | `src/Lawn/System/FusionRig.{h,cpp}`, `src/Lawn/System/LevelingVfx.{h,cpp}`: Bump `FUSION_PORTRAIT_COUNT` `29 → 35`; `MapVisualSlotToBaseFusion` for `30..35`; `+12%` feet-anchored scale (`1.02×` height for `33`), dual counter-rotating sacred rune halos, Chill Scorch Pool radial shader draw, Apex Prismatic convergence burst. |
| **`pvz-graphics-renderer`** | `src/SexyAppFramework/graphics/Image.h`, `GLRenderer.cpp`: Append optional `ImageFilter::ApexPrismatic = 7` (`texMode = 15`, ES 1.00 & GL 1.20 dual-verified, `sizeof(GLVertex) == 32` unchanged, zero FBOs!). |
| **`pvz-audio-music`** | `src/Lawn/System/Board.cpp` / `PvzpFoley`: Wire **3-beat staggered Mythic Convergence Fanfare** (`0 / +90 / +180 ms`) + elemental chord, throttled & `3×`-speed safe. |
| **`pvz-asset-pipeline`** | `assets/fusions/sprite_30..35.png` & `fusion_30..35.png` (6 Clean-Room 90° right-facing Mythic Sovereign sprites + portraits, bundled automatically for Win/Android/iOS), CN/EN localization strings (`§3`, `§5.3`). |
| **`pvz-save-demo`** | `src/Lawn/System/SaveGame.cpp`, `scripts/pvzp-v4-converter.py`: Bump `LEVELING_MAX_PROJECTILE_FUSION_EFFECT` `12 → 15`, `LEVELING_MAX_PLANT_FUSION_TYPE` `21 → 35`, safely validate active `1..21` + `30..35` (skipping unassigned gap `22..29` cleanly until populated!), restore `mLaunchRate` on load. Zero byte changes to Tags `7/8/14/15` or `UEXT_FIELD_GARDEN_META = 5`! |
| **`pvz-mobile-ios-android`** *(Phase 2 — on-demand only)* | Verify APK/IPA bundling of `sprite_30..35.png` / `fusion_30..35.png`, `>=44dp` touch targets, `MAX_CHILL_POOLS_GLOBAL = 8` perf on real devices, suspend/resume mid-Apex save restore. |
| **`pvz-test-engineer` / `pvz-qa-verifier`** | Extend `tests/test_leveling_v4_parity.py` + C++ unit checks per §6.1 below; independent read-only audit before PC sign-off. |

### 6.1 Concrete Acceptance & Automated Test Scenarios

1. **Enum & `.v4` Parity (`tests/test_leveling_v4_parity.py`)**: `PlantFusionType` IDs `0..21` unchanged, `30..35` exact, `Count == 36`, `LEVELING_MAX_PLANT_FUSION_TYPE == 35`, `ProjectileFusionEffect 13..15`, `LEVELING_MAX_PROJECTILE_FUSION_EFFECT == 15`, gap IDs `22..29` gracefully reset to `None` while unassigned; `.v4` roundtrip preserves all 6 Apexes, `mLaunchRate`, `mBaseMaxHealth`, `mSpecBranch`, `mIsAsleep`, and `mIsHero`.
2. **Convergence Gating & Inheritance**: Dropping catalyst onto Tier-2 at `Lv.3` (without Alchemy Duo) safely rejects (`NeedLevel4`, zero sun spent, zero CD); at `Lv.4` with exact surcharge it converges (incl. upgrade catalysts like `SEED_GATLINGPEA`/`SEED_TWINSUNFLOWER`/`SEED_SPIKEROCK`/`SEED_GLOOMSHROOM`/`SEED_WINTERMELON`/`SEED_GOLD_MAGNET`); Alchemy Duo drops gate to `Lv.3` at `-60%`; rewards `+160 XP`, `+100 ★`, `+40 EN` (`+55` first time!); `mIsAsleep` preserved on `ApexAbyssalGloom`.
3. **All 6 Lineage Apex Mechanics**:
   - `30 ApexOmniPea`: fires 3×4 zero-thaw blue frostfire bolts, triggers `85px` cherry splash without thawing chilled foes, ignites passing peas `2.6×`, generates sun, `3,800` base HP + `45/s` thorns.
   - `31 ApexAstralMelon`: `140px` meteor leaves `3.5s` pool (global cap `<= 8`), procs `25%` Butter stun, lobs `+2` adjacent barrage shots every `2nd` volley, works on Roof slopes & hits Snorkelers.
   - `32 ApexAbyssalGloom`: `3×3` 5-pulse shield-pierce + heal (respects Anti-Heal) + `30%` hypno (`<= 2/s` cap) + sun + clears Fog & reveals/stuns `ShadowPhantomRider`; sleeps if never awakened in Day.
   - `33 ApexEternalGlacierSpike`: rejected on Pool/Lily Pad/Roof Pot; `12` regen charges absorb Garg/Zomboni; hits underground Digger; strips metal & detonates `SiegeDemolisher` (`600` friendly AoE).
   - `34 ApexImmortalAegis`: `14,000` base HP, blocks Vaulter/Dolphin/Pogo/`ShadowPhantom` blink, `3.5s` dual magnet strip, `3×3` `35%` DR (`0.30×` floor), `2× SUN/16s`, `65/s` thorns, `90/s` regen (cut by Anti-Heal).
   - `35 ApexDevourerSovereign`: `8,400` base HP, `1.5s` devour executes elites `<75%` HP, `720` bite vs Garg/Boss, `110/s` steel thorns, pops Zomboni (`450` recoil), roar + `+35%` heal + `COIN_SUN` + `+3 EN`.
4. **Boss Raid & Performance Gate**: Against M8 4-Phase Raid Boss (`Standard` / `Inferno` / `Endless Flag 20`), confirm all `15%/22%` single-hit & `18%/25%` tick caps hold, Adaptive Resistance responds to primary `DamageBucket`, and 6 simultaneous Apexes maintain smooth 60 FPS with dual GLSL ES 1.00 + GL 1.20 compilation clean (0 warnings, `sizeof(GLVertex) == 32`).
5. **Vanilla & `.dmo` v8 Non-Regression**: Vanilla 1.2.0.1073 Adventure saves & `.dmo` v8 playback remain byte-identical with leveling OFF (`Tag 21` omitted).
