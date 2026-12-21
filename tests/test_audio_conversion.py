import pathlib
import shutil
import struct
import subprocess
import sys
import tempfile
import unittest
import wave

TOOLS = pathlib.Path(__file__).resolve().parents[1] / 'tools'

@unittest.skipUnless(shutil.which('ffmpeg'), 'FFmpeg required')
class AudioConversionTests(unittest.TestCase):
    def run_ffmpeg(self, *args):
        subprocess.run(['ffmpeg', '-hide_banner', '-loglevel', 'error', *map(str,args)],check=True)
    def convert(self, *args):
        return subprocess.run([sys.executable, str(TOOLS/'convert.py'), *map(str,args)],
                              capture_output=True,text=True)
    def test_audio_and_index_match_duration(self):
        with tempfile.TemporaryDirectory() as tmp:
            root=pathlib.Path(tmp);source=root/'input.mp4';target=root/'test.mjpeg'
            self.run_ffmpeg('-f','lavfi','-i','testsrc2=size=160x90:rate=24',
                            '-f','lavfi','-i','sine=frequency=440:sample_rate=44100',
                            '-t','1.5','-c:v','mpeg4','-c:a','aac',source)
            result=self.convert(source,target,'--fps','24','--audio')
            self.assertEqual(result.returncode,0,result.stderr)
            magic,size,fps,frames=struct.unpack('<4sIII',target.with_suffix('.idx').read_bytes()[:16])
            self.assertEqual((magic,fps,frames),(b'CYI1',24,36))
            pcm=target.with_suffix('.audio.pcm').read_bytes()
            self.assertEqual(len(pcm),round(frames*44100/fps)*4)
            self.assertGreater(sum(b!=0 for b in pcm),1000)
            previous=pcm
            self.assertNotEqual(self.convert(source,target,'--audio').returncode,0)
            self.assertEqual(target.with_suffix('.audio.pcm').read_bytes(),previous)
    def test_silent_input_does_not_create_audio_file(self):
        with tempfile.TemporaryDirectory() as tmp:
            root=pathlib.Path(tmp);source=root/'silent.mp4';target=root/'silent.mjpeg'
            self.run_ffmpeg('-f','lavfi','-i','testsrc2=size=160x90:rate=15','-t','1','-c:v','mpeg4',source)
            result=self.convert(source,target,'--audio')
            self.assertEqual(result.returncode,0,result.stderr)
            self.assertFalse(target.with_suffix('.audio.pcm').exists())
    def test_music_pcm_wav(self):
        with tempfile.TemporaryDirectory() as tmp:
            root=pathlib.Path(tmp);source=root/'track.mp3';target=root/'track.wav'
            self.run_ffmpeg('-f','lavfi','-i','sine=frequency=440:sample_rate=32000','-t','1','-c:a','libmp3lame',source)
            result=subprocess.run([sys.executable,str(TOOLS/'convert_music.py'),str(source),str(target)],capture_output=True,text=True)
            self.assertEqual(result.returncode,0,result.stderr)
            with wave.open(str(target)) as audio:
                self.assertEqual((audio.getnchannels(),audio.getsampwidth(),audio.getframerate()),(2,2,44100))
                self.assertAlmostEqual(audio.getnframes()/44100,1,places=2)
