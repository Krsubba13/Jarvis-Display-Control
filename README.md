# Jarvis Display Control

[Русский](README.ru.md) · [Download for Windows 11 x64](https://github.com/Krsubba13/Jarvis-Display-Control/releases/latest) · [Changes](CHANGELOG.md)

[Windows 11 x64 preview 1.1.5](https://github.com/Krsubba13/Jarvis-Display-Control/releases/tag/v1.1.5) uses a self-signed Jarvis certificate and a DigiCert timestamp. Windows can warn about an unknown publisher. Do not install the certificate as a trusted root. CI artifacts are unsigned.

SHA-256 (Jarvis) `8EC27BEAC15BB01113CB67DA022B5768941F17DC8780771B42B7294F3C7EADBA`

Control monitors, LG webOS and Google TV from one Windows tray panel. Select the display you want to adjust, then assign brightness and volume keys independently. The panel and the installer are in Russian.

![Monitor panel with LG UltraGear](docs/images/panel.png) ![Media key settings](docs/images/settings.png)

These images come from the panel's own GDI+ render buffer with live LG UltraGear readings and default key assignments.

## Forget a device · 1.1.3

Open Devices and click the trash icon or select a row with the arrow keys and press Delete. Confirm to erase that TV's local pairing and return its assigned keys to Windows. Other assignments are preserved. In 1.1.4 you can also hide connected monitors until a manual refresh. Right-click the tray icon for Exit. A single trusted Google TV reconnects independently of monitor and volume assignments.

This leaves TV settings intact. A reachable TV may be discovered again and requires pairing for control. The WSS downgrade guard remains in place.

## Haier H75M90GUX and Google TV · 1.1.2

Use a trusted LAN with Android TV Remote Service enabled. Open the device card and select **Автопоиск ТВ**. Jarvis Island 0.5.5 also offers **Scan TVs** under Display and Devices. Keep the search panel open. Discovery covers LG webOS (SSDP) and Google TV. Approve LG pairing on the TV. For Google TV, enter the screen code in Display Control. The **По IP** button on the search card in Display Control opens manual setup for either platform. A single result connects automatically. For multiple results, select the TV. For first Google TV pairing, enter the six hexadecimal characters shown on the TV in Display Control and click **Подтвердить**. Never share the code. ADB is not required.

Background discovery uses mDNS. Explicit scans also check remote service ports on up to 64 cached Windows neighbors on private Wi-Fi and Ethernet networks. With multicast blocked and no cached entry, discovery may miss the TV. Retry or use **Ввести адрес вручную** for manual IPv4 entry.

Remote v2 uses mutual TLS on TCP 6467 for pairing and 6466 for control. Reconnect uses the saved public key. An automatically discovered TV can move to another IP if its service name stays unique. Run a new scan after an address change. One Google TV session is active at a time. Volume and mute use device reports. HDMI and navigation are key requests, not confirmation of input changes. Power requires an active connection. Direct picture brightness writes are unavailable. Island discovery, reconnect and volume readback were tested on a Haier. First pairing in this build was tested against a local service.

## Requirements and installation

- Windows 11 x64, build 22000 or newer. No development tools required to run the application.
- For a monitor, enable DDC/CI in its menu. An adapter, dock or KVM may block it.
- For an LG webOS TV, use a **trusted private IPv4 network**. Discovery uses SSDP/UPnP. The gateway tries certificate-validated WSS on port 3001 first. On first connection it can fall back to **unencrypted WS** on port 3000, exposing pairing data to network observers. Read [Security](SECURITY.md) before pairing.

1. Download the x64 setup EXE and `SHA256SUMS.txt` from the same release. **Version 1.0.0 is unsigned.** Windows may warn about an unknown publisher.
2. Run `Get-FileHash .\JarvisDisplayControl_Setup_v1.0.0_x64.exe -Algorithm SHA256` in PowerShell. Compare the entire hash with the matching line in the file. Stop if they differ.
3. Run setup for your Windows account. Choose a directory and optionally enable a desktop shortcut or startup at sign-in. Open the app from Start.
4. To update, run the newer installer. To uninstall, use Settings → Apps → Installed apps. Keep settings to reuse pairings or explicitly delete them to remove local credentials.

## Use the panel

Click the tray icon. Open the device card and choose a display. The circular arrow rescans. For manual TV setup select the TV view, enter the local IPv4 address and click **Подключить**. Approve only a pairing prompt you initiated. For re-pairing run `LGWebOSGateway.exe --repair` from the installation directory. The console command `--list` shows local device information, so keep its output private.

Move a slider and release it to apply. Check the value read back from hardware. Changing a monitor input may disconnect the computer. Press Escape to hide the panel or **Завершить приложение** to quit.

### Media keys

Under **Устройства и управление**, select a brightness target, a volume/mute target and a step. Choose Windows to retain system handling or turn off processing in Jarvis. A single recognized UltraGear defaults to 5% brightness steps. Volume stays with Windows. Switching the panel does not change key assignments. An unavailable target receives no commands and another device never takes its place automatically.

Brightness requires HID Consumer Control reports. Ordinary F1/F2 remain available. On battery-equipped devices the app can leave brightness to Windows. For app-controlled adjustments, holding a key repeats after 300 ms at intervals of at least 100 ms, subject to hardware response. Windows may omit its brightness indicator for external displays.

## Hardware and limits

| Device | Observed behavior |
| --- | --- |
| LG UltraGear | DDC/CI readback of brightness, contrast, volume, mute and input. Available inputs depend on the MCCS capability string. |
| LG 49SM9000PLA, webOS 4.10.2 | Earlier device tests confirmed pairing, reconnection and HDMI switching. Reading picture settings worked. Direct writes returned 401. Use the TV menu for picture adjustments. |

These observations do not establish compatibility with every model. A display can appear both as a Windows monitor and a webOS device. Without a serial number, moving a cable can change monitor identity. SSDP can be blocked across subnets. Wake-on-LAN depends on standby power, TV settings and broadcast delivery. Sending a wake packet does not confirm startup.

## Build and architecture

Use Visual Studio 2022 Build Tools with MSVC x64, Windows SDK and C++/WinRT. Install Inno Setup 6 with Russian language files for packaging. From the repository root in PowerShell, run each step only after the previous one succeeds.

```powershell
.\build.cmd
.\test.cmd
.\installer\BuildRelease.ps1
```

The first command builds the application and diagnostics. The second runs offline tests. The last builds optimized x64 executables and the standalone installer in `dist`. See [release instructions](CONTRIBUTING.md) and [installer details in Russian](installer/README.md).

| Component | Responsibility |
| --- | --- |
| Display Control UI | `tray.cpp`, `display_ui.hpp`, `fluent.hpp` use Win32 and GDI+ |
| Device Manager | `device_manager.hpp` combines device lists and routes commands to workers |
| Monitor Gateway | `monitor_gateway.hpp` and `monitor_worker.hpp` use Dxva2, EDID and MCCS |
| Google TV Gateway | `google_*.hpp` handle mDNS, Schannel, Polo, protobuf and the Remote v2 panel |
| WebOS Gateway | `discovery.hpp`, `transport.hpp`, `authorization.hpp`, `controller.hpp` and `worker.hpp` handle Winsock, WinHTTP, SSAP and pairing |
| Hotkey Manager | `hotkeys.hpp`, `consumer.hpp` and `repeat.hpp` handle HID reports, volume keys and repeats |
| Configuration Manager | `configuration.hpp` stores preferences separately from DPAPI credentials in `key_store.hpp` |

C++20 modules run in the current user's session. No Jarvis core, Twinkle Tray or external service is required. [MIT license](LICENSE). Setup built with [Inno Setup](https://jrsoftware.org/).
