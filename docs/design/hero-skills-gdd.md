<!--
Copyright (C) 2026 Zhou Qiankang <wszqkzqk@qq.com>
SPDX-License-Identifier: LGPL-3.0-or-later
-->

# Hero Plants, Tactical Active Skills, Zombie Overlord Boss Duel & In-Game Quick Codex — Gameplay Design Document (GDD)

| Metadata | Value |
| :--- | :--- |
| **Document ID** | `GDD-EPIC-003` |
| **Status** | Ready for Phase 1 (Windows PC Implementation) |
| **Classification** | **New Content / Toggleable Feature** (rides cleanly on `Board::IsPlantLevelingActive()` / `Board::IsLevelSystemActive()`; coexists with vanilla GOTY 1.2.0.1073 saves & `.dmo` v8; NOT gated by `#ifdef PVZP_DO_FIX_BUGS`) |
| **Baseline** | *Plants vs. Zombies: GOTY 1.2.0.1073* (`100 Hz` tick loop, `800×600` logical board) + Iteration #1 Dual-Layer Leveling (`GDD-EPIC-001`) + Iteration #2 Plant Fusion (`GDD-EPIC-002`) |
| **Target Phase** | Phase 1: Windows PC first (touch-ready & cross-platform clean for Phase 2 Android/iOS) |
| **Clean-Room Status** | **100% Clean-Room** — zero copyrighted sprites, reanims, or audio files added; rendered strictly with `Graphics` primitives, `FONT_PICO129` / `FONT_BRIANNETOD12` / `FallbackFont`, Reanim scaling/tints, and existing `PvzpFoley` cues |
| **Author** | `pvz-game-designer` |

---

## 1. Executive Summary

Iteration #3 completes the core **“升级、融合、技能、英雄”** (*Leveling, Fusion, Skills, Heroes*) gameplay arc by layering four tightly integrated, high-agency pillars on top of Iterations #1 and #2:

1. **Tactical Energy (`mTacticalEnergy`, `0..100`) & 4 Active Commander Skills**: Earn energy naturally by slaying zombies, leveling plants, and executing Plant Fusions; spend it via **`1 / 2 / 3 / 4`** hotkeys (PC) or **single-tap pills** (Mouse / Touch) on a sleek bottom-center Tactical Skill Bar.
2. **Hero Plants (`mIsHero = true`, max `2` active per board)**: Ascend any eligible combat/producer/tank plant — **including already-Fused plants** — into a golden-crowned **Lawn Hero** with instant `Lv.5`, `2.0×` Max HP (full heal), `+50%` Damage, `+25%` Attack Speed, a **`3×3` Command Aura**, and a periodic **`12s` Ultimate Burst**.
3. **Zombie Overlord Boss Hero (`mIsBossHero = true`)**: On Final Waves and every 2nd Flag Wave (Survival or Adventure `1-3+`), an elite combat zombie ascends into a crimson-crowned **Zombie Overlord** (`Lv.5`, `2.4×` HP/Armor, periodic `10s` Warcry frenzy + heal) — turning wave climaxes into **Hero vs. Overlord Duels** with massive Tactical Energy, coin/diamond, XP, and Mastery bounties.
4. **In-Game Quick Codex (`[F1]` + `[?]` Pill)**: A one-click, auto-pausing bilingual modal cheat sheet summarizing all **10 Plant Fusion Recipes** (Tab 1) and **Dual-Layer Leveling + Active Skills + Hero/Boss Mechanics** (Tab 2).

### Verified Engine & Vanilla Baselines Referenced

