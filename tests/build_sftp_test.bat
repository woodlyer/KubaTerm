@echo off
setlocal
call "C:\Program Files\Microsoft Visual Studio\2022\Community\VC\Auxiliary\Build\vcvars64.bat" >nul
cl /nologo /std:c++17 /EHsc /O2 /MD /utf-8 /D_CRT_SECURE_NO_WARNINGS /DUNICODE /D_UNICODE /D_WIN32_WINNT=0x0601 /DWINVER=0x0601 ^
  /I"src" /I"third_party\include" ^
  "tests\sftp_transfer_test.cpp" "src\common.cpp" "src\config.cpp" "src\highlight_syntax.cpp" "src\ssh_client.cpp" "src\sftp_client.cpp" ^
  /link /SUBSYSTEM:CONSOLE /ENTRY:wmainCRTStartup /OUT:"tests\sftp_test.exe" "third_party\libssh2.lib" ^
  ws2_32.lib bcrypt.lib user32.lib gdi32.lib shell32.lib ole32.lib crypt32.lib advapi32.lib
