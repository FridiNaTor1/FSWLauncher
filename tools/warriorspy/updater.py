#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""WarriorSpy self-update from the project's GitHub releases (warriorspy-update.timer runs this as root every ten
minutes; DEPLOY.md, Self-update).

  updater.py [CONFIG] [--now] [--check-only]
      CONFIG        /etc/warriorspy/server.ini (its [update] section; every key has a default)
      --now         install a newer release at once, without the restart countdown (by hand)
      --check-only  read the release feed and publish the newest version, install nothing

Each run, at most every `interval` minutes, reads the release feed (the GitHub API's release list), writes the
newest game release to `latest_file` (the server's "a newer version is available" notice, versions.py) and picks
the newest release with a server archive (warriorspy-server-VERSION.tar.gz, .sha256, .sig; release.py). When that
is newer than the installed release (current/VERSION; a hand install from a source tree has none and counts as
older than any release) it

1. downloads the three files and refuses the release unless the SHA-256 matches AND the Ed25519 signature over
   its name, version and SHA-256 verifies with a key in release_key.py (the installed release's own copy), then
   unpacks it (plain files in one folder only) and checks its VERSION;
2. when anyone is online (the server's status file, `status_file`, rewritten every 15 s: signed-in players, Peer
   users, rooms or relays) announces the restart: `restart_file` ({"at": Unix time, "version"}) makes the server
   tell every game that asks for the news "Server will restart in N minutes" (a red line under the news ticker,
   in the game's language), `restart_minutes` ahead (15). At zero it waits up to `grace_minutes` (5) more while a
   mission is still running (status: missions, relays), then restarts whatever runs. Nobody online: no countdown;
3. backs up the account database (SQLite backup, three kept in state_dir/backups) and runs the release's
   install.sh: a new folder under /opt/warriorspy/releases, the switch, the restart and the health check, back to
   the previous release by itself when that fails. The config gets only the sections a release adds; the
   database and the account key stay where they are. The announcement is removed.

A release that failed its health check is not tried again (a newer one is). `self_update=0` in [update] stops
installing (the feed is still read for the notice); `check=0` stops both."""
import argparse
import configparser
import fcntl
import hashlib
import io
import json
import os
from pathlib import Path
import re
import shutil
import sqlite3
import subprocess
import sys
import tarfile
import tempfile
import time
import urllib.request

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import ed25519  # noqa: E402
import release_key  # noqa: E402
import versions  # noqa: E402

DEFAULTS = {
    'self_update': '1',
    'check': '1',
    'feed': 'https://api.github.com/repos/FridiNaTor1/FSWLauncher/releases?per_page=30',
    'interval': '60',                # minutes between feed reads
    'restart_minutes': '15',         # the announced countdown before a restart while players are online
    'grace_minutes': '5',            # after the countdown: the longest wait for running missions to end
    'status_file': '/var/lib/warriorspy/status.json',
    'latest_file': '/var/lib/warriorspy/latest.json',
    'restart_file': '/var/lib/warriorspy/restart.json',
    'state_dir': '/var/lib/warriorspy-update',
    'prefix': '/opt/warriorspy',
    'status_age': '120',             # seconds after which the status file counts as stale (server not running)
}
MAX_ARCHIVE = 32 << 20
ASSET = re.compile(r'warriorspy-server-([0-9A-Za-z.+-]{1,32})\.tar\.gz')
USER_AGENT = 'WarriorSpy-updater'


def say(message):
    print(message, flush=True)


def statement(name, version, sha256_hex):
    return f'WarriorSpy server release\n{name}\n{version}\n{sha256_hex}\n'.encode('ascii')


def verify(name, version, data, sha_text, sig_text, keys=None):
    """None when `data` is release `name` / `version` with a matching .sha256 and a valid signature, else why not."""
    keys = release_key.PUBLIC_KEYS if keys is None else keys
    digest = hashlib.sha256(data).hexdigest()
    listed = sha_text.split()
    if not listed or listed[0].lower() != digest:
        return 'checksum mismatch'
    if not keys:
        return 'no release key installed (release_key.py)'
    try:
        signature = bytes.fromhex(sig_text.strip())
    except ValueError:
        return 'bad signature'
    message = statement(name, version, digest)
    for key in keys:
        if ed25519.verify(bytes.fromhex(key), message, signature):
            return None
    return 'bad signature'


def fetch(url, limit, timeout=60):
    request = urllib.request.Request(url, headers={'User-Agent': USER_AGENT, 'Accept': 'application/vnd.github+json'})
    with urllib.request.urlopen(request, timeout=timeout) as reply:
        data = reply.read(limit + 1)
    if len(data) > limit:
        raise ValueError(f'{url}: larger than {limit} bytes')
    return data


def read_feed(url):
    """(newest game release version or None, newest server release {version, tag, urls} or None)."""
    releases = json.loads(fetch(url, 4 << 20))
    if isinstance(releases, dict):  # .../releases/latest
        releases = [releases]
    newest, server = None, None
    for entry in releases:
        if not isinstance(entry, dict) or entry.get('draft') or entry.get('prerelease'):
            continue
        version = versions.parse(str(entry.get('tag_name', '')))
        if version is None:
            continue
        if newest is None or version > newest:
            newest = version
        assets = {a.get('name'): a.get('browser_download_url') for a in entry.get('assets', []) if isinstance(a, dict)}
        for name, link in assets.items():
            found = ASSET.fullmatch(name or '')
            if not found or versions.parse(found.group(1)) != version:
                continue
            sha, sig = assets.get(name + '.sha256'), assets.get(name + '.sig')
            if link and sha and sig and (server is None or version > server['parsed']):
                server = {'parsed': version, 'version': found.group(1), 'name': name, 'tag': entry.get('tag_name'),
                          'url': link, 'sha256': sha, 'sig': sig}
    return newest, server


def installed_version(prefix):
    """The current release's version (its VERSION file), or None for a release without one."""
    try:
        return versions.parse(json.loads((Path(prefix) / 'current' / 'VERSION').read_text())['version'])
    except (OSError, ValueError, KeyError, TypeError):
        return None


def busy(path, max_age):
    """Why the server counts as in use (text), or '' when nobody is online or it is not running."""
    try:
        state = json.loads(Path(path).read_text())
        if time.time() - float(state.get('time', 0)) > max_age:
            return ''
        players = {k: int(state.get(k, 0)) for k in ('signed_in', 'online', 'rooms', 'relays')}
    except (OSError, ValueError, TypeError, AttributeError):
        return ''
    if any(players.values()):
        return ', '.join(f'{v} {k.replace("_", " ")}' for k, v in players.items() if v)
    return ''


def in_mission(path, max_age):
    """Missions running on the server (signed-in players in a mission, relayed sessions); 0 when unknown."""
    try:
        state = json.loads(Path(path).read_text())
        if time.time() - float(state.get('time', 0)) > max_age:
            return 0
        return int(state.get('missions', 0)) + int(state.get('relays', 0))
    except (OSError, ValueError, TypeError, AttributeError):
        return 0


def announce(path, at, version):
    """The restart the server announces to the games (versions.Restart reads it); None removes it."""
    if not path:
        return
    path = Path(path)
    if at is None:
        try:
            path.unlink()
        except OSError:
            pass
        return
    temporary = path.with_name(path.name + '.tmp')
    temporary.write_text(json.dumps({'at': int(at), 'version': version}))
    os.chmod(temporary, 0o644)
    os.replace(temporary, path)


def safe_extract(data, into, top):
    """Unpack the archive's single folder `top` into `into` (regular files and folders only)."""
    with tarfile.open(fileobj=io.BytesIO(data), mode='r:gz') as tar:
        members = tar.getmembers()
        for member in members:
            name = member.name
            parts = Path(name).parts
            if name.startswith('/') or '..' in parts or not parts or parts[0] != top:
                raise ValueError(f'unsafe archive path {name!r}')
            if not (member.isfile() or member.isdir()):
                raise ValueError(f'unsupported archive member {name!r}')
        for member in members:
            target = into / member.name
            if member.isdir():
                target.mkdir(parents=True, exist_ok=True)
                continue
            target.parent.mkdir(parents=True, exist_ok=True)
            with tar.extractfile(member) as source, open(target, 'wb') as out:
                shutil.copyfileobj(source, out)
            os.chmod(target, 0o755 if member.mode & 0o100 else 0o644)
    return into / top


def backup_database(config, backups, label):
    database = config.get('server', 'database', fallback='')
    if not database:
        return None
    path = Path(database)
    if not path.is_absolute():
        path = Path(os.environ.get('WARRIORSPY_DATA', '/var/lib/warriorspy')) / path
    if not path.exists():
        return None
    backups.mkdir(parents=True, exist_ok=True, mode=0o700)
    copy = backups / f'accounts-{label}-{time.strftime("%Y%m%d-%H%M%S")}.sqlite3'
    source = sqlite3.connect(f'file:{path}?mode=ro', uri=True)
    target = sqlite3.connect(copy)
    try:
        with target:
            source.backup(target)
    finally:
        source.close()
        target.close()
    os.chmod(copy, 0o600)
    for old in sorted(backups.glob('accounts-*.sqlite3'))[:-3]:
        old.unlink()
    return copy


def countdown(section, version, now, clock, sleep):
    """Announce the restart and wait for it while anyone is online; then up to grace_minutes for running missions."""
    status, age = section['status_file'], float(section['status_age'])
    reason = '' if now else busy(status, age)
    if not reason:
        return
    at = clock() + 60 * float(section['restart_minutes'])
    announce(section['restart_file'], at, version)
    say(f'restart for {version} announced in {float(section["restart_minutes"]):g} minutes ({reason})')
    while clock() < at:
        sleep(min(10.0, max(at - clock(), 0.0)))
    grace = at + 60 * float(section['grace_minutes'])
    while clock() < grace and in_mission(status, age):
        sleep(min(10.0, max(grace - clock(), 0.0)))
    missions = in_mission(status, age)
    say(f'restarting with {missions} missions still running' if missions else 'restarting')


class State:
    def __init__(self, path):
        self.path = path
        try:
            self.data = json.loads(path.read_text())
        except (OSError, ValueError):
            self.data = {}

    def save(self):
        temporary = self.path.with_name(self.path.name + '.tmp')
        temporary.write_text(json.dumps(self.data, indent=1))
        os.replace(temporary, self.path)


def publish_latest(path, newest, tag):
    """The newest game release for the server's notice (readable by the service's own user)."""
    if not path:
        return
    path = Path(path)
    data = json.dumps({'latest': versions.text(newest), 'tag': tag, 'checked': int(time.time())})
    try:
        if path.read_text() == data:
            return
    except OSError:
        pass
    temporary = path.with_name(path.name + '.tmp')
    temporary.write_text(data)
    os.chmod(temporary, 0o644)
    os.replace(temporary, path)


def run(config, now=False, check_only=False, clock=time.time, sleep=time.sleep):
    """One updater pass; the exit status."""
    section = dict(DEFAULTS)
    if config.has_section('update'):
        section.update(config['update'])
    if section['check'] != '1':
        say('release check is off ([update] check=0)')
        return 0
    state_dir = Path(section['state_dir'])
    state_dir.mkdir(parents=True, exist_ok=True, mode=0o700)
    with open(state_dir / 'lock', 'w') as lock:
        try:
            fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
        except OSError:
            say('another update run is in progress')
            return 0
        try:
            return locked_run(section, config, state_dir, now, check_only, clock, sleep)
        finally:
            announce(section['restart_file'], None, '')  # never leave an announcement behind


def locked_run(section, config, state_dir, now, check_only, clock, sleep):
    state = State(state_dir / 'state.json')
    stamp = clock()
    feed = state.data.get('feed')
    if now or check_only or not feed or stamp - state.data.get('checked', 0) >= 60 * float(section['interval']):
        try:
            newest, server = read_feed(section['feed'])
        except (OSError, ValueError) as error:
            say(f'release feed unavailable: {error}')
            return 1
        feed = {'newest': versions.text(newest) if newest else '', 'server': server and {
            k: v for k, v in server.items() if k != 'parsed'}}
        state.data.update(checked=stamp, feed=feed)
        state.save()
        if newest:
            publish_latest(section['latest_file'], newest, '')
    server = feed.get('server')
    if check_only:
        say(f'newest release {feed.get("newest") or "unknown"}, server release '
            f'{server["version"] if server else "none"}')
        return 0
    if section['self_update'] != '1':
        return 0
    if not server:
        return 0
    candidate = versions.parse(server['version'])
    current = installed_version(section['prefix'])
    if current is not None and candidate <= current:
        return 0
    if server['version'] in state.data.get('failed', {}):
        return 0
    refused = state.data.get('refused', {}).get(server['version'])
    if refused and not now and stamp - refused.get('time', 0) < 60 * float(section['interval']):
        return 0  # tried again with the next feed read (a damaged download may have been the cause)
    shown = versions.text(current) if current else 'a release without a version'
    say(f'updating {shown} -> {server["version"]}')
    try:
        data = fetch(server['url'], MAX_ARCHIVE, 300)
        sha = fetch(server['sha256'], 4096).decode('ascii')
        sig = fetch(server['sig'], 4096).decode('ascii')
    except (OSError, ValueError, UnicodeError) as error:
        say(f'download of {server["name"]} failed: {error}')
        return 1
    problem = verify(server['name'], server['version'], data, sha, sig)
    if problem:
        say(f'REFUSED {server["name"]}: {problem}')
        state.data.setdefault('refused', {})[server['version']] = {'why': problem, 'time': stamp}
        state.save()
        return 1
    with tempfile.TemporaryDirectory(dir=state_dir) as work:
        try:
            folder = safe_extract(data, Path(work), f'warriorspy-server-{server["version"]}')
            manifest = json.loads((folder / 'VERSION').read_text())
            if manifest.get('version') != server['version']:
                raise ValueError(f'VERSION says {manifest.get("version")!r}')
        except (OSError, ValueError, KeyError, tarfile.TarError) as error:
            say(f'REFUSED {server["name"]}: {error}')
            state.data.setdefault('refused', {})[server['version']] = {'why': str(error), 'time': stamp}
            state.save()
            return 1
        countdown(section, server['version'], now, clock, sleep)
        try:
            copy = backup_database(config, state_dir / 'backups', versions.text(current) if current else 'source')
            if copy:
                say(f'database backed up to {copy}')
        except (OSError, sqlite3.Error) as error:
            say(f'database backup failed ({error}); not updating')
            return 1
        result = subprocess.run(['sh', str(folder / 'install.sh')], cwd=folder, capture_output=True, text=True)
        for line in (result.stdout + result.stderr).splitlines():
            say(f'  install.sh: {line}')
    if result.returncode != 0:
        state.data.setdefault('failed', {})[server['version']] = int(stamp)
        state.save()
        say(f'FAILED: release {server["version"]} did not pass its health check; the previous release runs again')
        return 1
    state.data['installed'] = server['version']
    state.save()
    say(f'release {server["version"]} installed and healthy')
    return 0


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('config', nargs='?', default='/etc/warriorspy/server.ini')
    parser.add_argument('--now', action='store_true')
    parser.add_argument('--check-only', action='store_true')
    args = parser.parse_args()
    config = configparser.ConfigParser(interpolation=None)
    if not config.read(args.config):
        say(f'cannot read {args.config}')
        return 1
    os.umask(0o022)
    return run(config, args.now, args.check_only)


if __name__ == '__main__':
    sys.exit(main())
