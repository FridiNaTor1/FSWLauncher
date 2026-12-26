#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/animation/Animation.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"

namespace fswth {

enum TLoadSaveCinematicTypes : int {
    ERROR_LOADSAVE, INCIDENTAL_LOADSAVE, IDLE_LOADSAVE, ENTEREXIT_LOADSAVE, ANIMSET_LOADSAVE, DIALOGEVENT_LOADSAVE,
};

struct CinDescriptor {
    CRC name;
    int offset;
    int size;
    int ongoing;
};

struct CinHeader {
    struct LNGTOC {
        CRC name;
        int offset;
        int size;
    };

    int csvLen;
    int lngCount;
    CinHeader::LNGTOC languages[20];
};

class CCinematicData {
public:
    CCinematicData(const CCinematicData &) = default;
    CCinematicData(CRC);
    int AddRef();
    int Release();
    int GetRefCount() const;
    static void TickAll();
    static void FinishAll();
    static CCinematicData *Find(CRC);
    bool StartLoading(const ZeroDirectStream &stream, const CinDescriptor &desc);
    bool IsDone() const;
    AnimationSet &GetSoldier();
    AnimationSet &GetCivilian();
    char *GetCSV();
    bool IsConditionConst(int idx);
    bool EvaluateCondition(int idx);
    CRC GetName();
    void Finish();
    static void LoadSaveExpressions();
    ~CCinematicData();
    void Tick();
    void FinishLoading();
    void FindLanguage(int &offset, int &size);
    CCinematicData &operator=(const CCinematicData &) = default;

    CRC _Name;
    AnimationSet _SoldierAnims;
    AnimationSet _CivilianAnims;
    CVOTable *_VOTable;
    ZeroDirectStream *_pStream;
    int _TriggerCount;
    CRC *_Triggers;
    CRC *_Conditions;
    char *_CSV;
    int ref;
    bool _bDone;
    int _Frame;
    void *_pData1;
    void *_pData2;
    static ZeroList<CCinematicData *> s_Loading;
    static ZeroList<CCinematicData *> s_CinematicData;
    static ZeroList<CExpression *> s_ExpList;
};

class CCinematic {
public:
    CCinematic(const CCinematic &) = default;
    CCinematic();
    virtual ~CCinematic();
    CRC GetNameCRC();
    int GetUniqueID();
    void SetCinData(CCinematicData *);
    CCinematicData *GetCinData();
    AnimationSet *GetCustomAnimSet(CHuman *pHuman);
    AnimationSet *GetCustomSoldierAnimSet();
    AnimationSet *GetCustomCivAnimSet();
    virtual bool Load();
    virtual bool IsLoaded();
    virtual void Kill();
    void PlayedSomething();
    virtual void Update(float) = 0;
    virtual CIncidentalCinematic *GetIncidental();
    virtual CIdleCinematic *GetIdleCinematic();
    virtual CDialogEvent *GetDialogEvent();
    bool IsDone();
    bool HasBeenKilled();
    bool IsParentWaiting();
    void SetParentWaiting(bool);
    virtual bool UsesCamera() = 0;
    bool HasNetMessageBeenSent();
    void SetNetMessageSent(bool);
    virtual bool TriggerEvent(CRC);
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass);
    virtual void Finish();
    CCinematic &operator=(const CCinematic &) = default;

    TLoadSaveCinematicTypes _LoadSaveType;
    CCinematicData *_pCinData;
    CRC _Name;
    int _uniqueID;
    bool _bIsDone;
    bool _bKilled;
    bool _bPlayedAnything;
    bool _bLoaded;
    bool _bStartedLoading;
    int _nFrames;
    bool _bNetMessageSent;
    bool _bParentWaiting;
};

}  // namespace fswth
