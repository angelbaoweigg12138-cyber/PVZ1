<!--
Copyright (C) 2026 Zhou Qiankang <wszqkzqk@qq.com>
SPDX-License-Identifier: LGPL-3.0-or-later
-->

# Plant & Zombie Dual-Layer Leveling System — Gameplay Design Document (GDD)

| Metadata | Value |
| :--- | :--- |
| **Document ID** | `GDD-EPIC-001` |
| **Status** | Locked for Phase 1 (Windows PC Implementation) |
| **Classification** | **New Content / Toggleable Feature** (coexists cleanly with vanilla GOTY 1.2.0.1073 `user*.dat` & `.v4` saves; NOT gated by `#ifdef PVZP_DO_FIX_BUGS`) |
| **Baseline** | *Plants vs. Zombies: GOTY 1.2.0.1073* (`100 Hz` tick loop, `800×600` logical board) |
| **Target Phase** | Phase 1: Windows PC first (architecturally cross-platform for Phase 2 Android/iOS) |
| **Author** | `pvz-game-designer` |

---

## 1. Executive Summary

This epic introduces a **dual-layer RPG/roguelike progression system** across Plants and Zombies without breaking vanilla save compatibility, `.dmo` v8 replay determinism, or the classic `800×600` visual clarity:

- **Layer 1 — In-Match Roguelike Leveling (`Lv.1 ~ Lv.5`)**: Every live `Plant` and `Zombie` instance earns XP during a level, scales stats smoothly, and unlocks distinct **Lv.3** and **Lv.5** milestone perks.
- **Layer 2 — Persistent Out-of-Match Mastery (`★0 ~ ★5` per `SeedType`)**: Cross-level mastery XP stored per player profile in a dedicated sidecar file (`userdata/user{mId}.mastery.v1`), keeping vanilla `userdata/user{mId}.dat` **100% binary-untouched**. Single-use / instant plants (`Cherry Bomb`, `Jalapeno`, `Squash`, `Potato Mine`, `Doom-shroom`, `Blover`, `Ice-shroom`, etc.) grow permanently stronger here even though they cannot linger on the lawn for Layer 1 combat.
- **Zombie Leveling — A+B Fusion**:
  - **Part A (Wave/Flag Scaling + Flag Elites)**: Deterministic progression tied to Adventure level, wave index, Flag Waves, and Survival stage.
  - **Part B (Battlefield Devour Evolution)**: Zombies earn XP from chewing plants and evolve immediately on killing a plant (`+1 Lv`, or `+2 Lv` for devouring a `Lv.4~5` plant), strictly **capped at `mBonusLevels <= 2` and total `mLevel <= 5`** so a single defensive breach never snowballs into an unkillable softlock.

### Key Vanilla 1.2.0.1073 Baselines Referenced

| Constant / Entity | Exact Code Value | Source Location |
| :--- | :--- | :--- |
| Tick rate | `100 ticks = 1.0 s` | Engine loop |
| Logical canvas | `BOARD_WIDTH = 800`, `BOARD_HEIGHT = 600` | `src/GameConstants.h` |
| Sun values | `COIN_SMALLSUN = 15`, `COIN_SUN = 25`, `COIN_LARGESUN = 50` | `src/ConstEnums.h` |
| Pea / Snow Pea / Puff / Star / Spike / Kernel | `20` dmg | `gProjectileDefinition` (`src/Lawn/Projectile.cpp`) |
| Cabbage / Fireball / Butter | `40` dmg | `gProjectileDefinition` (`src/Lawn/Projectile.cpp`) |
| Melon / Winter Melon | `80` dmg (`splash = dmg/3`, max total `7×`) | `src/Lawn/Projectile.cpp` (L462–L509) |
| Cob Cannon (`PROJECTILE_COBBIG`) | `300` def (kills via `KillAllZombiesInRadius` / impact) | `src/Lawn/Projectile.cpp` (L51) |
| Standard plant HP | `300` (`Garlic = 400`, `Spikerock = 450`, `Wall-nut / Pumpkin = 4000`, `Tall-nut = 8000`) | `Plant::PlantInitialize` (`src/Lawn/Plant.cpp` L134–L493) |
| Seed refresh tiers | Fast `750`, Slow `3000`, Very Slow `5000` ticks | `gPlantDefs` (`src/Lawn/Plant.cpp` L50–L104) |
| Instant explosion damage | `1800` (`ApplyBurn` -> `TakeDamage(1800, 18U)`) | `Board::KillAllZombiesInRadius` (`src/Lawn/Board.cpp` L9370) / `Zombie::ApplyBurn` (L8668) |
| Zombie bite cadence & dmg | `TICKS_BETWEEN_EATS = 4`, `DAMAGE_PER_EAT = 4` (`100 HP/s`, halved when chilled) | `src/Lawn/Zombie.cpp` (L70–L71, L7091) |
| Zombie base HP tiers | Normal `270` (`200` body + `70` dying), Cone `+370`, Bucket `+1100`, Door `+1100`, Football `+1400` helm, Gargantuar `3000`, Red-eye `6000`, Boss `40000` Adv / `60000` other | `src/Lawn/Zombie.cpp` (L241–L901) |
| Seed enum range | `NUM_SEEDS_IN_CHOOSER = 49` (`0..48`), `NUM_SEED_TYPES = 53` (`0..52`) | `src/ConstEnums.h` |

---

## 2. System Overview, Toggle & Isolation Contract

### 2.1 Runtime Toggle (`mLevelSystemEnabled`)

- Stored in `PlayerInfo::mLevelSystemEnabled` (`bool`, **default `true`** so players immediately experience the epic on PC), persisted in `userdata/user{mId}.mastery.v1` (Section 6.2).
- Toggleable anytime via a new checkbox in `NewOptionsDialog` (`src/Lawn/Widget/NewOptionsDialog.h/.cpp`):
  - New enum ID: `NewOptionsDialog_LevelSystem` (appended after `NewOptionsDialog_HardwareAcceleration`).
  - Label keys: `[OPTIONS_LEVEL_SYSTEM]` (`"Leveling Mode"` / `"等级成长模式"`).
  - Compact layout adjustment inside `NewOptionsDialog::Resize` & `Draw` so all buttons remain comfortably spaced inside `IMAGE_OPTIONS_MENUBACK` (note: shift `mAlmanacButton` / `mRestartButton` / `mBackToMainButton` or place toggle neatly below `Full Screen` with 28 px row spacing, verifying zero overlap in both `mFromGameSelector == true` and `false` states; keep checkbox hit area ≥ `46×32 px` for touch).
- **Live Toggle Semantics**:
  - When toggled **OFF** (`false`): All stat multipliers evaluate to `1.0f`, milestone perks/auras/devour evolution/XP gain/badges/inspector card are cleanly suppressed. Existing instance `mXp`/`mLevel` and profile `mMasteryXp` are **NOT wiped**. Toggling back **ON** resumes cleanly from preserved XP/levels.
  - Because `mPlantMaxHealth`, `mBodyMaxHealth`, `mHelmMaxHealth`, and `mShieldMaxHealth` drive vanilla crack/damage-index thresholds (`GetBodyDamageIndex()`, `GetHelmDamageIndex()`, `AnimateNuts()`), both `Plant` and `Zombie` MUST invoke a pure helper `RefreshStatsForLevelingState()` when toggling or leveling up: preserves HP **ratio** (`std::clamp(round(hp * newMax / oldMax), 1, newMax)` for live entities) and never heals back lost damage on repeated OFF↔ON toggling!
- **Demo (`.dmo` v8) Determinism Contract**:
  - During `.dmo` v8 playback (`gDemo->IsPlaying()` or demo-playback flag, if active), force effective `IsLevelSystemActive()` to **`false`** unless a future demo header tag explicitly records it. All vanilla `.dmo` v8 recordings MUST remain 100% bit-exact and desync-free.
  - All stochastic perks (crits, bonus sun, pierce, Flag Elite rolls) MUST use engine RNG (`Sexy::Rand`), never `std::rand` or `std::random_device`.
- **Compile-Time Discipline**: Keep all leveling formulas/helpers in a clean cohesive header/source module (`src/Lawn/System/LevelingSystem.h/.cpp` or inline helpers) with zero edits to unrelated vanilla paths, avoiding `#ifdef` sprawl in gameplay logic (this is a runtime-toggleable feature, not a bug fix).

### 2.2 `GameMode` & Scene Applicability Matrix

Helper contract: `bool Board::IsLevelSystemActiveForBoard() const` returns `mApp->mPlayerInfo && mApp->mPlayerInfo->mLevelSystemEnabled && !IsDemoPlaying() && <mode rule below>`.

