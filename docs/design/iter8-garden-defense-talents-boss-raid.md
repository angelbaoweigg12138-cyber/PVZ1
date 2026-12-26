<!--
Copyright (C) 2026 Zhou Qiankang <wszqkzqk@qq.com>
SPDX-License-Identifier: LGPL-3.0-or-later
-->

# M8 Feature Design Spec — Zen Garden Defense, Dual-Relic Evolutions, Lv.3 Plant Specs & 4-Phase Boss Raid

| Field | Value |
| :--- | :--- |
| **Document ID** | `GDD-M8-FEAT-R4F0` (`feat-m8-boss-r4f0`) |
| **Target File** | `docs/design/iter8-garden-defense-talents-boss-raid.md` |
| **Classification** | **New Content / Toggleable Feature** (active only when `Board::IsLevelSystemActive()`, i.e. `mLevelSystemEnabled && !mApp->mPlayingDemoBuffer && IsLevelingAllowedInGameMode(mApp->mGameMode)`; Zen Resonance additionally opt-in via `mZenResonanceEnabled`). **NOT** `#ifdef PVZP_DO_FIX_BUGS`. Vanilla 1.2.0.1073 Adventure saves & `.dmo` v8 replays remain byte-identical. |
| **Verified Live Baseline** | `src/Lawn/System/LevelingSystem.{h,cpp}`, `src/Lawn/Board.{h,cpp}`, `src/Lawn/Plant.{h,cpp}`, `src/Lawn/Zombie.{h,cpp}` (`L852-907`, `L9700-9840`, `L13315-13440`), `src/Lawn/ZenGarden.h`, `src/Lawn/System/PlayerInfo.{h,cpp}` (`UEXT_FIELD_1..4`), `src/Lawn/System/SaveGame.cpp` (`SAVE4_CHUNK_LEVELING = 21`, Tags `1..16`), `scripts/pvzp-v4-converter.py` |
| **Vanilla Anchors** | Sun: `25` normal / `15` small / `50` big · Pea: `20` dmg · Zombie HP: Basic `200`+`70` dying (`270`), Cone `+370`, Bucket `+1100`, Football helm `+1400`, Gargantuar `3000` · Recharge: `750 cs` fast / `3000 cs` slow / `5000 cs` very slow · Tick: `100 Hz` (`100 cs = 1.0s`) · EN: base `100` / overcharge `150` · `[R]` Order: `25 EN` / `800 cs` CD (`400 cs` w/ `LordAscension`) · Max Hero: `2` (`3` w/ `LordAscension`) |
| **Platform Cadence** | **Phase 1**: Windows PC build & sign-off first (C++20, dual GLSL ES 1.00 / 1.20, LE `.v4`, touch-first layout). **Phase 2**: Android/iOS packaging & device verification ONLY on explicit user trigger. |
| **Clean-Room Policy** | 100% Clean-Room — zero PopCap/EA assets or rips; reuse native pots/sprites/reanims, `LevelingVfx` procedural geometry, and existing `FOLEY_*` cues. |

---

## 0. TLV Tag Allocation & Reconciled M7 Discrepancies

Live `SaveGame.cpp` (`L1962-1980`) already ships `SAVE4_CHUNK_LEVELING = 21` **Tags `1..16`** (`LEVELING_FIELD_M7_ROGUELIKE = 16`). `iter6-modes-garden-integration.md` reserved **Tag `19`** for Zen Garden Resonance. M8 assigns the exact non-overlapping slots below (**never renumber `1..16`**, **never edit `SyncPlantTailPortable` / `SyncZombieTailPortable` / `PottedPlant` `0x58` bytes / `ConstEnums.h`**):

| Store | Tag / Field ID | Enum Name | Wire Size (LE) | Purpose |
| :--- | :-: | :--- | :--- | :--- |
| `SAVE4_CHUNK_LEVELING (21)` | **`17`** | `LEVELING_FIELD_PLANT_SPECS` | `4 + N × 8` bytes | Per-plant `Lv.3` Spec branch + respec cooldown |
| `SAVE4_CHUNK_LEVELING (21)` | **`18`** | `LEVELING_FIELD_BOSS_RAID_STATE` | Fixed `32` bytes | 4-Phase Raid Boss phase, break window, adaptive buckets, enrage |
| `SAVE4_CHUNK_LEVELING (21)` | **`19`** | `LEVELING_FIELD_ZEN_GARDEN_DEFENSE` | `24 + K × 4` bytes | Zen Resonance battle snapshot + active 3-Wave Garden Defense state |
| `user{mId}_ext.v4` | **`5`** | `UEXT_FIELD_GARDEN_META` | Fixed `32` bytes | Profile Zen Resonance opt-in toggle, trophies, best raid tier, daily cap, specimens, lighting theme |

> **Live M7 Codebase Notes (Reconciled vs. Older Docs)**:
> 1. `CryoChain` deals **`60` dmg** in live `LevelingSystem.cpp:1076` (not `40`).
> 2. Live 4-pc Synergy Bonds (`LevelingSystem.cpp:1183-1215`): `FrostfireBond` 4pc = `+35%` vs chilled/frozen + `95px` kill shatter (`60/90` dmg); `SolarAegisBond` 4pc = `20% DR` + every `1200 cs` heal lowest ally `25% HP` & `+25 sun`; `ShadowDevourBond` 4pc = `+60%` vamp heal + `25%` kill chance charmed ally (`2/s` cap); `ArtilleryBond` 4pc = `+15% dmg / +10% AoE` + every `500 cs` `160` AoE frostfire strike.
> 3. **Dual-Relic Duo Combos** are 100% **derived** from `mM7.mAcquiredRelicMask` (Tag `16`) — zero duplicate tag bytes needed.

---

## 1. Pillar 1 — Zen Garden Resonance & 3-Wave "Garden Defense (护园战)"

### 1.1 Passive Zen Garden Resonance (Strictly Capped, Opt-In Toggle)

Full-grown (`mPlantAge == PLANTAGE_FULL`) **happy** potted plants (`WasPlantNeedFulfilledToday()` OR `PlantHighOnChocolate()`) across `GARDEN_MAIN`, `GARDEN_MUSHROOM`, and `GARDEN_AQUARIUM` radiate passive blessings into **Adventure (replay or toggle-on), Survival (Normal/Hard/Endless), Last Stand, and leveling-enabled Challenges**.

- **Opt-In Gate**: Profile field `bool mZenResonanceEnabled` inside `UEXT_FIELD_GARDEN_META = 5` (default **`false`** on fresh profiles so default play stays vanilla; one-tap pill `"共鸣: 关/开" / "Resonance: OFF/ON"` shown in Zen Garden and Seed Chooser once `>= 1` happy `PLANTAGE_FULL` plant exists).
- **Determinism Invariant (`.dmo` v8 + Y2038)**: Query happiness **ONLY** inside `Board::InitLevel()` / `StartLevel()` using `mApp->GetNowTime()` + `mApp->GetLocalTime(aNow)` (never raw `time()`/`localtime()`, never mid-combat). Snapshot into `SAVE4_CHUNK_LEVELING` **Tag `19`** and NEVER re-read `mPottedPlant[]` mid-match.
- **Anti-Power-Creep Hard Caps**:

