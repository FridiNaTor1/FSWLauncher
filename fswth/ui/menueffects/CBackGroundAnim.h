#pragma once
#include <vector>

#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"

namespace fswth {

struct MenuAnimHeader {
    int _AnimDuration;
    int _ItemCount;
    int _TransitionCount;
    int _SoundCount;
};

struct CImageKey {
    int _Time;
    float _U1;
    float _V1;
    float _U2;
    float _V2;
    float _Alpha;
};

struct CTransitionKey {
    enum TEffect : int {
        EFFECT_BLEND, EFFECT_DISSOLVE, EFFECT_STATIC,
    };

    int _Time;
    int _Duration;
    CTransitionKey::TEffect _Effect;
    int _Image1;
    int _Image2;
};

struct CSoundKey {
    int _Time;
    CRC _Sound;
    CRC _BankSound;
};

class CImageItem {
public:
    void GetData(float time, float &u1, float &v1, float &u2, float &v2, float &alpha) const;

    CRC _Name;
    bool _bTileU;
    bool _bTileV;
    bool _bLevel;
    int _Count;
    const CImageKey *_Keys;
};

class CMenuAnimation {
public:
    void Init(void *data);
    void InitEmpty();
    int GetDurationInMs();
    void GetSoundKeys(float time1, float time2, const CSoundKey *&sounds, int &count);

    const MenuAnimHeader *_Header;
    const CImageItem *_Items;
    const CTransitionKey *_Transitions;
    const CSoundKey *_Sounds;
    float _Time;
    std::vector<CImageItem> _ItemStore;  // the file's items, whose pointers are 32 bits wide
};

}  // namespace fswth
