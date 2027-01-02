# Wurli: eight-track timing and rejected optimizations

**Keep [integer A](https://github.com/wSzki/op-xy-wurli/commit/912c06cdc34b568ea2a0ef710d0f9549ba34767d) as the experimental reference.** No change qualified for `main`. All four candidates produced the same samples and state as A when given the same host inputs. All four moved the first nonzero audio frame during playback. Reversing boot order reproduced the differences.

The busiest aligned block took 509,708 guest cycles. The target was 406,348, not the hard deadline of 580,498. The engine controlled about half the block. Meeting the target by changing the engine alone would require cutting its work at that event by about 40–41%.

## Reports

- [Decision and results](DECISION.md): peaks, p99, onset, track counts, instructions and memory.
- [Dead ends](DEAD-ENDS.md): what failed, what was never built, and what evidence would justify another test. In particular, the continuation cache made one block much cheaper but moved the worst case to its fill.
- [Cycle accounting](ACCOUNTING.md): counter reads, attribution bounds and layout controls. The unassigned cycles are not an SDK measurement.
- [Run manifest](MANIFEST.md): original procedure, pins, failed attempts, replacement recordings and review findings. Paths and commands refer to the private experiment, not a standalone build kit.
- [Blackfin references](../2027-01-02-blackfin-references.md): background on the processor and SDK, not evidence of playback performance.

These are **historical emu-xy results**, not OP-XY hardware measurements. Stock SDK staging [b5128e8](https://github.com/etcetc000/open-xy/commit/b5128e8345015b9403409c74d2222729d599264a) could not compile the unchanged display. Timings used the earlier integration. The publication checks observed later staging revisions [a8b4de2](https://github.com/etcetc000/open-xy/commit/a8b4de2ea336a85fc8d0f770977883d52269e06f) and [fd87b7b](https://github.com/etcetc000/open-xy/commit/fd87b7bddf02e5a9eb8f498e61a6b7321506c73b). Neither was a test input.

## Reading the logs

| File | Contents |
|---|---|
| [playback.csv](playback.csv) | All 48 paired screens in both orders. A is always the reference. `BA` means the candidate booted first. Onset delta is candidate minus A in stereo frames. Blank settled values mean unavailable, not zero. |
| [verified-ledger.jsonl](verified-ledger.jsonl) | Peak, no-start and settled rows for each of 11 reference recordings. Coverage repeats across the three rows per job. Count each job once: 60,635 playback intervals and 387 selected blocks. |
| [run-links.jsonl](run-links.jsonl) | All 528 capture receipts, including 56 with recording errors. Follow `input` to `runs.jsonl` and `evidence` to the scored records. A complete receipt is not a playback pass. |
| [measurements.tar.gz](measurements.tar.gz) | Scored comparisons, audit and parity records, accounting, link and stack results, model windows, reuse census, host comparisons and SDK test reports. |
| [logs.tar.gz](logs.tar.gz) | Build, launch, test, diagnostic and replay logs, including failures. Guest console excerpts retain termination, time and audio identity where available. Transport and storage logs retain line counts, sizes and hashes instead of payloads. |
| `elapsed.tar.gz` ([aa](elapsed.tar.gz.aa), [ab](elapsed.tar.gz.ab), [ac](elapsed.tar.gz.ac)) | The 25 original per-block elapsed-time logs. These are pre-exit timing witnesses, not exclusive engine charges. |

To inspect one result without unpacking the whole archive, run from this directory:

```sh
shasum -a 256 -c SHA256SUMS
tar -xOzf measurements.tar.gz jt-summary.jsonl | jq 'select(.case == "dense8A") | {status, delta, audio}'
tar -xOzf logs.tar.gz packet-test3.log
```

The native SDK limits each input file to 16 MiB, including reports. Read
the three parts in order, or reassemble them **outside** the machine folder:

```sh
cat elapsed.tar.gz.aa elapsed.tar.gz.ab elapsed.tar.gz.ac | tar -tzf -
cat elapsed.tar.gz.aa elapsed.tar.gz.ab elapsed.tar.gz.ac | shasum -a 256
# Original archive: 28483414ff12c2a304d0eea94e178a97f886bd7230995d8662e9edf2e4d42e9d
```

The three `*-abba.jsonl` files in `measurements.tar.gz` bind the fresh reverse boots to the original comparisons. Continue's rolled recordings have no common closed endpoint. See `rolled-diagnostic.jsonl`, `ba-rolled-diagnostic.jsonl` and `rolled-repeats.jsonl` instead of treating them as a 49th pair. Empty or superseded files are not zero-cost results. The manifest identifies the replacements.

## Provenance and omissions

Each archive includes `CONTENTS.tsv` with the source and public byte counts and SHA-256 digests. All 292 JSONL source names are represented across the archives and the two standalone ledgers. The logs archive accounts for all 2,828 `.log` sources. Some entries contain only a digest or an excerpt. An empty public entry with nonzero source bytes means no publishable excerpt remained. The [public checksums](SHA256SUMS) cover this directory except the checksum file itself.

Absolute paths use symbolic roots. The published records omit private identifiers, raw audio and voice streams, firmware, stock content, executable files, instruction listings, probe source and experimental machine source. Build and execution diagnostics are excerpts, not scripts to run. Hashes or paths in those records can refer to private inputs. A matching hash identifies a file; it does not make that input available here.

The original private inventory verified 43,663 files. Its `SHA256SUMS` digest was `a5fdf29a614ce36c06a439422d7b04ce37318efd8af561eb69f2d0e09754831b`.
