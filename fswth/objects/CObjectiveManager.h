#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroVector3.h"
#include "fswth/runtime/local_players.h"

namespace fswth {

// What a local player sees and chooses
struct ObjectivesView {
    bool _bObjectiveMode = false, _bSeenRequest = false, _bSeen = false, _bObjectiveDone = false;
    int _selectedIndex = -1;
};

class CObjectiveManager {
public:
    class CObjective {
    public:
        virtual ~CObjective() = default;  // the port's: lists delete through the base
        virtual CRC GetObjectiveID() = 0;
        virtual ZeroVector3 GetObjectivePos() = 0;
        virtual bool IsObjectiveActive() = 0;
        virtual void SetObjectiveActive(bool) = 0;
        virtual CRC GetObjectiveDescription() = 0;
        virtual CRC GetObjectiveShortDescription() = 0;
        virtual CRC GetObjectiveGroup() = 0;
        virtual bool IsObjectiveSecondary() = 0;
        virtual bool CanSee(CCore *) = 0;
    };
    typedef ZeroList<CObjectiveManager::CObjective *> CObjectiveList;

    static CObjectiveManager &Get();
    void Initialise();
    bool AddObjective(CObjectiveManager::CObjective *pObjective);
    bool RemoveObjective(CObjectiveManager::CObjective *pObjective);
    void DeActivateObjective(CRC);
    void DeActivateAllObjectives();
    const ZeroList<CObjectiveManager::CObjective *> &GetObjectiveList();
    CObjectiveManager::CObjective *GetObjective(CRC);
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass);
    void Update(float dt);
    void UpdateView();
    bool IsObjectiveDone();
    void SetObjectiveDone(bool);
    void UIInit();
    static bool ButtonVisible(unsigned int dt, CUIControl *pControl);
    static unsigned int GetVisibleButtonCount();
    void ButtonUpdate(unsigned int dt, CUIControl *pControl, bool bSelected, unsigned int times);
    void MoveLeft();
    void MoveRight();
    void RefreshStrings();
    void SetObjectiveMode(bool);
    bool GetObjectiveMode();
    int GetSelectedIndex();
    void RequestToBeSeen(bool bSeenRequest, bool bImmediate);
    bool WantToBeSeen();
    CRC GetCurrentObjectiveCRC();
    CObjectiveManager(const CObjectiveManager &) = default;
    CObjectiveManager();
    ~CObjectiveManager();
    CObjectiveManager &operator=(const CObjectiveManager &) = default;

    ZeroList<CObjectiveManager::CObjective *> _ObjectiveList;
    using View = ObjectivesView;
    inline static local_players::PerPlayer<View> _View;
};

class CGenericObjective : public CObjectiveManager::CObjective {
public:
    CGenericObjective(const CGenericObjective &) = default;
    CGenericObjective();
    virtual CRC GetObjectiveID() override;
    virtual ZeroVector3 GetObjectivePos() override;
    virtual bool IsObjectiveActive() override;
    virtual void SetObjectiveActive(bool bActive) override;
    virtual CRC GetObjectiveDescription() override;
    virtual void GetObjectiveShortDescription(CRC);
    virtual CRC GetObjectiveShortDescription() override;
    virtual CRC GetObjectiveGroup() override;
    virtual bool IsObjectiveSecondary() override;
    void SetObjectivePos(const ZeroVector3 &);
    void Activate();
    void Deactivate();
    void SetObjectiveDescription(CRC);
    void SetIsSecondary(bool);
    void SetObjectiveGroup(CRC);
    virtual bool CanSee(CCore *pCore) override;
    CRC FormGenericObjectName(int iIndex);
    CGenericObjective &operator=(const CGenericObjective &) = default;

    CRC _cID;
    ZeroVector3 _vPos;
    CRC _cDesc;
    CRC _cShortDesc;
    CRC _cGroup;
    bool _bActive;
    bool _bSecondary;
};

class CScoreZoneObjective final : public CGenericObjective {
public:
    virtual bool CanSee(CCore *pCore) override;
};

}  // namespace fswth
