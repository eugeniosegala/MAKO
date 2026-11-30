#!/usr/bin/env python3
"""Exercise the shared command in temporary native Steam trees, without Vulkan."""
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import tempfile
import unittest
from mako_remote_play.remote_play_launch import SDR_HELPER_RELATIVE_PATH, SDR_HELPER_MARKER

ROOT = Path(__file__).resolve().parent
ELF = b'\x7fELF\x02\x01' + b'\0' * 12 + b'\x3e\0' + b'test client'
SYSTEM_PYTHON = Path('/usr/bin/python3')
SYSTEM_PYTHON_SUPPORTED = subprocess.run(
    [SYSTEM_PYTHON, '-I', '-c', "import tomllib, hashlib; assert hasattr(hashlib, 'file_digest')"],
    capture_output=True, timeout=5).returncode == 0


class RemotePlayCommandTests(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory()
        self.addCleanup(temporary.cleanup)
        self.home = Path(temporary.name)
        self.client = self.home / '.local/share/Steam/ubuntu12_64/streaming_client'
        self.client.parent.mkdir(parents=True)
        self.client.write_bytes(ELF)
        self.client.chmod(0o750)
        self.launcher = self.home / '.local/bin/mako-launch'
        self.launcher.parent.mkdir(parents=True)
        self.launcher.write_text('#!/bin/sh\nexec "$@"\n')
        self.launcher.chmod(0o750)
        helper = self.launcher.parent.parent / SDR_HELPER_RELATIVE_PATH
        helper.parent.mkdir(parents=True)
        helper.write_bytes(Path(os.environ['MAKO_TEST_SDR_HELPER']).read_bytes() if os.environ.get('MAKO_TEST_SDR_HELPER')
                           else ELF[:16] + b'\x03\0\x3e\0' + SDR_HELPER_MARKER)
        self.config = self.home / '.config/mako-render/conf.toml'
        self.config.parent.mkdir(parents=True)
        self.config.write_text('version=2\n[[profile]]\nname="stream-quality"\n')
        self.environment = {'PATH': '/usr/bin:/bin', 'HOME': str(self.home)}

    def command(self, action, *, config=None, success=True):
        if action == 'install' and success and not SYSTEM_PYTHON_SUPPORTED:
            self.skipTest('Remote Play activation requires system Python 3.11 or newer')
        result = subprocess.run([str(ROOT / 'mako-remote-play'), action,
            '--launcher', str(self.launcher), '--config', str(config or self.config)],
            env=self.environment, capture_output=True, timeout=5)
        response = json.loads(result.stdout)
        self.assertEqual(success, response['success'], response)
        self.assertEqual(0 if success else 1, result.returncode, result.stderr.decode())
        return response

    def client_environment(self):
        result = subprocess.run(
            [self.client, '-I', '-c', 'import json, os; print(json.dumps(dict(os.environ)))'],
            env=self.environment, capture_output=True, timeout=5)
        self.assertEqual(0, result.returncode, result.stderr.decode())
        return json.loads(result.stdout)

    def test_disabled_status_and_refresh_never_install(self):
        self.assertFalse(self.command('status')['installed'])
        self.assertFalse(self.command('refresh')['installed'])
        self.assertEqual(ELF, self.client.read_bytes())

    @unittest.skipIf(SYSTEM_PYTHON_SUPPORTED, 'system Python supports Remote Play activation')
    def test_unsupported_system_python_preserves_original(self):
        response = self.command('install', success=False)
        self.assertIn('Python 3.11', response['error'])
        self.assertEqual(ELF, self.client.read_bytes())
        self.assertFalse(self.client.with_name('streaming_client.mako-original').exists())
        self.assertFalse((self.config.parent / 'native-remote-play.json').exists())

    def test_install_restore_keep_original(self):
        self.assertTrue(self.command('install')['installed'])
        state = self.config.parent / 'native-remote-play.json'
        saved = json.loads(state.read_text())
        self.assertEqual(3, saved['version'])
        self.assertEqual(str(self.launcher), saved['launcher_path'])
        self.assertNotIn('profile', saved)
        self.assertFalse(self.command('remove')['installed'])
        self.assertEqual(ELF, self.client.read_bytes())
        self.assertEqual(0o750, self.client.stat().st_mode & 0o7777)

    def test_standalone_shader_launch_and_custom_config_are_used(self):
        shutil.copyfile(SYSTEM_PYTHON, self.client)
        config = self.home / 'other config/conf.toml'
        config.parent.mkdir()
        config.write_text(self.config.read_text())
        settings = {'version': 1, 'profiles': {'stream-quality': {'external_vulkan_layer': 'vkbasalt'}}}
        (config.parent / 'profile-wrapper-settings.json').write_text(json.dumps(settings))
        self.command('install', config=config)
        values = self.client_environment()
        self.assertEqual(str(config), values['MAKO_CONFIG'])
        self.assertEqual('stream-quality', values['MAKO_PROFILE'])
        self.assertEqual('1', values['ENABLE_VKBASALT'])
        expected = config.parent / 'vkbasalt/current-profile.conf'
        self.assertEqual(str(expected), values['VKBASALT_CONFIG_FILE'])
        self.assertEqual('1', values['MAKO_FOLLOW_CURRENT_PROFILE'])
        self.assertEqual('1', values['MAKO_REMOTE_PLAY_SDR'])
        self.assertEqual(str(self.launcher.parent.parent / SDR_HELPER_RELATIVE_PATH), values['LD_PRELOAD'])
        self.assertEqual('effects = none\n', expected.read_text())
        self.assertNotIn('GALLIUM_DRIVER', values)
        # The stored path survives calls made by the other UI/default config.
        self.assertEqual(str(config), self.command('status')['configuration_path'])
        before = self.client.read_bytes()
        self.command('refresh')
        self.assertEqual(before, self.client.read_bytes())
        self.command('restore-before-uninstall')
        self.assertEqual(SYSTEM_PYTHON.read_bytes(), self.client.read_bytes())

    def test_refresh_moves_override_to_the_steamrt64_container_entry(self):
        shutil.copyfile(SYSTEM_PYTHON, self.client)
        config = self.home / 'other config/conf.toml'
        config.parent.mkdir()
        config.write_text(self.config.read_text())
        self.command('install', config=config)
        container = self.home / '.local/share/Steam/steamrt64/streaming_client'
        container.parent.mkdir()
        shutil.copyfile(SYSTEM_PYTHON, container)
        container.chmod(0o750)
        # Steam now launches steamrt64; the Qt app refreshes Remote Play when it starts.
        response = self.command('refresh')
        self.assertTrue(response['installed'])
        self.assertEqual(str(config), response['configuration_path'])
        self.assertEqual(SYSTEM_PYTHON.read_bytes(), self.client.read_bytes())
        self.assertTrue(container.read_bytes().startswith(b'#!/bin/sh\n'))
        # The host stands in for the container's /run/host view of itself.
        entry = container.with_name('host-loader-entry')
        entry.write_text(container.read_text().replace('/run/host', ''))
        result = subprocess.run(
            ['sh', str(entry), '-I', '-c', 'import json, os; print(json.dumps(dict(os.environ)))'],
            env=self.environment, capture_output=True, timeout=10)
        self.assertEqual(0, result.returncode, result.stderr.decode())
        values = json.loads(result.stdout)
        self.assertEqual(str(config), values['MAKO_CONFIG'])
        self.assertEqual('1', values['MAKO_REMOTE_PLAY_SDR'])
        self.command('remove')
        self.assertEqual(SYSTEM_PYTHON.read_bytes(), container.read_bytes())

    def test_refresh_reapplies_the_override_after_a_steam_update(self):
        shutil.copyfile(SYSTEM_PYTHON, self.client)
        self.command('install')
        # Steam's updater replaces the entry point with a newer client.
        updated = SYSTEM_PYTHON.read_bytes() + b'\0Steam update'
        self.client.unlink()
        self.client.write_bytes(updated)
        self.client.chmod(0o750)
        status = self.command('status')
        self.assertTrue(status['steam_updated'])
        self.assertFalse(status['installed'])
        # The Qt app refreshes Remote Play when it starts and from Refresh.
        self.assertTrue(self.command('refresh')['installed'])
        self.assertEqual(updated, self.client.with_name('streaming_client.mako-original').read_bytes())
        self.assertEqual('stream-quality', self.client_environment()['MAKO_PROFILE'])
        self.command('remove')
        self.assertEqual(updated, self.client.read_bytes())

    def test_conflicts_leave_client_untouched(self):
        backup = self.client.with_name('streaming_client.mako-original')
        backup.write_bytes(ELF)
        self.command('install', success=False)
        self.assertEqual(ELF, self.client.read_bytes())

    @unittest.skipUnless(os.environ.get('MAKO_TEST_SDR_CLIENT'), 'SDL ABI client supplied by native CTest')
    def test_sdr_creation_and_native_fallback_through_real_standalone_launcher(self):
        shutil.copyfile(os.environ['MAKO_TEST_SDR_CLIENT'], self.client)
        shutil.copyfile(ROOT / 'mako-launch', self.launcher)
        self.environment['LD_LIBRARY_PATH'] = os.environ['MAKO_TEST_SDL_FIXTURE_DIR']
        shutil.copyfile(os.environ['MAKO_TEST_SDR_NATIVE_HELPER'], self.launcher.parent.parent / SDR_HELPER_RELATIVE_PATH)
        if os.environ.get('ASAN_OPTIONS'):
            self.environment['ASAN_OPTIONS'] = os.environ['ASAN_OPTIONS']
        self.command('install')
        result = subprocess.run([str(self.client), 'forced'], env=self.environment, capture_output=True, timeout=5)
        self.assertEqual(0, result.returncode, result.stderr.decode())
        self.assertIn('result=sRGB', result.stderr.decode())
        (self.launcher.parent.parent / SDR_HELPER_RELATIVE_PATH).unlink()
        result = subprocess.run([str(self.client), 'native'], env=self.environment, capture_output=True, timeout=5)
        self.assertEqual(0, result.returncode, result.stderr.decode())
        self.assertIn('Remote Play passthrough', result.stderr.decode())
        self.assertNotIn('result=sRGB', result.stderr.decode())
        self.command('remove')

    def test_real_standalone_launcher_uses_current_shader_settings(self):
        shutil.copyfile(SYSTEM_PYTHON, self.client)
        shutil.copyfile(ROOT / 'mako-launch', self.launcher)
        # Native config overrides must not change the standalone owner's global
        # launcher.conf discovery. Its ALSA setting still applies; Zink does not.
        (self.config.parent / 'launcher.conf').write_text('version=1\nenable_zink=1\nforce_alsa_audio=1\n')
        configuration = self.home / 'alternate/conf.toml'
        configuration.parent.mkdir()
        configuration.write_text(self.config.read_text())
        self.config = configuration
        prefix = self.launcher.parent.parent
        for relative in ('share/mako-render/vulkan/vkbasalt.d/vkBasalt.json',
                         'share/mako-render/vulkan/vkbasalt.d/vkBasalt.x86.json',
                         'lib/vkbasalt/libvkbasalt.so', 'lib32/vkbasalt/libvkbasalt.so'):
            path = prefix / relative
            path.parent.mkdir(parents=True, exist_ok=True)
            path.touch()
        # Use the same profile identity calculation as both editors.
        shader = self.config.parent / 'vkbasalt' / ('profile-' + hashlib.sha256(b'stream-quality').hexdigest()[:12] + '.conf')
        shader.parent.mkdir()
        shader.write_text('effects=cas\n')
        self.command('install')
        for enabled in (False, True, False):
            settings = {'version': 1, 'profiles': {'stream-quality': {
                'external_vulkan_layer': 'vkbasalt' if enabled else ''}}}
            (self.config.parent / 'profile-wrapper-settings.json').write_text(json.dumps(settings))
            self.command('remove')
            self.command('install')
            values = self.client_environment()
            self.assertEqual('stream-quality', values['MAKO_PROFILE'])
            self.assertEqual(str(self.config), values['MAKO_CONFIG'])
            self.assertEqual(enabled, 'VK_LAYER_VKBASALT_post_processing' in values.get('VK_INSTANCE_LAYERS', ''))
            self.assertEqual('1', values['DISABLE_GAMESCOPE_WSI'])
            self.assertEqual('alsa', values['SDL_AUDIODRIVER'])
            self.assertNotIn('GALLIUM_DRIVER', values)
            if enabled:
                self.assertEqual(str(self.config.parent / 'vkbasalt/current-profile.conf'), values['VKBASALT_CONFIG_FILE'])
                self.assertEqual(shader.read_bytes(), Path(values['VKBASALT_CONFIG_FILE']).read_bytes())

        # Default uses the Qt/standalone global shader path even with an alternate TOML.
        for xdg in (None, self.home / 'custom-xdg'):
            with self.subTest(xdg=xdg):
                if xdg is None:
                    self.environment.pop('XDG_CONFIG_HOME', None)
                else:
                    self.environment['XDG_CONFIG_HOME'] = str(xdg)
                default_shader = (xdg or self.home / '.config') / 'vkBasalt/vkBasalt.conf'
                default_shader.parent.mkdir(parents=True, exist_ok=True)
                default_shader.write_text('effects=cas\n')
                self.config.write_text('version=2\ncurrent_profile="mako"\n[[profile]]\nname="mako"\n')
                (self.config.parent / 'profile-wrapper-settings.json').write_text(json.dumps(
                    {'version': 1, 'profiles': {'mako': {'external_vulkan_layer': 'vkbasalt'}}}))
                self.command('remove')
                self.command('install')
                values = self.client_environment()
                self.assertEqual('mako', values['MAKO_PROFILE'])
                self.assertEqual(str(self.config.parent / 'vkbasalt/current-profile.conf'), values['VKBASALT_CONFIG_FILE'])
                self.assertEqual(default_shader.read_bytes(), Path(values['VKBASALT_CONFIG_FILE']).read_bytes())



if __name__ == '__main__':
    unittest.main()
