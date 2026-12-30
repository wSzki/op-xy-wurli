# Wurli worklog

## 2026-12-30

### Fixed strike controls

Keep the saved positions of Vel Sens, Balance, Age, Drag and Pickup. Ignore
the former Hammer, Attack and Stretch words, including locks. An absent
control reads as zero, which is not the old midpoint. The reference therefore
uses 50 for those three controls even when testing old project values.

Use the full strike table at velocity 127 regardless of Vel Sens: the
correction contains the factor `1 - v`, which is zero at full velocity.
For other native settings, precompute the adjusted velocity and the logarithm
of the response before the per-reed exponent. Keep the exact gain interpolation
and use the continuous calculation between steps. This does not change the
voice budget or guarantee glitch-free playback on hardware.

Compared with `51959be` at the three midpoints, 62,010 host strikes
matched byte for byte (67,254,016 Q31 frames), including a second pass
with old control words. The comparison covers all 101 Vel Sens settings
at all 127 input velocities. Both SDK builds passed the machine tests.

For the native comparison, both trio builds used Open-XY staging `9e0e340e`
with trio `b47c8b6d`, profiling off. The new build used 102,172 more
initialized bytes and the same BSS. In 17 paired emu-xy scenarios, the
three-note Hammer edit went from 16 of 16 attacks with repeated audio to
none. The mixed-velocity test at raised sensitivity improved from 8 to 4
of 16. The wide chord reaching MIDI 25 regressed from none to 4 of 16
(six repeated frames each). Both builds had jumps in that case.
Splitting eight notes 4+4 or 3+3+1+1 still affected 4 or 12 of 12 attacks,
respectively. The 86-note and 640-note USB runs had no detected repeats.
These counts flag repeated samples 64 frames apart, not a listening test
or a hardware deadline measurement.

### Wurli attack cost and sound parity

The original Play build repeated audio at five chord attacks in an empty
project. The audio core reached full load. The isolated notes, rapid run
and overlapping releases did not reproduce the reported solo dropout.
The chord result does not rule out a separate problem with single notes.

For MIDI 33–96, store the excitation at all 127 strike velocities. Match the
initial pitch word exactly. The OP-XY 1.2.1 words differ from rounded equal
temperament (A4: 42,852,280 vs 42,852,281). Keep the original calculation for
other words, noncentral Hammer, Stretch or Attack Time, and noncentral
Sensitivity in Auto. A fixed velocity still bypasses Sensitivity. Precompute
the seeded noise filter per reed, not its velocity-dependent gain, fade or
decay. Do not replace the oscillators or quantize bends. This adds 494,848
bytes of constant data and reduces each of eight voices from 160 to 140 bytes.

**Host comparison.** Against `b59e351`, `tools/compare_pcm.cpp` matched all
58,171,456 Q31 samples from 49,183 strikes byte for byte. This covers Auto
and fixed velocity, native and off-grid starts, controls, bends and retriggers.
The first 8,192 aligned stereo frames of each of four isolated strikes also
matched in the emulator. Whole emulator recordings are not sample-aligned:
boot and MIDI scheduling can shift block boundaries.

Compile `tools/bench.cpp` like the PCM comparison in the README, once per
engine. Run each binary without arguments. These are arm64 host medians
over 11 batches of 256 notes with stock pitches and default controls.

| Operation | Original | Optimized |
| --- | ---: | ---: |
| Strike setup alone | 102.4 ns | 45.4 ns |
| First 64 frames, including setup | 2,348.6 ns | 2,017.7 ns |
| Attack, blocks 1–9, per block | 2,106.0 ns | 1,817.1 ns |
| Sustain, blocks 96–104, per block | 1,529.1 ns | 1,532.2 ns |

Sustain cost did not materially change. The SDK estimated 22,900 vs 22,300
instructions per voice block on a quiet host, above its 15,000 target.
The estimator averages 400 blocks at the off-grid A4 word. It measures
neither the cached attack spike nor device cycles.

**Timed emu-xy replay.** OP-XY 1.2.1, Wurli Auto, OneZeroOne `9220341`,
Chance `1ed7637`, trio SDK `d519cf44` integrated with staging `b9f31d2a`.
Use identical private cards and layout, CPU tier `timed`, 50 ns fine quantum,
USB host, stereo 44.1 kHz 32-bit WAV and 2 ms performance sampling. Verify
the chooser selected Wurli, audio is present and all inputs were applied.
Use the stated guest limit, not the shorter recording duration.

| Scenario | Inputs | Peak audio core | Repeated blocks | Largest sample step (% full scale) |
| --- | ---: | ---: | ---: | ---: |
| 86 strikes, original | 181 | 100% | 5 | 65.08% |
| 86 strikes, optimized | 181 | 83.88% | 0 | 4.86% |
| 86 strikes, optimized with counters | 181 | 84.99% | 0 | 4.86% |
| 640 strikes, optimized, up to eight notes at once | 1,289 | 90.92% | 0 | 10.56% |

