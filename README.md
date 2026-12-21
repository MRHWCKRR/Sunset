## Sunset 0.4.3 - Sequential forward skip experiment

Hardware confirmed standalone compact playback: Fast/Max Screen 13.1 FPS,
Normal 11.2 FPS, portrait. Best-mode indexed playback now reads forward
through gaps up to 24 KiB at SD clocks of 8 MHz or faster instead of
always invoking a FAT seek. If both the gap and target JPEG fit in the
existing frame buffer, they are read together; otherwise the same buffer
is used as discard scratch. Backward/long seeks and short-read recovery
use the original seek path. The frame index, JPEG checks, playback clock
and audio protocol remain unchanged. SDIO logs report forward discard
bytes and sample count; PERF seek and IO timing distinguish overhead.
This is experimental and requires hardware benchmarking. The v0.4.0
helper and existing converted files remain compatible.

## Sunset 0.4.2 - Standalone video memory optimization

The 0.4.1 hardware benchmark confirmed JPEGDEC and parallel prefetch worked
with Link enabled (12.6 FPS Fast, 11.4 FPS Normal, portrait). Standalone
playback still used the old oversized buffers and fell back to 8.7/8 FPS.
All indexed videos now use the compact allocation strategy, independently
of the Link setting. If the renderer fails after optional prefetch has
been allocated, release prefetch and retry the fast renderer once.
Existing media files, the converter and the v0.4.0 helper are unchanged.
Actual standalone FPS needs hardware validation.

## Sunset 0.4.1 — Link video memory optimization

CYD-only firmware update; the 0.4.0 SunsetLink helper is compatible and does
not need reflashing. The user benchmark showed that enabling Link caused
JPEGDEC to fall back to the original decoder (12.1 to 8.9 FPS, silent portrait
video). With Link enabled, indexed playback now sizes JPEG buffers using the
largest indexed frame, skips the unused Best-mode sequential cache, and
prioritizes the fast decoder and DMA strips before optional prefetch.
Idle Bluetooth status polling is reduced without changing active audio polling.
New serial diagnostics distinguish decoder allocation and decode failures.
Actual FPS improvement requires hardware validation.

## Sunset 0.4.0 â€” optional Link audio (experimental)

The CYD remains the player, SD-card host and screen driver. The optional
DevKit can act as a Bluetooth Classic A2DP audio accessory. Flash both
CYDMediaOS and SunsetLink for this release; keep the existing UART2 wiring.
Use ESP32 Dev Module and Huge APP (3 MB, no OTA) for both sketches.

1. Enable Sunset Link and confirm it is synced.
2. In Settings > Bluetooth, cycle Audio route to Sunset Link.
   CYD is the default; Auto prefers a compatible helper when the CYD's own
   Bluetooth has not already been initialized. Restart the CYD after changing
   from local Bluetooth to reclaim its Bluetooth stack allocations.
3. Open Manage headphones, scan, and pair the headphones with Sunset Link.
   Play the test tone. Try a silent video and then one with a matching .pcm
   sidecar, and test pause, seek, and disconnecting the helper.
4. For standalone use select CYD, or Auto and disable Link. The CYD does not
   need the helper to boot, play videos, or use local Bluetooth. On loss of
   the helper during a video the player falls back to silent playback; pair
   locally for headphone audio. Headphones do not migrate automatically.

The link carries independent 22.05 kHz stereo IMA ADPCM blocks (about 22 KB/s
plus framing), decoded on the DevKit and expanded to 44.1 kHz stereo PCM.
The helper targets a 48 KiB PCM ring with 32/24 KiB fallbacks; the CYD uses a
3.75 KiB sender scratch buffer, plus UART buffers. SD reads and native MP3
decoding stay on the CYD. The helper owns the Bluetooth controller, SBC
encoding, and its PCM playback queue. No changes to existing media files or
the converter are required. Audio quality is intentionally reduced compared
with local playback. Throughput and A/V synchronization require hardware tests.

Helper Wi-Fi scans are unavailable while its Bluetooth stack is initialized;
tap Restart helper in Bluetooth settings before using the helper Wi-Fi scanner.
The CYD's local Wi-Fi and other features remain independent.

# Sunset - CYD Media OS 0.3.5

An experimental touchscreen media firmware for the **4.0-inch ESP32-32E E32R40T**, ST7796S 320Ãƒâ€”480 panel (480Ãƒâ€”320 landscape), classic ESP32, 4 MB flash, no PSRAM, resistive XPT2046 touch. This edition defaults to the actual 4-inch board. The old 2.8-inch targets remain optional and are not suitable for the 4-inch board.

