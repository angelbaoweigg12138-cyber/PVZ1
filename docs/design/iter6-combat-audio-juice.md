<!--
Copyright (C) 2026 Zhou Qiankang <wszqkzqk@qq.com>
SPDX-License-Identifier: LGPL-3.0-or-later
-->

# M6 Combat Foley & Juice Sound Map (`iter6-combat-audio-juice.md`)

| Metadata | Value |
| :--- | :--- |
| **Document ID** | `AUDIO-SPEC-006` (Iteration #6 / Milestone M6) |
| **Status** | Design Lock (Spec-Only — Ready for Phase 1 PC C++ Implementation) |
| **Engine Baseline** | `PvzpFoley` (`MAX_FOLEY_TYPES = 110`, `NUM_FOLEY = 104`, `MAX_FOLEY_INSTANCES = 8`), `SDLSoundManager` (`MAX_CHANNELS = 32`, `MIX_Mixer`), `SDLSoundInstance::AdjustPitch` (semitones: `1.059463^n`), `Music` (`mainmusic.mo3` Burst Engine) |
| **Companion Specs** | `iter6-multistage-fusion-tree.md` (`GDD-EPIC-006`), `iter6-unique-systems-evolution.md` (`GDD-EPIC-006B`), `iter6-zombie-evolution-spec.md` (`SPEC-COMBAT-ZOMBIES-006`) |
| **Clean-Room Policy** | **100% Native PopCap Cue Layering** — uses only existing `FoleyType` (`FOLEY_*`) and `Sexy::SOUND_*` IDs from `src/Resources.h` & `src/PvzpLib/PvzpFoley.cpp`. Zero new `.wav/.ogg` asset dependencies; `PVZP_LOW_MEMORY` LRU cache friendly. |
| **Author** | `pvz-audio-music` |

---

## 0. Mixer & `3x`-Speed Safety Architecture (Mandatory Guardrails)

### Verified Engine Constraints
1. **Global Channel Budget (`SoundManager.h:36`)**: `SDLSoundManager` caps concurrent `MIX_Track` voices at **`MAX_CHANNELS = 32`**.
2. **`PlaySample` Has Zero Throttling (`SexyAppBase.cpp:3491`)**: Calling `PlaySample()` directly creates an unthrottled auto-release track with no 10-tick dedupe. **Never call `PlaySample()` inside per-projectile, per-tick, or multi-target AoE combat loops.**
3. **Why Vanilla `10U` Cooldown Breaks at `3x` Speed (`PvzpFoley.cpp:195` & `LawnApp.cpp:1597`)**:
   - `SoundSystemHasFoleyPlayedTooRecently` checks `gSexyAppBase->mUpdateCount - mStartTime < 10U`.
   - At `mGameSpeedMultiplier == 3` (`3x` speed), `LawnApp::UpdateFrames()` steps `mUpdateCount` **3 times per frame (~300 ticks/sec)**. Thus `10U` shrinks from `100 ms` down to **`33.3 ms` real wall-clock time** — causing rapid `BlueGatling` / `FrostfireTri` volleys to spam `FOLEY_IGNITE` / `FOLEY_FROZEN` at 30 Hz and saturate all 32 mixer channels.
4. **Additive Float PCM Clipping**: `SDLSoundManager` outputs `SDL_AUDIO_F32` without a built-in master limiter. Layering 3 full-volume (`1.0`) SFX simultaneously clips above `0 dBFS`.

### Required M6 Safety Rules (Zero `.v4` / `.dmo` Impact)
| Guardrail | Exact Rule | Purpose |
| :--- | :--- | :--- |
| **Speed-Scaled Cooldown (`PlayCombatFoley`)** | Gate high-frequency cues by **wall-clock equivalent ticks**: `minTicks = (minWallMs / 10) * std::max(1, app->GetGameSpeedMultiplier())` (or `SDL_GetTicks() - lastWallMs >= minWallMs` on a non-gameplay cosmetic cooldown table). | Guarantees identical ear-safe cadence at `1x`, `2x`, and `3x` speed without affecting `.dmo` determinism (`mGameSpeedMultiplier` is already disabled in demo mode). |
| **Per-Layer Gain Budget** | 2-layer cue: max `0.75 + 0.65`. 3-layer fanfare/shatter: max `0.80 + 0.70 + 0.55`. Use `SoundInstance::SetVolume(gain)` (or `PvzpFoley` helper overload) on secondary accents. | Prevents summed float PCM peaks `> 1.0` when music + combat SFX overlap. |
| **Deterministic Musical Pitch** | Use `PlayFoleyPitch(type, semitones)` with **bounded range `[-5.0, +7.0]`** for combat cues. Reserve random `mPitchRange` only for organic splats; use fixed harmonic intervals (`+3`, `+4`, `+5`, `+7`) for fanfares/reactions. | Prevents ear-piercing `+10` semitone shrieks at `3x` speed and makes Tier-2 / Combo audio instantly recognizable. |
| **`FOLEY_PRIZE` De-Overloading** | Existing code plays `FOLEY_PRIZE` on Tier-1 Fusion, Hero Ascend, every Hero Ult, Overdrive, and Boss Death — causing 10-tick collision drops. Tier-2 Evolution, Command Order, and Combos **avoid `FOLEY_PRIZE` as sole lead** and use distinct harmonic/elemental layers. | Eliminates silent audio drops when multiple events fire in the same 100 ms window. |
| **Burst Delay Queue (`1–2` light delayed beats)** | Multi-beat fanfares (e.g., Tier-2 Evolution, Skill Combos) schedule beat 1/2 via a tiny `PendingAudioCue` ring (`cap 8`, `mWallDelayMs`) ticked once per render frame (`i == 0` in `LawnApp::UpdateFrames`), NOT `mUpdateCount`, so arpeggios stay crisp even at `3x` speed! | Keeps 3-note ascending chords musical instead of smeared into 30 ms noise at `3x`. |

---

## 1. Tier-2 Ultimate Evolution Fanfare (Distinct from Tier-1 Fusion)

- **Existing Tier-1 Baseline (`Board.cpp:539-540`)**: Simultaneous `FOLEY_PRIZE` + `FOLEY_CHIME` (`0.0` semitones, flat 2-hit ding).
- **Tier-2 Target Feel ("融合以后再融合")**: A **3-beat ascending harmonic triad (`+2 -> +5 -> +7` semitones, `0 / +90 / +180 ms` wall-clock)** anchored by a warm power swell and stamped with the Ultimate's **Lineage Elemental Signature**.

| Beat / Timing (Wall-Clock) | Cue (`FoleyType` / `SOUND_*`) | Pitch (Semitones) | Gain | Wall Cooldown | Role & Distinction vs Tier-1 |
| :--- | :--- | :---: | :---: | :---: | :--- |
| **Beat 0 (`0 ms`) — Ignition Swell** | `FOLEY_PLANTGROW` + `SOUND_LIGHTFILL` (via `GetSoundInstance`) | `+2.0` / `0.0` | `0.75` / `0.65` | `250 ms` | Rising botanical/energy surge; skips Tier-1's plain `FOLEY_PRIZE` opening. |
| **Beat 1 (`+90 ms`) — Ascension Fifth** | `FOLEY_CHIME` + `FOLEY_ART_CHALLENGE` (`SOUND_DIAMOND`) | `+5.0` / `+7.0` | `0.70` / `0.65` | `250 ms` | Bright major-leap crystal chord (`P4` + `P5` above Tier-1's unison chime). |
| **Beat 1 (Hero-Inherited Override)** | Replace `FOLEY_ART_CHALLENGE` with `FOLEY_FINAL_FANFARE` | `+2.0` | `0.70` | `500 ms` | Sovereign Lord gravitas when `mIsHero == true`. |
| **Beat 2 (`+180 ms`) — Lineage I (`14, 15`)** | `FOLEY_FIREPEA` + `FOLEY_SNOW_PEA_SPARKLES` | `+3.0` / `+4.0` | `0.58` / `0.60` | `200 ms` | **Frostfire DPS**: incandescent blue-flame + ice sparkle tail. |
| **Beat 2 (`+180 ms`) — Lineage II (`16, 17`)** | `FOLEY_COB_LAUNCH` + `FOLEY_CHERRYBOMB` | `-2.0` / `+4.0` | `0.65` / `0.42` | `200 ms` | **Artillery & Blast**: cannon thump + tight crisp detonation snap. |
| **Beat 2 (`+180 ms`) — Lineage III (`18, 19`)** | `FOLEY_MAGNETSHROOM` + `FOLEY_SHIELD_HIT` | `+2.0` / `-3.0` | `0.65` / `0.58` | `200 ms` | **Fortress & Melee**: magnetic hum + heavy iron anvil lock. |
| **Beat 2 (`+180 ms`) — Lineage IV (`20, 21`)** | `FOLEY_FUME` + `FOLEY_FROZEN` | `-4.0` / `+4.0` | `0.58` / `0.55` | `200 ms` | **Shadow / Glacial**: deep mist exhale + sub-zero crystal lock. |
| **Locked Evolution Reject (`<Lv.3` / short Sun)** | `SOUND_TAP` (via throttled `GetSoundInstance`) | `-5.0` | `0.65` | `120 ms` | Soft low tactile thud on touch release — never spams harsh `SOUND_BUZZER`. |

---

## 2. Blue Frostfire Ignition & Shatter Impact

- **Targets**: `BlueTorch` (`11`), `UltimateFrostfireTri` (`15`) living conduit, `FrostFlame` (`4`), `MagmaMelon` (`9`), `UltimateBlueGatling` (`14`), `UltimateFrostfireMelon` (`16`).
- **3x-Speed Hazard**: `UltimateBlueGatling` fires 4 bolts `10 cs` apart; behind a `BlueTorch` this triggers 4 ignitions + 4 impacts per volley (`12+` SFX/sec at `3x`). Strict wall-clock cooldowns below keep the mix crisp and airy.

| Event | Primary Layer (`Pitch`, `Gain`) | Secondary / Accent Layer (`Pitch`, `Gain`) | Wall Cooldown (`3x` Safe) | Sonic Signature & Anti-Spam Notes |
| :--- | :--- | :--- | :---: | :--- |
| **Pea -> Blue Frostfire Ignition** (`BlueTorch` / `UltimateFrostfireTri`) | `FOLEY_IGNITE` (`+5.5`, `0.50`) | *(Every 4th ignition or `TwinFrost` upgrade)*: `FOLEY_SNOW_PEA_SPARKLES` (`+3.0`, `0.40`) | `110 ms` / `180 ms` | Deterministic high-shelf `+5.5` semitone cool-plasma hiss (distinct from vanilla red fireball's random `0..+5`); prevents 4-barrel gatling machine-gunning. |
| **Blue Frostfire Standard Impact** (Non-shatter hit) | `FOLEY_FIREPEA` (`+2.5`, `0.52`) | `FOLEY_SPLAT` (`+3.0`, `0.38`) | `95 ms` | Tight blue-flame whoosh + light splat; bypasses `PlaySample` completely. |
| **Blue Frostfire Shatter Crit** (`+35%/+40%` vs Chilled/Frozen) | `FOLEY_FROZEN` (`+5.0`, `0.52`) | `FOLEY_VASE_BREAKING` (`+5.0`, `0.48`) | `140 ms` / `160 ms` | Unmistakable high-crystalline **ice-crack** telegraph confirming shatter bonus damage! |
| **Cryo-Blue Nova** (`UltimateBlueGatling` Lv.5 `20%` proc / `FrostFlameShock`) | `FOLEY_SNOW_PEA_SPARKLES` (`+2.0`, `0.65`) | `FOLEY_FROZEN` (`+2.0`, `0.55`) | `180 ms` | Airy frost-bloom shimmer; leaves room for gatling rhythm underneath. |
| **Giant Glacial Meteor Impact** (`UltimateFrostfireMelon` 2nd/3rd lob & Lord Ult) | `FOLEY_MELONIMPACT` (`-2.0`, `0.78`) | `FOLEY_EXPLOSION` (`+3.0`, `0.42`) + `FOLEY_SNOW_PEA_SPARKLES` (`+2.0`, `0.60`) | `220 ms` | Heavy low melon smash + tight blast crack + icy linger sparkle. |

---

## 3. Frostplate Elite Shatter & Black Football Helmet Strip

- **Targets**: `MutantZombieType::FrostplateElite` (`1`) and `MutantZombieType::BlackFootballVanguard` (`2`) from `SPEC-COMBAT-ZOMBIES-006`.

### 3.1 `FrostplateElite` (霜甲重装精英)
| State / Trigger | Primary Layer (`Pitch`, `Gain`) | Secondary Layer (`Pitch`, `Gain`) | Wall Cooldown | Gameplay Readability |
| :--- | :--- | :--- | :---: | :--- |
| **Intact Plate Deflect** (`50%` DR non-Blue hit) | `FOLEY_PLASTIC_HIT` (`+6.0`, `0.48`) | `FOLEY_SHIELD_HIT` (`+4.0`, `0.34`) | `110 ms` | Brittle glazed-shell "tink" telegraphing cryo resistance (never dull flesh splat). |
| **Blue Frostfire Plate Shred** (`2.5×` shatter damage vs plate) | `FOLEY_VASE_BREAKING` (`+3.0`, `0.62`) | `FOLEY_FIREPEA` (`+4.0`, `0.48`) | `130 ms` | Immediate cracking feedback confirming Blue Frostfire counter-play is melting the plate. |
| **Frostplate Break (`BreakFrostplate` -> `0 HP`)** | `FOLEY_VASE_BREAKING` (`+1.0`, `0.80`) | `FOLEY_FROZEN` (`+2.0`, `0.70`) + `FOLEY_SHIELD_HIT` (`-2.0`, `0.65`) | `200 ms` | Heavy 3-layer ice-plate rupture; caps board-wide shatter spikes during `[W]` AoE. |
| **Magnet Instant Plate Strip** (`Magnet-shroom` / `MagnetNut` / `SolarMagnetAegis`) | `FOLEY_MAGNETSHROOM` (`+1.0`, `0.75`) | `FOLEY_VASE_BREAKING` (`+1.5`, `0.72`) + `FOLEY_FROZEN` (`+3.0`, `0.55`) | `200 ms` | Metallic rip directly followed by glacial crack + `180 cs` stun beat. |

### 3.2 `BlackFootballVanguard` (黑橄榄禁疗先锋)
| State / Trigger | Primary Layer (`Pitch`, `Gain`) | Secondary Layer (`Pitch`, `Gain`) | Wall Cooldown | Gameplay Readability |
| :--- | :--- | :--- | :---: | :--- |
| **Heavy Vanguard Bite** (`+30%` bite while helm intact) | `FOLEY_BIGCHOMP` (`-3.0`, `0.68`) | `FOLEY_LOW_GROAN` (`-2.0`, `0.45`) | `260 ms` | Deep predatory crunch warning frontline tanks are taking boosted + anti-heal hits. |
| **Anti-Heal Suppression Tick** (`-85%` heal suppressed) | `FOLEY_YUCK` (`-4.0`, `0.28`) | *(None — keep subtle)* | `1200 ms` | Very low-volume sickly squelch once per second max so player notices heal suppression without fatigue. |
| **Magnet Helmet Strip** (`StripBlackFootballAura` via Magnet) | `FOLEY_MAGNETSHROOM` (`+3.0`, `0.78`) | `FOLEY_NEWSPAPER_RIP` (`+2.0`, `0.55`) + `FOLEY_THUMP` (`-2.0`, `0.68`) | `240 ms` | Magnetic yank + aura-severing tear + `220 cs` stagger slam! |
| **Ballistic Helmet Pop** (`DropHelm()` at `0` helm HP) | `FOLEY_CERAMIC` (`-3.0`, `0.75`) | `FOLEY_NEWSPAPER_RIP` (`+2.0`, `0.52`) + `FOLEY_CHIME` (`+6.0`, `0.48`) | `240 ms` | Heavy shell shatter + aura rip + bright reward chime (`"DISARMED!"`). |

---

## 4. Tactical Skill Overcharge (`Q+/W+/E+/R+`) & 6 Skill Combos

- **Targets**: `MAX_TACTICAL_ENERGY = 150` (`125+` Overcharge threshold) and `6.0s` (`600 cs`) Primer Combo Window from `GDD-EPIC-006B`.

### 4.1 Overcharge State & 4 Overcharged Casts
| Event / Skill | Primary Layer (`Pitch`, `Gain`) | Secondary / Accent Layer (`Pitch`, `Gain`) | Wall Cooldown | Contrast vs Base Skill (`<= 100` EN) |
| :--- | :--- | :--- | :---: | :--- |
| **Overcharge Threshold Crossed (`>= 125 EN`)** | `FOLEY_COFFEE` (`+4.0`, `0.52`) | `SOUND_CHIME` (`+7.0`, `0.40`) | `800 ms` | Crisp upward electric-ready spark; plays only on crossing `124 -> 125+`. |
| **`[⚡超载]` Toggle Pill Tap** | `SOUND_TAPGLASS` (`+4.0` arm / `-2.0` disarm, `0.62`) | *(None)* | `80 ms` | Clean glass-crystal click for PC & Touch toggle confirmation. |
| **`[Q+]` 超载阳爆 (Overcharged Sun Surge)** | `FOLEY_SUN` (`+3.0`, `0.72`) | `FOLEY_CHIME` (`+4.0`, `0.70`) + `FOLEY_MONEYFALLS` (`+2.0`, `0.58`) | `300 ms` | Base `[Q]` (`FOLEY_SUN` + `FOLEY_CHIME`) expanded with cascading coin/sun rain (`5` suns + `-100` Evo discount). |
| **`[W+]` 永冻裂变 (Overcharged Absolute Zero)** | `FOLEY_FROZEN` (`-2.0`, `0.82`) | `FOLEY_THUNDER` (`+2.0`, `0.62`) + `FOLEY_VASE_BREAKING` (`+2.0`, `0.60`) | `300 ms` | Base `[W]` (`FOLEY_FROZEN`) elevated with thunder crack + brittle-armor shatter (`+20%` vuln). |
| **`[E+]` 极限超频 (Overcharged Overdrive)** | `FOLEY_JALAPENO_IGNITE` (`+4.0`, `0.62`) | `FOLEY_PRIZE` (`+3.0`, `0.70`) + `FOLEY_FIREPEA` (`+5.0`, `0.52`) | `300 ms` | Base `[E]` (`FOLEY_PRIZE`) supercharged with searing ignition flare (`+60%` atk spd & `+1` pierce). |
| **`[R+]` 皇权号令 (Overcharged Crown / Command)** | `FOLEY_FINAL_FANFARE` (`+2.0`, `0.78`) | `FOLEY_THUMP` (`0.0`, `0.70`) + `FOLEY_ART_CHALLENGE` (`+5.0`, `0.55`) | `400 ms` | Imperial Rank-II ascension fanfare + shockwave authority slam. |

### 4.2 Six Tactical Skill Combo Reactions (`+60 ms` Wall-Clock Reaction Accent)
*Rule*: Follow-up skill plays normally at `t = 0 ms`; consuming a valid primer fires the 2-layer **Reaction Accent** at `t = +60 ms` wall-clock (`wallCooldown = 300 ms`) so both cues read clearly without muddying transients.

| Primer -> Follow-Up | Reaction Name | Reaction Accent Layers (`Pitch`, `Gain`) | Energy / Gameplay Hook Matched |
| :--- | :--- | :--- | :--- |
| **`[Q]` Sun -> `[W]` Ice** | **霜露丰年 (Dewfrost Harvest)** | `FOLEY_SNOW_PEA_SPARKLES` (`+4.0`, `0.68`) + `FOLEY_COIN` (`+2.0`, `0.62`) | Sparkling ice-dew harvest (`+10 XP` shards & `+2` small suns). |
| **`[W]` Ice -> `[E]` Fury** | **碎冰狂潮 (Shatter Overdrive)** | `FOLEY_VASE_BREAKING` (`+5.0`, `0.72`) + `FOLEY_IGNITE` (`+4.0`, `0.58`) | Cryo shatter igniting into `+35%` crit-shatter frenzy. |
| **`[Q]` Sun -> `[E]` Fury** | **炽阳沸腾 (Solar Fever)** | `FOLEY_SPAWN_SUN` (`+5.0`, `0.68`) + `FOLEY_COFFEE` (`+2.0`, `0.72`) | Boiling producer timer reset + periodic sun rush. |
| **`[E]` Fury -> `[R]` Cmd** | **战神号令 (Warlord Surge)** | `SOUND_AWOOGA` (`+2.0`, `0.58`) + `FOLEY_CHERRYBOMB` (`+3.0`, `0.52`) | Battle horn + double-damage synchronized Hero Ult punch. |
| **`[Q]` Sun -> `[R]` Cmd** | **加冕恩典 (Ascension Grace)** | `FOLEY_FERTILIZER` (`+2.0`, `0.72`) + `FOLEY_PRIZE` (`+4.0`, `0.62`) | Lush restorative swell (`+100` Command XP & `+40%` 3x3 heal). |
| **`[W]` Ice -> `[R]` Cmd** | **极寒敕令 (Glacial Edict)** | `FOLEY_SHIELD_HIT` (`-4.0`, `0.72`) + `FOLEY_VASE_BREAKING` (`0.0`, `0.76`) | Guillotine impact shattering frozen `<20%` HP targets. |

---

## 5. Hero Command Order Horn & Adaptive Overlord Boss Phase Shift

### 5.1 Hero Command Order (`[R] 统帅令`) & Rank Progression
| Trigger | Primary Layer (`Pitch`, `Gain`) | Secondary / Accent Layer (`Pitch`, `Gain`) | Wall Cooldown | Audio Mix & Anti-Overlap Rule |
| :--- | :--- | :--- | :---: | :--- |
| **Focus Reticle Armed (`1st` `[R]` Tap)** | `SOUND_GRAVEBUTTON` (`+3.0`, `0.68`) | *(None)* | `100 ms` | Crisp mechanical lock-on click before target selection. |
| **Command Order Horn (`2nd` Tap / Double-Tap Auto-Lock)** | `FOLEY_FINAL_FANFARE` (`+3.0`, `0.74`) | `FOLEY_THUMP` (`+2.0`, `0.64`) | `400 ms` | Unmistakably **heroic brass command horn** + `3.0s` Focus Banner turf slam (avoids zombie horn `SOUND_HUGE_WAVE`). |
| **Manual Precision Bonus (`Auto = OFF`, `+35%` DMG)** | *(Add at `+70 ms`)* `FOLEY_CHIME` (`+5.0`, `0.55`) | *(None)* | `400 ms` | High harmonic ping confirming Pro-mode `+35%` held-ult precision strike! |
| **Synchronized Dual-Ult Suppression Rule** | Suppress per-Hero `FOLEY_PRIZE` inside `TriggerHeroUltimate` during `[R]` execution | Allow each Hero's elemental payload SFX (`FIREPEA` / `MAGNETSHROOM` / `THROW`) at `0.55` gain | `250 ms` | Prevents two simultaneous Ults + Command Horn from consuming 6 mixer tracks and clipping. |
| **Hero Rank Up (`Rank II` / `Rank III`)** | `FOLEY_ART_CHALLENGE` (`+4.0` R2 / `+7.0` R3, `0.68`) | `FOLEY_FINAL_FANFARE` (`+4.0`, `0.65`) | `500 ms` | Sovereign crest chime distinguishing post-crown rank promotions. |

### 5.2 Adaptive Overlord Boss (`AdaptiveOverlordBoss`) & Dynamic MO3 Sync
| Boss Event | Primary Layer (`Pitch`, `Gain`) | Secondary / MO3 Music Hook | Wall Cooldown | Tactile Purpose |
| :--- | :--- | :--- | :---: | :--- |
| **Adaptive Bucket Lock (`Kinetic`/`Cryo`/`Blast`/`PierceSpray`)** | `FOLEY_HYDRAULIC_SHORT` (`-2.0` Kin, `+2.0` Cryo, `-4.0` Bls, `0.0` Prc; `0.54`) | `FOLEY_SHIELD_HIT` (`-3.0`, `0.48`) | `900 ms` | Subtle mechanical armor-shift clank when `mBossAdaptResistBucket` activates (`>= 45%` rolling share). |
| **Phase 2 Shift (`<= 66%` HP — `OVERLOAD!`)** | `FOLEY_LOW_GROAN` (`-2.0`, `0.82`) | `FOLEY_HYDRAULIC` (`0.0`, `0.62`) + `FOLEY_REVERSE_EXPLOSION` (`+3.0`, `0.52`) + `SOUND_SIREN` (`-2.0`, `0.42`) | `800 ms` | CC cleanse + adaptive reset + `2` escorts arrival alert. |
| **Phase 3 Shift (`<= 33%` HP — `APOCALYPSE!`)** | `FOLEY_GARGANTUDEATH` (`-3.0`, `0.78`) | `SOUND_BOSSEXPLOSION` (`-2.0`, `0.62`) + `FOLEY_BOSS_BOULDER_ATTACK` (`+1.0`, `0.58`) | `1000 ms` | **MO3 Music Hook**: Set `Music::mBurstOverride = 1` (or call `Music::StartBurst()`) while Phase 3 Boss is alive so `mainmusic.mo3` drums/hi-hats surge automatically! |
| **Phase 3 Enrage Pulse (`600 cs` stall check)** | `FOLEY_THUNDER` (`-3.0`, `0.58`) | `FOLEY_LOW_GROAN` (`+1.0`, `0.62`) | `2000 ms` | Threatening sky-rumble reminding player to finish the Overlord. |

### Appendix — Companion M6 Mutant Telegraphs (Fast Reference)
- **`BerserkFlagBearer` Rally Pulse (`450 cs`)**: `SOUND_AWOOGA` (`-2.0`, `0.42`, `wallCooldown = 1200 ms`) + `FOLEY_SHIELD_HIT` (`+2.0`, `0.45`). **Squad Rout (`CleanupFlagSquad`)**: `FOLEY_NEWSPAPER_RIP` (`+1.0`, `0.65`) + `FOLEY_VASE_BREAKING` (`+3.0`, `0.52`, `wallCooldown = 250 ms`).
- **`MechaSummonerLord` Deploy (`mMutantActionTimer == 0`)**: `FOLEY_HYDRAULIC_SHORT` (`+1.0`, `0.65`) + `FOLEY_IMP` (`+2.0`, `0.58`, `wallCooldown = 400 ms`). **3-Hit Spike Hit**: `FOLEY_SHOVEL` (`-3.0`, `0.72`, `wallCooldown = 180 ms`).
