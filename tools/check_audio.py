#!/usr/bin/env python3
"""Read a guest-timed stereo PCM capture and print a JSON evidence report."""

import argparse
import io
import json
import math
import re
import struct
import wave
from decimal import Decimal
from pathlib import Path

import numpy as np


RATE = 44100
FS = 1 << 31
BLOCK = 64
TILE = 128
JUMP_FLOOR = 0.005
JUMP_RATIO = 8
PRE_MS, POST_MS = 5, 15
WINDOWS = (("isolated", 16, 20), ("fast", 20, 23),
           ("overlaps", 23, 27), ("chords", 27, 34))
MIDI = re.compile(r"^\s*(\d+)ms\s+usb\s+midi\s+([89][0-9a-f])\b(.*)$", re.I)


def pcm(source):
    with wave.open(source, "rb") as wav:
        if wav.getparams()[:3] != (2, 4, RATE) or wav.getcomptype() != "NONE":
            raise ValueError("expected 44100 Hz stereo signed 32-bit PCM")
        n = wav.getnframes()
        raw = wav.readframes(n + 1)
        if not n or len(raw) != 8 * n:
            raise ValueError("empty, truncated or partial PCM frame data")
    return np.frombuffer(raw, dtype="<i4").reshape(n, 2)


def notes(lines):
    events = []
    for i, line in enumerate(lines, 1):
        match = MIDI.match(line.partition("#")[0])
        if not match:
            continue
        ms, status, data = match.groups()
        status = int(status, 16)
        fields = data.split()
        if len(fields) != 2 or not all(re.fullmatch("[0-7][0-9a-fA-F]", v) for v in fields):
            raise ValueError(f"invalid MIDI note on scenario line {i}")
        key, velocity = map(bytes.fromhex, fields)
        events.append((round(int(ms) * RATE / 1000), (status & 15, key[0]),
                       status >= 0x90 and velocity[0] != 0))
    events.sort(key=lambda event: event[0])
    if not any(on for _, _, on in events):
        raise ValueError("scenario has no USB MIDI note-on")
    return events


def held_mask(events, start, size):
    # Track keys even before the capture. Keep transitions out of the scoring mask,
    # including retriggers and note-offs while a different note is still held.
    held = np.zeros(size, dtype=bool)
    keys = set()
    last = 0
    for frame, key, on in events:
        at = min(size, max(0, frame - start))
        if keys:
            held[last:at] = True
        (keys.add if on else keys.discard)(key)
        last = at
    if keys:
        held[last:] = True
    core = held.copy()
    for frame, _, _ in events:
        at = frame - start
        lo = max(0, at - round(PRE_MS * RATE / 1000))
        hi = min(size, at + round(POST_MS * RATE / 1000))
        if lo < hi:
            core[lo:hi] = False
    return held, core


def runs(mask, minimum=1):
    """Maximal true intervals, half open. Filter short runs before Python iteration."""
    edges = np.flatnonzero(np.diff(mask, prepend=False, append=False)).reshape(-1, 2)
    return edges[edges[:, 1] - edges[:, 0] >= minimum]


def jump_mask(delta, tile=TILE):
    # A local high slope alone is not a discontinuity. Compare each channel to
    # the largest 95th-percentile slope in its tile and the two adjacent tiles.
    # This keeps a short, smooth ramp split across a boundary from looking spiky.
    extra = -len(delta) % tile
    slopes = np.pad(delta, ((0, extra), (0, 0))) if extra else delta
    groups = slopes.reshape(-1, tile, 2)
    k = tile - 1 - tile // 20
    background = np.partition(groups, k, axis=1)[:, k, :]
    guard = background.copy()
    np.maximum(guard[1:], background[:-1], out=guard[1:])
    np.maximum(guard[:-1], background[1:], out=guard[:-1])
    limit = np.maximum(JUMP_RATIO * guard, math.ceil(FS * JUMP_FLOOR))
    return (groups >= limit[:, None, :]).reshape(-1, 2)[:len(delta)]


ATTACK = round(.055 * RATE)


