"""Download and unpack a project-local MSYS2 UCRT64 toolchain on Windows."""
from concurrent.futures import ThreadPoolExecutor
import hashlib, json, re, subprocess
from pathlib import Path

base = Path(__file__).resolve().parent
root = base / '.tools'
root.mkdir(exist_ok=True)
url = 'https://repo.msys2.org/mingw/ucrt64/'

def fetch(filename):
    assert re.fullmatch(r'[\w.+~-]+', filename)
    dest = root / filename
    if not dest.exists():
        temp = dest.with_suffix('.part')
        subprocess.run(['curl.exe','-fsSL','--retry','3','--max-time','240',
                        url+filename,'-o',str(temp)], check=True)
        temp.rename(dest)
    return dest

lock = base / 'packages.json'
if not lock.exists():
    desc = subprocess.check_output(['tar','-xOf',str(fetch('ucrt64.db')),'*/desc']).decode()
    packages = {}
    for data in desc.split('%FILENAME%')[1:]:
        p = {k:v.strip().splitlines() for k,v in re.findall(r'%(\w+)%\n([^%]*?)\n\n','%FILENAME%'+data+'\n\n')}
        packages[p['NAME'][0]] = p
    for p in list(packages.values()):
        for alias in p.get('PROVIDES',[]):
            packages.setdefault(alias.split('=')[0], p)
    todo = ['mingw-w64-ucrt-x86_64-'+p for p in ('gcc','qt6-base','mpfr','glslang','vulkan-loader','vulkan-headers','nsis')]
    selected = {}
    while todo:
        name = re.split('[=<>]',todo.pop())[0]
        if name in selected or not name.startswith('mingw-'):
            continue
        p = packages[name]
        selected[name] = p
        todo.extend(p.get('DEPENDS',[]))
    print(len(selected), 'packages,', sum(int(p['CSIZE'][0]) for p in selected.values())//2**20,'MiB')
    lock.write_text(json.dumps({p['FILENAME'][0]: p['SHA256SUM'][0] for p in selected.values()},indent=2,sort_keys=True))

def download(entry):
    filename, checksum = entry
    dest = fetch(filename)
    with dest.open('rb') as f:
        if hashlib.file_digest(f,'sha256').hexdigest()!=checksum:
            raise ValueError(filename)
    print('Verified', filename, flush=True)
    return dest

if __name__ == '__main__':
    with ThreadPoolExecutor(max_workers=6) as pool:
        for file in pool.map(download,json.loads(lock.read_text()).items()):
            subprocess.run(['tar','-xf',str(file),'-C',str(root),'--exclude','.*'],check=True)
