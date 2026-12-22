# 1.3.32 — ESP32-S3 StreamAccel integration test

Основа: проверенная прошивка 1.3.31, commit 5a2b43ab08a5879112929c8265bde9016b7bc537. Результаты экспериментов: ESP32-StreamAccel 0.2.1 / Performance-Lab 0.4.8 (1320 строк измерений на шести конфигурациях; синтетические бенчмарки, не скорость принтера).

## Изменения / changes

- Прямой приём литеральных PWG/URF блоков (максимум 4 КиБ входного слота); не добавляется память на страницу. Останавливается на границе готовой строки, учитывает RGB пиксель, разделённый между TCP-блоками.
- Быстрое копирование chunked HTTP только внутри текущего чанка из существующего буфера; проверка CRLF, trailer и лимитов остаётся прежней.
- Моно: 1-bit DeviceK/sGray сдвиг по границе байтов; 8-bit Bayer с упаковкой 8 пикселей за итерацию. Сохранены полярность и хвостовые биты.
- PostScript: вычисление длины PackBits без записи в буфер, выбор Flate/RLE без изменения правил; PCL5: не копировать идентичный seed.
- Не применяется частный протокол StreamAccel (RAW/SAME/RLE16/LZ4), принтер его не понимает. Не добавляются библиотечная зависимость, staging, дополнительные задачи, SIMD или буферы. DeltaRow и Flate оставлены из 1.3.31, приоритет XL > PCL5 > PS и USB 8 КиБ неизменны.

Direct processing, bounded block decode, exact grouped mono packing, count-only RLE cost and identical seed skip. Printer stream is unchanged; no StreamAccel packet wrapper, new dependencies or staging. The existing dual-core pipeline keeps USB/TCP in the loop task.

## A/B на ESP32-S3

В PwgRaster.h по умолчанию MOBILE_PRINT_STREAM_ACCEL=1. Для контрольной сборки поменять 1 на 0, остальное не менять. Сравнить с 1.3.31 при одинаковом принтере, dpi, файле, цветности и очередях. В логе появляется stream accel=1/0.

CP2025: выбирать последовательно PCL XL, PCL5, PostScript через портал, 600 dpi, цвет.
```bat
python tools/airprint_pdf.py BOARD_IP test.pdf --color --dpi 600
```
P2015d (если доступен): 600 и 1200 dpi mono; 1200 только XL/PS.
```bat
python tools/airprint_pdf.py BOARD_IP test.pdf --dpi 1200
```
Сравнить job time, feed, drain, RLE, Delta, Flate, USB submit, количество байт PCL/PS. Лучше 2–3 повтора. Проверить качество и обычную RAW/LPR.

| baseline 1.3.31 | PCL XL | PCL5 | PostScript |
|---|---:|---:|---:|
| CP2025 RGB 600 dpi | 25.643 s / 5313142 B | 24.480 s / 3223643 B | 30.143 s / 2574889 B |
| P2015d mono 1200 dpi | 29.890 s / 695166 B | unsupported | 30.986 s / 530468 B |

## Native validation

- 24 combinations x 5 split sizes (1/2/5/4096/8191 bytes): identical output between acceleration on and off, 600/1200 dpi, PWG/URF, RGB, sGray 1/8-bit, DeviceK.
- 2000 mono/PackBits cases, exact-sized buffers, arbitrary bit offsets and Bayer phases, ASan/UBSan; LeakSanitizer disabled due to host environment.
- Existing independent 1200 dpi pixel roundtrip: four cases, XL and PS, PCL5 rejection.
- Pipeline test: exact streams for fixed/chunked, 7-byte socket reads, malformed chunk terminator, cancellation, USB failure, truncation, next job, CreateJob/SendDocument.
- Native synthetic mono test had a marked speedup; these are workstation times, not ESP32-S3 measurements. Color results varied; do not promise a hardware speedup.
- Arduino target build and physical tests pending. Legacy tests/run.sh already failed on a stale compression-mode assertion in 1.3.31; no change to that test here.

```bash
ASAN_OPTIONS=detect_leaks=0 python tests/stream_accel_roundtrip.py
python tests/pipeline_roundtrip.py
python tests/high_resolution_roundtrip.py
```

В 1.3.33 интеграция проверена на S3 с CP2025: цветные задания IPP 600 dpi во всех трёх языках завершили отправку USB; см. S3_SIZE_TEST.md.