def attack_spans(audio, origin, onsets):
    """Absolute guest frames, half-open intervals. No note-edge guards."""
    onsets = sorted(set(onsets))
    if not onsets or onsets[0] < origin or onsets[-1] + ATTACK > origin + len(audio):
        raise ValueError("recording does not cover every onset window")
    start = max(origin, onsets[0] - BLOCK)
    x = audio[start - origin:]
    signed = np.diff(x, axis=0, prepend=x[:1].astype(np.int64))
    copies, soft, jumps = [], [], []
    affected = set()

    def event(a, b):
        lo, hi = start + int(a), start + int(b)
        return {"start": lo, "end": hi, "frames": hi-lo,
                "onsets": [t for t in onsets if lo < t + ATTACK and hi > t]}

    for i, j in runs((x[BLOCK:] == x[:-BLOCK]).all(axis=1), 4):
        a, b = i + BLOCK, j + BLOCK
        spread = int(np.ptp(x[i:j].astype(np.int64), axis=0).max())
        if not spread or start + b <= onsets[0]:
            continue
        hit = event(a, b)
        hit.update(kind="full" if j-i >= BLOCK else "partial", variation=spread,
                   entry=signed[a].tolist(), exit=signed[b].tolist() if b < len(x) else None)
        if spread > 214748:
            copies.append(hit)
            affected.update(hit["onsets"])
        else:
            soft.append(hit)
    for a, b in runs(jump_mask(np.abs(signed)).any(axis=1)):
        if start + b <= onsets[0]:
            continue
        hit = event(a, b)
        hit["max_step_fs"] = int(np.abs(signed[a:b]).max()) / FS
        jumps.append(hit)
    return {"expected": len(onsets), "affected": len(affected), "onsets": onsets,
            "affected_onsets": sorted(affected), "copies": copies, "low_level": soft,
            "jumps": jumps, "unassigned_copies": sum(not c["onsets"] for c in copies)}


def analyze_steps(audio, end, play, steps):
    if not steps or len(set(steps)) != len(steps) or any(not 1 <= s <= 16 for s in steps):
        raise ValueError("expected distinct steps in 1..16")
    origin = end - len(audio)
    if play < origin or play < 0 or play + 8 * RATE > end:
        raise ValueError("recording does not cover four loops")
    onsets = [play + round((16*loop+s-1)*RATE/8) for loop in range(4) for s in sorted(steps)]
    x = audio[play-origin:]
    if not np.ptp(x.astype(np.int64), axis=0).any():
        raise ValueError("silent or constant performance")
    attacks = attack_spans(audio[max(0, play-origin-BLOCK):], max(origin, play-BLOCK), onsets)
    bad = set(attacks["affected_onsets"])
    rapid = [t for i,t in enumerate(onsets) if i and t-onsets[i-1] <= math.ceil(RATE/8)]
    attacks["first"] = int(onsets[0] in bad)
    attacks["rapid"] = {"expected": len(rapid), "affected": len(bad.intersection(rapid))}
    attacks["spaced"] = {"expected": len(onsets)-len(rapid), "affected": len(bad.difference(rapid))}
    attacks["silent_windows"] = [t for t in onsets
                                 if not np.ptp(audio[t-origin:t-origin+ATTACK].astype(np.int64), axis=0).any()]
    return {"attacks": attacks, "recording_start_s": origin/RATE, "recording_end_s": end/RATE,
            "peak_fs": int(np.abs(x, dtype=np.int64).max())/FS,
            "rail_samples_lr": ((x == -FS) | (x == FS-1)).sum(axis=0).tolist()}


