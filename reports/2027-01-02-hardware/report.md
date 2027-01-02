# wurli: hardware CPU measurement

Machine commit: `1a998e00c73b012062e8eae8d9ec7929cc0f14ad`. Benchmark: `opxy-synth-c8-sweep-v1`. Scope: whole voice, including oscillator/filter.

Heaviest of the midpoint run, 191 measured settings (each control through its positions with the others at their defaults) and every control at its heaviest position, from one capture: **4.019%** of the stock 580,352-cycle block budget. Midpoint run: 3.880%. Every control at its heaviest position: 3.143%. Heaviest single setting: Speaker 12.5%.

| Setting | Mean block budget (median across captures) | Worst observed block |
| --- | ---: | ---: |
| midpoint (stock) | 3.880% | 7.744% |
| Velocity Auto | 3.618% | 6.641% |
| Velocity 1 | 3.491% | 7.137% |
| Velocity 2 | 3.464% | 6.474% |
| Velocity 3 | 3.513% | 7.231% |
| Velocity 4 | 3.478% | 6.543% |
| Velocity 5 | 3.522% | 7.510% |
| Velocity 6 | 3.487% | 6.841% |
| Velocity 7 | 3.531% | 7.633% |
| Velocity 8 | 3.493% | 6.902% |
| Velocity 9 | 3.536% | 7.764% |
| Velocity 10 | 3.499% | 7.015% |
| Velocity 11 | 3.540% | 7.758% |
| Velocity 12 | 3.502% | 7.025% |
| Velocity 13 | 3.545% | 7.739% |
| Velocity 14 | 3.507% | 7.037% |
| Velocity 15 | 3.548% | 7.784% |
| Velocity 16 | 3.511% | 7.112% |
| Velocity 17 | 3.551% | 7.764% |
| Velocity 18 | 3.513% | 7.071% |
| Velocity 19 | 3.554% | 7.852% |
| Velocity 20 | 3.516% | 7.117% |
| Velocity 21 | 3.555% | 7.831% |
| Velocity 22 | 3.517% | 7.085% |
| Velocity 23 | 3.557% | 7.819% |
| Velocity 24 | 3.519% | 7.071% |
| Velocity 25 | 3.560% | 7.851% |
| Velocity 26 | 3.520% | 7.155% |
| Velocity 27 | 3.563% | 7.857% |
| Velocity 28 | 3.522% | 7.091% |
| Velocity 29 | 3.565% | 7.799% |
| Velocity 30 | 3.525% | 7.050% |
| Velocity 31 | 3.565% | 7.765% |
| Velocity 32 | 3.528% | 7.021% |
| Velocity 33 | 3.568% | 7.823% |
| Velocity 34 | 3.529% | 7.060% |
| Velocity 35 | 3.569% | 7.822% |
| Velocity 36 | 3.532% | 7.100% |
| Velocity 37 | 3.572% | 7.793% |
| Velocity 38 | 3.534% | 7.077% |
| Velocity 39 | 3.575% | 7.863% |
| Velocity 40 | 3.536% | 7.086% |
| Velocity 41 | 3.577% | 7.813% |
| Velocity 42 | 3.539% | 7.138% |
| Velocity 43 | 3.578% | 7.858% |
| Velocity 44 | 3.542% | 7.114% |
| Velocity 45 | 3.581% | 7.750% |
| Velocity 46 | 3.543% | 7.071% |
| Velocity 47 | 3.583% | 7.829% |
| Velocity 48 | 3.546% | 7.121% |
| Velocity 49 | 3.586% | 7.752% |
| Velocity 50 | 3.548% | 7.070% |
| Velocity 51 | 3.587% | 7.794% |
| Velocity 52 | 3.551% | 7.143% |
| Velocity 53 | 3.590% | 7.816% |
| Velocity 54 | 3.552% | 7.083% |
| Velocity 55 | 3.592% | 7.807% |
| Velocity 56 | 3.554% | 7.071% |
| Velocity 57 | 3.594% | 7.834% |
| Velocity 58 | 3.557% | 7.106% |
| Velocity 59 | 3.597% | 7.871% |
| Velocity 60 | 3.557% | 7.060% |
| Velocity 61 | 3.597% | 7.793% |
| Velocity 62 | 3.560% | 7.111% |
| Velocity 63 | 3.598% | 7.773% |
| Velocity 64 | 3.560% | 7.083% |
| Velocity 65 | 3.600% | 7.797% |
| Velocity 66 | 3.561% | 7.047% |
| Velocity 67 | 3.603% | 7.840% |
| Velocity 68 | 3.561% | 7.118% |
| Velocity 69 | 3.604% | 7.808% |
| Velocity 70 | 3.563% | 7.047% |
| Velocity 71 | 3.606% | 7.831% |
| Velocity 72 | 3.566% | 7.051% |
| Velocity 73 | 3.606% | 7.869% |
| Velocity 74 | 3.568% | 7.195% |
| Velocity 75 | 3.607% | 7.839% |
| Velocity 76 | 3.571% | 7.073% |
| Velocity 77 | 3.609% | 7.778% |
| Velocity 78 | 3.572% | 7.062% |
| Velocity 79 | 3.610% | 7.800% |
| Velocity 80 | 3.574% | 7.060% |
| Velocity 81 | 3.612% | 7.785% |
| Velocity 82 | 3.574% | 7.034% |
| Velocity 83 | 3.613% | 7.825% |
| Velocity 84 | 3.575% | 7.070% |
| Velocity 85 | 3.616% | 7.794% |
| Velocity 86 | 3.577% | 7.056% |
| Velocity 87 | 3.616% | 7.797% |
| Velocity 88 | 3.577% | 7.120% |
| Velocity 89 | 3.618% | 7.864% |
| Velocity 90 | 3.580% | 7.199% |
| Velocity 91 | 3.619% | 7.846% |
| Velocity 92 | 3.581% | 7.083% |
| Velocity 93 | 3.621% | 7.755% |
| Velocity 94 | 3.583% | 7.039% |
| Velocity 95 | 3.624% | 7.834% |
| Velocity 96 | 3.586% | 7.080% |
| Velocity 97 | 3.624% | 7.848% |
| Velocity 98 | 3.587% | 7.033% |
| Velocity 99 | 3.627% | 7.887% |
| Velocity 100 | 3.589% | 7.137% |
| Velocity 101 | 3.629% | 7.787% |
| Velocity 102 | 3.590% | 7.138% |
| Velocity 103 | 3.630% | 7.797% |
| Velocity 104 | 3.592% | 7.150% |
| Velocity 105 | 3.633% | 7.822% |
| Velocity 106 | 3.595% | 7.202% |
| Velocity 107 | 3.635% | 7.864% |
| Velocity 108 | 3.597% | 7.051% |
| Velocity 109 | 3.638% | 7.811% |
| Velocity 110 | 3.600% | 7.060% |
| Velocity 111 | 3.639% | 7.845% |
| Velocity 112 | 3.600% | 7.079% |
| Velocity 113 | 3.641% | 7.817% |
| Velocity 114 | 3.604% | 7.005% |
| Velocity 115 | 3.644% | 7.890% |
| Velocity 116 | 3.606% | 7.073% |
| Velocity 117 | 3.645% | 7.794% |
| Velocity 118 | 3.607% | 7.146% |
| Velocity 119 | 3.647% | 7.829% |
| Velocity 120 | 3.610% | 7.109% |
| Velocity 121 | 3.650% | 7.877% |
| Velocity 122 | 3.612% | 7.163% |
| Velocity 123 | 3.651% | 7.866% |
| Velocity 124 | 3.616% | 7.117% |
| Velocity 125 | 3.656% | 7.802% |
| Velocity 126 | 3.619% | 7.100% |
| Velocity 127 | 3.659% | 7.784% |
| Depth 0.0% | 3.249% | 6.658% |
| Depth 12.5% | 3.662% | 7.761% |
| Depth 25.0% | 3.622% | 7.063% |
| Depth 37.5% | 3.659% | 7.860% |
| Depth 50.0% | 3.619% | 7.056% |
| Depth 62.5% | 3.659% | 7.814% |
| Depth 75.0% | 3.621% | 7.095% |
| Depth 87.5% | 3.659% | 7.822% |
| Depth 100.0% | 3.619% | 7.135% |
| Rate 0.0% | 3.653% | 7.855% |
| Rate 12.5% | 3.615% | 7.150% |
| Rate 25.0% | 3.656% | 7.852% |
| Rate 37.5% | 3.619% | 7.111% |
| Rate 50.0% | 3.659% | 7.794% |
| Rate 62.5% | 3.622% | 7.013% |
| Rate 75.0% | 3.662% | 7.863% |
| Rate 87.5% | 3.626% | 7.065% |
| Rate 100.0% | 3.664% | 7.886% |
| Speaker 0.0% | 3.619% | 7.144% |
| Speaker 12.5% | 4.019% | 8.260% |
| Speaker 25.0% | 3.973% | 7.497% |
| Speaker 37.5% | 4.018% | 8.249% |
| Speaker 50.0% | 3.975% | 7.507% |
| Speaker 62.5% | 4.018% | 8.214% |
| Speaker 75.0% | 3.973% | 7.549% |
| Speaker 87.5% | 4.018% | 8.287% |
| Speaker 100.0% | 3.973% | 7.565% |
| Bark 0.0% | 3.655% | 6.032% |
| Bark 12.5% | 3.751% | 7.492% |
| Bark 25.0% | 3.801% | 8.222% |
| Bark 37.5% | 3.774% | 7.433% |
| Bark 50.0% | 3.825% | 8.232% |
| Bark 62.5% | 3.801% | 7.454% |
| Bark 75.0% | 3.854% | 8.339% |
| Bark 87.5% | 3.825% | 7.445% |
| Bark 100.0% | 3.882% | 8.235% |
| Bell 0.0% | 3.619% | 7.189% |
| Bell 12.5% | 3.667% | 7.994% |
| Bell 25.0% | 3.635% | 7.254% |
| Bell 37.5% | 3.676% | 7.984% |
| Bell 50.0% | 3.642% | 7.225% |
| Bell 62.5% | 3.680% | 7.970% |
| Bell 75.0% | 3.647% | 7.253% |
| Bell 87.5% | 3.685% | 7.959% |
| Bell 100.0% | 3.648% | 7.266% |
| Noise 0.0% | 3.655% | 5.972% |
| Noise 12.5% | 3.621% | 7.243% |
| Noise 25.0% | 3.659% | 8.031% |
| Noise 37.5% | 3.621% | 7.289% |
| Noise 50.0% | 3.659% | 8.037% |
| Noise 62.5% | 3.621% | 7.279% |
| Noise 75.0% | 3.661% | 8.037% |
| Noise 87.5% | 3.619% | 7.306% |
| Noise 100.0% | 3.658% | 8.034% |
| Decay 0.0% | 3.491% | 7.315% |
| Decay 12.5% | 3.534% | 8.022% |
| Decay 25.0% | 3.499% | 7.372% |
| Decay 37.5% | 3.545% | 8.017% |
| Decay 50.0% | 3.511% | 7.427% |
| Decay 62.5% | 3.558% | 8.089% |
| Decay 75.0% | 3.529% | 7.416% |
| Decay 87.5% | 3.583% | 8.069% |
| Decay 100.0% | 3.621% | 7.349% |
| combined (as read from the reports): Velocity 127, Depth 12.5%, Rate 100.0%, Speaker 12.5%, Bark 100.0%, Bell 87.5%, Noise 75.0%, Decay 100.0% | 3.143% | 7.376% |

