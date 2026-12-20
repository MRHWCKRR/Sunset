#pragma once
#include "board.hpp"

enum class Playback { Idle, Playing, Paused, Ended, Error };
extern Playback playback;
extern const char *videoError;
extern uint32_t frameCount;
bool openVideo(const String &path);
void tickVideo();
void setPaused(bool paused);
void closeVideo();
