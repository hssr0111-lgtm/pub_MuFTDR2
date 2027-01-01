# Filtering

Recordings contain noise and sudden jumps. Filters reduce them, or extract only the changes you want to see. The result becomes a new channel, and the original values do not change.

Choose a filter according to how the data look.

| How the data look | Type to use | Value to try first |
|---|---|---|
| Fine jitter that makes the line look thick | Moving average | 5 |
| Occasional large jumps of a single point | Moving median | 3 or 5 |
| You want to remove fast swings and see slow changes | FFT (low-pass) | The preset value |
| You want to remove a gradual drift of the whole signal | FFT (high-pass) | The preset value |
| You want to see only swings of a certain speed | FFT (band-pass) | Above and below the frequency of interest |
| You want to know the rate of change | Differential | Set the multiplier to the sampling rate [Hz] |
| You want to know the accumulated amount | Integral | Set the divisor to the sampling rate [Hz] |

Frequency [Hz] is the number of swings per second. One swing in 10 seconds is 0.1 Hz.

## 1. How to use

In the graph window, select "Data → Analysis → Filtering" (Alt+F).

![Filter setup](img/filter.png)

1. Select a "Type", and enter the count or frequency.
2. Select the source channel in "Item".
3. Enter the name of the result in "Data tag". You can keep the initial value.
4. Press OK. The result channel is added.
5. Press Alt+S. Put the original line and the result line at the same position and height, and compare them on top of each other.

| Item | Description |
|---|---|
| Type | Type of filter (section 3) |
| Averaging count, Cutoff frequency, etc. | Depends on the type |
| Apply to whole range | On: the whole range. Off: the displayed range |
| Item | The source channel |
| Name | Not used in this version. The name of the result is the same as that of the source channel |
| Data tag | TAG of the result. Initially "source TAG + `_FLT`". Up to 31 bytes in Shift_JIS |

- **If the data tag is the same as an existing channel, that channel is overwritten without confirmation.** To compare different conditions, change it, for example to `TEMP_MA5` or `TEMP_LP1`.
- The name and unit of the result are the same as the source. To tell them apart in the graph, set "Item name display" in the graph setup to one that includes the TAG.
- If you apply the filter only to the displayed range, the new channel outside the range holds 0 of the raw data (it may look non-zero depending on the conversion setting). When you overwrite an existing channel, the outside of the range does not change.
- Moving average and moving median also use data just outside the range to calculate the ends of the range.
- Filters cannot be used on contact (bit) channels.
- A result channel is set not to be saved at first. To keep it, check it in "Saving information (channels)" in the Information window.

## 2. Run several conditions together

If you always apply the same filters, you can list the conditions and save them to a file (`.flc`). Use them from "Data → Filter setup".

| Menu | Description |
|---|---|
| Open Filter Setup | Reads a saved `.flc`. The filters are applied at the next "Run filter setup" or "Run on load" |
| Edit Filter Setup | Shows the window with the list of conditions |
| Run filter setup | Applies the conditions in the list from top to bottom |
| Run on load | If checked, the filters are applied every time you open data |

![Filter setup](img/filter_list.png)

- Add a condition with "Add". The window is the same as in section 1. The filter is always applied to the whole range.
- Up to 1000 conditions are allowed. A file with more than that is not read.
- The result of an upper condition can also be selected as the "Item" of a lower condition (it is shown as "Result of the previous condition"). Use this, for example, to remove spikes with a median and then apply a low-pass filter.
- The target is remembered by TAG. Conditions whose TAG does not exist in the open data are skipped, and reported together at the end.
- The cutoff frequency is saved exactly as shown in the window. It does not change even if you open data with a different sampling rate.
- The automatic run takes place before "Recalculate on load" of the calculation. Formulas can use the filter results.
- The list of conditions and the automatic run check remain after you close the app (`MuFTDR2_filter.flc`, in the same place as `MuFTDR2.ini`). While "Run on load" stays checked, the filters are also applied to the next file you open.

