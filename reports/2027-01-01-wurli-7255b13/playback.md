# OP-XY sequencer playback, 2027-01-01

**The sequence mattered more than the track count in the three-track comparison.** Tracks 1, 2 and 3 met every deadline. Substituting track 4 for track 3 produced 34 late blocks. The four-, five- and six-track runs overloaded even with Speaker at zero. There is no single safe track count in these measurements.

## Same sequence, different engines

Track 4 played two alternating six-note chords, with the other tracks muted. The player switched engines without changing the sequence or tempo. All three watches started with a voice budget of 24+3, showed eight active voices in every reading and recorded no late, repeated or dropped blocks. The voice count is device-wide, not a count of keys held.

| Run | Engine | Worst block (cycles) | DSP period used |
| --- | --- | ---: | ---: |
| 10 | Wurli | 333,518 | 57.5% |
| 11 | Stock EPiano | 241,974 | 41.7% |
| 12 | Stock Simple | 235,932 | 40.6% |

Wurli's peak exceeded EPiano's by 91,544 cycles (15.8 percentage points) and Simple's by 97,586 cycles (16.8 points). These are differences between whole-device maxima, not isolated engine costs. Each engine ran once. The peaks need not fall on the same note or block.

The separate [single-voice sweep](report.md) also shows a gap. In the stock midpoint workload, the mean / peak percentages of the **580,352-cycle benchmark budget** were Wurli **3.821 / 7.660**, EPiano **1.593 / 2.106** and Simple **1.599 / 2.121**. Those figures include the voice's oscillator and filter. They do not use the live sequence or measure the whole project. Do not multiply the single-voice peaks by the active count.

## Where playback failed

The player added tracks during run 01 and changed Speaker. The player reported audible dropouts and voice stealing around run 02. The exact track count then is unknown. Runs 03–08 used the same programmed patterns with Speaker at zero, changing which tracks played. Run 09 replaced track 4's original pattern with six sustained notes on one step. Runs 10–12 used the alternating chords above.

| Run | Playing | Start budget | Active median / max | Worst cycles | Peak | Late | Repeated / dropped | Voice / tail kills |
| --- | --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 01 | 1 through 4, added in stages | 24+3 | 6 / 18 | 550,954 | 94.9% | 0 | 0 / 0 | 0 / 2 |
| 02 | Dropouts, track count uncertain | 13+1 | 13 / 22 | 757,404 | 130.5% | 20 | 20 / 20 | 20 / 7 |
| 03 | 1–6 | 24+1 | 15 / 25 | 842,958 | 145.2% | 37 | 38 / 38 | 30 / 8 |
| 04 | 1–5 | 24+2 | 13 / 20 | 844,694 | 145.5% | 45 | 45 / 45 | 32 / 0 |
| 05 | 1–4 | 24+3 | 13 / 19 | 830,334 | 143.0% | 38 | 38 / 38 | 31 / 0 |
| 06 | 1, 2, 3 | 24+3 | 10 / 18 | 498,315 | 85.8% | 0 | 0 / 0 | 0 / 0 |
| 07 | 1, 2, 4 | 24+3 | 11 / 14 | 628,488 | 108.3% | 34 | 40 / 40 | 0 / 0 |
| 08 | 4 alone, original pattern | 24+3 | 4 / 7 | 570,608 | 98.3% | 0 | 0 / 0 | 0 / 0 |
| 09 | 4 alone, sustained chord | 24+3 | 8 / 8 | 330,842 | 57.0% | 0 | 0 / 0 | 0 / 0 |

Two observations narrow the next investigation:

- In run 07, all 34 late-block timestamps fell within 3 ms of a half-second grid anchored at the first miss. The device repeated and dropped blocks without governor kills. A governor cut is not required for this failure.
- In run 08, the three successive record peaks above 97% fell between voice readings of 1→7, 1→7 and 1→5, about 200 ms apart within each pair. This suggests bursts of starts. The readings cannot distinguish simultaneous notes from close retriggers or show which release tails were still sounding. The monitor started during playback, not at the first note.

## Measurement boundaries

OP-XY OS 1.2.1, Wurli `7255b13286c7e0f4f3e653ddb39df0f400e73480`, the same Wurli-only diagnostic as the [catalog record](catalog-cpu.json). The build used Open-XY staging `85c637cbde6b859b80170fa17755c3b5820231af` with local integration, profiling, sweep and late counters enabled, mix benchmark off. XY Forever booted it once. Playback followed the synthetic sweep in that session, not a clean restart. No output slack was delivering blocks.

The [playback time series](playback.csv) contains 3,567 DSP readings across the 12 watches. `run` matches the tables. `elapsed_ns` starts at the first host reading of each watch, not the start of the pattern. The remaining columns use the SDK counter names, with false and true encoded as 0 and 1. Read cumulative totals from the last row of each run. Do not sum the rows. `active` counts stock voice allocations, including releases, not calls to Wurli.

Each run used a separate `sdk.py profile late --watch 60 --out <fresh-directory>` capture. The watch resets counters, not the governor's voice budget. The budget column shows base plus extra voices at the start. Peak is the maximum block time divided by the **580,498-cycle live period**, not average load. Active counts use all 297–298 DSP readings per run, not the once-per-second console summaries. The late and output counters measure different events. Voice kills count governor budget cuts that terminated voices; tail kills are separate. Neither measures every form of note stealing.

Track settings come from the player. The counters contain no note events, audio, cache statistics or per-function timings. Raw captures stay private. See the [SDK counter definitions](https://github.com/etcetc000/open-xy/blob/85c637cbde6b859b80170fa17755c3b5820231af/docs/profiling.md#late-blocks-while-you-play) and the [next tests](../../OPTIMIZATION_ROADMAP.md#1-find-the-expensive-block-on-hardware).
