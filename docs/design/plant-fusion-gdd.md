<!--
Copyright (C) 2026 Zhou Qiankang <wszqkzqk@qq.com>
SPDX-License-Identifier: LGPL-3.0-or-later
-->

# Plant Fusion System (植物融合 / 杂交合成系统) — Gameplay Design Document (GDD)

| Metadata | Value |
| :--- | :--- |
| **Document ID** | `GDD-EPIC-002` |
| **Status** | Locked for Phase 1 (Windows PC Implementation) |
| **Classification** | **New Content / Toggleable Feature** (rides cleanly on `Board::IsPlantLevelingActive()`; coexists with vanilla GOTY 1.2.0.1073 saves & `.dmo` v8; NOT gated by `#ifdef PVZP_DO_FIX_BUGS`) |
| **Baseline** | *Plants vs. Zombies: GOTY 1.2.0.1073* (`100 Hz` tick loop, `800×600` logical board) + Iteration #1 Dual-Layer Leveling (`GDD-EPIC-001`) |
| **Target Phase** | Phase 1: Windows PC first (touch-ready & cross-platform clean for Phase 2 Android/iOS) |
| **Clean-Room Status** | **100% Clean-Room** — zero external/copyrighted sprites or audio files required |
| **Author** | `pvz-game-designer` |

---

## 1. Executive Summary

Iteration #2 builds directly on the shipped **Dual-Layer Plant & Zombie Leveling System** (`LevelingSystem.h/.cpp`), **Battlefield Combat Stats HUD**, and **Auto-Collect Sun** toggle by introducing **Plant Fusion (植物融合 / 杂交合成)**: planting a compatible seed directly onto an existing live plant on the lawn fuses them into a **high-impact hybrid plant** with blended visuals, dual-element mechanics, bonus XP, and Mastery rewards for **both** parent seeds.

Design pillars:
1. **Zero-Memorization Discovery (PC + Touch)**: Holding any seed packet immediately lights up **every** compatible target plant on the lawn with a pulsing **cyan-gold Fusion Target Ring**. Hovering (PC) or dragging over (Touch) a target displays `"可融合 → <融合名>"` / `"Fuse → <Name>"`.
2. **Immediate Early-Game Payoff**: **6 of 10** recipes unlock inside **World 1 Day** (4 available by **Day 1-4**!), so players experience fusion minutes into a fresh campaign as well as in Survival Endless.
3. **Strict Vanilla Upgrade Safety**: Vanilla upgrades (`Gatling Pea`, `Twin Sunflower`, `Gloom-shroom`, `Cattail`, `Winter Melon`, `Gold Magnet`, `Spikerock`, `Cob Cannon`), `Pumpkin`, `Lily Pad`, `Flower Pot`, `Coffee Bean`, and `Wall-nut First Aid` ALWAYS take precedence and behave identically to GOTY 1.2.0.1073.
4. **Zero-Breakage Persistence**: Extends existing `.v4` chunk `SAVE4_CHUNK_LEVELING = 21` with **brand-new sparse inner TLV Tags `7` & `8`**. Existing Tag `4`/`5`/`6` record layouts (`28B`/`53B`/`25B`) stay **100% untouched** and backward-compatible.

### Vanilla 1.2.0.1073 Baselines Referenced

| Constant / Entity | Exact Code Value | Source Location |
| :--- | :--- | :--- |
| Tick rate | `100 ticks = 1.0 s` | Engine loop |
| Logical canvas | `BOARD_WIDTH = 800`, `BOARD_HEIGHT = 600` (`MAX_GRID_SIZE_X = 9`, `MAX_GRID_SIZE_Y = 6`) | `src/GameConstants.h` |
| Sun values | `COIN_SMALLSUN = 15`, `COIN_SUN = 25`, `COIN_LARGESUN = 50` | `src/ConstEnums.h` |
| Plant refresh tiers | Fast `750`, Slow `3000`, Very Slow `5000` cs | `gPlantDefs` (`src/Lawn/Plant.cpp` L81–L135) |
| Shooter / lobber cadence | Pea/Snow/Repeater/Fume `150` cs; Melon `300` cs; Sunflower `2500` cs | `gPlantDefs` (`src/Lawn/Plant.cpp` L81–L135) |
| Projectile base dmg | Pea/Snow/Puff/Star/Spike/Kernel `20`; Fireball/Cabbage/Butter `40`; Melon/Winter `80` (`splash = dmg/3`) | `gProjectileDefinition` (`src/Lawn/Projectile.cpp` L109–L124) |
| Plant base HP | Standard `300`; Garlic `400`; Spikerock `450`; Wall-nut/Pumpkin `4000`; Tall-nut `8000` | `Plant::PlantInitialize` (`src/Lawn/Plant.cpp` L166–L494) |
| Zombie chill duration | `1000` cs (`10.0 s`) normal / `2000` cs (`20.0 s`) ice trap; halves move & eat rate | `Zombie::ApplyChill` (`src/Lawn/Zombie.cpp` L7796–L7814) |
| Zombie bite cadence & dmg | `TICKS_BETWEEN_EATS = 4`, `DAMAGE_PER_EAT = 4` (`25` bites/s = `100 HP/s` unchilled) | `src/Lawn/Zombie.cpp` (L156–L157, L7256–L7330) |
| Zombie base HP tiers | Normal `270` (`200+70`), Cone `+370`, Bucket/Door `+1100`, Football `+1400`, Gargantuar `3000`, Red-eye `6000`, Boss `40000/60000` | `src/Lawn/Zombie.cpp` (`gZombieDefs` L169–L203) |
| Adventure seed unlocks | `1-1`→Sun(`1-2`), `1-2`→Cherry(`1-3`), `1-3`→Wall-nut(`1-4`), `1-5`→Potato(`1-6`), `1-6`→Snow(`1-7`), `1-7`→Chomper(`1-8`), `1-8`→Repeater(`1-9`), `2-1`→Sun-shroom(`2-2`), `2-2`→Fume(`2-3`), `2-4`→Hypno(`2-6`), `3-4`→Jalapeno(`3-6`), `3-6`→Spikeweed(`3-7`), `3-7`→Torchwood(`3-8`), `5-8`→Melon(`5-9`) | `LawnApp::GetAwardSeedForLevel` (`src/LawnApp.cpp` L2241–L2261) |
| Existing `.v4` Leveling chunk | `SAVE4_CHUNK_LEVELING = 21`, inner TLV Tags `1..6` (`28B`/`53B`/`25B` recs) | `src/Lawn/System/SaveGame.cpp` (L95, L1941–L1955) |

---

## 2. Core Rules, Precedence & Progression Contract

### 2.1 Activation & Mode Isolation
- **Active gate**: `mBoard->IsPlantLevelingActive()` (same runtime toggle `mLevelSystemEnabled` in `NewOptionsDialog`).
- **Automatically OFF** in:
  - `.dmo` v8 playback (`mApp->mPlayingDemoBuffer == true`) — 100% deterministic replay safety.
  - `I, Zombie`, `Vasebreaker` (`Scary Potter`), `Beghouled` / `Twist`, `Zombiquarium`, `Whack-a-Zombie`, `Wall-nut Bowling` / `_2`, `Art Challenge`, `Zen Garden`, `Tree of Wisdom`, `Upsell`, `Intro`.
