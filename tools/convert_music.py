#!/usr/bin/env python3
"""Convert MP3, AAC, FLAC and other music to Sunset-compatible WAV."""
import argparse
import pathlib
import subprocess
import tempfile
import shutil

def main():
    p = argparse.ArgumentParser(description=__doc__)
    p.add_argument('source', type=pathlib.Path)
    p.add_argument('output', type=pathlib.Path)
    p.add_argument('--ffmpeg', default='ffmpeg')
    args = p.parse_args()
    if not args.source.is_file() or args.output.suffix.lower() != '.wav' or args.output.exists():
        p.error('Choose an existing input and a new .wav output')
    with tempfile.TemporaryDirectory(dir=args.output.parent) as folder:
        staged = pathlib.Path(folder) / 'track.wav'
        subprocess.run([args.ffmpeg, '-hide_banner', '-loglevel', 'error', '-i', str(args.source),
                        '-map', '0:a:0', '-vn', '-ac', '2', '-ar', '44100', '-c:a', 'pcm_s16le', str(staged)], check=True)
        if staged.stat().st_size > 0xffffffff:
            p.error('Output exceeds FAT32 size limit')
        try:
            with args.output.open('xb') as out:
                try:
                    with staged.open('rb') as src:
                        shutil.copyfileobj(src, out)
                except BaseException:
                    out.close()
                    args.output.unlink(missing_ok=True)
                    raise
        except FileExistsError:
            p.error('Output already exists')
    print(f'Copy {args.output} to /music on the SD card')

if __name__ == '__main__':
    main()
