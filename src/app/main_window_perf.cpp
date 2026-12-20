// Scripted benchmark (--perf-full), driven by tests/perf/run_perf.py:
//   first frame → settle 2 s → measure CPU and memory over 10 s of playback →
//   10 keyframe seeks (command → frame on screen) → write report → exit.
#include "app/main_window.h"

#include <psapi.h>

namespace dvexo::app {
namespace {

constexpr UINT_PTR kTimerPerfStep = 6;

double process_cpu_ms() {
    FILETIME c, e, k, u;
    GetProcessTimes(GetCurrentProcess(), &c, &e, &k, &u);
    auto to64 = [](FILETIME f) { return (static_cast<uint64_t>(f.dwHighDateTime) << 32) | f.dwLowDateTime; };
    return static_cast<double>(to64(k) + to64(u)) / 10000.0;
}

double wall_ms() {
    LARGE_INTEGER f, c;
    QueryPerformanceFrequency(&f);
    QueryPerformanceCounter(&c);
    return static_cast<double>(c.QuadPart) * 1000.0 / static_cast<double>(f.QuadPart);
}

} // namespace

void MainWindow::perf_on_first_frame() {
    perf_stage_ = 1;
    SetTimer(hwnd_, kTimerPerfStep, 2000, nullptr);  // settle
}

void MainWindow::perf_step() {
    switch (perf_stage_) {
    case 1:  // start CPU window
        perf_cpu_start_ = process_cpu_ms();
        perf_wall_start_ = wall_ms();
        perf_stage_ = 2;
        SetTimer(hwnd_, kTimerPerfStep, 10000, nullptr);
        break;
    case 2: {  // end CPU window, sample memory, start seeks
        SYSTEM_INFO si;
        GetSystemInfo(&si);
        const double cpu = process_cpu_ms() - perf_cpu_start_, wall = wall_ms() - perf_wall_start_;
        perf_cpu_percent_ = cpu / wall / si.dwNumberOfProcessors * 100.0;  // Task Manager style
        PROCESS_MEMORY_COUNTERS_EX2 pmc{};
        pmc.cb = sizeof(pmc);
        GetProcessMemoryInfo(GetCurrentProcess(), reinterpret_cast<PROCESS_MEMORY_COUNTERS*>(&pmc), sizeof(pmc));
        perf_play_pws_mb_ = pmc.PrivateWorkingSetSize / 1048576.0;
        perf_play_private_mb_ = pmc.PrivateUsage / 1048576.0;
        perf_stage_ = 3;
        [[fallthrough]];
    }
    case 3: {  // next seek
        if (perf_seek_ms_.size() >= 10) {
            write_perf_report();
            PostMessageW(hwnd_, WM_CLOSE, 0, 0);
            return;
        }
        const double d = player_.state().duration;
        const double frac = 0.05 + 0.09 * static_cast<double>(perf_seek_ms_.size());
        perf_seek_sent_ = wall_ms();
        perf_stage_ = 4;
        player_.seek_absolute(d * frac, false);
        break;
    }
    default: break;
    }
}

void MainWindow::perf_on_restart() {
    if (perf_stage_ != 4) return;
    perf_seek_ms_.push_back(wall_ms() - perf_seek_sent_);
    perf_stage_ = 3;
    SetTimer(hwnd_, kTimerPerfStep, 300, nullptr);
}

} // namespace dvexo::app
