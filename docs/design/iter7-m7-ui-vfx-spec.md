# M7: Beyond Fusion 4.2 — UI & VFX Engineering Spec

<!-- SPDX-License-Identifier: LGPL-3.0-or-later -->

> **Canvas**: `800×600` (`BOARD_WIDTH × BOARD_HEIGHT`) · **Renderer**: Pure `LevelingVfx` procedural primitives (`TriBatcher` + lazy `4×4` white & `64×64` Gaussian glow textures — zero external PNGs, zero new shaders, GLSL ES 1.00 / GL 2.1 safe) · **Fonts**: `PvzpDrawString` with `FONT_BRIANNETOD12` (titles/banners) & `FONT_PICO129` (badges/2-line copy, CJK-safe) · **RNG**: Strictly zero-RNG deterministic (no `Sexy::Rand`, `MTRand`, or `mCosmeticRng`).

---

## 0. Measured Baseline Occupied Rectangles (`src/Lawn/Board.cpp`)

| Existing Element | Exact Rect `(x0..x1, y0..y1)` | Notes |
| :--- | :--- | :--- |
| SeedBank + ShovelBank | `(0..666, 0..87)` | Conservative max with 10 slots + Shovel (`Board.cpp:127, 3030`) |
| MenuButton | `(628..798, 0..36)` | Standard `[MENU_BUTTON]` `681..798`; main-menu label `628..791` (`Board.cpp:1918, 1930`) |
| Top-Right Quick Controls | `(708..792, 40..126)` | Speed `40..66`, QuickWin `70..96`, Difficulty `100..126`; tooltips pop left of `x=708` (`Board.cpp:128-139, 412`) |
| Hero Select Banner | `(90..710 max, 92..118)` | Transient; only visible when `mHeroSelectMode == true` (`Board.cpp:1215-1231`) |
| Bottom Tactical Skill Bar | `(186..576, 548..596)` | Hit rect `y=546..600`; prompt conservative reserve `y=528..596` (`Board.cpp:92-97`) |
| Skill Bar Hover Card | `(161..601, 496..542)` | Transient while hovering Skill Bar (`Board.cpp:13301`) |
| CoinBank | `(57..183, 563..599)` | Transient when `mCoinBankFadeCount > 0` (`Board.cpp:91, 9852`) |
| FlagMeter + DrawLevel | `(600..792, 550..599)` | Meter `x=600..758, y=571..599`; compact level text right-aligned `(792, 566)` (`Board.cpp:9129, 9271`) |
| Idle Lawn Mowers | `(-21..49, 80..580)` | Porch mowers at `mPosX=-21.0f` (`LawnMower.cpp:195`) — **left gutter `x=6..36` is NOT free** |
| Lawn Playfield | `(40..760, 80..580)` | `9×5` (`80×100`) or `9×6` pool/roof (`80×85`) (`GameConstants.h:37-38`, `Board.cpp:11685-11735`) |

---

## 1. Three-Pick-One Roguelike Relic Modal (`DrawRoguelikeDraftModal`)

### 1.1 Modal Shell & Visibility Rules
- **Backdrop**: Fullscreen fill `(0, 0, 800, 600)`, `Color(10, 12, 20, 175)`.
- **Outer Panel**: `(x=56, y=92, w=688, h=416)` → `x=56..744, y=92..508`, corner radius `14`, soft shadow `(56, 95, 688, 416, r=14, alpha=185)`.
  - Fill gradient: `Color(34, 28, 40, 248)` → `Color(18, 15, 24, 252)`, border `Color(228, 192, 108, 242)`, inner highlight `Color(255, 244, 210, 48)`.
