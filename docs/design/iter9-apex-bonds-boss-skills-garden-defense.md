<!--
Copyright (C) 2026 Zhou Qiankang <wszqkzqk@qq.com>
SPDX-License-Identifier: LGPL-3.0-or-later
-->

# M9 Feature Design Spec — Apex Lineage Bonds, Boss Active Skills & 3-Wave Garden Defense

| Field | Value |
| :--- | :--- |
| **Document ID** | `GDD-M9-FEAT-001` (`feat-m9-apex-boss-garden`) |
| **Target File** | `docs/design/iter9-apex-bonds-boss-skills-garden-defense.md` |
| **Classification** | **New Content / Toggleable Feature** (active only when `Board::IsPlantLevelingActive()` / `IsLevelSystemActive()` and `!mApp->mPlayingDemoBuffer`). **NOT** `#ifdef PVZP_DO_FIX_BUGS`. Vanilla 1.2.0.1073 Adventure saves & `.dmo` v8 replays remain byte-identical. |
| **Live Verified Baseline** | `src/Lawn/ZenGarden.{h,cpp}`, `src/Lawn/Challenge.{h,cpp}`, `src/Lawn/Board.{h,cpp}`, `src/Lawn/Plant.cpp`, `src/Lawn/Zombie.{h,cpp}`, `src/Lawn/System/LevelingSystem.{h,cpp}`, `src/Lawn/System/LevelingVfx.{h,cpp}`, `src/Lawn/System/PlayerInfo.{h,cpp}` (`UEXT_FIELD_GARDEN_META = 5`, `20B`), `src/Lawn/System/SaveGame.cpp` (`SAVE4_CHUNK_LEVELING = 21`, Tags `1..19`), `src/Lawn/Widget/AlmanacDialog.{h,cpp}`, `scripts/pvzp-v4-converter.py` |
| **Vanilla Anchors** | Tick: `100 Hz` (`100 cs = 1.0 s`) · Canvas: `800×600` · Sun: `25` normal / `15` small / `50` big · Pea: `20` dmg · Zombie HP: Basic `200+70`, Cone `+370`, Bucket `+1100`, Football `+1400`, Gargantuar `3000` · EN: `100` base / `150` overcharge · `[R]` Order: `25 EN` / `800 cs` CD (`400 cs` w/ `LordAscension`) |
| **Non-Negotiable Gates** | **Strict 1-Recipe-1-Identity** (zero A/B/C grab-bags, unique slots `30..35`) · **Zero `% max-HP` single-hit damage caps** (real HP pools, finite breakable shields w/ uncapped overflow, adaptive wards, interrupts) · **Zero `ConstEnums.h` / `NUM_GAME_MODES` changes** · **Zero new `.v4` TLV tags** (reuses existing Tags `18`/`19` reserved bytes!) · **`>=44px` touch targets** (no hover-only actions) |
| **Platform Cadence** | **Phase 1**: Windows PC first (C++20, dual GLSL ES 1.00 / 1.20, LE `.v4`). **Phase 2**: Android/iOS packaging & device verification ONLY on explicit user trigger. |
| **Clean-Room Policy** | 100% Clean-Room — zero PopCap/EA asset rips; reuse native pots/mowers, `assets/fusions/sprite_30..35.png`, `LevelingVfx` procedural geometry, and existing `FOLEY_*` / `M8AudioCue` cues. |

---

## 0. Wire-Format Delta Summary (Zero New Tags, Zero Size Growth)

