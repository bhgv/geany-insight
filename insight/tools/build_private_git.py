#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# EN: Build the pinned local Git library as a static dependency of the editor.
# RU: Собирает закреплённую библиотеку локального Git для статической линковки с редактором.
import argparse
import os
from pathlib import Path
import subprocess
import sys

ROOT = Path(__file__).resolve().parents[2]
PIN = 'ca225744b992bf2bf24e9a2eb357ddef78179667'


# EN: Initialize only missing sources so the local checkout can be edited.
# RU: Загружает только отсутствующие исходники, сохраняя локальные правки.
def prepare(root):
    source = root / 'external' / 'libgit2'
    if not (source / 'CMakeLists.txt').is_file():
        subprocess.run(['git', '-C', str(root), 'submodule', 'update', '--init', '--depth=1', '--',
                        'external/libgit2'], check=True, stdout=sys.stderr)
    return source


# EN: Prepare missing sources, build with the chosen compiler and print the archive path.
# RU: Подготавливает недостающие исходники, собирает выбранным компилятором и печатает путь к архиву.
def main():
    parser = argparse.ArgumentParser()
    parser.add_argument('build', type=Path)
    parser.add_argument('--cc')
    parser.add_argument('--system', default='')
    args = parser.parse_args()
    source = prepare(ROOT)
    build = args.build.resolve() / 'private-git'
    env = os.environ.copy()
    if args.cc:
        env['CC'] = args.cc
    build.mkdir(parents=True, exist_ok=True)
    configure = ['cmake', '-G', 'Ninja',
                 '-DCMAKE_BUILD_TYPE=Release', '-DCMAKE_POSITION_INDEPENDENT_CODE=ON',
                 '-DCMAKE_POLICY_VERSION_MINIMUM=3.5', '-DBUILD_SHARED_LIBS=OFF',
                 '-DBUILD_TESTS=OFF', '-DBUILD_CLI=OFF', '-DUSE_HTTPS=OFF', '-DUSE_SSH=OFF',
                 '-DUSE_NTLMCLIENT=OFF', '-DUSE_ICONV=OFF', '-DUSE_BUNDLED_ZLIB=ON',
                 '-DREGEX_BACKEND=builtin', '-DUSE_GSSAPI=OFF',
                 '-DUSE_HTTP_PARSER=builtin']
    if args.system and os.name != 'nt' and args.system == 'windows':
        configure.append('-DCMAKE_SYSTEM_NAME=Windows')
    configure.append(str(source))
    subprocess.run(configure, cwd=build, env=env, check=True, stdout=sys.stderr)
    subprocess.run(['cmake', '--build', '.', '--target', 'libgit2package'],
                   cwd=build, env=env, check=True, stdout=sys.stderr)
    print((build / 'libgit2.a').as_posix())


if __name__ == '__main__':
    try:
        main()
    except (OSError, subprocess.SubprocessError) as error:
        sys.exit(str(error))
