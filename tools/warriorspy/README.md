# WarriorSpy server

Use Python 3.10+ on Linux with SQLite and hashlib.scrypt. The C++ client links
OpenSSL Crypto. This server uses the Python standard library and runs all
listeners in one process. It needs no external directory or account service.

Two modes, chosen in the config:

- **Local / LAN** (`allow=local`, the default): only loopback and RFC 1918
  players. For a test machine or a LAN party.
- **Internet** (`allow=any`): every address, with the abuse limits in
  `[limits]`, the encrypted relay for players behind carrier-grade or
  symmetric NAT, and log rotation. The public server runs this way; see
  [DEPLOY.md](DEPLOY.md) for installing, updating and reading its logs.

## Start on localhost

From the repository root, create a private configuration once and run the server.

```sh
tools="$PWD/tools/warriorspy"
mkdir -p -m 700 "$HOME/warriorspy"
cd "$HOME/warriorspy"
python3 "$tools/configure.py" server.ini
python3 -B "$tools/server.py" server.ini
```

Wait for **WarriorSpy ready**. Create separate accounts in the two games.
Host a mission on the first, then browse and join on the second. Both installs
need the chosen mission. The directory drops listings when hosts leave or
expire. Stop the server with Ctrl+C. Accounts remain in `accounts.sqlite3`
and the account key in `account.key` in the working directory. Keep these
files private and outside source control.

The account website runs on the same address, port 8090
(`http://127.0.0.1:8090/` for the configuration above): sign in with a game
account to change its username or password.

The game sends passwords only through the encrypted account channel on TCP
29901 (X25519 and ChaCha20-Poly1305 to the server's key; it remembers the key
a server shows first, or uses the one set in the launcher). The database
stores a salted scrypt verifier, never the password. Peer chat itself still
uses the original stream cipher, which only obscures traffic; it carries a
one-time sign-in ticket, not the password.

## Configuration

The generated INI has a `[server]` section with `bind`, `database`, `key`
(created on the first start; `server.py --public-key server.ini` prints its
public half) and, in internet mode (`configure.py --internet`), `allow=any`
and an optional rotated `log` file. `password_cost` (log2 of scrypt's N,
default 16) sets the password hashing cost. `[web]` configures the website
(`bind`, `port`, `secure`, `proxy`, `origin`); `--web-port 0` leaves it out.
`[limits]` overrides the defaults listed at the top of `server.py`. The `[games]` section maps each protocol name to its public
protocol constant. To add another game later, add another entry. Accounts,
rooms and listings are scoped by game. PS2, PC and Xbox imports share one
title. For an older server, regenerate the INI at a new path and replace only
the `fswps2pal` entry in the existing file. Restart the server and update both
clients together. The database and host settings can stay in place.

The game always uses the public server, `warriorspy.fridinator.fo`, whose
name and account key are compiled in (`fsw/network/warriorspy.h`); players
cannot change it. LAN and ad hoc play need no server. Development builds
(CMake `FSW_WARRIORSPY_DEV_SERVER`, on with the tests, never in release
packages) can use a local server instead, for testing:

```sh
FSW_WARRIORSPY_HOST=192.168.1.20 FSW_WARRIORSPY_KEY=<server.py --public-key> fsw --data ...
```

or `[warriorspy] host=` / `key=` in fsw.ini (without a key the first key
the server shows is trusted and remembered in `warriorspy-servers.txt`).

The server listens on TCP 29901 (accounts), 6667 (Peer), 28910 (master),
8090 (website) and UDP 27900 (availability and QR2), 27901 (negotiation and
relay). A LAN server accepts the original clear-text registration too; an
internet server (`allow=any`) refuses it.
Players exchange gameplay directly on ports their routers choose; on the
internet the host first asks its router for a UPnP mapping (`upnp=0` in
fsw.ini turns that off), and when punching fails both fall back to the relay
on UDP 27901. The online lobby and the log show the route: Direct, UPnP or
Relay.

`install.sh`, `warriorspy.service`, `warriorspy-health.{service,timer}` and
`healthcheck.py` are the server installation; see [DEPLOY.md](DEPLOY.md).
`updater.py`, `warriorspy-update.{service,timer}`, `release.py` (builds and
signs a release archive), `release_key.py` (the keys a server accepts) and
`ed25519.py` are the self-update; `versions.py` is the game version check
at sign-in and the restart announcement.
`accounts.py` (account store), `seal.py` (the channel's primitives), `web.py`,
`webadmin.py` and `static/` (the website and its admin panel), `admin.py`
(accounts, the admin flag and the ticker message from the server's command
line) and `client.py` (a Python channel client for the
tests and the health check) belong to the server.

## Test

`ctest --test-dir build/rel -R 'warriorspy|online_menu_local' --output-on-failure`
starts isolated servers on random loopback addresses with temporary accounts:
the full session directly and through the relay, two real-time players
(turns, voice and a replay trade) through the relay, the internet-mode
limits and malformed-input checks (`servertest.py`) and the accounts:
encrypted sign-in, key pinning, migration of old accounts and the website
(`accounttest.py`), the version check and the restart announcement
(`versiontest.py`) and the self-update against a fake release feed
(`updatetest.py`, in a user namespace). `webshots.py OUTDIR` takes screenshots of every page.

On a Linux host with user namespaces, `ip` and `nft`,
`python3 nattest.py --netns <build>/bin/coop_link_tests` builds emulated home
networks behind full-cone, port-restricted, symmetric, carrier-grade and UPnP
routers and checks that each pair connects directly where possible and
through the relay otherwise (`--runtime-root` runs a binary built in a
Flatpak SDK on the host). See [the protocol notes](../../notes/WARRIORSPY.md).