- **Pause & Suppression**: Mirrors `mShowCodexOverlay` (`Board.cpp:10080-10106`): pauses sim/audio while open and hides `DrawTopRightQuickControls`, `DrawLevelingInspectorCard`, `DrawSynergyBondStrip`, `DrawRelicMiniStrip`, `CursorObject`, and `ToolTip`.
- **Header Band** (`x=69..731, y=98..134`):
  - Left wave pill: `(69, 102, 114, 22)`, `r=6`, label `"第 X 波抉择"` / `"Wave X Draft"` (`FONT_PICO129`).
  - Centered title: `(400, 120)`, `"战局词条 · 三选一"` / `"RELIC DRAFT · PICK 1"` (`FONT_BRIANNETOD12`, `Color(255, 242, 188)`).
  - Right owned pill: `(617, 102, 114, 22)`, `r=6`, label `"已选 N/8"` / `"ACTIVE N/8"` (`FONT_PICO129`).

### 1.2 Three Tall Illustrated Cards (`210×320`, `16px` gap)
Exact symmetric horizontal fit inside `56..744` (`13 + 210 + 16 + 210 + 16 + 210 + 13 = 688`):

| Card | Rect `(x, y, w, h)` | `x0..x1` | `y0..y1` | Key / Select Button Rect |
| :--- | :--- | :--- | :--- | :--- |
| Card 0 | `(69, 138, 210, 320)` | `69..279` | `138..458` | `[1]` · Button `(85, 410, 178, 36)` |
| Card 1 | `(295, 138, 210, 320)` | `295..505` | `138..458` | `[2]` · Button `(311, 410, 178, 36)` |
| Card 2 | `(521, 138, 210, 320)` | `521..731` | `138..458` | `[3]` · Button `(537, 410, 178, 36)` |

#### Card Anatomy (offsets relative to `cardX`, `cardY=138`)
1. **Archetype Color Header** `(cardX, cardY, 210, 38)`, top-rounded `r=10`:
   - **Cyan Frostfire (`冰焰`)**: top `(22, 76, 98, 248)` → bot `(14, 44, 62, 250)`, border `(96, 232, 255, 248)`, badge `"冰焰"` / `"FROSTFIRE"`.
   - **Gold Fortress (`堡垒`)**: top `(96, 70, 20, 248)` → bot `(56, 38, 10, 250)`, border `(255, 214, 96, 248)`, badge `"堡垒"` / `"FORTRESS"`.
   - **Amber-Violet Hero (`英雄`)**: top `(82, 42, 92, 248)` → bot `(46, 22, 54, 250)`, border `(234, 152, 255, 248)`, pip `(255, 198, 86)`, badge `"英雄"` / `"HERO"`.
   - **Crimson-Violet Bilateral Pact (`双刃契约`)**: top `(106, 24, 52, 248)` → bot `(58, 12, 34, 250)`, border `(255, 92, 148, 252)`, pulsing gold-red rim, badge `"契约"` / `"PACT"`.
2. **Illustrated Vector Relic Emblem Well** `(cardX+25, cardY+46, 160, 100)`, `r=10`, fill `(14, 12, 20, 236)` → `(22, 18, 30, 242)`, center `(cardX+105, cardY+96)`:
   - Behind emblem: `EnsureGlowImage` soft halo (`rx=52, ry=38, alpha=70 + 18*sin(t*2.4+cardIdx)`) + `DrawRadiantRing(..., rx=36, ry=36, orbs=4 or 6)`.
   - Zero-PNG procedural relic glyph (`r≈28px`) via `LevelingVfx` `TriBatcher`:
     - *Frostfire*: dual interlocking cyan crystal diamond + warm orange-amber flame petals + 4 orbiting frost dots.
     - *Fortress*: faceted gold kite-shield polygon + cross rivet lines + `DrawStarGem` center boss.
     - *Hero*: enlarged `DrawHeroCrown(scale=1.65)` resting on an amber-violet chalice/pedestal ring + upward `DrawLightBeam(w=36, h=52)`.
     - *Bilateral Pact*: cracked crimson-gold diamond halo + dual opposing curved blades / balance-scale arms + alternating crimson/violet orbiting shards.
