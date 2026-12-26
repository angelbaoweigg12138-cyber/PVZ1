# M7 Gameplay Integration Blueprint (PvZ-Portable)

> **Owner**: `pvz-lead-gameplay` | **Baseline Audited**: M6 (`Board.cpp`, `Plant.cpp`, `Zombie.cpp`, `Projectile.cpp`, `LevelingSystem.h/.cpp`, `SaveGame.cpp`, `AlmanacDialog.cpp`, `pvzp-v4-converter.py`)  
> **Scope**: Seamless integration of **12 Bilateral Roguelike Relics**, **4 Lawn Synergy Bonds**, **21 Fusion/Ultimate Entry Warcries**, and **2 New Mutant Elites (`ShadowPhantomRider`, `SiegeDemolisher`)** with M6 systems (**150 Overcharge, 6 Skill Combos, `[R]` Hero Command Order, Lv.5 Mentor Overflow, 3 Difficulty Tiers, 5 Existing Mutant Elites**).  
> **Invariants**: Zero double-multiplied damage, zero recursive/infinite loops, zero `Plant.h`/`Zombie.h` save-breaking changes, `.dmo` v8 determinism (`Sexy::Rand`), touch-first PC/mobile parity, `LGPL-3.0-or-later`.

---

## 1. Verified M6 Audit Findings & Integration Risks

| # | File & Location | Current M6 Behavior | Risk / M7 Gap | Required M7 Fix |
| :--- | :--- | :--- | :--- | :--- |
| 1 | `Board.cpp:12626-12689` | `TryIssueHeroCommandOrder()` calls `TriggerHeroUltimate()` **twice** on Overcharge (`>=100 EN`) and passes `TacticalSkillId::CrownHero` to `ApplySkillOverchargeAndCombo`. | (a) Crowning 2nd hero (`CrownHero`) then pressing `[R]` yields no combo (`CrownHero == CrownHero`); (b) double-spawning ults stacks catastrophically with Relic/Bond DMG boosts & projectile caps. | Overcharged `[R]` fires **1× Empowered Hero Ult** (+40% damage flag or +25% heal & brief stun wave) instead of 2× raw calls. Route `[R]` combo check against `mLastSkillCastId` via a distinct `aIsCommandOrder` flag (or refund +10 EN on any combo with prior `SunSurge`/`AbsoluteZero`/`Overdrive`). |
| 2 | `Board.cpp:7321-7395`, `LevelingSystem.cpp:1043-1071` | Mutants roll only when `aWaveRatio >= 0.50` (Std) / `0.30` (Hard) / `0.20` (Inferno); BossHero spawns only at final wave or even flag waves `>=2` (Adv `>=1-3`). | **Pacing gap**: Players in Adv 1-1..1-5 rarely hit Tier-2 Evolution (`EVOLUTION_REQUIRED_LEVEL = 3`, `155 XP` + catalyst + `225-250` sun) or see BossHero/Relics before winning. | Add **early Relic Draft milestones** (Section 4) and spawn `ShadowPhantomRider` / `SiegeDemolisher` in the existing `SpawnZombieWave` mutant gate with distinct zombie-type bindings and wave floors. |
| 3 | `Projectile.cpp:100-249` vs `Plant.cpp:918-960` | Separate damage pipelines multiply `Level * Mastery * (HeroUlt \| Crit*Hero) * Fusion * BlueTorch * Chill`; `Zombie::TakeFrostfireDamage` (`L8945-9021`) vs `TakeDamage` (`L9023-9100`) apply caps & wards. | Adding Relic/Bond multipliers inside `GetFusionDamageMult` or `GetPlantDamageMult` would double-stack across tooltips, torches, and AoE, or distort `Almanac`/inspect cards. | Introduce **one** centralized `LevelingSystem::M7CombatMods` bundle computed from `(RelicMask, BondTiers[4])` and apply it **once** at each final damage/interval boundary (Section 2). |
| 4 | `Zombie.cpp:8966-8970` vs `L9040-9053` | On Boss P2, `TakeFrostfireDamage` deals `1.25x` (`TakeDamage` deals `0.65x` on Freeze). On Boss P3, `TakeDamage` deals `0.65x` Iron-Ward while `TakeFrostfireDamage` deals `1.0x`. | New Warcries/Relics dealing Frostfire vs normal damage could accidentally bypass or double-penalize P2/P3 if they mutate `mBodyHealth` directly. | **All** Warcry/Relic damage MUST go through `TakeDamage()` or `TakeFrostfireDamage()` (never raw `mBodyHealth -= ...`), preserving P2/P3 wards and the `15% mBodyMaxHealth` Boss hit cap. |
| 5 | `Plant.cpp:7157` | Lv.5 Mentor Overflow uses `static thread_local bool sInMentorOverflow` to block recursion. | Warcry/Relic on-kill, on-heal, on-energy, or on-XP effects can form mutual loops (e.g., Warcry -> Kill -> Relic Energy -> Warcry/XP -> Mentor -> LevelUp). | Reuse `thread_local` re-entrancy guards (`sInWarcryDispatch`, `sInRelicHook`) and trigger Entry Warcries **only** in `Board.cpp` (`ExecutePlantFusionAt` / `ExecutePlantEvolutionAt`), **never** in `Plant::ApplyFusion`. |
| 6 | `SaveGame.cpp:799, 879, 1962-1979`, `pvzp-v4-converter.py:77` | `SyncPlantTailPortable` / `SyncZombieTailPortable` lock vanilla field order; `SAVE4_CHUNK_LEVELING` owns Tags `1..15`; converter hardcodes `LEVELING_MAX_MUTANT_ZOMBIE_TYPE = 5`. | Adding fields to `Plant`/`Zombie` tail sync breaks `.v4` vanilla saves; missing Tag `16` loses active Relics/Draft on suspend; converter rejects mutants `6..7`. | **Zero** new serialized fields in `Plant.h` / `Zombie.h`! Reuse existing `Zombie::mMutant*` fields for mutants `6..7`; add **Tag 16** (`LEVELING_FIELD_M7_ROGUELIKE_STATE`) in `SAVE4_CHUNK_LEVELING` and bump `LEVELING_MAX_MUTANT_ZOMBIE_TYPE = 7`. |
| 7 | `AlmanacDialog.cpp:66-71, 434, 945` & `Board.cpp:14006-14029` | Hardcodes `kMutantCount = 5`, `kMutantCardH = 144`, `"变异精英 (5)"`, and `kMutantOrder[5]`. | Adding `6..7` overflows `y=86..548` and leaves Codex/Almanac out of sync. | Reflow Almanac to `2×3 + 1` wide Boss card (Section 5) and expand Codex `kMutantOrder[7]` inside existing `h=230` card. |

