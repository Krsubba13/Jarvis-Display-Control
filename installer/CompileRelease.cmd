@echo off
setlocal
call "%~1\Common7\Tools\VsDevCmd.bat" -arch=x64 -host_arch=x64 -no_logo
if errorlevel 1 exit /b 1
if /I not "%VSCMD_ARG_TGT_ARCH%"=="x64" exit /b 1
pushd "%~dp0"
for %%P in (JarvisDisplayControl LGWebOSGateway) do (
    rc /nologo /i "work\%%P" /fo "work\%%P.res" App.rc || goto failed
)
pushd work
cl /nologo /std:c++20 /utf-8 /EHsc /permissive- /W4 /O2 /MT /DNDEBUG /GS /guard:cf /Gy /MP2 /c ..\..\tray.cpp ..\..\main.cpp || goto failed
set ld=/nologo /MACHINE:X64 /DYNAMICBASE /HIGHENTROPYVA /NXCOMPAT /GUARD:CF /OPT:REF /OPT:ICF /INCREMENTAL:NO
link %ld% /SUBSYSTEM:WINDOWS tray.obj JarvisDisplayControl.res /OUT:JarvisDisplayControl.exe || goto failed
link %ld% /SUBSYSTEM:CONSOLE main.obj LGWebOSGateway.res /OUT:LGWebOSGateway.exe || goto failed
for %%P in (JarvisDisplayControl LGWebOSGateway) do (
    dumpbin /nologo /dependents %%P.exe > %%P.imports || goto failed
)
where signtool.exe > signtool-path.txt 2>nul
popd
popd
exit /b 0
:failed
exit /b 1
