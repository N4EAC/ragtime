#!/usr/bin/env python3
"""Prepare pinned Radio Arcade resources and a private relocatable Python for macOS arm64."""
from pathlib import Path
import argparse, hashlib, json, shutil, subprocess, tarfile
REVISION = '6f7b89e2e856402f3efc6af491be13aed35e063a'
BASE = 'https://github.com/astral-sh/python-build-standalone/releases/download/20261201/'
RUNTIME = 'cpython-3.13.18%2B20261201-aarch64-apple-darwin-install_only_stripped.tar.gz'
RUNTIME_SHA = '268742d897c489ab565f7d6d00079ddf27cf5960abae4901dfb9abe51a774474'
FULL = 'cpython-3.13.18%2B20261201-aarch64-apple-darwin-pgo%2Blto-full.tar.zst'
FULL_SHA = 'f0c9f1fd14eb4d934d5c7630a9003eabdcc6002ccaa82347709725ac0d7d10ed'

def fetch(url, path, digest):
    if not path.exists():
        subprocess.run(['curl', '-fL', '--retry', '2', url, '-o', str(path)], check=True)
    if hashlib.sha256(path.read_bytes()).hexdigest() != digest:
        raise ValueError(f'Checksum mismatch: {path}')

ap = argparse.ArgumentParser(description=__doc__)
ap.add_argument('--work', type=Path, required=True)
ap.add_argument('--source', type=Path)
args = ap.parse_args()
work = args.work.resolve(); work.mkdir(parents=True, exist_ok=True)
source = args.source.resolve() if args.source else work/'radio-arcade-source'
if not source.exists():
    subprocess.run(['git', 'clone', 'https://github.com/tcarwash/radio_arcade.git', str(source)], check=True)
    subprocess.run(['git', '-C', str(source), 'checkout', '--detach', REVISION], check=True)
if subprocess.check_output(['git', '-C', str(source), 'rev-parse', 'HEAD'], text=True).strip() != REVISION:
    raise ValueError('Radio Arcade source is not the pinned revision')
fetch(BASE+RUNTIME, work/'python.tar.gz', RUNTIME_SHA)
fetch(BASE+FULL, work/'python-full.tar.zst', FULL_SHA)
out = work/'payload'
if out.exists():
    raise ValueError('Payload already exists; choose a fresh work directory or remove only that payload')
plugin = out/'Plugins/radio-arcade'
shutil.copytree(source/'integrations/ragtime', plugin,
                ignore=shutil.ignore_patterns('__pycache__', '*.pyc', '.git', '*.log'))
manifest = json.loads((plugin/'plugin.json').read_text())
manifest['commit'] = REVISION
manifest['run'] = ['../../PluginRuntime/python/bin/python3', '-I', '-B', 'main.py']
(plugin/'plugin.json').write_text(json.dumps(manifest, indent=2)+'\n')
shutil.copy2(source/'THIRD-PARTY-NOTICES.md', plugin/'THIRD-PARTY-NOTICES.md')
runtime = out/'PluginRuntime'; runtime.mkdir(parents=True)
with tarfile.open(work/'python.tar.gz') as archive:
    archive.extractall(runtime, filter='data')
# The full distribution carries the matching dependency licenses, omitted
# from install_only. Copy the originals rather than reconstructing notices.
members = subprocess.check_output(['tar', '-tf', str(work/'python-full.tar.zst')], text=True).splitlines()
licenses = [m for m in members if '/licenses/' in m and not m.endswith('/')]
if not licenses:
    raise ValueError('No dependency licenses in the Python distribution')
license_dir = out/'Licenses/Python-runtime'; license_dir.mkdir(parents=True)
for member in licenses:
    (license_dir/Path(member).name).write_bytes(subprocess.check_output(['tar', '-xOf', str(work/'python-full.tar.zst'), member]))
shutil.copy2(runtime/'python/lib/python3.13/LICENSE.txt', license_dir/'Python.txt')
for src, name in [('LICENSE', 'Radio-Arcade.txt'), ('LICENSE-RAGTIME-SDK', 'Ragtime-Plugin-SDK.txt'),
                  ('THIRD-PARTY-NOTICES.md', 'Radio-Arcade-third-party.md')]:
    shutil.copy2(plugin/src, out/'Licenses'/name)
(out/'Radio-Arcade-revision.txt').write_text(REVISION+'\n')
(out/'PluginRuntime/provenance.json').write_text(json.dumps({'python':'3.13.18', 'build':'20261201',
    'runtime_sha256':RUNTIME_SHA, 'licenses_archive_sha256':FULL_SHA, 'radio_arcade':REVISION}, indent=2)+'\n')
subprocess.run([str(runtime/'python/bin/python3'), '-I', '-B', '-c',
                'import sys, ssl, sqlite3, zlib; assert sys.version_info[:2] == (3,13); print(sys.version)'], check=True)
print(out)
