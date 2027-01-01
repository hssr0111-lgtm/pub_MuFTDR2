# User guide

MuFTDR2 is an application for viewing and examining data recorded by instruments and sensors, as graphs and tables. If you are new to it, start it as described in chapter 2. Then open the sample by following the steps in chapter 3. After that, you only need to read the parts about what you want to do.

## 1. What you can do

| What you want to do | What to use | Description |
|---|---|---|
| Open a file | Drag and drop, Ctrl+O | [Chapter 3](#3-first-steps) |
| Zoom into a graph to see small changes | Shift+drag | [Chapter 5](#change-the-range) |
| Read the value at a time | Reading lines | [Chapter 5](#read-values) |
| Find places that meet a condition automatically | Automatic adding of reading lines | [Chapter 5](#place-reading-lines-automatically) |
| Pick and view intermittent records from a list | Event list | [Chapter 6](#event-list) |
| Examine the strength at each frequency | Spectrum | [Chapter 6](#spectrum) |
| Change line colors, ranges, and arrangement | Graph Setup (Alt+S) | [Chapter 5](#graph-setup-alts) |
| Calculate values to make new lines | Calculation | [Calculation](02_calculation.md) |
| Reduce noise | Filtering | [Filtering](03_filtering.md) |
| Average, maximum, total | Statistics, accumulation | [Statistics, accumulation, 2D frequency](04_statistics.md) |
| Correct names and units, join files | Information screen, "File" menu | [Chapter 7](#7-information-screen-and-editing), [Chapter 8](#8-multiple-files) |
| Use the data in a spreadsheet or report | Copy, save as text, print | [Chapter 6](#6-results-screen), [Chapter 9](#9-saving), [Chapter 10](#10-printing-and-figures) |
| View seismic waveforms | Reading miniSEED | [Try it with seismic waveforms](06_try_earthquake.md) |

You can open TMD (the format of this application), delimited text (such as CSV), miniSEED, and NetCDF files. A CSV file needs a setup that describes the meaning of its columns. You can create the setup on the screen ([Chapter 3](#open-your-own-csv)).

### Terms

| Term | Meaning |
|---|---|
| Channel | One measured item. It becomes one line in a graph. Examples: Temperature, Flow rate |
| TAG | The short name of a channel. It is used in formulas and setups. Example: `TEMP` |
| Step, data No. | The order of the record. The first one is 0 |
| Sampling rate | The number of records per second [Hz]. 1 Hz is every second. 100 Hz is every 0.01 second |
| Reading line | A vertical line placed on a graph. It is used to read the values at that position, or to set the section to calculate |
| Missing | A place where there is no record, or the value is outside the valid range. The line is broken in the graph, and the table shows "Missing" |
| Spike | A value that jumps out for an instant |
| Extended information | Pairs of names and values that you can attach to a channel. Examples: latitude and longitude ([Chapter 7](#extended-information)) |

## 2. Installation and startup

### Windows

Put the files in any folder, keeping the layout below. There is no installation step.

```
MuFTDR2.exe
plugins\
  MF_TXT.dll  MF_TXT.cfg
  MSEED.dll   MSEED.cfg
  NETCDF.dll  NETCDF.cfg
  JMA.dll     JMA.cfg
help\
  index.html and other files
  en\ (English help)
lang\
  en.po (English)
  de.po (German)
  fr.po (French)
  it.po (Italian)
```

The application starts without `plugins`, but then it can open only TMD files. `help` contains this guide and the samples. Press F1 to open it. Without `lang`, the screens are in Japanese only.

### Linux

```
MuFTDR2
plugins/
  MF_TXT.so  MSEED.so  NETCDF.so  JMA.so  and their .cfg files
help/
lang/
```

You need the GTK 3 and Blosc2 shared libraries (the Ubuntu packages are `libgtk-3-0t64` and `libblosc2-7`). To read NetCDF files, you also need `libnetcdf22`. Without it, only NetCDF files cannot be read.

### Display language

Choose the language of the screens with "View → Language". You can choose Auto, Japanese (日本語), or a language that has a file in the `lang` folder, such as English. The change takes effect at the next startup. With "Auto" (the initial setting), the screens are in Japanese if the language of the PC is Japanese. Otherwise, the language file for the language of the PC is used. If there is no such file, English is used.

- The selected language is also used for the text in figures, the headings of numeric tables, and the headings of copied and saved text. If you choose Japanese, these are the same as before.
- Names in the data (channels, stations, comments) and file formats do not change. The decimal point of numbers is always ".".
- The English help is in `help\en`. In any language other than Japanese, F1 opens the English help.
- The German, French and Italian texts are machine translations that native speakers have not reviewed yet. Please report errors in the GitHub Issues.
- The languages are defined by the files in the `lang` folder: `en.po`, `de.po`, `fr.po`, and `it.po`. To add another language, copy `en.po` and rename it, for example to `es.po`. Keep the character encoding in UTF-8 and translate each `msgstr`. Then correct `Language` and `X-Language-Name` (the name shown in the menu) at the beginning of the file. Text without a translation is shown in Japanese.

### Startup arguments

```
MuFTDR2.exe [-ini=path of the settings file] [file to open]
MuFTDR2.exe -convert=folder [-ini=path of the settings file]
```

Settings are saved in `MuFTDR2.ini` in the same place as the executable file. The conditions of the filter setup are kept next to it in `MuFTDR2_filter.flc`. You can change the location with `-ini`.

`-convert` works on each `csv\<name>` in the folder. It merges the CSV files into one `<name>.tmd`, aligned by time, and then exits. Only folders that contain `earthquake.txt` are processed. The converted CSV files are deleted. It is used in [View the strong-motion data of the JMA](06_try_earthquake.md#view-the-strong-motion-data-of-the-jma).

You can check which formats are loaded with "Help → Plugin Information". The formats are tried from the top. To read files with the same extension in another format, change the order with "Up" and "Down" and click OK.

## 3. First steps

Use the sample `sample/sample.csv`. It is data of temperature, humidity, flow rate, and running state, in the form of a record taken every second for 30 minutes (the data is synthetic).

1. **Open**: Drag `sample.csv` onto the window. You can also use "File → Open" (Ctrl+O).
2. **Show a graph**: Press Ctrl+G.
3. **Make it easier to read**: Press Alt+S, select `sample.cfg` in the same folder with "Load setup", and click OK. The lines are separated into tiers.
4. **Calculate**: Open `sample.fcf` with "Data → Calculation → Open Calculation Setup", and press Alt+C. Channels such as Accumulated flow are added.
5. **Show the calculated lines too**: Press Alt+S again and load `sample.cfg`.

![Graph screen](img/graph.png)

Next, try the following operations.

- Drag on the graph while holding Shift to zoom into that part. "Previous View" in the menu takes you back.
- Press the left button on the graph to show the values at that position.
- Place a reading line with Alt+B, and see the table of values with Ctrl+R.

You can try large data in [Try it with seismic waveforms](06_try_earthquake.md).

### Open your own CSV

When you open a CSV file (`*.csv` `*.txt` `*.tsv` `*.dat`) that has no matching setup, you are asked "Do you want to create a reading setup for this file?". If you choose "Yes", a screen opens with settings estimated from the contents of the file. "File → Create CSV Reading Setup" opens the same screen.

![CSV reading setup](img/csv_setup.png)

1. In the upper table, check that the heading line (yellow) and the first data line (green) are correct. If not, correct them in the fields below.
2. In the middle table, correct the column names, TAGs, units, and vertical axis ranges. A TAG is a name used in formulas, so use letters and digits.
3. Click "Test". The number of points, the sampling, the start date/time, and the first values are shown. If they match the values in the file, the setup is correct.
4. Click "Save and open". From then on, you can open files with the same heading directly.

For details, see [Reading setup](05_import_settings.md#create-the-setup-on-the-screen).

## 4. Switching screens

| Screen | Key | Contents |
|---|---|---|
| Information | Ctrl+I | Information on the file and channels, saving settings |
| Graph | Ctrl+G | Normal graph |
| Results | Ctrl+R | Results such as numeric tables and statistics |
| Detailed Graph | Ctrl+D | A graph for printing and reports, with detailed settings for axes and legends |
| Reading Line Detailed Graph | (Menu) | A detailed graph that overlays data starting at the reading line positions |
| Seismic waveform | (Menu) | Figures of seismic waveforms, JMA seismic intensity (a reference value), and spectra, one station at a time ([below](#seismic-waveform-view)) |
| Two Graphs | (Menu) | Two graphs, one above the other. Their settings and ranges are separate. F6 moves between them |
| Graph Columns (Earthquake) | Ctrl+K | A graph that arranges many stations in 1 to 4 columns. F6 moves to the next column ([below](#graph-columns-earthquake)) |

In the two graphs and the graph columns, menu operations apply to the pane you clicked last.

## 5. Graph operations

Learn these five operations first.

| Operation | Keys and mouse |
|---|---|
| Zoom in | Shift+drag |
| Move left and right | Wheel |
| See values | Press the left button |
| Place a reading line | Alt+B |
| Change line settings | Alt+S |

### Change the range

| Operation | Action |
|---|---|
| Shift+drag, or drag on the time bar below | Zoom into that range |
| Wheel | Move by 1/10 of the display width. With Ctrl, move one screen at a time |
| "Previous View" in the menu | Go back to the previous range |
| "Show Whole Range" in the menu | Show everything |

Short spikes are always drawn, however far you zoom in or out.

"[clipped]" after a name in the legend means that some points of the record reached the upper limit (the actual values may be larger than those shown. See [Reading setup](05_import_settings.md#clipping)).

### Read values

| Operation | Action |
|---|---|
| Press the left button on the graph | Show the values at that position in a balloon |
| Alt+B | Add a reading line |
| Drag near a line | Move the line. ESC or the right button cancels |
| ← → | On a line, move the line one point at a time. With Shift, 10 points at a time |
| Ctrl+← →  | Go to the previous or next reading line |
| Alt+D | Delete the line at the mouse position |

The values at the reading line positions are listed under "Data reading" on the results screen (Ctrl+R).

![Data reading table](img/result.png)

### Place reading lines automatically

![Auto Add screen](img/autoline.png)

| Function | Key | Where lines are placed |
|---|---|---|
| Auto Add | Alt+A | Points where the value crosses, exceeds, or falls below the threshold |
| Auto Add (Continuous) | Alt+M | Set several of the above conditions and run them together |
| Auto Add (Value) | Alt+V | Points where the value enters the range "value ± error" (start), the last point before it leaves (end point), or both (before/after) |
| Add at Equal Intervals | (Menu) | At the same interval from one existing line |

- **Continuation condition**: When this number of consecutive points meets the condition, a line is placed at the first of them. Increase it if noise produces many lines.
- **Search count**: The maximum number of lines added this time. 0 means no limit.
- **Add a reading line**: When off, the existing lines are deleted before the new ones are placed.

#### Place lines before and after missing data

If you check "Missing" in Auto Add (Value), the value and the error are not used. Lines are placed before and after the places where data is missing. Missing data means points that have no value or are outside the valid range.

| Condition | Where lines are placed |
|---|---|
| Around missing data | Both of the two below |
| After missing data (start of data) | The first valid point after the missing data |
| Before missing data (end of data) | The last valid point just before the missing data |

- **Length of missing data**: Only missing data that continues for at least this number of points is used. Shorter gaps are treated as continuous data.
- The first and last data are also treated as a start and an end. With "Search from current position", the current position is not treated as a start if it is a valid point.
- If there is no missing data at all, no line is placed.

You can view data with separate sections, such as earthquake event records, one by one with the following steps. If you also want the maximum of each section, the [Event list](#event-list) is useful.

1. Check "Missing" with Alt+V, set the condition to "After missing data (start of data)", and run it.
2. Adjust the time axis to the width you want to see.
3. Move to the start of the next event with Ctrl+→, and to the previous one with Ctrl+←.

At first, the line you move to is placed at the center of the screen. If you select "Start" in "Reading Line Jump Position" in the menu, the start of the event comes to the left edge of the screen.

### Graph Setup (Alt+S)

![Graph Setup](img/graph_setup.png)

One row is one line. It is quick to set the items in this order.

1. Check "Display". You cannot change the other fields of a row that is not checked.
2. Select a channel in "Item". Lower limit, Upper limit, and Step are filled with values that suit the channel.
3. In "Position %", decide where in the graph the line is drawn.
4. Check the result with "Apply" while the screen stays open, and click "OK" if it is good.

| Field | Contents |
|---|---|
| Display | Draw the checked lines |
| Item | Channel. Select it with ▼ or "Select items" |
| Line color, Line width | Appearance of the line. Click the color cell to choose a color |
| Lower limit, Upper limit | Values at the bottom and top of the frame in which the line is drawn |
| Step | Interval of the horizontal grid lines (in the unit of the value) |
| Position under Position % | Position of the top of the frame. **The top of the graph is 0 and the bottom is 100** |
| Height under Position % | Height of the frame. The whole graph is 100 |

If the names are long, the fields on the right are hidden. Widen the screen or scroll the table sideways.

#### Decide the display position

Each line has its own frame. "Position" is where the frame starts (percent from the top), and "Height" is the size of the frame (percent). The top of the frame is the upper limit, and the bottom is the lower limit.

![Example of position and height](img/graph_position.png)

| Arrangement | Position | Height |
|---|---|---|
| Only one, large | 0 | 100 |
| 2 tiers | 0, 50 | 50 |
| 3 tiers | 0, 33, 66 | 33 |
| 4 tiers | 0, 25, 50, 75 | 25 |
| 5 tiers | 0, 20, 40, 60, 80 | 20 |
| 10 tiers | 0, 10, 20 … 90 | 10 |
| Large on top, 2 small tiers below | 0, 60, 80 | 60, 20, 20 |
| Overlay for comparison | Same value | Same value |

- For N tiers, the height is 100 ÷ N, and the positions are the heights added in order.
- Lines with the same position and height overlap in one frame. If their units are the same, set the same lower and upper limits too, so that you can compare their sizes. This suits waveforms of three components, for example.
- Keep the sum of position and height at 100 or less. The part beyond it goes below the graph and cannot be seen.
- When a value goes beyond the frame, it is cut at the frame if "Crop to Displayed Range" is checked. Otherwise it is drawn into the neighboring frames.

#### Copy and paste the table

When you set many lines, copying is faster than entering them row by row. Select cells by dragging or with Shift+click. Click the number at the left end (IDX) to select a row. Clicking a color cell opens the color chooser, so select color cells with Ctrl+click or by dragging.

| Key | Action |
|---|---|
| Ctrl+C | Copy the selected cells |
| Ctrl+V | Paste from the upper left of the selection |
| Ctrl+X | Copy and erase |
| Delete | Empty text and number cells |

| What you want to do | Steps |
|---|---|
| Put the same value in all rows | Ctrl+C on one cell → select the target cells vertically → Ctrl+V. Use this for height, line width, step, and so on |
| Make line colors the same | Ctrl+click the source color cell and Ctrl+C → select other color cells and Ctrl+V |
| Use the same colors and ranges as the tier above | Ctrl+C several rows from line color to step together → Ctrl+V on the first "Line color" of the next tier |
| Copy a whole row | Click IDX and Ctrl+C → click the IDX of the destination and Ctrl+V → select only the item again |
| Make the values in a spreadsheet | Make the position column (0, 5, 10 …) as a series in a spreadsheet, copy it, and Ctrl+V at the top of "Position" |
| Keep the settings, or move them to another screen | Copy the table and paste it into a spreadsheet. You can edit it and copy it back |

- Values do not go into rows that are not checked. First paste into the "Display" column to check the rows (1 is checked, 0 is not). If you copy "Display" and the columns to its right together, one paste is enough.
- When you select "Item" again, Lower limit, Upper limit, and Step change to the values of the selected channel. Paste the ranges afterwards.
- Values that do not suit a column, and values that go beyond the table, are skipped.
- After pasting, the graph does not change until you click "Apply" or "OK". "Cancel" discards the changes made after the last apply.

#### Time axis and other fields

| Field | Contents |
|---|---|
| Start position, End position, Range | The range to display. If you change the range (width), the end position changes |
| Setup unit | The unit of the range, such as % of the data, number, seconds, or minutes. "Whole range" selects everything |
| Step | Interval of the vertical grid lines (in the setup unit) |
| Item name display | Whether the legend shows the data name or the TAG |
| Background, Text, Grid, Reading lines | Their colors |
| Character size | Set separately for the screen, printing, and copying figures |
| Fix horizontal axis | "Load setup" does not change the time axis range |

| Button | Action |
|---|---|
| Autoscale | Fit the lower limit, upper limit, and step of the displayed lines to the data in the time axis range, and apply them to the graph at once |
| By Distance | Arrange in order of distance from the hypocenter (below) |
| Save setup, Load setup | Save to or load from a `.cfg` file. Channels are remembered by TAG, so the file can be used for other files with the same TAGs |

#### Arrange by distance from the hypocenter

![Arrange by distance](img/distance_dialog.png)

"By Distance" arranges the stations from top to bottom, starting with the one closest to the hypocenter. Position and height are set automatically. You can use it with data that has station positions or epicentral distances (extended information `lat` `lon` or `dist_km`). In miniSEED, these are attached if you place the station and hypocenter tables ([06](06_try_earthquake.md)).

- Choose the target from components such as vertical, acceleration, displacement, vector acceleration, and JMA seismic intensity (a reference value).
- The maximum number of lines is 1 to 60.
- If you do not change the latitude and longitude, the epicentral distance in the record is used. If you change them, the stations are arranged by distance from that point.
- There is one line per station. If a station has more than one, the one with the higher sampling rate is used.
- "OK" puts the result into the table. "Apply" or "OK" applies it to the graph.

If "Arrange automatically on load" (on by default) is on, the stations are arranged when you open a file. This works only when all of the following are true.

- There are two or more stations with an epicentral distance.
- The axes are not fixed. After "Apply" or "OK" in Graph Setup, they are fixed, so the stations are not rearranged.
- None of the TAGs of the lines displayed with the current settings is in the file.

An automatic arrangement is reverted to the original settings before the next file is opened, and then the conditions are checked.

#### Related functions

These are in the "View" menu.

- **Autoscale**: Fits the vertical axis of the selected series to the data being displayed. The lower and upper limits become multiples of the step (1, 2, or 5 multiplied by a power of 10). The vertical axis right after opening a file is also set to a round range that includes 0% and 100% of the channel (example: 0 to 65535 becomes 0 to 70000 with a step of 10000).
- **Hold Axis Scale**: Keeps the axis ranges when you open another file.
- **Graph limits**: Draws only the data that meets a condition (example: only while running).
- **Ignore Delay Time**: Stops the correction for the delay time set for a channel.

## 6. Results screen

| Page | Contents |
|---|---|
| Whole-range trend, Partial trend | Numbers for everything, or for the range selected with "Crop Data" or "Crop to Displayed Range" |
| The same (selected) | Only the channels selected with "Numeric Display Setup" |
| Accumulation | Results of accumulation |
| Average, Minimum, Maximum, Standard deviation | Results of statistics |
| Data reading | Values at the reading line positions |
| 2D frequency | Results of 2D frequency |
| Event list | Sections in the record, with the maximum of each section and so on |

Copy the selected range with Ctrl+C and paste it into a spreadsheet. With "Edit → Include Row/Column Names", the headings are also included.

### Event list

This divides the record into sections (events) and makes a table of the start date/time, length, maximum, and so on of each section. You can jump from a row of the table to its position in the graph.

1. Select "Data → Analysis → Event List".
2. Select how to set the sections and the item, and click "Run".
3. Double-click the row you want to see, or select it and press Enter. The graph shows that section with a little margin before and after it.
4. On the graph screen, F8 moves to the next event and F7 to the previous one. "Previous View" returns to the original range.

| How to set the sections | Section |
|---|---|
| Split at missing data | Places where the data of the selected item is continuous. Use it for intermittent data such as event records |
| From a reading line to the next | From each line to just before the next line. The last one extends to the end of the data |
| Pairs of reading lines | Between the 1st and 2nd lines, the 3rd and 4th lines, and so on |

| Setting | Contents |
|---|---|
| Item | The channel that is checked for missing data and whose maximum and so on are found |
| Length of missing data | Missing data shorter than this number of points is treated as continuous data |
| Minimum length | Sections shorter than this number of points are not listed |

- "Peak amplitude" is the magnitude of the value farthest from 0.
- If there is a JMA seismic intensity channel (TAG ending in `_INT`), the largest intensity in the section and its station are also shown. The intensity is a reference value calculated from this record. It is not an announcement of the Japan Meteorological Agency (JMA).
- For data without a date/time, seconds from the start of the record are shown instead.
- The table does not change when values are changed by calculation or filtering. Run it again. The table is cleared by editing that changes the number of points.

### Spectrum

This shows in a figure which frequency components the waveform contains, and how much. Use it to examine the frequencies of machine vibration or power supply noise, or the periods of seismic waves.

1. Show the line you want to examine in the graph, and zoom into the range you want to examine.
2. Select "Data → Analysis → Spectrum" (Alt+P). The displayed lines are shown in the same colors as in the graph (up to the first 40).

![Spectrum](img/spectrum.png)

| Operation | Action |
|---|---|
| Drag left or right on the figure | Zoom into that frequency range. The vertical axis is fitted automatically |
| Double-click the figure | Return to the whole view |
| Move the mouse over the figure | The frequency, period, and value of the nearest line are shown below the figure |
| Check boxes in the list on the right | Show or hide lines |

You can change the width of the list on the right by dragging the border between it and the figure. For each line, the list shows the frequency and period at which the value is largest in the range shown in the figure.

| Condition | Contents |
|---|---|
| Range | Displayed range, Whole, or Between the first and last reading lines (when there are two or more lines) |
| FFT points | The number of points transformed at a time. A larger number separates frequencies more finely. A smaller number gives more averaging and a smoother line. The resolution is "sampling rate ÷ number of points" |
| Window | Hann: use this normally. Flat top: to read the amplitude of a sine wave correctly. None: no window |
| Vertical axis | See the table below |

| Vertical axis | Suitable use |
|---|---|
| Amplitude | The size of vibration at a fixed frequency. It is the half amplitude of a sine wave |
| Square root of power spectral density | The size of noise. The value hardly changes when you change the number of FFT points |
| Power spectral density | Same as above. The squared value |

- The range is divided into segments that overlap by half. The mean of each segment is subtracted, the segments are transformed, and the results are averaged (Welch's method).
- Segments that contain missing data are not used. The number not used is shown in "Excluded (missing)" in the list on the right.
- When FFT points is "Auto" and every segment has missing data, the number of points is reduced down to 256 for the calculation.
- If "Cannot calculate" is shown, widen the range or reduce the FFT points.
- "Copy values" copies the values of all frequencies, regardless of zooming.
- "Copy list" copies the list on the right as a table. The first row is the heading, and after it each row is one line. Only the checked lines are included.
- "Copy picture" copies the displayed figure as a vector picture (EMF on Windows, SVG on Linux). "Save as SVG" saves the same figure to a file. In both, the vertical axis title is placed vertically on the left.
- "Picture setup" changes the text and lines used for copying and saving. The figure on the screen does not change. The settings are kept in `MuFTDR2.ini`.

| Picture setup | Contents |
|---|---|
| Axis numbers, axis titles, legend, condition text | Font, weight, italic, and size. The axis settings are common to the horizontal and vertical axes |
| Width of spectrum lines, frame, and tick marks | 0.25 to 10 pt |

If the text is too large to fit in the figure, it is reduced to a size that fits.

## 7. Information screen and editing

| Page | Contents |
|---|---|
| File information | Number of points, sampling rate, start date/time, comments. White fields can be edited |
| Channel information | Name, TAG, unit, conversion coefficients, delay time, and so on |
| Saving information | Range and interval to save, delimiter of text |
| Saving information (channels) | Channels to save, and text added before and after them when saving as text |

### Extended information

Right-click the "Channel information" table and select "Extended Information" to see, add, change, and delete the names and values attached to the channel. You can also add your own items, such as the measurement location or the instrument number. A name consists of half-width letters, digits, and `_`. The type is real number, integer, or text.

If you use the station and hypocenter tables with miniSEED, the following items are attached.

| Name | Contents |
|---|---|
| `lat` `lon` `elev` | Latitude and longitude of the station [degrees], elevation [m] |
| `site` | Station name |
| `ev_name` `ev_time` `ev_lat` `ev_lon` `ev_depth` `ev_mag` | Location of the hypocenter, date/time (UTC), latitude, longitude, depth [km], magnitude |
| `utc_offset` | Difference between the measurement start date/time and UTC [minutes] |
| `dist_km` `baz` | Epicentral distance [km], direction of the epicenter seen from the station [degrees] |
| `clip_n` `clip_time` | Number of clipped points, first date/time (UTC) |
| `jma_int` | Maximum of the JMA seismic intensity (a reference value calculated from this record, not an announcement of the JMA). Only for intensity channels |

Only BLOSC2 TMD files can store extended information. It is lost if you save in another format.

### Editing

The slope and offset in Channel information can be changed only when "Edit → Advanced Edit Mode" is on. Change the sampling rate by double-clicking its field. The type cannot be changed.

Editing in "Data → Others":

| Function | Contents |
|---|---|
| Save the displayed range | Sets the displayed range as the range in "Saving information" |
| Save Displayed Range | Saves only the displayed range to a TMD file |
| Delete the displayed range | Removes the displayed range and closes the gap |
| Add Blank Data | Adds empty steps at the end |
| Add Data Channels | Adds empty channels |
| Remove missing data | Removes the steps where the reference channel is at or below the threshold |

Editing does not change the original file until you save.

## 8. Multiple files

"File" menu:

| Function | Contents |
|---|---|
| Add File | Joins a file with the same structure to the end. A gap between them can be filled with empty steps |
| Batch Add Files | Does the above for several files in succession |
| Batch Add by Time | Combines files with different start date/times into one, aligned by date/time. Places without data become missing |
| Merge Files | Adds the channels of another file. If the sampling rates differ, they are matched. Decide the overlay position with the lines in the two graphs. Channels with the same TAG are not added |
| Batch Conversion | Converts several files to TMD. The result is `original name.tmd` next to the original file |
| Batch Extraction | Takes out only the specified channels. The result is `name.pu.tmd` |
| Batch Partial Extraction | Takes out only the specified range. The result is `name.cut.tmd` |

Batch processing overwrites result files that already exist.

## 9. Saving

Formats of "Save As":

| Format | Features |
|---|---|
| BLOSC2 (default) | Fast to read and write, and small. Data with channels of different sampling rates, and data with missing parts omitted, can be saved as they are. The character encoding is UTF-8, so any character can be used in names and so on. Extended information of channels is also kept. Old versions cannot open it |
| Uncompressed | Old versions of MuFTDR can also open it. The character encoding is Shift_JIS |
| Compressed (NIFSQ) | Old versions can also open it. The character encoding is Shift_JIS. It cannot be used for data with very many channels (one step larger than about 4 KB), for example |

- Overwrite save (Ctrl+S) keeps the format of the file as opened. Uncompressed and compressed files in UTF-8 made with previous versions can also be overwritten as they are.
- Before a save that loses data (out of range, decimation, channels not saved, and so on), the application shows what is lost and asks for confirmation.
- Channels made by calculation and filtering are initially set not to be saved. To keep them, check them in "Saving information (channels)".
- In "Save as text", the delimiter and the date/time columns are set in "Saving information". The character encoding is Shift_JIS. Missing data becomes an empty field. In a decimated save, the average excludes missing data.

## 10. Printing and figures

- Print (Ctrl+P) and print preview print the current screen. With "Print Whole Range", a graph can be printed over its whole range, split into parts.
- Make figures for papers and reports with the [Detailed graph](#detailed-graph), where you can use "Save as SVG".
- "Copy as Picture" (Ctrl+J) copies the graph as a vector picture (EMF on Windows, SVG on Linux). It does not become coarse when enlarged.

### Detailed graph

This is a screen for making figures for papers and reports. You can set the paper, the positions of the tiers (layers), the ranges and steps of the axes, the fonts, the line widths, and the legend.

![Detailed graph of five seismic elements](img/ext_graph.png)

At first, five tiers are shown: velocity, acceleration, displacement, vector acceleration, and JMA seismic intensity (a reference value). Lines appear for the Chichijima (`PS_OGS`) data in [Try it with seismic waveforms](06_try_earthquake.md). For other data, only the axes appear, so select "Item" on the setup screen.

To open the setup, show the detailed graph and press Alt+S.

| Setting | Contents |
|---|---|
| Upper table | For each tier: position and height (% of the paper), axis title, range, step, number format, decimals, font |
| Lower table | For each line: item, tier to draw in, color, width, legend |
| Time axis start, Setup unit | The position set to 0 on the X axis, and its unit |
| Paper | A4 landscape, A4 portrait, Letter landscape, Letter portrait. Applies to the screen, copy, SVG, and printing |
| Align vertical axis titles | Moves the titles away from the numbers and aligns them in one vertical line across the tiers |
| Load setup, Save setup | Read and write `.grp` files |
| Restore defaults | Returns to the initial five-tier settings. "OK" confirms it |

Choose the number format for each tier and for the X axis.

| Number format | Example |
|---|---|
| Standard | `0.01`, `0.008`, `0` |
| Aligned | `0.010`, `0.008`, `0.000` |
| Exponent | 1.0×10⁻², 0.8×10⁻², 0. On an axis whose maximum is 1 or more and less than 10, ×10 is not added |

"Auto" for "Decimals" matches the number with the most digits on that axis.

The settings confirmed with "OK" are kept and become the initial display from then on.

To save the figure to a file, use "Save as SVG" in "File" or the toolbar button (to the right of "Save as"). It can be used with the detailed graph and the reading line detailed graph.

- The figure size and line widths stay in the mm you set. The background is transparent.
- Each line is one shape, and text is kept as text. You can change colors and text with software that can edit SVG.
- Text is displayed with the fonts on the computer that opens the file.

A figure on portrait paper is printed in portrait orientation. Select the paper size in the printer settings.

### Seismic waveform view

"View → Seismic waveform" summarizes the shaking at one station on one sheet, in a layout close to the strong-motion waveform plots of the JMA. Select a station in the list on the left to change the figure. You can also use the up and down keys.

![Seismic waveform view](img/seismic_view.png)

You can use it with data that has all three components (vertical and two horizontal), the station position (extended information `lat` `lon`), and units of `m/s` or `m/s2`. In miniSEED, this is the case if you place a station table ([06](06_try_earthquake.md)). The [strong-motion data of the JMA](06_try_earthquake.md#view-the-strong-motion-data-of-the-jma) can be used as it is.

| Figure | Contents |
|---|---|
| Acceleration, velocity, displacement | North-south (NS), east-west (EW), up-down (UD). North is positive for NS, east for EW, and up for UD. The vertical axis is the same for the three components |
| JMA seismic intensity (reference value) | The line is the value found from the 5 seconds up to each time. The number in the heading is found from the whole range |
| P, S | The arrival times of the P and S waves ([explanation below](#position-of-p-and-s-waves)). When outside the range of the figure, "◀P" or "S▶" is shown at the edge |
| Fourier spectrum | The strength of each period contained in the shaking. The horizontal axis is the period |
| Relative velocity response spectrum | The maximum shaking velocity when a building or other object is regarded as a pendulum that shakes easily at a certain period (damping ratio 5%). The horizontal vector combines north-south and east-west |

| Condition | Contents |
|---|---|
| Range | Auto: from a little before the P wave, with a length that depends on the distance. If the hypocenter is unknown, the whole record. Also: the graph display range, the whole record, and around the P wave |
| Before P, After P | Number of seconds when the range is "Around P". Applied when you press Enter or leave the field. Places without a record are blank |
| Horizontal axis | With "Seconds from P", the P wave arrival is 0 seconds. The date/time of 0 seconds is shown at the upper left. "Time of day" shows the recorded date/time |
| Period removed in integration | Periods longer than this are removed from velocity and displacement. "Auto" means "Match the JMA figure" for JMA strong-motion data, and 100 seconds otherwise |
| Smoothing | The width used to smooth the Fourier spectrum. Choose 0.4, 0.3, 0.2, 0.1 Hz, or none. With 0.4 Hz, the shape on the side of periods longer than 2 to 3 seconds cannot be seen, so use 0.1 Hz or "None" for distant earthquakes |
| Rotate to NS and EW | For stations whose horizontal components do not point north-south and east-west (names ending in 1 or 2, for example), corrects them using the orientations in the table. If the orientation is unknown, "Horizontal 1" and "Horizontal 2" are shown |

- The JMA seismic intensity (reference value) and the two spectra are also found from the waveform in the selected range. A short range changes the values.
- You can use print, "Copy as Picture", and "Save as SVG".
- With strong shaking near the hypocenter, a slight tilt of the instrument or the like can make the displacement larger than it actually is. Shorten "Period removed in integration" to 10 seconds, for example.
- With "Match the JMA figure", the displacement is almost the same as in the published figures, and the velocity is close. Other choices remove long periods differently, so the values differ from the published figures. Acceleration, intensity, and the two spectra are almost the same with any choice.
- The JMA seismic intensity here is only a guide, calculated from this record. It is not the intensity announced by the Japan Meteorological Agency. With 20 Hz records, it comes out lower because fast shaking is lacking.
- A record marked "Clipped" has values smaller than the actual shaking.
- If "The range is too long" is shown, narrow the range in the graph and set the range to "Graph display range".

#### Position of P and S waves

The position of the P wave is found automatically from the onset of shaking in the vertical waveform. How it was decided is shown at the upper right of the figure.

| Display | How it was decided |
|---|---|
| picked from waveform | The point where the shaking suddenly becomes larger, between 5 seconds before and 8 seconds after the calculated value |
| calculated | When the onset of shaking is not clear. It is calculated from the hypocenter position and origin time with an average velocity model of the earth (IASP91). It may differ from the actual time by several seconds |
| (origin time corrected by +33.7 s from waveform) | Added to either of the above. Used when the origin time is known only to the minute (such as part of the JMA strong-motion data from 2003 to 2007) and the seconds of the origin time were found from the onsets at all stations |

- The position of the S wave is not found from the waveform. The calculated time difference between the P and S waves is added to the position of the P wave.
- For huge earthquakes whose shaking grows slowly, records that still contain the shaking of the preceding earthquake, and weak shaking far away, it may not be found or may be off. If you need an accurate time, check the waveform.
- For data without the hypocenter position and origin time, the P and S waves are not shown.

### Graph columns (earthquake)

"View → Graph Columns (Earthquake)", Ctrl+K, or the yellow "G" on the toolbar arranges the waveforms of many stations in 1 to 4 columns. You can see on one screen how the shaking travels far, and the relationship between acceleration and intensity at the same station. You can use it with data that has station positions or epicentral distances.

![Graph columns](img/seismic_columns.png)

- The horizontal axis range, unit, step, and reading lines are the same in all columns. When you zoom or move in one column, the others also move.
- Set the arrangement on the "Earthquake" tab of Alt+S. On the "Graph" tab, you can adjust the lines of the active column one by one. The adjustments are lost when you next apply the "Earthquake" tab or change the page.
- "OK" and "Apply" apply the contents of the displayed tab. Applying on the "Earthquake" tab switches to graph columns. The line settings of the single graph and two graphs do not change.
- The colors of background, text, grid, and reading lines and the character size on the "Graph" tab are common to all columns and the single graph. The time axis, item name display, cropping, and fixed horizontal axis are common to all columns.
- Print and "Copy as Picture" apply only to the active column.

#### The "Earthquake" tab

!["Earthquake" tab](img/seismic_layout_setup.png)

Select the stations to display in the list on the left. Click a heading to sort, and press Space to toggle the check of the selected rows. Double-click a row or press Enter to move to the page that contains that station. "Save as CSV" writes out the list for all stations.

The maximums in the list are found from the whole data. The peak acceleration is the maximum of the three-component vector value if there is one, and otherwise the largest of the maximums of the components. The intensity is a reference value calculated from this record. It is not the intensity announced by the Japan Meteorological Agency.

| Setting | Contents |
|---|---|
| Item | Components of acceleration, velocity, and displacement, vector acceleration, and JMA seismic intensity (reference). Only those in the data are shown. "Record" is the original waveform that cannot be classified as acceleration, velocity, or displacement from its unit and so on |
| Height ratio | The ratio of heights when items are stacked vertically |
| Line color | If you check "Specified", all lines of that item take the color of the button on the right. Items not checked are automatic: with only one item, the color changes for each station; with two or more, each item has a fixed color |
| Arrangement | See the table below |
| Order | Nearest first, Largest intensity first, or Largest peak acceleration first |
| Vertical axis | Use "Same scale for all stations" to compare the size of shaking, and "Auto for each station" to compare waveform shapes. Intensity is 0 to 7 in both |
| Time axis | Use "As recorded" to see how the P and S waves arrive later at more distant stations. Use "Align to P arrival" to compare the time from P to S and the shapes of the waveforms. It can be selected for data with a known hypocenter |
| Columns, Stations per column | 1 to 4 columns, 1 to 60 stations. A column holds up to 60 lines, so reduce the number of stations when there are many items |
| Position in proportion to distance | Sets the vertical position according to the epicentral distance. Nearer is higher. A distance scale appears at the right end. "Wave height" is the height of one waveform |
| P and S wave lines | Arrival times. P is blue and S is red. One pair is drawn for each station. With positions in proportion to distance, they become continuous lines |
| Previous, Next | Change the page. Applied to the graph at once |

| Arrangement | Suitable use |
|---|---|
| Fill down, then continue in the next column | Line up the same item of many stations to see how the shaking travels |
| One column per item | Arrange acceleration, velocity, and intensity from the left, for example. The same row is the same station |
| Group all stations by item | Divide one column into, for example, the acceleration of all stations in the upper half and the intensity of all stations in the lower half |

- The positions of the P and S waves are decided in the same way as in the seismic waveform view ([Position of P and S waves](#position-of-p-and-s-waves)). Stations without all three components use calculated values. The continuous lines with positions in proportion to distance are also calculated values, so they may differ from the onset of the waves by several seconds.
- "Align to P arrival" also uses these positions. Stations with an unknown arrival time are not arranged.
- While aligned, the times on the lower scale and in the balloon are "Seconds from P arrival". The data does not change. "Data reading" on the results screen gives values at the recorded times, so they differ from the values in the balloon.
- The settings are kept for the next startup. Unchecked stations and the page are not kept.

## 11. Channels with different sampling rates

In data such as miniSEED, where each channel has a different sampling rate, a low-rate channel holds only its original points.

In the sampling rate field of "File information", the highest rate is followed by a breakdown such as "(100Hz: 3ch, 40Hz: 12ch)". The two columns at the right end of "Channel information" show the sampling rate and data count of each channel.

- Graphs connect the original points with straight lines.
- Statistics, filters, and formulas are calculated with the original points.
- In tables, the same value continues until the next point.
- Deleting rows, joining, adding blanks, removing missing data, and merging keep the points of each rate. The highest rate is processed as specified, and lower rates are aligned to the nearest point. The difference is smaller than the interval of one point at that rate.
- Batch extraction also takes out the points of each rate. If you select only low-rate channels, the result is data at that rate. When saved in BLOSC2, it stays small.
- Saving in a format other than BLOSC2, joining files with different sets of rates, and converting the rate require all channels to be at the highest rate. The data becomes large, so when saving and editing, the application shows the size before and after and asks for confirmation.

### Long gaps of missing data

miniSEED files with long breaks in the record are read without holding the sections that are only missing data (in blocks of 4,096 points). They are omitted only when the held size becomes smaller by 10% or more and by 1 MB or more. The values in graphs, tables, and calculations are the same as without omission.

- If you save in BLOSC2 without decimation, the data is saved with the sections still omitted.
- Saving in other formats, decimated saving, editing the data (deleting rows, joining, adding blanks, removing missing data, merging, converting the rate), and overwriting existing channels by calculation and filtering require the omitted sections to be restored. The data becomes large, so the application shows the size before and after and asks for confirmation. If you choose "No", nothing is changed. In batch processing and file addition, you are asked only the first time.

## 12. Date/time display

The date/time is shown next to positions. Change the format in `MuFTDR2.ini`.

```ini
[DateTime]
TimeZone=+09:00
Format=YYYY/MM/DD HH:MM:SS
SubSecond=0
Table=1
```

| Item | Value |
|---|---|
| `TimeZone` | The time zone used to convert data recorded in UTC (miniSEED) and the start date/time of NetCDF. The form `+09:00`, `UTC`, or `local` (PC setting) |
| `Format` | Display format. `locale` follows the PC setting |
| `SubSecond` | Number of decimal places of seconds. `0` to `6`; `auto` uses as many as needed |
| `Table` | `1` adds date/time rows or columns to tables |

Edit the file after closing the application.

## 13. Types of setup files

| Extension | Contents |
|---|---|
| `.cfg` | Graph Setup (the `.cfg` files in `plugins` are different: they are reading setups) |
| `.grp` | Detailed graph settings |
| `.gdl` | Graph limits |
| `.dvc` | Channels shown as numbers |
| `.rlp` | Reading line positions |
| `.arc`, `.arn` | Conditions for automatic adding of reading lines, and the same for values |
| `.fcf` | Calculation |
| `.flc` | Filter setup ([chapter 2 of 03](03_filtering.md#2-run-several-conditions-together)) |
| `.mcc` | Multi-section analysis |
| `.idc` | Accumulation |
| `.mhc` | 2D frequency |
| `.dpc` | Channels for batch extraction |

`.flc` is UTF-8 text. The others are Shift_JIS text. Recently used files can be selected from the menu.

## 14. Troubleshooting

| Symptom | What to check |
|---|---|
| The file does not open, with a "not supported" message | Whether the format appears in "Plugin Information". For CSV, [create the setup on the screen](#open-your-own-csv) |
| Values or times of text data are wrong | The file has been read with the setup of another section. "Comment 1" on the information screen shows the name of the section used |
| "The calculation failed" is shown | [Chapter 6 of 02](02_calculation.md#6-when-it-does-not-work) |
| miniSEED values stay as count and station names do not appear | Whether the station table is in the same folder as the waveforms or in `plugins`. Whether its name matches `[STATION]` in `MSEED.cfg` ([06](06_try_earthquake.md)) |
| There are no acceleration or intensity channels | Whether `[CALC]` in `MSEED.cfg` is 1. If there is an `MSEED.cfg` in the same folder as the waveforms, that one is used |
| Stations are not arranged by distance | Whether the hypocenter was found ("震源" (hypocenter) appears in "Comment" on the information screen). If the axes are fixed, arrange them with "By Distance" in Alt+S |
| miniSEED or NetCDF times are off by 9 hours | `TimeZone` in `MuFTDR2.ini` |
| The application exits when opening a damaged NetCDF file | This happens inside the library, so it may not be preventable. Save the data you are editing first |
| Help does not open | Open `index.html` in the `help` folder in the same place as the executable file. Without the folder, it cannot be opened |

## 15. List of key operations

| Key | Action | Key | Action |
|---|---|---|---|
| Ctrl+O | Open | Alt+S | Graph Setup |
| Ctrl+S | Overwrite save | Alt+B | Add a reading line |
| Ctrl+P | Print | Alt+D | Delete a reading line |
| Ctrl+J | Copy as picture | Alt+A | Auto add reading lines |
| Ctrl+C | Copy the selection | Alt+M | The same (continuous) |
| Ctrl+W | Copy all statistics | Alt+V | The same (value, missing data) |
| Ctrl+I | Information screen | Alt+C | Run calculation |
| Ctrl+G | Graph screen | Alt+F | Filtering |
| Ctrl+R | Results screen | Alt+Z | Statistics |
| Ctrl+D | Detailed graph | Alt+X | Statistics between reading lines |
| Ctrl+← → | Previous or next reading line | Alt+W | Run accumulation |
| F1 | Open this guide | F7, F8 | Previous or next event |
| Alt+P | Spectrum | Ctrl+K | Graph columns (earthquake) |
