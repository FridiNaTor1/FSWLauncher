#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/menu/controls/CUIControl.h"
#include "fswth/libraries/menu/controls/CUIImageControl.h"
#include "fswth/libraries/zero/ZeroCRC.h"

namespace fswth {

class CUITextEditControl : public CUIControl {
public:
    CUITextEditControl();
    virtual ~CUITextEditControl();
    virtual void UpdateHeirarchy(unsigned int dt, const ZeroMatrix &parentMatrix, float currentChildOffset,
            bool bCallBack) override;
    virtual void Render(ZeroCamera *pCam, ZeroMatrix &Matrix) override;
    virtual void Update(unsigned int dt) override;
    void GetCursorPosition();
    void AddChar();
    void SetEnterCallback(void (*callback)());
    void SetEnterCallbackCRC(CRC);
    void SetDataKeyCRC(CRC);
    void SetDataLength(int len);
    void SetFont(CRC);
    void SetFirstTimeFlag(bool flag);
    void SetCursorCRC(CRC);
    void (*GetEnterCallback())();
    CRC GetEnterCallbackCRC();
    CRC GetDataKeyCRC();
    int GetDataLength();
    CRC GetFont();
    CRC GetCursor();
    virtual void DuplicateMembers(CUIControl *pControl) override;
    virtual void Load(ZeroFile *file, CUIControl *pParent) override;

    void (*_enterCallback)();
    CRC _enterCallbackCRC;
    CRC _dataKeyCRC;
    int _dataLength;
    bool _bFirstTime;
    CUIImageControl _cursor;
    CRC _fontCRC;
};

}  // namespace fswth
