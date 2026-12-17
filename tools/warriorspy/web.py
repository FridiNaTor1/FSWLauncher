# SPDX-License-Identifier: MIT
"""The WarriorSpy account website: home (how to play online), sign in, the
account page (change username, change password) and sign out.

Small server-rendered HTML on asyncio streams in the server's own process,
so it shares the account store, the sign-in lockout and the password
workers with the game services. It speaks plain HTTP on a loopback port;
the host's reverse proxy adds HTTPS (DEPLOY.md). Pages and handlers are
kept in one routing table so later pages (linked accounts, friends,
invites) are additions, not rewrites.

Security: session cookies are random 32-byte tokens (the database keeps a
hash), HttpOnly, SameSite=Strict and, behind HTTPS (secure = 1), Secure with
the __Host- prefix. Every form carries a CSRF token (the session's, or a
double-submit cookie on the sign-in form) and cross-site POSTs are refused
by Origin / Sec-Fetch-Site. Requests are rate limited per address and
sign-in failures share the game's lockout."""
import asyncio
import html
import ipaddress
import logging
from pathlib import Path
import secrets
import time
import urllib.parse

from accounts import LIMITED, SUSPENDED, web_nick_problem, web_password_problem
from webadmin import AdminPages

log = logging.getLogger('warriorspy')

STATIC = Path(__file__).resolve().with_name('static')
STATIC_TYPES = {'logo.png': 'image/png', 'icon.png': 'image/png', 'site.css': 'text/css; charset=utf-8',
                'admin.js': 'text/javascript; charset=utf-8'}
REASONS = {200: 'OK', 303: 'See Other', 400: 'Bad Request', 403: 'Forbidden', 404: 'Not Found',
           405: 'Method Not Allowed', 413: 'Payload Too Large', 429: 'Too Many Requests',
           431: 'Request Header Fields Too Large', 500: 'Internal Server Error'}
CSP = ("default-src 'none'; img-src 'self'; style-src 'self'; form-action 'self'; "
       "frame-ancestors 'none'; base-uri 'none'")
DONE = {'name': 'Your username was changed. Sign in to the game with the new name.',
        'password': 'Your password was changed. Other browsers were signed out.'}
LOCKED = 'Too many failed sign-ins. Wait ten minutes and try again.'
SUSPENDED_TEXT = 'This account is disabled.'
DAY = 86400


class Request:
    __slots__ = ('method', 'path', 'query', 'headers', 'cookies', 'form', 'ip')

    def __init__(self, method, target, headers, ip):
        self.method, self.headers, self.ip = method, headers, ip
        parts = urllib.parse.urlsplit(target)
        self.path, self.query = parts.path, urllib.parse.parse_qs(parts.query)
        self.cookies = {}
        for item in headers.get('cookie', '').split(';'):
            name, _, value = item.strip().partition('=')
            if name:
                self.cookies.setdefault(name, value)
        self.form = {}


class Response:
    def __init__(self, status=200, body=b'', kind='text/html; charset=utf-8', cache=False):
        self.status, self.body, self.kind, self.cache = status, body, kind, cache
        self.headers = []
        self.csp = CSP  # the admin pages also allow their own script

    @classmethod
    def redirect(cls, where):
        response = cls(303)
        response.headers.append(('Location', where))
        return response


def page(title, body, signed_in=None, csrf='', admin=False, script=None):
    """The shared layout. `signed_in`: the account's nickname, if any;
    `admin`: link the admin panel; `script`: a script of the site's own."""
    if signed_in is None:
        nav = '<a href="/login">Sign in</a>'
    else:
        nav = (('<a href="/admin">Admin</a>' if admin else '') + f'<a href="/account">{html.escape(signed_in)}</a>'
               f'<form method="post" action="/logout" class="inline">'
               f'<input type="hidden" name="csrf" value="{csrf}"><button class="link">Sign out</button></form>')
    return f'''<!DOCTYPE html>
<html lang="en">
<head>
<meta charset="utf-8">
<meta name="viewport" content="width=device-width, initial-scale=1">
<title>{html.escape(title)} - WarriorSpy</title>
<link rel="icon" href="/static/icon.png">
<link rel="stylesheet" href="/static/site.css">
{f'<script src="{script}" defer></script>' if script else ''}
</head>
<body>
<header><a href="/" class="home"><img src="/static/icon.png" alt="" width="32" height="32">WarriorSpy</a>
<nav>{nav}</nav></header>
<main>
{body}
</main>
<footer>WarriorSpy is the online service of the Full Spectrum Warrior native port. It is not affiliated with
the game's publishers or with GameSpy.</footer>
</body>
</html>
'''.encode('utf-8')


