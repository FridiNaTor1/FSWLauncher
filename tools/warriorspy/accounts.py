# SPDX-License-Identifier: MIT
"""The WarriorSpy account store (SQLite), shared by the game services and the
website.

An account has a stable numeric id (the profile id the game sees) and a
nickname that may change. Everything that belongs to an account refers to
the id, never to the nickname. Passwords are kept as salted scrypt
verifiers with the scheme and cost stored per account, so the cost can be
raised and old accounts are rehashed at their next sign-in. Schema versions
follow PRAGMA user_version; see notes/WARRIORSPY.md "Accounts" (schema 3
adds the friends list and game invites, schema 4 the cross-save slot, schema
5 the admin and disabled flags, server settings (the online menus' news
ticker) and the admin action log; linked accounts are planned)."""
import hashlib
import hmac
import re
import secrets
import sqlite3
import time
import unicodedata
import zlib

# Version 1 (before the website): accounts(id, game, nick, salt, verifier),
# verifier = scrypt(md5 hex of the password, N=2^14, r=8, p=1).
LEGACY = 'md5-scrypt$14$8$1'
SCHEMA = 5

# Friend relations (schema 3), one row per direction: REQUEST account asked
# other, FRIEND both rows exist, BLOCK account refuses requests and invites
# from other (CLiveFriends::RejectRequest(.., true), the permanent reject).
REQUEST, FRIEND, BLOCK = 1, 2, 3
# The PAL friends list holds 100 entries (CUIFriendsManager 0x1d8a78: entries
# of 0x38 bytes, the loops stop at 100): friends and requests both ways.
MAX_FRIENDS = 100

# Account channel reply status (server.py, fsw/network/account.cpp).
# SUSPENDED: an administrator disabled the account (schema 5).
OK, BAD_REQUEST, DENIED, TAKEN, LIMITED, FULL, DISABLED, TOO_LARGE, EMPTY, SUSPENDED = range(10)
# UPDATE_REQUIRED: the game's version is older than the server's minimum (versions.py); only sent to builds that
# sent their version (older builds do not know the status and get DISABLED).
UPDATE_REQUIRED = 10

# The scrolling text at the top of the game's online menus (server setting
# 'news'; an empty text hides the ticker). Seeded once; admins change it.
DEFAULT_NEWS = 'Also Check out our website! at warriorspy.fridinator.fo'
NEWS_LIMIT = 200  # characters, at most twice as many bytes in UTF-8 (the account channel's reply)

# Nicknames the server accepts from the game (the Peer NICK syntax).
GAME_NICK = re.compile(r'[a-zA-Z0-9_\[\]`^{}|-]{1,30}')
# Nicknames chosen on the website: the game's keyboard has letters and digits
# and its name field holds 16 characters. fswps2<digits> are guest names.
WEB_NICK = re.compile(r'[A-Za-z][A-Za-z0-9]{2,15}')
GUEST = re.compile(r'fswps2[0-9]*', re.IGNORECASE)
# New passwords on the website: what the game's keyboard can type (capital
# letters and digits) and what its sign-in field holds (16 characters).
WEB_PASSWORD = re.compile(r'[A-Z0-9]{8,16}')
COMMON = {'PASSWORD', '12345678', '123456789', '1234567890', '87654321', 'QWERTYUI', 'QWERTYUIOP',
          'ABCDEFGH', '11111111', '00000000', 'PASSWORD1', 'ABC12345', '12341234', 'WARRIORSPY',
          'FULLSPECTRUM', 'FSWPASSWORD', 'IDKFA', 'LETMEIN1', 'ILOVEYOU', 'ZAQ12WSX'}


def scheme(cost):
    return f'scrypt${cost}$8$2'


def derive(password, salt, kind, digested=False):
    """The verifier of `password` (bytes) under the scheme name `kind`.
    `digested`: the password is already the original's MD5 hex digest."""
    name, log_n, r, p = kind.split('$')
    log_n, r, p = int(log_n), int(r), int(p)
    if name == 'md5-scrypt' and not digested:
        password = hashlib.md5(password, usedforsecurity=False).hexdigest().encode('ascii')
    elif name != 'scrypt':
        raise ValueError(f'Unknown password scheme {kind}')
    return hashlib.scrypt(password, salt=salt, n=1 << log_n, r=r, p=p, maxmem=(1 << log_n) * r * 128 * 2 + (1 << 20))


