#pragma once
#include "board.hpp"

// Existing app layouts use logical 320x240 coordinates. Scale drawing directly
// to the physical panel, with no full-screen framebuffer allocation.
class UiCanvas {
  static int sx(int x) { return x * tft.width() / 320; }
  static int sy(int y) { return uiPhysicalY(y); }
public:
  void setClipRect(int x,int y,int w,int h) { tft.setClipRect(sx(x),sy(y),sx(x+w)-sx(x),sy(y+h)-sy(y)); }
  void clearClipRect() { tft.clearClipRect(); }
  void fillScreen(uint16_t c) { tft.fillScreen(c); }
  void fillRect(int x,int y,int w,int h,uint16_t c) { tft.fillRect(sx(x),sy(y),sx(x+w)-sx(x),sy(y+h)-sy(y),c); }
  void fillRoundRect(int x,int y,int w,int h,int r,uint16_t c) { tft.fillRoundRect(sx(x),sy(y),sx(x+w)-sx(x),sy(y+h)-sy(y),sy(r),c); }
  void drawCircle(int x,int y,int r,uint16_t c) { tft.drawCircle(sx(x),sy(y),sy(r),c); }
  void fillCircle(int x,int y,int r,uint16_t c) { tft.fillCircle(sx(x),sy(y),sy(r),c); }
  void fillTriangle(int x1,int y1,int x2,int y2,int x3,int y3,uint16_t c) { tft.fillTriangle(sx(x1),sy(y1),sx(x2),sy(y2),sx(x3),sy(y3),c); }
  void drawFastHLine(int x,int y,int w,uint16_t c) { tft.drawFastHLine(sx(x),sy(y),sx(x+w)-sx(x),c); }
  void drawFastVLine(int x,int y,int h,uint16_t c) { tft.drawFastVLine(sx(x),sy(y),sy(y+h)-sy(y),c); }
  void setTextDatum(lgfx::textdatum_t datum) { tft.setTextDatum(datum); }
  void setTextColor(uint16_t c) { tft.setTextColor(c); }
  void setTextColor(uint16_t c,uint16_t bg) { tft.setTextColor(c,bg); }
  void setTextSize(float s) { tft.setTextSize(s*tft.width()/320.0f,videoPortrait?s*tft.width()/320.0f:s*tft.height()/240.0f); }
  void drawString(const char* s,int x,int y) { tft.drawString(s,sx(x),sy(y)); }
};
