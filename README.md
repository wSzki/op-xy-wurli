# Wurli

![Wurli in emu-xy, with four knobs on a silver panel above the keys](assets/wurli.png)

A Wurlitzer 200A electric piano for the OP-XY, based on [openwurli](https://github.com/hal0zer0/openwurli).
Play softly for a rounded attack. Dig in for more bite and bark.
Each note in a chord responds to its own velocity.

Use `main` for normal builds. It now includes the [integer strike calculation](#strike-experiments).
Tag [`v1.0.0`](https://github.com/wSzki/op-xy-wurli/tree/v1.0.0) identifies the
[source measured on the OP-XY](#hardware-measurements), not the later merge into `main`.

Illustration inspired by: [Slow Magic’s Roads](https://github.com/slowmagic222/slowp1/tree/claude/project-thread-m52igw/roads).

## Controls

Press any encoder to switch pages. Hold **Shift** for the extra controls below.
The OP-XY shares eight Wurli voices across tracks.

| Page | Encoder | Control | Default | Turn clockwise |
|---|---|---|---|---|
| 1 | 1 | Velocity | Auto | Set a fixed strike from 1 (soft) to 127 (hard). |
| 1 | 2 | Depth | 50% | Deepen the tremolo. |
| 1 | 3 | Rate | 5.6 Hz | Speed up the tremolo from 1 to 10 Hz. |
| 1 | 4 | Speaker | 0 | Blend in more of the speaker sound. |
| 2 | 1 | Bark | 0 | Drive the pickup harder for a grittier tone. |
| 2 | 2 | Bell | 0 | Add a bell-like chime to the strike. |
| 2 | 3 | Noise | 0 | Bring out the hammer noise. |
| 2 | 4 | Decay | 100 | Let the reed ring longer. At 100 it rings naturally. |
| Shift + 1 | 1 | Sensitivity (Vel Sens) | 50 | Get a harder strike with the same touch. Auto only. |
| Shift + 1 | 4 | Balance | 50 | Shift emphasis from lower to higher keys. |
| Shift + 2 | 1 | Age | 0 | Increase tuning differences between keys. |
| Shift + 2 | 3 | Drag | 50 | Make the fundamental fade faster, especially on hard strikes. |
| Shift + 2 | 4 | Pickup | 50 | Brighten the tone by bringing out upper harmonics. |

**Hammer, Attack and Stretch are fixed at 50.** Their Shift positions are blank.
Soft notes still take longer to speak than hard notes. To change how the keys respond,
leave Velocity on Auto and turn Shift + encoder 1 on page 1. Vel Sens ranges from 0 to 100.

**Modulation:** Pages 1 and 2 accept LFOs. Velocity, Bell and Noise take effect at the next strike.
Shift controls also apply at the next strike and accept step locks, but not LFOs or slides.

Use the track envelope for release and track volume for loudness.

## Presets and compatibility

**Default, Dry, Tremolo and Cabinet** all use Auto. At Vel Sens 50, Auto follows incoming velocity unchanged.

- **OP-XY projects and presets:** Wurli ignores saved Hammer, Attack and Stretch values and their step locks. If you used values other than 50, the sound changes. The other controls keep their positions.
- **Workbench patches with Hammer, Attack and Stretch:** Edit a copy of the JSON before importing. Remove `hammer`, `attack` and `stretch` from `parameters`. Set entries 9, 10 and 13 of `parametersQ31` to `0` (count from zero). Keep all 16 entries.
- **Four-control projects:** Set Decay to 100 and reselect engine LFO destinations.
- **Four-control workbench patches:** Copy the four values into a fresh default patch.
- **Earlier 16-control patches:** Set Decay to `100 − old Decay` and Vel Sens to `100 − old Curve`. In workbench JSON, rename `curve` to `sensitivity`.
- **Projects with Volume on encoder 1:** Turn it fully left to restore Auto.

## How strikes work

Wurli stores the initial reed response for 127 velocities at 67 exact OP-XY pitches (MIDI 25, 29, 32 and 33–96).
It uses that response for fixed strikes and for Auto at Vel Sens 50 or maximum strike velocity.
At other sensitivities it looks up the touch curve for each native setting and velocity, then applies the reed’s own response.
It calculates intermediate sensitivity values directly and never rounds a pitch or adjusted velocity to fit a table.
Wurli remembers 16 calculated strikes and the first 64-frame block of 16 recent notes.
It reuses a block only if the full pitch sequence, controls, touch and starting tremolo phase match.
The next block responds to bends and live controls as usual. This does not shorten releases or limit polyphony.

Wurli uses integer arithmetic for parts of the strike calculation
at exact native pitches from MIDI 33 to 96 and all 101 Vel Sens settings.
It still calculates off-grid strikes without rounding the inputs.

Voices share a tremolo gain curve only when phase, rate, depth and start offset
match. Each voice keeps its own phase and speaker history, even at dry mix.
All five modes decay naturally. The [−90 dB experiment](WORKLOG.md#expression-and-quiet-tails)
did not improve eight-track playback and is not enabled.

## Hardware measurements

The [catalog sweep](reports/2027-01-02-hardware/report.md) measured one voice
on an OP-XY running the Trio diagnostic build of OS 1.2.1. The highest mean
was **4.019%** of the block budget (Speaker 12.5%). The highest single block
was **8.339%** (Bark 75%). Both exceed the SDK’s 3.5% recommendation.
See the [catalog CPU record](reports/2027-01-02-hardware/catalog-cpu.json).

A separate mix test with Wurli alone and two voices peaked at **34.684%**.
The cause is unknown. This spike is not part of the catalog sweep.

Both tests were synthetic. Neither tested project playback or established
audio stack headroom. On an [earlier build](reports/2027-01-01-wurli-7255b13/playback.md),
one three-track pattern played cleanly and another missed deadlines.
Those dropouts remain unresolved. See the [optimization roadmap](OPTIMIZATION_ROADMAP.md).

## Build

Use the upstream Open-XY `staging` revision below. Wurli requests SDK `^2.1`
and opts in to [per-note velocity](https://github.com/etcetc000/open-xy/blob/6a4e0a326cbdacf9df1a6829e31a14f5d5b7565c/docs/machines/synth.md#lifecycle)
with `experimental: ["synthVelocity"]`. No fork is needed for Auto.

The illustrated keys stay at rest on this revision and in the browser.
Native builds with [Open-XY #1037](https://github.com/etcetc000/open-xy/pull/1037)
can show which keys are held. This optional display feature does not affect sound.

With the [build tools](https://github.com/etcetc000/open-xy/blob/6a4e0a326cbdacf9df1a6829e31a14f5d5b7565c/docs/toolchain.md) installed, run from the Wurli repository root:

```sh
git clone --branch staging https://github.com/etcetc000/open-xy.git ../open-xy
git -C ../open-xy checkout --detach 6a4e0a326cbdacf9df1a6829e31a14f5d5b7565c
python -B -m unittest discover -s tests -p 'test_*.py' -v
python ../open-xy/sdk.py test --machine . --cxx clang++ --host-cxx g++
python ../open-xy/sdk.py toolchain fetch
python ../open-xy/sdk.py compile --machine . --out ../build/module
```

The diagnostic build used Wurli `v1.0.0` (`1a998e0`) and the pinned SDK above
with held pitches (#1037) and [live mute](https://github.com/etcetc000/open-xy/pull/1059).
Earlier reports describe their own builds.

## Regenerate the tables

Normal builds use the checked-in headers. To regenerate all three from scratch, run these commands
from the repository root. Generate `strike_tables.h` before `factors.h`. Neither generator needs an existing `factors.h`.

```sh
(
  set -e
  SDK=../open-xy
  tmp=$(mktemp -d)
  python3 tools/gen_tables.py
  c++ -std=c++17 -ffp-contract=off -I. -I"$SDK/sdk/include" tools/gen_strikes.cpp -o "$tmp/gen_strikes"
  "$tmp/gen_strikes" > "$tmp/strike_tables.h"
  mv "$tmp/strike_tables.h" strike_tables.h
  c++ -std=c++17 -ffp-contract=off -I. -I"$SDK/sdk/include" tools/gen_factors.cpp -o "$tmp/gen_factors"
  "$tmp/gen_factors" > "$tmp/factors.h"
  mv "$tmp/factors.h" factors.h
)
```

## Branches and sound references

On 2027-01-01, `main` replaced `master` as the default branch. We started
`main` at `979efe2` on `perf/wurli-fixed-strike`. The move itself did not
change the sound.

| Branch | Commit at migration | Purpose |
|---|---|---|
| `main` | `979efe2` | Default branch. Later adopted integer strikes from `perf/wurli-integer-strikes`. |
| `perf/wurli-fixed-strike` | `979efe2` | Source of `main`. Reuses matching attacks and tremolo curves. Keeps natural harmonic tails. |
| `perf/bit-exact` | `51959be` | Earlier optimization branch. Precomputes reed strikes and filtered hammer noise. |
| `master` | `51959be` | Former default. Same code as `perf/bit-exact`, not the original engine. |

### Strike experiments

These historical emu-xy reports predate the merge. Their test starts eight
mixed-velocity notes together **on one track**, with no saved strikes to reuse.
The reference (`7255b13`) needed 935,265 cycles for its worst 64-frame block.
The emulator deadline was 580,498 cycles.

| Experimental branch | Test report | Peak cycles | Audio repeats |
|---|---|---:|---:|
| [`perf/wurli-strike-grid`](https://github.com/wSzki/op-xy-wurli/tree/perf/wurli-strike-grid) | [6c5d73a](https://github.com/wSzki/op-xy-wurli/blob/6c5d73a7f556692f08c1cf092c100836dbc2a339/reports/2027-01-01-strike-grid.md) | 653,500 | 1 |
| [`perf/wurli-integer-strikes`](https://github.com/wSzki/op-xy-wurli/tree/perf/wurli-integer-strikes) | [912c06c](https://github.com/wSzki/op-xy-wurli/blob/912c06cdc34b568ea2a0ef710d0f9549ba34767d/reports/2027-01-01-integer-strikes.md) | 414,867 | 0 |

The integer engine cut the cold peak by 55.6% versus the reference.
With eight tracks starting together over long releases, the peak fell only 0.3%.
None of the [first five trials](OPTIMIZATION_ROADMAP.md#overlapping-notes)
improved that workload without a regression.

The [follow-up study](reports/2027-01-02-wurli-deep/README.md) tested four more
changes on the historical emulator build. All four matched the reference
samples on identical host inputs. All four shifted the first sound after
Play and changed the recorded audio. We kept none of them.
See [what failed and why](reports/2027-01-02-wurli-deep/DEAD-ENDS.md).

### Archive tags

Use the archive tags below for repeatable comparisons. Keep them at these commits even if the branches move.

| Tag | Commit | What to compare |
|---|---|---|
| `archive/original` | [586557e](https://github.com/wSzki/op-xy-wurli/commit/586557e6d1946ccff9531ce97106d5f9a0d21966) | Four-control voicing before the performance work. The older tag `archive/four-controls-586557e6` points here too. |
| `archive/expressive` | [b59e351](https://github.com/wSzki/op-xy-wurli/commit/b59e3515fb5dce33c5534b4e7db76768728090ee) | Sixteen controls and strike velocity, before strike precomputation. |
| `archive/first-optimized` | [51959be](https://github.com/wSzki/op-xy-wurli/commit/51959be74dd3be44b6c256c6bb7f3eeca07a5d23) | Former default with adjustable Hammer, Attack and Stretch. |

### Listen against the four-control version

From a full clone on `main`, open the original in a separate directory:

```sh
git fetch origin --tags
git worktree add --detach ../wurli-original archive/original
```

1. Start each version from its own Default patch. Do not load a newer project into the old engine.
2. Match Velocity, Depth, Rate and Speaker. Leave the other controls on `main` at their [defaults](#controls).
3. Use the same playback path, track gain and envelope. Disable effects and modulation.
4. Replay the same notes at fixed Velocity 1, 64 and 127. Include a low note, a held chord and a retrigger.
5. Switch to Auto for mixed accents only if both builds receive note velocity. Without the original note hook, Auto uses 127.

This checks the voicing by ear. The four-control engine cannot run the full sixteen-control test below.

## Compare host audio

The reference for both strike experiments is `7255b13`. To compare an
older sixteen-control engine, set `ref` to `ee3b5aa` (before attack reuse),
`archive/expressive` or `archive/first-optimized`. The test centers Hammer, Attack and
Stretch at 50. It then sends old values to the current engine, which
ignores those slots. Both comparisons should match byte for byte.

```sh
(
  set -e
  SDK=../open-xy
  tmp=$(mktemp -d)
  ref=7255b13286c7e0f4f3e653ddb39df0f400e73480
  git archive --prefix=reference/ "$ref" | tar -xf - -C "$tmp"
  for version in reference current; do
    root=.
    if [ "$version" = reference ]; then root="$tmp/reference"; fi
    c++ -I"$root" -I. -I"$SDK/sdk/include" -std=c++17 -O3 -ffp-contract=off -DNDEBUG \
      tools/compare_pcm.cpp -o "$tmp/$version-render"
    "$tmp/$version-render" > "$tmp/$version.pcm"
  done
  cmp "$tmp/reference.pcm" "$tmp/current.pcm"
  "$tmp/current-render" --legacy-words > "$tmp/legacy.pcm"
  cmp "$tmp/reference.pcm" "$tmp/legacy.pcm"
)
```

For eight voices, compile `tools/bench_chords.cpp` with the same flags
and include paths for each engine. Run without arguments for host timings,
or with `--pcm` for a byte comparison. The stream is native-endian signed
Q31 in this order: synchronized then rolled, eight banks of eight consecutive
keys starting at MIDI 33, velocities 1, 28, 56, 84, 108, 127 then mixed,
2,048 blocks, eight voices, 64 samples. Each voice is measured after its
pickup, tremolo, speaker and gain, before the track mix.

## Emulator

In emu-xy, launch with `--usb-midi` and send notes to `OP-XY (emu)`.
Direct MIDI input discards velocity.

The workbench preview supports strike velocity but omits the native +6 dB boost.

For the internal sequencer, use a fresh card for each of `tests/mt44r.txt`
(inherited track settings), `tests/mt44neutral.txt` (Wurli Default) and
`tests/mt3311rpitch.txt` (four tracks with altered pitch). They assume the
historical trio machine order, an empty pattern at 120 BPM and transport start
at 30 seconds. Check the screen for Wurli before scoring. Capture stereo
32-bit PCM at 44.1 kHz to guest second 38. With NumPy installed:

```sh
python3 tools/check_audio.py --selftest
python3 tools/check_audio.py --steps 1,9,10 --play-ms 30000 audio.wav 38
```

`attacks.affected` counts scheduled chord starts with a detected repeat,
not individual keys. Check `silent_windows`, `jumps` and `low_level` separately.

To compare the same notes on one and eight tracks, replay `tests/mt1.txt`
and `tests/mt8.txt` on fresh cards. Both load Wurli Default. `tests/mt8pitch.txt`
keeps inherited track settings and changes the chord pitches. For each,
capture through guest second 58 and run:

```sh
python3 tools/check_audio.py --steps 1,2,3,4,5,6,7,8,11,12,15 --play-ms 50000 audio.wav 58
```

Steps 1–8 play one note at a time. Steps 11, 12 and 15 start eight notes together.
Check the selected instruments and pitches separately from the repeat count.

See [WORKLOG.md](WORKLOG.md) for host and emulator measurements. Neither establishes that the OP-XY hardware can meet audio deadlines.

## License

[GPL-3.0](LICENSE). Wurli ports the physical model and constants from openwurli.