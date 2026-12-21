#pragma once
#include "board.hpp"

enum class Playback { Idle, Playing, Paused, Ended, Error };
extern Playback playback;
extern const char *videoError;
extern uint32_t frameCount;
extern uint32_t totalFrames;
extern uint8_t videoFps;
const char *videoModeLabel();
const char *videoSpeedLabel();
void cycleVideoMode();
void cycleVideoSpeed();
void initVideoSettings();
uint16_t videoRenderedFpsTenths();
uint32_t videoPositionFrame();
// Return false to skip the legacy index scan and play without seeking.
using IndexProgress = bool (*)(uint32_t, uint32_t);
bool openVideo(const String &path, IndexProgress progress = nullptr);
bool tickVideo();
void setPaused(bool paused);
void closeVideo();
void setVideoOverlay(bool visible);
bool redrawVideo();
bool canSeekVideo();
bool seekVideo(uint32_t target, bool resume);

uint16_t videoAudioDelay();
void cycleVideoAudioDelay();
bool videoHasAudio();
