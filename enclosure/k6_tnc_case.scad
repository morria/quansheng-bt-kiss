// SPDX-License-Identifier: GPL-3.0-or-later
// =====================================================================
// Quansheng UV-K6 BLE KISS bridge enclosure
//
//   XIAO ESP32S3 + LiPo + 5 V boost + slide switch + FPC antenna on the lid
//
// Modelled in ASSEMBLED coordinates (base floor at z = 0, USB-C on the +Y
// end). The lid is flipped only for export.
//
//   openscad -D 'part="base"' -o k6_tnc_base.stl k6_tnc_case.scad
//   openscad -D 'part="lid"'  -o k6_tnc_lid.stl  k6_tnc_case.scad
//
// Parameters marked PLACEHOLDER are NOT measured. Measure the part, set the
// value, re-export. Units: mm. OpenSCAD 2021.01 or later.
// =====================================================================

/* [Part] */
part = "assembly";   // base | lid | assembly | exploded

/* [Battery: PLACEHOLDER, measure yours] */
// Part "X00530TG7V" is an Amazon label code, not a cell size; no datasheet
// found. 30 x 50 x 6 is an envelope guess for a 600 mAh pouch. (A cell
// marked 602248 would be 6.0 x 22 x 48 by the usual naming convention.)
bat_w = 30;        // PLACEHOLDER  across X
bat_l = 50;        // PLACEHOLDER  along Y, including the protection PCB
bat_t = 6;         // PLACEHOLDER  thickness
bat_fit = 0.5;     // clearance per side in X and Y
bat_swell = 1.0;   // headroom above the cell (pouch cells swell with age)

/* [Board: Seeed XIAO ESP32S3] */
// Seeed quotes 21 x 17.8 mm. The finer figures below are the ones measured
// for the Pocket Cat case (same board), which has been printed and fitted.
pcb_w = 17.7;      // across X
pcb_l = 21.1;      // along Y
pcb_t = 1.2;
pcb_fit = 0.15;    // clearance per side
pcb_seat = 2.0;    // under-board clearance (BAT pads and their wires)
usbc_w = 9.0;      // connector shell
usbc_h = 3.2;
usbc_over = 2.9;   // how far the shell overhangs the PCB edge
usb_clr = 0.3;     // opening clearance per side; also the mouth recess

/* [Antenna: the XIAO's stock FPC, on the lid] */
ant_w = 18;
ant_l = 37;
ant_fit = 0.4;
ant_rec = 0.4;     // recess depth in the lid's inner face

/* [Slide switch: PLACEHOLDER for your part] */
// Defaults are the SS12F15G5 panel slide switch (SPDT). For the single
// OFF/RUN/CHARGE switch the README recommends, use a 1P3T part and set
// these from its drawing.
sw_frame_l = 19.8; // lug to lug
sw_frame_h = 5.6;  // frame height (Z when mounted)
sw_depth = 9.5;    // body 5.0 + pins/solder, behind the wall
sw_act = 3.0;      // knob width and height
sw_travel = 3.0;   // PLACEHOLDER  total knob travel
sw_shelf = 1.0;    // shelf under the frame
second_switch = false;  // second slot on the +X wall (two-SPDT wiring)

/* [Power bay: boost module + optional load switch] */
// Adafruit MiniBoost 5V (TPS61023) or a clone: 17.8 x 11.3 mm. Held with
// foam tape. A load-switch board, if you add one, shares this bay.
boost_w = 17.8;
boost_l = 11.3;

/* [Optional: nose for a rigid USB-C male -> USB-A female OTG adapter] */
usb_a = false;
otg_w = 15.5;      // PLACEHOLDER  adapter body width
otg_t = 8.0;       // PLACEHOLDER  adapter body thickness
otg_l = 26.0;      // PLACEHOLDER  XIAO connector mouth to adapter's A face
usba_w = 13.6;     // USB-A receptacle opening
usba_h = 6.2;

/* [Case] */
wall = 1.6;
floor_t = 1.6;
lid_t = 2.0;
corner_r = 2.5;
rib = 1.2;
chan_w = 5.5;      // wire channel between battery and electronics; also
                   // keeps the antenna off the battery foil
