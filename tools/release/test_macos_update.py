"""Stage a synthetic app on POSIX, or test the complete swap of a signed Mac release on macOS."""
import os
from pathlib import Path
import subprocess
import sys
import tempfile
from zipfile import ZipFile, ZIP_DEFLATED

from test_update import Release, private_env, release_manifest, run, serve


def test(root, program):
    env = private_env(root)
    app = root / 'My Launcher.app'
    archive = root / release_manifest.PACKAGES['macos-arm64']
    real = program.suffix == '.zip'
    if real:
        archive.write_bytes(program.read_bytes())
        subprocess.run(['ditto', '-x', '-k', archive, root], check=True)
        (root / 'FSWLauncher.app').rename(app)
        command = [app / 'Contents/MacOS/fsw-launcher', '--update']
    else:
        app.mkdir()
        command = [program, '--stage-mac', app]
    old = app.stat().st_ino
    player = root / 'home/Library/Application Support/FSWLauncher/saves/player'
    player.parent.mkdir(parents=True)
    player.write_bytes(b'save')

    def synthetic(files):
        with ZipFile(archive, 'w', ZIP_DEFLATED) as zipfile:
            prefix = 'FSWLauncher.app/Contents/'
            zipfile.writestr(prefix + 'Resources/fsw-package.ini', '[package]\nkind = macos-arm64\n')
            for name in files:
                zipfile.writestr(prefix + 'MacOS/' + name, name)

    release = Release(root, '9.9.9')
    server = serve(release)
    env.update(FSW_UPDATE_URL=f'http://127.0.0.1:{server.server_address[1]}/releases/latest',
               FSW_UPDATE_TEST_VERSION='0.0.1', NO_PROXY='127.0.0.1', no_proxy='127.0.0.1')
    try:
        programs = ('fsw-launcher', 'fsw', 'fswth', 'ffmpeg')
        if not real:
            synthetic(programs[:-1])
            result = run(command, env)
            assert result.returncode == 1 and 'unexpected layout' in result.stdout, result
            synthetic(programs)
        release.wrong_hash = True
        result = run(command, env)
        assert result.returncode == 1 and 'SHA-256 does not match' in result.stdout, result
        assert app.stat().st_ino == old and not list(root.glob('.fsw-update.*'))
        release.wrong_hash = False
        if real:
            with ZipFile(archive, 'a') as zipfile:
                zipfile.writestr('FSWLauncher.app/Contents/Resources/extra', 'unsealed')
            result = run(command, env)
            assert result.returncode == 1 and 'signature verification' in result.stdout, result
            assert app.stat().st_ino == old
            archive.write_bytes(program.read_bytes())
        release_manifest.build(root, '9.9.9', '12345678', release.date, ['macos-arm64'])
        result = run(command, env)
        assert result.returncode == 0, result
        if real:
            assert app.stat().st_ino != old and not list(root.glob('.fsw-update.*'))
            subprocess.run(['codesign', '--verify', '--deep', '--strict', app], check=True)
            assert run([command[0], '--version'], env).returncode == 0
        else:
            app = Path(result.stdout.strip())
            assert app.name == 'FSWLauncher.app'
        for name in programs:
            assert os.access(app / 'Contents/MacOS' / name, os.X_OK)
        assert player.read_bytes() == b'save'
        print('Mac update checks passed')
    finally:
        server.shutdown()
        server.server_close()


if __name__ == '__main__':
    with tempfile.TemporaryDirectory() as folder:
        test(Path(folder), Path(sys.argv[1]).resolve())
