#!/usr/bin/env python3
"""Prepare aspect-preserving video for CYD Media OS."""
import argparse
import pathlib
import shutil
import subprocess
import struct
import sys
import tempfile


def validate_mjpeg(stream, index=None):
    """Validate frame boundaries, including JPEG segments with embedded marker bytes."""
    count = 0
    while True:
        start = stream.tell()
        data = stream.read(65536)
        if not data:
            return count
        if not data.startswith(b'\xff\xd8'):
            raise ValueError('Invalid MJPEG frame')
        p, entropy, finished = 2, False, False
        while p < len(data):
            if entropy:
                p = data.find(b'\xff', p)
                if p < 0:
                    break
            elif data[p] != 0xff:
                raise ValueError('Invalid MJPEG frame marker')
            while p < len(data) and data[p] == 0xff:
                p += 1
            if p >= len(data):
                break
            marker = data[p]
            p += 1
            if entropy and (marker == 0 or 0xd0 <= marker <= 0xd7):
                continue
            if marker == 0xd9 and entropy:
                stream.seek(start + p)
                if index is not None:
                    index.write(struct.pack('<I', start))
                count += 1
                finished = True
                break
            if marker in (0, 0xd8, 0xd9) or 0xd0 <= marker <= 0xd7:
                raise ValueError('Invalid MJPEG frame marker')
            if p + 2 > len(data):
                break
            length = int.from_bytes(data[p:p+2], 'big')
            if length < 2:
                raise ValueError('Invalid MJPEG segment length')
            p += length
            entropy = marker == 0xda
        if not finished:
            raise ValueError('Truncated or oversized MJPEG frame (64 KiB limit)')


def write_index(video, output, fps):
    """Write CYI1: magic, source byte size, FPS, frame count, uint32 offsets."""
    size = video.stat().st_size
    if not 0 < size <= 0xffffffff or fps not in (15, 24):
        raise ValueError('Invalid video size or frame rate')
    with video.open('rb') as stream, output.open('xb') as index:
        index.write(struct.pack('<4sIII', b'CYI1', size, fps, 0))
        frames = validate_mjpeg(stream, index)
        if not frames:
            raise ValueError('Empty video stream')
        index.seek(12)
        index.write(struct.pack('<I', frames))
        return frames


def video_filter(fps, size):
    long, short = (480, 320) if size == 'screen' else (320, 240)
    w = f'if(gte(dar,1),{long},{short})'
    h = f'if(gte(dar,1),{short},{long})'
    return (f"fps={fps},scale=w='max(2,trunc(min({w},{h}*dar)/2+0.000001)*2)'"
            f":h='max(2,trunc(min({h},{w}/dar)/2+0.000001)*2)',setsar=1")


def main():
    parser = argparse.ArgumentParser(description='Convert video to aspect-preserving MJPEG (480x320 screen or 320x240 smooth) for CYD Media OS.')
    parser.add_argument('source', type=pathlib.Path)
    parser.add_argument('output', type=pathlib.Path, help='Destination .mjpeg file')
    parser.add_argument('--fps', type=int, choices=(15, 24), default=15, help='Frames per second (default: 15)')
    parser.add_argument('--size', choices=('screen', 'smooth'), default='screen', help='Maximum screen coverage or smaller 320x240 performance profile')
    parser.add_argument('--audio', action='store_true', help='Create synchronized Bluetooth PCM sidecar if source has sound')
    parser.add_argument('--quality', type=int, choices=range(5, 16), default=9)
    parser.add_argument('--ffmpeg', default='ffmpeg', help='Path to FFmpeg executable')
    args = parser.parse_args()
    if not args.source.is_file():
        parser.error('Input file does not exist')
    if args.output.suffix.lower() != '.mjpeg':
        parser.error('Output must end in .mjpeg')
    if any(p.exists() for p in (args.output, args.output.with_suffix('.fps'), args.output.with_suffix('.idx'), args.output.with_suffix('.audio.pcm'))):
        parser.error('Output or a sidecar already exists; choose a new filename')
    if not args.output.parent.is_dir():
        parser.error('Output folder does not exist')
    ffmpeg = shutil.which(args.ffmpeg)
    if not ffmpeg:
        parser.error('FFmpeg not found. Install it or pass --ffmpeg PATH')
    with tempfile.TemporaryDirectory(dir=args.output.parent) as tmp:
        staged = pathlib.Path(tmp) / 'video.mjpeg'
        command = [ffmpeg, '-hide_banner', '-loglevel', 'error', '-i', str(args.source), '-an',
                   '-vf', video_filter(args.fps, args.size).replace(f"fps={args.fps},", f"fps={args.fps}:start_time=0,") if args.audio else video_filter(args.fps,args.size),
                   '-c:v', 'mjpeg', '-threads', '1', '-pix_fmt', 'yuvj420p', '-q:v', str(args.quality), '-f', 'mjpeg', str(staged)]
        try:
            subprocess.run(command, check=True)
        except (OSError, subprocess.CalledProcessError) as exc:
            parser.exit(1, f'Conversion failed: {exc}\n')
        if not staged.is_file() or not staged.stat().st_size:
            parser.exit(1, 'Conversion produced no video frames\n')
        # Verify the exact framing that the ESP32 accepts; memory is bounded.
        try:
            staged_index = pathlib.Path(tmp) / 'video.idx'
            frames = write_index(staged, staged_index, args.fps)
        except ValueError as exc:
            parser.exit(1, f'{exc}; try increasing --quality number\n')
        if frames == 0:
            parser.exit(1, 'Empty video stream\n')
        staged_audio = pathlib.Path(tmp) / 'video.audio.pcm'
        if args.audio:
            probe = subprocess.run([ffmpeg, '-hide_banner', '-i', str(args.source)], capture_output=True, text=True, errors='replace')
            if 'Audio:' in probe.stderr:
                seconds = frames / args.fps
                length = round(seconds * 44100) * 4
                if length > 0xffffffff:
                    parser.exit(1, 'Audio exceeds the FAT32 file limit; split the video.\n')
                audio_cmd = [ffmpeg, '-hide_banner', '-loglevel', 'error', '-i', str(args.source),
                             '-map', '0:a:0', '-vn', '-af', 'aresample=44100:async=1:first_pts=0,apad',
                             '-t', f'{seconds:.9f}', '-ac', '2', '-ar', '44100', '-f', 's16le', str(staged_audio)]
                try:
                    subprocess.run(audio_cmd, check=True)
                    with staged_audio.open('r+b') as f:
                        f.truncate(length)
                except (OSError, subprocess.CalledProcessError) as exc:
                    parser.exit(1, f'Audio conversion failed: {exc}\n')
        # Exclusive creation prevents unintentionally overwriting existing media.
        owned = []
        try:
            pairs = [(args.output, staged), (args.output.with_suffix('.idx'), staged_index)]
            if staged_audio.exists():
                pairs.append((args.output.with_suffix('.audio.pcm'), staged_audio))
            for target, source in pairs:
                with target.open('xb') as out:
                    owned.append(target)
                    with source.open('rb') as src:
                        shutil.copyfileobj(src, out)
            with args.output.with_suffix('.fps').open('x', encoding='ascii') as sidecar:
                owned.append(args.output.with_suffix('.fps'))
                sidecar.write(f'{args.fps}\n')
        except OSError as exc:
            for target in owned:
                target.unlink(missing_ok=True)
            parser.exit(1, f'Unable to save output: {exc}\n')
    print(f'Converted {frames} frames to {args.output}; copy all generated files (including .audio.pcm if present) to /videos on the SD card.')


if __name__ == '__main__':
    main()
