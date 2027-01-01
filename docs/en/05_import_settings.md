# Import settings

Each plugin is set up by a `.cfg` file. The file is in the `plugins` folder and has the same name as the plugin. Edit it with a text editor. The character encoding is UTF-8 (Shift_JIS can also be read). Your changes take effect the next time you open a file.

**If the data folder has a `.cfg` with the same name, only that file is used.** You can use different settings for each kind of data.

### Which setup file is used

1. The `.cfg` with the same name as the plugin, in the folder of the data you open.
2. The `.cfg` in the `plugins` folder.

The two files are never combined. To put a file in the data folder, copy the one in `plugins` and then edit the copy. Items you do not write take their default values.

### Which format is chosen

MuFTDR2 first checks whether the file is TMD. If not, it tries the binary formats (MSEED, NETCDF) and then the text formats (JMA, MF_TXT). The content decides the format, not the file extension. The status bar shows inside `[ ]` which plugin read the file.

### Plugins

| Plugin | Files it reads | Setup |
|---|---|---|
| MF_TXT | Delimited text (`*.csv`) | `MF_TXT.cfg`. Required |
| MSEED | miniSEED 2 (`*.mseed` `*.ms` `*.miniseed` `*.seed`) | `MSEED.cfg`. Optional |
| NETCDF | NetCDF (`*.nc` `*.nc4` `*.cdf` `*.netcdf`) | `NETCDF.cfg`. Optional |
| JMA | Strong-motion data of the Japan Meteorological Agency (`*.csv`) | `JMA.cfg`. Optional |

## 1. MF_TXT: text

MF_TXT reads text that has a heading near the first line, followed by one line of data for each time.

### Example

`sample/sample.csv`:

```
DateTime,TEMP(C),HUMI(%),FLOW(L/min),RUN
2026/04/01 09:00:00,20.06,55.3,0.00,0
2026/04/01 09:00:01,20.34,54.8,0.00,0
```

`sample/MF_TXT.cfg`:

```
[Sample]
Device=SAMPLE        ;device name
Delimita=,           ;column separator
TimeType=0           ;date/time format 0: year/month/day hour:minute:second
DayDelimita=/        ;date separator
DayCol=1             ;date/time column
TimeCol=0            ;time column (0 if it is the same column as the date)
Tag Line=1           ;heading line
Data Line=2          ;first data line
Comment Line=0       ;comment line (0: none)
Check Line=1         ;line used to identify the file
Check String=DateTime,TEMP
Include=TEMP
Exclude=
;Name	TAG	Unit	Type	ZERO	SPAN	MIN	MAX	SLOPE	OFFSET	DIGIT	DELAY	Original heading
Date/time	TIME		13	0	1	0	1	1	0	0	0	DateTime
Temperature	TEMP	degC	6	0	40	0	40	1	0	2	0	TEMP(C)
```

- A section runs from one `[ ]` to the next `[ ]`. One file can have any number of sections.
- A section with no channel lines passes its items on to the next section. Use this for files from the same device that have a different column order.
- Write each key from the start of the line. Do not put spaces before it.
- Text after `;` or `//` is a comment.
- Spell the keys (`Delimita` and so on) exactly as shown.

### How a section is chosen

The sections are checked from the top. The first section that meets both of the following is used.

1. The line given by `Check Line` contains the text of `Check String`.
2. One of the headings contains the text of `Include`.

- If a section meets 1 and 2 but one of the headings contains the text of `Exclude`, the file is not read. Later sections are not checked either.
- A file that matches no section is not read. The message says the format is not supported.
- If the values look wrong, check the section name shown in "Comment 1" on the information screen.

### Create the setup on the screen

