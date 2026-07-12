#include "st7735s.hpp"

#include <gpiod.h>
#include <linux/spi/spidev.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cerrno>
#include <cmath>
#include <cstring>
#include <fcntl.h>
#include <fstream>
#include <stdexcept>
#include <string>
#include <system_error>
#include <sys/ioctl.h>
#include <thread>
#include <unistd.h>

namespace {
constexpr uint8_t SWRESET = 0x01;
constexpr uint8_t SLPOUT = 0x11;
constexpr uint8_t NORON = 0x13;
constexpr uint8_t INVOFF = 0x20;
constexpr uint8_t INVON = 0x21;
constexpr uint8_t DISPOFF = 0x28;
constexpr uint8_t DISPON = 0x29;
constexpr uint8_t CASET = 0x2A;
constexpr uint8_t RASET = 0x2B;
constexpr uint8_t RAMWR = 0x2C;
constexpr uint8_t MADCTL = 0x36;
constexpr uint8_t COLMOD = 0x3A;
constexpr uint8_t FRMCTR1 = 0xB1;
constexpr uint8_t FRMCTR2 = 0xB2;
constexpr uint8_t FRMCTR3 = 0xB3;
constexpr uint8_t INVCTR = 0xB4;
constexpr uint8_t PWCTR1 = 0xC0;
constexpr uint8_t PWCTR2 = 0xC1;
constexpr uint8_t PWCTR3 = 0xC2;
constexpr uint8_t PWCTR4 = 0xC3;
constexpr uint8_t PWCTR5 = 0xC4;
constexpr uint8_t VMCTR1 = 0xC5;
constexpr uint8_t GMCTRP1 = 0xE0;
constexpr uint8_t GMCTRN1 = 0xE1;

void sleepMs(int ms) {
  std::this_thread::sleep_for(std::chrono::milliseconds(ms));
}

// 5x7 font, ASCII 0x20..0x7E. Each byte is one vertical column, LSB at top.
constexpr uint8_t FONT[95][5] = {
    {0, 0, 0, 0, 0},        {0, 0, 95, 0, 0},      {0, 7, 0, 7, 0},
    {20, 127, 20, 127, 20}, {36, 42, 127, 42, 18}, {35, 19, 8, 100, 98},
    {54, 73, 85, 34, 80},   {0, 5, 3, 0, 0},       {0, 28, 34, 65, 0},
    {0, 65, 34, 28, 0},     {20, 8, 62, 8, 20},    {8, 8, 62, 8, 8},
    {0, 80, 48, 0, 0},      {8, 8, 8, 8, 8},       {0, 96, 96, 0, 0},
    {32, 16, 8, 4, 2},      {62, 81, 73, 69, 62},  {0, 66, 127, 64, 0},
    {66, 97, 81, 73, 70},   {33, 65, 69, 75, 49},  {24, 20, 18, 127, 16},
    {39, 69, 69, 69, 57},   {60, 74, 73, 73, 48},  {1, 113, 9, 5, 3},
    {54, 73, 73, 73, 54},   {6, 73, 73, 41, 30},   {0, 54, 54, 0, 0},
    {0, 86, 54, 0, 0},      {8, 20, 34, 65, 0},    {20, 20, 20, 20, 20},
    {0, 65, 34, 20, 8},     {2, 1, 81, 9, 6},      {50, 73, 121, 65, 62},
    {126, 17, 17, 17, 126}, {127, 73, 73, 73, 54}, {62, 65, 65, 65, 34},
    {127, 65, 65, 34, 28},  {127, 73, 73, 73, 65}, {127, 9, 9, 9, 1},
    {62, 65, 73, 73, 122},  {127, 8, 8, 8, 127},   {0, 65, 127, 65, 0},
    {32, 64, 65, 63, 1},    {127, 8, 20, 34, 65},  {127, 64, 64, 64, 64},
    {127, 2, 12, 2, 127},   {127, 4, 8, 16, 127},  {62, 65, 65, 65, 62},
    {127, 9, 9, 9, 6},      {62, 65, 81, 33, 94},  {127, 9, 25, 41, 70},
    {70, 73, 73, 73, 49},   {1, 1, 127, 1, 1},     {63, 64, 64, 64, 63},
    {31, 32, 64, 32, 31},   {63, 64, 56, 64, 63},  {99, 20, 8, 20, 99},
    {3, 4, 120, 4, 3},      {97, 81, 73, 69, 67},  {0, 127, 65, 65, 0},
    {2, 4, 8, 16, 32},      {0, 65, 65, 127, 0},   {4, 2, 1, 2, 4},
    {64, 64, 64, 64, 64},   {0, 1, 2, 4, 0},       {32, 84, 84, 84, 120},
    {127, 72, 68, 68, 56},  {56, 68, 68, 68, 32},  {56, 68, 68, 72, 127},
    {56, 84, 84, 84, 24},   {8, 126, 9, 1, 2},     {12, 82, 82, 82, 62},
    {127, 8, 4, 4, 120},    {0, 68, 125, 64, 0},   {32, 64, 68, 61, 0},
    {127, 16, 40, 68, 0},   {0, 65, 127, 64, 0},   {124, 4, 24, 4, 120},
    {124, 8, 4, 4, 120},    {56, 68, 68, 68, 56},  {124, 20, 20, 20, 8},
    {8, 20, 20, 24, 124},   {124, 8, 4, 4, 8},     {72, 84, 84, 84, 32},
    {4, 63, 68, 64, 32},    {60, 64, 64, 32, 124}, {28, 32, 64, 32, 28},
    {60, 64, 48, 64, 60},   {68, 40, 16, 40, 68},  {12, 80, 80, 80, 60},
    {68, 100, 84, 76, 68},  {0, 8, 54, 65, 0},     {0, 0, 127, 0, 0},
    {0, 65, 54, 8, 0},      {2, 1, 2, 4, 2}};
} // namespace

