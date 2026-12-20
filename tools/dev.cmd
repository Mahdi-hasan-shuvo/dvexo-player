@echo off
rem Run a command inside the MSVC x64 developer environment: tools\dev.cmd cmake --build --preset debug
call "%ProgramFiles(x86)%\Microsoft Visual Studio\2022\BuildTools\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1
%*
