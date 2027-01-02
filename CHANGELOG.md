# Wurli changelog

## Unreleased

- 2027-01-02: Use [integer strikes](reports/2027-01-01-integer-strikes.md) from `1a998e0` for normal builds. Eight fresh mixed-velocity notes no longer repeated audio in timed emu-xy. The eight-track peak barely changed.
- 2027-01-02: Record the [OP-XY hardware sweep](reports/2027-01-02-hardware/report.md) for `1a998e0`. The highest single-voice mean (4.019%) and peak (8.339%) exceeded the SDK's 3.5% recommendation. The separate two-voice Wurli mix averaged 4.602% and peaked at 34.684%. Neither benchmark tests project playback on the device.
- 2027-01-02: Replay eight Wurli tracks in timed emu-xy. All 512 attacks played without a missed deadline. The [Play and Diagnostic peaks](WORKLOG.md#eight-wurli-tracks-in-timed-emu-xy) still exceeded the [70% target](OPTIMIZATION_ROADMAP.md#sustained-playback-targets).
- 2027-01-02: [Build with upstream Open-XY](README.md#build) for per-note velocity. The illustrated keys stay at rest without optional [held-key feedback](https://github.com/etcetc000/open-xy/pull/1037). No engine change.
- 2027-01-02: Publish the [eight-track timing reports and logs](reports/2027-01-02-wurli-deep/README.md) and [rejected approaches](reports/2027-01-02-wurli-deep/DEAD-ENDS.md). All four trials shifted audio playback. No engine or firmware change.
- 2027-01-02: Document the [strike experiments](README.md#branches-and-sound-references) and why none of the [overlapping-note trials](OPTIMIZATION_ROADMAP.md#overlapping-notes) qualified.
- Document [OP-XY sequencer dropouts and stock engine comparisons](reports/2027-01-01-wurli-7255b13/playback.md). Some patterns missed deadlines even with Speaker at zero.
- Use `main` for new builds. The branch switch preserves the sound of `perf/wurli-fixed-strike` at `979efe2`. [Earlier versions](README.md#branches-and-sound-references) remain available.
- Reduce work on simultaneous strikes and ringing chords without changing the rendered samples, voice limit or releases. The eight-track stress replay no longer repeated its opening chord in emu-xy. The [OP-XY hardware sweep](reports/2027-01-01-wurli-7255b13/report.md) measures one voice. Eight-track timing on the device remains unverified.
- Reuse matching attacks to reduce crackles on repeated sequencer chords. Low notes and changes to Vel Sens also need less work in the tested patterns. The first chord with new settings can still crackle.
- Fix Hammer, Attack and Stretch at 50. Their Shift positions are inactive. Older sounds that changed these controls now use the centered sound.
- Keep Vel Sens adjustable in Auto and precompute the touch curve for all 101 settings and 127 velocities. Fixed strikes still bypass Vel Sens.

## Experimental branch only: `perf/wurli-strike-grid`

- Reduce the peak cost of fresh strikes at noncentral Vel Sens. Eight cold notes still repeat audio in emu-xy. On a clean pattern, one chord reached Wurli 64 frames earlier. [Results and limits](reports/2027-01-01-strike-grid.md). Not a release.

## 2026-12-30

- Precompute the hammer noise and normal keyboard strikes to reduce CPU spikes on chords. Retain all eight voices and the full velocity range.
- Use the trio SDK for strike velocity and animated keys. The sound, controls, presets and artwork are unchanged.

## 2026-12-29

- Press any encoder for Bark, Bell, Noise and Decay. Hold Shift on either page for touch, voicing and reed adjustments.
- Turn Decay right for a longer ring. Curve is now Sensitivity (Vel Sens). Turn it right for a louder strike in Auto. Fixed velocities bypass it.
- The default sound and matching factory presets use Decay 100 and Sensitivity 50 for the original response. Set Decay to 100 on four-control native saves. For [earlier 16-control saves](README.md#presets-and-compatibility), subtract each old Decay and Curve value from 100. The `sensitivity` ID replaces `curve`.
- Optimized pitch bends and sustained notes without shortening the decay. The engine skips overtones only at exactly zero amplitude. Host comparisons matched the previous audio sample for sample across all 127 velocities.
- Added Dry, Tremolo and Cabinet to the native preset browser with Velocity set to Auto.
- Replaced the reed outlines with a 64-key Wurlitzer 200A. A silver panel above the keys holds four knobs and two front-facing speaker grilles, leaving the rolled hood clear. The local native SDK shows which keys you hold. This display change does not affect the sound.
- The SDK now adds +6 dB to native output after rendering. Engine output gain stays at unity, and the workbench preview is unchanged.

## 2026-12-12

- Hard strikes no longer overflow the pickup and filter calculations. The speaker filters stay active at zero mix, so raising Speaker during a held note uses the current sound.
- The native default and preview both start with Velocity at Auto (`0`). A fixed strike stays constant until the next note. [Dry, Tremolo and Cabinet](README.md) remain workbench-only presets.