---

## 2. Single-Pass Math & Zero-Loop Architecture

### 2.1 Damage & Interval Multiplication Order (Single-Pass, Clamped)

Keep **M6 functions untouched** (`GetPlantDamageMult`, `GetFusionDamageMult`, `GetZombieHealthMult`, `GetDifficultyZombie*Mult`). Add one pure struct & calculator in `LevelingSystem.h/.cpp`:

```cpp
struct M7BoardModifiers {
    float mPlantDmgMult = 1.0f;       // Relic * Bond offensive mult (clamped [0.50f, 1.85f])
    float mPlantIntervalMult = 1.0f;  // Relic * Bond cadence mult (combined floor >= COMBINED_MIN_INTERVAL_MULT = 0.30f)
    float mPlantMaxHpMult = 1.0f;     // Relic * Bond max HP mult (clamped [0.65f, 1.60f])
    float mZombieHpMult = 1.0f;       // Bilateral Relic zombie HP mult (clamped [0.80f, 1.65f])
    float mZombieSpeedMult = 1.0f;    // Bilateral Relic zombie speed mult (clamped [0.80f, 1.45f])
    float mSunGainMult = 1.0f;        // Relic sun economy mult (clamped [0.75f, 1.50f])
    float mEnergyGainMult = 1.0f;     // Relic tactical energy gain mult (clamped [0.75f, 1.60f])
    int   mEvolutionSurchargePct = 100; // e.g., 75% when Catalyst Relic active (floor 50%)
    int   mSkillCostDelta = 0;        // Additive EN cost tweak (final cost floor 10 EN)
    int   mBossHitCapBonusPct = 0;    // Optional small Boss cap tweak (max total 20%)
};
```

**Exact Application Sites (no double-multiply allowed)**:
1. **Plant Outgoing Damage** — multiply by `mBoard->GetM7Modifiers().mPlantDmgMult` **exactly once** at the end of:
   - `Projectile.cpp::ComputeScaledProjectileDamage()` (right before `return FloatRoundToInt(...)`; excludes `PROJECTILE_BASKETBALL` and `PROJECTILE_ZOMBIE_PEA`).
   - `Plant.cpp::DoRowAreaDamage()` (apply to `aDmgMult` once, before iterating zombies).
   - `Plant.cpp` Chomper bite (`L2539`) & Spike/Instant/Ult direct hits (apply once).
   - `LevelingSystem::ComputeEffectivePlantDamage()` gains an optional trailing `float theExternalDmgMult = 1.0f` parameter so HUD/inspect cards match real combat damage.
   - *BlueTorch rule*: `BlueFrostfire` conversion keeps its `1.10/1.20/1.30x` torch factor inside `ComputeScaledProjectileDamage`; `mPlantDmgMult` multiplies the whole result **once** — never on both pea and torch.
