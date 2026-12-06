"""Make the offline, per-user Windows x64 installer after build.py."""
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

os.chdir(Path(__file__).resolve().parent)
out = Path('dist')
out.mkdir(exist_ok=True)
tools = Path('.tools/ucrt64').resolve()
os.environ['NSISDIR'] = str(tools/'share/nsis')
version = '1.0.1'
installer = out/f'Orbita-{version}-x64-Setup.exe'

def sha(p):
    with p.open('rb') as stream:
        return hashlib.file_digest(stream,'sha256').hexdigest()

payload = Path('build/orbita-payload.txt').read_text(encoding='utf-8').splitlines()
guide = Path('output/pdf/Orbita-Guide.pdf')
if ('Guide.pdf' not in payload or not guide.is_file() or not Path('Orbita/Guide.pdf').is_file()
        or sha(guide) != sha(Path('Orbita/Guide.pdf'))):
    sys.exit('Place the manual in output/pdf/Orbita-Guide.pdf and run build.py before packaging.')

with tempfile.TemporaryDirectory(dir='build') as tmp:
    stage = Path(tmp).resolve()
    app = stage/'app'
    for name in payload:
        dest = app/name
        assert dest.resolve().is_relative_to(app)
        dest.parent.mkdir(parents=True, exist_ok=True)
        shutil.copy2(Path('Orbita')/name,dest)
    subprocess.run([sys.executable,'bundle_licenses.py',str(app/'licenses'),
                    '--app-dir',str(app)],check=True)
    files = sorted(p.relative_to(app) for p in app.rglob('*') if p.is_file())
    folders = sorted(p.relative_to(app) for p in app.rglob('*') if p.is_dir())
    manifest = {p.as_posix():sha(app/p) for p in files}
    # Only remove files explicitly shipped by this installer. Never /r a folder.
    instructions = [f'Delete "$INSTDIR\\{p}"' for p in files]
    instructions += [f'RMDir "$INSTDIR\\{p}"' for p in reversed(folders)]
    (stage/'removal.nsh').write_text('\n'.join(instructions),encoding='utf-8-sig')
    size_kb = sum((app/p).stat().st_size for p in files)//1024
    subprocess.run([str(tools/'bin/makensis.exe'),'-NOCD','-INPUTCHARSET','UTF8','-V3',
                    f'-DSTAGE={stage}',f'-DSIZE={size_kb}',f'-DOUTPUT={installer}',
                    'packaging/installer.nsi'], check=True)
    (out/f'files-{version}.json').write_text(json.dumps(manifest,indent=2),encoding='utf-8')
    (out/f'SHA256-{version}.txt').write_text(sha(installer)+'  '+installer.name+'\n',encoding='ascii')
    print(installer, f'({len(files)} files, {installer.stat().st_size} bytes)')

