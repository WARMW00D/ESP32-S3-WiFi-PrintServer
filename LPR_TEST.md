# S3 1.3.19 — USB OUT stall / LPR test

> Historical development notes; included for diagnostics. See [CHANGELOG.md](CHANGELOG.md) and [JPEG_TEST.md](JPEG_TEST.md) for the current 1.3.24 release and hardware validation.

Source overlay on 1.3.18 (also includes the Windows IPP URI alias fix).
No changes to C6, SNMP or the EWS parser.

- LPR only: wait up to 30 seconds without USB completion progress. If OUT
  remains blocked for at least one second, attempt one bounded 64-byte
  Bulk IN read per second, without sending a query. This tests whether
  unsolicited replies from a bidirectional driver are blocking OUT.
  Set LPR_DRAIN_BULK_IN_ON_STALL to 0 for an A/B test.
- Queue statistics at LPR start, first stall and end, and on USB failure.
- No replay of partial USB data or automatic printer reset. A subsequent
  job and supplies polling are blocked while a previous OUT is pending.
  Cancel the stalled job on the physical printer and reconnect USB if
  the queue does not drain.
- Fixed LPR TCP idle timing after a slow USB write.

Test after cancelling any old job and reconnecting USB:
1. Disable automatic supplies polling in Smart Home. Print using Windows LPR
   without refreshing supplies first. Check actual paper output and serial.
2. Refresh supplies manually and repeat the same test.
3. If LPR fails, cancel/reconnect and send the identical printer-ready
   file through RAW for comparison, or switch the Windows port to RAW.
4. Save the [USB] LPR start / OUT stalled / end and Bulk IN reply logs.

Optional comparison script (requires an existing printer-ready PRN, not PDF):
    python tools/lpr_smoke.py 192.168.246.37 test.prn --queue lp
    python tools/lpr_smoke.py 192.168.246.37 test.prn --transport raw

USB queue completion does not prove that paper has exited.
The recovery is a hypothesis; firmware compilation and hardware validation
have not been performed.
