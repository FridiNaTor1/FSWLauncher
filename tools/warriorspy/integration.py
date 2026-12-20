# SPDX-License-Identifier: MIT
from configure import configure, TITLE_KEY
import ports
from pathlib import Path
from contextlib import contextmanager, ExitStack
import time
import secrets
import os
import subprocess
import sys
import tempfile

# --relay: the clients skip punching, so every datagram of the session
# (handshake, turns, trade, voice) crosses the server's encrypted relay.
relay = '--relay' in sys.argv

with tempfile.TemporaryDirectory() as work:
    ip = '127.' + '.'.join(str(1 + secrets.randbelow(253)) for _ in range(3))
    cfg = Path(work) / 'local.ini'
    configure(cfg, ip, web_port=ports.use_free(ip))
    server = Path(__file__).resolve().with_name('server.py')

    @contextmanager
    def running_server():
        with open(Path(work) / 'server.log', 'a') as log, \
                subprocess.Popen([sys.executable, '-B', str(server), str(cfg)], cwd=work,
                                 stdout=subprocess.PIPE, stderr=log, text=True) as child:
            try:
                if child.stdout.readline().strip() != 'WarriorSpy ready':
                    raise RuntimeError('Server failed to start')
                yield
            finally:
                child.terminate()
                child.wait(timeout=5)

    command = [sys.argv[1], ip, TITLE_KEY]
    env = dict(os.environ, FSW_WARRIORSPY_RELAY='1') if relay else None
    if '--restart' not in sys.argv:
        with running_server():
            subprocess.run(command, check=True, timeout=60 if relay else 20, env=env)
        if relay:
            lines = (Path(work) / 'server.log').read_text().splitlines()
            closed = [line for line in lines if ' relay ' in line and ' closed ' in line]
            print(*closed, sep='\n')
            if not closed:
                raise RuntimeError('No relay session')
    else:
        # Keep the account database, but drop every socket while the menu is open.
        signal = Path(work) / 'restart'
        with ExitStack() as servers:
            servers.enter_context(running_server())
            with subprocess.Popen([*command, str(signal)]) as client:
                try:
                    deadline = time.monotonic() + 20
                    while not signal.exists():
                        if client.poll() is not None or time.monotonic() >= deadline:
                            raise RuntimeError('Menu did not request restart')
                        time.sleep(.01)
                    servers.close()
                    servers.enter_context(running_server())
                    signal.unlink()
                    if client.wait(timeout=5):
                        raise RuntimeError('Menu failed to reconnect')
                finally:
                    if client.poll() is None:
                        client.kill()
