#include "st7735s.hpp"

#include <cstdlib>
#include <exception>
#include <iostream>
#include <string>

namespace {
struct Args {
  std::string spi = "/dev/spidev0.0";
  std::string chip = "gpiochip0";
  int dc = -1, reset = -1, backlight = -1;
  DisplayConfig cfg;
  std::string image;
};

void usage(const char *exe) {
  std::cout
      << "Usage: " << exe << " --dc N --reset N [options]\n"
      << "  --spi PATH          SPI device (default /dev/spidev0.0)\n"
      << "  --chip NAME         GPIO chip (default gpiochip0)\n"
      << "  --dc N              D/C GPIO line offset (required)\n"
      << "  --reset N           RESET GPIO line offset (required)\n"
      << "  --backlight N       BL GPIO line offset; omit if tied to 3.3V\n"
      << "  --width N           visible width (default 80)\n"
      << "  --height N          visible height (default 160)\n"
      << "  --x-offset N        controller X offset (default 26)\n"
      << "  --y-offset N        controller Y offset (default 1)\n"
      << "  --rotation 0..3     MADCTL rotation (default 0)\n"
      << "  --speed HZ          SPI speed (default 8000000)\n"
      << "  --rgb               use RGB rather than BGR order\n"
      << "  --invert            enable display inversion\n"
      << "  --image FILE.ppm    show binary PPM P6 image at exact panel size\n";
}

Args parse(int argc, char **argv) {
  Args a;
  for (int i = 1; i < argc; ++i) {
    std::string k = argv[i];
    auto value = [&]() -> std::string {
      if (++i >= argc)
        throw std::runtime_error("Missing value for " + k);
      return argv[i];
    };
    if (k == "--spi")
      a.spi = value();
    else if (k == "--chip")
      a.chip = value();
    else if (k == "--dc")
      a.dc = std::stoi(value());
    else if (k == "--reset")
      a.reset = std::stoi(value());
    else if (k == "--backlight")
      a.backlight = std::stoi(value());
    else if (k == "--width")
      a.cfg.width = std::stoi(value());
    else if (k == "--height")
      a.cfg.height = std::stoi(value());
    else if (k == "--x-offset")
      a.cfg.x_offset = std::stoi(value());
    else if (k == "--y-offset")
      a.cfg.y_offset = std::stoi(value());
    else if (k == "--rotation")
      a.cfg.rotation = std::stoi(value());
    else if (k == "--speed")
      a.cfg.spi_speed_hz = static_cast<uint32_t>(std::stoul(value()));
    else if (k == "--rgb")
      a.cfg.bgr = false;
    else if (k == "--invert")
      a.cfg.invert = true;
    else if (k == "--image")
      a.image = value();
    else if (k == "--help" || k == "-h") {
      usage(argv[0]);
      std::exit(0);
    } else
      throw std::runtime_error("Unknown option: " + k);
  }
  if (a.dc < 0 || a.reset < 0)
    throw std::runtime_error("--dc and --reset are required");
  return a;
}
} // namespace

int main(int argc, char **argv) {
  try {
    const auto args = parse(argc, argv);
    St7735s lcd(args.spi, args.chip, static_cast<unsigned>(args.dc),
                static_cast<unsigned>(args.reset), args.backlight, args.cfg);
    lcd.initialize();

    if (!args.image.empty()) {
      if (!lcd.loadPpm(args.image))
        throw std::runtime_error(
            "PPM must be binary P6 and exactly match panel dimensions");
    } else {
      constexpr auto BLACK = St7735s::rgb565(0, 0, 0);
      constexpr auto WHITE = St7735s::rgb565(255, 255, 255);
      constexpr auto RED = St7735s::rgb565(255, 0, 0);
      constexpr auto GREEN = St7735s::rgb565(0, 255, 0);
      constexpr auto BLUE = St7735s::rgb565(0, 80, 255);
      constexpr auto YELLOW = St7735s::rgb565(255, 220, 0);
      constexpr auto CYAN = St7735s::rgb565(0, 255, 255);

      lcd.clear(BLACK);
      int band = lcd.height() / 6;
      lcd.fillRect(0, 0, lcd.width(), band, RED);
      lcd.fillRect(0, band, lcd.width(), band, GREEN);
      lcd.fillRect(0, band * 2, lcd.width(), band, BLUE);
      lcd.fillRect(0, band * 3, lcd.width(), band, YELLOW);
      lcd.fillRect(0, band * 4, lcd.width(), band, CYAN);
      lcd.fillRect(0, band * 5, lcd.width(), lcd.height() - band * 5, WHITE);
      lcd.drawRect(2, 2, lcd.width() - 4, lcd.height() - 4, WHITE);
      lcd.fillRect(4, lcd.height() / 2 - 17, lcd.width() - 8, 34, BLACK);
      lcd.drawText(8, lcd.height() / 2 - 13, "JETSON", WHITE, BLACK, 2);
      lcd.drawText(10, lcd.height() / 2 + 5, "ST7735S", YELLOW, BLACK, 1);
      lcd.drawCircle(lcd.width() / 2, lcd.height() - 16, 10, RED);
    }
    lcd.display();
    std::cout << "Display update complete. Press Enter to turn backlight off "
                 "and exit.\n";
    std::cin.get();
    lcd.setBacklight(false);
    return 0;
  } catch (const std::exception &e) {
    std::cerr << "Error: " << e.what() << '\n';
    return 1;
  }
}
