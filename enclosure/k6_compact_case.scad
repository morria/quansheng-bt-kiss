// SPDX-License-Identifier: GPL-3.0-or-later
// =====================================================================
// K6 TNC bridge, compact case
//
//   XIAO ESP32S3 + 602535 LiPo + one SS12F15 slide switch + FPC antenna
//   One USB-C opening (+Y end), one switch knob (-Y end). The lid is held
//   by two M3 x 10 screws into M3 nuts pressed into the underside.
//
// v2 (after the first print): the self-tapping bosses twisted off and the
// XIAO's snap tab broke. Now: captive nuts in fatter bosses, and a rigid
// XIAO cradle with no flexing parts (drop in, slide back, lid locks it).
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
rail_t = 2.0;      // side rails: thick, full length, tied into wall/boss
lip = 0.5;         // rigid lips over the rear corners of the board
lip_l = 1.3;       // how far along the board they reach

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

/* [Screws: 2 x M3 x 6, heads sunk flush, each into an M3 nut pressed in
   from underneath] */
boss_d = 8.6;      // 1.1 mm of plastic around the nut's corners
screw_d = 3.4;     // clearance all the way down: the screw never cuts plastic
head_d = 6.4;      // counterbore: clears socket-cap (5.5) and pan (6.0) heads
head_h = 3.1;      // counterbore depth: a socket-cap head (3.0) sits flush,
                   //   pan and button heads sit a little below the surface
cup_floor = 1.3;   // plastic left under the head
nut_af = 5.6;      // across flats, with fit (M3 nut is 5.5)
nut_t = 3.6;       // pocket depth: the nut (2.4) seats 1.2 mm up inside,
                   //   so an M3 x 6 threads right through it and stays hidden
boss_inset = 4.0;  // boss centre from each end wall: fused into the wall
spine = boss_d + 0.4;  // wire channel between the bays, holds the bosses

$fn = 48;
eps = 0.01;

// ---------------------------------------------------------------- derived
bay_x = bat_x + 2 * bat_fit;
col_w = max(pcb_x + 2 * pcb_fit + 2 * 1.2, sw_frame_l + 0.6);
in_x = bay_x + spine + col_w;

pcb_top = pcb_seat + pcb_t;
usb_axis = pcb_top + usbc_h / 2;
sw_cz = sw_body_w / 2 + 0.4;                      // switch centre above floor
H = max(bat_z + bat_swell, pcb_top + usbc_h + 0.4, sw_cz + sw_body_w / 2 + 0.4);

pcb_inset = usbc_over - wall + usb_clr;           // PCB edge to inner +Y wall
col_need = sw_depth + (boost ? boost_w + 2 : 0) + 6 + pcb_y + pcb_inset;
in_y = max(bat_y + 2 * bat_fit, col_need,
           ant_y + ant_fit + pcb_inset + 0.1);  // antenna clear of the lid tongues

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

