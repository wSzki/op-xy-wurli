# Wurli overlapping notes: what not to repeat

**Keep integer A as the experimental reference.** All four machine changes moved the first nonzero output frame and changed playback samples. None qualified, so no combination was tested. A fifth idea, Ramp, had no playback hits in the reference histories. It never reached a machine trial.

See [DECISION.md](DECISION.md) for the comparisons, [ACCOUNTING.md](ACCOUNTING.md) for cycle ownership and [MANIFEST.md](MANIFEST.md) for build and recording controls. All playback figures below come from the historical emulator integration, not current staging or hardware.

## What the four changes actually bought

The target was at most 406,348 guest cycles per block, below the 580,498-cycle deadline. A peaked at 509,708 on eight aligned tracks and 433,553 on eight rolled tracks. Three reference boots gave zero spread on each primary case. A breach means a block above the target, not necessarily a missed deadline.

The aligned peak without a start or first pitch was 414,732. Eight voices were still in their attack ramps. The settled peak was only 383,868. These are different blocks. Subtracting their maxima does not measure attack cost. Cold eight is a separate **one-track** test.

### Cursor: less work, different playback

The output cursor cut the flat upper pair loop from 26 to 20 issues. The hardware loop remained, without a parallel multiply. The fundamental loop grew from 47 to 48 issues. The aligned peak fell by 5,449 to 504,259, still 97,911 above target.

The matched no-start event saved 5,421 cycles, but the new no-start maximum saved only 2,501. With moving pitch, the matched event saved 29 while the maximum rose by 6,574. That control lacked a frozen spread. The aligned output started three frames early, enough to reject the change independently.

**Retest only if** a different schedule preserves output timing and addresses the moving-pitch maximum. Compare the new worst block as well as the old one.

### Cap: fewer stores, more loads

Carrying half the pickup capacitance removed 960 stack stores but added 1,920 stack loads on the aligned path. Including the exit, pickup issued 59,505 packets against 54,600 for A. The aligned peak rose by 15,732 to 525,440.

**Retest only if** a different register allocation reduces total traffic, including the final state update. Removing the same store is not enough.

### Law: a smaller recurrence omitted the new pass

Moving the pickup lookup into a separate pass left 101 static issues in the recurrence alone. Including both passes, pickup issued 53,805 packets against 54,600 for A, with 975 more loads and 960 more taken jumps. The aligned peak rose by 3,171 to 512,879. The counts do not establish which instructions caused the increase.

**Retest only if** a different loop arrangement reduces work across both passes and the call boundary. Include the helper's register saves even when the compiler reports zero stack use.

### Continue: the fill became the new worst case

Eight verified cross-owner hits reduced the matched no-start block from 414,732 to 288,986. The ninth, older render was not a hit. The preceding eight fills raised their block from 413,599 to 422,986. That became the new no-start maximum, **8,254 worse** than A's. The aligned peak had no matching reuse and rose by 2,236 to 511,944.

Twelve breaches disappeared, four remained and five new ones appeared. The net count fell from 16 to 9, not to 4. Continue also added 5,696 shared bytes and 36 pool bytes before placement.

**Retest only if** a new design lowers the fill peak without shifting that work to another busy block. Verify actual hits across owners, not repeated slot numbers. Include misses, replacement and the uncovered aligned peak.

**Rolled exception: no paired result.** Continue began the next block 1,228,692 ns after the nominal end. A committed at 1,233,202 ns. No common idle interval appeared within the permitted 8 ms extension. This was not merely a coarse sampling grid. Independent closed recordings in both orders gave peaks of 433,553 for A and 433,149 for Continue. Their no-start maxima were 387,428 and 389,867. Different stop times preclude speed credit. A new pair needs a proven common stop, not a shifted scoring window.

### Ramp: no playback opportunity, not a failed implementation

The single-row onset gain census covered 25 histories including replicas and 1,738,274 renders. It found no playback hit. Matches before Play and simultaneous ramps do not establish identical gain sequences. Reconsider this cache only after an exact cross-owner match survives intervening calls at an over-target playback event. There is no measured Ramp speed or sound result.

## Why equal host samples did not rescue a change

Each candidate matched A's samples and serialized state on 95 identical input histories covering 6,653,275 calls. Playback asks another question: did the listener receive the same samples at the same time after Play?