2. **Plant Firing/Production Interval** — `ComputeCombinedIntervalMult(...)` takes optional `float theExternalIntervalMult = 1.0f`, multiplies, and enforces the existing `std::max(COMBINED_MIN_INTERVAL_MULT, ...)` (`0.30f`) floor across `UpdateShooter`, `UpdateProductionPlant`, and `Plant::Update`.
3. **Plant Max HP** — `Plant::RefreshStatsForLevelingState()` (`L7365`) multiplies `aMult *= mBoard->GetM7Modifiers().mPlantMaxHpMult`. Recomputed **only** when a Relic is drafted or a Bond tier changes (never incremental `+=`, always derived from `mBaseMaxHealth`, scaling current HP proportionally clamped to `[1, mPlantMaxHealth]` without free full-healing!).
4. **Zombie Max HP & Speed**:
   - `Zombie::RefreshStatsForLevelingState()` (`L11925`) multiplies `aHealthMult *= mBoard->GetM7Modifiers().mZombieHpMult` (derived from `mBase*MaxHealth`, zero compounding!).
   - `SaveGame.cpp::RefreshLoadedLevelingStats()` (`L3240`) MUST parse Tag `16` **before** calling `RefreshLoadedLevelingStats` and apply the exact same `mZombieHpMult` / `mPlantMaxHpMult`.
   - `Zombie.cpp::GetEffectiveZombieSpeedMult()` (`L452`) multiplies `aMult *= mBoard->GetM7Modifiers().mZombieSpeedMult`.
5. **Zombie Mitigation Order (`TakeDamage` / `TakeFrostfireDamage`)** — strictly unchanged, single pass:
   `MechaSpikeCap` -> `AdaptiveBossHitCap (15% + cap bonus, max 20%)` -> `BossP2/P3 Ward` -> `FlagBearerLaneShield (0.75x)` -> `Frostplate` -> `Flying / Shield / Helm / Body`.
6. **Tactical Energy Gain (`Board::AddTacticalEnergy`, `L12584`)**:
   - Apply `mEnergyGainMult` **only** to positive combat gains (kill/elite/boss/level-up/fusion/evolution) via an explicit `bool theAllowRelicMult = true` param.
   - Pass `false` for passive trickle (`L7488`), combo refunds (`SKILL_COMBO_REFUND_EN = 8`), and energy drains — prevents infinite combo/refund loops!

### 2.2 Anti-Loop & Save-Safety Rules

- **Derived Synergy Bonds**: Compute the 4 Lawn Synergy Bonds purely from live `mPlants` (`mIsOnBoard && !mDead && !mSquished && !mIsAsleep` for aura bonds, or including asleep/tanks for structural bonds — specify per bond below). Cache `uint8_t mCachedBondTiers[4]` + `bool mBondsDirty = true` on `Board` (runtime-only, **not serialized**, recomputed on `AddPlant`, `Plant::Die`, `ApplyFusion`, `LoadGame`, and every `100 cs` safety sweep).
- **Warcry Re-entrancy**: Define `ExecuteFusionEntryWarcry(Board*, Plant*, PlantFusionType)` strictly in `Board.cpp`, called **only** at the tail of `ExecutePlantFusionAt` and `ExecutePlantEvolutionAt`. Guarded by `static thread_local bool sInWarcry = false`. Never mutates `mPlants` container while iterating; collects targets or iterates safely before spawning VFX/coins.
- **Relic On-Kill / On-Skill Hooks**: Guarded by `static thread_local bool sInRelicHook = false`. Warcry/Relic splash damage sets a flag or uses `sInRelicHook` so chain kills cannot trigger recursive secondary AoE blasts or double `TriggerBossDeathBounty`.
- **Zero `Plant.h` / `Zombie.h` Save-Breaking Traps**:
  - **Do NOT** edit `SyncPlantTailPortable` or `SyncZombieTailPortable` in `SaveGame.cpp`.
  - **Do NOT** add new fields to `Plant.h` or `Zombie.h`. Both new Mutant Elites reuse existing `Zombie::mMutantType`, `mMutantAbilityTimer`, `mMutantStaggerTimer`, `mMutantPhase`, `mMutantFrostplateHealth/MaxHealth`.
  - **All** M7 persistent state lives in **`Board::mM7`** (`LevelingSystem::M7BoardState`) serialized inside **`SAVE4_CHUNK_LEVELING` Tag 16 (`LEVELING_FIELD_M7_ROGUELIKE_STATE`)**.

