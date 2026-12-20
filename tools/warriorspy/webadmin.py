# SPDX-License-Identifier: MIT
"""The website's admin panel, for accounts with the admin flag (admin.py
grants it): the online menus' news ticker (with a live preview), the
server's status and recent log, account search, disable / enable, rename,
force sign-out, grant / revoke admin, and the admin action log.

Same rules as the rest of the site (web.py): the session cookie, a CSRF
token on every form, Origin checks; plus an admin's session must be younger
than `admin_hours` (sign in again after that), admin actions are rate
limited per admin, every action is written to the admin log, and nobody can
revoke their own admin flag or disable their own account. Other accounts
get a 404 for every /admin page."""
import html
import logging
import platform
import time
import urllib.parse

from accounts import news_problem, web_nick_problem

log = logging.getLogger('warriorspy')

ADMIN_CSP = ("default-src 'none'; img-src 'self'; style-src 'self'; script-src 'self'; form-action 'self'; "
             "frame-ancestors 'none'; base-uri 'none'")
PAGE = 50  # accounts / log entries per page
DONE = {'news': 'The ticker message was saved. Players see it within a minute.',
        'rename': 'The account was renamed.', 'disable': 'The account was disabled and signed out.',
        'enable': 'The account was enabled.', 'signout': 'The account was signed out everywhere.',
        'grant': 'The account is now an admin.', 'revoke': 'The account is no longer an admin.'}
# Log lines the summary counts (substring of the message, label).
SUMMARY = [(' created from ', 'Accounts created'), ('website sign-in failed', 'Website sign-ins failed'),
           ('relay ', 'Relay sessions opened'), ('refused', 'Refusals (limits, clear-text, rate)'),
           ('admin ', 'Admin actions')]


def esc(value):
    return html.escape(str(value))


def stamp(t):
    return time.strftime('%Y-%m-%d %H:%M', time.gmtime(t)) + ' UTC' if t else '-'


def duration(seconds):
    seconds = int(seconds)
    days, rest = divmod(seconds, 86400)
    hours, rest = divmod(rest, 3600)
    return (f'{days} d ' if days else '') + f'{hours} h {rest // 60} min'


