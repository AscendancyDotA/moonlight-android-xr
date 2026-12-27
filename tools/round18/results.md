# Round 18: why the desktop looks sharper in the diorama

Measured on a Quest 3S (runtime's screenshot, 1832 px an eye) with ChartXR (debug builds: a 2560x1440 chart in place of a stream) and
sharp.py. px = headset pixels a stream pixel gets in the middle of the picture; the lines are the share of the contrast left of lines
1, 2, 3 stream pixels wide. The owner's Quest 3 has not been measured, and his settings were not read.

| view, default size | sharpen | supersample | px | 1 px | 2 px | 3 px |
|---|---|---|---|---|---|---|
| flat 3D | off | off | 0.46 | 0.31 | 0.69 | 0.83 |
| flat 3D | quality | off | 0.46 | 0.44 | 0.85 | 0.92 |
| flat 3D | quality | quality | 0.46 | 0.09 | 0.46 | 0.78 |
| diorama | any | any | 0.75 | 0.05 | 0.47 | 0.69 |
| flat 3D, real size | quality | off | 0.80 to 0.85 | 0.28 | 0.73 to 0.83 | 0.88 to 0.93 |
| flat 3D, 49 % size | quality | off | 0.73 | 0.40 | 0.87 | 0.92 |

- Size is the cause: the diorama's scene shows every stream pixel 1.6 times as large as the default screen. Per stream pixel the flat
  screen keeps more contrast than the diorama, at the same size it is the sharper of the two.
- Supersampling (system layer flag) halves the contrast of 2 px lines on the flat screen and switches the sharpening off: quality/quality
  measures the same as off/quality. The diorama takes neither flag.
- Swapchain 2560x1440 an eye: the flat screen loses nothing before the compositor.
- Settings, Real size: 2.83 m wide at 1.47 to 1.58 m for the chart; 0 to 1 of about 900 refreshes missed in 10 s at 90 Hz.
- Head lock switched while running: straight ahead when locked, back at the old place after, in all three views.
- Not tried: a grab of the real size screen with a controller, a real stream, passthrough.