| Constant / Subsystem | Exact Code Value | Source Location |
| :--- | :--- | :--- |
| Tick rate & canvas | `100 ticks = 1.0 s`; `BOARD_WIDTH = 800`, `BOARD_HEIGHT = 600`; `LAWN_XMIN = 40`, `LAWN_YMIN = 80` | `src/GameConstants.h` |
| Row heights (`GridToPixelY`) | Day/Night `100px` (`5` rows → `y = 80..580`, plant bottoms `y = 560`); Pool `85px` (`6` rows → `y = 80..590`, Row 5 plant `y = 505..585`); Roof `85px` + slope | `src/Lawn/Board.cpp` L9471–L9515 |
| Sun / Coin types | `COIN_GOLD`, `COIN_DIAMOND`, `COIN_SUN` (25), `COIN_SMALLSUN` (15), `COIN_LARGESUN` (50) | `src/ConstEnums.h` L191–L196 |
| Projectile types & crit | `PROJECTILE_PEA = 0`, `PROJECTILE_SNOWPEA = 1`, `PROJECTILE_FIREBALL = 6`, `PROJECTILE_STAR = 7`; `mIsCrit` applies `1.8×` | `src/ConstEnums.h` L803–L810; `src/Lawn/Projectile.cpp` L61–L65 |
| Leveling multipliers (Lv.1..5) | Plant DMG `{1.00, 1.12, 1.25, 1.40, 1.60}`, Interval `{1.00, 0.94, 0.88, 0.82, 0.75}`, Max HP `{1.00, 1.15, 1.30, 1.50, 1.75}` | `src/Lawn/System/LevelingSystem.cpp` L36–L38 |
| Zombie leveling mults (Lv.1..5) | HP `{1.00, 1.18, 1.38, 1.65, 2.00}`, Bite `{1.00, 1.10, 1.22, 1.35, 1.50}`, Speed `{1.00, 1.04, 1.08, 1.12, 1.15}` | `src/Lawn/System/LevelingSystem.cpp` L41–L43 |
| Zombie base HP tiers | Normal `270` (`200+70`), Cone `+370` (`640`), Bucket `+1100` (`1370`), Door `+1100` (`1370`), Football `+1400` (`1670`), Gargantuar `3000`, Red-eye `6000` | `src/Lawn/Zombie.cpp` (`gZombieDefs` L170–L202) |
| Existing `Board` `KeyDown` bindings | `Return`, `Space` (Pause/Dave), `Escape` (Clear cursor / `DoNewOptions`). `1–4`, `NUMPAD1–4`, `F1`, `Tab` are **unused**! | `src/Lawn/Board.cpp` L8220–L8258; `src/SexyAppFramework/misc/KeyCodes.h` |
| Existing `.v4` Leveling chunk | `SAVE4_CHUNK_LEVELING = 21`, Tags `1..6` (Iter #1) + Tags `7..8` (Iter #2 Plant Fusion) | `src/Lawn/System/SaveGame.cpp` L95, L1941–L1955 |
| Existing `OverlordDeathFrenzy` | `Zombie::DieNoLoot` triggers `mBoard->TriggerOverlordDeathFrenzy(this)` when `mZombieLevel >= 5 && !mOverlordDeathTriggered` (`±1` row, `140px`, `400` cs frenzy) | `src/Lawn/Board.cpp` L10289–L10308; `src/Lawn/Zombie.cpp` L7700–L7705 |

---

## 2. Mode Isolation, Tutorial Safety & Verified `800×600` HUD Layout

### 2.1 Activation Gates
- **Active gate (`Board::IsHeroSkillsActive()`)**: Returns `IsPlantLevelingActive()` (`mLevelSystemEnabled && !mApp->mPlayingDemoBuffer && LevelingSystem::IsPlantLevelingAllowedInGameMode(mApp->mGameMode)`).
  - Automatically **OFF** during `.dmo` v8 playback (100% deterministic replay safety), `I, Zombie`, `Vasebreaker`, `Beghouled`, `Zombiquarium`, `Whack-a-Zombie`, `Wall-nut Bowling`, `Art Challenge`, `Zen Garden`, `Tree of Wisdom`, `Upsell`, and `Intro`.
- **Visible gate (`Board::IsHeroSkillBarVisible()`)**: `IsHeroSkillsActive() && mApp->mGameScene == GameScenes::SCENE_PLAYING && mBoardFadeOutCounter < 0 && mTimeStopCounter == 0`.
- **Tutorial safety guard**: While Day `1-1` / `1-2` planting tutorial states are active (`TUTORIAL_LEVEL_1_*`, `TUTORIAL_LEVEL_2_*`), **allow passive bar display** (teaches Energy visually) OR keep skills locked with dim tooltip `"完成引导后解锁"` until tutorial ends. **Boss Hero** never spawns on Adventure `1-1` or `1-2`.
- **Codex availability**: Pressing `F1` works in **any** `SCENE_PLAYING` gameplay board where `IsPlantLevelingAllowedInGameMode(mApp->mGameMode)` is true (even if `mLevelSystemEnabled == false`, showing a small muted notice banner `"当前未启用升级/融合模式（可在选项中开启）"` / `"Leveling/Fusion is OFF (enable in Options)"`). The `[?]` button on the Tactical Bar displays whenever `IsHeroSkillBarVisible()`.

### 2.2 Collision-Free `800×600` HUD Audit (Zero Overlap Guarantee)

Existing HUD rectangles verified directly from `Board.cpp` & `SeedPacket.cpp`:

| Existing Widget | Verified Logical Rect (`800×600`) | Source |
| :--- | :--- | :--- |
| `SeedBank` (top-left) | `x = 0..456` (up to `~630` with 10 slots), `y = 0..87` | `SeedPacket.cpp` L949–L1208 |
| `Shovel` button (top) | `x = GetSeedBankExtraWidth() + 456` (`456..526` to `630..700`), `y = 0..70` | `Board.cpp` L1617–L1625 |
| `MenuButton` (top-right) | `x = 681..798`, `y = -10..36` (Challenge: `628..791`) | `Board.cpp` L516, L528, L542 |
| `CoinBank` (bottom-left, transient) | `x = 57..183`, `y = ~565..599` (pops up when collecting coins) | `Board.cpp` L7792–L7807 |
| `FlagMeter` (bottom-right) | `IMAGE_FLAGMETER` at `(600, 575)` (`~157×21` → `x = 600..757`, `y = 575..596`; flag poles reach **`y = 557`**, zombie head reaches **`x = 580`**) | `Board.cpp` L7113–L7189 |
| `DrawLevel(g)` text (bottom-right) | Right-aligned at `(593, 595)` when `HasProgressMeter()` (`FONT_HOUSEOFTERROR16`; `"Survival: Endless - 10 flags completed"` reaches left to **`x ≈ 320`**!) | `Board.cpp` L7252–L7262 |

> [!WARNING]
> **Critical Layout Reconciliation Caught in `Board.cpp` L7118 & L7252**:
> Placing a wide bar at `x = 185..615, y = 562..596` would clip `FlagMeter` (`x >= 580` with full zombie head) AND directly collide with `DrawLevel(g)` (`x <= 593, y = 575..596`).
> **Locked Exact Solution (100% Zero Overlap)**:
> 1. **Tactical Skill Bar** sits strictly inside **`x = 186..576, y = 562..596`** (`390×34 px`, strictly inside `185..615`, clearing `CoinBank` `x = 183` by `3 px` AND clearing `FlagMeter` zombie head `x = 580` by `4 px`!).
> 2. **1-Line `Board::DrawLevel(g)` Relocation**: ONLY when `IsHeroSkillBarVisible() && HasProgressMeter()`, render the level/flag text in compact `FONT_PICO129` (height `~10 px`) right-aligned at **`aPosX = 792, aPosY = 566`** (tucked cleanly above the right half of `FlagMeter`, occupying `y = 556..567`, never colliding with the Tactical Bar or `"Survival: Endless - N flags completed"`!). When the bar is hidden (vanilla / `.dmo` / non-leveling modes), `DrawLevel(g)` stays 100% unchanged at `(593, 595)`.

### 2.3 Tactical Skill Bar Sub-Layout (`x = 186..576, y = 562..596`, `390×34 px`)

```text
x=186                                                                    x=576
+-[EN 65/100]-+-[1] 阳光+-[2] 极寒+-[3] 狂暴+-[4] 英雄+-[?]-+   y=562
| ====-----   |  30 · 15s | 45 · 22s | 55 · 26s | 65 · 30s | F1  |   (34px tall)
+-------------+-----------+----------+----------+----------+-----+   y=596
 190..248      252..319    323..390   394..461   465..532  536..572
  (58px)        (67px)      (67px)     (67px)     (67px)    (36px)
```

- **Outer Frame**: Dark slate pill `Color(16, 24, 34, 228)` with `1 px` border `Color(92, 165, 200, 210)` and `2 px` top accent line.
- **Forgiving Touch Hitboxes**: Visual rect is `y = 562..596`; pointer/touch hit-test expands vertically by `4 px` upward (`y = 558..600`, so `42 px` logical = `~75 px` physical on `1080p` mobile screens — well above Apple `44 pt` / Android `48 dp`).
- **Hit-test Priority**: In `Board::MouseDown` (before `MouseHitTest` world objects / `MouseDownWithPlant` / `MouseDownWithTool`), if `IsHeroSkillBarVisible()` and `(x, y)` is inside the Tactical Bar expanded rect, handle the bar click directly and `return` (prevents accidentally planting a seed or digging up a bottom-row plant behind the bar!).
- **Slot Visual States**:
  - **Ready** (`energy >= cost && cd == 0 && preconditions met`): bright element-colored border + pulsing subtle sheen.
  - **Cooldown** (`cd > 0`): vertical dark sweep overlay proportional to `cd / maxCd` + remaining seconds text (`"12s"`).
  - **Insufficient Energy / Max Heroes** (`cd == 0`, cannot cast): desaturated muted slate border, white-gray cost number (`"65"`).
  - **Active Targeting (`[4] Crown Hero` armed)**: bright golden pulsing border + badge label `"再按[4]"` / `"Tap×2"`.
- **Hover Tooltip (PC) & Tap Feedback (Touch)**: Hovering any skill button for PC displays a compact one-line slate pill above the bar (`y = 538..556`, clamped to `x = 186..576`) showing skill name + effect + hotkey. Clicking/tapping when insufficient energy/CD plays `FOLEY_BUZZER` (or `SOUND_BUZZER`) — wait: verify buzzer! Use `mApp->PlaySample(Sexy::SOUND_BUZZER)` (vanilla buzzer sample used by `SeedPacket`!).
- **Note on Pool Row 5 bottom edge**: Row 5 plants visually end near `y = 565–580` (`mY = 505, mHeight = 80`); Tactical Bar uses `alpha = 228` (slightly translucent) and sits strictly in the bottom `34 px` margin (`y = 562..596`) directly over the grass/fence apron, with zero occlusion of Pool Row 5 plant bodies or shooting lanes.

---

## 3. Pillar 1: Tactical Energy System & 4 Active Commander Skills

### 3.1 Tactical Energy Economy (`mTacticalEnergy`, `0..100`)

- Initial value on new level: **`0`** (default for older `.v4` saves as well).
- Hard cap: **`100`** (`MAX_TACTICAL_ENERGY = 100`).
- **Frozen conditions**: Passive trickle pauses when `mPaused`, `mTimeStopCounter > 0`, `mBoardFadeOutCounter >= 0`, `HasLevelAwardDropped()`, `mApp->mGameScene != SCENE_PLAYING`, or during Last Stand setup (`mChallengeState != STATECHALLENGE_LAST_STAND_ONSLAUGHT`).

| Energy Source | Amount | Exact Trigger & Anti-Exploit Rules |
| :--- | :---: | :--- |
| Standard zombie kill | **`+3`** | Any non-Boss-Hero combat zombie killed while `IsHeroSkillsActive()`. Excludes `mMindControlled` zombies dying as allies and `IsZombieImmuneToLeveling` dummy/backup/target zombies if killed by cutscene removal (`RemoveCutsceneZombies`). |
| Elite (`Lv.4+`) zombie kill | **`+8`** | **Replaces** `+3` (NOT `+11`). Triggers when `!mIsBossHero && mZombieLevel >= 4`. |
| Zombie Overlord Boss Hero kill | **`+30`** | **Replaces** `+8` / `+3` (one-shot guarded by `mBossBountyTriggered`). |
| Plant level-up (in-match) | **`+10`** | Inside `Plant::GrantLevelXp` (and fusion crossover XP) when `mPlantLevel` strictly increases. **Does NOT trigger** on initial Mastery `Lv.2` placement OR on `Crown Hero` instant jump to `Lv.5` (prevents self-funding energy loops!). |
| Plant Fusion completed | **`+15`** | Once per executed fusion in `Board::MouseDownWithPlant`. (Stacks with `+10` if the `+50 XP` fusion bonus also levels the plant up → `+25` total, rewarding creative fusing!) |
| Passive trickle | **`+1` / `2.5s`** | `mEnergyTrickleTimer` counts `0..250` cs (`+24 EN/min` baseline so players are never soft-locked in slow waves). |

### 3.2 Master Skill Balance Table

| Key | CN / EN Name | Cost (EN) | Cooldown | Exact Effect & Rules | SFX & Visuals (Clean-Room) |
| :-: | :--- | :---: | :---: | :--- | :--- |
| **`1`** | **阳光灌注** / Sun Surge | **`30`** | **`15s`** (`1500` cs) | Immediately spawns **`3` falling sky suns** (`COIN_SUN`, `+25` each = **`+75` sun** total, spread at `x = 180, 400, 620`, `y = 60` with `COIN_MOTION_FROM_SKY`) **AND** grants **`+25 XP`** to **every** live, on-board, non-instant, non-bungee plant (`aPlant->GrantLevelXp(25, true)` — also feeds Mastery XP!). Allowed in `SCENE_PLAYING` when `!HasLevelAwardDropped()`. | `FOLEY_SPAWN_SUN` + `FOLEY_CHIME`; golden floating text `"阳光灌注! +75☀ +25XP"` / `"SUN SURGE! +75☀ +25XP"`. |
| **`2`** | **极寒领域** / Absolute Zero | **`45`** | **`22s`** (`2200` cs) | Affects ALL live, on-board, non-`mMindControlled`, non-dead/dying zombies visible on screen (`mPosX >= -40 && mPosX <= 820`, excluding tunneling `DIGGER` and airborne `BUNGEE` with `mAltitude >= 300`): deals **`80` frost shatter damage** (`DAMAGE_HITS_SHIELD_AND_BODY`). For **all non-`ZOMBIE_BOSS` targets**: applies deep chill (`mChilledCounter = max(mChilledCounter, 1200)` if `CanBeChilled()`), and freezes for **`4.5s`** (`mIceTrapCounter = max(mIceTrapCounter, 450)`, `StopZombieSound()`, stops `Balloon` propeller spin, respects `ZOMBIE_BOSS` freeze immunity while still taking `80` dmg + `Zomboni`/`Bobsled` chill immunity while still taking `80` dmg!). | `FOLEY_FROZEN`; screen-wide icy overlay flash (`Color(150, 225, 255, 72)` fading over `35` cs, transient); banner `"极寒领域! 冻结4.5s"` / `"ABSOLUTE ZERO! 4.5s"`. |
| **`3`** | **植物狂暴觉醒** / Overdrive | **`55`** | **`26s`** (`2600` cs) | Sets `Board::mOverdriveTimer = 800` cs (`8.0s`). ALL live, awake plants on the lawn receive **Super Overdrive**: **`+45%` attack & production speed** (`interval / 1.45f`, floored at `0.30f × baseLaunchRate` so ticks never hit `0`), **`100%` guaranteed crit on fired projectiles** (`mIsCrit = true`, `1.8×` dmg; Hero Ult shots keep exact `2.5×`), and a pulsing **golden aura ring** beneath each plant (`Color(255, 216, 77)`). Also accelerates `Chomper`/`IronChomper` chew timer & `SunPea` independent sun timer by `1.45×`! | `FOLEY_PRIZE` + `FOLEY_CHIME`; subtle golden screen-edge vignette pulse while `mOverdriveTimer > 0`; banner `"狂暴觉醒! 8s全屏暴击"` / `"OVERDRIVE! 8s CRIT"`. |
| **`4`** | **英雄降临** / Crown Hero | **`65`** | **`30s`** (`3000` cs) | Preconditions: `GetHeroPlantCount() < 2` AND at least `1` eligible live non-hero plant on the lawn. **1st tap / press `[4]`**: enters **Hero Targeting Mode** (lights up all eligible plants with golden crown-target rings; **zero energy/CD spent yet**). **Click/Tap an eligible plant**: crowns it (`mIsHero = true`)! **Double-tap `[4]`** (press `[4]` or click `[4]` button a 2nd time while targeting): **auto-selects** highest-priority eligible non-hero plant (see Section 3.3). Pressing `Esc` / right-click / clicking another skill button cancels targeting cleanly with **zero cost**. | `FOLEY_PRIZE` + `FOLEY_FINAL_FANFARE` (short!) or `FOLEY_PRIZE` + `FOLEY_CHIME`; golden burst banner `"英雄降临! ★<名称>"` / `"HERO CROWNED! ★<Name>"`. |

> **Stacking & Floor Rule (Attack/Production Interval)**:
> `effectiveIntervalMult = std::max(0.30f, levelIntervalMult * (isHero ? 1/1.25f : 1.0f) * (hasAura ? 1/1.20f : 1.0f) * (isOverdrive ? 1/1.45f : 1.0f))`
> Example: `Lv.5` (`0.75×`) + `Hero` (`0.80×`) + `Overdrive` (`0.69×`) = `0.414×` (`150 cs → 62 cs`, ~`2.42` volleys/s — super punchy and well above the `0.30×` / `45 cs` safety floor!).
>
> **Note on `Zomboni` & `Absolute Zero`**: `Zomboni` and `Bobsled` stay immune to `ApplyChill()`/`HitIceTrap()` per vanilla `CanBeChilled()` to preserve vehicle logic and ice trail consistency, while still taking the `80` frost shatter damage. `Balloon Zombie` drops to grounded visual chill and halts propeller (`BalloonPropellerHatSpin(false)`), matching vanilla `HitIceTrap()`.

### 3.3 Hero Eligibility & Double-Tap `[4]` Auto-Select Priority
- **`IsPlantEligibleForHero(const Plant* thePlant)`**:
  1. `thePlant != nullptr && !thePlant->mDead && !thePlant->mSquished && thePlant->mIsOnBoard`
  2. `!thePlant->mIsHero`
  3. `thePlant->mOnBungeeState == PlantOnBungeeState::NOT_ON_BUNGEE`
  4. `thePlant->mState != PlantState::STATE_DOINGSPECIAL`
  5. **Exclude** `SEED_IMITATER` (wait until morph completes), **platform** plants (`SEED_LILYPAD`, `SEED_FLOWERPOT`), and **instant / single-use** plants (`SEED_CHERRYBOMB`, `SEED_JALAPENO`, `SEED_DOOMSHROOM`, `SEED_ICESHROOM`, `SEED_SQUASH`, `SEED_POTATOMINE`, `SEED_BLOVER`, `SEED_INSTANT_COFFEE`, `SEED_GRAVEBUSTER`, `SEED_TANGLEKELP`, `SEED_PLANTERN`, `SEED_MAGNETSHROOM`? *Note: allow `Magnet-shroom` / `Gold Magnet` / `Plantern` as Tank/Support or exclude `Plantern`? Keep `Magnet-shroom`/`Gold Magnet`/`Plantern` allowed as **Tank** or exclude only single-use/platforms so players have maximum freedom!*)
  - **Exact exclusion list**: `SEED_IMITATER`, `SEED_LILYPAD`, `SEED_FLOWERPOT`, `SEED_CHERRYBOMB`, `SEED_JALAPENO`, `SEED_DOOMSHROOM`, `SEED_ICESHROOM`, `SEED_SQUASH`, `SEED_POTATOMINE`, `SEED_BLOVER`, `SEED_INSTANT_COFFEE`, `SEED_GRAVEBUSTER`, `SEED_TANGLEKELP`.
- **Auto-Select Priority (when double-tapping `[4]` on PC or Mobile)**:
  1. Prefer **Combat Attackers** over **Producers**, and **Producers** over **Tanks** (tier `2 > 1 > 0`).
  2. Within same tier: higher `mPlantLevel`, then **Fused** (`mFusionType != None`), then higher `mPlantXp`, then higher `mPlantCol` (frontmost), then lowest `mRow` (deterministic tie-break — zero RNG!).
- **Hotkeys in `Board::KeyDown`**:
  - `KEYCODE_1` (`'1'` = `0x31`) / `KEYCODE_NUMPAD1` → Skill 0 (`Sun Surge`)
  - `KEYCODE_2` (`'2'` = `0x32`) / `KEYCODE_NUMPAD2` → Skill 1 (`Absolute Zero`)
  - `KEYCODE_3` (`'3'` = `0x33`) / `KEYCODE_NUMPAD3` → Skill 2 (`Overdrive`)
  - `KEYCODE_4` (`'4'` = `0x34`) / `KEYCODE_NUMPAD4` → Skill 3 (`Crown Hero` toggle / double-tap auto-select)
  - `KEYCODE_F1` (`0x70`) → Toggle Quick Codex Overlay
  - `KEYCODE_ESCAPE`: Priority order — (1) if `mShowCodexOverlay`, close Codex; (2) else if `mHeroTargetMode`, cancel Hero Targeting (free!); (3) else vanilla cursor cancel / `DoNewOptions`.
  - **Input Suppression**: Ignore `1–4` while `mPaused`, `mShowCodexOverlay`, `mApp->GetDialogCount() > 0`, `mApp->mGameScene != SCENE_PLAYING`, or typing a cheat? (Wait: check `DoTypingCheck` — `1–4` aren't letters used in `mustache`/`future`/`pinata`/`daisies`/`dance`/`sukhbir`/`trickedout`!).

---

## 4. Pillar 2: Hero Plants (`mIsHero = true`, Max `2` Active Per Board)

### 4.1 Power Package & Exact Role Table

When crowned (`Board::CrownPlantAsHero(Plant* thePlant)`):
- **`mIsHero = true`**, **`mHeroUltTimer = 1200` cs** (or **`300` cs** initial warm-up? Setting **`400` cs** on first crown gives a thrilling 4s opening Ultimate showcase, then every **`1200` cs** thereafter — or strictly `1200` cs from start! Let's specify **`1200` cs (`12s`)** cleanly matching the prompt, with a subtle golden radial charge arc / bar so players anticipate the burst!).
- Instant **`Lv.5`**: `mPlantXp = std::max(mPlantXp, LevelingSystem::MAX_PLANT_XP)`, `mPlantLevel = 5` (NO `+10 EN` refund!).
- **Stat Multipliers** (stack multiplicatively with `Lv.5`, Mastery Stars, AND Plant Fusion!):
  - Max HP: **`2.0×`** (`+100%` Max HP), **full heal** to new `mPlantMaxHealth` on crown!
  - Damage: **`1.5×`** (`+50%` Damage) — applied to all projectiles, sprays (`Fume`/`Gloom`/`VampireFume`), spikes (`Spikeweed`/`Spikerock`/`FrostSpike`), bites (`Chomper`/`IronChomper`), and thorns (`ArmorPea`).
  - Attack / Production Speed: **`+25%`** (`interval / 1.25f`).

#### Deterministic Hero Role Mapping (`LevelingSystem::GetHeroPlantRole(SeedType, PlantFusionType)`)

Because **Fused Plants can also become Heroes**, role selection checks `mFusionType` FIRST, then `mSeedType`:

| Hero Role | Fused Plants | Unfused Plants | Periodic Ultimate Burst (every **`12s` = `1200` cs** while zombies on screen & awake) |
| :--- | :--- | :--- | :--- |
| **`Producer`** | `SunShield` *(golden sun tank!)* | `SEED_SUNFLOWER`, `SEED_TWINSUNFLOWER`, `SEED_SUNSHROOM`, `SEED_MARIGOLD` | **Golden Sun Nova**: Spawns **`3` Large Suns** (`COIN_LARGESUN`, `+50` each = `+150` sun!) around the tile + grants **`+15 XP`** to all adjacent live plants in `3×3` (`|dx|<=1, |dy|<=1`, `aOther != this`). Plays `FOLEY_SPAWN_SUN` + `FOLEY_PRIZE`. *(Pauses when `HasLevelAwardDropped()` or Last Stand setup.)* |
| **`Tank`** | `ArmorPea` *(wait: frontline pea fortress!)* → **Attacker OR Tank?** Classify **`ArmorPea` as `Tank`** (huge `6400+` HP wall!) — OR `Attacker`? Making `ArmorPea` = **`Tank`** gives Fusion players a glorious unstoppable frontline shockwave hero, while `TwinFrost`, `FrostFlame`, `CherryPea`, `SunPea`, `MagmaMelon`, `VampireFume`, `FrostSpike`, `IronChomper` cover **`Attacker`** (Wait: `IronChomper` = **`Tank`** fits its `3600` HP bruiser identity even better!). | `SEED_WALLNUT`, `SEED_TALLNUT`, `SEED_PUMPKINSHELL`, `SEED_GARLIC`, `SEED_EXPLODE_O_NUT`, `SEED_GIANT_WALLNUT`, `SEED_PLANTERN`, `SEED_MAGNETSHROOM`, `SEED_GOLD_MAGNET` | **Aegis Shockwave**: Emits a golden expanding ring (`140px` radius). All live grounded non-`mMindControlled` zombies within `140px` (excluding tunneling `DIGGER`, high `BUNGEE`): take **`180` AoE damage** (`DAMAGE_HITS_SHIELD_AND_BODY`), and if eligible (not `Boss`/`Gargantuar`/`Red-eye`/`Zomboni`/`Catapult`/`Bungee`/flying/vaulting) are **knocked back `80px`** (clamped `mPosX <= 820.0f`) and **stunned/frozen `2.5s`** (`mIceTrapCounter = max(mIceTrapCounter, 250)` if `CanBeFrozen()`, else chilled `250` cs if `CanBeChilled()`). Also **heals self for `25%` of `mPlantMaxHealth`**! Plays `FOLEY_THUMP` + `FOLEY_PRIZE`. |
| **`Attacker`** | `SunPea`, `FrostFlame`, `TwinFrost`, `CherryPea`, `FrostSpike`, `MagmaMelon`, `VampireFume` | All remaining shooters, lobbers, sprays, homers, `Chomper`, `Spikeweed`, `Spikerock`, `Cob Cannon`, `Cactus`, `Starfruit`, `Cattail`, `Sea-shroom`, `Puff-shroom`, `Scaredy-shroom` | **3-Lane Golden Barrage**: Fires **`3` empowered Golden Crit projectiles** (`PROJECTILE_STAR` for Starfruit/Cattail, else golden-tinted `PROJECTILE_PEA` flying straight right down lanes `row-1`, `row`, `row+1`, filtered by `mBoard->RowCanHaveZombies(r)` — if only 1 lane valid, fires all `3` down `row` spaced vertically `±8px`!). Each shot deals **`2.5×` the Hero's base projectile damage** (replaces normal `1.8×` crit mult via transient `mIsHeroUltShot = true`, does **NOT** multiply `2.5× × 1.8×`!). Sets `mIsCrit = true`, `mPierceRemaining = 1` (pierces 1 zombie!). Plays `FOLEY_PRIZE`. |

### 4.2 `3×3` Hero Command Aura
- Evaluated every `100` cs (`1.0s`) via `mBoard->mMainCounter % 100 == 0` (or per-Hero `mHeroUltTimer % 100 == 0` — deterministic and staggered naturally!) while Hero is alive, awake (`!mIsAsleep`), on board, and `!onBungee`:
  - For every allied live non-instant, non-bungee plant `aOther != this` with `std::abs(aOther->mPlantCol - this->mPlantCol) <= 1 && std::abs(aOther->mRow - this->mRow) <= 1`:
    - Sets **`aOther->mHeroAuraTimer = 150`** cs (`1.5s` grace window → grants **`+20%` attack/production speed**, `interval / 1.20f`, shown with a subtle tiny golden rim pip).
    - Heals **`+10 HP`** (`aOther->mPlantHealth = std::min(aOther->mPlantMaxHealth, aOther->mPlantHealth + 10)`).
- *Non-stacking rule*: Two adjacent Heroes refresh `mHeroAuraTimer` to `150` cs (speed stays `+20%`, NOT `+40%`), while healing applies once per second per Hero (max `+20 HP/s` in overlap — fair reward for positioning!).

### 4.3 Hero + Fusion + Upgrade + Edge-Case Matrix

| Interaction | Exact Behavior |
| :--- | :--- |
| **Crowning an already-Fused Plant** | **Supported (Fused Hero!)** Keeps `mFusionType`, `mFusionCounter`, `mFusionDamageAccum`; upgrades to `Lv.5`, doubles the **fusion's** `mBaseMaxHealth × Lv.5 × Mastery × 2.0`, full heal, golden crown + cyan-gold micro-badge! Inspector title: `"★英雄·阳光射手"` / `"HERO Sun Pea"`. |
| **Fusing onto an existing Hero** | **Supported!** Preserves `mIsHero = true`, `mHeroUltTimer`, `mHeroAuraTimer` across BOTH In-Place Mutation AND Reverse-Order Host Promotion (`Case B`). Recomputes `mPlantMaxHealth` on the new Fusion's `mBaseMaxHealth × Lv.5 × Mastery × 2.0`, heals to FULL, pops `"英雄融合! <名称>"`! |
| **Vanilla Upgrading a Hero** | e.g., `Peashooter` Hero → `Repeater` → `Gatling Pea`, `Sunflower` Hero → `Twin Sunflower`, `Melon-pult` Hero → `Winter Melon`, `Spikeweed` Hero → `Spikerock`. **Preserves `mIsHero = true` & `mHeroUltTimer`**, recalculates Max HP & heals full! *(For `Cob Cannon` pair upgrade where either `Kernel-pult` is a Hero, result `Cob Cannon` inherits `mIsHero = true`.)* |
| **Hero Death / Shovel / Bungee** | Live Hero count is **derived** from `mPlants` (`mIsHero && !mDead && !mSquished`), never stored as a mutable counter — zero desync risk! Shoveling or losing a Hero immediately frees a Hero slot (max `2`). |
| **Pumpkin around a Hero / Hero Pumpkin** | Separate slots (`mNormalPlant` vs `mPumpkinPlant`): crowning a `Peashooter` inside a `Pumpkin` crowns the `Peashooter` (normal `ToolHitTest` / `TOPPLANT_ONLY_NORMAL_POSITION` priority). A `Pumpkin` can also be crowned directly if tile has no normal plant (acts as `Tank` Hero). |
| **Sleeping Nocturnal Hero** | `mHeroUltTimer` and `3×3` Aura pause while `mIsAsleep == true`; Coffee Bean wakes the Hero normally. |
| **Zomboni / Gargantuar Crush** | Even Hero tanks die to instant crush (vanilla `Squish()`), matching `Wall-nut` `4000` HP / `Tall-nut` `8000` HP behavior — keeping positioning and `Aegis Shockwave` / `Absolute Zero` meaningful! |
| **Imitater / Zen Garden / Almanac / Store** | `SEED_IMITATER` ineligible mid-morph; Zen Garden excluded (`IsHeroSkillsActive() == false`); zero Store slots required. |
| **Reanim Scale Safety (`1.10×`)** | Render-only scale around tile bottom-center pivot `(40, 72)` — **never** alters `mPlantRect`, `mPlantAttackRect`, or projectile spawn offsets! |
| **Clean-Room Visuals** | Ground: pulsing golden elliptical aura ring (`Color(255, 212, 64, 110..200)`). Head/Top: crisp `16×10` pixel-art golden crown (`FillRect` primitives with ruby/amber center gem, floating `±2 px` sine bob above `y = 2` — shifts slightly clear of Fusion top-left badge at `(4, 4)` by centering at `x = 32, y = -6`!). Reanim additive tint: subtle warm shimmer (`Color(42, 34, 8, 255)`) in final `else` branch of `UpdateReanimColor()` so eaten/highlighted/level-up flashes still win! |

---

## 5. Pillar 3: Zombie Overlord Boss Hero (`mIsBossHero = true`)

### 5.1 Spawn Rules & Eligibility
- Checked inside `Board::SpawnZombieWave()` (right after spawning wave zombies, **before** `mCurrentWave++`, when `IsHeroSkillsActive() && !mApp->IsFinalBossLevel() && !mApp->IsFirstTimeAdventureModeTutorial()` where Adventure `mLevel >= 3`!):
  - **Trigger Condition**:
    1. **Final Wave**: `mCurrentWave == mNumWaves - 1 && !mApp->IsContinuousChallenge()` *(Adventure `1-3+`, Challenge levels with waves)*, **OR**
    2. **Every 2nd Flag Wave**: `IsFlagWave(mCurrentWave)` where `aFlagNum = (mCurrentWave + 1) / GetNumWavesPerFlag()`, and `aFlagNum >= 2 && (aFlagNum % 2 == 0)` in **Survival** (Normal/Hard/Endless) or **Adventure `mLevel >= 3`**.
  - **Anti-Duplicate Guards**:
    - Skip if `mLastBossHeroWave == mTotalSpawnedWaves` (protects `.v4` save/load!).
    - Skip if any live zombie on the board already has `mIsBossHero == true`.
  - **Target Selection (No extra zombie inflated into wave budget — promotes the wave's strongest eligible champion!)**:
    - Eligible types: non-immune ground combat zombies, **strictly excluding**:
      - `ZOMBIE_BOSS`, `ZOMBIE_BUNGEE`, `ZOMBIE_IMP`, `ZOMBIE_BACKUP_DANCER`, `ZOMBIE_DIGGER`, `ZOMBIE_SNORKEL`, `ZOMBIE_BALLOON`, `ZOMBIE_ZAMBONI`, `ZOMBIE_CATAPULT`, `ZOMBIE_BOBSLED`, `ZOMBIE_YETI`.
    - From zombies spawned in the current wave (`mFromWave == mCurrentWave`), pick the highest `GetZombieDefinition(t).mZombieValue` (e.g., `Gargantuar` `10` > `Football` `7` > `Buckethead`/`Door` `4` > `Conehead`/`Newspaper` `2` > `Basic` `1`).
    - Fallback: if no eligible zombie exists in that wave, pick the first non-immune zombie in the wave (or spawn `1` `ZOMBIE_PAIL` if Adventure `mLevel >= 8` else `ZOMBIE_TRAFFIC_CONE`).
    - Record `mLastBossHeroWave = mTotalSpawnedWaves`.

### 5.2 Boss Hero Stats, Exact EHP Check & Warcry

- **Constant**: `BOSS_HERO_HP_MULT = 2.4f` (single tunable constant in `LevelingSystem.h`).
- **Level**: Forces `mZombieBaseLevel = 5`, `mZombieLevel = 5`, `mZombieBonusLevels = 0`.
- **HP & Armor Scaling** (applied inside `Zombie::RefreshStatsForLevelingState()` on `mBase*MaxHealth`, keeping `mBase*MaxHealth` untouched for idempotent `.v4` save/load!):
  - `totalMult = GetZombieHealthMult(5) * BOSS_HERO_HP_MULT` (`2.00f × 2.40f = 4.80f` vs vanilla base!)

| Zombie Type | Vanilla EHP | Lv.5 EHP (`2.0×`) | Boss Hero EHP (`4.8×` = `Lv.5 × 2.4`) | Approx. TTK vs 1 Lv.5 Hero + Squad |
| :--- | :---: | :---: | :---: | :--- |
| Conehead (`1-3..1-7`) | `640` | `1,280` | **`3,072`** | ~14s (Thrilling early boss!) |
| Buckethead (`1-8+`) | `1,370` | `2,740` | **`6,576`** | ~12–18s w/ Fused Hero + Overdrive |
| Football (`2-x+`) | `1,670` | `3,340` | **`8,016`** | ~14–22s w/ chill/slow |
| Gargantuar (`5-x` / Survival) | `3,000` | `6,000` | **`14,400`** | ~25–35s w/ 2 Heroes + MagmaMelon |

- *Playtest tuning hook*: If `Gargantuar` feels overly spongy during PC playtest, adjust only `BOSS_HERO_HP_MULT` (e.g., `2.0f`) or cap `Gargantuar`/`Red-eye` multiplier cleanly inside `GetBossHeroHpMult(ZombieType)` without touching `.v4` schema!
- **Visuals (100% Clean-Room)**:
  - **Crimson-Purple Pixel Crown** (`18×11` `FillRect` primitives, glowing magenta gem) anchored above head (`Zombie::DrawLevelOverlay`, shifted above the `L5` + HP card!).
  - **Ground Aura Ring**: pulsing purple-crimson ellipse under feet (`Color(215, 42, 92, 130..215)`).
  - **Presence Scale**: subtle render-only `1.12×` scale around feet anchor (never alters `GetZombieRect` / `GetZombieAttackRect` hitboxes!).
  - **Inspector Header**: `"★大统领·<僵尸名>"` / `"OVERLORD <Name>"` with crimson-gold border.
  - **Spawn Banner**: `FOLEY_LOW_GROAN` + floating warning `"大统领降临!"` / `"OVERLORD ARRIVES!"` at top-center (`x = 400, y = 128`).
- **Overlord Warcry** (`mBossWarcryTimer` counts down from **`1000` cs = `10.0s`** while alive, on board, `!IsDeadOrDying()`, `!mMindControlled`, `!IsImmobilizied()`, `!mPaused`):
  - Grants allied zombies within `|row diff| <= 1 && |mPosX - self.mPosX| <= 200.0f` **`3.0s` (`300` cs) frenzy** (`mFrenzyCountdown = std::max(mFrenzyCountdown, 300)`).
  - Restores **`8%` of own `mBodyMaxHealth`** (`mBodyHealth = std::min(mBodyMaxHealth, mBodyHealth + mBodyMaxHealth * 8 / 100)`, **body HP only** — does NOT resurrect severed head or broken helm/shield!).
  - Plays `FOLEY_LOW_GROAN` + crimson floating popup `"统领战吼!"` / `"WARCRY!"`.
  - *Existing Synergy*: On death, `Zombie::DieNoLoot()` also triggers the existing Iteration #1 `TriggerOverlordDeathFrenzy` (since `mZombieLevel >= 5`).

### 5.3 High-Risk High-Reward Boss Hero Bounty (One-Shot Guarded)
Triggered inside `Board::AwardBossHeroBounty(Zombie* theBoss, PlantID theKillerPlantID, bool theKilledByMower)` guarded strictly by `if (theBoss->mBossBountyTriggered) return; theBoss->mBossBountyTriggered = true;` (invoked from `Zombie::DieNoLoot` / `DieWithLoot` / ash / spike / chomper / mow paths so double-awarding is **impossible**!):
1. **Floating Banner**: **`"击杀大统领! +30能量"`** / **`"BOSS SLAIN! +30 EN"`** in bright gold (`Color(255, 224, 96)`).
2. **Tactical Energy**: **`+30`** (capped at `100`; replaces normal `+8`/`+3`). *If killed by LawnMower: grants **`+15` EN** consolation, skips coin/XP bounty to prevent intentional mower-cheese.*
3. **Loot Drop** (player kills only):
   - If `mBoard->CanDropLoot() && !mBoard->HasLevelAwardDropped()`: drops **`2` Gold Coins (`COIN_GOLD`) + `1` Diamond (`COIN_DIAMOND`)**.
   - Else (e.g., Adventure `1-3` before Coin Bag unlocked, or Survival Endless safe fallback): drops **`2` Large Suns (`COIN_LARGESUN`, `+100` sun!)**.
   - Plays `FOLEY_PRIZE` + `FOLEY_MONEYFALLS`.
4. **XP & Mastery Bounty** (player kills only):
   - **Killer Plant** (resolved via `mPlants.DataArrayTryToGet(theKillerPlantID)` when attributed via projectile `mSourcePlantID`, spike, chomper, or squash/ash): grants **`+80 XP`** (`GrantLevelXp(80, true)`) AND **`+60` pending Mastery XP** (`AddPendingMasteryXp(seed, 60, imitater)`).
   - **Unattributed Fallback** (e.g. instant ash bomb whose plant already died, or `Absolute Zero` shatter): grants `+80 XP` to the live **Hero Plant(s)** (or highest-level live plant if no Hero), and `+60` pending Mastery XP split evenly across live Heroes (or top-level plant) — zero lost reward!
5. **Hypnotized Boss Hero Edge Case**: If somehow hypnotized (forbidden — see below!), strictly **immune to `VampireFume` hypno execute AND `Hypno-shroom`** (`mIsBossHero` eats `Hypno-shroom` for normal bite dmg instead of defecting!). Also **immune to `Tangle Kelp` instant-drag** (deals `300` dmg instead). `Doom-shroom` / `Cherry Bomb` / `Jalapeno` / `Squash` / `Potato Mine` deal their **normal `1800` explosion damage** (so early Conehead/Buckethead Boss Heroes feel thrillingly countered by timed bombs while Gargantuar survives and fights on!).

---

## 6. Pillar 4: In-Game Quick Codex Overlay (`[F1]` + `[?]` Pill)

### 6.1 State, Pause Hygiene & Dismiss Rules
- **Transient fields on `Board`** (NOT saved to `.v4`, cleared in `InitLevel()` / `ResetBoardLevelingState()`):
  - `bool mShowCodexOverlay = false;`
  - `int mCodexTab = 0;` (`0 = 融合配方 / Fusion Recipes`, `1 = 技能/英雄/升级 / Skills & Heroes`)
  - `bool mCodexWasPausedBeforeOpen = false;`
- **Open / Close (`Board::SetCodexOverlayOpen(bool theOpen)`)**:
  - Opening: saves `mCodexWasPausedBeforeOpen = mPaused;`, sets `mShowCodexOverlay = true`, sets `mPaused = true` directly (and pauses `mSoundSystem` / `mMusic` **without** triggering `TryToSaveGame()` inside `Board::Pause(true)` — avoids disk stall on every `F1` tap!). Plays `SOUND_TAP`.
  - Closing: sets `mShowCodexOverlay = false`, restores `mPaused = mCodexWasPausedBeforeOpen` (and resumes audio only if `!mCodexWasPausedBeforeOpen`). Plays `SOUND_TAP`.
- **Dismiss triggers**: clicking `[×]` close button `(704, 78, 28, 28)`, clicking anywhere outside modal `(60..740, 70..530)`, pressing `F1`, or pressing `Esc`.
- **Tab switching**: click Tab 0 `(76, 78, 290, 30)` or Tab 1 `(374, 78, 290, 30)`, or press `Tab` / `Left` / `Right` arrow keys.

### 6.2 Modal Layout & Exact Content (`680×460`, centered `x = 60..740, y = 70..530`)

```text
+------------------------------------------------------------------------+ (60,70)
| [Tab1: 植物融合配方 (10)]    [Tab2: 升级 / 英雄 / 技能]            [x] | y=78..108
+------------------------------------------------------------------------+
|  (Dim backdrop outside: Color(0, 0, 0, 145))                           |
|  TAB 1: 2 cols x 5 rows of compact cards (322x68 px each, 8px gap)     |
|  +-------------------------------+  +-------------------------------+  |
|  | [阳] 阳光射手       Day 1-2   |  | [甲] 装甲豌豆堡垒   Day 1-4   |  |
|  | 豌豆射手 + 向日葵    HP 300   |  | 豌豆射手 + 坚果     HP 3200   |  |
|  | +25%伤 击杀25%小阳光 产阳光   |  | +35%伤 14px击退 15/s反伤      |  |
|  +-------------------------------+  +-------------------------------+  |
|  ... (all 10 recipes from GDD-EPIC-002 Section 3.2!)                   |
|                                                                        |
|  TAB 2: 3 sleek horizontal bands (648px wide):                         |
|  [A] 双层升级系统: 局内 Lv.1-5 (经验/伤害/攻速/HP) · 局外 ★0-5 (精通) |
|      僵尸吞噬进化 EVO +2 · 选项可开关 · 悬停/点击查看属性              |
|  [B] 战术主动技能 (0-100 能量: 杀怪+3 / 精英+8 / 升级+10 / 融合+15)    |
|      [1] 阳光灌注 30/15s  [2] 极寒领域 45/22s  [3] 狂暴 55/26s [4] 英雄|
|  [C] 英雄植物 (上限2) & 僵尸大统领 (2.4x HP/战吼/击杀+30能量+钻石)    |
|      双按[4]自动选最强 · 融合植物也可封英雄 · 3x3光环 + 12s大招       |
+------------------------------------------------------------------------+ y=530
|              点击空白处 / F1 / Esc 关闭  ·  Tab 切换页签               |
+------------------------------------------------------------------------+
```

- **Tab 1 Data Source**: Pull directly from existing `LevelingSystem` fusion metadata helpers (`GetFusionDisplayName`, `GetFusionBadgeTag`, `GetFusionBadgeBgColor`, `GetFusionTintColor`, `GetFusionSummaryText`) plus a static compact recipe display table (`A + B`, earliest unlock string) — **single source of truth**, zero drift!
- **Draw Order**: Inside `Board::DrawUITop(Graphics* g)`, draw Tactical Skill Bar **before** Codex Overlay (and draw Codex **after** `DrawLevelingInspectorCard` and `DrawDebugText`, **only** hiding `CursorPreview` while Codex is open).
- **Touch Usability**: Large `290×30` tab buttons, `28×28` close button (`40×40` expanded hit rect), tap anywhere outside to close, zero scrollbar needed (everything fits cleanly on one `800×600` page!).

---

## 7. Exact Runtime Fields & `.v4` Persistence Extension (Tags `9..11`)

### 7.1 Runtime Member Additions (Explicit Default Initialization)

- **`Board`** (`src/Lawn/Board.h`):
  ```cpp
  int32_t mTacticalEnergy = 0;         // 0..100
  int32_t mEnergyTrickleTimer = 0;     // 0..250 cs (+1 EN per 250 cs)
  int32_t mSkillCooldowns[4] = {};     // [0]=1500, [1]=2200, [2]=2600, [3]=3000 cs max
  int32_t mOverdriveTimer = 0;         // 0..800 cs (8.0s active)
  int32_t mLastBossHeroWave = -1;      // prevents duplicate Boss Hero spawn after save/load
  // Transient UI state (NOT persisted in .v4):
  bool mHeroTargetMode = false;
  int32_t mAbsoluteZeroFlashTimer = 0; // 0..35 cs icy flash
  bool mShowCodexOverlay = false;
  int32_t mCodexTab = 0;
  bool mCodexWasPausedBeforeOpen = false;
  int32_t mHoveredSkillIndex = -1;
  ```
- **`Plant`** (`src/Lawn/Plant.h`):
  ```cpp
  bool mIsHero = false;
  int32_t mHeroUltTimer = 0;           // 0..1200 cs
  int32_t mHeroAuraTimer = 0;          // 0..150 cs (+20% atk spd aura from nearby Hero)
  ```
- **`Zombie`** (`src/Lawn/Zombie.h`):
  ```cpp
  bool mIsBossHero = false;
  int32_t mBossWarcryTimer = 0;        // 0..1000 cs
  bool mBossBountyTriggered = false;   // one-shot guard against double bounty
  ```
- **`Projectile`** (`src/Lawn/Projectile.h` — transient only, zero Tag 8 mutation!):
  ```cpp
  bool mIsHeroUltShot = false;         // replaces 1.8x crit mult with exact 2.5x dmg
  ```
  *(Normal Hero `+50%` shot damage resolves cleanly via `mSourcePlantID → Plant::mIsHero` so it is 100% persistent without adding a new TLV tag!)*

### 7.2 `.v4` TLV Extension inside `SAVE4_CHUNK_LEVELING = 21`

Keep **Tags `1..6` (Iter #1)** and **Tags `7..8` (Iter #2)** **100% UNCHANGED**. Append **Tags `9..11`**:

```cpp
enum LevelingFieldIdV4 : uint32_t
{
    LEVELING_FIELD_ENABLED = 1,
    LEVELING_FIELD_FLAG_ELITES_SPAWNED = 2,
    LEVELING_FIELD_PENDING_MASTERY_XP = 3,
    LEVELING_FIELD_PLANTS = 4,
    LEVELING_FIELD_ZOMBIES = 5,
    LEVELING_FIELD_PROJECTILES = 6,
    LEVELING_FIELD_FUSIONS = 7,             // Iteration #2 (16B/rec)
    LEVELING_FIELD_FUSION_PROJECTILES = 8,  // Iteration #2 (5B/rec)
    LEVELING_FIELD_HERO_SKILLS = 9,         // NEW — Iteration #3 Board tactical state (32B fixed)
    LEVELING_FIELD_HERO_PLANTS = 10,        // NEW — Iteration #3 sparse Hero/Aura plants (13B/rec)
    LEVELING_FIELD_BOSS_ZOMBIES = 11        // NEW — Iteration #3 sparse Boss Hero zombies (10B/rec)
};

static constexpr uint32_t LEVELING_HERO_SKILLS_SIZE = 32U;
static constexpr uint32_t LEVELING_HERO_PLANT_RECORD_SIZE = 13U;
static constexpr uint32_t LEVELING_BOSS_ZOMBIE_RECORD_SIZE = 10U;
```

- **Tag `9` (`LEVELING_FIELD_HERO_SKILLS`)** — fixed `32` bytes LE (`8 × i32`), emitted when any value is non-default (`mTacticalEnergy > 0 || mEnergyTrickleTimer > 0 || any mSkillCooldowns[i] > 0 || mOverdriveTimer > 0 || mLastBossHeroWave >= 0`):
  1. `tactical_energy` (`i32`, clamped `0..100`)
  2. `energy_trickle_timer` (`i32`, clamped `0..250`)
  3. `skill_cd_0` (`i32`, clamped `0..1500`)
  4. `skill_cd_1` (`i32`, clamped `0..2200`)
  5. `skill_cd_2` (`i32`, clamped `0..2600`)
  6. `skill_cd_3` (`i32`, clamped `0..3000`)
  7. `overdrive_timer` (`i32`, clamped `0..800`)
  8. `last_boss_hero_wave` (`i32`, clamped `>= -1`)
- **Tag `10` (`LEVELING_FIELD_HERO_PLANTS`)** — sparse list, emitted **only** when ≥1 live plant has `mIsHero || mHeroAuraTimer > 0`:
  - `u32 count` (`<= DATA_ARRAY_MAX_SIZE`, exact remaining bytes `== count * 13`)
  - Repeated `count` times (explicit LE, using existing `bool` primitive!):
    - `u32 plant_id` (4B — `mPlants.DataArrayGetID(aPlant)`)
    - `bool is_hero` (1B — `0` or `1`)
    - `i32 hero_ult_timer` (4B — clamped `0..1200`)
    - `i32 hero_aura_timer` (4B — clamped `0..150`)
- **Tag `11` (`LEVELING_FIELD_BOSS_ZOMBIES`)** — sparse list, emitted **only** when ≥1 live zombie has `mIsBossHero || mBossBountyTriggered`:
  - `u32 count` (`<= DATA_ARRAY_MAX_SIZE`, exact remaining bytes `== count * 10`)
  - Repeated `count` times (explicit LE, using existing `bool` primitive!):
    - `u32 zombie_id` (4B — `mZombies.DataArrayGetID(aZombie)`)
    - `bool is_boss_hero` (1B — `0` or `1`)
    - `i32 boss_warcry_timer` (4B — clamped `0..1000`)
    - `bool boss_bounty_triggered` (1B — `0` or `1`)

> [!IMPORTANT]
> **Critical Save/Load HP Preservation Invariant**:
> In `ReadLevelingChunkV4`, Tag `10` & Tag `11` load AFTER Tag `4` & Tag `5`. After applying all tags in chunk `21`, recompute `mPlantMaxHealth` (for `mIsHero`) and `mBodyMaxHealth`/`mHelmMaxHealth`/`mShieldMaxHealth` (for `mIsBossHero`) **WITHOUT overwriting saved current HP** (clamp `cur <= max` only — never heal a damaged Hero or Boss Hero to 100% on reload!). `mHeroCount` is derived dynamically from live `mPlants`.
>
> **Backward Compatibility**: Older `.v4` saves containing Tags `1..6` or `1..8` (or no chunk `21`) load cleanly with `mTacticalEnergy = 0`, `mSkillCooldowns = {0}`, `mOverdriveTimer = 0`, `mLastBossHeroWave = -1`, `mIsHero = false`, `mIsBossHero = false`.
>
> **Converter Sync**: Update `scripts/pvzp-v4-converter.py` with `LEVELING_HERO_SKILLS_FIELDS` (`32B` single struct), `LEVELING_HERO_PLANT_RECORD_SIZE = 13`, `LEVELING_HERO_PLANT_FIELDS` (`plant_id: u32`, `is_hero: bool`, `hero_ult_timer: i32`, `hero_aura_timer: i32`), `LEVELING_BOSS_ZOMBIE_RECORD_SIZE = 10`, `LEVELING_BOSS_ZOMBIE_FIELDS` (`zombie_id: u32`, `is_boss_hero: bool`, `boss_warcry_timer: i32`, `boss_bounty_triggered: bool`), `field_id == 9` (`"hero_skills"`), `field_id == 10` (`"hero_plants"`), `field_id == 11` (`"boss_zombies"`), and `known_leveling`. *(Uses existing `u32`/`i32`/`bool` schema primitives — zero new converter type needed!)*

---

## 8. Engineering Impact & Downstream Handoff Table

| Specialist / Area | Files Touched | Exact Scope / Contract |
| :--- | :--- | :--- |
| **`pvz-engine-core`** | `src/Lawn/System/LevelingSystem.h/.cpp` | Add Tactical Energy constants, Skill defs (`cost`, `cooldown`, CN/EN names/tooltips), `HeroPlantRole` enum + `GetHeroPlantRole(seed, fusion)`, `IsPlantEligibleForHero(seed)`, `BOSS_HERO_HP_MULT = 2.4f`, `IsZombieEligibleForBossHero(type)`, `GetHeroPlantTitlePrefix()` / `GetBossHeroTitlePrefix()`, bilingual Codex Tab 1/2 strings. Zero `ConstEnums.h` renumbering. |
| **`pvz-board-core`** | `src/Lawn/Board.h/.cpp` | New `Board` fields; `IsHeroSkillsActive()`, `IsHeroSkillBarVisible()`, `AddTacticalEnergy()`, `GetHeroPlantCount()`, `TryCastTacticalSkill(idx)`, `PickAutoHeroTarget()`, `CrownPlantAsHero()`, `TrySpawnWaveBossHero()` (in `SpawnZombieWave`), `AwardBossHeroBounty()`, `SetCodexOverlayOpen()`; `UpdateGame()` trickle/CD/`mOverdriveTimer`/flash tick; `KeyDown()` `1–4`, `NUMPAD1–4`, `F1`, `Tab`, `Left`/`Right`, `Esc`; `MouseDown()` bar/Codex/Hero-targeting intercept; `DrawGameObjects()` Hero/Boss ground aura rings & Hero target rings; `DrawLevel()` compact relocation `(792, 566)`; `DrawUITop()` Tactical Skill Bar + Overdrive/Absolute Zero tint + Inspector Hero/Boss headers + Quick Codex Modal. |
| **`pvz-combat-plants`** | `src/Lawn/Plant.h/.cpp`, `src/Lawn/Projectile.h/.cpp` | `Plant`: `mIsHero`, `mHeroUltTimer`, `mHeroAuraTimer`, Hero `Lv.5`/`2.0× HP`/`1.5× DMG`/`1.25× SPD`, `mHeroAuraTimer` `+20%` SPD, `mOverdriveTimer` `+45%` SPD & guaranteed crit, `3×3` Aura tick, `12s` Ultimate Burst (3-lane Barrage / Sun Nova / Aegis Shockwave), Hero preservation across Vanilla Upgrade & Fusion, `+10 EN` on real in-match level-up, `1.10×` render scale, golden crown & aura ring in `DrawLevelOverlay`/`UpdateReanimColor`. `Projectile`: `mIsHeroUltShot` (`2.5×` exact crit replacement), `+50%` Hero source damage, golden crit halo, kill attribution to `AwardBossHeroBounty`. |
| **`pvz-combat-zombies`** | `src/Lawn/Zombie.h/.cpp` | `Zombie`: `mIsBossHero`, `mBossWarcryTimer`, `mBossBountyTriggered`, `2.4×` HP/Armor on `Lv.5` inside `RefreshStatsForLevelingState()`, `10s` Warcry (`3s` frenzy + `8%` body HP heal), `1.12×` render scale, crimson crown & ground aura in `DrawLevelOverlay`, Hypno-shroom / `VampireFume` / `Tangle Kelp` immunity, `+3` / `+8` / `+30` Energy & `AwardBossHeroBounty()` one-shot hook in `DieNoLoot`/`DieWithLoot`/mow paths. |
| **`pvz-save-demo`** | `src/Lawn/System/SaveGame.cpp`, `scripts/pvzp-v4-converter.py` | Add Tags `9` (`32B`), `10` (`13B/rec`), `11` (`10B/rec`) in `SAVE4_CHUNK_LEVELING = 21`; keep Tags `1..8` untouched; update `ResetBoardLevelingState`, `ShouldWriteLevelingChunkV4`, `ApplyLevelingTagV4`, post-load HP-preserving refresh; sync Python converter (`known_leveling`, parse/write). |
| **`pvz-asset-pipeline`** | Clean-room inline UTF-8 strings (`LevelingSystem.cpp`) | CN/EN labels for Tactical Bar, 4 skills, Hero/Boss titles, Warcry/Bounty banners, Codex Tab 1/2. Zero binary copyrighted assets. |
| **`pvz-platform-build`** | CMake build check | Windows x64/x86 MSVC (`/utf-8`) warning-clean, C++20 strict, GLES2/GL2.1 unaffected. |
| **`pvz-mobile-ios-android`** | Phase 2 (on-demand only) | Verify `42px` expanded vertical touch hit-test on Tactical Bar, double-tap `[4]` auto-crown on touch, Codex outside-tap close, safe-area margins on notched displays. |
| **`pvz-test-engineer`** | `tests/test_leveling_v4_parity.py` (+ C++ tests) | Implement Section 9 automated checks. |
| **`pvz-qa-verifier`** | Read-only audit | Verify clean-room compliance, zero HUD overlap (`800×600`), `.v4` backward compat, `.dmo` v8 determinism, PC visual verification. |

---

## 9. Concrete Acceptance & Test Scenarios

1. **Tactical Energy & Skill Economy**:
   - Standard kill `+3`, `Lv.4+` elite kill `+8` (not `+11`), Boss Hero kill `+30` (not `+38`), plant in-match level-up `+10`, Plant Fusion `+15`, passive trickle `+1 / 2.5s`, strictly capped at `100`.
   - `Crown Hero` jumping a `Lv.1` plant to `Lv.5` grants **`0` Energy** (no self-funding loop!).
   - `Sun Surge` (`30 EN / 15s CD`) drops `3` sky suns (`+75`) and grants `+25 XP` to every live non-instant plant.
   - `Absolute Zero` (`45 EN / 22s CD`) deals `80` frost damage to all visible enemies, freezes non-boss eligible zombies for `4.5s` (`450` cs), chills `1200` cs, and does **not** freeze `ZOMBIE_BOSS` or `Zomboni`.
   - `Overdrive` (`55 EN / 26s CD`) lasts `8.0s`, accelerates attack/production/chew speed by `+45%` (clamped `>= 0.30×` floor), and makes fired projectiles guaranteed crits (`1.8×`).
   - `Crown Hero` (`65 EN / 30s CD`) enters targeting mode free of charge; `Esc` / right-click cancels free; double-tap `[4]` auto-crowns highest-priority eligible plant; rejected cleanly when `2` Heroes are already alive.
2. **Hero Plants & Fusion Synergy**:
   - Max `2` active Heroes; shoveling/losing one frees a slot immediately.
   - Hero starts at `Lv.5`, `2.0×` Max HP (full heal), `+50%` DMG, `+25%` SPD; `3×3` Aura grants adjacent allies `+20%` SPD + `+10 HP/s` (non-stacking speed).
   - `12s` Ultimates fire accurately per role: `Attacker` 3-lane golden crit barrage (`2.5×`, NOT `2.5 × 1.8 = 4.5×`!), `Producer` `3` Large Suns + `+15 XP` to `3×3`, `Tank` `140px` knockback/stun + `180` AoE + `25%` self-heal.
   - **Fused Hero** works both ways: crowning a fused plant **and** fusing onto an existing Hero (including reverse-order host promotion!). Vanilla upgrade of a Hero preserves `mIsHero`.
   - Excluded plants (`Imitater`, `Lily Pad`, `Flower Pot`, instants) cannot be crowned.
3. **Zombie Overlord Boss Hero Duel**:
   - Spawns on Final Wave (`1-3+`) and every 2nd Flag Wave in Survival / Adventure `1-3+`; never spawns on `1-1`/`1-2`/Zomboss; never duplicates on save/load.
   - Starts at `Lv.5` with `2.4×` HP/Armor multiplier (`4.8×` total vs vanilla base), crimson crown + purple-red ground aura + `1.12×` visual presence.
   - `10s` Warcry grants `3s` frenzy to nearby allies (`±1` row, `200px`) and heals `8%` own body HP only.
   - Immune to `Hypno-shroom`, `VampireFume` hypno execute, and `Tangle Kelp` instant-drag.
   - Kill bounty fires **exactly once**: `+30 EN`, `2` Gold + `1` Diamond (or `2` Large Suns if `!CanDropLoot()`), `+80 XP` + `+60` Mastery XP (LawnMower kill gives `+15 EN` consolation, no coin/XP).
4. **HUD Zero-Overlap & Quick Codex (`F1` / `[?]`)**:
   - At `800×600`: Tactical Skill Bar (`x = 186..576, y = 562..596`) never overlaps `CoinBank` (`<= 183`), `FlagMeter` (`>= 580`), `SeedBank`, `Shovel`, `MenuButton`, or relocated compact `DrawLevel` (`792, 566`) — including on `"Survival: Endless - 10 flags completed"`.
   - Clicking the Tactical Bar never plants seeds or triggers objects behind it.
   - Pressing `F1` or clicking `[?]` opens Codex and pauses gameplay cleanly (without saving mid-Codex); Tab 1 shows all `10` Fusion recipes, Tab 2 shows Leveling/Skills/Heroes/Boss; clicking outside / `F1` / `Esc` / `[×]` restores prior pause state.
   - In `.dmo` v8 playback or when `Leveling Mode` is OFF, Tactical Skill Bar and Hero/Boss features stay strictly inactive.
5. **`.v4` Persistence & Converter Parity (`tests/test_leveling_v4_parity.py`)**:
   - Legacy `.v4` saves (Tags `1..6` or `1..8` only) load cleanly with zero energy/CD/Heroes/Bosses.
   - Active save emits Tag `9` (`32B`), sparse Tag `10` (`13B/rec`), sparse Tag `11` (`10B/rec`), preserves exact damaged Hero/Boss current HP (NO accidental full-heal on reload!), preserves `last_boss_hero_wave` & `boss_bounty_triggered`, and round-trips identically through `scripts/pvzp-v4-converter.py`.