class AdminPages:
    """Mixed into web.Website (uses its session, csrf_ok, error, bucket and service)."""

    def admin_setup(self, section):
        self.admin_age = section.getint('admin_hours', fallback=12) * 3600
        self.admin_buckets = {}
        self.routes.update({
            ('GET', '/admin'): self.admin_home,
            ('POST', '/admin/news'): self.admin_news,
            ('GET', '/admin/accounts'): self.admin_accounts,
            ('GET', '/admin/account'): self.admin_account,
            ('POST', '/admin/account'): self.admin_action,
            ('GET', '/admin/log'): self.admin_log_page,
        })

    # --- access ---------------------------------------------------------

    def admin_session(self, request, post=False):
        """(row, None) for a signed-in admin, else (None, response)."""
        from web import Response
        row = self.session(request)
        if row is None:
            return None, Response.redirect('/login')
        if not row['admin']:
            return None, self.error(404, 'There is no such page.')
        if time.time() - row['opened'] > self.admin_age:
            # An old session (stolen cookie, shared computer): sign in again.
            self.accounts.close_session(bytes.fromhex(request.cookies.get(self.session_cookie, '')))
            response = Response.redirect('/login')
            self.cookie(response, self.session_cookie, '', 0)
            return None, response
        if post:
            if not self.csrf_ok(request, row['csrf'].hex()):
                return None, self.error(403, 'The form expired. Open the page again.')
            bucket = self.admin_buckets.get(row['id'])
            if bucket is None:
                rate = self.service.limits.admin_ops
                bucket = self.admin_buckets[row['id']] = self.bucket(rate, rate * 10)
            if not bucket.take():
                return None, self.error(429, 'Too many admin actions. Wait a moment and try again.')
        return row, None

    def admin_page(self, row, title, body, status=200):
        from web import Response, page
        response = Response(status, page(title, body, row['nick'], row['csrf'].hex(), admin=True,
                                         script='/static/admin.js'))
        response.csp = ADMIN_CSP
        return response

    def record(self, row, action, target=None, detail=''):
        self.accounts.log_admin(row['id'], action, target, detail)
        log.info('admin %d: %s%s%s', row['id'], action, f' account {target}' if target else '',
                 f' ({detail})' if detail and action != 'news' else f' ({len(detail)} characters)' if detail else '')

    @staticmethod
    def csrf_field(row):
        return f'<input type="hidden" name="csrf" value="{row["csrf"].hex()}">'

    # --- pages ----------------------------------------------------------

    def status_card(self):
        s = self.service.status()
        release, code = self.service.version
        rows = [('Up for', duration(time.time() - self.service.started)), ('Started', stamp(self.service.started)),
                ('Release', f'{release} (code {code}, Python {platform.python_version()})'),
                ('Connections', s['connections']), ('Signed in (accounts)', s['signed_in']),
                ('Online (Peer)', s['online']), ('Rooms', s['rooms']), ('Game listings', s['listings']),
                ('NAT sessions', s['nat']), ('Relay sessions', s['relays']), ('Accounts', s['accounts']),
                ('Website sessions', s['sessions'])]
        items = ''.join(f'<dt>{esc(k)}</dt><dd>{esc(v)}</dd>' for k, v in rows)
        return f'<section class="card" id="status"><h2>Server status</h2><dl>{items}</dl></section>'

    def log_card(self, lines=30):
        now = time.time()
        recent = [entry for entry in self.service.recent if now - entry[0] <= 86400]
        counts = [('Warnings', sum(1 for e in recent if e[1] == 'WARNING')),
                  ('Errors', sum(1 for e in recent if e[1] in ('ERROR', 'CRITICAL')))]
        for needle, label in SUMMARY:
            if needle == 'relay ':
                counts.append((label, sum(1 for e in recent if e[2].startswith('relay ') and ' opened ' in e[2])))
            else:
                counts.append((label, sum(1 for e in recent if needle in e[2])))
        summary = ''.join(f'<dt>{esc(k)}</dt><dd>{v}</dd>' for k, v in counts)
        tail = ''.join(f'<li class="{esc(level.lower())}"><span>{time.strftime("%H:%M:%S", time.gmtime(t))}</span> '
                       f'{esc(level)} {esc(message[:300])}</li>' for t, level, message in list(self.service.recent)[-lines:])
        return (f'<section class="card" id="log"><h2>Log, last 24 hours</h2><dl>{summary}</dl>'
                f'<h3>Newest lines</h3><ol class="logtail">{tail or "<li>(nothing logged yet)</li>"}</ol>'
                '<p class="hint">The full log: journalctl -u warriorspy, or /var/log/warriorspy/server.log.</p>'
                '</section>')

    def news_card(self, row, typed=None, error=''):
        from web import notice
        text = self.accounts.news() if typed is None else typed
        return f'''<section class="card" id="ticker">
<h2>News ticker</h2>
<p class="hint">Scrolls at the top of the game's online menus (sign-in, WarriorSpy lobby, game list). Players see
a change within a minute. Leave it empty to hide the ticker.</p>
{notice(error)}
<div class="ticker{'' if text else ' empty'}" aria-hidden="true"><span id="preview">{esc(text)}</span></div>
<form method="post" action="/admin/news">
{self.csrf_field(row)}
<label for="news">Message</label>
<input id="news" name="news" value="{esc(text)}" maxlength="200" autocomplete="off">
<p class="hint"><span id="count">{len(text)} / 200</span> characters. Letters, digits and common punctuation show in
the game; a character its font lacks shows as ?.</p>
<button>Save message</button>
</form>
</section>'''

    def admin_log_table(self, entries):
        if not entries:
            return '<p class="hint">No admin actions yet.</p>'
        body = ''
        for e in entries:
            who = esc(e['admin_nick']) if e['admin'] else 'command line'
            target = (f'<a href="/admin/account?id={e["target"]}">{esc(e["target_nick"] or e["target"])}</a>'
                      if e['target'] else '')
            body += (f'<tr><td>{stamp(e["time"])}</td><td>{who}</td><td>{esc(e["action"])}</td><td>{target}</td>'
                     f'<td>{esc(e["detail"])}</td></tr>')
        return ('<table><thead><tr><th>When</th><th>Admin</th><th>Action</th><th>Account</th><th>Detail</th></tr>'
                f'</thead><tbody>{body}</tbody></table>')

    async def admin_home(self, request):
        row, refused = self.admin_session(request)
        if refused:
            return refused
        from web import notice
        done = request.query.get('done', [''])[0]
        body = f'''<h1>Admin</h1>
{notice(DONE.get(done, ''), 'done')}
{self.news_card(row)}
{self.status_card()}
<section class="card" id="find">
<h2>Accounts</h2>
<form method="get" action="/admin/accounts" class="row">
<label for="q">Name or account number</label>
<input id="q" name="q" maxlength="30" autocomplete="off">
<button>Search</button>
</form>
<p class="hint"><a href="/admin/accounts">List every account</a></p>
</section>
<section class="card" id="actions">
<h2>Admin actions</h2>
{self.admin_log_table(self.accounts.admin_log(15))}
<p class="hint"><a href="/admin/log">The whole admin log</a></p>
</section>
{self.log_card()}'''
        return self.admin_page(row, 'Admin', body)

    async def admin_news(self, request):
        row, refused = self.admin_session(request, post=True)
        if refused:
            return refused
        from web import Response
        text = ' '.join(request.form.get('news', '').split())  # one line: no tabs, newlines or double spaces
        problem = news_problem(text)
        if problem:
            body = f'<h1>Admin</h1>{self.news_card(row, request.form.get("news", "")[:200], problem)}'
            return self.admin_page(row, 'Admin', body, 400)
        old = self.accounts.news()
        if text != old:
            self.accounts.set_news(text)
            self.record(row, 'news', None, text or '(empty: no ticker)')
        return Response.redirect('/admin?done=news')

    @staticmethod
    def flags(account):
        out = []
        if account['admin']:
            out.append('<span class="tag admin">admin</span>')
        if account['disabled']:
            out.append('<span class="tag off">disabled</span>')
        return ' '.join(out)

    async def admin_accounts(self, request):
        row, refused = self.admin_session(request)
        if refused:
            return refused
        query = request.query.get('q', [''])[0].strip()[:30]
        try:
            number = max(0, int(request.query.get('page', ['0'])[0]))
        except ValueError:
            number = 0
        rows, total = self.accounts.search(self.game, query, PAGE, number * PAGE)
        lines = ''.join(f'<tr><td>{a["id"]}</td><td><a href="/admin/account?id={a["id"]}">{esc(a["nick"])}</a></td>'
                        f'<td>{stamp(a["created"])}</td><td>{self.flags(a)}</td></tr>' for a in rows)
        pages = ''
        q = urllib.parse.quote(query)
        if number:
            pages += f'<a href="/admin/accounts?q={q}&amp;page={number - 1}">Newer</a> '
        if (number + 1) * PAGE < total:
            pages += f'<a href="/admin/accounts?q={q}&amp;page={number + 1}">Older</a>'
        body = f'''<h1>Accounts</h1>
<section class="card">
<form method="get" action="/admin/accounts" class="row">
<label for="q">Name or account number</label>
<input id="q" name="q" value="{esc(query)}" maxlength="30" autocomplete="off">
<button>Search</button>
</form>
<p class="hint">{total} account{'s' if total != 1 else ''}{' matching' if query else ''}.</p>
<table><thead><tr><th>Number</th><th>Username</th><th>Created</th><th></th></tr></thead><tbody>{lines}</tbody></table>
<p class="pages">{pages}</p>
</section>
<p><a href="/admin">Back to the admin page</a></p>'''
        return self.admin_page(row, 'Accounts', body)

    def target(self, value):
        try:
            account = self.accounts.get(int(value))
        except (TypeError, ValueError):
            return None
        return account if account is not None and account['game'] == self.game else None

    def account_body(self, row, account, done='', error=''):
        from web import notice
        csrf = self.csrf_field(row)
        connections = len(self.service.chat_writers.get(account['id'], ()))
        me = account['id'] == row['id']

        def action(name, label, note=''):
            return (f'<form method="post" action="/admin/account" class="inline">{csrf}'
                    f'<input type="hidden" name="id" value="{account["id"]}">'
                    f'<input type="hidden" name="do" value="{name}"><button>{esc(label)}</button></form>{note}')
        buttons = action('signout', 'Sign out everywhere')
        if not me:
            buttons += action('enable', 'Enable') if account['disabled'] else action('disable', 'Disable')
            buttons += action('revoke', 'Revoke admin') if account['admin'] else action('grant', 'Make admin')
        details = [('Account number', account['id']), ('Created', stamp(account['created'])),
                   ('Last name change', stamp(account['nick_changed'])),
                   ('Password changed', stamp(account['password_changed'])),
                   ('Admin', 'yes' if account['admin'] else 'no'),
                   ('Disabled', 'yes' if account['disabled'] else 'no'),
                   ('Game connections now', connections),
                   ('Friends and requests', self.accounts.friend_count(account['id']))]
        items = ''.join(f'<dt>{esc(k)}</dt><dd>{esc(v)}</dd>' for k, v in details)
        own = '<p class="hint">This is your account: you cannot disable it or revoke your own admin flag.</p>' \
            if me else ''
        return f'''<h1>{esc(account['nick'])} {self.flags(account)}</h1>
{notice(DONE.get(done, ''), 'done')}
{notice(error)}
<section class="card"><dl>{items}</dl></section>
<section class="card" id="manage"><h2>Manage</h2><div class="actions">{buttons}</div>{own}</section>
<section class="card" id="rename">
<h2>Rename</h2>
<form method="post" action="/admin/account">
{csrf}
<input type="hidden" name="id" value="{account['id']}">
<input type="hidden" name="do" value="rename">
<label for="nick">New username</label>
<input id="nick" name="nick" maxlength="16" required pattern="[A-Za-z][A-Za-z0-9]{{2,15}}" autocomplete="off">
<button>Rename</button>
<p class="hint">3 to 16 letters and digits, starting with a letter. The player's own 30-day rename cooldown is not
changed. A signed-in player keeps the old name until they sign in again.</p>
</form>
</section>
<p><a href="/admin/accounts">All accounts</a> &middot; <a href="/admin">Admin page</a></p>'''

    async def admin_account(self, request):
        row, refused = self.admin_session(request)
        if refused:
            return refused
        account = self.target(request.query.get('id', [''])[0])
        if account is None:
            return self.error(404, 'There is no such account.')
        return self.admin_page(row, account['nick'], self.account_body(row, account,
                                                                       request.query.get('done', [''])[0]))

    async def admin_action(self, request):
        row, refused = self.admin_session(request, post=True)
        if refused:
            return refused
        from web import Response
        account = self.target(request.form.get('id'))
        if account is None:
            return self.error(404, 'There is no such account.')
        what, aid = request.form.get('do', ''), account['id']
        problem = None
        if what in ('disable', 'revoke') and aid == row['id']:
            problem = 'You cannot do that to your own account.'
        elif what == 'disable':
            self.accounts.set_flag(aid, 'disabled', True)
            closed = self.service.sign_out(aid)
            self.record(row, 'disable', aid, f'{closed} game connection(s) closed')
        elif what == 'enable':
            self.accounts.set_flag(aid, 'disabled', False)
            self.record(row, 'enable', aid)
        elif what == 'signout':
            closed = self.service.sign_out(aid)
            self.record(row, 'signout', aid, f'{closed} game connection(s) closed')
        elif what in ('grant', 'revoke'):
            self.accounts.set_flag(aid, 'admin', what == 'grant')
            self.record(row, what, aid)
        elif what == 'rename':
            nick = request.form.get('nick', '').strip()
            problem = web_nick_problem(nick)
            if not problem and nick != account['nick'] and self.accounts.taken(self.game, nick, aid):
                problem = 'That username is taken.'
            if not problem and nick != account['nick']:
                if not self.accounts.rename(aid, nick, cooldown=False):
                    problem = 'That username is taken.'
                else:
                    self.record(row, 'rename', aid, f'{account["nick"]} -> {nick}')
        else:
            return self.error(400, 'Unknown action.')
        if problem:
            return self.admin_page(row, account['nick'], self.account_body(row, self.accounts.get(aid),
                                                                           error=problem), 400)
        return Response.redirect(f'/admin/account?id={aid}&done={what}')

    async def admin_log_page(self, request):
        row, refused = self.admin_session(request)
        if refused:
            return refused
        try:
            number = max(0, int(request.query.get('page', ['0'])[0]))
        except ValueError:
            number = 0
        total = self.accounts.admin_log_count()
        pages = ''
        if number:
            pages += f'<a href="/admin/log?page={number - 1}">Newer</a> '
        if (number + 1) * PAGE < total:
            pages += f'<a href="/admin/log?page={number + 1}">Older</a>'
        body = (f'<h1>Admin log</h1><section class="card">'
                f'{self.admin_log_table(self.accounts.admin_log(PAGE, number * PAGE))}'
                f'<p class="pages">{pages}</p></section><p><a href="/admin">Back to the admin page</a></p>')
        return self.admin_page(row, 'Admin log', body)