| Aligned playback | A | Cursor | Cap | Law | Continue |
|---|---:|---:|---:|---:|---:|
| First nonzero stereo frame after Play | 497 | 494 | 450 | 539 | 407 |

All 48 comparable pairs failed playback checks. Fresh boots in reverse order reproduced all 48 failures. Shared initial references make this 184 distinct boots, not 192. Note order and simultaneous groups stayed intact. Late, repeat, skip, overrun and governor counters did not change. Neither fact establishes identical playback. Do not shift recordings to hide an onset change.

### Layout alone can move the output

An identical relink reproduced A. A second control moved the grouped read-only voice data by 32 bytes without changing the input objects or code locations. Its first observed timing and event-order differences preceded Play in both builds. They identify where the recordings first differed, not the instruction responsible.

| Output onset shift from A, in frames | Aligned | Cold eight |
|---|---:|---:|
| Profiled | +88 | +88 |
| Normal | −87 | −88 |

The earlier Trem comparison also reversed direction between builds. That does not prove padding caused Trem's shift or explain any candidate's shift. The layout control changed profiled peaks by +27 aligned, +3,697 no-start and +71 cold. **There is no layout correction to subtract.** A causal claim needs evidence from boot through output publication and consumption in both builds. A DMA read alone does not identify which callback supplied the samples.

## Measurements that cannot support a decision

- **SDK compatibility.** Stock staging `b5128e8` rejected the unchanged display in both builds. Its screen input lacked `hasHeldPitches()` and `pitchHeld()`. Separately, the machine did not opt into experimental strike velocity. Source inspection indicated a default of 127, not a recorded playback result. The historical handle layout also differs. A new SDK comparison needs a compatible display, verified velocity delivery, new observer bindings and a fresh baseline. These results do not test later staging `a8b4de2`.
- **Build inputs.** The replay catalog failed stock validation. The builds used the SDK's verified default instead. Filesystem metadata also polluted discovery, exceeded the preview manifest limit and failed header decoding. Only verified metadata twins were excluded. Those failures measured neither DSP cost nor compatibility. Relocated report paths did not establish a changed executable.
- **Clock conversion.** Scaling the entry-to-wait interval gave 510,020 cycles, not metric 14's 509,708. Use the actual counter reads and stock arithmetic. Neither a constant offset nor separate memory-model cycle counts can repair that estimate.
- **Ownership.** The aligned render subtree accounts for 254,957–257,015 cycles. Closing the 103,360 gap there alone would require about 40–41%. This is a requirement, not a forecast. The 226,398 unassigned raw increments are not an SDK charge. Do not add overlapping upper bounds. A narrower claim needs proof of task resumption, not just a matching stack or interrupt level.
- **Observer coverage.** The first schedule probe missed the active interrupt vector and rejected a valid startup despite audio parity. The corrected controls passed 28 parity comparisons. Deferred translator declines can still count as attempts without execution. Use charged intervals, not dispatch counts, for attribution.
- **Incomplete recordings.** Of 528 captures, 42 had incomplete observers, eight had performance-record gaps and six were endpoint surveys with end-time mismatches. A closed callback with duplicate rounded timestamps also failed cadence checks. Surveys located idle intervals only. Only fresh, closed recordings with valid cadence counted. A valid recording can still fail playback comparison.
- **Unsupported counters.** The compiler loop detector rejected a different pickup branch in Continue. Its empty result is not zero work. Direct fill and hit observations support the cache comparison, not a general loop count.
- **Packet experiment.** A logical-shift bundle advisory disqualified one schedule. The replacement passed 84 oracle vectors and reduced issue counts in isolated kernels. That is not a whole-block or device speed measurement. Machine assembly remains outside project policy.

## What remains untested

A's Apple estimates were 16,300, 16,100 and 16,100 instructions per voice per 64 frames. They missed both 15,000 and 13,000. Lower GCC estimates do not replace that test. No candidate advanced to serial host estimates, the repeated density ladder, combinations or full normal and audio stress qualification. Only A established the target through five aligned tracks and six rolled tracks. Earlier fixture results do not transfer.

Linked bounds remained 532 bytes for the engine and 680 for the callback. Independent review found an 8-byte helper save in Law despite the zero compiler estimate. A's observed block, adapter and engine stack depths are nested, not additive or candidate measurements. Device task limits and interrupt reserve remain unknown. No hardware result follows from these trials.
