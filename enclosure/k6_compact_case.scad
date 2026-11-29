// SPDX-License-Identifier: GPL-3.0-or-later
// =====================================================================
// K6 TNC bridge, compact case
//
//   XIAO ESP32S3 + 602535 LiPo + one SS12F15 slide switch + FPC antenna
//   One USB-C opening (+Y end), one switch knob (-Y end). The lid is held
//   by two M3 screws that self-tap into bosses between the two bays.
//
// Part dimensions are the measured ones from the Pocket Cat case
// (pocket-cat/enclosure/pocket_cat_case.scad), which was printed around
// the same parts.
//
// Assembled coordinates: base floor at z = 0, cell on the left (-X),
// electronics column on the right, USB-C on the +Y end.
//
//   openscad -D 'part="base"' -o k6_compact_base.stl k6_compact_case.scad
//   openscad -D 'part="lid"'  -o k6_compact_lid.stl  k6_compact_case.scad
//   ... -D boost=true ...     adds room for the 5 V boost module
// =====================================================================

/* [Part] */
part = "assembly";   // base | lid | assembly | exploded

/* [Options] */
// Room for a TPS61023 boost module between the switch and the XIAO.
// Without a boost nothing drives 5 V onto the USB-C port.
boost = false;

/* [Battery: 602535 pouch cell] */
bat_x = 25;
bat_y = 37;
bat_z = 6;
bat_fit = 0.25;    // per side
bat_swell = 1.0;   // headroom above the cell

/* [Board: Seeed XIAO ESP32S3, measured] */
pcb_x = 17.7;
pcb_y = 21.1;
pcb_t = 1.2;
pcb_fit = 0.15;
pcb_seat = 2.0;    // under-board clearance: BAT pads and their wires
usbc_w = 9.0;
usbc_h = 3.2;
usbc_over = 2.9;   // connector overhang past the PCB edge
usb_clr = 0.3;
clip_w = 4.0;      // rear snap tab that holds the board down
clip_lip = 0.5;

/* [Antenna: stock FPC, in the lid over the electronics] */
ant_x = 18;
ant_y = 37;
ant_fit = 0.4;
ant_rec = 0.4;

/* [Switch: SS12F15 (SS12F15G5), wall mounted] */
sw_frame_l = 19.8;     // overall, ears included
sw_frame_w = 4.6;      // ear height when mounted
sw_body_w = 5.6;       // body height when mounted
sw_depth = 8.5;        // body 5.0 + pins, behind the wall
sw_pitch = 14.4;       // hole centres: scaled off the drawing, not a spec
sw_act = 3.0;          // knob, both ways
sw_travel = 3.0;       // measure and adjust if the knob binds
sw_slot_clr = 0.5;
post_d = 1.9;          // round peg locates the switch
post2_d = 2.0;         // second peg is a lozenge: pitch error floats out
post_h = 3.0;

/* [Boost module: TPS61023 MiniBoost clone] */
boost_l = 17.8;
boost_w = 11.3;

/* [Case] */
wall = 1.6;
floor_t = 1.2;
lid_t = 2.0;
corner_r = 2.0;
rib = 1.0;         // XIAO rails
skirt_t = 1.2;
skirt_d = 2.5;
skirt_gap = 0.15;
led_skin = 0.5;    // wall thickness left beside the USB opening

/* [Screws: 2 x M3 x 8 (or x 6), self-tapping into the bosses] */
boss_d = 6.0;
pilot_d = 2.5;     // 2.5 for M3 cutting its own thread in PETG/PLA
screw_d = 3.4;     // clearance hole in the lid
csk_d = 6.4;       // countersink for flat heads; pan heads sit in it too
boss_inset = 3.6;  // boss centre from each end wall
spine = boss_d + 0.4;  // wire channel between the bays, holds the bosses

$fn = 48;
eps = 0.01;

// ---------------------------------------------------------------- derived
bay_x = bat_x + 2 * bat_fit;
col_w = max(pcb_x + 2 * pcb_fit + 2 * rib, sw_frame_l + 0.6);
in_x = bay_x + spine + col_w;

pcb_top = pcb_seat + pcb_t;
usb_axis = pcb_top + usbc_h / 2;
sw_cz = sw_body_w / 2 + 0.4;                      // switch centre above floor
H = max(bat_z + bat_swell, pcb_top + usbc_h + 0.4, sw_cz + sw_body_w / 2 + 0.4);

pcb_inset = usbc_over - wall + usb_clr;           // PCB edge to inner +Y wall
col_need = sw_depth + (boost ? boost_w + 2 : 0) + 6 + pcb_y + pcb_inset;
in_y = max(bat_y + 2 * bat_fit, col_need, ant_y + ant_fit + 0.4);