**Build status:** The owner confirmed v0.1.4 display/touch, v0.1.5 SD mounting, and v0.1.6 video/overlay playback work on their 4-inch board. v0.1.7 real-time playback is also confirmed working by the owner. v0.1.8 selectable playback sizes and 40 MHz video SPI were confirmed working. The owner measured 7.1 FPS Fit, 9.8 FPS Native, and 9.6 FPS Compact at 40 MHz with a 24 FPS source. v0.1.9 is hardware-confirmed: about 11.2 FPS Native with 18 ms SD read and 69 ms JPEG decode plus LCD transfer. v0.1.10 DMA and Native+ are hardware-confirmed: ~13.6 FPS Native+ with ~22 ms SD read plus ~50 ms decode/LCD. v0.1.11 overlaps SD reads with rendering, but the owner measured ~13 FPS with ~75Ã¢â‚¬â€œ80 ms parallel reads. v0.1.12 reaches about 16.4 FPS on Native+ at 40 MHz, with ~10 ms read and ~50 ms decode/LCD. v0.1.13 adds an opt-in 80 MHz LCD clock; 40 MHz remains the default. v0.1.14 fixes timeline flicker confirmed by the owner; Parallel at 80 MHz reaches ~18.1Ã¢â‚¬â€œ18.5 FPS, spending ~48 ms in CPU/other work and ~1 ms waiting for DMA. v0.1.15 adds experimental JPEGDEC RGB565 decoding with Turbo and Turbo+ modes. v0.1.15 was confirmed at 24.2 FPS using Turbo+, 40 MHz LCD and 20 MHz SD. v0.1.16 confirms aspect-preserving portrait playback at 270x480, around 11 FPS (80 MHz LCD, 20 MHz SD). v0.1.17 Boost reached 13.0-13.3 FPS at maximum screen size; the smaller source showed a renderer fallback and around 8.6 FPS. v0.2.0 simplifies the modes and introduces experimental Bluetooth audio. The local ESP32 compiler cannot start because of an illegal system DLL relocation, so the new firmware still requires compilation and timing verification on the device.

## Sunset 0.3.5 — Bluetooth video memory fix

With Bluetooth enabled, the player now sizes its JPEG buffer to the largest indexed frame (legacy videos grow the buffer as needed), skips the extra SD cache and prefetch buffer, and uses the lower-memory JPEG renderer. The PCM ring selects 24, 16, 12 or 8 KiB depending on available heap. Normal silent playback without Bluetooth preserves the previous fast renderer and allocations. The serial log prints buffer sizes, free heap and largest allocation. Large JPEGs can still exceed available RAM; use a smaller video or lower JPEG quality if so. A missing PCM sidecar still means silent video. The ZIP includes a three-second sample.audio.pcm test tone for sample.mjpeg; copy all four sample files to /videos. If using the original SD files, copy test-tone.pcm from /audio to /videos/sample.audio.pcm (same duration). The new memory profile needs hardware verification.

## Sunset 0.3.4 — Arduino compatibility fix

Renamed the MP3 input buffer constant to avoid the Arduino GPIO INPUT macro. All 0.3.3 functionality is unchanged. The reported compile errors were cascading from that macro collision.

## Sunset 0.3.3 — combined 0.3.1–0.3.3 development release

- **0.3.1 Music:** dedicated Music browser, native experimental MP3 (mono/stereo, resampled to 44.1 kHz), uncompressed 44.1 kHz 16-bit stereo WAV/PCM, previous/next, pause/resume, stop, drag seeking, shuffle, repeat-current, background playback, and volume. Copy songs to `/music` or browse any folder in Files. Tap Music > Now playing to reopen the player; a playing track is also accessible via the home footer. Optional artwork: place a small baseline JPEG (e.g. 96x96, <=16 KiB) beside the track with the same basename and .jpg extension. Embedded ID3 artwork is not extracted on the device.
- **0.3.2 Video sound:** convert a video with the updated Windows converter (Bluetooth audio checked) or tools/convert.py --audio. Copy .mjpeg, .idx, .fps, and .audio.pcm alongside each other into /videos. Connect headphones before opening the video. Video follows PCM consumed by the Bluetooth callback, with frame skipping, synchronized pause/seek, fallback to silent video on disconnect or unavailable audio. Actual headphone buffering varies; Settings > Bluetooth > Video delay cycles 0–400 ms in 50 ms increments. Video audio is experimental: the classic ESP32 has limited heap and both JPEG decoding and SD bandwidth compete with audio. Prefetch is disabled for audio videos; silent playback modes remain unchanged. A connected headphone alone does not create sound for old videos with no sidecar.
- **0.3.3 Files:** tap Manage in Files, then select an item to open, rename, copy, move, or delete it. Create folders using New folder. Copy/Move saves a clipboard; navigate into the destination and tap Paste. Copy individual files is cancellable and checks destination length. Directory rename/move and empty-folder deletion are supported; recursive copying/deletion is intentionally not supported. Existing destination files are never overwritten. Delete requires confirmation. Operations affect individual files only: keep all four video files together when moving or renaming manually. Stop music before changing files.

