"""Check packaging without requiring an Android SDK or downloading a loader, and that the first game's sources leave nothing out of the package."""
import hashlib
from pathlib import Path
import re
import tempfile
import xml.etree.ElementTree as ET
import zipfile

import quest

with tempfile.TemporaryDirectory() as tmp:
    root = Path(tmp)
    src = Path(__file__).with_name('AndroidManifest.xml')
    aar = root / 'openxr.aar'
    with zipfile.ZipFile(aar, 'w') as archive:
        archive.writestr('jni/arm64-v8a/libopenxr_loader.so', b'fixture')
        archive.writestr('AndroidManifest.xml', '<manifest><queries/></manifest>')
    try:
        quest.prepare(root, src, root)
        raise AssertionError('untrusted loader accepted')
    except SystemExit:
        pass
    quest.SHA256 = hashlib.sha256(aar.read_bytes()).hexdigest()
    path, loader = quest.prepare(root, src, root)
    manifest = ET.parse(path).getroot()
    assert manifest.get('package') == 'org.fswlauncher.quest'
    assert manifest.find('queries') is not None
    assert loader.read_bytes() == b'fixture'
    name = '{' + quest.ANDROID + '}name'
    activities = {a.get(name): a for a in manifest.findall('application/activity')}
    game = activities['org.fswlauncher.android.GameActivity']
    panel = activities['org.fswlauncher.android.LauncherActivity']
    assert len(activities) == 2 and panel.get('{' + quest.ANDROID + '}launchMode') == 'singleTask'
    assert panel.get('{' + quest.ANDROID + '}theme') is None
    assert manifest.find('application/activity/layout') is None
    assert manifest.find('application/receiver') is None
    assert not any('PACKAGES' in node.get(name) for node in manifest.findall('uses-permission'))
    assert game.find('intent-filter/category').get(name) == 'com.oculus.intent.category.VR'
    assert panel.find('intent-filter/category').get(name) == 'android.intent.category.LAUNCHER'
    assert ET.parse(src).getroot().get('package') == 'org.fswlauncher.android'
    for permission, feature in (('HAND_TRACKING', 'oculus.software.handtracking'), ('BODY_TRACKING', 'com.oculus.software.body_tracking')):
        assert any(node.get(name) == 'com.oculus.permission.' + permission for node in manifest.findall('uses-permission'))
        assert [node.get('{' + quest.ANDROID + '}required') for node in manifest.findall('uses-feature') if node.get(name) == feature] == ['false']
    assert not any('oculus' in node.get(name, '') for node in ET.parse(src).getroot())  # (a phone has neither)

assert not quest.missing('\n'.join(name + ')' for name in quest.PARTS.values()))
assert quest.missing('\n'.join(name for part, name in quest.PARTS.items() if part != 'gloves')) == ['gloves']

# Where Android compiles another code than a computer: how often in a file, and what it is. Nothing that the player of a headset sees or
# holds may be among it. What only makes a phone or a headset faster asks fsw::Handheld() instead (engine/dev_switch.h): a computer can do
# the same then, and shows what a Quest shows (tools/vr/quest_run.sh).
ANDROID_ONLY = {
    'engine/CMakeLists.txt': (2, "FFmpeg's and Android's own libraries"),
    'engine/dev_switch.h': (1, 'Handheld()'),
    'engine/platform/android_files.h': (1, 'files from the system'),
    'engine/platform/display_modes.h': (1, "a phone's default lines and pictures a second"),
    'engine/platform/display_rate.h': (1, "the panel's rate"),
    'engine/platform/headset_costs.h': (1, "the GPU's clock for the log"),
    'engine/platform/instruction_counter.h': (2, 'none there'),
    'engine/platform/iso9660.cpp': (2, 'files from the system'),
    'engine/platform/iso9660.h': (1, 'files from the system'),
    'engine/platform/open_url.cpp': (1, 'the browser'),
    'engine/platform/openxr.cpp': (7, "the runtime's loader, performance levels"),
    'engine/platform/pad.cpp': (2, "SDL's drivers for controllers"),
    'engine/platform/permission.cpp': (1, 'the question for hands out of view, which a computer answers itself'),
    'engine/platform/power_state.h': (1, 'battery and heat'),
    'engine/platform/screen_keyboard.cpp': (2, "the system's keyboard"),
    'engine/platform/steam_gamepad.h': (1, 'Steam'),
    'engine/platform/touch_input.cpp': (2, 'the mouse as a finger'),
    'engine/platform/vk_display.cpp': (4, 'thread priority, a window that turns'),
    'engine/platform/voice_io.cpp': (2, 'the question for the microphone'),
    'engine/platform/wifi_multicast.h': (1, "the network's lock"),
    'engine/platform/window.cpp': (3, "a window's icon, X11"),
    'engine/render/workers.h': (2, 'how many cores'),
    'fsw/CMakeLists.txt': (5, 'a library instead of a program; the level driver, a program of its own'),
    'fsw/network/account.cpp': (3, "the device's name"),
    'fsw/network/news.cpp': (1, 'where a newer version comes from: GitHub for the headset, the launcher for a phone'),
    'fsw/runtime/main.cpp': (5, "the panel's rate, touches, the window, the network's lock"),
    'fsw/runtime/map_pack.cpp': (1, "the package's files"),
    'fsw/ui/cross_save.cpp': (1, "the device's name"),
    'fsw/ui/map_pictures.cpp': (1, 'at most 1440 lines'),
}
top = Path(__file__).resolve().parents[1]
found = {}
for path in [path for folder in ('engine', 'fsw') for path in (top / folder).rglob('*')]:
    name = path.relative_to(top).as_posix()
    if '/tests/' in name:
        continue
    if path.suffix in ('.h', '.inl', '.cpp', '.mm'):
        count = len(re.findall(r'^\s*#\s*(?:if|elif)\w*\b.*\b__ANDROID__\b', path.read_text(encoding='utf-8', errors='replace'), re.M))
    elif path.name == 'CMakeLists.txt':
        count = len(re.findall(r'^\s*(?:if|elseif)\s*\(.*\bANDROID\b', path.read_text(), re.M))
    else:
        continue
    if count:
        found[name] = count
for name in sorted(found.keys() | ANDROID_ONLY):
    known, what = ANDROID_ONLY.get(name, (0, 'nothing'))
    assert found.get(name, 0) == known, (f'{name}: {found.get(name, 0)} conditions for Android, known are {known} ({what}). Does the headset lose '
                                         'something? Else write it down in android/quest_test.py.')
