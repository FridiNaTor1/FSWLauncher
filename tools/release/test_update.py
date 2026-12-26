#!/usr/bin/env python3
"""The launcher's update check and in-place update against a local fake release (launcher/core/update.h).

  tools/release/test_update.py LAUNCHER [--appimage OLD.AppImage NEW.AppImage] [--shots DIR]
      Linux, with the fsw-launcher LAUNCHER of a build: a fake AppImage installation (a script set as $APPIMAGE that
      runs a copy of LAUNCHER beside an fsw-package.ini of kind linux-appimage) is updated from a local HTTP server
      that answers like GitHub's API: the check, an update with a relaunch, a damaged download (SHA-256), a download
      cut off midway, an offline check (the start's check says nothing), the curl program instead of libcurl. The
      player's files (settings, the game install, a file beside the AppImage) are checked to stay as they were.
      --appimage: the same with two real AppImages (tools/release/package_linux.py), run as extract-and-run.
      --shots: the launcher window (hidden) after the start's check: with a newer release (the dialog) and offline.

  tools/release/test_update.py wine WINE64 PORTABLE.zip
      The Windows portable package under Wine (a private prefix in a temporary folder): the zip is unpacked as the
      installed old version, a changed copy is served as release 0.9.0, and fsw-launcher.exe --update --restart must
      replace the folder's files through the helper (fsw-launcher.exe --apply-update in .update/helper), keep the
      player's own file in the folder and start the launcher again. A damaged download is refused first.

  tools/release/test_update.py serve DIR --version X.Y.Z [--port N] [--wrong-hash] [--cut] [--rate KB/s]
      Serves the packages in DIR as the latest release at http://127.0.0.1:N/releases/latest, for testing real
      packages by hand (Windows too): FSW_UPDATE_URL=<that URL> fsw-launcher --update --restart.

Everything runs with a private HOME and XDG folders in a temporary folder; nothing else is touched.
"""
import argparse
import hashlib
import http.server
import json
import os
import pathlib
import shutil
import socket
import socketserver
import stat
import subprocess
import sys
import tempfile
import threading
import time

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
import release_manifest  # noqa: E402

NOTES = '### New\n\n- A test release\n'


class Release:
    """A folder of packages served as GitHub's latest release."""

    def __init__(self, folder, version, date='2026-12-20T12:00:00Z'):
        self.folder, self.version, self.date = pathlib.Path(folder), version, date
        self.wrong_hash = False
        self.cut = False
        self.rate = 0  # KB/s, 0: as fast as it goes
        self.port = 0

    def manifest(self):
        packages = {}
        for key, name in release_manifest.PACKAGES.items():
            file = self.folder / name
            if file.is_file():
                digest = hashlib.sha256(file.read_bytes()).hexdigest()
                if self.wrong_hash:
                    digest = digest[::-1]
                packages[key] = {'file': name, 'size': file.stat().st_size, 'sha256': digest}
        return {'format': 1, 'version': self.version, 'tag': 'v' + self.version, 'commit': 'abcdef12', 'date': self.date,
                'notes': NOTES, 'packages': packages,
                'updater': {k: v for k, v in release_manifest.UPDATER.items() if v in packages}}

    def api(self, base):
        files = [p['file'] for p in self.manifest()['packages'].values()]
        return {'tag_name': 'v' + self.version, 'name': 'FSW Launcher ' + self.version, 'body': NOTES + '\n## Downloads\n',
                'html_url': base + '/page', 'published_at': self.date,
                'assets': [{'name': release_manifest.MANIFEST, 'browser_download_url': base + '/files/' + release_manifest.MANIFEST}] +
                          [{'name': f, 'browser_download_url': base + ('/cut/' if self.cut else '/files/') + f} for f in files]}


