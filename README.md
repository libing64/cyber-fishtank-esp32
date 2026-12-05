# 鱼缸

ESP32-S3 驱动一块 1.3 寸 ST7789（240×240），屏幕上是一块会动的小鱼缸：8 条鱼、气泡、水草，隔一会儿落下鱼食，偶尔有章鱼或海马游过。

鱼按身体、尾巴、鱼鳍和眼睛绘制，整帧先画在内存里再一次刷到屏幕上。方向是顺时针 90° 后再上下对调。

## 硬件

- ESP32-S3，16 MB Flash，8 MB OPI PSRAM，USB 转串口是 CH343
- 1.3 寸 ST7789，240×240，7 针模块（没有 CS，BLK 直接接 3.3 V）

## 接线

| 屏幕 | ESP32-S3 |
| --- | --- |
| SCL / SCK | GPIO12 |
| SDA / MOSI | GPIO11 |
| DC | GPIO14 |
| RST / RES | GPIO9 |
| BLK | 3.3 V |
| VCC | 3.3 V |
| GND | GND |

## 编译和烧录

需要 [PlatformIO](https://platformio.org/)。板子默认接在 `/dev/ttyACM0`，不是这个口就改 `esp32s3_aquarium/platformio.ini` 里的 `upload_port` 和 `monitor_port`。

```bash
cd esp32s3_aquarium
pio run -t upload
pio device monitor
```

串口 115200。正常启动会打印 `tft ok`。

## 画面里有什么

8 种鱼各一条：小丑鱼、灯鱼、金鱼、神仙鱼、孔雀鱼、锦鲤、斗鱼、黄吊。鱼会转向、互相避开，并去吃落下的鱼食。大约每 20 秒撒一次鱼食。

## 外壳

`case/` 里是能装下这块开发板和屏幕的 3D 打印外壳，外形 90 × 66 × 28 mm。

| 文件 | 作用 |
| --- | --- |
| `front.stl` | 前框，卡住屏幕 |
| `back.stl` | 后盖，托住开发板，右侧留 USB-C 口 |
| `stand.stl` | 桌面支架 |
| `aquarium_case.scad` | 源文件 |

打印用 0.2 mm 层高、3 层壁。前框屏幕朝下，后盖背面朝下，支架平放。用 4 颗 M3×16 螺丝和 4 个 M3 螺母，螺母放进前框背面的六角槽。排针朝壳内，CH343 那个 USB-C 对准右侧开口。

画面被边框切到，或板子塞不进去时，改 `aquarium_case.scad` 开头的 `win_from_pcb_bottom`、`board_l`、`board_w`，再在 `case/` 里导出：

```bash
openscad -o front.stl -D 'part="front"' aquarium_case.scad
openscad -o back.stl -D 'part="back"' aquarium_case.scad
openscad -o stand.stl -D 'part="stand"' aquarium_case.scad
```
