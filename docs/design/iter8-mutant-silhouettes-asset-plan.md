<!-- SPDX-License-Identifier: LGPL-3.0-or-later -->

# M8 Wave 1 Clean-Room Asset & Mutant Silhouette Plan (`feat-m8-boss-r4f0`)

- **Owner**: `pvz-asset-pipeline` (Upgraded v2)
- **Status**: Phase 1 Spec — Windows PC-First (**No C++ edits in this wave**)
- **License / IP**: Strictly clean-room `LGPL-3.0-or-later`. Zero PopCap/EA copyrighted art, audio, `.reanim`, or `LawnStrings.txt` committed.
- **Renderer Parity**: Dual GLSL ES 1.00 (iOS/Android/ANGLE/WebGL) & GLSL 1.20 (Desktop GL 2.1). Zero new shaders required.
- **Determinism**: Zero RNG (`Sexy::Rand`/`MTRand`/`rand`) and zero wall-clock calls; driven strictly by `mBoard->mMainCounter` (live) or `mApp->mAppCounter` (Almanac showcase).

---

## 1. Current Codebase & Asset Audit (Verified)

### 1.1 `assets/fusions/` Inventory & Alpha Gate
| Subset | Count | Dimensions | Disk Size | SHA-256 Match w/ `build/assets/fusions/` | Alpha Gate |
| :--- | :---: | :---: | :---: | :---: | :--- |
| `sprite_01..29.png` | 29 | `160×160` | `892,813 B` (`871.9 KB`) | **100% Match** | **29/29 PASS** — transparent `(0,0,0,0)` corners; safe for Almanac wells, HUD & Zen Conservatory pots |
| `fusion_01..29.png` | 29 | `128×128` | `555,301 B` (`542.3 KB`) | **100% Match** | **17/29 OPAQUE corners** (e.g. `fusion_01.png`, `fusion_14.png` = `(194,232,245,255)`); **FORBIDDEN** for lawn/grid/Almanac transparent cutouts |
| **Total** | **58** | — | **`1,448,114 B` (`1,414.2 KB`)** | **100% Match** | Loaded via `VfxManager::EnsureFusionPortrait/Sprite` (`src/Lawn/System/LevelingVfx.cpp:4393-4485`) |

> [!NOTE]
> `FusionRig::DrawLiveFusedPlant` (`src/Lawn/System/FusionRig.h:43-53`, `FusionRig.cpp:1901`) gives all 21 fused/ultimate plants live bone-locked behind/front overlays with scoped style restoration (`ScopedReanimStyle`), `TriBatch`, and `GetTrackBoneMatrix`. **Zombies have no equivalent rig module yet.**

### 1.2 Critical Visual & Almanac Gaps Found (Supervisor Issue Root Causes)
1. **Almanac Renders Plain Vanilla Zombies for Mutants #6 & #7**:
   - `AlmanacDialog::SetupZombie()` (`src/Lawn/Widget/AlmanacDialog.cpp:478-482`) sets `mZombie->mBoard = nullptr` and `ZOMBIE_WAVE_UI`.
   - `Zombie::DrawReanim` (`src/Lawn/Zombie.cpp:7038, 7089`), `Zombie::DrawShadow` (`Zombie.cpp:11476`), and `Zombie::Draw` → `DrawLevelOverlay` (`Zombie.cpp:7813`) **all gate on `mBoard && mBoard->IsLevelSystemActive()`**.
   - Result: Official Almanac **`变异精英 (7)`** (`AlmanacDialog::DrawCustomZombies`, lines `997-1160`) shows untinted vanilla Polevaulter & Jack-in-the-Box sprites with **no cloak, no phantom eyes, no lance aura, no demolition harness, and no `DrawDemolisherCoreAndRing`**.
