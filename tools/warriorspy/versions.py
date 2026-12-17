# SPDX-License-Identifier: MIT
"""The game version check at sign-in (server.py account channel).

Game builds with the check send their version (FSW_VERSION_STRING, the release's "X.Y.Z") and platform after the
password in CREATE / LOGIN, and after the game in NEWS. The server answers:

- version older than the minimum: UPDATE_REQUIRED (status 10) + fields latest, minimum. The game refuses to sign
  in and shows "update required" in its own language (menu.port.online.UpdateRequired).
- older than the newest release: the normal reply plus one field, the newest version. The game signs in and
  shows "a newer version is available" once (menu.port.online.NewerVersion).
- otherwise the normal reply plus one empty field.

Builds from before the check send nothing; they count as version 0 (older than any release). While the minimum
is above 0 they are refused with DISABLED (their only fitting text, "Online play is disabled.") and their news
ticker (NEWS with one field) says in English that they must update.

The minimum is MINIMUM_CLIENT below, or [versions] minimum in server.ini when that is higher. Raise MINIMUM_CLIENT
to the release that changes what old builds can no longer play with: fsw::coop::protocolVersion
(fsw/network/compat.h, PROTOCOL below; versiontest.py fails until both agree), the content tag, the account
channel. The newest release comes from the self-updater (updater.py writes [update] latest_file from the GitHub
release feed) or [versions] latest.

A restart the self-updater announced ([update] restart_file, Restart below) reaches the games that sent their
version with NEWS: the reply's first field is the seconds left (empty: none), the ticker text follows. The game
shows "Server will restart in N minutes" in red under the ticker. Older games get the plain reply."""
import json
import os
import re

# The oldest game release that may sign in. 0: every build, also those from before the check.
MINIMUM_CLIENT = '0'
# fsw::coop::protocolVersion of the builds MINIMUM_CLIENT was set for (checked against compat.h by versiontest.py).
PROTOCOL = 3
UNVERSIONED = '0'

OK, NEWER, UPDATE = 'ok', 'newer', 'update'
OLD_CLIENT_NEWS = ('This version of Full Spectrum Warrior is too old for WarriorSpy. '
                   'Update the game to play online.')
_VERSION = re.compile(r'v?(\d{1,6}(?:\.\d{1,6}){0,3})(?:[-+~][0-9A-Za-z.+~-]*)?')


def parse(text):
    """'0.3.1' (also 'v0.3.1', '0.3.1-dev+abc') -> (0, 3, 1, 0); None when it is no version."""
    if isinstance(text, bytes):
        try:
            text = text.decode('ascii')
        except UnicodeError:
            return None
    found = _VERSION.fullmatch(text.strip()) if text else None
    if not found:
        return None
    parts = [int(p) for p in found.group(1).split('.')]
    return tuple(parts + [0] * (4 - len(parts)))


def text(version):
    """(0, 3, 1, 0) -> '0.3.1'."""
    parts = list(version)
    while len(parts) > 3 and parts[-1] == 0:
        parts.pop()
    return '.'.join(str(p) for p in parts)


class Gate:
    """The verdict for one game version. `section`: server.ini [versions] (or None); `latest_file`: the
    updater's JSON ({"latest": "X.Y.Z", ...}), re-read when it changes."""

    def __init__(self, section=None, latest_file=''):
        minimum = parse(MINIMUM_CLIENT)
        configured = parse(section.get('minimum', '')) if section is not None else None
        self.minimum = max(minimum, configured) if configured else minimum
        self.fixed_latest = parse(section.get('latest', '')) if section is not None else None
        self.latest_file = latest_file
        self._stamp, self._feed = None, None

    def latest(self):
        """The newest release known, or None."""
        if self.fixed_latest:
            return self.fixed_latest
        if not self.latest_file:
            return None
        try:
            stat = os.stat(self.latest_file)
            stamp = (stat.st_mtime_ns, stat.st_size)
            if stamp != self._stamp:
                self._stamp = stamp
                with open(self.latest_file, encoding='utf-8') as file:
                    self._feed = parse(str(json.load(file).get('latest', '')))
        except (OSError, ValueError, AttributeError):
            self._stamp, self._feed = None, None
        return self._feed

    def check(self, version):
        """(verdict, latest text or '', minimum text). `version`: the game's (bytes or str), None when it sent none."""
        parsed = parse(version) if version is not None else parse(UNVERSIONED)
        latest = self.latest()
        latest_text = text(latest) if latest else ''
        if parsed is None or parsed < self.minimum:
            return UPDATE, latest_text, text(self.minimum)
        if latest and parsed < latest:
            return NEWER, latest_text, text(self.minimum)
        return OK, latest_text, text(self.minimum)

    def refuses_unversioned(self):
        return parse(UNVERSIONED) < self.minimum


class Restart:
    """The restart updater.py announced: {"at": Unix time, "version"} in `path`, re-read when it changes. An
    announcement more than STALE seconds past its time is ignored (an updater that died during the countdown)."""
    STALE = 900

    def __init__(self, path=''):
        self.path = path
        self._stamp, self._at = None, None

    def seconds(self, now):
        """Seconds until the restart (0 once due), or None when none is announced."""
        if not self.path:
            return None
        try:
            stat = os.stat(self.path)
            stamp = (stat.st_mtime_ns, stat.st_size)
            if stamp != self._stamp:
                self._stamp = stamp
                with open(self.path, encoding='utf-8') as file:
                    self._at = float(json.load(file)['at'])
        except (OSError, ValueError, KeyError, TypeError, AttributeError):
            self._stamp, self._at = None, None
        if self._at is None or now > self._at + self.STALE:
            return None
        return max(0, int(self._at - now + 0.999))
