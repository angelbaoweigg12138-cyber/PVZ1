# PvZ-Portable v2.0 Master Balance Sheet (Single Source of Truth)

> **Status**: v2.0 Step 2A Draft — Pending `pvz-sim-playtester` Simulation Sign-Off (`tests/sim/v2_balance_sim.py`)  
> **Branch**: `v2-clean-remake`  
> **Engine Baseline**: `100 Hz` (`1 cs = 0.01 s`), Tile Width = `80 px`, Zombie Eat = `DAMAGE_PER_EAT = 4` / `4 ticks` = **`100 HP/s`**, Chill = `10s` (`CHILLED_SPEED_FACTOR = 0.40f` in `src/Lawn/Zombie.cpp:73`), Melon Splash = `floor(direct / 3)` (crowd cap `7 × direct`), Butter Vanilla = `4.0s` (`25%` chance).  
> **Authoritative Scope**: Replaces all scattered v1 multipliers. Do NOT edit `src/` until `pvz-sim-playtester` verifies all thresholds in Section 7.

---

## 0. Non-Negotiable Numerical Invariants

1. **Additive-Only Single Power Layer (Zero Multiplicative Inflation)**
   - v2.0 permanently strips Mastery Stars, Relics, Synergy Bonds, Spec Branches, Hero Plants, and Active Skills.
   - Only **Plant Level (`Lv.1–5`)** modifies plant combat stats, evaluated inside one formula:
     ```text
     effective_dmg      = round(base_dmg * dmg_mult[lv])
     effective_interval = max(10 cs, round(base_interval_cs * interval_mult[lv]))
     effective_hp       = round(base_hp * hp_mult[lv])
     ```
   - Peak pure-stat attacker DPS gain at `Lv.5`: **`1.41×`** (`1.20 / 0.85`). Including restrained `Lv.3` & `Lv.5` traits, peak effective DPS is strictly capped at **`≤ 1.48×`**.
   - Compare to **old Step 1** (`1.38 / 0.82 = 1.68×` hidden inflation) — v2.0 eliminates that bloat.
2. **Symmetrical Progression (Constant TTK Band)**
   - Zombie `Lv.5` EHP is **`1.46×` body / `1.45×` armor**, keeping same-level TTK ratio within **`0.95× – 1.08×`** from `Lv.1` through `Lv.5`.
3. **Zero Fake `% Max-HP` Single-Hit Caps**
   - Every instant (`Cherry Bomb`, `Jalapeno`, `Doom-shroom`, `Squash`, `Potato Mine`, `Tangle Kelp`) and `Cob Cannon` deals **full uncapped `1800` damage** (and all projectiles deal full uncapped damage). Late-game durability comes strictly from real HP pools, finite breakable armor, resistances counterable by plant types, and wave pacing.
4. **Strict 1-Recipe-1-Identity**
   - Every new fusion form has **exactly 1 canonical `(host + catalyst)` recipe**, 1 unique card icon, and 1 matching animated sprite.
   - **Cob Cannon (`SEED_COBCANNON`) is 100% vanilla locked** (cancelled per user directive — no fusion, no leveling).
5. **Slow, Earned Progression**
   - One shared XP threshold curve across all leveling-eligible plants: **`0 / 160 / 480 / 1100 / 2400`**.
   - Normal Adventure levels (`2.5–4.5 min`) reach **`Lv.2` (sometimes `Lv.3` on 3-flag stages)**; Survival Hard/Endless (`10–30+ min`) reach **`Lv.4–5`**.

---

## 1. Plant Leveling (`Lv.1–5`) — Unified XP & Role-Differentiated Curves

### 1.1 Shared XP Thresholds & Per-Role XP Earning

| Level | Cumulative XP | Step XP | Level-Up Self-Heal | Visual Badge |
| :---: | :---: | :---: | :---: | :--- |
| **Lv.1** | `0` | — | — | None (clean vanilla) |
| **Lv.2** | `160` | `160` | `+15%` max HP | Bronze `L2` |
| **Lv.3** | `480` | `320` | `+20%` max HP | Silver-Blue `L3` |
| **Lv.4** | `1100` | `620` | `+20%` max HP | Gold `L4` |
| **Lv.5** | `2400` | `1300` | `+25%` max HP | Violet-Gold `L5` |

| Role Category | XP Sources (Deterministic, Integer Accumulators) | Per-Plant Cap | Typical Time to Lv.2 / Lv.3 / Lv.5 |
| :--- | :--- | :---: | :--- |
| **Attackers (Shooters / Lobbers / Spray / Homing)** | `1 XP` per **`15`** actual HP/armor damage (`50%` weight for pierce/splash hits past the primary target; **`4 XP/s` cap applies ONLY to damage-tick XP**) + uncapped Kill Bonus **`5 × mZombieValue`** (`Imp` capped at `value = 2 → 10 XP`) | **`4 XP/s`** *(damage-tick only)* | `~1.5–3 min` / `~4–7 min` / `~10–18 min` |
| **Sun Producers** | **`+35 XP`** per natural sun drop (`Sunflower`, `Sun-shroom`); **`+22 XP`** per sun (`Twin Sunflower`, `44/cycle`) — *cycle drops bypass per-second cap*; `+1 XP / 20` bite dmg absorbed | **`3 XP/s`** *(bite dmg only)* | `~1.7–2.4 min` / `~5.2 min` / `~22–25 min` |
| **Defensive Walls** | `1 XP` per **`15`** damage absorbed + `+40 XP` pole/dolphin vault blocked + `+60 XP` Gargantuar smash survived (`Garlic`: **`+30 XP`** per zombie redirected) | **`4 XP/s`** | `~1.0–2.5 min` / `~3–6 min` / `~10–20 min` |
| **Close-Range / Traps / Support** | See per-plant rules in Section 1.5 | **`3–4 XP/s`** | `~1.5–3 min` / `~4–7 min` / `~12–22 min` |
| **Instant / One-Shot & Cob Cannon** | **None (locked Lv.1 — no leveling)** | — | — |

> **Upgrade Preservation**: Upgrading a plant (`Pea → Repeater`, `Repeater → Gatling`, `Melon → Winter Melon`, `Fume → Gloom`, `Wall-nut → Magnet`, `Spikeweed → Spikerock`, `Sunflower → Twin`, or v2.0 fusion) preserves the host's `mPlantXp` and `mPlantLevel` (`+20 XP` one-time bonus for standard vanilla upgrades; `0` free XP jumps to Lv.3/4/5).  
> **GameMode Gate**: Active in Adventure (except `1-5`, `1-10`, `2-10`, `3-10`, `4-10`, `5-10` conveyor/bowling), Survival (Normal/Hard/Endless), and standard Challenges. **OFF** in all Puzzle (`I, Zombie`, `Scary Potter`), `Wall-nut Bowling`, `Seeing Stars`, `Art Challenges`, `Beghouled`, `Slot Machine`, `Whack-a-Zombie`, `Zombiquarium`, `Zen Garden`, `Tree of Wisdom`, `Intro`, `Upsell`.

---

### 1.2 Role A — Attackers: Shooters, Lobbers, Piercing Spray & Homing

**Plants Covered (18 Vanilla + 5 Fusion)**:
- *Straight Shooters (12)*: `Peashooter`, `Snow Pea`, `Repeater`, `Threepeater`, `Gatling Pea`, `Split Pea`, `Starfruit`, `Cactus`, `Puff-shroom`, `Scaredy-shroom`, `Sea-shroom`, `Cattail` *(+ hidden `Leftpeater` mirrors `Repeater`)*
- *Lobbers (4 Vanilla + 2 Fusion)*: `Cabbage-pult`, `Kernel-pult`, `Melon-pult`, `Winter Melon`, **`卷玉双投`**, **`寒冰超级投手`**
- *Piercing Spray (2 Vanilla + 3 Fusion)*: `Fume-shroom`, `Gloom-shroom`, **`寒冰大喷菇`**, **`寒冰忧郁菇`**, **`黄油忧郁菇`**