def serve(release):
    class Handler(http.server.BaseHTTPRequestHandler):
        def log_message(self, *args):
            pass

        def do_GET(self):
            # (the client's own name for this machine: an Android emulator's is 10.0.2.2)
            base = 'http://' + (self.headers.get('Host') or f'127.0.0.1:{self.server.server_address[1]}')
            if self.path == '/releases/latest':
                body = json.dumps(release.api(base)).encode()
            elif self.path == '/files/' + release_manifest.MANIFEST:
                body = json.dumps(release.manifest()).encode()
            elif self.path.startswith('/files/') or self.path.startswith('/cut/'):
                file = release.folder / self.path.split('/', 2)[2]
                if '/' in self.path.split('/', 2)[2] or not file.is_file():
                    self.send_error(404)
                    return
                body = file.read_bytes()
                if self.path.startswith('/cut/'):
                    self.send_response(200)
                    self.send_header('Content-Length', str(len(body)))
                    self.end_headers()
                    self.wfile.write(body[:len(body) // 2])
                    self.wfile.flush()
                    self.close_connection = True
                    return
            else:
                self.send_error(404)
                return
            self.send_response(200)
            self.send_header('Content-Length', str(len(body)))
            self.end_headers()
            step = release.rate * 1024 // 10 or len(body)
            for at in range(0, len(body), step):
                self.wfile.write(body[at:at + step])
                if release.rate:
                    time.sleep(0.1)

    socketserver.ThreadingTCPServer.allow_reuse_address = True  # (the same --port again right away)
    server = socketserver.ThreadingTCPServer(('127.0.0.1', release.port), Handler)
    server.daemon_threads = True
    threading.Thread(target=server.serve_forever, daemon=True).start()
    return server


def free_port():
    with socket.socket() as s:
        s.bind(('127.0.0.1', 0))
        return s.getsockname()[1]


def private_env(root):
    env = {k: v for k, v in os.environ.items() if not k.startswith('XDG_') and k not in
           ('APPIMAGE', 'APPDIR', 'OWD', 'ARGV0', 'DISPLAY', 'WAYLAND_DISPLAY', 'FSW_UPDATE_URL', 'FSW_UPDATE_TEST_VERSION')}
    env.update(HOME=str(root / 'home'), XDG_CONFIG_HOME=str(root / 'config'), XDG_DATA_HOME=str(root / 'share'),
               XDG_STATE_HOME=str(root / 'state'), XDG_CACHE_HOME=str(root / 'cache'), XDG_RUNTIME_DIR=str(root / 'run'),
               SDL_AUDIODRIVER='dummy', FSW_UPDATE_TEST_STARTED=str(root / 'started.log'), APPIMAGE_EXTRACT_AND_RUN='1')
    for key in ('HOME', 'XDG_CONFIG_HOME', 'XDG_DATA_HOME', 'XDG_STATE_HOME', 'XDG_CACHE_HOME', 'XDG_RUNTIME_DIR'):
        pathlib.Path(env[key]).mkdir(parents=True, exist_ok=True, mode=0o700)
    return env


def digest_tree(folder):
    out = {}
    for p in sorted(pathlib.Path(folder).rglob('*')):
        if p.is_file():
            out[str(p.relative_to(folder))] = hashlib.sha256(p.read_bytes()).hexdigest()
    return out


def player_files(root):
    """The player's settings, a game install and a file beside the AppImage: an update must leave them alone."""
    (root / 'config/FSWLauncher').mkdir(parents=True, exist_ok=True)
    (root / 'config/FSWLauncher/launcher.ini').write_text('[launcher]\nlanguage = GER\n[updates]\ncheck = 1\n')
    (root / 'config/FSWLauncher/fsw.ini').write_text('[game]\nlanguage = ENG\n')
    (root / 'share/FSWLauncher/games/fsw').mkdir(parents=True, exist_ok=True)
    (root / 'share/FSWLauncher/games/fsw/fsw_install.ini').write_text('marker\n')
    (root / 'share/FSWLauncher/saves').mkdir(parents=True, exist_ok=True)
    (root / 'share/FSWLauncher/saves/profile0.sav').write_bytes(os.urandom(4096))
    (root / 'apps/my-notes.txt').write_text('mine\n')
    return {name: digest_tree(root / name) for name in ('config', 'share')} | {'notes': (root / 'apps/my-notes.txt').read_text()}


def check_player_files(root, before):
    after = {name: digest_tree(root / name) for name in ('config', 'share')} | {'notes': (root / 'apps/my-notes.txt').read_text()}
    # (the launcher may add its own update-result.ini; nothing that was there changes)
    for name in ('config', 'share'):
        for path, digest in before[name].items():
            assert after[name].get(path) == digest, f'{name}/{path} changed'
    assert after['notes'] == before['notes'], 'the file beside the AppImage changed'


class Failure(Exception):
    pass


def expect(condition, what):
    if not condition:
        raise Failure(what)
    print('  ok:', what)


def run(args, env, timeout=120):
    return subprocess.run(args, env=env, capture_output=True, text=True, timeout=timeout)


def wait_for(path, text, seconds=30):
    end = time.time() + seconds
    while time.time() < end:
        if path.is_file() and text in path.read_text():
            return True
        time.sleep(0.1)
    return False


def fake_appimage(launcher, folder, version):
    """A stand-in AppImage: a script that runs a copy of the launcher beside a linux-appimage fsw-package.ini, as the
    AppImage runtime would (APPIMAGE = the file itself). Its pretended version is in the script."""
    appdir = folder / ('appdir-' + version)
    (appdir / 'usr/bin').mkdir(parents=True, exist_ok=True)
    shutil.copy2(launcher, appdir / 'usr/bin/fsw-launcher')
    (appdir / 'usr/bin/fsw-package.ini').write_text(f'[package]\nkind = linux-appimage\nversion = {version}\n')
    return ('#!/bin/sh\n'
            f'# FSW launcher test AppImage {version}\n'
            f'APPIMAGE="$0" FSW_UPDATE_TEST_VERSION={version} exec "{appdir}/usr/bin/fsw-launcher" "$@"\n')


def linux_tests(launcher, appimages, shots):
    work = pathlib.Path(tempfile.mkdtemp(prefix='fsw-update-test-'))
    try:
        env = private_env(work)
        (work / 'apps').mkdir()
        before = player_files(work)
        feed = work / 'feed'
        feed.mkdir()
        target = work / 'apps/FSW Launcher.AppImage'
        if appimages:
            old, new = appimages
            shutil.copy2(old, target)
            shutil.copy2(new, feed / release_manifest.PACKAGES['linux-appimage'])
            old_version, new_version = '0.0.1', '0.9.0'
            env['FSW_UPDATE_TEST_VERSION'] = old_version  # (the real old AppImage pretends to be older)
        else:
            old_version, new_version = '0.1.0', '0.9.0'
            target.write_text(fake_appimage(launcher, work, old_version))
            (feed / release_manifest.PACKAGES['linux-appimage']).write_text(fake_appimage(launcher, work, new_version))
        target.chmod(0o755)
        old_bytes = target.read_bytes()
        release = Release(feed, new_version)
        release.port = free_port()
        server = serve(release)
        env['FSW_UPDATE_URL'] = f'http://127.0.0.1:{release.port}/releases/latest'
        started = work / 'started.log'
        cmd = [str(target)]

        print('check')
        r = run(cmd + ['--check-update'], env)
        expect(r.returncode == 0 and f'latest release {new_version}' in r.stdout and 'newer than this version' in r.stdout,
               'the check finds the newer release')
        expect('package for this linux-appimage: FSWLauncher-Linux-x86_64.AppImage' in r.stdout, 'and the AppImage package for it')

        print('damaged download')
        release.wrong_hash = True
        r = run(cmd + ['--update'], env)
        release.wrong_hash = False
        expect(r.returncode == 1 and 'SHA-256 does not match' in r.stdout, 'a download with the wrong SHA-256 is refused')
        expect(target.read_bytes() == old_bytes, 'the old AppImage is untouched')
        expect(not (work / 'apps/.fsw-launcher-update').exists(), 'the download is removed')

        print('interrupted download')
        release.cut = True
        r = run(cmd + ['--update'], env)
        release.cut = False
        expect(r.returncode == 1 and ('interrupted' in r.stdout or 'incomplete' in r.stdout), 'a cut download is refused: ' + r.stdout.strip().splitlines()[-1])
        expect(target.read_bytes() == old_bytes, 'the old AppImage is untouched')

        print('offline')
        offline = dict(env, FSW_UPDATE_URL=f'http://127.0.0.1:{free_port()}/releases/latest')
        r = run(cmd + ['--check-update'], offline)
        expect(r.returncode == 4 and 'Cannot reach the update server' in r.stdout, 'no server: the check says why (exit 4)')

        if shots:
            shots.mkdir(parents=True, exist_ok=True)
            display = dict(env, WAYLAND_DISPLAY='/run/user/1000/wayland-0')
            for name, e in (('update-start-newer', display), ('update-start-offline', dict(display, FSW_UPDATE_URL=offline['FSW_UPDATE_URL']))):
                r = run(cmd + ['--screenshot', str(shots / (name + '.png')), '--size', '1280x720', '--page', 'settings-updates'], e)
                expect(r.returncode == 0, f'{name}.png written')
            print('  (look at them: the dialog with the new version; offline: no dialog, no message)')

        print('curl program instead of libcurl')
        r = run(cmd + ['--check-update'], dict(env, FSW_HTTP_NO_LIBCURL='1'))
        expect(r.returncode == 0 and f'latest release {new_version}' in r.stdout, 'the check works with the curl program')

        print('update and relaunch')
        started.unlink(missing_ok=True)
        r = run(cmd + ['--update', '--restart'], env)
        expect(r.returncode == 0 and f'updated to {new_version}' in r.stdout, 'the update is installed: ' + r.stdout.strip().splitlines()[-1])
        expect(target.read_bytes() == (feed / release_manifest.PACKAGES['linux-appimage']).read_bytes(), 'the AppImage is the new one')
        expect(os.access(target, os.X_OK), 'and executable')
        if appimages:  # (the same build twice: the new one started again is a second start line)
            end = time.time() + 60
            while time.time() < end and not (started.is_file() and started.read_text().count('started') >= 2):
                time.sleep(0.2)
            expect(started.is_file() and started.read_text().count('started') >= 2, 'the AppImage started again (relaunch)')
        else:
            expect(wait_for(started, f'started {new_version}'), 'the new version started again (relaunch)')
        r = run(cmd + ['--check-update'], dict(env, FSW_UPDATE_TEST_VERSION=new_version))
        expect('this version is up to date' in r.stdout, 'the new version finds nothing newer')
        check_player_files(work, before)
        print('  ok: settings, saves, the game install and the file beside the AppImage are unchanged')
        server.shutdown()
        print('all update tests passed')
        return 0
    except Failure as e:
        print('FAILED:', e)
        return 1
    finally:
        time.sleep(1)  # (the relaunched launcher exits on its own: no display)
        shutil.rmtree(work, ignore_errors=True)


def wine_tests(wine, package):
    import zipfile
    work = pathlib.Path(tempfile.mkdtemp(prefix='fsw-update-wine-'))
    env = private_env(work)
    env.update(WINEPREFIX=str(work / 'prefix'), WINEDEBUG='-all', WINEDLLOVERRIDES='mscoree,mshtml=',
               FSW_UPDATE_TEST_STARTED='Z:' + str(work / 'started.log').replace('/', '\\'))
    wineserver = pathlib.Path(wine).with_name('wineserver')
    try:
        folder = work / 'apps'
        with zipfile.ZipFile(package) as z:
            z.extractall(folder)
        top = folder / 'FSWLauncher-Windows-x64'
        (top / 'my-notes.txt').write_text('mine\n')
        feed = work / 'feed'
        feed.mkdir()
        new_name = release_manifest.PACKAGES['windows-portable']
        with zipfile.ZipFile(package) as old, zipfile.ZipFile(feed / new_name, 'w', zipfile.ZIP_DEFLATED) as new:
            for item in old.infolist():
                data = old.read(item)
                if item.filename.endswith('/CHANGELOG.md'):
                    data += b'\n## 0.9.0 (test)\n'
                new.writestr(item, data)
            new.writestr('FSWLauncher-Windows-x64/docs/added-in-0.9.0.txt', 'new\n')
        release = Release(feed, '0.9.0')
        release.port = free_port()
        server = serve(release)
        env['FSW_UPDATE_URL'] = f'http://127.0.0.1:{release.port}/releases/latest'
        before = digest_tree(top)

        def launcher(*args, timeout=300):
            return subprocess.run([str(wine), 'fsw-launcher.exe', *args], cwd=top, env=env, capture_output=True, text=True, timeout=timeout)

        print('check')
        r = launcher('--check-update')
        expect(r.returncode == 0 and 'latest release 0.9.0' in r.stdout and 'windows-portable: ' + new_name in r.stdout,
               'the check finds 0.9.0 and the portable package')
        print('damaged download')
        release.wrong_hash = True
        r = launcher('--update')
        release.wrong_hash = False
        expect(r.returncode == 1 and 'SHA-256 does not match' in r.stdout, 'a download with the wrong SHA-256 is refused')
        expect(digest_tree(top) == before, 'the folder is untouched')
        print('update and relaunch')
        r = launcher('--update', '--restart')
        expect(r.returncode == 0, 'the update is downloaded and the helper started: ' + (r.stdout.strip().splitlines() or [''])[-1])
        end = time.time() + 120
        while time.time() < end and not (top / 'docs/added-in-0.9.0.txt').is_file():
            time.sleep(0.5)
        log = work / 'started.log'
        while time.time() < end and not (log.is_file() and log.read_text().count('started') >= 2):
            time.sleep(0.5)
        expect(log.is_file() and log.read_text().count('started') >= 2, 'the launcher started again after the swap')
        after = digest_tree(top)
        expect(after.get('docs/added-in-0.9.0.txt') and after['CHANGELOG.md'] != before['CHANGELOG.md'], 'the folder has the new files')
        expect(after['fsw-launcher.exe'] == before['fsw-launcher.exe'] and after.get('my-notes.txt') == before['my-notes.txt'],
               'unchanged files are the same, the player\'s own file is kept')
        result = list((work / 'prefix').rglob('update-result.ini'))  # (unless the started launcher read it already)
        if result:
            expect('ok = 1' in result[0].read_text(), 'the helper wrote a good result for the next start')
        server.shutdown()
        print('all Windows update tests passed')
        return 0
    except Failure as e:
        print('FAILED:', e)
        return 1
    finally:
        subprocess.run([str(wineserver), '-k'], env=env, capture_output=True, timeout=60)
        shutil.rmtree(work, ignore_errors=True)


def main():
    if len(sys.argv) > 1 and sys.argv[1] == 'wine':
        return wine_tests(pathlib.Path(sys.argv[2]).resolve(), pathlib.Path(sys.argv[3]).resolve())
    if len(sys.argv) > 1 and sys.argv[1] == 'serve':
        ap = argparse.ArgumentParser()
        ap.add_argument('command')
        ap.add_argument('dir', type=pathlib.Path)
        ap.add_argument('--version', required=True)
        ap.add_argument('--port', type=int, default=8765)
        ap.add_argument('--wrong-hash', action='store_true')
        ap.add_argument('--cut', action='store_true')
        ap.add_argument('--rate', type=int, default=0, help='KB/s, for a look at the download')
        a = ap.parse_args()
        release = Release(a.dir, a.version)
        release.port, release.wrong_hash, release.cut, release.rate = a.port, a.wrong_hash, a.cut, a.rate
        serve(release)
        print(f'FSW_UPDATE_URL=http://127.0.0.1:{a.port}/releases/latest  (Ctrl+C stops)', flush=True)
        try:
            while True:
                time.sleep(3600)
        except KeyboardInterrupt:
            return 0
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument('launcher', type=pathlib.Path)
    ap.add_argument('--appimage', nargs=2, type=pathlib.Path, metavar=('OLD', 'NEW'))
    ap.add_argument('--shots', type=pathlib.Path)
    a = ap.parse_args()
    return linux_tests(a.launcher.resolve(), a.appimage, a.shots.resolve() if a.shots else None)


if __name__ == '__main__':
    sys.exit(main())
