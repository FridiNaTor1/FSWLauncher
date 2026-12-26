#!/usr/bin/env python3
"""Build the APK from a Linux host with Android SDK 36 and JDK 17+.

The APK's versionName and versionCode come from the CMake project version (CMakeLists.txt, the one place it is set):
versionCode = major * 1000000 + minor * 1000 + patch. Signing: with the release key when FSW_ANDROID_KEYSTORE (a .jks /
.keystore file), FSW_ANDROID_KEYSTORE_PASSWORD and FSW_ANDROID_KEY_ALIAS are set (FSW_ANDROID_KEY_PASSWORD, default the
store password), else with a generated debug key (dist/android/FSWLauncher-<abis>-debug.apk). FSW_BUILD_COMMIT,
FSW_BUILD_DATE and FSW_RELEASE_BUILD=ON are passed on to CMake (RELEASING.md).
--quest builds a separate arm64 package under dist/quest with the same signing options.
"""
import argparse
import hashlib
import os
import re
from pathlib import Path
import shutil
import subprocess
import tarfile
import tempfile
import urllib.request
import zipfile

from quest import prepare, whole

ROOT = Path(__file__).resolve().parents[1]
BUILD = ROOT / 'build'
SDK = Path(os.environ.get('ANDROID_HOME', Path.home() / 'Android/Sdk'))
NDK = SDK / 'ndk/29.0.14206865'
TOOLS = SDK / 'build-tools/36.0.0'
JAR = SDK / 'platforms/android-36/android.jar'
LLVM = NDK / 'toolchains/llvm/prebuilt/linux-x86_64/bin'


def project_version():
    text = (ROOT / 'CMakeLists.txt').read_text()
    match = re.search(r'^project\(FSWLauncher VERSION (\d+)\.(\d+)\.(\d+)', text, re.M)
    if not match:
        raise SystemExit('No project version in CMakeLists.txt')
    major, minor, patch = (int(x) for x in match.groups())
    if minor > 999 or patch > 999:
        raise SystemExit('versionCode needs minor and patch below 1000')
    return f'{major}.{minor}.{patch}', major * 1000000 + minor * 1000 + patch


def release_options():
    options = []
    for key in ('FSW_BUILD_COMMIT', 'FSW_BUILD_DATE', 'FSW_RELEASE_BUILD'):
        if os.environ.get(key):
            options.append(f'-D{key}={os.environ[key]}')
    return options


def run(*args, cwd=ROOT):
    subprocess.run(['nice', '-n', '19', 'ionice', '-c3', *args], cwd=cwd, check=True)


def source(name, url, digest):
    archive = BUILD / (name + ('.tar.xz' if url.endswith('.xz') else '.tar.gz'))
    if not archive.exists():
        with urllib.request.urlopen(url, timeout=120) as response, archive.open('wb') as out:
            shutil.copyfileobj(response, out)
    if hashlib.sha256(archive.read_bytes()).hexdigest() != digest:
        raise SystemExit(f'Checksum failed for {archive}. Remove it and retry.')
    with tarfile.open(archive) as tar:
        path = BUILD / tar.next().name.split('/')[0]
        if not path.exists():
            tar.extractall(BUILD, filter='data')
    return path


def export_receivers(sdl):
    """SDL 3's change, not in SDL 2: from Android 13 on, an app for 14 has to say who may send to a receiver"""
    path = sdl / 'android-project/app/src/main/java/org/libsdl/app/HIDDeviceManager.java'
    text = path.read_text()
    for name in ('mUsbBroadcast', 'mBluetoothBroadcast'):
        call = f'mContext.registerReceiver({name}, filter'
        if call + ', ' not in text:
            if call + ');' not in text:
                raise SystemExit(f'{path} has changed')
            text = text.replace(f'        {call});', f'        if (Build.VERSION.SDK_INT >= 33)\n            {call}, Context.RECEIVER_EXPORTED);\n'
                                f'        else\n            {call});')
    path.write_text(text)


