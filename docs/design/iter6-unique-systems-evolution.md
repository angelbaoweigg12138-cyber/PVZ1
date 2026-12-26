<!--
Copyright (C) 2026 Zhou Qiankang <wszqkzqk@qq.com>
SPDX-License-Identifier: LGPL-3.0-or-later
-->

# Tri-Core Signature Loop Blueprint: Leveling · Tactical Skills · Hero Commanders (`GDD-EPIC-006B`)

| Metadata | Value |
| :--- | :--- |
| **Document ID** | `GDD-EPIC-006B` (Iteration #6 Companion — Unique Systems Evolution) |
| **Status** | Innovation Blueprint (Phase 1 Windows PC Design Lock; Touch-Ready for Phase 2 Mobile) |
| **Synergy Target** | Pairs directly with `iter6-multistage-fusion-tree.md` (`GDD-EPIC-006`, Tier-2 Ultimates `ID 14..21`) + M7 Wave Roguelike Cards + M8 Mutant Elites |
| **Codebase Baseline** | `src/Lawn/System/LevelingSystem.{h,cpp}`, `src/Lawn/Plant.cpp` (`L6725–L7076`, `L3738–L3777`), `src/Lawn/Board.cpp` (`L92–L106`, `L6641–L6667`, `L11706–L12150`), `src/Lawn/System/SaveGame.cpp` (`SAVE4_CHUNK_LEVELING = 21`) |
| **Guardrails** | Gated behind `Board::IsPlantLevelingActive()` (NOT `#ifdef PVZP_DO_FIX_BUGS`); 100% deterministic (`Sexy::Rand` / tick counters); zero hover-only UI; `.v4` backward-compatible via new TLV tags only (`15..17`, avoiding M6–M8 reserved tags `12..14`) |
| **Author** | `pvz-lead-gameplay` |

---

## 0. Why This Beats Both *PvZ Fusion* and *PvZ Hybrid*

| Mod Archetype | Core Thrill | Fatal Blind Spot | **PvZ-Portable Tri-Core Difference** |
| :--- | :--- | :--- | :--- |
| *PvZ Fusion (融合版)* | Recipe chaining (`A+B+C`) | Units are static once fused; zero player-level build branching, active skill combos, or commander control | Every plant is a **customizable build** (Lv.3/Lv.5 Talent Branches + Mastery Traits) fused into **Tier-2 Ultimates** |
| *PvZ Hybrid (杂交版)* | Novel hybrid cards | Fixed deck progression; passive auto-play once planted; weak tactical moment-to-moment skill expression | **Active Tactical Combo Engine** (`Q/W/E/R` reactions + `150` Overcharge) + **Manual Hero Command Orders** |
| **PvZ-Portable (Current)** | Has Lv.1–5, 4 skills, 2 Heroes, 13 fusions | Flat linear leveling, no skill synergy, energy caps/wastes at `100`, `[R]` dies at 2/2 Heroes, copy-paste `3×3` Hero aura, dumb auto-ult | **Closed Tri-Core Loop**: **Growth** unlocks Evolution & Talent Branches → **Actions & Combos** overcharge Skills → **Heroes** lead Domains & fire synchronized **Command Orders** with Tier-2 Ultimates! |

```mermaid
flowchart LR
    G["1. Leveling (Lv.1-5 & Mastery)\nTalent Branch A/B + XP Chains + Mentor"] -->|"Lv.3 unlocks Tier-2\n& excess XP feeds allies"| F["Multi-Stage Fusion\n(13 Tier-1 -> 8 Ultimates)"]
    G -->|"Lv-up burst + Mentor\n+ Branch procs"| S["2. Tactical Skills\n150 Overcharge + 6 Skill Combos"]
    F -->|"Evolution +25 EN &\nElemental hits generate EN"| S
    S -->|"Prime Window Reactions\n& Sun/XP Surge"| G
    S -->|"[R] Crown -> Command Order\n(never dead slot!)"| H["3. Hero Commanders\nRank I-III + 4 Domains + Resonance"]
    H -->|"Domain buffs, -15% Evo fee\n& Manual Dual-Ult Focus"| F
```

---

## 1. 升级模块 (Lv.1–5, Talent Branches, XP Combos & Mastery ★0–5)

### Current Bottlenecks Found in Code
- `PLANT_LEVEL_XP_THRESHOLDS = {0, 45, 155, 365, 705}` (`LevelingSystem.h:49`) grants fixed multipliers (`kPlantDamageMult`, `kPlantIntervalMult`, `kPlantMaxHealthMult`) and one hardcoded Lv.3/Lv.5 perk per archetype (`LevelingSystem.cpp:1743–1914`). Two Peashooters at Lv.5 play identically.
- Overflow XP after `Lv.5` (`705`) is discarded; flat `DAMAGE_PER_XP = 20` ignores smart play.
- Layer 2 Mastery (`★0..5`, `MASTERY_STAR_XP_THRESHOLDS = {0..4500}`) is only a flat `+6%/★` stat bump plus tiny starting XP (`{0,0,0,16,29,45}`).

### Concrete Evolutions

#### 1.1 Dual-Fork Talent Specialization (`Lv.3` & `Lv.5` — True Build Choices!)
Keep existing Lv.1–5 base scaling intact, and attach a **2-choice Talent Specialization** (`BranchA` / `BranchB`, default `Unchosen` → runs legacy baseline perk for zero friction if player ignores it!):
- **Archetype Branches (persisted as compact 2-bit-per-tier flags in `mTalentMask` `uint8_t`, inherited seamlessly across Tier-1 → Tier-2 Evolution!)**:

| Archetype Group | **Lv.3 Fork (`A` Tactical / `B` Power)** | **Lv.5 Fork (`A` Execution / `B` Ecosystem)** | Synergy w/ Tier-2 Ultimates (`ID 14..21`) |
| :--- | :--- | :--- | :--- |
| **Shooter / Frostfire** (`Pea`, `Chill`, `Frostfire`, `BlueGatling`, `FrostfireTri`) | **A — 碎冰穿透 (Precision)**: `+1` pierce vs chilled/frozen; `+15%` crit chance<br>**B — 压制连射 (Barrage)**: Every 3rd volley fires an extra mini-bolt (`55%` dmg) | **A — 极寒处决 (Shatter Exec)**: `+35%` dmg vs targets `<35%` HP & `+1` EN on crit kill<br>**B — 寒霜传导 (Relay)**: Killing a chilled enemy splashes `40%` chill (`90px`) | `BlueGatling` A+A = anti-horde piercer; B+B = permanent frost lock engine |
| **Artillery / Blast** (`Lobber`, `Cob`, `CherryPea`, `MagmaMelon`, `SolarCannon`) | **A — 聚能重炮 (Core)**: Direct hit `+30%`, splash `-10%`<br>**B — 震荡广域 (Blast)**: Splash radius `+25%` + `18px` knockback | **A — 余震灼烧 (Aftershock)**: Leaves `2.0s` hazard ring (`25/s`, zero-thaw)<br>**B — 战利回馈 (Salvage)**: Multikill (`≥3` hits) drops `COIN_SMALLSUN` & `+2` EN | `SolarCannon` Solar Path + B+B becomes eco-artillery; Siege Path + A+A deletes Gargantuars |
| **Fortress / Melee** (`DefenseTank`, `Chomper`, `MagnetNut`, `IronDevourer`) | **A — 棘甲反制 (Spite)**: Thorns `+60%` & apply `1.5s` micro-chill<br>**B — 圣盾壁垒 (Bulwark)**: `-18%` damage taken; heal `+2%` max HP on wave flag | **A — 震地崩击 (Tremor)**: Every `15%` HP lost triggers `120px` pushback wave<br>**B — 护阵庇佑 (Ward)**: `3×3` adjacent allies gain `-12%` DR (stacks w/ `SolarMagnetAegis`) | `IronDevourer` A+A = tire-breaking bruiser; `SolarMagnetAegis` B+B = immortal `3×3` bunker |
| **Producer / Shadow / Ground** (`Sun`, `Spray`, `Spike`, `BloodGloom`, `GlacialSpike`) | **A — 战备催化 (Catalyst)**: Generates **`+1` EN** per harvest / `3` hits<br>**B — 灵能生长 (Bloom)**: `-15%` action CD; `VampireFume`/`Spike` gain `+20%` range/shred | **A — 暗影汲取 (Harvest)**: Kills/pulses grant **`+20%` bonus XP** to lowest-Lv ally in `3×3`<br>**B — 过载共鸣 (Resonance)**: Grants `+10%` Mastery XP progress to match payout | Raises neighbor Tier-1s to **`Lv.3`** dramatically faster for multi-Ultimate rushes |

- **Zero-Interruption UX (PC + Touch)**: When a plant reaches `Lv.3` or `Lv.5`, it gains a crisp pulsing **`✦`** badge (NO modal pause popup mid-rush!). Clicking/tapping the plant opens **two compact pill cards** right beside the inspector card (`Left = A`, `Right = B`, `≥44px` tap height on mobile). Optional **"默认流派" (Auto-Pick)** toggle in Options lets casual players auto-assign `A` or `B` automatically. *Important*: Existing Tier-1/Tier-2 breakthrough bonuses remain the baseline when `mTalentMask == 0` so legacy saves and hands-off play stay strong!

#### 1.2 XP Combo Chains & Lv.5 Mentor Overflow
1. **Dynamic XP Combo Multiplier (`1.0× → 2.0×`, capped anti-snowball)**:
   - **Elemental Trigger (`+35%` XP)**: Damaging a zombie afflicted by Chill/Freeze/Butter/EMP with a matching plant (e.g., Frostfire shatter, Spike vs armor).
   - **Multi-Hit / Kill-Streak (`+20%` per stack, max `+40%`)**: Hitting `≥3` zombies in one volley/AoE or scoring a kill within `3.0s` of the plant's previous kill.
   - **Evolution Assist (`+25%` XP)**: Any Tier-1 fusion standing adjacent (`3×3`) to a Producer/Mentor gains accelerated growth toward its **`Lv.3` Evolution Gate**.
   - **Visual Pop**: Floating micro-tag `"×1.6"` (golden-cyan) beside big XP jumps — readable, zero clutter.
2. **Lv.5 Mentor Overflow (Zero Wasted XP!)**:
   - Once a plant hits **`Lv.5` (`705` XP)**, **50% of all future combat XP it earns** automatically streams to the **lowest-XP eligible non-Lv.5 ally within `3×3`** (prioritizing **Tier-1 Fusions below `Lv.3`**, then un-evolved combat plants!).
   - Also emits a subtle green-gold tether pulse (`LevelingVfx`, deterministic tick) so players *literally see* veterans training recruits to unlock Tier-2 Evolutions faster!

#### 1.3 Meaningful Mastery `★0..5` Unlockables (Beyond `+6%/★` Flat Stats!)
Keep `+6%/★` base scaling and `MASTERY_STARTING_XP` unchanged, and add **3 real build milestones** (zero `.v4` schema change — derived purely from existing `mSeedMasteryXp`!):

| Star Tier | Unlockable Trait | Concrete Gameplay Payoff |
| :---: | :--- | :--- |
| **`★1`** | **老练起手 (Veteran Readiness)** | First plant of this seed placed each wave starts with **`+15%` initial XP** & **`-10%` first-attack windup** (`mLaunchCounter` trim) |
| **`★3`** | **双修领悟 (Dual-Branch Mastery)** | **`Lv.3` Talent choice unlocks at `Lv.2` (`45` XP)** AND player can **free-swap** Talent Branch (`A ↔ B`) once per match via Inspector |
| **`★5`** | **传奇印记 (Signature Crown Perk)** | • Normal seeds: **`-15%` Fusion/Evolution Sun Surcharge** when used as host/catalyst + **1 free Lv.3/Lv.5 micro-perk bonus** (`+1` pierce / `+25%` splash / `+10%` heal)<br>• Instant Ash seeds: **`+15` Tactical EN** on multi-kill (`≥4`) instead of wasted XP<br>• Hero Discount: **Crowning a `★5` plant costs `50` EN instead of `65` EN**! |

---

## 2. 技能模块 (Dynamic Combos, 150 Overcharge, Action Energy & M7 Hooks)

### Current Bottlenecks Found in Code
- `MAX_TACTICAL_ENERGY = 100` (`LevelingSystem.h:218`): overflow energy from big waves, Evolutions (`+25`), or Boss kills (`+30`) is silently **lost** via `std::clamp(..., 0, 100)` (`Board.cpp:11710`).
- 4 static skills (`[Q]` SunSurge `30/15s`, `[W]` AbsoluteZero `45/22s`, `[E]` Overdrive `55/26s`, `[R]` CrownHero `65/30s`) act independently — no sequencing depth.
- `[R]` permanently disables (`已满2位`) once 2 Heroes exist (`Board.cpp:11827`).
- Energy generation ignores plant-role play (e.g., Tank soaking, Producer economy, Shatter crits).

### Concrete Evolutions

#### 2.1 Overcharge Reservoir (`0 → 100 Base | 100 → 150 OVERCHARGE`)
- Expand `MAX_TACTICAL_ENERGY` from `100` → **`150`** (`100` = base bar gold-cyan; **`101..150`** = **超载槽 Overcharge Wing**, pulsing incandescent violet-amber!).
- **Decay Rule (healthy tension)**: Above `100`, energy only decays gently (`-1 EN / 4.0s`) while *out of combat* (zero zombies on lawn) — mid-wave surplus is 100% preserved!
- **Overcharged Cast Rule**: When `mTacticalEnergy >= 125` (`mOverdrive` / skill cast consumes **`+25` Overcharge EN** automatically *if* player double-taps OR holds **Overcharge Toggle Pill** — simple 1-tap safe on mobile; default **Auto-Consume OFF on first tap? No: cleanest UX is a tiny pulsing `[⚡超载]` mini-cap above the Energy crystal, tapped to arm `mOverchargeArmed`, OR auto-triggering when `EN == 150` so capped energy is never wasted!**):
  - **`[Q+]` 超载阳爆 (Overcharged Sun Surge)**: Drops **5** suns (`+125`) + **`+45 XP`** all + **next Evolution/Fusion within `10s` gets `-100` Sun Surcharge**!
  - **`[W+]` 永冻裂变 (Overcharged Absolute Zero)**: **`160` dmg**, **`6.5s` freeze**, **`-2s` skill CD refund** per `5` zombies frozen + **shatters armor by `20%` (`+20%` dmg taken for `8s`)**!
  - **`[E+]` 极限超频 (Overcharged Overdrive)**: **`10s` duration**, **`+60%` attack speed**, crits deal **`2.1×`**, **all projectiles pierce `+1`**!
  - **`[R+]` 皇权号令 (Overcharged Crown/Command)**: Crowning starts Hero at **Rank II** immediately (or when 2/2 Heroes exist, **Command Order costs `0s` ult delay + `+50%` ult damage + triggers `2s` global slow**!).

#### 2.2 6-Pair Tactical Combo Reactions (`6.0s` Primer Window!)
Casting any skill sets `mLastSkillPrimed = skillId` and `mSkillPrimeTimer = 600` (`6.0s`). Casting a **different** skill before the timer expires **consumes the primer** and triggers a **Tactical Reaction** (refunds **`+8` EN**, pops bold reaction banner + dual-color VFX!):

| Primer → Follow-Up | Reaction Name (CN / EN) | Concrete Effect (Non-Gimmicky, High Clarity) | Best Moment to Use |
| :--- | :--- | :--- | :--- |
| **`[Q]` Sun → `[W]` Ice** | **霜露丰年 (Dewfrost Harvest)** | Every zombie hit by `AbsoluteZero` spawns XP shards (`+10 XP` to nearest ally, cap `12` hits) + `+2` extra small suns | Mid-wave push to mass-unlock **`Lv.3` Evolutions** |
| **`[W]` Ice → `[E]` Fury** | **碎冰狂潮 (Shatter Overdrive)** | During Overdrive, **all hits on chilled/frozen zombies deal `+35%` Shatter Bonus** & trigger `30px` frost splash | Melting **Flag Wave / Overlord** immediately after freeze |
| **`[Q]` Sun → `[E]` Fury** | **炽阳沸腾 (Solar Fever)** | Instant **reset of all Sun Producer timers** + Overdrive spawns `+1` `COIN_SMALLSUN` every `2.0s` per live Producer Hero/Fusion (cap `8`) | Greedy eco burst during Survival setup waves |
| **`[E]` Fury → `[R]` Command** | **战神号令 (Warlord Surge)** | Heroes immediately fire **double-damage synchronized Ultimates** + reduce active `[Q]/[W]` CDs by **`4.0s`** | Clutch base-save vs Red-Eye Gargantuar rush |
| **`[Q]` Sun → `[R]` Command** | **加冕恩典 (Ascension Grace)** | Instantly grants **`+100` Command XP** to all Heroes (`+1` Rank boost) + heals `3×3` around each Hero by **`+40%` HP** | Recovering a battered frontline Fortress Hero |
| **`[W]` Ice → `[R]` Command** | **极寒敕令 (Glacial Edict)** | Hero Command Order **shatters all frozen enemies below `20%` HP** (executes non-Bosses; deals **`450` execute dmg** to Overlords!) | Deleting dense armored packs frozen by `[W]` |

> **UI Clarity**: While `mSkillPrimeTimer > 0`, the 3 *other* skill medallions display a crisp tiny **glowing reaction tether dot** on their top-right corner matching the primed color, and hover/tap-hold shows the 3-word reaction tag (e.g., `→碎冰+35%`). On **Touch**, the prime window stays generously at **`6.0s`** so players comfortably chain two taps!

#### 2.3 Plant-Action Energy Economy (Every Archetype Contributes!)
Stop making kills the only active energy engine (capped at `+8 EN / 2.0s` per bucket to prevent infinite stall loops!):

| Gameplay Trigger | Energy Gain | Anti-Exploit Cap / Notes |
| :--- | :---: | :--- |
| Kill (normal / elite / Overlord) | `+3 / +8 / +30` | Keep existing (`TACTICAL_ENERGY_KILL/ELITE/BOSS`) |
| Plant Level-Up / Tier-1 Fusion / **Tier-2 Evolution** | `+10 / +15 / +25` | Keep existing + align with `GDD-EPIC-006` |
| **Elemental Shatter Proc** (Frostfire / Glacial hitting frozen) | `+1` | Max `+1 / 1.5s` per board |
| **Tank Absorb Milestone** (Nut/Shield/Devourer tanks `800` dmg) | `+3` | Rewards frontline brawling instead of kiting |
| **Sun Harvest Bonus** (every `100` sun produced by Plants) | `+2` | Max `+4 / 10s`; makes eco setups feel dynamic |
| **Metal Strip / Hypno Execute** (MagnetNut / BloodGloom) | `+2` | Rewards counter-play against Bucket/Football waves |
| **Clean Flag Wave Clear** (no Lawn Mower triggered) | **`+20`** | Big momentum reward setting up next Overcharge! |

#### 2.4 Wave Roguelike Modifier Hooks (M7 Seam Lock — Zero Rewrites Later!)
Expose a lightweight read-only `SkillModifierState` struct in `Board` (defaults to neutral `1.0f` / `0` flags in M6; M7 wave cards mutate it directly via `.v4` Tag `13`):
- `float mEnergyGainMult = 1.0f` · `float mSkillCooldownMult = 1.0f` · `int mComboWindowBonusCs = 0` · `int mEvoSunDiscountFromSunSurge = 0` (consumed on next Tier-2 Evolution) · `uint32_t mSkillCardFlags = 0` (e.g., *Card: "Ice Refunds 30% EN on Boss Hit"*, *Card: "Overdrive Extends +4s on Kill"*, *Card: "Crown Hero Freezes Lane"*).

---

## 3. 英雄模块 (True Commander / Lord Gameplay & Tier-2 Synergy)

### Current Bottlenecks Found in Code
- `Plant::PromoteToHero()` (`Plant.cpp:6764`) snaps plants straight to `Lv.5` with fixed `HERO_HP_MULT=2.0`, `HERO_DMG_MULT=1.5`, `HERO_SPD_INTERVAL_MULT=0.80`. Zero Hero progression afterward.
- `Plant::HasAlliedHeroAura()` (`Plant.cpp:6797`) gives **every Hero** the exact same `3×3` `+10 HP/s` + `0.833×` interval aura regardless of Role or Fusion.
- `mHeroUltTimer` (`Plant.cpp:3755–3776`) auto-fires `TriggerHeroUltimate()` whenever **any** enemy exists anywhere on the board (even at `x=800` right before a Gargantuar walks in!).
- Once `CountLiveHeroPlants() == MAX_HERO_PLANTS (2)`, `[R]` is completely dead!

### Concrete Evolutions

#### 3.1 Hero Command Rank (`Rank I → II → III`, Post-Crown Progression!)
Promoting a plant sets **`mHeroRank = 1`**, `mHeroCommandXp = 0` (retains `Lv.5`, `2.0×` HP, `1.5×` DMG). Heroes keep earning **Command XP** whenever *allies inside their `3×3` Domain* deal damage, kill zombies, absorb hits, produce sun, or evolve (`+1` Command XP per `150` domain dmg, `+10` per kill, `+50` per Tier-2 Evolution, `+80` per Overlord kill inside lane/board!):

| Hero Rank | Threshold (`mHeroCommandXp`) | Stat & Domain Upgrade | Visual / Crown Evolution |
| :---: | :---: | :--- | :--- |
| **`Rank I` (将领 / Captain)** | `0` | Base Hero (`2.0×` HP, `1.5×` DMG, `0.80×` int) + **Role/Lineage Domain (`3×3`)** | Classic Golden Crown (existing `DrawHeroCrown`) |
| **`Rank II` (统帅 / General)** | **`250`** | `2.3×` HP, `1.75×` DMG, **Domain expands to `3×3` + same-row (`±2` cols)**, Ult power **`+25%`**, Ult CD `12s → 10s` | **Winged Sovereign Crown** + glowing floor sigil ring |
| **`Rank III` (帝皇 / Sovereign)** | **`750`** | `2.65×` HP, **`2.0×` DMG**, **full-row + `3×3` Domain**, Ult power **`+50%`**, **triggers free mini-pulse every 2nd Command Order**, **immune to instant Gargantuar 1-shot** (caps slam at `1000` DMG!) | **Radiant Imperial Halo** + floating banner glyph |

- **Bonus Rule**: Crowning a **Tier-2 Ultimate Fusion** starts its Hero at **`mHeroCommandXp = 100`** (head start to Rank II) and unlocks its **Sovereign Lord Title** (`究极圣主`)!

#### 3.2 4 Role & Lineage-Specific Passive Domains (Replacing Generic Copy-Paste Aura!)
Every Hero radiates **ONE distinct Domain** inside its command zone (overlapping **different** Domains stack synergistically, encouraging diverse 2-Hero duos instead of crowning two identical shooters!):

| Domain (Mapped via `GetHeroDomainType(seed, fusion)`) | Passive Aura to Allies Inside Zone | Active Flavor When Paired w/ **Tier-2 Ultimates** |
| :--- | :--- | :--- |
| **1. 烈霜战域 (`Frostfire` — `Snow/BlueTorch/Frostflame/TwinFrost/BlueGatling/FrostfireTri/GlacialSpike`)** | `+18%` atk speed + **all allied projectiles gain `+20%` shatter vs chilled** + `10 HP/s` regen | **Permafrost Execution**: `GlacialSpike` + `BlueGatling` trigger instant **`+35%` Shatter Echo** on every 4th frozen hit! |
| **2. 炽阳炮域 (`Artillery` — `Pea/Melon/Cob/CherryPea/MagmaMelon/SolarCannon/FrostfireMelon`)** | `+15%` DMG + **`+15%` splash radius** + allied crits refund **`+1` EN** (`1.5s` ICD) | **Cluster Cascade**: `FrostfireMelon` / `SolarCannon` shells spawn a secondary **`50px` mini-shock** inside the domain! |
| **3. 圣盾铁域 (`Fortress` — `Nut/Chomper/Magnet/ArmorPea/IronChomper/MagnetNut/SolarMagnetAegis/IronDevourer`)** | **`-22%` damage taken** + `25 HP/s` regen + **`20/s` shared thorns** on frontline tiles | **Aegis Link**: Damage absorbed by `SolarMagnetAegis` / `IronDevourer` **heals allied backline Heroes & cuts their Ult CD by `0.2s` per `500` dmg!** |
| **4. 丰收灵域 (`Economy/Shadow` — `Sun/Marigold/Fume/SunPea/SunShield/VampireFume/BloodGloom`)** | **`+25%` XP gain** (massive Lv.3 accelerator!) + **`-15%` Tier-2 Evolution Sun Surcharge** + `+15%` faster action timer | **Ascension Forge**: Raising a Tier-1 inside this domain drops `+1` `COIN_SUN` on `Lv.3` and empowers `BloodGloom` hypno allies by **`+1` Level**! |

*(Exact `mHeroHeal` fallback remains generous so no Hero feels worse than legacy Iteration #3!)*

#### 3.3 Active `[R]` Transformation: `Crown Hero` → **`Command Order` (英雄统帅令)**
**Zero dead buttons, zero new bottom-bar slots!** `kSkillBarX=186, kSkillBarW=390` stays 100% collision-free with `CoinBank (≤183)` and `FlagMeter (≥580)`:
- While `CountLiveHeroPlants() < MAX_HERO_PLANTS (2)`: **`[R]` = `Crown Hero` (`65 EN / 30s CD`, or `50 EN` on `★5` Mastery)**.
- **The instant `CountLiveHeroPlants() == MAX_HERO_PLANTS (2)`**: **`[R]` morphs seamlessly into `[R] 统帅令 (Command Order)` (`25 EN / 8s CD`, golden-crimson icon)**:
  - **1-Tap / Press `[R]`**: Enters crisp **Focus Reticle** (`auto-locks` on **highest-threat Overlord / lane** on 2nd tap or press `[R]` twice — exact same ergonomic muscle memory as Crown Hero!).
  - **On Cast (Instant, Zero Wasted Cooldown!)**:
    1. **Focus Banner (`3.0s`)** planted on target `(col, row)`: all Heroes & `Lv.5` plants gain **`+20%` damage against targets within `160px`** of the banner.
    2. **Synchronized Dual-Ult**: Immediately fires **BOTH** live Heroes' **Signature Lord Ultimates** aimed directly at the Focus Banner lane/cluster (even overriding normal `mRow` for lobbed/wave ults so a Row-0 Hero helps save Row-4!).
    3. **Command XP Burst**: Grants **`+25` Command XP** to every executing Hero (drives `Rank I → II → III`!).
  - **Auto-Cast Toggle Pill** (tiny `⚡A` dot in the Hero Inspector Card, default `ON` for casual players):
    - `Auto = ON`: Legacy `12s` passive auto-ult still fires when ready, and `[R] Command Order` **instantly resets + empowers** both ults on demand (`+25%` dmg, aimed at Focus Banner).
    - `Auto = OFF` *(Pro Mode!)*: Heroes **hold** their charged Ultimate until player triggers `[R]` (zero wasted ults at `x=800`!), rewarding held ults with **`+35%` Manual Precision Bonus**!

#### 3.4 Hero × Tier-2 Ultimate Resonance Pairs (The "Whoa!" Synergy Matrix)
When **both** active Hero slots contain **complementary Domains** (or a Hero's Domain contains a Tier-2 Ultimate of a paired lineage), activate a **Dual-Lord Resonance** badge right on the Skill Bar top edge:

| Live Hero Duo / Hero + Tier-2 Pairing | Resonance Title (CN / EN) | Unique Board-Wide Effect (No Other PvZ Mod Has This!) |
| :--- | :--- | :--- |
| **`Frostfire` + `Artillery`** | **冰火陨劫 (Thermal Shatter)** | Every `SolarCannon`/`FrostfireMelon` blast hitting a **frozen** target triggers **Cryo-Shrapnel** (`+120` true-splash dmg, `90px`, never thaws!) |
| **`Fortress` + `Frostfire`** | **永冻铁幕 (Glacial Citadel)** | Zombies hitting a `Fortress` Hero's spikes/shield suffer **`-25%` extra slow & `+15%` brittle vuln**; `GlacialSpike` regenerates charges **2× faster** |
| **`Economy/Shadow` + `Artillery`** | **血阳圣祭 (Blood-Solar Tithe)** | Every `BloodGloom` hypnosis or `Producer` bonus sun refunds **`+3` EN** and cuts **next `[Q]/[E]` CD by `1.0s`** |
| **`Fortress` + `Economy/Shadow`** | **不朽圣殿 (Immortal Sanctuary)** | Frontline `Fortress` Hero heals `3×3` allies for `15%` of all `BloodGloom` siphon; **all Tier-1s in either Domain gain `+40%` XP** |
| **Dual `Same Domain`** *(e.g., 2× `Frostfire`)* | **纯血极意 (Lineage Purity)** | **`+25%` Domain potency & range**, trading away cross-resonance utility for raw mono-lineage dominance |

---

## 4. Compact Cross-Domain Contract Deltas (Minimal Blast Radius!)

### 4.1 New Data & Enum Additions (`src/Lawn/System/LevelingSystem.h`)
- **Zero `ConstEnums.h` edits**, **zero changes to existing `PlantFusionType` `1..21` or `ProjectileFusionEffect` `0..12`**.
- Add pure enums & structs:
  - `enum class PlantTalentBranch : uint8_t { None = 0, BranchA = 1, BranchB = 2 };` (packed in `uint8_t mTalentMask`: bits `0..1` = Lv.3 fork, bits `2..3` = Lv.5 fork, bit `4` = ★3 swap used).
  - `enum class HeroDomainType : uint8_t { Frostfire = 0, Artillery = 1, Fortress = 2, EconomyShadow = 3 };`
  - `enum class SkillReactionId : uint8_t { None = 0, DewfrostHarvest, ShatterOverdrive, SolarFever, WarlordSurge, AscensionGrace, GlacialEdict };`
  - `struct SkillModifierState { float mEnergyGainMult = 1.0f; float mSkillCooldownMult = 1.0f; int mComboWindowBonusCs = 0; int mEvoSunDiscount = 0; uint32_t mSkillCardFlags = 0; };`
- Constants:
  - `MAX_TACTICAL_ENERGY = 150` (base `100`, overcharge `101..150`, overcharge cast threshold `125`)
  - `SKILL_PRIME_WINDOW_CS = 600` (`6.0s`), `COMMAND_ORDER_COST = 25`, `COMMAND_ORDER_CD_CS = 800`, `COMMAND_BANNER_DURATION_CS = 300`
  - `HERO_RANK_XP_THRESHOLDS[3] = { 0, 250, 750 }`

### 4.2 `.v4` Persistence Contract (`SAVE4_CHUNK_LEVELING = 21`) — ZERO Conflict w/ M6–M8!
Existing Tags `1..11` stay **bit-for-bit untouched** (`12` = optional fusion sub-variant, `13` = M7 Run Modifiers, `14` = M8 Mutant Zombies per `GDD-EPIC-006`):
- **New Tag `15` (`LEVELING_FIELD_PLANT_TALENTS`)**: `5B/rec` (`u32 plantId`, `u8 talentMask`) — omitted when all masks are `0`.
- **New Tag `16` (`LEVELING_FIELD_HERO_RANKS`)**: `9B/rec` (`u32 plantId`, `u8 heroRank`, `u32 commandXp`) — omitted when no Heroes or all at `Rank 1 / 0 XP`.
- **New Tag `17` (`LEVELING_FIELD_SKILL_COMBO_STATE`)**: fixed `20B` (`u8 lastSkillPrimed`, `u8 overchargeArmed`, `u8 heroAutoUltEnabled`, `u8 pad`, `i32 primeTimer`, `i32 focusBannerTimer`, `i32 focusCol`, `i32 focusRow`) — omitted when default.
- Update `scripts/pvzp-v4-converter.py` in lockstep when implemented; older `.v4` saves default cleanly (`mTalentMask=0`, `mHeroRank=1`, `mAutoUlt=true`).

### 4.3 Downstream Owner Split (Conflict-Free!)
| Owner | Exact Scope |
| :--- | :--- |
| **`pvz-board-core`** | `MAX_TACTICAL_ENERGY = 150` + idle decay; `mLastSkillPrimed`/`mSkillPrimeTimer` & 6 reactions; `[R]` morph (`CrownHero` ↔ `CommandOrder` + Focus Banner + Resonance badge); `Overcharge` toggle pill & touch-safe hitboxes; `mSkillModState` seam |
| **`pvz-combat-plants`** | `mTalentMask` combat procs & Lv.5 Mentor Overflow (`50%` excess XP tether); ★1/★3/★5 Mastery traits; `mHeroRank`/`mHeroCommandXp` progression; 4 `HeroDomainType` auras; `TriggerHeroUltimate(targetCol, targetRow, theBonusMult)` manual targeting & Dual-Lord Resonance procs |
| **`pvz-combat-zombies`** | Armor brittle vuln (`+20%` dmg taken flag for `[W+]` Overcharged Zero) & shatter-execute (`<20%` HP for `GlacialEdict`) routed through clean existing helpers |
| **`pvz-animation-effects`** | Lv.5 Mentor XP tether line, Overcharge energy wing shimmer (`100..150`), Skill Reaction tether dots & banner flash, Rank II/III Crown variants, Focus Banner ground sigil, Resonance badge icon |
| **`pvz-save-demo`** | Append TLV Tags `15..17` in `SaveGame.cpp` + sync `scripts/pvzp-v4-converter.py`; verify `.dmo` v8 playback forces leveling/skills OFF |
| **`pvz-test-engineer`** | Deterministic unit & roundtrip suite (see Section 5) |

---

## 5. Phased Rollout & Acceptance Criteria

- **Phase 6B-1 (Lowest risk, biggest immediate "feel" leap — Ship First!)**:
  - `150` Overcharge Reservoir + **6 Tactical Skill Combos** + **`[R]` → `Command Order` transformation** (eliminates dead `[R]` slot & wasted `100` EN immediately!) + Plant-Action Energy caps.
- **Phase 6B-2 (Deep Build Craft & Hero Identity)**:
  - **Lv.3/Lv.5 Talent Branches (`A/B`)** + **XP Combo Chains** + **Lv.5 Mentor Overflow** + **★1/★3/★5 Mastery Unlockables** + **Hero Rank I–III & 4 Passive Domains** + **Dual-Lord Resonance** with `GDD-EPIC-006` Tier-2 Ultimates.
- **Verification Checklist**:
  1. Legacy `.v4` saves (`Tags 1..11` only) load identically; roundtrip with Tags `15..17` passes `pvzp-v4-converter.py`.
  2. All 6 skill combo pairs consume primer, refund `+8` EN, and fire exact reaction (no double-proc on same skill).
  3. Crowning 2/2 Heroes immediately flips `[R]` to `Command Order` (`25 EN / 8s CD`); casting fires BOTH Heroes' ultimates aimed at target lane; `Auto = OFF` holds ults cleanly with `+35%` bonus.
  4. `Lv.3` Talent Branch choice inherits cleanly into Tier-2 Ultimate Evolution (`mTalentMask` preserved across Host Promotion in `ExecutePlantEvolutionAt`!).
  5. `Lv.5` Mentor plant transfers 50% overflow XP strictly to lowest-XP eligible non-Lv.5 ally within `3×3` (prioritizing Tier-1 `< Lv.3`).
  6. Tank/Producer/Shatter energy triggers respect per-bucket anti-stall ICD caps; idle decay stops at `100` EN (never drains base energy).
  7. Touch ergonomics: all Talent `A/B` pills, Overcharge toggle, and `[R]` Command Order hitboxes `≥40–44px` logical height with zero hover-only actions inside `800×600` (`CoinBank <= 183`, `FlagMeter >= 580`).
