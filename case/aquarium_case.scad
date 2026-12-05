// 鱼缸外壳：ESP32-S3 开发板 + 1.3" ST7789（7 针，PCB 27.78 x 39.22）
// 前壳扣住屏幕，后壳托住开发板，4 颗 M3 螺丝从背后拧入前壳的螺母。
// 排针朝壳内。USB-C 从右侧缺口伸出。
//
// 打印：0.2 mm 层高，3 层壁，15% 填充。前壳屏幕朝下，后壳背面朝下，支架平放。
// 螺丝：M3 x 16，配 4 个 M3 螺母。
//
// 若屏幕画面被边框挡住，只改 win_from_pcb_bottom 后重新导出。
// 若开发板塞不进，改 board_l / board_w。

part = "all"; // "front" | "back" | "stand" | "all"

/* [屏幕] */
screen_w = 27.78;
screen_h = 39.22;
screen_clear = 0.45;          // 口袋单边间隙
bezel = 1.8;                  // 压在屏幕玻璃边缘上的框厚
win = 24.2;                   // 开窗，比 23.4 mm 可视区每边大约 0.4 mm
win_from_pcb_bottom = 8.6;    // 窗口下沿离屏幕 PCB 底边（排针那一侧）

/* [开发板] */
board_l = 65.0;               // 沿外壳宽度，含余量。常见 N16R8 为 57~64 mm
board_w = 26.2;               // 不含两侧排针塑料
board_gap = 2.2;              // 焊盘面离后盖内壁，排针和 USB 朝屏幕
usb_notch_w = 16;             // 右侧开口，插 CH343 那一只 USB-C

/* [外壳] */
wall = 2.2;
W = 90;
H = 66;
front_d = 8.0;
back_d = 20.0;
radius = 3.2;
lip = 1.6;                    // 后壳插入前壳的止口
lip_h = 2.2;

/* [螺丝] */
screw_d = 3.3;
nut_af = 5.8;                 // 螺母对边，略松
nut_h = 2.6;
screw_inset_x = 7.5;
screw_inset_y = 7.5;

module rounded_box(w, h, d, r) {
  hull()
    for (x = [r, w - r])
      for (y = [r, h - r])
        translate([x, y, 0])
          cylinder(h = d, r = r, $fn = 48);
}

module hex_nut(h, af) {
  cylinder(h = h, r = af / sqrt(3), $fn = 6);
}

module screw_points() {
  for (x = [screw_inset_x, W - screw_inset_x])
    for (y = [screw_inset_y, H - screw_inset_y])
      translate([x, y, 0]) children();
}

module screen_pocket_origin() {
  // 口袋左下角
  translate([(W - screen_w) / 2 - screen_clear,
             (H - screen_h) / 2 - screen_clear,
             bezel]) children();
}

module front_shell() {
  pocket_w = screen_w + 2 * screen_clear;
  pocket_h = screen_h + 2 * screen_clear;
  ledge = 1.5; // 托住 PCB、不压到玻璃
  difference() {
    rounded_box(W, H, front_d, radius);

    // 可视窗口，正面倒一点边
    translate([(W - win) / 2, (H - screen_h) / 2 + win_from_pcb_bottom, -0.1])
      cube([win, win, bezel + 0.2]);
    translate([(W - win) / 2 - 0.6, (H - screen_h) / 2 + win_from_pcb_bottom - 0.6, -0.1])
      cube([win + 1.2, win + 1.2, 0.7]);

    // 屏幕 PCB 口袋，四边留出压边
    screen_pocket_origin()
      translate([ledge, ledge, 0])
        cube([pocket_w - 2 * ledge, pocket_h - 2 * ledge, front_d]);

    // 排针从口袋底边伸进壳内
    translate([(W - 16) / 2, (H - screen_h) / 2 - 1, bezel])
      cube([16, 8, front_d]);

    // 止口，让后壳唇边插进来
    translate([wall + lip, wall + lip, front_d - lip_h])
      cube([W - 2 * (wall + lip), H - 2 * (wall + lip), lip_h + 0.1]);

    // 螺母槽和过孔，开在配合面一侧
    screw_points() {
      translate([0, 0, front_d - lip_h - nut_h])
        hex_nut(nut_h + 0.1, nut_af);
      translate([0, 0, -0.1])
        cylinder(h = front_d + 0.2, d = screw_d, $fn = 24);
    }
  }
}

