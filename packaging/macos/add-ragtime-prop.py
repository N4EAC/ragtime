#!/usr/bin/env python3
"""Add pinned Ragtime Prop and its macOS arm64 renderer to an existing plugin payload."""
import argparse,json,shutil,subprocess
from pathlib import Path
REVISION='d809147cba00ba4f859cb54c36b860765e159e25'
ap=argparse.ArgumentParser(description=__doc__);ap.add_argument('--source',type=Path,required=True);ap.add_argument('--base',type=Path,required=True);ap.add_argument('--out',type=Path,required=True);args=ap.parse_args()
source=args.source.resolve()
assert subprocess.check_output(['git','-C',str(source),'rev-parse','HEAD'],text=True).strip()==REVISION
plugin_source=source/'ragtime-prop/integrations/ragtime'
assert (plugin_source/'vendor/resvg_py/resvg_py.abi3.so').is_file(), 'Run the upstream scripts/setup_plugin.py first'
assert not args.out.exists();shutil.copytree(args.base,args.out,symlinks=True)
plugin=args.out/'Plugins/ragtime-prop'
shutil.copytree(plugin_source,plugin,ignore=shutil.ignore_patterns('__pycache__','*.pyc','*.log'))
m=json.loads((plugin/'plugin.json').read_text());m['commit']=REVISION
m['run']=['../../PluginRuntime/python/bin/python3','-I','-B','launch.py']
(plugin/'plugin.json').write_text(json.dumps(m,indent=2)+'\n')
(plugin/'launch.py').write_text('import runpy,sys\nfrom pathlib import Path\nhere=Path(__file__).resolve().parent\nsys.path.insert(0,str(here))\nrunpy.run_path(str(here/"main.py"),run_name="__main__")\n')
for filename in ('LICENSE','LICENSE-RAGTIME-SDK','LICENSE-RESVG-PY','LICENSE-RENDERER-DEPENDENCIES.txt','THIRD_PARTY_NOTICES.md'):
 shutil.copy2(plugin/filename,args.out/'Licenses'/('Ragtime-Prop-'+filename))
(args.out/'Ragtime-Prop-revision.txt').write_text(REVISION+'\n')
print(args.out)
