@echo off
chcp 932 >nul
setlocal disabledelayedexpansion
rem このファイルがあるフォルダーの csv を、TMD に変換します。ダブルクリックで使います。
rem MuFTDR2.exe が自動で見つからないときは、次の行の = の後ろに場所を書きます。
rem 例: set "MUFTDR2=C:\MuFTDR2\MuFTDR2.exe"
set "MUFTDR2="

if not defined MUFTDR2 goto search
set "MUFTDR2=%MUFTDR2:"=%"
set "EXE=%MUFTDR2%"
if exist "%EXE%" goto run
echo 指定した場所に MuFTDR2.exe がありません。
echo 指定: "%EXE%"
goto help

:search
set "EXE=%~dp0MuFTDR2.exe"
if exist "%EXE%" goto run
set "EXE=%~dp0..\..\MuFTDR2.exe"
if exist "%EXE%" goto run
set "EXE=%~dp0..\..\bin_win\MuFTDR2.exe"
if exist "%EXE%" goto run
set "EXE=%~dp0..\..\..\bin_win\MuFTDR2.exe"
if exist "%EXE%" goto run
echo MuFTDR2.exe が見つかりません。

:help
echo.
echo このファイル TMD変換.bat をメモ帳で開き、次の行の = の後ろに
echo MuFTDR2.exe の場所を書いて、保存してください。
echo.
echo     set "MUFTDR2=C:\MuFTDR2\MuFTDR2.exe"
echo.
pause
exit /b 1

:run
rem 末尾の \ があると、閉じる引用符が引数の一部になるので、除く
set "ROOT=%~dp0"
set "ROOT=%ROOT:~0,-1%"
if "%ROOT:~-1%"==":" set "ROOT=%ROOT%\."
"%EXE%" "-convert=%ROOT%"
set "RC=%ERRORLEVEL%"
rem 0 は成功、1 は失敗あり。どちらも、結果は MuFTDR2 の画面に出る
if "%RC%"=="0" exit /b 0
if "%RC%"=="1" exit /b 1
echo MuFTDR2 が正しく終わりませんでした。終了コード %RC%
pause
exit /b %RC%