3. **Title** (`cardX+105, cardY+166`, centered, clipped `cardW-16`, `FONT_BRIANNETOD12`, `Color(255, 246, 214)`, max 7 CJK chars).
4. **Tier / Synergy Tag Pill** `(cardX+47, cardY+174, 116, 18)`, `r=5`, `FONT_PICO129`, e.g., `"联动: 冰焰 +1"` / `"高风险 · 契约"`.
5. **Concise 2-Line Benefit Block** `(cardX+12, cardY+198, 186, 38)`, `FONT_PICO129`, baselines `cardY+213` & `cardY+230`, clipped `(cardX+10, cardY+198, 190, 38)`, `Color(226, 238, 244)`.
6. **Risk Badge (Pact Only)** `(cardX+12, cardY+240, 186, 24)`, `r=6`:
   - Fill `(96, 18, 28, 240)` → `(56, 10, 18, 246)`, border `(255, 196, 86, 248)`.
   - Left amber `!` triangle glyph at `(cardX+24, cardY+252)`; text left-aligned `cardX+36`, `cardY+256` in `Color(255, 224, 152)` (e.g., `"代价: 尸速+12%"`).
   - Non-Pact cards replace with subtle synergy-progress bar/chip at same Y showing active bond contribution (`Color(180, 210, 220)`).
7. **Bottom Tactile Select Button** `(cardX+16, cardY+272, 178, 36)`, `r=8`, touch height `36px`:
   - Labels: `"[1] 选择"` / `"[2] 选择"` / `"[3] 选择"` (EN: `"[1] PICK"` / `"[2] PICK"` / `"[3] PICK"`), centered `FONT_BRIANNETOD12`.
   - Border brightens to `Color(255, 244, 178, 255)` on hover/press; card fill lifts by `+12%`.

### 1.3 Skip Button & Input Parity
- **Skip Button**: `(x=320, y=466, w=160, h=34)` → `x=320..480, y=466..500`, `r=8` (`8px` below cards, `8px` above modal bottom).
  - Left `DrawEnergyCrystalIcon(342, 483, r=7)` + centered text `"跳过 +25能量"` (EN: `"SKIP +25 EN"`, `FONT_PICO129`, `Color(220, 244, 255)`).
  - Fill `(28, 42, 52, 238)` → `(16, 26, 34, 246)`, border `(118, 204, 226, 220)`.
- **Input Handling (intercepted before Board/SkillBar/Pause)**:
  - **Mouse / Touch**: Tapping anywhere inside a card rect `(cardX, 138, 210, 320)` OR its button selects that relic; tapping `(320, 466, 160, 34)` skips for `+25` tactical energy.
  - **Keyboard**: `1` / `KP_1` → Card 0; `2` / `KP_2` → Card 1; `3` / `KP_3` → Card 2; `0` / `KP_0` / `Escape` → Skip (`+25` energy). *(Safe: tactical skills use `Q/W/E/R`, so zero hotkey conflict!)*
  - **Touch Mis-Tap Guard**: Ignore confirm clicks/taps for the first `20` cs (`200ms`) after `mRelicDraftOpenAge == 0` so a stray lawn tap during wave clear cannot accidentally pick a Pact.

