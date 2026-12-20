# S3 1.3.20 — RAW/LPR USB stream diagnostic

> Historical development notes; included for diagnostics. See [CHANGELOG.md](CHANGELOG.md) and [JPEG_TEST.md](JPEG_TEST.md) for the current 1.3.24 release and hardware validation.

Source overlay on 1.3.19. C6, SNMP, supplies parsing, BLE and IPP
conversion are unchanged. Reconnect USB and cancel pending jobs before testing.

Observed: pending=4, free=0, submitted=39, completed=35, errors=0.
The queue is full with unfinished OUT transfers; this does not establish
why the printer stops accepting data. Stats are cumulative across jobs.

Changes:
- RAW and LPR both wait for up to 30 seconds without USB completion progress.
  After a 30-second acquire stall, only a brief final flush is attempted.
- During OUT stalls and RAW network idle after receiving data, attempt bounded
  bulk IN reads without sending any PJL/status commands. Forward actual
  printer replies to the active RAW peer if connected. LPR only drains
  replies and does not inject arbitrary bytes into its ACK protocol.
- RAW/LPR disable the automatic ZLP for each submitted buffer and queue a
  single final ZLP if the last USB transfer is a nonempty exact multiple
  of endpoint max packet size. Restore the original automatic policy
  when leaving these protocols; IPP stays on its existing policy.
- Report USB queue stats at both job boundaries, reply counts, and stalls.
- No reset, replay, or false physical print confirmation.

A/B options in the sketch:
- RAW_LPR_AUTO_ZLP=1 restores the old per-buffer ZLP behavior.
- RAW_LPR_DRAIN_BULK_IN_ON_STALL=0 disables the new passive reads.

First test with both defaults, automatic supplies refresh and BLE disabled:
1. Print a Windows test page.
2. Print the same test.pdf through the same RAW driver/queue.
3. Refresh supplies manually and repeat.
4. Save RAW start / RAW OUT stalled / Bulk IN reply / RAW end logs.
5. If it stalls, cancel the job and reconnect USB; try RAW_LPR_AUTO_ZLP=1.
   Optionally capture printer-ready output to a .prn (Print to file) and
   send the identical bytes using tools/lpr_smoke.py with --transport raw
   or --queue lp for LPR. A PDF is not itself a generic printer-ready file.

Native tests check the ZLP tail policy, not the Arduino host controller.
No target compile or physical validation has been performed.
