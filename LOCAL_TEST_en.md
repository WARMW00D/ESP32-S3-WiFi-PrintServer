# Local print-server testing — 1.3.8

This is a source release, with no bundled firmware binaries. All three shared IPP encoders were physically tested on C6 0.2.7 with matching 600 dpi color pages. S3 1.3.8 target rebuild and regression testing of the new encoders remain pending; earlier S3 IPP and RAW printing were tested.

1. Open the sketch with its adjacent headers in Arduino IDE; follow the board/core/library settings in [README](README.md).
2. Connect the USB printer and join the same network. Check the detected IEEE 1284 command set on the dashboard.
3. Enable IPP/AirPrint; choose Auto or a supported language, color and duplex according to the actual printer.
4. Discover the printer or use `ipp://BOARD_IP:631/ipp/print`. Follow [AirPrint testing](AIRPRINT_TEST.md) and [language tests](MULTILANG_TEST.md).
5. Separately verify RAW 9100 and LPR 515 with a compatible manufacturer driver. Do not change the driver of an existing IPP queue.
6. For troubleshooting enable `PRINTSERVER_DEBUG=1`; default is 0.
