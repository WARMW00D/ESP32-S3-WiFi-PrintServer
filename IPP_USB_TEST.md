# IPP USB diagnostic — 1.3.22 (ESP32-S3)

> Historical development notes; included for diagnostics. See [CHANGELOG.md](CHANGELOG.md) and [JPEG_TEST.md](JPEG_TEST.md) for the current 1.3.24 release and hardware validation.
Based on 1.3.21. PCL XL adaptive output and Auto priority are unchanged.
IPP now uses the same USB stream policy as RAW/LPR: no automatic intermediate
ZLP, one final ZLP if the last transfer is packet-aligned, bounded unsolicited
Bulk IN read on stall, up to 30 seconds without progress. Printer replies
are logged in hex, never inserted into the IPP response. No retry/replay of
failed payload; only one final flush attempt. Idle PJL policy is restored.
A persistent stalled queue may still require printer/USB reconnect; no
automatic bus reset is attempted.

Test after canceling any stuck job and power-cycling the printer and ESP32:
```
python tools/airprint_pdf.py 192.168.246.37 test.pdf --color --dpi 600
```
Select Auto (or PCL XL) in the portal. Send logs from [USB] IPP start through
[USB] IPP end, including any [IPP] USB IN hex or printer error page.
If it still stalls, repeat after printer reset with PCL 5 manually selected.
For a PCL XL A/B build, set MOBILE_PRINT_XL_ADAPTIVE=0 before PwgRaster.h is
included (or in compiler flags): old protocol class 1.1. IPP_AUTO_ZLP=1
restores the previous auto-ZLP behavior for comparison only.
Native checks cover raster and tail logic, not the physical USB host.
Source overlay only; not production.
