@echo off
chcp 936 >nul
setlocal EnableDelayedExpansion
cd /d "%~dp0"
title 编译 SnowLite（Win7 稳定优化版）

set MINGW_PATH=C:\msys64\mingw64\bin
set CC="%MINGW_PATH%\gcc"
set WINDRES="%MINGW_PATH%\windres"

:: 编译优化配置
set CFLAGS=-c -Os -Wall -ffunction-sections -fdata-sections -DNDEBUG -D_CRT_SECURE_NO_WARNINGS
set STRICT=-Wextra -Wshadow -Wformat=2 -Warray-bounds=2
set LDFLAGS=-mwindows -s -Wl,--gc-sections -Wl,--strip-all
set LIBS=-lgdi32 -luser32 -lcomctl32 -lcomdlg32 -lole32 -luxtheme -ladvapi32 -lcrypt32 -lbcrypt -lshlwapi -lshell32 -lws2_32 -lversion -lwindowscodecs -luuid
set OUTPUT=SnowLiteWin7.exe

echo ========================================
echo 开始编译 SnowLite（Win7 稳定优化版）...
echo ========================================

if not exist "%MINGW_PATH%\gcc.exe" (
    echo [错误] 找不到 gcc.exe！
    pause
    exit /b 1
)

%WINDRES% -O coff resource.rc -o resource.o
if errorlevel 1 goto error

%CC% %CFLAGS% %STRICT% snowlite.c -o snowlite.o
if errorlevel 1 goto error

:: SQLite 编译（完全兼容模式，适用于 Win7 + mingw64）
if exist sqlite3.c (
    echo 正在编译 sqlite3.c（完全兼容模式，请耐心等待）...
    %CC% %CFLAGS% -DSQLITE_OMIT_LOAD_EXTENSION -DSQLITE_OMIT_DEPRECATED -DSQLITE_THREADSAFE=1 -DSQLITE_OMIT_SHARED_CACHE -DSQLITE_DEFAULT_MEMSTATUS=0 sqlite3.c -o sqlite3.o
    if errorlevel 1 goto error
    set OBJ_FILES=snowlite.o sqlite3.o resource.o
) else (
    set OBJ_FILES=snowlite.o resource.o
)

%CC% %LDFLAGS% -o %OUTPUT% %OBJ_FILES% %LIBS%
if errorlevel 1 goto error

:: UPX 压缩
if exist "%MINGW_PATH%\upx.exe" (
    for %%A in (%OUTPUT%) do set FILESIZE=%%~zA
    if !FILESIZE! LSS 1048576 (
        echo 文件较小（!FILESIZE! 字节），使用高强度压缩模式（较慢）...
        "%MINGW_PATH%\upx.exe" --brute --nrv2e %OUTPUT%
    ) else (
        echo 文件较大（!FILESIZE! 字节），使用快速压缩模式（推荐）...
        "%MINGW_PATH%\upx.exe" --lzma --best %OUTPUT%
    )
    if errorlevel 1 (
        echo UPX 压缩失败
    ) else (
        echo UPX 压缩完成
    )
) else (
    echo [警告] 找不到 upx.exe，跳过压缩
)

del *.o 2>nul
echo ========================================
echo 编译成功！
echo 编译的文件大小：
dir %OUTPUT% | findstr %OUTPUT%
echo ========================================
goto end

:error
echo 编译失败！
pause
exit /b 1

:end
pause
