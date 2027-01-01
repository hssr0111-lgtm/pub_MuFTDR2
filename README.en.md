# MuFTDR2

[日本語](README.md)

An application for viewing time-series data from measuring instruments and sensors in graphs and tables, and analyzing it with calculations, filters and statistics. It runs on Windows and Linux.

![Graph](docs/en/img/graph.png)

## What you can do

- **Read**: delimited text (such as CSV), miniSEED 2 seismic waveforms, strong-motion data of the Japan Meteorological Agency, NetCDF, and the original TMD format. Reading is done by plugins, which you can add to the `plugins` folder.
- **View**: graphs of up to 60 series, 2 graphs, and tables of values. Spikes always remain, even when points are thinned out for drawing.
- **Make figures for papers**: set the paper, axes, fonts and line widths, draw the figure, and output it as SVG, a copied picture or a printout ([example below](#example-make-a-figure-for-a-paper)).
- **Study frequencies**: find the frequencies of noise and vibration with the spectrum, and separate them with low-pass, high-pass and band-pass filters ([example below](#example-study-frequencies-and-apply-a-filter)).
- **Analyze**: formulas, moving average, median, statistics, multi-section analysis, accumulation, 2D frequency.
- **Study seismic waveforms**: convert to physical quantities with station tables, arrange from near to far from the hypocenter, and calculate acceleration, displacement and reference seismic intensity. Line up many stations in up to 4 columns, overlay the estimated P and S wave arrivals, and see how the shaking travels ([example below](#example-study-seismic-waveforms)).
- **Save**: TMD (with compression), text, SVG, copying of pictures and values, and printing.

## Example: study seismic waveforms

This is the public waveform data of the 2011 Tohoku earthquake (12 stations, 24 hours, about 62 million points) opened in the application. **Just by opening the file, the following is done automatically.**

- Site names are attached from the station table, and the recorded values are converted to m/s.
- The target earthquake is found in the hypocenter table, and the epicentral distances are calculated.
- The stations are arranged from top to bottom, in order of distance from the hypocenter. You can see the shaking travel far away, from Tsukuba to Syowa Station in Antarctica.
- Clipping of seismometers is found and shown in the legend.

![Waveforms of 12 stations in order of distance from the hypocenter](docs/img/eq_2011_distance.png)

Acceleration, displacement, the vector sum acceleration of 3 components and a reference seismic intensity are also calculated from the velocity records. Below are the records of Chichijima. From the top: velocity, acceleration, displacement, vector sum acceleration and seismic intensity.

![Velocity, acceleration, displacement, vector sum acceleration and seismic intensity at Chichijima](docs/img/eq_2011_calc.png)

Even when everything is calculated for 24 hours at 12 stations, opening takes about 1.7 seconds (about 0.2 seconds without calculation, on a Ryzen 9 7940HS). The steps from downloading the data to displaying it are written with the commands in [Try it with seismic waveforms](docs/en/06_try_earthquake.md).

The JMA seismic intensity is a reference value calculated from this record. It is not an announcement of the Japan Meteorological Agency.

## Example: make a figure for a paper

The detailed graph is the screen for making figures for papers and reports. The figure below shows the Chichijima records above, drawn on A4 landscape paper.

![Figure of Chichijima in 5 rows drawn with the detailed graph](docs/en/img/ext_graph.png)

- You can set the paper (A4 or Letter, landscape or portrait), the position and height of the rows, the range and steps of the axes, the fonts, the line widths [mm] and the legend. You can save the setup to a file and reuse it.
- The numbers on the axes can be aligned at the decimal point, or written with exponents like 1.0×10⁻². The axis titles line up in a vertical line.
- In SVG, each line is saved as one shape and text is saved as text. You can change colors and text in drawing software.
- You can also make a figure with the reading line position set to 0 in the same way.

For how to use it, see [Detailed graph in the user guide](docs/en/01_user_guide.md#detailed-graph).

## Example: study frequencies and apply a filter

A spectrum shows how much of each frequency a waveform contains. Because it shows the frequency of the noise, you can decide which filter to apply and at how many Hz.

1. Show the range you want to study in the graph, and open the spectrum (Alt+P).
2. Read the frequencies of the components you want to keep and those you want to remove.
3. Enter the type and frequency in Filtering (Alt+F). The result becomes a new channel, and the original values do not change.
4. Open the spectrum again and overlay the original line to check the effect.

The figure below is the 2011 Tohoku earthquake recorded at a station in California, USA (Laurel Mtn). Blue is the original line. Most of the shaking of the earthquake has periods of about 20 to 100 seconds (0.01 to 0.05 Hz). The sharp peak at 3.8 Hz and the rise above 8 Hz are separate components. A 2 Hz low-pass filter (red) removes these two while keeping the shaking of the earthquake.

![Spectrum before and after the low-pass filter](docs/en/img/spectrum_filter.png)

| What you want to do | Filter |
|---|---|
| Remove fast shaking and noise | Low-pass |
| Remove slow drift | High-pass |
| Take out shaking of only a certain frequency | Band-pass |

The spectrum is calculated without the sections that have missing data. The figure can be saved as SVG, and the values can be copied and pasted into spreadsheet software. For how to use it, see [Spectrum](docs/en/01_user_guide.md#spectrum) and [Filtering](docs/en/03_filtering.md).

## How to use

Put the folder of the executables anywhere you like, and start `MuFTDR2.exe` (`MuFTDR2` on Linux). At first, you can try it with `docs/en/sample/sample.csv`.

You can try the speed with large data using public seismic waveforms. The whole of 3 days, 21 channels, about 400 million points is drawn in about 0.15 seconds ([Try it with seismic waveforms](docs/en/06_try_earthquake.md)).

| Document | Content |
|---|---|
| [User guide](docs/en/01_user_guide.md) | Installation, functions and operations |
| [Try it with seismic waveforms](docs/en/06_try_earthquake.md) | Downloading data and station tables, what to look at, speed guide |
| [Calculation](docs/en/02_calculation.md), [Filtering](docs/en/03_filtering.md), [Statistics](docs/en/04_statistics.md) | How to analyze |
| [Import settings](docs/en/05_import_settings.md) | Setup files for text, miniSEED, NetCDF and JMA strong-motion data |
| [Program structure](docs/07_code_overview.md) (in Japanese) | For developers: layers, data flow, build, tests |
| [Data structure and TMD compression](docs/08_data_structure.md) (in Japanese) | For developers: how values are held, structure of TMD files, example of reading in Python |
| [Guide for AI agents](docs/09_agent_guide.md) (in Japanese) | For developers: working rules and steps |

## Build

See [chapter 11 of the program structure](docs/07_code_overview.md#11-ビルド) (in Japanese) for what you need. Run in Git Bash.

```bash
make win-rel          # Windows. Output goes to bin_win/
make linux-rel        # Linux (built inside WSL). Output goes to bin_linux/
make test-win-rel     # build and test
make dist             # make bin_win and bin_linux for distribution, with licenses
```

A version with the calculation part written in Rust is [pub_MuFTDR2R](https://github.com/hssr0111-lgtm/pub_MuFTDR2R).

## Questions and suggestions

- Report bugs in Issues. Please write the version, OS, steps and the message shown.
- Post questions, requests and comments in Discussions.
- Pull requests are not accepted. If there is something you want fixed, tell us in Issues or Discussions. You are free to fork and modify within the terms of the license.

## License

[MIT](LICENSE). For third-party software used, see [THIRD_PARTY.txt](THIRD_PARTY.txt).
