"""Portable production range-map tests (CC may point to zig cc on Windows)."""
import os, shlex, subprocess, tempfile, unittest
from pathlib import Path
ROOT = Path(__file__).resolve().parents[1]
class RangeTests(unittest.TestCase):
 def test_cdn_range_callbacks(self):
  with tempfile.TemporaryDirectory() as td:
   exe=Path(td)/('range-cdn.exe' if os.name=='nt' else 'range-cdn')
   includes=['-I'+os.environ['CURL_INCLUDE']] if os.environ.get('CURL_INCLUDE') else []
   subprocess.run(shlex.split(os.environ.get('CC','cc'))+['-std=c11','-O1','-UNDEBUG']+includes+[str(ROOT/'tools/pan/test_range_download.c'),'-o',str(exe)],check=True)
   subprocess.run([str(exe),str(Path(td)/'stream')],check=True,timeout=10)
 def test_ranges(self):
  with tempfile.TemporaryDirectory() as td:
   exe=Path(td)/('ranges.exe' if os.name=='nt' else 'ranges')
   subprocess.run(shlex.split(os.environ.get('CC','cc'))+['-std=c11','-D_DEFAULT_SOURCE','-O1','-UNDEBUG','-Wall','-Wextra','-Wno-unused-function',str(ROOT/'tools/native-cloud/test_stream_ranges.c'),'-o',str(exe)],check=True)
   subprocess.run([str(exe),str(Path(td)/'audio')],check=True,timeout=10)
if __name__=='__main__':unittest.main()