---

## 3. Interlock Contract for the 4 New M7 Systems

### 3.1 12 Bilateral Roguelike Relics (`enum class RelicId : uint8_t`, `0..11`, stored as `uint32_t mRelicMask`)

Every relic has **1 clear upside + 1 bilateral trade-off** and integrates cleanly with M6 without replacing existing systems (no double-stack beyond `M7BoardModifiers` clamps):

- **Pool**: 4 Economy/Evolution (e.g., *Catalyst Discount* `-25%` Evo sun / `+12%` Zombie HP; *Solar Overclock* `+20%` Sun gain / `-10%` Plant Max HP; *Mentor's Scroll* Lv.5 Mentor Overflow `+25%` bonus / `+8%` Zombie Speed; *Tactical Capacitor* `+25%` EN gain & `+10` starting Overcharge margin / `+15%` Skill EN cost floor>=10) + 4 Offense/Element (e.g., *Frostfire Prism* `+22%` Plant DMG / `+15%` Zombie HP; *Gale Trigger* `0.86x` Interval / `-12%` Plant Max HP; *Shatter Sigil* `+30%` DMG vs Chilled/Frozen *(capped inside chill block, never double-stacks)* / `+10%` Zombie Speed; *Hero's Crest* Hero Ult DMG `+25%` / `+20%` Mutant/Boss HP) + 4 Risk/Utility (e.g., *Iron Bastion* `+30%` Tank/Nut Max HP / `0.90x` Sun gain; *Combo Conduit* Skill Combo window `600 -> 900 cs` & `+4` refund EN / `+15%` Zombie HP; *Blood Tribute* Plant kill restores `+4` HP to same-row tank / `+10%` Zombie Speed; *Bounty Contract* Elite/Boss kills grant `+50%` EN + bonus sun / `+1` max mutant cap per wave).
- **Exact names/values** finalized by `pvz-game-designer` inside `LevelingSystem.cpp`; **`pvz-engine-core` MUST route all numeric mods through `ComputeM7BoardModifiers(mM7.mRelicMask, mCachedBondTiers)`**.
- **Overcharge & `[R]` Interlock**: Relics adjust `mTacticalEnergy` gain/cost cleanly while keeping `TACTICAL_ENERGY_BASE_CAP = 100` and `MAX_TACTICAL_ENERGY = 150` unchanged so HUD bar thresholds & Overcharge decay (`Board.cpp:7492`) stay truthful.

### 3.2 4 Lawn Synergy Bonds (`enum class SynergyBondId : uint8_t`, `0..3`, Tiers `0/1/2`)

Recomputed from live board plants (distinct-column or count-based, counting fused plants by BOTH host archetype and fusion tag so players are rewarded for fusing!):

1. **Frostfire (冰焰共鸣)** — counts chill/frost + fire/magma/torch/frostfire plants (2/4/6 -> T1/T2 bonus DMG vs chilled/frozen + brief chill pulse synergy; caps inside `M7BoardModifiers`).
2. **Aegis Vanguard (铁壁阵线)** — counts `Wall-nut`, `Tall-nut`, `Pumpkin`, `MagnetNut`, `SunShield`, `IronChomper`, `UltimateSolarMagnetAegis`, `UltimateIronDevourer` (2/4 -> T1/T2 Tank Max HP & small periodic thorns/shield regen suppressed properly by `Board::IsTileHealingSuppressed`!).
3. **Solar Harvest (曜阳生态)** — counts sun producers + `SunPea`, `SunShield`, `UltimateSolarCannon`, `UltimateSolarMagnetAegis` (2/4 -> T1/T2 passive EN trickle boost OR sun bonus XP routed **without** `sInRelicHook` recursion).
4. **Apex Command (群星统帅)** — counts Tier-1 Fusions (1pt), Tier-2 Ultimates (2pts), Hero Plants (2pts) (3/6 pts -> T1/T2 Skill Cooldown reduction on cast & `[R]` Command Order bonus buff).

*Synergy-vs-AntiHeal*: Any Bond healing MUST call `Board::IsTileHealingSuppressed(col, row)` (`Board.cpp:12608`) so `BlackFootballVanguard` keeps its M6 counter-play!

### 3.3 21 Fusion & Ultimate Entry Warcries (`PlantFusionType 1..21`)