col_w = 22;        // electronics column width
skirt_t = 1.2;
skirt_d = 2.5;
skirt_gap = 0.15;
led_skin = 0.5;    // lid thickness left over the LEDs (light window)

/* [Screws: 2 x M3 x 8 countersunk] */
boss_d = 5.2;
boss_hole_d = 2.5; // 2.5 self-tapping in PETG; 4.0 for M3 heat-set inserts
screw_d = 3.3;
csk_d = 6.2;
boss_inset = 4.0;

$fn = 40;
eps = 0.01;

// ---------------------------------------------------------------- derived
bat_bay_w = bat_w + 2 * bat_fit;
bat_bay_l = bat_l + 2 * bat_fit;
pcb_top = pcb_seat + pcb_t;                 // above the floor's top face
usb_axis = pcb_top + usbc_h / 2;
h_board = pcb_top + usbc_h + 0.6;
h_bat = bat_t + bat_swell;
h_otg = usb_a ? usb_axis + otg_t / 2 + 0.3 : 0;
H = max(h_board, h_bat, h_otg, sw_shelf + sw_frame_h + 0.6);   // inner height

sw_zone = sw_depth + 0.5;
pcb_inset = usbc_over - wall + usb_clr;     // PCB edge to the inner +Y wall
col_need = sw_zone + boost_l + 4 + pcb_l + pcb_inset;
in_y = max(bat_bay_l, col_need, ant_l + 2 * skirt_t + 4);
nose = usb_a ? otg_l - (wall - usb_clr) + 0.5 : 0;  // extra inner length
in_x = bat_bay_w + rib + chan_w + col_w;

col_x0 = bat_bay_w + rib + chan_w;          // electronics column, inner X
col_cx = col_x0 + col_w / 2;
pcb_x0 = col_cx - pcb_w / 2;
pcb_y1 = in_y - pcb_inset;                  // PCB edge at the USB end
pcb_y0 = pcb_y1 - pcb_l;
chan_cx = bat_bay_w + rib + chan_w / 2;
boss_y = [boss_inset, in_y - boss_inset];

out_x = in_x + 2 * wall;
out_y = in_y + nose + 2 * wall;
out_z = floor_t + H + lid_t;

echo(str("outer size  ", out_x, " x ", out_y, " x ", out_z, " mm"));
echo(str("inner height ", H, "  inner ", in_x, " x ", in_y + nose));

// ---------------------------------------------------------------- helpers
module rbox(x, y, z, r) {
    hull()
        for (i = [r, x - r], j = [r, y - r])
            translate([i, j, 0]) cylinder(r = r, h = z);
}

// Everything below is positioned in INNER coordinates: origin at the inner
// corner on the floor's top face.
module inner() {
    translate([wall, wall, floor_t]) children();
}

// ---------------------------------------------------------------- base
module shell() {
    difference() {
        rbox(out_x, out_y, floor_t + H, corner_r);
        translate([wall, wall, floor_t])
            rbox(in_x, in_y + nose, H + eps, max(corner_r - wall, 0.4));
    }
}

module xiao_cradle() {
    rail_h = pcb_top + 0.8;
    // corner rails with a ledge under each long edge
    for (sx = [0, 1]) {
        x_rail = sx == 0 ? pcb_x0 - pcb_fit - rib : pcb_x0 + pcb_w + pcb_fit;
        x_ledge = sx == 0 ? pcb_x0 - pcb_fit : pcb_x0 + pcb_w + pcb_fit - 1.2;
        for (y = [pcb_y0, pcb_y1 - 5]) {
            translate([x_rail, y, 0]) cube([rib, 5, rail_h]);
            translate([x_ledge, y, 0]) cube([1.2, 5, pcb_seat]);
        }
    }
    // back stops at the two rear corners; the middle stays open for the
    // U.FL pigtail and the BAT wires
    for (x = [pcb_x0 - pcb_fit - rib, pcb_x0 + pcb_w + pcb_fit - 3 + rib])
        translate([x, pcb_y0 - pcb_fit - rib, 0]) cube([3, rib, rail_h]);
    // front stops between the PCB edge and the wall, clear of the connector
    if (!usb_a)
        for (x = [pcb_x0, pcb_x0 + pcb_w - 3])
            translate([x, pcb_y1 + pcb_fit, 0])
                cube([3, pcb_inset - pcb_fit + 0.3, pcb_top]);
    else
        for (x = [pcb_x0, pcb_x0 + pcb_w - 3])
            translate([x, pcb_y1 + pcb_fit, 0]) cube([3, rib, pcb_top]);
}

