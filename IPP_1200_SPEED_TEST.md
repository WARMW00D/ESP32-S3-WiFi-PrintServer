# ESP32-S3 1.3.28 — 1200 dpi / IPP performance test

> Historical test notes for 1.3.28 and earlier. JPEG encoder and its tests were removed in 1.3.29. Current test: [IPP_DUAL_CORE_TEST.md](IPP_DUAL_CORE_TEST.md).

Только S3. C6/CH375B не меняется. Исходники без бинарника, поверх существующего проекта. В Arduino IDE включить PSRAM (тип согласно плате).

- 600 dpi — по умолчанию даже если PJL сообщает другой default. Если принтер сообщает только 1200 dpi, выбирается 1200 при поддержке конвертера.
- 300 dpi не предлагается клиентам IPP и отклоняется при валидации/растеризации. RAW/LPR не ограничены этим правилом.
- 1200 dpi предлагается только при явно полученном PJL списке разрешений и свободном блоке PSRAM >=100000 байт, в PCL XL или PS. PCL5 пока не поддерживает 1200 в IPP.
- 4 KiB USB-блоки IPP, 8 KiB буфер сокета, до 128 KiB для сжатых полос PCL XL в PSRAM, сокращены повторные проходы RLE/DeltaRow и обработка белых областей. При нехватке памяти используются меньшие буферы. JPEG по-прежнему отдельная опция, выключена по умолчанию.
- Параллельный конвейер CPU и прямой IPP pass-through пока не добавлены. RAW/LPR и USB-драйвер не менялись.

## Проверка на плате / Hardware smoke test

С CP2025 дождаться завершения PJL-опроса. Должно остаться только 600 dpi (RS600). Выбрать PCL XL, JPEG off:
```bat
python tools/ipp_profile_smoke.py 192.168.246.37 --repeat 2
python tools/airprint_pdf.py 192.168.246.37 test.pdf --color --dpi 600
```
Baseline 1.3.27: 3,387,049 B URF, 5,313,142 B XL, 52.3 s, 5189 USB transfers. Compare new time, output bytes, USB submitted/completed, `[IPP] Stream blocks`, XL band peak. Do not equate USB completion with physical completion.

Затем P2015d (без --color). После PJL INFO VARIABLES профиль должен показывать 600/1200, default 600 (RS600-1200). Выбрать PCL XL:
```bat
python tools/ipp_profile_smoke.py 192.168.246.37 --repeat 2
python tools/airprint_pdf.py 192.168.246.37 test.pdf --dpi 600
python tools/airprint_pdf.py 192.168.246.37 test.pdf --dpi 1200
```
Повторить 1200 в PostScript и проверить физические листы (мелкий текст, линии, пропорции, отсутствие ошибок). Переключить PCL5: профиль должен исключить 1200. Проверить обычную печать RAW/LPR.

1200 has four times as many raster pixels as 600; it may be slower. 1200-mode high-resolution physical output and real speed gain remain unverified. No guarantee that the printer renders at optical 1200 dpi merely because PJL advertises it.

## Native tests
```sh
python3 tests/high_resolution_roundtrip.py
python3 tests/pclxl_roundtrip.py
python3 tests/other_roundtrip.py
python3 tests/jpeg_roundtrip.py
```
Native 1200 dpi PWG and URF mono/RGB: PCL XL and PS streams independently decoded, pixel-exact to cropped source, PCL5 rejection. Older 300 dpi encoder fixtures remain as regression coverage only; production IPP no longer accepts 300.
