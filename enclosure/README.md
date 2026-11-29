# Enclosure, power and wiring

![Exploded render: base with battery bay on the left, electronics column on
the right, lid above](preview.png)

`k6_tnc_case.scad` is parametric; `k6_tnc_base.stl` and `k6_tnc_lid.stl` are
exports of the defaults (62.9 × 54.2 × 10.8 mm outside). **The defaults
include unmeasured placeholders, so treat the STLs as a fit check, not a
final print.**

## Compact case (`k6_compact_case.scad`)

![Exploded render of the compact case: cell on one side, XIAO and switch on
the other, lid with two screws](compact_preview.png)

For the parts in hand: XIAO ESP32S3, **602535** cell (25 × 37 × 6 mm), one
**SS12F15** slide switch, the stock FPC antenna. Dimensions are the measured
ones from the Pocket Cat case.

| | Outside size | Files |
|---|---|---|
| No boost module | **58.1 × 42.3 × 10.2 mm** | `k6_compact_base.stl`, `k6_compact_lid.stl` |
| With TPS61023 boost (`boost=true`) | 58.1 × 53.7 × 10.2 mm | `k6_compact_boost_base.stl`, `k6_compact_boost_lid.stl` |

Pocket Cat is 59.2 × 47.2 × 18.9 mm, so this is a little over half the
thickness and about half the volume.

**v2, after the first print.** The self-tapping screw bosses twisted off and
the XIAO's snap tab broke, so both were replaced:

- **Screws: 2 × M3 × 6, heads sunk flush, into captive M3 nuts.** The lid
  has a 6.4 mm counterbore, 3.1 mm deep, for each head: a socket-cap head
  sits flush, pan and button heads sit just below the surface. Under each
  counterbore the lid carries a cup that hangs 2.4 mm into the case and
  meets a shortened boss. Each nut presses into a hex pocket in the
  underside (3.6 mm deep, so the nut seats 1.2 mm up and nothing shows).
  The hole through the boss is 3.4 mm clearance, so the screw never cuts
  plastic. **Length matters:** M3 × 6 threads right through the nut and
  stays inside; M3 × 8 pokes about 1 mm out of the bottom; × 10 about 3 mm.
- **XIAO cradle with no flexing parts.** Thick side rails, one fused to the
  side wall and the other to a screw boss, with rigid lips over the board's
  two rear corners. The USB opening is now a slot open at the top.
  1. Lower the board in flat, pushed fully forward so the connector pokes
     out through the slot.
  2. Slide it back 1.6 mm until it stops. The rear corners are now under
     the lips.
  3. Fit the lid. Two tongues on the lid drop into the gap in front of the
     board, so it cannot slide forward again, and a bar between them sits
     over the connector.

Unchanged from v1:

- One USB-C opening on one end, the switch knob on the other.
- Cell and electronics side by side so the case stays 10 mm thin. The
  antenna goes in a recess in the lid over the electronics, not the cell.
- The switch frame hangs on two pegs through its mounting holes and is
  fixed with a drop of CA glue. If the pegs snap too, tell me and I'll
  switch to a clamp.
- The LEDs are under the antenna and behind the lid tongues, so they only
  show through translucent or natural filament.

**Printing for strength:** 3 or more perimeters and 4 top/bottom layers
matter more than infill for parts this small. PETG is much less brittle
than PLA for the pegs and lips.