- Triggered **once** when a player completes a Tier-1 Fusion (`1..13`) or Tier-2 Evolution (`14..21`) in `Board.cpp`:
  - **Tier-1 (13)**: crisp lane-local impact (e.g., `SunPea` spawns `1` small sun + `+10 XP` burst to same-row neighbor; `FrostFlame`/`TwinFrost`/`FrostThreepeater` chill same lane `300 cs`; `ArmorPea`/`MagnetNut` knockback + micro-stun `100 cs` in 3×3; `CherryPea`/`MagmaMelon` immediate mini-blast `80–120` via `TakeFrostfireDamage`; `VampireFume` heals same-column tank `15%` respecting `IsTileHealingSuppressed`; `BlueTorch` ignites existing friendly peas in row; `IronChomper` knocks back front zombie; `SunShield` +25 sun & 2s shield flash; `FrostSpike` chills lane ground zombies).
  - **Tier-2 Ultimates (8)**: dramatic board/3-lane signature warcry (uses `TakeDamage`/`TakeFrostfireDamage` so Boss `15%` cap holds! Grants small stagger/chill/knockback/sun/heal/EN bonus; **NEVER** instant-kills a Boss or triggers recursive fusion/warcry).
- **Warcry + Overcharge/Combo**: Warcry grants NO free Skill Combo trigger (keeps `mLastSkillCastId` pure to player-cast skills!), only crisp payoff + VFX cue (`SpawnFusionBurst` / `SpawnHeroAscension` reused immediately in M7 Phase 1; custom per-family VFX contracted to `pvz-lead-presentation`).

### 3.4 2 New Mutant Elites (`MutantZombieType` `6..7`, `Count = 8`)

Append strictly after `AdaptiveOverlordBoss = 5` (NEVER renumber `0..5`!):

| Enum | Value | Host Zombie Candidates | Core Mechanic (reuses `mMutant*` fields only!) | Counter-Play & M6 Interlock |
| :--- | :---: | :--- | :--- | :--- |
| `ShadowPhantomRider` | `6` | `ZOMBIE_POLEVAULTER`, `ZOMBIE_DOLPHIN_RIDER` *(land primary: `ZOMBIE_POLEVAULTER`)* | Every `mMutantAbilityTimer = 500 cs`, briefly phases (`mMutantPhase = 1`, `80 cs` blink/stealth: projectile bypass or `-50%` non-AoE DMG + fast surge `1.35x` past front plant if unchilled); `mMutantStaggerTimer` resets phase. | **Hard Counter**: Chill/Freeze, `AbsoluteZero`, `FrostSpike`/`UltimateGlacialSpike`, or AoE (`Gloom`/`Melon`/`Cherry`) forces reveal (`mMutantPhase = 0`, `mMutantStaggerTimer = 150 cs`). Never blinks past col 0 / lawnmowers or during `mIceTrapCounter > 0` / `mButteredCounter > 0`. |
| `SiegeDemolisher` | `7` | `ZOMBIE_ZAMBONI`, `ZOMBIE_JACK_IN_THE_BOX` *(fallback: `ZOMBIE_DIGGER`)* | Heavy siege breaker: every `mMutantAbilityTimer = 650 cs` while `mPosX > 260`, winds up (`mMutantPhase = 1`, `120 cs` telegraph) and deals telegraphed breach damage (`180` or `20%` tank HP, whichever lower) to nearest front plant in lane (respects Pumpkin first!). Uses `mMutantStaggerTimer` interrupt! | **Hard Counter**: `MagnetNut`/`UltimateSolarMagnetAegis` interrupt/stagger during telegraph, `ArmorPea`/`IronChomper` knockback cancels charge, `Overdrive`/Hero focus-fire drops it fast. Does **not** trigger Jack-in-the-Box instant self-destruct unfairly when staggered; honors `IsTileHealingSuppressed`? N/A (offensive). Boss/Flag bounty scales with `GetDifficultyEnergyBountyMult()`. |

- **Spawn Gate (`Board.cpp:7321-7395`)**:
  - `ShadowPhantomRider`: unlocked starting Adv `>= 1-4` or Survival (`aWaveRatio >= aMinRatio`, max 1 per wave on Standard / 2 Inferno).
  - `SiegeDemolisher`: unlocked on Flag Waves (or `aWaveRatio >= 0.65` on Hard/Inferno, Adv `>= 2-1` or Survival; max 1 per wave).
  - Bounty: both grant `TACTICAL_ENERGY_ELITE_KILL` (`8 * GetDifficultyEnergyBountyMult() * mEnergyGainMult`) via existing `mTacticalEnergyGranted` once-only guard!

---

## 4. M6 Fun & Balance Pacing Fixes (Early Draft & Tier-2 Reachability)