// the lid carries a cup that hangs below it to seat each screw head; the
// base bosses are shortened to meet it
cup_d = head_h + cup_floor - lid_t;               // how far the cup hangs
boss_h = H - cup_d;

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
    // Rigid: nothing here bends. The board is lowered in pushed fully
    // forward (connector out through the open-topped slot), then slid back
    // by pcb_inset so its two rear corners go under the lips. The lid's
    // tongues then fill the gap in front of it, so it cannot slide out.
    rail_h = pcb_top + 1.4;
    xl = pcb_x0 - pcb_fit;                 // board's left edge, with fit
    xr = pcb_x0 + pcb_x + pcb_fit;
    yb = pcb_y0 - pcb_fit;                 // board's rear edge, with fit
    // side rails, rear stop to the end wall
    translate([xl - rail_t, yb - 1.6, 0])
        cube([rail_t, in_y - yb + 1.6 + 0.3, rail_h]);
    translate([xr, yb - 1.6, 0])
        cube([col_x0 + col_w - xr + 0.3, in_y - yb + 1.6 + 0.3, rail_h]);
    // rear stops at the corners; the middle stays open for the BAT wires
    for (x = [xl - eps, xr - 3.5 + eps])
        translate([x, yb - 1.6, 0]) cube([3.5, 1.6, rail_h]);
    // ledges the board sits on (none under the 5V/GND pads, front right)
    translate([xl, pcb_y0, 0]) cube([1.2, 5, pcb_seat]);
    translate([xl, pcb_y1 - 5, 0]) cube([1.2, 5 + pcb_inset, pcb_seat]);
    translate([xr - 1.2, pcb_y0, 0]) cube([1.2, 5, pcb_seat]);
    translate([xr - 1.2, pcb_y1 - 13, 0]) cube([1.2, 5, pcb_seat]);
    // lips over the rear corners, on the long edges where there are only
    // pads; chamfered underneath so they print without support
    for (sx = [0, 1])
        translate([sx == 0 ? xl : xr, yb, pcb_top + 0.2])
            mirror([sx, 0, 0]) hull() {
                translate([-eps, 0, lip]) cube([lip + eps, lip_l, rail_h - pcb_top - 0.2 - lip]);
                translate([-eps, 0, 0]) cube([eps, lip_l, 0.1]);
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
                    translate([boss_x, y, 0]) cylinder(d = boss_d, h = boss_h);
                // each boss tied to its end wall
                for (y = [0, in_y - boss_inset])
                    translate([boss_x - boss_d / 2, y - 0.3, 0])
                        cube([boss_d, boss_inset + 0.3, boss_h]);
                // cell end stop when the case is longer than the cell
                if (in_y - bat_y - 2 * bat_fit > 1.5)
                    translate([3, bat_y + 2 * bat_fit, 0])
                        cube([bay_x - 6, rib, bat_z * 0.7]);
                xiao_cradle();
                switch_mount();
            }
        }
        inner() {
            // USB-C slot, open at the top so the board drops straight in;
            // the lid closes it
            translate([col_cx - usbc_w / 2 - usb_clr, in_y - eps,
                       pcb_top - usb_clr])
                cube([usbc_w + 2 * usb_clr, wall + 2 * eps, H]);
            // switch knob slot
            sl = sw_act + sw_travel + sw_slot_clr;
            sh = sw_act + sw_slot_clr;
            translate([col_cx - sl / 2, -wall - eps, sw_cz - sh / 2])
                cube([sl, wall + 2 * eps, sh]);
            // screw clearance right through, and a hex pocket for the nut
            // in the underside (flats across X: the bridge is 5.6 mm)
            for (y = boss_ys) translate([boss_x, y, -floor_t - eps]) {
                cylinder(d = screw_d, h = H + floor_t + 2 * eps);
                cylinder(d = nut_af / cos(30), h = nut_t + eps, $fn = 6);
            }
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
                // none anywhere around the electronics column: the switch, the
        // rails and the USB connector live against those walls
        translate([col_x0 - 0.5, -1, 0]) cube([col_w + 2, in_y + 2, H + 1]);
        for (y = boss_ys)
            translate([boss_x, y, 0]) cylinder(d = boss_d + 0.6, h = H + 1);
        for (y = [-1, in_y - boss_inset])
            translate([boss_x - boss_d / 2 - 0.3, y, 0])
                cube([boss_d + 0.6, boss_inset + 1, H + 1]);
    }
}

// Tongues that drop into the gap between the board's front edge and the end
// wall, one each side of the connector, joined by a bar over the connector.
// They stop the board sliding forward and the connector lifting.
module board_lock() {
    y0 = in_y - pcb_inset + 0.25;
    y1 = in_y - skirt_gap;
    for (x = [pcb_x0 + 0.4, pcb_x0 + pcb_x - 0.4 - 2.4])
        translate([x, y0, pcb_seat + 0.4])
            cube([2.4, y1 - y0, H - pcb_seat - 0.4 + 0.3]);
    translate([pcb_x0 + 0.4, y0, pcb_top + usbc_h + 0.15])
        cube([pcb_x - 0.8, y1 - y0, H - pcb_top - usbc_h - 0.15 + 0.3]);
}

module lid() {
    difference() {
        union() {
            translate([0, 0, floor_t + H]) rbox(out_x, out_y, lid_t, corner_r);
            inner() {
                skirt();
                board_lock();
                for (y = boss_ys)
                    translate([boss_x, y, boss_h])
                        cylinder(d = boss_d, h = cup_d + 0.3);
            }
        }
        inner() for (y = boss_ys) translate([boss_x, y, boss_h - eps]) {
            cylinder(d = screw_d, h = cup_d + lid_t + 2 * eps);
            translate([0, 0, cup_floor])
                cylinder(d = head_d, h = head_h + 2 * eps);
        }
        inner()
            // antenna recess, inner face, over the electronics column:
            // the far side of the case from the cell
            translate([col_cx - (ant_x + ant_fit) / 2, 0.05, H - eps])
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
