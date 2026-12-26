#include "fswth/sound/CSoundSource.h"

#include "fswth/libraries/zero/ZeroCRC.h"
#include "fswth/libraries/zero/ZeroList.h"
#include "fswth/libraries/zero/ZeroTime.h"
#include "fswth/managers/CReplayManager.h"
#include "fswth/runtime/drawn_beside.h"
#include "fswth/sound/CSoundEngine.h"
#include "fswth/sound/CSoundMap.h"
#include "fswth/sound/CSoundVoice.h"

namespace fswth {

CSoundSource::CSoundSource(SOUNDSOURCETYPE eType) : _pSoundVoice(nullptr), _eType(eType) {
    CSoundSource::Reset(SOUNDSOURCEPRIORITY_DEAD);
}

CSoundSource::~CSoundSource() = default;

void CSoundSource::Reset(SOUNDSOURCEPRIORITY ePriority) {
    _bVelocity = true;
    _kVelocity = ZeroVector3();
    _kLastPosition = ZeroVector3();
    _kVirtualPosition = ZeroVector3();
    _kLastVirtualPosition = ZeroVector3();
    SetLocalMatrix(GetIdentityMatrix());
    UpdateWorldMatrix(true);
    _fVolume = 1.0f;
    _fFrequencyScale = 1.0f;
    _fFilter = -1.0f;
    _pRoom = nullptr;
    _bVolume = false;
    _bTimescalePitch = true;
    _ePriority = ePriority;
    _bTemp = false;
    _bPhysical = true;
    _bAttachedToCamera = false;
    _fReqFilter = 0.0f;
    _fRadius = 0.1f;
    _fReqRadius = 0.1f;
    _lMixBin = -1;
    _fIdleTime = 0.0f;
}

// Everything counts as changed.
void CSoundSource::Invalidate() {
    _bVelocity = true;
    _kLastPosition = ZeroVector3();
    _kVirtualPosition = ZeroVector3();
    _kLastVirtualPosition = ZeroVector3();
    _bVolume = true;
    _fFilter = -1.0f;
}

bool CSoundSource::AttachToCamera(bool bAttach) {
    if (_bAttachedToCamera == bAttach)
        return true;
    if (parent)
        return false;
    _bAttachedToCamera = bAttach;
    ChangeLocal().posit___ = ZeroVector4(CSoundEngine::Get().GetListener().posit___, 1.0f);
    return true;
}

void CSoundSource::SetVelocity(const ZeroVector3 &kVelocity) {
    if (_kVelocity.x == kVelocity.x && _kVelocity.y == kVelocity.y && _kVelocity.z == kVelocity.z)
        return;
    _bVelocity = true;
    _kVelocity = kVelocity;
}

void CSoundSource::SetVolume(float fVolume) {
    if (_fVolume == fVolume)
        return;
    _bVolume = true;
    _fVolume = fVolume;
}

bool CSoundSource::Play(CRC crcName) {
    if (crcName == CRC())
        return false;
    if (IsIdle())
        Update(0.0f);
    return CSoundEngine::Get().InternalPlay(this, crcName);
}

CSoundController *CSoundSource::PlayControlled(CRC crcName) {
    if (crcName == CRC())
        return nullptr;
    if (IsIdle())
        Update(0.0f);
    return CSoundEngine::Get().InternalPlayControlled(this, crcName);
}

CSoundController *CSoundSource::PrepareControlled(CRC crcName) {
    if (crcName == CRC())
        return nullptr;
    if (IsIdle())
        Update(0.0f);
    return CSoundEngine::Get().InternalPrepareControlled(this, crcName);
}

// Where a sound behind closed walls seems to be: beyond the last corner on its way that the listener sees, as far away
// as the way is long.
static bool FindVirtualPosition(const CSoundSource &kSource, const CSoundEngine &kEngine, ZeroVector3 &kPosition) {
    const ZeroVector3 kListener = kEngine.GetListener().posit___;
    const ZeroVector3 kSourcePosition = kSource._kLastPosition;
    ZeroList<CSoundPathNode> kPath;
    if (!CSoundMap::Get().FindPath(kSource._pRoom, kSourcePosition, kEngine.GetListenerRoom(), kListener, kPath))
        return false;
    ZeroVector3 kCorner(kSourcePosition.x, 0.0f, kSourcePosition.z);
    float fLength = 0.0f;
    for (auto *pNode = kPath.GetFirst(); pNode; pNode = pNode->next) {
        const ZeroVector3 kStep = pNode->info._kPosition - kCorner;
        fLength += Zero_sqrt(kStep.x * kStep.x + kStep.y * kStep.y + kStep.z * kStep.z);
        kCorner = pNode->info._kPosition;
    }
    fLength += Zero_sqrt((kListener.x - kCorner.x) * (kListener.x - kCorner.x) +
                         (kListener.z - kCorner.z) * (kListener.z - kCorner.z));
    float fLeft = fLength;
    CSoundHitPoint kHit{};
    if (CSoundMap::Get().TraceLine(kEngine.GetListenerRoom(), kListener, kSource._pRoom, kSourcePosition, &kHit)) {
        // The way enters the room with the wall in between through pNode's room.
        auto *pNode = kPath.GetLast();
        if (kEngine.GetListenerRoom() != kHit._pRoom) {
            while (pNode && pNode->info._pRoom != kHit._pRoom)
                pNode = pNode->prev;
            if (pNode)
                pNode = pNode->prev;
            if (pNode && pNode->info._pRoom == kSource._pRoom)
                pNode = nullptr;
        }
        const CSoundWall *pWall = pNode && pNode->info._pRoom && kHit._pRoom ? kHit._pRoom->GetWall(pNode->info._pRoom) : nullptr;
        if (pWall) {
            const ZeroVector3 &kPlace = pNode->info._kPosition, &a = pWall->_kNodes[0], &b = pWall->_kNodes[1];
            const float fA = (a.x - kPlace.x) * (a.x - kPlace.x) + (a.z - kPlace.z) * (a.z - kPlace.z);
            const float fB = (b.x - kPlace.x) * (b.x - kPlace.x) + (b.z - kPlace.z) * (b.z - kPlace.z);
            kCorner = fB > fA ? a : b;
            fLeft = fLength - Zero_sqrt((kListener.x - kCorner.x) * (kListener.x - kCorner.x) +
                                        (kListener.z - kCorner.z) * (kListener.z - kCorner.z));
        }
    }
    const ZeroVector3 kDirection = ZeroVector3(kCorner.x - kListener.x, (kSourcePosition.y - kListener.y) / fLength,
            kCorner.z - kListener.z).GetNormalize();
    kPosition = kDirection * fLeft + kCorner;
    return true;
}

// False: nobody needs it any more. With fDelta 0 the voice takes everything at once.
bool CSoundSource::Update(float fDelta) {
    if (_eType == SOUNDSOURCETYPE_NONE)
        return true;
    if (static_cast<int>(ref) == (parent ? 2 : 1) && IsIdle())
        return false;
    const bool bImmediate = fDelta == 0.0f;
    if (_eType == SOUNDSOURCETYPE_3D) {
        const CSoundEngine &kEngine = CSoundEngine::Get();
        {
            const drawn_beside::Undrawn place;
            if (_bAttachedToCamera)
                SetLocalMatrix(kEngine.GetListener());
            UpdateWorldMatrix(true);
        }
        const ZeroVector3 kPosition = _WorldMtx.posit___;
        const int iListener = _bAttachedToCamera ? 0 : kEngine.GetNearestListener(kPosition);
        const local_players::Scope kScope(iListener);  // whose ears the rest asks about
        if (_iListener != iListener)
            _bVelocity = true;
        _iListener = iListener;
        if (_pRoom && !_pRoom->IsPointInside(kPosition))
            _pRoom = nullptr;
        if (!_pRoom)
            _pRoom = CSoundMap::Get().FindRoomByPosition(kPosition);
        _kLastPosition = kPosition;
        _fReqFilter = CalcFilter();
        _kVirtualPosition = kPosition;
        if (_fReqFilter > 0.0f)
            FindVirtualPosition(*this, kEngine, _kVirtualPosition);
        _kVirtualPosition = kEngine.ToMixer(iListener, _kVirtualPosition, false);
        if (!_bAttachedToCamera) {
            if ((_kLastVirtualPosition - _kVirtualPosition).GetLengthSq() > 0.0001f) {
                if (_pSoundVoice)
                    _pSoundVoice->SetPosition(_kVirtualPosition, bImmediate);
                _kLastVirtualPosition = _kVirtualPosition;
            }
            if (_bVelocity || iListener != 0) {
                if (_pSoundVoice)
                    _pSoundVoice->SetVelocity(kEngine.ToMixer(iListener, _kVelocity, true), bImmediate);
                _bVelocity = false;
            }
        }
    } else if (_bVolume) {
        if (_pSoundVoice)
            _pSoundVoice->SetVolume(CSoundEngine::CalcLogVolume(_fVolume));
        _bVolume = false;
    }
    UpdateOcclusion(fDelta);
    UpdatePitch();
    _fIdleTime = IsIdle() ? _fIdleTime + fDelta : 0.0f;
    return true;
}

// Slow motion lowers the pitch, a fast replay raises it.
void CSoundSource::UpdatePitch() {
    if (!_bTimescalePitch) {
        _fFrequencyScale = 1.0f;
        return;
    }
    float fScale = ZeroTime::GetSimTime()._fScale;
    const CReplayManager &kReplay = CReplayManager::Get();
    if (kReplay._pPlaybackData)
        fScale = ((static_cast<float>(kReplay._lPlaybackSpeed) - 1.0f) * 0.25f + 1.0f) * fScale;
    if (_fFrequencyScale == fScale)
        return;
    _fFrequencyScale = fScale;
    if (_pSoundVoice)
        _pSoundVoice->SetPitch(fScale);
}

// 0: nothing between the listener and the sound, 1: walls 2 m thick or more.
float CSoundSource::CalcFilter() {
    CSoundRoom *pListenerRoom = CSoundEngine::Get().GetListenerRoom();
    if (!_bPhysical || !pListenerRoom || !_pRoom)
        return 0.0f;
    const ZeroVector3 kListener = CSoundEngine::Get().GetListener().posit___;
    const CSoundMap &kMap = CSoundMap::Get();
    CSoundHitPoint kFront{}, kBack{};
    if (!kMap.TraceLine(pListenerRoom, kListener, _pRoom, _kLastPosition, &kFront) ||
        !kMap.TraceLine(_pRoom, _kLastPosition, pListenerRoom, kListener, &kBack))
        return 0.0f;
    const float fDistance = (kBack._kPosition - kFront._kPosition).GetLengthSq();
    return fDistance > 4.0f ? 1.0f : Zero_sqrt(fDistance) * 0.5f;
}

bool CSoundSource::UpdateOcclusion(float fDelta) {
    if (_eType != SOUNDSOURCETYPE_3D)
        return false;
    if (_fFilter == -1.0f) {
        _fFilter = _fReqFilter;
    } else if (_fFilter < _fReqFilter) {
        _fFilter = fDelta * 4.0f + _fFilter;
        if (_fFilter > _fReqFilter)
            _fFilter = _fReqFilter;
    } else if (_fFilter > _fReqFilter) {
        _fFilter = _fFilter - fDelta * 4.0f;
        if (_fFilter < _fReqFilter)
            _fFilter = _fReqFilter;
    } else {
        return true;
    }
    if (_pSoundVoice)
        _pSoundVoice->SetFilter(_fFilter);
    return true;
}

bool CSoundSource::SetMixBin(int iMixBin) {
    if (_pSoundVoice)
        _pSoundVoice->SetMixBin(iMixBin);
    _lMixBin = iMixBin;
    return true;
}

bool CSoundSource::AquireVoice(CSoundVoice *pVoice) {
    if (_pSoundVoice || !pVoice)
        return false;
    _pSoundVoice = pVoice;
    _pSoundVoice->AddRef();
    if (_eType == SOUNDSOURCETYPE_3D) {
        const ZeroVector3 kZero;
        _pSoundVoice->Set3DMode(_bAttachedToCamera ? CSoundVoice::MODE3D_RELATIVE : CSoundVoice::MODE3D_NORMAL, false);
        _pSoundVoice->SetPosition(_bAttachedToCamera ? kZero : _kVirtualPosition, false);
        _pSoundVoice->SetVelocity(_bAttachedToCamera ? kZero : CSoundEngine::Get().ToMixer(_iListener, _kVelocity, true), false);
    }
    _pSoundVoice->SetVolume(CSoundEngine::CalcLogVolume(_fVolume));
    if (_fFilter != -1.0f)
        _pSoundVoice->SetFilter(_fFilter);
    _pSoundVoice->SetRadius(_fRadius, false);
    _pSoundVoice->SetMixBin(_lMixBin);
    _pSoundVoice->SetPitch(_fFrequencyScale);
    return true;
}

CSoundVoice *CSoundSource::ReleaseVoice() {
    CSoundVoice *pVoice = _pSoundVoice;
    _pSoundVoice = nullptr;
    return pVoice;
}

bool CSoundSource::IsUnreferenced() const {
    return static_cast<int>(ref) == (parent ? 2 : 1);
}

bool CSoundSource::IsWaiting() const {
    return !_pSoundVoice;
}

bool CSoundSource::Is3d() const {
    return _eType == SOUNDSOURCETYPE_3D;
}

bool CSoundSource::IsEmpty() const {
    return _eType == SOUNDSOURCETYPE_NONE;
}

bool CSoundSource::IsTemp() const {
    return _bTemp;
}

SOUNDSOURCEPRIORITY CSoundSource::GetPriority() const {
    return _ePriority;
}

SOUNDSOURCETYPE CSoundSource::GetType() const {
    return _eType;
}

float CSoundSource::GetIdleTime() const {
    return _fIdleTime;
}

void CSoundSource::EnableTimescale(bool bEnable) {
    _bTimescalePitch = bEnable;
}

void CSoundSource::MarkAsTemp() {
    _bTemp = true;
}

void CSoundSource::SetPhysical(bool bPhysical) {
    _bPhysical = bPhysical;
}

const ZeroVector3 &CSoundSource::GetVelocity() const {
    return _kVelocity;
}

const ZeroVector3 &CSoundSource::GetVirtualPosition() const {
    return _kVirtualPosition;
}

float CSoundSource::GetVolume() const {
    return _fVolume;
}

int CSoundSource::GetMixBin() const {
    return _lMixBin;
}

CSoundVoice *CSoundSource::GetVoice() const {
    return _pSoundVoice;
}

}  // namespace fswth