1. **Roguelike Draft Cadence (`Board::CheckTriggerRelicDraft`)**:
   - **Adventure**: Trigger 1st draft at `min(4, max(2, mNumWaves / 2 - 1))` (or right after Flag Wave 1 clears on 2+/3-flag levels) so **every** Adventure player experiences a Relic choice within ~60–90 seconds! Trigger 2nd draft on Flag Wave 2 / BossHero kill (cap 2 relics in 1-flag levels, 3 in 2–3-flag levels).
   - **Survival / Endless / Standard Challenges**: Trigger on Flag Wave 1 clear, then every 2nd Flag Wave (`flag 1, 3, 5, ...`) AND once per BossHero kill (`mDraftsCompleted < 6` cap per match, max 12 unique relics so choices never exhaust awkwardly).
   - **Draft UX (PC + Touch)**: Pauses simulation cleanly (`mDraftPending = true`, blocks planting/skills/codex while open), renders **3 large touchable cards** (`>= 200×280 px` each inside `800×600`, centered, keyboard `[1]/[2]/[3]` + direct tap), rolls 3 distinct unowned relics deterministically with `Sexy::Rand`!
   - **Mid-Draft Suspend Safety**: Persisted in Tag `16` (`mDraftPending`, `mDraftChoices[3]`, `mRelicMask`, `mDraftsCompleted`, `mLastDraftWave`), so mobile background suspend/reload resumes the exact 3-card draft!
2. **Tier-2 Ultimate Reachability in Adventure**:
   - Keep `EVOLUTION_REQUIRED_LEVEL = 3` (`155 XP`) intact for balance, **and** let the *Catalyst Scroll* Relic (`-25%` Evolution sun surcharge + `+35` starting XP bonus on newly fused Tier-1 plants!) + **Lv.5 Mentor Overflow** (`Plant.cpp:7154` already prioritizes Tier-1 fusions `< Lv.3`!) + **Tier-1 Entry Warcry bonus XP** (`+15..+25 XP` on fuse) bring Tier-2 Ultimates organically online by Flag Wave 2 in Adventure.
3. **HUD & Touch Layout Safety (`Board.cpp:92-97`)**:
   - Leave bottom SkillBar untouched (`x=186..576, y=548..596`).
   - Place compact **Relic/Bond strip** in the lower-left clear band (`x=8..178, y=552..594`, 4 bond pips + compact relic count chip; tap/click opens Codex Tab `3` *"Relics & Bonds"*). Zero overlap with SeedBank (`y=0..87`), SkillBar (`x=186..576`), or Menu/Shovel!

---

## 5. `AlmanacDialog.cpp` & In-Match Codex Expansion (`5 -> 7` Mutants)

- **`AlmanacDialog.cpp`**:
  - `kMutantCount = 7` (from `5`).
  - Layout inside existing `x=22..442 (w=420)`, `y=86..548 (h=462)`:
    - Elites `1..4, 6, 7` (`6` cards in **`2 cols × 3 rows`**): `kMutantSmallW = 204`, `kMutantCardGap = 12`, **`kMutantCardH = 104`**, row gap `8` (`y = 90, 202, 314`, bottom `418`).
    - Boss `5` (`AdaptiveOverlordBoss`, wide card at bottom): `kMutantBossW = 420`, **`kMutantBossH = 112`**, `y = 428..540 <= 548`.
    - Native `76×76` `IMAGE_ALMANAC_ZOMBIEWINDOW` thumbnail fits vertically with `14px` top/bottom padding (`104 - 76 = 28`). Compact right-side info (`w = 98px`) renders Badge + Name + 1-line tagline; full mechanic & counter-play copy lives in the right-hand Showcase Card (`GetMutantDetailText`).
  - Update `GetMutantRepresentativeZombie`: `ShadowPhantomRider -> ZOMBIE_POLEVAULTER`, `SiegeDemolisher -> ZOMBIE_ZAMBONI` (or `ZOMBIE_JACK_IN_THE_BOX` if Zamboni clips the `76×76` window — verify visually during QA).
  - Update labels at `L434`: `"变异精英 (7)"` / `"MUTANTS (7)"` and `L945`: `"大图鉴 — 变异精英僵尸 (7)"` / `"ALMANAC - MUTANT ELITES (7)"`.
- **`Board.cpp` Quick Codex Overlay (`L14006-14029`)**:
  - Expand `kMutantOrder[7]` (7 rows × `27px` = `189px` inside existing `h=230` card, leaving `41px` header) + update header `"7大变异精英 · 克制指南"` / `"7 Mutant Elites & Counters"`.
  - Add 4th tab (or compact sub-panel inside Tab 1) displaying active 12 Relics & 4 Synergy Bonds (`kCodexTabCount = 4` if header fits `w=736` cleanly: `4 × 178px`).

---

## 6. Conflict-Free Wave 2 Parallel File Ownership Split

**Zero two engineers ever edit the same file in the same sub-wave!**

