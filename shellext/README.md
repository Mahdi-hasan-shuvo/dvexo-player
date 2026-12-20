# shellext: `thumbhost.dll`

The Explorer thumbnail provider for video files (`IThumbnailProvider` + `IInitializeWithStream`).
It has no Qt and no global state beyond the COM lock count. Its only runtime dependency is `libmpv-2.dll`, which is delay-loaded.

## How it works

1. Explorer's thumbnail surrogate (`dllhost.exe`, process-isolated) creates the object and calls `Initialize(IStream*)`. **`DisableProcessIsolation` is never set**, so a decoder crash takes down only the surrogate, never Explorer.
2. `GetThumbnail(cx)`:
   - delay-loads `libmpv-2.dll` from the folder that holds `thumbhost.dll` (`mpv_loader.cpp`, using `LoadLibraryExW` with `LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR`). The surrogate's DLL search path is never changed. If libmpv or one of its imports (for example `vulkan-1.dll`) is missing, the call returns `HRESULT_FROM_WIN32(ERROR_MOD_NOT_FOUND)` and nothing crashes.
   - marshals the stream into a worker thread's MTA (`CoMarshalInterThreadInterfaceInStream`). libmpv reads it from its demuxer thread through `mpv_stream_cb_add_ro` (`dvexostream://` protocol, see `istream_source.h` for the apartment rules).
   - the worker runs `core::FrameGrabber::grab_representative()`. It tries a keyframe seek at `OffsetPercent` (default 10 %). If that frame is near-black, it tries exact seeks at 30 % and then 50 %.
   - the caller waits with `CoWaitForMultipleHandles`, which keeps servicing COM calls in case the stream lives in the caller's STA, for at most `TimeoutMs` (default 3000 ms). On timeout it returns `HRESULT_FROM_WIN32(ERROR_TIMEOUT)` straight away and **abandons** the worker. The worker holds its own module reference (`FreeLibraryAndExitThread`), so the DLL cannot unload under it. It finishes once its own mpv timeouts fire.
   - the result is a top-down 32 bpp DIB section with `WTSAT_RGB` (opaque), whose longest side is at most `cx`. Frames are never upscaled.

**Trade-off of abandonment:** if a read on the stream blocks forever (for example a dead network share), the abandoned thread and its mpv core stay alive until the read returns or the surrogate is recycled. Explorer itself is never blocked for longer than the timeout.

## Settings (optional, per user)

`HKCU\Software\DvexoPlayer\Thumbnails`, all DWORD values, read on every call:

| Value | Default | Range |
|---|---|---|
| `OffsetPercent` | 10 | 0-90 |
| `TimeoutMs` | 3000 | 500-10000 |

## Registration

The CLSID is `{EB42BB51-2962-4670-9829-24D43C1D4F49}` (see `thumbhost_ids.h`). Never change it after release.

Registration is per-user only (`HKCU\Software\Classes`) and needs no admin rights:
- `CLSID\{...}\InprocServer32` = full DLL path, `ThreadingModel=Apartment`
- `.<ext>\ShellEx\{e357fccd-a995-4576-b01f-234630154e96}` (Windows' own handler lives here, so ours must override it here)
- `SystemFileAssociations\.<ext>\ShellEx\{e357fccd-...}`

The extensions are mp4, m4v, mkv, webm, avi, mov, wmv, flv, ts, m2ts, mts, mpg, mpeg, 3gp and ogv.

If a different handler was already registered in HKCU, it is saved under `HKCU\Software\DvexoPlayer\Thumbnails\PreviousHandlers` and restored on unregister. Unregistering removes only values that point to our CLSID, and deletes a key only if it ends up empty.

Manual test registration (removes cleanly):

```
regsvr32 /n /i:user build\debug\bin\thumbhost.dll      # register for the current user
regsvr32 /u /n /i:user build\debug\bin\thumbhost.dll   # unregister
```

`DllRegisterServer` and `DllUnregisterServer` do the same per-user work. The installer registers the copy in the install folder with `DllInstall(TRUE, L"user")`, or `regsvr32 /n /i:user`, and unregisters it on uninstall.

After you register, run `ie4uinit.exe -show` or restart Explorer. Delete the thumbnail cache (Disk Cleanup > Thumbnails) to see fresh thumbnails for files that were already cached.

## Tests

`tests/integration/thumbhost` loads the DLL with `LoadLibrary`, calls `DllGetClassObject` directly and never touches the registry. It covers valid videos, a Bangla file name, a path longer than 260 characters, zero-byte, corrupt and audio-only files, a sparse 4 GB file, an STA-bound stream and a hanging stream (timeout). Run `python tools/make_samples.py` first.
