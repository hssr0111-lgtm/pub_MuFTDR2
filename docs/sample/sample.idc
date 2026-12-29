;見本。読み取り線の位置から600秒を積算する
[Integrate Data]
Version=1
;名称	TAG	単位	小数点	閾値条件	最小値	最大値	積分後の式
InfoCH1=使用量	FLOW	L	1	1	0	0	VAL/Sys_SmpRateHz/60
InfoCH2=運転時間	RUN	min	2	0	0	0	VAL/Sys_SmpRateHz/60

[Range Setting]
Position Unit=3
Select Delay Count=0
Duration Data Count=600
Integrate Step=1
Display Trend Step=1

[Multi Part Setting]
Count=0

[Step Integration]
Step1=停止
Step2=運転

StartPos0=0	0
StartPos1=120	1
StartPos2=480	0