### 1.4 Compact "已选词条" Mini-Strip (`DrawRelicMiniStrip`)
- **Rect**: **`x=8..242, y=90..112`** (`h=22px`, `3px` below SeedBank `y=87`).
- **Layout**: Up to `8` square pips (`22×22`, `4px` gap → `x=8..212`, `y=90..112`); overflow `+N` pill at `(216, 90, 26, 22)` if `>8` relics.
- **Pip Visual**: Rounded dark tile `r=5`, `2px` archetype-colored border (Cyan / Gold / Amber-Violet / Crimson-Violet), miniature `12px` procedural vector icon. Pact pips carry a `2×2` crimson-gold corner dot at `(pipX+17, pipY+3)`.
- **Visibility**: Hidden when `mActiveRelics.empty()`, `mHeroSelectMode`, `mShowCodexOverlay`, `mShowRelicDraftModal`, or `mPaused`.
- **Inspect Interaction (PC Hover + Touch Tap)**:
  - Only intercepts clicks when `mCursorObject->mCursorType == CURSOR_TYPE_NORMAL` (never steals planting clicks in row 0).
  - Hovering OR tapping a pip opens/pins a compact dark card right below at **`(x=8, y=116, w=244, h=66)`** (`r=8`, Pact adds `+18px` height → `h=84` for the risk line): Relic Icon `(28, 138)`, Title, Archetype tag, 2-line Benefit, optional Risk badge. Re-tap or tap outside to dismiss.

---

## 2. Active Synergy Bond HUD Badges (`DrawSynergyBondStrip`)

### 2.1 Exact Placement Decision (Zero-Overlap Verified)
Extend the **exact existing Right-Rail column (`x=708..792, w=84`)** directly beneath `DifficultyPill` (`y=100..126`):

| Pill Index | Bond | Rect `(x, y, w, h)` | `x0..x1` | `y0..y1` | Accent Color |
| :--- | :--- | :--- | :--- | :--- | :--- |
| 0 | `冰焰` (Frostfire) | `(708, 132, 84, 22)` | `708..792` | `132..154` | Cyan `(76, 232, 255)` |
| 1 | `圣光` (Holy/Light) | `(708, 158, 84, 22)` | `708..792` | `158..180` | Gold `(255, 216, 92)` |
| 2 | `暗影` (Shadow) | `(708, 184, 84, 22)` | `708..792` | `184..206` | Violet `(184, 120, 255)` |
| 3 | `炮火` (Artillery) | `(708, 210, 84, 22)` | `708..792` | `210..232` | Orange `(255, 140, 66)` |

- **Rejected Alternatives**:
  - Bottom-left `(8..180, 548..596)`: collides with `CoinBank` `(57..183, 563..599)`.
  - Above Tactical Skill Bar `(186..576, 520..544)`: collides with `DrawTacticalSkillBar` hover tooltip `(161..601, 496..542)` and prompt's `y=528..596` reserve.
  - Left gutter `(6..36, 120..360)`: collides with idle `LawnMower` sprites (`mPosX=-21..49`).
- **Clearances Confirmed**: `45px` below SeedBank (`y<=87`), `6px` below DifficultyPill (`y<=126`), `14px` below HeroSelectBanner (`y<=118`), `296px` above Bottom Reserve (`y>=528`), `318px` above FlagMeter/DrawLevel (`y>=550`), `466px` right of Relic Mini-Strip (`x<=242`).

### 2.2 Visual States (`0/4`, `2/4`, `4/4`) & Tooltip
- **Pill Contents**: Left `12×12` procedural icon at `(719, pillY+11)` + label `"冰焰 2/4"` (`FONT_PICO129`, left-aligned `x=731, y=pillY+15`) + 4 tiny bottom progress pips (`6×2px` each, `2px` gap at `x=731..761, y=pillY+19`).
  - `count == 0` (`0/4`): muted translucent shell (`alpha=118`), dim border, desaturated icon/text so col 8 remains clear.
  - `count == 1` (`1/4`): soft tint (`alpha=178`), 1 lit bottom pip.
  - `count >= 2` (`2/4`, Active Tier-1): glowing rim (`alpha=236`), slow breathing border pulse (`0.5 + 0.5*sin(phase*1.6 + idx)`), bright icon & text.
  - `count >= 4` (`4/4`, Active Tier-2): radiant dual-tone border + subtle horizontal specular shimmer pass across pill.
