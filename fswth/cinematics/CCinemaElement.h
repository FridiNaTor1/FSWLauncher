#pragma once
#include "fswth/fwd.h"
#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroStr.h"
#include "fswth/libraries/zero/ZeroTree.h"

namespace fswth {

enum TCinDataType : int {
    DATATYPE_ERROR = -1, ANIMATION, DIALOG, ENTER_EXIT_VEHICLE, TEAM_ENTER_EXIT, FORMATION_MOVE, MOVE_TO_POINT,
    SET_TRIGGER, SHAKE_CAMERA, SOUND_UNATTACHED, SOUND_ATTACHED, WAIT_FOR_TRIGGER, RADIO, ANIMDIALOG, LOOK_AT,
    MOVE_TO_LOCATOR, SET_LOCATOR_OBJECT, ADD_ACTOR, ANIMATE_FROM_LOCATOR, END_CINEMA_MODE, ONGOING_DIALOG, UNREQUIRED,
    ANIMATE_CAMERA, FADE, HIGH_LOD, INVULNERABLE, PHYSICAL, DISABLEKILLCAM,
};
enum TParentType : int {
    ROOT_NODE, NEW_BRANCH_END, NEW_BRANCH_START, NEXT_NODE, MULTI_PARENT,
};

struct CCinemaParentCRC {
    CCinemaParentCRC(const CCinemaParentCRC &) = default;
    CCinemaParentCRC(CRC, bool);
    CCinemaParentCRC &operator=(const CCinemaParentCRC &) = default;

    CRC _cElement;
    bool _bSkipOnFail;
};

struct CCinemaElementParent {
    CCinemaElementParent(CCinemaElement *, bool);

    CCinemaElement *_pElement;
    bool _bSkipOnFail;
};

struct CCinemaCRCParam {
    CCinemaCRCParam(const CCinemaCRCParam &__that);
    CCinemaCRCParam();
    CCinemaCRCParam(CRC, CRC, bool, float);
    bool operator==(const CCinemaCRCParam &) const;
    CCinemaCRCParam &operator=(const CCinemaCRCParam &) = default;

    CRC _cParam;
    CRC _cChildObject;
    float _fNum;
    bool _bIsWildcard : 1;
    bool _bDialogOnly : 1;
    bool _bSelfPreservationWasLockedOut : 1;
};

class CCinemaElement {
public:
    CCinemaElement(const CCinemaElement &) = default;
    CCinemaElement(CCinemaElementSetup *pSetup);
    virtual ~CCinemaElement();
    bool ConnectFromTree(ZeroTree<CCinemaElement *,CRC> &CinTree);
    bool ConnectMultipleParentsFromTree(ZeroTree<CCinemaElement *,CRC> &CinTree);
    static void ParseParentName(ZeroStrT<64>, ZeroList<CCinemaParentCRC> &);
    static CCinemaCRCParam ParseParam(ZeroStrT<64> &sParam);
    bool AlreadyHasNext();
    void SetParent(CCinemaElement *pParent, bool skipOnFail);
    TParentType GetParentType();
    float GetDelay();
    CCinemaElement *GetParent();
    ZeroList<CCinemaElement *> &GetChildren();
    ZeroList<CCinemaElementParent> &GetExtraParents();
    ZeroList<CCinemaElement *> &GetExtraChildren();
    int GetCondition();
    ZeroList<CCinemaParentCRC> &GetParentNames();
    CRC GetName();
    CCinemaElement *FindElement(CRC);
    virtual void LoadSave(CBitStream *pStream, TLoadSavePass pass);
    CCinemaElement &operator=(const CCinemaElement &) = default;

    CCinemaElementSetup *_pSetup;
    ZeroList<CCinemaElement *> _ChildrenList;
    CCinemaElement *_pParent;
    bool _bSkipOnFail;
    ZeroList<CCinemaElementParent> _ExtraParentList;
    ZeroList<CCinemaElement *> _ExtraChildrenList;
};

class CCinemaElementSetup {
public:
    CCinemaElementSetup(const CCinemaElementSetup &) = default;
    CCinemaElementSetup(TParentType myParentType, ZeroList<CCinemaParentCRC> &cParentNames, CRC, TCinDataType,
            float, CCinemaCRCParam, CCinemaCRCParam, CCinemaCRCParam, CCinemaCRCParam, float, int, char *);
    ~CCinemaElementSetup();
    CCinemaElementSetup &operator=(const CCinemaElementSetup &) = default;

    TParentType _ParentType;
    ZeroList<CCinemaParentCRC> _cParentNames;
    CRC _cName;
    TCinDataType _DataType;
    float _fDelay;
    float _fProximity;
    CCinemaCRCParam _Actor;
    CCinemaCRCParam _Action;
    CCinemaCRCParam _ExtraParam1;
    CCinemaCRCParam _ExtraParam2;
    int _Condition;
    char *_sCue;
};

class CTimeLineData {
public:
    CTimeLineData(const CTimeLineData &) = default;
    CTimeLineData();
    ~CTimeLineData();
    ZeroList<CCinemaElement *> &GetTimeLine();
    CCinemaElement *FindElement(CRC);
    void LoadSaveElements(CBitStream *pStream, TLoadSavePass pass);
    CTimeLineData &operator=(const CTimeLineData &) = default;

    ZeroList<CCinemaElement *> _TimeLine;
};

extern int g_NodeCounter;
extern int g_StringCounter;

}  // namespace fswth
