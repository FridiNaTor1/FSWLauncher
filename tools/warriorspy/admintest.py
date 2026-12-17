#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Admin checks on a private loopback address in internet mode: admin.py
(account with the password from stdin, grant, revoke, list, news), the
website's admin panel (signed-out and non-admin refused, CSRF and origin,
ticker message with two game clients (fsw/tests/account_tests.cpp) seeing
the change, account search, disable / enable, force sign-out, rename,
grant / revoke, nothing against one's own account, the admin log, old
sessions, the rate limit) and the schema 5 migration after a rollback.
Used by ctest (warriorspy_admin).

  admintest.py <account_tests binary>"""
from pathlib import Path
import re
import secrets
import sqlite3
import subprocess
import sys
import tempfile
import time

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
import accounts  # noqa: E402
from accounttest import Browser, Chat, check, failures  # noqa: E402
from configure import configure, TITLE_KEY  # noqa: E402
import client  # noqa: E402
import ports  # noqa: E402

GAME = b'fswps2pal'
ADMIN, ADMIN_PW = 'FRIDINATOR', 'ADMINPW99'  # the real admin's name; 9 characters like the real password


def main():
    binary = sys.argv[1]
    with tempfile.TemporaryDirectory() as work:
        work = Path(work)
        migration_checks(work)
        ip = '127.' + '.'.join(str(1 + secrets.randbelow(253)) for _ in range(3))
        cfg = work / 'server.ini'
        web_port = ports.use_free(ip)
        configure(cfg, ip, internet=True, log=str(work / 'server.log'), web_bind=ip, web_port=web_port)
        text = cfg.read_text().replace('allow=any', 'allow=any\npassword_cost=12').replace(
            'accounts_per_hour=3', 'accounts_per_hour=20\nlogin_failures=12\nweb_requests=400\nhandshakes_per_ip=80')
        cfg.write_text(text)

        def cli(*args, stdin=''):
            result = subprocess.run([sys.executable, '-B', str(HERE / 'admin.py'), str(cfg), *args], cwd=work,
                                    input=stdin, capture_output=True, text=True, timeout=60)
            return result.returncode, (result.stdout + result.stderr).strip()

        # The command line works on the database before and while the server runs.
        code, out = cli('create', ADMIN, stdin=ADMIN_PW.lower() + '\n')
        check(code == 0 and ADMIN in out, f'admin.py create with the password from stdin ({out})')
        check(cli('create', ADMIN, stdin=ADMIN_PW + '\n')[0] != 0, 'admin.py create: taken name refused')
        check(cli('create', 'SHORTPW', stdin='ABC\n')[0] != 0, 'admin.py create: short password refused')
        check(cli('grant', ADMIN)[0] == 0, 'admin.py grant')
        code, out = cli('list')
        check(code == 0 and ADMIN in out, f'admin.py list ({out})')
        code, out = cli('news')
        check(code == 0 and out == accounts.DEFAULT_NEWS, f'default ticker message seeded ({out})')
        with subprocess.Popen([sys.executable, '-B', str(HERE / 'server.py'), str(cfg)], cwd=work,
                              stdout=subprocess.PIPE, stderr=subprocess.DEVNULL, text=True) as server:
            try:
                check(server.stdout.readline().strip() == 'WarriorSpy ready', 'server starts in internet mode')
                run_checks(binary, work, ip, cli)
            finally:
                server.terminate()
                server.wait(timeout=5)
        log = (work / 'server.log').read_text()
        check('admin ' in log and 'disable' in log, 'admin actions logged')
        check(ADMIN_PW not in log and ADMIN_PW.lower() not in log and 'PLAYERPW1' not in log, 'no password in the log')
    print('FAILED: ' + '; '.join(failures) if failures else 'all admin checks passed')
    return 1 if failures else 0


def migration_checks(work):
    path = work / 'migrate.sqlite3'
    store = accounts.Accounts(str(path), 12)
    check(store.db.execute('PRAGMA user_version').fetchone()[0] == accounts.SCHEMA == 5, 'new database at schema 5')
    store.set_news('KEEP THIS')
    aid = store.create(GAME, 'KEEPER', *store.verifier(b'KEEPERPW1'))
    store.set_flag(aid, 'admin', True)
    store.db.close()
    # An older release ran on the same file and set the version back: the next start does not lose anything.
    for version in (3, 4):
        with sqlite3.connect(path) as db:
            db.execute(f'PRAGMA user_version = {version}')
        store = accounts.Accounts(str(path), 12)
        row = store.get(aid)
        check(store.db.execute('PRAGMA user_version').fetchone()[0] == 5 and store.news() == 'KEEP THIS' and
              row['admin'] == 1 and row['disabled'] == 0, f'schema {version} -> 5 again keeps admin flag and news')
        store.db.close()
    check(accounts.news_problem('x' * 201) and accounts.news_problem('a\x01b') and
          not accounts.news_problem('') and not accounts.news_problem('Tórshavn ÆØÅ ok'),
          'ticker text rules (length, control characters, accents allowed)')


def sign_in(ip, nick, password):
    web = Browser(ip, ports.web)
    page = web.get('/login')[2]
    status, headers, _, _ = web.post('/login', {'nick': nick, 'password': password, 'csrf': web.csrf(page)})
    return web, status, headers


def run_checks(binary, work, ip, cli):
    def game(*args):
        result = subprocess.run([binary, ip, TITLE_KEY, *args], capture_output=True, text=True, timeout=60)
        return result.returncode, result.stdout.strip()

    code, out = game('login', ADMIN, ADMIN_PW)
    check(code == 0 and out.endswith(f'nick {ADMIN}'), f'the admin account signs in to the game ({out})')
    code, out = game('create', 'PLAYER', 'PLAYERPW1')
    check(code == 0, f'player account ({out})')
    player = int(out.split()[1]) if code == 0 else 0
    check(game('create', 'OTHER', 'OTHERPW1')[0] == 0, 'second player account')
    code, out = game('news')
    check(code == 0 and out == 'news ' + accounts.DEFAULT_NEWS, f'game reads the default ticker message ({out})')

    # --- access ----------------------------------------------------------
    anon = Browser(ip, ports.web)
    status, headers, _, _ = anon.get('/admin')
    check(status == 303 and headers['Location'] == '/login', 'signed out: /admin goes to the sign-in page')
    check(anon.post('/admin/news', {'news': 'X'})[0] == 303, 'signed out: admin POST refused')
    plain, status, _ = sign_in(ip, 'PLAYER', 'PLAYERPW1')
    check(status == 303, 'player signs in on the website')
    page = plain.get('/account')[2]
    check('href="/admin"' not in page, 'no admin link for a player')
    check(all(plain.get(p)[0] == 404 for p in ('/admin', '/admin/accounts', '/admin/log', f'/admin/account?id={player}')),
          'player: every admin page is 404')
    status, _, _, _ = plain.post('/admin/news', {'news': 'HACKED', 'csrf': plain.csrf(page)})
    check(status == 404 and cli('news')[1] == accounts.DEFAULT_NEWS, 'player cannot set the ticker')

    web, status, _ = sign_in(ip, ADMIN.lower(), ADMIN_PW.lower())
    check(status == 303, 'admin signs in on the website')
    status, headers, page, _ = web.get('/admin')
    csrf = web.csrf(page)
    check(status == 200 and 'href="/admin"' in page and 'id="preview"' in page and 'Up for' in page and
          'Online (Peer)' in page and 'Relay sessions' in page, 'admin page: status, ticker preview')
    check("script-src 'self'" in headers['Content-Security-Policy'], 'admin page allows only its own script')
    check(web.get('/static/admin.js')[0] == 200, 'admin.js served')

    # --- the ticker -------------------------------------------------------
    check(web.post('/admin/news', {'news': 'NO TOKEN'})[0] == 403, 'ticker change without CSRF token refused')
    check(web.post('/admin/news', {'news': 'EVIL', 'csrf': csrf}, {'Origin': 'https://evil.example'})[0] == 403,
          'cross-site ticker change refused')
    status, _, page, _ = web.post('/admin/news', {'news': 'y' * 201, 'csrf': csrf})
    check(status == 400, 'too long ticker message refused')
    text = 'Server maintenance Friday 20:00 UTC - Tórshavn'
    watchers = [subprocess.Popen([binary, ip, TITLE_KEY, 'watch', '30', text], stdout=subprocess.PIPE, text=True)
                for _ in range(2)]
    time.sleep(1.5)  # both read the old message first
    status, headers, _, _ = web.post('/admin/news', {'news': f'  Server maintenance\tFriday 20:00 UTC -  Tórshavn ',
                                                     'csrf': csrf})
    check(status == 303 and headers['Location'] == '/admin?done=news', 'ticker message set (spaces tidied)')
    outs = [w.communicate(timeout=40)[0].strip() for w in watchers]
    check(all(w.returncode == 0 for w in watchers) and
          all(o.startswith(f'news {text} after ') and int(o.split()[-2]) >= 2 for o in outs),
          f'two game clients see the new ticker message ({outs})')
    check(cli('news')[1] == text, 'admin.py news reads it')
    check(web.post('/admin/news', {'news': '', 'csrf': csrf})[0] == 303 and game('news')[1] == 'news',
          'empty message: no ticker')
    check(cli('news', '--set', stdin='Back to normal\n')[0] == 0 and game('news')[1] == 'news Back to normal',
          'admin.py news --set')

    # --- accounts --------------------------------------------------------
    status, _, page, _ = web.get('/admin/accounts?q=play')
    check(status == 200 and '>PLAYER<' in page and '>OTHER<' not in page and '1 account matching' in page,
          'account search by name')
    status, _, page, _ = web.get(f'/admin/accounts?q={player}')
    check('>PLAYER<' in page, 'account search by number')
    status, _, page, _ = web.get('/admin/accounts?q=%25')
    check('0 accounts matching' in page, 'search: % is a plain character')
    check(web.get('/admin/account?id=99999')[0] == 404, 'unknown account 404')

    def act(aid, what, **extra):
        return web.post('/admin/account', {'id': str(aid), 'do': what, 'csrf': csrf, **extra})

    # Disable: the signed-in game connection closes, sign-in and the website refuse.
    status, values = client.call(ip, client.OP_LOGIN, GAME, 'PLAYER', 'PLAYERPW1')
    chat = Chat(ip)
    chat.send(f'LOGIN 0 * {values[2].hex()} :PLAYER@PLAYER@ps2.fsw.com')
    check(' 707 ' in (chat.read() or ''), 'player signed in to the game chat')
    check(act(player, 'disable', csrf='0' * 32)[0] == 403, 'account action with a wrong token refused')
    status, headers, _, _ = act(player, 'disable')
    check(status == 303 and 'done=disable' in headers['Location'], 'disable')
    chat.sock.settimeout(5)
    try:
        closed = chat.read() is None
    except OSError:
        closed = True
    chat.close()
    check(closed, 'disable closes the game connection')
    check(plain.get('/account')[0] == 303, 'disable signs the player out of the website')
    check(client.call(ip, client.OP_LOGIN, GAME, 'PLAYER', 'PLAYERPW1')[0] == accounts.SUSPENDED,
          'disabled account: channel sign-in answers "disabled"')
    check(game('login', 'PLAYER', 'PLAYERPW1')[1] == 'error: This account is disabled.', 'game shows "disabled"')
    check(client.call(ip, client.OP_LOGIN, GAME, 'PLAYER', 'WRONGPW1')[0] == accounts.DENIED,
          'disabled account with a wrong password: just "wrong password"')
    _, status, _ = sign_in(ip, 'PLAYER', 'PLAYERPW1')
    check(status == 403, 'disabled account: website sign-in refused')
    page = web.get(f'/admin/account?id={player}')[2]
    check('disabled' in page and '>Enable<' in page, 'account page shows disabled')
    check(act(player, 'enable')[0] == 303 and game('login', 'PLAYER', 'PLAYERPW1')[0] == 0, 'enable')

    # Force sign-out.
    plain, status, _ = sign_in(ip, 'PLAYER', 'PLAYERPW1')
    check(act(player, 'signout')[0] == 303 and plain.get('/account')[0] == 303, 'force sign-out closes the session')

    # Rename.
    for nick, message in (('OTHER', 'taken'), ('9x', 'starting with a letter'), ('bad_name', 'letters and digits')):
        status, _, page, _ = act(player, 'rename', nick=nick)
        check(status == 400 and message in page, f'rename to {nick!r} refused: {message}')
    check(act(player, 'rename', nick='Corporal')[0] == 303 and game('login', 'CORPORAL', 'PLAYERPW1')[0] == 0,
          'rename (no cooldown for admins)')
    check(act(player, 'rename', nick='PLAYER')[0] == 303, 'rename back right away')

    # Grant / revoke, and nothing against one's own account.
    check(act(player, 'grant')[0] == 303, 'grant admin')
    plain, _, _ = sign_in(ip, 'PLAYER', 'PLAYERPW1')
    check(plain.get('/admin')[0] == 200, 'new admin sees the panel')
    check(act(player, 'revoke')[0] == 303 and plain.get('/admin')[0] == 404, 'revoke admin takes effect at once')
    me = cli('list')[1]
    admin_id = int(re.search(r'(\d+)', me).group(1)) if re.search(r'(\d+)', me) else 0
    for what in ('disable', 'revoke'):
        status, _, page, _ = act(admin_id, what)
        check(status == 400 and 'your own account' in page, f'{what} own account refused')
    check(act(player, 'explode')[0] == 400, 'unknown action refused')

    # The log: the panel's actions and the command line's.
    status, _, page, _ = web.get('/admin/log')
    check(status == 200 and all(w in page for w in ('disable', 'enable', 'signout', 'rename', 'grant', 'revoke',
                                                     'news', 'command line', ADMIN)),
          'admin log lists panel and command-line actions')
    page = web.get('/admin')[2]
    check('PLAYERPW1' not in page and ADMIN_PW not in page, 'no password on the admin page')

    # An admin session older than admin_hours: sign in again.
    with sqlite3.connect(work / 'accounts.sqlite3') as db:
        db.execute('UPDATE sessions SET created = created - 13 * 3600')
    status, headers, _, _ = web.get('/admin')
    check(status == 303 and headers['Location'] == '/login', 'old admin session must sign in again')
    web, status, _ = sign_in(ip, ADMIN, ADMIN_PW)
    csrf = web.csrf(web.get('/admin')[2])

    # Rate limit (last: it uses up the admin's bucket).
    statuses = [web.post('/admin/news', {'news': f'Message {n}', 'csrf': csrf})[0] for n in range(40)]
    check(statuses[0] == 303 and 429 in statuses, f'admin actions rate limited ({statuses.count(303)} allowed)')

    # Revoked on the command line: the panel is gone.
    check(cli('revoke', ADMIN)[0] == 0 and web.get('/admin')[0] == 404, 'admin.py revoke')


if __name__ == '__main__':
    sys.exit(main())
