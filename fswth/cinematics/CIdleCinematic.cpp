#include "fswth/cinematics/CIdleCinematic.h"

#include "fswth/cinematics/CCinemaPlayElement.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/utility/CBitStream.h"
#include "fswth/managers/CRandomManager.h"

namespace fswth {

// The element with the number _currIdle runs again
static void PlayIdle(CIdleCinematic &idle) {
    auto *node = idle._TimeLine.GetTimeLine().GetFirst();
    for (int i = idle._currIdle; node && i > 0; i--)
        node = node->next;
    auto *element = static_cast<CCinemaPlayElement *>(node->info);
    idle._UpdatingElementList.Append(element);
    element->Reset();
    idle._bIsDone = false;
}

CIdleCinematic::CIdleCinematic(CIncidentalCinematicSetup *pSetup, float fMinIdleDelay, float fMaxIdleDelay,
        CinemaIdleChooser idleChooser, int numReps)
    : CIncidentalCinematic(pSetup), _bFirst(true), _bNeedBookendFinish(idleChooser == IDLE_CHOOSE_RANDOM_BOOKEND_END
      || idleChooser == IDLE_CHOOSE_RANDOM_BOOKEND_BOTH), _numReps(numReps), _fMinIdleDelay(fMinIdleDelay),
      _fMaxIdleDelay(fMaxIdleDelay), _idleChooser(idleChooser), _fDelay(0.0f), _currIdle(-1) {
    _LoadSaveType = IDLE_LOADSAVE;
}

void CIdleCinematic::Finish() {
    if (!_bKilled && _numReps != 0) {
        NewIdle();
    } else if (!_bNeedBookendFinish) {
        CIncidentalCinematic::Finish();
    } else {
        _currIdle = _TimeLine.GetTimeLine().GetCount() - 1;
        PlayIdle(*this);
        _UpdatingElementList.GetLast()->info->Update(0.0f);
        _bNeedBookendFinish = false;
        _fDelay = 0.0f;
    }
    if (_numReps > 0)
        _numReps--;
}

void CIdleCinematic::Update(float dt) {
    if (_bFirst) {
        if (!FirstUpdate())
            return;
        _bFirst = false;
        _UpdatingElementList.RemoveAll();
    }
    if (_fDelay > 0.0f && !_bKilled) {
        _fDelay -= dt;
        return;
    }
    CIncidentalCinematic::Update(dt);
}

void CIdleCinematic::ChooseRandomNoRepeats(bool bSkipFirst, bool bSkipLast) {
    const int count = _TimeLine.GetTimeLine().GetCount();
    if (_AlreadyUsedIdles.GetCount() == count)
        _AlreadyUsedIdles.RemoveAll();
    if (bSkipFirst && !_AlreadyUsedIdles.Find(0))
        _AlreadyUsedIdles.Append(0);
    if (bSkipLast && !_AlreadyUsedIdles.Find(count - 1))
        _AlreadyUsedIdles.Append(count - 1);
    do {
        _currIdle = CRandomManager::Get()._aiRand.GetRand(count);
    } while (_AlreadyUsedIdles.Find(_currIdle));
    _AlreadyUsedIdles.Append(_currIdle);
}

void CIdleCinematic::NewIdle() {
    const int count = _TimeLine.GetTimeLine().GetCount();
    if (count < 1)
        return;
    ZeroRandom &random = CRandomManager::Get()._aiRand;
    _fDelay = random.GetRandFloat() * (_fMaxIdleDelay - _fMinIdleDelay) + _fMinIdleDelay;
    switch (_idleChooser) {
    case IDLE_CHOOSE_RANDOM_NO_REPEATS:
        ChooseRandomNoRepeats(false, false);
        break;
    case IDLE_CHOOSE_RANDOM_WITH_REPEATS:
        _currIdle = random.GetRand(count);
        break;
    case IDLE_CHOOSE_SEQUENTIAL:
        if (++_currIdle >= count)
            _currIdle = 0;
        break;
    case IDLE_CHOOSE_RANDOM_BOOKEND_START:
    case IDLE_CHOOSE_RANDOM_BOOKEND_BOTH:
        if (_currIdle == -1) {
            _currIdle = 0;
            _fDelay = 0.0f;
        } else {
            ChooseRandomNoRepeats(true, _idleChooser == IDLE_CHOOSE_RANDOM_BOOKEND_BOTH);
        }
        break;
    case IDLE_CHOOSE_RANDOM_BOOKEND_END:
        ChooseRandomNoRepeats(false, true);
        break;
    }
    PlayIdle(*this);
}

void CIdleCinematic::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    CIncidentalCinematic::LoadSave(pStream, pass);
    if (pass == LSP_TYPE_SAVE) {
        pStream->WriteBit(_bFirst);
        pStream->WriteBit(_bNeedBookendFinish);
        pStream->WriteBits(_numReps & 0xffff, 16);
        pStream->WriteF32(_fMinIdleDelay);
        pStream->WriteF32(_fMaxIdleDelay);
        pStream->WriteBits(_idleChooser, 8);
        pStream->WriteF32(_fDelay);
        pStream->WriteBits(_currIdle & 0xff, 8);
        pStream->WriteBits(_AlreadyUsedIdles.GetCount() & 0xff, 8);
        for (auto *node = _AlreadyUsedIdles.GetFirst(); node; node = node->next)
            pStream->WriteBits(node->info & 0xff, 8);
    } else if (pass == LSP_TYPE_LOAD) {
        _bFirst = pStream->ReadBit();
        _bNeedBookendFinish = pStream->ReadBit();
        _numReps = static_cast<short>(pStream->ReadBits(16));
        _fMinIdleDelay = pStream->ReadF32();
        _fMaxIdleDelay = pStream->ReadF32();
        _idleChooser = static_cast<CinemaIdleChooser>(pStream->ReadBits(8));
        _fDelay = pStream->ReadF32();
        _currIdle = pStream->ReadBits(8);
        for (int count = pStream->ReadBits(8); count > 0; count--)
            _AlreadyUsedIdles.Append(pStream->ReadBits(8));
    }
}

CIdleCinematic *CIdleCinematic::GetIdleCinematic() {
    return this;
}

CinemaIdleChooser CIdleCinematic::GetIdleChooser() {
    return _idleChooser;  // inlined
}

bool CIdleCinematic::HasBookendStart() {
    return _idleChooser == IDLE_CHOOSE_RANDOM_BOOKEND_START
            || _idleChooser == IDLE_CHOOSE_RANDOM_BOOKEND_BOTH;  // inlined
}

bool CIdleCinematic::HasBookendEnd() {
    return _idleChooser == IDLE_CHOOSE_RANDOM_BOOKEND_END
            || _idleChooser == IDLE_CHOOSE_RANDOM_BOOKEND_BOTH;  // inlined
}

CIdleCinematic::~CIdleCinematic() {}

}  // namespace fswth
