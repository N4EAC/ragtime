#!/usr/bin/env python3
"""Validate and sign the optional private Python and read-only Arcade payload."""
import argparse,json,subprocess,itertools
from pathlib import Path
MAGICS={bytes.fromhex(x) for x in ('cffaedfe','feedfacf','cafebabe','bebafeca')}
ap=argparse.ArgumentParser(description=__doc__);ap.add_argument('app',type=Path);args=ap.parse_args()
resources=args.app.resolve()/'Contents/Resources';runtime=resources/'PluginRuntime/python'
if not runtime.exists():raise SystemExit(0)
plugin=resources/'Plugins/radio-arcade';m=json.loads((plugin/'plugin.json').read_text())
assert m['id']=='radio-arcade' and m['commit']=='6f7b89e2e856402f3efc6af491be13aed35e063a'
assert (plugin/m['run'][0]).resolve()==(runtime/'bin/python3').resolve()
seen=set()
for p in itertools.chain(runtime.rglob('*'),(resources/'Plugins').rglob('*')):
 if p.is_symlink():
  if not p.resolve().is_relative_to(resources):raise ValueError(f'Runtime symlink escapes: {p}')
 if not p.is_file() or p.resolve() in seen:continue
 p=p.resolve();seen.add(p)
 with p.open('rb') as f:magic=f.read(4)
 if magic not in MAGICS:continue
 deps=subprocess.check_output(['otool','-L',str(p)],text=True).splitlines()[1:]
 for line in deps:
  dependency=line.strip().split(' (',1)[0]
  if dependency.startswith('/') and not dependency.startswith(('/System/Library/','/usr/lib/')):
   raise ValueError(f'External dependency in {p}: {dependency}')
 subprocess.run(['codesign','--force','--sign','-',str(p)],check=True,stdout=subprocess.DEVNULL,stderr=subprocess.DEVNULL)
subprocess.run([str(runtime/'bin/python3'),'-I','-B','-c',
 'import sys,ssl,sqlite3,zlib; assert sys.version_info[:2]==(3,13)'],check=True)
print('Packaged plugins, native renderers and private Python verified and signed.')
