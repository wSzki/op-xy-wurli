# Wurli worklog

## 2026-12-30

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
