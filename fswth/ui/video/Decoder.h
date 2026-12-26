#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroStr.h"

namespace fswth {

struct CRect {
    int left;
    int top;
    int right;
    int bottom;
};

class CDecoder {
public:
    CDecoder(const CDecoder &) = default;
    CDecoder(const ZeroStrT<64> &pszFileName, const bool bLoop);
    virtual ~CDecoder();
    static CDecoder *Create(const ZeroStrT<64> &pszFileName, const bool bLoop);
    virtual bool SetVolume(float fVolume);
    virtual int GetCurrTime();
    void SetRenderRect(const CRect &rect);
    const CRect &GetRenderRect();
    const ZeroStrT<64> &GetFilename();
    virtual void Pause(bool bPause);
    virtual bool IsPaused();
    virtual bool SetCurrFrame(uint32_t framenum);
    virtual uint32_t GetCurrFrame();
    virtual void Update() = 0;
    virtual void Render(ZeroMaterial *pMaterial, const ZeroColor);
    bool IsEOF() const;
    virtual void Destroy();
    CDecoder &operator=(const CDecoder &) = default;

    ZeroStrT<64> _filename;
    ZeroFile *_pFile;
    bool _bEOF;
    CRect _Rect;
    bool _bLoop;
    uint32_t _Width;
    uint32_t _Height;
    const SubtitleSet *_Subtitles;
    int _SubtitleTime;
    bool _bPaused;
    bool _bPs2 = false;  // the installed copy is a PS2's: its drills' pictures are enlarged
};

}  // namespace fswth
