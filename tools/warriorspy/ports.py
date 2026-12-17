# SPDX-License-Identifier: MIT
"""The server's ports. A real server and the game always use the defaults.

The tests run a private server on a random loopback address; a program that
holds one of the default ports on every address (0.0.0.0: PCSX2, a running
server) would make that bind fail. use_free() picks free ports instead and
puts them in FSW_WARRIORSPY_PORTS ("master,natneg,account,chat,list"), which
server.py, the Python clients and the game's clients (fsw/network/
warriorspy.cpp: warriorspy::port) read; child processes inherit it."""
import os
import socket

ENV = 'FSW_WARRIORSPY_PORTS'
NAMES = ('master', 'natneg', 'account', 'chat', 'list')
DEFAULT = (27900, 27901, 29901, 6667, 28910)
UDP = ('master', 'natneg')
web = 8090  # the website's port (configure.py's default; use_free sets the one it picked)


def current():
    """The ports in use: FSW_WARRIORSPY_PORTS, else the defaults."""
    ports = list(DEFAULT)
    for i, text in enumerate(os.environ.get(ENV, '').split(',')[:len(NAMES)]):
        if text.strip().isdigit() and 0 < int(text) < 65536:
            ports[i] = int(text)
    return dict(zip(NAMES, ports))


def port(name):
    return current()[name]


def _free(ip, kind, held):
    s = socket.socket(socket.AF_INET, kind)
    s.bind((ip, 0))
    held.append(s)
    return s.getsockname()[1]


def use_free(ip):
    """Free ports on `ip` for the five services and the website, all different; the five go to
    FSW_WARRIORSPY_PORTS for this process and its children. Returns the website's port."""
    held = []
    try:
        chosen = {}
        for name in NAMES + ('web',):
            while True:
                candidate = _free(ip, socket.SOCK_DGRAM if name in UDP else socket.SOCK_STREAM, held)
                if candidate not in chosen.values():
                    chosen[name] = candidate
                    break
    finally:
        for s in held:
            s.close()
    global web
    os.environ[ENV] = ','.join(str(chosen[name]) for name in NAMES)
    web = chosen['web']
    return web
