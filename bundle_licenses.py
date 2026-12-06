"""Assemble notices from the locked, local MSYS2 packages. No network access."""
import argparse
import hashlib
import json
from pathlib import Path, PurePosixPath
import re
import subprocess
import zipfile

BASE = Path(__file__).resolve().parent
TOOLS = BASE / '.tools'
UCRT = TOOLS / 'ucrt64'
SHARE = UCRT / 'share'
PREFIX = 'mingw-w64-ucrt-x86_64-'

LIBRARIES = set("""brotli bzip2 double-conversion freetype gettext-runtime glib2
    gmp graphite2 harfbuzz icu libb2 libgcc libiconv libjpeg-turbo libpng libstdc++
    libwinpthread md4c mpfr pcre2 qt6-base zlib zstd""".split())
BUILD_PARTS = {'crt', 'headers', 'vulkan-headers'}

INTRO = """Библиотеки «Орбиты»

Тексты лицензий и сведения об авторах находятся в архиве licenses.zip
рядом с этим файлом. Имя папки в архиве соответствует названию пакета
ниже. Данные о лицензиях взяты из пакетов MSYS2 UCRT64. Пакет может
содержать и компоненты, которых нет в «Орбите».

«Орбита» использует динамические библиотеки, в том числе Qt 6
(Qt Core, GUI, Widgets и плагины) по лицензии GNU LGPL v3, а также
MPFR и GMP по лицензии GNU LGPL v3 или более поздней версии.
Библиотеки можно изменять и заменять совместимыми версиями. Допускается
обратная разработка приложения для отладки таких изменений.
В папке qt6-base есть файл SPDX со сведениями о компонентах Qt.

Qt — Copyright (C) The Qt Company Ltd. and other contributors.
This software is based in part on the work of the Independent JPEG Group.
Portions of this software are copyright © {year} The FreeType Project
(https://freetype.org). All rights reserved.

Сведения о сборке

В списке указаны версии пакетов, сайты проектов и имена рецептов сборки
в репозитории https://github.com/msys2/MINGW-packages. В рецептах есть
ссылки на исходный код. Сам исходный код в установщик не входит.
Для каждого двоичного пакета указана контрольная сумма SHA-256.
Драйвер и загрузчик Vulkan предоставляет система.
"""


def add_texts(z, package, version):
    def add(filename, data):
        # Fixed timestamps keep the archive reproducible.
        info = zipfile.ZipInfo(f'{package}/{filename}')
        z.writestr(info, data, compress_type=zipfile.ZIP_DEFLATED)

    if package in {'gmp', 'mpfr'}:
        # The GMP package ships only the header notice. MPFR provides
        # verbatim copies of the GNU GPL v3 and LGPL v3 for both libraries.
        header = (UCRT / 'include' / (package+'.h')).read_bytes()
        add('NOTICE.txt', header[:header.index(b'*/')+2]+b'\n')
        for name in ['COPYING', 'COPYING.LESSER'] + (['AUTHORS'] if package == 'mpfr' else []):
            add(name, (SHARE / 'doc/mpfr' / name).read_bytes())
        return
    if package == 'icu':
        add('LICENSE', (SHARE / 'icu' / version / 'LICENSE').read_bytes())
        return
    path = SHARE / 'licenses' / package
    files = sorted(p for p in path.rglob('*') if p.is_file())
    if not files:
        raise FileNotFoundError(path)
    for p in files:
        add(p.relative_to(path).as_posix(), p.read_bytes())
    if package == 'qt6-base':
        sbom = SHARE / 'qt6/sbom' / f'qtbase-{version}.spdx'
        add(sbom.name, sbom.read_bytes())


def bundle(dest, app):
    lock = json.loads((BASE/'packages.json').read_text())
    dlls = {p.name.lower(): p.name for p in app.rglob('*.dll')}
    if not dlls:
        raise RuntimeError(f'No DLLs in {app}')
    year = re.search(rb'Copyright \(C\) \d+-(\d+)',
                     (UCRT/'include/freetype2/freetype/freetype.h').read_bytes())[1]
    lines = [INTRO.format(year=year.decode())]
    dest.mkdir(parents=True, exist_ok=True)
    with zipfile.ZipFile(dest/'licenses.zip', 'w') as z:
        for package in sorted(LIBRARIES | BUILD_PARTS):
            key, = (k for k in lock if k.startswith(PREFIX+package+'-'))
            archive = TOOLS / key
            with archive.open('rb') as f:
                if hashlib.file_digest(f, 'sha256').hexdigest() != lock[key]:
                    raise ValueError(f'Checksum mismatch for {key}')
            info = subprocess.check_output(['tar', '-xOf', archive, '.PKGINFO']).decode()
            fields = dict(re.findall(r'^(\w+) = (.*)$', info, re.M))
            entries = subprocess.check_output(['tar','-tf',archive]).decode().splitlines()
            found = sorted(dlls.keys() & {PurePosixPath(s).name.lower() for s in entries})
            if not found and package not in BUILD_PARTS:
                continue
            names = ', '.join(dlls.pop(n) for n in found) or 'Используется при сборке'
            license_ids = ', '.join(re.findall(r'^license = (.*)$', info, re.M))
            lines.extend([f"{package}  {fields['pkgver']}", f"  {names}",
                          f"  {fields['url']}", f"  {fields['pkgbase']}/PKGBUILD",
                          f"  {license_ids}", f"  {key}", f"  SHA-256  {lock[key]}", ''])
            add_texts(z, package, fields['pkgver'].rsplit('-', 1)[0])
        if dlls:
            raise ValueError('No matching license package for '+', '.join(dlls.values()))
    (dest/'NOTICE.txt').write_text('\n'.join(lines), encoding='utf-8-sig')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('destination', type=Path)
    parser.add_argument('--app-dir', type=Path, default=BASE/'Orbita')
    args = parser.parse_args()
    bundle(args.destination, args.app_dir)
