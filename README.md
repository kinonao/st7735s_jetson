# ST7735S LCD sample for Jetson Orin NX

C++17 sample for an ST7735S-based 4-wire SPI TFT LCD on Jetson Orin NX 8GB.
It uses Linux `spidev` for SCLK/MOSI/CS and libgpiod for D/C, RESET and optional backlight.

For a detailed Japanese explanation of the implementation, command sequence,
SPI signal timing, initialization, and drawing flow, see
[`docs/ST7735S_USAGE_GUIDE.md`](docs/ST7735S_USAGE_GUIDE.md).

## Default panel profile

The defaults target a common 0.96-inch ST7735S module:

- 80 x 160 visible pixels
- RGB565 (65K colors)
- SPI mode 0
- X offset 26, Y offset 1
- BGR color order

0.96-inch modules differ. If the image is shifted, mirrored, color-swapped or clipped, adjust
`--x-offset`, `--y-offset`, `--rotation`, `--rgb`, `--invert`, `--width`, and `--height`.

## Wiring

| LCD | Jetson Orin NX |
|---|---|
| VCC | 3.3 V (confirm your module specification) |
| GND | GND |
| SCL / CLK | SPI SCLK |
| SDA / DIN | SPI MOSI |
| CS | SPI CS |
| DC / A0 | Any output GPIO |
| RES / RST | Any output GPIO |
| BL / LED | Any output GPIO, or 3.3 V if the module permits it |

MISO is normally not used. All logic signals must be 3.3 V compatible.

## GPIO offsets

The command-line values are libgpiod line offsets, not physical header pin numbers.
Find the line name/offset with:

```bash
gpioinfo gpiochip0
```

For physical header pins 13, 16 and 18, first identify their SoC GPIO names from the carrier-board
pinout, then search those names in `gpioinfo`. Do not copy offsets from another Jetson image because
pinmux/device-tree configuration can change them.

## Dependencies and build

```bash
sudo apt update
sudo apt install -y build-essential cmake pkg-config libgpiod-dev gpiod python3-pil

cmake -S . -B build
cmake --build build -j
```

## Run the built-in color test

Replace the offsets with values from your Jetson:

```bash
sudo ./build/st7735s_demo \
  --spi /dev/spidev0.0 \
  --chip gpiochip0 \
  --dc 123 \
  --reset 124 \
  --backlight 125
```

If BL is tied to 3.3 V, omit `--backlight`.

Start at a lower clock if the display is unstable:

```bash
sudo ./build/st7735s_demo --dc 123 --reset 124 --speed 1000000
```

## Display an arbitrary image

Convert JPEG/PNG to the exact LCD size:

```bash
python3 tools/image_to_ppm.py photo.jpg photo.ppm --width 80 --height 160
```

Display it:

```bash
sudo ./build/st7735s_demo --dc 123 --reset 124 --backlight 125 --image photo.ppm
```

## Common fixes

Image shifted:

```bash
--x-offset 24 --y-offset 0
```

Red and blue swapped:

```bash
--rgb
```

If a blue sky appears red, first try `--rgb`. If the red/blue balance or green
levels still look wrong, try `--invert` without `--rgb`. The 80 x 160 panel
used for this sample displayed the correct colors with the default BGR order
and inversion enabled:

```bash
sudo ./build/st7735s_demo --dc 122 --reset 126 --speed 1000000 --invert \
  --image images/milford.ppm
```

Wrong orientation:

```bash
--rotation 1
```

White/black behavior or overall colors appear inverted:

```bash
--invert
```

A different 128 x 160 ST7735S module can be tried with:

```bash
--width 128 --height 160 --x-offset 0 --y-offset 0
```

## Notes

- Hardware chip select is handled by the selected `/dev/spidevX.Y` node.
- The program keeps an RGB565 framebuffer in RAM and transfers the whole frame.
- Unlike e-Paper, a TFT loses its image when power is removed and the backlight consumes power continuously.