**Update:** flash only CYDMediaOS.ino using the same ESP32 Dev Module, Huge APP settings and existing libraries (LovyanGFX, JPEGDEC) as 0.3.0. The optional DevKit is unchanged. The minimp3 decoder is bundled under its CC0 public-domain dedication; no additional Arduino Library Manager dependency is required. Older SD media remain supported. For a reliable fallback, use the Windows converter Music only option or tools/convert_music.py to convert MP3, FLAC, AAC or other audio to WAV.

**Verification:** 0.3.0 hardware-confirmed by the owner. 0.3.3 is a development release: the Windows and Python converters were exercised with actual FFmpeg output and verified index/PCM sizes; the firmware compiler fails to start in this environment (Windows illegal system DLL relocation). The CYD build, actual MP3 and synchronized BT audio performance, artwork and file operations require target hardware verification. Back up the SD card before testing file management. Flash 0.3.0 again if a regression prevents startup.

Suggested smoke test: home version and silent video; pair headphones and play a WAV then MP3; seek and return home while audio plays; convert a short A/V clip and test pause/seek and disconnect fallback; create a disposable folder, copy a small file, rename/move it and delete it. No need to flash versions 0.3.1 or 0.3.2 separately.

## Sunset 0.3.0 (includes planned 0.2.9)

The home screen has six redesigned app tiles with drawn icons, a warm accent palette, and a live status bar showing local time, Wi-Fi, Bluetooth, Sunset Link and SD status. Tap or swipe down from the home status bar to open Quick controls. Wi-Fi and Link can be toggled, Bluetooth opens its existing headphone manager, Settings opens its sidebar, and brightness/volume can be adjusted. Swipe upward from the bottom edge or tap back to return home. Quick controls are intentionally home-only in this release to avoid altering video controls and app navigation.

Display settings now include Screen sleep: Never, 30 seconds, 1 minute, 2 minutes (default), or 5 minutes. Idle sleep switches off the backlight, not the CPU or radio. Tap the screen or BOOT to wake; the waking press is consumed. Media screens, password entry, calibration, scanning, pairing, connecting and transfer tests prevent sleep. Brightness is restored after wake and saved changes are applied after the normal boot display checks. The screen sleep timeout persists across restarts.

Software Bluetooth volume is saved, defaults to 25% to match the old PCM level, and can be adjusted in Quick controls and on the Audio screen. Gain is applied in the PCM callback outside its ring-buffer critical section. The existing Bluetooth test tone remains quiet at the default gain. No video decoder changes.

Wi-Fi now separates disconnect from forgetting credentials and provides Retry saved network. Previously successful or saved connections retry transient failures up to three times with 3/6/12-second backoff; new password attempts and known auth/security failures do not automatically retry. The 0.2.8 diagnostic logs are retained. The original owner-reported connection timeout has not been hardware-confirmed fixed.

Test checklist: boot and check icons/status, swipe from home to quick controls, toggle Wi-Fi/Link and adjust brightness/volume, set sleep to 30 seconds and wake with touch/BOOT, play a video and verify it stays awake, verify headphone PCM and volume, connect and disconnect/retry a saved 2.4 GHz network, and check optional DevKit scanning. DevKit 0.2.6 remains compatible; only the CYD needs flashing. Firmware must still be compiled and tested on actual hardware.

## Wi-Fi connection troubleshooting (0.2.8)

The owner reported the original 0.2.7 join timeout. This release uses all-channel AP selection by signal, a 35-second timeout, explicit open-network security threshold (protected networks still require WPA2 or newer), and displays station status, disconnect reason and association state. The password keyboard has a Show/Hide control, masked by default; no password or password-key taps are printed to the serial monitor.