| Level | Dmg Mult | Interval Mult | Atk Spd Gain | Raw DPS Mult (`Dmg/Int`) | HP Mult | Example: Peashooter (`20 / 1.50s / 300`) | Example: Winter Melon (`80 / 3.00s / 300`) |
| :---: | :---: | :---: | :---: | :---: | :---: | :--- | :--- |
| **Lv.1** | `1.00×` | `1.00×` | `+0.0%` | **`1.00×`** | `1.00×` | `20` / `1.50s` = `13.3 DPS` (`300 HP`) | `80` (`+26` spl) / `3.00s` = `26.7 DPS` (`300 HP`) |
| **Lv.2** | `1.05×` | `0.96×` | `+4.2%` | **`1.09×`** | `1.05×` | `21` / `1.44s` = `14.6 DPS` (`315 HP`) | `84` (`+28` spl) / `2.88s` = `29.2 DPS` (`315 HP`) |
| **Lv.3** | `1.10×` | `0.92×` | `+8.7%` | **`1.20×`** | `1.10×` | `22` / `1.38s` = `15.9 DPS` (`330 HP`) | `88` (`+29` spl) / `2.76s` = `31.9 DPS` (`330 HP`) |
| **Lv.4** | `1.15×` | `0.88×` | `+13.6%` | **`1.31×`** | `1.16×` | `23` / `1.32s` = `17.4 DPS` (`348 HP`) | `92` (`+30` spl) / `2.64s` = `34.8 DPS` (`348 HP`) |
| **Lv.5** | `1.20×` | `0.85×` | `+17.6%` | **`1.41×`** | `1.22×` | `24` / `1.28s` = `18.8 DPS` (`366 HP`) | `96` (`+32` spl) / `2.55s` = `37.6 DPS` (`366 HP`) |

> **Integer Exactness**: Every vanilla base damage (`20`, `40`, `80`) scales by `1.00 / 1.05 / 1.10 / 1.15 / 1.20` with **zero rounding loss** (`20→21→22→23→24`, `40→42→44→46→48`, `80→84→88→92→96`).

**Restrained Sub-Class `Lv.3` & `Lv.5` Traits** *(budget: `+3%–6%` conditional effective DPS max)*:

| Sub-Class (Members) | Lv.3 Trait (CN / EN) | Lv.5 Trait (CN / EN) |
| :--- | :--- | :--- |
| **Pea / Precision Shooters** (`Peashooter`, `Repeater`, `Threepeater`, `Gatling Pea`, `Split Pea`, `Puff-shroom`, `Scaredy-shroom`, `Sea-shroom`, `Starfruit`, `Cactus`, `Cattail`) | **精准破壳 / Armor Chip**: Every **6th** projectile fired deals **`+15%`** dmg (`+2.5%` avg DPS; e.g. `Pea` `22→25`). | **专注连射 / Focus Volley**: Every **3rd** consecutive hit on the same locked target (hits `3, 6, 9...`) adds **`+1`** flat dmg (`+1.4%` avg at Lv.5; `Cactus`/`Cattail`: **`+4`** vs Balloon/flying). Peak: `1.46×`. |
| **Chill Shooters** (`Snow Pea`) | **寒霜续航 / Deep Chill**: Chill duration extended `10s → 12s` (`mChilledCounter = 1200`). | **凛冬裂壳 / Brittle Snap**: Every **4th** hit on an already chilled zombie deals **`+20%`** dmg (`+5.0%` avg DPS vs chilled). Peak: `1.48×`. |
| **Direct Lobbers** (`Cabbage-pult`, `Kernel-pult`) | **稳投微调 / Steady Lob**: `Cabbage`: every **4th** throw deals **`+10%`** dmg (`48→53`, `2` boosted hits in `8` → exact `394` HP Basic kill at Lv.5!). `Kernel`: butter chance **`25% → 27%`** (`+1.6%` avg DPS; vanilla single-target duration). | **高弧破甲 / High-Arc Drop**: Shots deal bonus dmg to zombies with intact `mHelmHealth > 0` (`Cabbage`: **`+2%`**, peak `1.48×`; `Kernel`: **`+3%`**, peak `1.48×`). |
| **Melon Lobbers** (`Melon-pult`, `Winter Melon`) | **匀质溅射 / Wider Splash**: Splash fraction improves `33% → 38%` (still respects vanilla crowd cap `7 × direct`). | **重瓜余震 / Core Crack**: Direct center hit gains **`+4%`** bonus dmg vs `Gargantuar`/`Zomboni`/`Catapult` (`mBodyMaxHealth >= 850`; `Winter Melon` also extends chill `10s → 12s`). Peak: `1.47×`. |
| **Piercing Spray** (`Fume-shroom`, `Gloom-shroom`) | **雾幕加厚 / Dense Mist**: Deals **`+1`** flat dmg/tick vs shielded zombies (`ScreenDoor`/`Ladder`). | **余雾延长 / Lingering Fume**: `Fume-shroom` range **`4.0 → 4.5` tiles** (`+40 px`, peak `1.47×`); `Gloom-shroom` every **4th** volley adds **`+4%`** on the 4th finale tick (peak `1.47×` vs shielded). |

---

### 1.3 Role B — Sun Producers (`Sunflower`, `Twin Sunflower`, `Sun-shroom`)

> Focus strictly on **Sun Production Cadence** + modest **HP** (no attack damage stats).  
> Vanilla baseline: `mLaunchRate = 2500 cs` (`RandRangeInt(2350, 2500)` → avg **`24.25s`** per cycle).

| Level | Cycle Interval Mult | Avg Interval | HP Mult (`300` base) | `Sunflower` Yield (`sun/s`) | `Twin Sunflower` Yield (`sun/s`) | `Sun-shroom` Big Yield (`sun/s`) |
| :---: | :---: | :---: | :---: | :---: | :---: | :---: |
| **Lv.1** | `1.00×` | `24.25s` | `1.00×` (`300`) | `1.031` (`1.00×`) | `2.062` (`1.00×`) | `1.031` (`1.00×`) |
| **Lv.2** | `0.95×` | `23.04s` | `1.08×` (`324`) | `1.085` (`1.05×`) | `2.170` (`1.05×`) | `1.085` (`1.05×`) |
| **Lv.3** | `0.91×` | `22.07s` | `1.16×` (`348`) | **`1.269`** (`1.23×`) | **`2.492`** (`1.21×`) | **`1.269`** (`1.23×`) |
| **Lv.4** | `0.87×` | `21.10s` | `1.24×` (`372`) | `1.327` (`1.29×`) | `2.607` (`1.26×`) | `1.327` (`1.29×`) |
| **Lv.5** | `0.84×` | `20.37s` | `1.32×` (`396`) | **`1.411`** (`1.37×`) | **`2.761`** (`1.34×`) | **`1.411`** (`1.37×`) |

- **Lv.3 Trait — 耀斑余辉 / Solar Spark**:
  - `Sunflower` / `Sun-shroom`: Every **5th** natural production cycle drops **`1` bonus `COIN_SMALLSUN` (`+15` sun)**. (`Sun-shroom` also matures from Small → Big **`15%` faster**: `120s → 102s`).
  - `Twin Sunflower`: Every **5th** natural cycle drops **`1` bonus `COIN_SUN` (`+25` sun)**.
- **Lv.5 Trait — 光能丰沛 / Radiant Harvest**:
  - Bonus sun cadence tightens from every `5th` cycle to every **`4th`** cycle. **Hard economy check**: `Lv.5 / Lv.1` sun/s strictly **`≤ 1.37×`** (`< 1.40×` ceiling).

