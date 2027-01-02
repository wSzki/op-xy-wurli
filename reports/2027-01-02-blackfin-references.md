# Blackfin+ and Open-XY references for overlapping notes

**Measure the whole block first.** The [eight-track comparison](../OPTIMIZATION_ROADMAP.md#overlapping-notes)
needs a saving of 103,360 cycles at the aligned peak to reach 70% CPU.
A different block, with eight voices still in their attack ramps but no
new start or first pitch, needs 8,384. A change can help one and miss the
other. Neither number tells us how much time belongs to Wurli.

These are tests to run, not measured gains. Use the [integer strike reference][integer]
for comparisons. The SDK links below point to Open-XY `b5128e8` as read on
2027-01-02. They do not change the SDK pin on `main` or describe the exact
build used for the earlier measurements.

## 1. How much time can Wurli save?

Read the [profiling guide][profiling] together with the stock timer notes in
[LateBlocks.hpp][late]. The three measurements answer different questions:

| Measurement | What it tells us | What it cannot establish |
| --- | --- | --- |
| [Host estimate][cpu] | How the portable implementation compares in an isolated host run | Blackfin instruction timing or device CPU load |
| Device catalog sweep | Average and worst voice cost under the synthetic workload, normalized to 580,352 cycles | The time to finish a particular sequencer block |
| Live block timer, metric 14 | Elapsed cycles from block entry through output post-processing | Which voice, SDK function or interrupt used those cycles |

At 400 MHz, 64 frames at 44.1 kHz give a stock period of 580,498 cycles.
Stock marks a block late when its run reaches that period. A late block and
a repeated output buffer are different events. Count both and check skips
and governor cuts separately.

For each expensive block, match the timer reads to the ordered calls from
[VoicePool.hpp][pool]. Count Wurli rendering and its helpers once. Separate
control preparation, silent calls, starts, fades and output handling where
the trace identifies them. Leave interrupts and unidentified time out of
the SDK subtotal. Check the sum against the same block's timer. If the
intervals do not agree, report bounds rather than a percentage.

For example, if Wurli accounts for less than 103,360 cycles in the aligned
peak, removing all of that work still would not close the gap at unchanged
cost elsewhere. Do not subtract the peak of another block to estimate it.

## 2. Where can the compiler overlap work?

[Analog Devices EE-394][ee394], rev. 1, pp. 2–5, describes **one 32-bit
multiply or two 16-bit multiplies per cycle**. Two independent Q31 products
cannot use the two 16-bit paths in one cycle. Keep Q31. Look for arithmetic
that can issue alongside two loads or a load and a store. Addressing rules,
data dependencies and memory bank conflicts can prevent that overlap.
The examples use CCES 2.1.0 on a BF707 EZ-Board, not the SDK's GNU build.

Use the [BF70x Blackfin+ Programming Reference][prm], rev. 1.0, to inspect
the linked instructions. See truncation (2–14), MAC options (2–31), hardware
loops (chapter 4), post-modify addressing (6–6 to 6–7) and the instruction
entries in chapter 8. Check the SDK's [Q31 implementation][q31] for the
exact multiply, saturation and shift semantics. It is a reference, not a
header to include in machine code.

- **Reed:** Check for an existing hardware loop before unrolling. Count issue
  packets, not disassembly lines. Try advancing the output pointer while
  mixing a pair of upper-mode samples. Preserve the decay tick, odd start,
  final unpaired sample, phase wrap and per-sample bend path.
- **Pickup:** The table lookup for one displacement does not need the prior
  feedback result. The network update does. Test a counted lookup pass and
  a forward feedback pass separately from reducing stack traffic. Charge
  the second buffer pass. Never recover a full value by doubling its
  arithmetic half: an odd input loses one bit.

Check the actual loop setup, branch paths, spills, helper calls and stack
use in each linked build. [Open-XY's native routine rules][native] explain
why a host estimate cannot measure assembly. Keep machine changes in C++
under the [Wurli roadmap](../OPTIMIZATION_ROADMAP.md#2-reduce-work-without-changing-samples).
An isolated instruction experiment is not a playback result.

[EE-373][ee373], rev. 1, explains how branch history affects prediction.
Check [BF700–707 anomaly 19000034][errata], list rev. H, before assuming
conditional jump prediction is active. Neither document establishes the
actual OP-XY configuration. Compare identical relinks and a layout-only
change with the same Play inputs before crediting a timing shift to DSP.

## 3. Which work can voices reuse?

Read [buffer ownership][buffers], [voice lifecycle][lifecycle] and the
[SDK rules][rules] before adding shared storage. Count matches in actual
callback order, including fills and evictions. Distinguish a different
voice from a later note that reused the same slot. Never retain a borrowed
buffer or copy one voice's live filter history into another.

| Candidate | What must match | What stays independent |
| --- | --- | --- |
| Attack ramp multipliers | First sounding frame, ramp count, phase, length, increment and blend weight | Each voice's counter, phase, noise and audio |
| First block after a restored attack | The complete reed, shaping and pickup input state, all 64 pitch words, Decay and Bark | Live tremolo, speaker poles, gain, ownership and fades |

A continuation hit needs a valid attack entry. Invalidate it on replacement.
Check the last pitch word, an intervening eviction and a retrigger. Compare
the next two blocks too: equal output now can hide a wrong state update.
The first cold chord cannot benefit from an earlier continuation.

Reject a shortcut if lookup, copying or filling makes the worst block more
expensive. Require identical Q31 samples on matching histories, unchanged
note timing and natural releases, and no lost starts or new damaged attacks.
Confirm any emulator gain on hardware before adopting it.

[integer]: https://github.com/wSzki/op-xy-wurli/blob/912c06cdc34b568ea2a0ef710d0f9549ba34767d/reports/2027-01-01-integer-strikes.md
[profiling]: https://github.com/etcetc000/open-xy/blob/b5128e8345015b9403409c74d2222729d599264a/docs/profiling.md
[late]: https://github.com/etcetc000/open-xy/blob/b5128e8345015b9403409c74d2222729d599264a/sdk/platform/opxy-1.2.1/runtime/LateBlocks.hpp
[cpu]: https://github.com/etcetc000/open-xy/blob/b5128e8345015b9403409c74d2222729d599264a/docs/api.md#cpu
[pool]: https://github.com/etcetc000/open-xy/blob/b5128e8345015b9403409c74d2222729d599264a/sdk/platform/opxy-1.2.1/audio/VoicePool.hpp
[ee394]: https://www.analog.com/media/en/technical-documentation/application-notes/EE394.pdf
[prm]: https://www.analog.com/media/en/dsp-documentation/processor-manuals/ADSP-BF70x_Blackfin_Programming_Reference.pdf
[q31]: https://github.com/etcetc000/open-xy/blob/b5128e8345015b9403409c74d2222729d599264a/sdk/include/opxy/detail/target/blackfin/Q31.hpp
[native]: https://github.com/etcetc000/open-xy/blob/b5128e8345015b9403409c74d2222729d599264a/docs/api.md#native-routines
[ee373]: https://www.analog.com/media/en/technical-documentation/application-notes/EE373v01.pdf
[errata]: https://www.analog.com/media/en/dsp-documentation/integrated-circuit-anomalies/ADSP-BF700_701_702_703_704_705_706_707-Blackfin-Anomaly-List.pdf
[buffers]: https://github.com/etcetc000/open-xy/blob/b5128e8345015b9403409c74d2222729d599264a/docs/machines/synth.md#audio-buffers-and-ownership
[lifecycle]: https://github.com/etcetc000/open-xy/blob/b5128e8345015b9403409c74d2222729d599264a/docs/machines/synth.md#lifecycle
[rules]: https://github.com/etcetc000/open-xy/blob/b5128e8345015b9403409c74d2222729d599264a/docs/rules.md