- **Tutorial safety guard**: Disable Fusion while Day 1-1 / 1-2 planting tutorials are actively running (`mTutorialState` is `TUTORIAL_LEVEL_1_PLANT_PEASHOOTER`, `TUTORIAL_LEVEL_1_REFRESH_PEASHOOTER`, `TUTORIAL_LEVEL_2_PLANT_SUNFLOWER`, `TUTORIAL_LEVEL_2_REFRESH_SUNFLOWER`, or `TUTORIAL_LEVEL_2_PICK_UP_SUN`) so `CountSunFlowers() == 2` and `mPlants.mSize >= 2` can never stall.

### 2.2 Bidirectional Recipes, Cost, Cooldown & Eligibility
- **Symmetric / Bidirectional**: Planting **Seed B onto existing Plant A** OR **Seed A onto existing Plant B** yields the exact same fusion recipe and **Canonical Host `SeedType`** (Section 3.2).
- **Cursor types allowed to trigger Fusion**:
  - `CURSOR_TYPE_PLANT_FROM_BANK`
  - `CURSOR_TYPE_PLANT_FROM_USABLE_COIN` (seed packets dropped in Conveyor/Slot/Rain levels)
  - `CURSOR_TYPE_PLANT_FROM_DUPLICATOR`
  - **Excluded**: `CURSOR_TYPE_PLANT_FROM_GLOVE`, `CURSOR_TYPE_PLANT_FROM_WHEEL_BARROW` (Zen Garden relocation never fuses).
- **Cost & Cooldown**: Consumes the **held seed packet's normal sun cost** (`GetCurrentPlantCost`) and starts its **normal recharge timer** (`WasPlanted()`). No extra fusion currency or special modal menu.
- **No Re-Fusion (1-Tier Cap)**: An already-fused plant (`mFusionType != PlantFusionType::None`) **cannot fuse again**, and **cannot be overwritten by vanilla upgrades** (e.g., planting `Twin Sunflower` onto `FUSION_SUN_SHIELD`, or `Spikerock` onto `FUSION_FROST_SPIKE`, is rejected cleanly with `PLANTING_NOT_HERE` so players never destroy a fusion by accident).
  - **Pumpkin** (`SEED_PUMPKINSHELL`) can still wrap ANY fused normal plant (and damaged Pumpkin can still receive Wall-nut First Aid because Pumpkin lives in `mPumpkinPlant`, separate from `mNormalPlant`).
  - **Lily Pad** (`SEED_LILYPAD`) and **Flower Pot** (`SEED_FLOWERPOT`) can still hold fused plants on Pool/Roof (except Ground-only `FUSION_FROST_SPIKE`).
  - **Coffee Bean** (`SEED_INSTANT_COFFEE`) can still wake a sleeping fused plant (e.g., `FUSION_VAMPIRE_FUME` planted during Day).
- **`IsPlantEligibleForFusion(const Plant* thePlant)`**:
  1. `thePlant != nullptr && !thePlant->mDead && !thePlant->mSquished && thePlant->mIsOnBoard`
  2. `thePlant->mFusionType == PlantFusionType::None`
  3. `thePlant->mOnBungeeState == PlantOnBungeeState::NOT_ON_BUNGEE`
  4. `thePlant->mState != PlantState::STATE_DOINGSPECIAL` *(prevents fusing onto an instant bomb mid-detonation)*
  5. `thePlant->mSeedType != SeedType::SEED_IMITATER` *(must wait until Imitater finishes morphing into its target `SeedType`)*
- **Wall-nut First Aid interaction**: Stays strictly vanilla on unfused `WALLNUT`, `TALLNUT`, and `PUMPKINSHELL` (`mFusionType == None`). Fused frontline tanks rely on their instant full heal upon fusion, Pumpkin shells (which *can* be First-Aided), and `Lv.5` / lifesteal / chew-heal mechanics.
- **`SEED_IMITATER` cursor handling**: `Board::GetSeedTypeInCursor()` already unwraps `mType == SEED_IMITATER ? mImitaterType : mType`, so Imitater copies fuse seamlessly! Mastery XP splits `50%/50%` with `SEED_IMITATER` via existing `Board::AddPendingMasteryXp(seed, 35, imitaterType)`.

### 2.3 Canonical Host Promotion & State Inheritance
When fusing **Existing Base Plant** (`aNormalPlant`) + **Held Seed** (`aHeldSeed`), every recipe maps to a **Canonical Host `SeedType`** (always the attacker/producer body with the right `mSubclass`, `mLaunchRate`, and animation tracks):
- **Case A — In-Place Mutation** (`aNormalPlant->mSeedType == aCanonicalHost`):
  - Keep existing `Plant` instance and `PlantID` intact (preserves `Projectile::mSourcePlantID` links in flight, `mIsAsleep`, `mWakeUpCounter`, `mState`!).
  - Note: if `aCanonicalHost == SEED_CHOMPER` and the Chomper is currently biting/digesting, keep its current valid `mState`; if `mLaunchRate` changes (e.g., `FUSION_SUN_SHIELD` `2500 → 2125` cs), clamp `mLaunchCounter = std::min(mLaunchCounter, mLaunchRate)`.