| Source | Condition | Exact Bonus | Hard Cap |
| :--- | :--- | :--- | :--- |
| **Species Mastery Resonance** | Per happy `PLANTAGE_FULL` pot of `SeedType S` (or Specimen of Ultimate containing `S`) | `+8%` Mastery XP earned for `S` | **`+24%` max per `SeedType`** (3 pots) |
| **Harmony Tier 1 (萌芽共鸣)** | `>= 5` unique happy species | `+5%` global Mastery XP · **`+5` starting `EN`** · **`+25` starting sun** | Starting EN never exceeds `100` |
| **Harmony Tier 2 (繁花共鸣)** | `>= 12` unique happy species | `+10%` global Mastery XP · **`+10` starting `EN`** · **`+50` starting sun** · **`1` Zen Blessing** (`-10%` sun surcharge on first Tier-2 Evolution of the match; stacks multiplicatively w/ `EvolutionSubsidy` -> `0.60 × 0.90 = 0.54`, floor `50%`) | 1 Blessing charge/run |
| **Harmony Tier 3 (圣园共鸣)** | `>= 20` unique happy species | `+15%` global Mastery XP · **`+15` starting `EN`** · **`+50` starting sun** · **`1` Zen Blessing** · **+4% Max HP to Lv.1–5 plants** · Golden Petal profile badge | **ZERO** direct DPS multiplier inflation! |
| **Garden Specimen Pot** | First clear of Tier-2 Ultimate `14..21` unlocks specimen slot in Zen Conservatory | Raising specimen to `PLANTAGE_FULL` adds `+12%` Mastery XP to its base seeds (shares `+24%` cap) + cosmetic lighting theme | Max 8 specimens |

- **Excluded Modes**: OFF (`Tag 19` omitted, `0` bonuses) in `I, Zombie`, `Scary Potter`, `Beghouled(_TWIST)`, `Whack-a-Zombie`, `Zombiquarium`, `Wall-nut Bowling(_2)`, `Art Challenge_*`, `Seeing Stars`, `Slot Machine`, `Shovel`, `Squirrel`, `Ice`, `Intro`, `Upsell`, and `.dmo` playback.
- **Final Boss (`5-10`)**: Harmony starting `EN`/sun/Mastery applies; `+4%` Max HP disabled? Allowed (non-gamebreaking).

### 1.2 Playable 3-Wave "Garden Defense (护园战)" Mode

Uses existing `Board` + `Challenge` engine via transient flag **`bool mGardenDefenseActive`** + `uint8_t mGardenDefenseWave` (`1..3`) + `uint8_t mGardenDefenseDifficulty` (`0..2` — **NO `NUM_GAME_MODES` change**, keeping `ConstEnums.h` and `mChallengeRecords[100]` safe!).

- **Unlock & Entry**: Available once `HasFinishedAdventure()` **OR** player owns `>= 4` non-sprout (`>= PLANTAGE_SMALL`) plants in `GARDEN_MAIN`. Entry button **`[护园战 / Defend]`** in Zen Garden bottom-left bar (hidden during Zen tutorial; `>= 48dp` tap target).
- **Formation Snapshot (Zero Permanent Loss!)**:
  1. Copies up to `8×4` `GARDEN_MAIN` plants into lawn cols `0..7`, rows `0..3` (row `4` remains open grass with native mower for tactical flexibility + starter **400 sun** / **250** Hard / **200** Inferno + **`40 EN`**).
  2. Players bring **6 temporary tactical seed cards** (auto-populated from unlocked plants covering Sun/Wall/Snow/Pea/Torch/Magnet, swappable on pre-battle Seed Chooser!).
  3. **Mid-Siege Fusion / Lv.3 Specs / Relics**: All active! Players **draft 1 Relic after Wave 1** and **1 Relic after Wave 2** (up to 2 Relics inside the raid, enabling a **Duo Combo** right before Wave 3 Boss!).
  4. **Ironclad Safety Rule**: Deaths, shovels, fusions, and specs live **ONLY** on the temporary siege `Board` — **`mPlayerInfo->mPottedPlant[]` is NEVER mutated or deleted**. KO'd plants show a purely cosmetic *"需浇水休整 / Resting"* droop badge for the current Zen visit (cleared by 1 watering tap or leaving Zen Garden).
  5. **Stinky Safety**: Stinky sleeps off-board during combat waves (`GRIDITEM_STINKY` paused; zero dangling trails).
- **3-Wave Encounter Blueprint**:

| Wave | Name (CN / EN) | Spawn Budget & Key Enemies | Special Mechanic / Mid-Wave Event |
| :-: | :--- | :--- | :--- |
| **1** | **前哨试探 / Vanguard Probe** | `Standard`: `10` basic/cone/bucket + `1` `FrostplateElite (1)`<br>`Hard`: `14` + `1` `FrostplateElite` + `1` `BerserkFlagBearer (3)`<br>`Inferno`: `18` + `1` `FrostplateElite` + `1` `ShadowPhantomRider (6)` | Clearing Wave 1 heals all potted defenders **`25%` HP**, grants **`+150` sun + `+25 EN`**, and opens **1 Relic Draft** (weighted Duo-Hint shimmer). |
| **2** | **双线强攻 / Twin Breach** | `Standard`: `14` (incl. Football/Dancer) + `1` `BlackFootballVanguard (2)` + `1` `MechaSummonerLord (4)`<br>`Hard`: `20` + `2` + `4` + `6` (`ShadowPhantomRider`)<br>`Inferno`: `26` + `2` + `3` + `4` + `7` (`SiegeDemolisher`) | **1 Wave Affix** (`Hard`) or **2 Affixes** (`Inferno`) active. Clearing Wave 2 grants **`+200` sun + `+35 EN`** and opens **2nd Relic Draft** (chance to complete a **Dual-Relic Duo**!). |
| **3** | **护园终局 / Sovereign Siege** | Escort pack (`6/9/12` leveled cones/buckets/footballs) + **1× 4-Phase Raid Boss** (`AdaptiveOverlordBoss` with `mRaidMode = true`, see §4!) + `1` `SiegeDemolisher (7)` (`Hard+`) | Full 4-Phase Raid (`P1→P2→P3→P4`). Winning triggers `SpawnLevelAward()` cap-bypass sweep (zero lingering zombies!) and awards raid rewards below. |

- **Exclusive Trophy & Mastery Rewards** (tracked in `UEXT_FIELD_GARDEN_META = 5`):
  - **Daily Full-Reward Cap**: First **`3` clears per local calendar day** (`dayKey = YYYYMMDD` from `GetNowTime()`/`GetLocalTime()`) yield full rewards; clears `4+` give `30%` coins + `50` Mastery XP (anti-farm bot guard, still fun to practice!).
  - **Per-Clear Rewards**:

| Difficulty | Coins (Gold/Diamond) | Mastery XP Crate (split evenly across deployed `GARDEN_MAIN` species) | Sprout Drop | First-Clear Trophy (`mGardenTrophyMask`) |
| :--- | :---: | :---: | :--- | :--- |
| **Standard (标准)** | `1,500` (`3×500` or `1 Diamond + 1 Gold`) | `+150` XP | Guaranteed Mystery Sprout if `!IsZenGardenFull(true)` | **Bit `0`: 银叶守卫杯 / Silver Leaf Trophy** |
| **Hard (困难)** | `3,000` (`3×1000` Diamonds) | `+280` XP | Guaranteed rare/night/aquatic Sprout if room | **Bit `1`: 翠庭护法杯 / Jade Warden Trophy** |
| **Inferno (炼狱)** | `5,000` (`5×1000` Diamonds) | `+450` XP | Guaranteed Mystery Sprout + **`+1` Chocolate** | **Bit `2`: 金阳圣园奖杯 / Golden Sanctuary Trophy** |
| **Flawless Bonus** *(0 lawnmowers used)* | `+1,000` | `+100` XP | — | **Bit `3`: 无损金盾徽章 / Flawless Aegis Crest** |
| **All 6 Duos Used Trophy** *(cumulative)* | — | — | Cosmetic **`Golden Sanctuary`** lighting theme | **Bit `4`: 双契大师徽章 / Duo Sovereign Crest** |

