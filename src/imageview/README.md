# imageview

Model side of the image viewer (spec M2). The Direct2D view is in `src/ui`.

- `wic_decoder.h`: `decode(path, options)` returns premultiplied BGRA; `open_source(path, options)`
  returns a lazy `IWICBitmapSource` pipeline (scaler -> EXIF orientation -> PBGRA) that
  `CreateBitmapFromWicBitmap` can consume without an extra copy. `max_edge` downsizes on open.
  `AnimationDecoder` composites GIF frames (offsets, transparency, disposal, delays, loop
  count) one frame at a time. `supported_extensions()` comes from the installed WIC decoders,
  so HEIC/AVIF/WebP/JXR appear only when their codecs are installed.
- `image_metadata.h`: camera, date, exposure, f-number, ISO, focal length, GPS presence (never
  the coordinates), file size, color profile name (ICC `desc`/`mluc`).
- `folder_navigator.h`: next/previous through the folder in natural order with wraparound. It
  drops files that were deleted.
- `view_math.h`: fit/fill/1:1/fit-width, zoom ladder, zoom-around-cursor, pan clamping, rotation.
  Pure, no Windows headers.
- `orientation.h`: EXIF orientation 1..8 -> rotate + mirror.

All WIC functions need COM initialized on the calling thread (either apartment).
`wic_util.h` is internal.
