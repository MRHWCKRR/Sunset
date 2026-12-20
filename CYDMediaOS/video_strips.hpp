#pragma once
#include "board.hpp"

// Fast path for native-size JPEGs. On failure, caller falls back to
// LovyanGFX's original drawJpg, so unsupported JPEG layouts still work.
struct StripTiming { uint32_t dmaWait=0,submit=0; bool valid=false,fast=false; };
bool drawNativeStrips(const uint8_t *jpeg, size_t length, int x, int y, int width, int height, StripTiming &timing);
bool drawTurboStrips(const uint8_t *jpeg, size_t length, int x, int y, int width, int height, StripTiming &timing);
bool drawTurboScaled(const uint8_t *jpeg, size_t length, int x, int y, int width, int height, int outWidth, int outHeight, StripTiming &timing);
void releaseVideoStrips();