- **Failure / Quit**: Returning to Zen Garden shows `"护园失守 · 植物无损休整"` — zero coins/plants lost; player can immediately retry after tapping a watering can or leaving/re-entering.

---

## 2. Pillar 2 — Dual-Relic Synergy Evolutions (6 Hidden Duo Combos)

All **`12` M7 Relics (`RoguelikeRelicId 1..12`)** pair into **`6` mutually exclusive Hidden Duo Combos** (zero orphans; zero extra TLV bytes — computed purely from `mM7.mAcquiredRelicMask`). Because `MAX_ACTIVE_RELICS = 6`, players can assemble **up to `3` active Duos** per run!

### 2.1 Discovery & Draft Signposting
- **Hidden Until Assembled** (first time a pair completes): plays `FOLEY_PRIZE` + `6 cs` golden flash + center-top Duo Banner `"双契觉醒 · <Name>!"` + permanently logs the pair bit in `mUnlockedDuoMask` (`UEXT_FIELD_GARDEN_META` optional or Codex local badge).
- **Zero-RNG-Bias Draft Hint**: Once a player owns Relic A of a pair, if Relic B appears in a 3-card Draft, card B renders a subtle pulsing **prismatic corner crest `"契合!" / "DUO!"`** (does NOT change `Sexy::Rand` odds, keeps `.dmo` parity and clean anticipation).
- **Anti-Power-Creep & Pact Integrity**: Bilateral Pact penalties (`BloodMoonPact +15% spd`, `EliteHunterBounty +25% mutant`, `GlassCannonSurge +20% bite`) **REMAIN FULLY ACTIVE** when evolved into a Duo — Duos amplify *synergistic risk-reward mastery*, never erase tradeoffs.
- **Anti-Loop**: Every Duo damage/heal/proc hook runs under `thread_local bool sInDuoHook` (disjoint from `sInWarcry` and `sInRelicHook`), routes damage via `TakeDamage` / `TakeFrostfireDamage` (honors Boss caps, wards, Frostplate), and respects `Board::IsTileHealingSuppressed()` (BlackFootball anti-heal!).

### 2.2 Complete 6 Hidden Duo Synergy Table (`DualRelicComboId 0..5`)

```cpp
enum class DualRelicComboId : uint8_t
{
    CryoBlueSuperconductor = 0, // CryoChain (1) + BlueFlameOverload (2)
    AegisThornRetribution  = 1, // ThornVampirism (4) + UnbreakableWill (6)
    SolarSovereignty       = 2, // SolarDynamo (7) + LordAscension (8)
    OverclockedEmpArray    = 3, // MagnetPulseGrid (5) + GlassCannonSurge (12)
    BloodMoonShatter       = 4, // PermafrostMark (3) + BloodMoonPact (10)
    ApexBountyAlchemy      = 5, // EvolutionSubsidy (9) + EliteHunterBounty (11)
    Count = 6
};
```

| ID | Required Pair | CN / EN Title | Exact Evolved Passive Formula | Proc / Lag Cap & Boss Interaction | HUD Badge (Hex) |
| :-: | :--- | :--- | :--- | :--- | :--- |
| **0** | `CryoChain (1)` + `BlueFlameOverload (2)` | **极寒蓝炎超导**<br>*Cryo-Blue Superconductor* | `CryoChain` kill bursts upgrade to **Blue-Frostfire (`BlueFrostfire`)**, radius **`95 → 125px`**, dmg **`60 → 100`** (`3.0x` Frostplate mult, `DAMAGE_BYPASSES_SHIELD`). Additionally, every **`8th`** Blue-Fire hit on a chilled/frozen target emits a free **`75px` Superconduct Arc (`55` dmg)** to up to `3` nearby zombies. | Burst cap `6 / 100 cs`; arc cap `1 / 30 cs` per target (`<= 8 / 100 cs` global). Hits `AdaptiveOverlordBoss` P2 at `1.25x` (`TakeFrostfireDamage`). | `超导` / `SUPC`<br>`#5CE8FF` → `#3A7BFF` |
| **1** | `ThornVampirism (4)` + `UnbreakableWill (6)` | **荆棘圣盾反噬**<br>*Aegis Thorn Retribution* | While a plant's `UnbreakableWill` 60% DR shield is active (`400 cs`), it reflects **`120%` of pre-mitigation bite/melee dmg** back as `DAMAGE_SPIKE` (`DAMAGE_BYPASSES_SHIELD`) to the attacker + emits a **`110px` Thorn Pulse (`65` dmg + `80 cs` stagger)** once on shield trigger. Thorn heal cap rises **`30 → 60 HP / 100 cs`**. | Shield pulse fires once per `2000 cs` CD. Reflect respects `MechaSummonerLord` 34% spike cap and Boss 15% cap. Anti-Heal still blocks lifesteal! | `圣荆` / `AGST`<br>`#6EF09B` → `#DCE6F2` |
| **2** | `SolarDynamo (7)` + `LordAscension (8)` | **圣阳王权**<br>*Solar Sovereignty* | Every `SolarDynamo` trigger (`150` collected sun) ALSO **reduces ALL active Hero Ult & `[R]` Command Order cooldowns by `100 cs` (`1.0s`)**, grants **`+5` bonus EN** (`10 → 15` total, capped `150`), and fires a **Solar Beam (`150` dmg, `DAMAGE_BYPASSES_SHIELD`)** from the highest-Lv live Hero at the furthest-left non-boss threat (fallback: Raid Boss). | Max `1` beam per `150` sun collected (excludes start/refund/consolation sun). Never bypasses `MAX_TACTICAL_ENERGY = 150` or Boss 15% cap. | `圣权` / `SOVG`<br>`#FFE066` → `#FF9E2C` |
| **3** | `MagnetPulseGrid (5)` + `GlassCannonSurge (12)` | **超频磁暴阵列**<br>*Overclocked EMP Array* | Every `MagnetPulseGrid` full-row EMP chains **`±1` adjacent row** within `180px` of the target (`120 → 165` dmg, **`+25%` width**), strips `SiegeDemolisher` armed cores inside that hit zone, AND grants the firing Magnet plant **`+25%` attack/recharge speed for `400 cs`** (respects `0.30f` floor). **Pact bite `+20%` still active.** | Per-plant CD `50 cs`; chain does NOT re-trigger `MagnetPulseGrid`. Boss stun capped `90 cs`. Strips max `2` extra items per EMP pulse (anti-lag). | `超磁` / `EMPX`<br>`#4DF5E6` → `#FF4D88` |
| **4** | `PermafrostMark (3)` + `BloodMoonPact (10)` | **血月永冻处决**<br>*Blood-Moon Shatter* | Crits (`+25%` chance from `BloodMoonPact`) against **Chilled OR Frozen** targets deal **`2.5×` instead of `2.0×`**. Any non-boss zombie below **`18%` total HP** while Frozen (`mIceTrapCounter > 0`) **shatters instantly** (bursting `80px` crimson-ice shard for **`45` dmg** + `+3 EN`). **Pact speed `+15%` still active.** | Execute **strictly excludes** `AdaptiveOverlordBoss` & `ZOMBIE_BOSS` (deals normal `2.5x` crit capped `15%` instead). Shard cap `4 / 100 cs`; recursion depth `1`. | `血冰` / `BLDI`<br>`#FF5570` → `#9EE8FF` |
| **5** | `EvolutionSubsidy (9)` + `EliteHunterBounty (11)` | **巨兽炼成悬赏**<br>*Apex Bounty Alchemy* | Killing a Mutant Elite (`mMutantType != None`) **ALSO grants `1` free "Alchemy Charge"** (persisted runtime counter, max `2`, zero extra damage): the next Tier-2 Ultimate Evolution drops **`Lv.3` req → `Lv.2`**, costs **`-60%` total** (replaces `-40%`, never below `40%`!), AND spawns a **`+25` sun burst** per surviving Tier-2 Ultimate on lawn (max `+100`). **Pact `+25%` mutant rate still active.** | Max `2` stored charges (`uint8_t`, reset on stage loss; optional `mAlchemyCharges` derived/safe default `0` if saved mid-run — add 1 byte? Put in `Tag 18` spare byte!). Sun burst capped `+100`/kill. | `炼赏` / `ALCH`<br>`#FFC24A` → `#FF7333` |

