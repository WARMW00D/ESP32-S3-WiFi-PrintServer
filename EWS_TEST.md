# S3 v1.3.17 — HP EWS SSP test / проверка

> Historical development notes; included for diagnostics. See [CHANGELOG.md](CHANGELOG.md) and [JPEG_TEST.md](JPEG_TEST.md) for the current 1.3.24 release and hardware validation.
Extract over S3 v1.3.15 or v1.3.16; source overlay, no binary. 
Обновление поверх S3 v1.3.15 или v1.3.16. C6 не изменён.
- First HP request: /hp/device/info_ssp.xml, HPLIP LF headers; if there are no valid numbers, request info_device_status.xml.
- USB native S3 host and 8192-byte read unchanged. Zero-length replies back off 2–50 ms, bounded by the original deadline. Once all four CMYK percentages AND estimated pages are present, stop after 300 ms without payload, or immediately at XML end.
- Full fields may be available even when XML trailer is truncated. Cached fields are flagged with age; stale levels are unknown in BLE/IPP, never fabricated. Cache scoped to current attachment.
- Manual supplies refresh by default. Smart Home settings unchanged; optional timed read calls the same routine.
- Test from portal Supplies: refresh, check four percentages and pages, then repeat after printing. Check /api/supplies and Serial log. Test smart_home_smoke.py as before.
- Проверить обновление расходников несколько раз, в т.ч. после печати. Ожидается SSP и при наличии всех полей короткая пауза (300 мс), но время зависит от принтера. Если поля не получены, остаётся штатный таймаут.
- No target compilation or physical test performed in this workspace.
