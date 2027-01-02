# Wurli overlapping notes: keep integer A

None of the four machine edits qualifies. Do not combine them or apply a speed correction for firmware layout. Rollback is simply the unchanged `integer` source (912c06cdc34b568ea2a0ef710d0f9549ba34767d, DSP 1e1059e9384a783a99396d687539d6c923426609). No machine edit was applied to the owner’s workspace. See [the published guide](https://github.com/wSzki/op-xy-wurli/blob/048d288ecda60953f3a4c3a05be466ed1fa046c1/reports/2027-01-02-blackfin-references.md), [MANIFEST.md](MANIFEST.md) for replay and [ACCOUNTING.md](ACCOUNTING.md) for the timing proof. The data release omits private build inputs and raw captures.

## Playback

Historical profiled links only. Whole-block metric 14, guest cycles. Deadline 580,498; goal ≤406,348. The first six numeric columns refer to aligned eight-track playback, except as labeled. “No start” excludes first pitches too, but not unfinished attacks. Settled excludes those, pending notes, remaining noise and handoffs. Onset is the first nonzero stereo frame relative to Play, not a callback timestamp.

| Link | Peak | Gap | p99 | No start | Settled | Breaches | Rolled peak | Cold eight | Aligned onset |
|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|
| A | 509708 | 103360 | 383802 | 414732 | 383868 | 16 | 433553 | 414867 | 497 |
| Cursor | 504259 | 97911 | 379298 | 412231 | 381205 | 14 | 429435 | 409835 | 494 |
| Cap | 525440 | 119092 | 392635 | 426545 | 392931 | 30 | 446517 | 422933 | 450 |
| Law | 512879 | 106531 | 385340 | 420686 | 385918 | 22 | 436403 | 416450 | 539 |
| Continue | 511944 | 105596 | 383682 | 422986 | 385576 | 9 | unpaired | 415262 | 407 |

A’s historical primary and cold spreads were zero. The settled maximum already clears the goal. The no-start maximum does not: eight voices there were still ramping. The aligned, rolled, no-start and cold gaps are independent; do not subtract maxima to estimate attack cost. Cold eight tests one track, not eight. All four edits moved the output and changed playback PCM. That alone blocks each edit, regardless of whether the changed clock arose from layout or DSP execution. Padded unchanged code shifted output before any candidate was introduced. A′ was identical. The layout control is a warning, not a way to subtract 88 frames or 27 cycles from an observed result.

All 48 comparable-contract screens failed their playback guards. Fresh reverse-order boots reproduced all 48 failures, including the clock shifts, both directions of event matching, the output and the cycle measurements. This is 184 distinct boots, not 192: some original compiler screens share a fresh reference. Every individual reversal used four separate boots. All simultaneous onset groups and note order were preserved. None of the 48 pairs had a change in late, repeat, skip, overrun or governor counters. Absence of those errors does not establish musical equivalence.

**Density, A only.** Fresh lower ladder plus the frozen eight-track control. One track common. Aligned stays within target through five tracks; rolled through six. A candidate cannot earn a density improvement from its eight-track screen. No edit cleared the prerequisite for the repeated full candidate ladder.

| Tracks | 1 | 2 | 3 | 4 | 5 | 6 | 7 | 8 |
|---|---:|---:|---:|---:|---:|---:|---:|---:|
| Aligned | 238023 | 301940 | 340558 | 365666 | 376992 | 425227 | 454969 | 509708 |
| Rolled | 238023 | 292476 | 331928 | 347525 | 363139 | 381108 | 423462 | 433553 |

## What changed at the measured events

- Cursor saved 5,449 at the matched aligned maximum and 5,421 at the matched no-start event. The new no-start maximum saved only 2,501. The moving-pitch control’s no-start maximum rose 6,574, even though the matched reference event fell by 29. That control had no frozen spread. The earlier output alone disqualifies Cursor.
- Cap removed 960 SP stores from the aligned pickup path but added 1,920 SP loads. Including the exit, pickup issued 59,505 packets versus 54,600. The aligned peak rose 15,732. Law issued 53,805 including its pass but added 975 loads and 960 taken jumps relative to A. Its aligned peak rose 3,171. Neither won. Static body size did not predict the whole block.
- Ramp never hit during playback. No implementation. Continue’s eight cross-owner hits cut the matched no-start event from 414,732 to 288,986 (−125,746). The preceding eight fills cost 413,599 → 422,986 (+9,387) and became the new no-start maximum, 8,254 worse than A’s maximum. The matched peak had no such reuse and rose 2,236. In both boot orders, 12 breaches disappeared, four remained and five new ones appeared: 16 → 9 net. Actual mapped blocks changed from 41939/42630/43319 to 41938/42629/43318. The independent continuation observer saw eight fills and eight hits; the ninth, older render is not a hit. A repeated slot alone is not proof of reuse.
- Continue rolled has **no hard pair**. Independent closed recordings show 433,553 and 433,149, no-start 387,428 and 389,867, first nonzero 497 and 407. Both recording orders reproduced each observation. No common idle interval in the allowed padding, so no speed credit. No nominal-window adjustment.

## Cost ownership and scheduling

On A’s aligned peak the engine render subtree accounted for 254,957–257,015 cycles, adapters 13,904–13,912 and compatible SDK attribution 10,917–250,419. The independently bounded intervals overlap. Of the raw increments 226,398 could not be assigned and 4,330 were IRQ. The unassigned work cannot be called SDK overhead. Removing the 103,360-cycle gap entirely within the engine would require about 40–41% of that subtree. That is a necessary reduction at this event, not a demonstrated opportunity. ACCOUNTING.md details 60,635 reconciled intervals, 387 selected rows and the treatment of uncertain ownership.

The independent memory model matched the ordered logical events, not absolute block IDs. Its cycle scale is not metric 14. On the overlap the A/Cursor/Cap/Law engine issue totals were 194,792 / 190,389 / 200,066 / 194,306. Cursor reduced 736 actual upper pairs from 19,136 to 14,720 issues, with hardware loop retained and no parallel multiply. The fundamental had 480 trips and grew by one static issue. The independent native oracle passed 84 vectors, 180 calls and 4,098 dynamic witnesses: scalar → packet issues 625 → 497 for upper and 776/840 → 648/712 for pickup law. These private kernels measure scheduling potential, not whole-block speed, portable instructions or hardware timing. Machine assembly remains excluded by policy.

## Fidelity, resources and limits

The four isolated host executables each matched A across 95 distinct chronological inputs (6,653,275 calls; 2,608,083,800 output bytes per comparison), including the normal projections. This proves equal samples and serialized state for matching inputs. It does not override unequal playback. The fixed corpus, all 148 production sound checks, machine tests, edge cases and UBSan passed. Continue’s independent state test exercised 165 cross-owner hits, 93 negative keys and subsequent calls. See `universe-*.jsonl`, `host-*`, `continue-tests/differential` and `all-closed-histories.json`.

Both link modes retained 532-byte engine and 680-byte callback bounds. The Law helper’s 8-byte save was independently resolved, not ignored. Continue adds 5,696 shared bytes and 36 pool bytes before placement. A’s observed 1,204 / 608 / 460 bytes for block / adapter / engine are nested and are not candidate high-water marks. Device task floor and interrupt reserve are unknown.

A: Apple 16,300 / 16,100 / 16,100 estimated instructions per voice per 64 frames. Both 15,000 and 13,000 fail. GCC 13,500 / 14,200 / 14,800 is diagnostic only. No surviving candidate required serial SDK estimates, combination, full normal stack or full audio stress qualification. Do not transfer the prior fixture results: the historical pitch fixture had two tail kills and the irregular fixture 12 silent nominal holds. No new 352-attack or 2,248-stress-start pass is claimed.

Stock staging b5128e8 rejected the unchanged display interface. All playback evidence is historical integration only. No install, current-SDK validation, publication, hardware access or hardware qualification.

## Evidence map

The whole-block results, including individual held/restruck controls, cohort ages, counts, straddlers, cold controls, censored ends and matched events, are in `{clean,fp,fl,ls,st,jt,gt}-summary.jsonl` and `ba-{c,p,l,ls,t}-summary.jsonl`. Consult the corresponding `*-screen.jsonl`, `*-pair.jsonl` and `*-censor.jsonl` for event details. `compiler-abba.jsonl`, `speaker-abba.jsonl` and `continue-abba.jsonl` bind the 32 + 1 + 15 reversed comparisons. The raw rejected rolled pair, `rolled-diagnostic.jsonl`, `ba-rolled-diagnostic.jsonl` and `rolled-repeats.jsonl` are separate. `scale-profile.jsonl` supplies the lower ladder. `actual-loops-*.jsonl` applies to A, Cursor, Cap and Law only. `model-Continue/{Fill,Post}.json` and the corresponding `*-score.jsonl` give the independent cache path witnesses. `runs.jsonl` identifies each original runner input and artifact. `run-links.jsonl` links the runs to evidence; inclusion does not imply acceptance.
