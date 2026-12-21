// Spawns worker.exe through WorkerClient: ping, dupes.scan on a temp folder (with
// generated samples when present), errors, crash recovery, shutdown.
#include "common/paths.h"
#include "common/strings.h"
#include "dupes/media_cache.h"
#include "worker/ipc_protocol.h"
#include "worker/worker_client.h"

#include <chrono>
#include <condition_variable>
#include <doctest/doctest.h>
#include <fstream>
#include <mutex>
#include <random>
#include <vector>

#include <windows.h>

using namespace dvexo;
using namespace dvexo::worker;
using nlohmann::json;

namespace {

class TempDir {
public:
    TempDir() {
        std::random_device rd;
        path_ = std::filesystem::temp_directory_path() / (L"dvexo_worker_test_" + std::to_wstring(rd()));
        std::filesystem::create_directories(path_);
    }
    ~TempDir() {
        std::error_code ec;
        std::filesystem::remove_all(path_, ec);
    }
    const std::filesystem::path& path() const { return path_; }

private:
    std::filesystem::path path_;
};

class Collector {
public:
    void on_event(const WorkerEvent& e) {
        std::lock_guard lock(mu_);
        events_.push_back(e);
        cv_.notify_all();
    }
    // Waits for the terminal (result/error) event of `id`.
    std::optional<WorkerEvent> wait_final(int64_t id, int timeout_ms = 60000) {
        std::unique_lock lock(mu_);
        std::optional<WorkerEvent> found;
        cv_.wait_for(lock, std::chrono::milliseconds(timeout_ms), [&] {
            for (const auto& e : events_)
                if (e.id == id && (e.event == "result" || e.event == "error")) {
                    found = e;
                    return true;
                }
            return false;
        });
        return found;
    }
    int count(int64_t id, const std::string& event) {
        std::lock_guard lock(mu_);
        int n = 0;
        for (const auto& e : events_)
            n += (e.id == id && e.event == event) ? 1 : 0;
        return n;
    }

private:
    std::mutex mu_;
    std::condition_variable cv_;
    std::vector<WorkerEvent> events_;
};

std::string u8(const std::filesystem::path& p) {
    return narrow(p.wstring());
}

WorkerClient::Options client_options(Collector& c, const std::filesystem::path& data_root) {
    WorkerClient::Options o;
    o.worker_exe = paths::exe_dir() / L"worker.exe";
    o.pipe_name = L"\\\\.\\pipe\\dvexo-worker-test-" + std::to_wstring(GetCurrentProcessId());
    o.extra_args = {L"--idle-ms", L"3000", L"--data-root", L"\"" + data_root.wstring() + L"\""};
    o.on_event = [&c](const WorkerEvent& e) { c.on_event(e); };
    return o;
}

} // namespace

