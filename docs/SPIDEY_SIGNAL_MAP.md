# SPIDEY Signal Map

SPIDEY Signal Map turns two AI Passport devices into a BLE signal-hunt game.
Each active device broadcasts a small non-connectable manufacturer payload and
simultaneously scans for the other device. No pairing, phone, Wi-Fi, or cloud
service is required.

## Original SPIDEY visual skin

The 240 x 320 screen reuses the original `SPIDEY-TRACKER` PNG artwork instead
of approximating the interface with generic LVGL widgets. The console frame,
top HUD, left ruler, spider/tracking buttons, character, map markers, and boot
logo come from `assets-source/`. They are resized with nearest-neighbor
sampling to preserve the pixel-art edges and embedded as LVGL `RGB565A8`
constants in `main/spidey_assets.c`.

The static road network is drawn underneath that skin. The green original
marker is the local device and the red original marker is the selected peer.
As RSSI gets stronger the peer follows a fixed visual route toward the local
marker and its uncertainty ring shrinks. This motion is a game visualization,
not a measured coordinate or compass direction.

![SPIDEY Signal Map preview](SPIDEY_SIGNAL_MAP_PREVIEW.png)

To regenerate the embedded assets after changing a source PNG:

```powershell
python tools/convert_spidey_assets.py `
  --source assets-source `
  --c-output main/spidey_assets.c `
  --h-output main/spidey_assets.h `
  --preview docs/SPIDEY_SIGNAL_MAP_PREVIEW.png
```

## Interaction

- Open `SPIDEY` from the preserved hardware-demo menu.
- `UP` or `DOWN`: switch the local RED/BLUE team marker.
- Short `OK`: send a visible ping. In the CAPTURE zone it is shown as a capture.
- Long `OK`: stop advertising/scanning and return to the menu.

The peer marker follows a fixed visual route toward the local crosshair as the
signal gets stronger. The ring shrinks to communicate uncertainty. The screen
explicitly says `RSSI / NO BEARING`: ESP32-C3 RSSI estimates proximity and
trend, not a true geographic coordinate or left/right bearing.

## Signal model

The pure-C tracker uses a five-sample median followed by an integer EMA. Zone
changes require a stable candidate and use hysteresis around these nominal
thresholds:

| Zone | Nominal filtered RSSI |
| --- | --- |
| FAR | below -77 dBm |
| CLOSING | -77 through -68 dBm |
| NEAR | -67 through -56 dBm |
| CAPTURE | -55 dBm or stronger |
| LOST | no valid packet for more than 3 seconds |

These defaults must be calibrated outdoors with the actual enclosure, body
position, device orientation, and local 2.4 GHz interference. They are game
zones, not distance measurements.

## Prototype BLE payload

Manufacturer data uses company value `0xFFFF` for this internal prototype:

```text
0..1   company bytes  FF FF
2..5   magic          "SPDY"
6      protocol       1
7      role           0=RED, 1=BLUE
8..11  device id      low 32 bits derived from BLE MAC, little-endian
12..13 ping sequence  little-endian
14     flags          reserved
```

The NimBLE host callback never accesses LVGL. It updates the tracker and radio
snapshot under a mutex; a 250 ms LVGL timer reads that snapshot and refreshes
the page.

## Build

Use ESP-IDF 5.5.3:

```powershell
idf.py set-target esp32c3
idf.py build
```

The configuration selects 8 MB Flash, the large single-app partition, native
USB Serial/JTAG, LVGL RGB565, and NimBLE broadcaster/observer roles.

The v0.2 visual build produced an application image of `0x1277a0` bytes
(1,210,272 bytes). It fits the `0x177000` app partition with `0x4f860` bytes
(21%) remaining. The image arrays are `const` Flash data; they do not reserve a
second full-screen framebuffer in the ESP32-C3's internal RAM. ESP-IDF's size
report shows 138,122 bytes of static DRAM use (42.99%), leaving 183,174 bytes
before runtime heap allocations.

## Required two-device acceptance

1. Flash the same image to both devices and open `SPIDEY` on both.
2. Confirm each device shows a different peer ID and leaves LOST within about
   one second.
3. Walk apart and together; confirm the filtered RSSI changes smoothly and the
   zone does not chatter at a boundary.
4. Press `OK` on one device; the other should show `INCOMING PING!` within one
   advertising interval.
5. Cover, rotate, pocket, and body-block a device to understand RSSI variation.
6. Turn one device off; the other must enter LOST after roughly three seconds.
7. Long-press `OK`, re-enter the page repeatedly, and confirm scanning resumes
   without a reset, watchdog, or steadily declining free heap.
8. Re-run the original Display, Button, Audio, and Battery pages.

Hardware behavior, RF range, and zone thresholds remain unverified until this
checklist is executed on both physical AI Passport devices.
