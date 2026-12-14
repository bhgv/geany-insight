#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# EN: Plans and executes editor builds with Meson or Autotools.
# RU: Планирует и выполняет сборку редактора через Meson или Autotools.
"""Prepare the internal compiler, refresh build files, and build Geany Insight."""
import argparse
import json
import os
from pathlib import Path
import shlex
import shutil
import subprocess
import sys

sys.dont_write_bytecode = True
from select_clang_sdk import resolve as resolve_sdk

ROOT = Path(__file__).resolve().parents[2]


# EN: Parse argv and resolve editor build paths relative to root.
# RU: Разбирает argv и определяет пути сборки редактора относительно root.
def arguments(argv=None, root=ROOT):
    parser = argparse.ArgumentParser(
        prog='./build.sh', description=__doc__,
        epilog='Example: ./build.sh --prefix "$PWD/o" --install. '
               'Without arguments, build.sh builds and installs the editor with Meson.')
    parser.add_argument('--backend', choices=('autotools', 'meson'), default='autotools')
    parser.add_argument('--clang-provider', choices=('internal', 'system', 'disabled'), default='internal')
    parser.add_argument('--slang-provider', choices=('internal', 'disabled'), default='internal', help='Build the adapted HDL engine automatically (default: internal)')
    parser.add_argument('--slang-only', action='store_true', help='Build/stage only slang, without GTK or Clang prerequisites')
    parser.add_argument('--slang-build-dir', type=Path, default=root / '_external-slang')
    parser.add_argument('--build-dir', type=Path)
    parser.add_argument('--prefix', type=Path, default=root / 'out')
    parser.add_argument('--sdk', type=Path, default=root / '_external-clang-sdk')
    parser.add_argument('--download-cache', type=Path, default=root / '_editor-build' / 'downloads',
                        help='Cache for pinned simulator sources')
    parser.add_argument('--jobs', type=int, default=2)
    parser.add_argument('--skip-sdk-build', action='store_true', help='Use an already prepared SDK; rebuild it yourself after editing Clang')
    parser.add_argument('--configure-only', action='store_true')
    parser.add_argument('--no-html-docs', action='store_true', help='Skip HTML manual generation')
    parser.add_argument('--no-translations', action='store_true', help='Skip gettext catalogs and desktop translations')
    parser.add_argument('--install', action='store_true', help='Install after building; never invokes sudo')
    parser.add_argument('--plan', action='store_true', help='Print commands as JSON without executing or writing files')
    parser.add_argument('extra', nargs=argparse.REMAINDER, help='Arguments after -- are passed to configure or meson setup')
    args = parser.parse_args(argv)
    if args.jobs < 1:
        parser.error('--jobs must be positive')
    if args.slang_only and (args.slang_provider == 'disabled' or args.configure_only):
        parser.error('--slang-only needs the internal provider and cannot use --configure-only')
    if args.configure_only and args.install:
        parser.error('--configure-only cannot be combined with --install')
    if args.build_dir is None:
        # Reuse a user's existing in-tree Autotools build without deleting it.
        args.build_dir = root if args.backend == 'autotools' and (root / 'config.status').exists() else root / '_editor-build' / args.backend
    for name in ('build_dir', 'prefix', 'sdk', 'slang_build_dir', 'download_cache'):
        setattr(args, name, getattr(args, name).expanduser().resolve())
    if args.build_dir == args.sdk or args.build_dir == root / 'external/llvm-project':
        parser.error('Editor build directory must be separate from compiler files')
    if args.prefix == root:
        parser.error('Install into a separate prefix, not the source directory')
    if args.extra[:1] == ['--']:
        args.extra = args.extra[1:]
    reserved = {'--prefix', '-Dprefix', '--with-clang', '--without-clang', '--with-libclang',
                '--without-libclang', '--with-clang-provider', '-Dclang', '-Dclang-cpp',
                '-Dclang-provider', '-Dclang-sdk', '-Dclang-bootstrap', '--enable-clang-bootstrap', '--disable-clang-bootstrap'}
    if any(value.split('=', 1)[0] in reserved for value in args.extra):
        parser.error('Use the driver options for prefix and compiler selection')
    return args


# EN: Use the Windows bootstrap shell explicitly when it is available.
# RU: Используем точный путь к оболочке, выбранной сборщиком Windows.
def simulator_shell():
    shell = os.environ.get('INSIGHT_BOOTSTRAP_BASH')
    return Path(shell).as_posix() if shell else 'bash'


