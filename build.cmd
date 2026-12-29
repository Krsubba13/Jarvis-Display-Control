@echo off
setlocal
pushd "%~dp0"
if /I not "%VSCMD_ARG_TGT_ARCH%"=="x64" (
  for /f "usebackq tokens=*" %%I in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do call "%%I\Common7\Tools\VsDevCmd.bat" -arch=x64
)
if /I not "%VSCMD_ARG_TGT_ARCH%"=="x64" goto failed
set tests=json_test protocol_test pair_test volume_test authorization_test discovery_test control_test reconnect_test hdmi_test diagnostic remote_test monitor_test display_test key_test route_test repeat_test hold_test function_test island_test google_test
cl /nologo /std:c++20 /utf-8 /EHsc /W4 /MP3 /I. /c main.cpp tray.cpp legacy_launcher.cpp tests\*.cpp || goto failed
link /nologo /machine:x64 main.obj /out:LGWebOSGateway.exe || goto failed
rc /nologo /fo DisplayIcon.res installer\DisplayIcon.rc || goto failed
link /nologo /machine:x64 tray.obj DisplayIcon.res /subsystem:windows /out:JarvisDisplayControl.exe || goto failed
link /nologo /machine:x64 legacy_launcher.obj /subsystem:windows /out:JarvisLGControl.exe || goto failed
for %%F in (%tests%) do (
  link /nologo /machine:x64 %%F.obj /out:%%F.exe || goto failed
)
popd
exit /b 0
:failed
popd
exit /b 1
