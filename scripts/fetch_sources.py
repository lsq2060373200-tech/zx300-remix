#!/usr/bin/env python3
"""Fetch immutable upstream revisions and apply verified port patches once."""
from pathlib import Path
import argparse, hashlib, json, subprocess
ROOT=Path(__file__).resolve().parents[1]
def run(*args,cwd=None):subprocess.run(args,cwd=cwd,check=True)
def prepare(url,commit,path,patch=None,expected=None):
 if path.exists():raise SystemExit(f'Refusing to overwrite {path}; use an empty sources directory')
 path.mkdir(parents=True)
 run('git','init','--quiet',str(path))
 run('git','remote','add','origin',url,cwd=path)
 run('git','fetch','--depth','1','origin',commit,cwd=path)
 run('git','checkout','--detach','FETCH_HEAD',cwd=path)
 actual=subprocess.check_output(['git','rev-parse','HEAD'],cwd=path,text=True).strip()
 if actual!=commit:raise SystemExit('Unexpected revision')
 if patch:
  if hashlib.sha256(patch.read_bytes()).hexdigest()!=expected:raise SystemExit('Patch checksum mismatch')
  run('git','apply','--check',str(patch),cwd=path)
  run('git','apply',str(patch),cwd=path)
def main():
 p=argparse.ArgumentParser(description=__doc__);p.add_argument('component',choices=['astrapod']);a=p.parse_args()
 lock=json.loads((ROOT/'upstream.lock.json').read_text())
 if a.component=='astrapod':
  m=lock['astrapod'];prepare(m['url'],m['commit'],ROOT/'sources/astrapod',ROOT/m['patch'],m['patch_sha256'])
  return
if __name__=='__main__':main()
