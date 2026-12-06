# quansheng-bt-kiss

A pocket bridge that turns a **Quansheng UV-K6 (V3) running F4HWN Fusion's
KISS TNC app** into a **Bluetooth LE KISS TNC** for iPhone apps (aprs.fi,
RadioMail, PocketPacket).

```
 iPhone app ◄── BLE (BLE-KISS API, same as Mobilinkd) ──► XIAO ESP32S3 ◄── USB host, CDC-ACM ──► UV-K6 USB-C
 aprs.fi / RadioMail / PocketPacket                        this firmware                          F4HWN KISS TNC app
                                                                                                  1200 bd AFSK on the VFO
```

The radio does the modem work (Bell 202, half duplex, KISS data + TXDELAY +
persistence). The bridge moves KISS bytes between the radio's native USB port
and a BLE GATT service, and keeps the USB link alive through the resets that
RF at key-up causes.

**Status (2026-11-29):** working for APRS in both directions. Assembled
bridges on the radio's USB-C port are found by the aprs.fi iPhone app as a
TNC, receive packets and transmit (reported by W2ASM, including on the
firmware with ACARS mode added). Not yet characterised: USB recovery at
key-up (whether `re` moved), battery life, RadioMail and PocketPacket. ACARS
mode is built into the bridge but waits on the patched radio app; see
[ACARS mode](#acars-mode) and [Open questions](#open-questions).

## Layout

| Path | What |
|---|---|
| `firmware/` | ESP-IDF project for the XIAO ESP32S3 |
| `firmware/components/kiss_core/` | Pure C: KISS codec, SPSC ring buffer, MTU chunking, the byte pump. No ESP-IDF calls, so it is unit tested on the Mac |
| `firmware/main/` | `usb_link` (USB host + recovery), `ble_link` (NimBLE GATT), LED, power |
| `test/host/` | C unit tests (CMake, ASan/UBSan) |
| `test/tools/` | Python bench tools: `ble_tnc.py` (pretend phone), `radio_serial.py` (radio's USB port directly), `acars_web_mock.py` (ACARS page with sample data), pytest |
| `enclosure/` | OpenSCAD case, STLs, [wiring, power design and BOM](enclosure/README.md) |

## Architecture

**BLE side** follows the [BLE-KISS API](https://github.com/hessu/aprs-specs/blob/master/BLE-KISS-API.md):

| | UUID | Properties |
|---|---|---|
| Service | `00000001-ba2a-46c9-ae49-01b0961f68bb` | in the advertisement |
| TX (app → TNC) | `00000002-ba2a-46c9-ae49-01b0961f68bb` | write, write without response |
| RX (TNC → app) | `00000003-ba2a-46c9-ae49-01b0961f68bb` | notify, read |

The name ("W2ASM K6 TNC", `QBK_BLE_NAME`) is in the scan response. One
central at a time. Notifications carry at most ATT MTU − 3 bytes (20 at the
default MTU, 182 on a typical iPhone, capped at 244).

**USB side**: the radio is a full-speed CDC-ACM device, `36B7:FFFF`. The
bridge opens it (or, failing that, any CDC-ACM device), sets a line coding
the radio ignores, and asserts DTR, because the radio only sends while DTR is
up.

**The pump** (`bridge.c`):

- Radio → phone is a byte pipe: 4 kB ring, cut into MTU-sized notifications.
  The phone reassembles. A refused notification is retried, not dropped.
- **Packets heard while no phone is connected are kept** (`QBK_BACKLOG`,
  on by default). With no KISS app subscribed, the stream is cut into whole
  frames and held in 8 kB of RAM, roughly 50 to 100 APRS packets; when it
  fills, the oldest go first, and anything older than 30 minutes
  (`QBK_BACKLOG_MAX_AGE_MIN`, 0 for no limit) is dropped. When an app
  subscribes they are replayed in order, then the live stream resumes on a
  frame boundary. KISS carries no timestamps, so the app shows them as
  heard at that moment. Lost at power-off. Not yet run on hardware.
- Phone → radio is **reassembled into whole KISS frames first**, then written
  to USB one frame per write. The F4HWN app keeps a single host frame: one
  that arrives while another waits for the channel is dropped. So the bridge
  queues up to 8 frames and, by default, spaces data frames by TXDELAY +
  frame time at 1200 bd + 400 ms (`QBK_TX_PACING`). Frames wait in the queue
  while the USB link is down and go out when it returns.
- Buffers hold the spec's worst case (329 bytes all escaped, 660 on the
  wire) several times over in both directions.

**USB recovery** (`usb_link.c`, `cdc_rx_recovery.c`): Espressif's CDC-ACM
host driver stops polling an IN endpoint after a transfer error, so a single
corrupted packet would silence the radio for good.

| Event | Response |
|---|---|
| Transfer `ERROR`, `TIMED_OUT`, `OVERFLOW` on the data endpoint | Flush, clear and resubmit the endpoint in place; re-assert DTR; send a lone FEND to prove the OUT direction |
| `STALL`, or the in-place restart fails | Close and reopen, with backoff if young links keep dying |
| Device leaves the bus (the radio's `re` counter) | Close, wait, reopen, re-assert DTR |
| Endpoint stopped with no error reported | Caught by a once-a-second health check |

`cdc_rx_recovery.c` is F4HWN's shim from the Tab5 K1Viewer, unchanged. It
reads private fields of the driver, so `usb_host_cdc_acm` is pinned to
**2.4.1** exactly.

**LED** (GPIO21): one short flash every 2 s = idle; double flash = radio
only; long flash = phone only; solid = both; flicker = traffic.

Every 15 s the firmware logs counters on UART0 (pads D6/D7, 115200):
frames each way, drops, USB opens/errors/recoveries/reopens.

## ACARS mode

The same bridge can show aircraft ACARS messages on the phone. The decoding
is done by F4HWN's **ACARS RX** overlay app on the radio; the bridge only
carries the result.

```
 UV-K6, ACARS RX app ── USB: SOH..ETX blocks ──► XIAO ESP32S3 ──► Wi-Fi page  http://192.168.4.1/
 (AM, e.g. 131.550 MHz)                                        └─► BLE text lines (Nordic UART)
```

**Radio side (not built or flashed yet).** Stock ACARS RX is screen-only. A
small patch makes it write each block that passed its checksum to USB, as it
was on the air with parity cleared: `SOH mode address[7] ack label[2]
block-id [STX text] ETX|ETB`. The patch is on the local branch
`acars-usb-output` of a checkout of `uv-k1-k5v3-firmware-custom` (ACARS RX
0.3). ACARS RX 0.2 is 3564 of 4096 bytes; a clang estimate puts the patch at
about 65 bytes. Building it needs `arm-none-eabi-gcc` or the repo's Docker
image, neither of which is set up on this Mac. Installing the app on the
radio goes through UV Studio.

**Bridge side (builds; not flashed).** `QBK_ACARS` (on by default):

- Every byte from the radio also goes to an ACARS block parser
  (`kiss_core/acars.c`). KISS traffic is ignored by it and ACARS blocks are
  ignored by KISS, so there is no mode switch: run KISS TNC or ACARS RX on
  the radio and the bridge follows.
- The last 32 messages are kept in RAM.
- **Wi-Fi:** access point `W2ASM-TNC` (open by default; set
  `QBK_WIFI_AP_PASSWORD` for WPA2). Join it and open `http://192.168.4.1/`.
  The page polls every 2 s, newest on top, with a filter box. Optional:
  `QBK_WIFI_STA_SSID` also joins your home network; the address it gets is
  in `/api/status` and the UART log.
- **BLE:** a Nordic UART service sends one text line per message, so any BLE
  terminal app works (connect by name; the advertisement still carries only
  the KISS service UUID).
- **Wi-Fi turns off while a KISS app is connected** over BLE and back on
  when it leaves, so APRS use doesn't pay for the access point.

Work on the page without hardware:
`test/tools/.venv/bin/python test/tools/acars_web_mock.py`, then open
`http://127.0.0.1:8642/`. It serves invented sample messages.

Unknowns: the patched overlay has never been built; the block format is
therefore tested only against my reading of the app's source; Wi-Fi and BLE
share one radio and their coexistence here is untested; the access point
roughly doubles the ESP32's current draw; the label descriptions on the page
are a short list from memory, not an authoritative table; frequency and
signal level are not sent by the radio.

## Time and position for a radio without GPS

A Baofeng DM-1701 running RadioFoundry has no GPS, so its satellite tracker
(Tools > Satellites) and APRS beacons have neither a clock nor a position.
The bridge can supply both.

- **What it sends:** `$GPRMC` (date, time, position) and `$GPGGA`
  (altitude), once a second each, inside KISS SetHardware `N` frames:
  `C0 06 'N' $GP...*hh C0`. That is the format RadioFoundry's host port
  takes (`core/aprs/aprs_host.c`); the radio counts a fix fresh for 60 s
  and forgets it at power-off.
- **Only to that radio:** frames go out only when the USB device is
  1FC9:0094 (RadioFoundry in serial mode). The Quansheng is never sent
  them. `QBK_POSITION_FEED_ANY_RADIO` overrides the check for testing.
- **Clock, best source first:** SNTP when the bridge is on home Wi-Fi
  (`QBK_WIFI_STA_SSID`); else the phone, whose clock the bridge's web page
  posts when it loads and every minute; after that the ESP32's own clock
  carries on. **Nothing is sent until the clock has been set once.** The
  page shows the source and how long ago it was set.
- **Position:** none is compiled into the firmware. It starts unset, and
  the phone sets it on the page with a grid locator or latitude/longitude
  and altitude. It is then kept in NVS until **Clear position** erases it.
  The page is plain HTTP, so a browser will not share the phone's location
  with it. **Nothing is sent until both the clock and a position are set.**
- **Never inside a phone's frame:** the bridge task is the only writer to
  the radio and writes whole KISS frames. Its own frames are fetched only
  when no phone frame is due.
- **Wi-Fi stays on until the clock is set.** Normally Wi-Fi turns off while
  an APRS app is connected; with a DM-1701 attached and no clock yet, it
  stays on so the page can be opened.

On the radio: **Tools > APRS > KISS on USB** on (the host port ignores both
KISS frames and `$` lines without it), and **Settings > Location > Position
source** = Computer (or Auto). Then Tools > Position should show a fix and
Tools > Satellites should stop saying the time is unavailable.

HTTP: `GET /api/timepos`, `POST /api/time?ms=<Unix ms>`,
`POST /api/position?grid=IO91xl&alt=46` (or `lat=`/`lon=`), `?clear=1`,
`?feed=0|1`.

Built and host tested; not yet run against a DM-1701.

### Commands over Bluetooth

An app can do the same without the web page, on the Nordic UART service
(`6E400001-B5A3-F393-E0A9-E50E24DCCA9E`): write text lines to
`6E400002-…`, subscribe to `6E400003-…` for the replies. One command per
line, ended by CR or LF, at most 96 characters; command words in either
case. A line may be split across writes.

| Command | Effect |
|---|---|
| `SET <unix ms> <lat> <lon> <alt m>` | Set the clock, store the position, turn the feed on. Decimal degrees, north and east positive; metres above sea level. E.g. `SET 1796470238000 51.4779 -0.0015 46` |
| `FEED on` / `FEED off` | Start or stop feeding the radio. The clock and the stored position are kept. |
| `CLEAR` | Erase the stored position (feeding stops). |
| `STATUS` | Report state only. |

Every command that worked answers with the same state line, so an app needs
one parser:

```
OK clock=phone age=3 utc=1796470241 pos=set feed=on radio=fed feeding=1 sent=6 usb=1fc9:0094 kiss=0 rx=0 tx=6 batt=? mv=0 up=412 fw=6eeeee0
```

| Field | Meaning |
|---|---|
| `clock` | `unset`, `phone` or `sntp`: where the clock was last set from |
| `age` | seconds since the clock was set |
| `utc` | the bridge's idea of now, Unix seconds; 0 while unset |
| `pos` | `set` or `unset`. The coordinates themselves are not reported |
| `feed` | the setting, `on` or `off` |
| `radio` | `none` (nothing on USB), `fed` (a radio that takes the feed) or `other` |
| `feeding` | 1 while sentences are going to the radio |
| `sent` | sentences handed to the radio since boot |
| `usb` | vendor:product of the attached radio, `0000:0000` for none |
| `kiss` | 1 while a KISS app is subscribed |
| `rx`, `tx` | KISS frames from the radio and to the radio since boot |
| `batt`, `mv` | battery percent and millivolts; `batt=? mv=0` unless `QBK_BATTERY_ADC` is on, which needs an added divider (the XIAO has no battery sense pin) |
| `up` | seconds since boot |
| `fw` | firmware version |

A command that failed answers `ERR <reason>` and changes nothing, e.g.
`ERR bad latitude (-90 to 90)`, `ERR bad time (Unix milliseconds)` (seconds
instead of milliseconds is the usual cause), `ERR unknown command`,
`ERR line too long`.

- Replies are sent between ACARS lines on the same characteristic, never
  inside one. Lines starting `OK ` or `ERR ` are replies; anything else is
  an ACARS line.
- A command is carried out even if the app has not subscribed; it then gets
  no reply.
- The clock is lost at power-off (no battery-backed clock): send `SET` again
  after each power cycle. The position and the feed setting are kept.
- With `QBK_BLE_REQUIRE_ENCRYPTION` the commands need the same paired link
  as the KISS characteristics. Without it, anyone in Bluetooth range can
  send them.
- The service exists only with `QBK_ACARS` on (the default).

The parser is `kiss_core/textcmd.c`, host tested. Built; not yet run on the
board or against a DM-1701.

## Build

### Host tests (Mac, no hardware)

```sh
cmake -S test/host -B test/host/build
cmake --build test/host/build
ctest --test-dir test/host/build --output-on-failure
```

Six suites: NMEA sentences, UTC and grid locators; ACARS block parsing, store and JSON; KISS framing and escaping (including truncated frames, bad
escapes, overflow), the ring buffer (including a two-thread SPSC run of 2 M
bytes), MTU chunking (a worst-case frame split and reassembled at every MTU
from 23 to 517), and the pump end to end with mock USB/BLE.

### Python tools

```sh
python3 -m venv test/tools/.venv
test/tools/.venv/bin/pip install -r test/tools/requirements.txt
test/tools/.venv/bin/python -m pytest test/tools -q
```

### Firmware

Needs ESP-IDF ≥ 5.2 (built here with v5.3.5 at `~/esp/esp-idf`).

```sh
source ~/esp/esp-idf/export.sh
cd firmware
idf.py set-target esp32s3      # first time only
idf.py build
idf.py -p /dev/cu.usbmodem101 flash
```

After the first flash the XIAO's USB-C port becomes the **host** port for the
radio, so it no longer shows up as a serial port on the Mac. That is
expected. To reflash: hold **BOOT**, tap **RESET** (or plug in while holding
BOOT), then flash. The console is on UART0, not USB.

Options are under `idf.py menuconfig` → *Quansheng BT KISS bridge*: device
name, encryption requirement, generic-CDC fallback, DTR refresh, TX pacing,
idle deep sleep (off by default; no wake source, power-cycle to wake),
battery ADC (off by default; the plain XIAO has no sense pin).

**Antenna:** the plain XIAO ESP32S3 has only the U.FL connector. Seeed's
wiki describes no onboard antenna and no RF switch, so there is nothing to
select in software (unlike the XIAO ESP32C6). Always fit the antenna.

## Bench-test procedure

Work outward from the radio, staying off the air until the last step.

1. **Radio alone, on the Mac.** VFO on a quiet frequency, low power. Start
   the KISS TNC app and press **3**: the status bar must read `RX ONLY`.
   Plug the radio into the Mac.
   ```sh
   test/tools/.venv/bin/python test/tools/radio_serial.py
   ```
   Press **2** on the radio: a test frame should print. Tune to 144.390 MHz
   and watch real packets decode.
2. **Host → radio, still RX ONLY.**
   ```sh
   test/tools/.venv/bin/python test/tools/radio_serial.py --send --transmit
   ```
   Nothing is transmitted; the radio's `drop N` line goes up by one. Without
   `--transmit` both tools only print the frame they would send.
3. **Bridge alone.** Power the XIAO. One short flash every 2 s.
   ```sh
   test/tools/.venv/bin/python test/tools/ble_tnc.py --scan
   ```
   It should list `W2ASM K6 TNC`. Run it without `--scan` to connect: the
   LED changes to a long flash and the tool prints the negotiated chunk size.
4. **Bridge + radio, RX ONLY.** Connect the radio (bridge in RUN, so VBUS
   is live). LED goes solid once the phone side is connected too. Press **2**
   on the radio: the frame appears in `ble_tnc.py`. Then
   `ble_tnc.py --send --transmit` and watch `drop N` rise. Add `--chunk 20`
   to force the frame across several BLE writes. Watch line 5 of the radio's
   screen: `to`, `ov` and `re` should all stay where they are.
5. **Phone app.** Close `ble_tnc.py` (one central at a time). In aprs.fi,
   choose the bridge in its TNC settings (it should be listed by name). Still RX ONLY: received packets should
   appear on the map and a beacon should bump `drop N`.
6. **On the air.** Fit the ferrite at the radio end. Low power, antenna away
   from the cable, a frequency you may use. Press **3** to leave RX ONLY and
   send one beacon. **Watch `re`.** If it goes up, RF is resetting the
   radio's USB: the bridge should reopen within a second or two (LED drops to
   the long flash and returns to solid) and the next beacon should still go
   out. More turns through the ferrite, a shorter cable, or more distance to
   the antenna until `re` stays put.

If you have a USB-UART adapter, put it on D6/D7 during steps 4–6: the
`recov` and `reopen` counters tell you which recovery path ran.

## Troubleshooting

**Works on USB power, not on battery; LED flashes for a while, then stops;
no Bluetooth.** The cell is flat. A LiPo is empty at about 3.0 V, and below
that the XIAO cannot hold its 3.3 V rail: the chip starts, the radio's
current burst pulls the voltage down, and it resets before it ever
advertises. A reading of 2.6 V at the battery pads is this case (first
seen 2026-12-05). Charge it over USB with the switch in the position that
connects the cell to the board (ON, or CHARGE with the boost wiring); the
XIAO charges slowly, so allow 6 to 10 hours. If the cell does not come back
above 3.0 V within an hour, or is puffy or warm, replace it. If the cell
reads healthy with the switch off but low with it on, look for a bad joint
between cell and board.

The firmware cannot see the battery on a plain XIAO, so it runs the cell
down until it drops. With the Wi-Fi access point on, a 500 mAh cell lasts
roughly 4 hours (estimate, not measured).

**The bridge does not show up on the Mac's USB.** Expected while the
firmware runs: its USB port is a host port. It still charges. To flash,
hold BOOT while plugging in.

### Queued firmware ideas (not built)

- Low-battery shutdown at about 3.3 V, with the level shown on the page.
  Needs a two-resistor divider from the cell to a spare ADC pin.
- Wi-Fi off by default on battery, or off after a few minutes with nobody
  joined. The access point roughly doubles the draw.
- Turn on the idle deep sleep by default (`QBK_IDLE_SLEEP_MIN`).
- A way to switch the 5 V boost (USB VBUS) off for radios that do not need
  it, such as the DM-1701. Needs the boost's enable pin on a GPIO.

## Open questions

Things I could not settle without hardware or a measurement, most important
first.

1. **VBUS power design.** How much current the K6 pulls from VBUS decides
   whether a current-limited load switch is needed and how long a 600 mAh
   cell lasts (about 80 minutes if the radio really takes 200 mA). The load
   switch also shares its limit with the XIAO. See
   [enclosure/README.md](enclosure/README.md#what-the-radio-draws-is-the-open-question).
2. **Battery dimensions.** `X00530TG7V` is not a cell size and no listing
   turned up. The case uses a 30 × 50 × 6 mm placeholder. Measure it.
3. **Does a plain C-to-C cable enumerate the radio?** Expected yes (VBUS is
   forced, data is plain USB 2.0), untested.
4. **What does the radio's USB do while it transmits?** The KISS app masks
   interrupts while the bits play. If its USB stops answering for that
   second or two, every transmission will trip the endpoint-error path, and
   in-place recovery becomes the normal case, not the exception. The bench
   log will show it (`err`/`recov` rising with each TX and `re` not).
5. **Does the pinned recovery shim behave on ESP-IDF 5.3.5?** F4HWN runs it
   on IDF 5.5. It compiles here and the endpoint flush/clear API is the
   same, but it has not been exercised.
6. **TX pacing.** The air-time estimate cannot see how long the radio waits
   for a clear channel. On a busy channel a second queued frame can still
   arrive early and be dropped (`drop N` on the radio). APRS beacons are one
   frame, so this mostly matters for RadioMail/Winlink-style traffic.
7. **App behaviour.** The spec is silent on pairing and on write type. The
   firmware accepts both write types and runs unencrypted by default, like
   the reference TNCs. Not yet verified against aprs.fi, RadioMail or
   PocketPacket. RadioMail in particular expects connected-mode AX.25
   timing that a one-frame-at-a-time 1200 bd TNC may not meet.
8. **Open BLE link.** Unencrypted means anyone in range who speaks KISS can
   key your radio. `QBK_BLE_REQUIRE_ENCRYPTION` turns on Just Works bonding;
   try it once the plain link works with your apps.
9. **Antenna placement.** The FPC sits on the lid above the boost module and
   the XIAO, 5 mm sideways from the cell. Fine for a phone a metre away,
   probably; not measured.
10. **Sleep.** USB host mode rules out light sleep, so idle draw is the
    radio's VBUS load plus roughly 40–80 mA for the ESP32. The only saving
    implemented is deep sleep after N idle minutes with nothing connected.
11. **LED positions** on the XIAO are not dimensioned in Seeed's docs; the
    lid window covers the whole USB end of the board.

## Credits and licence

GPL-3.0-or-later. `firmware/main/cdc_rx_recovery.[ch]` and the recovery
sequence in `usb_link.c` come from Armel F4HWN's
[uv-k1-k5v3-firmware-custom](https://github.com/armel/uv-k1-k5v3-firmware-custom)
(`tools/m5stack/tab5-k1viewer`). The BLE profile is Heikki Hannikainen's
BLE-KISS API. The power wiring and the XIAO measurements come from Pocket
Cat.