module switch_cradle() {
    // frame rests on a shelf against the -Y wall, between two cheeks; glue
    translate([col_cx - sw_frame_l / 2 - 0.2 - rib, -0.3, 0])
        cube([rib, 4.3, sw_shelf + sw_frame_h]);
    translate([col_cx + sw_frame_l / 2 + 0.2, -0.3, 0])
        cube([rib, 4.3, sw_shelf + sw_frame_h]);
    translate([col_cx - sw_frame_l / 2, -0.3, 0])
        cube([sw_frame_l, 2.3, sw_shelf]);
}

module otg_cradle() {
    // two rails that keep the rigid adapter on the USB-C axis
    z0 = max(usb_axis - otg_t / 2 - 0.2, 0);
    for (x = [col_cx - otg_w / 2 - 0.3 - rib, col_cx + otg_w / 2 + 0.3])
        translate([x, in_y + 2, 0]) cube([rib, nose - 4, z0 + otg_t * 0.6]);
    if (z0 > 0.3)
        translate([col_cx - otg_w / 2, in_y + 2, 0])
            cube([otg_w, nose - 4, z0]);
}

module base() {
    difference() {
        union() {
            shell();
            // drawn twice, the second copy sunk 0.3 mm, so every feature
            // is fused into the floor instead of resting on its face
            for (dz = [0, -0.3]) translate([0, 0, dz]) inner() {
                // battery retaining rib, open at both ends for the leads
                translate([bat_bay_w, 10, 0])
                    cube([rib, in_y - 20, min(bat_t, H) * 0.7]);
                // battery end stop when the bay is longer than the cell
                if (in_y + nose - bat_bay_l > 1.5)
                    translate([4, bat_bay_l, 0])
                        cube([bat_bay_w - 8, rib, min(bat_t, H) * 0.7]);
                for (y = boss_y)
                    translate([chan_cx, y, 0]) cylinder(d = boss_d, h = H);
                xiao_cradle();
                switch_cradle();
                if (usb_a) otg_cradle();
            }
        }
        inner() {
            for (y = boss_y)
                translate([chan_cx, y, H - 6.5])
                    cylinder(d = boss_hole_d, h = 6.5 + eps);
            // USB-C opening (or, with the nose, the USB-A opening)
            if (!usb_a)
                translate([col_cx - usbc_w / 2 - usb_clr, in_y - eps,
                           pcb_top - usb_clr])
                    cube([usbc_w + 2 * usb_clr, wall + 2 * eps,
                          usbc_h + 2 * usb_clr]);
            else
                translate([col_cx - usba_w / 2, in_y + nose - eps,
                           usb_axis - usba_h / 2])
                    cube([usba_w, wall + 2 * eps, usba_h]);
            // switch knob slot, -Y wall
            translate([col_cx - (sw_act + sw_travel + 0.6) / 2, -wall - eps,
                       sw_shelf + sw_frame_h / 2 - (sw_act + 0.6) / 2])
                cube([sw_act + sw_travel + 0.6, wall + 2 * eps, sw_act + 0.6]);
            // optional second switch, +X wall beside the power bay
            if (second_switch)
                translate([in_x - eps,
                           sw_zone + 2 + (boost_l + 2) / 2
                               - (sw_act + sw_travel + 0.6) / 2,
                           sw_shelf + sw_frame_h / 2 - (sw_act + 0.6) / 2])
                    cube([wall + 2 * eps, sw_act + sw_travel + 0.6,
                          sw_act + 0.6]);
        }
    }
}