If a connection fails, send the Wi-Fi status and reason from the screen or all WiFi: log lines at 115200 baud. Authentication/handshake reasons 15, 202 and 204 may indicate password or security incompatibility; 201 can indicate the network was not found or password/security mismatch. Associated without IP suggests DHCP. Test a known 2.4 GHz WPA2-Personal hotspot first to isolate router-specific settings. The firmware remains experimental; the cause of the original timeout is not yet confirmed.

## Settings, Extensions folder and internet time (0.2.7)

The owner confirmed the 0.2.6 extension Wi-Fi explorer works. It is limited to 2.4 GHz by the classic ESP32 radio.

The home Extensions tile opens an app folder; Wi-Fi Explorer remains a DevKit app. The new Settings sidebar groups Display, Wi-Fi, Bluetooth, Storage, Date & time, and Extensions. Bluetooth pairing and link diagnostics have their own detail views. Local Wi-Fi runs directly on the CYD; no DevKit is needed, and the DevKit firmware from 0.2.6 is compatible.

To connect: Settings > Wi-Fi > Wi-Fi ON > Choose network > Scan, select a network, enter its password using the on-screen keyboard (ABC / symbols / Space / Del), and tap Join. The optional Save button defaults off. When enabled, the SSID and password are saved to local ESP32 preferences after successful connection; these are not encrypted unless the device is configured for flash encryption. Forget saved network removes the saved credentials and disconnects. Wi-Fi is OFF by default; the enabled preference is saved. Supported networks are visible 2.4 GHz personal/open networks; enterprise Wi-Fi and captive portal login are not supported.

Date & time uses SNTP servers pool.ntp.org and time.google.com. Auto sync defaults on; it operates only while connected. Sync now is available for manual requests. Default offset UTC+10:00 (Brisbane), adjustable in 30-minute steps; no automatic daylight-saving rules. Once synchronized, the clock continues while Wi-Fi is off until reboot. Manual clock adjustments switch to manual mode. No internet is required for local manual time.

To preserve heap and playback performance, the CYD temporarily turns its Wi-Fi radio off during video playback and while the Bluetooth profile is active. It resumes the selected network after video playback; Bluetooth currently requires the existing Turn off (restart) button to free its resources. Wi-Fi and Bluetooth simultaneous operation is deliberately not enabled yet. The optional DevKit can still perform its separate Wi-Fi scan. 

Test: flash CYD only (Huge APP), verify offline videos and touch, enable Wi-Fi without the DevKit, join a 2.4 GHz network, check IP and synced time, test password cancellation and forgetting, play a video and verify reconnection when returning home, then test Bluetooth and the Extensions folder. Actual compile/heap/flash size and Wi-Fi behavior on the target remain unverified.

## Extensions (0.2.6)

The owner confirmed v0.2.5 synchronization and transfer testing on both boards: 32 KiB at 30,200 bytes/s, zero CRC/data errors across 128 KiB cumulative, approximately 324 KiB free DevKit heap.

Flash the updated firmware to both boards. Open Extensions from the CYD home screen, enable Sunset Link if needed, and tap Scan once Wi-Fi explorer appears. The DevKit performs asynchronous passive 2.4 GHz Wi-Fi discovery and returns up to 24 visible networks, with name, RSSI, channel and open/secured status. Use Prev and Next to browse the results. It does not connect to networks, request credentials or inject frames. The DevKit turns Wi-Fi off after the scan; results remain in volatile memory only. If the helper is absent, old, or disconnected, the CYD displays the appropriate status and retains its local apps. Existing v2 peers without Wi-Fi capability still synchronize and support the transfer test.

Test both boards synced, scan twice, open media after exiting Extensions, reset the helper during a scan, verify the CYD remains responsive, and retry after reconnection. No converter or media processing changes.

## Optional Sunset Link (0.2.5)

The separate SunsetLink/SunsetLink.ino sketch is for the DevKit V1. Flash it using ESP32 Dev Module and the DevKit's USB COM port. The CYD firmware remains CYDMediaOS/CYDMediaOS.ino (Huge APP partition). Power both separately by USB with shared GND, CYD GPIO25/SCL to DevKit GPIO16/RX2, CYD GPIO32/SDA to DevKit GPIO17/TX2; leave power rails unconnected. Verify connector pin labels first. This UART is separate from the USB programming port.

