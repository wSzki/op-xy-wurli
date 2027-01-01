# Wurli optimization roadmap

## Sustained playback targets

**Next experiment, not a result.** Start a separate branch from `perf/wurli-integer-strikes` at `aeeb9dc`.
Keep the integer strike calculation. The [eight-track replay](reports/2027-01-01-integer-strikes.md#historical-attacks-and-stress-tests)
used no fresh strike calculations. To reduce its cost, measure the work that repeats while notes ring.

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

Before any device trial, [verify the audio task's stack margin](reports/2027-01-01-integer-strikes.md#why-neither-232-nor-264-bytes-is-safe-to-budget).
The emulator cannot establish that margin. Hardware playback and a merge remain separate decisions.

## Original hardware investigation

**Find what changed in the late block.** On the OP-XY, tracks 1, 2 and 4
missed 34 deadlines without a governor kill. Tracks 1, 2 and 3 missed none.

The [playback captures](reports/2027-01-01-wurli-7255b13/playback.md)
measure the whole device. The [hardware sweep](reports/2027-01-01-wurli-7255b13/report.md)
measures one voice. Both used `7255b13`. Neither times individual DSP stages.

The historical baseline below is `1e095b3` on `perf/wurli-fixed-strike`. The
[eight-track comparison](WORKLOG.md#eight-track-playback) tested a new
render loop and expanded the first-block cache from eight to 16 entries.
The [next exact build](WORKLOG.md#expression-and-quiet-tails) cleared the
remaining stress onset in emu-xy. The separate −90 dB fade brought it back
and did not reduce average load. Keep the natural tails. The original plan prioritized
OP-XY measurements of new chords and retriggers over further approximations.

## What the baseline tells us

- **First chord:** In [50 timed emu-xy comparisons](WORKLOG.md#timed-comparison), affected attacks fell from 46 to 2 out of 836. Both remaining attacks opened altered-pitch 3+3+1+1 patterns, one rapid and one spaced. The reported solo-track problem still needs a device capture.
- **Repeated chords:** Wurli remembers 16 strike responses and eight first blocks. [Matching attacks got cheaper](WORKLOG.md#sound-and-cost). Misses can cost more. A larger cache cannot supply a combination it has never seen.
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

Test each change alone. The expected benefits below identify where to measure, not how much time a change will save.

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

Keep these trials separate from the bit-exact engine. Start with quiet tails if older voices compete with new attacks. Stop when the measured problem is solved.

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
