#!/usr/bin/env python3
"""Build a real-app smoke driver and test packaged Arcade without a radio or external Python."""
import argparse,os,plistlib,shlex,shutil,subprocess,tempfile
from pathlib import Path
ap=argparse.ArgumentParser(description=__doc__)
ap.add_argument('--build',type=Path,required=True);ap.add_argument('--app',type=Path,required=True)
args=ap.parse_args();build=args.build.resolve();app=args.app.resolve()
# Derive the matching compiler flags and link objects from this build, rather
# than duplicating the application's libraries or dependency configuration.
def command(target):
 return shlex.split(subprocess.check_output(['ninja','-t','commands',target],cwd=build,text=True).splitlines()[-1])
compile=command('app/CMakeFiles/ragtime.dir/src/MainFrame.cpp.o')
source=Path(compile[compile.index('-c')+1]).parent.parent.parent/'tests/macos/RadioArcadeUiTest.cpp'
for flag,value in [('-MT','arcade-ui.o'),('-MF','arcade-ui.d'),('-o','arcade-ui.o'),('-c',str(source))]:compile[compile.index(flag)+1]=value
compile[1:1]=['-I',str(source.parent.parent.parent/'app/src')]
subprocess.run(compile,cwd=build,check=True)
tokens=command('ragtime'); link=tokens[2:tokens.index('&&',2)];link[link.index('app/CMakeFiles/ragtime.dir/src/RagtimeApp.cpp.o')]='arcade-ui.o';link[link.index('-o')+1]='arcade-ui'
subprocess.run(link,cwd=build,check=True)
with tempfile.TemporaryDirectory(prefix='ragtime-arcade-ui-') as folder:
 root=Path(folder);test=root/'Arcade UI.app';shutil.copytree(app,test,symlinks=True)
 info=plistlib.loads((test/'Contents/Info.plist').read_bytes());exe=test/'Contents/MacOS'/info['CFBundleExecutable']
 shutil.copy2(build/'arcade-ui',exe)
 subprocess.run(['codesign','--force','--deep','--sign','-',str(test)],check=True)
 env=os.environ.copy();env['PATH']='/usr/bin:/bin:/usr/sbin:/sbin';env.pop('PYTHONPATH',None);env.pop('PYTHONHOME',None);env['PIXELQSO_DATA_DIR']=str(root/'pixelqso-data');env['XDG_DATA_HOME']=str(root/'xdg')
 subprocess.run([str(exe),str(root/'test.conf')],env=env,check=True,timeout=60)