The CYD is the primary device: all existing apps, SD access, video and Bluetooth audio remain local, independent of any helper. The optional helper is OFF by default and the switch is saved on the CYD. Turning it on starts discovery at 921600 baud without blocking boot. The link stays active across screens; the peer automatically reconnects when available. Version 2 synchronization sends the CYD's current activity (idle, video or audio), and the DevKit acknowledges the protocol version, activity, diagnostic capability and free heap. A version 1 peer is detected but not considered synced. Missing or incompatible helpers never prevent standalone operation. The DevKit expires its synchronized state if no heartbeat or scan request is received for four seconds.

Open Settings > Sunset Link, enable the optional helper, and wait for DevKit synced. Tap Test transfer to send 32 KiB of CRC-checked data; the benchmark is cancelled on leaving the screen or disabling the helper. Both USB serial monitors use 115200 baud. The peer supports diagnostics and Wi-Fi exploration in 0.2.6. Media remain local: no media, settings files, Bluetooth pairing, or audio/video processing are transferred yet. Future workloads must use an acknowledged compatible capability and fall back to the CYD on failure. Neither board requires the other to boot.

To test: boot with the helper absent and enabled; verify playback and Bluetooth still work. Connect both powered boards; verify sync, run the transfer test, leave Settings and open video/audio; check the DevKit activity log. Reset the DevKit and verify the CYD continues working and sync returns. Turn the switch off and reboot the CYD; confirm it remains off. For physical rewiring, switch both boards off first; don't power an unpowered board through active UART pins.

## Release version

0.2.3 reserves Classic Bluetooth memory before Arduino startup on cores which support the reservation header, requests Classic-only controller mode, and reports the exact startup stage and heap in Serial Monitor (115200).

0.2.2 uses the new Classic Bluetooth GAP naming API on ESP-IDF 5.3+ (including Arduino ESP32 4.0.0), and retains the legacy API for older cores.

Increment SUNSET_VERSION in CYDMediaOS/version.hpp for each release; the home screen and serial boot message both display that value.

## What is included

Touch launcher, real-time silent MJPEG player with overlay controls, timeline seeking, previous/next and pause/resume/replay, SD file browser, manually set clock, basic calculator, brightness adjustment and persistent touchscreen calibration. The clock does not have a battery-backed RTC; it starts from the last manually set time. Bluetooth Classic headphone discovery, A2DP output and standalone raw PCM audio testing are experimental in 0.2.0. Synchronized video sound, gallery and network features are not implemented.

## Build and flash from Arduino IDE

1. Open **Boards Manager** and install `esp32 by Espressif Systems` (2.0.17 or 3.2.1). If needed, add `https://espressif.github.io/arduino-esp32/package_esp32_index.json` as an additional Boards Manager URL.
2. Install **LovyanGFX** and **JPEGDEC by Larry Bank** using Arduino Library Manager (JPEGDEC API checked against version 1.8.5). Install offered dependencies if prompted. If you want to build without JPEGDEC, set CYD_JPEGDEC to 0 in board.hpp; this removes the Turbo modes.
3. Open `CYDMediaOS/CYDMediaOS.ino`. The `.cpp` and `.hpp` files must remain in the same folder.
4. Select **ESP32 Dev Module**, 4MB flash, PSRAM disabled, Huge APP (3MB No OTA/1MB SPIFFS) partition scheme. Start at upload speed 115200.
5. Leave `CYD_40` set to `1` in `board.hpp` for your 4-inch board. This uses ST7796S, native 480Ãƒâ€”320 landscape, backlight GPIO27 and shared LCD/touch SPI. No manual display rotation changes are needed. If colors are reversed or swapped, try changing `CYD_PANEL_INVERT` or `CYD_PANEL_RGB_ORDER` respectively.
6. Connect a USB-A to USB-C **data** cable, select the COM port, and upload. Do not attach external modules during initial testing. If connection fails, hold BOOT while upload starts, then release; RESET to reboot if necessary.

Alternatively, install PlatformIO and run `pio run -e st7796_40` from this folder; use `pio run -e st7796_40 -t upload` to flash. These environments are configuration targets, not independently verified builds.

## Playback and Bluetooth (v0.2.0)

- Normal: original Fit renderer, maximum screen coverage.
- Middle: previous Turbo+ renderer, native-size picture.
- Best (default): previous Boost renderer, direct indexed reads and aspect fit. The smaller-source Boost scaling fallback is deliberately unchanged; use Middle for smaller videos if it is faster.
- LCD defaults to 80 MHz during video playback; Settings > LCD cycles 20, 26, 40, 80 MHz and saves the choice. Menus/boot remain at the known-good safe clock, and visible playback controls cap it at 40 MHz. 80 MHz is experimental; lower it if you see corruption.

