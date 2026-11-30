#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# EN: Exercises editor build planning and the internal Clang SDK preparation paths.
# RU: Проверяет планирование сборки редактора и подготовку внутреннего Clang SDK.
import contextlib
import io
import json
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import unittest
from unittest.mock import patch

sys.dont_write_bytecode = True
sys.path.insert(0, str(Path(__file__).resolve().parents[1] / 'tools'))
import build_editor
import build_external_clang
import prepare_clang_sdk
from build_external_clang import PIN, check_cmake, copy_tree


def sdk_fixture(sdk):
    for name in ('include/clang/Tooling/Tooling.h', 'include/llvm/Config/llvm-config.h',
                 'lib/libclang-cpp.so', 'lib/libLLVM.so', 'bin/llvm-config'):
        p = sdk / name
        p.parent.mkdir(parents=True, exist_ok=True)
        p.write_text('fixture')
    (sdk / 'source-manifest.json').write_text(json.dumps({'revision': PIN}))


class BuildFlow(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name) / 'source with spaces'
        self.root.mkdir()
        manifest = Path(build_editor.__file__).with_name('windows-toolchain.json')
        fixture = self.root / 'insight/tools' / manifest.name
        fixture.parent.mkdir(parents=True)
        fixture.write_bytes(manifest.read_bytes())

    def args(self, *args):
        return build_editor.arguments(list(args), self.root)

    def test_legacy_patch_is_idempotent_and_preserves_unrelated_edits(self):
        source = self.root / 'compiler'
        source.mkdir()
        subprocess.run(['git', 'init', '-q', str(source)], check=True)
        patch_dir = self.root / 'external/cmake310'
        patch_dir.mkdir(parents=True)
        (patch_dir / 'llvm18.patch').write_text(
            'diff --git a/file.txt b/file.txt\n--- a/file.txt\n+++ b/file.txt\n'
            '@@ -1 +1 @@\n-old\n+compatible\n')
        (source / 'file.txt').write_text('old\n')
        (source / 'user.cpp').write_text('keep my code')
        with patch.object(build_external_clang, 'ROOT', self.root):
            build_external_clang.apply_cmake310_patch(source)
            build_external_clang.apply_cmake310_patch(source)
            self.assertEqual((source / 'file.txt').read_text(), 'compatible\n')
            (source / 'file.txt').write_text('user changed this\n')
            with self.assertRaisesRegex(ValueError, 'conflicts'):
                build_external_clang.apply_cmake310_patch(source)
        self.assertEqual((source / 'file.txt').read_text(), 'user changed this\n')
        self.assertEqual((source / 'user.cpp').read_text(), 'keep my code')

    def test_old_cmake_reports_required_version_before_configure(self):
        for version in ('3.9.6', '2.8.12'):
            with self.assertRaisesRegex(ValueError, 'CMake >= 3.10'):
                check_cmake(lambda *a, **k: 'cmake version ' + version)
        for version in ('3.10.2', '3.10.3', '3.19.8', '3.20.0', '3.31.6', '4.0.0'):
            check_cmake(lambda *a, **k: 'cmake version ' + version)

    # EN: Create the two relevant header fixtures and source entry points below self's temporary tree.
    # RU: Создаёт в тестовом дереве self два нужных заголовка и точки входа сборки.
    def compiler_fixture(self):
        source = self.root / 'compiler'
        for name in ('llvm/CMakeLists.txt', 'clang/CMakeLists.txt', 'llvm/LICENSE.TXT', 'clang/LICENSE.TXT'):
            path = source / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text('fixture')
        for name, anchor in build_external_clang.CSTDINT_ANCHORS.items():
            header = source / name
            header.parent.mkdir(parents=True, exist_ok=True)
            header.write_bytes(b'#include ' + anchor + b'\n// Local text\n')
        return source

    # EN: Check the real build entry point in self without starting CMake.
    # RU: Проверяет в self штатную точку входа сборки без запуска CMake.
    def test_linux_build_patches_headers_before_configure(self):
        source = self.compiler_fixture()
        argv = ['build_external_clang.py', '--source', str(source)]

        # EN: Verify the CMake command receives already prepared sources.
        # RU: Проверяет, что команда CMake получает уже подготовленные исходники.
        def configure(command):
            self.assertEqual(command[0], 'cmake')
            for name in build_external_clang.CSTDINT_ANCHORS:
                text = (source / name).read_text()
                self.assertEqual(text.count('#include <cstdint>'), 1)
                self.assertIn('// Local text', text)

        with patch.object(build_external_clang.platform, 'system', return_value='Linux'), \
                patch.object(build_external_clang, 'check_cmake', return_value=(3, 25, 0)), \
                patch.object(build_external_clang.subprocess, 'check_output', return_value=PIN), \
                patch.object(build_external_clang, 'run', side_effect=configure) as run:
            with patch.object(sys, 'argv', argv + ['--plan']), contextlib.redirect_stdout(io.StringIO()):
                build_external_clang.main()
            run.assert_not_called()
            for name in build_external_clang.CSTDINT_ANCHORS:
                self.assertNotIn(b'<cstdint>', (source / name).read_bytes())
            with patch.object(sys, 'argv', argv + ['--configure-only']):
                build_external_clang.main()
                build_external_clang.main()
            self.assertEqual(run.call_count, 2)

    # EN: Confirm self's reused builds stage a fixed public header without editing the source checkout.
    # RU: Проверяет в self, что готовая сборка получает исправленный публичный заголовок без правки исходника.
    def test_reuse_build_stages_compatible_public_header(self):
        source = self.compiler_fixture()
        build, sdk = self.root / 'build', self.root / 'sdk'
        llvm_config = 'llvm-config.exe' if os.name == 'nt' else 'llvm-config'
        for name in ('CMakeCache.txt', 'bin/' + llvm_config, 'lib/libclang-cpp.so', 'lib/libLLVM.so'):
            path = build / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text('fixture')
        argv = ['build_external_clang.py', '--source', str(source), '--build', str(build),
                '--sdk', str(sdk), '--reuse-build']
        with patch.object(sys, 'argv', argv), contextlib.redirect_stdout(io.StringIO()), \
                patch.object(build_external_clang.platform, 'system', return_value='Linux'), \
                patch.object(build_external_clang.subprocess, 'check_output', side_effect=[PIN, '', b'']):
            build_external_clang.main()
        self.assertIn(b'<cstdint>', (sdk / 'include/llvm/ADT/SmallVector.h').read_bytes())
        self.assertNotIn(b'<cstdint>', (source / build_external_clang.SMALL_VECTOR).read_bytes())

    # EN: Confirm self's automatic header edits are reusable and additional user edits still trigger a rebuild.
    # RU: Проверяет в self, что автоматические правки не требуют пересборки, а пользовательские требуют.
    def test_only_automatic_header_edits_are_ignored(self):
        source = self.compiler_fixture()
        git = ['git', '-C', str(source)]
        subprocess.run(git + ['init', '-q'], check=True)
        subprocess.run(git + ['add', '.'], check=True)
        subprocess.run(git + ['-c', 'user.name=Test', '-c', 'user.email=test@example.invalid',
                              'commit', '-qm', 'Pinned test source'], check=True)
        for name, anchor in build_external_clang.CSTDINT_ANCHORS.items():
            build_external_clang.ensure_cstdint_include(source / name, anchor)
        self.assertFalse(build_external_clang.source_is_modified(source))
        header = source / build_external_clang.SMALL_VECTOR
        with header.open('ab') as stream:
            stream.write(b'// User change\n')
        self.assertTrue(build_external_clang.source_is_modified(source))

    def test_header_copy_merges_existing_tree_on_python37(self):
        source = self.root / 'headers'
        target = self.root / 'sdk'
        (source / 'nested').mkdir(parents=True)
        (source / 'nested/new.h').write_text('new')
        target.mkdir()
        (target / 'old.h').write_text('keep')
        copy_tree(source, target)
        self.assertEqual((target / 'nested/new.h').read_text(), 'new')
        self.assertEqual((target / 'old.h').read_text(), 'keep')

    def test_no_arguments_print_help_without_building(self):
        output = io.StringIO()
        with patch.object(build_editor, 'execute') as execute, contextlib.redirect_stdout(output):
            with self.assertRaises(SystemExit) as result:
                build_editor.main([])
        self.assertEqual(result.exception.code, 0)
        execute.assert_not_called()
        self.assertIn('--clang-provider', output.getvalue())
        self.assertIn('Example:', output.getvalue())

    def test_execution_does_not_require_python38_shlex_join(self):
        args = self.args('--clang-provider', 'disabled', '--slang-provider', 'disabled', '--configure-only')
        calls = []
        with patch.object(build_editor, 'prerequisites'), patch.object(
                build_editor.shlex, 'join', None, create=True), contextlib.redirect_stdout(io.StringIO()):
            build_editor.execute(args, self.root, lambda command, **kwargs: calls.append(command))
        self.assertEqual(len(calls), 2)

    def test_default_flow_refreshes_stale_configure_before_using_it(self):
        args = self.args('--install')
        old = self.root / 'configure'
        old.write_text('stale system-clang checks')
        observed = []
        def run(command, **kwargs):
            observed.append((command, kwargs))
            if str(self.root / 'autogen.sh') in command:
                self.assertEqual(kwargs['env']['NOCONFIGURE'], '1')
                old.write_text('fresh internal compiler checks')
            if str(old) in command:
                self.assertEqual(old.read_text(), 'fresh internal compiler checks')
                self.assertIn('--with-clang=' + str(args.sdk), command)
            self.assertTrue(kwargs['check'])
            self.assertNotIn('shell', kwargs)
        with patch.object(build_editor, 'prerequisites'), contextlib.redirect_stdout(io.StringIO()):
            build_editor.execute(args, self.root, run)
        self.assertIn('prepare_clang_sdk.py', observed[0][0][1])
        self.assertEqual(observed[-3][0], ['make', 'install'])
        self.assertEqual(observed[-3][1]['cwd'], args.build_dir)
        self.assertIn('install_slang.py', observed[-2][0][1])
        self.assertIn('build-iverilog.sh', observed[-1][0][1])

    def test_system_and_disabled_never_prepare_or_fetch_compiler(self):
        for provider in ('system', 'disabled'):
            steps = build_editor.plan(self.args('--clang-provider', provider), self.root)
            self.assertFalse(any('sdk.py' in ' '.join(x['command']) for x in steps))
            self.assertFalse(any(x['command'][0] == 'git' for x in steps))

    def test_meson_reconfiguration_clears_cached_internal_sdk_for_system(self):
        directory = self.root / 'old-build/meson-private'
        directory.mkdir(parents=True)
        (directory / 'coredata.dat').write_text('old settings')
        args = self.args('--backend', 'meson', '--clang-provider', 'system', '--build-dir', str(directory.parent))
        command = next(x['command'] for x in build_editor.plan(args, self.root) if x['command'][:2] == ['meson', 'setup'])
        self.assertIn('--reconfigure', command)
        self.assertIn('-Dclang-sdk=', command)
        self.assertIn('-Dclang-provider=system', command)

    # EN: Verify self's HTML and gettext switches map to separate flags in both build systems.
    # RU: Проверяет в self независимые флаги HTML и gettext в обеих системах сборки.
    def test_html_and_translations_can_be_disabled_independently(self):
        for backend, html, translations in (
                ('autotools', '--disable-html-docs', '--disable-nls'),
                ('meson', '-Dhtml-docs=disabled', '-Dtranslations=false')):
            for option, expected, other in (('--no-html-docs', html, translations),
                                            ('--no-translations', translations, html)):
                args = self.args('--backend', backend, '--configure-only', option)
                commands = [step['command'] for step in build_editor.plan(args, self.root)]
                self.assertTrue(any(expected in command for command in commands))
                self.assertFalse(any(other in command for command in commands))

    def test_slang_is_automatic_for_both_build_systems(self):
        for backend in ('autotools', 'meson'):
            steps = build_editor.plan(self.args('--backend', backend, '--install'), self.root)
            names = [' '.join(step['command']) for step in steps]
            self.assertEqual(sum('build_external_slang.py' in x for x in names), 1)
            self.assertIn('install_slang.py', names[-2])
            self.assertIn('build-iverilog.sh', names[-1])
            self.assertLess(next(i for i, x in enumerate(names) if 'build_external_slang.py' in x),
                            next(i for i, x in enumerate(names) if 'autogen.sh' in x or x.startswith('meson setup')))

    def test_slang_only_has_no_editor_or_clang_steps(self):
        args = self.args('--slang-only', '--install', '--prefix', str(self.root / 'selected output'))
        with patch.object(build_editor.shutil, 'which', return_value=None):
            build_editor.prerequisites(args)
        steps = build_editor.plan(args, self.root)
        self.assertEqual(len(steps), 2)
        self.assertIn('build_external_slang.py', steps[0]['command'][1])
        self.assertIn('--check', steps[0]['command'])
        self.assertEqual(steps[1]['command'][-1], str(args.prefix))

    def test_explicit_slang_disabled_never_builds_or_installs_it(self):
        steps = build_editor.plan(self.args('--slang-provider', 'disabled', '--install'), self.root)
        self.assertFalse(any('slang.py' in ' '.join(x['command']) for x in steps))

    def test_slang_failure_stops_editor_configuration(self):
        args = self.args('--clang-provider', 'system', '--install')
        calls = []
        def fail(command, **kwargs):
            calls.append(command)
            raise subprocess.CalledProcessError(9, command)
        with patch.object(build_editor, 'prerequisites'), contextlib.redirect_stdout(io.StringIO()):
            with self.assertRaises(subprocess.CalledProcessError):
                build_editor.execute(args, self.root, fail)
        self.assertEqual(len(calls), 1)
        self.assertIn('build_external_slang.py', calls[0][1])

    def test_existing_in_tree_configuration_is_reused_without_cleanup(self):
        (self.root / 'config.status').write_text('old build')
        self.assertEqual(self.args().build_dir, self.root)

    def test_configuration_failure_stops_before_compile_or_install(self):
        args = self.args('--clang-provider', 'system', '--install')
        commands = []
        def fail(command, **kwargs):
            commands.append(command)
            raise subprocess.CalledProcessError(7, command)
        with patch.object(build_editor, 'prerequisites'), contextlib.redirect_stdout(io.StringIO()):
            with self.assertRaises(subprocess.CalledProcessError):
                build_editor.execute(args, self.root, fail)
        self.assertEqual(len(commands), 1)

    def test_plan_does_not_write_or_execute(self):
        before = list(self.root.iterdir())
        with patch.object(build_editor, 'ROOT', self.root), patch.object(build_editor, 'execute', side_effect=AssertionError('executed')), contextlib.redirect_stdout(io.StringIO()) as output:
            self.assertEqual(build_editor.main(['--plan', '--clang-provider', 'system']), 0)
        self.assertTrue(json.loads(output.getvalue()))
        self.assertEqual(list(self.root.iterdir()), before)

    def test_contradictory_and_invalid_arguments_decline(self):
        for argv in (['--jobs', '0'], ['--configure-only', '--install'], ['--slang-only', '--slang-provider', 'disabled'],
                     ['--', '--with-clang-provider=system']):
            with contextlib.redirect_stderr(io.StringIO()), self.assertRaises(SystemExit):
                self.args(*argv)


