@echo off
setlocal
set "VSVARS=C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat"
if not exist "%VSVARS%" set "VSVARS=C:\Program Files\Microsoft Visual Studio\2022\Professional\VC\Auxiliary\Build\vcvars64.bat"
if not exist "%VSVARS%" set "VSVARS=C:\Program Files\Microsoft Visual Studio\2022\Enterprise\VC\Auxiliary\Build\vcvars64.bat"
if not exist "%VSVARS%" set "VSVARS=C:\Program Files\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat"
if not exist "%VSVARS%" (
  echo Visual Studio 2022 vcvars64.bat not found. Please edit build.bat with your MSVC path.
  exit /b 1
)
call "%VSVARS%" >nul
if errorlevel 1 (
  echo Failed to initialize Visual Studio environment.
  exit /b 1
)
if not exist bin mkdir bin
echo [1/3] Compiling resources...
rc /nologo /fo "bin\app.res" /DUNICODE /D_UNICODE "src\app.rc"
if errorlevel 1 exit /b 1
echo [2/3] Compiling and linking...
cl /nologo /std:c++17 /EHsc /O2 /MD /W3 /utf-8 /D_CRT_SECURE_NO_WARNINGS /DUNICODE /D_UNICODE /D_WIN32_WINNT=0x0601 /DWINVER=0x0601 ^
  /I"third_party\include" /I"src" ^
  "src\main.cpp" "src\common.cpp" "src\config.cpp" "src\ssh_client.cpp" "src\sftp_client.cpp" ^
  "src\terminal.cpp" "src\sftp_panel.cpp" "src\dialogs.cpp" "src\app.cpp" ^
  /link /SUBSYSTEM:WINDOWS /ENTRY:wWinMainCRTStartup /OUT:"bin\GobaXterm.exe" "bin\app.res" ^
  "third_party\libssh2.lib" user32.lib gdi32.lib comctl32.lib imm32.lib ws2_32.lib ^
  crypt32.lib advapi32.lib shell32.lib ole32.lib comdlg32.lib uuid.lib shlwapi.lib /PDB:NONE
if errorlevel 1 exit /b 1
echo [3/3] Copying runtime DLLs and licenses...
copy /Y "third_party\libs\libssh2-1.dll" "bin\" >nul
copy /Y "third_party\libs\zlib1.dll" "bin\" >nul
if not exist "bin\licenses" mkdir "bin\licenses"
copy /Y "third_party\licenses\LICENSE" "bin\licenses\libssh2-LICENSE.txt" >nul
copy /Y "third_party\licenses\zlib-LICENSE.txt" "bin\licenses\zlib-LICENSE.txt" >nul
del /q "bin\app.res" >nul 2>nul
del /q *.obj >nul 2>nul
echo Build OK: bin\GobaXterm.exe
