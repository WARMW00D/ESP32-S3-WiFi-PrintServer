# ESP32-S3 v1.3.24 — compression and validation

> Historical test notes for 1.3.28 and earlier. JPEG encoder and its tests were removed in 1.3.29. Current test: [IPP_DUAL_CORE_TEST.md](IPP_DUAL_CORE_TEST.md).
Stable source release; C6 unchanged.

## PCL5
Default RGB returns to one continuous full-width raster preserving the DeltaRow
seed across the page, rather than resetting it hundreds of times. Adaptive
Mode0/2/3 remains; repeated rows take a short explicit delta. RGB white areas
are not skipped with Raster Y Offset (zero fill can have a nonwhite meaning).
Mono retains the cropped bands from 1.3.23. Compile-time
MOBILE_PRINT_PCL5_RGB_BANDS=1 restores the 1.3.23 RGB band approach.

## PostScript
Flate/RLE selection unchanged. Buffer the first Flate result when memory allows
and reuse it; otherwise count/replay is retained. The "Flate replay" counter
shows how many Flate bands required a second output pass. Cropping and
white-row skipping are retained. The existing Level 2 compatibility switches
are documented in PCL5_PS_TEST.md.

## JPEG option
AirPrint / IPP settings: **JPEG for color photos (PCL XL / PS, lossy)**.
Disabled by default, stored in NVS. Affects only IPP color raster jobs with
PCL XL or PS; PCL5, mono, RAW, LPR are not affected. Uses the SDK esp_new_jpeg
encoder bundled with compatible S3 Arduino cores (verified compile/link
with 3.3.12); if absent, checkbox is hidden. RGB888, quality 90,
4:4:4 chroma. JPEG is considered only for sufficiently wide/tall bands with
a substantial color component and little dark neutral content. It must
save at least 20% compared with the estimated lossless payload. This is a
heuristic, not guaranteed text recognition; mixed content can be lossy.
No resolution reduction. Each JPEG contains a complete independent image
with explicit dimensions (XL mode 2, PS DCTDecode). On allocation failure
or encoder failure the lossless path is used. XL attempts bounded raw
band buffers up to 192 KiB (smaller if needed) and a same-size work buffer;
PS up to 64 KiB with separate optional work buffers. No full-page framebuffer.
Selecting JPEG does not guarantee that any band will qualify; check counters.
No JPEG mode for C6 in this test.

## Physical test
Select each language manually and run the same command:
    python tools/airprint_pdf.py 192.168.246.37 test.pdf --color --dpi 600

1. JPEG off, PCL5: compare to the earlier 3.22 MB color PCL5 baseline.
2. JPEG off, PS: compare 2.57 MB and 67.7 s; see Flate replay.
3. JPEG on, PCL XL: compare 5.31 MB and 54.4 s.
4. JPEG on, PS: compare to step 2.
Check real paper: color, edges, band boundaries, small text and thin lines.
Restore Auto (PCL XL > PCL5 > PS) and turn JPEG off if needed.
USB transfer completion does not prove physical printing.

## Host verification
    python tests/other_roundtrip.py
    python tests/pclxl_roundtrip.py
    python tests/deflate_roundtrip.py
    python tests/jpeg_roundtrip.py

The native JPEG test uses Pillow as a stand-in encoder and verifies output
geometry, decoded JPEG, exact neutral text and fallback on codec failure.
PS is interpreted by Ghostscript when installed. This does not execute
the S3 SDK's JPEG encoder on hardware. Minimal S3 raster/JPEG sketch
compiled and linked using Arduino ESP32 core 3.3.12. Full firmware build was not independently reproduced in this workspace.

## Hardware validation / Аппаратная проверка — 2026-12-20

WARMW00D verified physical 600 dpi color printing with the same URF input (3387049 bytes), and ordinary printing.

| Language / Язык | JPEG | Output bytes | IPP job time |
|---|---|---:|---:|
| PCL 5 | Off | 3223643 | 45.428 s |
| PostScript | Off | 2574889 | 59.407 s |
| PCL XL | On | 4009588 | 62.879 s |
| PostScript | On | 2561039 | 61.841 s |

Printed pages were visually indistinguishable according to the tester. JPEG remains optional: smaller output does not necessarily mean faster printing. These timings are USB job completion, not physical sheet exit.
