# IPP profile / Профиль IPP — 1.3.27

Historical 1.3.27 test. For the new 1.3.28 resolution policy see [IPP_1200_SPEED_TEST.md](IPP_1200_SPEED_TEST.md).
 
This is the verification guide for the 1.3.27 S3 source release. C6 is unchanged.

## Changes / Изменения
- Named requested-attributes, all, printer-description, job-template; Get-Job-Attributes/Get-Jobs also filter requested attributes. Mandatory operation attributes remain. Complete 1setOf values and nested collections are retained.
- Static printer attributes cached; invalidated on model/device ID, effective profile, language, AirPrint setting or IP change. Status/supplies/up-time and queued-job count are generated live from existing caches. No USB polling added in IPP request handler.
- A4/300/600 are the converter's hard limits. If valid PJL CONFIG/VARIABLES explicitly report supported formats/resolution, advertise their intersection. CP2025 fixture: 600 dpi only; P2015d fixture: 300/600, not 1200. Before a complete PJL result the old A4/300/600 defaults remain. No intersection means no IPP jobs accepted. RAW/LPR not changed.
- Physical tray inventory via printer-input-tray / printer-output-tray. Auto source only; known tray names are not treated as individually selectable. No fabricated capacity or actual loaded paper size. media-ready / media-col-ready use IPP unknown.
- printer-supply and printer-supply-description expose known cached color levels as percent, unknown as -2. Preserve marker arrays and clear device-specific markers on hot-swap. No physical completion claim.

## Test on Windows / Проверка
1. Прошейте S3; дождитесь завершения автоопроса PJL (5 секунд + сами запросы).
2. В меню AirPrint / IPP проверьте активные возможности: формат, DPI, дуплекс, лотки.
3. Выполните:
   ```bat
   python tools/ipp_profile_smoke.py 192.168.246.37 --repeat 5
   python tools/ipp_windows_smoke.py 192.168.246.37
   python tools/airprint_pdf.py 192.168.246.37 test.pdf --color --dpi 600
   ```
   Для P2015d уберите --color; дополнительно проверьте 300 dpi и дуплекс из Windows. Для CP2025 после полученного PJL списка 600 dpi не отправляйте 300 dpi: новый профиль отвергнет его.
4. Проверьте обычную RAW/LPR печать драйвером Windows, автоустановку IPP, расходники и отсутствие бумаги. При смене принтера повторите запрос, значения старого принтера не должны оставаться.
5. Если Windows использует кеш старого профиля, переоткройте диалог или пересоздайте IPP-очередь для проверки; не меняйте прошивку C6.

## Host tests
```sh
g++ -std=c++17 -I. tests/ipp_profile_native.cpp -o /tmp/ipp-profile && /tmp/ipp-profile
g++ -std=c++17 -Wall -Wextra -Werror -Itests/shim -I. tests/ipp_server_profile_native.cpp -o /tmp/ipp-server && /tmp/ipp-server
```
Native mock HTTP server measured 3667 bytes for a full reply, 121 bytes for printer-name + printer-state (96.7% smaller). This is not a physical printer benchmark. Existing legacy tests/test_mobile_print.cpp expects PCL Mode 2 exclusively and fails that same assertion on 1.3.26; it is not counted as passed. Legacy check_xl.py also expects an older PCL XL header and fails on both 1.3.26 and 1.3.27. The generated PCL XL / PS mono/RGB 300/600 dpi files from both versions were compared byte-for-byte and are identical. Arduino build and physical USB validation performed by WARMW00D; independent full Arduino build and P2015d physical IPP verification remain pending.

Protocol references: RFC 8011 section 4.2.5; PWG 5100.13-2023 sections 6.6.9–6.6.11.

## Hardware results / Результаты реальной проверки (20 Dec 2026)

- HP Color LaserJet CP2025, ESP32-S3, USB: full IPP response before supplies refresh 3569 B; after refresh 4284 B.
- Two requested attributes (printer-name, printer-state): 136 B, 17.1 and 20.8 ms in the final run. Reduction with supplies present: 96.8%. Nested media collection: 302 B. Unknown attribute: 72 B.
- Resolution 600 dpi, A4, simplex, two input trays, one output tray, SRGB24.
- HP EWS: all four cartridge percentages and remaining-page values obtained; 3584 B and 306 ms. IPP reported four cached levels: 26/44/56/60%. Read the supplies again after USB reconnect if cache is empty.
- PCL XL 600 dpi color URF: 3,387,049 B input, 5,313,142 B USB output, 52.303 s, 5189/5189 transfers and no USB errors. Ordinary RAW job also succeeded. Physical page completion is not tracked by the server.
- P2015d fixture tested in host tests; physical IPP profile on that printer remains unverified.