col_x0 = bay_x + spine;
boss_x = bay_x + spine / 2;
boss_ys = [boss_inset, in_y - boss_inset];
col_cx = col_x0 + col_w / 2;
pcb_x0 = col_cx - pcb_x / 2;
pcb_y1 = in_y - pcb_inset;
pcb_y0 = pcb_y1 - pcb_y;

out_x = in_x + 2 * wall;
out_y = in_y + 2 * wall;
out_z = floor_t + H + lid_t;

echo(str("outer size ", out_x, " x ", out_y, " x ", out_z, " mm"));

// ---------------------------------------------------------------- helpers
module rbox(x, y, z, r) {
    hull()
        for (i = [r, x - r], j = [r, y - r])
            translate([i, j, 0]) cylinder(r = r, h = z);
}

// inner coordinates: origin at the inner corner, on the floor's top face
module inner() { translate([wall, wall, floor_t]) children(); }

// ---------------------------------------------------------------- base
module xiao_cradle() {
    rail_h = pcb_top + 0.8;
    for (sx = [0, 1]) {
        x_rail = sx == 0 ? pcb_x0 - pcb_fit - rib : pcb_x0 + pcb_x + pcb_fit;
        x_ledge = sx == 0 ? pcb_x0 - pcb_fit : pcb_x0 + pcb_x + pcb_fit - 1.2;
        for (y = [pcb_y0, pcb_y1 - 5]) {
            translate([x_rail, y, 0]) cube([rib, 5, rail_h]);
            translate([x_ledge, y, 0]) cube([1.2, 5, pcb_seat]);
        }
    }
    // front stops between the PCB edge and the wall, clear of the connector
    for (x = [pcb_x0, pcb_x0 + pcb_x - 3])
        translate([x, pcb_y1 + pcb_fit, 0])
            cube([3, pcb_inset - pcb_fit + 0.3, pcb_top]);
    // rear snap tab: the nose goes in through the USB opening, then the
    // back of the board is pressed down past the ramp
    yb = pcb_y0 - pcb_fit;
    translate([col_cx - clip_w / 2, yb - 1.2, 0]) {
        cube([clip_w, 1.2, pcb_top + 1.4]);
        hull() {
            translate([0, 1.2, pcb_top + 0.15]) cube([clip_w, clip_lip, 0.2]);
            translate([0, 1.2 - eps, pcb_top + 1.2]) cube([clip_w, eps, 0.2]);
        }
    }
}

module switch_mount() {
    // pegs through the frame's mounting holes; a drop of CA holds it
    translate([col_cx - sw_pitch / 2, -0.3, sw_cz]) rotate([-90, 0, 0]) {
        cylinder(d = post_d, h = post_h - 0.7 + 0.3);
        translate([0, 0, post_h - 0.7 + 0.3])
            cylinder(d1 = post_d, d2 = post_d - 0.4, h = 0.7);
    }
    translate([col_cx + sw_pitch / 2, -0.3, sw_cz]) rotate([-90, 0, 0])
        scale([0.6, 1, 1]) {
            cylinder(d = post2_d, h = post_h - 0.7 + 0.3);
            translate([0, 0, post_h - 0.7 + 0.3])
                cylinder(d1 = post2_d, d2 = post2_d - 0.4, h = 0.7);
        }
    // ledges under the two ears: support while printing the pegs' wall,
    // and a seat for the frame
    ledge_h = sw_cz - sw_frame_w / 2;
    for (x = [col_cx - sw_frame_l / 2, col_cx + sw_frame_l / 2 - 3.2])
        translate([x, -0.3, 0]) cube([3.2, 1.8, ledge_h]);
}

