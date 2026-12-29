# ESP32-S3-PrintServer

🇬🇧 English | [🇷🇺 Русский](README_ru.md)

## Version 1.3.33 — stable source release (2026-12-22)

Compact PJL parser, shared decimal formatting and PackBits, offline packed dashboard, consistent blue action buttons across portal pages. No features or USB behavior removed. Existing 1.3.32 streaming acceleration, 600/1200 dpi profile and dual-core pipeline preserved. [Test instructions](S3_SIZE_TEST.md). User build and USB delivery verified on ESP32-S3 (8 MB PSRAM) + HP CP2025. All three 600 dpi RGB IPP jobs completed successfully.

| Metric | Before | 1.3.33 | Saved |
|---|---:|---:|---:|
| Flash (bytes) | 1,901,231 | 1,659,743 | 241,488 |
| Global variables (bytes) | 144,152 | 139,576 | 4,576 |

| Language | 1.3.31 USB delivery | 1.3.33 USB delivery | Output bytes (unchanged) |
|---|---:|---:|---:|
| PCL XL | 25.643 s | 26.015 s | 5,313,142 |
| PCL 5 | 24.480 s | 24.790 s | 3,223,643 |
| PostScript | 30.143 s | 30.387 s | 2,574,889 |

User approved the source release. All seven PJL queries completed in 15–17 ms; all 1,358 USB submissions completed without errors. No new firmware binary or independent target build. The current hardware log confirms IPP RGB 600 dpi delivery, not paper output; separate 1200 dpi, RAW/LPR, SNMP and BLE results are not logged for 1.3.33. Earlier 1.3.31 results and portal previews are retained below.

## Version 1.3.32 — StreamAccel integration test

