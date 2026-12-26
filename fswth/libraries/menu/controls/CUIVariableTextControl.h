#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/menu/controls/CUIStaticTextControl.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroWideStr.h"

namespace fswth {

enum TVariableType : int {
    eInt, eFloat, eUnicodeString, ePtrUnicodeString, eAsciiString, eTime,
};

union CVariableData {
    union {
        const int *_pIntData;
        const float *_pFloatData;
        const wchar *_pWideStrData;
        wchar **_pPtrWideStrData;
        char *_pStrData;
    };
};

class CUIVariableTextControl : public CUIStaticTextControl {
public:
    CUIVariableTextControl(const CUIVariableTextControl &) = default;
    CUIVariableTextControl();
    virtual ~CUIVariableTextControl();
    void SetDataType(TVariableType type);
    void SetDataKey(CRC);
    void SetDataKeyOnly(CRC);
    void SetData(void *pData);
    void SetLength(int length);
    TVariableType GetDataType();
    CRC GetDataKey();
    void *GetData();
    void GetDataString(ZeroWideStrT<1024> &data);
    int GetLength();
    virtual void Load(ZeroFile *file, CUIControl *pParent) override;
    virtual void DuplicateMembers(CUIControl *pControl) override;
    virtual float GetWidth() override;
    virtual float GetHeight() override;
    virtual void Render(ZeroCamera *pCam, ZeroMatrix &parentMatrix) override;
    void SetDataFromCRC();
    void SetDataStringFromData(ZeroWideStrT<1024> &dataString);
    CUIVariableTextControl &operator=(const CUIVariableTextControl &) = default;

    TVariableType _datatype;
    CRC _dataKeyCRC;
    CVariableData _data;
    int _length;
};

}  // namespace fswth
