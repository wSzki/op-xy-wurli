# wurli: hardware CPU measurement

Machine commit: `7255b13286c7e0f4f3e653ddb39df0f400e73480`. Benchmark: `opxy-synth-c8-sweep-v1`. Scope: whole voice, including oscillator/filter.

Heaviest of the midpoint run, 191 measured settings (each control through its positions with the others at their defaults) and every control at its heaviest position, from one capture: **4.019%** of the stock 580,352-cycle block budget. Midpoint run: 3.821%. Every control at its heaviest position: 3.052%. Heaviest single setting: Speaker 37.5%.

| Setting | Mean block budget (median across captures) | Worst observed block |
| --- | ---: | ---: |
| midpoint (stock) | 3.821% | 7.660% |
| Velocity Auto | 3.650% | 6.552% |
| Velocity 1 | 3.449% | 6.955% |
| Velocity 2 | 3.433% | 6.299% |
| Velocity 3 | 3.471% | 7.062% |
| Velocity 4 | 3.449% | 6.358% |
| Velocity 5 | 3.484% | 7.324% |
| Velocity 6 | 3.458% | 6.691% |
| Velocity 7 | 3.488% | 7.355% |
| Velocity 8 | 3.464% | 6.719% |
| Velocity 9 | 3.493% | 7.446% |
| Velocity 10 | 3.468% | 6.734% |
| Velocity 11 | 3.500% | 7.456% |
| Velocity 12 | 3.473% | 6.799% |
| Velocity 13 | 3.503% | 7.601% |
| Velocity 14 | 3.478% | 6.885% |
| Velocity 15 | 3.508% | 7.582% |
| Velocity 16 | 3.482% | 6.870% |
| Velocity 17 | 3.514% | 7.555% |
| Velocity 18 | 3.488% | 6.883% |
| Velocity 19 | 3.516% | 7.616% |
| Velocity 20 | 3.491% | 6.915% |
| Velocity 21 | 3.519% | 7.607% |
| Velocity 22 | 3.493% | 6.867% |
| Velocity 23 | 3.523% | 7.626% |
| Velocity 24 | 3.499% | 6.891% |
| Velocity 25 | 3.528% | 7.575% |
| Velocity 26 | 3.500% | 6.839% |
| Velocity 27 | 3.531% | 7.552% |
| Velocity 28 | 3.503% | 6.865% |
| Velocity 29 | 3.534% | 7.565% |
| Velocity 30 | 3.507% | 6.889% |
| Velocity 31 | 3.537% | 7.541% |
| Velocity 32 | 3.510% | 6.894% |
| Velocity 33 | 3.540% | 7.572% |
| Velocity 34 | 3.511% | 6.955% |
| Velocity 35 | 3.542% | 7.608% |
| Velocity 36 | 3.516% | 6.883% |
| Velocity 37 | 3.546% | 7.561% |
| Velocity 38 | 3.517% | 6.859% |
| Velocity 39 | 3.549% | 7.613% |
| Velocity 40 | 3.520% | 6.882% |
| Velocity 41 | 3.552% | 7.567% |
| Velocity 42 | 3.522% | 6.827% |
| Velocity 43 | 3.555% | 7.607% |
| Velocity 44 | 3.523% | 6.836% |
| Velocity 45 | 3.560% | 7.578% |
| Velocity 46 | 3.528% | 6.923% |
| Velocity 47 | 3.561% | 7.599% |
| Velocity 48 | 3.529% | 6.888% |
| Velocity 49 | 3.563% | 7.532% |
| Velocity 50 | 3.532% | 6.915% |
| Velocity 51 | 3.566% | 7.668% |
| Velocity 52 | 3.536% | 6.966% |
| Velocity 53 | 3.571% | 7.619% |
| Velocity 54 | 3.536% | 6.926% |
| Velocity 55 | 3.574% | 7.593% |
| Velocity 56 | 3.539% | 6.860% |
| Velocity 57 | 3.577% | 7.552% |
| Velocity 58 | 3.540% | 6.842% |
| Velocity 59 | 3.581% | 7.562% |
| Velocity 60 | 3.546% | 6.897% |
| Velocity 61 | 3.584% | 7.622% |
| Velocity 62 | 3.548% | 6.865% |
| Velocity 63 | 3.586% | 7.549% |
| Velocity 64 | 3.551% | 6.824% |
| Velocity 65 | 3.589% | 7.578% |
| Velocity 66 | 3.552% | 6.894% |
| Velocity 67 | 3.594% | 7.649% |
| Velocity 68 | 3.555% | 6.860% |
| Velocity 69 | 3.597% | 7.601% |
| Velocity 70 | 3.557% | 6.883% |
| Velocity 71 | 3.600% | 7.605% |
| Velocity 72 | 3.560% | 6.876% |
| Velocity 73 | 3.603% | 7.596% |
| Velocity 74 | 3.563% | 6.860% |
| Velocity 75 | 3.604% | 7.535% |
| Velocity 76 | 3.568% | 6.897% |
| Velocity 77 | 3.609% | 7.590% |
| Velocity 78 | 3.571% | 6.906% |
| Velocity 79 | 3.610% | 7.547% |
| Velocity 80 | 3.574% | 6.896% |
| Velocity 81 | 3.615% | 7.614% |
| Velocity 82 | 3.577% | 6.943% |
| Velocity 83 | 3.618% | 7.715% |
| Velocity 84 | 3.578% | 6.886% |
| Velocity 85 | 3.622% | 7.633% |
| Velocity 86 | 3.581% | 6.889% |
| Velocity 87 | 3.626% | 7.659% |
| Velocity 88 | 3.586% | 6.903% |
| Velocity 89 | 3.627% | 7.594% |
| Velocity 90 | 3.587% | 6.865% |
| Velocity 91 | 3.629% | 7.547% |
| Velocity 92 | 3.594% | 6.838% |
| Velocity 93 | 3.632% | 7.628% |
| Velocity 94 | 3.595% | 6.947% |
| Velocity 95 | 3.636% | 7.543% |
| Velocity 96 | 3.598% | 6.842% |
| Velocity 97 | 3.639% | 7.625% |
| Velocity 98 | 3.600% | 6.957% |
| Velocity 99 | 3.645% | 7.703% |
| Velocity 100 | 3.604% | 6.883% |
| Velocity 101 | 3.647% | 7.599% |
| Velocity 102 | 3.610% | 6.882% |
| Velocity 103 | 3.648% | 7.625% |
| Velocity 104 | 3.610% | 6.868% |
| Velocity 105 | 3.651% | 7.594% |
| Velocity 106 | 3.616% | 6.865% |
| Velocity 107 | 3.655% | 7.582% |
| Velocity 108 | 3.618% | 6.889% |
| Velocity 109 | 3.658% | 7.616% |
| Velocity 110 | 3.621% | 6.918% |
| Velocity 111 | 3.662% | 7.613% |
| Velocity 112 | 3.624% | 6.883% |
| Velocity 113 | 3.665% | 7.614% |
| Velocity 114 | 3.629% | 6.911% |
| Velocity 115 | 3.668% | 7.634% |
| Velocity 116 | 3.632% | 6.882% |
| Velocity 117 | 3.670% | 7.614% |
| Velocity 118 | 3.635% | 6.864% |
| Velocity 119 | 3.673% | 7.622% |
| Velocity 120 | 3.639% | 6.938% |
| Velocity 121 | 3.676% | 7.604% |
| Velocity 122 | 3.641% | 6.882% |
| Velocity 123 | 3.680% | 7.591% |
| Velocity 124 | 3.647% | 6.835% |
| Velocity 125 | 3.684% | 7.623% |
| Velocity 126 | 3.650% | 6.908% |
| Velocity 127 | 3.688% | 7.590% |
| Depth 0.0% | 3.224% | 6.397% |
| Depth 12.5% | 3.691% | 7.585% |
| Depth 25.0% | 3.653% | 6.915% |
| Depth 37.5% | 3.688% | 7.628% |
| Depth 50.0% | 3.651% | 6.932% |
| Depth 62.5% | 3.687% | 7.659% |
| Depth 75.0% | 3.653% | 6.911% |
| Depth 87.5% | 3.688% | 7.611% |
| Depth 100.0% | 3.651% | 6.915% |
| Rate 0.0% | 3.680% | 7.630% |
| Rate 12.5% | 3.648% | 6.865% |
| Rate 25.0% | 3.684% | 7.619% |
| Rate 37.5% | 3.650% | 6.894% |
| Rate 50.0% | 3.688% | 7.677% |
| Rate 62.5% | 3.655% | 6.984% |
| Rate 75.0% | 3.690% | 7.691% |
| Rate 87.5% | 3.656% | 6.950% |
| Rate 100.0% | 3.694% | 7.633% |
| Speaker 0.0% | 3.651% | 6.975% |
| Speaker 12.5% | 4.018% | 8.142% |
| Speaker 25.0% | 3.981% | 7.329% |
| Speaker 37.5% | 4.019% | 8.098% |
| Speaker 50.0% | 3.981% | 7.300% |
| Speaker 62.5% | 4.018% | 8.112% |
| Speaker 75.0% | 3.980% | 7.375% |
| Speaker 87.5% | 4.016% | 8.092% |
| Speaker 100.0% | 3.980% | 7.355% |
| Bark 0.0% | 3.685% | 5.901% |
| Bark 12.5% | 3.775% | 7.276% |
| Bark 25.0% | 3.825% | 8.013% |
| Bark 37.5% | 3.803% | 7.285% |
| Bark 50.0% | 3.853% | 8.005% |
| Bark 62.5% | 3.830% | 7.294% |
| Bark 75.0% | 3.882% | 8.025% |
| Bark 87.5% | 3.861% | 7.353% |
| Bark 100.0% | 3.912% | 8.124% |
| Bell 0.0% | 3.655% | 7.144% |
| Bell 12.5% | 3.696% | 7.767% |
| Bell 25.0% | 3.665% | 7.079% |
| Bell 37.5% | 3.705% | 7.832% |
| Bell 50.0% | 3.670% | 7.126% |
| Bell 62.5% | 3.711% | 7.939% |
| Bell 75.0% | 3.676% | 7.109% |
| Bell 87.5% | 3.716% | 7.842% |
| Bell 100.0% | 3.680% | 7.097% |
| Noise 0.0% | 3.684% | 5.919% |
| Noise 12.5% | 3.651% | 7.041% |
| Noise 25.0% | 3.688% | 7.826% |
| Noise 37.5% | 3.653% | 7.152% |
| Noise 50.0% | 3.688% | 7.832% |
| Noise 62.5% | 3.651% | 7.066% |
| Noise 75.0% | 3.688% | 7.860% |
| Noise 87.5% | 3.653% | 7.163% |
| Noise 100.0% | 3.688% | 7.930% |
| Decay 0.0% | 3.464% | 7.147% |
| Decay 12.5% | 3.499% | 7.904% |
| Decay 25.0% | 3.473% | 7.192% |
| Decay 37.5% | 3.511% | 7.916% |
| Decay 50.0% | 3.487% | 7.233% |
| Decay 62.5% | 3.528% | 7.918% |
| Decay 75.0% | 3.511% | 7.228% |
| Decay 87.5% | 3.566% | 7.951% |
| Decay 100.0% | 3.651% | 7.247% |
| combined (as read from the reports): Velocity 127, Depth 12.5%, Rate 100.0%, Speaker 37.5%, Bark 100.0%, Bell 87.5%, Noise 25.0%, Decay 100.0% | 3.052% | 7.216% |

