# IPP multilingual output test

1. Open `http://BOARD_IP/airprint`. Set Output language to Auto; verify selected backend in portal and API.
2. Select PCL 5, PCL XL, and PostScript one at a time; save, then print the same URF PDF and verify actual output:
   `python tools/airprint_pdf.py BOARD_IP test.pdf --dpi 600`
   Repeat with `--color` if supported, then 300 dpi and duplex if supported. Check the serial log for the backend and output bytes. Auto must prioritize PCL 5, then PCL XL, then PS. A bare PCL token is treated as a legacy PCL 5 candidate.
3. For an independent RAW language test, use `python tools/printer_language_smoke.py BOARD_IP --language pcl6 --physical` (or pcl5/ps). This does **not** test the new IPP encoder.
4. Unknown or unsupported CMD: manual override, otherwise IPP rejects jobs without writing USB. RAW/LPR are unchanged.

Host verification: ASan/UBSan tests, structural PCL XL command/row checks, PostScript Ghostscript rendering. All three shared IPP encoders were physically tested on C6 0.2.7 with matching 600 dpi color pages. S3 1.3.8 target rebuild and regression testing of the new encoders remain pending; earlier S3 IPP and RAW printing were tested. No firmware binary is provided.
