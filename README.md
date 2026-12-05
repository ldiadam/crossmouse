<img src="assets/icon.svg" width="64" height="64" alt="">

# crossmouse

Lightweight C11 keyboard & mouse sharer across **Windows** and **macOS** over a local network. Either machine can act as **Master** or **Client**.

## Build

### Windows (MinGW `gcc` + `make`)
```powershell
make
```
Produces `crossmouse.exe`.

### macOS (`clang` + `make`)
```bash
make        # CLI binary: crossmouse
make app    # macOS app bundle: CrossMouse.app
```
Produces `crossmouse` (and `CrossMouse.app` with `make app`).

> **macOS Permission Note:** Grant **Accessibility** and **Input Monitoring** permissions to `CrossMouse.app` (or your terminal app) in **System Settings → Privacy & Security** so macOS allows capturing/injecting input. Double-clicking `CrossMouse.app` launches the menu bar icon (`CM`) in the top-right.

## Usage

### GUI Mode (Tray / Menu Bar)
Double-click `crossmouse.exe` (Windows System Tray) or `CrossMouse.app` (macOS Menu Bar `CM` icon) to switch between **Master** / **Client**, pick the screen edge, and toggle **Swap Ctrl ↔ Cmd** without using the terminal.

### CLI Mode
On the machine with your physical keyboard & mouse (**Master**):
```bash
./crossmouse --master --edge right --secret mypass
```

On the second machine (**Client**):
```bash
./crossmouse --client --swap-cmd-ctrl
# Or specify the Master IP explicitly:
./crossmouse --client <MASTER_LAN_IP> --secret mypass --swap-cmd-ctrl
```

### Options
- `--master` — Listen for a client and capture local input when cursor hits `--edge`.
- `--client [ip|auto]` — Connect to the master (auto-discovers on LAN if omitted or `auto`).
- `--edge left|right|top|bottom` — Screen edge on Master that transitions to Client (default: `right`).
- `--port <port>` — TCP/UDP port (default: `24800`).
- `--secret <psk>` — Pre-shared key for LAN authentication (default: `crossmouse`).
- `--swap-cmd-ctrl` — Swap `Ctrl` and `Cmd/Win` modifiers between Windows and macOS.
- **Clipboard Sync:** Plain UTF-8 text clipboard syncs automatically when focus crosses between Master and Client.
- **Panic hotkey (Master):** Press `Ctrl + Alt + Shift + Esc` (`Ctrl + Option + Shift + Esc` on Mac) to force-release focus back to Master.