struct St7735s::GpioLine {
  gpiod_line *line = nullptr;
  void set(int value) {
    if (gpiod_line_set_value(line, value) < 0) {
      throw std::runtime_error("gpiod_line_set_value failed");
    }
  }
};

St7735s::St7735s(const std::string &spi_device, const std::string &gpio_chip,
                 unsigned int dc_offset, unsigned int reset_offset,
                 int backlight_offset, DisplayConfig config)
    : spi_device_(spi_device), gpio_chip_(gpio_chip), dc_offset_(dc_offset),
      reset_offset_(reset_offset), backlight_offset_(backlight_offset),
      config_(config),
      framebuffer_(static_cast<std::size_t>(config.width * config.height), 0) {
  if (config.width <= 0 || config.height <= 0) {
    throw std::invalid_argument("Invalid display dimensions");
  }
  openSpi();
  openGpio();
}

St7735s::~St7735s() {
  try {
    setBacklight(false);
  } catch (...) {
  }
  if (backlight_) {
    gpiod_line_release(backlight_->line);
    delete backlight_;
  }
  if (reset_) {
    gpiod_line_release(reset_->line);
    delete reset_;
  }
  if (dc_) {
    gpiod_line_release(dc_->line);
    delete dc_;
  }
  if (gpio_chip_handle_)
    gpiod_chip_close(static_cast<gpiod_chip *>(gpio_chip_handle_));
  if (spi_fd_ >= 0)
    close(spi_fd_);
}

