# Wurli optimization roadmap

## Hardware baseline

`main` now uses integer strikes. Tag [`v1.0.0`](https://github.com/wSzki/op-xy-wurli/tree/v1.0.0)
pins the measured source (`1a998e0`), not the merge. The Trio diagnostic
build used OP-XY 1.2.1 and Open-XY `6a4e0a3` with held pitches (#1037) and
live mute (#1059). One capture returned all 279 expected reports without errors.

- [Single-voice catalog sweep](reports/2027-01-02-hardware/report.md): highest mean **4.019%**, highest block **8.339%** of the 580,352-cycle budget. Both exceed the recommended 3.5%.
- [Separate mix workload](https://github.com/etcetc000/open-xy/blob/6a4e0a326cbdacf9df1a6829e31a14f5d5b7565c/docs/profiling.md#synths-together): Wurli alone, two held voices, **34.684%** peak. The cause is unknown. The mix excludes stock envelope, filter and mixing. It does not contribute to the catalog figures.

Both workloads are synthetic. Neither measures project playback. Repeat the
isolated mix separately from the affected and clean projects below.
The [audio task’s stack margin](reports/2027-01-01-integer-strikes.md#why-neither-232-nor-264-bytes-is-safe-to-budget)
and interrupt reserve remain unknown.

## Sustained playback targets

The [historical eight-track replay](reports/2027-01-01-integer-strikes.md#historical-attacks-and-stress-tests)
used no fresh strike calculations. Keep integer strikes and measure the work
that repeats while notes ring. These targets are separate from the hardware sweep.

| Measure | Integer baseline | Proposed target |
|---|---:|---:|
| SDK host estimate, Apple Clang, heaviest setting, instructions per voice per 64 frames | 16,100 | ≤13,000 |
| Timed emu-xy, aligned eight-track peak, share of the 580,498-cycle deadline | 87.8% | ≤70% |
| Damaged attacks, 340 historical plus 12 neutral | 0/352 | 0/352 |
| Different Q31 samples with identical inputs and voice history | 0 | 0 |

The [SDK recommendation](https://github.com/etcetc000/open-xy/blob/85c637cbde6b859b80170fa17755c3b5820231af/docs/api.md#cpu)
is 15,000 instructions per voice block. The lower project target leaves room for variation.
Repeat the host estimate with the same compiler and settings. Report GCC separately.
Do not convert host instructions to device cycles or divide a whole playback block by the track count.

1. Replay aligned and rolled eight-track patterns with overlapping releases. Separate onset blocks from blocks without starts or first pitches.
2. Measure the five oscillators, envelopes, pickup, tremolo and speaker filters. Check the linked Blackfin code for spills and repeated memory access.
3. Test one change at a time, starting with the largest measured cost. Compare peaks, p99 and missed deliveries against the unchanged build.
4. Repeat the cold chords, pitch automation, retriggers and all 18 stress cases. Reject new dropouts, lost voices or sample differences on identical inputs.
5. Record rejected changes as well as gains. Keep all five modes, full velocity response, polyphony and natural tails.

## Original hardware investigation

**Find what changed in the late block.** On the OP-XY, tracks 1, 2 and 4
missed 34 deadlines without a governor kill. Tracks 1, 2 and 3 missed none.

The [playback captures](reports/2027-01-01-wurli-7255b13/playback.md)
measure the whole device. The [hardware sweep](reports/2027-01-01-wurli-7255b13/report.md)
measures one voice. Both used `7255b13`. Neither times individual DSP stages.

## Overlapping notes

The [strike grid](reports/2027-01-01-strike-grid.md) met the emulator deadline
for six cold notes but missed it for eight. The [integer engine](reports/2027-01-01-integer-strikes.md)
met both deadlines. The studies below used `912c06c` as their integer reference,
not the later Trio build. They do not establish a fix on hardware.

### Eight-track playback, 2027-01-02

In timed emu-xy, each track played steps 1, 5, 9 and 13 for four bars at
120 BPM. Long releases overlapped the next notes. The aligned pattern
started all tracks together. The rolled pattern delayed half the tracks
by one sixteenth. Neither pattern needed a fresh strike calculation:
16 starts used native data and 112 reused earlier strikes.

The target is **406,348 cycles** per complete 64-frame block, 70% of the
580,498-cycle deadline. The table gives peak guest cycles, not averages.
The third column counts only aligned blocks with renders but no start
or first pitch. The last column tests a separate cold chord on one track.

| Change from integer reference | Aligned | Aligned without starts or first pitches | Rolled | Cold eight |
|---|---:|---:|---:|---:|
| None (`912c06c`) | 509,708 | 414,732 | 433,553 | 414,867 |
| Read both reed sine values earlier | 516,901 | 421,670 | 439,311 | 417,597 |
| Carry the next pickup lookup | 524,704 | 429,798 | 445,812 | 423,264 |
| Cache a second tremolo gain row | 491,562 | 418,877 | 426,028 | 417,001 |
| Specialize the noise plateau | 517,778 | 420,836 | 436,682 | 417,223 |
| Narrow the wet speaker arithmetic | 511,801 | 419,741 | 435,336 | 416,123 |

**Reject all five changes.** Only the second tremolo row lowered both
eight-track peaks. It still missed the aligned target by 85,214 cycles.
It also raised the cold peak and increased the aligned blocks above target
from 16 to 17. Three fresh pairs at each density gave the same result:
both engines met the target through five aligned tracks and six rolled.
These limits apply to this pattern, not to the OP-XY in general.
The speaker change helped at Speaker 90 (560,730 to 542,495 cycles)
but cost more at Speaker 0, the setting in the table.

The reference needs to save 103,360 cycles at the aligned peak. Fourteen
of its 16 blocks above target had no start or first pitch. The worst of
those still had eight voices in the attack ramp and exceeded the target
by 8,384 cycles. These peaks came from different blocks. Subtracting them
does not measure the cost of an attack.

### What changed before Play

All five trials matched the reference samples on identical host inputs.
The firmware schedules differed. With the second tremolo row, the first
pitched callback after Play came 0.975 ms later with profiling on and
0.930 ms earlier with profiling off. Neither comparison measures audible
latency on the device.

The [follow-up study](reports/2027-01-02-wurli-deep/README.md) included a
layout test with fixed DSP and Play inputs. An identical rebuild reproduced
the timing and audio. Moving the read-only data by 32 bytes changed the
event order **before Play**.
On the aligned pattern, the first nonzero stereo frame came 88 frames later
with profiling on and 87 frames earlier with profiling off. This shows
sensitivity to layout. It does not identify the cause of each timing shift.
Do not subtract a fixed correction from a trial.

### What the engine can change

At the 509,708-cycle aligned peak, Wurli rendering accounted for
254,957–257,015 cycles. Closing the gap through rendering alone would
require a 40–41% cut at that event. The trace left 226,398 counter
increments unassigned. Do not count them as SDK overhead.

In the aligned pattern, **settled blocks** peaked at 383,868 cycles,
below target. These blocks had renders but no starts, first pitches,
pending notes, unfinished attacks, remaining noise or voice handoffs.
The separate eight-track held-note test with matched velocities still
reached 408,748 cycles.

**Reject all four new changes.** The reed cursor lowered the aligned
peak to 504,259 cycles but moved the first sound three frames earlier.
Both pickup changes raised the peak. Reusing eight voices’ second blocks
cut one event from 414,732 to 288,986 cycles. Filling the cache raised
an earlier block to 422,986, the new peak without starts or first pitches.
The rolled test had no valid pair for this change. A simulated single
row of attack gains had no playback hits, so we did not build a ramp cache.

All four changes matched the host reference on identical inputs but
changed playback timing and audio. Reversing the boot order reproduced
all 48 failed comparisons. See the [rejected approaches](reports/2027-01-02-wurli-deep/DEAD-ENDS.md)
before repeating a loop or cache experiment.

### Next test

These timings apply only to the historical SDK integration. Open-XY
`b5128e8` rejected the display interface used in that study. The
[current build](README.md#build) supports the newer interface.

1. Establish a fresh playback reference with the measured machine source and a fixed SDK and layout before comparing DSP changes.
2. Compare event order from boot and the first nonzero stereo frame after Play, with and without profiling. Keep the original audio timing.
3. Measure the overlapping notes, unfinished attacks and settled voices separately. Include cache fills, misses and any new worst block.

Earlier Apple Clang host estimates ranged from 8,300 to 66,200 instructions
per voice per 64 frames. That range settled neither threshold. The three
follow-up estimates for the integer reference were 16,300, 16,100 and
16,100. All exceeded the SDK recommendation of 15,000 and the project
goal of 13,000. These are not device cycles.

See the [Blackfin+ and Open-XY references](reports/2027-01-02-blackfin-references.md)
for the block timer, loop scheduling and limits on reuse across voices.

## Earlier work on main

The historical baseline below is `1e095b3` on `perf/wurli-fixed-strike`. The
[eight-track comparison](WORKLOG.md#eight-track-playback) tested a new
render loop and expanded the first-block cache from eight to 16 entries.
The [next exact build](WORKLOG.md#expression-and-quiet-tails) cleared the
remaining stress onset in emu-xy. The separate −90 dB fade brought it back
and did not reduce average load. Keep the natural tails. The original plan prioritized
OP-XY measurements of new chords and retriggers over further approximations.

### What the baseline tells us

- **First chord:** In [50 timed emu-xy comparisons](WORKLOG.md#timed-comparison), affected attacks fell from 46 to 2 out of 836. Both remaining attacks opened altered-pitch 3+3+1+1 patterns, one rapid and one spaced. The reported solo-track problem still needs a device capture.
- **Repeated chords:** This baseline remembered 16 strike responses and eight first blocks. [Matching attacks got cheaper](WORKLOG.md#sound-and-cost). Misses can cost more. A larger cache cannot supply a combination it has never seen.
- **Sustain:** The SDK host estimate at the heaviest setting was about 22,200 instructions per voice block. Reaching 15,000 would require about 32% less work by that measure. Neither number measures a device deadline.
- **Release:** In the [rapid 4+4 comparison](WORKLOG.md#isolating-the-track-envelope), the stock M2 Amp release changed how many old voices occupied slots. Keep Wurli Decay separate. Do not shorten saved releases to improve a score.

Keep eight voices, all 127 strike velocities, adjustable Auto Vel Sens and the five-mode reed model. Preserve live bends, locks and saved controls. Do not trade away notes to meet a CPU target.

## 1. Find the expensive block on hardware

Compare the affected solo track with a clean solo track on the same profiling build. Record the project settings, machine and SDK revisions, layout, OS digest and profiling options. Keep the playback build separate.

1. Play isolated notes and chords after silence. Repeat the same notes, then change pitch or touch to force misses.
2. Compare the rapid and spaced 3+3+1+1 patterns. Run 4+4 with short, inherited and long Amp release. Change only one setting per run.
3. Record worst block time, late, repeated and dropped blocks, and governor cuts. Match counters to the audible events. Compare several passes, not just averages.

If the first strike fails, start with strike setup and block zero. If only overlapping notes fail, start with the sustain loop. If a click has no matching deadline miss, inspect the audio and voice transitions before changing the CPU budget.

## 2. Reduce work without changing samples

The [strike experiments](README.md#strike-experiments) supersede the first proposal below.
The [follow-up study](reports/2027-01-02-wurli-deep/README.md) tested specific
loop and cache changes under proposals 2 and 3. Read the
[rejection reasons](reports/2027-01-02-wurli-deep/DEAD-ENDS.md) before choosing a variant.
The table describes hypotheses, not measured savings.

| Priority | Experiment | Benefit to test | What could invalidate it |
| --- | --- | --- | --- |
| 1 | **Uncached strike math.** In [the excitation calculation](strike.h), separate hammer dwell from velocity gain. Try precomputing exact dwell factors for common misses. | Fewer divisions and exponentials on new chords. | Pitch cancels algebraically only outside the dwell clamps. Float rounding can still change a Q31 sample. Test both clamp boundaries, off-grid pitches and intermediate touch values. |
| 2 | **Blackfin sustain loop.** Compare compiler output for small changes to inline fixed-point arithmetic, oscillator updates and envelope updates. Shorten the lifetime of temporary values. | Fewer register spills and memory accesses per active voice. | Check code size and stack traffic against actual timing. Preserve signed rounding, silent-mode phase, ramp endpoints and per-sample bends. Do not add assembly to machine code. |
| 3 | **Cache hit rate.** Count strike and first-block hits separately. Trace evictions on alternating tracks before changing capacity or replacement order. | More reuse on repeated chords with different accents or locks. | Include lookup, copy and miss costs, plus shared memory growth. Never relax the [match conditions](README.md#how-strikes-work). Compare warm and cold output after a restart. |
| 4 | **SDK memory placement.** Test code and table placement independently on the device. Keep compiler flags and layout otherwise fixed. | Better locality during first-block reads and sustained playback. | An emulator cannot establish hardware cache behavior. Reject a gain that moves stalls to another track or exceeds the memory budget. |

## 3. Test timing headroom separately

Compare the optimized engine with SDK `output_slack` off and on. Repeat the same first chords, rapid retriggers and USB tests. Measure added input-to-audio latency as well as damaged attacks.

One 64-frame block at 44.1 kHz adds about 1.45 ms when armed. This buys time, not CPU savings. Keep it optional unless the device results justify the latency. Do not combine it with a DSP change in the first comparison.

## 4. Consider sound changes only for a measured shortfall

These alternatives are outside the bit-exact plan. The [−90 dB trial](WORKLOG.md#expression-and-quiet-tails)
failed. Keep natural tails. Any new sound tradeoff requires separate approval.

| Order | Experiment | Potential benefit | Sound risk and test |
| --- | --- | --- | --- |
| 1 | **−90 dB upper modes.** Keep all modes for at least 15 ms. Then fade each upper mode below the threshold relative to that note’s initial fundamental amplitude. Skip it only after the fade. Never drop the fundamental. | Less work on long tails and overlapping releases. | A quiet reed signal can still affect the nonlinear pickup. Measure the final output across keys, velocities and chords. Check each fade boundary. |
| 2 | **−80 dB comparison.** Change only the threshold. Compare with both −90 dB and the unmodified engine. | Earlier savings if too few modes cross −90 dB in time. | Greater risk of losing brightness. Reject without a clear additional timing benefit and listening approval. |
| 3 | **Simpler tremolo.** Try fewer gain evaluations with interpolation. | Less sustained per-sample work. | Check phase, modulation depth and audible steps at both rate limits, during automation and on retriggers. |
| 4 | **Reduced-rate envelopes.** Extend the interval between decay updates and interpolate between them. | Fewer updates across active modes. | Compare soft tails, decay slopes and note endings. Listen for stepping and changes in articulation. |
| 5 | **Shared speaker processing.** First establish whether the SDK exposes a suitable per-track mix point. Compare one filter pair per track with the per-voice path. | Avoid duplicate filtering on dense chords. | Summing, rounding, saturation and gain order can change the sound. Test mixed accents, independent tracks and a held note swept from dry to wet. Preserve filter history even at zero mix. |
| 6 | **Simpler pickup.** Isolate one approximation at a time. | Lower nonlinear processing cost on every voice. | High risk to bark and touch. Compare soft-to-hard velocity sweeps, pickup extremes and loud chords for distortion or clipping. |
| 7 | **Adaptive harmonic count.** Only proceed with a reliable load signal. Protect attacks and louder voices. Fade quiet upper modes on older notes first. Restore them smoothly as load falls. | Limit peak work without cutting notes. | Account for monitoring and transition cost. Cycle above and below the trigger. Reject pumping, clicks, phase jumps or repeated switching. |

## What counts as an improvement

- **Exact changes:** Require identical raw Q31 output against the baseline, including legacy words. Repeat the [PCM and state checks](WORKLOG.md#sound-and-cost) for bends, delayed pitch, evictions, restarts and dirty voice slots. Reject any mismatch.
- **All changes:** Time setup, block zero, blocks 1–9 and sustained blocks separately. Report memory and worst-case costs alongside medians. Replay the sequencer and USB matrix. Count affected onsets, including partial 64-frame repeats. Reject any newly damaged onset even if the total falls.
- **Sound changes:** Measure differences after the pickup and speaker. Compare level-matched recordings of solo notes, accented chords and overlapping releases. Require a repeatable device benefit and explicit listening approval. No threshold proves inaudibility.
- **Adoption:** Rebuild the same candidate independently. Repeat the affected and clean device cases. Record the exact inputs, results, tradeoffs and decision in the worklog. Keep the previous build available for comparison.

## What not to repeat unchanged

The [four-pattern comparison](WORKLOG.md#alternatives-tested) used **56 starts**, not the full 836. The reference flagged 24.

- Caching five phase increments still flagged 24 and increased code size and stack references. Keep per-sample bends.
- SDK `fast_helpers` alone still flagged 24. `output_slack` alone flagged zero on that reference. That does not prove the optimized engine needs it.
- Reusing eight first blocks alone flagged nine. The combined changes flagged one. Keep the combined baseline rather than attributing the entire gain to the cache.
- Do not cache decoded Shift rows in Wurli. Only the SDK can distinguish a retained row from a new lock. A voice governor or shorter release changes playback rather than making the engine faster.