Run each scenario from boot on a separate disposable card. The first
nine inputs select the synth in this trio layout. Adjust them if the
machine order differs. Use NumPy for the analyzer.

```sh
emu-xy run board34.toml --scenario tests/strikes.txt --out strikes
emu-xy run board44.toml --scenario tests/stress.txt --out stress
python tools/check_audio.py --selftest
python tools/check_audio.py strikes/audio.wav tests/strikes.txt 34
python tools/check_audio.py stress/audio.wav tests/stress.txt 44
```

Compare `all` in both reports. The named time windows describe only the
34-second scenario. A repeat means at least 64 nonzero-content stereo frames
copied at a lag of 64, including note edges. A large sample step alone does
not prove a dropout. The optimized runs had no rail hits or detected held-note
silence. Peak load is the maximum audio-core reading after 16 s, not a
per-block deadline guarantee.

**Hardware pending.** No OP-XY was available. Check late blocks and glitches
with the profiling build and `sdk.py profile late --watch 300` during normal
playing. Test isolated attacks separately from dense chords. Do not treat
the emulator results as hardware qualification.

### SDK and display

The replay above used the staging revision available at capture time.
For the publication check, use trio `d519cf44` plus upstream staging
`0975c953` (combined tree `e88bc233`). Compare the resulting Play image
with the replayed build before reusing its measurements.

Use the same SDK revision in CI and local builds. The typed display reads
held pitches from native synth screens. Hosts without pitch data leave the
keys at rest. Keep the 16 control positions, defaults and presets unchanged.

## 2026-12-29

Keep the original four control positions. Start Bark, Bell, Noise and Age
at zero. Set Decay to 100 for the original ring with no extra damping.
Turn right for a longer ring. Center the other Shift controls at 50
(`0x40000000`). Rename Curve to Sensitivity (Vel Sens) in the same slot.
Turn right for a louder strike in Auto. Fixed velocities bypass Sensitivity.

Use the matching factory presets. Four-control native saves store zero in
slot 8, now the shortest ring. Set Decay to 100 by hand on those saves.
For earlier 16-control saves, subtract each old Decay and Curve value
from 100. Use `sensitivity` instead of `curve` in patch JSON.

Capture the strike controls at the first nonzero pitch. Apply Bark and
Decay per block so automation can change a ringing note without restarting
the reed.

Keep the original eight voices and all five reed modes. Split pickup and
speaker differences into whole units and a nonnegative fraction, preserving
the full product and its rounding. Compute the 1–10 Hz tremolo increment
as an integer quotient with the same round-to-nearest boundaries.

Use the DSP's signed wide multiply for pitch, restoring bit 31 separately.
The fundamental has a unity ratio. Advance silent overtones by pitch run
so all five phases still track bends. A block uses the sustain loop only
after both the ramp and noise have ended. Keep the final Q31 ramp multiply:
the maximum positive Q31 word is not exactly one.

The pitch, silent-mode and sustain changes each matched the preceding
engine on 18,337,792 host samples. When all four upper envelopes are
exactly zero after the attack, specialize the same loop for the fundamental.
That trial matched 41,734,144 host samples across all strike velocities,
including fixed and Auto settings. Keep strike math per note and recompute
pitch increments at block entry. Device timing and playback remain unverified.

Recovered the December 12 working tree from the private `active.tar.zst`
archive and verified its files against `active.sha256`. The Git commit alone
does not contain these changes. Kept the engine and generated tables intact.
Use the sibling Open-XY SDK with the note hook and a separate emulator profile
so that saved Volume values do not override incoming velocity.

Set `resources.outputGainDb` to +6 dB for native output after rendering.
The engine keeps unity output gain. The workbench preview skips the boost.

Replaced the reed display with an original isometric Wurli illustration.
Set the four knobs in a row between the front-facing speaker grilles on
the tilted silver panel above the keys, leaving the rolled hood clear.
The local native SDK supplies a held-note mask for the keyboard. Without
that mask, the display leaves all keys at rest. The display change leaves
audio processing and routing unchanged.

## 2026-12-12

All 105 checks against the wide arithmetic reference passed. The ordinary patches matched the previous output bit for bit across 638,976 samples. The dry-to-wet test matched the continuously wet speaker path.

The sibling `open-xy` SDK passed `test`, `preview` and `compile` for Wurli. The private build with profiling off allocated 204,576 bytes and matched an independent rebuild. The package reports velocity support. The host cost estimate flagged heavy patches. Hardware CPU and guest playback remain unverified.