The file format is in [section 8](#8-flc-file-format).

## 3. Types and settings

| Type | Setting | Suited for |
|---|---|---|
| Moving average | Averaging count | Smoothing random noise |
| Moving median | Averaging count | Removing single-point jumps (spikes). Does not distort the shape of steps |
| FFT (low-pass) | Cutoff frequency [Hz] | Removing variations faster than a certain frequency |
| FFT (high-pass) | Cutoff frequency [Hz] | Removing slow changes (drift) to see only fast variations |
| FFT (band-pass) | Upper and lower cutoff frequency [Hz] | Extracting only a certain range of frequencies. The upper and lower values may be swapped |
| Differential | Multiplier | Rate of change. To make it per second, set the multiplier to the sampling rate [Hz] |
| Integral | Divisor | Accumulation. To make it an accumulation of value × seconds, set the divisor to the sampling rate [Hz] |

The initial cutoff frequency is a round value that suits the sampling rate of the channel. It is about 1/10 of the sampling rate for low-pass and the upper value of band-pass, and about 1/100 for high-pass and the lower value of band-pass (10 and 1 at 100 Hz). The initial multiplier and divisor are 1. Values are remembered for each type until you close the app.

If you are unsure:

- There are spikes → First a median (3 or 5). Then a moving average if needed.
- There is noise with a known period → Set the moving average count to the number of points in that period (or a multiple of it). The noise disappears cleanly.
- You do not want to change the phase (peak positions) → Moving average, median and FFT have almost no delay. The first-order lag of a calculation formula (example in [02](02_calculation.md)) does delay.

## 4. Compare with the sample

The temperature in `sample/sample.csv` contains a small swing with a 4-second period (amplitude 0.3).

| Data No. | 0 | 50 | 900 | 1000 | 1799 (last) |
|---|---:|---:|---:|---:|---:|
| Original value | 20.06 | 21.80 | 20.07 | 23.14 | 19.65 |
| Moving average, 4 points | 20.20 | 21.70 | 20.05 | 23.19 | 19.89 |
| Median, 5 points | 20.06 | 21.72 | 20.07 | 23.21 | 19.86 |
| FFT low-pass 0.1 Hz | 20.09 | 21.71 | 20.06 | 23.18 | 19.83 |

## 5. Both ends in FFT

There are no values outside the data. So the calculation assumes that values folded back at the ends (a mirror image) continue. Constant values and slowly changing values are not distorted even at the ends.

If the values are in the middle of a large rise or fall at an end, the result near the end is slightly off. If you need accuracy, calculate with data that have a margin before and after the range of interest. When you apply the filter only to the displayed range, the values are also folded back at the ends of the range.

The old version regards the outside of the ends as 0, so the values at both ends differ greatly (12 in the sample).

## 6. Calculation methods (detailed specification)

n is the averaging count, and x[i] is the i-th value.

### Moving average and median

- The i-th result is determined by n values counted from x[i - n/2] (n/2 is rounded down). An odd n is symmetric. An even n has one more point before.
- Points outside the data range and missing points are excluded. At the ends, fewer points are used.
- The averaging count is 2 or more for the moving average, and 3 or more for the median. A moving average of 2 is the average with the one previous point.
- When the median has an even number of points, the larger of the two middle values is used.

### FFT

- Twice the number of points is rounded up slightly to a number that is fast to calculate (divisible only by 2, 3, 5, 7 and 11). The extra space is filled with values folded back at both ends.
- Missing sections are filled by connecting the values before and after with a straight line. At the start and end, they are filled with the nearest value.
- All frequency components that are not kept are set to 0. The cutoff is sharp, so a waveform with a step shows fine ripples (ringing) before and after the step.
- Low-pass keeps the components below the cutoff frequency, and high-pass keeps those at or above it. The average value always remains with low-pass, and is removed with high-pass and band-pass.
- The frequency resolution is "sampling rate ÷ rounded-up number of points". If the cutoff frequency is lower than this, the low-pass result is only the average value. If the width of a band-pass is narrower than this, only the nearest single component is kept.
- Up to 2^28 points (about 270 million) can be handled. The work uses about 8 bytes of memory per point.
- The calculation runs on multiple threads (using PocketFFT).
- Set the cutoff frequency lower than half the sampling rate.

### Differential

```
y[i] = (x[i] - x[i-1]) × multiplier
```

The first point of the data has no previous point, so it takes the same value as the next point.

Differentiation amplifies noise, so it is a good idea to apply a moving average first.

### Integral

```
y[i] = (x[0] + x[1] + … + x[i]) ÷ divisor
```

- Missing points are not added.
- For long data, errors from the significant digits of decimals (about 7 digits) build up. If you need an accurate accumulation, use [accumulation](04_statistics.md).

### Handling of missing data

Points whose original value is missing remain missing in the result. The calculation uses 32-bit floating point numbers. The result is stored with the same type and conversion as the source channel. If the source is an integer type, the result is rounded to its step.

## 7. When channels have different sampling rates

A channel with a lower sampling rate is calculated with its original points only. The averaging count is a number of original points, and the cutoff frequency is the value in Hz as it is. The result is a channel of the same rate.

## 8. .flc file format

A `.flc` file is UTF-8 text, and can also be edited with Notepad.

```ini
[Main]
Version=1
[Filter1]
Type=Median
Source=TEMP
Tag=TEMP_M
Count=5
[Filter2]
Type=LowPass
Source=TEMP_M
Tag=TEMP_LP
Value1=0.1
```

| Key | Description |
|---|---|
| `Type` | `MovingAverage`, `Median`, `LowPass`, `HighPass`, `BandPass`, `Differential`, `Integral` |
| `Source`, `Tag` | TAGs of the target and the result |
| `Count` | Count for the moving average and median |
| `Value1` | Cutoff frequency [Hz], multiplier, divisor |
| `Value2` | The other frequency [Hz] of band-pass |
