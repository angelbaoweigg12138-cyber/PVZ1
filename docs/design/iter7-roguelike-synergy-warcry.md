<!-- SPDX-License-Identifier: LGPL-3.0-or-later -->

# M7 Design Spec — Beyond Fusion 4.2: Relics, Synergy Bonds, Entry Warcries & New Mutants

- **Classification**: New Content / Toggleable Feature (active only when `Board::IsLevelSystemActive()`, i.e. `mLevelSystemEnabled && !mApp->mPlayingDemoBuffer && IsLevelingAllowedInGameMode(mApp->mGameMode)`). Default vanilla Adventure saves remain untouched.
- **M6 Baseline**: `src/Lawn/System/LevelingSystem.h` (`PlantFusionType 1..21`, `Count=22`; `MutantZombieType 1..5`, expanded to `1..7`, `Count=8`; `DifficultyTier 0..2`; `SkillComboId 0..6`; `MAX_TACTICAL_ENERGY=150`; `MAX_HERO_PLANTS=2`; `COMMAND_ORDER_COOLDOWN_CS=800`; `COMBINED_MIN_INTERVAL_MULT=0.30f`; `SAVE4_CHUNK_LEVELING=21`, existing TLV tags `1..15`).
- **Timebase**: `100 ticks = 1.0s` (`cs`). All RNG uses `Sexy::Rand` for determinism; all wall-clock unused.
- **Platform Cadence**: Phase 1 Windows PC build/verify first; Phase 2 Android/iOS touch & asset sync only on explicit trigger (all UI specs below are touch-ready from day 1).

---

## 1. Bilateral Roguelike Relics (`RoguelikeRelicId 1..12`, `Count = 13`)

### 1.1 Contract & Enum

```cpp
enum class RoguelikeRelicId : uint8_t
{
    None = 0,
    // Archetype I: Frostfire (1..3)
    CryoChain = 1,
    BlueFlameOverload = 2,
    PermafrostMark = 3,
    // Archetype II: Fortress (4..6)
    ThornVampirism = 4,
    MagnetPulseGrid = 5,
    UnbreakableWill = 6,
    // Archetype III: Solar / Hero (7..9)
    SolarDynamo = 7,
    LordAscension = 8,
    EvolutionSubsidy = 9,
    // Archetype IV: Bilateral Pacts (10..12 — Risk + Reward)
    BloodMoonPact = 10,
    EliteHunterBounty = 11,
    GlassCannonSurge = 12,
    Count = 13
};

inline constexpr int MAX_ACTIVE_RELICS = 6;
inline constexpr int RELIC_DRAFT_CHOICES = 3;
inline constexpr int RELIC_SKIP_ENERGY_BONUS = 50;
inline constexpr int RELIC_CAP_CONSOLATION_EN = 40;
inline constexpr int RELIC_CAP_CONSOLATION_SUN = 100;
```

### 1.2 Trigger Timing, Persistence & Draft Rules

| Rule | Specification |
| :--- | :--- |
| **Wave 1 Trigger** | Fires immediately after the first spawn on `mCurrentWave == 0` when `mApp->IsSurvivalMode()` (Normal/Hard/Endless) **OR** `mDifficultyTier != DifficultyTier::Standard` (Hard/Inferno). Triggers again on Wave 1 of each Survival repick stage (`mChallenge->mSurvivalStage` increments). |
| **Flag Wave Trigger** | Fires on every `mCurrentWave > 0 && IsFlagWave(mCurrentWave)` in ALL leveling-enabled modes (Adventure, Survival, standard Challenges). |
| **Deduplication Key** | `mRelicLastOfferedStageWave = (aSurvivalStage << 16) | (mCurrentWave + 1)` — prevents double-offering on save/reload or mid-wave re-entry. |
| **Max Active Cap** | `MAX_ACTIVE_RELICS = 6` (tracked in `uint16_t mActiveRelicsMask`, bits `1..12`; bit `0` unused). Once 6 relics are owned, Flag Waves skip the modal and grant **`+40 EN` + `+100 sun`** consolation toast. Relics persist across Survival stages. |
| **Draft Selection** | Offers up to `3` distinct unowned IDs via `Sexy::Rand`. Cap **at most 1 Bilateral Pact (`10..12`)** per 3-card draft unless `<= 2` non-pact unowned relics remain. Never offers owned relics. |
| **Skip Option** | Optional `"跳过 (+50 能量)" / "Skip (+50 EN)"` button closes modal without consuming a relic slot (`EN` capped at `150`). |
| **Pause & Input** | Auto-pauses simulation while `mRelicDraftOpen`. PC: click or keys `1/2/3` (`Esc` does NOT dismiss to prevent accidental skips; `S` skips). Touch (iOS/Android): full-card tap targets (`>= 180x210` virtual px / `>= 48dp`), zero hover-only info, safe-area inset aware. Draft UI auto-restores cleanly if suspended mid-draft. |
| **Demo / Non-Leveling** | Disabled when `mApp->mPlayingDemoBuffer != nullptr` or `!IsLevelingAllowedInGameMode()`. |

### 1.3 Complete 12-Relic Balance & Bilingual Copy Table

