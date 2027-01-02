# Integer strikes: eight cold notes met the emulator deadline

**Experimental source only. Use `main` for normal builds.** In timed emu-xy, the first mixed-velocity eight-note chord took 414,867 of 580,498 cycles. The previous grid exceeded the deadline and repeated audio. This result does not qualify the firmware for an OP-XY or resolve the [device dropouts](2027-01-01-wurli-7255b13/playback.md).

## Reproduction and scope

- Reference DSP: `7255b13286c7e0f4f3e653ddb39df0f400e73480`. Previous experiment and rollback point: `perf/wurli-strike-grid` at `6c5d73a7f556692f08c1cf092c100836dbc2a339`. The integer experiment is `perf/wurli-integer-strikes`. Neither experiment replaces the reference.
- OP-XY 1.2.1, Wurli only, Open-XY staging `85c637cb` plus integration `759bd90a`. The local SDK file enumerators ignored paired macOS metadata when reading compiler stack files and checking the payload inventory. No change to generated DSP code or stack arithmetic. Each profile and normal image matched a fresh source rebuild. All six content files and the layout matched the reference. No device operations.
- Play four 16-step bars at 120 BPM, starting 50 seconds after boot. Use the [cold chord recipe](2027-01-01-strike-grid.md#reproduce-the-cold-mixed-chords). Enter notes at Vel Sens 50 and change to 95 **after** programming. Setting 95 before entry warms the attacks and misses the fault. The five-note control uses MIDI 54, 58, 61, 65 and 68 at velocity 100.
- Three fresh profile pairs per row, reference/integer, integer/reference, reference/integer. All three produced the same results and audio hashes within each arm. These deterministic runs test reproducibility, not statistical variation. Grid cells are the [earlier measurements](2027-01-01-strike-grid.md#timed-emu-xy-playback), not extra trials.

Cells give worst playback block in guest cycles / repeat-skip pairs. The last two columns separate the integer build's 99th percentile from its most expensive render block without a start or first pitch. The deadline covers the entire 64-frame block, not one voice.

| Profile case | Reference | Grid | Integer | Integer p99 | Integer sustain peak |
|---|---:|---:|---:|---:|---:|
| Five, sensitivity 95 | 630,406 / 1 | 453,088 / 0 | 305,460 / 0 | 245,026 | 274,510 |
| Five, sensitivity 50 | 277,489 / 0 | 275,828 / 0 | 276,310 / 0 | 244,412 | 276,310 |
| Cold mixed six | 733,236 / 1 | 518,151 / 0 | 339,807 / 0 | 245,606 | 285,765 |
| Cold mixed eight | 935,265 / 1 | 653,500 / 1 | 414,867 / 0 | 249,021 | 300,281 |

All starts reached pitch. Note order, incoming and rendered velocity, controls, first pitch vectors, onset offsets, phase and start-to-render block delays matched. The first eight attacks were fresh, the next 24 restored. The reference repeated part of the first attack at a lag of 64 frames in each noncentral case. The integer version had no late blocks, repeats, skips, governor cuts or detected copies. The centered profile control matched for all 352,294 shared stereo frames after first sound. Do not expect whole-wave equality when one build repeats and drops audio.

## Sound and resources

The calculated native strike uses integer operations to reproduce the model's rounding. It does not quantize touch or pitch to the nearest table entry. Off-grid pitches still use the five-mode calculation. Gain follows the chosen reed. Centered touch uses the exact MIDI ratio. Adjusted touch uses the binary32 velocity, with the original double calculation near a rounding boundary. No voice cap, release threshold, oscillator removal or preset change.

- [`tests/sound.cpp`](../tests/sound.cpp) compares the independent floating-point excitation and gain against the actual note start for all **820,928** combinations: 64 pitches × 101 Vel Sens settings × 127 velocities. It also forces calculated excitation where the note normally uses a table. Both generated headers reproduced exactly, including 179 two-result filter rows.
- Independent review found that the first off-grid test used a reed with flat gain. The corrected test detunes MIDI 96 by one pitch word and checks sensitivity at center and one word either side, at velocities 1, 64, 95, 105, 126 and 127. It requires the two adjusted results at 64 to agree with each other and differ from center. Both host compilers passed, as did eight Python tests.
- Against `7255b13`, 16 note-start words per combination matched, including the undefined-behavior sanitizer run. The 6,811,632-byte host trace and both recorded five-note input histories matched. So did 69,813,248 Q31 samples with current and legacy control words and 117,440,512 samples of chord PCM. All 20 host benchmark digests matched. Host timings are not device cycles.
- The SDK host estimate was 16,100 with Apple Clang and 13,300 with GCC 16. Only GCC met the 15,000 target. The functional SDK checks used `--no-cpu`, so they do not establish a reliable CPU pass.

| Wurli-only link | Reference | Grid | Integer |
|---|---:|---:|---:|
| Profile allocation, bytes | 949,332 | 1,160,032 | 1,166,512 |
| Normal allocation, bytes | 945,804 | 1,156,504 | 1,162,996 |
| Linked callback frames before helpers, bytes | 148 + 180 | 148 + 188 | 148 + 116 + 168 |
| Conservative callback reservation, bytes | 576 | 584 | 680 |

### Why neither 232 nor 264 bytes is safe to budget

The SDK reports 232 bytes. Its indirect-call analysis considers function addresses in data, but the adapter builds the render address in a register and calls it with its frame live. The 232 bytes fit the 148-byte adapter plus an unrelated 84-byte registration path. The integer compiler records add up to 88 + 60 + 116 = 264 bytes. These do not include all linked frame space and register saves. The previous grid report's 136-byte figure describes one compiler record, not the whole callback.

The linked prologues, live call edges and register destination agree in both modes for all three builds. The integer path reserves 432 bytes across adapter, render and note start. The deepest conservative arithmetic chain adds 36 + 36 + 148 + 28 = 248 bytes. Count the branch that retains its caller, not just the shorter tail call. That puts the integer reservation **96 bytes above the grid**, not 32. This is a static provision, not an observed overflow or a complete task-stack bound.

Observed stack excursions in the normal emulator, in bytes below the named entry:

| Workload and entry | Reference | Grid | Integer |
|---|---:|---:|---:|
| Centered chord, adapter | 328 | 336 | 432 |
| Cold eight, adapter | 576 | 512 | 608 |
| Cold eight, enclosing audio block | 1,172 | 1,108 | 1,204 |

The block value **includes** the callback. On the integer build the eight fresh calls used 608 bytes each and the other 44,032 calls used 264 each. The same-bank minima agreed with the adapter observations. These are witnesses for the executed notes, not worst-case bounds for other patches.

**Hardware gate:** establish the audio task's actual lower stack boundary and deepest stock entry, including any same-stack interrupt saves, context switches and guard. Check the supervisor stack separately. No available margin follows from the SDK's per-routine assembly limit, the boot stack or the cycle deadline. Do not install on the basis of this replay.

## Historical attacks and stress tests

The original timed emulator, without the observer, replayed the [saved fixtures](../tests) against the reference and integer images. The 340 historical attacks are `mt1`, `mt8` and `mt8pitch` (44 each), `mt44r` and `mt3311rpitch` (12 each), `strikes` (56) and `stress` (128). `mt44neutral` adds 12 controls. The USB MIDI patterns used 21 and 84 distinct note-on velocities respectively. The checker found **no affected attacks out of 352** on either image, no unassigned or low-level copies and no jumps. This checks for faults, not equality of complete WAV files. Of 93 screenshots, only the transient position of the number 10 over the Wurli panel differed in `mt3311rpitch` at 27.1 s.

The separate stress matrix used one paired profile replay per scenario, four bars each. Eight-track playback started at 68 s, the rest at 50 s. Each row compares the same programmed events. Starts count notes, not chords. Values after Starts are guest cycles. The attack column counts blocks with first pitch. A and R identify aligned and rolled entries respectively.

| Case | Starts | Reference peak | Integer peak | Integer p99 | Attack | Sustain |
|---|---:|---:|---:|---:|---:|---:|
| Eight tracks A | 128 | 511,411 | 509,708 | 383,802 | 509,708 | 414,732 |
| Eight tracks R | 128 | 434,958 | 433,553 | 372,728 | 433,553 | 387,428 |
| Six every step | 384 | 290,586 | 289,411 | 254,817 | 289,411 | 259,195 |
| Six every second step | 192 | 290,575 | 289,411 | 246,881 | 289,411 | 259,256 |
| Six every fourth step | 96 | 290,571 | 289,411 | 235,111 | 289,411 | 259,303 |
| Long release A | 96 | 298,094 | 296,585 | 266,026 | 296,585 | 290,490 |
| Long release R | 96 | 272,047 | 269,879 | 259,359 | 268,935 | 269,879 |
| Speaker 90 A | 96 | 321,070 | 320,652 | 293,066 | 320,652 | 317,403 |
| Vel Sens 95, Speaker 90 A | 96 | 750,981 | 361,537 | 292,735 | 361,537 | 316,346 |
| Vel Sens 95 A | 96 | 731,494 | 341,602 | 268,280 | 341,602 | 289,018 |
| Vel Sens 95 R | 96 | 491,191 | 297,457 | 261,194 | 297,457 | 270,637 |
| Irregular | 120 | 302,308 | 297,164 | 249,402 | 297,164 | 289,689 |
| Moving pitch A | 96 | 347,204 | 361,205 | 298,919 | 361,205 | 337,047 |
| Fixed pitch offset A | 96 | 329,597 | 332,390 | 266,036 | 332,390 | 290,515 |
| Three rotating chords | 144 | 295,108 | 293,593 | 255,694 | 293,593 | 260,253 |
| Short release A | 96 | 290,565 | 289,453 | 235,106 | 289,453 | 259,621 |
| Aligned | 96 | 290,566 | 289,453 | 235,023 | 289,453 | 260,163 |
| Rolled | 96 | 204,650 | 204,459 | 180,981 | 204,459 | 189,828 |

All 2,248 candidate starts reached pitch. No missing or extra notes, silent attack groups, rail hits, jumps, 64-frame copies, late blocks, repeats, skips or governor cuts. The two aligned Vel Sens 95 cases each produced two repeat-skip pairs on the reference. Speaker was verified at word 1,932,756,480 in the two high-Speaker cases and zero in the dry controls.

**Limits of the comparison:**

- **The cold chord saving is not a per-track saving.** In both builds the one-track chord needed eight fresh strikes together, then 24 restores. Aligned eight-track playback needed no fresh strikes: 16 starts used the native table and 112 restored the first block.
- The eight-track peak fell by 0.3%, from 511,411 to 509,708 cycles. Both peaks included attacks and 15 render calls. For blocks without starts or first pitches, the peak fell by 1.1%, from 419,143 to 414,732 cycles.
- Each eight-track case retained the reference's 119 handoff fades in the same owner and slot order. Those fades are not governor cuts.
- Note order, incoming and rendered velocities, controls, phase, start-to-render delays and first sample offsets matched. Relative start blocks differed in 17 of 18 patterns. The moving pitch test sent control updates every 15 ms. The first render received different pitch vectors on 58 of 96 notes, so it is not an identical-input DSP comparison. The constant pitch control matched vectors but cost 2,793 more cycles at peak. Neither pitch case missed a deadline.
- In the irregular pattern the nominal hold detector flagged 12 silent windows in **both** builds. No Wurli render ran inside any of them. The windows followed the two-step groups at steps 1, 10 and 15. These are not evidence of a new render failure or proof that the sequencer held every nominal gate. Weak spectral bins varied in overlapping, short or bent notes. The start and pitch counts come from callbacks, not a frequency threshold.

## Why one bar starts 64 frames earlier

With profiling disabled, compare a single MIDI 60 and the centered five-note chord for 12 bars each. Play is at guest second 50. Pair each start by order and each owner's subsequent render calls by age. Each run covered 16,606 complete block/wait pairs. No rejected or trailing partial rows. A separate four-bar cold run on each image covered 5,581 pairs. Enabling the observer preserved audio, applied inputs, screens, reports and guest counters against the unobserved emulator. The SDK counters are not present in these normal images.

| Image | First chord block after Play | Relative start blocks across 12 bars, both patterns |
|---|---:|---|
| Reference | 21.342 ms | 0 1379 2757 4135 5513 6891 8269 9647 11025 12404 13782 15160 |
| Grid | 6.943 ms | 0 1378 2757 4135 5513 6891 8269 9647 11025 12403 13782 15160 |
| Integer | 10.911 ms | 0 1378 2757 4135 5513 6891 8269 9647 11025 12403 13782 15160 |

At 44.1 kHz and 120 BPM, a bar is 88,200 frames, or 1,378⅛ blocks. All images advance 11,025 blocks in eight bars. The longer interval falls after bar 1 on the reference and after bar 2 on the experiments. Relative to their own first starts, bars 2 and 10 differ by one block, without cumulative drift. The absolute delay from Play is a separate difference.

The reference and grid step LEDs already differ at unplayed step 2, before the second chord reaches the synth. The same phase pattern occurs with a single note and on the integer image. The original DSP in a profile build can also show the grid cadence. The difference precedes Wurli's callback. The initial transport phase is unexplained. Do not compensate inside the synth.

| Normal comparison | Identical paired calls | Unpaired, left / right |
|---|---:|---:|
| Reference vs integer, 12 bars of five notes | 108,378 | 4 / 45 |
| Reference vs integer, 12 bars of one note | 564 | 0 / 2 |
| Reference vs integer, four bars of cold eight | 43,976 | 8 / 64 |
| Grid vs integer, four bars of cold eight | 44,040 | 24 / 0 |

Paired calls matched for velocity, phase, pending state, onset index, controls, pitch vector, engine samples and post-fade samples. Unpaired calls are outside the shared histories. **Complete playback is not sample-identical.** After aligning the first sound, 274,895 of 1,057,393 shared chord frames differed, starting at frame 88,191. The single-note comparison differed on 6,124 of 1,057,394 frames. Ringing notes continue across the shifted boundary. On the normal cold eight, the reference and grid repeated part of the opening attack. The integer image did not.

## Decision

Keep this as a separate emulator-qualified experiment. No firmware, proprietary images or raw device captures accompany the source. The next performance target is the overlapping eight-track workload, not shorter tails. Before any device trial, close the stack gate above. Before a merge, compare the same projects on hardware using both recorded sound and deadline counters.
