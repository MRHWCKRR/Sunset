#!/usr/bin/env python3
"""Prepare silent, fixed-size video for CYD Media OS."""
import argparse
import pathlib
import shutil
import subprocess
import sys
import tempfile


def validate_mjpeg(stream):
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


def main():
    parser = argparse.ArgumentParser(description='Convert video to 320x240 MJPEG for CYD Media OS.')
    parser.add_argument('source', type=pathlib.Path)
    parser.add_argument('output', type=pathlib.Path, help='Destination .mjpeg file')
    parser.add_argument('--fps', type=int, choices=(15, 24), default=15, help='Frames per second (default: 15)')
    parser.add_argument('--quality', type=int, choices=range(5, 16), default=9)
    parser.add_argument('--ffmpeg', default='ffmpeg', help='Path to FFmpeg executable')
    args = parser.parse_args()
    if not args.source.is_file():
        parser.error('Input file does not exist')
    if args.output.suffix.lower() != '.mjpeg':
        parser.error('Output must end in .mjpeg')
    if args.output.exists() or args.output.with_suffix('.fps').exists():
        parser.error('Output or its .fps sidecar already exists; choose a new filename')
    if not args.output.parent.is_dir():
        parser.error('Output folder does not exist')
    ffmpeg = shutil.which(args.ffmpeg)
    if not ffmpeg:
        parser.error('FFmpeg not found. Install it or pass --ffmpeg PATH')
    with tempfile.TemporaryDirectory(dir=args.output.parent) as tmp:
        staged = pathlib.Path(tmp) / 'video.mjpeg'
        command = [ffmpeg, '-hide_banner', '-loglevel', 'error', '-i', str(args.source), '-an',
                   '-vf', f'fps={args.fps},scale=320:240:force_original_aspect_ratio=decrease:force_divisible_by=2,pad=320:240:(ow-iw)/2:(oh-ih)/2:black',
                   '-c:v', 'mjpeg', '-threads', '1', '-pix_fmt', 'yuvj420p', '-q:v', str(args.quality), '-f', 'mjpeg', str(staged)]
        try:
            subprocess.run(command, check=True)
        except (OSError, subprocess.CalledProcessError) as exc:
            parser.exit(1, f'Conversion failed: {exc}\n')
        if not staged.is_file() or not staged.stat().st_size:
            parser.exit(1, 'Conversion produced no video frames\n')
        # Verify the exact framing that the ESP32 accepts; memory is bounded.
        try:
            with staged.open('rb') as stream:
                frames = validate_mjpeg(stream)
        except ValueError as exc:
            parser.exit(1, f'{exc}; try increasing --quality number\n')
        if frames == 0:
            parser.exit(1, 'Empty video stream\n')
        # Exclusive creation prevents unintentionally overwriting existing media.
        with args.output.open('xb') as out, staged.open('rb') as src:
            shutil.copyfileobj(src, out)
        with args.output.with_suffix('.fps').open('x', encoding='ascii') as sidecar:
            sidecar.write(f'{args.fps}\n')
    print(f'Converted {frames} frames to {args.output}; copy it and its .fps file to /videos on the SD card.')


if __name__ == '__main__':
    main()
