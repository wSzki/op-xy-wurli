# Strike grid: six cold notes met the deadline, eight did not

**`perf/wurli-strike-grid` is experimental, not a release.** Keep `7255b13` as the reference.
Eight cold notes still repeated audio. Separately, the normal build diverged from the reference on a clean pattern.
These emulator results do not explain the [hardware dropouts](2027-01-01-wurli-7255b13/playback.md).

## What changed

The grid combines a dwell polynomial, a pitch mask for the fundamental filter, stored mode frequencies and a reduced velocity-scale calculation.
The [generator](../README.md#regenerate-the-tables) checks 820,928 combinations: MIDI 33–96, 101 native Vel Sens settings and velocities 1–127.
It rejects a third filter result per touch, a clamped dwell or a nonzero fifth initial envelope.
Only verified inputs use that zero. All five oscillators remain. Off-grid strikes retain the full mode calculation and the new dwell polynomial.

The Wurli-only profile grew from 949,332 to 1,160,032 linked bytes. The render stack frame grew from 128 to 136 bytes.
The measurements cover the combined change, not each part separately.

## Timed emu-xy playback

Reference: Wurli `7255b13`, Open-XY staging `85c637cb` plus integration `759bd90a`, OP-XY 1.2.1, Wurli only.
Initially each case ran once from a fresh boot against a matching reference run.
Three additional cold-boot pairs for each mixed chord reproduced the same peaks and repeat counts.
The build order was reference/grid, grid/reference, reference/grid. These are deterministic replays, not independent hardware measurements.
At 120 BPM, play four 16-step loops from guest seconds 50 to 58.
Each cell gives **worst playback block in guest cycles / repeat-skip pairs**. The deadline is **580,498 cycles per 64 frames**.

| Profile case | Reference | Grid |
|---|---:|---:|
| Five together, Vel Sens 95 | 630,406 / 1 | 453,088 / 0 |
| Alternating six, 95 | 731,494 / 2 | 519,139 / 0 |
| Five together, 50 | 277,489 / 0 | 275,828 / 0 |
| Cold mixed six | 733,236 / 1 | 518,151 / 0 |
| Cold mixed eight | 935,265 / 1 | 653,500 / 1 |
| Warm mixed six | 287,253 / 0 | 285,137 / 0 |
| Warm mixed eight | 303,585 / 0 | 299,889 / 0 |
| Eight tracks with tails | 511,411 / 0 | 507,338 / 0 |
| Held-out irregular pattern | 302,308 / 0 | 299,830 / 0 |

The cold six-note test lost its 19-frame copy. Eight still copied 23 frames at lag 64, down from 24, with a jump.
All 32 eight-note starts reached pitch without governor cuts. The worst block exceeded the deadline by 73,002 cycles.

## Reproduce the cold mixed chords

Use separate blank patterns on track 1, Wurli Default, Velocity Auto. Each pair is MIDI note/velocity in **entry order**.

- Six: `54/27 58/114 61/72 65/42 68/85 72/118`
- Eight: `54/75 58/105 61/71 65/120 68/90 72/95 74/62 76/112`

1. Leave Vel Sens at 50. Hold step 1 and send each note on and off via emulated USB MIDI.
2. Release step 1 and exit programming. **Only now set Vel Sens to 95** (word `2040109465`).
3. Start playback. Both builds activated the first chord from highest to lowest in one block, reversing entry order.

The first six or eight strikes missed both caches. The next three loops restored 18 or 24 attacks.
For the warm control, set 95 **before** entry. Audition then warms every attack and hides the first-chord failure.

## Sound and timing limits

SDK tests with `--no-cpu` and fresh-source rebuilds passed. On the host, all 16 selected note-on words matched across the grid.
The sound traces and both recorded histories (11,586 calls each) also matched.
[PCM comparisons](../README.md#compare-host-audio) matched byte for byte: 69,813,248 Q31 frames each with current and legacy words, plus 117,440,512 chord samples.
These checks do not establish Blackfin parity.

On the clean five-note control, the first pitched call moved from Play +1.62 ms to +9.94 ms in the profile builds.
After alignment to the first nonzero frame, all 352,297 shared profile frames matched.
**With profiling off, 137,448 of 351,793 shared frames differed**, starting at frame 88,191 on loop two.
Delaying Play by 6, 12 or 18 ms reproduced the same 137,448 differing frames. Neither image repeated audio here.

A passive emu-xy trace on each normal image located the shift **before Wurli rendered the chord**.
The five note starts arrived at relative blocks `0, 1379, 2757, 4135` on the reference and
`0, 1378, 2757, 4135` on the grid. That puts loop two 64 frames (1.45 ms) earlier on the grid.
The other loops began at the same relative block. Existing tails continued across the shifted boundary.

Both traces covered 5,581 complete blocks, with no rejected calls. Enabling observation left each
run's audio, inputs, screens and guest counters unchanged. Pairing the 20 starts by order and
matching render calls by owner and age gave **34,514 common 64-frame calls**. Controls, pitch,
velocity, phase, engine audio and post-fade audio matched exactly on those calls.
The comparison excludes 2 reference and 55 grid calls outside the common note histories.
This explains the offset, not why the upstream schedule changed, and does not prove identical playback.

The full historical suite and hardware qualification remain open. Before merging, compare the
same cold patterns on the OP-XY and check both the deadline counters and the recorded audio.
