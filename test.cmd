@echo off
setlocal
pushd "%~dp0"
for %%T in (json_test protocol_test authorization_test repeat_test island_test google_test) do (
    %%T.exe || goto failed
)
display_test.exe || goto failed
display_test.exe --read || goto failed
remote_test.exe --local || goto failed
if /i not "%~1"=="--live" goto passed
monitor_test.exe || goto failed
discovery_test.exe || goto failed
LGWebOSGateway.exe --probe || goto failed
for %%T in (LGWebOSGateway LGWebOSGateway pair_test volume_test control_test reconnect_test) do (
    %%T.exe || goto failed
)
:passed
popd
exit /b 0
:failed
popd
exit /b 1