module back_shell() {
  inner_x0 = wall;
  inner_y0 = wall;
  inner_w = W - 2 * wall;
  inner_h = H - 2 * wall;

  // 开发板躺在后盖里：USB 端贴右壁，长边水平，排针朝配合面（朝屏幕）
  board_x1 = W - wall - 1.0;
  board_x0 = board_x1 - board_l;
  board_y0 = H - wall - 12.0 - board_w;
  rail_w = 7;
  pcb_z = wall + board_gap;          // 焊盘面
  // 屏幕 PCB 背面在装配坐标里的位置，换算到后壳局部坐标（局部 z=0 是后盖外壁）
  screen_back_z = front_d + back_d - (bezel + 1.7);

  difference() {
    union() {
      rounded_box(W, H, back_d, radius);
      translate([wall + 0.25, wall + 0.25, back_d])
        cube([W - 2 * wall - 0.5, H - 2 * wall - 0.5, lip_h]);
    }

    translate([inner_x0, inner_y0, wall])
      cube([inner_w, inner_h, back_d]);

    // 右侧 USB 槽，从板子高度一直开到配合面，打印时不用支撑
    translate([W - wall - 0.2, board_y0 + (board_w - usb_notch_w) / 2, pcb_z + 1.2])
      cube([wall + 0.4, usb_notch_w, back_d + lip_h]);

    for (i = [0 : 3])
      translate([-0.2, board_y0 + 4 + i * 5.2, wall + 1])
        cube([wall + 0.4, 2.2, 7]);

    screw_points() {
      translate([0, 0, -0.1])
        cylinder(h = 2.4, d = 6.2, $fn = 24);
      translate([0, 0, -0.1])
        cylinder(h = back_d + lip_h + 0.2, d = screw_d, $fn = 24);
    }
  }

  // 托住焊盘面。避开两侧排针，只撑板子中部
  for (dy = [4, board_w - 4 - rail_w])
    translate([board_x0 + 1, board_y0 + dy, wall])
      cube([board_l - 6, rail_w, pcb_z - wall]);

  // 天线端挡一下，插 USB 时板子不会移位
  translate([board_x0 - 1.2, board_y0 + 4, wall])
    cube([1.2, board_w - 8, pcb_z - wall + 1.8]);

  // 两根柱子顶住屏幕 PCB 上沿，屏幕不会往壳里掉
  pocket_top = (H + screen_h) / 2;
  for (x = [(W - screen_w) / 2 + 2, (W + screen_w) / 2 - 5])
    translate([x, pocket_top - 4, wall])
      cube([3, 3, screen_back_z - wall]);
}

module stand() {
  depth = front_d + back_d;
  slot = depth + 0.8;
  base_w = W + 16;
  heel = 18;
  rear = 22;
  base_d = heel + slot + rear;
  cheek = 3.2;
  translate([0, 0, 0]) cube([base_w, base_d, 3]);
  translate([(base_w - W) / 2 - 0.5 - cheek, heel, 0])
    cube([cheek, slot, 16]);
  translate([(base_w + W) / 2 + 0.5, heel, 0])
    cube([cheek, slot, 16]);
  translate([(base_w - W) / 2 - cheek, heel + slot, 0])
    cube([W + 2 * cheek + 1, cheek, 20]);
}

if (part == "front") front_shell();
else if (part == "back") back_shell();
else if (part == "stand") stand();
else {
  front_shell();
  translate([0, 0, front_d + back_d]) mirror([0, 0, 1]) back_shell();
  translate([(W - (W + 16)) / 2, -70, 0]) stand();
}
