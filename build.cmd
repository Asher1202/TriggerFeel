@echo off
setlocal
cd /d "%~dp0"
where cl >nul 2>nul && goto build
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%VSWHERE%" goto novs
for /f "usebackq tokens=*" %%i in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSDIR=%%i"
if not defined VSDIR goto novs
call "%VSDIR%\VC\Auxiliary\Build\vcvars64.bat" >nul
where cl >nul 2>nul || goto novs
:build
if not exist out mkdir out
echo == Test doc tay cam (khong can game) ==
cl /nologo /std:c++17 /EHsc /W3 /O2 /MT tests\probe_test.cpp /Foout\ /Feout\probe_test.exe || goto fail
out\probe_test.exe || goto fail
echo == Test dong co (khong can game, chay tren log lai xe that) ==
cl /nologo /std:c++17 /EHsc /W3 /O2 /MT tests\engine_test.cpp /Foout\ /Feout\engine_test.exe || goto fail
out\engine_test.exe || goto fail
echo == Test loai xe 0.8 (khong can game) ==
cl /nologo /std:c++17 /EHsc /W3 /O2 /MT /Isrc tests\profile_test.cpp /Foout\ /Feout\profile_test.exe || goto fail
out\profile_test.exe || goto fail
echo == Build TriggerFeel.dll 0.8 ==
cl /nologo /std:c++17 /EHsc /W3 /O2 /MT /LD src\triggerfeel.cpp /Foout\ /Feout\TriggerFeel.dll || goto fail
echo.
echo OK: %~dp0out\TriggerFeel.dll
pause
exit /b 0
:novs
echo Khong tim thay MSVC.
pause
exit /b 1
:fail
echo BUILD HOAC TEST THAT BAI - gui nguyen doan loi.
pause
exit /b 1
