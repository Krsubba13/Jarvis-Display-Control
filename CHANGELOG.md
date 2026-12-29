# Changelog

## 1.1.5 — preview

- New Windows 11 icons for the app, tray and installer. Self-signed SHA-256 Authenticode release with RFC 3161 timestamps. GitHub Actions builds remain unsigned.

## 1.1.4 — unsigned preview

- Restore the tray exit menu and use an outline icon with a transparent center.
- Reconnect a sole paired Google TV independently of key routing. Hide removed displays until a manual refresh. Temporary discovery addresses are hidden only for the current process.

## 1.1.3 · local build

- Forget a saved LG or Google TV from Devices, including an offline TV. Clear the local pairing and its key assignments after confirmation. Disconnected monitors can also be removed from the session list.
- Use a dark graphite display icon for the tray, application and installer.

## 1.1.2 · local build

- Combine LG webOS and Google TV discovery in a single list. Wait for both protocols before selecting a sole result. Group both manual IP options in the search card.

## 1.1.1 · local build

- Added on-demand Google TV discovery from the device menu and Island, a private-network neighbor fallback and automatic connection for one result.
- Reduced JDC/1 latency, hid redundant HDMI entries without DDC controls and replaced raw device identifiers with opaque aliases.

## 1.1.0 · local build

- Added Android TV Remote v2 discovery, manual IPv4, screen-code pairing, DPAPI profiles, pinned reconnect and a Google TV remote for Haier testing.
- Adapted Jarvis Island OLED Black and Light styling, navigation pills and neon controls.
- Exposed reported Google TV audio state and commands through JDC/1. Added offline Google TV and Island protocol checks to the build.
- The unsigned local build has been tested with a TLS fixture. No 1.1.0 GitHub release has been published.

## 1.0.0

First public release of Jarvis Display Control for Windows 11 x64.

- Tray panel with a Russian interface, system themes and per-device controls.
- DDC/CI monitor discovery, MCCS capability checks and hardware readback.
- LG webOS discovery on the local network, manual IPv4 selection, pairing stored with per-user Windows DPAPI, reconnect and HDMI selection.
- Independent media key targets for brightness and audio, configurable step and bounded key repeat.
- Per-user Inno Setup installer, optional startup, in-place upgrades and removal with a choice to keep settings.

### Before installing

Download `JarvisDisplayControl_Setup_v1.0.0_x64.exe` and compare its SHA-256 with `SHA256SUMS.txt`. This installer is unsigned. Use TV control only on trusted networks because pairing may use unencrypted WebSocket. TV picture writes were denied on the tested LG 49SM9000PLA. Monitor capabilities vary by hardware.
