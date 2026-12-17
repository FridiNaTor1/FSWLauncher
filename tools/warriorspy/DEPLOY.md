# Deploying WarriorSpy on the FSW online server

WarriorSpy is one Python process with no dependencies beyond the standard
library. It serves the encrypted account channel (registration and sign-in),
Peer chat, the game list, NAT negotiation, the encrypted relay for players
whose NATs cannot be punched (carrier-grade NAT, 5G, symmetric NAT) and the
account website (sign in, change username or password). It never runs game
code and needs no game data.

## What the machine needs

- A Linux server with systemd and a **public IPv4 address** on its own
  interface (not behind another NAT: NAT negotiation reports the addresses
  it sees, and the relay must be reachable from anywhere).
- Python 3.10 or newer with `sqlite3` and `hashlib.scrypt` (every current
  Debian, Ubuntu, Fedora or Arch Python has them).
- A DNS name pointing at that address. The game's server is compiled in:
  `fsw::warriorspy::defaultHost` (`warriorspy.fridinator.fo`) and its
  account key `defaultKey` in `fsw/network/warriorspy.h`. Players cannot
  change it (no launcher field, `fsw.ini` `[warriorspy] host` / `key` are
  ignored and dropped when the launcher saves); a server under another name
  or with a new key needs new client builds. Only development builds
  (CMake `FSW_WARRIORSPY_DEV_SERVER`, on with the tests, off in release
  packages) take a local test server from `FSW_WARRIORSPY_HOST` /
  `FSW_WARRIORSPY_KEY` or `fsw.ini`. LAN and ad hoc play need no server.

