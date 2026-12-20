# Changelog

## 1.3.24 — 2026-12-20 (stable source release)

- Publish the user-validated S3 firmware, including the 1.3.16–1.3.24 development changes.
- PCL XL first in Auto, then PCL 5 and PostScript; adaptive lossless PCL XL compression (Raw, RLE, DeltaRow) with cropping.
- Continuous RGB PCL 5 (Mode 0/2/3), cropped mono bands, adaptive PostScript RLE/Flate with buffered first-pass results.
- Optional photo JPEG for PCL XL and PostScript, disabled by default; lossless fallback on memory/codec failure.
- USB stream framing and stall recovery for RAW, LPR and IPP; no automatic intermediate ZLP by default. Existing native driver bytes are preserved.
- Windows IPP HTTP routing improvements, HP SSP-first manual supplies reads with bounded zero-length backoff, cached IPP status and optional BTHome v2 BLE telemetry/periodic USB refresh.
- Bilingual documentation and native encoder tests.
- WARMW00D confirmed ordinary printing and physical 600 dpi RGB IPP print quality for PCL 5, PCL XL and PostScript, including JPEG modes. Earlier S3 builds confirmed BLE paper status and toner telemetry.
- No prebuilt binary; full firmware build not independently reproduced in this workspace. Apple printing and Canon hardware remain unverified.
