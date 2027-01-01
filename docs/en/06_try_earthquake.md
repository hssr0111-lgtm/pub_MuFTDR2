# Try it with seismic waveforms

Records of seismometers all over the world are open to the public on the internet. This guide shows how to download them and see how the shaking of an earthquake travels through the Earth. You can also check the speed with large data.

- If you are new, chapters 1 and 2 are enough. You need only an internet connection and about 100 MB of free space.
- The waveform files are not included in this application. Download them from EarthScope with the commands in chapter 1.

### Words used here

| Word | Meaning |
|---|---|
| Station | The place where a seismometer is installed |
| Hypocenter, epicenter | The hypocenter is the underground point where the earthquake started. The epicenter is the point on the surface just above it |
| Epicentral distance | Distance from the station to the epicenter |
| Component | Direction of the shaking. Up-down, north-south and east-west are recorded separately |
| Velocity [m/s] | Speed at which the ground moves. This is what most seismometers record |
| Acceleration [gal] | How the speed changes. It corresponds to the force that shakes things. Gravity is about 980 gal |
| Displacement [cm] | Distance the ground has moved from its original position |
| P wave, S wave, surface wave | The fast wave that arrives first, the large wave that arrives next, and the slow wave that travels along the surface and arrives later |
| Magnitude (M) | Size of the earthquake itself. Seismic intensity is the strength of shaking at a place |

## 1. Open the 2011 Tohoku earthquake

This uses the waveforms of the M9.0 main shock recorded at 12 stations, from Tsukuba to Syowa Station in Antarctica. 24 hours, 36 channels, 20 Hz, 99 MB. You can go from download to display in the following 3 steps.

![Waveforms in order of distance from the hypocenter](../img/eq_2011_distance.png)

### Step 1: Download the waveforms and tables

Make an empty folder and run the commands in it. The examples are for the Windows Command Prompt or PowerShell. On Linux and Git Bash, use `curl` instead of `curl.exe`.

```
curl.exe -fSL -o tohoku_2011.mseed "https://service.earthscope.org/fdsnws/dataselect/1/query?net=JP,PS&sta=ASAJ,CBIJ,JHJ2,JNU,JOW,YOJ,BAG,OGS,PATS,PSI,SYO,TSK&cha=BH*&starttime=2011-03-11T05:40:00&endtime=2011-03-12T05:40:00&nodata=404"
curl.exe -fSL -o earthscope_channels.tsv "https://service.earthscope.org/fdsnws/station/1/query?net=JP,PS&level=channel&format=text"
curl.exe -fSL -o earthscope_stations.tsv "https://service.earthscope.org/fdsnws/station/1/query?net=JP,PS&level=station&format=text"
curl.exe -fSL -o earthscope_events.tsv "https://earthquake.usgs.gov/fdsnws/event/1/query?format=text&starttime=2000-01-01&minmagnitude=5.5"
```

The times in the URLs are UTC. The period is 24 hours from 14:40 on March 11, 2011, Japan time.

| File | Content | Use | Size |
|---|---|---|---|
| `tohoku_2011.mseed` | Waveforms | | 99MB |
| `earthscope_channels.tsv` | Specifications of the channels (sensitivity, unit, position, sensor) | Converts the recorded values (counts) to m/s and so on | 59KB |
| `earthscope_stations.tsv` | Specifications of the stations (site name, position, elevation) | Shows the site names in the legend | 3KB |
| `earthscope_events.tsv` | Hypocenters (USGS. M5.5 or larger since 2000) | Finds the epicentral distance and arranges the stations from near to far | 1.5MB |

Do not change the names of the table files. If a table is missing, the file still opens without that information.

### Step 2: Put the calculation setup

Put `docs/sample/MSEED.cfg` in the same folder as the waveforms. It calculates acceleration, displacement, vector sum acceleration and seismic intensity, and adjusts the baseline of the waveforms to 0. Without it, only the recorded velocity is read and nothing is calculated.

```ini
[BASELINE]
Enable=1

[CALC]
Acc=1
Disp=1
VectorAcc=1
Intensity=1
```

The folder now has these 5 files.

```
MSEED.cfg
earthscope_channels.tsv
earthscope_events.tsv
earthscope_stations.tsv
tohoku_2011.mseed
```

### Step 3: Open the file

