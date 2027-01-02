# Historical integer control: cycle ownership

Historical emulator experiment. No OP-XY hardware or current-SDK qualification. Paths name the original evidence, not files relative to this web page. Use [MANIFEST.md](MANIFEST.md) for toolchain pins and environment. Mapping and runs use the historical ABI exclusively.

## Which clock?

`timers.py A-profile/fw A-normal/fw` and `timers.jsonl` trace stock and packaged instructions. Each interval uses the low and high words actually read, not a sampled or presumed latched counter. Metric 14 subtracts eight from the raw counter difference 8c0c6fa4/6 → 8c0c70a8/a. The separately gated late decision uses 8c0c6fb4/6 → 8c0c71ba/c when executed. Neither is the wait call. The old entry/wait interval was 1,275,050 ns (510,020 at 400 MHz); the actual corrected result was 509,708. That difference is not a constant to subtract from other calls.

`pilot-ledger.jsonl` is `python3 -B budget.py "$W/CDebdense8A"` after `--selftest`. `pilot-neutral.jsonl` compares the combined executable (legacy; legacy + schedule; legacy + debits) with its own observer-off run and independent mapping-only reference on the same image. The first schedule pilot is a rejected scheduling source despite passing audio and guest-state parity: it missed the active interrupt vector and rejected a real prepublication startup. Do not transfer that result to the independent debit-only run. The first revision's tier counters count pinned entry attempts, not successful dispatches if a trampoline declines. Use the corrected probe for tier claims.

All 44,100 pilot blocks paired; all 5,512 playback intervals conserved. The 54 selected rows include the busiest 20, every breach and its adjacent blocks, the no-start and settled maxima, plus settled cohort maxima. Ticks are sixteenths of a cycle. Changes of ownership occur after charging the outgoing transfer. Interrupts suspend ownership. A return to the same interrupt level or stack does not prove task identity. The eight-count stock correction cannot be assigned to one context. Independent bounds overlap: never add upper bounds. A modeled wait, parked clock or unexplained counter delta would permit envelope results only.

| Event | Metric | Gap | Render subtree | All adapter contexts | SDK incl. compatible ambiguity |
|---|---:|---:|---:|---:|---:|
| Aligned overlap 41939 | 509708 | 103360 | 254957–257015 | 13904–13912 | 10917–250419 |
| No start or first pitch 43319 | 414732 | 8384 | 171563–171571 | 9082–9090 | 6140–242644 |
| Settled 45082 | 383868 | 0 | 91404–108259 | See ledger | See ledger |

The engine upper bounds exceed the gaps, so neither event rules out an engine-only solution. Neither denominator is exact. The raw aligned partition includes 4,330 IRQ increments and 226,398 unassigned. The latter is not an SDK bill. Of 16 adapter lookups, 15 held a slot and one waited silently. At 43319 there were 24 lookups, 9 held slots, 15 silent, zero waiting. Neither event reacquired within an adapter. At 43319 eight voices were still ramping. The actual settled maximum meets the target.

## Separate memory model

`model-totals.jsonl`, `anchors.jsonl`, `model-A/`: off/on/repeat with the same stimulus, 10 ms warm-up and 20 ms report. All 13 complete blocks matched uniquely for each window. A0 starts at 68504 / 50004 ms; fresh A uses floor(timed start in ms) − 6, giving 68503 / 50003 / 70505 for overlap, cold and no-start. The archived overlap reproduced 314447 modeled engine cycles, including 95502 reed and 75577 pickup, plus 30916 adapter. Fresh A overlap returned 314640, with 95711 reed and 75577 pickup. The no-start window measured 209682 engine (76518 reed, 47327 pickup). The modeled counts cannot be subtracted from the timed ledger or projected onto silicon.

## Corrected observers

`budget-aligned.jsonl` and `budget-cold.jsonl` are the revision on RA with both options. `coverage_cost.py budget-aligned.jsonl budget-cold.jsonl` checks breach neighbors, the top 20 and each maximum against independent mapping-only controls. All 54 and 24 selected intervals reconciled respectively. The aligned peak and no-start bounds above stand. Cold block 29192 cost 414867 (gap 8519), engine 209975–241302, adapter 5387–5395. Cold no-start 300281, settled 269613. See the JSON rows for shares and overlapping bounds. The corresponding accounting review confirmed identical aligned rows with the pilot and exact raw counters; no specific cause assigned to the unowned residual.

Tier limitation: the revision redirects immediate pin declines to the Cranelift tally. Deferred declines (`pin_skip`, no fallback in that dispatch) can still count as pinned attempts even if no guest instruction ran. Do not use dispatch tallies as successful executions, instruction counts or fractional attribution. Use actual charged rows, guest clock words, turn-stub witnesses and the tier-specific binary fixtures (`rev-cpu-tests.log`); this limitation does not add ticks to the ledger. No per-tier performance claims.

`Costs.jobs` and `CostsOff.jobs` (137000 ms history, debit only vs off and legacy; all nine in `cost-neutral.jsonl` passed). `coverage_cost.py budget-aligned.jsonl budget-cold.jsonl cost-ledger.jsonl` → `verified-ledger.jsonl`. Across 11 jobs all 60635 playback intervals reconciled. All 387 requested rows have bounds. Rolled 42025: 433553, gap 27205, engine 198257–200650, compatible SDK 9641–234768. J1/4/8 restruck maxima 238099/363085/411230 versus held 171835/321264/408748. J8 breaches 13 times, Jheld8 once. A held peak still exceeds target by 2400; the held difference is not an attack-cost estimate. Hhold8 has a different stimulus; 408973, one breach. `model-L` diagnostic off/on/repeat triples used the independently bound `cargo-model-layout` (`model-probe`, timing-fetch,data,dma), `WURLI_MODEL_ARM=L`, Overlap/Post/Cold at 68505/74508/50005 ms with timed 41939/46076/29192. All 13 complete blocks per window matched uniquely. Timing guards still prohibit credit.
