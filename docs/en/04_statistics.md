# Statistics, accumulation, 2D frequency

These features find the average, minimum, maximum, spread and total of data over sections that you define.

| What you want to do | Feature | Section |
|---|---|---|
| Get averages for fixed time intervals | Statistics at equal intervals in the displayed range | 1 |
| Get the average of sections you choose | Statistics between reading lines | 1 |
| Examine several runs of a test with the same procedure at once | Multi-section analysis | 2 |
| Total the amount used or the running time | Special accumulation | 3 |
| See where combinations of two values are frequent | 2D frequency | 4 |

Operate these from "Data → Analysis", "Multi-section Analysis" and "Special accumulation" in the graph window. The results appear on the "Average", "Minimum", "Maximum", "Standard deviation", "Accumulation" and "2D frequency" pages of the result window (Ctrl+R).

### Try it: averages every 10 minutes

1. Open `docs/en/sample/sample.csv`, and press Ctrl+G to show the graph.
2. Select "Data → Analysis → Statistics at Equal Intervals in Displayed Range".
3. Enter 600 in "Statistics interval (data No.)" and press OK. The data are recorded every second, so 600 is 10 minutes.

The following results appear on the "Average" page.

| Section | Temperature | Humidity | Flow rate |
|---|---:|---:|---:|
| 0 to 10 min | 21.79 | 52.1 | 7.20 |
| 10 to 20 min | 20.00 | 55.0 | 7.20 |

The last 10 minutes do not appear. This is because this feature does not make a section that ends exactly at the end of the displayed range. If you need all sections, place reading lines and use "Statistics" (Alt+Z).

## 1. Statistics

| Feature | Key | Sections | Reading lines needed |
|---|---|---|---|
| Statistics | Alt+Z | From each line position + offset, for the number of points of the statistics range | 1 or more |
| Statistics between reading lines | Alt+X | Between adjacent lines | 2 or more |
| Statistics at equal intervals in the displayed range | | The displayed range divided into sections of the given number of points | None |
| Multi-section analysis | | Several fixed sections starting from the line positions (section 2) | 1 or more |

- A section includes its start point and does not include its end point.
- Sections that extend beyond the data range do not appear in the results.
- Missing points are not included in the calculation.
- The standard deviation is divided by the number of points - 1.
- If "Statistics Between Alternate Reading Lines" is on, only the ranges between lines 1 and 2, lines 3 and 4, and so on are calculated. Use it when you placed lines at the start and end of each test.
- With "equal intervals", the part at the end of the displayed range that is too short for a section is not calculated. A section that ends exactly at the end is not made either. The offset is the value entered in "Statistics".

### Copy the results

"Edit → Copy All Statistics" (Ctrl+W) copies the average, minimum and maximum together (also the standard deviation if you set the number of items to 4).

### Crop Data

"Data → Analysis → Crop Data" sets the range and interval to show on the partial trend page, starting from one reading line. It does not calculate anything.

## 2. Multi-section analysis (.mcc)

For data in which a test with the same procedure is repeated, this calculates statistics of fixed sections of each test.

Example: `sample/sample.mcc` has three sections, 0 to 120 s, 120 to 480 s and 480 to 600 s from the line position. Place lines at the start (0) of `sample.csv` and at 600, and run it. You get the results of two runs, six sections. The average flow rate is about 12.0 in the two sections while running, and 0 in the others.

1. Create the conditions with "Edit Multi-section Conditions", or open a `.mcc` with "Open Multi-section Conditions".
2. Place a reading line at the start of each test (automatic adding is convenient).
3. Run "Multi-section Analysis".

| Item | Description |
|---|---|
| Setup unit | Unit of the values below (data No., seconds, minutes, etc.) |
| Reference point offset | Amount by which all sections are shifted from the line position |
| Divisions | Number of sections |
| "Offset" in the table | Start of the section (from the reference point) |
| "Calculation range" in the table | Length of the section |

