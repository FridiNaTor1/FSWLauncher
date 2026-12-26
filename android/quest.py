"""Extra resources for the standalone arm64 Quest application."""
import hashlib
import subprocess
import urllib.request
import xml.etree.ElementTree as ET
import zipfile

VERSION = '1.1.63'
SHA256 = '622419d2f6741c3443a3beb4779af0764318edd01830de967f24c741ebcded73'
ANDROID = 'http://schemas.android.com/apk/res/android'
ET.register_namespace('android', ANDROID)
# What a headset's player holds, wears and does with bare hands, each with a name that is in the game's library only together with it.
PARTS = {
    'the own body': 'fsw::game::avatar::self(',
    'its legs and back that follow the player': 'fsw::scene::body::Body::Update(',
    'its place under the eyes': 'fsw::game::avatar::place(',
    'the vest that the binoculars hang on': 'fsw::game::own::Own::Dress(',
    'fingers for the soldiers\' hands': 'fsw::game::importFingers(',
    'gloves': 'glove_data',
    'sleeves': 'sleeve_data',
    'the cloth of both': 'cloth_data',
    'the binoculars': 'binoculars_data',
    'their use': 'fsw::xr::Binoculars::update(',
    'the GPS receiver': 'receiver_data',
    'its keys': 'fsw::xr::Receiver::update(',
    'its map under a finger': 'fsw::game::CHUDGPS::Drag(',
    'the keys at the wrist': 'fsw::xr::Controls::update(',
    'the radio\'s handset': 'handset_data',
    'the rifle made for his eyes': 'carbine_data',
    'the rifle in both hands': 'fsw::xr::Rifle::update(',
    'signs of the hands': 'fsw::xr::Signs::update(',
    'the orders they give': 'fsw::xr::Orders::act(',
    'the camera that looks with the head': 'fsw::xr::LookStick::update(',
    'the flat screen before the eyes': 'fsw::xr::Screen::stand(',
    'the reading of the fingers': 'fsw::xr::Fingers::read(',
    'hands that the cameras lose': 'fsw::xr::HandMemory::',
    'the question for hands out of their view': 'fsw::platform::ask(',
    'the line from a hand': 'fsw::xr::HandRay::update(',
    'orders by pointing and pinching': 'fsw::xr::Pointing::tick(',
    'the cursor under the line': 'fsw::game::CMovementCursor::UpdatePlace(',
    'the menus by hand': 'ui::kbm::DrawMenuRay(',
    'the lessons by hand': 'fsw::xr::lesson::draw(',
}


def missing(names):
    return [part for part, name in PARTS.items() if name not in names]


def whole(library, nm):
    """`library`: the game's, not stripped yet"""
    names = subprocess.run([nm, '-C', '--defined-only', library], check=True, stdout=subprocess.PIPE, text=True).stdout
    if lost := missing(names):
        raise SystemExit(f'{library} has not: ' + ', '.join(lost))


def prepare(build, manifest, out):
    # Use the SDK's own broker declarations and its matching native loader.
    aar = build / 'openxr.aar'
    if not aar.exists():
        url = ('https://repo.maven.apache.org/maven2/org/khronos/openxr/openxr_loader_for_android/'
               f'{VERSION}/openxr_loader_for_android-{VERSION}.aar')
        with urllib.request.urlopen(url, timeout=120) as response:
            data = response.read()
        if hashlib.sha256(data).hexdigest() != SHA256:
            raise SystemExit('OpenXR download checksum failed')
        aar.write_bytes(data)
    if hashlib.sha256(aar.read_bytes()).hexdigest() != SHA256:
        raise SystemExit(f'OpenXR checksum failed for {aar}')
    loader = out / 'libopenxr_loader.so'
    with zipfile.ZipFile(aar) as archive:
        loader.write_bytes(archive.read('jni/arm64-v8a/' + loader.name))
        sdk = ET.fromstring(archive.read('AndroidManifest.xml'))

    def add(parent, tag, **attrs):
        return ET.SubElement(parent, tag, {'{' + ANDROID + '}' + k: v for k, v in attrs.items()})

    tree = ET.parse(manifest)
    root = tree.getroot()
    original = root.get('package')
    root.set('package', 'org.fswlauncher.quest')
    app = root.find('application')
    root.remove(app)
    # Updating itself is the phones' launcher only (android/java-phone).
    for node in root.findall('uses-permission'):
        if node.get('{' + ANDROID + '}name').endswith(('REQUEST_INSTALL_PACKAGES', 'UPDATE_PACKAGES_WITHOUT_USER_ACTION')):
            root.remove(node)
    for receiver in app.findall('receiver'):
        app.remove(receiver)
    root.extend(node for node in sdk if node.tag in ('uses-permission', 'queries'))
    add(root, 'uses-feature', name='android.hardware.vr.headtracking', version='1', required='true')
    add(root, 'uses-feature', name='oculus.software.handtracking', required='false')
    add(root, 'uses-permission', name='com.oculus.permission.HAND_TRACKING')
    # Hands that the cameras can't see: only for a player who turns them on (platform/xr_tracking.h).
    add(root, 'uses-feature', name='com.oculus.software.body_tracking', required='false')
    add(root, 'uses-permission', name='com.oculus.permission.BODY_TRACKING')
    root.append(app)
    app.set('{' + ANDROID + '}label', 'FSW Launcher VR')
    add(app, 'meta-data', name='com.oculus.supportedDevices', value='quest3|quest3s')
    add(app, 'meta-data', name='com.oculus.handtracking.version', value='V2.0')
    # The headset's launcher is a plain window of its own (java-quest). The existing Java classes and JNI entry points
    # keep their fully qualified names.
    name = '{' + ANDROID + '}name'
    for activity in app.findall('activity'):
        short = activity.get(name)
        if short == '.MainActivity':
            app.remove(activity)
            continue
        for layout in activity.findall('layout'):  # (the window of the flat version on a headset)
            activity.remove(layout)
        if short == '.LauncherActivity':
            del activity.attrib['{' + ANDROID + '}theme']
            for key, value in (('screenOrientation', 'sensorLandscape'), ('launchMode', 'singleTask'),
                               ('configChanges', 'layoutDirection|locale|orientation|uiMode|screenLayout|screenSize|'
                                                 'smallestScreenSize|keyboard|keyboardHidden|navigation')):
                activity.set('{' + ANDROID + '}' + key, value)
        if short.startswith('.'):
            activity.set(name, original + short)
        if short == '.GameActivity':
            add(activity, 'meta-data', name='com.oculus.vr.focusaware', value='true')
            intent = add(activity, 'intent-filter')
            add(intent, 'action', name='android.intent.action.MAIN')
            add(intent, 'category', name='com.oculus.intent.category.VR')
    path = out / 'AndroidManifest.xml'
    ET.indent(tree)
    tree.write(path, encoding='utf-8')
    return path, loader
