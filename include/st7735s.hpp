#pragma once

#include <cstdint>
#include <string>
#include <vector>

struct DisplayConfig {
    int width = 80;
    int height = 160;
    int x_offset = 26;
    int y_offset = 1;
    int rotation = 0;
    uint32_t spi_speed_hz = 8000000;
    bool bgr = true;
    bool invert = false;
};

class St7735s {
public:
    St7735s(const std::string& spi_device,
            const std::string& gpio_chip,
            unsigned int dc_offset,
            unsigned int reset_offset,
            int backlight_offset,
            DisplayConfig config);
    ~St7735s();

    St7735s(const St7735s&) = delete;
    St7735s& operator=(const St7735s&) = delete;

    void initialize();
    void setBacklight(bool enabled);
    void clear(uint16_t color);
    void display();

    void drawPixel(int x, int y, uint16_t color);
    void drawLine(int x0, int y0, int x1, int y1, uint16_t color);
    void drawRect(int x, int y, int w, int h, uint16_t color);
    void fillRect(int x, int y, int w, int h, uint16_t color);
    void drawCircle(int cx, int cy, int radius, uint16_t color);
    void fillCircle(int cx, int cy, int radius, uint16_t color);
    void drawChar(int x, int y, char c, uint16_t fg, uint16_t bg, int scale = 1);
    void drawText(int x, int y, const std::string& text,
                  uint16_t fg, uint16_t bg, int scale = 1);

    bool loadPpm(const std::string& path);

    int width() const { return config_.width; }
    int height() const { return config_.height; }

    static constexpr uint16_t rgb565(uint8_t r, uint8_t g, uint8_t b) {
        return static_cast<uint16_t>(((r & 0xF8u) << 8u) |
                                     ((g & 0xFCu) << 3u) |
                                     (b >> 3u));
    }

private:
    struct GpioLine;

    void openSpi();
    void openGpio();
    void command(uint8_t value);
    void data(uint8_t value);
    void data(const uint8_t* values, std::size_t size);
    void writeSpi(const uint8_t* values, std::size_t size);
    void hardwareReset();
    void setAddressWindow(int x0, int y0, int x1, int y1);
    uint8_t madctlValue() const;

    std::string spi_device_;
    std::string gpio_chip_;
    unsigned int dc_offset_;
    unsigned int reset_offset_;
    int backlight_offset_;
    DisplayConfig config_;

    int spi_fd_ = -1;
    void* gpio_chip_handle_ = nullptr;
    GpioLine* dc_ = nullptr;
    GpioLine* reset_ = nullptr;
    GpioLine* backlight_ = nullptr;
    std::vector<uint16_t> framebuffer_;
};
