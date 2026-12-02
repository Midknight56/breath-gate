# Breathing trace format

Use one UTF 8 text file for one signal. Write the four header lines first, in the order shown. Each value after the header is a chest position in mm.

```text
# patient=example_01
# signal=example_a
# rate_hz=25
# source=synthetic
0.125
0
-0.375
```

Patient and signal are stable identifiers. Source identifies the dataset or generator. These three fields each hold 1 to 255 UTF 8 bytes. Keep the same patient identifier across that patient's signals. Use `RespDB` as the source for an unmodified series from the credited dataset.

Rate is a finite positive decimal number of samples per second. Positions are finite decimal numbers. Use a decimal point. A leading sign and an exponent are allowed. There must be at least one sample. Blank lines, missing fields, duplicate fields and extra columns are invalid. Readers accept either Unix or Windows line endings and a final line with no newline.

The first value occurs at relative time zero. For zero based sample index `i`, round `i * 1000000000 / rate_hz` to the nearest ns. Add that offset to the replay start time. Do not repeatedly add a rounded period. Header names and field limits are in `include/bg_trace.h`.