class Preparation(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory()
        self.addCleanup(self.temp.cleanup)
        self.root = Path(self.temp.name)
        self.sdk = self.root / 'sdk'

    def test_resource_only_install_respects_staged_destination(self):
        include = self.sdk / 'lib/clang/18/include'
        include.mkdir(parents=True)
        (include / 'stddef.h').write_text('builtin header')
        license = self.sdk / 'share/licenses/llvm/LICENSE.TXT'
        license.parent.mkdir(parents=True)
        license.write_text('fixture license')
        stage = self.root / 'staged prefix/share/geany/insight/clang'
        tool = Path(__file__).resolve().parents[1] / 'tools/bundle_clang.py'
        result = subprocess.run([sys.executable, str(tool), '--sdk-lib', str(self.sdk / 'lib'),
                                 '--resources-only', '--resource-destination', str(stage)],
                                env=dict(os.environ, PYTHONDONTWRITEBYTECODE='1'), capture_output=True, text=True)
        self.assertEqual(result.returncode, 0, result.stderr)
        self.assertEqual((stage / 'resources/include/stddef.h').read_text(), 'builtin header')
        self.assertTrue(list((stage / 'licenses').iterdir()))
        self.assertFalse((stage / 'runtime.json').exists())

    def test_complete_sdk_needs_no_tools_or_downloads(self):
        sdk_fixture(self.sdk)
        with patch.object(prepare_clang_sdk.shutil, 'which', return_value=None):
            paths = prepare_clang_sdk.prepare(self.sdk, root=self.root, run=lambda *a, **k: self.fail('executed'))
        self.assertEqual(paths[0], self.sdk)

    def test_missing_sdk_initializes_only_missing_sources_then_builds(self):
        calls = []
        def run(command, **kwargs):
            calls.append(command)
            if command[0] == 'git':
                for name in ('llvm/CMakeLists.txt', 'clang/CMakeLists.txt'):
                    path = self.root / 'external/llvm-project' / name
                    path.parent.mkdir(parents=True, exist_ok=True)
                    path.write_text('fixture')
            else:
                sdk_fixture(self.sdk)
            self.assertIs(kwargs['stdout'], sys.stderr)
            self.assertNotIn('shell', kwargs)
        with patch.object(prepare_clang_sdk.shutil, 'which', return_value='/tools/tool'), contextlib.redirect_stderr(io.StringIO()):
            prepare_clang_sdk.prepare(self.sdk, root=self.root, run=run)
        self.assertEqual(calls[0][:3], ['git', 'submodule', 'update'])
        self.assertIn('build_external_clang.py', calls[1][1])

    def test_existing_source_edits_are_not_reset_or_checked_out(self):
        source = self.root / 'external/llvm-project'
        for name in ('llvm/CMakeLists.txt', 'clang/CMakeLists.txt'):
            path = source / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text('local changes')
        calls = []
        def run(command, **kwargs):
            calls.append(command)
            sdk_fixture(self.sdk)
        with patch.object(prepare_clang_sdk.shutil, 'which', return_value='/tools/tool'), contextlib.redirect_stderr(io.StringIO()):
            prepare_clang_sdk.prepare(self.sdk, root=self.root, run=run)
        self.assertEqual(len(calls), 1)
        self.assertEqual((source / 'clang/CMakeLists.txt').read_text(), 'local changes')

    def test_local_compiler_edit_rebuilds_without_reset(self):
        sdk_fixture(self.sdk)
        source = self.root / 'external/llvm-project'
        for name in ('llvm/CMakeLists.txt', 'clang/CMakeLists.txt', '.git', 'clang/edit.cpp'):
            path = source / name
            path.parent.mkdir(parents=True, exist_ok=True)
            path.write_text('local edits')
        calls = []
        def run(command, **kwargs):
            calls.append(command)
            sdk_fixture(self.sdk)
        with patch.object(prepare_clang_sdk.subprocess, 'check_output', side_effect=[PIN, b' M clang/edit.cpp\n']), patch.object(prepare_clang_sdk.shutil, 'which', return_value='/tools/tool'), contextlib.redirect_stderr(io.StringIO()):
            prepare_clang_sdk.prepare(self.sdk, root=self.root, run=run)
        self.assertEqual(len(calls), 1)
        self.assertNotEqual(calls[0][0], 'git')
        self.assertEqual((source / 'clang/edit.cpp').read_text(), 'local edits')

    def test_wrong_revision_sdk_is_not_overwritten(self):
        sdk_fixture(self.sdk)
        manifest = self.sdk / 'source-manifest.json'
        manifest.write_text('{"revision":"other"}')
        with self.assertRaisesRegex(ValueError, 'Refusing'):
            prepare_clang_sdk.prepare(self.sdk, root=self.root, run=lambda *a, **k: self.fail('executed'))
        self.assertEqual(json.loads(manifest.read_text())['revision'], 'other')

    def test_unrecognized_nonempty_sdk_declines_without_writes(self):
        self.sdk.mkdir()
        keep = self.sdk / 'user-file'
        keep.write_text('keep')
        with self.assertRaisesRegex(ValueError, 'Refusing'):
            prepare_clang_sdk.prepare(self.sdk, root=self.root)
        self.assertEqual(keep.read_text(), 'keep')

    def test_incomplete_nonempty_source_declines_without_writes(self):
        source = self.root / 'external/llvm-project'
        source.mkdir(parents=True)
        keep = source / 'user-file'
        keep.write_text('keep')
        with self.assertRaisesRegex(ValueError, 'refusing'):
            prepare_clang_sdk.prepare(self.sdk, root=self.root)
        self.assertEqual(keep.read_text(), 'keep')


if __name__ == '__main__':
    unittest.main()