void St7735s::openSpi() {
  spi_fd_ = open(spi_device_.c_str(), O_RDWR);
  if (spi_fd_ < 0)
    throw std::runtime_error("Cannot open SPI device: " + spi_device_);
  uint8_t mode = SPI_MODE_0;
  uint8_t bits = 8;
  if (ioctl(spi_fd_, SPI_IOC_WR_MODE, &mode) < 0 ||
      ioctl(spi_fd_, SPI_IOC_WR_BITS_PER_WORD, &bits) < 0 ||
      ioctl(spi_fd_, SPI_IOC_WR_MAX_SPEED_HZ, &config_.spi_speed_hz) < 0) {
    throw std::runtime_error("Failed to configure SPI");
  }
}

void St7735s::openGpio() {
  auto *chip = gpiod_chip_open_by_name(gpio_chip_.c_str());
  if (!chip)
    throw std::runtime_error("Cannot open GPIO chip: " + gpio_chip_);
  gpio_chip_handle_ = chip;

  auto requestOutput = [chip](unsigned int offset, int initial,
                              const char *consumer) {
    auto *line = gpiod_chip_get_line(chip, offset);
    if (!line || gpiod_line_request_output(line, consumer, initial) < 0)
      throw std::runtime_error(std::string("Cannot request GPIO line: ") +
                               consumer);
    auto *wrapper = new GpioLine;
    wrapper->line = line;
    return wrapper;
  };

  dc_ = requestOutput(dc_offset_, 0, "st7735s-dc");
  reset_ = requestOutput(reset_offset_, 1, "st7735s-reset");
  if (backlight_offset_ >= 0)
    backlight_ = requestOutput(static_cast<unsigned int>(backlight_offset_), 0,
                               "st7735s-bl");
}

void St7735s::writeSpi(const uint8_t *values, std::size_t size) {
  // spidev limits the total data in one SPI_IOC_MESSAGE to its buffer size
  // (4096 bytes by default).  A full RGB565 frame is much larger, so split it
  // into requests that work with the default configuration.
  constexpr std::size_t MAX_TRANSFER_SIZE = 4096;
  while (size > 0) {
    const auto chunk = std::min(size, MAX_TRANSFER_SIZE);
    spi_ioc_transfer transfer{};
    transfer.tx_buf = reinterpret_cast<uintptr_t>(values);
    transfer.len = static_cast<uint32_t>(chunk);
    transfer.speed_hz = config_.spi_speed_hz;
    transfer.bits_per_word = 8;
    if (ioctl(spi_fd_, SPI_IOC_MESSAGE(1), &transfer) < 0) {
      const int error = errno;
      throw std::system_error(error, std::generic_category(),
                              "SPI transfer failed");
    }
    values += chunk;
    size -= chunk;
  }
}

void St7735s::command(uint8_t value) {
  dc_->set(0);
  writeSpi(&value, 1);
}
void St7735s::data(uint8_t value) {
  dc_->set(1);
  writeSpi(&value, 1);
}
void St7735s::data(const uint8_t *values, std::size_t size) {
  dc_->set(1);
  writeSpi(values, size);
}

void St7735s::hardwareReset() {
  reset_->set(1);
  sleepMs(10);
  reset_->set(0);
  sleepMs(20);
  reset_->set(1);
  sleepMs(120);
}

uint8_t St7735s::madctlValue() const {
  constexpr uint8_t MY = 0x80, MX = 0x40, MV = 0x20, BGR = 0x08;
  uint8_t v = config_.bgr ? BGR : 0;
  switch ((config_.rotation % 4 + 4) % 4) {
  case 0:
    v |= MX | MY;
    break;
  case 1:
    v |= MY | MV;
    break;
  case 2:
    break;
  case 3:
    v |= MX | MV;
    break;
  }
  return v;
}

