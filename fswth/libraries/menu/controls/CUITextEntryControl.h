#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/menu/controls/CUIControl.h"
#include "fswth/libraries/menu/controls/CUIImageControl.h"
#include "fswth/libraries/menu/controls/CUIStaticTextControl.h"
#include "fswth/libraries/zero/ZeroCRC.h"

namespace fswth {

class CUITextItem : public CUIControl {
public:
    CUITextItem(CRC = {});
    virtual ~CUITextItem();
    virtual void UpdateHeirarchy(unsigned int dt, const ZeroMatrix &parentMatrix, float currentChildOffset,
            bool bCallBack) override;
    virtual void Render(ZeroCamera *pCam, ZeroMatrix &parentMatrix) override;
    virtual void SetPosition(ZeroVector3 &position) override;
    void SetDimensions(float width, float height);
    void SetSelectedTexture(CRC);
    void SetNotSelectedTexture(CRC);
    void SetTextCRC(CRC);
    void SetFont(CRC);
    void SetTextCallback(const wchar *(*textCallBack)(CRC));
    virtual void DuplicateMembers(CUIControl *pControl) override;
    CRC GetSelectedTexture();
    CRC GetNotSelectedTexture();
    CRC GetFont();

    CUIImageControl _image;
    CUIImageControl _notselectedimage;
    CUIStaticTextControl _text;
};

class CUITextEntryControl : public CUIControl {
public:
    enum TChars : int {
        eA, eB, eC, eD, eE, eF, eG, eH, eI, eJ, eK, eL, eM, eN, eO, eP, eQ, eR, eS, eT, eU, eV, eW, eX, eY, eZ, e0,
        e1, e2, e3, e4, e5, e6, e7, e8, e9, eSpace, eBackSpace, eEnter, eCharacterCount,
    };

    CUITextEntryControl();
    virtual ~CUITextEntryControl();
    virtual void UpdateHeirarchy(unsigned int dt, const ZeroMatrix &parentMatrix, float currentChildOffset,
            bool bCallBack) override;
    virtual void Render(ZeroCamera *pCam, ZeroMatrix &parentMatrix) override;
    virtual void Update(unsigned int dt) override;
    void GetCursorPosition();
    void AddChar();
    void TypeChar();  // the port's own
    void SetSmallLetters(bool bSmall);  // the port's own: the field takes both kinds from then on
    void SetColumnCount(int cols);
    void SetSelectedTexture(CRC);
    void SetNotSelectedTexture(CRC);
    virtual void SetSelected(bool flag, int x, int y) override;
    void SetEnterCallback(void (*callback)());
    void SetEnterCallbackCRC(CRC);
    void SetDataKeyCRC(CRC);
    void SetDataLength(int length);
    void SetFont(CRC);
    void SetTextCallback(const wchar *(*SetTextCallback)(CRC));
    virtual void SetWidth(float width) override;
    virtual void SetHeight(float height) override;
    virtual void SetPosition(ZeroVector3 &pos) override;
    void SetFirstTimeFlag(bool flag);
    virtual void SetColor(ZeroColor &col) override;
    void SetChildrenColor(ZeroColor &col);
    CRC GetSelectedTexture();
    CRC GetNotSelectedTexture();
    void (*GetEnterCallback())();
    CRC GetEnterCallbackCRC();
    CRC GetDataKeyCRC();
    int GetDataLength();
    CRC GetFont();
    int GetColumnCount();
    virtual void DuplicateMembers(CUIControl *pControl) override;
    virtual void Load(ZeroFile *file, CUIControl *pParent) override;
    void Initialise();
    void SetChildrenPosition();

    CUITextItem _items[39];
    void (*_enterCallback)();
    CRC _enterCallbackCRC;
    CRC _dataKeyCRC;
    int _dataLength;
    int _noOfColumns;
    int _currentChar;
    bool _bFirstTime;
    bool _bBothCases = false, _bSmall = false;
};

}  // namespace fswth
