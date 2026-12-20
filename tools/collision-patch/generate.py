"""Generate shared missions from PAL, each with fresh engine singletons."""
import os
from pathlib import Path
import subprocess
import sys
import tempfile

tool, install, output = sys.argv[1:]
if not (Path(install) / 'SLES_531.14').is_file():
    sys.exit('Expected the PS2 Europe install')
root = Path(output).resolve()
root.mkdir(parents=True, exist_ok=True)
levels = ['training1'] + [f'Chapter{i}_{j}' for i in range(1, 7) for j in (1, 2) if (i, j) != (5, 2)]
tools = Path(__file__).resolve().parent
# FSW_MEMCAP: an optional memory-cap wrapper (`<wrapper> <GB> <command...>`) the extraction runs under
cap = Path(os.environ['FSW_MEMCAP']) if os.environ.get('FSW_MEMCAP') else None
with tempfile.TemporaryDirectory(dir=Path(tool).resolve().parent) as tmp:
    env = dict(os.environ, HOME=tmp, SDL_AUDIODRIVER='dummy', SDL_VIDEODRIVER='dummy')
    for key in ('CONFIG_HOME', 'DATA_HOME', 'STATE_HOME', 'RUNTIME_DIR', 'CACHE_HOME'):
        folder = Path(tmp) / key
        folder.mkdir(mode=0o700)
        env['XDG_' + key] = str(folder)
    if cap and cap.exists() and 'FSW_EXTRACT_CAPPED' not in env:
        env['FSW_EXTRACT_CAPPED'] = '1'
        sys.exit(subprocess.call([cap, '8', sys.executable, '-B', *sys.argv], env=env))
    for level in levels + ['Epilogue1', 'Epilogue2']:
        path = root / (level + '.fsc')
        subprocess.run([tool, install, level, path.with_suffix('.tmp')], check=True, env=env)
        path.with_suffix('.tmp').replace(path)
