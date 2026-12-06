"""Smoke tests with the installed executable. Original projects are read only."""
from pathlib import Path
import hashlib, json, os, shutil, subprocess, sys, tempfile

root = Path(__file__).resolve().parent
home = Path(os.environ['LOCALAPPDATA'])/'Programs/Orbita'
exe = home/'Orbita.exe'
version = '1.0.1'
results = root/'results'/version
results.mkdir(exist_ok=True,parents=True)

def sha(p):
    with p.open('rb') as f:
        return hashlib.file_digest(f,'sha256').hexdigest()

# No build tools or separately installed Qt libraries in the search path.
env = {k:v for k,v in os.environ.items() if not k.upper().startswith('QT')}
env.update(PATH=os.environ['SYSTEMROOT']+r'\System32;'+os.environ['SYSTEMROOT'],
           QT_QPA_PLATFORM='offscreen')

def run(cwd, action, report=None, dest=None):
    subprocess.run([str(exe),'--'+action+'-test'],env=env,cwd=cwd,check=True,timeout=180)
    if report:
        path=cwd/'results'/report
        obj=json.loads(path.read_text(encoding='utf-8'))
        assert obj['passed'],report
        shutil.copy2(path,results/(dest or path.name))
        return obj

def integrity(cwd):
    manifest = json.loads((root/'dist'/f'files-{version}.json').read_text())
    assert manifest['Guide.pdf']==sha(root/'output/pdf/Orbita-Guide.pdf')
    for name,value in manifest.items():
        assert sha(home/name)==value, name
    assert (home/'Uninstall.exe').is_file()
    report={'passed':True,'app':str(exe),'app_sha256':sha(exe),'verified_files':len(manifest),
            'guide_sha256':manifest['Guide.pdf'],
            'setup_sha256':sha(root/'dist'/f'Orbita-{version}-x64-Setup.exe')}
    (results/'install.json').write_text(json.dumps(report,indent=2),encoding='utf-8')
    print(report)

def modes(cwd):
    report=run(cwd,'modes','stage6/modes.json')
    assert Path(report['application'])==exe
    run(cwd,'study-ui')
    shutil.copy2(cwd/'results/stage5/study.png',results)
    t=run(cwd,'trace','stage5/accuracy.json')
    print('Modes, lessons and',t['tested_pixels'],'orbit checks passed')

def projects(cwd):
    scenes = cwd/'results/stage3'
    scenes.mkdir(parents=True)
    for i in range(7):
        for name in (f'scene-{i}.orbita',f'frame-{i}.png'):
            shutil.copy2(root/'results/stage3'/name,scenes/name)
    before=run(cwd,'read','stage3/read.json','older-projects.json')
    run(cwd,'write','stage3/write.json','new-projects.json')
    after=run(cwd,'read','stage3/read.json','reopened.json')
    for tag,report in [('older',before),('reopened',after)]:
        f=report['frames']
        assert all(x['changed_pixels']==0 for x in f)
        print(tag,len(f),'frames,',sum(x['pixels'] for x in f),'pixels, zero differences')

def export(cwd):
    report=run(cwd,'export','stage4/export.json')
    for item in report['images']:
        name=item['file']
        assert item['different_pixels']==0 and item['output']==[3840,2160]
        shutil.copy2(cwd/'results/stage4'/name,results/name)
        print(name,round(item['elapsed_ms']),'ms,',item['content_xywh'],'zero differences')

actions={'install':integrity,'modes':modes,'projects':projects,'export':export}
for task in sys.argv[1:] or actions:
    with tempfile.TemporaryDirectory(dir=root/'build') as directory:
        actions[task](Path(directory))

