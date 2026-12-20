# ocr

Text capture from a BGRA frame (spec M4). Public headers have no WinRT types.

- `ocr_service.h`: `OcrService::recognize(image, request, &failure)`, `available_languages()`.
  Synchronous: call it from a worker thread. It runs the WinRT work on an MTA thread (inline if
  the caller is MTA, otherwise on a short-lived internal thread) and never changes the caller's
  apartment. The engine is created per call and released afterwards.
- `ocr_types.h`: `BgraImage` (non-owning view), `OcrResult` (`text()`, `one_line()`), `OcrFailure`
  (`MissingLanguage` + install steps, ...).
- `ocr_languages.h`: pure tag matching (`en` -> `en-US`) and install instructions.
- `ocr_image.h`: pure crop + bilinear rescale. Small crops are upscaled (short side to 360 px, up to
  4x), anything over `OcrEngine::MaxImageDimension` is downscaled.
- `tesseract_backend.h`: optional Tesseract backend. Interface and status only; nothing is
  downloaded or bundled (QUESTIONS Q4). Size figures are placeholders.

Bangla: Windows OCR has no documented Bangla recognizer, so `bn` usually yields `MissingLanguage`.
The real fix is the optional Tesseract `ben` pack.
