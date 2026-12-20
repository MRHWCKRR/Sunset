# Sunset — CYD Media OS 0.1.6

An experimental touchscreen media firmware for the **4.0-inch ESP32-32E E32R40T**, ST7796S 320×480 panel (480×320 landscape), classic ESP32, 4 MB flash, no PSRAM, resistive XPT2046 touch. This edition defaults to the actual 4-inch board. The old 2.8-inch targets remain optional and are not suitable for the 4-inch board.

**Build status:** The owner confirmed v0.1.4 display/touch, v0.1.5 SD mounting, and v0.1.6 video/overlay playback work on their 4-inch board. v0.1.7 real-time playback is also confirmed working by the owner. v0.1.8 selectable playback sizes and 40 MHz video SPI were confirmed working. The owner measured 7.1 FPS Fit, 9.8 FPS Native, and 9.6 FPS Compact at 40 MHz with a 24 FPS source. v0.1.9 is hardware-confirmed: about 11.2 FPS Native with 18 ms SD read and 69 ms JPEG decode plus LCD transfer. v0.1.10 DMA and Native+ are hardware-confirmed: ~13.6 FPS Native+ with ~22 ms SD read plus ~50 ms decode/LCD. v0.1.11 overlaps SD reads with rendering, but the owner measured ~13 FPS with ~75–80 ms parallel reads. v0.1.12 reaches about 16.4 FPS on Native+ at 40 MHz, with ~10 ms read and ~50 ms decode/LCD. v0.1.13 adds an opt-in 80 MHz LCD clock; 40 MHz remains the default. v0.1.14 fixes timeline flicker confirmed by the owner; Parallel at 80 MHz reaches ~18.1–18.5 FPS, spending ~48 ms in CPU/other work and ~1 ms waiting for DMA. v0.1.15 adds experimental JPEGDEC RGB565 decoding with Turbo and Turbo+ modes. v0.1.15 was confirmed at 24.2 FPS using Turbo+, 40 MHz LCD and 20 MHz SD. v0.1.16 confirms aspect-preserving portrait playback at 270x480, around 11 FPS (80 MHz LCD, 20 MHz SD). v0.1.17 adds experimental Boost mode; not yet hardware-tested. The local ESP32 compiler cannot start because of an illegal system DLL relocation, so the new firmware still requires compilation and timing verification on the device.

## What is included

Touch launcher, real-time silent MJPEG player with overlay controls, timeline seeking, previous/next and pause/resume/replay, SD file browser, manually set clock, basic calculator, brightness adjustment and persistent touchscreen calibration. The clock does not have a battery-backed RTC; it starts from the last manually set time. Bluetooth audio, gallery, and network features are planned, not included in this release.

## Build and flash from Arduino IDE

1. Open **Boards Manager** and install `esp32 by Espressif Systems` (2.0.17 or 3.2.1). If needed, add `https://espressif.github.io/arduino-esp32/package_esp32_index.json` as an additional Boards Manager URL.
2. Install **LovyanGFX** and **JPEGDEC by Larry Bank** using Arduino Library Manager (JPEGDEC API checked against version 1.8.5). Install offered dependencies if prompted. If you want to build without JPEGDEC, set CYD_JPEGDEC to 0 in board.hpp; this removes the Turbo modes.
3. Open `CYDMediaOS/CYDMediaOS.ino`. The `.cpp` and `.hpp` files must remain in the same folder.
4. Select **ESP32 Dev Module**, 4MB flash, PSRAM disabled, default partition scheme. Start at upload speed 115200.
5. Leave `CYD_40` set to `1` in `board.hpp` for your 4-inch board. This uses ST7796S, native 480×320 landscape, backlight GPIO27 and shared LCD/touch SPI. No manual display rotation changes are needed. If colors are reversed or swapped, try changing `CYD_PANEL_INVERT` or `CYD_PANEL_RGB_ORDER` respectively.
6. Connect a USB-A to USB-C **data** cable, select the COM port, and upload. Do not attach external modules during initial testing. If connection fails, hold BOOT while upload starts, then release; RESET to reboot if necessary.

Alternatively, install PlatformIO and run `pio run -e st7796_40` from this folder; use `pio run -e st7796_40 -t upload` to flash. These environments are configuration targets, not independently verified builds.

## Boost mode (v0.1.17)

Turbo+ remains the default and unchanged baseline. During playback tap the top-right mode button once from Turbo+ to select **Boost**. With indexed media Boost reads exactly the requested JPEG, instead of filling the 16 KiB rolling window with skipped frames. A short direct read retries using the rolling cache. Boost also fills the screen with smaller JPEGs using nearest-neighbor DMA strip scaling (up to 2x), retaining aspect ratio. It falls back to the normal renderer if allocation/decoding fails. The overlay continues to use the original clipped renderer.