| ID | Enum | 中文名 / EN Name | Archetype | Exact Mechanic & Formula | Cap / Edge Case | Tooltip (CN / EN) |
| :-: | :--- | :--- | :--- | :--- | :--- | :--- |
| 1 | `CryoChain` | 冰霜连锁 / Cryo Chain | Frostfire | Killing a Chilled (`mChilledCounter > 0`) or Frozen (`mIceTrapCounter > 0`) zombie emits a `95px` frost burst (`40` dmg, `DAMAGE_BYPASSES_SHIELD`, `400 cs` Chill). | Global cap `6 bursts / 100 cs`; chain kill recursion depth max `2`. Frostplate still blocks Freeze (not Chill). | 击杀冰冻/减速僵尸引发95px冰爆(40伤+减速4秒) / Chilled/frozen kills burst 95px for 40 dmg & 4s chill |
| 2 | `BlueFlameOverload` | 蓝焰超载 / Blue Flame Overload | Frostfire | Frostfire/Blue-Fire sources (`BlueFrostfire`, `FrostFlame`, `BlueTorch`, `MagmaMelon`, `UltimateBlueGatling`, `UltimateFrostfireTri`, `UltimateFrostfireMelon`) deal **`+45%` dmg** (`1.45f`) vs targets with total HP ratio `> 75%`, AND **replace** base `2.5x` Frostplate dmg mult with **`3.0x`**. | HP ratio sums flying+shield+helm+body+frostplate current/max. Does NOT stack multiplicatively with base `2.5x`. | 蓝焰对高血(>75%)增伤45%，破霜甲倍率升至3倍 / Blue Fire deals +45% vs >75% HP & 3x Frostplate dmg |
| 3 | `PermafrostMark` | 永冻易伤 / Permafrost Mark | Frostfire | Frozen (`mIceTrapCounter > 0`) targets take **`+30%` dmg** from ALL sources (`1.30f`); all applied `mIceTrapCounter` durations **`+50%`** (`* 1.50f`). | Respects Frostplate freeze immunity until plate shatters. Applies to Ice-shroom, Absolute Zero, Glacial Spike, Warcry freezes. | 冰冻目标承受全部伤害+30%，冻结时间延长50% / Frozen foes take +30% all dmg & freeze lasts +50% |
| 4 | `ThornVampirism` | 荆棘汲血 / Thorn Vampirism | Fortress | All nut/iron thorns & spike damage (`Wall-nut`/`Tall-nut`/`SunShield`/`ArmorPea`/`MagnetNut`/`IronChomper`/`Spikeweed`/`Spikerock`/`FrostSpike`/`Ultimate*`) **`×2.0`**; heals dealing plant for **`25%`** of actual thorns dmg dealt. | Respects Black-Iron Vanguard Anti-Heal aura (`0` heal if active). Cap `30 HP / 100 cs` per plant. No heal if plant dead. | 荆棘/地刺伤害翻倍，并汲取25%伤害回复自身 / 2x thorns/spike dmg & heal 25% of thorns dmg dealt |
| 5 | `MagnetPulseGrid` | 磁暴电网 / Magnet Pulse Grid | Fortress | Every successful metal strip, Frostplate break, or `SiegeDemolisher` core disarm in `Plant::MagnetShroomAttactItem` (incl. `MagnetNut`, `UltimateSolarMagnetAegis`, `UltimateGlacialSpike`) unleashes a full-row EMP arc (`[mX - 60, BOARD_WIDTH + 40]`, `mRow`) dealing **`120` dmg** (`DAMAGE_BYPASSES_SHIELD`) + **`180 cs` stun**. | Per-plant CD `50 cs`; Boss/Adaptive Overlord stun capped at `90 cs`. Does not re-trigger itself. | 每次磁吸拆解释放整行120伤EMP并眩晕1.8秒 / Magnet pulls fire a full-row 120-dmg EMP & 1.8s stun |
| 6 | `UnbreakableWill` | 钢铁意志 / Unbreakable Will | Fortress | Non-instant plant dropping below **`35%` `mPlantMaxHealth`** gains a **`400 cs` (`4.0s`) `60%` DR shield** (`dmg *= 0.40f`). Non-crush lethal hit crossing from `>= 35%` to `<= 0` clamps HP to `1` and triggers shield. | Per-plant CD `2000 cs` (`20.0s`). Zomboni/Gargantuar instant crush bypasses 1-HP save (DR still applies if shield already active). | 生命跌破35%获4秒60%减伤护盾(冷却20秒) / Below 35% HP gain 4s 60% DR shield (20s CD) |
| 7 | `SolarDynamo` | 日曜引擎 / Solar Dynamo | Solar/Hero | Every **`150` sun collected** (manual/auto coin pickup or `SunPea`/kill sun drop) grants **`+10 EN`** (capped at `150`) and heals lowest-HP-ratio live Hero (fallback: lowest-HP-ratio live non-instant plant) for **`20%` `mPlantMaxHealth`**. | Excludes start-of-level sun, seed refunds, and consolation sun. Respects Anti-Heal. Remainder stored in `mRelicSolarAccum`. | 每收集150阳光获+10能量并治疗最低血量英雄20% / Every 150 sun collected: +10 EN & heal lowest Hero 20% |
| 8 | `LordAscension` | 领主觉醒 / Lord Ascension | Solar/Hero | Raises Hero plant cap **`2 → 3`** (`GetMaxHeroPlants()`), AND halves `[R]` Command Order cooldown **`800 cs → 400 cs`** (`4.0s`). | Cost remains `COMMAND_ORDER_COST = 25`. Existing Hero rules unchanged. | 英雄上限2→3，且[R]号令冷却减半至4秒 / Max Hero plants 2→3 & [R] Command Order CD halved to 4s |
| 9 | `EvolutionSubsidy` | 进化补贴 / Evolution Subsidy | Solar/Hero | Tier-2 Ultimate evolution extra sun surcharge **`-40%`** (`50→30, 75→45, 100→60, 125→75, 150→90, 175→105, 200→120, 225→135, 250→150, 300→180, 325→195`), AND Tier-1/Tier-2 fused plants gain **`+35%` XP** (`* 1.35f`). | Stacks multiplicatively with `BloodMoonPact` (`2.70x` XP). Exact integer outputs (all vanilla surcharges are multiples of 25). | 二阶进化额外阳光-40%，融合/究极植物经验+35% / Ultimate sun surcharge -40% & fused plants +35% XP |
| 10 | `BloodMoonPact` | 血月契约 / Blood Moon Pact | **Bilateral Pact** | **Penalty**: ALL non-immune zombies **`+15%` move speed** (`* 1.15f`). **Reward**: ALL plant direct/splash/spray/spike/thorn hits gain **`+25%` crit chance** (`Sexy::Rand(100) < 25` → **`2.0x` dmg** + gold pop) AND ALL plants earn **`2.0x` XP**. | Excludes instant-kill eats/ash from crit roll. Stacks multiplicatively with speed buffs. Red moon HUD tint badge. | 【契约】僵尸移速+15%｜全植物25%暴击且双倍经验 / [Pact] Zombies +15% spd | Plants +25% crit & 2x XP |
| 11 | `EliteHunterBounty` | 巨兽悬赏 / Elite Hunter Bounty | **Bilateral Pact** | **Penalty**: **`+25` percentage points** Mutant Elite spawn chance (cap `100%`) and **`+1` max Mutant per Flag Wave**. **Reward**: Killing ANY Mutant (`mMutantType != None`) drops **`+150` sun** (`3x50` big suns), grants **`+30 EN` bonus** (cap `150`), and grants **`+1` instant Level** (full heal + VFX) to the lowest-Lv live plant. | Instant +1 Lv skips instant-ash/Lily Pad/Flower Pot if other plants exist; tie-break rightmost col (frontline). Stops at Lv.5. | 【契约】变异精英率+25%｜击杀爆150阳光+30能量+最低级植物+1级 / [Pact] +25% Mutant rate | Kill: +150 sun, +30 EN, +1 Lv |
| 12 | `GlassCannonSurge` | 狂暴超频 / Glass Cannon Surge | **Bilateral Pact** | **Penalty**: ALL zombies deal **`+20%` bite/melee dmg** (`* 1.20f`). **Reward**: ALL attacking plants fire **`+30%` faster** (interval `* 0.7692308f`, respecting `0.30f` floor) AND ALL splash/AoE radii expand **`+25%`** (`* 1.25f`). | Applies to projectiles, splashes, Gloom pulses, CryoChain, Warcry blasts, and Demolisher friendly-fire blast (NOT enemy death blast). Crush stays crush. | 【契约】僵尸啃咬+20%｜全植物射速+30%且溅射范围+25% / [Pact] Zombies +20% bite | Plants +30% fire rate & +25% AoE |

