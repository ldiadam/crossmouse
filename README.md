<p align="center">
  <img src="assets/icon.svg" width="84" height="84" alt="CrossMouse icon">
</p>

<h1 align="center">CrossMouse</h1>

<p align="center">
  Lightweight C11 keyboard &amp; mouse sharer across <strong>Windows</strong> and <strong>macOS</strong> over your local network.<br>
  Zero external dependencies • Native UI • Auto-discovery • Clipboard sync
</p>

---

## Features

- **Symmetric Multi-Client Master / Client:** Use either your **Mac** or **Windows PC** as the Master to control **up to 4 Client computers** at once.
- **Visual Screen Adjuster:** Drag-and-drop display arrangement canvas (like Windows/macOS Display Settings) that auto-scales each connected client by its real resolution and lets you snap screens to any edge and align height/position live.
- **Native Lightweight UI:** Clean status & settings window with System Tray (Windows) and Menu Bar (macOS) integration, plus live logs.
- **LAN Auto-Discovery:** Client automatically finds the Master on your local network via UDP broadcast—or enter a **Master IP** manually if your router/VPN blocks broadcasts.
- **Clipboard Sync:** Plain UTF-8 text syncs automatically whenever your cursor crosses between screens.
- **Cross-OS Key Mapping:** Optional **Swap Ctrl ↔ Cmd** and automatic stuck-modifier release on screen switch.
- **Low-Latency Wi-Fi QoS:** Sets `TCP_NODELAY` and `IP_TOS` priority so mouse movement stays smooth even under heavy Wi-Fi traffic.
- **Auto-Reconnect & Panic Hotkey:** Client reconnects automatically; press `Ctrl + Alt + Shift + Esc` (Windows) or `Ctrl + Option + Shift + Esc` (macOS) on Master to force focus back anytime.

---

## Download & Run (No Coding Required)

Download the latest release from [**Releases**](https://github.com/ldiadam/crossmouse/releases):

- **Windows (Installer — Recommended for UAC & Task Manager):** Download `CrossMouse-Setup.exe` and run it. Installs `CrossMouseService` (runs as `SYSTEM` so mouse & keyboard work over **UAC prompts, Task Manager, elevated apps, and the Lock Screen**) and auto-starts with Windows.
- **Windows (Portable — Zero Install):** Download `crossmouse-windows-x64.exe` (~420 KB) and double-click it.
  - *If SmartScreen appears:* click **More info → Run anyway**.
- **macOS:** Download `CrossMouse-macOS.dmg`, drag **CrossMouse.app** to **Applications**, and open it.
  - *First launch (unsigned app):* Right-click **CrossMouse.app → Open** (or **System Settings → Privacy & Security → Open Anyway**).
  - *Permissions:* Open **System Settings → Privacy & Security → Accessibility** (and **Input Monitoring** when acting as Master), click **`+`**, add **CrossMouse.app**, toggle it **ON**, then **quit and reopen** CrossMouse.
  - *Updating / Uninstalling:* If you replace `CrossMouse.app` with a newer version, remove (`-`) and re-add (`+`) it in Accessibility. macOS stores permissions in its system database (`TCC`) and does not auto-remove them when an app is dragged to Trash—remove it with `-` if needed.

### Quick Setup
1. On the computer with your physical keyboard & mouse, select **Master** and drag each connected Client screen (`2`, `3`, `4`, `5`) in the **Screen Arrangement** canvas to match your physical desk layout.
2. On the second computer, select **Client** (leave **Master IP** as `auto`, or enter the Master's LAN IP shown in its status bar) and check **Swap Ctrl ↔ Cmd** if desired.
3. Move your cursor past the chosen screen edge to control the other machine!

---

## Build from Source

### Windows (MinGW `gcc` + `windres` + `make`)
```powershell
make
```
Produces `crossmouse.exe`.

### macOS (`clang` + `make`)
```bash
make       # CLI binary: ./crossmouse
make app   # macOS bundle: CrossMouse.app
```

---

## CLI Mode (Optional)

If you prefer running from a terminal without the GUI window:

**Master:**
```bash
./crossmouse --master --edge right --secret mypass
```

**Client:**
```bash
./crossmouse --client --swap-cmd-ctrl
# Or specify the Master IP explicitly:
./crossmouse --client 192.168.1.189 --secret mypass --swap-cmd-ctrl
```

### CLI Options
| Flag | Description |
| :--- | :--- |
| `--master` | Listen for a client and capture local input at `--edge`. |
| `--client [ip\|auto]` | Connect to Master (auto-discovers on LAN if omitted or `auto`). |
| `--edge left\|right\|top\|bottom` | Screen edge on Master that switches to Client (default: `right`). |
| `--offset <-100..100>` | Alignment offset % along the shared edge from center (default: `0`). |
| `--scale <50..200>` | Client relative display scale % (default: `100`). |
| `--port <port>` | TCP/UDP port (default: `24800`). |
| `--secret <psk>` | Pre-shared key for LAN authentication (default: `crossmouse`). |
| `--swap-cmd-ctrl` | Swap `Ctrl` and `Cmd/Win` modifiers between macOS and Windows. |
| `--test-ping` | Run a quick handshake + heartbeat loopback test and exit. |
| `--install-service` | *(Windows, Admin)* Install and start `CrossMouseService` for UAC/Task Manager support. |
| `--uninstall-service` | *(Windows, Admin)* Stop and remove `CrossMouseService`. |
| `-h`, `--help` | Show CLI usage help. |

### Config & Logs
- **Portable Mode:** `~/.crossmouse.conf` (macOS) or `%APPDATA%\crossmouse.conf` (Windows); logs in `/tmp/crossmouse.log` or `%TEMP%\crossmouse.log`
- **Windows Service Mode:** `C:\ProgramData\CrossMouse\crossmouse.conf` and `C:\ProgramData\CrossMouse\crossmouse.log`