- **Click Pass-Through**: Only intercepts click/tap when `mCursorObject->mCursorType == CURSOR_TYPE_NORMAL` (never blocks planting in col 8).
- **Visibility**: Same as `DrawTopRightQuickControls` (hidden during `mShowCodexOverlay`, `mShowRelicDraftModal`, Zen Garden, Tree of Wisdom, Demo playback, Level Complete).
- **Hover / Tap Tooltip** (pops **left** of rail, matching `Board.cpp:412`):
  - Rect: `(x = 700 - tipW, y = clamp(pillY - 14, 90, 444), w = clamp(maxLineW+24, 196, 260), h = 72)`, `r=8`.
  - Line 1 (`y+18`): Icon + Bond Name + `"{count}/4"` pill (`FONT_BRIANNETOD12`).
  - Line 2 (`y+38`): `"[2件] {tier2Effect}"` — bright `#FFE89A` when `count>=2`, muted `#98948C` when inactive.
  - Line 3 (`y+56`): `"[4件] {tier4Effect}"` — bright `#7BF0FF` (or bond accent) when `count>=4`, muted `#98948C` when inactive.
  - Touch: tapping any pill pins its tooltip for `400` cs (`4s`) or until tapping elsewhere / re-tapping.

---

## 3. Entry Warcry & New Mutant VFX (Zero-RNG Deterministic)

> **Determinism Formula**: Compute all particle angles/speeds/offsets purely from `(entityKey, spawnTick, idx)` via fixed arithmetic (e.g., golden-angle `idx * 2.399963f + (entityKey & 0x3F) * 0.098175f`) and `std::sin/std::cos`. Zero calls to `Sexy::Rand`, `MTRand`, or `VfxManager::mCosmeticRng`. Respects pool caps (`MAX_PARTICLES=256`, `MAX_RINGS=32`, `MAX_PILLARS=12`, `MAX_WASHES=4`).

### 3.1 Tier-1 vs Tier-2 Entry Warcry
| Property | Tier-1 Entry Warcry | Tier-2 Ultimate Warcry |
| :--- | :--- | :--- |
| Duration | `45` cs (`0.45s`) | `75` cs (`0.75s`); banner `102` cs |
| Screen Wash | None | Edge vignette (`ScreenWash` style `1`), `alpha 58→0` over `36` cs (center kept clear) |
| Shockwave Ring(s) | 1 elliptical ring at `(footX, footY)`: `r 14→88`, `aspectY=0.52`, stroke `2.4→0.8` | 2 concentric rings: primary `r 18→170` (`aspectY=0.50`, `mDoubleRing=true`, `60` cs) + secondary `r 24→260` (`aspectY=0.38`, `72` cs) |
| Light Pillar | None | `LightPillar` at `(footX, footY)`: `w 42→8`, `h=190`, `48` cs, `alpha 0.85→0` |
| Deterministic Shards | `8` shards at `θ_k = k*(π/4) + seedPhase`, `v=2.6 px/tick`, `28` cs | `16` shards at `θ_k = k*(π/8) + 0.19`, alternating `v=2.2 / 4.0`, `42` cs |
| Callout Banner | Floating pill at `(footX, footY-56)`, rising `-22px`, `h=18`, `95` cs (e.g., `"战吼·冰焰爆裂!"`) | Top-center banner `(400, 124)`, `h=26`, `w=clamp(strW+44, 180, 340)`, slides `y=114→124` (`12` cs), holds `65` cs, fades `25` cs (max 1 active; replaces older) |
| Archetype Colors | Frostfire `#56EBFF` · Fortress `#FFD254` · Shadow `#C27CFF` · Artillery `#FF9240` | Brightened rim `#FFF4C8` + archetype dual-tone glow |

