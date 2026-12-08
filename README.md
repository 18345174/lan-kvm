# LAN KVM

LAN KVM is a local-network-only software KVM for one macOS computer and one Windows computer. Each computer keeps its own desktop visible. The application transfers mouse, keyboard, and clipboard data; it never captures or encodes a desktop frame.

The intended workflow is:

```text
Mac screen right edge  ->  Windows screen
Windows screen left edge -> Mac screen
Windows Ctrl+C         -> Mac Command+V
```

## Features

- Edge based hand-off of mouse control.
- Local keyboard and mouse events follow the active pointer.
- Left edge on the target computer returns control to the source computer.
- Modifier normalization across macOS and Windows, including Command/Control behavior.
- Key and mouse release on disconnect or shutdown to prevent stuck input.
- Bidirectional clipboard transfer for text, HTML, RTF, PNG, and file lists.
- Chunked clipboard transfer with size limits and loop suppression.
- LAN UDP discovery on port `24801` and TCP input/session traffic on port `24800`.
- HMAC-SHA256 pairing proof using a shared secret.
- No public-network discovery, relay, desktop capture, or remote desktop protocol.

## Build on macOS

The macOS build requires AppleClang, CMake, and OpenSSL 3. Homebrew OpenSSL is detected automatically.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j4
ctest --test-dir build --output-on-failure
```

The resulting executable is `build/lan-kvm-agent`.

The desktop application is built alongside it as:

```text
build-desktop/lan-kvm-desktop.app
```

Launch it from Finder or with:

```sh
open build-desktop/lan-kvm-desktop.app
```

The desktop app stays in the macOS menu bar. Its settings window controls the role, device name, pairing secret, target address, TCP port, automatic LAN discovery, automatic connection, edge switching, and clipboard synchronization. Closing the settings window keeps the background session running. Settings are stored at `~/Library/Application Support/LanKvm/settings.conf` with user-only permissions.

## Build on Windows

Use Visual Studio 2022, CMake, Git, and vcpkg. The Windows source uses Win32 low-level hooks, `SendInput`, `AddClipboardFormatListener`, and `CF_HDROP`. The repository includes `vcpkg.json` so OpenSSL is resolved by vcpkg.

```powershell
git clone https://github.com/microsoft/vcpkg.git C:\\dev\\vcpkg
C:\\dev\\vcpkg\\bootstrap-vcpkg.bat
$env:VCPKG_ROOT = "C:\\dev\\vcpkg"
.\\build-windows.ps1
```

The resulting desktop application is `build-windows/Release/lan-kvm-desktop.exe`. The command-line agent is `build-windows/Release/lan-kvm-agent.exe`. The Windows build must be run on Windows because the current development host is macOS and does not have the Win32 SDK.

Double-click `lan-kvm-desktop.exe` to open the Windows settings window. It remains available in the Windows notification area after the settings window is closed. Set the Windows machine to `Windows 目标端`, use the same pairing secret as the Mac, and leave the TCP port at `24800` unless you change it on both machines.

### Build without Visual Studio

Visual Studio is optional. You can build with MSYS2 UCRT64 and MinGW-w64:

1. Install MSYS2 from [msys2.org](https://www.msys2.org/).
2. Open the `MSYS2 UCRT64` terminal and install the toolchain. If the first update asks you to close and reopen the terminal, do that and run the update command again:

```sh
pacman -Syu
pacman -S --needed \
  mingw-w64-ucrt-x86_64-toolchain \
  mingw-w64-ucrt-x86_64-cmake \
  mingw-w64-ucrt-x86_64-ninja \
  mingw-w64-ucrt-x86_64-openssl
```

3. In the `MSYS2 UCRT64` terminal, go to the extracted project directory and run:

```sh
./build-windows-msys2.sh
```

The output is:

```text
build-windows/lan-kvm-desktop.exe
build-windows/lan-kvm-agent.exe
```

From ordinary PowerShell, the same build can be started with:

```powershell
.\build-windows-msys2.ps1
```

This route uses MinGW-w64 and does not require Visual Studio 2022. The build script detects the installed MSYS2 OpenSSL ABI suffix and copies the matching OpenSSL and MinGW runtime DLLs beside the generated executables. Keep those DLLs in the same directory when moving the application to another Windows computer.

## Run

Choose one shared pairing secret and use the same value on both machines. Keep it local; it is not sent in discovery broadcasts.

On Windows, run the target:

```powershell
lan-kvm-agent.exe --role target --secret "choose-a-long-local-secret" --name Windows-Test
```

On macOS, run the controller:

```sh
./lan-kvm-agent --role controller --secret 'choose-a-long-local-secret' --name Mac-Desk
```

For normal desktop use, open `lan-kvm-desktop.app` instead. The command-line agent remains available for diagnostics and headless use.

The controller discovers the first other LAN agent. To select a specific target directly:

```sh
./lan-kvm-agent --role controller --peer 192.168.1.120 --secret 'choose-a-long-local-secret'
```

Use `--port` only when both sides use the same custom TCP port. Use `--no-clipboard` to disable clipboard synchronization and `--no-edge` to disable edge switching.

## macOS permissions

The macOS process needs Accessibility permission to create a global Quartz event tap and inject input. Add the terminal or packaged application that starts `lan-kvm-agent` under:

`System Settings -> Privacy & Security -> Accessibility`

The process must be restarted after granting the permission.

## Network behavior

Only the local network is used. Allow inbound TCP `24800` and UDP `24801` through the Windows private-network firewall profile. If a different TCP port is selected, allow that port instead. Do not expose either port through a router or port forwarding rule.

The pairing proof authenticates the peer during the session handshake. Discovery packets contain only device name, device ID, platform, and TCP port. Input and clipboard payloads are currently protected by the LAN boundary and pairing handshake; a future release can add an encrypted transport without changing the event protocol.

## Project layout

```text
include/lan_kvm/       Shared protocol and service interfaces
src/                  Shared connection, discovery, session, and routing code
src/platform/         macOS Objective-C++ and Windows Win32 adapters
tests/                Protocol regression tests
docs/                 Product and protocol notes
```

The application has no screen-capture dependency and no code path that sends desktop frames.
