<!--
Copyright (C) 2026 Zhou Qiankang <wszqkzqk@qq.com>
SPDX-License-Identifier: LGPL-3.0-or-later
-->

# Game Modes & Zen Garden Integration Spec (`GDD-EPIC-006C`)

| Metadata | Value |
| :--- | :--- |
| **Document ID** | `GDD-EPIC-006C` (Iteration #6–#8 / Modes, Difficulty & Zen Garden Loop) |
| **Status** | Design Spec — Ready for Phase 1 Implementation (Windows PC first; C++20 & Android/iOS touch clean) |
| **Classification** | **New Gameplay Feature** (gated behind `Board::IsLevelSystemActive()` / `IsPlantLevelingActive()`; **NOT** `#ifdef PVZP_DO_FIX_BUGS`; zero impact on vanilla 1.2.0.1073 saves & `.dmo` v8 replays) |
| **Companion Specs** | `iter6-multistage-fusion-tree.md` (`GDD-EPIC-006`), `iter6-zombie-evolution-spec.md` (`SPEC-COMBAT-ZOMBIES-006`), `iter6-unique-systems-evolution.md` (`GDD-EPIC-006B`) |
| **Verified Baseline** | `src/Lawn/Challenge.{h,cpp}`, `src/Lawn/ZenGarden.{h,cpp}`, `src/Lawn/Board.cpp`, `src/Lawn/System/LevelingSystem.{h,cpp}`, `src/Lawn/System/PlayerInfo.{h,cpp}`, `src/Lawn/System/SaveGame.cpp`, `src/ConstEnums.h` |
| **Clean-Room Policy** | **100% Clean-Room** — zero PopCap/EA asset rips; Zen Garden & Garden Defense reuse native pots, `assets/fusions/sprite_22..29.png`, procedural lighting tints, and existing `FOLEY_*`/`SOUND_*` cues |
| **Author** | `pvz-modes-progression` |

---

## 1. Critical Codebase Audit Findings (Must Fix Before Shipping M6–M8!)

Direct inspection of `Challenge.cpp`, `LevelingSystem.cpp`, and `Board.cpp` uncovered **5 concrete softlock / balance bugs** that MUST be resolved when wiring Tier-2 Ultimates (`14..21`), Difficulty Tiers (`标准 / 困难 / 炼狱`), and the 5 Mutant/Elite Zombies:

| # | Bug / Gap Found (Verified Location) | Failure Mode if Unfixed | Exact Fix Required |
| :-: | :--- | :--- | :--- |
| **1** | `IsPlantLevelingAllowedInGameMode()` (`LevelingSystem.cpp:355-370`) omits **`GAMEMODE_CHALLENGE_SEEING_STARS`** | `CheckForCompleteArtChallenge()` (`Challenge.cpp:2039-2060`) requires exact `aPlant->mSeedType == aSeedType` (`SEED_STARFRUIT`). Mutants/affixes or accidental fusions could stall or trivialize the puzzle. | Add `case GAMEMODE_CHALLENGE_SEEING_STARS:` to `IsPlantLevelingAllowedInGameMode()` (returns `false`). Force `mMutantSpawnsEnabled = false` and `mask = 0`. |
| **2** | `IsLevelingAllowedInGameMode()` (`LevelingSystem.cpp:314-353`) omits **`GAMEMODE_CHALLENGE_SLOT_MACHINE`** | Win condition is `mBoard->mSunMoney >= 2000` (`Challenge.cpp:1766-1775`). `SunPea`/`SunShield`/`[Q] SunSurge` trivialize it, while Evolution surcharges delay victory or spend required roll sun. | Add `case GAMEMODE_CHALLENGE_SLOT_MACHINE:` to `IsLevelingAllowedInGameMode()` (returns `false`) — preserves pure vanilla Slot Machine pacing and `.dmo` parity. |
| **3** | `Challenge::SpawnLevelAward()` (`Challenge.cpp:2033`) clears remaining zombies with `aZombie->TakeDamage(1800, 0U)` | When `AdaptiveOverlordBoss` (15% single-hit cap, 22% per-tick cap) or intact `FrostplateElite` (50% DR) is alive at award spawn, `TakeDamage(1800, 0U)` **leaves them alive** chewing plants during the victory sequence! | Replace cleanup loop damage with a cap-bypassing kill path (e.g., `DieNoLoot()` or `KillForLevelAward()` mirroring `MowDown()` bypass) + call `CleanupFlagSquad()` / `CleanupMutantSummons(false)`. |
| **4** | `Challenge::SpawnZombieWave()` (`Challenge.cpp:2722-2737`) swaps `ZOMBIE_FLAG` → `ZOMBIE_NORMAL` on continuous-mode final wave (`mCurrentWave == mNumWaves - 1`) | In Survival Endless, `IsFlagWave()` stays `true` on every looping final wave: `RollWaveAffixes()` would re-roll every loop, and `BerserkFlagBearer` would miss its `ZOMBIE_FLAG` chassis! | Roll/refresh Wave Affixes **only once per stage Flag boundary** (not on repeated endless wave-`19` overflow ticks) and allow `BerserkFlagBearer` only when an authentic `ZOMBIE_FLAG` spawns (or capped `1` on wave `9` / stage entry). |
| **5** | `.v4` TLV Tag ID **`15`** overlaps across companion specs | `SPEC-COMBAT-ZOMBIES-006` assigns Tag `15` to `LEVELING_FIELD_ADAPTIVE_BOSS`, while `GDD-EPIC-006B` mentions Tags `15..17` for Talent/Hero/Skill extensions. | Lock non-overlapping IDs with `pvz-save-demo`: `12` reserved optional partner, **`13` `DIFFICULTY_AFFIXES`**, **`14` `MUTANT_ZOMBIES`**, **`15` `ADAPTIVE_BOSS`**, **`16..18` `GDD-EPIC-006B`**, **`19` `ZEN_GARDEN_BUFF_SNAPSHOT`** (optional). |

*Additional hygiene check*: `IsLevelingAllowedInGameMode()` should also keep **`GAMEMODE_CHALLENGE_SHOVEL`**, **`GAMEMODE_CHALLENGE_SQUIRREL`**, and **`GAMEMODE_CHALLENGE_ICE`** locked to `mMutantSpawnsEnabled = false`, `mask = 0` (`UpdateZombieSpawning()` in `Challenge.cpp:2663, 2668` returns `true` for `ICE`/`SQUIRREL`, and `SHOVEL` only dispenses `SEED_PEASHOOTER` on conveyor line `1504`).

---

## 2. Mode-by-Mode Integration Matrix

Legend: **Lv/Fuse** = Plant Leveling + Tier-1/Tier-2 Fusion + `Q/W/E/R` · **Diff** = `标准 / 困难 / 炼狱` scaling · **Mutant** = 5 Archetypes + Wave Affixes · **Surcharge** = Tier-2 Evolution sun fee rule.

| Mode Category (`ConstEnums.h`) | Lv / Fuse / Tier-2 | Difficulty Tiers | Mutants & Affixes | Special Rules & Softlock Guards |
| :--- | :-: | :-: | :-: | :--- |
| **Adventure First-Time** (`1-1`..`5-9`, excl. `1-5`) | **ON** (`1-5` Bowling OFF) | **ON** (`Standard` default) | `1-1..1-3` on `Standard`: **OFF**. `1-4+` / `Hard` / `Inferno`: **ON** per `SPEC-COMBAT-ZOMBIES-006` §3.1 | Conveyor levels (`1-10`, `2-10`, `3-10`, `4-10`): **waive Evolution surcharge** for `CURSOR_TYPE_PLANT_FROM_USABLE_COIN`. `1-10`..`4-10` seed lists (`Challenge.cpp:1409-1484`) naturally allow Tier-1 & select Tier-2 upgrades without softlock. |
| **Adventure Replay** (`mFinishedAdventure >= 1`) | **ON** | **ON** (pre-level selector unlocked!) | **ON** (full 5 archetypes + Power-Spike Director) | **Signature NG+ Loop**: Full seed roster + Zen Garden Resonance active (Section 3.1). `Hard`/`Inferno` award `1.25×`/`1.60×` Mastery XP & `1.20×`/`1.35×` EN. |
| **Final Boss** (`GAMEMODE_CHALLENGE_FINAL_BOSS`, `5-10`) | **ON** (no zombie devour) | **Bounded** (`1.0× / 1.25× / 1.50×` HP & head-timer) | **OFF** (`mask = 0`, `ZOMBIE_BOSS` excluded) | `IsZombieImmuneToLeveling(ZOMBIE_BOSS)` remains `true`. **Strictly preserve** 5-row vs 6-row `BossCanStompRow()` bounds. Conveyor (`Challenge.cpp:1485-1500`) stays free of sun surcharge; `SpawnLevelAward` bypasses caps. |
| **Survival Normal** (`STAGE_1..5`, 5 flags) | **ON** | **ON** (locked at stage 0 start!) | **ON** (1/2/3 affixes max; Flag wave elites) | `mDifficultyTier` & `mMutantSpawnsEnabled` persist across `mSurvivalStage` transitions (MUST NOT reset in `InitZombieWaves()`). `AdaptiveOverlordBoss` eligible on Flags 3–5. |
| **Survival Hard** (`STAGE_1..5`, 10 flags) | **ON** | **ON** (locked at stage 0 start!) | **ON** (full 5 archetypes + `AFFIX_OVERCLOCK_BOSS` on Boss flags) | `InitZombieWavesSurvival()` (`Challenge.cpp:2250-2281`) respects Pool/Roof/Grave constraints; `MechaSummonerLord` never spawns land drones into Pool rows. |
| **Survival Endless** (`STAGE_1..5`, infinite) | **ON** | **ON** (locked at stage 0 start!) | **ON** (full Power-Spike Director; `FrostplateElite` can ride `ZOMBIE_GARGANTUAR`) | **Anti-Infinite-Loop Rule**: On looping final wave (`Challenge.cpp:2722`), lock affix mask to the stage's Flag roll (no per-loop churn). Cap stacked `Inferno (1.85×) × Lv.5 (2.0×) × Boss (2.0×)` + Red-Eye (`6000` base) so 2–3 Tier-2 Ultimates + Hero Duos stay viable past Flag 30. **Save/resume at Seed Chooser** persists Tag `13`. |
| **Last Stand** (`GAMEMODE_CHALLENGE_LAST_STAND`) | **ON** | **ON** | **ON** (starts **only** during `STATECHALLENGE_LAST_STAND_ONSLAUGHT`!) | Starting `5000` sun does **not** bypass the `Lv.3` Evolution gate — prevents trivial setup turn-1 spam. `LastStandCompletedStage()` (`Challenge.cpp:4880-4904`) trims digest/magnet cooldowns to `<=200 cs` cleanly for `IronDevourer` & `SolarMagnetAegis` and retains `mDifficultyTier`, `mIsHero`, `mFusionType`, `mPlantLevel`. |
| **Mini-Games — Standard Combat** (`SUNNY_DAY`, `BIG_TIME`, `RESODDED`, `HIGH_GRAVITY`, `SPEED`, `GRAVE_DANGER`, `POGO_PARTY`, `WAR_AND_PEAS`, `WAR_AND_PEAS_2`) | **ON** | **ON** | **ON** (terrain & roster-filtered!) | • `SPEED` (`Challenge.cpp:1949`): double `mBoard->UpdateGame()` ticks stay deterministic (all timers in `cs`).<br>• `GRAVE_DANGER` (`2673-2718`): grave spawns cleanly trigger plant death & Hero recount.<br>• `WAR_AND_PEAS(_2)`: `IsZombotany()` excluded from `CanZombieBeMutant()` so plant-head identity is intact.<br>• `POGO_PARTY`: `AFFIX_PHANTOM_FLANK` suppressed (pogo-only theme). |
| **Mini-Games — Conveyor / Rain** (`RAINING_SEEDS`, `LITTLE_TROUBLE`, `STORMY_NIGHT`, `BUNGEE_BLITZ`, `INVISIGHOUL`, `COLUMN`, `PORTAL_COMBAT`) | **ON** | **ON** (except `COLUMN` advisory cap: `Standard`/`Hard` recommended) | **Filtered** (`no Digger` on Roof; `no land drone` in Pool; `no PhantomFlank` in `BUNGEE_BLITZ`) | • **All Usable Coins & Conveyor Packets**: Evolution sun surcharge **waived** (`CURSOR_TYPE_PLANT_FROM_USABLE_COIN`).<br>• **`PORTAL_COMBAT`** (`Challenge.cpp:3205-3234`): `BlueGatling`, `FrostfireTri`, `SolarCannon` MUST target via `CanTargetZombieWithPortals()`. Peas exiting portals keep `BlueTorch` / `FrostfireTri` ignition.<br>• **`COLUMN`**: Evaluate `Lv.3` Tier-2 Evolution **per tile** (never column-clone an evolution or double-deduct surcharge across the column!).<br>• **`INVISIGHOUL`**: `DrawMutantGroundAura()` / `DrawMutantOverlay()` MUST obey `IsZombieHiddenForOverlay()` so invisible zombies are never leaked by mutant rings! |
| **Mini-Games — Themed Vehicle/Air** (`BOBSLED_BONANZA`, `AIR_RAID`) | **ON** | **ON** | **ON (filtered)** | `BOBSLED_BONANZA`: `MechaSummonerLord` uses `ZOMBIE_LADDER` fallback where needed; `GlacialSpike` / `IronDevourer` tire-pop shines against Zombonis. `AIR_RAID`: `AFFIX_PHANTOM_FLANK` excludes `ZOMBIE_DIGGER` (Roof). |
| **Mini-Games — Excluded Puzzle/Arcade** (`WALLNUT_BOWLING`, `WALLNUT_BOWLING_2`, `ART_CHALLENGE_WALLNUT`, `ART_CHALLENGE_SUNFLOWER`, **`SEEING_STARS`**, **`SLOT_MACHINE`**, `BEGHOULED`, `BEGHOULED_TWIST`, `WHACK_A_ZOMBIE`, `ZOMBIQUARIUM`, `SHOVEL`, `SQUIRREL`, `ICE`) | **OFF** *(fixes #1 & #2!)* | **OFF** (`1.0×` vanilla) | **OFF** (`mask = 0`, 0 RNG consumed) | Strict vanilla 1.2.0.1073 fidelity, zero `.dmo` RNG divergence, zero broken win conditions (`BEGHOULED_WINNING_SCORE=75`, `SLOT_MACHINE_WINNING_SCORE=2000`, `ZOMBIQUARIUM_WINNING_SCORE=1000`, Art exact `mSeedType` match). |
| **Puzzle Modes** (`SCARY_POTTER_1..ENDLESS`, `I_ZOMBIE_1..ENDLESS`) | **OFF** | **OFF** (`1.0×` vanilla) | **OFF** (`mask = 0`) | Preserves Vasebreaker malleting, Jack-in-the-Box pot explosions, and I, Zombie sun drops / Bungee rules 100% untouched. |
| **Zen Garden & Tree of Wisdom** (`ZEN_GARDEN`, `TREE_OF_WISDOM`) | **OFF** *(in tending)* | **OFF** *(in tending)* | **OFF** *(in tending)* | Standard tending remains peaceful vanilla (see Section 3 for the opt-in **Garden Harmony** & **Garden Defense** signature loop!). |

### 2.1 Mode-Safe Engineering Rules (Quick Checklist)
1. **Difficulty Lock at Level Start**: Snapshot `mDifficultyTier`, `mMutantSpawnsEnabled`, and Zen Garden Harmony bonuses (Section 3.1) **before wave 0** inside `Board::InitLevel()` / `StartLevel()`. Never mutate during active gameplay or `.dmo` playback.
2. **Pre-Level Selection UX (Touch + PC)**: Show a compact 3-pill selector (`标准 / 困难 / 炼狱`, `≥44px` tap target, zero hover-only info) on **Seed Chooser** (and inside Options for Adventure). Disabled/hidden on all Excluded modes.
3. **Mutant Promotion vs. Mode Allowed Pools**: In `Board::AddZombie()` / `SpawnZombieWave()`, check `CanZombieBeMutant(aType, aMutant)` **AND** `!mBoard->IsZombieTypeSpawnedOnly(aType)` **AND** `!Zombie::IsZombotany(aType)` **AND** mode exclusions above. Never inject non-aquatic `MechaSummonerLord` drones into Pool rows.
4. **Invisighoul Stealth Parity**: Confirm `Zombie::IsZombieHiddenForOverlay()` hides Frostplate bar, BlackFootball anti-heal ellipse, FlagBearer tether, and Adaptive resistance crest whenever `mBoard->mGameMode == GAMEMODE_CHALLENGE_INVISIGHOUL` (unless zombie is eating/chilled/revealed per vanilla rules!).
5. **Victory Cleanup Always Lethal**: Any `SpawnLevelAward()` or mode-win sweep (`Challenge.cpp:2033`) bypasses all Mutant/Boss hit caps, barriers, and Frostplate DR.

---

## 3. Zen Garden M7/M8 Signature Loop ("禅境共鸣与护园战")

Vanilla Zen Garden is charming but disconnected from combat once coins stop mattering. Inspired clean-room by *PvZ Fusion Mod*'s beloved **Garden Defense**, M7/M8 upgrades Zen Garden into PvZ-Portable's **optional, non-destructive progression sanctuary** across 3 phased pillars:

### 3.1 Pillar A — Zen Harmony & Mastery Resonance (**M7 — Low Risk, Immediate Hook**)
Full-grown (`PLANTAGE_FULL`) **happy** potted plants (`WasPlantNeedFulfilledToday()` or `PlantHighOnChocolate()`) across all 3 gardens (`GARDEN_MAIN`, `GARDEN_MUSHROOM`, `GARDEN_AQUARIUM`) emit **bounded Mastery Resonance** into Adventure Replay, Survival, and combat Mini-Games:

| Resonance Source | Exact Formula & Anti-Pay-to-Win Cap | Gameplay Impact |
| :--- | :--- | :--- |
| **Species Mastery Boost** | `+10%` Mastery XP earned per happy `PLANTAGE_FULL` copy of that `SeedType`, **capped at `+30%` per seed** (3 plants max) | Gives players a tangible reason to nurture favorite Peashooter / Snow Pea / Winter Melon / Fume-shroom pots instead of selling everything! |
| **Harmony Tier 1 (`5+` unique happy species)** | `+5%` global Mastery XP + **`+5` starting Tactical Energy** | Gentle early momentum reward right after beating Adventure once. |
| **Harmony Tier 2 (`12+` unique happy species)** | `+10%` global Mastery XP + **1 Zen Blessing Charge** (`-10%` surcharge on the **first** Tier-2 Evolution per run) | Bridges peaceful gardening straight into Tier-2 Ultimate excitement. |
| **Harmony Tier 3 (`20+` unique happy species)** | `+15%` global Mastery XP + **Golden Petal Cosmetic Frame** (Codex / profile badge) + Stinky drops occasional `+25` Mastery Shard bag | Aspirational endgame collection reward — **zero combat stat inflation**! |

- **Determinism & Y2038 Invariant**:
  - Evaluate happiness **ONLY** when entering Zen Garden or starting a new battle level (`mApp->GetNowTime()` + `mApp->GetLocalTime(mNowTime)` — **NEVER** raw `time(nullptr)` / `localtime()`, **NEVER** queried mid-combat tick!).
  - Snapshot the computed compact `ZenResonanceSnapshot` (`uint8_t mHarmonyTier`, `uint8_t mStartingEnergyBonus`, `uint8_t mBlessingAvailable`, `uint8_t mMasteryBonusPct[NUM_SEED_TYPES]` capped `0..30`) onto `Board` at level start and persist in `SAVE4_CHUNK_LEVELING` Tag `19` if non-zero → **100% `.dmo` v8 deterministic** and **0 extra work on vanilla saves**!
  - Disabled completely whenever `mLevelSystemEnabled == false` or on Excluded modes.

### 3.2 Pillar B — Tier-2 Fusion Specimens & Conservatory (**M7/M8 — Collection Depth**)
- **Unlock Trigger**: Evolving any of the **8 Tier-2 Ultimates (`14..21`)** for the first time unlocks its **Specimen Blueprint** inside the Zen Garden Conservatory (persisted via **`user{mId}_ext.v4`** — zero `PottedPlant` struct mutation, preserving 100% PC GOTY `user*.dat` compatibility!).
- **Visual Representation (100% Clean-Room)**: Reuse existing **`assets/fusions/sprite_22..29.png`** rendered cleanly over native Zen terracotta/gold pots with subtle floating aura shimmer (`LevelingVfx`). No new PopCap assets needed.
- **Reward**: Raising a Specimen pot to `PLANTAGE_FULL` grants **`+15%` Mastery XP** to its constituent ingredient seeds (shares the same `+30%` hard cap!) + unlocks an optional **cosmetic garden lighting theme** (`Sunrise Amber` / `Moonlit Lantern` / `Jade Mist`) rendered via lightweight alpha-tint overlay in `ZenGarden::DrawBackdrop()`.

### 3.3 Pillar C — "Garden Defense" Siege Mode (**M8 — Signature Clean-Room Mode!**)
An opt-in, bite-sized **3-wave tactical defense** where your **own nurtured Zen Garden fights back** against Mutant/Elite Zombies — running natively on the existing `Board` + `Challenge` loop!

- **Entry & Unlock**:
  - Unlocked when `HasFinishedAdventure()` and `GARDEN_MAIN` has **`>= 4` non-sprout (`>= PLANTAGE_SMALL`) plants**.
  - Launched from a touch-friendly **`[护园战 / Defend]`** button (`≥44px` tap target) inside Zen Garden (hidden during Zen tutorial!).
- **Core Loop (Zero Separate Engine!)**:
  1. **Snapshot Formation**: Copies placed `GARDEN_MAIN` plants (`8×4` grid mapped onto lawn cols `0..7`, rows `0..3` + protective `row 4` or centered `5×9` garden backdrop with native Lawn Mowers on row edges) into a temporary `Board` battle state. Players pick Difficulty (`标准 / 困难 / 炼狱`).
  2. **Temporary Mid-Siege Evolution**: Players can earn sun during the siege to **fuse/evolve their potted attackers** into Tier-1 / Tier-2 Ultimates AND trigger **`Q/W/E/R` Tactical Skills + Hero Crowning**! All fusions/deaths exist **only** inside the temporary siege board — **never mutate or delete real `mPlayerInfo->mPottedPlant[]` entries!**
  3. **3 Escalating Mutant Waves**:
     - *Wave 1*: Scout skirmish + `1` `FrostplateElite` or `BerserkFlagBearer`.
     - *Wave 2*: Coordinated rush + `BlackFootballVanguard` (anti-heal test!) + `MechaSummonerLord` + 1–2 Wave Affixes.
     - *Wave 3 (Siege Finale)*: **`AdaptiveOverlordBoss`** flanked by wave-matched elites!
  4. **Zero-Punishment "Wilted" Rule (Anti-Frustration!)**:
     - Plants KO'd during a siege remain safely in Zen Garden with a gentle cosmetic **"Resting / 需浇水休整"** tag for that session (cleared by 1 tap of the Watering Can OR automatically on next visit / win — **zero permanent loss** of rare plants!).
  5. **Rewards (Meaningful, Repeatable, Non-Exploitable)**:
     - **Clear Bonus**: Coins (`Gold`/`Diamond`), **Mastery XP Crates** (`+150 / +250 / +400` split across deployed species, daily-capped or soft-diminishing after 3 clears/day using `mApp->GetLocalTime(mApp->GetNowTime())`), **guaranteed Mystery Sprout drop** (if `!IsZenGardenFull(true)`), and **Garden Defense Best Streak** recorded in `user{mId}_ext.v4`.
     - **No Stinky Exploitation**: Stinky the Snail sleeps safely off-board during combat waves (avoids dangling `GRIDITEM_STINKY` motion trails in combat!).
- **Tree of Wisdom Tie-In (`Challenge.cpp:4924-5337`)**:
  - At `25 / 50 / 75 / 100 ft`, append crisp optional bilingual hints explaining **Tier-2 `Lv.3` Evolution**, **Blue Frostfire vs. Frostplate**, **Magnet-strip vs. Black Football**, and **Zen Harmony Mastery bonuses** (preserving all original vanilla Tree wisdom lines!).

---

## 4. Persistence & `.v4` Compatibility Contract

| Store | Field / Tag | Layout | Backward Compatibility & Rule |
| :--- | :--- | :--- | :--- |
| **`user*.dat` (`PottedPlant`)** | **NO changes** | Existing `0x58` layout (`int64_t` Y2038 timestamps + `mFutureAttribute[1]`) | 100% GOTY binary compatibility preserved! |
| **`user{mId}_ext.v4`** (`PlayerInfo.cpp:58-61`) | New **`UEXT_FIELD_GARDEN_META = 5`** (M7/M8) | Explicit LE TLV: `unlocked_specimen_mask (u32)`, `specimen_growth_state[8] (u8)`, `garden_theme (u8)`, `defense_best_tier (u8)`, `daily_clears_daykey (u32)`, `daily_clears_count (u8)` | Default all `0` when absent on older profiles; mirrored in `scripts/pvzp-v4-converter.py` if converted. |
| **`SAVE4_CHUNK_LEVELING = 21`** (`SaveGame.cpp:1962`) | Tags `1..11` **untouched**; lock **Tag `13`** (`DIFFICULTY_AFFIXES`), **Tag `14`** (`MUTANT_ZOMBIES`), **Tag `15`** (`ADAPTIVE_BOSS`), reserve `16..18` (`GDD-EPIC-006B`), **Tag `19`** (`ZEN_RESONANCE_SNAPSHOT`, M7) | Explicit LE fixed-width primitives; Tag `19` = `harmony_tier (u8) + starting_en (u8) + blessing_avail (u8) + pad (u8) + seed_bonus_pct_count (u32) + sparse (seed u16, pct u8)` | Omitted whenever all Zen buffs are `0` (vanilla saves stay byte-identical!). Never renumber any tag ID. |
| **`ConstEnums.h` (`GameMode`)** | Phase M8 **optional**: append `GAMEMODE_GARDEN_DEFENSE` *after* `GAMEMODE_INTRO` (or use `Challenge` sub-flag to avoid `NUM_GAME_MODES` growth) | Wait — **avoid renumbering!** Check `mChallengeRecords[100]` (`PlayerInfo.h:79`) capacity before adding any `GameMode`. Preferred clean route: `bool mGardenDefenseActive` transient flag in `Challenge` / `Board` + dedicated `SAVE4_CHUNK_LEVELING` bit if mid-siege save is supported. | Zero risk to `NUM_GAME_MODES` serialized indices or `mChallengeRecords[100]` bounds! |

---

## 5. Downstream Team Handoffs & Acceptance Criteria

| Owner Agent | Files Touched | Scope |
| :--- | :--- | :--- |
| **`pvz-engine-core`** | `src/Lawn/System/LevelingSystem.cpp` | Fix **Bug #1** (`SEEING_STARS`) & **Bug #2** (`SLOT_MACHINE`) exclusions; keep `SHOVEL`/`SQUIRREL`/`ICE` mutant-free. |
| **`pvz-modes-progression`** | `src/Lawn/Challenge.cpp`, `src/Lawn/ZenGarden.cpp` | Fix **Bug #3** (`SpawnLevelAward` cap-bypassing kill) & **Bug #4** (Endless looping wave affix guard); wire M7 Zen Harmony snapshot calculator (`GetNowTime`/`GetLocalTime` only!) + Specimen rendering + M8 Garden Defense wave launcher & Tree of Wisdom tips. |
| **`pvz-board-core`** | `src/Lawn/Board.cpp` | Lock `mDifficultyTier` + Zen snapshot at level start; preserve across `mSurvivalStage`; per-tile `COLUMN` evolution check; `INVISIGHOUL` stealth guard; seed-chooser pre-level difficulty pills. |
| **`pvz-save-demo`** | `src/Lawn/System/SaveGame.cpp`, `src/Lawn/System/PlayerInfo.cpp`, `scripts/pvzp-v4-converter.py` | Lock **Bug #5** non-overlapping TLV Tag IDs (`13..15`, `16..18`, `19`); add `UEXT_FIELD_GARDEN_META = 5` (M7/M8); keep `PottedPlant` untouched. |
| **`pvz-ui-widgets`** | Pre-level Difficulty selector, Zen `[护园战]` button (`≥44px` touch target) | CN/EN copy, touch ergonomics, Harmony tier badge on Zen Garden HUD. |
| **`pvz-test-engineer`** | `tests/*` | Automated tests for every acceptance check below. |

### Mandatory Acceptance Checks
1. **Excluded Mode Guard**: `SEEING_STARS`, `SLOT_MACHINE`, `WALLNUT_BOWLING(_2)`, `ART_CHALLENGE_*`, `BEGHOULED(_TWIST)`, `WHACK_A_ZOMBIE`, `ZOMBIQUARIUM`, `SCARY_POTTER_*`, `I_ZOMBIE_*`, `SHOVEL`, `SQUIRREL`, `ICE` run with leveling/mutants/affixes OFF and **0 extra `Sexy::Rand()` calls**.
2. **Victory Sweep Safety (`Bug #3`)**: Calling `SpawnLevelAward()` with a live `AdaptiveOverlordBoss` and intact `FrostplateElite` kills them cleanly with zero surviving zombies eating plants.
3. **Survival Endless Persistence & Loop Guard (`Bug #4`)**: `mDifficultyTier` survives `mSurvivalStage` increment & save/reload at Seed Chooser; looping final wave `19` does not churn `mActiveWaveAffixMask` every loop.
4. **Conveyor / Portal / Column / Invisighoul**: Usable coins waive Evolution surcharge; `PORTAL_COMBAT` targeting works through portals for `BlueGatling`/`FrostfireTri`/`SolarCannon`; `COLUMN` checks `Lv.3` evolution per-tile; `INVISIGHOUL` hides mutant overlays while invisible.
5. **Final Boss Bounds**: `GAMEMODE_CHALLENGE_FINAL_BOSS` never assigns `MutantZombieType` to `ZOMBIE_BOSS` and keeps `BossCanStompRow()` 5-row/6-row safe across `Standard`/`Hard`/`Inferno`.
6. **Zen Determinism & Zero-Loss (`M7/M8`)**: Zen Harmony bonuses snapshot at level start using `mApp->GetNowTime()`/`GetLocalTime()` only (never raw `time()`/`localtime()`); Mastery bonus caps at `+30%`/seed; `Garden Defense` KO never deletes real `mPottedPlant[]` entries; `user*.dat` `PottedPlant` layout stays byte-identical.
