# Wurli worklog

## 2026-12-29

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
