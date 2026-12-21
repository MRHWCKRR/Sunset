#pragma once
#include "board.hpp"
// Main-loop-only decoder. Output is signed 44.1 kHz stereo PCM.
bool mp3Open(File &source,uint32_t &bytes);
size_t mp3Read(uint8_t *dest,size_t bytes);
bool mp3Seek(uint32_t bytes);
void mp3Close();
