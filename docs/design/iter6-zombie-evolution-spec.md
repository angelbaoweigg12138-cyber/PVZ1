<!--
Copyright (C) 2026 Zhou Qiankang <wszqkzqk@qq.com>
SPDX-License-Identifier: LGPL-3.0-or-later
-->

# Zombie Evolution & Mutant/Elite Counter-Play Architecture — Technical Design Spec

| Metadata | Value |
| :--- | :--- |
| **Document ID** | `SPEC-COMBAT-ZOMBIES-006` (Iteration #6+ / Companion to `GDD-EPIC-006` M7/M8 Hooks) |
| **Status** | Ready for Phase 1 Implementation (Windows PC first; Android/iOS C++20 & dual-GLSL clean) |
| **Classification** | **New Gameplay Feature** (gated behind `Board::IsLevelSystemActive()` + `mMutantSpawnsEnabled` / `mDifficultyTier`; **NOT** `#ifdef PVZP_DO_FIX_BUGS`; zero impact on vanilla 1.2.0.1073 saves & `.dmo` v8 replays) |
| **Baseline Verified** | `src/Lawn/Zombie.h` (447 LOC), `src/Lawn/Zombie.cpp` (11,783 LOC), `src/Lawn/System/LevelingSystem.h/.cpp`, `src/Lawn/Plant.cpp`, `src/Lawn/Projectile.cpp`, `src/Lawn/Board.h/.cpp`, `src/Lawn/System/SaveGame.cpp`, `scripts/pvzp-v4-converter.py` |
| **Clean-Room Policy** | **100% Clean-Room** — zero PopCap/EA asset rips; all visual telegraphs use existing native `Reanimation` tint/additive overrides, `LevelingVfx` procedural primitives, and existing `FOLEY_*` / `SOUND_*` cues |
| **Author** | `pvz-combat-zombies` |

---

## 1. Purpose & Anti-Steamroll Mandate

Iteration #1–#6 gave plants **Lv.1–5 growth**, **★0–5 Mastery**, **13 Tier-1 Fusions**, **8 Tier-2 Ultimate Evolutions (`PlantFusionType` `14..21`)**, **4 Tactical Active Skills**, and **2 Crown Hero Plants**. Without parallel zombie evolution, late-game builds (`UltimateBlueGatling` + `BlueTorch` + `UltimateFrostfireMelon` + `SolarMagnetAegis` + `BloodGloom`) would trivialize both Adventure World 4–5 and Endless waves.

This architecture layers **5 distinct Mutant/Elite Zombie Archetypes**, **3 Dynamic Difficulty Tiers (`标准 / 困难 / 炼狱`)**, and **8 Counter-Play Wave Affixes** directly atop the native `Zombie` entity class and existing `LevelingSystem` / `mIsBossHero` infrastructure — preserving 100% vanilla fidelity when disabled and requiring zero new `.reanim` files or copyrighted art.

### 1.1 Existing Codebase Seams Verified

| Subsystem | Verified Existing Symbol / Line | How This Spec Builds On It |
| :--- | :--- | :--- |
| Speed scaling | `GetEffectiveZombieSpeedMult()` (`Zombie.cpp:91-113`) | Multiply by Difficulty speed factor + Affix haste + Flag Bearer aura + stagger slow |
| Overlay visibility | `IsZombieHiddenForOverlay()` (`Zombie.cpp:115-139`) | Gate all mutant auras, badges, frostplate rings, and adaptive crest rendering |
| Kill energy rewards | `TriggerZombieKillRewards()` (`Zombie.cpp:141-162`) | Scale Tactical Energy bounty for Mutants (`+12 EN`) & Difficulty Tiers |
| Existing Boss Hero | `mIsBossHero`, `mBossWarcryTimer`, `mBossBountyTriggered`, `PromoteToBossHero()` (`Zombie.h:184-187`, `Zombie.cpp:11600-11783`) | Upgrade directly into **Archetype #5 (`AdaptiveOverlordBoss`)** with 3 phases & anti-cheese |
| Damage cascade | `TakeDamage()` -> `TakeFlyingDamage()` -> `TakeShieldDamage()` -> `TakeHelmDamage()` -> `TakeBodyDamage()` (`Zombie.cpp:8352-8379`) | Insert `Frostplate` mitigation, `Squad Barrier` absorption, and `Adaptive` bucket resistance cleanly |
| Burn / Instant ash | `ApplyBurn()` (`Zombie.cpp:9048-9057`) | Route `mIsBossHero` / `AdaptiveOverlordBoss` through `TakeDamage(1800, 18U)` even below 1800 HP! |
| Chill / Freeze / Butter | `ApplyChill()` (`7895`), `CanBeChilled()` (`8414`), `CanBeFrozen()` (`8440`), `HitIceTrap()` (`8767`), `ApplyButter()` (`8902`) | Centralize cryo-resistance / phase CC immunity / Frostplate break |
| Hypnosis | `StartMindControlled()` (`Zombie.cpp:7227-7270`), `EatPlant()` (`7301`) | Replace ad-hoc `!mIsBossHero` checks with unified `CanBeHypnotized()` |
| Knockback | `ApplyFusionKnockback()` (`Zombie.cpp:11621-11652`) | Grant knockback immunity to intact `FrostplateElite`, `BlackFootballVanguard` (helm on), and `AdaptiveOverlordBoss` |
| Follower pool | `mFollowerZombieID[MAX_ZOMBIE_FOLLOWERS]` (`Zombie.h:146`, cap `4`) | Reuse for `MechaSummonerLord` drone cap + safe cleanup on death/mow/hypno |
| Plant healing sites | `Plant.cpp:923, 931, 2312, 3521, 3552, 3668, 3750, 5478, 6574, 6918, 7059` | Gate through `Board::IsTileHealingSuppressed(col, row)` / `Board::GetHealMultiplierAt(col, row)` |
| Metal pull (`MagnetNut`) | `Plant.cpp:3571-3646` (inline metal checks) | Route through unified `Zombie::HasStealableMetal()` + `Zombie::OnMetalStripped()` |
| `SAVE4_CHUNK_LEVELING` | Chunk `21`, Tags `1..11` used (`SaveGame.cpp:1962-1988`) | Keep Tags `1..11` **untouched**; implement reserved Tags `13`, `14`, and add `15` |
| `PVZP_DO_FIX_BUGS` | All 13 vanilla bug-fix blocks in `Zombie.cpp` | Untouched; mutant/evolution logic stays gated by `Board::IsLevelSystemActive()` |

---

## 2. Five Mutant / Elite Zombie Archetypes

All 5 archetypes ride on native `ZombieType` chassis via `MutantZombieType mMutantType` (`0 = None`, `1..5`). Zero new `ZombieType` enum entries are added, so `gZombieDefs[NUM_ZOMBIE_TYPES]`, `AlmanacDialog`, `SaveGame` chunk `2` (`SAVE4_CHUNK_ZOMBIES`), and `.reanim` tables stay 100% untouched.

### Summary Matrix

| ID | Enum (`MutantZombieType`) | CN / EN Name | Native Chassis | Core Threat (Counters Player) | Hard Counter-Play (Rewards Variety) | Bounty (`EN` / XP) |
| :-: | :--- | :--- | :--- | :--- | :--- | :--- |
| `1` | `FrostplateElite` | **霜甲重装精英** / Frostplate Juggernaut | `ZOMBIE_PAIL` (alt `ZOMBIE_DOOR`, Endless `ZOMBIE_GARGANTUAR`) | Cryo-insulated frostplate layer; immune to chill/freeze & `50%` DR vs non-Blue-Frostfire while intact | **Blue Frostfire** (`2.5×` shatter dmg to plate!) OR **Magnet-strip** metal pail (`Magnet-shroom`/`MagnetNut`/`SolarMagnetAegis`) instant-breaks plate + `180 cs` stagger | `+12 EN` / `60` XP |
| `2` | `BlackFootballVanguard` | **黑橄榄禁疗先锋** / Black-Iron Anti-Heal Vanguard | `ZOMBIE_FOOTBALL` | `3×3` tile (`±125px` X, `±1` row) **Anti-Heal Suppression Aura** (`-85%` heal to frontline!) + fast charge & `+30%` bite | **Magnet-strip** helmet (removes aura permanently + `220 cs` stunned!) OR focused non-cryo burst (`SolarCannon`, `ArmorPea`, `IronDevourer`) | `+14 EN` / `75` XP |
| `3` | `BerserkFlagBearer` | **狂暴冲锋旗手** / Berserk Rally Banner | `ZOMBIE_FLAG` | Grants same-lane squad (`≤260px`) **`+28%` move speed**, **`+15%` bite**, & periodic **Tactical Barrier** (`200–450` HP) | Snipe/pierce the Flag Bearer (`BlueGatling`, `BloodGloom`, `GlacialSpike`, `CherryBomb`) -> instantly pops all squad barriers + `150 cs` squad stagger (`溃散!`) | `+12 EN` / `60` XP |
| `4` | `MechaSummonerLord` | **机械召唤领主** / Mecha Drone Lord | `ZOMBIE_CATAPULT` (fallback `ZOMBIE_LADDER` on no-vehicle waves) | Every `900 cs` (`9.0s`), deploys up to `2` reinforced **Scout Drones** (leveled Imps/Cones/Pogo) into adjacent lanes via `mFollowerZombieID[4]`; caps `DAMAGE_SPIKE` to `34%` max HP/hit (no 1-shot cheese) | `Spikerock` / `GlacialSpike` (3-hit wreck), `Umbrella Leaf` (bounces catapult basketballs), `SolarCannon` cleave, or fast single-target burst before 2nd cycle | `+16 EN` / `90` XP |
| `5` | `AdaptiveOverlordBoss` | **自适应大统领** / Adaptive Overlord Boss | Any `CanZombieBeBossHero()` chassis (`mIsBossHero == true`) | **3 Escalating Phases** (`100→66→33%`), rolling `3s` **Adaptive Resistance** (up to `45%` vs top damage bucket!), `15%` single-hit / `22%` per-tick blast cap (anti-Cob/Cherry delete), Warcry + Escorts + CC cleanse | Rotate **2+ Ultimate Lineages** (e.g., `BlueGatling` + `SolarCannon` + `BloodGloom`), time **`[E] Overdrive`** & **`[R] Hero Ult`** after phase shift resets resistance! | `+35 EN` (mower `+18`) / `120` XP + Diamond |

> **Dr. Zomboss (`ZOMBIE_BOSS`) Safety Rule**: `IsZombieImmuneToLeveling(ZOMBIE_BOSS)` remains `true`, and `ZOMBIE_BOSS` is **never** assigned `MutantZombieType`. On `GAMEMODE_CHALLENGE_FINAL_BOSS`, Boss difficulty scaling applies *only* if `mDifficultyTier >= Hard` via bounded HP/head-timer multipliers (`1.0× / 1.25× / 1.50×`), strictly keeping **5-row vs 6-row** `BossCanStompRow()` bounds untouched!

---

### 2.1 Detailed Mechanics & Edge Cases per Archetype

#### Archetype 1 — `FrostplateElite` (霜甲重装精英)
- **Armor Layer**: Adds `mMutantFrostplateHealth` / `mMutantFrostplateMaxHealth` (base **`900`** on `ZOMBIE_PAIL`, **`1200`** on `ZOMBIE_DOOR`, **`1800`** on Endless `ZOMBIE_GARGANTUAR`), scaled by Difficulty HP mult (`1.0× / 1.35× / 1.85×`) — NOT double-stacked with `mZombieLevel` HP mult (keeps HP curves predictable).
- **Mitigation Rules (while `IsFrostplateIntact()`)**:
  - `CanBeChilled()` returns **`false`**; `CanBeFrozen()` returns **`false`** (`ApplyButter()` also automatically blocked!).
  - Incoming **standard/cryo damage** (without `DAMAGE_FREEZE` Blue Frostfire tag) is reduced to **`50%`** (`5000` bps) on the frostplate.
  - **Blue Frostfire Shatter Bonus**: Any hit carrying **`ProjectileFusionEffect::BlueFrostfire`**, **`UltimateBlueGatling`**, **`UltimateFrostfireTri`**, **`UltimateFrostfireMelon`**, **`MagmaMelon`**, or **`[W] Absolute Zero`** deals **`250%`** (`25000` bps) shatter damage to the frostplate! (Note: `Projectile.cpp` passes a `theIsBlueFrostfire` flag or routes via helper `TakeAdaptiveDamage(dmg, flags, bucket, isBlueFrostfire)` — never mutates existing `DamageFlags` bit positions!)
  - **Magnet Counter-Play**: `HasStealableMetal()` returns `true` for `ZOMBIE_PAIL`/`ZOMBIE_DOOR` chassis even under Frostplate. Pulling the metal via `Magnet-shroom` / `MagnetNut` / `UltimateSolarMagnetAegis` calls `BreakFrostplate(true)`, shattering the plate instantaneously, setting `mMutantStaggerTimer = 180` cs (`1.8s` frozen-shock stun), and stripping the pail/door!
- **On Plate Break (`mMutantFrostplateHealth == 0`)**:
  - Plays `FOLEY_FROZEN` + `FOLEY_SHIELD_HIT`, spawns cyan shard burst (`LevelingVfx::SpawnFusionBurst`), pops floating text `"破霜!"` / `"SHATTERED!"`.
  - Immediately becomes chillable, freezable, butterable, and knockbackable!
- **Visual Telegraph (Clean-Room)**:
  - `mBodyReanim` `mColorOverride = Color(156, 222, 255, aFadeAlpha)`, `mExtraAdditiveColor = Color(32, 86, 130, 255)` while plate intact.
  - Crisp hexagonal cobalt-white frost shield pill + micro frostplate sub-bar directly above `DrawLevelOverlay()` HP bar (`#7CE8FF` -> `#2989C4`), plus rotating diamond frost aura ring beneath shadow (`DrawShadow` / pool fallback).

#### Archetype 2 — `BlackFootballVanguard` (黑橄榄禁疗先锋)
- **Chassis & Base Stats**: `ZOMBIE_FOOTBALL` (`mHelmType = HELMTYPE_FOOTBALL`, `mBaseHelmMaxHealth = 1400`, boosted `+25%` to `1750` before Difficulty/Level scaling). Immune to `ApplyFusionKnockback()` while helmet is intact.
- **Anti-Heal Suppression Aura (while `IsAntiHealAuraActive()`, i.e., alive, on board, `!mMindControlled`, `mHelmType == HELMTYPE_FOOTBALL`, `mMutantStaggerTimer <= 0`)**:
  - Suppresses healing for **every plant within `|row - mRow| <= 1` and `|plantCenterX - zombieCenterX| <= 125.0f`** (covers roughly a `3×3` frontline zone):
    - **Continuous/combat heals** (`SunShield`, `VampireFume`, `MagnetNut` passive & pull heal, `IronChomper` swallow heal, `Hero` aura `HERO_AURA_HEAL_PER_SEC`, `UltimateBloodGloom` ally heal): **reduced by `85%`** (`15%` trickle only — minimum `0` if raw heal `< 7`!).
    - **Level-up / Evolution / Hero Ascension burst heals**: reduced by **`50%`** (never completely wastes a big milestone!).
  - **On Plant Bite**: Deals `+30%` bite damage while helmet intact; applies a `200 cs` (`2.0s`) localized anti-heal tag visual on the bitten tank.
- **Counter-Play**:
  - `Magnet-shroom` / `MagnetNut` / `UltimateSolarMagnetAegis` strips `HELMTYPE_FOOTBALL`, calling `StripBlackFootballAura()`, which clears `aura_active`, triggers `mMutantStaggerTimer = 220` cs (`2.2s` stun), spawns dark-violet EMP discharge VFX, and pops `"禁疗解除!"` / `"DISARMED!"`.
  - Bursting the helmet to `0 HP` achieves the exact same aura removal (`DropHelm()` hook) without needing a magnet!
- **Visual Telegraph (Clean-Room)**:
  - `mBodyReanim` `mColorOverride = Color(118, 92, 138, aFadeAlpha)` (obsidian-black-violet iron look); helmet darkened cleanly while intact.
  - Pulsing jagged dark-crimson/violet broken-cross ground zone (`rx=125px`, `ry=46px` ellipse scaled per lane perspective) rendered behind zombies (`DrawShadow` pass) so players immediately see WHICH frontline plants are healing-suppressed.
  - Suppressed plants show a tiny `"-85%"` crossed-heart pip on their top-right corner (`DrawLevelOverlay` or `Plant` overlay).

#### Archetype 3 — `BerserkFlagBearer` (狂暴冲锋旗手)
- **Chassis & Base Stats**: `ZOMBIE_FLAG` (`mBaseBodyMaxHealth = 420` before Difficulty/Level scaling; keeps custom Zombatar head support untouched!).
- **Rally Aura (`mMutantActionTimer` pulses every `450 cs` = `4.5s`, radius `|row - mRow| == 0`, `mPosX` within `[-220px, +180px]` relative to Flag Bearer)**:
  - **Passive Aura** (updated cleanly inside `UpdatePlaying()` / queried in `GetEffectiveZombieSpeedMult()`):
    - Allies in lane receive **`+28%` move speed** and **`+15%` bite damage** (non-stacking across multiple Flag Bearers — takes max!).
  - **Active Pulse — Tactical Rally Barrier**:
    - Refreshes `mMutantBarrierHealth = mMutantBarrierMaxHealth` (base **`220`**, `300` Hard, `420` Inferno) on up to `6` nearest non-mind-controlled lane allies (ordered deterministically by distance then `ZombieID`).
    - Barrier absorbs damage *before* `TakeShieldDamage`/`TakeHelmDamage`/`TakeBodyDamage`.
    - **Bypass**: `DAMAGE_SPIKE` and `[W] Absolute Zero` ignore the barrier directly.
    - Does NOT apply to `ZOMBIE_BOSS` or `AdaptiveOverlordBoss` (prevents double-layered boss stall).
- **Death / Hypno Counter-Play (`CleanupFlagSquad()`)**:
  - Killing, charring, mowing, or hypnotizing the `BerserkFlagBearer` immediately:
    - Clears `mMutantBarrierHealth = 0` on all buffed allies in that lane,
    - Applies **`mMutantStaggerTimer = 150` cs** (`-35%` move speed, brief confusion wobble) to allies in `±180px`,
    - Pops `"溃散!"` / `"ROUTED!"` floating text + amber spark dissipate VFX.
- **Visual Telegraph (Clean-Room)**:
  - Crimson-gold flame tint (`Color(255, 168, 120, aFadeAlpha)`) + bright gold-red chevron halo drawn above the flag bearer's `L#` pill.
  - Buffed allies display a crisp translucent amber-gold rounded shield bar segment overlaid next to their HP bar + subtle ground rally chevron tether pointing toward the Flag Bearer (thin `1.2px` dashed alpha-blended line, skipped if `PVZP_LOW_MEMORY` particle cap hit).

#### Archetype 4 — `MechaSummonerLord` (机械召唤领主)
- **Chassis & Base Stats**: Primary **`ZOMBIE_CATAPULT`** (`mBaseBodyMaxHealth = 1250`, basketballs remain active; `Umbrella Leaf` still counters basketballs natively!). On maps/waves without catapult clearance or non-vehicle challenge pools, clean fallback chassis **`ZOMBIE_LADDER`** (`mBaseBodyMaxHealth = 650`, shield `500` — ladder steel is magnet-stealable!).
- **Anti-Cheese Spike Cap (`ZOMBIE_CATAPULT` chassis)**:
  - In `TakeBodyDamage()` (`Zombie.cpp:8255`), when `mMutantType == MutantZombieType::MechaSummonerLord` and `TestBit(theDamageFlags, DAMAGE_SPIKE)`:
    - Instead of instant `CatapultDeath()`, deal `std::max(theDamage, mBodyMaxHealth / 3)` (exact **3-hit lethal** for `Spikeweed`/`Spikerock`/`GlacialSpike`!), pop `"过载受损!"` / `"CHASSIS HIT!"`, and push `mMutantActionTimer` back by `+250 cs` (interrupts summon!).
- **Periodic Mechanical Reinforcement (`mMutantActionTimer`, initial `400 cs`, repeat `900 cs` = `9.0s`, Hard `780 cs`, Inferno `660 cs`)**:
  - **Hard Caps (Zero Performance / Entity-Pool Flood!)**:
    - Tracks live spawned drones in `mFollowerZombieID[MAX_ZOMBIE_FOLLOWERS]` (max `2` live at once on Standard/Hard, `3` on Inferno!).
    - Total lifetime spawns per Lord capped by `mMutantSummonCount < 6` (`8` Inferno).
    - Global alive zombie soft-cap: abort summon tick if `mBoard->mZombies.mSize >= 180` (reschedule `+150 cs`).
    - Spawns **only** non-boss, non-mutant scouts (`ZOMBIE_IMP`, `ZOMBIE_TRAFFIC_CONE`, or `ZOMBIE_POGO` on Inferno) into `row + offset` (`offset` in `{-1, 0, +1}`, clamped to valid board rows and **never spawning non-aquatic zombies in Pool rows** unless `ZombieTypeCanGoInPool()`!).
    - Spawns with `ApplyInitialLevel(std::max(1, mZombieLevel - 1))` and `mFromWave = mFromWave` (so wave-clear detection waits cleanly or counts them correctly without stalling `Board::CountZombiesOnScreen()`!).
- **Safe Cleanup (`CleanupMutantSummons()`)**:
  - On `DieNoLoot()`, `MowDown()`, `ApplyBurn()`, `CatapultDeath()`, or `StartMindControlled()`: clear `mFollowerZombieID[]` slots and zero `aDrone->mRelatedZombieID` (note: **drones stay alive** to finish their march when Lord dies, OR take `40%` overload backlash damage on `MowDown`/`CatapultDeath` death explosion so killing the Lord feels impactful!). Zero dangling `ZombieID` handles!
- **Visual Telegraph (Clean-Room)**:
  - Steel-teal industrial tint (`Color(148, 212, 224, aFadeAlpha)`), pulsing circular gear/beacon charge ring around chassis that tightens as `mMutantActionTimer` approaches `0` (`< 200 cs` blinks amber-orange warning `"空投预警"` / `"DEPLOYING!"` + `FOLEY_MAGNETSHROOM` / `FOLEY_LOW_GROAN`).

#### Archetype 5 — `AdaptiveOverlordBoss` (自适应大统领 Boss)
- **Seamless Upgrade of Existing `mIsBossHero`**:
  - Whenever `Board::ShouldWaveSpawnBossHero()` triggers and `mDifficultyTier >= Standard` (with mutant spawns enabled), `PromoteToBossHero()` ALSO sets `mMutantType = MutantZombieType::AdaptiveOverlordBoss` (or `Hard+` guarantees full adaptive mode; `Standard` enables phases `1..2` + capped `30%` adaptation so new players enjoy the spectacle without frustration!).
  - **Chassis**: Existing `CanZombieBeBossHero()` roster (`LevelingSystem.cpp:756-778`), **strictly excluding `ZOMBIE_BOSS`**, `ZOMBIE_BUNGEE`, `ZOMBIE_DIGGER`, `ZOMBIE_BALLOON`, `ZOMBIE_ZAMBONI`, `ZOMBIE_CATAPULT`, `ZOMBIE_BOBSLED`, `ZOMBIE_IMP`, `ZOMBIE_BACKUP_DANCER`, `ZOMBIE_SNORKEL`, `ZOMBIE_YETI`.
- **Anti-Cheese Rules (Always Active on `AdaptiveOverlordBoss`)**:
  1. **Hypnosis & Knockback Immunity**: `CanBeHypnotized()` = `false`, `ApplyFusionKnockback()` = no-op (existing behavior preserved!).
  2. **Burn Routing Fix**: `ApplyBurn()` (`Zombie.cpp:9053`) MUST check `mIsBossHero || mMutantType == MutantZombieType::AdaptiveOverlordBoss`, routing to `TakeDamage(1800, 18U)` so instant ash plants can never bypass health-phase gates!
  3. **Single-Hit & Per-Tick Burst Cap**:
     - Any single hit (excluding `MowDown()`!) is capped to **`15%`** of `mBodyMaxHealth` (`20%` on Standard).
     - Total cumulative damage from `Blast`/`Instant` within a single `100 Hz` tick is capped to **`22%`** of `mBodyMaxHealth` (`mBossSingleHitTickAccum`, reset top of `UpdatePlaying()`).
     - **Lawnsavers Stay Sacred**: `MowDown()` bypasses ALL caps, shields, and resistance so last-line mowers always save the player.
- **Rolling Adaptive Damage Resistance (`4` Buckets)**:
  - Buckets (`enum class DamageBucket : uint8_t`):
    - `0 = None`
    - `1 = Kinetic` (Pea, Repeater, Gatling, Threepeater, Starfruit, Cactus, SunPea, ArmorPea)
    - `2 = Cryo` (SnowPea, TwinFrost, FrostFlame, BlueFrostfire, UltimateBlueGatling, UltimateFrostfireTri, UltimateFrostfireMelon, MagmaMelon, Ice-shroom, Absolute Zero)
    - `3 = Blast` (Melon, Cherry, Jalapeno, Doom, PotatoMine, Squash, Cob, CherryPea, UltimateSolarCannon)
    - `4 = PierceSpray` (Fume, Gloom, BloodGloom, Spikeweed, Spikerock, GlacialSpike, Chomper, IronChomper, MagnetNut shockwave)
  - Every `100 Hz` tick, damage dealt accumulates into `mBossBucketDmg[4]`. Every `mBossAdaptWindowTimer` (`300 cs` = `3.0s`, `220 cs` on Inferno / `AFFIX_OVERCLOCK_BOSS`):
    - Decay all 4 buckets by `50%` (`>>= 1`, integer exact!).
    - Find bucket with strictly highest total (tie-break: lowest enum index = 100% deterministic!).
    - If highest bucket accounts for **`>= 45%`** of total rolling damage AND total `>= 10%` of `mBodyMaxHealth`:
      - Set `mBossAdaptResistBucket` to that bucket,
      - Set `mBossAdaptResistBps = std::clamp(shareBps - 1500, 1500, maxCap)` (`maxCap`: `3000` Standard = `30%`, `4000` Hard = `40%`, `4500` Inferno = `45%`).
    - Otherwise clear resistance (`None`, `0` bps).
- **3 Escalating Health Phases**:
  - **Phase 1 (`100% -> 66%` HP)**: Standard Overlord Warcry every `1000 cs` (`10s`); adaptive crest active.
  - **Phase 2 (`<= 66%` HP, once!)**:
    - Cleanses `mChilledCounter`, `mIceTrapCounter`, `mButteredCounter`.
    - Resets adaptive resistance buckets (fresh counter-play window!).
    - Gains **`mMutantBarrierHealth = 18% mBodyMaxHealth`** + `mBossPhaseShieldTimer = 250 cs` (`2.5s` CC immunity).
    - Spawns `2` escorts (`ZOMBIE_PAIL` / `ZOMBIE_CONE` in adjacent valid rows, capped via `mFollowerZombieID[0..1]`).
    - Warcry cooldown tightens (`800 cs` Hard / `700 cs` Inferno).
    - Floating banner: `"二阶段 · 狂潮觉醒!"` / `"PHASE 2 · OVERLOAD!"` + `FOLEY_LOW_GROAN` + `SpawnHeroAscension()`.
  - **Phase 3 (`<= 33%` HP, once!)**:
    - Cleanses CC, gains **`mMutantBarrierHealth = 22% mBodyMaxHealth`** + `250 cs` CC immunity.
    - Permanent `+20%` move speed & `+25%` bite damage (Inferno `+30%` / `+35%`).
    - Starts `mBossPhaseEnrageTimer = 2000 cs` (`20s`): if still alive when timer hits `0`, emits escalating pulses every `600 cs` (`+12%` Warcry speed to lane + heals `5%` body HP) — prevents infinite passive stall!
    - Floating banner: `"终阶段 · 绝境暴走!"` / `"PHASE 3 · APOCALYPSE!"`.
- **Visual Telegraph (Clean-Room)**:
  - Existing Overlord gold-crimson Crown + double radiant ring (`DrawShadow:9968`, `DrawLevelOverlay:11419`) **plus**:
    - **Phase pip strip** (`●●●` -> `●●○` -> `●○○`) integrated into the Boss pill header.
    - **Color-coded Adaptive Shield Crest** drawn next to the Boss HP card showing EXACT resisted damage bucket:
      - `Kinetic` = Amber-Slate shield (`#E2B45C`) `"抗弹"`/`"KIN"`
      - `Cryo` = Cyan-Ice shield (`#6BE0FF`) `"抗寒"`/`"CRY"`
      - `Blast` = Orange-Red shield (`#FF7A45`) `"抗爆"`/`"BLS"`
      - `PierceSpray` = Violet-Purple shield (`#C77DFF`) `"抗穿"`/`"PRC"`
    - Phase-2/3 temporary CC-immunity aura pulses bright white-gold rim (`mBossPhaseShieldTimer > 0`).

---

## 3. Dynamic Difficulty Tiers & Wave Affixes

### 3.1 Difficulty Tiers (`DifficultyTier : uint8_t`)

Aligned with `iter6-multistage-fusion-tree.md` forward hook (`Abyss = 3` reserved for future M7+ expansion — never renumber!):

| Value | Enum | CN / EN Label | HP Mult (bps) | Bite Mult (bps) | Speed Mult (bps) | Max Affixes | Mutant Spawn Rate (Flag / Normal) | Reward Mult (Mastery / EN) | Availability |
| :-: | :--- | :--- | :-: | :-: | :-: | :-: | :-: | :-: | :--- |
| `0` | `Standard` | **标准** / Standard | `10000` (`1.00×`) | `10000` (`1.00×`) | `10000` (`1.00×`) | `0` (Adv 1-1..2-10), `1` (Adv 3-1+ / Survival) | `1` on Flag (Adv 2-1+), `0%` normal (Adv < 3-1), `8%` normal (Endless) | `1.00×` / `1.00×` | Default; vanilla-gentle |
| `1` | `Hard` | **困难** / Hard | `13500` (`1.35×`) | `12000` (`1.20×`) | `10800` (`1.08×`) | `2` | `2` on Flag, `12%` normal (Adv 1-4+) | `1.25×` / `1.20×` | Selectable in pre-level / Options |
| `2` | `Inferno` | **炼狱** / Inferno | `18500` (`1.85×`) | `14500` (`1.45×`) | `11500` (`1.15×`) | `3` | `3` on Flag, `22%` normal (Adv 1-2+), guaranteed AdaptiveBoss | `1.60×` / `1.35×` | Selectable in pre-level / Options |
| `3` | `Abyss` *(reserved)* | *炼狱深渊 (Future)* | — | — | — | — | — | — | Reserved; not selectable in M6/M7 |

**Important Onboarding & Non-Leveling Guardrails**:
- `IsLevelingAllowedInGameMode(mode) == false` (`I, Zombie`, `Scary Potter`, `Zombiquarium`, `Whack-a-Zombie`, `Beghouled`, `Zen Garden`, `Tree of Wisdom`, `Intro`, `Upsell`): Difficulty Tiers & Wave Affixes are **force-bypassed to vanilla (`1.0×`, mask `0`, zero mutants)**.
- `Wall-nut Bowling` / `Art Challenge`: `mMutantSpawnsEnabled = false`, mask `0`.
- Adventure `1-1`..`1-3` on `Standard`: zero mutants and zero affixes (smooth onboarding!).

### 3.2 Wave Affixes (`WaveAffixFlag : uint32_t`)

Stored in `uint32_t Board::mActiveWaveAffixMask` (supports up to 32 future affixes; **never renumber bits!**). Active affixes refresh at every **Flag Wave** (and final wave); max `1` / `2` / `3` active simultaneously per Difficulty Tier.

| Bit | Enum | CN / EN Name | Mechanical Effect (Exact Formula) | Countered Player Build | Player Counter-Play |
| :-: | :--- | :--- | :--- | :--- | :--- |
| `1<<0` | `AFFIX_FROST_WARD` | **寒霜壁垒** / Frost Ward | All zombies gain `50%` shorter chill/freeze duration (`min 150 cs`) & `+25%` weight for `FrostplateElite` | Snow / Frostfire / GlacialSpike mono-spam | Mix `SolarCannon`, `ArmorPea`, `Cherry`, or `MagnetNut` to shatter plates |
| `1<<1` | `AFFIX_HEAL_BLOCK` | **压制力场** / Suppression Field | All combat plant heals reduced by **`-40%`** (stacks as `max(85%, 40%)` with BlackFootball aura — **capped at `85%`, never `125%` negative!**) | `SunShield` / `VampireFume` / `Hero` sustain turtles | Burst elites quickly, add extra DPS lanes or `Ice-shroom`/`Absolute Zero` |
| `1<<2` | `AFFIX_HASTE_MARCH` | **疾风突进** / Swift Vanguard | `+18%` zombie move speed (`+10%` bite cadence) | Slow heavy `Melon` / `Cob` reload setups | `FrostSpike`, `GlacialSpike`, `Tall-nut` / `SolarMagnetAegis`, `[W]` stall |
| `1<<3` | `AFFIX_IRON_PHALANX` | **铁壁方阵** / Iron Phalanx | `+35%` base Helm/Shield HP + spawns extra `ZOMBIE_PAIL`/`ZOMBIE_DOOR`/`ZOMBIE_FOOTBALL` | Pure `Pea`/`Repeater` without metal-strip or shield-pierce | `MagnetNut`, `SolarMagnetAegis`, `VampireFume`, `BloodGloom`, lobbers |
| `1<<4` | `AFFIX_PHANTOM_FLANK` | **影袭侧翼** / Phantom Flank | Injects `1–2` extra `ZOMBIE_DIGGER` or `ZOMBIE_BALLOON` per Flag wave (terrain-legal only — never Digger on Roof!) | Front-heavy single-side layouts | `GlacialSpike`, `BloodGloom` (`3×3`), `SplitPea`, `Blover`/`Cattail` |
| `1<<5` | `AFFIX_SWARM_SURGE` | **机械增援** / Swarm Surge | `+25%` non-elite fodder spawn count + elevated `MechaSummonerLord` weight | Single-target `Chomper` / `Pea` lines | Splash/cleave (`FrostfireMelon`, `SolarCannon`, `Gloom`, `Spike`) |
| `1<<6` | `AFFIX_SHATTER_PROOF` | **抗爆装甲** / Blast-Proof Plating | `-25%` incoming `Blast`/instant damage (`Cherry`/`Doom`/`Jalapeno`/`Cob`/`SolarCannon`); elites capped at `40%` max HP per bomb | Instant-ash & Cob-cannon loop cheese | Sustained single-lane/multi-lane DPS (`BlueGatling`, `FrostfireTri`, `BloodGloom`) |
| `1<<7` | `AFFIX_OVERCLOCK_BOSS` | **统领超频** / Overclocked Command | Flag/Boss waves only: Warcry `-25%` CD, Flag Bearer barrier `+25%`, AdaptiveBoss window `220 cs` | Slow attrition comps | Hold `[E]` + `[R]` burst for post-phase resistance reset window! |

### 3.3 Deterministic Power-Spike Director (Counter-Selection Formula)

Executed **exclusively** inside `Board::SpawnZombieWave()` right when a Flag Wave begins (never per-tick, never uses wall clock!):

```cpp
// Deterministic board power score (exact integer math — identical on x64/x86/ARM64/WASM!)
int ComputeBoardPowerScore(const Board* theBoard)
{
    int aScore = 0;
    int aFrostWeight = 0, aSustainWeight = 0, aBlastWeight = 0, aArmorCheckWeight = 0;
    for (Plant* aPlant : theBoard->mPlants)
    {
        if (!aPlant || aPlant->mDead || aPlant->mSquished || !aPlant->mIsOnBoard)
            continue;
        aScore += aPlant->mPlantLevel * 10;
        if (aPlant->mIsHero) aScore += 60;
        if (LevelingSystem::IsTier1Fusion(aPlant->mFusionType)) aScore += 35;
        if (LevelingSystem::IsTier2Ultimate(aPlant->mFusionType)) aScore += 90;
        // Build-signature counters tracked symmetrically for deterministic affix weights
        ...
    }
    return aScore;
}
```

- **Affix Selection Algorithm (`RollWaveAffixes`)**:
  1. Compute integer weights `w[0..7]` starting at base `10` (only include `AFFIX_OVERCLOCK_BOSS` if this wave spawns a Boss Hero; exclude `AFFIX_PHANTOM_FLANK` on Roof waves unless `Balloon` allowed).
  2. Add deterministic player-counter bonuses:
     - `Frost/Frostfire count >= 2` -> `w[FROST_WARD] += 25`
     - `SunShield/VampireFume/BloodGloom/Hero >= 2` -> `w[HEAL_BLOCK] += 25`
     - `Blast/Melon/SolarCannon/Cob >= 2` -> `w[SHATTER_PROOF] += 25`
     - `Pea/Gatling >= 3 && Magnet == 0` -> `w[IRON_PHALANX] += 20`
     - `UltimateCount >= 2` -> `w[HASTE_MARCH] += 15`, `w[SWARM_SURGE] += 15`
  3. **Fairness Anti-Lock Guard**: NEVER roll both `AFFIX_FROST_WARD` AND `AFFIX_SHATTER_PROOF` on `Standard` or `Hard` (only legal together on `Inferno`!). NEVER roll the exact same bit mask twice in a row when ≥2 legal pools remain.
  4. Pick `kMaxAffixes` distinct bits using **`Sexy::Rand(totalWeight)`** only (deterministic for `.dmo` v8!).
  5. **Power-Scaled Mutant Promotion**:
     - Extra Mutant chance bonus = `std::clamp((aPowerScore - 200) / 80, 0, 4) * 5%` (caps at `+20%`, never spirals into 100% mutant spam!).

---

## 4. Exact C++ Struct Fields, APIs & Hook Map

### 4.1 `src/Lawn/System/LevelingSystem.h` Additions

```cpp
// Serialized by numeric value in .v4 SAVE4_CHUNK_LEVELING Tags 13/14/15. NEVER renumber!
enum class DifficultyTier : uint8_t
{
	Standard = 0,
	Hard = 1,
	Inferno = 2,
	Abyss = 3 // Reserved; not selectable yet
};

enum class MutantZombieType : uint8_t
{
	None = 0,
	FrostplateElite = 1,
	BlackFootballVanguard = 2,
	BerserkFlagBearer = 3,
	MechaSummonerLord = 4,
	AdaptiveOverlordBoss = 5,
	Count = 6
};

enum class DamageBucket : uint8_t
{
	None = 0,
	Kinetic = 1,
	Cryo = 2,
	Blast = 3,
	PierceSpray = 4,
	Count = 5
};

enum WaveAffixFlag : uint32_t
{
	AFFIX_NONE           = 0U,
	AFFIX_FROST_WARD     = 1U << 0,
	AFFIX_HEAL_BLOCK     = 1U << 1,
	AFFIX_HASTE_MARCH    = 1U << 2,
	AFFIX_IRON_PHALANX   = 1U << 3,
	AFFIX_PHANTOM_FLANK  = 1U << 4,
	AFFIX_SWARM_SURGE    = 1U << 5,
	AFFIX_SHATTER_PROOF  = 1U << 6,
	AFFIX_OVERCLOCK_BOSS = 1U << 7
};
inline constexpr uint32_t WAVE_AFFIX_ALL_VALID_MASK = 0x000000FFU;

// Integer basis-point multipliers (10000 = 1.00x) for cross-platform determinism!
inline constexpr int DIFFICULTY_HP_BPS[3]    = { 10000, 13500, 18500 };
inline constexpr int DIFFICULTY_BITE_BPS[3]  = { 10000, 12000, 14500 };
inline constexpr int DIFFICULTY_SPEED_BPS[3] = { 10000, 10800, 11500 };
inline constexpr int DIFFICULTY_MASTERY_BPS[3] = { 10000, 12500, 16000 };
inline constexpr int DIFFICULTY_ENERGY_BPS[3]  = { 10000, 12000, 13500 };
inline constexpr int DIFFICULTY_MAX_AFFIXES[3] = { 1, 2, 3 };

inline constexpr int FROSTPLATE_DR_BPS = 5000;            // 50% dmg taken vs standard/non-blue cryo
inline constexpr int FROSTPLATE_BLUE_SHATTER_BPS = 25000; // 250% dmg taken vs Blue Frostfire
inline constexpr int BLACKFOOTBALL_AURA_RADIUS_X = 125;
inline constexpr int BLACKFOOTBALL_HEAL_SUPPRESS_PCT = 85;
inline constexpr int FLAGBEARER_AURA_RADIUS_MIN_X = -220;
inline constexpr int FLAGBEARER_AURA_RADIUS_MAX_X = 180;
inline constexpr int FLAGBEARER_MAX_BARRIER_TARGETS = 6;
inline constexpr int MECHASUMMONER_INTERVAL_CS[3] = { 900, 780, 660 };
inline constexpr int MECHASUMMONER_MAX_ALIVE[3]   = { 2, 2, 3 };
inline constexpr int MECHASUMMONER_MAX_TOTAL[3]   = { 6, 6, 8 };
inline constexpr int ADAPTIVE_BOSS_RESIST_CAP_BPS[3] = { 3000, 4000, 4500 };
inline constexpr int ADAPTIVE_BOSS_HIT_CAP_BPS[3]    = { 2000, 1500, 1500 };
inline constexpr int ADAPTIVE_BOSS_TICK_CAP_BPS = 2200;
inline constexpr int ADAPTIVE_BOSS_WINDOW_CS = 300;
inline constexpr int ADAPTIVE_BOSS_WINDOW_OVERCLOCK_CS = 220;
inline constexpr int ADAPTIVE_BOSS_PHASE2_PCT = 66;
inline constexpr int ADAPTIVE_BOSS_PHASE3_PCT = 33;

// Pure helper APIs
int ScaleByBps(int theValue, int theBps); // int64_t intermediate, round-half-away-from-zero
bool CanZombieBeMutant(ZombieType theType, MutantZombieType theMutant);
DamageBucket ClassifyProjectileDamageBucket(ProjectileType theProjType, ProjectileFusionEffect theEff);
DamageBucket ClassifySeedDamageBucket(SeedType theSeedType, PlantFusionType theFusion);
int GetDifficultyHpBps(DifficultyTier theTier);
int GetDifficultyBiteBps(DifficultyTier theTier);
int GetDifficultySpeedBps(DifficultyTier theTier);
std::string GetDifficultyLabel(DifficultyTier theTier);
std::string GetMutantName(MutantZombieType theMutant);
std::string GetMutantShortTag(MutantZombieType theMutant);
std::string GetWaveAffixName(WaveAffixFlag theFlag);
std::string GetWaveAffixShortDesc(WaveAffixFlag theFlag);
std::string GetDamageBucketShortTag(DamageBucket theBucket);
```

### 4.2 `src/Lawn/Zombie.h` Member Fields & Methods

Keep default member initializers matching existing `Zombie.h:169-188` style (`int32_t` / `uint8_t` / `bool` fixed-width types!):

```cpp
	// --- Zombie Evolution / Mutant & Adaptive Boss State (Iter #6+) ---
	LevelingSystem::MutantZombieType mMutantType = LevelingSystem::MutantZombieType::None;
	uint8_t                         mMutantFlags = 0U;          // bit0=frostplate_intact, bit1=aura_active, bit2=stagger_active, bit3=phase2_done, bit4=phase3_done
	uint8_t                         mAdaptivePhase = 0U;        // 0=non-boss, 1..3=active AdaptiveOverlordBoss phase
	LevelingSystem::DamageBucket    mBossAdaptResistBucket = LevelingSystem::DamageBucket::None;
	int32_t                         mMutantFrostplateHealth = 0;
	int32_t                         mMutantFrostplateMaxHealth = 0;
	int32_t                         mMutantBarrierHealth = 0;
	int32_t                         mMutantBarrierMaxHealth = 0;
	int32_t                         mMutantActionTimer = 0;     // Summon / Rally Barrier / Phase tick cooldown (cs)
	int32_t                         mMutantStaggerTimer = 0;    // Break / Disarm / Routed stagger countdown (cs)
	uint8_t                         mMutantSummonCount = 0U;    // Lifetime spawns cap for MechaSummonerLord
	int32_t                         mBossBucketDmg[4] = {};     // [Kinetic, Cryo, Blast, PierceSpray] rolling dmg
	int32_t                         mBossAdaptWindowTimer = 0;  // cs until next bucket decay & shift check
	int32_t                         mBossPhaseShieldTimer = 0;  // cs of phase-transition CC immunity
	int32_t                         mBossSingleHitTickAccum = 0;// Blast/Instant dmg cap accumulator (reset each tick)
	int32_t                         mBossAdaptResistBps = 0;    // 0..4500 integer basis points
	int32_t                         mBossPhaseEnrageTimer = 0;  // Phase 3 anti-stall timer (cs)
	int32_t                         mBossEnragePulseTimer = 0;  // Phase 3 pulse interval (transient; recomputed from phase if 0)
```

New public methods on `Zombie`:

```cpp
	void                            InitializeMutantArchetype(LevelingSystem::MutantZombieType theMutant);
	void                            UpdateMutantBehavior();
	bool                            IsFrostplateIntact() const;
	bool                            IsAntiHealAuraActive() const;
	bool                            HasStealableMetal() const;
	bool                            CanBeHypnotized() const;
	void                            OnMetalStripped();
	void                            BreakFrostplate(bool theFromMagnet);
	void                            StripBlackFootballAura(bool theFromMagnet);
	void                            ApplySquadRallyBarrier(int theAmount);
	void                            CleanupFlagSquad();
	void                            CleanupMutantSummons(bool theExplosionBacklash);
	void                            TrySummonMechaDrone();
	void                            UpdateAdaptiveBossState();
	void                            TriggerBossPhaseTransition(uint8_t theNewPhase);
	int                             FilterDamageForMutantAndAffix(int theDamage, unsigned int theDamageFlags, LevelingSystem::DamageBucket theBucket, bool theIsBlueFrostfire);
	void                            TakeDamageEx(int theDamage, unsigned int theDamageFlags, LevelingSystem::DamageBucket theBucket, bool theIsBlueFrostfire);
	void                            DrawMutantOverlay(Graphics* g, const ZombieDrawPosition& theDrawPos, int theAnchorCenterX, int& ioCursorY, int theAlpha);
	void                            DrawMutantGroundAura(Graphics* g, float theCenterX, float theCenterY, float theScale, int theAlpha);
```

### 4.3 `src/Lawn/Board.h` Minimal Additions

```cpp
	LevelingSystem::DifficultyTier  mDifficultyTier = LevelingSystem::DifficultyTier::Standard;
	bool                            mMutantSpawnsEnabled = true;
	uint32_t                        mActiveWaveAffixMask = 0U;
	int32_t                         mWavePowerScore = 0;
	int32_t                         mTotalMutantsSpawned = 0;
	int32_t                         mLastBossPhaseAnnouncedWave = -1; // optional runtime dedup (not needed on wire if Boss saves phase flags)

	bool                            HasWaveAffix(LevelingSystem::WaveAffixFlag theFlag) const;
	int                             ComputeBoardPowerScore() const;
	void                            RollWaveAffixes(int theWave, bool theSpawnsBoss);
	int                             GetHealSuppressionPctAt(int theCol, int theRow) const; // returns 0, 40, or 85
	int                             ApplyHealModifiers(int theCol, int theRow, int theRawHeal, bool theIsMilestoneBurst) const;
```

### 4.4 Exact Hook Map in `src/Lawn/Zombie.cpp`

| Hook Location | Line | Exact Change |
| :--- | :-: | :--- |
| `GetEffectiveZombieSpeedMult()` | `91` | Apply `DIFFICULTY_SPEED_BPS`, `AFFIX_HASTE_MARCH` (`+18%`), `BerserkFlagBearer` lane aura (`+28%`, max not stack!), and `mMutantStaggerTimer > 0` (`×0.65f` for routed/staggered) |
| `TriggerZombieKillRewards()` | `141` | Scale `aEnergy` by `DIFFICULTY_ENERGY_BPS[tier]`; award `+12/+14/+12/+16` base EN for Mutants `1..4` |
| `ZombieInitialize()` | `260` | Reset all new `mMutant*` / `mBoss*` fields cleanly to defaults (mirrors lines `346-365`) |
| `UpdatePlaying()` | `4747` | Top of tick: reset `mBossSingleHitTickAccum = 0`; decrement `mMutantStaggerTimer`; call `UpdateMutantBehavior()` when alive & on board & `!mMindControlled`; skip `UpdateActions()`/`UpdateZombiePosition()` while `FrostplateElite`/`BlackFootball` is stunned (`mMutantStaggerTimer > 0`) |
| `Draw()` / `DrawReanim()` tint | `5942` | Apply crisp archetype color overrides/additive glows (Frostplate cyan, BlackFootball obsidian, FlagBearer crimson-gold, Mecha teal, Adaptive phase shimmer) *below* `mJustGotShotCounter` flash so hit feedback stays punchy! |
| `StartMindControlled()` | `7227` | Check `if (!CanBeHypnotized()) return;` instead of `if (mIsBossHero) return;`; also call `CleanupFlagSquad()`, `CleanupMutantSummons(false)`, clear `mMutantFrostplateHealth = 0` / aura bit |
| `EatPlant()` | `7301` | Replace `!mIsBossHero` with `!CanBeHypnotized()`; scale `aDmgMult` by `DIFFICULTY_BITE_BPS`, Flag Bearer aura (`+15%`), BlackFootball (`+30%` helm on), Adaptive Phase 3 (`+25%`/`+35%`) |
| `DieNoLoot()` | `7791` | Call `CleanupFlagSquad()` (for `BerserkFlagBearer`) and `CleanupMutantSummons(true)` (for `MechaSummonerLord` & `AdaptiveOverlordBoss`) |
| `ApplyChill()` | `7895` | If `HasWaveAffix(AFFIX_FROST_WARD)`, halve `aChillTime` (floor `150 cs`) |
| `DropShield()` | `7915` | If `mMutantType == FrostplateElite && IsFrostplateIntact()` (Door chassis), call `BreakFrostplate(false)` |
| `DropHelm()` | `8042` | If `mMutantType == FrostplateElite && IsFrostplateIntact()`, call `BreakFrostplate(false)`. If `mMutantType == BlackFootballVanguard`, call `StripBlackFootballAura(false)` |
| `TakeBodyDamage()` | `8255` | Guard `ZOMBIE_CATAPULT` `DAMAGE_SPIKE`: if `mMutantType == MechaSummonerLord`, deal `max(dmg, maxHp/3)` & delay summon `+250 cs` instead of 1-shotting! |
| `TakeDamage()` | `8352` | Keep signature unchanged (forward to `TakeDamageEx(dmg, flags, DamageBucket::None, false)` for legacy callers); `TakeDamageEx()` runs `FilterDamageForMutantAndAffix()` -> **Barrier** (bypassed by `DAMAGE_SPIKE` / `AbsoluteZero`) -> **Frostplate** -> `TakeFlying`/`TakeShield`/`TakeHelm`/`TakeBody` |
| `CanBeChilled()` | `8414` | Return `false` if `IsFrostplateIntact()` or `mBossPhaseShieldTimer > 0` |
| `CanBeFrozen()` | `8440` | Automatically inherits `CanBeChilled() == false` -> blocks freeze & `ApplyButter()` cleanly! |
| `HitIceTrap()` | `8767` | If `HasWaveAffix(AFFIX_FROST_WARD)`, cap `mIceTrapCounter` to `200 cs` (half duration) |
| `MowDown()` | `8943` | Bypasses ALL barriers/caps; calls `CleanupFlagSquad()` & `CleanupMutantSummons(true)` |
| `ApplyBurn()` | `9053` | Expand check: `if (mBodyHealth >= 1800 || mZombieType == ZOMBIE_BOSS || mIsBossHero || mMutantType == AdaptiveOverlordBoss)` -> `TakeDamageEx(1800, 18U, DamageBucket::Blast, false); return;` |
| `DrawShadow()` | `9952` | Invoke `DrawMutantGroundAura()` for Frostplate ring, BlackFootball anti-heal `3×3` crimson-violet ellipse, Mecha gear beacon, and FlagBearer rally chevron |
| `DrawLevelOverlay()` | `11285` | Invoke `DrawMutantOverlay()` (Frostplate bar, Barrier segment, Boss Phase pips, Adaptive Resist crest, Flag Bearer chevron) |
| `PromoteToBossHero()` | `11600` | When `mBoard->mMutantSpawnsEnabled`, promote to `AdaptiveOverlordBoss` (`mAdaptivePhase = 1`, `mBossAdaptWindowTimer = ADAPTIVE_BOSS_WINDOW_CS`) |
| `ApplyFusionKnockback()` | `11621` | Block knockback if `IsFrostplateIntact()` or `(mMutantType == BlackFootballVanguard && mHelmType == HELMTYPE_FOOTBALL)` or `mMutantType == AdaptiveOverlordBoss` |
| `TriggerBossWarcry()` | `11654` | Scale cooldown by Phase (`1000 / 800 / 700` cs) and `AFFIX_OVERCLOCK_BOSS` (`-25%`) |

### 4.5 `Plant.cpp` / `Projectile.cpp` Integration Points (Minimal & Clean)

1. **`Projectile.cpp` impact sites**: Pass `ClassifyProjectileDamageBucket(mProjectileType, mFusionEffect)` and `aIsBlueFrostfire` (true for `BlueFrostfire`, `MagmaMelon`, `UltimateBlueGatling`, `UltimateFrostfireTri`, `UltimateFrostfireMelon`) into `aZombie->TakeDamageEx(...)`.
2. **`Plant.cpp` Magnet pull (`3571-3646`)**: Replace inline `aHasMetal` with `aZombie->HasStealableMetal()`, and after stripping invoke `aZombie->OnMetalStripped()`. (Covers `Magnet-shroom`, `MagnetNut`, and `UltimateSolarMagnetAegis` in one spot!)
3. **`Plant.cpp` all 11 heal call sites**: Route through `int aHealed = mBoard->ApplyHealModifiers(mPlantCol, mRow, aRawHeal, aIsMilestoneBurst);` so `BlackFootballVanguard` (`-85%`) and `AFFIX_HEAL_BLOCK` (`-40%`) work uniformly with zero missed fusions.

---

## 5. Portable Save Format `.v4` TLV Extension Plan

`SAVE4_CHUNK_LEVELING = 21` (`SaveGame.cpp:1962-1988`) already reserves Tags `13` & `14` per `GDD-EPIC-006` Section 6.2. **Tags `1..11` stay 100% byte-identical!**

```cpp
// In SaveGame.cpp — enum LevelingFieldIdV4 : uint32_t (NEVER renumber existing IDs!)
	LEVELING_FIELD_DIFFICULTY_AFFIXES = 13,   // 16B singleton
	LEVELING_FIELD_MUTANT_ZOMBIES     = 14,   // u32 count + count * 33B sparse array
	LEVELING_FIELD_ADAPTIVE_BOSS      = 15    // u32 count + count * 40B sparse array
```

### 5.1 Exact Little-Endian Wire Layouts (Zero Raw Struct Dumps!)

#### Tag `13` — `LEVELING_FIELD_DIFFICULTY_AFFIXES` (`16` bytes fixed)

| Offset | Size | Type | Field | Validation / Default (Old `.v4`) |
| :-: | :-: | :--- | :--- | :--- |
| `0` | `1` | `u8` | `difficulty_tier` | `0..2` (`>= 3` clamp to `0`); default `0` (`Standard`) |
| `1` | `1` | `u8` | `mutant_flags` | bit `0` = `mMutantSpawnsEnabled`; bits `1..7` masked `0`; default `1` |
| `2` | `2` | `u16` | `reserved` | must be ignored on read / written `0` |
| `4` | `4` | `u32` | `active_wave_affix_mask` | mask with `WAVE_AFFIX_ALL_VALID_MASK`; default `0` |
| `8` | `4` | `i32` | `wave_power_score` | clamp `>= 0`; default `0` |
| `12` | `4` | `i32` | `total_mutants_spawned` | clamp `>= 0`; default `0` |

**Omission Rule**: Omitted whenever `difficulty_tier == Standard && mMutantSpawnsEnabled && active_wave_affix_mask == 0 && wave_power_score == 0 && total_mutants_spawned == 0` -> preserves vanilla `.v4` saves identically!

#### Tag `14` — `LEVELING_FIELD_MUTANT_ZOMBIES` (`4 + count * 33` bytes)

Written **only** for alive zombies where `mMutantType != None || mMutantBarrierHealth > 0 || mMutantStaggerTimer > 0` (so allies carrying a Flag Bearer's barrier/stagger persist cleanly mid-wave!).

| Offset | Size | Type | Field | Validation |
| :-: | :-: | :--- | :--- | :--- |
| `0` | `4` | `u32` | `zombie_id` | Resolve via `mZombies.DataArrayTryToGet`; skip dead/missing |
| `4` | `1` | `u8` | `mutant_type` | `0..5` (`MutantZombieType::Count - 1`); reject invalid tag |
| `5` | `1` | `u8` | `mutant_flags` | mask `0x1F` |
| `6` | `1` | `u8` | `adaptive_phase` | clamp `0..3` |
| `7` | `1` | `u8` | `adaptive_resist_bucket` | `0..4` (`DamageBucket::Count - 1`) |
| `8` | `4` | `i32` | `frostplate_health` | clamp `0..frostplate_max_health` |
| `12` | `4` | `i32` | `frostplate_max_health` | clamp `>= 0` |
| `16` | `4` | `i32` | `barrier_health` | clamp `0..barrier_max_health` |
| `20` | `4` | `i32` | `barrier_max_health` | clamp `>= 0` |
| `24` | `4` | `i32` | `mutant_action_timer` | clamp `>= 0` |
| `28` | `4` | `i32` | `mutant_stagger_timer` | clamp `>= 0` |
| `32` | `1` | `u8` | `summon_count` | clamp `0..32` |

*Byte sum check*: `4 + 1 + 1 + 1 + 1 + 4 + 4 + 4 + 4 + 4 + 4 + 1 = 33` bytes (`LEVELING_MUTANT_ZOMBIE_RECORD_SIZE = 33U`).

#### Tag `15` — `LEVELING_FIELD_ADAPTIVE_BOSS` (`4 + count * 40` bytes)

Written **only** for alive `AdaptiveOverlordBoss` zombies (`0..1` per board typical):

| Offset | Size | Type | Field | Validation |
| :-: | :-: | :--- | :--- | :--- |
| `0` | `4` | `u32` | `zombie_id` | Resolve via `DataArrayTryToGet` |
| `4` | `4` | `i32` | `bucket_dmg_kinetic` | clamp `>= 0` |
| `8` | `4` | `i32` | `bucket_dmg_cryo` | clamp `>= 0` |
| `12` | `4` | `i32` | `bucket_dmg_blast` | clamp `>= 0` |
| `16` | `4` | `i32` | `bucket_dmg_pierce` | clamp `>= 0` |
| `20` | `4` | `i32` | `adapt_window_timer` | clamp `>= 0` |
| `24` | `4` | `i32` | `phase_shield_timer` | clamp `>= 0` |
| `28` | `4` | `i32` | `single_hit_tick_accum` | clamp `>= 0` |
| `32` | `4` | `i32` | `adapt_resist_bps` | clamp `0..4500` |
| `36` | `4` | `i32` | `phase_enrage_timer` | clamp `>= 0` |

*Byte sum check*: `4 + 9 * 4 = 40` bytes (`LEVELING_ADAPTIVE_BOSS_RECORD_SIZE = 40U`).

### 5.2 `scripts/pvzp-v4-converter.py` Synchronization

Mirror exact constants & tuples in `pvzp-v4-converter.py` (following lines `1764-1836` style):
- `LEVELING_DIFFICULTY_AFFIXES_SIZE = 16`
- `LEVELING_MUTANT_ZOMBIE_RECORD_SIZE = 33` (`LEVELING_MUTANT_ZOMBIE_FIELDS`)
- `LEVELING_ADAPTIVE_BOSS_RECORD_SIZE = 40` (`LEVELING_ADAPTIVE_BOSS_FIELDS`)
- Unknown/missing tags `13..15` on older `.v4` saves MUST parse cleanly and omit on re-export when default.
- Add `ShouldWriteLevelingChunkV4()` checks for `mDifficultyTier != Standard || mActiveWaveAffixMask != 0 || any mMutantType != None || mMutantBarrierHealth > 0 || mMutantStaggerTimer > 0`.

---

## 6. `.dmo` v8 Determinism & Cross-Platform Guarantees

1. **Zero Wall-Clock Dependencies**: No `GetNowTime()`, `GetLocalTime()`, `std::chrono`, or frame-time deltas anywhere in spawn/affix/adaptive logic. Every timer counts discrete **`100 Hz` ticks** (`cs`).
2. **Engine RNG Only**: All mutant promotion rolls, drone lane picks, and `RollWaveAffixes()` choices call **`Sexy::Rand()`** exclusively — never `rand()` or `std::mt19937` unseeded.
3. **Integer Basis-Point Math (Zero FP Drift across x64/x86/ARM64/WASM)**:
   - All armor DR, Frostplate shatter, Difficulty HP/Bite/Speed, Adaptive resistance (`0..4500` bps), single-hit/per-tick caps, and power-score thresholds use **`int32_t`/`int64_t` integer arithmetic** via `LevelingSystem::ScaleByBps()`.
   - Speed multiplier application inside `GetEffectiveZombieSpeedMult()` uses fixed float literals identical to existing `Zombie.cpp:99-111`.
4. **Canonical Entity Iteration & Tie-Breaking**:
   - `BerserkFlagBearer` barrier target selection sorts candidates deterministically by `(abs(dx), ZombieID)`.
   - `AdaptiveOverlordBoss` bucket tie-break picks the lowest `DamageBucket` enum index (`Kinetic < Cryo < Blast < PierceSpray`).
   - `MechaSummonerLord` picks adjacent drone row deterministically from `Sexy::Rand(validRowCount)` over ascending row order.
5. **Vanilla `.dmo` v8 Parity**:
   - When `mLevelSystemEnabled == false` (every vanilla recording), `UpdateMutantBehavior()`, `RollWaveAffixes()`, and `FilterDamageForMutantAndAffix()` early-return on line 1 without consuming ANY `Sexy::Rand()` calls!
   - When `mDifficultyTier` changes via UI, lock `mDifficultyTier` at **level start** (snapshot before wave 0) so mid-demo changes cannot desync recorded inputs.
6. **Memory & `PVZP_LOW_MEMORY` Compliance**:
   - Zero new persistent textures, shaders, or audio streams!
   - Ground aura rings & rally tethers use lightweight GL-batched `LevelingVfx` quads/lines (automatically skipped when `mZombieFade <= 0`, offscreen, or `IsZombieHiddenForOverlay()`).

---

## 7. Downstream Team Handoffs & Acceptance Tests

| Owner Agent | Files Touched | Exact Scope |
| :--- | :--- | :--- |
| **`pvz-engine-core`** | `src/Lawn/System/LevelingSystem.h/.cpp` | Add `DifficultyTier`, `MutantZombieType`, `DamageBucket`, `WaveAffixFlag`, integer BPS constants, `ScaleByBps`, `CanZombieBeMutant`, `ClassifyProjectileDamageBucket`, CN/EN localization strings |
| **`pvz-combat-zombies`** | `src/Lawn/Zombie.h/.cpp` | Implement 5 mutant archetypes, `TakeDamageEx` cascade, `ApplyBurn` Boss fix, `DAMAGE_SPIKE` Summoner cap, `HasStealableMetal`/`CanBeHypnotized`, `DrawMutantOverlay`/`DrawMutantGroundAura`, safe follower cleanup |
| **`pvz-board-core`** | `src/Lawn/Board.h/.cpp` | Add `mDifficultyTier`, `mActiveWaveAffixMask`, `ComputeBoardPowerScore()`, `RollWaveAffixes()`, `ApplyHealModifiers()`, Mutant spawn hooks in `SpawnZombieWave()`, Wave Affix banner & F1 Codex summary |
| **`pvz-combat-plants`** | `src/Lawn/Plant.cpp`, `src/Lawn/Projectile.cpp` | Pass `DamageBucket` + `isBlueFrostfire` to `TakeDamageEx()`; route Magnet pull via `HasStealableMetal`/`OnMetalStripped`; route 11 heal call sites via `Board::ApplyHealModifiers()` |
| **`pvz-save-demo`** | `src/Lawn/System/SaveGame.cpp`, `scripts/pvzp-v4-converter.py` | Add Tags `13` (`16B`), `14` (`33B/rec`), `15` (`40B/rec`) to `SAVE4_CHUNK_LEVELING`; backward-compat defaults; full converter sync |
| **`pvz-ui-widgets`** | Pre-level / Options dialog (`Board.cpp` / `ChallengeScreen` / Options) | Touch-friendly 3-button Difficulty selector (`标准 / 困难 / 炼狱`, `>= 40px` tap target) + compact active Wave Affix badge strip |
| **`pvz-test-engineer`** | `tests/*` | Implement all 10 automated checks below |
| **`pvz-qa-verifier`** | Read-only audit | Verify MSVC x64/x86 clean build, zero `.dmo` RNG drift when disabled, `.v4` roundtrip, 5-row/6-row Zomboss safety, and CN/EN visual telegraph readability |

### Mandatory Automated Acceptance Tests (`CTest` + Python Converter)

1. **Frostplate Counter-Play**: Non-blue `SnowPea`/`Pea` deals `50%` and cannot chill/freeze while intact; `BlueFrostfire` deals `250%` shatter dmg; `MagnetNut` strips metal & breaks plate + sets `mMutantStaggerTimer == 180`; chill/freeze immediately works after break.
2. **BlackFootball Anti-Heal Aura**: `SunShield`/`VampireFume`/`Hero` aura heals drop by `85%` within `±125px, ±1 row` while helmet intact; Magnet-strip or helmet break restores `100%` healing immediately; combined `AFFIX_HEAL_BLOCK` never drops heal below `0` (capped at `85%`).
3. **FlagBearer Rally & Rout**: Applies `+28%` speed & barrier to up to `6` lane allies (non-stacking across 2 bearers); `DAMAGE_SPIKE` bypasses barrier; killing/charring/hypnotizing Flag Bearer clears all ally barriers & applies `150 cs` stagger.
4. **MechaSummoner Spike Cap & Cleanup**: `ZOMBIE_CATAPULT` summoner survives 1 & 2 `DAMAGE_SPIKE` hits (dies on 3rd); caps live drones at `mFollowerZombieID` limit (`2`/`3`); zero dangling `ZombieID`s after death/mow/hypno; never spawns land drones into Pool rows.
5. **AdaptiveBoss Phases & Anti-Cheese**: `ApplyBurn()` below `1800 HP` does **not** instant-kill; single hit capped (`15%` Hard/Inferno, `20%` Standard); same-tick dual bombs capped at `22%`; `>= 45%` rolling damage bucket shifts resistance deterministically; Phase 2 (`66%`) & Phase 3 (`33%`) cleanse CC, reset buckets, grant barrier, and spawn escorts; `MowDown()` still 1-shots cleanly.
6. **Difficulty & Affix Director Determinism**: Identical board + RNG seed yields identical `ComputeBoardPowerScore()`, `mActiveWaveAffixMask`, and Mutant spawns across two runs; `AFFIX_FROST_WARD` + `AFFIX_SHATTER_PROOF` never co-occur on `Standard`/`Hard`; `I, Zombie` / `Scary Potter` / `Zen Garden` / vanilla `mLevelSystemEnabled == false` run with `0` extra RNG calls.
7. **Dr. Zomboss 5-Row/6-Row Guard**: `ZOMBIE_BOSS` never receives `mMutantType`; `BossCanStompRow()` stays bounds-safe under `Hard`/`Inferno`.
8. **`.v4` Tags `13/14/15` Roundtrip & Legacy Load**: Old `.v4` save without Tags `13..15` loads cleanly as `Standard`/`None`; save containing all 5 archetypes + Barrier allies + mid-Phase-2 AdaptiveBoss roundtrips bit-for-bit in both C++ `SaveGame` and `scripts/pvzp-v4-converter.py`.
9. **Hypnosis & Knockback Safety**: `CanBeHypnotized()` returns `false` for `AdaptiveOverlordBoss`; `ApplyFusionKnockback()` is rejected for intact `FrostplateElite`, helmeted `BlackFootballVanguard`, and `AdaptiveOverlordBoss`.
10. **Byte-Size Static Asserts**: Verify `ScaleByBps`, `LEVELING_DIFFICULTY_AFFIXES_SIZE == 16`, `LEVELING_MUTANT_ZOMBIE_RECORD_SIZE == 33`, `LEVELING_ADAPTIVE_BOSS_RECORD_SIZE == 40`, and `WAVE_AFFIX_ALL_VALID_MASK == 0xFF`.