def surface_needs_window(sdl):
    """SDL asks Vulkan for a surface without looking whether there is a window: between two (the screen was off, another
    app in front) that ends the program. And the activity mustn't take the window away meanwhile."""
    path = sdl / 'src/video/android/SDL_androidvulkan.c'
    text = path.read_text()
    include, call, end = ('#include "SDL_androidwindow.h"\n', '    createInfo.window = windowData->native_window;\n',
                          '                                       NULL, surface);\n')
    if 'Android_ActivityMutex_Lock' not in text:
        if not all(text.count(part) == 1 for part in (include, call, end)):
            raise SystemExit(f'{path} has changed')
        text = text.replace(include, include + '#include "../../core/android/SDL_android.h"\n')
        text = text.replace(call, '    Android_ActivityMutex_Lock();\n' + call + """    if (!createInfo.window) {
        Android_ActivityMutex_Unlock();
        SDL_SetError("no window");
        return SDL_FALSE;
    }
""").replace(end, end + '    Android_ActivityMutex_Unlock();\n')
    path.write_text(text)


def movies(abi, ffmpeg):
    arch = 'aarch64' if abi == 'arm64-v8a' else 'x86_64'
    work = BUILD / ('ffmpeg-8.1.3-' + abi)
    prefix = work / 'install'
    if not (prefix / 'lib/libavcodec.so').exists():
        work.mkdir(exist_ok=True)
        compiler = LLVM / f'{arch}-linux-android28-clang'
        run('sh', ffmpeg / 'configure', f'--prefix={prefix}', f'--arch={arch}',
            '--target-os=android', '--enable-cross-compile', '--host-cc=cc',
            '--enable-shared', '--disable-static', '--enable-pic', '--disable-autodetect',
            '--disable-programs', '--disable-doc', '--disable-network', '--disable-avdevice',
            '--disable-avfilter', '--disable-everything', '--disable-debug', '--disable-x86asm',
            '--enable-demuxer=bink,xmv', '--enable-decoder=mpeg2video,bink,binkaudio_dct,binkaudio_rdft,wmv2,pcm_s16le',
            '--enable-parser=mpegvideo', '--enable-protocol=file', f'--cc={compiler}',
            f'--cxx={compiler}++', '--ar=llvm-ar', '--ranlib=llvm-ranlib', '--nm=llvm-nm',
            '--strip=llvm-strip', '--extra-ldflags=-Wl,-z,max-page-size=16384', cwd=work)
        config = work / 'config.h'  # no folders of the build machine in the library
        config.write_text(''.join(re.sub(r'(["= ])/[^" ]*/', r'\1', line) if re.search(r'_(CONFIGURATION|DATADIR) ', line) else line
                                  for line in config.read_text().splitlines(True)))
        run('make', '-j4', cwd=work)
        run('make', '-j4', 'install', cwd=work)
    return prefix


def native(abi, sdl, xz, ssl, ffmpeg, opus, launcher):
    headset = launcher == 'installer'
    media = movies(abi, ffmpeg)
    for component in ('avutil', 'swresample', 'swscale', 'avcodec', 'avformat'):
        yield media / f'lib/lib{component}.so'
    arch = abi.removesuffix('-v8a')
    crypto = BUILD / ('ssl-' + arch)
    crypto.mkdir(exist_ok=True)
    if not (crypto / 'libcrypto.a').exists():
        run(ssl / 'Configure', 'android-' + arch, '-D__ANDROID_API__=28', 'no-shared',
            'no-tests', 'no-apps', 'no-module', 'no-asm', 'no-ssl', 'no-dso', cwd=crypto)
        run('make', '-j4', 'build_generated', cwd=crypto)
        run('make', '-j4', 'libcrypto.a', cwd=crypto)
    build = BUILD / ('ndk-' + abi)
    run('cmake', '-S', ROOT, '-B', build, '-G', 'Ninja',
        f'-DCMAKE_TOOLCHAIN_FILE={NDK}/build/cmake/android.toolchain.cmake',
        f'-DANDROID_ABI={abi}', '-DANDROID_PLATFORM=android-28', '-DCMAKE_BUILD_TYPE=Release',
        f'-DFSW_MEDIA={media}', f'-DFSW_SDL={sdl}', f'-DFSW_XZ={xz}', f'-DFSW_CRYPTO={crypto}', f'-DFSW_OPENSSL={ssl}',
        f'-DFSW_OPUS_SOURCE={opus}', '-DFSW_WARRIORSPY_DEV_SERVER=OFF', '-DFSW_VR_GLOVES=' + ('ON' if headset else 'OFF'),
        *release_options())
    games = ['fsw'] if headset else ['fsw', 'fswth']  # (Ten Hammers has no headset version)
    run('cmake', '--build', build, '-j4', '--target', *games, launcher)
    if headset:
        whole(build / 'fsw/libfsw.so', LLVM / 'llvm-nm')
    for lib in [build / 'sdl/libSDL2.so', *(build / f'{game}/lib{game}.so' for game in games), build / f'launcher/lib{launcher}.so']:
        run(LLVM / 'llvm-strip', '--strip-unneeded', '-o', build / lib.name, lib)
        yield build / lib.name


