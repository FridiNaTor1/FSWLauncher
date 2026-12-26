#pragma once
#include "fswth/fwd.h"

namespace fswth {

class CAIHandleID {
public:
    CAIHandleID();
    int GetIndex();
    int GetIncrement();
    void SetIndex(int iIndex);
    void SetIncrement(int iIncrement);
    void Increment();
    bool IsEqual(CAIHandleID);
    void Clear();
    bool operator==(const CAIHandleID &) const;

    int _iID;
};

class CAITeamMasterPointer {
public:
    CAITeamMasterPointer();

    CAIHandleID _handleID;
    CAITeam *_pAITeam;
};

class CAITeamHandle {
public:
    CAITeamHandle();
    CAITeamHandle(const CAIHandleID &hID);
    CAITeam *operator->() const;
    operator bool() const;
    CAITeam *GetAITeam() const;
    void Clear();
    void Save(CBitStream *pStream);
    void Load(CBitStream *pStream);
    bool operator==(const CAITeamHandle &) const;

    CAIHandleID _hID;
};

class CAITeamHandleManager {
public:
    CAITeamHandleManager();
    ~CAITeamHandleManager();
    void Cleanup();
    bool AITeamExists(CRC);
    CAITeamHandle FindAITeam(CRC);
    CAITeam *FindAITeam(CAITeamHandle);
    CAITeamHandle GetNewAITeam(CRC);
    CAITeamHandle GetNewAIBuddyTeam(CRC);
    CAITeamHandle FindAITeamHandle(CAITeam *pTeam);
    CAITeamHandle GetAITeamHandle(int index);
    void DeleteDeadTeams(float fElapsedTime);
    void DeleteAITeam(CAITeamHandle);
    void LoadSave(CBitStream *pStream, TLoadSavePass pass);
    int GetFreeIndex();

    CAITeamMasterPointer _aiTeamMasterArray[256];
    static const int MAX_CAITEAM_MASTERPOINTERS;
};

}  // namespace fswth
