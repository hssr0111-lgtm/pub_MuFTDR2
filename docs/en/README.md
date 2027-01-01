# MuFTDR2 documentation

MuFTDR2 is an application for viewing time-series data from measuring instruments and sensors in graphs and tables, and analyzing it with calculations, filters and statistics. It runs on Windows and Linux.

This documentation describes version 0.5.0.

### For users

If you are new, start with chapter 3 of 01. If you already know what you want to do, you need only that document.

| Document | Content |
|---|---|
| [01 User guide](01_user_guide.md) | Starting, graph operations, reading lines, editing, saving. Troubleshooting and list of keys |
| [02 Calculation](02_calculation.md) | Making new channels with formulas. Examples and list of functions |
| [03 Filtering](03_filtering.md) | Reducing noise and taking out the changes you want to see |
| [04 Statistics, accumulation, 2D frequency](04_statistics.md) | Finding the average, minimum, maximum and total for each section |
| [05 Import settings](05_import_settings.md) | All items of the setup files for CSV, miniSEED and NetCDF |
| [06 Try it with seismic waveforms](06_try_earthquake.md) | Downloading public seismic waveforms and viewing them |

### For developers

The documents 07 to 09 are available only in Japanese.

| Document | Content |
|---|---|
| [07 Program structure](../07_code_overview.md) (in Japanese) | Layers, data flow, entry points of each function, build, tests |
| [08 Data structure and TMD compression](../08_data_structure.md) (in Japanese) | How values are held in memory, structure of TMD files, compression steps, examples of reading |
| [09 Guide for AI agents](../09_agent_guide.md) (in Japanese) | Working rules, things that must not be changed, steps for changes |

### Samples

[sample/](sample) and [../sample/](../sample) have the sample data and settings used in the explanations.

| File | Content |
|---|---|
| `sample.csv` | 30 minutes of temperature, humidity, flow rate and running state at 1-second intervals (synthetic data) |
| `MF_TXT.cfg` | Setup to read `sample.csv` |
| `sample.cfg` | Graph setup |
| `eq_2026_hokkaido.cfg`, `eq_2011_tohoku.cfg`, `eq_2011_tohoku_calc.cfg` | Graph setups for seismic waveforms ([06](06_try_earthquake.md)) |
| `MSEED.cfg` | Setup to calculate acceleration, displacement and seismic intensity when reading seismic waveforms. Put it in the same folder as the waveforms ([06](06_try_earthquake.md)) |
| `sample.fcf` | Calculation setup |
| `sample.mcc` | Multi-section analysis conditions |
| `sample.idc` | Accumulation conditions |
| `ESDownload.html` | Page to choose earthquakes and stations and download EarthScope waveforms; the page is in Japanese ([how to use](06_try_earthquake.md#download-an-earthquake-you-choose)) |
| `JMADownload.html`, `TMD変換.bat` | Page to download the strong-motion data of the Japan Meteorological Agency (in Japanese), and the tool that converts it to TMD ([how to use](06_try_earthquake.md#view-the-strong-motion-data-of-the-jma)) |