---

### 1.4 Role C — Defensive Walls (`Wall-nut`, `Tall-nut`, `Pumpkin`, `Garlic` + v2.0 Fusion **`阳光南瓜`**)

| Level | HP Mult | `Wall-nut` / `Pumpkin` (`4000`) | `Tall-nut` (`8000`) | `Garlic` (`400`) | Survival vs Same-Lv Single Zombie (`100→124 HP/s`) |
| :---: | :---: | :---: | :---: | :---: | :---: |
| **Lv.1** | `1.00×` | `4000` | `8000` | `400` | `40.0s` / `80.0s` |
| **Lv.2** | `1.12×` | `4480` | `8960` | `448` | `42.3s` / `84.5s` |
| **Lv.3** | `1.25×` | `5000` | `10000` | `500` | `44.6s` / `89.3s` |
| **Lv.4** | `1.40×` | `5600` | `11200` | `560` | `47.5s` / `94.9s` |
| **Lv.5** | `1.55×` | `6200` | `12400` | `620` | `50.0s` / `100.0s` |

- **Lv.3 Trait**:
  - `Wall-nut` / `Tall-nut` / `Pumpkin` — **硬壳反刺 / Shell Thorns**: Deals **`6 dmg/sec`** flat thorns damage to each zombie actively chewing it *(ticks strictly once per `100 cs` = `1.0s`, NOT per chew frame!)*.
  - `Garlic` — **辛辣眩晕 / Pungent Stumble**: Zombies forced to change lanes suffer `1.5s` minor slow (`0.75×` walk speed).
- **Lv.5 Trait**:
  - `Wall-nut` / `Tall-nut` / `Pumpkin` — **厚壁自愈 / Slow Repair**: Regenerates **`12 HP/s`** *(honest flat regen, ticks once per `100 cs`)* ONLY after **`5.0s` without taking chew/smash damage**. *(Zero `% max-HP` damage cap — Gargantuar still smashes normally!)*
  - `Garlic` — **蒜汁灼口 / Acrid Bite**: Redirected zombies take **`10` flat damage** upon bite.

---

### 1.5 Role D — Support, Control, Traps & Close-Range (11 Vanilla Plants)

| Plant (Sun / Base HP) | XP Earning Rule (`cap 3–4/s`) | `Lv.1 → Lv.2 → Lv.3 → Lv.4 → Lv.5` Stat Growth | Lv.3 Trait (CN / EN) | Lv.5 Trait (CN / EN) |
| :--- | :--- | :--- | :--- | :--- |
| **Chomper** (`150` / `300`) | `+80`/swallow, `+30`/Garg bite (`3/s`) | Chew `40.0→37.6→35.2→32.8→30.4s` (`×1.00/.94/.88/.82/.76`); HP `300→330→360→396→435`; Garg bite `40→44→48→52→58` | **强韧牙口 / Steel Jaw**: Gargantuar/vehicle bite **`+12`** flat dmg | **快速反刍 / Quick Gulp**: Swallowing Basic/Imp (`baseHP ≤ 300`) trims chew by **`20%`** (`30.4→24.3s`) |
| **Spikeweed** (`100` / `300`) | `1/15` dmg (`50%` multi) + `+120`/vehicle (`4/s`) | Dmg `20→21→22→23→24`; Int `×1.00/.96/.92/.88/.85` (`1.41×` DPS) | **倒刺破甲 / Armor Barb**: **`+1`** flat dmg vs armored/heavy (`mHelmHealth > 0` or `maxHP ≥ 1000`; peak `1.47×`) | **绊足荆棘 / Snag Thorn**: Hits apply `1.5s` minor slow (`0.80×` spd) if not already chilled |
| **Spikerock** (`+125` / `450`) | Same as Spikeweed (`4/s`) | Dmg `2×20→21→22→23→24`; Int `×1.00/.96/.92/.88/.85`; HP **`450 / 450 / 500 / 500 / 550`** (`9/9/10/10/11` Garg crushes at `-50 HP`) | **倒刺破甲 / Armor Barb**: Same **`+1`** flat dmg/tick vs armored/heavy (`1.47×`) | **再生棘刺 / Regrow Spine**: Restores **`+50 HP` (1 crush)** every `45s` out of crush combat (capped at max HP) |
| **Torchwood** (`175` / `300`) | `+2 XP`/pea ignited (`4/s`) | **HP only**: `300→336→375→420→465` (`×1.00/1.12/1.25/1.40/1.55`) — *NO bonus dmg mult to prevent double-scaling behind leveled shooters!* | **炽燃余烬 / Wide Ember**: Fireball splash `33% → 42%` (still obeys `maxSplash = direct`) | **烈焰护盾 / Flame Shell**: Zombies chewing Torchwood take **`12 dmg/s`** flat burn |
| **Magnet-shroom** (`100` / `300`) | `+60`/item stolen (`4/s`) | Recharge `15.0→14.1→13.2→12.5→11.7s` (`×1.00/.94/.88/.83/.78`); HP `300→324→348→372→396` | **强磁震荡 / Pull Shock**: Removing metal deals **`25`** flat dmg to that target | **磁力扩域 / Wide Field**: Pull radius **`+0.5` tile (`+40 px`)** |
| **Gold Magnet** (`+50` / `300`) | `+10`/coin swept (`3/s`) | Sweep CD `×1.00/.94/.88/.82/.76`; HP `300→396` | **加速汇金 / Quick Pull**: Coin travel speed `+20%` | **磁容量增 / Extra Slot**: Pulls up to **`6`** coins per sweep (from `5`) |
| **Marigold** (`50` / `300`) | `+45`/coin dropped (`3/s`) | Coin interval `×1.00/.95/.91/.87/.84`; HP `300→396` | **镀金花瓣 / Gilded**: Gold coin chance `10% → 16%` | **双辉偶滴 / Bonus Silver**: Every `6th` drop adds `1` Silver coin |
| **Umbrella Leaf** (`100` / `300`) | `+75`/deflect + `+10`/flag (`3/s`) | HP `300→336→375→420→465` (`×1.00/1.12/1.25/1.40/1.55`) | **弹性护伞 / Spring Heal**: Self-heals **`+15 HP`** per deflected Bungee/basketball | **回弹反击 / Bounce Shot**: Deflected basketball deals **`40`** flat dmg to a random zombie in range |
| **Plantern** (`25` / `300`) | `+10` per `10s` active (`1/s`) | HP `300→336→375→420→465` | **光辉延伸 / Bright Halo**: Fog reveal radius **`+0.5` tile** | **微光自愈 / Dew Mend**: Self-regen **`10 HP/s`** while fog exists |
| **Lily Pad** (`25` / `300`) | `+1` per `10s` carrying plant | **HP only**: `300→324→348→372→396` (`×1.00/1.08/1.16/1.24/1.32`) | **稳固根基 / Anchored**: **`+10%`** extra self HP regen (`5 HP/s` if damaged & alone) | **坚韧承托 / Sturdy Base**: Self takes **`-20%`** chew damage (no buff stacked onto passenger) |
| **Flower Pot** (`25` / `300`) | `+1` per `10s` carrying plant | **HP only**: `300→324→348→372→396` (`×1.00/1.08/1.16/1.24/1.32`) | **稳固根基 / Anchored**: `5 HP/s` self regen if damaged | **坚韧承托 / Sturdy Base**: Self takes **`-20%`** chew damage |

---

### 1.6 Role E — No In-Match Level Growth (13 Vanilla Plants, Cleanly Locked `Lv.1`)

