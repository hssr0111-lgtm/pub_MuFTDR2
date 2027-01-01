# Calculation (formulas)

This feature computes new values from the recorded values and adds them to the graph. For example, you can convert units, see the difference between two values, or accumulate a total. You write formulas much like in spreadsheet software. However, one formula applies to every time point.

| What you want to read | Section |
|---|---|
| Just try it | 1 |
| How to write formulas, and examples | 2, 3 |
| Available functions | 4 |
| It does not work | 6 |

## 1. How to use

### Make one

Convert the temperature (°C) of the sample to Fahrenheit (°F). First open `docs/en/sample/sample.csv`.

1. Select "Data → Calculation → Edit Calculation Setup".
2. Press "Add" under "Output data" to make a channel for the result. Set the tag name to `TEMP_F`, the name to "Temperature (Fahrenheit)", the unit to `degF`, the range to 0 and 120, and the decimals to 1.
3. Write this formula in "Time-series calculation".

   ```
   TEMP_F=TEMP*1.8+32
   ```

4. Press OK, then press Alt+C.
5. Press Ctrl+R to see the table. `TEMP_F` has been added. The first value is 68.1, converted from 20.06 °C.

The original `TEMP` does not change. You can use "Save" to store the setup in a `.fcf` file, and use it for other data.

![Calculation data setup](img/formula.png)

### Ready-to-use formulas

Replace `A` and `B` with the TAGs of your data.

| What you want to do | Time-series calculation |
|---|---|
| Convert a unit | `OUT=A*1000` |
| Difference of two values | `OUT=A-B` |
| Average of two values | `OUT=(A+B)/2` |
| Keep A only while B is 1 (0 otherwise) | `OUT=(B==1)*A` |
| Change values below 0 to 0 | `OUT=max(A,0)` |
| Round to one decimal place | `OUT=round(A,1)` |

