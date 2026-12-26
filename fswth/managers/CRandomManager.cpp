#include "fswth/managers/CRandomManager.h"

#include "engine/once.h"
#include "fswth/managers/CScoreManager.h"
#include "fswth/utility/CBitStream.h"

namespace fswth {

// The order of Write and Read
static constexpr ZeroRandom CRandomManager::*kStreams[] = {&CRandomManager::_soundRand, &CRandomManager::_missionRand,
        &CRandomManager::_cameraRand, &CRandomManager::_effectsRand, &CRandomManager::_aiRand,
        &CRandomManager::_propRand, &CRandomManager::_projectileRand, &CRandomManager::_skyRand};

CRandomManager &CRandomManager::Get() {
    return fsw::Once([]() -> auto & {
        static CRandomManager manager;
        return manager;
    });
}

void CRandomManager::SetSeeds(unsigned int seed) {
    for (auto stream : kStreams)
        (this->*stream).SetSeed(seed);
}

bool CRandomManager::operator==(const CRandomManager &cmp) const {
    for (auto stream : kStreams)
        if ((this->*stream).GetSeed() != (cmp.*stream).GetSeed())
            return false;
    return true;
}

uint32_t CRandomManager::HashState() {
    return _projectileRand.GetSeed() ^ _missionRand.GetSeed() ^ _aiRand.GetSeed() ^ _propRand.GetSeed();
}

void CRandomManager::LoadSave(CBitStream *pStream, TLoadSavePass pass) {
    ZeroRandom *const streams[] = {&_missionRand, &_aiRand, &_propRand, &_projectileRand};
    if (pass == LSP_SAVE) {
        pStream->WriteI32(_resetSeed);
        for (ZeroRandom *stream : streams)
            pStream->WriteI32(stream->GetSeed());
    } else if (pass == LSP_LOAD) {
        _resetSeed = pStream->ReadI32();
        for (ZeroRandom *stream : streams)
            stream->SetSeed(pStream->ReadI32());
    }
}

void CRandomManager::Read(CBitStream *pIn) {
    if (pIn)
        for (auto stream : kStreams)
            (this->*stream).SetSeed(pIn->ReadI32());
}

void CRandomManager::Write(CBitStream *pOut) {
    if (pOut)
        for (auto stream : kStreams)
            pOut->WriteI32((this->*stream).GetSeed());
}

}  // namespace fswth