- **Instant / One-Shot (11)**: `Cherry Bomb` (`1800` uncapped), `Jalapeno` (`1800` uncapped), `Squash` (`1800` uncapped), `Potato Mine` (`1800` uncapped), `Doom-shroom` (`1800` uncapped), `Tangle Kelp` (instant water grab), `Ice-shroom` (global freeze), `Blover` (global wind/fog), `Hypno-shroom` (hypnotize), `Grave Buster`, `Coffee Bean`.
- **Vanilla-Locked (1)**: **`Cob Cannon` (`SEED_COBCANNON`)** — *cancelled per user mandate, 100% vanilla (`1800` dmg uncapped, no levels, no fusion)*.
- **Special Copy (1)**: **`Imitater` (`SEED_IMITATER`)** — *always resolves to the copied plant's role, stats, and `Lv.1–5` curve.*

*(Total accounted: `12 + 4 + 2 + 3 + 4 + 11 + 11 + 1 + 1 = 49` = exact `NUM_ALMANAC_SEEDS`!)*

---

## 2. Symmetrical Zombie Leveling (`Lv.1–5`) — Zero Fake Damage Caps

### 2.1 Additive Stat Curve (`Lv.1–5`) vs. Plant Attacker Curve

| Zombie Level | Body HP Mult | Armor (Helm / Shield) Mult | Chew DPS Mult (`DAMAGE_PER_EAT`) | Walk Speed Mult | Same-Lv Attacker DPS Mult | **Raw TTK Ratio (`HP / DPS`)** |
| :---: | :---: | :---: | :---: | :---: | :---: | :---: |
| **Lv.1** | `1.00×` | `1.00×` | `1.00×` (`100 HP/s`) | `1.00×` | `1.00×` | **`1.00×`** |
| **Lv.2** | `1.10×` | `1.10×` | `1.06×` (`106 HP/s`) | `1.02×` | `1.09×` | **`1.01×`** |
| **Lv.3** | `1.22×` | `1.20×` | `1.12×` (`112 HP/s`) | `1.04×` | `1.20×` | **`1.02×`** |
| **Lv.4** | `1.35×` | `1.32×` | `1.18×` (`118 HP/s`) | `1.06×` | `1.31×` | **`1.03×`** |
| **Lv.5** | `1.46×` | `1.45×` | `1.24×` (`124 HP/s`) | `1.08×` | `1.41×` | **`1.04×`** *(~`0.99–1.02×` w/ plant traits)* |

**Real Effective HP Verification (Zero `% Max-HP` Caps!)**:

| Zombie | Base Body / Armor | **Lv.1 EHP** | **Lv.3 EHP** | **Lv.5 EHP** | Cherry Bomb (`1800` uncapped) vs Lv.5 |
| :--- | :--- | :---: | :---: | :---: | :--- |
| Basic / Flag / Ducky / Imp | `270 / 0` | `270` | `329` | **`394`** | **Lethal** (`1800` dmg) |
| Conehead | `270 / 370` | `640` | `773` | **`931`** | **Lethal** (`1800` dmg) |
| Buckethead / ScreenDoor | `270 / 1100` | `1370` | `1649` | **`1989`** | `189 HP` left (clean finish!) |
| Football | `270 / 1400` | `1670` | `2009` | **`2424`** | `624 HP` left |
| Balloon *(flying HP fixed at `20`!)* | `270 / 20 fly` | `290` | `349` | **`414`** | **Lethal** (1 Cactus spike still pops!) |
| Zomboni | `1350 / 0` | `1350` | `1647` | **`1971`** | `171 HP` left (1 Spikeweed still pops!) |
| Gargantuar | `3000 / 0` | `3000` | `3660` | **`4380`** | `41.1%` HP (`3` instants to kill, vs `2` at Lv.1) |
| Giga-Gargantuar (`Red-Eyed`) | `6000 / 0` | `6000` | `7320` | **`8760`** | `20.5%` HP (`5` instants to kill, vs `4` at Lv.1) |
| Dr. Zomboss (`5-10`) | `40000` *(locked Lv.1)* | `40000` | *(n/a)* | *(n/a)* | Locked Lv.1 in Adventure conveyor finale! |

> **Special Integrity Rules**:
> - `ZOMBIE_BALLOON`: `mFlyingHealth` stays fixed at **`20`** (1 Cactus/Cattail spike always pops it).
> - `ZOMBIE_BOSS`: Locked **`Lv.1`** (`40,000` HP) in Adventure `5-10` (conveyor plants cannot persist/level).
> - `ZOMBIE_IMP` (thrown by Gargantuar), `ZOMBIE_BACKUP_DANCER`, and `ZOMBIE_BOBSLED` followers **inherit** parent's level (`ZOMBIE_YETI` capped at `Lv.3`).
> - `ZOMBIE_IMP` in `I, Zombie` stays vanilla `70` HP.

---

### 2.2 Spawn Level Progression Rules (Transparent & Fair)

Deterministic roll `r ∈ [0, 99]` via engine RNG (`Sexy::Rand(100)` — preserves `.dmo` v8 determinism):

| Mode / Stage | Normal Waves (`Lv.1 / Lv.2 / Lv.3 / Lv.4 / Lv.5`) | Flag Waves (`Lv.1 / Lv.2 / Lv.3 / Lv.4 / Lv.5`) | Level Cap |
| :--- | :--- | :--- | :---: |
| **All Puzzle / Bowling / Art / Mini-game Exclusions / `1-5, 1-10, 2-10, 3-10, 4-10, 5-10`** | `100 / 0 / 0 / 0 / 0` | `100 / 0 / 0 / 0 / 0` | **Lv.1** |
| **Adventure World 1 (`1-1..1-9`)** | `100 / 0 / 0 / 0 / 0` | `100 / 0 / 0 / 0 / 0` | **Lv.1** |
| **Adventure `2-1..2-5`** | `100 / 0 / 0 / 0 / 0` | `75 / 25 / 0 / 0 / 0` | **Lv.2** |
| **Adventure `2-6..2-9`** | `85 / 15 / 0 / 0 / 0` | `65 / 35 / 0 / 0 / 0` | **Lv.2** |
| **Adventure `3-1..3-4`** | `80 / 20 / 0 / 0 / 0` | `60 / 40 / 0 / 0 / 0` | **Lv.2** |
| **Adventure `3-5..3-9`** | `65 / 35 / 0 / 0 / 0` | `30 / 60 / 10 / 0 / 0` *(Lv.3 preview only on `3-9`)* | **Lv.2 / 3** |
| **Adventure `4-1..4-4`** | `45 / 55 / 0 / 0 / 0` | `40 / 50 / 10 / 0 / 0` | **Lv.3** |
| **Adventure `4-5..4-9`** | `35 / 55 / 10 / 0 / 0` | `25 / 55 / 20 / 0 / 0` | **Lv.3** |
| **Adventure `5-1..5-4`** | `20 / 60 / 20 / 0 / 0` | `10 / 60 / 30 / 0 / 0` | **Lv.3** |
| **Adventure `5-5..5-9`** | `10 / 50 / 40 / 0 / 0` | `0 / 50 / 40 / 10 / 0` *(Lv.4 only on `5-8/5-9` final flag)* | **Lv.3 / 4** |
| **Survival Normal (Flags 1–5)** | F1–2: `70/30/0/0/0` · F3–4: `30/55/15/0/0` · F5: `10/50/35/5/0` | Shift `+10%` to highest unlocked tier | **Lv.4** |
| **Survival Hard (Flags 1–10)** | F1–2: `60/40/0/0/0` · F3–5: `10/55/35/0/0` · F6–8: `0/30/50/20/0` · F9–10: `0/15/45/35/5` | Shift `+10%` to highest unlocked tier | **Lv.5** |
| **Survival Endless (`F` = completed flag index)** | `F 0..1`: `60/40/0/0/0` · `F 2..4`: `5/50/45/0/0` · `F 5..9`: `0/25/50/25/0` · `F 10..19`: `0/0/30/50/20` · `F 20..39`: `0/0/15/40/45` · `F 40+`: `0/0/0/25/75` | Flag leaders guaranteed top unlocked tier (hard cap **`Lv.5`**!) | **Lv.5** |

