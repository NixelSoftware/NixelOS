@echo off
setlocal
cd /d "%~dp0"

set "ADB=C:\Users\Ava DuPont\AppData\Local\Android\Sdk\platform-tools\adb.exe"
set "BOOT=/dev/block/platform/sprd-sdhci.3/by-name/KERNEL"
set "IMAGE=build\arm-goyave\KERNEL-nixel.img"

if not exist "%IMAGE%" (
  echo Missing %IMAGE%
  echo Run: make ARCH=arm BOARD=goyave goyave-bootimg
  pause
  exit /b 1
)

"%ADB%" get-state >nul 2>&1
if errorlevel 1 (
  echo No device. Boot TWRP and enable ADB, then run this again.
  pause
  exit /b 1
)

if not exist firmware\goyave\KERNEL-device.img (
  echo Backing up the current boot partition...
  "%ADB%" shell "dd if=%BOOT% of=/sdcard/goyave-device-KERNEL.img bs=4096"
  if errorlevel 1 goto fail
  "%ADB%" pull /sdcard/goyave-device-KERNEL.img firmware\goyave\KERNEL-device.img
  if errorlevel 1 goto fail
) else (
  echo Using existing backup firmware\goyave\KERNEL-device.img
)

echo Writing NixelOS to the boot partition...
"%ADB%" push "%IMAGE%" /tmp/KERNEL-nixel.img
if errorlevel 1 goto fail
"%ADB%" shell "dd if=/tmp/KERNEL-nixel.img of=%BOOT% bs=4096"
if errorlevel 1 goto fail
"%ADB%" shell sync

echo.
echo Flashed. Reboot to test with: adb reboot
echo If the screen stays dark, hold Vol Up + Home + Power for TWRP
echo and run restore_goyave.bat.
exit /b 0

:fail
echo.
echo Flash failed.
pause
exit /b 1
