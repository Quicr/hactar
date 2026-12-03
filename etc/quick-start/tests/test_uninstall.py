"""Exercise real temporary-file cleanup with mocked package/toolchain managers.

Run with: python3 -m unittest discover -s etc/quick-start/tests -v
"""

import json
import os
from pathlib import Path
import subprocess
import tempfile
import unittest


QUICK_START = Path(__file__).resolve().parents[1]
MOCK = r'''#!/usr/bin/env python3
import json
import os
from pathlib import Path
import sys

command = Path(sys.argv[0]).name
args = sys.argv[1:]
with open(os.environ['MOCK_LOG'], 'a') as log:
    log.write(json.dumps([command] + args) + '\n')
if os.environ.get('FAIL_COMMAND') == command:
    sys.exit(23)
if command == 'uname':
    print(os.environ.get('MOCK_OS', 'Linux'))
elif command == 'git':
    if args[0] == 'clone':
        sdk = Path(args[-1])
        (sdk / '.git').mkdir(parents=True)
        (sdk / 'install.sh').write_text('mkdir -p "$IDF_TOOLS_PATH/tools"\n')
        (sdk / 'export.sh').write_text('export IDF_ACTIVATED=yes\n')
        (sdk / 'tools').mkdir()
        (sdk / 'tools/idf_tools.py').write_text('')
    elif args[2] == 'rev-parse':
        print('expected-commit')
    elif args[2] == 'remote':
        print(os.environ.get('MOCK_ORIGIN', 'https://github.com/espressif/esp-idf.git'))
elif command == 'espup' and args[0] == 'install':
    Path(args[args.index('--export-file') + 1]).write_text('export ESP_ACTIVATED=yes\n')
elif command == 'rustup':
    if args == ['toolchain', 'list']:
        print(os.environ.get('MOCK_TOOLCHAINS', 'stable-x86_64-unknown-linux-gnu (default)\nesp'))
    elif args[:2] == ['target', 'list']:
        print('thumbv6m-none-eabi\nthumbv7em-none-eabihf\nwasm32-unknown-unknown')
    elif args[:2] == ['component', 'list']:
        print('llvm-tools-x86_64-unknown-linux-gnu\nrustfmt-x86_64-unknown-linux-gnu')
elif command == 'cargo' and args == ['+stable', 'install', '--list']:
    print('cargo-binutils v0.4.0:\n    cargo-objcopy\nespup v0.1.0:\n    espup\n'
          'ldproxy v0.3.0:\n    ldproxy\nwasm-pack v0.13.0:\n    wasm-pack\n'
          'unrelated v1.0.0:\n    unrelated')
elif command == 'dpkg-query':
    if args[-1] not in ('openocd', 'gdb-multiarch'):
        sys.exit(1)
    print('install ok installed', end='')
elif command == 'brew' and args[:2] == ['list', '--versions']:
    if args[-1] not in ('openocd', 'gcc-arm-embedded'):
        sys.exit(1)
    print(args[-1], '1.0')
elif command == 'brew' and args[0] == '--prefix':
    print('/mock/python')
elif command == 'id':
    print('testuser dialout plugdev' if args == ['-nG'] else 'testuser')
'''