Formulas that use the value of the previous time point (accumulation, difference, duration) are in [section 3](#3-examples).

### Setup items

| Item | Description |
|---|---|
| Calculation steps | The number of steps per calculation. Normally 1 (section 5) |
| Recalculate on OK | Calculates right after you press OK |
| Recalculate on load | Calculates automatically when you open a file. Same as "Recalculate on load" in the menu |
| Output data | The list of channels that receive the results |
| Pre-calculation | Formulas calculated only once at the start. Use it for constants and initial values |
| Time-series calculation | Formulas calculated from top to bottom at every step |
| Insert data | Inserts a channel TAG or the sampling rate variable at the cursor position |

Items of the output data:

| Item | Description | Limit |
|---|---|---|
| Tag name | The name you write on the left side of a formula. If it is the same as an existing channel, that channel is overwritten. A channel recorded as integers is changed to a channel that can hold decimals before writing | 31 bytes in Shift_JIS |
| Name | The name shown in graphs and tables | 63 bytes |
| Unit | | 15 bytes |
| Range | The initial range of the graph's vertical axis. It does not limit the results to this range | |
| Decimals | The number of decimal places to show. -1 means not specified | -1 to 10 |

A result channel holds decimal numbers (32-bit floating point, about 7 significant digits).

### Range to calculate

Normally the whole range is calculated. In the normal graph window, you can limit it to the displayed range with "Calculation → Calculate displayed range only".

## 2. How to write formulas

```
name=expression
```

- Write one formula per line.
- On the right side, use channel TAGs directly as variables. Each one gives the value at the current step.
- If the left side is a tag name of the output data, the value is written to the result channel. Any other name becomes a variable.
- **The value of a variable remains for the next step.** This lets you calculate with the previous value (accumulation, lag, difference).
- Upper and lower case are distinguished.

### Characters and numbers you can use

| Kind | Rule | Example |
|---|---|---|
| Name | Starts with a letter, followed by letters, digits, `_` or `.`. Japanese characters cannot be used | `TEMP`, `tmp_1` |
| Number | An integer or a decimal. An exponent can be added only to a number with a decimal point | `12`, `0.5`, `.5`, `1.0E-3` |
| Numbers you cannot use | | `1E-3` (write `1.0E-3`), `1.`, `0x10` |

### Operators

Listed from the highest precedence. Operators on the same row are calculated from left to right.

| Operator | Description |
|---|---|
| `( )` | Parentheses |
| `-x` | Sign |
| `^` | Power |
| `*` `/` `%` | Multiplication, division, remainder |
| `+` `-` | Addition, subtraction |
| `<` `>` `<=` `>=` `==` `!=` | Comparison. 1 if true, 0 if false |

Differences from ordinary mathematics and spreadsheets:

| Expression | Result | Reason |
|---|---|---|
| `-2^2` | 4 | The sign comes first. Write `-(2^2)` to get -4 |
| `2^3^2` | 64 | Calculated from left to right |
| `+5` | Syntax error | A plus sign cannot be written |

There is no `&&`, `||` or `!`. Write "and" of conditions as a multiplication.

### Change a value by a condition

Use the fact that a comparison gives 1 or 0.

```
OUT=(TEMP>25)*100+(TEMP<20)*50
```

The result is 100 if TEMP is above 25, 50 if it is below 20, and 0 in between.

To keep TEMP only while running (RUN is 1), and 0 otherwise:

```
OUT=(RUN==1)*TEMP
```

### Comments

A comment runs from `//` to the end of the line.

It is better not to use `/* */`. If there is a formula on the same line, the formula may disappear or be only partly kept.

### Predefined variables

| Variable | Description |
|---|---|
| `Sys_SmpRateHz` | Sampling rate [Hz]. If the calculation step is N, it is 1/N of that |

The number of seconds of one step is `1/Sys_SmpRateHz`.

## 3. Examples

These are the contents of `sample/sample.fcf`.

Pre-calculation:

```
K=0.02
tmp_t=20
tmp_sum=0
```

Time-series calculation:

```
ES=CalcSatPressure(TEMP)
AH=216.7*ES*HUMI/100/(TEMP+273.15)
tmp_t=tmp_t+(TEMP-tmp_t)*K
TEMP_LAG=tmp_t
tmp_sum=tmp_sum+(RUN>0.5)*FLOW/60/Sys_SmpRateHz
FLOW_SUM=tmp_sum
```

| Output | Calculation |
|---|---|
| `ES` | Saturated vapor pressure from the temperature |
| `AH` | Water vapor [g] in 1 m³ of air, from the temperature and relative humidity. It can use `ES`, which was calculated first |
| `TEMP_LAG` | First-order lag average. The smaller `K` is, the smoother and more delayed it is |
| `FLOW_SUM` | Accumulation [L] of the flow rate [L/min] while running |

Common patterns:

| What you want to do | Pre-calculation | Time-series calculation |
|---|---|---|
| Difference from the previous step (per second) | `p=0` | `OUT=(X-p)*Sys_SmpRateHz`, then `p=X` on the next line |
| Time for which a condition has continued [s] | `t=0` | `t=(t+1/Sys_SmpRateHz)*(X>10)`, then `OUT=t` on the next line |
| Maximum value so far | `m=-1000000` | `m=max(m,X)`, then `OUT=m` on the next line |
| Calibration table with line segments | | `OUT=LinerTable(3, 0,0, 10,100, 20,300, 0,1000, X)` |

In the difference example, only the first step gives a large value because there is no previous value.

### Notes on formulas that use the previous value

The formulas of the time-series calculation are run one extra time before the first step, as preparation. At that time, all channel values are regarded as 0.

- A counter `n=n+1` ends up one larger. Set its initial value to -1.
- `TEMP_LAG` in the sample starts at 19.6, because after the initial value 20 it is calculated once with a temperature of 0.
- An accumulation that keeps adding values is not affected, because it only adds 0.

### When data are missing

The result of a calculation that uses a missing point is missing.

- In a formula that uses the previous value, such as `S=S+X`, a single missing value makes **everything after it missing**. If you write `S=S+valid(X,0)`, 0 is added at missing points.
- The result of a comparison is never missing. If one side is missing, `<` `<=` `==` give 1, and `>` `>=` `!=` give 0. For example, `(X<20)*50` gives 50 at a missing point. To get 0, replace the missing value with one that does not meet the condition, as in `(valid(X,20)<20)*50`.
- `min` and `max` do not necessarily give a missing result when an argument is missing. Write the maximum so far as `m=max(m,valid(X,m))`.
- A missing value cannot be written to an existing integer-type channel that is not in the output data (it becomes 0). Write results to channels of the output data.
- When the calculation step is 2 or more, only the points in the section that are not missing are used.

## 4. Functions

Many functions give 0 when there are too few arguments. Upper and lower case of names are distinguished.

### Math

| Function | Description |
|---|---|
| `abs(x)` | Absolute value |
| `sqrt(x)` | Square root |
| `exp(x)` | Exponential function |
| `log(x)` | **Natural logarithm**. At 0 it gives a very large value (1.8E+308) |
| `log10(x)` | Common logarithm. 0 is handled the same way |
| `pow(x,y)` | x to the power of y. Same as `x^y` |
| `mod(x,y)` | Remainder of x divided by y. The sign is that of x (`mod(-7,3)` is -1) |
| `floor(x)` | Largest integer not greater than x (`floor(-1.5)` is -2) |
| `ceil(x)` | Smallest integer not less than x |
| `round(x,n)` | Rounds to n decimal places. To get an integer, use `round(x,0)`. **If you omit the number of places, the result is 0** |

### Trigonometric functions

The angle unit is **degrees** at first.

| Function | Description |
|---|---|
| `sin(x)` `cos(x)` `tan(x)` | Trigonometric functions |
| `asin(x)` `acos(x)` `atan(x)` | Inverse trigonometric functions. The result is in the current angle unit |
| `sinh(x)` `cosh(x)` | Hyperbolic functions. **The angle unit also applies to the argument**. To calculate with the plain number, call `UseRad()` first |
| `UseDeg()` `UseRad()` | Sets the angle unit to degrees or radians. Write it in the pre-calculation. `()` is required |

### Several values

| Function | Description |
|---|---|
| `sum(a,b,…)` | Sum |
| `avg(a,b,…)` | Average |
| `stdev(a,b,…)` | Standard deviation (divided by n-1) |
| `min(a,b,…)` `max(a,b,…)` | Minimum, maximum |
| `valid(x,y)` | x if x is not missing, y if it is |

These functions combine several channels at the same step. For an average or maximum over time, use the calculation step in section 5, [statistics](04_statistics.md) or [filtering](03_filtering.md).

### Table interpolation

`LinerTable(n, x1,y1, x2,y2, …, xn,yn, lower limit, upper limit, x)`

Finds the value for x from a table of n points connected by straight lines. Outside the ends, the end lines are extended. The result is limited by the lower and upper limits.

Example: `LinerTable(3, 0,0, 10,100, 20,300, 0,1000, 15)` gives 200.

### Humidity

| Function | Arguments | Result |
|---|---|---|
| `CalcSatPressure(T)` | Temperature [℃] | Saturated vapor pressure [hPa] (Sonntag's formula) |
| `CalcHumidity(Td,Tw,P)` | Dry-bulb temperature [℃], wet-bulb temperature [℃], atmospheric pressure [hPa] | Relative humidity [%] |
| `CalcAbsHumidity(Td,Tw,P)` | Same | Absolute humidity. Water vapor per 1 kg of dry air [g/kg] |

Example: `CalcHumidity(25,20,1013.25)` gives 65.9, and `CalcAbsHumidity(25,20,1013.25)` gives 13.0.

### Fuel and exhaust gas

| Function | Arguments | Result |
|---|---|---|
| `CalcFuelHbarC(C,H,O)` | Mass fractions of the fuel components | H/C atomic ratio |
| `CalcFuelObarC(C,H,O)` | Same | O/C atomic ratio |
| `CalcStandardAF(C,H,O)` | Same | Stoichiometric air-fuel ratio. `CalcStandardAF(86,14,0)` gives 14.67 |
| `CalcLambda(K,r,HC,OC,CO2,CO,THC)` | K (equilibrium constant of the water-gas reaction, for example 3.5), r (coefficient applied to the THC term), H/C and O/C of the fuel, CO2 [%], CO [%], THC [ppm] | Excess air ratio |
| `CalcLambdaO2(O2ex,O2air)` | O2 concentrations of the exhaust gas and the air | Excess air ratio. O2air/(O2air-O2ex) |
| `CalcEGR(Cex,Cin,Cair)` | Concentrations of the exhaust gas, the intake and the air | EGR rate [%]. (Cin-Cair)/(Cex-Cair)×100 |
| `CalcEGR2(Cex,Cin,Cair)` | Same | EGR rate [%]. (Cin-Cair)/(Cex-Cin)×100 |
| `CalcFlowMass(Cgas,Cair,DAF,Q,D,u)` | Exhaust concentration, air concentration, coefficient applied to the air concentration, flow rate [m³/min], density [g/L], concentration unit u (1: ppm, 2: ppb, other: %) | Emission mass [g/s]. (Cgas-Cair×DAF)×density×flow rate |
| `CalcDF(a0,a1,a2)` | Formula below | Dilution factor |
| `CalcVIS(T1,V1,T2,V2,T)` | Two temperatures [℃] and kinematic viscosities [mm²/s], and the temperature you want [℃] | Kinematic viscosity [mm²/s] (JIS K 2283) |

`CalcEGR` and `CalcEGR2` give 0 when the exhaust concentration is not greater than the other two.

Formula of `CalcDF` (judging from the formula, the concentration unit of a1 seems to be %, and that of a0 and a2 ppm. Compare with your own calculation before you use it):

```
W  = 1 - a2 × 1.9 / 10000 / 200
DF = (W × a1 × 10000 - a0) / (W × a2 - a0)
```

### Linear regression of stored data

Stores values and finds the slope or intercept of a straight line. There are 100 storage slots, numbered 0 to 99.

| Function | Description |
|---|---|
| `InitStoreFuc()` | Clears all slots |
| `StoreData(n,x,c)` | If c is greater than 0.5, adds x to slot n. Otherwise, **clears slot n** |
| `CalcSlopeStoreData(ny,nx,m)` | Slope of the line with slot ny as Y and slot nx as X. 0 if there are fewer than m points |
| `CalcInterceptStoreData(ny,nx,m)` | Intercept of the same line |
| `CountRegressStoreData(ny,nx,m)` | Number of usable points |

Example: find the slope of Y against X, using only the data taken while running.

Pre-calculation: `InitStoreFuc()`

```
a=StoreData(0,X,RUN)
b=StoreData(1,Y,RUN)
SLOPE=CalcSlopeStoreData(1,0,10)
```

- The stored values remain after the calculation ends. Be sure to call `InitStoreFuc()` in the pre-calculation.
- Because of the extra run for preparation (the same reason as in [section 3](#notes-on-formulas-that-use-the-previous-value)), a constant condition of 1 adds one extra point with the value 0. If you set the condition with a channel as in the example, it is 0 during preparation, so nothing is added.

## 5. Calculation over sections with the calculation step

If you set the calculation step to N (2 or more), N steps form one section, and the calculation runs only once per section. The result is stored with the same value in all steps of the section.

| Notation | Value |
|---|---|
| `TAG` | Average of the section |
| `TAG.AVG` | Average of the section |
| `TAG.MIN` `TAG.MAX` | Minimum, maximum of the section |
| `TAG.SUM` | Sum of the section |

Example: for data with a 1-second period, set the calculation step to 60. Then `OUT=TEMP.MAX-TEMP.MIN` is the width of the variation in each minute.

When the calculation step is 1, `TAG.MIN` and the others have the same value as `TAG`.

## 6. When it does not work

If you see "The calculation failed", check the following.

| Cause | How to fix |
|---|---|
| Spelling or upper/lower case of a TAG | Enter it with "Insert data" |
| A TAG contains Japanese characters or symbols, or starts with a digit | Change the TAG to letters and digits in "Channel information" in the Information window |
| A variable has no initial value | Write, for example, `tmp=0` in the pre-calculation |
| A number such as `1E-3` | Write `1.0E-3` |
| `;` at the end of a line | Remove it |

If a formula is wrong, the error and the formula are shown below the message (for example, `Undefined variable: OUT=TEMPX*2`). If you cancel the calculation, no message appears, and the status bar shows "The calculation was canceled".

Even when the calculation fails, the channels of the output data may be added (their values are 0). Fix the formula and calculate again to overwrite them.

When the result values are strange:

| Symptom | Cause |
|---|---|
| Always 0 | Too few arguments. `round(x)` has no number of places |
| Values continue from the previous run | The `StoreData` slots are not cleared |
| Decimals disappear | The result was written to an existing integer-type channel. Write to another TAG |
| Everything becomes "missing" partway | A missing value entered a formula that uses the previous value. Use [`valid`](#when-data-are-missing) |
| Infinity or "missing" | Division by 0. `(X>0)*Y/X` does not prevent it (the division by 0 is still calculated). Write it like `Y/max(X,0.001)` |

## 7. When channels have different sampling rates

- The calculation runs at the highest sampling rate among the channels used in the formulas. The result is a channel of that rate.
- For a channel with a lower rate, the value of the latest point before that time is used.
- `Sys_SmpRateHz` is the sampling rate of the calculation.
- Writing a result to a channel with a different rate requires aligning everything to the highest rate. The app shows the size and asks you to confirm.

## 8. .fcf file format

A Shift_JIS text file. The lines of the output data are separated by tabs.

```
[Calc Config]
Step=1

[Output Data]
TagName	Name	Unit	RangeLowerLimit	RangeUpperLimit	Decimals

[Pre Formula]
Pre-calculation formulas

[Formula]
Time-series calculation formulas
```

If you write it by hand, end the last line with a line break too.
