# Performance

Measured 2026-12-21 on the release build with `python tests/perf/run_perf.py --runs 9`.
PC: Ryzen 9 9950X, GeForce RTX 5070 Ti, Windows 11. This is a fast PC. **A mid-range PC has not been measured.**

| Metric | Median | Worst | Budget | Result |
|---|---|---|---|---|
| Start to window visible | 37.1 ms | 39.7 ms | 250 ms | pass |
| Start to first video frame (1080p H.264) | 381.7 ms | **416.9 ms** | 400 ms | median passes, worst run is over |
| Start to first picture (12 MP JPEG) | 285.7 ms | 293.3 ms | 400 ms | pass |
| Seek to frame on screen | 7.9 ms | 37.0 ms | 150 ms | pass |
| Idle memory (private working set) | 24.6 MB | | 60 MB | pass |
| 1080p playback memory (private working set) | 92.6 MB | | 120 MB | pass |
| 1080p playback CPU (all cores = 100%) | 0.2 % | | 5 % | pass |
| Installer | 33.9 MB | | 80 MB | pass |

Notes

- Memory is the private working set, the figure Task Manager shows. The total working set when idle is 63.8 MB, because it also counts Windows DLLs shared with other programs. That is over 60 MB if the budget is meant that way.
- CPU is a share of all 32 threads. 0.2 % here is about 6 % of one thread.
- "Start" is process start with the disk cache warm (one unmeasured launch first). The first launch after a reboot is slower and is not measured.
- The first-frame time has little room. Opening a video creates the D3D11 device and loads the 100 MB libmpv DLL, so slower PCs may miss this budget.

Not measured: HEVC first frame, and the time for a cached seek preview (budget 100 ms).

## Duplicate finder with thousands of files

Measured 2026-12-21, 2560x1009 window, on generated files on an SSD: 5,770 files (1.8 GB, 40 of them 4K HEVC, 30 broken), and a folder of 120 4K files. "UI delay" is how long the window takes to answer a message.

| Metric | Before | After |
|---|---|---|
| First scan, 5,770 files | 225 s | 53 s |
| Same scan again, nothing changed | 0.24 s | 0.23 s |
| Delete one file right after a 4K scan | over 45 s | 0.4 s |
| Longest UI delay: hover, scroll, page switch | 12 ms | 15 ms |
| Longest UI delay while 1,515 files go to the Recycle Bin | not measured | 12 ms |
| Time per recycled file | not measured | 55 ms |
| Longest UI delay while a video opens (small / 4K) | 321 / 282 ms | 24 / 9 ms |
| Player memory on the results page | 51 MB | 45 MB |

- The first scan of 20 different 4K files takes about 43 s. The worker then peaks at about 1.1 GB. Limiting the decoder to 8 threads cut that to 0.7 GB but took 61 s, so it is not limited. The worker exits about a minute after the last job.
- Paused 4K playback uses 0.03 % CPU.
- Not measured: a hard disk (every file above was on an SSD) and a mid-range PC.
