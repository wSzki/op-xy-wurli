# Wurli

![Wurli in emu-xy, with four knobs on a silver panel above the keys](assets/wurli.png)

A Wurlitzer 200A electric piano for the OP-XY: a reduced fixed-point port of
[openwurli](https://github.com/hal0zer0/openwurli)'s physical model, rebuilt on
the open-xy SDK's integer audio contract.

Per voice: a 5-mode modal reed (the 200A's cantilever reed with tip solder,
per-note eigenvalues), a hammer contact model (register-scaled dwell filter and
onset ramp), an attack-noise burst through a note-tracked bandpass, the
electrostatic pickup (a field-solved capacitance law per keyboard section,
through the network's one-pole corner), tremolo, a fixed speaker stage, and
per-note voicing. Strike velocity is latched once at each note's onset from
the Velocity control. Auto (the default) applies Sensitivity to the SDK's
note-hook velocity (1..127, or 127 without the hook). Choices 1..127 set a
fixed strike for every note. Both modes use openwurli's strike model.
It combines sigmoid^register-exponent reed excitation, longer dwell at soft
strikes (fewer high modes), a longer, softer onset ramp (cos -> cos^2),
quadratic attack noise, mode-0 air drag and a velocity-aware post-pickup
gain curve. Velocity shapes the timbre, not only the level.

The first nonzero pitch sample selects the reed for the note. Pitch bends and
glides retune all five modes sample by sample without switching reeds or
restriking the hammer.

## Controls

Press any encoder to switch pages. Hold Shift to edit the row under that
page. You can switch pages while holding Shift.

| Page | Encoder | Control | Default | What turning clockwise does |
|---|---|---|---|---|
| 1 | 1 | Velocity | Auto | Switches from incoming velocity to a fixed strike, from 1 (soft) to 127 (hard). Use track volume for loudness. |
| 1 | 2 | Depth | 50% | Makes the tremolo deeper. |
| 1 | 3 | Rate | 5.6 Hz (0.5111) | Speeds up the tremolo from 1 to 10 Hz. |
| 1 | 4 | Speaker | 0 | Blends more of the filtered speaker sound into the dry signal, even on held notes. |
| 2 | 1 | Bark | 0 | Drives the reed harder into the nonlinear pickup response. Changes on held notes ramp over one audio block. |
| 2 | 2 | Bell | 0 | Brings out the four upper reed modes for a more bell-like strike. |
| 2 | 3 | Noise | 0 | Raises the 15 ms hammer noise to twice its original amplitude at maximum. Soft strikes still produce less noise. |
| 2 | 4 | Decay | 100 | Lets the reed ring longer, even on held notes. Zero gives the shortest ring. At 100 there is no extra damping. |
| Shift + 1 | 1 | Sensitivity (Vel Sens) | 50 | Gives a louder strike with the same touch in Auto. At 50 the incoming velocity passes through unchanged. Fixed velocities bypass this control. |
| Shift + 1 | 2 | Hammer | 50 | Shortens hammer contact for a harder strike. |
| Shift + 1 | 3 | Attack | 50 | Lengthens the reed's rise from a quarter to four times its normal duration without stretching the noise burst. |
| Shift + 1 | 4 | Balance | 50 | Shifts the balance from bass to treble by reducing the opposite end of the keyboard. |
| Shift + 2 | 1 | Age | 0 | Increases the tuning variation between keys. Each key keeps a repeatable offset. |
| Shift + 2 | 2 | Stretch | 50 | Raises the pitch of the upper resonances without moving the fundamental. |
| Shift + 2 | 3 | Drag | 50 | Makes the fundamental lose energy faster, especially on hard strikes. |
| Shift + 2 | 4 | Pickup | 50 | Raises the pickup circuit's cutoff frequency to emphasize upper harmonics relative to the fundamental. |

**Original sound:** the default keeps the original four page 1 settings.
Page 2 adds no extra pickup drive, overtones, hammer noise or damping.
Age adds no detuning. At 50 the other Shift controls preserve the original
touch, timing, voicing and reed response. Dry, Tremolo and Cabinet use
these same page 2 and Shift settings.

The speaker filters (150 Hz high-pass and 4500 Hz low-pass) keep running
at zero mix. Decay does not change the track's release envelope.
Shift controls apply at the next strike. A held note keeps its own settings.

The eight regular controls accept LFO modulation. Bell, Noise and Velocity
sample the value when the note first gets pitch. Shift controls accept step
locks but not LFOs or slides. Shift now edits those controls instead of
fine-tuning the regular ones. When opening older projects, reselect any
engine LFO destinations: the OP-XY now addresses eight slots instead of four.

## Presets and compatibility

- **Four-control native saves:** set Decay to 100 to restore the original
  ring. These saves store zero in slot 8, now the shortest Decay setting.
  The SDK supplies the Shift defaults if the row is absent.
- **Earlier 16-control saves:** reverse only Decay and Curve.
  Use `100 − old Decay` for Decay and `100 − old Curve` for Sensitivity
  (Vel Sens). The slots have not moved. In workbench patch JSON, replace
  the `curve` ID with `sensitivity`.
- **Four-control workbench patch JSON:** copy the four settings by hand
  into a fresh default sound, then save a new patch.

The engine’s output gain stays at unity. The SDK applies +6 dB after
rendering on the native path only. The workbench preview omits this boost.

The Velocity control replaced the former output Volume in the first control
slot. Sounds, presets and projects saved before the change still carry a
normalized Volume word there; the engine now reads that word's top bits as a
Velocity choice, so an old sound strikes every note at the fixed amount its
old volume word selects (Volume 65% now strikes at a fixed 83; Volume 0 reads
as Auto).

**Dry, Tremolo and Cabinet** use Velocity **Auto** in the workbench and the
native preset browser. The generated default also uses Auto. Load a fresh
preset or turn Velocity fully left when opening a project saved with Volume.
In emu-xy, launch with `--usb-midi` and send notes to `OP-XY (emu)`.
The direct MIDI input turns notes into key presses and discards strike velocity.

## Display

The monochrome Wurlitzer 200A has a smooth rolled hood and a tilted silver
panel above the keys. Four knobs sit in one row between two front-facing
speaker grilles. The piano swivels gently unless you enable reduced motion.
With the local native SDK, held keys move down and change
shade. The 64 keys cover MIDI notes 33–96. Notes outside that range appear
in the nearest end octave without changing the sound. The unmodified SDK and
browser preview supply no per-pitch data, so no keys move or change shade.

[Slow Magic’s Roads](https://github.com/slowmagic222/slowp1/tree/claude/project-thread-m52igw/roads)
inspired the original Wurli illustration. Wurli copies no code, assets or
samples from Roads.

## Physical model

All per-sample audio math is Q31 fixed point; per-note coefficients are
generated by `tools/gen_tables.py` into `wurli_tables.h`. What was dropped
against openwurli: the MNA preamp and power-amp solvers, oversampling, MLP
corrections, thermal noise, and the damper (the OP-XY's own envelope owns
release). To keep the per-sample cost down the reed renders five modes
(openwurli's modes 6-7 sit 63/66 dB down), the sine lookup is linearly
interpolated between adjacent points of the generated table (1024 points plus
a wrap point, so the top segment needs no branch) for the full-amplitude
fundamental, the onset ramp and the tremolo, while the quiet upper modes use
nearest-neighbour indexing, mode envelopes decay in half-rate steps (one decay
step of error, ~3e-5), the mode-0 air drag runs on the same half-rate ticks
with a doubled coefficient, and the pickup's network reciprocal is refined per
sample with one fixed-point Newton step. Host-only
CPU timing is too noisy to quote as an instruction count, and hardware CPU
profiling is pending; no CPU budget, speed, or hardware-acceptance claim is
made. This local build is for emulation, not hardware installation.

Table generation interpolates the positive swing and air-drag knots in log
space, independently on either side of the MIDI 52/53 reed break. Strike-gain
calibration samples the pickup law with sinusoidal reed displacement, not phase.
The 16 gain knots span 1/16 to 16/16 of full velocity. The engine interpolates
between them; raw velocities 1–7 use the first gain and 127 uses the last.
These corrections change between-knot pickup swings and the per-note/velocity
voicing gains; the reduced model, source knots and global level remain unchanged.

The pickup coordinate is physical. `PROVISIONAL_FF_SWING_MM` is the ff reed
swing at the pickup in millimetres per unit of model displacement (openwurli's
`swing_scale` 1.0), the field-solved pickup law is sampled in those millimetres,
and the strike-gain proxy evaluates the law at that same physical swing. The
generator's 0.92 factor is Q31 headroom on the encoded reed amplitudes only (the
raw mode sum peaks at 1.075), not a swing reduction: the emitted LUT's 257
knots span ±1 encoded displacement unit, i.e. ±swing/0.92 mm, so one encoded
unit and its layer of air drag (emitted per encoded amplitude unit) still
reproduce the physical dB/s per mm. The 0.025 attack-noise displacement is
encoded exactly like the reed amplitudes, keeping its 0.025 model-unit
contribution through the same LUT.

Regenerate with `python -B tools/gen_tables.py`, then run
`python -B -m unittest discover -s tests -p 'test_*.py' -v` before the SDK checks.
CI checks the interpolation and analytic harmonic cases and requires byte-exact,
repeatable regeneration of the checked-in header.

## License

GPL-3.0 (see LICENSE). The model constants and structure are ported from
openwurli, which is GPL-3.0; this machine is therefore a derivative work under
the same license.