---

## 2. Active Lawn Synergy Bonds (`SynergyBondId 0..3`, `Count = 4`)

### 2.1 Counting & Lifecycle Contract

```cpp
enum class SynergyBondId : uint8_t
{
    FrostfireBond = 0,
    SolarAegisBond = 1,
    ShadowDevourBond = 2,
    ArtilleryBond = 3,
    Count = 4
};
inline constexpr int SYNERGY_COUNT = 4;
inline constexpr int SYNERGY_TIER1_REQ = 2;
inline constexpr int SYNERGY_TIER2_REQ = 4;
```

- **Dynamic Recompute**: Dirty-flagged `mSynergyDirty` recomputed on plant add/fuse/evolve/wake/sleep/death/load (`O(N)` over `mPlants`).
- **Eligibility**: Live (`!mDead`), awake (`!mIsAsleep`) plants. Each plant tile contributes at most **`+1` per distinct bond** (dual-theme hybrids like `FrostSpike` and `UltimateGlacialSpike` validly contribute `+1` to both `FrostfireBond` and `ShadowDevourBond`). Sleeping mushrooms require Coffee Bean to activate. Instant-ash bombs (`CherryBomb`, `Jalapeno`, `DoomShroom`) count **while armed on the lawn**, creating burst Artillery spikes.
- **HUD**: Compact 4-pip strip (grey `0-1`, glowing silver/blue `2-3`, radiant gold `4+`) with tap/click mini-popover showing active bonus + member count (safe on mobile).

### 2.2 Bond Roster & Tier Effects