Select "File → Create CSV Reading Setup" and choose a file. A screen opens with settings estimated from the content. See [chapter 3 of the user guide](01_user_guide.md#open-your-own-csv) for how to use it.

| Item | Description |
|---|---|
| Heading line | 0 means no heading. The column names become CH1, CH2, … |
| Date/time format | Date/time in column 1, date and time in columns 1 and 2, UNIX time, Excel date/time, or no date/time. A date/time in another column cannot be used |
| Sampling | Auto: found from the times in the file. Specified: use this when the time column cannot be trusted |
| Treat empty cells as missing | If you clear it, empty cells become 0 |
| Destination | `MF_TXT.cfg` in the same folder as the data or in the `plugins` folder |

- The new setup is added as a section at the top of `MF_TXT.cfg`. Other sections are not changed. You can edit it later with a text editor.
- The new setup is used only for files whose whole heading line is the same. A setup with no heading is used for files with the same number of columns and the same kind of content in each column (date/time, number, text).
- If you create a new `MF_TXT.cfg` in the data folder, the settings in `plugins` are no longer used in that folder.
- Text columns become 0. The remarks show "Not a number (becomes 0)".
- A delimiter inside quotation marks also splits the column.
- With no date/time, the record starts at 1970/01/01.
- In files with a sampling period shorter than 1 second, the start date/time is kept only to the second.

### How to make a new text format readable

These are the steps to write a setup without using the screen.

1. Open the file in a text editor. Check the heading line, the first data line, the delimiter and the date/time column. Count lines and columns from 1.
2. Copy `plugins/MF_TXT.cfg` to the folder of the data.
3. Copy the section in the example above and change the name in `[ ]`.
4. Set `Tag Line`, `Data Line`, `Delimita`, `DayCol` and `TimeCol` to what you found in step 1.
5. In `Check Line` and `Check String`, write text that only this kind of file has. The first few items of the heading are a good choice.
6. Write the line for the date/time column (TAG `TIME`, type 13) and the lines for the columns you use.
7. Open the file. Check that "Comment 1" shows the section name, and that the first values and date/time are correct.

| Result | What to check |
|---|---|
| The message says the format is not supported | `Check Line`, `Check String`, `Include`. If the headings are in Japanese, check that the characters are the same as in the setup |
| Another section name appears | A section above matched first. Change the order of the sections or `Check String` |
| The date/time is wrong | `TimeType`, `DayDelimita`, `DayCol`, `TimeCol` |
| The values are wrong | Make ZERO equal to MIN, and SPAN equal to MAX |
| The file is read only partway | There is an empty line in the middle of the data |

### Section items

| Key | Description |
|---|---|
| `Device` | Device name. It is set in each channel |
| `Delimita` | Column separator. Use `\t` for a tab, `\space` for a space and `\semicolon` for a semicolon |
| `TimeType` | Date/time format. 0: `year/month/day hour:minute:second`, 1: UNIX time (seconds), 2: Excel date/time number |
| `DayDelimita` | Date separator |
| `DayCol`, `TimeCol` | Date column and time column (from 1). If both are in one column, use `TimeCol=0` |
| `Tag Line` | Heading line (from 1) |
| `Data Line` | Line where the data starts |
| `Comment Line` | Line to use as a comment. 0 means none |
| `Check Line`, `Check String` | Line and text used to identify the section |
| `Include`, `Exclude` | Conditions on the headings. You can write several, separated by `,` |
| `MeasFreqType`, `MeasFreq` | Use these to fix the frequency. See the table below |
| `StartDay` | 1: use 0:00 of the date of the first data as the start time. Use this when the time column holds numbers instead of times (use it with `MeasFreq`) |
| `EqualTime` | 1 (default): the lines are placed as they are. 0: gaps in time are filled with the values of the line before. To use 0, `MeasFreqType` and `MeasFreq` are also required |
| `DirectInt` | 1: for integer types, no conversion is done. The text is turned into an integer and stored as it is |
| `EmptyMissing` | 1: empty cells are treated as missing (except in date/time types). 0 (default): they become 0 |
| `IsoTime` | 1: the form `2026-04-01T09:00:00Z` is also read. If there is a time offset (`Z`, `+09:00`), the time is converted to Japan time |
| `StartTime` | 1: when the frequency is set with `MeasFreq`, the date/time of the first line is used as the start time |
| `NoTime` | 1: there is no date/time column. Column 1 is also read as data. `MeasFreq` is required |
| `JoinTime` | 1: when the date and time are in columns 1 and 2, column 2 is not made a channel |
| `NoTag` | Conditions on the columns of a file with no heading. One character is one column: `D` starts with a digit, `N` is a number or empty, `S` is anything. Example: `DNN`. The TAGs are CH1, CH2, …. Use with `Tag Line=0` |
| `TagHash` | A value that checks the headings. It is added to setups made on the screen. You do not need it when you write by hand |

### How dates are read

| Written as | Read as |
|---|---|
| `2026/04/01` | year/month/day |
| `26/04/01` | A 2-digit year below 70 is in the 2000s. 70 to 99 is in the 1900s |
| `04/01/2026`, `04/01/99` | If the third number is 34 or more, month/day/year |

`TimeType=1` (UNIX time) and `TimeType=2` (Excel number) do not use the date separator. Excel numbers are taken as Japan time.

### Frequency

If you do not write `MeasFreq`, it is found from the average time interval of the first 100 lines.

- An interval of 58 to 62 seconds is taken as 60 seconds.
- If the time does not advance or goes backward, 1 second is used.

When you write it, `MeasFreq` is the number of points per unit of `MeasFreqType`.

| `MeasFreqType` | 0 | 1 | 2 | 3 | 4 | 5 | 6 |
|---|---|---|---|---|---|---|---|
| Unit | nsec | μsec | msec | second | minute | hour | day |

Example: data every 30 minutes is 48 points a day, so use `MeasFreqType=6` and `MeasFreq=48`.

### Channel lines

Write 13 fields separated by tabs. Keep the tabs even when a field is empty.

| Field | Description |
|---|---|
| Name, TAG, Unit | Use letters and digits for TAG so that it can be used in formulas |
| Type | See the table below |
| ZERO, SPAN | The 0% point and 100% point of the **original values** |
| MIN, MAX | The 0% point and 100% point of the **converted values**. They are also the first range of the vertical axis of the graph |
| SLOPE, OFFSET | The relation between the integer stored in the file and the value (value = integer × SLOPE + OFFSET). Use these to store fine values in a small integer type |
| DIGIT | Number of decimal places to show. -1 means not specified |
| DELAY | Delay time. 0 means none |
| Original heading | The same text as the heading in the data |

- For no conversion, give ZERO and MIN **the same value**, and also SPAN and MAX. If they differ, the values change.
- To change 4–20 mA into 0–100, use ZERO=4, SPAN=20, MIN=0, MAX=100.
- If in doubt, use type 6, SLOPE 1 and OFFSET 0.

| Type | 0 | 1 | 2 | 3 | 6 | 7 | 13 | 14 |
|---|---|---|---|---|---|---|---|---|
| Content | uint16 | int16 | uint32 | int32 | float | double | UNIX time | Excel date/time |

If you write 4 or 5 (8-bit integers), they become 16-bit integers.

An example of an integer type: prices in steps of 0.01 up to 655.35 fit in type 0 with SLOPE 0.01. This takes half the size of float. Values outside the range are not stored correctly.

### Things to know

- **Unless `NoTime=1`, make column 1 of the text the date/time column, with TAG `TIME` and type 13.** If you do not write it, column 1 becomes a channel of meaningless values.
- Columns not written in the setup also become channels (a heading of the form `name(unit)` is split into name and unit). You cannot skip them.
- A column not written in the setup has type float, and the first range of the vertical axis is 0 to 100. A column with an empty heading is not read.
- Characters that cannot be used in TAG are changed to `_`.
- Empty cells become 0. In a line with too few columns, the remaining columns get the item just before.
- If you write `EmptyMissing=1`, empty cells (including cells with only quotation marks and spaces) and the remaining columns of a short line become missing.
- For integer types, a value at the end of the type range marks missing data (65535 for uint16, -32768 for int16, near the end for 32-bit). In a column that had empty cells, this value also becomes missing.
- For a column with missing data, type 6 or 7 is the safe choice. With an integer type, a measured value equal to the mark is taken as missing.
- The character encoding of the text is Shift_JIS or UTF-8. It is taken as UTF-8 if it has a BOM, or if the first 1 MiB is valid UTF-8 that contains Japanese or similar characters. Otherwise it is taken as Shift_JIS.
- In UTF-8 data and setups, `²` `³` `µ` are replaced with `2` `3` `μ`. Other characters that are not in Shift_JIS become `?`.
- **Reading stops at an empty line.** If lines that look like data (lines containing digits) remain after it, you are told after reading that the file was read only partway. To read everything, delete the empty line.

### Supplied sections

| Section | What it reads |
|---|---|
| JEPXスポット (JEPX spot) | Spot market trading results of the Japan Electric Power Exchange (`spot_summary_<fiscal year>.csv`) |
| 日置電機電力アナライザ3196 (Hioki power analyzer 3196) | CSV of the Hioki 3196 power analyzer |

## 2. MSEED: miniSEED

MSEED reads miniSEED 2, such as seismic waveforms. The encodings are int16, int32, float, double, Steim1 and Steim2. It cannot read miniSEED 3, or full SEED that does not start with data.

It works without a setup. The setup is divided into the following sections (`[ ]`).

| Section | What it sets |
|---|---|
| `[SETTING]` | Channels to read, frequency, size limit |
| `[STATION]` | Tables of stations, channels and hypocenters |
| `[BASELINE]` | Adjusts the baseline (the value before the shaking) to 0 |
| `[EVENT]` | Your own hypocenter |
| `[CALC]` | Channels calculated when reading |
| `[CLIP]` | Detection of clipping |
| `[CHANNEL]` | Unit and factors for each channel |

### Value types

| Encoding of the record | Type after reading |
|---|---|
| int16, int32, Steim1, Steim2 | 32-bit integer |
| float | float |
| double | double |
| Mixed in one channel | double |

### Time

- The start date/time is the time of the earliest record, cut off below the second.
- The row position is decided from the record time. Places that are not continuous become missing.
- The time correction of the recorder is used (down to the microseconds of blockette 1001).

### `[SETTING]`

| Item | Description | Example |
|---|---|---|
| `Include` | Channels to read, in the form `network.station.location.channel`. `*` is any number of characters and `?` is one character. Empty means all | `II.*.00.BH?,IU.MAJO.*` |
| `Exclude` | Channels to skip. It has priority over `Include` | `*.*.*.BH1` |
| `Freq` | 0 means all frequencies. If you write a value, only that frequency is read | `100` |
| `MaxSizeMB` | Limit of the size held after reading [MB]. A larger file is not read. When long gaps of missing data are left out, the size after leaving them out is compared | `4096` |

### `[CHANNEL]`

Write the factors that convert the recorded values (counts) to physical quantities. Separate the fields with tabs. The first matching line from the top is used.

```
;NSLC	Unit	SLOPE	OFFSET	DIGIT
II.*.00.BH?	m/s	1.6e-9	0	-1
```

### Station table and hypocenter

If the tables exist, the values are converted to physical quantities using the sensitivity, and the station name, position, hypocenter, epicentral distance and so on are attached to the channels. Without the tables, the file is read without them. A definition in `[CHANNEL]` has priority over the tables.

| Table | How to get it |
|---|---|
| `earthscope_channels.tsv` | `https://service.earthscope.org/fdsnws/station/1/query?level=channel&format=text` |
| `earthscope_stations.tsv` | `https://service.earthscope.org/fdsnws/station/1/query?level=station&format=text` |
| `earthscope_events.tsv` | `https://earthquake.usgs.gov/fdsnws/event/1/query?format=text&starttime=2000-01-01&minmagnitude=5.5` |

See [Try it with seismic waveforms](06_try_earthquake.md) for download commands and examples. Add conditions such as `net=IU,CI` to make the tables smaller. One query to the USGS is limited to 20,000 records. The tables are searched for first in the folder of `MSEED.cfg`, then in the folder of the data.

| Section | Item | Description | Default |
|---|---|---|---|
| `[STATION]` | `Channels`, `Stations`, `Events` | File name or absolute path of the table. Empty means not used | Names in the table above |
| `[BASELINE]` | `Enable`, `StartSec`, `LengthSec` | Makes the average of `LengthSec` seconds, starting `StartSec` seconds after the first valid point, equal to 0 | 0, 0, 10 |
| `[EVENT]` | `Lat`, `Lon`, `Depth`, `Mag`, `Time`, `Name` | Specifies the hypocenter. If `Lat` and `Lon` are given, they have priority over the table | Empty |
| `[EVENT]` | `BeforeMin` | When searching the table, how many minutes before the start of the data to begin | 60 |
| `[CALC]` | `Acc`, `Disp`, `VectorAcc`, `Intensity` | 1 adds the calculated channels | 0 |
| `[CALC]` | `LowCutSec`, `WindowSec` | Lower limit of the periods removed from displacement, and time window of the intensity [s] | 100, 60 |
| `[CLIP]` | `Enable` | Detection of clipping | 1 |
| `[CLIP]` | `Limit` | A recorded value whose absolute value is this or more is clipped (see [below](#clipping) for the conditions) | 8388607 |
| `[CLIP]` | `Run`, `RunMin` | Clipped if the maximum or minimum value continues for `Run` points or more and its absolute value is `RunMin` or more | 3, 1048576 |

### Calculated channels

They are placed after the original channels, station by station.

| Name | Description |
|---|---|
| `…_ACC` | Acceleration [gal]. Made from a velocity channel |
| `…_DSP` | Displacement [cm] |
| `…_VACC` | Vector sum of the acceleration of 3 components [gal] |
| `…_INT` | JMA seismic intensity (reference value) over the last `WindowSec` seconds |

- The targets are channels whose converted unit is velocity or acceleration. The 3 components are a set of `ZNE`, `Z12`, `123` or `ZXY` with the same frequency.
- The JMA seismic intensity here is a reference value calculated from this record. It is not an announcement of the Japan Meteorological Agency. Broadband velocity sensors clip in strong shaking. A 20 Hz record lacks high-frequency components.
- The displacement excludes components with periods longer than `LowCutSec`. The shift of the ground (permanent displacement) cannot be found.
- `MaxSizeMB` is compared with the size including the added channels.
- The calculation is done for each section without gaps. A section shorter than 16 points becomes missing.

### Things to know (MSEED)

- Times are recorded in UTC. The time zone for display is `TimeZone` in `MuFTDR2.ini` (the default is Japan time). The original start time in UTC appears in "Comment 1".
- Breaks in the data become missing. Long breaks are read without being held ([chapter 11 of the user guide](01_user_guide.md#long-gaps-of-missing-data)).
- In integer records, values of -2147483520 or less are used as the mark of missing data. If a record has values in this range, they are treated as missing.
- Channels with different frequencies are read with their own points ([chapter 11 of the user guide](01_user_guide.md#11-channels-with-different-sampling-rates)).

### Clipping

In integer records, the points that hit the ceiling are counted. A channel that has them gets the extended information `clip_n` (number of points) and `clip_time` (UTC date/time of the first point). This is also written in a free line of the file comments. The values are not corrected.

- Some recorders can record values wider than `Limit` (the 24-bit limit). A channel with values above `Limit` is judged as clipped only when points near `Limit` are far more frequent (3 times or more) than points with values just below. A large shaking that just happened to exceed `Limit` is not judged as clipping.
- For a channel whose largest absolute value is more than 1.125 times `Limit`, the points are counted only if there are also `Run` or more points exactly at `Limit`.
- Clipping with only a few points at the ceiling may be missed.
- It cannot find a case where the seismometer itself clips mechanically and the values do not become flat.

## 3. NETCDF: NetCDF

NETCDF reads classic, 64bit offset, CDF5 and NetCDF-4.

### How it reads

Without a setup, it reads all numeric variables that have a time dimension. If there are other dimensions (latitude, longitude, height and so on), each grid point becomes one channel.

The time dimension is searched for in the following order. If you write `TimeDim` or `TimeVar`, that is used.

1. A variable whose unit (`units`) has a form like `seconds since 2026-01-01`
2. A variable whose axis attribute (`axis`) is `T`
3. A dimension of unlimited length (UNLIMITED)
4. A dimension named `time`

### Setup items

| Item | Description | Example |
|---|---|---|
| `TimeDim`, `TimeVar` | Time dimension and variable. Empty means search automatically | `TimeDim=obs` |
| `DataTimeZone` | Time zone of data that does not state one. `UTC` or the form `+09:00`. Empty means UTC | `DataTimeZone=+09:00` |
| `Include`, `Exclude` | Variables to read and to skip. `*` and `?` can be used | `Include=t2m,surface/*` |
| `Range` | Range of the dimensions for each variable. Numbers start at 0, and the end is included | `Range=t2m,lat=10:20,lon=5` |
| `MaxChannels` | Limit of the number of channels. Variables that do not fit are left out | `1024` |
| `MaxSizeMB` | Limit of the expanded size [MB] | `4096` |

### How to write `Range`

The form is `variable,dimension=start:end,dimension=number`.

- Numbers count from 0, and the end is included. `lat=10:20` gives 11 items.
- `*` and `?` can be used in the variable name.
- You can write several, on separate lines. If you write the same dimension twice, the later line is used.
- The time dimension cannot be specified.

Example: read temperature `t2m` only at latitude numbers 10 to 20 and longitude number 5. This gives 11 channels.

```ini
Include=t2m
Range=t2m,lat=10:20,lon=5
```

### Things to know (NETCDF)

- All values of the attributes `_FillValue` and `missing_value` become missing. If there is no `_FillValue`, the NetCDF default value also becomes missing (except for 8-bit types). Values outside `valid_min`, `valid_max` and `valid_range`, and NaN, also become missing.
- For a file with many grid points, use `Include` and `Range` to read only what you need. The number of variables left out appears in the comments.
- The start date/time is shown after conversion to the `TimeZone` of `MuFTDR2.ini` (the default is Japan time). "Comment 1" shows the start date/time written in the file.
- Data that does not state a time zone is taken as UTC (the CF rule. You can change this with `DataTimeZone`).
- Only the standard and proleptic_gregorian calendars are converted. Notations that cannot be read, such as `JST`, are not converted.
- Data whose times are not equally spaced is placed point by point, and a channel of elapsed time [s] is added at the start.
- A damaged NetCDF-4 file can, in rare cases, close the whole application. Save the data you are editing first.

## 4. JMA: strong-motion data of the Japan Meteorological Agency

JMA reads the CSV of the strong-motion observation data of the Japan Meteorological Agency (JMA). One file is one station and holds the north-south, east-west and up-down accelerations. See [Try it with seismic waveforms](06_try_earthquake.md#view-the-strong-motion-data-of-the-jma) for how to get the data.

It reads only files whose first line starts with `SITE CODE` and whose following 6 lines also have the expected form. Other CSV files are checked next by MF_TXT.

### Added channels

| Item (`[CALC]`) | Description | End of TAG | Unit |
|---|---|---|---|
| (always read) | Acceleration. The values of the CSV as they are | `HNN` `HNE` `HNZ` | gal |
| `Vel` | Velocity | `_VEL` | cm/s |
| `Disp` | Displacement | `_DSP` | cm |
| `VectorAcc` | Vector sum of the acceleration of 3 components | `_VACC` | gal |
| `Intensity` | JMA seismic intensity (reference value) over the last `WindowSec` seconds (60 at first) | `_INT` | |

1 adds the channel and 0 does not. Without `JMA.cfg`, all are added.

### Calculation method

- The calculation uses the acceleration minus the average of the first 5 seconds.
- The displacement is the motion of a seismometer with a natural period of 6 seconds and a damping constant of 0.55. It gives almost the same values as the strong-motion waveform plots of the JMA.
- The velocity is integrated after removing periods longer than 5 seconds. The method of the JMA is not published, so this was chosen to match the plots. The values are close but not the same.
- The JMA seismic intensity is a reference value calculated from this record. It is not an announcement of the Japan Meteorological Agency. It may differ by 0.1 from the published instrumental intensity.

### Things to know (JMA)

- The start date/time is the Japan time written in the CSV.
- Some old records do not have the station position or the hypocenter. If the same folder has `earthquake.txt`, made by the download page, the hypocenter and epicentral distance are taken from it.
- Values that are not numbers become missing.