### 3.2 `ShadowPhantomRider` (Ghost Afterimage + Phase / Reveal Cues)
- **Phased / Stealth State**:
  - Zombie body opacity: `alpha = 128 + round(26 * sin(age * 0.18))` tinted violet `(168, 96, 255)`.
  - **3 Trailing Afterimages** at `(bodyX + k*14, bodyY + sin(age*0.12 + k*1.1)*3.0f)` for `k=1,2,3`: vertical capsule/glow silhouettes (`EnsureGlowImage` + soft silhouette fill), `Color(156, 78, 255, alpha_k)` with `alpha = {95, 58, 30}`.
  - **Ankle Drift Wisps**: `2` orbiting `DrawStarGem` shards (`rx=22, ry=9`, `ω=+0.09 rad/tick`, offset `π`).
- **`"相位!"` (Phase Dash Cue)**:
  - Vertical violet veil ring at origin: `rx 16→34, ry 32→58`, `26` cs, `#C46CFF`.
  - `6` horizontal dash streak lines (`len=24..38px`, fixed offsets `dy = -26 + k*10`).
  - Floating tag `"相位!"` / `"PHASE!"` (`FONT_BRIANNETOD12`, `#DE9EFF`, dark pill backing), rising `-18px` over `65` cs.
- **`"破隐!"` (Reveal / Counter-Play Cue)**:
  - `10` cs bright lavender-white flash restoring body opacity to `255`.
  - Dual flash ring (`#FFE680` inner, `#6DF2FF` outer): `r 10→56`, `32` cs, `mDoubleRing=true`.
  - `8` symmetrical star glints snapping outward (`v=3.0`, `22` cs).
  - Floating tag `"破隐!"` / `"REVEALED!"` (`#FFF08A`, cyan-rimmed pill), rising `-24px` over `80` cs.

### 3.3 `SiegeDemolisher` (Unstable Core Orb + Neutralized vs Detonation)
- **Telegraphed Unstable Core Orb** (anchored at zombie torso `(zx, zy-26)`):
  - `dangerRatio ∈ [0, 1]` drives pulse frequency `0.14 + 0.24 * dangerRatio` and radius `7.0 + 2.5*sin(phase) + 2.0*dangerRatio`.
  - Core: `EnsureGlowImage` + `DrawStarGem`, alternating `#FF6E24` (orange) ↔ `#B842FF` (violet); white-hot center pixel glint when `dangerRatio >= 0.70`.
- **Ground Blast Warning Ring** (at `(zx, footY)`):
  - Segmented/dashed `DrawRadiantRing` (`12` ticks, `rx=92, ry=46`), color lerping from amber `(255, 168, 48, 95)` to urgent crimson `(255, 48, 68, 195)` at `dangerRatio >= 0.65`.
  - Inner translucent danger fill pulsing at `alpha = 20 + 48 * dangerRatio * (0.5 + 0.5*sin(phase))`.
- **Safely Neutralized Cue (`"核心拆解!"` — Frost/EMP/Execute Counter)**:
  - Core implodes `r: 18→2` over `18` cs (zero screen shake).
  - Clean emerald-cyan ring: `#38F2A8` inner + `#6CE8FF` outer, `r 8→72`, `38` cs.
  - `10` upward mint/cyan shards (`vy = -1.1 - 0.18*(k%3)`, `xOffset = -20 + k*4.4`).
  - Floating tag `"核心拆解!"` / `"DEFUSED!"` (`#6AFFC8`, emerald pill), `90` cs.
- **Detonation Cue (`"核爆!"` — Failure Explosion)**:
  - `ScreenWash` style `0` crimson-orange pulse (`rgba(255, 48, 36, 92)→0`, `28` cs) + deterministic micro camera shake `sin(age*1.9)*exp(-age*0.12)*4.0f` for `18` cs.
  - Triple-layer blast ring (`rx 20→140, aspectY=0.52`, `46` cs): inner `#FFF0C2`, mid `#FF3850`, outer `#9B28FF`.
  - `16` radial ember shards + `6` expanding smoke puffs (`mShape=5`) at exact `k*(π/3)` angles.
  - Floating tag `"核爆!"` / `"DETONATION!"` (`#FF5868`, amber-rimmed pill), `100` cs.

---

