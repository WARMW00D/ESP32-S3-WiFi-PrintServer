# ESP32-S3 1.3.31 — DeltaRow hardware correction

## Русский

По аппаратным замерам 1.3.30 ускоренный DeltaRow оказался медленнее на ESP32-S3. В 1.3.31 обе функции (PCL5 deltaRow и XL xlDeltaBytes) возвращены точно к исходному коду 1.3.29. Flate сохраняет собственную оптимизацию поиска совпадений; его код не изменён. Других функциональных изменений нет.

| Замер на CP2025, цвет 600 dpi | 1.3.29 | 1.3.30 |
|---|---:|---:|
| PCL XL, задание | 26,378 с | 26,134 с |
| PCL5, задание | 25,196 с | 24,941 с |
| PS, задание | 35,875 с | 29,941 с |
| XL Delta | 2689 мс | 4232 мс |
| PCL5 Delta | 2326 мс | 5011 мс |
| PS Flate | 19253 мс | 14071 мс |

Оставлены 8 КиБ IPP-блоки и DMA (4 слота, резервный размер 4 КиБ), двухъядерный конвейер, 32/64 КиБ PSRAM очереди и полоса XL 32 КиБ. JPEG не возвращается. Приоритет Auto: PCL XL → PCL5 → PS. C6 без изменений.

Проверить все три языка одинаковой командой после сборки с прежними параметрами Arduino IDE:

```bat
python tools/airprint_pdf.py 192.168.246.37 test.pdf --color --dpi 600
```

Сравниваем job time, Delta, Flate, USB submit, число блоков и физическое качество. Ожидаемые и подтверждённые размеры потоков при одинаковых данных и параметрах: XL 5313142 (649 блоков), PCL5 3223643 (394), PS 2574889 (315). Результаты 1.3.31: XL 25,643 с, PCL5 24,480 с, PS 30,143 с; RAW и LPR успешно. P2015d 1200 dpi моно: XL 29,890 с, PS 30,986 с. PCL5 1200 dpi отклоняется.

## English

Restore only the PCL5 and PCL XL scalar DeltaRow routines from 1.3.29. The Flate matcher and encoder stay unchanged from 1.3.30, along with the dual-core pipeline, 8 KiB output/DMA blocks, 4 KiB DMA fallback, 32/64 KiB queues and 32 KiB XL band. Run the same 600 dpi test across all three languages and compare measured times and output. Native byte and pixel checks do not substitute for Arduino build or physical testing; user hardware testing completed as reported above; independent Arduino rebuild not performed. C6 remains untouched.
