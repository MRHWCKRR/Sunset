#pragma once
#include <Arduino.h>
#include <SPI.h>
#include <SD.h>
#include <Preferences.h>
#include <LovyanGFX.hpp>

#ifndef CYD_ST7789
#define CYD_ST7789 0
#endif
#ifndef CYD_40
#define CYD_40 1
#endif
#ifndef CYD_PANEL_INVERT
#define CYD_PANEL_INVERT 0
#endif
#ifndef CYD_PANEL_RGB_ORDER
#define CYD_PANEL_RGB_ORDER CYD_ST7789
#endif

// Experimental DMA on the 4-inch board. Set to 0 and reflash if LCD,
// touch or SD operation regresses; the original initialization is retained.
#ifndef CYD_LCD_DMA
#define CYD_LCD_DMA 1
#endif
#ifndef CYD_VIDEO_PREFETCH
#define CYD_VIDEO_PREFETCH 1
#endif
// Install JPEGDEC by Larry Bank in Arduino Library Manager for Turbo mode.
// Set to 0 to compile the previous decoder without that dependency.
#ifndef CYD_JPEGDEC
#define CYD_JPEGDEC 1
#endif

#if CYD_40
// The LCD already owns SPI2 and configured all three bus pins. The stock
// XPT2046 init calls spi::init again, which was observed to stop LCD updates.
// Keep LovyanGFX's tested touch sampling/transaction logic, but never reset
// or reconfigure the shared SPI peripheral during touch initialization.
class SharedBusTouch : public lgfx::Touch_XPT2046 {
public:
  bool init() override {
    // CS33 and IRQ36 were configured by initBoard(), before the LCD.
    _inited = true;
    return true;
  }
};
#endif

class BoardDisplay : public lgfx::LGFX_Device {
  lgfx::Bus_SPI bus;
#if CYD_40
  lgfx::Panel_ST7796 panel;
  SharedBusTouch touchController;
#elif CYD_ST7789
  lgfx::Panel_ST7789 panel;
#else
  lgfx::Panel_ILI9341 panel;
#endif
  lgfx::Light_PWM light;
public:
  void setDisplayClock(uint32_t hz) { bus.setClock(hz); }
  BoardDisplay() {
    auto b = bus.config();
    b.spi_host = SPI2_HOST; b.spi_mode = 0; b.freq_write = CYD_40 ? 20000000 : 40000000;
    b.pin_sclk = 14; b.pin_mosi = 13; b.pin_miso = 12; b.pin_dc = 2;
    b.dma_channel = CYD_40 ? CYD_LCD_DMA : 1;
#if !CYD_40
    b.freq_read = 16000000; b.spi_3wire = false; b.use_lock = true;
#endif
    bus.config(b); panel.setBus(&bus);
    auto p = panel.config();
    p.pin_cs = 15; p.pin_rst = -1; p.pin_busy = -1;
    p.memory_width = CYD_40 ? 320 : 240; p.memory_height = CYD_40 ? 480 : 320;
    p.panel_width = p.memory_width; p.panel_height = p.memory_height;
    p.offset_x = 0; p.offset_y = 0; p.offset_rotation = 0; p.readable = !CYD_40;
    p.invert = CYD_PANEL_INVERT; p.rgb_order = CYD_PANEL_RGB_ORDER;
    p.bus_shared = CYD_40; panel.config(p);
    auto l = light.config(); l.pin_bl = CYD_40 ? 27 : 21; l.invert = false; l.freq = 12000; l.pwm_channel = 7;
    #if CYD_40
    auto tc = touchController.config();
    tc.spi_host = SPI2_HOST; tc.pin_sclk = 14; tc.pin_mosi = 13; tc.pin_miso = 12;
    tc.pin_cs = 33; tc.pin_int = 36; tc.freq = 1000000; tc.bus_shared = true;
    touchController.config(tc);
    #endif
    #if !CYD_40
    light.config(l); panel.setLight(&light);
    #endif
    setPanel(&panel);
  }
  void initSharedTouch() {
#if CYD_40
    panel.setTouch(&touchController);
    panel.initTouch();
#endif
  }
};

extern BoardDisplay tft;
extern Preferences prefs;
extern bool sdReady;
extern bool sdFastMode;
extern uint32_t sdClockHz;
extern uint8_t brightness;

struct RawTouch { int a, b; };
struct TouchMap { int16_t x0, x1, y0, y1; bool swap; };
extern TouchMap touchMap;

void initBoard();
bool mountCard();
bool readRawTouch(RawTouch &p);
void mapTouch(const RawTouch &p, int &x, int &y);
void setBrightness(uint8_t value);
void saveTouchMap(const TouchMap &m);

extern bool videoPortrait;
void setVideoPortrait(bool portrait);
int uiPhysicalY(int y);
int uiLogicalY(int y);
void setBacklightLevel(uint8_t value);
