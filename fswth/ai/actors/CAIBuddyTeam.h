#pragma once
#include "fswth/fwd.h"
#include "fswth/ai/actors/CAITeam.h"

namespace fswth {

class CAIBuddyTeam : public CAITeam {
public:
    CAIBuddyTeam(const CAIBuddyTeam &) = default;
    CAIBuddyTeam(CRC);
    CAIBuddyTeam(const char *sLabel);
    virtual ~CAIBuddyTeam();
    void Setup(unsigned short teamNum, CAITeam *pParentTeam, CAIBuddyTeam *pSiblingTeam);
    CAIBuddyTeam *GetSibling();
    virtual void Regroup() override;
    virtual CAITeam *GetParent() override;
    virtual CAITeam *GetRoot() override;
    virtual CAISquad *GetSquad() override;
    virtual void SetSquad(CAISquad *pSquad) override;
    virtual const char *GetDebugName() const override;
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass) override;
    CAIBuddyTeam &operator=(const CAIBuddyTeam &) = default;

    CAITeam *_pParentTeam;
    CAIBuddyTeam *_pSiblingTeam;
};

}  // namespace fswth