| `GameMode` / Context | Layer 1 In-Match Plant Lv | Layer 1 Zombie Lv (A+B) | Layer 2 Mastery Applied | Layer 2 Mastery Earned | Inspector Card | Notes |
| :--- | :---: | :---: | :---: | :---: | :---: | :--- |
| `GAMEMODE_ADVENTURE` (1-1 to 5-9) | ON | ON | ON | ON | ON | Core experience. |
| `GAMEMODE_CHALLENGE_FINAL_BOSS` (5-10) | ON | **Boss fixed Lv.1**; minions Part A only (no Part B devour) | ON | ON | ON | Protects Zomboss phase machine (`mBossMode`). |
| `GAMEMODE_SURVIVAL_NORMAL_STAGE_1..5` | ON | ON | ON | ON | ON | Scales smoothly across flags. |
| `GAMEMODE_SURVIVAL_HARD_STAGE_1..5` | ON | ON | ON | ON | ON | Flag waves feature `Lv.3~4` elites. |
| `GAMEMODE_SURVIVAL_ENDLESS_STAGE_1..5` | ON | ON | ON | ON | ON | Smoothly reaches `Lv.5` cap. |
| `GAMEMODE_CHALLENGE_WAR_AND_PEAS` / `_2` | ON | ON (Pea/Gatling heads keep Lv) | ON | ON | ON | Zombotany heads deal vanilla pea dmg scaled by Zombie Bite curve. |
| `GAMEMODE_CHALLENGE_WALLNUT_BOWLING` / `_2` | **OFF** | ON (Part A only) | **OFF** | **OFF** | Zombie only | Bowling nuts are projectiles, not persistent turrets. |
| `GAMEMODE_CHALLENGE_SLOT_MACHINE` | ON | ON | ON | ON | ON | Bonus sun/damage applies normally. |
| `GAMEMODE_CHALLENGE_RAINING_SEEDS` | ON | ON | ON | ON | ON | Free plants keep normal XP pacing. |
| `GAMEMODE_CHALLENGE_BEGHOULED` / `_TWIST` | **OFF** | **OFF** | **OFF** | **OFF** | **OFF** | Match-3 swap rules must stay pure. |
| `GAMEMODE_CHALLENGE_INVISIGHOUL` | ON | ON (badge hidden while invisible!) | ON | ON | Plant only | Never leak invisible zombie positions via badges or hover! |
| `GAMEMODE_CHALLENGE_SEEING_STARS` | ON | ON | ON | ON | ON | Starfruit shines here. |
| `GAMEMODE_CHALLENGE_ZOMBIQUARIUM` | **OFF** | **OFF** | **OFF** | **OFF** | **OFF** | Pet aquarium mini-game. |
| `GAMEMODE_CHALLENGE_LITTLE_TROUBLE` | ON | ON | ON | ON | ON | Works naturally. |
| `GAMEMODE_CHALLENGE_PORTAL_COMBAT` | ON | ON | ON | ON | ON | `Projectile::mSourcePlantID` survives portal warps. |
| `GAMEMODE_CHALLENGE_COLUMN` | ON | ON | ON | ON | ON | Full-column planting applies starting Mastery XP to each plant. |
| `GAMEMODE_CHALLENGE_BOBSLED_BONANZA` | ON | ON | ON | ON | ON | Sled followers inherit leader level. |
| `GAMEMODE_CHALLENGE_SPEED` | ON | ON | ON | ON | ON | Speed stacks safely via existing `UpdateAnimSpeed()`. |
| `GAMEMODE_CHALLENGE_WHACK_A_ZOMBIE` | **OFF** | **OFF** | **OFF** | **OFF** | **OFF** | Mallet mini-game; fixed HP keeps one-whack feel. |
| `GAMEMODE_CHALLENGE_LAST_STAND` | ON | ON | ON | ON | ON | Defense starts at Lv.1 (or `Lv.2` at `★5`); no sun XP during setup. |
| `GAMEMODE_CHALLENGE_POGO_PARTY` | ON | ON | ON | ON | ON | Magnet-shroom & Tall-nut shine. |
| `GAMEMODE_CHALLENGE_ART_CHALLENGE_*` | **OFF** | ON (Part A only) | **OFF** | **OFF** | **OFF** | Pure pattern puzzle. |
| `GAMEMODE_CHALLENGE_SUNNY_DAY` / `RESODDED` / `BIG_TIME` / `AIR_RAID` / `HIGH_GRAVITY` / `GRAVE_DANGER` / `SHOVEL` / `STORMY_NIGHT` / `BUNGEE_BLITZ` / `SQUIRREL` / `ICE` | ON | ON | ON | ON | ON | `BIG_TIME` stacks with HP/sun multipliers naturally. (`ICE`/`SQUIRREL` ignore inapplicable parts.) |
| `GAMEMODE_CHALLENGE_ZEN_GARDEN` / `TREE_OF_WISDOM` | **OFF** | **OFF** | **OFF** | **OFF** | **OFF** | Zen Garden plants remain purely cosmetic/economy. |
| `GAMEMODE_SCARY_POTTER_1..9` / `_ENDLESS` | **OFF** | **OFF** | **OFF** | **OFF** | **OFF** | Vasebreaker puzzle balance relies on exact vanilla breakpoints. |
| `GAMEMODE_PUZZLE_I_ZOMBIE_1..9` / `_ENDLESS` | **OFF** | **OFF** | **OFF** | **OFF** | **OFF** | I, Zombie puzzle balance relies on exact vanilla pea/sun math. |
| `GAMEMODE_UPSELL` / `GAMEMODE_INTRO` / `SCENE_MENU` | **OFF** | **OFF** | **OFF** | **OFF** | **OFF** | Title/intro untouched. |
| `AlmanacDialog` preview (`mPlant`/`mZombie`) | **OFF** | **OFF** | **Display `★Y` card** | **OFF** | **OFF** | Shows persistent Mastery stars & bonus summary on plant card. |

---

## 3. Layer 1 — Plant In-Match Leveling (`Lv.1 ~ Lv.5`)

### 3.1 New Runtime Fields (Serialized in `SAVE4_CHUNK_LEVELING = 21`)

- **`Plant`** (`src/Lawn/Plant.h`):
  - `int32_t mLevel` (default `1`, range `1..5`)
  - `int32_t mXp` (total cumulative XP inside current match, default `0`, max `705`)
  - `int32_t mXpDamageAccum` (sub-threshold accumulator so `10` dmg or fractional pass-through never truncates to `0`)
  - `int32_t mXpBarTimer` (ticks remaining to display transient mini XP bar; set to `120` = `1.2s` on XP gain)
  - `int32_t mLevelUpFlashTimer` (ticks remaining for golden level-up flash; set to `18` on level-up)
  - `int32_t mOutOfCombatTicks` (ticks since last zombie bite / `mRecentlyEatenCountdown == 0`, used by defensive `Lv.5` regen)
  - `int32_t mRegenAccum` (sub-integer regen accumulator for `+15 HP/s` = `0.15 HP/tick`)
  - `int32_t mBaseMaxHealth` (vanilla unscaled max HP snapshot before leveling/mastery multipliers, e.g. `300`, `4000`, `8000`, `450`; initialized at end of `PlantInitialize` before applying multipliers!)
  - `int32_t mBaseLaunchRate` (vanilla `aPlantDef.mLaunchRate` snapshot)