def analyze(audio, events, end):
    first = next(t for t, _, on in events if on)
    origin = end - len(audio)
    start = max(origin, first)
    if start >= end:
        raise ValueError("recording ends before the first note")
    x = audio[start - origin:]
    held, core = held_mask(events, start, len(x))
    # Widen before subtracting or taking abs: MIN_INT and rail-to-rail jumps.
    level = np.abs(x, dtype=np.int64)
    delta = np.empty_like(level)
    delta[0] = 0
    np.subtract(x[1:], x[:-1], dtype=np.int64, out=delta[1:])
    np.abs(delta, out=delta)
    candidates = {kind: [] for kind in ("repeat64", "silence", "flatline", "jump", "rail_plateau")}

    def record(kind, a, b, **details):
        candidates[kind].append({"frame": int(a), "frames": int(b - a),
                                 "guest_s": round((start + int(a)) / RATE, 7), **details})

    # Compare every alignment, including across window boundaries. A match of 64
    # consecutive stereo pairs at lag 64 is a copy; timestamp the start of copy 2.
    same = (x[BLOCK:, 0] == x[:-BLOCK, 0]) & (x[BLOCK:, 1] == x[:-BLOCK, 1])
    for a, b in runs(same, BLOCK):
        if not x[a:a + BLOCK].any():
            continue
        at = a + BLOCK
        record("repeat64", at, b + BLOCK,
               context="held" if core[at] else "edge" if held[at] else "unheld",
               constant=bool((x[a:at] == x[a]).all()))

    unchanged = (delta[1:, 0] == 0) & (delta[1:, 1] == 0)
    for a, b in runs(unchanged & core[1:] & core[:-1], BLOCK - 1):
        record("flatline" if x[a].any() else "silence", a, b + 1)

    jumps = jump_mask(delta)
    jumps[0] = False
    jumps[1:] &= (core[1:] & core[:-1])[:, None]
    for a, b in runs(jumps.any(axis=1)):
        steps = np.where(jumps[a:b], delta[a:b], 0)
        i, channel = divmod(int(steps.argmax()), 2)
        record("jump", a, b, channel="LR"[channel], max_step_fs=int(steps[i, channel]) / FS,
               max_step_guest_s=round((start + int(a) + i) / RATE, 7))

    near = level >= math.ceil(0.999 * FS)
    rails = (x == -FS) | (x == FS - 1)
    for ch in range(2):
        for a, b in runs(near[1:, ch] & (delta[1:, ch] == 0)):
            record("rail_plateau", a, b + 1, channel="LR"[ch], value=int(x[a, ch]))

    def maximum(values, lo):
        i, ch = divmod(int(values.argmax()), 2)
        return {"fs": int(values[i, ch]) / FS, "channel": "LR"[ch],
                "guest_s": round((start + lo + i) / RATE, 7)}

    def window(begin, finish):
        lo, hi = max(begin - start, 0), min(finish - start, len(x))
        if hi <= lo:
            return {"covered_frames": 0}
        peak = maximum(level[lo:hi], lo)
        peak["dbfs"] = round(20 * math.log10(peak["fs"]), 3) if peak["fs"] else None
        result = {"covered_frames": hi - lo, "held_frames": int(held[lo:hi].sum()),
                  "scored_frames": int(core[lo:hi].sum()), "peak": peak,
                  "max_raw_step": maximum(delta[lo:hi], lo),
                  "rail_samples_lr": rails[lo:hi].sum(axis=0).tolist(),
                  "near_rail_samples_lr": near[lo:hi].sum(axis=0).tolist()}
        for kind, entries in candidates.items():
            hits = [e for e in entries if lo <= e["frame"] < hi]
            hits.sort(key=lambda e: e.get("max_step_fs", e["frames"]), reverse=True)
            result[kind] = {"count": len(hits), "examples": hits[:6]}
        return result

    return {"recording_start_s": origin / RATE, "recording_end_s": end / RATE,
            "attacks": attack_spans(audio, origin, [t for t, _, on in events if on]),
            "analysis_start_s": start / RATE,
            "interpretation": "Candidates, not proof of dropouts or clipping. Guest times assume end alignment. "
                              "Frame indices relative to analysis start. Runs counted at start; up to six strongest shown.",
            "rules": {"held_only": ["silence", "flatline", "jump"],
                      "midi_guard_ms_before_after": [PRE_MS, POST_MS],
                      "stereo_constant_min_frames": BLOCK, "jump_min_fs": JUMP_FLOOR,
                      "jump_local_p95_multiple": JUMP_RATIO, "tile_frames": TILE,
                      "near_rail_fs": 0.999, "rail_plateau_min_frames": 2},
            "all": window(start, end),
            **{name: window(a * RATE, b * RATE) for name, a, b in WINDOWS}}


