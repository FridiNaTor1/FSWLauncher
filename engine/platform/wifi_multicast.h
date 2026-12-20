#pragma once
// Android: a Wi-Fi MulticastLock for LAN co-op discovery. Many Wi-Fi drivers drop broadcast and multicast frames for
// an app that holds no such lock, so the LAN search's answers and the host's FindGame searches would not arrive.
// Implemented by GameActivity.lanMulticast (android/multicast.cpp); other platforms receive broadcasts without it.

namespace fsw::platform {
#ifdef __ANDROID__
// Holds (true) or releases (false) the lock; not reference counted, safe from any thread.
void holdWifiMulticast(bool on);
#endif
}
