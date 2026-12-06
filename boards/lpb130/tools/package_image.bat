@echo off
setlocal

set "BOARD_DIR=%~dp0.."
set "REPO_DIR=%BOARD_DIR%\..\.."
set "BUILD_DIR=%REPO_DIR%\build\lpb130"
set "OBJ_DIR=%REPO_DIR%\build\obj_lpb130"

if not exist "%OBJ_DIR%" mkdir "%OBJ_DIR%"
copy /Y "%BUILD_DIR%\HFEASY.bin" "%OBJ_DIR%\HFEASY.bin" >nul
if errorlevel 1 exit /b 1
copy /Y "%BOARD_DIR%\tools\imgpkt.exe" "%OBJ_DIR%\imgpkt.exe" >nul
if errorlevel 1 exit /b 1
copy /Y "%BOARD_DIR%\..\common\tools\gen_upgrade_bin.exe" "%OBJ_DIR%\gen_upgrade_bin.exe" >nul
if errorlevel 1 exit /b 1

pushd "%OBJ_DIR%" || exit /b 1
"%OBJ_DIR%\gen_upgrade_bin.exe" LPB230 lzma ^
	"%BOARD_DIR%\tools\bootloader_lpb130.bin" ^
	"HFEASY.bin" ^
	"%BUILD_DIR%\HFEASY_IMAGE.bin" ^
	"%BUILD_DIR%\HFEASY_UPGRADE.bin"
set "RESULT=%ERRORLEVEL%"
popd
exit /b %RESULT%