For a benchmark, test the same full-size file at 80 MHz LCD/20 MHz SD in Turbo+ and Boost. Hide controls and allow at least 10 seconds; compare PERF, STRIP and SDIO (file bytes read per selected frame, not physical SPI bytes). Then use Windows converter v0.4, Fast 24 fps preset with Maximum screen size checked. Finally uncheck Maximum screen size and test a smaller source with Boost. This trades some encoded detail for faster decoding while keeping the picture large; 24 FPS is not guaranteed. No new file format or reconversion is required for Boost itself.

## SD card and video

For a graphical Windows converter, see [Sunset Dashboard](https://github.com/MRHWCKRR/Sunset-dashboard).

Format a microSD card as FAT32, then create `/videos`. Copy the included `sd-card` folder contents into the root for a sample (the card should contain `/videos/sample.mjpeg`, `/videos/sample.fps` and `/videos/sample.idx`, not `/sd-card/videos`). On first boot tap the three calibration targets with the stylus; press the physical BOOT button from the home screen to recalibrate.

On your computer install Python 3.9+ and FFmpeg. Run this from the project folder:

```powershell
python tools/convert.py "C:\Videos\movie.mp4" "C:\Videos\movie.mjpeg"
```

The converter scales and letterboxes videos to 320×240 to keep decoding costs low, encodes silent MJPEG, and writes `.fps` and `.idx` sidecars. The firmware scales the image to fit the larger 480×320 screen, preserving aspect ratio. Copy **all three** files to the card's `videos` folder. An absent `.fps` file defaults to 15 FPS. Use `--fps 24` to experiment with a higher rate; if the board can't keep up, convert at 15. Use `--quality 12` to reduce frame size (higher number means lower quality). Direct MP4 files are not supported. You can select subfolders or files from the Videos or Files app.

While watching, tap the video to show the controls without pausing it. Tap the video again to hide the controls; they also disappear after 4.5 seconds of inactivity while playing. Use the back arrow at the top, play/pause and previous/next at the bottom. Previous/next wraps through videos in the current folder. Drag the position dot or tap the timeline; the preview displays the selected time (hours for hour-long videos). Playback temporarily pauses during a drag and resumes on release only if it was playing.

Playback follows elapsed wall-clock time instead of waiting for every frame to render. When rendering falls behind, the player skips overdue frames so playback stays near the original duration. This trades smoothness for correct timing; 15 fps with smaller files can help on slower SD cards. Indexed media can jump directly to the current frame, while legacy files may need to read and discard intervening frames and can still lag if SD throughput is insufficient. Pause freezes the clock, and scrubbing re-anchors it. Serial timing counters show rendered and skipped frames every five seconds.

### Performance playback (4-inch board)

Use a 24 FPS converted video with its matching .fps and .idx files. The player overlay has:
- Top-right **Fit / Native / Compact / Half / Native+ / Parallel / Turbo / Turbo+**: Native+ stays 320x240, decodes into alternating full-width RGB565 strips and uses DMA. Parallel uses the same renderer but additionally prefetches indexed JPEGs on the other core when controls are hidden. Turbo uses JPEGDEC to decode directly into RGB565, and Turbo+ adds the other-core prefetch. All four use 320x240 output. On allocation or decode failure, Turbo falls back to the previous strip decoder and reports it in Serial Monitor. The STRIP line identifies the number of successfully JPEGDEC-decoded frames. Compare Turbo and Turbo+ at 40 MHz and Fast SD first. Native uses the existing renderer with DMA enabled. Half is a diagnostic mode.
- Bottom-left **20 / 26 / 40 / 80 MHz**: choose the requested LCD SPI speed. 40 MHz is now the playback default after the owner confirmed it works; boot and menus retain the known-good 20 MHz. The actual divider may round the requested frequency. 80 MHz is an out-of-spec LCD experiment, not guaranteed stable. Tap 40 MHz once to try 80 MHz; if visual corruption or touch trouble occurs, press physical BOOT or RESET. On closing a video, 80 MHz is discarded and the next video returns to 40 MHz. Boot and menu clocks are unchanged. At 80 MHz, the player temporarily drops to 40 MHz whenever controls are visible, then restores the chosen playback clock when hidden. STRIP logs distinguish CPU/other work, explicit DMA waits, and time submitting transfers; these are wall-clock measurements, not isolated JPEG benchmarks.
- Bottom-right: measured full-frame output FPS versus source FPS. Hide the overlay, let playback run for at least 5 seconds, then show the controls to read the last measured rate. The clipped overlay is intentionally excluded from the measurement. Serial Monitor at 115200 reports a PERF line every ~2 seconds of unobscured playback: output FPS, average indexed seek/read time in microseconds, average JPEG decode plus LCD transfer time in microseconds, compressed JPEG bytes, and whether indexed or legacy playback is active.

Compare Native+ and Parallel at 40 MHz with the same indexed 24 FPS video and same video segment. Both use a 16 KiB rolling compressed-byte window to avoid near-forward FAT seeks. PERF reports index lookup, seek and SD I/O times, averaged across frames including cache hits. In Settings, tap Fast SD to return to Safe SD, or select Fast SD (20 MHz, falls back to 8/4/1 MHz if mounting fails). The actual mount speed is shown in PERF. Return to Safe SD if reads fail; the choice is not saved across resets. Hide the controls for at least five seconds on each mode and collect PERF lines. Native+ allocates about 24 KiB for alternating DMA strips and the decoder workspace plus a 16 KiB read window. Parallel also adds 64 KiB for prefetch and a 4 KiB worker stack. If allocation or an asynchronous read fails, playback returns to synchronous reads. PERF logs now distinguish actual SD read duration from time spent waiting on that read and state the number of prefetched frames per sample. If the experimental worker causes problems, change CYD_VIDEO_PREFETCH to 0 in board.hpp and reflash. Half is a diagnostic mode; Compact still decodes every source pixel. The new indexed path reads the exact frame length given by consecutive offsets, verifies bounds and JPEG endpoints, and avoids the byte-wise legacy parser. At 40 MHz the ideal RGB565 pixel-transfer ceilings are approximately 18.3, 32.6 and 57.9 FPS respectively, before JPEG decoding, SD reads and transfer overhead. 24 FPS is not guaranteed. Tearing may be reduced by faster updates but cannot be guaranteed eliminated without panel scan synchronization.

The LCD boots and menus run at the original safe clock; playback choices are retained only until reset. If playback causes visual glitches or touch problems, press RESET to restore the safe menu clock; choose a lower speed in the player. Shared touch and SD initialization are unchanged, but LCD DMA is now enabled experimentally. If boot, touch, or SD fails, change CYD_LCD_DMA from 1 to 0 in CYDMediaOS/board.hpp and reflash to recover the previous bus configuration. The player falls back to its normal renderer on unsupported JPEG dimensions or memory allocation failure. Native+ only uses its strip path at native size with the controls hidden; look for a fallback message in Serial Monitor. Existing converted files are compatible.

The .idx file enables immediate frame-accurate seeking and duration. Old two-file media can still play: when opening, the device scans JPEG boundaries to build a sparse seek table in up to 8 KiB of RAM. This can take a while for long videos; hold BOOT during the scan to skip it and play without scrubbing. No index is written to the card. For instant opening of long videos, use the updated Desktop converter. The physical BOOT button otherwise returns home.

Index format: little-endian CYI1 (4 ASCII bytes), source file length (uint32), FPS (uint32), frame count (uint32), then one uint32 byte offset per frame. Keep the .idx with its matching video and FPS sidecar. The player checks the header, file size, first/last offsets and target offset before seeking.

## Hardware validation

Check the following on your board:

- Splash/calibration screen is visible and text colors are correct.
- After calibration, tap each home tile and confirm Back works; check edge touches.
- Mount a FAT32 card; verify missing and empty card messages, Retry, and folder navigation.
- Play the sample, tap to show/hide the controls, pause/resume, drag the timeline forwards and backwards, seek while paused, replay at end, and use previous/next between multiple videos. Try a longer indexed video at 15 fps before testing 24 fps.
- Adjust brightness and reboot to verify the settings persist.

During initial testing the 4-inch backlight always starts at full brightness, matching the known-good diagnostic. Changes made in Settings use Arduino PWM; persistent brightness at boot is deferred. The serial monitor at 115200 prints checkpoints for GPIO, settings, LCD, touch initialization, first UI draw and SD mount. On boot, expect blue for 1.2 seconds, green for 1.2 seconds, then calibration or home. If the screen goes black, report which colors appeared and the serial output.

Pin assignments follow LCDWiki's ESP32-32E 4-inch documentation. LCD SPI: 14/13/12, CS15, DC2, BL27. Touch shares GPIO14/13/12 with LCD, CS33, IRQ36; LovyanGFX coordinates the shared SPI. SD uses GPIO18/23/19, CS5. Expansion chip select GPIO21 is held high. Speaker amplifier GPIO4 is held off.

Reference: https://www.lcdwiki.com/index.php?title=4.0inch_ESP32-32E_Display

## Converter tests

```powershell
python -m unittest discover -s tests -v
```

The synthetic conversion test requires FFmpeg on PATH. A standalone C++ clock regression test is included at tests/test_playback_clock.cpp; compile it with a C++11 host compiler (for example g++ -std=c++11 tests/test_playback_clock.cpp -o test_clock) and run the executable. It is not yet run in this environment.

## SD card troubleshooting

Open the Serial Monitor at 115200, open Videos, and tap Retry. A CMD0 response of 0x01 means the card responded independently of its filesystem. 0xFF means no response was observed; 0x00 or other values can indicate a bus or card communication issue. The firmware tries 8, 4 and 1 MHz, never formats the card, and prints the successful rate and capacity if mounted. Lower rates may limit video playback. If mounting fails, send the complete SD log.








