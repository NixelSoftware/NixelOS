@echo off
setlocal
cd /d "%~dp0"

set "ADB=C:\Users\Ava DuPont\AppData\Local\Android\Sdk\platform-tools\adb.exe"
set "BOOT=/dev/block/platform/sprd-sdhci.3/by-name/KERNEL"
set "IMAGE=firmware\goyave\KERNEL-device.img"

if not exist "%IMAGE%" set "IMAGE=firmware\goyave\KERNEL.img"

if not exist "%IMAGE%" (
  echo Missing boot backup in firmware\goyave
  pause
  exit /b 1
)

"%ADB%" get-state >nul 2>&1
if errorlevel 1 (
  echo No device. Boot TWRP and enable ADB, then run this again.
  pause
  exit /b 1
)

echo Restoring %IMAGE% ...
"%ADB%" push "%IMAGE%" /tmp/KERNEL-stock.img
if errorlevel 1 goto fail
"%ADB%" shell "dd if=/tmp/KERNEL-stock.img of=%BOOT% bs=4096"
if errorlevel 1 goto fail
"%ADB%" shell sync

echo.
echo Restored. Reboot with: adb reboot
exit /b 0

:fail
echo.
echo Restore failed.
pause
exit /b 1