def notice(text, kind='error'):
    return f'<p class="notice {kind}" role="{"alert" if kind == "error" else "status"}">{html.escape(text)}</p>' \
        if text else ''


def when(stamp):
    return time.strftime('%d %B %Y', time.gmtime(stamp)).lstrip('0')


class Website(AdminPages):
    def __init__(self, service, section, secure_default, bucket, local):
        """`bucket`: the server's token bucket class; `local`: its LAN address test."""
        self.service, self.accounts = service, service.accounts
        self.bucket, self.local = bucket, local
        games = list(service.keys)
        self.game = section.get('game', games[0].decode()).encode()
        if self.game not in service.keys:
            raise ValueError('[web] game must be one of [games]')
        self.secure = section.getboolean('secure', fallback=secure_default)
        self.proxy = section.getboolean('proxy', fallback=False)
        self.origin = section.get('origin', '').rstrip('/')
        self.cooldown = section.getint('nick_cooldown_days', fallback=30) * DAY
        self.lifetime = section.getint('session_days', fallback=7) * DAY
        self.idle = section.getint('idle_hours', fallback=24) * 3600
        service.web_lifetime, service.web_idle = self.lifetime, self.idle
        rate = service.limits.web_requests
        self.rate, self.buckets = rate, {}
        prefix = '__Host-' if self.secure else ''
        self.session_cookie, self.csrf_cookie = prefix + 'wsid', prefix + 'wscsrf'
        self.routes = {
            ('GET', '/'): self.home,
            ('GET', '/login'): self.login_form,
            ('POST', '/login'): self.login,
            ('GET', '/account'): self.account,
            ('POST', '/account/name'): self.rename,
            ('POST', '/account/password'): self.change_password,
            ('POST', '/logout'): self.logout,
        }
        self.static = {name: (STATIC / name).read_bytes() for name in STATIC_TYPES}
        self.admin_setup(section)

    # --- HTTP -----------------------------------------------------------

    def client_ip(self, peer, headers):
        if self.proxy and peer and ipaddress.ip_address(peer).is_loopback:
            # The proxy sets X-Forwarded-For to the client's address (DEPLOY.md).
            forwarded = headers.get('x-forwarded-for', '').split(',')[-1].strip()
            try:
                return str(ipaddress.ip_address(forwarded))
            except ValueError:
                pass
        return peer

    async def handle(self, reader, writer):
        peer = (writer.get_extra_info('peername') or ('',))[0]
        try:
            response = await asyncio.wait_for(self.read_and_route(reader, peer), 20)
        except (asyncio.IncompleteReadError, asyncio.TimeoutError, ConnectionError, UnicodeError, ValueError):
            response = None
        except asyncio.LimitOverrunError:
            response = self.error(431, 'The request headers are too large.')
        except Exception:
            log.exception('website request failed')
            response = self.error(500, 'Something went wrong. Try again later.')
        try:
            if response is not None:
                writer.write(self.encode(response))
                await writer.drain()
        except (ConnectionError, OSError):
            pass
        finally:
            writer.close()

    async def read_and_route(self, reader, peer):
        head = await reader.readuntil(b'\r\n\r\n')
        lines = head.decode('latin-1').split('\r\n')
        method, target, version = lines[0].split(' ')
        if not version.startswith('HTTP/1.') or len(target) > 2048:
            return self.error(400, 'Bad request.')
        headers = {}
        for line in lines[1:]:
            if line:
                name, _, value = line.partition(':')
                headers[name.strip().lower()] = value.strip()
        ip = self.client_ip(peer, headers)
        if not self.service.allow_any and not self.local(ip):
            return None
        if not self.admit(ip):
            return self.error(429, 'Too many requests. Slow down and try again in a minute.')
        request = Request(method, target, headers, ip)
        if method == 'POST':
            length = int(headers.get('content-length', '0'))
            if not 0 <= length <= 4096:
                return self.error(413, 'The form is too large.')
            body = await reader.readexactly(length)
            request.form = {k: v[0] for k, v in urllib.parse.parse_qs(body.decode('utf-8'), max_num_fields=16).items()}
            if not self.same_origin(request):
                return self.error(403, 'This form was sent from another site.')
        if method == 'GET' and request.path.startswith('/static/'):
            name = request.path[8:]
            if name in self.static:
                return Response(200, self.static[name], STATIC_TYPES[name], cache=True)
        handler = self.routes.get((method, request.path))
        if handler is None:
            if any(path == request.path for _, path in self.routes):
                return self.error(405, 'That does not work here.')
            return self.error(404, 'There is no such page.')
        return await handler(request)

    def admit(self, ip):
        bucket = self.buckets.get(ip)
        if bucket is None:
            if len(self.buckets) > 65536:
                self.buckets.clear()
            bucket = self.buckets[ip] = self.bucket(self.rate, self.rate * 6)
        return bucket.take()

    def same_origin(self, request):
        """Browsers name the sending site; tools without these headers still
        need the form's CSRF token."""
        if request.headers.get('sec-fetch-site', 'same-origin') not in ('same-origin', 'none'):
            return False
        origin = request.headers.get('origin')
        if origin is None:
            return True
        expected = self.origin or ('https://' if self.secure else 'http://') + request.headers.get('host', '')
        return origin == expected

    def encode(self, response):
        headers = [('Content-Type', response.kind), ('Content-Length', str(len(response.body))),
                   ('Connection', 'close'), ('X-Content-Type-Options', 'nosniff'),
                   ('Referrer-Policy', 'same-origin'), ('X-Frame-Options', 'DENY'),
                   ('Content-Security-Policy', response.csp), ('Cross-Origin-Opener-Policy', 'same-origin'),
                   ('Cache-Control', 'public, max-age=86400' if response.cache else 'no-store')]
        if self.secure:
            headers.append(('Strict-Transport-Security', 'max-age=31536000'))
        headers += response.headers
        lines = [f'HTTP/1.1 {response.status} {REASONS[response.status]}'] + [f'{k}: {v}' for k, v in headers]
        return ('\r\n'.join(lines) + '\r\n\r\n').encode('latin-1') + response.body

    def error(self, status, text):
        return Response(status, page(REASONS[status], f'<h1>{REASONS[status]}</h1>{notice(text)}'
                                     '<p><a href="/">Back to the start page</a></p>'))

    def cookie(self, response, name, value, max_age):
        attributes = f'{name}={value}; Path=/; HttpOnly; SameSite=Strict; Max-Age={max_age}'
        response.headers.append(('Set-Cookie', attributes + ('; Secure' if self.secure else '')))

    # --- sessions -------------------------------------------------------

    def session(self, request):
        try:
            token = bytes.fromhex(request.cookies.get(self.session_cookie, ''))
        except ValueError:
            return None
        row = self.accounts.session(token, self.lifetime, self.idle)
        # A disabled account's sessions end (the admin panel's disable also deletes them).
        return None if row is None or row['disabled'] else row

    def csrf_ok(self, request, expected):
        supplied = request.form.get('csrf', '')
        return bool(expected) and secrets.compare_digest(supplied.encode(), expected.encode())

    def signed_in_page(self, row, title, body, status=200):
        return Response(status, page(title, body, row['nick'], row['csrf'].hex(), admin=bool(row['admin'])))

    # --- pages ----------------------------------------------------------

    async def home(self, request):
        row = self.session(request)
        start = ('<p><a class="button" href="/account">Your account</a></p>' if row else
                 '<p><a class="button" href="/login">Sign in</a></p>')
        body = f'''<section class="hero">
<img src="/static/logo.png" alt="WarriorSpy" width="720" height="443">
<p class="lead">The online service for Full Spectrum Warrior's two-player co-op: accounts, the game list,
chat in the lobby and a relay for players whose routers cannot connect directly.</p>
{start}
</section>
<section>
<h2>How to play online</h2>
<ol>
<li>In the game, choose <b>Multiplayer</b>, then the online option. Pick <b>Create Account</b> and enter a
username and a password with the on-screen keyboard. Your password is encrypted on the way here and is
never stored in readable form.</li>
<li>Sign in. Host a mission for a friend or join one from the list. Both of you need the same mission
installed.</li>
<li>Come back here to change your username or your password. Your progress, friends and history stay with
your account when the name changes.</li>
</ol>
</section>
<section>
<h2>Good to know</h2>
<ul>
<li>Co-op is for two players. The lobby shows whether your partner is connected directly, through your
router (UPnP) or through the relay.</li>
<li>Usernames have letters and digits only, because the game's keyboard has no other characters. Passwords
use capital letters and digits for the same reason.</li>
<li>After several wrong passwords, signing in is paused for ten minutes, in the game and here.</li>
</ul>
</section>'''
        if row:
            return self.signed_in_page(row, 'Home', body)
        return Response(200, page('Home', body))

    def login_page(self, request, error='', nick='', status=200):
        token = request.cookies.get(self.csrf_cookie, '')
        if len(token) != 32 or any(c not in '0123456789abcdef' for c in token):
            token = secrets.token_hex(16)
        body = f'''<section class="card narrow">
<h1>Sign in</h1>
{notice(error)}
<form method="post" action="/login">
<input type="hidden" name="csrf" value="{token}">
<label for="nick">Username</label>
<input id="nick" name="nick" value="{html.escape(nick)}" autocomplete="username" maxlength="30" required autofocus>
<label for="password">Password</label>
<input id="password" name="password" type="password" autocomplete="current-password" maxlength="30" required>
<button>Sign in</button>
</form>
<p class="hint">Use the username and password you chose in the game. No account yet? Create one in the game:
Multiplayer, then the online option, then Create Account.</p>
</section>'''
        response = Response(status, page('Sign in', body))
        self.cookie(response, self.csrf_cookie, token, 3600)
        return response

    async def login_form(self, request):
        if self.session(request):
            return Response.redirect('/account')
        return self.login_page(request)

    async def login(self, request):
        if not self.csrf_ok(request, request.cookies.get(self.csrf_cookie, '')):
            return self.login_page(request, 'The form expired. Please try again.', status=403)
        nick = request.form.get('nick', '').strip()
        password = request.form.get('password', '')
        if not nick or not password or len(nick) > 30 or len(password) > 30:
            return self.login_page(request, 'Enter your username and password.', nick, 400)
        try:
            candidates = [password.encode('ascii')]
        except UnicodeError:
            return self.login_page(request, 'Wrong username or password.', nick, 400)
        # The game's keyboard types capitals: accept the same password typed in lower case.
        if password.upper() != password:
            candidates.append(password.upper().encode('ascii'))
        status, row = await self.service.check_password(request.ip, self.game, nick, candidates)
        if row is None:
            message = LOCKED if status == LIMITED else SUSPENDED_TEXT if status == SUSPENDED else \
                'Wrong username or password.'
            if status != SUSPENDED:
                log.info('website sign-in failed from %s', request.ip)
            return self.login_page(request, message, nick, 429 if status == LIMITED else 403 if status == SUSPENDED
                                   else 400)
        token = self.accounts.open_session(row['id'], request.ip)
        log.info('account %d signed in on the website from %s', row['id'], request.ip)
        response = Response.redirect('/account')
        self.cookie(response, self.session_cookie, token.hex(), self.lifetime)
        self.cookie(response, self.csrf_cookie, '', 0)
        return response

    def account_page(self, row, error='', done='', section='', status=200, typed=''):
        now = int(time.time())
        since = when(row['created']) if row['created'] else 'before December 2026'
        next_change = row['nick_changed'] + self.cooldown
        csrf = row['csrf'].hex()
        if row['nick_changed'] and next_change > now:
            rename = (f'<p class="hint">You can choose a new username again on {when(next_change)}.</p>')
        else:
            rename = f'''<form method="post" action="/account/name">
<input type="hidden" name="csrf" value="{csrf}">
<label for="name">New username</label>
<input id="name" name="nick" value="{html.escape(typed)}" autocomplete="username" maxlength="16" required
 pattern="[A-Za-z][A-Za-z0-9]{{2,15}}">
<label for="name-password">Current password</label>
<input id="name-password" name="password" type="password" autocomplete="current-password" maxlength="30" required>
<button>Change username</button>
<p class="hint">3 to 16 letters and digits, starting with a letter. You can change it once every
{self.cooldown // DAY} days.</p>
</form>'''
        body = f'''<h1>Your account</h1>
{notice(DONE.get(done, ''), 'done')}
<section class="card">
<dl>
<dt>Username</dt><dd class="nick">{html.escape(row['nick'])}</dd>
<dt>Account number</dt><dd>{row['id']}</dd>
<dt>Member since</dt><dd>{since}</dd>
</dl>
</section>
<section class="card" id="name">
<h2>Change username</h2>
{notice(error) if section == 'name' else ''}
{rename}
</section>
<section class="card" id="password">
<h2>Change password</h2>
{notice(error) if section == 'password' else ''}
<form method="post" action="/account/password">
<input type="hidden" name="csrf" value="{csrf}">
<label for="current">Current password</label>
<input id="current" name="current" type="password" autocomplete="current-password" maxlength="30" required>
<label for="new">New password</label>
<input id="new" name="new" type="password" autocomplete="new-password" minlength="8" maxlength="16" required>
<label for="confirm">New password again</label>
<input id="confirm" name="confirm" type="password" autocomplete="new-password" minlength="8" maxlength="16" required>
<button>Change password</button>
<p class="hint">8 to 16 letters and digits. Letters are stored as capitals, as the game's keyboard types
them.</p>
</form>
</section>'''
        return self.signed_in_page(row, 'Your account', body, status)

    async def account(self, request):
        row = self.session(request)
        if row is None:
            return Response.redirect('/login')
        return self.account_page(row, done=request.query.get('done', [''])[0])

    async def authorised(self, request):
        """The session row for a POST from a signed-in page, or a response."""
        row = self.session(request)
        if row is None:
            return None, Response.redirect('/login')
        if not self.csrf_ok(request, row['csrf'].hex()):
            return None, self.error(403, 'The form expired. Open the page again.')
        return row, None

    async def current_password(self, request, row, field):
        password = request.form.get(field, '')
        try:
            candidates = [password.encode('ascii')] + (
                [password.upper().encode('ascii')] if password.upper() != password else [])
        except UnicodeError:
            candidates = [b'\0']
        status, checked = await self.service.check_password(request.ip, self.game, row['nick'], candidates)
        if checked is None:
            return LOCKED if status == LIMITED else 'The current password is wrong.'
        return None

    async def rename(self, request):
        row, refused = await self.authorised(request)
        if refused:
            return refused
        nick = request.form.get('nick', '').strip()
        problem = web_nick_problem(nick)
        if not problem and row['nick_changed'] and row['nick_changed'] + self.cooldown > time.time():
            problem = 'You changed your username recently.'
        if not problem and self.accounts.taken(self.game, nick, row['id']):
            problem = 'That username is taken.'
        if not problem:
            problem = await self.current_password(request, row, 'password')
        if not problem and not self.accounts.rename(row['id'], nick):
            problem = 'That username is taken.'
        if problem:
            return self.account_page(self.session(request) or row, problem, section='name', status=400,
                                     typed=nick[:16])
        log.info('account %d renamed on the website', row['id'])
        return Response.redirect('/account?done=name')

    async def change_password(self, request):
        row, refused = await self.authorised(request)
        if refused:
            return refused
        new = request.form.get('new', '').upper()
        problem = None
        if new != request.form.get('confirm', '').upper():
            problem = 'The new passwords do not match.'
        if not problem:
            problem = web_password_problem(new, row['nick'])
        if not problem:
            problem = await self.current_password(request, row, 'current')
        if problem:
            return self.account_page(self.session(request) or row, problem, section='password', status=400)
        salt, kind, verifier = await self.service.work(self.accounts.verifier, new.encode('ascii'))
        self.accounts.set_password(row['id'], salt, kind, verifier)
        # Sign out every other browser, then give this one a fresh session.
        self.accounts.close_sessions(row['id'])
        token = self.accounts.open_session(row['id'], request.ip)
        log.info('account %d password changed on the website', row['id'])
        response = Response.redirect('/account?done=password')
        self.cookie(response, self.session_cookie, token.hex(), self.lifetime)
        return response

    async def logout(self, request):
        row, refused = await self.authorised(request)
        if refused:
            return refused
        try:
            self.accounts.close_session(bytes.fromhex(request.cookies.get(self.session_cookie, '')))
        except ValueError:
            pass
        response = Response.redirect('/')
        self.cookie(response, self.session_cookie, '', 0)
        return response