## 4. Pixel-Occupancy Zero-Overlap Proof Matrix (`800×600`)

| New Element | Rect `(x0..x1, y0..y1)` | SeedBank `(0..666, 0..87)` | Top-Right `(708..792, 40..126)` | Bottom Bar `(186..576, 528..596)` | CoinBank / FlagMeter | HeroBanner `(90..710, 92..118)` |
| :--- | :--- | :---: | :---: | :---: | :---: | :---: |
| Relic Draft Modal | `(56..744, 92..508)` | Clear (`5px` Y gap) | Hidden while open | Clear (`20px` Y gap) | Hidden/Behind dim | Hidden while open |
| Relic Mini-Strip | `(8..242, 90..112)` | Clear (`3px` Y gap) | Clear (`466px` X gap) | Clear (`416px` Y gap) | Clear (`>450px` Y gap) | Hidden when `mHeroSelectMode` |
| Synergy Bond Strip | `(708..792, 132..232)` | Clear (`45px` Y gap) | Clear (`6px` Y gap) | Clear (`296px` Y gap) | Clear (`>318px` Y gap) | Clear (`14px` Y gap) |
| Synergy Tooltip | `(440..700, 90..516 max)` | Clear (`3px` Y gap) | Clear (`8px` X gap) | Clear (`12px` Y gap) | Clear (`>34px` Y gap) | Suppressed on `mHeroSelectMode` |
| Tier-2 Warcry Banner | `(230..570 max, 111..137)` | Clear (`24px` Y gap) | Clear (`138px` X gap) | Clear (`391px` Y gap) | Clear (`>413px` Y gap) | Suppress/defer if `mHeroSelectMode` |

---

## 5. Minimal Integration Contract Deltas (For Downstream Squads)

- **`Board.h` / `Board.cpp` (`pvz-board-core` / `pvz-ui-widgets`)**:
  - Modal state: `bool mShowRelicDraftModal`, `bool mRelicDraftSavedPauseState`, `int mRelicDraftOpenAge`, `int mRelicDraftWave`, `std::array<int, 3> mRelicDraftChoices`, `int mPinnedRelicPipIdx`, `int mPinnedSynergyIdx`, `int mPinnedSynergyTimer`.
  - Render hooks inside `Board::DrawUITop`: draw `DrawSynergyBondStrip` + `DrawRelicMiniStrip` alongside `DrawTopRightQuickControls` (when `!mShowCodexOverlay && !mShowRelicDraftModal`); draw `DrawRoguelikeDraftModal` at the same topmost modal slot as `DrawCodexOverlay`.
  - Input priority: `mShowRelicDraftModal` intercepts mouse/touch/keys (`1/2/3`, `0`/`Esc`) ahead of `mShowCodexOverlay`, Skill Bar, and Lawn.
- **`LevelingVfx.h` / `LevelingVfx.cpp` (`pvz-animation-effects` / `pvz-graphics-renderer`)**:
  - Add zero-RNG helpers: `DrawRelicIcon(g, archetype, relicId, cx, cy, radius, phase)`, `DrawSynergyIcon(g, bondIdx, cx, cy, radius, phase, tier)`, `SpawnWarcryVfx(x, y, tier, archetypeColor)` (or deterministic stateless draw helper), `DrawPhantomAfterimages(...)`, `DrawDemolisherCoreAndRing(...)`.
  - Reuse existing `TriBatcher`, `EnsureWhiteImage`, `EnsureGlowImage`, `DrawRoundedPanel`, `DrawStarGem`, `DrawHeroCrown`, `DrawRadiantRing`, `DrawLightBeam` — **zero new `ResourceId`s, zero new shaders, zero `.pak` dependencies**.
- **`.v4` Save (`pvz-save-demo`)**: Only persistent draft/relic IDs and synergy state need new TLV fields; pure visual timers (`mRelicDraftOpenAge`, pinned tooltip timers, afterimage phases) stay transient.
