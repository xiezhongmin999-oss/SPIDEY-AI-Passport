# SPIDEY Signal Map v0.3

SPIDEY Signal Map turns two AI Passport devices into a physical signal-hunt
game. Both devices run the same firmware. Bluetooth LE supplies the proximity
signal and one-shot ping, while ESP-NOW carries push-to-talk voice. It does not
need a phone, router, cloud service, account, or pairing step.

## Final 240 x 320 interface

The final artwork in `assets-source/` is embedded at its submitted pixel size.
The firmware does not stretch the PNG files. The outer frame is exactly
240 x 320, and the four `21_new_sighting` frames are all 111 x 59. The road
network between the skin elements is drawn by LVGL, so it can move the remote
marker without distorting the original artwork.

The green marker represents the local device. The red marker represents the
currently tracked device. As filtered RSSI becomes stronger, the red marker
follows a fixed route toward the green marker and its uncertainty ring shrinks.
This is a game visualization of proximity, not a real map coordinate or compass
direction.

![SPIDEY Signal Map v0.3 preview](SPIDEY_SIGNAL_MAP_PREVIEW_V03.png)

To regenerate the embedded images after replacing a final-size PNG:

```powershell
python tools/convert_spidey_assets.py `
  --source assets-source `
  --c-output main/spidey_assets.c `
  --h-output main/spidey_assets.h `
  --preview docs/SPIDEY_SIGNAL_MAP_PREVIEW_V03.png
```

The converter rejects an outer frame that is not exactly 240 x 320 and rejects
animation frames whose dimensions do not match. This prevents accidental UI
stretching from returning later.

## Controls

Both devices must open the `SPIDEY` page from the hardware-demo menu.

| Physical input | SPIDEY behavior |
| --- | --- |
| Short `UP` | Toggle BGM1 on or muted. When enabled, BGM1 loops only while another device is detected. Its volume rises as filtered RSSI becomes stronger and falls as RSSI becomes weaker. |
| Hold `DOWN` | Pause local music and transmit microphone audio by ESP-NOW for as long as the button remains held. Release to stop transmitting and resume listening. |
| Short `OK` | Increment the BLE ping sequence and immediately refresh advertising. A receiving device plays BGM2 once and shows the four-frame `NEW SIGHTING` animation. |
| Long `OK` | Stop the SPIDEY page and return to the menu. |

BGM is muted each time the page is opened. Audio priority is:

```text
push-to-talk voice > BGM2 notification > BGM1 proximity loop
```

If voice interrupts BGM2, the BGM2 sample position and animation frame pause
together and resume afterward. An incoming ping also dismisses the boot logo so
the notification is not hidden behind it.

## Audio assets

`audio-source/bgm1.mp3` and `audio-source/bgm2.mp3` are converted to Flash-only
16 kHz, signed 16-bit, mono PCM arrays:

| Asset | Decoded samples | Duration |
| --- | ---: | ---: |
| BGM1 | 225,056 | 14.066 s |
| BGM2 | 41,680 | 2.605 s |

The source files can be regenerated with FFmpeg, or with the included Windows
Media Foundation decoder when the available FFmpeg build cannot decode MP3.
PCM is read directly from Flash; only a 20 ms working frame is kept on the task
stack.

Voice uses 20 ms frames at 16 kHz. Each 320-sample PCM frame is compressed to
160 bytes with IMA ADPCM and put in an ESP-NOW broadcast packet below the
250-byte payload limit. The receive queue holds at most ten frames.

## Wireless behavior and limitations

### BLE proximity and ping

Each active device broadcasts a non-connectable manufacturer payload and scans
simultaneously. The tracker applies a five-sample median and integer EMA, then
uses hysteresis around these nominal zones:

| Zone | Nominal filtered RSSI |
| --- | --- |
| FAR | below -77 dBm |
| CLOSING | -77 through -68 dBm |
| NEAR | -67 through -56 dBm |
| CAPTURE | -55 dBm or stronger |
| LOST | no valid packet for more than 3 seconds |

RSSI is affected by body blocking, antenna orientation, enclosure, weather,
walls, and other 2.4 GHz traffic. It estimates proximity and trend only; it
cannot reveal a true left/right bearing or a reliable distance in metres.

The prototype BLE manufacturer payload is:

```text
0..1   company bytes  FF FF
2..5   magic          "SPDY"
6      protocol       1
7      role           0=RED, 1=BLUE (reserved visual identity)
8..11  device id      low 32 bits derived from BLE MAC, little-endian
12..13 ping sequence  little-endian
14     flags          reserved
```

The receiver establishes a baseline whenever it starts tracking a device. A
ping animation is triggered only by a later sequence change from the same
device. Losing the peer or switching peer IDs resets that baseline, preventing
an old sequence from creating a false `NEW SIGHTING` event.

### ESP-NOW push-to-talk

Voice is broadcast unencrypted on fixed Wi-Fi channel 6. There is intentionally
no binding or pairing in v0.3. Any nearby unit running compatible firmware can
receive the ping and voice traffic, and three or more units can interfere with
one another. Treat this as an outdoor game prototype, not a private intercom.

Bluetooth LE and Wi-Fi share the ESP32-C3 2.4 GHz radio. Range and audio
continuity therefore require real-device testing; RSSI updates can become less
regular during sustained voice transmission.

## Build and memory budget

Use ESP-IDF 5.5.3:

```powershell
idf.py set-target esp32c3
idf.py build
idf.py size
```

`sdkconfig.defaults` selects the ESP32-C3, 8 MB Flash, native USB Serial/JTAG,
NimBLE broadcaster/observer roles, and a 24 KB LVGL pool. `partitions.csv`
provides one 4 MB factory application partition because the embedded final UI
and PCM assets no longer fit the original app partition.

The v0.3 pre-hardware build uses approximately 177 KB of static D/IRAM (55.1%)
and 2.36 MB of Flash image data. Static D/IRAM has approximately 144 KB left
before Wi-Fi, BLE, LVGL objects, task stacks, and other runtime allocations.
Only an on-device heap reading can confirm the final runtime margin.

## Required two-device acceptance

1. Flash the exact same v0.3 firmware package to both devices.
2. On both devices, open `SPIDEY`; confirm the 23logo boot mark is not stretched.
3. Confirm each screen leaves the lost state after the other device appears and
   that the red marker moves smoothly as the devices approach or separate.
4. Short-press `UP`; confirm BGM1 loops, gets louder nearby, gets quieter farther
   away, and toggles back to mute without restarting the device.
5. Hold `DOWN` on device A and speak. Confirm BGM pauses and device B plays the
   voice with acceptable delay. Repeat from B to A, then test release behavior.
6. Short-press `OK` on A. Confirm B plays BGM2 exactly once and displays all four
   `NEW SIGHTING` frames. Repeat from B to A.
7. During BGM2, send voice from the other device. Confirm voice takes priority
   and the BGM2/animation pair resumes in sync afterward.
8. Turn one device off. Confirm the other enters the lost state after about
   three seconds and BGM1 becomes silent.
9. Long-press `OK`, re-enter `SPIDEY`, and repeat several times. Confirm there is
   no reset, watchdog, stale audio, delayed voice backlog, or steadily declining
   free heap.
10. Re-run the original Display, Button, Audio, and Battery demo pages.

Display appearance, microphone level, speaker loudness, BLE range, ESP-NOW
range, RF coexistence, and runtime heap remain unverified until this checklist
is completed on both physical AI Passport devices.