- **HUD Display**: Compact golden-prismatic linked badge strip placed right beside existing M7 Relic pips (`x=8..178, y=528..550` above bottom-left Relic/Bond band, or merged seamlessly inside the expanded **Relic/Bond strip** with `0` overlap over `SkillBar x=186..576, y=548..596`). Tap/click opens concise 2-line Duo tooltip (zero hover required).

---

## 3. Pillar 3 — Plant Lv.1–5 Spec/Talent Branch Choice (`Lv.3` Specialization)

### 3.1 Core Rules & Zero-Modal-Clutter UX

At **`Lv.3` (`155 XP`)**, every eligible non-instant plant unlocks a **binary Specialization Branch** (`Branch A: 狂攻 / Offense` vs. `Branch B: 战术 / Utility`):

```cpp
enum class PlantSpecBranch : uint8_t
{
    None    = 0, // Lv.1–2, or ineligible (InstantAsh / LilyPad / FlowerPot / Sprout / Imitater wrapper)
    BranchA = 1, // Offense / DPS / Burst
    BranchB = 2  // Utility / Control / Sustain
};
```

- **Zero Modal Interruption**: Crossing `Lv.3` **NEVER pauses combat** and **NEVER pops a blocking dialog**. The plant automatically activates the player's **Default Spec Mode** (`Smart/A`, `B`, configurable in Codex tab 4), plays a crisp `1.2s` micro-ring burst + floating text `"Lv.3 专精解锁! 点选切换"` (`"Lv.3 Spec Ready! Tap to Swap"`).
- **1-Click / 1-Tap Quick Toggle**:
  - Tapping/clicking any `Lv.3+` plant opens/pins its existing **Inspect Card**, which gains a crisp `2`-button pill row: **`[⚔ A: <ShortName>]`** | **`[✦ B: <ShortName>]`** (`>= 44×36` virtual px / `>= 44dp` mobile tap target).
  - Keyboard shortcut on PC: **`[Z]`** toggles the currently inspected/hovered `Lv.3+` plant between `A ↔ B`.
  - **Anti-Cheese Respec Cooldown**: Switching `A ↔ B` sets `mSpecSwapCooldownCs = 500` (`5.0s`, single-plant) — prevents rapid-frame swapping for free shields/heals/sun bursts while keeping full mid-wave adaptability!
