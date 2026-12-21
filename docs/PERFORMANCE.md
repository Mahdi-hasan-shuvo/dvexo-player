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
