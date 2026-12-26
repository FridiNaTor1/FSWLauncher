#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/menu/controls/CUIControl.h"
#include "fswth/libraries/zero/ZeroCRC.h"

namespace fswth {

class CUIButton : public CUIControl {
public:
    CUIButton();
    virtual ~CUIButton();
    void SetNextMenuCRC(CRC);
    CRC GetNextMenuCRC();
    virtual void Update(unsigned int dt) override;
    virtual void DuplicateMembers(CUIControl *pControl) override;
    virtual void Load(ZeroFile *file, CUIControl *pParent) override;

    CRC _nextMenuCRC;
};

}  // namespace fswth
