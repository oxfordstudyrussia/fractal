"""Capture real Qt widgets without opening any windows. Run build.py first."""
import os
from pathlib import Path
import shutil
import subprocess
import tempfile

root = Path(__file__).resolve().parent.parent
os.chdir(root)
tools = root/'.tools/ucrt64'
inc = tools/'include/qt6'
app = root/'Orbita'
os.environ['PATH'] = str(tools/'bin') + os.pathsep + os.environ['PATH']
(root/'manual/images').mkdir(exist_ok=True)
with tempfile.TemporaryDirectory(dir='build') as tmp:
    stage = Path(tmp)
    source = (root/'explorer.cpp').read_text(encoding='utf-8')
    hook = '    const auto args=QCoreApplication::arguments();'
    assert source.count(hook) == 1
    source = '#include "manual/capture.h"\n' + source.replace(hook,
        '    return capture(window,*canvas,eq,pattern,colors,files,marks);\n' + hook)
    cpp = stage/'capture.cpp'
    cpp.write_text(source, encoding='utf-8')
    exe = stage/'capture.exe'
    units = ('main benchmark motion color gpu math palette pattern project formula '
             'study lessons export exportui exporttest tracecheck').split()
    args = ['g++','-std=c++20','-O1','-DNDEBUG','-DQT_NO_DEBUG','-DUNICODE','-DNOMINMAX',
            '-ffp-contract=off','-I.',*[f'-I{inc/sub}' for sub in ('','QtCore','QtGui','QtWidgets')],
            cpp,*[root/'build'/f'{unit}.o' for unit in units],'-o',exe,
            '-lQt6Widgets','-lQt6Gui','-lQt6Core','-lmpfr','-lgmp','-lvulkan-1']
    subprocess.run(args,check=True)
    shutil.copy2(app/'studio5.spv',stage)
    shutil.copytree(app/'assets',stage/'assets')
    env = os.environ.copy()
    env.update(QT_QPA_PLATFORM='offscreen', QT_PLUGIN_PATH=str(app), QT_SCALE_FACTOR='2')
    subprocess.run([exe],env=env,timeout=120,check=True)