### Wave 2A — Contract Freeze (Sequential Prerequisite, Fast)
| Owner | Exclusively Owned Files | Deliverable |
| :--- | :--- | :--- |
| **`pvz-engine-core`** | `src/Lawn/System/LevelingSystem.h`, `src/Lawn/System/LevelingSystem.cpp` | `MutantZombieType::{ShadowPhantomRider=6, SiegeDemolisher=7, Count=8}`; `RelicId (0..11)`, `SynergyBondId (0..3)`, `M7BoardState`, `M7BoardModifiers`; `ComputeM7BoardModifiers()`, `GetRelic*()`, `GetSynergyBond*()`, `GetFusionWarcryDesc()`, `GetMutant*()` for `6..7`; optional `theExternalDmgMult` / `theExternalIntervalMult` params preserving all existing call sites! |
| **`pvz-board-core` (header stub only)** | `src/Lawn/Board.h` | Add **1** member `LevelingSystem::M7BoardState mM7;` + runtime-only `uint8_t mCachedBondTiers[4] = {}; bool mBondsDirty = true;` + exact public helper declarations: `const LevelingSystem::M7BoardModifiers& GetM7Modifiers() const`, `bool HasRelic(LevelingSystem::RelicId) const`, `int GetSynergyBondTier(LevelingSystem::SynergyBondId) const`, `void RecomputeSynergyBonds()`, `void MarkBondsDirty()`, `void OnPlantOrZombieM7Event(...)`, `bool SelectRelicDraftChoice(int theSlot)`, `bool IsRelicDraftOpen() const`. |

### Wave 2B — Parallel Implementation (5 Engineers, Strictly Disjoint Files!)
| Owner | Exclusively Owned Files | Deliverable |
| :--- | :--- | :--- |
| **`pvz-save-demo`** | `src/Lawn/System/SaveGame.cpp`, `scripts/pvzp-v4-converter.py` | New `SAVE4_CHUNK_LEVELING` **Tag 16 (`LEVELING_FIELD_M7_ROGUELIKE_STATE`)** fixed-width LE layout: `relic_mask (u32)`, `draft_pending (u8)`, `draft_choices[3] (u8×3)`, `drafts_completed (u32)`, `last_draft_wave (i32)`, `reserved (u32)` = **20 bytes** (default 0 on older `.v4`); parse Tag 16 before `RefreshLoadedLevelingStats` and apply `mPlantMaxHpMult` / `mZombieHpMult`; update `ResetBoardLevelingState` & `ShouldWriteLevelingChunkV4`; bump `LEVELING_MAX_MUTANT_ZOMBIE_TYPE = 7`; sync Python parser/writer/validator/printer. |
| **`pvz-board-core`** | `src/Lawn/Board.cpp` | Recompute Synergy Bonds + `mCachedM7Mods`; Relic Draft trigger pacing & touch/key `[1]/[2]/[3]` modal overlay; HUD Relic/Bond strip (`x=8..178, y=552..594`); 21 Entry Warcries strictly in `ExecutePlantFusionAt` / `ExecutePlantEvolutionAt` with `sInWarcry` guard; `[R]` Overcharge 1× Empowered Ult + combo fix; `ShadowPhantomRider` & `SiegeDemolisher` wave spawns; `AddTacticalEnergy(..., theAllowRelicMult)`; Codex `kMutantOrder[7]` + Relic/Bond display. |
| **`pvz-combat-plants`** | `src/Lawn/Plant.cpp`, `src/Lawn/Projectile.cpp` *(no `Plant.h` changes!)* | Apply `mPlantDmgMult` once in `ComputeScaledProjectileDamage` & `DoRowAreaDamage` & Chomper/Spike hits; pass `mPlantIntervalMult` to `ComputeCombinedIntervalMult`; apply `mPlantMaxHpMult` in `RefreshStatsForLevelingState`; hook `MarkBondsDirty()` on `ApplyFusion`/`Die`; apply `mSunGainMult` on plant sun production; Relic *Mentor's Scroll* bonus inside `GrantLevelXp` (under existing `sInMentorOverflow`); chill/reveal hook for `ShadowPhantomRider`. |
| **`pvz-combat-zombies`** | `src/Lawn/Zombie.cpp` *(no `Zombie.h` changes!)* | Implement `ShadowPhantomRider (6)` (blink/stealth phase, chill/AoE reveal, ground ring, badge tag `"影骑"`/`"SHD"`) and `SiegeDemolisher (7)` (telegraphed plant breach, Magnet/knockback stagger interrupt, badge tag `"攻城"`/`"SGE"`); apply `mZombieHpMult` in `RefreshStatsForLevelingState` and `mZombieSpeedMult` in `GetEffectiveZombieSpeedMult`; keep `TakeDamage`/`TakeFrostfireDamage` Boss caps & wards intact; Relic on-kill hook under `sInRelicHook` guard. |
| **`pvz-ui-widgets`** | `src/Lawn/Widget/AlmanacDialog.cpp` | Reflow Mutant Elites page to `kMutantCount = 7` (`2×3` small `204×104` + wide Boss `420×112`), update `GetMutantRepresentativeZombie`, taglines, showcase counter-play copy, and `"变异精英 (7)"` / `"MUTANTS (7)"` strings. |