- **Case B — Reverse-Order Host Promotion** (`aNormalPlant->mSeedType != aCanonicalHost`, e.g., planting `Peashooter` onto `Wall-nut` or `Snow Pea` onto `Torchwood`):
  - Capture `aBaseXp = aNormalPlant->mPlantXp`, `aBaseIsAsleep = aNormalPlant->mIsAsleep`, `aBaseWakeUpCounter = aNormalPlant->mWakeUpCounter`, `aBaseSeed = aNormalPlant->mSeedType`, `aBaseImitater = aNormalPlant->mImitaterType`.
  - Capture host Imitater flag: `aHostImitater = (aHeldSeed == aCanonicalHost) ? aCursorImitaterType : SEED_NONE`.
  - Call `aNormalPlant->Die()`, then `AddPlant(aGridX, aGridY, aCanonicalHost, aHostImitater)`.
  - Restore `mIsAsleep` / `mWakeUpCounter` **only if** `aCanonicalHost` is nocturnal (`SEED_FUMESHROOM` in `FUSION_VAMPIRE_FUME`) and `aBaseSeed` was also nocturnal and asleep (so planting `Peashooter` onto a sleeping `Sun-shroom` won't happen anyway, and planting `Fume-shroom` onto a sleeping `Hypno-shroom` during Day stays asleep consistently!).
  - Note: if the held seed is an instant (`Cherry Bomb`, `Jalapeno`, `Hypno-shroom`), `AddPlant` is **NOT** called for the instant — it is purely consumed as the fusion catalyst (no accidental explosion!).
- **Level, XP, HP & Mastery Inheritance (Both Cases)**:
  - **In-Match XP Bonus**: `aNewXp = std::min(LevelingSystem::MAX_PLANT_XP, std::max(aBaseXp + 50, GetMasteryStartingXp(aNewPlant->GetEffectiveMasteryStars())))` (instant **`+50 XP`** fusion bonus — enough to push a fresh `Lv.1` plant straight into **`Lv.2`**!).
  - Recompute `mPlantLevel = GetPlantLevelForXp(aNewXp)`.
  - Set `mFusionType`, `mFusionCounter = 0`, `mFusionDamageAccum = 0`.
  - Apply fusion `mBaseMaxHealth` (Section 3.2) and `mLaunchRate` override (if any), call `RefreshStatsForLevelingState()`, and **heal to FULL new `mPlantMaxHealth`**!
  - **Mastery XP to BOTH Parents**:
    - `AddPendingMasteryXp(aBaseSeed, 35, aBaseImitater);`
    - `AddPendingMasteryXp(aHeldSeed, 35, aCursorImitaterType);`
    *(Matches `Imitater` 50/50 split automatically when either side is an Imitater!)*
  - **On-Fusion Juice**:
    - Play `FOLEY_PRIZE` + `FOLEY_CHIME`.
    - Set `mLevelUpFlashCounter = 28` (cyan-gold flash pulse) and `mXpBarTimer = 140`.
    - Spawn floating text `"融合! <CN名称>"` / `"FUSED! <EN Name>"` in bright cyan-gold (`Color(110, 250, 255)`).
    - Note for `GAMEMODE_CHALLENGE_COLUMN`: follow the existing Column-mode loop (`Board.cpp` L4310) — apply fusion to every row in that column where `CanPlantAt(aGridX, aRow, aPlantingSeedType) == PLANTING_OK` and the row holds a valid fusion partner; otherwise plant normally.

### 2.4 Exact `Board::CanPlantAt` & `Board::MouseDownWithPlant` Hook Precedence

In `Board::CanPlantAt(int theGridX, int theGridY, SeedType theSeedType)` (`src/Lawn/Board.cpp` L3078–L3279):
1. Steps 1–12 remain **100% vanilla** (bounds, challenge, Zen Garden, `GRAVEBUSTER`, `INSTANT_COFFEE`, graves, craters, scary pots, ice, dirt/none, pool-only aquatics, flying, ground-only `SPIKEWEED`/`SPIKEROCK`, pool Lily Pad check, `FLOWERPOT`, roof pot check, `PUMPKINSHELL`, Lily Pad + Potato Mine ban, `aUnderPlant` check for `CATTAIL`).
2. Inside `if (aNormalPlant)` (L3249):
   - **Step A (Block overwrite of fused plants)**: If `aNormalPlant->mFusionType != PlantFusionType::None`, return `PLANTING_NOT_HERE` immediately *(protects fusions from accidental vanilla upgrade overwrite or re-fusion!)*.
   - **Step B (Vanilla upgrades FIRST)**: If `aNormalPlant->IsUpgradableTo(theSeedType) && aNormalPlant->mOnBungeeState != GETTING_GRABBED_BY_BUNGEE`, return `PLANTING_OK`.
   - **Step C (Fusion check BEFORE `Plant::IsUpgrade` error)**: If `IsPlantLevelingActive()` AND `!IsFusionBlockedByTutorial()` AND cursor is a plantable packet (not Glove/Wheelbarrow) AND `IsPlantEligibleForFusion(aNormalPlant)` AND `FindFusionRecipe(aNormalPlant->mSeedType, theSeedType) != PlantFusionType::None`, return `PLANTING_OK`.
     - *Why before `if (Plant::IsUpgrade(theSeedType))`?* So planting `Spikerock` onto a `Snow Pea` on Grass fuses cleanly into `FUSION_FROST_SPIKE` while planting `Spikerock` onto a `Spikeweed` hits Step B first and performs the vanilla `Spikerock` upgrade!
   - **Step D (Vanilla upgrade error)**: If `Plant::IsUpgrade(theSeedType)`, return `PLANTING_NEEDS_UPGRADE`.
   - **Step E (Vanilla Wall-nut First Aid)**: Unchanged.
   - **Step F**: Return `PLANTING_NOT_HERE`.

> **Important Ground-Only Edge Case (`FUSION_FROST_SPIKE`)**: Because Step 1–12 keeps `if (theSeedType == SEED_SPIKEWEED || theSeedType == SEED_SPIKEROCK)` rejecting Pool/Roof/`aUnderPlant` with `PLANTING_NEEDS_GROUND`, planting `Spikeweed`/`Spikerock` onto a `Snow Pea` on **Grass** reaches Step C and fuses cleanly, while planting onto a `Snow Pea` on a Lily Pad (Pool) or Flower Pot (Roof) is cleanly rejected!

In `Board::MouseDownWithPlant` (`src/Lawn/Board.cpp` L3975–L4345):
- After `CanPlantAt` returns `PLANTING_OK`, clearing advice, and deducting sun cost (`TakeSunMoney`):
- Check `aIsVanillaUpgrade = (aNormalPlant && aNormalPlant->IsUpgradableTo(aPlantingSeedType)) || (aPlantingSeedType == SEED_CATTAIL && aPlantOnLawn.mUnderPlant && aPlantOnLawn.mUnderPlant->IsUpgradableTo(aPlantingSeedType)) || IsFirstAidCase`.
- If **`!aIsVanillaUpgrade`** AND `aNormalPlant` is eligible AND `aFusionType = FindFusionRecipe(aNormalPlant->mSeedType, aPlantingSeedType)` is `!= None`: execute **Fusion** (Section 2.3), call `mSeedBank->mSeedPackets[mCursorObject->mSeedBankIndex].WasPlanted()` (or die usable coin), and **skip** normal `AddPlant(aPlantingSeedType)`!

---

## 3. Enums & All 10 Locked Fusion Recipes

### 3.1 New Strongly-Typed Enums (Append-Safe; Zero Existing Enum Renumbering)

Place in `src/Lawn/System/LevelingSystem.h` (or a sibling `src/Lawn/System/PlantFusion.h` — never renumber `src/ConstEnums.h`!):

```cpp
enum class PlantFusionType : int32_t
{
    None = 0,
    SunPea = 1,       // 阳光射手      (Peashooter + Sunflower)
    ArmorPea = 2,     // 装甲豌豆堡垒  (Peashooter + Wall-nut)
    SunShield = 3,    // 金盾向日葵    (Sunflower + Wall-nut)
    FrostFlame = 4,   // 冰火双极射手  (Snow Pea + Torchwood OR Jalapeno)
    TwinFrost = 5,    // 双发寒冰射手  (Repeater + Snow Pea)
    IronChomper = 6,  // 铁壁食人花    (Chomper + Wall-nut)
    CherryPea = 7,    // 爆裂樱桃射手  (Peashooter OR Repeater + Cherry Bomb)
    FrostSpike = 8,   // 极寒地刺      (Spikeweed OR Spikerock + Snow Pea)
    MagmaMelon = 9,   // 熔岩西瓜投手  (Melon-pult + Torchwood OR Jalapeno)
    VampireFume = 10  // 暗影吸血大喷菇 (Fume-shroom + Hypno-shroom OR Sun-shroom)
};

enum class ProjectileFusionEffect : uint8_t
{
    None = 0,
    SunPea = 1,
    ArmorPea = 2,
    FrostFlameFrost = 3,
    FrostFlameFire = 4,
    TwinFrost = 5,
    CherryPea = 6,
    MagmaMelon = 7
};
```

> **Persistence Stability Rule**: Never renumber `PlantFusionType` values `1..10` or `ProjectileFusionEffect` values `1..7` once serialized into `.v4` saves.

### 3.2 Master Recipe & Stat Balance Table (Lv.1, ★0 Base Numbers)

| ID | Enum | CN / EN Name | Valid Pairs (Symmetric) | Canonical Host | Combined Sun | Earliest Unlock | Base Max HP | Cadence | Exact Combat / Economy Effect | Visual Tint (RGB) & Micro-Badge |
| :-: | :--- | :--- | :--- | :--- | :---: | :---: | :---: | :---: | :--- | :--- |
| 1 | `SunPea` | **阳光射手** / Sun Pea | `Peashooter` + `Sunflower` | `SEED_PEASHOOTER` | `150` | **Day 1-2** | `300` | `150` cs shot / `2800` cs sun | Golden pea: **`+25%` dmg** (`25` base), **`25%` on kill → `COIN_SMALLSUN` (+15)**; independent `mFusionCounter` emits **`COIN_SUN` (+25)** every `2800` cs (scaled by Lv interval mult, `+12` XP). | `(255, 232, 130)` · `阳` / `SUN` |
| 2 | `ArmorPea` | **装甲豌豆堡垒** / Armor Pea | `Peashooter` + `Wall-nut` | `SEED_PEASHOOTER` | `150` | **Day 1-4** | **`3200`** | `150` cs shot | Heavy pea: **`+35%` dmg** (`27` base), **`14px` knockback** on eligible zombies (clamped `mPosX ≤ 820`); melee **`15/s` thorns** (`mFusionDamageAccum`, `DAMAGE_BYPASSES_SHIELD`). | `(186, 200, 178)` · `甲` / `ARM` |
| 3 | `SunShield` | **金盾向日葵** / Sun Shield | `Sunflower` + `Wall-nut` | `SEED_SUNFLOWER` | `100` | **Day 1-4** | **`3600`** | **`2125` cs** (`-15%`) | Produces sun **15% faster** (`2125` cs base vs `2500` cs); every **`400` cumulative bite dmg** (`mFusionDamageAccum`) spawns **`COIN_SMALLSUN` (+15)** (`+12` XP). Max `~9` bursts (`135` sun) over full base HP. | `(255, 220, 110)` · `盾` / `SHD` |
| 4 | `FrostFlame` | **冰火双极射手** / Frost-Flame Pea | `Snow Pea` + (`Torchwood` \| `Jalapeno`) | `SEED_SNOWPEA` | `350` / `300` | **Pool 3-6 / 3-8** | `300` | `150` cs alt | Alternates shots via `mFusionCounter % 2`: **Even = Frost** (`PROJECTILE_SNOWPEA`, `20` base, `1000` cs chill); **Odd = Flame** (`PROJECTILE_FIREBALL`, `40` base **`2.0×`**, fireball row splash). Flame deals **`+30%` Thermal Shock (`52` base)** vs chilled/frozen zombies **without stripping chill!** | Pulse `(120, 220, 255)` ↔ `(255, 145, 70)` · `双` / `F&F` |
| 5 | `TwinFrost` | **双发寒冰射手** / Twin Frost | `Repeater` + `Snow Pea` | `SEED_REPEATER` | `375` | **Day 1-9** | `300` | `150` cs (×2) | Fires **2** `PROJECTILE_SNOWPEA` per volley (`mLaunchCounter == 0` & `25`), **`+15%` chill duration (`1150` cs vs `1000` cs)**; scales with `Repeater` Lv.3 crit / Lv.5 pierce **and** Snow Pea deep-chill (`Lv.3` `+25%`, `Lv.5` `25%` freeze `1.5s`). | `(150, 215, 255)` · `寒` / `ICE` |
| 6 | `IronChomper` | **铁壁食人花** / Iron Chomper | `Chomper` + `Wall-nut` | `SEED_CHOMPER` | `200` | **Day 1-8** | **`3600`** | **`2400` cs** chew (`-40%`) | Frontline bruiser: **`40%` faster chewing** (`2400` cs base vs `4000` cs, stacks with Lv digest mult); **heals `25%` of `mPlantMaxHealth`** upon finishing chew (`STATE_CHOMPER_SWALLOWING` → `STATE_READY`); deals **`180` base bite dmg** (`240` at Lv.5) to unswallowable Gargantuars/Boss! | `(178, 172, 205)` · `铁` / `IRN` |
| 7 | `CherryPea` | **爆裂樱桃射手** / Cherry Pea | (`Peashooter` \| `Repeater`) + `Cherry Bomb` | **Preserves** `PEASHOOTER` or `REPEATER` | `250` / `350` | **Day 1-3 / 1-9** | `300` | `150` cs (×1/×2) | Volatile crimson pea: explodes on impact for **`45%` AoE splash dmg** (`9` base on `20` direct) in **`65px` radius across `±1` row** (`DAMAGE_HITS_SHIELD_AND_BODY`; cap `5` extra splashed targets = `5×` splash dmg cap per pea). | `(255, 130, 125)` · `爆` / `BOM` |
| 8 | `FrostSpike` | **极寒地刺** / Frost Spike | (`Spikeweed` \| `Spikerock`) + `Snow Pea` | **Preserves** `SPIKEWEED` or `SPIKEROCK` | `275` / `400`* | **Pool 3-7** (Grass only) | `300` / `450` | `100` cs (×1/×2) | Every spike hit applies **`600` cs (`6.0 s`) chill slow** (respects `CanBeChilled()`; skips `Zomboni`) and deals **`+30%` dmg vs armored zombies** (`mHelmHealth > 0 \|\| mShieldHealth > 0`; stacks with Lv.3 Spike `+35%`!). Preserves vehicle instant-kill (`1800`). | `(135, 225, 255)` · `霜` / `FRZ` |
| 9 | `MagmaMelon` | **熔岩西瓜投手** / Magma Melon | `Melon-pult` + (`Torchwood` \| `Jalapeno`) | `SEED_MELONPULT` | `475` / `425` | **Roof 5-9** / Survival | `300` | `300` cs lob | Blazing fire-melon: **`+35%` direct & splash dmg** (`108` direct, `36` splash; `Lv.3` divisor `2` → `54`), **`90px` splash radius (`±1` row)** (`~122px` at Lv.5), ignites/strips chill on splash (`REANIM_JALAPENO_FIRE` mini-burst `0.6×`), **`+25%` bonus dmg vs `Zomboni`/`Bobsled`**. | `(255, 138, 82)` · `熔` / `MAG` |
| 10 | `VampireFume` | **暗影吸血大喷菇** / Vampire Fume | `Fume-shroom` + (`Hypno-shroom` \| `Sun-shroom`) | `SEED_FUMESHROOM` | `150` / `100` | **Night 2-3 / 2-6** | `300` | `150` cs spray | Piercing dark-violet fume (`340px`, `388px` at Lv.3): **`+30%` dmg** (`26` base, bypasses shield); steals **`+10 HP` per hit** to heal **self + 4 orthogonal adjacent plants** (cap `+40 HP` heal/volley per recipient); **`8%` chance** on low-HP (`≤ 35%` max HP) eligible zombie to **hypnotize** (`StartMindControlled()`). | `(198, 128, 255)` · `影` / `VMP` |

*\*`Spikerock` total sun cost = `100` (`Spikeweed`) + `125` (`Spikerock` upgrade) + `175` (`Snow Pea`) = `400` sun (first upgradeable once Crazy Dave Store sells `Spikerock`).*

---

## 4. Mandatory Interaction & Edge-Case Matrix

### 4.1 Projectile, Torchwood & Synergy Rules

| Fusion / Projectile | Passes Through `Torchwood`? | `Umbrella Leaf` / `Screen Door` | `Zomboni` / `Bobsled` / `Boss` | `Lv.3` / `Lv.5` Leveling Interaction |
| :--- | :--- | :--- | :--- | :--- |
| `SunPea` (`PROJECTILE_PEA`) | Becomes `FIREBALL` (`40` base) **retaining** `SunPea` (`+25%` = `50`, `25%` small sun on kill). | Blocked by Screen Door (vanilla pea). | Normal dmg; Boss kill never drops sun. | Full `PeaShooter` crit (`25% ×1.8`) & pierce (`35% +1`). Sun cycle uses `GetPlantIntervalMult`. |
| `ArmorPea` (`PROJECTILE_PEA`) | Becomes `FIREBALL` (`40` base) **retaining** `ArmorPea` (`+35%` = `54`, `14px` knockback). | Blocked by Screen Door. | **No knockback** on `Boss`, `Gargantuar`, `Red-eye`, `Zomboni`, `Catapult`, `Bungee`, flying, vaulting, climbing ladder, tunneling/rising Digger, or `mMindControlled`. Clamp `mPosX ≤ 820.0f`. | Full `PeaShooter` crit/pierce; `15/s` thorns via `mFusionDamageAccum` (does NOT double-dip `DefenseTank` thorns because host is `SEED_PEASHOOTER`). |
| `SunShield` *(no proj)* | N/A | N/A | Instant-crush (`Zomboni`/`Gargantuar`) kills without triggering `400`-dmg bite bursts (prevents exploits). | `SunProducer` Lv.3 `25%` bonus sun + Lv.5 extra small sun stack with `2125` cs cycle & `3600` HP scaling! |
| `FrostFlameFrost` (`SNOWPEA`) | Melts into vanilla `PEA` (`20` dmg) and **clears `mFusionEffect = None`**. | Blocked by Screen Door. | `Zomboni`/`Bobsled` immune to chill (vanilla `CanBeChilled()`). | Full chill duration & `Snow Pea` deep-chill synergy (`Lv.3`/`Lv.5`). |
| `FrostFlameFire` (`FIREBALL`) | Already flaming — passes through unchanged (`mHitTorchwoodGridX` set, no double-buff!). | `DAMAGE_HITS_SHIELD_AND_BODY` splash. | **`+30%` Thermal Shock** vs `mChilledCounter > 0 \|\| mIceTrapCounter > 0` **without calling `RemoveColdEffects()`**! Respects `IsFireResistant()` on splash (Boss). | Scales with `Chill` / plant damage mult + `Lv.3` crit? *Apply `GetPlantDamageMult` cleanly; keep flame shots consistent.* |
| `TwinFrost` (`SNOWPEA`) | Melts into vanilla `PEA` (`20` dmg) and **clears `mFusionEffect = None`**. | Blocked by Screen Door. | `1150` cs chill (`+15%`) when `CanBeChilled()`. | Both peas get `Repeater` Lv.3 crit (`25%`) & Lv.5 pierce (`35%`) **plus** Snow Pea Lv.3 deep-chill (`+25%`, `1400` cs) & Lv.5 freeze (`25%` `1.5s`). |
| `CherryPea` (`PROJECTILE_PEA`) | Becomes `FIREBALL` (`40` base) **retaining** `CherryPea` (combines fireball splash + `65px` `±1` row cherry blast at `45%` of direct dmg = `18` splash!). | Splash uses `DAMAGE_HITS_SHIELD_AND_BODY` (hits behind Screen Door!). | Splash radius `65px`, `±1` row (`Boss` = `0`); max `5` extra splashed targets. Visual: crisp red-tinted splat + ring flash (NO blinding full-size Cherry Bomb particle). | Both `Peashooter` & `Repeater` hosts keep full Lv.3 crit / Lv.5 pierce; cherry splash scales off the pea's actual `directDmg` (post-crit!). |
| `FrostSpike` *(ground)* | N/A | Bypasses Screen Door (`DAMAGE_SPIKE = 5`, `33U` flags). | Vehicle instant-kill (`1800`, dies / `SpikeRockTakeDamage()`). Chill `600` cs skipped on `Zomboni`/`Bobsled`. | Stacks `+30%` armor bonus with `Spike` Lv.3 (`+35%`); Lv.5 chill `60` cs floored cleanly by `max(600, ...)`. |
| `MagmaMelon` (`MELON`) | Lobbed — ignores Torchwood completely! | **Reflected by Umbrella** (vanilla lobbed); bypasses Screen Door! | Strips chill (`RemoveColdEffects()`) on impact/splash; **`+25%` dmg vs `Zomboni`/`Bobsled`**; skips fire splash only if `IsFireResistant()` (Boss). | Scales with `Lobber` Lv.3 (`splash = dmg/2`) & Lv.5 (`+35%` splash radius → `~122px`). |
| `VampireFume` *(spray)* | N/A | Bypasses Screen Door (`2U` = `DAMAGE_HITS_SHIELD_AND_BODY`? Actually vanilla `Fume-shroom` passes `2U`, i.e., `DAMAGE_HITS_SHIELD_AND_BODY`!). | **Hypno Execute (`8%` at `≤ 35%` max HP)** strictly excludes `Boss`, `Gargantuar`, `Red-eye`, `Zomboni`, `Catapult`, `Bungee`, `Digger` tunneling/rising, `Balloon` flying, `mMindControlled`, and `IsDeadOrDying()`. `Imp` IS allowed! | Scales with `Spray` Lv.3 (`388px` range) & Lv.5 (`+35%` vs armored). Lifesteal `+10 HP/hit` to self + 4 orthogonal adjacent live non-instant plants (cap `+40 HP` / volley / recipient). |

### 4.2 Terrain, Layering & Vanilla Hazard Matrix

| Interaction | Exact Behavior |
| :--- | :--- |
| **Grass / Pool (Lily Pad) / Roof (Flower Pot)** | All fusions obey host terrain rules. On Pool, Lily Pad holds the fused plant (and still receives `25%` pass-through XP!). On Roof, Flower Pot holds the fused plant and `MagmaMelon` uses vanilla roof lob arc. **`FrostSpike`** is strictly **Ground-only** (Grass). |
| **Nocturnal / Coffee Bean** | `VampireFume` keeps `mIsAsleep` from base `Fume-shroom` during Day; Coffee Bean wakes it normally. While asleep, no spray/lifesteal/hypno runs. |
| **Pumpkin Shell** | Can wrap any fused plant (except `FrostSpike`? Vanilla allows Pumpkin on Spikeweed? Check `Board.cpp` — Pumpkin works on normal tiles normally; keep vanilla check!). Damaged Pumpkin can still be First-Aided. |
| **Bungee Zombie** | Steals fused plant normally (target ineligible for new fusion while `GETTING_GRABBED_BY_BUNGEE`). `Umbrella Leaf` protects fused plants within `3×3` normally. |
| **Zomboni / Gargantuar Crush / Catapult** | Standard crush rules apply (`ArmorPea`, `SunShield`, `IronChomper` still die to Gargantuar smash/Zomboni crush, matching `Wall-nut` `4000` HP behavior). Catapult basketballs deal vanilla `75` dmg normally. |
| **Jack-in-the-Box / Digger / Ladder** | Standard vanilla behavior (`Ladder` can be placed on frontline fused `ArmorPea`/`SunShield`/`IronChomper` — wait: check `Zombie::EatPlant` L7207 ladder skip works seamlessly!). `Digger` bites fused plants from behind normally (triggering `ArmorPea` thorns & `SunShield` sun bursts!). |
| **Hypnotized Zombies** | Never targeted by fused plants (`FindTargetZombie` / `DoRowAreaDamage` skip `mMindControlled`). Never knockbacked or double-hypnotized. |
| **Award Dropped / Last Stand Setup** | `SunPea` sun timer & `SunShield` burst sun stop once `mBoard->HasLevelAwardDropped()` or during Last Stand setup (`mChallengeState != STATECHALLENGE_LAST_STAND_ONSLAUGHT`). |
| **Zen Garden / Almanac / Store** | Zen Garden is excluded (`IsPlantLevelingActive() == false`). **Zero** Store slots required; all 10 recipes unlock automatically as their parent seeds unlock! `AlmanacDialog` stays clean (optional subtle fusion recipe list line in future polish — NOT required for Iteration #2 ship). |

---

## 5. Visual Design, Audio & Touchscreen UX (100% Clean-Room)

### 5.1 Zero-Memorization Discovery HUD (PC + Mobile Touch)

1. **Glowing Fusion Target Rings** (drawn in `Board::DrawGameObjects` right beneath plants, above ground layer, ONLY when `IsPlantLevelingActive()`, `IsPlantInCursor()`, and cursor is Bank / Usable Coin / Duplicator):
   - Every eligible live plant matching `FindFusionRecipe(aPlant->mSeedType, aCursorSeed) != None` AND `CanPlantAt(col, row, aCursorSeed) == PLANTING_OK` pulses with a crisp **cyan-gold elliptical/rounded ring** (`#3CF0FF` ↔ `#FFD84D`, sine pulse alpha `140..240`, `2px` outer + `1px` inner stroke via `Graphics::FillRect` / ellipse primitive).
   - **Touch-First**: On iOS & Android, simply **tapping a seed packet** illuminates all valid fusion partners immediately — zero hover required!
2. **Fusion Preview Tag** (drawn over `CursorPreview` target tile whenever `mCursorPreview->mVisible` and tile resolves to a fusion):
   - Compact slate pill (`rgba(18, 30, 42, 232)`, cyan-gold `1px` border `#3CF0FF`), auto-clamped inside `[8, 792] × [88, 592]`:
     - CN: `"可融合 → 阳光射手"`
     - EN: `"Fuse → Sun Pea"`
   - Tints the semi-transparent `CursorPreview` ghost softly cyan-gold (`alpha 125`) so the gesture reads as *"combining INTO this plant"*.
3. **Permanent Fused Plant Readability (Non-Cluttered `800×600`)**:
   - **Reanim Color Tint**: Applied inside `Plant::UpdateReanimColor()` without overriding `mEatenFlashCountdown` / `mBeghouledFlashCountdown` / `mHighlighted` / `mLevelUpFlashCounter` (blend/fallback in the final `else` branch!). `FrostFlame` alternates smoothly between cyan and orange based on `mFusionCounter % 2`.
   - **Compact Micro-Badge** in `Plant::DrawLevelOverlay()`: Top-left corner of the `80×80` tile (`x = 4, y = 4`, `22×12 px` dark teal-slate fill `rgba(18, 42, 54, 230)` with cyan-gold border `#5CF0FF`), rendering the 1-char CN (`阳/甲/盾/双/寒/铁/爆/霜/熔/影`) or 3-char EN (`SUN/ARM/SHD/F&F/ICE/IRN/BOM/FRZ/MAG/VMP`) tag via `FONT_PICO129`. Zero overlap with bottom-right `L2–L5` badge (`x=46, y=58`), bottom `HP` pill (`y=66..79`), or Lily Pad badge (`x=6, y=48`).
   - **Fused Projectile Rendering** (`Projectile::Draw`):
     - `SunPea`: warm golden tint `Color(255, 224, 96)` + soft additive halo
     - `ArmorPea`: heavy olive-steel tint `Color(168, 198, 158)` + `1.18×` scale
     - `FrostFlameFrost`: bright glacier cyan `Color(145, 235, 255)`
     - `FrostFlameFire`: existing `PROJECTILE_FIREBALL` visuals (keeps vanilla fire trail!)
     - `TwinFrost`: icy deep-blue tint `Color(130, 200, 255)`
     - `CherryPea`: vibrant crimson tint `Color(255, 92, 84)` + `1.10×` scale + crisp red ring on impact
     - `MagmaMelon`: molten orange-red tint `Color(255, 118, 56)` + `1.08×` scale + `REANIM_JALAPENO_FIRE` mini-burst (`0.6×`)
   - **Inspector Card** (`DrawLevelingInspectorCard` in `Board.cpp`): When hovering (PC) or tapping empty-hand (Touch) a fused plant, show a concise cyan-accented line: `"融合: 阳光射手 · +25%伤/产阳光"` / `"Fused: Sun Pea · +25% dmg, sun"` (grow card height by `+14 px` only when `mFusionType != None`).

### 5.2 Audio Spec (Zero New Audio Files)
| Event | `FoleyType` | Notes |
| :--- | :--- | :--- |
| Fusion executed | `FOLEY_PRIZE` + `FOLEY_CHIME` | Layered reward chord! |
| `SunPea` / `SunShield` sun spawn | `FOLEY_SPAWN_SUN` | Existing sun cue |
| `FrostSpike` first chill | `FOLEY_FROZEN` | Only when `mChilledCounter == 0 → 600` (anti-spam!) |
| `VampireFume` hypno proc | `SOUND_MINDCONTROLLED` | Automatically played inside `Zombie::StartMindControlled()` |
| `CherryPea` splash | *Visual only* | Avoids audio fatigue on rapid Repeater volleys |

### 5.3 Bilingual Localization Keys (Clean-Room CN / EN)
- Popup banner: `"融合! {NAME}"` / `"FUSED! {NAME}"`
- Target preview tag: `"可融合 → {NAME}"` / `"Fuse → {NAME}"`
- Hypno proc text: `"魅惑!"` / `"HYPNO!"`
- Inspector prefix: `"融合: "` / `"Fused: "`
- 10 Recipe Names & Short Tags (CN / EN) + 1-line Inspector summaries exactly matching Table 3.2.

---

## 6. Exact Runtime Fields & `.v4` Persistence Contract

### 6.1 Runtime Struct Additions

- **`Plant`** (`src/Lawn/Plant.h`, default-initialized inline):
  ```cpp
  PlantFusionType mFusionType = PlantFusionType::None;
  int32_t mFusionCounter = 0;      // SunPea 2800cs timer | FrostFlame shot parity (0=frost,1=flame)
  int32_t mFusionDamageAccum = 0;  // ArmorPea thorns (mod 25) | SunShield bite dmg (mod 400)
  ```
- **`Projectile`** (`src/Lawn/Projectile.h`, default-initialized inline):
  ```cpp
  uint8_t mFusionEffect = 0;       // ProjectileFusionEffect value (0..7)
  ```
- *Note*: Zero new fields required on `Zombie` or `Board`!

### 6.2 `.v4` TLV Extension inside `SAVE4_CHUNK_LEVELING = 21`

Keep existing Tags `1..6` **100% UNCHANGED** (`LEVELING_PLANT_RECORD_SIZE = 28U`, `LEVELING_ZOMBIE_RECORD_SIZE = 53U`, `LEVELING_PROJECTILE_RECORD_SIZE = 25U`). Append two **sparse** inner TLV tags:

```cpp
enum LevelingFieldIdV4 : uint32_t
{
    LEVELING_FIELD_ENABLED = 1,
    LEVELING_FIELD_FLAG_ELITES_SPAWNED = 2,
    LEVELING_FIELD_PENDING_MASTERY_XP = 3,
    LEVELING_FIELD_PLANTS = 4,
    LEVELING_FIELD_ZOMBIES = 5,
    LEVELING_FIELD_PROJECTILES = 6,
    LEVELING_FIELD_FUSIONS = 7,             // NEW — sparse list of fused plants
    LEVELING_FIELD_FUSION_PROJECTILES = 8   // NEW — sparse list of fused projectiles
};

static constexpr uint32_t LEVELING_FUSION_RECORD_SIZE = 16U;
static constexpr uint32_t LEVELING_FUSION_PROJ_RECORD_SIZE = 5U;
```

- **Tag `7` (`LEVELING_FIELD_FUSIONS`)** — emitted **only** when at least one live `Plant` has `mFusionType != None`:
  - `u32 count` (`<= DATA_ARRAY_MAX_SIZE`, exact remaining bytes `== count * 16`)
  - Repeated `count` times (little-endian, explicit fixed-width):
    - `u32 plant_id` (4B — `mPlants.DataArrayGetID(aPlant)`)
    - `i32 fusion_type` (4B — validated `1..10`; unknown/out-of-range safely ignored as `None`)
    - `i32 fusion_counter` (4B — clamped `>= 0`)
    - `i32 fusion_damage_accum` (4B — clamped `>= 0`)
  - On load (`ApplyLevelingTagV4`): resolve via `mPlants.DataArrayTryToGet(aPlantId)`, apply fields, and if `fusion_type == SunShield`, ensure `mLaunchRate = 2125` (if `SunPea` / `IronChomper` / `ArmorPea` / `SunShield`, `mBaseMaxHealth` is already persisted in Tag `4`!).
- **Tag `8` (`LEVELING_FIELD_FUSION_PROJECTILES`)** — emitted **only** when at least one live `Projectile` has `mFusionEffect != 0`:
  - `u32 count` (`<= DATA_ARRAY_MAX_SIZE`, exact remaining bytes `== count * 5`)
  - Repeated `count` times:
    - `u32 proj_id` (4B — `mProjectiles.DataArrayGetID(aProj)`)
    - `u8 fusion_effect` (1B — validated `<= 7`; unknown safely ignored as `0`)
- **`ShouldWriteLevelingChunkV4`**: also returns `true` if any `Plant` has `mFusionType != None` or any `Projectile` has `mFusionEffect != 0`.
- **`ResetBoardLevelingState`**: resets `mFusionType = None`, `mFusionCounter = 0`, `mFusionDamageAccum = 0` on all plants and `mFusionEffect = 0` on all projectiles.
- **Backward Compatibility Guarantee**: Loading any older `.v4` save containing only Tags `1..6` (or no chunk `21` at all) succeeds silently with zero fusions.
- **Converter Sync**: Update `scripts/pvzp-v4-converter.py` with `LEVELING_FUSION_RECORD_SIZE = 16`, `LEVELING_FUSION_FIELDS`, `LEVELING_FUSION_PROJ_RECORD_SIZE = 5`, `LEVELING_FUSION_PROJ_FIELDS` (`proj_id: u32`, `fusion_effect: u8`), `field_id == 7` (`"fusions"`), `field_id == 8` (`"fusion_projectiles"`), `known_leveling`, and summary output.

---

## 7. Engineering Impact & Downstream Handoff Table

| Specialist / Area | Files Touched | Exact Scope / Contract |
| :--- | :--- | :--- |
| **`pvz-engine-core`** | `src/Lawn/System/LevelingSystem.h/.cpp` *(or new `PlantFusion.h/.cpp`)* | Add `PlantFusionType`, `ProjectileFusionEffect`, pure bidirectional `FindFusionRecipe(a, b)`, `GetFusionDef(type)` (host, base HP, launch rate, tint, CN/EN names, short tags, summaries), `IsPlantEligibleForFusion()`, bilingual helpers. **Zero** existing `ConstEnums.h` renumbering. |
| **`pvz-board-core`** | `src/Lawn/Board.h/.cpp` | `CanPlantAt` Step A–F precedence (protect fused plants from upgrade overwrite, fusion check before `PLANTING_NEEDS_UPGRADE`); `MouseDownWithPlant` in-place vs reverse-order host promotion + instant catalyst suppression + `+50 XP` + `+35` Mastery XP to **both** parents + tutorial guard + Column-mode loop; draw pulsing cyan-gold Fusion Target Rings & hover/drag Preview Tag; widen/extend `DrawLevelingInspectorCard` for fused plants. |
| **`pvz-combat-plants`** | `src/Lawn/Plant.h/.cpp`, `src/Lawn/Projectile.h/.cpp`, `src/Lawn/CursorObject.cpp` | New `Plant`/`Projectile` fields; `UpdateAbilities` (`SunPea` independent `2800` cs sun timer), `Fire` (`SunPea`/`ArmorPea`/`FrostFlame` alternation/`TwinFrost`/`CherryPea`/`MagmaMelon`/`VampireFume`), `UpdateChomper` (`IronChomper` `2400` cs chew, `25%` heal, `180/240` Garg bite), `DoRowAreaDamage` (`FrostSpike` chill+armor bonus, `VampireFume` `+30%` dmg + lifesteal + `8%` hypno execute), `GetThornsDamageOnBite` (`ArmorPea` `15/s`), `UpdateReanimColor` (persistent tint), `DrawLevelOverlay` (top-left micro-badge); `Projectile`: `DoImpact`/`DoSplashDamage`/`ConvertToFireball`/`ConvertToPea`/`Draw` tinted effects + `ArmorPea` knockback + `SunPea` kill-sun + `CherryPea` `65px` `±1` row splash + `FrostFlameFire` thermal shock without chill strip + `MagmaMelon` `90px` splash/fire; `CursorPreview::Draw` cyan-gold fusion preview tint. |
| **`pvz-combat-zombies`** | `src/Lawn/Zombie.cpp` | Inside `Zombie::EatPlant` (~L7294–L7330): trigger `SunShield` `400`-dmg cumulative `COIN_SMALLSUN` burst (`!HasLevelAwardDropped()`), and pass `ArmorPea` `mFusionDamageAccum` `15/s` thorns cleanly. Confirm `StartMindControlled()` safety exclusions for `VampireFume`. |
| **`pvz-save-demo`** | `src/Lawn/System/SaveGame.cpp`, `scripts/pvzp-v4-converter.py` | Add Tag `7` (`16B`) & Tag `8` (`5B`) inside `SAVE4_CHUNK_LEVELING = 21`; keep Tags `1..6` untouched; update `ResetBoardLevelingState`, `ShouldWriteLevelingChunkV4`, `ApplyLevelingTagV4`; sync Python converter (ensure `u8` field read/write supported!). |
| **`pvz-asset-pipeline`** | Clean-room overlay strings (or inline UTF-8 table in `LevelingSystem.cpp`) | CN/EN fusion banners, preview tags, 10 recipe names/badges/inspector summaries. **Zero** copyrighted binary art/audio needed. |
| **`pvz-ui-widgets`** | *(Optional follow-up)* `AlmanacDialog.cpp` | Not blocking Iteration #2; Inspector Card in `Board.cpp` covers immediate in-match readability. |
| **`pvz-platform-build`** | `CMakeLists.txt` (only if new `.cpp` added) | Clean Windows x64/x86 MSVC (`/utf-8`) build, zero warnings, C++20 strict, GLES2/GL2.1 shader unchanged. |
| **`pvz-mobile-ios-android`** | Phase 2 (on-demand only) | Verify tap-packet → glowing ring discovery flow & safe-area clamping on phone screens; zero hover-only critical actions. |
| **`pvz-test-engineer`** | `tests/test_leveling_v4_parity.py` (+ C++ tests if desired) | Verify Section 8 scenarios below. |
| **`pvz-qa-verifier`** | Read-only audit | Verify clean-room compliance, vanilla upgrade integrity, `.v4` backward compat, `.dmo` v8 determinism, PC visual check. |

---

## 8. Concrete Acceptance & Test Scenarios

1. **Recipe Lookup & Symmetry Unit Tests**:
   - All 10 recipes resolve identically for `(A, B)` and `(B, A)`, returning the exact canonical host `SeedType`, base HP, and launch rate.
   - Multi-ingredient recipes (`FrostFlame`, `CherryPea`, `FrostSpike`, `MagmaMelon`, `VampireFume`) match **both** alternate partners cleanly.
   - Non-matching pairs (e.g., `Peashooter + Peashooter`, `Lily Pad + Sunflower`, `Wall-nut + Tall-nut`) return `PlantFusionType::None`.
2. **Vanilla Upgrade Precedence & Protection**:
   - `Repeater` + `Gatling Pea` → vanilla Gatling Pea upgrade (NOT fusion).
   - `Spikeweed` + `Spikerock` → vanilla Spikerock upgrade; `Snow Pea` + `Spikerock` (on Grass) → `FrostSpike` (host `SEED_SPIKEROCK`); `Spikeweed` + `Snow Pea` (on Lily Pad / Roof) → `PLANTING_NEEDS_GROUND`.
   - `Sunflower` + `Twin Sunflower` → vanilla upgrade; `SunShield` (already fused, host `SEED_SUNFLOWER`) + `Twin Sunflower` → rejected (`PLANTING_NOT_HERE`).
   - `Coffee Bean` wakes sleeping `VampireFume` during Day; `Pumpkin` wraps any fused plant and remains First-Aidable; `Wall-nut` First Aid still heals unfused damaged `Wall-nut`.
   - Tutorial Day 1-1 / 1-2 completes normally without fusion hijacking `CountSunFlowers()`.
   - Reverse-order fusing (`Peashooter` onto `Wall-nut`, `Snow Pea` onto `Torchwood`, `Cherry Bomb` onto `Peashooter`) consumes the held card cleanly (no accidental Cherry Bomb detonation!) and promotes to the canonical host with `+50 XP` + full HP heal + `+35` Mastery XP to **both** parents (50/50 split if Imitater).
3. **Combat & Edge-Case Verification**:
   - `FrostFlame` alternates frost & flame; flame deals `+30%` Thermal Shock against chilled targets **without** stripping `mChilledCounter`.
   - `ArmorPea` deals `15/s` thorns on melee bite (via `mFusionDamageAccum`), knocks back Basic zombies `14px` (clamped `≤ 820px`), and does **NOT** knock back Boss / Gargantuar / Zomboni / Catapult / Bungee / flying / vaulting / tunneling zombies.
   - `SunShield` emits `COIN_SMALLSUN` every `400` bite dmg (not on crush, not after level award drops).
   - `IronChomper` digests in `2400` cs base, heals `25%` max HP on finish, and bites Gargantuar for `180` base (`240` at Lv.5).
   - `CherryPea` + `Torchwood` combines fireball + `65px` `±1` row cherry splash capped at `5` extra targets; `TwinFrost` + `Torchwood` melts to plain Pea & clears `mFusionEffect`.
   - `VampireFume` never hypnotizes Boss / Gargantuar / Zomboni / Catapult / Bungee / flying / underground zombies; lifesteal respects per-volley cap.
   - `Leveling Mode` OFF suppresses all fusion hints, new fusions, and fusion effects; `.dmo` v8 playback remains bit-exact.
4. **`.v4` Persistence & Converter Parity (`tests/test_leveling_v4_parity.py`)**:
   - Legacy `.v4` save with chunk `21` Tags `1..6` only loads with `mFusionType == None` and `mFusionEffect == 0`.
   - Fused `.v4` save emits Tag `7` (`16B/rec`) & Tag `8` (`5B/rec`) sparsely (omitted when zero fusions exist), preserves exact `fusion_type`, `fusion_counter`, `fusion_damage_accum`, `fusion_effect`, and round-trips identically through `scripts/pvzp-v4-converter.py`.
   - Out-of-range/unknown `fusion_type` (`99`) or `fusion_effect` (`255`) degrades safely without crashing or corrupting state.
5. **PC Visual & Discovery Check (`800×600`)**:
   - Picking up `Sunflower` on Day 1-2 immediately illuminates every `Peashooter` with a pulsing cyan-gold Fusion Target Ring.
   - Hovering over a glowing target renders `"可融合 → 阳光射手"` / `"Fuse → Sun Pea"` cleanly within board bounds.
   - Executing fusion plays `FOLEY_PRIZE` + `FOLEY_CHIME`, pops `"融合! 阳光射手"` / `"FUSED! Sun Pea"`, applies persistent reanim tint + top-left micro-badge without overlapping `L2–L5` badge or Combat Stats `HP` pill.