1. Open `tohoku_2011.mseed` with "File → Open", or drag it onto the window.
2. Press Ctrl+G to show the graph. The up-down motions of the 12 stations are listed in order of distance from the hypocenter.
3. Shift+drag to widen the left end, and you get the figure above (the figure shows the first 40 minutes).

If you have already set the axes in "Graph setup", the lines are not arranged automatically. Arrange them with "By Distance" in Alt+S.

## 2. What to look at

### The shaking travels far away

The earthquake occurred at 14:46:24 (Japan time). The lower the row, the farther from the hypocenter, and the later the shaking starts.

| Row | Station | Epicentral distance |
|---|---|---|
| 1 | Tsukuba (TSK) | 306km |
| 2 | Hachijojima (JHJ2) | 620km |
| 3 | Kamikawa-Asahi (ASAJ) | 647km |
| 4 | Nakatsue, Oita (JNU) | 1,187km |
| 5, 6 | Chichijima (CBIJ, OGS) | 1,242km, 1,246km |
| 7 | Kunigami, Okinawa (JOW) | 1,831km |
| 8 | Yonagunijima (YOJ) | 2,387km |
| 9 | Baguio, Philippines (BAG) | 3,226km |
| 10 | Pohnpei, Micronesia (PATS) | 3,835km |
| 11 | Parapat, Indonesia (PSI) | 5,912km |
| 12 | Syowa Station, Antarctica (SYO) | 14,420km |

- The two units on Chichijima are different seismometers of different networks. They record waves of the same shape.
- The record of Tsukuba stops about 2 minutes after the earthquake.
- The farther the station, the more the slow waves with long periods stand out.
- The record of Oita keeps shaking finely during this time, so the earthquake cannot be read from it.

### Line up velocity, acceleration, displacement and intensity

Select `docs/sample/eq_2011_tohoku_calc.cfg` with "Load setup" in Alt+S. The records of Chichijima (OGS) are shown in 5 rows. Blue is east-west, green is north-south and red is up-down.

![Velocity, acceleration, displacement, vector sum acceleration and seismic intensity at Chichijima](../img/eq_2011_calc.png)

| Row | Channel | Content | Maximum in this figure |
|---|---|---|---|
| 1 | `PS_OGS__BHE` and others | Velocity [m/s]. As recorded | 0.008 m/s |
| 2 | `…_ACC` | Acceleration [gal]. Derivative of velocity | 1.3 gal |
| 3 | `…_DSP` | Displacement [cm]. Integral of velocity | 3.9 cm |
| 4 | `…_VACC` | Vector sum acceleration of 3 components [gal] | 1.4 gal |
| 5 | `…_INT` | JMA seismic intensity, reference value (last 60 seconds) | 0.5 |

The shaking is the same, but fine waves stand out in acceleration, and large waves with a period of about 20 seconds stand out in displacement. The ground of Chichijima was moving slowly by several cm.

To see another station, select "Item" again in Alt+S. To compare the intensity of all stations, set "Target" of "By Distance" to "JMA intensity".

### Clipping of seismometers

Stations with "[clipped]" in the legend shook too much, and the record hit the upper limit. In this data, these are 7 channels of Hachijojima, Kamikawa-Asahi, Chichijima (CBIJ) and Kunigami.

- The real shaking is larger than shown. The calculated acceleration, displacement and intensity are also not correct.
- After hitting the limit, the waveform may come back with a large shift (Kamikawa-Asahi in row 3).
- The channels are listed in "Comment" of Ctrl+I.

### See the station information

