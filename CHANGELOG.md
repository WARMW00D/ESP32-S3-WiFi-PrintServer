# Changelog

## 1.3.33 — stable source release (2026-12-22)

- Port compact PJL tokenization and decimal formatting from C6. Share PackBits count/emit with optional A/B switch.
- Pack dashboard HTML offline; preserve server-side locale substitutions and OLED controls. Reuse shared blue button style on IPP, supplies, capabilities, Smart Home and WiFi setup; destructive/reset and language controls remain red.
- Keep all features, USB transport, S3 Flate and dual-core pipeline. User build: flash 1,901,231 → 1,659,743 B; globals 144,152 → 139,576 B. HP CP2025 RGB 600 dpi: XL 26.015 s / 5,313,142 B, PCL5 24.790 s / 3,223,643 B, PS 30.387 s / 2,574,889 B. Output sizes identical to 1.3.31; all 1,358 USB submissions completed without errors. Physical paper completion not tracked. No independent Arduino rebuild or new firmware binary.

## 1.3.32 — S3 StreamAccel integration test

- Copy literal raster spans and buffered chunked HTTP payload in bounded blocks; preserve framing.
- Direct mono conversion by eight pixels; preserve DeviceK/sGray polarity, Bayer phases and padding.
- Count-only PackBits for PostScript RLE cost; avoid redundant identical PCL5 seed copy.
- A/B compile switch, unchanged DeltaRow/Flate syntax and USB/queue policy. Native matrix: exact printer streams; hardware verification of these changes included in 1.3.33.

## 1.3.31 — S3 source release (2026-12-21)

- Restore the exact PCL5 and PCL XL DeltaRow routines from 1.3.29 after hardware timing showed a regression.
- Keep accelerated Flate, 8 KiB USB blocks, DMA fallback, 32/64 KiB queues, 32 KiB XL band and the dual-core design unchanged.
- Native pipeline and 1200 dpi exact-pixel checks pass; legacy tests/run.sh fails a fixed compression-mode assertion on a white 300 dpi raster. User physical validation: CP2025 600 dpi XL 25.643 s, PCL5 24.480 s, PS 30.143 s; Microsoft IPP, RAW/LPR successful. P2015d mono 1200 dpi XL 29.890 s, PS 30.986 s; PCL5 1200 dpi rejected. No bundled firmware binary; C6 unchanged.
- Refresh bilingual portal previews from firmware HTML.

## 1.3.30 — S3 compression and USB block-size test

- Accelerate fixed-Huffman Flate (lookup codes, bounded match skipping, rolling three-byte hash and batched Adler-32) and PCL5/XL DeltaRow equal runs while preserving exact compressed output.
- IPP output blocks and requested USB DMA slot size 8 KiB, output PSRAM queue 64 KiB, input 32 KiB unchanged. Four USB slots; fallback to 4 KiB slots on allocation failure, compile-time A/B flag. RAW/LPR network chunk remains 4 KiB.
- Retain 32 KiB XL band, lossless encoders and existing priority. Hardware 600 dpi IPP: XL 26.134 s, PCL5 24.941 s, PS 29.941 s; 8 KiB DMA confirmed, zero USB errors. Flate faster, DeltaRow slower. 1200 dpi physical validation pending. C6 unchanged.

## 1.3.29 — S3 dual-core IPP test

- Remove optional lossy JPEG encoding (portal, NVS and encoder); retain lossless compression and transparent RAW/LPR forwarding.
- Raster conversion worker on the opposite core; bounded 64 KiB PSRAM queues, single-core fallback and main-loop-only USB/TCP calls.
- Profile receive, feed/drain, span, RLE, delta, Flate, queue waits and USB submission/flush; 32 KiB default compressed XL band, configurable 32/64/128/256 KiB.
- Native stream/pixel and failure-path tests pass. Physical 600 dpi IPP: XL 26.378 s, PCL5 25.196 s, PS 35.875 s; 1200 dpi physical validation pending. No C6 changes.

## 1.3.28 — S3 resolution and stream test

- IPP 600 dpi default, conditional 1200 dpi (PJL + PSRAM + XL/PS), reject 300 dpi.
- 4 KiB IPP output writes, 8 KiB receive buffer, up to 128 KiB compressed XL band in PSRAM, faster raster span and row encoding.
- Native pixel roundtrips and IPP profile validation pass. Physical 600 dpi tests: PCL5 34.702 s, PCL XL 44.698 s, PostScript 48.371 s; JPEG was slower on the test document. 1200 dpi physical validation pending. No C6 changes.

## 1.3.27 — IPP profile source release (2026-12-20)

- Filter named IPP attributes and group requests, preserving multivalue and nested collections. Cache static encoding and invalidate on model, profile or IP change.
- Derive A4/resolution intersection and tray inventory from per-device PJL; keep automatic tray selection and manual color/duplex overrides.
- Live status, normalized printer-supply/marker arrays, unknown loaded media; job completion means USB transfer, not physical delivery.
- Preserve existing encoder and USB stream policy; reject disallowed raster resolutions before output. Hardware-validated source release; no binary.

- Hardware test: 4284-byte full IPP response with CMYK levels, 136-byte two-attribute response; 600 dpi RGB PCL XL job transferred to USB in 52.3 s, RAW job and USB re-enumeration successful.

## 1.3.26 — SNMP discovery source release (2026-12-20)

- One PJL query per loop after 5-second attach delay, optional in portal; stop automatic PJL sequence on failure.
- Parse reported trays, installed/available memory, paper formats, resolution and duplex.
- Read-only SNMP tray identity, unknown capacities, installed memory. Deferred page-count and compatible supplies refresh on relevant SNMP requests.
- 10-second post-job USB quiet period; this is not physical completion detection.

## 1.3.25 — capabilities test

- Manual PJL INFO categories, per-device raw response cache and bilingual portal.
- SNMP reports declared memory, PDLs, verified page count and cached supplies. Unknown tray/path/vendor values remain absent.
- No automatic PJL polling added; test on physical printers required.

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
