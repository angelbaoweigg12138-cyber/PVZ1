<!--
Copyright (C) 2026 Zhou Qiankang <wszqkzqk@qq.com>
SPDX-License-Identifier: LGPL-3.0-or-later
-->

# Iteration #6 Visual, Animation & VFX Overhaul Plan — Hybrid Reanim-Bone Rig System

| Metadata | Value |
| :--- | :--- |
| **Document ID** | `ART-TECH-006` (Iteration #6 Visual & Animation Track) |
| **Status** | Ready for Phase 1 Implementation (Windows PC First) |
| **Owner** | `pvz-lead-presentation` (with `pvz-asset-pipeline`, `pvz-animation-effects`, `pvz-graphics-renderer`, `pvz-combat-plants`, `pvz-test-engineer`) |
| **Companion GDD** | [`docs/design/iter6-multistage-fusion-tree.md`](iter6-multistage-fusion-tree.md) (`GDD-EPIC-006`) |
| **Clean-Room Policy** | **100% Clean-Room** — zero ripped, traced, copied, or decompiled assets/code from PopCap/EA or any third-party mod (*PvZ Fusion Edition* or otherwise). Grounded strictly in public 2D Flash/skeletal animation principles and PvZ-Portable's existing LGPL-3.0-or-later codebase. |
| **Persistence Impact** | **Zero `.v4` / `.dmo` v8 wire-format changes** (no new fields on `Reanimation`, `ReanimatorTrackInstance`, or `Plant`; cosmetic-only RNG kept strictly inside `VfxManager::mCosmeticRng`). |
| **Target Cadence** | Phase 1: Windows PC first (cross-platform C++20, dual GLSL ES 1.00 / 1.20 safe, `PVZP_LOW_MEMORY` aware). Android/iOS APK/IPA sync waits for explicit user Phase 2 trigger. |

---

## 1. Executive Summary

User feedback is unambiguous: our fused plants currently look **stiff and lifeless** compared to crisp multi-part animated lane-defense plants — both while **idling** (no zombies) and while **attacking** (windup, firing snap, recoil, muzzle/trail/impact VFX).

**Root Cause in One Sentence**: `Plant::Draw` currently hides the entire articulated PopCap `Reanimation` hierarchy and substitutes a **single flat `160×160` PNG sliced into 5 horizontal UV strips** (`LevelingVfx::DrawAnimatedFusionPlant`), throwing away bone pivots, blinking eyelids, independent multi-head swaying, jaw snapping, catapult whip-arms, damage states, and accurate muzzle positions — while still paying the CPU cost to tick the hidden skeleton every frame.

**Recommended Clean-Room Solution**: Replace the single-PNG strip deformer with a **Hybrid Reanimation-Bone Rig System (`FusionRig`)**:
1. **Mode 1 — Bone-Synced Multi-Part Clean-Room Overlays (Default for all 13 Tier-1 + most Tier-2 fusions)**: Keep the host plant's live native `Reanimation` (`mBodyReanimID`, `mHeadReanimID[1..3]`, `mBlinkReanimID`) driving **60fps-interpolated authentic bone transforms** (sway, blink, cheek-puff, recoil, jaw bite/chew, catapult whip-arm, staggered 3-head rhythm), and attach **clean-room layered parts** (head crest, petals, helmet, flame tongues, armor bands, crystal spikes, eyes/brows/eyelids, glowing payload) to exact native track matrices via a new **read-only, save-safe bone query API** — **never pasting two whole plants together** and **never storing unmanaged `MemoryImage*` inside `ReanimatorTrackInstance::mImageOverride`**.
2. **Mode 2 — Optional Sidecar Clean-Room `.reanim.xml` Bank (Showcase Tier-2 Ultimates)**: For flagship multi-part evolutions whose silhouettes diverge far beyond any single vanilla skeleton (`UltimateFrostfireMelon`, `UltimateSolarCannon`, `UltimateIronDevourer`), load 100% original multi-track `.reanim.xml` definitions from `assets/fusions/reanim/` into a dedicated `FusionReanimBank` outside `gLawnReanimationArray` / `ReanimationType` so `.v4` enums remain untouched.
3. **Cohesive VFX Chain**: Replace hardcoded muzzle coordinates (`mX + 64, mY + 32`) with **exact bone-anchored muzzle emitters**, align projectile trails to `mRotation` on lobbed arcs, add live elemental secondary motion (flickering `BlueTorch` flame tongues + passing-pea ignition flare, charging sun core bloom, ground glow decals, per-crystal spike stab waves), and pack clean-room parts into a `PVZP_LOW_MEMORY`-safe atlas.

---

## 2. Honest Forensic Diagnosis of Current Codebase & Assets

Every defect below was verified directly in our own source files and clean-room PNG assets (`assets/fusions/sprite_01..21.png`):

| # | Defect | Exact Evidence in Our Code / Assets | Visual Symptom Observed by Player |
| :--- | :--- | :--- | :--- |
| **D1** | **Native `Reanimation` Completely Discarded** | `src/Lawn/Plant.cpp` L4993–5080: `aDrewAnimatedFusion` returns `true` and skips `aBodyReanim->Draw(g)` entirely, yet `Plant::UpdateReanim()` (L3348–3412) still updates `aBodyReanim` every tick — and `Plant::UpdateReanimColor()` (L3257–3260) tints the invisible skeleton. | Loses 100% of native squash-stretch, articulated stems, catapult arms, multi-head independence, blinking, and damage cracks while wasting CPU. |
| **D2** | **Single Flat PNG Sliced into 5 Horizontal Strips** | `src/Lawn/System/LevelingVfx.cpp` L3593–3596: `kRigBands = 5`, `kUStops = {0.0, 0.22, 0.31, 0.40, 0.48, 1.0}`. One static `160×160` PNG (`assets/fusions/sprite_*.png`) is deformed as a vertical ribbon. | Reads like a wobbly cardboard cutout / paper sticker rather than a jointed cartoon character. Zero parallax between petals, head, eyes, collar, and stem. |
| **D3** | **Zero Facial Life (No Blink, Brow, Mouth, or Cheek-Puff)** | Eyes, brows, and mouths are baked permanently open into every `sprite_01..21.png`. `mBlinkReanimID` (`Plant.cpp` L3953–4027) is never visible on fused plants. | Blank, glassy "dead mannequin" stare during idle; zero cheek inflation or mouth widening before/during shots. |
| **D4** | **Static Projectile Baked Inside `SunPea` Mouth** | Inspected `assets/fusions/sprite_01.png` (`160×160`): a bright yellow pea orb is **permanently painted inside the muzzle barrel**. | Breaks anticipation & release readability — the gun looks constantly jammed/frozen even when idle or right after firing. |
| **D5** | **One-Size-Fits-All `kNeckU = 0.48` Anatomy Split Breaks Non-Peashooters** | Inspected `sprite_06`, `sprite_08`, `sprite_09`, `sprite_13`, `sprite_18`, `sprite_20` against `LevelingVfx.cpp` L3573 (`aIsLowRooted` only covers slots `8, 9, 11, 12` base IDs): | • **`FrostThreepeater` (`sprite_20.png`)**: Horizontal slice at `u=0.48` cuts straight across the **lower/middle heads**, locking all 3 heads into one rigid slab.<br>• **`IronChomper` (`sprite_06.png`)**: Jaw cannot open/snap/chew; only rocks ±`0.055 rad` with mouth permanently gaping.<br>• **`BlueTorch` (`sprite_18.png`)**: Solid wooden trunk bends like a rubber stem; painted blue flames sit **completely frozen**.<br>• **`SunShield` (`sprite_13.png`)**: Armored nut sways like a flower stem; zero crack progression at 66%/33% HP; sunflower face frozen.<br>• **`MagmaMelon` (`sprite_09.png`)**: Treated as low-rooted hop (`aPeakHop = 6.2f`); catapult arm and blue frostfire melon are **glued flat** to the shell with zero whip-arm launch or empty-basket regrow.<br>• **`FrostSpike` (`sprite_08.png`)**: ~55% of the `160×160` canvas is blank sky above the spikes; entire strip just squashes flat as one block with zero per-crystal stab wave. |
| **D6** | **Hardcoded Muzzle Burst Origin** | `src/Lawn/Plant.cpp` L5634–5637: `SpawnMuzzleBurst(mX + 64.0f, mY + 32.0f, ...)` ignores `GetPeaHeadOffset()`, `Threepeater`'s 3 lanes, `SplitPea`'s rear head, `Melon`'s catapult apex, and `Chomper`'s bite reach. | Sparks and puff rings pop out of empty mid-air or wrong heads — severing perceived fire punch. |
| **D7** | **Linear Windup & Simultaneous Multi-Head Recoil** | `src/Lawn/Plant.cpp` L5024–5029: `mWindup = 1 - mShootingCounter / aMaxWind` is linear, and one scalar `mFusionAttackAnimTimer` drives the entire plant (`Threepeater` fires 3 staggered lanes using one timer). | Lacks crisp Flash anticipation curve (slow gather → snappy hold → whip release → damped settle) and independent head reactions. |
| **D8** | **Static Fallback When Clipping Viewport Edge** | `src/Lawn/System/LevelingVfx.cpp` L3898–3930: `if (aMeshFullyInClip)` falls back to un-deformed `g->DrawImage(aImg, aDstRect, aSrcRect)` whenever **even 1 px** crosses the clip boundary. | Instant jarring snap from animated to frozen static PNG during camera pan / scrolling / edge placement. |
| **D9** | **Trail Alignment & Flat Lighting** | `src/Lawn/Projectile.cpp` L1549–1627 draws `DrawProjectileTrail` horizontally **before** `mRotation` / `PvzpScaleRotateTransformMatrix`; `LevelingVfx.cpp` L3835 draws aura bloom only when charging/overdrive/hero. | Lobbed `MagmaMelon` trails point strictly left instead of along its flight tangent; idle plants lack subtle ambient breathing glow, ground contact lighting, and `BlueTorch` pea-ignition flash. |
| **D10** | **Unpurged Standalone PNG Memory Footprint** | `src/Lawn/System/LevelingVfx.cpp` L4376–4421 (`EnsureFusionSprite`) loads individual `160×160` PNGs with `mPurgeBits = false` forever (21 existing + 8 Tier-2 = 29 textures, ~3 MB uncompressed RAM + 29 separate texture binds, breaking `PVZP_LOW_MEMORY` discipline). | Causes unnecessary texture-switch overhead on mobile/GLES2 and violates `PVZP_LOW_MEMORY` purging expectations. |

---

## 3. Public 2D Flash / Reanim Animation Principles Applied

Applying classic 2D Flash / skeletal animation principles (what makes classic *PvZ* and high-craft community fusion art feel alive — strictly from public animation craft, zero third-party asset inspection):

1. **Hierarchical Pivot Bones Over Mesh Ribbons**: Rigid parts (head, jaw, helmet, shield crest, eyes, catapult basket, melon) **rotate/scale cleanly around anatomical joints** (neck bulb, jaw hinge, arm elbow, root base) with **zero mid-face stretching**. Only slender flexible parts (stems, leaves, tassels, flame tongues) bend/lag.
2. **Living Idle (No Zombies Present)**: Idle is *never* static. Plants run layered out-of-phase loops:
   - *Primary*: gentle root-planted sway + subtle breathing squash-stretch (volume-preserving `scaleX * scaleY ≈ 1.0`).
   - *Secondary / Follow-Through*: attached petals, ice shards, helmet plumes, and floating orbs **trail 60–140 ms behind** the head bone using a tiny 1D/2D spring damper.
   - *Micro-Expression Beats*: randomized natural blinks (single, occasional double-blink or twitch, never synchronized across plants), brow tension shift when zombies enter the lane (**Idle Calm → Alert Ready**!), subtle pulsing inner core / flickering flames.
3. **4-Beat Attack Choreography**:
   - **Anticipation** (ease-in pull-back, cheek-puff swell, jaw gape, catapult wind-down, flame flare inhale) — telegraphs power *before* spawn.
   - **Release / Snap** (2–4 cs fast snap forward, overshoot scale, muzzle lip flare, crisp muzzle ring + directional streaks anchored right on the barrel bone).
   - **Follow-Through & Recoil** (opposite-phase secondary lag on crest/petals/flames, recoil kickback, brief **empty basket** for catapults).
   - **Damped Settle** (critically/slightly underdamped spring back to idle — plus progressive melon regrow or swallow/digest bob).
4. **Elemental Readability & Grounding**:
   - Ground contact shadow pulses softly with hop height / breath scale (crucial for grounded weight on `FrostSpike`, `MagmaMelon`, `BlueTorch`, `SunShield`).
   - Cohesive 3-stage elemental palette from **muzzle → projectile trail (tangent-aligned!) → impact burst → lingering floor/frost/ember glow**.
   - **Visual Honesty**: Every parent ingredient's signature feature is *physically alive* (no baked projectile inside mouth; no static flames; no unbroken shield at 10% HP).
5. **Crisp Silhouette & Resolution Scaling**:
   - Author multi-part clean-room PNGs at **2× logical size** (matching `80–96 px` display cells at `160–192 px` texture density) with **consistent 2–3 px dark-tinted botanical outlines** (dark green/navy/umber — never muddy pure black), upper-left key highlight, soft cel-shade shadow, and clean premultiplied/linear-blend alpha borders (`1–2 px` transparent padding to prevent atlas bleeding).

---

## 4. Target Architecture: Hybrid Reanim-Bone Rig System

### 4.1 Critical Engine & Save-Format Guardrails (Verified in Code)

> [!CAUTION]
> **Do NOT use `Reanimation::SetImageOverride` with unmanaged `VfxManager` `MemoryImage*` pointers!**
> Verified in [`src/Lawn/System/SaveGame.cpp`](../../src/Lawn/System/SaveGame.cpp) L1160–1262 (`.v4` `SyncReanimTrackInstancePortable` calls `SyncImagePortable`) and L3698–3708 (legacy `SyncBytes` + `SyncImage`). Assigning a runtime-loaded custom PNG pointer to `mTrackInstances[i].mImageOverride` would fail serialization, emit dangling pointers on reload, or corrupt saves.

> [!IMPORTANT]
> **Two Existing `Reanimation` Gotchas Caught During Audit**:
> 1. [`src/PvzpLib/Reanimator.cpp`](../../src/PvzpLib/Reanimator.cpp) L957–965: `FindTrackIndex()` logs `"Can't find track"` and returns **`0`** (not `-1`) when a track is missing. Always add/use a non-logging `FindTrackIndexOptional()` returning **`-1`**.
> 2. [`src/PvzpLib/Reanimator.cpp`](../../src/PvzpLib/Reanimator.cpp) L870–895: `GetTrackMatrix()` bakes `+(pivotW * 0.5f, pivotH * 0.5f)` into the matrix *before* `aTransformMatrix`, and shifts by `mShakeX - 0.5f`. Drawing an arbitrary-sized clean-room overlay part with `GetTrackMatrix()` shifts it off-center unless corrected. Our new read-only `GetTrackBoneMatrix()` exposes the **clean un-pivoted bone matrix** `(mOverlayMatrix * aTransformMatrix)` plus original track image center `(pivotCx, pivotCy)` and visibility/alpha.

### 4.2 High-Level Rendering Flow

```mermaid
flowchart TD
    A["Plant::UpdateReanim() (100 Hz tick)<br/>Drives native mBodyReanimID, mHeadReanimID[1..3], mBlinkReanimID"] --> B["Plant::Draw(g)"]
    B --> C{"Is Fusion Active?"}
    C -- "No" --> D["Vanilla aBodyReanim->Draw(g)"]
    C -- "Yes" --> E["FusionRig::DrawFusionPlant(g, plant, slot)"]
    E --> F{"Rig Mode"}
    F -- "Mode 1: Bone-Synced Overlay<br/>(All 13 Tier-1 + compatible Tier-2)" --> G["1. Ground Shadow / Elemental Pool Glow<br/>2. Selective Native Back Tracks (stem/leaves, tinted)<br/>3. Clean-Room Layered Parts x GetTrackBoneMatrix()<br/>4. Secondary Spring Parts (petals/flames/shards)<br/>5. Live Blink / Brow / Mouth Layer (mBlinkReanimID)<br/>6. Additive Flash / Rim / Charge Bloom"]
    F -- "Mode 2: Sidecar .reanim.xml<br/>(Showcase Tier-2 Ultimates)" --> H["FusionReanimBank sidecar instance<br/>(separate from ReanimationType enum!)<br/>Syncs idle/alert/shoot/special state machine"]
    G --> I["Plant::DrawLevelOverlay()<br/>(Crown/Badge/HP/Stats anchored to live head bone!)"]
    H --> I
    G -. "Provides live muzzle bone XY" .-> J["Plant::Fire() -> VfxManager::SpawnMuzzleBurst()"]
    H -. "Provides live muzzle bone XY" .-> J
```

### 4.3 Why This Architecture Wins

| Criterion | Current 5-Band Static PNG | Naive `mImageOverride` | **Proposed Hybrid `FusionRig`** |
| :--- | :--- | :--- | :--- |
| Authentic PopCap idle/shoot/blink/bite/catapult | ❌ None | ⚠️ Limited by native cell UV size & atlas | ✅ **100% live bone + blink + secondary springs** |
| Independent 3-head `Threepeater` | ❌ Sliced cardboard slab | ⚠️ Needs 3 full head sets | ✅ **Exact `anim_head1/2/3` bone binding** |
| Live flames / floating orbs / cracked armor | ❌ Baked static pixels | ❌ Single-image override per track | ✅ **Procedural/layered parts + spring lag + HP tiers** |
| Zero "double-plant pasted on top" look | ✅ Single PNG | ✅ Single track swap | ✅ **Selective track hiding + clean-room anatomy layers** |
| `.v4` Save & Legacy `.dat` Compatibility | ✅ Safe | ❌ **Crashes / dangles `SyncImagePortable`** | ✅ **100% zero save-format changes** |
| `.dmo` v8 Determinism | ✅ Safe | ✅ Safe | ✅ **Cosmetic-only RNG (`mCosmeticRng`)** |
| `PVZP_LOW_MEMORY` & Atlas Batching | ❌ 29 unpurged PNGs | ⚠️ Breaks atlas batching | ✅ **Single shared atlas (`DiscardReloadableBits`)** |
| Windows + Android + iOS Dual-GLSL | ✅ Works | ✅ Works | ✅ **Uses existing `PvzpBltMatrix` / `TriBatcher` / ES 1.00 + GL 1.20** |

### 4.4 Selective Native Track Suppression (No Double-Plant Ghosting!)

In Mode 1, we render only the **exact native tracks** that harmonize with the fusion (tinted smoothly via `mTrackColor` override at draw time only — restored or passed as a draw-parameter struct, never mutating persistent state!), while **replacing** tracks whose clean-room silhouette changed (e.g., head, crown, helmet, flame, basket payload).

- **Option 1A — Pure Clean-Room Full-Rig Parts** (highest crispness & zero PopCap/art-style seam): Draw *every* visible layer (grounded leaf base, curved stem, head, snout, brow/eyelid, crest/petals, armor, flames) from our clean-room `FusionPartsAtlas`, using the **native host `Reanimation`'s live `SexyTransform2D` bone matrices** purely as the skeletal driver! *(Matches our clean-room art direction cleanly because `sprite_01..21.png` already has a cohesive crisp cel-shaded style — splitting those exact designs into articulated parts guarantees 100% uniform line weight and shading!)*
- **Option 1B — Selective Hybrid (Native Body + Clean-Room Attachment)**: Used where the vanilla base body is already perfect and iconic (e.g., `Wall-nut` / `Tall-nut` base body + clean-room armored visor/sun-crest/magnet horns; `Melon-pult` catapult wood arm + clean-room obsidian-crack body & animated frostfire melon payload), drawn **with matching line-weight & palette tinting**.

Both Option 1A and 1B live seamlessly under **one unified `FusionRigDef` table** — each `FusionPartSpec` simply carries `mSource` (`NativeTrack` vs `AtlasPart`) and `mBoneName`!

### 4.5 Secondary Motion Springs (Cosmetic-Only, Zero Gameplay Impact)

Each on-board fused plant can keep a tiny **render-side ephemeral cache** keyed by `PlantID` (generational handle in `board->mLevelVfx`, purged automatically on `Plant::Die` / `Clear` / TTL timeout — **zero new members on `Plant` or `SaveGame.cpp`!**):

```cpp
struct FusionPartSpring
{
    float mAngle = 0.0f;       // Secondary lag angle (rad) — petals, flame sway, plume, visor
    float mAngVel = 0.0f;      // Angular velocity (rad/s)
    float mOffsetX = 0.0f;     // Lag offset (px) — floating shards, magnetic orbs
    float mOffsetY = 0.0f;
    float mVelX = 0.0f;
    float mVelY = 0.0f;
};
```
Updated from the **frame delta of the parent bone's world position/angle** (clamped `dt <= 0.05 s`, zero RNG, deterministic from `mBoardUpdateCounter`!), giving effortless silky follow-through whenever a head nods, recoils, bites, or whips!

### 4.6 Clean-Room Multi-Part Asset Pipeline & `PVZP_LOW_MEMORY` Atlas

- **Source directory** (clean-room overlay, never touches `main.pak`):
  - `assets/fusions/parts/<archetype>_<part>.png` (2× authoring density, e.g. `peashooter_head_icefire.png`, `peashooter_eyelid_icefire.png`, `peashooter_muzzle_lip.png`, `torch_flame_strip_4f.png`, `sun_petal_ring.png`, `chomper_jaw_upper.png`, `chomper_jaw_lower.png`, `melon_frostfire_payload.png`, `spike_crystal_single.png`)
  - Optional Mode 2 sidecars: `assets/fusions/reanim/<ultimate_id>.reanim.xml`
  - Keep `assets/fusions/fusion_01..29.png` strictly for **Codex / portrait cards / tooltips** (never deformed on the lawn!).
- **Atlas Packing**:
  - Offline Python build script (`scripts/pack-fusion-atlas.py`, zero new C++ deps) packs all part PNGs with `2 px` extruded transparent padding into:
    - `assets/fusions/fusion_parts_atlas.png` (`1024×1024` RGBA ≈ `4 MB` GPU texture, or `2× 1024×512` split by Tier-1 / Tier-2 for `PVZP_LOW_MEMORY`)
    - `assets/fusions/fusion_parts_atlas.json` (UV rects, pivot `(px, py)` in logical pixels, bone attachment defaults, cel-strip frame counts)
  - On load: upload texture once, then allow `mPurgeBits = true` (or `DiscardReloadableBits()`) under `#ifdef PVZP_LOW_MEMORY`, cutting steady-state RAM from ~3+ MB uncompressed duplicate buffers to **~0 MB CPU heap + 1 single GL texture bind** for all fused plants on screen!
- **Draw-Order Batching**: All atlas parts on a plant share **one texture handle**, letting `GLRenderer` collapse consecutive `PvzpBltMatrix` / `TriBatcher` draws cleanly.

### 4.7 Exact Clip-Rect Safety (Fixing Defect D8)

Never branch to a static `DrawImage` fallback when a plant touches the viewport edge! `PvzpBltMatrix` already clips cleanly through `g->mClipRect` on both GLES2/GL2.1 and software paths (`Reanimator.cpp` L646 / `GLRenderer`), so **every articulated bone part stays 100% animated even half-clipped at the left/right/top/bottom screen edge**.

---

## 5. Complete Per-Archetype Rig & VFX Blueprint (All 13 Tier-1 + 8 Tier-2)

### 5.1 Tier-1 Fusions (13 Fusions / Visual Slots `1..21`)

| Slot(s) | Fusion (`PlantFusionType`) | Native Host Skeleton | Bound Bones / Tracks | Clean-Room Layered Parts (Back → Front) | Idle Life & Blink | Attack / Special Choreography | Bone-Anchored Muzzle & VFX |
| :--- | :--- | :--- | :--- | :--- | :--- | :--- | :--- |
| `1, 11` | `SunPea` (`1`) — Peashooter / Repeater host | `REANIM_PEASHOOTER` / `REANIM_REPEATER` | `anim_idle`, `anim_stem`, `anim_head_idle`, `anim_face`, `anim_blink` | Leaves, curved stem, **rotating golden petal collar** (spring lag!), **clean-room pea head (NO baked pea!)**, muzzle lip ring, brow/eyelid blink layer, inner sun-core glow | Calm sway + slow counter-rotating petal aura + periodic blink; core gently brightens before sun drop | True cheek-puff windup (`anim_shooting`) → golden snout flash → pea pops out with **no ghost pea left inside**; Repeater fires crisp double-snap! | Barrel tip bone → warm golden puff ring + sun-petal streaks; sun drop spawns radiating petal burst |
| `2, 12` | `ArmorPea` (`2`) — Peashooter / Repeater host | `REANIM_PEASHOOTER` / `REANIM_REPEATER` | `anim_idle`, `anim_stem`, `anim_head_idle`, `anim_face`, `anim_blink` | Leaves, armored collar band, pea head, bolted **Walnut-bronze helmet visor** (secondary rattle!), barrel steel ring, eye/blink under visor | Heavy sturdy bob + subtle helmet glint sweep + fierce low-blink eyes | Recoil kicks helmet slightly back on spring lag; muzzle blast flashes bronze-olive shock ring | Barrel tip bone → metallic knockback sparks + concentric bronze shock ring |
| `3, 13` | `SunShield` (`3`) — Sunflower / Tall-nut host | `REANIM_WALLNUT` / `REANIM_TALLNUT` | `anim_idle`, `anim_face`, `anim_blink` | Base grounded leaves, nut armor shell (**3 HP crack tiers: 100% / 66% / 33%!**), golden headband shield crest, **independent bobbing Sunflower face medallion** with rotating petal halo, top nut eyes/blink | Sturdy grounded rock + rotating golden sunflower medallion + dual asynchronous blinks (nut eyes + mini-sun smile!) | **Sun-charge inhale** (`mLaunchCounter <= 100`): medallion swells, warm rays fan out → pops sun with golden ring; hit-shake rattles shield crest | Medallion center bone → golden pollen shower on sun drop; spark guard ripple when bitten |
| `4` | `FrostFlame` (`4`) — Snow Pea host | `REANIM_PEASHOOTER` (Snow Pea) | `anim_idle`, `anim_stem`, `anim_head_idle`, `anim_face`, `anim_blink` | Frost-veined leaves, stem, **ice-crystal rear mane** (spring lag!), icy blue head, **animated 4-frame sapphire flame crest strip** (`DRAWMODE_ADDITIVE` tongue flicker!), sharp fierce brow + blink, barrel frost-ring | Shimmering ice crystals + living upward-licking blue flame tongues + frosty breath mist every ~2.5s | Alternating shots visibly telegraph **cyan frost puff** vs **roaring sapphire fireball exhale** (Lv.3+: permanently blazing superheated blue crown!) | Barrel tip bone → alternates icy snowflake burst & sapphire blue-flame jet ring |
| `5` | `TwinFrost` (`5`) — Repeater host | `REANIM_REPEATER` | `anim_idle`, `anim_stem`, `anim_head_idle`, `anim_face`, `anim_blink` | Frost leaves, stem, twin-tier rear ice shards, crystal-tinted head, icy eyebrow/blink, twin-barrel frost flare | Dual staggered glint on flanking crystal shards + cool mist motes | Crisp double-recoil cadence matching `mShootingCounter` (Lv.3+ bonus shot triggers extra crisp micro-snap!) | Barrel tip bone → double crystalline snowflake + shard streak volley |
| `6` | `IronChomper` (`6`) — Chomper host | `REANIM_CHOMPER` | `anim_stem`, `anim_bite` / `anim_chew` body & jaw bones | Leaves, armored stem cuff, **separate Upper Armored Jaw (nut helm + spikes)**, **inner tongue & throat**, **separate Lower Jaw (steel fangs)**, spring-mounted rivets | Heavy predatory crouch-bob with gentle **jaw breathing crack** (no longer frozen wide open!) + subtle armor sheen | **Real jaw swing!** `anim_bite` lunges neck forward, jaws open 70° → violent metallic **clamp snap** + spark flash! `anim_chew` visibly masticates rhythmically with metallic crunch puffs! | Jaw hinge midpoint → steel/bronze fang-clack sparks + swallow gulping ring |
| `7, 14` | `CherryPea` (`7`) — Peashooter / Repeater host | `REANIM_PEASHOOTER` / `REANIM_REPEATER` | `anim_idle`, `anim_stem`, `anim_head_idle`, `anim_face`, `anim_blink` | Dark-crimson leaves, stem, **twin dangling cherry-pod side sacs** (dual independent pendulum springs!), fierce crimson pea head, **live animated sparking fuse** on crown, brow/blink | Pendulum-swinging side cherries + crackling golden fuse spark tip rising continuously | **Fuse swells white-hot** during windup → forceful cannon kickback sends side cherries whipping backward! | Barrel tip + fuse tip → crimson blast ring + ember star pop |
| `8, 15` | `FrostSpike` (`8`) — Spikeweed / Spikerock host | `REANIM_SPIKEWEED` / `REANIM_SPIKEROCK` | `anim_idle`, `anim_attack`, `anim_blink` | Grounded frost-vine mat, **5–7 individual crystal spikes** (separate sprites on per-spike phase offsets!), grimacing eyes/blink tucked at front edge (`Spikerock`: triple-tier glacier ridges) | Low-amplitude **glint ripple wave** rolling left-to-right across crystals + frosty ground mist + low scowl blink | **Attack wave!** Individual spikes **jab upward sequentially** (staggered 3 cs wave across X!) instead of squashing a flat rectangle; ice shards kick up off zombie feet | Per-spike tip anchors → icy puncture shards + shallow ground-hugging frost ring |
| `9, 16` | `MagmaMelon` (`9`) — Melon-pult / Winter Melon host | `REANIM_MELONPULT` / `REANIM_WINTERMELON` | `anim_idle`, `anim_shooting`, **`Cornpult_arm`/basket bone**, `anim_blink` | Grounded leaf skirt, **obsidian shell w/ glowing cyan-sapphire lava cracks** (pulsing emissive layer!), fierce brow + blink, **articulated wooden catapult arm**, basket cup, **separate detachable Blue Frostfire Melon payload** (with animated aura!) | Cracks **breathe sapphire-cyan light** rhythmically; perched frostfire melon gently emits rising wisps on the basket | **True Catapult Action!** Windup pulls arm back-down → **whip-launch forward** hides basket melon cleanly as projectile spawns at exact basket apex! → brief **empty basket spring settle** → new melon **grows back (`0.1 → 1.0` elastic pop)** before next shot! | Basket apex world pos → sapphire frostfire splash ring + trailing frost embers |
| `10, 17` | `VampireFume` (`10`) — Fume-shroom host | `REANIM_FUMESHROOM` | `anim_idle`, `anim_shooting`, `anim_blink` (sleep/awake) | Stem base, bulbous cap (**separate scale-inflating bellows!**), violet-crimson fangs, hypnotic glowing eye rings + blink (closed Zzz when asleep!), back cape-frill spores (`SunShroom` slot `17`: warm gold-violet bioluminescent dots) | Deep sleepy/breathing bellows rise-fall + floating violet spore motes + pulsing glowing fangs | **Inhale → Roar Puff**: cap swells 118% during windup (matching `mShootingCounter`), then snaps flat forward emitting piercing fume cone synced with `PARTICLE_FUMECLOUD` at `mShootingCounter == 15` | Snout funnel tip → violet-magenta hypnotic shockwave + lifesteal siphon ribbon drifting *back* to cap on hit! |
| `18` | `BlueTorch` (`11`) — Torchwood host | `REANIM_TORCHWOOD` | `anim_idle`, `anim_face`, `anim_blink` | Frost-encrusted stump roots (anchored 100% rigid — NO rubber bend!), carved wood trunk w/ glowing cyan grain cracks, stern eyes/brow + blink, **3 layered additive animated blue-flame tongues (back deep sapphire, mid electric cyan, front white-hot core, 6-frame fluid loop + wind sway!)**, floating ice-ember motes | Dynamic roaring hearth flicker + subtle **warm-sapphire ground light pool** pulsing beneath roots + slow stern blinks | **Pea Ignition Roar!** When converting a passing pea (`Plant.cpp` L1816 `mFusionAttackAnimTimer = 14`), flames **surge 1.55× tall**, widen radially, emit bright white-cyan flare pulse + frost-ember burst! | Flame core center → sapphire plasma burst ring synced to exact passing pea X/Y |
| `19, 21` | `MagnetNut` (`12`) — Wall-nut / Tall-nut host | `REANIM_WALLNUT` / `REANIM_TALLNUT` | `anim_idle`, `anim_face`, `anim_blink` | Grounded leaves, steel-riveted nut armor (**3 HP crack tiers!**), brow/eyes + blink, **articulated twin red/blue horseshoe magnet horns** anchored to crown bone (with subtle electrical spark arc between poles!) | Steady guardian rock + pulsing red/blue magnetic polar rings + occasional tiny cyan arc snapping between magnet tips | **Magnetic Yank!** When pulling metallic gear/helmets, magnet horns flare, arcs thicken, a **tethered energy beam** snaps to the incoming `MagnetItem`, and horns recoil briefly when item docks! | Twin horn midpoint → cyan-crimson magnetic shock pulse + orbit glow around docked items |
| `20` | `FrostThreepeater` (`13`) — Threepeater host | `REANIM_THREEPEATER` | **`anim_head1`, `anim_head2`, `anim_head3`**, `anim_head_idle1..3`, `anim_shooting1..3`, `anim_blink1..3` | Grounded frost leaves, **3 curved stems** (independently animated via native bones OR 3 quadratic Bezier tubes from root to `anim_head1/2/3`!), **3 independent Snow-Pea heads** each with own rear ice-crystal mane, muzzle ring, and independent blink! | **Out-of-phase 3-head alive sway** — top, mid, and bottom heads bob gently at staggered rhythms and blink independently! | **Per-Lane Independent Recoil!** Firing only bottom+mid lanes animates ONLY heads `1` and `2` (`mHeadReanimID` / `mHeadReanimID2`)! Every 2nd/3rd piercing volley lights all active crystal manes bright cyan! | **3 separate barrel tip bones** → staggered muzzle bursts on exact active rows only! |

### 5.2 Tier-2 Ultimate Fusions (8 Flagship Evolutions, `PlantFusionType` `14..21`)

All 8 inherit the full living rig above, elevated with **boss-grade silhouettes, persistent signature auras, and Hero Lord Ultimate escalations** (see `GDD-EPIC-006`):

| Slot | Tier-2 Ultimate (`PlantFusionType`) | Rig Mode | Signature Multi-Part Visual Upgrades Over Tier-1 |
| :--- | :--- | :--- | :--- |
| `22` | `UltimateBlueGatling` (`14`) | Mode 1 (`REANIM_GATLINGPEA`) | Heavy armored blue-chrome **4-barrel rotary gatling snout** (actual spinning muzzle ring!), triple-layer blazing sapphire flame crest, bronze-iron riveted helm, recoil shell-eject sparks per 4-shot burst, `12s` piercing mega-beam windup flash |
| `23` | `UltimateFrostfireTri` (`15`) | Mode 1 (`REANIM_THREEPEATER`) | **3 independent blazing frostfire-crowned heads** on glowing Bezier vine-stems, crystalline collar plates, staggered dual-color frost+sapphire muzzle bursts, crowned mid-head Halo |
| `24` | `UltimateFrostfireMelon` (`16`) | **Mode 2 (Sidecar `.reanim.xml`)** *(Mode 1 fallback)* | Massive obsidian-crown catapult chassis with glowing sapphire lava fissures, dual-joint siege arm, **spinning giant frostfire meteor-melon** hovering in basket before launch, dramatic ground-crater shockwave |
| `25` | `UltimateSolarCannon` (`17`) | **Mode 2 (Sidecar `.reanim.xml`)** *(Mode 1 fallback)* | Twin-wheeled golden-cherry artillery turret with rotating **solar-petal condenser ring** behind cannon breech, fuse-sparking breech chamber, heavy recoil barrel slide + ground dust kick-up! |
| `26` | `UltimateSolarMagnetAegis` (`18`) | Mode 1 (`REANIM_TALLNUT`) | Towering gilded-steel fortress wall (**3 crack tiers** + self-repair golden shimmer), rotating giant radiant sun-core shield medallion, **elevated twin golden-cyan magnet pylons** crackling with wide-area arc beams |
| `27` | `UltimateIronDevourer` (`19`) | **Mode 2 (Sidecar `.reanim.xml`)** *(Mode 1 fallback)* | Armored multi-segmented **mechanical-botanical hydra maw** — hinged spiked steel jaws snapping forward with heavy piston recoil, glowing furnace-belly throat visible when open, heavy chewing sparks |
| `28` | `UltimateBloodGloom` (`20`) | Mode 1 (`REANIM_GLOOMSHROOM`) | **8-direction pulsing crimson-violet nozzles** around inflating armored cap, floating blood-violet siphon aura ring, simultaneous 360° puff-ring wave + returning crimson healing tendrils |
| `29` | `UltimateGlacialSpike` (`21`) | Mode 1 (`REANIM_SPIKEROCK`) | Triple-row **giant crystalline glacier spires** embedded in cracked permafrost mat, orbiting frost shards, sequential high-amplitude impale wave + shattering ice-crown ground decals |

---

## 6. Elemental VFX, Trail Alignment & Lighting Upgrades

1. **Dynamic Bone-Anchored Muzzle Emitters** (fixes D6):
   - Add `FusionRig::GetMuzzleWorldPos(const Plant* thePlant, int theLaneOrHeadIndex, float& outX, float& outY)` reading the active barrel/jaw/basket/flame bone directly (handling `SEED_THREEPEATER` heads `0/1/2`, `SEED_SPLITPEA` secondary rear head, `SEED_LEFTPEATER` X-flip, flower-pot `-5 px` offset, and `mShakeOffsetX/Y`).
   - Call from `Plant::Fire()` (and `UpdateTorchwood()` ignition hook, `UpdateChomper()` jaw snap hook, `SpikeweedAttack()` spike X hook) so **every single muzzle burst spawns to the exact pixel inside the snout/jaw/basket**.
2. **Tangent-Aligned Projectile Trails** (fixes D9):
   - In `src/Lawn/Projectile.cpp` L1549–1627, compute the projectile flight velocity angle `atan2(mVelZ + grav, mVelX)` for lobbed arcs (`PROJECTILE_MELON`, `PROJECTILE_WINTERMELON`, `PROJECTILE_CABBAGE`, `PROJECTILE_KERNEL`, `PROJECTILE_COBBIG`) and rotate `DrawProjectileTrail` onto the true velocity tangent (NOT horizontal left!) so `MagmaMelon` leaves a gorgeous sweeping parabolic sapphire comet arc!
3. **Cohesive Ambient & Interactive Lighting** (cosmetic-only, zero gameplay changes):
   - **Soft ground contact pool** (elliptical Gaussian glow sprite via existing `GetActiveGlowTex()`, `DRAWMODE_ADDITIVE`): subtle pulsing sapphire glow beneath `BlueTorch`/`FrostFlame`/`MagmaMelon`, warm gold beneath `SunPea`/`SunShield`, violet mist beneath `VampireFume`.
   - **Pea-pass illumination**: `BlueTorch` flashes surrounding grass + next-frame rim on the ignited projectile when a pea passes through.
   - **Alert micro-state**: When a zombie exists in the plant's targeting lane (`mBoard` check already cached or cheap 1-bool query), slightly boost idle anim rate (`×1.12`) and tighten brow angle (`Idle Calm → Alert Combat`)!
4. **Dual-GLSL Compatibility (ES 1.00 & GL 1.20)**:
   - **Phase 1 (Immediate, zero shader edits)**: Achieves 95% of the leap using existing `GLRenderer` primitives (`PvzpBltMatrix`, `TriBatcher`, `DRAWMODE_NORMAL`, `DRAWMODE_ADDITIVE`, `ImageFilter::None` / `White`). Compiles cleanly on Windows GL 2.1, ANGLE, Android GLES2, iOS GLES2, and WASM WebGL with zero risk.
   - **Phase 2 (Optional polish)**: Add a compact dual-GLSL rim-light / emissive-crack mask pulse in `GLRenderer.cpp` (verified under both `#version 100\nprecision mediump float;` and `#version 120\n` headers found at `GLRenderer.cpp` L126–127) — **strictly gated by clean fallback** on software mode.
5. **Performance & Particle Budgets**:
   - Raise cosmetic particle pool gracefully only if needed (`VfxManager::MAX_PARTICLES` currently `256` — bump to `512` only after profiling full 5×9 dense Ultimate board, staying within 1 `TriBatcher` flush per texture).
   - Target: **≤ 1.5 ms CPU + ≤ 0.8 ms GPU** for a board full of 30 fused plants at `60 FPS` on Windows PC and mid-range mobile.

---

## 7. Concrete C++20 Interfaces & File Ownership

### 7.1 `src/PvzpLib/Reanimator.h/.cpp` *(Owner: `pvz-animation-effects`)*
Minimal, strictly read-only, zero-save-impact additions:
```cpp
// Non-logging optional lookup: returns -1 if the track does not exist (unlike FindTrackIndex which returns 0).
int FindTrackIndexOptional(const char* theTrackName) const;

// Extracts clean un-pivoted world-local bone matrix (mOverlayMatrix * aTransformMatrix + track shake),
// original track image center (outPivotCx, outPivotCy), interpolated alpha, and visibility (mFrame >= 0).
// Does NOT modify Reanimation or ReanimatorTrackInstance state.
bool GetTrackBoneMatrix(
    int theTrackIndex,
    SexyTransform2D& outBoneMatrix,
    float& outPivotCx,
    float& outPivotCy,
    float& outAlpha,
    ReanimatorFrameTime* theFrameTime = nullptr) const;
```
*(No changes to `ReanimatorTrackInstance` struct layout or `SaveGame.cpp`!)*

### 7.2 `src/Lawn/System/FusionRig.h/.cpp` *(NEW — Owners: `pvz-animation-effects` + `pvz-asset-pipeline`)*
```cpp
namespace FusionRig
{
enum class PartSource : uint8_t { AtlasPart, NativeTrack };
enum class PartLayer : uint8_t { ShadowGlow, Back, Body, Head, Face, EyeBlink, FlameAdd, FrontFx };

struct FusionPartSpec
{
    const char* mBoneName;        // e.g. "anim_stem", "anim_head2", "Cornpult_arm", "anim_face"
    const char* mAtlasPartId;     // key into FusionPartsAtlas (nullptr if NativeTrack)
    float mLocalOffsetX;          // logical offset from bone pivot center (px)
    float mLocalOffsetY;
    float mLocalScaleX;
    float mLocalScaleY;
    float mLocalRotRad;
    float mSpringStiffness;       // 0 = rigid bone lock; >0 = secondary motion lag!
    float mSpringDamping;
    int8_t mHeadSlot;             // -1 = body, 0/1/2 = mHeadReanimID[1..3]
    PartSource mSource;
    PartLayer mLayer;
    uint8_t mAnimFrames;          // >1 for looping strips (e.g. torch flame 4–6 frames)
    float mAnimFps;
    bool mAdditive;
    bool mHideOnBlink;            // open eyes hidden while Plant::mBlinkReanimID != NULL
    bool mShowOnlyOnBlink;        // eyelids shown while blinking!
    bool mUseCrackTier;           // selects _crack1 / _crack2 part by Plant HP ratio
};

struct FusionRigDef
{
    int mVisualSlot;              // 1..29
    uint8_t mMode;                // 1 = Bone-Synced Overlay, 2 = Sidecar .reanim.xml
    const char* mSidecarReanim;   // Mode 2 path under assets/fusions/reanim/
    const FusionPartSpec* mParts;
    int mPartCount;
    const char* mMuzzleBones[3];  // exact firing bone(s) (lanes 0..2 / rear head)
    float mMuzzleLocalX[3];
    float mMuzzleLocalY[3];
};

// Main draw entry called from Plant::Draw(); returns false only if atlas missing (graceful legacy fallback).
bool DrawFusionPlant(
    Sexy::Graphics* g,
    Plant* thePlant,
    int theVisualSlot,
    float theOffsetX,
    float theOffsetY,
    float* outHeadSwayX,
    float* outHeadBobY);

// Queries live muzzle / jaw / basket apex in board coordinates for Plant::Fire() & VFX emitters.
bool GetMuzzleWorldPos(
    const Plant* thePlant,
    int theVisualSlot,
    int theHeadOrLaneIndex,
    float& outWorldX,
    float& outWorldY);

// Manages ephemeral secondary spring cache keyed by PlantID (zero Plant struct / .v4 bloat).
void UpdateSprings(Board* theBoard);
void RemovePlantRigState(PlantID thePlantId);
void ClearBoardRigState();
} // namespace FusionRig
```

### 7.3 Targeted Edits in Existing Files
- **`src/Lawn/Plant.cpp`** *(Owner: `pvz-combat-plants`)*:
  - `Plant::Draw()` (L4993–5065): route fused plants to `FusionRig::DrawFusionPlant(...)` (legacy `DrawAnimatedFusionPlant` stays strictly as atlas-missing safety fallback during P0–P1 migration, then retired in P2).
  - `Plant::Fire()` (L5630–5639): query `FusionRig::GetMuzzleWorldPos(...)` instead of hardcoded `mX + 64.0f, mY + 32.0f`; pass lane index for `Threepeater` (`rowBelow`/`mRow`/`rowAbove`) and rear head for `SplitPea`.
  - `Plant::UpdateShooting()` / `UpdateTorchwood()` / `UpdateChomper()` / `SpikeweedAttack()`: trigger per-head / per-event impulse hooks into `FusionRig` (e.g., `BlueTorch` pea-ignition surge, `FrostSpike` spike-wave index, `MagmaMelon` empty-basket regrow timer).
  - `Plant::UpdateReanimColor()` (L3257–3260): keep color logic clean and avoid double-tinting when `FusionRig` renders clean-room pre-colored parts.
- **`src/Lawn/Projectile.cpp`** *(Owner: `pvz-combat-plants`)*:
  - `Projectile::Draw()` (L1549–1627): rotate `DrawProjectileTrail()` to match projectile velocity tangent on lobbed arcs (`PROJECTILE_MELON`, `PROJECTILE_WINTERMELON`, `PROJECTILE_CABBAGE`, etc.).
- **`src/Lawn/System/LevelingVfx.h/.cpp`** *(Owner: `pvz-graphics-renderer` / `pvz-animation-effects`)*:
  - Add tangent-angle overload to `DrawProjectileTrail(..., float theAngleRad)`.
  - Expand `FUSION_PORTRAIT_COUNT` (`21 → 29`) cleanly in lockstep with `GDD-EPIC-006` when Tier-2 portraits land.
  - Replace standalone unpurged `mFusionSprites[21]` with `FusionPartsAtlas` (`DiscardReloadableBits` safe under `PVZP_LOW_MEMORY`).
- **`scripts/pack-fusion-atlas.py`** *(NEW — Owner: `pvz-asset-pipeline`)*:
  - Packs `assets/fusions/parts/*.png` with `2 px` border extrusion into `fusion_parts_atlas.png` + `.json`.
- **`CMakeLists.txt`** *(Owner: `pvz-platform-build`)*:
  - Already copies `assets/fusions` recursively on desktop (`CMakeLists.txt` L331–335); register `src/Lawn/System/FusionRig.cpp` in target sources.
  - **Phase 2 only (when user explicitly triggers mobile sync)**: bundle `assets/fusions/parts` + atlas into Android APK assets and iOS IPA resources via `pvz-mobile-ios-android`.

---

## 8. Phased Delivery Roadmap (Phase 1 — Windows PC First)

| Phase | Scope & Deliverables | Owners | Key Exit Criteria |
| :--- | :--- | :--- | :--- |
| **P0 — Foundation & Instant Fixes** *(~1 day)* | • `FindTrackIndexOptional` + `GetTrackBoneMatrix` in `Reanimator.*`<br>• `FusionRig.h/.cpp` skeleton + spring cache + clip-rect-safe rendering (kills D8!)<br>• Dynamic bone-anchored `SpawnMuzzleBurst` (kills D6!)<br>• Tangent-aligned lobbed projectile trails (kills D9!)<br>• Clean-room `assets/fusions/sprite_01.png` fix removing baked yellow pea (kills D4!) | `pvz-animation-effects`, `pvz-combat-plants`, `pvz-asset-pipeline` | Unit test verifies `GetTrackBoneMatrix` matches `DrawTrack` within `0.5 px`; zero `Can't find track` log spam; edge-of-clip fused plants stay animated; `SunPea` mouth is empty when idle. |
| **P1 — 5-Plant Vertical Slice Showcase** *(~2–3 days)* | Full articulated clean-room multi-part rigs for the **5 highest-contrast plants**:<br>1. **`FrostThreepeater` (`20`)** — 3 independent heads & blinks<br>2. **`BlueTorch` (`18`)** — rigid stump + 3-layer animated flames + pea roar<br>3. **`IronChomper` (`6`)** — separate opening/snapping/chewing jaws<br>4. **`MagmaMelon` (`9/16`)** — catapult whip-arm + detachable regrowing melon + glowing cracks<br>5. **`FrostFlame` (`4`)** — animated blue flame crown + ice mane + frost/fire telegraph | `pvz-asset-pipeline`, `pvz-animation-effects`, `pvz-combat-plants` | Side-by-side PC capture (Idle 5s, Attacking wave, Sleeping/Night, Edge-of-Clip) clearly reads as **60fps living multi-part animation** matching vanilla PvZ quality! User visual sign-off gate before mass-producing remaining parts. |
| **P2 — Remaining 8 Tier-1 Fusions & Atlas Packing** *(~2–3 days)* | • Multi-part rigs + blinks + HP crack tiers for `SunPea`, `ArmorPea`, `SunShield`, `TwinFrost`, `CherryPea`, `FrostSpike` (per-crystal stab wave!), `VampireFume` (bellows inhale + siphon ribbon), `MagnetNut` (twin horns + magnetic yank tether)<br>• `scripts/pack-fusion-atlas.py` → single `fusion_parts_atlas.png` (`DiscardReloadableBits` under `PVZP_LOW_MEMORY`)<br>• Retire legacy 5-band deformer fallback | `pvz-asset-pipeline`, `pvz-animation-effects`, `pvz-graphics-renderer` | All 13 Tier-1 fusions (21 visual slots) run off 1 shared atlas texture; zero baked-eye stares; `PVZP_LOW_MEMORY` compile clean. |
| **P3 — Tier-2 Ultimates & Optional Shader Rim Pass** *(~3–4 days)* | • Rigs for all 8 Tier-2 Ultimates (`14..21`, slots `22..29`) matching `GDD-EPIC-006`<br>• Optional **Mode 2 sidecar `.reanim.xml`** for `UltimateFrostfireMelon`, `UltimateSolarCannon`, `UltimateIronDevourer`<br>• Optional dual-GLSL ES 1.00/1.20 rim-glow / emissive-crack pulse in `GLRenderer.cpp` | `pvz-asset-pipeline`, `pvz-animation-effects`, `pvz-graphics-renderer` | All 21 fusions (29 slots) showcase distinct idle + attack silhouettes; **<= 1.5 ms CPU / <= 0.8 ms GPU** on dense board; dual-GLSL verified. |

---

## 9. Verification, Budgets & Clean-Room Checklist

### 9.1 Automated Tests (`pvz-test-engineer`)
- `Reanimation::FindTrackIndexOptional` returns `-1` for missing tracks and never logs spam.
- `Reanimation::GetTrackBoneMatrix` agrees with `DrawTrack` world matrix within `0.5 px` across `Peashooter`, `Threepeater`, `Chomper`, `Melonpult`, `Torchwood`, `Wallnut`, `Tallnut`, `Spikeweed`, `Fumeshroom` (including `SEED_LEFTPEATER` X-flip and `mOverlayMatrix` scales).
- `FusionRig::GetMuzzleWorldPos` stays finite and inside expected bounding boxes for all 29 visual slots.
- **`.dmo` v8 Determinism**: Replaying a seeded demo with fusions enabled produces **100% identical gameplay state hash** with `FusionRig` enabled vs disabled (proves zero gameplay RNG leakage and zero simulation side effects!).
- **`.v4` Save Roundtrip**: Saving & loading a board with Tier-1/Tier-2 fused plants preserves zero layout deltas and restores springs cleanly without dangling pointers.
- **Atlas Integrity**: Verify every `mAtlasPartId` referenced in `FusionRigDef` exists in `fusion_parts_atlas.json`, has `>= 2 px` transparent border padding, and fits within `1024×1024`.

### 9.2 Visual QA Matrix (`pvz-qa-verifier` + User PC Sign-Off)
Capture Windows PC verification screenshots/clips covering:
- [ ] **Idle (Zero Zombies, 5 s)**: organic sway, independent 3-head rhythm, natural staggered blinking, live flickering `BlueTorch`/`FrostFlame` flames, breathing `MagmaMelon` cracks, secondary petal/shard/cherry lag.
- [ ] **Attack / Special**: cheek-puff windup → crisp fire snap → empty `SunPea` barrel → exact bone-anchored muzzle burst → tangent-aligned lobbed melon trail → `IronChomper` jaw lunge & chew → `MagmaMelon` empty-basket whip & regrow → `FrostSpike` sequential crystal wave → `BlueTorch` pea-ignition surge.
- [ ] **States**: Wall-nut/Tall-nut crack tiers (`100%`, `50%`, `20%` HP), Hero crown + golden ring anchored to moving head bone, Overdrive aura, Asleep nocturnal mushrooms (`VampireFume`), Hit-flash, Fusion Birth elastic pop, Half-clipped viewport edge plant.
- [ ] **Builds**: Windows MSVC x64 default + `PVZP_LOW_MEMORY` compile clean (zero warnings). Dual-GLSL ES 1.00 / 1.20 syntax check if Phase 2 shader pass is added.

### 9.3 Performance & Clean-Room Guardrails
- [ ] **Zero third-party mod or PopCap/EA copyrighted assets** committed anywhere in `assets/fusions/` or git history.
- [ ] **SPDX header**: `SPDX-License-Identifier: LGPL-3.0-or-later` on every new `.h`/`.cpp`/`.py`.
- [ ] **Texture & RAM budget**: Single `1024×1024` parts atlas (`~4 MB` VRAM; `0 MB` duplicate CPU bits under `PVZP_LOW_MEMORY`); `<= 1.5 ms` CPU rig+spring update for 30 active fused plants.
- [ ] **No unapproved mobile disruption**: Windows PC Phase 1 ships cleanly without blocking on Android/iOS builds; Android/iOS APK/IPA bundling stays deferred until explicit user trigger.