---

### 2.3 Archetype-Specific `Lv.3` & `Lv.5` Traits (All 26 Almanac Zombies + Giga-Garg)

| Archetype Family (Members) | Lv.3 Trait (CN / EN) | Lv.5 Trait (CN / EN) | Primary Counter-Play |
| :--- | :--- | :--- | :--- |
| **Standard Walkers** (`Normal`, `Flag`, `Ducky Tube`, `Backup Dancer`, `Imp`, `Snorkel`, `Yeti`) | **耐寒步行 / Chill Grit**: Chill slow slightly softer (`0.40× → 0.45×` spd). *Flag*: zombies within `1` tile gain `+6%` spd while flag stands. | **顽强啃噬 / Last Bite**: Losing arm (`<50%` body HP) triggers one-time `1.5s` `+10%` chew haste. | Any attacker / splash / chill refresh |
| **Armored** (`Conehead`, `Buckethead`, `Screen Door`, `Football`) | **加固护甲 / Reinforced Plate**: While helm/shield intact, **`-8%`** dmg taken from non-piercing direct hits. | **破甲狂奔 / Shell Break**: On helm/shield break, `1.5s` `+12%` lunge. *Screen Door*: `-15%` splash bleed onto body until broken. | `Magnet-shroom`, `Fume/Gloom`, `Melon/Lobbers`, Instants |
| **Sprinters & Vehicles** (`Pole Vaulter`, `Newspaper`, `Zomboni`, `Bobsled`, `Dolphin Rider`, `Pogo`) | **蓄势冲锋 / Sprint Surge**: *Pole/Dolphin/Pogo*: `+10%` vault/jump speed. *Newspaper*: enraged walk `+8%`. *Zomboni/Bobsled*: ice trail `+5s`. | **惯性突破 / Momentum**: *Vehicle*: chill slow `0.40× → 0.48×`. *Pole/Dolphin*: first `2` bites after vault deal `1.15×` dmg. *Newspaper*: `1.0s` CC immunity when paper rips (full dmg still applies!). | `Tall-nut`, `Spikeweed/Spikerock`, `Magnet-shroom` (Pogo), `Butter` |
| **Disruptors** (`Balloon`, `Digger`, `Bungee`, `Jack-in-the-Box`, `Ladder`, `Catapult`, `Dancing`) | **战术突袭 / Tactical Edge**: *Balloon*: `+8%` flight spd. *Digger*: `+10%` tunnel spd. *Bungee*: `-10%` grab time. *Jack*: `+10%` radius (`99 px`). *Ladder*: `+8%` carry spd. *Catapult*: `+10%` fire rate. *Dancing*: `-15%` summon CD. | **干扰强化 / Disruption+**: *Balloon*: `+10%` drop surge `1.5s`. *Digger*: `+20%` chew `3s` after surfacing. *Bungee*: `-10%` dmg taken while descending. *Jack*: at `<25%` HP gives `0.8s` audible wind-up telegraph before pop. *Ladder*: climbing zombies `+6%` brief haste. *Catapult*: `+2` basketballs. *Dancing*: Backups match level `+10%` HP. | `Cactus/Blover`, `Split Pea/Gloom`, `Umbrella Leaf`, `Magnet-shroom`, `Butter/Freeze` |
| **Heavies** (`Gargantuar`, `Red-Eyed / Giga-Gargantuar`) | **沉重铁锤 / Heavy Slam**: Slam wind-up `10%` faster (`Spikerock` still tanks **`9/10/11` hits** per Lv!). Throws Imp at `50%` HP. | **巨尸狂怒 / Enrage**: Below `35%` body HP, gains **`+10%`** walk & swing speed (subtle crimson outline). **ZERO `% max-HP` dmg cap!** | Instants, `Winter/Tri-Frost`, `Butter Gloom`, `Spikerock` |
| **Boss** (`Dr. Zomboss`) | *(Adventure `5-10` locked Lv.1)* | *(Reserved custom raid: real HP `1.46×`, `+8%` phase cadence, zero fake caps)* | Conveyor Jalapeno / Ice-shroom counter |

### 2.4 Zombie Visual Readability Rule
- **Lv.1**: Zero badge (pure vanilla silhouette).
- **Lv.2–5**: Compact `L2 / L3 / L4 / L5` micro-pill (`10–12px` height, bronze / silver-blue / gold / crimson-magenta matching `GetLevelBadgeColor`) centered slightly above `mZombieRect.mY` — no permanent HP bar clutter unless hovered or damaged.
- **Hover Tooltip**: Respects `Hover Level Info` toggle (`铁桶僵尸 L3 · 血+22% 护+20% 咬+12%`, `Lv.3: 加固护甲`).

---

## 3. Six New Clean-Room Fusion Plants (7 Entries, Strict 1-Recipe-1-Identity, ZERO Cob Cannon)

> **Unified CC Anti-Stunlock Fields on `Zombie`** *(shared across ALL new fusions — prevents cross-plant infinite lockdown!)*:
> - **Critical Timer Rule**: Both `mFrostFreezeImmuneTimer` and `mButterStunImmuneTimer` **start counting down ONLY AFTER the freeze / stun ends** (equivalently, if ticked from impact in C++, initialize to **`duration + immune_after`**, e.g. `Ice Fume` `250 + 600 = 850 cs`, `Ice Gloom` `350 + 700 = 1050 cs`, `Butter Gloom` normal `250 + 350 = 600 cs`, heavy `150 + 550 = 700 cs`). Never allow immunity to overlap stun duration!
> - `mFrostBuildup` (`0..100`): resets to `0` on Freeze trigger.
> - `mFrostFreezeImmuneTimer` (cs): while `> 0`, zombie can still be **chilled** (`0.40×` spd), but **cannot gain `mFrostBuildup` or be re-frozen** by frost stacks. *(Does NOT block manual Ice-shroom.)*
> - `mButterStunImmuneTimer` (cs): while `> 0`, fusion butter splashes still deal bonus dmg, but **cannot re-stun**. Normal/Armored: `3.5s` immune after `2.5s` stun (`max 41.7%` uptime). `Gargantuar`/`Giga-Gargantuar`/`Zomboni`: stun scaled to `1.5s`, immune **`5.5s`** after stun (`max 21.4%` uptime). *(Vanilla single-target Kernel-pult retains classic behavior.)*

### 3.1 Master Fusion Comparison Table

