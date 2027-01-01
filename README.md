<p align="center">
  <img src="assets/icon.svg?v=2" width="88" height="88" alt="CrossMouse icon">
</p>

<h1 align="center">CrossMouse</h1>

<p align="center">
  <strong>Share one mouse, keyboard &amp; text clipboard across Windows and macOS over LAN.</strong><br>
  AES-256 Encrypted &bull; Native Win32 &amp; Cocoa &bull; ~200 KB macOS app &bull; ~1.6 MB RAM
</p>

<p align="center">
  <a href="https://github.com/ldiadam/crossmouse/releases/latest"><img src="https://img.shields.io/github/v/release/ldiadam/crossmouse?style=flat-square&label=Release&color=3b82f6" alt="Latest Release"></a>
  <img src="https://img.shields.io/badge/Platform-Windows%20%7C%20macOS-1f2937?style=flat-square" alt="Windows and macOS">
  <img src="https://img.shields.io/badge/Language-C11-00599C?style=flat-square" alt="C11">
  <img src="https://img.shields.io/badge/RAM-~1.6%20MB-10b981?style=flat-square" alt="~1.6 MB RAM">
</p>

<p align="center">
  <a href="https://github.com/ldiadam/crossmouse/releases/latest">Download</a> &bull;
  <a href="https://ldiadam.github.io/crossmouse/">Website</a> &bull;
  <a href="#quick-setup">Quick Setup</a> &bull;
  <a href="#build-from-source">Build from Source</a> &bull;
  <a href="#cli-mode-optional">CLI Mode</a>
</p>

<p align="center">
  <img src="assets/showcase.jpg" width="100%" alt="CrossMouse Hero Showcase">
</p>

---

## Features

| | |
| :--- | :--- |
| **OS-Native AES-256 Encryption** | All keystrokes, mouse events, and clipboard data are encrypted with **AES-256-CTR + HMAC-SHA256** (Windows CNG / Apple CommonCrypto) with mutual PSK auth and fresh per-session keys. |
| **Symmetric Master / Client** | Use either your **Mac** or **Windows PC** as Master to control **up to 4 Client computers** at once—each remembers its layout by machine hostname (survives DHCP IP changes). |
| **Visual Screen Adjuster** | Drag-and-drop display arrangement canvas that auto-scales each client by its real resolution and aligns height/position live. |
| **Ultra-Lightweight Native UI** | Pure Win32 &amp; Cocoa (~1.6 MB RAM) with System Tray (Windows) and Menu Bar (macOS) integration. |
| **LAN Auto-Discovery** | Client finds Master automatically via UDP broadcast—or connect directly by IP if your router/VPN blocks broadcasts. |
| **Encrypted Text &amp; File Clipboard** | Copy-paste UTF-8 text or files (up to 100 MB, configurable via `--max-file-mb`) across Windows &amp; macOS—streamed in 64 KB AES-256 chunks with live progress and smart deduplication. |
| **Cross-OS Key Mapping** | Optional **Swap Ctrl ↔ Cmd** and automatic stuck-modifier release on screen switch. |
| **Auto-Update &amp; Changelog** | Checks GitHub Releases automatically (or via **Check for Updates...** in Tray / Menu Bar) with 1-click OTA updates and release notes. |
| **Sleep / Wake &amp; Panic Hotkey** | Automatically recovers cursor &amp; drops stale sockets after lid sleep or Wi-Fi changes; press `Ctrl + Alt + Shift + Esc` (Win) or `Ctrl + Option + Shift + Esc` (Mac) to force focus back anytime. |

---

## Download &amp; Install

