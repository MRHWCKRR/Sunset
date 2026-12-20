import pathlib
import subprocess
import sys
import tempfile
import unittest
import shutil
import importlib.util
import io
import struct

CONVERTER = pathlib.Path(__file__).resolve().parents[1] / 'tools' / 'convert.py'

def load_converter():
    spec = importlib.util.spec_from_file_location('cyd_converter', CONVERTER)
    module = importlib.util.module_from_spec(spec)
    spec.loader.exec_module(module)
    return module

class ConverterTests(unittest.TestCase):
    def test_rejects_garbage_between_frames(self):
        module = load_converter()
        with self.assertRaisesRegex(ValueError, 'Invalid MJPEG frame'):
            module.validate_mjpeg(io.BytesIO(b'\xff\xd8\xff\xda\x00\x02\x01\xff\xd9garbage'))

    def test_embedded_end_marker_in_segment_is_not_a_frame_end(self):
        module = load_converter()
        frame = b'\xff\xd8\xff\xe0\x00\x04\xff\xd9\xff\xda\x00\x02\x01\xff\x00\x02\xff\xd9'
        self.assertEqual(module.validate_mjpeg(io.BytesIO(frame + frame)), 2)

    def test_rejects_truncated_entropy_stream(self):
        module = load_converter()
        with self.assertRaisesRegex(ValueError, 'Truncated'):
            module.validate_mjpeg(io.BytesIO(b'\xff\xd8\xff\xda\x00\x02abc'))
    def run_tool(self, *args):
        return subprocess.run([sys.executable, str(CONVERTER), *map(str, args)], capture_output=True, text=True)

    def test_help_documents_defaults(self):
        result = self.run_tool('--help')
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertIn('15', result.stdout)
        self.assertIn('320x240', result.stdout)

    def test_missing_input_leaves_no_file(self):
        with tempfile.TemporaryDirectory() as tmp:
            target = pathlib.Path(tmp) / 'out.mjpeg'
            result = self.run_tool(pathlib.Path(tmp) / 'missing.mp4', target)
            self.assertNotEqual(result.returncode, 0)
            self.assertIn('Input file does not exist', result.stderr)
            self.assertFalse(target.exists())

    def test_does_not_overwrite_existing_index(self):
        with tempfile.TemporaryDirectory() as tmp:
            source = pathlib.Path(tmp) / 'input.mp4'
            target = pathlib.Path(tmp) / 'out.mjpeg'
            source.write_bytes(b'placeholder')
            target.with_suffix('.idx').write_bytes(b'sentinel')
            result = self.run_tool(source, target)
            self.assertNotEqual(result.returncode, 0)
            self.assertEqual(target.with_suffix('.idx').read_bytes(), b'sentinel')
            self.assertFalse(target.exists())

    def test_rejects_unsupported_rate(self):
        result = self.run_tool('input.mp4', 'out.mjpeg', '--fps', '60')
        self.assertNotEqual(result.returncode, 0)
        self.assertIn('invalid choice', result.stderr)

    @unittest.skipUnless(shutil.which('ffmpeg'), 'FFmpeg is not installed')
    def test_synthetic_conversion(self):
        with tempfile.TemporaryDirectory() as tmp:
            source = pathlib.Path(tmp) / 'test.mp4'
            target = pathlib.Path(tmp) / 'out.mjpeg'
            subprocess.run(['ffmpeg', '-v', 'error', '-f', 'lavfi', '-i', 'color=red:s=640x360:r=30:d=1', '-c:v', 'mpeg4', str(source)], check=True)
            result = self.run_tool(source, target, '--fps', '24')
            self.assertEqual(result.returncode, 0, result.stderr)
            raw = target.read_bytes()
            self.assertTrue(raw.startswith(b'\xff\xd8'))
            self.assertTrue(raw.endswith(b'\xff\xd9'))
            self.assertEqual(load_converter().validate_mjpeg(io.BytesIO(raw)), 24)
            self.assertIn('24', target.with_suffix('.fps').read_text())
            index = target.with_suffix('.idx').read_bytes()
            self.assertEqual(struct.unpack_from('<4sIII', index), (b'CYI1', len(raw), 24, 24))
            offsets = struct.unpack_from('<24I', index, 16)
            self.assertEqual(offsets[0], 0)
            self.assertEqual(list(offsets), sorted(set(offsets)))
            for i, start in enumerate(offsets):
                end = offsets[i+1] if i+1 < len(offsets) else len(raw)
                self.assertEqual(load_converter().validate_mjpeg(io.BytesIO(raw[start:end])), 1)

    @unittest.skipUnless(shutil.which('ffmpeg'), 'FFmpeg is not installed')
    def test_aspect_preserving_sizes(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = pathlib.Path(tmp)
            for w,h,large,small in [(640,360,(480,270),(320,180)),
                                     (360,640,(270,480),(180,320)),
                                     (400,400,(320,320),(240,240)),
                                     (800,300,(480,180),(320,120)),
                                     (400,300,(426,320),(320,240))]:
                source = root / f'{w}x{h}.mp4'
                subprocess.run(['ffmpeg','-v','error','-f','lavfi','-i',
                                f'color=red:s={w}x{h}:r=15:d=0.2','-c:v','mpeg4',str(source)],check=True)
                for mode,expected in [('screen',large),('smooth',small)]:
                    target=root / f'{w}x{h}-{mode}.mjpeg'
                    result=self.run_tool(source,target,'--size',mode)
                    self.assertEqual(result.returncode,0,result.stderr)
                    raw=target.read_bytes()
                    pos=raw.index(b'\xff\xc0')
                    height,width=struct.unpack_from('>HH',raw,pos+5)
                    self.assertEqual((width,height),expected)
                    self.assertEqual(load_converter().validate_mjpeg(io.BytesIO(raw)),3)

    def test_index_preserves_exact_offsets_for_variable_size_frames(self):
        module = load_converter()
        frame = b'\xff\xd8\xff\xda\x00\x02\x01\xff\xd9'
        longer = b'\xff\xd8\xff\xe0\x00\x04\xff\xd9' + frame[2:]
        with tempfile.TemporaryDirectory() as tmp:
            path = pathlib.Path(tmp) / 'video.mjpeg'
            idx = path.with_suffix('.idx')
            path.write_bytes(frame + longer + frame)
            self.assertEqual(module.write_index(path, idx, 15), 3)
            self.assertEqual(struct.unpack('<4s6I', idx.read_bytes()), (b'CYI1', len(frame)*2+len(longer), 15, 3, 0, len(frame), len(frame)+len(longer)))

if __name__ == '__main__':
    unittest.main()
