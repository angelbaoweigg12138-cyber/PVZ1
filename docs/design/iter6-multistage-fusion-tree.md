<!--
Copyright (C) 2026 Zhou Qiankang <wszqkzqk@qq.com>
SPDX-License-Identifier: LGPL-3.0-or-later
-->

# Multi-Stage Fusion & Tier-2 Ultimate Evolution Tree (融合以后再融合) — Gameplay Design Document (GDD)

| Metadata | Value |
| :--- | :--- |
| **Document ID** | `GDD-EPIC-006` (Iteration #6 / Milestone M6) |
| **Status** | Locked for Phase 1 (Windows PC Implementation) |
| **Classification** | **New Content / Toggleable Feature** (gated cleanly behind `Board::IsPlantLevelingActive()`; coexists with vanilla GOTY 1.2.0.1073 saves & `.dmo` v8; NOT gated by `#ifdef PVZP_DO_FIX_BUGS`) |
| **Baseline** | *Plants vs. Zombies: GOTY 1.2.0.1073* (`100 Hz` tick loop, `800×600` canvas) + Iteration #1 Dual-Layer Leveling (`GDD-EPIC-001`) + Iteration #2/#5 13 Tier-1 Fusions (`GDD-EPIC-002`) + Iteration #3 Heroes/Skills/Overlord (`GDD-EPIC-003`) |
| **Target Phase** | Phase 1: Windows PC first (touch-ready, cross-platform C++20 & dual-GLSL clean for Phase 2 Android/iOS) |
| **Clean-Room Status** | **100% Clean-Room** — 8 brand-new custom sprite/portrait slots (`sprite_22..29.png`, `fusion_22..29.png`) under `assets/fusions/`; zero copyrighted PopCap assets |
| **Author** | `pvz-game-designer` |

---

## 1. Executive Summary & Design Philosophy

Previous iterations shipped **13 Tier-1 Fusions**, **Lv.1–5 In-Match Growth**, **★0–5 Mastery**, **4 Tactical Active Skills**, and **Crown Hero Plants / Zombie Overlords**. However, fusion currently terminates after a single step (`A + B -> Done`), making gameplay feel flat compared to the core thrill of *PvZ Fusion Mod*: **chaining Tier-1 hybrids into awe-inspiring Tier-2 Ultimate Evolutions ("融合以后再融合")**.

Iteration #6 upgrades Fusion into a **true 2-stage evolutionary tree** without bloating the roster with filler:

1. **13 → 8 Zero-Gimmick Ultimate Tree**: Every single one of our **13 existing Tier-1 Fusions** (100% coverage, zero orphans!) evolves cleanly into one of **8 iconic Tier-2 Ultimate Fusions** (`PlantFusionType` IDs `14..21`) organized across **4 distinct tactical lineages** (2 Ultimates per lineage).
2. **100% Logical & Visual Honesty**: Every ingredient in every recipe visibly and mechanically justifies the final plant. **Zero anti-synergies** (no orange fire thawing ice!) and **zero lost weapon fantasies** (a shooting plant never loses its gun; a Blue Torch fusion never stops igniting passing peas).
3. **Deeply Coupled to Growth, Heroes & Skills**:
   - Tier-2 Evolution requires the Tier-1 host to reach **`Lv.3`** (earned through real combat/sun/tank XP or boosted by `[Q] Sun Surge`), turning leveling from a passive stat bump into an active **evolution unlock trigger**!
   - Evolving preserves `mPlantLevel` / `mPlantXp` (plus **`+80 XP`**, **`+50` Mastery** to host & catalyst, and **`+25` Tactical Energy**), inherits `mIsHero = true`, and automatically upgrades a Hero's `12s` Ultimate to its **Signature Lord Ultimate**.
4. **Anti-Steamroll Economy (`450–925` Total Sun, core paths `550–900`)**: Transparent **Evolution Sun Surcharge** normalizes cheap Tier-1 paths so every Ultimate feels as earned and climactic as vanilla *Cob Cannon* (`700` sun) — setting up **M7 (Roguelike Wave Modifiers & Difficulty Tiers)** and **M8 (Mutant/Fusion Elite Zombies)**.
5. **Zero-Breakage `.v4` Persistence**: Existing `SAVE4_CHUNK_LEVELING = 21` Tag `7` (`16B/rec`) and Tag `8` (`5B/rec`) wire layouts stay **100% unchanged**. Existing Tier-1 IDs `1..13` and `ProjectileFusionEffect` IDs `0..8` are **never renumbered**.

### Verified Engine & Vanilla Baselines Referenced

| Constant / Subsystem | Exact Verified Value | Source Location |
| :--- | :--- | :--- |
| Tick rate & canvas | `100 ticks = 1.0 s`; `BOARD_WIDTH = 800`, `BOARD_HEIGHT = 600`; `LAWN_XMIN = 40`, `LAWN_YMIN = 80` | `src/GameConstants.h` |
| Vanilla `gPlantDefs` costs | Pea `100`, Sun `50`, Cherry `150`, Nut `50`, Snow `175`, Chomper `150`, Repeater `200`, Sun-shroom `25`, Fume `75`, Hypno `75`, Ice-shroom `75`, Doom `125`, Threepeater `325`, Jalapeno `125`, Spikeweed `100`, Torch `175`, Tall-nut `125`, Starfruit `125`, Pumpkin `125`, Magnet `100`, Gatling `250`, Twin Sun `150`, Gloom `150`, Winter Melon `200`, Gold Magnet `50`, Spikerock `125`, Cob `500` | `src/Lawn/Plant.cpp` L137–L191 |
| Vanilla refresh tiers | Fast `750` cs (`7.5s`), Slow `3000` cs (`30s`), Very Slow `5000` cs (`50s`) | `src/Lawn/Plant.cpp` L137–L191 |
| Vanilla launch rates | Pea/Snow/Rep/3P/Fume `150` cs; Gloom `200` cs; Melon/Winter `300` cs; Sun `2500` cs (`SunShield` `2125` cs) | `src/Lawn/Plant.cpp` L137–L191, L6739 |
| Projectile base DMG | Pea/Snow/Puff/Star/Spike `20`; Fireball/Cabbage/Butter `40`; Melon/Winter `80` (`splash = dmg/3`) | `src/Lawn/Projectile.cpp` L198–L208 |
| Zombie base HP tiers | Normal `270` (`200+70`), Cone `+370`, Bucket/Door `+1100`, Football `+1400`, Gargantuar `3000`, Red-eye `6000` | `src/Lawn/Zombie.cpp` L197–L231 |
| Level XP thresholds | `PLANT_LEVEL_XP_THRESHOLDS[5] = { 0, 45, 155, 365, 705 }`; Tier-1 fusion grants `+50 XP` (starts `Lv.2`!) | `src/Lawn/System/LevelingSystem.h` L49; `Board.cpp` L533 |
| Leveling multipliers | DMG `{1.00, 1.12, 1.25, 1.40, 1.60}`, Interval `{1.00, 0.94, 0.88, 0.82, 0.75}`, HP `{1.00, 1.15, 1.30, 1.50, 1.75}` | `src/Lawn/System/LevelingSystem.cpp` L37–L39 |
| Mastery ★0..5 | Mult `1.0 + 0.06*★`; Starting XP `{0,0,0,16,29,45}`; Pending cap `300/seed` | `src/Lawn/System/LevelingSystem.h` L40, L57 |
| Existing Hero constants | `MAX_HERO_PLANTS = 2`, `HERO_HP_MULT = 2.0f`, `HERO_DMG_MULT = 1.5f`, `HERO_SPD_INTERVAL_MULT = 0.80f`, `HERO_ULT_INTERVAL_CS = 1200`, `COMBINED_MIN_INTERVAL_MULT = 0.30f` | `src/Lawn/System/LevelingSystem.h` L219–L245 |
| Existing Fusion assets | `FUSION_PORTRAIT_COUNT = 21` (`assets/fusions/sprite_01..21.png` & `fusion_01..21.png`) | `src/Lawn/System/LevelingVfx.h` L260 |
| Existing Codex modal | `kCodexX = 36, kCodexY = 44, kCodexW = 728, kCodexH = 512`, Close `(716, 54, 32×32)`, `mCodexTab` (`0, 1`) | `src/Lawn/Board.cpp` L112–L124 |
| Existing `.v4` tags | `SAVE4_CHUNK_LEVELING = 21`, Tag `7` (`16B/rec`: `u32 id, i32 type, i32 counter, i32 accum`), Tag `8` (`5B/rec`: `u32 id, u8 eff`) | `src/Lawn/System/SaveGame.cpp` L1962–L1988 |

---

## 2. Multi-Stage Fusion Engine Architecture (`Tier 1 -> Tier 2 Ultimate`)

### 2.1 Backward-Compatible Enum Allocations (NO Renumbering!)

In `src/Lawn/System/LevelingSystem.h`:

```cpp
// Serialized by numeric value inside .v4 SAVE4_CHUNK_LEVELING Tag 7. NEVER renumber!
enum class PlantFusionType : int32_t
{
    None = 0,
    // --- Tier-1 Fusions (Iteration #2 & #5 — UNCHANGED) ---
    SunPea = 1,
    ArmorPea = 2,
    SunShield = 3,
    FrostFlame = 4,
    TwinFrost = 5,
    IronChomper = 6,
    CherryPea = 7,
    FrostSpike = 8,
    MagmaMelon = 9,          // Display name: 冰焰西瓜投手 / Frostfire Melon
    VampireFume = 10,
    BlueTorch = 11,
    MagnetNut = 12,
    FrostThreepeater = 13,
    // --- Tier-2 Ultimate Fusions (Iteration #6 — NEW) ---
    UltimateBlueGatling = 14,      // 究极蓝火机枪 (Frostfire DPS)
    UltimateFrostfireTri = 15,     // 究极三线冰焰神 (Frostfire DPS)
    UltimateFrostfireMelon = 16,   // 究极冰焰陨星瓜王 (Artillery & Blast)
    UltimateSolarCannon = 17,      // 究极炽阳爆裂加农 (Artillery & Blast)
    UltimateSolarMagnetAegis = 18, // 究极圣光磁暴壁垒 (Fortress & Econ)
    UltimateIronDevourer = 19,     // 究极铁壁吞噬巨兽 (Fortress & Melee)
    UltimateBloodGloom = 20,       // 究极嗜血暗影魔菇 (Shadow Control)
    UltimateGlacialSpike = 21,     // 究极极寒冰霜帝王刺 (Ground Execution)
    Count = 22
};

// Serialized by numeric value inside .v4 SAVE4_CHUNK_LEVELING Tag 8. NEVER renumber!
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
    // --- Tier-2 Ultimate Projectile Effects (NEW) ---
    UltimateBlueGatling = 9,    // 4-barrel blue-frostfire bolt (DAMAGE_FREEZE, pierce, shatter)
    UltimateFrostfireTri = 10,  // 3-lane blue-frostfire wave orb (DAMAGE_FREEZE, pierce)
    UltimateFrostfireMelon = 11,// Glacial-blue meteor melon (DAMAGE_FREEZE, 125px blast, shatter)
    UltimateSolarCannon = 12,   // Solar-cherry explosive shell (heavy AoE + knockback + sun/EN)
};
```

> **Note**: `UltimateBloodGloom`, `UltimateSolarMagnetAegis`, `UltimateIronDevourer`, and `UltimateGlacialSpike` resolve attacks directly in `Plant::DoSpecial` / spray / melee / spike update loops (just like `VampireFume`, `MagnetNut`, `IronChomper`, and `FrostSpike`), so zero unused `ProjectileFusionEffect` values are allocated.

### 2.2 New Tier & Evolution Lookup Contracts (`LevelingSystem.h/.cpp`)

```cpp
enum class FusionTier : uint8_t { None = 0, Tier1 = 1, Tier2Ultimate = 2 };

struct EvolutionRecipe
{
    PlantFusionType mResult;        // 14..21
    PlantFusionType mRequiredTier1; // 1..13
    SeedType        mCatalystSeed;  // Resolved incoming seed (never SEED_IMITATER)
    SeedType        mPreferredHost; // Canonical host (SEED_NONE = preserve existing host!)
    int             mSunSurcharge;  // Extra sun deducted on evolution (0 for usable-coin modes)
    int             mBonusXp;       // Extra bonus XP above base +80 (rewards shop upgrade catalysts)
    bool            mRequireGroundOnly;
};

struct EvolutionCodexInfo
{
    PlantFusionType mResult;
    PlantFusionType mPrimaryTier1;
    SeedType        mParentA;
    SeedType        mParentB;
    SeedType        mPrimaryCatalyst;
    int             mTotalSunExample;
    int             mLineageIndex; // 0=Frostfire, 1=Artillery, 2=Fortress, 3=Control
};

enum class EvolutionCheckStatus : uint8_t
{
    NoRecipe = 0,
    Ready = 1,
    NeedLevel3 = 2,
    NeedSun = 3,
    InvalidTerrain = 4
};

FusionTier GetFusionTier(PlantFusionType theFusion);
bool IsTier1Fusion(PlantFusionType theFusion);
bool IsTier2Ultimate(PlantFusionType theFusion);
bool IsSeedEvolutionCatalyst(SeedType theSeedType);

// Caller MUST resolve SEED_IMITATER to its effective SeedType before calling.
PlantFusionType FindPlantEvolution(
    PlantFusionType theExistingFusion,
    SeedType        theExistingHost,
    SeedType        theIncomingSeed,
    SeedType*       outResultHost = nullptr,
    int*            outSunSurcharge = nullptr,
    int*            outBonusXp = nullptr);

EvolutionCheckStatus EvaluateEvolutionEligibility(
    PlantFusionType theExistingFusion,
    SeedType        theExistingHost,
    int             theExistingLevel,
    SeedType        theIncomingSeed,
    int             theCurrentSun,
    bool            theWaiveSunSurcharge, // true for Conveyor / Slot / Raining Seeds coins
    PlantFusionType* outResult = nullptr,
    SeedType*        outResultHost = nullptr,
    int*             outSunSurcharge = nullptr);

int GetEvolutionRecipeCount(); // returns 8
EvolutionCodexInfo GetEvolutionCodexInfo(int theIndex); // 0..7
std::string GetEvolutionHintText(EvolutionCheckStatus theStatus, int theMissingSun);
```

### 2.3 Critical Precedence & `Board::CanPlantAt` Contract (Upgrade Catalyst Bug Prevention!)

Currently, `Board.cpp:4103` rejects upgrade seeds (`SEED_GATLINGPEA`, `SEED_GLOOMSHROOM`, `SEED_WINTERMELON`, `SEED_SPIKEROCK`, `SEED_TWINSUNFLOWER`, `SEED_GOLD_MAGNET`) with `PLANTING_NEEDS_UPGRADE`, and `Board.cpp:434` blocks any plant with `mFusionType != None`. **Iteration #6 MUST update `Board.cpp` in this exact order:**

1. Split eligibility helper:
   - `IsPlantEligibleForTier1Fusion(p)`: unchanged (`p->mFusionType == None`, alive, not bungee/doingSpecial/imitater).
   - `IsPlantEligibleForTier2Evolution(p)`: `p && !p->mDead && !p->mSquished && p->mIsOnBoard && LevelingSystem::IsTier1Fusion(p->mFusionType) && p->mOnBungeeState == NOT_ON_BUNGEE && p->mState != STATE_DOINGSPECIAL && p->mSeedType != SEED_IMITATER`.
2. In **`Board::CanPlantAt(col, row, theSeedType)`**:
   - **Check #1 (existing vanilla upgrade)**: `aNormalPlant->IsUpgradableTo(theSeedType)` — keep **first** ONLY when `aNormalPlant->mFusionType == None`!
   - **Check #2 (Tier-1 Fusion)**: If `IsPlantEligibleForTier1Fusion(aNormalPlant)` and `FindPlantFusion(...) != None` → `PLANTING_OK`.
   - **Check #3 (Tier-2 Evolution — BEFORE `Plant::IsUpgrade(theSeedType)`!)**: If `IsPlantEligibleForTier2Evolution(aNormalPlant)` and `FindPlantEvolution(aNormalPlant->mFusionType, aNormalPlant->mSeedType, aIncomingSeed, ...) != None`:
     - Even if `theSeedType` is `SEED_GATLINGPEA`, `SEED_TWINSUNFLOWER`, `SEED_GLOOMSHROOM`, `SEED_WINTERMELON`, `SEED_SPIKEROCK`, or `SEED_GOLD_MAGNET`, **bypass** the `PLANTING_NEEDS_UPGRADE` error!
     - **CRITICAL**: Return `PLANTING_OK` **ONLY** when `EvaluateEvolutionEligibility(...) == EvolutionCheckStatus::Ready`. If status is `NeedLevel3` or `NeedSun`, return `PLANTING_NOT_HERE` (so clicking won't spend the card or silently fail!), while **`DrawGroundTargetingOverlays`** still renders the locked amber-violet ring and crisp status label (`"需3级"` / `"缺阳XXX"`).
     - Note for **`FrostSpike` (host=`SEED_SPIKEWEED`) + `SEED_SPIKEROCK`**: Checking Tier-2 Evolution when `aNormalPlant->mFusionType != None` prevents vanilla Spikerock overwrite from destroying the fusion and cleanly promotes host to `SEED_SPIKEROCK` + `UltimateGlacialSpike`!
   - **Check #4 (Tier-2 Hard Cap)**: If `IsTier2Ultimate(aNormalPlant->mFusionType)` → ALWAYS reject normal planting with `PLANTING_NOT_HERE` (Pumpkin shell, First-Aid on Pumpkin, and Coffee Bean wake-up remain allowed!).
3. **Host Promotion & State Inheritance (`ExecutePlantEvolutionAt`)**:
   - **In-Place** (`aBaseSeed == aResultHost`): Keep exact `Plant` instance & `PlantID` (preserves projectiles in flight & Chomper chew state).
   - **Host Promotion** (e.g., `BlueTorch + Threepeater → SEED_THREEPEATER`, `SunShield (Sunflower) + Magnet → SEED_WALLNUT`, `FrostSpike (Spikeweed) + Spikerock → SEED_SPIKEROCK`): Preserve `mPlantXp`, `mPlantLevel`, `mIsHero`, `mHeroUltTimer`, `mHeroAuraTimer`, `mBaseMaxHealth` (take `std::max` with new override!), and `mIsAsleep` (if nocturnal). Destroy old plant, `AddPlant(col, row, aResultHost, SEED_NONE)`, apply Ultimate.
   - **Exact Cost Deduction**: Normal seed bank cost (`WasPlanted()` starts normal cooldown) + `mBoard->TakeSunMoney(aSurcharge)` (waived automatically for `CURSOR_TYPE_PLANT_FROM_USABLE_COIN` in Slot/Conveyor/Rain mini-games!).
   - **Exact Rewards**:
     - Retain existing `mPlantXp` (always `>= 155` since `Lv.3` required) and grant **`+80 + aBonusXp`** in-match XP!
     - Grant **`+50` Mastery XP** to `aBaseSeed` (via `aBaseImitater` split) AND **`+50` Mastery XP** to `aIncomingSeed` (via `aIncomingImitater` split).
     - Grant **`+25` Tactical Energy** (`TACTICAL_ENERGY_EVOLUTION = 25`).
     - Heal to **100% of new `mPlantMaxHealth`** (if `mIsHero`, automatically retains `HERO_HP_MULT = 2.0f` and `Lv.5`!).
     - Trigger upgraded celebratory VFX (`SpawnEvolutionBurst`: dual gold-violet pillar + shockwave ring + `FOLEY_PRIZE` + `FOLEY_CHIME` + `FOLEY_POWERUP` / pitch-raised chime) and floating popup `"究极进化! <名称>"` / `"ULTIMATE! <Name>"`.
4. **Tier-1 + Tier-1 Note (Explicitly Deferred to Keep Scope Clean)**:
   - Because each grid tile holds one normal plant, players evolve cleanly via **`Tier-1 Host + Base/Upgrade Seed`**. Cross-tile merging (`Glove` drag Tier-1 onto Tier-1) is **NOT** required in M6 — zero awkward cursor mode changes and 100% seamless PC + Touch ergonomics.

### 2.4 Strict Logical Consistency Audit (Rejected vs. Approved Pairings)

| Rejected Pairing | Why Rejected (Zero-Gimmick Law) | Approved Fix |
| :--- | :--- | :--- |
| `MagmaMelon` + red fire / thaw | Red fire melting chill creates crippling anti-synergy | Existing `MagmaMelon` is already **Blue Frostfire Melon** (`DAMAGE_FREEZE`, never thaws); evolving with **Cherry/Doom/Winter** amplifies frostfire shatter! |
| `TwinFrost` + `Gatling Pea` → "Blue-Flame Gatling" | Missing fire element — where did blue flame come from? | Primary recipe is `FrostFlame` (`Snow + Torch`) + `Gatling/Repeater`, OR `TwinFrost` + `Torchwood` — ALL paths contain `{Ice, Torch/Fire, Multi-Barrel}`! |
| `FrostThreepeater` + `Starfruit` → "Frostfire Star-Tri" | Named "冰焰" with no flame, or named "星" when built from Torch | Named **`究极三线冰焰神`** strictly from `{Threepeater, Snow/Ice, Torch}`; Starfruit excluded! |
| `BlueTorch` + `Repeater` → `UltimateBlueGatling` | Erases the player's frontline **Torchwood** support tile! | `BlueTorch` evolves instead into **`究极三线冰焰神`**, which **retains the Blue Torch passive** (ignites passing friendly peas into `2.4×` Blue Frostfire)! |
| `ArmorPea` + `IronChomper` / `Chomper` | Shooter permanently loses its ranged pea weapon! | `ArmorPea` evolves into **`UltimateSolarCannon` (Heavy Siege Path)** — keeps its armored HP (`3200+`), knockback, AND upgrades its gun into an explosive shell cannon! |
| `SunPea` (`150`) + `Cherry Bomb` (`150`) for `300` sun | Trivializes Adventure `1-3` at `300` sun! | Requires **`Lv.3` combat growth** + **`+250` Evolution Sun Surcharge** (`550–650` total)! |

---

## 3. Complete Roster: 8 Iconic Tier-2 Ultimate Fusions (4 Lineages)

> **Stats Baseline**: All DMG / HP numbers below are **base Lv.1 pre-multiplier** values before `GetPlantDamageMult(Lv, ★)` (remember: at evolution the plant is **`Lv.3+`**, so real in-game multiplier is already `≥1.25×` DMG / `0.88×` interval / `1.30×` HP!). Effective **Lv.3** and **Lv.5** preview numbers assume `★0` Mastery for clarity.

### Summary Matrix (100% Coverage of All 13 Tier-1 Fusions)

| ID | Enum | CN / EN Name | Lineage | All Valid Tier-1 Parents Covered | Total Sun Band | Host `SeedType` | Hero Role |
| :-: | :--- | :--- | :--- | :--- | :-: | :--- | :--- |
| `14` | `UltimateBlueGatling` | **究极蓝火机枪** / Blue-Flame Gatling | I. 极寒蓝焰 | `#4 FrostFlame`, `#5 TwinFrost` | `700` | `SEED_REPEATER` / `SEED_GATLINGPEA` (or `SEED_SNOWPEA` if in-place) | `Attacker` |
| `15` | `UltimateFrostfireTri` | **究极三线冰焰神** / Frostfire Tri-Core | I. 极寒蓝焰 | `#11 BlueTorch`, `#13 FrostThreepeater` | `700–800` | `SEED_THREEPEATER` | `Attacker` |
| `16` | `UltimateFrostfireMelon` | **究极冰焰陨星瓜王** / Frostfire Meteor Melon | II. 炽阳重炮 | `#9 MagmaMelon` (Frostfire Melon) | `850–925` | `SEED_WINTERMELON` | `Attacker` |
| `17` | `UltimateSolarCannon` | **究极炽阳爆裂加农** / Solar Blast Cannon | II. 炽阳重炮 | `#1 SunPea`, `#2 ArmorPea`, `#7 CherryPea` | `550–650` | Preserve host (`Pea`/`Rep`) | `Attacker` |
| `18` | `UltimateSolarMagnetAegis` | **究极圣光磁暴壁垒** / Solar Magnet Aegis | III. 圣盾铁壁 | `#3 SunShield`, `#12 MagnetNut` | `450–575` | `SEED_TALLNUT` / `SEED_WALLNUT` | `Tank` |
| `19` | `UltimateIronDevourer` | **究极铁壁吞噬巨兽** / Iron-Spike Devourer | III. 圣盾铁壁 | `#6 IronChomper` | `550` | `SEED_CHOMPER` | `Tank` |
| `20` | `UltimateBloodGloom` | **究极嗜血暗影魔菇** / Blood-Shadow Gloom | IV. 暗影极寒 | `#10 VampireFume` | `500–550` | `SEED_FUMESHROOM` | `Attacker` |
| `21` | `UltimateGlacialSpike` | **究极极寒冰霜帝王刺** / Glacial Emperor Spike | IV. 暗影极寒 | `#8 FrostSpike` | `600–725` | `SEED_SPIKEWEED` / `SEED_SPIKEROCK` | `Attacker` |

---

### Lineage I — 极寒蓝焰系 (Frostfire DPS Lineage)

#### 3.1 `ID 14` — `UltimateBlueGatling` · **究极蓝火机枪** (*Blue-Flame Gatling*)
- **Recipes (all = Ice + Blue Flame + Multi-Barrel)**:
  1. `FrostFlame` (`4`) + `SEED_GATLINGPEA` (`250`) → Surcharge `+100` (Total `650–700`, **Bonus `+60 XP`**) — *Canonical*
  2. `FrostFlame` (`4`) + `SEED_REPEATER` (`200`) → Surcharge `+150` (Total `650–700`, Bonus `+0 XP`) — *No-shop alt*
  3. `TwinFrost` (`5`) + `SEED_TORCHWOOD` (`175`) → Surcharge `+150` (Total `700`, Bonus `+0 XP`) — *Order-independent exact trio*
- **Canonical Host**: Preserve `SEED_SNOWPEA` / `SEED_REPEATER` (if catalyst is `SEED_GATLINGPEA`, promote to `SEED_GATLINGPEA` for authentic 4-barrel animation cadence!).
- **Base Stats**: HP `600` (double normal shooter) · Base DMG **`55`/bolt** (`DAMAGE_FREEZE`, never thaws; `×4` bolts/volley = **`220` base/volley**, `Lv.3`: `275`/volley every `1.32s` ≈ `208 DPS`, `Lv.5`: `352`/volley every `1.125s` ≈ **`313 DPS`** single-lane!) · Launch Rate `150` cs (`4` staggered shots per volley, `10` cs apart).
- **Signature Passive — 幽蓝碎冰贯通 (Glacial Blue-Flame Barrage)**:
  - Never thaws zombies; refreshes chill (`1000` cs).
  - Deals **`+40%` bonus shatter damage** against chilled/frozen targets (`55 → 77`/bolt before crit/level!).
  - Every `4th` bolt in a volley carries **`mPierceRemaining = 1`** (pierces 2 targets in a lane).
- **Lv.3 & Lv.5 Breakthroughs**:
  - **Lv.3** *(auto-active on evolution!)*: Full 4-barrel volley + **`+40%` shatter vs chilled** + 4th bolt pierces 1.
  - **Lv.5**: **`20%` chance per volley** to trigger a **Cryo-Blue Nova** (`40px` frostfire burst dealing `1.5s` freeze + `60` AoE dmg); 4th bolt pierces **`2`** targets!
- **Signature Lord Hero Ultimate (`12s` CD — 冰焰机枪齐射 / *Glacial Gatling Overdrive*)**: Fires **12 consecutive piercing `2.5×` Blue Frostfire bolts** (`4` per lane across `mRow-1..mRow+1`, guaranteed crit, `mPierceRemaining = 2`), shattering frozen elites.
- **Visual Brief (`sprite_22.png` / `fusion_22.png`)**: Strict 90° right-facing **4-barrel cobalt-steel gatling pea head**; icy crystal helmet rim with glowing cyan vent slits; incandescent **white-cyan-cobalt blue flame** licking from all 4 muzzle rings (NOT orange!). Bold dark-indigo Flash outline, vibrant cyan inner rim light, frosty armored collar leaves.

#### 3.2 `ID 15` — `UltimateFrostfireTri` · **究极三线冰焰神** (*Frostfire Tri-Core*)
- **Recipes (all = Threepeater + Ice + Blue Torch)**:
  1. `FrostThreepeater` (`13`) + `SEED_TORCHWOOD` (`175`) → Surcharge `+125` (Total `800`, Bonus `+0 XP`) — *Canonical*
  2. `BlueTorch` (`11`) + `SEED_THREEPEATER` (`325`) → Surcharge `+125` (Total `700–800`, Bonus `+0 XP`) — *Order-independent exact trio*
- **Canonical Host**: `SEED_THREEPEATER` (`mLaunchRate = 150` cs).
- **Base Stats**: HP **`2200`** (armored living brazier!) · Base DMG **`48`/orb × 3 lanes** (`DAMAGE_FREEZE`, never thaws; fires `mRow-1, mRow, mRow+1`; `Lv.3`: `60`×3 every `1.32s`, `Lv.5`: `77`×3 every `1.125s`).
- **Signature Passive — 冰焰圣炬共鸣 (Living Blue-Torch Conduit)**:
  - **Preserves `BlueTorch` identity 100%!** Any friendly `PROJECTILE_PEA`, `PROJECTILE_SNOWPEA`, or `TwinFrost` pea passing over this tile is **automatically ignited into `2.4×` `BlueFrostfire`** (never thaws!).
  - Every `2nd` volley shoots **twin-layered piercing Glacial Flame Orbs** (`mPierceRemaining = 2`, `35px` side-splash `40%` dmg).
  - Biting zombies suffer **`45/s` blue-frostfire thorns** + continuous chill!
- **Lv.3 & Lv.5 Breakthroughs**:
  - **Lv.3** *(auto-active)*: Living Blue-Torch conversion (`2.4×`), pierce every 2nd volley, `45/s` chill thorns.
  - **Lv.5**: Passing peas convert into **`2.6×` Blue Frostfire** + every `3rd` volley fires a **5-lane wave** (adds `mRow-2` & `mRow+2` when valid!).
- **Signature Lord Hero Ultimate (`12s` CD — 冰焰三界波 / *Tri-Lane Frostfire Wave*)**: Sends a massive **`2.5×` piercing Blue Frostfire Tidal Wave** down `mRow-1, mRow, mRow+1` (`mPierceRemaining = 5`), inflicting **`180` AoE dmg** in a `180px` aura and **`2.0s` freeze** on all hit zombies.
- **Visual Brief (`sprite_23.png` / `fusion_23.png`)**: Strict 90° right-facing **ancient carved frostwood trunk pedestal** topped with **3 hydra-like crystalline ice-dragon pea heads** (stacked cleanly facing right, slight vertical fan), each breathing luminous **sapphire-cyan frostfire** from charred-blue bark necks; glowing floating **blue flame ember ring** around the central torso signifying its live Torchwood pea-conversion aura.

---

### Lineage II — 炽阳重炮系 (Explosive & Heavy Artillery Lineage)

#### 3.3 `ID 16` — `UltimateFrostfireMelon` · **究极冰焰陨星瓜王** (*Frostfire Meteor Melon*)
- **Recipes (all = Winter Melon + Blue Frostfire + Heavy Blast/Winter Core)**:
  1. `MagmaMelon` (`9`, 冰焰西瓜) + `SEED_CHERRYBOMB` (`150`) → Surcharge `+75` (Total `850–900`, Bonus `+0 XP`) — *Canonical*
  2. `MagmaMelon` (`9`) + `SEED_DOOMSHROOM` (`125`) → Surcharge `+100` (Total `850–900`, Bonus `+20 XP`) — *Cataclysm alt*
  3. `MagmaMelon` (`9`) + `SEED_WINTERMELON` (`200`) → Surcharge `+50` (Total `875–925`, Bonus `+40 XP`) — *Twin-Winter Core alt*
- **Canonical Host**: `SEED_WINTERMELON` (`mLaunchRate = 300` cs).
- **Base Stats**: HP `600` · Base Direct DMG **`135`** (splash **`65%` = `88`** across **`125px` radius, `±1` row** — `DAMAGE_FREEZE`, never thaws!). `Lv.3`: `169` direct / `110` splash (`+35%` vs chilled = **`228` direct / `148` splash**!); `Lv.5`: `216` direct / `140` splash (**`302` direct** vs chilled!).
- **Signature Passive — 极寒陨星爆震 (Frostfire Meteor Shatter)**:
  - **Zero anti-synergy**: Every meteor applies chill (`1000` cs) + **`+35%` shatter resonance** vs already chilled/frozen zombies.
  - Every `3rd` lobbed meteor is a **Giant Glacial Meteor**: leaves a `2.5s` **Frostfire Scorch Pool** on impact dealing `35/s` chill damage and slowing zombies inside by extra `-15%` (visualized cleanly with cyan ember circles, max 6 active pools capped for mobile perf!).
- **Lv.3 & Lv.5 Breakthroughs**:
  - **Lv.3** *(auto-active)*: `125px` `65%` blast radius, `+35%` vs chilled, Giant Meteor every 3rd shot.
  - **Lv.5**: Giant Meteor every **`2nd` shot**, impact triggers **`30%` instant `1.5s` Ice-Trap freeze** inside `125px`, and shatter bonus climbs to **`+45%`**!
- **Signature Lord Hero Ultimate (`12s` CD — 冰焰陨星雨 / *Meteor Frostfire Barrage*)**: Drops **3 guaranteed-crit `2.5×` Giant Glacial Meteors** onto the 3 highest-density / highest-HP zombie clusters on the lawn (`DAMAGE_FREEZE`, `140px` AoE, **`2.5s` freeze**, skips empty lanes automatically!).
- **Visual Brief (`sprite_24.png` / `fusion_24.png`)**: Strict 90° right-facing **massive royal blue-crystal watermelon catapult** reinforced with dark obsidian-brass mortar bands; perched in the sling is a **spiked glacial meteor melon** trailing electric cyan-cobalt frostfire sparks and a white star core; frosted crown cap atop the base melon.

#### 3.4 `ID 17` — `UltimateSolarCannon` · **究极炽阳爆裂加农** (*Solar Blast Cannon*)
- **Recipes (Unified Core: Pea/Repeater + Cherry Bomb + Solar/Armor Catalyst)**:
  1. `SunPea` (`1`) + `SEED_CHERRYBOMB` (`150`) → Surcharge `+250` (Total `550–650`, Bonus `+0 XP`) — *Canonical Solar Path*
  2. `CherryPea` (`7`) + `SEED_SUNFLOWER` (`50`) → Surcharge `+250` (Total `550–650`, Bonus `+0 XP`) — *Order-flipped Solar Path*
  3. `CherryPea` (`7`) + `SEED_TWINSUNFLOWER` (`150`) → Surcharge `+150` (Total `550–650`, Bonus `+50 XP`) — *Upgraded Solar Path*
  4. `ArmorPea` (`2`) + `SEED_CHERRYBOMB` (`150`) → Surcharge `+250` (Total `550–650`, Bonus `+0 XP`) — *Heavy Siege Path (retains `3200+` HP & `22px` knockback!)*
  5. `CherryPea` (`7`) + `SEED_WALLNUT` (`50`) / `SEED_TALLNUT` (`125`) → Surcharge `+250` / `+175` (Total `550–650`) — *Order-flipped Heavy Siege Path*
- **Canonical Host**: Preserve existing `SEED_PEASHOOTER` or `SEED_REPEATER` (note: if evolved from `SunPea`/`CherryPea`/`ArmorPea` with `Repeater`, keeps twin-shot cadence at slight per-shell adjustment: **Single `Peashooter` host = `95` base shell / `Repeater` host = `2 × 58` base shells = `116`/volley** to reward the extra `100` sun!).
- **Base Stats**:
  - **Solar Path** (`mBaseMaxHealth` `1600`): Generates **`COIN_SMALLSUN` (+15)** every `12s` + **`35%` chance on kill** to drop `COIN_SMALLSUN` (+15).
  - **Heavy Siege Path** (`mBaseMaxHealth` **`3600`**, differentiated purely by persisted `mBaseMaxHealth >= 3200` — zero extra `.v4` bytes!): Gains `22px` knockback on direct hit + `30/s` thorns + drops **`+1` Tactical Energy** per kill!
  - **Both Paths**: Base Explosive Splash **`60%` DMG in `95px` (`±1` row)**, fiery **warm golden-red** shockwave (Note: **does NOT apply chill and does NOT override/thaw existing chill if no `FIREBALL` flag is set!** Keep `DAMAGE_HITS_SHIELD_AND_BODY`, **do NOT** set `PROJECTILE_FIREBALL` so it coexists harmoniously alongside Frostfire Ultimates with **zero thawing anti-synergy**!).
- **Lv.3 & Lv.5 Breakthroughs**:
  - **Lv.3** *(auto-active)*: `95px` `60%` explosive blast + Solar/Siege path passive + zero-thaw golden plasma shells.
  - **Lv.5**: Every `3rd` volley launches a **Supernova Solar-Cherry Shell** (`130px` `90%` AoE, **`100%` crit**, **guaranteed `COIN_SUN` (+25)** on Solar path or **`+3` Tactical EN + `40px` stun-knockback** on Siege path!).
- **Signature Lord Hero Ultimate (`12s` CD — 炽阳核爆齐射 / *Solar Cherry Barrage*)**: Fires a **giant `2.5×` Solar-Cherry Siege Cannonball** down `mRow` that detonates on the first zombie (or mid-lane cluster) for **`450` AoE dmg (`165px`, `±1` row)**, knocks enemies back **`48px`**, and drops **2 `COIN_SUN` (+50)**!
- **Visual Brief (`sprite_25.png` / `fusion_25.png`)**: Strict 90° right-facing **gilded brass-armored siege pea cannon** with curved bronze-walnut cheek shields, a radiant **golden sunflower petal halo** flaring around the barrel collar, and a pressurized **crimson-gold cherry-core mortar muzzle** glowing with amber plasma (distinct warm gold/red silhouette vs Lineage I's cold cyan-blue!).

---

### Lineage III — 圣盾铁壁系 (Fortress, Economy & Frontline Juggernaut Lineage)

#### 3.5 `ID 18` — `UltimateSolarMagnetAegis` · **究极圣光磁暴壁垒** (*Solar Magnet Aegis*)
- **Recipes (all = Nut/Tall-nut + Sun/Gold + Magnet)**:
  1. `MagnetNut` (`12`) + `SEED_SUNFLOWER` (`50`) → Surcharge `+300` (Total `500–575`, Bonus `+0 XP`) — *Canonical*
  2. `MagnetNut` (`12`) + `SEED_TWINSUNFLOWER` (`150`) → Surcharge `+200` (Total `500–575`, Bonus `+50 XP`) — *Fast-Sun alt*
  3. `SunShield` (`3`) + `SEED_MAGNETSHROOM` (`100`) → Surcharge `+300` (Total `500–575`, Bonus `+0 XP`) — *Order-flipped*
  4. `SunShield` (`3`) + `SEED_GOLD_MAGNET` (`50`) → Surcharge `+300` (Total `450–525`, Bonus `+60 XP`) — *Shop auto-coin-collect bonus!*
- **Canonical Host**: `SEED_TALLNUT` if either parent/host was `Tall-nut`, otherwise `SEED_WALLNUT`. (Blocks Pole-Vaulter / Dolphin / Pogo if `Tall-nut` host!).
- **Base Stats**: Base HP **`6400`** (`Wall-nut` host) / **`10500`** (`Tall-nut` host!) · Passive Regen **`+45/s`** (`+70/s` if Tall-nut) · Solar Timer **`mLaunchRate = 1800` cs (`18s`)** producing **`1× COIN_SUN` (+25)** (must run inside `Plant::Update` even on `WALLNUT`/`TALLNUT` host!).
- **Signature Passive — 圣光磁暴护盾 (Aegis Pulse & Metal Leech)**:
  - Every **`5.0s`**, rips metal equipment (Bucket, Screen Door, Football Helmet, Pogo, Ladder, Digger Pickaxe, Jack-in-the-Box!) from up to **`2` zombies** inside `3.5` tiles (`~280px`, `±1` row); each stolen item heals **`+600 HP`**, spawns **`COIN_SMALLSUN` (+15)** (or **`COIN_SUN` + `COIN_GOLD`** if `mBaseMaxHealth >= 10000` / shop synergy), and unleashes a **`110` DMG electromagnetic shockwave** (`160px`, knocks back `30px`!).
  - **Damage-Taken Sun**: Every `300` HP absorbed drops `COIN_SMALLSUN` (+15)!
  - **3×3 Guardian Aura**: Adjacent allied plants take **`-25%` damage** (stacks multiplicatively with Pumpkin!).
  - **Anti-Crush**: Gargantuar slam deals capped **`1200` DMG** (survives 5–9 unhealed slams instead of 1-shot insta-death!).
- **Lv.3 & Lv.5 Breakthroughs**:
  - **Lv.3** *(auto-active)*: `5.0s` dual metal pull, `+600` heal + shockwave, `3×3` **`-25%` DR**, `18s` sun pulse.
  - **Lv.5**: Magnet CD drops to **`3.5s`**, shockwave inflicts **`2.0s` EMP Stun** (halts movement & eating!), **`3×3` DR climbs to `-35%`**, and auto-collects loose coins in `3×3`!
- **Signature Lord Hero Ultimate (`12s` CD — 圣光磁暴天穹 / *Solar Magnet Sanctuary*)**: Restores **`+40%` Max HP** to all allied plants in `3×3`, rips ALL metallic gear within `4` tiles, unleashes a **`280` DMG Golden-Cyan EMP Dome** (`220px`, `65px` knockback, `2.5s` stun), and drops **`3 × COIN_SUN` (+75)**!
- **Visual Brief (`sprite_26.png` / `fusion_26.png`)**: Strict 90° right-facing **monumental alabaster-gold reinforced tall bastion shield** framed by a **radiant sunflower petal crest** and dual **brushed-steel horseshoe magnet pylons** arching above its crown; glowing **cyan-gold energy arcs** crackle around its face plate with serene determined eyes behind a slit visor.

#### 3.6 `ID 19` — `UltimateIronDevourer` · **究极铁壁吞噬巨兽** (*Iron-Spike Devourer*)
- **Recipes (all = Chomper + Wall-nut + Spikerock/Spikeweed)**:
  1. `IronChomper` (`6`) + `SEED_SPIKEROCK` (`125`) → Surcharge `+225` (Total `550`, Bonus `+50 XP`) — *Canonical*
  2. `IronChomper` (`6`) + `SEED_SPIKEWEED` (`100`) → Surcharge `+250` (Total `550`, Bonus `+0 XP`) — *No-shop alt*
- **Canonical Host**: `SEED_CHOMPER` (retains full Pool Lily Pad & Roof Flower Pot compatibility!).
- **Base Stats**: Base HP **`5200`** · Digest/Chew Time **`-60%`** (vanilla `42s` → **`16.8s`**, and **even faster `12.6s` at Lv.5**!) · Heavy Bite (vs Gargantuar/Boss/Vehicles): **`380` DMG per snap**!
- **Signature Passive — 钢棘粉碎钳 (Spikerock Saw-Jaws & Tire-Breaker)**:
  - **Devour Heal**: Finishing a swallow restores **`+45%` Max HP** and slams a **`150px` seismic quake** (`120` DMG + `32px` knockback + **`1.0s` stagger**).
  - **Steel-Spike Aura**: While chewing OR idle, its thorny steel collar shreds every zombie stepping onto or biting its tile (**`80/s` `DAMAGE_SPIKE`** — `+50%` vs armor/shields!).
  - **Vehicle Executioner**: Instantly **pops Zomboni & Catapult tires** on contact (consumes **0** plant death — takes only `600` recoil DMG instead of getting flattened!).
  - **Anti-Crush**: Gargantuar slam deals capped **`1200` DMG** (trades blows with a Gargantuar like a true bruiser!).
- **Lv.3 & Lv.5 Breakthroughs**:
  - **Lv.3** *(auto-active)*: `-60%` chew, `380` heavy bite, `80/s` steel thorns, `+45%` swallow heal, tire-popping immunity!
  - **Lv.5**: **Double-Gulp!** Can devour **`2` normal/armored zombies simultaneously** before entering chew cooldown (`12.6s`), and seismic quake jumps to **`200` DMG + `2.0s` chill-shatter stun**!
- **Signature Lord Hero Ultimate (`12s` CD — 巨兽铁颌吞天 / *Leviathan Crush*)**: Instantly cancels current chew cooldown, snaps forward **`1.5` tiles** executing up to **`2` non-Boss zombies** (or deals **`900` armor-shredding bite** to Overlords/Gargantuars!), heals **`+50%` HP**, and slams an **`200px` iron shockwave (`60px` knockback)**.
- **Visual Brief (`sprite_27.png` / `fusion_27.png`)**: Strict 90° right-facing **colossal gunmetal-violet dragon-jawed chomper** plated in **riveted dark-bronze wall-nut armor**; **gleaming obsidian Spikerock shark-teeth & jagged dorsal steel spikes** bristle along its jaw hinge and ground roots; fierce glowing amber eye slit gleaming under its heavy brow plate.

---

### Lineage IV — 暗影极寒控制系 (Shadow Control & Ground Execution Lineage)

#### 3.7 `ID 20` — `UltimateBloodGloom` · **究极嗜血暗影魔菇** (*Blood-Shadow Gloom*)
- **Recipes (all = Fume-shroom + Hypno/Sun-shroom + Gloom/Hypno)**:
  1. `VampireFume` (`10`) + `SEED_GLOOMSHROOM` (`150`) → Surcharge `+250` (Total `500–550`, Bonus `+60 XP`) — *Canonical*
  2. `VampireFume` (`10`) + `SEED_HYPNOSHROOM` (`75`) → Surcharge `+325` (Total `500–550`, Bonus `+0 XP`) — *No-shop alt*
- **Canonical Host**: `SEED_FUMESHROOM` (**remains Nocturnal** — sleeps during Day unless awakened by **Coffee Bean** `SEED_INSTANT_COFFEE`, preserving authentic PvZ rules and `mIsAsleep`!).
- **Base Stats**: Base HP **`1400`** · Attack Pattern: **Omnidirectional `3×3` Gloom-Ring** (`130px` radius, `±1` row, **4 rapid blood-fume pulses per volley**, `mLaunchRate = 180` cs, **bypasses Screen Door / Ladder / Newspaper shields!**) · Base DMG **`40`/pulse × 4** = **`160` base/volley** (`Lv.3`: `200`/volley every `1.58s` ≈ `127 DPS` **to EVERY zombie in `3×3` simultaneously**; `Lv.5`: `256`/volley every `1.35s` ≈ **`190 DPS` AoE**!).
- **Signature Passive — 暗影血宴魅惑 (Blood-Feast Siphon)**:
  - Each volley hitting zombies **heals self `+24 HP`** and **all `3×3` allied plants `+16 HP`** (caps nicely at `3×/volley` so mobile particle counts stay tiny!).
  - Zombies below **`35%` HP** struck by blood fumes have a **`22%` chance per volley** to be **Mind-Controlled (Hypnotized!)** — turning enemy buckets/footballs into permanent frontline allies! *(Overlord Bosses & Gargantuars immune to instant hypno; take `+25%` shadow execute damage instead!)*
  - **Energy Siphon**: Every `3` volleys hitting an enemy grants **`+2` Tactical Energy**!
- **Lv.3 & Lv.5 Breakthroughs**:
  - **Lv.3** *(auto-active)*: `3×3` 4-pulse shield-piercing ring, `+24/+16` vamp heal, `22%` execute hypno (`<35%` HP), `+2` EN/3 volleys.
  - **Lv.5**: Hypno threshold rises to **`45%` HP (`28%` chance)**, radius widens to **`150px`**, and **hypnotized zombies spawn empowered (`+1` Level & glowing violet blood-aura)**.
- **Signature Lord Hero Ultimate (`12s` CD — 暗影血月漩涡 / *Blood-Moon Dominion*)**: Unleashes a massive **`220px` Crimson-Violet Vortex** dealing **`260` shield-bypassing dmg**, **restoring `+25%` Max HP to all `3×3` allies**, granting **`+8` Tactical Energy**, and **guaranteeing Hypnosis** on the highest-HP non-Boss/non-Gargantuar zombie in range (if none, deals `500` execute dmg to nearest Boss/Gargantuar!).
- **Visual Brief (`sprite_28.png` / `fusion_28.png`)**: Strict 90° right-facing (with concentric multi-nozzle silhouette) **regal obsidian-violet gloom-shroom cap** lined with **4 glowing magenta-crimson bat-wing vent nozzles**; swirling **hypnotic spiral eyes** pulsing pink-violet; floating translucent **ruby blood-mist halo** around its gills.

#### 3.8 `ID 21` — `UltimateGlacialSpike` · **究极极寒冰霜帝王刺** (*Glacial Emperor Spike*)
- **Recipes (all = Spikeweed/Spikerock + Snow Pea + Magnet/Winter/Rock)**:
  1. `FrostSpike` (`8`) + `SEED_MAGNETSHROOM` (`100`) → Surcharge `+225` (Total `600–725`, Bonus `+0 XP`) — *Canonical*
  2. `FrostSpike` (`8`) + `SEED_WINTERMELON` (`200`) → Surcharge `+125` (Total `600–725`, Bonus `+50 XP`) — *Hyper-frost alt*
  3. `FrostSpike` (`8`, host=`SEED_SPIKEWEED`) + `SEED_SPIKEROCK` (`125`) → Surcharge `+200` (Total `600`, Bonus `+40 XP`, **promotes host to `SEED_SPIKEROCK`!**) — *Spike-upgrade alt*
- **Canonical Host**: `SEED_SPIKEROCK` (if upgraded/already Spikerock) or `SEED_SPIKEWEED`. **STRICTLY GROUND-ONLY** (`GRIDSQUARE_GRASS` / `DIRT` — cannot be placed on Pool water, Lily Pad, or Roof Flower Pot!).
- **Base Stats**: Base HP **`1200`** (with **`9` vehicle/Gargantuar strike charges** instead of vanilla Spikerock's `9` fragile spikes — **plus self-regenerates `1` charge every `15s` if below max!**) · Base Tick DMG **`65` `DAMAGE_SPIKE`** (`+55%` vs armored/shielded zombies = **`101` base/tick**!) · Hit Interval: vanilla spike rate (`100` cs per damage pulse).
- **Signature Passive — 极寒帝王领域 (Permafrost Armor-Shred & Ground-Lock)**:
  - Every zombie touching the tile suffers **`8.0s` Chill** (`800` cs) + **`20%` chance per tick** to flash-freeze (`1.2s` Ice-Trap) — halving move & eat speed permanently while crossing!
  - **Magnetic Ice Pull (micro-CC)**: Every `4.0s`, emits a low ground **cryo-magnetic pulse** pulling metallic helmets off zombies directly on/adjacent (`1.2` tiles) and dealing **`90` AoE shatter damage**!
  - **Zomboni Counter**: Instantly destroys **Zomboni** & **Catapult** tires, **flash-freezes** the wrecked vehicle (`2.0s`), and drops **`+2` Tactical Energy**!
  - **Digger Ambush**: Instantly hits & chills **Digger Zombies** tunneling directly underneath (`DAMAGES_UNDERGROUND` flag enabled!).
- **Lv.3 & Lv.5 Breakthroughs**:
  - **Lv.3** *(auto-active)*: `+55%` armor shred, `8s` chill, `9` self-healing charges, Digger underground hit, `4.0s` cryo-magnet strip.
  - **Lv.5**: Flash-freeze chance rises to **`35%`**, **Shatter Execution** deals **`+60%` bonus dmg** to frozen/chilled enemies below `30%` HP, and Zomboni kill freezes nearby row (`±1`, `120px`)!
- **Signature Lord Hero Ultimate (`12s` CD — 冰河世纪穿刺 / *Glacial Rift Impale*)**: Erupts giant **crystal ice-spikes along `3` tiles forward (`mPlantCol..mPlantCol+3`)** in its lane, dealing **`340` `DAMAGE_SPIKE`** (shield-bypass + `+55%` armor shred!), **freezing all hit zombies for `2.5s`**, hitting underground Diggers, and **restoring `2` strike charges**!
- **Visual Brief (`sprite_29.png` / `fusion_29.png`)**: Low-profile ground-hugging **crown of jagged sapphire-ice & tempered-steel diamond spikes** radiating outward from a frosty hexagonal rune base; central **floating cryo-magnet crystal shard** crackling with pale-blue arcs; frost crystals creeping along the tile border so it reads unmistakably as a **Tier-2 ground trap** without cluttering taller plants behind it.

---

## 4. Interaction, Terrain, Synergy & Touchscreen Matrix

| Ultimate (ID) | Grass | Pool (Lily Pad) | Roof (Pot) | Pumpkin Wrap | Coffee Bean | Imitater Catalyst | Bungee (w/o Umbrella) | Gargantuar / Zomboni | Digger / Balloon |
| :--- | :-: | :-: | :-: | :-: | :-: | :-: | :--- | :--- | :--- |
| `UltimateBlueGatling` (14) | Yes | Yes | Yes (straight!) | Yes | N/A | Yes (50/50 ★) | Vulnerable | Normal crush (protect!) | Hits Digger if turned; no Balloon |
| `UltimateFrostfireTri` (15) | Yes | Yes | Yes (straight!) | Yes | N/A | Yes (50/50 ★) | Vulnerable | `45/s` chill thorns; `2200` HP survives 1+ hit | 3-lane suppresses; Lv.5 hits 5-lane |
| `UltimateFrostfireMelon` (16) | Yes | Yes | Yes (**lobbed!**) | Yes | N/A | Yes (50/50 ★) | Vulnerable | Normal crush (backline!) | Hits **submerged Snorkel** & roof slope! |
| `UltimateSolarCannon` (17) | Yes | Yes | Yes (straight!) | Yes | N/A | Yes (50/50 ★) | Vulnerable | Siege path `3600` HP survives smash; knockback | Splash damages Digger behind nut |
| `UltimateSolarMagnetAegis` (18) | Yes | Yes | Yes | Yes | N/A | Yes (50/50 ★) | Vulnerable | **Capped `1200` smash**, steals metal, `-25/-35%` aura | **Strips Digger pickaxe** & Pogo! |
| `UltimateIronDevourer` (19) | Yes | Yes | Yes | Yes | N/A | Yes (50/50 ★) | Vulnerable | **Pops Zomboni/Catapult** (`600` recoil); `1200` smash cap | **Snaps Digger** on rise! |
| `UltimateBloodGloom` (20) | Yes | Yes | Yes | Yes | **Needed (Day)** | Yes (50/50 ★) | Vulnerable | Shield-pierce + high sustain; Boss immune to hypno | **`3×3` shreds Digger** from behind! |
| `UltimateGlacialSpike` (21) | Yes | **NO** | **NO** | **NO** | N/A | Yes (50/50 ★) | **Immune** (ground!) | **`9` regen charges**, pops tires, flash-freezes! | **Hits tunneling Diggers** (`DAMAGES_UNDERGROUND`)! |

> **Critical Roof / Terrain Note**: `UltimateGlacialSpike` stays strictly ground-only (matches vanilla `Spikeweed`/`Spikerock`/`FrostSpike`). All other 7 Ultimates work cleanly on **Grass, Lily Pad, and Flower Pot** — and `UltimateFrostfireMelon` uses `MOTION_LOBBED` so it dominates Roof slopes natively!
> **Critical Vanilla Non-Regression**: **Almanac**, **Zen Garden**, and **Crazy Dave's Store** remain untouched (zero risk to vanilla progression or `.dmo` v8 replays); the **F1 Quick Codex** is the dedicated bilingual evolution tree reference.

### Touchscreen Ergonomics (iOS & Android — Zero Hover-Only UI!)
- **Active Seed Highlighting**: Selecting/dragging **any** seed packet that participates in a Tier-1 Fusion OR Tier-2 Evolution immediately illuminates matching board targets:
  - Tier-1 Match → pulsing **Cyan-Gold Ring** (`"可融合"` / `"Fuse"`)
  - Tier-2 Ready (`Lv.3+` & enough sun) → **Double Spinning Gold-Violet Crown Ring** (`"究极进化!"` / `"EVOLVE!"`)
  - Tier-2 Locked (`< Lv.3` or short on sun) → **Static Dashed Amber-Violet Ring** (`"需3级"` / `"缺阳XXX"`)
- **Preview Pill Placement**: Offset **`-68px` vertically** above pointer/finger touch point (clamped within `[8..BOARD_WIDTH-8, 8..BOARD_HEIGHT-60]`) so thumbs NEVER cover the preview text, surcharge breakdown, or sprite thumbnail.
- **Forgiving Locked Release**: Dropping a seed onto a locked Tier-2 target plays a soft muted tap (`SOUND_BUZZER` low-vol or `SOUND_TAP`), pops a brief toast (`"需3级才可究极进化!"` / `"Need Lv.3 to Evolve!"` or `"进化阳光不足 (缺XXX)!"`), and **safely cancels without spending sun or triggering recharge**.
- **Codex Touch Targets**: All 3 top tabs are `32px` tall (`±4px` hit expansion = `40px` min touch height) and Close button is `44×44px` effective tap zone (`±6px` padding around `32×32` graphic, matching existing `Board.cpp:5779`).

---

## 5. Anti-Steamroll Balance Plan & M7 / M8 Forward Hooks

### 5.1 Why Tier-2 Ultimates Won't Ruin Adventure or Endless
1. **Natural Campaign Pacing (`Lv.3` Gate + `500–900` Sun)**:
   - *World 1 (`1-1`..`1-10`)*: First realistic Ultimate is **`UltimateSolarCannon`** (`~1-8`, `550` sun + `Lv.3`), rewarding eco investment right at the end of Day!
   - *World 2 (`2-1`..`2-10`)*: **`UltimateBloodGloom`** (`500` sun + `Lv.3`, nocturnal) shines on Grave/Screen-Door rushes.
   - *World 3–5 & Endless*: Full 4-lineage sandbox opens up (`BlueGatling` `700`, `FrostfireTri` `800`, `FrostfireMelon` `850+`, `SolarMagnetAegis` `500+`, `IronDevourer` `550`, `GlacialSpike` `600+`), matching or exceeding vanilla **Cob Cannon (`700` sun)** in total cost while demanding active leveling + skill synergy!
2. **Wave-Level Combat Math Check (vs Vanilla & Leveled Threats)**:
   - Vanilla `Gargantuar` (`3000` HP), `Lv.5 Endless Gargantuar` (`6000` HP), `Overlord Lv.5 Red-Eye Gargantuar` (`6000 × 2.0 × 2.4 = 28,800` HP!).
   - A `Lv.5` **`UltimateBlueGatling`** (`~313` DPS base, `~440` DPS vs chilled) takes **`~65s` solo** to kill an Endless Overlord Red-Eye — **thrilling, punchy, NOT instant-delete!** Players combine **`[E] Overdrive`**, **`[R] Crown Hero`**, **`BlueTorch` synergy**, and **2–3 Ultimates** to melt Overlords right before they smash the frontline!
3. **Zero Uncounterable Mono-Build**: Every Ultimate has an intended weakness that M8 mutant zombies directly exploit (e.g., high-speed/armor-pierce vs `BlueGatling`, Cryo-Proof vs `GlacialSpike`/`Frostfire`, Mind-Shielded vs `BloodGloom`, Flying Balloons vs ground lines).

### 5.2 Clean Extension Hooks for M7 & M8 (Expose NOW in M6 Code!)

Do **NOT** implement M7/M8 gameplay in M6 — simply keep these tiny pure-function seams clean in `LevelingSystem.h`:

| Future Milestone | Hook Seam to Keep Clean in M6 | How M7 / M8 Plugs In Without Rewriting M6 |
| :--- | :--- | :--- |
| **M7: Wave Roguelike Modifier Cards & Difficulty Tiers** | • `GetEvolutionSunSurcharge(...)` reads a single `float theSunCostMult = 1.0f` parameter (default `1.0f`)<br>• `GetFusionDamageMult(...)` stays centralized (never hardcode mults in 6 files)<br>• Reserve `.v4` **Tag `13`** (`LEVELING_FIELD_RUN_MODIFIERS`) | M7 picks cards like *「进化减费 -20%」*, *「蓝焰超载 +25%」*, *「尸潮加速 +15%」* and scales `DifficultyTier` (`Normal 1.0×` / `Hard 1.25×` / `Nightmare 1.55×` / `Abyss 1.90×`) from one central state struct! |
| **M8: Mutant / Fusion Elite Zombies** | • Route ALL chill/freeze checks through `Zombie::CanBeChilled()` / `CanBeFrozen()`<br>• Route ALL metal pulls through a single `Zombie::HasStealableMetal()` helper<br>• Route ALL hypno effects through `Zombie::CanBeHypnotized()`<br>• Reserve `.v4` **Tag `14`** (`LEVELING_FIELD_MUTANT_ZOMBIES`) | M8 adds **Cryo-Proof Ice-Gargantuar**, **Insulated-Helmet Mecha-Football**, **Mind-Shielded Overlord**, and **Aegis-Door** cleanly in 1 line each — instantly giving players real tactical reasons to mix all 4 Ultimate lineages! |

---

## 6. UI / UX, Codex Layout & `.v4` Persistence Contract

### 6.1 3-Tab F1 Quick Codex (`800×600` Logical Canvas)

Update `src/Lawn/Board.cpp` constants (preserving outer modal frame `kCodexX=36, kCodexY=44, kCodexW=728, kCodexH=512`, Close button `x=716, y=54, 32×32`):

| Tab Index | Rect (`x, y, w, h`) | Label (CN / EN) | Layout & Contents |
| :-: | :--- | :--- | :--- |
| **`0`** | `(52, 54, 212, 32)` | `一阶融合 (13)` / `Tier-1 (13)` | Existing 2×7 compact card grid (`13` Tier-1 recipes + synergy card) |
| **`1`** | `(274, 54, 212, 32)` | `究极进化 (8)` / `Ultimates (8)` | **2 cols × 4 rows** spacious chain cards (`kColW = 344`, `kColGap = 12`, `kRowH = 94`, `kRowGap = 8`, `y0 = 96..496`). Each card displays:<br>• **Top row**: Lineage color pill + **Ultimate Name** + `Lv.3` badge + **Total Sun** (`550–900`)<br>• **Middle flow**: `[Tier-1 mini icon]` **`+`** `[Catalyst icon (+fee)]` **`→`** `[Ultimate sprite_22..29]`<br>• **Bottom 2 lines**: Signature passive + `Lv.5` / Lord Ultimate concise blurb |
| **`2`** | `(496, 54, 212, 32)` | `技能·英雄` / `Skills·Hero` | Existing Tab 1 guide (Leveling, 4 Skills, Heroes, Overlords) + **new line `#10`**: *"Tier-1 reaches Lv.3 to unlock Tier-2 Ultimate Evolution (gold-violet ring); Hero status & XP carry over!"* |

- Keyboard: `[Tab]` / `[Right]` cycles `(mCodexTab + 1) % 3`, `[Left]` cycles `(mCodexTab + 2) % 3`, `[F1]` / `[Esc]` closes.

### 6.2 `.v4` Save Schema & Converter Compatibility

- **`SAVE4_CHUNK_LEVELING = 21`**:
  - **Tag `7` (`LEVELING_FIELD_FUSIONS`, `16B/rec`)**: **Unchanged wire format!** Only valid range expands from `1..13` to `1..21` (`PlantFusionType::Count = 22`).
  - **Tag `8` (`LEVELING_FIELD_FUSION_PROJECTILES`, `5B/rec`)**: **Unchanged wire format!** Update `LEVELING_MAX_PROJECTILE_FUSION_EFFECT` in `SaveGame.cpp:1986` from `BlueFrostfire (8)` → **`UltimateSolarCannon (12)`**.
  - **Tag `4` (`PLANTS`, `28B/rec`)**: **Unchanged!** `mBaseMaxHealth` already persists `UltimateSolarCannon`'s Solar (`1600`) vs Heavy Siege (`3600`) distinction AND `UltimateSolarMagnetAegis`'s Wall-nut (`6400`) vs Tall-nut (`10500`) distinction with **ZERO** new fields needed!
  - **Backward Compatibility**: Older `.v4` saves with only `0..13` / `0..8` load **bit-for-bit identically**.
  - **Converter Sync**: Update `scripts/pvzp-v4-converter.py` validation constants/comments (`fusion_type` max `21`, `fusion_effect` max `12`).
  - **Reserved (future)**: Tag `12` (optional exact `mFusionPartnerSeed` visual sub-variants if ever added), Tag `13` (M7 Run Modifiers), Tag `14` (M8 Mutant Zombies).

---

## 7. Downstream Engineering Impact Table

| Domain / Agent | Owned Files Touched | Exact Required Changes |
| :--- | :--- | :--- |
| **`pvz-engine-core`** | `src/Lawn/System/LevelingSystem.h/.cpp` *(no `ConstEnums.h` edits!)* | Add `PlantFusionType` `14..21` (`Count = 22`), `ProjectileFusionEffect` `9..12`, `FusionTier`, `EvolutionRecipe` table covering **all 13 Tier-1 Fusions**, `FindPlantEvolution`, `EvaluateEvolutionEligibility`, `GetEvolutionCodexInfo`, CN/EN labels/tooltips/badges/breakthroughs/colors, `GetFusionBaseMaxHealthOverride`, `GetFusionDamageMult`, `GetHeroPlantRole`, `TACTICAL_ENERGY_EVOLUTION = 25`, `kCodexGuideLineCount = 11`, M7/M8 clean seam params |
| **`pvz-asset-pipeline`** | `assets/fusions/{sprite,fusion}_{22..29}.png`, 3-platform asset copy rules | Produce **8 Clean-Room RGBA Flash-vector pairs** (`sprite_22..29.png` right-facing 90° matching ground contact baseline + `fusion_22..29.png` Codex portraits) following Section 3 visual briefs; verify Windows/Android/iOS bundle inclusion |
| **`pvz-board-core`** | `src/Lawn/Board.cpp`, `src/Lawn/Board.h` | Split `IsPlantEligibleForTier1Fusion` / `IsPlantEligibleForTier2Evolution`; update `CanPlantAt` precedence (Evolution BEFORE `Plant::IsUpgrade`!); add `ExecutePlantEvolutionAt` (surcharge deduction, usable-coin waiver, `+80+bonus` XP, `+50` Mastery ×2, `+25` EN, Hero inheritance); update `DrawGroundTargetingOverlays` & preview pill (cyan vs gold-violet vs locked amber-violet, touch `-68px` offset); expand `mCodexTab` to **3 tabs** (`0/1/2`) |
| **`pvz-combat-plants`** | `src/Lawn/Plant.cpp`, `src/Lawn/Projectile.cpp` | Implement 8 Ultimate combat loops & Lv.3/Lv.5 breakthroughs: `BlueGatling` 4-barrel pierce/cryo-nova; `FrostfireTri` living Blue-Torch pea conversion + 2nd-volley pierce + 5-lane Lv.5 + chill thorns; `FrostfireMelon` `125px` meteor + scorch pools (capped 6); `SolarCannon` Solar vs Siege path (`mBaseMaxHealth >= 3200`) zero-thaw shells; `SolarMagnetAegis` `18s` sun pulse on nut host + `5s/3.5s` dual metal pull + `3×3` DR + `1200` smash cap; `IronDevourer` `-60%` chew + `2`-gulp Lv.5 + steel thorns + tire-pop + `1200` smash cap; `BloodGloom` `3×3` 4-pulse vamp/hypno ring + EN siphon (day-sleep safe!); `GlacialSpike` `9` regen charges + underground Digger hit + `4s` cryo-magnet; implement **8 Signature Lord Hero Ultimates** in `TriggerHeroUltimate()`; extend `Projectile.cpp` for `ProjectileFusionEffect` `9..12` |
| **`pvz-combat-zombies`** | `src/Lawn/Zombie.cpp` | Ensure `CanBeChilled`/`CanBeFrozen`/`HasStealableMetal`/`CanBeHypnotized` clean seams; handle **EMP Stun** (`mButterCounter` or existing stun timer cleanly reused — zero new struct bloat!) and `DAMAGES_UNDERGROUND` spike hits on tunneling Diggers; capped `1200` Gargantuar smash against `SolarMagnetAegis` & `IronDevourer` |
| **`pvz-animation-effects`** | `src/Lawn/System/LevelingVfx.h/.cpp` | Bump `FUSION_PORTRAIT_COUNT` from `21` → **`29`**; add `SpawnEvolutionBurst` (gold-violet dual pillar + ring); add cyan-gold scorch pool primitive (`DrawGroundLayer`, capped 6 active); draw subtle gold-violet aura shimmer beneath Tier-2 Ultimates |
| **`pvz-save-demo`** | `src/Lawn/System/SaveGame.cpp`, `scripts/pvzp-v4-converter.py` | Bump `LEVELING_MAX_PROJECTILE_FUSION_EFFECT` from `8` → **`12`**; verify Tag `7` accepts `1..21` (`Count = 22`) cleanly; confirm **zero wire layout change** to Tags `4/7/8`; sync `pvzp-v4-converter.py` enum docs/bounds |
| **`pvz-ui-widgets`** | *(Optional touch polish only; Codex lives in `Board.cpp`)* | Verify `mCodexTab` 3-tab Chinese/English label widths fit cleanly in `212px` at `FONT_BRIANNETOD12` / fallback CJK font without clipping |
| **`pvz-audio-music`** | *(Zero new audio assets required)* | Reuse `FOLEY_PRIZE` + `FOLEY_CHIME` + `FOLEY_FIREPEA` / `FOLEY_MAGNETSHROOM` / `FOLEY_THUMP` / `FOLEY_BIGCHOMP` cues |
| **`pvz-graphics-renderer`** | *(Zero shader changes)* | Dual GLSL ES 1.00 / 1.20 safe; strictly uses existing `Graphics` primitives & `MemoryImage` textures |
| **`pvz-mobile-ios-android`** | *(Phase 2 — on-demand after PC sign-off)* | Verify `sprite_22..29.png` / `fusion_22..29.png` bundled in APK/IPA, touch `-68px` preview pill clearance & 3-tab Codex tap targets on notched iOS/Android |
| **`pvz-test-engineer`** | `tests/*` | Add unit + integration tests covering all 14+ scenarios in Section 8 below |
| **`pvz-qa-verifier`** | Read-only audit | Audit diff, `PVZP_LOW_MEMORY`, `.v4` roundtrip, MSVC build, CTest pass, **logical consistency + zero-thaw check**, and Codex visual check |

---

## 8. Concrete Acceptance & Automated Test Scenarios

1. **Enum & Save `.v4` Compatibility**:
   - Assert `PlantFusionType::SunPea == 1 .. FrostThreepeater == 13` unchanged and `UltimateBlueGatling == 14 .. UltimateGlacialSpike == 21`, `Count == 22`.
   - Load legacy `.v4` save (Tier-1 IDs `1..13` only) → bit-exact reload.
   - Save & reload board containing all 8 Tier-2 Ultimates (`14..21`), `UltimateSolarCannon` Siege (`3600` HP) vs Solar (`1600` HP), `UltimateSolarMagnetAegis` Tall-nut (`10500` HP), and in-flight `ProjectileFusionEffect` `9..12` → 100% preserved + `pvzp-v4-converter.py` roundtrip passes!
2. **100% Tier-1 Coverage Audit**:
   - Unit test iterating every `PlantFusionType` `1..13` and asserting each participates in at least one `EvolutionRecipe` leading to `14..21`.
3. **Order-Independent & Shop-Upgrade Catalyst Precedence**:
   - `FrostFlame + GatlingPea`, `FrostFlame + Repeater`, and `TwinFrost + Torchwood` ALL evolve to `UltimateBlueGatling` when `Lv.3+` & sun available (even though `GatlingPea` is `Plant::IsUpgrade()`!).
   - `FrostThreepeater + Torchwood` and `BlueTorch + Threepeater` both evolve to `UltimateFrostfireTri` with host `SEED_THREEPEATER`.
   - `FrostSpike (Spikeweed) + Spikerock` promotes host to `SEED_SPIKEROCK` + `UltimateGlacialSpike` (NOT overwritten by vanilla Spikerock!).
4. **`Lv.3` Anti-Steamroll Gate & Sun Surcharge**:
   - `Lv.2` Tier-1 Fusion returns `EvolutionCheckStatus::NeedLevel3`; `CanPlantAt` returns `PLANTING_NOT_HERE`; clicking deducts `0` sun and `0` cooldown.
   - `Lv.3` Tier-1 Fusion with insufficient sun for `card + surcharge` returns `NeedSun` and deducts nothing.
   - `Lv.3` Tier-1 Fusion in `CURSOR_TYPE_PLANT_FROM_USABLE_COIN` waives surcharge and succeeds!
5. **No Re-Fusion Beyond Tier-2**:
   - Attempting to plant any combat/upgrade seed onto any `14..21` returns `PLANTING_NOT_HERE`, while `Pumpkin Shell` (on non-spike Ultimates) and `Coffee Bean` (on sleeping `UltimateBloodGloom`) still succeed!
6. **Zero Anti-Synergy Chill/Freeze Integrity**:
   - Projectiles from `UltimateBlueGatling`, `UltimateFrostfireTri`, `UltimateFrostfireMelon`, and `UltimateSolarCannon` NEVER clear `mChilledCounter` or `mIceTrapCounter` on a chilled/frozen zombie!
7. **Living Blue-Torch Conversion (`UltimateFrostfireTri`)**:
   - A vanilla Pea fired from behind `UltimateFrostfireTri` converts into `ProjectileFusionEffect::BlueFrostfire` (`2.4×` dmg, `2.6×` at `Lv.5`) with `DAMAGE_FREEZE` enabled!
8. **Hero Inheritance & Lord Ultimates**:
   - Evolving a `Lv.5` Hero Tier-1 Fusion preserves `mIsHero = true`, full `2.0×` Hero HP, and triggers the corresponding **Tier-2 Lord Ultimate** every `12s`.
   - Evolving awards `+80+bonus` XP (never drops below `Lv.3`), `+50` Mastery XP to both host & catalyst (Imitater 50/50 split), and `+25` Tactical Energy.
9. **Tank & Ground Edge Cases**:
   - Gargantuar smash deals capped `1200` DMG to `UltimateSolarMagnetAegis` / `UltimateIronDevourer` (does NOT 1-shot!).
   - `UltimateGlacialSpike` is rejected on Pool/Lily Pad/Roof Pot, damages underground tunneling `ZOMBIE_DIGGER`, pops `ZOMBIE_ZAMBONI` tires, and regenerates charges over time.
   - `UltimateIronDevourer` pops `ZOMBIE_ZAMBONI` without dying and swallows 2 zombies at `Lv.5`.
   - `UltimateBloodGloom` sleeps when planted on Day without Coffee Bean and heals `3×3` allies while bypassing Screen Door shields once awake.
10. **Codex 3-Tab & Mobile Touch Sanity**:
    - `Tab` cycles `0 → 1 → 2 → 0`; Tab 1 renders all 8 chains (`A + B → T1 + C → T2`) cleanly within `kCodexW=728, kCodexH=512` in BOTH CN and EN without text overlap or overflow.