# EN: Return build commands for args and root, including optional documentation and locale settings.
# RU: Возвращает команды сборки args для root с опциями документации и переводов.
def plan(args, root=ROOT):
    steps = []
    def add(command, cwd=root, env=None):
        steps.append({'command': [str(x) for x in command], 'cwd': str(cwd), 'env': env or {}})
    if args.slang_only:
        add([sys.executable, root / 'insight/tools/build_external_slang.py', '--build', args.slang_build_dir, '--jobs', args.jobs, '--check'])
        if args.install:
            add([sys.executable, root / 'insight/tools/install_slang.py', '--build', args.slang_build_dir, '--prefix', args.prefix])
        return steps
    if args.clang_provider == 'internal':
        helper = 'select_clang_sdk.py' if args.skip_sdk_build else 'prepare_clang_sdk.py'
        command = [sys.executable, root / 'insight/tools' / helper, '--sdk', args.sdk]
        if not args.skip_sdk_build:
            command += ['--jobs', args.jobs]
        add(command)
    if args.slang_provider == 'internal':
        add([sys.executable, root / 'insight/tools/build_external_slang.py', '--build', args.slang_build_dir, '--jobs', args.jobs, '--check'])
    if args.backend == 'autotools':
        add(['sh', root / 'autogen.sh'], env={'NOCONFIGURE': '1'})
        command = ['sh', root / 'configure', '--prefix=' + str(args.prefix)]
        if args.clang_provider == 'internal':
            command += ['--with-clang-provider=internal', '--with-clang=' + str(args.sdk), '--disable-clang-bootstrap']
        elif args.clang_provider == 'system':
            command += ['--with-clang-provider=system', '--with-clang=yes']
        else:
            command += ['--without-clang']
        add(command + args.extra + (['--disable-html-docs'] if args.no_html_docs else []) +
            (['--disable-nls'] if args.no_translations else []), args.build_dir)
        if not args.configure_only:
            add(['make', '-j' + str(args.jobs)], args.build_dir)
            if args.install:
                add(['make', 'install'], args.build_dir)
    else:
        command = ['meson', 'setup']
        if os.environ.get('INSIGHT_OFFLINE') == '1':
            command += ['--wrap-mode=nodownload']
        if (args.build_dir / 'meson-private/coredata.dat').is_file():
            command += ['--reconfigure']
        command += [args.build_dir, root, '--prefix=' + str(args.prefix), '-Dclang-bundle=auto']
        if args.clang_provider == 'internal':
            command += ['-Dclang-sdk=' + str(args.sdk), '-Dclang-bootstrap=false']
        elif args.clang_provider == 'system':
            command += ['-Dclang-provider=system', '-Dclang-sdk=']
        else:
            command += ['-Dclang=disabled']
        # Clear cached provider/feature settings when reusing another mode's build.
        if args.clang_provider != 'disabled':
            command += ['-Dclang=enabled', '-Dclang-cpp=enabled']
        if args.clang_provider == 'internal':
            command += ['-Dclang-provider=internal']
        add(command + args.extra + (['-Dhtml-docs=disabled'] if args.no_html_docs else []) +
            (['-Dtranslations=false'] if args.no_translations else []))
        if not args.configure_only:
            add(['meson', 'compile', '-C', args.build_dir, '-j', args.jobs])
            if args.install:
                add(['meson', 'install', '-C', args.build_dir])
    if args.install and args.slang_provider == 'internal':
        add([sys.executable, root / 'insight/tools/install_slang.py', '--build', args.slang_build_dir, '--prefix', args.prefix])
    if args.install:
        manifest = json.loads((root / 'insight/tools/windows-toolchain.json').read_text(encoding='utf-8'))
        simulator = manifest['iverilog']
        add([simulator_shell(), (root / 'insight/tools/build-iverilog.sh').as_posix(), args.download_cache,
             args.prefix, args.jobs, simulator['version'], simulator['url'], simulator['sha256']])
    return steps


def prerequisites(args):
    if args.slang_only:
        return  # The slang builder performs its own compiler / CMake checks.
    tools = ['pkg-config', 'cmake', 'ninja']
    for variable, fallback in (('CC', 'cc'), ('CXX', 'c++')):
        compiler = shlex.split(os.environ.get(variable, fallback), posix=os.name != 'nt')
        if not compiler:
            raise ValueError(variable + ' must name a compiler')
        tools.append(compiler[0].strip('"'))
    if args.backend == 'autotools':
        tools += ['sh', 'autoreconf', 'autoconf', 'automake', 'autopoint', 'make']
    else:
        tools.append('meson')
    if args.install:
        tools += [simulator_shell(), 'curl', 'tar', 'make', 'bison', 'flex', 'gperf', 'rsync', 'patch']
    missing = [tool for tool in tools if not shutil.which(tool)]
    if args.install and not any(shutil.which(tool) for tool in ('sha256sum', 'shasum')):
        missing.append('sha256sum or shasum')
    if args.backend == 'autotools' and not any(shutil.which(tool) for tool in ('libtoolize', 'glibtoolize')):
        missing.append('libtoolize (glibtoolize on macOS)')
    if missing:
        raise ValueError('Missing build tools: ' + ', '.join(missing) + '. Install these tools and GTK development files; system Clang is not required for the internal provider.')


def execute(args, root=ROOT, run=subprocess.run):
    prerequisites(args)
    if not args.slang_only and args.clang_provider == 'internal' and args.skip_sdk_build:
        resolve_sdk(args.sdk)
    steps = plan(args, root)
    for number, step in enumerate(steps, 1):
        cwd = Path(step['cwd'])
        cwd.mkdir(parents=True, exist_ok=True)
        environment = dict(os.environ, **step['env'])
        display_command = ' '.join(shlex.quote(value) for value in step['command'])
        print(f'[{number}/{len(steps)}] {display_command}', flush=True)
        run(step['command'], cwd=cwd, env=environment, check=True)
    print('Configuration ready:' if args.configure_only else 'Build ready:', args.slang_build_dir if args.slang_only else args.build_dir)
    if args.install:
        print('Installed:', args.prefix)


def main(argv=None):
    argv = sys.argv[1:] if argv is None else list(argv)
    args = arguments(argv or ['--help'])
    if args.plan:
        print(json.dumps(plan(args), indent=2))
        return 0
    try:
        execute(args)
    except (ValueError, OSError) as exc:
        print(str(exc), file=sys.stderr)
        return 1
    except subprocess.CalledProcessError as exc:
        print(f'Build stopped: exit status {exc.returncode}', file=sys.stderr)
        return exc.returncode if exc.returncode > 0 else 1
    except KeyboardInterrupt:
        return 130
    return 0


if __name__ == '__main__':
    sys.exit(main())