void St7735s::initialize() {
  hardwareReset();
  command(SWRESET);
  sleepMs(150);
  command(SLPOUT);
  sleepMs(120);

  command(FRMCTR1);
  const uint8_t f1[] = {0x01, 0x2C, 0x2D};
  data(f1, sizeof(f1));
  command(FRMCTR2);
  data(f1, sizeof(f1));
  command(FRMCTR3);
  const uint8_t f3[] = {0x01, 0x2C, 0x2D, 0x01, 0x2C, 0x2D};
  data(f3, sizeof(f3));
  command(INVCTR);
  data(0x07);
  command(PWCTR1);
  const uint8_t p1[] = {0xA2, 0x02, 0x84};
  data(p1, sizeof(p1));
  command(PWCTR2);
  data(0xC5);
  command(PWCTR3);
  const uint8_t p3[] = {0x0A, 0x00};
  data(p3, sizeof(p3));
  command(PWCTR4);
  const uint8_t p4[] = {0x8A, 0x2A};
  data(p4, sizeof(p4));
  command(PWCTR5);
  const uint8_t p5[] = {0x8A, 0xEE};
  data(p5, sizeof(p5));
  command(VMCTR1);
  data(0x0E);
  command(INVOFF);
  command(MADCTL);
  data(madctlValue());
  command(COLMOD);
  data(0x05); // RGB565, 16 bit/pixel

  command(GMCTRP1);
  const uint8_t gp[] = {0x02, 0x1C, 0x07, 0x12, 0x37, 0x32, 0x29, 0x2D,
                        0x29, 0x25, 0x2B, 0x39, 0x00, 0x01, 0x03, 0x10};
  data(gp, sizeof(gp));
  command(GMCTRN1);
  const uint8_t gn[] = {0x03, 0x1D, 0x07, 0x06, 0x2E, 0x2C, 0x29, 0x2D,
                        0x2E, 0x2E, 0x37, 0x3F, 0x00, 0x00, 0x02, 0x10};
  data(gn, sizeof(gn));

  command(NORON);
  sleepMs(10);
  command(config_.invert ? INVON : INVOFF);
  command(DISPON);
  sleepMs(100);
  setBacklight(true);
}

void St7735s::setBacklight(bool enabled) {
  if (backlight_)
    backlight_->set(enabled ? 1 : 0);
}

void St7735s::setAddressWindow(int x0, int y0, int x1, int y1) {
  x0 += config_.x_offset;
  x1 += config_.x_offset;
  y0 += config_.y_offset;
  y1 += config_.y_offset;
  command(CASET);
  const uint8_t xs[] = {static_cast<uint8_t>(x0 >> 8), static_cast<uint8_t>(x0),
                        static_cast<uint8_t>(x1 >> 8),
                        static_cast<uint8_t>(x1)};
  data(xs, sizeof(xs));
  command(RASET);
  const uint8_t ys[] = {static_cast<uint8_t>(y0 >> 8), static_cast<uint8_t>(y0),
                        static_cast<uint8_t>(y1 >> 8),
                        static_cast<uint8_t>(y1)};
  data(ys, sizeof(ys));
  command(RAMWR);
}

void St7735s::clear(uint16_t color) {
  std::fill(framebuffer_.begin(), framebuffer_.end(), color);
}

void St7735s::display() {
  setAddressWindow(0, 0, config_.width - 1, config_.height - 1);
  std::vector<uint8_t> bytes(framebuffer_.size() * 2);
  for (std::size_t i = 0; i < framebuffer_.size(); ++i) {
    bytes[2 * i] = static_cast<uint8_t>(framebuffer_[i] >> 8);
    bytes[2 * i + 1] = static_cast<uint8_t>(framebuffer_[i]);
  }
  data(bytes.data(), bytes.size());
}

void St7735s::drawPixel(int x, int y, uint16_t color) {
  if (x < 0 || y < 0 || x >= config_.width || y >= config_.height)
    return;
  framebuffer_[static_cast<std::size_t>(y * config_.width + x)] = color;
}