def package(abis, sdl, ssl, xz, ffmpeg, libs, quest=False):
    out = BUILD / ('apk-quest' if quest else 'apk')
    out.mkdir(exist_ok=True)
    manifest = ROOT / 'android/AndroidManifest.xml'
    if quest:
        manifest, loader = prepare(BUILD, manifest, out)
        libs['arm64-v8a'].append(loader)
    release_key = os.environ.get('FSW_ANDROID_KEYSTORE')
    if not release_key:  # a test build may read a local release server over plain HTTP (FSW_UPDATE_URL)
        text = manifest.read_text().replace('<application ', '<application android:usesCleartextTraffic="true" ', 1)
        manifest = out / 'AndroidManifest.xml'
        manifest.write_text(text)
    classes = out / 'classes.jar'
    java = [ROOT / 'android/java', ROOT / ('android/java-quest' if quest else 'android/java-phone'),
            sdl / 'android-project/app/src/main/java']
    sources = [p for folder in java for p in folder.rglob('*.java')]
    with tempfile.TemporaryDirectory(dir=out) as tmp:
        run('javac', '--release', '11', '-classpath', JAR, '-d', tmp, *sources)
        run('jar', 'cf', classes, '-C', tmp, '.')
    run(TOOLS / 'd8', '--lib', JAR, '--min-api', '28', '--output', out, classes)
    apk = out / 'base.apk'
    resources = out / 'res.zip'  # the app icon (tools/brand/render.py)
    run(TOOLS / 'aapt2', 'compile', '--dir', ROOT / 'android/res', '-o', resources)
    version_name, version_code = project_version()
    run(TOOLS / 'aapt2', 'link', '-I', JAR, '--manifest', manifest, '-o', apk,
        '--version-name', version_name, '--version-code', str(version_code), '--replace-version',
        *([] if release_key else ['--debug-mode']), resources)  # (a public package must not be debuggable)
    with zipfile.ZipFile(apk, 'a', zipfile.ZIP_DEFLATED) as z:
        z.write(out / 'classes.dex', 'classes.dex')
        for abi in abis:
            for lib in libs[abi]:
                z.write(lib, f'lib/{abi}/{lib.name}')
        # the menus' pictures, once for all ABIs; not packed, so that they are paged in from the package (runtime/map_pack.cpp)
        z.write(ROOT / 'fsw/data/maps/maps.pack', 'assets/maps.pack', zipfile.ZIP_STORED)
        z.write(ffmpeg / 'COPYING.LGPLv2.1', 'assets/FFmpeg-LICENSE.txt')
        z.write(sdl / 'LICENSE.txt', 'assets/SDL-LICENSE.txt')
        z.write(ssl / "LICENSE.txt", "assets/OpenSSL-LICENSE.txt")
        z.write(xz / "COPYING.0BSD", "assets/liblzma-LICENSE.txt")
        z.write(ROOT / 'THIRD_PARTY_NOTICES.md', 'assets/THIRD_PARTY_NOTICES.md')
        for path in sorted((ROOT / 'licenses').rglob('*')):  # incl. the bundled fonts' licences
            if path.is_file():
                z.write(path, 'assets/' + path.relative_to(ROOT).as_posix())
    aligned = out / 'aligned.apk'
    run(TOOLS / 'zipalign', '-f', '4', apk, aligned)
    dist = ROOT / ('dist/quest' if quest else 'dist/android')
    name = 'FSWLauncher-Quest-' if quest else 'FSWLauncher-'
    dist.mkdir(parents=True, exist_ok=True)
    if release_key:
        for key in ('FSW_ANDROID_KEYSTORE_PASSWORD', 'FSW_ANDROID_KEY_ALIAS'):
            if not os.environ.get(key):
                raise SystemExit(f'FSW_ANDROID_KEYSTORE is set but {key} is not')
        signed = dist / (name + '-'.join(abis) + '.apk')
        # (the passwords go through the environment, not the command line)
        run(TOOLS / 'apksigner', 'sign', '--ks', release_key, '--ks-pass', 'env:FSW_ANDROID_KEYSTORE_PASSWORD',
            '--ks-key-alias', os.environ['FSW_ANDROID_KEY_ALIAS'], '--key-pass',
            'env:FSW_ANDROID_KEY_PASSWORD' if os.environ.get('FSW_ANDROID_KEY_PASSWORD') else 'env:FSW_ANDROID_KEYSTORE_PASSWORD',
            '--out', signed, aligned)
    else:
        key = out / 'debug.keystore'
        if not key.exists():
            run('keytool', '-genkeypair', '-keystore', key, '-storepass', 'android', '-keypass',
                'android', '-alias', 'androiddebugkey', '-keyalg', 'RSA', '-validity', '10000',
                '-dname', 'CN=Android Debug,O=Android,C=US')
        signed = dist / (name + '-'.join(abis) + '-debug.apk')
        run(TOOLS / 'apksigner', 'sign', '--ks', key, '--ks-pass', 'pass:android', '--out', signed, aligned)
    run(TOOLS / 'apksigner', 'verify', signed)
    print(signed)


