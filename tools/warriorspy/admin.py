#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""WarriorSpy administration on the server's own machine: accounts and the
admin flag (the website's admin panel is for accounts with that flag).

  admin.py CONFIG create NICK        a new account; the password is asked twice
                                     (or read as one line from stdin when it is
                                     not a terminal), never taken from the
                                     command line and never logged
  admin.py CONFIG password NICK      set a new password the same way
  admin.py CONFIG grant NICK         give NICK the admin flag
  admin.py CONFIG revoke NICK        take it away
  admin.py CONFIG list               the admins
  admin.py CONFIG news               print the online menus' ticker message
  admin.py CONFIG news --set         set it from one line of stdin (empty: no ticker)

CONFIG is the server's ini (/etc/warriorspy/server.ini on an installed
server; run as root there). The running server sees the changes at once.
Usernames and passwords follow the website's rules: 3 to 16 letters and
digits starting with a letter; passwords 8 to 16 letters and digits, stored
in capitals as the game's keyboard types them. Every change is written to
the admin log the panel shows (as "command line")."""
import argparse
import configparser
import getpass
from pathlib import Path
import sys

HERE = Path(__file__).resolve().parent
sys.path.insert(0, str(HERE))
from accounts import Accounts, news_problem, web_nick_problem, web_password_problem  # noqa: E402

CLI = 0  # the admin log's "admin" for this tool


def fail(message):
    print(message, file=sys.stderr)
    sys.exit(1)


def open_store(path):
    config = configparser.ConfigParser(interpolation=None)
    if not config.read(path):
        fail(f'Cannot read {path}')
    database = config.get('server', 'database', fallback='accounts.sqlite3')
    if not Path(database).is_absolute():
        database = str(Path(path).resolve().parent / database)
    games = [name for name, value in config['games'].items() if value] if config.has_section('games') else []
    game = config.get('web', 'game', fallback=games[0] if games else '')
    if not game:
        fail('The config has no [games] entry.')
    return Accounts(database, config.getint('server', 'password_cost', fallback=16)), game.encode()


def read_password(nick):
    if sys.stdin.isatty():
        first = getpass.getpass(f'Password for {nick}: ')
        if getpass.getpass('Again: ') != first:
            fail('The passwords do not match.')
    else:
        first = sys.stdin.readline().rstrip('\r\n')
    password = first.upper()
    problem = web_password_problem(password, nick)
    if problem:
        fail(problem)
    return password.encode('ascii')


def account(store, game, nick):
    row = store.find(game, nick)
    if row is None:
        fail(f'No account named {nick}.')
    return row


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('config')
    parser.add_argument('command', choices=('create', 'password', 'grant', 'revoke', 'list', 'news'))
    parser.add_argument('nick', nargs='?')
    parser.add_argument('--set', action='store_true', help='news: set the message from stdin')
    args = parser.parse_args()
    store, game = open_store(args.config)
    if args.command in ('create', 'password', 'grant', 'revoke') and not args.nick:
        fail(f'{args.command} needs a username.')
    if args.command == 'create':
        problem = web_nick_problem(args.nick)
        if problem:
            fail(problem)
        if store.find(game, args.nick) is not None:
            fail('That username is taken.')
        salt, kind, verifier = store.verifier(read_password(args.nick))
        number = store.create(game, args.nick, salt, kind, verifier)
        if number is None:
            fail('That username is taken.')
        store.log_admin(CLI, 'create', number)
        print(f'Account {number} ({args.nick}) created.')
    elif args.command == 'password':
        row = account(store, game, args.nick)
        salt, kind, verifier = store.verifier(read_password(row['nick']))
        store.set_password(row['id'], salt, kind, verifier)
        store.close_sessions(row['id'])
        store.log_admin(CLI, 'password', row['id'])
        print(f'Password of account {row["id"]} ({row["nick"]}) changed; its website sessions were signed out.')
    elif args.command in ('grant', 'revoke'):
        row = account(store, game, args.nick)
        store.set_flag(row['id'], 'admin', args.command == 'grant')
        store.log_admin(CLI, args.command, row['id'])
        print(f'Account {row["id"]} ({row["nick"]}) is {"now" if args.command == "grant" else "no longer"} an admin.')
    elif args.command == 'list':
        for row in store.admins():
            print(row['id'], row['nick'], '(disabled)' if row['disabled'] else '', sep='\t')
    elif args.command == 'news':
        if args.set:
            text = ' '.join(sys.stdin.readline().split())
            problem = news_problem(text)
            if problem:
                fail(problem)
            store.set_news(text)
            store.log_admin(CLI, 'news', None, text or '(empty: no ticker)')
        print(store.news())


if __name__ == '__main__':
    main()
