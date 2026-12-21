# ESP32-S3 1.3.29 — IPP dual-core lossless test

> Historical 1.3.29 test plan. Physical 600 dpi transfers passed. Current version: [IPP_COMPRESSION_SPEED_TEST.md](IPP_COMPRESSION_SPEED_TEST.md).

## Русский

- JPEG для растрового IPP удалён из прошивки и настроек. RAW/LPR передают исходные данные драйвера как раньше, включая нативный JPEG, если драйвер его использует.
- По умолчанию отдельная задача кодирует URF/PWG в PCL5, PCL XL или PostScript на другом ядре. Основная задача обслуживает сеть и USB. Две очереди по 8 блоков × 4096 байт в PSRAM, всего 64 КиБ. Если памяти недостаточно для очередей (или для сохранения доступного режима 1200 dpi) либо не удалось создать задачу, используется прежний синхронный конвертер. При отмене/ошибке очередь останавливается; частично переданное задание не повторяется автоматически.
- 600 dpi — по умолчанию. 1200 dpi только при подтверждённой поддержке и достаточной памяти, PCL XL/PS. Режим 300 dpi не предлагается и не принимается через IPP.
- Сжатая полоса XL: 32 КиБ по умолчанию. Флаг сборки `MOBILE_PRINT_XL_BAND_KIB` = 32/64/128/256. Можно изменить значение по умолчанию в PwgRaster.h. Это ограничение буфера сжатых данных, не высота полосы в пикселях. `MOBILE_PRINT_PIPELINE=0` (флаг компилятора или значение в RasterPipeline.h) отключает рабочую задачу для сравнительного теста. Настройки платы прежние — см. README_ru.md.
- Снимки портала в архиве иллюстрируют предыдущую версию; не подтверждают внешнее оформление 1.3.29.

### Проверка

На CP2025 выбрать PCL XL, PCL 5 и PostScript по очереди, запустить для каждого:
```bat
python tools/airprint_pdf.py 192.168.246.37 test.pdf --color --dpi 600
```
Сравнить с 1.3.28 (выше было 4 КиБ на USB и 128 КиБ полосы XL):
 
| Режим | Размер, байт | Время |
|---|---:|---:|
| PCL5 | 3223643 | 34.702 с |
| PCL XL | 5539950 | 44.698 с |
| PS | 2574889 | 48.371 с |
| PCL XL JPEG | 4262763 | 47.541 с |
| PS JPEG | 2561039 | 50.779 с |

Ждём полного вывода листа, сравниваем содержимое. После IPP — обычная RAW/LPR печать, затем снова IPP. Проверить несколько повторов. Для P2015d (позже) проверить профиль `python tools/ipp_profile_smoke.py 192.168.246.37`, затем ч/б 600 и 1200 dpi с PCL XL и PS. Физический тест 1200 ещё не выполнен.

`[IPP] Raster pipeline=1` — двухъядерный режим. `Profile mode=dual` и `Pipeline input wait/output wait` — время ожидания очередей; `USB submit` включает время подачи блоков, `final flush` — ожидание завершения переданных USB операций. Span/RLE/Delta/Flate — время внутри соответствующих операций; эти интервалы могут пересекаться с другими замерами, поэтому не суммировать их как полное время задания. Завершение IPP всё ещё означает передачу в USB, а не физический выход листа.

### Программные тесты

```sh
python3 tests/pipeline_roundtrip.py
python3 tests/high_resolution_roundtrip.py
python3 tests/pclxl_roundtrip.py
python3 tests/other_roundtrip.py
python3 tests/xl_band_benchmark.py
```

Двухпоточная имитация выдаёт идентичный однопоточному поток байт для одного и того же размера полосы. Синтетический RGB-тест размера полосы:

| Буфер | 600 dpi, байт | 1200 dpi, байт |
|---|---:|---:|
| 32 КиБ | 261447 | 390875 |
| 64 КиБ | 262942 | 425432 |
| 128 КиБ | 292792 | 428662 |
| 256 КиБ | 292737 | 488513 |

Пиксели совпали во всех вариантах. Выбран 32 КиБ как экономичный вариант; это не замер производительности на ESP32. Физические замеры могут дать другой результат. Сборка Arduino и проверка на реальной плате 1.3.29 ещё не выполнялись.

## English

S3 only. IPP raster encoders are now lossless-only. A low-priority worker on the opposite core overlaps raster conversion with network and USB I/O, using two 32 KiB PSRAM queues; all TCP/USB calls remain in the original loop task. Memory/task allocation failure falls back to the synchronous converter. Native driver RAW/LPR bytes are unchanged. Cancellation does not replay a partially transmitted job. See the table above for the previous physical test and synthetic XL band-size comparison.

Default resolution is 600 dpi, with conditional 1200 dpi for XL/PS; 300 dpi is not accepted over IPP. Compressed XL band limit defaults to 32 KiB, configurable at build time with `MOBILE_PRINT_XL_BAND_KIB=32/64/128/256`. Use `MOBILE_PRINT_PIPELINE=0` for a synchronous comparison. Follow README for board configuration. The included portal screenshots are from an earlier version.

Test the same 600 dpi document in each language, compare visual output and serial profiling; repeat native RAW/LPR and IPP. On a confirmed 1200 dpi device test monochrome 1200 dpi XL/PS. The host tests listed above check exact stream/pixel equivalence and failure paths. Timing counters overlap; do not sum them to estimate job duration. Physical output completion is not tracked. No firmware binary is included; full Arduino build and 1.3.29 hardware validation remain pending.