Uses measured principles from [ESP32-StreamAccel 0.2.1](https://github.com/WARMW00D/ESP32-StreamAccel): direct processing without staging, bulk literal copies, grouped mono conversion, count-only RLE cost and no redundant seed copy. Chunked HTTP payload is copied in bounded spans from existing read-ahead, with original framing checks. Printer formats, lossless encoders, DeltaRow scan, DMA/queues, RAW/LPR, portal and SNMP are preserved.

Set `MOBILE_PRINT_STREAM_ACCEL=0` in PwgRaster.h before compiling for the reference path. See [STREAM_ACCEL_TEST.md](STREAM_ACCEL_TEST.md). Native tests passed; the integration is included in the hardware-tested 1.3.33 source release above.

## Version 1.3.31

Source release: IPP defaults to 600 dpi; 1200 dpi is enabled only with PJL confirmation, sufficient PSRAM and PCL XL/PostScript. 300 dpi is no longer advertised or accepted. The verified dual-core IPP design retains accelerated lossless Flate, 8 KiB output blocks, 32/64 KiB PSRAM input/output queues and a 4 KiB DMA allocation fallback. PCL5/XL DeltaRow reverts to the 1.3.29 scalar scan after physical timing showed a regression in 1.3.30. JPEG remains removed; the compressed PCL XL band remains 32 KiB. [Test results](IPP_DELTA_ROLLBACK_TEST.md).

IPP query optimization: requested-attributes filtering, cached static attributes and PJL-derived profile. Advertises only compatible converter formats and resolutions. Validated by WARMW00D on a physical USB printer: 600 dpi RGB IPP, RAW printing, tray and simplex detection, and all four cached CMYK supply levels. After supply refresh, the full response was 4284 bytes; requesting two attributes returned 136 bytes (96.8% smaller). [IPP profile verification](IPP_PROFILE_TEST.md).

SNMP discovery: PJL capabilities are queried 5 seconds after USB attach; cached memory, trays, languages, page count and available supplies are exposed to Windows. Disable automatic queries in Printer capabilities. Unknown values are not fabricated. Windows auto discovery validated by WARMW00D on CP2025. [PJL/SNMP](CAPABILITIES_TEST.md).

Physical validation of 1.3.31 (WARMW00D):

| Printer / mode | Language | USB transfer job time | Bytes |
|---|---|---:|---:|
| CP2025 RGB 600 dpi | PCL XL | 25.643 s | 5313142 |
| CP2025 RGB 600 dpi | PCL 5 | 24.480 s | 3223643 |
| CP2025 RGB 600 dpi | PostScript | 30.143 s | 2574889 |
| P2015d mono 1200 dpi | PCL XL | 29.890 s | 695166 |
| P2015d mono 1200 dpi | PostScript | 30.986 s | 530468 |

PCL 5 at 1200 dpi is correctly rejected. CP2025: Microsoft IPP, RAW and LPR also tested. P2015d duplex capability detected; physical two-sided printing is not yet verified. Job time ends at USB delivery, not paper output.

- Auto: **PCL XL → PCL 5 → PostScript**, based on the USB Device ID.
- Lossless compression: adaptive PCL XL Raw/RLE/DeltaRow, continuous RGB PCL 5, PostScript Flate/RLE with white-area cropping.
- Bounded PSRAM queues overlap raster conversion with TCP/USB; automatic single-core fallback. Native RAW/LPR data remains unchanged.
- Common USB stream policy for IPP, RAW and LPR; bounded Bulk IN reads on stalls. See [IPP_USB_TEST.md](IPP_USB_TEST.md).
- IPP exposes cached supplies and status. BTHome v2 BLE and periodic USB refresh are separately enabled in Smart Home. See [SMART_HOME_TEST.md](SMART_HOME_TEST.md).
- HP EWS: SSP (HPLIP LF) first, Device Status fallback, ZLP backoff and per-field cache. See [EWS_TEST.md](EWS_TEST.md).
- Verbose logging is opt-in via `PRINTSERVER_DEBUG=1` (off by default).

[Changelog](CHANGELOG.md). User-validated source release; no prebuilt binary. Canon hardware and Apple-device printing remain unverified.

Host tests: pipeline and 1200 dpi exact-pixel checks pass. Legacy tests/run.sh still fails a fixed compression-mode assertion on an all-white 300 dpi raster; the user-tested firmware is unchanged.

Turn a plain USB printer into a WiFi network printer using an ESP32-S3 as a
USB Host bridge — no Raspberry Pi, no dedicated PC required.

The ESP32-S3's native USB-OTG peripheral acts as a **USB Host**, talks
directly to the printer over its USB Printer Class interface, and exposes it
on your local network as a standard **Raw/JetDirect (port 9100)** and
**LPR/LPD (port 515)** printer — the same protocols real network printers
and print servers use. Any computer on the network (Windows, macOS, Linux)
can add it as a normal TCP/IP printer, install the manufacturer's driver,
and print to it wirelessly.

Built and tested against, for example, an **HP LaserJet P2015**, but should
work with any printer exposing a standard bidirectional USB Printer Class
(07/01) interface.

![Portal](Portal.png)

*Portal preview reconstructed from the firmware UI with example device data.*

## Apple AirPrint (iPhone, iPad and Mac)

The ESP32 exposes a driverless IPP print endpoint with Bonjour (mDNS) discovery and the AirPrint URF raster format. It advertises `_ipp._tcp` with the `_universal` subtype when AirPrint is enabled. The USB printer does not need its own Wi-Fi or AirPrint implementation.

**Setup**

1. Connect the USB printer to the print server and connect the Apple device to the same Wi-Fi/LAN.
2. Open the print server web portal → **AirPrint / IPP** (`http://BOARD_IP/airprint`).
3. Enable **AirPrint (URF / Bonjour)**. Set **Output language → Auto** or choose PCL 5, PCL XL, or PostScript supported by your printer. Set color and duplex according to the actual printer, then save.
4. On iPhone/iPad, open a document or photo, choose **Share → Print → Printer**, then select the detected printer model. On macOS, use **System Settings → Printers & Scanners → Add Printer** and select AirPrint if offered. No printer-specific driver is required for the AirPrint path.

The endpoint is `ipp://BOARD_IP:631/ipp/print`. Input formats are `image/urf` (when enabled) and `image/pwg-raster`. The client renders the document; the ESP32 streams PCL 5, PCL XL (PCL 6) or PostScript (Level 2+) to the USB printer. A4 600/1200 dpi, monochrome and RGB color are available subject to the selected printer capabilities. No native PDF/JPEG interpreter, Apple certification, or universal compatibility is claimed.

**Verification without an iPhone:** from the sketch directory, substitute the board IP:

```powershell
python -m pip install zeroconf pymupdf
python tools/airprint_smoke.py --discover
python tools/airprint_smoke.py 192.168.1.100
python tools/airprint_pdf.py 192.168.1.100 test.pdf --color --dpi 600
```

The URF protocol, Bonjour discovery, monochrome/color output and streaming were tested using PC scripts and a physical USB printer on earlier test builds. Apple iOS/iPadOS/macOS printing itself has **not yet been verified on Apple hardware**. See [AIRPRINT_TEST.md](AIRPRINT_TEST.md) for troubleshooting and detailed limitations.

## Android printing (IPP)

The new endpoint `ipp://BOARD_IP:631/ipp/print` accepts **PWG Raster** and
converts scanlines into PCL 5, PCL XL or PostScript according to the USB command set or manual setting. It advertises
`_ipp._tcp` via mDNS. Printing via Android Default Print Service and HP Print Service Plugin
has been verified; no Mopria or IPP Everywhere certification is claimed.

Current scope: **A4 portrait, 600 dpi by default / 1200 dpi when supported by PJL, PSRAM and encoder, monochrome or RGB, simplex or supported duplex, one copy, one active job**,
including multi-page documents. Supported PWG types are `black_1`,
`sgray_1`, `sgray_8` and `srgb_8` (color profile), with ordered dithering for gray and 6.35 mm margins.

### New in 1.2.3 — Wi-Fi client power saving

Wi-Fi modem sleep is enabled with `WiFi.setSleep(true)` when the device enters station/client mode. The standalone configuration access point is not changed.

### New in 1.2.2 — OLED diagnostics (test)

The SSD1306 is probed at 0x3C and 0x3D before initialization. The status dashboard shows the I²C response, address and display state. Test OLED flashes all pixels for approximately 500 ms, then restores the IP and restarts the 30-minute burn-in protection timer. A missing display can be retried using the button. I²C ACK does not prove pixel operation; verify visually. Hardware and firmware build not yet verified.

### New in 1.2.1 — USB and LPR reliability (test)

RAW retains write failures in the final job log even if the USB queue drains successfully. LPR validates framed file lengths and zero terminators, rejects failed transfers with a nonzero ACK, and waits for USB completion before acknowledging a data file. The legacy Windows streaming fallback remains available without a final success ACK. The existing USB queue and IPP compression are unchanged. Physical printing is not confirmed by an ACK. This test revision has not been built or hardware-tested.

### New in 1.2.0 — HP raster compression

IPP converts PWG Raster to PCL 5 using lossless raster compression mode 2
(TIFF PackBits), trims trailing white bytes and skips blank rows using Raster
Y Offset. PCL output is buffered in 1 KiB blocks, and raster processing is
batched to reduce overhead. This reduces USB traffic, especially on text pages.
RAW 9100 and LPR 515 remain unchanged: driver-generated data passes through
without recompression. The new compression code has not yet been validated
on physical hardware.

Connect the phone to the same Wi-Fi network or the ESP32 access point,
enable Android Default Print Service or Mopria, and select the detected USB printer model.
Add the board's IP manually if discovery fails. Start with
[test.pdf](test.pdf); see [LOCAL_TEST_en.md](LOCAL_TEST_en.md).

IPP owns USB while a job is active, preventing RAW/LPR/PJL interleaving.
IPP status/cancel sockets are serviced between bounded raster-processing batches. Existing RAW/LPR
handlers still block the main loop during their jobs; buffered USB
writes and the final flush can wait for the printer.

**AirPrint is supported (not Apple-certified); Bluetooth printing and native PDF/JPEG input are not implemented.** BTHome BLE is for telemetry only. The Android print service must rasterize PDFs. Cancellation
cannot retract pages already sent or printed. A completed IPP job means the
USB transfer succeeded, not that physical paper output was confirmed.
The portal password does not protect port 631.

## Supplies diagnostics

**USB supplies status:** HP EWS XML reported CMYK toner levels on a physical S3-connected printer. Canon PIXMA IVEC parser support is unverified on hardware; no Canon BJL/CAPT converter is included. The portal uses its selected UI language and color-coded bars; estimated remaining pages are shown when reported by the printer. Partial replies are labeled, and unavailable values remain unknown. Cached supplies are exposed via IPP and optional BTHome BLE; SNMP exposes available cached toner levels.

Open /supplies or the Supplies link on the dashboard. Manual refresh reads USB only when no print job is active. HP EWS XML uses a separate vendor-specific interface FF/01/01; Canon IVEC reads the printer bulk IN without sending a command (protocol approach from [ngxson/esp32-usb-to-airprint](https://github.com/ngxson/esp32-usb-to-airprint), MIT). Background supply polling is off by default and can be enabled in Smart Home. Unknown values remain unknown. This is diagnostic support only: Canon BJL raster printing is not implemented. See [SUPPLIES_TEST.md](SUPPLIES_TEST.md).

1.3.31 menu previews reconstructed from firmware HTML with CP2025 and P2015d example data (not live device screenshots):

![AirPrint / IPP](Portal-airprint-EN-preview.png)

![Supplies](Portal-supplies-EN-preview.png)

![Printer capabilities](Portal-capabilities-EN-preview.png)

![Smart Home](Portal-smart-home-EN-preview.png)

## Smart Home: IPP and BTHome v2

The print server can act as a printer-status sensor without a custom Home Assistant component or MQTT broker. It supports two independent interfaces:

| Data | IPP over Wi-Fi | BTHome v2 BLE |
|---|---|---|
| Printer state / job transfer | Printer state and reason attributes | Connectivity, running |
| Paper empty / problem | Printer state reasons when USB status is known | Paper empty, problem |
| Toner or ink level | Detected IPP markers (0–100%) | Black, Cyan, Magenta, Yellow, combined Color |
| Estimated pages remaining | Web portal and JSON API only | Web portal and JSON API only |

Available measurements depend on the USB printer and its diagnostic protocol. Job transfer is not physical page completion.

### Configure the print server

1. Open `http://BOARD_IP/supplies` and click **Refresh** to populate the cartridge cache.
2. Open **Smart Home** (`http://BOARD_IP/smart-home`). IPP supplies reporting is enabled by default.
3. Enable **BTHome BLE** if desired. Set the BLE data refresh interval (5–60 seconds, default 10).
4. Stay with manual USB refresh (0 minutes, default) or choose automatic refresh every 15–120 minutes. Auto refresh runs only when the server is idle and the printer reports ready; it may wake the printer. Save the settings.

IPP and BLE read cached measurements, not the USB printer directly. Cached levels expire after 24 hours; stale and unavailable readings remain unknown. IPP uses -2, BLE uses -1 for unknown toner levels. BLE omits paper/problem fields when USB status is unknown; receivers may retain the last reading. Check connectivity before using those values.

### Home Assistant over Wi-Fi

In **Settings → Devices & services**, accept the discovered printer or add the [Internet Printing Protocol (IPP)](https://www.home-assistant.io/integrations/ipp/) integration manually. Use the board's IP address, port 631 and resource `/ipp/print` (URI `ipp://BOARD_IP:631/ipp/print`). Refresh cartridges before setup so marker entities can be discovered. The server does not supply a lifetime page counter; remaining-page estimates are available in the portal and `/api/supplies`.

### Home Assistant over BLE

Enable the [Bluetooth integration](https://www.home-assistant.io/integrations/bluetooth/) using a compatible adapter or Bluetooth proxy within range, then accept the discovered [BTHome](https://www.home-assistant.io/integrations/bthome/) device (short advertised name `PS`, service UUID `FCD2`). The toner values are generic signed count objects (0x59), transmitted in fixed order Black, Cyan, Magenta, Yellow, Color. Rename the corresponding entities to match that order if needed. Unknown (-1) is not an empty cartridge.

Advertisements are non-connectable and unencrypted; anyone within BLE range can read them. No pairing or bindkey is required. BLE is telemetry only, not a way to send print jobs. Disable BLE when not needed.

### Check from a computer without Home Assistant

```bash
python tools/smart_home_smoke.py BOARD_IP --require-markers
python -m pip install bleak
python tools/smart_home_smoke.py --ble --seconds 60
```

A BLE-capable adapter is needed for the second check. Remove/reinsert paper to verify the paper-empty and problem flags, and compare levels with the portal. Example output (values depend on the printer):

```text
Connected=True, Paper empty=False, Problem=False, Sending job=False,
Black=27, Cyan=45, Magenta=56, Yellow=61, Color=unknown
```

BLE discovery, levels and paper-state changes were verified by WARMW00D using a Windows PC. The Home Assistant integration itself has not yet been tested on hardware. See [SMART_HOME_TEST.md](SMART_HOME_TEST.md) for packet details and verification.

## Printer languages (USB diagnostics)

The portal shows the printer's own IEEE 1284 command set (CMD/COMMAND SET) on the dashboard and the AirPrint / IPP settings page. The API `/api/status` also exposes `languages`, `pcl5Declaration`, `pclXLDeclared` and `postscriptDeclared`. This is a passive reading of the USB identity already retrieved at enumeration, with no additional PJL query or print job.

Auto uses **PCL XL → PCL 5 → PostScript**, from IEEE 1284 CMD/COMMAND SET. Bare PCL is a legacy PCL 5 candidate (its version is unspecified). If no suitable token exists, IPP reports unavailable until manual selection. An example declared command set is `CMD:PJL,PML,PCLXL,POSTSCRIPT,PCL;`; this triggers PCL XL. USB declarations do not guarantee physical compatibility.

To verify PCL XL and PostScript printing, create separate Windows Standard TCP/IP RAW 9100 queues with the matching manufacturer's PCL 6 / PS drivers and print a test page. Do not replace the Microsoft IPP Class Driver in an existing IPP queue.

Read the current printer identity without reflashing: `python tools/printer_languages.py BOARD_IP` (add `--auth` if the portal is password-protected).



### IPP output language

On the AirPrint / IPP settings page select Auto, PCL 5, PCL XL or PostScript independently of printer manufacturer. The selected language is shown on that page, in `/api/status` (`ippOutputLanguage`, `ippLanguageSetting`) and in the job log. Choose color/duplex manually when autodetection is incomplete. Auto does not perform test printing; unsupported/unknown languages stop IPP jobs without sending printer data.

PCL 5 uses adaptive Mode 0/2/3, continuous full-width RGB and cropped monochrome bands. PCL XL class 2.1 selects Raw/RLE/DeltaRow, crops white margins and skips white rows (class 1.1 fallback). PostScript selects RLE or Flate with ASCII85 (Flate requires Level 3; Level 2 compatibility is available via build flags). All stream with bounded memory. Since 1.3.29, IPP encoders are lossless only. RAW 9100 / LPR 515 forward native driver data unchanged. PCL XL jobs must use a consistent resolution. See [IPP_DUAL_CORE_TEST.md](IPP_DUAL_CORE_TEST.md) for details and results.

To test a new encoder, select its language in the portal and run `python tools/airprint_pdf.py BOARD_IP test.pdf --dpi 600`; add `--color` for RGB. Repeat for each language. The native RAW test `tools/printer_language_smoke.py` verifies printer language support but does not exercise IPP encoders. Host tests: `bash tests/run.sh` and `bash tests/run_raster_languages.sh` (Ghostscript optional for PS interpreter check).

## Windows printing — automatic IPP or manufacturer driver

**Driverless IPP (for compatible printers)**

1. Connect the USB printer and the PC to the same trusted LAN.
2. In Windows Settings → Printers & scanners → Add device, select the USB printer's detected model. The mDNS hostname of the bridge is unchanged.
3. Windows may take some time to install **Microsoft IPP Class Driver**. The printer properties may show that driver as the model; this is normal. Color, A4 and supported resolutions come from IPP capabilities.
4. Print the bundled [test.pdf](test.pdf). PWG Raster / URF are converted to the configured native printer language. No printer-specific driver is required for this mode, but the printer must accept the emitted raster commands. Host-based proprietary or unsupported printer languages still require a matching driver via RAW/LPR.

**Manufacturer's printer driver (optional, RAW port 9100)**

Windows may identify a Standard TCP/IP port as **Generic Network Card**, even though the bridge exposes the real USB IEEE 1284 model via SNMP. Wait for the PJL capability cache to populate, then use the automatically detected settings if available. If Windows cannot select the driver, choose the driver matching your printer manually:

1. Add a printer manually using its TCP/IP address → TCP/IP Device; use the bridge IP.
2. Select Standard TCP/IP Port, protocol **RAW**, port **9100**. Generic Network Card is acceptable.
3. Choose the **manufacturer and exact printer model** (or a compatible driver recommended by the manufacturer). If the driver is missing, install a compatible signed driver from Windows Update or the printer manufacturer's website. Select a printer language supported by the actual device.
4. For an existing RAW queue, change the driver in Printer properties → Advanced → Driver. Verify that the port remains RAW 9100.
5. The manufacturer's driver generates printer-ready data in the language supported by the printer, and the bridge forwards those bytes unchanged. Do **not** replace the Microsoft IPP Class Driver on an existing IPP queue with a conventional manufacturer driver; create a separate RAW 9100 queue instead. Keep **SNMP Status Enabled** checked in the port settings: community `public` (read-only), device index `1`. Disable it only if Windows incorrectly reports the printer offline.

Automatic OEM-driver selection is not guaranteed. The Microsoft IPP driver installation and PWG Raster printing were verified on C6; a model-specific manufacturer driver could be selected manually, but replacing the IPP driver with it failed. Use a separate RAW 9100 queue. Android Default Print Service and HP print plugin printing were verified; HP plugin printer-info retrieval still fails. The PPM port-count type has been corrected: a Windows TCP/IP capture on S3 1.3.6 confirmed successful discovery of RAW 9100, the actual IEEE 1284 Device ID and ready status. OEM auto-selection still did not occur; the driver can be selected manually. A future comparison with a real network printer may clarify driver matching.

### Test PDF and debug option

[Test PDF (English)](test.pdf) is a one-page A4 color calibration sheet. Photograph: **Vultilion**, [source](https://www.flickr.com/photos/vultilion/6056698931/), [CC BY 2.0](https://creativecommons.org/licenses/by/2.0/), cropped. The image is also distributed as `flower.jpg` in scikit-learn's sample dataset.

`PRINTSERVER_DEBUG` defaults to `0` in the sketch. Set it to `1` for verbose IPP status requests, SNMP OID traces, SSDP traffic and detailed timing/profile output. Startup, errors and job summaries remain visible by default. See [AIRPRINT_TEST.md](AIRPRINT_TEST.md).

## Features

- **USB Host bridge** — ESP32-S3's native USB-OTG port drives the printer
  directly; no PC/Pi needed once flashed.
- **Two network print protocols** — Raw/AppSocket on port 9100 and LPR/LPD
  on port 515, both running simultaneously.
- **Real printer identification** — reads the actual USB string descriptors
  (manufacturer/product/serial) reported by the device during enumeration,
  no guessing from VID/PID tables.
- **USB status monitoring / manual PJL** — polls USB Printer Class GET_PORT_STATUS without sending print data; detailed PJL is manual only.
- **Web dashboard** — a small dark-themed control panel served by the board
  itself: printer state, USB connection details, WiFi info, free memory,
  and step-by-step printer-setup instructions for Windows and macOS with
  the live IP/model substituted in automatically.
- **WiFi setup with network scanning** — the setup page can scan for nearby
  networks and list them (with signal strength and lock icon for secured
  ones) instead of requiring the SSID to be typed by hand; manual entry is
  still available for hidden networks.
- **WPA2-Enterprise (802.1X) support** — in addition to regular WPA2-PSK
  (or open) networks, the setup page can also join PEAP/TTLS+MSCHAPv2
  WPA2-Enterprise networks (e.g. `eduroam` or a corporate WiFi with a
  RADIUS server), using an Identity/Username/Password prompt instead of
  a plain network password.
- **Legacy EAP (TLS 1.0, optional, disabled by default)** — for old RADIUS
  servers (e.g. Cisco ACS) requiring TLS 1.0 for PEAP/MSCHAPv2.
  Normal WPA2-Enterprise uses the stock ESP32 core; this is a build-time
  option, not a portal setting or an automatic fallback.
  To enable it, install [ChulaWiFi](https://github.com/myelosoft/ChulaWiFi)
  separately via Arduino IDE's Library Manager or Add .ZIP Library,
  then uncomment `// #define USE_LEGACY_EAP_TLS` near the top of the sketch
  and rebuild/upload. The external library is not bundled.
  Use a library version compatible with the installed Arduino-ESP32 core
  (upstream lists 3.3.x / 4.0.x); the existing SSID, Identity, Username and
  Password settings remain unchanged. The Serial Monitor reports the
  selected EAP TLS client, not the negotiated TLS version.
  To revert, comment the define again and rebuild/upload.
  **Security:** TLS 1.0/1.1 are deprecated ([RFC 8996](https://www.rfc-editor.org/rfc/rfc8996)).
  Use this only temporarily on a trusted legacy network; prefer updating
  the RADIUS server. The library's own connection helper is not used.
  Authentication with this print server still needs hardware validation.
- **Bilingual UI (RU/EN)** — a single button toggles the whole portal
  between Russian and English; the choice is saved to flash (NVS) and
  survives reboots.
- **Optional portal password** — the whole web interface (dashboard, setup
  page, and every API route) can be protected with an HTTP Basic Auth
  password (login `admin`), settable from either the setup page or the
  dashboard. Left blank, the portal stays open — this is opt-in, not
  required.
- **Optional 0.91" I2C OLED status display** — shows a boot splash and then
  the board's current IP address (home-network IP once connected, or the
  access point's `192.168.4.1` while it isn't), auto-sized to make the best
  use of the small screen via `Adafruit_GFX`'s own text-measurement API.
  Fully optional and gated behind a single `#define` — leave it disabled
  and neither the extra libraries nor the wiring are needed at all.
- **Reliable large-job transfer** — print data is sent through the USB
  Host library's asynchronous write queue with a generous, configurable
  timeout, rather than a single fixed-length blocking write. This avoids
  silently corrupting large jobs (e.g. image-heavy PCL XL jobs) when the
  printer briefly stalls to process data internally — a failure is now
  reported honestly instead of being retried in a way that could duplicate
  bytes on the wire.
- **mDNS + SSDP/UPnP discovery** — the board announces itself on the
  network so it shows up automatically where supported.
- **WiFi setup portal with a real fallback** — on first boot (or after a
  settings reset) the board starts its own access point with a captive
  setup page; no hard-coded credentials in the source. **Printing works
  immediately through this access point too** (`192.168.4.1`), even before
  — or entirely without — configuring a home network, and it keeps working
  as a fallback any time the configured network becomes unreachable.

## Hardware

- An ESP32-S3 board with a native USB-OTG port (tested on an N16R8 module:
  16 MB flash / 8 MB PSRAM).
- A USB Host cable connecting the board's OTG port to the printer's USB-B
  port. **Note:** most ESP32-S3 dev boards have *two* USB-C connectors —
  only one of them is wired to the native USB-OTG peripheral and can act
  as a host; the other is a UART-to-USB bridge used for flashing and is
  not usable for this purpose.
- **Solder jumpers.** Many ESP32-S3 boards ship with two solder-bridge
  pads on the PCB that need to be bridged (shorted) with a blob of solder
  before USB Host mode works at all:
  - the **OTG** jumper — enables the native USB-OTG port for Host mode;
    without it the port stays in device-only mode and no printer will
    ever be detected;
  - the **RGB** jumper — powers the onboard addressable RGB LED, used
    here for at-a-glance status (not required for printing itself, but
    worth bridging if you want the status LED to work).

  Check your specific board's silkscreen/schematic for the exact pad
  labels and location — naming varies slightly between vendors.
- **Optional: a 0.91" I2C OLED display** (SSD1306, 128×32) if you want the
  IP address shown on a screen rather than only checked via the web
  dashboard. Four wires (VCC/GND/SDA/SCL) to any free GPIO pins that don't
  conflict with the ones already used by the reset button and the RGB LED.

![Device-1](ESP32-S3-PrintServer-device-1.png)
![Device-2](ESP32-S3-PrintServer-device-2.png)

## Known-good / known-tricky printers

Any printer with a genuine PCL, PostScript, or similar printer-side
language and a standard USB Printer Class interface should work well,
since the print job is just a pre-rendered byte stream relayed as-is.

Cheap **"GDI" / host-based printers** (e.g. many Canon printers using the
proprietary CAPT protocol) generate the raster data on the PC and often
rely on a tight, low-latency, bidirectional exchange with the printer
during printing. Bridging that reliably over WiFi is a fundamentally
different — and harder — problem than relaying a finished PCL/PostScript
stream, and hasn't been tested here. Your mileage may vary.

## Arduino IDE setup

Board package: **esp32 by Espressif Systems**.

> **Important — core version.** Arduino-ESP32 core **3.3.11** (based on
> ESP-IDF 5.5.5) has a confirmed regression that breaks the native USB Host
> driver on the ESP32-S3 (`HUB: Root port reset failed`, no device ever
> enumerates — see
> [espressif/arduino-esp32#12783](https://github.com/espressif/arduino-esp32/issues/12783)).
> Use **3.3.10** (or whichever version fixes this upstream) via Boards
> Manager until that regression is resolved.

Board settings used during development:

| Setting | Value |
|---|---|
| Board | ESP32S3 Dev Module |
| USB CDC On Boot | Disabled |
| USB Mode | USB-OTG (TinyUSB) |
| Upload Mode | UART0 / Hardware CDC |
| Flash Size | 16MB |
| Partition Scheme | 16M Flash (3MB APP / 9.9MB FATFS) |
| PSRAM | OPI PSRAM |

## Libraries

- [EspUsbHost](https://github.com/tanakamasayuki/EspUsbHost) — Arduino
  wrapper around ESP-IDF's native `usb_host.h` USB Host stack.
- Standard ESP32 Arduino core libraries: `WiFi`, `WiFiUdp`, `ESPmDNS`,
  `Preferences`, `WebServer`.
- Only if the optional OLED display is enabled (`ENABLE_OLED_DISPLAY 1`):
  `Adafruit_SSD1306` and `Adafruit_GFX` (both installable via the Arduino
  Library Manager). With the display disabled, neither is required.

## Quick start

1. Install the board settings above in Arduino IDE, including the core
   version note.
2. Flash the sketch.
3. On first boot the board starts an access point called
   `PrintServer-Setup` (password configured by `AP_PASSWORD` in the sketch). **You can print right away
   through this access point** — connect a computer to it and add a
   network printer pointing at `192.168.4.1` (Raw port 9100 or LPR port
   515), no home WiFi required. This also works any time the board can't
   reach your configured network, so it always falls back to a usable
   printer instead of going silent.
4. To also make it reachable on your regular home network, open
   `http://192.168.4.1` while connected to that access point, either scan
   for and pick your network or type its SSID manually, and enter its
   password (or Identity/Username/Password for a WPA2-Enterprise network).
   You can optionally set a portal password on the very same page.
5. Once connected to your home network, open the board's IP address in a
   browser for the live dashboard, or visit
   `http://ESP32-PrintServer.local` if your OS supports mDNS.
6. On your computer, add a new network printer pointing at whichever
   address applies (the board's home-network IP once configured, or
   `192.168.4.1` while it's still just running its own access point) —
   either **Raw/AppSocket on port 9100** or **LPR on port 515** — and
   install the printer's normal driver. Step-by-step instructions for both
   Windows and macOS are shown right on the dashboard, with your printer's
   actual model name and the board's current IP filled in automatically.

## Acknowledgements

This project was built collaboratively with **[Claude](https://claude.com)**
(Anthropic) — from the initial hardware bring-up and USB protocol
debugging, through diagnosing a genuinely nasty upstream Arduino-ESP32
core regression, to the web dashboard, bilingual UI, WPA2-Enterprise
support, and the optional OLED status display. 🤖

## Project participation

The IPP/PWG Raster to PCL 5 implementation, 600 dpi and duplex support, diagnostics, host tests and documentation were developed with **[OpenAI ChatGPT / Codex](https://openai.com/chatgpt/)**. WARMW00D provided ESP32-S3 and HP LaserJet P2015d hardware validation and feedback.

## License

MIT 
