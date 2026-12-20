#pragma once
#include "board.hpp"

// Fast path for standard 320x240 JPEGs. On failure, caller falls back to
// LovyanGFX's original drawJpg, so unsupported JPEG layouts still work.
bool drawNativeStrips(const uint8_t *jpeg, size_t length, int x, int y);
void releaseVideoStrips();
