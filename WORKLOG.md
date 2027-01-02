# Wurli worklog

## 2027-01-02

### Integer strikes for normal builds

Use the integer strikes from `perf/wurli-integer-strikes` at
[`1a998e0`](https://github.com/wSzki/op-xy-wurli/commit/1a998e00c73b012062e8eae8d9ec7929cc0f14ad)
for normal builds. This is the measured source, not the later merge
that includes the reports. The change reduces the cost of fresh strikes,
not the number of voices or the length of their releases.

### OP-XY hardware CPU sweep for integer strikes

The Trio Diagnostic build for OS 1.2.1 used Open-XY `6a4e0a3` with
[held pitches #1037](https://github.com/etcetc000/open-xy/pull/1037)
and [live mute #1059](https://github.com/etcetc000/open-xy/pull/1059).
The capture returned all 279 expected reports with no errors.

In the [Wurli single-voice sweep](reports/2027-01-02-hardware/report.md),
the highest mean was 4.019% of the 580,352-cycle device budget at
Speaker 12.5%. The highest single block was 8.339% at Bark 75%.
Both exceed the SDK's 3.5% recommendation. The
[catalog CPU record](reports/2027-01-02-hardware/catalog-cpu.json)
identifies `1a998e0` and the measured firmware.

The separate two-voice Wurli mix benchmark averaged 4.602% and peaked
at 34.684%. It excludes the stock envelope, filter and mixing. It is
not part of the catalog sweep. Neither synthetic benchmark establishes
that the [project dropouts](reports/2027-01-01-wurli-7255b13/playback.md)
are fixed on the OP-XY.

### Eight Wurli tracks in timed emu-xy

| Note starts | Play peak (cycles) | Diagnostic peak (cycles) |
| --- | ---: | ---: |
| Aligned | 503,869 | 513,765 |
| Rolled | 427,087 | 433,593 |

All 512 attacks played across the four replays. No block missed the
580,498-cycle emulator deadline. All four whole-block peaks exceeded
the [70% target](OPTIMIZATION_ROADMAP.md#sustained-playback-targets)
of 406,348 cycles. These are not device playback measurements.

### Upstream SDK for normal and integer builds

Pin [Open-XY staging](https://github.com/etcetc000/open-xy/commit/6a4e0a326cbdacf9df1a6829e31a14f5d5b7565c)
instead of the trio fork. SDK `^2.1` supplies per-note velocity through
`synthVelocity`. Only the native held-key display needs [#1037](https://github.com/etcetc000/open-xy/pull/1037).
The SDK change did not change the DSP. Earlier timing and stack figures
apply only to the builds measured.

The native build reads the reports as machine inputs. Split the elapsed logs
into [three parts](reports/2027-01-02-wurli-deep/README.md#reading-the-logs)
to meet the 16 MiB file limit without changing the archive bytes.

### Eight-track engine budget and rejected optimizations

The [timing investigation](reports/2027-01-02-wurli-deep/README.md) used
`912c06c` as an experimental reference. The engine accounted for
254,957–257,015 cycles of the 509,708-cycle aligned peak. Closing the
gap there alone would require about 40–41% less work. The remaining
cycles cannot all be assigned to the SDK.

Cursor reduced the peak but moved audio three frames earlier. Cap and
Law raised the peak. Continue reduced work on a cache hit but made the
fill the new worst block without a note start or first pitch. Ramp had
no playback hits. The [dead-end record](reports/2027-01-02-wurli-deep/DEAD-ENDS.md)
lists what would justify another test.

All 48 comparisons failed playback checks in both boot orders despite
exact host results for matching input histories. The rolled Continue
recordings had no common stop and did not count as a pair. These are
historical emulator results. No candidate advanced to a device test.

### Cold strikes and overlapping notes

On one track, eight mixed-velocity notes needed fresh strikes after a
change to Vel Sens. The worst 64-frame block took 935,265 cycles on
`7255b13`. The strike grid (`6c5d73a`) reduced that peak to 653,500
cycles but still repeated audio. Integer strikes (`912c06c`) took
414,867 cycles, below the 580,498-cycle deadline, with no repeat or skip.

The eight-track test started new notes over long releases at 120 BPM.
None of its 128 starts needed a fresh strike. Across three boots the
integer engine peaked at 509,708 cycles with all tracks aligned.
Delaying half the tracks by one sixteenth reduced the peak to 433,553.
Both exceeded the 70% target of 406,348 cycles.

None of the [five overlapping-note trials](OPTIMIZATION_ROADMAP.md#overlapping-notes)
qualified. A second tremolo gain row lowered the aligned peak to 491,562
cycles but raised the peak without starts or first pitches from 414,732
to 418,877. All five trials matched host samples on identical inputs,
but the emulator delivered callbacks at different times.

The SDK host estimates ranged from 8,300 to 66,200 instructions per voice
per 64 frames with Apple Clang and 11,500 to 18,000 with GCC 16.
Neither range establishes the SDK recommendation of 15,000 or the project
goal of 13,000. These estimates do not measure hardware cycles.

## 2027-01-01

### Next experiment: sustained playback

Target the cost of ringing notes next. The [sustained playback targets](OPTIMIZATION_ROADMAP.md#sustained-playback-targets)
are a plan, not an implemented change. Whole-block timings in emu-xy cannot establish
a per-track speedup. We have not tested this experiment on the OP-XY.

### Integer strikes (experimental at `912c06c`)

The [integer version](reports/2027-01-01-integer-strikes.md) brought the cold eight-note peak
to 414,867 cycles. All 352 historical and neutral attacks passed. Across 2,248 stress starts,
the emulator reported no late blocks, repeats, skips or governor cuts. The eight-track peak
remained close to the reference. The two pitch-control peaks increased.

The host reference matched across all 820,928 native combinations. The 64-frame offset
recurs every eight bars before synthesis. Common render calls match, but full recordings differ.
Reserve 680 bytes for the linked callback, not the SDK's 232. The cold eight reached 608.
At this stage `perf/wurli-integer-strikes` stayed separate. Stock task headroom and device playback remain unverified.

### Strike grid (experimental branch only)

In timed emu-xy, the [strike grid](reports/2027-01-01-strike-grid.md) reduced the worst block
for six cold, mixed-velocity notes from 733,236 to 518,151 cycles.
Eight still took 653,500 cycles against a 580,498-cycle deadline.
Three more paired boots per chord reproduced both results. Host audio matched `7255b13`.
On the normal five-note control, loop two reached Wurli one block earlier. All 34,514 paired render calls matched.
Keep `perf/wurli-strike-grid` separate from `main`. No hardware test.

### Sequencer playback on the OP-XY

The [12 playback captures](reports/2027-01-01-wurli-7255b13/playback.md)
include a failing three-track pattern without governor kills and a clean
three-track control. On the same alternating chords, Wurli peaked at
57.5% of the device period, EPiano at 41.7% and Simple at 40.6%.
These are separate maxima, not the cost of a single callback.
Measure note starts and pool handoffs in the same block before changing
the engine. Keep the existing sound, voice capacity and release behavior.

### OP-XY hardware CPU sweep

Measured `7255b13` on OS 1.2.1 with Wurli as the only custom machine.
The SDK accepted all 202 reports in one capture: nine stock references
and 193 Wurli workloads. The highest mean was 4.019% of the block budget
at Speaker 37.5%. The highest single block was 8.142% at Speaker 12.5%.
Both exceeded the SDK recommendation of 3.5%.

The [full sweep](reports/2027-01-01-wurli-7255b13/report.md) times one
whole voice, not the speaker filter alone or an eight-track project.
The [catalog record](reports/2027-01-01-wurli-7255b13/catalog-cpu.json)
identifies the measured commit and firmware. Keep raw device traffic private.

### Default branch

Use `main` as the default branch, starting from `perf/wurli-fixed-strike`
at `979efe2`. The migration preserves that revision’s sound. Keep all
previous branches unchanged, including `master` and `perf/bit-exact` at
`51959be`. See [Branches and sound references](README.md#branches-and-sound-references)
for the archive tags and comparisons.

### Expression and quiet tails

Keep the exact renderer. Compare against the auditioned `3e34dd5` using
the SDK, trio layout and replay settings below. The two new builds include
the same separate SDK voice-pool experiment. The factory content and layout
matched the reference. Both native builds matched independent recompiles.

| Timed emu-xy replay | Starts | Previous mean | Exact mean | Fade mean |
| --- | ---: | ---: | ---: | ---: |
| One track, Default | 44 | 26.19% | 25.29% | 25.57% |
| Two tracks, rapid 4+4 | 12 | 39.68% | 36.07% | 36.86% |
| Four tracks, altered pitch | 12 | 49.33% | 45.06% | 45.66% |
| Eight tracks, Default | 44 | 33.37% | 32.46% | 32.72% |
| Eight tracks, inherited settings | 44 | 76.31% | 73.35% | 73.54% |

With 184 USB starts included, the exact build had 0/340 starts with
repeated audio. The reference and fade each had 1/340, at 51.25 s in
`mt8pitch`. Sampled peak load there was 98.92%, 95.46% and 99.12% for
reference, exact and fade respectively. With the original SDK the new
exact engine also cleared that pattern (0/44, 73.32% mean). Do not credit
the handoff change for this result. These are whole emulated audio-core
loads, not hardware cycles. No new build has a hardware or listening verdict.

The pickup retains both stages of fixed-point rounding. The dry speaker
path checks headroom for the whole block before using narrow differences.
The strike path reuses calibrated gain and the 88-frame minimum ramp
without quantizing an intermediate touch. A compact attack index still
requires exact matching. The tremolo row never shares phase state.
Reading ratios from the struck reed reduced voice storage from 140 to
124 bytes. Shared storage rose from 12,616 to 12,636 bytes. The Blackfin
compiler reported 128 rather than 160 stack bytes for `wurli::render`.

The exact renderer matched all 69,813,248 reference frames with both
current and legacy words. `tools/bench_chords.cpp` matched another
117,440,512 frames across 896 voices, including mixed accents, late
starts, bends and held control changes. Arm64 median ns per eight-voice
block for reference / exact / fade: synchronized 9,590 / 7,512 / 7,790,
rolled with live changes 10,709 / 10,477 / 10,562.

The separate variant kept the fundamental, initial noise and onset ramp.
It faded upper modes over 64 frames below −90 dB relative to the struck
fundamental after Bell. No change preceded sounding sample index 704.
874 of 896 voices changed. Across changed voices the median full-note
RMS difference relative to the exact voice was −99.45 dB. The largest
was −80.62 dB at MIDI 34, velocity 1, with live changes. Peak absolute
difference was −88.15 dBFS. The internal threshold is not an audibility
guarantee. At natural decay, Bell off, the exact engine already averaged
only 0.215 nonzero upper modes per voice at block ends 69–689 across
64 reeds and six velocities. The fade reduced that to 0.092. The extra
bookkeeping did not pay for itself in these replays.

Private OS SHA-256, profiling off:

- Exact: `2b219aa2a6141367b956fcb058505cda96a219ecc5c60f4383df54c996974b56`
- Fade: `d075c95ef98e42e5f5db0eae73788ceea39f8499c69b010cbb781b857bb5fdf8`
- Exact with original SDK: `1601b9365585298271fcfd55185c82c748cce83b2399fd6555d67715e7f1c3c1`

### Eight-track playback

Compared with `0d31531` on the same private SDK (staging `85c637cb` plus
trio integration `759bd90a`), OneZeroOne `9220341`, Chance `1ed7637`,
OS 1.2.1, profiling off. Both native builds matched fresh recompiles.
The layout and content matched. Candidate OS SHA-256:
`92ebf61a95feab54cd43522a59fad492d194e26c483f81ea893dbaad534f7a6b`.

**Listening test:** The owner reported that the optimized build sounded
good in emu-xy. The window loaded `tests/mt8.txt` without the last two
Play events, leaving the eight Default tracks ready for manual playback.
Track 1 showed Auto velocity. The Bluetooth microKEY forwarded the first
16 logged strikes on channel 1 at velocities 12–62. This was not a
listening test of `mt8pitch` or a test on physical OP-XY hardware.

Timed emu-xy, fresh cards, 50 ns fine quantum. Load is the mean of
2 ms samples on the emulated audio core during four loops (eight seconds),
not Wurli alone or a physical CPU reading. Starts count scheduled onsets
with repeated audio, not individual notes.

| Scenario | Affected before → after | Mean load before → after |
| --- | ---: | ---: |
| `mt1`, Default | 0 → 0 of 44 | 28.6% → 26.2% |
| `mt8`, Default | 0 → 0 of 44 | 35.7% → 33.4% |
| `mt44r`, two tracks | 0 → 0 of 12 | 49.7% → 39.7% |
| `mt3311rpitch`, four tracks | 1 → 0 of 12 | 60.8% → 49.3% |
| `mt8pitch`, inherited settings | 7 → 1 of 44 | 83.8% → 76.3% |

The matched Default controls played the same eight pitches in sequence
and together. Their peak loads fell from 87.0% to 74.1% on one track and
95.6% to 79.5% on eight. The stress case changes both track settings and
notes. Do not attribute that difference to track count. Its first chord
at 51.25 s still had 59- and 4-frame repeats. No new onset was affected.
USB strikes and stress stayed clean across 184 starts.

Render the reed one mode at a time. Keep paired decay ticks aligned after
delayed starts. Compute each bent pitch once before applying the mode
ratios. Use narrow filter differences only when neither subtraction clips.
All 69,813,248 host Q31 frames matched the reference across 63,534 strikes,
including the legacy-word replay. Default sustain fell from 1,491 to
1,297 ns per block in `tools/bench.cpp`, off-grid from 1,958 to 1,478 ns.
The SDK estimated 31,000 and 16,900 instructions per voice block on two
runs of the same candidate at its heaviest setting. Both host estimates
exceeded the 15,000 target. Neither measures a device deadline.

Lower mean load alone did not fix repeats: the first staged renderer
with eight saved starts flagged 8/44 on `mt8pitch`. Keeping 16 reduced that
to 3/44 before the final pitch and filter changes. Shared storage grew
from 6,600 to 12,616 bytes. Voice state remains 140 bytes. No device
measurement, change to the track envelope or extra block of latency.

## 2026-12-31

### Optimization priorities

The [optimization roadmap](OPTIMIZATION_ROADMAP.md) separates first
strikes from release overlap. Measure both on the OP-XY before changing
the sound. Keep bit-exact trials separate from latency and listening tests.

### Attack results

In timed emu-xy playback, the number of scheduled attacks with repeated
audio fell from **46 to 2 out of 836**. Both remaining cases were the
first chord of a 3+3+1+1 pattern with altered pitch. Neither the result
nor the CPU estimate below establishes a hardware deadline.

#### What changed

Precompute drag and pickup coefficients at exact settings. Keep the
continuous calculation between steps. Initialize signal history once,
on the first pitched sample. New owners reset the tremolo phase. Restarts
keep it. Three more exact pitch words use the lowest reed's calibration
at the played frequency, not a pitch clamped to MIDI 33.

Keep 16 calculated responses keyed by pitch word, strike velocity and
effective sensitivity. Apply the other controls after lookup. In a
separate eight-entry store, keep the first sounding block and the complete
voice state after it. Check every pitch and control word, velocity and
initial tremolo phase before reuse. A miss renders normally. Subsequent
blocks always run the live engine. No allocator, release or voice limit
changed. The trio build adds 17,500 initialized bytes and 6,600 shared
bytes. Voice storage stays at 140 bytes per slot.

#### Timed comparison

OP-XY 1.2.1, staging `ab8dcf00` plus trio `b47c8b6d`, OneZeroOne
`9220341`, Chance `1ed7637`, profiling off. Same layout, fresh cards,
50 ns fine quantum, 2 ms load samples. The reference was `ee3b5aa`.
Its rebuilt OS and content matched the previous reference, so 17 of
its captures were reused and 33 recorded again. Both new columns used
50 fresh captures each. The final independent OS rebuild matched
`8c7e35dccae05ce1b3798317bec8474b3bb3b7def1d2ea484805fa61e819ee4d`.

| Pattern | Starts | Reference | Through strike reuse | With first-block reuse |
| --- | ---: | ---: | ---: | ---: |
| Rapid 4+4 | 12 | 4 | 4 | 0 |
| Offset 4+4 | 24 | 4 | 4 | 0 |
| Rapid 3+3 | 12 | 3 | 3 | 0 |
| Altered pitch 2+2+1+1 | 12 | 7 | 4 | 0 |
| Altered pitch 3+3+1+1, rapid | 12 | 12 | 5 | 1 |
| Altered pitch 3+3+1+1, spaced | 8 | 8 | 1 | 1 |
| Vel Sens 52 | 16 | 4 | 0 | 0 |
| Wide bass chord | 16 | 4 | 0 | 0 |
| Other 40 sequencer patterns | 540 | 0 | 0 | 0 |
| USB strikes and stress | 184 | 0 | 0 | 0 |

Compare affected onset sets, not only totals. No previously clean onset
crossed the detection threshold. Both residual attacks contained runs
of 56 and 7 stereo frames matching the audio 64 frames earlier. Detected
jumps fell from 47 to zero. No silent attack windows, held-note gaps or
rail samples were detected in the candidate. The two USB runs applied
86 and 640 note-ons. Simultaneous note-ons count as one attack.

`tools/check_audio.py` separates matches with a peak-to-peak span of
214,748 Q31 units or less. There were 62 such runs before and 63 after.
The extra four-frame match in USB stress was outside the attack windows
and spanned 3,582 units. This is not a listening threshold.

#### Voice handoff

Snapshots of the unmodified reference at 31,135 ms showed eight old
owners in `mt44r`. At 31,136 ms all nine slots were occupied: one new
owner used the spare, and seven replacements waited. At 31,138 ms
all eight new owners held slots alongside one old owner. Neither the
Default-preset 4+4 nor the inherited 2+2 control showed pending owners
at the sampled points. In 2+2, four old and four new owners fit together.
These are snapshots, not a count of renders per interrupt.

#### Isolating the track envelope

Outside the 50-case matrix, repeat `tests/mt44r.txt` with identical
navigation on all passes. Before entering the notes, open M2 (Amp)
on track 2, select track 1 on the same page, then return to M1.
Change only encoder 4 on each Amp page. Screens confirmed the release
shapes. This is the stock track envelope, **not Wurli Decay**.

| Both tracks | Reference | With both caches |
| --- | ---: | ---: |
| Short release (encoder +160) | 0/12 | 0/12 |
| Inherited release (no turn) | 4/12 | 0/12 |
| Long release (encoder −160) | 11/12 | 1/12 |

With short release the reference reused owners 1–8 and no replacements
waited at the sampled retrigger. With long release all nine slots were
occupied before it. Four replacements waited at 31,138 ms. Programming
notes can still ring at transport start, so a first chord is not proof
that the pool or either cache was empty.

In separate 4+4 comparisons, setting BAR length to 41 on both tracks,
enabling the ladder filter or LFO on track 2, or locking track 2
Speaker on step 10 each left 4/12 affected on the reference and 0/12
afterward. Changing the note keys in the rapid 3+3+1+1 pattern still
gave 12/12 and 1/12 respectively. Release overlap is a reproducible
factor here, not a diagnosis of every project or a reason to shorten
any saved envelope.

#### Sound and cost

`tools/compare_pcm.cpp` produced identical bytes for 63,534 strikes
(69,813,248 mono Q31 frames) against `ee3b5aa`, including the run with
legacy words. The centered comparison also matched `51959be` and
`b59e351`. Host callback tests compare a warm note with cold output
through in-block bends, delayed pitch, different accents, eviction,
speaker changes, dirty slot reuse and restarts.

Arm64 host medians, 11 batches of 256 notes, nanoseconds per operation.
The repeated case cycles eight fixed touches at Vel Sens 52. Other
rows vary touches. Setup is timed separately, not added to block zero.

| Case | Setup before / after | Block 0 | Blocks 1–9, each | Blocks 96–104, each |
| --- | ---: | ---: | ---: | ---: |
| Default | 24.7 / 31.1 | 1,967 / 1,960 | 1,808 / 1,827 | 1,518 / 1,536 |
| Vel Sens 52 | 83.2 / 86.6 | 2,018 / 2,028 | 1,812 / 1,832 | 1,526 / 1,567 |
| Off-grid, changed controls | 98.5 / 102.9 | 2,580 / 2,589 | 2,352 / 2,365 | 2,037 / 2,044 |
| Repeated chord | 45.4 / 12.0 | 1,967 / 32 | 1,796 / 1,801 | 1,536 / 1,557 |

The gain is concentrated in matching attacks. Misses can cost more.
Sustain did not get cheaper. The SDK host estimate was about 22,200
instructions per voice block at the heaviest setting, above 15,000.

#### Alternatives tested

On the four patterns rapid 4+4, rapid 3+3+1+1 with altered pitch,
Vel Sens 52 and wide bass, the reference flagged 24 of 56 starts.
Coefficients alone flagged 20, adding the reset change flagged 20,
and adding bass coverage flagged 16. The reset change removed redundant
work but did not earn a separate timing claim.

- Caching five phase increments on the reference still flagged 24.
  The Blackfin undriven render grew from 4,868 to 5,064 bytes and
  static SP/FP references rose from 130 to 161. These are not cycle
  counts. Keep the original loop and per-sample bends.
- Reusing eight whole first blocks alone flagged 9. The combined
  version flagged 1. Do not reuse decoded Shift rows in the machine:
  only the SDK can distinguish a retained row from an incoming lock.
- SDK `fast_helpers` alone flagged 24. `output_slack` alone flagged
  zero but adds one block of latency when armed and saves no CPU.
  Neither ships here. Emulator timing cannot qualify hardware cache
  placement. No governor or release-floor change was made.

Do not discard quiet harmonics on this evidence. On a matching
profiling build, compare the affected and clean solo tracks, then the
first and repeated chords with `python sdk.py profile late --watch 300`.
Record worst block, late, repeated, dropped and governor counts.
No hardware measurement or installation was made.

### Open experiment: quiet reed tails at −90 dB

Can older notes free enough CPU for the next chord? The [release
comparison](#isolating-the-track-envelope) makes this worth testing.
It does not show how much work the upper modes cost. Expect no relief
on a first strike from silence if the attack stays intact.

Test separately against `1e095b3`. The current engine skips trailing
modes only when their envelopes reach exactly zero. Always keep the
fundamental. Preserve all upper modes for the first 15 ms, then fade out
each one below −90 dB relative to **that note’s initial
fundamental amplitude**. Skip its oscillator once the fade ends. Do not
shorten the track release, change voice allocation or reduce velocity resolution.

Compare sustained CPU and worst block time on the OP-XY. Count late,
repeated and dropped blocks on rapid retriggers, long releases and layered
tracks. Use isolated first strikes as a control. Repeat the sequencer
matrix and check for new affected attacks, including at the fade boundary.

This would break bit-exact parity. The threshold applies before the
nonlinear pickup, not to the final output. Measure the output difference
after the pickup and speaker across keys, velocities and chords. Require
a measured benefit and listening approval before adoption. Neither CPU
savings nor inaudibility has been established.

### Attack investigation and test plan

The reference for this work is `ee3b5aa` on `perf/wurli-fixed-strike`.
Keep Hammer, Attack and Stretch at 50. Preserve Auto, all 127 strike
velocities, independent chord accents, adjustable Vel Sens, eight shared
voices, all five reed modes and exact pitch words. Do not shorten releases
or change the pickup, speaker history or voice-stealing policy.

#### Why track settings matter

In the earlier internal sequencer captures, program the chord on steps
1, 9 and 10 at 120 BPM and play four loops. Compare engine selection
with loading Wurli Default on each track. Exclude the programming notes.
The eight-note cases below matched on recorded pitch, onset offset,
velocity, strike controls and sampled excitation fields, ignoring note order.

| Case | Stock owner IDs on steps 1 / 9 / 10 | Attacks with repeated audio |
| --- | --- | ---: |
| One track, eight notes (`mt8r`) | 1–8 / 1–8 / 1–8 | 0/12 |
| Two tracks, Default (`mt44neutral`) | 1–8 / 1–8 / 1–8 | 0/12 |
| Two tracks, inherited settings (`mt44r`) | 1–8 / 1–8 / 9–16 | 4/12 |
| Two tracks, three notes each (`mt33r`) | 1–6 / 1–6 / 7–12 | 3/12 |
| Two tracks, two notes each (`mt22r`) | 1–4 / 1–4 / 5–8 | 0/12 |

The four failures in `mt44r` all fell on step 10. Owner IDs identify
stock handles, not simultaneous DSP voices. The probes and audio came
from separate runs. Turnover alone does not predict failure. Loading a
preset changes several settings at once. Neither result explains the
reported solo-track fault on hardware.

There are two other failure patterns. At MIDI 75, pitch words 60602276
and 60602558 miss the exact table entry 60602264. The split 3+3+1+1
case with altered pitch failed on 12/12 attacks, versus 0/12 at Default.
At Vel Sens 52, all four remaining failures in the mixed-velocity case
were eight-note chords at velocity 80. The same notes at 127 passed.
At 127 the sensitivity correction vanishes. Passing a test that edits
a retired control is not evidence of a faster engine.

#### Experiments in order

1. Compare identical patterns while varying gate length, amp release,
   filter, modulation, pitch and locks separately. Correlate starts,
   render calls, releases, fades, steals and pending slots with the audio.
2. Remove two software double divisions that remain on table hits.
   Precompute 64 drag bases and 101 pickup reciprocals (660 bytes).
   Keep continuous Pickup exact. Check redundant clearing separately on
   new owners, same-owner restarts and delayed first pitch.
3. Cover measured bass pitches without substituting the edge reed's pitch.
   Try bounded reuse of exact strike results before mutable controls.
   Test cold misses, hits, eviction, collisions and alternating tracks.
4. Compare generated Blackfin loops, spills and code size. Test increment
   reuse without losing per-sample bends or silent-mode phase. Consider
   Shift decoding separately in the SDK: lock handles can refer to a
   previously read row. Do not edit generated adapters.
5. Test whether the first block can be reused without copying stale
   pickup, tremolo or filter state. Reject any discontinuity or loss of
   automation. Account for memory traffic and misses, not just hits.
6. Evaluate SDK helpers and memory placement independently. One block of
   output slack adds about 1.45 ms at 44.1 kHz and saves no computation.
   A governor changes voice cutting. Neither counts as a faster engine.
7. Consider perceptual changes only after measuring a remaining shortfall
   and obtaining listening approval. A reed envelope below −90 dB is not
   proof of inaudibility after the nonlinear pickup or across a chord.
   There is no measured CPU saving for truncating those tails.

#### Acceptance

Compare raw Q31 audio against the reference, including legacy words,
unequal accents, fixed velocity, continuous controls, bends and restarts.
Check state invariants as well as audio. Measure setup, first block,
attack and sustain separately. Repeat the sequencer matrix, including
wide bass, velocity 32/80/127, delayed and reversed patterns, split and
neutral tracks, plus both USB stress cases. Reject new damaged attacks.

Count affected onsets, not samples. Check for runs of at least four
varying stereo frames repeated exactly 64 frames later, including the
first 55 ms of each attack. Align to the transport, not boot time.
Host timings and sampled emulator load cannot establish device deadlines.
Only a matching profiling build on the OP-XY can establish late, absorbed,
repeated or dropped blocks, worst block time and governor cuts.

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