def web_password_problem(password, nick):
    """None when `password` (already in capitals) is acceptable."""
    if not WEB_PASSWORD.fullmatch(password):
        return 'Use 8 to 16 letters and digits (the game\'s keyboard has no other characters).'
    if nick.upper() in password or password in COMMON or len(set(password)) < 4:
        return 'Choose a less predictable password.'
    return None


def news_problem(text):
    """None when `text` (already stripped) can be the ticker message."""
    if len(text) > NEWS_LIMIT or len(text.encode('utf-8')) > 2 * NEWS_LIMIT:
        return f'Use at most {NEWS_LIMIT} characters.'
    if any(unicodedata.category(c)[0] in 'CZ' and c != ' ' for c in text):
        return 'Use one line of text without control characters.'
    return None


def web_nick_problem(nick):
    if not WEB_NICK.fullmatch(nick):
        return 'Use 3 to 16 letters and digits, starting with a letter.'
    if GUEST.match(nick):
        return 'Names starting with FSWPS2 are reserved for guests.'
    return None


def cloud_unpack(packed, size, sha):
    """A stored cross-save slot back to its bundle; ValueError when it does not match its size / SHA-256."""
    data = zlib.decompress(packed)
    if len(data) != size or hashlib.sha256(data).digest() != sha:
        raise ValueError('stored cross-save is damaged')
    return data


