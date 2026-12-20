#!/bin/sh
# SPDX-License-Identifier: MIT
# Install or update WarriorSpy on a Linux server with systemd (run as root
# from this folder or an unpacked copy of it). Each run installs a new
# release under /opt/warriorspy/releases, switches /opt/warriorspy/current,
# restarts the service and rolls back if the health check fails. The first
# run also writes /etc/warriorspy/server.ini for internet mode (website on
# 127.0.0.1:8090 for the reverse proxy, see DEPLOY.md). Accounts and the
# account key (/var/lib/warriorspy) and the config are kept across updates.
# The self-update timer (warriorspy-update.timer, updater.py) runs this same
# script from a signed release archive; [update] in the config turns it off.
#
#   sudo ./install.sh            install / update
#   sudo ./install.sh --ufw      also open the ports in ufw (game ports, 80 and 443)
#   sudo ./install.sh --rollback switch back to the previous release
set -eu
SRC=$(cd "$(dirname "$0")" && pwd)
# The paths can be moved for a dry run (WARRIORSPY_* and SYSTEMCTL).
PREFIX=${WARRIORSPY_PREFIX:-/opt/warriorspy}
CONFIG=${WARRIORSPY_CONFIG:-/etc/warriorspy/server.ini}
UNITS=${WARRIORSPY_UNITS:-/etc/systemd/system}
DATA=${WARRIORSPY_DATA:-/var/lib/warriorspy}
LOGS=${WARRIORSPY_LOGS:-/var/log/warriorspy}
SYSTEMCTL=${SYSTEMCTL:-systemctl}
WEB=${WARRIORSPY_WEB:-http://127.0.0.1:8090/}
FILES="server.py protocol.py configure.py healthcheck.py accounts.py seal.py web.py webadmin.py admin.py client.py ports.py versions.py ed25519.py release_key.py updater.py"
STATIC="logo.png icon.png site.css admin.js"

[ "$(id -u)" = 0 ] || { echo "Run as root." >&2; exit 1; }
python3 -c 'import sys, hashlib, sqlite3; assert sys.version_info >= (3, 10); hashlib.scrypt(b"", salt=b"", n=2, r=1, p=1)' ||
    { echo "Python 3.10+ with sqlite3 and hashlib.scrypt is required." >&2; exit 1; }

health() {
    for i in 1 2 3 4 5 6 7 8 9; do
        python3 -B "$PREFIX/current/healthcheck.py" --quiet --web "$WEB" 127.0.0.1 >/dev/null && return 0
        sleep 1
    done
    python3 -B "$PREFIX/current/healthcheck.py" --web "$WEB" 127.0.0.1
}

if [ "${1:-}" = --rollback ]; then
    previous=$(ls -1 "$PREFIX/releases" | sort | tail -n 2 | head -n 1)
    current=$(basename "$(readlink "$PREFIX/current")")
    [ -n "$previous" ] && [ "$previous" != "$current" ] || { echo "No previous release." >&2; exit 1; }
    ln -sfn "releases/$previous" "$PREFIX/current"
    rm -rf "$PREFIX/releases/$current"
    $SYSTEMCTL restart warriorspy.service
    health && echo "Rolled back to $previous." && exit 0
    echo "Rolled back to $previous, but the health check fails: journalctl -u warriorspy" >&2
    exit 1
fi

version=$(date -u +%Y%m%d-%H%M%S)
release="$PREFIX/releases/$version"
install -d -m 755 "$PREFIX/releases" "$release" "$release/static"
for f in $FILES; do install -m 644 "$SRC/$f" "$release/$f"; done
for f in $STATIC; do install -m 644 "$SRC/static/$f" "$release/static/$f"; done
# A signed release archive (release.py) says its version; a copy of the source tree has none.
[ -f "$SRC/VERSION" ] && install -m 644 "$SRC/VERSION" "$release/VERSION"
previous=$(readlink "$PREFIX/current" 2>/dev/null || true)
ln -sfn "releases/$version" "$PREFIX/current"

if [ ! -f "$CONFIG" ]; then
    install -d -m 700 "$(dirname "$CONFIG")"
    (umask 077 && python3 -B "$release/configure.py" --internet --database "$DATA/accounts.sqlite3" \
        --log "$LOGS/server.log" --key "$DATA/account.key" "$CONFIG")
    echo "Wrote $CONFIG (internet mode). Edit [limits] and [web] there if needed."
elif ! grep -q '^\[web\]' "$CONFIG"; then
    # Configs from before the website: add it on the loopback port for the proxy.
    printf '\n[web]\nbind=127.0.0.1\nport=8090\nsecure=1\nproxy=1\n' >> "$CONFIG"
    echo "Added the website to $CONFIG (127.0.0.1:8090)."
fi
if ! grep -q '^\[update\]' "$CONFIG"; then
    # The self-update (DEPLOY.md, Self-update) and the server's status file it reads.
    printf '\n[update]\n# 0: install no release by itself (the newest version is still read for the game notice)\nself_update=1\n# minutes the games are warned before a restart while players are online, then the longest wait for missions\nrestart_minutes=15\ngrace_minutes=5\nstatus_file=%s\nlatest_file=%s\nrestart_file=%s\n' \
        "$DATA/status.json" "$DATA/latest.json" "$DATA/restart.json" >> "$CONFIG"
    echo "Added the self-update to $CONFIG ([update]; self_update=0 turns it off)."
fi
for unit in warriorspy.service warriorspy-health.service warriorspy-health.timer warriorspy-update.service warriorspy-update.timer; do
    install -m 644 "$SRC/$unit" "$UNITS/$unit"
done
$SYSTEMCTL daemon-reload
$SYSTEMCTL enable warriorspy.service warriorspy-health.timer warriorspy-update.timer >/dev/null
$SYSTEMCTL restart warriorspy.service
$SYSTEMCTL start warriorspy-health.timer warriorspy-update.timer

if ! health; then
    echo "Health check failed for $version." >&2
    if [ -n "$previous" ]; then
        ln -sfn "$previous" "$PREFIX/current"
        rm -rf "$release"
        $SYSTEMCTL restart warriorspy.service
        if health >/dev/null; then
            echo "Rolled back to $previous, which is running. See: journalctl -u warriorspy -n 100" >&2
        else
            echo "Rolled back to $previous, but it does not answer either: journalctl -u warriorspy -n 100" >&2
        fi
    fi
    exit 1
fi
# Keep the three newest releases for rollback.
ls -1 "$PREFIX/releases" | sort | head -n -3 | while read -r old; do rm -rf "$PREFIX/releases/$old"; done

if [ "${1:-}" = --ufw ]; then
    ufw allow 6667/tcp && ufw allow 28910/tcp && ufw allow 29901/tcp && ufw allow 27900:27901/udp
    ufw allow 80/tcp && ufw allow 443/tcp   # the website through the reverse proxy
fi
shown=$version
[ -f "$SRC/VERSION" ] && shown="$version (release $(python3 -c 'import json, sys; print(json.load(open(sys.argv[1]))["version"])' "$SRC/VERSION"))"
echo "WarriorSpy $shown is running. Ports: TCP 6667, 28910, 29901; UDP 27900, 27901;"
echo "website $WEB (put the HTTPS reverse proxy in front of it, see DEPLOY.md)."
# The service creates the account key on its first start; clients pin it.
key=$(cd "$DATA" && python3 -B "$PREFIX/current/server.py" --public-key "$CONFIG" 2>/dev/null || true)
[ -n "$key" ] && echo "Account key (fsw::warriorspy::defaultKey): $key"
