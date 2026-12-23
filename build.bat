@echo off
setlocal EnableExtensions
cd /d "%~dp0"
if not exist VERSION (
  echo 1.0.0>VERSION
)
powershell -NoProfile -ExecutionPolicy Bypass -Command "$v=(Get-Content -Raw 'VERSION').Trim(); $p=$v.Split('.'); while($p.Count -lt 3){$p += '0'}; $p[2]=([int]$p[2]+1).ToString(); $nv=$p -join '.'; Set-Content -NoNewline -Path 'VERSION' -Value $nv; Write-Output ('KubaTerm version: ' + $nv)"
if errorlevel 1 exit /b 1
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

cmake -S . -B build -G "Visual Studio 17 2022" -A x64
if errorlevel 1 exit /b 1
cmake --build build --config Release --parallel
if errorlevel 1 exit /b 1
echo Build OK: bin\KubaTerm.exe
