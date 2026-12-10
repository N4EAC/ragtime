#!/usr/bin/env python3
"""Prepare the exact pixelQSO 0.3.4 release for local macOS plugin bundles."""
from pathlib import Path
import argparse,hashlib,json,shutil,subprocess,tempfile,zipfile
URL='https://github.com/tcarwash/pixelqso/releases/download/ragtime-plugin-v0.3.4/pixelqso-ragtime-0.3.4.zip'
SHA='91d31ccd22066b6869667c2ec718eb1892c8540400221da6dfc2feaf1a746a60'
ap=argparse.ArgumentParser(description=__doc__);ap.add_argument('--base',type=Path,required=True);ap.add_argument('--out',type=Path,required=True);ap.add_argument('--edition',choices=['bundled','standalone'],required=True);ap.add_argument('--zip',type=Path,required=True);args=ap.parse_args()
if not args.zip.exists():subprocess.run(['curl','-fL',URL,'-o',str(args.zip)],check=True)
assert hashlib.sha256(args.zip.read_bytes()).hexdigest()==SHA
assert not args.out.exists();shutil.copytree(args.base,args.out,symlinks=True)
with zipfile.ZipFile(args.zip) as archive:
 for item in archive.infolist():
  assert not Path(item.filename).is_absolute() and '..' not in Path(item.filename).parts
 archive.extractall(args.out/'Plugins')
folder=args.out/'Plugins/pixelqso';manifest=json.loads((folder/'plugin.json').read_text())
manifest['run']=['../../PluginRuntime/python/bin/python3','-I','-B','launch.py',args.edition]
(folder/'plugin.json').write_text(json.dumps(manifest,indent=2)+'\n')
(folder/'launch.py').write_text('''# Local integration: distinct bridge ports and receive caches for the two apps.
import os,runpy,sys
from pathlib import Path
ports=('19300','19100') if sys.argv[1]=='standalone' else ('18300','18100')
os.environ.setdefault('PIXELQSO_RAGTIME_COMMAND_PORT',ports[0])
os.environ.setdefault('PIXELQSO_RAGTIME_KISS_PORT',ports[1])
os.environ.setdefault('PIXELQSO_RAGTIME_AUTOSTART','0')
if os.environ.get('RAGTIME_DATA_DIR'):
    os.environ.setdefault('PIXELQSO_RAGTIME_RX_CACHE',str(Path(os.environ['RAGTIME_DATA_DIR'])/'receive-cache.json'))
runpy.run_path(str(Path(__file__).with_name('main.py')),run_name='__main__')
''')
(args.out/'PixelQSO-revision.txt').write_text(manifest['commit']+'\n')
shutil.copy2(folder/'LICENSE-RAGTIME-SDK',args.out/'Licenses/PixelQSO-Ragtime-SDK.txt')
print(args.out)
