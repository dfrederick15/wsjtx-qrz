# wsjtx-qrz

A small Qt6 tray app that listens for [WSJT-X](https://wsjt.sourceforge.io/wsjtx.html) UDP messages and uploads every logged QSO to your [QRZ.com](https://www.qrz.com) logbook in real time.

![screenshot](docs/screenshot.png)

## Features

- Decodes the WSJT-X UDP protocol and uploads *Logged ADIF* (type 12) records with the QRZ Logbook API (`ACTION=INSERT`)
- Live stats: packets by message type, client IDs, forwarded packets, uploads, duplicates, pending, failures, rejects
- Offline-safe: failed uploads are spooled to `~/.local/state/wsjtx-qrz/pending.adi` and retried; QRZ hard rejects go to `rejected.adi`; duplicates are skipped
- Packet forwarding so GridTracker, JTAlert, etc. can still receive WSJT-X traffic
- Tray icon colored by state (green OK / orange pending or paused / red error), notifications per upload
- Dry-run mode, start hidden, start on login

## Build

Requires Qt 6 (Widgets, Network) and CMake ≥ 3.19.

```sh
sudo apt install qt6-base-dev cmake g++     # Debian/Ubuntu
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DCMAKE_INSTALL_PREFIX=$HOME/.local
cmake --build build -j
cmake --install build
```

## Setup

1. Get your logbook API key from QRZ.com → *Logbook* → *Settings*.
2. Run `wsjtx-qrz --show`, paste the key on the **Settings** tab, and click **Apply**. The key is saved to `~/.config/qrz/logbook.key` (mode 0600).
3. In WSJT-X: *Settings → Reporting → UDP Server* = `127.0.0.1`, port `2237` (the defaults). The app listens there.
4. If another program also needs WSJT-X UDP, point it at a different port and add that port under **Forward packets to** (e.g. `127.0.0.1:2238`).

Other settings live in `~/.config/wsjtx-qrz/wsjtx-qrz.conf`.

## License

MIT