### Wave 2C — Independent Supervision, Tests & QA Gate
| Owner | Scope | Deliverable |
| :--- | :--- | :--- |
| **`pvz-test-engineer`** | `tests/test_leveling_v4_parity.py` (+ C++ test target if present) | Tag 16 roundtrip/default-compat tests, `LEVELING_MAX_MUTANT_ZOMBIE_TYPE = 7` parity tests, damage-cap & zero-double-multiply & zero-recursion math invariants. |
| **`pvz-supervisor`** | All 7 pillars (read-only audit) | Full cross-module audit: Fusion warcries, Relics/Bonds balance, Zombies `6..7` fairness, Animation/VFX, UI/Copy, Audio/Juice, Save/Tests. |
| **`pvz-qa-verifier`** | Full read-only diff + build/test run | Windows build warning-clean (`MSVC /utf-8`), CTest/Python parity green, `.dmo` determinism (`Sexy::Rand`), license header & clean-room check, PASS/FAIL gate. |

---

## 7. Downstream Contract Requests (Outside Gameplay Squad)

- **`pvz-lead-presentation`** (`LevelingVfx.cpp`, `FusionRig.cpp`, `PvzpFoley`):
  - Distinct VFX cues for `ShadowPhantomRider` blink/reveal afterimage, `SiegeDemolisher` breach windup telegraph ring, Relic Draft card glow, and 4 Synergy Bond badge icons; keep Phase 1 runnable via existing `SpawnFusionBurst` / `SpawnAmbientSparkle` / `DrawRadiantRing` primitives.
  - Optional unique SFX hook when selecting a Relic Draft card (`FOLEY_PRIZE` / `FOLEY_CHIME` suffice for Phase 1).
- **`pvz-lead-platform`** (`pvz-mobile-ios-android`):
  - Verify Phase 2 (on-demand mobile sync only) touch hit-targets on the 3-card Relic Draft modal and bottom-left Relic/Bond strip, plus safe-area margins and suspend/resume persistence of an open draft (`Tag 16`).

---

## 8. Key QA & Regression Test Scenarios

1. **Zero Double-Multiply**: Equip *Frostfire Prism* (`+22%`) + *Frostfire* Bond T2 + Hero `UltimateBlueGatling` hitting chilled zombie -> final damage matches exact single-pass formula (matches Almanac/inspect card, never squared).
2. **Boss 15% Cap & Wards**: Fire `UltimateSolarCannon` Entry Warcry + Relic DMG boost at `AdaptiveOverlordBoss` (P1/P2/P3) -> single hit never exceeds cap (`15% + cap bonus`), P2 Frostfire vs Freeze ward & P3 Iron-Ward stay accurate.
3. **Zero Infinite Loop**: Trigger Lv.5 Mentor Overflow with *Mentor's Scroll* + Entry Warcry AoE kill triggering *Blood Tribute* + *Combo Conduit* + `SunSurge` -> deterministic termination, exact single-grant bounty.
4. **Save `.v4` Tag 16 Roundtrip**: Save **mid-Relic Draft** with 2 active Relics + `ShadowPhantomRider` (`mMutantPhase=1`) + `SiegeDemolisher` (`mMutantAbilityTimer=200`) -> reload -> exact same 3 choices, zero HP double-scaling, zero replayed Warcry; load an M6 `.v4` save without Tag 16 -> loads cleanly with `relic_mask=0, draft_pending=0`.
5. **Almanac & Codex Visual Parity**: Open Almanac Mutants (`7` cards, no overlap/clipping at `800×600`, thumbnails centered) and in-match Codex (`7` mutants + active Relics/Bonds).
6. **`[R]` Hero Command Order**: Crown 2nd Hero, press `[R]` at `>=100 EN` -> fires 1× empowered Hero Ult per Hero (not 2× raw spam), triggers combo check cleanly, respects `mCommandOrderCooldown`.
7. **Adventure Pacing**: Play Adventure 1-2/1-4 -> 1st Relic Draft appears reliably around Wave 4 / Flag 1; Tier-2 Evolution reachable in 2-flag level via Warcry XP + Mentor Overflow + *Catalyst* Relic.