def main():
    choices = ['arm64-v8a', 'x86_64']
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--abi', choices=choices)
    parser.add_argument('--quest', action='store_true', help='standalone Quest 3 and 3S OpenXR package')
    args = parser.parse_args()
    if args.quest:
        if args.abi and args.abi != 'arm64-v8a':
            parser.error('Quest requires arm64-v8a')
        args.abi = 'arm64-v8a'
    abis = [args.abi] if args.abi else choices
    BUILD.mkdir(exist_ok=True)
    os.environ['ANDROID_NDK_ROOT'] = str(NDK)
    os.environ['PATH'] = f"{LLVM}:{os.environ['PATH']}"
    sdl = source('sdl', 'https://codeload.github.com/libsdl-org/SDL/tar.gz/refs/tags/release-2.30.11',
                 'cc6136dd964854e8846c679703322f3e2a341d27a06a53f8b3f642c26f1b0cfd')
    export_receivers(sdl)
    surface_needs_window(sdl)
    xz = source('xz', 'https://codeload.github.com/tukaani-project/xz/tar.gz/refs/tags/v5.8.1',
                'bdbc23fbf9098843357e71e49685724fda2c320c29cb1b25fd90505f14bb0b3d')
    ssl = source('ssl', 'https://github.com/openssl/openssl/releases/download/openssl-3.5.4/openssl-3.5.4.tar.gz',
                 '967311f84955316969bdb1d8d4b983718ef42338639c621ec4c34fddef355e99')
    # co-op voice, built statically into libfsw.so (cmake/opus.cmake pins the same release)
    opus = source('opus', 'https://downloads.xiph.org/releases/opus/opus-1.5.2.tar.gz',
                  '65c1d2f78b9f2fb20082c38cbe47c951ad5839345876e46941612ee87f9a7ce1')
    ffmpeg = source('ffmpeg', 'https://ffmpeg.org/releases/ffmpeg-8.1.3.tar.xz',
                    '7138d28c96d9d3e3af4ee3d8cad72741f8ffb40da90c1112235dea3ecd3178a3')
    # a phone runs the launcher of the computers, the Quest a plain window over the same installer
    launcher = 'installer' if args.quest else 'launcher'
    package(abis, sdl, ssl, xz, ffmpeg,
            {abi: list(native(abi, sdl, xz, ssl, ffmpeg, opus, launcher)) for abi in abis}, args.quest)


if __name__ == '__main__':
    main()
