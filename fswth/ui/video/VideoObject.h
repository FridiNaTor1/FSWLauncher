#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroGeoTypes.h"
#include "fswth/libraries/zero/ZeroStr.h"

namespace fswth {

class CVideoObject {
public:
    CVideoObject(const CVideoObject &) = default;
    CVideoObject(ZeroStrT<64> &filename);
    CVideoObject();
    ~CVideoObject();
    void Load(ZeroStrT<64> &filename, bool StopAtEnd);
    void Update(unsigned int time);
    void Submit(ZeroCamera *pCam, ZeroMatrix &mat);
    void SetColor(ZeroColor &color);
    void SetDimensions(float width, float height);
    void SetRect(const CRect &rect);
    ZeroStrT<64> &GetFilename();
    float GetHeight();
    float GetWidth();
    void Cleanup();
    bool isEOF();
    void SetReplayFlag(bool);
    bool GetReplayFlag() const;
    static void MaterialInitialise();
    bool SetCurrFrame(uint32_t framenum);
    uint32_t GetCurrFrame();
    void Pause(bool flag);
    void Initialise();
    CVideoObject &operator=(const CVideoObject &) = default;

    ZeroStrT<64> _filename;
    ZeroColor _color;
    CDecoder *_pdecoder;
    unsigned int _frameCounter;
    bool _bDrawBlackFrame;
    bool _bReplay;
    float _maxU;
    float _maxV;
    static ZeroMaterial *_pMaterial;
};

}  // namespace fswth
