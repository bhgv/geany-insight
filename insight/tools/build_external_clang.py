#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# EN: Builds the pinned editable LLVM/Clang source and stages an editor SDK.
# RU: Собирает закреплённые исходники LLVM/Clang и подготавливает SDK редактора.
"""Build the pinned, editable external LLVM/Clang source into a local editor SDK."""
import argparse
import json
import os
from pathlib import Path
import platform
import re
import sys
import shutil
import subprocess
import tempfile

PIN = '3b5b5c1ec4a3095ab096dd780e84d7ab81f3d7ff'
ROOT = Path(__file__).resolve().parents[2]
SMALL_VECTOR = 'llvm/include/llvm/ADT/SmallVector.h'
CSTDINT_ANCHORS = {
    SMALL_VECTOR: b'<cstddef>',
    'llvm/lib/Target/X86/MCTargetDesc/X86MCTargetDesc.h': b'<string>',
}


def check_cmake(check_output=subprocess.check_output):
    output = check_output(['cmake', '--version'], universal_newlines=True)
    match = re.search(r'cmake version (\d+)\.(\d+)\.(\d+)', output)
    if not match or tuple(map(int, match.groups())) < (3, 10, 0):
        raise ValueError('Internal Clang SDK needs CMake >= 3.10; found: ' + output.strip())
    return tuple(map(int, match.groups()))


def apply_cmake310_patch(source, run=subprocess.run):
    """Apply all hunks atomically, or reuse them; never reset compiler edits."""
    patch = ROOT / 'external/cmake310/llvm18.patch'
    command = ['git', '-C', str(source), 'apply']
    options = dict(stdout=subprocess.PIPE, stderr=subprocess.PIPE, universal_newlines=True)
    if run(command + ['--reverse', '--check', str(patch)], **options).returncode == 0:
        return
    check = run(command + ['--check', str(patch)], **options)
    if check.returncode:
        raise ValueError('CMake 3.10 compatibility patch conflicts with local compiler edits; '
                         'no files changed. Details: ' + check.stderr.strip())
    run(command + [str(patch)], check=True)


# EN: Add <cstdint> after anchor in contents. Return bytes, or None when the anchor is missing.
# RU: Добавляет <cstdint> после anchor в contents. Возвращает байты или None, если anchor отсутствует.
def with_cstdint_include(contents, anchor):
    if re.search(rb'(?m)^[ \t]*#[ \t]*include[ \t]+<cstdint>', contents):
        return contents
    updated, count = re.subn(
        rb'(?m)^(#include ' + re.escape(anchor) + rb'[ \t]*)(\r?\n)',
        rb'\1\2#include <cstdint>\2', contents, count=1)
    return updated if count else None


# EN: Ensure header declares fixed-width integer types after anchor. Preserve its other contents and mode.
# RU: Подключает типы фиксированной ширины после anchor в header, сохраняя остальной текст и права.
def ensure_cstdint_include(header, anchor):
    contents = header.read_bytes()
    updated = with_cstdint_include(contents, anchor)
    if updated is None:
        raise ValueError('Cannot locate ' + anchor.decode('ascii') + ' in ' + str(header))
    if updated == contents:
        return
    with tempfile.TemporaryDirectory(dir=str(header.parent)) as temp:
        replacement = Path(temp) / header.name
        replacement.write_bytes(updated)
        shutil.copymode(header, replacement)
        os.replace(replacement, header)


# EN: Detect user edits in source while ignoring exact unstaged header backports from this builder.
# RU: Находит пользовательские правки source, исключая только точные неиндексированные правки заголовков сборщика.
def source_is_modified(source):
    git = ['git', '-C', str(source)]
    status = subprocess.check_output(git + ['status', '--porcelain', '-z'])
    if not status:
        return False
    anchors = {os.fsencode(name): anchor for name, anchor in CSTDINT_ANCHORS.items()}
    for record in status.rstrip(b'\0').split(b'\0'):
        path = record[3:]
        if not record.startswith(b' M ') or path not in anchors:
            return True
        name = os.fsdecode(path)
        original = subprocess.check_output(git + ['show', 'HEAD:' + name])
        working = (source / name).read_bytes()
        if working.replace(b'\r\n', b'\n') != with_cstdint_include(
                original.replace(b'\r\n', b'\n'), anchors[path]):
            return True
    return False


