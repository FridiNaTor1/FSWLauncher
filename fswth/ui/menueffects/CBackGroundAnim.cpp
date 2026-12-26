#include "fswth/ui/menueffects/CBackGroundAnim.h"

#include "fswth/import/records.h"
#include "fswth/main/LoadPAK.h"

namespace fswth {

static MenuAnimHeader g_EmptyHeader = {1, 1, 0, 0};
static CImageKey g_EmptyKeys[2] = {{0, 0.0f, 0.0f, 1.0f, 1.0f, 1.0f}, {1, 0.0f, 0.0f, 1.0f, 1.0f,
        1.0f}};
static CImageItem g_EmptyItem = {CRC("image0"), false, false, false, 2, g_EmptyKeys};
static const float frameRate = 33.33333f;  // ms a frame

void CImageItem::GetData(float time, float &u1, float &v1, float &u2, float &v2, float &alpha) const {
    const float frame = time * 30.0f;
    for (int i = 0; i < _Count; i++) {
        const CImageKey &key = _Keys[i];
        if (!(frame <= static_cast<float>(key._Time)))
            continue;
        if (i == 0) {
            u1 = key._U1;
            v1 = key._V1;
            u2 = key._U2;
            v2 = key._V2;
            alpha = key._Alpha;
            return;
        }
        const CImageKey &last = _Keys[i - 1];
        const float t = (frame - static_cast<float>(last._Time)) / static_cast<float>(key._Time - last._Time);
        const float s = 1.0f - t;
        u1 = last._U1 * s + key._U1 * t;
        v1 = key._V1 * t + last._V1 * s;
        u2 = key._U2 * t + last._U2 * s;
        v2 = key._V2 * t + last._V2 * s;
        alpha = key._Alpha * t + last._Alpha * s;
        return;
    }
    u1 = 0.0f;
    v1 = 0.0f;
    u2 = 1.0f;
    v2 = 1.0f;
    alpha = 0.0f;
}

// The file: the header, the items, each item's keys, the transitions, the sounds. All but the items is used where it
// lies; the items hold a pointer.
void CMenuAnimation::Init(void *data) {
    auto *at = static_cast<const char *>(data);
    _Header = reinterpret_cast<const MenuAnimHeader *>(at);
    _Time = 0.0f;
    at += sizeof(MenuAnimHeader);
    auto *records = reinterpret_cast<const import::CImageItem *>(at);
    auto *keys = reinterpret_cast<const CImageKey *>(records + _Header->_ItemCount);
    _ItemStore.clear();
    for (int i = 0; i < _Header->_ItemCount; i++) {
        const import::CImageItem &record = records[i];
        _ItemStore.push_back({CRC(static_cast<int>(record._Name)), record._bTileU != 0, record._bTileV != 0, record._bLevel != 0,
                record._Count, keys});
        keys += record._Count;
    }
    _Items = _ItemStore.data();
    _Transitions = reinterpret_cast<const CTransitionKey *>(keys);
    _Sounds = reinterpret_cast<const CSoundKey *>(_Transitions + _Header->_TransitionCount);
}

void CMenuAnimation::InitEmpty() {
    _Header = &g_EmptyHeader;
    _Items = &g_EmptyItem;
    _Transitions = nullptr;
    _Sounds = nullptr;
    _Time = 0.0f;
}

int CMenuAnimation::GetDurationInMs() {
    return static_cast<int>(static_cast<float>(_Header->_AnimDuration) * frameRate);
}

void CMenuAnimation::GetSoundKeys(float time1, float time2, const CSoundKey *&sounds, int &count) {
    count = 0;
    sounds = nullptr;
    for (int i = 0; i < _Header->_SoundCount; i++) {
        if (!(time1 * 30.0f <= static_cast<float>(_Sounds[i]._Time)))
            continue;
        sounds = _Sounds + i;
        while (i < _Header->_SoundCount && !(time2 * 30.0f <= static_cast<float>(_Sounds[i]._Time))) {
            count++;
            i++;
        }
        return;
    }
}

}  // namespace fswth
