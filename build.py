"""Run after prepare.py. No changes to the system PATH."""
from pathlib import Path
import os, subprocess, re, shutil, concurrent.futures
os.chdir(Path(__file__).resolve().parent)
tools = Path('.tools/ucrt64').absolute()
bin = tools/'bin'
os.environ['PATH'] = str(bin)+os.pathsep+os.environ['PATH']
out = Path('Orbita')
obj = Path('build')
for d in (out,obj,out/'platforms',out/'imageformats'):
    d.mkdir(exist_ok=True)

def run(*args):
    subprocess.run([str(a) for a in args],check=True)

def compile_unit(name):
    src = Path(name+'.cpp')
    target = obj/(name+'.o')
    if not target.exists() or any(p.stat().st_mtime>target.stat().st_mtime for p in (src,*Path('.').glob('*.h'),Path(__file__))):
        run('g++','-std=c++20','-O3','-DNDEBUG','-DQT_NO_DEBUG','-DUNICODE','-DNOMINMAX',
            '-Wall','-Wno-missing-field-initializers','-ffp-contract=off',
            *['-I'+str(tools/'include/qt6'/p) for p in ('','QtCore','QtGui','QtWidgets')],
            '-c',src,'-o',target)
    return target

run('glslangValidator','-V','mandel.comp','-o',obj/'fractals.spv')
with concurrent.futures.ThreadPoolExecutor(max_workers=4) as pool:
    objects = list(pool.map(compile_unit,['main','explorer','color','gpu','math','benchmark','palette','motion',
                                          'formula','pattern','project','export','exportui','exporttest',
                                          'study','lessons','tracecheck']))
exe = out/'Orbita.exe'
run('windres','-I','packaging','-c','65001','packaging/app.rc',obj/'app.o')
objects.append(obj/'app.o')
run('g++','-mwindows',*objects,'-o',obj/exe.name,'-lQt6Widgets','-lQt6Gui','-lQt6Core','-lmpfr','-lgmp','-lvulkan-1')
if exe.exists() and not (out/'Guide.txt').exists():
    version = next((v for shader,v in [('studio5','v5'),('studio4','v4'),('studio','v3'),('fractals','v2')]
                    if (out/(shader+'.spv')).exists()), 'v1')
    exe.rename(out/('Orbita-'+version+'.exe'))
shutil.copy2(obj/'fractals.spv',out/'studio5.spv')
shutil.copy2(obj/exe.name,exe)

seen = set()
payload = []
def deploy(src, dest):
    if src.name.lower() in seen:
        return
    seen.add(src.name.lower())
    payload.append(dest.relative_to(out).as_posix())
    if src != dest and (not dest.exists() or src.stat().st_mtime!=dest.stat().st_mtime):
        shutil.copy2(src,dest)
    data = subprocess.check_output(['objdump','-p',str(src)]).decode(errors='replace')
    for name in re.findall(r'DLL Name: (\S+)',data):
        if name.lower() != 'vulkan-1.dll' and (bin/name).exists():
            deploy(bin/name,out/name)
deploy(exe,exe)
deploy(next(tools.rglob('qwindows.dll')),out/'platforms/qwindows.dll')
deploy(next(tools.rglob('qoffscreen.dll')),out/'platforms/qoffscreen.dll')
deploy(next(tools.rglob('qjpeg.dll')),out/'imageformats/qjpeg.dll')
shutil.copytree('assets',out/'assets',dirs_exist_ok=True)
(out/'qt.conf').write_text('[Paths]\nPrefix=.\nPlugins=.\n')
(out/'Guide.txt').write_text(Path('README.txt').read_text(encoding='utf-8').split('Сборка и повторение измерений')[0],encoding='utf-8-sig')
guide=Path('output/pdf/Orbita-Guide.pdf')
if guide.is_file():
    shutil.copy2(guide,out/'Guide.pdf')
    payload.append('Guide.pdf')
else:
    print('Development build: PDF manual missing. Rebuild with output/pdf/Orbita-Guide.pdf before packaging.')
payload+=['assets/0.png','assets/1.png','assets/2.png','Guide.txt','qt.conf','studio5.spv']
(obj/'orbita-payload.txt').write_text('\n'.join(sorted(payload)),encoding='utf-8')
print('Ready:',exe.absolute())
for test in ('verify','carpettest'):
    run('g++','-std=c++20','-O2',test+'.cpp',obj/'math.o',obj/'gpu.o','-lmpfr','-lvulkan-1','-o',obj/(test+'.exe'))
run('g++',compile_unit('palettetest'),obj/'palette.o',obj/'color.o','-o',obj/'palettetest.exe',
    '-lQt6Widgets','-lQt6Gui','-lQt6Core')
run('g++',compile_unit('formulatest'),obj/'formula.o','-o',obj/'formulatest.exe','-lmpfr')
run('g++',compile_unit('projecttest'),*[obj/(s+'.o') for s in ['project','math','palette','color','formula']],
    '-o',obj/'projecttest.exe','-lQt6Widgets','-lQt6Gui','-lQt6Core','-lmpfr','-lgmp')
