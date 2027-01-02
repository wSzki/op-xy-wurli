# Machine development

This repository holds Wurli (`wurli`). The machine is at the repository root.
Follow the [build instructions](README.md#build). Use upstream [Open-XY](https://github.com/etcetc000/open-xy)
`staging` at `6a4e0a326cbdacf9df1a6829e31a14f5d5b7565c` for local builds and CI.
The commands assume `../open-xy`. Adjust that path for an existing checkout at this revision.
Keep SDK `^2.1` and the experimental `synthVelocity` opt-in. Do not require
[Open-XY #1037](https://github.com/etcetc000/open-xy/pull/1037) for sound or compilation.
Show held keys only when the native display supplies pitch data.

1. Read the [machine API](https://github.com/etcetc000/open-xy/blob/6a4e0a326cbdacf9df1a6829e31a14f5d5b7565c/docs/api.md),
   follow the [UX conventions](https://github.com/etcetc000/open-xy/blob/6a4e0a326cbdacf9df1a6829e31a14f5d5b7565c/docs/ux.md)
   for controls, pages, screens and motion, and read the relevant [core machines](https://github.com/etcetc000/open-xy-core-machines):
   Macro Osc for two-page synths, Karplus or 2op FM for four-control synths,
   Ring Mod or Ping Pong for effects, Timestretch
   for sample engines. They are the worked examples; this repository holds the
   user's implementation. Keep Wurli's two-page header and its SVG bindings:
   fixed rows, lowercase titles, active-row emphasis, any encoder press switches pages.
   Preserve the order of all 16 saved controls, including the three blank Shift positions.
   Format captions in real units and keep artwork below y=38.
   Preserve licences and attribution when reusing code.
   When the user wants colorful artwork, consider the optional
   [color design guidance](https://github.com/etcetc000/open-xy/blob/6a4e0a326cbdacf9df1a6829e31a14f5d5b7565c/docs/ux.md#color-design-guidance).
   Adapt it to the user's visual intent; palette size, metaphors and contrast
   targets are suggestions rather than additional validation or catalog rules.
2. Implement through public `<opxy/...>` headers. Keep code, metadata, artwork
   and sound tests here. Do not edit the SDK to make the machine work; explain
   missing interfaces and propose a separate SDK PR against `staging`.
   Contributor code has no assembly, raw firmware addresses, OS headers or
   platform conditionals. Audio callbacks must not allocate, block, log, do I/O
   or call graphics.
   For a colorful synth, offer a developer-authored grayscale variant following
   [grayscale artwork](https://github.com/etcetc000/open-xy/blob/6a4e0a326cbdacf9df1a6829e31a14f5d5b7565c/docs/display.md#grayscale-artwork).
   Declare `"graphics": {"grayscale": "panel.grayscale.svg.fragment"}`
   in machine.json. Start from a copy of the original artwork; preserve bound
   node/text/palette IDs, types, origins, fill/none behavior and mutable-path
   topology. Author the grayscale fills, strokes, text and every animation
   palette donor deliberately. Prioritize meaningful hue-based distinctions
   over matching source brightness, with consistent roles across static art
   and animation. The optional color design guidance covers palette size,
   neutral backgrounds, additional cues and review targets. Keep one display.cpp
   and unchanged audio, controls, IDs and presets. Existing grayscale artwork
   needs no variant.
   The installer uses automatic conversion when no variant is declared; a
   declared invalid variant is an error, never a silent fallback.
3. Run `python ../open-xy/sdk.py test --machine .` and extend `tests/` for the
   machine's promised sound and behavior. Offer browser audition where supported.
   Use the host CPU estimate to guide iteration; it is not a hardware measurement.
   In the workbench, use Graphics to compare Colorful and Grayscale. Check note
   starts/releases, control extremes, page changes and reduced motion in both.
   Review meaningful hue-based distinctions, close gray tones and backgrounds
   across the full animation palette, including after palette changes.
   `sdk.py test --machine .` validates both declared SVGs and their bindings;
   browser appearance still needs visual review.
4. After local testing and audition, propose hardware validation. Follow the SDK's
   [build guide](https://github.com/etcetc000/open-xy/blob/6a4e0a326cbdacf9df1a6829e31a14f5d5b7565c/docs/build.md)
   and [hardware profiling guide](https://github.com/etcetc000/open-xy/blob/6a4e0a326cbdacf9df1a6829e31a14f5d5b7565c/docs/profiling.md).
   Prepare a profiling-enabled build from committed source, request a device test
   if not already authorized, and wait for confirmation of installation/reboot.
   Collect a complete run (hardware profiling's "Collect a run"), generate the
   report and explain its scope.
   Never invent a CPU number from host checks. If hardware is unavailable, report
   that validation remains pending; a maintainer can run the batch.
5. If publication is requested, follow
   [catalog submission](https://github.com/etcetc000/open-xy/blob/6a4e0a326cbdacf9df1a6829e31a14f5d5b7565c/docs/catalog.md#submit-a-machine).
   For draft or published entries, include the complete hardware `cpu` record
   for the tagged commit, including average and peak CPU. Remeasure new revisions.
   Change only `catalog/machines/wurli.json`. Target `main` unless Wurli
   needs unreleased SDK changes, in which case target `staging`.

Keep generated outputs outside this repository. Firmware, stock content and
firmware-containing packages must stay outside every checkout, even ignored
folders. Device operations require an explicit user instruction; building and
testing locally do not authorize installing firmware or running diagnostics.
