# ESP32-S3 1.3.30 — lossless compression and USB block-size test

> Historical 1.3.30 test. Hardware confirmed faster Flate and slower DeltaRow; see [1.3.31 correction](IPP_DELTA_ROLLBACK_TEST.md).

## Русский

Сравнение с 1.3.29: новый Flate использует таблицы фиксированных кодов Хаффмана, проверку совпадений целыми словами, исключение заведомо проигрывающих кандидатов, скользящий хеш и групповой расчёт Adler-32. PCL5/XL DeltaRow пропускает одинаковые области группами по четыре байта с точным побайтовым завершением. Результат сжатия на тестах побайтно совпадает с 1.3.29. Форматы печати и правила адаптивного выбора сохранены. JPEG не возвращён.

| Параметр | 1.3.29 | 1.3.30 |
|---|---:|---:|
| Входная очередь PSRAM | 8 × 4 КиБ | 8 × 4 КиБ |
| Выходная очередь PSRAM | 8 × 4 КиБ | 8 × 8 КиБ |
| Блок IPP | 4 КиБ | 8 КиБ |
| Запрашиваемый размер 4 USB DMA слотов | 4 КиБ | 8 КиБ |
| Сжатая полоса XL | 32 КиБ | 32 КиБ |

Очередь USB общая для IPP/RAW/LPR; буфер чтения TCP для RAW/LPR оставлен 4 КиБ. Если очередь USB не выделяется, пробуем 4 КиБ; `sendToPrinter()` разделяет блок в соответствии с фактической ёмкостью слота. Лог [USB] IPP DMA slot показывает фактическую ёмкость, предоставленную библиотекой. Если PSRAM недостаточно, двухъядерная обработка по-прежнему переходит в синхронный режим. Дополнительная память относительно 1.3.29: 32 КиБ PSRAM, до 16 КиБ DMA и 4 КиБ буфера кодировщика. Никаких изменений в C6.

Для повторного теста с 4 КиБ поменять `MOBILE_PRINT_USB_BLOCK_KIB` в RasterTransferConfig.h (или задать флаг компилятора): это также вернёт выходную очередь к 32 КиБ. Параметры Arduino IDE прежние.

### Проверка

На CP2025 по очереди выберите PCL XL, PCL5, PostScript:

```bat
python tools/airprint_pdf.py 192.168.246.37 test.pdf --color --dpi 600
```

| Режим | 1.3.29 время | 1.3.29 поток | Блоков 4 КиБ | Ожидаемые блоки 8 КиБ, если поток не изменился |
|---|---:|---:|---:|---:|
| PCL XL | 26,378 с | 5 313 142 | 1298 | 649 |
| PCL5 | 25,196 с | 3 223 643 | 788 | 394 |
| PostScript | 35,875 с | 2 574 889 | 629 | 315 |

Нужны строки `IPP DMA slot`, `Stream blocks`, `Profile mode`, `Pipeline input wait`, `USB IPP end`. Сравнить визуальное качество, несколько повторов; проверить RAW/LPR после IPP. Если размер DMA остаётся 4096, число USB submitted может быть больше числа Stream blocks. Не суммировать пересекающиеся времена профиля. 1200 dpi на P2015d по-прежнему ожидает физической проверки.

### Программные тесты

В сравнительном тесте на ПК (время в миллисекундах за 100 сжатий одной полосы; не прогноз для ESP32) получены следующие значения:

| Flate fixture | 1.3.29 | 1.3.30 |
|---|---:|---:|
| Однородная | 22,413 | 8,462 |
| Полосы | 21,139 | 11,987 |
| Градиент | 17,704 | 9,122 |
| Случайные данные | 97,482 | 55,388 |
| Смешанные | 33,409 | 18,362 |
| Повтор строки | 20,381 | 11,016 |

DeltaRow на одинаковых и редко меняющихся строках ускорился примерно в 2–2,6 раза; на сильно изменённых строках выигрыш отсутствует, отдельные тесты медленнее. Все выходные данные в сравнительном тесте, включая 400 случайных наборов и граничные размеры буферов, совпали с предыдущей версией. Тесты потоков с 4 и 8 КиБ, пикселей 600/1200 dpi и независимая zlib-декомпрессия прошли. Сборка Arduino на данной версии и аппаратное тестирование пока не выполнены. Скриншоты от предыдущих версий.

```sh
python3 tests/compression_compare.py /path/to/1.3.29
python3 tests/deflate_roundtrip.py
python3 tests/pipeline_roundtrip.py
python3 tests/high_resolution_roundtrip.py
python3 tests/pclxl_roundtrip.py
python3 tests/other_roundtrip.py
```

## English

S3 only. Fixed-Huffman Flate now uses read-only code tables, word-at-a-time match comparison, candidate rejection, a rolling hash and batched Adler-32. PCL5/XL DeltaRow skips equal words without changing offsets. Native compression comparison yields exactly the same bytes as 1.3.29. CPU timing above is a host benchmark, not an ESP32 result; dense DeltaRow inputs may be slower.

IPP emits 8 KiB blocks into a 64 KiB PSRAM output queue (32 KiB input queue unchanged). Request four 8 KiB USB DMA slots; fall back to four 4 KiB slots if allocation fails. Raw/LPR TCP chunks remain 4 KiB, sharing the existing DMA queue. The first IPP slot capacity is logged. Set `MOBILE_PRINT_USB_BLOCK_KIB=4` in RasterTransferConfig.h or compiler options for the old block and queue dimensions. The XL band stays 32 KiB.

Repeat the same color 600 dpi test with each language; check physical output, RAW/LPR, log timings and actual DMA capacity, then test conditional 1200 dpi on compatible hardware. No C6 changes. Real-board build and verification of 1.3.30 pending; no binary provided.
