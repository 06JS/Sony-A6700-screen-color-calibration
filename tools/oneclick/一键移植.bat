@echo off
chcp 65001 >nul
setlocal
cd /d "%~dp0"
title Sony A6700 屏幕校色 一键移植

set "PYEXE=%~dp0runtime\python\python.exe"
if not exist "%PYEXE%" if defined PILOT_RUNTIME set "PYEXE=%PILOT_RUNTIME%\python\python.exe"
if not exist "%PYEXE%" (
  echo [错误] 找不到 Pilot runtime。
  echo   请把 PilotManager 的 runtime 文件夹复制到本目录并命名 runtime，
  echo   或设置环境变量 PILOT_RUNTIME 指向 ...\PilotManager\runtime
  pause
  exit /b 1
)
if not exist "%~dp0runtime\pilot\tools\pilot.py" if not defined PILOT_RUNTIME (
  echo [错误] 本目录 runtime\pilot\tools\pilot.py 缺失。
  pause
  exit /b 1
)
set PYTHONUTF8=1
set PYTHONIOENCODING=utf-8
"%PYEXE%" "%~dp0助手.py" %*

echo.
pause
endlocal