class Accounts:
    def __init__(self, path, cost=16):
        self.cost = cost
        self.db = sqlite3.connect(path)
        self.db.row_factory = sqlite3.Row
        self.db.execute('PRAGMA foreign_keys = ON')
        self.migrate()

    def migrate(self):
        version, = self.db.execute('PRAGMA user_version').fetchone()
        with self.db:
            self.db.execute('''CREATE TABLE IF NOT EXISTS accounts (
                id INTEGER PRIMARY KEY, game BLOB, nick TEXT COLLATE NOCASE,
                salt BLOB, verifier BLOB, UNIQUE(game,nick))''')
            if version < 2:
                # Stable ids stay; the scheme lets every verifier carry its own cost.
                columns = {row[1] for row in self.db.execute('PRAGMA table_info(accounts)')}
                for name, kind in (('scheme', f"TEXT NOT NULL DEFAULT '{LEGACY}'"),
                                   ('created', 'INTEGER NOT NULL DEFAULT 0'),
                                   ('nick_changed', 'INTEGER NOT NULL DEFAULT 0'),
                                   ('password_changed', 'INTEGER NOT NULL DEFAULT 0'),
                                   ('email', 'TEXT')):  # reserved: no email is asked for yet
                    if name not in columns:
                        self.db.execute(f'ALTER TABLE accounts ADD COLUMN {name} {kind}')
                self.db.execute('''CREATE TABLE IF NOT EXISTS sessions (
                    id BLOB PRIMARY KEY, account INTEGER NOT NULL REFERENCES accounts(id) ON DELETE CASCADE,
                    csrf BLOB NOT NULL, created INTEGER NOT NULL, seen INTEGER NOT NULL, ip TEXT)''')
                self.db.execute('CREATE INDEX IF NOT EXISTS sessions_account ON sessions(account)')
            if version < 3:
                self.db.execute('''CREATE TABLE IF NOT EXISTS friends (
                    account INTEGER NOT NULL REFERENCES accounts(id) ON DELETE CASCADE,
                    other INTEGER NOT NULL REFERENCES accounts(id) ON DELETE CASCADE,
                    state INTEGER NOT NULL, since INTEGER NOT NULL, PRIMARY KEY(account, other))''')
                self.db.execute('CREATE INDEX IF NOT EXISTS friends_other ON friends(other)')
                # A game invite: `account` asked `other` into staging room `room`;
                # the token lets the invitee into a private room until `expires`.
                self.db.execute('''CREATE TABLE IF NOT EXISTS invites (
                    token BLOB PRIMARY KEY,
                    account INTEGER NOT NULL REFERENCES accounts(id) ON DELETE CASCADE,
                    other INTEGER NOT NULL REFERENCES accounts(id) ON DELETE CASCADE,
                    room TEXT NOT NULL, expires INTEGER NOT NULL, answer INTEGER NOT NULL DEFAULT 0,
                    UNIQUE(account, other))''')
            if version < 4:
                # Cross-save (schema 4): one profile bundle per account, zlib-compressed; `sha` is the SHA-256 of
                # the uncompressed bundle the client sent and checks again after a download.
                self.db.execute('''CREATE TABLE IF NOT EXISTS cloud (
                    account INTEGER PRIMARY KEY REFERENCES accounts(id) ON DELETE CASCADE,
                    data BLOB NOT NULL, size INTEGER NOT NULL, sha BLOB NOT NULL, uploaded INTEGER NOT NULL,
                    saved INTEGER NOT NULL, platform TEXT NOT NULL, version TEXT NOT NULL, profile TEXT NOT NULL)''')
            # Schema 5, on every start: each step is idempotent, so a database an
            # older release marked as an older schema again (install.sh --rollback)
            # upgrades cleanly and keeps its rows.
            columns = {row[1] for row in self.db.execute('PRAGMA table_info(accounts)')}
            for name in ('admin', 'disabled'):
                if name not in columns:
                    self.db.execute(f'ALTER TABLE accounts ADD COLUMN {name} INTEGER NOT NULL DEFAULT 0')
            self.db.execute('CREATE TABLE IF NOT EXISTS settings (key TEXT PRIMARY KEY, value TEXT NOT NULL)')
            self.db.execute("INSERT OR IGNORE INTO settings VALUES('news', ?)", (DEFAULT_NEWS,))
            # Admin actions (website and admin.py; admin 0 is the command line).
            self.db.execute('CREATE TABLE IF NOT EXISTS admin_log (id INTEGER PRIMARY KEY, time INTEGER NOT NULL, '
                            'admin INTEGER NOT NULL, action TEXT NOT NULL, target INTEGER, '
                            "detail TEXT NOT NULL DEFAULT '')")
            if version < SCHEMA:
                self.db.execute(f'PRAGMA user_version = {SCHEMA}')

    def count(self):
        return self.db.execute('SELECT COUNT(*) FROM accounts').fetchone()[0]

    def find(self, game, nick):
        return self.db.execute('SELECT * FROM accounts WHERE game=? AND nick=?', (game, nick)).fetchone()

    def get(self, account):
        return self.db.execute('SELECT * FROM accounts WHERE id=?', (account,)).fetchone()

    def taken(self, game, nick, account=None):
        row = self.find(game, nick)
        return row is not None and row['id'] != account

    # Password work runs off the event loop; the database writes stay on it.
    def verifier(self, password, legacy=False):
        """(salt, scheme, verifier) for a new password (bytes)."""
        salt = secrets.token_bytes(16)
        kind = LEGACY if legacy else scheme(self.cost)
        return salt, kind, derive(password, salt, kind)

    def create(self, game, nick, salt, kind, verifier):
        """The new account id, or None when the nickname is taken."""
        now = int(time.time())
        try:
            with self.db:
                row = self.db.execute('INSERT INTO accounts(game,nick,salt,verifier,scheme,created,password_changed) '
                                      'VALUES(?,?,?,?,?,?,?)', (game, nick, salt, verifier, kind, now, now))
            return row.lastrowid
        except sqlite3.IntegrityError:
            return None

    @staticmethod
    def matches(row, password, digested=False):
        """Check `password` (bytes) against a row; runs in a worker thread."""
        return hmac.compare_digest(derive(password, row['salt'], row['scheme'], digested), row['verifier'])

    def needs_rehash(self, row):
        return row['scheme'] != scheme(self.cost)

    def set_password(self, account, salt, kind, verifier, changed=True):
        with self.db:
            if changed:
                self.db.execute('UPDATE accounts SET salt=?, verifier=?, scheme=?, password_changed=? WHERE id=?',
                                (salt, verifier, kind, int(time.time()), account))
            else:
                self.db.execute('UPDATE accounts SET salt=?, verifier=?, scheme=? WHERE id=?',
                                (salt, verifier, kind, account))

    def rename(self, account, nick, cooldown=True):
        """False when another account of the same game has the name.
        `cooldown`: the player's own change (an admin's keeps the date)."""
        try:
            with self.db:
                if cooldown:
                    self.db.execute('UPDATE accounts SET nick=?, nick_changed=? WHERE id=?',
                                    (nick, int(time.time()), account))
                else:
                    self.db.execute('UPDATE accounts SET nick=? WHERE id=?', (nick, account))
            return True
        except sqlite3.IntegrityError:
            return False

    # Website sessions: the cookie holds a random token, the table its hash.
    def open_session(self, account, ip):
        token, csrf = secrets.token_bytes(32), secrets.token_bytes(32)
        now = int(time.time())
        with self.db:
            self.db.execute('INSERT INTO sessions(id,account,csrf,created,seen,ip) VALUES(?,?,?,?,?,?)',
                            (hashlib.sha256(token).digest(), account, csrf, now, now, ip))
        return token

    def session(self, token, lifetime, idle):
        """The session row joined with its account, or None when unknown or expired."""
        if not token or len(token) != 32:
            return None
        key = hashlib.sha256(token).digest()
        row = self.db.execute('SELECT sessions.id AS sid, sessions.csrf, sessions.created AS opened, sessions.seen, '
                              'accounts.* FROM sessions JOIN accounts ON accounts.id = sessions.account '
                              'WHERE sessions.id=?', (key,)).fetchone()
        now = int(time.time())
        if row is None:
            return None
        if now - row['opened'] > lifetime or now - row['seen'] > idle:
            self.close_session(token)
            return None
        if now - row['seen'] >= 60:
            with self.db:
                self.db.execute('UPDATE sessions SET seen=? WHERE id=?', (now, key))
        return row

    def close_session(self, token):
        with self.db:
            self.db.execute('DELETE FROM sessions WHERE id=?', (hashlib.sha256(token).digest(),))

    def close_sessions(self, account):
        with self.db:
            self.db.execute('DELETE FROM sessions WHERE account=?', (account,))

    def expire_sessions(self, lifetime, idle):
        now = int(time.time())
        with self.db:
            self.db.execute('DELETE FROM sessions WHERE created < ? OR seen < ?', (now - lifetime, now - idle))

    # Friends (schema 3). Every call takes account ids of the same game.
    def relation(self, account, other):
        row = self.db.execute('SELECT state FROM friends WHERE account=? AND other=?', (account, other)).fetchone()
        return row[0] if row else 0

    def friend_count(self, account):
        """Entries on the account's list: friends and requests either way."""
        return self.db.execute('SELECT COUNT(*) FROM (SELECT other FROM friends WHERE account=? AND state IN (?,?) '
                               'UNION SELECT account FROM friends WHERE other=? AND state=?)',
                               (account, REQUEST, FRIEND, account, REQUEST)).fetchone()[0]

    def friend_list(self, account):
        """[(id, nick, relation)] with relation 'friend', 'sent' or 'received',
        oldest first (the order entries were added). Blocked players are not listed."""
        rows = self.db.execute(
            'SELECT a.id, a.nick, f.state, f.since, 0 AS incoming FROM friends f JOIN accounts a ON a.id = f.other '
            'WHERE f.account=? AND f.state IN (?,?) '
            'UNION ALL SELECT a.id, a.nick, f.state, f.since, 1 FROM friends f JOIN accounts a ON a.id = f.account '
            'WHERE f.other=? AND f.state=? AND NOT EXISTS (SELECT 1 FROM friends b WHERE b.account=? '
            'AND b.other=f.account AND b.state=?) ORDER BY 4, 1', (account, REQUEST, FRIEND, account, REQUEST,
                                                               account, BLOCK)).fetchall()
        out = []
        for row in rows:
            kind = 'friend' if row['state'] == FRIEND else 'received' if row['incoming'] else 'sent'
            out.append((row['id'], row['nick'], kind))
        return out

    def watchers(self, account):
        """Accounts whose list shows `account` (to refresh when it changes)."""
        return [row[0] for row in self.db.execute(
            'SELECT other FROM friends WHERE account=? AND state IN (?,?) UNION '
            'SELECT account FROM friends WHERE other=? AND state IN (?,?)',
            (account, REQUEST, FRIEND, account, REQUEST, FRIEND))]

    def request_friend(self, account, other):
        """'ok', 'friends' (the other side had asked first: now friends),
        'blocked', 'full' or 'self'."""
        if account == other:
            return 'self'
        mine, theirs = self.relation(account, other), self.relation(other, account)
        if mine == FRIEND:
            return 'ok'
        if theirs == BLOCK or mine == BLOCK:
            return 'blocked'
        now = int(time.time())
        if theirs == REQUEST:
            with self.db:
                self.db.execute('INSERT OR REPLACE INTO friends VALUES(?,?,?,?)', (account, other, FRIEND, now))
                self.db.execute('INSERT OR REPLACE INTO friends VALUES(?,?,?,?)', (other, account, FRIEND, now))
            return 'friends'
        if mine == REQUEST:
            return 'ok'
        if self.friend_count(account) >= MAX_FRIENDS or self.friend_count(other) >= MAX_FRIENDS:
            return 'full'
        with self.db:
            self.db.execute('INSERT INTO friends VALUES(?,?,?,?)', (account, other, REQUEST, now))
        return 'ok'

    def accept_friend(self, account, other):
        if self.relation(other, account) != REQUEST:
            return False
        now = int(time.time())
        with self.db:
            self.db.execute('INSERT OR REPLACE INTO friends VALUES(?,?,?,?)', (account, other, FRIEND, now))
            self.db.execute('INSERT OR REPLACE INTO friends VALUES(?,?,?,?)', (other, account, FRIEND, now))
        return True

    def reject_friend(self, account, other, block=False):
        """Decline `other`'s request; `block` also refuses its future requests
        and invites. Blocking works on any listed player (and ends a friendship)."""
        if not block and self.relation(other, account) != REQUEST:
            return False
        with self.db:
            self.db.execute('DELETE FROM friends WHERE account=? AND other=? AND state IN (?,?)',
                            (other, account, REQUEST, FRIEND))
            self.db.execute('DELETE FROM invites WHERE (account=? AND other=?) OR (account=? AND other=?)',
                            (account, other, other, account))
            if block:
                self.db.execute('INSERT OR REPLACE INTO friends VALUES(?,?,?,?)',
                                (account, other, BLOCK, int(time.time())))
        return True

    def remove_friend(self, account, other):
        """Withdraw a sent request or end a friendship (both directions)."""
        mine = self.relation(account, other)
        if mine not in (REQUEST, FRIEND):
            return False
        with self.db:
            self.db.execute('DELETE FROM friends WHERE account=? AND other=? AND state IN (?,?)',
                            (account, other, REQUEST, FRIEND))
            if mine == FRIEND:
                self.db.execute('DELETE FROM friends WHERE account=? AND other=? AND state=?',
                                (other, account, FRIEND))
            self.db.execute('DELETE FROM invites WHERE (account=? AND other=?) OR (account=? AND other=?)',
                            (account, other, other, account))
        return True

    # Game invites: one per (inviter, invitee); a new one replaces the old.
    def invite(self, account, other, room, seconds):
        if self.relation(account, other) != FRIEND or self.relation(other, account) == BLOCK:
            return None
        token = secrets.token_bytes(12)
        with self.db:
            self.db.execute('INSERT OR REPLACE INTO invites(token,account,other,room,expires,answer) '
                            'VALUES(?,?,?,?,?,0)', (token, account, other, room, int(time.time()) + seconds))
        return token

    def revoke_invite(self, account, other):
        with self.db:
            return self.db.execute('DELETE FROM invites WHERE account=? AND other=?', (account, other)).rowcount > 0

    def revoke_invites(self, account):
        """Every invite `account` sent (its room closed); the invitees."""
        others = [row[0] for row in self.db.execute('SELECT other FROM invites WHERE account=?', (account,))]
        with self.db:
            self.db.execute('DELETE FROM invites WHERE account=?', (account,))
        return others

    def invites_for(self, account):
        """Live invites touching `account`: (inviter, invitee, room, answer, token)."""
        now = int(time.time())
        with self.db:
            self.db.execute('DELETE FROM invites WHERE expires < ?', (now,))
        return [tuple(row) for row in self.db.execute(
            'SELECT account, other, room, answer, token FROM invites WHERE account=? OR other=?', (account, account))]

    def answer_invite(self, account, inviter, accept):
        """The invite's (room, token) when it is still valid, else None."""
        row = self.db.execute('SELECT room, token FROM invites WHERE account=? AND other=? AND expires >= ?',
                              (inviter, account, int(time.time()))).fetchone()
        if row is None:
            return None
        with self.db:
            self.db.execute('UPDATE invites SET answer=? WHERE account=? AND other=?',
                            (1 if accept else 2, inviter, account))
        return row['room'], row['token']

    def invite_token(self, token, account, room):
        """True when `token` invites `account` into `room` and has not expired."""
        row = self.db.execute('SELECT 1 FROM invites WHERE token=? AND other=? AND room=? AND expires >= ?',
                              (token, account, room, int(time.time()))).fetchone()
        return row is not None

    def session_count(self):
        return self.db.execute('SELECT COUNT(*) FROM sessions').fetchone()[0]

    # Server settings and administration (schema 5).
    def news(self):
        row = self.db.execute("SELECT value FROM settings WHERE key='news'").fetchone()
        return row[0] if row else ''

    def set_news(self, text):
        with self.db:
            self.db.execute("INSERT OR REPLACE INTO settings VALUES('news', ?)", (text,))

    def set_flag(self, account, name, value):
        """Set the `admin` or `disabled` flag; False for an unknown account."""
        if name not in ('admin', 'disabled'):
            raise ValueError(name)
        with self.db:
            return self.db.execute(f'UPDATE accounts SET {name}=? WHERE id=?',
                                   (1 if value else 0, account)).rowcount > 0

    def admins(self):
        return self.db.execute('SELECT * FROM accounts WHERE admin=1 ORDER BY id').fetchall()

    def search(self, game, query, limit=50, offset=0):
        """(rows, total): the accounts whose name contains `query` or whose
        id is `query`, newest first; an empty query lists every account."""
        query = query.strip()
        escaped = '%' + query.replace('\\', '\\\\').replace('%', '\\%').replace('_', '\\_') + '%'
        where, args = "game=? AND nick LIKE ? ESCAPE '\\'", [game, escaped]
        if query.isdigit() and len(query) <= 18:
            where = "game=? AND (nick LIKE ? ESCAPE '\\' OR id=?)"
            args.append(int(query))
        total = self.db.execute(f'SELECT COUNT(*) FROM accounts WHERE {where}', args).fetchone()[0]
        rows = self.db.execute(f'SELECT * FROM accounts WHERE {where} ORDER BY id DESC LIMIT ? OFFSET ?',
                               args + [limit, offset]).fetchall()
        return rows, total

    def log_admin(self, admin, action, target=None, detail=''):
        with self.db:
            self.db.execute('INSERT INTO admin_log(time,admin,action,target,detail) VALUES(?,?,?,?,?)',
                            (int(time.time()), admin, action, target, detail))

    def admin_log(self, limit=50, offset=0):
        """Newest first, with the admin's and the target's current names."""
        return self.db.execute(
            'SELECT l.*, a.nick AS admin_nick, t.nick AS target_nick FROM admin_log l '
            'LEFT JOIN accounts a ON a.id = l.admin LEFT JOIN accounts t ON t.id = l.target '
            'ORDER BY l.id DESC LIMIT ? OFFSET ?', (limit, offset)).fetchall()

    def admin_log_count(self):
        return self.db.execute('SELECT COUNT(*) FROM admin_log').fetchone()[0]

    # Cross-save (schema 4): one slot per account.
    def cloud_info(self, account):
        """(size, sha, uploaded, platform, version, profile, saved, stored bytes) or None."""
        row = self.db.execute('SELECT size, sha, uploaded, platform, version, profile, saved, length(data) '
                              'FROM cloud WHERE account=?', (account,)).fetchone()
        return tuple(row) if row else None

    def cloud_get(self, account):
        """The uncompressed bundle (checked against its SHA-256) or None."""
        row = self.cloud_raw(account)
        return None if row is None else cloud_unpack(*row)

    def cloud_raw(self, account):
        """(compressed data, size, sha) or None; cloud_unpack() may run on another thread."""
        row = self.db.execute('SELECT data, size, sha FROM cloud WHERE account=?', (account,)).fetchone()
        return (row['data'], row['size'], row['sha']) if row else None

    def cloud_put(self, account, data, platform, version, profile, saved, packed=None):
        """Store `data` compressed (`packed`: zlib.compress(data, 9) made elsewhere), replacing the account's
        slot. Returns the stored (compressed) size."""
        if packed is None:
            packed = zlib.compress(data, 9)
        with self.db:
            self.db.execute('INSERT OR REPLACE INTO cloud(account,data,size,sha,uploaded,saved,platform,version,profile) '
                            'VALUES(?,?,?,?,?,?,?,?,?)', (account, packed, len(data), hashlib.sha256(data).digest(),
                                                         int(time.time()), saved, platform, version, profile))
        return len(packed)

    def cloud_delete(self, account):
        with self.db:
            return self.db.execute('DELETE FROM cloud WHERE account=?', (account,)).rowcount > 0

    def cloud_total(self):
        """Compressed bytes stored for all accounts."""
        return self.db.execute('SELECT COALESCE(SUM(length(data)), 0) FROM cloud').fetchone()[0]
