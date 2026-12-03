# Late Reactz Vocal Chain — v2

All-in-one vocal chain for macOS (VST3 + AU). **v2 is a quality and usability
revision of v1.** The user could barely hear the compressor or the air in v1,
so v2 rebuilds both so they are clearly audible *and* visible, and gives the
plugin the same sleek dark UI as the AutoTune v2.

Chain order (unchanged): high-pass → EQ (warmth / mud / presence) → de-esser →
Warm Glow saturation → compressor with parallel mix → air shelf → output.

## v2 changelog — what changed and why comp/air are now audible

### 1. Compressor: rebuilt to be felt and seen (the main fix)
- **True gain reduction.** v1's "Squeeze" meter compared pre/post RMS, which
  barely moved and told you nothing. v2 has a custom soft-knee compressor
  gain computer (JUCE `dsp::Compressor` is gone — hard knee, no GR readout)
  and `gainReductionDb` now carries the compressor's actual gain reduction,
  so the meter moves in real time.
- **Soft knee.** New parameter `compKnee` (0–10 dB, default 6 dB): the
  squeeze eases in as the voice crosses the threshold instead of slamming on.
- **Wider threshold.** Range is now −50 to 0 dB (was −40 to 0), default −20 dB
  (was −18 dB). A normal vocal now actually crosses the threshold.
- **Auto-makeup.** New parameter `compAutoMakeup` (bool, default OFF so v1
  sessions sound identical; ON in all new presets): a slow follower tracks
  the smoothed gain reduction and adds it back as makeup, so the vocal does
  not get quieter as you compress more.
- **Stereo-linked.** One detector and one gain for both channels (v1's JUCE
  compressor worked per channel).
- **Presets retuned** so a normal vocal hits **3–6 dB of true GR** on Clean &
  Natural / Warm & Smooth, and more on Punchy Rap. Parallel Blend is now
  70–90% in presets (was 70–100%) so punch is preserved.

### 2. Air: rebuilt to be heard
- v1 was a high shelf **fixed at 12 kHz**, 0–10 dB, default 2 dB — almost
  nothing lives up there on most vocals, speakers or phones.
- v2 adds `airFreq` (**8–16 kHz, default 10 kHz**) and widens Air to
  **0–12 dB**. +6 dB at 10 kHz is clearly audible shine without harshness.
- Presets: Bright & Airy is now obviously brighter than Clean & Natural
  (Air 7 dB at 11 kHz vs 3 dB at 10 kHz); Warm & Smooth keeps Air low (1 dB).

### 3. Fine tuning / CPU / cleanliness
- `updateFilters()` was called on **every** processBlock in v1 — v2 caches
  the filter parameters and rebuilds coefficients only when a knob changed.
- `dryBuffer` / `sibBuffer` were re-sized every block in v1 — v2 pre-sizes
  them in `prepareToPlay` and only grows them if a larger block arrives
  (no audio-thread allocations in steady state).
- De-esser: softer gain law (exponent 0.5, was 0.7), 30 ms release (was
  50 ms), and the reduction gain itself is smoothed, so it no longer pumps.
  Same parameter IDs and ranges.
- Warm Glow drive softened to `1 + sat * 3.2` (was `* 5`), so loud vocals do
  not harden after the compressor.
- Output now soft-clips above 0.95 (C1-continuous, bounded at 1.0) instead of
  hard-clipping.

### 4. UI — matching the approved v2 mockup
- Dark matte charcoal, rounded cards, teal/amber accents, sections 1–6 in the
  same order as v1.
- Top bar: 5 preset buttons, global **Bypass**, **A/B** compare, and an
  **Auto Makeup** toggle.
- **Per-section bypass** (small BYP button on every card) — hear exactly what
  the compressor or the air is doing.
- **Prominent vertical gain-reduction meter** inside the compressor card,
  with a live dB readout, plus the bottom Input / Output / GR meters.
- New knobs: **Knee** in the compressor card, **Air Freq** in the air card.
- No Simple / Advanced toggle — the mockup did not need one.

## New parameters (v2 only — all v1 IDs unchanged and in the same order)
| ID | Range | Default | Notes |
|---|---|---|---|
| `compKnee` | 0–10 dB | 6 dB | Soft knee width |
| `airFreq` | 8000–16000 Hz | 10000 Hz | Air shelf frequency |
| `compAutoMakeup` | on/off | OFF (ON in presets) | Auto makeup gain |

v1 parameter IDs (`hpf, warmth, mud, presence, deEssAmount, deEssFreq,
saturation, compThreshold, compRatio, compAttack, compRelease, compMix,
compMakeup, air, output`) are unchanged, so v1 sessions still load. Only the
threshold range (−50..0), air range (0..12 dB) and the threshold/mix defaults
were widened/retuned.

## Presets (v2)
Starting Point, Clean and Natural, Warm and Smooth, Bright and Airy,
Punchy Rap — same five names, retuned for audible compression and air (see
`applyPreset` in `PluginProcessor.cpp`).

## How to test v2 (A/B vs v1)
Same vocal take, same preset, in Reaper or GarageBand:
1. **Compressor — see it:** load Clean & Natural, sing/speak a normal vocal.
   The GR meter in the compressor card should move and show roughly
   **3–6 dB** on loud phrases. In v1 it barely moved.
2. **Compressor — hear it:** turn Threshold down until the GR meter shows
   3–6 dB. The vocal level should even out (quiet words up, loud words
   controlled) without getting quieter overall (Auto Makeup is on in the
   preset). Bypass section 5 with its BYP button to hear the difference.
3. **Air — hear it:** turn Air to 6 dB at 10 kHz. The vocal should clearly
   gain shine/openness. Try Air Freq at 8 kHz vs 14 kHz — the shine should
   move. Bypass section 6 to compare. In v1, Air at 2 dB / 12 kHz was
   almost inaudible.
4. **Bright vs Clean:** switch between Bright & Airy and Clean & Natural —
   the difference should now be obvious.
5. **Loud phrase:** sing the loudest part. The output should stay clean
   (soft-clip), not harden or distort.

## Build
- JUCE 8.0.8, C++17, macOS only, AU + VST3, bundle `com.latereactz.vocalchain`.
- macOS build runs in GitHub Actions (`.github/workflows/build.yml`).
- Linux VST3 compile check only proves it builds and loads; macOS AU/VST3
  needs the Actions run.
