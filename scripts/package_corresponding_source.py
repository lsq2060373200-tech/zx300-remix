#!/usr/bin/env python3
"""Package complete application build inputs, notices and LGPL relink objects.
--source-trees is a tar of the actual astrapod-source tree
from the build container, without .git, generated Apple stock font resources or
the simulator Sony device photograph. No system image or sysroot is accepted.
"""
from pathlib import Path
import argparse,io,subprocess,tarfile
R=Path(__file__).resolve().parents[1]
p=argparse.ArgumentParser();p.add_argument('--source-trees',type=Path,required=True);p.add_argument('--build-workspace',type=Path,required=True);p.add_argument('--native',type=Path,required=True);p.add_argument('--out',type=Path,required=True);a=p.parse_args()
def info(name,data):
 t=tarfile.TarInfo(name);t.size=len(data);t.mode=0o644;return t,io.BytesIO(data)
with tarfile.open(a.out,'w:gz',compresslevel=6) as dst:
 with tarfile.open(a.source_trees) as src:
  for m in src:
   n=m.name
   if not n.startswith(('astrapod-source/',)) or '..' in Path(n).parts:continue
   if '/.git/' in n or '/fonts/stock/' in n or n.endswith(('.dll','.exe')) or '/libertas/firmware/' in n:continue
   if not(m.isfile() or m.isdir() or m.issym()):continue
   if m.issym() and (m.linkname.startswith('/') or '..' in Path(m.linkname).parts):continue
   m.uid=m.gid=m.mtime=0;m.uname=m.gname=''
   dst.addfile(m,src.extractfile(m) if m.isfile() else None)
 names=subprocess.check_output(['git','ls-files','--cached','--others','--exclude-standard','-z'],cwd=R).decode().split('\0')
 for n in sorted(set(names)):
  if n and (R/n).is_file():dst.add(R/n,arcname='zx300-remix/'+n,recursive=False)
 deps=a.build_workspace/'build/pan-r22'
 for name in ['mbedtls-3.6.8.tar.bz2','curl-8.23.0.tar.xz']:dst.add(deps/name,arcname='dependencies/'+name)
 for name in ['cJSON.c','cJSON.h','LICENSE']:dst.add(deps/'cjson-1.7.19'/name,arcname='dependencies/cjson-1.7.19/'+name)
 dst.add(a.build_workspace/'build/downloads/alsa-lib-1.0.19.tar.bz2',arcname='dependencies/alsa-lib-1.0.19.tar.bz2')
 for f in (a.native/'relink').iterdir():
  if f.is_file():dst.add(f,arcname='relink/'+f.name)
 readme=b'''ZX300 Remix 0.4.2 corresponding source and relink kit

astrapod-source is the application tree used by the ARM build. zx300-remix
contains current glue, patches, dependency pins, build scripts and UI. Extracted Apple stock glyphs,
non-target binary firmware/drivers, .git metadata and the Sony simulator photo
are excluded. The public payload uses open font/graphical fallbacks.

Use zx300-remix/docs/BUILD.md and tools/prepare_arm.sh to configure the Linux
ARM hard-float toolchain and ALSA. Point ZX300_SOURCE_DIR to astrapod-source
for tools/build_astrapod.sh. Copy the generated about_art.h from
zx300-remix/resources/astrapod to the AstraPod build directory. The upstream
pinned versions and build options are in zx300-remix/upstream.lock.json.
Prepare third-party dependencies from dependencies/ using
tools/build_pan_https.sh.

The native programs use ALSA 1.0.19 statically. Its complete LGPL source is in
dependencies/alsa-lib-1.0.19.tar.bz2. Relink with your modified static ALSA using:
  zx300-gcc relink/cloud-player.o /path/to/modified/libasound.a -ldl -lm -lpthread -lrt -o cloud-player
All glue source is also supplied for rebuilding these objects. The unmodified
ALSA archive used in the published native build is relink/libasound.a.

Ubuntu runtime libraries are bundled in the offline installer. Matching Debian
source packages are available as runtime-source assets in the same release.
Each extracted library retains its packaged copyright notice and download/hash
in zx300-remix/installer/first_install/runtime.lock.json. Sony proprietary
libraries must remain on the user's compatible player and are not included.
'''
 dst.addfile(*info('README-CORRESPONDING-SOURCE.txt',readme))
print(a.out)