- **Lv.4 / Lv.5 Scaling**: Specialization bonuses operate inside a **single pass** and scale gently at **`Lv.5`** (**`+25%` potency** on the branch's primary scalar — noted in table below as `Lv.3 / Lv.5`).
- **Imitater / Fusion / Hero / Pumpkin Rules**:
  - `SEED_IMITATER` resolves to its mimicked `SeedType` archetype (`mImitaterType`).
  - **Tier-1 / Tier-2 Fusions** inherit the **Host `SeedType`'s** archetype **AND** preserve chosen `PlantSpecBranch` across fusion/evolution (if Fusion changes Host to a different archetype, branch index `A/B` stays `A` or `B` cleanly mapped to the new archetype!).
  - **Hero Plants**: Spec bonuses stack cleanly with Hero `1.5x` DMG / `0.80x` interval (subject to `COMBINED_MIN_INTERVAL_MULT = 0.30f` floor!).
  - **Pumpkin Shell**: Can independently hold `DefenseTank` `Lv.3` spec separately from the inner plant (`mPlantID` keyed in Tag `17`!).

### 3.2 Complete 12-Archetype Specialization Table (`Lv.3 / Lv.5`)

Covers **100%** of `LevelingSystem::PlantLevelArchetype` (`LevelingSystem.h:90-104`):

| Archetype | Example Plants | **Branch A (`狂攻 / Offense`)** (`Lv.3 / Lv.5`) | **Branch B (`战术 / Utility`)** (`Lv.3 / Lv.5`) |
| :--- | :--- | :--- | :--- |
| **`PeaShooter`** | Peashooter, Repeater, Gatling, Threepeater, SplitPea, Puff/Scaredy/Sea, Cactus, Starfruit | **穿透连射 / Piercing Volley**: `+15% / +22%` projectile dmg & every `5th / 4th` shot pierces 1 shield (`DAMAGE_BYPASSES_SHIELD`). | **压制弹幕 / Suppressing Fire**: Firing interval `0.90x / 0.85x` (respects `0.30f` floor) & every `4th` hit micro-knocks small/med foes `+12px`. |
| **`Chill`** | SnowPea, WinterMelon | **极寒碎冰 / Shatter Ice**: `+25% / +35%` dmg vs already Chilled or Frozen targets. | **永冻霜域 / Permafrost Field**: Chill duration `+40% / +60%` & every `6th / 5th` hit applies `70 / 100 cs` Freeze (`PermafrostMark` applies; respects Frostplate immunity). |
| **`Lobber`** | Cabbage, Kernel, Melon | **重炮爆裂 / Heavy Mortar**: Splash/direct dmg `+20% / +28%` & splash radius `+20%`. | **震荡眩晕 / Concussive Lob**: `20% / 28%` chance (`Sexy::Rand`) to apply `90 cs` stun (Boss `45 cs`) & kernel butter chance `+10%`. |
| **`Spray`** | Fume, Gloom | **酸蚀穿透 / Corrosive Mist**: `+20% / +30%` dmg & `+20%` extra dmg vs Helm/Shield HP (`TakeHelm/ShieldDamage`). | **汲魂雾障 / Siphoning Fog**: Heals self (or nearest hurt front plant in `140px`) for `8% / 12%` of dmg dealt (cap `18 HP/s`, respects Anti-Heal!). |
| **`Homing`** | Cattail | **猎首疾刺 / Headhunter Quills**: `+20% / +30%` dmg vs `Mutant`/`Boss` & flying foes (`DAMAGES_FLYING`). | **双翼连追踪 / Twin Tracker**: Fires `+1` bonus `60%`-dmg quill every `3rd / 2nd` volley (`18%` reduced base cooldown? No — keep cadence clean, bonus quill only). |
| **`Cob`** | Cob Cannon | **聚能核弹 / Thermobaric Cob**: Blast dmg `+25% / +35%` (still respects Boss `15%` cap!) & blast radius `+20px`. | **速装弹仓 / Rapid Reload**: Reload duration **`-20% / -30%`** (`3475 cs → 2780 / 2433 cs`) & hits grant `+5 EN`. |
| **`SunProducer`** | Sunflower, TwinSunflower, SunShroom, Marigold | **过载曜阳 / Solar Overdrive**: Sun/coin interval **`0.82x / 0.75x`** (`-18% / -25%` wait). | **护阵生机 / Sanctuary Bloom**: Every sun drop heals adjacent `3×3` plants for **`+25 / +40` HP** (respects Anti-Heal) & grants **`+2 EN`** (cap `4 EN / 100 cs` globally per tile). |
| **`DefenseTank`** | Wall-nut, Tall-nut, Pumpkin | **反甲重刺 / Iron Spikes**: Bites deal **`35 / 55` reflect `DAMAGE_SPIKE`** back (scales w/ `ThornVampirism`!). | **圣盾自愈 / Bastion Regen**: **`18% / 26%` flat DR** (stacks post-Aegis as `×0.82/0.74`, floor `0.30x`) & regens `12 / 20 HP/s` out of bite for `>=2s` (respects Anti-Heal). |
| **`Spike`** | Spikeweed, Spikerock | **裂甲钢刺 / Armor Shredder**: `+30% / +42%` spike dmg & hits slow non-immune foes `-18%` (`150 cs`). | **磁导地脉 / Magnet Grounding**: Every `5th / 4th` spike hit deals `2.0x` Frostplate dmg & pulls `1` loose metal/Siege core within `65px` (`800 cs` CD). |
| **`Chomper`** | Chomper *(incl. IronChomper/Devourer)* | **饕餮暴嚼 / Savage Maw**: Chew time **`-30% / -40%`** & bite vs unswallowable bosses/Gargs `+60%`. | **铁胃反刍 / Bastion Digest**: Swallowing restores **`30% / 45%` max HP** (respects Anti-Heal) + grants **`+8 EN`** + knocks back lane foes `+45px`. |
| **`Support`** | Torchwood, Garlic, Umbrella, Magnet, GoldMagnet, Plantern | **超导增幅 / Conduit Amp**: Torchwood `+12% / +20%` extra pea mult; Magnet CD `-20% / -30%`; Umbrella bounce shockwave `60` dmg; Garlic divert slow `200 cs`. | **协防光环 / Ward Aura**: `3×3` aura gives adjacent plants **`+12% / +18%` DR** (max 1 stack) & **`+6%` faster firing** (`0.94x`, respects `0.30f` floor). Excluded: `LilyPad`, `FlowerPot`, `Sprout`, `Explode-o-nut`, `Giant Wall-nut`. |
| **`InstantAsh`** | Cherry, Jalapeno, Doom, Squash, PotatoMine, Ice-shroom, Blover, Hypno, Gravebuster, Coffee, TangleKelp | *Exempt from `Lv.3` Spec* — instant single-use plants keep existing `★0–5` Mastery explosion/recharge scaling (`+10%/★`, `-6%/★`). | — |

---

## 4. Pillar 4 — Multi-Phase Boss Raid & Counter-Play Escalation

Upgrades live `AdaptiveOverlordBoss` (`Zombie.cpp:852-907`, `9700-9840`, `13315-13440`).
- **Adventure (`Standard`)**: Preserves gentler **3-Phase Overlord** (`100 → 66 → 33%`) so first-time Adventure players aren't walled.
- **Boss Raid Mode (`mIsRaidBoss = true`)**: Triggered on **Garden Defense Wave 3** (all difficulties), **Survival Hard/Endless Flag `5, 10, 15...`**, and **`Inferno` Final Wave**. Upgrades seamlessly into a **4-Phase Boss Raid (`100 → 75 → 50 → 25%`)** with explicit **Counter-Play Break Windows**, **Adaptive Resistance**, and **Anti-Cheese Caps**.

### 4.1 4-Phase Raid Boss Stat & HP Baseline

| Host Chassis Tier (examples) | Base HP (`Lv.5` × `2.4×` Boss) | Raid Difficulty Mult (`Std / Hard / Inferno`) | Effective Raid HP Range | Single-Hit Cap (Normal / **Broken**) | Per-Tick Burst Cap (`100 Hz`) |
| :--- | :---: | :---: | :---: | :---: | :---: |
| Standard Chassis (`Cone/Bucket/Football/Dancer`) | `200 × 2.0 × 2.4 = 960` *(Bucket helm extra)* | `1.35× / 1.85× / 2.60×` | **`1,296 – 2,496` body** *(+scaled helm)* | **`15%`** / **`22%`** | **`22%`** (`30%` Broken) |
| Heavy Raid Chassis (`ZOMBIE_GARGANTUAR` — Flag `10+` Endless / Inferno Garden Wave 3) | `3000 × 1.5 × 1.6 = 7,200` *(tuned cap; never `3000 × 4.8`!)* | `1.00× / 1.35× / 1.75×` | **`7,200 – 12,600`** | **`12%`** / **`18%`** | **`18%`** (`25%` Broken) |

> **Anti-Infinite-Loop Scaling Check (Endless Flag 20+)**: Cap Raid Boss body HP at **`24,000`** (`mBodyMaxHealth <= 24000`) so fights remain tactical 25–45s climaxes rather than HP sponges. **`MowDown()` (Lawn Mower) ALWAYS bypasses ALL caps, shields, and phases** — last-line mowers remain sacred!

### 4.2 Exact 4-Phase Raid Mechanics & Counter-Play Break Windows

| Phase | HP Gate | Ward / Resistance | Active Raid Ability (Exact Timer & Value) | **Hard Counter -> `EXPOSED / 破防` (`250 cs`)** |
| :-: | :-: | :--- | :--- | :--- |
| **P1: 铁甲统帅**<br>*Iron Marshal* | `100% – 75%` | Adaptive Crest (`300 cs` rolling 4-bucket: `Kinetic/Cryo/Blast/Pierce`, max `35%/40%/45%` DR on top bucket `>=45%` share). | **Warcry (`1000 cs`)**: heals `6%` HP + `+25%` speed frenzy (`300 cs`) in `±1` row, `200px`. | Rotate **2+ damage buckets** (e.g., Kinetic + Cryo or Blast + Spray) OR trigger `[E] Overdrive` + Warcry during phase shift. |
| **P2: 极霜护幕**<br>*Glacial Aegis* | `<= 75%` | **Frost-Ward**: Normal `DAMAGE_FREEZE` hits deal **`0.65x`**; **Frostplate Barrier (`18%` `mBodyMaxHealth`)** absorbs hits & blocks Chill/Freeze while intact. | Cleanses Chill/Freeze/Butter · Spawns **`2` escorts** (`Cone`/`Bucket`, valid terrain only; never land in Pool!) · Warcry CD `850 cs`. | **Blue Frostfire** (`2.5x` / `3.0x` w/ `BlueFlameOverload` **AND** `1.25x` body vuln!) OR **Magnet Strip** instant-breaks barrier -> triggers **`EXPOSED` (`250 cs`, `1.35x` dmg taken, `22%` hit cap, `150 cs` stun)**. |
| **P3: 黑铁禁域**<br>*Obsidian Null-Zone* | `<= 50%` | **Iron-Ward**: Non-Frostfire kinetic/blast hits deal **`0.65x`**; projects **`±1` row, `160px` Anti-Heal Field** (`-85%` plant healing, stacks w/ `BlackFootballVanguard` capped at `-85%`). | Cleanses CC · Summons **`1` `SiegeDemolisher` (`7`) OR `1` `ShadowPhantomRider` (`6`)** (terrain legal!) · Fires **1 telegraphed Lane Slam** every `900 cs` (deals `200` dmg to nearest front plant after `150 cs` windup ring; hits Pumpkin first). | **Interrupt windup** with **Magnet/EMP**, **Knockback (w/o plate)**, **`[W] Absolute Zero`**, or **Freeze/BloodGloom** on the Phantom summon -> breaks Null-Zone + triggers **`EXPOSED` (`250 cs`, `1.35x` dmg, `22%` hit cap, `150 cs` stun)**. |
| **P4: 终局暴走**<br>*Sovereign Apocalypse* | `<= 25%` | Adaptive resistance resets to **`0%`** (pure DPS race + survival check!) · Immune to Hypnosis/Knockback/Stun `> 90 cs`. | Cleanses CC · Permanent **`+20%` speed / `+25%` bite** (`+30%/+35%` Inferno) · Warcry CD **`650 cs`** · **Enrage Timer `2200 cs` (`22s`)**: when `0`, heals `5%` HP & pulses `+15%` speed every `600 cs` (prevents infinite stall). | **ALL** Tier-2 Ultimates, Hero `[R]` Command Order, Dual-Relic Duos, and `Cryo/BloodGloom` execute damage shine cleanly — **NO** artificial lockout, thrilling finish! |

- **Victory Cleanup (`SpawnLevelAward` Bug-Fix Parity)**: When the Raid Boss dies (or is mowed) on the final wave, `Board`/`Challenge` executes cap-bypassing death sweep on any remaining escorts (`CleanupMutantSummons` + `KillForLevelAward`) so nothing keeps chewing plants behind the Trophy!
- **Top-Center Slim Raid Bar**: Visible ONLY while `mIsRaidBoss` is alive: `x=210..590, y=92..116` (`h=24px`, translucent obsidian glass bevel, **zero opaque sticker**), showing Name + Phase Pips (`●●●●` → `●○○○`) + Adaptive Bucket Icon + `EXPOSED` gold flash + Enrage countdown (`P4` only).

---

## 5. Mandatory Edge-Case & Interaction Matrix

| Terrain / System / Entity | Pillar 1: Zen Resonance & Garden Defense | Pillar 2: Dual-Relic Duos | Pillar 3: `Lv.3` Plant Specs | Pillar 4: 4-Phase Raid Boss |
| :--- | :--- | :--- | :--- | :--- |
| **Grass (`Day/Night`)** | Standard 5-row lawn; Garden Defense maps `8×4` to cols `0..7`, rows `0..3` + open row `4`. | Full effects; EMP chains `±1` row clamped `[0, 4]`. | Full 12 archetypes; `Spike` Branch B pulls `SiegeDemolisher` core. | Full 4 phases; escorts valid across `[0, 4]`. |
| **Pool (`Lily Pad` / 6-row)** | Resonance active; Garden Defense stays Grass (no water drowning). | `MagnetPulseGrid` EMP hits submerged snorkelers (`DAMAGES_SUBMERGED`). | Lily Pad itself excluded from `Support` Spec; plant ON Lily Pad keeps Spec normally. | Escorts NEVER spawn non-aquatic zombies in Pool rows (`2, 3`); Boss stays on host terrain. |
| **Roof (`Flower Pot` / Slope)** | Resonance active; Garden Defense stays Grass. | `Artillery`/Cryo/Beam ignore slope safely (direct hit/AoE); no off-screen projectile desync. | Flower Pot excluded from `Support` Spec; Lobber/Pea ON Pot preserves slope trajectory. | Escorts exclude `Digger`; Raid Boss respects Roof elevation Y-offset for hitbox/bar. |
| **Fog** | Resonance active; no fog in Garden Defense. | EMP/Solar Beam reveal briefly via hit flash without altering fog logic. | `Plantern` `Support` Branch B gives `3×3` ward aura inside fog. | Raid Bar remains visible even inside Fog so phase telegraphs are never blind! |
| **Pumpkin Shell** | Copied cleanly if potted? Vanilla Zen has no Pumpkin-on-pot; temporary siege Pumpkin works normally. | `UnbreakableWill` + Duo #1 (`Aegis Thorn`) evaluate on **whichever plant took the hit** (Pumpkin takes bites first!). | Pumpkin can roll its own `DefenseTank` `Lv.3` Spec **independently** of the plant inside it! | P3 Lane Slam damages Pumpkin shell FIRST before inner plant. |
| **Imitater** | `SEED_IMITATER` in Zen never copies pots; in battle resolves to `mImitaterType`. | Uses effective `mImitaterType` for bond/relic checks. | Resolves `PlantLevelArchetype` via effective `mImitaterType` after morph. | N/A. |
| **Coffee Bean / Sleep** | Sleeping Mushroom garden pots still count if happy `PLANTAGE_FULL`. | Sleeping plants do NOT trigger Duo `SolarDynamo` beams / `EMP`. | Spec stays stored while asleep, **activates immediately** on Coffee Bean wake-up (`!mIsAsleep`). | N/A. |
| **Torchwood** | Works normally in Garden Defense. | Duo #0 (`Cryo-Blue Superconductor`) converts `CryoChain` directly to `BlueFrostfire`. | `Torchwood` `Support` Branch A boosts passed peas `+12% / +20%`. | Ignites peas for P2 Frost-Ward `2.5x/3.0x` shatter! |
| **Umbrella Leaf** | Protects Garden Defense from Bungee/Catapult if picked. | Bounces catapults normally; does NOT trigger Duo #3 EMP. | `Umbrella` `Support` Branch A adds `60` bounce shockwave. | Doesn't deflect P3 melee Lane Slam (ground attack). |
| **Magnet-shroom / `MagnetNut`** | Strips metal in Garden Defense Wave 1–3. | Primary trigger for Duo #3 (`Overclocked EMP Array`); core disarm takes priority over helm/pickaxe. | `Support` Branch A trims Magnet CD `-20%/-30%`; `Spike` B adds `65px` core pull. | **Hard Counter** for P2 Frostplate & P3 windup! Triggers `EXPOSED` (`250 cs`). |
| **Bungee / Digger / Ladder / Jack-in-the-Box** | Bungee blocked on non-targetable empty pots; Digger stays Grass. | Duo #3 strips Ladder/Jack-box/Pickaxe; Duo #4 executes Frozen Digger `<18%` HP. | `PeaShooter` A bypasses Ladder shield every 5th shot; `SplitPea` keeps rear shot Spec. | Bungee/Digger/Zamboni/Catapult/Boss excluded from `CanZombieBeBossHero()`! |
| **Zomboni / Gargantuar Crush** | Temporary siege KO marks pot `"Resting"` (zero loss!). | **Crush bypasses** `UnbreakableWill` 1-HP save & Duo #1 reflect pulse (DR still applies if shield already active). | Crush kills instantly (bypasses `DefenseTank` Branch B regen). | Raid Boss `Gargantuar` smash respects Pumpkin-first rule. |
| **Hypnotized Zombies** | Never attack potted garden meta. | Duo #4 execute excludes `mMindControlled`; Duo #3 EMP skips allies. | Spec attacks skip `mMindControlled` except `ShadowDevour` neutral checks. | Raid Boss is **100% immune** to Hypnosis (`CanBeHypnotized() == false`). |
| **Survival Endless** | Resonance snapshot persists across `mSurvivalStage` repicks (re-read NOT allowed mid-run!). | Up to 3 Duos active; lag caps guarantee smooth 60fps past Flag 30. | Specs persist across Endless repick stages via Tag `17`. | Flag `5/10/15+` spawns 4-Phase Raid Boss (HP capped `24,000`). |
| **I, Zombie / Vasebreaker** | **OFF** (`Tag 19` omitted). | **OFF**. | **OFF** (`Tag 17` omitted). | **OFF** (`Tag 18` omitted). |
| **Almanac & Quick Codex** | Garden Trophy display + Harmony badge in Zen & Almanac footer; `[护园战]` help line. | New **Codex Tab 4 (`双契与专精 / Duos & Specs`)** shows discovered `6` Duos (`???` shadow until unlocked!) + spec summary. | Almanac plant inspect line adds 1-line `Lv.3` A/B preview (read-only). | Almanac Boss card upgraded to show 4-phase icons & break counters. |
| **Store Unlock** | Zero Store paywall; Trophy milestones are earned strictly via gameplay. Optional future cosmetic pot skin slot only. | Purely in-match roguelike draft. | Purely in-match XP. | N/A. |
| **Demo (`.dmo` v8)** | **OFF** when `mApp->mPlayingDemoBuffer != nullptr` (`0` RNG, `0` wall-clock calls). | **OFF** during `.dmo`. | **OFF** during `.dmo`. | **OFF** during `.dmo`. |

---

## 6. Mobile Touchscreen Ergonomics (iOS & Android)

*(All UI built touch-ready in Phase 1; native packaging/device pass executes in Phase 2 ONLY when explicitly requested.)*

1. **Zero Hover-Only Actions**: Every Duo badge, `Lv.3` Spec toggle, Raid Boss phase pip, and Zen `[护园战]` button supports single-tap inspect/toggle.
2. **Minimum Hit Targets & Safe Areas**:
   - Zen **`[护园战 / Defend]`** button: `>= 120×48` virtual px (`>= 48dp`), anchored inside safe-area bottom-left.
   - `Lv.3` Spec pill **`[⚔ A] | [✦ B]`** inside Inspect Card: each pill `>= 96×40` virtual px (`>= 44dp` with padding).
   - Dual-Relic Duo chip: `>= 44×44` tap target opening crisp 2-line popover (`auto-dismiss` on outside tap or `4s`).
   - Relic Draft cards (incl. Garden Defense Wave 1/2): `>= 180×210` virtual px with Duo `"契合!"` crest clearly legible at `6"` phone screen size.
3. **Background Suspend & Autosave**: `SDL_EVENT_WILL_ENTER_BACKGROUND` flushes `Tags 17, 18, 19` + `user{mId}_ext.v4` cleanly — resuming mid-Garden-Defense Wave 3 mid-P3 with 1 Duo, 14 specialized plants, and an open Relic Draft restores **exact state** without re-rolling RNG or re-firing Warcries.
4. **No Blocking Keyboard-Only Prompts**: `[Z]` spec swap is PC-convenience only; tap-to-swap works identically on Android/iOS.

---

## 7. Exact `.v4` TLV Wire Schemas (Explicit Little-Endian Primitives)

All fields written via `PortableSaveContext::SyncUInt8/UInt32/Int32` (`ToLE*`/`FromLE*`); omit Tag when all fields are default so vanilla saves stay byte-identical.

### 7.1 `SAVE4_CHUNK_LEVELING (21)` — New Tags `17`, `18`, `19`

| Tag | Name | Exact LE Layout | Defaults on Older `.v4` |
| :-: | :--- | :--- | :--- |
| **`17`** | `LEVELING_FIELD_PLANT_SPECS` | `uint32_t count` + `count × 8` bytes: `{ uint32_t mPlantId, uint8_t mSpecBranch (0..2), uint8_t mReserved[1], uint16_t mSpecSwapCdCs }` (emit only plants with `mSpecBranch != 0` or `mSpecSwapCdCs > 0`) | All plants `mSpecBranch = 0, cd = 0` |
| **`18`** | `LEVELING_FIELD_BOSS_RAID_STATE` | Fixed **`32` bytes**: `uint32_t mBossZombieId (4)` + `uint8_t mIsRaidBoss (1)` + `uint8_t mResistBucket (1)` + `uint8_t mAlchemyCharges (1)` + `uint8_t mFlags (1)` + `int32_t mResistBps (4)` + `int32_t mBreakWindowTimer (4)` + `int32_t mAdaptWindowTimer (4)` + `int32_t mEnrageTimer (4)` + `int32_t mSlamCooldown (4)` + `int32_t mTickBlastAccum (4)` *(note: `mBucketDmg[4]` may start zeroed safely on reload OR bump to `48` bytes if exact mid-window carry needed — freeze **`32B`** minimal or **`48B`** exact in `SaveGame.cpp` + converter; **spec locks `48` bytes** by appending `int32_t mBucketDmg[4] (16)`!)* | `mIsRaidBoss = false`, all timers/charges/buckets `0` |
| **`19`** | `LEVELING_FIELD_ZEN_GARDEN_DEFENSE` | `24`-byte header: `uint8_t mGardenDefenseActive (1)` + `uint8_t mGardenDefenseWave (1)` + `uint8_t mGardenDefenseDiff (1)` + `uint8_t mHarmonyTier (1)` + `uint8_t mStartingEnBonus (1)` + `uint8_t mBlessingAvail (1)` + `uint8_t mStartingSunBonus (1)` + `uint8_t mResonanceHpPct (1)` + `uint32_t mSeedCount (4)` + `uint32_t mTrophyEarnedRunMask (4)` + `uint32_t mReserved0 (4)` + `uint32_t mReserved1 (4)` + **`mSeedCount × 4` bytes**: `{ uint16_t mSeedType, uint8_t mMasteryBonusPct (0..24), uint8_t pad }` | All `0` (`mGardenDefenseActive = false`, `0` bonuses) |

*Note on Tag `18` size*: Lock **`LEVELING_BOSS_RAID_STATE_SIZE = 48U`** (`32B` header + `4 × int32_t mBucketDmg[4]`, exact LE format `<IBBBBiiiiiiiii`? Verify exact struct string: `<IBBBBiiiiiiiiii` = `1×4 + 4×1 + 10×4 = 48` bytes!).

### 7.2 `user{mId}_ext.v4` (`PlayerInfo.cpp`) — New Field `UEXT_FIELD_GARDEN_META = 5`

Fixed **`32` bytes** LE (`<BBHIIIIII` = `1+1+2 + 6×4 = 28` → add `uint32_t mReserved = 0` = **`32` bytes** `<BBHIIIIIII`):
- `uint8_t mZenResonanceEnabled` (`0/1`, default `0` = opt-in!)
- `uint8_t mDefaultSpecPreset` (`0 = Auto/A`, `1 = Always A`, `2 = Always B`)
- `uint16_t mGardenTheme` (`0 = Classic`, `1 = Sunrise`, `2 = Moonlit`, `3 = Jade`, `4 = Golden Sanctuary`)
- `uint32_t mGardenTrophyMask` (Bits `0..4` from §1.2)
- `uint32_t mUnlockedSpecimenMask` (Bits `0..7` for Tier-2 Ultimates `14..21`)
- `uint32_t mUnlockedDuoMask` (Bits `0..5` for the 6 Dual-Relic Duos)
- `uint32_t mDefenseBestTierCleared` (`0 = none`, `1 = Std`, `2 = Hard`, `3 = Inferno`)
- `uint32_t mDailyClearDayKey` (`YYYYMMDD` from `GetNowTime()`/`GetLocalTime()`)
- `uint32_t mDailyClearCount` (resets to `0` when `dayKey` advances)
- `uint32_t mReserved` (`0`)

---

## 8. Engineering Impact Table (Downstream Handoff)

| Agent / Subsystem | Exact Scope & Changes |
| :--- | :--- |
| **`pvz-engine-core`** (`LevelingSystem.{h,cpp}`) | Add `DualRelicComboId (0..5)`, `PlantSpecBranch (0..2)`, `DamageBucket (0..4)`, `M8BoardModifiers` / `GetActiveDuoMask()`, `GetDuoName/Tag/Desc/Color()`, `GetPlantSpecInfo(archetype, branch, lv)`, `GetSpecimenMasteryBoost()`. Zero `ConstEnums.h` edits! |
| **`pvz-board-core`** (`Board.{h,cpp}`) | Add `mZenSnapshot`, `mGardenDefenseActive/Wave/Diff`, `mActiveDuoMask`, `mAlchemyCharges`, `mRaidBossState`, `mDefaultSpecPreset`. Lock Zen snapshot at `InitLevel()` (`GetNowTime/GetLocalTime` only!). Hook `Duo #0..#5` procs w/ `sInDuoHook` guard, `Lv.3` spec auto-unlock + `500 cs` toggle, `[Z]` hotkey, Garden Defense Wave 1/2/3 transitions + Wave 1/2 Relic Draft, Codex Tab 4 (`Duos & Specs`). |
| **`pvz-combat-plants`** (`Plant.{h,cpp}`, `Projectile.cpp`) | Add runtime `mSpecBranch`, `mSpecSwapCdCs`. Apply all 11 active `PlantLevelArchetype` A/B specs cleanly in single-pass math (`RefreshStatsForLevelingState`, `ComputeScaledProjectileDamage`, `DoRowAreaDamage`, `UpdateProduction`, `MagnetShroomAttactItem`, `Chomper` digest, `Spike` shred/pull, `Support` aura). Preserve `mSpecBranch` across fusion/evolution; Pumpkin independent. |
| **`pvz-combat-zombies`** (`Zombie.cpp`) | Upgrade `AdaptiveOverlordBoss` with `mIsRaidBoss` **4-Phase** state machine (`P1 100→75`, `P2 Frostplate 18%`, `P3 Iron-Ward + Lane Slam + Anti-Heal + summon`, `P4 Enrage 2200 cs`), 4-bucket adaptive resistance (`mBucketDmg[4]`, `300 cs` decay), `EXPOSED` break window (`250 cs`, `1.35x`, `22%` hit cap), `24,000` HP Endless cap, `SpawnLevelAward()` cap-bypass sweep. |
| **`pvz-modes-progression`** (`Challenge.cpp`, `ZenGarden.cpp`) | Implement `BuildZenResonanceSnapshot()` (`GetNowTime/GetLocalTime` only!), Specimen Conservatory pots (reusing `assets/fusions/sprite_22..29.png`), cosmetic lighting tint themes, **Garden Defense launcher & non-destructive `mPottedPlant[]` snapshot/KO `"Resting"` tag**, daily cap & trophy awards. |
| **`pvz-ui-widgets`** (`Board` HUD, `AlmanacDialog.cpp`, `ZenGarden` UI) | Zero-opaque-sticker HUD: Zen **`[护园战]`** button + **`[共鸣: 开/关]`** pill, Relic Draft Duo **`"契合!"`** shimmer crest, Duo badge strip + popover, `Lv.3` **`[⚔A] | [✦B]`** toggle inside Plant Inspect Card, Top-Center slim Raid Boss bar (`x=210..590, y=92..116`), Codex Tab 4, Almanac 4-Phase Boss & Spec previews. |
| **`pvz-animation-effects` / `pvz-graphics-renderer` / `pvz-audio-music`** | Reuse procedural `LevelingVfx` for Duo awakening flash, Superconduct arcs, Aegis Thorn spikes, Solar Beam, P3 Slam windup ring, `EXPOSED` shatter burst (dual GLSL ES 1.00 / 1.20 safe). Existing `FOLEY_*` cues scaled cleanly. |
| **`pvz-asset-pipeline`** | Optional clean-room SVG/PNG overlay badges for 6 Duos + 5 Garden Trophies + 3 lighting vignettes (fallback to procedural draw if absent); CN/EN localization strings (`§1–§4`). |
| **`pvz-save-demo`** (`SaveGame.cpp`, `PlayerInfo.cpp`, `scripts/pvzp-v4-converter.py`) | Add `SAVE4_CHUNK_LEVELING` **Tags `17` (`4+N*8B`), `18` (`48B`), `19` (`24+K*4B`)** + `UEXT_FIELD_GARDEN_META = 5` (`32B`). Keep `PottedPlant` (`0x58B`) & `SyncPlant/ZombieTailPortable` untouched. Mirror exact constants/layouts/validators in `pvzp-v4-converter.py`. |
| **`pvz-mobile-ios-android`** *(Phase 2 — on-demand only)* | Verify `>=44–48dp` touch targets, safe-area Raid Bar / Zen button, tap-only popovers, and suspend/resume autosave of Tags `17–19`. |
| **`pvz-test-engineer` / `pvz-qa-verifier`** | Execute acceptance suite (§8.1) + independent read-only audit before PC sign-off. |

### 8.1 Mandatory Acceptance & Automated Test Scenarios

1. **Zen Resonance & Determinism**: Fresh profile defaults `mZenResonanceEnabled = false` (`0` bonuses). Toggling ON with `5/12/20` happy `PLANTAGE_FULL` pots grants exact Tier 1/2/3 EN/sun/Mastery; species bonus hard-caps at `+24%`; `GetNowTime`/`GetLocalTime` only (static grep zero raw `time()`/`localtime()`); mid-match garden changes do NOT alter active match snapshot.
2. **Garden Defense Zero-Loss & 3-Wave Flow**: Requires `>= 4` non-sprout pots (or finished Adventure); launches Waves 1/2/3 with Relic Draft after Waves 1 & 2; KO'ing/fusing/shoveling ALL plants inside siege leaves `mPlayerInfo->mPottedPlant[]` **byte-identical** (only cosmetic session `"Resting"` badge). Daily clears `1..3` grant full rewards; clear `4` scales to `30%` coins / `50` XP.
3. **All 6 Dual-Relic Duos**: Complete coverage check (`12/12` relics paired uniquely). Verify `Cryo-Blue` turns bursts to `BlueFrostfire 125px / 100 dmg`; `Aegis Thorn` reflects `120%` during `Will` & blocks heal under Anti-Heal; `Solar Sovereignty` cuts Hero/Order CD `-100 cs` + fires `150` beam; `Overclocked EMP` chains `±1` row + strips `SiegeDemolisher` core without looping; `Blood-Moon Shatter` crits `2.5x` & executes non-boss Frozen `<18%` (never Boss); `Apex Bounty Alchemy` drops `Evolution` req to `Lv.2` at `-60%` cap `2` charges; Pact penalties stay active on Duos #3/#4/#5!
4. **`Lv.3` Plant Specs**: Crossing `155 XP` auto-assigns preset without pausing/modal; `A ↔ B` toggles cleanly with `500 cs` anti-cheese CD; `Imitater` resolves target archetype; `Pumpkin` holds independent `DefenseTank` spec; Fusion/Evolution preserves spec cleanly; `InstantAsh`/`LilyPad`/`FlowerPot` stay exempt; `PeaShooter`/`Chill`/`Lobber`/`Spray`/`Homing`/`Cob`/`SunProducer`/`DefenseTank`/`Spike`/`Chomper`/`Support` match exact Lv.3/Lv.5 numbers.
5. **4-Phase Raid Boss**: Adventure Standard stays 3-Phase; Garden Wave 3 / Endless Flag `5+` / Inferno Final Wave triggers 4-Phase (`75/50/25%`). P2 Frost-Ward breaks via Blue Frostfire/Magnet -> `EXPOSED 250 cs (1.35x, 22% cap)`; P3 Anti-Heal & Lane Slam respect Pumpkin-first & interrupt on Magnet/AbsoluteZero; P4 resets resist & enrages at `2200 cs`; Endless HP capped `24,000`; `MowDown()` & `SpawnLevelAward()` ALWAYS kill cleanly!
6. **`.v4` Save Roundtrip & Vanilla Isolation**: Tags `17`, `18` (`48B`), `19`, and `UEXT_FIELD_GARDEN_META = 5` (`32B`) roundtrip byte-identically across `SaveGame.cpp` and `pvzp-v4-converter.py`; older M7 `.v4` saves load cleanly with zero specs/raid/zen bonuses; disabled/`I, Zombie`/`.dmo` v8 playback emit ZERO tags `17..19` and consume ZERO `Sexy::Rand`.
