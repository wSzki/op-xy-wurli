# Wurli

![Wurli in emu-xy, with four knobs on a silver panel above the keys](assets/wurli.png)

A Wurlitzer 200A electric piano for the OP-XY, based on [openwurli](https://github.com/hal0zer0/openwurli).
Play softly for a rounded attack. Dig in for more bite and bark.
Each note in a chord responds to its own velocity.

Illustration inspired by: [Slow Magic’s Roads](https://github.com/slowmagic222/slowp1/tree/claude/project-thread-m52igw/roads).

## Controls

Press any encoder to switch pages. Hold **Shift** for four more controls per page.
The defaults preserve the original four-control sound.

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
| Shift + 1 | 2 | Hammer | 50 | Shorten hammer contact for a harder attack. |
| Shift + 1 | 3 | Attack | 50 | Slow the reed’s onset without stretching the hammer noise. |
| Shift + 1 | 4 | Balance | 50 | Shift emphasis from lower to higher keys. |
| Shift + 2 | 1 | Age | 0 | Increase tuning differences between keys. |
| Shift + 2 | 2 | Stretch | 50 | Raise the upper resonances without changing the note’s pitch. |
| Shift + 2 | 3 | Drag | 50 | Make the fundamental fade faster, especially on hard strikes. |
| Shift + 2 | 4 | Pickup | 50 | Brighten the tone by bringing out upper harmonics. |

**Modulation:** Pages 1 and 2 accept LFOs. Velocity, Bell and Noise take effect at the next strike.
Shift controls also apply at the next strike and accept step locks, but not LFOs or slides.

Use the track envelope for release and track volume for loudness.

## Presets and compatibility

**Default, Dry, Tremolo and Cabinet** all use Auto. At Vel Sens 50, Auto follows incoming velocity unchanged.

- **Four-control projects:** Set Decay to 100 and reselect engine LFO destinations.
- **Four-control workbench patches:** Copy the four values into a fresh default patch.
- **Earlier 16-control patches:** Set Decay to `100 − old Decay` and Vel Sens to `100 − old Curve`. In workbench JSON, rename `curve` to `sensitivity`.
- **Projects with Volume on encoder 1:** Turn it fully left to restore Auto.

## How strikes work

The optimization keeps the same timbre, controls and presets. It precomputes the initial reed response for all 127 velocities at 64 exact OP-XY pitches (MIDI 33–96).
Wurli uses these values when Hammer, Stretch and Attack are at 50. Auto also requires Vel Sens at 50.

If any condition fails or the starting pitch falls between or outside those pitches, Wurli uses the continuous model at note onset.
It never rounds the pitch to fit the table.
Later bends change the pitch without striking the reed again.
Both paths use the same prefiltered hammer noise per reed. Wurli still applies the noise level and envelope as you play.

## Build

Use the trio fork of Open-XY for SDK 2.1 velocity and keyboard support.
With the [build tools](https://github.com/wSzki/open-xy/blob/d519cf44b4c3c67a5bf5ed19e3bca1bd1ff202f7/docs/toolchain.md) installed, run:

```sh
git clone https://github.com/wSzki/open-xy.git ../open-xy
git -C ../open-xy checkout d519cf44b4c3c67a5bf5ed19e3bca1bd1ff202f7
python -B -m unittest discover -s tests -p 'test_*.py' -v
python ../open-xy/sdk.py test --machine . --cxx clang++ --host-cxx g++
python ../open-xy/sdk.py toolchain fetch
python ../open-xy/sdk.py compile --machine . --out ../build/module
```

## Regenerate the tables

Normal builds use the checked-in headers. After changing the model, regenerate both headers in order from the repository root:

```sh
SDK=../open-xy
python3 tools/gen_tables.py
tmp=$(mktemp -d)
c++ -std=c++17 -ffp-contract=off -I"$SDK/sdk/include" tools/gen_strikes.cpp -o "$tmp/gen_strikes" &&
  "$tmp/gen_strikes" > "$tmp/strike_tables.h" &&
  mv "$tmp/strike_tables.h" strike_tables.h
```

## Compare host audio

Compile the same harness against the reference and current engines. Both runs use the current pitch grid and the same SDK.
`cmp` exits silently with status 0 if the raw Q31 samples match byte for byte.

```sh
(
  set -e
  SDK=../open-xy
  tmp=$(mktemp -d)
  ref=b59e3515fb5dce33c5534b4e7db76768728090ee
  git archive --prefix=reference/ "$ref" | tar -xf - -C "$tmp"
  for version in reference current; do
    root=.
    if [ "$version" = reference ]; then root="$tmp/reference"; fi
    c++ -I"$root" -I"$SDK/sdk/include" -std=c++17 -O3 -ffp-contract=off -DNDEBUG \
      tools/compare_pcm.cpp -o "$tmp/$version-render"
    "$tmp/$version-render" > "$tmp/$version.pcm"
  done
  cmp "$tmp/reference.pcm" "$tmp/current.pcm"
)
```

## Emulator

In emu-xy, launch with `--usb-midi` and send notes to `OP-XY (emu)`.
Direct MIDI input discards velocity.

Auto uses 127 without the velocity hook. Keys stay at rest in the browser.
The workbench preview omits the native +6 dB boost.

See [WORKLOG.md](WORKLOG.md) for host and emulator measurements. Neither establishes that the OP-XY hardware can meet audio deadlines.

## License

[GPL-3.0](LICENSE). Wurli ports the physical model and constants from openwurli.