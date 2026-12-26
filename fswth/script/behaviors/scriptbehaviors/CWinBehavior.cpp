#include "fswth/script/behaviors/scriptbehaviors/CWinBehavior.h"

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/loadsave/CProfile.h"
#include "fswth/main/Settings.h"
#include "fswth/runtime/strings.h"
#include "fswth/script/CDefaultScript.h"
#include "fswth/script/CGroupManager.h"
#include "fswth/script/CScript.h"
#include "fswth/script/CScriptAction.h"
#include "fswth/script/triggers/CCasualitiesTrigger.h"
#include "fswth/ui/manager/CBattleDrillsManager.h"
#include "fswth/ui/menusystem/UIGlobals.h"
#include "fswth/utility/OS.h"

namespace fswth {

// The film after the mission
static void SetMovie(const char *name) {
    ZeroStrT<64> &movie = globals._szMovieName;
    if (!*name || !str::CompareNoCase(name, "none")) {
        movie.Set("none");
        return;
    }
    movie.Set(g_DataPath);
    movie.Append("Video\\");
    movie.Append(name);
    movie.Append(".bik");
}

[[maybe_unused]] static CBehaviorFactoryT<CWinBehavior> g_CWinBehavior("[CWinBehaviorDescriptor]");
[[maybe_unused]] static CRC crcOnEnd = RegisterScriptAction<CWinBehavior>(&CWinBehavior::OnEnd,
        CRC("CWinBehavior::OnEnd"));
[[maybe_unused]] static CRC crcOnOverMax = RegisterScriptAction<CWinBehavior>(&CWinBehavior::OnOverMax,
        CRC("CWinBehavior::OnOverMax"));

CWinBehavior::CWinBehavior() {
    _sBattleDrill._buf[0] = 0;
    _sBattleDrill._bufSize = 0x40;
    _bShouldWatch = false;
    _bUseCinematic = false;
    _Priority = 0;
    _bChangeLevel = false;
    _bUseSepia = false;
    _MaxDown = 2;
    _MaxDead = 2;
    _fDelay = 3.0f;
}

bool CWinBehavior::Setup() {
    if (!_bUseCinematic) {
        _cWinCinematic = CRC();
        _cLoseCinematic = CRC();
    }
    if (!_bChangeLevel)
        _cNextLevel = CRC();
    return true;
}

void CWinBehavior::OnActivate(bool Activated) {
    _bActivated = Activated;
    if (Activated)
        Setup();
    if (!_bShouldWatch) {
        OnEnd();
        return;
    }
    // So many killed, or so many down.
    const unsigned int lFlags = CGroupManager::Get().GetGroupDefinition(_cWatch) ? 8 : 4;
    const int nMax = CSettings::_pSettings->_currentLevel == CRC("levels.mo_end") ? 2 : 4;
    CreateScriptAction(this, crcOnOverMax, CCasualitiesTrigger::CreateTrigger(nMax, lFlags, _cWatch, false), 0.0f);
    if (_MaxDown >= 0)
        CreateScriptAction(this, crcOnOverMax, CCasualitiesTrigger::CreateTrigger(_MaxDown, lFlags, _cWatch, true),
                0.0f);
}

bool CWinBehavior::OnOverMax() {
    SetMovie(_sBattleDrill.GetString());
    CDefaultScript::Get().EndGame(_cWinCinematic, _cLoseCinematic, _Priority, _fDelay, nullptr, _factionList, _cNextLevel,
            _bUseSepia);
    return false;
}

bool CWinBehavior::OnEnd() {
    SetMovie(_sBattleDrill.GetString());
    CDefaultScript::Get().EndGame(_cWinCinematic, _cLoseCinematic, _Priority, _fDelay, nullptr, _factionList, _cNextLevel,
            _bUseSepia);
    return false;
}

void CWinBehavior::ParseLine(const char *token, char *buf) {
    CBehavior::ParseLine(token, buf);
    if (!str::CompareNoCase("ShouldWatch", token)) {
        _bShouldWatch = GetInt(buf) != 0;
    } else if (!str::CompareNoCase("Watch", token)) {
        _cWatch = GetCRC(buf);
    } else if (!str::CompareNoCase("MaxImmobile", token)) {
        _MaxDown = GetInt(buf);
    } else if (!str::CompareNoCase("MaxDead", token)) {
        _MaxDead = GetInt(buf);
    } else if (!str::CompareNoCase("GenericString", token)) {
        _factionList.Append(GetCRC(buf));
    } else if (!str::CompareNoCase("UseCinematic", token)) {
        _bUseCinematic = GetInt(buf) != 0;
    } else if (!str::CompareNoCase("WinCinematic", token)) {
        _cWinCinematic = GetCRC(buf);
    } else if (!str::CompareNoCase("LoseCinematic", token)) {
        _cLoseCinematic = GetCRC(buf);
    } else if (!str::CompareNoCase("Priority", token)) {
        _Priority = GetInt(buf);
    } else if (!str::CompareNoCase("Sepia", token)) {
        _bUseSepia = GetInt(buf) == 1;
    } else if (!str::CompareNoCase("BattleDrill", token)) {
        _sBattleDrill = GetString(buf);
        if (!g_defaultGore && !str::CompareNoCase(_sBattleDrill.GetString(), "battledrill_19"))
            _sBattleDrill.Set("battledrill_01");
        if (!CBattleDrillsManager::IsShown(_sBattleDrill.GetString()))
            _sBattleDrill.Set("battledrill_01");
    }
}

CScriptAction *CWinBehavior::CreateLocalScriptAction(CRC crcAction, CExpression *pExp, float fDelay) {
    return CreateScriptAction(this, crcAction, CCondition(pExp), fDelay);
}

}  // namespace fswth
