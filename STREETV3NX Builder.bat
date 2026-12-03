@echo off
rem SPDX-License-Identifier: GPL-3.0-only
rem STREETV3NX Builder: double-click to set up the tools, build STREETV3NX.nro from
rem your own NBA Street V3 (NTSC Xbox) game and copy it to the SD card (docs/windows-guide.md).
start "" powershell.exe -NoProfile -ExecutionPolicy Bypass -WindowStyle Hidden -File "%~dp0tools\windows\builder.ps1"