2. **Flat Tint Only in Live Combat**:
   - `ShadowPhantomRider` (#6) only gets a purple-cyan tint (`Zombie.cpp:7145-7158`), ground ring (`Zombie.cpp:966-982`), and 3-copy trailing silhouettes when `mMutantPhase == 1` (`LevelingVfx::DrawPhantomAfterimages`, `LevelingVfx.cpp:6550`). **Zero persistent hooded silhouette or scythe-lance aura while visible (`mMutantPhase == 0`).**
   - `SiegeDemolisher` (#7) has **no case** in `DrawMutantGroundAuraRing` (`Zombie.cpp:916-982`), only a flat orange tint (`Zombie.cpp:7159-7171`), and `DrawDemolisherCoreAndRing` (`LevelingVfx.cpp:6654`, invoked from `Zombie::DrawLevelOverlay`, `Zombie.cpp:12984-12996`) draws the plasma orb at a **fixed offset `(footX, footY - 26)`** instead of tracking the zombie's torso/back bone — causing drift during walk bob, crouch, lunge, or death tilt.
3. **Almanac Grid Thumbnails Have Zero Mutant Identity**:
   - `DrawCachedZombieThumbnail` (`AlmanacDialog.cpp:255-305`, called at line `1044`) renders raw cached vanilla zombies with no silhouette corner glyph or color vignette distinguishing #6/#7 (or #1–#5) at a glance.
4. **All 6 Real Spawn Host Rigs Must Be Covered (`src/Lawn/Board.cpp:7655-7676`)**:
   - `ShadowPhantomRider` (#6): `ZOMBIE_POLEVAULTER`, `ZOMBIE_DOLPHIN_RIDER`, `ZOMBIE_DANCER`.
   - `SiegeDemolisher` (#7): `ZOMBIE_FOOTBALL` (35% roll), `ZOMBIE_JACK_IN_THE_BOX`, `ZOMBIE_DIGGER`.
5. **CN Badge Label Alignment**:
   - Live C++ (`src/Lawn/System/LevelingSystem.cpp:854`, `src/Lawn/Zombie.cpp:379`) uses `"幽灵" / "PHM"` for `ShadowPhantomRider` (whereas `docs/design/iter7-roguelike-synergy-warcry.md` wrote `"幽影"`). Keep **`"幽灵" / "PHM"`** locked across all UI/overlays/Almanac so live badges match design copy 1:1.

---

## 2. Mutant Silhouette & Bone-Attached Overlay Architecture (`ZombieRig` Pattern)

Mirror `FusionRig.cpp` by introducing a clean-room procedural overlay module (e.g. `src/Lawn/System/MutantRig.h/.cpp`, or a dedicated helper namespace inside `LevelingVfx`) with **zero external PNG requirement** for 60fps silhouettes, plus optional transparent alpha PNG accents in `assets/m8/mutants/` (see §4).

### 2.1 Shared Lifecycle, Clip, Stealth & Performance Contract
- **Dual Activation Gate** (fixes Almanac blind spot without altering gameplay rules or `.dmo` determinism):
  ```cpp
  const bool aMutantVisualsActive =
      (mBoard && mBoard->IsLevelSystemActive()) ||
      (mFromWave == Zombie::ZOMBIE_WAVE_UI);
  const uint32_t aTicks = mBoard ? static_cast<uint32_t>(mBoard->mMainCounter)
                                 : (mApp ? mApp->mAppCounter : 0u);
  const float aTimeSec = static_cast<float>(aTicks) * 0.01f
      + static_cast<float>(mRow * 17 + static_cast<int>(mMutantType) * 11) * 0.37f;
  ```
- **Draw Insertion Points (in `Zombie::DrawReanim`, `src/Lawn/Zombie.cpp:7198-7262`)**:
  - **Behind Layer** — immediately *before* `aBodyReanim->DrawRenderGroup(g, theBaseRenderGroup)` (and inside the existing `mClipHeight` clip rect so pool submersion & Almanac stage clip cleanly!).
  - **Front Layer** — immediately *after* `RENDER_GROUP_OVER_SHIELD` / `RENDER_GROUP_ZOMBATAR_HEAD` and *before* `g->ClearClipRect()`.
- **Stealth / Status Safety**:
  - `GAMEMODE_CHALLENGE_INVISIGHOUL`: `Zombie::Draw` (`Zombie.cpp:7774`) already skips `DrawReanim` unless `mFromWave == ZOMBIE_WAVE_UI` — bone-attached layers automatically stay invisible! Ground ring & core hazard floor in `DrawLevelOverlay` keep checking `IsZombieHiddenForOverlay(this)` (`Zombie.cpp:12877`).
  - `PHASE_ZOMBIE_BURNED`: skip colored emissive overlays (render silhouette ash-dark or suppress).
  - `mZombieFade >= 0`: multiply all overlay alphas by `clamp(255 * mZombieFade / 10, 0, 255) / 255.0f`.
  - `mMindControlled`: shift cyan/amber hostility cues toward violet-magenta (`Color(196, 108, 255)`) so hypnotized allies never look hostile!
  - `mInPool`: clip lower cloak/harness tails cleanly at the waterline (`theDrawPos.mClipHeight`).
- **Bone Resolution Helper (`Reanimation::GetTrackBoneMatrix`, `src/PvzpLib/Reanimator.h:234`)**:
  - Reuse `PoseFromMatrix` / `BoneLocal` math from `FusionRig.cpp:715-780` with `FindTrackIndexOptional` (never throws/asserts on missing tracks).
  - **Per-host track mapping table** (verified track names from `src/Lawn/Zombie.cpp`):

| Mutant | Host `ZombieType` | Primary Head Anchor | Torso / Back Anchor | Weapon / Accent Anchor | Fallback Offset (if track absent) |
| :--- | :--- | :--- | :--- | :--- | :--- |
| **`ShadowPhantomRider` (#6)** | `ZOMBIE_POLEVAULTER` | `anim_head1` | `Zombie_body` | `Zombie_polevaulter_pole` (fallback `Zombie_polevaulter_outerarm_lower`) | Head `(36, 22)`, Torso `(42, 54)` |
| **`ShadowPhantomRider` (#6)** | `ZOMBIE_DOLPHIN_RIDER` | `anim_head1` | `Zombie_body` | `Zombie_dolphinrider_outerarm_upper` | Head `(38, 24)`, Torso `(46, 56)` |
| **`ShadowPhantomRider` (#6)** | `ZOMBIE_DANCER` | `anim_head1` | `Zombie_body` | `Zombie_outerarm_lower` / `Zombie_outerarm_hand` | Head `(38, 20)`, Torso `(42, 52)` |
| **`SiegeDemolisher` (#7)** | `ZOMBIE_FOOTBALL` | `anim_head1` | `Zombie_body` | `Zombie_football_leftarm_upper` | Head `(34, 24)`, Torso `(46, 56)` |
| **`SiegeDemolisher` (#7)** | `ZOMBIE_JACK_IN_THE_BOX` | `anim_head1` | `Zombie_body` | `Zombie_jackbox_outerarm_lower` | Head `(36, 24)`, Torso `(42, 54)` |
| **`SiegeDemolisher` (#7)** | `ZOMBIE_DIGGER` | `anim_head1` | `Zombie_body` | `Zombie_digger_pickaxe` (fallback `Zombie_digger_outerarm_upper`) | Head `(38, 24)`, Torso `(44, 56)` |

- **Render Budget**: Single `TriBatch` (`256`-tri cap, `mWhiteImage` + `mGlowImage` additive pass) per layer → **≤ 2–3 draw calls per mutant zombie**, `~140–220` tris total per elite, **0 extra textures allocated at runtime**. Safe at 60fps even with 12+ simultaneous elites on Android/iOS low-end GPUs.

---

### 2.2 Mutant #6: `ShadowPhantomRider` (`暗影幽灵骑手` / `PHM`)
- **Silhouette Goal**: Instantly readable at 100px zoom-out as a **spectral hooded reaper-rider** — tall swept hood point + billowing tattered violet-indigo cloak + crescent scythe-lance blade glow + piercing cyan eyes.
- **Color Palette (PopCap Flash Cel Style — crisp dark ink contours, NEVER muddy haze)**:
  - Ink Outline: `Color(22, 10, 42, 245)` (`1.1–1.4px` crisp bevelled edge)
  - Cloak Base → Edge: `Color(58, 26, 108)` → `Color(118, 64, 198)` → trailing wisp `Color(168, 112, 255, 0)`
  - Hood Rim / Scythe Edge: `Color(92, 232, 255)` (bright cyan highlight)
  - Phantom Eyes: core `Color(235, 254, 255)`, halo `Color(72, 224, 255)`
- **Layered Bone-Attached Geometry**:
  1. **Behind Layer (pre-`DrawRenderGroup`)**:
     - *Tattered Spectral Cloak* (anchored to `Zombie_body`, `6`-vertex waving cape silhouette swept rightward `+28..+52px`, lower hem split into 3 sine-rippled fangs, fading to `alpha=0`). Phase-blink (`mMutantPhase == 1`) stretches cloak tail `1.35×` and adds cyan rim streak.
     - *Back-Edge Hood Cowl* (anchored to `anim_head1`, pointed reaper hood rising `-18px` above crown and sweeping `+14px` back) so the zombie's outer contour immediately breaks away from standard Polevaulter/Dancer/Dolphin Rider silhouettes!
     - *Additive Spectral Halo* (`mGlowImage`, `rx=28, ry=38, alpha=60` idle / `135` phase).
  2. **Front Layer (post-`DrawRenderGroup`)**:
     - *Hood Visor Rim & Draped Collar* (thin curved hood brow arching over forehead + jagged neck scarf clasp with a glowing cyan diamond pin at chest).
     - *Dual Cyan Phantom Eyes* (anchored to `anim_head1` local offsets `(-7, -3)` and `(+2, -3)` scaled by `mScaleX`, facing left): dark brow shadow + crisp slanted almond eye polygons + `mGlowImage` additive flare + tiny horizontal velocity glint during `mMutantPhase == 1`. (Staggered `mMutantStaggerTimer > 0` flickers eyes dim violet so players see the **2s counter-stun**!)
     - *Scythe-Lance Energy Blade* (anchored to weapon track):
       - **Polevaulter**: Curved glowing crescent scythe blade attached to tip of `Zombie_polevaulter_pole` (hidden once pole vaulted/lost → falls back to spectral wrist-lance along `outerarm`).
       - **Dolphin Rider**: Spectral cyan fin-crest & spear-tip along `outerarm` / dolphin bow.
       - **Dancer**: Trailing twin phantom ribbon-blades arcing off `outerarm_hand`.
  3. **Phase-Blink & Counter States**:
     - `mMutantPhase == 1` (Active Shimmer): Keep `aFadeAlpha = 155` ghost body, keep `DrawPhantomAfterimages`, amplify hood rim & scythe blade alpha to `100%`, add crisp horizontal blink slipstream arcs.
     - `mMutantStaggerTimer > 0` (Broken by Frost / GlacialSpike / BloodGloom): Dim cloak to `50%`, shatter ring around hood into floating cyan shards, eyes blink softly.
  4. **Almanac Showcase State (`AlmanacDialog::DrawCustomZombies`)**:
     - Renders **full behind+front hooded cloak, glowing scythe-lance, cyan phantom eyes, and subtle idle ground ring** on the live animated `mZombie` (no `mBoard` needed!).
     - Adds a clean **2-layer mini vector glyph** (`16×16` hooded crescent icon) inside the top-right corner of the `76×76` `IMAGE_ALMANAC_ZOMBIEWINDOW` thumbnail card.

### 2.3 Mutant #7: `SiegeDemolisher` (`重装爆破先锋` / `DML`)
- **Silhouette Goal**: Instantly readable as a **walking volatile munitions rig** — thick riveted iron shoulder/chest X-harness + twin bolted rear fuel/plasma canisters + pulsing crimson-amber blast core mounted dead-center on the chest/back + rotating hazard beacon dome above the back shoulder.
- **Color Palette (PopCap Flash Cel Style)**:
  - Ink Outline: `Color(34, 16, 18, 248)` (`1.1–1.4px`)
  - Harness Steel: `Color(78, 72, 76)` → lit bevel `Color(126, 114, 112)` + brass rivets `Color(238, 198, 96)`
  - Hazard Stripe Accent: alternating `Color(255, 196, 48)` / `Color(38, 28, 30)` chevron bands
  - Armed Core / Beacon: `Color(255, 118, 52)` ↔ `Color(255, 42, 66)` pulsing faster as HP drops (`charge = 1 - bodyHP/maxHP`)
  - Defused / Magnet-Stripped Core (`mMutantPhase != 0`): quenched steel + safe mint-cyan `Color(56, 242, 168)` / `Color(108, 232, 255)` (NO alarming red!)
- **Layered Bone-Attached Geometry**:
  1. **Behind Layer (pre-`DrawRenderGroup`)**:
     - *Rear Demolition Backpack & Twin Canisters* (anchored to `Zombie_body`, offset `(+14, -6)`): angled matte-iron frame rising above shoulder with two banded amber-crimson cylinders (protruding past the zombie's back contour for an unmistakable bulky silhouette even on slim `ZOMBIE_DIGGER` or `ZOMBIE_JACK_IN_THE_BOX`!).
     - *Shoulder Hazard Warning Beacon Dome* (anchored above backpack `(+12, -26)`): small dark socket + domed amber/crimson glass lens + rotating dual-cone lighthouse sweep (`mGlowImage` additive fan, `±35°`, speed escalates from `2.2 rad/s` armed → `7.5 rad/s` critical `<35% HP`; **extinguished/steady mint** when `mMutantPhase != 0`).
  2. **Front Layer (post-`DrawRenderGroup`)**:
     - *Bolted Cross-Chest Harness Straps* (anchored to `Zombie_body`): thick diagonal steel X-straps (`halfW=3.4px`, ink-outlined, 4 corner specular `EmitRivet` bolts) + horizontal utility belt band with diagonal yellow/black hazard chevrons.
     - *Bone-Locked Chest Demolition Core Housing* (replaces drifting fixed-offset orb in `DrawDemolisherCoreAndRing`!): octagonal riveted steel cradle (`r=10.5px`) directly over the strap center, framing the pulsing crimson-amber plasma orb + 2 counter-rotating micro orbit arcs + white-hot star glint when `charge >= 0.70`.
     - *Host-Specific Weapon Framing*:
       - **Football**: Adds riveted brass-crimson caution trim across shoulder-pad silhouette + backpack struts clearing helmet.
       - **Jack-in-the-Box**: Replaces/frames crank arm glow near `Zombie_jackbox_outerarm_lower` with a pulsing fuse spark link to chest core.
       - **Digger**: Adds iron harness collar over overalls + glowing ember tip along `Zombie_digger_pickaxe`.
     - *Frost-Defusal State (`mChilledCounter > 0 || mIceTrapCounter > 0` while armed)*: Overlay thin frost-crystal rim arcs across the glass core + ice-blue beacon tint so players visually read **"kill NOW to defuse safely!"**.
     - *Disarmed / Detonated State (`mMutantPhase != 0`)*: Hollow scorched cradle with soft emerald-cyan spark (`SAFE`) and no hazard ring!
  3. **Ground Hazard Ring (`DrawMutantGroundAuraRing`, `Zombie.cpp:916-982`)**:
     - Add `case SiegeDemolisher:` so the **`92×46` elliptical ground warning ring** renders coherently alongside the other 5 mutants in the ground pass (and decouple the chest core from `DrawLevelOverlay` so the core strictly tracks `Zombie_body`!). Keep `DrawLevelOverlay` only for the pill badge / HP bar / row-0 clamping.
  4. **Almanac Showcase State**:
     - Displays the **full rear canister pack, pulsing shoulder beacon, bolted chest X-harness, bone-locked glowing demolition core, and ground hazard ring** on the live animated `mZombie`, plus a crisp **`16×16` hazard-core glyph** inside the `76×76` thumbnail frame.

### 2.4 Optional Clean-Room Raster Accent Pack (`assets/m8/mutants/`)
Procedural `TriBatch` renders sharp resolution-independent silhouettes immediately at Wave 2. Optionally, `pvz-asset-pipeline` may ship **4 ultra-compact transparent alpha cutout PNGs** (`≤ 36 KB` total disk) for hand-illustrated PopCap Flash brush texture if desired — **strictly optional with full procedural fallback**:
- `assets/m8/mutants/phantom_hood_crest.png` (`96×96` RGBA, transparent cutout, `0,0,0,0` corners) — spectral clasp & tattered rune trim.
- `assets/m8/mutants/phantom_thumb_badge.png` (`48×48` RGBA) — hooded scythe icon for Almanac grid / Boss Raid wave preview.
- `assets/m8/mutants/demolisher_core_frame.png` (`96×96` RGBA) — brushed riveted steel bezel overlay.
- `assets/m8/mutants/demolisher_thumb_badge.png` (`48×48` RGBA) — hazard core icon for Almanac grid / Boss Raid wave preview.

---

## 3. M8 Dual-Relic Duo, Boss Raid & Zen Garden Defense Asset Specs

### 3.1 Dual-Relic Duo Icons (`assets/m8/relics/` — Optional Overlay + Procedural First)
M7 already ships pure-procedural `LevelingVfx::DrawRelicIcon` (`LevelingVfx.cpp:5843`, IDs `1..12`) and `DrawSynergyIcon` (`LevelingVfx.cpp:6289`, bonds `0..3`) with zero PNG dependency.
For M8 **Dual-Relic Duo** synergies (pairing 2 qualifying M7 relics into a fused Duo crest), lock a **clean-room composite icon standard**:
- **Primary Path (0 PNGs, Guaranteed Day-1)**: Render a `64×64` (modal) / `28×28` (HUD mini-strip) **Split-Seal Crest** via `TriBatcher`: left hemisphere tinted with Relic A archetype color + right hemisphere tinted with Relic B archetype color, linked by a glowing interlocking golden double-ring (`mGlowImage`), framing **scaled `DrawRelicIcon` glyphs (`r=0.52×`)** on each side and a centered diamond clasp!
- **Optional Custom Cutout Path (`assets/m8/relics/duo_<slug>.png`)**:
  - Size: **`128×128` RGBA transparent PNG**, corners strictly `(0,0,0,0)`, safe padding `10px` around outer bevel, PopCap-style `3px` dark ink outline + glossy top-left specular rim.
  - Budget: `≤ 18 KB/PNG`, max 6 Duo icons (`≤ 108 KB` total disk).
  - Fallback rule: If PNG is missing or `PVZP_LOW_MEMORY` refuses decode, seamlessly fall back to the procedural Split-Seal Crest — **zero blank squares ever**.
- **Localization Hygiene**: Every Duo entry requires matching **CN (≤ 6 CJK chars title, ≤ 2 short lines body) + EN** strings verified against `FONT_BRIANNETOD12` & `FONT_PICO129` CJK glyph coverage.

### 3.2 Zen Garden Specimen Conservatory & Defense Visual Manifest (`assets/m8/zen/`)
Grounded in `docs/design/iter6-modes-garden-integration.md §3.2–3.3` & `ZenGarden::DrawBackdrop` (`src/Lawn/ZenGarden.cpp:2013`):

| Visual Deliverable | Asset Strategy (Clean-Room) | Exact Spec / Alpha & Touch Rules |
| :--- | :--- | :--- |
| **8 Tier-2 Ultimate Specimens** (`14..21`) | **Reuse existing `assets/fusions/sprite_22..29.png`** (`160×160`, 8/8 verified transparent `(0,0,0,0)` corners!) | Drawn centered over native Zen terracotta/gold pots with subtle additive aura ring (`LevelingVfx::DrawRadiantRing`). **Zero `fusion_22..29.png` opaque stickers!** |
| **3 Garden Lighting Themes** | Pure `Graphics` alpha-tint washes in `ZenGarden::DrawBackdrop` (zero PNGs!) | `Sunrise Amber` `Color(255, 198, 112, 26)` · `Moonlit Lantern` `Color(92, 132, 224, 38)` + 3 lantern glow orbs · `Jade Mist` `Color(102, 214, 168, 28)` |
| **Conservatory Crest & Wilted Tag** | Procedural pill + optional `assets/m8/zen/conservatory_crest.png` (`96×96` transparent) | KO'd siege plants show gentle **`"休整 / Resting"`** water-droplet badge (`Color(124, 212, 255)`) above pot — clearable by 1 tap of Watering Can; zero red death crosses or permanent-loss scares |
| **Garden Defense `[护园战 / Defend]` Button** | Procedural rounded PopCap bevel (`DrawRoundedPanel` + crossed-leaf shield icon) | Touch target **`≥ 96×44` virtual px (`≥ 44dp`)**, safe-area aware, hidden during Zen tutorial |
| **Siege / Boss Raid Header Banner** | Pure `LevelingVfx` procedural header (`y=8..54` centered, avoiding SeedBank/Menu overlap) | Displays Wave `1/3..3/3`, Boss Raid phase pips (`P1 狂暴 / P2 冰抗 / P3 物抗`), and active Mutant threat mini-icons (`PHM`, `DML`, `FRP`, `BLK`, `FLG`, `MCH`) |
| **Optional Theme Card Thumbnails** | `assets/m8/zen/theme_{amber,moon,jade}.png` (`128×72` RGBA, rounded frame) | Optional preview swatches for Conservatory selector; falls back to gradient rounded rects |

### 3.3 Asset Manifest File Contract
Add a clean-room JSON/text manifest at **`assets/m8/manifest.json`** (LGPL-3.0-or-later) cataloging every bundled custom overlay PNG (path, `w×h`, `alpha_cutout: true`, `spdx: "LGPL-3.0-or-later"`, `mobile_include: true`, `sha256`). Automated tests/CI verify:
1. No `fusion_*.png` opaque sticker is flagged for transparent grid/lawn slots.
2. Every file listed exists in `assets/` and matches `build/assets/` SHA-256 1:1.
3. Zero PopCap/EA filenames (`main.pak`, `LawnStrings.txt`, `*.reanim`, `*.compiled`, `*.dmo`).

---

## 4. Clean-Room 3-Platform Bundling Plan (PC-First → Mobile Phase 2)

> [!IMPORTANT]
> **Release Cadence Compliance**: Phase 1 builds & verifies **Windows PC only**. Android & iOS wiring below is documented as an exact Phase 2 blueprint (`pvz-mobile-ios-android` + `pvz-platform-build`) and **MUST NOT** be executed until explicit user PC sign-off triggers Phase 2!

### 4.1 Current Bundling Gaps Verified in Build Files
| Platform | Current State | Verified Location | Gap |
| :--- | :--- | :--- | :--- |
| **Windows / Desktop** | Copies `assets/fusions` → `$<TARGET_FILE_DIR>/assets/fusions` | `CMakeLists.txt:333-340` | Needs extension to also copy `assets/m8` once created; clean `assets/fusions` + `assets/m8` SHA-256 check |
| **Android (`arm64-v8a`)** | **EXCLUDED** by `AND NOT ANDROID` | `CMakeLists.txt:333`, `android/app/build.gradle` | No `sourceSets.main.assets` configured; `android/app/src/main/assets/` does not exist; `ImageLib::GetImage("assets/fusions/...")` (`ImageLib.cpp:1141-1149`) checks `gPakInterface` & `Sexy::ResourceFileExists` (needs APK asset sync/extraction or `SDL_IOFromFile` path) |
| **iOS (`arm64`)** | **EXCLUDED** by `AND NOT IOS` | `CMakeLists.txt:317-340`, `ios/build-ios.sh` | Bundles only `LaunchScreen.storyboard` & `Assets.xcassets`; `assets/fusions/` (and future `assets/m8/`) are NOT copied into `pvz-portable.app/Resources/` |
| **CI** | Builds APK (`ci.yml:639`) & unsigned IPA (`ci.yml:734`) | `.github/workflows/ci.yml` | No smoke check asserting custom transparent PNGs are present inside packaged APK/IPA |

### 4.2 Exact Target Bundling Rules (All 3 Platforms)

#### Phase 1 — Windows PC (Immediate Next Wave)
- Extend `CMakeLists.txt:333-340` to copy each clean-room overlay folder (`assets/fusions`, and `assets/m8` when `EXISTS`) to `$<TARGET_FILE_DIR:pvz-portable>/assets/<subdir>` via `copy_directory`.
- Keep **`build/assets/fusions/`** (and future `build/assets/m8/`) synced 1:1 with repo `assets/`.
- Keep `PVZP_LOW_MEMORY` discipline: `VfxManager` lazily loads optional PNGs once (`m*Attempted` guards) and releases cleanly on destruction; procedural silhouettes (`TriBatch`) allocate **0 extra textures**.

#### Phase 2 — Android (`arm64-v8a`, On-Demand After PC Sign-Off)
1. **Lean APK Asset Filter** in `android/app/build.gradle` (saves **`542.3 KB`** by skipping unused opaque `fusion_*.png` stickers while keeping all 29 transparent `sprite_*.png` + optional `assets/m8/`):
   ```groovy
   tasks.register('syncCleanRoomAssets', Sync) {
       from("${rootDir}/../assets") {
           include 'fusions/sprite_*.png'
           include 'm8/**'
       }
       into layout.buildDirectory.dir('generated/cleanroom-assets/assets')
   }
   android {
       sourceSets {
           main {
               assets.srcDirs += [layout.buildDirectory.dir('generated/cleanroom-assets').get().asFile]
           }
       }
   }
   preBuild.dependsOn('syncCleanRoomAssets')
   ```
   *(Double-check Gradle 9 config-cache compatibility matching `android/app/build.gradle:58`!)*
2. **Runtime Read Path**: Verify `Sexy::FileSystem` / `ImageLib::GetImage` can read APK-bundled `assets/fusions/sprite_*.png` via `SDL_IOFromFile` (or copy `assets/fusions` + `assets/m8` once into `getExternalFilesDir(null)` on app launch when version changes — zero interference with user-supplied `main.pak`!).
3. **CI Gate** (`.github/workflows/ci.yml` `build-android` job): assert `unzip -l dist/pvz-portable-android-arm64-v8a.apk | grep -q 'assets/fusions/sprite_29.png'`.

#### Phase 2 — iOS (`arm64`, On-Demand After PC Sign-Off)
1. **Bundle Copy** inside `elseif (IOS)` in `CMakeLists.txt` (or `ios/build-ios.sh` prior to zipping IPA):
   - Copy **only** `assets/fusions/sprite_*.png` + `assets/m8/**` into `"$<TARGET_BUNDLE_CONTENT_DIR:pvz-portable>/assets/..."` (preserving directory structure under `pvz-portable.app/assets/` so `SDL_GetBasePath()` + `"assets/fusions/sprite_XX.png"` resolves directly!).
   - Do **not** mix custom overlays into the user's `Documents/` folder where user-provided `main.pak` lives (clean separation, safe over app updates!).
2. **CI Gate** (`.github/workflows/ci.yml` `build-ios` job): assert `unzip -l pvz-portable-ios-arm64.ipa | grep -q 'Payload/pvz-portable.app/assets/fusions/sprite_29.png'`.

### 4.3 Memory & Disk Budget Summary
| Asset Tier | Disk Size | Peak VRAM (decoded RGBA8888, lazy) | `PVZP_LOW_MEMORY` Behavior |
| :--- | :---: | :---: | :--- |
| Procedural Mutant Silhouettes (#6 & #7) | `0 B` | `0 B` (reuses `4×4` white + `64×64` glow) | Always active, zero overhead |
| Procedural Relic/Duo/Zen UI | `0 B` | `0 B` (reuses `TriBatch` textures) | Always active, zero overhead |
| `assets/fusions/sprite_01..29.png` (`160×160`) | `871.9 KB` | `~2.9 MB` worst-case if all 29 loaded simultaneously | Lazy per-slot load (`EnsureFusionSprite`); typical board loads `≤ 4` (`~400 KB`) |
| `assets/fusions/fusion_01..29.png` (`128×128`) | `542.3 KB` | `~1.9 MB` if all loaded | **Desktop-only legacy**; omit from Android/iOS APK/IPA |
| Optional `assets/m8/**` accent cutouts | `≤ 180 KB` target | `≤ 0.8 MB` worst-case | Lazy load with automatic procedural fallback on miss/low-mem |

---

## 5. Cross-Agent Wave 2+ Execution Handoff Matrix

| Agent | Concrete Deliverable | Exact Files |
| :--- | :--- | :--- |
| **`pvz-animation-effects` / `pvz-combat-zombies`** | Implement `MutantRig` behind/front bone-locked overlays for #6 (`ShadowPhantomRider`) & #7 (`SiegeDemolisher`) across all 6 host zombie types; fix `mFromWave == ZOMBIE_WAVE_UI` visual gate in `Zombie::DrawReanim` & `Zombie::DrawShadow`; add `SiegeDemolisher` ground ring to `DrawMutantGroundAuraRing` and lock chest core to `Zombie_body` | `src/Lawn/System/MutantRig.h/.cpp` (new), `src/Lawn/Zombie.cpp`, `src/Lawn/System/LevelingVfx.cpp` |
| **`pvz-ui-widgets`** | Update `AlmanacDialog::DrawCustomZombies` thumbnails (`16×16` silhouette badges) + ensure live showcase calls `MutantRig` behind/front + idle ground ring cleanly; wire M8 Dual-Relic Split-Seal Crest & Zen `[护园战]` button (`≥96×44` px) | `src/Lawn/Widget/AlmanacDialog.cpp`, `src/Lawn/Board.cpp`, `src/Lawn/ZenGarden.cpp` |
| **`pvz-asset-pipeline`** | Author optional clean-room `assets/m8/` transparent cutout PNGs + `assets/m8/manifest.json`; verify CN/EN string parity (`"幽灵" / "PHM"`, `"爆破" / "DML"`, Duo & Zen copy); sync `assets/` ↔ `build/assets/` | `assets/m8/**`, `docs/design/iter8-mutant-silhouettes-asset-plan.md` |
| **`pvz-platform-build`** | Phase 1: copy `assets/m8` alongside `assets/fusions` in `CMakeLists.txt:333`. Phase 2 (on-demand only): wire mobile bundling gates in `android/app/build.gradle`, `ios/build-ios.sh`, `.github/workflows/ci.yml` | `CMakeLists.txt`, `android/app/build.gradle`, `ios/build-ios.sh`, `.github/workflows/ci.yml` |
| **`pvz-test-engineer` / `pvz-qa-verifier`** | Add asset alpha/SHA-256/clean-room manifest test + visual smoke check for Almanac `变异精英 (7)` (#6 & #7 silhouettes), live 6-host bone anchoring, `Invisighoul` hiding, and `mMindControlled` tint flip | `tests/*` |

## 6. Acceptance Checklist (Wave 2 Gate)
- [ ] `ShadowPhantomRider` (#6) shows unmistakable hooded cloak + scythe-lance aura + cyan eyes on **all 3 hosts** (`Polevaulter`, `DolphinRider`, `Dancer`) in **both** live combat AND Almanac `变异精英 (7)`.
- [ ] `SiegeDemolisher` (#7) shows bolted chest X-harness + twin rear canisters + pulsing beacon + bone-locked chest core (no walk-bob drift!) on **all 3 hosts** (`Football`, `Jack-in-the-Box`, `Digger`) in **both** live combat AND Almanac `变异精英 (7)`.
- [ ] Defused/staggered/frost-chilled/mind-controlled states visibly transform silhouette cues without opaque stickers or muddy glow washout.
- [ ] `Invisighoul` hides bone overlays and ground hazard rings when invisible; `PHASE_ZOMBIE_BURNED` suppresses emissive colors.
- [ ] All `assets/` cutouts pass `(0,0,0,0)` alpha corner check, SPDX `LGPL-3.0-or-later`, zero PopCap/EA files, and 1:1 SHA-256 match with `build/assets/`.
