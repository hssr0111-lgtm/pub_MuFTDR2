;Sample. Accumulates 600 seconds from the position of the reading line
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