void St7735s::drawLine(int x0, int y0, int x1, int y1, uint16_t color) {
  int dx = std::abs(x1 - x0), sx = x0 < x1 ? 1 : -1;
  int dy = -std::abs(y1 - y0), sy = y0 < y1 ? 1 : -1;
  int err = dx + dy;
  for (;;) {
    drawPixel(x0, y0, color);
    if (x0 == x1 && y0 == y1)
      break;
    int e2 = 2 * err;
    if (e2 >= dy) {
      err += dy;
      x0 += sx;
    }
    if (e2 <= dx) {
      err += dx;
      y0 += sy;
    }
  }
}

void St7735s::drawRect(int x, int y, int w, int h, uint16_t c) {
  drawLine(x, y, x + w - 1, y, c);
  drawLine(x, y + h - 1, x + w - 1, y + h - 1, c);
  drawLine(x, y, x, y + h - 1, c);
  drawLine(x + w - 1, y, x + w - 1, y + h - 1, c);
}
void St7735s::fillRect(int x, int y, int w, int h, uint16_t c) {
  for (int yy = std::max(0, y); yy < std::min(config_.height, y + h); ++yy)
    for (int xx = std::max(0, x); xx < std::min(config_.width, x + w); ++xx)
      drawPixel(xx, yy, c);
}
void St7735s::drawCircle(int cx, int cy, int r, uint16_t c) {
  int x = r, y = 0, err = 0;
  while (x >= y) {
    drawPixel(cx + x, cy + y, c);
    drawPixel(cx + y, cy + x, c);
    drawPixel(cx - y, cy + x, c);
    drawPixel(cx - x, cy + y, c);
    drawPixel(cx - x, cy - y, c);
    drawPixel(cx - y, cy - x, c);
    drawPixel(cx + y, cy - x, c);
    drawPixel(cx + x, cy - y, c);
    ++y;
    if (err <= 0)
      err += 2 * y + 1;
    if (err > 0) {
      --x;
      err -= 2 * x + 1;
    }
  }
}
void St7735s::fillCircle(int cx, int cy, int r, uint16_t c) {
  for (int y = -r; y <= r; ++y) {
    int span = static_cast<int>(std::sqrt(static_cast<double>(r * r - y * y)));
    drawLine(cx - span, cy + y, cx + span, cy + y, c);
  }
}

void St7735s::drawChar(int x, int y, char c, uint16_t fg, uint16_t bg,
                       int scale) {
  if (c < ' ' || c > '~' || scale < 1)
    return;
  const auto &glyph = FONT[static_cast<unsigned char>(c) - 32];
  for (int col = 0; col < 6; ++col) {
    uint8_t bits = col < 5 ? glyph[col] : 0;
    for (int row = 0; row < 8; ++row) {
      uint16_t color = (bits & (1u << row)) ? fg : bg;
      fillRect(x + col * scale, y + row * scale, scale, scale, color);
    }
  }
}
void St7735s::drawText(int x, int y, const std::string &text, uint16_t fg,
                       uint16_t bg, int scale) {
  int cx = x, cy = y;
  for (char c : text) {
    if (c == '\n') {
      cx = x;
      cy += 8 * scale;
      continue;
    }
    drawChar(cx, cy, c, fg, bg, scale);
    cx += 6 * scale;
  }
}

bool St7735s::loadPpm(const std::string &path) {
  std::ifstream in(path, std::ios::binary);
  if (!in)
    return false;
  std::string magic;
  int w = 0, h = 0, maxv = 0;
  in >> magic >> w >> h >> maxv;
  in.get();
  if (magic != "P6" || w != config_.width || h != config_.height || maxv != 255)
    return false;
  std::vector<uint8_t> rgb(static_cast<std::size_t>(w * h * 3));
  in.read(reinterpret_cast<char *>(rgb.data()),
          static_cast<std::streamsize>(rgb.size()));
  if (!in)
    return false;
  for (int i = 0; i < w * h; ++i)
    framebuffer_[static_cast<std::size_t>(i)] =
        rgb565(rgb[3 * i], rgb[3 * i + 1], rgb[3 * i + 2]);
  return true;
}