| ID | Enum | 中文名 / EN Name | Qualifying Seeds | Qualifying Fusions (`PlantFusionType`) | 2-Piece Effect (Tier 1) | 4-Piece Effect (Tier 2) & Lag Cap |
| :-: | :--- | :--- | :--- | :--- | :--- | :--- |
| 0 | `FrostfireBond` | 冰焰双绝 / Frostfire | `SnowPea`, `WinterMelon`, `Torchwood`, `IceShroom` | `FrostFlame (4)`, `TwinFrost (5)`, `FrostSpike (8)`, `MagmaMelon (9)`, `BlueTorch (11)`, `FrostThreepeater (13)`, `UltimateBlueGatling (14)`, `UltimateFrostfireTri (15)`, `UltimateFrostfireMelon (16)`, `UltimateGlacialSpike (21)` | `+15%` dmg vs Chilled/Frozen targets; `BlueFrostfire` splash radius `+15%`. | **Thermal Shatter**: Every `6th` Frostfire/Chill hit triggers `90` AoE dmg (`70px`, `DAMAGE_BYPASSES_SHIELD`) + `+2 EN`. **Cap**: `10 procs/sec` (`+10 EN/sec` max). |
| 1 | `SolarAegisBond` | 圣光壁垒 / Solar Aegis | `Sunflower`, `TwinSunflower`, `WallNut`, `TallNut`, `MagnetShroom`, `GoldMagnet` | `SunPea (1)`, `ArmorPea (2)`, `SunShield (3)`, `MagnetNut (12)`, `UltimateSolarCannon (17)`, `UltimateSolarMagnetAegis (18)` | Member plants gain **`20%` DR** (`dmg *= 0.80f`); Magnet/Gold-Magnet cooldown **`-15%`**. | **Aegis Radiance**: Every **`400 cs` (`4.0s`)**, heal ALL member plants for **`6%` `mPlantMaxHealth`** (cap `200 HP`/plant, respects Anti-Heal) + **`+25` sun**. **Cap**: 1 pulse / `4.0s` globally. |
| 2 | `ShadowDevourBond` | 暗影吞噬 / Shadow Devour | `FumeShroom`, `GloomShroom`, `HypnoShroom`, `Chomper`, `Spikeweed`, `Spikerock` | `IronChomper (6)`, `FrostSpike (8)`, `VampireFume (10)`, `UltimateIronDevourer (19)`, `UltimateBloodGloom (20)`, `UltimateGlacialSpike (21)` | **`+20%` execute dmg** vs `< 50%` HP targets; Chomper/IronChomper/IronDevourer chew time **`-20%`**. | **Soul Harvest**: On kill by member plant (or on Spike/Fume tile), heal killer/nearest hurt plant in `180px` for **`12%` max HP** (cap `180 HP`, respects Anti-Heal) + fire **`80` shadow dmg** at nearest zombie in row within `140px`. **Cap**: `6 procs/sec` globally. |
| 3 | `ArtilleryBond` | 炮火连天 / Artillery | `CherryBomb`, `Jalapeno`, `DoomShroom`, `Repeater`, `GatlingPea`, `Threepeater`, `MelonPult`, `CobCannon` | `CherryPea (7)`, `MagmaMelon (9)`, `UltimateBlueGatling (14)`, `UltimateFrostfireTri (15)`, `UltimateFrostfireMelon (16)`, `UltimateSolarCannon (17)` | **`+15%` dmg** & **`+10%` splash radius** for all member plants. | **Barrage Protocol**: Every **`12` shots/volleys** fired launches a free **Mortar Mini-Shell** at highest-HP live zombie (`180` AoE dmg, `85px`, `DAMAGE_BYPASSES_SHIELD`). **Cap**: `1 shell / 120 cs` (`1.2s`) globally. |

---

## 3. Fusion & Ultimate Entry Warcry (`TriggerFusionEntryWarcry`)

- **Signature**: `void Board::TriggerFusionEntryWarcry(Plant* thePlant, LevelingSystem::PlantFusionType theFusion);`
- **Invocation**: Fires immediately upon Tier-1 fusion OR Tier-2 evolution completion (once per craft; NEVER on save load or demo playback).
- **Modifier Hooks**: Warcry blast radii scale with `GlassCannonSurge` (`* 1.25f`). Warcry freezes honor `PermafrostMark` (`+50%` duration, `+30%` vuln). Warcry Frostfire hits honor `BlueFlameOverload` (`3.0x` Frostplate dmg). Boss/Adaptive Overlord stuns cap at `50%` of listed duration.

### 3.1 Elemental Family Warcry Matrix (All `21/21` Fusions Covered)