def copy_tree(source, destination):
    """Merge headers without Python 3.8-only copytree options."""
    for directory, folders, files in os.walk(str(source)):
        target = destination / Path(directory).relative_to(source)
        target.mkdir(parents=True, exist_ok=True)
        for name in files:
            shutil.copy2(Path(directory) / name, target / name)


def run(args):
    subprocess.run([str(a) for a in args], check=True)


# EN: Build or stage the SDK according to the command line. Raise on failed configuration or staging.
# RU: Собирает или подготавливает SDK по аргументам командной строки. Передаёт сбои настройки и установки.
def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--source', type=Path, default=ROOT / 'external/llvm-project')
    parser.add_argument('--build', type=Path, default=ROOT / '_external-clang')
    parser.add_argument('--sdk', type=Path, default=ROOT / '_external-clang-sdk')
    parser.add_argument('--jobs', type=int, default=2)
    parser.add_argument('--targets', default={'x86_64': 'X86', 'AMD64': 'X86', 'aarch64': 'AArch64', 'arm64': 'AArch64'}.get(platform.machine(), 'X86'))
    parser.add_argument('--configure-only', action='store_true')
    parser.add_argument('--reuse-build', action='store_true', help='Stage an already compiled, trusted CI build cache from a clean pinned checkout')
    parser.add_argument('--plan', action='store_true', help='Print the exact build commands without running CMake')
    args = parser.parse_args()
    source, build, sdk = (p.resolve() for p in (args.source, args.build, args.sdk))
    if args.jobs < 1:
        parser.error('--jobs must be positive')
    if not (source / 'llvm/CMakeLists.txt').is_file() or not (source / 'clang/CMakeLists.txt').is_file():
        parser.error('Missing sources: git submodule update --init --depth 1 external/llvm-project')
    revision = subprocess.check_output(['git', '-C', str(source), 'rev-parse', 'HEAD'], text=True).strip()
    if revision != PIN:
        parser.error('External LLVM revision differs from the pinned source; update this build integration deliberately')
    # Local source edits are intentional. Never reset, clean or download over them.
    cmake_version = check_cmake() if not args.reuse_build else (3, 20, 0)
    legacy_cmake = cmake_version < (3, 20, 0)
    if legacy_cmake and platform.system() != 'Linux':
        parser.error('CMake 3.10 compatibility is supported for the Linux SDK; use CMake >= 3.20 on other platforms')
    configure = ['cmake', '-G', 'Ninja', '-H' + str(source / 'llvm'), '-B' + str(build),
                 '-DGEANY_CMAKE_COMPAT_DIR=' + str(ROOT / 'external/cmake310'),
                 '-DCMAKE_BUILD_TYPE=Release', '-DLLVM_ENABLE_PROJECTS=clang',
                 '-DLLVM_TARGETS_TO_BUILD=' + args.targets,
                 '-DLLVM_BUILD_LLVM_DYLIB=ON', '-DLLVM_LINK_LLVM_DYLIB=ON',
                 '-DCLANG_LINK_CLANG_DYLIB=ON', '-DLLVM_INCLUDE_TESTS=OFF',
                 '-DCLANG_INCLUDE_TESTS=OFF', '-DLLVM_INCLUDE_EXAMPLES=OFF',
                 '-DLLVM_INCLUDE_BENCHMARKS=OFF', '-DLLVM_ENABLE_BINDINGS=OFF',
                 '-DLLVM_ENABLE_ZLIB=OFF', '-DLLVM_ENABLE_ZSTD=OFF',
                 '-DLLVM_ENABLE_TERMINFO=OFF', '-DLLVM_ENABLE_LIBXML2=OFF']
    compile_command = ['ninja', '-C', str(build), '-j', str(args.jobs),
                       'clang-cpp', 'llvm-config', 'clang-resource-headers']
    if args.plan:
        print(json.dumps({'revision': revision, 'configure': configure, 'build': compile_command, 'sdk': str(sdk)}, indent=2))
        return
    shared_suffix = '.dylib' if platform.system() == 'Darwin' else '.so'
    if args.reuse_build:
        if args.configure_only:
            parser.error('--reuse-build and --configure-only cannot be combined')
        dirty = subprocess.check_output(['git', '-C', str(source), 'status', '--porcelain'], text=True)
        if dirty.strip():
            parser.error('Do not reuse a compiler cache with local source edits; rebuild normally')
        required = [build / 'CMakeCache.txt', build / 'bin' / ('llvm-config.exe' if os.name == 'nt' else 'llvm-config')]
        if os.name != 'nt':
            required += [build / ('lib/libclang-cpp' + shared_suffix), build / ('lib/libLLVM' + shared_suffix)]
        if not all(p.is_file() for p in required):
            parser.error('Incomplete compiler cache; rebuild normally')
        print('Reusing pinned source compiler outputs; no source timestamps are used as a cache key')
    else:
        if legacy_cmake:
            apply_cmake310_patch(source)
        for path, anchor in CSTDINT_ANCHORS.items():
            ensure_cstdint_include(source / path, anchor)
        run(configure)
        if args.configure_only:
            return
        run(compile_command)
    include = sdk / 'include'
    for folder in (source / 'llvm/include', build / 'include', source / 'clang/include', build / 'tools/clang/include'):
        if folder.is_dir():
            copy_tree(folder, include)
    if args.reuse_build:
        ensure_cstdint_include(sdk / Path(SMALL_VECTOR).relative_to('llvm'), CSTDINT_ANCHORS[SMALL_VECTOR])
    (sdk / 'bin').mkdir(parents=True, exist_ok=True)
    executable = 'llvm-config.exe' if os.name == 'nt' else 'llvm-config'
    shutil.copy2(build / 'bin' / executable, sdk / 'bin' / executable)
    library = sdk / 'lib'
    if os.name == 'nt':
        copy_tree(build / 'lib', library)
        for dll in (build / 'bin').glob('*.dll'):
            shutil.copy2(dll, sdk / 'bin' / dll.name)
    elif not library.exists():
        library.symlink_to(build / 'lib', target_is_directory=True)
    elif library.resolve() != (build / 'lib').resolve():
        parser.error('SDK lib already points elsewhere; choose another SDK directory')
    # LLVM may use libLLVM.so.18.1 or a libLLVM-18.so name, depending on
    # its shared-library configuration. Prefer the generated development link.
    if os.name != 'nt' and not (library / ('libLLVM' + shared_suffix)).exists():
        patterns = ('libLLVM*.dylib',) if shared_suffix == '.dylib' else ('libLLVM.so.*', 'libLLVM-[0-9]*.so*')
        candidates = sorted(p for pattern in patterns for p in library.glob(pattern) if p.is_file())
        if not candidates:
            parser.error('Source build is missing the LLVM shared library')
        alias = library / ('libLLVM' + shared_suffix)
        if alias.is_symlink():
            parser.error('SDK contains a broken LLVM development link; choose another SDK directory')
        alias.symlink_to(candidates[0].name)
    for base in (sdk, build):
        licenses = base / 'share/licenses/llvm'
        licenses.mkdir(parents=True, exist_ok=True)
        for project in ('llvm', 'clang'):
            shutil.copy2(source / project / 'LICENSE.TXT', licenses / (project + '-LICENSE.TXT'))
    (sdk / 'source-manifest.json').write_text(json.dumps({'revision': revision, 'source': str(source),
                                                        'locally_modified': source_is_modified(source)}, indent=2))
    print('SDK ready:', sdk)
    print('Editor: meson setup build-editor -Dclang-sdk=' + str(sdk) + ' -Dclang=enabled -Dclang-cpp=enabled -Dclang-bundle=true')


if __name__ == '__main__':
    try:
        main()
    except (ValueError, OSError, subprocess.CalledProcessError) as exc:
        print('Internal Clang build stopped: ' + str(exc), file=sys.stderr)
        sys.exit(1)