The file format is in [section 6](#6-mcc-file-format).

## 3. Special accumulation (.idc)

This accumulates a fixed length from a reading line position, and converts units with a formula. You can also divide the span into parts (stopped, running, etc.) and get a total for each part. Use it to find the amount used from a flow rate, or the running time from a running signal. Make the settings in a file. They cannot be edited in the window.

1. Create a `.idc` file with a text editor (Shift_JIS).
2. Open it with "Data → Special accumulation → Open Accumulation Conditions".
3. Place a reading line, and press Alt+W ("Run Accumulation").

Example (`sample/sample.idc`):

```
[Integrate Data]
Version=1
;Name	TAG	Unit	Decimals	Threshold condition	Min	Max	Formula after integration
InfoCH1=Amount used	FLOW	L	1	1	0	0	VAL/Sys_SmpRateHz/60
InfoCH2=Running time	RUN	min	2	0	0	0	VAL/Sys_SmpRateHz/60

[Range Setting]
Position Unit=3
Select Delay Count=0
Duration Data Count=600
Integrate Step=1
Display Trend Step=1

[Multi Part Setting]
Count=0

[Step Integration]
Step1=Stopped
Step2=Running

StartPos0=0	0
StartPos1=120	1
StartPos2=480	0
```

If you place a line at the start of `sample.csv`, the amount used has a grand total of 72.0 L (stopped 0, running 72.0), and the running time is 6.00 minutes.

The meaning of each line is in [section 7](#7-idc-file-format).

## 4. 2D frequency

This counts how many times the pairs of values of two channels fall into each range. Example: how the engine speed and torque are used.

In "Data → Analysis → 2D Frequency Analysis", set the item, range and bin width (the width of one division) for the X axis and Y axis. "Range search" shows the minimum and maximum of the data in the displayed range (points outside the valid range are excluded. If there are no valid points, the fields are blank).

- The range displayed in the graph is calculated.
- If the range cannot be divided evenly by the bin width, one bin is added.
- Values below the lower limit are counted in the first bin. Values equal to or greater than the upper limit are counted in the last bin.
- The settings can be saved to a `.mhc` file.

## 5. When channels have different sampling rates

| Feature | Calculation method |
|---|---|
| Statistics | Calculated with the original points of the channel only |
| Accumulation | The values of the original points are multiplied by the ratio of the sampling rates and added. `VAL/Sys_SmpRateHz` gives the correct integral over time |
| 2D frequency | Counted at the points of the higher rate. The other channel uses its value at that time |

## 6. .mcc file format

The conditions of the multi-section analysis are written in this form.

```
[Range Setting]
Position Unit=3
Select Delay Count=0
Duration Data Count=0
Integrate Step=0
Display Trend Step=1

[Multi Part Setting]
Count=3
Part1=0	120
Part2=120	360
Part3=480	120
```

A `Part` line is "offset (tab) calculation range". The numbers of `Position Unit` are in this table.

| Number | 0 | 1 | 2 | 3 | 4 | 5 | 6 | Other (-1, etc.) |
|---|---|---|---|---|---|---|---|---|
| Unit | nsec | μsec | msec | s | min | h | day | Data No. |

The old version calculates a "day" as 21,600 seconds (6 hours). Setup files that used "day" in the old version give different results.

When a `.mcc` is loaded, the reference point offset becomes 0 (the saved value is not used).

Decimals saved to a file become integers when read back. Use a finer unit so that the values are integers.

## 7. .idc file format

A file that describes the conditions of special accumulation. An example is in [section 3](#3-special-accumulation-idc).

### [Integrate Data]

After `InfoCHn=`, write the fields separated by tabs. Number them consecutively from 1.

| Field | Description |
|---|---|
| Name, TAG, unit | TAG is the channel to accumulate |
| Decimals | Number of decimal places to show. A negative number means not specified |
| Threshold condition | 0: none, 1: use the lower limit, 2: use the upper limit, 3: both |
| Minimum, maximum | A value below the lower limit is added as the lower limit, and a value above the upper limit as the upper limit |
| Formula after integration | `VAL` is the accumulated value (the simple sum of the values). If empty, the value is used as is |

Variables you can use in the formula:

| Variable | Description |
|---|---|
| `VAL` | Accumulated value |
| `Sys_SmpRateHz` | Sampling rate [Hz]. Divide by this to get an integral over time |
| `Sys_Steps` | Number of points accumulated |
| `Avg_TAG` | Average of that channel over the same section (for example, `Avg_TEMP`) |

Formulas are written in the same way as in [calculation](02_calculation.md). Variables are passed with values rounded to 6 significant digits.

If `Version` is other than 1, two fields, "multiplier" and "addend", are added between the unit and the decimals. An item with an empty formula becomes accumulated value × multiplier + addend.

### [Range Setting] and [Multi Part Setting]

`Duration Data Count` is the length to accumulate (1 or more). `Position Unit` is the same as in section 6. If `Count` is 1 or more, statistics of the same sections as in [multi-section analysis](#2-multi-section-analysis-mcc) are also calculated at the same time.

### [Step Integration]

- `Step1`, `Step2`, …: Names of the parts. At least one is required.
- `StartPos0`, `StartPos1`, …: "Position where the part starts (tab) part number". The position is a length from the line, and the lines are written in ascending order. **Part numbers start from 0**, and 0 is `Step1`.

Missing points are not added. If a section has no point that is not missing, the result is 0.