| Family | Tier-1 Members | Tier-1 Warcry Effect (Instant) | Tier-2 Ultimate Members | Tier-2 Warcry Effect (Boosted) | VFX / SFX / Juice |
| :--- | :--- | :--- | :--- | :--- | :--- |
| **Cryo (寒冰)** | `TwinFrost (5)`, `FrostSpike (8)`, `FrostThreepeater (13)` | `140px` Frost Ring: **`90` dmg** (`DAMAGE_BYPASSES_SHIELD`) + `300 cs` Chill + `150 cs` Freeze. | `UltimateGlacialSpike (21)` | **Full-Row Glacier Surge** (row ±1 within `200px`): **`260` dmg** (`DAMAGE_BYPASSES_SHIELD`) + `600 cs` Chill + `320 cs` Freeze (breaks `ShadowPhantomRider` phase!). | Cyan shatter ring + `FOLEY_FROZEN`; T2 adds `4 cs` hitstop + `6px` shake. |
| **Frostfire (冰焰)** | `FrostFlame (4)`, `MagmaMelon (9)`, `BlueTorch (11)` | `160px` Dual Nova: **`140` dmg** (`BlueFrostfire`, `2.5x`/`3.0x` vs Frostplate) + `250 cs` Chill. | `UltimateBlueGatling (14)`, `UltimateFrostfireTri (15)`, `UltimateFrostfireMelon (16)` | **3-Row Cataclysm Pulse** (rows `mRow-1..mRow+1`, `240px`): **`380` dmg** (`BlueFrostfire` Frostplate shred) + `400 cs` Chill + `180 cs` Freeze + **100px knockback** on small/med foes. | Ice-cobalt shockwave + embers + `FOLEY_CHERRYBOMB` (soft); T2 `6 cs` hitstop + `10px` shake. |
| **Solar & Blast (炽阳爆裂)** | `SunPea (1)`, `SunShield (3)`, `CherryPea (7)` | `135px` Solar Blast: **`120` dmg** (`DAMAGE_BYPASSES_SHIELD`) + spawn **`+50` sun** (`2x25`) + **`+8 EN`**. | `UltimateSolarCannon (17)` | **Orbital Solar Flare** (`260px` radius): **`480` dmg** (`DAMAGE_BYPASSES_SHIELD`) + **`+125` sun** (`1x50 + 3x25`) + **`+15 EN`** + ignite burn (`20 dmg/s` for `3s`). | Golden corona flare + sun sparks + `FOLEY_DOOMSHROOM` (scaled); T2 `8 cs` hitstop + `12px` shake. |
| **Fortress & Magnet (钢铁磁暴)** | `ArmorPea (2)`, `IronChomper (6)`, `MagnetNut (12)` | `140px` Kinetic Shock: **`100` dmg** + **push zombies `+55px` right** + `120 cs` stun + heal host to `100%` HP. `MagnetNut` also triggers instant metal/core strip in `180px`! | `UltimateSolarMagnetAegis (18)`, `UltimateIronDevourer (19)` | **Aegis/Devour Tempest**: `240px` radius **`280` dmg** + **push `+85px` right** + `220 cs` stun + heal ALL friendly plants in `180px` for `35%` max HP; `SolarMagnetAegis` strips ALL metal/Frostplate/Siege cores on screen! | Metallic ring + lightning arc + `FOLEY_MAGNETSHROOM` + clang; T2 `6 cs` hitstop + `9px` shake. |
| **Shadow Devour (暗影吞噬)** | `VampireFume (10)` | `150px` Dread Wave: **`130` dmg** (`DAMAGE_BYPASSES_SHIELD`) + heal host `25%` max HP (respects Anti-Heal) + `150 cs` stagger. | `UltimateBloodGloom (20)` | **Crimson Eclipse** (rows `mRow-1..mRow+1`, `230px`): **`340` dmg** (`DAMAGE_BYPASSES_SHIELD`, pierces phase dodge!) + **siphon `15%` of total dmg dealt** as AoE heal to nearest plants + `200 cs` stun + executes non-boss `< 15%` HP. | Violet-crimson vortex + `FOLEY_REVERSE_EXPLOSION`; T2 `6 cs` hitstop + `9px` shake. |

- **Floating Banner (CN / EN)**: Displays brief Warcry tag on spawn — e.g., T1 `"战吼·冰焰冲击!" / "Warcry: Frostfire!"`, T2 `"究极战吼·天崩!" / "ULTIMATE WARCRY!"`.
- **Coverage Check**: Tier-1 (`1,2,3,4,5,6,7,8,9,10,11,12,13` = `13`); Tier-2 (`14,15,16,17,18,19,20,21` = `8`). Total = `21/21`, zero gaps.

---

## 4. Two New Mutant Elite Zombies (`MutantZombieType 6..7`, `Count = 8`)

Extend `LevelingSystem::MutantZombieType` without renumbering `0..5`:

```cpp
ShadowPhantomRider = 6,
SiegeDemolisher = 7,
Count = 8
```

Existing `SAVE4_CHUNK_LEVELING` Tag 13 (`28` bytes/record) already stores `mMutantType`, `mMutantAbilityTimer`, `mMutantStaggerTimer`, and `mMutantPhase` — **no wire-size change needed**; only raise validation cap `5 → 7`.

### 4.1 Mutant `6`: `ShadowPhantomRider` — 暗影幽灵骑手 / Shadow Phantom Rider

- **Badge / Color**: `"幽影" / "PHM"` — `Color(168, 112, 255, 255)` (violet-indigo phase aura).
- **Summary (CN / EN)**:
  - CN: `周期闪现65px并60%闪避；冰系/血菇/冰刺可打断并眩晕2秒`
  - EN: `Blinks 65px & 60% dodge; Chill/BloodGloom/GlacialSpike cancels & stuns 2s`