def selftest():
    def require(condition, label):
        if not condition:
            raise AssertionError(label)

    # A centered 16-sample ramp puts just 8 slopes in each tile: a 256-frame
    # p95 ignores both halves. Keep the largest tile that rejects that control.
    passing = []
    for tile in (64, 128, 256):
        d = np.zeros((tile * 10, 2), dtype=np.int64)
        d[2 * tile, 0] = FS // 10
        d[5 * tile - 8:5 * tile + 8, 0] = FS // 80
        d[8 * tile:8 * tile + 2, 1] = FS // 4
        if np.flatnonzero(jump_mask(d, tile).any(axis=1)).tolist() == [2 * tile, 8 * tile, 8 * tile + 1]:
            passing.append(tile)
    require(passing and TILE == max(passing), "step / boundary ramp / impulse calibration")

    events = notes(["16000ms usb midi 90 3c 7f", "16100ms usb midi 90 3c 50",
                    "16200ms usb midi 90 3c 00", "16300ms usb midi 90 40 7f",
                    "16350ms usb midi 90 43 7f", "16400ms usb midi 80 40 00",
                    "16500ms usb midi 80 43 40"])
    t = np.arange(RATE) / RATE
    x = (np.column_stack((np.sin(2*np.pi*437*t), np.sin(2*np.pi*1579*t))) * FS * 0.6).astype("<i4")
    x[:RATE // 2] = -FS  # pre-note rails must not enter any measurement
    x[round(.7 * RATE):round(.8 * RATE)] = 0  # unheld rest
    x[round(.6 * RATE):round(.61 * RATE)] = 0  # guarded retrigger
    end = round(16.5 * RATE)
    clean = analyze(x, events, end)
    for kind in ("repeat64", "jump", "silence", "flatline", "rail_plateau"):
        require(not clean["all"][kind]["count"], f"clean tone / rest / retrigger: {kind}")
    require(clean["all"]["peak"]["fs"] < .61 and clean["fast"]["covered_frames"] == 0, "capture bounds")
    require(clean["isolated"]["held_frames"] == round(.4 * RATE), "overlap and note-off accounting")

    base = RATE // 2
    x[base + 1001:base + 1065] = 0
    x[base + 2001:base + 2065] = (10, -10)
    x[base + 3001:base + 3065] = x[base + 2937:base + 3001]
    x[base + 6001:base + 6064] = x[base + 5937:base + 6000]
    x[base + 19001:base + 19004, 0] = -FS
    x[base + 19004, 0] = FS - 1
    bad = analyze(x, events, end)["isolated"]
    for kind, pos in (("silence", 1001), ("flatline", 2001), ("repeat64", 3001)):
        hits = bad[kind]
        require(hits["count"] == 1 and hits["examples"][0]["frame"] == pos, kind)
        require(hits["examples"][0]["frames"] == 64, f"{kind} duration")
    require(bad["peak"]["fs"] == 1 and bad["rail_samples_lr"] == [4, 0], "signed rails")
    require(bad["rail_plateau"]["count"] == 1 and bad["max_raw_step"]["fs"] > 1.99, "rail overflow")
    require(bad["jump"]["examples"][0]["max_step_guest_s"] == round(16 + 19004 / RATE, 7), "held jump time")

    raw = x[:128].tobytes()
    header = struct.pack("<4sI4s4sIHHIIHH4sI", b"RIFF", 36 + len(raw), b"WAVE", b"fmt ",
                         16, 1, 2, RATE, RATE * 8, 8, 32, b"data", len(raw))
    require(np.array_equal(pcm(io.BytesIO(header + raw)), x[:128]), "PCM decoding")
    try:
        pcm(io.BytesIO(header + raw[:-8]))
    except ValueError:
        pass
    else:
        raise AssertionError("truncated WAV accepted")
    onset = 16*RATE
    clean_usb = x.copy()
    clean_usb[base+200:base+237] = x[base+136:base+173]
    usb = analyze(clean_usb, notes(["16000ms usb midi 90 3c 7f", "16000ms usb midi 90 40 40"]), end)
    require(usb["attacks"]["expected"] == 1 and usb["attacks"]["affected"] == 1 and
            any(c["start"] == onset+200 and c["frames"] == 37 for c in usb["attacks"]["copies"])
            and usb["all"]["repeat64"]["count"] == 1, "USB partial plus original full repeat")
    tone = (np.sin(np.arange(8*RATE+BLOCK)[:, None] * np.array([.073, .049])) * FS * .3).astype("<i4")
    play = RATE
    def score(y):
        return analyze_steps(y, 9*RATE, play, [1,2,9,10])["attacks"]

    clean_steps = score(tone)
    require(not clean_steps["copies"] and not clean_steps["jumps"] and
            clean_steps["onsets"][5] == play + round(17*RATE/8), "clean / fractional steps")
    pos = BLOCK + 300
    for length in (3,4,37,56,64):
        y = tone.copy()
        y[pos:pos+length] = y[pos-BLOCK:pos-BLOCK+length]
        result = score(y)
        require([(c["start"], c["frames"]) for c in result["copies"]] ==
                ([(play+300, length)] if length >= 4 else []), f"copy {length}")
        if length == 37:
            usb = analyze(y, notes(["1000ms usb midi 90 3c 7f", "1000ms usb midi 90 40 40"]), 9*RATE)
            require(not usb["all"]["repeat64"]["count"] and usb["attacks"]["affected"] == 1,
                    "partial copy missed by full-block detector")
            y[pos+100:pos+110] = y[pos+36:pos+46]
            result = score(y)
            require(len(result["copies"]) == 2 and result["affected"] == 1, "unique attacks")
            y[:,1] = tone[:,1]
            require(not score(y)["copies"], "channel mismatch")
    y = tone.copy()
    cross = BLOCK + ATTACK - 2
    y[cross:cross+4] = y[cross-BLOCK:cross-BLOCK+4]
    require(score(y)["affected"] == 1, "window crossing")
    quiet = y // 100000
    require(not score(quiet)["copies"] and score(quiet)["low_level"], "soft copy")
    y = np.full_like(tone, -FS)
    y[pos:] = FS-1
    result = score(y)
    require(not result["copies"] and result["jumps"][0]["max_step_fs"] > 1.99, "hard step")
    for invalid in (np.zeros_like(tone), np.ones_like(tone), tone[BLOCK+1:]):
        try:
            score(invalid)
        except ValueError:
            continue
        raise AssertionError("silence, DC or short capture accepted")
    print(f"PASS: slope tiles {passing}; selected {TILE}; MIDI guards, overlaps, lag-64, silence, DC, jumps, rails, PCM")


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--selftest", action="store_true")
    mode.add_argument("--steps")
    parser.add_argument("--play-ms", type=int)
    parser.add_argument("inputs", nargs="*")
    args = parser.parse_args()
    if args.selftest:
        if args.inputs or args.play_ms is not None:
            parser.error("--selftest takes no inputs")
        selftest()
        return
    try:
        if args.steps is not None:
            if len(args.inputs) != 2 or args.play_ms is None or not re.fullmatch(r"\d+(,\d+)*", args.steps):
                parser.error("expected --steps 1,9,10 --play-ms MS WAV END_SECONDS")
            wav, seconds = args.inputs
            steps = list(map(int, args.steps.split(",")))
            report = analyze_steps(pcm(wav), round(Decimal(seconds)*RATE),
                                   round(args.play_ms*RATE/1000), steps)
        else:
            if len(args.inputs) != 3 or args.play_ms is not None:
                parser.error("expected WAV SCENARIO END_SECONDS")
            wav, scenario, seconds = args.inputs
            events = notes(Path(scenario).read_text(encoding="utf-8").splitlines())
            report = analyze(pcm(wav), events, round(Decimal(seconds)*RATE))
    except (ValueError, OSError, ArithmeticError, wave.Error, EOFError) as error:
        parser.error(str(error))
    print(json.dumps(report, indent=2))


if __name__ == "__main__":
    main()