TEST_CASE("worker: ping, scan, errors, crash recovery, shutdown") {
    TempDir tmp;
    const auto media = tmp.path() / L"media";
    const auto data = tmp.path() / L"data";
    std::filesystem::create_directories(media);
    const std::filesystem::path samples = widen(DVEXO_SAMPLES_DIR);
    const bool have_samples = std::filesystem::exists(samples / L"h264_1080p.mp4");
    if (have_samples) {
        std::filesystem::copy_file(samples / L"h264_1080p.mp4", media / L"a.mp4");
        std::filesystem::copy_file(samples / L"h264_1080p.mp4",
                                   media / L"\u09AC\u09BE\u0982\u09B2\u09BE copy.mp4");
        for (const wchar_t* f :
             {L"hevc_720p.mkv", L"vp9_480p.webm", L"still.png", L"corrupt_header.mkv", L"corrupt_random.mp4",
              L"corrupt_truncated.mp4", L"zero_byte.mp4", L"audio_only.m4a"})
            if (std::filesystem::exists(samples / f)) std::filesystem::copy_file(samples / f, media / f);
    } else {
        MESSAGE("tests/samples/generated missing: scanning synthetic files only (run tools/make_samples.py)");
        std::string bytes(200'000, 'x');
        std::ofstream(media / L"a.mp4", std::ios::binary) << bytes;
        std::ofstream(media / L"\u09AC\u09BE\u0982\u09B2\u09BE copy.mp4", std::ios::binary) << bytes;
    }

    Collector events;
    WorkerClient client(client_options(events, data));

    // ping
    auto ping = client.send(req::kPing);
    REQUIRE(ping.ok());
    auto pong = events.wait_final(ping.value(), 10000);
    REQUIRE(pong.has_value());
    CHECK(pong->event == "result");
    CHECK(pong->data["version"] == kProtocolVersion);
    const DWORD pid1 = pong->data["pid"].get<DWORD>();

    // scan
    json params = {{"roots", {u8(media)}}, {"cache_path", u8(data / L"media_cache.db")}};
    auto scan = client.send(req::kDupesScan, params);
    REQUIRE(scan.ok());
    auto res = events.wait_final(scan.value(), 120000);
    REQUIRE(res.has_value());
    REQUIRE(res->event == "result");
    CHECK(events.count(scan.value(), "progress") >= 1);
    CHECK_FALSE(res->data["cancelled"].get<bool>());
    bool found_exact = false;
    for (const auto& g : res->data["groups"]) {
        if (g["match"] == "exact" && g["items"].size() == 2) {
            found_exact = true;
            if (have_samples) CHECK(g["items"][0]["width"].get<int>() == 1920);
        }
    }
    CHECK(found_exact);
    for (const auto& g : res->data["groups"]) {
        std::string line =
            g["match"].get<std::string>() + " d=" + std::to_string(g["distance"].get<double>()) + ":";
        for (const auto& it : g["items"])
            line += " " +
                    narrow(std::filesystem::path(widen(it["path"].get<std::string>())).filename().wstring());
        MESSAGE(line);
    }
    if (have_samples) {
        // Re-encodes at 1080p/720p/480p of the same clip must form one similar-video group.
        bool found_similar = false;
        for (const auto& g : res->data["groups"])
            if (g["match"] == "similar_video")
                for (const auto& it : g["items"])
                    found_similar |= it["path"].get<std::string>().ends_with("hevc_720p.mkv");
        CHECK(found_similar);
        // ... and the signature must be real picture data, not five flat (black) frames.
        auto cache = dupes::MediaCache::open(data / L"media_cache.db");
        REQUIRE(cache.ok());
        WIN32_FILE_ATTRIBUTE_DATA fa{};
        REQUIRE(GetFileAttributesExW((media / L"a.mp4").c_str(), GetFileExInfoStandard, &fa));
        dupes::FileEntry fe;
        fe.path = media / L"a.mp4";
        fe.size = (static_cast<uint64_t>(fa.nFileSizeHigh) << 32) | fa.nFileSizeLow;
        fe.mtime = static_cast<int64_t>((static_cast<uint64_t>(fa.ftLastWriteTime.dwHighDateTime) << 32) |
                                        fa.ftLastWriteTime.dwLowDateTime);
        auto rec = cache.value()->get(fe);
        REQUIRE(rec.has_value());
        REQUIRE(rec->dhashes.size() == 5);
        int nonzero = 0;
        for (auto h : rec->dhashes)
            nonzero += h != 0;
        CHECK(nonzero >= 4);
        MESSAGE("a.mp4 dhashes: " << std::hex << rec->dhashes[0] << " " << rec->dhashes[2] << " "
                                  << rec->dhashes[4]);
    }
    MESSAGE("scan result: " << res->data["stats"].dump() << " skipped=" << res->data["skipped"].dump());

    // rescan hits the cache
    auto scan2 = client.send(req::kDupesScan, params);
    auto res2 = events.wait_final(scan2.value(), 60000);
    REQUIRE(res2.has_value());
    CHECK(res2->data["stats"]["decoded"].get<int>() == 0);

    // seek preview (BMP in --data-root)
    if (have_samples) {
        auto pv = client.send(req::kSeekPreview,
                              {{"path", u8(media / L"a.mp4")}, {"time", 1.0}, {"max_edge", 160}});
        auto pr = events.wait_final(pv.value(), 20000);
        REQUIRE(pr.has_value());
        CHECK(pr->event == "result");
        if (pr->event == "result") {
            CHECK(pr->data["width"].get<int>() == 160);
            CHECK(std::filesystem::exists(widen(pr->data["file"].get<std::string>())));
            const std::filesystem::path file = widen(pr->data["file"].get<std::string>());
            CHECK(file.wstring().starts_with(data.wstring()));

            // Same position again: answered from the disk cache, the file is not rewritten.
            // (A marker in the last pixel byte survives only if nothing decodes over it.)
            {
                std::fstream f(file, std::ios::in | std::ios::out | std::ios::binary);
                f.seekp(-1, std::ios::end);
                f.put('\x5A');
            }
            auto again = client.send(req::kSeekPreview,
                                     {{"path", u8(media / L"a.mp4")}, {"time", 1.0}, {"max_edge", 160}});
            auto ar = events.wait_final(again.value(), 20000);
            REQUIRE(ar.has_value());
            CHECK(ar->data["file"] == pr->data["file"]);
            CHECK(ar->data["width"].get<int>() == 160);
            {
                std::ifstream f(file, std::ios::binary);
                f.seekg(-1, std::ios::end);
                CHECK(f.get() == 0x5A);
            }
            // A damaged cache file is replaced, not returned.
            std::filesystem::resize_file(file, 40);
            auto fixed = client.send(req::kSeekPreview,
                                     {{"path", u8(media / L"a.mp4")}, {"time", 1.0}, {"max_edge", 160}});
            auto fr = events.wait_final(fixed.value(), 20000);
            REQUIRE(fr.has_value());
            CHECK(fr->event == "result");
            CHECK(std::filesystem::file_size(file) > 1000);
        }
    }

    // errors: unknown type, permanent delete refused, cancel of unknown job
    auto bad = client.send("nope");
    CHECK(events.wait_final(bad.value(), 5000)->data["code"] == "unknown_type");
    auto del = client.send(req::kDupesAction, {{"action", "delete"}, {"paths", {u8(media / L"a.mp4")}}});
    CHECK(events.wait_final(del.value(), 5000)->data["code"] == "bad_request");
    CHECK(std::filesystem::exists(media / L"a.mp4"));
    auto cancel = client.send(req::kDupesCancel, {{"job", 999999}});
    CHECK(events.wait_final(cancel.value(), 5000)->data["found"] == false);

    // crash: kill the worker mid-scan; the pending request fails cleanly, next send respawns.
    auto scan3 = client.send(req::kDupesScan, {{"roots", {u8(media)}}, {"use_cache", false}});
    REQUIRE(scan3.ok());
    HANDLE proc = OpenProcess(PROCESS_TERMINATE | SYNCHRONIZE, FALSE, pid1);
    REQUIRE(proc != nullptr);
    TerminateProcess(proc, 99);
    WaitForSingleObject(proc, 5000);
    CloseHandle(proc);
    auto crashed = events.wait_final(scan3.value(), 10000);
    REQUIRE(crashed.has_value());
    if (crashed->event == "error") CHECK(crashed->data["code"] == "worker_disconnected");
    for (int i = 0; i < 50 && client.connected(); ++i)
        Sleep(20);
    CHECK_FALSE(client.connected());

    auto ping2 = client.send(req::kPing);
    REQUIRE(ping2.ok());
    auto pong2 = events.wait_final(ping2.value(), 10000);
    REQUIRE(pong2.has_value());
    CHECK(pong2->data["pid"].get<DWORD>() != pid1);

    // shutdown
    auto bye = client.send(req::kShutdown);
    REQUIRE(events.wait_final(bye.value(), 5000).has_value());
    for (int i = 0; i < 100 && client.connected(); ++i)
        Sleep(20);
    CHECK_FALSE(client.connected());
    // Let the worker release files in tmp before the folder is removed.
    HANDLE p2 = OpenProcess(SYNCHRONIZE, FALSE, pong2->data["pid"].get<DWORD>());
    if (p2) {
        CHECK(WaitForSingleObject(p2, 5000) == WAIT_OBJECT_0);
        CloseHandle(p2);
    }
}

TEST_CASE("worker: exits by itself when idle") {
    TempDir tmp;
    Collector events;
    auto opts = client_options(events, tmp.path());
    opts.pipe_name += L"-idle";
    opts.extra_args[1] = L"500";
    DWORD pid = 0;
    {
        WorkerClient client(opts);
        auto ping = client.send(req::kPing);
        REQUIRE(ping.ok());
        auto pong = events.wait_final(ping.value(), 10000);
        REQUIRE(pong.has_value());
        pid = pong->data["pid"].get<DWORD>();
    } // client disconnects
    HANDLE p = OpenProcess(SYNCHRONIZE, FALSE, pid);
    REQUIRE(p != nullptr);
    CHECK(WaitForSingleObject(p, 5000) == WAIT_OBJECT_0);
    CloseHandle(p);
}

TEST_CASE("worker: an idle worker exits while a client is connected, and the next request restarts it") {
    TempDir tmp;
    Collector events;
    auto opts = client_options(events, tmp.path());
    opts.pipe_name += L"-idle2";
    opts.extra_args[1] = L"300";
    WorkerClient client(opts);
    auto ping = client.send(req::kPing);
    REQUIRE(ping.ok());
    REQUIRE(events.wait_final(ping.value(), 10000).has_value());
    for (int i = 0; i < 250 && client.connected(); ++i)
        Sleep(20);
    CHECK_FALSE(client.connected());
    auto again = client.send(req::kPing);
    REQUIRE(again.ok());
    auto pong = events.wait_final(again.value(), 10000);
    REQUIRE(pong.has_value());
    CHECK(pong->event == "result");
}

TEST_CASE("worker: file actions do not wait for scans, and never remove the last copy") {
    TempDir tmp;
    const auto media = tmp.path() / L"media";
    std::filesystem::create_directories(media);
    for (int i = 0; i < 40; ++i)
        std::ofstream(media / (L"f" + std::to_wstring(i) + L".mp4"), std::ios::binary) << std::string(300'000, 'x');
    Collector events;
    auto opts = client_options(events, tmp.path() / L"data");
    opts.pipe_name += L"-lanes";
    WorkerClient client(opts);
    // More paused scans than any thread pool would have threads for.
    std::vector<int64_t> scans;
    for (int i = 0; i < 6; ++i) {
        auto s = client.send(req::kDupesScan, {{"roots", {u8(media)}}, {"use_cache", false}});
        REQUIRE(s.ok());
        scans.push_back(s.value());
        client.send(req::kDupesPause, {{"job", s.value()}});
    }
    const auto recycle = [&](const std::filesystem::path& file, const std::filesystem::path& keep) {
        auto a = client.send(req::kDupesAction,
                             {{"action", "recycle"}, {"paths", {u8(file)}}, {"keep", {u8(keep)}}});
        REQUIRE(a.ok());
        auto r = events.wait_final(a.value(), 5000);
        REQUIRE(r.has_value());
        REQUIRE(r->event == "result");
        return r->data["results"][0];
    };
    // The other copy is gone from disk: refused, the file stays.
    auto r = recycle(media / L"f0.mp4", media / L"missing.mp4");
    CHECK(r["ok"] == false);
    CHECK(r["gone"] == false);
    CHECK(std::filesystem::exists(media / L"f0.mp4"));
    // The file itself is gone: reported as such.
    r = recycle(media / L"missing.mp4", media / L"f0.mp4");
    CHECK(r["ok"] == false);
    CHECK(r["gone"] == true);
    // Locked by another program: reported, not removed.
    HANDLE lock = CreateFileW((media / L"f1.mp4").c_str(), GENERIC_READ, 0, nullptr, OPEN_EXISTING, 0, nullptr);
    REQUIRE(lock != INVALID_HANDLE_VALUE);
    r = recycle(media / L"f1.mp4", media / L"f0.mp4");
    CHECK(r["ok"] == false);
    CHECK(r["error"].get<std::string>().find("in use") != std::string::npos);
    CloseHandle(lock);
    CHECK(std::filesystem::exists(media / L"f1.mp4"));
    for (auto id : scans) client.send(req::kDupesCancel, {{"job", id}});
    for (auto id : scans) CHECK(events.wait_final(id, 10000).has_value());
    auto bye = client.send(req::kShutdown);
    events.wait_final(bye.value(), 5000);
    for (int i = 0; i < 100 && client.connected(); ++i)
        Sleep(20);
    Sleep(200);
}
