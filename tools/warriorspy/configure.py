#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Create a private WarriorSpy configuration for all native installs.

Local / LAN (default): loopback and RFC 1918 players only; the account
website on the same address, port 8090, plain HTTP.
--internet: every address, with the abuse limits of server.py ([limits]);
the website on 127.0.0.1:8090 behind the host's HTTPS reverse proxy."""
import argparse
import os
from pathlib import Path


# Public protocol identifier shared with fsw/network/warriorspy.h.
TITLE_KEY = 'WSFSW1'


def configure(output, bind='127.0.0.1', internet=False, database='accounts.sqlite3', log='', key='account.key',
              web_port=8090, web_bind=None):
    with output.open('x', encoding='ascii') as file:
        # key: the account channel's X25519 key, created on the first start.
        file.write(f'[server]\nbind={bind}\ndatabase={database}\nkey={key}\n')
        if internet:
            file.write('allow=any\n')
        if log:
            file.write(f'log={log}\nlog_bytes=10485760\nlog_files=5\n')
        file.write('\n[games]\n')
        file.write('fswps2pal=' + TITLE_KEY + '\n')
        if web_port and internet:
            # origin: the public address of the site if the proxy does not pass Host.
            file.write(f'\n[web]\nbind={web_bind or "127.0.0.1"}\nport={web_port}\nsecure=1\nproxy=1\n'
                       '# origin=https://warriorspy.example.org\n')
        elif web_port:
            file.write(f'\n[web]\nbind={web_bind or bind}\nport={web_port}\nsecure=0\n')
        if internet:
            # Every key of server.py's LIMITS may be set here; these are the defaults.
            file.write('\n[limits]\nclients_per_ip=16\naccounts_per_hour=3\naccounts_per_day=10\n'
                       'relay_rate=131072\nrelay_sessions=1024\n')


if __name__ == '__main__':
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('output', type=Path)
    parser.add_argument('--bind', help='address to listen on (default 127.0.0.1, internet: 0.0.0.0)')
    parser.add_argument('--internet', action='store_true', help='accept players from any address')
    parser.add_argument('--database', default='accounts.sqlite3')
    parser.add_argument('--log', default='', help='log file, rotated at 10 MiB, five kept')
    parser.add_argument('--key', default='account.key', help='account channel key file (created on first start)')
    parser.add_argument('--web-port', type=int, default=8090, help='account website port (0: no website)')
    args = parser.parse_args()
    os.umask(0o077)
    configure(args.output, args.bind or ('0.0.0.0' if args.internet else '127.0.0.1'), args.internet,
              args.database, args.log, args.key, args.web_port)
