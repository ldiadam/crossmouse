<img src="assets/icon.svg" width="64" height="64" alt="">

# corssmouse

Lightweight C11 keyboard & mouse sharer across **Windows** and **macOS** over a local network. Either machine can act as **Master** or **Client**.

## Build

### Windows (MinGW `gcc` + `make`)
```powershell
make
```
Produces `corssmouse.exe`.

### macOS (`clang` + `make`)
```bash
make
```
Produces `corssmouse`.

> **macOS Permission Note:** Grant **Accessibility** and **Input Monitoring** permissions to your terminal (or `corssmouse` binary) in **System Settings → Privacy & Security** so macOS allows capturing/injecting input.

## Usage

On the machine with your physical keyboard & mouse (**Master**):
```bash
./corssmouse --master --edge right --secret mypass
```

On the second machine (**Client**):
```bash
./corssmouse --client <MASTER_LAN_IP> --secret mypass --swap-cmd-ctrl
```

### Options
- `--master` — Listen for a client and capture local input when cursor hits `--edge`.
- `--client <ip>` — Connect to the master and inject received input (auto-reconnects).
- `--edge left|right|top|bottom` — Screen edge on Master that transitions to Client (default: `right`).
- `--port <port>` — TCP port (default: `24800`).
- `--secret <psk>` — Pre-shared key for LAN authentication (default: `corssmouse`).
- `--swap-cmd-ctrl` — Swap `Ctrl` and `Cmd/Win` modifiers between Windows and macOS.
- **Panic hotkey (Master):** Press `Ctrl + Alt + Shift + Esc` (`Ctrl + Option + Shift + Esc` on Mac) to force-release focus back to Master.