// ---------------------------------------------------------------- lid
module skirt() {
    g = skirt_gap;
    difference() {
        translate([g, g, H - skirt_d])
            rbox(in_x - 2 * g, in_y + nose - 2 * g, skirt_d + 0.3,
                 max(corner_r - wall - g, 0.3));   // +0.3: fused into the plate
        translate([g + skirt_t, g + skirt_t, H - skirt_d - eps])
            rbox(in_x - 2 * (g + skirt_t), in_y + nose - 2 * (g + skirt_t),
                 skirt_d + 0.3 + 2 * eps, 0.3);
        // no skirt where the column meets the end walls (USB connector,
        // adapter, switch) or beside a second switch
        translate([col_x0 - 1, pcb_y0 - 2, 0])
            cube([col_w + 2, in_y + nose - pcb_y0 + 3, H + eps]);
        translate([col_x0 - 1, -1, 0]) cube([col_w + 2, sw_zone + 2, H + eps]);
        if (second_switch)
            translate([in_x - 3, 0, 0]) cube([4, pcb_y0, H + eps]);
        // clear the bosses
        for (y = boss_y)
            translate([chan_cx, y, 0]) cylinder(d = boss_d + 0.6, h = H + eps);
    }
}

module lid() {
    post_h = H - pcb_top - 0.2;
    difference() {
        union() {
            translate([0, 0, floor_t + H]) rbox(out_x, out_y, lid_t, corner_r);
            inner() {
                skirt();
                // hold-down posts on the XIAO's long edges, mid-board
                for (x = [pcb_x0 + 0.1, pcb_x0 + pcb_w - 1.6])
                    translate([x, pcb_y0 + pcb_l / 2 - 1.5, H - post_h])
                        cube([1.5, 3, post_h + eps]);
            }
        }
        inner() {
            // screws, countersunk from the top
            for (y = boss_y)
                translate([chan_cx, y, H - eps]) {
                    cylinder(d = screw_d, h = lid_t + 2 * eps);
                    translate([0, 0, lid_t - (csk_d - screw_d) / 2])
                        cylinder(d1 = screw_d, d2 = csk_d + 0.05,
                                 h = (csk_d - screw_d) / 2 + 2 * eps);
                }
            // antenna recess, inner face, at the switch end of the column:
            // as far from the cell as the case allows
            translate([col_cx - (ant_w + ant_fit) / 2, skirt_t + 1, H - eps])
                cube([ant_w + ant_fit, ant_l + ant_fit, ant_rec + eps]);
            // LED light window: thin skin over the USB end of the board,
            // full board width because the LED positions are not dimensioned
            // in Seeed's docs. Print the lid in natural/translucent PETG.
            translate([pcb_x0, pcb_y1 - 8, H - eps])
                cube([pcb_w, 6.5, lid_t - led_skin + eps]);
        }
    }
}

// ---------------------------------------------------------------- ghosts
module ghosts() {
    inner() {
        color("silver", 0.6)
            translate([bat_fit, bat_fit, 0]) cube([bat_w, bat_l, bat_t]);
        color("green", 0.8)
            translate([pcb_x0, pcb_y0, pcb_seat]) cube([pcb_w, pcb_l, pcb_t]);
        color("gray")
            translate([col_cx - usbc_w / 2, pcb_y1 - 7.3 + usbc_over, pcb_top])
                cube([usbc_w, 7.3, usbc_h]);
        color("purple", 0.8)
            translate([col_cx - boost_w / 2, sw_zone + 2, 0.5])
                cube([boost_w, boost_l, 1.6]);
        color("black")
            translate([col_cx - 5, 0, sw_shelf]) cube([10, 5, sw_frame_h]);
        if (usb_a)
            color("white", 0.7)
                translate([col_cx - otg_w / 2, in_y + (wall - usb_clr),
                           usb_axis - otg_t / 2])
                    cube([otg_w, otg_l - 0.5, otg_t]);
    }
}

// ---------------------------------------------------------------- output
if (part == "base") {
    base();
} else if (part == "lid") {
    // print with the outer face on the bed
    translate([0, out_y, out_z]) rotate([180, 0, 0]) lid();
} else if (part == "exploded") {
    base();
    ghosts();
    translate([0, 0, 18]) lid();
} else {
    base();
    ghosts();
    %lid();
}