All M9 persistence fits inside **already-shipped** `SAVE4_CHUNK_LEVELING (21)` Tags `18` / `19` and `user{mId}_ext.v4` Field `5` (`20B` live — **note**: live `PlayerInfo.cpp:46` implements `20B`, reconciling the M8 GDD's earlier `32B` draft).

| Store & Tag | Live Wire Size | M9 Reuse Delta (Byte-Compatible with M8 `.v4`) | Converter (`scripts/pvzp-v4-converter.py`) |
| :--- | :-: | :--- | :--- |
| **Tag `18`** `LEVELING_FIELD_BOSS_RAID_STATE` | **`48B`** fixed (`<IBBBBiiiiiiiiii`) | **Wire existing**: `mSlamCooldown` (active Lane Slam), `mSummonCooldown` (P2/P3 escort timer). **Allocate reserved**: `mReserved0` = `mTelegraphTimerCs` (`0..150`, clamped `uint8_t`); `mReserved1` = `mDominantBucket` (`0=None,1=Kinetic,2=Cryo,3=PierceBlast`) + upper nibble `mActiveSummonCount (0..4)`; `mReserved2` = `mTelegraphRow` (`0..5`, `-1` idle); `mReserved3..5` = rolling 3-bucket damage accumulators (`Kinetic`, `Cryo`, `PierceBlast`, decayed every `300 cs`). | **0 byte change** — keep exact `<IBBBBiiiiiiiiii` struct & field count; add human-readable comments for `reserved0..5` semantics (optional field alias doc only). |
| **Tag `19`** `LEVELING_FIELD_ZEN_DEFENSE_STATE` | **`24B + K×4B`** (`<BBBBBBBBIIII + K×I`) | **Wire existing**: `mGardenDefenseActive`, `mGardenDefenseWave (1..3)`, `mGardenDefenseDiff (0..2)`, `mHarmonyTier (0..3)`, `mStartingEnBonus`, `mBlessingAvail`, `mStartingSunBonus`, `mResonanceHpPct`, `mTrophyEarnedRunMask`, `mPotIds[K]`. **Allocate reserved**: `mReserved0` low byte **`bits 0..5`** = **`mFirstApexMask`** (persists Board's 6 one-time `+15 EN` first-forge flags, replacing global `sTrackedApexBoardId`/`sFirstApexMaskForBoard`!); `mReserved0` byte 1 = **`mGardenDefenseMowersUsed`** (flawless bonus check); `mReserved0` byte 2 = **`mPendingWaveDraftMask`** (`bit 0` = post-W1 draft owed, `bit 1` = post-W2 draft owed). `mReserved1` = `mGardenDefenseScoreAccum` (`uint32_t`). `mReserved2` = `0`. | **0 byte change** — keep exact `24B` header & `pot_ids[]`; update validation bounds (`mReserved0 & 0xFF <= 0x3F` optional warn). |
| **`UEXT_FIELD_GARDEN_META = 5`** | **`20B`** fixed (`<BBHIIII`) | Unchanged (`mZenResonanceEnabled`, `mGardenDefenseBestTier 0..3`, `mGardenDefenseTrophyMask` bits `0..4` trophies + bits `8..13` Tier-3 Apex Specimens, `mGardenDefenseTotalClears`, `mGardenDefenseDailyCount`, `mGardenDefenseLastDayStamp` `YYYYMMDD`, `mGardenDefenseBestScore`). | Unchanged. |

> **Older `.v4` Default Safety**: When `mReserved0..5 == 0` in M8 saves, all new Boss cooldowns/buckets, `mFirstApexMask`, and wave draft flags cleanly default to `0` (`mTelegraphRow = -1` whenever `mTelegraphTimerCs == 0`).

---

## 1. Pillar 1 — Playable 3-Wave Zen Garden Defense ("护园战")

### 1.1 Entry Button, Unlock Gating & Touch Ergonomics

- **Unlock Gate** (`ZenGarden::CanEnterGardenDefense() const`):
  - Returns `true` iff `!mApp->mPlayingDemoBuffer` **AND** `mBoard->mTutorialState >= TutorialState::TUTORIAL_ZEN_GARDEN_COMPLETED` (or `!=` active Zen tutorials `PICKUP_WATER..FERTILIZE_PLANTS`) **AND** (`mApp->HasFinishedAdventure()` **OR** `CountDeployableMainGardenPlants() >= 4`, where deployable = `mWhichZenGarden == GARDEN_MAIN && mPlantAge != PLANTAGE_SPROUT && mSeedType >= 0 && mSeedType < NUM_SEED_TYPES && !IsInstantAshPlant(mSeedType)` — or any non-sprout pot counting toward the 4, skipping instants during formation copy? Count **all** non-sprout `GARDEN_MAIN` pots toward unlock `>= 4`, and skip unplantable `SEED_SPROUT` during lawn copy).
- **Entry Control**: Translucent emerald-gold glass pill **`[护园战 / Defend]`** drawn by `Board::DrawZenButtons()` (no `GameObjectType` enum edit!), positioned bottom-left inside safe area:
  - **Rect**: `x = 12, y = 540, w = 136, h = 48` (`>= 48dp` mobile touch target, clears CoinBank fade when hidden & all top Zen tool rects `IMAGE_SHOVELBANK` at top bar + `IMAGE_ZEN_NEXTGARDEN` at `x=564`).
  - **Locked State** (`< 4` non-sprout pots & unfinished Adventure): muted pill with crisp sub-label **`需4株成苗 / 4 Pots`**, single tap shows non-blocking tip toast (zero modal block).
  - **Difficulty Cycle Pill** (tiny adjacent toggle, `x = 156, y = 540, w = 88, h = 48`): cycles **`标准 / 困难 / 炼狱`** (`Std / Hard / Inf`, defaults to `Standard`, locks when clicked `[护园战]`). Zero hover-only UI!

### 1.2 Non-Destructive Snapshot Formation & Reversible "Resting" State

1. **Pre-Launch Snapshot** (`ZenGarden::LaunchGardenDefense(DifficultyTier theDiff)`):
   - Uses `mApp->GetNowTime()` + `mApp->GetLocalTime()` **once** at launch to capture `mHarmonyTier` (`0..3`), `mZenResonanceEnabled` bonus snapshot, and daily `YYYYMMDD` stamp — NEVER re-read mid-battle!
   - Records source pot indices (`0..mNumPottedPlants - 1`) in `mM8ZenDefense.mPotIds` (max `32` for `8×4` `GARDEN_MAIN` grid; **capped `<= 32`** even if player owns `200` pots across gardens).
   - **Hard Safety Law**: `mApp->mPlayerInfo->mPottedPlant[]` is **100% READ-ONLY** during Garden Defense. No mutation, no deletion, no `mLastWateredTime` rewrite, no `mPlantAge` change.
   - **Board Initialization**: Starts a Grass day lawn (`GAMEMODE_ADVENTURE` / `GAMEMODE_SURVIVAL_NORMAL_STAGE_1` reused **without** advancing `mPlayerInfo->mLevel`, `mChallengeRecords[]`, or Adventure save slot! Use dedicated transient guard `mM8ZenDefense.mGardenDefenseActive = 1U` inside `Board` + `Challenge` — **zero `NUM_GAME_MODES` change**!).
     - Copies each `GARDEN_MAIN` non-sprout pot (`mX` col `0..7`, `mY` row `0..3`) onto lawn `(col, row)` with `Plant::mPottedPlantIndex = -1` (breaks any link back to `mPottedPlant[]`!), starting XP from Mastery `★0..5`, and `Lv.3` spec unlocked if Mastery starts at `Lv.3` (none do; starts max `Lv.2`).
     - Row `4` stays open grass with **all 5 native Lawn Mowers** active (`InitLawnMowers()`).
     - Starter resources: **`Standard: 400 sun / 40 EN`** · **`Hard: 250 sun / 50 EN`** · **`Inferno: 200 sun / 60 EN`** (plus Resonance Harmony bonus `+25/+50/+75 sun` & `+5/+10/+15 EN`, capped `100`).
     - Pre-populates **6 tactical Seed Packets** (auto-selected from player-unlocked seeds with fallback to starter unlocked pool: `Sunflower`, `Wall-nut`, `Snow Pea`, `Repeater`, `Torchwood`, `Magnet-shroom`), usable via existing `SeedBank` (no Seed Chooser delay required for quick 1-tap play; optional future picker).
     - **Stinky**: Never spawned on defense lawn (`GRIDITEM_STINKY` paused).
2. **Temporary Reversible `"Resting / 需浇水休整"` State**:
   - Store a **session-only transient** bitset on `ZenGarden`: `std::array<bool, MAX_POTTED_PLANTS> mRestingAfterDefense{}` (cleared on app restart, leaving Zen Garden, OR **1 watering tap** on that pot!).
   - On Defense exit (win or loss), any pot index in `mM8ZenDefense.mPotIds` whose cloned lawn plant died/was shoveled (`!survivedAtEnd` tracked only on live `Board` during run) sets `mRestingAfterDefense[potIdx] = true`. Wait: if a plant was **fused/evolved** in-match, it counts as **survived**!
   - Visual: mild `0.90×` vertical droop + translucent blue droplet badge **`休整 / Rest`**. Zero coin/plant loss; players can immediately re-run Defense even while resting.
   - Save-on-Quit Guard: While `mM8ZenDefense.mGardenDefenseActive != 0U`, Garden Defense writes only to its own save path (or omits overwriting player's Adventure `game1_0.v4`!) — recommend **dedicated filename suffix `game1_gdef.v4`** via existing `SaveGame.cpp` serializer so active Adventure / Survival runs are **NEVER** clobbered!

### 1.3 Exact 3-Wave Encounter Blueprint (Honest HP + Finite Breakable Shields, Zero `%` Caps)

Total `mNumWaves = 3` (`mGardenDefenseWave = 1..3`). Clearing wave `1` or `2` triggers a `350 cs` breather + heals surviving defenders **`25%` Max HP** (respects Anti-Heal) + sun/EN grant + opens **1 Relic Draft** (enabling **1–2 Relics or a full Dual-Relic Duo** right before Wave 3!).

| Wave | Name (CN / EN) | `Standard` (`1.00×` HP) | `Hard` (`1.45×` HP) | `Inferno` (`2.05×` HP) | Post-Wave Event |
| :-: | :--- | :--- | :--- | :--- | :--- |
| **1** | **前哨试探**<br>*Vanguard Probe* | `10` Basic/Cone/Bucket (`Lv.1–2`) + `1× FrostplateElite (1)` (`1100` plate) | `14` Cone/Bucket (`Lv.2–3`) + `1× FrostplateElite` + `1× BerserkFlagBearer (3)` | `18` Cone/Bucket/Football (`Lv.3`) + `1× FrostplateElite` + `1× ShadowPhantomRider (6)` | **`+150 sun`, `+25 EN`, heal `25%`**, open **Relic Draft #1** (`mPendingWaveDraftMask |= 1`). |
| **2** | **双线强攻**<br>*Twin Breach* | `14` Mixed (incl. Football/Dancer, `Lv.2–3`) + `1× BlackFootballVanguard (2)` + `1× MechaSummonerLord (4)` | `20` (`Lv.3–4`) + `1× Vanguard (2)` + `1× Summoner (4)` + `1× ShadowPhantomRider (6)` | `26` (`Lv.4`) + `2× Vanguard (2)` + `1× Summoner (4)` + `1× Phantom (6)` + `1× SiegeDemolisher (7)` | **`+200 sun`, `+35 EN`, heal `25%`**, open **Relic Draft #2** (`mPendingWaveDraftMask |= 2`). |
| **3** | **护园终局**<br>*Sovereign Siege* | `6` escort Cones/Buckets (`Lv.3`) + **1× 4-Phase Raid Boss** (`Bucket` chassis, real HP ~`4,200` + `1,400` P2 Aegis) | `9` escorts (`Lv.4`) + **`1× SiegeDemolisher (7)`** + **1× 4-Phase Raid Boss** (`Football` chassis, real HP ~`7,800` + `2,030` P2 Aegis) | `12` escorts (`Lv.4–5`) + **`1× Demolisher (7)`** + **1× 4-Phase Raid Boss** (`Gargantuar` chassis, real HP ~`12,600` + `2,870` P2 Aegis) | Boss death/mow fires `SpawnLevelAward()` cap-bypass sweep (zero lingering zombies!) -> awards + returns to Zen Garden. |

> **Zero `% max-HP` Caps Verified**: Every wave elite and Wave 3 Raid Boss uses strictly **real HP pools + finite breakable shields** (`Frostplate` / `Phase Aegis` with uncapped overflow into body HP) + **tactical counters** (Blue Fire, Magnet, Chill, Interrupts). `MowDown()` bypasses ALL shields and phases.

### 1.4 Rewards & Daily Anti-Farm Cap (`GetNowTime()` / `GetLocalTime()` Only)

Compute `dayKey = (tm.tm_year + 1900) * 10000 + (tm.tm_mon + 1) * 100 + tm.tm_mday` using **`mApp->GetNowTime()` + `mApp->GetLocalTime(aNow)`** **strictly at victory settlement** (never raw `time()`/`localtime()`).
- If `dayKey != mPlayerInfo->mGardenDefenseLastDayStamp`, reset `mGardenDefenseDailyCount = 0; mGardenDefenseLastDayStamp = dayKey`.
- **Clears `1..3` / day**: **100%** coins, **100%** Mastery XP, + Sprout / Chocolate drops.
- **Clears `4+` / day**: **`30%` coins**, **`50` flat Mastery XP** split across deployed species, no bonus sprout/chocolate.

| Difficulty | Coins | Mastery XP (split evenly across deployed `GARDEN_MAIN` species) | Drop (if `!IsZenGardenFull(true)`) | Trophy Bit (`mGardenDefenseTrophyMask`) |
| :--- | :---: | :---: | :--- | :--- |
| **Standard (0)** | `1,500` | `+150` XP | Mystery Sprout | **Bit `0`** — 银叶守卫杯 / *Silver Leaf* |
| **Hard (1)** | `3,000` | `+280` XP | Rare/Night/Aquatic Sprout | **Bit `1`** — 翠庭护法杯 / *Jade Warden* |
| **Inferno (2)** | `5,000` | `+450` XP | Mystery Sprout + `+1` Chocolate | **Bit `2`** — 金阳圣园奖杯 / *Golden Sanctuary* |
| **Flawless** *(0 mowers used)* | `+1,000` | `+100` XP | — | **Bit `3`** — 无损金盾 / *Flawless Aegis* |
| **Apex Clear** *(>=1 Tier-3 Apex forged)* | — | — | Unlocks Apex Specimen Bit (`8..13`) | **Bit `4`** — 圣园宗师 / *Sanctuary Sovereign* |

*Note*: Score formula saved to `mGardenDefenseBestScore`: `1000 × (diff+1) + 500 × (5 - mowersUsed) + remainingSun/2 + phaseBreaks × 250`. On defeat/quit: zero coin/plant loss, marks KO'd pots `mRestingAfterDefense[idx] = true`, returns cleanly to Zen Garden with toast `"护园失守 · 植物无损休整"`.

### 1.5 Minimal C++ Contract Deltas (Zero `ConstEnums.h` Bloat)

| File | Exact Minimal Delta |
| :--- | :--- |
| `src/Lawn/ZenGarden.h/.cpp` | Add `std::array<bool, MAX_POTTED_PLANTS> mRestingAfterDefense{}` + `int CountDeployableMainGardenPlants() const` + `bool CanEnterGardenDefense() const` + `void LaunchGardenDefense(LevelingSystem::DifficultyTier theDiff)` + `void ClearRestingStateOnWater(int thePotIdx)` + `void RecordGardenDefenseOutcome(const LevelingSystem::M8ZenDefenseState& theState, bool theWon, const std::vector<int>& theDeadPotIndices)` (uses `GetNowTime`/`GetLocalTime`!). Draw faint droplet icon & droop scale inside `DrawPlantOverlay()`. |
| `src/Lawn/Board.h/.cpp` | Add `bool IsGardenDefenseActive() const { return mM8ZenDefense.mGardenDefenseActive != 0U; }`. Draw `[护园战]` + diff pill inside `DrawZenButtons()` (`x=12..244, y=540..588`), route click in `Board::MouseDown()`. Add `mZenDefenseDifficulty` read from `mM8ZenDefense.mGardenDefenseDiff`. Skip `mPlayerInfo->mLevel++` / `mChallengeRecords[]` updates on Garden Defense win. Save/load under `game{mId}_gdef.v4` (never overwrites Adventure save!). |
| `src/Lawn/Challenge.h/.cpp` | In `InitZombieWaves()` / `UpdateZombieSpawning()`: when `mBoard->IsGardenDefenseActive()`, run the deterministic 3-wave table (§1.3), fire wave-end heal + sun/EN + `OpenRelicDraft()` after Waves 1 & 2, spawn 4-Phase Raid Boss on Wave 3, and in `SpawnLevelAward()` call `RecordGardenDefenseOutcome(..., true, ...)` + `mApp->mZenGarden` return transition! |
| `src/Lawn/System/SaveGame.cpp` | Keep Tag `19` `24B + K×4B` untouched; document `mReserved0..1` fields (§0). Add helper `GetGardenDefenseSaveGameName(uint32_t theUserId)` (`userdata/game{id}_gdef.v4`). |
| `src/Lawn/System/PlayerInfo.h/.cpp` | **Zero layout changes** — all trophy bits, daily cap, total clears, best tier, best score already exist in `UEXT_FIELD_GARDEN_META = 5` (`20B`)! |

---

## 2. Pillar 2 — Tier-3 Apex (`IDs 30..35`) Unique Lineage Synergy Bonds & Relic Duo Interactions

### 2.1 Strict 1-Recipe-1-Identity Roster (Live-Verified + Hygiene Reconciliation)

All 6 Sovereigns are **already locked** to **1 exact Tier-2 host + 1 exact catalyst + 1 unique visual slot** (`LevelingSystem.cpp:117-122, 259-266`):

| ID | Enum (`PlantFusionType`) | Exact Canonical Recipe (`Lv.4+`, `Lv.3` w/ Alchemy note) | Host / Surcharge | Live Base HP | Unique Slot | Primary `DamageBucket` | Live `SynergyBondMask` |
| :-: | :--- | :--- | :--- | :-: | :-: | :--- | :--- |
| **`30`** | `ApexOmniPea` | `UltimateFrostfireTri (15)` + `SEED_CACTUS` | `SEED_GATLINGPEA` / `+450` | `3,800` | `30` | `Cryo` *(+`Pierce`)* | `Frostfire` · `Artillery` · `SolarAegis` |
| **`31`** | `ApexAstralMelon` | `UltimateFrostfireMelon (16)` + `SEED_KERNELPULT` | `SEED_WINTERMELON` / `+500` | `300` -> **`900`*** | `31` | `Blast` *(+`Cryo`)* | `Frostfire` · `Artillery` |
| **`32`** | `ApexAbyssalGloom` | `UltimateBloodGloom (20)` + `SEED_HYPNOSHROOM` | `SEED_FUMESHROOM` / `+525` | `900` | `32` | `Pierce` *(+`Cryo`)* | `ShadowDevour` · `Frostfire` |
| **`33`** | `ApexEternalGlacierSpike` | `UltimateGlacialSpike (21)` + `SEED_ICESHROOM` *(req `SPIKEROCK`)* | `SEED_SPIKEROCK` / `+500` | `600` *(12 chg)* | `33` | `Pierce` *(+`Cryo`)* | `Frostfire` · `ShadowDevour` |
| **`34`** | `ApexImmortalAegis` | `UltimateSolarMagnetAegis (18)` + `SEED_PUMPKINSHELL` *(req `TALLNUT`)* | `SEED_TALLNUT` / `+525` | `14,000` | `34` | `Kinetic` | `SolarAegis` |
| **`35`** | `ApexDevourerSovereign` | `UltimateIronDevourer (19)` + `SEED_CHERRYBOMB` | `SEED_CHOMPER` / `+525` | `8,400` | `35` | `Pierce` | `ShadowDevour` · `SolarAegis` |

*\*Single-line tuning recommendation*: bump `kApexVariants[1].mBaseHpOverride` (`ApexAstralMelon`) from `300 → 900` (matches `ApexAbyssalGloom`, avoids dying to a single P3 Lane Slam + escort graze while keeping it squishier than `ApexOmniPea`), and update `kApexVariantStrings[1]` / Almanac text together.

### 2.2 Six Unique Apex Lineage Sovereign Bonds (Single-Pass, Anti-Loop)

When **at least `1` live Tier-3 Apex Sovereign** is on the lawn **AND** its matching **Lineage Synergy Bond reaches Tier 2 (`4+` pieces)**, that Apex activates ONE **unique Lineage Sovereign Bond** (persisted? **Zero extra TLV bytes** — 100% derived inside `Board::RecomputeSynergyBonds()`!).

| Apex (ID) | Required 4-Piece Bond | CN / EN Sovereign Bond | Exact Single-Pass Effect | Lag / Balance Guard & Counter Interaction |
| :-: | :--- | :--- | :--- | :--- |
| **`30`** | `ArtilleryBond` 4pc | **星穹火网**<br>*Celestial Barrage Net* | Every **`4th`** volley fires **1 bonus piercing `Frostfire` air-burst bolt** per lane that ignores Balloon elevation & grants **`+15%` volley speed** (`×0.85`, respects `0.30f` floor). | No self-retrigger. Hits P2 Frostplate at `2.5×`/`3.0×`! |
| **`31`** | `FrostfireBond` 4pc | **陨星永冻域**<br>*Permafrost Impact* | Meteor chill pools widen **`115 → 145px`** and apply **`+18%` bonus shatter vuln** vs targets standing inside (`multiplies post-ward`, capped single stack). | Respects `MAX_CHILL_POOLS_GLOBAL = 8` & `3/row`. |
| **`32`** | `ShadowDevourBond` 4pc | **蚀魂王座**<br>*Abyssal Thrall Court* | Hypnotized zombies charmed by `ApexAbyssalGloom` explode on death in an **`85px` frost-shadow nova (`90` dmg, `DAMAGE_BYPASSES_SHIELD`)** & heal `3×3` allies `+12` HP. | Shares `mSynergyShadowSpawnQuota` (`2/s`), `sInApexBondHook` depth `1`, Anti-Heal `-85%` applies! |
| **`33`** | `FrostfireBond` 4pc | **冰雷地脉**<br>*Cryo-Voltaic Fault* | Built-in `350 cs` Magnet-Storm pulse also **shreds `250` flat Frostplate/Aegis HP** on every zombie in `1.8` tiles (`DAMAGE_BYPASSES_SHIELD`) & restores **`+1` spike charge** on disarm. | Fires strictly inside existing `350 cs` timer (no spam!). Breaks Raid Boss P2 shield cleanly! |
| **`34`** | `SolarAegisBond` 4pc | **圣阳不灭阵**<br>*Eternal Sanctuary Grid* | `3×3` `35%` DR aura grants **immune-to-stagger** on `ShadowPhantomRider` blink intercept + every `1200 cs` bond pulse **grants `+1` extra `+25` sun & `+3 EN`** (`max 150`). | Global DR hard floor **`0.30×` (`70%` max)** remains absolute! |
| **`35`** | `ShadowDevourBond` 4pc | **混沌饕餮吼**<br>*Leviathan Bloodroar* | Completing a devour **restores `+5%` bonus Max HP** to adjacent `3×3` plants AND **extends seismic roar interrupt radius `180 → 220px`** (`120 cs` Raid Boss telegraph interrupt!). | Chew floor **`120 cs`** unchanged; Anti-Heal `-85%` applies! |

> **Single-Pass Rule**: Execute Sovereign Bond hooks under `thread_local bool sInApexBondHook` (disjoint from `sInWarcry` and `sInRelicHook`). Never re-enter `TakeDamage` recursively beyond depth `1`.

### 2.3 Complete `6 × 6` Relic Duo × Tier-3 Apex Interaction Matrix (Live `RelicDuoId 0..5`)

Uses the **live-implemented** `RelicDuoId` definitions (`LevelingSystem.cpp:1688-1736`) — zero stale M8 draft text:

| Live Duo (`RelicDuoId`) | `30` `OmniPea` | `31` `AstralMelon` | `32` `AbyssalGloom` | `33` `GlacierSpike` | `34` `ImmortalAegis` | `35` `DevourerSov` |
| :--- | :--- | :--- | :--- | :--- | :--- | :--- |
| **`0` `FrostfireSuperconduct`**<br>*(125px burst, +30 dmg Blue Fire)* | Chilled kills chain `125px / 90–120` Blue Fire burst | Meteor + pool kills trigger `125px` shatter chain | Spray kills trigger `125px` shatter (`mSynergyCryoVfxQuota` capped) | Tick/execute kills shatter `125px` into armored pack | N/A directly (protects shatter lane) | Roar kills on chilled foes trigger `125px` shatter |
| **`1` `ThornAegisReprisal`**<br>*(Will 160-dmg wave; thorn cap `30→60`)* | Thorn bite dmg doubles & caps `60` heal/pulse | Minimal (backline) | Minimal (midline) | **Aligned `60` heal cap** (`Plant.cpp:1603` fix!) + `2×` spike dmg | `160` reprisal wave on `<35%` HP + `60` thorn heal cap | **`60` thorn heal cap** + `2×` `110/s` steel thorns |
| **`2` `SolarSovereignty`**<br>*(Hero aura `+30%` spd; 150 sun -> `+5 EN`, `-1s` [R] CD)* | Sun drops fuel `+5 EN` & `-1s` [R] CD faster | Benefits from `+30%` Hero aura (`0.30f` floor) | Passive sun drops feed dynamo (`150` cap) | Benefits from `+30%` Hero aura | **Top Synergy**: `2×` sun drops + hit-sun accelerate [R] Command! | Swallow sun drops feed dynamo |
| **`3` `MagnetOverclock`**<br>*(EMP `200` dmg `±1` row; `-25%` Magnet CD)* | N/A | N/A | N/A | **Top Synergy**: `350→263 cs` strip + `200` EMP `±1` row interrupts Boss P3! | **Top Synergy**: `350→263 cs` dual pull + `200` EMP `±1` row! | N/A |
| **`4` `PermafrostBloodmoon`**<br>*(`+15%` vs frozen; `2.3×` crit vs chill/freeze)* | **Top Synergy**: 12-bolt volley crits **`2.3×`** on chilled lanes! | **Top Synergy**: Astral Butter-Freeze feeds `2.3×` meteor crits | Chill spray enables `2.3×` crit procs | Flash-freeze procs enable `2.3×` spike crits | N/A (Pact `+15%` zombie spd still active) | Bite crits `2.3×` on frozen Elites/Boss |
| **`5` `AlchemistBounty`**<br>*(Fused/Apex `+25%` XP; Lv.5 Hero Ult `+25` sun)* | `+25%` XP pushes `Lv.4→5` & Ult drops `+25` sun | `+25%` XP pushes `Lv.4→5` & Ult drops `+25` sun | `+25%` XP + Ult `+25` sun | `+25%` XP + Ult `+25` sun | `+25%` XP + Ult `+25` sun | `+25%` XP + Ult `+25` sun |

---

## 3. Pillar 3 — 4-Phase Boss Raid Active Skill Telegraphs, Interrupts & Counter-Play

Reconciles live `Zombie.cpp:1065-1157, 6728-6759, 10579-10695`. **Critical M9 Design Fix**: Currently `Zombie.cpp:1109-1114` grants **`EXPOSED` (`+40%` vuln) AND a fresh `Frostplate` shield simultaneously** the instant HP crosses `75%/50%/25%`. M9 separates them into an honest, readable **Shield / Telegraph → Counter → `EXPOSED` Break Loop**:

```mermaid
stateDiagram-v2
    [*] --> P1_Marshal: Spawn / Raid Start (mRaidActive = 1)
    P1_Marshal --> P2_GlacialAegis: HP <= 75% (Raise P2 Frostplate, cleanse CC)
    P2_GlacialAegis --> P3_NullZone: HP <= 50% (Raise P3 Iron Aegis + Null-Zone)
    P3_NullZone --> P4_Finale: HP <= 25% (Raise P4 Final Aegis + Enrage 2200 cs)
    P2_GlacialAegis --> Exposed: Shield Broken OR Skill Interrupted!
    P3_NullZone --> Exposed: Shield Broken OR Slam Interrupted!
    P4_Finale --> Exposed: Shield Broken OR Slam Interrupted!
    Exposed --> ActivePhase: 300 cs Elapsed (Resume Phase!)
    P4_Finale --> Defeated: HP <= 0 or MowDown()
```

### 3.1 Honest Real HP Pools & Zero `% max-HP` Caps

| Host Chassis | Raid Diff Mult (`Std / Hard / Inf`) | Real Body HP Range (Endless Cap **`24,000`**) | Phase Aegis Shield HP (`P2 / P3 / P4` × Diff) | Single-Hit Cap | Overflow on Shield Break |
| :--- | :---: | :---: | :---: | :---: | :---: |
| Standard (`Cone/Bucket/Football/Dancer`) | `1.35× / 1.85× / 2.60×` | `1,300 – 8,200` *(incl. base Lv.5)* | `1,400 / 2,000 / 2,800 × Diff` | **NONE (`0` caps!)** | **100% uncapped overflow** into body HP (`Zombie.cpp:10602-10608`) |
| Heavy (`Gargantuar`, Flag `10+` / Inf W3) | `1.00× / 1.35× / 1.75×` | `7,200 – 12,600` *(cap `24,000`)* | `1,400 / 2,000 / 2,800 × Diff` | **NONE (`0` caps!)** | **100% uncapped overflow** + `MowDown()` bypasses ALL! |

### 3.2 Exact 4-Phase Active Skill Telegraphs & Interrupt Matrix

| Phase (HP) | Ward / Passive | Active Skills & Tag `18` Timer Fields | Visual / Audio Telegraph (`100 Hz`) | Exact Interrupt / Break Counter -> **`EXPOSED` (`300 cs`, `+40%` DMG, `150 cs` stagger)** |
| :-: | :--- | :--- | :--- | :--- |
| **P1** (`100→75%`)<br>*铁甲统帅* | **Adaptive Crest** (`mReserved3..5` rolling 3 buckets: `Kinetic`, `Cryo`, `Pierce/Blast`; `300 cs` decay; dominant `>=45%` share gains **`35%` DR**). | **Warcry** (`mBossWarcryTimer = 1000 cs`): heals `6%` real HP + `300 cs` frenzy (`±1` row, `200px`). | Gold crest ring + bucket icon (`⚔ / ❄ / 💥`). | Rotate **2+ damage buckets** (e.g., `ApexOmniPea` Cryo + `AstralMelon` Blast) to stay below `45%` share. |
| **P2** (`75→50%`)<br>*极霜护幕* | **Frost-Ward**: normal `DAMAGE_FREEZE` hits **`0.60×`** (`TakeDamage`). Raises **P2 Frostplate Aegis** (`1400×Diff`, blocks Chill/Freeze while intact). | **Escort Summon** (`mSummonCooldown = 950 cs`): `2` non-Pool Cones/Buckets (max `4` active, `mReserved1` high nibble). Warcry CD `850 cs`. | Cyan hexagonal Frostplate shell + pulsing shard border around Boss HP bar. | **Break Frostplate** via **Blue Frostfire (`2.5×`/`3.0×`)**, **Magnet Strip**, or **`GlacierSpike` Pulse** -> instant **`EXPOSED 300 cs`!** |
| **P3** (`50→25%`)<br>*黑铁禁域* | **Iron-Ward**: non-Frostfire hits **`0.60×`** while un-Exposed. Projects **`±1` row, `160px` Anti-Heal (`-85%`)**. Raises **P3 Aegis** (`2000×Diff`). | **Telegraphed Lane Slam** (`mSlamCooldown = 850 cs`, **`mReserved0 = 150 cs` windup**, target row **`mReserved2`**): slams nearest front plant for **`220` dmg** (Pumpkin FIRST!).<br>**Elite Summon** (`mSummonCooldown = 1100 cs`): `1× ShadowPhantomRider (6)` or `SiegeDemolisher (7)` (legal terrain only). | **`150 cs` crimson-amber telegraph bar** sliding across `mTelegraphRow` + cracking ground ring on Boss feet + `FOLEY_THUMP` warning beep at `t=0` and `t=75 cs`. | **Hit during `150 cs` windup** with ANY of: **Magnet/EMP pull**, **`[W] Absolute Zero`**, **`ApexImmortalAegis` EMP**, **`ApexDevourer` roar**, **`GlacierSpike` magnet**, OR breaking P3 Aegis -> **Cancels Slam + `EXPOSED 300 cs` + `150 cs` stun!** |
| **P4** (`<=25%`)<br>*终末狂暴* | **No Ward Lockout** (Adaptive Crest resets `0%`!). Raises **P4 Final Aegis** (`2800×Diff`); permanent `+20%` spd / `+25%` bite (`+30%/+35%` Inferno). Immune to Hypnosis & stun `> 90 cs`. | **Enrage Clock** (`mEnrageTimer = 2200 cs` -> repeating `600 cs` pulse: `+5%` HP + `+15%` spd stack, max `3`).<br>**Accelerated Lane Slam** (`mSlamCooldown = 650 cs`, `150 cs` windup) · **Warcry** (`650 cs`). | Crimson pulsing aura + top-center Raid Bar countdown `狂暴 22.0s / ENRAGE 22.0s`. | Break P4 Aegis OR interrupt Slam -> **`EXPOSED 300 cs`** + uncapped burst finish! `MowDown()` remains sacred. |

- **Top-Center Slim Raid Bar** (shown ONLY while `mRaidActive != 0U`, `x=210..590, y=92..116`, `h=24px`, translucent obsidian glass bevel — **zero opaque sticker**):
  - Displays: Name + 4 Phase Pips (`●●●●`→`●○○○`) + **Active Aegis HP overlay** + **Adaptive Bucket pip** + **Telegraph warning icon** (flashes during `mTelegraphTimerCs > 0`) + **`EXPOSED x.xs`** gold pulse + **P4 Enrage countdown**.
  - Single-tap opens/pins Boss inspect card (`>= 44dp` tap padding, zero hover required).
- **Bug-Fix Parity (`SpawnLevelAward`)**: On Raid Boss kill/mow ending Wave 3 or final wave, clear `mM8BossRaid`, zero all escort Frostplates, call `DieNoLoot()` (already verified in `Challenge.cpp:2031-2036`!).

---

## 4. Cleanup Plan — 3 M8 P2 Items + Bonus Hygiene Catch

| # | Item | Verified Live Location(s) | Exact Minimal Fix | Risk / Regression Guard |
| :-: | :--- | :--- | :--- | :--- |
| **1** | **`AlmanacDialog` redundant Apex sprite cache** | `src/Lawn/Widget/AlmanacDialog.h:91-92,120`<br>`src/Lawn/Widget/AlmanacDialog.cpp:3577-3633` | Remove `mApexSpriteCache`, `mApexSpriteAttempted`, and `ClearApexSpriteCache()`. In `EnsureApexSprite(theApexIdx)`, call `EnsureAlmanacVfx()` and return `mAlmanacVfx ? mAlmanacVfx->EnsureFusionSprite(aInfo.mVisualSlot) : nullptr` directly (`LevelingVfx.h:361` already sets `FUSION_PORTRAIT_COUNT = 39`, covering slots `30..35` identically!). | Cuts duplicate GPU/RAM bitmaps (`6` RGBA textures on low-memory mobile). Verify Almanac Tier-3 tab renders slots `30..35` cleanly. |
| **2** | **Fume / Ground-Spike lifesteal cap alignment** | `src/Lawn/Plant.cpp:1600-1606` (hardcoded `30`) vs `src/Lawn/Plant.cpp:4892-4895` (`ThornAegisReprisal ? 60 : 30`) & `Plant.cpp:1478-1512` (Vampire Fume flat per-volley heal) | Extract single inline helper `GetThornVampCapPerPulse(uint32_t theDuoMask) -> (HasRelicDuoInMask(ThornAegisReprisal) ? 60 : 30)` and use it at **both** `Plant.cpp:1603` AND `Plant.cpp:4892`! For `VampireFume` / `UltimateBloodGloom` / `ApexAbyssalGloom` (`1478-1512`), confirm flat heals route via `ComputeScaledVampHeal()` (respects Anti-Heal `-85%` + `ShadowDevourBond` `1.3×/1.6×`) and cap single-volley self heal at **`90` HP** (`60` ally) so stacked `ShadowDevourBond 4pc` never out-heals Boss pressure. | Single source of truth eliminates `30` vs `60` drift between spike tick and bite reflect! |
| **3** | **`sTrackedApexBoardId` global state -> `.v4` persisted** | `src/Lawn/Board.cpp:1378-1379, 2071-2096, 4680`<br>`src/Lawn/Board.h:294`<br>`src/Lawn/System/SaveGame.cpp:2771, 3521` | Delete module globals `sTrackedApexBoardId` & `sFirstApexMaskForBoard`. Add `uint8_t GetFirstApexMask() const` / `SetFirstApexMask(uint8_t)` backed directly by `mM8ZenDefense.mReserved0 & 0x3FU` (persisted automatically in **Tag `19`**, **0 wire-size change**!). Clear `mM8ZenDefense.mReserved0 &= ~0x3FU` on `Board::InitLevel()`. *(Optional companion cleanup: move `sPinnedDuoBoardId/sPinnedDuoIdx` `Board.cpp:1380-1381` onto `Board` member fields for clean multi-board lifecycle.)* | Fixes save/reload `+15 EN` re-farm exploit when an Apex is forged, dies/shoveled, then reloaded; guarantees deterministic multi-test isolation. |
| **4** *(bonus)* | **Stale `Plant.cpp` fallback partner-seed switch** | `src/Lawn/Plant.cpp:502, 506-511` | Align fallback partner seeds with live `kEvolutionRecipes` (`LevelingSystem.cpp:111,117-122`): `UltimateSolarMagnetAegis → SEED_SUNFLOWER`, `ApexOmniPea → SEED_CACTUS`, `ApexAbyssalGloom → SEED_HYPNOSHROOM`, `ApexEternalGlacierSpike → SEED_ICESHROOM`, `ApexImmortalAegis → SEED_PUMPKINSHELL`, `ApexDevourerSovereign → SEED_CHERRYBOMB`. | Eliminates silent mismatch when Tag `14` partner seed is missing on legacy saves. |

---

## 5. Cross-Domain Handoff & Mandatory Acceptance / Automated Test Scenarios

### 5.1 Downstream Ownership (Phase 1 — Windows PC First)

| Agent | Exact Scope |
| :--- | :--- |
| **`pvz-board-core`** | Delete `sTrackedApexBoardId`/`sFirstApexMaskForBoard`, wire `mM8ZenDefense.mReserved0` bits (`mFirstApexMask`, mowers, draft flags); Zen `[护园战]` + diff pill draw/click; `Sovereign Bond` flags in `RecomputeSynergyBonds()`; top-center Raid Boss bar (`x=210..590, y=92..116`). |
| **`pvz-modes-progression`** | `ZenGarden` `mRestingAfterDefense`, `CanEnterGardenDefense()`, `LaunchGardenDefense()`, `RecordGardenDefenseOutcome()` (`GetNowTime`/`GetLocalTime` only!); `Challenge` 3-wave Defense scheduler + Wave 1/2 Relic Draft + Wave 3 Raid Boss + `SpawnLevelAward()` outcome hook. |
| **`pvz-combat-plants`** | `GetThornVampCapPerPulse()` helper (`Plant.cpp:1603, 4892`), Vampire Fume `90/60` per-volley ceiling guard, fallback partner-seed alignment (`Plant.cpp:502,506-511`), 6 Apex Sovereign Bond single-pass hooks under `sInApexBondHook`, Boss slam interrupt call-ins. |
| **`pvz-combat-zombies`** | Separate Raid phase transition shield-raise from `EXPOSED` break; wire `mSlamCooldown`, `mSummonCooldown`, `mTelegraphTimerCs` (`mReserved0`), `mTelegraphRow` (`mReserved2`), 3-bucket `mReserved3..5`, escort cap (`mReserved1` nibble), `150 cs` slam windup + interrupt matrix + `P4` repeating pulse. |
| **`pvz-ui-widgets`** | Delete redundant `mApexSpriteCache` in `AlmanacDialog.{h,cpp}`; sync `ApexAstralMelon` HP `900` & Codex/Almanac Sovereign Bond + 4-phase telegraph strings; mobile-friendly `>=44–48px` tap targets. |
| **`pvz-save-demo`** | Separate `game{id}_gdef.v4` path helper so Garden Defense never clobbers Adventure; mirror Tag `18`/`19` `reserved` semantics in `scripts/pvzp-v4-converter.py` (no wire-size delta!). |
| **`pvz-test-engineer` / `pvz-qa-verifier`** | Add & verify all 6 scenarios below + CMake `--clean-first` build (mandatory when `.h` changes on Chinese Windows MSVC+Ninja) + read-only audit before `pc_gate`. |
| **`pvz-mobile-ios-android`** *(Phase 2 — on-demand only)* | Safe-area & `>=44–48dp` verification, background suspend/resume of `game{id}_gdef.v4`, APK/IPA verification ONLY when explicitly requested. |

### 5.2 Mandatory Acceptance & Test Scenarios

1. **Garden Defense Zero-Loss, Unlock & Daily Cap**: Locked with `<4` non-sprout `GARDEN_MAIN` pots & unfinished Adventure; unlocks at `4` pots or Adventure clear. Launching Waves 1→2→3, killing/shoveling/fusing every clone leaves `mPlayerInfo->mPottedPlant[]` **byte-identical** and marks KO'd pots `mRestingAfterDefense = true` (cleared by 1 watering tap or leaving Zen Garden). Clears `1..3` on local `YYYYMMDD` (`GetNowTime`/`GetLocalTime`) award 100% rewards; clear `4` scales to `30%` coins / `50` XP. Static check: zero raw `time()`/`localtime()` in new code.
2. **Garden Defense Save Isolation**: Saving/suspending mid-Wave 3 (with Raid Boss P3 telegraph active and `game{id}_gdef.v4` written) restores exact wave, pots, mowers used, pending Relic draft, and Boss timers **without** modifying `game{id}_0.v4` Adventure progress.
3. **Strict 1-Recipe-1-Identity & Apex Sovereign Bonds**: Verify all `6` Tier-3 Apex (`30..35`) match exactly 1 host + 1 catalyst + unique visual slot `30..35`, `Plant.cpp:502,506-511` fallback partner seeds match `kEvolutionRecipes`, each Sovereign Bond fires **only** at matching 4-piece Bond, respects `0.30f` interval/DR floors and `-85%` Anti-Heal, and `sInApexBondHook` blocks re-entrancy.
4. **Boss Raid Active Skills, Interrupts & Zero `%` Caps**: Crossing `75% / 50% / 25%` raises finite Aegis shield **without** auto-granting `EXPOSED`; breaking shield (with uncapped overflow into body HP — test a single `3,000`-dmg hit against a `1,400`-HP P2 shield deals `1,600` uncapped overflow to body HP!) **OR** interrupting P3/P4 `150 cs` Lane Slam via Magnet/EMP/`[W]`/`ApexDevourer` roar grants `EXPOSED 300 cs` (`1.40×` dmg) + `150 cs` stagger. `MowDown()` bypasses all phases/shields.
5. **M8 P2 Cleanup Parity**:
   - `AlmanacDialog` compiles & draws slots `30..35` cleanly using only `mAlmanacVfx->EnsureFusionSprite()` (zero `mApexSpriteCache` symbol left).
   - Ground-spike `ThornVampirism` heals up to `30` normally and `60` with `ThornAegisReprisal` (matching `Plant.cpp:4892`), Vampire Fume respects `-85%` Anti-Heal + `90/60` ceiling.
   - Forging `ApexOmniPea` (`+55 EN`), shoveling it, saving `.v4`, reloading `.v4`, and forging a second `ApexOmniPea` grants only **`+40 EN`** (no duplicate `+15 EN` exploit!), and `sTrackedApexBoardId` symbol is gone.
6. **`.v4` Schema & Converter Roundtrip**: Confirm `SAVE4_CHUNK_LEVELING` Tag `18` (`48B`), Tag `19` (`24B + K×4B`), and `UEXT_FIELD_GARDEN_META` (`20B`) roundtrip identically through C++ and `scripts/pvzp-v4-converter.py`; older M8 `.v4` saves with zeroed `reserved*` fields load cleanly with safe defaults; vanilla `.v4` & `.dmo` v8 remain byte-identical.