Worst observed block: **8.142%** (Speaker 12.5%), the maximum across the standard workloads in every capture. Peaks are never averaged or reduced to a median. This is an observed spike, not a proven worst-case bound for untested settings or live projects.

Recommended mean and worst observed block peak: each at most 3.5%. Exceeding the recommendation is a warning, not a catalog rejection. **Warning: Mean 4.019% of the block budget at Speaker 37.5% is above the recommended 3.5%; make it lighter where you can (docs/profiling.md); Worst observed block peak 8.142% of the block budget across all measured workloads is above the recommended 3.5%; make it lighter where you can (docs/profiling.md).**

This is a synthetic measurement on the USB-MIDI command endpoint, not total device CPU, maximum polyphony or other combinations of control settings. Graphics are excluded. Callback tests exclude sample preparation, allocation, stock mixing and voice processing; they include stopwatch-call overhead and may include interrupt time. See docs/profiling.md for the versioned workloads.

Firmware SHA-256: `e7778616e8118b400a5309a1f1855433b4e05ba014cee441acc2da9e9993a8e3`.

Compile report SHA-256: `0efa3410768ed4f216d19352a25caa73dc0bc6c0c846aab82e4f480124f1fbe9`.

Attribution uses the user-confirmed installed package, expected case order and exact report count; the device does not attest its firmware hash. Raw captures remain private because they contain device identity.
