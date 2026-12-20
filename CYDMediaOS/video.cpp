#include "video.hpp"

Playback playback = Playback::Idle;
const char *videoError = "";
uint32_t frameCount = 0;
static File file;
static constexpr size_t FRAME_MAX = 65536;
static uint8_t *frame = nullptr;
static uint8_t input[2048];
static size_t pos = 0, used = 0;
static uint32_t nextFrame = 0, interval = 66667;

static int getByte() {
  if (pos == used) { int n = file.read(input, sizeof(input)); if (n <= 0) return -1; used = n; pos = 0; }
  return input[pos++];
}
void closeVideo() {
  if (file) file.close(); free(frame); frame = nullptr; pos = used = 0; playback = Playback::Idle;
}
static void stop(Playback state, const char *message) {
  closeVideo(); playback = state; videoError = message;
}
bool openVideo(const String &path) {
  closeVideo(); frameCount = 0; videoError = "";
  if (!sdReady) { stop(Playback::Error, "SD card unavailable"); return false; }
  String ratePath = path.substring(0, path.lastIndexOf('.')) + ".fps";
  File rate = SD.open(ratePath); int fps = 15;
  if (rate) { char buf[8] = {}; size_t n = rate.readBytes(buf, sizeof(buf)-1); rate.close(); buf[n] = 0;
    if (atoi(buf) == 24) fps = 24; }
  interval = 1000000UL / fps;
  file = SD.open(path); if (!file || file.isDirectory() || !file.size()) { stop(Playback::Error, "Cannot open video"); return false; }
  frame = static_cast<uint8_t *>(malloc(FRAME_MAX));
  if (!frame) { stop(Playback::Error, "Not enough memory"); return false; }
  tft.fillScreen(TFT_BLACK); nextFrame = micros(); playback = Playback::Playing; return true;
}
void setPaused(bool paused) {
  if (paused && playback == Playback::Playing) playback = Playback::Paused;
  if (!paused && playback == Playback::Paused) { nextFrame = micros(); playback = Playback::Playing; }
}
void tickVideo() {
  if (playback != Playback::Playing || int32_t(micros()-nextFrame) < 0) return;
  int first = getByte();
  if (first < 0) { stop(frameCount ? Playback::Ended : Playback::Error, frameCount ? "End of video" : "No JPEG frames"); return; }
  int second = getByte();
  if (first != 0xff || second != 0xd8) { stop(Playback::Error, "Invalid MJPEG frame"); return; }
  frame[0] = 0xff; frame[1] = 0xd8;
  size_t len = 2; bool finished = false, entropy = false;
  auto take = [&]() -> int {
    if (len >= FRAME_MAX) return -1; int c = getByte(); if (c >= 0) frame[len++] = c; return c;
  };
  while (len < FRAME_MAX) {
    int c = take(); if (c < 0) break;
    if (entropy) { if (c != 0xff) continue; }
    else if (c != 0xff) break;
    do { c = take(); } while (c == 0xff);
    if (c < 0) break;
    if (entropy && (c == 0 || (c >= 0xd0 && c <= 0xd7))) continue;
    if (entropy && c == 0xd9) { finished = true; break; }
    if (c == 0 || c == 0xd8 || c == 0xd9 || (c >= 0xd0 && c <= 0xd7)) break;
    int hi = take(), lo = take(); if (hi < 0 || lo < 0) break;
    int segment = (hi << 8) | lo; if (segment < 2 || len + segment - 2 > FRAME_MAX) break;
    bool complete = true;
    for (int i=2; i<segment; ++i) { if (take() < 0) { complete = false; break; } }
    if (!complete) break;
    entropy = c == 0xda;
  }
  if (!finished) { stop(Playback::Error, len == FRAME_MAX ? "Frame exceeds 64 KiB" : "Truncated video frame"); return; }
  // Preserve the aspect ratio of the existing 320x240 media on the wider panel.
  bool rendered = CYD_40
    ? tft.drawJpg(frame, len, 26, 0, 427, 320, 0, 0, 4.0f/3.0f, 4.0f/3.0f)
    : tft.drawJpg(frame, len, 0, 0, 320, 240);
  if (!rendered) { stop(Playback::Error, "JPEG decode failed"); return; }
  ++frameCount;
  nextFrame += interval;
  if (int32_t(micros()-nextFrame) > int32_t(interval)) nextFrame = micros();
}