Get the latest binaries from [**GitHub Releases**](https://github.com/ldiadam/crossmouse/releases/latest):

### Windows
- **Installer (Recommended):** Download `CrossMouse-Setup.exe`. Installs `CrossMouseService` (runs as `SYSTEM` so mouse &amp; keyboard work over **UAC prompts, Task Manager, elevated apps, and the Lock Screen**) and auto-starts with Windows.
- **Portable (Zero Install):** Download `crossmouse-windows-x64.exe` and double-click it. You can also click **Install Service** inside the app anytime.

<details>
<summary>Verifiable builds &amp; Windows SmartScreen note</summary>

CrossMouse is 100% free, independent open-source software without corporate backing, so we don't pay Apple/Microsoft's annual code-signing fees. Every release binary is built publicly in **GitHub Actions** directly from this repo with **SHA-256 checksums** (`SHA256SUMS.txt`) and cryptographic **GitHub Build Provenance Attestations** (`gh attestation verify <file> --repo ldiadam/crossmouse`).

On Windows SmartScreen, click **More info → Run anyway** (or build from source in 2 seconds with `git clone https://github.com/ldiadam/crossmouse && cd crossmouse && make`).

</details>

### macOS
- Download `CrossMouse-macOS.dmg` and drag **CrossMouse.app** into **Applications**.

<details>
<summary>macOS first-launch &amp; permissions guide</summary>

1. **First Launch (unsigned app):** Right-click **CrossMouse.app → Open** (or **System Settings → Privacy &amp; Security → Open Anyway**).
2. **Permissions:** Open **System Settings → Privacy &amp; Security → Accessibility** (and **Input Monitoring** when acting as Master), click **`+`**, add **CrossMouse.app**, toggle it **ON**, then **quit and reopen** CrossMouse.
3. **Updating / Uninstalling:** If you replace `CrossMouse.app` with a newer version, remove (`-`) and re-add (`+`) it in Accessibility. macOS stores permissions in its system database (`TCC`) and does not auto-remove them when an app is dragged to Trash—remove it with `-` if needed.

</details>

---

## Quick Setup

1. On the computer with your physical keyboard &amp; mouse, select **Master** and drag each connected Client screen (`2`, `3`, `4`, `5`) in the **Screen Arrangement** canvas to match your desk layout.
2. On the second computer, select **Client** (leave **Master IP** as `auto`, or enter the Master's LAN IP shown in its status bar) and check **Swap Ctrl ↔ Cmd** if desired.
3. Move your cursor past the chosen screen edge to control the other machine!

---

## Build from Source

<table>
<tr>
<th>Windows (MinGW <code>gcc</code> + <code>windres</code> + <code>make</code>)</th>
<th>macOS (<code>clang</code> + <code>make</code>)</th>
</tr>
<tr>
<td>

```powershell
make
```
Produces `crossmouse.exe`.

</td>
<td>

```bash
make       # CLI binary: ./crossmouse
make app   # macOS bundle: CrossMouse.app
```

</td>
</tr>
</table>

---

## CLI Mode (Optional)

Run headless from a terminal without the GUI window:

```bash
# Master
./crossmouse --master --edge right --secret mypass

# Client (auto-discover on LAN)
./crossmouse --client --swap-cmd-ctrl

# Client (explicit Master IP)
./crossmouse --client 192.168.1.189 --secret mypass --swap-cmd-ctrl
```

<details>
<summary>All CLI options &amp; config paths</summary>

| Flag | Description |
| :--- | :--- |
| `--master` | Listen for a client and capture local input at `--edge`. |
| `--client [ip\|auto]` | Connect to Master (auto-discovers on LAN if omitted or `auto`). |
| `--edge left\|right\|top\|bottom` | Screen edge on Master that switches to Client (default: `right`). |
| `--offset <-100..100>` | Alignment offset % along the shared edge from center (default: `0`). |
| `--scale <50..200>` | Client relative display scale % (default: `100`). |
| `--port <port>` | TCP/UDP port (default: `24800`). |
| `--max-file-mb <mb>` | Max clipboard file transfer size in MB (default: `100`, `0` to disable). |
| `--secret <psk>` | Pre-shared key for LAN authentication (default: `crossmouse`). |
| `--swap-cmd-ctrl` | Swap `Ctrl` and `Cmd/Win` modifiers between macOS and Windows. |
| `--test-ping` | Run a quick handshake + heartbeat loopback test and exit. |
| `--install-service` | *(Windows, Admin)* Install and start `CrossMouseService` for UAC/Task Manager support. |
| `--uninstall-service` | *(Windows, Admin)* Stop and remove `CrossMouseService`. |
| `-h`, `--help` | Show CLI usage help. |

**Config &amp; Logs:**
- **Portable Mode:** `~/.crossmouse.conf` (macOS) or `%APPDATA%\crossmouse.conf` (Windows); logs in `/tmp/crossmouse.log` or `%TEMP%\crossmouse.log`
- **Windows Service Mode:** `C:\ProgramData\CrossMouse\crossmouse.conf` and `C:\ProgramData\CrossMouse\crossmouse.log`

</details>