Worst observed block: **8.339%** (Bark 75.0%), the maximum across the standard workloads in every capture. Peaks are never averaged or reduced to a median. This is an observed spike, not a proven worst-case bound for untested settings or live projects.

Recommended mean and worst observed block peak: each at most 3.5%. Exceeding the recommendation is a warning, not a catalog rejection. **Warning: Mean 4.019% of the block budget at Speaker 12.5% is above the recommended 3.5%; make it lighter where you can (docs/profiling.md); Worst observed block peak 8.339% of the block budget across all measured workloads is above the recommended 3.5%; make it lighter where you can (docs/profiling.md).**

This is a synthetic measurement on the USB-MIDI command endpoint, not total device CPU, maximum polyphony or other combinations of control settings. Graphics are excluded. Callback tests exclude sample preparation, allocation, stock mixing and voice processing; they include stopwatch-call overhead and may include interrupt time. See docs/profiling.md for the versioned workloads.

Firmware SHA-256: `6214a33b95d779fe48950aaf2e73f4334f9033c84185a9d71baf482a174d82e1`.

Compile report SHA-256: `f8e0c73674f48a17e33ec8477cd65ab73aa82f6a5117178143f35a1872727ed7`.

Attribution uses the user-confirmed installed package, expected case order and exact report count; the device does not attest its firmware hash. Raw captures remain private because they contain device identity.
