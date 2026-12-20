# Lossless PCL 5 and PostScript — S3 v1.3.23 test

> Historical development notes; included for diagnostics. See [CHANGELOG.md](CHANGELOG.md) and [JPEG_TEST.md](JPEG_TEST.md) for the current 1.3.24 release and hardware validation.
Based on S3 1.3.22. Auto order PCL XL → PCL 5 → PostScript unchanged.
PCL XL encoder and S3 USB stream policy unchanged. JPEG is not included:
lossy compression will be a separate opt-in test.

## PCL 5
RGB and monochrome cropped raster rectangles, white rows omitted, and
horizontal white margins reduced to byte/pixel boundaries (small slack to
avoid excessive band breaks). Explicit cursor, dimensions and raster start/end
per band. Select raw Mode 0, PackBits Mode 2 or DeltaRow Mode 3 per row according
to byte count, allowing for the mode-switch command. Each band starts with a
non-delta row; no dependency on previous bands or zero-length transfers.
Color PCL does not use Raster Y Offset to skip white: color index 0 is not
necessarily white. Native RAW/LPR PCL data bypasses the encoder as before.

## PostScript
Independent cropped raster image bands, white rows omitted. Each selects
RunLengthDecode (Level 2) or FlateDecode (Level 3) by encoded byte count, with
ASCII85 transport. Portable zlib fixed-Huffman LZ77 encoder plus Adler-32;
no external library. Bounded buffer up to 65532 bytes plus 4096-byte hash for
PS Flate, falls back to 32768 or 16384 byte raw bands. If allocation fails,
the previous full-page streaming encoder is used. No full-page framebuffer.

Manual fallback for compatibility in compiler flags (or define before
PwgRaster.h is included, not after):
- MOBILE_PRINT_PCL5_BANDS=0: previous PCL5 encoder.
- MOBILE_PRINT_PS_FLATE=0: cropped PS bands, Level 2 RLE only.
- MOBILE_PRINT_PS_BANDS=0: previous full-page PS Level 2 RLE.
PS printer language declaration alone does not guarantee LanguageLevel 3;
the Flate test is enabled by default here, not a production compatibility claim.

## Hardware testing
In portal AirPrint / IPP settings manually select PCL 5, then PostScript.
Print the same page:
    python tools/airprint_pdf.py 192.168.246.37 test.pdf --color --dpi 600
Check position, color, gradient, missing/wrong rows, toner coverage, physical
page completion. Repeat monochrome if desired. Save [IPP] output bytes,
job time, adaptive/bands/modes and USB end logs. Restore Auto after tests.

## Host verification
    python tests/deflate_roundtrip.py
    python tests/other_roundtrip.py
    python tests/pclxl_roundtrip.py

Independent Python reconstruction confirms lossless pixels. Ghostscript
interprets PS output (nullpage). PCL5 host parser is not a printer emulator.
Synthetic 600 dpi RGB stress page (full-width random rows plus sparse regions):
PCL5 295342 -> 259674 bytes; PS 2535785 -> 343725 bytes.
Synthetic 600 dpi mono: PCL5 16882 -> 5378; PS 104882 -> 6208.
These are not actual test.pdf sizes or physical print speed measurements.
Arduino target compilation and physical PCL5/PS verification pending.
Source overlay; not published to GitHub.