- For the website: an HTTPS reverse proxy on the same machine (Caddy, or
  nginx with a Let's Encrypt certificate from certbot) for the same DNS name
  or another one (for example `www.` or `account.`); see Website below.

Resources: idle it uses about 30 MB of memory; each password check takes
64 MiB for a moment (four at a time at most). Each relayed co-op session
costs about 25 to 40 KB/s per player during a mission (the game's 1304-byte
turn packets five times a second with resends, plus voice), with short
bursts for checkpoint transfers and replay trades. The default cap is
128 KiB/s per player and 32 MiB/s for all relay sessions together, which
fits about 400 relayed pairs on a 1 Gbit/s link. Direct and UPnP sessions
cost the server nothing after the first seconds.

## Ports to open

| Port | Protocol | Service |
| ---: | --- | --- |
| 6667 | TCP | Peer chat, login, staging rooms |
| 28910 | TCP | Game list (master) |
| 29901 | TCP | Account creation |
| 27900 | UDP | Availability check and host reporting (QR2) |
| 27901 | UDP | NAT negotiation and the relay |
| 80, 443 | TCP | Website, through the reverse proxy (80 only redirects and answers certificate checks) |

The game ports are fixed by the game's protocol; the account channel shares
TCP 29901 with the original registration request. The website itself
listens on 127.0.0.1:8090 only: do not open 8090, the proxy reaches it
locally. Outgoing HTTPS to `api.github.com` and GitHub's download hosts
is used by the self-update. Nothing else is needed: players connect to each other directly on
ports their own routers choose, or through UDP 27901 here.

## Install

Copy `tools/warriorspy/` to the server (for example with `scp -r`), then:

```sh
cd warriorspy
sudo ./install.sh          # add --ufw to open the ports in ufw
```

The script checks Python, installs the code as a new release under
`/opt/warriorspy/releases/<date>` with `/opt/warriorspy/current` pointing
at it, writes `/etc/warriorspy/server.ini` on the first run (internet
mode: `allow=any`, all limits on, the website on 127.0.0.1:8090), installs
`warriorspy.service`, `warriorspy-health.timer` and `warriorspy-update.timer`
(Self-update below), starts the service and
runs the health check (every game service, a full account-channel handshake
and the website). At the end it prints

```
Account key (fsw::warriorspy::defaultKey): 3f1c...64 hex digits
```

The service created that key (`/var/lib/warriorspy/account.key`) on its
first start. The clients carry it as `defaultKey` in
`fsw/network/warriorspy.h` (next to `defaultHost`) and check it before
they send a password; it must match the printed value. Keep the key file: a new key makes clients that
carry the old one refuse the server ("key does not match") until they are
rebuilt with the new key. Print it
again any time with
`cd /var/lib/warriorspy && python3 /opt/warriorspy/current/server.py --public-key /etc/warriorspy/server.ini`.

Other firewalls: open the ports in the table (for nftables, an `accept`
rule for `tcp dport { 80, 443, 6667, 28910, 29901 }` and
`udp dport { 27900, 27901 }`; in a cloud provider's panel, the same list).

## Website

The site is plain HTTP on 127.0.0.1:8090; the reverse proxy adds HTTPS. The
config's `[web]` section has `secure=1` (Secure, `__Host-` cookies and HSTS:
the site must be reached over HTTPS) and `proxy=1` (the client address comes
from `X-Forwarded-For`, which the proxy must set to the connecting address,
not append to). If the proxy does not pass the `Host` header, set
`origin=https://<name>` there.

Caddy (gets and renews the certificate by itself), `/etc/caddy/Caddyfile`:

```
warriorspy.fridinator.fo {
    reverse_proxy 127.0.0.1:8090 {
        header_up X-Forwarded-For {remote_host}
    }
}
```

nginx with certbot: install nginx and certbot (`python3-certbot-nginx`),
create `/etc/nginx/sites-available/warriorspy` and link it into
`sites-enabled`:

```
server {
    listen 80;
    listen [::]:80;
    server_name warriorspy.fridinator.fo;
    location / {
        proxy_pass http://127.0.0.1:8090;
        proxy_set_header Host $host;
        proxy_set_header X-Forwarded-For $remote_addr;
    }
}
```

then `sudo certbot --nginx -d warriorspy.fridinator.fo` (it adds the 443
server with the certificate and the redirect, and renews it by timer) and
`sudo systemctl reload nginx`. Check `https://warriorspy.fridinator.fo/`: the
start page with the logo; sign in with a game account.

The account channel does not use this certificate: clients check the
server's own account key (above), which never expires.

## Self-update and the game version check

The server keeps itself on the newest release of the project
(`FridiNaTor1/FSWLauncher` on GitHub). `warriorspy-update.timer` runs
`updater.py` as root every ten minutes; it reads the release list at most
once an hour (`interval`) and:

1. Writes the newest game release to `/var/lib/warriorspy/latest.json`. The
   server reads it for the version check below (no restart needed).
2. When a release carries a newer server archive
   (`warriorspy-server-<version>.tar.gz` with `.sha256` and `.sig`), it
   downloads it and installs it only if the SHA-256 matches **and** the
   Ed25519 signature verifies with a key in the installed
   `release_key.py`. Anything else is refused and logged; nothing unsigned
   ever runs. The signature covers the archive's name, version and SHA-256.
3. Nobody online: it installs at once. Players online: it announces the
   restart. Every game that asks for the news (the online menus ask every
   minute) shows a red line under the news ticker, "Server will restart in
   N minutes", in its own language, counting down from `restart_minutes`
   (15). At zero it waits up to `grace_minutes` (5) more while a mission is
   still running, then restarts whatever runs. Players get "The WarriorSpy
   server is restarting for an update. Sign in again in a minute." and
   sign in again; a co-op mission over the relay ends with the restart.
4. Backs up `accounts.sqlite3` (SQLite backup API; the three newest in
   `/var/lib/warriorspy-update/backups/`) and runs the release's own
   `install.sh`: a new folder under `/opt/warriorspy/releases`, the switch,
   the restart and the health check, and the switch back to the previous
   release when the check fails. A release that failed is not tried again
   (a newer one is). The config gets only sections a release adds; the
   database and the account key are never touched. Database schema
   upgrades follow the rules below (each schema step keeps working after
   `--rollback`).

`journalctl -u warriorspy-update` shows every run ("updating 0.2.0 ->
0.3.0", "restart for 0.3.0 announced in 15 minutes", "REFUSED ...: bad
signature", "FAILED: ... the previous release runs again"). The state is
in `/var/lib/warriorspy-update/state.json`.

`[update]` in `/etc/warriorspy/server.ini` (install.sh adds it; every key
has a default):

| Key | Default | |
| --- | --- | --- |
| `self_update` | 1 | 0: install nothing by itself (the newest version is still read for the game notice) |
| `check` | 1 | 0: no release check at all (no notice either) |
| `restart_minutes` | 15 | the announced countdown while players are online |
| `grace_minutes` | 5 | after the countdown, the longest wait for running missions |
| `interval` | 60 | minutes between reads of the release list (GitHub allows 60 an hour per address) |
| `feed` | the GitHub API release list | |
| `status_file`, `latest_file`, `restart_file` | in `/var/lib/warriorspy` | the server's player counts, the newest release, the announcement |

By hand: `sudo python3 /opt/warriorspy/current/updater.py --check-only`
(read the list, print the newest release), `... updater.py --now`
(install a newer release at once, without the countdown). Stop the timer
with `systemctl disable --now warriorspy-update.timer`.

A copy of the source tree installed by hand (`install.sh` from
`tools/warriorspy/`) has no version file: the updater counts it as older
than any release and replaces it with the newest signed release (after
the countdown). Set `self_update=0` first to keep a hand-installed build.

### The signing key

Releases are signed by the release workflow
(`.github/workflows/server-release.yml`, `release.py build`) with the
private key in the repository secret `WARRIORSPY_SIGNING_KEY` (64 hex
digits). Its public half is listed in `release_key.py`, which every
installed server carries. To make a key: `python3 tools/warriorspy/release.py
keygen <file>` (prints the public key for `release_key.py`; keep the file
offline, then `gh secret set WARRIORSPY_SIGNING_KEY < <file>`). To replace
a key: add the new public key to `release_key.py`, release (signed with
the old key), then change the secret. `release.py verify <archive>` checks
a downloaded archive by hand.

### The version check

Games send their version (the release's `X.Y.Z`) and platform when they
sign in or create an account. Below the minimum they are refused with
"update required" in their own language; between the minimum and the
newest release they sign in and see "A newer version of the game (X) is
available" once. Builds from before the check send no version: while the
minimum is above 0 they are refused ("Online play is disabled.") and
their news ticker says in English that they must update. The minimum is
`MINIMUM_CLIENT` in `versions.py` (0 now: every build may play) or
`[versions] minimum=` in the config, whichever is higher; raise it in the
release that breaks older builds (a new co-op protocol version, content
tag or account-channel change). `[versions] latest=` sets the newest
release by hand when the update check is off. The log shows refusals as
`sign-in refused for game version 0.1.5 (PS Vita) from ...: minimum
0.2.0`. PC, Android and Vita builds are only told; only the launcher
updates itself.

## Update by hand

Copy the new `tools/warriorspy/` and run `sudo ./install.sh` again (or
unpack a release archive and run its `install.sh`). It
installs the new release, restarts the service and checks health; if the
check fails it switches back to the previous release by itself. The three
newest releases are kept. To return to the previous one by hand:

```sh
sudo ./install.sh --rollback
```

The account database (`/var/lib/warriorspy/accounts.sqlite3`), the
account key and the config survive updates. An update from a version
without the website adds its `[web]` section to the config. Back up
`/var/lib/warriorspy/` (with `sqlite3 accounts.sqlite3 ".backup copy.sqlite3"`
for a consistent database copy) and `/etc/warriorspy/`. A restart drops the current game list, chat rooms
and relay sessions: players in a relayed mission lose their partner, so
update by hand when nobody is playing (`status:` lines in the log show how
many); the self-update announces its restarts instead.

### Update to the friends list (schema 3)

Nothing to do by hand: run `sudo ./install.sh` as above. On its first start
the new server upgrades the database from schema 2 to 3 (two new tables,
`friends` and `invites`; existing accounts and sessions are untouched).
Back up `/var/lib/warriorspy/` first anyway (as above). `--rollback` works
after the upgrade: the previous release ignores the two new tables (it marks
the database schema 2 again; the next upgrade keeps the friends rows). Two new `[limits]` keys have defaults and need no config change:
`friend_ops` (friends commands per second per connection, burst 10) and
`invite_seconds` (how long a game invite stays valid, 600). Older game
builds keep working (they never send the friends commands); players need
a build with the friends list to see it. No new ports.

### Update to cross-save (schema 4)

Nothing to do by hand: run `sudo ./install.sh` as above. On its first start
the new server upgrades the database from schema 3 to 4 (one new table,
`cloud`: one slot per account; existing accounts, sessions and friends are
untouched). Back up `/var/lib/warriorspy/` first anyway. `--rollback` works
after the upgrade: the previous release ignores the `cloud` table (it marks
the database schema 3 again; the next upgrade keeps the stored profiles).
No new ports: cross-save runs on the encrypted account channel (TCP 29901)
with the account's name and password.

Each account holds one whole profile (its record, checkpoints and replays;
never the device's settings), stored zlib-compressed with the SHA-256 of
the uncompressed bundle; the server checks it on upload and the game checks
it again after a download. Three new `[limits]` keys have defaults and need
no config change:

- `cloud_bytes` (16777216): the largest profile an account may upload, in
  uncompressed bytes. Measured: a profile with 30 checkpoint saves (real
  23 KB chapter 12 saves) and 64 replays of the largest size a replay can
  reach (112 KB each, the recording part random so it does not compress)
  is 7,866,548 bytes; 30 saves alone 697,844 bytes. The default is twice
  the full profile. Bigger uploads are refused before the transfer
  ("too large": the player deletes replays).
- `cloud_total` (8589934592): all slots together, compressed. When it is
  reached, uploads are refused ("no room right now"); downloads keep
  working. Raise it if the disk allows.
- `cloud_ops` (20): cross-save requests per account per hour (one upload or
  download from the game is two requests).

Disk use per account: one row in `accounts.sqlite3`, the compressed
profile. Measured: the full profile above stores 4,668,689 bytes (worst
case, random replay recordings); 30 saves with 30 such replays 2,195,015
bytes; one checkpoint compresses from 23 KB to 5.4 KB, so 30 saves without
replays take about 165 KB. An account can never store more than about
`cloud_bytes` (16 MiB), and the server needs about twice `cloud_bytes` of
memory per transfer in progress. `sqlite3 accounts.sqlite3 "SELECT
COUNT(*), SUM(length(data)) FROM cloud"` shows the slots in use and their
bytes. Deleting an account deletes its slot.

Log lines: `account N cross-save uploaded from <platform>: N bytes, N
stored`, `account N cross-save downloaded (N bytes)`, `account N cross-save
deleted`, and as warnings `cross-save refused: rate limit / N bytes over the
cap / storage full` and `cross-save upload failed its checksum`.

### Update to the admin panel and news ticker (schema 5)

Run `sudo ./install.sh` as above. On its first start the new server
upgrades the database to schema 5: two columns on `accounts` (`admin`,
`disabled`, both 0), a `settings` table holding the ticker message (seeded
with "Also Check out our website! at warriorspy.fridinator.fo") and an
`admin_log` table. Nothing else changes. `--rollback` works after the
upgrade: the previous release ignores the new columns and tables (it marks
the database schema 4 again; the next start of this release finds them in
place and keeps them, admin flags and the message included). No new ports:
the game reads the message on the encrypted account channel (TCP 29901).

Then create the admin account and give it the flag, on the server (the
password is asked twice and never appears on the command line or in a log;
the same rules as the website: 8 to 16 letters and digits, stored in
capitals):

```sh
sudo python3 /opt/warriorspy/current/admin.py /etc/warriorspy/server.ini create FRIDINATOR
sudo python3 /opt/warriorspy/current/admin.py /etc/warriorspy/server.ini grant FRIDINATOR
sudo python3 /opt/warriorspy/current/admin.py /etc/warriorspy/server.ini list
```

(An account that already exists, for example made in the game, only needs
`grant`.) Sign in on `https://warriorspy.fridinator.fo/login` with it; the
header shows **Admin**. The running server sees these changes at once.

`admin.py CONFIG ...` commands: `create NICK`, `password NICK` (new
password, signs out its website sessions), `grant NICK`, `revoke NICK`,
`list` (the admins), `news` (print the ticker message), `news --set`
(the message from one line of stdin; an empty line hides the ticker). Each
change is written to the admin log as "command line".

The admin panel (`/admin`, only for accounts with the flag; everyone else
gets 404):

- News ticker: the message the game's online menus (WarriorSpy sign-in,
  lobby, game list) scroll along their top edge, with a live preview. Up to
  200 characters on one line; empty hides the ticker. Games ask on opening
  those menus and every 60 seconds while one is open, so a change shows
  within a minute. A character the game's font lacks shows as `?`.
- Server status: uptime, release and code hash, connections, signed-in
  accounts, Peer users online, rooms, listings, NAT and relay sessions,
  accounts, website sessions; the last 24 hours of the log in counts
  (warnings, errors, accounts created, failed sign-ins, relays, refusals,
  admin actions) and its newest 30 lines.
- Accounts: search by name or number, list all; per account: sign out
  everywhere (closes its game connections and website sessions), disable /
  enable (a disabled account cannot sign in to the game or the website, its
  connections close at once, cross-save refuses it), rename (no cooldown;
  the player's own 30-day cooldown is unchanged), make admin / revoke admin.
  Nobody can disable or revoke their own account.
- Admin log: every panel and `admin.py` action with time, admin, target and
  detail.

Panel rules: the same sessions, CSRF tokens and Origin checks as the rest
of the site; an admin session older than `admin_hours` (in `[web]`,
default 12) must sign in again; admin actions are limited per admin
(`admin_ops` in `[limits]`, 2 per second, burst 20). Log lines start with
`admin N:` (panel) and never contain passwords.

## Health and logs

```sh
systemctl status warriorspy
journalctl -u warriorspy -n 100            # everything, newest last
tail -f /var/log/warriorspy/server.log     # the same lines, rotated at 10 MiB, 5 kept
python3 /opt/warriorspy/current/healthcheck.py --web http://127.0.0.1:8090/ 127.0.0.1
```

`healthcheck.py` checks every service (both UDP ports, the three TCP ports
with a full handshake on the account channel and, with `--web`, the
website) and exits non-zero if one does not answer. The timer runs it every
five minutes and restarts the service on failure; systemd also restarts it
if it exits. From another machine, `healthcheck.py <server name>` checks
the firewall too.

What the log lines mean:

- `listening on ...` / `stopped`: service start and stop.
- `status: N connections, N online, N rooms, N listings, N NAT sessions,
  N relays`: every ten minutes.
- `account key <64 hex digits>`: the key clients pin (at every start).
- `account N created from <address>`: a new account.
- `account N password verifier upgraded to scrypt$16$8$2`: an account from
  before the encrypted channel signed in once; its old verifier is gone.
- `account N signed in on the website from <address>`, `account N renamed on
  the website`, `account N password changed on the website`,
  `website sign-in failed from <address>`.
- `WARNING clear-text account creation / login from <address> refused`: an
  old client (or the original game) tried the clear-text protocol.
- `relay <token> opened for <host> and <guest>` and
  `relay <token> closed (idle|lifetime|shutdown): ... average ... kbit/s,
  peak ... kbit/s`: one relayed session and its traffic.
- `WARNING ... refused: connection limit / rate limit / session limit`,
  `chat connection ... closed: line rate`, `account channel from ... refused:
rate limit`: a limit was hit. Many of these
  from one address mean abuse; block it in the firewall if needed.

## Limits

All in the `[limits]` section of `/etc/warriorspy/server.ini` (defaults in
`LIMITS` at the top of `server.py`): simultaneous connections (2048, 16 per
address), Peer lines per second (20), failed logins (10 per address and 20
per account in ten minutes), new accounts (3 per hour and 10 per day per
address, 100000 in total), concurrent password checks (4), account
channel handshakes (2 per second per address, burst 10), website requests
(5 per second per address, burst 30), rooms, listings
(16 per address), UDP packets per address (100/s), NAT sessions, relay
sessions (1024, 8 per address), relay bandwidth (128 KiB/s and 400
datagrams/s per player, 32 MiB/s in total), relay idle time (60 s) and
lifetime (12 h), friends commands (`friend_ops`, 1 per second per connection,
burst 10), game invite lifetime (`invite_seconds`, 600), cross-save (`cloud_*`, above) and admin
actions (`admin_ops`, 2 per second per admin, burst 20). Restart the service after editing.

Mobile carriers put many customers behind one public address (carrier-grade
NAT), so per-address limits count all of them together. The defaults leave
room for several players on one carrier address; raise `clients_per_ip`,
`accounts_per_hour` and `relay_sessions_per_ip` if the log shows refusals
for an address that is clearly a carrier's.

## Security notes

- Passwords travel only inside the account channel (X25519 key agreement
  with the server's pinned key, ChaCha20-Poly1305) or over the website's
  HTTPS. The server refuses the original clear-text registration and Peer's
  password digest in internet mode, and stores salted scrypt verifiers
  (64 MiB, N = 2^16, r = 8, p = 2), never the password. Peer chat still
  uses the original GameSpy stream cipher, which only obscures traffic; it
  carries a single-use 60-second ticket from the channel, not the password.
- The channel's primitives on the server are plain Python
  (tools/warriorspy/seal.py), checked against the RFC test vectors and
  against OpenSSL in the client. Python's integer arithmetic is not
  constant-time; the static key is used once per handshake, handshakes are
  rate limited per address, and the key can be replaced (delete
  `account.key`, restart, update `defaultKey`) if that is ever a concern.
- Admin panel: only accounts with the admin flag (set with `admin.py` on the
  server or by another admin); 404 for everyone else, sessions older than
  `admin_hours` refused, actions rate limited and logged.
- Website: CSRF tokens on every form, Origin checks, HttpOnly SameSite=Strict
  `__Host-` cookies, hashed session tokens, sign-out of other sessions on a
  password change, the same sign-in lockout as the game, CSP and HSTS.
- Relayed gameplay is end-to-end encrypted between the two players
  (X25519 key agreement through the server, ChaCha20-Poly1305 per
  datagram). The server cannot read or forge it; it authenticates each
  frame with a per-player key it hands out, enforces a replay window and
  the bandwidth caps. Without player identities this does not stop a
  malicious server operator from sitting in the middle.
- The service runs as a dynamic unprivileged user with a read-only system,
  no home access and no capabilities. Keep SSH keys-only and the OS updated.
