@echo off
setlocal EnableExtensions
cd /d "%~dp0"
title Build SnowLite - Stable Optimized

set "MINGW_PATH=C:\msys64\ucrt64\bin"
set "PATH=%MINGW_PATH%;%PATH%"
set "CC=%MINGW_PATH%\gcc.exe"
set "WINDRES=%MINGW_PATH%\windres.exe"
set "UPX=%MINGW_PATH%\upx.exe"

set "CFLAGS=-c -Os -Wall -ffunction-sections -fdata-sections -DNDEBUG -D_CRT_SECURE_NO_WARNINGS"
set "STRICT=-Wextra -Wshadow -Wformat=2 -Warray-bounds=2"
set "LDFLAGS=-mwindows -s -Wl,--gc-sections -Wl,--strip-all"
set "LIBS=-lgdi32 -luser32 -lcomctl32 -lcomdlg32 -lole32 -luxtheme -ladvapi32 -lcrypt32 -lbcrypt -lshlwapi -lshell32 -lws2_32 -lversion -lwindowscodecs -luuid"
set "OUTPUT=SnowLiteWin10.exe"

echo ========================================
echo Building SnowLite - Stable Optimized
echo Working directory: %CD%
echo ========================================

if not exist "%CC%" goto missing_gcc
if not exist "%WINDRES%" goto missing_windres

del /q "%OUTPUT%" 2>nul
del /q *.o 2>nul

echo Compiling resources...
"%WINDRES%" -O coff resource.rc -o resource.o
if errorlevel 1 goto build_error

echo Compiling snowlite.c...
"%CC%" %CFLAGS% %STRICT% snowlite.c -o snowlite.o
if errorlevel 1 goto build_error

if not exist sqlite3.c goto without_sqlite

echo Compiling sqlite3.c...
"%CC%" %CFLAGS% -DSQLITE_OMIT_LOAD_EXTENSION -DSQLITE_OMIT_DEPRECATED -DSQLITE_THREADSAFE=1 -DSQLITE_OMIT_SHARED_CACHE -DSQLITE_DEFAULT_MEMSTATUS=0 sqlite3.c -o sqlite3.o
if errorlevel 1 goto build_error
set "OBJ_FILES=snowlite.o sqlite3.o resource.o"
goto link

:without_sqlite
echo [WARNING] sqlite3.c was not found; building without sqlite3.o.
set "OBJ_FILES=snowlite.o resource.o"

:link
echo Linking %OUTPUT%...
"%CC%" %LDFLAGS% -o "%OUTPUT%" %OBJ_FILES% %LIBS%
if errorlevel 1 goto build_error

if not exist "%UPX%" goto no_upx

echo Compressing with UPX...
"%UPX%" --lzma --best "%OUTPUT%"
if errorlevel 1 goto upx_warning
echo UPX compression completed.
goto cleanup

:no_upx
echo [WARNING] upx.exe was not found; compression was skipped.
goto cleanup

:upx_warning
echo [WARNING] UPX compression failed; the uncompressed executable is valid.

:cleanup
echo Removing intermediate object files...
del /q *.o 2>nul

echo ========================================
echo Build completed successfully.
echo Output:
dir "%OUTPUT%" | findstr /I /C:"%OUTPUT%"
echo ========================================
goto finish

:missing_gcc
echo ========================================
echo [ERROR] gcc.exe was not found:
echo %CC%
echo ========================================
goto finish

:missing_windres
echo ========================================
echo [ERROR] windres.exe was not found:
echo %WINDRES%
echo ========================================
goto finish

:build_error
echo ========================================
echo [ERROR] Build failed. Review the output above.
echo Intermediate .o files were kept for troubleshooting.
echo ========================================

:finish
echo.
echo Press any key to close this window...
pause >nul
endlocal