@unittest.skipIf(os.geteuid() == 0, "Run as a normal user, like the installers")
class UninstallTests(unittest.TestCase):
    def setUp(self):
        self.temp = tempfile.TemporaryDirectory(prefix="hactar uninstall ")
        self.addCleanup(self.temp.cleanup)
        self.base = Path(self.temp.name)
        self.home = self.base / "home with 'quotes'"
        self.home.mkdir()
        self.sdk = self.home / 'esp-idf'
        self.sdk.mkdir()
        (self.sdk / '.git').mkdir()
        (self.sdk / 'local-changes').write_text('SDK contents\n')
        self.tools = self.home / '.espressif'
        (self.tools / 'tools').mkdir(parents=True)
        (self.tools / 'tools/gdb').write_text('debugger')
        self.cargo = self.home / '.cargo'
        self.cargo.mkdir()
        (self.cargo / 'unrelated').write_text('other Rust project cache')
        self.rustup = self.home / '.rustup'
        self.rustup.mkdir()
        (self.rustup / 'stable').write_text('stable Rust')
        (self.home / 'export-esp.sh').write_text('export LIBCLANG_PATH=/example\n')
        self.rc = self.home / '.bashrc'
        self.rc.write_text('# personal config\nexport KEEP_ME=yes\n')
        self.log = self.base / 'commands.jsonl'
        self.log.touch()
        self.bin = self.base / 'bin'
        self.bin.mkdir()
        mock = self.bin / 'mock'
        mock.write_text(MOCK)
        mock.chmod(0o755)
        for command in ('uname', 'git', 'rustup', 'cargo', 'espup', 'sudo',
                        'dpkg-query', 'brew', 'id', 'apt-get', 'xcode-select', 'arm-none-eabi-gdb'):
            (self.bin / command).symlink_to(mock)
        self.env = dict(os.environ, HOME=str(self.home), CARGO_HOME=str(self.cargo),
                        RUSTUP_HOME=str(self.rustup), IDF_TOOLS_PATH=str(self.tools),
                        PATH=f'{self.bin}:/usr/bin:/bin', MOCK_LOG=str(self.log),
                        NO_COLOR='1')
        # Generate exactly the same shell entries as the real installer.
        subprocess.run(
            ['bash', '-c', 'source "$1/common.sh"; esp_path="$HOME/esp-idf"; '
             'cargo_bin="$CARGO_HOME/bin"; esp_export="$HOME/export-esp.sh"; '
             'configure_shell "$HOME/.bashrc"', '_', str(QUICK_START)],
            env=self.env, check=True, capture_output=True,
        )

    def run_uninstall(self, *args, extra_env=None, expected=0, input_text=''):
        env = dict(self.env, **(extra_env or {}))
        result = subprocess.run(['bash', str(QUICK_START / 'uninstall.sh'), *args],
                                env=env, cwd=self.base, input=input_text,
                                capture_output=True, text=True)
        self.assertEqual(result.returncode, expected, result.stdout + result.stderr)
        return result

    def commands(self):
        return [json.loads(line) for line in self.log.read_text().splitlines()]

    def snapshot(self):
        return {str(path.relative_to(self.home)): path.read_bytes()
                for path in self.home.rglob('*') if path.is_file()}

    def test_default_cleanup_preserves_personal_shell_and_host_rust(self):
        self.run_uninstall('-y')
        self.assertFalse(self.sdk.exists())
        self.assertFalse(self.tools.exists())
        self.assertFalse((self.home / 'export-esp.sh').exists())
        self.assertTrue((self.cargo / 'unrelated').exists())
        self.assertTrue((self.rustup / 'stable').exists())
        self.assertEqual(self.rc.read_text().strip(), '# personal config\nexport KEEP_ME=yes')
        commands = self.commands()
        self.assertIn(['espup', 'uninstall'], commands)
        self.assertIn(['cargo', '+stable', 'uninstall', 'cargo-binutils'], commands)
        self.assertIn(['rustup', 'target', 'remove', '--toolchain', 'stable',
                       'thumbv6m-none-eabi'], commands)
        self.assertFalse(any(command[0] in ('sudo', 'brew') for command in commands))

    def test_full_dry_run_changes_no_files_or_toolchains(self):
        before = self.snapshot()
        result = self.run_uninstall('--all', '--dry-run')
        self.assertEqual(self.snapshot(), before)
        self.assertIn('Dry run complete', result.stdout)
        self.assertIn('apt-get remove', result.stdout)
        self.assertFalse(any(command[0] in ('sudo', 'espup') or
                             'uninstall' in command or 'remove' in command
                             for command in self.commands()))

    def test_all_removes_custom_rust_homes_and_installed_linux_packages(self):
        self.run_uninstall('--all', '--yes')
        self.assertFalse(self.cargo.exists())
        self.assertFalse(self.rustup.exists())
        commands = self.commands()
        self.assertIn(['rustup', 'self', 'uninstall', '-y'], commands)
        self.assertIn(['sudo', 'apt-get', 'remove', '-y', 'openocd', 'gdb-multiarch'], commands)
        self.assertIn(['sudo', 'gpasswd', '-d', 'testuser', 'dialout'], commands)

    def test_macos_package_cleanup(self):
        self.run_uninstall('--all', '--all-yes', extra_env={'MOCK_OS': 'Darwin'})
        self.assertIn(['brew', 'uninstall', 'openocd', 'gcc-arm-embedded'], self.commands())
        self.assertFalse(any(command[0] == 'sudo' for command in self.commands()))

    def test_custom_sdk_and_tools_paths_with_spaces_and_quotes(self):
        sdk = self.base / "custom sdk 'quoted'"
        tools = self.base / 'custom tools'
        self.sdk.rename(sdk)
        self.tools.rename(tools)
        self.rc.write_text('# personal config\nexport KEEP_ME=yes\n')
        subprocess.run(
            ['bash', '-c', 'source "$1/common.sh"; esp_path="$2"; '
             'cargo_bin="$CARGO_HOME/bin"; esp_export="$HOME/export-esp.sh"; '
             'configure_shell "$HOME/.bashrc"', '_', str(QUICK_START), str(sdk)],
            env=self.env, check=True, capture_output=True,
        )
        self.run_uninstall('--esp_idf_install_path', str(sdk), '--idf-tools-path', str(tools), '-y')
        self.assertFalse(sdk.exists())
        self.assertFalse(tools.exists())
        self.assertNotIn('idf-get', self.rc.read_text())

    def test_cancel_changes_nothing(self):
        before = self.snapshot()
        self.run_uninstall(input_text='n\n')
        self.assertEqual(self.snapshot(), before)

    def test_repeated_cleanup_succeeds(self):
        self.run_uninstall('-y')
        self.run_uninstall('-y', extra_env={'MOCK_TOOLCHAINS': ''})

    def test_absent_toolchains_skip_cargo_and_espup(self):
        self.run_uninstall('-y', extra_env={'MOCK_TOOLCHAINS': ''})
        self.assertFalse(any(command[0] in ('cargo', 'espup') for command in self.commands()))

    def test_protected_paths_rejected_before_modifying_shell(self):
        for path in ('/', '/usr', str(self.home), str(QUICK_START.parents[1]),
                     str(self.home / '.cargo/..')):
            with self.subTest(path=path):
                before = self.snapshot()
                self.run_uninstall('--esp_idf_install_path', path, '-y', expected=1)
                self.assertEqual(self.snapshot(), before)

    def test_wrong_repository_rejected(self):
        before = self.snapshot()
        self.run_uninstall('-y', extra_env={'MOCK_ORIGIN': 'https://example.com/other.git'}, expected=1)
        self.assertEqual(self.snapshot(), before)

    def test_unrecognized_tools_directory_rejected(self):
        unrelated = self.home / 'documents'
        unrelated.mkdir()
        self.run_uninstall('--idf-tools-path', str(unrelated), '-y', expected=1)
        self.assertTrue(self.sdk.exists())

    def test_symlinks_including_trailing_slash_rejected(self):
        alias = self.home / 'sdk-link'
        alias.symlink_to(self.sdk, target_is_directory=True)
        for path in (str(alias), str(alias) + '/'):
            self.run_uninstall('--esp_idf_install_path', path, '-y', expected=1)
            self.assertTrue(self.sdk.exists())

    def test_tool_failure_is_reported(self):
        self.run_uninstall('-y', extra_env={'FAIL_COMMAND': 'espup'}, expected=23)
        self.assertTrue(self.sdk.exists())

    def test_full_reset_install_uninstall_reinstall_on_both_platforms(self):
        for platform, system in (('ubuntu', 'Linux'), ('macos', 'Darwin')):
            with self.subTest(platform=platform):
                self.run_uninstall('--all', '-y', extra_env={'MOCK_OS': system})
                env = dict(self.env, MOCK_OS=system, SHELL='/bin/bash')
                installer = QUICK_START / f'{platform}_quick_start.sh'
                for attempt in range(2):
                    result = subprocess.run(['bash', str(installer), '-y'], env=env,
                                            cwd=self.base, capture_output=True, text=True)
                    self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
                    self.assertTrue(self.sdk.is_dir())
                    self.assertTrue((self.tools / 'tools').is_dir())
                    profile = self.home / ('.bashrc' if platform == 'ubuntu' else '.bash_profile')
                    self.assertEqual(profile.read_text().count('alias idf-get='), 1)
                    if attempt == 0:
                        self.run_uninstall('-y', extra_env={'MOCK_OS': system})
                        self.assertFalse(self.sdk.exists())
                        self.assertFalse(self.tools.exists())
                        self.assertNotIn('idf-get', profile.read_text())

    def test_help_and_bad_options(self):
        self.assertIn('--dry-run', self.run_uninstall('--help').stdout)
        for args in (('--esp_idf_install_path',), ('--idf-tools-path=',), ('--unknown',)):
            self.run_uninstall(*args, expected=1)


if __name__ == '__main__':
    unittest.main()
