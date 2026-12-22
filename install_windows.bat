@echo off
REM Copies the built plugin into the standard VST3 folder. Right-click -> Run as administrator.
setlocal
cd /d "%~dp0"
set SRC=build\T8ME_artefacts\Release\VST3\T8ME.vst3
set DST=%CommonProgramFiles%\VST3\T8ME.vst3

if not exist "%SRC%" (
    echo Plugin not built yet - run build_windows.bat first.
    exit /b 1
)
if exist "%DST%" rmdir /s /q "%DST%"
xcopy "%SRC%" "%DST%\" /e /i /y >nul || (
    echo Copy failed. Make sure you ran this as Administrator and FL Studio is closed.
    exit /b 1
)
echo Installed to %DST%
echo In FL Studio: Options ^> Manage plugins ^> Find plugins, then add "T8ME" to any mixer track.