| Property | Exact Specification |
| :--- | :--- |
| **Eligible Host Types** | `ZOMBIE_POLEVAULTER`, `ZOMBIE_DOLPHIN_RIDER`, `ZOMBIE_DANCER` |
| **Spawn / Wave Gate** | Same Mutant promotion pool as M6 elites (`mFirstAllowedWave`: Wave `>= 3` in Adventure/Hard/Inferno, Wave `>= 2` in Survival Endless; `mStartingLevel`: Adventure `>= 2-3` or Survival/Hard/Inferno). Promoted from eligible host roll (`mZombieValue` inherited from host; `EliteHunterBounty` adds `+25` percentage points). |
| **Terrain** | Inherits host terrain (`Grass` for Pole Vaulter/Dancer; `Pool` only for Dolphin Rider). Excluded from Roof unless spawned via custom pool; never alters `mZombiesInWave`. |
| **Health / Speed / Hitbox** | Inherits host Flying/Shield/Helm/Body HP × M6 leveling/difficulty mults (no extra shield tier). Base speed `* 1.05f`. `GetZombieRect` / `GetZombieAttackRect` identical to host. No metallic item (`MagnetShroom` ignores). |
| **Phase Blink Ability** | `mMutantAbilityTimer` ticks down from **`420 cs` (`4.2s`)** while alive, not frozen/stunned/chilled. At `0`, triggers **`120 cs` (`1.2s`) Phase Shimmer** (`mMutantPhase = 1`, `mMutantAbilityTimer = 420`): blinks forward **`-65.0f` px** (clamped `>= 40.0f` px). Can pass through 1 normal plant, **STOPPED right in front of `SEED_TALLNUT` or `UltimateSolarMagnetAegis`**. |
| **Shimmer Dodge** | While `mMutantPhase == 1`, incoming non-counter direct/splash hits roll `Sexy::Rand(100) < 60` → **evaded (`0` dmg + `"闪避/DODGE"` flicker)**. |
| **Hard Counters** | **ANY Chill/Freeze hit** (`DAMAGE_FREEZE`, SnowPea, WinterMelon, IceShroom, Absolute Zero, CryoChain), **`UltimateGlacialSpike`**, **`UltimateBloodGloom`**, **Cryo/Shadow Warcry**, or **Instant Ash** (`CherryBomb`, `Jalapeno`, `DoomShroom`) hits with **100% accuracy**, **cancels Phase (`mMutantPhase = 0`)**, resets timer to `420 cs`, and applies **`200 cs` (`2.0s`) stun** (`mMutantStaggerTimer = 200`). |
| **Status / Mode Edge Cases** | Butter freezes normally (cancels Phase). Hypnotized: stops blinking toward house (`mMutantPhase = 0` cleared). Lawnmower: always kills. Disabled in I, Zombie / Vasebreaker / Almanac (uses host entry) / Demo playback. |

### 4.2 Mutant `7`: `SiegeDemolisher` — 重装爆破先锋 / Siege Demolisher

- **Badge / Color**: `"爆破" / "DML"` — `Color(255, 118, 52, 255)` (volatile amber-crimson core ring).
- **Summary (CN / EN)**:
  - CN: `光环加速邻近僵尸15%；亡语120px爆450伤。冰冻击杀拆爆，磁吸直接引爆友军600伤`
  - EN: `+15% nearby zombie spd; death blasts plants 450 dmg (120px). Kill chilled or Magnet-disarm for 600 zombie AoE`