| # | Fusion Name (CN / EN) | Canonical Exact Recipe (`host + catalyst`) | Card Cost / Surcharge (**Total Sun**) | Range / Target | Base Attack & Interval (**Lv.1 DPS**) | `DPS/Sun` (vs Vanilla) |
| :-: | :--- | :--- | :---: | :--- | :--- | :---: |
| **①** | **寒冰大喷菇 / Ice Fume-shroom** | `大喷菇 (host) + 寒冰菇 (catalyst)` | `75 / 0` (**`150`**) | `5` tiles ahead (`5.5` at Lv.5), pierces shields | `30` / `1.50s` (**`20.0 DPS`**) + Chill `10s` + `+10` Frost (`10` hits → `2.5s` freeze, `6s` imm after) | `0.133` *(vs combined `0.089` → `1.500×`; 5-tile range)* |
| **②** | **寒冰忧郁菇（冰曾）/ Ice Gloom-shroom** | `忧郁菇 (host) + 寒冰菇 (catalyst)` *(NO alt recipe!)* | `75 / 0` (**`300`**) | `3×3` AoE, pierces shields | `4×30` / `2.00s` (**`60.0 DPS`**) + Chill `10s` + `+5` Frost/tick (`20`/volley → `3.5s` freeze, `7s` imm after) | `0.200` *(`1.500×` vs combined `40/300`)* |
| **③** | **黄油忧郁菇（黄油曾）/ Butter Gloom-shroom** | `忧郁菇 (host) + 玉米投手 (catalyst)` | `100 / 0` (**`325`**) | `3×3` AoE, pierces shields | `4×30` / `2.00s` + every `3rd` volley butter `+30` (**`65.0 DPS`**) + 8-way kernel/butter `30/60` + `2.5s` stun (`1.5s` Garg, DR imm) | `0.200` *(`1.345×` vs combined `48.3/325`)* |
| **④A** | **卷玉双投 / Cab-Corn Pult** *(Step 1 intermediate)* | `卷心菜投手 (host) + 玉米投手 (catalyst)` | `100 / 0` (**`200`**) | Full lane lob, bypasses shields | `Cabbage 40` + `Kernel 20 / Butter 40@25%` / `2.90s` (**`22.4 DPS`**) | `0.112` *(exact sum + `3%` comp)* |
| **④B** | **超级投手 / Super Pult** *(Step 2 intermediate)* | `卷玉双投 (host) + 西瓜投手 (catalyst)` | `300 / 0` (**`500`**) | Full lane lob, 1→3 impact split (`2.5` tiles), bypasses shields | **Mother `超级瓜弹` `80` (spl `26`)** → splits into **小西瓜 `32` (spl `12`) + 卷心菜 `44` + 玉米/黄油 `28`/`48@25%` (`2.5s` stun, DR)** / `2.90s` (**`65.2 DPS`**) | `0.130` *(`1.348×` vs combined `48.3/500`)* |
| **④C** | **寒冰超级投手 / Tri-Frost Pult** *(Step 3 final)* | `超级投手 (host) + 冰西瓜投手 (catalyst)` | `200 / 0` (**`700`**) | Full lane lob, 1→3 impact split (`2.5` tiles), bypasses shields | **Mother `寒冰超级瓜弹` `120` (spl `40`, Chill `10s`, `+15` Frost)** → splits into **小冰瓜 `48` (spl `20`, Chill) + 寒冰卷心菜 `64` + 寒冰玉米/黄油 `40`/`72@25%` (`2.5s` stun, DR)** / `2.90s` (**`96.6 DPS`** + spl) | `0.138` direct *(`1.998×` of 3-plant sum `48.33` + spl)* |
| **⑤** | **阳光南瓜 / Sun Pumpkin** | `南瓜头 (host) + 向日葵 (catalyst)` | `50 / 0` (**`175`**) | Protective shell (carries inner plant, `7.5s` catalyst CD) | `4000` HP wall + `25 Sun / 24.0s` + `+10 HP/s` passive regen + `+200` self / `+100` inner heal per drop | `— (defense/eco)` *(sustain `18.3→32.8 HP/s` << `100→124 HP/s` chew)* |

