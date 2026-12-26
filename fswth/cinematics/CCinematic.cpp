#include "fswth/cinematics/CCinematic.h"

#include <cstdint>
#include <cstring>

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroDirectStream.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/main/LoadPAK.h"
#include "fswth/managers/CCinematicManager.h"
#include "fswth/objects/soldiers/CHuman.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/script/CScriptManager.h"
#include "fswth/script/CScriptTrigger.h"
#include "fswth/utility/CBitStream.h"
#include "fswth/utility/LocationStrings.h"

namespace fswth {

ZeroList<CCinematicData *> CCinematicData::s_Loading;
ZeroList<CCinematicData *> CCinematicData::s_CinematicData;
ZeroList<CExpression *> CCinematicData::s_ExpList;

CCinematicData::CCinematicData(CRC name)
    : _Name(name), _VOTable(nullptr), _pStream(nullptr), _TriggerCount(0), _Triggers(nullptr), _Conditions(nullptr),
      _CSV(nullptr), ref(1), _bDone(false), _Frame(0), _pData1(nullptr), _pData2(nullptr) {
    s_CinematicData.Append(this);
}

CCinematicData::~CCinematicData() {
    s_Loading.Remove(this);
    s_CinematicData.Remove(this);
    if (_VOTable) {
        FreeVOTable(_VOTable);
        CHuman::CheckHeadAnims(_VOTable);
        delete _VOTable;
    }
    for (int i = 0; i < _TriggerCount; i++) {
        CExpression *trigger = CScriptManager::Get().CreateTrigger(_Triggers[i]).GetExpression();
        if (trigger) {
            trigger->RemActiveRef();
            trigger->RemPassiveRef();
        }
    }
    CHuman::CheckCustomAnims(&_SoldierAnims);
    CHuman::CheckCustomAnims(&_CivilianAnims);
    for (AnimationSet *anims : {&_SoldierAnims, &_CivilianAnims})
        for (int i = 0; i < anims->_AnimCount; i++)
            if (anims->_pAnimations[i]._CacheIdx != CPageAnimCache::NOT_CACHED)
                g_AnimCache.FreeItem(anims->_pAnimations[i]._CacheIdx);
    if (_pStream) {
        _pStream->Abort();
        _pStream->Release();
        _pStream = nullptr;
    }
    delete[] static_cast<char *>(_pData1);
    delete[] static_cast<char *>(_pData2);
}

int CCinematicData::AddRef() {
    return ++ref;
}

int CCinematicData::Release() {
    if (--ref)
        return ref;
    delete this;
    return 0;
}

void CCinematicData::TickAll() {
    for (auto *node = s_Loading.GetFirst(); node;) {
        auto *next = node->next;
        node->info->Tick();
        if (node->info->_bDone)
            s_Loading.Remove(node);
        node = next;
    }
}

void CCinematicData::FinishAll() {
    while (s_Loading.GetCount() > 0)
        TickAll();
}

void CCinematicData::Finish() {
    while (!_bDone)
        Tick();
}

CCinematicData *CCinematicData::Find(CRC name) {
    for (auto *node = s_CinematicData.GetFirst(); node; node = node->next)
        if (node->info->_Name == name)
            return node->info;
    return nullptr;
}

bool CCinematicData::StartLoading(const ZeroDirectStream &stream, const CinDescriptor &desc) {
    _Frame = 0;
    _pStream = new ZeroDirectStream(stream);
    _pData1 = new char[desc.size];
    _pStream->ReadBehind(_pData1, desc.offset, desc.size);
    s_Loading.Append(this);
    return true;
}

void CCinematicData::FindLanguage(int &offset, int &size) {
    const auto *header = static_cast<const CinHeader *>(_pData1);
    int found = -1;
    for (const char *language : {LocationGetLanguageName(LocationCurrLanguage()), "English"})
        for (int i = 0; i < header->lngCount && found == -1; i++)
            if (header->languages[i].name == CRC(language))
                found = i;
    // The original reads in front of the table when it has neither; no file is like that.
    if (found == -1) {
        offset = size = 0;
        return;
    }
    offset = header->languages[found].offset;
    size = header->languages[found].size;
}

void CCinematicData::Tick() {
    if (_bDone)
        return;
    _Frame++;
    // Four frames for the reads, so that every run and every machine is ready at the same step
    if (_Frame < 5 && (_pStream->IsBusy() || _pData2))
        return;
    _pStream->Finalize();
    if (!_pData2) {
        int offset, size;
        FindLanguage(offset, size);
        _pData2 = new char[size + 2]();
        _pStream->ReadBehind(_pData2, offset, size);
        if (_Frame < 5)
            return;
        _pStream->Finalize();
    }
    _pStream->Release();
    _pStream = nullptr;
    FinishLoading();
}

void CCinematicData::LoadSaveExpressions() {
    for (auto *node = s_ExpList.GetFirst(); node; node = node->next)
        node->info->AddActiveRef();
    s_ExpList.RemoveAll();
}

void CCinematicData::FinishLoading() {
    const auto aligned = [](char *p) { return p + (-reinterpret_cast<uintptr_t>(p) & 3); };
    const auto count = [](const char *p) {
        int32_t n;
        std::memcpy(&n, p, sizeof n);
        return n;
    };
    _CSV = static_cast<char *>(_pData1) + sizeof(CinHeader);
    char *data = aligned(_CSV + static_cast<const CinHeader *>(_pData1)->csvLen);
    data = aligned(_SoldierAnims.Load(data));
    _SoldierAnims._Name = _Name;
    data = aligned(_CivilianAnims.Load(data));
    _CivilianAnims._Name = _Name;
    _TriggerCount = count(data);
    data += 4;
    if (_TriggerCount) {
        _Triggers = reinterpret_cast<CRC *>(data);
        data += _TriggerCount * 4;
    }
    for (int i = 0; i < _TriggerCount; i++) {
        CExpression *trigger = CScriptManager::Get().CreateTrigger(_Triggers[i]).GetExpression();
        if (trigger) {
            trigger->AddPassiveRef();
            if (CLoadSave::s_bLoading)
                s_ExpList.Append(trigger);
            else
                trigger->AddActiveRef();
        }
    }
    const int conditions = count(data);
    data += 4;
    if (conditions) {
        _Conditions = reinterpret_cast<CRC *>(data);
        data += conditions * 4;
    }
    _VOTable = LoadVOTable(data, _pData2);
    _bDone = true;
}

bool CCinematicData::IsConditionConst(int idx) {
    return idx < 1 || (_Conditions[idx - 1] == CRC("false") && !_Conditions[idx].crc);
}

bool CCinematicData::EvaluateCondition(int idx) {
    if (idx < 1)
        return true;
    bool stack[32] = {};
    int depth = 0;
    for (const CRC *condition = &_Conditions[idx - 1]; condition->crc; condition++) {
        if (*condition == CRC("&") || *condition == CRC("|")) {
            if (depth < 2)
                return false;
            depth--;
            const bool a = stack[depth - 1], b = stack[depth];
            stack[depth - 1] = *condition == CRC("&") ? a && b : a || b;
        } else if (*condition == CRC("!")) {
            if (depth < 1)
                return false;
            stack[depth - 1] = !stack[depth - 1];
        } else {
            if (depth == 32)
                return false;
            stack[depth++] = *condition != CRC("false") && CScriptManager::Get().CreateTrigger(*condition).Evaluate();
        }
    }
    return depth == 1 && stack[0];
}

CCinematic::CCinematic()
    : _LoadSaveType(ERROR_LOADSAVE), _pCinData(nullptr), _Name("<NO_NAME>"),
      _uniqueID(CCinematicManager::Get()._uniqueIDCounter++), _bIsDone(false), _bKilled(false), _bPlayedAnything(false),
      _bLoaded(false), _bStartedLoading(false), _nFrames(0), _bNetMessageSent(false), _bParentWaiting(false) {
}

CCinematic::~CCinematic() {
    if (_pCinData)
        _pCinData->Release();
    auto *grave = new CCinematicGrave;
    grave->_cName = _Name;
    grave->_bWasKilled = _bKilled;
    grave->_bPlayedAnything = _bPlayedAnything;
    grave->_uniqueID = _uniqueID;
    CCinematicManager::Get().AddGrave(grave);
}

bool CCinematic::IsLoaded() {
    return _bLoaded;
}

AnimationSet *CCinematic::GetCustomSoldierAnimSet() {
    return _pCinData ? &_pCinData->_SoldierAnims : nullptr;
}

AnimationSet *CCinematic::GetCustomCivAnimSet() {
    return _pCinData ? &_pCinData->_CivilianAnims : nullptr;
}

void CCinematic::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    bool *const flags[] = {&_bIsDone, &_bKilled, &_bPlayedAnything, &_bLoaded, &_bStartedLoading, &_bNetMessageSent,
            &_bParentWaiting};
    if (pass == LSP_TYPE_SAVE) {
        pStream->WriteCRC(_Name);
        pStream->WriteBits(_uniqueID, 16);
        for (const bool *flag : flags)
            pStream->WriteBit(*flag);
    } else if (pass == LSP_TYPE_LOAD) {
        _Name = pStream->ReadCRC();
        _uniqueID = static_cast<int>(pStream->ReadBits(16));
        for (bool *flag : flags)
            *flag = pStream->ReadBit();
    }
}

