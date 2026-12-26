<!-- SPDX-License-Identifier: LGPL-3.0-or-later -->

# Iter 7 (M7) Platform & Persistence Contract

Scope: On-disk `.v4` TLV contract inside `SAVE4_CHUNK_LEVELING` (chunk ID `21`), `MutantZombieType` Tag `13` upper-bound extension, `.dmo` v8 determinism & modal pause guards, and `tests/test_leveling_v4_parity.py` expansion.

---

## 1. New Optional TLV Tag `16` — `LEVELING_FIELD_M7_ROGUELIKE`

Inside `enum LevelingFieldIdV4 : uint32_t` in [SaveGame.cpp](file:///c:/Users/Miaozb/Desktop/AI/project/PVZ1/src/Lawn/System/SaveGame.cpp#L1962-L1979):
- **Never renumber or repurpose tags `1..15`.**
- Append:
  ```cpp
  LEVELING_FIELD_M7_ROGUELIKE = 16
  ```
- Fixed payload constants (mirrored identically in `SaveGame.cpp` and [pvzp-v4-converter.py](file:///c:/Users/Miaozb/Desktop/AI/project/PVZ1/scripts/pvzp-v4-converter.py#L59-L77)):
  - `LEVELING_M7_ROGUELIKE_SIZE = 28` bytes
  - `LEVELING_MAX_ROGUELIKE_RELIC_ID = 12` (`RoguelikeRelicId` `1..12`; `0` = none/empty slot)
  - `LEVELING_MAX_ROGUELIKE_OFFERS = 3`
  - `LEVELING_VALID_ROGUELIKE_RELIC_MASK = 0x00001FFE` (bits `1..12` inclusive; bit `0` and bits `13..31` reserved `0`)

### 1.1 Exact Little-Endian Wire Layout (`28` bytes, `struct` format `<IIIIIii`)

| Offset | Size | Type | C++ `Board` Field | Converter Key (`m7_roguelike`) | Default | Valid Range / Semantics |
| :--- | :---: | :---: | :--- | :--- | :---: | :--- |
| `0x00` | 4 | `uint32_t` | `mAcquiredRelicMask` | `acquired_relic_mask` | `0` | Bit `id` set for owned `RoguelikeRelicId` `1..12` (mask `0x00001FFE`) |
| `0x04` | 4 | `uint32_t` | `mPendingOfferCount` | `pending_offer_count` | `0` | `0..3`; active draft cards persisted across save/background suspend |
| `0x08` | 4 | `uint32_t` | `mPendingOfferIds[0]` | `pending_offer_id_0` | `0` | `0..12` (`0` when slot unused or `>= mPendingOfferCount`) |
| `0x0C` | 4 | `uint32_t` | `mPendingOfferIds[1]` | `pending_offer_id_1` | `0` | `0..12` (`0` when slot unused or `>= mPendingOfferCount`) |
| `0x10` | 4 | `uint32_t` | `mPendingOfferIds[2]` | `pending_offer_id_2` | `0` | `0..12` (`0` when slot unused or `>= mPendingOfferCount`) |
| `0x14` | 4 | `int32_t` | `mLastDraftFlagWave` | `last_draft_flag_wave` | `-1` | `-1` = no draft triggered yet; `>= 0` = last flag wave index drafted |
| `0x18` | 4 | `int32_t` | `mSolarDynamoSunAccum` | `solar_dynamo_sun_accum` | `0` | `>= 0`; accumulated sun counter for Solar Dynamo relic |

Total: `4 + 4 + 4 + 4 + 4 + 4 + 4 = 28` bytes. All fields serialize via `PortableSaveContext::SyncUInt32` / `SyncInt32` (`ToLE*`/`FromLE*`); never raw-dump structs. Flat converter keys `pending_offer_id_0..2` follow the existing `LEVELING_HERO_SKILLS_FIELDS` (`skill_cooldown_0..3`) convention.

### 1.2 Write Condition & Backward Compatibility

```cpp
static bool HasNonDefaultM7RoguelikeV4(const Board* theBoard)
{
    return theBoard->mAcquiredRelicMask != 0U ||
        theBoard->mPendingOfferCount != 0U ||
        theBoard->mLastDraftFlagWave >= 0 ||
        theBoard->mSolarDynamoSunAccum != 0;
}
```

- **Omission rule**: Tag `16` is written in `WriteLevelingChunkV4` **only when `HasNonDefaultM7RoguelikeV4(theBoard)` is `true`**. When `mPendingOfferCount == 0`, stale values in `mPendingOfferIds[0..2]` do **not** trigger emission (writer emits `0U` for slots `>= mPendingOfferCount` when Tag `16` is emitted).
- **Chunk emission**: `ShouldWriteLevelingChunkV4` must also return `true` when `HasNonDefaultM7RoguelikeV4(theBoard)` is `true`.
- **M1–M6 `.v4` saves (no Tag `16`)**: `ResetBoardLevelingState` initializes `mAcquiredRelicMask = 0U`, `mPendingOfferCount = 0U`, `mPendingOfferIds = {0U, 0U, 0U}`, `mLastDraftFlagWave = -1`, `mSolarDynamoSunAccum = 0`. Missing Tag `16` leaves all defaults intact.
- **Older binaries reading M7 saves**: Existing `ApplyLevelingTagV4` (`default: return true;`) skips Tag `16` cleanly; existing `pvzp-v4-converter.py` preserves it under `_unknown_16` (base64) losslessly.

### 1.3 Load Sanitization (`SaveGame.cpp`) vs. Converter Parsing (`pvzp-v4-converter.py`)

- **`SaveGame.cpp` (`ApplyLevelingTagV4`, `case LEVELING_FIELD_M7_ROGUELIKE`)**:
  - Reject (return `false`) if `theTagSize != LEVELING_M7_ROGUELIKE_SIZE` (`28U`) or `c.mFailed`.
  - Sanitize `mAcquiredRelicMask = aMask & LEVELING_VALID_ROGUELIKE_RELIC_MASK`.
  - Clamp `aCount = std::min(aCount, LEVELING_MAX_ROGUELIKE_OFFERS)`.
  - Filter slots `0..aCount-1`: accept `aId` only if `1U <= aId && aId <= LEVELING_MAX_ROGUELIKE_RELIC_ID`, not already in `mAcquiredRelicMask`, and not duplicated earlier in `mPendingOfferIds`; compact valid IDs to the front, zero trailing slots, and set `mPendingOfferCount` to the compacted count.
  - Clamp `mLastDraftFlagWave = (aWave >= -1) ? static_cast<int>(aWave) : -1`.
  - Clamp `mSolarDynamoSunAccum = std::max(0, static_cast<int>(aSunAccum))`.
  - **Mobile autosave note**: Persisting `mPendingOfferCount` + `mPendingOfferIds[0..2]` guarantees `SDL_EVENT_WILL_ENTER_BACKGROUND` suspend/relaunch resumes the exact same 3-card offer without re-rolling `Sexy::Rand`.
- **`scripts/pvzp-v4-converter.py`**:
  - Define `LEVELING_M7_ROGUELIKE_SIZE = 28`, `LEVELING_MAX_ROGUELIKE_RELIC_ID = 12`, `LEVELING_MAX_ROGUELIKE_OFFERS = 3`, `LEVELING_VALID_ROGUELIKE_RELIC_MASK = 0x00001FFE`, and `LEVELING_M7_ROGUELIKE_FIELDS`.
  - `parse_leveling`: match Tag `16`, enforce `len(field_data) == 28` (else raise `ConvError`, causing `parse_save_file` to preserve chunk `21` opaquely under `binary_chunks["LEVELING"]`), decode `<IIIIIii` into `section["m7_roguelike"]`. Follow Tag `12` precedent: keep parser lossless on raw `u32`/`i32` field values rather than rejecting unknown future enum IDs.
  - `write_leveling`: when `"m7_roguelike"` is present, require a `dict` containing all 7 keys and encode via `write_schema_field` (rejects non-dict, missing keys, `bool`, `str`, negative/`> 0xFFFFFFFF` `u32`, out-of-range `i32`).
  - `validate` / `known_leveling`: add `"m7_roguelike"` and warn on unknown keys inside `m7_roguelike`.
  - `print_info`: print relic count (`bin(mask).count("1")`), `pending_offer_count`, `last_draft_flag_wave`, and `solar_dynamo_sun_accum` when present.

---

## 2. Tag `13` (`LEVELING_FIELD_MUTANT_ZOMBIES`) Extension

Extend accepted `MutantZombieType` enum values from `1..5` to **`1..7`** with **zero wire-layout change**:
- New enum entries appended in `src/Lawn/System/LevelingSystem.h` (never renumber `0..5`):
  - `ShadowPhantomRider = 6`
  - `SiegeDemolisher = 7`
  - `Count = 8` (was `6`)
- **`SaveGame.cpp`**: Currently checks `static_cast<uint32_t>(LevelingSystem::MutantZombieType::Count)` dynamically ([SaveGame.cpp:3026](file:///c:/Users/Miaozb/Desktop/AI/project/PVZ1/src/Lawn/System/SaveGame.cpp#L3026)). Add explicit constant + compile-time parity guard next to `LEVELING_MAX_PROJECTILE_FUSION_EFFECT`:
  ```cpp
  static constexpr uint32_t LEVELING_MAX_MUTANT_ZOMBIE_TYPE = 7U;
  static_assert(
      LEVELING_MAX_MUTANT_ZOMBIE_TYPE + 1U == static_cast<uint32_t>(LevelingSystem::MutantZombieType::Count),
      "LEVELING_MAX_MUTANT_ZOMBIE_TYPE out of sync with MutantZombieType::Count");
  ```
- **`scripts/pvzp-v4-converter.py`**: Bump line 77 from `LEVELING_MAX_MUTANT_ZOMBIE_TYPE = 5` to `LEVELING_MAX_MUTANT_ZOMBIE_TYPE = 7`.
- **Unchanged `28`-byte Tag `13` record layout** (`<IIiiiii`):
  - `0x00` `u32` `zombie_id`, `0x04` `u32` `mutant_type` (`1..7`), `0x08` `i32` `frostplate_health`, `0x0C` `i32` `frostplate_max_health`, `0x10` `i32` `ability_timer`, `0x14` `i32` `stagger_timer`, `0x18` `i32` `phase`.
  - M6 saves containing only `mutant_type` `1..5` remain byte-for-byte identical. `ShadowPhantomRider` (`6`) and `SiegeDemolisher` (`7`) reuse `ability_timer`, `stagger_timer`, and `phase`; `frostplate_health` / `frostplate_max_health` remain `0` when unused.

---

## 3. `.dmo` v8 Determinism & Mode Safety Guards

1. **No Draft During `.dmo` Playback**:
   - Guard trigger, click/hotkey handling, and modal opening with `!mApp->mPlayingDemoBuffer` (matching [Board.cpp:1856](file:///c:/Users/Miaozb/Desktop/AI/project/PVZ1/src/Lawn/Board.cpp#L1856), [Board.cpp:10305](file:///c:/Users/Miaozb/Desktop/AI/project/PVZ1/src/Lawn/Board.cpp#L10305), and `IsLevelSystemActive()` at `Board.cpp:12383`).
   - While `mApp->mPlayingDemoBuffer` is `true`, never populate `mPendingOfferIds`, never draw the draft modal, and **never call `Sexy::Rand`** for relic generation.
2. **Mode & Scene Eligibility**:
   - Require `IsLevelSystemActive()` and `LevelingSystem::IsPlantLevelingAllowedInGameMode(mApp->mGameMode)` (automatically excludes mini-games, puzzles, Zen Garden, Tree of Wisdom, Bowling, Art Challenges, Intro, Upsell).
   - Also require `mApp->mGameScene == GameScenes::SCENE_PLAYING`, `!mLevelComplete`, and `mBoardFadeOutCounter < 0`.
   - Defer opening (leave `mPendingOfferCount > 0` pending, or defer trigger until clean frame) if `mShowCodexOverlay`, `mApp->GetDialogCount() > 0`, or `mApp->mCrazyDaveState != CrazyDaveState::CRAZY_DAVE_OFF`, so saved pause flags cannot clobber each other.
3. **Strict RNG Determinism**:
   - 3-card offer generation MUST use **`Sexy::Rand` exclusively** (never `std::rand`, `srand`, `MTRand`, `std::mt19937`, `std::random_device`, or wall-clock seeds).
   - Build the unacquired candidate list in deterministic ascending `RoguelikeRelicId` order (`1..12`), filtering out IDs already set in `mAcquiredRelicMask`; draw up to `min(3, candidateCount)` cards without replacement using `Sexy::Rand(aRemaining)`.
   - Never call `Sexy::Rand` from draw, tooltip, HUD, or VFX code paths (preserves `test_leveling_vfx_never_calls_gameplay_rng`).
4. **Safe Simulation Pause While Draft Modal Is Open**:
   - Mirror `Board::ToggleCodexOverlay()` ([Board.cpp:12943-12970](file:///c:/Users/Miaozb/Desktop/AI/project/PVZ1/src/Lawn/Board.cpp#L12943-L12970)):
     - **Open**: record `mDraftSavedPauseState = mPaused`, set `mPaused = true`, clear `mHeroSelectMode = false`, pause `mSoundSystem->GamePause(true)` and `mMusic->GameMusicPause(true)`.
     - **While open**: `Board::Update()` returns early at [Board.cpp:8256](file:///c:/Users/Miaozb/Desktop/AI/project/PVZ1/src/Lawn/Board.cpp#L8256) (halting simulation ticks, wave timers, cooldowns, and projectiles); block board planting/shovel, cursor previews, and Q/W/E/R skill hotkeys; accept only draft card selection (touch tap / click / `1..3`).
     - **Close** (card picked or deferred): restore `mPaused = mDraftSavedPauseState`, and unpause `mSoundSystem` / `mMusic` **only** when `!mDraftSavedPauseState`.
   - **Touch safety**: Offer cards are large tap targets with no hover-only required info (brief effect text rendered directly on card), working identically via mouse click and touch tap.

---

## 4. Test Plan (`tests/test_leveling_v4_parity.py`)

Current baseline: **15** test methods. Updates + **4** new methods bring the suite to **19** tests (`16+` satisfied).

### 4.1 Updates to Existing Parity Tests
- `test_leveling_tlv_tags_and_record_sizes_parity`:
  - Add `"LEVELING_FIELD_M7_ROGUELIKE": 16` (`len == 16`).
  - Add constant parity assertions for `LEVELING_M7_ROGUELIKE_SIZE` (`28`) and `LEVELING_MAX_MUTANT_ZOMBIE_TYPE` (`7`).
- `test_leveling_system_enums_contract_parity`:
  - Update `MutantZombieType` assertion to include `"ShadowPhantomRider": 6`, `"SiegeDemolisher": 7`, `"Count": 8`.
  - Add `RoguelikeRelicId` enum parity assertion (`1..12` contiguous, no renumbering, `Count == 13`).
- Extend `_build_synthetic_leveling_blob(...)` with optional `m7_roguelike: tuple | None = None` packing `struct.pack("<IIIIIii", *m7_roguelike)` under tag `16`.

### 4.2 Four New Test Methods (`15 -> 19` total)
1. **`test_m7_tag_16_roguelike_roundtrip_and_export_import`**:
   - Encode full chunk `21` containing Tag `16` with non-default mask (`0x00001FFE` and subset e.g. `0x0000010A`), `pending_offer_count = 3`, `pending_offer_ids = (2, 7, 12)`, `last_draft_flag_wave = 4`, `solar_dynamo_sun_accum = 175`.
   - Verify byte-exact `parse_save_file -> write_save_file` roundtrip, `export_document -> import_document -> write_save_file` roundtrip with zero warnings, and `print_info` output mentioning relic count, pending offer count, wave, and sun accumulator.
2. **`test_m7_tag_16_backward_compat_and_malformed_bounds`**:
   - Verify legacy M1–M6 chunk `21` containing Tags `1..15` (without Tag `16`) parses without error, omits `"m7_roguelike"`, and re-encodes byte-identically.
   - Verify Tag `16` with invalid lengths `(0, 4, 24, 27, 29, 32)` raises `ConvError` in `parse_leveling`, and falls back to opaque `binary_chunks["LEVELING"]` with lossless `write_save_file` in `parse_save_file`.
   - Verify `write_leveling` rejects non-dict, missing any of the 7 keys, negative/`> 0xFFFFFFFF`/`bool`/`str` for `u32` fields, and out-of-`i32` values for `last_draft_flag_wave` / `solar_dynamo_sun_accum`.
3. **`test_m7_mutant_types_6_7_tag_13_roundtrip_and_bounds`**:
   - Verify Tag `13` roundtrips `mutant_type = 6` (`ShadowPhantomRider`) and `7` (`SiegeDemolisher`) inside the unchanged `28`-byte record layout alongside M6 types `1` and `5`, including `export_document` / `import_document` parity.
   - Verify `LEVELING_MAX_MUTANT_ZOMBIE_TYPE == 7` matches `MutantZombieType::Count - 1` in `LevelingSystem.h`, and confirm `SaveGame.cpp` contains the `static_assert` tying `LEVELING_MAX_MUTANT_ZOMBIE_TYPE + 1U` to `MutantZombieType::Count`.
4. **`test_m7_roguelike_demo_and_rng_guards`**:
   - Static contract audit over `src/Lawn/Board.cpp` and `src/Lawn/System/LevelingSystem.cpp` verifying Roguelike draft trigger/open code checks `!mApp->mPlayingDemoBuffer` (or `IsLevelSystemActive()`), uses `Sexy::Rand` exclusively (no `std::rand`, `srand`, `MTRand`, `mt19937`, `random_device`), and saves/restores `mPaused` around the draft modal.
   - Also extend `test_spdx_lgpl_headers_present` to cover any newly added M7 source/header files.