> **Upgrade/Planting Rules for Engineers (Step 5)**:
> - Dropping `SEED_ICESHROOM` onto `大喷菇` or `忧郁菇` **intercepts detonation** and fuses directly (inherits host's awake/asleep state by day; Coffee Bean wakes normally).
> - **3-Step Melon Evolution Chain**: `卷心菜 + 玉米 → 卷玉双投 (200)` → `+ 西瓜投手 → 超级投手 (500, 0 surcharge)` → `+ 冰西瓜投手 → 寒冰超级投手 (700, 0 surcharge)`!
> - **Super Pult (`FUSION_V2_SUPER_PULT = 46`)**: Assets `v2_sprite_super_pult.png`, `v2_card_super_pult.png`, `parts/proj_super_mother.png`, `parts/super_pult/{husk_base,cup_back,proj_melon,cup_front,arm,body,blink1,blink2,eyebrows}.png`. Lobs one giant green super melon (`80`, spl `26`) shattering into 3 bouncing sub-shots (`32` mini melon spl `12`, `44` cabbage, `28` kernel / `48` butter `DR`).
> - **Tri-Frost Pult (`FUSION_V2_TRIFROST_PULT = 44`)**: Lobs **ONE giant spinning icy-blue `寒冰超级瓜弹` (`Bullet_superMelon`, `120`, spl `40` — aligned to Fusion 4.2)** that **shatters on impact** into **3 bouncing icy sub-projectiles** arcing upward to land on the target / nearby zombies within `2.5` tiles (`Bullet_winterMelon` mini `48` spl `20`, `Bullet_cabbage_ice` `64`, and `Bullet_butter_ice` `72` on butter roll / icy kernel `40` otherwise). Mini-melon applies Chill only (NO double Frost stack; only the Mother hit adds `+15` / Lv.3+ `+25` Frost). Butter routes through `TryApplyButterStun` (post-stun immunity DR: `2.5s` + `3.5s` normal / `1.5s` + `5.5s` Garg & Zomboni).
> - Supports `Lily Pad` and `Flower Pot` cleanly.

### 3.2 Detailed `Lv.1–5` Scaling & Traits for All 7 New Fusion Entries

| Plant (Base HP) | Lv.1 | Lv.2 | Lv.3 | Lv.4 | Lv.5 | Lv.3 Trait (CN / EN) | Lv.5 Trait (CN / EN) |
| :--- | :--- | :--- | :--- | :--- | :--- | :--- | :--- |
| **寒冰大喷菇** (`300`) | `30` / `1.50s` (`20.0`) | `32` / `1.44s` (`22.2`) | `33` / `1.38s` (`23.9`) | `35` / `1.32s` (`26.5`) | `36` / `1.28s` (`28.1`, `1.41×`) | **霜雾渗透 / Frost Seep**: `+2` Frost/hit (`10 → 12`, freezes in `9` hits) | **极寒穿透 / Deep Mist**: Range `5.0 → 5.5` tiles & Chill `10s → 12s` |
| **寒冰忧郁菇** (`300`) | `30×4` / `2.00s` (`60.0`) | `32×4` / `1.92s` (`66.7`) | `33×4` / `1.84s` (`71.7`) | `35×4` / `1.76s` (`79.5`) | `36×4` / `1.70s` (`84.7`, `1.41×`) | **寒雾扩域 / Frost Haze**: `+1` Frost/tick (`5 → 6`, `24`/volley → ~`8.9s` freeze) | **碎冰余威 / Shatter**: `+15%` dmg vs **Frozen** zombies (peak `1.45×` solo) |
| **黄油忧郁菇** (`300`) | `30×4` / `2.00s` + B`30` (`65.0`) | `32×4` / `1.92s` + B`32` (`72.2`) | `33×4` / `1.84s` + B`33` (`77.7`) | `35×4` / `1.76s` + B`35` (`86.2`) | `36×4` / `1.70s` + B`36` (`91.8`, `1.41×`) | **黄油泼溅 / Full Coat**: Every 3rd volley coats **ALL** in `3×3` (up from nearest `3`) + 8-way `30/60` | **粘稠焦香 / Sticky Heat**: `+12%` mist dmg vs **Buttered** zombies |
| **卷玉双投** (`300`) | `40+25` / `2.90s` (`22.4`) | `42+26.3` / `2.78s` (`24.6`) | `44+28.2` / `2.67s` (`27.0`) | `46+29.4` / `2.55s` (`29.6`) | `48+30.7` / `2.47s` (`31.9`, `1.42×`) | **连抛稳控 / Steady Butter**: Butter chance `25% → 28%` | **双倍蔬果 / Extra Kernel**: Every `8th` volley fires `1` bonus non-butter Kernel (`20→24`, `+3.8%` avg; peak `1.48×`) |
| **超级投手** (`340`) | `80+32+44+33.0` / `2.90s` (`65.2`, spl `26+12`) | `84+34+46+34.3` / `2.78s` (`71.3`, spl `27+13`) | `88+35+48+37.6` / `2.67s` (`78.1`, spl `29+13`) | `92+37+51+38.9` / `2.55s` (`85.8`, spl `30+14`) | `96+38+53+41.2` / `2.47s` (`92.4`, spl `31+14`, `1.42×`) | **重磅黄油 / Heavy Butter**: Split butter chance `25% → 30%` | **丰收余震 / Harvest Splash**: Every `4th` volley adds **`16`** mini splash on `卷心菜` (AoE only) |
| **寒冰超级投手** (`360`) | `120+48+64+48.0` / `2.90s` (`96.6`, spl `40+20`) | `126+50+67+50.5` / `2.78s` (`105.6`, spl `42+21`) | `132+53+70+54.5` / `2.67s` (`115.9`, spl `44+22`) | `138+55+74+57.1` / `2.55s` (`127.1`, spl `46+23`) | `144+58+77+59.4` / `2.47s` (`137.0`, spl `48+24`, `1.42×`) | **极霜弹幕 / Frost Barrage**: Mother melon Frost `+15 → +25` (`4` volleys to freeze) & Butter `25% → 30%` | **冰蓝齐射 / Frost Cascade**: Every `4th` volley adds **`24`** mini frost splash on `寒冰卷心菜` (AoE only) |
| **阳光南瓜** (`4000`) | `4000 HP`, `25 / 24.0s`, `+10 HP/s`, drop `+200` self / `+100` inner | `4480 HP`, `25 / 22.8s`, `+10 HP/s`, drop `+200/+100` | `5000 HP`, `25 / 21.8s`, `+10 HP/s`, drop `+300/+150`, thorns `6/s` | `5600 HP`, `25 / 20.9s`, `+10 HP/s`, drop `+300/+150`, thorns `6/s` | `6200 HP`, `25 / 20.2s` (`+25` every 3rd), `+18 HP/s`, drop `+300/+150`, thorns `6/s` | **暖阳反刺 / Sunburst Mend**: drop self-heal `200→300` (inner `100→150`) + `6 dmg/s` chew thorns | **耀金庇护 / Solar Bulwark**: passive regen `10→18 HP/s` + every 3rd Sun drop spawns extra `+25` Sun |

> **Sun Pumpkin (`FUSION_V2_SUN_PUMPKIN = 45`) Anti-Immortality & Economy Proof**:
> - **Assets**: `assets/fusions/v2_sprite_sun_pumpkin.png`, `assets/fusions/v2_card_sun_pumpkin.png`, `assets/fusions/parts/sun_pumpkin/{back,front_1,front_2,front_3}.png` (`7.5s` Sunflower catalyst CD, `0` surcharge).
> - **Lv.1 sustain**: `10 HP/s + 200 HP / 24.0s = 18.3 HP/s` << `100 HP/s` Lv.1 single-zombie chew (`net 81.7 HP/s` taken → breaks in `49.0s`).
> - **Lv.5 sustain**: `18 HP/s + 300 HP / 20.2s = 32.8 HP/s` *(exact `20.16s`: `32.9 HP/s`)* << `124 HP/s` Lv.5 single-zombie chew (`net 91.1 HP/s` taken → breaks in `68.0s`; zero `% max-HP` caps — Gargantuar still smashes normally!).
> - **Sun economy**: `1.042 sun/s` (`Lv.1`) → `1.653 sun/s` (`Lv.5` w/ extra `+25` every 3rd drop) = `0.0094 sun/s per Sun` (strictly bounded below `Sunflower` `0.0282` and `Twin Sunflower` `0.0138`).

---

## 4. Global Battlefield Tool: `铁梯` (Metal Ladder Tool — Next to Shovel)

| Parameter | Canonical Value | Rationale |
| :--- | :--- | :--- |
| **HUD Slot** | Directly beside **Shovel** slot (`≥ 56×56` logical touch target) | Mobile + PC parity, zero overlap with seed bank |
| **Hotkey** | **`T`** (toggle on/off; `Esc` / right-click / re-tap cancels) | Leaves `1–8` for seeds & Shovel unchanged |
| **Sun Cost** | **`50` Sun** | Matches `Wall-nut` — tactical Endless investment, prevents early zero-cost spam |
| **Cooldown** | **`15.0s` (`1500 cs`)** | Vertical cooldown curtain like seed packets; persisted in `.v4` save TLV |
| **Valid Targets** | Tile containing **`Pumpkin`**, **`Wall-nut`**, or **`Tall-nut`** with NO existing `GRIDITEM_LADDER` | Supports land, `Lily Pad`, and `Flower Pot` |
| **Engine Hook** | Calls native `Board::AddALadder(col, row)` | 100% authentic PvZ1 climbing behavior (protects forward Pumpkin from nibbling Imps/Gargs!) |
| **Existing Ladder Click** | Shows red blocked X (`已有梯子`) — **does NOT charge 50 Sun** | Prevents accidental waste |
| **Shovel Interaction** | **Shovel removes `GRIDITEM_LADDER` FIRST** before digging up Pumpkin/Nut (0 Sun refund) | Protects high-level `Lv.4–5` Pumpkin/Tall-nut walls |
| **Magnet-shroom Caveat** | Friendly `Magnet-shroom` still pulls placed ladders (vanilla PvZ1 rule) — **explicitly documented in tooltip/Almanac!** | Honest vanilla fidelity |
| **Mode Availability** | Same as `IsPlantLevelingAllowedInGameMode(mode)` (OFF in Puzzle, Bowling, Art, Zen, Zombiquarium, Beghouled, Upsell, Intro) | Keeps challenge/puzzle stages unbroken |

---

## 5. Plant Almanac & Zombie Almanac Documentation Contract

All entries inside `AlmanacDialog` MUST be formatted **dynamically from the single C++ master table** (never hardcoded duplicated numbers in UI `.cpp`). Must fit cleanly without colliding with the live plant/zombie preview (`x=578`/`559`) or clipping on CN/EN fonts (compact multi-line box / scroll-safe).

### 5.1 Plant Almanac Structured Template (All 49 Vanilla + 7 Fusion Entries)

```text
[CN]
定位：{RoleLabel} | 费用：{Sun}阳光 | 冷却：{Recharge}秒 | 基础血量：{BaseHP}
Lv.1→5：{PrimaryStatSeries} | 生命：{Hp1}→{Hp5}
★ Lv.3【{Trait3Name}】：{Trait3Desc}
★ Lv.5【{Trait5Name}】：{Trait5Desc}
{OptionalFusionLine: 融合配方：{Host}（本体）+ {Catalyst}（催化） | 总造价：{TotalSun}阳光（附加{Surcharge}）}
{OptionalLockLine: 成长说明：一次性植物 / 原版保持（无局内等级成长）}
```

**Sample (`Peashooter`)**:
- `定位：输出·直线射手 | 费用：100阳光 | 冷却：7.5秒 | 基础血量：300`
- `Lv.1→5：伤害 20→21→22→23→24 | 间隔 1.50→1.44→1.38→1.32→1.28s | 生命 300→366`
- `★ Lv.3【精准破壳】：每第6发伤害+15%`
- `★ Lv.5【专注连射】：连续命中同目标第3/6/9…发额外+1伤害`

**Sample (`寒冰超级投手`)**:
- `定位：输出·复合寒冰超级投手 | 费用：700总造价 | 冷却：50.0秒 | 基础血量：360`
- `攻击：发射寒冰超级瓜弹(120→144/溅40→48)，命中分裂小冰瓜(48→58/溅20→24)+冰卷心菜(64→77)+冰玉米/黄油(40/72→48/86) | 间隔 2.90→2.47s | 生命 360→439`
- `★ Lv.3【极霜弹幕】：母瓜霜值15→25（4轮冻结），黄油率25%→30%（2.5s晕/巨人1.5s，晕后免疫）`
- `★ Lv.5【冰蓝齐射】：每第4轮冰卷心菜附带20点冰霜溅射`
- `融合配方：超级投手（本体）+ 冰西瓜投手（催化） | 升级消耗：200卡费（0附加费，总700）`

### 5.2 Zombie Almanac Structured Template (All 26 Almanac Zombies + Giga-Gargantuar Note)

```text
[CN]
定位：{ArchetypeLabel} | 速度：{SpeedLabel} | 啃咬：{EatDps}/秒 | 出现：{ModeRange}
Lv.1→5：本体 {Body1}→{Body5} | 护甲 {Armor1}→{Armor5} | 啃咬 {Eat1}→{Eat5}/s | 移速 +0%→+8%
◆ Lv.3【{Trait3Name}】：{Trait3Desc}
◆ Lv.5【{Trait5Name}】：{Trait5Desc}
克制：{CounterHint}
```

**Sample (`Buckethead Zombie`)**:
- `定位：重甲坦克 | 速度：标准 | 啃咬：100/秒 | 出现：冒险1-8起 / 无尽全阶段`
- `Lv.1→5：本体 270→394 | 护甲 1100→1595 | 啃咬 100→124/s | 移速 +0%→+8%`
- `◆ Lv.3【加固护甲】：头盔完好时减免8%非穿透直伤`
- `◆ Lv.5【破甲狂奔】：头盔破碎后获得1.5秒+12%移速冲刺`
- `克制：磁力菇 / 大喷菇 / 忧郁菇 / 西瓜类 / 灰烬瞬发`

*(EN mirrors the exact 4–5 line structure with concise terminology: `Role / Cost / CD / HP`, `Lv.1→5`, `Lv.3 [Name]:`, `Lv.5 [Name]:`, `Recipe:`, `Counter:`.)*

---

## 6. Target TTK & Sun-Economy Budgets Across Progression

| Stage Benchmark | Typical Plant Lv | Typical Zombie Lv | Basic TTK (1 Peashooter) | Buckethead TTK (Target Comp) | Gargantuar TTK (Lane Setup) | Economy Sun/s Target (`1` row producers) |
| :--- | :---: | :---: | :---: | :---: | :---: | :---: |
| **`1-1` (Opening)** | `1` | `1` | `19.5–21.5s` | — | — | `2.1–3.1 sun/s` (`2–3` Sunflower) |
| **`2-9` (Night End)** | `1–2` | `1–2` | `19.0–22.0s` | `12–16s` (`2×Fume`/`Repeater`) | — | `3.2–4.5 sun/s` |
| **`3-9` (Pool End)** | `2` | `2` | `19.0–22.0s` | `11–16s` | — | `4.5–6.5 sun/s` |
| **`4-9` (Fog End)** | `2–3` | `2–3` | `19.0–22.5s` | `11–16s` | — | `5.0–7.5 sun/s` |
| **`5-9` (Roof End)** | `3` | `3` | `19.0–23.0s` | `11–16s` | `22–34s` (`2×Melon` + support) | `6.0–9.0 sun/s` |
| **Endless Flag 5** | `3–4` | `3` | `16.0–21.0s` *(mild edge)* | `9–14s` | `18–28s` (`Winter/Gloom`) | `8.0–12.0 sun/s` |
| **Endless Flag 10** | `4` | `4` | `19.0–23.0s` | `10–15s` | `20–32s` | `10.0–14.0 sun/s` |
| **Endless Flag 20** | `5` | `4–5` | `19.0–23.0s` | `10–16s` | `22–36s` | `10.5–15.0 sun/s` |
| **Endless Flag 40** | `5` | `5` | `19.5–23.5s` | `11–16s` | `24–38s` *(+Ladder/CC tech)* | `11.0–16.0 sun/s` |

---

## 7. Acceptance Gates for `pvz-sim-playtester` (`tests/sim/v2_balance_sim.py`)

Engineers MUST NOT start Step 3 `src/` coding until `tests/sim/v2_balance_sim.py` reports **PASS** on ALL 8 assertions:

1. **Attacker Power Budget**: Peak `Lv.5` pure-stat DPS mult `≤ 1.43×`; with `Lv.3` + `Lv.5` traits combined `≤ 1.48×` for every vanilla & fusion attacker.
2. **Symmetrical TTK Invariant**: For `Lv.1..5`, same-level `Basic` & `Gargantuar` TTK stays within **`0.90× – 1.12×`** of `Lv.1` baseline (and `Buckethead` with counter plants `≤ 1.15×`).
3. **Sun Economy Ceiling**: `Lv.5` `Sunflower` / `Twin Sunflower` / `Sun-shroom` sun/s ratio vs `Lv.1` strictly **`≤ 1.40×`**.
4. **Wall Survival Band**: Single same-level zombie chew duration on `Wall-nut` / `Tall-nut` stays within **`40–52s` / `80–104s`** across `Lv.1..5`.
5. **Fusion Cost Honesty**: Every new fusion's single-target `DPS/Sun` is **`≤ 2.05×`** of its combined vanilla ingredients (reflecting Fusion 4.2-aligned Tri-Frost `120` mother dmg; `Tri-Frost Pult` `700` Sun single-target DPS strictly within **`1.90×–2.05×`** of `Cabbage + Kernel + Winter Melon` = `48.33 DPS` — exact Lv.1 `96.55 DPS = 1.998×`).
6. **Zero Stunlock Proof**:
   - Combined `Ice Fume + Ice Gloom + Tri-Frost` on 1 target → **Freeze uptime `≤ 45%`**.
   - `4 × Butter Gloom` on 1 target → **Stun uptime `≤ 42%`** (Normal) and **`≤ 22%`** (Gargantuar/Zomboni).
7. **Zero Fake `% Max-HP` Cap**: `Cherry Bomb` / `Jalapeno` / `Doom` deal exact **`1800`** damage to `Lv.5` `Gargantuar` (`4380` HP = `41.1%`), `Lv.5` `Giga-Gargantuar` (`8760` HP = `20.5%`), and `Lv.5` `Buckethead` (`1989` HP → `189` remaining).
8. **XP Pacing Check**:
   - `Peashooter` reaches `Lv.2` in `~1.5–3.5 min`, `Lv.3` in `~4–7 min`, `Lv.5` in `≥ 10 min`.
   - `Sunflower` reaches `Lv.2` in `~1.5–2.5 min`, `Lv.3` in `~4–6 min`, `Lv.5` in `≥ 18 min`.
   - `Wall-nut` / `Chomper` / `Magnet-shroom` never hit `Lv.5` in under `9 min`.

---

## 8. `.v4` Save & Enum Hygiene Checklist (For Step 3–5 Handoffs)

- Assign **NEW** TLV IDs in `src/Lawn/System/SaveGame.cpp` (never reuse!) for:
  - Zombie `mZombieLevel` (`uint8_t`, default `1` for old `.v4` saves) & `mFrostBuildup` / `mFrostFreezeImmuneTimer` / `mButterStunImmuneTimer`
  - Plant `mPlantXp` (already exists) + optional fusion volley counter / traits cooldowns (e.g., `Spikerock` regrow timer, `Sunflower` bonus sun cycle counter)
  - Board Metal Ladder tool cooldown (`mLadderCooldownCs`, `int32_t`, default `0`)
  - New fusion enum values appended at the end (NEVER renumber existing `ConstEnums.h` or legacy enum slots).
- Mirror 100% of new TLV tags & enums inside `scripts/pvzp-v4-converter.py`.
