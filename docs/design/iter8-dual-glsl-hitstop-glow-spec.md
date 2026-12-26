# M8: Dual-GLSL Shader, Visual Hitstop & Volumetric Glow Spec

<!-- SPDX-License-Identifier: LGPL-3.0-or-later -->

> **Feature**: `feat-m8-boss-r4f0` (Wave 1 Graphics Spec) · **Target**: OpenGL ES 2.0 (`GLSL ES 1.00`, `#version 100`) **and** Desktop OpenGL 2.1 (`GLSL 1.20`, `#version 120`, `gDesktopGLFallback == true`) · **Invariants**: `sizeof(GLVertex) == 32` unchanged · `MAX_TEXTURE_SLOTS == 4` unchanged · Zero new `ResourceId`s / PNGs / FBO passes · Zero `.v4` save-schema changes · Zero `.dmo` v8 RNG / tick drift · Full `PVZP_LOW_MEMORY` & `MemoryImage`/`SWTri` compatibility.

---

## 1. Grounded Baseline Architecture (Verified Against Source)

| Component | Exact Location | Current Contract |
| :--- | :--- | :--- |
| Vertex packing | [GLRenderer.h](file:///c:/Users/Miaozb/Desktop/AI/project/PVZ1/src/SexyAppFramework/graphics/GLRenderer.h#L47-L61) | `GLVertex` is strictly **32 bytes**: `sx, sy, color, tu, tv, uvBounds[4], texSlot(28), texMode(29), clampUv(30), blendMode(31)`. |
| `texMode` encoding | [GLRenderer.cpp](file:///c:/Users/Miaozb/Desktop/AI/project/PVZ1/src/SexyAppFramework/graphics/GLRenderer.cpp#L44-L50) | `0` = untextured; textured = `1 + 2 * uint8_t(ImageFilter)`. `fx = floor(v_meta.y * 0.5)` extracts `0..127` (`uint8_t` safe in ES 1.00 `mediump float`, exact up to `±2048`). |
| `ImageFilter` enum | [Image.h](file:///c:/Users/Miaozb/Desktop/AI/project/PVZ1/src/SexyAppFramework/graphics/Image.h#L63-L69) | `None=0`, `WashedOut=1`, `LessWashedOut=2`, `White=3`. **Values `4..127` are completely unused!** |
| Serialized `FilterEffect` | [FilterEffect.h](file:///c:/Users/Miaozb/Desktop/AI/project/PVZ1/src/PvzpLib/FilterEffect.h#L29-L36) | Serialized in `Reanimation::mFilterEffect`. **DO NOT renumber or extend for transient M8 combat VFX.** |
| Uber-shader compile | [GLRenderer.cpp](file:///c:/Users/Miaozb/Desktop/AI/project/PVZ1/src/SexyAppFramework/graphics/GLRenderer.cpp#L55-L157) | Uses `GLSL_VERT_MACROS` / `GLSL_FRAG_MACROS` ([GLPlatform.h](file:///c:/Users/Miaozb/Desktop/AI/project/PVZ1/src/SexyAppFramework/graphics/GLPlatform.h#L45-L52)): `attribute`/`varying`/`gl_FragColor`/`texture2D`; prepends `#version 120\n` or `#version 100\nprecision mediump float;\n`. |
| Batch merge key | [GLRenderer.cpp](file:///c:/Users/Miaozb/Desktop/AI/project/PVZ1/src/SexyAppFramework/graphics/GLRenderer.cpp#L331-L363) | `AcquireSlot()` merges on `(mode, blendSrc, blendDst, filter, <=4 TextureDataPiece*)`. **`imageFilter` is per-vertex and NEVER splits batches!** |
| Mixed blend fast path | [GLInterface.cpp](file:///c:/Users/Miaozb/Desktop/AI/project/PVZ1/src/SexyAppFramework/graphics/GLInterface.cpp#L1009-L1023) | `DrawTrianglesTexMixed` binds `GL_ONE, GL_ONE_MINUS_SRC_ALPHA` so `GLVertexBlend_PremulNormal (2)` and `GLVertexBlend_PremulAdditive (1)` share one `DrawCommand`. |
| Procedural VFX textures | [LevelingVfx.cpp](file:///c:/Users/Miaozb/Desktop/AI/project/PVZ1/src/Lawn/System/LevelingVfx.cpp#L4324-L4390) | `mWhiteImage` (`4×4`, **64 B**) and `mGlowImage` (`64×64`, **16 KB**, Gaussian `exp(-3.8 * r^2) * edgeFade`, exact `alpha == 0` at 1px border, `rgb == 0xFFFFFF`). |
| Software fallback | [MemoryImage.cpp](file:///c:/Users/Miaozb/Desktop/AI/project/PVZ1/src/SexyAppFramework/graphics/MemoryImage.cpp#L1263-L1640) | All blits take `[[maybe_unused]] ImageFilter theFilter`; `ReanimatorCache` offscreen thumbnails remain immune. |
| Upload scratch cap | [GLInterface.cpp](file:///c:/Users/Miaozb/Desktop/AI/project/PVZ1/src/SexyAppFramework/graphics/GLInterface.cpp#L44-L48) | `MAX_CACHED_UPLOAD_PIXELS`: `256K` (`PVZP_LOW_MEMORY`) / `1M` (default). |
| Projection matrix | [GLRenderer.cpp](file:///c:/Users/Miaozb/Desktop/AI/project/PVZ1/src/SexyAppFramework/graphics/GLRenderer.cpp#L197-L244) | `u_viewProj` uploaded once in `GLRenderer::Init()`. No per-frame offset/overscan helper exists yet. |
| Existing Board shake / freeze | [Board.cpp](file:///c:/Users/Miaozb/Desktop/AI/project/PVZ1/src/Lawn/Board.cpp#L8747-L8772) | **TRAP 1**: `mShakeCounter` calls `!Rand(3)` (mutates gameplay/demo RNG). **TRAP 2**: `mTimeStopCounter > 0` returns early from `UpdateGameObjects()` (freezes gameplay ticks). |

---

## 2. Design Pillar A — `.dmo`-Safe Visual Hitstop, Micro-Shake & Impact Flash

### 2.1 Why Render-Side Visual Hitstop (Never Simulation Tick-Freeze)
Because `.dmo` v8 replays are tick-accurate at 100Hz, M8 **MUST NOT** stall `Board::Update()` via `mTimeStopCounter` and **MUST NOT** call `Sexy::Rand` / `MTRand` / `Board::ShakeBoard()` for the new hitstop feedback. Instead, M8 introduces a strictly **transient, render-side, zero-RNG** `ImpactState` inside `LevelingVfx::VfxManager`:

```cpp
// Transient cosmetic-only state in VfxManager (never serialized, never touches RNG or sim ticks)
struct ImpactFxState
{
    int mAge = 0;            // 100Hz ticks since trigger (updated in VfxManager::Update())
    int mDuration = 0;       // total decay duration in cs (0 = inactive)
    int mFlashDuration = 0;  // bright flash duration in cs (typically 4..10 cs)
    float mShakeAmpX = 0.0f; // peak horizontal offset in 800x600 canvas px (<= 4.5f)
    float mShakeAmpY = 0.0f; // peak vertical offset in 800x600 canvas px (<= 4.5f)
    float mSeedPhase = 0.0f; // deterministic phase from (entityKey, mainCounter, eventType)
    Sexy::Color mFlashColor = Sexy::Color(255, 255, 255, 0);
    uint8_t mPriority = 0;   // 1=Tier-2 Warcry, 2=Boss Phase, 3=Demolisher Detonation
    uint8_t mFlashStyle = 0; // 0=additive core flash, 1=frost-cyan tint, 2=crimson-amber blast
};
```

> **Frame-budget mapping (60Hz render vs 100Hz sim)**:
> 1 rendered frame at 60Hz ≈ `1.67` cs ticks; `2–4` rendered frames ≈ **`4–7` cs** flash hold / snap window, followed by a crisp damped recoil tail (`10–18` cs total).

### 2.2 Trigger Table & Priority Policy (Higher or Equal Priority Replaces)

| Event | Exact Call Site | Priority | Hitstop Flash Window | Shake Amp `(X, Y)` | Decay Duration | Flash Color & Peak Alpha | Entity `ImageFilter` Pulse |
| :--- | :--- | :---: | :---: | :---: | :---: | :--- | :--- |
| **Tier-2 Ultimate Warcry** | `Board::TriggerFusionEntryWarcry` ([Board.cpp](file:///c:/Users/Miaozb/Desktop/AI/project/PVZ1/src/Lawn/Board.cpp#L14848)) when `theIsUltimate == true` | `1` | `4` cs (~2–3 frames) | `(2.0, 3.0)` px | `12` cs | Palette-matched ivory/cyan `(200, 248, 255, 76)` or gold `(255, 240, 178, 72)` | `ImpactFlash` on triggering host plant (`4` cs) via optional transient flash timer |
| **Boss Phase Transition** (P2 `<=66%`, P3 `<=33%`) | `CheckAdaptiveBossPhaseTransition` ([Zombie.cpp](file:///c:/Users/Miaozb/Desktop/AI/project/PVZ1/src/Lawn/Zombie.cpp#L908)) | `2` | `5` cs (~3 frames) | `(3.0, 4.0)` px | `16` cs | P2 frost-ward `(126, 232, 255, 96)` · P3 iron-ward `(255, 132, 188, 108)` | `ImpactFlash` on Boss reanim draw (`6` cs) — **readability preserved** (85% lift, 15% dark ink detail!) |
| **Demolisher Core Detonation** (Armed or Mind-Controlled) | `TriggerMutantDeathEffects` ([Zombie.cpp](file:///c:/Users/Miaozb/Desktop/AI/project/PVZ1/src/Lawn/Zombie.cpp#L745)) *(keep legacy `ShakeBoard` only if desired, or prefer pure `TriggerImpactFx`)* | `3` | `6` cs (~3–4 frames) | `(4.0, 4.5)` px | `18` cs | Crimson-amber `(255, 186, 128, 118)` → decays to `(255, 56, 48, 0)` | `ImpactFlash` on blast-ring epicenter & `mRecentlyEatenCountdown` plants already flash |
| **Demolisher Defused** (`"核心拆解!"`) | `TriggerMutantDeathEffects` ([Zombie.cpp](file:///c:/Users/Miaozb/Desktop/AI/project/PVZ1/src/Lawn/Zombie.cpp#L663-L686)) | `0` | *None* | `(0.0, 0.0)` px | — | Emerald-cyan burst only (zero jarring shake on successful counter-play!) | None |

*Note on `TriggerMutantDeathEffects` line 745*: To eliminate `Rand(3)` RNG variance on new M8 detonations, M8 Wave 2 should verify whether replacing `ShakeBoard(3, 5)` with `TriggerImpactFx(..., priority=3)` affects any legacy `.dmo` v8 recordings (it only runs when `IsLevelSystemActive() == true`, which is non-vanilla!). Replacing it cleanly keeps detonation shake 100% deterministic.

### 2.3 Deterministic Damped Micro-Shake & Zero-Black-Edge Projection Offset
During `Board::DrawGameObjects()` (when `mImpact.mDuration > 0` and `!mShowCodexOverlay && !mRoguelikeDraftOpen`), compute the offset purely from `mAge` and `mSeedPhase`:

```cpp
// Evaluated at draw time (zero RNG, zero state mutation inside Draw!)
const float t = static_cast<float>(mImpact.mAge) / static_cast<float>(mImpact.mDuration);
const float env = (1.0f - t) * (1.0f - t); // quadratic settle to exact 0
const float ox = std::sin(static_cast<float>(mImpact.mAge) * 2.15f + mImpact.mSeedPhase) * mImpact.mShakeAmpX * env;
const float oy = std::cos(static_cast<float>(mImpact.mAge) * 2.65f + mImpact.mSeedPhase * 1.3f) * mImpact.mShakeAmpY * env;
```

**Applying offset via `GLRenderer::SetViewOffset(float ox, float oy)`**:
- Save `mCanvasWidth`, `mCanvasHeight` in `GLRenderer::Init()`.
- Store `mViewOffsetX = 0.0f`, `mViewOffsetY = 0.0f`. If `ox == mViewOffsetX && oy == mViewOffsetY`, return immediately (**zero cost on 99% of frames!**).
- Otherwise: `Submit()` pending geometry at the old projection, then upload:
  ```cpp
  // Overscan pad == |offset| crops symmetrically so shifting never exposes clear-black strip inside the 4:3 viewport.
  const float padX = std::abs(ox);
  const float padY = std::abs(oy);
  MakeOrthoMatrix(padX - ox, mCanvasWidth - padX - ox,
                  mCanvasHeight - padY - oy, padY - oy,
                  -10.0f, 10.0f, ortho);
  glUniformMatrix4fv(mUfViewProjMtx, 1, GL_FALSE, ortho);
  ```
- **Exact scope**:
  - Set `SetViewOffset(ox, oy)` right before `Board::DrawGameObjects(g)` world rendering.
  - Restore `SetViewOffset(0.0f, 0.0f)` right **before** HUD modals (`mShowCodexOverlay`, `mRoguelikeDraftOpen`, `DrawDebugText`) and before `GLInterface::Flush()` so UI modals, tooltips, and subsequent frames are always pixel-exact `1:1`!
  - `mPresentationRect` and `WidgetManager::RemapMouse()` are untouched (maximum offset `<= 4.5px`, duration `<= 18` cs, zero hit-testing shift).
  - **Software fallback (`!g->IsScreenTarget()`)**: no-op (never shifts offscreen `MemoryImage` targets).

### 2.4 Fullscreen Flash Decay (Single Batched Quad — Zero Extra Uniforms)
Do **not** add a fullscreen `u_impactFlash` fragment uniform! Modifying a fragment uniform every frame forces a `Submit()` flush and complicates non-Board draw paths (`TitleScreen`, `Store`, `Almanac`). Instead:
- Emit **one untextured or `mWhiteImage` additive quad** `(0, 0, 800, 600)` at the end of `VfxManager::DrawAirLayer(g)` ([LevelingVfx.cpp](file:///c:/Users/Miaozb/Desktop/AI/project/PVZ1/src/Lawn/System/LevelingVfx.cpp#L5402)) inside the already-active `DRAWMODE_ADDITIVE` pass!
- Envelope: sharp arcade snap (`1.0` on ticks `0..1`, `exp(-3.2 * u)` over remaining `mFlashDuration` — implemented as `(1.0 - u) * (1.0 - u) * (1.0 - u)` so zero `exp()` needed!).
- **Cost**: `4` vertices, `6` indices, **0 extra draw calls** (merges with trailing `DRAWMODE_ADDITIVE` wash/spark batch!).
- **Optional Boss/Host `ImageFilter::ImpactFlash` (`fx = 4`)**: applied per-vertex during the `4–6` cs flash window. Because `imageFilter` does **not** split batches in `AcquireSlot()`, it adds **0 extra draw calls**!
- **Accessibility / Eye-Comfort Guard**: Peak fullscreen additive alpha is capped at **`<= 120 / 255` (`0.47`)** and **never** strobes above 1 full peak per event (zero rapid white-black flicker).

---

## 3. Design Pillar B — Dual-GLSL Uber-Shader Extensions (`ImpactFlash`, `FrostfireBloom`, `CoreChargeGlow`)

### 3.1 `Sexy::ImageFilter` Additions ([Image.h](file:///c:/Users/Miaozb/Desktop/AI/project/PVZ1/src/SexyAppFramework/graphics/Image.h#L63-L69))
Keep existing values `0..3` immutable; append transient GPU-only modes `4..6`:

```cpp
enum class ImageFilter : uint8_t
{
    None           = 0, // texMode =  1, fx = 0 (existing passthrough)
    WashedOut      = 1, // texMode =  3, fx = 1 (existing HSL)
    LessWashedOut  = 2, // texMode =  5, fx = 2 (existing HSL)
    White          = 3, // texMode =  7, fx = 3 (existing flat white)
    ImpactFlash    = 4, // texMode =  9, fx = 4 (M8: luminance-preserving flash)
    FrostfireBloom = 5, // texMode = 11, fx = 5 (M8: 3-band sapphire->cyan->white-hot flame bloom)
    CoreChargeGlow = 6, // texMode = 13, fx = 6 (M8: violet-corona->tint->white-gold core plasma)
};
```

- `GLVertex` remains **32 bytes** (`texMode` is `uint8_t`, `13 <= 255`).
- `SetVertexMeta` in `GLRenderer.cpp` needs **zero change** (`1 + 2 * imageFilter`).
- `FilterEffect.h` needs **zero change** (`.v4` save-game enum untouched).
- `MemoryImage.cpp` needs **zero change** (`[[maybe_unused]] ImageFilter theFilter` safely ignores values `4..6`).

### 3.2 Exact Dual-GLSL Fragment Body ([GLRenderer.cpp](file:///c:/Users/Miaozb/Desktop/AI/project/PVZ1/src/SexyAppFramework/graphics/GLRenderer.cpp#L94-L110))

Replace lines `94–110` of `SHADER_CODE` with the branch-tightened block below (**100% valid in BOTH `#version 100` GLSL ES 1.00 AND `#version 120` GLSL 1.20**):

```glsl
			float fx = floor(v_meta.y * 0.5);
			if (fx > 5.5) {
				// CoreChargeGlow (fx=6): single-tap volatile plasma orb/halo.
				// Input: mGlowImage (or radial mask), v_color.rgb = hazard tint (amber->crimson->violet), v_color.a = opacity.
				float a = texel.a;
				float a2 = a * a;
				float core = a2 * a2; // a^4 without pow(0, ...)
				float ring = clamp(1.0 - abs(a - 0.42) * 5.2, 0.0, 1.0);
				vec3 corona = mix(vec3(0.72, 0.16, 0.96), v_color.rgb, 0.45);
				vec3 hot = vec3(1.0, 0.96, 0.82);
				vec3 col = mix(corona, v_color.rgb * 1.18, clamp(a * 1.55, 0.0, 1.0));
				col = mix(col, hot, clamp(core * 1.15, 0.0, 1.0));
				col += vec3(0.28, 0.14, 0.36) * ring * (1.0 - core);
				fragColor.rgb = clamp(col * (1.0 + 0.35 * core), 0.0, 1.0);
				fragColor.a = clamp(a * v_color.a * (1.05 + 0.30 * ring), 0.0, 1.0);
			} else if (fx > 4.5) {
				// FrostfireBloom (fx=5): single-tap sapphire -> electric cyan -> white-hot frostfire flame.
				// Input: mGlowImage (or flame sprite), v_color.rgb = accent tint, v_color.a = opacity.
				float a = texel.a;
				float a2 = a * a;
				float core = a2 * a2;
				vec3 outerSapphire = mix(vec3(0.08, 0.36, 0.98), v_color.rgb, 0.30);
				vec3 midCyan = mix(vec3(0.26, 0.86, 1.0), v_color.rgb, 0.45);
				vec3 innerIce = vec3(0.94, 0.99, 1.0);
				vec3 col = mix(outerSapphire, midCyan, clamp(a * 1.45, 0.0, 1.0));
				col = mix(col, innerIce, clamp(core * 1.25, 0.0, 1.0));
				fragColor.rgb = clamp(col * texel.rgb * (1.0 + 0.45 * core), 0.0, 1.0);
				fragColor.a = clamp(a * v_color.a * 1.15, 0.0, 1.0);
			} else {
				if (fx > 3.5) {
					// ImpactFlash (fx=4): high-contrast silhouette flash preserving 15% internal ink/shading.
					float lum = dot(texel.rgb, vec3(0.299, 0.587, 0.114));
					float flashLift = 0.72 + 0.28 * lum;
					texel.rgb = mix(texel.rgb, vec3(flashLift), 0.85);
				} else if (fx > 2.5) {
					texel.rgb = vec3(1.0);
				} else if (fx > 0.5) {
					// HSL lum/sat scaling with unchanged hue: HSL->RGB stays linear in c along (c - min) / (max - min).
					vec3 c = texel.rgb;
					float mx = max(c.r, max(c.g, c.b));
					float mn = min(c.r, min(c.g, c.b));
					float d = mx - mn;
					float l = (mx + mn) * ((fx < 1.5) ? 0.9 : 0.6);
					float s = (d / max(1.0 - abs(mx + mn - 1.0), 1e-4)) * ((fx < 1.5) ? 0.2 : 0.3);
					float v = (l <= 0.5) ? l * (1.0 + s) : l + s - l * s;
					float y = 2.0 * l - v;
					texel.rgb = clamp(y + (v - y) * (c - mn) / max(d, 1e-4), 0.0, 1.0);
				}
				fragColor = texel * v_color;
			}
```

### 3.3 Why This Beats Multi-Pass / Post-Process Bloom

| Metric | Offscreen FBO Bloom | Multi-Layer CPU Quads | **M8 Single-Tap `texMode` Uber-Shader** |
| :--- | :---: | :---: | :---: |
| Extra VRAM (`PVZP_LOW_MEMORY`) | `2–4 MB` (2× `800×600` RGBA FBOs) | `0 B` | **`0 B`** (reuses `64×64` `mGlowImage`, 16 KB) |
| Extra `glBindFramebuffer` switches | `4–6` / frame (stalls mobile TBDR!) | `0` | **`0`** |
| Extra `DrawCommand` splits | `4–6` / frame | `1–2` per blend switch | **`0`** (merges into existing `mGlowImage` additive batch!) |
| Extra texture taps per pixel | `5–13` (separable Gaussian) | `3–4` overdraw layers | **`1`** `TEX2D` tap |
| GLSL ES 1.00 / WebGL 1 / GL 2.1 | Requires FBO completeness checks | Works | **100% core ES 1.00 & GL 1.20** |
| White-hot core with saturated tint | Needs HDR buffer | Clipped at `v_color.rgb` | **True un-tinted incandescent core** (`fragColor.rgb` computed inside branch!) |
| Software (`MemoryImage`) safety | Not supported | Works | **Zero-crash graceful fallback** (`theFilter` ignored) |

### 3.4 Exact Integration in `LevelingVfx.cpp` (Consolidating Draw Calls)

1. **Frostfire Blue-Flame Bloom (`ImageFilter::FrostfireBloom`, `fx = 5`)**:
   - In `DrawProjectileTrail()` ([LevelingVfx.cpp](file:///c:/Users/Miaozb/Desktop/AI/project/PVZ1/src/Lawn/System/LevelingVfx.cpp#L3976)) for Frostfire IDs (`3`: `FrostFlameShock`, `6`: `MagmaMelon`/Blue Frostfire Melon, `8`: `BlueFrostfire`, `9`: `UltimateBlueGatling`, `10`: `UltimateFrostfireTri`, and `UltimateFrostfireMelon`):
     - Under `GraphicsStateGuard`, set `g->SetDrawMode(DRAWMODE_ADDITIVE)` + `g->SetImageFilter(ImageFilter::FrostfireBloom)` and emit **1** elongated `mGlowImage` halo quad per projectile (replacing stacked multi-alpha glow layers).
   - In `VfxManager::DrawAirLayer()` ([LevelingVfx.cpp](file:///c:/Users/Miaozb/Desktop/AI/project/PVZ1/src/Lawn/System/LevelingVfx.cpp#L5332)): emit Frostfire spark/snowflake blooms (`p.mColor` dominated by blue-cyan) with `FrostfireBloom` inside the **same** `glowBatch` — **wait**: remember `TriBatcher::Flush()` calls `mG->DrawTrianglesTex(...)` once per `Flush()` using `g->mFilter`! To emit mixed `None` + `FrostfireBloom` + `CoreChargeGlow` in **1 single `DrawTrianglesTex` batch**, either split into 2 tiny `TriBatcher` flushes (still **0 GL `DrawCommand` splits** because `AcquireSlot()` ignores `imageFilter`!) — so `glowBatchNone` + `glowBatchFrostfire` submit into the **exact same GPU draw call**!
2. **Demolisher Core Charge Glow (`ImageFilter::CoreChargeGlow`, `fx = 6`)**:
   - In `DrawDemolisherCoreAndRing()` ([LevelingVfx.cpp](file:///c:/Users/Miaozb/Desktop/AI/project/PVZ1/src/Lawn/System/LevelingVfx.cpp#L6654)):
     - **Armed path**: keep the ground hazard fill/12-tick warning ring, then draw the **single** torso plasma orb glow using `mGlowImage` + `DRAWMODE_ADDITIVE` + `ImageFilter::CoreChargeGlow` with radius `(orbR * 2.6f) * (1.0f + 0.25f * aCharge)` and `v_color = WithAlpha(orbCol, 185 + 70 * aCharge)`. That automatically renders the **violet hazard corona + pulsing tint mid-ring + incandescent white-gold core** in **1 texture tap**!
     - **Optional batch optimization**: when `mDestImage->CanMixBlendModes()` is true (GL backend), emit `hazardBatch` (`PremulNormal`) and `glow`/`core`/`flare` (`PremulAdditive`) in a single `BltTrianglesTexMixed` pass — cutting **4 `DrawCommand`s → 2** (1 `mWhiteImage` + 1 `mGlowImage`, or **1 total** if `mWhiteImage` + `mGlowImage` share `AcquireSlot()` slots `0` and `1`!).
     - **Disarmed (`theDisarmed == true`) path**: keep crisp emerald-cyan safe core using `ImageFilter::None` (cool non-volatile visual contrast!).
3. **Optional `Graphics` Convenience Wrapper** ([Graphics.h](file:///c:/Users/Miaozb/Desktop/AI/project/PVZ1/src/SexyAppFramework/graphics/Graphics.h#L95-L120)):
   - Expose `void SetImageFilter(ImageFilter theFilter);` and `ImageFilter GetImageFilter() const;` (note `GraphicsState::mFilter` is already saved/restored by `GraphicsStateGuard` at `Graphics.cpp:57` and reset at `Graphics.cpp:81`!).
   - *Do not* rely on `Graphics` wrapper inside `ReanimatorCache` software paths expecting shader visuals — `MemoryImage` continues to render normal tint/alpha cleanly.

### 3.5 `PVZP_LOW_MEMORY` Compliance Verification
- Zero new `MemoryImage` allocations (`mWhiteImage` stays `4×4` = 64 B; `mGlowImage` stays `64×64` = 16 KB, both lazily created only when `VfxManager` actually draws).
- `MAX_CACHED_UPLOAD_PIXELS` (`256K` under `PVZP_LOW_MEMORY`, `1M` default) untouched.
- Zero new `MAX_VERTICES` / `MAX_INDICES` growth (`32768` / `98304` unchanged — single `GLVertex` stays 32 bytes, VBO stays 1 MB max).
- Zero new fragment samplers (`u_tex0..u_tex3` unchanged), zero extra `glTexImage2D` uploads, zero FBOs.
- Low-memory fallback guard (optional polish under `#ifdef PVZP_LOW_MEMORY`): skip secondary spark-glow quads for `mShape == 4` streaks to further minimize mobile fill-rate, while keeping `FrostfireBloom` & `CoreChargeGlow` primary single-quad halos intact (only 1 quad each!).

---

## 4. Exact File & Function Touch-List for M8 Wave 2

| # | File | Exact Function / Symbol | Minimal Change | Owner |
| :---: | :--- | :--- | :--- | :--- |
| 1 | `src/SexyAppFramework/graphics/Image.h` | `enum class ImageFilter` (L63–69) | Append `ImpactFlash = 4`, `FrostfireBloom = 5`, `CoreChargeGlow = 6`. | `pvz-graphics-renderer` |
| 2 | `src/SexyAppFramework/graphics/Graphics.h/.cpp` | `Graphics::SetImageFilter` / `GetImageFilter` | Thin getter/setter around existing `GraphicsState::mFilter` (auto-guarded by `GraphicsStateGuard`). | `pvz-graphics-renderer` |
| 3 | `src/SexyAppFramework/graphics/GLRenderer.h/.cpp` | `SHADER_CODE` (L94–110) | Add `fx == 4` (`ImpactFlash`), `fx == 5` (`FrostfireBloom`), `fx == 6` (`CoreChargeGlow`); tighten `fx > 2.5` check. | `pvz-graphics-renderer` |
| 4 | `src/SexyAppFramework/graphics/GLRenderer.h/.cpp` | `Init()`, `SetViewOffset(float ox, float oy)` | Cache `mCanvasWidth`/`mCanvasHeight`; lazily flush + update `u_viewProj` with symmetric overscan padding when `(ox, oy)` changes; zero-cost no-op when `(0, 0)`. | `pvz-graphics-renderer` |
| 5 | `src/Lawn/System/LevelingVfx.h/.cpp` | `ImpactFxState`, `VfxManager::TriggerImpactFx(...)`, `GetImpactOffset(float& ox, float& oy)`, `Update()`, `Clear()`, `DrawAirLayer()` | Transient zero-RNG hitstop/flash/shake state + single additive fullscreen flash quad (`alpha <= 120/255`). | `pvz-graphics-renderer` / `pvz-animation-effects` |
| 6 | `src/Lawn/System/LevelingVfx.cpp` | `DrawProjectileTrail()` (L3976), `DrawAirLayer()` (L5332), `DrawDemolisherCoreAndRing()` (L6654) | Wire `FrostfireBloom` (`fx=5`) and `CoreChargeGlow` (`fx=6`) single-tap halos; keep `mGlowImage` batches merged (same `DrawCommand`). | `pvz-animation-effects` |
| 7 | `src/Lawn/Board.cpp` | `Board::DrawGameObjects()` / `Board::Draw()` (L10577), `Board::TriggerFusionEntryWarcry()` (L14848) | Apply `SetViewOffset(ox, oy)` around world pass and restore `(0, 0)` before modals/debug text; call `mLevelVfx.TriggerImpactFx(...)` on Tier-2 Ultimate Warcry (priority `1`). | `pvz-board-core` |
| 8 | `src/Lawn/Zombie.cpp` | `CheckAdaptiveBossPhaseTransition()` (L908), `TriggerMutantDeathEffects()` (L745), Boss draw | Trigger `ImpactFx` priority `2` (Boss P2/P3) and priority `3` (Demolisher detonation; replace `ShakeBoard(3,5)` under level system to eliminate `Rand(3)`); apply transient `ImageFilter::ImpactFlash` (`4–6` cs) on Boss body draw. | `pvz-combat-zombies` |

*Explicitly untouched (zero churn)*: `src/PvzpLib/FilterEffect.h`, `src/SexyAppFramework/graphics/MemoryImage.cpp`, `src/SexyAppFramework/graphics/SWTri*`, `src/Lawn/System/SaveGame.cpp`, `scripts/pvzp-v4-converter.py`, `src/Resources.*`, `src/ConstEnums.h`.

---

## 5. Dual-GLSL Shader & Runtime Validation Checklist (M8 Wave 2 Gate)

### 5.1 Static GLSL ES 1.00 (`#version 100`) & GLSL 1.20 (`#version 120`) Audit
- [ ] **No GLSL 3.00 syntax**: zero `in`/`out`/`layout`/`texture()`/`uint` — uses `VERT_IN`/`V2F`/`FRAG_OUT`/`TEX2D` only.
- [ ] **No integer attributes or dynamic sampler indexing**: `u_tex0..u_tex3` unchanged; `fx` uses `floor(v_meta.y * 0.5)`.
- [ ] **No `int <-> float` implicit casts**: every constant literal has a decimal point (`0.0`, `1.0`, `1.18`, `0.42`, `5.2`, `0.96`).
- [ ] **No `pow(0, y)` / division by zero**: quartic core falloff uses `a2 = a * a; core = a2 * a2;`; existing HSL division retains `max(..., 1e-4)`.
- [ ] **Exact `mediump float` range check**: `v_meta.y` max `13` (`<= 2048`), `fx` max `6` (`<= 2048`), `clamp(..., 0.0, 1.0)` on all final RGB/A outputs.
- [ ] **`sizeof(GLVertex) == 32`** static assert passes on MSVC x64, MSVC x86, Clang, and GCC.
- [ ] **Zero-compile-error check on BOTH paths**: run Windows native build twice — once on default ANGLE/GLES 2.0 path (`gDesktopGLFallback == false`, `#version 100`) and once with Desktop GL 2.1 fallback (`gDesktopGLFallback == true`, `#version 120`). Also confirm clean shader log (no driver warnings).

### 5.2 Visual, Batch & Determinism Verification
- [ ] **Edge-artifact check during shake**: trigger priority-3 Demolisher detonation on 16:9 widescreen (letterboxed 4:3) and confirm zero black gap or un-cleared garbage along all 4 viewport edges while shifting `±4.5px`.
- [ ] **Modal isolation check**: confirm F1 Codex, Roguelike Draft Modal, Tooltips, and Debug Text remain unshaken (`SetViewOffset(0, 0)`) and unaffected by `ImpactFlash`.
- [ ] **Border-bleed check on `mGlowImage`**: confirm `FrostfireBloom` & `CoreChargeGlow` render strictly circular smooth halos with zero square quad borders (`texel.a == 0` -> `fragColor.a == 0`!).
- [ ] **White-hot core contrast**: verify `CoreChargeGlow` preserves an incandescent white-gold center even when `v_color` is saturated crimson (`charge >= 0.70`), and `ImpactFlash` preserves `15%` internal ink/shading lines on Boss P2/P3 flashes.
- [ ] **Draw-call regression check**: confirm `GLRenderer::mCommands.size()` does **not** increase relative to M7 during heavy Frostfire + 5-Demolisher waves (`FrostfireBloom`/`CoreChargeGlow`/`None` merge cleanly inside `AcquireSlot()`!).
- [ ] **Software path check (`ReanimatorCache`)**: confirm offscreen `MemoryImage` plant/zombie thumbnails and Zen Garden icons render identically with zero crashes.
- [ ] **`.dmo` determinism & `.v4` save invariance**: run existing CTest suite + `.dmo` replay verification (`pvz-test-engineer`) to verify zero RNG calls added and zero save-schema drift.
- [ ] **`PVZP_LOW_MEMORY` build check**: compile with `-DPVZP_LOW_MEMORY=ON` and confirm zero extra textures, zero FBOs, and clean warning-free build (`/W4` / `-Wall -Wextra`).