Right-click a row in "Channel information" of Ctrl+I and select "Extended Information". You can see the position, hypocenter, epicentral distance and number of clipped points ([chapter 7 of the user guide](01_user_guide.md#extended-information)).

### Check the periods

To see the shaking of each station on one screen, select "View → Seismic waveform". You can change the station in the list on the left ([Seismic waveform view](01_user_guide.md#seismic-waveform-view)). To line up many stations and see how the shaking travels, press Ctrl+K ([Graph columns](01_user_guide.md#graph-columns-earthquake)).

Zoom in on a waveform and press Alt+P to show the [spectrum](01_user_guide.md#spectrum) of the displayed lines. You can see the periods of strong shaking and noise at fixed frequencies around the instrument.

### Find aftershocks

In the whole-range view, set "Target" of "By Distance" to "JMA intensity". The aftershocks after the main shock appear as a row of peaks. Use Auto Add of Alt+A to put reading lines where the intensity channel crosses above 0. Then you can move through them in order with Ctrl+→.

For data that was recorded only during shaking (event records), the [event list](01_user_guide.md#event-list) makes a table of the date/time, maximum value and reference intensity of each record. The records of Matsushiro (`HH1` of `IU.MAJO.00`), which include the earthquake off eastern Hokkaido on December 18, 2026 (M7.1), give the following table. The second row is that earthquake. "Length of missing data" and "Minimum length" were both set to 100 points.

| Start date/time | Length [s] | Peak amplitude | JMA intensity |
|---|---:|---:|---:|
| 2026/12/18 12:39:54 | 313.9 | 1.37778e-006 | -3.0 |
| 2026/12/18 12:55:20 | 794.21 | 0.000396035 | -1.4 |
| 2026/12/18 14:30:18 | 310.06 | 3.56291e-006 | -3.0 |

### Notes on the calculation

- The JMA seismic intensity is a reference value calculated from this record. It is not an announcement of the Japan Meteorological Agency. A 20 Hz record lacks high-frequency shaking.
- The displacement excludes components with periods longer than 100 seconds. The amount by which the ground moved and did not come back (permanent displacement) cannot be found.
- The frequency response of the seismometer is not corrected. The values are corrected only by the sensitivity.

### When it does not work

| Symptom | What to check |
|---|---|
| The command ends with 404 | There is no record for the conditions. Check the station, channel and time |
| The values are still counts after opening | Is the station table (`earthscope_channels.tsv`) in the same folder? |
| The stations are not arranged by distance | Is there a hypocenter table? If you set the axes before, arrange them with "By Distance" in Alt+S |
| There is no acceleration or intensity | Did you put the `MSEED.cfg` of step 2 in the same folder? Did you open the file again after that? |

## 3. Try other waveforms

### Download an earthquake you choose

Open [../sample/ESDownload.html](../sample/ESDownload.html) (the page is in Japanese) in Edge or Chrome. You can choose an earthquake and stations from lists and download the data. An internet connection is required.

1. In "地震を選ぶ" (Select an earthquake), set the source (気象庁, which is the Japan Meteorological Agency, or USGS), period and M, search, and click an earthquake in the list.
2. In "観測点を選ぶ" (Select stations), narrow the list by distance, azimuth, type, frequency and so on, and select the stations to use. You can also select points on the map.
3. In "取得する" (Download), set the time before and after, and press "取得して保存" (Download and save). You get one `.mseed` file. Stations with no data are shown after it finishes.

The list shows registered stations. You do not know whether they have records until you download. If you select "なければ同じ地点の別の記録" (If missing, another record at the same site), another record that meets the conditions of step 2 is downloaded instead. To get 100 Hz records, set "優先" (Priority) to "高い周波数" (Higher frequency).

To convert to physical quantities and arrange by distance, put the 3 tables below in the same folder. The application searches for the hypocenter in the USGS table. For an earthquake that you chose from the JMA list and that is not in the table, write its position in `[EVENT]` of `MSEED.cfg`.

To download with URLs, change the conditions in the waveform URL.

| Condition | Content | Example |
|---|---|---|
| `net` | Network | `JP,PS,IU` |
| `sta` | Station. `*` can be used | `MAJO,TSK` |
| `cha` | Channel. `BH*` is a velocity sensor at 20–40 Hz, `HH*` at 100 Hz | `BH*` |
| `starttime`, `endtime` | Period (UTC). Start a few minutes before the earthquake | `2011-03-11T05:40:00` |

If you ask for too much at once, the request is refused or takes a long time. Split the stations or the period.

Download the tables again with the networks you use added to `net`. You can also use the tables of all networks. They are large, but reading does not become much slower. If you put them in the `plugins` folder, they are used for the waveforms in any folder.

```
curl.exe -fSL --compressed -o earthscope_channels.tsv "https://service.earthscope.org/fdsnws/station/1/query?level=channel&format=text"
curl.exe -fSL --compressed -o earthscope_stations.tsv "https://service.earthscope.org/fdsnws/station/1/query?level=station&format=text"
```

The channel table is about 160MB and the station table about 15MB. The separator may be `|` or a tab.

Download the hypocenter table again before you look at a new earthquake. One request is limited to 20,000 records. For small earthquakes, lower `minmagnitude` and narrow the period with `starttime` and `endtime`. The hypocenter used is the largest earthquake from 60 minutes before the start of the data to its end. To use a different earthquake, write the latitude and longitude in `[EVENT]` of `MSEED.cfg` ([Import settings](05_import_settings.md#station-table-and-hypocenter)).

### View the strong-motion data of the JMA

The Japan Meteorological Agency (JMA) publishes the records of strong-motion seismometers, as CSV files for each station, for earthquakes with large seismic intensity (about 50 since April 1997). Download them with [../sample/JMADownload.html](../sample/JMADownload.html) (the page is in Japanese). Put each earthquake into one TMD file, and view it in the seismic waveform view.

**You must not give the downloaded data to third parties.** This also applies to the TMD files made from it. When you publish results, name the JMA and the local governments and other bodies that provided the records. For details, read the notes on the JMA page for each earthquake.

1. Make an empty folder and put `JMADownload.html` and `TMD変換.bat` (the name means "convert to TMD") from `docs/sample` in it.
2. Open `JMADownload.html` in Edge or Chrome. Press "保存先を選ぶ" (Choose the destination) and select that folder.
3. Press "リスト取得" (Get the list). The list of earthquakes appears and is saved in `jma_list.json` in the same folder.
4. Select earthquakes and press "データ取得" (Download data). If you stop partway, the next download continues from there.
5. Double-click `TMD変換.bat`. The downloaded earthquakes are converted to TMD one by one. Each TMD is opened again and checked, and then the original CSV files are deleted.
6. Go back to the page. The state becomes "取得済" (Downloaded). Open the `.tmd` file and select "View → Seismic waveform". To line up all stations, press Ctrl+K.

- `TMD変換.bat` looks for `MuFTDR2.exe` in the same folder, in the folder two levels up, and in `bin_win` near there. If it is not found, open the `.bat` in Notepad and write the location in the line `set "MUFTDR2="`.
- An earthquake with missing CSV files or unreadable CSV files is not converted, and its CSV files are kept.
- A CSV in the folder that is not in the list of `earthquake.txt` is neither converted nor deleted.
- CSV files that are not on the JMA site are left out and the process goes on. The bottom of the screen shows which ones were left out.
- If you delete a `.tmd` file, it returns to "未取得" (Not downloaded) and you can download it again.
- The start of the record differs for each station. The records are lined up by time, and places with no record become missing.
- In addition to acceleration, velocity, displacement, vector sum acceleration and reference JMA seismic intensity are calculated. To calculate fewer items, use [JMA.cfg](05_import_settings.md#4-jma-strong-motion-data-of-the-japan-meteorological-agency).

### Data to try speed and mixed frequencies

You can also download from the URLs below by opening them in a browser.

| | Earthquake | Range | Size | Content |
|---|---|---|---|---|
| A | December 18, 2026, off eastern Hokkaido (M7.1) | 2 hours 10 minutes | 18MB | 21 channels, 100Hz. Try this first |
| B | Same earthquake | 3 days | 584MB | 21 channels, 100Hz, 25.92 million rows. For trying the speed |
| C | March 11, 2011, off Tohoku (M9.0) | 24 hours | 95MB | 15 channels, mixed 20Hz and 40Hz |

A:

```
https://service.earthscope.org/fdsnws/dataselect/1/query?net=IU,CI&sta=MAJO,PASC,USC,LRL,MWC&cha=HH*&starttime=2026-12-18T12:50:00&endtime=2026-12-18T15:00:00&nodata=404
```

B (it is best to have 4GB or more of free memory):

```
https://service.earthscope.org/fdsnws/dataselect/1/query?net=IU,CI&sta=MAJO,PASC,USC,LRL,MWC&cha=HH*&starttime=2026-12-18T12:00:00&endtime=2026-12-21T12:00:00&nodata=404
```

C:

```
https://service.earthscope.org/fdsnws/dataselect/1/query?net=IU,CI&sta=MAJO,PASC,LRL&cha=BH*&starttime=2011-03-11T05:40:00&endtime=2011-03-12T05:40:00&nodata=404
```

Among the stations, `IU.MAJO` is Matsushiro in Nagano Prefecture, and those starting with `CI` are in California. The sizes are those at the time of download on December 29, 2026.

#### Steps

The figures below were made by opening the files without the station tables.

1. Open the downloaded file (`*.mseed`) with "File → Open".
2. Press Ctrl+G to show the graph.
3. Press Alt+S to open "Graph setup", select a setup from the `docs/sample` folder with "Load setup", and press OK. Use `eq_2026_hokkaido.cfg` for A and B, and `eq_2011_tohoku.cfg` for C.
4. For B, then select "Show Whole Range" (the range of the setup is made for A).
5. Shift+drag to zoom in. Use "Previous View" to go back.

The colors are blue and green for the two horizontal directions and red for up-down. The values are still the recorder values (counts), so you cannot compare the size of the shaking between stations. If you download the `net=IU,CI` tables and put them in the same folder, the values become m/s and site names are attached. In that case, fit the vertical axis again with "Autoscale".

#### A: Waves cross the Pacific

![Earthquake off eastern Hokkaido](../img/eq_2026_hokkaido.png)

- The earthquake occurred at 21:54:45 (Japan time). It reaches Matsushiro, in the top 2 rows, about 2 minutes later.
- The first wave (P wave) reaches California, in the bottom 5 rows, almost at the same time at all stations, about 9 minutes after Matsushiro. About 9 minutes after that comes the S wave, followed by surface waves with long periods.
- The lines of Matsushiro are broken because the 100 Hz records are made only when shaking is detected.

#### B: See about 400 million points at once

- Short spikes do not disappear, from the whole-range view down to a width of a few seconds.
- You can also find other shaking that occurred during the 3 days.

#### C: Main shock and aftershocks

![The Tohoku earthquake](../img/eq_2011_tohoku.png)

- The left end is the main shock. At Matsushiro (top 2 rows), spikes of aftershocks continue after it.
- Row 2 (`IU.MAJO.10`) has no record for about 9 hours after the main shock.
- `00` of Matsushiro is 20 Hz and the others are 40 Hz. Channels with different frequencies are held with their original points ([chapter 11 of the user guide](01_user_guide.md#11-channels-with-different-sampling-rates)).

#### Take out surface waves with a filter

Apply FFT (band-pass) with 0.02 Hz and 0.1 Hz to `CI.PASC.00.HHZ` of A. Only the slow shaking with periods of 10 to 50 seconds remains. See [Filtering](03_filtering.md) for the operation.

## 4. Speed guide

Measured on a Ryzen 9 7940HS (8 cores), Windows 11, with a 1920×1000 graph showing all 21 channels (15 for C). These are processing times of the C++ version and do not include transfer to the screen. Reading times are for files in the OS cache.

| | A | B | C |
|---|---|---|---|
| Reading | 0.04 s | 1.3 s | 0.15 s |
| Memory of data | 49MB | 1.6GB | 187MB |
| Drawing the whole range | 0.06 s | 0.15 s | 0.07 s |
| Drawing at 1/10 zoom | 0.07 s | 0.06 s | 0.05 s |
| Autoscale of the vertical axis | 0.004 s | 0.08 s | 0.01 s |
| Band-pass filter (1 channel) | 0.08 s | 3.9 s | 0.36 s |
| Saving as TMD (BLOSC2) | 0.07 s, 13MB | 0.6 s, 433MB | 0.3 s, 62MB |

In A and B, channels with long breaks in the record leave out the missing sections ([chapter 11 of the user guide](01_user_guide.md#long-gaps-of-missing-data)). Without leaving them out, the data would be 66MB for A and 2.2GB for B. The times for drawing, autoscale, filter and saving were measured with a version before the leaving out was added. The calculation for drawing the whole range is faster with leaving out for B.

The Tohoku waveforms of chapter 1 (12 stations, 36 channels, about 62 million points):

| | Without calculation | With calculation |
|---|---|---|
| Reading | 0.2 s | 1.7 s |
| Number of channels | 36 | 132 |
| Memory of data | 237MB | 870MB |

The time with calculation includes calculating all of the acceleration, displacement, vector sum acceleration and seismic intensity for 24 hours at 12 stations.

## 5. Data sources

- Waveforms: the NSF NGF data archive operated by the EarthScope Consortium (NSF award 2435260)
- Networks: JP (Japan Meteorological Agency Seismic Network), PS (Pacific21), IU (Global Seismograph Network, [doi:10.7914/SN/IU](https://doi.org/10.7914/SN/IU)), CI (Southern California Seismic Network, [doi:10.7914/SN/CI](https://doi.org/10.7914/SN/CI))
- Station specifications: the FDSN station service of EarthScope
- Hypocenter position, origin time and magnitude: USGS

When you use the downloaded waveforms, or figures made from them, in a presentation, follow [EarthScope's citation guide](https://www.earthscope.org/how-to-cite/).
