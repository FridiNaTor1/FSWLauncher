#include "fswth/loadsave/CReplaySaveManager.h"

#include <algorithm>

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroWideStr.h"
#include "fswth/loadsave/CCampaign.h"
#include "fswth/loadsave/CCampaignManager.h"
#include "fswth/loadsave/CProfileManager.h"
#include "fswth/main/Settings.h"
#include "fswth/managers/CReplayManager.h"

namespace fswth {

wchar CReplaySaveManager::_szreplayName[261];
CReplaySaveManager *CReplaySaveManager::s_pReplayManager;

CReplaySaveManager &CReplaySaveManager::Get() {
    return *s_pReplayManager;
}

void CReplaySaveManager::Init() {
    if (!s_pReplayManager)
        s_pReplayManager = new CReplaySaveManager();
}

void CReplaySaveManager::Cleanup() {
    delete s_pReplayManager;
    s_pReplayManager = nullptr;
}

int CReplaySaveManager::GetCount() {
    return CProfileManager::Get()._currentProfile._ReplayCount;
}

bool CReplaySaveManager::AddReplay(CBitStream *data) {
    _replayTimer = 5000;
    CProfileManager &profiles = CProfileManager::Get();
    const bool full = !ReplayExists() && profiles._currentProfile._ReplayCount > 7;
    const bool saved = !full && profiles.SaveReplay(data, ZeroWideStrT<64>(_szreplayName));
    profiles._bSavingDone = true;
    return saved;
}

CRC CReplaySaveManager::GetLevelName(const ZeroWideStrT<64> &name) {
    return CProfileManager::Get()._currentProfile.GetLevelNameFromReplayName(name._buf);
}

TProfileDifficulty CReplaySaveManager::GetReplayDifficulty(const ZeroWideStrT<64> &name) {
    return CProfileManager::Get()._currentProfile.GetDifficultyFromReplayName(name._buf);
}

bool CReplaySaveManager::ReadReplay(CBitStream *pStream, const int index) {
    return ReadReplay(pStream, ZeroWideStrT<64>(CProfileManager::Get()._currentProfile._replays[index]._name));
}

bool CReplaySaveManager::ReadReplay(CBitStream *pStream, const ZeroWideStrT<64> &kReplayName) {
    return CProfileManager::Get().GetReplay(pStream, kReplayName);
}

bool CReplaySaveManager::RemoveReplay(const ZeroWideStrT<64> &replayName) {
    return CProfileManager::Get().DeleteReplay(replayName);
}

bool CReplaySaveManager::RemoveReplay(int index) {
    return RemoveReplay(ZeroWideStrT<64>(CProfileManager::Get()._currentProfile._replays[index]._name));
}

const wchar *CReplaySaveManager::GetReplayName(unsigned int index) const {
    return CProfileManager::Get()._currentProfile._replays[index]._name;
}

bool CReplaySaveManager::ReplayExists() {
    return CProfileManager::Get().ReplayExists(ZeroWideStrT<64>(_szreplayName));
}

void CReplaySaveManager::Save(bool flag) {
    if (!CReplayManager::Get().Save(flag)) {
        CProfileManager::Get()._bSavingDone = true;
        CProfileManager::Get()._bSavedSuccessfully = false;
    }
}

void CReplaySaveManager::InitReplayName() {
    const CSettings &settings = CSettings::Get();
    const CCampaign &campaign = CCampaignManager::_pCampaignManager->GetCampaign(settings._currentCampaign);
    SetNewReplayName(campaign._Data->GetString(campaign.GetLevel(settings._currentLevel).displayName));
}

CReplaySaveManager::CReplaySaveManager() {
    _replayTimer = 0;
}

bool CReplaySaveManager::ReplaySavedSuccessfully() {
    return CProfileManager::Get()._bSavedSuccessfully;
}

bool CReplaySaveManager::ReplaySavingDone() {
    return CProfileManager::Get()._bSavingDone;
}

void CReplaySaveManager::SetReplaySavedSuccessfully(bool flag) {
    CProfileManager::Get()._bSavedSuccessfully = flag;
}

void CReplaySaveManager::SetReplaySavingDone(bool flag) {
    CProfileManager::Get()._bSavingDone = flag;
}

void CReplaySaveManager::SetNewReplayName(const wchar *name) {
    std::fill(std::begin(_szreplayName), std::end(_szreplayName), wchar(0));
    str::Copy(_szreplayName, name, 261);
}

bool CReplaySaveManager::CanSave() {
    return _replayTimer == 0;
}

void CReplaySaveManager::Update(uint32_t dt) {
    _replayTimer = _replayTimer > dt ? std::min<uint32_t>(_replayTimer - dt, 5000) : 0;
}

void CReplaySaveManager::ResetReplayTimer() {
    _replayTimer = 0;
}

void CReplaySaveManager::SetReplayToBeDeleted(int value) {
    _replayTobeDeleted = value;  // inlined
}

int CReplaySaveManager::GetReplayToBeDeleted() {
    return _replayTobeDeleted;  // inlined
}

bool CReplaySaveManager::GetSaveReplayFlag() {
    return _bReplaySavingFlag;
}

void CReplaySaveManager::SetSaveReplayFlag(bool flag) {
    _bReplaySavingFlag = flag;
}

wchar *CReplaySaveManager::GetNewReplayName() {
    return _szreplayName;
}

CReplaySaveManager::~CReplaySaveManager() {}

}  // namespace fswth