**Unverified:** the nut pocket fit (5.6 mm across flats; adjust `nut_af` if
the nut is loose or won't go in), the 0.5 mm lips' hold on the board, the
switch hole pitch (14.4 mm) and knob travel (3.0 mm).

### Wiring without a boost module

```
 cell + ── switch common      switch throw ── XIAO BAT+
 cell − ───────────────────────────────────── XIAO BAT−
 (the switch's other throw stays empty: that position is OFF)
```

Charge by plugging USB-C into a charger **with the switch ON**; in OFF the
cell is disconnected from the charger.

**Check this before committing to the no-boost case:** without a boost
module nothing puts 5 V on the USB-C port. Your working bridge was built
with RUN and CHARGE positions, which is the boost wiring. Whether the radio
talks over USB with no 5 V on the cable is untested. Quick test with the
existing bridge: in the CHARGE position (boost off) with the radio plugged
in, see whether the KISS app still shows **USB** and packets flow. If yes,
print the small case. If no, print the `boost` variant and wire it as in the
table above (one SPDT then gives RUN and CHARGE, with no OFF).

## Measure before printing

| Parameter | Default | Status |
|---|---|---|
| `bat_w`, `bat_l`, `bat_t` | 30 × 50 × 6 | **Placeholder.** `X00530TG7V` is an Amazon label code, not a cell size, and I found no listing or datasheet for it. Measure the cell including its protection PCB and tape. If the wrap is printed 602248, expect about 6 × 22 × 48. |
| `sw_*` | SS12F15G5 | Dimensions from the Pocket Cat BOM (frame 19.8 mm, knob 3 × 3 mm). `sw_travel` is a guess. A 1P3T switch (below) needs its own numbers. |
| `pcb_*`, `usbc_*` | 17.7 × 21.1 × 1.2, USB-C 9.0 × 3.2, 2.9 overhang | Seeed quotes 21 × 17.8 mm; the finer figures were measured for the Pocket Cat case, which has been printed around the same board. |
| LED window | full board width, 6.5 mm long, 0.5 mm skin | Seeed's docs don't dimension the LED positions, so the window covers the whole USB end of the board. Print the lid in natural or translucent PETG. |
| `otg_*` (only with `usb_a=true`) | 15.5 × 8 × 26 | **Placeholder** for a rigid USB-C-male to USB-A-female OTG adapter. |

```sh
openscad -D 'part="base"' -o k6_tnc_base.stl k6_tnc_case.scad
openscad -D 'part="lid"'  -o k6_tnc_lid.stl  k6_tnc_case.scad
openscad -D 'part="base"' -D bat_w=22 -D bat_l=48 -o base.stl k6_tnc_case.scad
```

Options: `usb_a=true` adds a 25 mm nose that captures a rigid OTG adapter
and presents a USB-A socket (case becomes 79.4 mm long and 12.7 mm tall);
`second_switch=true` cuts a second switch slot in the side wall.

## Layout

```
          +Y end: USB-C to the radio
   ┌───────────────────────────┬─────┬──────────────────┐
   │                           │ ◎   │  ┌────────────┐  │
   │                           │boss │  │ XIAO       │══╪══ USB-C
   │      LiPo cell            │     │  │ ESP32S3    │  │   (LED window in
   │      (placeholder         │wire │  └──────┬─────┘  │    the lid above)
   │       30 × 50 × 6)        │chan-│   U.FL pigtail   │
   │                           │nel  │  ┌────────────┐  │
   │                           │     │  │ 5 V boost  │  │   FPC antenna on
   │                           │ ◎   │  └────────────┘  │   the lid, over
   │                           │boss │  [ slide switch ]│   this column
   └───────────────────────────┴─────┴────────╥─────────┘
          −Y end                            knob
```

- The antenna sits in a 0.4 mm recess on the lid's inner face over the
  electronics column, with the 5.5 mm wire channel between it and the cell's
  foil. It is still above the boost module and the XIAO's shield can; that is
  a compromise, see open questions.
- Two M3 × 8 countersunk screws go through the lid into bosses in the wire
  channel (2.5 mm pilot holes, self-tapping; set `boss_hole_d=4.0` for
  heat-set inserts).
- The XIAO drops into corner rails on 2 mm ledges, component side up; two
  posts on the lid hold it down. The USB-C mouth is 0.3 mm behind the outer
  wall face.
- Boost module (and a load-switch board if fitted) sit on foam tape in the
  bay between the XIAO and the switch. The switch frame is glued against the
  −Y wall between two cheeks.

## The host-power problem

Two facts about the XIAO ESP32S3 shape everything here:

1. **Its USB-C port never sources 5 V on its own.** Seeed: "When you use
   battery power, there will be no voltage on the 5V pin." The radio is a
   bus-powered USB device and will not enumerate without VBUS.
2. **USB D+/D− exist only on the USB-C connector**, not on the castellated
   pins. So the radio has to plug into the XIAO's own USB-C port.

The way out is that the XIAO's `5V` pin *is* the connector's VBUS (Seeed's
pin map: "5V | VBUS | Power Input/Output"). Feed 5 V into that pin from a
boost converter and the same 5 V appears on the USB-C connector for the
radio, while the XIAO runs from it too. Pocket Cat (the FT-891/QMX bridge on
the same board) is built this way.

Two consequences:

- **Never have the battery on `BAT+` and the boost on `5V` at the same
  time.** The XIAO's charger sees the boost as a wall charger and charges
  the cell from the cell: a loss loop that drains the battery and never
  ends. The wiring below makes that state impossible.
- **Never plug a charger or a computer into the USB-C port while the boost
  is running**: two 5 V sources on one rail. In CHARGE the boost is
  unpowered, so that position is also the reflash position.

### What the radio draws is the open question

The radio's descriptor asks for 200 mA, but the same connector charges the
radio's battery, and a 600 mAh bridge cell should not be charging a 1600 mAh
radio pack. **Measure it first** (USB power meter between a 5 V supply and
the radio, KISS TNC app running, radio battery both low and full). Then:

| Measured VBUS draw | Do |
|---|---|
| ≤ ~250 mA | Nothing extra. Boost straight to the `5V` pin. |
| More, but it drops when the radio's battery is full | Simplest: start with a charged radio. |
| More, always | Put a current-limited load switch (TPS2553-class, limit set to 300–500 mA) between the boost and the `5V` pin. |

One caveat on the load switch that I can't resolve on paper: the XIAO and
the radio share the VBUS node, so when the limiter folds back, the XIAO's
supply sags with it. Whether the radio's charger backs off gracefully or the
pair brown-outs has to be seen on the bench. Until then the load switch is
optional and the case only reserves floor space for it.

Rough runtime, 600 mAh cell, boost at ~85 %: XIAO with BLE connected ≈ 0.4 W
plus a radio at 200 mA ≈ 1 W gives about 1.6 W at the cell, roughly **80
minutes**. If the radio draws only tens of mA when its own battery is full,
several hours. That number is why the measurement matters.

## Wiring

Recommended: one **1P3T slide switch** (three positions, CHARGE – OFF – RUN,
middle throw left unconnected) so one actuator gives all three states and the
forbidden state cannot be selected.

```
                         1P3T slide switch
                        ┌───────────────────┐
   LiPo  + ─────────────┤ common            │
   3.7 V                │   pos 1 (CHARGE) ─┼──────────────► XIAO BAT+
   600 mAh              │   pos 2 (OFF)     │  (not connected)
         − ──┬──────────│   pos 3 (RUN) ────┼──► boost VIN
             │          └───────────────────┘       │
             │                               ┌──────┴───────┐
             │                               │ TPS61023     │
             ├──────────────────────────────►│ GND     5V ──┼──►(A)
             │                               │ EN ── VIN    │
             │                               └──────────────┘
             │
             │      (A) ──► [ optional load switch, 300–500 mA limit ] ──► XIAO 5V pin
             │                                                            (= USB-C VBUS)
             ├─────────────────────────────────────────────────────────► XIAO GND
             └─────────────────────────────────────────────────────────► XIAO BAT−

   XIAO U.FL ── pigtail ── FPC antenna (lid recess)

   XIAO USB-C ══ short USB-C to USB-C cable, clip-on ferrite at the
                 radio end, 2–4 turns ══ UV-K6 USB-C
        (or: USB-C male → USB-A female OTG adapter, then an A-to-C cable)
```

| # | From | To | Notes |
|---|---|---|---|
| 1 | Cell + | Switch common | Cut the JST plug off, or keep a JST-PH pigtail so the cell is removable |
| 2 | Switch CHARGE throw | XIAO `BAT+` (pad under the board) | Seeed: the pad nearer the USB port is negative, the one away from it positive. Check with a meter |
| 3 | Switch RUN throw | Boost `VIN` | |
| 4 | Cell − | Boost `GND`, XIAO `BAT−`, XIAO `GND` | Star at the boost GND pad |
| 5 | Boost `5V` | XIAO `5V` pin | Through the load switch if fitted |
| 6 | Boost `EN` | Boost `VIN` | Clones may lack the pull-up |

| Switch | State |
|---|---|
| OFF | Cell isolated. True off. |
| RUN | Boost powers the XIAO and puts 5 V on USB-C for the radio. Cell is not on `BAT+`, so no charge loop. |
| CHARGE | Cell on `BAT+`, boost dead. Unplug the radio, plug a charger or the Mac into USB-C to charge (red LED) or reflash. The XIAO also runs in this position. |

Twist the pairs (cell leads, boost input, boost output) and keep them short:
the boost runs PFM at this load and is a broadband noise source next to a
receiver.

**Alternative with parts on hand:** two SS12F15G5 SPDT switches, S1 master
on/off in the cell's + lead and S2 selecting RUN/CHARGE, exactly as in
Pocket Cat's `enclosure/WIRING.md`. Use `second_switch=true`.

**Seeed's diode note.** The wiki asks for a diode between an external 5 V
source and the `5V` pin. It protects the external source when USB is also
plugged in. Here the RUN/CHARGE switch does that job, and a diode would cost
0.3 V of VBUS that the radio needs. I left it out deliberately; add a
Schottky if you ever expect to plug a charger in while in RUN.

### Cable to the radio

Both ends are USB-C sockets and both are "devices" as far as their CC
resistors go, so nothing negotiates: VBUS is simply present because the
boost drives it, and USB 2.0 data runs on D+/D−. A plain USB-C to USB-C
cable with data lines should work, as it does for Pocket Cat's QMX. I have
not tested that against the K6: if the radio does not enumerate (bridge LED
stays on the single or long flash), try the OTG adapter plus an A-to-C
cable, and check the cable is not charge-only.

Keep the cable short, and fit the ferrite at the radio end. F4HWN's own
notes say the link drops at key-up without it, even on low power.

### Battery voltage (optional)

The plain XIAO ESP32S3 has no battery sense pin (Seeed, "Battery Usage").
To get a reading, add two equal resistors (220 kΩ–1 MΩ) from the **switch
common** (cell +) to GND, midpoint to pad `D0/A0` (GPIO1), 100 nF across the
lower one, then enable `QBK_BATTERY_ADC` in `idf.py menuconfig`. The
firmware then exposes the standard Battery Service. Under load the reading
sags, so treat it as a hint. (The XIAO ESP32S3 *Plus* has this divider built
in on GPIO10.)

## Bill of materials

| Qty | Item | Notes |
|---|---|---|
| 1 | Seeed Studio XIAO ESP32S3 | Plain version. U.FL only, no onboard antenna |
| 1 | 2.4 GHz FPC antenna, U.FL | Ships with the XIAO; ~37 × 18 mm |
| 1 | LiPo 3.7 V 600 mAh (`X00530TG7V`) | **Measure it.** Confirm it has a protection PCB |
| 1 | TPS61023 5 V boost module | Adafruit MiniBoost 5V (product 4654) or clone, 17.8 × 11.3 mm, no header |
| 1 | Slide switch, 1P3T | Or 2 × SS12F15G5 SPDT for the two-switch wiring |
| 0–1 | Current-limited load switch, 300–500 mA | TPS2553-class breakout. Only if the radio's draw calls for it |
| 1 | USB-C to USB-C cable, USB 2.0 data, ≤ 30 cm | Or USB-C-male to USB-A-female OTG adapter + A-to-C cable |
| 1 | Clip-on ferrite, **type 31** | Large enough for 2–4 turns of the cable. Fair-Rite's 0431-series round-cable snap-its are the usual choice: 0431164281 (≈6 mm bore, 1–2 turns of thin cable) or 0431167281 (≈13 mm bore, 3–4 turns). **Check the bore against your cable in the datasheet; I'm quoting those numbers from memory.** |
| 2 | M3 × 8 countersunk screws | Self-tap into the bosses |
| 2 | Resistor 220 kΩ + 1 × 100 nF | Optional battery divider |
| — | 26–28 AWG silicone wire, foam tape, CA glue, Kapton | |
| ~20 g | PETG, natural/translucent for the lid | No supports. Lid prints outer face down |

To flash after assembly you can still use the USB-C port (CHARGE position;
hold BOOT while plugging in if the firmware is already running, because the
running firmware turns the port into a host port).