- **`Projectile`** (`src/Lawn/Projectile.h`):
  - `PlantID mSourcePlantID` (default `PLANTID_NULL`; set at `Plant::Fire` L4679 and `Plant::StarFruitFire` L930, plus `CobCannon` firing frame in `UpdateCobCannon`)
  - `SeedType mSourceSeedType` (default `SEED_NONE`; fallback for Mastery credit if the shooter was dug up / eaten mid-flight!)
  - `int32_t mSourceLevel` (snapshot `1..5` of firing plant's level, so damage/perk stays consistent even if plant dies mid-flight)
  - `int32_t mSourceMasteryStars` (snapshot `0..5`)
  - `bool mIsCrit` (default `false`; rolled once at spawn/fire for Pea/Shooter `Lv.3` perk — renders golden/bright tint + `1.8×` damage)
  - `int32_t mPierceRemaining` (default `0`; set to `1` on Pea/Shooter `Lv.5` perk roll — prevents hitting the exact same zombie twice via `ZombieID mLastHitZombieID`)
  - `ZombieID mLastHitZombieID` (default `ZOMBIEID_NULL`)

### 3.2 Plant XP Thresholds (Cumulative)

Tuned against vanilla HP (`Basic = 200` body + `70` dying, `Cone = 370 + 200`, `Bucket = 1100 + 200`) so a Peashooter hits **Lv.2 in ~2–3 kills**, **Lv.3 around Flag 1**, and **Lv.5 by Flag 2–3**:

| Level | XP Needed for This Step | Cumulative `mXp` | Expected Pacing (Peashooter) | Expected Pacing (Sunflower) |
| :---: | :---: | :---: | :--- | :--- |
| `Lv.1` | — | `0` | Start of match | Start of match |
| **`Lv.2`** | **`45`** | **`45`** | ~2.5 Basic kills (18 XP/kill) or 1 Conehead (44 XP + 1 hit) | 3 sun drops (~60–70 s) |
| **`Lv.3`** | **`110`** | **`155`** | ~6–8 Basics / 3 Cones (**Flag 1**) | ~10 sun drops (~3.5–4 min, **Flag 1**) |
| **`Lv.4`** | **`210`** | **`365`** | Mid-level wave pressure (Flag 1 -> Flag 2) | Accelerated with `Lv.3` bonus suns |
| **`Lv.5`** | **`340`** | **`705`** | **Flag 2–3** or mid-Survival stage | Late 2–3 flag level / Survival |

> **Pacing sanity check (Peashooter solo vs Basic Zombie)**:
> `200` damage before head drops = `10` XP (1 XP per 20 dmg) + `8 × mZombieValue(1)` kill bonus = **`18 XP`**. `3` kills = `54 XP` → **Lv.2**!
> **Conehead solo**: `570` dmg → `28` XP + `8 × 2` = **`44 XP`**.
> **Buckethead solo**: `1300` dmg → `65` XP + `8 × 4` = **`97 XP`**.

### 3.3 Exact Plant XP Sources & Rules

| Source / Archetype | Exact XP Formula | Implementation Hook | Anti-Exploit / Note |
| :--- | :--- | :--- | :--- |
| **Damage share** (projectiles, Fume, Gloom, Spike, Chomper bite) | `+1 XP` per **`20` actual HP/armor/shield/flying damage** dealt (accumulated in `mXpDamageAccum`; overkill capped to target's remaining HP!). | `Projectile::DoImpact` / `DoSplashDamage`, `Plant::DoRowAreaDamage`, `Plant::UpdateChomper` | Always credit `mSourcePlantID` via `mPlants.DataArrayTryToGet(...)`. If plant is dead, still credit Layer 2 `mPendingMasteryXp[mSourceSeedType]`. |
| **Kill bonus** | **`+8 × gZombieDefs[aZombie->mZombieType].mZombieValue`** to killer `Plant`. | `Zombie::TakeBodyDamage` / `DieNoLoot` / `UpdateChomper` (instant eat) | `Normal=8`, `Cone/Pole/News/Balloon=16`, `Snorkel/Dolphin/Jack/Bungee=24`, `Bucket/Door/Digger/Pogo/Ladder/Yeti=32`, `Dancer=40`, `Football/Zamboni=56`, `Garg/Redeye=80`. Note: `ZOMBIE_IMP` uses **override value `2` (`+16 XP`)** instead of vanilla `mZombieValue = 10` (avoiding cheap Imp XP exploit!). |
| **Torchwood synergy** | When a pea passes through `SEED_TORCHWOOD` (`ConvertToFireball`): Torchwood gains **`+4 XP`**, AND `Projectile::mSourcePlantID` stays original shooter (shooter gets kill credit!). When that fireball hits a zombie, Torchwood gets **`+20%` assist XP** (via `PlantID mTorchwoodPlantID` stored on fireball, optional/lightweight). | `Plant::UpdateTorchwood` (`Plant.cpp` L1378) | `ConvertToPea` (unfreezing Snow Pea) gives Torchwood **`+2 XP`**. |
| **Sun & Coin producers** | `Sunflower`: **`+15 XP`** per sun (`Big Time`: `+30`). `Twin Sunflower`: **`+28 XP`** per cycle (`2×14`). `Sun-shroom`: **`+12 XP`** small / **`+18 XP`** big. `Marigold`: **`+16 XP`** silver / **`+30 XP`** gold. | `Plant::UpdateProductionPlant` (`Plant.cpp` L1005) | Zero XP in `Last Stand` setup phase. |
| **Defensive tanking** (`Wall-nut`, `Tall-nut`, `Pumpkin`, `Garlic` raw bites) | **`+2 XP` per `40` bite damage absorbed** (`5 XP/s` vs 1 zombie). | `Zombie::EatPlant` (`Zombie.cpp` L7106) | Hard rate-cap: **`20 XP/s` max** per plant (`mTankXpThisSecond`) so 10-zombie pileups don't insta-Lv.5. |
| **Garlic redirect** | **`+10 XP`** per zombie triggered into `mYuckyFace = true` (switching lanes). | `Zombie::UpdateYuckyFace` / `EatPlant` | 1s cooldown per plant per zombie? Vanilla `mYuckyFace` already prevents spam. |
| **Umbrella Leaf deflect** | **`+35 XP`** per deflected Basketball or Bungee Zombie. | `Plant::UpdateUmbrella` / `Zombie::BungeeStealTarget` | Triggers regardless of idle/active state. |
| **Lily Pad / Flower Pot pass-through** | Receives **`25%`** of any Layer 1 XP earned by the normal plant sitting on top of it (`aUnderPlant->AddPlantXp(aAmt / 4)` using `mXpDamageAccum` carry for small amounts so 4×`+1` = `+1`). | Inside `Board::AddPlantXp(Plant*, int)` | Keeps pool/roof carrier pads leveling organically alongside their turrets. |
| **Magnet-shroom** | **`+35 XP`** per metallic item stolen (`MagnetShroomAttactItem`). | `Plant::UpdateMagnetShroom` (`Plant.cpp` L2008) | Also awards Mastery XP. |
| **Gold Magnet** | **`+8 XP`** per coin/diamond collected. | `Plant::UpdateGoldMagnetShroom` (`Plant.cpp` L2238) | Capped to active gameplay (`!HasLevelAwardDropped()`). |
| **Plantern** | **`+6 XP`** every `500` ticks (`5 s`) while fog is active (`StageHasFog()`) and not asleep. | `Plant::UpdateAbilities` / `mStateCountdown` | Also radiates `+2 XP` to adjacent plants every `10 s`? Keep simple: Plantern itself only. |
| **Cactus / Cattail air bonus** | **`+10 XP` bonus** when popping a Balloon Zombie's balloon (`LandFlyer`). | `Zombie::LandFlyer` | On top of regular damage/kill XP. |
| **Instant / Ash & One-Shot Plants** | Radiate an **XP burst** to surviving allied plants upon trigger AND directly gain **Layer 2 Mastery XP** (Section 4.3)! | `Plant::DoSpecial` / `DoSquashDamage` / `IceZombies` / `BurnRow` / `BlowAwayFliers` / `UpdateGraveBuster` / `UpdateTanglekelp` / `UpdateCoffeeBean` | Exact burst radius & values below. |

**Instant / One-Shot Plant Ally XP Burst Table**:

| Plant (`SeedType`) | Ally XP Burst Target | XP per Surviving Ally | Mastery XP (Direct to `mPendingMasteryXp`) |
| :--- | :--- | :---: | :--- |
| `SEED_CHERRYBOMB` | `3×3` grid around bomb | `+30` | `45 + 12 × kills` (cap `180`/cast) |
| `SEED_JALAPENO` | Entire same row (`mRow`) | `+25` | `45 + 12 × kills` (cap `180`/cast) |
| `SEED_DOOMSHROOM` | `5×5` grid around blast | `+40` | `55 + 10 × kills` (cap `220`/cast) |
| `SEED_SQUASH` | `3×3` grid around landing cell | `+25` | `40` + (`20` if kill OR `50` if hits Garg/Boss) |
| `SEED_POTATOMINE` | `3×3` grid around blast | `+25` | `35 + 15 × kills` |
| `SEED_ICESHROOM` | All non-sleeping plants on board | `+15` | `40 + 4 × frozenCount` (cap `140`/cast) |
| `SEED_BLOVER` | All plants on board | `+10` (`+18` if flier blown or fog cleared) | `35 + 25 × fliersBlown + (fog ? 20 : 0)` |
| `SEED_HYPNOSHROOM` | `3×3` grid around eaten cell | `+20` | `45` on hypnotize trigger |
| `SEED_GRAVEBUSTER` | `3×3` grid around destroyed grave | `+20` | `40` on grave cleared |
| `SEED_INSTANT_COFFEE` | Target woken mushroom (`+30`!) | `+30` to target | `35` on wake-up |
| `SEED_TANGLEKELP` | `3×3` pool grid around drag | `+20` | `40` on drag kill |

### 3.4 Purple Card Upgrade & Wall-nut First Aid Inheritance

In `Board::MouseDownWithPlant` (`src/Lawn/Board.cpp` L3810–L3858), the base plant(s) call `Die()` **before** `AddPlant()` runs. Capture `(aInheritedXp, aInheritedLevel)` **before** `Die()`, then apply right after `AddPlant(...)` plus a **`+25 XP` Ascension Spark** bonus (clamped to `705` / `Lv.5`), and immediately recompute `mPlantMaxHealth` / `mLaunchRate`!

| New Plant (`SeedType`) | Replaces | XP Inheritance Rule |
| :--- | :--- | :--- |
| `SEED_GATLINGPEA` | `SEED_REPEATER` | `base.mXp + 25` |
| `SEED_TWINSUNFLOWER` | `SEED_SUNFLOWER` | `base.mXp + 25` |
| `SEED_GLOOMSHROOM` | `SEED_FUMESHROOM` | `base.mXp + 25` (also keeps `aIsAwake` / `aWakeUpCounter` as vanilla) |
| `SEED_CATTAIL` | `SEED_LILYPAD` (and `mNormalPlant` if any) | `max(lily.mXp, normal.mXp) + 25` |
| `SEED_WINTERMELON` | `SEED_MELONPULT` | `base.mXp + 25` |
| `SEED_GOLD_MAGNET` | `SEED_MAGNETSHROOM` | `base.mXp + 25` |
| `SEED_SPIKEROCK` | `SEED_SPIKEWEED` | `base.mXp + 25` |
| `SEED_COBCANNON` | `SEED_KERNELPULT` (left) + `SEED_KERNELPULT` (right) | `max(left.mXp, right.mXp) + min(left.mXp, right.mXp) / 4 + 25` |
| **Wall-nut First Aid** (`WALLNUT`, `TALLNUT`, `PUMPKINSHELL`) | Same `SeedType` | `old.mXp` (no `+25` bonus; full HP scaled to new `mPlantMaxHealth`!) |

> Note: If the player's Layer 2 Mastery starting XP for the **new** upgraded plant (`★3..★5`) is higher than the inherited XP, take **`max(inheritedXp, masteryStartXp)`**.

### 3.5 Plant Layer 1 Stat Curve (`Lv.1 ~ Lv.5`)

Applied **multiplicatively** on top of Layer 2 Mastery bonus (`Effective = Base × Layer1Mult × Layer2Mult`):

| Level | Damage Mult | Attack / Production Interval Mult (`mLaunchRate`) | Effective Speed Gain | Max HP Mult (`mPlantMaxHealth`) | Level-Up Instant Heal |
| :---: | :---: | :---: | :---: | :---: | :--- |
| `Lv.1` | `1.00×` | `1.00×` | `+0%` | `1.00×` | — |
| `Lv.2` | `1.12×` | `0.94×` | `+6.4%` | `1.15×` | `+25%` of new max HP + HP delta |
| `Lv.3` | `1.25×` | `0.88×` | `+13.6%` | `1.30×` | `+25%` of new max HP + HP delta (**+ Lv.3 Perk**) |
| `Lv.4` | `1.40×` | `0.82×` | `+22.0%` | `1.50×` | `+25%` of new max HP + HP delta |
| `Lv.5` | `1.60×` | `0.75×` | `+33.3%` | `1.75×` | `+35%` of new max HP + HP delta (**+ Lv.5 Perk**) |

*(Cap instant heal at `mPlantMaxHealth`. For `Spikeweed`/`Spikerock`, `mLaunchRate` isn't used — instead scale `mStateCountdown` in `SpikeweedAttack()` by the interval mult, floored at `50` ticks! For `Chomper`, scale `4000` chew countdown by the interval mult! For `Cob Cannon`, scale `3475` reload countdown in `UpdateCobCannon` by the interval mult! `mPlantHealth` for `Spikerock` scales `450 -> 518 -> 585 -> 675 -> 788`, keeping Gargantuar smash damage proportional to `newMax / 9` instead of flat `50` so leveled Spikerocks actually survive more smashes!)*

### 3.6 Plant Milestone Perks (`Lv.3` & `Lv.5`) — Complete Archetype Coverage

Every plant (`0..48` plus `SEED_LEFTPEATER = 52`) maps cleanly to one archetype:

| Archetype | Member `SeedType`s | `Lv.3` Milestone Perk | `Lv.5` Milestone Perk | Exact Code Hook |
| :--- | :--- | :--- | :--- | :--- |
| **Pea / Straight Shooters** | `PEASHOOTER`, `REPEATER`, `LEFTPEATER`, `THREEPEATER`, `SPLITPEA`, `GATLINGPEA`, `PUFFSHROOM`, `SCAREDYSHROOM`, `SEASHROOM`, `CACTUS`, `STARFRUIT` | **25% Crit** (`1.8×` dmg, golden/bright projectile tint; note: if ignited by Torchwood, keeps `1.8×` on fireball `40 → 72`!) | **35% Pierce** (`mPierceRemaining = 1`; pierces 1 extra zombie in lane, skipping `mLastHitZombieID`) | `Plant::Fire` / `StarFruitFire` rolls `Sexy::Rand(100)`. `Projectile::CheckForCollision` / `DoImpact` decrements `mPierceRemaining` instead of calling `Die()`. |
| **Chill Shooters** | `SNOWPEA`, `WINTERMELON` | **Deep Chill**: `mChilledCounter` extended `+400` ticks (`1000 → 1400`) + **`+25%` bonus damage vs already chilled/frozen zombies** (`Snow Pea 20→25`, `Winter Melon` splash/direct!). | **Frostbite**: **25% chance** on hit to brief-freeze target (`mIceTrapCounter = max(cur, 150)` = `1.5s`, respects `CanBeFrozen()`). *(Snow Pea also gets **35% Pierce**? No — freeze is cleaner & prevents Snow Pea overshadowing Winter Melon!)* | `Projectile::DoImpact` / `DoSplashDamage` (`mSourceSeedType == SEED_SNOWPEA / WINTERMELON`). |
| **Lobbers & Splash** | `CABBAGEPULT`, `KERNELPULT`, `MELONPULT` | **Heavy Toss**: `Cabbage` gains `+25%` crit chance (`1.8×` dmg); `Kernel` butter probability rises `25% → 38%`; `Melon` splash ratio rises `1/3 → 1/2`! | **Cluster Blast**: `Melon` splash radius **`+35%`** (`IsZombieHitBySplash` checks `±1` extra half-tile); `Cabbage` & `Kernel` deal **mini-splash (`40%` dmg, radius `55px`, same row)**! | `Projectile::IsZombieHitBySplash`, `DoSplashDamage`, `UpdateShooter` (butter roll). |
| **Piercing Spray** | `FUMESHROOM`, `GLOOMSHROOM` | **Pressurized Spores**: `+15%` attack range (`mPlantAttackRect.mWidth` +48px for Fume; +18px radius for Gloom). | **Armor Shred**: Spray deals **`+35%` bonus damage vs Shields & Helms** (`mShieldHealth > 0 || mHelmHealth > 0`, bypass already hits body for spray — bonus focuses body burn!). | `Plant::GetPlantAttackRect`, `Plant::DoRowAreaDamage`. |
| **Homing** | `CATTAIL` | **Twin Barbs**: **25% Crit** (`1.8×` dmg) + **+15%** projectile flight speed. | **Volley**: **30% chance** to fire a bonus homing spike immediately. | `Plant::Fire` / `Projectile::UpdateMotion`. |
| **Artillery** | `COBCANNON` | **Rapid Reload**: Cooldown reduced extra **`-15%`** (stacks with level interval mult). | **Mega Cob**: Blast radius **`+35%`** (`115 → 155 px`) & bonus damage `1800 → 2340`. | `Plant::UpdateCobCannon`, `Projectile::DoImpact` (`PROJECTILE_COBBIG`). |
| **Sun & Coin Producers** | `SUNFLOWER`, `TWINSUNFLOWER`, `SUNSHROOM`, `MARIGOLD` | **Golden Harvest**: **25% chance** per cycle to upgrade sun (`SMALLSUN → SUN`, `SUN → LARGESUN (50)`) or drop **1 extra bonus sun** (`Twin`) / **Gold Coin** (`Marigold`). | **Solar Surge**: **+100% chance** to emit an extra `COIN_SMALLSUN` (`15`) every cycle (`Marigold`: 35% chance for extra `COIN_SILVER` / 10% `COIN_GOLD`)! | `Plant::UpdateProductionPlant`. |
| **Defensive Tanks** | `WALLNUT`, `TALLNUT`, `PUMPKINSHELL` | **Thorns**: Deals **`20` damage** (`DAMAGE_BYPASSES_SHIELD`) back to the biting zombie every `100` ticks (`1.0 s`) while being chewed. | **Second Wind (Regen)**: After `3.0 s` (`300` ticks) without being bitten (`mRecentlyEatenCountdown == 0`), regenerates **`+15 HP/sec`** (`+30 HP/sec` for `Tall-nut`!) up to `mPlantMaxHealth`! | `Zombie::EatPlant` (thorn timer via `mZombieAge % 100` or plant tick), `Plant::UpdateAbilities`. |
| **Ground Spikes** | `SPIKEWEED`, `SPIKEROCK` | **Serrated**: Attack deals **`+35%` bonus damage** vs armored zombies (Helms/Shields/Zomboni/Catapult). | **Caltrop Shred**: Slows zombies standing on it by `20%` (`brief 60-tick slow` without extinguishing fire peas!) and `Spikerock` resists **1 extra Gargantuar/Zomboni smash**! | `Plant::DoRowAreaDamage`, `Plant::SpikeRockTakeDamage`. |
| **Chomper** | `CHOMPER` | **Quick Jaw**: Digest timer (`4000`) reduced **`-25%`** (`3000` ticks base × level mult). | **Iron Stomach**: Bite damage vs Gargantuar/Boss rises `40 → 160` AND digest timer reduced extra **`-20%`** (stacks!). | `Plant::UpdateChomper` (`Plant.cpp` L1796, L1821). |
| **Utility / Support** | `TORCHWOOD`, `GARLIC`, `UMBRELLA`, `MAGNETSHROOM`, `GOLD_MAGNET`, `PLANTERN`, `LILYPAD`, `FLOWERPOT` | **Torchwood**: Ignited fireballs deal `+15%` splash dmg. **Garlic**: Stuns zombie `0.5s` on turn. **Umbrella**: Heals self `+10%` on deflect. **Magnet**: Recharge `1500 → 1150` ticks. **Gold Magnet**: Magnet range entire board + `+10%` coin value? No, keep economy clean: faster collect cadence `-25%`. **Plantern**: Clears `+1` extra fog radius column! **Lily/Pot**: Grants plant on top **`+10%` dmg**. | **Torchwood**: **15% chance** ignited pea becomes **Super Fireball** (`2.2×` pea = `44 → 88` dmg!). **Garlic**: `+50%` HP & slows redirected zombie briefly (`mChilledCounter >= 250`). **Umbrella**: Deflected basketball damages enemy zombies? Keep simple: reflects **within `+1` tile extra radius (3×5 -> 3×5+)**. **Magnet**: Can hold **`2` items** concurrently (shorter pull). **Gold Magnet**: `10%` chance to upgrade collected silver→gold coin? (Fun!). **Plantern**: Plants in `3×3` light glow get **`+12%` atk speed**! **Lily/Pot**: Plant on top gains **`+10%` atk speed** + Lily/Pot regens `+10 HP/s`. | Respective `Plant::Update*` methods & `Plant::Fire`. |

*(Instant/one-shot plants `CHERRYBOMB`, `JALAPENO`, `SQUASH`, `POTATOMINE`, `DOOMSHROOM`, `BLOVER`, `ICESHROOM`, `HYPNOSHROOM`, `GRAVEBUSTER`, `INSTANT_COFFEE`, `TANGLEKELP` do NOT live long enough for Layer 1 `Lv.3/5` perks — their permanent progression lives in **Layer 2 Mastery** below!)*

---

## 4. Layer 2 — Out-of-Match Persistent Mastery (`★0 ~ ★5` per `SeedType`)

### 4.1 Mastery XP Thresholds (`mMasteryXp[NUM_SEED_TYPES]`)

Designed so a player **unlocks their very first `★1` on their first 1–2 PC levels**, creating an immediate dopamine loop!

| Star Tier | Cumulative `mMasteryXp` | Effort Estimate | Permanent Base Bonus (Damage / HP / Prod) | In-Match Starting State on Placement |
| :---: | :---: | :--- | :---: | :--- |
| `★0` | `0` | Default | `+0%` | `Lv.1`, `0 XP` |
| **`★1`** | **`150`** | **1–2 levels** (e.g. 1 Peashooter hits Lv.3!) | **`+6%`** | `Lv.1`, `0 XP` |
| **`★2`** | **`500`** | ~3–5 levels | **`+12%`** | `Lv.1`, `0 XP` |
| **`★3`** | **`1200`** | ~8–10 levels | **`+18%`** | **`Lv.1`, `35%` of Lv.2 (`16 XP`)** |
| **`★4`** | **`2500`** | ~15–20 levels / Survival | **`+24%`** | **`Lv.1`, `65%` of Lv.2 (`29 XP`)** |
| **`★5`** | **`4500`** | Veteran / Endless mastery | **`+30%`** | **Starts directly at `Lv.2` (`45 XP`)!** |

*(For `SEED_IMITATER` (`48`): awards **50% XP to copied `SeedType` + 50% XP to `SEED_IMITATER`**. In-match, an Imitater-cloned plant inherits `max(masteryStars(copiedSeed), masteryStars(SEED_IMITATER))`!)*

### 4.2 Commit & Anti-Farm Rules

- During a level, Layer 1 XP gained by each plant accumulates into `Board::mPendingMasteryXp[NUM_SEED_TYPES]` (`int32_t`, serialized in `SAVE4_CHUNK_LEVELING`).
- Per-`SeedType` cap per level/stage: **`300 XP`** (prevents infinite stall farming in a single level; resets cleanly between Survival stages on `InitSurvivalStage()` after committing!).
- **Commit policy**:
  - **Level Won** (`Board::FadeOutLevel()` / Survival stage clear): **`100%`** of `mPendingMasteryXp` added to `PlayerInfo::mMasteryXp`, saved immediately to `userdata/user{mId}.mastery.v1`, then zeroed.
  - **Defeat / Restart / Quit-to-Menu**: **`50%`** committed (rounded up, capped at `150` per `SeedType`), saved immediately, then zeroed. (Note: **Continue / Save-and-Exit** does NOT commit — it persists `mPendingMasteryXp` inside `SAVE4_CHUNK_LEVELING` so no progress is lost or duplicated!)
- Hard clamp: `mMasteryXp[i]` clamped to `[0, 4500]` (or allow display counter beyond 4500 with `★5 MAX`).

### 4.3 Dedicated Permanent Buffs for Instant / One-Shot Plants

Every single-use plant grows permanently stronger via `SeedPacket::WasPlanted()` (`Plant::GetRefreshTime` scaled by Mastery!), `Plant::DoSpecial()`, and related hooks:

| Instant / One-Shot Plant | Recharge Reduction per `★` (`★5`) | Special Permanent Mastery Effect (`★1 → ★5`) |
| :--- | :---: | :--- |
| **`SEED_CHERRYBOMB`** | `-6%` (`5000 → 3500` cs) | Blast damage `+10%`/★ (`1800 → 2700`), radius `+4%`/★ (`115 → 138 px`) |
| **`SEED_JALAPENO`** | `-6%` (`5000 → 3500` cs) | Row burn damage `+10%`/★ (`1800 → 2700`), bonus fire lingering ticks `+15%`/★ |
| **`SEED_DOOMSHROOM`** | `-6%` (`5000 → 3500` cs) | Blast damage `+10%`/★ (`1800 → 2700`), radius `+3%`/★ (`250 → 288 px`), **crater duration `-8%`/★** (`18000 → 10800` cs!) |
| **`SEED_SQUASH`** | `-6%` (`3000 → 2100` cs) | Slam damage `+12%`/★ (`1800 → 2880`), detect range `+5%`/★ |
| **`SEED_POTATOMINE`** | `-6%` (`3000 → 2100` cs) | **Arming time `-10%`/★** (`1500 → 750` cs!), blast damage `+10%`/★ (`1800 → 2700`), blast radius `+4%`/★ |
| **`SEED_ICESHROOM`** | `-6%` (`5000 → 3500` cs) | Freeze duration `+12%`/★ (`400–600 → 640–960` cs), chill duration `+10%`/★, freeze impact dmg `20 + 12×★` |
| **`SEED_BLOVER`** | `-6%` (`750 → 525` cs) | Fog blown away duration `+15%`/★ (`4000 → 7000` cs!), pushes **grounded zombies** back `10×★ px` on blow! |
| **`SEED_HYPNOSHROOM`** | `-6%` (`3000 → 2100` cs) | Hypnotized zombie gains **`+10%`/★ HP** & **`+1 Lv` at `★3+`** (capped `Lv.5`)! |
| **`SEED_GRAVEBUSTER`** | `-6%` (`750 → 525` cs) | Grave eating time `-10%`/★ (`400 → 200` cs), drops extra `COIN_SILVER` at `★3+` (`50%` chance) / guaranteed `★5`! |
| **`SEED_INSTANT_COFFEE`** | `-6%` (`750 → 525` cs) | Woken mushroom gains `+30` XP (`+15×★` extra at `★1..★5`) & `+10%` temp atk speed for `15s`! |
| **`SEED_TANGLEKELP`** | `-6%` (`3000 → 2100` cs) | Drag countdown `-10%`/★, splash damage `200×★` to adjacent submerged/pool zombies! |

> **Design Highlight**: At `★0`, a `Lv.5` Buckethead (`2600 HP`) barely survives a `1800`-dmg Cherry Bomb — creating dramatic "elite boss" moments! At `★5`, a mastered Cherry Bomb (`2700 dmg`) cleanly obliterates it in one blast, making **Layer 2 Mastery feel genuinely transformative**!

---

## 5. Layer 1 — Zombie Leveling (`Lv.1 ~ Lv.5`, A+B Fusion)

### 5.1 New Runtime Fields (Serialized in `SAVE4_CHUNK_LEVELING = 21`)

- **`Zombie`** (`src/Lawn/Zombie.h`):
  - `int32_t mLevel` (default `1`, range `1..5`)
  - `int32_t mBaseSpawnLevel` (level assigned at spawn by Part A; `mLevel = clamp(mBaseSpawnLevel + mBonusLevels, 1, 5)`)
  - `int32_t mBonusLevels` (from Part B battlefield devouring; **STRICTLY `0 <= mBonusLevels <= 2`**!)
  - `int32_t mDevourXp` (chewing XP toward next devour evolution, threshold `45`)
  - `int32_t mDevourDamageAccum` (accumulates `EatPlant` damage dealt; every `20` dmg → `+1 mDevourXp`)
  - `int32_t mEatDamageAccum` (hundredths accumulator for exact fractional bite damage scaling!)
  - `int32_t mVampiricDamageAccum` (accumulates damage dealt while eating for `Lv.3` Vampiric Bite!)
  - `int32_t mEnrageTimer` (ticks remaining for `Lv.3` Helm-Break Enrage, set to `300` = `3.0s`)
  - `int32_t mFrenzyTimer` (ticks remaining for `Lv.5` Overlord Death Aura Frenzy, set to `400` = `4.0s`)
  - `int32_t mLevelUpFlashTimer` (ticks remaining for crimson evolution flash, set to `20`)
  - `bool mOverlordDeathTriggered` (guards `Lv.5` death aura so it fires **at most once**!)
  - `bool mIsEliteLeader` (true if promoted by Part A Flag Elite roll; subtle diamond/crown pip on badge)
  - `int32_t mBaseBodyMaxHealth`, `mBaseHelmMaxHealth`, `mBaseShieldMaxHealth`, `mBaseFlyingMaxHealth` (vanilla unscaled snapshots captured right after `ZombieInitialize` line 894!)

### 5.2 Part A — Deterministic Wave/Flag Base Level + Flag Elites

Hook: End of `Board::AddZombieInRow` (`src/Lawn/Board.cpp` L2635) right after `aZombie->ZombieInitialize(...)` (skip when `theFromWave < 0` such as `ZOMBIE_WAVE_CUTSCENE`, `ZOMBIE_WAVE_UI`, `ZOMBIE_WAVE_WINNER`, `ZOMBIE_WAVE_DEBUG`, or when `theZombieType == ZOMBIE_BOSS`).

1. **Compute Base Level (`aBaseLv`)**:
   - **Adventure** (`mApp->IsAdventureMode()`):
     - Area `1` (`mLevel 1..10`): `aBaseLv = 1`.
     - Area `2` (`mLevel 11..20`): `aBaseLv = (theFromWave >= mNumWaves / 2 && mLevel >= 16) ? 2 : 1`.
     - Area `3` (`mLevel 21..30`): `aBaseLv = (theFromWave >= mNumWaves * 2 / 3) ? 2 : 1`.
     - Area `4` (`mLevel 31..40`): `aBaseLv = (theFromWave >= mNumWaves / 2) ? 2 : 1` (plus `Lv.3` on final flag wave if `mLevel >= 36`).
     - Area `5` (`mLevel 41..49`): `aBaseLv = (theFromWave >= mNumWaves * 2 / 3) ? 3 : 2`.
   - **Survival Normal**: `aBaseLv = 1 + (mChallenge->mSurvivalStage >= 2 ? 1 : 0) + (mChallenge->mSurvivalStage >= 4 ? 1 : 0)` (`1 → 3`).
   - **Survival Hard**: `aBaseLv = 2 + (mChallenge->mSurvivalStage >= 4 ? 1 : 0) + (mChallenge->mSurvivalStage >= 8 ? 1 : 0)` (`2 → 4`).
   - **Survival Endless**: `aBaseLv = std::clamp(1 + mChallenge->mSurvivalStage / 3 + (IsFlagWave(theFromWave) ? 1 : 0), 1, 5)`.
   - **Other enabled mini-games**: `aBaseLv = (theFromWave >= mNumWaves * 2 / 3) ? 2 : 1`.
2. **Flag Wave Elite Leaders**:
   - When `IsFlagWave(theFromWave)` is `true` (note: `Board::SpawnZombieWave()` passes 0-indexed `mCurrentWave` *before* incrementing it; `IsFlagWave(theWaveNumber)` checks flag waves):
     - Track `int32_t mFlagElitesSpawnedForWave` / `mFlagWaveEliteTracker` on `Board`.
     - Guarantee **1 Elite Leader** in Adventure 1-1..1-10 (`mLevel 1..10`, `ZOMBIE_FLAG` preferred in 1-1 so the player sees an immediate `Lv.2` leader on PC without risk!), and **2 Elite Leaders** in `mLevel >= 11` / Survival / Endless!
     - Elite promotion: `aEliteBonus = (mLevel >= 31 || IsEndlessSurvival) ? 2 : 1`; `aBaseLv = std::min(5, aBaseLv + aEliteBonus)`, `mIsEliteLeader = true`!
   - Non-flag late-wave skirmisher roll (Adventure `mLevel >= 10` or Survival): `12%` chance (`Sexy::Rand(100) < 12`) to bump `+1 Lv` (max `4` in Adventure, `5` in Endless).
3. **Final clamp**: `mBaseSpawnLevel = std::clamp(aBaseLv, 1, 5)`, `mBonusLevels = 0`, `mLevel = mBaseSpawnLevel`. Apply `RefreshStatsForLevelingState(true)`.

### 5.3 Part B — Battlefield Devour Evolution

Hook: `Zombie::EatPlant(Plant* thePlant)` (`src/Lawn/Zombie.cpp` L7106), strictly when `IsLevelSystemActiveForBoard()`, `!mMindControlled`, `mZombieType != ZOMBIE_BOSS`, and `mBonusLevels < 2 && mLevel < 5`:

- **Chewing XP**: Track actual damage dealt to `thePlant->mPlantHealth` (`aActualDmg`). Add to `mDevourDamageAccum`. Every `20` damage = **`+1 mDevourXp`** (`5 XP/s`). At `mDevourXp >= 45` (`9 s` chewing a Wall-nut/Tall-nut): `mDevourXp -= 45`, trigger **`EvolveZombie(+1)`**!
- **Plant Kill Instant Evolution**: When `thePlant->mPlantHealth <= 0` (excluding `SEED_LILYPAD`/`SEED_FLOWERPOT` alone? Allow even normal plants — exclude only non-defensive triggers like Blover/Ice-shroom already calling `DoSpecial()`!):
  - If `thePlant->mLevel >= 4`: trigger **`EvolveZombie(+2)`** (still strictly clamped by `mBonusLevels <= 2` and `mLevel <= 5`!).
  - Else: trigger **`EvolveZombie(+1)`**.
- **On `EvolveZombie(int theDelta)`**:
  - `int aAllowed = std::min({ theDelta, 2 - mBonusLevels, 5 - mLevel });`
  - If `aAllowed <= 0`, return.
  - Increment `mBonusLevels += aAllowed`, `mLevel += aAllowed`.
  - Rescale max HP tiers (`RefreshStatsForLevelingState(true)` — keeps existing damage ratio) AND grant **evolution heal surge**: `+20%` of new `mBodyMaxHealth` to `mBodyHealth` (clamped to `mBodyMaxHealth`), and `+15%` of `mHelmMaxHealth`/`mShieldMaxHealth` if still intact (`> 0`).
  - Set `mLevelUpFlashTimer = 20`, spawn floating text `"进化!"` / `"EVO!"` (`Color(255, 85, 85)`), and play `PlayFoleyPitch(FoleyType::FOLEY_LOW_GROAN, 1.2f)`.

### 5.4 Zombie Stat Curve & Math Balance Check (`Lv.1 ~ Lv.5`)

| Level | HP & Armor Mult (`Body`, `Helm`, `Shield`, `Flying`) | Bite Damage Mult (`DAMAGE_PER_EAT`) | Walk Speed Mult | Normal Zombie Total HP (`270` base) | Conehead (`370+270`) | Buckethead (`1100+270`) |
| :---: | :---: | :---: | :---: | :---: | :---: | :---: |
| `Lv.1` | `1.00×` | `1.00×` (`100 HP/s`) | `+0%` (`1.00×`) | `270` | `640` | `1370` |
| `Lv.2` | `1.18×` | `1.10×` (`110 HP/s`) | `+4%` (`1.04×`) | `319` | `755` | `1617` |
| **`Lv.3`** | **`1.38×`** | **`1.22×`** (`122 HP/s`) | **`+8%`** (`1.08×`) | `373` | `883` | `1891` |
| `Lv.4` | `1.65×` | `1.35×` (`135 HP/s`) | `+12%` (`1.12×`) | `446` | `1056` | `2261` |
| **`Lv.5`** | **`2.00×`** | **`1.50×`** (`150 HP/s`) | **`+15%`** (`1.15×`) | `540` | `1280` | `2740` |

> **Ecosystem Balance Verification**:
> - Walk speed caps at **`+15%`**, keeping classic rhythm, lobber lead-X (`ZombieTargetLeadX`), and Roof arcs 100% accurate.
> - `Lv.5` Plant (`1.60×` dmg / `0.75×` interval = **`2.13×` base DPS**, ~`2.4–2.6×` with crits/pierce) beats a `Lv.5` Zombie (`2.00×` HP) cleanly and heroically — matching Layer 1 symmetry!
> - Bite damage uses `mEatDamageAccum` in hundredths of `DAMAGE_PER_EAT` (`100 / 110 / 122 / 135 / 150`) so `int aDmg = aTotal / 100; mEatDamageAccum = aTotal % 100;` guarantees exact, deterministic DPS with zero rounding drift!
> - Note on `mBodyHealth = 270`: Scale `mBodyHealth` & `mBodyMaxHealth` together (and scale the headless-dying threshold proportionally or let `DropHead` trigger cleanly at `mBodyHealth <= mBodyMaxHealth * 70 / 270`? Vanilla checks `< 70` — keeping `DropHead` at vanilla `< 70` is safest and means higher levels stay headed longer!).

### 5.5 Zombie Milestone Perks (`Lv.3` & `Lv.5`)

- **`Lv.3` Perk — Vampiric Bite + Enraged (Helm Break)**:
  - **Vampiric Bite**: Every `20` damage dealt in `EatPlant` / `EatZombie` heals **`+1 HP` (`5%` lifesteal = `~5–7.5 HP/s`)** to `mBodyHealth` (if `< mBodyMaxHealth`), else `mHelmHealth` (if `> 0` and `< mHelmMaxHealth`).
    - *Math Check (No Unkillable Stalemate!)*: A **Lv.1 Peashooter** deals `20 / 1.5s = 13.3 HP/s`. Vampiric Bite heals only `6.1 HP/s` at `Lv.3` (`7.5 HP/s` at `Lv.5`, halved to `3.0–3.7 HP/s` when chilled!). Thus **even a single Lv.1 Peashooter always out-damages Vampiric Bite**, while an undefended tank slowly feeds a dangerous zombie.
  - **Enraged**: When `Zombie::DropHelm()` triggers on a `Lv.3+` zombie (`mHelmType != HELMTYPE_NONE`), sets `mEnrageTimer = 300` (`3.0 s`): **`+25%` walk & eat speed** + subtle crimson flicker. Does not stack infinitely (refreshes timer to `300`).
- **`Lv.5` Perk — Overlord Aura**:
  - Live `Lv.5` zombie displays a pulsing crimson ring on the ground beneath its feet (`DrawShadow()`, shifted to **violet `#B450FF`** if `mMindControlled`!).
  - **On Death** (`Zombie::PlayDeathAnim` / `DieNoLoot`, guarded by `if (!mOverlordDeathTriggered && mLevel >= 5)`): sets `mOverlordDeathTriggered = true`, grants all non-dead, non-dying, non-Boss zombies with matching `mMindControlled` flag within `|mRow - aOther->mRow| <= 1` and `abs(mPosX - aOther->mPosX) <= 140` a **`4.0 s` (`400` ticks) Frenzy Buff** (`mFrenzyTimer = 400`): **`+20%` walk & eat speed, `+20%` bite damage**, subtle red tint!

### 5.6 Zombie Edge-Case Matrix

| Zombie / Condition | Exact Behavior |
| :--- | :--- |
| **Hypnotized (`StartMindControlled`)** | Keeps `mLevel`, `mBonusLevels`, `mDevourXp`, perks, and `Lv.5` Overlord Aura (ring shifts **crimson → violet** so team is unmistakable). Can devour-evolve while eating enemy zombies (`EatZombie`) under same `+2` cap. |
| **Bobsled Team (`ZOMBIE_BOBSLED`)** | The 3 follower zombies spawned in `Board::AddZombieInRow` inherit the leader's `mBaseSpawnLevel` (`mIsEliteLeader` leader only). |
| **Dancing Zombie (`SummonBackupDancer`)** | Each summoned Backup Dancer inherits `std::max(1, aDancer->mLevel - 1)` (does not inherit `mIsEliteLeader`). |
| **Gargantuar & Red-eye Gargantuar** | Scales `3000` / `6000` base HP normally (up to `6000` / `12000` at `Lv.5`!). **Thrown Imp** (`UpdateZombieGargantuar` L2166) inherits `std::max(1, aGarg->mLevel - 1)`. Smash still respects `Spikerock` multi-hit rule. |
| **Dr. Zomboss (`ZOMBIE_BOSS`)** | **Fixed `Lv.1`**, immune to Part A, Part B devour evolution, Enrage, Overlord Aura, speed boost, and Vampiric Bite — guarantees `mBossMode` phase machine never breaks. |
| **Bungee Zombie (`ZOMBIE_BUNGEE`)** | Gets Part A level (scales HP during hang); immune to Part B devour evolution; badge hidden until descending (`mAltitude < 300`). |
| **Digger Zombie (`ZOMBIE_DIGGER`)** | Keeps level underground; immune to Part B while tunneling; badge hidden while underground! Evolves normally if eating plants behind defense. |
| **Jack-in-the-Box (`ZOMBIE_JACK_IN_THE_BOX`)** | Scales HP/speed only; explosion radius stays vanilla (`90px` plants / `115px` zombies) to prevent unfair off-screen wipes. |
| **Zomboni & Catapult** | Scales HP/speed; **`DAMAGE_SPIKE` (`1800`)** still pops tires and destroys them as vanilla (plus Spikeweed/Spikerock level/mastery multiplier!). |
| **Balloon Zombie (`ZOMBIE_BALLOON`)** | `mFlyingHealth` (`20`) scales with HP curve (up to `40` at `Lv.5`); Blover still **always blows away** regardless of level! |
| **Lawnmower (`MowDown`)** | **Always 100% instant-kills** regardless of zombie level (non-negotiable PvZ invariant). |
| **Invisighoul (`GAMEMODE_CHALLENGE_INVISIGHOUL`)** | Never draw overhead badge, `Lv.5` ring, floating `EVO!` text, or inspector card on invisible zombies! |
| **Chomper / Tangle Kelp** | Still instant-eats/drags any non-Gargantuar/non-Boss zombie regardless of level! |
| **Almanac / Cutscene zombies** | `mFromWave < 0` → forced `Lv.1`, no badge, no aura. |

---

## 6. Persistence & Serialization Specs (Zero Vanilla Breakage)

### 6.1 In-Level Save `.v4` (`SAVE4_CHUNK_LEVELING = 21`)

Do **NOT** modify positional tails `SyncPlantTailPortable`, `SyncZombieTailPortable`, or `SyncProjectileTailPortable` (preserves 100% compatibility with existing `.v4` saves!). Instead add **one new optional chunk ID** in `src/Lawn/System/SaveGame.cpp`:

- **`SAVE4_CHUNK_LEVELING = 21`** (version `1U`, explicit LE32/LE8/LE-float fields):
  - `uint32_t aBoardFields`: `mFlagWaveEliteTracker`, `mFlagElitesSpawnedForWave`, `int32_t mPendingMasteryXp[NUM_SEED_TYPES]` (`53` entries, written with count prefix so future enum expansion stays safe!).
  - `uint32_t aPlantCount` × `{ uint32_t PlantID, int32_t mLevel, mXp, mXpDamageAccum, mXpBarTimer, mLevelUpFlashTimer, mOutOfCombatTicks, mRegenAccum, mBaseMaxHealth, mBaseLaunchRate }`.
  - `uint32_t aZombieCount` × `{ uint32_t ZombieID, int32_t mLevel, mBaseSpawnLevel, mBonusLevels, mDevourXp, mDevourDamageAccum, mEatDamageAccum, mVampiricDamageAccum, mEnrageTimer, mFrenzyTimer, mLevelUpFlashTimer, uint8_t mOverlordDeathTriggered, uint8_t mIsEliteLeader, int32_t mBaseBodyMaxHealth, mBaseHelmMaxHealth, mBaseShieldMaxHealth, mBaseFlyingMaxHealth }`.
  - `uint32_t aProjectileCount` × `{ uint32_t ProjectileID, uint32_t mSourcePlantID, int32_t mSourceSeedType, mSourceLevel, mSourceMasteryStars, uint8_t mIsCrit, int32_t mPierceRemaining, uint32_t mLastHitZombieID }`.
- **Backward Compatibility**: Older `.v4` saves lacking chunk `21` simply leave all entities at safe defaults (`Lv.1`, `0 XP`, `PLANTID_NULL`, `mBase* = current max`).
- **Tooling Sync**: Update `scripts/pvzp-v4-converter.py` in lockstep for chunk `21`.

### 6.2 Profile Sidecar File (`userdata/user{mId}.mastery.v1`)

Vanilla `userdata/user{mId}.dat` (`gUserVersion = 12`) is **NOT modified at all**!

| Offset | Size | Type (LE) | Field | Default if Missing |
| :---: | :---: | :--- | :--- | :--- |
| `0x00` | `8` | `char[8]` | Magic `"PVZP_MS1"` | — |
| `0x08` | `4` | `uint32_t` | Format version (`1U`) | — |
| `0x0C` | `1` | `uint8_t` | `mLevelSystemEnabled` (`0`/`1`) | `1` (`true`) |
| `0x0D` | `3` | `uint8_t[3]` | Reserved padding (`0`) | `0` |
| `0x10` | `4` | `uint32_t` | `aSeedCount` (`NUM_SEED_TYPES = 53`) | `53` |
| `0x14` | `4×N` | `int32_t[N]` | `mMasteryXp[0..N-1]` | all `0` |
| `end-4` | `4` | `uint32_t` | `CRC32` (zlib) over `[0x00 .. end-4)` | verified on load |

- Hook `PlayerInfo::LoadDetails()` → `LoadMasterySidecar()` (falls back gracefully to defaults if absent or corrupt; logs warning).
- Hook `PlayerInfo::SaveDetails()` → `SaveMasterySidecar()` (atomic via `gSexyAppBase->WriteBytesToFile`).
- Hook `PlayerInfo::DeleteUserFiles()` → also `EraseFile` `userdata/user{mId}.mastery.v1`.
- Hook `PlayerInfo::Reset()` → resets `mLevelSystemEnabled = true`, zeroes `mMasteryXp`.

---

## 7. Visual, Audio & Touch UX Spec (`800×600` + Future Mobile)

**Zero copyrighted art required**: 100% rendered via `Graphics::FillRect`, outlined rects/ellipses (via existing `GLRenderer` primitives), and existing UTF-8 safe `PvzpDrawString` (`FONT_PICO129`, `FONT_BRIANNETOD12`, `FONT_CONTINUUMBOLD14`).

### 7.1 Color Palette & Visual Hierarchy

| Tier | Badge Fill RGB | Border / Text RGB | Visual Readability Rule |
| :---: | :--- | :--- | :--- |
| `Lv.2` | Bronze `rgba(140, 88, 42, 225)` | `#F5CFA0` | Compact, low noise |
| `Lv.3` | Silver `rgba(92, 108, 128, 235)` | `#EBF4FF` | Crisp steel glow |
| `Lv.4` | Gold `rgba(198, 146, 22, 240)` | `#FFF7B8` | Rich golden sheen |
| `Lv.5` | Purple-Gold `rgba(128, 44, 180, 245)` | `#FFE678` | Pulsing border alpha `180..255` + ground aura (zombies) |
| Elite Pip | Diamond dot `#FF5555` | — | Only on Part A Flag Elite Leaders |

### 7.2 In-World Overlays (Non-Cluttered `800×600`)

- **Plant Overlay** (drawn in `Board::DrawGameObjects` pass or right after `Plant::Draw` — keep above pumpkin rim, below flying projectiles):
  - Hide `Lv.1` badge when `mLevel == 1 && mMasteryStars == 0` (clean lawn!).
  - If `mLevel >= 2`: compact bottom-right pill (`24×12 px`, rounded look via 1px inset corners) showing `Lv2`..`Lv5` (`FONT_PICO129`).
  - If `mMasteryStars >= 1`: tiny gold star pip (`★1`..`★5` or 1–5 `3px` gold dots along top-left rim) when hovering/idle so lawn stays uncluttered!
  - **Transient Mini XP Bar**: Only shown for **`120` ticks (`1.2 s`)** after gaining XP (`mXpBarTimer > 0`), fading alpha in the last `30` ticks! Drawn directly beneath the plant (`36×4 px`, dark translucent bg `#00000090`, green-gold fill `#7CF264` -> `#FFD24C`).
  - **Level-Up Flash**: `18`-tick golden additive/tint pulse on plant reanim (`mLevelUpFlashTimer`).
- **Zombie Overlay**:
  - **Hidden when `mLevel == 1`** (except in Inspector Card).
  - When `mLevel >= 2`: compact overhead pill (`28×12 px`, centered above `GetZombieRect()`, clamped inside `[4, 796] × [4, 596]`, hidden for underground digger / high-altitude bungee / invisible Invisighoul!).
  - **`Lv.5` Overlord Aura Ring**: Drawn in `Zombie::DrawShadow(g)` — pulsing horizontal ellipse (`~54×18 px`, `3px` stroke feel via layered thin ellipses or triangle-fan ring) in crimson `rgba(220, 40, 60, 110..190)` (or violet `rgba(180, 80, 255, 110..190)` when `mMindControlled`!).
  - **Enraged / Frenzy indicator**: Subtle red tint blend (`Color(255, 180, 180)`) while `mEnrageTimer > 0` or `mFrenzyTimer > 0`.
- **Floating Event Text (`Board::mFloatingTexts`, capped at `MAX_FLOATING_TEXTS = 64`)**:
  - Struct: `{ float mX, mY; int32_t mLife, mMaxLife; Color mColor; std::string mText; }` (transient visual only, NOT required in `.v4` saves).
  - Plant level-up: `"LV↑"` / `"Lv.X"` (`#FFE66D`, rises `28 px` over `85` ticks, fades last `30` ticks).
  - Zombie evolution: `"进化!"` (CN) / `"EVO!"` (EN) (`#FF5555`).
  - Optional crit marker on `Lv.3` crit impact: tiny floating `✦` or golden hit tint (keep text count low so Gatling Pea never floods!).
- **SeedBank / SeedChooser / Almanac Mastery Display**:
  - **`DrawSeedPacket`** (`src/Lawn/SeedPacket.cpp`): if `mLevelSystemEnabled && masteryStars >= 1`, render a crisp micro-badge `★Y` (`FONT_PICO129`, gold `#FFD84D` with dark shadow) at top-right corner of the `50×70` packet (avoids overlapping sun cost at bottom!).
  - **`AlmanacDialog::DrawPlants`** (`src/Lawn/Widget/AlmanacDialog.cpp` L274): beneath plant name / above description (or sleek strip at bottom of preview box around `y=260..274`), show `★★★★★ Mastery (2450/4500) · +24%` (localized CN/EN) and list the unlocked permanent buff for Instant plants!

### 7.3 Audio Spec (Existing `PvzpFoley` — Zero New Audio Files Required)

| Event | `FoleyType` | Pitch | Throttling |
| :--- | :--- | :--- | :--- |
| Plant `LV↑` (Lv.2, Lv.4) | `FOLEY_CHIME` | `1.0f + 0.08f × (lv - 2)` | Max 1 per `15` ticks (`FoleyFlags` safe) |
| Plant Perk Unlock (`Lv.3`, `Lv.5`) | `FOLEY_PRIZE` | `1.0f` (`1.15f` at `Lv.5`) | Max 1 per `25` ticks |
| Zombie `进化!` (`EVO!`) | `FOLEY_LOW_GROAN` | `1.20f` | Max 1 per `20` ticks |
| Crit / Pierce impact | *Visual only* | — | Prevents audio fatigue on Gatling/Gloom! |

### 7.4 Hover (PC) & Tap-to-Inspect (Touch-Ready) Mini Card

- **Trigger**:
  - **PC Hover**: When `mCursorObject->mCursorType == CURSOR_TYPE_NORMAL`, `!mPaused`, no blocking dialogs, and `MouseHitTest` finds a live `Plant` or visible `Zombie` (preferring top normal plant over Lily Pad/Pot? Show top plant + tiny `(Pad Lv.X)` note if carrier exists!).
  - **Touch / Click (Empty Hand)**: Tapping/clicking a `Plant` or `Zombie` with `CURSOR_TYPE_NORMAL` **pins** the inspector card for **`400` ticks (`4.0 s`)** (or dismisses on tapping empty grass / picking up a seed card / firing Cob Cannon!). Note: Cob Cannon ready click takes priority (`MouseDown` must fire Cob Cannon, not open inspector!).
- **Card Layout** (`176×84 px` dark translucent slate `rgba(22, 26, 38, 228)` with tier-colored `1px` border):
  - **Line 1**: Entity Name + `Lv.X` pill + `★Y` (if plant)
  - **Line 2**: Mini XP bar (`cur / next` or `MAX`) — for Zombie, shows Devour XP (`mDevourXp/45`) & `EVO +k/2` (or `BASE` if `mBonusLevels == 0`).
  - **Line 3**: Active multipliers (`DMG +25% · SPD +14% · HP +30%` for Plant; `HP +38% · DMG +22% · SPD +8%` for Zombie).
  - **Line 4**: Active perk tag(s) or next unlock (`Lv.3: 25% 暴击 1.8x` / `Lv.5: 35% 穿透`, localized!).
- **Auto-Clamping**: Positioned slightly above-right of entity (`+18, -90`), flipped left/down automatically so it stays strictly inside `[8, 792] × [88, 592]` (never clipped off-screen or hiding the `SeedBank`!).

---

## 8. Localization Keys (CN / EN Clean-Room Strings)

Add to custom overlay string table (ASCII-safe IDs, UTF-8 CN/EN values):
- `OPTIONS_LEVEL_SYSTEM` — `"Leveling Mode"` / `"等级成长模式"`
- `LEVELING_FLOATING_UP` — `"LV↑"` / `"LV↑"`
- `LEVELING_FLOATING_EVO` — `"EVO!"` / `"进化!"`
- `LEVELING_MASTERY_LABEL` — `"Mastery"` / `"精通"`
- `LEVELING_MAX` — `"MAX"` / `"已满级"`
- `LEVELING_PERK_CRIT` — `"Lv.3: 25% Crit (1.8x)"` / `"3级: 25%暴击(1.8倍)"`
- `LEVELING_PERK_PIERCE` — `"Lv.5: 35% Pierce +1"` / `"5级: 35%穿透+1"`
- `LEVELING_PERK_CHILL` — `"Lv.3: Deep Chill +25%"` / `"3级: 深寒增伤+25%"`
- `LEVELING_PERK_FREEZE` — `"Lv.5: 25% Freeze 1.5s"` / `"5级: 25%冻结1.5秒"`
- `LEVELING_PERK_SPLASH` — `"Lv.5: +35% Splash"` / `"5级: 溅射范围+35%"`
- `LEVELING_PERK_SUN3` — `"Lv.3: 25% Bonus Sun"` / `"3级: 25%额外阳光"`
- `LEVELING_PERK_SUN5` — `"Lv.5: +Small Sun/Cycle"` / `"5级: 额外小阳光"`
- `LEVELING_PERK_THORNS` — `"Lv.3: Thorns 20/s"` / `"3级: 反伤20/秒"`
- `LEVELING_PERK_REGEN` — `"Lv.5: Regen +15 HP/s"` / `"5级: 脱战回复+15/秒"`
- `LEVELING_PERK_Z_VAMP` — `"Lv.3: Vampiric + Enrage"` / `"3级: 吸血+破甲狂暴"`
- `LEVELING_PERK_Z_OVERLORD` — `"Lv.5: Overlord Aura"` / `"5级: 领主光环(亡语狂暴)"`

*(And brief 1-line entries for Lobbers/Spray/Homing/Cob/Spikes/Chomper/Support/Instants following the exact same concise format.)*

---

## 9. Engineering Impact & Handoff Map (Phase 1 PC Squad)

### 9.1 Required Changes Matrix

| Specialist / Area | Files Touched | Exact Scope / Contract |
| :--- | :--- | :--- |
| **`pvz-engine-core`** | `src/Lawn/System/LevelingSystem.h/.cpp` *(new, SPDX LGPL-3.0)*, `src/ConstEnums.h` *(check: no renumbering!)* | Pure balance tables, XP thresholds, stat-curve multipliers, perk lookup helpers, `GameMode` applicability matrix, `GetMasteryStars(xp)`, instant-plant mastery math, localized perk-string resolver. |
| **`pvz-save-demo`** | `src/Lawn/System/PlayerInfo.h/.cpp`, `src/Lawn/System/SaveGame.cpp`, `scripts/pvzp-v4-converter.py` | Sidecar `user{mId}.mastery.v1` (`PVZP_MS1`, LE + CRC32) with `mLevelSystemEnabled` & `mMasteryXp[NUM_SEED_TYPES]`; optional `.v4` chunk `SAVE4_CHUNK_LEVELING = 21` (leaving existing positional tails untouched!); demo-playback force-disable check; converter sync. |
| **`pvz-board-core`** | `src/Lawn/Board.h/.cpp` | `mPendingMasteryXp[NUM_SEED_TYPES]`, `mFlagWaveEliteTracker`, `mFlagElitesSpawnedForWave`, `mFloatingTexts` (`MAX_FLOATING_TEXTS = 64`), `mInspectObjectType/ID/Timer`, `AddPlantXp()`, `RadiateAllyXp()`, `AddFloatingText()`, Purple Card / First Aid inheritance in `MouseDownWithPlant`, Part A wave/elite roll in `AddZombieInRow`, Mastery commit in `FadeOutLevel()` / loss / restart / `InitSurvivalStage()`, `DrawLevelingOverlays()` & `DrawInspectorCard()`, `KillAllZombiesInRadius` Mastery-scaled ash damage & kills. |
| **`pvz-combat-plants`** | `src/Lawn/Plant.h/.cpp`, `src/Lawn/Projectile.h/.cpp`, `src/Lawn/SeedPacket.cpp` | New `Plant`/`Projectile` fields; `mSourcePlantID` tagging (`Fire` L4679, `StarFruitFire` L930, `UpdateCobCannon`); damage/interval/HP multipliers; `Lv.3` & `Lv.5` perks (crit, pierce, deep chill, freeze, splash, thorns, regen, bonus sun, spikes, chomper, support); instant-plant ally burst + Mastery recharge reduction (`SeedPacket::WasPlanted` / `Plant::GetRefreshTime`); Imitater 50/50 split; `DrawSeedPacket` `★Y` micro-badge. |
| **`pvz-combat-zombies`** | `src/Lawn/Zombie.h/.cpp` | New `Zombie` fields; `RefreshStatsForLevelingState()`; Part B devour XP + instant evo in `EatPlant` (cap `mBonusLevels <= 2`, `mLevel <= 5`); fractional `mEatDamageAccum`; `Lv.3` Vampiric Bite + `DropHelm` Enrage; `Lv.5` Overlord Aura ring (`DrawShadow`) + death Frenzy (`mOverlordDeathTriggered`); edge cases (Hypno, Bobsled, Dancer backup, Garg/Imp, Zomboss immunity, Digger/Bungee/Invisighoul visibility). |
| **`pvz-ui-widgets`** | `src/Lawn/Widget/NewOptionsDialog.h/.cpp`, `src/Lawn/Widget/AlmanacDialog.cpp` | `NewOptionsDialog_LevelSystem` checkbox + resize/draw layout (`mFromGameSelector` true/false); `AlmanacDialog::DrawPlants` Mastery star strip & bonus readout. |
| **`pvz-asset-pipeline`** | Clean-room overlay strings file (CN/EN) | Add Section 8 localization keys to clean-room overlay strings. *(Zero binary copyrighted art needed!)* |
| **`pvz-platform-build`** | `CMakeLists.txt` (if new `LevelingSystem.cpp` added) | Add `src/Lawn/System/LevelingSystem.cpp`, build clean Windows x64 MSVC (`/utf-8`), verify zero warnings & cross-platform headers. |
| **`pvz-test-engineer`** | `tests/*` | Add unit + integration tests listed in Section 9.2. |
| **`pvz-qa-verifier`** | Read-only audit | Verify clean-room compliance, `.v4` backward compat, `.dmo` v8 determinism, PC visual check, zero regressions. |

### 9.2 Concrete Acceptance & Test Scenarios

1. **Formula & Boundary Unit Tests (`LevelingSystem`)**:
   - Verify exact cumulative thresholds (`45 / 155 / 365 / 705` Plant, `150 / 500 / 1200 / 2500 / 4500` Mastery).
   - Verify Peashooter solo kills 3 Basic Zombies (`54 XP`) → `Lv.2`, Conehead solo (`44 XP`) stays `Lv.1` by 1 XP.
   - Verify Zombie `mBonusLevels` never exceeds `2` and `mLevel` never exceeds `5` even after devouring 10 `Lv.5` plants.
   - Verify `Lv.3` Vampiric Bite heal rate (`~6.1 HP/s`) is strictly below `Lv.1` Peashooter DPS (`13.3 HP/s`).
   - Verify `ZOMBIE_BOSS` always remains `Lv.1` regardless of wave/stage/devour attempts.
   - Verify `Imitater` awards `50%/50%` Mastery XP and applies `max(copiedStars, imitaterStars)`.
2. **Persistence & Backward Compatibility Tests**:
   - Loading a legacy `.v4` save without `SAVE4_CHUNK_LEVELING (21)` succeeds with all entities at `Lv.1 / 0 XP`.
   - Round-tripping a live save with `SAVE4_CHUNK_LEVELING (21)` preserves exact `Plant`/`Zombie`/`Projectile` leveling fields and `mPendingMasteryXp`, and `scripts/pvzp-v4-converter.py` parses/re-emits chunk `21` identically.
   - `user{mId}.mastery.v1` round-trips `mLevelSystemEnabled` + `mMasteryXp[53]` with CRC32 validation; missing or corrupted sidecar gracefully falls back to defaults without touching `user{mId}.dat`.
   - `DeleteUserFiles()` deletes `user{mId}.mastery.v1` too.
3. **Gameplay / Upgrade / Edge-Case Checks**:
   - Toggling `Leveling Mode` OFF ↔ ON repeatedly mid-level preserves HP ratio (no free healing exploit, no instant death) and restores stats cleanly.
   - Upgrading `Repeater (Lv.4)` → `Gatling Pea` inherits `mXp + 25`; `Cob Cannon` inherits `max(left, right) + min/4 + 25`; Wall-nut First Aid retains Wall-nut level.
   - `Lily Pad` / `Flower Pot` receives `25%` pass-through XP from top turret.
   - Instant plant (`Cherry Bomb` `★0` vs `★5`) deals `1800` vs `2700` damage and reduces recharge `5000 → 3500` cs.
   - `Lawnmower` always instant-kills `Lv.5` Buckethead/Gargantuar.
   - `I, Zombie`, `Vasebreaker`, `Zombiquarium`, `Whack-a-Zombie`, `Beghouled`, `Zen Garden`, and `Almanac` live previews strictly disable Layer 1.
   - `Invisighoul` never draws zombie badges, `Lv.5` rings, or hover cards.
   - `Overlord Aura` death trigger fires at most once (`mOverlordDeathTriggered`).
4. **Visual & UX Acceptance on PC (`800×600`)**:
   - Fresh `Lv.1 / ★0` plants have zero visual clutter.
   - `Lv.2~5` plant/zombie badges, 1.2s fading XP bars, `LV↑` / `进化!` floating texts, and `Lv.5` pulsing ring render crisply with no clipping at board edges (`x=0..800`, `y=0..600`).
   - Both mouse hover and empty-hand click/tap pin work smoothly; Cob Cannon firing click is never intercepted.
   - `.dmo` v8 playback remains deterministic (leveling auto-suppressed during playback).