| Property | Exact Specification |
| :--- | :--- |
| **Eligible Host Types** | `ZOMBIE_FOOTBALL`, `ZOMBIE_DIGGER`, `ZOMBIE_JACK_IN_THE_BOX` |
| **Spawn / Wave Gate** | Same Mutant promotion pool as M6 elites (Wave `>= 4` in Adventure, `>= 2` in Survival/Hard/Inferno; `mStartingLevel`: Adventure `>= 2-6` or Survival/Hard/Inferno). `mZombieValue` inherited from host; `EliteHunterBounty` adds `+25` percentage points. |
| **Terrain** | Inherits host terrain (Grass; Roof only if host valid). Excluded from Pool rows. |
| **Health / Speed / Hitbox** | Inherits host Helm/Body HP × M6 leveling/difficulty mults (`+20%` body HP bonus? No — keep exact host scaled HP so tactical counterplay matters). `GetZombieRect` / `GetZombieAttackRect` unchanged from host. |
| **Core State (`mMutantPhase`)** | `0 = Armed` (default), `1 = Disarmed` (reserved/defused), `2 = Detonated` (prevents double-blast!). |
| **Volatile Core Aura** | While `mMutantPhase == 0 && !mMindControlled && !IsDeadOrDying()`, zombies in rows `[mRow-1 .. mRow+1]` within **`130px`** gain **`+15%` move speed** (`* 1.15f` in `GetEffectiveZombieSpeedMult`, **non-stacking** with other Demolishers). |
| **Death Shockwave** | On death while **`mMutantPhase == 0`**, if **NOT** Chilled (`mChilledCounter == 0`) AND **NOT** Frozen (`mIceTrapCounter == 0`) AND **NOT** killed by Lawnmower AND **NOT** `mMindControlled`: sets `mMutantPhase = 2` and blasts all non-dead plants within **`120px`** for **`450` dmg** (hits Pumpkin shell first if present; respects `UnbreakableWill` & `SolarAegisBond` T1 DR; damages Lily Pad/Pot only if exposed; ignores instant-ash). |
| **Counter 1 — Cryo Defusal** | Dying while Chilled (`mChilledCounter > 0`) or Frozen (`mIceTrapCounter > 0`) sets `mMutantPhase = 2` and **cancels plant blast** with frost-steam VFX + `"核心冻结 / Core Defused"`. |
| **Counter 2 — Magnet Disarm** | `Plant::MagnetShroomAttactItem` (incl. `MagnetNut`, `UltimateSolarMagnetAegis`, `UltimateGlacialSpike` hook) strips Armed core (`mMutantPhase = 2`), **detonating it immediately on ZOMBIES** within **`120px`** (`150px` w/ `GlassCannonSurge`) for **`600` friendly-fire AoE dmg** (`DAMAGE_BYPASSES_SHIELD`), **`100 cs` stun**, and removes speed aura. (Also triggers `MagnetPulseGrid` Relic #5 if owned!) On `ZOMBIE_FOOTBALL`/`ZOMBIE_DIGGER`/`ZOMBIE_JACK_IN_THE_BOX`, core disarm takes **priority** over helmet/pickaxe/jack-box strip so players aren't screwed by RNG pull order. |
| **Status / Mode Edge Cases** | Hypnotized death while Armed (`mMindControlled`): detonates on **ZOMBIES** (`600` dmg, `120px`) instead of plants! Lawnmower: sets `mMutantPhase = 2`, **zero** plant blast. Butter/ash: still blows if not chilled/frozen (creates awesome reason to pair Ice with Cherry!). Disabled in I, Zombie / Vasebreaker / Demo playback. |

---

## 5. `.v4` Save Schema Additions (`SAVE4_CHUNK_LEVELING = 21`)

Existing TLV field IDs **`1..15`** MUST remain untouched. Append **two** new TLV tags (`16` and `17`) with explicit little-endian primitives:

| TLV Field ID | Name | Wire Layout (LE) | Default for Older `.v4` Saves |
| :-: | :--- | :--- | :--- |
| `16` | `LEVELING_FIELD_RELIC_STATE` | Fixed **`28` bytes**: `uint16_t mActiveRelicsMask` (2) + `uint8_t mRelicDraftOpen` (1) + `uint8_t mRelicOfferCount` (1) + `uint8_t mRelicOffers[3]` (3) + `uint8_t mRelicDraftSource` (1) + `int32_t mRelicLastOfferedStageWave` (4) + `int32_t mRelicSolarAccum` (4) + `int32_t mRelicArtilleryShotAccum` (4) + `int32_t mRelicFrostfireHitAccum` (4) + `int32_t mRelicAegisPulseTimer` (4) | Mask `0`, draft closed, offers `0`, lastWave `-1`, all accums/timers `0` |
| `17` | `LEVELING_FIELD_RELIC_PLANTS` | `uint32_t count` + `count × 12` bytes: `uint32_t mPlantId` (4) + `int32_t mRelicWillTimer` (4) + `int32_t mRelicWillCooldown` (4) (only emitted for plants with timer/CD `> 0`) | All plants `timer = 0, cd = 0` |
| `13` *(existing)* | `LEVELING_FIELD_MUTANT_ZOMBIES` | **Unchanged** `28` bytes/record — only raise valid `mMutantType` ceiling `5 → 7`. | N/A |

- Omit Tags `16..17` when all values are default (preserves compact/vanilla saves).
- Sync `scripts/pvzp-v4-converter.py`: `LEVELING_MAX_MUTANT_ZOMBIE_TYPE = 7`, `LEVELING_MAX_RELIC_ID = 12`, `LEVELING_RELIC_STATE_SIZE = 28`, `LEVELING_RELIC_PLANT_RECORD_SIZE = 12`.

---

## 6. Engineering Impact Table (Downstream Handoff)

| Subsystem / Agent | Required Changes |
| :--- | :--- |
| **`pvz-engine-core`** (`LevelingSystem.h/.cpp`) | Add `RoguelikeRelicId (0..12)`, `SynergyBondId (0..3)`, `MutantZombieType` values `6..7` (`Count=8`), helper APIs (`GetRelicDef/Name/Desc`, `GetSynergyBondName/Desc`, `IsPlantInSynergyBond`, `GetEvolutionSunSurchargeDiscounted`, `GetMaxHeroPlants`), CN/EN strings. No `ConstEnums.h` changes needed. |
| **`pvz-board-core`** (`Board.h/.cpp`) | Add M7 board fields (`mActiveRelicsMask`, draft state, accums, `mSynergyCounts[4]`, `mSynergyDirty`), Wave 1 & Flag Wave draft trigger in `SpawnZombieWave()`, `RecalculateSynergyBonds()`, `TriggerFusionEntryWarcry(Plant*, PlantFusionType)`, `SolarDynamo` sun hook, `EliteHunterBounty` kill hook, `LordAscension` Hero cap/CD, `Aegis Radiance` `400 cs` pulse, `Barrage Protocol` mortar shell, global lag-cap cooldowns. |
| **`pvz-combat-plants`** (`Plant.h/.cpp`, `Projectile.cpp`) | Add `mRelicWillTimer`, `mRelicWillCooldown`. Hook `ThornVampirism`, `UnbreakableWill`, `MagnetPulseGrid` + `SiegeDemolisher` core-priority disarm in `MagnetShroomAttactItem()`, `BlueFlameOverload`, `BloodMoonPact` crit & 2x XP, `EvolutionSubsidy` +35% XP, `GlassCannonSurge` speed/splash, `FrostfireBond` & `ArtilleryBond` counters/AoE, `ShadowDevourBond` execute & siphon. |
| **`pvz-combat-zombies`** (`Zombie.cpp`) | Extend mutant promotion table & draw/badge logic for `ShadowPhantomRider (6)` (phase blink, Tall-nut stop, 60% evade, cryo/shadow cancel+2s stun) and `SiegeDemolisher (7)` (`+15%` aura, 450 plant death blast, cryo defusal, 600 zombie magnet/hypno blast). Hook `PermafrostMark`, `CryoChain`, `BloodMoonPact` speed, `GlassCannonSurge` bite dmg. |
| **`pvz-ui-widgets`** | Relic 3-card Draft Modal (auto-pause, `1/2/3`/click/tap, `Skip +50 EN`, Pact warning border, safe-area layout); 6-slot active Relic icon strip + 4-pip Synergy Bond bar w/ click/tap popover; Warcry floating banner; Mutant `6..7` inspect tooltip badges. |
| **`pvz-animation-effects` / `pvz-graphics-renderer` / `pvz-audio-music`** | Reuse procedural `LevelingVfx` for Warcry family bursts, phase shimmer ghost tint, Demolisher plasma core ring, EMP row arc, Aegis wave, Mortar Mini-Shell (dual GLSL ES 1.00 / 1.20 safe). Existing `FOLEY_*` cues scaled cleanly (no copyrighted assets). |
| **`pvz-asset-pipeline`** | Optional clean-room custom SVG/PNG overlay icons for 12 Relics + 4 Bond pips (bundle automatically in Windows/Android/iOS overlay paths); reuse procedural fallback if absent. |
| **`pvz-save-demo`** (`SaveGame.cpp`, `pvzp-v4-converter.py`) | Add TLV Tags `16` (`28B`) and `17` (`count * 12B`), bump Tag 13 mutant ceiling `5 → 7`, ensure old `.v4` defaults and demo-playback bypass. |
| **`pvz-mobile-ios-android`** *(Phase 2 — on-demand only)* | Verify 3-card Relic modal tap targets (`>= 48dp`), safe-area insets, Relic/Bond popover without hover, suspend/resume mid-draft autosave recovery. |
| **`pvz-test-engineer` / `pvz-qa-verifier`** | See acceptance suite below. |

### 6.1 Acceptance & Automated Test Scenarios

1. **Relic Draft & Cap**: Verify Wave 1 draft triggers in Survival/Hard/Inferno (not Adventure Standard Wave 1); Flag Wave triggers in all modes; max 1 Pact per draft when `>= 3` non-pacts remain; never offers owned IDs; 6th relic locks cap and Wave 7+ grants `+40 EN` + `+100 sun`; reload preserves mask/open draft without re-offering.
2. **All 12 Relic Formulas**: Exact unit checks for `EvolutionSubsidy` (`300→180`, `225→135`, `50→30`, XP `1.35x` × `BloodMoonPact` `2.0x = 2.70x`); `LordAscension` (`MAX_HERO=3`, CD `400 cs`); `BlueFlameOverload` (`1.45x` vs `>75%` HP, `3.0x` Frostplate non-stacking); `PermafrostMark` (`1.30x` dmg, `1.50x` freeze); `UnbreakableWill` (triggers `<35%`, 1-HP save vs bite, bypassed by crush, `20s` CD); `GlassCannonSurge` (`0.30f` interval floor).
3. **Synergy Bonds**: Dynamic add/sleep/wake/death updates for `2-piece`/`4-piece`; dual-bond `FrostSpike` increments both `FrostfireBond` and `ShadowDevourBond` by `+1` each; armed Cherry/Jalapeno counts for `ArtilleryBond`; lag caps hold under massive wave spam (`10/s`, `1/4s`, `6/s`, `1/1.2s`).
4. **Entry Warcries**: All `21/21` `PlantFusionType` values map cleanly to a family; T1 vs T2 radii/damages/sun/EN match table; `GlassCannonSurge` widens radius `1.25x`; reload does NOT re-fire Warcry.
5. **Mutants `6..7`**: `ShadowPhantomRider` blinks `-65px` every `4.2s`, blocked by Tall-nut, dodges 60% non-cryo during shimmer, cancelled+2s-stunned by Chill/BloodGloom/GlacialSpike; `SiegeDemolisher` grants non-stacking `+15%` aura, deals `450` plant dmg on dry death, `0` plant dmg if chilled/mower-killed, **`600` zombie AoE** on Magnet disarm (taking priority over helmet/pickaxe) and on hypnotized death.
6. **`.v4` Save Roundtrip & Converter**: Save/load roundtrip preserves Tags `16..17` and Mutant `6..7` identically; old M6 `.v4` saves load cleanly with zero relics/timers; `scripts/pvzp-v4-converter.py` validates Tags `13`, `16`, `17` cleanly.