module base() {
    difference() {
        union() {
            difference() {
                rbox(out_x, out_y, floor_t + H, corner_r);
                translate([wall, wall, floor_t])
                    rbox(in_x, in_y, H + eps, 0.6);
            }
            // every feature drawn twice, once sunk 0.3 mm, so it fuses
            // with the floor instead of resting on it
            for (dz = [0, -0.3]) translate([0, 0, dz]) inner() {
                // low rib keeps the cell out of the wire channel
                translate([bay_x, 11, 0]) cube([0.8, in_y - 22, bat_z * 0.6]);
                for (y = boss_ys)
                    translate([boss_x, y, 0]) cylinder(d = boss_d, h = H);
                // cell end stop when the case is longer than the cell
                if (in_y - bat_y - 2 * bat_fit > 1.5)
                    translate([3, bat_y + 2 * bat_fit, 0])
                        cube([bay_x - 6, rib, bat_z * 0.7]);
                xiao_cradle();
                switch_mount();
            }
        }
        inner() {
            // USB-C opening
            translate([col_cx - usbc_w / 2 - usb_clr, in_y - eps,
                       pcb_top - usb_clr])
                cube([usbc_w + 2 * usb_clr, wall + 2 * eps,
                      usbc_h + 2 * usb_clr]);
            // LED light windows: wall thinned from inside, either side of
            // the connector, at board-top height
            for (x = [pcb_x0, col_cx + usbc_w / 2 + usb_clr + 0.8])
                translate([x, in_y - eps, pcb_top])
                    cube([col_cx - usbc_w / 2 - usb_clr - 0.8 - pcb_x0,
                          wall - led_skin + eps, H - pcb_top + eps]);
            // switch knob slot
            sl = sw_act + sw_travel + sw_slot_clr;
            sh = sw_act + sw_slot_clr;
            translate([col_cx - sl / 2, -wall - eps, sw_cz - sh / 2])
                cube([sl, wall + 2 * eps, sh]);
            // pilot holes, stopping 0.6 mm above the underside
            for (y = boss_ys)
                translate([boss_x, y, -floor_t + 0.6])
                    cylinder(d = pilot_d, h = H + floor_t);
        }
    }
}

// ---------------------------------------------------------------- lid
module skirt() {
    g = skirt_gap;
    difference() {
        translate([g, g, H - skirt_d])
            rbox(in_x - 2 * g, in_y - 2 * g, skirt_d + 0.3, 0.5);
        translate([g + skirt_t, g + skirt_t, H - skirt_d - eps])
            rbox(in_x - 2 * (g + skirt_t), in_y - 2 * (g + skirt_t),
                 skirt_d + 0.3 + 2 * eps, 0.3);
        // none across the column ends: USB connector and switch live there
        translate([col_x0 - 0.5, in_y - 6, 0]) cube([col_w + 1, 7, H + 1]);
        translate([col_x0 - 0.5, -1, 0]) cube([col_w + 1, sw_depth + 1, H + 1]);
        for (y = boss_ys)
            translate([boss_x, y, 0]) cylinder(d = boss_d + 0.6, h = H + 1);
    }
}

module lid() {
    difference() {
        union() {
            translate([0, 0, floor_t + H]) rbox(out_x, out_y, lid_t, corner_r);
            inner() skirt();
        }
        inner() for (y = boss_ys) translate([boss_x, y, H - eps]) {
            cylinder(d = screw_d, h = lid_t + 2 * eps);
            translate([0, 0, lid_t - (csk_d - screw_d) / 2])
                cylinder(d1 = screw_d, d2 = csk_d,
                         h = (csk_d - screw_d) / 2 + 2 * eps);
        }
        inner()
            // antenna recess, inner face, over the electronics column:
            // the far side of the case from the cell
            translate([col_cx - (ant_x + ant_fit) / 2,
                       (in_y - ant_y - ant_fit) / 2, H - eps])
                cube([ant_x + ant_fit, ant_y + ant_fit, ant_rec + eps]);
    }
}

// ---------------------------------------------------------------- ghosts
module ghosts() {
    inner() {
        color("silver", 0.6)
            translate([bat_fit, bat_fit, 0]) cube([bat_x, bat_y, bat_z]);
        color("green", 0.85)
            translate([pcb_x0, pcb_y0, pcb_seat]) cube([pcb_x, pcb_y, pcb_t]);
        color("gray")
            translate([col_cx - usbc_w / 2, pcb_y1 - 7.3 + usbc_over, pcb_top])
                cube([usbc_w, 7.3, usbc_h]);
        color("black") {
            translate([col_cx - 5, 0.5, sw_cz - sw_body_w / 2])
                cube([10, 5, sw_body_w]);
            translate([col_cx - sw_frame_l / 2, 0, sw_cz - sw_frame_w / 2])
                cube([sw_frame_l, 0.5, sw_frame_w]);
            translate([col_cx - 1.5 - sw_travel / 2, -5, sw_cz - 1.5])
                cube([3, 5, 3]);
        }
        if (boost)
            color("purple", 0.8)
                translate([col_cx - boost_l / 2, sw_depth + 1, 0.5])
                    cube([boost_l, boost_w, 1.6]);
    }
}

// ---------------------------------------------------------------- output
if (part == "base") {
    base();
} else if (part == "lid") {
    translate([0, out_y, out_z]) rotate([180, 0, 0]) lid();
} else if (part == "exploded") {
    base();
    ghosts();
    translate([0, 0, 16]) lid();
} else {
    base();
    ghosts();
    %lid();
}