CRC CCinematic::GetNameCRC() {
    return _Name;  // inlined
}

int CCinematic::GetUniqueID() {
    return _uniqueID;  // inlined
}

void CCinematic::SetCinData(CCinematicData *value) {
    _pCinData = value;  // inlined
}

CCinematicData *CCinematic::GetCinData() {
    return _pCinData;  // inlined
}

void CCinematic::PlayedSomething() {
    _bPlayedAnything = true;  // inlined
}

CIncidentalCinematic *CCinematic::GetIncidental() {
    return nullptr;
}

CIdleCinematic *CCinematic::GetIdleCinematic() {
    return nullptr;
}

CDialogEvent *CCinematic::GetDialogEvent() {
    return nullptr;
}

bool CCinematic::IsDone() {
    return _bIsDone;  // inlined
}

bool CCinematic::HasBeenKilled() {
    return _bKilled;  // inlined
}

bool CCinematic::IsParentWaiting() {
    return _bParentWaiting;  // inlined
}

void CCinematic::SetParentWaiting(bool value) {
    _bParentWaiting = value;  // inlined
}

bool CCinematic::HasNetMessageBeenSent() {
    return _bNetMessageSent;  // inlined
}

void CCinematic::SetNetMessageSent(bool value) {
    _bNetMessageSent = value;  // inlined
}

bool CCinematic::TriggerEvent(CRC) {
    return false;
}

int CCinematicData::GetRefCount() const {
    return ref;  // inlined
}

bool CCinematicData::IsDone() const {
    return _bDone;  // inlined
}

AnimationSet &CCinematicData::GetSoldier() {
    return _SoldierAnims;  // inlined
}

AnimationSet &CCinematicData::GetCivilian() {
    return _CivilianAnims;  // inlined
}

char *CCinematicData::GetCSV() {
    return _CSV;  // inlined
}

CRC CCinematicData::GetName() {
    return _Name;  // inlined
}

AnimationSet *CCinematic::GetCustomAnimSet(CHuman *pHuman) {
    return pHuman->GetSoldier() ? GetCustomSoldierAnimSet() : GetCustomCivAnimSet();
}

bool CCinematic::Load() {
    _bLoaded = true;
    return true;
}

void CCinematic::Kill() {
    _bKilled = true;
}

void CCinematic::Finish() {
    _bIsDone = true;
}

}  // namespace fswth
