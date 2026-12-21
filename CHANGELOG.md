# Changelog

## 1.0.0

First public release of Jarvis Display Control for Windows 11 x64.

- Tray panel with a Russian interface, system themes and per-device controls.
- DDC/CI monitor discovery, MCCS capability checks and hardware readback.
- LG webOS discovery on the local network, manual IPv4 selection, pairing stored with per-user Windows DPAPI, reconnect and HDMI selection.
- Independent media key targets for brightness and audio, configurable step and bounded key repeat.
- Per-user Inno Setup installer, optional startup, in-place upgrades and removal with a choice to keep settings.

### Before installing

Download `JarvisDisplayControl_Setup_v1.0.0_x64.exe` and compare its SHA-256 with `SHA256SUMS.txt`. This installer is unsigned. Use TV control only on trusted networks because pairing may use unencrypted WebSocket. TV picture writes were denied on the tested LG 49SM9000PLA. Monitor capabilities vary by hardware.