### Bluetooth first-stage test

**Select Huge APP** in Arduino IDE before uploading; the Bluetooth stack needs more flash than the default partition may provide. No new Arduino library is required: this uses the classic ESP32 Arduino core's included ESP-IDF A2DP source API. The normal JPEGDEC and LovyanGFX dependencies still apply.

1. Open Settings > Bluetooth headphones, put your headphones in pairing mode (disconnect them from other devices if necessary), and tap Scan.
2. Select the device by name or address. Wait until Audio ready. Tap Play test tone for a quiet 2-second tone. Start with low headphone volume.
3. For an SD audio test, copy the included sd-card/audio/test-tone.pcm to /audio/test-tone.pcm (if cloning GitHub, run python tools/create_audio_sample.py first). Go back to Home > Files > audio and tap the file. Pause/resume, stop and replay are provided.
4. To create your own raw PCM file, use FFmpeg:

   ffmpeg -i input.mp3 -vn -ac 2 -ar 44100 -c:a pcm_s16le -f s16le output.pcm

Only raw signed 16-bit little-endian, 44.1 kHz stereo PCM is supported in this first stage. The output is attenuated to 25 percent. Bluetooth is opt-in; the classic stack consumes RAM and can impact video playback. Disconnect or choose Off (restart) before testing silent video performance. No automatic reconnection or simultaneous/synchronized video soundtrack yet. The player and pairing UI require actual hardware testing.

## SD card and video

For a graphical Windows converter, see [Sunset Dashboard](https://github.com/MRHWCKRR/Sunset-dashboard).

Format a microSD card as FAT32, then create `/videos`. Copy the included `sd-card` folder contents into the root for a sample (the card should contain `/videos/sample.mjpeg`, `/videos/sample.fps` and `/videos/sample.idx`, not `/sd-card/videos`). On first boot tap the three calibration targets with the stylus; press the physical BOOT button from the home screen to recalibrate.

On your computer install Python 3.9+ and FFmpeg. Run this from the project folder:

```powershell
python tools/convert.py "C:\Videos\movie.mp4" "C:\Videos\movie.mjpeg"
```

The converter scales and letterboxes videos to 320Ãƒâ€”240 to keep decoding costs low, encodes silent MJPEG, and writes `.fps` and `.idx` sidecars. The firmware scales the image to fit the larger 480Ãƒâ€”320 screen, preserving aspect ratio. Copy **all three** files to the card's `videos` folder. An absent `.fps` file defaults to 15 FPS. Use `--fps 24` to experiment with a higher rate; if the board can't keep up, convert at 15. Use `--quality 12` to reduce frame size (higher number means lower quality). Direct MP4 files are not supported. You can select subfolders or files from the Videos or Files app.

While watching, tap the video to show the controls without pausing it. Tap the video again to hide the controls; they also disappear after 4.5 seconds of inactivity while playing. Use the back arrow at the top, play/pause and previous/next at the bottom. Previous/next wraps through videos in the current folder. Drag the position dot or tap the timeline; the preview displays the selected time (hours for hour-long videos). Playback temporarily pauses during a drag and resumes on release only if it was playing.

Playback follows elapsed wall-clock time instead of waiting for every frame to render. When rendering falls behind, the player skips overdue frames so playback stays near the original duration. This trades smoothness for correct timing; 15 fps with smaller files can help on slower SD cards. Indexed media can jump directly to the current frame, while legacy files may need to read and discard intervening frames and can still lag if SD throughput is insufficient. Pause freezes the clock, and scrubbing re-anchors it. Serial timing counters show rendered and skipped frames every five seconds.

### Performance playback (4-inch board)

Use a 24 FPS converted video with its matching .fps and .idx files. The player overlay has:
- Top-right: Normal / Middle / Best, as described above.
- Bottom-left: current LCD speed (read-only). Change it in Settings.
- Bottom-right: measured full-frame FPS versus source FPS; hide the overlay for at least five seconds to measure. Serial Monitor at 115200 logs PERF, STRIP and SDIO.

Fast SD defaults to 20 MHz with fallback to 8/4/1 MHz. Settings can switch to Safe SD. 80 MHz LCD is experimental; if glitches occur, return to Settings and reduce the LCD speed. Boot/menus are always kept at the original safe clock. Existing videos remain compatible. The experimental JPEGDEC strip pipeline falls back to the normal renderer when allocation or decoding fails; smaller-source Boost playback is not fixed in this release.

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








